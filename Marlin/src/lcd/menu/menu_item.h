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

#include "menu.h"
#include "../marlinui.h"
#include "../../gcode/gcode.h" // for process_subcommands_now
#include "../../gcode/queue.h" // for inject

#include "../../inc/MarlinConfigPre.h"

#if ENABLED(LASER_SYNCHRONOUS_M106_M107)
  #include "../../module/planner.h"
#endif

////////////////////////////////////////////
///////////// Base Menu Items //////////////
////////////////////////////////////////////

// SUBMENU(LABEL, screen_handler)
class MenuItem_submenu : public MenuItemBase {
  public:
    FORCE_INLINE static void draw(const bool sel, const uint8_t row, FSTR_P const fstr, ...) {
      _draw(sel, row, fstr, '>', LCD_STR_ARROW_RIGHT[0]);
    }
    static void action(FSTR_P const, const screenFunc_t func) { ui.push_current_screen(); ui.goto_screen(func); }
    static bool item(const bool sel, const uint8_t row, FSTR_P const fstr, const screenFunc_t func);
};

// Any menu item that invokes an immediate action
class MenuItem_button : public MenuItemBase {
  public:
    // Button-y Items are selectable lines with no other indicator
    static void draw(const bool sel, const uint8_t row, FSTR_P const fstr, ...) {
      _draw(sel, row, fstr, '>', ' ');
    }
};

// ACTION_ITEM(LABEL, FUNC)
class MenuItem_function : public MenuItem_button {
  public:
    static void action(FSTR_P const, const menuAction_t func) { if (func) (*func)(); };
    static bool item(const bool sel, const uint8_t row, FSTR_P const fstr, const menuAction_t func);
};

// GCODES_ITEM(LABEL, GCODES)
class MenuItem_gcode : public MenuItem_button {
  public:
    FORCE_INLINE static void draw(const bool sel, const uint8_t row, FSTR_P const fstr, ...) {
      _draw(sel, row, fstr, '>', ' ');
    }
    static void action(FSTR_P const, FSTR_P const fgcode) { queue.inject(fgcode); }
    static void action(FSTR_P const fstr, const uint8_t, FSTR_P const fgcode) { action(fstr, fgcode); }
    static bool item(const bool sel, const uint8_t row, FSTR_P const fstr, FSTR_P const fgcode);
};

// COMMAND_ITEM(LABEL, GCODES)
class MenuItem_command : public MenuItem_gcode {
  public:
    static void action(FSTR_P const, FSTR_P const fgcode) { gcode.process_subcommands_now(fgcode); }
    static void action(FSTR_P const fstr, const uint8_t, FSTR_P const fgcode) { action(fstr, fgcode); }
    static bool item(const bool sel, const uint8_t row, FSTR_P const fstr, FSTR_P const fgcode);
};

////////////////////////////////////////////
///////////// Edit Menu Items //////////////
////////////////////////////////////////////

// Template for specific Menu Edit Item Types
template<typename NAME>
class TMenuEditItem : MenuEditItemBase {
  private:
    typedef typename NAME::type_t type_t;
    static int32_t scaleToEncoder(const type_t &value) { return NAME::scaleToEncoder(value); }
    static type_t unscaleEncoder(const int32_t value)  { return NAME::unscaleEncoder(value); }
    static const char* to_string(const int32_t value)  { return NAME::strfunc(unscaleEncoder(value)); }
    static void load(void *ptr, const int32_t value) { *((type_t*)ptr) = unscaleEncoder(value); }
    static const char* value_str(const void * const ptr) { return NAME::strfunc(*(const type_t*)ptr); }
    static int32_t value_enc(const void * const ptr) { return scaleToEncoder(*(const type_t*)ptr); }
  public:
    FORCE_INLINE static void draw(const bool sel, const uint8_t row, FSTR_P const fstr, type_t * const data, ...) {
      MenuEditItemBase::draw(sel, row, fstr, NAME::strfunc(*(data)));
    }
    FORCE_INLINE static void draw(const bool sel, const uint8_t row, FSTR_P const fstr, type_t (*pget)(), ...) {
      MenuEditItemBase::draw(sel, row, fstr, NAME::strfunc(pget()));
    }
    // Handle a click on the item and draw it, for the item on the current line. Return true if it was clicked.
    // The work is done by code shared between all types, which gets what differs from a table in Program Memory.
    FORCE_INLINE static bool item(const bool sel, const uint8_t row, FSTR_P const fstr, type_t * const ptr,
      const type_t minValue, const type_t maxValue, const screenFunc_t callback=nullptr, const bool live=false
    ) {
      static const edit_type_t info PROGMEM = {
        value_str, value_enc, edit_screen
        OPTARG(TFT_COLOR_UI, to_string)
        OPTARG(TFT_COLOR_TOUCH, NAME::scaleVal())
      };
      // Make sure minv and maxv fit within int32_t
      return MenuEditItemBase::item(&info, sel, row, fstr, ptr,
        _MAX(scaleToEncoder(minValue), INT32_MIN), _MIN(scaleToEncoder(maxValue), INT32_MAX), callback, live
      );
    }
    // Edit screen for this type of item
    static void edit_screen() { MenuEditItemBase::edit_screen(to_string, load); }
    static void action(
      FSTR_P const fstr,                    // Edit label
      type_t * const ptr,                   // Value pointer
      const type_t minValue,                // Value range
      const type_t maxValue,
      const screenFunc_t callback=nullptr,  // Value update callback
      const bool live=false                 // Callback during editing
    ) {
      // Make sure minv and maxv fit within int32_t
      const int32_t minv = _MAX(scaleToEncoder(minValue), INT32_MIN),
                    maxv = _MIN(scaleToEncoder(maxValue), INT32_MAX);
      goto_edit_screen(
          fstr              // Edit label
        , ptr               // Edit value pointer
        , minv              // Encoder min
        , maxv - minv       // Encoder max
        OPTARG(TFT_COLOR_UI, intptr_t(to_string)) // Value-to-string conversion function
        OPTARG(TFT_COLOR_TOUCH, NAME::scaleVal()) // Encoder units per displayed unit
        , scaleToEncoder(*ptr) - minv // Initial encoder value
        , edit_screen       // Edit screen function
        , callback          // Callback after edit
        , live              // Flag to callback during editing
      );
    }
};

