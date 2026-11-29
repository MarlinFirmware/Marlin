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

#if ENABLED(SKEW_CORRECTION_GCODE)

#include "../gcode.h"
#include "../../module/planner.h"
#include "../../module/settings/setting_gcode.h"

/**
 * M852: Bed Skew Compensation
 *
 * Get or set the machine skew factors; correct for misalignment
 *
 * Parameters:
 *   None          Report current values
 *   S<xy_factor>  Alias for 'I'
 *   I<xy_factor>  New XY skew factor
 *   J<xz_factor>  New XZ skew factor
 *   K<yz_factor>  New YZ skew factor
 */
// Set a skew factor from a parameter. Count a value out of range as bad, otherwise count a change.
template<typename S>
static void m852_set(S &factor, const char code, uint8_t &badval, uint8_t &setval) {
  if (!parser.seenval(code)) return;
  if (!WITHIN(parser.value_float(), S::vmin(), S::vmax())) { ++badval; return; }
  const float old = factor;
  factor.parse(code);
  if (factor != old) ++setval;
}

void GcodeSuite::M852() {
  if (!parser.seen("SIJK")) return M852_report();

  uint8_t badval = 0, setval = 0;

  if (parser.seenval('I')) m852_set(planner.skew_factor.xy, 'I', badval, setval);
  else                  m852_set(planner.skew_factor.xy, 'S', badval, setval);

  #if ENABLED(SKEW_CORRECTION_FOR_Z)
    m852_set(planner.skew_factor.xz, 'J', badval, setval);
    m852_set(planner.skew_factor.yz, 'K', badval, setval);
  #endif

  if (badval)
    SERIAL_ECHOLNPGM(STR_SKEW_MIN " " STRINGIFY(SKEW_FACTOR_MIN) " " STR_SKEW_MAX " " STRINGIFY(SKEW_FACTOR_MAX));

  // When skew is changed the current position changes
  if (setval) {
    motion.set_current_from_steppers_for_axis(ALL_AXES_ENUM);
    motion.sync_plan_position();
    motion.report_position();
  }
}

void GcodeSuite::M852_report(const bool forReplay/*=true*/) {
  TERN_(MARLIN_SMALL_BUILD, return);

  report_heading_etc(forReplay, F(STR_SKEW_FACTOR));
  SERIAL_ECHOPGM("  M852 I", p_float_t(planner.skew_factor.xy, 6));
  #if ENABLED(SKEW_CORRECTION_FOR_Z)
    SERIAL_ECHOLNPGM(" J", p_float_t(planner.skew_factor.xz, 6), " K", p_float_t(planner.skew_factor.yz, 6), " ; XY, XZ, YZ");
  #else
    SERIAL_ECHOLNPGM(" ; XY");
  #endif
}

#endif // SKEW_CORRECTION_GCODE
