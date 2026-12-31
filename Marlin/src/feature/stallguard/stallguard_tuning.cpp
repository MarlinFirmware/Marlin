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

#include "../../inc/MarlinConfig.h"

#if ENABLED(STALLGUARD_TUNING)

#include "stallguard_tuning.h"
#include "../../module/endstops.h"
#include "../../lcd/marlinui.h"

#if ENABLED(FT_MOTION)
  #include "../../module/ft_motion.h"
#endif

#if HAS_LEVELING
  #include "../bedlevel/bedlevel.h"
#endif

StallGuardTuning stallguard_tuner; // Global instance of the StallGuardTuning class

// Do 'F(stepper)' for every driver taking part in tuning the current axis. CoreXY moves X and Y.
#define FOR_TUNED_STEPPERS(F) do{ \
  if (TERN0(CORE_IS_XY, true) || axis_tuned == X_AXIS) { \
    TERN_(X_SENSORLESS, F(stepperX)); \
    TERN_(X2_SENSORLESS, F(stepperX2)); \
  } \
  if (TERN0(CORE_IS_XY, true) || axis_tuned == Y_AXIS) { \
    TERN_(Y_SENSORLESS, F(stepperY)); \
    TERN_(Y2_SENSORLESS, F(stepperY2)); \
  } \
}while(0)

// ---------------------------------------------------------------------------
// Automatic stallguard threshold tuning procedure (StallGuard2 and StallGuard4)
// Cartesian or CoreXY printers
// Only for X and Y axes
//
// The position of the axis is not needed. It moves away from its home end and
// back, so it must be parked near the home end with room to make that move.
// ---------------------------------------------------------------------------
void StallGuardTuning::tune_axis(const AxisEnum axis) {
  tuning_success = false;
  tuning_finished = false;
  results_ready = false;
  aborted = false;
  TERN_(HAS_STANDARD_MOTION, std_tuning_success = false);
  TERN_(FT_MOTION, ftm_tuning_success = false);

  axis_tuned = axis;
  dist_speed_mm = motion.homing_feedrate(axis);
  away_dir = -(axis == X_AXIS ? X_HOME_DIR : Y_HOME_DIR);

  TERN_(HAS_MARLINUI_MENU, ui.refresh());

  planner.synchronize();

  {
    // Leveling, endstops and driver settings are restored at the end of this scope
    TERN_(HAS_LEVELING, TEMPORARY_BED_LEVELING_STATE(false));
    TERN_(HOMING_HYBRID_THRESHOLD, const TemporaryHomingHybridThreshold temp_hybrid_thrs(axis));
    const TemporaryGlobalEndstopsState temp_endstops(false);

    // Tune at 50% of the configured current to optimize back EMF, but at least 400 mA.
    // CoreXY uses X_CURRENT for both motors.
    tuning_mA = _MAX(400, (TERN0(CORE_IS_XY, true) || axis == X_AXIS
                       ? TERN0(X_SENSORLESS, X_CURRENT) : TERN0(Y_SENSORLESS, Y_CURRENT)) / 2);

    // Keep the current settings of the drivers
    uint16_t old_mA[4];
    int16_t old_thrs[4];
    uint8_t i = 0;
    #define _SG_SAVE(ST) do{ old_mA[i] = ST.getMilliamps(); old_thrs[i] = ST.homing_threshold(); ST.rms_current(tuning_mA); ++i; }while(0)
    FOR_TUNED_STEPPERS(_SG_SAVE);

    // Set up StallGuard as for homing
    const sensorless_t stealth_states = motion.sensorless_axis_homing_start(axis);
    #if SENSORLESS_STALLGUARD_DELAY
      safe_delay(SENSORLESS_STALLGUARD_DELAY);
    #endif

    // As in G28, a TMC2209 only signals a stall near the homing speed
    #define _SG_ARM(ST) tmc_set_stallguard_speed(ST, dist_speed_mm)
    FOR_TUNED_STEPPERS(_SG_ARM);

    uint8_t stallguard_type = SG_NONE;
    #if X_SENSORLESS
      if (axis == X_AXIS) stallguard_type = tmc_stallguard_version(stepperX);
    #endif
    #if Y_SENSORLESS
      if (axis == Y_AXIS) stallguard_type = tmc_stallguard_version(stepperY);
    #endif

    // Local helper to select the proper tuning routine based on stallguard version
    // Send logs to the terminal
    auto do_tune = [&]() {
      int16_t sg_thrs = 0;

      switch (stallguard_type) {
        #if ANY(X_HAS_SG2, Y_HAS_SG2)
          case SG_STALLGUARD2: sg_thrs = tune_sg2(); break;
        #endif
        #if ANY(X_HAS_SG4, Y_HAS_SG4)
          case SG_STALLGUARD4: sg_thrs = tune_sg4(); break;
        #endif
      }

      const bool using_ftMotion = ENABLED(NO_STANDARD_MOTION) || TERN0(FT_MOTION, ftMotion.cfg.active);

      SERIAL_ECHO(axis == X_AXIS ? F("X") : F("Y"), using_ftMotion ? F(" FTM") : F(" Std Motion"));
      if (tuning_success)
        SERIAL_ECHOLNPGM(" SG threshold: ", sg_thrs);
      else
        SERIAL_ECHOLNPGM(" SG Tuning failed");

      return sg_thrs;
    };

    #if ENABLED(NO_STANDARD_MOTION)
      ftm_sg_thrs = do_tune();
      ftm_tuning_success = tuning_success;
    #else
      // If FT_MOTION is available, run first pass with FTM active
      // then second with FTM inactive. Otherwise run a single pass.
      #if ENABLED(FT_MOTION)
        auto set_ftm = [](const bool active) {
          planner.synchronize();
          if (ftMotion.cfg.setActive(active) && active) ftMotion.init();
        };
        const bool old_ftm = ftMotion.cfg.active;
        set_ftm(true);
        ftm_sg_thrs = do_tune();
        ftm_tuning_success = tuning_success;
        set_ftm(false);
        tuning_success = false;
      #endif
      // Tune for standard motion
      if (!aborted) {
        std_sg_thrs = do_tune();
        std_tuning_success = tuning_success;
      }
      // Restore FT_MOTION cfg.active
      TERN_(FT_MOTION, set_ftm(old_ftm));
    #endif

    // Restore the drivers
    planner.synchronize();
    motion.sensorless_axis_homing_end(axis, stealth_states);
    i = 0;
    #define _SG_RESTORE(ST) do{ ST.rms_current(old_mA[i]); ST.homing_threshold(old_thrs[i]); ++i; }while(0)
    FOR_TUNED_STEPPERS(_SG_RESTORE);
    TERN_(SPI_ENDSTOPS, endstops.clear_endstop_state());
    #if SENSORLESS_STALLGUARD_DELAY
      safe_delay(SENSORLESS_STALLGUARD_DELAY);
    #endif
  }

  // Steps may have been lost, so the axis needs homing again
  motion.set_current_from_steppers_for_axis(ALL_AXES_ENUM);
  motion.sync_plan_position();
  motion.set_axis_never_homed(axis);

  if (aborted) SERIAL_ECHOLNPGM("Aborted.");

  tuning_finished = true;
  results_ready = true;
  TERN_(HAS_MARLINUI_MENU, ui.refresh());
}

