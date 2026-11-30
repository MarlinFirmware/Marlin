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
 * setting.cpp - Shared code for Setting<>
 *
 * Unused functions are dropped by the linker.
 */

#include "setting_gcode.h"
#include "../../gcode/parser.h"
#include "../../core/serial.h"

// Keep shared code out of line so each Setting adds only a call
#define SETTING_SHARED __attribute__((noinline))

// Clamp a float to a setting's range
SETTING_SHARED float setting_clamp_float(const float f, const float_setting_desc_t * const pd) {
  const float lo = pgm_read_float(&pd->vmin);
  if (f < lo) return lo;
  const float hi = pgm_read_float(&pd->vmax);
  return f > hi ? hi : f;
}

namespace SettingGcode {

  SETTING_SHARED bool parse(const char code, float &v, const SettingUnits u) {
    if (!parser.seenval(code)) return false;
    switch (u) {
      case SettingUnits::LINEAR:     v = parser.value_linear_units(); break;
      case SettingUnits::PER_LINEAR: v = parser.value_per_axis_units(AxisEnum(0)); break;
      #if HAS_EXTRUDERS
        case SettingUnits::E_UNITS:    v = parser.value_axis_units(E_AXIS); break;
        case SettingUnits::E_FEEDRATE: v = MMM_TO_MMS(parser.value_axis_units(E_AXIS)); break;
        case SettingUnits::E_VOLUMETRIC:     v = parser.value_axis_units(E_AXIS); break;
        case SettingUnits::PER_E_VOLUMETRIC: v = parser.value_per_axis_units(E_AXIS); break;
      #endif
      #if HAS_TEMPERATURE
        case SettingUnits::CELSIUS:  v = parser.value_celsius(); break;
      #endif
      default:                       v = parser.value_float(); break;
    }
    return true;
  }

  SETTING_SHARED bool parse(const char code, float &v, const float_setting_desc_t * const pd) {
    float f;
    if (!parse(code, f, SettingUnits(pgm_read_byte(&pd->units)))) return false;
    v = setting_clamp_float(f, pd);
    return true;
  }

  SETTING_SHARED bool parse_int(const char code, void * const v, const uint8_t size, const SettingUnits u, const int32_t vmin, const int32_t vmax) {
    if (!parser.seenval(code)) return false;
    int32_t i;
    switch (u) {
      #if SETTING_INT_LINEAR
        case SettingUnits::LINEAR: i = int32_t(parser.value_linear_units()); break;  // Truncated, as before
      #endif
      #if HAS_TEMPERATURE
        case SettingUnits::CELSIUS: i = int32_t(parser.value_celsius()); break;
      #endif
      default:                    i = parser.value_long(); break;
    }
    i = constrain(i, vmin, vmax);
    switch (size) {
      case 1:  *(uint8_t*)v  = uint8_t(i);  break;
      case 2:  *(uint16_t*)v = uint16_t(i); break;
      default: *(uint32_t*)v = uint32_t(i); break;
    }
    return true;
  }

  // A bool parameter with no value means 'true'
  SETTING_SHARED bool parse(const char code, bool &v) {
    if (!parser.seen(code)) return false;
    v = parser.value_bool();
    return true;
  }

  SETTING_SHARED void report_prefix(const char code) { SERIAL_CHAR(' ', code); }

  SETTING_SHARED void echo(const float v, const SettingUnits u) {
    switch (u) {
      case SettingUnits::LINEAR:
      case SettingUnits::PER_LINEAR:
      case SettingUnits::E_UNITS:    SERIAL_ECHO(LINEAR_UNIT(v)); break;
      case SettingUnits::E_VOLUMETRIC:
      case SettingUnits::PER_E_VOLUMETRIC: SERIAL_ECHO(VOLUMETRIC_UNIT(v)); break;
      case SettingUnits::E_FEEDRATE: SERIAL_ECHO(LINEAR_UNIT(MMS_TO_MMM(v))); break;
      default:                       SERIAL_ECHO(v); break;
    }
  }

  SETTING_SHARED void echo(const float v, const float_setting_desc_t * const pd) {
    echo(v, SettingUnits(pgm_read_byte(&pd->units)));
  }

