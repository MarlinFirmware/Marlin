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

#include "../../inc/MarlinConfigPre.h"

#if HAS_MARLINUI_MENU

#include "menu_item.h"
#include "../../module/planner.h"
#include "../../module/motion.h"
#include "../../module/printcounter.h"
#include "../../module/temperature.h"
#include "../../gcode/queue.h"

#if HAS_SOUND
  #include "../../libs/buzzer.h"
#endif

#if ENABLED(BABYSTEP_ZPROBE_OFFSET)
  #include "../../module/probe.h"
#endif

#if HAS_LEVELING
  #include "../../feature/bedlevel/bedlevel.h"
#endif

////////////////////////////////////////////
///////////// Global Variables /////////////
////////////////////////////////////////////

#if HAS_LEVELING && ANY(LCD_BED_TRAMMING, PROBE_OFFSET_WIZARD, X_AXIS_TWIST_COMPENSATION)
  bool menu_leveling_was_active; // = false
#endif
#if ANY(PROBE_MANUALLY, MESH_BED_LEVELING, X_AXIS_TWIST_COMPENSATION)
  uint8_t manual_probe_index; // = 0
#endif

// Menu Navigation
int8_t menuTopIndex, menuIndex, screen_items;

typedef struct {
  screenFunc_t menu_function;     // The screen's function
  uint32_t encoder_position;      // The position of the encoder
  int8_t top_line, items;         // The amount of scroll, and the number of items
  #if HAS_SCREEN_TIMEOUT
    bool sticky;                  // The screen is sticky
  #endif
} menuPosition;
menuPosition screen_history[6];
uint8_t screen_history_depth = 0;

int8_t MenuItemBase::itemIndex;         // Index number for draw and action
FSTR_P MenuItemBase::itemStringF;       // A string for substitution
const char *MenuItemBase::itemStringC;
chimera_t editable;                     // Value Editing

// Menu Edit Items
FSTR_P       MenuEditItemBase::editLabel;
void*        MenuEditItemBase::editValue;
int32_t      MenuEditItemBase::minEditValue,
             MenuEditItemBase::maxEditValue;
screenFunc_t MenuEditItemBase::callbackFunc;
bool         MenuEditItemBase::liveEdit;

#if ENABLED(TFT_COLOR_UI)
  #if ENABLED(TOUCH_SCREEN)
    float    MenuEditItemBase::valueStep;
  #endif
  intptr_t   MenuEditItemBase::valueToString;
  bool       MenuEditItemBase::itemEdit; // = false
#endif

#if HAS_SLIDER_ITEM
  bool         MenuItem_slider::editing; // = false
  int16_t      MenuItem_slider::edit_diff;
  screenFunc_t MenuItem_slider::callbackFunc;
  #if ANY(TOUCH_SCREEN, HAS_TOUCH_BUTTONS)
    int16_t    MenuItem_slider::touch_value = -1;
    int8_t     MenuItem_slider::touch_line;
  #endif
  #if HAS_TOUCH_BUTTONS
    uint8_t    MenuItem_slider::row_x[LCD_HEIGHT],
               MenuItem_slider::row_w[LCD_HEIGHT];
    bool       MenuItem_slider::touched; // = false
  #endif
#endif

////////////////////////////////////////////
//////// Menu Navigation & History /////////
////////////////////////////////////////////

void MarlinUI::return_to_status() { goto_screen(status_screen); }

void MarlinUI::push_current_screen() {
  if (screen_history_depth < COUNT(screen_history))
    screen_history[screen_history_depth++] = { currentScreen, encoderPosition, menuTopIndex, screen_items OPTARG(HAS_SCREEN_TIMEOUT, screen_is_sticky()) };
}

