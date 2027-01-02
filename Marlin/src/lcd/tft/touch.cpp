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

#include "../../inc/MarlinConfig.h"

#if ENABLED(TOUCH_SCREEN)

#include "touch.h"

#include "../marlinui.h"  // for ui methods
#include "../menu/menu_item.h" // for MSG_FIRST_FAN_SPEED

#include "../../module/temperature.h"
#include "../../module/planner.h"

#if ENABLED(AUTO_BED_LEVELING_UBL)
  #include "../../feature/bedlevel/bedlevel.h"
#endif

#include "tft.h"

#if ENABLED(NOVIN3DP_GALAXY_UI)
  #include "galaxy/gx_core.h"
#endif

Touch touch;

bool Touch::enabled = true;
int16_t Touch::x, Touch::y;
touch_control_t Touch::controls[];
touch_control_t *Touch::current_control;
touch_event_t Touch::touch_event;
uint16_t Touch::controls_count;
millis_t Touch::next_touch_ms = 0,
         Touch::repeat_delay;
MTimeout24 Touch::hold_timer, Touch::nada_timer;
bool Touch::repeat_started; // = false
TouchControlType Touch::touch_control_type = NONE;
#if HAS_DISPLAY_SLEEP
  MTimeout24 Touch::sleep_timer, Touch::wake_lockout;
  bool Touch::sleeping; // = false
#endif

// Called again by reinit_lcd(), so don't reset calibration here. That would
// discard the values loaded from EEPROM. See MarlinSettings::reset().
void Touch::init() {
  reset();
  io.init();
  TERN_(HAS_DISPLAY_SLEEP, wakeUp());
  enable();
}

void Touch::add_control(TouchControlType type, uint16_t x, uint16_t y, uint16_t width, uint16_t height, intptr_t data, int32_t index) {
  if (controls_count == MAX_CONTROLS) return;

  controls[controls_count].type = type;
  controls[controls_count].x = x;
  controls[controls_count].y = y;
  controls[controls_count].width = width;
  controls[controls_count].height = height;
  controls[controls_count].data = data;
  controls[controls_count].index = index;
  controls_count++;
}

void Touch::idle() {
  if (!enabled) return;

  // Return if Touch::idle is called within the same millisecond
  const millis_t now = millis();
  if (now == next_touch_ms) return;
  next_touch_ms = now;

  // Get the point where the screen is touched
  int16_t _x, _y;
  const bool is_touched = get_point(&_x, &_y);

  // If no touch is occurring then reset all touch info and exit
  if (!is_touched) {
    x = y = 0;
    current_control = nullptr;
    nada_timer.cancel();
    touch_control_type = NONE;
    hold_timer.cancel();
    repeat_delay = MINIMUM_HOLD_TIME;
    repeat_started = false;
    return;
  }

  // A new touch or a drag...

  #if HAS_DISPLAY_SLEEP
    // Ignore the touch that woke the display, and contact for a moment after
    if (wake_lockout.pending(now)) return;
  #endif

  #if HAS_RESUME_CONTINUE
    // UI is waiting for a click anywhere?
    if (marlin.wait_for_user) {
      touch_control_type = CLICK;
      ui.lcd_clicked = true;
      if (ui.external_control) marlin.user_resume();
      return;
    }
  #endif

  ui.reset_status_timeout(now);

  // If nada_timer is running, a touch outside of controls is being held down.
  // With TOUCH_SCREEN_CALIBRATION a long hold (2.5s by default) opens to the calibration screen.
  // As long as this non-action touch is still held down, return.
  if (nada_timer.enabled()) {
    #if ENABLED(TOUCH_SCREEN_CALIBRATION)
      if (touch_control_type == NONE && nada_timer.elapsed(now) && ui.on_status_screen())
        ui.goto_screen(touch_screen_calibration);
    #endif
    return;
  }

  // First time touched, ignore the control for a tiny interval as a debounce
  if (!hold_timer.enabled()) hold_timer.start(MINIMUM_HOLD_TIME, now);

  // For a held control ignore the continuing touch until time elapses
  // to prevent spamming controls.
  // This timestamp will be updated as controls are held down.
  if (hold_timer.pending(now)) return;

  // Was a previous point recorded? Then we are dragging, maybe in a control.
  if (x != 0 && y != 0) {
    // If a control was set by hold() keep sliding it until its bounds are exited
    if (current_control) {
      if (WITHIN(x, current_control->x - FREE_MOVE_RANGE, current_control->x + current_control->width + FREE_MOVE_RANGE) && WITHIN(y, current_control->y - FREE_MOVE_RANGE, current_control->y + current_control->height + FREE_MOVE_RANGE)) {
        LIMIT(x, current_control->x, current_control->x + current_control->width);
        LIMIT(y, current_control->y, current_control->y + current_control->height);
        touch(current_control);
      }
      else
        current_control = nullptr;
    }
    else {
      // Initiate a touch on the first control containing the touch position.
      // If this is a button the touch initiates the action on the button.
      // TODO: Apply standard UI practice for Tap events:
      //  - Take a short press-and-release as a Tap.
      //  - If more taps occur before "tap detect time" elapses, increment taps counter.
      //  - When "tap detect time" elapses activate the button, sending the number of taps.
      for (uint16_t i = 0; i < controls_count; ++i) {
        auto &c = controls[i];
        if ((WITHIN(x, c.x, c.x + c.width) && WITHIN(y, c.y, c.y + c.height)) || TERN0(TOUCH_SCREEN_CALIBRATION, c.type == CALIBRATE)) {
          touch_control_type = c.type;
          #if ALL(NOVIN3DP_GALAXY_UI, GALAXY_TOUCH_BEEP)
            if (c.type != CALIBRATE) gx_touch_beep();  // One beep per new touch, not on auto-repeat
          #endif
          touch(&c);
          break;
        }
      }
    }

    if (!current_control) nada_timer.start(TERN(TOUCH_SCREEN_CALIBRATION, TOUCH_SCREEN_HOLD_TO_CALIBRATE_MS, 0), now);
  }

  // Update previous point in continuing touch or drag
  x = _x;
  y = _y;
}

