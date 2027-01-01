/**
 * Marlin 3D Printer Firmware
 * Copyright (c) 2027 MarlinFirmware [https://github.com/MarlinFirmware/Marlin]
 *
 * Based on Sprinter and grbl.
 * Copyright (c) 2011 Camiel Gubbels / Erik van der Zalm
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 *
 */

#include "../../inc/MarlinConfig.h"

#if ENABLED(STALLGUARD_TUNING)

#include "../gcode.h"
#if HAS_STALLGUARD_LOAD_TUNING
  #include "../../feature/stallguard/load_analysis.h"
#else
  #include "../../feature/stallguard/stallguard_tuning.h"
#endif
#include "../../feature/tmc_util.h"
#include "../../module/motion.h"
#include "../../module/planner.h"
#include "../../module/stepper.h"
#include "../../module/endstops.h"
#include "../../module/stepper/indirection.h"
#include "../../MarlinCore.h"
#include "../../lcd/marlinui.h"

#if HAS_LEVELING
  #include "../../feature/bedlevel/bedlevel.h"
#endif
#if ENABLED(FT_MOTION)
  #include "../../module/ft_motion.h"
#endif

/**
 * M49: StallGuard Tuning
 *
 * Find the M914 threshold for sensorless homing of X or Y. Homing is not needed: park the
 * carriage by hand (or jog) 10-20mm from the home end with D mm of clear space on the other side.
 * Nothing is saved to EEPROM and the threshold is only changed with 'A'.
 *
 * All moves use the feedrate, current, and motion system (Standard or FT Motion) that G28 uses.
 * The axis ends up marked unhomed.
 *
 * Parameters:
 *   X | Y    Axis to tune (exactly one). Z is not supported: a falling bed or nozzle crash is not worth it.
 *   D<mm>    Free-running travel each way (Default 20mm, or one second of travel with free-running moves only)
 *   A        Apply the recommendation to RAM with M914 (Never saved)
 *
 * Cartesian with EMERGENCY_PARSER: Compare the load (SG_RESULT) of the axis while it runs free
 * and while it pushes against its end. More parameters:
 *   R<mm>    Farthest the first approach may go toward the end before giving up (Default 30mm)
 *   B<mm>    Back-off after each contact (Default fits the acceleration zone)
 *   F<n>     Full steps per motor revolution, for the RPM report (Default 200. Use 400 for 0.9° motors)
 *   P<n>     Free-running passes (Default 2)
 *   C<n>     Contacts with the end (Default 3)
 *   V<n>     Verify the recommendation with 'n' real endstop-stopped approaches (Default 0)
 *   S        Show every reading
 *
 * CoreXY, or without EMERGENCY_PARSER: Use free-running moves only. StallGuard2 looks for an SGT value
 * that puts the load in range. StallGuard4 raises the threshold until a stall is flagged, then backs off.
 * The result is not tested against the end of the axis. See feature/stallguard/stallguard_tuning.cpp.
 */

#if HAS_STALLGUARD_LOAD_TUNING

/**
 * What it does, with StallGuard enabled as G28 does:
 *  0. Test the driver connection first (nothing moves if it does not answer). Then check the signal
 *     path at the most sensitive threshold: the driver takes writes, SG_RESULT reads plausibly, the stall signal arrives at the endstop pin, and Marlin
 *     stops a move on it. If not, say which link is broken and stop. No threshold is recommended.
 *  1. Move away and back D mm P times, reading SG_RESULT while cruising. Endstops are disabled.
 *     Also read it while speeding up toward the end, where a low reading makes G28 stop early.
 *  2. Push toward the end. A contact is declared from the MEASURED SG_RESULT falling below
 *     the free-running band, never from the configured threshold or the DIAG pin. The move is
 *     stopped at once (planner quick stop, like M410), and the axis backs off B mm.
 *  3. Place the threshold in the gap between the two sets of readings, with margin on both sides.
 *  4. (Optional) Try the threshold on real endstop-stopped approaches. Detected / false / missed.
 *
 * M410 aborts the test, M112 kills as usual.
 *
 * Limits: a contact can only be pushed for as long as detection fails, and then at most
 *   the first approach R mm (less the distance to the end), and later approaches 3mm past
 *   the end plus the distance to slow down.
 *   Reading the driver takes 8-12ms (TMCStepper delays), so at 20mm/s a reading is made about
 *   every 0.2mm, and the stop follows a detection within about one more reading.
 */

namespace {

  constexpr float  sg_def_travel  = 20,   // mm Free-running leg
                   sg_def_reach   = 30,   // mm First approach limit
                   sg_max_travel  = 100,  // mm Largest D or R
                   sg_grind_mm    = 3.0f, // mm Later approaches may go this far beyond the known end
                   sg_diag_mm     = 6.0f, // mm Length of the endstop test move
                   sg_false_mm    = 2.0f; // mm A verify stop this far before the known end is a false trigger
  constexpr uint16_t sg_pause_ms  = 200;

  struct SGParams {
    float travel, reach, backoff;
    uint16_t full_steps;    // Full steps per motor revolution (200 = 1.8°, 400 = 0.9°)
    uint8_t passes, contacts, verify;
    bool show;
  };

