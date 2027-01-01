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
 * NeoPixel support
 */

#ifndef _NEOPIXEL_INCLUDE_
  #error "Always include 'leds.h' and not 'neopixel.h' directly."
#endif

// ------------------------
// Includes
// ------------------------

#include "../../inc/MarlinConfig.h"

#include <Adafruit_NeoPixel.h>
#include <stdint.h>

// ------------------------
// Defines
// ------------------------

#define _NEO_IS_RGBW(N) ((N) & 0x30) != (((N) >> 2) & 0x30)

#if _NEO_IS_RGBW(NEOPIXEL_TYPE)
  #define HAS_WHITE_NEOPIXEL_1 1
#endif

#if ENABLED(NEOPIXEL2_SEPARATE)
  #if _NEO_IS_RGBW(NEOPIXEL2_TYPE)
    #define HAS_WHITE_NEOPIXEL_2 1
  #endif
#elif defined(NEOPIXEL2_TYPE) && NEOPIXEL2_TYPE != NEOPIXEL_TYPE
  #define MULTIPLE_NEOPIXEL_TYPES 1
#endif

#if ANY(MULTIPLE_NEOPIXEL_TYPES, NEOPIXEL2_INSERIES)
  #define CONJOINED_NEOPIXEL 1
#endif

#undef _NEO_IS_RGBW

/**
 * The STM32 Arduino core gives every output the fastest slew rate. With that
 * setting on the data pin some NeoPixels miscount bits and show shifted colors.
 * Use the slowest slew rate, which is still far faster than the 800kHz signal needs.
 */
#ifdef ARDUINO_ARCH_STM32
  #define NEOPIXEL_SLOW_EDGES(P) LL_GPIO_SetPinSpeed(digitalPinToPort(P), STM_LL_GPIO_PIN(digitalPinToPinName(P)), LL_GPIO_SPEED_FREQ_LOW)
#else
  #define NEOPIXEL_SLOW_EDGES(P) NOOP
#endif

// ------------------------
// Types
// ------------------------

typedef value_t(TERN0(NEOPIXEL_LED, NEOPIXEL_PIXELS)) pixel_index_t;

// ------------------------
// Classes
// ------------------------

class Marlin_NeoPixel {
private:
  static Adafruit_NeoPixel adaneo1;
  #if CONJOINED_NEOPIXEL
    static Adafruit_NeoPixel adaneo2;
  #endif

public:
  static pixel_index_t neoindex;

  static void init();
  static void set_color_startup(const uint32_t c);

  static void set_color(const uint32_t c);

  #ifdef NEOPIXEL_BKGD_INDEX_FIRST
    static void set_background_color(const uint8_t r, const uint8_t g, const uint8_t b, const uint8_t w);
    static void set_background_color(const uint8_t (&rgbw)[4]) { set_background_color(rgbw[0], rgbw[1], rgbw[2], rgbw[3]); }
    static void reset_background_color();
    static void set_background_off();
  #endif

  static void begin() {
    adaneo1.begin();
    NEOPIXEL_SLOW_EDGES(NEOPIXEL_PIN);
    #if CONJOINED_NEOPIXEL
      adaneo2.begin();
      NEOPIXEL_SLOW_EDGES(NEOPIXEL2_PIN);
    #endif
  }

  static void set_pixel_color(const uint16_t n, const uint32_t c) {
    #if ENABLED(NEOPIXEL2_INSERIES)
      if (n >= NEOPIXEL_PIXELS) adaneo2.setPixelColor(n - (NEOPIXEL_PIXELS), c);
      else adaneo1.setPixelColor(n, c);
    #else
      adaneo1.setPixelColor(n, c);
      TERN_(MULTIPLE_NEOPIXEL_TYPES, adaneo2.setPixelColor(n, c));
    #endif
  }

  static void set_brightness(const uint8_t b) {
    adaneo1.setBrightness(b);
    TERN_(CONJOINED_NEOPIXEL, adaneo2.setBrightness(b));
  }

  static void show() {
    // Some platforms cannot maintain PWM output when NeoPixel disables interrupts for long durations.
    TERN_(HAS_PAUSE_SERVO_OUTPUT, PAUSE_SERVO_OUTPUT());
    adaneo1.show();
    #if PIN_EXISTS(NEOPIXEL2)
      #if CONJOINED_NEOPIXEL
        adaneo2.show();
      #elif DISABLED(NEOPIXEL2_SEPARATE)
        adaneo1.setPin(NEOPIXEL2_PIN);
        NEOPIXEL_SLOW_EDGES(NEOPIXEL2_PIN);
        adaneo1.show();
        adaneo1.setPin(NEOPIXEL_PIN);
        NEOPIXEL_SLOW_EDGES(NEOPIXEL_PIN);
      #endif
    #endif
    TERN_(HAS_PAUSE_SERVO_OUTPUT, RESUME_SERVO_OUTPUT());
  }

  // Accessors
  static uint16_t pixels() { return MUL_TERN(NEOPIXEL2_INSERIES, adaneo1.numPixels(), 2); }

  static uint32_t pixel_color(const uint16_t n) {
    #if ENABLED(NEOPIXEL2_INSERIES)
      if (n >= NEOPIXEL_PIXELS) return adaneo2.getPixelColor(n - (NEOPIXEL_PIXELS));
    #endif
    return adaneo1.getPixelColor(n);
  }

  static uint8_t brightness() { return adaneo1.getBrightness(); }

  static uint32_t Color(uint8_t r, uint8_t g, uint8_t b OPTARG(HAS_WHITE_NEOPIXEL_1, uint8_t w=0)) {
    return adaneo1.Color(r, g, b OPTARG(HAS_WHITE_NEOPIXEL_1, w));
  }
  static uint32_t White() {
    return Color(
      #if HAS_WHITE_NEOPIXEL_1
        0, 0, 0, 255
      #else
        255, 255, 255
      #endif
    );
  }
};

extern Marlin_NeoPixel neo;

// Neo pixel channel 2
#if ENABLED(NEOPIXEL2_SEPARATE)

  class Marlin_NeoPixel2 {
  private:
    static Adafruit_NeoPixel adaneo;

  public:
    static pixel_index_t neoindex;

    static void init();
    static void set_color_startup(const uint32_t c);

    static void set_color(const uint32_t c);

    static void begin() { adaneo.begin(); NEOPIXEL_SLOW_EDGES(NEOPIXEL2_PIN); }
    static void set_pixel_color(const uint16_t n, const uint32_t c) { adaneo.setPixelColor(n, c); }
    static void set_brightness(const uint8_t b) { adaneo.setBrightness(b); }
    static void show() { adaneo.show(); }

    // Accessors
    static uint16_t pixels() { return adaneo.numPixels();}
    static uint32_t pixel_color(const uint16_t n) { return adaneo.getPixelColor(n); }
    static uint8_t brightness() { return adaneo.getBrightness(); }
    static uint32_t Color(uint8_t r, uint8_t g, uint8_t b OPTARG(HAS_WHITE_NEOPIXEL_2, uint8_t w=0)) {
      return adaneo.Color(r, g, b OPTARG(HAS_WHITE_NEOPIXEL_2, w));
    }
    static uint32_t White() {
      return Color(
        #if HAS_WHITE_NEOPIXEL_2
          0, 0, 0, 255
        #else
          255, 255, 255
        #endif
      );
    }
  };

  extern Marlin_NeoPixel2 neo2;

#endif // NEOPIXEL2_SEPARATE
