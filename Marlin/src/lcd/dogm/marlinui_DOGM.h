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
 * lcd/dogm/marlinui_DOGM.h
 */

#include "../../inc/MarlinConfigPre.h"

#if HAS_MARLINUI_U8G2
  #include <U8g2lib.h>
  #include "u8g2/HAL_LCD_class_defines.h"
#else
  #include <U8glib-HAL.h>
  #include "u8g/HAL_LCD_class_defines.h"
#endif

//#define ALTERNATIVE_LCD

// Defined DOGLCD_SDA_PIN and DOGLCD_SCL_PIN pins indicate I2C LCD
#if PINS_EXIST(DOGLCD_SDA, DOGLCD_SCL)
  #define IS_I2C_LCD 1
#endif

#if ENABLED(REPRAPWORLD_GRAPHICAL_LCD)

  // RepRapWorld Graphical LCD

  #if HAS_MEDIA
    #ifdef __SAMD21__
      #define U8G_CLASS U8GLIB_ST7920_128X64_4X_HAL             // 2 stripes, HW SPI (Shared with SD card. Non-standard LCD adapter on AVR.)
    #else
      // Hardware SPI on DUE
      #define U8G_CLASS U8GLIB_ST7920_128X64_4X                 // 2 stripes, SW SPI (Original u8glib device)
    #endif
    #define U8G_PARAM LCD_PINS_RS
  #elif (LCD_PINS_D4 == SD_SCK_PIN) && (LCD_PINS_EN == SD_MOSI_PIN)
    // Hardware SPI shared with SD Card
    #define U8G_CLASS U8GLIB_ST7920_128X64_4X_HAL               // 2 stripes, HW SPI (Shared with SD card. Non-standard LCD adapter on AVR.)
    #define U8G_PARAM LCD_PINS_RS
  #else
    // Software SPI
    #define U8G_CLASS U8GLIB_ST7920_128X64_4X                   // 2 stripes, SW SPI (Original u8glib device)
    #define U8G_PARAM LCD_PINS_D4, LCD_PINS_EN, LCD_PINS_RS
  #endif

#elif IS_U8GLIB_ST7920

  // RepRap Discount Full Graphics Smart Controller
  // and other variant LCDs using ST7920

  #if HAS_MARLINUI_U8G2
    #define U8G_CLASS U8G2_ST7920_128X64_HAL                    // Full frame buffer
    #if !HAS_MEDIA && (LCD_PINS_D4 == SD_SCK_PIN) && (LCD_PINS_EN == SD_MOSI_PIN)
      #define U8G_PARAM LCD_PINS_RS                             // HW SPI (Shared with SD card)
    #else
      #define U8G_PARAM LCD_PINS_D4, LCD_PINS_EN, LCD_PINS_RS   // SW SPI
    #endif
  #elif !HAS_MEDIA && (LCD_PINS_D4 == SD_SCK_PIN) && (LCD_PINS_EN == SD_MOSI_PIN)
    #define U8G_CLASS U8GLIB_ST7920_128X64_4X_HAL               // 2 stripes, HW SPI (Shared with SD card. Non-standard LCD adapter on AVR.)
    #define U8G_PARAM LCD_PINS_RS
  #else
    #if ENABLED(ALTERNATIVE_LCD)
      #define U8G_CLASS U8GLIB_ST7920_128X64_4X                 // 2 stripes, SW SPI (Original u8glib device)
    #else
      #define U8G_CLASS U8GLIB_ST7920_128X64_RRD                // Adjust stripes with PAGE_HEIGHT in ultralcd_st7920_u8glib_rrd.h
    #endif
    #define U8G_PARAM LCD_PINS_D4, LCD_PINS_EN, LCD_PINS_RS     // AVR version ignores these pin settings
                                                                // HAL version uses these pin settings
  #endif

#elif ENABLED(CARTESIO_UI)

  // CartesioUI LCD

  #if ENABLED(ALTERNATIVE_LCD)
    #define U8G_CLASS U8GLIB_DOGM128_2X                         // 4 stripes
    #define DOGM_FORCE_SOFT_SPI                                 // SW-SPI
  #else
    #define U8G_CLASS U8GLIB_DOGM128_2X                         // 4 stripes (HW-SPI)
  #endif

#elif IS_U8GLIB_LM6059_AF

  // Based on the Adafruit ST7565 (https://www.adafruit.com/products/250)

  #if ENABLED(ALTERNATIVE_LCD)
    #define U8G_CLASS U8GLIB_LM6059                             // 8 stripes (HW-SPI)
  #else
    #define U8G_CLASS U8GLIB_LM6059_2X                          // 4 stripes (HW-SPI)
  #endif

#elif IS_U8GLIB_NHD_C12832

  // PancakeBot Panel: 128x32 ST7565 (NHD-C12832 compatible, 128 columns)

  #define U8G_CLASS U8GLIB_NHD_C12832                           // 4 pages, SW-SPI
  #define DOGM_FORCE_SOFT_SPI                                   // SW-SPI

