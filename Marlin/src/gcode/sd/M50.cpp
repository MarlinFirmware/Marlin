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

#if ENABLED(MEDIA_FORMAT)

#include "../gcode.h"
#include "../../sd/cardreader.h"
#include "../../MarlinCore.h"

/**
 * M50: Format the selected media
 *
 *  F - Format. Without it, nothing is changed.
 *
 * All files on the media are lost. It gets one FAT32 partition and is mounted again.
 * With MULTI_VOLUME, select the media first with 'M21 P0' or 'M21 P1'.
 */
void GcodeSuite::M50() {
  if (!parser.seen_test('F')) {
    SERIAL_ECHOLNPGM("'M50 F' formats the media as FAT32. All files are lost.");
    return;
  }
  // A selected file counts as a paused print, so check for an open file before a paused job
  if (marlin.printJobOngoing() || (!card.isFileOpen() && marlin.printingIsPaused())) {
    SERIAL_ECHO_MSG("Can't format while printing.");
    return;
  }
  if (card.isFileOpen()) {
    SERIAL_ECHO_MSG("Media in use.");
    return;
  }
  card.format();
}

#endif // MEDIA_FORMAT
