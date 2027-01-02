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

#include "../../../inc/MarlinConfig.h"

#include <SPI.h>

#ifndef LCD_READ_ID
  #define LCD_READ_ID  0x04   // Read display identification information (0xD3 on ILI9341)
#endif
#ifndef LCD_READ_ID4
  #define LCD_READ_ID4 0xD3   // Read display identification information (0xD3 on ILI9341)
#endif

// The display is on the high-speed SPI (Flexcomm 8). Its clock is the 150 MHz PLL / 3,
// so the bus runs at 50 MHz or at 50 MHz / n, whichever is nearest to the speed asked for.
#ifndef TFT_SPI_SPEED_HZ
  #define TFT_SPI_SPEED_HZ 50000000
#endif

#define DATASIZE_8BIT     8
#define DATASIZE_16BIT    16
#define TFT_IO_DRIVER     TFT_SPI
#define DMA_MAX_WORDS     0xFFFF

#define DMA_MINC_ENABLE   1
#define DMA_MINC_DISABLE  0

/**
 * Words go straight into the SPI's FIFO, which takes the word length with
 * each one, so 8 and 16 bit transfers need no change of bus settings.
 * There is no DMA: every write is finished when it returns.
 */
class TFT_SPI {
private:
  static uint8_t dataBits;

  static uint32_t readID(const uint16_t inReg);
  static void send(const uint16_t data, const bool last);
  static void waitIdle();
  static void transmit(uint16_t data) { send(data, true); waitIdle(); }
  static void transmit(uint32_t memoryIncrease, uint16_t *data, uint32_t count);

public:
  static SPIClass SPIx;

  static void init();
  static uint32_t getID();
  static bool isBusy() { return false; }
  static void abort() { dataTransferEnd(); }

  static void dataTransferBegin(uint16_t dataWidth=DATASIZE_16BIT, const uint32_t clock=TFT_SPI_SPEED_HZ);
  static void dataTransferEnd() { WRITE(TFT_CS_PIN, HIGH); }

  static void writeData(uint16_t data) { transmit(data); }
  static void writeReg(const uint16_t inReg) { WRITE(TFT_DC_PIN, LOW); transmit(inReg); WRITE(TFT_DC_PIN, HIGH); }

  static void writeSequence_DMA(uint16_t *data, uint16_t count) { transmit(DMA_MINC_ENABLE, data, count); }
  static void writeMultiple_DMA(uint16_t color, uint16_t count) { transmit(DMA_MINC_DISABLE, &color, count); }

  static void writeSequence(uint16_t *data, uint16_t count) { transmit(DMA_MINC_ENABLE, data, count); }
  static void writeMultiple(uint16_t color, uint32_t count) { transmit(DMA_MINC_DISABLE, &color, count); }
};
