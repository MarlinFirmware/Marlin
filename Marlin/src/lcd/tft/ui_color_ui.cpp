/**
 * Marlin 3D Printer Firmware
 * Copyright (c) 2023 MarlinFirmware [https://github.com/MarlinFirmware/Marlin]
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

#include "../../inc/MarlinConfigPre.h"

// The NOVIN3DP galaxy UI (lcd/tft/galaxy) replaces this file's screens
#if ENABLED(TFT_COLOR_UI) && DISABLED(NOVIN3DP_GALAXY_UI)

#include "ui_common.h"

#include "../marlinui.h"
#include "../menu/menu.h"
#include "../../libs/numtostr.h"

#include "../../sd/cardreader.h"
#include "../../module/temperature.h"
#include "../../module/printcounter.h"
#include "../../module/planner.h"
#include "../../module/motion.h"

#if HAS_CUTTER
  #include "../../feature/spindle_laser.h"
#endif

#if ENABLED(CASE_LIGHT_STATUS_BUTTON)
  #include "../../feature/caselight.h"
#endif

#if DISABLED(LCD_PROGRESS_BAR) && ALL(FILAMENT_LCD_DISPLAY, HAS_MEDIA)
  #include "../../feature/filwidth.h"
  #include "../../gcode/parser.h"
#endif

#if ENABLED(AUTO_BED_LEVELING_UBL)
  #include "../../feature/bedlevel/bedlevel.h"
#endif

// Edit screen button metrics (overridable by the UI layout header)
#ifndef EDIT_BTN_WIDTH
  #define EDIT_BTN_WIDTH  48
  #define EDIT_BTN_HEIGHT 36
  #define EDIT_X_MARGIN   15
  #define EDIT_Y_MARGIN   11
#endif
#define BTN_WIDTH  EDIT_BTN_WIDTH
#define BTN_HEIGHT EDIT_BTN_HEIGHT
#define X_MARGIN   EDIT_X_MARGIN
#define Y_MARGIN   EDIT_Y_MARGIN

void MarlinUI::tft_idle() {
  #if ENABLED(TOUCH_SCREEN)
    if (TERN0(HAS_DISPLAY_SLEEP, lcd_sleep_task())) return;
    if (draw_menu_navigation) {
      add_control(NAVIGATION_PAGE_UP_X, NAVIGATION_PAGE_UP_Y, PAGE_UP, imgPageUp, menuTopIndex > 0);
      add_control(NAVIGATION_PAGE_DOWN_X, NAVIGATION_PAGE_DOWN_Y, PAGE_DOWN, imgPageDown, menuTopIndex + LCD_HEIGHT < screen_items);
      add_control(NAVIGATION_BACK_X, NAVIGATION_BACK_Y, BACK, imgBack);
      draw_menu_navigation = false;
    }
  #endif

  tft.queue.async();

  #if ENABLED(TOUCH_SCREEN)
    if (tft.queue.is_empty()) {         // Touch driver is not DMA-aware, so only check for touch controls after screen drawing is completed
      TERN_(HAS_SIM_TOUCH_RECTS, touch.sim_touch_rects()); // Last stage of drawing: the touch rects overlay
      touch.idle();
    }
  #endif
}

#if ENABLED(SHOW_BOOTSCREEN)

  void MarlinUI::show_bootscreen() {
    #if ENABLED(SHOW_CUSTOM_BOOTSCREEN)
      tft.queue.reset();
      tft.canvas(CUSTOM_BOOTSCREEN_X, CUSTOM_BOOTSCREEN_Y, CUSTOM_BOOTSCREEN_WIDTH, CUSTOM_BOOTSCREEN_HEIGHT);
      tft.set_background(COLOR_BACKGROUND);
      tft.add_image(0, 0, imgCustomBoot);
      tft.queue.sync();
      #ifndef CUSTOM_BOOTSCREEN_TIMEOUT
        #define CUSTOM_BOOTSCREEN_TIMEOUT 2500
      #endif
      #if CUSTOM_BOOTSCREEN_TIMEOUT
        safe_delay(CUSTOM_BOOTSCREEN_TIMEOUT);
      #endif
    #endif

    tft.queue.reset();

    tft.canvas(0, 0, TFT_WIDTH, TFT_HEIGHT);
    tft.set_background(COLOR_BACKGROUND);
    tft.add_image(BOOTSCREEN_LOGO_X, BOOTSCREEN_LOGO_Y, imgBootScreen);
    #ifdef WEBSITE_URL
      tft_string.set(WEBSITE_URL);
      tft.add_text(tft_string.center(TFT_WIDTH), BOOTSCREEN_SITE_URL_Y, COLOR_WEBSITE_URL, tft_string);
    #endif

    tft.queue.sync();
  }

  void MarlinUI::bootscreen_completion(const millis_t sofar) {
    if ((BOOTSCREEN_TIMEOUT) > sofar) safe_delay((BOOTSCREEN_TIMEOUT) - sofar);
    clear_for_drawing();
  }

#endif // SHOW_BOOTSCREEN

void MarlinUI::draw_kill_screen() {
  tft.queue.reset();
  tft.fill(0, 0, TFT_WIDTH, TFT_HEIGHT, COLOR_KILL_SCREEN_BG);

  text_line(KILL_SCREEN_STATUS_Y, COLOR_KILL_SCREEN_BG);
  tft_string.set(status_message);
  tft_string.trim();
  tft.add_text(tft_string.center(TFT_WIDTH), 0, COLOR_MENU_TEXT, tft_string);

  text_line(KILL_SCREEN_HALTED_Y, COLOR_KILL_SCREEN_BG);
  tft_string.set(GET_TEXT(MSG_HALTED));
  tft_string.trim();
  tft.add_text(tft_string.center(TFT_WIDTH), 0, COLOR_MENU_TEXT, tft_string);

  text_line(KILL_SCREEN_RESET_Y, COLOR_KILL_SCREEN_BG);
  tft_string.set(GET_TEXT(MSG_PLEASE_RESET));
  tft_string.trim();
  tft.add_text(tft_string.center(TFT_WIDTH), 0, COLOR_MENU_TEXT, tft_string);

  tft.queue.sync();
}

void draw_heater_status(uint16_t x, uint16_t y, const int8_t heater) {
  MarlinImage image = imgHotEnd;
  celsius_t currentTemperature, targetTemperature;

  if (heater >= 0) { // HotEnd
    #if HAS_EXTRUDERS
      currentTemperature = thermalManager.wholeDegHotend(heater);
      targetTemperature = thermalManager.degTargetHotend(heater);
    #else
      return;
    #endif
  }
  #if HAS_HEATED_BED
    else if (heater == H_BED) {
      currentTemperature = thermalManager.wholeDegBed();
      targetTemperature = thermalManager.degTargetBed();
    }
  #endif
  #if HAS_TEMP_CHAMBER
    else if (heater == H_CHAMBER) {
      currentTemperature = thermalManager.wholeDegChamber();
      #if HAS_HEATED_CHAMBER
        targetTemperature = thermalManager.degTargetChamber();
      #else
        targetTemperature = ABSOLUTE_ZERO;
      #endif
    }
  #endif
  #if HAS_TEMP_COOLER
    else if (heater == H_COOLER) {
      currentTemperature = thermalManager.wholeDegCooler();
      targetTemperature = TERN(HAS_COOLER, thermalManager.degTargetCooler(), ABSOLUTE_ZERO);
    }
  #endif
  else return;

  TERN_(TOUCH_SCREEN, if (targetTemperature >= 0) touch.add_control(HEATER, x, y, TEMP_FAN_CONTROL_W, TEMP_FAN_CONTROL_H, heater));
  tft.canvas(x, y, TEMP_FAN_CONTROL_W, TEMP_FAN_CONTROL_H);
  tft.set_background(COLOR_BACKGROUND);

  uint16_t color = currentTemperature < 0 ? COLOR_INACTIVE : COLOR_COLD;

  if (heater >= 0) { // HotEnd
    if (currentTemperature >= 50) color = COLOR_HOTEND;
  }
  #if HAS_HEATED_BED
    else if (heater == H_BED) {
      if (currentTemperature >= 50) color = COLOR_HEATED_BED;
      image = targetTemperature > 0 ? imgBedHeated : imgBed;
    }
  #endif
  #if HAS_TEMP_CHAMBER
    else if (heater == H_CHAMBER) {
      if (currentTemperature >= 50) color = COLOR_CHAMBER;
      image = targetTemperature > 0 ? imgChamberHeated : imgChamber;
    }
  #endif
  #if HAS_TEMP_COOLER
    else if (heater == H_COOLER) {
      if (currentTemperature <= 26) color = COLOR_COLD;
      if (currentTemperature > 26) color = COLOR_RED;
      image = targetTemperature > 26 ? imgCoolerHot : imgCooler;
    }
  #endif

  tft.add_image(TEMP_ICON_X, TEMP_ICON_Y, image, color);

  tft_string.set(i16tostr3rj(currentTemperature));
  tft_string.add(LCD_STR_DEGREE);
  tft_string.trim();
  tft.add_text(TEMP_CURRENT_TEXT_X, TEMP_CURRENT_TEXT_Y, color, tft_string);

  if (targetTemperature >= 0) {
    tft_string.set(i16tostr3rj(targetTemperature));
    tft_string.add(LCD_STR_DEGREE);
    tft_string.trim();
    tft.add_text(TEMP_TARGET_TEXT_X, TEMP_TARGET_TEXT_Y, color, tft_string);
  }
}

#if HAS_FAN

  void draw_fan_status(uint16_t x, uint16_t y, const bool blink) {
    TERN_(TOUCH_SCREEN, touch.add_control(FAN, x, y, TEMP_FAN_CONTROL_W, TEMP_FAN_CONTROL_H));
    tft.canvas(x, y, TEMP_FAN_CONTROL_W, TEMP_FAN_CONTROL_H);
    tft.set_background(COLOR_BACKGROUND);

    uint8_t fanSpeed = fans[0].speed;
    MarlinImage image;

    if (fanSpeed >= 127)
      image = blink ? imgFanFast1 : imgFanFast0;
    else if (fanSpeed > 0)
      image = blink ? imgFanSlow1 : imgFanSlow0;
    else
      image = imgFanIdle;

    tft.add_image(FAN_ICON_X, FAN_ICON_Y, image, COLOR_FAN);

    tft_string.set(ui8tostr4pctrj(fans[0].speed));
    tft_string.trim();
    tft.add_text(FAN_TEXT_X, FAN_TEXT_Y, COLOR_FAN, tft_string);
  }

#endif // HAS_FAN

#if HAS_CUTTER

  void draw_cutter_status(uint16_t x, uint16_t y) {
    tft.canvas(x, y, TEMP_FAN_CONTROL_W, TEMP_FAN_CONTROL_H);
    tft.set_background(COLOR_BACKGROUND);

    tft.add_image(CUTTER_ICON_X, CUTTER_ICON_Y, cutter.enabled() ? imgCutterOn : imgCutter, COLOR_CUTTER);

    if (cutter.isReadyForUI) {
      #if CUTTER_UNIT_IS(RPM)
        tft_string.set(ftostr61rj(float(cutter.unitPower) / 1000));
        tft_string.add('K');
      #else
        tft_string.set(cutter_power2str(cutter.unitPower));
      #endif
    }
    else
      tft_string.set("---");

    tft_string.trim();
    tft.add_text(tft_string.center(TEMP_FAN_CONTROL_W), CUTTER_VALUE_Y, COLOR_CUTTER, tft_string);
  }

#endif // HAS_CUTTER

#if ENABLED(CASE_LIGHT_STATUS_BUTTON)

  static void toggle_case_light_status() {
    caselight.on = !caselight.on;
    caselight.update_enabled(); // Preserves/restores PWM brightness; plain on/off without brightness
    ui.refresh();
  }

  void draw_case_light_status(uint16_t x, uint16_t y) {
    // A non-held BUTTON fires once; Touch::idle() then ignores the touch until release.
    touch.add_control(BUTTON, x, y, TEMP_FAN_CONTROL_W, TEMP_FAN_CONTROL_H, intptr_t(toggle_case_light_status));
    tft.canvas(x, y, TEMP_FAN_CONTROL_W, TEMP_FAN_CONTROL_H);
    tft.set_background(COLOR_BACKGROUND);

    const uint16_t color = caselight.on ? COLOR_CASE_LIGHT : COLOR_INACTIVE;
    tft.add_image(CASE_LIGHT_ICON_X, CASE_LIGHT_ICON_Y, caselight.on ? imgCaseLightOn : imgCaseLight, color);

    tft_string.set(caselight.on ? GET_TEXT(MSG_LCD_ON) : GET_TEXT(MSG_LCD_OFF));
    tft_string.trim();
    tft.add_text(tft_string.center(TEMP_FAN_CONTROL_W), CASE_LIGHT_VALUE_Y, color, tft_string);
  }

#endif // CASE_LIGHT_STATUS_BUTTON

void MarlinUI::draw_status_screen() {
  const bool blink = get_blink();
  TERN_(TOUCH_SCREEN, touch.clear());

  // Statuses of heaters and fans
  for (uint16_t i = 0; i < _MIN(ITEMS_COUNT, MAX_ITEMS); i++) {
    switch (i) {
      #if HAS_EXTRUDERS
        case ITEM_E0: draw_heater_status(ITEM_X(i), ITEM_Y, H_E0); break;
      #endif
      #if HAS_MULTI_HOTEND
        case ITEM_E1: draw_heater_status(ITEM_X(i), ITEM_Y, H_E1); break;
      #endif
      #if HOTENDS > 2
        case ITEM_E2: draw_heater_status(ITEM_X(i), ITEM_Y, H_E2); break;
      #endif
      #if HAS_HEATED_BED
        case ITEM_BED: draw_heater_status(ITEM_X(i), ITEM_Y, H_BED); break;
      #endif
      #if HAS_TEMP_CHAMBER
        case ITEM_CHAMBER: draw_heater_status(ITEM_X(i), ITEM_Y, H_CHAMBER); break;
      #endif
      #if HAS_TEMP_COOLER
        case ITEM_COOLER: draw_heater_status(ITEM_X(i), ITEM_Y, H_COOLER); break;
      #endif
      #if HAS_FAN
        case ITEM_FAN: draw_fan_status(ITEM_X(i), ITEM_Y, blink); break;
      #endif
      #if HAS_CUTTER
        case ITEM_CUTTER: draw_cutter_status(ITEM_X(i), ITEM_Y); break;
      #endif
      #if ENABLED(CASE_LIGHT_STATUS_BUTTON)
        case ITEM_CASE_LIGHT: draw_case_light_status(ITEM_X(i), ITEM_Y); break;
      #endif
    }
  }

  // Coordinates
  #if ENABLED(MOVE_AXIS_SCREEN)
    TERN_(TOUCH_SCREEN, touch.add_control(MENU_SCREEN, COORDINATES_X, COORDINATES_Y, COORDINATES_W, COORDINATES_H, intptr_t(ui.move_axis_screen)));
  #endif

  tft.canvas(COORDINATES_X, COORDINATES_Y, COORDINATES_W, COORDINATES_H);
  tft.set_background(COLOR_BACKGROUND);
  tft.add_rectangle(0, 0, COORDINATES_W, COORDINATES_H, COLOR_AXIS_HOMED);

  #if HAS_X_AXIS && defined(X_MARK_X) && defined(X_MARK_Y) && defined(X_VALUE_X) && defined(X_VALUE_Y)
    tft.add_text(X_MARK_X, X_MARK_Y, COLOR_AXIS_HOMED, "X");
    const bool nhx = motion.axis_should_home(X_AXIS);
    tft_string.set(blink && nhx ? "?" : ftostr4sign(motion.logical_x(motion.position.x)));
    #ifdef TFT_XYZ_SINGLE_ROW
      tft_string.trim();
    #endif
    tft.add_text(X_VALUE_X, X_VALUE_Y, nhx ? COLOR_AXIS_NOT_HOMED : COLOR_AXIS_HOMED, tft_string);
  #endif

  #if HAS_Y_AXIS && defined(Y_MARK_X) && defined(Y_MARK_Y) && defined(Y_VALUE_X) && defined(Y_VALUE_Y)
    tft.add_text(Y_MARK_X, Y_MARK_Y, COLOR_AXIS_HOMED, "Y");
    const bool nhy = motion.axis_should_home(Y_AXIS);
    tft_string.set(blink && nhy ? "?" : ftostr4sign(motion.logical_y(motion.position.y)));
    #ifdef TFT_XYZ_SINGLE_ROW
      tft_string.trim();
    #endif
    tft.add_text(Y_VALUE_X, Y_VALUE_Y, nhy ? COLOR_AXIS_NOT_HOMED : COLOR_AXIS_HOMED, tft_string);
  #endif

  #if HAS_Z_AXIS && defined(Z_MARK_X) && defined(Z_MARK_Y) && defined(Z_VALUE_X) && defined(Z_VALUE_Y) && defined(Z_VALUE_OFFSET)
    tft.add_text(Z_MARK_X, Z_MARK_Y, COLOR_AXIS_HOMED, "Z");
    uint16_t offset = Z_VALUE_OFFSET;
    const bool nhz = motion.axis_should_home(Z_AXIS);
    if (blink && nhz)
      tft_string.set('?');
    else {
      const float z = motion.logical_z(motion.position.z);
      #ifdef TFT_XYZ_SINGLE_ROW
        tft_string.set(ftostr52sprj(z));
        tft_string.trim();
      #else
        tft_string.set(ftostr52sp((int16_t)z));
        tft_string.rtrim();
        offset += tft_string.width();

        tft_string.set(ftostr52sp(z));
        offset -= tft_string.width();
      #endif
    }
    tft.add_text(Z_VALUE_X - offset, Z_VALUE_Y, nhz ? COLOR_AXIS_NOT_HOMED : COLOR_AXIS_HOMED, tft_string);
  #endif

  #if ENABLED(LCD_SHOW_E_TOTAL) && defined(E_MARK_X) && defined(E_MARK_Y) && defined(E_VALUE_X) && defined(E_VALUE_Y)
    tft.add_text(E_MARK_X, E_MARK_Y, COLOR_AXIS_HOMED, "E");
    if (marlin.printingIsActive()) {
      const uint8_t escale = motion.e_move_accumulator >= 10000.0f ? 10 : 1; // After 10m switch to cm to fit into 4 digits output of ftostr4sign()
      tft_string.set(ftostr4sign(motion.e_move_accumulator / escale));
      const uint16_t e_value_x = E_VALUE_X;
      tft_string.add(escale == 10 ? " cm" : " mm");
      tft.add_text(e_value_x, E_VALUE_Y, COLOR_AXIS_HOMED, tft_string);
    }
    else {
      tft_string.set("--");
      tft.add_text(E_VALUE_X, E_VALUE_Y, COLOR_AXIS_HOMED, tft_string);
    }
  #endif

  // Feed rate
  tft.canvas(FEEDRATE_X, FEEDRATE_Y, FEEDRATE_W, FEEDRATE_H);
  tft.set_background(COLOR_BACKGROUND);
  uint16_t color = motion.feedrate_percentage == 100 ? COLOR_RATE_100 : COLOR_RATE_ALTERED;
  tft.add_image(FEEDRATE_ICON_X, FEEDRATE_ICON_Y, imgFeedRate, color);
  tft_string.set(i16tostr3rj(motion.feedrate_percentage));
  tft_string.add('%');
  tft.add_text(FEEDRATE_TEXT_X, FEEDRATE_TEXT_Y, color, tft_string);
  TERN_(TOUCH_SCREEN, touch.add_control(FEEDRATE, FEEDRATE_X, FEEDRATE_Y, FEEDRATE_W, FEEDRATE_H));

  #if HAS_EXTRUDERS
    // Flow rate
    tft.canvas(FLOWRATE_X, FLOWRATE_Y, FLOWRATE_W, FLOWRATE_H);
    tft.set_background(COLOR_BACKGROUND);
    color = planner.flow_percentage[0] == 100 ? COLOR_RATE_100 : COLOR_RATE_ALTERED;
    tft.add_image(FLOWRATE_ICON_X, FLOWRATE_ICON_Y, imgFlowRate, color);
    tft_string.set(i16tostr3rj(planner.flow_percentage[motion.extruder]));
    tft_string.add('%');
    tft.add_text(FLOWRATE_TEXT_X, FLOWRATE_TEXT_Y, color, tft_string);
    TERN_(TOUCH_SCREEN, touch.add_control(FLOWRATE, FLOWRATE_X, FLOWRATE_Y, FLOWRATE_W, FLOWRATE_H, motion.extruder));
  #endif

  #if ENABLED(TOUCH_SCREEN)
    add_control(MENU_ICON_X, MENU_ICON_Y, menu_main, imgSettings);
    #if HAS_MEDIA
      const bool cm = card.isMounted(), pa = marlin.printingIsActive();
      if (cm && pa)
        add_control(SDCARD_ICON_X, SDCARD_ICON_Y, STOP, imgCancel, true, COLOR_CONTROL_CANCEL);
      else
        add_control(SDCARD_ICON_X, SDCARD_ICON_Y, menu_file_selector, imgSD, cm && !pa, COLOR_CONTROL_ENABLED, COLOR_CONTROL_DISABLED);
    #endif
  #endif

  #if ANY(SHOW_ELAPSED_TIME, SHOW_REMAINING_TIME)
    char buffer[22];
    duration_t elapsed = print_job_timer.duration();
  #endif

  #if ENABLED(SHOW_ELAPSED_TIME)
    elapsed.toDigital(buffer);
    tft.canvas(ELAPSED_TIME_X, ELAPSED_TIME_Y, ELAPSED_TIME_W, ELAPSED_TIME_H);
    tft.set_background(COLOR_BACKGROUND);
    tft_string.set(buffer);
    #if defined(ELAPSED_TIME_IMAGE_X) && defined(ELAPSED_TIME_IMAGE_Y)
      tft.add_image(ELAPSED_TIME_IMAGE_X, ELAPSED_TIME_IMAGE_Y, imgTimeElapsed, COLOR_PRINT_TIME);
    #endif
    tft.add_text(ELAPSED_TIME_TEXT_X, ELAPSED_TIME_TEXT_Y, COLOR_PRINT_TIME, tft_string);
  #endif

  #if ENABLED(SHOW_REMAINING_TIME)
    // Get a Remaining Time estimate from M73 R, a primed calculation, or percent/time calculation
    const uint32_t estimate_remaining = get_remaining_time();

    // Generate estimate string
    if (!estimate_remaining)
      tft_string.set("-");
    else {
      duration_t estimation = estimate_remaining;
      estimation.toString(buffer);
      tft_string.set(buffer);
    }

    tft.canvas(REMAINING_TIME_X, REMAINING_TIME_Y, REMAINING_TIME_W, REMAINING_TIME_H);
    tft.set_background(COLOR_BACKGROUND);
    tft_string.set(buffer);
    color = marlin.printingIsActive() ? COLOR_PRINT_TIME : COLOR_INACTIVE;
    #if defined(REMAINING_TIME_IMAGE_X) && defined(REMAINING_TIME_IMAGE_Y)
      tft.add_image(REMAINING_TIME_IMAGE_X, REMAINING_TIME_IMAGE_Y, imgTimeRemaining, color);
    #endif
    tft.add_text(REMAINING_TIME_TEXT_X, REMAINING_TIME_TEXT_Y, color, tft_string);
  #endif // SHOW_REMAINING_TIME

  // Progress bar
  // TODO: print percentage text for SHOW_PROGRESS_PERCENT
  tft.canvas(PROGRESS_BAR_X, PROGRESS_BAR_Y, PROGRESS_BAR_W, PROGRESS_BAR_H);
  tft.set_background(COLOR_PROGRESS_BG);
  tft.add_rectangle(0, 0, PROGRESS_BAR_W, PROGRESS_BAR_H, COLOR_PROGRESS_FRAME);
  const progress_t progress = TERN(HAS_PRINT_PROGRESS_PERMYRIAD, get_progress_permyriad, get_progress_percent)();
  if (progress)
    tft.add_bar(1, 1, ((PROGRESS_BAR_W - 2) * progress / (PROGRESS_SCALE)) / 100, 7, COLOR_PROGRESS_BAR);

  // Status message
  tft.canvas(STATUS_MESSAGE_X, STATUS_MESSAGE_Y, STATUS_MESSAGE_W, STATUS_MESSAGE_H);
  tft.set_background(COLOR_BACKGROUND);
  tft_string.set(status_message);
  tft_string.trim();
  tft.add_text(STATUS_MESSAGE_TEXT_X, STATUS_MESSAGE_TEXT_Y, COLOR_STATUS_MESSAGE, tft_string);
}

typedef const char*(*to_str_edit_t)(const int32_t);

// Edit screen layout
#define BUTTON_ROW_Y (TFT_HEIGHT - Y_MARGIN - BTN_HEIGHT)   // Bottom row: -, +, OK, 123
#define KEYPAD_W     (4 * BTN_WIDTH + 3 * X_MARGIN)         // 4 columns of keys
#define KEYPAD_H     (4 * BTN_HEIGHT + 3 * (Y_MARGIN / 2))  // 4 rows of keys
#define STEPS_OFFSET (24 + Y_MARGIN)                        // Slider top to steps top

#if ENABLED(TOUCH_SCREEN)

  // Displays tall enough for the slider, steps, -/+ and keypad all at once need no keypad toggle
  static constexpr bool keypad_with_slider = (
    (BUTTON_ROW_Y - Y_MARGIN - KEYPAD_H - Y_MARGIN) - (MENU_TOP_LINE_Y + 2 * MENU_LINE_HEIGHT)
    >= STEPS_OFFSET + FONT_LINE_HEIGHT + Y_MARGIN + BTN_HEIGHT
  );

  static bool mode_keypad = false;  // Keypad instead of slider (if !keypad_with_slider). Remembered between edits.

  // Keypad entry. Nothing is applied until DONE or OK.
  static int32_t keypad_value = 0;
  static uint32_t keypad_value_decimal = 0;
  static bool keypad_entered = false; // Keypad editing started
  static uint32_t keypad_enc;         // Encoder position when editing. The slider, -/+ or knob cancel editing.

  static void keypad_clear() {
    keypad_value = 0;
    keypad_value_decimal = 0;
    keypad_entered = false;
  }

  // Keypad editing is active. The value line shows the entry (in the edit color).
  static bool keypad_editing() { return keypad_entered && keypad_enc == ui.encoderPosition; }

  static float keypad_float() { return float(keypad_value) / (keypad_value_decimal ?: 1); }

  static int32_t stepSize = -1;
  static void stepChange(touch_event_t *e) {
    stepSize = e->index;
    ui.refresh();
  }

  // Move screen distance buttons
  static void moveStepChange(touch_event_t *e) {
    ui.manual_move.menu_scale = ui.manual_move.step_sizes[e->index];
    ui.refresh();
  }

  static void keypadBtnCb(touch_event_t *e) {
    const int32_t dig = e->index;
    // A digit or '.' starts a new entry. Other keys only act on an entry.
    if (!keypad_editing()) {
      keypad_clear();
      if (dig < -1) return;
    }
    switch (dig) {
      case -4: // negative / positive
        keypad_value *= -1;
        break;
      case -3: // Clear the entry, still editing
        keypad_value = 0;
        keypad_value_decimal = 0;
        break;
      case -2: // Erase. With nothing left to erase, cancel.
        if (keypad_value == 0 && keypad_value_decimal == 0) {
          keypad_clear();
          ui.refresh();
          return;
        }
        if (keypad_value_decimal == 1)
          keypad_value_decimal = 0;
        else {
          keypad_value = int(keypad_value) / 10;
          keypad_value_decimal /= 10;
        }
        break;
      case -1: // decimal
        keypad_value_decimal = keypad_value_decimal == 0 ? 1 : keypad_value_decimal >= 1000000 ? 0 : keypad_value_decimal * 10;
        break;
      default: // add digit
        int8_t neg = keypad_value < 0 ? -1 : 1;
        if (dig >= 0 && keypad_value * neg < 999999 && keypad_value_decimal < 1000000) {
          keypad_value = keypad_value * 10 + neg * dig;
          if (keypad_value_decimal > 0) keypad_value_decimal *= 10;
        }
    }
    keypad_entered = true;
    keypad_enc = ui.encoderPosition;
    ui.refresh();
  }

  // Apply the entry, if any, and stop editing
  static void keypad_apply() {
    if (keypad_editing()) MenuEditItemBase::put_new_value(keypad_float());
    keypad_clear();
  }

  static void keypadCancel(touch_event_t*) { keypad_clear(); ui.refresh(); }
  static void keypadDone(touch_event_t*) { keypad_apply(); ui.refresh(); }

  // Apply the entry, if any, then finish the edit
  static void okClicked() {
    keypad_apply();
    ui.lcd_clicked = true;
  }

  static void setValue(touch_event_t *e) {
    ui.encoderPosition = e->index;
    ui.refresh();
  }

#endif // TOUCH_SCREEN

#if ENABLED(TOUCH_SCREEN)

void TFT::drawSimpleBtn(const char *label, uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color, uint16_t colorTxt, BTN_STYLE style, bool selected, TouchControlType touchType, intptr_t data, int32_t index, uint16_t colorBg) {

  //if (!enabled) bgColor = COLOR_CONTROL_DISABLED;

  tft.canvas(x, y, w, h);
  tft.set_background(style == BTN_TOGGLE ? COLOR_BACKGROUND : color);
  if (style == BTN_OUTLINE && !selected) tft.add_bar(1, 1, w - 2, h - 2, colorBg);
  if (style == BTN_TOGGLE && selected) tft.add_bar(0, h - 2, w, 2, color);

  // TODO: Make an add_text() taking a font arg
  if (label) {
    tft_string.set(label);
    tft_string.trim();
    tft.add_text(tft_string.center(w), style == BTN_TOGGLE ? 0 : tft_string.vcenter(h), ((style == BTN_OUTLINE && selected) || style == BTN_FILLED) ? colorTxt : color, tft_string);
  }

  touch.add_control(touchType, x, y, w, h, data, index);
}

#endif // TOUCH_SCREEN

#if ENABLED(TOUCH_SCREEN)
  // New edit. Keep mode_keypad so the last-used view (slider or keypad) comes up first.
  void MenuEditItemBase::reset_edit_screen_state() {
    keypad_clear();
    stepSize = -1;
  }

  // Apply a typed (displayed) value, converting to encoder units and clamping to the item range
  void MenuEditItemBase::put_new_value(const float newDisplayVal) {
    const int32_t newVal = LROUND(newDisplayVal * valueStep) - minEditValue;
    ui.encoderPosition = constrain(newVal, int32_t(0), maxEditValue);
  }

  // Toggle between slider and keypad. Leaving the keypad cancels any entry.
  static void switchKeypad(touch_event_t*) {
    mode_keypad = !mode_keypad;
    keypad_clear();
    // The slider and keypad cover different areas. Clear the previous controls first.
    ui.clear_for_drawing();
    ui.refresh(LCDVIEW_REDRAW_NOW);
  }

  /**
   * Keypad with the bottom row at the given Y. Keys that don't apply are left out.
   *   1 2 3 C
   *   4 5 6 <
   *   7 8 9 +/-
   *   . 0
   * The keypad is centered. Its buttons have the COLOR_KEYPAD_BG background.
   * With the slider, CANC and DONE go at the bottom left (in line with OK) while editing.
   * In keypad-only view the "-/+" toggle cancels and OK applies, so there's no CANC or DONE.
   */
  static void draw_keypad(const uint16_t bottom_y, const bool can_negate, const bool can_decimal, const bool canc_done) {
    uint16_t rows[4], cols[4];
    const uint16_t left = (TFT_WIDTH - KEYPAD_W) / 2;
    for (uint8_t i = 0; i < 4; ++i) {
      rows[3 - i] = bottom_y - i * (BTN_HEIGHT + Y_MARGIN / 2);
      cols[i] = left + i * (BTN_WIDTH + X_MARGIN);
    }

    #define _KEY(L, C, R, I) tft.drawSimpleBtn(L, cols[C], rows[R], BTN_WIDTH, BTN_HEIGHT, COLOR_WHITE, COLOR_WHITE, BTN_OUTLINE, false, CALLBACK, intptr_t(keypadBtnCb), I, COLOR_KEYPAD_BG)

    char ch[2] = {0};
    for (uint8_t i = 1; i < 10; i++) {
      ch[0] = '0' + i;
      _KEY(ch, (i - 1) % 3, (i - 1) / 3, i);
    }
    _KEY("C", 3, 0, -3);
    _KEY("<", 3, 1, -2);
    if (can_negate) _KEY("+/-", 3, 2, -4);
    if (can_decimal) _KEY(".", 0, 3, -1);
    _KEY("0", 1, 3, 0);

    // CANC and DONE while editing, at the bottom left in line with OK. (OK also applies the entry.)
    // They're sized to fit their labels, in the space left of OK.
    if (canc_done && keypad_editing()) {
      tft_string.set(F("CANC"));
      uint16_t w = tft_string.width();
      tft_string.set(F("DONE"));
      NOLESS(w, tft_string.width());
      constexpr uint16_t gap = X_MARGIN / 2,
                         x1 = X_MARGIN,
                         x2 = TFT_WIDTH - X_MARGIN - BTN_WIDTH - gap; // Left of OK
      w = _MIN(_MAX(w + 10, BTN_WIDTH), (x2 - x1 - gap) / 2);
      tft.drawSimpleBtn("CANC", x1,           BUTTON_ROW_Y, w, BTN_HEIGHT, COLOR_WHITE, COLOR_WHITE, BTN_OUTLINE, false, CALLBACK, intptr_t(keypadCancel), 0, COLOR_KEYPAD_BG);
      tft.drawSimpleBtn("DONE", x1 + w + gap, BUTTON_ROW_Y, w, BTN_HEIGHT, COLOR_WHITE, COLOR_WHITE, BTN_OUTLINE, false, CALLBACK, intptr_t(keypadDone),   0, COLOR_KEYPAD_BG);
    }
  }

  // The entry, as shown on the value line
  static void keypad_value_string() {
    tft_string.set(keypad_value < 0 ? '-' : ' ');
    tft_string.add(ftostr7xrj(keypad_value, keypad_value_decimal ?: 1));
    if (keypad_value_decimal == 1) tft_string.add('.');
  }

  // Step buttons for a menu item edit (encoder units) or the Move screen (distances)
  static int32_t steps[10];
  static uint8_t stepCount;
  static bool moveSteps;
  static const char* step_label(const uint8_t i, const intptr_t to_string) {
    return shortenNum(moveSteps ? ui.manual_move.step_labels[i] : to_str_edit_t(to_string)(steps[i]));
  }
  static bool step_selected(const uint8_t i) {
    return moveSteps ? ui.manual_move.step_sizes[i] == ui.manual_move.menu_scale : stepSize == steps[i];
  }

