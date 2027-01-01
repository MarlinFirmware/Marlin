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
#pragma once

/**
 * feature/pen_changer.h - Pen changer for plotters, with a passive dock
 */

#include "../inc/MarlinConfigPre.h"
#include "../core/types.h"

class PenChanger {
public:
  static int8_t pen;                          // Pen on the carriage, or -1 for none
  static xy_pos_t offset[PEN_CHANGER_PENS];   // M218 Pen tip offsets

  static void init();                         // Lift the pen servo
  static void reset_offsets() { for (auto &o : offset) o.reset(); }

  // Tip offset of the held pen
  static float held_offset(const AxisEnum axis) { return pen < 0 ? 0.0f : offset[pen][axis]; }

  // Dock the held pen and collect another. With 'no_move' just record what the carriage holds.
  static void change(const int8_t new_pen, const bool no_move);

  static void report();

private:
  static void set_pen(const int8_t new_pen);
  static void servo_angle(const uint8_t angle);
  static bool move(const AxisEnum axis, const float pos, const feedRate_t fr_mm_s);
  static bool travel(const xy_pos_t &pos, const feedRate_t fr_mm_s);
  static bool drop_pen();
  static bool pick_pen(const uint8_t new_pen);
};

extern PenChanger pen_changer;
