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
 * Langgo407 V3 (F4Z_MC, ver3.0 and later) - STM32F407ZE
 * Mingda Magician X2 series
 *
 * Same as V2 except for the probe pins, and a second Z endstop.
 */

#define BOARD_INFO_NAME "F4Z_MC v3.0"

//
// Servos
//
#define SERVO0_PIN                          PA4

// The Hall plate probe is enabled (and zeroed) by the servo pin
#if ENABLED(PROBE_ENABLE_DISABLE) && !defined(PROBE_ENABLE_PIN)
  #define PROBE_ENABLE_PIN                  SERVO0_PIN
#endif

//
// Z Probe
//
#define Z_MIN_PROBE_PIN                     PD6

//
// Limit Switches
//
#define Z2_STOP_PIN                         PD3

#include "pins_LANGGO407_V2.h"
