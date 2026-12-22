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

/**
 * feature/first_setup.cpp - First Time Setup
 */

#include "../inc/MarlinConfig.h"

#if ENABLED(FIRST_TIME_SETUP)

#include "first_setup.h"
#include "../gcode/queue.h"
#include "../module/motion.h"
#include "../module/planner.h"

FirstTimeSetup first_setup;

first_setup_t FirstTimeSetup::state; // = { 0 }

// Steps in the order to do them
static constexpr SetupStep setup_steps[] = {
  SETUP_HOME
  #if ENABLED(PROBE_OFFSET_WIZARD)
    , SETUP_PROBE_OFFSET
  #endif
};

uint8_t FirstTimeSetup::count() { return COUNT(setup_steps); }

SetupStep FirstTimeSetup::step(const uint8_t index) { return setup_steps[index]; }

uint8_t FirstTimeSetup::next_open(uint8_t index) {
  while (index < COUNT(setup_steps) && TEST(state.passed | state.skipped, setup_steps[index])) ++index;
  return index;
}

/**
 * Use the command queue, not queue.inject(). A queued command stays in the queue
 * until it is finished, so running() can tell when the step is done.
 */
bool FirstTimeSetup::start(const SetupStep s) {
  switch (s) {
    case SETUP_HOME:
      motion.set_all_unhomed();
      return queue.enqueue_one(FPSTR(G28_STR));
    default: return false;
  }
}

bool FirstTimeSetup::running() { return queue.has_commands_queued() || planner.busy(); }

SetupResult FirstTimeSetup::finish(const SetupStep s) {
  SetupResult result = SETUP_FAILED;
  switch (s) {
    case SETUP_HOME: if (motion.all_axes_homed()) result = SETUP_PASSED; break;
    default: break;
  }
  if (result == SETUP_PASSED) set_passed(s);
  return result;
}

#endif // FIRST_TIME_SETUP
