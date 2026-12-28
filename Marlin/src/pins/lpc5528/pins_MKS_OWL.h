#pragma once

#define BOARD_INFO_NAME   "MKS OWL"
#define BOARD_WEBSITE_URL "github.com/makerbase-mks/MKS OWL"

#define MKS_TEST
// MKS TEST
#if ENABLED(MKS_TEST)
  #define MKS_TEST_POWER_LOSS_PIN          P1_00  // PW_DET
  #define MKS_TEST_PS_ON_PIN               P0_23  // PW_OFF
#endif

//
// Servos
//
#define SERVO0_PIN                         P0_10  // Enable BLTOUCH

//
// EEPROM
//
#if NO_EEPROM_SELECTED
  #define I2C_EEPROM                              // AT24C32 on I2C
#endif

#if ENABLED(I2C_EEPROM)
  #define USE_SHARED_EEPROM
  #define MARLIN_EEPROM_SIZE 0x1000 // 4KB
  #define I2C_SCL_PIN                      P1_27
  #define I2C_SDA_PIN                      P1_26
#endif

//
// Limit Switches
// Each input is also wired to its driver socket's DIAG pin through a jumper (J14 to J18)
//
#define X_DIAG_PIN                         P0_13  // X-
#define Y_DIAG_PIN                         P0_24  // Y-
#define Z_DIAG_PIN                         P1_23  // Z-
#define E0_DIAG_PIN                        P1_17  // Z+
#define E1_DIAG_PIN                        P0_14  // E1-

#define X_STOP_PIN                    X_DIAG_PIN
#define Y_STOP_PIN                    Y_DIAG_PIN
#define Z_MIN_PIN                     Z_DIAG_PIN
#define Z_MAX_PIN                    E0_DIAG_PIN

//
// Filament Runout Sensors
//
#ifndef FIL_RUNOUT_PIN
  #define FIL_RUNOUT_PIN                   P0_27  // MT_DET1
#endif
#ifndef FIL_RUNOUT2_PIN
  #define FIL_RUNOUT2_PIN                  P0_08  // MT_DET2
#endif

//
// Steppers
//
#define X_ENABLE_PIN                       P1_20
#define X_STEP_PIN                         P1_24
#define X_DIR_PIN                          P1_13
#ifndef X_CS_PIN
  #define X_CS_PIN                         P1_04
#endif

#define Y_ENABLE_PIN                       P1_20
#define Y_STEP_PIN                         P1_11
#define Y_DIR_PIN                          P1_31
#ifndef Y_CS_PIN
  #define Y_CS_PIN                         P0_19
#endif

#define Z_ENABLE_PIN                       P0_06
#define Z_STEP_PIN                         P0_05
#define Z_DIR_PIN                          P1_16
#ifndef Z_CS_PIN
  #define Z_CS_PIN                         P0_04
#endif

#define E0_ENABLE_PIN                      P0_02
#define E0_STEP_PIN                        P1_29
#define E0_DIR_PIN                         P0_25
#ifndef E0_CS_PIN
  #define E0_CS_PIN                        P1_25
#endif

#define E1_ENABLE_PIN                      P0_02
#define E1_STEP_PIN                        P0_21
#define E1_DIR_PIN                         P0_20
#ifndef E1_CS_PIN
  #define E1_CS_PIN                        P1_28
#endif

//
// Temperature Sensors
//
#define TEMP_0_PIN                         P0_15  // TH1
#define TEMP_1_PIN                         P0_31  // TH2
#define TEMP_BED_PIN                       P1_08  // TB

//
// Heaters / Fans
//
#ifndef HEATER_0_PIN
  #define HEATER_0_PIN                     P1_07
#endif
#if HOTENDS == 1 && DISABLED(HEATERS_PARALLEL)
  #ifndef FAN1_PIN
    #define FAN1_PIN                       P1_06
  #endif
#else
  #ifndef HEATER_1_PIN
    #define HEATER_1_PIN                   P0_17
  #endif
#endif
#ifndef FAN0_PIN
  #define FAN0_PIN                         P0_01  // FAN
#endif
#if FAN0_PIN == P0_01
  #define FAN_SOFT_PWM_REQUIRED                   // P0_01 has no timer output
#endif
#ifndef HEATER_BED_PIN
  #define HEATER_BED_PIN                   P1_09
#endif

//
// Power Supply Control
//
//#define MKS_PWC
#if ENABLED(MKS_PWC)
  #if ENABLED(TFT_LVGL_UI)
    #undef PSU_CONTROL
    #undef MKS_PWC
    #define SUICIDE_PIN                    P0_23
    #define SUICIDE_PIN_STATE LOW
  #else
    #define PS_ON_PIN                      P1_00
  #endif
  //#define KILL_PIN                       P0_23
  //#define KILL_PIN_STATE HIGH
#endif

