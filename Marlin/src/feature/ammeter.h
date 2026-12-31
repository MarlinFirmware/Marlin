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

#include "../inc/MarlinConfigPre.h"

#include <stdint.h>

class Ammeter {
private:
  static float scale;
public:
  static uint16_t sensor_type;              // Die ID: 0x2260 (INA226), 0x3220 (INA3221), or 0 if not found
  static float current;                     // (A) Last current read from the default channel
  static void init();
  static float read();                      // Read the default channel. Returns mA below 0.1A, otherwise A
  static float read_mA(const uint8_t channel);          // Read one channel (INA226 has only channel 1)
  static uint16_t read_mV(const uint8_t channel);       // Bus voltage of one channel
};

extern Ammeter ammeter;
