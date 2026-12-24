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
#ifdef ARDUINO_ARCH_HC32

#include "../../../inc/MarlinConfig.h"

#if ALL(HAS_MARLINUI_U8GLIB, IS_U8GLIB_ST7920) && defined(HC32_INVERTED_GPIO_PINS)
  #include <U8glib-HAL.h>
  #include "../gpio_inversion.h"

  uint8_t u8g_com_HAL_HC32_st7920_sw_spi_fn(u8g_t *u8g, uint8_t msg, uint8_t arg_val, void *arg_ptr) {
    const uint8_t result = u8g_com_arduino_st7920_spi_fn(u8g, msg, arg_val, arg_ptr);
    if (msg == U8G_COM_MSG_INIT && result) {
      // Only touch the configured LCD pins, not unrelated board outputs.
      const uint8_t pins[] = { U8G_PI_CS, U8G_PI_SCK, U8G_PI_MOSI };
      for (const uint8_t index : pins) {
        const uint8_t pin = u8g->pin_list[index];
        if (pin != U8G_PIN_NONE && !HC32GPIO::apply_inversion(pin)) return 0;
      }
    }
    return result;
  }
#endif

#endif // ARDUINO_ARCH_HC32
