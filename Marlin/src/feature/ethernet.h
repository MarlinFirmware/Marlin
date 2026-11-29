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

#ifdef __IMXRT1062__
  // The core's pgmspace.h defines this, but it may be skipped by HAL/shared/progmem.h
  #ifndef DMAMEM
    #define DMAMEM __attribute__((section(".dmabuffers"), used))
  #endif
  #include <NativeEthernet.h>
#endif

#include "../HAL/shared/Marduino.h"
#include "../module/settings/setting.h"

// Teensy 4.1 uses internal MAC Address

/**
 * Stored in the "ETHR" block as a plain struct of the values. The values stay in
 * MarlinEthernet (IPAddress objects), converted to / from uint32_t on save / load.
 */
struct ethernet_settings_t : SettingsFeature<fourcc("ETHR"), 1> {
  struct Stored { uint32_t ip, dns, gateway, subnet; bool hardware_enabled; };
  static constexpr uint16_t settings_size() { return sizeof(Stored); }
  static void settings_reset() {}   // No defaults. Values are unset (0) until changed.
  static void settings_save();
  static bool settings_load(const uint16_t ver, const uint16_t);
};

class MarlinEthernet {
  public:
    static ethernet_settings_t settings;
    static bool hardware_enabled, have_telnet_client;
    static IPAddress ip, myDns, gateway, subnet;
    static EthernetClient telnetClient;
    static void init();
    static void check();

    static void ETH0_report(const bool forReplay=true);
    static void MAC_report(const bool forReplay=true);
    static void ip_report(const uint16_t cmd, FSTR_P const post, const IPAddress &ipo, const bool forReplay=true);
};

extern MarlinEthernet ethernet;
