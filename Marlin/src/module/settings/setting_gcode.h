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

// Integer settings in linear units (M217 P G R U) need unit conversion in parse_int
#define SETTING_INT_LINEAR ENABLED(TOOLCHANGE_FILAMENT_SWAP)

namespace SettingGcode {

  // If 'code' has a value, store it in 'v' converted from current units and clamped. Return true if seen.
  bool parse(const char code, float &v, const float_setting_desc_t * const d);
  // Store an integer of 'size' bytes in place, so callers need no temporary
  bool parse_int(const char code, void * const v, const uint8_t size, const SettingUnits u, const int32_t vmin, const int32_t vmax);
  bool parse(const char code, bool &v);

  // Print " <code>" ahead of a value
  void report_prefix(const char code);

  // The same without a range: the value is not clamped
  bool parse(const char code, float &v, const SettingUnits u);

  // Per-axis values. The units of axis i come from k.
  bool parse_axis(const char code, float &v, const uint8_t i, const SettingAxisUnits k);
  // Parse and store each of the first n axes by its axis letter, if it has a value
  void parse_axes(float * const v, const uint8_t n, const SettingAxisUnits k);
  // Print " X<v> Y<v> ..." for the first n axes of a float or uint32_t array
  void report_axes(const void * const v, const bool is_int, const uint8_t n, const SettingAxisUnits k);

  // Print " <code><value>" for a float in current units
  void report(const char code, const float v, const float_setting_desc_t * const d);
  void report(const char code, const float v, const SettingUnits u);
  void report(const char code, const int32_t v, const SettingUnits u);

  // Print a value in current units
  void echo(const float v, const SettingUnits u);
  void echo(const float v, const float_setting_desc_t * const d);
  void echo(const int32_t v, const SettingUnits u);
  void echo(const bool v);

  // Integer types are clamped as int32_t
  template<typename T>
  SETTING_INLINE bool parse(const char code, T &v, const SettingUnits u, const T vmin, const T vmax) {
    return parse_int(code, &v, sizeof(T), u, int32_t(vmin), int32_t(vmax));
  }

  template<typename T>
  SETTING_INLINE void echo(const T v, const SettingUnits u) { echo(int32_t(v), u); }

  // Float settings pass their flash descriptor. Other types pass constants.
  template<typename INFO, typename T>
  struct Ops {
    SETTING_INLINE static bool parse(const char code, T &v) {
      static_assert(SETTING_INT_LINEAR || INFO::units() != SettingUnits::LINEAR, "Add this integer setting's feature to SETTING_INT_LINEAR.");
      return SettingGcode::parse(code, v, INFO::units(), INFO::vmin(), INFO::vmax());
    }
    SETTING_INLINE static void echo(const T v) { SettingGcode::echo(v, INFO::units()); }
    SETTING_INLINE static void report(const char code, const T v) { SettingGcode::report(code, int32_t(v), INFO::units()); }
  };
  template<typename INFO>
  struct Ops<INFO, float> {
    SETTING_INLINE static bool parse(const char code, float &v) { return SettingGcode::parse(code, v, INFO::desc()); }
    SETTING_INLINE static void echo(const float v) { SettingGcode::echo(v, INFO::desc()); }
    SETTING_INLINE static void report(const char code, const float v) { SettingGcode::report(code, v, INFO::desc()); }
  };

} // SettingGcode

template<typename INFO, typename T>
SETTING_INLINE bool Setting<INFO, T>::parse(const char code) { return SettingGcode::Ops<INFO, T>::parse(code, value); }

template<typename INFO, typename T>
SETTING_INLINE void Setting<INFO, T>::echo() const { SettingGcode::Ops<INFO, T>::echo(value); }

template<typename INFO, typename T>
SETTING_INLINE void Setting<INFO, T>::report(const char code) const { SettingGcode::Ops<INFO, T>::report(code, value); }

// Settings stored in other variables

template<typename INFO, typename T>
SETTING_INLINE bool SettingRef<INFO, T>::parse(const char code) const { return SettingGcode::Ops<INFO, T>::parse(code, value); }

template<typename INFO, typename T>
SETTING_INLINE void SettingRef<INFO, T>::echo() const { SettingGcode::Ops<INFO, T>::echo(value); }

template<typename INFO, typename T>
SETTING_INLINE void SettingRef<INFO, T>::report(const char code) const { SettingGcode::Ops<INFO, T>::report(code, value); }

// A value stored elsewhere, with units but no range. Integer elements are handled as floats.

template<typename INFO, typename T>
SETTING_INLINE bool SettingElemRef<INFO, T>::parse(const char code, float &f) const { return SettingGcode::parse(code, f, u); }

// A float is parsed in place
SETTING_INLINE bool setting_elem_parse(const char code, float &v, const SettingUnits u) { return SettingGcode::parse(code, v, u); }
SETTING_INLINE bool setting_elem_parse(const char code, uint32_t &v, const SettingUnits u) {
  float f;
  if (!SettingGcode::parse(code, f, u)) return false;
  v = uint32_t(f);
  return true;
}

template<typename INFO, typename T>
SETTING_INLINE bool SettingElemRef<INFO, T>::parse(const char code) const { return setting_elem_parse(code, value, u); }

template<typename INFO, typename T>
SETTING_INLINE void SettingElemRef<INFO, T>::echo() const { SettingGcode::echo(float(value), u); }

template<typename INFO, typename T>
SETTING_INLINE void SettingElemRef<INFO, T>::report(const char code) const { SettingGcode::report(code, float(value), u); }

template<typename INFO, typename T>
SETTING_INLINE bool SettingArrayRef<INFO, T>::parse(const uint8_t i, const char code, float &f) const {
  return SettingGcode::parse_axis(code, f, i, INFO::axis_units());
}

template<typename INFO, typename T>
SETTING_INLINE void SettingArrayRef<INFO, T>::parse_axes(const uint8_t n) const {
  SettingGcode::parse_axes(array, n, INFO::axis_units());
}

template<typename INFO, typename T>
SETTING_INLINE void SettingArrayRef<INFO, T>::report_axes(const uint8_t n) const {
  SettingGcode::report_axes(array, T(1) / T(2) == 0, n, INFO::axis_units());
}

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
  SettingGcode::report(code, item[i].value, INFO::desc(0) + i);
}