#endif // TOUCH_SCREEN

// Low-level draw_edit_screen can be used to draw an edit screen from anyplace
void MenuEditItemBase::draw_edit_screen(FSTR_P const ftpl, const char * const value/*=nullptr*/) {
  ui.encoder_direction_normal();
  //ui.defer_status_screen(); // Should already be done by MarlinUI
  TERN_(TOUCH_SCREEN, touch.clear());

  #if ENABLED(TOUCH_SCREEN)
    // The knob ended a keypad entry. Clear the screen once to remove CANC / DONE.
    if (keypad_entered && !keypad_editing()) { keypad_clear(); ui.refresh(); }
  #endif

  // Only menu item edits get the keypad. Babystep, Move Axis, etc. have no value range to apply it to.
  // Tall displays show it below the slider. Others toggle between slider and keypad.
  #if ENABLED(TOUCH_SCREEN)
    const bool can_keypad = itemEdit,
               keypad_only = can_keypad && !keypad_with_slider && mode_keypad,  // Keypad instead of slider
               keypad_below = can_keypad && keypad_with_slider,                 // Keypad below the slider
               editing = (keypad_only || keypad_below) && keypad_editing(),     // Value line shows the entry
               // Range and type of the item decide which of +/- and '.' are useful
               can_negate = minEditValue < 0,  // Encoder min is scaled from the item's min value
               can_decimal = valueStep > 1;    // More than one encoder unit per displayed unit
  #else
    constexpr bool can_keypad = false, keypad_only = false, editing = false;
  #endif

  uint16_t line = 0;

  menu_line(line++);
  tft_string.set(ftpl, itemIndex, itemStringC, itemStringF);
  // When the value line shows the entry, append the current value
  // to the title for reference. Read here, before ftostr52() below can clobber it.
  if (editing && value) tft_string.add_value(value);
  tft_string.trim();
  tft.add_text(tft_string.center(TFT_WIDTH), MENU_TEXT_Y, COLOR_MENU_TEXT, tft_string);

  TERN_(AUTO_BED_LEVELING_UBL, if (ui.external_control) line++);  // ftostr52() will overwrite *value so *value has to be displayed first

  // Value line: the current value, or the entry (in the edit color)
  menu_line(line);
  #if ENABLED(TOUCH_SCREEN)
    if (editing) keypad_value_string(); else
  #endif
      tft_string.set(value);
  tft_string.trim();
  tft.add_text(tft_string.center(TFT_WIDTH), MENU_TEXT_Y, editing ? COLOR_MENU_EDIT_TEXT : COLOR_MENU_VALUE, tft_string);

  #if ENABLED(TOUCH_SCREEN)
    if (keypad_only)
      draw_keypad(BUTTON_ROW_Y, can_negate, can_decimal, false); // Bottom row between the -/+ and OK buttons
    else
  #endif
  {

    #if ENABLED(AUTO_BED_LEVELING_UBL)
      if (ui.external_control) { // TODO: Disable keypad for UBL or check what is happening
        menu_line(line - 1);

        tft_string.set(X_LBL);
        tft.add_text(UBL_X_LABEL_X, MENU_TEXT_Y, COLOR_MENU_TEXT, tft_string);
        tft_string.set(ftostr52(motion.logical_x(motion.position.x)));
        tft_string.trim();
        tft.add_text(UBL_X_TEXT_X, MENU_TEXT_Y, COLOR_MENU_VALUE, tft_string);

        tft_string.set(Y_LBL);
        tft.add_text(UBL_Y_LABEL_X, MENU_TEXT_Y, COLOR_MENU_TEXT, tft_string);
        tft_string.set(ftostr52(motion.logical_y(motion.position.y)));
        tft_string.trim();
        tft.add_text(UBL_Y_TEXT_X, MENU_TEXT_Y, COLOR_MENU_VALUE, tft_string);
      }
    #endif

    // Step buttons
    //  - Menu item edits: Encoder units 1, 5, 10, 50, ... while at least two fit in the range.
    //    Labels show the actual value of each step, e.g., "0.01" for a float52 item.
    //  - Move screen: The configured distances (MANUAL_MOVE_DISTANCE_*), in place of the "Move Xmm" submenu.
    //  - Other screens have no range, so -/+ move by one step.
    #if ENABLED(TOUCH_SCREEN)
      moveSteps = !can_keypad && ui.currentScreen == ui.manual_move.screen_ptr;
      stepCount = 0;
      if (moveSteps)
        stepCount = ui.manual_move.step_count;
      else if (can_keypad) {
        for (int32_t div = 1, multip = 5; stepCount < COUNT(steps) && maxEditValue / div >= 2; div *= multip, multip = multip == 5 ? 2 : 5)
          steps[stepCount++] = div;
        if (!stepCount && stepSize == -1) stepSize = 1;
      }

      uint16_t btn_w = BTN_WIDTH, gap = X_MARGIN;
      if (stepCount) {
        // Size buttons for the widest label, then keep as many (finest) steps as will fit
        for (uint8_t i = 0; i < stepCount; ++i) {
          tft_string.set(step_label(i, valueToString));
          NOLESS(btn_w, tft_string.width() + 8);
        }
        if (stepCount * (btn_w + gap) - gap > TFT_WIDTH) gap = X_MARGIN / 3;
        const uint8_t fit = (TFT_WIDTH + gap) / (btn_w + gap);
        if (moveSteps) {
          // Distances are smallest first. Keep the smallest that fit.
          if (stepCount > fit) ui.manual_move.step_count = stepCount = fit;
        }
        else {
          NOMORE(stepCount, fit);
          if (stepSize == -1) stepSize = steps[_MIN(2, stepCount - 1)];
        }
      }
      // -/+ go with the slider when the keypad is on the same screen
      const bool pm_with_slider = keypad_below;
    #else
      constexpr uint8_t stepCount = 0;
      constexpr bool pm_with_slider = false;
    #endif

    // The slider only makes sense for a menu item edit
    const bool show_slider = itemEdit && ui.can_show_slider() && maxEditValue > 0;

    // Vertically center the slider, step, and -/+ rows between the value line and the keypad or bottom buttons
    #if ENABLED(TOUCH_SCREEN)
      const uint16_t keypad_top = BUTTON_ROW_Y - Y_MARGIN - KEYPAD_H,
                     area_bottom = keypad_below ? keypad_top - Y_MARGIN : BUTTON_ROW_Y;
    #else
      constexpr uint16_t area_bottom = BUTTON_ROW_Y;
    #endif
    const uint16_t area_top = MENU_TOP_LINE_Y + (line + 1) * MENU_LINE_HEIGHT,
                   area_h = area_bottom - area_top,
                   slider_h = show_slider ? (stepCount ? STEPS_OFFSET : 16) : 0,
                   steps_h = stepCount ? FONT_LINE_HEIGHT : 0,
                   pm_h = pm_with_slider ? Y_MARGIN + BTN_HEIGHT : 0,
                   block_h = slider_h + steps_h + pm_h,
                   slider_y = area_top + (area_h - block_h) / 2,
                   steps_y = slider_y + slider_h,
                   pm_y = steps_y + steps_h + (pm_h ? Y_MARGIN : 0);

    if (show_slider) {
      // Min / Max labels (tap to set)
      // Narrow the slider, if needed, to fit the wider label on both sides.
      uint16_t slider_w = SLIDER_W;
      tft_string.set(shortenNum(to_str_edit_t(valueToString)(minEditValue)));
      uint16_t label_w = tft_string.width();
      tft_string.set(shortenNum(to_str_edit_t(valueToString)(minEditValue + maxEditValue)));
      NOLESS(label_w, tft_string.width());
      NOMORE(slider_w, TFT_WIDTH - 2 * (label_w + 8));
      const uint16_t slider_x = (TFT_WIDTH - slider_w) / 2;

      tft.canvas(slider_x, slider_y, slider_w, 16);
      tft.set_background(COLOR_BACKGROUND);

      int16_t position = (slider_w - 2) * ui.encoderPosition / maxEditValue;
      tft.add_bar(0, 7, 1, 2, ui.encoderPosition == 0 ? COLOR_SLIDER_INACTIVE : COLOR_SLIDER);
      tft.add_bar(1, 6, position, 4, COLOR_SLIDER);
      tft.add_bar(position + 1, 6, slider_w - 2 - position, 4, COLOR_SLIDER_INACTIVE);
      tft.add_bar(slider_w - 1, 7, 1, 2, int32_t(ui.encoderPosition) == maxEditValue ? COLOR_SLIDER : COLOR_SLIDER_INACTIVE);

      #if ENABLED(TOUCH_SCREEN)
        tft.add_image((slider_w - 8) * ui.encoderPosition / maxEditValue, 0, imgSlider, COLOR_SLIDER);
        touch.add_control(SLIDER, slider_x, slider_y - 8, slider_w, 32, maxEditValue);
      #endif

      // Min / Max labels (tap to set), vertically centered on the slider bar (slider_y + 8)
      const int w = slider_x - 2, h = FONT_LINE_HEIGHT, label_y = slider_y + 8 - h / 2;
      tft_string.set(shortenNum(to_str_edit_t(valueToString)(minEditValue)));
      tft.canvas(0, label_y, w, h);
      tft.set_background(COLOR_BACKGROUND);
      tft.add_text(tft_string.center(w), tft_string.vcenter(h), COLOR_WHITE, tft_string, w);
      TERN_(TOUCH_SCREEN, touch.add_control(CALLBACK, 0, label_y, w, h, intptr_t(setValue), 0));

      tft_string.set(shortenNum(to_str_edit_t(valueToString)(minEditValue + maxEditValue)));
      tft.canvas(TFT_WIDTH - w, label_y, w, h);
      tft.set_background(COLOR_BACKGROUND);
      tft.add_text(tft_string.center(w), tft_string.vcenter(h), COLOR_WHITE, tft_string, w);
      TERN_(TOUCH_SCREEN, touch.add_control(CALLBACK, TFT_WIDTH - w, label_y, w, h, intptr_t(setValue), maxEditValue));
    }

    #if ENABLED(TOUCH_SCREEN)
      int x_pos = (TFT_WIDTH - stepCount * (btn_w + gap) + gap) / 2;
      for (uint8_t i = 0; i < stepCount; ++i) {
        tft.drawSimpleBtn(step_label(i, valueToString), x_pos, steps_y, btn_w, FONT_LINE_HEIGHT, COLOR_WHITE, COLOR_BACKGROUND, BTN_TOGGLE, step_selected(i), CALLBACK, intptr_t(moveSteps ? moveStepChange : stepChange), moveSteps ? i : steps[i]);
        x_pos += btn_w + gap;
      }
      if (pm_with_slider) tft.draw_edit_screen_plus_minus(pm_y, stepSize);
      if (keypad_below) draw_keypad(BUTTON_ROW_Y - Y_MARGIN - BTN_HEIGHT, can_negate, can_decimal, true);
    #else
      UNUSED(steps_y); UNUSED(pm_y);
    #endif

  }

  // The 123 toggle only where the keypad can't share the screen with the slider
  tft.draw_edit_screen_buttons(can_keypad && !TERN0(TOUCH_SCREEN, keypad_with_slider), keypad_only || TERN0(TOUCH_SCREEN, keypad_below));
}

