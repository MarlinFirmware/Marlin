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

/**
 * feature/filament_load_detect.cpp
 * Load filament until StallGuard shows that it reached the hotend
 */

#include "../inc/MarlinConfig.h"

#if ENABLED(FILAMENT_LOAD_DETECTION)

#include "filament_load_detect.h"

#include "../MarlinCore.h"
#include "../lcd/marlinui.h"
#include "../module/motion.h"
#include "../module/planner.h"
#include "../module/stepper/trinamic.h"
#include "../module/temperature.h"

FilamentLoadDetect load_detect;

load_detect_settings_t FilamentLoadDetect::settings[EXTRUDERS];

static_assert(WITHIN(FILAMENT_LOAD_DETECTION_CURRENT, FilamentLoadDetect::current_min, FilamentLoadDetect::current_max), "FILAMENT_LOAD_DETECTION_CURRENT must be from 50 to 2000.");
static_assert(WITHIN(FILAMENT_LOAD_DETECTION_THRESHOLD, 0, FilamentLoadDetect::threshold_max), "FILAMENT_LOAD_DETECTION_THRESHOLD must be from 0 to 510.");
static_assert(WITHIN(FILAMENT_LOAD_DETECTION_FEEDRATE, FilamentLoadDetect::feedrate_min, FilamentLoadDetect::feedrate_max), "FILAMENT_LOAD_DETECTION_FEEDRATE must be from 30 to 6000.");
static_assert(WITHIN(FILAMENT_LOAD_DETECTION_SAMPLE_INTERVAL, FilamentLoadDetect::interval_min, FilamentLoadDetect::interval_max), "FILAMENT_LOAD_DETECTION_SAMPLE_INTERVAL must be from 1 to 999.");
static_assert(WITHIN(FILAMENT_LOAD_DETECTION_STARTUP_SAMPLES, 0, 255), "FILAMENT_LOAD_DETECTION_STARTUP_SAMPLES must be from 0 to 255.");
static_assert(WITHIN(FILAMENT_LOAD_DETECTION_SAMPLE_COUNT, 1, FilamentLoadDetect::samples_max), "FILAMENT_LOAD_DETECTION_SAMPLE_COUNT must be from 1 to 32.");
static_assert(WITHIN(FILAMENT_LOAD_DETECTION_STEP_SIZE, FilamentLoadDetect::step_min, FilamentLoadDetect::step_max), "FILAMENT_LOAD_DETECTION_STEP_SIZE must be from 0.1 to 5.");

void FilamentLoadDetect::reset() {
  EXTRUDER_LOOP() {
    load_detect_settings_t &s = settings[e];
    s.current         = FILAMENT_LOAD_DETECTION_CURRENT;
    s.threshold       = FILAMENT_LOAD_DETECTION_THRESHOLD;
    s.feedrate        = FILAMENT_LOAD_DETECTION_FEEDRATE;
    s.interval        = FILAMENT_LOAD_DETECTION_SAMPLE_INTERVAL;
    s.startup_samples = FILAMENT_LOAD_DETECTION_STARTUP_SAMPLES;
    s.samples         = FILAMENT_LOAD_DETECTION_SAMPLE_COUNT;
    s.step_size       = FILAMENT_LOAD_DETECTION_STEP_SIZE;
    s.max_length      = _MIN(float(FILAMENT_LOAD_DETECTION_MAX_LENGTH), length_max);
  }
}

bool FilamentLoadDetect::available(const uint8_t e) {
  switch (e) {
    #if AXIS_DRIVER_TYPE(E0, TMC2209)
      case 0:
    #endif
    #if AXIS_DRIVER_TYPE(E1, TMC2209)
      case 1:
    #endif
    #if AXIS_DRIVER_TYPE(E2, TMC2209)
      case 2:
    #endif
    #if AXIS_DRIVER_TYPE(E3, TMC2209)
      case 3:
    #endif
    #if AXIS_DRIVER_TYPE(E4, TMC2209)
      case 4:
    #endif
    #if AXIS_DRIVER_TYPE(E5, TMC2209)
      case 5:
    #endif
    #if AXIS_DRIVER_TYPE(E6, TMC2209)
      case 6:
    #endif
    #if AXIS_DRIVER_TYPE(E7, TMC2209)
      case 7:
    #endif
      return true;
    default: return false;
  }
}

