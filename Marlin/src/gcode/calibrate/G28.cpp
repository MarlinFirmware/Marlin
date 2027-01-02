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

#include "../../inc/MarlinConfig.h"

#include "../gcode.h"

#include "../../module/endstops.h"
#include "../../module/planner.h"
#include "../../module/stepper.h" // for various

#if HAS_HOMING_CURRENT
  #include "../../module/motion.h" // for set/restore_homing_current
#endif

#if HAS_MULTI_HOTEND
  #include "../../module/tool_change.h"
#endif

#if HAS_LEVELING
  #include "../../feature/bedlevel/bedlevel.h"
#endif

#if ANY(SENSORLESS_HOMING, HOMING_HYBRID_THRESHOLD, HAS_HOMING_CURRENT)
  #include "../../feature/tmc_util.h"
#endif

#if HAS_BED_PROBE
  #include "../../module/probe.h"
#endif

#if ENABLED(BLTOUCH)
  #include "../../feature/bltouch.h"
#endif

#if ENABLED(FT_MOTION)
  #include "../../module/ft_motion.h"
#endif

#include "../../lcd/marlinui.h"

#if ENABLED(EXTENSIBLE_UI)
  #include "../../lcd/extui/ui_api.h"
#elif ENABLED(DWIN_CREALITY_LCD)
  #include "../../lcd/dwin/creality/dwin.h"
#elif ENABLED(SOVOL_SV06_RTS)
  #include "../../lcd/sovol_rts/sovol_rts.h"
#endif

#if ENABLED(CREALITY_RTS)
  #include "../../lcd/rts/lcd_rts.h"
#endif

#if ENABLED(LASER_FEATURE)
  #include "../../feature/spindle_laser.h"
#endif

#define DEBUG_OUT ENABLED(DEBUG_LEVELING_FEATURE)
#include "../../core/debug_out.h"

