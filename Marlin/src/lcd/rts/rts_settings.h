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
#pragma once

#include "../../module/settings/setting.h"

SETTING_INFO_BOOL(RTSWifiEnabled, true);  // M194 S
SETTING_INFO_BOOL(RTSSoundOn, true);      // Screen sound button

// Creality RTS settings, stored in the "CRTS" block.
// Declared apart from lcd_rts.h so the RTS headers don't see the "Setting" symbols.
struct rts_settings_t : SettingsFeature<fourcc("CRTS"), 1> {
  Setting<RTSWifiEnabled> wifi_enable;
  Setting<RTSSoundOn> sound_on;
  SETTINGS_STORED(wifi_enable, sound_on)
};
extern rts_settings_t rts_settings;
