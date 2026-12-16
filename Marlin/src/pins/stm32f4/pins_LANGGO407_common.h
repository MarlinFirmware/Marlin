/**
 * Marlin 3D Printer Firmware
 * Copyright (c) 2025 MarlinFirmware [https://github.com/MarlinFirmware/Marlin]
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

//
// Langgo407 (STM32F407ZE) common pins
// Shared by the boards used in the Mingda Magician X2 series
//

#include "env_validate.h"

#if HOTENDS > 2 || E_STEPPERS > 2
  #error "Langgo407 boards support up to 2 hotends / E-steppers."
#endif

//#define I2C_EEPROM
#define W25QXX_SPI_EEPROM

#define STEP_TIMER_NUM                      5     // Stepper Timer Index
#define TEMP_TIMER_NUM                      14    // Temperature Timer Index

#define USB_CONNECT_INVERTING               false

#if HAS_TMC_UART
  // Reduce baud rate to improve software serial reliability
  #ifndef TMC_BAUD_RATE
    #define TMC_BAUD_RATE                   19200
  #endif
#endif

//
// FSMC TFT
//
#define TFT_CS_PIN                   FSMC_CS_PIN
#define TFT_RS_PIN                   FSMC_RS_PIN
#define TFT_BACKLIGHT_PIN      LCD_BACKLIGHT_PIN

#define LCD_USE_DMA_FSMC                          // Use DMA transfers to send data to the TFT
#define FSMC_DMA_DEV                        DMA1  // (unused)
#define FSMC_DMA_CHANNEL                 DMA_CH4  // (unused) Fixme in F4

#define DOGLCD_MOSI                         -1    // Prevent auto-define by Conditionals_post.h
#define DOGLCD_SCK                          -1

//
// Onboard SD support
//
#ifndef SDCARD_CONNECTION
  #define SDCARD_CONNECTION              ONBOARD
#endif
#if SD_CONNECTION_IS(ONBOARD)
  //#define ONBOARD_SDIO                          // Use SDIO for onboard SD
  #if DISABLED(ONBOARD_SDIO)
    #define SOFTWARE_SPI                          // Use soft SPI for onboard SD
    #define SD_SS_PIN                SDIO_D3_PIN
    #define SD_SCK_PIN               SDIO_CK_PIN
    #define SD_MISO_PIN              SDIO_D0_PIN
    #define SD_MOSI_PIN             SDIO_CMD_PIN
  #endif
#endif

//
// ESP WiFi module
//
#define ESP_WIFI_MODULE_COM                    6  // Must also set either SERIAL_PORT or SERIAL_PORT_2 to this
#define ESP_WIFI_MODULE_BAUDRATE        BAUDRATE  // Must use same BAUDRATE as SERIAL_PORT & SERIAL_PORT_2
