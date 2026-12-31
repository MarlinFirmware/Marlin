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
 * Langgo407 V1 (BC.DZ.PC000007) - STM32F407ZE
 * Mingda Magician X and Magician Max
 */

#define BOARD_INFO_NAME "BC.DZ.PC000007"

//
// Servos
//
#define SERVO0_PIN                          PB1
//#define SERVO1_PIN                        PC7   // (unused)

// The Hall plate probe is enabled (and zeroed) by the servo pin
#if ENABLED(PROBE_ENABLE_DISABLE) && !defined(PROBE_ENABLE_PIN)
  #define PROBE_ENABLE_PIN            SERVO0_PIN
#endif

//
// Z Probe
//
#define Z_MIN_PROBE_PIN                     PB0

//
// Limit Switches
//
#define X_STOP_PIN                          PF12
#define Y_STOP_PIN                          PF14
#define Z_STOP_PIN                          PG0

#define RB_LED_PIN                          PB9   // (unused) Red-Blue LED

//
// Steppers
//
#define X_ENABLE_PIN                        PD3
#define X_STEP_PIN                          PD2
#define X_DIR_PIN                           PC10

#define Y_ENABLE_PIN                        PC12
#define Y_STEP_PIN                          PA10
#define Y_DIR_PIN                           PA9

#define Z_ENABLE_PIN                        PC9
#define Z_STEP_PIN                          PG8
#define Z_DIR_PIN                           PG7

#define E0_ENABLE_PIN                       PD13
#define E0_STEP_PIN                         PD12
#define E0_DIR_PIN                          PD11

#define Z2_ENABLE_PIN                       PG5
#define Z2_STEP_PIN                         PG4
#define Z2_DIR_PIN                          PG3

#if HAS_TMC_UART
  //
  // TMC220x stepper drivers
  //
  #define X_SERIAL_TX_PIN                   PD6
  #define Y_SERIAL_TX_PIN                   PC11
  #define Z_SERIAL_TX_PIN                   PA8
  #define E0_SERIAL_TX_PIN                  PG2
  #define Z2_SERIAL_TX_PIN                  PG6
#endif

//
// Filament Runout Sensor
//
#ifndef FIL_RUNOUT_PIN
  #define FIL_RUNOUT_PIN                    PG1
#endif

//
// Power Supply Control
//
#ifndef PS_ON_PIN
  #define PS_ON_PIN                         PA1
#endif

//
// Temperature Sensors
//
#define TEMP_0_PIN                          PC4   // T0
#define TEMP_BED_PIN                        PC5   // TB

#ifndef TEMP_CHAMBER_PIN
  #define TEMP_CHAMBER_PIN                  PC3   // TC
#endif

//
// Heaters / Fans
//
#define HEATER_0_PIN                        PC6
#define HEATER_BED_PIN                      PC8

#define FAN0_PIN                            PC7

//
// USB connect control
//
#define USB_CONNECT_PIN                     PA15

#define SD_DETECT_PIN                       PE3
#define BEEPER_PIN                          PG11
#define LED_PIN                             PG9

#define NEOPIXEL_PIN                        PB9

//
// Misc. Functions
//
//#define KILL_PIN                          PB1

//
// FSMC TFT
//
// If the screen stays white, disable 'LCD_RESET_PIN' to let the bootloader init the screen.
//
#define LCD_BACKLIGHT_PIN                   PG10
#define FSMC_CS_PIN                         PD7   // FSMC_NE1
#define FSMC_RS_PIN                         PE2   // A23 Register. Only one address needed

#if NEED_TOUCH_PINS
  #define TOUCH_CS_PIN                      PB6
  #define TOUCH_SCK_PIN                     PB3
  #define TOUCH_MOSI_PIN                    PB5
  #define TOUCH_MISO_PIN                    PB4
  #define TOUCH_INT_PIN                     PB7   // PenIRQ coming from XPT2046
#endif

//
// Onboard SD support
//
// The card is wired to PA4-PA7, not to the SDIO peripheral pins, so only soft SPI works.
#if ENABLED(ONBOARD_SDIO)
  #error "BOARD_LANGGO407_V1 does not support ONBOARD_SDIO."
#endif
#define SD_SS_PIN                           PA4
#define SD_SCK_PIN                          PA5
#define SD_MISO_PIN                         PA6
#define SD_MOSI_PIN                         PA7

//
// ESP WiFi module
//
#define ESP_WIFI_MODULE_RESET_PIN           PE5
#define ESP_WIFI_MODULE_ENABLE_PIN          PE4
#define ESP_WIFI_MODULE_GPIO0_PIN ESP_WIFI_MODULE_ENABLE_PIN
//#define ESP_WIFI_MODULE_GPIO2_PIN         PF15

#include "pins_LANGGO407_common.h"
