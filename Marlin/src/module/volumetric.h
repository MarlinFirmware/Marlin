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
 * module/volumetric.h - Volumetric extrusion settings (M200)
 */

#include "../inc/MarlinConfig.h"

#if HAS_VOLUMETRIC_EXTRUSION

#include "settings/setting.h"

// Filament diameter (mm) of each extruder, typically around 1.75 or 2.85. The range is the one of the menu.
#define _FILAMENT_DIA_DESC(N) { DEFAULT_NOMINAL_FILAMENT_DIA, 1.5f, 3.25f, SettingUnits::LINEAR },
struct FilamentDiameter {
  typedef ValueFormat_float43 format_t;
  typedef float type_t;
  static constexpr SettingUnits units() { return SettingUnits::LINEAR; }
  static constexpr float dflt() { return DEFAULT_NOMINAL_FILAMENT_DIA; }
  static constexpr float vmin() { return 1.5f; }
  static constexpr float vmax() { return 3.25f; }
  static const float_setting_desc_t* desc(const uint8_t=0) {
    static const float_setting_desc_t d[EXTRUDERS] SETTING_PROGMEM = { REPEAT(EXTRUDERS, _FILAMENT_DIA_DESC) };
    return d;
  }
};
#undef _FILAMENT_DIA_DESC

#if ENABLED(VOLUMETRIC_EXTRUDER_LIMIT)
  // Maximum volumetric flow (mm^3/sec) of each extruder. 0 disables the limit.
  #define _VOLUMETRIC_LIMIT_DESC(N) { DEFAULT_VOLUMETRIC_EXTRUDER_LIMIT, 0, VOLUMETRIC_EXTRUDER_LIMIT_MAX, SettingUnits::NONE },
  struct VolumetricExtruderLimit {
    typedef ValueFormat_float42_52 format_t;
    typedef float type_t;
    static constexpr SettingUnits units() { return SettingUnits::NONE; }
    static constexpr float dflt() { return DEFAULT_VOLUMETRIC_EXTRUDER_LIMIT; }
    static constexpr float vmin() { return 0; }
    static constexpr float vmax() { return VOLUMETRIC_EXTRUDER_LIMIT_MAX; }
    static const float_setting_desc_t* desc(const uint8_t=0) {
      static const float_setting_desc_t d[EXTRUDERS] SETTING_PROGMEM = { REPEAT(EXTRUDERS, _VOLUMETRIC_LIMIT_DESC) };
      return d;
    }
  };
  #undef _VOLUMETRIC_LIMIT_DESC
#endif

SETTING_INFO_BOOL(VolumetricEnabled, ENABLED(VOLUMETRIC_DEFAULT_ON));

// Volumetric extrusion settings, stored in the "VOLU" block. Arrays are indexed by extruder.
struct volumetric_settings_t : SettingsFeature<fourcc("VOLU"), 1> {
  SettingArray<FilamentDiameter, EXTRUDERS> filament_size;          // M200 D
  #if ENABLED(VOLUMETRIC_EXTRUDER_LIMIT)
    SettingArray<VolumetricExtruderLimit, EXTRUDERS> extruder_limit;  // M200 L
  #endif
  Setting<VolumetricEnabled> enabled;                               // M200 S
  #if ENABLED(VOLUMETRIC_EXTRUDER_LIMIT)
    SETTINGS_STORED(filament_size, extruder_limit, enabled)
  #else
    SETTINGS_STORED(filament_size, enabled)
  #endif
};

extern volumetric_settings_t volumetric;

#endif // HAS_VOLUMETRIC_EXTRUSION
