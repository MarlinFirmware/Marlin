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

#include "../../../inc/MarlinConfig.h"

#if ENABLED(MKS_WIFI_MODULE)

#include "../../gcode.h"
#include "../../../feature/mks_wifi/wifi_module.h"
#include "../../../feature/mks_wifi/wifi_upload.h"
#include "../../../MarlinCore.h"
#include "../../../sd/cardreader.h"

#if ENABLED(GCODE_QUOTED_STRINGS)
  // The value of a parameter given as a quoted string, or nullptr
  static char* quoted_value(const char c) {
    if (!parser.seenval(c)) return nullptr;
    char * const v = parser.value_string();
    return v[-1] == '"' ? v : nullptr;
  }
#endif

static void set_wifi_str(uint8_t * const dst, const size_t dstsize, const char * const src) {
  memset(dst, '\0', dstsize);
  strlcpy((char *)dst, src, dstsize);
}

/**
 * M587: Set or report the MKS WiFi module network settings
 *
 * Parameters:
 *   S"<ssid>"  Network to join, or to host in access point mode
 *   P"<pass>"  Network password. Use P"" for an open network
 *   A<bool>    1 to host an access point, 0 to join a network. Omit to keep
 *              the current mode; S and P apply to whichever mode is set.
 *   U          Update the module's own firmware from 'MksWifi.bin' on the
 *              media, the same thing that runs at startup when the file is
 *              present. Takes up to a minute and blocks while it runs.
 *
 * A name or password can also be given without quotes. It then runs to the end
 * of the line, so only one fits per command, and A or U must come before it:
 *
 *   M587 A0 SMyNetwork
 *   M587 PMyPassword
 *
 * Settings are applied to the module at once and saved with M500.
 * With no parameters, report the current settings.
 */
void GcodeSuite::M587() {
  bool update = false;
  int8_t ap = -1;
  char *ssid = nullptr, *pwd = nullptr;

  #if ENABLED(GCODE_QUOTED_STRINGS)
    ssid = quoted_value('S');
    pwd = quoted_value('P');
  #endif

  if (ssid || pwd) {
    // The parser has stepped over the quoted text, so its parameters can be trusted
    update = parser.seen('U');
    if (parser.seenval('A')) ap = parser.value_bool();
  }
  else {
    // No quoted string. Read the line here, so that capital letters in a name
    // or password aren't taken for parameters.
    char *p = parser.command_ptr;
    while (*p && *p != ' ') ++p;                // Skip "M587"
    for (;;) {
      while (*p == ' ') ++p;
      const char c = *p++;
      if (c == 'A' && NUMERIC(*p)) {
        ap = (*p != '0');
        while (NUMERIC(*p)) ++p;
      }
      else if (c == 'U' && (*p == ' ' || !*p))
        update = true;
      else {
        if (c == 'S') ssid = p; else if (c == 'P') pwd = p;   // The rest of the line
        break;
      }
    }
  }

  // Flash the module from MksWifi.bin, as done at startup when it's present
  if (update) {
    if (marlin.printingIsActive())
      SERIAL_ECHOLNPGM("Not while printing.");
    else {
      if (!card.isMounted()) card.mount();
      if (!card.isMounted())
        SERIAL_ECHOLNPGM("No media.");
      else if (!card.fileExists(ESP_FIRMWARE_FILE))
        SERIAL_ECHOLNPGM("No " ESP_FIRMWARE_FILE " on the media.");
      else
        mks_wifi_firmware_update(true);
    }
    return;
  }

  if (ap >= 0) mks_wifi.mode = ap ? AP_MODEL : STA_MODEL;
  if (ssid) set_wifi_str(mks_wifi.ssid, sizeof(mks_wifi.ssid), ssid);
  if (pwd) set_wifi_str(mks_wifi.key, sizeof(mks_wifi.key), pwd);

  if (ap >= 0 || ssid || pwd)
    mks_wifi_apply_settings();
  else
    M587_report(false);
}

/**
 * The password is deliberately not reported, so it doesn't end up in logs or
 * in a shared M503 dump. Set it again with M587 P.
 */
void GcodeSuite::M587_report(const bool forReplay/*=true*/) {
  TERN_(MARLIN_SMALL_BUILD, return);

  const bool is_ap = (mks_wifi.mode == AP_MODEL);

  report_heading(forReplay, F("MKS WiFi module"));
  report_echo_start(forReplay);
  SERIAL_ECHOLNPGM("  M587 S\"", (char *)mks_wifi.ssid, "\" A", int(is_ap),
                   "  ; ", is_ap ? "Access point" : "Join network", ", password not shown");

  // Live state from the module. Not part of an M503 replay, since it isn't a setting.
  if (!forReplay) {
    const char *state;
    switch (wifi_link_state) {
      case WIFI_CONNECTED:  state = "connected";      break;
      case WIFI_EXCEPTION:  state = "error";          break;
      case WIFI_NOT_CONFIG: state = "not configured"; break;
      default:              state = "connecting";     break;
    }
    SERIAL_ECHO_START();
    SERIAL_ECHOPGM("  Link: ", state);
    // The mode and network the module itself reports. When it can't join the
    // network it was given, that is an access point of its own.
    if (wifiPara.mode == AP_MODEL || wifiPara.mode == STA_MODEL)
      SERIAL_ECHOPGM(", ", wifiPara.mode == AP_MODEL ? "access point" : "station", " \"", wifiPara.ap_name, "\"");
    if (wifi_link_state == WIFI_CONNECTED && ipPara.ip_addr[0])
      SERIAL_ECHOPGM("  IP: ", ipPara.ip_addr);
    #if ENABLED(MKS_WIFI_SHOW_MAC)
      if (wifi_mac[0]) SERIAL_ECHOPGM("  MAC: ", wifi_mac);
    #endif
    SERIAL_EOL();
  }
}

#endif // MKS_WIFI_MODULE