  // Everything one run knows about the axis
  struct SGCtx {
    AxisEnum axis;
    int8_t   to_end;        // Direction of the end the axis homes to
    float    spm;           // Steps per mm
    float    fr;            // Cruise speed (mm/s)
    float    zone;          // Distance to discard at each end of a move (mm)
    float    armed;         // Distance from rest where the driver starts to signal stalls (mm)
    bool     show;
    // Reading statistics
    uint16_t reads, bad, cruise_n;
    uint32_t read_us;
    float    cruise_mm;
  };

  // Input / output of a sampled move
  struct SGSeek {
    sgtune::Stats *stats;   // Collect cruising readings here
    sgtune::Stats *ramp;    // Collect readings here while speeding up
    uint16_t ramp_pin;      // Out: ramp readings with the stall signal active
    uint16_t level;         // Stop on contact below this level (0 = don't seek)
    uint16_t trip, low;     // Out: the highest stalled reading and the lowest reading seen
    float    moved;         // Out: distance moved
    bool     tripped;       // Out: stopped on contact
    bool     check;         // Signal check: also look at the stall pin
    float    expect_thr;    // ...stall expected when a reading is at or below this
    uint16_t n_exp, n_pin, n_zero, n_max, n_const, last;
    uint16_t maxv;
  };

  enum SGEnd : uint8_t { SG_DONE, SG_TRIPPED, SG_ABORTED };

  // ---- Per-driver access. Overloads resolve on the TMCStepper base class.

  inline bool sg_read(TMC2209Stepper &st, uint16_t &v)  { v = st.SG_RESULT(); return !st.CRCerror; }
  inline bool sg_read(TMC2240Stepper &st, uint16_t &v)  { v = st.sg4_result(); return true; }
  inline bool sg_read(TMC2130Stepper &st, uint16_t &v)  { v = st.sg_result();  return true; }
  inline bool sg_read(TMC2660Stepper &, uint16_t &v)    { v = 0; return false; }

  inline sgtune::Driver sg_driver(TMC2209Stepper &) { return sgtune::sg4_tmc2209; }
  inline sgtune::Driver sg_driver(TMC2240Stepper &) { return sgtune::sg4_tmc2240; }
  inline sgtune::Driver sg_driver(TMC2130Stepper &) { return sgtune::sg2; }
  inline sgtune::Driver sg_driver(TMC2660Stepper &) { return sgtune::no_driver; }

  // Does the driver take writes? The TMC2209 counts them in IFCNT (-1 = not checkable).
  inline int16_t sg_ifcnt(TMC2209Stepper &st) { return st.IFCNT(); }
  inline int16_t sg_ifcnt(TMC2240Stepper &)   { return -1; }
  inline int16_t sg_ifcnt(TMC2130Stepper &)   { return -1; }
  inline int16_t sg_ifcnt(TMC2660Stepper &)   { return -1; }

  // The driver's own stall flag (DRV_STATUS), where it has one
  inline bool sg_flag(TMC2130Stepper &st) { return st.stallguard(); }
  inline bool sg_flag(TMC2240Stepper &st) { return st.stallguard(); }
  inline bool sg_flag(TMC2209Stepper &)   { return false; }
  inline bool sg_flag(TMC2660Stepper &)   { return false; }

  // Is the stall signal active at the place Marlin looks for it?
  // SPI sensorless axes read the driver. The others read the endstop pin.
  #define SG_ENDSTOP_PIN(A)   TERN(A##_HOME_TO_MIN, A##_MIN_PIN, A##_MAX_PIN)
  #define SG_ENDSTOP_HIT(A)   TERN(A##_HOME_TO_MIN, A##_MIN_ENDSTOP_HIT_STATE, A##_MAX_ENDSTOP_HIT_STATE)

  template<class TMC>
  static bool sg_diag(TMC &st, const AxisEnum axis, int16_t &pin) {
    UNUSED(st); UNUSED(axis);
    pin = -1;
    #if X_SENSORLESS
      if (axis == X_AXIS) {
        #if X_SPI_SENSORLESS
          return sg_flag(st);
        #else
          pin = int16_t(SG_ENDSTOP_PIN(X));
          return READ(SG_ENDSTOP_PIN(X)) == SG_ENDSTOP_HIT(X);
        #endif
      }
    #endif
    #if Y_SENSORLESS
      if (axis == Y_AXIS) {
        #if Y_SPI_SENSORLESS
          return sg_flag(st);
        #else
          pin = int16_t(SG_ENDSTOP_PIN(Y));
          return READ(SG_ENDSTOP_PIN(Y)) == SG_ENDSTOP_HIT(Y);
        #endif
      }
    #endif
    return false;
  }

  // ---- Motion

  // Queue a move of one axis, relative to where it is, as homing moves do.
  // This bypasses leveling, soft endstops and feedrate scaling on purpose. Returns the stepper count.
  static int32_t sg_queue(const AxisEnum axis, const float dist, const feedRate_t fr) {
    abce_pos_t target = planner.get_axis_positions_mm();
    target[axis] = 0;
    planner.set_machine_position_mm(target);
    const int32_t p0 = stepper.position(axis);
    #if HAS_DIST_MM_ARG
      const xyze_float_t cart_dist_mm{0};
    #endif
    target[axis] = dist;
    planner.buffer_segment(target OPTARG(HAS_DIST_MM_ARG, cart_dist_mm), fr, motion.extruder);
    return p0;
  }

