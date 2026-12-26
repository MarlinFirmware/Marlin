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
#pragma once

/**
 * feature/runout.h - Runout sensor support
 */

#include "../sd/cardreader.h"
#include "../module/printcounter.h"
#include "../module/planner.h"
#include "../module/stepper.h" // for block_t
#include "../gcode/queue.h"
#include "pause.h" // for paused_for_filament_change

#include "../inc/MarlinConfig.h"

#if ENABLED(EXTENSIBLE_UI)
  #include "../lcd/extui/ui_api.h"
#endif

//#define FILAMENT_RUNOUT_SENSOR_DEBUG
#ifndef FILAMENT_RUNOUT_THRESHOLD
  #define FILAMENT_RUNOUT_THRESHOLD 5
#endif

#if ENABLED(FILAMENT_MOTION_SENSOR)
  #define HAS_FILAMENT_MOTION 1
  #if ENABLED(FILAMENT_SWITCH_AND_MOTION)
    #define HAS_FILAMENT_SWITCH 1
  #endif
#else
  #define HAS_FILAMENT_SWITCH 1
#endif

#define FILAMENT_IS_OUT(N...) (READ(FIL_RUNOUT##N##_PIN) == FIL_RUNOUT##N##_STATE)

typedef Flags<
          #if NUM_MOTION_SENSORS > NUM_RUNOUT_SENSORS
            NUM_MOTION_SENSORS
          #else
            NUM_RUNOUT_SENSORS
          #endif
        > runout_flags_t;

void event_filament_runout(const uint8_t extruder);
inline bool should_monitor_runout() { return paused_for_filament_change || marlin.printingIsActive(); }

inline bool active_filament_is_out() {
  #if MULTI_FILAMENT_SENSOR
    #define _CASE_OUT(N) case N-1: return FILAMENT_IS_OUT(N);
    switch (motion.extruder) {
      REPEAT_1(NUM_RUNOUT_SENSORS, _CASE_OUT)
    }
    return false;
  #else
    return FILAMENT_IS_OUT();
  #endif
}

template<class RESPONSE_T, class SENSOR_T>
class TFilamentMonitor;
class FilamentSensor;
class RunoutResponseDelayed;
class RunoutResponseDebounced;

/********************************* TEMPLATE SPECIALIZATION *********************************/

typedef TFilamentMonitor<
          TERN(HAS_FILAMENT_RUNOUT_DISTANCE, RunoutResponseDelayed, RunoutResponseDebounced),
          FilamentSensor
        > FilamentMonitor;

extern FilamentMonitor runout;

/*******************************************************************************************/

/**
 * RunoutMode describes how a sensor reports filament-out.
 *   RM_NONE         - Use the compile-time FIL_RUNOUT#_STATE default (backward compat)
 *   RM_OUT_ON_LOW   - Sensor output goes LOW when filament is absent
 *   RM_OUT_ON_HIGH  - Sensor output goes HIGH when filament is absent
 *   RM_MOTION_SENSOR - Quadrature / hall-effect motion sensor (no switch)
 */
enum RunoutMode : uint8_t {
  RM_NONE         = 0,
  RM_OUT_ON_LOW   = 1,
  RM_OUT_ON_HIGH  = 2,
  RM_RESERVED3    = 3,
  RM_RESERVED4    = 4,
  RM_RESERVED5    = 5,
  RM_RESERVED6    = 6,
  RM_MOTION_SENSOR = 7
};

class FilamentMonitorBase {
  public:
    static bool enabled[NUM_RUNOUT_SENSORS];  // per-sensor enable; preserved across master toggle
    static bool monitoring;                   // master on/off; gates all sensor checks
    static bool filament_ran_out;
    static RunoutMode mode[NUM_RUNOUT_SENSORS];

