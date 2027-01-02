/**
 * Marlin 3D Printer Firmware
 * Copyright (c) 2027 MarlinFirmware [https://github.com/MarlinFirmware/Marlin]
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
 * BOARD_TRONXY_CXY_446_V6
 *
 * CXY-V6-191121. Like CXY-446-V10, with a write-protect pin for the I2C EEPROM.
 */

#define BOARD_INFO_NAME                       "BOARD_TRONXY_CXY_446_V6"
#define DEFAULT_MACHINE_NAME                  "TRONXY CXY 446 V6"

#include "pins_TRONXY_CXY_446_V10.h"

//
// I2C EEPROM - FT24C16A
//
#if ENABLED(I2C_EEPROM)
  #define I2C_EEPROM_WP_PIN                 PB7
  #define I2C_SCL_PIN                       PB8
  #define I2C_SDA_PIN                       PB9
  #define EEPROM_DEVICE_ADDRESS             0x50  // A0 / A1 / A2 = GND
#endif
