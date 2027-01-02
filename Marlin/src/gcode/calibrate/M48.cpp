/**
 * Marlin 3D Printer Firmware
 * Copyright (c) 2020 MarlinFirmware [https://github.com/MarlinFirmware/Marlin]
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

#if ANY(Z_MIN_PROBE_REPEATABILITY_TEST, AXIS_ENDSTOP_REPEATABILITY_TEST)

#include "../gcode.h"
#include "../../module/motion.h"

#include "../../feature/bedlevel/bedlevel.h"

#if ENABLED(Z_MIN_PROBE_REPEATABILITY_TEST)
  #include "../../module/probe.h"
  #include "../../lcd/marlinui.h"
  #if HAS_PTC
    #include "../../feature/probe_temp_comp.h"
  #endif
#endif

#if ANY(HAS_LEVELING, AXIS_ENDSTOP_REPEATABILITY_TEST)
  #include "../../module/planner.h"
#endif

#if ENABLED(FT_MOTION)
  #include "../../module/ft_motion.h"
#endif

#if ENABLED(AXIS_ENDSTOP_REPEATABILITY_TEST)

  #include "../../MarlinCore.h"
  #include "../../module/endstops.h"

  #if ENABLED(BACKLASH_GCODE)
    #include "../../feature/backlash.h"
  #endif

  #ifndef AXIS_ENDSTOP_REPEATABILITY_MAX_OVERRUN
    #define AXIS_ENDSTOP_REPEATABILITY_MAX_OVERRUN 0.5f
  #endif

  static_assert(AXIS_ENDSTOP_REPEATABILITY_MAX_OVERRUN > 0, "AXIS_ENDSTOP_REPEATABILITY_MAX_OVERRUN must be positive.");

  // The endstop an axis homes to, or NUM_ENDSTOP_STATES if it has none
  static EndstopEnum m48_homing_endstop(const AxisEnum axis) {
    switch (axis) {
      #if (X_HOME_TO_MIN && USE_X_MIN) || (X_HOME_TO_MAX && USE_X_MAX)
        case X_AXIS: return TERN(X_HOME_TO_MIN, X_MIN, X_MAX);
      #endif
      #if (Y_HOME_TO_MIN && USE_Y_MIN) || (Y_HOME_TO_MAX && USE_Y_MAX)
        case Y_AXIS: return TERN(Y_HOME_TO_MIN, Y_MIN, Y_MAX);
      #endif
      #if (Z_HOME_TO_MIN && USE_Z_MIN) || (Z_HOME_TO_MAX && USE_Z_MAX)
        case Z_AXIS: return TERN(Z_HOME_TO_MIN, Z_MIN, Z_MAX);
      #endif
      default: return NUM_ENDSTOP_STATES;
    }
  }

  /**
   * Perform one synchronized single-axis move. No software limit clamping is
   * applied, so the caller must validate all targets.
   * When the move is expected to trigger the endstop, get the trigger position.
   */
  static bool m48_endstop_move(
    const AxisEnum axis, const float target, const feedRate_t fr_mm_s,
    const EndstopEnum expected, const bool must_trigger,
    float &trigger_position, FSTR_P &failure
  ) {
    endstops.hit_on_purpose();
    motion.position[axis] = target;
    motion.goto_current_position(fr_mm_s);
    planner.synchronize();

    if (!marlin.isRunning()) {
      failure = F("firmware stopped during movement");
      return false;
    }

    const Endstops::endstop_mask_t hits = endstops.trigger_state(), expected_mask = _BV(expected);

    if (!must_trigger && !hits) return true;

    if (must_trigger && hits == expected_mask)
      trigger_position = planner.triggered_position_mm(axis);
    else if (must_trigger && !(hits & expected_mask))
      failure = F("endstop did not trigger");
    else
      failure = F("unexpected endstop trigger");

    // The move may have stopped short of the target
    motion.set_current_from_steppers_for_axis(axis);
    motion.sync_plan_position();

    return !failure;
  }

  // M48 H: Homing endstop repeatability test. See M48 for parameters.
  static void m48_endstop_test() {
    if (!parser.seen('H')) {
      SERIAL_ECHOLNPGM(GCODE_ERR_MSG("(H) with X, Y, or Z is required."));
      return;
    }

    if (marlin.printJobOngoing() || marlin.printingIsPaused()) {
      SERIAL_ECHOLNPGM(GCODE_ERR_MSG("Not allowed during a print job."));
      return;
    }

    const bool select_x = parser.seen('X'),
               select_y = parser.seen('Y'),
               select_z = parser.seen('Z');

    if (uint8_t(select_x) + uint8_t(select_y) + uint8_t(select_z) != 1
        || parser.seenval('X') || parser.seenval('Y') || parser.seenval('Z')) {
      SERIAL_ECHOLNPGM(GCODE_ERR_MSG("Select one axis: X, Y, or Z (with no value)."));
      return;
    }

    const AxisEnum axis = select_x ? X_AXIS : select_y ? Y_AXIS : Z_AXIS;

    // With probe homing the position of a Z switch is unknown, so moving to it is unsafe
    if (TERN0(HOMING_Z_WITH_PROBE, axis == Z_AXIS)) {
      SERIAL_ECHOLNPGM(GCODE_ERR_MSG("Z homes with the probe, not an endstop."));
      return;
    }

    if (false
        || TERN0(DUAL_X_CARRIAGE, axis == X_AXIS)
        || TERN0(X_DUAL_ENDSTOPS, axis == X_AXIS)
        || TERN0(Y_DUAL_ENDSTOPS, axis == Y_AXIS)
        || TERN0(Z_MULTI_ENDSTOPS, axis == Z_AXIS)) {
      SERIAL_ECHOLNPGM(GCODE_ERR_MSG("Dual carriage and multiple endstops are unsupported."));
      return;
    }

    // Core axes share motors, so a partner's DIAG signal can register as a hit
    bool sensorless = false
      || TERN0(X_SENSORLESS, axis == X_AXIS)
      || TERN0(Y_SENSORLESS, axis == Y_AXIS)
      || TERN0(Z_SENSORLESS, axis == Z_AXIS);
    #if CORE_IS_XY
      if (axis != Z_AXIS && (ENABLED(X_SENSORLESS) || ENABLED(Y_SENSORLESS))) sensorless = true;
    #elif CORE_IS_XZ
      if (axis != Y_AXIS && (ENABLED(X_SENSORLESS) || ENABLED(Z_SENSORLESS))) sensorless = true;
    #elif CORE_IS_YZ
      if (axis != X_AXIS && (ENABLED(Y_SENSORLESS) || ENABLED(Z_SENSORLESS))) sensorless = true;
    #endif
    if (sensorless) {
      SERIAL_ECHOLNPGM(GCODE_ERR_MSG("Sensorless homing is unsupported."));
      return;
    }

    const EndstopEnum endstop = m48_homing_endstop(axis);
    if (endstop == NUM_ENDSTOP_STATES) {
      SERIAL_ECHOLNPGM(GCODE_ERR_MSG("No homing endstop on this axis."));
      return;
    }

    if (!motion.axis_was_homed(axis) || !motion.axis_is_trusted(axis)) {
      SERIAL_ECHOLNPGM(GCODE_ERR_MSG("Home the axis first."));
      return;
    }

    constexpr char valued_parameters[] = "DBFMSPRV";
    for (uint8_t i = 0; i < COUNT(valued_parameters) - 1; ++i) {
      const char c = valued_parameters[i];
      if (parser.seen(c) && !parser.has_value()) {
        SERIAL_ECHOLNPGM("?", C(c), " requires a value.");
        return;
      }
    }

    const float distance = parser.linearval('D', 4.0f),
                margin = parser.linearval('M', 2.0f);
    const feedRate_t forward_fr = parser.feedrateval('F', MMM_TO_MMS(240.0f)),
                     backward_fr = parser.feedrateval('B', MMM_TO_MMS(120.0f)),
                     approach_fr = parser.feedrateval('S', MMM_TO_MMS(30.0f));
    const int16_t cycles = parser.intval('R', 10),
                  samples = parser.intval('P', 10),
                  verbose = parser.intval('V', 1);

    if (!(distance > 0) || !(margin > 0)) {
      SERIAL_ECHOLNPGM(GCODE_ERR_MSG("(D)istance and (M)argin must be positive."));
      return;
    }
    if (!WITHIN(cycles, 0, 1000)) {
      SERIAL_ECHOLNPGM(GCODE_ERR_MSG("(R)epetitions implausible (0-1000)."));
      return;
    }
    if (!WITHIN(samples, 1, 50)) {
      SERIAL_ECHOLNPGM(GCODE_ERR_MSG("Sample size not plausible (1-50)."));
      return;
    }
    if (!WITHIN(verbose, 0, 3)) {
      SERIAL_ECHOLNPGM(GCODE_ERR_MSG("(V)erbose level implausible (0-3)."));
      return;
    }
    const float max_fr = planner.settings.max_feedrate_mm_s[axis];
    if (!(forward_fr > 0 && forward_fr <= max_fr)
        || !(backward_fr > 0 && backward_fr <= max_fr)
        || !(approach_fr > 0 && approach_fr <= max_fr)) {
      SERIAL_ECHOLNPGM(GCODE_ERR_MSG("Speeds must be positive and within the axis maximum."));
      return;
    }

    const int8_t hdir = motion.home_dir(axis);

    // Positions relative to a trigger point. Away from the endstop is -hdir.
    float margin_position, far_position, approach_target;
    auto set_targets = [&](const float trigger) {
      margin_position = trigger - hdir * margin;
      far_position = margin_position - hdir * distance;
      approach_target = trigger + hdir * float(AXIS_ENDSTOP_REPEATABILITY_MAX_OVERRUN);
      if (hdir < 0 ? far_position <= motion.base_max_pos(axis) : far_position >= motion.base_min_pos(axis)) return true;
      SERIAL_ECHOLNPGM(GCODE_ERR_MSG("(M) plus (D) exceeds the axis travel."));
      return false;
    };

    // Start from the position where homing expects the endstop
    if (!set_targets(motion.base_home_pos(axis) + TERN0(HAS_HOME_OFFSET, motion.home_offset[axis]))) return;

    const feedRate_t away_fr = hdir < 0 ? forward_fr : backward_fr,
                     toward_fr = hdir < 0 ? backward_fr : forward_fr;

    if (verbose) {
      SERIAL_ECHOLNPGM("M48 Endstop Repeatability Test");
      SERIAL_ECHOPGM("Endstop: ", C(AXIS_CHAR(axis)));
      SERIAL_ECHOLN(hdir < 0 ? F("_MIN") : F("_MAX"));
      SERIAL_ECHOLNPGM("Distance: ", p_float_t(distance, 3));
      SERIAL_ECHOLNPGM("Exercise cycles/sample: ", cycles);
      SERIAL_ECHOLNPGM("Forward speed (mm/min): ", p_float_t(MMS_TO_MMM(forward_fr), 1));
      SERIAL_ECHOLNPGM("Backward speed (mm/min): ", p_float_t(MMS_TO_MMM(backward_fr), 1));
      SERIAL_ECHOLNPGM("Endstop margin: ", p_float_t(margin, 3));
      SERIAL_ECHOLNPGM("Measurement speed (mm/min): ", p_float_t(MMS_TO_MMM(approach_fr), 1));
      SERIAL_ECHOLNPGM("Samples: ", samples);
      // Without BACKLASH_GCODE the compensation can't be turned off
      TERN_(BACKLASH_COMPENSATION, SERIAL_ECHOLNPGM("Backlash compensation: ", TERN(BACKLASH_GCODE, "OFF", "ON")));
    }

    planner.synchronize();

    // Use standard motion, as for homing
    TERN_(FT_MOTION, FTM_DISABLE_IN_SCOPE());

    #if HAS_LEVELING
      const bool leveling_was_active = planner.leveling_active;
      set_bed_leveling_enabled(false);
    #endif
    #if ENABLED(BACKLASH_GCODE)
      const uint8_t saved_backlash_correction = backlash.get_correction_uint8();
      backlash.set_correction_uint8(0);
    #endif
    #if HAS_BED_PROBE
      const bool probe_was_enabled = endstops.z_probe_enabled;
      endstops.enable_z_probe(false);
    #endif

    motion.remember_feedrate_scaling_off();

    bool test_ok = true;
    FSTR_P failure = nullptr;
    int16_t completed_samples = 0;
    float trigger_position = 0,
          origin = 0,           // Trigger position of the initial approach
          mean = 0,
          sum_squared_delta = 0,
          minimum = 999999.0f,
          maximum = -999999.0f;

    {
      const TemporaryGlobalEndstopsState enable_endstops(true);

      auto move_to = [&](const float target, const feedRate_t fr_mm_s) {
        return m48_endstop_move(axis, target, fr_mm_s, endstop, false, trigger_position, failure);
      };

      auto release = [&]() {
        if (!move_to(margin_position, away_fr)) return false;
        endstops.resync();
        if (!endstops.state(endstop)) return true;
        failure = F("endstop did not release at the margin");
        return false;
      };

      auto approach = [&]() {
        return m48_endstop_move(axis, approach_target, approach_fr, endstop, true, trigger_position, failure);
      };

      // Get a reference without homing, so the coordinate system is unchanged
      test_ok = release() && approach();

      if (test_ok) {
        origin = trigger_position;
        test_ok = set_targets(motion.position[axis]);
        if (!test_ok) failure = F("travel limit");
        else if (verbose > 1) SERIAL_ECHOLNPGM("Initial reference acquired");
      }

      for (int16_t sample = 0; test_ok && sample < samples; ++sample) {
        if (verbose > 1) SERIAL_ECHOLNPGM("Starting sample ", sample + 1, " of ", samples);

        test_ok = release();

        for (int16_t cycle = 0; test_ok && cycle < cycles; ++cycle) {
          test_ok = move_to(far_position, away_fr) && move_to(margin_position, toward_fr);
          if (test_ok && verbose > 2)
            SERIAL_ECHOLNPGM("  cycle ", cycle + 1, " of ", cycles);
        }

        if (test_ok) test_ok = approach();

        if (test_ok) {
          const float measured = trigger_position - origin;
          ++completed_samples;
          NOMORE(minimum, measured);
          NOLESS(maximum, measured);
          const float delta = measured - mean;
          mean += delta / completed_samples;
          sum_squared_delta += delta * (measured - mean);

          if (verbose) {
            SERIAL_ECHO(completed_samples, F(" of "), samples, F(": trigger position: "), p_float_t(measured, 6));
            if (verbose > 2) SERIAL_ECHOPGM(" absolute: ", p_float_t(trigger_position, 6));
            SERIAL_EOL();
          }
        }
      }

      // Leave the tested axis off the switch
      if (test_ok) test_ok = move_to(margin_position, away_fr);
    }

    motion.restore_feedrate_and_scaling();
    TERN_(HAS_BED_PROBE, endstops.enable_z_probe(probe_was_enabled));
    TERN_(BACKLASH_GCODE, backlash.set_correction_uint8(saved_backlash_correction));
    TERN_(HAS_LEVELING, set_bed_leveling_enabled(leveling_was_active));

    if (test_ok) {
      SERIAL_ECHOLNPGM("Finished!");
      SERIAL_ECHOPGM("Mean: ", p_float_t(mean, 6));
      SERIAL_ECHOPGM(" Min: ", p_float_t(minimum, 6));
      SERIAL_ECHOPGM(" Max: ", p_float_t(maximum, 6));
      SERIAL_ECHOLNPGM(" Range: ", p_float_t(maximum - minimum, 6));
      SERIAL_ECHOLNPGM("Standard Deviation: ", p_float_t(SQRT(sum_squared_delta / completed_samples), 6));
    }
    else {
      SERIAL_ECHOLNPGM(GCODE_ERR_MSG("Test aborted: "), failure);
      SERIAL_ECHOLNPGM("Completed samples: ", completed_samples, " / ", samples);
    }

    endstops.hit_on_purpose();
    motion.destination = motion.position;
    motion.report_position();
  }