    // Set one sensor's enabled state (does not affect master 'monitoring' flag)
    static void set_enabled(const uint8_t e, const bool v) { enabled[e] = v; }
    // Set all sensors' enabled state at once (does not affect master 'monitoring' flag)
    static void set_enabled(const bool v) { for (uint8_t i = 0; i < NUM_RUNOUT_SENSORS; ++i) enabled[i] = v; }
    // True if any sensor is individually enabled
    static bool any_enabled() { for (uint8_t i = 0; i < NUM_RUNOUT_SENSORS; ++i) if (enabled[i]) return true; return false; }
    // True if sensor 's' is active (master on AND individually enabled)
    static bool is_active(const uint8_t s) { return monitoring && enabled[s]; }

    #if ENABLED(HOST_ACTION_COMMANDS)
      static bool host_handling;
    #else
      static constexpr bool host_handling = false;
    #endif

    /**
     * Return the logical "out" pin state for sensor e.
     *
     * - RM_OUT_ON_HIGH : filament absent when pin reads HIGH
     * - RM_OUT_ON_LOW  : filament absent when pin reads LOW
     * - RM_NONE        : fall back to the compile-time FIL_RUNOUT#_STATE constant
     *   (backward compatible with configurations that don't use M591)
     * - RM_MOTION_SENSOR: returns LOW (motion sensor logic lives in FilamentSensorEncoder)
     * - other: falls back to compile-time FIL_RUNOUT#_STATE constant
     */
    static uint8_t out_state(const uint8_t e) {
      switch (mode[e]) {
        case RM_OUT_ON_HIGH:   return HIGH;
        case RM_OUT_ON_LOW:    return LOW;
        case RM_MOTION_SENSOR: return LOW;  // Motion sensor: active-low; FilamentSensorEncoder handles encoding
        case RM_NONE:
        default: break;
      }
      // RM_NONE: fall back to the compile-time per-sensor FIL_RUNOUT#_STATE constant.
      static constexpr uint8_t _states[8] = {
        FIL_RUNOUT1_STATE,
        #if NUM_RUNOUT_SENSORS >= 2
          FIL_RUNOUT2_STATE,
        #else
          LOW,
        #endif
        #if NUM_RUNOUT_SENSORS >= 3
          FIL_RUNOUT3_STATE,
        #else
          LOW,
        #endif
        #if NUM_RUNOUT_SENSORS >= 4
          FIL_RUNOUT4_STATE,
        #else
          LOW,
        #endif
        #if NUM_RUNOUT_SENSORS >= 5
          FIL_RUNOUT5_STATE,
        #else
          LOW,
        #endif
        #if NUM_RUNOUT_SENSORS >= 6
          FIL_RUNOUT6_STATE,
        #else
          LOW,
        #endif
        #if NUM_RUNOUT_SENSORS >= 7
          FIL_RUNOUT7_STATE,
        #else
          LOW,
        #endif
        #if NUM_RUNOUT_SENSORS >= 8
          FIL_RUNOUT8_STATE,
        #else
          LOW,
        #endif
      };
      return e < 8 ? _states[e] : LOW;
    }
};

template<class RESPONSE_T, class SENSOR_T>
class TFilamentMonitor : public FilamentMonitorBase {
  private:
    typedef RESPONSE_T response_t;
    typedef SENSOR_T   sensor_t;
    static  response_t response;
    static  sensor_t   sensor;

  public:
    static void setup() {
      sensor.setup();
      reset();
    }

    static void reset() {
      filament_ran_out = false;
      response.reset();
    }

    // Call this method when filament is present,
    // so the response can reset its counter.
    static void filament_present(const uint8_t extruder) {
      response.filament_present(extruder);
    }
    #if ENABLED(FILAMENT_SWITCH_AND_MOTION)
      static void filament_motion_present(const uint8_t extruder) {
        response.filament_motion_present(extruder);
      }
      static float& motion_distance() { return response.motion_distance_mm; }
      static void set_motion_distance(const float mm) { response.motion_distance_mm = mm; }
      static void set_ignore_motion(const uint8_t sensor, const bool ignore=true) { response.set_ignore_motion(sensor, ignore); }
    #endif

