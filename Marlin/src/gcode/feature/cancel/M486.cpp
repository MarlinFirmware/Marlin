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

#if ENABLED(CANCEL_OBJECTS)

#include "../../gcode.h"
#include "../../../feature/cancel_object.h"

/**
 * M486: A simple interface to cancel objects
 *
 *   T[count] : Reset objects and/or set the count
 *   S<index> : Start an object with the given index
 *   P<index> : Cancel the object with the given index
 *   U<index> : Un-cancel object with the given index
 *   C        : Cancel the current object (the last index given by S<index>)
 *   S-1      : Start a non-object like a brim or purge tower that should always print
 *   A<name>  : Name the current object. 'N' is a legacy alias.
 *              Stored for the active S<index>, without the file extension.
 *              The length is limited to fit the LCD menu (up to 32 characters).
 *              Must come first, and alone on the line, as in Prusa firmware.
 *
 * The parser takes each letter of a non-numeric word as a parameter, so a name
 * like "Warcraft" would be seen as 'C', 'T', etc. Check for the name first.
 */
void GcodeSuite::M486() {

  // M486 A<name> / M486 N<name> : Never parse the name as parameters
  for (const char *p = parser.command_ptr + 4; *p; p++) {
    if (*p == ' ') continue;
    #if ENABLED(GCODE_CASE_INSENSITIVE)
      if (*p == 'a' || *p == 'n') {
        cancelable.set_object_name(cancelable.state.active_object, p + 1);
        return;
      }
    #endif
    if (*p == 'A' || *p == 'N') {
      cancelable.set_object_name(cancelable.state.active_object, p + 1);
      return;
    }
    break;
  }

  if (parser.seen('T')) {
    cancelable.reset();
    cancelable.state.object_count = parser.intval('T', 1);
  }

  if (parser.seenval('S'))
    cancelable.set_active_object(parser.value_int());

  if (parser.seen_test('C')) cancelable.cancel_active_object();

  if (parser.seenval('P')) cancelable.cancel_object(parser.value_int());

  if (parser.seenval('U')) cancelable.uncancel_object(parser.value_int());
}

#endif // CANCEL_OBJECTS