  /**
   * Run one move, reading SG_RESULT while cruising.
   *   Move away from the sampled region by 'zone' at each end (acceleration, deceleration).
   *   With a seek level, stop at once (planner quick stop) after confirm_samples readings below it.
   *   With 'endstop' the endstops are live and the move may be stopped by them.
   * A reading is taken only after the previous one is finished, so the sample rate is the driver's.
   * Returns SG_ABORTED if the move ended short of its length for any other reason (M410, timeout).
   */
  template<class TMC>
  static SGEnd sg_move(TMC &st, SGCtx &c, const float dist, SGSeek &s, const bool endstop=false) {
    const float len = ABS(dist);
    const int32_t p0 = sg_queue(c.axis, dist, c.fr);
    const millis_t stop_ms = millis() + SEC_TO_MS(len / c.fr * 2 + 3);
    const bool sampling = s.stats || s.level || s.check;

    uint8_t run = 0;
    uint16_t prev = 0, n = 0;
    float first_d = -1, last_d = 0;
    s.tripped = false;
    s.low = 0xFFFF;
    s.trip = 0;

    while (planner.busy()) {
      marlin.idle();

      if (ELAPSED(millis(), stop_ms)) {
        SERIAL_ECHOLNPGM("?Move timed out.");
        motion.quickstop_stepper();
        break;
      }

      if (!sampling) continue;

      const float d = ABS(stepper.position(c.axis) - p0) / c.spm;

      // Speeding up: G28 has StallGuard armed here too, so a low reading would stop it early
      if (s.ramp && d > 0 && d < c.zone) {
        uint16_t r;
        if (sg_read(st, r)) {
          int16_t pin;
          const bool diag = sg_diag(st, c.axis, pin);
          if (d >= c.armed) s.ramp->add(r);
          if (diag) ++s.ramp_pin;
          if (c.show) {
            SERIAL_ECHOPGM("  ", p_float_t(d, 2), "mm (speeding up) SG:", r);
            if (diag) SERIAL_ECHOPGM(" STALL");
            SERIAL_EOL();
          }
        }
        continue;
      }

      if (d < c.zone || d > len - c.zone) continue;

      uint16_t v;
      const uint32_t t0 = micros();
      const bool ok = sg_read(st, v);
      c.read_us += micros() - t0;
      ++c.reads;
      if (!ok) { ++c.bad; continue; }

      if (first_d < 0) first_d = d;
      last_d = d;
      ++n;
      if (c.show) SERIAL_ECHOLNPGM("  ", p_float_t(d, 1), "mm SG:", v);

      if (s.stats) s.stats->add(v);
      if (v < s.low) s.low = v;

      if (s.check) {
        int16_t pin;
        const bool diag = sg_diag(st, c.axis, pin);
        if (v <= s.expect_thr) { ++s.n_exp; if (diag) ++s.n_pin; }
        if (!v) ++s.n_zero;
        if (v > s.maxv) s.maxv = v;
        if (s.n_const != 0xFFFF && v == s.last) ++s.n_const;
        s.last = v;
      }

      if (s.level && sgtune::contact_seen(run, v, s.level)) {
        s.trip = v < s.level ? _MAX(prev, v) : prev; // The highest of the stalled readings that confirmed it
        s.tripped = true;
        motion.quickstop_stepper();   // Same as M410. Resyncs the position as well.
        break;
      }
      if (v < s.level) prev = v;
    }

    s.moved = ABS(stepper.position(c.axis) - p0) / c.spm;
    if (n > 1) { c.cruise_mm += last_d - first_d; c.cruise_n += n - 1; }

    if (s.tripped) return SG_TRIPPED;
    return (s.moved < len - 0.5f && !endstop) ? SG_ABORTED : SG_DONE;
  }

  // Plain move, nothing sampled
  template<class TMC>
  static SGEnd sg_go(TMC &st, SGCtx &c, const float dist, const bool endstop=false) {
    SGSeek s = {};
    return sg_move(st, c, dist, s, endstop);
  }

  static void sg_pause() { safe_delay(sg_pause_ms); }

  // ---- Scoped state

  /**
   * Set up StallGuard as G28 does for the axis (see Motion::do_homing_move), with the endstops
   * not allowed to abort anything. Put everything back in the destructor, whatever the exit.
   * The axis is left unhomed, as its position is no longer known.
   */
  template<class TMC>
  class TemporaryStallGuardTuning {
    TMC &st;
    const AxisEnum axis;
    const int16_t old_thr;
    sensorless_t stealth;
    public:
      TemporaryStallGuardTuning(TMC &s, const AxisEnum a) : st(s), axis(a), old_thr(s.homing_threshold()) {
        TERN_(IMPROVE_HOMING_RELIABILITY, planner.enable_stall_prevention(true));
        stealth = motion.sensorless_axis_homing_start(axis);
        #if SENSORLESS_STALLGUARD_DELAY
          safe_delay(SENSORLESS_STALLGUARD_DELAY);
        #endif
      }
      ~TemporaryStallGuardTuning() {
        planner.synchronize();
        endstops.enable(false);
        endstops.hit_on_purpose();
        motion.sensorless_axis_homing_end(axis, stealth);
        st.homing_threshold(old_thr);
        TERN_(SPI_ENDSTOPS, endstops.clear_endstop_state());
        TERN_(IMPROVE_HOMING_RELIABILITY, planner.enable_stall_prevention(false));
        #if SENSORLESS_STALLGUARD_DELAY
          safe_delay(SENSORLESS_STALLGUARD_DELAY);
        #endif
        motion.set_current_from_steppers_for_axis(ALL_AXES_ENUM);
        motion.sync_plan_position();
        motion.set_axis_never_homed(axis);
      }
  };

