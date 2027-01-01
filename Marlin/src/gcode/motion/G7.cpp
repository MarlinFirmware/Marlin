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

#include "../../inc/MarlinConfig.h"

#if ENABLED(LASER_RASTER)

#include "../gcode.h"
#include "../../MarlinCore.h"
#include "../../feature/spindle_laser.h"
#include "../../module/motion.h"
#include "../../module/planner.h"

/**
 * G7: Laser raster line
 *
 *  $<dir>     Start a new row. 1 = X increases, 0 = X decreases. Also moves one pixel in Y.
 *  L<length>  Number of base64 characters that follow 'D'
 *  D<base64>  Pixels, one byte each, in the order they are passed over. 0 = off, 255 = the 'M649 S' power.
 *
 * A row longer than LASER_RASTER_MAX_PIXELS is sent as several G7 lines, with '$' on the first.
 * The pixel size is set by 'M649 R' and the speed by the current feedrate.
 */
void GcodeSuite::G7() {
  if (motion.gcode_motion_ignored()) return;

  bool new_row = false;
  const char *data = nullptr;
  for (const char *p = parser.string_arg; p && *p; ++p) {
    const char c = *p;
    if (c == '$') {
      cutter.raster_forward = p[1] != '0';
      new_row = true;
    }
    else if (c == 'L' || c == 'l')
      cutter.raster_chars = uint8_t(constrain(strtol(p + 1, nullptr, 10), 0, 255));
    else if (c == 'D' || c == 'd') {
      data = p + 1;
      break;
    }
  }

  // Wait until the row to be written is no longer used by a queued move
  while (planner.movesplanned() >= (LASER_RASTER_ROWS) - 1) marlin.idle();

  const uint8_t row = cutter.raster_next;
  uint8_t * const pixels = cutter.raster_rows[row];

  if (data) {
    // Decode base64 to pixels, and scale them to laser power
    const uint8_t pmin = cutter.pct_to_ocr(LASER_RASTER_MIN_POWER),
                  pmax = _MAX(cutter.raster_power, pmin);
    uint16_t bits = 0;
    uint8_t nbits = 0, count = 0;
    for (uint8_t i = 0; i < cutter.raster_chars && count < LASER_RASTER_MAX_PIXELS; ++i) {
      const char c = data[i];
      uint8_t v;
      if (WITHIN(c, 'A', 'Z')) v = c - 'A';
      else if (WITHIN(c, 'a', 'z')) v = c - 'a' + 26;
      else if (WITHIN(c, '0', '9')) v = c - '0' + 52;
      else if (c == '+') v = 62;
      else if (c == '/') v = 63;
      else break;                                   // '=' padding or the end of the line
      bits = (bits << 6) | v;
      if ((nbits += 6) >= 8) {
        nbits -= 8;
        const uint8_t px = (bits >> nbits) & 0xFF;
        pixels[count++] = px ? pmin + uint16_t(px) * (pmax - pmin) / 255 : 0;
      }
    }
    cutter.raster_pixels = count;
  }
  else if (cutter.raster_pixels)                    // No data repeats the last line
    COPY(cutter.raster_rows[row], cutter.raster_rows[(row ?: LASER_RASTER_ROWS) - 1]);

  if (!cutter.raster_pixels) return;

  // The move covers the pixels in X. A new row also steps one pixel in Y.
  const float dist = cutter.raster_mm_per_pixel * cutter.raster_pixels;
  motion.destination = motion.position;
  motion.destination.x += cutter.raster_forward ? dist : -dist;
  if (new_row) motion.destination.y += cutter.raster_mm_per_pixel;
  motion.apply_limits(motion.destination);

  // Raster lines are always inline
  if (cutter.cutter_mode != CUTTER_MODE_CONTINUOUS) {
    planner.synchronize();
    cutter.cutter_mode = CUTTER_MODE_CONTINUOUS;
  }
  cutter.set_enabled(true);

  planner.laser_inline.status.isPowered = true;
  planner.laser_inline.status.isRaster = true;
  planner.laser_inline.status.isPulsed = false;
  planner.laser_inline.raster_count = cutter.raster_pixels;
  planner.laser_inline.raster_row = row;

  const uint8_t stops = planner.quick_stop_count;
  if (planner.buffer_line(motion.destination, motion.mms_scaled()))
    cutter.raster_next = (row + 1) % (LASER_RASTER_ROWS);

  // After a quick stop 'position' is where the machine stopped
  if (planner.quick_stop_count == stops) motion.position = motion.destination;

  planner.laser_inline.status.isRaster = false;
  planner.laser_inline.status.isPowered = false;    // Later moves need their own G1, G2, G3, G5, or G7
}

#endif // LASER_RASTER
