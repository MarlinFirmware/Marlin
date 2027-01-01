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

#if ENABLED(CANCEL_OBJECTS)

#include "src/feature/cancel_object.h"
#include "src/module/motion.h"
#include "src/module/planner.h"
#include "src/module/settings.h"
#include "src/module/temperature.h"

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
