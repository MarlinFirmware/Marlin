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

/*************************************
 * ui_api.cpp - Shared ExtUI methods *
 *************************************/

/****************************************************************************
 *   Written By Marcio Teixeira 2018 - Aleph Objects, Inc.                  *
 *                                                                          *
 *   This program is free software: you can redistribute it and/or modify   *
 *   it under the terms of the GNU General Public License as published by   *
 *   the Free Software Foundation, either version 3 of the License, or      *
 *   (at your option) any later version.                                    *
 *                                                                          *
 *   This program is distributed in the hope that it will be useful,        *
 *   but WITHOUT ANY WARRANTY; without even the implied warranty of         *
 *   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the          *
 *   GNU General Public License for more details.                           *
 *                                                                          *
 *   To view a copy of the GNU General Public License, go to the following  *
 *   location: <https://www.gnu.org/licenses/>.                             *
 ****************************************************************************/

#include "../../inc/MarlinConfigPre.h"

#if ENABLED(EXTENSIBLE_UI)

#include "../marlinui.h"
#include "../../gcode/queue.h"
#include "../../gcode/gcode.h"
#include "../../module/motion.h"
#include "../../module/planner.h"
#include "../../module/temperature.h"
#include "../../module/printcounter.h"
#include "../../libs/duration_t.h"
#include "../../HAL/shared/Delay.h"
#include "../../MarlinCore.h"
#include "../../sd/cardreader.h"

#if ENABLED(PRINTCOUNTER)
  #include "../../core/utility.h"
  #include "../../libs/numtostr.h"
#endif

#if HAS_MULTI_EXTRUDER
  #include "../../module/tool_change.h"
#endif

#if ENABLED(EMERGENCY_PARSER)
  #include "../../feature/e_parser.h"
#endif

#if HAS_TRINAMIC_CONFIG
  #include "../../feature/tmc_util.h"
  #include "../../module/stepper/indirection.h"
#endif

#include "ui_api.h"

#if ENABLED(BACKLASH_GCODE)
  #include "../../feature/backlash.h"
#endif

#if ANY(HAS_BED_PROBE, MESH_BED_LEVELING, AUTO_BED_LEVELING_UBL)
  #include "../../module/probe.h"
#endif

#if HAS_LEVELING
  #include "../../feature/bedlevel/bedlevel.h"
#endif

#if HAS_FILAMENT_SENSOR
  #include "../../feature/runout.h"
#endif

#if ENABLED(CASE_LIGHT_ENABLE)
  #include "../../feature/caselight.h"
#endif

#if ENABLED(POWER_LOSS_RECOVERY)
  #include "../../feature/powerloss.h"
#endif

#if ENABLED(BABYSTEPPING)
  #include "../../feature/babystep.h"
#endif

#if ENABLED(HOST_PROMPT_SUPPORT)
  #include "../../feature/host_actions.h"
#endif

#if ENABLED(ADVANCED_PAUSE_FEATURE)
  #include "../../feature/pause.h" // for types
#endif

namespace ExtUI {

  /**
   * Default no-op event handlers. These are weak symbols, so a display
   * only needs to define the handlers it actually uses.
   */
  #define WEAK_EXTUI __attribute__((weak))

  WEAK_EXTUI void onStartup() {}
  WEAK_EXTUI void onReady() {}
  WEAK_EXTUI void onIdle() {}
  WEAK_EXTUI void onLoop() {}
  WEAK_EXTUI void onReportCapabilities() {}
  WEAK_EXTUI void onLanguageChanged() {}
  #if ENABLED(TOUCH_SCREEN_CALIBRATION)
    WEAK_EXTUI void onTouchCalibration() {}
  #endif
  WEAK_EXTUI bool deferSensorEvents() { return false; }
  WEAK_EXTUI bool reportPausedForUser() { return true; }
  WEAK_EXTUI bool onInactivityTimeout() { return false; }
  WEAK_EXTUI void onMediaMounted() {}
  WEAK_EXTUI void onMediaError() {}
  WEAK_EXTUI void onMediaRemoved() {}
  WEAK_EXTUI void onMediaFileSelected() {}
  WEAK_EXTUI void onMediaPrintStarted() {}
  WEAK_EXTUI void onMediaPrintResuming() {}
  WEAK_EXTUI void onMediaPrintPaused() {}
  WEAK_EXTUI void onMediaPrintEnded(const bool) {}
  WEAK_EXTUI void onMediaPrintAborted() {}
  WEAK_EXTUI void onHeatingError(const heater_id_t) {}
  WEAK_EXTUI void onThermalRunaway(const heater_id_t heater_id) { onHeatingError(heater_id); }
  WEAK_EXTUI void onMinTempError(const heater_id_t) {}
  WEAK_EXTUI void onMaxTempError(const heater_id_t) {}
  WEAK_EXTUI void onHeatingDone(const heater_id_t) {}
  WEAK_EXTUI void onSetHotendTarget(const celsius_t, const extruder_t) {}
  WEAK_EXTUI void onSetFeedratePercent(const int16_t) {}
  WEAK_EXTUI void onHomingFailed() {}
  WEAK_EXTUI void onProbingFailed() {}
  WEAK_EXTUI void onDriverError() {}
  WEAK_EXTUI void onPlayTone(const uint16_t, const uint16_t) {}
  WEAK_EXTUI void onPrinterKilled(FSTR_P const, FSTR_P const) {}
  WEAK_EXTUI void onPrintTimerStarted() {}
  WEAK_EXTUI void onPrintTimerPaused() {}
  WEAK_EXTUI bool onResumeRequest() { return false; }
  WEAK_EXTUI void onPrintTimerStopped() {}
  WEAK_EXTUI void onPrintDone() {}
  WEAK_EXTUI void onPrintAborted() {}
  WEAK_EXTUI void onPrintTitle(const char * const) {}
  WEAK_EXTUI void onFilamentRunout(const extruder_t) {}
  WEAK_EXTUI void onUserConfirmRequired(const char * const) {}
  WEAK_EXTUI void onUserConfirmRequired(const int, const char * const, FSTR_P const) {}
  WEAK_EXTUI void onUserConfirmRequired(const int, FSTR_P const, FSTR_P const) {}
  #if ENABLED(ADVANCED_PAUSE_FEATURE)
    WEAK_EXTUI void onPauseMode(const PauseMessage, const PauseMode, const uint8_t) {}
    WEAK_EXTUI void onPauseStart() {}
    WEAK_EXTUI void onPauseParked() {}
  #endif
  WEAK_EXTUI void onStatusChanged(const char * const) {}
  WEAK_EXTUI void onHomingStart() {}
  WEAK_EXTUI void onHomingDone() {}
  WEAK_EXTUI void onNozzleParked() {}
  WEAK_EXTUI void onLinearMove() {}
  WEAK_EXTUI void onSteppersDisabled() {}
  WEAK_EXTUI void onSteppersEnabled() {}
  WEAK_EXTUI void onAxisDisabled(const axis_t) {}
  WEAK_EXTUI void onAxisEnabled(const axis_t) {}
  WEAK_EXTUI void onFactoryReset() {}
  WEAK_EXTUI void onStoreSettings(char *) {}
  WEAK_EXTUI void onLoadSettings(const char *) {}
  WEAK_EXTUI void onPostprocessSettings() {}
  WEAK_EXTUI void onSettingsStored(const bool) {}
  WEAK_EXTUI void onSettingsLoaded(const bool) {}
  #if HAS_LEVELING
    WEAK_EXTUI void onLevelingStart() {}
    WEAK_EXTUI void onLevelingDone() {}
    WEAK_EXTUI void onLevelingPoint(const int16_t, const int16_t, const float) {}
    WEAK_EXTUI bool levelingCanceled() { return false; }
    WEAK_EXTUI void onShowMesh() {}
    #if HAS_MESH
      WEAK_EXTUI void onMeshUpdate(const int8_t, const int8_t, const float) {}
      WEAK_EXTUI void onMeshUpdate(const int8_t, const int8_t, const probe_state_t) {}
    #endif
  #endif
  #if ENABLED(PREVENT_COLD_EXTRUSION)
    WEAK_EXTUI void onSetMinExtrusionTemp(const celsius_t) {}
  #endif
  #if ENABLED(POWER_LOSS_RECOVERY)
    WEAK_EXTUI void onSetPowerLoss(const bool) {}
    WEAK_EXTUI void onPowerLoss() {}
    WEAK_EXTUI void onPowerLossResume() {}
    WEAK_EXTUI void onPowerLossResumed() {}
    WEAK_EXTUI void onPowerLossCleared() {}
  #endif
  #if HAS_PID_HEATING
    WEAK_EXTUI void onPIDTuning(const pidresult_t) {}
    WEAK_EXTUI void onStartM303(const int, const heater_id_t, const celsius_t) {}
  #endif
  #if ENABLED(MPC_AUTOTUNE)
    WEAK_EXTUI void onMPCTuning(const mpcresult_t) {}
  #endif
  #if ENABLED(PLATFORM_M997_SUPPORT)
    WEAK_EXTUI void onFirmwareFlash() {}
  #endif

