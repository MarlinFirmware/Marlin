/**
 * Marlin 3D Printer Firmware
 * Copyright (c) 2022 MarlinFirmware [https://github.com/MarlinFirmware/Marlin]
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

#if ENABLED(EDITABLE_DISPLAY_TIMEOUT)

#include "../gcode.h"
#include "../../lcd/marlinui.h"
#include "../../module/settings/setting_gcode.h"

/**
 * M255: Set the LCD sleep timeout (in minutes)
 *  S<minutes> - Period of inactivity required for display / backlight sleep
 */
void GcodeSuite::M255() {
  if (!TERN(HAS_DISPLAY_SLEEP, ui.display.sleep_timeout_minutes, ui.display.backlight_timeout_minutes).parse('S'))
    M255_report();
}

void GcodeSuite::M255_report(const bool forReplay/*=true*/) {
  TERN_(MARLIN_SMALL_BUILD, return);
  report_heading_etc(forReplay, F(STR_DISPLAY_SLEEP));
  SERIAL_ECHOPGM("  M255");
  TERN(HAS_DISPLAY_SLEEP, ui.display.sleep_timeout_minutes, ui.display.backlight_timeout_minutes).report('S');
  SERIAL_ECHOLNPGM(" ; (minutes)");
}

#endif // EDITABLE_DISPLAY_TIMEOUT
