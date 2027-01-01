/**
 * Marlin 3D Printer Firmware
 * Copyright (c) 2021 MarlinFirmware [https://github.com/MarlinFirmware/Marlin]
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
 * Test X86_64-specific configuration values for errors at compile-time.
 */

// Emulating RAMPS
#if ENABLED(SPINDLE_LASER_USE_PWM) && !(SPINDLE_LASER_PWM_PIN == 4 || SPINDLE_LASER_PWM_PIN == 6 || SPINDLE_LASER_PWM_PIN == 11)
  #error "SPINDLE_LASER_PWM_PIN must use SERVO0, SERVO1 or SERVO3 connector"
#endif

#if ENABLED(FAST_PWM_FAN) || SPINDLE_LASER_FREQUENCY
  #error "Features requiring Hardware PWM (FAST_PWM_FAN, SPINDLE_LASER_FREQUENCY) are not yet supported for HAL/LINUX."
#endif

#if HAS_TMC_SW_SERIAL
  #error "TMC220x Software Serial is not supported on LINUX."
#endif

#if ENABLED(POSTMORTEM_DEBUGGING)
  #error "POSTMORTEM_DEBUGGING is not yet supported on LINUX."
#endif

/**
 * MarlinSimUI still uses the old names of these options.
 * Defined here because Changes.h doesn't allow them in a configuration.
 */
#if ENABLED(SERVO_SWITCHING_TOOLHEAD)
  #define SWITCHING_TOOLHEAD 1
  #define SWITCHING_TOOLHEAD_SERVO_NR SST_SERVO_NR
  #ifdef SST_SERVO_ANGLES
    #define SWITCHING_TOOLHEAD_SERVO_ANGLES SST_SERVO_ANGLES
  #endif
#elif ENABLED(MAGNETIC_SWITCHING_TOOLHEAD)
  #define SWITCHING_TOOLHEAD_Y_RELEASE MAG_ST_Y_RELEASE
  #define SWITCHING_TOOLHEAD_X_SECURITY MAG_ST_X_SECURITY
#endif
#if HAS_TOOL_OFFSETS
  #define HAS_HOTEND_OFFSET 1
#endif
