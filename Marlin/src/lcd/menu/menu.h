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

#include "../marlinui.h"
#include "../../libs/numtostr.h"
#include "../../inc/MarlinConfig.h"

#include "limits.h"

extern int8_t menuIndex, menuTopIndex, screen_items;

// Static lines are never selected: the selection moves on in the direction of travel
void menu_skip_static();

void scroll_screen(const uint8_t limit, const bool is_menu);
void scroll_screen_end();

typedef void (*selectFunc_t)();

#if ALL(TFT_COLOR_UI, TOUCH_SCREEN)
  #define TFT_COLOR_TOUCH 1
#endif

#define SS_LEFT    0x00
#define SS_CENTER  0x01
#define SS_FULL    0x02
#define SS_INVERT  0x04
#define SS_DEFAULT SS_CENTER

#if ENABLED(BABYSTEP_ZPROBE_OFFSET) && PROBE_OFFSET_ZMIN >= -9 && PROBE_OFFSET_ZMAX <= 9
  #define BABYSTEP_TO_STR(N) ftostr43sign(N)
#elif ENABLED(BABYSTEPPING)
  #define BABYSTEP_TO_STR(N) ftostr53sign(N)
#endif

////////////////////////////////////////////
///////////// Base Menu Items //////////////
////////////////////////////////////////////

class MenuItemBase {
  public:
    // Index to interject in the item label and/or for use by its action.
    static int8_t itemIndex;

    // Optional pointers for use in display or by the action
    static FSTR_P itemStringF;
    static const char* itemStringC;

    // Store an index and string for later substitution
    FORCE_INLINE static void init(const int8_t ind=-1, FSTR_P const fstr=nullptr) { itemStringF = fstr; itemStringC = nullptr; if (ind >= 0) itemIndex = ind; }
    FORCE_INLINE static void init(const int8_t ind, const char * const cstr)      { itemStringC = cstr; itemStringF = nullptr; if (ind >= 0) itemIndex = ind; }

    // Implementation-specific:
    // Draw an item either selected (pre_char) or not (space) with post_char
    // Menus may set up itemIndex, itemStringC/F and pass them to string-building or string-emitting functions
    static void _draw(const bool sel, const uint8_t row, FSTR_P const ftpl, const char pre_char, const char post_char);

    // Draw an item either selected ('>') or not (space) with post_char
    FORCE_INLINE static void _draw(const bool sel, const uint8_t row, FSTR_P const ftpl, const char post_char) {
      _draw(sel, row, ftpl, '>', post_char);
    }
};

// STATIC_ITEM(LABEL,...)
class MenuItem_static : public MenuItemBase {
  public:
    static void draw(const uint8_t row, FSTR_P const ftpl, const uint8_t style=SS_DEFAULT, const char *vstr=nullptr);
};

// BACK_ITEM(LABEL)
class MenuItem_back : public MenuItemBase {
  public:
    FORCE_INLINE static void draw(const bool sel, const uint8_t row, FSTR_P const ftpl) {
      _draw(sel, row, ftpl, LCD_STR_UPLEVEL[0], LCD_STR_UPLEVEL[0]);
    }
    // Back Item action goes back one step in history
    FORCE_INLINE static void action(FSTR_P const=nullptr) { ui.go_back(); }
    static bool item(const bool sel, const uint8_t row, FSTR_P const fstr);
};