#if ENABLED(TOUCH_SCREEN)
  // The - and + buttons at the given Y
  void TFT::draw_edit_screen_plus_minus(const uint16_t y, const intptr_t step) {
    drawSimpleBtn("-", (TFT_WIDTH - X_MARGIN) / 2 - BTN_WIDTH, y, BTN_WIDTH, BTN_HEIGHT, COLOR_WHITE, COLOR_WHITE, BTN_OUTLINE, false, DECREASE, step);
    drawSimpleBtn("+", (TFT_WIDTH + X_MARGIN) / 2,             y, BTN_WIDTH, BTN_HEIGHT, COLOR_WHITE, COLOR_WHITE, BTN_OUTLINE, false, INCREASE, step);
  }
#endif

// Bottom row: 123 (keypad toggle), - and + (unless shown elsewhere), OK
void TFT::draw_edit_screen_buttons(const bool can_keypad/*=false*/, const bool no_plus_minus/*=false*/) {
  #if ENABLED(TOUCH_SCREEN)
    if (can_keypad)
      drawSimpleBtn(mode_keypad ? "-/+" : "123", X_MARGIN, BUTTON_ROW_Y, BTN_WIDTH, BTN_HEIGHT, COLOR_BLACK, COLOR_WHITE, BTN_FILLED, false, CALLBACK, intptr_t(switchKeypad));
    if (!no_plus_minus) draw_edit_screen_plus_minus(BUTTON_ROW_Y, can_keypad ? stepSize : 1);
    // Under external control (e.g., UBL mesh edit) the caller waits for ui.button_pressed(), which needs a CLICK
    drawSimpleBtn("OK", TFT_WIDTH - X_MARGIN - BTN_WIDTH, BUTTON_ROW_Y, BTN_WIDTH, BTN_HEIGHT, COLOR_VIVID_GREEN, COLOR_BLACK, BTN_FILLED, true, ui.external_control ? CLICK : BUTTON, intptr_t(okClicked));
  #endif
}

