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
 * lcd/rts/lcd_rts_extui.cpp
 *
 * ExtUI event handlers for the Creality resistive touch screen.
 * Any handler not defined here falls back to the weak default in ui_api.cpp.
 */

#include "../../inc/MarlinConfigPre.h"

#if ENABLED(CREALITY_RTS)

#include "lcd_rts.h"
#include "../extui/ui_api.h"

namespace ExtUI {

  void onStartup() {
    LCD_SERIAL.begin(LCD_BAUDRATE);
    MTimeout24(1000).wait_until([]{ return LCD_SERIAL.connected(); });
  }

  void onReady() { rts.init(); }
  void onIdle() { RTS_Update(); }

  void onReportCapabilities() {
    // Creality New Cloud Print Information
    SERIAL_ECHOLNPGM("Cap:IS_PLR:", AS_DIGIT(g_cloudPLRStatusValue)); // Send status to continue print after power failure
    TERN_(HAS_MEDIA, SERIAL_ECHOLNPGM("Cap:WIFI:", AS_DIGIT(wifi_enable_flag)));
  }

  void onLanguageChanged() { rts.updateLanguageDisplay(); }

  // Plugging and unplugging the card while homing or leveling can affect the probe and report error 203
  bool deferSensorEvents() { return hmiFlag.home_flag || hmiFlag.G29_flag; }

  bool reportPausedForUser() { return change_page_indx == 7; }

  // Show an error instead of stopping the machine
  bool onInactivityTimeout() { RTS_StepperTimeout(); return true; }

  #if HAS_MEDIA
    void onMediaFileSelected() { RTS_OpenFileCloud(); }
    void onMediaPrintStarted() { RTS_PrintStartedSD(); }
    void onMediaPrintEnded(const bool completed) { if (completed) RTS_SDFileCompleted(); }
    void onMediaPrintAborted() { RTS_UpdatePosition(); }
    void onPrintDone() { RTS_FileHasFinished(); }
  #endif

  void onHeatingError(const heater_id_t heater_id) { RTS_Error(heater_id == H_BED ? Error_10 : Error_07); }
  void onThermalRunaway(const heater_id_t heater_id) { RTS_Error(heater_id == H_BED ? Error_09 : Error_06); }
  void onMinTempError(const heater_id_t heater_id) { RTS_Error(heater_id == H_BED ? Error_11 : Error_08); }
  void onMaxTempError(const heater_id_t heater_id) { RTS_Error(heater_id == H_BED ? Error_11 : Error_08); }
  void onHomingFailed() { RTS_Error(Error_202); }
  void onProbingFailed() { RTS_ProbingFailed(); }

  #if HAS_PID_HEATING
    void onPIDTuning(const pidresult_t rst) {
      static bool tuning_bed; // = false
      switch (rst) {
        case PID_STARTED:        tuning_bed = false; break;
        case PID_BED_STARTED:    tuning_bed = true;  break;
        case PID_TUNING_TIMEOUT: onHeatingError(tuning_bed ? H_BED : H_E0); break;
        default: break;
      }
    }
  #endif

  void onHeatingDone(const heater_id_t heater_id) {
    if (heater_id >= H_E0) update_time_value = RTS_UPDATE_VALUE;
  }
  void onSetHotendTarget(const celsius_t temp, const extruder_t) { temphot = temp; }
  void onSetFeedratePercent(const int16_t percent) { RTS_UpdateFeedrate(percent); }

  void onFilamentRunout(const extruder_t) { RTS_FilamentRanOut(); }

  // Show the Paused page for M0 / M1 and other prompts while printing
  void onUserConfirmRequired(const char * const) { RTS_CommandPause(); }

  #if ENABLED(ADVANCED_PAUSE_FEATURE)
    void onPauseStart() { RTS_PausedPrint(); }
    void onPauseParked() { RTS_ReheatHotend(170); }
  #endif

  void onHomingStart() { hmiFlag.home_flag = true; }
  void onHomingDone() {
    hmiFlag.home_flag = false;
    RTS_MoveAxisHoming();
  }
  void onLinearMove() { RTS_PauseMoveAxisPage(); }

  #if HAS_LEVELING
    static uint8_t leveling_count; // = 0

    void onLevelingStart() {
      hmiFlag.G29_flag = true;
      leveling_count = 0;
      RTS_ProbingPauseHotend();
      RTS_ProbingPauseFans();
    }
    void onLevelingPoint(const int16_t, const int16_t total, const float) {
      RTS_LevelingUpdate(leveling_count, total);
    }
    void onLevelingDone() {
      const bool was_probing = hmiFlag.G29_flag;
      RTS_LevelingDone();
      if (was_probing) {
        RTS_ProbingResumeFans();
        RTS_ProbingResumeHotend();
      }
    }
  #endif

} // ExtUI

#endif // CREALITY_RTS