// CONFIRM_ITEM(LABEL,Y,N,FY,FN,...),
// YESNO_ITEM(LABEL,FY,FN,...)
class MenuItem_confirm : public MenuItemBase {
  public:
    FORCE_INLINE static void draw(const bool sel, const uint8_t row, FSTR_P const ftpl, ...) {
      _draw(sel, row, ftpl, '>', LCD_STR_ARROW_RIGHT[0]);
    }
    // Implemented for HD44780 and DOGM
    // Draw the prompt, buttons, and state
    static void draw_select_screen(
      FSTR_P const yes,           // Right option label
      FSTR_P const no,            // Left option label
      const bool yesno,           // Is "yes" selected?
      FSTR_P const fpre,          // Prompt prefix
      const char * const string,  // Prompt runtime string
      FSTR_P const fsuf           // Prompt suffix
    );
    static void select_screen(
      FSTR_P const yes, FSTR_P const no,
      selectFunc_t yesFunc, selectFunc_t noFunc,
      FSTR_P const fpre, const char * const string=nullptr, FSTR_P const fsuf=nullptr
    );
    static void select_screen(
      FSTR_P const yes, FSTR_P const no,
      selectFunc_t yesFunc, selectFunc_t noFunc,
      FSTR_P const fpre, FSTR_P const fstr, FSTR_P const fsuf=nullptr
    ) {
      #ifdef __AVR__
        char str[strlen_P(FTOP(fstr)) + 1];
        strcpy_P(str, FTOP(fstr));
        select_screen(yes, no, yesFunc, noFunc, fpre, str, fsuf);
      #else
        select_screen(yes, no, yesFunc, noFunc, fpre, FTOP(fstr), fsuf);
      #endif
    }
    // Shortcut for prompt with "NO"/ "YES" labels
    FORCE_INLINE static void confirm_screen(selectFunc_t yesFunc, selectFunc_t noFunc, FSTR_P const fpre, const char * const string=nullptr, FSTR_P const fsuf=nullptr) {
      select_screen(GET_TEXT_F(MSG_YES), GET_TEXT_F(MSG_NO), yesFunc, noFunc, fpre, string, fsuf);
    }
};

////////////////////////////////////////////
///////////// Edit Menu Items //////////////
////////////////////////////////////////////

// The Menu Edit shadow value
typedef union {
  bool      state;
  float     decimal;
  int8_t    int8;
  int16_t   int16;
  int32_t   int32;
  uint8_t   uint8;
  uint16_t  uint16;
  uint32_t  uint32;
  celsius_t celsius;
  void      *ptr;
  FSTR_P    fstr;
} chimera_t;

extern chimera_t editable;

// Base class for Menu Edit Items
class MenuEditItemBase : public MenuItemBase {
  private:
    // These values are statically constructed by init() via action()
    // The action() method acts like the instantiator. The entire lifespan
    // of a menu item is within its declaration, so all these values decompose
    // into behavior and unused items get optimized out.
    static FSTR_P editLabel;
    static void *editValue;
    static int32_t minEditValue, maxEditValue;  // Encoder value range
    #if ENABLED(TFT_COLOR_UI)
      static intptr_t valueToString;
      static bool itemEdit; // Drawing a menu item's edit screen, not babystep, move axis, etc.
    #endif
    #if TFT_COLOR_TOUCH
      static float valueStep; // Encoder units per displayed unit (1 = integer entry)
      static void reset_edit_screen_state();
    #endif
    static screenFunc_t callbackFunc;
    static bool liveEdit;
  protected:
    typedef const char* (*strfunc_t)(const int32_t);
    typedef void (*loadfunc_t)(void *, const int32_t);
    static void goto_edit_screen(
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
    );
    static void edit_screen(strfunc_t, loadfunc_t); // Edit value handler

    // What differs between the types of edit item, kept in Program Memory
    typedef struct {
      const char* (*value_str)(const void * const); // The value at a pointer, as a string
      int32_t (*value_enc)(const void * const);     // The value at a pointer, as an encoder position
      screenFunc_t edit_screen;                     // The edit screen for the type
      #if ENABLED(TFT_COLOR_UI)
        strfunc_t to_string;                        // Value-to-string conversion function
      #endif
      #if TFT_COLOR_TOUCH
        float step;                                 // Encoder units per displayed unit
      #endif
    } edit_type_t;

