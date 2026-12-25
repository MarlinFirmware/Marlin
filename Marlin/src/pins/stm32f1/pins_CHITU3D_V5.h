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

#define BOARD_INFO_NAME "Chitu3D V5"

//
// Servos
//
#define SERVO0_PIN                          PA13  // Z+ (behind FILAMENT) Pinout [+5v|G|S]

//
// Limit Switches
//
#define Z_STOP_PIN                          PA14  // Pinout [+12/24v|G|S]

//
// On some V5 boards PA14 reads LOW (triggered) from power-up until the sensor is first activated.
// Pull it up as early as possible. Enabled by env:chitu_v5_gpio_init. (Maple does this in boards_setup.cpp.)
//
#if ALL(HAL_STM32, CHITU_V5_Z_MIN_BUGFIX)
  #define BOARD_PREINIT() SET_INPUT_PULLUP(Z_STOP_PIN)
#endif

#include "pins_CHITU3D_common.h"
