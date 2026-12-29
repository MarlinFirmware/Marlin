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

//
// LED Menu
//

#include "../../inc/MarlinConfigPre.h"

#if HAS_MARLINUI_MENU && ANY(LED_CONTROL_MENU, CASE_LIGHT_MENU)

#include "menu_item.h"

#if ANY(LED_CONTROL_MENU, LED_COLOR_PRESETS, NEO2_COLOR_PRESETS, NEOPIXEL2_SEPARATE)
  #include "../../feature/leds/leds.h"
#endif

#if ENABLED(PSU_CONTROL)
  #include "../../feature/power.h"
#endif

#if ENABLED(CASE_LIGHT_MENU)
  #include "../../feature/caselight.h"

  #if CASELIGHT_USES_BRIGHTNESS
    void menu_case_light() {
      START_MENU();
      BACK_ITEM(MSG_CONFIGURATION);
      TERN(GUI_SLIDER_CASE_LIGHT, SLIDER_ITEM, EDIT_ITEM)(percent, MSG_CASE_LIGHT_BRIGHTNESS, &caselight.brightness, 0, 255, caselight.update_brightness, true);
      EDIT_ITEM(bool, MSG_CASE_LIGHT, &caselight.on, caselight.update_enabled);
      END_MENU();
    }
  #endif
#endif

#if ENABLED(NEO2_COLOR_PRESETS)
  #define MSG_LIGHT2_PRESETS TERN(BIQU_BX_TFT70, MSG_LIGHT_ENCODER_PRESETS, MSG_NEO2_PRESETS)
#endif

#if ENABLED(LED_COLOR_PRESETS)

  void menu_led_presets() {
    START_MENU();
    #if LCD_HEIGHT > 2
      STATIC_ITEM(MSG_LED_PRESETS, SS_DEFAULT|SS_INVERT);
    #endif
    BACK_ITEM(MSG_LED_CONTROL);
    ACTION_ITEM(MSG_SET_LEDS_WHITE,  leds.set_white);
    ACTION_ITEM(MSG_SET_LEDS_RED,    leds.set_red);
    ACTION_ITEM(MSG_SET_LEDS_ORANGE, leds.set_orange);
    ACTION_ITEM(MSG_SET_LEDS_YELLOW, leds.set_yellow);
    ACTION_ITEM(MSG_SET_LEDS_GREEN,  leds.set_green);
    ACTION_ITEM(MSG_SET_LEDS_BLUE,   leds.set_blue);
    ACTION_ITEM(MSG_SET_LEDS_INDIGO, leds.set_indigo);
    ACTION_ITEM(MSG_SET_LEDS_VIOLET, leds.set_violet);
    END_MENU();
  }

#endif // LED_COLOR_PRESETS

#if ENABLED(NEO2_COLOR_PRESETS)

  void menu_leds2_presets() {
    START_MENU();
    #if LCD_HEIGHT > 2
      STATIC_ITEM(MSG_LIGHT2_PRESETS, SS_DEFAULT|SS_INVERT);
    #endif
    BACK_ITEM(MSG_LED_CONTROL);
    ACTION_ITEM(MSG_SET_LEDS_WHITE,  leds2.set_white);
    ACTION_ITEM(MSG_SET_LEDS_RED,    leds2.set_red);
    ACTION_ITEM(MSG_SET_LEDS_ORANGE, leds2.set_orange);
    ACTION_ITEM(MSG_SET_LEDS_YELLOW, leds2.set_yellow);
    ACTION_ITEM(MSG_SET_LEDS_GREEN,  leds2.set_green);
    ACTION_ITEM(MSG_SET_LEDS_BLUE,   leds2.set_blue);
    ACTION_ITEM(MSG_SET_LEDS_INDIGO, leds2.set_indigo);
    ACTION_ITEM(MSG_SET_LEDS_VIOLET, leds2.set_violet);
    END_MENU();
  }

#endif // NEO2_COLOR_PRESETS

