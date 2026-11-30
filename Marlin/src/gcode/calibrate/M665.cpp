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
#include "../../module/settings/setting_gcode.h"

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

    SettingElemRef<DeltaLength>(delta_height).parse('H');
    SettingElemRef<DeltaLength>(delta_diagonal_rod).parse('L');
    SettingElemRef<DeltaLength>(delta_radius).parse('R');
    SettingElemRef<KinematicsSegments>(segments_per_second).parse('S');
    SettingElemRef<DeltaAngleTrim>(delta_tower_angle_trim.a).parse('X');
    SettingElemRef<DeltaAngleTrim>(delta_tower_angle_trim.b).parse('Y');
    SettingElemRef<DeltaAngleTrim>(delta_tower_angle_trim.c).parse('Z');
    SettingElemRef<DeltaTrim>(delta_diagonal_rod_trim.a).parse('A');
    SettingElemRef<DeltaTrim>(delta_diagonal_rod_trim.b).parse('B');
    SettingElemRef<DeltaTrim>(delta_diagonal_rod_trim.c).parse('C');
    recalc_delta_settings();
  }

  void GcodeSuite::M665_report(const bool forReplay/*=true*/) {
    TERN_(MARLIN_SMALL_BUILD, return);

    report_heading_etc(forReplay, F(STR_DELTA_SETTINGS));
    SERIAL_ECHOPGM("  M665");
    SettingElemRef<DeltaLength>(delta_diagonal_rod).report('L');
    SettingElemRef<DeltaLength>(delta_radius).report('R');
    SettingElemRef<DeltaLength>(delta_height).report('H');
    SettingElemRef<KinematicsSegments>(segments_per_second).report('S');
    SettingElemRef<DeltaAngleTrim>(delta_tower_angle_trim.a).report('X');
    SettingElemRef<DeltaAngleTrim>(delta_tower_angle_trim.b).report('Y');
    SettingElemRef<DeltaAngleTrim>(delta_tower_angle_trim.c).report('Z');
    SettingElemRef<DeltaTrim>(delta_diagonal_rod_trim.a).report('A');
    SettingElemRef<DeltaTrim>(delta_diagonal_rod_trim.b).report('B');
    SettingElemRef<DeltaTrim>(delta_diagonal_rod_trim.c).report('C');
    SERIAL_EOL();
  }

#elif IS_SCARA

  #include "../../module/scara.h"

  /**
   * M665: Set SCARA settings
   *
   * Parameters:
   *
   *   S[segments]          - Segments-per-second
   *
   * Without NO_WORKSPACE_OFFSETS:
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

    SettingElemRef<KinematicsSegments>(segments_per_second).parse('S');

    #if HAS_SCARA_OFFSET

      SettingElemRef<ScaraZOffset>(motion.scara_home_offset.z).parse('Z');

      const bool hasA = parser.seenval('A'), hasP = parser.seenval('P'), hasX = parser.seenval('X');
      const uint8_t sumAPX = hasA + hasP + hasX;
      if (sumAPX) {
        if (sumAPX == 1)
          SettingElemRef<ScaraAngleOffset>(motion.scara_home_offset.a).parse(hasA ? 'A' : hasP ? 'P' : 'X');
        else {
          SERIAL_ERROR_MSG("Only one of A, P, or X is allowed.");
          return;
        }
      }

      const bool hasB = parser.seenval('B'), hasT = parser.seenval('T'), hasY = parser.seenval('Y');
      const uint8_t sumBTY = hasB + hasT + hasY;
      if (sumBTY) {
        if (sumBTY == 1)
          SettingElemRef<ScaraAngleOffset>(motion.scara_home_offset.b).parse(hasB ? 'B' : hasT ? 'T' : 'Y');
        else {
          SERIAL_ERROR_MSG("Only one of B, T, or Y is allowed.");
          return;
        }
      }

    #endif // HAS_SCARA_OFFSET
  }

  void GcodeSuite::M665_report(const bool forReplay/*=true*/) {
    TERN_(MARLIN_SMALL_BUILD, return);

    report_heading_etc(forReplay, F(STR_SCARA_SETTINGS " (" STR_S_SEG_PER_SEC TERN_(HAS_SCARA_OFFSET, " " STR_SCARA_P_T_Z) ")"));
    SERIAL_ECHOPGM("  M665");
    SettingElemRef<KinematicsSegments>(segments_per_second).report('S');
    #if HAS_SCARA_OFFSET
      SettingElemRef<ScaraAngleOffset>(motion.scara_home_offset.a).report('P');
      SettingElemRef<ScaraAngleOffset>(motion.scara_home_offset.b).report('T');
      SettingElemRef<ScaraZOffset>(motion.scara_home_offset.z).report('Z');
    #endif
    SERIAL_EOL();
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
    SettingElemRef<KinematicsSegments>(segments_per_second).parse('S');
    if (parser.seenval('L')) draw_area_min.x = parser.value_linear_units();
    if (parser.seenval('R')) draw_area_max.x = parser.value_linear_units();
    if (parser.seenval('T')) draw_area_max.y = parser.value_linear_units();
    if (parser.seenval('B')) draw_area_min.y = parser.value_linear_units();
    if (parser.seenval('H')) polargraph_max_belt_len = parser.value_linear_units();
  }

  void GcodeSuite::M665_report(const bool forReplay/*=true*/) {
    TERN_(MARLIN_SMALL_BUILD, return);

    report_heading_etc(forReplay, F(STR_POLARGRAPH_SETTINGS));
    SERIAL_ECHOPGM("  M665");
    SettingElemRef<KinematicsSegments>(segments_per_second).report('S');
    SettingElemRef<PolargraphLength>(draw_area_min.x).report('L');
    SettingElemRef<PolargraphLength>(draw_area_max.x).report('R');
    SettingElemRef<PolargraphLength>(draw_area_max.y).report('T');
    SettingElemRef<PolargraphLength>(draw_area_min.y).report('B');
    SettingElemRef<PolargraphLength>(polargraph_max_belt_len).report('H');
    SERIAL_EOL();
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
    SettingElemRef<KinematicsSegments>(segments_per_second).parse('S');
  }

  void GcodeSuite::M665_report(const bool forReplay/*=true*/) {
    TERN_(MARLIN_SMALL_BUILD, return);
    report_heading_etc(forReplay, F(STR_POLAR_SETTINGS));
    SERIAL_ECHOPGM("  M665");
    SettingElemRef<KinematicsSegments>(segments_per_second).report('S');
    SERIAL_EOL();
  }

#endif // POLAR

#endif // IS_KINEMATIC
