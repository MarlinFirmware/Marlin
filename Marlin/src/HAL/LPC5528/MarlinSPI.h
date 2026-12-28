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

#include <SPI.h>

/**
 * Marlin currently requires 3 SPI classes:
 *
 * SPIClass:
 *  This class is normally provided by frameworks and has a semi-default interface.
 *  This is needed because some libraries reference it globally.
 *
 * SPISettings:
 *  Container for SPI configs for SPIClass. As above, libraries may reference it globally.
 *
 * These two classes are often provided by frameworks so we cannot extend them to add
 * useful methods for Marlin.
 *
 * MarlinSPI:
 *  Provides the default SPIClass interface plus some Marlin goodies such as a simplified
 *  interface for SPI DMA transfer.
 *
 */

/**
 * setClockDivider() values: a division of the 150MHz CPU clock. The bus is
 * clocked from that clock / 4, and runs at 18.75MHz at most.
 */
#define SPI_CLOCK_DIV2    2   // 18.75MHz
#define SPI_CLOCK_DIV4    4   // 18.75MHz
#define SPI_CLOCK_DIV8    8   // 18.75MHz
#define SPI_CLOCK_DIV16  16   // 9.4MHz
#define SPI_CLOCK_DIV32  32   // 4.7MHz
#define SPI_CLOCK_DIV64  64   // 2.3MHz
#define SPI_CLOCK_MAX_HZ ((F_CPU) / 8)

class MarlinSPI : public SPIClass {
public:
  // The framework fixes each bus's pins, so the clock pin picks the bus
  MarlinSPI(pin_t, pin_t, pin_t sclk, pin_t=-1) : SPIClass(bus_number(sclk)), _bus(bus_base(sclk)) {}

  void setBitOrder(const uint8_t order) { SPIClass::setBitOrder(order == MSBFIRST ? kSPI_MsbFirst : kSPI_LsbFirst); }
  void setClockDivider(const uint8_t div) { setClock(_MIN((F_CPU) / div, uint32_t(SPI_CLOCK_MAX_HZ))); }

  using SPIClass::transfer;

  // One byte straight through the FIFO: the framework's transfer() takes
  // several times as long to set up as the byte does to send
  uint8_t transfer(const uint8_t b) {
    while (!(_bus->FIFOSTAT & SPI_FIFOSTAT_TXNOTFULL_MASK)) { /* wait */ }
    _bus->FIFOWR = b | SPI_FIFOWR_LEN(7) | SPI_FIFOWR_EOT_MASK
                 | SPI_FIFOWR_TXSSEL0_N_MASK | SPI_FIFOWR_TXSSEL1_N_MASK | SPI_FIFOWR_TXSSEL2_N_MASK | SPI_FIFOWR_TXSSEL3_N_MASK;
    while (!(_bus->FIFOSTAT & SPI_FIFOSTAT_RXNOTEMPTY_MASK)) { /* wait */ }
    return _bus->FIFORD & 0xFF;
  }

  // No DMA: the transfer is done when these return
  uint8_t dmaTransfer(const void *transmitBuf, void *receiveBuf, uint16_t length) {
    spi_transfer_t xfer;
    xfer.txData = (uint8_t*)transmitBuf;
    xfer.rxData = (uint8_t*)receiveBuf;
    xfer.configFlags = kSPI_FrameAssert;
    xfer.dataSize = length;
    return SPI_MasterTransferBlocking(_bus, &xfer) == kStatus_Success;
  }
  uint8_t dmaSend(const void *transmitBuf, uint16_t length, bool=true) { return dmaTransfer(transmitBuf, nullptr, length); }

private:
  SPI_Type * const _bus;

  // Framework bus numbers: 1 = Flexcomm 8 (SCK P1_02), 2 = Flexcomm 0 (SCK P0_28)
  static constexpr uint8_t bus_number(const pin_t sclk) { return sclk == P0_28 ? 2 : 1; }
  static SPI_Type* bus_base(const pin_t sclk) { return sclk == P0_28 ? SPI0 : SPI8; }
};