#endif // AXIS_ENDSTOP_REPEATABILITY_TEST

/**
 * M48: Repeatability measurement of the Z probe or a homing endstop.
 *
 * Z probe test (Requires Z_MIN_PROBE_REPEATABILITY_TEST):
 *   M48 <P#> <X#> <Y#> <V#> <E> <L#> <S> <C#>
 *     P = Number of sampled points (4-50, default 10)
 *     X = Sample X position
 *     Y = Sample Y position
 *     V = Verbose level (0-4, default=1)
 *     E = Engage Z probe for each reading
 *     L = Number of legs of movement before probe
 *     S = Schizoid (Or Star if you prefer)
 *     C = Enable probe temperature compensation (0 or 1, default 1)
 *
 * This function requires the machine to be homed before invocation.
 *
 * Homing endstop test (Requires AXIS_ENDSTOP_REPEATABILITY_TEST):
 *   M48 H <X|Y|Z> <D#> <R#> <F#> <B#> <M#> <S#> <P#> <V#>
 *     H = Test a homing endstop instead of the Z probe
 *     X, Y, Z = The axis to test (exactly one, with no value)
 *     D = Exercise travel distance (default 4 mm)
 *     R = Exercise cycles before each sample (0-1000, default 10)
 *     F = Exercise speed in the positive direction (default 240 mm/min)
 *     B = Exercise speed in the negative direction (default 120 mm/min)
 *     M = Margin from the endstop to release it (default 2 mm)
 *     S = Speed of the measured approach (default 30 mm/min)
 *     P = Number of sampled points (1-50, default 10)
 *     V = Verbose level (0-3, default=1)
 *
 * The tested axis must be homed. Its position is not redefined.
 */