  SETTING_SHARED void report(const char code, const float v, const SettingUnits u) {
    report_prefix(code);
    echo(v, u);
  }

  SETTING_SHARED void report(const char code, const float v, const float_setting_desc_t * const d) {
    report(code, v, SettingUnits(pgm_read_byte(&d->units)));
  }

  // Bit mask of the rotational axes
  static constexpr uint16_t rotary = (uint16_t(ENABLED(AXIS4_ROTATES)) << 3) | (uint16_t(ENABLED(AXIS5_ROTATES)) << 4)
    | (uint16_t(ENABLED(AXIS6_ROTATES)) << 5) | (uint16_t(ENABLED(AXIS7_ROTATES)) << 6)
    | (uint16_t(ENABLED(AXIS8_ROTATES)) << 7) | (uint16_t(ENABLED(AXIS9_ROTATES)) << 8);

  static SETTING_SHARED SettingUnits axis_units(const uint8_t i, const SettingAxisUnits k) {
    if (i >= NUM_AXES)
      return k == SettingAxisUnits::PER_UNIT ? SettingUnits::PER_E_VOLUMETRIC
           : k == SettingAxisUnits::LINEAR   ? SettingUnits::LINEAR : SettingUnits::E_VOLUMETRIC;
    if ((rotary >> i) & 1) return SettingUnits::NONE;
    return k == SettingAxisUnits::PER_UNIT ? SettingUnits::PER_LINEAR : SettingUnits::LINEAR;
  }

  SETTING_SHARED bool parse_axis(const char code, float &v, const uint8_t i, const SettingAxisUnits k) {
    return parse(code, v, axis_units(i, k));
  }

  SETTING_SHARED void parse_axes(float * const v, const uint8_t n, const SettingAxisUnits k) {
    for (uint8_t i = 0; i < n; ++i) parse_axis(AXIS_CHAR(i), v[i], i, k);
  }

  SETTING_SHARED void report_axes(const void * const v, const bool is_int, const uint8_t n, const SettingAxisUnits k) {
    for (uint8_t i = 0; i < n; ++i)
      report(AXIS_CHAR(i), is_int ? float(((const uint32_t*)v)[i]) : ((const float*)v)[i], axis_units(i, k));
  }

  // Integers in linear units (or temperatures, with M149) print in current units, as a float
  SETTING_SHARED void echo(const int32_t v, const SettingUnits u) {
    if (u == SettingUnits::LINEAR) SERIAL_ECHO(LINEAR_UNIT(float(v)));
    #if ENABLED(TEMPERATURE_UNITS_SUPPORT)
      else if (u == SettingUnits::CELSIUS) SERIAL_ECHO(parser.to_temp_units(celsius_t(v)));
    #endif
    else SERIAL_ECHO(v);
  }

  SETTING_SHARED void report(const char code, const int32_t v, const SettingUnits u) {
    report_prefix(code);
    echo(v, u);
  }

  SETTING_SHARED void echo(const bool v) { SERIAL_ECHO(AS_DIGIT(v)); }

} // SettingGcode

SETTING_SHARED void setting_reset_float(float &v, const float_setting_desc_t * const d) {
  v = pgm_read_float(&d->dflt);
}

SETTING_SHARED void setting_reset_floats(float * const v, const uint8_t n, const float_setting_desc_t * const d) {
  for (uint8_t i = 0; i < n; ++i) setting_reset_float(v[i], d + i);
}

#if ENABLED(EEPROM_BLOCK_LAYOUT)

  SETTING_SHARED void SettingsIO::load_floats(float * const v, const uint8_t n, const float_setting_desc_t * const d) {
    for (uint8_t i = 0; i < n; ++i) load_float(v[i], d + i);
  }

  SETTING_SHARED void SettingsIO::load_float(float &v, const float_setting_desc_t * const pd) {
    float f;
    const bool ok = read(&f, sizeof(f));  // Missing from an older block?
    if (validating()) return;
    if (ok && f == f) v = setting_clamp_float(f, pd);
    else setting_reset_float(v, pd);      // Missing, or NaN from blank or corrupt storage
  }

#endif
