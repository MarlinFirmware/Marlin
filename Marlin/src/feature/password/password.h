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

#include "../../lcd/marlinui.h"
#include "../../module/settings/setting.h"

#ifdef PASSWORD_DEFAULT_VALUE
  #define _PASSWORD_IS_SET true
  #define _PASSWORD_DEFAULT PASSWORD_DEFAULT_VALUE
#else
  #define _PASSWORD_IS_SET false
  #define _PASSWORD_DEFAULT 0
#endif

SETTING_INFO_BOOL(PasswordIsSet, _PASSWORD_IS_SET);                          // Password is set
SETTING_INFO(PasswordValue, long5, NONE, _PASSWORD_DEFAULT, 0, 0xFFFFFFFFUL); // The password (not echoed by G-code)

// Password settings, stored in the "PASS" block.
struct password_settings_t : SettingsFeature<fourcc("PASS"), 1> {
  Setting<PasswordValue> value;
  Setting<PasswordIsSet> is_set;
  SETTINGS_STORED(value, is_set)
};

class Password {
public:
  static password_settings_t settings;
  static bool is_locked, did_first_run;
  static uint32_t value_entry;

  Password() {}

  static void lock_machine();
  static void authentication_check();

  #if HAS_MARLINUI_MENU
    static void access_menu_password();
    static void authentication_done();
    static void media_gatekeeper();
    static void media_gatekeeper_sd();
    static void media_gatekeeper_usb();

    private:
    static void authenticate_user(const screenFunc_t, const screenFunc_t);
    static void menu_password();
    static void menu_password_entry();
    static void screen_password_entry();
    static void screen_set_password();
    static void start_over();

    static void digit_entered();
    static void set_password_done(const bool with_set=true);
    static void menu_password_report();

    static void remove_password();
  #endif
};

extern Password password;
