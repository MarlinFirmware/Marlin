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
// Motion and heater submenus of the Configuration menu
//

#include "../../inc/MarlinConfigPre.h"

#if HAS_MARLINUI_MENU

#include "menu_item.h"
#include "../../MarlinCore.h"
#include "../../module/planner.h"
#include "../../module/stepper.h"

#if HAS_SPINDLE_ACCELERATION
  #include "../../feature/spindle_laser.h"
#endif

#if HAS_BED_PROBE
  #include "../../module/probe.h"
#endif

#if HAS_PID_HEATING
  #include "../../module/temperature.h"
#endif

#if HAS_MOTOR_CURRENT_DAC

  #include "../../feature/dac/stepper_dac.h"

  void menu_dac() {
    static xyze_uint8_t driverPercent;
    LOOP_LOGICAL_AXES(i) driverPercent[i] = stepper_dac.get_current_percent((AxisEnum)i);
    START_MENU();
    BACK_ITEM(MSG_MOTION);

    LOOP_LOGICAL_AXES(a)
      EDIT_ITEM_N(uint8, a, MSG_DAC_PERCENT_N, &driverPercent[a], 0, 100, []{ stepper_dac.set_current_percents(driverPercent); });

    ACTION_ITEM(MSG_DAC_EEPROM_WRITE, stepper_dac.commit_eeprom);
    END_MENU();
  }

#endif

#if HAS_MOTOR_CURRENT_PWM

  void menu_pwm() {
    START_MENU();
    BACK_ITEM(MSG_MOTION);
    #define EDIT_CURRENT_PWM(LABEL,I) EDIT_ITEM_F(long5, F(LABEL), &stepper.motor_current_setting[I], 100, 2000, stepper.refresh_motor_power)
    #if ANY_PIN(MOTOR_CURRENT_PWM_XY, MOTOR_CURRENT_PWM_X, MOTOR_CURRENT_PWM_Y)
      EDIT_CURRENT_PWM(STR_A STR_B, 0);
    #endif
    #if HAS_MOTOR_CURRENT_PWM_Z
      EDIT_CURRENT_PWM(STR_C, 1);
    #endif
    #if HAS_MOTOR_CURRENT_PWM_E
      EDIT_CURRENT_PWM(STR_E, 2);
    #endif
    END_MENU();
  }

#endif


//
// Configuration > Temperature > Heater Tuning helpers
//

#if ENABLED(PID_AUTOTUNE_MENU)

  #if ENABLED(PIDTEMP)
    int16_t autotune_temp[HOTENDS] = ARRAY_BY_HOTENDS1(PREHEAT_1_TEMP_HOTEND);
  #endif
  #if ENABLED(PIDTEMPBED)
    #if HAS_BED_ZONES
      int16_t autotune_temp_bed_zone[BED_ZONES_COUNT] = ARRAY_N_1(BED_ZONES_COUNT, PREHEAT_1_TEMP_BED);
    #else
      int16_t autotune_temp_bed = PREHEAT_1_TEMP_BED;
    #endif
  #endif
  #if ENABLED(PIDTEMPCHAMBER)
    int16_t autotune_temp_chamber = PREHEAT_1_TEMP_CHAMBER;
  #endif

  #include "../../gcode/queue.h"

  void _lcd_autotune(const heater_id_t hid) {
    int16_t tune_temp;
    switch (hid) {
      #if ENABLED(PIDTEMPBED)
        case H_BED: tune_temp = TERN(HAS_BED_ZONES, autotune_temp_bed_zone[0], autotune_temp_bed); break;
      #endif
      #if ENABLED(PIDTEMPCHAMBER)
        case H_CHAMBER: tune_temp = autotune_temp_chamber; break;
      #endif
      default:
        #if ENABLED(PIDTEMP)
          tune_temp = autotune_temp[hid]; break;
        #else
          return;
        #endif
    }
    queue.inject(TS(F("M303 U1 E"), int(hid), F(" S"), tune_temp));
    ui.return_to_status();
  }

  #if ENABLED(PIDTEMPBED) && HAS_BED_ZONES
    // Per-zone autotune — zone index is stored in MenuItemBase::itemIndex
    void _lcd_autotune_bed_zone() {
      char cmd[40];
      const uint8_t z = (uint8_t)MenuItemBase::itemIndex;
      sprintf_P(cmd, PSTR("M303 U1 E-1 A%u S%i"), z, autotune_temp_bed_zone[z]);
      queue.inject(cmd);
      ui.return_to_status();
    }
  #endif