// The Select Screen presents a prompt and two "buttons"
void MenuItem_confirm::draw_select_screen(FSTR_P const yes, FSTR_P const no, const bool yesno, FSTR_P const fpre, const char * const string/*=nullptr*/, FSTR_P const fsuf/*=nullptr*/) {
  uint16_t line = 1;

  if (!string) line++;

  menu_line(line++);
  tft_string.set(fpre);
  tft_string.trim();
  tft.add_text(tft_string.center(TFT_WIDTH), MENU_TEXT_Y, COLOR_MENU_TEXT, tft_string);

  if (string) {
    menu_line(line++);
    tft_string.set(string);
    tft_string.trim();
    tft.add_text(tft_string.center(TFT_WIDTH), MENU_TEXT_Y, COLOR_MENU_TEXT, tft_string);
  }

  if (fsuf) {
    menu_line(line);
    tft_string.set(fsuf);
    tft_string.trim();
    tft.add_text(tft_string.center(TFT_WIDTH), MENU_TEXT_Y, COLOR_MENU_TEXT, tft_string);
  }
  #if ENABLED(TOUCH_SCREEN)
    if (no)  add_control(BUTTON_CANCEL_X, BUTTON_CANCEL_Y, CANCEL_ITEM, imgCancel,  true, yesno ? HALF(COLOR_CONTROL_CANCEL) : COLOR_CONTROL_CANCEL);
    if (yes) add_control(BUTTON_CONFIRM_X, BUTTON_CONFIRM_Y, CONFIRM, imgConfirm, true, yesno ? COLOR_CONTROL_CONFIRM : HALF(COLOR_CONTROL_CONFIRM));
  #else
    // Even without touch screen "no" and "yes" buttons are still need to be displayed
    if (no)  add_control(BUTTON_CANCEL_X, BUTTON_CANCEL_Y, NONE,  imgCancel,  true, yesno ? HALF(COLOR_CONTROL_CANCEL) : COLOR_CONTROL_CANCEL);
    if (yes) add_control(BUTTON_CONFIRM_X, BUTTON_CONFIRM_Y, NONE, imgConfirm, true, yesno ? COLOR_CONTROL_CONFIRM : HALF(COLOR_CONTROL_CONFIRM));
  #endif
}

