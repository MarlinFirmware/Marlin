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
// Configuration Menu
//

#include "../../inc/MarlinConfigPre.h"

#if HAS_MARLINUI_MENU

#include "menu_item.h"

#include "../../MarlinCore.h"
#include "../../gcode/queue.h"
#include "../../module/temperature.h"
#include "../../module/planner.h"

#if IS_KINEMATIC
  #include "../../module/motion.h"
  #if ENABLED(DELTA)
    #include "../../module/delta.h"
  #elif IS_SCARA
    #include "../../module/scara.h"
  #elif ENABLED(POLARGRAPH)
    #include "../../module/polargraph.h"
  #elif ENABLED(POLAR)
    #include "../../module/polar.h"
  #endif
#endif

#if ENABLED(LCD_ENDSTOP_TEST)
  #include "../../module/endstops.h"
#endif

#if HAS_FILAMENT_SENSOR
  #include "../../feature/runout.h"
#endif

#if ENABLED(FILAMENT_LOAD_DETECTION)
  #include "../../feature/filament_load_detect.h"
  #include "../../module/motion.h"
#endif

#if HAS_FANCHECK
  #include "../../feature/fancheck.h"
#endif

#if ENABLED(POWER_LOSS_RECOVERY)
  #include "../../feature/powerloss.h"
#endif

#if HAS_BED_PROBE
  #include "../../module/probe.h"
  #if ENABLED(BLTOUCH)
    #include "../../feature/bltouch.h"
  #endif
#endif

#if ENABLED(DELTA) && HAS_LEVELING
  #include "../../feature/bedlevel/bedlevel.h"
#endif

#if ENABLED(SOUND_MENU_ITEM)
  #include "../../libs/buzzer.h"
#endif

#if ENABLED(HOTEND_IDLE_TIMEOUT)
  #include "../../feature/hotend_idle.h"
#endif

#if HAS_VOLUMETRIC_EXTRUSION
  #include "../../gcode/parser.h"
#endif

#if ENABLED(SD_FIRMWARE_UPDATE)
  #include "../../module/settings.h"
#endif

#if ENABLED(PASSWORD_FEATURE)
  #include "../../feature/password/password.h"
#endif

#if HAS_LIN_ADVANCE_K || ENABLED(NONLINEAR_EXTRUSION)
  #include "../../module/stepper.h"
#endif

#if IS_KINEMATIC

  void menu_kinematics_settings() {
    const bool busy = marlin.printer_busy();
    #if ENABLED(DELTA)
      auto _recalc_delta = []{
        TERN_(HAS_LEVELING, reset_bed_level());
        recalc_delta_settings();
      };
    #endif

    START_MENU();
    BACK_ITEM(MSG_MOTION);

    if (!busy) {
      #if ANY(DELTA, IS_SCARA, POLARGRAPH, POLAR)
        EDIT_ITEM_FAST(float4, MSG_SEGMENTS_PER_SECOND, &segments_per_second, 100, 9999); // M665 S
      #endif
      #if ENABLED(DELTA)
        #if DISABLED(DELTA_CALIBRATION_MENU)
          EDIT_ITEM_FAST(float52sign, MSG_DELTA_HEIGHT, &delta_height, delta_height - 10, delta_height + 10, _recalc_delta);  // M665 H
          EDIT_ITEM_FAST(float52sign, MSG_DELTA_RADIUS, &delta_radius, delta_radius - 5, delta_radius + 5, _recalc_delta);    // M665 R
          EDIT_ITEM_FAST(float52sign, MSG_DELTA_DIAG_ROD, &delta_diagonal_rod, delta_diagonal_rod - 5, delta_diagonal_rod + 5, _recalc_delta); // M665 L
          EDIT_ITEM_FAST_N(float43, X_AXIS, MSG_DELTA_TOWER_ANGLE_TRIM_N, &delta_tower_angle_trim.a, -5, 5, _recalc_delta); // M665 X
          EDIT_ITEM_FAST_N(float43, Y_AXIS, MSG_DELTA_TOWER_ANGLE_TRIM_N, &delta_tower_angle_trim.b, -5, 5, _recalc_delta); // M665 Y
          EDIT_ITEM_FAST_N(float43, Z_AXIS, MSG_DELTA_TOWER_ANGLE_TRIM_N, &delta_tower_angle_trim.c, -5, 5, _recalc_delta); // M665 Z
        #endif
        EDIT_ITEM(float43, MSG_DELTA_ROD_TRIM_A, &delta_diagonal_rod_trim.a, -5, 5, _recalc_delta); // M665 A
        EDIT_ITEM(float43, MSG_DELTA_ROD_TRIM_B, &delta_diagonal_rod_trim.b, -5, 5, _recalc_delta); // M665 B
        EDIT_ITEM(float43, MSG_DELTA_ROD_TRIM_C, &delta_diagonal_rod_trim.c, -5, 5, _recalc_delta); // M665 C
      #elif IS_SCARA
        #if HAS_SCARA_OFFSET
          EDIT_ITEM_FAST(float43, MSG_SCARA_P_OFFSET, &motion.scara_home_offset.a, -180, 180); // M665 A/P/X
          EDIT_ITEM_FAST(float43, MSG_SCARA_T_OFFSET, &motion.scara_home_offset.b, -180, 180); // M665 B/T/Y
          EDIT_ITEM_FAST(float52sign, MSG_SCARA_Z_OFFSET, &motion.scara_home_offset.z, -10, 10); // M665 Z
        #endif
      #elif ENABLED(POLARGRAPH)
        EDIT_ITEM_FAST(float51sign, MSG_DRAW_MIN_X, &draw_area_min.x, X_MIN_POS, draw_area_max.x - 10); // M665 L
        EDIT_ITEM_FAST(float51sign, MSG_DRAW_MAX_X, &draw_area_max.x, draw_area_min.x + 10, X_MAX_POS); // M665 R
        EDIT_ITEM_FAST(float51sign, MSG_DRAW_MIN_Y, &draw_area_min.y, Y_MIN_POS, draw_area_max.y - 10); // M665 B
        EDIT_ITEM_FAST(float51sign, MSG_DRAW_MAX_Y, &draw_area_max.y, draw_area_min.y + 10, Y_MAX_POS); // M665 T
        EDIT_ITEM_FAST(float51sign, MSG_MAX_BELT_LEN, &polargraph_max_belt_len, 500, 2000); // M665 H
      #endif
    }

    END_MENU();
  }

#endif // IS_KINEMATIC

#if ANY(LCD_PROGRESS_BAR_TEST, LCD_ENDSTOP_TEST)
  #include "../lcdprint.h"
  #define HAS_DEBUG_MENU 1
#endif

//#define DEBUG_OUT 1
#include "../../core/debug_out.h"

#if ANY(DELTA_CALIBRATION_MENU, DELTA_AUTO_CALIBRATION)
  void menu_delta_calibrate();
#endif

