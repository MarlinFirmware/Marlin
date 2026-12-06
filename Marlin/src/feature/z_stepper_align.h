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
 * feature/z_stepper_align.h
 */

#include "../inc/MarlinConfig.h"
#include "../module/settings/setting.h"

/**
 * Z stepper alignment positions, stored whole. These are calibration coordinates
 * (probe points and stepper locations), so they are raw values rather than Setting<>.
 * The defaults depend on the probe bounds, so the reset is done by ZStepperAlign::reset_to_default().
 */
struct zsa_settings_t : SettingsFeature<fourcc("ZSAA"), 1> {
  xy_pos_t xy[NUM_Z_STEPPERS];                // M422 S X Y
  #if HAS_Z_STEPPER_ALIGN_STEPPER_XY
    xy_pos_t stepper_xy[NUM_Z_STEPPERS];      // M422 W X Y
  #endif

  static constexpr bool settings_raw() { return true; }
  static constexpr uint16_t settings_size() { return sizeof(xy_pos_t) * NUM_Z_STEPPERS * TERN(HAS_Z_STEPPER_ALIGN_STEPPER_XY, 2, 1); }
  void settings_reset();
  void settings_save() const { SettingsIO::write(this, sizeof(*this)); }
  bool settings_load(const uint16_t ver, const uint16_t) {
    if (ver != settings_version()) return false;
    SettingsIO::read(this, sizeof(*this));
    return true;
  }
};

class ZStepperAlign {
  public:
    static zsa_settings_t settings;

    static void reset_to_default();
};

extern ZStepperAlign z_stepper_align;
