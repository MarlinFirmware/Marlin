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

#if ANY(DELTA, HAS_EXTRA_ENDSTOPS)

#include "../gcode.h"
#include "../../module/settings/setting_gcode.h"

#if ENABLED(DELTA)
  #include "../../module/delta.h"
  #include "../../module/motion.h"
#else
  #include "../../module/endstops.h"
#endif

#define DEBUG_OUT ENABLED(DEBUG_LEVELING_FEATURE)
#include "../../core/debug_out.h"

#if ENABLED(DELTA)

  /**
   * M666: Set Delta endstop adjustments
   *
   * Adjust the endstop offsets on a Delta printer.
   *
   * Parameters:
   *   None    Report current offsets
   *   X<intint>  Adjustment for the X actuator endstop
   *   Y<intint>  Adjustment for the Y actuator endstop
   *   Z<int>  Adjustment for the Z actuator endstop
   */
  void GcodeSuite::M666() {
    DEBUG_SECTION(log_M666, "M666", DEBUGGING(LEVELING));
    bool is_err = false, is_set = false;
    LOOP_NUM_AXES(i) {
      float v;
      if (SettingElemRef<DeltaTrim>(delta_endstop_adj[i]).parse(AXIS_CHAR(i), v)) {
        is_set = true;
        if (v > 0)
          is_err = true;
        else {
          delta_endstop_adj[i] = v;
          if (DEBUGGING(LEVELING)) DEBUG_ECHOLNPGM("delta_endstop_adj[", C(AXIS_CHAR(i)), "] = ", v);
        }
      }
    }
    if (is_err) SERIAL_ECHOLNPGM(GCODE_ERR_MSG("M666 offsets must be <= 0"));
    if (!is_set) M666_report();
  }

  void GcodeSuite::M666_report(const bool forReplay/*=true*/) {
    TERN_(MARLIN_SMALL_BUILD, return);

    report_heading_etc(forReplay, F(STR_ENDSTOP_ADJUSTMENT));
    SERIAL_ECHOPGM("  M666");
    SettingElemRef<DeltaTrim>(delta_endstop_adj.a).report('X');
    SettingElemRef<DeltaTrim>(delta_endstop_adj.b).report('Y');
    SettingElemRef<DeltaTrim>(delta_endstop_adj.c).report('Z');
    SERIAL_EOL();
  }

#else

  /**
   * M666: Set Dual Endstop Offsets
   *
   * Adjust the offsets for dual (or multiple) endstops.
   *
   * Parameters:
   *   None    Report current offsets
   *   X<int>  Offset for the X axis endstops
   *   Y<int>  Offset for the Y axis endstops
   *   Z<int>  Offset for the Z axis endstops
   *
   * Example:
   *  For Triple / Quad Z Endstops:
   *    M666 S2 Z<offset> ; Set Z2 Only
   *    M666 S3 Z<offset> ; Set Z3 Only
   *    M666 S4 Z<offset> ; Set Z4 Only
   *    M666 Z<offset>    ; Set All
   */
  void GcodeSuite::M666() {
    if (!parser.seen_any()) return M666_report();

    endstop_adj_settings_t &adj = Endstops::settings;

    #if ENABLED(X_DUAL_ENDSTOPS)
      adj.x2_endstop_adj.parse('X');
    #endif
    #if ENABLED(Y_DUAL_ENDSTOPS)
      adj.y2_endstop_adj.parse('Y');
    #endif
    #if ENABLED(Z_MULTI_ENDSTOPS)
      #if NUM_Z_STEPPERS == 2
        adj.z2_endstop_adj.parse('Z');
      #else
        const int ind = parser.intval('S');
        #define _SET_ZADJ(N) if (!ind || ind == N) adj.z##N##_endstop_adj.parse('Z');
        REPEAT_S(2, INCREMENT(NUM_Z_STEPPERS), _SET_ZADJ)
      #endif
    #endif
  }

  void GcodeSuite::M666_report(const bool forReplay/*=true*/) {
    TERN_(MARLIN_SMALL_BUILD, return);

    report_heading_etc(forReplay, F(STR_ENDSTOP_ADJUSTMENT));
    const endstop_adj_settings_t &adj = Endstops::settings;
    SERIAL_ECHOPGM("  M666");
    #if ENABLED(X_DUAL_ENDSTOPS)
      adj.x2_endstop_adj.report('X');
      SERIAL_EOL();
    #endif
    #if ENABLED(Y_DUAL_ENDSTOPS)
      adj.y2_endstop_adj.report('Y');
      SERIAL_EOL();
    #endif
    #if ENABLED(Z_MULTI_ENDSTOPS)
      #if NUM_Z_STEPPERS >= 3
        SERIAL_ECHOPGM(" S2");
        adj.z2_endstop_adj.report('Z');
        SERIAL_EOL();
        report_echo_start(forReplay);
        SERIAL_ECHOPGM("  M666 S3");
        adj.z3_endstop_adj.report('Z');
        #if NUM_Z_STEPPERS >= 4
          SERIAL_EOL();
          report_echo_start(forReplay);
          SERIAL_ECHOPGM("  M666 S4");
          adj.z4_endstop_adj.report('Z');
        #endif
      #else
        adj.z2_endstop_adj.report('Z');
      #endif
      SERIAL_EOL();
    #endif
  }

#endif // HAS_EXTRA_ENDSTOPS

#endif // DELTA || HAS_EXTRA_ENDSTOPS