#if ENABLED(LCD_PROGRESS_BAR_TEST)

  static void screen_progress_bar_test() {
    static int8_t bar_percent = 0;
    if (ui.use_click()) {
      ui.goto_previous_screen();
      TERN_(HAS_MARLINUI_HD44780, ui.set_custom_characters(CHARSET_MENU));
      return;
    }
    bar_percent += (int8_t)ui.encoderPosition;
    LIMIT(bar_percent, 0, 100);
    ui.encoderPosition = 0;
    MenuItem_static::draw(0, GET_TEXT_F(MSG_PROGRESS_BAR_TEST), SS_DEFAULT|SS_INVERT);
    lcd_put_int((LCD_WIDTH) / 2 - 2, LCD_HEIGHT - 2, bar_percent); lcd_put_lchar('%');
    lcd_moveto(0, LCD_HEIGHT - 1); ui.draw_progress_bar(bar_percent);
  }

  void _goto_progress_bar_test() {
    ui.goto_screen(screen_progress_bar_test);
    TERN_(HAS_MARLINUI_HD44780, ui.set_custom_characters(CHARSET_INFO));
  }

#endif // LCD_PROGRESS_BAR_TEST

#if ENABLED(LCD_ENDSTOP_TEST)

  #define __STOP_ITEM(F,S) PSTRING_ITEM_F_P(F, TEST(stops, S) ? PSTR(STR_ENDSTOP_HIT) : PSTR(STR_ENDSTOP_OPEN), SS_FULL);
  #define _STOP_ITEM(L,S) __STOP_ITEM(F(L), S)
  #if HAS_X2_STATE || HAS_Y2_STATE || HAS_Z2_STATE
    #define _S1_EXP_  ~,
    #define _S1_SP_(I) THIRD(I, " ", "")
    #define S1_SPACE(I) _S1_SP_(_CAT(_S1_EXP_,I))
  #else
    #define S1_SPACE(I)
  #endif
  #define STOP_ITEM(A,I,M,L) TERN(HAS_##A##I##_##M##_STATE, _STOP_ITEM, OMIT)(STRINGIFY(A) STRINGIFY(I) S1_SPACE(I) " " L, A##I##_##M)
  #define STOP_MINMAX(A,I) STOP_ITEM(A,I,MIN,"Min") STOP_ITEM(A,I,MAX,"Max")
  #define FIL_ITEM(N) PSTRING_ITEM_N_P(N-1, MSG_FILAMENT_EN, FILAMENT_IS_OUT(N) ? PSTR("out") : PSTR("PRESENT"), SS_FULL);

  static void screen_endstop_test() {
    if (ui.use_click()) {
      ui.goto_previous_screen();
      //endstops.enable_globally(false);
      return;
    }
    TemporaryGlobalEndstopsState temp(true);
    ui.defer_status_screen(true);
    const Endstops::endstop_mask_t stops = endstops.state();

    START_SCREEN();
    STATIC_ITEM_F(GET_TEXT_F(MSG_ENDSTOP_TEST), SS_DEFAULT|SS_INVERT);

    STOP_MINMAX(X,) STOP_MINMAX(X,2)
    STOP_MINMAX(Y,) STOP_MINMAX(Y,2)
    STOP_MINMAX(Z,) STOP_MINMAX(Z,2) STOP_MINMAX(Z,3) STOP_MINMAX(Z,4)
    STOP_MINMAX(I,) STOP_MINMAX(J,) STOP_MINMAX(K,)
    STOP_MINMAX(U,) STOP_MINMAX(V,) STOP_MINMAX(W,)

    #if HAS_BED_PROBE && !HAS_DELTA_SENSORLESS_PROBING
      __STOP_ITEM(GET_TEXT_F(MSG_Z_PROBE), Z_MIN_PROBE);
    #endif
    #if HAS_FILAMENT_SENSOR
      REPEAT_1(NUM_RUNOUT_SENSORS, FIL_ITEM)
    #endif

    END_SCREEN();
    ui.refresh(LCDVIEW_CALL_REDRAW_NEXT);
  }

#endif // LCD_ENDSTOP_TEST

#if HAS_DEBUG_MENU

  void menu_debug() {
    START_MENU();

    BACK_ITEM(MSG_SYSTEM);

    #if ENABLED(LCD_PROGRESS_BAR_TEST)
      SUBMENU(MSG_PROGRESS_BAR_TEST, _goto_progress_bar_test);
    #endif

    #if ENABLED(LCD_ENDSTOP_TEST)
      SUBMENU(MSG_ENDSTOP_TEST, screen_endstop_test);
    #endif

    END_MENU();
  }

#endif

#if HAS_MULTI_EXTRUDER

  #include "../../module/tool_change.h"

  void menu_tool_change() {
    START_MENU();
    BACK_ITEM(MSG_EXTRUDER);
    #if ENABLED(TOOLCHANGE_FILAMENT_SWAP)
      static constexpr float max_extrude = TERN(PREVENT_LENGTHY_EXTRUDE, EXTRUDE_MAXLENGTH, 500);
      #if ENABLED(TOOLCHANGE_PARK)
        EDIT_ITEM(bool, MSG_FILAMENT_PARK_ENABLED, &toolchange_settings.enable_park);
      #endif
      EDIT_ITEM(float3, MSG_FILAMENT_SWAP_LENGTH, &toolchange_settings.swap_length, 0, max_extrude);
      EDIT_ITEM(float41sign, MSG_FILAMENT_SWAP_EXTRA, &toolchange_settings.extra_resume, -10, 10);
      EDIT_ITEM_FAST(int4, MSG_SINGLENOZZLE_RETRACT_SPEED, &toolchange_settings.retract_speed, 10, 5400);
      EDIT_ITEM_FAST(int4, MSG_SINGLENOZZLE_UNRETRACT_SPEED, &toolchange_settings.unretract_speed, 10, 5400);
      EDIT_ITEM(float3, MSG_FILAMENT_PURGE_LENGTH, &toolchange_settings.extra_prime, 0, max_extrude);
      EDIT_ITEM_FAST(int4, MSG_SINGLENOZZLE_PRIME_SPEED, &toolchange_settings.prime_speed, 10, 5400);
      EDIT_ITEM_FAST(int4, MSG_SINGLENOZZLE_WIPE_RETRACT, &toolchange_settings.wipe_retract, 0, 100);
      EDIT_ITEM_FAST(uint8, MSG_SINGLENOZZLE_FAN_SPEED, &toolchange_settings.fan_speed, 0, 255);
      EDIT_ITEM_FAST(uint8, MSG_SINGLENOZZLE_FAN_TIME, &toolchange_settings.fan_time, 1, 30);
    #endif
    EDIT_ITEM(float3, MSG_TOOL_CHANGE_ZLIFT, &toolchange_settings.z_raise, 0, 10);
    END_MENU();
  }

  #if ENABLED(TOOLCHANGE_MIGRATION_FEATURE)

    #include "../../module/motion.h" // for motion.extruder
    #include "../../gcode/queue.h"

    void menu_toolchange_migration() {
      FSTR_P const msg_migrate = GET_TEXT_F(MSG_TOOL_MIGRATION_SWAP);

      START_MENU();
      BACK_ITEM(MSG_EXTRUDER);

      // Auto mode ON/OFF
      EDIT_ITEM(bool, MSG_TOOL_MIGRATION_AUTO, &migration.automode);
      EDIT_ITEM(uint8, MSG_TOOL_MIGRATION_END, &migration.last, 0, EXTRUDERS - 1);

      // Migrate to a chosen extruder
      EXTRUDER_LOOP() {
        if (e != motion.extruder) {
          ACTION_ITEM_N_F(e, msg_migrate, []{
            queue.inject(TS(F("M217 T"), int(MenuItemBase::itemIndex)));
          });
        }
      }
      END_MENU();
    }
  #endif