// Handle a touch, repeat-touch, or drag in a control
void Touch::touch(touch_control_t * const control) {
  switch (control->type) {

    #if ENABLED(TOUCH_SCREEN_CALIBRATION)
      // During touch calibration just intercept the whole screen
      case CALIBRATE:
        if (touch_calibration.handleTouch(x, y)) ui.refresh();
        break;
    #endif

    // A control that activates a menu item screen
    case MENU_SCREEN: ui.goto_screen(screenFunc_t(control->data)); break;

    // Back Control
    case BACK: ui.goto_previous_screen(); break;

    // Set the encoder position to highlight the menu item but not activate it
    case MENU_ITEM:
      TERN_(HAS_SLIDER_ITEM, MenuItem_slider::end_edit());
      ui.encoderPosition = control->data * (ENCODER_STEPS_PER_MENU_ITEM);
      ui.refresh();
      break;

    // Move encoder to a menu item and simulate a click.
    // Highlighted menu items have this type to indicate a touch will activate it.
    case MENU_CLICK:
      #if ENABLED(SINGLE_TOUCH_NAVIGATION)
        #if HAS_SLIDER_ITEM
          // A touch on another line: the encoder is no longer adjusting a menu slider
          if (ui.encoderPosition != uint32_t(control->data) * (ENCODER_STEPS_PER_MENU_ITEM)) MenuItem_slider::end_edit();
        #endif
        ui.encoderPosition = control->data * (ENCODER_STEPS_PER_MENU_ITEM);
      #endif
      // Effectively ignore the touch until it is released
      hold_timer.start(2000, next_touch_ms);
      // fall thru

    // Tap to Continue. e.g., Anywhere on the whole screen.
    case CLICK: ui.lcd_clicked = true; break;

    // Tap on button with 'true' selection
    case CONFIRM: ui.encoderPosition = 1; ui.selection = true; ui.lcd_clicked = true; break;
    // Tap on butto with 'false' selection
    case CANCEL_ITEM: ui.encoderPosition = 0; ui.selection = false; ui.lcd_clicked = true; break;

    // Specifically, Click to Continue
    #if HAS_RESUME_CONTINUE
      case RESUME_CONTINUE: marlin.user_resume(); break;
    #endif

    // Page Up button
    case PAGE_UP:
      TERN_(HAS_SLIDER_ITEM, MenuItem_slider::end_edit());
      menuTopIndex = menuTopIndex > LCD_HEIGHT ? menuTopIndex - LCD_HEIGHT : 0;
      ui.encoderPosition = ui.encoderPosition > (LCD_HEIGHT) * (ENCODER_STEPS_PER_MENU_ITEM) ? ui.encoderPosition - (LCD_HEIGHT) * (ENCODER_STEPS_PER_MENU_ITEM) : 0;
      ui.refresh();
      break;
    // Page Down button
    case PAGE_DOWN:
      TERN_(HAS_SLIDER_ITEM, MenuItem_slider::end_edit());
      menuTopIndex = (menuTopIndex + 2 * LCD_HEIGHT < screen_items) ? menuTopIndex + LCD_HEIGHT : screen_items - LCD_HEIGHT;
      ui.encoderPosition = ui.encoderPosition + (LCD_HEIGHT) * (ENCODER_STEPS_PER_MENU_ITEM) < uint32_t(screen_items) * (ENCODER_STEPS_PER_MENU_ITEM) ? ui.encoderPosition + (LCD_HEIGHT) * (ENCODER_STEPS_PER_MENU_ITEM) : screen_items * (ENCODER_STEPS_PER_MENU_ITEM);
      ui.refresh();
      break;

    // A slider is held until the touch ends, no repeat delay
    case SLIDER:
      hold(control);
      ui.encoderPosition = (x - control->x) * control->data / control->width;
      break;

    #if HAS_SLIDER_ITEM
      // A slider on a menu line is held like the edit screen slider.
      // Select the line, which takes the value on the next draw.
      case MENU_SLIDER:
        hold(control);
        MenuItem_slider::set_touch(control->data, int32_t(x - control->x) * 255 / control->width);
        break;
    #endif

    // Increase / Decrease controls repeat after the pre-delay, then accelerate
    case INCREASE: {
      hold(control, TOUCH_REPEAT_DELAY, true);
      const int32_t step = control->data > 0 ? control->data : 1;
      if (ui.external_control) {
        TERN_(AUTO_BED_LEVELING_UBL, bedlevel.encoder_diff += step);
      }
      else
        ui.encoderPosition += step;
    } break;

    case DECREASE: {
      hold(control, TOUCH_REPEAT_DELAY, true);
      const int32_t step = control->data > 0 ? control->data : 1;
      if (ui.external_control) {
        TERN_(AUTO_BED_LEVELING_UBL, bedlevel.encoder_diff -= step);
      }
      else
        ui.encoderPosition -= step; // Relative screens (Move, Babystep) need negative steps. Edit screens constrain.
    } break;

    // Other controls behave like menu items

    case HEATER: {
      const int8_t heater = control->data;
      ui.clear_for_drawing();
      switch (heater) {
        default: // Hotend
          #if HAS_HOTEND
            #define HOTEND_HEATER(N) TERN0(HAS_MULTI_HOTEND, N)
            TERN_(HAS_MULTI_HOTEND, MenuItemBase::itemIndex = heater);
            editable.celsius = thermalManager.degTargetHotend(HOTEND_HEATER(heater));
            MenuItem_int3::action(GET_TEXT_F(TERN(HAS_MULTI_HOTEND, MSG_NOZZLE_N, MSG_NOZZLE)),
              &editable.celsius, 0, thermalManager.hotend_max_target(HOTEND_HEATER(heater)),
              []{ thermalManager.setTargetHotend(editable.celsius, HOTEND_HEATER(MenuItemBase::itemIndex)); }
            );
          #endif
          break;

        #if HAS_HEATED_BED
          case H_BED:
            MenuItem_int3::action(GET_TEXT_F(MSG_BED), &thermalManager.temp_bed.target, 0, BED_MAX_TARGET, thermalManager.start_watching_bed);
            break;
        #endif

        #if HAS_HEATED_CHAMBER
          case H_CHAMBER:
            MenuItem_int3::action(GET_TEXT_F(MSG_CHAMBER), &thermalManager.temp_chamber.target, 0, CHAMBER_MAX_TARGET, thermalManager.start_watching_chamber);
           break;
        #endif

        #if HAS_COOLER
          case H_COOLER:
            MenuItem_int3::action(GET_TEXT_F(MSG_COOLER), &thermalManager.temp_cooler.target, 0, COOLER_MAX_TARGET, thermalManager.start_watching_cooler);
           break;
        #endif

      } // switch

    } break;

    #if HAS_FAN
      case FAN: {
        ui.clear_for_drawing();
        editable.uint8 = fans[0].speed;
        MenuItem_percent::action(GET_TEXT_F(MSG_FIRST_FAN_SPEED), &editable.uint8, 0, 255, []{
          thermalManager.set_fan_speed(0, editable.uint8);
          TERN_(LASER_SYNCHRONOUS_M106_M107, planner.buffer_sync_block(BLOCK_BIT_SYNC_FANS));
        });
      } break;
    #endif

    case FEEDRATE:
      ui.clear_for_drawing();
      MenuItem_int3::action(GET_TEXT_F(MSG_SPEED), &motion.feedrate_percentage, SPEED_EDIT_MIN, SPEED_EDIT_MAX);
      break;

    #if HAS_EXTRUDERS
      case FLOWRATE:
        ui.clear_for_drawing();
        MenuItemBase::itemIndex = control->data;
        MenuItem_int3::action(GET_TEXT_F(TERN(HAS_MULTI_EXTRUDER, MSG_FLOW_N, MSG_FLOW)),
          &planner.flow_percentage[MenuItemBase::itemIndex], FLOW_EDIT_MIN, FLOW_EDIT_MAX,
          []{ planner.refresh_e_factor(MenuItemBase::itemIndex); }
        );
        break;
    #endif

    case STOP:
      ui.goto_screen([]{
        MenuItem_confirm::select_screen(GET_TEXT_F(MSG_BUTTON_STOP),
          GET_TEXT_F(MSG_BACK), ui.abort_print, ui.goto_previous_screen,
          GET_TEXT_F(MSG_STOP_PRINT), FSTR_P(nullptr), FPSTR("?"));
        });
      break;

    #if ENABLED(AUTO_BED_LEVELING_UBL)
      case UBL:
        hold(control, UBL_REPEAT_DELAY);
        ui.encoderPosition += control->data;
        break;
    #endif

    // TODO: TOUCH could receive data to pass to the callback
    case BUTTON: (screenFunc_t(control->data))(); break;
    case CALLBACK:
      touch_event.index = control->index;
      (touch_handler_t(control->data))(&touch_event);
      break;

    #if ENABLED(NOVIN3DP_GALAXY_UI)
      case GX_ACTION:
        if (control->data & GX_REPEAT) hold(control, TOUCH_REPEAT_DELAY, true);
        gx_touch(uint16_t(control->data & ~GX_REPEAT));
        break;
      case GX_SLIDER:
        hold(control);   // Keep tracking the finger until the touch ends
        gx_slider(uint8_t(control->data), uint16_t(uint32_t(constrain(x - int16_t(control->x), 0, int16_t(control->width))) * 1000UL / control->width));
        break;
    #endif

    default: break;
  }
}