  #undef WEAK_EXTUI

  static struct {
    bool printer_killed : 1;
    #if ENABLED(JOYSTICK)
      bool jogging : 1;
    #endif
  } flags;

  #ifdef __SAM3X8E__
    /**
     * Implement a special millis() to allow time measurement
     * within an ISR (such as when the printer is killed).
     *
     * To keep proper time, must be called at least every 1s.
     */
    uint32_t safe_millis() {
      // Not killed? Just call millis()
      if (!flags.printer_killed) return millis();

      static uint32_t currTimeHI = 0; /* Current time */

      // Machine was killed, reinit SysTick so we are able to compute time without ISRs
      if (currTimeHI == 0) {
        // Get the last time the Arduino time computed (from CMSIS) and convert it to SysTick
        currTimeHI = uint32_t((GetTickCount() * uint64_t(F_CPU / 8000)) >> 24);

        // Reinit the SysTick timer to maximize its period
        SysTick->LOAD  = SysTick_LOAD_RELOAD_Msk;                    // get the full range for the systick timer
        SysTick->VAL   = 0;                                          // Load the SysTick Counter Value
        SysTick->CTRL  = // MCLK/8 as source
                         // No interrupts
                         SysTick_CTRL_ENABLE_Msk;                    // Enable SysTick Timer
     }

      // Check if there was a timer overflow from the last read
      if (SysTick->CTRL & SysTick_CTRL_COUNTFLAG_Msk) {
        // There was. This means (SysTick_LOAD_RELOAD_Msk * 1000 * 8)/F_CPU ms has elapsed
        currTimeHI++;
      }

      // Calculate current time in milliseconds
      uint32_t currTimeLO = SysTick_LOAD_RELOAD_Msk - SysTick->VAL; // (in MCLK/8)
      uint64_t currTime = ((uint64_t)currTimeLO) | (((uint64_t)currTimeHI) << 24);

      // The ms count is
      return (uint32_t)(currTime / (F_CPU / 8000));
    }
  #endif // __SAM3X8E__

  void delay_us(uint32_t us) { DELAY_US(us); }

  void delay_ms(uint32_t ms) {
    if (flags.printer_killed)
      DELAY_US(ms * 1000);
    else
      safe_delay(ms);
  }

  void yield() {
    if (!flags.printer_killed) thermalManager.task();
  }

  #if ENABLED(JOYSTICK)
    /**
     * Jogs in the direction given by the vector (dx, dy, dz).
     * The values range from -1 to 1 mapping to the maximum
     * feedrate for an axis.
     *
     * The axis will continue to jog until this function is
     * called with all zeros.
     */
    void jog(const xyz_float_t &dir) {
      // The "destination" variable is used as a scratchpad in
      // Marlin by GCODE routines, but should remain untouched
      // during manual jogging, allowing us to reuse the space
      // for our direction vector.
      motion.destination = dir;
      flags.jogging = !NEAR_ZERO(dir.x) || !NEAR_ZERO(dir.y) || !NEAR_ZERO(dir.z);
    }

    // Called by the polling routine in "joystick.cpp"
    void _joystick_update(xyz_float_t &norm_jog) {
      if (flags.jogging) {
        #define OUT_OF_RANGE(VALUE) (VALUE < -1.0f || VALUE > 1.0f)

        if (OUT_OF_RANGE(motion.destination.x) || OUT_OF_RANGE(motion.destination.y) || OUT_OF_RANGE(motion.destination.z)) {
          // If destination on any axis is out of range, it
          // probably means the UI forgot to stop jogging and
          // ran GCODE that wrote a position to destination.
          // To prevent a disaster, stop jogging.
          flags.jogging = false;
          return;
        }
        norm_jog = motion.destination;
      }
    }
  #endif

  //
  // Heaters locked / idle
  //

  void enableHeater(const extruder_t extruder) {
    #if HAS_HOTEND && HEATER_IDLE_HANDLER
      thermalManager.reset_hotend_idle_timer(extruder - E0);
    #else
      UNUSED(extruder);
    #endif
  }

  void enableHeater(const heater_t heater) {
    #if HEATER_IDLE_HANDLER
      switch (heater) {
        #if HAS_HEATED_BED
          case BED: thermalManager.reset_bed_idle_timer(); return;
        #endif
        #if HAS_HEATED_CHAMBER
          case CHAMBER: return; // Chamber has no idle timer
        #endif
        #if HAS_COOLER
          case COOLER: return;  // Cooler has no idle timer
        #endif
        default:
          TERN_(HAS_HOTEND, thermalManager.reset_hotend_idle_timer(heater - H0));
          break;
      }
    #else
      UNUSED(heater);
    #endif
  }

  bool isHeaterIdle(const extruder_t extruder) {
    #if HAS_HOTEND && HEATER_IDLE_HANDLER
      return thermalManager.heater_idle[extruder - E0].timed_out;
    #else
      UNUSED(extruder);
      return false;
    #endif
  }

  bool isHeaterIdle(const heater_t heater) {
    #if HEATER_IDLE_HANDLER
      switch (heater) {
        #if HAS_HEATED_BED
          case BED: return thermalManager.heater_idle[thermalManager.IDLE_INDEX_BED].timed_out;
        #endif
        #if HAS_HEATED_CHAMBER
          case CHAMBER: return false; // Chamber has no idle timer
        #endif
        default:
          return TERN0(HAS_HOTEND, thermalManager.heater_idle[heater - H0].timed_out);
      }
    #else
      UNUSED(heater);
      return false;
    #endif
  }

  #ifdef TOUCH_UI_LCD_TEMP_SCALING
    #define GET_TEMP_ADJUSTMENT(A) (float(A) / (TOUCH_UI_LCD_TEMP_SCALING))
  #else
    #define GET_TEMP_ADJUSTMENT(A) A
  #endif