    // Handle a click on an edit item and draw it. Return true if it was clicked.
    static bool item(const edit_type_t * const ptype, const bool sel, const uint8_t row, FSTR_P const fstr,
      void * const ptr, const int32_t minv, const int32_t maxv, const screenFunc_t callback, const bool live
    );
  public:
    // Implementation-specific:
    // Draw the current item at specified row with edit data
    static void draw(const bool sel, const uint8_t row, FSTR_P const ftpl, const char * const inStr, const bool pgm=false);

    static void draw(const bool sel, const uint8_t row, FSTR_P const ftpl, FSTR_P const fstr) {
      draw(sel, row, ftpl, FTOP(fstr), true);
    }

    // Implementation-specific:
    // This low-level method is good to draw from anywhere
    static void draw_edit_screen(FSTR_P const fstr, const char * const value);

    // This method is for the current menu item
    static void draw_edit_screen(const char * const value) {
      TERN_(TFT_COLOR_UI, itemEdit = true);
      draw_edit_screen(editLabel, value);
      TERN_(TFT_COLOR_UI, itemEdit = false);
    }

    #if TFT_COLOR_TOUCH
      static void put_new_value(const float val);
    #endif
};

#if HAS_SLIDER_ITEM

  // SLIDER_ITEM(TYPE, LABEL, &value, min, max, callback, live)
  // An edit item that shows its value as a slider on its menu line. (See USE_GUI_SLIDERS)
  // Click to adjust the value with the encoder, and click again when done.
  // With a touch screen a touch on the slider sets the value.
  // The callback is called for every change when 'live', otherwise when adjusting ends.
  class MenuItem_slider : public MenuItemBase {
    private:
      static bool editing;                // The encoder is adjusting the selected slider
      static int16_t edit_diff;           // Encoder movement not yet applied to its value
      static screenFunc_t callbackFunc;   // To call when adjusting ends
      #if ANY(TOUCH_SCREEN, HAS_TOUCH_BUTTONS)
        static int16_t touch_value;       // A position (0-255) set by touch, for the selected line to take
        static int8_t touch_line;         // The menu line it belongs to
      #endif
      #if HAS_TOUCH_BUTTONS
        static uint8_t row_x[LCD_HEIGHT], // Where the slider is on each display row
                       row_w[LCD_HEIGHT]; // Zero width for a row with no slider
        static bool touched;              // A slider is being touched
      #endif
    protected:
      // What differs between the types of value, kept in Program Memory
      typedef struct {
        const char* (*value_str)(const void * const);   // The value at a pointer, as a string
        int32_t (*value_enc)(const void * const);       // The value at a pointer, in encoder steps
        void (*load)(void *, const int32_t);            // Set the value at a pointer from encoder steps
      } slider_type_t;

      static bool item(const slider_type_t * const ptype, const bool sel, const uint8_t row, FSTR_P const fstr,
        void * const ptr, const int32_t minv, const int32_t maxv, const screenFunc_t callback, const bool live
      );
    public:
      // Before a menu scrolls: Encoder movement goes to the slider being adjusted
      static void update();

      // The selection is going elsewhere. Stop adjusting.
      static void end_edit();

      // A new screen. Stop adjusting and forget everything.
      static void reset() {
        end_edit();
        #if ANY(TOUCH_SCREEN, HAS_TOUCH_BUTTONS)
          touch_value = -1;
        #endif
        #if HAS_TOUCH_BUTTONS
          touched = false;
          ZERO(row_w);    // The new screen may not be a menu, which would clear these
        #endif
      }

      #if ANY(TOUCH_SCREEN, HAS_TOUCH_BUTTONS)
        // Select a menu line and give its slider a new position (0-255)
        static void set_touch(const int8_t line, const int16_t value);
      #endif
      #if HAS_TOUCH_BUTTONS
        static bool touching() { return touched; }
        // Implementation-specific:
        // A touch on a display row at a pixel column
        static void screen_touch(const uint8_t row, const int16_t px);
      #endif

      // Implementation-specific:
      // Draw the item with its slider at a position (0-255) and its value.
      // 'edit' when the encoder is adjusting it.
      static void draw(const bool sel, const uint8_t row, FSTR_P const ftpl, const char * const value, const uint8_t pos, const bool edit);
  };

