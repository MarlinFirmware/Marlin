
/**
 * Marlin 3D Printer Firmware
 *
 * M877: Automatically load filament and detect when it reaches the hotend
 * using TMC2209 StallGuard readings.
 */

#include "../../../inc/MarlinConfig.h"

#if HAS_TRINAMIC_CONFIG && HAS_EXTRUDERS

  #include "../../gcode.h"
  #include "../../../module/stepper/trinamic.h"
  #include "../../../module/planner.h"
  #include "../../../module/temperature.h"

  #if ENABLED(FILAMENT_LOAD_DETECTION)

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

      // Wait for any previously queued movement to finish before
      // changing motor current.
      planner.synchronize();

      const uint16_t original_current = driver.getMilliamps();

      if (verbose) {
        SERIAL_ECHOPGM("M877: Starting filament detection on E");
        SERIAL_ECHOLN(extruder);

        SERIAL_ECHOPGM("M877: Original current: ");
        SERIAL_ECHO(original_current);
        SERIAL_ECHOLNPGM(" mA");

        SERIAL_ECHOPGM("M877: Detection current: ");
        SERIAL_ECHO(FILAMENT_LOAD_DETECTION_CURRENT);
        SERIAL_ECHOLNPGM(" mA");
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

      while (total_extruded < max_length && !filament_detected) {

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

          if (verbose) {
            SERIAL_ECHOPGM("E");
            SERIAL_ECHO(extruder);
            SERIAL_ECHOPGM(" | Distance: ");
            SERIAL_ECHO(total_extruded);
            SERIAL_ECHOPGM(" mm | Startup grace: ");
            SERIAL_ECHO(startup_samples_taken);
            SERIAL_ECHOPGM("/");
            SERIAL_ECHOLN(startup_samples);
          }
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

          if (verbose) {
            SERIAL_ECHOPGM("E");
            SERIAL_ECHO(extruder);
            SERIAL_ECHOPGM(" | Distance: ");
            SERIAL_ECHO(total_extruded);
            SERIAL_ECHOPGM(" mm | SG_RESULT: ");
            SERIAL_ECHO(sg_result);
          }

          if (samples_in_window == window_size) {

            const uint16_t average = rolling_sum / window_size;

            if (verbose) {
              SERIAL_ECHOPGM(" | Average: ");
              SERIAL_ECHO(average);
            }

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

      if (verbose) {
        SERIAL_ECHOPGM("M877: Restored motor current: ");
        SERIAL_ECHO(original_current);
        SERIAL_ECHOLNPGM(" mA");

        if (movement_failed)
          SERIAL_ECHOLNPGM("M877: Movement could not be queued.");
        else if (filament_detected) {
          SERIAL_ECHOPGM("M877: Filament detected after ");
          SERIAL_ECHO(total_extruded);
          SERIAL_ECHOLNPGM(" mm.");
        }
        else {
          SERIAL_ECHOPGM("M877: Maximum extrusion distance reached: ");
          SERIAL_ECHO(total_extruded);
          SERIAL_ECHOLNPGM(" mm.");
        }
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
          case 0:
            return filament_load_detect(stepperE0, 0, verbose);
        #endif

        #if EXTRUDERS > 1 && E1_IS_TRINAMIC && AXIS_DRIVER_TYPE(E1, TMC2209)
          case 1:
            return filament_load_detect(stepperE1, 1, verbose);
        #endif

        #if EXTRUDERS > 2 && E2_IS_TRINAMIC && AXIS_DRIVER_TYPE(E2, TMC2209)
          case 2:
            return filament_load_detect(stepperE2, 2, verbose);
        #endif

        #if EXTRUDERS > 3 && E3_IS_TRINAMIC && AXIS_DRIVER_TYPE(E3, TMC2209)
          case 3:
            return filament_load_detect(stepperE3, 3, verbose);
        #endif

        #if EXTRUDERS > 4 && E4_IS_TRINAMIC && AXIS_DRIVER_TYPE(E4, TMC2209)
          case 4:
            return filament_load_detect(stepperE4, 4, verbose);
        #endif

        #if EXTRUDERS > 5 && E5_IS_TRINAMIC && AXIS_DRIVER_TYPE(E5, TMC2209)
          case 5:
            return filament_load_detect(stepperE5, 5, verbose);
        #endif

        #if EXTRUDERS > 6 && E6_IS_TRINAMIC && AXIS_DRIVER_TYPE(E6, TMC2209)
          case 6:
            return filament_load_detect(stepperE6, 6, verbose);
        #endif

        #if EXTRUDERS > 7 && E7_IS_TRINAMIC && AXIS_DRIVER_TYPE(E7, TMC2209)
          case 7:
            return filament_load_detect(stepperE7, 7, verbose);
        #endif

        default:
          if (verbose) {
            SERIAL_ECHOPGM("M877: Extruder E");
            SERIAL_ECHO(extruder);
            SERIAL_ECHOLNPGM(" is unavailable or does not use a Trinamic driver.");
          }
          return false;
      }
    }

  #endif // FILAMENT_LOAD_DETECTION

  void GcodeSuite::M877() {

    #if ENABLED(FILAMENT_LOAD_DETECTION)

      // Default to E0.
      const uint8_t extruder = parser.byteval('E', 0);

      // Verbose output is optional.
      const bool verbose = parser.seen_test('V');

      if (extruder >= EXTRUDERS) {
        if (verbose) {
          SERIAL_ECHOPGM("M877: Invalid extruder E");
          SERIAL_ECHOLN(extruder);
        }
        return;
      }

      filament_load_detect_extruder(extruder, verbose);

    #else

      SERIAL_ECHOLNPGM("M877: Filament load detection is disabled.");

    #endif
  }

#endif // HAS_TRINAMIC_CONFIG
