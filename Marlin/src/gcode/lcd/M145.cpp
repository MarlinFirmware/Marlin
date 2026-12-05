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

#if HAS_PREHEAT

#include "../gcode.h"
#include "../../lcd/marlinui.h"
#include "../../module/settings/setting_gcode.h"

#if HAS_HOTEND
  #include "../../module/temperature.h"
#endif

// Limit a preset value to the range of its info
#define PRESET_VALUE(INFO) constrain(parser.value_celsius(), SettingRef<INFO>::vmin(), SettingRef<INFO>::vmax())

/**
 * M145: Set the heatup state for a material in the LCD menu
 *
 *   S<material>
 *   H<hotend temp>
 *   B<bed temp>
 *   C<chamber temp>
 *   F<fan speed>
 */
void GcodeSuite::M145() {
  if (!parser.seen("SHBCF")) return M145_report();

  const uint8_t material = (uint8_t)parser.byteval('S');
  if (material >= PREHEAT_COUNT)
    SERIAL_ERROR_MSG(STR_ERR_MATERIAL_INDEX);
  else {
    preheat_t &mat = ui.material_preset[material];
    #if HAS_HOTEND
      if (parser.seenval('H'))
        mat.hotend_temp = _MAX(PRESET_VALUE(PresetHotendTemp), thermalManager.extrude_min_temp);
    #endif
    #if HAS_HEATED_BED
      if (parser.seenval('B')) mat.bed_temp = PRESET_VALUE(PresetBedTemp);
    #endif
    #if HAS_HEATED_CHAMBER
      if (parser.seenval('C')) mat.chamber_temp = PRESET_VALUE(PresetChamberTemp);
    #endif
    #if HAS_FAN
      if (parser.seenval('F')) mat.fan_speed = constrain(parser.value_int(), SettingRef<PresetFanSpeed>::vmin(), SettingRef<PresetFanSpeed>::vmax());
    #endif
  }
}

void GcodeSuite::M145_report(const bool forReplay/*=true*/) {
  TERN_(MARLIN_SMALL_BUILD, return);

  report_heading(forReplay, F(STR_MATERIAL_HEATUP));
  for (uint8_t i = 0; i < PREHEAT_COUNT; ++i) {
    report_echo_start(forReplay);
    SERIAL_ECHOPGM("  M145 S", i);
    #if HAS_HOTEND
      SERIAL_ECHOPGM(" H", parser.to_temp_units(ui.material_preset[i].hotend_temp));
    #endif
    #if HAS_HEATED_BED
      SERIAL_ECHOPGM_P(SP_B_STR, parser.to_temp_units(ui.material_preset[i].bed_temp));
    #endif
    #if HAS_FAN
      SettingRef<PresetFanSpeed, uint16_t>(ui.material_preset[i].fan_speed).report('F');
    #endif
    SERIAL_EOL();
  }
}

#endif // HAS_PREHEAT
