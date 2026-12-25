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

/**
 * Software SPI functions originally from Arduino Sd2Card Library
 * Copyright (c) 2009 by William Greiman
 */

#ifdef TARGET_LPC5528

/**
 * Hardware SPI and Software SPI implementations are included in this file.
 * The hardware SPI runs faster and has higher throughput but is not compatible
 * with some LCD interfaces/adapters.
 *
 * Control of the slave select pin(s) is handled by the calling routines.
 *
 * Some of the LCD interfaces/adapters result in the LCD SPI and the SD card
 * SPI sharing pins. The SCK, MOSI & MISO pins can NOT be set/cleared with
 * WRITE nor digitalWrite when the hardware SPI module within the LPC55xx is
 * active. If any of these pins are shared then the software SPI must be used.
 */

#include "../../inc/MarlinConfig.h"
#include <SPI.h>

// Hardware SPI and SPIClass

#include "../shared/HAL_SPI.h"

// ------------------------
// Public functions
// ------------------------
#if ENABLED(SOFTWARE_SPI)

  // Software SPI

  #include <SoftwareSPI.h>

  static uint8_t SPI_speed = SPI_FULL_SPEED;

  static uint8_t spiTransfer(uint8_t b) {
    return swSpiTransfer(b, SPI_speed, SD_SCK_PIN, SD_MISO_PIN, SD_MOSI_PIN);
  }

  void spiBegin() {
    swSpiBegin(SD_SCK_PIN, SD_MISO_PIN, SD_MOSI_PIN);
  }

  void spiInit(uint8_t spiRate) {
    SPI_speed = swSpiInit(spiRate, SD_SCK_PIN, SD_MOSI_PIN);
  }

  uint8_t spiRec() { return spiTransfer(0xFF); }

  void spiRead(uint8_t*buf, uint16_t nbyte) {
    for (int i = 0; i < nbyte; i++)
      buf[i] = spiTransfer(0xFF);
  }

  void spiSend(uint8_t b) { (void)spiTransfer(b); }

  void spiSend(const uint8_t *buf, size_t nbyte) {
    for (uint16_t i = 0; i < nbyte; i++)
      (void)spiTransfer(buf[i]);
  }

  void spiSendBlock(uint8_t token, const uint8_t *buf) {
    (void)spiTransfer(token);
    for (uint16_t i = 0; i < 512; i++)
      (void)spiTransfer(buf[i]);
  }

#else // !SOFTWARE_SPI

  /**
   * Hardware SPI
   */

  static SPISettings spiConfig;

  #ifdef SD_SPI_SPEED
    #define INIT_SPI_SPEED SD_SPI_SPEED
  #else
    #define INIT_SPI_SPEED SPI_FULL_SPEED
  #endif

  /**
   * The bus is the core's "SPI" instance, defined at the end of this file:
   * the high-speed SPI (Flexcomm 8) on P1_02 (SCK), P1_03 (MISO) and
   * P0_26 (MOSI). The core's SPI_4 is Flexcomm 4 on P1_19, P1_20 and P1_21.
   */
  void spiBegin() { spiInit(INIT_SPI_SPEED); }

  /**
   * Marlin's rates are successive halvings of the maximum: SPI_FULL_SPEED is
   * the max and SPI_SPEED_6 is 1/64 of it. SD cards must be clocked at or
   * below 400kHz until they are initialized, which is what the slowest rate
   * is for, so the base rate has to divide down past that.
   */
  #ifndef SD_SPI_SPEED_HZ
    #define SD_SPI_SPEED_HZ 20000000  // 20MHz >> 6 == 312kHz
  #endif

  void spiInit(uint8_t spiRate) {
    const uint32_t baudrate = SD_SPI_SPEED_HZ >> _MIN(spiRate, SPI_SPEED_6);
    spiConfig = SPISettings(baudrate, kSPI_MsbFirst, SPI_MODE0, kSPI_Data8Bits, false);
    SPI.beginTransaction(spiConfig);
  }

  static uint8_t doio(uint8_t b) {
    return SPI.transfer(b & 0x00FF);
  }

  void spiSend(uint8_t b) { doio(b); }

  void spiSend(const uint8_t *buf, size_t nbyte) {
    for (uint16_t i = 0; i < nbyte; i++) doio(buf[i]);
  }

  void spiSend(uint32_t chan, byte b) {
    UNUSED(chan);
    doio(b);
  }

  void spiSend(uint32_t chan, const uint8_t *buf, size_t nbyte) {
    UNUSED(chan);
    for (uint16_t i = 0; i < nbyte; i++) doio(buf[i]);
  }

  // Read single byte from SPI
  uint8_t spiRec() { return doio(0xFF); }

  uint8_t spiRec(uint32_t chan) {
    UNUSED(chan);
    return doio(0xFF);
  }

  // Read from SPI into buffer
  void spiRead(uint8_t *buf, uint16_t nbyte) {
    for (uint16_t i = 0; i < nbyte; i++) buf[i] = doio(0xFF);
  }

  uint8_t spiTransfer(uint8_t b) { return doio(b); }

  // Write from buffer to SPI
  void spiSendBlock(uint8_t token, const uint8_t *buf) {
   (void)spiTransfer(token);
    for (uint16_t i = 0; i < 512; i++)
      (void)spiTransfer(buf[i]);
  }

  // Begin SPI transaction, set clock, bit order, data mode
  void spiBeginTransaction(uint32_t spiClock, uint8_t bitOrder, uint8_t dataMode) {
    const auto order = bitOrder == LSBFIRST ? kSPI_LsbFirst : kSPI_MsbFirst;
    spiConfig = SPISettings(spiClock, order, static_cast<spi_dataMode_t>(dataMode), kSPI_Data8Bits, false);
    SPI.beginTransaction(spiConfig);
  }

#endif // !SOFTWARE_SPI

// Retain the pin init state of the SPI, to avoid init more than once,
// even if more instances of SPIClass exist
// static bool spiInitialised[BOARD_NR_SPI] = { false };

SPIClass SPI(1);


#endif // TARGET_LPC5528