void MarlinUI::_goto_previous_screen(TERN_(TURBO_BACK_MENU_ITEM, const bool is_back/*=false*/)) {
  IF_DISABLED(TURBO_BACK_MENU_ITEM, constexpr bool is_back = false);
  if (screen_history_depth > 0) {
    menuPosition &sh = screen_history[--screen_history_depth];
    goto_screen(sh.menu_function,
      is_back ? 0 : sh.encoder_position,
      is_back ? 0 : sh.top_line,
      sh.items
    );
    defer_status_screen(TERN_(HAS_SCREEN_TIMEOUT, sh.sticky));
  }
  else
    return_to_status();
}

////////////////////////////////////////////
/////////// Menu Editing Actions ///////////
////////////////////////////////////////////

// All Edit Screens run the same way, but `draw_edit_screen` is implementation-specific
void MenuEditItemBase::edit_screen(strfunc_t strfunc, loadfunc_t loadfunc) {
  // Use the edit screen button repeat interval
  TERN_(HAS_BUTTON_REPEAT, ui.repeat_delay = BUTTON_DELAY_EDIT);
  // Constrain ui.encoderPosition to 0 ... maxEditValue (calculated in encoder steps)
  ui.encoderPosition = constrain(int32_t(ui.encoderPosition), 0, maxEditValue);
  // If drawing is flagged then redraw the (whole) edit screen
  if (ui.should_draw())
    draw_edit_screen(strfunc(ui.encoderPosition + minEditValue));
  // If there was a click or "live editing" and encoder moved...
  if (ui.lcd_clicked || (liveEdit && ui.should_draw())) {
    // Pass the editValue pointer to the loadfunc along with the encoder plus min
    if (editValue) loadfunc(editValue, ui.encoderPosition + minEditValue);
    // If a callbackFunc was set, call it for click or always for "live editing"
    if (callbackFunc && (liveEdit || ui.lcd_clicked)) (*callbackFunc)();
    // Use up the click to finish editing and go to the previous screen
    if (ui.use_click()) ui.goto_previous_screen();
  }
}

// Going to an edit screen sets up some persistent values first
#if HAS_SLIDER_ITEM

  // The encoder adjusts the selected slider, and the selection stays on its line
  void MenuItem_slider::update() {
    #if HAS_TOUCH_BUTTONS
      if (ui.first_page) ZERO(row_w);
    #endif
    if (!editing) return;
    const int32_t line_pos = menuIndex * (ENCODER_STEPS_PER_MENU_ITEM),
                  diff = int32_t(ui.encoderPosition) - line_pos;
    if (diff) {
      ui.encoderPosition = line_pos;
      edit_diff += diff;
    }
  }

  void MenuItem_slider::end_edit() {
    if (editing) {
      editing = false;
      ui.enable_encoder_multiplier(false);
      if (callbackFunc) (*callbackFunc)();
    }
  }

  #if ANY(TOUCH_SCREEN, HAS_TOUCH_BUTTONS)
    void MenuItem_slider::set_touch(const int8_t line, const int16_t value) {
      end_edit();
      touch_line = line;
      touch_value = constrain(value, 0, 255);
      ui.encoderPosition = line * (ENCODER_STEPS_PER_MENU_ITEM);
      ui.refresh(LCDVIEW_REDRAW_NOW);
    }
  #endif

  bool MenuItem_slider::item(const slider_type_t * const ptype, const bool sel, const uint8_t row, FSTR_P const fstr,
    void * const ptr, const int32_t minv, const int32_t maxv, const screenFunc_t callback, const bool live
  ) {
    slider_type_t type;
    memcpy_P(&type, ptype, sizeof(type));
    int32_t enc = constrain(type.value_enc(ptr), minv, maxv);
    if (sel) {
      bool changed = false, done = live;
      #if ANY(TOUCH_SCREEN, HAS_TOUCH_BUTTONS)
        if (touch_value >= 0 && touch_line == menuIndex) {
          enc = minv + ((maxv - minv) * touch_value + 127) / 255;
          touch_value = -1;
          changed = done = true;
        }
      #endif
      if (editing && edit_diff) {
        enc = constrain(enc + edit_diff, minv, maxv);
        edit_diff = 0;
        changed = true;
      }
      if (changed) {
        type.load(ptr, enc);
        if (done && callback) (*callback)();
      }
      if (ui.use_click()) {
        if (editing)
          end_edit();
        else {
          editing = true;
          edit_diff = 0;
          callbackFunc = live ? nullptr : callback;
          ui.encoderPosition = menuIndex * (ENCODER_STEPS_PER_MENU_ITEM);
          ui.enable_encoder_multiplier(true);
        }
      }
      // The menu direction may be reversed. Values always go up clockwise.
      if (editing) ui.encoder_direction_normal();
    }
    if (ui.should_draw())
      draw(sel, row, fstr, type.value_str(ptr), maxv > minv ? (enc - minv) * 255 / (maxv - minv) : 0, sel && editing);
    return false;
  }

  #if !(HAS_MARLINUI_HD44780 || HAS_MARLINUI_U8GLIB || (ENABLED(TFT_COLOR_UI) && DISABLED(NOVIN3DP_GALAXY_UI)))
    // Displays with no slider drawing show the value, marked while it is adjusted
    void MenuItem_slider::draw(const bool sel, const uint8_t row, FSTR_P const ftpl, const char * const value, const uint8_t, const bool edit) {
      if (edit) {
        MString<12> str('<', value, '>');
        MenuEditItemBase::draw(sel, row, ftpl, str);
      }
      else
        MenuEditItemBase::draw(sel, row, ftpl, value);
    }
  #endif

