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

// Clamp a float to a setting's range. NaN (from blank or corrupt storage) gives the default.
static SETTING_SHARED float clamp_float(const float f, const float_setting_desc_t * const pd) {
  float_setting_desc_t d;
  memcpy_P(&d, pd, sizeof(d));
  return (f != f) ? d.dflt : constrain(f, d.vmin, d.vmax);
}

namespace SettingGcode {

  SETTING_SHARED bool parse(const char code, float &v, const float_setting_desc_t * const pd) {
    if (!parser.seenval(code)) return false;
    float f;
    switch (SettingUnits(pgm_read_byte(&pd->units))) {
      case SettingUnits::LINEAR:     f = parser.value_linear_units(); break;
      #if HAS_EXTRUDERS
        case SettingUnits::E_UNITS:    f = parser.value_axis_units(E_AXIS); break;
        case SettingUnits::E_FEEDRATE: f = MMM_TO_MMS(parser.value_axis_units(E_AXIS)); break;
      #endif
      #if HAS_TEMPERATURE
        case SettingUnits::CELSIUS:  f = parser.value_celsius(); break;
      #endif
      default:                       f = parser.value_float(); break;
    }
    v = clamp_float(f, pd);
    return true;
  }

  SETTING_SHARED bool parse(const char code, int32_t &v, const SettingUnits u, const int32_t vmin, const int32_t vmax) {
    if (!parser.seenval(code)) return false;
    int32_t i;
    switch (u) {
      case SettingUnits::LINEAR:  i = int32_t(parser.value_linear_units()); break;  // Truncated, as before
      #if HAS_TEMPERATURE
        case SettingUnits::CELSIUS: i = int32_t(parser.value_celsius()); break;
      #endif
      default:                    i = parser.value_long(); break;
    }
    v = constrain(i, vmin, vmax);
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
      case SettingUnits::E_UNITS:    SERIAL_ECHO(LINEAR_UNIT(v)); break;
      case SettingUnits::E_FEEDRATE: SERIAL_ECHO(LINEAR_UNIT(MMS_TO_MMM(v))); break;
      default:                       SERIAL_ECHO(v); break;
    }
  }

  SETTING_SHARED void echo(const float v, const float_setting_desc_t * const pd) {
    echo(v, SettingUnits(pgm_read_byte(&pd->units)));
  }

  // Integers in linear units print in current units, as a float
  SETTING_SHARED void echo(const int32_t v, const SettingUnits u) {
    if (u == SettingUnits::LINEAR) SERIAL_ECHO(LINEAR_UNIT(float(v)));
    else SERIAL_ECHO(v);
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
    if (!read(&f, sizeof(f))) f = NAN;  // Missing from an older block
    if (!validating()) v = clamp_float(f, pd);
  }

#endif