#if HAS_SLIDER_ITEM

  // Template for a slider item with the value type and range of an Edit Item Type
  template<typename NAME>
  class TMenuSliderItem : MenuItem_slider {
    private:
      typedef typename NAME::type_t type_t;
      static const char* value_str(const void * const ptr) { return NAME::strfunc(*(const type_t*)ptr); }
      static int32_t value_enc(const void * const ptr) { return NAME::scaleToEncoder(*(const type_t*)ptr); }
      static void load(void *ptr, const int32_t value) { *((type_t*)ptr) = NAME::unscaleEncoder(value); }
    public:
      // Same parameters as an edit item
      FORCE_INLINE static bool item(const bool sel, const uint8_t row, FSTR_P const fstr, type_t * const ptr,
        const type_t minValue, const type_t maxValue, const screenFunc_t callback=nullptr, const bool live=false
      ) {
        static const slider_type_t info PROGMEM = { value_str, value_enc, load };
        return MenuItem_slider::item(&info, sel, row, fstr, ptr,
          NAME::scaleToEncoder(minValue), NAME::scaleToEncoder(maxValue), callback, live
        );
      }
  };

#endif

/**
 * DEFINE_MENU_EDIT_ITEM_TYPE(int3, int16_t, i16tostr3rj, 1)
 *
 * Define struct types for use by EDIT_ITEM(...) macros, which encompass
 * a primitive storage type, a string function, and a scale factor for edit / display.
 * The EDIT_ITEM macros take care of calling action and draw methods as needed.
 *
 * For example, DEFINE_MENU_EDIT_ITEM_TYPE(percent, uint8_t, ui8tostr4pctrj, 100.f/255.f) expands into:
 *
 *   struct MenuEditItemInfo_percent {
 *     typedef uint8_t type_t;
 *     static constexpr float scaleVal() { return 1; }
 *     static int32_t scaleToEncoder(const type_t &value) { return value * (100.f/255.f) + (value < 0 ? -0.5f : 0.5f); }
 *     static type_t unscaleEncoder(const int32_t value) { return type_t(value) / (100.f/255.f) + (value < 0 ? -0.5f : 0.5f); }
 *     static const char* strfunc(const type_t &value) { return ui8tostr4pctrj(_DOFIX(uint8_t,value)); }
 *   };
 *   typedef TMenuEditItem<MenuEditItemInfo_percent> MenuItem_percent
 *
 * The rounding term is inferred from the type at compile time:
 *  - percent (encoder shows 0-100 for 0-255) rounds to the nearest whole step with +0.5.
 *  - float types with decimal places add 1/10th of the smallest step (0.1 / SCALE) to
 *    avoid truncating values like 0.29999 to 0.28.
 *  - All other types use the plain value.
 * The rounding term is applied away from zero (negated for negative values).
 */