#endif // HAS_SLIDER_ITEM

void MenuEditItemBase::goto_edit_screen(
    FSTR_P const el       // Edit label
  , void * const ev       // Edit value pointer
  , const int32_t minv    // Encoder minimum
  , const int32_t maxv    // Encoder maximum
  OPTARG(TFT_COLOR_UI, intptr_t to_string)  // Value-to-string conversion function
  OPTARG(TFT_COLOR_TOUCH, const float step) // Encoder units per displayed unit
  , const uint32_t ep     // Initial encoder value
  , const screenFunc_t cs // MenuItem_type::draw_edit_screen => MenuEditItemBase::edit()
  , const screenFunc_t cb // Callback after edit
  , const bool le         // Flag to call cb() during editing
) {
  TERN_(HAS_TOUCH_BUTTONS, ui.on_edit_screen = true);
  ui.screen_changed = true;
  ui.push_current_screen();
  ui.refresh();
  editLabel = el;
  editValue = ev;
  minEditValue = minv;
  maxEditValue = maxv;
  TERN_(TFT_COLOR_UI, valueToString = to_string);
  TERN_(TFT_COLOR_TOUCH, valueStep = step);
  TERN_(TFT_COLOR_TOUCH, reset_edit_screen_state());
  ui.encoderPosition = ep;
  ui.currentScreen = cs;
  callbackFunc = cb;
  liveEdit = le;
}

/**
 * The item on the current line: act on a click, then draw the item unless the screen changed.
 * Each kind of item has one copy of this code, shared by all the menus. Return true if it was clicked.
 *
 * An action that stays on the same screen can add, remove, or rename items. Lines already drawn
 * would be left stale, so clear the screen and draw it all again.
 */