  celsius_float_t getActualTemp_celsius(const heater_t heater) {
    switch (heater) {
      #if HAS_HEATED_BED
        case BED: return GET_TEMP_ADJUSTMENT(thermalManager.degBed());
      #endif
      #if HAS_HEATED_CHAMBER
        case CHAMBER: return GET_TEMP_ADJUSTMENT(thermalManager.degChamber());
      #endif
      default:
        #if HAS_HOTEND
          return GET_TEMP_ADJUSTMENT(thermalManager.degHotend(heater - H0));
        #else
          return 0.0f;
        #endif
    }
  }

  celsius_float_t getActualTemp_celsius(const extruder_t extruder) {
    return GET_TEMP_ADJUSTMENT(thermalManager.degHotend(extruder - E0));
  }

  celsius_t getTargetTemp_celsius(const heater_t heater) {
    switch (heater) {
      #if HAS_HEATED_BED
        case BED: return GET_TEMP_ADJUSTMENT(thermalManager.degTargetBed());
      #endif
      #if HAS_HEATED_CHAMBER
        case CHAMBER: return GET_TEMP_ADJUSTMENT(thermalManager.degTargetChamber());
      #endif
      default:
        #if HAS_HOTEND
          return GET_TEMP_ADJUSTMENT(thermalManager.degTargetHotend(heater - H0));
        #else
          return 0.0f;
        #endif
    }
  }

  celsius_t getTargetTemp_celsius(const extruder_t extruder) {
    return GET_TEMP_ADJUSTMENT(thermalManager.degTargetHotend(extruder - E0));
  }

  bool getReachedTargetTemp(const heater_t heater) {
    switch (heater) {
      #if HAS_HEATED_BED
        case BED: return thermalManager.bedReachedTarget();
      #endif
      #if HAS_HEATED_CHAMBER
        case CHAMBER: return thermalManager.chamberReachedTarget();
      #endif
      default:
        return TERN0(HAS_HOTEND, thermalManager.hotendReachedTarget(heater - H0));
    }
  }

  bool getReachedTargetTemp(const extruder_t extruder) {
    return thermalManager.hotendReachedTarget(extruder - E0);
  }

  //
  // Fan target/actual speed
  //
  uint8_t getTargetFan_percent(const fan_t fan) {
    UNUSED(fan);
    return TERN0(HAS_FAN, fans[fan - FAN0].speed_pct());
  }

  uint8_t getActualFan_percent(const fan_t fan) {
    UNUSED(fan);
    return TERN0(HAS_FAN, fans[fan - FAN0].speed_pct_scaled());
  }

  //
  // High level axis and extruder positions
  //
  float getAxisPosition_mm(const axis_t axis) {
    return motion.position[axis];
  }

  float getAxisPosition_mm(const extruder_t extruder) {
    const extruder_t old_tool = getActiveTool();
    setActiveTool(extruder, true);
    const float epos = TERN0(JOYSTICK, flags.jogging) ? motion.destination.e : motion.position.e;
    setActiveTool(old_tool, true);
    return epos;
  }

  void setAxisPosition_mm(const float position, const axis_t axis, const feedRate_t feedrate/*=0*/) {
    // Get motion limit from software endstops, if any
    float min, max;
    motion.soft_endstop.get_manual_axis_limits((AxisEnum)axis, min, max);

    // Delta limits XY based on the current offset from center
    // This assumes the center is 0,0
    #if ANY(DELTA, ROTARY_DELTA)
      if (axis != Z) {
        max = SQRT(FLOAT_SQ(PRINTABLE_RADIUS) - sq(motion.position[Y - axis])); // (Y - axis) == the other axis
        min = -max;
      }
    #endif

    motion.position[axis] = constrain(position, min, max);
    motion.goto_current_position(feedrate ?: manual_feedrate_mm_s[axis]);
  }

  void setAxisPosition_mm(const float position, const extruder_t extruder, const feedRate_t feedrate/*=0*/) {
    setActiveTool(extruder, true);

    motion.position.e = position;
    motion.goto_current_position(feedrate ?: manual_feedrate_mm_s.e);
  }

  //
  // Tool changing
  //
  void setActiveTool(const extruder_t extruder, bool no_move) {
    #if HAS_MULTI_EXTRUDER
      const uint8_t e = extruder - E0;
      if (e != motion.extruder) tool_change(e, no_move);
      motion.extruder = e;
    #else
      UNUSED(extruder);
      UNUSED(no_move);
    #endif
  }

  extruder_t getTool(const uint8_t extruder) {
    switch (extruder) {
      default:
      case 0: return E0; case 1: return E1; case 2: return E2; case 3: return E3;
      case 4: return E4; case 5: return E5; case 6: return E6; case 7: return E7;
    }
  }

  extruder_t getActiveTool() { return getTool(motion.extruder); }

  //
  // Moving axes and extruders
  //
  bool isMoving() { return planner.has_blocks_queued(); }

  //
  // Motion might be blocked by NO_MOTION_BEFORE_HOMING
  //
  bool canMove(const axis_t axis) {
    switch (axis) {
      #if ANY(IS_KINEMATIC, NO_MOTION_BEFORE_HOMING)
        OPTCODE(HAS_X_AXIS, case X: return !motion.axis_should_home(X_AXIS))
        OPTCODE(HAS_Y_AXIS, case Y: return !motion.axis_should_home(Y_AXIS))
        OPTCODE(HAS_Z_AXIS, case Z: return !motion.axis_should_home(Z_AXIS))
      #else
        case X: case Y: case Z: return true;
      #endif
      default: return false;
    }
  }

  //
  // E Motion might be prevented by cold material
  //
  bool canMove(const extruder_t extruder) {
    return !thermalManager.tooColdToExtrude(extruder - E0);
  }

  //
  // Host Keepalive, used by awaitingUserConfirm
  //
  #if ENABLED(HOST_KEEPALIVE_FEATURE)
    GcodeSuite::MarlinBusyState getHostKeepaliveState() { return gcode.busy_state; }
    bool getHostKeepaliveIsPaused() { return gcode.host_keepalive_is_paused(); }
  #endif

  //
  // Soft Endstops Enabled/Disabled State
  //

  #if HAS_SOFTWARE_ENDSTOPS
    bool getSoftEndstopState() { return motion.soft_endstop._enabled; }
    void setSoftEndstopState(const bool value) { motion.soft_endstop._enabled = value; }
  #endif

  //
  // Trinamic Current / Bump Sensitivity
  //

  #if HAS_TRINAMIC_CONFIG
    float getAxisCurrent_mA(const axis_t axis) {
      switch (axis) {
        OPTCODE(X_IS_TRINAMIC,  case X:  return stepperX.getMilliamps())
        OPTCODE(Y_IS_TRINAMIC,  case Y:  return stepperY.getMilliamps())
        OPTCODE(Z_IS_TRINAMIC,  case Z:  return stepperZ.getMilliamps())
        OPTCODE(I_IS_TRINAMIC,  case I:  return stepperI.getMilliamps())
        OPTCODE(J_IS_TRINAMIC,  case J:  return stepperJ.getMilliamps())
        OPTCODE(K_IS_TRINAMIC,  case K:  return stepperK.getMilliamps())
        OPTCODE(U_IS_TRINAMIC,  case U:  return stepperU.getMilliamps())
        OPTCODE(V_IS_TRINAMIC,  case V:  return stepperV.getMilliamps())
        OPTCODE(W_IS_TRINAMIC,  case W:  return stepperW.getMilliamps())
        OPTCODE(X2_IS_TRINAMIC, case X2: return stepperX2.getMilliamps())
        OPTCODE(Y2_IS_TRINAMIC, case Y2: return stepperY2.getMilliamps())
        OPTCODE(Z2_IS_TRINAMIC, case Z2: return stepperZ2.getMilliamps())
        OPTCODE(Z3_IS_TRINAMIC, case Z3: return stepperZ3.getMilliamps())
        OPTCODE(Z4_IS_TRINAMIC, case Z4: return stepperZ4.getMilliamps())
        default: return NAN;
      };
    }