#define __DOFIXfloat PROBE()
#define _DOFIX(TYPE,V) TYPE(TERN(IS_PROBE(__DOFIX##TYPE),FIXFLOAT(V),(V)))
// Types whose STRFUNC displays the encoder value instead of the stored value (e.g., 0-255 shown as 0-100%)
#define __SHOWENCpercent PROBE()
#define DEFINE_MENU_EDIT_ITEM_TYPE(NAME, TYPE, STRFUNC, SCALE) \
  struct MenuEditItemInfo_##NAME { \
    typedef TYPE type_t; \
    /* Encoder units per displayed unit, for converting a typed value */ \
    static constexpr float scaleVal() { return TERN(IS_PROBE(__SHOWENC##NAME), 1, SCALE); } \
    /* Rounding term added to converted values. A compile-time constant, so unused paths are removed. */ \
    static constexpr float etc() { return TERN(IS_PROBE(__SHOWENC##NAME), 0.5f, TERN(IS_PROBE(__DOFIX##TYPE), ((SCALE) > 1 ? 0.1f / (SCALE) : 0.0f), 0.0f)); } \
    static int32_t scaleToEncoder(const type_t &value) { \
      if (etc() != 0.0f) return value * (SCALE) + (value < 0 ? -etc() : etc()); \
      return value * (SCALE); \
    } \
    static type_t unscaleEncoder(const int32_t value) { \
      if (etc() != 0.0f) return type_t(value) / (SCALE) + (value < 0 ? -etc() : etc()); \
      return type_t(value) / (SCALE); \
    } \
    static const char* strfunc(const type_t &value) { return STRFUNC(_DOFIX(TYPE,value)); } \
  }; \
  typedef TMenuEditItem<MenuEditItemInfo_##NAME> MenuItem_##NAME \
  TERN_(HAS_SLIDER_ITEM, ; typedef TMenuSliderItem<MenuEditItemInfo_##NAME> MenuItem_slider_##NAME)

//                         NAME         TYPE      STRFUNC          SCALE
DEFINE_MENU_EDIT_ITEM_TYPE(percent     ,uint8_t  ,ui8tostr4pctrj  , 100.f/255.f); // 100%       right-justified
DEFINE_MENU_EDIT_ITEM_TYPE(percent_3   ,uint8_t  ,pcttostrpctrj   ,           1); // 100%       right-justified
DEFINE_MENU_EDIT_ITEM_TYPE(int3        ,int16_t  ,i16tostr3rj     ,           1); // 123, -12   right-justified
DEFINE_MENU_EDIT_ITEM_TYPE(int4        ,int16_t  ,i16tostr4signrj ,           1); // 1234, -123 right-justified
DEFINE_MENU_EDIT_ITEM_TYPE(int8        ,int8_t   ,i8tostr3rj      ,           1); // 123, -12   right-justified
DEFINE_MENU_EDIT_ITEM_TYPE(uint8       ,uint8_t  ,ui8tostr3rj     ,           1); // 123        right-justified
DEFINE_MENU_EDIT_ITEM_TYPE(uint16_3    ,uint16_t ,ui16tostr3rj    ,           1); // 123        right-justified
DEFINE_MENU_EDIT_ITEM_TYPE(uint16_4    ,uint16_t ,ui16tostr4rj    ,        0.1f); // 1234       right-justified
DEFINE_MENU_EDIT_ITEM_TYPE(uint16_5    ,uint16_t ,ui16tostr5rj    ,       0.01f); // 12345      right-justified
DEFINE_MENU_EDIT_ITEM_TYPE(float3      ,float    ,ftostr3rj       ,           1); // 123        right-justified
DEFINE_MENU_EDIT_ITEM_TYPE(float42_52  ,float    ,ftostr42_52     ,         100); // _2.34, 12.34, -2.34 or 123.45, -23.45
DEFINE_MENU_EDIT_ITEM_TYPE(float43     ,float    ,ftostr43sign    ,        1000); // -1.234, _1.234, +1.234
DEFINE_MENU_EDIT_ITEM_TYPE(float53     ,float    ,ftostr53sign    ,        1000); // -12.345, _2.345, +2.345
DEFINE_MENU_EDIT_ITEM_TYPE(float54     ,float    ,ftostr54sign    ,       10000); // -1.2345, _1.2345, +1.2345
DEFINE_MENU_EDIT_ITEM_TYPE(float4      ,float    ,ftostr4sign     ,           1); // 1234       right-justified
DEFINE_MENU_EDIT_ITEM_TYPE(float5      ,float    ,ftostr5rj       ,           1); // 12345      right-justified
DEFINE_MENU_EDIT_ITEM_TYPE(float5_25   ,float    ,ftostr5rj       ,       0.04f); // 12345      right-justified (25 increment)
DEFINE_MENU_EDIT_ITEM_TYPE(float31     ,float    ,ftostr31rj      ,          10); // 45.6       right-justified
DEFINE_MENU_EDIT_ITEM_TYPE(float41     ,float    ,ftostr41rj      ,          10); // 345.6      right-justified
DEFINE_MENU_EDIT_ITEM_TYPE(float51     ,float    ,ftostr51rj      ,          10); // 1234.5     right-justified
DEFINE_MENU_EDIT_ITEM_TYPE(float61     ,float    ,ftostr61rj      ,          10); // 12345.6    right-justified
DEFINE_MENU_EDIT_ITEM_TYPE(float32     ,float    ,ftostr32rj      ,         100); // 1.23
DEFINE_MENU_EDIT_ITEM_TYPE(float42     ,float    ,ftostr42rj      ,         100); // 12.34      right-justified
DEFINE_MENU_EDIT_ITEM_TYPE(float52     ,float    ,ftostr52rj      ,         100); // 123.45     right-justified
DEFINE_MENU_EDIT_ITEM_TYPE(float62     ,float    ,ftostr62rj      ,         100); // 1234.56    right-justified
DEFINE_MENU_EDIT_ITEM_TYPE(float72     ,float    ,ftostr72rj      ,         100); // 12345.67   right-justified
DEFINE_MENU_EDIT_ITEM_TYPE(float31sign ,float    ,ftostr31sign    ,          10); // +12.3
DEFINE_MENU_EDIT_ITEM_TYPE(float41sign ,float    ,ftostr41sign    ,          10); // +123.4
DEFINE_MENU_EDIT_ITEM_TYPE(float51sign ,float    ,ftostr51sign    ,          10); // +1234.5
DEFINE_MENU_EDIT_ITEM_TYPE(float52sign ,float    ,ftostr52sign    ,         100); // +123.45
DEFINE_MENU_EDIT_ITEM_TYPE(long5       ,uint32_t ,ftostr5rj       ,       0.01f); // 12345      right-justified
DEFINE_MENU_EDIT_ITEM_TYPE(long5_25    ,uint32_t ,ftostr5rj       ,       0.04f); // 12345      right-justified (25 increment)

#if HAS_BED_PROBE
  #if WITHIN(PROBE_OFFSET_ZMIN, -9, 9)
    #define LCD_Z_OFFSET_TYPE float43    // Values from -9.000 to +9.000
  #else
    #define LCD_Z_OFFSET_TYPE float42_52 // Values from -99.99 to 99.99
  #endif
#endif

class MenuItem_bool : public MenuEditItemBase {
  public:
    FORCE_INLINE static void draw(const bool sel, const uint8_t row, FSTR_P const fstr, const bool onoff) {
      MenuEditItemBase::draw(sel, row, fstr, onoff ? GET_TEXT_F(MSG_LCD_ON) : GET_TEXT_F(MSG_LCD_OFF));
    }
    FORCE_INLINE static void draw(const bool sel, const uint8_t row, FSTR_P const fstr, bool * const data, ...) {
      draw(sel, row, fstr, *data);
    }
    FORCE_INLINE static void draw(const bool sel, const uint8_t row, FSTR_P const fstr, FSTR_P const, bool (*pget)(), ...) {
      draw(sel, row, fstr, pget());
    }
    static void action(FSTR_P const fstr, bool * const ptr, const screenFunc_t callbackFunc=nullptr) {
      FLIP(*ptr); ui.refresh();
      if (callbackFunc) (*callbackFunc)();
    }
    static bool item(const bool sel, const uint8_t row, FSTR_P const fstr, bool * const ptr, const screenFunc_t callbackFunc=nullptr);
};

/**
 * ////////////////////////////////////////////
 * //////////// Menu System Macros ////////////
 * ////////////////////////////////////////////
 *
 * Marlin's native menu screens work by running a loop from the top visible line index
 * to the bottom visible line index (according to how much the screen has been scrolled).
 * This complete loop is done on every menu screen call.
 *
 * The menu system is highly dynamic, so it doesn't know ahead of any menu loop which
 * items will be visible or hidden, so menu items don't have a fixed index number.
 *
 * During the loop, each menu item checks to see if its line is the current one. If it is,
 * then it checks to see if a click has arrived so it can run its action. If the action
 * doesn't redirect to another screen then the menu item calls its draw method.
 *
 * Menu item add-ons can do whatever they like.
 *
 * This mixture of drawing and processing inside a loop has the advantage that a single
 * line can be used to represent a menu item, and that is the rationale for this design.
 *
 * One of the pitfalls of this method is that DOGM displays call the screen handler 2x,
 * 4x, or 8x per screen update to draw just one segment of the screen. As a result, any
 * menu item that exists in two screen segments is drawn and processed twice per screen
 * update. With each item processed 5, 10, 20, or 40 times the logic has to be simple.
 *
 * To avoid repetition and side-effects, function calls for testing menu item conditions
 * should be done before the menu loop (START_MENU / START_SCREEN).
 */

// CAUTION! When using menu items in a lambda or sub-function always use:
#define INJECT_MENU_ITEMS(FN) { FN; if (ui.screen_changed) return; }

/**
 * SCREEN_OR_MENU_LOOP generates header code for a screen or menu
 *
 *   menuTopIndex is the top menu line to display
 *   _lcdLineNr is the index of the LCD line (e.g., 0-3)
 *   _menuLineNr is the menu item to draw and process
 *   _thisItemNr is the index of each MENU_ITEM or STATIC_ITEM
 */
#define SCREEN_OR_MENU_LOOP(IS_MENU)                  \
  scroll_screen(IS_MENU ? 1 : LCD_HEIGHT, IS_MENU);   \
  int8_t _menuLineNr = menuTopIndex, _thisItemNr = 0; \
  UNUSED(_thisItemNr);                                \
  for (int8_t _lcdLineNr = 0; _lcdLineNr < LCD_HEIGHT; _lcdLineNr++, _menuLineNr++) { \
    _thisItemNr = 0

/**
 * START_SCREEN  Opening code for a screen having only static items.
 *               Do simplified scrolling of the entire screen.
 *
 * START_MENU    Opening code for a screen with menu items.
 *               Scroll as-needed to keep the selected line in view.
 */
#define START_SCREEN() SCREEN_OR_MENU_LOOP(false)
#define START_MENU() SCREEN_OR_MENU_LOOP(true)
#define NEXT_ITEM() (++_thisItemNr)
#define MY_LINE() (_menuLineNr == _thisItemNr)
#define HIGHLIGHTED() (menuIndex == _thisItemNr)
#define CLICKED() (HIGHLIGHTED() && ui.use_click())
#define SKIP_ITEM() NEXT_ITEM()
#define END_SCREEN() } screen_items = _thisItemNr
#define END_MENU() END_SCREEN()

/**
 * MENU_ITEM generates draw & handler code for a menu item, potentially calling:
 *
 *   MenuItem_<type>::draw(sel, row, label, arg3...)
 *   MenuItem_<type>::action(arg3...)
 *
 * Examples:
 *   BACK_ITEM(MSG_PREV_SCREEN)
 *     MenuItem_back::action(flabel, ...)
 *     MenuItem_back::draw(sel, row, flabel, ...)
 *
 *   ACTION_ITEM(MSG_PAUSE_PRINT, lcd_sdcard_pause)
 *     MenuItem_function::action(flabel, lcd_sdcard_pause)
 *     MenuItem_function::draw(sel, row, flabel, lcd_sdcard_pause)
 *
 *   EDIT_ITEM(int3, MSG_SPEED, &motion.feedrate_percentage, SPEED_EDIT_MIN, SPEED_EDIT_MAX)
 *     MenuItem_int3::action(flabel, &motion.feedrate_percentage, SPEED_EDIT_MIN, SPEED_EDIT_MAX)
 *     MenuItem_int3::draw(sel, row, flabel, &motion.feedrate_percentage, SPEED_EDIT_MIN, SPEED_EDIT_MAX)
 *
 * Variants use standard suffixes. N:Number Index, S:C-string for substitution, F:F-string label, f:F-string for substitution
 * _MENU_ITEM_F(TYPE, V...)              Item with optional data
 * _MENU_ITEM_N_S_F(TYPE, N, S, V...)    Item with index value, C-string, and optional data
 * _MENU_ITEM_N_f_F(TYPE, N, f, V...)    Item with index value and F-string
 * _MENU_ITEM_N_F(TYPE, N, V...)         Item with index value
 * _MENU_ITEM_S_F(TYPE, S, V...)         Item with a unique string
 * _MENU_ITEM_f_F(TYPE, f, V...)         Item with a unique F-string
 */

#if ENABLED(ENCODER_RATE_MULTIPLIER)
  #define _MENU_ITEM_MULTIPLIER_CHECK(USE_MULTIPLIER) do{ if (USE_MULTIPLIER) ui.enable_encoder_multiplier(true); }while(0)
#else
  #define _MENU_ITEM_MULTIPLIER_CHECK(USE_MULTIPLIER)
#endif

// Handle a click on a menu item and draw it. Return true if the item was clicked.
// An item class with an item() method shares that code between its items. Others get this code inline.
// A class derived from one that has item() inherits it, so it needs its own if its action or draw differ.
template<class T, typename... A>
FORCE_INLINE auto _menu_item(int, const bool sel, const uint8_t row, FSTR_P const flabel, A... a)
  -> decltype(T::item(sel, row, flabel, a...)) { return T::item(sel, row, flabel, a...); }

template<class T, typename... A>
FORCE_INLINE bool _menu_item(long, const bool sel, const uint8_t row, FSTR_P const flabel, A... a) {
  const bool clicked = sel && ui.use_click();
  if (clicked) {
    T::action(flabel, a...);
    if (ui.screen_changed) return true;
  }
  if (ui.should_draw()) T::draw(sel, row, flabel, a...);
  return clicked;
}

#define _MENU_INNER_F(TYPE, USE_MULTIPLIER, FLABEL, V...) do { \
  if (_menu_item<MenuItem_##TYPE>(0, HIGHLIGHTED(), _lcdLineNr, FLABEL, ##V)) { \
    _MENU_ITEM_MULTIPLIER_CHECK(USE_MULTIPLIER);               \
    if (ui.screen_changed) return;                             \
  }                                                            \
}while(0)

// Item with optional data
#define _MENU_ITEM_F(TYPE, V...) do { \
  if (MY_LINE()) {                    \
    _MENU_INNER_F(TYPE, ##V);         \
  }                                   \
  NEXT_ITEM();                        \
}while(0)

// Item with index value, C-string, and optional data
#define _MENU_ITEM_N_S_F(TYPE, N, S, V...) do{ \
  if (MY_LINE()) {                             \
    MenuItemBase::init(N, S);                  \
    _MENU_INNER_F(TYPE, ##V);                  \
  }                                            \
  NEXT_ITEM();                                 \
}while(0)

// Item with index value and F-string
#define _MENU_ITEM_N_f_F(TYPE, N, f, V...) do{ \
  if (MY_LINE()) {                             \
    MenuItemBase::init(N, f);                  \
    _MENU_INNER_F(TYPE, ##V);                  \
  }                                            \
  NEXT_ITEM();                                 \
}while(0)

// Item with index value
#define _MENU_ITEM_N_F(TYPE, N, V...) do{ \
  if (MY_LINE()) {                        \
    MenuItemBase::init(N);                \
    _MENU_INNER_F(TYPE, ##V);             \
  }                                       \
  NEXT_ITEM();                            \
}while(0)

// Items with a unique string
#define _MENU_ITEM_S_F(TYPE, S, V...) do{ \
  if (MY_LINE()) {                        \
    MenuItemBase::init(0, S);             \
    _MENU_INNER_F(TYPE, ##V);             \
  }                                       \
  NEXT_ITEM();                            \
}while(0)

// Items with a unique F-string
#define _MENU_ITEM_f_F(TYPE, f, V...) do{ \
  if (MY_LINE()) {                        \
    MenuItemBase::init(0, f);             \
    _MENU_INNER_F(TYPE, ##V);             \
  }                                       \
  NEXT_ITEM();                            \
}while(0)

// STATIC_ITEM draws a styled string with no highlight.
// Parameters: label [, style [, char *value] ]

// A static line has no selection. If the encoder put the selection here, move it on.
#define STATIC_SKIP() do{ if (HIGHLIGHTED()) menu_skip_static(); }while(0)

#define STATIC_ITEM_INNER_F(FLABEL, V...) do{       \
  STATIC_SKIP();                                    \
  if (ui.should_draw())                             \
    MenuItem_static::draw(_lcdLineNr, FLABEL, ##V); \
}while(0)

#define STATIC_ITEM_F(FLABEL, V...) do{ \
  if (MY_LINE())                        \
    STATIC_ITEM_INNER_F(FLABEL, ##V);   \
  NEXT_ITEM();                          \
}while(0)

#define STATIC_ITEM_N_F(N, FLABEL, V...) do{ \
  if (MY_LINE()) {                           \
    MenuItemBase::init(N);                   \
    STATIC_ITEM_INNER_F(FLABEL, ##V);        \
  }                                          \
  NEXT_ITEM();                               \
}while(0)

#define STATIC_ITEM_N_F_C(N, FLABEL, CSTR, V...) do{ \
  if (MY_LINE()) {                                   \
    MenuItemBase::init(N, CSTR);                     \
    STATIC_ITEM_INNER_F(FLABEL, ##V);                \
  }                                                  \
  NEXT_ITEM();                                       \
}while(0)

#define STATIC_ITEM_C(CSTR, V...) STATIC_ITEM_N_F_C(0, F("$"), CSTR, ##V)

// PSTRING_ITEM is like STATIC_ITEM but also takes a PSTR and style.

#define PSTRING_ITEM_F_P(FLABEL, PVAL, STYL) do{ \
  constexpr int m = 20;                          \
  char msg[m + 1];                               \
  if (MY_LINE()) {                               \
    msg[0] = ':'; msg[1] = ' ';                  \
    strlcpy_P(msg + 2, PVAL, m - 1);             \
    if (msg[m - 1] & 0x80) msg[m - 1] = '\0';    \
  }                                              \
  STATIC_ITEM_F(FLABEL, STYL, msg);              \
}while(0)

#define PSTRING_ITEM_N_F_P(N, V...) do{ \
  if (MY_LINE()) MenuItemBase::init(N); \
  PSTRING_ITEM_F_P(V);                  \
}while(0)

#define PSTRING_ITEM_N_P(N, LABEL, V...)          PSTRING_ITEM_N_F_P(N, GET_TEXT_F(LABEL), ##V)
#define PSTRING_ITEM_P(LABEL, V...)                 PSTRING_ITEM_F_P(GET_TEXT_F(LABEL), ##V)
#define PSTRING_ITEM(LABEL, S, V...)                  PSTRING_ITEM_P(LABEL, PSTR(S), ##V)

#define STATIC_ITEM(LABEL, V...)                       STATIC_ITEM_F(GET_TEXT_F(LABEL), ##V)
#define STATIC_ITEM_N(N, LABEL, V...)                STATIC_ITEM_N_F(N, GET_TEXT_F(LABEL), ##V)

// Menu item with index and composed C-string substitution
#define MENU_ITEM_N_S_F(TYPE, N, S, FLABEL, V...)   _MENU_ITEM_N_S_F(TYPE, N, S, false, FLABEL, ##V)
#define MENU_ITEM_N_S(TYPE, N, S, LABEL, V...)       MENU_ITEM_N_S_F(TYPE, N, S, GET_TEXT_F(LABEL), ##V)

// Menu item with composed C-string substitution
#define MENU_ITEM_S_F(TYPE, S, FLABEL, V...)          _MENU_ITEM_S_F(TYPE, S, false, FLABEL, ##V)
#define MENU_ITEM_S(TYPE, S, LABEL, V...)              MENU_ITEM_S_F(TYPE, S, GET_TEXT_F(LABEL), ##V)

// Menu item substitution, indexed
#define MENU_ITEM_N_F(TYPE, N, FLABEL, V...)          _MENU_ITEM_N_F(TYPE, N, false, FLABEL, ##V)
#define MENU_ITEM_N(TYPE, N, LABEL, V...)              MENU_ITEM_N_F(TYPE, N, GET_TEXT_F(LABEL), ##V)

// Basic menu items, no substitution
#define MENU_ITEM_F(TYPE, FLABEL, V...)                 _MENU_ITEM_F(TYPE, false, FLABEL, ##V)
#define MENU_ITEM(TYPE, LABEL, V...)                     MENU_ITEM_F(TYPE, GET_TEXT_F(LABEL), ##V)

// Predefined menu item types //

// BACK_ITEM rewinds the menu history
#if ENABLED(NO_BACK_MENU_ITEM)
  #define BACK_ITEM_F(FLABEL)   NOOP
  #define BACK_ITEM(LABEL)      NOOP
  #define BACK_ITEM_N(N, LABEL) NOOP
#elif ENABLED(GENERIC_BACK_MENU_ITEM)
  #define BACK_ITEM_F(V...)                              MENU_ITEM_F(back, GET_TEXT_F(MSG_BACK))
  #define BACK_ITEM(V...)                                  MENU_ITEM(back, MSG_BACK)
  #define BACK_ITEM_N BACK_ITEM
#else
  #define BACK_ITEM_F(FLABEL)                            MENU_ITEM_F(back, FLABEL)
  #define BACK_ITEM(LABEL)                                 MENU_ITEM(back, LABEL)
  #define BACK_ITEM_N(N, LABEL)                          MENU_ITEM_N(back, N, LABEL)
#endif

// ACTION_ITEM runs a simple void callback or lambda
#define ACTION_ITEM_N_S_F(N, S, FLABEL, ACTION)      MENU_ITEM_N_S_F(function, N, S, FLABEL, ACTION)
#define ACTION_ITEM_N_S(N, S, LABEL, ACTION)       ACTION_ITEM_N_S_F(N, S, GET_TEXT_F(LABEL), ACTION)
#define ACTION_ITEM_S_F(S, FLABEL, ACTION)             MENU_ITEM_S_F(function, S, FLABEL, ACTION)
#define ACTION_ITEM_S(S, LABEL, ACTION)              ACTION_ITEM_S_F(S, GET_TEXT_F(LABEL), ACTION)
#define ACTION_ITEM_N_F(N, FLABEL, ACTION)             MENU_ITEM_N_F(function, N, FLABEL, ACTION)
#define ACTION_ITEM_N(N, LABEL, ACTION)              ACTION_ITEM_N_F(N, GET_TEXT_F(LABEL), ACTION)
#define ACTION_ITEM_F(FLABEL, ACTION)                    MENU_ITEM_F(function, FLABEL, ACTION)
#define ACTION_ITEM(LABEL, ACTION)                     ACTION_ITEM_F(GET_TEXT_F(LABEL), ACTION)

// GCODES_ITEM injects one or more G-codes into the queue if possible.
#define GCODES_ITEM_N_S_F(N, S, FLABEL, GCODES)      MENU_ITEM_N_S_F(gcode, N, S, FLABEL, GCODES)
#define GCODES_ITEM_N_S(N, S, LABEL, GCODES)       GCODES_ITEM_N_S_F(N, S, GET_TEXT_F(LABEL), GCODES)
#define GCODES_ITEM_S_F(S, FLABEL, GCODES)             MENU_ITEM_S_F(gcode, S, FLABEL, GCODES)
#define GCODES_ITEM_S(S, LABEL, GCODES)              GCODES_ITEM_S_F(S, GET_TEXT_F(LABEL), GCODES)
#define GCODES_ITEM_N_F(N, FLABEL, GCODES)             MENU_ITEM_N_F(gcode, N, FLABEL, GCODES)
#define GCODES_ITEM_N(N, LABEL, GCODES)              GCODES_ITEM_N_F(N, GET_TEXT_F(LABEL), GCODES)
#define GCODES_ITEM_F(FLABEL, GCODES)                    MENU_ITEM_F(gcode, FLABEL, GCODES)
#define GCODES_ITEM(LABEL, GCODES)                     GCODES_ITEM_F(GET_TEXT_F(LABEL), GCODES)

// GCODES_ITEM runs some G-code now. Only use for G-code that returns immediately!
#define COMMAND_ITEM_N_S_F(N, S, FLABEL, GCODES)     MENU_ITEM_N_S_F(command, N, S, FLABEL, GCODES)
#define COMMAND_ITEM_N_S(N, S, LABEL, GCODES)     COMMAND_ITEM_N_S_F(N, S, GET_TEXT_F(LABEL), GCODES)
#define COMMAND_ITEM_S_F(S, FLABEL, GCODES)            MENU_ITEM_S_F(command, S, FLABEL, GCODES)
#define COMMAND_ITEM_S(S, LABEL, GCODES)            COMMAND_ITEM_S_F(S, GET_TEXT_F(LABEL), GCODES)
#define COMMAND_ITEM_N_F(N, FLABEL, GCODES)            MENU_ITEM_N_F(command, N, FLABEL, GCODES)
#define COMMAND_ITEM_N(N, LABEL, GCODES)            COMMAND_ITEM_N_F(N, GET_TEXT_F(LABEL), GCODES)
#define COMMAND_ITEM_F(FLABEL, GCODES)                   MENU_ITEM_F(command, FLABEL, GCODES)
#define COMMAND_ITEM(LABEL, GCODES)                   COMMAND_ITEM_F(GET_TEXT_F(LABEL), GCODES)

// SUBMENU navigates to a new menu, pushing to history
#define SUBMENU_N_S_F(N, S, FLABEL, DEST)            MENU_ITEM_N_S_F(submenu, N, S, FLABEL, DEST)
#define SUBMENU_N_S(N, S, LABEL, DEST)                 SUBMENU_N_S_F(N, S, GET_TEXT_F(LABEL), DEST)
#define SUBMENU_S_F(S, FLABEL, DEST)                   MENU_ITEM_S_F(submenu, S, FLABEL, DEST)
#define SUBMENU_S(S, LABEL, DEST)                        SUBMENU_S_F(S, GET_TEXT_F(LABEL), DEST)
#define SUBMENU_N_F(N, FLABEL, DEST)                   MENU_ITEM_N_F(submenu, N, FLABEL, DEST)
#define SUBMENU_N(N, LABEL, DEST)                        SUBMENU_N_F(N, GET_TEXT_F(LABEL), DEST)
#define SUBMENU_F(FLABEL, DEST)                          MENU_ITEM_F(submenu, FLABEL, DEST)
#define SUBMENU(LABEL, DEST)                               SUBMENU_F(GET_TEXT_F(LABEL), DEST)

// EDIT_ITEM runs the edit screen with parameter for label, variable ref, value range, callback, etc.
#define EDIT_ITEM_N_S_F(TYPE, N, S, FLABEL, V...)    MENU_ITEM_N_S_F(TYPE, N, S, FLABEL, ##V)
#define EDIT_ITEM_N_S(TYPE, N, S, LABEL, V...)       EDIT_ITEM_N_S_F(TYPE, N, S, GET_TEXT_F(LABEL), ##V)
#define EDIT_ITEM_S_F(TYPE, S, FLABEL, V...)           MENU_ITEM_S_F(TYPE, S, FLABEL, ##V)
#define EDIT_ITEM_S(TYPE, S, LABEL, V...)              EDIT_ITEM_S_F(TYPE, S, GET_TEXT_F(LABEL), ##V)
#define EDIT_ITEM_N_F(TYPE, N, FLABEL, V...)           MENU_ITEM_N_F(TYPE, N, FLABEL, ##V)
#define EDIT_ITEM_N(TYPE, N, LABEL, V...)              EDIT_ITEM_N_F(TYPE, N, GET_TEXT_F(LABEL), ##V)
#define EDIT_ITEM_F(TYPE, FLABEL, V...)                  MENU_ITEM_F(TYPE, FLABEL, ##V)
#define EDIT_ITEM(TYPE, LABEL, V...)                     EDIT_ITEM_F(TYPE, GET_TEXT_F(LABEL), ##V)

// SLIDER_ITEM is an EDIT_ITEM that shows a slider on the menu line and is adjusted there
#if HAS_SLIDER_ITEM
  #define _SLIDER_ITEM_N(TYPE, V...)                     EDIT_ITEM_N(slider_##TYPE, ##V)
  #define SLIDER_ITEM_N(TYPE, V...)                      _SLIDER_ITEM_N(TYPE, ##V)
  #define _SLIDER_ITEM(TYPE, V...)                       EDIT_ITEM(slider_##TYPE, ##V)
  #define SLIDER_ITEM(TYPE, V...)                        _SLIDER_ITEM(TYPE, ##V)
#endif

// EDIT_ITEM_FAST runs EDIT_ITEM with accelerated click-wheel behavior
#define EDIT_ITEM_FAST_N_S_F(TYPE, N, S, FLABEL, V...)  _MENU_ITEM_N_S_F(TYPE, N, S, true, FLABEL, ##V)
#define EDIT_ITEM_FAST_N_S(TYPE, N, S, LABEL, V...) EDIT_ITEM_FAST_N_S_F(TYPE, N, S, true, GET_TEXT_F(LABEL), ##V)
#define EDIT_ITEM_FAST_S_F(TYPE, S, FLABEL, V...)         _MENU_ITEM_S_F(TYPE, S, true, FLABEL, ##V)
#define EDIT_ITEM_FAST_S(TYPE, S, LABEL, V...)        EDIT_ITEM_FAST_S_F(TYPE, S, GET_TEXT_F(LABEL), ##V)
#define EDIT_ITEM_FAST_N_F(TYPE, N, FLABEL, V...)         _MENU_ITEM_N_F(TYPE, N, true, FLABEL, ##V)
#define EDIT_ITEM_FAST_N(TYPE, N, LABEL, V...)        EDIT_ITEM_FAST_N_F(TYPE, N, GET_TEXT_F(LABEL), ##V)
#define EDIT_ITEM_FAST_F(TYPE, FLABEL, V...)                _MENU_ITEM_F(TYPE, true, FLABEL, ##V)
#define EDIT_ITEM_FAST(TYPE, LABEL, V...)               EDIT_ITEM_FAST_F(TYPE, GET_TEXT_F(LABEL), ##V)

// F-string substitution instead of C-string //

#define MENU_ITEM_N_f_F(TYPE, N, f, FLABEL, V...)   _MENU_ITEM_N_f_F(TYPE, N, f, false, FLABEL, ##V)
#define MENU_ITEM_N_f(TYPE, N, f, LABEL, V...)       MENU_ITEM_N_f_F(TYPE, N, f, GET_TEXT_F(LABEL), ##V)
#define MENU_ITEM_f_F(TYPE, f, FLABEL, V...)          _MENU_ITEM_f_F(TYPE, f, false, FLABEL, ##V)
#define MENU_ITEM_f(TYPE, f, LABEL, V...)              MENU_ITEM_f_F(TYPE, f, GET_TEXT_F(LABEL), ##V)

#define ACTION_ITEM_N_f_F(N, f, FLABEL, ACTION)      MENU_ITEM_N_f_F(function, N, f, FLABEL, ACTION)
#define ACTION_ITEM_N_f(N, f, LABEL, ACTION)       ACTION_ITEM_N_f_F(N, f, GET_TEXT_F(LABEL), ACTION)
#define ACTION_ITEM_f_F(f, FLABEL, ACTION)             MENU_ITEM_f_F(function, f, FLABEL, ACTION)
#define ACTION_ITEM_f(f, LABEL, ACTION)              ACTION_ITEM_f_F(f, GET_TEXT_F(LABEL), ACTION)

#define GCODES_ITEM_N_f_F(N, f, FLABEL, GCODES)      MENU_ITEM_N_f_F(gcode, N, f, FLABEL, GCODES)
#define GCODES_ITEM_N_f(N, f, LABEL, GCODES)       GCODES_ITEM_N_f_F(N, f, GET_TEXT_F(LABEL), GCODES)
#define GCODES_ITEM_f_F(f, FLABEL, GCODES)             MENU_ITEM_f_F(gcode, f, FLABEL, GCODES)
#define GCODES_ITEM_f(f, LABEL, GCODES)              GCODES_ITEM_f_F(f, GET_TEXT_F(LABEL), GCODES)

#define COMMAND_ITEM_N_f_F(N, f, FLABEL, GCODES)     MENU_ITEM_N_f_F(gcode, N, f, FLABEL, GCODES)
#define COMMAND_ITEM_N_f(N, f, LABEL, GCODES)      COMMAND_ITEM_N_f_F(N, f, GET_TEXT_F(LABEL), GCODES)
#define COMMAND_ITEM_f_F(f, FLABEL, GCODES)            MENU_ITEM_f_F(gcode, f, FLABEL, GCODES)
#define COMMAND_ITEM_f(f, LABEL, GCODES)             COMMAND_ITEM_f_F(f, GET_TEXT_F(LABEL), GCODES)

#define SUBMENU_N_f_F(N, f, FLABEL, DEST)            MENU_ITEM_N_f_F(submenu, N, f, FLABEL, DEST)
#define SUBMENU_N_f(N, f, LABEL, DEST)                 SUBMENU_N_f_F(N, f, GET_TEXT_F(LABEL), DEST)
#define SUBMENU_f_F(f, FLABEL, DEST)                   MENU_ITEM_f_F(submenu, f, FLABEL, DEST)
#define SUBMENU_f(f, LABEL, DEST)                        SUBMENU_f_F(f, GET_TEXT_F(LABEL), DEST)

#define EDIT_ITEM_N_f_F(TYPE, N, f, FLABEL, V...)    MENU_ITEM_N_f_F(TYPE, N, f, FLABEL, ##V)
#define EDIT_ITEM_N_f(TYPE, N, f, LABEL, V...)       EDIT_ITEM_N_f_F(TYPE, N, f, GET_TEXT_F(LABEL), ##V)
#define EDIT_ITEM_f_F(TYPE, f, FLABEL, V...)           MENU_ITEM_f_F(TYPE, f, FLABEL, ##V)
#define EDIT_ITEM_f(TYPE, f, LABEL, V...)              EDIT_ITEM_f_F(TYPE, f, GET_TEXT_F(LABEL), ##V)

#define EDIT_ITEM_FAST_N_f_F(TYPE, N, f, FLABEL, V...)  _MENU_ITEM_N_f_F(TYPE, N, f, true, FLABEL, ##V)
#define EDIT_ITEM_FAST_N_f(TYPE, N, f, LABEL, V...) EDIT_ITEM_FAST_N_f_F(TYPE, N, f, true, GET_TEXT_F(LABEL), ##V)
#define EDIT_ITEM_FAST_f_F(TYPE, f, FLABEL, V...)         _MENU_ITEM_f_F(TYPE, f, true, FLABEL, ##V)
#define EDIT_ITEM_FAST_f(TYPE, f, LABEL, V...)        EDIT_ITEM_FAST_f_F(TYPE, f, GET_TEXT_F(LABEL), ##V)

// Confirm Item inner part with Main label and YES/NO labels, etc.
#define _CONFIRM_ITEM_INNER_F(FLABEL, V...) do {             \
  if (CLICKED()) {                                           \
    ui.push_current_screen();                                \
    ui.goto_screen([]{MenuItem_confirm::select_screen(V);}); \
    return;                                                  \
  }                                                          \
  if (ui.should_draw()) MenuItem_confirm::draw               \
    (HIGHLIGHTED(), _lcdLineNr, FLABEL, ##V);                \
}while(0)

// Confirm Item with Main label, YES/NO labels, etc.
#define _CONFIRM_ITEM_F(FLABEL, V...) do { \
  if (MY_LINE()) {                         \
    _CONFIRM_ITEM_INNER_F(FLABEL, ##V);    \
  }                                        \
  NEXT_ITEM();                             \
}while(0)

// Confirm Item with Index, String, YES/NO labels, etc.
#define _CONFIRM_ITEM_N_S_F(N, S, V...) do{ \
  if (MY_LINE()) {                          \
    MenuItemBase::init(N, S);               \
    _CONFIRM_ITEM_INNER_F(V);               \
  }                                         \
  NEXT_ITEM();                              \
}while(0)

// Indexed items set a global index value
#define _CONFIRM_ITEM_N_F(N, V...)              _CONFIRM_ITEM_N_S_F(N, nullptr, V)

#define CONFIRM_ITEM_F(FLABEL,A,B,V...)         _CONFIRM_ITEM_F(FLABEL, GET_TEXT_F(A), GET_TEXT_F(B), ##V)
#define CONFIRM_ITEM(LABEL, V...)                CONFIRM_ITEM_F(GET_TEXT_F(LABEL), ##V)

#define YESNO_ITEM_F(FLABEL, V...)               CONFIRM_ITEM_F(FLABEL, MSG_YES, MSG_NO, ##V)
#define YESNO_ITEM(LABEL, V...)                    YESNO_ITEM_F(GET_TEXT_F(LABEL), ##V)

#define CONFIRM_ITEM_N_S_F(N,S,FLABEL,A,B,V...) _CONFIRM_ITEM_N_S_F(N, S, FLABEL, GET_TEXT_F(A), GET_TEXT_F(B), ##V)
#define CONFIRM_ITEM_N_S(N,S,LABEL,V...)         CONFIRM_ITEM_N_S_F(N, S, GET_TEXT_F(LABEL), ##V)
#define CONFIRM_ITEM_N_F(N,FLABEL,A,B,V...)       _CONFIRM_ITEM_N_F(N, FLABEL, GET_TEXT_F(A), GET_TEXT_F(B), ##V)
#define CONFIRM_ITEM_N(N,LABEL, V...)              CONFIRM_ITEM_N_F(N, GET_TEXT_F(LABEL), ##V)

#define YESNO_ITEM_N_S_F(N,S,FLABEL, V...)       CONFIRM_ITEM_N_S_F(N, S, FLABEL, MSG_YES, MSG_NO, ##V)
#define YESNO_ITEM_N_S(N,S,LABEL, V...)            YESNO_ITEM_N_S_F(N, S, GET_TEXT_F(LABEL), ##V)
#define YESNO_ITEM_N_F(N,FLABEL, V...)             CONFIRM_ITEM_N_F(N, FLABEL, MSG_YES, MSG_NO, ##V)
#define YESNO_ITEM_N(N,LABEL, V...)                  YESNO_ITEM_N_F(N, GET_TEXT_F(LABEL), ##V)

#if ENABLED(LCD_BED_TRAMMING)
  void _lcd_bed_tramming();
#endif

#if HAS_FAN

  #include "../../module/temperature.h"

  inline void on_fan_update() {
    thermalManager.set_fan_speed(MenuItemBase::itemIndex, editable.uint8);
    TERN_(LASER_SYNCHRONOUS_M106_M107, planner.buffer_sync_block(BLOCK_BIT_SYNC_FANS));
  }

  // A fan speed, as a slider that sets the fan as it moves or as a number to edit
  #if ENABLED(GUI_SLIDER_FAN_SPEED)
    #define FAN_SPEED_ITEM_N(N, LABEL, PTR, LO, CB) SLIDER_ITEM_N(percent, N, LABEL, PTR, LO, 255, CB, true)
  #else
    #define FAN_SPEED_ITEM_N(N, LABEL, PTR, LO, CB) EDIT_ITEM_FAST_N(percent, N, LABEL, PTR, LO, 255, CB)
  #endif

  #if ENABLED(EXTRA_FAN_SPEED)
    #define EDIT_EXTRA_FAN_SPEED(V...) FAN_SPEED_ITEM_N(V, nullptr)
  #else
    #define EDIT_EXTRA_FAN_SPEED(...)
  #endif

  #if FAN_COUNT == 1
    #define MSG_FIRST_FAN_SPEED       MSG_FAN_SPEED
    #define MSG_EXTRA_FIRST_FAN_SPEED MSG_EXTRA_FAN_SPEED
  #else
    #define MSG_FIRST_FAN_SPEED       MSG_FAN_SPEED_N
    #define MSG_EXTRA_FIRST_FAN_SPEED MSG_EXTRA_FAN_SPEED_N
  #endif

  #define _FAN_EDIT_ITEMS(F,L) do{ \
    editable.uint8 = fans[F].speed; \
    FAN_SPEED_ITEM_N(F, MSG_##L, &editable.uint8, 0, on_fan_update); \
    EDIT_EXTRA_FAN_SPEED(F, MSG_EXTRA_##L, &fans[F].extra.speed, 3); \
  }while(0)

  #if FAN_COUNT > 1
    #define FAN_EDIT_ITEMS(F) _FAN_EDIT_ITEMS(F, FAN_SPEED_N)
  #endif

  #define SNFAN(N) (ENABLED(SINGLENOZZLE_STANDBY_FAN) && !HAS_FAN##N && (N) < EXTRUDERS)

  #if SNFAN(1) || SNFAN(2) || SNFAN(3) || SNFAN(4) || SNFAN(5) || SNFAN(6) || SNFAN(7)
    #define DEFINE_SINGLENOZZLE_ITEM() \
      auto singlenozzle_item = [&](const uint8_t f) { \
        editable.uint8 = thermalManager.singlenozzle_fan_speed[f]; \
        FAN_SPEED_ITEM_N(f, MSG_STORED_FAN_N, &editable.uint8, 0, on_fan_update); \
      }
  #else
    #define DEFINE_SINGLENOZZLE_ITEM() NOOP
  #endif

#endif // HAS_FAN
