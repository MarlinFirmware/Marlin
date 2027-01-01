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
 * gcode/feature/trinamic/M877.cpp
 */

#include "../../../inc/MarlinConfig.h"

#if ENABLED(FILAMENT_LOAD_DETECTION)

#include "../../gcode.h"
#include "../../../feature/filament_load_detect.h"
#include "../../../module/motion.h"

/**
 * M877: Load filament until StallGuard shows that it reached the hotend
 *
 *   E<index>  Extruder to load or configure (Default: active extruder)
 *   V         Report progress while loading
 *
 * Giving any of these only changes the settings. Save them with M500.
 *
 *   C<mA>      Motor current while detecting
 *   S<value>   SG_RESULT threshold. A lower average means "loaded".
 *   F<feed>    Load feedrate (units/min)
 *   L<length>  Maximum load length
 *   D<length>  Length of each step
 *   I<ms>      Sampling time per step
 *   P<count>   Samples to ignore at the start
 *   W<count>   Samples in the rolling average
 */
void GcodeSuite::M877() {
  const uint8_t e = parser.byteval('E', motion.extruder);
  if (e >= EXTRUDERS || !load_detect.available(e)) {
    SERIAL_ECHOLNPGM("M877: E", e, " has no TMC2209 driver.");
    return;
  }

  if (!parser.seen("CSFLDIPW")) {
    load_detect.load(e, parser.seen_test('V'));
    return;
  }

  load_detect_settings_t &s = load_detect.settings[e];
  if (parser.seenval('C')) s.current = constrain(parser.value_int(), load_detect.current_min, load_detect.current_max);
  if (parser.seenval('S')) s.threshold = constrain(parser.value_int(), 0, load_detect.threshold_max);
  if (parser.seenval('F')) s.feedrate = constrain(parser.value_linear_units(), load_detect.feedrate_min, load_detect.feedrate_max);
  if (parser.seenval('L')) s.max_length = constrain(parser.value_linear_units(), load_detect.length_min, load_detect.length_max);
  if (parser.seenval('D')) s.step_size = constrain(parser.value_linear_units(), load_detect.step_min, load_detect.step_max);
  if (parser.seenval('I')) s.interval = constrain(parser.value_int(), load_detect.interval_min, load_detect.interval_max);
  if (parser.seenval('P')) s.startup_samples = constrain(parser.value_int(), 0, 255);
  if (parser.seenval('W')) s.samples = constrain(parser.value_int(), 1, load_detect.samples_max);
}

void GcodeSuite::M877_report(const bool forReplay/*=true*/) {
  TERN_(MARLIN_SMALL_BUILD, return);

  report_heading(forReplay, F(STR_FILAMENT_LOAD_DETECTION));
  EXTRUDER_LOOP() {
    if (!load_detect.available(e)) continue;
    const load_detect_settings_t &s = load_detect.settings[e];
    report_echo_start(forReplay);
    SERIAL_ECHOLNPGM(
      "  M877 E", e, " C", s.current, " S", s.threshold,
      " F", LINEAR_UNIT(s.feedrate), " L", LINEAR_UNIT(s.max_length), " D", LINEAR_UNIT(s.step_size),
      " I", s.interval, " P", s.startup_samples, " W", s.samples
    );
  }
}

#endif // FILAMENT_LOAD_DETECTION