    float getAxisCurrent_mA(const extruder_t extruder) {
      switch (extruder) {
        OPTCODE(E0_IS_TRINAMIC, case E0: return stepperE0.getMilliamps())
        OPTCODE(E1_IS_TRINAMIC, case E1: return stepperE1.getMilliamps())
        OPTCODE(E2_IS_TRINAMIC, case E2: return stepperE2.getMilliamps())
        OPTCODE(E3_IS_TRINAMIC, case E3: return stepperE3.getMilliamps())
        OPTCODE(E4_IS_TRINAMIC, case E4: return stepperE4.getMilliamps())
        OPTCODE(E5_IS_TRINAMIC, case E5: return stepperE5.getMilliamps())
        OPTCODE(E6_IS_TRINAMIC, case E6: return stepperE6.getMilliamps())
        OPTCODE(E7_IS_TRINAMIC, case E7: return stepperE7.getMilliamps())
        default: return NAN;
      };
    }

    void setAxisCurrent_mA(const float mA, const axis_t axis) {
      switch (axis) {
        case X:  TERN_(X_IS_TRINAMIC,  stepperX.rms_current(constrain(mA, 400, 1500))); break;
        case Y:  TERN_(Y_IS_TRINAMIC,  stepperY.rms_current(constrain(mA, 400, 1500))); break;
        case Z:  TERN_(Z_IS_TRINAMIC,  stepperZ.rms_current(constrain(mA, 400, 1500))); break;
        case I:  TERN_(I_IS_TRINAMIC,  stepperI.rms_current(constrain(mA, 400, 1500))); break;
        case J:  TERN_(J_IS_TRINAMIC,  stepperJ.rms_current(constrain(mA, 400, 1500))); break;
        case K:  TERN_(K_IS_TRINAMIC,  stepperK.rms_current(constrain(mA, 400, 1500))); break;
        case U:  TERN_(U_IS_TRINAMIC,  stepperU.rms_current(constrain(mA, 400, 1500))); break;
        case V:  TERN_(V_IS_TRINAMIC,  stepperV.rms_current(constrain(mA, 400, 1500))); break;
        case W:  TERN_(W_IS_TRINAMIC,  stepperW.rms_current(constrain(mA, 400, 1500))); break;
        case X2: TERN_(X2_IS_TRINAMIC, stepperX2.rms_current(constrain(mA, 400, 1500))); break;
        case Y2: TERN_(Y2_IS_TRINAMIC, stepperY2.rms_current(constrain(mA, 400, 1500))); break;
        case Z2: TERN_(Z2_IS_TRINAMIC, stepperZ2.rms_current(constrain(mA, 400, 1500))); break;
        case Z3: TERN_(Z3_IS_TRINAMIC, stepperZ3.rms_current(constrain(mA, 400, 1500))); break;
        case Z4: TERN_(Z4_IS_TRINAMIC, stepperZ4.rms_current(constrain(mA, 400, 1500))); break;
        default: break;
      };
    }

    void setAxisCurrent_mA(const float mA, const extruder_t extruder) {
      switch (extruder) {
        case E0: TERN_(E0_IS_TRINAMIC, stepperE0.rms_current(constrain(mA, 400, 1500))); break;
        case E1: TERN_(E1_IS_TRINAMIC, stepperE1.rms_current(constrain(mA, 400, 1500))); break;
        case E2: TERN_(E2_IS_TRINAMIC, stepperE2.rms_current(constrain(mA, 400, 1500))); break;
        case E3: TERN_(E3_IS_TRINAMIC, stepperE3.rms_current(constrain(mA, 400, 1500))); break;
        case E4: TERN_(E4_IS_TRINAMIC, stepperE4.rms_current(constrain(mA, 400, 1500))); break;
        case E5: TERN_(E5_IS_TRINAMIC, stepperE5.rms_current(constrain(mA, 400, 1500))); break;
        case E6: TERN_(E6_IS_TRINAMIC, stepperE6.rms_current(constrain(mA, 400, 1500))); break;
        case E7: TERN_(E7_IS_TRINAMIC, stepperE7.rms_current(constrain(mA, 400, 1500))); break;
        default: break;
      };
    }

    int getTMCBumpSensitivity(const axis_t axis) {
      switch (axis) {
        OPTCODE(X_SENSORLESS,  case X:  return stepperX.homing_threshold())
        OPTCODE(Y_SENSORLESS,  case Y:  return stepperY.homing_threshold())
        OPTCODE(Z_SENSORLESS,  case Z:  return stepperZ.homing_threshold())
        OPTCODE(I_SENSORLESS,  case I:  return stepperI.homing_threshold())
        OPTCODE(J_SENSORLESS,  case J:  return stepperJ.homing_threshold())
        OPTCODE(K_SENSORLESS,  case K:  return stepperK.homing_threshold())
        OPTCODE(U_SENSORLESS,  case U:  return stepperU.homing_threshold())
        OPTCODE(V_SENSORLESS,  case V:  return stepperV.homing_threshold())
        OPTCODE(W_SENSORLESS,  case W:  return stepperW.homing_threshold())
        OPTCODE(X2_SENSORLESS, case X2: return stepperX2.homing_threshold())
        OPTCODE(Y2_SENSORLESS, case Y2: return stepperY2.homing_threshold())
        OPTCODE(Z2_SENSORLESS, case Z2: return stepperZ2.homing_threshold())
        OPTCODE(Z3_SENSORLESS, case Z3: return stepperZ3.homing_threshold())
        OPTCODE(Z4_SENSORLESS, case Z4: return stepperZ4.homing_threshold())
        default: return 0;
      }
    }

    void setTMCBumpSensitivity(const float value, const axis_t axis) {
      switch (axis) {
        case X: TERN_(X_SENSORLESS, stepperX.homing_threshold(value)); break;
        case Y: TERN_(Y_SENSORLESS, stepperY.homing_threshold(value)); break;
        case Z: TERN_(Z_SENSORLESS, stepperZ.homing_threshold(value)); break;
        case I: TERN_(I_SENSORLESS, stepperI.homing_threshold(value)); break;
        case J: TERN_(J_SENSORLESS, stepperJ.homing_threshold(value)); break;
        case K: TERN_(K_SENSORLESS, stepperK.homing_threshold(value)); break;
        case U: TERN_(U_SENSORLESS, stepperU.homing_threshold(value)); break;
        case V: TERN_(V_SENSORLESS, stepperV.homing_threshold(value)); break;
        case W: TERN_(W_SENSORLESS, stepperW.homing_threshold(value)); break;
        case X2: TERN_(X2_SENSORLESS, stepperX2.homing_threshold(value)); break;
        case Y2: TERN_(Y2_SENSORLESS, stepperY2.homing_threshold(value)); break;
        case Z2: TERN_(Z2_SENSORLESS, stepperZ2.homing_threshold(value)); break;
        case Z3: TERN_(Z3_SENSORLESS, stepperZ3.homing_threshold(value)); break;
        case Z4: TERN_(Z4_SENSORLESS, stepperZ4.homing_threshold(value)); break;
        default: break;
      }
      UNUSED(value);
    }
  #endif

  //
  // Planner Accessors / Setters
  //