#if ENABLED(Z_MIN_PROBE_REPEATABILITY_TEST)

void GcodeSuite::M48() {

  #if ENABLED(AXIS_ENDSTOP_REPEATABILITY_TEST)
    if (parser.seen('H')) { m48_endstop_test(); return; }
  #endif

  if (motion.homing_needed_error()) return;

  const int8_t verbose_level = parser.byteval('V', 1);
  if (!WITHIN(verbose_level, 0, 4)) {
    SERIAL_ECHOLNPGM(GCODE_ERR_MSG("(V)erbose level implausible (0-4)."));
    return;
  }

  const int8_t n_samples = parser.byteval('P', 10);
  if (!WITHIN(n_samples, 4, 50)) {
    SERIAL_ECHOLNPGM(GCODE_ERR_MSG("Sample size not plausible (4-50)."));
    return;
  }

  const ProbePtRaise raise_after = parser.boolval('E') ? PROBE_PT_STOW : PROBE_PT_RAISE;

  // Test at the current position by default, overridden by X and Y
  const xy_pos_t probe_now = xy_pos_t(motion.position) + probe.offset_xy_at_nozzle(xy_pos_t(motion.position)),  // The probe's current position
                 test_position = {
    parser.linearval('X', probe_now.x),  // If no X use the probe's current X position
    parser.linearval('Y', probe_now.y)   // If no Y, ditto
  };

  if (!probe.can_reach(test_position)) {
    LCD_MESSAGE_MAX(MSG_M48_OUT_OF_BOUNDS);
    SERIAL_ECHOLNPGM(GCODE_ERR_MSG(" (X,Y) out of bounds."));
    return;
  }

  // Get the number of leg moves per test-point
  bool seen_L = parser.seen('L');
  uint8_t n_legs = seen_L ? parser.value_byte() : 0;
  if (n_legs > 15) {
    SERIAL_ECHOLNPGM(GCODE_ERR_MSG("Legs of movement implausible (0-15)."));
    return;
  }

  // Potentially disable Fixed-Time Motion for probing
  TERN_(FT_MOTION, FTM_DISABLE_IN_SCOPE());

  if (n_legs == 1) n_legs = 2;

  // Schizoid motion as an optional stress-test
  const bool schizoid_flag = parser.boolval('S');
  if (schizoid_flag && !seen_L) n_legs = 7;

  if (verbose_level > 0)
    SERIAL_ECHOLNPGM("M48 Z-Probe Repeatability Test");

  if (verbose_level > 2)
    SERIAL_ECHOLNPGM("Positioning the probe...");

  // Always disable Bed Level correction before probing...

  #if HAS_LEVELING
    const bool was_enabled = planner.leveling_active;
    set_bed_leveling_enabled(false);
  #endif

  TERN_(HAS_PTC, ptc.set_enabled(parser.boolval('C', true)));

  // Work with reasonable feedrates
  motion.remember_feedrate_scaling_off();

  // Working variables
  float mean = 0.0,     // The average of all points so far, used to calculate deviation
        sigma = 0.0,    // Standard deviation of all points so far
        min = 99999.9,  // Smallest value sampled so far
        max = -99999.9, // Largest value sampled so far
        sample_set[n_samples];  // Storage for sampled values

  auto dev_report = [](const bool verbose, const float mean, const float sigma, const float min, const float max, const bool final=false) {
    if (verbose) {
      SERIAL_ECHOPGM("Mean: ", p_float_t(mean, 6));
      if (!final) SERIAL_ECHOPGM(" Sigma: ", p_float_t(sigma, 6));
      SERIAL_ECHOPGM(" Min: ", p_float_t(min, 3), " Max: ", p_float_t(max, 3), " Range: ", p_float_t(max-min, 3));
      if (final) SERIAL_EOL();
    }
    if (final) {
      SERIAL_ECHOLNPGM("Standard Deviation: ", p_float_t(sigma, 6));
      SERIAL_EOL();
    }
  };

  // Move to the first point, deploy, and probe
  const float t = probe.probe_at_point(test_position, raise_after, verbose_level);
  bool probing_good = !isnan(t);

  if (probing_good) {
    randomSeed(millis());

    float sample_sum = 0.0;

    for (uint8_t n = 0; n < n_samples; ++n) {
      #if HAS_STATUS_MESSAGE
        // Display M48 progress in the status bar
        ui.status_printf(0, F(S_FMT ": %d/%d"), GET_TEXT(MSG_M48_POINT), int(n + 1), int(n_samples));
      #endif

      // When there are "legs" of movement move around the point before probing
      if (n_legs) {

        // Pick a random direction, starting angle, and radius
        const int dir = (random(0, 10) > 5.0) ? -1 : 1;  // clockwise or counter clockwise
        float angle = random(0, 360);
        const float radius = random(
          #if ENABLED(DELTA)
            int(0.1250000000 * (PRINTABLE_RADIUS)),
            int(0.3333333333 * (PRINTABLE_RADIUS))
          #else
            int(5), int(0.125 * _MIN(X_BED_SIZE, Y_BED_SIZE))
          #endif
        );
        if (verbose_level > 3) {
          SERIAL_ECHOPGM("Start radius:", radius, " angle:", angle, " dir:");
          if (dir > 0) SERIAL_CHAR('C');
          SERIAL_ECHOLNPGM("CW");
        }

        // Move from leg to leg in rapid succession
        for (uint8_t l = 0; l < n_legs - 1; ++l) {

          // Move some distance around the perimeter
          float delta_angle;
          if (schizoid_flag) {
            // The points of a 5 point star are 72 degrees apart.
            // Skip a point and go to the next one on the star.
            delta_angle = dir * 2.0 * 72.0;
          }
          else {
            // Just move further along the perimeter.
            delta_angle = dir * (float)random(25, 45);
          }
          angle += delta_angle;

          // Trig functions work without clamping, but just to be safe...
          while (angle > 360.0) angle -= 360.0;
          while (angle < 0.0) angle += 360.0;

          // Choose the next position as an offset to chosen test position
          const xy_pos_t noz_pos = test_position - probe.offset_xy_at_probe(test_position);
          xy_pos_t next_pos = {
            noz_pos.x + float(cos(RADIANS(angle))) * radius,
            noz_pos.y + float(sin(RADIANS(angle))) * radius
          };

          #if ENABLED(DELTA)
            // If the probe can't reach the point on a round bed...
            // Simply scale the numbers to bring them closer to origin.
            while (!probe.can_reach(next_pos)) {
              next_pos *= 0.8f;
              if (verbose_level > 3)
                SERIAL_ECHOLN(F("Moving inward: X"), next_pos.x, FPSTR(SP_Y_STR), next_pos.y);
            }
          #elif HAS_ENDSTOPS
            // For a rectangular bed just keep the probe in bounds
            LIMIT(next_pos.x, X_MIN_POS, X_MAX_POS);
            LIMIT(next_pos.y, Y_MIN_POS, Y_MAX_POS);
          #endif

          if (verbose_level > 3)
            SERIAL_ECHOLN(F("Going to: X"), next_pos.x, FPSTR(SP_Y_STR), next_pos.y);

          motion.blocking_move_xy(next_pos);
        } // n_legs loop
      } // n_legs

      // Probe a single point
      const float pz = probe.probe_at_point(test_position, raise_after);

      // Break the loop if the probe fails
      probing_good = !isnan(pz);
      if (!probing_good) break;

      // Store the new sample
      sample_set[n] = pz;

      // Keep track of the largest and smallest samples
      NOMORE(min, pz);
      NOLESS(max, pz);

      // Get the mean value of all samples thus far
      sample_sum += pz;
      mean = sample_sum / (n + 1);

      // Calculate the standard deviation so far.
      // The value after the last sample will be the final output.
      float dev_sum = 0.0;
      for (uint8_t j = 0; j <= n; ++j) dev_sum += sq(sample_set[j] - mean);
      sigma = SQRT(dev_sum / (n + 1));

      if (verbose_level > 1) {
        SERIAL_ECHO(n + 1, F(" of "), n_samples, F(": z: "), p_float_t(pz, 3), C(' '));
        dev_report(verbose_level > 2, mean, sigma, min, max);
        SERIAL_EOL();
      }

    } // n_samples loop
  }

  probe.stow();

  if (probing_good) {
    SERIAL_ECHOLNPGM("Finished!");
    dev_report(verbose_level > 0, mean, sigma, min, max, true);

    #if HAS_STATUS_MESSAGE
      // Display M48 results in the status bar
      if (MAX_MESSAGE_LENGTH <= 20) {
        // 12345678901234567890
        // Deviation: 0.123456
        ui.set_status_and_level(TS(GET_TEXT_F(MSG_M48_DEVIATION), F(": "), w_float_t(sigma, 2, 6)));
      } else if (MAX_MESSAGE_LENGTH <= 30) {
        // 123456789012345678901234567890
        // Dev:0.12345, Max delta:0.12345
        ui.set_status_and_level(TS(GET_TEXT_F(MSG_M48_DEV), ':', w_float_t(sigma, 2, 5), F(", "), GET_TEXT_F(MSG_M48_MAX_DELTA), ':', w_float_t(_MAX(mean - min, max - mean), 2, 5)));
      } else {
        // 1234567890123456789012345678901234567890
        // Deviation: 1.23456, Max delta: 1.23456
        ui.set_status_and_level(TS(GET_TEXT_F(MSG_M48_DEVIATION), F(": "), w_float_t(sigma, 2, 6), F(", "), GET_TEXT_F(MSG_M48_MAX_DELTA), F(": "), w_float_t(_MAX(mean - min, max - mean), 2, 6)));
      }
    #endif
  }

  motion.restore_feedrate_and_scaling();

  // Re-enable bed level correction if it had been on
  TERN_(HAS_LEVELING, set_bed_leveling_enabled(was_enabled));

  // Re-enable probe temperature correction
  TERN_(HAS_PTC, ptc.set_enabled(true));

  motion.report_position();
}

#else

void GcodeSuite::M48() { m48_endstop_test(); }

#endif

#endif // Z_MIN_PROBE_REPEATABILITY_TEST || AXIS_ENDSTOP_REPEATABILITY_TEST