  // ---- Reports

  static void sg_report_stats(FSTR_P const label, const sgtune::Stats &s) {
    SERIAL_ECHOPGM("  ", label, ": n=", s.n);
    if (s.n) SERIAL_ECHOPGM(" min=", s.lowest(), " mean=", s.mean(), " max=", s.highest());
    SERIAL_EOL();
  }

  /**
   * Phase 0: Is the whole signal path working? Run at the most sensitive threshold,
   * where StallGuard should flag a stall all the time while the axis moves.
   * Returns true if the tuning can go on. Never moves farther toward the end than D.
   */
  template<class TMC>
  static bool sg_signal_check(TMC &st, SGCtx &c, const SGParams &p, const sgtune::Driver &drv) {
    SERIAL_ECHOLNPGM("Signal check at the most sensitive threshold...");

    // (a) Driver communication: does it take a write?
    const int16_t ifcnt0 = sg_ifcnt(st);
    const int16_t max_sens = drv.inverted ? drv.thr_min : drv.thr_max;
    st.homing_threshold(max_sens);
    const int16_t ifcnt1 = sg_ifcnt(st);
    if (ifcnt0 >= 0 && ((ifcnt1 - ifcnt0) & 0xFF) < 1) {
      SERIAL_ECHOLNPGM("?(a) Driver did not count the threshold write (IFCNT ", ifcnt0, " > ", ifcnt1, "). UART writes are not reaching it.");
      return false;
    }

    int16_t pin;
    const bool rest = sg_diag(st, c.axis, pin);
    uint16_t v0 = 0;
    if (!sg_read(st, v0)) { SERIAL_ECHOLNPGM("?(a) Driver does not answer reads."); return false; }

    // (b) and (c): Move away from the end, reading both the load and the stall signal
    SGSeek s = {};
    s.check = true;
    s.expect_thr = drv.inverted ? 0 : float(max_sens) * drv.factor;
    if (sg_move(st, c, -c.to_end * p.travel, s) != SG_DONE) return false;

    SERIAL_ECHOPGM("  Rest: stall signal ", rest ? F("ACTIVE") : F("inactive"), ". Cruise: ", s.n_exp, " readings under stall level,");
    SERIAL_ECHOLNPGM(" stall signal on ", s.n_pin, ", max SG ", s.maxv, ", zeros ", s.n_zero, ", bad reads ", c.bad, "/", c.reads);
    if (pin >= 0) SERIAL_ECHOLNPGM("  Stall pin ", pin);

    if (c.reads < 10 || c.bad * 4 > c.reads || !s.maxv || s.maxv > drv.max_result) {
      SERIAL_ECHOLNPGM("?(b) SG_RESULT is not plausible (no readings, read errors, all zero, or out of range). Check the driver UART/SPI.");
      return false;
    }

    if (s.n_exp < 5 && drv.inverted) {
      // StallGuard2 reaches 0 only under real load, so free running proves nothing about the signal
      SERIAL_ECHOLNPGM("  The stall signal could not be checked in free space (StallGuard2 needs load to reach 0).");
      c.reads = c.bad = 0; c.read_us = 0; c.cruise_mm = 0; c.cruise_n = 0;
      return true;
    }
    if (s.n_exp < 5) {
      SERIAL_ECHOLNPGM("?At the most sensitive threshold the load never fell under the stall level, so the signal path cannot be judged. Raise the homing current (M920) or run slower.");
      return false;
    }

    if (s.n_pin * 5 < s.n_exp) {
      SERIAL_ECHOLNPGM("?(c) Stall signal not reaching the endstop pin: SG_RESULT is readable and below the stall level, but the pin stayed inactive. Check the DIAG jumper / wiring, TCOOLTHRS and stealthChop state, and the endstop pin and polarity (ENDSTOP_HIT_STATE).");
      SERIAL_ECHOLNPGM("No threshold is recommended.");
      return false;
    }

    // (c2) Does Marlin act on it? Come back toward the end with the endstops live. The move
    // should stop almost at once. If not, it simply returns to where it started: no farther.
    endstops.hit_on_purpose();
    endstops.enable(true);
    SGSeek e = {};
    const SGEnd r = sg_move(st, c, c.to_end * p.travel, e, true);
    endstops.enable(false);
    const bool hit = endstops.trigger_state() != 0;
    endstops.hit_on_purpose();
    if (r == SG_ABORTED || (!hit && e.moved < p.travel - 0.5f)) return false;
    SERIAL_ECHOLNPGM("  Endstop test: ", hit ? F("stopped") : F("DID NOT STOP"), " after ", p_float_t(e.moved, 1), "mm of ", p_float_t(p.travel, 1));
    if (!hit) {
      SERIAL_ECHOLNPGM("?(c) Stall signal not reaching the endstop pin: the pin is active but Marlin's endstop handling did not stop the move (endstop interrupt, hit state or pin mapping).");
      SERIAL_ECHOLNPGM("No threshold is recommended.");
      return false;
    }
    if (e.moved < 0.01f) SERIAL_ECHOLNPGM("  Note: stopped before moving. The stall signal may already be active at rest.");

    // Finish the leg back to where it started
    if (e.moved < p.travel - 0.5f) {
      sg_pause();
      if (sg_go(st, c, c.to_end * (p.travel - e.moved)) != SG_DONE) return false;
    }
    SERIAL_ECHOLNPGM("  Signal path OK.");
    c.reads = c.bad = 0; c.read_us = 0; c.cruise_mm = 0; c.cruise_n = 0;
    return true;
  }