#elif IS_U8GLIB_ST7565_64128N

  // MaKrPanel, Mini Viki, Viki 2.0, AZSMZ 12864 ST7565 controller

  #define SMART_RAMPS MB(RAMPS_SMART_EFB, RAMPS_SMART_EEB, RAMPS_SMART_EFF, RAMPS_SMART_EEF, RAMPS_SMART_SF)
  #define U8G_CLASS U8GLIB_64128N_2X_HAL                        // 4 stripes (HW-SPI)

  // Bit-bang a display that is on pins other than the SD card's, unless it has
  // an SPI peripheral of its own (HAS_DOGLCD_HW_SPI).
  #if !HAS_DOGLCD_HW_SPI && ( (SMART_RAMPS && defined(__SAM3X8E__)) \
    || (defined(DOGLCD_SCK) && (DOGLCD_SCK >= 0 && DOGLCD_SCK != SD_SCK_PIN)) \
    || (defined(DOGLCD_MOSI) && (DOGLCD_MOSI >= 0 && DOGLCD_MOSI != SD_MOSI_PIN)) )
    #define DOGM_FORCE_SOFT_SPI                                 // SW-SPI
  #endif

#elif ANY(FYSETC_MINI_12864, MKS_MINI_12864, ENDER2_STOCKDISPLAY)

  // The FYSETC Mini 12864 display                              // "4 stripes"

  // The MKS_MINI_12864 V1/V2 aren't exact copies of the MiniPanel.
  // Panel management is in u8g_dev_uc1701_mini12864_HAL.cpp with
  // extra delays added to remove glitches seen with fast MCUs.

  #define U8G_CLASS U8GLIB_MINI12864_2X_HAL                     // 8 stripes (HW-SPI)

#elif ENABLED(MINIPANEL)

  #if ENABLED(ALTERNATIVE_LCD)
    #define U8G_CLASS U8GLIB_MINI12864
  #else
    #define U8G_CLASS U8GLIB_MINI12864_2X                       // 8 stripes (HW-SPI)
  #endif

#elif ENABLED(MKS_12864OLED_SSD1306)

  // MKS 128x64 (SSD1306) OLED I2C LCD

  #if IS_I2C_LCD
    #define U8G_CLASS U8GLIB_SSD1306_128X64_2X_I2C_2_WIRE       // I2C
  #else
    #define DOGM_FORCE_SOFT_SPI                                 // SW-SPI
    #if ENABLED(ALTERNATIVE_LCD)
      #define U8G_CLASS U8GLIB_SSD1306_128X64_2X                // 4 stripes
    #else
      #define U8G_CLASS U8GLIB_SSD1306_128X64                   // 8 stripes
    #endif
  #endif

#elif ANY(FYSETC_242_OLED_12864, K3D_242_OLED_CONTROLLER)

  // FYSETC OLED 2.42" 128 × 64 Full Graphics Controller
  // or K3D OLED 2.42" 128 × 64 Full Graphics Controller

  #define DOGM_FORCE_SOFT_SPI                                   // SW-SPI

  #if ENABLED(ALTERNATIVE_LCD)
    #define U8G_CLASS U8GLIB_SSD1306_128X64_2X                  // 4 stripes
  #else
    #define U8G_CLASS U8GLIB_SSD1309_128X64_HAL
  #endif

#elif ENABLED(ZONESTAR_12864OLED_SSD1306)

  // Zonestar SSD1306 OLED SPI LCD

  #define DOGM_FORCE_SOFT_SPI                                   // SW-SPI
  #if ENABLED(ALTERNATIVE_LCD)
    #define U8G_CLASS U8GLIB_SSD1306_128X64_2X                  // 4 stripes
  #else
    #if ENABLED(U8GLIB_SSD1306_SPI)
      #define U8G_CLASS U8GLIB_SSD1306_128X64_SW_SPI_HAL
    #else
      #define U8G_CLASS U8GLIB_SSD1306_128X64                   // 8 stripes
    #endif
  #endif

#elif ANY(MKS_12864OLED, ZONESTAR_12864OLED)

  // MKS 128x64 (SH1106) OLED I2C LCD
  // - or -
  // Zonestar SH1106 OLED SPI LCD

  #if !IS_I2C_LCD
    #define DOGM_FORCE_SOFT_SPI                                 // SW-SPI
  #endif
  #if ENABLED(ALTERNATIVE_LCD)
    #define U8G_CLASS U8GLIB_SH1106_128X64_2X                   // 4 stripes
  #else
    #if ENABLED(U8GLIB_SH1106_SPI)
      #define U8G_CLASS U8GLIB_SH1106_128X64_SW_SPI_HAL
    #else
      #define U8G_CLASS U8GLIB_SH1106_128X64                    // 8 stripes
    #endif
  #endif

