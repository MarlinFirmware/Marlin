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
 * Zortrax M200 / M300 (STM32F103VCT6) board pin assignments
 * Based on https://github.com/Zortrax3D/MarlinZortraxM200
 *
 * NOTE: Not yet tested on a Zortrax printer.
 */

#include "env_validate.h"

#define BOARD_INFO_NAME "Zortrax M200/M300"

//
// Limit Switches
//
#define X_MIN_PIN                           PE12
#define Y_MIN_PIN                           PC6
//#define Z_MIN_PIN                         PE15  // Z sensor
//#define Z_MAX_PIN                         PA8   // Z bottom endstop

//
// Z Probe (the nozzle touching the platform)
//
#ifndef Z_MIN_PROBE_PIN
  #define Z_MIN_PROBE_PIN                   PC7
#endif

//
// Filament Runout Sensor
//
//#define FIL_RUNOUT_PIN                    PD15

//
// Steppers
// One enable line for all drivers
//
#define X_ENABLE_PIN                        PD14
#define X_STEP_PIN                          PB3
#define X_DIR_PIN                           PD9
#define X_MS1_PIN                           PB10
#define X_MS2_PIN                           PB11
#define X_MS3_PIN                           PD8

#define Y_ENABLE_PIN                        PD14
#define Y_STEP_PIN                          PB4
#define Y_DIR_PIN                           PD13
#define Y_MS1_PIN                           PD10
#define Y_MS2_PIN                           PD11
#define Y_MS3_PIN                           PD12

#define Z_ENABLE_PIN                        PD14
#define Z_STEP_PIN                          PB7
#define Z_DIR_PIN                           PC12
#define Z_MS1_PIN                           PA15
#define Z_MS2_PIN                           PC10
#define Z_MS3_PIN                           PC11

#define E0_ENABLE_PIN                       PD14
#define E0_STEP_PIN                         PA0
#define E0_DIR_PIN                          PD0

//
// Temperature Sensors
//
#define TEMP_0_PIN                          PB1   // ADC1 channel 9
#define TEMP_BED_PIN                        PB0   // ADC1 channel 8

//
// Heaters / Fans
//
#define HEATER_0_PIN                        PC8
#define HEATER_BED_PIN                      PC9
#define FAN0_PIN                            PE13
#define FAN1_PIN                            PE14

//
// Misc. Functions
//
#define LED_PIN_R                           PD7
#define LED_PIN_G                           PB5
#define LED_PIN_B                           PD6

#ifndef RGB_LED_R_PIN
  #define RGB_LED_R_PIN                LED_PIN_R
#endif
#ifndef RGB_LED_G_PIN
  #define RGB_LED_G_PIN                LED_PIN_G
#endif
#ifndef RGB_LED_B_PIN
  #define RGB_LED_B_PIN                LED_PIN_B
#endif

//
// Serial: USART1 on the DEBUG header
// TX PA9, RX PA10
//

//
// SD Card (SPI1: SCK PA5, MISO PA6, MOSI PA7)
//
#define SD_SS_PIN                           PA4
//#define SD_DETECT_PIN                     PB2

//
// LCD / Controller
// SSD1322 256x64 grayscale OLED on the SPI2 pins, with a rotary encoder
//
#define OLED_PWR_PIN                        PE9   // Display power

#define BOARD_PREINIT() OUT_WRITE(OLED_PWR_PIN, HIGH)

#if HAS_WIRED_LCD
  #define DOGLCD_CS                         PB12
  #define DOGLCD_A0                         PB14
  #define DOGLCD_SCK                        PB13
  #define DOGLCD_MOSI                       PB15
  #define LCD_RESET_PIN                     PE10

  #define FORCE_SOFT_SPI

  #define BEEPER_PIN                        PC4

  #define BTN_ENC                           PC5
  #define BTN_EN1                           PE7
  #define BTN_EN2                           PE8
#endif
