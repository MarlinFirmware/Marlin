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

//
// First Time Setup
//

#include "../../inc/MarlinConfigPre.h"

#if ALL(HAS_MARLINUI_MENU, FIRST_TIME_SETUP)

#include "menu_item.h"
#include "../../feature/first_setup.h"
#include "../../gcode/queue.h"
#include "../../module/settings.h"
#include "../../MarlinCore.h"

static uint8_t step_index;
static SetupResult step_result;

static void menu_setup_step();
static void menu_setup_summary();

static FSTR_P step_name(const SetupStep s) {
  switch (s) {
    default:
    case SETUP_HOME:         return GET_TEXT_F(MSG_AUTO_HOME);
    case SETUP_PROBE_OFFSET: return GET_TEXT_F(MSG_PROBE_WIZARD);
  }
}

// Go to the next step that needs attention, or to the summary
static void goto_open_step(const uint8_t index) {
  step_index = first_setup.next_open(index);
  step_result = SETUP_NOT_RUN;
  ui.currentScreen = nullptr;             // Let one step follow another on the same screen
  ui.goto_screen(step_index < first_setup.count() ? menu_setup_step : menu_setup_summary);
}

// Leave a step that was passed or skipped. Save now so the setup can resume after a reset.
static void leave_step() {
  (void)settings.save();
  goto_open_step(step_index + 1);
}

// Leave the setup, to be offered again at the next startup
static void setup_later() {
  if (first_setup.passed(first_setup.step(step_index))) (void)settings.save();
  ui.return_to_status();
}

static void setup_done() {
  first_setup.state.onboarding_done = true;
  ui.store_settings();
  ui.return_to_status();
}

// Wait for the G-code of a step to finish
static void setup_wait_screen() {
  ui.defer_status_screen();
  _lcd_draw_homing();
  ui.refresh(LCDVIEW_CALL_REDRAW_NEXT);   // Keep polling

  if (!first_setup.running()) {
    step_result = first_setup.finish(first_setup.step(step_index));
    ui.goto_screen(menu_setup_step);
  }
}

static void run_step() {
  const SetupStep s = first_setup.step(step_index);
  #if ENABLED(PROBE_OFFSET_WIZARD)
    if (s == SETUP_PROBE_OFFSET) {
      ui.push_current_screen();           // The wizard goes back to this step
      goto_probe_offset_wizard();
      return;
    }
  #endif
  if (first_setup.start(s)) ui.goto_screen(setup_wait_screen);
}

static void menu_setup_step() {
  ui.defer_status_screen();
  const SetupStep s = first_setup.step(step_index);
  const bool passed = first_setup.passed(s);

  START_MENU();

  STATIC_ITEM_F(step_name(s), SS_CENTER|SS_INVERT);

  if (step_result == SETUP_FAILED) STATIC_ITEM(MSG_SETUP_FAILED);
  else if (passed) STATIC_ITEM(MSG_PROGRESS_OK, SS_CENTER);

  if (passed) ACTION_ITEM(MSG_BUTTON_NEXT, leave_step);
  if (!marlin.printer_busy()) ACTION_ITEM(MSG_SETUP_RUN, run_step);
  if (!passed) ACTION_ITEM(MSG_BUTTON_SKIP, []{
    first_setup.set_skipped(first_setup.step(step_index));
    leave_step();
  });
  ACTION_ITEM(MSG_SETUP_LATER, setup_later);

  END_MENU();
}

static void menu_setup_summary() {
  ui.defer_status_screen();

  START_MENU();
  STATIC_ITEM(MSG_FIRST_SETUP, SS_CENTER|SS_INVERT);
  for (uint8_t i = 0; i < first_setup.count(); ++i) {
    const SetupStep s = first_setup.step(i);
    PGM_P const state = first_setup.passed(s) ? GET_TEXT(MSG_PROGRESS_OK) : GET_TEXT(MSG_BUTTON_SKIP);
    PSTRING_ITEM_F_P(step_name(s), state, SS_FULL);
  }
  ACTION_ITEM(MSG_BUTTON_DONE, setup_done);
  END_MENU();
}

void menu_first_setup() {
  ui.defer_status_screen();

  START_MENU();
  STATIC_ITEM(MSG_FIRST_SETUP, SS_CENTER|SS_INVERT);
  ACTION_ITEM(MSG_BUTTON_CONTINUE, []{ goto_open_step(0); });
  ACTION_ITEM(MSG_SETUP_LATER, ui.return_to_status);
  ACTION_ITEM(MSG_SETUP_SKIP_ALL, setup_done);
  END_MENU();
}

// Run the setup again from the beginning, now or (if left for later) at the next startup
void restart_first_setup() {
  first_setup.reset();
  (void)settings.save();
  ui.goto_screen(menu_first_setup);
}

/**
 * Offer the setup once per startup. Wait for the Status Screen so that any other
 * startup screen (e.g., touch calibration, password) is dealt with first.
 */
void check_first_setup() {
  static bool checked; // = false
  if (checked || !marlin.isRunning() || !ui.on_status_screen()) return;
  if (queue.has_commands_queued() || marlin.printer_busy()) return;
  checked = true;
  if (first_setup.pending()) ui.goto_screen(menu_first_setup);
}

#endif // HAS_MARLINUI_MENU && FIRST_TIME_SETUP
