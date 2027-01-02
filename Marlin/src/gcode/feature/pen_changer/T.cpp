/**
 * Marlin 3D Printer Firmware
 * Copyright (c) 2026 MarlinFirmware [https://github.com/MarlinFirmware/Marlin]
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

#include "../../../inc/MarlinConfig.h"

#if ENABLED(PEN_CHANGER)

#include "../../gcode.h"
#include "../../../feature/pen_changer.h"

/**
 * T0-T<n>: Dock the held pen and pick up pen <n>
 * T-1: Dock the held pen
 * T: Report the held pen
 *
 * Parameters:
 *   S1  Don't move. Just record the pen that the carriage already holds.
 */
void GcodeSuite::T(const uint16_t tool_index) {
  // For 'T' with no parameter report the current pen
  if (parser.string_arg && *parser.string_arg == '*') return pen_changer.report();

  // Count this command as movement / activity
  reset_stepper_timeout();

  // T-1 arrives as 65535. Anything out of int8_t range is passed on as an invalid pen.
  const int16_t new_pen = int16_t(tool_index);
  pen_changer.change(WITHIN(new_pen, -1, INT8_MAX) ? new_pen : INT8_MAX, parser.boolval('S'));
}

#endif // PEN_CHANGER