//
// Misc. Functions
//
#if HAS_TFT_LVGL_UI
  #define MT_DET_1_PIN                     P0_27
  //#define MT_DET_2_PIN                   P0_08
  #define MT_DET_PIN_STATE LOW
#endif

//
// Removable media
//
// There is no SD socket on this board. Media is the high-speed USB host port
// (J25, "U-DISK"), so enable USB_FLASH_DRIVE_SUPPORT with USE_OTG_USB_HOST.
// A display with its own SD slot on EXP2 works with SDCARD_CONNECTION LCD.
//
#define HAS_OTG_USB_HOST_SUPPORT                // USB Flash Drive support

//
// Default pins for TMC software SPI
//
#ifndef TMC_SPI_MOSI
  #define TMC_SPI_MOSI                     P0_07
#endif
#ifndef TMC_SPI_MISO
  #define TMC_SPI_MISO                     P0_03
#endif
#ifndef TMC_SPI_SCK
  #define TMC_SPI_SCK                      P1_15
#endif

#if HAS_TMC_UART
  /**
   * TMC2208/TMC2209 stepper drivers
   *
   * Hardware serial communication ports.
   * If undefined software serial is used according to the pins below
   */
  #define X_SERIAL_TX_PIN                  P1_04
  #define Y_SERIAL_TX_PIN                  P0_19
  #define Z_SERIAL_TX_PIN                  P0_04
  #define E0_SERIAL_TX_PIN                 P1_25
  #define E1_SERIAL_TX_PIN                 P1_28
  // Reduce baud rate to improve software serial reliability
  #define TMC_BAUD_RATE                    19200
#endif // HAS_TMC_UART

/**
 *                 ------                                          ------
 * (BEEPER) P1_12 | 1  2 | P1_14 (BTN_ENC)    (HS_SPI_MISO) P1_03 | 1  2 | P1_02 (HS_SPI_SCK)
 * (LCD_EN) P0_18 | 3  4 | P0_09 (LCD_RS)         (BTN_EN1) P1_10 | 3  4 | P1_01 (HS_SPI_CS)
 * (LCD_D4) P1_30 | 5  6   P1_18 (LCD_D5)         (BTN_EN2) P1_22 | 5  6   P0_26 (HS_SPI_MOSI)
 * (LCD_D6) P0_00 | 7  8 | P1_21 (LCD_D7)         (SPI1_RS) P1_05 | 7  8 | RESET
 *           GND  | 9 10 | 5V                                 GND | 9 10 | 3.3V
 *                 ------                                          ------
 *                  EXP1                                            EXP2
 */
#define EXP1_01_PIN                        P1_12
#define EXP1_02_PIN                        P1_14
#define EXP1_03_PIN                        P0_18
#define EXP1_04_PIN                        P0_09
#define EXP1_05_PIN                        P1_30
#define EXP1_06_PIN                        P1_18
#define EXP1_07_PIN                        P0_00
#define EXP1_08_PIN                        P1_21

#define EXP2_01_PIN                        P1_03
#define EXP2_02_PIN                        P1_02
#define EXP2_03_PIN                        P1_10
#define EXP2_04_PIN                        P1_01
#define EXP2_05_PIN                        P1_22
#define EXP2_06_PIN                        P0_26
#define EXP2_07_PIN                        P1_05
#define EXP2_08_PIN                        -1

//
// LCD / Controller
//
#if ANY(TFT_COLOR_UI, TFT_LVGL_UI, TFT_CLASSIC_UI)
  #define TFT_CS_PIN                 EXP1_07_PIN  // LCD_D6
  #define TFT_A0_PIN                 EXP1_08_PIN  // LCD_D7
  #define TFT_DC_PIN                 EXP1_08_PIN  // LCD_D7
  #define TFT_MISO_PIN               EXP2_01_PIN  // LCD MISO
  #define TFT_MOSI_PIN               EXP2_06_PIN  // LCD MOSI
  #define TFT_SCK_PIN                EXP2_02_PIN  // LCD SCK
  #define TFT_BACKLIGHT_PIN          EXP1_03_PIN  // LCD_EN
  #define TFT_RESET_PIN              EXP1_04_PIN  // LCD_RS

  #define LCD_USE_DMA_SPI
  #define TOUCH_CS_PIN               EXP1_05_PIN  // LCD_D4
  #define TOUCH_MISO_PIN             EXP2_01_PIN
  #define TOUCH_MOSI_PIN             EXP2_06_PIN
  #define TOUCH_SCK_PIN              EXP2_02_PIN

  #ifndef TFT_WIDTH
    #define TFT_WIDTH 480
  #endif
  #ifndef TFT_HEIGHT
    #define TFT_HEIGHT 320
  #endif

  #define TOUCH_BUTTONS_HW_SPI
  #define TOUCH_BUTTONS_HW_SPI_DEVICE          1  // High-speed SPI (Flexcomm 8)

  #define BEEPER_PIN                 EXP1_01_PIN
  #define BTN_ENC                    EXP1_02_PIN
  #define BTN_EN1                    EXP2_03_PIN
  #define BTN_EN2                    EXP2_05_PIN

  #ifndef TOUCH_CALIBRATION_X
    #define TOUCH_CALIBRATION_X           -17253
  #endif
  #ifndef TOUCH_CALIBRATION_Y
    #define TOUCH_CALIBRATION_Y            11579
  #endif
  #ifndef TOUCH_OFFSET_X
    #define TOUCH_OFFSET_X                   514
  #endif
  #ifndef TOUCH_OFFSET_Y
    #define TOUCH_OFFSET_Y                   -24
  #endif
  #ifndef TOUCH_ORIENTATION
    #define TOUCH_ORIENTATION    TOUCH_LANDSCAPE
  #endif

