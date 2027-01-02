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
// Motion Menu
//

#include "../../inc/MarlinConfigPre.h"

#if HAS_MARLINUI_MENU

#include "menu_item.h"
#include "menu_addon.h"

#include "../../module/motion.h"
#include "../../gcode/parser.h" // for inch support
#include "../../module/temperature.h"

#if ENABLED(STALLGUARD_TUNING_MENU)
  #include "../../gcode/queue.h"
  #include "../../MarlinCore.h"
#endif

#if ENABLED(DELTA)
  #include "../../module/delta.h"
#endif

// Always show configurable options regardless of FT Motion active
//#define FT_MOTION_NO_MENU_TOGGLE

constexpr bool has_large_area() {
  return TERN0(HAS_X_AXIS, (X_BED_SIZE) >= 1000) || TERN0(HAS_Y_AXIS, (Y_BED_SIZE) >= 1000) || TERN0(HAS_Z_AXIS, (Z_MAX_POS) >= 1000);
}

//
// "Motion" > "Move Axis" submenu
//

void lcd_move_axis(const AxisEnum axis) {
  if (ui.use_click()) return ui.goto_previous_screen_no_defer();
  if (ui.encoderPosition && !ui.manual_move.processing) {
    // Get motion limit from software endstops, if any
    float min, max;
    motion.soft_endstop.get_manual_axis_limits(axis, min, max);

    // Delta limits XY based on the current offset from center
    // This assumes the center is 0,0
    #if ENABLED(DELTA)
      if (axis != Z_AXIS) {
        max = SQRT(FLOAT_SQ(PRINTABLE_RADIUS) - sq(motion.position[Y_AXIS - axis])); // (Y_AXIS - axis) == the other axis
        min = -max;
      }
    #endif

    // Get the new position
    const float diff = float(int32_t(ui.encoderPosition)) * ui.manual_move.menu_scale;
    (void)ui.manual_move.apply_diff(axis, diff, min, max);
    ui.manual_move.soon(axis);
    ui.refresh(LCDVIEW_REDRAW_NOW);
  }
  ui.encoderPosition = 0;
  if (ui.should_draw()) {
    MenuEditItemBase::itemIndex = axis;
    const float pos = ui.manual_move.axis_value(axis);
    if (parser.using_inch_units() && !parser.axis_is_rotational(axis)) {
      const float imp_pos = parser.per_axis_value(axis, pos);
      MenuEditItemBase::draw_edit_screen(GET_TEXT_F(MSG_MOVE_N), ftostr63(imp_pos));
    }
    else
      MenuEditItemBase::draw_edit_screen(GET_TEXT_F(MSG_MOVE_N), ui.manual_move.menu_scale >= 0.1f ? (has_large_area() ? ftostr51sign(pos) : ftostr41sign(pos)) : ftostr63(pos));
  }
}

#if E_MANUAL

  static void lcd_move_e(TERN_(MULTI_E_MANUAL, const int8_t eindex=motion.extruder)) {
    if (ui.use_click()) return ui.goto_previous_screen_no_defer();
    if (ui.encoderPosition) {
      if (!ui.manual_move.processing) {
        const float diff = float(int32_t(ui.encoderPosition)) * ui.manual_move.menu_scale;
        TERN(IS_KINEMATIC, ui.manual_move.offset, motion.position.e) += diff;
        ui.manual_move.soon(E_AXIS OPTARG(MULTI_E_MANUAL, eindex));
        ui.refresh(LCDVIEW_REDRAW_NOW);
      }
      ui.encoderPosition = 0;
    }
    if (ui.should_draw()) {
      TERN_(MULTI_E_MANUAL, MenuItemBase::init(eindex));
      MenuEditItemBase::draw_edit_screen(
        GET_TEXT_F(TERN(MULTI_E_MANUAL, MSG_MOVE_EN, MSG_MOVE_E)),
        ftostr41sign(motion.position.e
          PLUS_TERN0(IS_KINEMATIC, ui.manual_move.offset)
          MINUS_TERN0(MANUAL_E_MOVES_RELATIVE, ui.manual_move.e_origin)
        )
      );
    } // should_draw
  }

#endif // E_MANUAL

#if ANY(PROBE_OFFSET_WIZARD, X_AXIS_TWIST_COMPENSATION)

  void _goto_manual_move_z(const float scale) {
    ui.manual_move.menu_scale = scale;
    ui.goto_screen([]{ lcd_move_axis(Z_AXIS); });
  }

#endif

//
// "Motion" > "Move Xmm" > "Move XYZ" submenu
//