#endif // HAS_SLIDER_ITEM

#if HAS_MEDIA
  class CardReader;
  class MenuItem_sdbase {
    public:
      // Implemented for HD44780 and DOGM
      static void draw(const bool sel, const uint8_t row, FSTR_P const fstr, CardReader &theCard, const bool isDir);
  };
#endif

////////////////////////////////////////////
/////////////// Menu Screens ///////////////
////////////////////////////////////////////

void menu_main();
void menu_move();

#if HAS_MEDIA
  void menu_file_selector();
  void menu_file_selector_sd();
  void menu_file_selector_usb();
#endif

////////////////////////////////////////////
//////// Menu Item Helper Functions ////////
////////////////////////////////////////////

void _lcd_draw_homing();

#define HAS_LINE_TO_Z ANY(DELTA, PROBE_MANUALLY, MESH_BED_LEVELING, LCD_BED_TRAMMING)

#if HAS_LINE_TO_Z
  void line_to_z(const float z);
#endif

#if ENABLED(PROBE_OFFSET_WIZARD)
  void goto_probe_offset_wizard();
#endif

#if ENABLED(X_AXIS_TWIST_COMPENSATION)
  void xatc_wizard_continue();
#endif

// Submenus shared between menu source files
#if ALL(AUTOTEMP, HAS_TEMP_HOTEND) || ANY(PID_AUTOTUNE_MENU, PID_EDIT_MENU, MPC_AUTOTUNE_MENU, MPC_EDIT_MENU)
  #define HAS_MENU_HEATER_TUNING 1
  void menu_advanced_temperature();
#endif
#if DISABLED(SLIM_LCD_MENUS)
  void menu_advanced_velocity();
  void menu_advanced_acceleration();
  #if ENABLED(SHAPING_MENU)
    void menu_advanced_input_shaping();
  #endif
  #if ENABLED(CLASSIC_JERK)
    void menu_advanced_jerk();
  #endif
#endif
#if ENABLED(EDITABLE_STEPS_PER_UNIT)
  void menu_advanced_steps_per_mm();
#endif
#if HAS_MOTOR_CURRENT_DAC
  void menu_dac();
#endif
#if HAS_MOTOR_CURRENT_PWM
  void menu_pwm();
#endif
#if HAS_TRINAMIC_CONFIG
  void menu_tmc();
#endif
#if ENABLED(BACKLASH_GCODE)
  void menu_backlash();
#endif

#if HAS_LEVELING
  void _lcd_toggle_bed_leveling();
#endif

#if ENABLED(BABYSTEPPING)
  #if ENABLED(BABYSTEP_ZPROBE_OFFSET)
    void lcd_babystep_zoffset();
  #else
    void lcd_babystep_z();
  #endif
#endif

#if ENABLED(TOUCH_SCREEN_CALIBRATION)
  void touch_screen_calibration();
#endif

#if ENABLED(ONE_CLICK_PRINT)
  void one_click_print();
#endif

extern uint8_t screen_history_depth;
inline void clear_menu_history() { screen_history_depth = 0; }

#define STICKY_SCREEN(S) []{ ui.defer_status_screen(); ui.goto_screen(S); }

#if HAS_LEVELING && ANY(LCD_BED_TRAMMING, PROBE_OFFSET_WIZARD, X_AXIS_TWIST_COMPENSATION)
  extern bool menu_leveling_was_active;
#endif

#if ANY(PROBE_MANUALLY, MESH_BED_LEVELING, X_AXIS_TWIST_COMPENSATION)
  extern uint8_t manual_probe_index;
#endif

#if ANY(CUSTOM_MENU_MAIN, CUSTOM_MENU_CONFIG)
  template<bool> void _lcd_custom_menu_gcode(FSTR_P const fstr, const bool is_main=true);
#endif
