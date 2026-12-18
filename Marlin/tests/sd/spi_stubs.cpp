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

/**
 * SPI stand-ins for unit tests with SD support. The Linux HAL has no SPI,
 * but the SD card driver needs these to link. No card is ever attached.
 */

#include "../test/unit_tests.h"
#include "src/inc/MarlinConfig.h"

#if NEED_SD2CARD_SPI

#include "src/HAL/shared/HAL_SPI.h"

void spiBegin() {}
void spiInit(uint8_t) {}
void spiSend(uint8_t) {}
uint8_t spiRec() { return 0xFF; }   // An idle bus reads all ones
void spiRead(uint8_t *buf, uint16_t nbyte) { memset(buf, 0xFF, nbyte); }
void spiSendBlock(uint8_t, const uint8_t *) {}

#endif // NEED_SD2CARD_SPI
