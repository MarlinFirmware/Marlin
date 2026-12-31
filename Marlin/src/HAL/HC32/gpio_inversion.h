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
#pragma once

#include <wiring_digital.h>
#include <drivers/gpio/gpio.h>

// Board opt-in for normal digital GPIO outputs.
// Inversion is applied after pin initialization; startup transitions are possible.
// Direct pinMode calls require separate integration.
#ifdef HC32_INVERTED_GPIO_PINS

namespace HC32GPIO {
  constexpr gpio_pin_t inverted_pins[] = HC32_INVERTED_GPIO_PINS;

  // Validate board declarations before any GPIO configuration is attempted.
  // Use the framework's numeric GPIO range check (not a pin capability check).
  constexpr bool valid_inverted_pins(const unsigned i = 0) {
    return i == sizeof(inverted_pins) / sizeof(inverted_pins[0])
      || (IS_GPIO_PIN(inverted_pins[i]) && valid_inverted_pins(i + 1));
  }
  static_assert(valid_inverted_pins(), "HC32_INVERTED_GPIO_PINS contains an invalid GPIO number.");

  inline bool is_inverted(const gpio_pin_t pin) {
    for (const gpio_pin_t p : inverted_pins)
      if (p == pin) return true;
    return false;
  }

  // Only invert normal digital GPIO outputs. Preserve the configuration returned
  // by the framework, changing INVE only.
  inline bool apply_inversion(const gpio_pin_t pin) {
    if (!is_inverted(pin)) return true;
    if (!IS_GPIO_PIN(pin)) return false;
    stc_port_init_t config = {};
    if (GPIO_GetConfig(pin, &config) != Ok) return false;
    if (config.enPinMode != Pin_Mode_Out) return false;

    en_port_func_t function;
    en_functional_state_t subfunction;
    if (GPIO_GetFunc(pin, &function, &subfunction) != Ok || function != Func_Gpio)
      return false;

    if (config.enInvert == Enable) return true;
    config.enInvert = Enable;
    return GPIO_Init(pin, &config) == Ok;
  }

  inline void set_mode(const gpio_pin_t pin, const uint32_t mode) {
    pinMode(pin, mode);
    if (mode == OUTPUT) apply_inversion(pin);
  }
}

#endif // HC32_INVERTED_GPIO_PINS