#ifndef FINE_MANUAL_MOVE
  #define FINE_MANUAL_MOVE 0.025
#endif

void _goto_manual_move(const float scale) {
  ui.defer_status_screen();
  ui.manual_move.menu_scale = scale;
  ui.goto_screen(ui.manual_move.screen_ptr);
  thermalManager.set_menu_cold_override(true);
}

void _menu_move_distance(const AxisEnum axis, const screenFunc_t func, const int8_t eindex=motion.extruder) {
  ui.manual_move.screen_ptr = func;

  #if TFT_COLOR_TOUCH
    // The Move screen has buttons for the distances instead of a submenu
    ui.manual_move.step_count = 0;
    #define __MOVE_SUB(L,T,D) if (motion.rotational[axis] || _LINEAR_LIMIT(D)) ui.manual_move.add_step(D, T)
  #else
    START_MENU();
    if (LCD_HEIGHT >= 4) {
      if (axis < NUM_AXES)
        STATIC_ITEM_N(axis, MSG_MOVE_N, SS_DEFAULT|SS_INVERT);
      else {
        TERN_(MANUAL_E_MOVES_RELATIVE, ui.manual_move.e_origin = motion.position.e);
        STATIC_ITEM_N(eindex, MSG_MOVE_EN, SS_DEFAULT|SS_INVERT);
      }
    }

    BACK_ITEM(MSG_MOVE_AXIS);
    #define __MOVE_SUB(L,T,D) if (motion.rotational[axis] || _LINEAR_LIMIT(D)) SUBMENU_S(F(T), L, []{ _goto_manual_move(D); })
  #endif

  #if NUM_AXES
    #define __LINEAR_LIMIT(D) ((D) < motion.max_axis_length(axis) / 2 + 1)
  #else
    #define __LINEAR_LIMIT(D) true
  #endif
  #if HAS_EXTRUDERS
    #ifndef EXTRUDE_MAXLENGTH
      #define EXTRUDE_MAXLENGTH 50
    #endif
    #define _LINEAR_LIMIT(D) ((axis < E_AXIS) ? __LINEAR_LIMIT(D) : ((D) < (EXTRUDE_MAXLENGTH) / 2 + 1))
  #else
    #define _LINEAR_LIMIT __LINEAR_LIMIT
  #endif

  if (motion.rotational[axis]) {
    #ifdef MANUAL_MOVE_DISTANCE_DEG
      #define _MOVE_DEG(D) __MOVE_SUB(MSG_MOVE_N_DEG, STRINGIFY(D), D);
      MAP(_MOVE_DEG, MANUAL_MOVE_DISTANCE_DEG)
    #endif
  }
  else if (parser.using_inch_units()) {
    #ifdef MANUAL_MOVE_DISTANCE_IN
      #define _MOVE_IN(I) __MOVE_SUB(MSG_MOVE_N_IN, STRINGIFY(I), IN_TO_MM(I));
      MAP(_MOVE_IN, MANUAL_MOVE_DISTANCE_IN)
    #endif
  }
  else {
    #ifdef MANUAL_MOVE_DISTANCE_MM
      #define _MOVE_MM(M) __MOVE_SUB(MSG_MOVE_N_MM, STRINGIFY(M), M);
      MAP(_MOVE_MM, MANUAL_MOVE_DISTANCE_MM)
    #endif
    #if HAS_Z_AXIS
      if (axis == Z_AXIS && (FINE_MANUAL_MOVE) > 0.0f && (FINE_MANUAL_MOVE) < 0.1f) {
        #if TFT_COLOR_TOUCH
          ui.manual_move.add_step(float(FINE_MANUAL_MOVE), STRINGIFY(FINE_MANUAL_MOVE));
        #else
          SUBMENU_f(F(STRINGIFY(FINE_MANUAL_MOVE)), MSG_MOVE_N_MM, []{ _goto_manual_move(float(FINE_MANUAL_MOVE)); });
        #endif
      }
    #endif
  }

  #if TFT_COLOR_TOUCH
    #if ENABLED(MANUAL_E_MOVES_RELATIVE)
      if (axis == E_AXIS) ui.manual_move.e_origin = motion.position.e;
    #endif
    UNUSED(eindex);
    // Keep the last distance if it's offered for this axis. Otherwise start with the largest one up to 1 (mm, in, °).
    float scale = 0;
    for (uint8_t i = 0; i < ui.manual_move.step_count; ++i)
      if (ui.manual_move.step_sizes[i] == ui.manual_move.menu_scale) scale = ui.manual_move.menu_scale;
    if (!scale && ui.manual_move.step_count) {
      const float one = (!motion.rotational[axis] && parser.using_inch_units()) ? IN_TO_MM(1) : 1;
      uint8_t i = 0;
      while (i < ui.manual_move.step_count - 1 && ui.manual_move.step_sizes[i + 1] <= one) ++i;
      scale = ui.manual_move.step_sizes[i];
    }
    _goto_manual_move(scale ?: 1);
  #else
    END_MENU();
  #endif
}