#if ANY(X_HAS_SG2, Y_HAS_SG2)
// StallGuard2 tuning procedure
// SGT (sensitivity) is adjusted until the free running SG_RESULT is in the range 80-120.
// SGT range is -64 to 63. A higher SGT is less sensitive and gives a higher SG_RESULT.
// The final SGT possibly differs between standard motion and FT_MOTION.
// In this later case as the proposed values are in the range, you can choose one or another
int16_t StallGuardTuning::tune_sg2() {
  int16_t sg_thrs = 0; // Indifferent value for SGT, free move
  int8_t last_dir = 0;

  // The first move is a free move with a SGT value of 0
  // Values are from Stallguard2 TMC datasheet (SG_RESULT before stall 0-100)
  while (!tuning_success) {

    // Set homing threshold to sg_thrs and set motion for sampling
    if (!sampling_motion(sg_thrs)) break;

    // Compute median SG_RESULT
    const uint16_t sg_result_test = compute_median();

    const int8_t dir = sg_result_test > 120 ? -1 : sg_result_test < 80 ? 1 : 0;

    // In range, or one step goes right over the range: take the less sensitive side
    if (!dir || dir == -last_dir) {
      if (dir > 0) ++sg_thrs;
      tuning_success = true;
      break;
    }

    if (!WITHIN(sg_thrs + dir, -64, 63)) break; // No valid SGT found, tuning failed
    sg_thrs += dir;
    last_dir = dir;
  }
  return sg_thrs;
}
#endif // Any HAS_SG2

