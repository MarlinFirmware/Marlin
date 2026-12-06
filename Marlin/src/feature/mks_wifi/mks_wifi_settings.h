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
#pragma once

#include "wifi_module.h"
#include "../../module/settings/setting.h"

// Settings block "MKSW": the network settings (M587), stored whole and kept in
// the existing mks_wifi variable. Declared apart from wifi_module.h so that the
// MKS UI headers don't see the "Setting" symbols.
struct mks_wifi_feature_t : SettingsFeature<fourcc("MKSW"), 1> {
  static constexpr uint16_t settings_size() { return sizeof(mks_wifi_settings_t); }
  void settings_reset() { mks_wifi_reset_settings(); }
  #if ENABLED(EEPROM_SETTINGS)
    void settings_save() const { SettingsIO::write(&mks_wifi, sizeof(mks_wifi)); }
    bool settings_load(const uint16_t ver, const uint16_t) {
      if (ver != settings_version()) return false;
      mks_wifi_settings_t t;
      if (!SettingsIO::read(&t, sizeof(t))) return false;
      if (!SettingsIO::validating()) mks_wifi = t;
      return true;
    }
  #endif
};
extern mks_wifi_feature_t mks_wifi_feature;