#elif HAS_WIRED_LCD

  /**
   * EXP1/EXP2 use the standard Marlin 2x5 layout (verified against the
   * MKS OWL V1.0_002 schematic), so the usual display pinouts apply.
   * The individual variants below are untested on hardware.
   */
  #define BEEPER_PIN                 EXP1_01_PIN
  #define BTN_ENC                    EXP1_02_PIN

  #if ENABLED(CR10_STOCKDISPLAY)                  // Plugs into EXP1 only

    #define BTN_EN1                  EXP1_03_PIN
    #define BTN_EN2                  EXP1_05_PIN

    #define LCD_PINS_RS              EXP1_07_PIN
    #define LCD_PINS_EN              EXP1_08_PIN
    #define LCD_PINS_D4              EXP1_06_PIN

  #else

    #define BTN_EN1                  EXP2_03_PIN
    #define BTN_EN2                  EXP2_05_PIN

    #define LCD_PINS_RS              EXP1_04_PIN
    #define LCD_PINS_EN              EXP1_03_PIN
    #define LCD_PINS_D4              EXP1_05_PIN

    #define LCD_SDSS_PIN             EXP2_04_PIN  // SD slot on the display
    #define SD_SCK_PIN               EXP2_02_PIN  // High-speed SPI (Flexcomm 8)
    #define SD_MISO_PIN              EXP2_01_PIN
    #define SD_MOSI_PIN              EXP2_06_PIN
    #define SD_DETECT_PIN            EXP2_07_PIN

    #if ANY(MKS_MINI_12864, ENDER2_STOCKDISPLAY)  // MKS MINI12864 V1/V2, as wired on other MKS boards

      #define DOGLCD_CS              EXP1_06_PIN
      #define DOGLCD_A0              EXP1_07_PIN
      #define DOGLCD_SCK             EXP2_02_PIN
      #define DOGLCD_MOSI            EXP2_06_PIN
      #define LCD_RESET_PIN                -1
      #define LCD_BACKLIGHT_PIN            -1

    #elif ENABLED(FYSETC_MINI_12864_2_1)          // Also MKS MINI12864 V3, BTT/BEEZ MINI 12864

      #define DOGLCD_CS              EXP1_03_PIN
      #define DOGLCD_A0              EXP1_04_PIN
      #define LCD_RESET_PIN          EXP1_05_PIN  // Must be high or open for the LCD to run
      #define NEOPIXEL_PIN           EXP1_06_PIN
      #define LCD_BACKLIGHT_PIN            -1

    #endif

    #if IS_ULTIPANEL
      #define LCD_PINS_D5            EXP1_06_PIN
      #define LCD_PINS_D6            EXP1_07_PIN
      #define LCD_PINS_D7            EXP1_08_PIN
      #if ENABLED(REPRAP_DISCOUNT_FULL_GRAPHIC_SMART_CONTROLLER)
        #define BTN_ENC_EN           LCD_PINS_D7  // Detect the presence of the encoder
      #endif
    #endif

  #endif

  #ifndef BOARD_ST7920_DELAY_1
    #define BOARD_ST7920_DELAY_1             200
    #define BOARD_ST7920_DELAY_2             400
    #define BOARD_ST7920_DELAY_3             600
  #endif

#endif // HAS_WIRED_LCD

//
// NeoPixel header (5V, G, P0_16)
//
#ifndef NEOPIXEL_PIN
  #define NEOPIXEL_PIN                     P0_16
#endif

//
// SPI Flash
//
#define SPI_FLASH
#if ENABLED(SPI_FLASH)
  #define SPI_FLASH_SIZE                0x800000  // 8MB (W25Q64JV)
  #define SPI_FLASH_CS_PIN                 P1_19
  #define SPI_FLASH_MOSI_PIN               P0_29
  #define SPI_FLASH_MISO_PIN               P0_30
  #define SPI_FLASH_SCK_PIN                P0_28
#endif
