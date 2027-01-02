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
#ifdef TARGET_LPC5528

#include "../../inc/MarlinConfig.h"
#include "SoftwareSPI.h"
#include "../shared/Delay.h"

// Half a clock period. Speed 0 is a fixed short wait; the others are 250ns doubled per step.
static inline void swSpiHalfPeriod(const uint8_t spi_speed) {
  if (spi_speed == 0)
    DELAY_NS(60);
  else
    DELAY_NS_VAR(125UL << spi_speed);
}

void swSpiBegin(const pin_t sck_pin, const pin_t miso_pin, const pin_t mosi_pin) {
  pinMode(sck_pin, OUTPUT);
  if (miso_pin >= 0) pinMode(miso_pin, INPUT);
  pinMode(mosi_pin, OUTPUT);
}

uint8_t swSpiInit(const uint8_t spiRate, const pin_t sck_pin, const pin_t mosi_pin) {
  WRITE(mosi_pin, HIGH);
  WRITE(sck_pin, LOW);
  return spiRate == 0 ? 0 : spiRate <= 2 ? 1 : _MIN(spiRate, 6) - 1;
}

uint8_t swSpiTransfer(uint8_t b, const uint8_t spi_speed, const pin_t sck_pin, const pin_t miso_pin, const pin_t mosi_pin) {
  for (uint8_t i = 0; i < 8; ++i) {
    WRITE(mosi_pin, b & 0x80);
    swSpiHalfPeriod(spi_speed);
    WRITE(sck_pin, HIGH);
    b <<= 1;
    if (miso_pin >= 0 && READ(miso_pin)) b |= 1;
    swSpiHalfPeriod(spi_speed);
    WRITE(sck_pin, LOW);
  }
  return b;
}

uint8_t swSpiTransfer_mode_3(uint8_t b, const uint8_t spi_speed, const pin_t sck_pin, const pin_t miso_pin, const pin_t mosi_pin) {
  for (uint8_t i = 0; i < 8; ++i) {
    WRITE(sck_pin, LOW);
    WRITE(mosi_pin, b & 0x80);
    swSpiHalfPeriod(spi_speed);
    WRITE(sck_pin, HIGH);
    b <<= 1;
    if (miso_pin >= 0 && READ(miso_pin)) b |= 1;
    swSpiHalfPeriod(spi_speed);
  }
  return b;
}

#endif // TARGET_LPC5528