/**
 * Run filament loading and StallGuard detection for one extruder.
 *
 * The driver current is temporarily changed for detection and
 * restored before returning.
 */
template <typename Driver>
static bool filament_load_detect(
  Driver &driver,
  const uint8_t extruder,
  const bool verbose
) {
  // Copy the settings, so they can't change during the load
  const load_detect_settings_t cfg = FilamentLoadDetect::settings[extruder];

  const uint8_t window_size = cfg.samples;
  const uint8_t startup_samples = cfg.startup_samples;
  const uint16_t threshold = cfg.threshold,
                 sample_interval = cfg.interval;
  const float step_size = cfg.step_size,
              feedrate = cfg.feedrate / 60.0f,
              max_length = cfg.max_length;

  // Respect Marlin's cold extrusion protection when enabled.
  #if ENABLED(PREVENT_COLD_EXTRUSION)
    if (thermalManager.tooColdToExtrude(extruder)) {
      SERIAL_ECHOLNPGM("M877: Hotend is too cold to extrude.");
      return false;
    }
  #endif

  // SG_RESULT reads as 0 (a "detection") if the driver doesn't answer
  if (driver.test_connection()) {
    SERIAL_ECHOLNPGM("M877: No response from the E driver.");
    return false;
  }

  // StallGuard4 only measures load in stealthChop
  if (!driver.get_stealthChop()) {
    SERIAL_ECHOLNPGM("M877: StealthChop is required.");
    return false;
  }

  // The hybrid threshold would switch to spreadCycle above this speed
  #if ENABLED(HYBRID_THRESHOLD)
    const uint32_t pwm_thrs = driver.get_pwm_thrs();
    if (pwm_thrs && feedrate > pwm_thrs) {
      SERIAL_ECHOLNPGM("M877: Load speed is above the E hybrid threshold (M913).");
      return false;
    }
  #endif

  // Wait for any previously queued movement to finish before
  // changing motor current.
  planner.synchronize();

  const uint16_t original_current = driver.getMilliamps();

  if (verbose) {
    SERIAL_ECHOLNPGM("M877: Starting filament detection on E", extruder);
    SERIAL_ECHOLNPGM("M877: Original current: ", original_current, " mA");
    SERIAL_ECHOLNPGM("M877: Detection current: ", cfg.current, " mA");
  }

  driver.rms_current(cfg.current);

  uint16_t readings[FilamentLoadDetect::samples_max];
  uint32_t rolling_sum = 0;

  uint8_t index = 0;
  uint8_t samples_in_window = 0;
  uint8_t startup_samples_taken = 0;

  float total_extruded = 0;
  bool filament_detected = false;
  bool movement_failed = false;

  // A quick stop (M410) ends the load
  const uint8_t stops = planner.quick_stop_count;

  while (total_extruded < max_length && !filament_detected) {

    // Keep only a short run of moves queued, so loading stops soon after detection
    while (planner.movesplanned() >= 2) marlin.idle();
    if (planner.quick_stop_count != stops) break;

    // Keep the final movement within the configured maximum.
    const float remaining = max_length - total_extruded;
    const float move_length = _MIN(step_size, remaining);

    // Queue an extruder-only movement without changing the
    // currently selected tool.
    if (!planner.buffer_e_move(move_length, feedrate, extruder)) {
      movement_failed = true;
      break;
    }

    total_extruded += move_length;

    /*
     * Sample approximately halfway through the movement.
     *
     * With the default 0.5 mm step and 600 mm/min feedrate,
     * each movement takes approximately 50 ms.
     * A longer interval than the move leaves the motor idle between moves.
     */
    const uint16_t first_delay = sample_interval / 2;
    const uint16_t second_delay = sample_interval - first_delay;

    if (first_delay)
      safe_delay(first_delay);

    // Ignore initial samples while the motor and driver settle.
    if (startup_samples_taken < startup_samples) {
      ++startup_samples_taken;
      if (verbose)
        SERIAL_ECHOLN(C('E'), extruder, F(" | Distance: "), total_extruded, F(" mm | Startup grace: "), startup_samples_taken, C('/'), startup_samples);
    }
    else {
      const uint16_t sg_result = driver.SG_RESULT();

      // Update rolling average.
      if (samples_in_window == window_size)
        rolling_sum -= readings[index];
      else
        ++samples_in_window;

      readings[index] = sg_result;
      rolling_sum += sg_result;

      index = (index + 1) % window_size;

      if (verbose)
        SERIAL_ECHO(C('E'), extruder, F(" | Distance: "), total_extruded, F(" mm | SG_RESULT: "), sg_result);

      if (samples_in_window == window_size) {
        const uint16_t average = rolling_sum / window_size;

        if (verbose)
          SERIAL_ECHOPGM(" | Average: ", average);

        if (average < threshold) {
          filament_detected = true;

          if (verbose)
            SERIAL_ECHOLNPGM(" | FILAMENT LOAD DETECTED");
        }
        else if (verbose)
          SERIAL_ECHOLNPGM(" | No filament load");
      }
      else if (verbose)
        SERIAL_ECHOLNPGM(" | Filling rolling window");
    }

    if (second_delay)
      safe_delay(second_delay);
  }

  // Ensure all queued extrusion has finished before restoring current.
  planner.synchronize();

  driver.rms_current(original_current);

  // A stopped motor reads as loaded, so a quick stop voids the result
  if (planner.quick_stop_count != stops) filament_detected = false;

  // The moves only advanced the planner. Without this the next G1 E would retract the load.
  motion.sync_plan_position_e();

  if (verbose)
    SERIAL_ECHOLNPGM("M877: Restored motor current: ", original_current, " mA");

  if (movement_failed)
    SERIAL_ECHOLNPGM("M877: Movement could not be queued.");
  else if (filament_detected)
    SERIAL_ECHOLNPGM("M877: Filament detected after ", total_extruded, " mm.");
  else if (planner.quick_stop_count != stops)
    SERIAL_ECHOLNPGM("M877: Stopped after ", total_extruded, " mm.");
  else
    SERIAL_ECHOLNPGM("M877: Maximum extrusion distance reached: ", total_extruded, " mm.");

  ui.set_status(filament_detected ? GET_TEXT_F(MSG_LOAD_DETECT_DONE) : GET_TEXT_F(MSG_LOAD_DETECT_FAIL));

  return filament_detected;
}