#endif // HAS_MULTI_EXTRUDER

#if HAS_HOTEND_OFFSET
  #include "../../module/motion.h"
  #include "../../gcode/queue.h"

  void menu_tool_offsets() {

    auto _recalc_offsets = []{
      if (motion.extruder && motion.all_axes_trusted()) {  // For the 2nd extruder re-home so the next tool-change gets the new offsets.
        queue.inject_P(G28_STR); // In future, we can babystep the 2nd extruder (if active), making homing unnecessary.
        motion.extruder = 0;
      }
    };

    START_MENU();
    BACK_ITEM(MSG_EXTRUDER);
    #if ENABLED(DUAL_X_CARRIAGE)
      EDIT_ITEM_FAST_N(float42_52, X_AXIS, MSG_HOTEND_OFFSET_N, &motion.hotend_offset[1].x, float(X2_HOME_POS - 25), float(X2_HOME_POS + 25), _recalc_offsets);
    #else
      EDIT_ITEM_FAST_N(float42_52, X_AXIS, MSG_HOTEND_OFFSET_N, &motion.hotend_offset[1].x, -99.0f, 99.0f, _recalc_offsets);
    #endif
    EDIT_ITEM_FAST_N(float42_52, Y_AXIS, MSG_HOTEND_OFFSET_N, &motion.hotend_offset[1].y, -99.0f, 99.0f, _recalc_offsets);
    EDIT_ITEM_FAST_N(float42_52, Z_AXIS, MSG_HOTEND_OFFSET_N, &motion.hotend_offset[1].z, -10.0f, 10.0f, _recalc_offsets);
    #if ENABLED(EEPROM_SETTINGS)
      ACTION_ITEM(MSG_STORE_EEPROM, ui.store_settings);
    #endif
    END_MENU();
  }
#endif

#if ENABLED(HOTEND_IDLE_TIMEOUT)

  void menu_hotend_idle() {
    hotend_idle_settings_t &c = hotend_idle.cfg;
    START_MENU();
    BACK_ITEM(MSG_BACK);

    if (c.timeout) GCODES_ITEM(MSG_HOTEND_IDLE_DISABLE, F("M87"));
    EDIT_ITEM(int3, MSG_TIMEOUT, &c.timeout, 0, 999);
    EDIT_ITEM(int3, MSG_TEMPERATURE, &c.trigger, 0, thermalManager.hotend_max_target(0));
    EDIT_ITEM(int3, MSG_HOTEND_IDLE_NOZZLE_TARGET, &c.nozzle_target, 0, thermalManager.hotend_max_target(0));
    #if HAS_HEATED_BED
      EDIT_ITEM(int3, MSG_HOTEND_IDLE_BED_TARGET, &c.bed_target, 0, BED_MAX_TARGET);
    #endif

    END_MENU();
  }

#endif

#if ENABLED(DUAL_X_CARRIAGE)

  void menu_idex() {
    const bool need_g28 = motion.axes_should_home(_BV(Y_AXIS)|_BV(Z_AXIS));

    START_MENU();
    BACK_ITEM(MSG_EXTRUDER);

    GCODES_ITEM(MSG_IDEX_MODE_AUTOPARK,  F("M605S1\nG28X\nG1X0"));
    GCODES_ITEM(MSG_IDEX_MODE_DUPLICATE, need_g28
      ? F("M605S1\nT0\nG28\nM605S2\nG28X\nG1X0")         // If Y or Z is not homed, do a full G28 first
      : F("M605S1\nT0\nM605S2\nG28X\nG1X0")
    );
    GCODES_ITEM(MSG_IDEX_MODE_MIRRORED_COPY, need_g28
      ? F("M605S1\nT0\nG28\nM605S2\nG28X\nG1X0\nM605S3") // If Y or Z is not homed, do a full G28 first
      : F("M605S1\nT0\nM605S2\nG28 X\nG1X0\nM605S3")
    );
    GCODES_ITEM(MSG_IDEX_MODE_FULL_CTRL, F("M605S0\nG28X"));

    EDIT_ITEM(float42_52, MSG_IDEX_DUPE_GAP, &motion.duplicate_extruder_x_offset, (X2_MIN_POS) - (X1_MIN_POS), (X_BED_SIZE) - 20);

    END_MENU();
  }

#endif

#if ENABLED(BLTOUCH)

  #if ENABLED(BLTOUCH_LCD_VOLTAGE_MENU)
    void bltouch_report() {
      FSTR_P const mode0 = F("OD"), mode1 = F("5V");
      DEBUG_ECHOLNPGM("BLTouch Mode: ", bltouch.od_5v_mode ? mode1 : mode0, " (Default ", TERN(BLTOUCH_SET_5V_MODE, mode1, mode0), ")");
      ui.set_status(MString<18>(F("BLTouch Mode: "), bltouch.od_5v_mode ? mode1 : mode0));
      ui.return_to_status();
    }
  #endif

  void menu_bltouch() {
    START_MENU();
    BACK_ITEM(MSG_PROBE);
    ACTION_ITEM(MSG_BLTOUCH_RESET, bltouch._reset);
    ACTION_ITEM(MSG_BLTOUCH_SELFTEST, bltouch._selftest);
    ACTION_ITEM(MSG_BLTOUCH_DEPLOY, bltouch._deploy);
    ACTION_ITEM(MSG_BLTOUCH_STOW, bltouch._stow);
    ACTION_ITEM(MSG_BLTOUCH_SW_MODE, bltouch._set_SW_mode);
    #if HAS_BLTOUCH_HS_MODE
      EDIT_ITEM(bool, MSG_BLTOUCH_SPEED_MODE, &bltouch.high_speed_mode);
    #endif
    #if ENABLED(BLTOUCH_LCD_VOLTAGE_MENU)
      CONFIRM_ITEM(MSG_BLTOUCH_5V_MODE, MSG_BLTOUCH_5V_MODE, MSG_BUTTON_CANCEL, bltouch._set_5V_mode, nullptr, GET_TEXT_F(MSG_BLTOUCH_MODE_CHANGE));
      CONFIRM_ITEM(MSG_BLTOUCH_OD_MODE, MSG_BLTOUCH_OD_MODE, MSG_BUTTON_CANCEL, bltouch._set_OD_mode, nullptr, GET_TEXT_F(MSG_BLTOUCH_MODE_CHANGE));
      ACTION_ITEM(MSG_BLTOUCH_MODE_STORE, bltouch._mode_store);
      CONFIRM_ITEM(MSG_BLTOUCH_MODE_STORE_5V, MSG_BLTOUCH_MODE_STORE_5V, MSG_BUTTON_CANCEL, bltouch.mode_conv_5V, nullptr, GET_TEXT_F(MSG_BLTOUCH_MODE_CHANGE));
      CONFIRM_ITEM(MSG_BLTOUCH_MODE_STORE_OD, MSG_BLTOUCH_MODE_STORE_OD, MSG_BUTTON_CANCEL, bltouch.mode_conv_OD, nullptr, GET_TEXT_F(MSG_BLTOUCH_MODE_CHANGE));
      ACTION_ITEM(MSG_BLTOUCH_MODE_ECHO, bltouch_report);
    #endif
    END_MENU();
  }

