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

#if HAS_FAN

#include "../gcode.h"
#include "../../module/motion.h"
#include "../../module/temperature.h"

#if ENABLED(LASER_SYNCHRONOUS_M106_M107)
  #include "../../module/planner.h"
#endif

#if HAS_PREHEAT
  #include "../../lcd/marlinui.h"
#endif

#if ENABLED(SINGLENOZZLE)
  #define _ALT_P motion.extruder
  #define _CNT_P EXTRUDERS
#else
  #define _ALT_P _MIN(motion.extruder, FAN_COUNT - 1)
  #define _CNT_P FAN_COUNT
#endif

/**
 * M106: Set Fan Speed
 *
 * Parameters:
 *   I<index>  Material Preset index (if material presets are defined)
 *   S<int>    Speed between 0-255
 *   P<index>  Fan index, if more than one fan
 *
 * With FAN_MULTIPLIER:
 *   L         Lock the fans after applying any new speed. M106 / M107 will be ignored until unlocked.
 *             The print job end also unlocks, applying the speed last requested while locked.
 *   U         Unlock the fans
 *   R<ratio>  Fan speed multiplier from 0.1 to 10 (applied to all part cooling fans)
 *
 * With EXTRA_FAN_SPEED:
 *   T<int>  Restore/Use/Set Temporary Speed:
 *     T1      Restore previous speed after T2
 *     T2      Use temporary speed set with T3-255
 *     T3-255  Set the speed for use with T2
 */
void GcodeSuite::M106() {
  const uint8_t pfan = parser.byteval('P', _ALT_P);
  if (pfan >= _CNT_P) return;
  if (FAN_IS_REDUNDANT(pfan)) return;

  #if ENABLED(FAN_MULTIPLIER)
    const bool unlock = parser.seen_test('U'), lock = parser.seen_test('L'),
               has_speed = parser.seen('S') || TERN0(HAS_PREHEAT, parser.seen('I'));
    if (unlock || lock) Fan::locked = false;
    const bool has_mult = parser.seenval('R');
    if (has_mult) Fan::set_multiplier(parser.value_float());
    // Without a new speed, only apply the lock / unlock / multiplier
    if (!has_speed && (unlock || lock || has_mult)) {
      if (lock) Fan::locked = true;
      return;
    }
  #endif

  #if ENABLED(EXTRA_FAN_SPEED)
    const int16_t t = parser.intval('T');
    if (t > 0) {
      if (TERN1(FAN_MULTIPLIER, !Fan::locked)) thermalManager.set_temp_fan_speed(pfan, t);
      TERN_(FAN_MULTIPLIER, if (lock) Fan::locked = true);
      return;
    }
  #endif

  const uint16_t dspeed = parser.seen_test('A') ? fans[_MIN(motion.extruder, FAN_COUNT - 1)].speed : 255;

  uint16_t speed = dspeed;

  // Accept 'I' if temperature presets are defined
  #if HAS_PREHEAT
    const bool got_preset = parser.seenval('I');
    if (got_preset) speed = ui.material_preset[_MIN(parser.value_byte(), PREHEAT_COUNT - 1)].fan_speed;
  #else
    constexpr bool got_preset = false;
  #endif

  if (!got_preset && parser.seenval('S'))
    speed = parser.value_byte();

  TERN_(FOAMCUTTER_XYUV, speed *= 2.55f); // Get command in % of max heat

  // Set speed, with constraint
  TERN(FAN_MULTIPLIER, Fan::request_speed, thermalManager.set_fan_speed)(pfan, speed);

  TERN_(LASER_SYNCHRONOUS_M106_M107, planner.buffer_sync_block(BLOCK_BIT_SYNC_FANS));

  if (TERN0(DUAL_X_CARRIAGE, motion.idex_is_duplicating()))  // pfan == 0 when duplicating
    TERN(FAN_MULTIPLIER, Fan::request_speed, thermalManager.set_fan_speed)(1 - pfan, speed);

  TERN_(FAN_MULTIPLIER, if (lock) Fan::locked = true);
}

/**
 * M107: Fan Off
 */
void GcodeSuite::M107() {
  const uint8_t pfan = parser.byteval('P', _ALT_P);
  if (pfan >= _CNT_P) return;
  if (FAN_IS_REDUNDANT(pfan)) return;

  TERN(FAN_MULTIPLIER, Fan::request_speed, thermalManager.set_fan_speed)(pfan, 0);

  if (TERN0(DUAL_X_CARRIAGE, motion.idex_is_duplicating()))  // pfan == 0 when duplicating
    TERN(FAN_MULTIPLIER, Fan::request_speed, thermalManager.set_fan_speed)(1 - pfan, 0);

  TERN_(LASER_SYNCHRONOUS_M106_M107, planner.buffer_sync_block(BLOCK_BIT_SYNC_FANS));
}

#endif // HAS_FAN
