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
#include "../../../module/motion.h"
#include "../../../module/planner.h"

/**
 * M218 - Set a pen tip offset, relative to where the carriage expects the tip
 *
 *   T<pen>
 *   X<xoffset>
 *   Y<yoffset>
 */
void GcodeSuite::M218() {

  if (!parser.seen_any()) return M218_report();

  const int16_t p = parser.seenval('T') ? parser.value_int() : pen_changer.pen;
  if (!WITHIN(p, 0, PEN_CHANGER_PENS - 1)) {
    SERIAL_ERROR_MSG("Invalid pen ", p);
    return;
  }

  xy_pos_t off = pen_changer.offset[p];
  if (parser.seenval('X')) off.x = parser.value_linear_units();
  if (parser.seenval('Y')) off.y = parser.value_linear_units();

  // The tip of a held pen moves with its offset
  if (p == pen_changer.pen) {
    planner.synchronize();
    motion.position.x += off.x - pen_changer.offset[p].x;
    motion.position.y += off.y - pen_changer.offset[p].y;
    motion.sync_plan_position();
  }

  pen_changer.offset[p] = off;
}

void GcodeSuite::M218_report(const bool forReplay/*=true*/) {
  TERN_(MARLIN_SMALL_BUILD, return);

  report_heading(forReplay, F("Pen offsets"));
  for (uint8_t p = 0; p < PEN_CHANGER_PENS; ++p) {
    report_echo_start(forReplay);
    SERIAL_ECHOLNPGM_P(
      PSTR("  M218 T"), p,
      SP_X_STR, LINEAR_UNIT(pen_changer.offset[p].x),
      SP_Y_STR, LINEAR_UNIT(pen_changer.offset[p].y)
    );
  }
}

#endif // PEN_CHANGER
