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
 * lcd/extui/sermoon_v1/sermoon_v1_extui.cpp
 *
 * ExtUI callbacks for the Creality Sermoon V1 / V1 Pro stock touchscreen
 */

#include "../../../inc/MarlinConfigPre.h"

#if DGUS_LCD_UI_SERMOON_V1

#include "sermoon_v1_rts.h"

#if ENABLED(CASE_LIGHT_ENABLE)
  #include "../../../feature/caselight.h"
#endif

namespace ExtUI {

  static constexpr uint8_t settings_version = 1;

  void onStartup() { rts.onStartup(); }

  void onIdle() { rts.onIdle(); }

  // Creality Cloud WiFi board: Switched on the screen, power-loss popup shown, enclosure LED
  void onReportCapabilities() {
    SERIAL_ECHOLNPGM("Cap:WIFI:", AS_DIGIT(RTS::settings.wifi_led));
    SERIAL_ECHOLNPGM("Cap:IS_PLR:", AS_DIGIT(RTS::recoveryPrompt()));
    SERIAL_ECHOLNPGM("Cap:LED_STAT:", AS_DIGIT(TERN0(CASE_LIGHT_ENABLE, caselight.on)));
  }

  // The screen's error popup shows the message
  void onPrinterKilled(FSTR_P const error, FSTR_P const) { rts.showError(error); }

  void onMediaMounted() { rts.mediaInserted(); }
  void onMediaError() { rts.mediaRemoved(); }
  void onMediaRemoved() { rts.mediaRemoved(); }

  void onPrintTimerStarted() { rts.printStarted(); }
  void onPrintTimerPaused() { rts.printPaused(); }
  void onPrintTimerStopped() { rts.printStopped(); }
  void onPrintDone() { rts.printFinished(); }

  void onFilamentRunout(const extruder_t) { rts.filamentRunout(); }

  void onUserConfirmRequired(const char * const msg) {
    if (msg && strcmp_P(msg, GET_TEXT(MSG_NOZZLE_PARKED)) == 0)
      rts.gotoPage(RTS::PAGE_PAUSED);
  }
  void onUserConfirmRequired(const int, const char * const cstr, FSTR_P const) { onUserConfirmRequired(cstr); }
  void onUserConfirmRequired(const int, FSTR_P const fstr, FSTR_P const) { onUserConfirmRequired(fstr); }

  #if ENABLED(ADVANCED_PAUSE_FEATURE)
    void onPauseMode(const PauseMessage message, const PauseMode, const uint8_t) { rts.pauseMessage(message); }
  #endif

  void onHomingDone() { rts.homingFinished(); }

  void onFactoryReset() {
    RTS::settings.version  = settings_version;
    RTS::settings.language = 1;   // English
    RTS::settings.wifi_led = true;
  }

  static_assert(sizeof(RTS::settings_t) <= eeprom_data_size, "Insufficient space in EEPROM for UI parameters");

  void onStoreSettings(char *buff) {
    memcpy(buff, &RTS::settings, sizeof(RTS::settings_t));
  }

  void onLoadSettings(const char *buff) {
    RTS::settings_t loaded;
    memcpy(&loaded, buff, sizeof(RTS::settings_t));
    if (loaded.version == settings_version)
      RTS::settings = loaded;
    else
      onFactoryReset();
  }

  void onSettingsLoaded(const bool) { rts.sendLanguage(); }

  #if HAS_LEVELING
    #if ENABLED(PREHEAT_BEFORE_LEVELING)
      celsius_t getLevelingBedTemp() { return LEVELING_BED_TEMP; }
    #endif
  #endif

  #if ENABLED(POWER_LOSS_RECOVERY)
    void onPowerLossResume() { rts.powerLossDetected(); }
  #endif

} // ExtUI

#endif // DGUS_LCD_UI_SERMOON_V1