  float getAxisSteps_per_mm(const axis_t axis) {
    return planner.settings.axis_steps_per_mm[axis];
  }

  float getAxisSteps_per_mm(const extruder_t extruder) {
    UNUSED(extruder);
    return planner.settings.axis_steps_per_mm[E_AXIS_N(extruder - E0)];
  }

  #if ENABLED(EDITABLE_STEPS_PER_UNIT)
    void setAxisSteps_per_mm(const float value, const axis_t axis) {
      planner.settings.axis_steps_per_mm[axis] = value;
      planner.refresh_positioning();
    }

    void setAxisSteps_per_mm(const float value, const extruder_t extruder) {
      UNUSED(extruder);
      planner.settings.axis_steps_per_mm[E_AXIS_N(extruder - E0)] = value;
      planner.refresh_positioning();
    }
  #endif

  feedRate_t getAxisMaxFeedrate_mm_s(const axis_t axis) {
    return planner.settings.max_feedrate_mm_s[axis];
  }

  feedRate_t getAxisMaxFeedrate_mm_s(const extruder_t extruder) {
    UNUSED(extruder);
    return planner.settings.max_feedrate_mm_s[E_AXIS_N(extruder - E0)];
  }

  void setAxisMaxFeedrate_mm_s(const feedRate_t value, const axis_t axis) {
    planner.set_max_feedrate((AxisEnum)axis, value);
  }

  void setAxisMaxFeedrate_mm_s(const feedRate_t value, const extruder_t extruder) {
    UNUSED(extruder);
    planner.set_max_feedrate(E_AXIS_N(extruder - E0), value);
  }

  float getAxisMaxAcceleration_mm_s2(const axis_t axis) {
    return planner.settings.max_acceleration_mm_per_s2[axis];
  }

  float getAxisMaxAcceleration_mm_s2(const extruder_t extruder) {
    UNUSED(extruder);
    return planner.settings.max_acceleration_mm_per_s2[E_AXIS_N(extruder - E0)];
  }

  void setAxisMaxAcceleration_mm_s2(const float value, const axis_t axis) {
    planner.set_max_acceleration((AxisEnum)axis, value);
  }

  void setAxisMaxAcceleration_mm_s2(const float value, const extruder_t extruder) {
    UNUSED(extruder);
    planner.set_max_acceleration(E_AXIS_N(extruder - E0), value);
  }

  #if HAS_FILAMENT_SENSOR
    bool getFilamentRunoutEnabled()                 { return runout.enabled; }
    void setFilamentRunoutEnabled(const bool value) { runout.enabled = value; }
    bool getFilamentRunoutState()                   { return runout.filament_ran_out; }
    void setFilamentRunoutState(const bool value)   { runout.filament_ran_out = value; }

    #if HAS_FILAMENT_RUNOUT_DISTANCE
      float getFilamentRunoutDistance_mm()                 { return runout.runout_distance(); }
      void setFilamentRunoutDistance_mm(const float value) { runout.set_runout_distance(constrain(value, 0, 999)); }
    #endif
  #endif

  #if ENABLED(CASE_LIGHT_ENABLE)
    bool getCaseLightState()                 { return caselight.on; }
    void setCaseLightState(const bool value) {
      caselight.on = value;
      caselight.update_enabled();
    }

    #if CASELIGHT_USES_BRIGHTNESS
      float getCaseLightBrightness_percent()                 { return ui8_to_percent(caselight.brightness); }
      void setCaseLightBrightness_percent(const float value) {
         caselight.brightness = map(constrain(value, 0, 100), 0, 100, 0, 255);
         caselight.update_brightness();
      }
    #endif
  #endif

  #if ENABLED(POWER_LOSS_RECOVERY)
    bool getPowerLossRecoveryEnabled()                 { return recovery.enabled; }
    void setPowerLossRecoveryEnabled(const bool value) { recovery.enable(value); }
  #endif

  #if HAS_LIN_ADVANCE_K
    float getLinearAdvance_mm_mm_s(const extruder_t extruder) {
      return (extruder < EXTRUDERS) ? planner.get_advance_k(E_INDEX_N(extruder - E0)) : 0;
    }

    void setLinearAdvance_mm_mm_s(const float value, const extruder_t extruder) {
      if (extruder < EXTRUDERS)
        planner.set_advance_k(constrain(value, 0, 10), E_INDEX_N(extruder - E0));
    }
  #endif

  #if HAS_SHAPING
    float getShapingZeta(const axis_t axis) {
      return stepper.get_shaping_damping_ratio((AxisEnum)axis);
    }
    void setShapingZeta(const float zeta, const axis_t axis) {
      if (!WITHIN(zeta, 0, 1)) return;
      stepper.set_shaping_damping_ratio((AxisEnum)axis, zeta);
    }
    float getShapingFrequency(const axis_t axis) {
      return stepper.get_shaping_frequency((AxisEnum)axis);
    }
    void setShapingFrequency(const float freq, const axis_t axis) {
      constexpr float min_freq = float(uint32_t(STEPPER_TIMER_RATE) / 2) / shaping_time_t(-2);
      if (freq == 0.0f || freq > min_freq)
        stepper.set_shaping_frequency((AxisEnum)axis, freq);
    }
  #endif

  #if HAS_JUNCTION_DEVIATION

    float getJunctionDeviation_mm() { return planner.junction_deviation_mm; }

    void setJunctionDeviation_mm(const float value) {
      planner.junction_deviation_mm = constrain(value, 0.001, 0.3);
      TERN_(HAS_LINEAR_E_JERK, planner.recalculate_max_e_jerk());
    }

  #else
    float getAxisMaxJerk_mm_s(const axis_t axis) { return planner.max_jerk[axis]; }
    float getAxisMaxJerk_mm_s(const extruder_t) { return planner.max_jerk.e; }
    void setAxisMaxJerk_mm_s(const float value, const axis_t axis) { planner.set_max_jerk((AxisEnum)axis, value); }
    void setAxisMaxJerk_mm_s(const float value, const extruder_t) { planner.set_max_jerk(E_AXIS, value); }
  #endif

  #if ENABLED(DUAL_X_CARRIAGE)
    uint8_t getIDEX_Mode() { return motion.idex_mode; }
  #endif

  #if HAS_PREHEAT
    uint16_t getMaterial_preset_E(const uint16_t index) { return ui.material_preset[index].hotend_temp; }
    #if HAS_HEATED_BED
      uint16_t getMaterial_preset_B(const uint16_t index) { return ui.material_preset[index].bed_temp; }
    #endif
    #if HAS_HEATED_CHAMBER
      uint16_t getMaterial_preset_C(const uint16_t index) { return ui.material_preset[index].chamber_temp; }
    #endif
  #endif

  feedRate_t getFeedrate_mm_s()                       { return motion.feedrate_mm_s; }
  int16_t getFlow_percent(const extruder_t extr)      { return planner.flow_percentage[extr]; }
  feedRate_t getMinFeedrate_mm_s()                    { return planner.settings.min_feedrate_mm_s; }
  feedRate_t getMinTravelFeedrate_mm_s()              { return planner.settings.min_travel_feedrate_mm_s; }
  float getPrintingAcceleration_mm_s2()               { return planner.settings.acceleration; }
  float getRetractAcceleration_mm_s2()                { return planner.settings.retract_acceleration; }
  float getTravelAcceleration_mm_s2()                 { return planner.settings.travel_acceleration; }
  void setFeedrate_mm_s(const feedRate_t fr)          { motion.feedrate_mm_s = fr; }
  void setFlow_percent(const int16_t flow, const extruder_t extr) { planner.set_flow(extr, flow); }
  void setMinFeedrate_mm_s(const feedRate_t fr)       { planner.settings.min_feedrate_mm_s = fr; }
  void setMinTravelFeedrate_mm_s(const feedRate_t fr) { planner.settings.min_travel_feedrate_mm_s = fr; }
  void setPrintingAcceleration_mm_s2(const float acc) { planner.settings.acceleration = acc; }
  void setRetractAcceleration_mm_s2(const float acc) { planner.settings.retract_acceleration = acc; }
  void setTravelAcceleration_mm_s2(const float acc)  { planner.settings.travel_acceleration = acc; }