#endif // PID_AUTOTUNE_MENU

#if ENABLED(PID_EDIT_MENU)

  // Placeholders for PID editing
  float raw_Kp, raw_Ki, raw_Kd;
  #if ENABLED(PID_EXTRUSION_SCALING)
    float raw_Kc;
  #endif
  #if ENABLED(PID_FAN_SCALING)
    float raw_Kf;
  #endif

  // Helpers for editing PID Kp, Ki and Kd values
  void apply_PID_p(const int8_t e) {
    switch (e) {
      #if ENABLED(PIDTEMPBED)
        case H_BED: TERN(HAS_BED_ZONES, thermalManager.temp_bed[0], thermalManager.temp_bed).pid.set_Kp(raw_Kp); break;
      #endif
      #if ENABLED(PIDTEMPCHAMBER)
        case H_CHAMBER: thermalManager.temp_chamber.pid.set_Kp(raw_Kp); break;
      #endif
      default:
        #if ENABLED(PIDTEMP)
          SET_HOTEND_PID(Kp, e, raw_Kp);
          thermalManager.updatePID();
        #endif
        break;
    }
  }
  void apply_PID_i(const int8_t e) {
    switch (e) {
      #if ENABLED(PIDTEMPBED)
        case H_BED: TERN(HAS_BED_ZONES, thermalManager.temp_bed[0], thermalManager.temp_bed).pid.set_Ki(raw_Ki); break;
      #endif
      #if ENABLED(PIDTEMPCHAMBER)
        case H_CHAMBER: thermalManager.temp_chamber.pid.set_Ki(raw_Ki); break;
      #endif
      default:
        #if ENABLED(PIDTEMP)
          SET_HOTEND_PID(Ki, e, raw_Ki);
          thermalManager.updatePID();
        #endif
        break;
    }
  }
  void apply_PID_d(const int8_t e) {
    switch (e) {
      #if ENABLED(PIDTEMPBED)
        case H_BED: TERN(HAS_BED_ZONES, thermalManager.temp_bed[0], thermalManager.temp_bed).pid.set_Kd(raw_Kd); break;
      #endif
      #if ENABLED(PIDTEMPCHAMBER)
        case H_CHAMBER: thermalManager.temp_chamber.pid.set_Kd(raw_Kd); break;
      #endif
      default:
        #if ENABLED(PIDTEMP)
          SET_HOTEND_PID(Kd, e, raw_Kd);
          thermalManager.updatePID();
        #endif
        break;
    }
  }
#endif

#if ENABLED(PID_EDIT_MENU) && ENABLED(PIDTEMPBED) && HAS_BED_ZONES
  // Per-zone bed PID apply helpers — zone from MenuItemBase::itemIndex
  void apply_bed_zone_pid_p() { thermalManager.temp_bed[MenuItemBase::itemIndex].pid.set_Kp(raw_Kp); }
  void apply_bed_zone_pid_i() { thermalManager.temp_bed[MenuItemBase::itemIndex].pid.set_Ki(raw_Ki); }
  void apply_bed_zone_pid_d() { thermalManager.temp_bed[MenuItemBase::itemIndex].pid.set_Kd(raw_Kd); }
#endif