#if E_MANUAL

  inline void _goto_menu_move_distance_e() {
    ui.goto_screen([]{ _menu_move_distance(E_AXIS, []{ lcd_move_e(); }); });
  }

  inline void _menu_move_distance_e_maybe() {
    if (thermalManager.tooColdToExtrude(motion.extruder)) {
      ui.goto_screen([]{
        MenuItem_confirm::select_screen(
          GET_TEXT_F(MSG_BUTTON_PROCEED), GET_TEXT_F(MSG_BACK),
          _goto_menu_move_distance_e, nullptr,
          GET_TEXT_F(MSG_HOTEND_TOO_COLD), (const char *)nullptr, F("!")
        );
      });
    }
    else
      _goto_menu_move_distance_e();
  }

#endif

void menu_move() {
  START_MENU();
  BACK_ITEM(MSG_MOTION);

  #if ALL(HAS_SOFTWARE_ENDSTOPS, SOFT_ENDSTOPS_MENU_ITEM)
    EDIT_ITEM(bool, MSG_LCD_SOFT_ENDSTOPS, &motion.soft_endstop._enabled);
  #endif

  // Move submenu for each axis
  if (NONE(IS_KINEMATIC, NO_MOTION_BEFORE_HOMING) || motion.all_axes_homed()) {
    if (TERN1(DELTA, motion.position.z <= delta_clip_start_height)) {
      #if HAS_X_AXIS
        SUBMENU_N(X_AXIS, MSG_MOVE_N, []{ _menu_move_distance(X_AXIS, []{ lcd_move_axis(X_AXIS); }); });
      #endif
      #if HAS_Y_AXIS
        SUBMENU_N(Y_AXIS, MSG_MOVE_N, []{ _menu_move_distance(Y_AXIS, []{ lcd_move_axis(Y_AXIS); }); });
      #endif
    }
    else {
      #if ENABLED(DELTA)
        ACTION_ITEM(MSG_FREE_XY, []{ line_to_z(delta_clip_start_height); ui.synchronize(); });
      #endif
    }
    #if HAS_Z_AXIS
      #define _AXIS_MOVE(N) SUBMENU_N(N, MSG_MOVE_N, []{ _menu_move_distance(AxisEnum(N), []{ lcd_move_axis(AxisEnum(N)); }); });
      REPEAT_S(2, NUM_AXES, _AXIS_MOVE);
    #endif
  }
  else
    GCODES_ITEM(MSG_AUTO_HOME, FPSTR(G28_STR));

  #if ANY(HAS_SWITCHING_EXTRUDER, HAS_SWITCHING_NOZZLE, MAGNETIC_SWITCHING_TOOLHEAD)

    #if EXTRUDERS >= 4
      switch (motion.extruder) {
        case 0: GCODES_ITEM_N(1, MSG_SELECT_E, F("T1")); break;
        case 1: GCODES_ITEM_N(0, MSG_SELECT_E, F("T0")); break;
        case 2: GCODES_ITEM_N(3, MSG_SELECT_E, F("T3")); break;
        case 3: GCODES_ITEM_N(2, MSG_SELECT_E, F("T2")); break;
        #if EXTRUDERS == 6
          case 4: GCODES_ITEM_N(5, MSG_SELECT_E, F("T5")); break;
          case 5: GCODES_ITEM_N(4, MSG_SELECT_E, F("T4")); break;
        #endif
      }
    #elif EXTRUDERS == 3
      if (motion.extruder < 2)
        GCODES_ITEM_N(1 - motion.extruder, MSG_SELECT_E, motion.extruder ? F("T0") : F("T1"));
    #else
      GCODES_ITEM_N(1 - motion.extruder, MSG_SELECT_E, motion.extruder ? F("T0") : F("T1"));
    #endif

  #elif ENABLED(DUAL_X_CARRIAGE)

    GCODES_ITEM_N(1 - motion.extruder, MSG_SELECT_E, motion.extruder ? F("T0") : F("T1"));

  #endif

  #if E_MANUAL

    // The current extruder
    SUBMENU(MSG_MOVE_E, _menu_move_distance_e_maybe);

    #define SUBMENU_MOVE_E(N) SUBMENU_N(N, MSG_MOVE_EN, []{ _menu_move_distance(E_AXIS, []{ lcd_move_e(N); }, N); });

    #if HAS_SWITCHING_EXTRUDER || HAS_SWITCHING_NOZZLE

      // ...and the non-switching
      #if E_MANUAL == 7 || E_MANUAL == 5 || E_MANUAL == 3
        SUBMENU_MOVE_E(E_MANUAL - 1);
      #endif

    #elif MULTI_E_MANUAL

      // Independent extruders with one E stepper per hotend
      REPEAT(E_MANUAL, SUBMENU_MOVE_E);

    #endif

  #endif // E_MANUAL

  END_MENU();
}

