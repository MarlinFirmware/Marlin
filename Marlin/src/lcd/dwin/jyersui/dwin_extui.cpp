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
 * lcd/dwin/jyersui/dwin_extui.cpp
 *
 * ExtUI event handlers for JyersUI on the Ender-3 V2 display.
 * Any handler not defined here falls back to the weak default in ui_api.cpp.
 */

#include "../../../inc/MarlinConfigPre.h"

#if ENABLED(DWIN_CREALITY_LCD_JYERSUI)

#include "dwin.h"
#include "../../extui/ui_api.h"
#include "../../marlinui.h"
#include "../../../sd/cardreader.h"

namespace ExtUI {

  // MarlinUI::init_lcd does all the setup

  #if HAS_MEDIA

    void onMediaMounted() {
      if (card.isSDCardSelected())
        LCD_MESSAGE(MSG_MEDIA_INSERTED_SD);
      else if (card.isFlashDriveSelected())
        LCD_MESSAGE(MSG_MEDIA_INSERTED_USB);
      else
        LCD_MESSAGE(MSG_MEDIA_INSERTED);
    }

    void onMediaRemoved() {
      #if HAS_USB_FLASH_DRIVE
        LCD_MESSAGE(MSG_MEDIA_REMOVED);
      #elif HAS_SD_DETECT
        LCD_MESSAGE(MSG_MEDIA_REMOVED_SD);
      #endif
    }

  #endif

  void onStatusChanged(const char * const cstr) { jyersDWIN.updateStatus(cstr); }

  // JyersUI shows a Continue button for any wait. Put the message on the status line.
  void onUserConfirmRequired(const char * const cstr) { ui.set_status(cstr); }

  void onFactoryReset() { jyersDWIN.resetSettings(); }

  static_assert(JyersDWIN::eeprom_data_size <= eeprom_data_size, "Insufficient space in EEPROM for UI parameters");
  void onStoreSettings(char *buff) { jyersDWIN.saveSettings(buff); }
  void onLoadSettings(const char *buff) { jyersDWIN.loadSettings(buff); }

  #if ENABLED(POWER_LOSS_RECOVERY)
    void onPowerLossResume() { jyersDWIN.popupHandler(Popup_Resume); }
  #endif

  #if ENABLED(ADVANCED_PAUSE_FEATURE)
    void onPauseMode(const PauseMessage message, const PauseMode mode/*=PAUSE_MODE_SAME*/, const uint8_t/*=motion.extruder*/) {
      if (mode != PAUSE_MODE_SAME) pause_mode = mode;
      switch (message) {
        case PAUSE_MESSAGE_INSERT:  jyersDWIN.confirmHandler(Popup_FilInsert);  break;
        case PAUSE_MESSAGE_PURGE:
        case PAUSE_MESSAGE_OPTION:  jyersDWIN.popupHandler(Popup_PurgeMore);    break;
        case PAUSE_MESSAGE_HEAT:    jyersDWIN.confirmHandler(Popup_HeaterTime); break;
        case PAUSE_MESSAGE_WAITING: jyersDWIN.drawPrintScreen();                break;
        default: break;
      }
    }
  #endif

} // ExtUI

#endif // DWIN_CREALITY_LCD_JYERSUI
