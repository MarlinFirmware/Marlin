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
 * setting_gcode.h - G-code parsing and reporting for Setting<>
 *
 * Include this where G-code handlers or reports use Setting::parse / echo / report.
 * The work is done by a few shared functions (setting.cpp) so each Setting
 * only adds a call with its constants.
 */

#include "setting.h"

namespace SettingGcode {

  // If 'code' has a value, store it in 'v' converted from current units and clamped. Return true if seen.
  bool parse(const char code, float &v, const float_setting_desc_t * const d);
  bool parse(const char code, int32_t &v, const SettingUnits u, const int32_t vmin, const int32_t vmax);
  bool parse(const char code, bool &v);

  // Print " <code>" ahead of a value
  void report_prefix(const char code);

  // Print a value in current units
  void echo(const float v, const SettingUnits u);
  void echo(const float v, const float_setting_desc_t * const d);
  void echo(const int32_t v, const SettingUnits u);
  void echo(const bool v);

  // Integer types go through int32_t
  template<typename T>
  SETTING_INLINE bool parse(const char code, T &v, const SettingUnits u, const T vmin, const T vmax) {
    int32_t i = v;
    if (!parse(code, i, u, int32_t(vmin), int32_t(vmax))) return false;
    v = T(i);
    return true;
  }

  template<typename T>
  SETTING_INLINE void echo(const T v, const SettingUnits u) { echo(int32_t(v), u); }

  // Float settings pass their flash descriptor. Other types pass constants.
  template<typename INFO, typename T>
  struct Ops {
    SETTING_INLINE static bool parse(const char code, T &v) { return SettingGcode::parse(code, v, INFO::units(), INFO::vmin(), INFO::vmax()); }
    SETTING_INLINE static void echo(const T v) { SettingGcode::echo(v, INFO::units()); }
  };
  template<typename INFO>
  struct Ops<INFO, float> {
    SETTING_INLINE static bool parse(const char code, float &v) { return SettingGcode::parse(code, v, INFO::desc()); }
    SETTING_INLINE static void echo(const float v) { SettingGcode::echo(v, INFO::desc()); }
  };

} // SettingGcode

template<typename INFO, typename T>
SETTING_INLINE bool Setting<INFO, T>::parse(const char code) { return SettingGcode::Ops<INFO, T>::parse(code, value); }

template<typename INFO, typename T>
SETTING_INLINE void Setting<INFO, T>::echo() const { SettingGcode::Ops<INFO, T>::echo(value); }

template<typename INFO, typename T>
SETTING_INLINE void Setting<INFO, T>::report(const char code) const { SettingGcode::report_prefix(code); echo(); }

// Settings stored in other variables

template<typename INFO, typename T>
SETTING_INLINE bool SettingRef<INFO, T>::parse(const char code) const { return SettingGcode::Ops<INFO, T>::parse(code, value); }

template<typename INFO, typename T>
SETTING_INLINE void SettingRef<INFO, T>::echo() const { SettingGcode::Ops<INFO, T>::echo(value); }

template<typename INFO, typename T>
SETTING_INLINE void SettingRef<INFO, T>::report(const char code) const { SettingGcode::report_prefix(code); echo(); }

// bool settings

template<typename INFO>
SETTING_INLINE bool Setting<INFO, bool>::parse(const char code) { return SettingGcode::parse(code, value); }

template<typename INFO>
SETTING_INLINE void Setting<INFO, bool>::echo() const { SettingGcode::echo(value); }

template<typename INFO>
SETTING_INLINE void Setting<INFO, bool>::report(const char code) const { SettingGcode::report_prefix(code); echo(); }

// Array settings. Each element has its own descriptor (default, range, and units).

template<typename INFO, uint8_t N>
SETTING_INLINE bool SettingArray<INFO, N>::parse(const uint8_t i, const char code) {
  return SettingGcode::parse(code, item[i].value, INFO::desc(0) + i);
}

template<typename INFO, uint8_t N>
SETTING_INLINE void SettingArray<INFO, N>::report(const uint8_t i, const char code) const {
  SettingGcode::report_prefix(code); SettingGcode::echo(item[i].value, INFO::desc(0) + i);
}