#if ENABLED(QUICK_HOME)

  static void quick_home_xy() {

    // Pretend the current position is 0,0
    motion.position.set(0.0, 0.0);
    motion.sync_plan_position();

    const int x_axis_home_dir = motion.tool_x_home_dir();

    // Use a higher diagonal feedrate so axes move at homing speed
    const float minfr = _MIN(motion.homing_feedrate(X_AXIS), motion.homing_feedrate(Y_AXIS)),
                fr_mm_s = HYPOT(minfr, minfr);

    // Use homing current and Hybrid Threshold for X and Y until this function returns
    TERN_(X_HAS_HOME_CURRENT, const TemporaryHomingCurrent temp_current_x(X_AXIS));
    #if Y_HAS_HOME_CURRENT && NONE(CORE_IS_XY, MARKFORGED_XY, MARKFORGED_YX)
      const TemporaryHomingCurrent temp_current_y(Y_AXIS);
    #endif
    #if ENABLED(HOMING_HYBRID_THRESHOLD)
      const TemporaryHomingHybridThreshold temp_hybrid_thrs_x(X_AXIS);
      #if NONE(CORE_IS_XY, MARKFORGED_XY, MARKFORGED_YX)
        const TemporaryHomingHybridThreshold temp_hybrid_thrs_y(Y_AXIS);
      #endif
    #endif

    #if ENABLED(SENSORLESS_HOMING)
      sensorless_t stealth_states {
        NUM_AXIS_LIST(
          TERN0(X_SENSORLESS, tmc_enable_stallguard(stepperX)),
          TERN0(Y_SENSORLESS, tmc_enable_stallguard(stepperY)),
          false, false, false, false, false, false, false
        )
        , TERN0(X2_SENSORLESS, tmc_enable_stallguard(stepperX2))
        , TERN0(Y2_SENSORLESS, tmc_enable_stallguard(stepperY2))
      };
      TERN_(X_SENSORLESS,  tmc_set_stallguard_speed(stepperX,  minfr));
      TERN_(Y_SENSORLESS,  tmc_set_stallguard_speed(stepperY,  minfr));
      TERN_(X2_SENSORLESS, tmc_set_stallguard_speed(stepperX2, minfr));
      TERN_(Y2_SENSORLESS, tmc_set_stallguard_speed(stepperY2, minfr));
    #endif

    // Back away from the endstops to prevent an early sensorless trigger
    #if ENABLED(SENSORLESS_HOMING) && DISABLED(DELTA) && defined(SENSORLESS_BACKOFF_MM)
      const xyz_float_t backoff = SENSORLESS_BACKOFF_MM;
      const float x_backoff = TERN0(X_SENSORLESS, -ABS(backoff.x) * x_axis_home_dir),
                  y_backoff = TERN0(Y_SENSORLESS, -ABS(backoff.y) * Y_HOME_DIR);
      if (DEBUGGING(LEVELING)) DEBUG_ECHOLNPGM("Sensorless backoff: X", x_backoff, " Y", y_backoff, "mm");
    #else
      constexpr float x_backoff = 0, y_backoff = 0;
    #endif

    // SCARA should move in angular coordinates
    #if IS_SCARA
      // This code is similar to Motion::do_homing_move, but for two axes at once

      #if HAS_DIST_MM_ARG
        const xyze_float_t cart_dist_mm{0};
      #endif

      abce_pos_t target = planner.get_axis_positions_mm();

      if (x_backoff || y_backoff) {
        target[X_AXIS] += x_backoff;
        target[Y_AXIS] += y_backoff;
        planner.buffer_segment(target OPTARG(HAS_DIST_MM_ARG, cart_dist_mm), fr_mm_s, motion.extruder);
        planner.synchronize();
      }

      target[X_AXIS] += 360 * x_axis_home_dir; // Move 360 degrees towards the endstop
      target[Y_AXIS] += 360 * Y_HOME_DIR;      // Move 360 degrees towards the endstop
      planner.buffer_segment(target OPTARG(HAS_DIST_MM_ARG, cart_dist_mm), fr_mm_s, motion.extruder);
      planner.synchronize();

    #else

      if (x_backoff || y_backoff) motion.blocking_move_xy(x_backoff, y_backoff, fr_mm_s);

      const xy_pos_t target = { 1.5f * motion.max_axis_length(X_AXIS) * x_axis_home_dir, 1.5f * motion.max_axis_length(Y_AXIS) * Y_HOME_DIR };

      #if ENABLED(SENSORLESS_HOMING) && HAS_DRIVER(TMC2209)
        /**
         * Only ignore stalls while the axes get up to speed. With Standard Motion the axis with fewer
         * steps skips one now and then. To its driver that's a brief drop in speed, which would keep
         * turning off the stall signal, so the axis could grind against its end.
         */
        const float accel = _MIN(planner.settings.travel_acceleration,
                                 float(planner.settings.max_acceleration_mm_per_s2[X_AXIS]),
                                 float(planner.settings.max_acceleration_mm_per_s2[Y_AXIS]));
        const millis_t up_to_speed_ms = millis() + 100 + millis_t(1000.0f * fr_mm_s / accel);
        motion.position.set(target);
        motion.goto_current_position(fr_mm_s);
        while (planner.busy() && PENDING(millis(), up_to_speed_ms)) marlin.idle();
        TERN_(X_SENSORLESS,  tmc_clear_stallguard_speed(stepperX));
        TERN_(Y_SENSORLESS,  tmc_clear_stallguard_speed(stepperY));
        TERN_(X2_SENSORLESS, tmc_clear_stallguard_speed(stepperX2));
        TERN_(Y2_SENSORLESS, tmc_clear_stallguard_speed(stepperY2));
        planner.synchronize();
      #else
        motion.blocking_move_xy(target, fr_mm_s);
      #endif

    #endif

    endstops.validate_homing_move();

    motion.position.set(0.0, 0.0);

    #if ENABLED(SENSORLESS_HOMING) && DISABLED(ENDSTOPS_ALWAYS_ON_DEFAULT)
      TERN_(X_SENSORLESS, tmc_disable_stallguard(stepperX, stealth_states.x));
      TERN_(X2_SENSORLESS, tmc_disable_stallguard(stepperX2, stealth_states.x2));
      TERN_(Y_SENSORLESS, tmc_disable_stallguard(stepperY, stealth_states.y));
      TERN_(Y2_SENSORLESS, tmc_disable_stallguard(stepperY2, stealth_states.y2));
    #endif
  }

