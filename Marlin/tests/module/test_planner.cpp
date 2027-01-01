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

#include "../test/unit_tests.h"
#include "src/inc/MarlinConfig.h"

#include "src/module/motion.h"
#include "src/module/planner.h"
#include "src/module/settings.h"
#include "src/module/temperature.h"

#if ENABLED(CANCEL_OBJECTS)

#include "src/feature/cancel_object.h"

MARLIN_TEST(planner, canceled_object_e_moves) {
  const xyze_pos_t start = motion.position;
  settings.reset();
  TERN_(PREVENT_COLD_EXTRUSION, REMEMBER(cold, thermalManager.allow_cold_extrude, true));
  planner.clear_block_buffer();
  motion.position.reset();
  motion.sync_plan_position();
  cancelable.reset();
  cancelable.set_active_object(0);
  cancelable.cancel_active_object();

  // An E move that belongs to the object is skipped
  motion.position.e = 2;
  planner.buffer_line(motion.position, 10);
  const uint8_t skipped_moves = planner.movesplanned();

  // A filament change, tool change, etc. still moves the filament
  planner.buffer_e_move(-3, 10);
  const uint8_t e_moves = planner.movesplanned();
  const uint32_t e_steps = planner.block_buffer[0].steps.e;
  const bool still_skipping = cancelable.state.skipping;

  planner.clear_block_buffer();
  cancelable.reset();
  motion.position = start;
  motion.sync_plan_position();

  TEST_ASSERT_EQUAL_UINT8(0, skipped_moves);
  TEST_ASSERT_EQUAL_UINT8(1, e_moves);
  TEST_ASSERT_EQUAL_UINT32(LROUND(3 * planner.settings.axis_steps_per_mm[E_AXIS]), e_steps);
  TEST_ASSERT_TRUE(still_skipping);
}

#endif

#if HAS_MAX_PRINT_FEEDRATE

// Plan one move from the origin at 100mm/s and return its nominal speed
static float planned_speed(const float x, const float y, const float e) {
  planner.clear_block_buffer();
  motion.position.reset();
  motion.sync_plan_position();
  xyze_pos_t target = motion.position;
  target.x = x;
  target.y = y;
  target.e = e;
  planner.buffer_line(target, 100);
  return planner.block_buffer[planner.block_buffer_tail].nominal_speed;
}

MARLIN_TEST(planner, max_print_feedrate) {
  const xyze_pos_t start = motion.position;
  usb_serial.host_connected = false;
  settings.reset();
  TERN_(PREVENT_COLD_EXTRUSION, REMEMBER(cold, thermalManager.allow_cold_extrude, true));
  planner.max_print_feedrate_mm_s = 50;

  const float straight = planned_speed(20,  0,  1),   // Printing moves are limited
              diagonal = planned_speed(20, 20,  1),
              travel   = planned_speed(20,  0,  0),   // Travel, wipe, and E-only moves are not
              wipe     = planned_speed(20,  0, -1),
              unretract = planned_speed(0,  0,  2);

  planner.max_print_feedrate_mm_s = 0;                // Zero disables the limit
  const float unlimited = planned_speed(20, 0, 1);

  planner.clear_block_buffer();
  motion.position = start;
  motion.sync_plan_position();
  settings.reset();

  TEST_ASSERT_FLOAT_WITHIN(0.5f, 50, straight);
  TEST_ASSERT_FLOAT_WITHIN(0.5f, 50, diagonal);
  TEST_ASSERT_FLOAT_WITHIN(0.5f, 100, travel);
  TEST_ASSERT_FLOAT_WITHIN(0.5f, 100, wipe);
  TEST_ASSERT_TRUE(unretract > 10);                   // Only the E max feedrate applies
  TEST_ASSERT_FLOAT_WITHIN(0.5f, 100, unlimited);
}

#endif // HAS_MAX_PRINT_FEEDRATE