#define _HOME_ITEM(N) GCODES_ITEM_N(N##_AXIS, MSG_AUTO_HOME_N, F("G28" STR_##N));

#if ENABLED(INDIVIDUAL_AXIS_HOMING_SUBMENU)
  //
  // "Motion" > "Homing" submenu
  //
  void menu_home() {
    START_MENU();
    BACK_ITEM(MSG_MOTION);

    GCODES_ITEM(MSG_AUTO_HOME, FPSTR(G28_STR));
    MAIN_AXIS_MAP(_HOME_ITEM);

    END_MENU();
  }
#endif

#if ENABLED(RESONANCE_TEST)

  #include "../../feature/resonance/resonance_generator.h"

  void menu_resonance_freq() {
    START_MENU();
    BACK_ITEM(MSG_RESONANCE_TEST);

    STATIC_ITEM(MSG_RETRIEVE_FREQ);
    EDIT_ITEM(float62, MSG_TIMELINE_FREQ, &rtg.timeline, 0.0f, 600.0f);
    PSTRING_ITEM(MSG_RESONANCE_FREQ, ftostr53_63(rtg.getFrequencyFromTimeline()), SS_FULL);

    END_MENU();
  }

  void menu_resonance_test() {
    START_MENU();
    BACK_ITEM(MSG_MOTION);

    if (rtg.isActive() && !rtg.isDone()) {
      STATIC_ITEM(MSG_RT_RUNNING);
      GCODES_ITEM(MSG_RT_STOP, F("M496"));
    }
    else {
      #if HAS_X_AXIS
        GCODES_ITEM_N(X_AXIS, MSG_RT_START_N, F("M495 X S"));
      #endif
      #if HAS_Y_AXIS
        GCODES_ITEM_N(Y_AXIS, MSG_RT_START_N, F("M495 Y S"));
      #endif
      #if HAS_Z_AXIS
        GCODES_ITEM_N(Z_AXIS, MSG_RT_START_N, F("M495 Z S"));
      #endif
      SUBMENU(MSG_RETRIEVE_FREQ, menu_resonance_freq);
    }

    END_MENU();
  }

#endif // RESONANCE_TEST