#endif // QUICK_HOME

#if ENABLED(Z_SAFE_HOMING)

  inline void home_z_safely() {
    DEBUG_SECTION(log_G28, "home_z_safely", DEBUGGING(LEVELING));

    // Disallow Z homing if X or Y homing is needed
    if (motion.homing_needed_error(_BV(X_AXIS) | _BV(Y_AXIS))) return;

    // Potentially disable Fixed-Time Motion for homing
    TERN_(FT_MOTION, FTM_DISABLE_IN_SCOPE());

    motion.sync_plan_position();

    /**
     * Move the Z probe (or just the nozzle) to the safe homing point
     * (Z is already at the right height)
     */
    constexpr xy_float_t safe_homing_xy = { Z_SAFE_HOMING_X_POINT, Z_SAFE_HOMING_Y_POINT };
    motion.destination.set(safe_homing_xy, motion.position.z);

    TERN_(HOMING_Z_WITH_PROBE, motion.destination -= probe.offset_xy_at_probe(xy_pos_t(motion.destination)));

    if (motion.can_reach(motion.destination)) {

      if (DEBUGGING(LEVELING)) DEBUG_POS("home_z_safely", motion.destination);

      // Free the active extruder for movement
      TERN_(DUAL_X_CARRIAGE, motion.idex_set_parked(false));

      TERN_(SENSORLESS_HOMING, safe_delay(500)); // Short delay needed to settle

      motion.blocking_move_xy(motion.destination);
      motion.homeaxis(Z_AXIS);
    }
    else {
      LCD_MESSAGE(MSG_ZPROBE_OUT);
      SERIAL_ECHO_MSG(STR_ZPROBE_OUT_SER);
    }
  }

#endif // Z_SAFE_HOMING

#if ENABLED(IMPROVE_HOMING_RELIABILITY)

  motion_state_t begin_slow_homing() {
    motion_state_t motion_state{0};
    motion_state.acceleration.set(planner.settings.max_acceleration_mm_per_s2[X_AXIS],
                                 planner.settings.max_acceleration_mm_per_s2[Y_AXIS]
                                 OPTARG(SLOW_HOMING_Z, planner.settings.max_acceleration_mm_per_s2[Z_AXIS])
                               );
    planner.settings.max_acceleration_mm_per_s2[X_AXIS] = 100;
    planner.settings.max_acceleration_mm_per_s2[Y_AXIS] = 100;
    TERN_(SLOW_HOMING_Z, planner.settings.max_acceleration_mm_per_s2[Z_AXIS] = 100);
    #if ENABLED(CLASSIC_JERK)
      motion_state.jerk_state = planner.max_jerk;
      planner.max_jerk.set(0, 0 OPTARG(SLOW_HOMING_Z, 0));
    #endif
    planner.refresh_acceleration_rates();
    return motion_state;
  }

  void end_slow_homing(const motion_state_t &motion_state) {
    planner.settings.max_acceleration_mm_per_s2[X_AXIS] = motion_state.acceleration.x;
    planner.settings.max_acceleration_mm_per_s2[Y_AXIS] = motion_state.acceleration.y;
    TERN_(SLOW_HOMING_Z, planner.settings.max_acceleration_mm_per_s2[Z_AXIS] = motion_state.acceleration.z);
    TERN_(CLASSIC_JERK, planner.max_jerk = motion_state.jerk_state);
    planner.refresh_acceleration_rates();
  }

#endif // IMPROVE_HOMING_RELIABILITY