#elif ENABLED(U8GLIB_SH1106_EINSTART)

  // Connected via motherboard header

  #define U8G_CLASS U8GLIB_SH1106_128X64
  #define U8G_PARAM DOGLCD_SCK, DOGLCD_MOSI, DOGLCD_CS, LCD_PINS_DC, LCD_PINS_RS

#elif ENABLED(U8GLIB_SH1106)

  // Generic SH1106 OLED I2C LCD

  #if ENABLED(ALTERNATIVE_LCD)
    #define U8G_CLASS U8GLIB_SH1106_128X64_2X_I2C_2_WIRE        // 4 stripes
  #else
    #define U8G_CLASS U8GLIB_SH1106_128X64_2X                   // 4 stripes
  #endif
  #define U8G_PARAM (U8G_I2C_OPT_NONE | U8G_I2C_OPT_FAST)       // I2C

#elif ENABLED(U8GLIB_SSD1309)

  // Generic support for SSD1309 OLED I2C LCDs

  #define U8G_CLASS TERN(LCD_DOUBLE_BUFFER, U8GLIB_SSD1309_128X64_F, U8GLIB_SSD1309_128X64)
  #define U8G_PARAM (U8G_I2C_OPT_NONE | U8G_I2C_OPT_FAST)       // I2C

#elif ENABLED(U8GLIB_SSD1306)

  // Generic SSD1306 OLED I2C LCD

  #if ENABLED(ALTERNATIVE_LCD)
    #define U8G_CLASS U8GLIB_SSD1306_128X64_2X_I2C_2_WIRE       // 4 stripes
  #else
    #define U8G_CLASS U8GLIB_SSD1306_128X64_2X                  // 4 stripes
  #endif
  #define U8G_PARAM (U8G_I2C_OPT_NONE | U8G_I2C_OPT_FAST)

#elif ENABLED(U8GLIB_SSD1322_SW_SPI)

  // SSD1322 256x64 3.12" 4bpp grayscale OLED (NHD-3.12-25664) SW SPI LCD

  #define U8G_CLASS U8GLIB_NHD31OLED_GR_SW_SPI

#elif TFT_SCALED_DOGLCD

  // Unspecified 320x240 TFT pre-initialized by built-in bootloader

  #define U8G_CLASS U8GLIB_TFT_320X240_UPSCALE_FROM_128X64
  #if HAS_FSMC_GRAPHICAL_TFT
    #define U8G_PARAM FSMC_CS_PIN, FSMC_RS_PIN
  #else
    #define U8G_PARAM -1, -1
  #endif

#else

  #if ENABLED(ALTERNATIVE_LCD)
    #define U8G_CLASS U8GLIB_DOGM128                            // 8 stripes (HW-SPI)
  #else
    #define U8G_CLASS U8GLIB_DOGM128_2X                         // 4 stripes (HW-SPI)
  #endif

#endif

// Some displays require soft SPI. Conditionals-5-post.h covers the other cases.
#if defined(DOGM_FORCE_SOFT_SPI) && !defined(FORCE_SOFT_SPI) && !defined(LCD_FORCE_SOFT_SPI)
  #define FORCE_SOFT_SPI
  #ifndef LCD_USE_SOFT_SPI
    #define LCD_USE_SOFT_SPI 1
  #endif
#endif
#undef DOGM_FORCE_SOFT_SPI

// Use HW-SPI if no other option is specified
#ifndef U8G_PARAM
  #if IS_I2C_LCD
    #define U8G_PARAM U8G_I2C_OPT_NONE                              // I2C LCD
  #elif ENABLED(LCD_USE_SOFT_SPI)
    #define U8G_PARAM DOGLCD_SCK, DOGLCD_MOSI, DOGLCD_CS, DOGLCD_A0 // SW-SPI
  #else
    #define U8G_PARAM DOGLCD_CS, DOGLCD_A0                          // HW-SPI
  #endif
#endif

// For selective rendering within a Y range
#if HAS_MARLINUI_U8G2
  #define PAGE_Y0 uint8_t(u8g.getU8g()->tile_curr_row * 8)
  #define PAGE_Y1 uint8_t(PAGE_Y0 + u8g.getU8g()->tile_buf_height * 8 - 1)
#else
  #define PAGE_Y0 (u8g.getU8g()->current_page.y0)
  #define PAGE_Y1 (u8g.getU8g()->current_page.y1)
#endif
#define PAGE_OVER(ya)         ((ya) <= PAGE_Y1) // Does the current page follow a region top?
#define PAGE_UNDER(yb)        ((yb) >= PAGE_Y0) // Does the current page precede a region bottom?
#define PAGE_CONTAINS(ya, yb) ((yb) >= PAGE_Y0 && (ya) <= PAGE_Y1) // Do two vertical regions overlap?

extern U8G_CLASS u8g;
