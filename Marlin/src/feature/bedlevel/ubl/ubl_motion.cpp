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

#include "../../../inc/MarlinConfig.h"

#if ENABLED(AUTO_BED_LEVELING_UBL) && IS_CARTESIAN && DISABLED(SEGMENT_LEVELED_MOVES)

#include "../bedlevel.h"
#include "../../../module/motion.h"

/**
 * Prepare a mesh-leveled linear move in a Cartesian setup,
 * splitting the move where it crosses mesh lines.
 * The Planner applies leveling to each segment.
 */
void unified_bed_leveling::line_to_destination(const feedRate_t scaled_fr_mm_s) {
  const xyze_pos_t start = motion.position, end = motion.destination;
  const xy_uint8_t scel = cell_indexes(start), ecel = cell_indexes(end);

  // Mesh lines left to cross on each axis
  xy_uint8_t todo = scel.diff(ecel);

  if (todo.x || todo.y) {
    const xyze_float_t dist = end - start;
    const xy_int8_t dir = { int8_t(ecel.x > scel.x ? 1 : -1), int8_t(ecel.y > scel.y ? 1 : -1) };

    // The next mesh line on each axis, in the direction of travel
    xy_int8_t line = { int8_t(scel.x + (dir.x > 0)), int8_t(scel.y + (dir.y > 0)) };

    const float inv_dx = todo.x ? 1.0f / dist.x : 0.0f,
                inv_dy = todo.y ? 1.0f / dist.y : 0.0f;

    // Move to each crossing in order of distance
    while (todo.x || todo.y) {
      // Fraction of the move to reach the next X and Y mesh lines
      const float tx = todo.x ? (get_mesh_x(line.x) - start.x) * inv_dx : 2.0f,
                  ty = todo.y ? (get_mesh_y(line.y) - start.y) * inv_dy : 2.0f,
                  t = _MIN(tx, ty);
      if (tx <= t) { line.x += dir.x; todo.x--; }
      if (ty <= t) { line.y += dir.y; todo.y--; }
      motion.position = start + dist * t;
      motion.goto_current_position(scaled_fr_mm_s);
    }
  }

  motion.position = end;
  motion.goto_current_position(scaled_fr_mm_s);
}

#endif // AUTO_BED_LEVELING_UBL && IS_CARTESIAN && !SEGMENT_LEVELED_MOVES