#if ENABLED(ADVANCED_PAUSE_FEATURE)

  void MarlinUI::draw_hotend_status(const uint8_t row, const uint8_t extruder) {
    #if ENABLED(TOUCH_SCREEN)
      touch.clear();
      draw_menu_navigation = false;
      touch.add_control(RESUME_CONTINUE, 0, 0, TFT_WIDTH, TFT_HEIGHT);
    #endif

    menu_line(row);
    tft_string.set(GET_TEXT(MSG_FILAMENT_CHANGE_NOZZLE));
    tft_string.add('E');
    tft_string.add((char)('1' + extruder));
    tft_string.add(' ');
    tft_string.add(i16tostr3rj(thermalManager.wholeDegHotend(extruder)));
    tft_string.add(LCD_STR_DEGREE);
    tft_string.add(F(" / "));
    tft_string.add(i16tostr3rj(thermalManager.degTargetHotend(extruder)));
    tft_string.add(LCD_STR_DEGREE);
    tft_string.trim();
    tft.add_text(tft_string.center(TFT_WIDTH), MENU_TEXT_Y, COLOR_MENU_TEXT, tft_string);
  }

#endif // ADVANCED_PAUSE_FEATURE

#if ENABLED(AUTO_BED_LEVELING_UBL)

  #if HAS_TFT_TINY_FONT
    #include "tft_tiny_font.h"
  #endif
  #if ANY(UBL_MAP_LABELS_MENU_FONT, HAS_TFT_TINY_FONT)
    #define HAS_UBL_MAP_LABELS 1
  #endif

  /**
   * Heat map color for a mesh Z value, scaled to the largest offset in the mesh:
   * green at 0, toward blue for low points, toward red for high points.
   */
  static uint16_t ubl_heat_color(const float z, const float zmax) {
    const float t = zmax > 0.0005f ? constrain(z / zmax, -1.0f, 1.0f) : 0.0f;
    uint8_t r, g, b;
    if (t < 0) { const float f = -t; r = 64 * f;  g = 220 - 92 * f;  b = 255 * f; }
    else       { const float f = t;  r = 255 * f; g = 220 - 156 * f; b = 32 * f;  }
    return RGB(uint16_t(r), uint16_t(g), uint16_t(b));
  }

  #if HAS_UBL_MAP_LABELS

    /**
     * Compact Z label. The style selects the widest format that fits the cells:
     *   0 = "-0.125"  1 = "-0.13"  2 = "-.13"
     */
    static const char* ubl_map_label(const float z, const uint8_t style) {
      static char buf[10];
      const int32_t div = style ? 100 : 1000, n = LROUND(ABS(z) * div);
      int32_t ip = n / div, fp = n % div;
      char *p = buf;
      if (z < 0 && n) *p++ = '-';
      if (ip || style < 2) {
        char t[6]; uint8_t i = 0;
        do { t[i++] = '0' + ip % 10; ip /= 10; } while (ip && i < 5);
        while (i) *p++ = t[--i];
      }
      *p++ = '.';
      for (int32_t d = div / 10; d; d /= 10) { *p++ = '0' + fp / d; fp %= d; }
      *p = '\0';
      return buf;
    }

    static uint16_t ubl_label_width(const char * const s) {
      #if HAS_TFT_TINY_FONT
        return TinyFont::width(s);
      #else
        tft_string.set(s);
        return tft_string.width();
      #endif
    }

  #endif // HAS_UBL_MAP_LABELS

  void MarlinUI::ubl_plot(const uint8_t x_plot, const uint8_t y_plot) {

    // Cell size and the center of a mesh point within the grid canvas
    constexpr uint16_t cell_w = UBL_CELL_W, cell_h = UBL_CELL_H;
    auto point_x = [](const uint8_t x) -> uint16_t { return 2 + (x * 2 + 1) * (UBL_GRID_W - 4) / (GRID_MAX_POINTS_X) / 2; };
    auto point_y = [](const uint8_t y) -> uint16_t { return UBL_GRID_H - 2 - ((y * 2 + 1) * (UBL_GRID_H - 4) / (GRID_MAX_POINTS_Y) / 2); };
    auto reachable = [](const uint8_t x, const uint8_t y) { return motion.can_reach({ bedlevel.get_mesh_x(x), bedlevel.get_mesh_y(y) }); };

    // Largest Z offset for the heat colors
    float zmax = 0;
    GRID_LOOP(x, y) {
      const float z = bedlevel.z_values[x][y];
      if (!isnan(z) && reachable(x, y)) NOLESS(zmax, ABS(z));
    }

    #if HAS_UBL_MAP_LABELS
      // Pick the most precise label style that fits every cell, or none
      uint8_t style = 0;
      for (; style < 3; ++style) {
        uint16_t wmax = 0;
        GRID_LOOP(x, y) {
          const float z = bedlevel.z_values[x][y];
          if (!isnan(z) && reachable(x, y)) NOLESS(wmax, ubl_label_width(ubl_map_label(z, style)));
        }
        if (wmax + (UBL_LABEL_GAP) <= cell_w) break;
      }
      const bool labels = style < 3;
    #endif

    tft.canvas(UBL_GRID_X, UBL_GRID_Y, UBL_GRID_W, UBL_GRID_H);
    tft.set_background(COLOR_BACKGROUND);
    tft.add_rectangle(0, 0, UBL_GRID_W, UBL_GRID_H, COLOR_WHITE);

    // Point markers: Z labels in heat colors if they fit, otherwise heat colored squares
    const uint16_t mark = _MAX(2, _MIN(cell_w, cell_h) - 6);
    GRID_LOOP(x, y) {
      if (!reachable(x, y)) continue;
      const uint16_t cx = point_x(x), cy = point_y(y);
      const float z = bedlevel.z_values[x][y];
      if (isnan(z))
        tft.add_bar(cx - 1, cy - 1, 2, 2, COLOR_DARKGREY);    // Not probed
      #if HAS_UBL_MAP_LABELS
        else if (labels) {
          const char * const s = ubl_map_label(z, style);
          const uint16_t lx = cx - ubl_label_width(s) / 2;
          #if HAS_TFT_TINY_FONT
            // Center the digits vertically on the point
            const uint16_t ly = cy + TinyFont::digitHeight() / 2 - TinyFont::ascent();
            tft.add_tiny_text(lx, ly, ubl_heat_color(z, zmax), s);
          #else
            tft_string.set(s);
            tft.add_text(lx, cy - cell_h / 2 + tft_string.vcenter(cell_h), ubl_heat_color(z, zmax), tft_string);
          #endif
        }
      #endif
      else
        tft.add_bar(cx - mark / 2, cy - mark / 2, mark, mark, ubl_heat_color(z, zmax));
    }

    // Selected point: frame the whole cell
    const uint16_t fw = _MAX(6, cell_w - 2), fh = _MAX(6, cell_h - 2);
    tft.add_rectangle(point_x(x_plot) - fw / 2, point_y(y_plot) - fh / 2, fw, fh, COLOR_UBL);

    const xy_pos_t pos = { bedlevel.get_mesh_x(x_plot), bedlevel.get_mesh_y(y_plot) },
                   lpos = pos.asLogical();

    tft.canvas(UBL_COORDINATES_X, UBL_X_COORDINATE_Y, UBL_COORDINATES_W, MENU_ITEM_HEIGHT);
    tft.set_background(COLOR_BACKGROUND);
    tft_string.set(X_LBL);
    tft.add_text(0, MENU_TEXT_Y, COLOR_MENU_TEXT, tft_string);
    tft_string.set(ftostr52(lpos.x));
    tft_string.trim();
    tft.add_text(UBL_COORDINATES_W - tft_string.width(), MENU_TEXT_Y, COLOR_MENU_VALUE, tft_string);

    tft.canvas(UBL_COORDINATES_X, UBL_Y_COORDINATE_Y, UBL_COORDINATES_W, MENU_ITEM_HEIGHT);
    tft.set_background(COLOR_BACKGROUND);
    tft_string.set(Y_LBL);
    tft.add_text(0, MENU_TEXT_Y, COLOR_MENU_TEXT, tft_string);
    tft_string.set(ftostr52(lpos.y));
    tft_string.trim();
    tft.add_text(UBL_COORDINATES_W - tft_string.width(), MENU_TEXT_Y, COLOR_MENU_VALUE, tft_string);

    tft.canvas(UBL_COORDINATES_X, UBL_Z_COORDINATE_Y, UBL_COORDINATES_W, MENU_ITEM_HEIGHT);
    tft.set_background(COLOR_BACKGROUND);
    tft_string.set(Z_LBL);
    tft.add_text(0, MENU_TEXT_Y, COLOR_MENU_TEXT, tft_string);
    tft_string.set(isnan(bedlevel.z_values[x_plot][y_plot]) ? "-----" : ftostr43sign(bedlevel.z_values[x_plot][y_plot]));
    tft_string.trim();
    tft.add_text(UBL_COORDINATES_W - tft_string.width(), MENU_TEXT_Y, COLOR_MENU_VALUE, tft_string);

    #define UBL_TEXT_AREA_W (2 * UBL_CONTROL_OFFSET + 32)

    tft.canvas(UBL_GRID_X + (UBL_GRID_W - UBL_TEXT_AREA_W) / 2, UBL_GRID_Y + UBL_GRID_H + UBL_CONTROL_OFFSET + 16 - MENU_ITEM_HEIGHT / 2, UBL_TEXT_AREA_W, MENU_ITEM_HEIGHT);
    tft.set_background(COLOR_BACKGROUND);
    tft_string.set(ui8tostr3rj(x_plot));
    tft_string.trim();
    tft.add_text(tft_string.center(UBL_TEXT_AREA_W), MENU_TEXT_Y, COLOR_MENU_VALUE, tft_string);

    tft.canvas(UBL_GRID_X + UBL_GRID_W + UBL_CONTROL_OFFSET + 16 - UBL_TEXT_AREA_W / 2, UBL_GRID_Y + (UBL_GRID_H - MENU_ITEM_HEIGHT) / 2, UBL_TEXT_AREA_W, MENU_ITEM_HEIGHT);
    tft.set_background(COLOR_BACKGROUND);
    tft_string.set(ui8tostr3rj(y_plot));
    tft_string.trim();
    tft.add_text(tft_string.center(UBL_TEXT_AREA_W), MENU_TEXT_Y, COLOR_MENU_VALUE, tft_string);

    #if ENABLED(TOUCH_SCREEN)
      touch.clear();
      draw_menu_navigation = false;
      add_control(UBL_GRID_X + UBL_GRID_W + UBL_CONTROL_OFFSET,      UBL_GRID_Y + UBL_CONTROL_OFFSET,                   UBL,  (ENCODER_STEPS_PER_MENU_ITEM) * (GRID_MAX_POINTS_X), imgUp);
      add_control(UBL_GRID_X + UBL_GRID_W + UBL_CONTROL_OFFSET,      UBL_GRID_Y + UBL_GRID_H - UBL_CONTROL_OFFSET - 32, UBL, -(ENCODER_STEPS_PER_MENU_ITEM) * (GRID_MAX_POINTS_X), imgDown);
      add_control(UBL_GRID_X + UBL_CONTROL_OFFSET,                   UBL_GRID_Y + UBL_GRID_H + UBL_CONTROL_OFFSET,      UBL, -(ENCODER_STEPS_PER_MENU_ITEM), imgLeft);
      add_control(UBL_GRID_X + UBL_GRID_W - UBL_CONTROL_OFFSET - 32, UBL_GRID_Y + UBL_GRID_H + UBL_CONTROL_OFFSET,      UBL,   ENCODER_STEPS_PER_MENU_ITEM, imgRight);

      add_control(UBL_ACTION_X, UBL_ACTION_Y, CLICK, imgLeveling);
      add_control(NAVIGATION_BACK_X, NAVIGATION_BACK_Y, BACK, imgBack);
    #endif
  }
#endif // AUTO_BED_LEVELING_UBL

#endif // TFT_COLOR_UI
