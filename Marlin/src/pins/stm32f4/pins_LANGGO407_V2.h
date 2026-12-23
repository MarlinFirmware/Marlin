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

/**
 * Langgo407 V2 (F4Z_MC, before ver3.0) - STM32F407ZE
 * Mingda Magician X2 series (before ver3.0)
 *
 * See pins_LANGGO407_V3.h for the ver3.0 changes to the probe pins.
 */

#ifndef BOARD_INFO_NAME
  #define BOARD_INFO_NAME "F4Z_MC"
#endif

//
// Servos
//
// BLTouch is only known to work on ver3.0 and later
//
//#define SERVO1_PIN                        PC7   // (unused)

// The Hall plate probe is enabled (and zeroed) by PD6 before ver3.0
#if ENABLED(PROBE_ENABLE_DISABLE) && !defined(PROBE_ENABLE_PIN)
  #define PROBE_ENABLE_PIN                  PD6
#endif

//
// Z Probe
//
#ifndef Z_MIN_PROBE_PIN
  #define Z_MIN_PROBE_PIN                   PD3   // Before ver3.0
#endif

//
// Limit Switches
//
#define X_STOP_PIN                          PF14
#define Y_STOP_PIN                          PF13
#define Z_STOP_PIN                          PF11

//#define LED_RED_PIN                       PG9   // (unused)
#define RB_LED_PIN                          PD7   // (unused) Red-Blue LED, or a WS2812 (NEOPIXEL_PIN) on the same pin

#define CAP_TOUCH_PIN                       PA0   // (unused)

//
// Steppers
//
#define X_ENABLE_PIN                        PE4
#define X_STEP_PIN                          PE3
#define X_DIR_PIN                           PE2

#define Y_ENABLE_PIN                        PF0
#define Y_STEP_PIN                          PC13
#define Y_DIR_PIN                           PE6

#define Z_ENABLE_PIN                        PF4
#define Z_STEP_PIN                          PF3
#define Z_DIR_PIN                           PF2

#define Z2_ENABLE_PIN                       PC2
#define Z2_STEP_PIN                         PC1
#define Z2_DIR_PIN                          PC0

#define E0_ENABLE_PIN                       PE0
#define E0_STEP_PIN                         PB7
#define E0_DIR_PIN                          PB6

#define E1_ENABLE_PIN                       PC5
#define E1_STEP_PIN                         PC4
#define E1_DIR_PIN                          PA1

#if HAS_TMC_UART
  //
  // TMC220x stepper drivers
  //
  #define X_SERIAL_TX_PIN                   PE5
  #define Y_SERIAL_TX_PIN                   PF1
  #define Z_SERIAL_TX_PIN                   PF9   // Should be PF10, but the vendor table has PF9 and PF10 swapped
  #define Z2_SERIAL_TX_PIN                  PC3
  #define E0_SERIAL_TX_PIN                  PE1
  #define E1_SERIAL_TX_PIN                  PB0
#endif

//
// Filament Runout Sensor
//
#ifndef FIL_RUNOUT_PIN
  #define FIL_RUNOUT_PIN                    PG10
#endif

//
// Power Supply Control
//
#ifndef PS_ON_PIN
  #define PS_ON_PIN                         PG8
#endif

//
// Temperature Sensors
//
#define TEMP_0_PIN                          PF5   // T0
#define TEMP_1_PIN                          PB1   // T1
#define TEMP_BED_PIN                        PF6   // TB

//
// Heaters / Fans
//
#define HEATER_0_PIN                        PD11
#define HEATER_1_PIN                        PC7
#define HEATER_BED_PIN                      PD13

#define FAN0_PIN                            PB9
//#define FAN1_PIN                          PB8

//
// USB connect control
//
#define USB_CONNECT_PIN                     PG11

#define SD_DETECT_PIN                       PA8
#define BEEPER_PIN                          PB12
#define LED_PIN                             PB2

#define NEOPIXEL_PIN                        PD7   // WS2812 LED on boards that have one

//
// Camera shutter (M240)
//
#define PHOTOGRAPH_PIN                      PB13

//
// FSMC TFT
//
// If the screen stays white, disable 'LCD_RESET_PIN' to let the bootloader init the screen.
//
#define LCD_BACKLIGHT_PIN                   PG1
#define FSMC_CS_PIN                         PG12  // FSMC_NE1
#define FSMC_RS_PIN                         PF12  // A23 Register. Only one address needed

#if NEED_TOUCH_PINS
  #define TOUCH_CS_PIN                      PG0
  #define TOUCH_SCK_PIN                     PA5
  #define TOUCH_MOSI_PIN                    PA7
  #define TOUCH_MISO_PIN                    PA6
  #define TOUCH_INT_PIN                     PF15  // PenIRQ coming from XPT2046
#endif

//
// OCP
//
#define MOTORS_OCP_PIN                      PF7   // (unused)
#define BED_OCP_PIN                         PF8   // (unused)
#define HOTEND_OCP_PIN                      PF10  // (unused) Should be PF9, but the vendor table has PF9 and PF10 swapped
#define SHUTDOWN_HOTEND_PIN                 PD12  // (unused)
#define SHUTDOWN_BED_PIN                    PG7   // (unused)

//
// Onboard SD support
//
#define SDIO_D0_PIN                         PC8
#define SDIO_D1_PIN                         PC9
#define SDIO_D2_PIN                         PC10
#define SDIO_D3_PIN                         PC11
#define SDIO_CK_PIN                         PC12
#define SDIO_CMD_PIN                        PD2

#define SD_SS_PIN                    SDIO_D3_PIN  // Soft SPI on the SDIO pins
#define SD_SCK_PIN                   SDIO_CK_PIN
#define SD_MISO_PIN                  SDIO_D0_PIN
#define SD_MOSI_PIN                 SDIO_CMD_PIN

//
// ESP WiFi module
//
#define ESP_WIFI_MODULE_RESET_PIN           PG2
#define ESP_WIFI_MODULE_ENABLE_PIN          PG3
#define ESP_WIFI_MODULE_GPIO0_PIN           PG5
#define ESP_WIFI_MODULE_GPIO2_PIN           PG4

#include "pins_LANGGO407_common.h"
