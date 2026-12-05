/**
 * Marlin 3D Printer Firmware
 * Copyright (c) 2024 MarlinFirmware [https://github.com/MarlinFirmware/Marlin]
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

#if ENABLED(EDITABLE_HOMING_FEEDRATE)

#include "../gcode.h"
#include "../../module/motion.h"
#include "../../module/settings/setting_gcode.h"

/**
 * M210 - Set homing feedrate for one or more axes
 *        in current units (in/mm) per minute
 *
 *  X[feedrate]  Set X axis homing feedrate
 *  Y[feedrate]  Set Y axis homing feedrate
 *  Z[feedrate]  Set Z axis homing feedrate
 *  A[feedrate]  Set I axis homing feedrate (configured axis name applies)
 *  B[feedrate]  Set J axis homing feedrate (configured axis name applies)
 *  C[feedrate]  Set K axis homing feedrate (configured axis name applies)
 *  U[feedrate]  Set U axis homing feedrate (configured axis name applies)
 *  V[feedrate]  Set V axis homing feedrate (configured axis name applies)
 *  W[feedrate]  Set W axis homing feedrate (configured axis name applies)
 *
 * With no arguments, report the current offsets.
 */
void GcodeSuite::M210() {
  if (!parser.seen_any())
    return M210_report();

  LOOP_NUM_AXES(a)
    if (parser.floatval(AXIS_CHAR(a)) > 0) Motion::homing_settings.feedrate_mm_m.parse(a, AXIS_CHAR(a));
}

void GcodeSuite::M210_report(const bool forReplay/*=true*/) {
  TERN_(MARLIN_SMALL_BUILD, return);

  report_heading_etc(forReplay, F(STR_HOMING_FEEDRATE));

  SERIAL_ECHOPGM("  M210");
  LOOP_NUM_AXES(a) Motion::homing_settings.feedrate_mm_m.report(a, AXIS_CHAR(a));
  SERIAL_EOL();
}

#endif // EDITABLE_HOMING_FEEDRATE