  #if ENABLED(BABYSTEPPING)

    bool babystepAxis_steps(const int16_t steps, const axis_t axis) {
      switch (axis) {
        #if ENABLED(BABYSTEP_XY)
          #if HAS_X_AXIS
            case X: babystep.add_steps(X_AXIS, steps); break;
          #endif
          #if HAS_Y_AXIS
            case Y: babystep.add_steps(Y_AXIS, steps); break;
          #endif
        #endif
        #if HAS_Z_AXIS
          case Z: babystep.add_steps(Z_AXIS, steps); break;
        #endif
        default: return false;
      };
      return true;
    }

    /**
     * This function adjusts an axis during a print.
     *
     * When linked_nozzles is false, each nozzle in a multi-nozzle
     * printer can be babystepped independently of the others. This
     * lets the user to fine tune the Z-offset and Nozzle Offsets
     * while observing the first layer of a print, regardless of
     * what nozzle is printing.
     */
    void smartAdjustAxis_steps(const int16_t steps, const axis_t axis, bool linked_nozzles) {
      const float mm = steps * planner.mm_per_step[axis];
      UNUSED(mm);

      if (!babystepAxis_steps(steps, axis)) return;

      #if ENABLED(BABYSTEP_ZPROBE_OFFSET)
        // Make it so babystepping in Z adjusts the Z probe offset.
        if (axis == Z && TERN1(HAS_MULTI_EXTRUDER, (linked_nozzles || motion.extruder == 0)))
          probe.offset.z += mm;
      #endif

      #if HAS_MULTI_EXTRUDER && HAS_HOTEND_OFFSET
        /**
         * When linked_nozzles is false, as an axis is babystepped
         * adjust the hotend offsets so that the other nozzles are
         * unaffected by the babystepping of the active nozzle.
         */
        if (!linked_nozzles) {
          HOTEND_LOOP()
            if (e != motion.extruder)
              motion.hotend_offset[e][axis] += mm;

          TERN_(HAS_X_AXIS, normalizeNozzleOffset(X));
          TERN_(HAS_Y_AXIS, normalizeNozzleOffset(Y));
          TERN_(HAS_Z_AXIS, normalizeNozzleOffset(Z));
        }
      #else
        UNUSED(linked_nozzles);
      #endif
    }

    /**
     * Converts a mm displacement to a number of whole number of
     * steps that is at least mm long.
     */
    int16_t mmToWholeSteps(const float mm, const axis_t axis) {
      const float steps = mm / planner.mm_per_step[axis];
      return steps > 0 ? CEIL(steps) : FLOOR(steps);
    }

    float mmFromWholeSteps(int16_t steps, const axis_t axis) {
      return steps * planner.mm_per_step[axis];
    }

  #endif // BABYSTEPPING

  float getZOffset_mm() {
    return (
      #if HAS_BED_PROBE
        probe.offset.z
      #elif ENABLED(BABYSTEP_DISPLAY_TOTAL)
        planner.mm_per_step[Z_AXIS] * babystep.axis_total[BS_AXIS_IND(Z_AXIS)]
      #else
        0.0f
      #endif
    );
  }

  void setZOffset_mm(const float value) {
    #if HAS_BED_PROBE
      if (WITHIN(value, PROBE_OFFSET_ZMIN, PROBE_OFFSET_ZMAX))
        probe.offset.z = value;
    #elif ENABLED(BABYSTEP_DISPLAY_TOTAL)
      babystep.add_mm(Z_AXIS, value - getZOffset_mm());
    #else
      UNUSED(value);
    #endif
  }

  #if HAS_HOTEND_OFFSET

    float getNozzleOffset_mm(const axis_t axis, const extruder_t extruder) {
      if (extruder - E0 >= HOTENDS) return 0;
      return motion.hotend_offset[extruder - E0][axis];
    }

    void setNozzleOffset_mm(const float value, const axis_t axis, const extruder_t extruder) {
      if (extruder - E0 >= HOTENDS) return;
      motion.hotend_offset[extruder - E0][axis] = value;
    }

    /**
     * The UI should call this if needs to guarantee the first
     * nozzle offset is zero (such as when it doesn't allow the
     * user to edit the offset the first nozzle).
     */
    void normalizeNozzleOffset(const axis_t axis) {
      const float offs = motion.hotend_offset[0][axis];
      HOTEND_LOOP() motion.hotend_offset[e][axis] -= offs;
    }

  #endif // HAS_HOTEND_OFFSET

  #if HAS_BED_PROBE
    float getProbeOffset_mm(const axis_t axis) { return probe.offset.pos[axis]; }
    void setProbeOffset_mm(const float val, const axis_t axis) { probe.offset.pos[axis] = val; }
    probe_limits_t getBedProbeLimits() { return probe_limits_t({ probe.min_x(), probe.min_y(), probe.max_x(), probe.max_y() }); }
  #endif

  #if ENABLED(BACKLASH_GCODE)
    float getAxisBacklash_mm(const axis_t axis)       { return backlash.get_distance_mm((AxisEnum)axis); }
    void setAxisBacklash_mm(const float value, const axis_t axis)
                                                      { backlash.set_distance_mm((AxisEnum)axis, constrain(value,0,5)); }

    float getBacklashCorrection_percent()             { return backlash.get_correction() * 100.0f; }
    void setBacklashCorrection_percent(const float value) { backlash.set_correction(constrain(value, 0, 100) * 0.01f); }

    #ifdef BACKLASH_SMOOTHING_MM
      float getBacklashSmoothing_mm()                 { return backlash.get_smoothing_mm(); }
      void setBacklashSmoothing_mm(const float value) { backlash.set_smoothing_mm(constrain(value, 0, 999)); }
    #endif
  #endif

  uint32_t getProgress_seconds_elapsed() {
    const duration_t elapsed = print_job_timer.duration();
    return elapsed.value;
  }

  #if HAS_LEVELING

    bool getLevelingActive() { return planner.leveling_active; }
    void setLevelingActive(const bool state) { set_bed_leveling_enabled(state); }
    bool getLevelingIsValid() { return leveling_is_valid(); }

    #if ENABLED(PREHEAT_BEFORE_LEVELING)
      #if HAS_HOTEND
        celsius_t getLevelingNozzleTemp() { return thermalManager.leveling_temp.hotend; }
        #if HAS_LEVELING_TEMP_EDIT
          void setLevelingNozzleTemp(const celsius_t temp) { thermalManager.leveling_temp.hotend = temp; }
        #endif
      #endif
      #if HAS_HEATED_BED
        celsius_t getLevelingBedTemp() { return thermalManager.leveling_temp.bed; }
        #if HAS_LEVELING_TEMP_EDIT
          void setLevelingBedTemp(const celsius_t temp) { thermalManager.leveling_temp.bed = temp; }
        #endif
      #endif
    #endif

    #if HAS_MESH

