/**
 * Marlin 3D Printer Firmware
 * Copyright (c) 2022 MarlinFirmware [https://github.com/MarlinFirmware/Marlin]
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

#include "dwin.h"
#include "../../../module/settings/setting.h"

// Settings block "JYER": an opaque blob owned by the JyersUI, which fills and
// consumes it in JyersDWIN::saveSettings / loadSettings. Factory reset calls
// JyersDWIN::resetSettings. Declared apart from dwin.h so that other includers of
// dwin.h are not affected by the Settings framework's names.
struct jyersui_settings_t : SettingsFeature<fourcc("JYER"), 1> {
  static constexpr uint16_t settings_size() { return JyersDWIN::eeprom_data_size; }
  void settings_reset() { jyersDWIN.resetSettings(); }
  #if ENABLED(EEPROM_SETTINGS)
    void settings_save() const;
    bool settings_load(const uint16_t ver, const uint16_t);
  #endif
};
extern jyersui_settings_t jyersui_settings;
