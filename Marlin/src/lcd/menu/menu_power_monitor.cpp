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

//
// Power Monitor Menu
//

#include "../../inc/MarlinConfigPre.h"

#if HAS_MARLINUI_MENU && HAS_POWER_MONITOR

#include "menu_item.h"
#include "../../feature/power_monitor.h"

void menu_power_monitor() {
  START_MENU();
  BACK_ITEM(MSG_MAIN_MENU);

  #if ENABLED(POWER_MONITOR_CURRENT)
  EDIT_SETTING(MSG_CURRENT, power_monitor.settings.current);
  #endif

  #if ENABLED(POWER_MONITOR_VOLTAGE)
  EDIT_SETTING(MSG_VOLTAGE, power_monitor.settings.voltage);
  #endif

  #if HAS_POWER_MONITOR_WATTS
  EDIT_SETTING(MSG_POWER, power_monitor.settings.power);
  #endif

  END_MENU();
}

#endif // HAS_MARLINUI_MENU && HAS_POWER_MONITOR