    #if HAS_FILAMENT_RUNOUT_DISTANCE
      // Per-sensor runout distance accessors
      static float& runout_distance(const uint8_t e=0) { return response.runout_distance_mm[e]; }
      static void set_runout_distance(const float mm, const uint8_t e) { response.runout_distance_mm[e] = mm; }
      // Single-arg overload for backward compatibility
      static void set_runout_distance(const float mm) {
        for (uint8_t i = 0; i < NUM_RUNOUT_SENSORS; ++i) response.runout_distance_mm[i] = mm;
      }
    #endif

    // Handle a block completion. RunoutResponseDelayed uses this to
    // add up the length of filament moved while the filament is out.
    // Called from ISR context!
    static void block_completed(const block_t * const b) {
      const uint8_t s = TERN0(MULTI_FILAMENT_SENSOR, b->extruder);
      if (is_active(s)) {
        response.block_completed(b);
        sensor.block_completed(b);
      }
    }

    // Give the response a chance to update its counter.
    static void run() {
      const uint8_t s = TERN0(MULTI_FILAMENT_SENSOR, motion.extruder);
      if (!is_active(s) || filament_ran_out || !should_monitor_runout()) return;
      TERN_(HAS_FILAMENT_RUNOUT_DISTANCE, cli()); // Prevent RunoutResponseDelayed::block_completed from accumulating here
      response.run();
      sensor.run();
      const runout_flags_t runout_flags = response.has_run_out();
      TERN_(HAS_FILAMENT_RUNOUT_DISTANCE, sei());
      #if MULTI_FILAMENT_SENSOR
        #if ENABLED(WATCH_ALL_RUNOUT_SENSORS)
          const bool ran_out = bool(runout_flags);  // any sensor triggers
          uint8_t extruder = 0;
          if (ran_out) while (!runout_flags.test(extruder)) extruder++;
        #else
          // IDEX duplication and mirroring feed both extruders, so watch all sensors
          const bool watch_all = TERN0(DUAL_X_CARRIAGE, motion.idex_is_duplicating());
          const bool ran_out = watch_all ? bool(runout_flags) : runout_flags[motion.extruder];  // suppress non active extruders
          uint8_t extruder = motion.extruder;
          if (watch_all && ran_out) { extruder = 0; while (!runout_flags.test(extruder)) extruder++; }
        #endif
      #else
        const bool ran_out = bool(runout_flags);
        uint8_t extruder = motion.extruder;
      #endif

      if (!ran_out) return;

      #if ENABLED(FILAMENT_RUNOUT_SENSOR_DEBUG)
        SERIAL_ECHOPGM("Runout Sensors: ");
        for (uint8_t i = 0; i < 8; ++i) SERIAL_CHAR('0' + char(runout_flags[i]));
        SERIAL_ECHOLNPGM(" -> ", extruder, " RUN OUT");
      #endif

      filament_ran_out = true;
      event_filament_runout(extruder);
      planner.synchronize();
    }

    // Reset after a filament runout or upon resuming a job
    static void init_for_restart(const bool onoff=true) {
      response.init_for_restart(onoff);
    }

};

/*************************** FILAMENT PRESENCE SENSORS ***************************/

class FilamentSensorBase {
  protected:
    /**
     * Called by FilamentSensorSwitch::run when filament is detected.
     * Called by FilamentSensorEncoder::block_completed when motion is detected.
     */
    static void filament_present(const uint8_t extruder) {
      runout.filament_present(extruder); // ...which calls response.filament_present(extruder)
    }
    #if ENABLED(FILAMENT_SWITCH_AND_MOTION)
      static void filament_motion_present(const uint8_t extruder) {
        runout.filament_motion_present(extruder); // ...which calls response.filament_motion_present(extruder)
      }
      static void set_ignore_motion(const uint8_t sensor, const bool ignore=true) {
        runout.set_ignore_motion(sensor, ignore);
      }
    #endif

