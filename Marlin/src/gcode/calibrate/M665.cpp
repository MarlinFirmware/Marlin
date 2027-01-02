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

#if IS_KINEMATIC

#include "../gcode.h"
#include "../../module/motion.h"

#if ENABLED(DELTA)

  #include "../../module/delta.h"

  /**
   * M665: Set delta configurations
   *
   *    H = delta height
   *    L = diagonal rod
   *    R = delta radius
   *    S = segments per second
   *    X = Alpha (Tower 1) angle trim
   *    Y = Beta  (Tower 2) angle trim
   *    Z = Gamma (Tower 3) angle trim
   *    A = Alpha (Tower 1) diagonal rod trim
   *    B = Beta  (Tower 2) diagonal rod trim
   *    C = Gamma (Tower 3) diagonal rod trim
   */
  void GcodeSuite::M665() {
    if (!parser.seen_any()) return M665_report();

    if (parser.seenval('H')) delta_height              = parser.value_linear_units();
    if (parser.seenval('L')) delta_diagonal_rod        = parser.value_linear_units();
    if (parser.seenval('R')) delta_radius              = parser.value_linear_units();
    if (parser.seenval('S')) segments_per_second       = parser.value_float();
    if (parser.seenval('X')) delta_tower_angle_trim.a  = parser.value_float();
    if (parser.seenval('Y')) delta_tower_angle_trim.b  = parser.value_float();
    if (parser.seenval('Z')) delta_tower_angle_trim.c  = parser.value_float();
    if (parser.seenval('A')) delta_diagonal_rod_trim.a = parser.value_float();
    if (parser.seenval('B')) delta_diagonal_rod_trim.b = parser.value_float();
    if (parser.seenval('C')) delta_diagonal_rod_trim.c = parser.value_float();
    recalc_delta_settings();
  }

  void GcodeSuite::M665_report(const bool forReplay/*=true*/) {
    TERN_(MARLIN_SMALL_BUILD, return);

    report_heading_etc(forReplay, F(STR_DELTA_SETTINGS));
    SERIAL_ECHOLNPGM_P(
        PSTR("  M665 L"), LINEAR_UNIT(delta_diagonal_rod)
      , PSTR(" R"), LINEAR_UNIT(delta_radius)
      , PSTR(" H"), LINEAR_UNIT(delta_height)
      , PSTR(" S"), segments_per_second
      , SP_X_STR, LINEAR_UNIT(delta_tower_angle_trim.a)
      , SP_Y_STR, LINEAR_UNIT(delta_tower_angle_trim.b)
      , SP_Z_STR, LINEAR_UNIT(delta_tower_angle_trim.c)
      , PSTR(" A"), LINEAR_UNIT(delta_diagonal_rod_trim.a)
      , PSTR(" B"), LINEAR_UNIT(delta_diagonal_rod_trim.b)
      , PSTR(" C"), LINEAR_UNIT(delta_diagonal_rod_trim.c)
    );
  }

#elif ENABLED(ROTARY_DELTA)

  #include "../../module/rotary_delta.h"

  /**
   * M665: Set rotary delta configurations
   *
   *    H = height of the arm pivots above the bed, less the nozzle's distance below the effector joints
   *    R = base radius, bed center axis to the arm pivots
   *    E = effector radius, effector center to its rod joints
   *    U = upper arm length
   *    L = lower arm (rod) length
   *    T = arm angle at the endstops
   *    S = segments per second
   *    A = Arm A home angle trim
   *    B = Arm B home angle trim
   *    C = Arm C home angle trim
   */
  void GcodeSuite::M665() {
    if (!parser.seen_any()) return M665_report();

    rotary_delta_t geom = rotary_delta;
    float sps = segments_per_second;
    if (parser.seenval('H')) geom.height          = parser.value_linear_units();
    if (parser.seenval('R')) geom.base_radius     = parser.value_linear_units();
    if (parser.seenval('E')) geom.effector_radius = parser.value_linear_units();
    if (parser.seenval('U')) geom.upper_arm       = parser.value_linear_units();
    if (parser.seenval('L')) geom.lower_arm       = parser.value_linear_units();
    if (parser.seenval('T')) geom.home_angle      = parser.value_float();
    if (parser.seenval('S')) sps                  = parser.value_float();
    if (parser.seenval('A')) geom.angle_trim.a    = parser.value_float();
    if (parser.seenval('B')) geom.angle_trim.b    = parser.value_float();
    if (parser.seenval('C')) geom.angle_trim.c    = parser.value_float();

    // Change nothing if any value is unusable
    if (!(sps >= 1) || !rotary_delta_is_valid(geom)) {
      SERIAL_ERROR_MSG("M665 values out of range");
      return;
    }

    rotary_delta = geom;
    segments_per_second = sps;
    recalc_rotary_delta_settings();
  }

  void GcodeSuite::M665_report(const bool forReplay/*=true*/) {
    TERN_(MARLIN_SMALL_BUILD, return);

    report_heading_etc(forReplay, F(STR_ROTARY_DELTA_SETTINGS));
    SERIAL_ECHOLNPGM_P(
        PSTR("  M665 H"), LINEAR_UNIT(rotary_delta.height)
      , PSTR(" R"), LINEAR_UNIT(rotary_delta.base_radius)
      , SP_E_STR, LINEAR_UNIT(rotary_delta.effector_radius)
      , PSTR(" U"), LINEAR_UNIT(rotary_delta.upper_arm)
      , PSTR(" L"), LINEAR_UNIT(rotary_delta.lower_arm)
      , PSTR(" T"), rotary_delta.home_angle
      , PSTR(" S"), segments_per_second
      , PSTR(" A"), rotary_delta.angle_trim.a
      , PSTR(" B"), rotary_delta.angle_trim.b
      , PSTR(" C"), rotary_delta.angle_trim.c
    );
  }