  // ---- Conditions for StallGuard to work

  /**
   * Report, and check, what the datasheets say StallGuard needs. Returns false if it cannot work.
   *
   * - TMC2209 datasheet 1.09 sec. 11.2: DIAG is "only enabled in StealthChop mode, and when
   *   TCOOLTHRS >= TSTEP > TPWMTHRS". TMC2240 datasheet (StallGuard4): the same. Above the
   *   Hybrid Threshold (TPWMTHRS) the driver is in spreadCycle and StallGuard4 does not work.
   * - TMC2209 sec. 11.5: "operates best at medium motor velocities. Very low motor velocities
   *   (for many motors well below one revolution per second) generate low back EMF and make
   *   the measurement unstable". The TMC2240 datasheet says "less than 1 rps".
   * - Klipper docs (Sensorless Homing): "For very slow speeds (less than 10 RPM) ... the TMC
   *   cannot reliably detect motor stalls", and a good starting point is one revolution per
   *   two seconds (30 RPM).
   * There is no RPM figure in the datasheets for the best speed or for the upper limit (back EMF
   * approaching the supply voltage), so this only warns about speeds that are known to be too slow.
   */
  template<class TMC>
  static bool sg_conditions(TMC &st, const SGCtx &c, const SGParams &p, const sgtune::Driver &drv, const float accel) {
    UNUSED(accel);

    // Speed in RPM. One revolution is full_steps * microsteps microsteps.
    const uint16_t usteps = st.microsteps();
    const float mm_per_rev = float(p.full_steps) * usteps / c.spm,
                rpm = c.fr / mm_per_rev * 60;
    SERIAL_ECHOLNPGM("  Speed ", p_float_t(c.fr, 1), "mm/s = ", p_float_t(rpm, 1), "RPM (", p.full_steps, " full steps x ", usteps, " microsteps / ", p_float_t(c.spm, 2), " steps/mm = ", p_float_t(mm_per_rev, 1), "mm/rev)");
    if (rpm < 10)
      SERIAL_ECHOLNPGM("  Warning: under 10 RPM StallGuard is unreliable (Klipper docs). Raise the homing feedrate (M210).");
    else if (rpm < 60)
      SERIAL_ECHOLNPGM("  Note: under 1 rev/s (60 RPM) the datasheets say the reading may be unstable. Klipper suggests 30 RPM as a starting point.");

    // Motion
    #if HAS_JUNCTION_DEVIATION
      SERIAL_ECHOLNPGM("  Acceleration ", p_float_t(planner.settings.travel_acceleration, 0), " (limit ", planner.settings.max_acceleration_mm_per_s2[c.axis], ")mm/s2, junction deviation ", p_float_t(planner.junction_deviation_mm, 3), "mm");
    #else
      SERIAL_ECHOLNPGM("  Acceleration ", p_float_t(planner.settings.travel_acceleration, 0), " (limit ", planner.settings.max_acceleration_mm_per_s2[c.axis], ")mm/s2, jerk ", p_float_t(planner.max_jerk[c.axis], 1), "mm/s");
    #endif

    if (drv.inverted) return true;    // StallGuard2 works in spreadCycle at any speed

    // StallGuard4 only works in stealthChop, below the Hybrid Threshold
    #if HAS_STEALTHCHOP
      if (!st.get_stealthChop()) {
        SERIAL_ECHOLNPGM("?The driver is in spreadCycle while homing: StallGuard4 does not work. Not moving.");
        return false;
      }
    #endif
    #if ENABLED(HYBRID_THRESHOLD)
      const uint32_t hybrid = st.get_pwm_thrs();   // mm/s, 0 = stay in stealthChop
      if (hybrid)
        SERIAL_ECHOLNPGM("  Hybrid threshold while homing: ", hybrid, "mm/s");
      else
        SERIAL_ECHOLNPGM("  Hybrid threshold while homing: none (stays in stealthChop)");
      if (hybrid && c.fr >= hybrid) {
        SERIAL_ECHOLNPGM("?The driver switches to spreadCycle above ", hybrid, "mm/s, under the test speed. Set HOMING_HYBRID_THRESHOLD for this axis (M913 H) above the homing feedrate, or 0. Not moving.");
        return false;
      }
    #endif
    return true;
  }

  // ---- The tuning run