  public:
    static void setup() {
      #define _INIT_RUNOUT_PIN(P,S,U,D) do{ if (ENABLED(U)) SET_INPUT_PULLUP(P); else if (ENABLED(D)) SET_INPUT_PULLDOWN(P); else SET_INPUT(P); }while(0);
      #define  INIT_RUNOUT_PIN(N) _INIT_RUNOUT_PIN(FIL_RUNOUT##N##_PIN, FIL_RUNOUT##N##_STATE, FIL_RUNOUT##N##_PULLUP, FIL_RUNOUT##N##_PULLDOWN);
      REPEAT_1(NUM_RUNOUT_SENSORS, INIT_RUNOUT_PIN)
      #undef INIT_RUNOUT_PIN

      #if ENABLED(FILAMENT_SWITCH_AND_MOTION)
        #define INIT_MOTION_PIN(N) _INIT_RUNOUT_PIN(FIL_MOTION##N##_PIN, FIL_MOTION##N##_STATE, FIL_MOTION##N##_PULLUP, FIL_MOTION##N##_PULLDOWN);
        REPEAT_1(NUM_MOTION_SENSORS, INIT_MOTION_PIN)
        #undef  INIT_MOTION_PIN
      #endif
      #undef _INIT_RUNOUT_PIN
    }

    // Return a bitmask of runout pin states
    static uint8_t poll_runout_pins() {
      #define _OR_RUNOUT(N) | (READ(FIL_RUNOUT##N##_PIN) ? _BV((N) - 1) : 0)
      return (0 REPEAT_1(NUM_RUNOUT_SENSORS, _OR_RUNOUT));
      #undef _OR_RUNOUT
    }

    // Return a bitmask of runout flag states (1 bits always indicates runout).
    // Uses out_state(e) per sensor so that M591-configured mode is respected,
    // while RM_NONE falls back to the compile-time FIL_RUNOUT#_STATE constant.
    static uint8_t poll_runout_states() {
      #define _INVERT_BIT(N) | (runout.out_state((N) - 1) ? 0 : _BV((N) - 1))
      return poll_runout_pins() ^ uint8_t(0 REPEAT_1(NUM_RUNOUT_SENSORS, _INVERT_BIT));
      #undef _INVERT_BIT
    }

    #if ENABLED(FILAMENT_SWITCH_AND_MOTION)
      // Return a bitmask of motion pin states
      static uint8_t poll_motion_pins() {
        #define _OR_MOTION(N) | (READ(FIL_MOTION##N##_PIN) ? _BV((N) - 1) : 0)
        return (0 REPEAT_1(NUM_MOTION_SENSORS, _OR_MOTION));
        #undef _OR_MOTION
      }

      // Return a bitmask of motion flag states (1 bits always indicates runout)
      static uint8_t poll_motion_states() {
        #define _OR_MOTION(N) | (FIL_MOTION##N##_STATE ? 0 : _BV(N - 1))
        return poll_motion_pins() ^ uint8_t(0 REPEAT_1(NUM_MOTION_SENSORS, _OR_MOTION));
        #undef _OR_MOTION
      }
    #endif
};

#if HAS_FILAMENT_MOTION

  /**
   * This sensor uses a magnetic encoder disc and a Hall effect
   * sensor (or a slotted disc and optical sensor). The state
   * will toggle between 0 and 1 on filament movement. It can detect
   * filament runout and stripouts or jams.
   */
  class FilamentSensorEncoder : public FilamentSensorBase {
    private:
      static uint8_t motion_detected;

      static void poll_motion_sensor() {
        static uint8_t old_state;
        const uint8_t new_state = TERN(FILAMENT_SWITCH_AND_MOTION, poll_motion_pins, poll_runout_pins)(),
                      change    = old_state ^ new_state;
        old_state = new_state;

        #if ENABLED(FILAMENT_RUNOUT_SENSOR_DEBUG)
          if (change) {
            SERIAL_ECHOPGM("Motion detected:");
            for (uint8_t e = 0; e < TERN(FILAMENT_SWITCH_AND_MOTION, NUM_MOTION_SENSORS, NUM_RUNOUT_SENSORS); ++e)
              if (TEST(change, e)) SERIAL_CHAR(' ', '0' + e);
            SERIAL_EOL();
          }
        #endif

        motion_detected |= change;
      }

    public:
      // Called from ISR context to indicate a block was completed
      static void block_completed(const block_t * const b) {
        // If the sensor wheel has moved since the last call to
        // this method reset the runout counter for the extruder.
        // IDEX duplication and mirroring feed both extruders with one block.
        const bool all_e = TERN0(DUAL_X_CARRIAGE, motion.idex_is_duplicating());
        constexpr uint8_t num_sensors = TERN(FILAMENT_SWITCH_AND_MOTION, NUM_MOTION_SENSORS, NUM_RUNOUT_SENSORS);
        const uint8_t e_start = all_e ? 0 : b->extruder,
                      e_end   = all_e ? num_sensors - 1 : b->extruder;
        for (uint8_t e = e_start; e <= e_end; ++e)
          if (TEST(motion_detected, e))
            TERN(FILAMENT_SWITCH_AND_MOTION, filament_motion_present, filament_present)(e);

        // Clear motion triggers for next block
        motion_detected = 0;
      }

      static void run() { poll_motion_sensor(); }
  };

