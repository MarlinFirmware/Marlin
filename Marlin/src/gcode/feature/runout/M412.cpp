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

#include "../../../inc/MarlinConfig.h"

#if HAS_FILAMENT_SENSOR

#include "../../gcode.h"
#include "../../../feature/runout.h"
#include "../../../module/settings/setting_gcode.h"

/**
 * M412: Enable / Disable filament runout detection
 *
 * Parameters
 *  R         : Reset the runout sensor
 *  S<bool>   : Reset and enable/disable the runout sensor
 *  H<bool>   : Enable/disable host handling of filament runout
 *  D<linear> : Extra distance to continue after runout is triggered
 *
 * With FILAMENT_SWITCH_AND_MOTION:
 *  L<linear> : Missing motion length to consider a jam. L0 disables jam detection.
 */
void GcodeSuite::M412() {
  if (parser.seen("RS"
    TERN_(HAS_FILAMENT_RUNOUT_DISTANCE, "D")
    TERN_(HOST_ACTION_COMMANDS, "H")
    TERN_(FILAMENT_SWITCH_AND_MOTION, "L")
  )) {
    #if ENABLED(HOST_ACTION_COMMANDS)
      if (parser.seen('H')) runout.host_handling = parser.value_bool();
    #endif
    const bool seenR = parser.seen_test('R'), seenS = runout.settings.enabled.parse('S');
    #if HAS_FILAMENT_RUNOUT_DISTANCE
      runout.settings.runout_distance.parse('D');
    #endif
    #if ENABLED(FILAMENT_SWITCH_AND_MOTION)
      const bool seenL = runout.settings.motion_distance.parse('L');
    #else
      constexpr bool seenL = false;
    #endif
    // Reset after the new distances are set, so the countdowns start from them
    if (seenR || seenS || seenL) runout.reset();
  }
  else {
    SERIAL_ECHO_START();
    SERIAL_ECHOPGM("Filament runout ", ON_OFF(runout.settings.enabled));
    #if HAS_FILAMENT_RUNOUT_DISTANCE
      SERIAL_ECHOPGM(" ; Distance ", runout.settings.runout_distance.value, "mm");
    #endif
    #if ENABLED(FILAMENT_SWITCH_AND_MOTION)
      SERIAL_ECHOPGM(" ; Motion distance ", runout.settings.motion_distance.value, "mm");
    #endif
    #if ENABLED(HOST_ACTION_COMMANDS)
      SERIAL_ECHOPGM(" ; Host handling ", ON_OFF(runout.host_handling));
    #endif
    SERIAL_EOL();
  }
}

void GcodeSuite::M412_report(const bool forReplay/*=true*/) {
  TERN_(MARLIN_SMALL_BUILD, return);

  report_heading_etc(forReplay, F(STR_FILAMENT_RUNOUT_SENSOR));
  const runout_settings_t &rs = runout.settings;
  SERIAL_ECHOPGM("  M412");
  rs.enabled.report('S');
  #if HAS_FILAMENT_RUNOUT_DISTANCE
    rs.runout_distance.report('D');
  #endif
  #if ENABLED(FILAMENT_SWITCH_AND_MOTION)
    rs.motion_distance.report('L');
  #endif
  SERIAL_ECHOLNPGM(" ; Sensor ", ON_OFF(rs.enabled));
}

#endif // HAS_FILAMENT_SENSOR