//
// Set the control as "held" until the touch is released
//
// The first repeat waits TOUCH_REPEAT_PRE_DELAY so a deliberate tap doesn't
// immediately run away; subsequent repeats use 'delay'. This mirrors keyboard
// key-repeat: a long wait, then a steady fast interval.
//
// With 'accelerate' the interval ramps down by FAST_REPEAT_DECREMENT on each
// repeat (never below MIN_REPEAT_DELAY) so a long hold speeds up.
//
void Touch::hold(touch_control_t * const control, const millis_t delay/*=0*/, const bool accelerate/*=false*/) {
  current_control = control;
  if (delay) {
    if (!repeat_started) {
      // First activation of this control: wait out the pre-repeat delay before
      // repeating at all. Not clamped to MIN_REPEAT_DELAY -- that floor exists
      // for accelerating controls and would defeat the pre-delay entirely.
      repeat_started = true;
      repeat_delay = TOUCH_REPEAT_PRE_DELAY;
    }
    else if (accelerate) {
      // Ramp down from the previous interval, but the pre-delay is not an
      // interval, so the first accelerated repeat starts from 'delay'.
      const millis_t prev = repeat_delay == TOUCH_REPEAT_PRE_DELAY ? delay : repeat_delay;
      repeat_delay = prev > millis_t(MIN_REPEAT_DELAY) + (FAST_REPEAT_DECREMENT)
                   ? prev - (FAST_REPEAT_DECREMENT) : millis_t(MIN_REPEAT_DELAY);
    }
    else
      repeat_delay = _MAX(delay, millis_t(MIN_REPEAT_DELAY));

    hold_timer.start(repeat_delay, next_touch_ms);
  }
  ui.refresh();
}

