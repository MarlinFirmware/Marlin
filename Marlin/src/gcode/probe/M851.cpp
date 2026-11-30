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

#include "../../inc/MarlinConfig.h"

#if HAS_BED_PROBE

#include "../gcode.h"
#include "../../feature/bedlevel/bedlevel.h"
#include "../../module/probe.h"
#include "../../module/settings/setting_gcode.h"

// One shared message for all three axes
static void range_error(const char axis, const float vmin, const float vmax) {
  #if ENABLED(MARLIN_SMALL_BUILD)
    SERIAL_ECHOLNPGM("?");
  #else
    SERIAL_CHAR('?', axis);
    SERIAL_ECHOLNPGM(" out of range (", vmin, " to ", vmax, ")");
  #endif
}

/**
 * M851: Set the nozzle-to-probe offsets in current units
 */
void GcodeSuite::M851() {
  // No parameters? Show current state.
  if (!parser.seen("XYZ")) return M851_report();

  // Start with current offsets and modify
  xyz_pos_t offs = probe.offset;

  // Assume no errors
  bool ok = true;

  if (parser.seenval('X')) {
    const float x = parser.value_linear_units();
    #if HAS_PROBE_XY_OFFSET
      typedef SettingRef<ProbeOffsetX> ref_t;
      if (ref_t::in_range(x))
        offs.x = x;
      else {
        range_error('X', ref_t::vmin(), ref_t::vmax());
        ok = false;
      }
    #else
      if (x) SERIAL_ECHOLNPGM(GCODE_ERR_MSG("X must be 0 (NOZZLE_AS_PROBE).")); // ...but let 'ok' stay true
    #endif
  }

  if (parser.seenval('Y')) {
    const float y = parser.value_linear_units();
    #if HAS_PROBE_XY_OFFSET
      typedef SettingRef<ProbeOffsetY> ref_t;
      if (ref_t::in_range(y))
        offs.y = y;
      else {
        range_error('Y', ref_t::vmin(), ref_t::vmax());
        ok = false;
      }
    #else
      if (y) SERIAL_ECHOLNPGM(GCODE_ERR_MSG("Y must be 0 (NOZZLE_AS_PROBE).")); // ...but let 'ok' stay true
    #endif
  }

  if (parser.seenval('Z')) {
    typedef SettingRef<ProbeOffsetZ> ref_t;
    const float z = parser.value_linear_units();
    if (ref_t::in_range(z))
      offs.z = z;
    else {
      range_error('Z', ref_t::vmin(), ref_t::vmax());
      ok = false;
    }
  }

  // Save the new offsets
  if (ok) probe.offset = offs;
}

void GcodeSuite::M851_report(const bool forReplay/*=true*/) {
  TERN_(MARLIN_SMALL_BUILD, return);

  report_heading_etc(forReplay, F(STR_Z_PROBE_OFFSET));
  #if HAS_PROBE_XY_OFFSET
    SERIAL_ECHOPGM("  M851");
    SettingRef<ProbeOffsetX>(Probe::offset.x).report('X');
    SettingRef<ProbeOffsetY>(Probe::offset.y).report('Y');
  #else
    SERIAL_ECHOPGM("  M851 X0 Y0");
  #endif
  SettingRef<ProbeOffsetZ>(Probe::offset.z).report('Z');
  SERIAL_ECHOPGM(" ;");
  say_units();
}

#endif // HAS_BED_PROBE
