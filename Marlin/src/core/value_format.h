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

/**
 * value_format.h - Value formats shared by Settings, MarlinUI menus, and other UIs
 *
 * A ValueFormat_NAME struct bundles a primitive storage type, a string function,
 * and a scale factor for editing / display. MarlinUI wraps each one in a
 * TMenuEditItem<ValueFormat_NAME> named MenuItem_NAME for use by EDIT_ITEM(NAME, ...).
 *
 * A Setting<> names one of these formats, so it can be edited and drawn
 * without a menu item having to repeat the format.
 *
 * For example, DEFINE_VALUE_FORMAT(percent, uint8_t, ui8tostr4pctrj, 100.f/255.f, +0.5f) expands into:
 *
 *   struct ValueFormat_percent {
 *     typedef uint8_t type_t;
 *     static float scaleVal() { return 1; }
 *     static int32_t scaleToEncoder(const type_t &value) { return value * (100.f/255.f) +0.5f; }
 *     static type_t unscaleEncoder(const int32_t value) { return type_t(value) / (100.f/255.f) +0.5f; }
 *     static const char* strfunc(const type_t &value) { return ui8tostr4pctrj(_DOFIX(uint8_t,value)); }
 *   };
 *   typedef TMenuEditItem<ValueFormat_percent> MenuItem_percent;
 */

#include "../inc/MarlinConfigPre.h"
#include "../libs/numtostr.h"

// Defined by MarlinUI (lcd/menu/menu_item.h). A typedef of an incomplete template is fine.
template<typename NAME> class TMenuEditItem;

#define __DOFIXfloat PROBE()
#define _DOFIX(TYPE,V) TYPE(TERN(IS_PROBE(__DOFIX##TYPE),FIXFLOAT(V),(V)))
// Types whose STRFUNC displays the encoder value instead of the stored value (e.g., 0-255 shown as 0-100%)
#define __SHOWENCpercent PROBE()

#define DEFINE_VALUE_FORMAT(NAME, TYPE, STRFUNC, SCALE, ETC...) \
  struct ValueFormat_##NAME { \
    typedef TYPE type_t; \
    /* Encoder units per displayed unit, for converting a typed value */ \
    static float scaleVal()   { return TERN(IS_PROBE(__SHOWENC##NAME), 1, SCALE); } \
    static int32_t scaleToEncoder(const type_t &value) { return value * (SCALE) ETC; } \
    static type_t unscaleEncoder(const int32_t value) { return type_t(value) / (SCALE) ETC; } \
    static const char* strfunc(const type_t &value) { return STRFUNC(_DOFIX(TYPE,value)); } \
  }; \
  typedef TMenuEditItem<ValueFormat_##NAME> MenuItem_##NAME

//                  NAME         TYPE      STRFUNC          SCALE         ROUND
DEFINE_VALUE_FORMAT(percent     ,uint8_t  ,ui8tostr4pctrj  , 100.f/255.f, + 0.5f   ); // 100%       right-justified
DEFINE_VALUE_FORMAT(percent_3   ,uint8_t  ,pcttostrpctrj   ,   1                   ); // 100%       right-justified
DEFINE_VALUE_FORMAT(int3        ,int16_t  ,i16tostr3rj     ,   1                   ); // 123, -12   right-justified
DEFINE_VALUE_FORMAT(int4        ,int16_t  ,i16tostr4signrj ,   1                   ); // 1234, -123 right-justified
DEFINE_VALUE_FORMAT(int8        ,int8_t   ,i8tostr3rj      ,   1                   ); // 123, -12   right-justified
DEFINE_VALUE_FORMAT(uint8       ,uint8_t  ,ui8tostr3rj     ,   1                   ); // 123        right-justified
DEFINE_VALUE_FORMAT(uint16_3    ,uint16_t ,ui16tostr3rj    ,   1                   ); // 123        right-justified
DEFINE_VALUE_FORMAT(uint16_4    ,uint16_t ,ui16tostr4rj    ,   0.1f                ); // 1234       right-justified
DEFINE_VALUE_FORMAT(uint16_5    ,uint16_t ,ui16tostr5rj    ,   0.01f               ); // 12345      right-justified
DEFINE_VALUE_FORMAT(float3      ,float    ,ftostr3rj       ,   1                   ); // 123        right-justified
DEFINE_VALUE_FORMAT(float42_52  ,float    ,ftostr42_52     , 100        , + 0.001f ); // _2.34, 12.34, -2.34 or 123.45, -23.45
DEFINE_VALUE_FORMAT(float43     ,float    ,ftostr43sign    ,1000        , + 0.0001f); // -1.234, _1.234, +1.234
DEFINE_VALUE_FORMAT(float53     ,float    ,ftostr53sign    ,1000        , + 0.0001f); // -12.345, _2.345, +2.345
DEFINE_VALUE_FORMAT(float54     ,float    ,ftostr54sign   ,10000       , + 0.00001f); // -1.2345, _1.2345, +1.2345
DEFINE_VALUE_FORMAT(float4      ,float    ,ftostr4sign     ,   1                   ); // 1234       right-justified
DEFINE_VALUE_FORMAT(float5      ,float    ,ftostr5rj       ,   1                   ); // 12345      right-justified
DEFINE_VALUE_FORMAT(float5_25   ,float    ,ftostr5rj       ,   0.04f               ); // 12345      right-justified (25 increment)
DEFINE_VALUE_FORMAT(float31     ,float    ,ftostr31rj      ,  10        , + 0.01f  ); // 45.6       right-justified
DEFINE_VALUE_FORMAT(float41     ,float    ,ftostr41rj      ,  10        , + 0.01f  ); // 345.6      right-justified
DEFINE_VALUE_FORMAT(float51     ,float    ,ftostr51rj      ,  10        , + 0.01f  ); // 1234.5     right-justified
DEFINE_VALUE_FORMAT(float61     ,float    ,ftostr61rj      ,  10        , + 0.01f  ); // 12345.6    right-justified
DEFINE_VALUE_FORMAT(float32     ,float    ,ftostr32rj      , 100        , + 0.001f ); // 1.23
DEFINE_VALUE_FORMAT(float42     ,float    ,ftostr42rj      , 100        , + 0.001f ); // 12.34      right-justified
DEFINE_VALUE_FORMAT(float52     ,float    ,ftostr52rj      , 100        , + 0.001f ); // 123.45     right-justified
DEFINE_VALUE_FORMAT(float62     ,float    ,ftostr62rj      , 100        , + 0.001f ); // 1234.56    right-justified
DEFINE_VALUE_FORMAT(float72     ,float    ,ftostr72rj      , 100        , + 0.001f ); // 12345.67   right-justified
DEFINE_VALUE_FORMAT(float31sign ,float    ,ftostr31sign    ,  10        , + 0.01f  ); // +12.3
DEFINE_VALUE_FORMAT(float41sign ,float    ,ftostr41sign    ,  10        , + 0.01f  ); // +123.4
DEFINE_VALUE_FORMAT(float51sign ,float    ,ftostr51sign    ,  10        , + 0.01f  ); // +1234.5
DEFINE_VALUE_FORMAT(float52sign ,float    ,ftostr52sign    , 100        , + 0.001f ); // +123.45
DEFINE_VALUE_FORMAT(long5       ,uint32_t ,ftostr5rj       ,   0.01f               ); // 12345      right-justified
DEFINE_VALUE_FORMAT(long5_25    ,uint32_t ,ftostr5rj       ,   0.04f               ); // 12345      right-justified (25 increment)

// On/Off switch. MarlinUI edits these with MenuItem_bool.
struct ValueFormat_bool { typedef bool type_t; };