/**
 * G28: Auto Home
 *
 * Home all axes according to settings
 *
 * Parameters:
 *  None  Home all axes
 *        With QUICK_HOME enabled XY will home together, then Z.
 *
 *  L<bool>   Force leveling state ON (if possible) or OFF after homing (Requires RESTORE_LEVELING_AFTER_G28 or ENABLE_LEVELING_AFTER_G28)
 *  O         Home only if the position is not known and trusted
 *  R<linear> Raise by n mm/inches before homing
 *  P<bool>   Precise Z homing: after Z homes, probe once more at the current XY using the
 *            bed-leveling probe settings (MULTIPLE_PROBING, etc.) and correct Z.
 *            (Requires PRECISE_Z_HOMING and a bed probe)
 *  H         Hold the current X/Y position when executing a home Z, or if
 *            multiple axes are homed, the position when Z home is executed.
 *            When using a probe for Z Home, positions close to the edge may
 *            fail with position unreachable due to probe/nozzle offset.  This
 *            can be used to avoid a model.
 *
 * Cartesian/SCARA parameters:
 *
 *  X   Home to the X endstop
 *  Y   Home to the Y endstop
 *  Z   Home to the Z endstop
 */
void GcodeSuite::G28() {
  DEBUG_SECTION(log_G28, "G28", DEBUGGING(LEVELING));
  if (DEBUGGING(LEVELING)) log_machine_info();

  #if ENABLED(MARLIN_DEV_MODE)
    if (parser.seen_test('S')) {
      LOOP_NUM_AXES(a) motion.set_axis_is_at_home((AxisEnum)a);
      motion.sync_plan_position();
      SERIAL_ECHOLNPGM("Simulated Homing");
      motion.report_position();
      return;
    }
  #endif

  /**
   * Set the laser power to false to stop the planner from processing the current power setting.
   */
  #if ENABLED(LASER_FEATURE)
    planner.laser_inline.status.isPowered = false;
  #endif

  // Home (O)nly if position is unknown
  if (!motion.axes_should_home() && parser.seen_test('O')) {
    if (DEBUGGING(LEVELING)) DEBUG_ECHOLNPGM("> homing not needed, skip");
    return;
  }

  #if ENABLED(FULL_REPORT_TO_HOST_FEATURE)
    const M_StateEnum old_grblstate = motion.M_State_grbl;
    motion.set_and_report_grblstate(M_HOMING);
  #endif

  TERN_(DWIN_CREALITY_LCD, dwinHomingStart());
  TERN_(CREALITY_RTS, hmiFlag.home_flag = true);
  TERN_(EXTENSIBLE_UI, ExtUI::onHomingStart());

  // From here on a quick stop (M410) aborts homing
  const bool was_homing = planner.homing_in_progress;
  planner.homing_in_progress = true;

  planner.synchronize();          // Wait for planner moves to finish!

  // Never home with the laser on
  #if ENABLED(LASER_FEATURE)
    cutter.power = 0;
    cutter.apply_power(0);
  #endif

  // Count this command as movement / activity
  reset_stepper_timeout();

  #if NUM_AXES

    #if ENABLED(DUAL_X_CARRIAGE)
      bool IDEX_saved_duplication_state = motion.extruder_duplication;
      DualXMode IDEX_saved_mode = motion.idex_mode;
    #endif

    motion.set_soft_endstop_loose(false);  // Reset a leftover 'loose' motion state

    // Disable the leveling matrix before homing
    #if CAN_SET_LEVELING_AFTER_G28
      const bool leveling_restore_state = parser.boolval('L', TERN1(RESTORE_LEVELING_AFTER_G28, planner.leveling_active));
    #endif

    // Cancel any prior G29 session
    TERN_(PROBE_MANUALLY, g29_in_progress = false);

    // Disable leveling before homing
    TERN_(HAS_LEVELING, set_bed_leveling_enabled(false));

    // Reset to the XY plane
    TERN_(CNC_WORKSPACE_PLANES, workspace_plane = PLANE_XY);

    #if ENABLED(IMPROVE_HOMING_RELIABILITY)
      motion_state_t saved_motion_state = begin_slow_homing();
    #endif

    // Potentially disable Fixed-Time Motion for homing
    TERN_(FT_MOTION, FTM_DISABLE_IN_SCOPE());

    #if ENABLED(CNC_COORDINATE_SYSTEMS)
      const int8_t old_coordinate_system = active_coordinate_system;
      (void)select_coordinate_system(-1);
    #endif

    // Always home with tool 0 active
    #if HAS_MULTI_HOTEND
      #if DISABLED(DELTA) || ENABLED(DELTA_HOME_TO_SAFE_ZONE)
        const uint8_t old_tool_index = motion.extruder;
      #endif
      // PARKING_EXTRUDER homing requires different handling of movement / solenoid activation, depending on the side of homing
      #if ENABLED(PARKING_EXTRUDER)
        const bool homed_towards_tool = old_tool_index == TERN(X_HOME_TO_MIN, 0, 1),
                   pe_final_change_must_unpark = parking_extruder_unpark_after_homing(old_tool_index, homed_towards_tool);
      #endif
      #if ENABLED(DUAL_X_CARRIAGE)
        const float old_tool_x = motion.position.x; // The X of the active carriage, which isn't moved by homing Z
      #endif
      tool_change(0, true);
    #endif

    TERN_(HAS_DUPLICATION_MODE, motion.set_extruder_duplication(false));

    motion.remember_feedrate_scaling_off();

    endstops.enable(true); // Enable endstops for next homing move

    // If the laser door opened before this, only the earlier moves are dropped
    TERN_(LASER_DOOR_INTERLOCK, cutter.door_command_done());

    #if HAS_Z_AXIS
      bool finalRaiseZ = false;
    #endif

    #if ENABLED(DELTA)

      constexpr bool doZ = true; // for NANODLP_Z_SYNC if your DLP is on a DELTA

      home_delta();

      TERN_(IMPROVE_HOMING_RELIABILITY, end_slow_homing(saved_motion_state));

    #elif ENABLED(ROTARY_DELTA)

      constexpr bool doZ = true; // for NANODLP_Z_SYNC if your DLP is on a ROTARY_DELTA

      home_rotary_delta();

      TERN_(IMPROVE_HOMING_RELIABILITY, end_slow_homing(saved_motion_state));

    #elif ENABLED(AXEL_TPARA)

      constexpr bool doZ = true; // for NANODLP_Z_SYNC if your DLP is on a TPARA

      home_TPARA();

    #else // !DELTA && !AXEL_TPARA

      #define _UNSAFE(A) TERN0(Z_SAFE_HOMING, homeZZ && motion.axis_should_home(_AXIS(A)))

      const bool homeZZ = TERN0(HAS_Z_AXIS, parser.seen_test('Z')),
                 NUM_AXIS_LIST_(             // Other axes should be homed before Z safe-homing
                   needX = _UNSAFE(X), needY = _UNSAFE(Y), needZ = false, // UNUSED
                   needI = _UNSAFE(I), needJ = _UNSAFE(J), needK = _UNSAFE(K),
                   needU = _UNSAFE(U), needV = _UNSAFE(V), needW = _UNSAFE(W)
                 )
                 NUM_AXIS_LIST_(             // Home each axis if needed or flagged
                   homeX = needX || parser.seen_test('X'),
                   homeY = needY || parser.seen_test('Y'),
                   homeZ = homeZZ,
                   homeI = needI || parser.seen_test(AXIS4_NAME), homeJ = needJ || parser.seen_test(AXIS5_NAME),
                   homeK = needK || parser.seen_test(AXIS6_NAME), homeU = needU || parser.seen_test(AXIS7_NAME),
                   homeV = needV || parser.seen_test(AXIS8_NAME), homeW = needW || parser.seen_test(AXIS9_NAME)
                 )
                 home_all = NUM_AXIS_GANG_(  // Home-all if all or none are flagged
                      homeX == homeX, && homeY == homeX, && homeZ == homeX,
                   && homeI == homeX, && homeJ == homeX, && homeK == homeX,
                   && homeU == homeX, && homeV == homeX, && homeW == homeX
                 )
                 NUM_AXIS_LIST(
                   doX = home_all || homeX, doY = home_all || homeY, doZ = home_all || homeZ,
                   doI = home_all || homeI, doJ = home_all || homeJ, doK = home_all || homeK,
                   doU = home_all || homeU, doV = home_all || homeV, doW = home_all || homeW
                 );

      UNUSED(homeZZ);

      #if !HAS_Y_AXIS
        constexpr bool doY = false;
      #endif

      #if HAS_Z_AXIS

        UNUSED(needZ);

        // Z may home first, e.g., when homing away from the bed.
        // This is also permitted when homing with a Z endstop.
        if (TERN0(HOME_Z_FIRST, doZ)) motion.homeaxis(Z_AXIS);

        // 'R' to specify a specific raise. 'R0' indicates no raise, e.g., for recovery.resume
        // When 'R0' is used, there should already be adequate clearance, e.g., from homing Z to max.
        const bool seenR = parser.seenval('R');

        // Use raise given by 'R' or Z_CLEARANCE_FOR_HOMING (above the probe trigger point)
        float z_homing_height = seenR ? parser.value_linear_units() : Z_CLEARANCE_FOR_HOMING;

        // Check for any lateral motion that might require clearance
        const bool may_skate = seenR || NUM_AXIS_ANY(doX, doY, TERN0(Z_SAFE_HOMING, doZ), doI, doJ, doK, doU, doV, doW);

        if (seenR && z_homing_height == 0) {
          if (DEBUGGING(LEVELING)) DEBUG_ECHOLNPGM("R0 = No Z raise");
        }
        else {
          bool with_probe = ENABLED(HOMING_Z_WITH_PROBE);
          // Raise above the current Z (which should be synced in the planner)
          // The "height" for Z is a coordinate. But if Z is not trusted/homed make it relative.
          if (seenR || !(motion.z_min_trusted || motion.axis_should_home(Z_AXIS))) {
            z_homing_height += motion.position.z;
            with_probe = false;
          }

          if (may_skate) {
            // Apply Z clearance before doing any lateral motion
            if (DEBUGGING(LEVELING)) DEBUG_ECHOLNPGM("Raise Z before homing:");
            motion.do_z_clearance(z_homing_height, with_probe);
          }
        }

        // Init BLTouch ahead of any lateral motion, even if not homing with the probe
        TERN_(BLTOUCH, if (may_skate) bltouch.init());

      #endif // HAS_Z_AXIS

      // Diagonal move first if both are homing
      TERN_(QUICK_HOME, if (doX && doY) quick_home_xy());

      #if HAS_Y_AXIS
        // Home Y (before X)
        if (ENABLED(HOME_Y_BEFORE_X) && (doY || TERN0(CODEPENDENT_XY_HOMING, doX)))
          motion.homeaxis(Y_AXIS);
      #endif

      // Home X
      #if HAS_X_AXIS
        if (doX || (doY && ENABLED(CODEPENDENT_XY_HOMING) && DISABLED(HOME_Y_BEFORE_X))) {
          #if ENABLED(DUAL_X_CARRIAGE)
            motion.idex_home_x();
          #else

            #if ENABLED(SCARA) && DISABLED(HOME_Y_BEFORE_X)
              DISABLE_AXIS_Y(); // Allow elbow to be dragged around freely during shoulder homing
            #endif

            motion.homeaxis(X_AXIS);
          #endif
        }
      #endif // HAS_X_AXIS

      #if ALL(FOAMCUTTER_XYUV, HAS_I_AXIS)
        // Home I (after X)
        if (doI) motion.homeaxis(I_AXIS);
      #endif

      #if HAS_Y_AXIS
        // Home Y (after X)
        if (DISABLED(HOME_Y_BEFORE_X) && doY) motion.homeaxis(Y_AXIS);
      #endif

      #if ALL(FOAMCUTTER_XYUV, HAS_J_AXIS)
        // Home J (after Y)
        if (doJ) motion.homeaxis(J_AXIS);
      #endif

      TERN_(IMPROVE_HOMING_RELIABILITY, end_slow_homing(saved_motion_state));

      #if ENABLED(FOAMCUTTER_XYUV)

        // Skip homing of unused Z axis for foamcutters
        if (doZ) motion.set_axis_is_at_home(Z_AXIS);

      #elif HAS_Z_AXIS

        // Home Z last if homing towards the bed
        #if DISABLED(HOME_Z_FIRST)
          if (doZ) {
            #if ANY(Z_MULTI_ENDSTOPS, Z_STEPPER_AUTO_ALIGN)
              stepper.set_all_z_lock(false);
              stepper.set_separate_multi_axis(false);
            #endif

            #if ENABLED(Z_SAFE_HOMING)
              // H means hold the current X/Y position when probing.
              // Otherwise move to the define safe X/Y position before homing Z.
              if (!parser.seen_test('H'))
                home_z_safely();
              else
                motion.homeaxis(Z_AXIS);
            #else
              motion.homeaxis(Z_AXIS);
            #endif

            #if ANY(Z_HOME_TO_MIN, ALLOW_Z_AFTER_HOMING)
              finalRaiseZ = true;
            #endif
          }
        #endif

        SECONDARY_AXIS_CODE(
          if (doI) motion.homeaxis(I_AXIS),
          if (doJ) motion.homeaxis(J_AXIS),
          if (doK) motion.homeaxis(K_AXIS),
          if (doU) motion.homeaxis(U_AXIS),
          if (doV) motion.homeaxis(V_AXIS),
          if (doW) motion.homeaxis(W_AXIS)
        );

      #endif // HAS_Z_AXIS

      motion.sync_plan_position();

    #endif // !DELTA && !AXEL_TPARA

    /**
     * Preserve DXC mode across a G28 for IDEX printers in DXC_DUPLICATION_MODE.
     * This is important because it lets a user use the LCD Panel to set an IDEX Duplication mode, and
     * then print a standard G-Code file that contains a single print that does a G28 and has no other
     * IDEX specific commands in it.
     */
    #if ENABLED(DUAL_X_CARRIAGE)
      if (motion.idex_is_duplicating()) {
        TERN_(IMPROVE_HOMING_RELIABILITY, saved_motion_state = begin_slow_homing());
        motion.idex_home_x();
        motion.idex_mode = IDEX_saved_mode;
        motion.set_extruder_duplication(IDEX_saved_duplication_state);
        TERN_(IMPROVE_HOMING_RELIABILITY, end_slow_homing(saved_motion_state));
      }
    #endif // DUAL_X_CARRIAGE

    endstops.not_homing();

    // Clear endstop state for polled stallGuard endstops
    TERN_(SPI_ENDSTOPS, endstops.clear_endstop_state());

    /**
     * P: Precise Z homing. Re-probe at the current XY with the bed-leveling probe
     * (MULTIPLE_PROBING, EXTRA_PROBING, PROBING_HEATERS_OFF, etc. all apply) and
     * correct the Z position by the measured error. Only done when Z was homed.
     */
    #if ENABLED(PRECISE_Z_HOMING)
      if (doZ && parser.boolval('P') && !planner.homing_aborted) {
        probe.use_probing_tool();
        const float z_err = probe.probe_at_point(motion.position.x, motion.position.y, PROBE_PT_RAISE, 0, false);
        probe.use_probing_tool(false);
        if (DEBUGGING(LEVELING)) DEBUG_ECHOLNPGM("G28 P Z correction: ", z_err);
        if (!isnan(z_err)) {
          motion.position.z -= z_err;
          motion.sync_plan_position();
        }
      }
    #endif

    // Move to a height where we can use the full xy-area
    TERN_(DELTA_HOME_TO_SAFE_ZONE, motion.blocking_move_z(delta_clip_start_height));

    #if HAS_Z_AXIS
      // Move to the configured Z only if Z was homed to MIN, because machines that
      // home to MAX historically expect 'G28 Z' to be safe to use at the end of a
      // print, and do_move_after_z_homing is not very nuanced.
      if (finalRaiseZ) motion.do_move_after_z_homing();
    #endif

    // Y and Z are homed after idex_home_x set the parked position, so refresh them
    #if ENABLED(DUAL_X_CARRIAGE)
      if (doY) motion.idex_update_parked(Y_AXIS);
      TERN_(HAS_Z_AXIS, if (doZ) motion.idex_update_parked(Z_AXIS));
    #endif

    TERN_(CAN_SET_LEVELING_AFTER_G28, if (leveling_restore_state) set_bed_leveling_enabled());

    // Restore the active tool after homing
    #if HAS_MULTI_HOTEND && (DISABLED(DELTA) || ENABLED(DELTA_HOME_TO_SAFE_ZONE))
      #if ENABLED(DUAL_X_CARRIAGE)
        if (!doX) {
          // X wasn't homed, so the carriage didn't move. Switch back with no move
          // and restore its X so it isn't sent to the position of T0.
          tool_change(old_tool_index, true);
          if (old_tool_index) {
            motion.position.x = old_tool_x;
            motion.idex_set_parked(false);
            motion.sync_plan_position();
          }
        }
      #endif

      if (TERN1(DUAL_X_CARRIAGE, doX))
        tool_change(old_tool_index, TERN(PARKING_EXTRUDER, !pe_final_change_must_unpark, DISABLED(DUAL_X_CARRIAGE)));   // Do move if one of these
    #endif

    #ifdef XY_AFTER_HOMING
      if (!motion.axes_should_home(_BV(X_AXIS) | _BV(Y_AXIS)))
        motion.blocking_move(xy_pos_t(XY_AFTER_HOMING));
    #endif

    motion.restore_feedrate_and_scaling();

    // Reload workspace offsets
    TERN_(CNC_COORDINATE_SYSTEMS, (void)select_coordinate_system(old_coordinate_system));

    if (ENABLED(NANODLP_Z_SYNC) && (ENABLED(NANODLP_ALL_AXIS) || TERN0(HAS_Z_AXIS, doZ)))
      SERIAL_ECHOLNPGM(STR_Z_MOVE_COMP);

  #endif // NUM_AXES

  const bool aborted = planner.homing_aborted;
  if (!was_homing) {
    if (aborted) {
      // Refused moves left the logical position wrong, so take it from the steppers
      planner.synchronize();
      planner.homing_aborted = false;
      motion.set_all_unhomed();
      motion.set_current_from_steppers_for_axis(ALL_AXES_ENUM);
      motion.sync_plan_position();
      SERIAL_ECHO_MSG("Homing aborted");
    }
    planner.homing_in_progress = planner.homing_aborted = false;
  }

  ui.refresh();

  TERN_(SOVOL_SV06_RTS, RTS_MoveAxisHoming());
  TERN_(DWIN_CREALITY_LCD, dwinHomingDone());
  TERN_(EXTENSIBLE_UI, ExtUI::onHomingDone());

  #if ENABLED(CREALITY_RTS)
    hmiFlag.home_flag = false;
    RTS_MoveAxisHoming();
    //DEBUG_ECHOLNPGM(" leveling_flag=: ", hmiFlag.leveling_flag);
    // If it is in leveling, the automatic compensation function will not be restored
    //process_subcommands_now_P(hmiFlag.leveling_flag ? PSTR("M420 S0") : PSTR("M420 S1 Z10"));
  #endif

  motion.report_position();

  TERN_(FULL_REPORT_TO_HOST_FEATURE, motion.set_and_report_grblstate(old_grblstate));

  #ifdef EVENT_GCODE_AFTER_HOMING
    if (!aborted) gcode.process_subcommands_now(F(EVENT_GCODE_AFTER_HOMING));
  #endif

}
