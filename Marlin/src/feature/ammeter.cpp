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

#include "../inc/MarlinConfig.h"

#if ENABLED(I2C_AMMETER)

#include "ammeter.h"

#include <SlowSoftI2CMaster.h>

#ifndef I2C_AMMETER_SDA_PIN
  #define I2C_AMMETER_SDA_PIN SDA
#endif
#ifndef I2C_AMMETER_SCL_PIN
  #define I2C_AMMETER_SCL_PIN SCL
#endif
#ifndef I2C_AMMETER_ADDRESS
  #define I2C_AMMETER_ADDRESS 0x40
#endif
#ifndef I2C_AMMETER_IMAX
  #define I2C_AMMETER_IMAX     0.500  // Calibration range 500 Milliamps
#endif
#ifndef I2C_AMMETER_MONITOR_CHANNEL
  #define I2C_AMMETER_MONITOR_CHANNEL 1
#endif

static_assert(WITHIN(I2C_AMMETER_MONITOR_CHANNEL, 1, 3), "I2C_AMMETER_MONITOR_CHANNEL must be 1, 2, or 3.");

// Registers
constexpr uint8_t INA_REG_CONFIG          = 0x00,
                  INA226_REG_CURRENT      = 0x04,
                  INA226_REG_CALIBRATION  = 0x05,
                  INA_REG_MANUFACTURER_ID = 0xFE,
                  INA_REG_DIE_ID          = 0xFF;

constexpr uint16_t INA_TI_ID = 0x5449, INA226_ID = 0x2260, INA3221_ID = 0x3220;

// INA3221 shunt voltage: 40uV per step in bits 15-3, so 5uV per count of the register
constexpr float INA3221_SHUNT_VOLTS = 0.000005f;

// INA226 current register step, rounded up to a multiple of 0.1mA
constexpr float INA226_LSB = 0.0001f * (int32_t(float(I2C_AMMETER_IMAX) / 32767.0f / 0.0001f) + 1);

Ammeter ammeter;

uint16_t Ammeter::sensor_type; // = 0
float Ammeter::scale = 1,
      Ammeter::current;

static SlowSoftI2CMaster ammeter_i2c(I2C_AMMETER_SDA_PIN, I2C_AMMETER_SCL_PIN, true);

static bool read_register(const uint8_t reg, uint16_t &value) {
  const bool ok = ammeter_i2c.i2c_start((I2C_AMMETER_ADDRESS << 1) | I2C_WRITE)
               && ammeter_i2c.i2c_write(reg)
               && ammeter_i2c.i2c_rep_start((I2C_AMMETER_ADDRESS << 1) | I2C_READ);
  if (ok) {
    const uint8_t hi = ammeter_i2c.i2c_read(false),   // Two statements to fix the byte order
                  lo = ammeter_i2c.i2c_read(true);
    value = (uint16_t(hi) << 8) | lo;
  }
  ammeter_i2c.i2c_stop();
  #if ENABLED(I2C_AMMETER_DEBUGGING)
    SERIAL_ECHOPGM("Ammeter register ", reg);
    if (ok) SERIAL_ECHOLNPGM(": ", value); else SERIAL_ECHOLNPGM(": no response");
  #endif
  return ok;
}

static void write_register(const uint8_t reg, const uint16_t value) {
  if (ammeter_i2c.i2c_start((I2C_AMMETER_ADDRESS << 1) | I2C_WRITE)) {
    ammeter_i2c.i2c_write(reg);
    ammeter_i2c.i2c_write(value >> 8);
    ammeter_i2c.i2c_write(value & 0xFF);
  }
  ammeter_i2c.i2c_stop();
}

void Ammeter::init() {
  sensor_type = 0;
  uint16_t id;
  if (!ammeter_i2c.i2c_init() || !read_register(INA_REG_MANUFACTURER_ID, id) || id != INA_TI_ID || !read_register(INA_REG_DIE_ID, id)) {
    SERIAL_ECHO_MSG("Ammeter not found");
    return;
  }

  switch (id) {
    case INA226_ID:
      write_register(INA_REG_CONFIG, 0x4527);   // 16 averages, 1.1ms conversions, continuous shunt and bus
      write_register(INA226_REG_CALIBRATION, uint16_t(0.00512f / (INA226_LSB * float(I2C_AMMETER_SHUNT_RESISTOR))));
      break;

    case INA3221_ID: {
      // The power-on config measures all channels continuously. Limits are shunt voltages.
      #if defined(I2C_AMMETER_WARN_CURRENT_MA) || defined(I2C_AMMETER_ALARM_CURRENT_MA)
        constexpr uint8_t ch = (I2C_AMMETER_MONITOR_CHANNEL - 1) * 2;
        constexpr float counts_per_mA = float(I2C_AMMETER_SHUNT_RESISTOR) / 1000.0f / INA3221_SHUNT_VOLTS;
      #endif
      #ifdef I2C_AMMETER_ALARM_CURRENT_MA
        write_register(0x07 + ch, uint16_t((I2C_AMMETER_ALARM_CURRENT_MA) * counts_per_mA) & 0xFFF8);
      #endif
      #ifdef I2C_AMMETER_WARN_CURRENT_MA
        write_register(0x08 + ch, uint16_t((I2C_AMMETER_WARN_CURRENT_MA) * counts_per_mA) & 0xFFF8);
      #endif
    } break;

    default:
      SERIAL_ECHO_MSG("Ammeter not supported");
      return;
  }
  sensor_type = id;
}

float Ammeter::read_mA(const uint8_t channel) {
  uint16_t raw;
  switch (sensor_type) {
    case INA226_ID:
      if (channel == 1 && read_register(INA226_REG_CURRENT, raw))
        return int16_t(raw) * INA226_LSB * 1000.0f;
      break;
    case INA3221_ID:
      if (WITHIN(channel, 1, 3) && read_register(channel * 2 - 1, raw))
        return int16_t(raw) * INA3221_SHUNT_VOLTS / float(I2C_AMMETER_SHUNT_RESISTOR) * 1000.0f;
      break;
  }
  return 0;
}

uint16_t Ammeter::read_mV(const uint8_t channel) {
  uint16_t raw;
  switch (sensor_type) {
    case INA226_ID:   // 1.25mV per count
      if (channel == 1 && read_register(0x02, raw)) return uint32_t(raw) * 5 / 4;
      break;
    case INA3221_ID:  // 8mV per step in bits 15-3, so 1mV per count
      if (WITHIN(channel, 1, 3) && read_register(channel * 2, raw)) return raw;
      break;
  }
  return 0;
}

float Ammeter::read() {
  current = read_mA(sensor_type == INA3221_ID ? I2C_AMMETER_MONITOR_CHANNEL : 1) / 1000.0f;
  if (current <= 0.0001f) current = 0;  // Clean up least-significant-bit amplification errors
  scale = current < 0.1f ? 1000 : 1;
  return current * scale;
}

#endif // I2C_AMMETER