//
// Configuration > Temperature > Heater Tuning
//
#if HAS_MENU_HEATER_TUNING

  #if ALL(MPC_EDIT_MENU, MPC_INCLUDE_FAN)
    #define MPC_EDIT_DEFS(N) editable.decimal = thermalManager.temp_hotend[N].fanCoefficient()
  #else
    #define MPC_EDIT_DEFS(...)
  #endif

  void menu_advanced_temperature() {
    #if ENABLED(MPC_EDIT_MENU) && !HAS_MULTI_HOTEND
      MPC_EDIT_DEFS(0);
    #endif

    START_MENU();
    BACK_ITEM(MSG_TEMPERATURE);

    //
    // Autotemp, Min, Max, Fact
    //
    #if ALL(AUTOTEMP, HAS_TEMP_HOTEND)
      autotemp_cfg_t &c = thermalManager.autotemp.cfg;
      EDIT_ITEM(int3, MSG_MIN, &c.min, 0, thermalManager.hotend_max_target(0), []{
        NOLESS(thermalManager.autotemp.cfg.max, thermalManager.autotemp.cfg.min);
      });
      EDIT_ITEM(int3, MSG_MAX, &c.max, 0, thermalManager.hotend_max_target(0), []{
        NOMORE(thermalManager.autotemp.cfg.min, thermalManager.autotemp.cfg.max);
      });
      EDIT_ITEM(float42_52, MSG_FACTOR, &c.factor, 0, 10);
    #endif

    //
    // PID-P, PID-I, PID-D, PID-C, PID Autotune
    // PID-P E1, PID-I E1, PID-D E1, PID-C E1, PID Autotune E1
    // PID-P E2, PID-I E2, PID-D E2, PID-C E2, PID Autotune E2
    // PID-P E3, PID-I E3, PID-D E3, PID-C E3, PID Autotune E3
    // PID-P E4, PID-I E4, PID-D E4, PID-C E4, PID Autotune E4
    // PID-P E5, PID-I E5, PID-D E5, PID-C E5, PID Autotune E5
    //

    #if ALL(PIDTEMP, PID_EDIT_MENU)

      #define __PID_HOTEND_MENU_ITEMS(N) do{ \
        raw_Kp = thermalManager.temp_hotend[N].pid.p(); \
        raw_Ki = thermalManager.temp_hotend[N].pid.i(); \
        raw_Kd = thermalManager.temp_hotend[N].pid.d(); \
        EDIT_ITEM_FAST_N(float41sign, N, MSG_PID_P_E, &raw_Kp, 1.00f, 9990, []{ apply_PID_p(N); }); \
        EDIT_ITEM_FAST_N(float52sign, N, MSG_PID_I_E, &raw_Ki, 0.01f, 9990, []{ apply_PID_i(N); }); \
        EDIT_ITEM_FAST_N(float41sign, N, MSG_PID_D_E, &raw_Kd, 1.00f, 9990, []{ apply_PID_d(N); }); \
      }while(0)

      #if ENABLED(PID_EXTRUSION_SCALING)
        #define _PID_HOTEND_MENU_ITEMS(N) \
          __PID_HOTEND_MENU_ITEMS(N); \
          raw_Kc = thermalManager.temp_hotend[N].pid.c(); \
          EDIT_ITEM_N(float4, N, MSG_PID_C_E, &raw_Kc, 1, 9990, []{ SET_HOTEND_PID(Kc, N, raw_Kc); thermalManager.updatePID(); });
      #else
        #define _PID_HOTEND_MENU_ITEMS(N) __PID_HOTEND_MENU_ITEMS(N)
      #endif

      #if ENABLED(PID_FAN_SCALING)
        #define _HOTEND_PID_EDIT_MENU_ITEMS(N) \
          _PID_HOTEND_MENU_ITEMS(N); \
          raw_Kf = thermalManager.temp_hotend[N].pid.f(); \
          EDIT_ITEM_N(float4, N, MSG_PID_F_E, &raw_Kf, 1, 9990, []{ SET_HOTEND_PID(Kf, N, raw_Kf); thermalManager.updatePID(); });
      #else
        #define _HOTEND_PID_EDIT_MENU_ITEMS(N) _PID_HOTEND_MENU_ITEMS(N)
      #endif

    #else

      #define _HOTEND_PID_EDIT_MENU_ITEMS(N) NOOP

    #endif

    #if ENABLED(PID_EDIT_MENU) && ANY(PIDTEMPBED, PIDTEMPCHAMBER)
      #define _PID_EDIT_ITEMS_TMPL(N,T) \
        raw_Kp = T.pid.p(); \
        raw_Ki = T.pid.i(); \
        raw_Kd = T.pid.d(); \
        EDIT_ITEM_FAST_N(float41sign, N, MSG_PID_P_E, &raw_Kp, 1.00f, 9990, []{ apply_PID_p(N); }); \
        EDIT_ITEM_FAST_N(float52sign, N, MSG_PID_I_E, &raw_Ki, 0.01f, 9990, []{ apply_PID_i(N); }); \
        EDIT_ITEM_FAST_N(float41sign, N, MSG_PID_D_E, &raw_Kd, 1.00f, 9990, []{ apply_PID_d(N); })
    #endif

    // Per-zone bed PID edit/autotune items — zone index used as N (stored in itemIndex)
    #if ENABLED(PIDTEMPBED) && HAS_BED_ZONES
      #if ENABLED(PID_EDIT_MENU)
        #define _BED_ZONE_PID_ITEMS(Z) \
          raw_Kp = thermalManager.temp_bed[Z].pid.p(); \
          raw_Ki = thermalManager.temp_bed[Z].pid.i(); \
          raw_Kd = thermalManager.temp_bed[Z].pid.d(); \
          EDIT_ITEM_FAST_N(float41sign, Z, MSG_BED_ZONE_PID_P, &raw_Kp, 1.00f, 9990, apply_bed_zone_pid_p); \
          EDIT_ITEM_FAST_N(float52sign, Z, MSG_BED_ZONE_PID_I, &raw_Ki, 0.01f, 9990, apply_bed_zone_pid_i); \
          EDIT_ITEM_FAST_N(float41sign, Z, MSG_BED_ZONE_PID_D, &raw_Kd, 1.00f, 9990, apply_bed_zone_pid_d);
      #endif
      #if ENABLED(PID_AUTOTUNE_MENU)
        #define _BED_ZONE_AUTOTUNE_ITEM(Z) \
          EDIT_ITEM_FAST_N(int3, Z, MSG_BED_ZONE_AUTOTUNE, &autotune_temp_bed_zone[Z], PREHEAT_1_TEMP_BED, BED_MAX_TARGET, _lcd_autotune_bed_zone);
      #endif
    #endif

    #if ENABLED(PIDTEMP)
      #if ENABLED(PID_AUTOTUNE_MENU)
        #define HOTEND_PID_EDIT_MENU_ITEMS(N) \
          _HOTEND_PID_EDIT_MENU_ITEMS(N); \
          EDIT_ITEM_FAST_N(int3, N, MSG_PID_AUTOTUNE_E, &autotune_temp[N], 150, thermalManager.hotend_max_target(N), []{ _lcd_autotune(heater_id_t(MenuItemBase::itemIndex)); });
      #else
        #define HOTEND_PID_EDIT_MENU_ITEMS(N) _HOTEND_PID_EDIT_MENU_ITEMS(N);
      #endif

      HOTEND_PID_EDIT_MENU_ITEMS(0);
      #if ENABLED(PID_PARAMS_PER_HOTEND)
        REPEAT_S(1, HOTENDS, HOTEND_PID_EDIT_MENU_ITEMS);
      #endif
    #endif

    #if ENABLED(MPC_EDIT_MENU)

      #define _MPC_EDIT_ITEMS(N) \
        MPC_t &mpc = thermalManager.temp_hotend[MenuItemBase::itemIndex].mpc; \
        EDIT_ITEM_FAST_N(float41, N, MSG_MPC_POWER_E, &mpc.heater_power, 1, 200); \
        EDIT_ITEM_FAST_N(float31, N, MSG_MPC_BLOCK_HEAT_CAPACITY_E, &mpc.block_heat_capacity, 0.1f, 40); \
        EDIT_ITEM_FAST_N(float43, N, MSG_SENSOR_RESPONSIVENESS_E, &mpc.sensor_responsiveness, 0.001f, 1); \
        EDIT_ITEM_FAST_N(float43, N, MSG_MPC_AMBIENT_XFER_COEFF_E, &mpc.ambient_xfer_coeff_fan0, 0, 1)

      #if ENABLED(MPC_INCLUDE_FAN)
        #define MPC_EDIT_ITEMS(N) \
          _MPC_EDIT_ITEMS(N); \
          EDIT_ITEM_FAST_N(float43, N, MSG_MPC_AMBIENT_XFER_COEFF_FAN_E, &editable.decimal, 0, 1, []{ \
            thermalManager.temp_hotend[MenuItemBase::itemIndex].applyFanAdjustment(editable.decimal); \
          })
      #else
        #define MPC_EDIT_ITEMS _MPC_EDIT_ITEMS
      #endif

      #if HAS_MULTI_HOTEND
        static auto mpc_edit_hotend = [](const uint8_t e) {
          MPC_EDIT_DEFS(e);
          START_MENU();
          BACK_ITEM(MSG_HEATER_TUNING);
          MPC_EDIT_ITEMS(e);
          END_MENU();
        };
        #define MPC_ENTRY(N) SUBMENU_N(N, MSG_MPC_EDIT, []{ mpc_edit_hotend(MenuItemBase::itemIndex); });
      #else
        #define MPC_ENTRY MPC_EDIT_ITEMS
      #endif

      REPEAT(HOTENDS, MPC_ENTRY);

    #endif // MPC_EDIT_MENU

    #if ENABLED(MPC_AUTOTUNE_MENU)
      ACTION_ITEM(MSG_MPC_AUTOTUNE, []{ queue.inject(F("M306 T")); ui.return_to_status(); });
    #endif

    #if ENABLED(PIDTEMPBED)
      #if HAS_BED_ZONES
        #if ENABLED(PID_EDIT_MENU)
          REPEAT(BED_ZONES_COUNT, _BED_ZONE_PID_ITEMS);
        #endif
        #if ENABLED(PID_AUTOTUNE_MENU)
          REPEAT(BED_ZONES_COUNT, _BED_ZONE_AUTOTUNE_ITEM);
        #endif
      #else
        #if ENABLED(PID_EDIT_MENU)
          _PID_EDIT_ITEMS_TMPL(H_BED, thermalManager.temp_bed);
        #endif
        #if ENABLED(PID_AUTOTUNE_MENU)
          EDIT_ITEM_FAST_N(int3, H_BED, MSG_PID_AUTOTUNE_E, &autotune_temp_bed, PREHEAT_1_TEMP_BED, BED_MAX_TARGET, []{ _lcd_autotune(H_BED); });
        #endif
      #endif
    #endif

    #if ENABLED(PIDTEMPCHAMBER)
      #if ENABLED(PID_EDIT_MENU)
        _PID_EDIT_ITEMS_TMPL(H_CHAMBER, thermalManager.temp_chamber);
      #endif
      #if ENABLED(PID_AUTOTUNE_MENU)
        EDIT_ITEM_FAST_N(int3, H_CHAMBER, MSG_PID_AUTOTUNE_E, &autotune_temp_chamber, PREHEAT_1_TEMP_CHAMBER, CHAMBER_MAX_TARGET, []{ _lcd_autotune(H_CHAMBER); });
      #endif
    #endif

    END_MENU();
  }

