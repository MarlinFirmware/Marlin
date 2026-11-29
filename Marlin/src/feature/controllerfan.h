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

#include "../inc/MarlinConfigPre.h"

#ifndef CONTROLLERFAN_SPEED_ACTIVE
  #define CONTROLLERFAN_SPEED_ACTIVE 255
#endif
#ifndef CONTROLLERFAN_SPEED_IDLE
  #define CONTROLLERFAN_SPEED_IDLE     0
#endif
#ifndef CONTROLLERFAN_IDLE_TIME
  #define CONTROLLERFAN_IDLE_TIME     60
#endif

#if ENABLED(USE_CONTROLLER_FAN)

#include "../module/settings/setting.h"

//           NAME                    FORMAT    UNITS  DEFAULT                     MIN  MAX
SETTING_INFO(ControllerFanActive,    percent,  NONE,  CONTROLLERFAN_SPEED_ACTIVE,   0, 255);  // Speed with enabled stepper motors
SETTING_INFO(ControllerFanIdle,      percent,  NONE,  CONTROLLERFAN_SPEED_IDLE,     0, 255);  // Speed after the idle period, with all motors disabled
SETTING_INFO(ControllerFanDuration,  uint16_4, NONE,  CONTROLLERFAN_IDLE_TIME,      0, 4800); // (s) Time for the fan to run after all motors are disabled
SETTING_INFO_BOOL(ControllerFanAuto, true);                                                   // Fan runs automatically with motors

// Settings are fixed at their defaults unless CONTROLLER_FAN_EDITABLE is enabled
#define _CFAN_SETTING(INFO) SETTING_IF(ENABLED(CONTROLLER_FAN_EDITABLE), INFO)

// Controller fan settings, stored in the "CFAN" block
struct controllerFan_settings_t : SettingsFeature<fourcc("CFAN"), 1> {
  _CFAN_SETTING(ControllerFanActive)    active_speed;   // M710 S
  _CFAN_SETTING(ControllerFanIdle)      idle_speed;     // M710 I
  _CFAN_SETTING(ControllerFanDuration)  duration;       // M710 D
  _CFAN_SETTING(ControllerFanAuto)      auto_mode;      // M710 A

  #if ENABLED(CONTROLLER_FAN_EDITABLE)
    SETTINGS_STORED(active_speed, idle_speed, duration, auto_mode)
  #endif
};

class ControllerFan {
  private:
    static uint8_t speed;
    static uint8_t limited_fan_speed(const uint8_t s) { return s < (CONTROLLERFAN_SPEED_MIN) ? 0 : s; } // Fan OFF below minimum
    static void set_fan_speed(const uint8_t s) { speed = limited_fan_speed(s); }

  public:
    static controllerFan_settings_t settings;
    #if ENABLED(FAN_SOFT_PWM)
      static uint8_t soft_pwm_speed;
    #endif
    static bool state() { return speed > 0; }
    static void init() { reset(); }
    static void reset() { TERN_(CONTROLLER_FAN_EDITABLE, settings.settings_reset()); }
    static void setup();
    static void update();
};

extern ControllerFan controllerFan;

#endif