bool FilamentLoadDetect::load(const uint8_t e, const bool verbose) {
  switch (e) {
    #if AXIS_DRIVER_TYPE(E0, TMC2209)
      case 0: return filament_load_detect(stepperE0, 0, verbose);
    #endif
    #if AXIS_DRIVER_TYPE(E1, TMC2209)
      case 1: return filament_load_detect(stepperE1, 1, verbose);
    #endif
    #if AXIS_DRIVER_TYPE(E2, TMC2209)
      case 2: return filament_load_detect(stepperE2, 2, verbose);
    #endif
    #if AXIS_DRIVER_TYPE(E3, TMC2209)
      case 3: return filament_load_detect(stepperE3, 3, verbose);
    #endif
    #if AXIS_DRIVER_TYPE(E4, TMC2209)
      case 4: return filament_load_detect(stepperE4, 4, verbose);
    #endif
    #if AXIS_DRIVER_TYPE(E5, TMC2209)
      case 5: return filament_load_detect(stepperE5, 5, verbose);
    #endif
    #if AXIS_DRIVER_TYPE(E6, TMC2209)
      case 6: return filament_load_detect(stepperE6, 6, verbose);
    #endif
    #if AXIS_DRIVER_TYPE(E7, TMC2209)
      case 7: return filament_load_detect(stepperE7, 7, verbose);
    #endif
    default:
      SERIAL_ECHOLNPGM("M877: E", e, " has no TMC2209 driver.");
      return false;
  }
}

#endif // FILAMENT_LOAD_DETECTION