bool Touch::get_point(int16_t * const x, int16_t * const y) {
  #if ANY(TFT_TOUCH_DEVICE_XPT2046, TFT_TOUCH_DEVICE_GT911)
    const bool is_touched = TOUCH_PORTRAIT == _TOUCH_ORIENTATION ? io.getRawPoint(y, x) : io.getRawPoint(x, y);
  #endif
  #if ENABLED(TFT_TOUCH_DEVICE_XPT2046)
    #if ENABLED(TOUCH_SCREEN_CALIBRATION)
      if (is_touched && TOUCH_ORIENTATION_NONE != _TOUCH_ORIENTATION) {
        *x = int16_t((int32_t(*x) * _TOUCH_CALIBRATION_X) >> 16) + _TOUCH_OFFSET_X;
        *y = int16_t((int32_t(*y) * _TOUCH_CALIBRATION_Y) >> 16) + _TOUCH_OFFSET_Y;
      }
    #else
      *x = uint16_t((uint32_t(*x) * _TOUCH_CALIBRATION_X) >> 16) + _TOUCH_OFFSET_X;
      *y = uint16_t((uint32_t(*y) * _TOUCH_CALIBRATION_Y) >> 16) + _TOUCH_OFFSET_Y;
    #endif
  #endif

  #if HAS_DISPLAY_SLEEP
    if (is_touched)
      wakeUp();
    else if (!isSleeping() && sleep_timer.expiring() && ui.on_status_screen())
      sleepTimeout();
  #endif

  return is_touched;
}