#endif // HAS_FILAMENT_MOTION

#if HAS_FILAMENT_SWITCH

  /**
   * This is a simple endstop switch in the path of the filament.
   * It can detect filament runout, but not stripouts or jams.
   */
  class FilamentSensorSwitch : public FilamentSensorBase {
    private:
      static bool poll_runout_state(const uint8_t extruder) {
        const uint8_t runout_states = poll_runout_states();
        #if MULTI_FILAMENT_SENSOR
          if ( !TERN0(DUAL_X_CARRIAGE, motion.idex_is_duplicating())
            && !TERN0(MULTI_NOZZLE_DUPLICATION, motion.extruder_duplication)
          ) return TEST(runout_states, extruder); // A specific extruder ran out
        #else
          UNUSED(extruder);
        #endif
        return !!runout_states;                   // Any extruder ran out
      }

    public:
      // Called from ISR context to indicate a block was completed
      static void block_completed(const block_t * const) {}

      static void run() {
        for (uint8_t s = 0; s < NUM_RUNOUT_SENSORS; ++s) {
          const bool out = poll_runout_state(s);
          if (!out) filament_present(s);
          TERN_(FILAMENT_SWITCH_AND_MOTION, set_ignore_motion(s, out));
          #if ENABLED(FILAMENT_RUNOUT_SENSOR_DEBUG)
            static uint8_t was_out; // = 0
            if (out != TEST(was_out, s)) {
              TBI(was_out, s);
              SERIAL_ECHOLN(F("Filament Sensor "), AS_DIGIT(s), out ? F(" OUT") : F(" IN"));
            }
          #endif
        }
      }
  };

 #endif // HAS_FILAMENT_SWITCH

  /**
   * FilamentSensor aggregates the encoder and switch sub-sensors.
   * This is the concrete sensor type used by TFilamentMonitor<>.
   */
  class FilamentSensor : public FilamentSensorBase {
    private:
      TERN_(HAS_FILAMENT_MOTION, static FilamentSensorEncoder encoder_sensor);
      TERN_(HAS_FILAMENT_SWITCH, static FilamentSensorSwitch switch_sensor);

    public:
      // Called from ISR context to indicate a block was completed
      static void block_completed(const block_t * const b) {
        TERN_(HAS_FILAMENT_MOTION, encoder_sensor.block_completed(b));
        TERN_(HAS_FILAMENT_SWITCH, switch_sensor.block_completed(b));
      }

      static void run() {
        TERN_(HAS_FILAMENT_MOTION, encoder_sensor.run());
        TERN_(HAS_FILAMENT_SWITCH, switch_sensor.run());
      }
  };

/********************************* RESPONSE TYPE *********************************/

