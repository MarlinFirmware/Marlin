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

#include "../../inc/MarlinConfig.h"

#if ENABLED(FIRST_TIME_SETUP)

#include "../gcode.h"
#include "../../feature/first_setup.h"

/**
 * M506: Get or set the First Time Setup state
 *
 *   S0 : Not done. Clear all steps and offer the setup at the next startup
 *   S1 : Done. Don't offer the setup at startup
 *
 * With no parameters report the state of the setup and its steps.
 * Use M500 to save the change to EEPROM.
 */
void GcodeSuite::M506() {
  if (parser.seenval('S')) {
    if (parser.value_bool())
      first_setup.state.onboarding_done = true;
    else
      first_setup.reset();
    return;
  }

  SERIAL_ECHO_MSG("First Time Setup: ", first_setup.pending() ? F("not done") : F("done"));
  for (uint8_t i = 0; i < first_setup.count(); ++i) {
    const SetupStep s = first_setup.step(i);
    FSTR_P name = nullptr;
    switch (s) {
      case SETUP_HOME:         name = F("Home"); break;
      case SETUP_PROBE_OFFSET: name = F("Probe Offset"); break;
    }
    SERIAL_ECHO_MSG("  ", name, ": ", first_setup.passed(s) ? F("passed") : first_setup.skipped(s) ? F("skipped") : F("not done"));
  }
}

#endif // FIRST_TIME_SETUP
