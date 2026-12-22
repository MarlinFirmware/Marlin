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
 * feature/first_setup.h
 *
 * First Time Setup: which calibration steps exist, which were done, and how to run them.
 * The display code (e.g., lcd/menu/menu_first_setup.cpp) only presents the steps.
 */

#include "../inc/MarlinConfig.h"

// Stored in EEPROM as bit numbers. Add new steps to the end.
// The order the steps are presented is set by the list in first_setup.cpp.
enum SetupStep : uint8_t {
  SETUP_HOME,
  SETUP_PROBE_OFFSET
};

enum SetupResult : uint8_t { SETUP_NOT_RUN, SETUP_FAILED, SETUP_PASSED };

typedef struct {
  uint16_t passed, skipped;   // A bit for each SetupStep
  bool onboarding_done;       // Don't offer the setup at startup
} first_setup_t;

class FirstTimeSetup {
  public:
    // Kept by M502 and by failure to load the EEPROM. Only reset() makes the setup run again.
    static first_setup_t state;

    static void reset() { state = {}; }
    static bool pending() { return !state.onboarding_done; }

    // The steps included in this build
    static uint8_t count();
    static SetupStep step(const uint8_t index);
    static uint8_t next_open(uint8_t index);  // First step from 'index' not passed or skipped, or count()

    static bool passed(const SetupStep s)  { return TEST(state.passed, s); }
    static bool skipped(const SetupStep s) { return TEST(state.skipped, s); }
    static void set_passed(const SetupStep s)  { SBI(state.passed, s); CBI(state.skipped, s); }
    static void set_skipped(const SetupStep s) { SBI(state.skipped, s); }

    // Steps that run as G-code
    static bool start(const SetupStep s);     // Return 'true' if the step was started
    static bool running();
    static SetupResult finish(const SetupStep s);
};

extern FirstTimeSetup first_setup;