#if HAS_FILAMENT_RUNOUT_DISTANCE

  typedef struct {
    float runout[NUM_RUNOUT_SENSORS];
    Flags<NUM_RUNOUT_SENSORS> runout_reset;    // Reset runout later
    #if ENABLED(FILAMENT_SWITCH_AND_MOTION)
      float motion[NUM_MOTION_SENSORS];
      Flags<NUM_MOTION_SENSORS> motion_reset;  // Reset motion later
    #endif
  } countdown_t;

  // RunoutResponseDelayed triggers a runout event only if the length
  // of filament specified by runout_distance_mm[e] has been fed
  // during a runout condition.
  class RunoutResponseDelayed {
    private:
      static countdown_t mm_countdown;
      #if ENABLED(FILAMENT_SWITCH_AND_MOTION)
        static Flags<NUM_RUNOUT_SENSORS> ignore_motion;  // Flags to ignore the encoder. A single switch applies to all.
      #endif

      // Get the runout sensor index for an extruder. A single switch applies to all.
      static constexpr uint8_t runout_index(const uint8_t extruder) {
        return TERN0(HAS_FILAMENT_SWITCH, NUM_RUNOUT_SENSORS == 1) ? 0 : extruder;
      }

    public:
      // Per-sensor runout distance. Initialized from FILAMENT_RUNOUT_DISTANCE_MM;
      // individual sensors may be overridden via M591.
      static float runout_distance_mm[NUM_RUNOUT_SENSORS];

      #if ENABLED(FILAMENT_SWITCH_AND_MOTION)
        static float motion_distance_mm;
      #endif

      #if ENABLED(FILAMENT_SWITCH_AND_MOTION)
        static void set_ignore_motion(const uint8_t sensor, const bool ignore=true) {
          ignore_motion.set(sensor, ignore);
        }
      #endif

      static void reset() {
        for (uint8_t i = 0; i < NUM_RUNOUT_SENSORS; ++i) filament_present(i);
        #if ENABLED(FILAMENT_SWITCH_AND_MOTION)
          for (uint8_t i = 0; i < NUM_MOTION_SENSORS; ++i) filament_motion_present(i);
          ignore_motion.reset();
        #endif
      }

      static void run() {
        #if ENABLED(FILAMENT_RUNOUT_SENSOR_DEBUG)
          static MTimeout24 debug_timer;
          if (debug_timer.pending()) return;
          debug_timer.start(1000);
          PORT_REDIRECT(SerialMask::All);
          for (uint8_t i = 0; i < NUM_RUNOUT_SENSORS; ++i)
            SERIAL_ECHO(i ? F(", ") : F("Runout remaining mm: "), mm_countdown.runout[i]);
          #if ENABLED(FILAMENT_SWITCH_AND_MOTION)
            for (uint8_t i = 0; i < NUM_MOTION_SENSORS; ++i)
              SERIAL_ECHO(i ? F(", ") : F(", motion remaining mm: "), mm_countdown.motion[i]);
          #endif
          SERIAL_EOL();
        #endif
      }

      // Get runout status for all presence sensors and motion sensors
      static runout_flags_t has_run_out() {
        runout_flags_t runout_flags{0};

        #if ENABLED(FILAMENT_SWITCH_AND_MOTION)
          // Runout based on filament motion (a motion distance of 0 turns this off)
          if (motion_distance_mm > 0) {
            for (uint8_t i = 0; i < NUM_MOTION_SENSORS; ++i) {
              if (!ignore_motion[i] && mm_countdown.motion[i] < 0) {
                runout_flags.set(i);
                const uint8_t s = runout_index(i);
                if (s < NUM_RUNOUT_SENSORS) mm_countdown.runout[s] = -1;  // For a filament jam don't wait for runout_distance_mm!
              }
            }
          }
        #endif

        // Runout based on filament presence
        for (uint8_t i = 0; i < NUM_RUNOUT_SENSORS; ++i)
          if (mm_countdown.runout[i] < 0)
            runout_flags.set(i);

        return runout_flags;
      }

      static void filament_present(const uint8_t extruder) {
        if (mm_countdown.runout[extruder] < runout_distance_mm[extruder] || paused_for_filament_change) {
          // Reset runout only if it is smaller than runout_distance or printing is paused.
          // On Bowden systems retract may be larger than runout_distance_mm, so if retract
          // was added leave it in place, or the following unretract will cause runout event.
          mm_countdown.runout[extruder] = runout_distance_mm[extruder];
          mm_countdown.runout_reset.clear(extruder);
        }
        else {
          // If runout is larger than runout distance, we cannot reset right now, as Bowden and retract
          // distance larger than runout_distance_mm leads to negative runout right after unretract.
          // But we cannot ignore filament_present event. After unretract, runout will become smaller
          // than runout_distance_mm and should be reset after that. So activate delayed reset.
          mm_countdown.runout_reset.set(extruder);
        }
      }

      #if ENABLED(FILAMENT_SWITCH_AND_MOTION)
        static void filament_motion_present(const uint8_t extruder) {
          // Same logic as filament_present
          if (mm_countdown.motion[extruder] < motion_distance_mm || paused_for_filament_change) {
            mm_countdown.motion[extruder] = motion_distance_mm;
            mm_countdown.motion_reset.clear(extruder);
          }
          else
            mm_countdown.motion_reset.set(extruder);
        }
      #endif

      // Called from ISR context to indicate a block was completed
      static void block_completed(const block_t * const b) {
        // No calculation unless paused or printing
        if (!should_monitor_runout()) return;

        // Only extrusion moves are examined
        const int32_t esteps = b->steps.e;
        if (!esteps) return;

        // No need to ignore retract/unretract movement since they complement each other
        const uint8_t e = b->extruder;
        const float mm = (b->direction_bits.e ? esteps : -esteps) * planner.mm_per_step[E_AXIS_N(e)];

        // Apply E distance to runout countdown, reset if flagged
        const uint8_t s = runout_index(e);
        if (s < NUM_RUNOUT_SENSORS) {
          mm_countdown.runout[s] -= mm;
          if (mm_countdown.runout_reset[s]) filament_present(s);          // Reset pending. Try to reset.
        }

        #if ENABLED(FILAMENT_SWITCH_AND_MOTION)
          // Apply E distance to motion countdown, reset if flagged
          // IDEX duplication and mirroring feed both extruders with one block.
          const bool all_e = TERN0(DUAL_X_CARRIAGE, motion.idex_is_duplicating());
          const uint8_t e_start = all_e ? 0 : e,
                        e_end   = all_e ? NUM_MOTION_SENSORS - 1 : e;
          for (uint8_t m = e_start; m <= e_end; ++m) {
            if (m < NUM_MOTION_SENSORS && !ignore_motion[m] && motion_distance_mm > 0) {
              mm_countdown.motion[m] -= mm;
              if (mm_countdown.motion_reset[m]) filament_motion_present(m); // Reset pending. Try to reset.
            }
          }
        #endif
      }

      // Reset after a filament runout or upon resuming a job
      static void init_for_restart(const bool onoff=true) {
        UNUSED(onoff);
        #if ENABLED(FILAMENT_SWITCH_AND_MOTION)
          reset(); // also clears ignore_motion
          if (!onoff) for (uint8_t i = 0; i < NUM_RUNOUT_SENSORS; ++i) set_ignore_motion(i);
        #endif
      }
  };

