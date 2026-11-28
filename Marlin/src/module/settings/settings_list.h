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
#pragma once

/**
 * settings_list.h - A compile-time list of the classes that own stored settings
 *
 *   typedef SettingsList<SETTINGS_ITEM(settings), SETTINGS_ITEM(FWRetract::settings), ...> AllSettings;
 *
 * Every operation expands into direct calls on each SettingsFeature instance, in list order,
 * so there is no table of function pointers and nothing to look up at run time.
 */

#include "setting.h"

template<typename... F> struct SettingsList;

// End of the list
template<>
struct SettingsList<> {
  static constexpr uint8_t count() { return 0; }
  static constexpr uint16_t data_size() { return 0; }
  static constexpr uint16_t layout_hash(const uint16_t h) { return h; }
  static void reset() {}
  #if ENABLED(EEPROM_SETTINGS)
    static void save() {}
    static bool load() { return true; }
    #if ENABLED(EEPROM_BLOCK_LAYOUT)
      static void save_blocks() {}
      static int8_t index_of(const uint32_t, const uint8_t) { return -1; }
      static uint32_t id(const uint8_t) { return 0; }
      static bool load(const uint8_t, const uint16_t, const uint16_t) { return false; }
      static void reset(const uint8_t) {}
    #endif
  #endif
};

template<typename F, typename... R>
struct SettingsList<F, R...> {
  typedef SettingsList<R...> next_t;

  static constexpr uint8_t count() { return 1 + next_t::count(); }

  // Total payload size of all classes in the list
  static constexpr uint16_t data_size() { return F::settings_size() + next_t::data_size(); }

  // A hash of every class's ID, version, and size. Any change gives a new layout.
  static constexpr uint16_t layout_hash(const uint16_t h=0x4D46) {
    return next_t::layout_hash(uint16_t(
      ((h << 5) | (h >> 11)) ^ uint16_t(F::settings_id()) ^ uint16_t(F::settings_id() >> 16)
      ^ uint16_t(F::settings_version() * 251u) ^ uint16_t(F::settings_size() * 31u)
    ));
  }

  // Apply defaults to all
  static void reset() { F::settings_reset(); next_t::reset(); }

  #if ENABLED(EEPROM_SETTINGS)

    // Compact layout: Write / read all payloads in list order
    static void save() { F::settings_save(); next_t::save(); }
    static bool load() {
      const bool ok = F::settings_load(F::settings_version(), F::settings_size());
      return next_t::load() && ok;
    }

    #if ENABLED(EEPROM_BLOCK_LAYOUT)

      // Block layout: Write each payload as a block with a header
      static void save_blocks() {
        const int header_pos = SettingsIO::begin_block();
        F::settings_save();
        SettingsIO::end_block(header_pos, F::settings_id(), F::settings_version());
        next_t::save_blocks();
      }

      // Block layout: Access by list index
      static int8_t index_of(const uint32_t id, const uint8_t i=0) { return id == F::settings_id() ? int8_t(i) : next_t::index_of(id, i + 1); }
      static uint32_t id(const uint8_t i) { return i ? next_t::id(i - 1) : F::settings_id(); }
      static bool load(const uint8_t i, const uint16_t ver, const uint16_t len) { return i ? next_t::load(i - 1, ver, len) : F::settings_load(ver, len); }
      static void reset(const uint8_t i) { if (i) next_t::reset(i - 1); else F::settings_reset(); }

    #endif

  #endif // EEPROM_SETTINGS
};