#if ANY(X_HAS_SG4, Y_HAS_SG4)
// StallGuard4 sensibility threshold SGTHRS range is 0-255
// SG_RESULT range 0-510. Represents motor load. Higher SG_RESULT is, lower is the load
// Do one forward and one backward move, collect SG results in a histogram and compute median value
// Median SG_RESULT represents the value of the cruise travel regardless of the chosen motion system
// To detect a motor stall, SG_RESULT must be < SGTHRS * 2 (Stallguard4 specs)
// Take one sixth of median SG_RESULT, progressively increase SGTHRS and find the first value that will trigger the endstop during motion (in fact during accelration)
// The final SGTHRS possibly differs between standard motion and FT_MOTION.
// In this later case the best value is the lowest SG_THRS proposed
int16_t StallGuardTuning::tune_sg4() {

  if (!sampling_motion(0)) return 0;

  // Compute median of SG_RESULT values sampled during the free move, divide by 2 to have a SG_THRS
  const int16_t sg_thrs_median = _MIN(compute_median() / 2, 255);

  // Set the first SGTHRS value to 33% of median to avoid stall on acceleration or deceleration
  int16_t sg_thrs = sg_thrs_median / 3;

  stall_detected = false;
  stall_detection_procedure_active = true; // Set the stall_detection_procedure_active to true, used in planner.endstop_triggered()

  // Enable endstops to detect the stall
  endstops.hit_on_purpose();
  endstops.enable(true);

  while (!stall_detected && sg_thrs < sg_thrs_median) {

    // Set the test threshold and generate the motion
    set_homing_treshold(sg_thrs);

    if (!out_and_back(false)) break;

    sg_thrs++;
  }

  // Tuning is finished, disable endstops
  endstops.enable(false);
  endstops.hit_on_purpose();

  stall_detection_procedure_active = false; // Set the stall_detection_procedure_active to false
  if (stall_detected && !aborted) {
    tuning_success = true;
    sg_thrs = _MAX(sg_thrs - 10, 0); // Reduce the threshold by 10 to avoid false stall detection during homing
  }
  return sg_thrs;
}
#endif // Any HAS_SG4

// Move away from the home end by dist_speed_mm and back again.
// Return false if the moves were cut short by something other than the stall being looked for.
bool StallGuardTuning::out_and_back(const bool sample) {
  const xyze_pos_t start_pos = motion.position;
  const int32_t start_steps = stepper.position(axis_tuned);

  xyze_pos_t target_pos = start_pos;
  target_pos[axis_tuned] += away_dir * dist_speed_mm;
  planner.buffer_line(target_pos, dist_speed_mm, 0);
  planner.buffer_line(start_pos, dist_speed_mm, 0);

  // Synchronize planner will allow sampling via marlin.idle() until the moves end
  sg_sampling_active = sample;
  planner.synchronize();
  sg_sampling_active = false;

  if (stepper.position(axis_tuned) == start_steps) return true;

  // The moves were stopped early. Get the real position back.
  motion.set_current_from_steppers_for_axis(ALL_AXES_ENUM);
  motion.sync_plan_position();

  #if ANY(X_HAS_SG4, Y_HAS_SG4)
    if (stall_detection_procedure_active && stall_detected) {
      // Return to the start so the next moves don't drift away
      endstops.enable(false);
      endstops.hit_on_purpose();
      motion.position = start_pos;
      planner.buffer_line(start_pos, dist_speed_mm, 0);
      planner.synchronize();
      return true;
    }
  #endif

  aborted = true;
  return false;
}

// Forward and backward move to sample SG_RESULT with the homing threshold set to thrs
bool StallGuardTuning::sampling_motion(const int16_t thrs) {
  ZERO(sampling_hist);
  set_homing_treshold(thrs);
  return out_and_back(true);
}

void StallGuardTuning::add_sample(const uint16_t sg_result) {
  uint16_t &bin = sampling_hist[_MIN(sg_result, uint16_t(hist_size - 1))];
  if (bin < 0xFFFF) ++bin;
}

// These function is called by marlin.idle() for sampling SG_RESULT during the tuning procedure
// SG_RESULT range is 0-1023 for StallGuard2 and 0-510 for StallGuard4
// SG_RESULT is axis related
void StallGuardTuning::sampling() {
  if (!sg_sampling_active) return; // Sample only when sampling is active

  #define _SG_SAMPLE(ST) add_sample(tmc_sg_result(ST))
  FOR_TUNED_STEPPERS(_SG_SAMPLE);
}

// Compute medain value of the sampling histogram
uint16_t StallGuardTuning::compute_median() {
  uint32_t total = 0;
  for (uint16_t v = 0; v < hist_size; v++) total += sampling_hist[v];

  uint32_t cumulative = 0;
  for (uint16_t v = 0; v < hist_size; v++) {
    cumulative += sampling_hist[v];
    if (cumulative > total / 2) return v;
  }
  return 0;
}

void StallGuardTuning::set_homing_treshold(const int16_t threshold) {
  #define _SG_THRESHOLD(ST) ST.homing_threshold(threshold)
  FOR_TUNED_STEPPERS(_SG_THRESHOLD);
}

#endif // ENABLED(STALLGUARD_TUNING)