#define MENU_ITEM_BODY(V...) do{              \
    const bool clicked = sel && ui.use_click(); \
    if (clicked) {                              \
      action(fstr, ##V);                        \
      if (ui.screen_changed) return true;       \
      ui.refresh();                             \
    }                                           \
    if (ui.should_draw()) draw(sel, row, fstr, ##V); \
    return clicked;                             \
  }while(0)

bool MenuItem_back::item(const bool sel, const uint8_t row, FSTR_P const fstr) { MENU_ITEM_BODY(); }
bool MenuItem_submenu::item(const bool sel, const uint8_t row, FSTR_P const fstr, const screenFunc_t func) { MENU_ITEM_BODY(func); }
bool MenuItem_function::item(const bool sel, const uint8_t row, FSTR_P const fstr, const menuAction_t func) { MENU_ITEM_BODY(func); }
bool MenuItem_gcode::item(const bool sel, const uint8_t row, FSTR_P const fstr, FSTR_P const fgcode) { MENU_ITEM_BODY(fgcode); }
bool MenuItem_command::item(const bool sel, const uint8_t row, FSTR_P const fstr, FSTR_P const fgcode) { MENU_ITEM_BODY(fgcode); }
bool MenuItem_bool::item(const bool sel, const uint8_t row, FSTR_P const fstr, bool * const ptr, const screenFunc_t callbackFunc/*=nullptr*/) { MENU_ITEM_BODY(ptr, callbackFunc); }

// An edit item on the current line: go to its edit screen on a click, otherwise draw it
bool MenuEditItemBase::item(const edit_type_t * const ptype, const bool sel, const uint8_t row, FSTR_P const fstr,
  void * const ptr, const int32_t minv, const int32_t maxv, const screenFunc_t callback, const bool live
) {
  edit_type_t type;
  memcpy_P(&type, ptype, sizeof(type));
  if (sel && ui.use_click()) {
    goto_edit_screen(
        fstr                        // Edit label
      , ptr                         // Edit value pointer
      , minv                        // Encoder min
      , maxv - minv                 // Encoder max
      OPTARG(TFT_COLOR_UI, intptr_t(type.to_string)) // Value-to-string conversion function
      OPTARG(TFT_COLOR_TOUCH, type.step)             // Encoder units per displayed unit
      , type.value_enc(ptr) - minv  // Initial encoder value
      , type.edit_screen            // Edit screen function
      , callback                    // Callback after edit
      , live                        // Flag to callback during editing
    );
    return true;
  }
  if (ui.should_draw()) draw(sel, row, fstr, type.value_str(ptr));
  return false;
}

////////////////////////////////////////////
///////////////// Menu Tree ////////////////
////////////////////////////////////////////

#include "../../MarlinCore.h"

/**
 * General function to go directly to a screen
 */
void MarlinUI::goto_screen(screenFunc_t screen, const uint16_t encoder/*=0*/, const uint8_t top/*=0*/, const uint8_t items/*=0*/) {
  if (currentScreen == screen) return;

  wake_display();

  thermalManager.set_menu_cold_override(false);

  TERN_(IS_DWIN_MARLINUI, did_first_redraw = false);

  TERN_(HAS_BUTTON_REPEAT, repeat_delay = BUTTON_DELAY_MENU);

  TERN_(SET_PROGRESS_PERCENT, progress_reset());

  /**
   * Double-click on the status screen is a shortcut for one of these:
   *   - Babystep the Probe Z Offset
   *   - Babystep the Z axis
   *   - Move the Z axis
   *   - Switch to the HDMI screen (when none of the above applies)
   */
  #if ALL(DOUBLECLICK_FOR_Z_BABYSTEPPING, BABYSTEPPING) || ENABLED(TFT_HDMI_SWITCH)
    #ifndef DOUBLECLICK_MAX_INTERVAL
      #define DOUBLECLICK_MAX_INTERVAL 1250 // (ms)
    #endif
    static MTimeout24 doubleclick_timer;
    if (screen == menu_main) {
      if (on_status_screen())
        doubleclick_timer.start(DOUBLECLICK_MAX_INTERVAL);
    }
    else if (
      screen == status_screen
      && currentScreen == menu_main
      && encoderPosition == 0
      && doubleclick_timer.pending()
    ) {
      bool used = false;
      #if ALL(DOUBLECLICK_FOR_Z_BABYSTEPPING, BABYSTEPPING)
        if (BABYSTEP_ALLOWED()) {
          screen = TERN(BABYSTEP_ZPROBE_OFFSET, lcd_babystep_zoffset, lcd_babystep_z);
          used = true;
        }
        else {
          #if ENABLED(MOVE_Z_WHEN_IDLE)
            ui.manual_move.menu_scale = MOVE_Z_IDLE_MULTIPLICATOR;
            screen = []{ lcd_move_axis(Z_AXIS); };
            used = true;
          #endif
        }
      #endif
      #if ENABLED(TFT_HDMI_SWITCH)
        if (!used) set_hdmi_display(true);
      #else
        UNUSED(used);
      #endif
    }
  #endif

  //
  // Clear alerts when exiting the Status Screen to the Main Menu
  //

  if (currentScreen == status_screen && screen == menu_main) {
    reset_alert_level();
    reset_status();
  }

  //
  // Go to the new screen
  //

  currentScreen = screen;
  encoderPosition = encoder;
  menuTopIndex = top;
  screen_items = items;
  if (on_status_screen()) {
    defer_status_screen(false);
    clear_menu_history();
    TERN_(AUTO_BED_LEVELING_UBL, bedlevel.lcd_map_control = false);
  }

  clear_for_drawing();

  // Re-initialize custom characters that may be re-used
  #if HAS_MARLINUI_HD44780
    if (TERN1(AUTO_BED_LEVELING_UBL, !bedlevel.lcd_map_control))
      set_custom_characters(on_status_screen() ? CHARSET_INFO : CHARSET_MENU);
  #endif

  refresh(LCDVIEW_CALL_REDRAW_NEXT);
  screen_changed = true;
  TERN_(HAS_MARLINUI_U8GLIB, drawing_screen = false);

  TERN_(HAS_MARLINUI_MENU, encoder_direction_normal());
  enable_encoder_multiplier(false);

  TERN_(HAS_TOUCH_BUTTONS, on_edit_screen = false);
  TERN_(HAS_SLIDER_ITEM, MenuItem_slider::reset());

  set_selection(false);
}

////////////////////////////////////////////
///////////// Manual Movement //////////////
////////////////////////////////////////////

//
// Display a "synchronize" screen with a custom message until
// all moves are finished. Go back to calling screen when done.
//
void MarlinUI::synchronize(FSTR_P const fmsg/*=nullptr*/) {
  push_current_screen();

  // Hijack 'editable' for the string pointer
  editable.fstr = fmsg ?: GET_TEXT_F(MSG_MOVING);
  goto_screen([]{
    if (should_draw()) MenuItem_static::draw(LCD_HEIGHT >= 4, editable.fstr);
  });

  defer_status_screen();
  planner.synchronize(); // idle() is called until moves complete
  goto_previous_screen_no_defer();
}

/**
 * Static lines (STATIC_ITEM) can't be selected. A menu doesn't know which of its lines are
 * static until it draws them, so the selection is moved when the drawing finds it on one:
 *
 *  - scroll_screen notes which way the encoder moved (menu_dir).
 *  - A static line that is selected moves the selection one line on, in that direction.
 *  - At the end of the pass, if that ran off the first or last line there was nothing
 *    selectable that way, so the selection goes back to where it was (menu_good_line).
 *
 * Screens that have only static items (START_SCREEN) are not menus and scroll as a whole.
 */
static int8_t menu_dir = 1,           // The way the selection is moving (+1 down, -1 up)
              menu_good_line = -1;    // The last selection that was not a static line
static bool menu_is_menu = false,     // The screen is a menu (not a scrolling static screen)
            menu_skipped = false,     // A static line was selected during this pass
            menu_skip_ok = true;      // Skipping is on for this menu

void menu_skip_static() {
  if (!menu_is_menu || !menu_skip_ok) return;
  menuIndex += menu_dir;
  ui.encoderPosition += menu_dir > 0 ? (ENCODER_STEPS_PER_MENU_ITEM) : -(ENCODER_STEPS_PER_MENU_ITEM);
  menu_skipped = true;
}

/**
 * Scrolling for menus and other line-based screens
 *
 *   menuIndex is the position based on the encoder
 *   menuTopIndex is the top menu line to display
 *   screen_items is the total number of items in the menu (set in goto_screen or after one screen draw pass)
 */
void scroll_screen(const uint8_t limit, const bool is_menu) {
  TERN_(HAS_SLIDER_ITEM, MenuItem_slider::update());                // A slider being adjusted takes the encoder
  ui.encoder_direction_menus();                                     // Menus may have a customized direction
  if (int32_t(ui.encoderPosition) < 0) ui.encoderPosition = 0;      // Negative encoder contrained to 0
  if (ui.first_page) {                                              // Once-per-screen logic:
    menu_is_menu = is_menu;                                         // Note whether this is a menu
    const int8_t old_line = menuIndex;
    menuIndex = ui.encoderPosition / (ENCODER_STEPS_PER_MENU_ITEM); // Proposed new menu index from the encodet
    const bool new_screen = ui.screen_changed;
    ui.screen_changed = false;                                      // Consume the flag
    if (new_screen) {                                               // On a new screen:
      menu_dir = 1;                                                 // - Assume the selection is moving down
      menu_good_line = -1;                                          // - No known good line yet
      menu_skip_ok = true;                                          // - Allow skipping static lines on this menu
      menu_skipped = false;                                         // - No static line skipped yet
    }
    else if (menuIndex != old_line)                                 // On a new menu line:
      menu_dir = menuIndex > old_line ? 1 : -1;                     // - Note the direction of travel
  }
  if (screen_items > 0 && menuIndex >= screen_items - limit) {      // Menu: limit to the last item. Screen: limit to the last page
    menuIndex = _MAX(0, screen_items - limit);                      // Apply limit
    ui.encoderPosition = menuIndex * (ENCODER_STEPS_PER_MENU_ITEM); // Apply back to the encoder
  }
  if (is_menu) {
    NOMORE(menuTopIndex, menuIndex);                                // Ensure top index < the selection
    if (menuIndex >= menuTopIndex + LCD_HEIGHT)                     // If the menu index would be off the bottom
      menuTopIndex = menuIndex - LCD_HEIGHT + 1;                    // Scroll the screen down to keep it in view
  }
  else
    menuTopIndex = menuIndex;                                       // Static screens scroll as a whole
}

// Draw the screen again, keeping a screen clear that is already pending
static void redraw_next() {
  if (ui.lcdDrawUpdate != LCDVIEW_CLEAR_CALL_REDRAW) ui.refresh(LCDVIEW_CALL_REDRAW_NEXT);
}

/**
 * Called when a screen pass ends and the true item count is known.
 *
 * A menu can have fewer items than when it was last shown - the leveling menu
 * drops "Auto Home" once the machine is homed - while it returns scrolled just
 * as it was left, leaving the view hanging past the last item and a blank row
 * at the bottom. Pull the view back onto the list and draw the screen again.
 */
void scroll_screen_end() {
  if (menu_skipped) {
    // A static line was selected, and the selection has moved on. Draw again with it in its new place.
    menu_skipped = false;
    if (menuIndex < 0 || menuIndex >= screen_items) {
      // Ran off the end: nothing to select that way. Stay on the last real selection.
      if (menu_good_line >= 0 && menu_good_line < screen_items) {
        menuIndex = menu_good_line;
        ui.encoderPosition = menuIndex * (ENCODER_STEPS_PER_MENU_ITEM);
      }
      else {
        menu_skip_ok = false;     // No selectable line at all: leave this menu alone
        menuIndex = _MAX(0, _MIN(menuIndex, screen_items - 1));
        ui.encoderPosition = menuIndex * (ENCODER_STEPS_PER_MENU_ITEM);
      }
    }
    TERN_(HAS_MARLINUI_U8GLIB, ui.drawing_screen = false);
    redraw_next();
    return;
  }
  if (menu_is_menu) menu_good_line = menuIndex;
  if (screen_items <= 0) return;
  const int8_t top_max = _MAX(0, screen_items - (LCD_HEIGHT));
  if (menuTopIndex <= top_max) return;
  menuTopIndex = top_max;
  // Abandon the frame in progress. A paged display would otherwise keep the
  // passes already drawn at the old offset and finish at the new one.
  TERN_(HAS_MARLINUI_U8GLIB, ui.drawing_screen = false);
  redraw_next();
}

#if HAS_LINE_TO_Z

  void line_to_z(const float z) {
    motion.position.z = z;
    motion.goto_current_position(manual_feedrate_mm_s.z);
  }

#endif

#if ENABLED(BABYSTEP_ZPROBE_OFFSET)

  #include "../../feature/babystep.h"

  void lcd_babystep_zoffset() {
    if (ui.use_click()) return ui.goto_previous_screen_no_defer();
    ui.defer_status_screen();
    const bool do_probe = DISABLED(BABYSTEP_HOTEND_Z_OFFSET) || motion.extruder == 0;
    if (ui.encoderPosition) {
      const int16_t babystep_increment = int16_t(ui.encoderPosition) * (BABYSTEP_SIZE_Z);
      ui.encoderPosition = 0;

      const float diff = planner.mm_per_step[Z_AXIS] * babystep_increment,
                  new_probe_offset = probe.offset.z + diff,
                  new_offs = TERN(BABYSTEP_HOTEND_Z_OFFSET
                    , do_probe ? new_probe_offset : motion.active_hotend_offset().z - diff
                    , new_probe_offset
                  );
      if (WITHIN(new_offs, PROBE_OFFSET_ZMIN, PROBE_OFFSET_ZMAX)) {

        babystep.add_steps(Z_AXIS, babystep_increment);

        if (do_probe)
          probe.offset.z = new_offs;
        else
          TERN(BABYSTEP_HOTEND_Z_OFFSET, motion.active_hotend_offset().z = new_offs, NOOP);

        ui.refresh(LCDVIEW_CALL_REDRAW_NEXT);
      }
    }
    if (ui.should_draw()) {
      if (do_probe) {
        MenuEditItemBase::draw_edit_screen(GET_TEXT_F(MSG_BABYSTEP_PROBE_Z), BABYSTEP_TO_STR(probe.offset.z));
        TERN_(BABYSTEP_GFX_OVERLAY, ui.zoffset_overlay(probe.offset.z));
      }
      else {
        #if ENABLED(BABYSTEP_HOTEND_Z_OFFSET)
          MenuEditItemBase::draw_edit_screen(GET_TEXT_F(MSG_HOTEND_OFFSET_Z), ftostr54sign(motion.active_hotend_offset().z));
        #endif
      }
    }
  }

#endif // BABYSTEP_ZPROBE_OFFSET

void _lcd_draw_homing() {
  if (ui.should_draw()) {
    constexpr uint8_t line = (LCD_HEIGHT - 1) / 2;
    MenuItem_static::draw(line, GET_TEXT_F(MSG_LEVEL_BED_HOMING));
  }
}

#if HAS_LEVELING
  void _lcd_toggle_bed_leveling() { set_bed_leveling_enabled(!planner.leveling_active); }
#endif

//
// Selection screen presents a prompt and two options
//
bool MarlinUI::selection; // = false
bool MarlinUI::update_selection() {
  encoder_direction_select();
  if (encoderPosition) {
    selection = int16_t(encoderPosition) > 0;
    encoderPosition = 0;
  }
  return selection;
}

void MenuItem_confirm::select_screen(
  FSTR_P const yes, FSTR_P const no,
  selectFunc_t yesFunc, selectFunc_t noFunc,
  FSTR_P const fpre, const char * const string/*=nullptr*/, FSTR_P const fsuf/*=nullptr*/
) {
  ui.defer_status_screen();
  const bool ui_selection = !yes ? false : !no || ui.update_selection(),
             got_click = ui.use_click();
  if (got_click || ui.should_draw()) {
    draw_select_screen(yes, no, ui_selection, fpre, string, fsuf);
    if (got_click) {
      selectFunc_t callFunc = ui_selection ? yesFunc : noFunc;
      if (callFunc) callFunc(); else ui.goto_previous_screen();
    }
  }
}

#endif // HAS_MARLINUI_MENU