      bed_mesh_t& getMeshArray() { return bedlevel.z_values; }
      float getMeshPoint(const xy_uint8_t &pos) { return bedlevel.z_values[pos.x][pos.y]; }
      void setMeshPoint(const xy_uint8_t &pos, const float zoff) {
        if (WITHIN(pos.x, 0, (GRID_MAX_POINTS_X) - 1) && WITHIN(pos.y, 0, (GRID_MAX_POINTS_Y) - 1)) {
          bedlevel.z_values[pos.x][pos.y] = zoff;
          TERN_(ABL_BILINEAR_SUBDIVISION, bedlevel.refresh_bed_level());
        }
      }

      void moveToMeshPoint(const xy_uint8_t &pos, const float z) {
        #if ANY(MESH_BED_LEVELING, AUTO_BED_LEVELING_UBL)
          REMEMBER(fr, motion.feedrate_mm_s);
          const float x_target = mesh_min.x + pos.x * (MESH_X_DIST),
                      y_target = mesh_min.y + pos.y * (MESH_Y_DIST);
          if (x_target != motion.position.x || y_target != motion.position.y) {
            // If moving across bed, raise nozzle to safe height over bed
            motion.feedrate_mm_s = motion.z_probe_fast_mm_s;
            motion.destination.set(motion.position.x, motion.position.y, Z_TWEEN_SAFE_CLEARANCE);
            motion.prepare_line_to_destination();
            if (XY_PROBE_FEEDRATE_MM_S) motion.feedrate_mm_s = XY_PROBE_FEEDRATE_MM_S;
            motion.destination.set(x_target, y_target);
            motion.prepare_line_to_destination();
          }
          motion.feedrate_mm_s = motion.z_probe_fast_mm_s;
          motion.destination.z = z;
          motion.prepare_line_to_destination();
        #else
          UNUSED(pos);
          UNUSED(z);
        #endif
      }

    #endif // HAS_MESH

  #endif // HAS_LEVELING

  #if ENABLED(HOST_PROMPT_SUPPORT)
    void setHostResponse(const uint8_t response) { hostui.handle_response(response); }
  #endif

  #if ENABLED(PRINTCOUNTER)
    char* getFailedPrints_str(char buffer[21])   { strcpy(buffer,i16tostr3left(print_job_timer.getStats().totalPrints - print_job_timer.getStats().finishedPrints)); return buffer; }
    char* getTotalPrints_str(char buffer[21])    { strcpy(buffer,i16tostr3left(print_job_timer.getStats().totalPrints));    return buffer; }
    char* getFinishedPrints_str(char buffer[21]) { strcpy(buffer,i16tostr3left(print_job_timer.getStats().finishedPrints)); return buffer; }
    char* getTotalPrintTime_str(char buffer[21]) { return duration_t(print_job_timer.getStats().printTime).toString(buffer); }
    char* getLongestPrint_str(char buffer[21])   { return duration_t(print_job_timer.getStats().longestPrint).toString(buffer); }
    char* getFilamentUsed_str(char buffer[21])   {
      printStatistics stats = print_job_timer.getStats();
      sprintf_P(buffer, PSTR("%ld.%im"), long(stats.filamentUsed / 1000), int16_t(stats.filamentUsed / 100) % 10);
      return buffer;
    }
  #endif

  float getFeedrate_percent() { return motion.feedrate_percentage; }

  #if ENABLED(PIDTEMP)
    float getPID_Kp(const extruder_t tool) { return thermalManager.temp_hotend[tool].pid.p(); }
    float getPID_Ki(const extruder_t tool) { return thermalManager.temp_hotend[tool].pid.i(); }
    float getPID_Kd(const extruder_t tool) { return thermalManager.temp_hotend[tool].pid.d(); }

    void setPID(const float p, const float i, const float d, extruder_t tool) {
      thermalManager.setPID(uint8_t(tool), p, i, d);
    }

    void startPIDTune(const celsius_t temp, extruder_t tool) {
      thermalManager.PID_autotune(temp, heater_id_t(tool), 8, true);
    }
  #endif

  #if ENABLED(PIDTEMPBED)
    // With BED_ZONES this is zone 0
    #define _BED_PID TERN(HAS_BED_ZONES, thermalManager.temp_bed[0], thermalManager.temp_bed).pid
    float getBedPID_Kp() { return _BED_PID.p(); }
    float getBedPID_Ki() { return _BED_PID.i(); }
    float getBedPID_Kd() { return _BED_PID.d(); }

    void setBedPID(const float p, const float i, const float d) {
      _BED_PID.set(p, i, d);
    }
    #undef _BED_PID

    void startBedPIDTune(const celsius_t temp) {
      thermalManager.PID_autotune(temp, H_BED, 4, true);
    }
  #endif

  void injectCommands_P(PGM_P const gcode) { queue.inject_P(gcode); }
  void injectCommands(char * const gcode)  { queue.inject(gcode); }

  bool commandsInQueue() { return (planner.has_blocks_queued() || queue.has_commands_queued()); }

  bool isAxisPositionKnown(const axis_t axis) { return motion.axis_is_trusted((AxisEnum)axis); }
  bool isAxisPositionKnown(const extruder_t) { return motion.axis_is_trusted(E_AXIS); }
  bool isPositionKnown() { return motion.all_axes_trusted(); }
  bool isMachineHomed() { return motion.all_axes_homed(); }

  PGM_P getFirmwareName_str() {
    static PGMSTR(firmware_name, "Marlin " SHORT_BUILD_VERSION);
    return firmware_name;
  }

  void setTargetTemp_celsius(const float inval, const heater_t heater) {
    float value = inval;
    #ifdef TOUCH_UI_LCD_TEMP_SCALING
      value *= TOUCH_UI_LCD_TEMP_SCALING;
    #endif
    enableHeater(heater);
    switch (heater) {
      #if HAS_HEATED_CHAMBER
        case CHAMBER: thermalManager.setTargetChamber(LROUND(constrain(value, 0, CHAMBER_MAX_TARGET))); break;
      #endif
      #if HAS_COOLER
        case COOLER: thermalManager.setTargetCooler(LROUND(constrain(value, 0, COOLER_MAXTEMP))); break;
      #endif
      #if HAS_HEATED_BED
        case BED: thermalManager.setTargetBed(LROUND(constrain(value, 0, BED_MAX_TARGET))); break;
      #endif
      default: {
        #if HAS_HOTEND
          const int16_t e = heater - H0;
          thermalManager.setTargetHotend(LROUND(constrain(value, 0, thermalManager.hotend_max_target(e))), e);
        #endif
      } break;
    }
  }

  void setTargetTemp_celsius(const float inval, const extruder_t extruder) {
    float value = inval;
    #ifdef TOUCH_UI_LCD_TEMP_SCALING
      value *= TOUCH_UI_LCD_TEMP_SCALING;
    #endif
    #if HAS_HOTEND
      const int16_t e = extruder - E0;
      enableHeater(extruder);
      thermalManager.setTargetHotend(LROUND(constrain(value, 0, thermalManager.hotend_max_target(e))), e);
    #endif
  }

  void setTargetFan_percent(const float value, const fan_t fan) {
    #if HAS_FAN
      if (fan < FAN_COUNT)
        thermalManager.set_fan_speed(fan - FAN0, map(constrain(value, 0, 100), 0, 100, 0, 255));
    #else
      UNUSED(value);
      UNUSED(fan);
    #endif
  }

  void setFeedrate_percent(const float value) { motion.feedrate_percentage = constrain(value, 10, 500); }

  void coolDown() { thermalManager.cooldown(); }