  template<class TMC>
  static void sg_run(TMC &st, const AxisEnum axis, const SGParams &p, const sgtune::Driver &drv, int16_t &rec_thr, bool &have_rec) {
    const int16_t cur_thr = st.homing_threshold();
    have_rec = false;

    SGCtx c = {};
    c.axis = axis;
    c.to_end = (axis == X_AXIS) ? X_HOME_DIR : Y_HOME_DIR;
    c.spm = planner.settings.axis_steps_per_mm[axis];
    c.fr = _MIN(float(motion.homing_feedrate(axis)), planner.settings.max_feedrate_mm_s[axis]);
    c.show = p.show;

    const float accel = _MAX(1.0f, _MIN(float(planner.settings.travel_acceleration), float(planner.settings.max_acceleration_mm_per_s2[axis])));
    c.zone = 1.5f * sq(c.fr) / (2 * accel) + 2.0f;

    // G28 ignores stalls below a set speed with StallGuard4 on the TMC2209
    c.armed = drv.factor == 2 ? sq(c.fr * stallguard_min_speed) / (2 * accel) : 0;
    tmc_set_stallguard_speed(st, c.fr);

    // Defaults and limits that depend on the acceleration
    SGParams q = p;
    if (!q.travel) q.travel = _MAX(sg_def_travel, 2 * c.zone + 8);
    if (!q.backoff) q.backoff = c.zone + 6;
    if (q.travel < 2 * c.zone + 4) { SERIAL_ECHOLNPGM("?D too short for this speed and acceleration (need at least ", p_float_t(2 * c.zone + 4, 1), "mm)."); return; }
    if (q.backoff < c.zone + 3)    { SERIAL_ECHOLNPGM("?B too short for this speed and acceleration (need at least ", p_float_t(c.zone + 3, 1), "mm)."); return; }

    const bool ftm = ENABLED(NO_STANDARD_MOTION) || TERN0(FT_MOTION, ftMotion.cfg.active);
    SERIAL_ECHOPGM("M49 ", C(AXIS_CHAR(axis)), ": ", ftm ? F("FT Motion") : F("Standard Motion"));
    SERIAL_ECHOLNPGM(", ", p_float_t(c.fr, 1), "mm/s, accel ", p_float_t(accel, 0), "mm/s2, ", st.getMilliamps(), "mA, threshold ", cur_thr);
    SERIAL_ECHOLNPGM("  Cruise readings skip ", p_float_t(c.zone, 1), "mm at each end of a move. D=", p_float_t(q.travel, 1), " R=", p_float_t(q.reach, 1), " B=", p_float_t(q.backoff, 1));

    //
    // Conditions that make StallGuard valid at this speed
    //
    if (!sg_conditions(st, c, q, drv, accel)) return;

    //
    // Phase 0: The signal path
    //
    if (!sg_signal_check(st, c, q, drv)) return;
    st.homing_threshold(cur_thr);
    sg_pause();

    //
    // Phase 1: Free running
    //
    sgtune::Stats toward, away, ramp;
    uint16_t ramp_pin = 0;
    for (uint8_t i = 0; i < q.passes; i++) {
      SGSeek sa = {}, st_ = {};
      sa.stats = &away;
      st_.stats = &toward;
      st_.ramp = &ramp;
      if (sg_move(st, c, -c.to_end * q.travel, sa) != SG_DONE) { SERIAL_ECHOLNPGM("Aborted."); return; }
      sg_pause();
      if (sg_move(st, c, c.to_end * q.travel, st_) != SG_DONE) { SERIAL_ECHOLNPGM("Aborted."); return; }
      ramp_pin += st_.ramp_pin;
      sg_pause();
    }

    SERIAL_ECHOLNPGM("Free running:");
    sg_report_stats(F("away from end"), away);
    sg_report_stats(F("toward end   "), toward);
    sg_report_stats(F("near speed   "), ramp);
    if (ramp_pin || sgtune::ramp_stalls(drv, ramp, cur_thr))
      SERIAL_ECHOLNPGM("  Warning: stall signal on ", ramp_pin, " of ", ramp.n, " readings near full speed at threshold ", cur_thr, ". Homing may stop early.");
    if (c.reads && c.cruise_n) {
      const uint32_t us_each = c.read_us / c.reads;
      SERIAL_ECHOLNPGM("  ", c.reads, " reads of ", us_each / 1000, ".", (us_each / 100) % 10, "ms (", c.bad, " bad): one reading per ", p_float_t(c.cruise_mm / c.cruise_n, 2), "mm at ", p_float_t(c.fr, 1), "mm/s");
    }

    const uint16_t level = sgtune::contact_level(toward);
    if (toward.n < sgtune::min_free_samples || !level || toward.mean() < sgtune::min_signal) {
      if (toward.n < sgtune::min_free_samples)
        SERIAL_ECHOLNPGM("Too few readings. Use a longer D or more passes (P).");
      else
        SERIAL_ECHOLNPGM("The free-running load is at or near zero: StallGuard has no signal here. Try a higher homing current (M920) or a lower homing feedrate (M210).");
      return;
    }

    //
    // Phase 2: Contact. Stop on the MEASURED load, never on the DIAG pin.
    //
    sgtune::Contacts contacts;
    float reach = q.reach, last_moved = 0;
    for (uint8_t i = 0; i < q.contacts; i++) {
      SGSeek k = {};
      k.level = level;
      const SGEnd r = sg_move(st, c, c.to_end * reach, k);
      if (r == SG_ABORTED) { SERIAL_ECHOLNPGM("Aborted."); return; }
      if (r == SG_TRIPPED) {
        contacts.add(k.trip, k.low);
        SERIAL_ECHOLNPGM("  Contact ", i + 1, " after ", p_float_t(k.moved, 1), "mm: stalled at SG ", k.trip, ", lowest ", k.low);
        last_moved = k.moved;
        sg_pause();
        if (sg_go(st, c, -c.to_end * q.backoff) != SG_DONE) { SERIAL_ECHOLNPGM("Aborted."); return; }
        sg_pause();
        reach = q.backoff + c.zone + sg_grind_mm;      // The end is now known to be about B away
      }
      else {
        if (i)
          SERIAL_ECHOLNPGM("  Missed: the load did not fall below ", level, " within ", p_float_t(reach, 1), "mm, where the end was expected.");
        else
          SERIAL_ECHOLNPGM("  No contact within ", p_float_t(reach, 1), "mm (the last ", p_float_t(c.zone, 1), "mm are not watched). The end may be farther than R, or the stall was not seen.");
        // Back off only B: the axis may have lost steps, and the way away has no known limit
        if (sg_go(st, c, -c.to_end * q.backoff) != SG_DONE) { SERIAL_ECHOLNPGM("Aborted."); return; }
        SERIAL_ECHOLNPGM("  The axis is left close to its end. Move it by hand.");
        break;
      }
    }
    UNUSED(last_moved);

    //
    // Phase 3: Decide
    //
    const sgtune::Result res = sgtune::recommend(drv, toward, contacts, cur_thr);
    SERIAL_ECHOLNPGM("Contacts: ", contacts.n, ", weakest contact fell to ", contacts.low_hi, ", free-running minimum ", toward.lowest());
    rec_thr = res.threshold;
    switch (res.verdict) {
      case sgtune::VERDICT_NEED_DATA:
        SERIAL_ECHOLNPGM("Not enough data: need ", sgtune::min_contacts, " contacts with the load falling. Park closer to the end (R) or use a higher homing current (M920).");
        return;
      case sgtune::VERDICT_NO_SIGNAL:
        SERIAL_ECHOLNPGM("Free-running load reaches zero. No threshold avoids false stalls at this speed and current. Lower the homing feedrate (M210) or raise the homing current (M920).");
        return;
      case sgtune::VERDICT_OVERLAP:
        SERIAL_ECHOLNPGM("Free-running and stalled readings overlap (or the threshold cannot move farther). Lower the homing feedrate (M210) and/or raise the homing current (M920), then run M49 again.");
        return;
      case sgtune::VERDICT_LESS:
      case sgtune::VERDICT_MORE:
        SERIAL_ECHOLNPGM("StallGuard2 reading shifts with SGT, so only a direction can be given: ", res.verdict == sgtune::VERDICT_LESS ? F("less") : F("more"), " sensitive. Apply it and run M49 again.");
        break;
      case sgtune::VERDICT_MARGINAL:
        SERIAL_ECHOLNPGM("Weak separation: the margins are within the free-running noise. Better with a lower feedrate or higher current.");
        break;
      case sgtune::VERDICT_GOOD:
        SERIAL_ECHOLNPGM("Separated.");
        break;
    }
    if (!drv.inverted)
      SERIAL_ECHOLNPGM("  Stall level SG ", res.level, " (", res.threshold, " x ", drv.factor, "), margin ", res.margin_free, " above it in free running, ", res.margin_stall, " below it when stalled");
    if (sgtune::ramp_stalls(drv, ramp, res.threshold))
      SERIAL_ECHOLNPGM("  Warning: the load falls to ", ramp.lowest(), " while speeding up, so homing may stop early with this threshold.");
    SERIAL_ECHOLNPGM("Recommended: M914 ", C(AXIS_CHAR(axis)), "", res.threshold);

    //
    // Phase 4: Verify with the real endstops
    //
    if (q.verify && res.verdict != sgtune::VERDICT_LESS && res.verdict != sgtune::VERDICT_MORE && contacts.n) {
      st.homing_threshold(res.threshold);
      sg_pause();
      uint8_t ok = 0, fals = 0, miss = 0;
      for (uint8_t i = 0; i < q.verify; i++) {
        const float len = q.backoff + sg_grind_mm;
        endstops.hit_on_purpose();
        endstops.enable(true);
        SGSeek e = {};
        const SGEnd r = sg_move(st, c, c.to_end * len, e, true);
        endstops.enable(false);
        const bool hit = endstops.trigger_state() != 0;
        endstops.hit_on_purpose();
        if (r == SG_ABORTED || (!hit && e.moved < len - 0.5f)) { SERIAL_ECHOLNPGM("Aborted."); return; }
        if (!hit)                                    { ++miss; SERIAL_ECHOLNPGM("  Verify ", i + 1, ": MISSED, pushed ", p_float_t(e.moved, 1), "mm"); }
        else if (e.moved < q.backoff - sg_false_mm)  { ++fals; SERIAL_ECHOLNPGM("  Verify ", i + 1, ": FALSE trigger after ", p_float_t(e.moved, 1), "mm"); }
        else                                         { ++ok;   SERIAL_ECHOLNPGM("  Verify ", i + 1, ": detected after ", p_float_t(e.moved, 1), "mm"); }
        sg_pause();
        if (sg_go(st, c, -c.to_end * e.moved) != SG_DONE) { SERIAL_ECHOLNPGM("Aborted."); return; }
        sg_pause();
        if (miss) break;     // Don't keep pushing on a miss
      }
      SERIAL_ECHOLNPGM("Verify: ", ok, " detected, ", fals, " false, ", miss, " missed");
      if (fals || miss) return;   // Don't apply a threshold that failed
    }

    have_rec = true;
  }