#endif // HAS_MENU_HEATER_TUNING

#if DISABLED(SLIM_LCD_MENUS)

  // M203 / M205 Velocity options
  void menu_advanced_velocity() {
    // M203 Max Feedrate
    constexpr xyze_feedrate_t max_fr_edit =
      #ifdef MAX_FEEDRATE_EDIT_VALUES
        MAX_FEEDRATE_EDIT_VALUES
      #elif ENABLED(LIMITED_MAX_FR_EDITING)
        DEFAULT_MAX_FEEDRATE
      #else
        LOGICAL_AXIS_ARRAY_1(9999)
      #endif
    ;
    #if ENABLED(LIMITED_MAX_FR_EDITING) && !defined(MAX_FEEDRATE_EDIT_VALUES)
      const xyze_feedrate_t max_fr_edit_scaled = max_fr_edit * 2;
    #else
      const xyze_feedrate_t &max_fr_edit_scaled = max_fr_edit;
    #endif

    START_MENU();
    BACK_ITEM(MSG_MOTION);

    LOOP_NUM_AXES(a)
      EDIT_ITEM_FAST_N(float5, a, MSG_VMAX_N, &planner.settings.max_feedrate_mm_s[a], 1, max_fr_edit_scaled[a]);

    #if E_STEPPERS
      EDIT_ITEM_FAST_N(float5, E_AXIS, MSG_VMAX_N, &planner.settings.max_feedrate_mm_s[E_AXIS_N(motion.extruder)], 1, max_fr_edit_scaled.e);
    #endif
    #if ENABLED(DISTINCT_E_FACTORS)
      for (uint8_t n = 0; n < E_STEPPERS; ++n)
        EDIT_ITEM_FAST_N(float5, n, MSG_VMAX_EN, &planner.settings.max_feedrate_mm_s[E_AXIS_N(n)], 1, max_fr_edit_scaled.e);
    #endif

    // M203 P Max Print Feedrate
    #if HAS_MAX_PRINT_FEEDRATE
      EDIT_ITEM_FAST(float5, MSG_MAX_PRINT_SPEED, &planner.max_print_feedrate_mm_s, 0, planner.max_print_feedrate_limit());
    #endif

    // M205 S Min Feedrate
    EDIT_ITEM_FAST(float5, MSG_VMIN, &planner.settings.min_feedrate_mm_s, 0, 9999);

    // M205 T Min Travel Feedrate
    EDIT_ITEM_FAST(float5, MSG_VTRAV_MIN, &planner.settings.min_travel_feedrate_mm_s, 0, 9999);

    END_MENU();
  }

  // M201 / M204 Accelerations
  void menu_advanced_acceleration() {
    float max_accel = (
      #if NUM_AXES
        _MAX(NUM_AXIS_LIST(
          planner.settings.max_acceleration_mm_per_s2[A_AXIS],
          planner.settings.max_acceleration_mm_per_s2[B_AXIS],
          planner.settings.max_acceleration_mm_per_s2[C_AXIS],
          planner.settings.max_acceleration_mm_per_s2[I_AXIS],
          planner.settings.max_acceleration_mm_per_s2[J_AXIS],
          planner.settings.max_acceleration_mm_per_s2[K_AXIS],
          planner.settings.max_acceleration_mm_per_s2[U_AXIS],
          planner.settings.max_acceleration_mm_per_s2[V_AXIS],
          planner.settings.max_acceleration_mm_per_s2[W_AXIS]
        ))
      #else
        0
      #endif
    );

    // M201 settings
    constexpr xyze_ulong_t max_accel_edit =
      #ifdef MAX_ACCEL_EDIT_VALUES
        MAX_ACCEL_EDIT_VALUES
      #elif ENABLED(LIMITED_MAX_ACCEL_EDITING)
        DEFAULT_MAX_ACCELERATION
      #else
        LOGICAL_AXIS_ARRAY_1(99000)
      #endif
    ;
    #if ENABLED(LIMITED_MAX_ACCEL_EDITING) && !defined(MAX_ACCEL_EDIT_VALUES)
      const xyze_ulong_t max_accel_edit_scaled = max_accel_edit * 2;
    #else
      const xyze_ulong_t &max_accel_edit_scaled = max_accel_edit;
    #endif
    #if HAS_SPINDLE_ACCELERATION
      constexpr uint32_t max_spindle_accel_edit = 99000;
    #endif

    START_MENU();
    BACK_ITEM(MSG_MOTION);

    // M204 P Acceleration
    EDIT_ITEM_FAST(float5_25, MSG_ACC, &planner.settings.acceleration, 25, max_accel);

    #if HAS_EXTRUDERS
      // M204 R Retract Acceleration
      EDIT_ITEM_FAST(float5, MSG_A_RETRACT, &planner.settings.retract_acceleration, 100, planner.settings.max_acceleration_mm_per_s2[E_AXIS_N(motion.extruder)]);
    #endif

    // M204 T Travel Acceleration
    EDIT_ITEM_FAST(float5_25, MSG_A_TRAVEL, &planner.settings.travel_acceleration, 25, max_accel);

    #define EDIT_AMAX(Q,L) EDIT_ITEM_FAST_N(long5_25, _AXIS(Q), MSG_AMAX_N, &planner.settings.max_acceleration_mm_per_s2[_AXIS(Q)], L, max_accel_edit_scaled[_AXIS(Q)], []{ planner.refresh_acceleration_rates(); })
    NUM_AXIS_CODE(
      EDIT_AMAX(A, 100), EDIT_AMAX(B, 100), EDIT_AMAX(C, 10),
      EDIT_AMAX(I,  10), EDIT_AMAX(J,  10), EDIT_AMAX(K, 10),
      EDIT_AMAX(U,  10), EDIT_AMAX(V,  10), EDIT_AMAX(W, 10)
    );

    #if ENABLED(DISTINCT_E_FACTORS)
      EDIT_ITEM_FAST(long5_25, MSG_AMAX_E, &planner.settings.max_acceleration_mm_per_s2[E_AXIS_N(motion.extruder)], 100, max_accel_edit_scaled.e, []{ planner.refresh_acceleration_rates(); });
      for (uint8_t n = 0; n < E_STEPPERS; ++n)
        EDIT_ITEM_FAST_N(long5_25, n, MSG_AMAX_EN, &planner.settings.max_acceleration_mm_per_s2[E_AXIS_N(n)], 100, max_accel_edit_scaled.e, []{
          if (MenuItemBase::itemIndex == motion.extruder)
            planner.refresh_acceleration_rates();
       });
    #elif E_STEPPERS
      EDIT_ITEM_FAST(long5_25, MSG_AMAX_E, &planner.settings.max_acceleration_mm_per_s2[E_AXIS], 100, max_accel_edit_scaled.e, []{ planner.refresh_acceleration_rates(); });
    #endif

    #if HAS_SPINDLE_ACCELERATION
      EDIT_ITEM_FAST(long5_25, MSG_A_SPINDLE, &cutter.acceleration_spindle_deg_per_s2, 100, max_spindle_accel_edit);
    #endif

    #ifdef XY_FREQUENCY_LIMIT
      EDIT_ITEM(int8, MSG_XY_FREQUENCY_LIMIT, &planner.xy_freq_limit_hz, 0, 100, planner.refresh_frequency_limit, true);
      editable.uint8 = uint8_t(LROUND(planner.xy_freq_min_speed_factor * 255)); // percent to u8
      EDIT_ITEM(percent, MSG_XY_FREQUENCY_FEEDRATE, &editable.uint8, 3, 255, []{ planner.set_min_speed_factor_u8(editable.uint8); }, true);
    #endif

    END_MENU();
  }

  #if ENABLED(SHAPING_MENU)

    void menu_advanced_input_shaping() {
      constexpr float min_frequency = TERN(__AVR__, float(STEPPER_TIMER_RATE) / 2 / 0x10000, 1.0f);

      START_MENU();
      BACK_ITEM(MSG_MOTION);

      // M593 F Frequency and D Damping ratio
      #define SHAPING_MENU_FOR_AXIS(A)                                                                                                                                        \
        editable.decimal = stepper.get_shaping_frequency(_AXIS(A));                                                                                                           \
        if (editable.decimal) {                                                                                                                                               \
          ACTION_ITEM_N(_AXIS(A), MSG_SHAPING_DISABLE_N, []{ stepper.set_shaping_frequency(_AXIS(A), 0.0f); ui.refresh(); });                                                   \
          EDIT_ITEM_FAST_N(float41, _AXIS(A), MSG_SHAPING_FREQ_N, &editable.decimal, min_frequency, 200.0f, []{ stepper.set_shaping_frequency(_AXIS(A), editable.decimal); });  \
          editable.decimal = stepper.get_shaping_damping_ratio(_AXIS(A));                                                                                                     \
          EDIT_ITEM_FAST_N(float42_52, _AXIS(A), MSG_SHAPING_ZETA_N, &editable.decimal, 0.0f, 1.0f, []{ stepper.set_shaping_damping_ratio(_AXIS(A), editable.decimal); });      \
        }                                                                                                                                                                     \
        else                                                                                                                                                                  \
          ACTION_ITEM_N(_AXIS(A), MSG_SHAPING_ENABLE_N, []{ stepper.set_shaping_frequency(_AXIS(A), (SHAPING_FREQ_##A) ?: (SHAPING_MIN_FREQ)); ui.refresh(); });

      TERN_(INPUT_SHAPING_X, SHAPING_MENU_FOR_AXIS(X))
      TERN_(INPUT_SHAPING_Y, SHAPING_MENU_FOR_AXIS(Y))
      TERN_(INPUT_SHAPING_Z, SHAPING_MENU_FOR_AXIS(Z))

      END_MENU();
    }

  #endif

  #if ENABLED(CLASSIC_JERK)

    void menu_advanced_jerk() {
      START_MENU();
      BACK_ITEM(MSG_MOTION);

      constexpr xyze_float_t max_jerk_edit =
        #ifdef MAX_JERK_EDIT_VALUES
          MAX_JERK_EDIT_VALUES
        #elif ENABLED(LIMITED_JERK_EDITING)
          #define _JERK2(N) DEFAULT_##N##JERK * 2
          { MAPLIST(_JERK2, LOGICAL_AXIS_NAMES) }
        #else
          LOGICAL_AXIS_ARRAY_1(990)
        #endif
      ;

      LOOP_LOGICAL_AXES(a) {
        if (TERN0(HAS_C_AXIS, a == C_AXIS) || TERN0(HAS_EXTRUDERS, a == E_AXIS))
          EDIT_ITEM_FAST_N(float52sign, a, MSG_VN_JERK, &planner.max_jerk[a], 0.1f, max_jerk_edit[a]);
        else
          EDIT_ITEM_FAST_N(float3, a, MSG_VN_JERK, &planner.max_jerk[a], 1.0f, max_jerk_edit[a]);
      }

      END_MENU();
    }

  #endif

#endif // !SLIM_LCD_MENUS

#if ENABLED(EDITABLE_STEPS_PER_UNIT)

  // M92 Steps-per-mm
  void menu_advanced_steps_per_mm() {
    START_MENU();
    BACK_ITEM(MSG_MOTION);

    LOOP_NUM_AXES(a)
      EDIT_ITEM_FAST_N(float72, a, MSG_N_STEPS, &planner.settings.axis_steps_per_mm[a], 5, 9999, []{ planner.refresh_positioning(); });

    #if ENABLED(DISTINCT_E_FACTORS)
      for (uint8_t n = 0; n < E_STEPPERS; ++n)
        EDIT_ITEM_FAST_N(float72, n, MSG_EN_STEPS, &planner.settings.axis_steps_per_mm[E_AXIS_N(n)], 5, 9999, []{
          const uint8_t e = MenuItemBase::itemIndex;
          if (e == motion.extruder)
            planner.refresh_positioning();
          else
            planner.mm_per_step[E_AXIS_N(e)] = 1.0f / planner.settings.axis_steps_per_mm[E_AXIS_N(e)];
        });
    #elif E_STEPPERS
      EDIT_ITEM_FAST_N(float72, E_AXIS, MSG_N_STEPS, &planner.settings.axis_steps_per_mm[E_AXIS], 5, 9999, []{ planner.refresh_positioning(); });
    #endif

    END_MENU();
  }

#endif // EDITABLE_STEPS_PER_UNIT

#endif // HAS_MARLINUI_MENU
