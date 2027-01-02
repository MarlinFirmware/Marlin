/**
 * Marlin 3D Printer Firmware
 * Copyright (c) 2027 MarlinFirmware [https://github.com/MarlinFirmware/Marlin]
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
 * lcd/extui/mks_ui/mks_ui_extui.cpp
 *
 * ExtUI event handlers for MKS UI (TFT_LVGL_UI).
 * Any handler not defined here falls back to the weak default in ui_api.cpp.
 */

#include "../../../inc/MarlinConfigPre.h"

#if HAS_TFT_LVGL_UI

#include "../ui_api.h"
#include "tft_lvgl_configuration.h"
#include "draw_ui.h"
#include "draw_error_message.h"
#include "draw_touch_calibration.h"
#include "printer_operation.h"
#include "../../../sd/cardreader.h"

namespace ExtUI {

  void onReady() {
    #if HAS_MEDIA
      if (!card.isMounted()) card.mount(); // Mount SD to load graphics and fonts
    #endif
    tft_lvgl_init();
  }

  void onIdle() { LV_TASK_HANDLER(); }

  void onLoop() { printer_state_polling(); }

  void onPrinterKilled(FSTR_P const error, FSTR_P const) { lv_draw_error_message(error); }

  #if ENABLED(TOUCH_SCREEN_CALIBRATION)
    void onTouchCalibration() {
      clear_cur_ui();
      lv_draw_touch_calibration_screen();
    }
  #endif

  #if ENABLED(ADVANCED_PAUSE_FEATURE)
    // TODO: Use lv_draw_pause_message, which has dialogs for these messages
    void onPauseMode(const PauseMessage message, const PauseMode mode/*=PAUSE_MODE_SAME*/, const uint8_t/*=motion.extruder*/) {
      if (mode != PAUSE_MODE_SAME) pause_mode = mode;
      // No "Purge More / Resume" choice for now, so only wait for one if the host can provide it
      #if !ALL(EMERGENCY_PARSER, HOST_PROMPT_SUPPORT)
        if (message == PAUSE_MESSAGE_OPTION) setPauseMenuResponse(PAUSE_RESPONSE_RESUME_PRINT);
      #else
        UNUSED(message);
      #endif
    }
  #endif

} // ExtUI

#endif // HAS_TFT_LVGL_UI