#if ENABLED(FT_MOTION_MENU)

  #include "../../module/ft_motion.h"

  FSTR_P get_shaper_name(const AxisEnum axis) {
    switch (ftMotion.cfg.shaper[axis]) {
      default: return nullptr;
      case ftMotionShaper_NONE:     return GET_TEXT_F(MSG_LCD_OFF);
      #if ENABLED(FTM_SHAPER_ZV)
        case ftMotionShaper_ZV:     return GET_TEXT_F(MSG_FTM_ZV);
      #endif
      #if ENABLED(FTM_SHAPER_ZVD)
        case ftMotionShaper_ZVD:    return GET_TEXT_F(MSG_FTM_ZVD);
      #endif
      #if ENABLED(FTM_SHAPER_ZVDD)
        case ftMotionShaper_ZVDD:   return GET_TEXT_F(MSG_FTM_ZVDD);
      #endif
      #if ENABLED(FTM_SHAPER_ZVDDD)
        case ftMotionShaper_ZVDDD:  return GET_TEXT_F(MSG_FTM_ZVDDD);
      #endif
      #if ENABLED(FTM_SHAPER_EI)
        case ftMotionShaper_EI:     return GET_TEXT_F(MSG_FTM_EI);
      #endif
      #if ENABLED(FTM_SHAPER_2HEI)
        case ftMotionShaper_2HEI:   return GET_TEXT_F(MSG_FTM_2HEI);
      #endif
      #if ENABLED(FTM_SHAPER_3HEI)
        case ftMotionShaper_3HEI:   return GET_TEXT_F(MSG_FTM_3HEI);
      #endif
      #if ENABLED(FTM_SHAPER_MZV)
        case ftMotionShaper_MZV:    return GET_TEXT_F(MSG_FTM_MZV);
      #endif
    }
  }

  #if HAS_DYNAMIC_FREQ
    FSTR_P get_dyn_freq_mode_name() {
      switch (ftMotion.cfg.dynFreqMode) {
        default:
        case dynFreqMode_DISABLED:     return GET_TEXT_F(MSG_LCD_OFF);
        #if HAS_DYNAMIC_FREQ_MM
          case dynFreqMode_Z_BASED:    return GET_TEXT_F(MSG_FTM_Z_BASED);
        #endif
        #if HAS_DYNAMIC_FREQ_G
          case dynFreqMode_MASS_BASED: return GET_TEXT_F(MSG_FTM_MASS_BASED);
        #endif
      }
    }
  #endif

  void ftm_menu_set_shaper(const ftMotionShaper_t s) {
    queue.inject(TS(F("M493"), IAXIS_CHAR(MenuItemBase::itemIndex), 'C', int(s)));
    ui.go_back();
  }

  void menu_ftm_shaper() {
    const int8_t axis = MenuItemBase::itemIndex;
    const ftMotionShaper_t shaper = ftMotion.cfg.shaper[axis];

    START_MENU();
    BACK_ITEM_N(axis, MSG_FTM_CONFIGURE_AXIS_N);

                            if (shaper != ftMotionShaper_NONE)  ACTION_ITEM_N(axis, MSG_LCD_OFF,  []{ ftm_menu_set_shaper(ftMotionShaper_NONE)  ; });
    TERN_(FTM_SHAPER_ZV,    if (shaper != ftMotionShaper_ZV)    ACTION_ITEM_N(axis, MSG_FTM_ZV,   []{ ftm_menu_set_shaper(ftMotionShaper_ZV)    ; }));
    TERN_(FTM_SHAPER_ZVD,   if (shaper != ftMotionShaper_ZVD)   ACTION_ITEM_N(axis, MSG_FTM_ZVD,  []{ ftm_menu_set_shaper(ftMotionShaper_ZVD)   ; }));
    TERN_(FTM_SHAPER_ZVDD,  if (shaper != ftMotionShaper_ZVDD)  ACTION_ITEM_N(axis, MSG_FTM_ZVDD, []{ ftm_menu_set_shaper(ftMotionShaper_ZVDD)  ; }));
    TERN_(FTM_SHAPER_ZVDDD, if (shaper != ftMotionShaper_ZVDDD) ACTION_ITEM_N(axis, MSG_FTM_ZVDDD,[]{ ftm_menu_set_shaper(ftMotionShaper_ZVDDD) ; }));
    TERN_(FTM_SHAPER_EI,    if (shaper != ftMotionShaper_EI)    ACTION_ITEM_N(axis, MSG_FTM_EI,   []{ ftm_menu_set_shaper(ftMotionShaper_EI)    ; }));
    TERN_(FTM_SHAPER_2HEI,  if (shaper != ftMotionShaper_2HEI)  ACTION_ITEM_N(axis, MSG_FTM_2HEI, []{ ftm_menu_set_shaper(ftMotionShaper_2HEI)  ; }));
    TERN_(FTM_SHAPER_3HEI,  if (shaper != ftMotionShaper_3HEI)  ACTION_ITEM_N(axis, MSG_FTM_3HEI, []{ ftm_menu_set_shaper(ftMotionShaper_3HEI)  ; }));
    TERN_(FTM_SHAPER_MZV,   if (shaper != ftMotionShaper_MZV)   ACTION_ITEM_N(axis, MSG_FTM_MZV,  []{ ftm_menu_set_shaper(ftMotionShaper_MZV)   ; }));

    END_MENU();
  }

  #if HAS_FTM_TRAJECTORY_SELECTION

    void menu_ftm_trajectory_generator() {
      const TrajectoryType traj_type = ftMotion.getTrajectoryType();
      START_MENU();
      BACK_ITEM(MSG_FIXED_TIME_MOTION);

      if (traj_type != TrajectoryType::TRAPEZOIDAL) ACTION_ITEM(MSG_FTM_TRAPEZOIDAL, []{
        queue.inject(TS(F("M494"), 'T', int(TrajectoryType::TRAPEZOIDAL))); ui.go_back();
      });
      #if ENABLED(FTM_POLYS)
        if (traj_type != TrajectoryType::POLY5) ACTION_ITEM(MSG_FTM_POLY5, []{
          queue.inject(TS(F("M494"), 'T', int(TrajectoryType::POLY5))); ui.go_back();
        });
        if (traj_type != TrajectoryType::POLY6) ACTION_ITEM(MSG_FTM_POLY6, []{
          queue.inject(TS(F("M494"), 'T', int(TrajectoryType::POLY6))); ui.go_back();
        });
      #endif
      #if ENABLED(FTM_CONSTANT_JOLT)
        if (traj_type != TrajectoryType::CONSTANT_JOLT) ACTION_ITEM(MSG_FTM_CONSTANT_JOLT, []{
          queue.inject(TS(F("M494"), 'T', int(TrajectoryType::CONSTANT_JOLT))); ui.go_back();
        });
      #endif

      END_MENU();
    }

  #endif // HAS_FTM_TRAJECTORY_SELECTION

  #if HAS_DYNAMIC_FREQ

    void menu_ftm_dyn_mode() {
      const dynFreqMode_t dmode = ftMotion.cfg.dynFreqMode;

      START_MENU();
      BACK_ITEM_N(MenuItemBase::itemIndex, MSG_FTM_CONFIGURE_AXIS_N);

      if (dmode != dynFreqMode_DISABLED) ACTION_ITEM(MSG_LCD_OFF, []{
        queue.inject(TS(F("M493D"), int(dynFreqMode_DISABLED))); ui.go_back();
      });
      #if HAS_DYNAMIC_FREQ_MM
        if (dmode != dynFreqMode_Z_BASED) ACTION_ITEM(MSG_FTM_Z_BASED, []{
          queue.inject(TS(F("M493D"), int(dynFreqMode_Z_BASED))); ui.go_back();
        });
      #endif
      #if HAS_DYNAMIC_FREQ_G
        if (dmode != dynFreqMode_MASS_BASED) ACTION_ITEM(MSG_FTM_MASS_BASED, []{
          queue.inject(TS(F("M493D"), int(dynFreqMode_MASS_BASED))); ui.go_back();
        });
      #endif

      END_MENU();
    }

  #endif // HAS_DYNAMIC_FREQ

  void menu_ftm_axis(const AxisEnum axis) {
    ft_config_t &c = ftMotion.cfg;

    START_MENU();
    BACK_ITEM(MSG_FIXED_TIME_MOTION);

    if (false SHAPED_GANG(|| axis == X_AXIS, || axis == Y_AXIS, || axis == Z_AXIS, || axis == E_AXIS)) {

      SUBMENU_N_S(axis, get_shaper_name(axis), MSG_FTM_CMPN_MODE, menu_ftm_shaper);
      if (IS_SHAPING(c.shaper[axis])) {
        editable.decimal = c.baseFreq[axis];
        EDIT_ITEM_FAST_N(float42_52, axis, MSG_FTM_BASE_FREQ_N, &editable.decimal, FTM_MIN_SHAPE_FREQ, (FTM_FS) / 2, []{
          queue.inject(TS(F("M493"), IAXIS_CHAR(MenuItemBase::itemIndex), 'A', p_float_t(editable.decimal, 3)));
        });
        editable.decimal = c.zeta[axis];
        EDIT_ITEM_FAST_N(float42_52, axis, MSG_FTM_ZETA_N, &editable.decimal, 0.0f, FTM_MAX_DAMPENING, []{
          queue.inject(TS(F("M493"), IAXIS_CHAR(MenuItemBase::itemIndex), 'I', p_float_t(editable.decimal, 3)));
        });
        #if HAS_FTM_EI_SHAPING
          if (IS_EISHAPING(c.shaper[axis])) {
            editable.decimal = c.vtol[axis];
            EDIT_ITEM_FAST_N(float42_52, axis, MSG_FTM_VTOL_N, &editable.decimal, 0.0f, 1.0f, []{
              queue.inject(TS(F("M493"), IAXIS_CHAR(MenuItemBase::itemIndex), 'Q', p_float_t(editable.decimal, 3)));
            });
          }
        #endif
      }
    }

    #if ENABLED(FTM_SMOOTHING)
      editable.decimal = c.smoothingTime[axis];
      EDIT_ITEM_FAST_N(float43, axis, MSG_FTM_SMOOTH_TIME_N, &editable.decimal, 0.0f, FTM_MAX_SMOOTHING_TIME, []{
        queue.inject(TS(F("M494"), IAXIS_CHAR(MenuItemBase::itemIndex), p_float_t(editable.decimal, 4)));
      });
    #endif

    #if HAS_DYNAMIC_FREQ
      if (axis == X_AXIS || axis == Y_AXIS) {
        SUBMENU_N_S(axis, get_dyn_freq_mode_name(), MSG_FTM_DYN_MODE, menu_ftm_dyn_mode);
        if (c.dynFreqMode != dynFreqMode_DISABLED) {
          editable.decimal = c.dynFreqK[axis];
          EDIT_ITEM_FAST_N(float42_52, axis, MSG_FTM_DFREQ_K_N, &editable.decimal, 0.0f, 20.0f, []{
            queue.inject(TS(F("M493"), IAXIS_CHAR(MenuItemBase::itemIndex), 'F', p_float_t(editable.decimal, 3)));
          });
        }
      }
    #endif

    END_MENU();
  } // menu_ftm_axis

  #define _FTM_AXIS_SUBMENU(A) SUBMENU_N(_AXIS(A), MSG_FTM_CONFIGURE_AXIS_N, []{ menu_ftm_axis(_AXIS(A)); });

  void menu_ft_motion() {
    ft_config_t &c = ftMotion.cfg;

    START_MENU();
    BACK_ITEM(MSG_MOTION);

    #if HAS_STANDARD_MOTION
      // Because this uses G-code the display of the actual state will be delayed by an unknown period of time.
      // To fix this G-codes M493/M494 could refresh the UI when they are done.
      editable.state = c.active;
      EDIT_ITEM(bool, MSG_FIXED_TIME_MOTION, &editable.state, []{
        queue.inject(TS(F("M493"), 'S', int(editable.state)));
      });
    #endif

    // Show only when FT Motion is active (or optionally always show)
    if (TERN(FT_MOTION_NO_MENU_TOGGLE, true, c.active)) {

      #if HAS_FTM_TRAJECTORY_SELECTION
        SUBMENU_S(ftMotion.getTrajectoryName(), MSG_FTM_TRAJECTORY, menu_ftm_trajectory_generator);
        #if ENABLED(FTM_POLYS)
          if (ftMotion.getTrajectoryType() == TrajectoryType::POLY6) {
            editable.decimal = c.poly6_acceleration_overshoot;
            EDIT_ITEM(float42_52, MSG_FTM_POLY6_OVERSHOOT, &editable.decimal, 1.25f, 1.875f, []{
              queue.inject(TS(F("M494"), 'O', editable.decimal));
            });
          }
        #endif
        #if ENABLED(FTM_CONSTANT_JOLT)
          if (ftMotion.getTrajectoryType() == TrajectoryType::CONSTANT_JOLT) {
            editable.decimal = c.jolt / 1000.0f;
            EDIT_ITEM(float4, MSG_FTM_JOLT, &editable.decimal, 1.0f, 10000.0f, []{
              queue.inject(TS(F("M494"), 'J', editable.decimal));
            });
          }
        #endif
      #endif

      CARTES_MAP(_FTM_AXIS_SUBMENU);

      editable.state = c.axis_sync_enabled;
      EDIT_ITEM(bool, MSG_FTM_AXIS_SYNC, &editable.state, []{
        queue.inject(TS(F("M493"), IAXIS_CHAR(MenuItemBase::itemIndex), 'H', int(editable.state)));
      });
    }

    END_MENU();
  } // menu_ft_motion

  void menu_tune_ft_motion() {

    #ifdef __AVR__

      // Copy Flash strings to RAM for C-string substitution
      // For U8G paged rendering check and skip extra string copy

      #if HAS_FTM_TRAJECTORY_SELECTION
        #if CACHE_FOR_SPEED
          bool got_t = false;
        #endif
        MString<20> traj_name;
        auto _traj_name = [&]{
          if (TERN1(CACHE_FOR_SPEED, !got_t)) {
            TERN_(CACHE_FOR_SPEED, got_t = true);
            traj_name = ftMotion.getTrajectoryName();
          }
          return traj_name;
        };
      #endif

    #else // !__AVR__

      #if HAS_FTM_TRAJECTORY_SELECTION
        auto _traj_name = []{ return ftMotion.getTrajectoryName(); };
      #endif

    #endif // !__AVR__

    START_MENU();
    BACK_ITEM(MSG_TUNE);

    #if HAS_FTM_TRAJECTORY_SELECTION
      SUBMENU_S(_traj_name(), MSG_FTM_TRAJECTORY, menu_ftm_trajectory_generator);
      #if ENABLED(FTM_POLYS)
        if (ftMotion.getTrajectoryType() == TrajectoryType::POLY6) {
          editable.decimal = ftMotion.cfg.poly6_acceleration_overshoot;
          EDIT_ITEM(float42_52, MSG_FTM_POLY6_OVERSHOOT, &editable.decimal, 1.25f, 1.875f, []{
            queue.inject(TS(F("M494"), 'O', editable.decimal));
          });
        }
      #endif
      #if ENABLED(FTM_CONSTANT_JOLT)
        if (ftMotion.getTrajectoryType() == TrajectoryType::CONSTANT_JOLT) {
          editable.decimal = ftMotion.cfg.jolt / 1000.0f;
          EDIT_ITEM(float4, MSG_FTM_JOLT, &editable.decimal, 1.0f, 10000.0f, []{
            queue.inject(TS(F("M494"), 'J', editable.decimal));
          });
        }
      #endif
    #endif

    SHAPED_MAP(_FTM_AXIS_SUBMENU);

    END_MENU();
  } // menu_tune_ft_motion