  // Entry for an axis whose driver type is known. Return true if 'rec' is a threshold to use.
  template<class TMC>
  static bool sg_tune(TMC &st, const AxisEnum axis, const SGParams &p, int16_t &rec) {
    const sgtune::Driver drv = sg_driver(st);
    if (!drv.max_result) { SERIAL_ECHOLNPGM(GCODE_ERR_MSG("This driver has no StallGuard readout (TMC2660 is not supported).")); return false; }

    // Nothing is touched, and nothing moves, unless the driver answers. M914 and M122 only
    // show Marlin's shadow copy of the write-only threshold, so they prove nothing.
    const uint8_t conn = st.test_connection();
    if (conn) {
      SERIAL_ECHOLNPGM(GCODE_ERR_MSG("Driver does not answer (all lines "), conn == 1 ? F("HIGH") : F("LOW"), "). Check M122, the driver UART wiring and TMC serial setup. Not moving.");
      return false;
    }

    bool have = false;
    TemporaryStallGuardTuning<TMC> temp_sg(st, axis);
    sg_run(st, axis, p, drv, rec, have);
    return have;
  }

} // namespace

#endif // HAS_STALLGUARD_LOAD_TUNING

void GcodeSuite::M49() {
  // Other axis names may match a parameter (e.g., A, B, C), so only look for X and Y
  const bool seen_x = parser.seen_test('X'), seen_y = parser.seen_test('Y');
  if (seen_x == seen_y) { SERIAL_ECHOLNPGM(GCODE_ERR_MSG("Specify one axis, X or Y.")); return; }
  const AxisEnum axis = seen_x ? X_AXIS : Y_AXIS;
  const bool apply = parser.seen_test('A');

  if (marlin.printingIsActive()) { SERIAL_ECHOLNPGM(GCODE_ERR_MSG("Not while printing.")); return; }

  #if HAS_STALLGUARD_LOAD_TUNING

    SGParams p = {
      parser.floatval('D', 0), parser.floatval('R', sg_def_reach), parser.floatval('B', 0),
      parser.ushortval('F', 200), parser.byteval('P', 2), parser.byteval('C', 3), parser.byteval('V', 0),
      parser.seen_test('S')
    };

    if (p.travel < 0 || p.travel > sg_max_travel || !WITHIN(p.reach, 5, sg_max_travel) || p.backoff < 0 || p.backoff > sg_max_travel) {
      SERIAL_ECHOLNPGM(GCODE_ERR_MSG("D, R or B out of range (R 5-100, others 0-100mm)."));
      return;
    }
    if (!WITHIN(p.full_steps, 20, 800)) {
      SERIAL_ECHOLNPGM(GCODE_ERR_MSG("F (full steps per revolution) should be 200 or 400."));
      return;
    }
    if (!WITHIN(p.passes, 1, 10) || !WITHIN(p.contacts, 2, 8) || p.verify > 10) {
      SERIAL_ECHOLNPGM(GCODE_ERR_MSG("P (1-10), C (2-8) or V (0-10) out of range."));
      return;
    }

  #else

    const float distance = parser.floatval('D');
    if (!WITHIN(distance, 0, 100)) {
      SERIAL_ECHOLNPGM(GCODE_ERR_MSG("D out of range (0-100mm)."));
      return;
    }

  #endif

  const bool sensorless = axis == X_AXIS ? ENABLED(X_SENSORLESS) : ENABLED(Y_SENSORLESS);
  if (!sensorless) { SERIAL_ECHOLNPGM(GCODE_ERR_MSG("That axis has no sensorless-capable driver.")); return; }

  planner.synchronize();
  reset_stepper_timeout();

  int16_t rec = 0;
  bool have = false;
  {
    // Tune under the same conditions as G28. All restored at the end of this scope.
    TERN_(FT_MOTION, FTM_DISABLE_IN_SCOPE());
    TERN_(HAS_LEVELING, TEMPORARY_BED_LEVELING_STATE(false));
    TERN_(HAS_HOMING_CURRENT, const TemporaryHomingCurrent temp_current(axis));
    TERN_(HOMING_HYBRID_THRESHOLD, const TemporaryHomingHybridThreshold temp_hybrid_thrs(axis));
    const TemporaryGlobalEndstopsState temp_endstops(false);

    #if HAS_STALLGUARD_LOAD_TUNING
      switch (axis) {
        default: break;
        #if X_SENSORLESS
          case X_AXIS: have = sg_tune(stepperX, axis, p, rec); break;
        #endif
        #if Y_SENSORLESS
          case Y_AXIS: have = sg_tune(stepperY, axis, p, rec); break;
        #endif
      }
    #else
      TERN_(IMPROVE_HOMING_RELIABILITY, planner.enable_stall_prevention(true));
      have = stallguard_tuner.tune_axis(axis, distance, rec);
      TERN_(IMPROVE_HOMING_RELIABILITY, planner.enable_stall_prevention(false));
      if (have) {
        SERIAL_ECHOLNPGM("Recommended: M914 ", C(AXIS_CHAR(axis)), "", rec);
        SERIAL_ECHOLNPGM("Not tested against the end of the axis. Be ready to stop the machine when it homes.");
      }
      else
        SERIAL_ECHOLNPGM("No threshold found.");
    #endif
  }

  // Show the outcome on the LCD. The details are only reported to serial.
  if (have)
    ui.status_printf(0, F("Stall tune: M914 %c%i"), AXIS_CHAR(axis), int(rec));
  else
    ui.set_status(F("Stall tune failed. See serial."));

  // Everything is back to normal here. Apply the same way the user would.
  if (have && apply) {
    MString<20> cmd(F("M914 "), C(AXIS_CHAR(axis)), rec);
    SERIAL_ECHOLN(&cmd);
    process_subcommands_now(&cmd);
  }
  SERIAL_ECHOLNPGM("", C(AXIS_CHAR(axis)), " is now unhomed. Home it before use.");
}

#endif // STALLGUARD_TUNING
