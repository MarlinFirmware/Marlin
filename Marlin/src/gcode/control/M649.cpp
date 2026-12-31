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

#if HAS_LASER_STEP_SYNC

#include "../gcode.h"
#include "../../feature/spindle_laser.h"
#include "../../module/motion.h"
#include "../../module/planner.h"

#if ENABLED(LASER_PULSED)

  #if AXIS_COLLISION('B')
    #error "LASER_PULSED parameter 'B' collision with axis name."
  #endif

  /**
   * Get the pulse parameters of M649 or a G1 / G2 / G3 / G5 move
   *
   *  B<mode>    0 = continuous, 1 = pulsed
   *  P<pulses>  Pulses per mm. Not used with G5, where 'P' is a control point offset.
   *  L<µs>      Pulse duration in microseconds
   */
  void GcodeSuite::get_laser_pulse_parameters() {
    if (parser.seenval('B')) cutter.pulsed = parser.value_byte() == 1;
    if (TERN1(BEZIER_CURVE_SUPPORT, parser.codenum != 5) && parser.seenval('P')) cutter.pulses_per_mm = _MAX(parser.value_float(), 0.0f);
    if (parser.seenval('L')) cutter.pulse_us = parser.value_ulong();
  }

#endif

/**
 * M649: Set laser raster and pulse options
 *
 *  S<power>      Laser power, as for 'M3 S'. Used by later moves and as the power of a full-on raster pixel.
 *  F<feedrate>   Feedrate for later moves
 *
 * With LASER_RASTER:
 *  R<mm>         Raster pixel size
 *
 * With LASER_PULSED:
 *  B<mode>       0 = continuous, 1 = pulsed
 *  P<pulses>     Pulses per mm
 *  L<µs>         Pulse duration in microseconds
 */
void GcodeSuite::M649() {
  if (parser.seenval('S')) {
    const cutter_power_t u = cutter.power_to_range(parser.value_float());
    const uint8_t ocr = cutter.upower_to_ocr(u);
    cutter.menuPower = cutter.unitPower = u;
    TERN_(LASER_RASTER, cutter.raster_power = ocr);
    if (cutter.cutter_mode != CUTTER_MODE_STANDARD) cutter.inline_power(ocr);
  }

  #if ENABLED(LASER_RASTER)
    if (parser.seenval('R')) {
      const float mm = parser.value_linear_units();
      if (mm > 0) cutter.raster_mm_per_pixel = mm;
    }
  #endif

  TERN_(LASER_PULSED, get_laser_pulse_parameters());

  if (parser.floatval('F') > 0) {
    const float fr_mm_min = parser.value_linear_units();
    motion.feedrate_mm_s = MMM_TO_MMS(fr_mm_min);
    cutter.feedrate_mm_m = fr_mm_min;
  }
}

#endif // HAS_LASER_STEP_SYNC