#endif

#if ENABLED(TOUCH_MI_PROBE)

  void menu_touchmi() {
    ui.defer_status_screen();
    START_MENU();
    BACK_ITEM(MSG_PROBE);
    GCODES_ITEM(MSG_TOUCHMI_INIT, F("M851 Z0\nG28\nG1 F200 Z0"));
    SUBMENU(MSG_BABYSTEP_PROBE_Z, lcd_babystep_zoffset);
    GCODES_ITEM(MSG_TOUCHMI_SAVE, F("M500\nG1 F200 Z10"));
    GCODES_ITEM(MSG_TOUCHMI_ZTEST, F("G28\nG1 F200 Z0"));
    END_MENU();
  }

#endif

#if ENABLED(CONTROLLER_FAN_MENU)

  #include "../../feature/controllerfan.h"

  void menu_controller_fan() {
    START_MENU();
    BACK_ITEM(MSG_TEMPERATURE);
    EDIT_ITEM_FAST(percent, MSG_CONTROLLER_FAN_IDLE_SPEED, &controllerFan.settings.idle_speed, CONTROLLERFAN_SPEED_MIN, 255);
    EDIT_ITEM(bool, MSG_CONTROLLER_FAN_AUTO_ON, &controllerFan.settings.auto_mode);
    if (controllerFan.settings.auto_mode) {
      EDIT_ITEM_FAST(percent, MSG_CONTROLLER_FAN_SPEED, &controllerFan.settings.active_speed, CONTROLLERFAN_SPEED_MIN, 255);
      EDIT_ITEM(uint16_4, MSG_CONTROLLER_FAN_DURATION, &controllerFan.settings.duration, 0, 4800);
    }
    END_MENU();
  }

#endif

#if ENABLED(FWRETRACT)

  #include "../../feature/fwretract.h"

  void menu_config_retract() {
    START_MENU();
    BACK_ITEM(MSG_EXTRUDER);
    #if ENABLED(FWRETRACT_AUTORETRACT)
      EDIT_ITEM(bool, MSG_AUTORETRACT, &fwretract.autoretract_enabled, fwretract.refresh_autoretract);
    #endif
    EDIT_ITEM(float52sign, MSG_CONTROL_RETRACT, &fwretract.settings.retract_length, 0, 100);
    #if HAS_MULTI_EXTRUDER
      EDIT_ITEM(float52sign, MSG_CONTROL_RETRACT_SWAP, &fwretract.settings.swap_retract_length, 0, 100);
    #endif
    EDIT_ITEM(float3, MSG_CONTROL_RETRACTF, &fwretract.settings.retract_feedrate_mm_s, 1, 999);
    EDIT_ITEM(float52sign, MSG_CONTROL_RETRACT_ZHOP, &fwretract.settings.retract_zraise, 0, 999);
    EDIT_ITEM(float52sign, MSG_CONTROL_RETRACT_RECOVER, &fwretract.settings.retract_recover_extra, -100, 100);
    #if HAS_MULTI_EXTRUDER
      EDIT_ITEM(float52sign, MSG_CONTROL_RETRACT_RECOVER_SWAP, &fwretract.settings.swap_retract_recover_extra, -100, 100);
    #endif
    EDIT_ITEM(float3, MSG_CONTROL_RETRACT_RECOVERF, &fwretract.settings.retract_recover_feedrate_mm_s, 1, 999);
    #if HAS_MULTI_EXTRUDER
      EDIT_ITEM(float3, MSG_CONTROL_RETRACT_RECOVER_SWAPF, &fwretract.settings.swap_retract_recover_feedrate_mm_s, 1, 999);
    #endif
    END_MENU();
  }

#endif // FWRETRACT

#if ENABLED(EDITABLE_HOMING_FEEDRATE)

  #include "../../module/motion.h"
  #include "../../module/planner.h"
  #include "../../gcode/parser.h"

  // Edit homing feedrates in inches- or degrees- or mm-per-minute
  void menu_homing_feedrate() {
    START_MENU();
    BACK_ITEM(MSG_MOTION);

    #if ENABLED(MENUS_ALLOW_INCH_UNITS)
      #define _EDIT_HOMING_FR(A) do{ \
        const float minfr = MMS_TO_MMM(planner.settings.min_feedrate_mm_s), \
                    maxfr = MMS_TO_MMM(planner.settings.max_feedrate_mm_s[_AXIS(A)]); \
        editable.decimal = A##_AXIS_UNIT(motion.homing_feedrate_mm_m.A); \
        EDIT_ITEM_FAST_N(float5, _AXIS(A), MSG_HOMING_FEEDRATE_N, &editable.decimal, \
          A##_AXIS_UNIT(minfr), A##_AXIS_UNIT(maxfr), []{ \
          motion.homing_feedrate_mm_m.A = parser.axis_value_to_mm(_AXIS(A), editable.decimal); \
        }); \
      }while(0);
    #else
      #define _EDIT_HOMING_FR(A) \
        EDIT_ITEM_FAST_N(float5, _AXIS(A), MSG_HOMING_FEEDRATE_N, &motion.homing_feedrate_mm_m.A, MMS_TO_MMM(planner.settings.min_feedrate_mm_s), MMS_TO_MMM(planner.settings.max_feedrate_mm_s[_AXIS(A)]));
    #endif

    MAIN_AXIS_MAP(_EDIT_HOMING_FR);

    END_MENU();
  }

#endif // EDITABLE_HOMING_FEEDRATE

#if HAS_PREHEAT && DISABLED(SLIM_LCD_MENUS)

  void _menu_configuration_preheat_settings() {
    #define _MIN_ITEM(N) HEATER_##N##_MINTEMP,
    #define _MAX_ITEM(N) thermalManager.hotend_max_target(0),
    #define MINTARGET_ALL _MIN(REPEAT(HOTENDS, _MIN_ITEM) 999)
    #define MAXTARGET_ALL _MAX(REPEAT(HOTENDS, _MAX_ITEM) 0)
    const uint8_t m = MenuItemBase::itemIndex;
    START_MENU();
    STATIC_ITEM_F(ui.get_preheat_label(m), SS_DEFAULT|SS_INVERT);
    BACK_ITEM(MSG_TEMPERATURE);
    #if HAS_FAN
      editable.uint8 = uint8_t(ui.material_preset[m].fan_speed);
      EDIT_ITEM_N(percent, m, MSG_FAN_SPEED, &editable.uint8, 0, 255, []{ ui.material_preset[MenuItemBase::itemIndex].fan_speed = editable.uint8; });
    #endif
    #if HAS_TEMP_HOTEND
      EDIT_ITEM(int3, MSG_NOZZLE, &ui.material_preset[m].hotend_temp, MINTARGET_ALL, MAXTARGET_ALL);
    #endif
    #if HAS_HEATED_BED
      EDIT_ITEM(int3, MSG_BED, &ui.material_preset[m].bed_temp, BED_MINTEMP, BED_MAX_TARGET);
    #endif
    #if HAS_HEATED_CHAMBER
      EDIT_ITEM(int3, MSG_CHAMBER, &ui.material_preset[m].chamber_temp, CHAMBER_MINTEMP, CHAMBER_MAX_TARGET);
    #endif
    #if ENABLED(EEPROM_SETTINGS)
      ACTION_ITEM(MSG_STORE_EEPROM, ui.store_settings);
    #endif
    END_MENU();
  }

