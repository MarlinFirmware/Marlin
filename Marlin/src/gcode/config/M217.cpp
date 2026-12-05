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

#include "../../inc/MarlinConfigPre.h"

#if HAS_MULTI_EXTRUDER

#include "../gcode.h"
#include "../../module/settings/setting_gcode.h"

#if HAS_TOOLCHANGE
  #include "../../module/tool_change.h"
#endif

#if ENABLED(TOOLCHANGE_MIGRATION_FEATURE)
  #include "../../module/motion.h" // for motion.extruder
#endif

/**
 * M217 - Set toolchange parameters
 *
 *  // Tool change command
 *  Q           Prime active tool and exit
 *
 *  // Tool change settings
 *  S[linear]     Swap length
 *  B[linear]     Extra Swap resume length
 *  E[linear]     Extra Prime length (as used by M217 Q)
 *  G[linear]     Cutting wipe retract length (<=100mm)
 *  R[linear/min] Retract speed
 *  U[linear/min] UnRetract speed
 *  P[linear/min] Prime speed
 *  V[linear]     0/1 Enable auto prime first extruder used
 *  W[linear]     0/1 Enable park & Z Raise
 *  X[linear]     Park X (Requires TOOLCHANGE_PARK)
 *  Y[linear]     Park Y (Requires TOOLCHANGE_PARK and NUM_AXES >= 2)
 *  I[linear]     Park I (Requires TOOLCHANGE_PARK and NUM_AXES >= 4)
 *  J[linear]     Park J (Requires TOOLCHANGE_PARK and NUM_AXES >= 5)
 *  K[linear]     Park K (Requires TOOLCHANGE_PARK and NUM_AXES >= 6)
 *  C[linear]     Park U (Requires TOOLCHANGE_PARK and NUM_AXES >= 7)
 *  H[linear]     Park V (Requires TOOLCHANGE_PARK and NUM_AXES >= 8)
 *  O[linear]     Park W (Requires TOOLCHANGE_PARK and NUM_AXES >= 9)
 *  Z[linear]     Z Raise
 *  F[speed]      Fan Speed 0-255
 *  D[seconds]    Fan time
 *
 * Tool migration settings
 *  A[0|1]      Enable auto-migration on runout
 *  L[index]    Last extruder to use for auto-migration
 *
 * Tool migration command
 *  T[index]    Migrate to next extruder or the given extruder
 */
void GcodeSuite::M217() {

  #if ENABLED(TOOLCHANGE_FILAMENT_SWAP)

    if (parser.seen('Q')) { tool_change_prime(); return; }

    toolchange_settings.swap_length.parse('S');
    toolchange_settings.extra_resume.parse('B');
    toolchange_settings.extra_prime.parse('E');
    toolchange_settings.prime_speed.parse('P');
    toolchange_settings.wipe_retract.parse('G');
    toolchange_settings.retract_speed.parse('R');
    toolchange_settings.unretract_speed.parse('U');
    #if TOOLCHANGE_FS_FAN >= 0 && HAS_FAN
      toolchange_settings.fan_speed.parse('F');
      toolchange_settings.fan_time.parse('D');
    #endif
  #endif

  #if ENABLED(TOOLCHANGE_FS_PRIME_FIRST_USED)
    if (parser.seenval('V')) { enable_first_prime = parser.value_linear_units(); }
  #endif

  #if ENABLED(TOOLCHANGE_PARK)
    toolchange_settings.enable_park.parse('W');
    #if HAS_X_AXIS
      toolchange_settings.change_point.parse(X_AXIS, 'X');
    #endif
    #if HAS_Y_AXIS
      toolchange_settings.change_point.parse(Y_AXIS, 'Y');
    #endif
    #if HAS_I_AXIS
      toolchange_settings.change_point.parse(I_AXIS, 'I');
    #endif
    #if HAS_J_AXIS
      toolchange_settings.change_point.parse(J_AXIS, 'J');
    #endif
    #if HAS_K_AXIS
      toolchange_settings.change_point.parse(K_AXIS, 'K');
    #endif
    #if HAS_U_AXIS
      toolchange_settings.change_point.parse(U_AXIS, 'C');
    #endif
    #if HAS_V_AXIS
      toolchange_settings.change_point.parse(V_AXIS, 'H');
    #endif
    #if HAS_W_AXIS
      toolchange_settings.change_point.parse(W_AXIS, 'O');
    #endif
  #endif

  #if HAS_Z_AXIS && HAS_TOOLCHANGE
    toolchange_settings.z_raise.parse('Z');
  #endif

  #if ENABLED(TOOLCHANGE_MIGRATION_FEATURE)
    migration.target = 0;       // 0 = disabled

    if (parser.seenval('L')) {  // Last
      const int16_t lval = parser.value_int();
      if (WITHIN(lval, 0, EXTRUDERS - 1)) {
        migration.last = lval;
        migration.automode = (motion.extruder < migration.last);
      }
    }

    if (parser.seen('A'))       // Auto on/off
      migration.automode = parser.value_bool();

    if (parser.seen('T')) {     // Migrate now
      if (parser.has_value()) {
        const int16_t tval = parser.value_int();
        if (WITHIN(tval, 0, EXTRUDERS - 1) && tval != motion.extruder) {
          migration.target = tval + 1;
          extruder_migration();
          migration.target = 0; // disable
          return;
        }
        else
          migration.target = 0; // disable
      }
      else {
        extruder_migration();
        return;
      }
    }

  #endif

  M217_report();
}