#if HAS_DISPLAY_SLEEP

  void Touch::sleepTimeout() {
    #if HAS_LCD_BRIGHTNESS
      ui.set_brightness(0);
    #elif PIN_EXISTS(TFT_BACKLIGHT)
      WRITE(TFT_BACKLIGHT_PIN, LOW);
    #endif
    sleeping = true;
    sleep_timer.cancel();
  }
  void Touch::wakeUp() {
    if (isSleeping()) {
      #if HAS_LCD_BRIGHTNESS
        ui.set_brightness(ui.brightness);
      #elif PIN_EXISTS(TFT_BACKLIGHT)
        WRITE(TFT_BACKLIGHT_PIN, HIGH);
      #endif
      wake_lockout.start(100);
      safe_delay(20);
    }
    sleeping = false;
    if (ui.sleep_timeout_minutes) sleep_timer.start(MIN_TO_MS(ui.sleep_timeout_minutes)); else sleep_timer.cancel();
  }

  bool MarlinUI::display_is_asleep() { return touch.isSleeping(); }
  void MarlinUI::sleep_display(const bool sleep/*=true*/) {
    if (!sleep) touch.wakeUp();
  }

#endif // HAS_DISPLAY_SLEEP

#if HAS_SIM_TOUCH_RECTS

  /**
   * Simulator only: As the last stage of drawing a screen, send the touch control
   * rectangles to the simulated panel so MarlinSimUI can overlay them on the screen.
   * Sent with a custom panel command, only when the set of rectangles changes:
   *   0xF5, count (16 bit), then x, y, width, height (16 bit each) per control.
   * All values are big-endian bytes, like the CASET / RASET parameters.
   */
  void Touch::sim_touch_rects() {
    static uint32_t last_hash = 0;
    uint32_t hash = 2166136261UL ^ controls_count;   // FNV-1a over the geometry
    for (uint16_t i = 0; i < controls_count; ++i) {
      const touch_control_t &c = controls[i];
      for (const uint16_t v : { c.x, c.y, c.width, c.height }) hash = (hash ^ v) * 16777619UL;
    }
    if (hash == last_hash) return;
    last_hash = hash;

    auto send16 = [](const uint16_t v) { TFT_IO::writeData(v >> 8); TFT_IO::writeData(v & 0xFF); };
    TFT_IO::dataTransferBegin(DATASIZE_8BIT);
    TFT_IO::writeReg(0xF5);
    send16(controls_count);
    for (uint16_t i = 0; i < controls_count; ++i) {
      const touch_control_t &c = controls[i];
      send16(c.x); send16(c.y); send16(c.width); send16(c.height);
    }
    TFT_IO::dataTransferEnd();
  }

#endif // HAS_SIM_TOUCH_RECTS

bool MarlinUI::touch_pressed() {
  return touch.is_clicked();
}

#endif // TOUCH_SCREEN
