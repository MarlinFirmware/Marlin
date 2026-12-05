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

#include "../inc/MarlinConfig.h"

#include "../module/settings/setting.h"

#define HOTEND_IDLE_MAX_TARGET ((HEATER_0_MAXTEMP) - (HOTEND_OVERSHOOT))

//           NAME                   FORMAT UNITS    DEFAULT                    MIN  MAX
SETTING_INFO(HotendIdleTimeout,     int4,  NONE,    HOTEND_IDLE_TIMEOUT_SEC,   0,   9999);                  // Idle timeout (seconds), 0 = disabled
SETTING_INFO(HotendIdleTrigger,     int3,  CELSIUS, HOTEND_IDLE_MIN_TRIGGER,   0,   HOTEND_IDLE_MAX_TARGET); // Minimum hotend temperature to protect
SETTING_INFO(HotendIdleNozzleTarget,int3,  CELSIUS, HOTEND_IDLE_NOZZLE_TARGET, 0,   HOTEND_IDLE_MAX_TARGET); // Nozzle temperature after timeout
#if HAS_HEATED_BED
  SETTING_INFO(HotendIdleBedTarget, int3,  CELSIUS, HOTEND_IDLE_BED_TARGET,    0,   BED_MAX_TARGET);        // Bed temperature after timeout
#endif

// Hotend idle settings, stored in the "HIDL" block.
struct hotend_idle_settings_t : SettingsFeature<fourcc("HIDL"), 1> {
  Setting<HotendIdleTimeout> timeout;                 // M86 S
  Setting<HotendIdleTrigger> trigger;                 // M86 T
  Setting<HotendIdleNozzleTarget> nozzle_target;      // M86 E
  #if HAS_HEATED_BED
    Setting<HotendIdleBedTarget> bed_target;          // M86 B
    SETTINGS_STORED(timeout, trigger, nozzle_target, bed_target)
  #else
    SETTINGS_STORED(timeout, trigger, nozzle_target)
  #endif
};

class HotendIdleProtection {
public:
  static void check();
  static hotend_idle_settings_t settings;
private:
  static MTimeout24 protect_timer;
  static void check_hotends(const millis_t &ms);
  static void check_e_motion(const millis_t &ms);
  static void timed_out();
};

extern HotendIdleProtection hotend_idle;
