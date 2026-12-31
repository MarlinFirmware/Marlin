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

//
// Voxelab FFP0234 Aquila X1 Main Board V1.0.0 (HC32F460)
// As used in the Aquila C2 H32. Factory pin assignments are from
// Voxelab's HC32-specific pins_CREALITY_V427.h, not the Creality PCB.
// LCD and host serial tested; other peripherals require hardware validation.
//
#include "env_validate.h"

#if HAS_MULTI_HOTEND || E_STEPPERS > 1
  #error "FFP0234 supports one hotend and E-stepper."
#endif

#define BOARD_INFO_NAME                      "Voxelab FFP0234 V1.0.0"
#ifndef DEFAULT_MACHINE_NAME
  #define DEFAULT_MACHINE_NAME               "Aquila C2"
#endif

//
// Onboard crystal oscillator (factory XTAL_VALUE: 8 MHz)
//
#ifndef BOARD_XTAL_FREQUENCY
  #define BOARD_XTAL_FREQUENCY               8000000
#endif

//
// Release JTAG pins but keep SWD enabled
// PA15 (USART2 RX), PB3 (E0_DIR), PB4 (E0_STEP)
//
#define DISABLE_JTAG

//
// EEPROM
//
#if NO_EEPROM_SELECTED
  #define IIC_BL24CXX_EEPROM
#endif
#if ENABLED(IIC_BL24CXX_EEPROM)
  #define IIC_EEPROM_SDA                    PA11
  #define IIC_EEPROM_SCL                    PA12
  #define MARLIN_EEPROM_SIZE                 0x800U
#endif

//
// Limit Switches
//
#define X_STOP_PIN                          PA6
#define Y_STOP_PIN                          PA7
#define Z_STOP_PIN                          PC4

//
// Steppers
//
#define X_STEP_PIN                          PC2
#define X_DIR_PIN                           PB9
#define X_ENABLE_PIN                        PC3

#define Y_STEP_PIN                          PB8
#define Y_DIR_PIN                           PB7
#define Y_ENABLE_PIN                X_ENABLE_PIN

#define Z_STEP_PIN                          PB6
#define Z_DIR_PIN                           PB5
#define Z_ENABLE_PIN                X_ENABLE_PIN

#define E0_STEP_PIN                         PB4
#define E0_DIR_PIN                          PB3
#define E0_ENABLE_PIN               X_ENABLE_PIN

//
// Temperature Sensors
//
#define TEMP_0_PIN                          PA5
#define TEMP_BED_PIN                        PA4

//
// Heaters / Fans
//
#define HEATER_0_PIN                        PA1
#define HEATER_BED_PIN                      PA0
#define FAN0_PIN                            PA2
#define FAN_SOFT_PWM

//
// SD Card / SDIO
//
#define SD_DETECT_PIN                       PA10
#define SDCARD_CONNECTION                    ONBOARD
#define ONBOARD_SDIO
#define BOARD_NO_HOST_DRIVE
#define BOARD_SDIO_D0                        PC8
#define BOARD_SDIO_D1                        PC9
#define BOARD_SDIO_D2                        PC10
#define BOARD_SDIO_D3                        PC11
#define BOARD_SDIO_CLK                       PC12
#define BOARD_SDIO_CMD                       PD2
#define BOARD_SDIO_DET                       PA10

//
// USART Pins
//
// USART1 (factory assignment; connector not verified)
#define BOARD_USART1_TX_PIN                  PC0
#define BOARD_USART1_RX_PIN                  PC1

// Host serial (CH340G)
#define BOARD_USART2_TX_PIN                  PA9
#define BOARD_USART2_RX_PIN                  PA15

//
// LCD / Controller
//

/**
 * Single 10-pin LCD connector (EXP3) with the Creality-style layout.
 * Pin 4 is not traced.
 *
 *        ------
 *  PB0  | 1  2 | PB1
 *  PC6  | 3  4 | --
 *  PB14   5  6 | PB13
 *  PB12 | 7  8 | PB15
 *  GND  | 9 10 | 5V
 *        ------
 *         EXP3
 */
#define EXP3_01_PIN                         PB0
#define EXP3_02_PIN                         PB1
#define EXP3_03_PIN                         PC6
#define EXP3_05_PIN                         PB14
#define EXP3_06_PIN                         PB13
#define EXP3_07_PIN                         PB12
#define EXP3_08_PIN                         PB15

#if ENABLED(CR10_STOCKDISPLAY)
  #define BEEPER_PIN                 EXP3_01_PIN
  #define BTN_ENC                    EXP3_02_PIN
  #define BTN_EN1                    EXP3_03_PIN
  #define BTN_EN2                    EXP3_05_PIN
  #define LCD_PINS_RS                EXP3_07_PIN
  #define LCD_PINS_EN                EXP3_08_PIN
  #define LCD_PINS_D4                EXP3_06_PIN

  // The factory firmware inverts CS, SID and SCLK.
  #define HC32_INVERTED_GPIO_PINS            { LCD_PINS_RS, LCD_PINS_EN, LCD_PINS_D4 }
#endif

// Do not assign factory optional servo/probe/runout defaults:
// PB1 conflicts with BTN_ENC, PB0 with BEEPER_PIN, PA4 with TEMP_BED_PIN.
// Any optional peripheral needs separately verified wiring.