#endif // HAS_PREHEAT && !SLIM_LCD_MENUS

#if ENABLED(CUSTOM_MENU_CONFIG)

  void custom_menus_configuration() {
    START_MENU();
    BACK_ITEM(MSG_MAIN_MENU);

    #define HAS_CUSTOM_ITEM_CONF(N) (defined(CONFIG_MENU_ITEM_##N##_DESC) && defined(CONFIG_MENU_ITEM_##N##_GCODE))

    #ifdef CUSTOM_MENU_CONFIG_SCRIPT_DONE
      #define _DONE_SCRIPT "\n" CUSTOM_MENU_CONFIG_SCRIPT_DONE
    #else
      #define _DONE_SCRIPT ""
    #endif
    #define GCODE_LAMBDA_CONF(N) []{ _lcd_custom_menu_gcode<ENABLED(CONFIG_MENU_ITEM_##N##_IMMEDIATE)>(F(CONFIG_MENU_ITEM_##N##_GCODE _DONE_SCRIPT), false); }
    #define _CUSTOM_ITEM_CONF(N) ACTION_ITEM_F(F(CONFIG_MENU_ITEM_##N##_DESC), GCODE_LAMBDA_CONF(N));
    #define _CUSTOM_ITEM_CONF_CONFIRM(N)            \
      SUBMENU_F(F(CONFIG_MENU_ITEM_##N##_DESC), []{ \
          MenuItem_confirm::confirm_screen(         \
            GCODE_LAMBDA_CONF(N), nullptr,          \
            F(CONFIG_MENU_ITEM_##N##_DESC "?")      \
          );                                        \
        })

    #define CUSTOM_ITEM_CONF(N) do{ \
      constexpr char c = CONFIG_MENU_ITEM_##N##_GCODE[strlen(CONFIG_MENU_ITEM_##N##_GCODE) - 1]; \
      static_assert(c != '\n' && c != '\r', "CONFIG_MENU_ITEM_" STRINGIFY(N) "_GCODE cannot have a newline at the end. Please remove it."); \
      if (ENABLED(CONFIG_MENU_ITEM_##N##_CONFIRM)) \
        _CUSTOM_ITEM_CONF_CONFIRM(N); \
      else \
        _CUSTOM_ITEM_CONF(N); \
    }while(0)

    #if HAS_CUSTOM_ITEM_CONF(1)
      CUSTOM_ITEM_CONF(1);
    #endif
    #if HAS_CUSTOM_ITEM_CONF(2)
      CUSTOM_ITEM_CONF(2);
    #endif
    #if HAS_CUSTOM_ITEM_CONF(3)
      CUSTOM_ITEM_CONF(3);
    #endif
    #if HAS_CUSTOM_ITEM_CONF(4)
      CUSTOM_ITEM_CONF(4);
    #endif
    #if HAS_CUSTOM_ITEM_CONF(5)
      CUSTOM_ITEM_CONF(5);
    #endif
    #if HAS_CUSTOM_ITEM_CONF(6)
      CUSTOM_ITEM_CONF(6);
    #endif
    #if HAS_CUSTOM_ITEM_CONF(7)
      CUSTOM_ITEM_CONF(7);
    #endif
    #if HAS_CUSTOM_ITEM_CONF(8)
      CUSTOM_ITEM_CONF(8);
    #endif
    #if HAS_CUSTOM_ITEM_CONF(9)
      CUSTOM_ITEM_CONF(9);
    #endif
    #if HAS_CUSTOM_ITEM_CONF(10)
      CUSTOM_ITEM_CONF(10);
    #endif
    #if HAS_CUSTOM_ITEM_CONF(11)
      CUSTOM_ITEM_CONF(11);
    #endif
    #if HAS_CUSTOM_ITEM_CONF(12)
      CUSTOM_ITEM_CONF(12);
    #endif
    #if HAS_CUSTOM_ITEM_CONF(13)
      CUSTOM_ITEM_CONF(13);
    #endif
    #if HAS_CUSTOM_ITEM_CONF(14)
      CUSTOM_ITEM_CONF(14);
    #endif
    #if HAS_CUSTOM_ITEM_CONF(15)
      CUSTOM_ITEM_CONF(15);
    #endif
    #if HAS_CUSTOM_ITEM_CONF(16)
      CUSTOM_ITEM_CONF(16);
    #endif
    #if HAS_CUSTOM_ITEM_CONF(17)
      CUSTOM_ITEM_CONF(17);
    #endif
    #if HAS_CUSTOM_ITEM_CONF(18)
      CUSTOM_ITEM_CONF(18);
    #endif
    #if HAS_CUSTOM_ITEM_CONF(19)
      CUSTOM_ITEM_CONF(19);
    #endif
    #if HAS_CUSTOM_ITEM_CONF(20)
      CUSTOM_ITEM_CONF(20);
    #endif
    #if HAS_CUSTOM_ITEM_CONF(21)
      CUSTOM_ITEM_CONF(21);
    #endif
    #if HAS_CUSTOM_ITEM_CONF(22)
      CUSTOM_ITEM_CONF(22);
    #endif
    #if HAS_CUSTOM_ITEM_CONF(23)
      CUSTOM_ITEM_CONF(23);
    #endif
    #if HAS_CUSTOM_ITEM_CONF(24)
      CUSTOM_ITEM_CONF(24);
    #endif
    #if HAS_CUSTOM_ITEM_CONF(25)
      CUSTOM_ITEM_CONF(25);
    #endif
    END_MENU();
  }

#endif // CUSTOM_MENU_CONFIG

//
// Configuration categories
//

#if NONE(SLIM_LCD_MENUS) || ANY(EDITABLE_STEPS_PER_UNIT, BACKLASH_GCODE, HAS_MOTOR_CURRENT_DAC, HAS_MOTOR_CURRENT_PWM, HAS_TRINAMIC_CONFIG, EDITABLE_HOMING_FEEDRATE, SD_ABORT_ON_ENDSTOP_HIT, IS_KINEMATIC)
  #define HAS_CONFIG_MOTION 1
#endif
#if (HAS_PREHEAT && DISABLED(SLIM_LCD_MENUS)) || HAS_MENU_HEATER_TUNING || HAS_FANCHECK || ANY(HOTEND_IDLE_TIMEOUT, CONTROLLER_FAN_MENU)
  #define HAS_CONFIG_TEMPERATURE 1
#endif
#if HAS_MULTI_EXTRUDER || HAS_HOTEND_OFFSET || HAS_LIN_ADVANCE_K || ANY(DUAL_X_CARRIAGE, FWRETRACT, NONLINEAR_EXTRUSION)
  #define HAS_CONFIG_EXTRUDER 1
#endif
#if HAS_FILAMENT_SENSOR || HAS_VOLUMETRIC_EXTRUSION || HAS_FILAMENT_RUNOUT_DISTANCE || ANY(CONFIGURE_FILAMENT_CHANGE, FILAMENT_SWITCH_AND_MOTION, FILAMENT_LOAD_DETECTION)
  #define HAS_CONFIG_FILAMENT 1
#endif
#if ANY(BLTOUCH, TOUCH_MI_PROBE, DELTA_CALIBRATION_MENU, DELTA_AUTO_CALIBRATION)
  #define HAS_CONFIG_PROBE 1
#endif
#if HAS_LCD_BRIGHTNESS || (HAS_LCD_CONTRAST && LCD_CONTRAST_MIN < LCD_CONTRAST_MAX) || (ENABLED(EDITABLE_DISPLAY_TIMEOUT) && (HAS_BACKLIGHT_TIMEOUT || HAS_DISPLAY_SLEEP)) || ENABLED(SOUND_MENU_ITEM)
  #define HAS_CONFIG_DISPLAY 1
#endif
#if HAS_DEBUG_MENU || ANY(POWER_LOSS_RECOVERY, PASSWORD_FEATURE, SD_FIRMWARE_UPDATE, EXPORT_ACTIVE_SETTINGS)
  #define HAS_CONFIG_SYSTEM 1
#endif

#if HAS_CONFIG_MOTION

  void menu_config_motion() {
    #if ENABLED(EDITABLE_STEPS_PER_UNIT)
      const bool busy = marlin.printer_busy();
    #endif

    START_MENU();
    BACK_ITEM(MSG_CONFIGURATION);

    #if HAS_HOME_OFFSET && DISABLED(SLIM_LCD_MENUS)
      // M428 - Set Home Offsets
      ACTION_ITEM(MSG_SET_HOME_OFFSETS, []{ queue.inject(F("M428")); ui.return_to_status(); });
    #endif

    #if ENABLED(EDITABLE_HOMING_FEEDRATE)
      SUBMENU(MSG_HOMING_FEEDRATE, menu_homing_feedrate);
    #endif

    #if DISABLED(SLIM_LCD_MENUS)
      // M203 / M205 - Feedrate items
      SUBMENU(MSG_MAX_SPEED, menu_advanced_velocity);

      // M201 - Acceleration items
      SUBMENU(MSG_ACCELERATION, menu_advanced_acceleration);

      // M593 - Acceleration items
      #if ENABLED(SHAPING_MENU)
        SUBMENU(MSG_INPUT_SHAPING, menu_advanced_input_shaping);
      #endif

      #if ENABLED(CLASSIC_JERK)
        // M205 - Max Jerk
        SUBMENU(MSG_JERK, menu_advanced_jerk);
      #elif HAS_JUNCTION_DEVIATION
        EDIT_ITEM(float43, MSG_JUNCTION_DEVIATION, &planner.junction_deviation_mm, 0.001f, 0.3f
          OPTARG(HAS_LINEAR_E_JERK, planner.recalculate_max_e_jerk)
        );
      #endif
    #endif // !SLIM_LCD_MENUS

    // M92 - Steps Per mm
    #if ENABLED(EDITABLE_STEPS_PER_UNIT)
      if (!busy) SUBMENU(MSG_STEPS_PER_MM, menu_advanced_steps_per_mm);
    #endif

    #if ENABLED(BACKLASH_GCODE)
      SUBMENU(MSG_BACKLASH, menu_backlash);
    #endif

    #if HAS_MOTOR_CURRENT_DAC
      SUBMENU(MSG_DRIVE_STRENGTH, menu_dac);
    #endif
    #if HAS_MOTOR_CURRENT_PWM
      SUBMENU(MSG_DRIVE_STRENGTH, menu_pwm);
    #endif

    #if HAS_TRINAMIC_CONFIG
      SUBMENU(MSG_TMC_DRIVERS, menu_tmc);
    #endif

    // M540 S - Abort on endstop hit when SD printing
    #if ENABLED(SD_ABORT_ON_ENDSTOP_HIT)
      EDIT_ITEM(bool, MSG_ENDSTOP_ABORT, &planner.abort_on_endstop_hit);
    #endif

    #if IS_KINEMATIC
      SUBMENU(MSG_KINEMATICS_SETTINGS, menu_kinematics_settings);
    #endif

    END_MENU();
  }

#endif // HAS_CONFIG_MOTION

#if HAS_CONFIG_TEMPERATURE

  void menu_config_temperature() {
    START_MENU();
    BACK_ITEM(MSG_CONFIGURATION);

    // Preheat configurations
    #if HAS_PREHEAT && DISABLED(SLIM_LCD_MENUS)
      for (uint8_t m = 0; m < PREHEAT_COUNT; ++m)
        SUBMENU_N_f(m, ui.get_preheat_label(m), MSG_PREHEAT_M_SETTINGS, _menu_configuration_preheat_settings);
    #endif

    #if ENABLED(HOTEND_IDLE_TIMEOUT)
      SUBMENU(MSG_HOTEND_IDLE_TIMEOUT, menu_hotend_idle);
    #endif

    // PID / MPC and Autotemp
    #if HAS_MENU_HEATER_TUNING
      SUBMENU(MSG_HEATER_TUNING, menu_advanced_temperature);
    #endif

    #if ENABLED(CONTROLLER_FAN_MENU)
      SUBMENU(MSG_CONTROLLER_FAN, menu_controller_fan);
    #endif

    #if HAS_FANCHECK
      EDIT_ITEM(bool, MSG_FANCHECK, &fan_check.enabled);
    #endif

    END_MENU();
  }

#endif // HAS_CONFIG_TEMPERATURE

#if HAS_CONFIG_EXTRUDER

  void menu_config_extruder() {
    #if HAS_HOTEND_OFFSET || ENABLED(DUAL_X_CARRIAGE)
      const bool busy = marlin.printer_busy();
    #endif

    START_MENU();
    BACK_ITEM(MSG_CONFIGURATION);

    #if HAS_MULTI_EXTRUDER
      SUBMENU(MSG_TOOL_CHANGE, menu_tool_change);
      #if ENABLED(TOOLCHANGE_MIGRATION_FEATURE)
        SUBMENU(MSG_TOOL_MIGRATION, menu_toolchange_migration);
      #endif
    #endif

    #if HAS_HOTEND_OFFSET
      if (!busy) SUBMENU(MSG_OFFSETS_MENU, menu_tool_offsets);
    #endif

    #if ENABLED(DUAL_X_CARRIAGE)
      if (!busy) SUBMENU(MSG_IDEX_MENU, menu_idex);
    #endif

    #if ENABLED(FWRETRACT)
      SUBMENU(MSG_RETRACT, menu_config_retract);
    #endif

    #if HAS_LIN_ADVANCE_K
      #if DISABLED(DISTINCT_E_FACTORS)
        editable.decimal = planner.get_advance_k();
        EDIT_ITEM(float42_52, MSG_ADVANCE_K, &editable.decimal, 0.0f, 10.0f, []{ planner.set_advance_k(editable.decimal); });
      #else
        EXTRUDER_LOOP() {
          editable.decimal = planner.get_advance_k(e);
          EDIT_ITEM_N(float42_52, e, MSG_ADVANCE_K_E, &editable.decimal, 0.0f, 10.0f, []{ planner.set_advance_k(editable.decimal, MenuItemBase::itemIndex); });
        }
      #endif
      #if ENABLED(SMOOTH_LIN_ADVANCE)
        #if DISABLED(DISTINCT_E_FACTORS)
          editable.decimal = stepper.get_advance_tau();
          EDIT_ITEM(float54, MSG_ADVANCE_TAU, &editable.decimal, 0.0f, 0.5f, []{ stepper.set_advance_tau(editable.decimal); });
        #else
          EXTRUDER_LOOP() {
            editable.decimal = stepper.get_advance_tau(e);
            EDIT_ITEM_N(float54, e, MSG_ADVANCE_TAU_E, &editable.decimal, 0.0f, 0.5f, []{ stepper.set_advance_tau(editable.decimal, MenuItemBase::itemIndex); });
          }
        #endif
      #endif
    #endif // HAS_LIN_ADVANCE_K

    #if ENABLED(NONLINEAR_EXTRUSION)
      EDIT_ITEM(bool, MSG_NLE_ON, &stepper.nle.settings.enabled);
      EDIT_ITEM_FAST(float54, MSG_NLE_A, &stepper.nle.settings.coeff.A, 0.0f, 1.0f);  // Quadratic coefficient
      EDIT_ITEM_FAST(float54, MSG_NLE_B, &stepper.nle.settings.coeff.B, 0.0f, 1.0f);  // Linear coefficient
      EDIT_ITEM_FAST(float32, MSG_NLE_C, &stepper.nle.settings.coeff.C, 0.0f, 1.0f);  // Constant coefficient
    #endif

    END_MENU();
  }

#endif // HAS_CONFIG_EXTRUDER

#if ENABLED(FILAMENT_LOAD_DETECTION)

  // M877 - Filament load detection settings for one extruder
  template <uint8_t E>
  void menu_load_detect() {
    load_detect_settings_t &s = load_detect.settings[E];

    START_MENU();
    BACK_ITEM(MSG_FILAMENT);

    if (!marlin.printer_busy() && !thermalManager.targetTooColdToExtrude(E))
      ACTION_ITEM(MSG_LOAD_DETECT_RUN, []{ queue.inject(TS(F("M877 E"), int(E))); ui.return_to_status(); });

    EDIT_ITEM_FAST(uint16_4, MSG_LOAD_DETECT_CURRENT, &s.current, load_detect.current_min, load_detect.current_max);
    EDIT_ITEM_FAST(uint16_3, MSG_LOAD_DETECT_THRESHOLD, &s.threshold, 0, load_detect.threshold_max);
    EDIT_ITEM_FAST(uint16_4, MSG_LOAD_DETECT_SPEED, &s.feedrate, load_detect.feedrate_min, load_detect.feedrate_max);
    EDIT_ITEM_FAST(float4, MSG_LOAD_DETECT_LENGTH, &s.max_length, load_detect.length_min, load_detect.length_max);
    EDIT_ITEM(float31, MSG_LOAD_DETECT_STEP, &s.step_size, load_detect.step_min, load_detect.step_max);
    EDIT_ITEM_FAST(uint16_3, MSG_LOAD_DETECT_INTERVAL, &s.interval, load_detect.interval_min, load_detect.interval_max);
    EDIT_ITEM(uint8, MSG_LOAD_DETECT_IGNORE, &s.startup_samples, 0, 255);
    EDIT_ITEM(uint8, MSG_LOAD_DETECT_SAMPLES, &s.samples, 1, load_detect.samples_max);

    END_MENU();
  }

#endif // FILAMENT_LOAD_DETECTION

#if HAS_CONFIG_FILAMENT

  void menu_config_filament() {
    START_MENU();
    BACK_ITEM(MSG_CONFIGURATION);

    #if HAS_FILAMENT_SENSOR
      EDIT_ITEM(bool, MSG_RUNOUT_SENSOR, &runout.enabled, runout.reset);
    #endif

    #if ENABLED(FILAMENT_LOAD_DETECTION)
      #if EXTRUDERS == 1
        if (load_detect.available(0)) SUBMENU(MSG_LOAD_DETECT, menu_load_detect<0>);
      #else
        #define _LOAD_DETECT_ITEM(N) if (load_detect.available(N)) SUBMENU_N(N, MSG_LOAD_DETECT_E, menu_load_detect<N>);
        REPEAT(EXTRUDERS, _LOAD_DETECT_ITEM)
        #undef _LOAD_DETECT_ITEM
      #endif
    #endif

    #if HAS_VOLUMETRIC_EXTRUSION
      EDIT_ITEM(bool, MSG_VOLUMETRIC_ENABLED, &parser.volumetric_enabled, planner.calculate_volumetric_multipliers);

      #if ENABLED(VOLUMETRIC_EXTRUDER_LIMIT)
        EDIT_ITEM_FAST(float42_52, MSG_VOLUMETRIC_LIMIT, &planner.volumetric_extruder_limit[motion.extruder], 0.0f, float(VOLUMETRIC_EXTRUDER_LIMIT_MAX), planner.calculate_volumetric_extruder_limits);
        #if HAS_MULTI_EXTRUDER
          EXTRUDER_LOOP()
            EDIT_ITEM_FAST_N(float42_52, e, MSG_VOLUMETRIC_LIMIT_E, &planner.volumetric_extruder_limit[e], 0.0f, float(VOLUMETRIC_EXTRUDER_LIMIT_MAX), planner.calculate_volumetric_extruder_limits);
        #endif
      #endif

      if (parser.volumetric_enabled) {
        EDIT_ITEM_FAST(float43, MSG_FILAMENT_DIAM, &planner.filament_size[motion.extruder], 1.5f, 3.25f, planner.calculate_volumetric_multipliers);
        #if HAS_MULTI_EXTRUDER
          EXTRUDER_LOOP()
            EDIT_ITEM_FAST_N(float43, e, MSG_FILAMENT_DIAM_E, &planner.filament_size[e], 1.5f, 3.25f, planner.calculate_volumetric_multipliers);
        #endif
      }
    #endif // HAS_VOLUMETRIC_EXTRUSION

    #if ENABLED(CONFIGURE_FILAMENT_CHANGE)
      constexpr float extrude_maxlength = TERN(PREVENT_LENGTHY_EXTRUDE, EXTRUDE_MAXLENGTH, 999);

      EDIT_ITEM_FAST(float4, MSG_FILAMENT_UNLOAD, &fc_settings[motion.extruder].unload_length, 0, extrude_maxlength);
      #if HAS_MULTI_EXTRUDER
        EXTRUDER_LOOP()
          EDIT_ITEM_FAST_N(float4, e, MSG_FILAMENTUNLOAD_E, &fc_settings[e].unload_length, 0, extrude_maxlength);
      #endif

      EDIT_ITEM_FAST(float4, MSG_FILAMENT_LOAD, &fc_settings[motion.extruder].load_length, 0, extrude_maxlength);
      #if HAS_MULTI_EXTRUDER
        EXTRUDER_LOOP()
          EDIT_ITEM_FAST_N(float4, e, MSG_FILAMENTLOAD_E, &fc_settings[e].load_length, 0, extrude_maxlength);
      #endif
    #endif

    #if HAS_FILAMENT_RUNOUT_DISTANCE
      editable.decimal = runout.runout_distance();
      auto set_runout_distance = []{ runout.set_runout_distance(editable.decimal); };
      EDIT_ITEM_FAST(float3, MSG_RUNOUT_DISTANCE_MM, &editable.decimal, 1, 999, set_runout_distance, true);
    #endif
    #if ENABLED(FILAMENT_SWITCH_AND_MOTION)
      editable.decimal = runout.motion_distance();
      auto set_motion_distance = []{ runout.set_motion_distance(editable.decimal); };
      EDIT_ITEM_FAST(float31, MSG_MOTION_DISTANCE_MM, &editable.decimal, 0, 10, set_motion_distance, true);
    #endif

    END_MENU();
  }

#endif // HAS_CONFIG_FILAMENT

#if HAS_CONFIG_PROBE

  void menu_config_probe() {
    START_MENU();
    BACK_ITEM(MSG_CONFIGURATION);

    #if ANY(DELTA_CALIBRATION_MENU, DELTA_AUTO_CALIBRATION)
      SUBMENU(MSG_DELTA_CALIBRATE, menu_delta_calibrate);
    #endif

    #if ENABLED(BLTOUCH)
      SUBMENU(MSG_BLTOUCH, menu_bltouch);
    #endif

    #if ENABLED(TOUCH_MI_PROBE)
      SUBMENU(MSG_TOUCHMI_PROBE, menu_touchmi);
    #endif

    END_MENU();
  }

#endif // HAS_CONFIG_PROBE

#if HAS_CONFIG_DISPLAY

  void menu_config_display() {
    START_MENU();
    BACK_ITEM(MSG_CONFIGURATION);

    #if HAS_LCD_BRIGHTNESS
      EDIT_ITEM_FAST(uint8, MSG_BRIGHTNESS, &ui.brightness, LCD_BRIGHTNESS_MIN, LCD_BRIGHTNESS_MAX, ui.refresh_brightness, true);
    #endif
    #if HAS_LCD_CONTRAST && LCD_CONTRAST_MIN < LCD_CONTRAST_MAX
      EDIT_ITEM_FAST(uint8, MSG_CONTRAST, &ui.contrast, LCD_CONTRAST_MIN, LCD_CONTRAST_MAX, ui.refresh_contrast, true);
    #endif

    //
    // Set display backlight / sleep timeout
    //
    #if ENABLED(EDITABLE_DISPLAY_TIMEOUT)
      #if HAS_BACKLIGHT_TIMEOUT
        EDIT_ITEM(uint8, MSG_SCREEN_TIMEOUT, &ui.backlight_timeout_minutes, ui.backlight_timeout_min, ui.backlight_timeout_max, ui.refresh_backlight_timeout);
      #elif HAS_DISPLAY_SLEEP
        EDIT_ITEM(uint8, MSG_SCREEN_TIMEOUT, &ui.sleep_timeout_minutes, ui.sleep_timeout_min, ui.sleep_timeout_max, ui.refresh_screen_timeout);
      #endif
    #endif

    #if ENABLED(SOUND_MENU_ITEM)
      EDIT_ITEM(bool, MSG_SOUND, &ui.sound_on, []{ ui.chirp(); });
    #endif

    END_MENU();
  }

#endif // HAS_CONFIG_DISPLAY

#if HAS_CONFIG_SYSTEM

  void menu_config_system() {
    #if ENABLED(SD_FIRMWARE_UPDATE)
      bool sd_update_state = settings.sd_update_status();
    #endif

    START_MENU();
    BACK_ITEM(MSG_CONFIGURATION);

    #if ENABLED(POWER_LOSS_RECOVERY)
      EDIT_ITEM(bool, MSG_OUTAGE_RECOVERY, &recovery.enabled, recovery.changed);
      #if HAS_PLR_BED_THRESHOLD
        EDIT_ITEM(int3, MSG_RESUME_BED_TEMP, &recovery.bed_temp_threshold, 0, BED_MAX_TARGET);
      #endif
    #endif

    #if ENABLED(SD_FIRMWARE_UPDATE)
      EDIT_ITEM(bool, MSG_MEDIA_UPDATE, &sd_update_state, []{
        //
        // Toggle the SD Firmware Update state in EEPROM
        //
        const bool new_state = !settings.sd_update_status(),
                   didset = settings.set_sd_update_status(new_state);
        ui.completion_feedback(didset);
        ui.return_to_status();
        if (new_state) LCD_MESSAGE(MSG_RESET_PRINTER); else ui.reset_status();
      });
    #endif

    #if ENABLED(PASSWORD_FEATURE)
      SUBMENU(MSG_PASSWORD_SETTINGS, password.access_menu_password);
    #endif

    #if ENABLED(EXPORT_ACTIVE_SETTINGS)
      ACTION_ITEM(MSG_EXPORT_SETTINGS, ui.export_settings);
    #endif

    // Debug Menu when certain options are enabled
    #if HAS_DEBUG_MENU
      SUBMENU(MSG_DEBUG_MENU, menu_debug);
    #endif

    END_MENU();
  }

#endif // HAS_CONFIG_SYSTEM

void menu_configuration() {
  const bool busy = marlin.printer_busy();

  START_MENU();
  BACK_ITEM(MSG_MAIN_MENU);

  #if ENABLED(CUSTOM_MENU_CONFIG)
    if (TERN1(CUSTOM_MENU_CONFIG_ONLY_IDLE, !busy)) {
      #ifdef CUSTOM_MENU_CONFIG_TITLE
        SUBMENU_F(F(CUSTOM_MENU_CONFIG_TITLE), custom_menus_configuration);
      #else
        SUBMENU(MSG_CUSTOM_COMMANDS, custom_menus_configuration);
      #endif
    }
  #endif

  #if HAS_CONFIG_MOTION
    SUBMENU(MSG_MOTION, menu_config_motion);
  #endif
  #if HAS_CONFIG_TEMPERATURE
    SUBMENU(MSG_TEMPERATURE, menu_config_temperature);
  #endif
  #if HAS_CONFIG_EXTRUDER
    SUBMENU(MSG_EXTRUDER, menu_config_extruder);
  #endif
  #if HAS_CONFIG_FILAMENT
    SUBMENU(MSG_FILAMENT, menu_config_filament);
  #endif
  #if HAS_CONFIG_PROBE
    if (!busy) SUBMENU(MSG_PROBE, menu_config_probe);
  #endif
  #if HAS_CONFIG_DISPLAY
    SUBMENU(MSG_DISPLAY_AND_SOUND, menu_config_display);
  #endif
  #if HAS_CONFIG_SYSTEM
    SUBMENU(MSG_SYSTEM, menu_config_system);
  #endif

  #if ENABLED(EEPROM_SETTINGS)
    ACTION_ITEM(MSG_STORE_EEPROM, ui.store_settings);
    if (!busy) ACTION_ITEM(MSG_LOAD_EEPROM, ui.load_settings);
  #endif

  if (!busy)
    CONFIRM_ITEM(MSG_RESTORE_DEFAULTS,
      MSG_BUTTON_RESET, MSG_BUTTON_CANCEL,
      []{ ui.return_to_status(); ui.reset_settings(); }, nullptr,
      GET_TEXT_F(MSG_RESTORE_DEFAULTS), (const char *)nullptr, F("?")
    );

  #if ENABLED(EEPROM_SETTINGS) && DISABLED(SLIM_LCD_MENUS)
    if (!busy)
      CONFIRM_ITEM(MSG_INIT_EEPROM,
        MSG_BUTTON_INIT, MSG_BUTTON_CANCEL,
        ui.init_eeprom, nullptr,
        GET_TEXT_F(MSG_INIT_EEPROM), (const char *)nullptr, F("?")
      );
  #endif

  END_MENU();
}

#endif // HAS_MARLINUI_MENU