void GcodeSuite::M217_report(const bool forReplay/*=true*/) {
  TERN_(MARLIN_SMALL_BUILD, return);

  report_heading_etc(forReplay, F(STR_TOOL_CHANGING));

  SERIAL_ECHOPGM("  M217");

  #if ENABLED(TOOLCHANGE_FILAMENT_SWAP)
    toolchange_settings.swap_length.report('S');
    toolchange_settings.extra_resume.report('B');
    toolchange_settings.extra_prime.report('E');
    toolchange_settings.prime_speed.report('P');
    toolchange_settings.wipe_retract.report('G');
    toolchange_settings.retract_speed.report('R');
    toolchange_settings.unretract_speed.report('U');
    toolchange_settings.fan_speed.report('F');
    toolchange_settings.fan_time.report('D');

    #if ENABLED(TOOLCHANGE_MIGRATION_FEATURE)
      SERIAL_ECHOPGM(" A", migration.automode, " L", LINEAR_UNIT(migration.last));
    #endif

    #if ENABLED(TOOLCHANGE_PARK)
      toolchange_settings.enable_park.report('W');
      #if HAS_X_AXIS
        toolchange_settings.change_point.report(X_AXIS, 'X');
      #endif
      #if HAS_Y_AXIS
        toolchange_settings.change_point.report(Y_AXIS, 'Y');
      #endif
      #if HAS_I_AXIS
        toolchange_settings.change_point.report(I_AXIS, 'I');
      #endif
      #if HAS_J_AXIS
        toolchange_settings.change_point.report(J_AXIS, 'J');
      #endif
      #if HAS_K_AXIS
        toolchange_settings.change_point.report(K_AXIS, 'K');
      #endif
      #if HAS_U_AXIS
        toolchange_settings.change_point.report(U_AXIS, 'C');
      #endif
      #if HAS_V_AXIS
        toolchange_settings.change_point.report(V_AXIS, 'H');
      #endif
      #if HAS_W_AXIS
        toolchange_settings.change_point.report(W_AXIS, 'O');
      #endif
    #endif

    #if ENABLED(TOOLCHANGE_FS_PRIME_FIRST_USED)
      SERIAL_ECHOPGM(" V", LINEAR_UNIT(enable_first_prime));
    #endif

  #endif

  toolchange_settings.z_raise.report('Z');
  SERIAL_EOL();
}

#endif // HAS_MULTI_EXTRUDER
