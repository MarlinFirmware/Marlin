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

#include <stdint.h>
#include "SdInfo.h"

/**
 * DiskIO Interface
 *
 * Interface for low level disk io
 */
class DiskIODriver {
public:
  /**
   * Initialize an SD flash memory card with default clock rate and chip
   * select pin.  See sd2Card::init(uint8_t sckRateID, uint8_t chipSelectPin).
   *
   * \return true for success or false for failure.
   */
  virtual bool init(const uint8_t sckRateID, const pin_t chipSelectPin) = 0; //TODO: only for SPI

  /**
   * Start an initialization that is completed by calling initStep(),
   * so the caller isn't blocked while the card gets ready.
   * By default the whole initialization is done here.
   */
  virtual void initStart(const uint8_t sckRateID, const pin_t chipSelectPin) {
    initResult = init(sckRateID, chipSelectPin) ? 1 : -1;
  }

  /**
   * Continue an initialization started by initStart().
   *
   * \return 0 while in progress, 1 for success, or -1 for failure.
   */
  virtual int8_t initStep() { return initResult; }

  /**
   * Read a card's CSD register. The CSD contains Card-Specific Data that
   * provides information regarding access to the card's contents.
   *
   * \param[out] csd pointer to area for returned data.
   *
   * \return true for success or false for failure.
   */
  virtual bool readCSD(csd_t * const csd) = 0;

  virtual bool readStart(const uint32_t block) = 0;
  virtual bool readData(uint8_t * const dst) = 0;
  virtual bool readStop() = 0;

  virtual bool writeStart(const uint32_t block, const uint32_t) = 0;
  virtual bool writeData(const uint8_t* src) = 0;
  virtual bool writeStop() = 0;

  virtual bool readBlock(const uint32_t block, uint8_t * const dst) = 0;
  virtual bool writeBlock(const uint32_t blockNumber, const uint8_t * const src) = 0;

  #if HAS_SD_WRITE_BLOCKS
    // Write 'count' blocks in a row. Drivers that can send them in one command override this.
    virtual bool writeBlocks(const uint32_t blockNumber, const uint8_t * const src, const uint32_t count) {
      for (uint32_t i = 0; i < count; i++)
        if (!writeBlock(blockNumber + i, src + i * 512UL)) return false;
      return true;
    }
  #endif

  virtual uint32_t cardSize() = 0;

  virtual bool isReady() = 0;

  virtual void idle() = 0;

protected:
  int8_t initResult = 0;
};
