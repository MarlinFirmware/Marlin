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

//
// Tool Change menu for MANUAL_SWITCHING_TOOLHEAD
//

#include "../../inc/MarlinConfigPre.h"

#if ALL(HAS_MARLINUI_MENU, MANUAL_SWITCHING_TOOLHEAD)

#include "menu_item.h"
#include "../../module/motion.h"
#include "../../module/tool_change.h"
#include "../../gcode/queue.h"

static uint8_t menu_new_tool;

static void menu_confirm_tool_change() {
  MenuItem_confirm::select_screen(
    GET_TEXT_F(MSG_YES), GET_TEXT_F(MSG_NO),
    []{
      queue.inject(TS('T', menu_new_tool));
      ui.return_to_status();
    },
    ui.goto_previous_screen,
    FPSTR(tool_name(menu_new_tool)), (const char *)nullptr, F("?")
  );
}

void menu_tool_change() {
  START_MENU();
  BACK_ITEM(MSG_MAIN_MENU);
  for (uint8_t t = 0; t < NUM_TOOLS; ++t) {
    if (t == motion.active_tool())
      STATIC_ITEM_F(FPSTR(tool_name(t)), SS_DEFAULT|SS_INVERT);
    else
      ACTION_ITEM_N_F(t, FPSTR(tool_name(t)), []{
        menu_new_tool = MenuItemBase::itemIndex;
        ui.goto_screen(menu_confirm_tool_change);
      });
  }
  END_MENU();
}

#endif // HAS_MARLINUI_MENU && MANUAL_SWITCHING_TOOLHEAD
