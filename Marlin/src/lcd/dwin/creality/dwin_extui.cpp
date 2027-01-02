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
 * lcd/dwin/creality/dwin_extui.cpp
 *
 * ExtUI event handlers for the stock Creality Ender-3 V2 display.
 * Any handler not defined here falls back to the weak default in ui_api.cpp.
 */

#include "../../../inc/MarlinConfigPre.h"

#if ENABLED(DWIN_CREALITY_LCD)

#include "dwin.h"
#include "../../extui/ui_api.h"
#include "../../marlinui.h"
#include "../../../module/printcounter.h"
#include "../../../sd/cardreader.h"

#if ENABLED(POWER_LOSS_RECOVERY)
  #include "../../../feature/powerloss.h"
#endif

namespace ExtUI {

  // MarlinUI::init_lcd only does the handshake
  void onReady() { dwinInitScreen(); }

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

    void onMediaPrintEnded(const bool completed) { hmiFlag.print_finish = completed; }

  #endif

  #if HAS_HOTEND || HAS_HEATED_BED
    void onHeatingError(const heater_id_t) { dwinPopupTemperature(0); }
    void onMinTempError(const heater_id_t) { dwinPopupTemperature(0); }
    void onMaxTempError(const heater_id_t) { dwinPopupTemperature(1); }
  #endif

  // Estimate the remaining time from the end of hotend heating
  void onHeatingDone(const heater_id_t heater_id) {
    if (heater_id < H_E0) return;
    hmiFlag.heat_flag = 0;
    dwin_heat_time = print_job_timer.duration();
  }

  // There's no prompt screen, so use the status line
  void onUserConfirmRequired(const char * const cstr) { ui.set_status(cstr); }

  #if ENABLED(ADVANCED_PAUSE_FEATURE)
    void onPauseMode(const PauseMessage message, const PauseMode mode/*=PAUSE_MODE_SAME*/, const uint8_t/*=motion.extruder*/) {
      if (mode != PAUSE_MODE_SAME) pause_mode = mode;
      // This UI has no "Purge More / Resume" choice, so only wait for one if the host can provide it
      #if !ALL(EMERGENCY_PARSER, HOST_PROMPT_SUPPORT)
        if (message == PAUSE_MESSAGE_OPTION) setPauseMenuResponse(PAUSE_RESPONSE_RESUME_PRINT);
      #else
        UNUSED(message);
      #endif
    }
  #endif

  void onStatusChanged(const char * const cstr) { dwinStatusChanged(cstr); }

  void onHomingStart() { dwinHomingStart(); }
  void onHomingDone() { dwinHomingDone(); }

  #if HAS_LEVELING
    void onLevelingDone() { dwinLevelingDone(); }
  #endif

  #if ENABLED(POWER_LOSS_RECOVERY)
    void onPowerLossResume() { recovery.ui_flag_resume = true; }
  #endif

  #if HAS_PID_HEATING
    void onPIDTuning(const pidresult_t rst) {
      if (rst == PID_TUNING_TIMEOUT) dwinPopupTemperature(0);
    }
  #endif

} // ExtUI

#endif // DWIN_CREALITY_LCD