  bool awaitingUserConfirm() {
    return TERN0(HAS_RESUME_CONTINUE, marlin.wait_for_user) || TERN0(HOST_KEEPALIVE_FEATURE, getHostKeepaliveIsPaused());
  }
  void setUserConfirmed() { TERN_(HAS_RESUME_CONTINUE, marlin.user_resume()); }

  #if ENABLED(ADVANCED_PAUSE_FEATURE)
    void setPauseMenuResponse(PauseMenuResponse response) { pause_menu_response = response; }
    PauseMode getPauseMode() { return pause_mode; }

    PauseMessage pauseModeStatus = PAUSE_MESSAGE_STATUS;

    void stdOnPauseMode(
      const PauseMessage message,
      const PauseMode mode/*=PAUSE_MODE_SAME*/,
      const uint8_t extruder/*=motion.extruder*/
    ) {
      if (mode != PAUSE_MODE_SAME) pause_mode = mode;
      pauseModeStatus = message;
      switch (message) {
        case PAUSE_MESSAGE_PARKING:  onUserConfirmRequired(GET_TEXT_F(MSG_PAUSE_PRINT_PARKING)); break;
        case PAUSE_MESSAGE_CHANGING: onUserConfirmRequired(GET_TEXT_F(MSG_FILAMENT_CHANGE_INIT)); break;
        case PAUSE_MESSAGE_UNLOAD:   onUserConfirmRequired(GET_TEXT_F(MSG_FILAMENT_CHANGE_UNLOAD)); break;
        case PAUSE_MESSAGE_WAITING:  onUserConfirmRequired(GET_TEXT_F(MSG_ADVANCED_PAUSE_WAITING)); break;
        case PAUSE_MESSAGE_INSERT:   onUserConfirmRequired(GET_TEXT_F(MSG_FILAMENT_CHANGE_INSERT)); break;
        case PAUSE_MESSAGE_LOAD:     onUserConfirmRequired(GET_TEXT_F(MSG_FILAMENT_CHANGE_LOAD)); break;
        case PAUSE_MESSAGE_PURGE:    onUserConfirmRequired(
                                       GET_TEXT_F(TERN(ADVANCED_PAUSE_CONTINUOUS_PURGE, MSG_FILAMENT_CHANGE_CONT_PURGE, MSG_FILAMENT_CHANGE_PURGE))
                                     );
                                     break;
        case PAUSE_MESSAGE_RESUME:   onUserConfirmRequired(GET_TEXT_F(MSG_FILAMENT_CHANGE_RESUME)); break;
        case PAUSE_MESSAGE_HEAT:     onUserConfirmRequired(GET_TEXT_F(MSG_FILAMENT_CHANGE_HEAT)); break;
        case PAUSE_MESSAGE_HEATING:  onUserConfirmRequired(GET_TEXT_F(MSG_FILAMENT_CHANGE_HEATING)); break;
        case PAUSE_MESSAGE_OPTION:   onUserConfirmRequired(GET_TEXT_F(MSG_FILAMENT_CHANGE_OPTION_HEADER)); break;
        case PAUSE_MESSAGE_STATUS:   break;
        default: break;
      }
    }

  #endif

  void printFile(const char *filename) {
    TERN(HAS_MEDIA, card.openAndPrintFile(filename), UNUSED(filename));
  }

  bool isPrintingFromMedia() { return card.isStillPrinting() || card.isPaused(); }
  bool isPrintingFromMediaPaused() { return card.isPaused(); }

  bool isPrinting() {
    return commandsInQueue() || isPrintingFromMedia() || marlin.printJobOngoing() || marlin.printingIsPaused();
  }

  bool isPrintingPaused() {
    return isPrinting() && (isPrintingFromMediaPaused() || print_job_timer.isPaused());
  }

  bool isOngoingPrintJob() {
    return isPrintingFromMedia() || marlin.printJobOngoing();
  }

  bool isMediaMounted()    { return card.isMounted(); }
  bool isMediaMountedSD()  { return card.isSDCardMounted(); }
  bool isMediaMountedUSB() { return card.isFlashDriveMounted(); }

  // Pause/Resume/Stop are implemented in MarlinUI
  void pausePrint()  { ui.pause_print(); }
  void resumePrint() { ui.resume_print(); }
  void stopPrint()   { ui.abort_print(); }

  // Simplest approach is to make an SRAM copy
  void onUserConfirmRequired(FSTR_P const fstr) {
    #ifdef __AVR__
      char msg[strlen_P(FTOP(fstr)) + 1];
      strcpy_P(msg, FTOP(fstr));
      onUserConfirmRequired(msg);
    #else
      onUserConfirmRequired(FTOP(fstr));
    #endif
  }

  void onStatusChanged_P(PGM_P const pstr) {
    #ifdef __AVR__
      char msg[strlen_P(pstr) + 1];
      strcpy_P(msg, pstr);
      onStatusChanged(msg);
    #else
      onStatusChanged(pstr);
    #endif
  }

  void onSurviveInKilled() {
    thermalManager.disable_all_heaters();
    flags.printer_killed = 0;
    marlin.setState(MF_RUNNING);
    //SERIAL_ECHOLNPGM("survived at: ", millis());
  }

  FileList::FileList() { refresh(); }

  void FileList::refresh() { }

  bool FileList::seek(const uint16_t pos, const bool skip_range_check) {
    #if HAS_MEDIA
      if (!skip_range_check && (pos + 1) > count()) return false;
      card.selectFileByIndexSorted(pos);
      return card.filename[0] != '\0';
    #else
      UNUSED(pos);
      UNUSED(skip_range_check);
      return false;
    #endif
  }

  const char* FileList::filename() {
    return TERN(HAS_MEDIA, card.longest_filename(), "");
  }

  const char* FileList::shortFilename() {
    return TERN(HAS_MEDIA, card.filename, "");
  }

  const char* FileList::longFilename() {
    return TERN(HAS_MEDIA, card.longFilename, "");
  }

  bool FileList::isDir() {
    return TERN0(HAS_MEDIA, card.flag.filenameIsDir);
  }

  uint16_t FileList::count() {
    return TERN0(HAS_MEDIA, card.get_num_items());
  }

  bool FileList::isAtRootDir() {
    return TERN1(HAS_MEDIA, card.flag.workDirIsRoot);
  }

  void FileList::upDir() {
    TERN_(HAS_MEDIA, card.cdup());
  }

  void FileList::changeDir(const char * const dirname) {
    TERN(HAS_MEDIA, card.cd(dirname), UNUSED(dirname));
  }

} // namespace ExtUI

//
// MarlinUI passthroughs to ExtUI
//
#if !HAS_DWIN_E3V2  // DWIN UIs define their own
  void MarlinUI::init_lcd() { ExtUI::onStartup(); }

  void MarlinUI::clear_lcd() {}
  void MarlinUI::clear_for_drawing() {}

  void MarlinUI::update() { ExtUI::onIdle(); }

  void MarlinUI::kill_screen(FSTR_P const error, FSTR_P const component) {
    using namespace ExtUI;
    if (!flags.printer_killed) {
      flags.printer_killed = true;
      onPrinterKilled(error, component);
    }
  }
#endif

#if ENABLED(ADVANCED_PAUSE_FEATURE)

  void MarlinUI::pause_show_message(
    const PauseMessage message,
    const PauseMode mode/*=PAUSE_MODE_SAME*/,
    const uint8_t extruder/*=motion.extruder*/
  ) {
    ExtUI::onPauseMode(message, mode, extruder);
  }

#endif

#endif // EXTENSIBLE_UI
