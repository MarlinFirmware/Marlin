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
#pragma once

/**
 * Pins Debugging for LPC5528
 * See PinsDebugBase in pins/pinsDebug.h for the hooks.
 */

#define NUM_DIGITAL_PINS MAX_PIN_NUM  // P0_00 to P1_31

struct PinsDebug : PinsDebugBase<PinsDebug> {

  static constexpr uint16_t count = NUM_DIGITAL_PINS;
  static constexpr uint8_t name_pad = 17;         // space needed to be pretty if not first name assigned to a pin

  // The SWD pins. Toggling them cuts off a connected debug probe.
  static bool never_touch(const uint16_t index) { return index == P0_11 || index == P0_12; }

  // The pin's IOCON register: function, pull, digital / analog mode.
  // The core turns the IOCON clock off after setting up SPI, PWM and ADC pins,
  // and without it every pin reads back the same stale value.
  static uint32_t iocon(const pin_t pin) {
    CLOCK_EnableClock(kCLOCK_Iocon);
    return IOCON->PIO[get_gpio_port(pin)][get_gpio_pin(pin)];
  }
  static uint8_t function(const pin_t pin) { return iocon(pin) & IOCON_PIO_FUNC_MASK; }

  // analogRead() takes a pin number, so the pin is its own analog index
  static int16_t analog_index(const pin_t pin) { return is_valid(pin) && PIN_HAS_ADC(pin) ? pin : -1; }
  static bool is_analog(const pin_t pin) { return analog_index(pin) >= 0; }

  // With the digital input buffer off the pin is in analog mode and reads LOW
  static bool analog_only(const pin_t pin) { return !(iocon(pin) & IOCON_PIO_DIGIMODE_MASK); }

  // An output only as a GPIO. Other functions are driven by their peripheral.
  static bool is_output(const pin_t pin) {
    return is_valid(pin) && function(pin) == 0 && TEST(GPIO->DIR[get_gpio_port(pin)], get_gpio_pin(pin));
  }

  // ADC0 channel of an analog-capable pin (data sheet pin description table)
  static int8_t adc_channel(const pin_t pin) {
    switch (pin) {
      case P0_23: return 0;
      case P0_10: return 1;
      case P0_15: return 2;
      case P0_31: return 3;
      case P1_08: return 4;
      case P0_16: return 8;
      case P0_11: return 9;
      case P0_12: return 10;
      case P1_00: return 11;
      case P1_09: return 12;
      default:    return -1;
    }
  }

  static void print_number(const pin_t pin) {
    char buffer[12];
    sprintf_P(buffer, PSTR("P%d_%02d"), int(get_gpio_port(pin)), int(get_gpio_pin(pin)));
    SERIAL_ECHO(buffer);
  }

  static void print_analog(const pin_t pin) {
    char buffer[12];
    sprintf_P(buffer, PSTR("_A%-6d"), int(adc_channel(pin)));
    SERIAL_ECHO(buffer);
  }

  // Show a pin that has been handed to a peripheral (timer output, serial, SPI, ...)
  static void print_pwm(const pin_t pin) {
    const uint8_t f = function(pin);
    if (f) {
      char buffer[12];
      sprintf_P(buffer, PSTR("  FUNC %d"), int(f));
      SERIAL_ECHO(buffer);
    }
  }

};
