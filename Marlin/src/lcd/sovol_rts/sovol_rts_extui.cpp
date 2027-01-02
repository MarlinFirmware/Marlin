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
 * lcd/sovol_rts/sovol_rts_extui.cpp
 *
 * ExtUI event handlers for the Sovol SV06 Plus touch screen.
 * Any handler not defined here falls back to the weak default in ui_api.cpp.
 */

#include "../../inc/MarlinConfigPre.h"

#if ENABLED(SOVOL_SV06_RTS)

#include "../extui/ui_api.h"
#include "sovol_rts.h"
#include "../marlinui.h"
#include "../../module/temperature.h"
#include "../../sd/cardreader.h"

// The screen has no brightness control
void MarlinUI::_set_brightness() {}

namespace ExtUI {

  void onStartup() {
    LCD_SERIAL.begin(BAUDRATE);
    MTimeout24(1000).wait_until([]{ return LCD_SERIAL.connected(); });
    RTS_Update();
  }

  void onReady() { rts.init(); }
  void onIdle() { RTS_Update(); }

  void onHeatingError(const heater_id_t) { rts.gotoPageBeep(ID_KillHeat_L, ID_KillHeat_D); }
  void onThermalRunaway(const heater_id_t) { rts.gotoPageBeep(ID_KillRunaway_L, ID_KillRunaway_D); }
  void onMinTempError(const heater_id_t) { rts.gotoPageBeep(ID_KillBadTemp_L, ID_KillBadTemp_D); }
  void onMaxTempError(const heater_id_t) { rts.gotoPageBeep(ID_KillBadTemp_L, ID_KillBadTemp_D); }
  void onHomingFailed() { rts.gotoPageBeep(ID_KillHome_L, ID_KillHome_D); }
  void onDriverError() { rts.gotoPage(ID_DriverError_L, ID_DriverError_D); }

  #if HAS_PID_HEATING
    void onPIDTuning(const pidresult_t rst) {
      if (rst == PID_TUNING_TIMEOUT) rts.gotoPageBeep(ID_KillHeat_L, ID_KillHeat_D);
    }
  #endif

  void onHeatingDone(const heater_id_t heater_id) {
    if (heater_id < H_E0) return;
    update_time_value = RTS_UPDATE_VALUE;
    if (card.isStillPrinting()) rts.refreshTime();
    rts.start_print_flag = false;
  }

  void onPrintDone() {
    rts.sendData(100, PRINT_PROCESS_VP); delay(1);
    rts.sendData(100, PRINT_PROCESS_ICON_VP); delay(1);
    rts.sendData(0, PRINT_SURPLUS_TIME_HOUR_VP); delay(1);
    rts.sendData(0, PRINT_SURPLUS_TIME_MIN_VP); delay(1);
    rts.gotoPage(ID_Finish_L, ID_Finish_D);
  }

  void onHomingDone() { RTS_MoveAxisHoming(); }
  void onNozzleParked() { RTS_MoveAxisHoming(); }
  void onLinearMove() { RTS_PauseMoveAxisPage(); }

  #if HAS_LEVELING
    #if ENABLED(PREHEAT_BEFORE_LEVELING)
      void onLevelingStart() {
        rts.updateTempE0();
        rts.updateTempBed();
        rts.sendData(1, Wait_VP);
        rts.gotoPage(ID_ABL_HeatWait_L, ID_ABL_HeatWait_D);
      }
    #endif
    void onLevelingPoint(const int16_t index, const int16_t, const float zval) {
      rts.sendData(index, AUTO_BED_LEVEL_ICON_VP);
      rts.sendData(zval * 100.0f, AUTO_BED_LEVEL_1POINT_VP + (index - 1) * 2);
      rts.gotoPage(ID_ABL_Wait_L, ID_ABL_Wait_D);
    }
    void onLevelingDone() { RTS_AutoBedLevelPage(); }
  #endif

  #if ENABLED(POWER_LOSS_RECOVERY)
    void onPowerLossResumed() {
      if (rts.print_state) rts.refreshTime();
      rts.start_print_flag = false;
    }
    void onPowerLossCleared() { poweroff_continue = false; }
  #endif

  #if ENABLED(ADVANCED_PAUSE_FEATURE)
    void onPauseMode(const PauseMessage message, const PauseMode mode/*=PAUSE_MODE_SAME*/, const uint8_t/*=motion.extruder*/) {
      if (mode != PAUSE_MODE_SAME) pause_mode = mode;

      SovolPage light, dark;
      switch (message) {
        case PAUSE_MESSAGE_CHANGING: light = ID_ChangeWait_L; dark = ID_ChangeWait_D; break; // given the context it seems this likely should have been pages 6 & 61
        case PAUSE_MESSAGE_HEATING:  light = ID_Cold_L;       dark = ID_Cold_D;       break;
        case PAUSE_MESSAGE_UNLOAD:   light = ID_Unload_L;     dark = ID_Unload_D;     break;
        case PAUSE_MESSAGE_INSERT:
        case PAUSE_MESSAGE_WAITING:  light = ID_Insert_L;     dark = ID_Insert_D;     break;
        case PAUSE_MESSAGE_HEAT:     light = ID_HeatNozzle_L; dark = ID_HeatNozzle_D; break;
        case PAUSE_MESSAGE_PURGE:    light = ID_Purge_L;      dark = ID_Purge_D;      break;
        case PAUSE_MESSAGE_OPTION:   light = ID_PurgeMore_L;  dark = ID_PurgeMore_D;  break;
        case PAUSE_MESSAGE_STATUS:
          if (!paused_for_filament_change) return;  // Not for a plain load or unload
          if (pause_flag)
            rts.gotoPage(ID_PrintResume_L, ID_PrintResume_D);
          else
            rts.refreshTime();
          return;
        default: return;
      }
      rts.updateTempE0();
      rts.gotoPage(light, dark);
      if (message == PAUSE_MESSAGE_INSERT || message == PAUSE_MESSAGE_WAITING)
        rts.sendData(Beep, SoundAddr);
    }
  #endif

} // ExtUI

#endif // SOVOL_SV06_RTS