#elif IS_SCARA

  #include "../../module/scara.h"

  /**
   * M665: Set SCARA settings
   *
   * Parameters:
   *
   *   S[segments]          - Segments-per-second
   *   D[dir]               - (SCARA) Direction the elbow bends: 1 = counterclockwise, -1 = clockwise. If the arm is
   *                          homed it goes out to full extension and comes back with the elbow on the other side.
   *                          Homing sets it from the side of SCARA_HOME_PSI. Not saved.
   *
   * Without NO_HOME_OFFSETS:
   *
   *   P[theta-psi-offset]  - Theta-Psi offset, added to the shoulder (A/X) angle
   *   T[theta-offset]      - Theta     offset, added to the elbow    (B/Y) angle
   *   Z[z-offset]          - Z offset, added to Z
   *
   *   A, P, and X are all aliases for the shoulder angle
   *   B, T, and Y are all aliases for the elbow angle
   */
  void GcodeSuite::M665() {
    if (!parser.seen_any()) return M665_report();

    if (parser.seenval('S')) segments_per_second = parser.value_float();

    #if ENABLED(SCARA)
      if (parser.seenval('D') && !scara_set_elbow_dir(parser.value_int())) return;
    #endif

    #if HAS_SCARA_OFFSET

      if (parser.seenval('Z')) motion.scara_home_offset.z = parser.value_linear_units();

      const bool hasA = parser.seenval('A'), hasP = parser.seenval('P'), hasX = parser.seenval('X');
      const uint8_t sumAPX = hasA + hasP + hasX;
      if (sumAPX) {
        if (sumAPX == 1)
          motion.scara_home_offset.a = parser.value_float();
        else {
          SERIAL_ERROR_MSG("Only one of A, P, or X is allowed.");
          return;
        }
      }

      const bool hasB = parser.seenval('B'), hasT = parser.seenval('T'), hasY = parser.seenval('Y');
      const uint8_t sumBTY = hasB + hasT + hasY;
      if (sumBTY) {
        if (sumBTY == 1)
          motion.scara_home_offset.b = parser.value_float();
        else {
          SERIAL_ERROR_MSG("Only one of B, T, or Y is allowed.");
          return;
        }
      }

    #endif // HAS_SCARA_OFFSET
  }

  void GcodeSuite::M665_report(const bool forReplay/*=true*/) {
    TERN_(MARLIN_SMALL_BUILD, return);

    report_heading_etc(forReplay, F(STR_SCARA_SETTINGS " (" STR_S_SEG_PER_SEC TERN_(SCARA, " D<elbow-dir>") TERN_(HAS_SCARA_OFFSET, " " STR_SCARA_P_T_Z) ")"));
    SERIAL_ECHOLNPGM_P(
      PSTR("  M665 S"), segments_per_second
      #if ENABLED(SCARA)
        , PSTR(" D"), scara_elbow_dir
      #endif
      #if HAS_SCARA_OFFSET
        , SP_P_STR, motion.scara_home_offset.a
        , SP_T_STR, motion.scara_home_offset.b
        , SP_Z_STR, LINEAR_UNIT(motion.scara_home_offset.z)
      #endif
    );
  }

#elif ENABLED(POLARGRAPH)

  #include "../../module/polargraph.h"

  /**
   * M665: Set POLARGRAPH settings
   *
   * Parameters:
   *
   *   S[segments]  - Segments-per-second
   *   L[left]      - Work area minimum X
   *   R[right]     - Work area maximum X
   *   T[top]       - Work area maximum Y
   *   B[bottom]    - Work area minimum Y
   *   H[length]    - Maximum belt length
   */
  void GcodeSuite::M665() {
    if (!parser.seen_any()) return M665_report();
    if (parser.seenval('S')) segments_per_second = parser.value_float();
    if (parser.seenval('L')) draw_area_min.x = parser.value_linear_units();
    if (parser.seenval('R')) draw_area_max.x = parser.value_linear_units();
    if (parser.seenval('T')) draw_area_max.y = parser.value_linear_units();
    if (parser.seenval('B')) draw_area_min.y = parser.value_linear_units();
    if (parser.seenval('H')) polargraph_max_belt_len = parser.value_linear_units();
  }

  void GcodeSuite::M665_report(const bool forReplay/*=true*/) {
    TERN_(MARLIN_SMALL_BUILD, return);

    report_heading_etc(forReplay, F(STR_POLARGRAPH_SETTINGS));
    SERIAL_ECHOLNPGM_P(
      PSTR("  M665 S"), LINEAR_UNIT(segments_per_second),
      PSTR(" L"), LINEAR_UNIT(draw_area_min.x),
      PSTR(" R"), LINEAR_UNIT(draw_area_max.x),
      SP_T_STR, LINEAR_UNIT(draw_area_max.y),
      SP_B_STR, LINEAR_UNIT(draw_area_min.y),
      PSTR(" H"), LINEAR_UNIT(polargraph_max_belt_len)
    );
  }

#elif ENABLED(POLAR)

  #include "../../module/polar.h"

  /**
   * M665: Set POLAR settings
   * Parameters:
   *   S[segments]  - Segments-per-second
   */
  void GcodeSuite::M665() {
    if (!parser.seen_any()) return M665_report();
    if (parser.seenval('S')) segments_per_second = parser.value_float();
  }

  void GcodeSuite::M665_report(const bool forReplay/*=true*/) {
    TERN_(MARLIN_SMALL_BUILD, return);
    report_heading_etc(forReplay, F(STR_POLAR_SETTINGS));
    SERIAL_ECHOLNPGM_P(PSTR("  M665 S"), segments_per_second);
  }

#endif // POLAR

#endif // IS_KINEMATIC
