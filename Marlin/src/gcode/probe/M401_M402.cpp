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

#if HAS_BED_PROBE

#include "../gcode.h"
#include "../../module/motion.h"
#include "../../module/probe.h"
#include "../../module/settings/setting_gcode.h"

#if HAS_BLTOUCH_HS_MODE
  #include "../../feature/bltouch.h"
#endif

/**
 * M401: Deploy and activate the Z probe
 *
 * With BLTOUCH_HS_MODE:
 *  H       Report the current BLTouch HS mode state and exit
 *  S<bool> Set High Speed (HS) Mode and exit without deploy
 *
 *  R<bool> Remain in place after deploying (and before activating) the probe
 */
void GcodeSuite::M401() {
  #if HAS_BLTOUCH_HS_MODE
    const bool seenH = parser.seen_test('H'),
               seenS = parser.seen('S');
    if (seenH || seenS) {
      if (seenS) bltouch.settings.high_speed_mode.parse('S');
      SERIAL_ECHO_MSG("BLTouch HS mode ", ON_OFF(bltouch.settings.high_speed_mode));
      return;
    }
  #endif

  probe.deploy(parser.boolval('R'));
  TERN_(PROBE_TARE, probe.tare());
  motion.report_position();
}

void GcodeSuite::M401_report(const bool forReplay/*=true*/) {
  TERN_(MARLIN_SMALL_BUILD, return);

  #if HAS_BLTOUCH_HS_MODE
    if (!forReplay) {
      report_heading_etc(forReplay, F("BLTouch HS mode"));
      SERIAL_ECHOPGM("  M401");
      bltouch.settings.high_speed_mode.report('S');
      SERIAL_ECHOLNPGM(" ; ", ON_OFF(bltouch.settings.high_speed_mode));
    }
  #endif
}

/**
 * M402: Deactivate and stow the Z probe
 *  R<bool> Remain in place after stowing (and before deactivating) the probe
 */
void GcodeSuite::M402() {
  probe.stow(parser.boolval('R'));
  #ifdef Z_AFTER_PROBING
    motion.do_z_clearance(Z_AFTER_PROBING);
  #endif
  motion.report_position();
}

#endif // HAS_BED_PROBE
