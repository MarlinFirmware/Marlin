/**
 * Marlin 3D Printer Firmware
 * Copyright (c) 2021 MarlinFirmware [https://github.com/MarlinFirmware/Marlin]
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

#include "../inc/MarlinConfigPre.h"
#include "../module/settings/setting.h"

typedef float xatc_array_t[XATC_MAX_POINTS];

/**
 * X-Twist calibration data, stored whole. These are measured values with no
 * fixed range, so they are raw floats rather than Setting<>. The defaults depend
 * on the probe bounds, so the reset is done by XATC::reset().
 */
struct xatc_settings_t : SettingsFeature<fourcc("XATC"), 1> {
  float spacing, start;
  xatc_array_t z_offset;

  static constexpr bool settings_raw() { return true; }
  static constexpr uint16_t settings_size() { return sizeof(float) * (2 + XATC_MAX_POINTS); }
  void settings_reset();
  void settings_save() const { SettingsIO::write(this, sizeof(*this)); }
  bool settings_load(const uint16_t ver, const uint16_t) {
    if (ver != settings_version()) return false;
    SettingsIO::read(this, sizeof(*this));
    return true;
  }
};

class XATC {
  static bool enabled;
public:
  static xatc_settings_t settings;

  static void reset();
  static void set_enabled(const bool ena) { enabled = ena; }
  static float compensation(const xy_pos_t &raw);
  static void print_points();
};

extern XATC xatc;
