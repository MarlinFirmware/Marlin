/**
 * Marlin 3D Printer Firmware
 * Copyright (c) 2026 MarlinFirmware [https://github.com/MarlinFirmware/Marlin]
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
 * M877: Automatically load filament and detect when it reaches the hotend
 * using TMC2209 StallGuard readings.
 */

#include "../../../inc/MarlinConfig.h"

#if ENABLED(FILAMENT_LOAD_DETECTION)

#include "../../gcode.h"
#include "../../../module/stepper/trinamic.h"
#include "../../../module/planner.h"
#include "../../../module/motion.h"
#include "../../../MarlinCore.h"
#include "../../../module/temperature.h"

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
  constexpr uint8_t window_size = FILAMENT_LOAD_DETECTION_SAMPLE_COUNT;
  constexpr uint8_t startup_samples = FILAMENT_LOAD_DETECTION_STARTUP_SAMPLES;
  constexpr uint16_t threshold = FILAMENT_LOAD_DETECTION_THRESHOLD;
  constexpr uint16_t sample_interval = FILAMENT_LOAD_DETECTION_SAMPLE_INTERVAL;

  constexpr float step_size = FILAMENT_LOAD_DETECTION_STEP_SIZE;
  constexpr float feedrate = FILAMENT_LOAD_DETECTION_FEEDRATE / 60.0f;

  constexpr float configured_max_length = FILAMENT_LOAD_DETECTION_MAX_LENGTH;

  #if ENABLED(PREVENT_LENGTHY_EXTRUDE)
    constexpr float max_length = _MIN(configured_max_length, EXTRUDE_MAXLENGTH);
  #else
    constexpr float max_length = configured_max_length;
  #endif

  // Reject invalid configuration.
  if (window_size < 1 || step_size <= 0 || feedrate <= 0 || max_length <= 0) {
    if (verbose)
      SERIAL_ECHOLNPGM("M877: Invalid filament detection configuration.");
    return false;
  }

  // Respect Marlin's cold extrusion protection when enabled.
  #if ENABLED(PREVENT_COLD_EXTRUSION)
    if (thermalManager.tooColdToExtrude(extruder)) {
      if (verbose)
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

  // Wait for any previously queued movement to finish before
  // changing motor current.
  planner.synchronize();

  const uint16_t original_current = driver.getMilliamps();

  if (verbose) {
    SERIAL_ECHOLNPGM("M877: Starting filament detection on E", extruder);
    SERIAL_ECHOLNPGM("M877: Original current: ", original_current, " mA");
    SERIAL_ECHOLNPGM("M877: Detection current: ", FILAMENT_LOAD_DETECTION_CURRENT, " mA");
  }

  driver.rms_current(FILAMENT_LOAD_DETECTION_CURRENT);

  uint16_t readings[window_size];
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

  // The moves only advanced the planner. Without this the next G1 E would retract the load.
  motion.sync_plan_position_e();

  if (verbose) {
    SERIAL_ECHOLNPGM("M877: Restored motor current: ", original_current, " mA");
    if (movement_failed)
      SERIAL_ECHOLNPGM("M877: Movement could not be queued.");
    else if (filament_detected)
      SERIAL_ECHOLNPGM("M877: Filament detected after ", total_extruded, " mm.");
    else
      SERIAL_ECHOLNPGM("M877: Maximum extrusion distance reached: ", total_extruded, " mm.");
  }

  return filament_detected;
}

/**
 * Select the requested extruder.
 *
 * Driver objects are separate globals in Marlin, so a small
 * switch is required to select the appropriate object.
 */
static bool filament_load_detect_extruder(
  const uint8_t extruder,
  const bool verbose
) {

  switch (extruder) {

    #if EXTRUDERS > 0 && E0_IS_TRINAMIC && AXIS_DRIVER_TYPE(E0, TMC2209)
      case 0: return filament_load_detect(stepperE0, 0, verbose);
    #endif
    #if EXTRUDERS > 1 && E1_IS_TRINAMIC && AXIS_DRIVER_TYPE(E1, TMC2209)
      case 1: return filament_load_detect(stepperE1, 1, verbose);
    #endif
    #if EXTRUDERS > 2 && E2_IS_TRINAMIC && AXIS_DRIVER_TYPE(E2, TMC2209)
      case 2: return filament_load_detect(stepperE2, 2, verbose);
    #endif
    #if EXTRUDERS > 3 && E3_IS_TRINAMIC && AXIS_DRIVER_TYPE(E3, TMC2209)
      case 3: return filament_load_detect(stepperE3, 3, verbose);
    #endif
    #if EXTRUDERS > 4 && E4_IS_TRINAMIC && AXIS_DRIVER_TYPE(E4, TMC2209)
      case 4: return filament_load_detect(stepperE4, 4, verbose);
    #endif
    #if EXTRUDERS > 5 && E5_IS_TRINAMIC && AXIS_DRIVER_TYPE(E5, TMC2209)
      case 5: return filament_load_detect(stepperE5, 5, verbose);
    #endif
    #if EXTRUDERS > 6 && E6_IS_TRINAMIC && AXIS_DRIVER_TYPE(E6, TMC2209)
      case 6: return filament_load_detect(stepperE6, 6, verbose);
    #endif
    #if EXTRUDERS > 7 && E7_IS_TRINAMIC && AXIS_DRIVER_TYPE(E7, TMC2209)
      case 7: return filament_load_detect(stepperE7, 7, verbose);
    #endif

    default:
      if (verbose)
        SERIAL_ECHOLNPGM("M877: Extruder E", extruder, " is unavailable or does not use a Trinamic driver.");
      return false;
  }
}

void GcodeSuite::M877() {
  #if ENABLED(FILAMENT_LOAD_DETECTION)

    // Default to E0.
    const uint8_t extruder = parser.byteval('E', 0);

    // Verbose output is optional.
    const bool verbose = parser.seen_test('V');

    if (extruder >= EXTRUDERS) {
      if (verbose) SERIAL_ECHOLNPGM("M877: Invalid extruder E", extruder);
      return;
    }

    filament_load_detect_extruder(extruder, verbose);

  #else

    SERIAL_ECHOLNPGM("M877: Filament load detection is disabled.");

  #endif
}

#endif // FILAMENT_LOAD_DETECTION
