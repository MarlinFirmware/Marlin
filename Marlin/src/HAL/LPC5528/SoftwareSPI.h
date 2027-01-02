/**
 * Marlin 3D Printer Firmware
 * Copyright (c) 2025 MarlinFirmware [https://github.com/MarlinFirmware/Marlin]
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
 * Software SPI for any three pins
 *
 * swSpiInit() takes one of Marlin's SPI rates (0 to 6) and returns the speed
 * value to pass to the transfer functions. The bit rates are at most:
 *   0   - 5 MHz
 *   1-2 - 2 MHz
 *   3   - 1 MHz
 *   4   - 500 kHz
 *   5   - 250 kHz
 *   6   - 125 kHz
 */

#include "../../core/types.h"
#include "HAL.h"

void swSpiBegin(const pin_t sck_pin, const pin_t miso_pin, const pin_t mosi_pin);

// Idle the bus and get the speed value for a rate
uint8_t swSpiInit(const uint8_t spiRate, const pin_t sck_pin, const pin_t mosi_pin);

// SPI mode 0: clock idles low, data is read on the rising edge
uint8_t swSpiTransfer(uint8_t b, const uint8_t spi_speed, const pin_t sck_pin, const pin_t miso_pin, const pin_t mosi_pin);

// SPI mode 3: clock idles high, data is read on the rising edge
uint8_t swSpiTransfer_mode_3(uint8_t b, const uint8_t spi_speed, const pin_t sck_pin, const pin_t miso_pin, const pin_t mosi_pin);
