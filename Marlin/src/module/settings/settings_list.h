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
 *   typedef SettingsList<SETTINGS_ITEM(Planner::motion_settings), SETTINGS_ITEM(FWRetract::settings), ...> AllSettings;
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
  static constexpr uint16_t offset_of(const uint32_t, const uint16_t o=0) { return o; }
  static constexpr uint16_t layout_hash(const uint16_t h) { return h; }
  static constexpr int8_t index_of(const uint32_t, const int8_t=0) { return -1; }
  static void reset() {}
  #if ENABLED(EEPROM_SETTINGS)
    static void save() {}
    static bool load() { return true; }
    #if ENABLED(EEPROM_BLOCK_LAYOUT)
      static void save_blocks() {}
      static int8_t load_block(const uint32_t, const uint16_t, const uint16_t, const uint32_t, bool&, const uint8_t) { return -1; }
      static void reset_invalid(const uint32_t, const uint8_t) {}
    #endif
  #endif
};

template<typename F, typename... R>
struct SettingsList<F, R...> {
  typedef SettingsList<R...> next_t;

  static constexpr uint8_t count() { return 1 + next_t::count(); }

  // Total payload size of all classes in the list
  static constexpr uint16_t data_size() { return F::settings_size() + next_t::data_size(); }

  // Offset of the payload of the class with the given ID, in the compact layout (payloads back to back)
  static constexpr uint16_t offset_of(const uint32_t id, const uint16_t o=0) {
    return F::settings_id() == id ? o : next_t::offset_of(id, uint16_t(o + F::settings_size()));
  }

  // List index of the class with the given ID (the bit for its block in valid_blocks), or -1
  static constexpr int8_t index_of(const uint32_t id, const int8_t i=0) {
    return F::settings_id() == id ? i : next_t::index_of(id, int8_t(i + 1));
  }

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

      // Block layout: Find the class with the given block ID and return its list index, or -1 if unknown.
      // If its bit is set in 'mask' load the block payload and set 'ok' to the result.
      static int8_t load_block(const uint32_t id, const uint16_t ver, const uint16_t len, const uint32_t mask, bool &ok, const uint8_t i=0) {
        if (id != F::settings_id()) return next_t::load_block(id, ver, len, mask, ok, i + 1);
        if (TEST(mask, i)) ok = F::settings_load(ver, len);
        return int8_t(i);
      }

      // Block layout: Apply defaults to each class whose bit is clear in 'valid'
      static void reset_invalid(const uint32_t valid, const uint8_t i=0) {
        if (!TEST(valid, i)) { F::settings_reset(); SettingsIO::block_reset(F::settings_id()); }
        next_t::reset_invalid(valid, i + 1);
      }

    #endif

  #endif // EEPROM_SETTINGS
};
