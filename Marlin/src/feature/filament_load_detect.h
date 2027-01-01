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
#pragma once

/**
 * feature/filament_load_detect.h
 * Load filament until StallGuard shows that it reached the hotend
 */

#include "../inc/MarlinConfig.h"

// Settings for one extruder, set by M877 or the menu and saved with M500
typedef struct {
  uint16_t current,         // (mA) Motor current while detecting
           threshold,       // SG_RESULT average below this means "loaded"
           feedrate,        // (mm/min)
           interval;        // (ms) Sampling time per step
  uint8_t startup_samples,  // Samples to ignore at the start
          samples;          // Samples in the rolling average
  float step_size,          // (mm) Distance per step
        max_length;         // (mm) Give up after this distance
} load_detect_settings_t;

class FilamentLoadDetect {
  public:
    // Limits shared by M877 and the menu
    static constexpr uint16_t current_min = 50, current_max = 2000,
                              threshold_max = 510,
                              feedrate_min = 30, feedrate_max = 6000,
                              interval_min = 1, interval_max = 999;
    static constexpr uint8_t samples_max = 32;
    static constexpr float step_min = 0.1f, step_max = 5.0f,
                           length_min = 1.0f,
                           length_max = TERN(PREVENT_LENGTHY_EXTRUDE, EXTRUDE_MAXLENGTH, 2000);

    static load_detect_settings_t settings[EXTRUDERS];

    // Only extruders with a TMC2209 can detect a load
    static bool available(const uint8_t e);

    static void reset();

    // Extrude until the load is detected. Return true if it was.
    static bool load(const uint8_t e, const bool verbose);
};

extern FilamentLoadDetect load_detect;