#endif // FT_MOTION_MENU

#if ENABLED(STALLGUARD_TUNING_MENU)

  // Home X and Y, park 15mm from the home end of the axis, then tune and apply with M49
  static void tune_stall(const AxisEnum axis) {
    char cmd[48];
    sprintf_P(cmd, PSTR("G28XY\nG90\nG1X%iY%iF3000\nM49%cD50A"),
      int(TERN(X_HOME_TO_MIN, X_MIN_POS + 15, X_MAX_POS - 15)),
      int(TERN(Y_HOME_TO_MIN, Y_MIN_POS + 15, Y_MAX_POS - 15)),
      AXIS_CHAR(axis)
    );
    queue.inject(cmd);
    ui.return_to_status();                  // M49 reports its result as a status message
  }

#endif

void menu_motion() {

  START_MENU();

  //
  // ^ Main
  //
  BACK_ITEM(MSG_MAIN_MENU);

  //
  // Move Axis
  //
  SUBMENU(MSG_MOVE_AXIS, menu_move);

  //
  // Auto Home
  //
  #if ENABLED(INDIVIDUAL_AXIS_HOMING_SUBMENU)
    SUBMENU(MSG_HOMING, menu_home);
  #else
    GCODES_ITEM(MSG_AUTO_HOME, FPSTR(G28_STR));
    #if ENABLED(INDIVIDUAL_AXIS_HOMING_MENU)
      MAIN_AXIS_MAP(_HOME_ITEM);
    #endif
  #endif

  //
  // M49 - StallGuard Tuning
  //
  #if ENABLED(STALLGUARD_TUNING_MENU)
    if (!marlin.printingIsActive()) {
      #if X_SENSORLESS
        CONFIRM_ITEM_N_S(X_AXIS, (const char *)nullptr, MSG_TUNE_STALL_N, MSG_BUTTON_PROCEED, MSG_BUTTON_CANCEL,
          []{ tune_stall(X_AXIS); }, nullptr, GET_TEXT_F(MSG_HOME_AND_TUNE), (const char *)nullptr, F("?")
        );
      #endif
      #if Y_SENSORLESS
        CONFIRM_ITEM_N_S(Y_AXIS, (const char *)nullptr, MSG_TUNE_STALL_N, MSG_BUTTON_PROCEED, MSG_BUTTON_CANCEL,
          []{ tune_stall(Y_AXIS); }, nullptr, GET_TEXT_F(MSG_HOME_AND_TUNE), (const char *)nullptr, F("?")
        );
      #endif
    }
  #endif

  //
  // M493 - Fixed-Time Motion
  //
  #if ENABLED(FT_MOTION_MENU)
    SUBMENU(MSG_FIXED_TIME_MOTION, menu_ft_motion);
  #endif

  //
  // M495 Resonance Test
  //
  #if ENABLED(RESONANCE_TEST)
    SUBMENU(MSG_RESONANCE_TEST, menu_resonance_test);
  #endif

  //
  // Pen up/down menu
  //
  #if ENABLED(PEN_UP_DOWN_MENU)
    GCODES_ITEM(MSG_MANUAL_PENUP, F("M280 P" STRINGIFY(PEN_SERVO_NR) " S" STRINGIFY(PEN_UP_ANGLE)));
    GCODES_ITEM(MSG_MANUAL_PENDOWN, F("M280 P" STRINGIFY(PEN_SERVO_NR) " S" STRINGIFY(PEN_DOWN_ANGLE)));
  #endif

  //
  // Auto-calibration with Object
  //
  #if ENABLED(CALIBRATION_GCODE)
    GCODES_ITEM(MSG_AUTO_CALIBRATE, F("G425"));
  #endif

  //
  // Disable Steppers
  //
  GCODES_ITEM(MSG_DISABLE_STEPPERS, F("M84"));

  END_MENU();
} // menu_motion

#endif // HAS_MARLINUI_MENU