#if ENABLED(LED_CONTROL_MENU)

  // A color or brightness value of a light, as a slider or a number to edit
  #if ENABLED(GUI_SLIDER_LEDS)
    #define LED_VALUE_ITEM(LABEL, SHORT, L, C) SLIDER_ITEM(uint8, SHORT, &L.color.C, 0, 255, L.update, true)
  #else
    #define LED_VALUE_ITEM(LABEL, SHORT, L, C) EDIT_ITEM(uint8, LABEL, &L.color.C, 0, 255, L.update, true)
  #endif

  void menu_led_custom() {
    START_MENU();
    BACK_ITEM(MSG_LED_CONTROL);

    #if ENABLED(NEOPIXEL2_SEPARATE)
      STATIC_ITEM_N(1, MSG_LED_CHANNEL_N, SS_DEFAULT|SS_INVERT);
    #endif

    LED_VALUE_ITEM(MSG_INTENSITY_R, MSG_SET_LEDS_RED, leds, r);
    LED_VALUE_ITEM(MSG_INTENSITY_G, MSG_SET_LEDS_GREEN, leds, g);
    LED_VALUE_ITEM(MSG_INTENSITY_B, MSG_SET_LEDS_BLUE, leds, b);
    #if HAS_WHITE_LED
      LED_VALUE_ITEM(MSG_INTENSITY_W, MSG_SET_LEDS_WHITE, leds, w);
    #endif
    #if ENABLED(NEOPIXEL_LED)
      LED_VALUE_ITEM(MSG_LED_BRIGHTNESS, MSG_LED_BRIGHTNESS, leds, i);
    #endif

    #if ENABLED(NEOPIXEL2_SEPARATE)
      STATIC_ITEM_N(2, MSG_LED_CHANNEL_N, SS_DEFAULT|SS_INVERT);
      LED_VALUE_ITEM(MSG_INTENSITY_R, MSG_SET_LEDS_RED, leds2, r);
      LED_VALUE_ITEM(MSG_INTENSITY_G, MSG_SET_LEDS_GREEN, leds2, g);
      LED_VALUE_ITEM(MSG_INTENSITY_B, MSG_SET_LEDS_BLUE, leds2, b);
      #if HAS_WHITE_LED2
        LED_VALUE_ITEM(MSG_INTENSITY_W, MSG_SET_LEDS_WHITE, leds2, w);
      #endif
      LED_VALUE_ITEM(MSG_NEO2_BRIGHTNESS, MSG_NEO2_BRIGHTNESS, leds2, i);
    #endif

    END_MENU();
  }

#endif // LED_CONTROL_MENU

void menu_led() {
  #if ENABLED(CASE_LIGHT_MENU)
    const bool has_bright = TERN0(CASELIGHT_USES_BRIGHTNESS, caselight.has_brightness());
  #endif

  START_MENU();
  BACK_ITEM(MSG_MAIN_MENU);

  #if ENABLED(LED_CONTROL_MENU)
    if (TERN1(PSU_CONTROL, powerManager.psu_on)) {
      editable.state = leds.lights_on;
      #if ENABLED(NEOPIXEL2_SEPARATE) && DISABLED(BIQU_BX_TFT70)
        EDIT_ITEM_N(bool, 1, MSG_LIGHT_N, &editable.state, leds.toggle);
      #else
        EDIT_ITEM(bool, MSG_LIGHTS, &editable.state, leds.toggle);
      #endif
    }
  #endif

  #if ENABLED(LED_COLOR_PRESETS)
    ACTION_ITEM(MSG_SET_LEDS_DEFAULT, [] { leds.set_default(); ui.refresh(); } );
    SUBMENU(MSG_LED_PRESETS, menu_led_presets);
  #endif

  #if ENABLED(NEOPIXEL2_SEPARATE)
    editable.state = leds2.lights_on;
    #if ENABLED(BIQU_BX_TFT70)
      EDIT_ITEM(bool, MSG_LIGHT_ENCODER, &editable.state, leds2.toggle);
    #else
      EDIT_ITEM_N(bool, 2, MSG_LIGHT_N, &editable.state, leds2.toggle);
    #endif
    #if ENABLED(NEO2_COLOR_PRESETS)
      ACTION_ITEM(MSG_SET_LEDS_DEFAULT, leds2.set_default);
      SUBMENU(MSG_LIGHT2_PRESETS, menu_leds2_presets);
    #endif
  #endif

  //
  // Directly set RGBW and Brightness
  //
  #if ENABLED(LED_CONTROL_MENU)
    SUBMENU(MSG_CUSTOM_LEDS, menu_led_custom);
  #endif

  //
  // Set Case light on/off/brightness
  //
  #if ENABLED(CASE_LIGHT_MENU)
    if (has_bright) {
      #if CASELIGHT_USES_BRIGHTNESS
        SUBMENU(MSG_CASE_LIGHT, menu_case_light);
      #endif
    }
    else
      EDIT_ITEM(bool, MSG_CASE_LIGHT, &caselight.on, caselight.update_enabled);
  #endif

  END_MENU();
}

#endif // HAS_MARLINUI_MENU && (LED_CONTROL_MENU || CASE_LIGHT_MENU)
