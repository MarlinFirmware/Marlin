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

#include "../../inc/MarlinConfigPre.h"
#include "../tft_io/touch_calibration.h"

#if ENABLED(TFT_TOUCH_DEVICE_GT911)
  #include HAL_PATH(../.., tft/gt911.h)
  #define TOUCH_DRIVER_CLASS GT911
#elif ENABLED(TFT_TOUCH_DEVICE_XPT2046)
  #include HAL_PATH(../.., tft/xpt2046.h)
  #define TOUCH_DRIVER_CLASS XPT2046
#else
  #error "Unknown Touch Screen Type."
#endif

enum TouchControlType : uint16_t {
  NONE = 0x0000,
  CALIBRATE,
  MENU_SCREEN, MENU_ITEM,
  BACK,
  PAGE_UP, PAGE_DOWN,
  CLICK, MENU_CLICK,
  RESUME_CONTINUE,
  SLIDER,
  MENU_SLIDER,  // A slider on a menu line (data = menu line), follows the finger while held
  INCREASE, DECREASE,
  CANCEL_ITEM, CONFIRM,  // NB: not CANCEL - ESP-IDF rom/ets_sys.h has a global enum with that name
  HEATER, FAN,
  FEEDRATE, FLOWRATE,
  UBL,
  STOP,
  BUTTON,
  CALLBACK,
  GX_ACTION,    // NOVIN3DP galaxy UI action (data = action code, bit 15 = auto-repeat)
  GX_SLIDER     // NOVIN3DP galaxy UI slider (data = slider id), follows the finger while held
};

typedef struct __attribute__((__packed__)) {
  TouchControlType type;
  uint16_t x, y;
  uint16_t width, height;
  intptr_t data;
  int32_t index;
} touch_control_t;

typedef struct {
  uint16_t x, y;
  int32_t index;
} touch_event_t;

typedef void (*touch_handler_t)(touch_event_t*);

// Tall displays show the edit screen keypad together with the slider, steps and buttons.
// Controls beyond this limit are ignored, so it must cover the busiest screen.
#if ENABLED(NOVIN3DP_GALAXY_UI)
  #define MAX_CONTROLS             52   // G-code keyboard: 44 keys + 4 buttons + header
#elif TFT_HEIGHT >= 480
  #define MAX_CONTROLS             32
#else
  #define MAX_CONTROLS             16
#endif
#define MINIMUM_HOLD_TIME          15   // Debounce delay for ignoring short accidental touch
#define TOUCH_REPEAT_PRE_DELAY   1000   // 1s Wait before a held control starts repeating
#define TOUCH_REPEAT_DELAY        250   // 1/4s Interval between repeats once repeating starts
#define MIN_REPEAT_DELAY           25   // Smallest permitted repeat delay for controls that speed up the longer they are held
#define FAST_REPEAT_DECREMENT       5   // Repeat delay may decrease for a control as it is held
#define UBL_REPEAT_DELAY          125   // Repeat delay for a held control
#define FREE_MOVE_RANGE            32   // Area around a control allowed before aborting a held control


class Touch {
  private:
    static TOUCH_DRIVER_CLASS io;
    static int16_t x, y;
    static bool enabled;

    static touch_control_t controls[MAX_CONTROLS];
    static touch_control_t *current_control;
    static uint16_t controls_count;

    static millis_t next_touch_ms, repeat_delay;   // next_touch_ms is the last-run stamp, not an interval
    static MTimeout24 hold_timer, nada_timer;
    static bool repeat_started;   // Pre-repeat delay elapsed, now repeating at the shorter interval
    static TouchControlType touch_control_type;

    static bool get_point(int16_t * const x, int16_t * const y);

    // Touch first detected in a control
    static void touch(touch_control_t * const control);

    // Set the control as "held" until the touch is released
    static void hold(touch_control_t * const control, const millis_t delay=0, const bool accelerate=false);

  public:
    static touch_event_t touch_event;
    static void init();
    static void reset() { controls_count = 0; nada_timer.cancel(); current_control = nullptr; }
    static void clear() { controls_count = 0; }
    static void idle();
    static bool is_clicked() {
      if (touch_control_type == CLICK) {
        touch_control_type = NONE;
        return true;
      }
      return false;
    }
    static void disable() { enabled = false; }
    static void enable() { enabled = true; }
    #if HAS_DISPLAY_SLEEP
      static MTimeout24 sleep_timer, wake_lockout;
      static bool sleeping;
      static bool isSleeping() { return sleeping; }
      static void sleepTimeout();
      static void wakeUp();
    #endif
    static void add_control(TouchControlType type, uint16_t x, uint16_t y, uint16_t width, uint16_t height, intptr_t data=0, int32_t index=0);
    static void add_control(TouchControlType type, uint16_t x, uint16_t y, uint16_t width, uint16_t height, void (*handler)()) {
      add_control(type, x, y, width, height, intptr_t(handler));
    }

    #if defined(__PLAT_NATIVE_SIM__) && HAS_SPI_TFT
      #define HAS_SIM_TOUCH_RECTS 1
      static void sim_touch_rects();
    #endif
};

extern Touch touch;
