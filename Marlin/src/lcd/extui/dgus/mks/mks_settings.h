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

#include "DGUSScreenHandler.h"
#include "DGUSDisplayDef.h"
#include "../../../../module/settings/setting.h"

// Settings block "DMKS": the MKS DGUS UI's own variables (language, bed tramming corners,
// parking position, min extrusion temperature), which stay where they are. Declared apart
// from the DGUS headers so that their includers are not affected by the Settings framework.
struct mks_settings_t : SettingsFeature<fourcc("DMKS"), 1> {
  static constexpr uint16_t settings_size() {
    return sizeof(MKS_Language) + sizeof(xy_int_t) * 5 + sizeof(xyz_int_t) + sizeof(celsius_t);
  }
  void settings_reset() { MKS_reset_settings(); }
  #if ENABLED(EEPROM_SETTINGS)
    void settings_save() const;
    bool settings_load(const uint16_t ver, const uint16_t);
  #endif
};
extern mks_settings_t mks_settings;
