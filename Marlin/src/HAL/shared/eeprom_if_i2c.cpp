/**
 * Marlin 3D Printer Firmware
 * Copyright (c) 2020 MarlinFirmware [https://github.com/MarlinFirmware/Marlin]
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
 * Platform-independent Arduino functions for I2C EEPROM.
 * Enable USE_SHARED_EEPROM if not supplied by the framework.
 */

#include "../../inc/MarlinConfig.h"

#if ENABLED(I2C_EEPROM)

#include "eeprom_if.h"

#if ENABLED(SOFT_I2C_EEPROM)
  #include <SlowSoftWire.h>
  SlowSoftWire eWire = SlowSoftWire(I2C_SDA_PIN, I2C_SCL_PIN, true);
#else
  #include <Wire.h>
  #define eWire Wire
#endif

#if defined(I2C_EEPROM_WP_PIN)
  /**
   * BGS: Adding WP Delay to allow for the write transaction to complete
   *      before asserting the WP pin on an EEPROM.
   */
  #ifndef EEPROM_WP_DELAY
    #define EEPROM_WP_DELAY EEPROM_WRITE_DELAY
  #endif
  #ifndef EEPROM_WP_ASSERTED
    #define EEPROM_WP_ASSERTED HIGH
  #endif
  #ifndef EEPROM_WP_DEASSERTED
    #define EEPROM_WP_DEASSERTED LOW
  #endif

/**
 * methods to assert/deassert WP pin on EEPROM
 */
static void _eeprom_wp_assert() { OUT_WRITE(I2C_EEPROM_WP_PIN, EEPROM_WP_ASSERTED); }
static void _eeprom_wp_deassert() { OUT_WRITE(I2C_EEPROM_WP_PIN, EEPROM_WP_DEASSERTED); }

#else
  /**
   * No WP pin. Define the same function names as the WP branch so call
   * sites compile unchanged, and let the optimizer drop the empty bodies.
   */
  static inline void _eeprom_wp_assert() {}
  static inline void _eeprom_wp_deassert() {}
#endif

void eeprom_init() {
  /**
   * BSG: Init the WP to asserted to prevent writes.
   */
  _eeprom_wp_assert();

  #if PINS_EXIST(I2C_SCL, I2C_SDA) && DISABLED(SOFT_I2C_EEPROM)
    I2C_SET_PINS(eWire, I2C_SDA_PIN, I2C_SCL_PIN);
  #endif

  eWire.begin();
}

#if ENABLED(USE_SHARED_EEPROM)

#ifndef EEPROM_WRITE_DELAY
  #define EEPROM_WRITE_DELAY    5
#endif
#ifndef EEPROM_DEVICE_ADDRESS
  #define EEPROM_DEVICE_ADDRESS  0x50
#endif
#ifndef EEPROM_I2C_TRIES
  #define EEPROM_I2C_TRIES       3
#endif

// Wire::endTransmission status for "no ACK on address", meaning no such device.
// Any other non-zero status is a bus fault, which a re-init may clear.
#define I2C_NO_ACK_ADDR          2

static constexpr uint8_t eeprom_device_address = I2C_ADDRESS(EEPROM_DEVICE_ADDRESS);

// ------------------------
// Public functions
// ------------------------

#define SMALL_EEPROM (MARLIN_EEPROM_SIZE <= 2048)

// Combine Address high bits into the device address on <=16Kbit (2K) and >512Kbit (64K) EEPROMs.
// Note: MARLIN_EEPROM_SIZE is specified in bytes, whereas EEPROM model numbers refer to bits.
//       e.g., The "16" in BL24C16 indicates a 16Kbit (2KB) size.
static uint8_t _eeprom_calc_device_address(uint8_t * const pos) {
  const unsigned eeprom_address = (unsigned)pos;
  return (SMALL_EEPROM || MARLIN_EEPROM_SIZE > 65536)
    ? uint8_t(eeprom_device_address | ((eeprom_address >> (SMALL_EEPROM ? 8 : 16)) & 0x07))
    : eeprom_device_address;
}

static void _eeprom_begin(uint8_t * const pos) {
  const unsigned eeprom_address = (unsigned)pos;
  eWire.beginTransmission(_eeprom_calc_device_address(pos));
  if (!SMALL_EEPROM)
    eWire.write(uint8_t((eeprom_address >> 8) & 0xFF));  // Address High, if needed
  eWire.write(uint8_t(eeprom_address & 0xFF));           // Address Low
}

// A disturbed I2C bus can leave the peripheral stuck, and some Wire back-ends neither
// recover from that nor report it, so a transfer can "succeed" with stale or no data.
// Verify every transfer and reset the bus before trying again.

static void _eeprom_bus_reset() {
  // STM32duino's TwoWire keeps its buffers on the heap and frees them only in end(),
  // so begin() on its own would orphan them. The other back-ends used here hold their
  // buffers statically, and SlowSoftWire declares end() without defining it.
  #if defined(HAL_STM32) && DISABLED(SOFT_I2C_EEPROM)
    eWire.end();
  #endif
  eeprom_init();                                 // Force-reset and re-initialize the peripheral
}

// Read one byte, reporting success apart from the value, since 0xFF is valid data.
static bool _eeprom_read_byte(uint8_t * const pos, uint8_t &value) {
  for (uint8_t t = EEPROM_I2C_TRIES; t--;) {
    _eeprom_begin(pos);
    const uint8_t err = eWire.endTransmission();
    if (err == I2C_NO_ACK_ADDR) break;           // Nothing is listening. Don't retry.
    if (!err && eWire.requestFrom(_eeprom_calc_device_address(pos), (byte)1) && eWire.available()) {
      value = eWire.read();
      return true;
    }
    _eeprom_bus_reset();                         // Reset the bus and try again
  }
  return false;
}

void eeprom_write_byte(uint8_t *pos, uint8_t value) {
  for (uint8_t t = EEPROM_I2C_TRIES; t--;) {
    /**
     * Deassert WP on EEPROM at start of Transaction
     */
    _eeprom_wp_deassert();

    _eeprom_begin(pos);
    eWire.write(value);
    const uint8_t err = eWire.endTransmission();
    if (err == I2C_NO_ACK_ADDR) break;           // Nothing is listening. Don't retry.
    if (!err) {
      // wait for write cycle to complete
      // this could be done more efficiently with "acknowledge polling"
      delay(EEPROM_WRITE_DELAY);
      /**
       * re-assert WP after successfull write
       */
      _eeprom_wp_assert();
      uint8_t stored;                            // Confirm the byte was stored
      if (_eeprom_read_byte(pos, stored) && stored == value) return;
    }
    _eeprom_bus_reset();                         // Reset the bus and try again
  }
  /**
   * re-assert WP on exit.
   */
  _eeprom_wp_assert();
}

uint8_t eeprom_read_byte(uint8_t *pos) {
  uint8_t value;
  return _eeprom_read_byte(pos, value) ? value : 0xFF;
}

#endif // USE_SHARED_EEPROM
#endif // I2C_EEPROM
