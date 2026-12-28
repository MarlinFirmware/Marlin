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

#include "../../../inc/MarlinConfig.h"

#if HAS_SPI_TFT

#include "tft_spi.h"

#define TFT_BUS SPI8

SPIClass TFT_SPI::SPIx(1);    // Framework bus 1: Flexcomm 8
uint8_t TFT_SPI::dataBits = DATASIZE_8BIT;

void TFT_SPI::init() {
  #if PIN_EXISTS(TFT_RESET)
    OUT_WRITE(TFT_RESET_PIN, HIGH);
    delay(100);
  #endif

  #if PIN_EXISTS(TFT_BACKLIGHT)
    OUT_WRITE(TFT_BACKLIGHT_PIN, HIGH);
  #endif

  OUT_WRITE(TFT_DC_PIN, HIGH);
  OUT_WRITE(TFT_CS_PIN, HIGH);
}

// The SD card and the touch controller share this bus, so set it up every time
void TFT_SPI::dataTransferBegin(uint16_t dataWidth/*=DATASIZE_16BIT*/, const uint32_t clock/*=TFT_SPI_SPEED_HZ*/) {
  SPIx.beginTransaction(SPISettings(clock, kSPI_MsbFirst, SPI_MODE0, kSPI_Data8Bits, false));
  dataBits = dataWidth;
  WRITE(TFT_CS_PIN, LOW);
}

// Queue one word. The last one of a transfer ends the frame, which lets the bus go idle.
void TFT_SPI::send(const uint16_t data, const bool last) {
  while (!(TFT_BUS->FIFOSTAT & SPI_FIFOSTAT_TXNOTFULL_MASK)) { /* wait */ }
  TFT_BUS->FIFOWR = data | SPI_FIFOWR_LEN(dataBits - 1) | SPI_FIFOWR_RXIGNORE_MASK
                  | SPI_FIFOWR_TXSSEL0_N_MASK | SPI_FIFOWR_TXSSEL1_N_MASK | SPI_FIFOWR_TXSSEL2_N_MASK | SPI_FIFOWR_TXSSEL3_N_MASK
                  | (last ? SPI_FIFOWR_EOT_MASK : 0);
}

// Wait for the last bit to leave, so that CS and DC can change
void TFT_SPI::waitIdle() {
  while (!(TFT_BUS->FIFOSTAT & SPI_FIFOSTAT_TXEMPTY_MASK)) { /* wait */ }
  while (!(TFT_BUS->STAT & SPI_STAT_MSTIDLE_MASK)) { /* wait */ }
}

void TFT_SPI::transmit(uint32_t memoryIncrease, uint16_t *data, uint32_t count) {
  if (!count) return;
  dataTransferBegin(DATASIZE_16BIT);
  if (memoryIncrease)
    while (count--) send(*data++, !count);
  else
    while (count--) send(*data, !count);
  waitIdle();
  dataTransferEnd();
}

#ifdef TFT_DEFAULT_DRIVER
  #include "../../../lcd/tft_io/tft_ids.h"
#endif

uint32_t TFT_SPI::getID() {
  uint32_t id;
  id = readID(LCD_READ_ID);
  if ((id & 0xFFFF) == 0 || (id & 0xFFFF) == 0xFFFF)
    id = readID(LCD_READ_ID4);
    #ifdef TFT_DEFAULT_DRIVER
      if ((id & 0xFFFF) == 0 || (id & 0xFFFF) == 0xFFFF)
        id = TFT_DEFAULT_DRIVER;
    #endif
  return id;
}

uint32_t TFT_SPI::readID(const uint16_t inReg) {
  uint32_t data = 0;

  #if PIN_EXISTS(TFT_MISO)
    dataTransferBegin(DATASIZE_8BIT, 1000000);
    writeReg(inReg);
    for (uint8_t i = 0; i < 4; ++i)
      data = (data << 8) | SPIx.transfer(0xFF);
    dataTransferEnd();
  #endif

  return data >> 7;
}

#endif // HAS_SPI_TFT
#endif // TARGET_LPC5528