#else // !HAS_FILAMENT_RUNOUT_DISTANCE

  // RunoutResponseDebounced triggers a runout event after a runout
  // condition has been detected runout_threshold times in a row.

  class RunoutResponseDebounced {
    private:
      static constexpr int8_t runout_threshold = FILAMENT_RUNOUT_THRESHOLD;
      static int8_t runout_count[NUM_RUNOUT_SENSORS];

    public:
      static void reset() {
        for (uint8_t i = 0; i < NUM_RUNOUT_SENSORS; ++i) filament_present(i);
      }

      static void run() {
        for (uint8_t i = 0; i < NUM_RUNOUT_SENSORS; ++i) if (runout_count[i] >= 0) runout_count[i]--;
      }

      static runout_flags_t has_run_out() {
        runout_flags_t runout_flags{0};
        for (uint8_t i = 0; i < NUM_RUNOUT_SENSORS; ++i) if (runout_count[i] < 0) runout_flags.set(i);
        return runout_flags;
      }

      // Called from ISR context to indicate a block was completed
      static void block_completed(const block_t * const) { }

      static void filament_present(const uint8_t extruder) {
        runout_count[extruder] = runout_threshold;
      }

      // Reset after a filament runout or upon resuming a job
      static void init_for_restart(const bool=true) { reset(); }
  };

#endif // !HAS_FILAMENT_RUNOUT_DISTANCE
