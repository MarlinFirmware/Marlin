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
#pragma once

/**
 * feature/stallguard/stallguard_tuning.h
 *
 * Find a StallGuard threshold from SG_RESULT during free-running moves. Used by M49
 * when the axis can't be pushed on its end: CoreXY, or without EMERGENCY_PARSER.
 */

#include "../../inc/MarlinConfigPre.h"

#include "../tmc_util.h"
#include "../../module/stepper.h"
#include "../../module/planner.h"
#include "../../module/motion.h"

class StallGuardTuning {

public:
  // Tune the given axis (X or Y) with moves of the given distance (0 = default).
  // Return true if a threshold was found.
  bool tune_axis(const AxisEnum axis, const float distance, int16_t &threshold);

  #if ANY(X_HAS_SG4, Y_HAS_SG4)
    bool is_stall_detection_active() { return stall_detection_procedure_active; }
    void setStallDetected(const bool detected) { stall_detected = detected; }
  #endif

  // Sampling function called in marlin.idle() during tuning
  void sampling();

private:

  #if ANY(X_HAS_SG2, Y_HAS_SG2)
    // Tune StallGuard for a given axis with StallGuard2 driver(s) (for TMC2130/2208/2660 or TMC2240 in SG2 mode)
    // Returns the optimal SGT value (-64 to 63) or -128 if tuning failed
    int16_t tune_sg2();
  #endif

  #if ANY(X_HAS_SG4, Y_HAS_SG4)
    // Tune StallGuard for a given axis with StallGuard4 driver(s) (for TMC2209 or TMC2240 in SG4 mode)
    // Returns the optimal SGTHRS value (0-255) or -1 if tuning failed
    int16_t tune_sg4();
  #endif

  // Move away from the home end and back. Return false if the move was cut short (M410).
  bool out_and_back(const bool sample);

  // Move with the homing threshold set to thrs, sampling SG_RESULT into the histogram
  bool sampling_motion(const int16_t thrs);

  // Median of the sampling histogram, used to determine the optimal threshold for StallGuard
  uint16_t compute_median();

  // Add one SG_RESULT reading to the histogram
  void add_sample(const uint16_t sg_result);

  // Set Homing threshold
  void set_homing_threshold(const int16_t threshold);

  bool sg_sampling_active;                   // Flag to indicate sampling is active, used to trigger SG_RESULT sampling in marlin.idle()

  bool tuning_success;                       // A threshold was found
  bool aborted;                              // The moves were cut short, so give up

  #if ANY(X_HAS_SG4, Y_HAS_SG4)
    bool stall_detection_procedure_active;
    bool stall_detected;
  #endif

  AxisEnum axis_tuned;                      // Axis to be tuned
  float speed_mm_s, travel_mm;              // Test speed and distance
  int8_t away_dir;                          // Direction away from the home end of the axis

  // Histogram for SG_RESULT sampling during tuning. Max SG_RESULT is 510 for SG4, 1023 for SG2.
  // Higher readings are counted in the last bin.
  #if ANY(X_HAS_SG2, Y_HAS_SG2)
    static constexpr uint16_t hist_size = 1024;
  #else
    static constexpr uint16_t hist_size = 511;
  #endif
  uint16_t sampling_hist[hist_size];
};

extern StallGuardTuning stallguard_tuner;
