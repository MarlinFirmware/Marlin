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
 * setting.h - A single runtime setting and a feature's block of settings
 *
 * Setting<INFO>
 *   Holds the current value of one setting. Everything else about it (allowed range,
 *   default, G-code units, display / edit format) is compile-time data in INFO, so a
 *   Setting costs only the RAM of its value. Menus, G-codes, reports, and EEPROM all
 *   get the same range and format from the one object:
 *
 *     SETTING_INFO(RetractLength, float52sign, E_UNITS, RETRACT_LENGTH, 0, 100);
 *     Setting<RetractLength> retract_length;
 *
 *     retract_length.parse('S');                        // G-code: S in current units, clamped
 *     retract_length.report('S');                       // M503: " S3.00" in current units
 *     EDIT_SETTING(MSG_CONTROL_RETRACT, retract_length); // MarlinUI: range and format from INFO
 *
 * SettingsFeature<ID, VERSION>
 *   Base for a struct holding a feature's stored settings, with a four-letter ID
 *   and a 16-bit version. The feature contains an instance of the struct:
 *
 *     struct fwretract_settings_t : SettingsFeature<fourcc("FWRT"), 1> {
 *       Setting<RetractLength> retract_length;
 *       Setting<RetractFeedrate> retract_feedrate_mm_s;
 *       SETTINGS_STORED(retract_length, retract_feedrate_mm_s); // Append new settings to the end
 *     };
 *     class FWRetract { public: static fwretract_settings_t settings; ... };
 *
 *   SETTINGS_STORED lists the stored settings once and defines settings_size(),
 *   settings_reset(), settings_save(), and settings_load(). A struct that needs to
 *   convert older versions can define these itself instead.
 *
 *   A SETTINGS_STORED struct should hold only its stored settings, declared largest
 *   first (float / 32-bit, then 16-bit, then 8-bit / bool) to keep padding small, with
 *   conditional members at the end. Then the whole struct (padding included) is the
 *   payload, saved and loaded with a single write / read. Don't pack it: menus take
 *   pointers to its members. If the struct has internal padding larger than its
 *   alignment it falls back to saving and loading field by field.
 *
 *   The instance is added to the AllSettings list in settings.cpp with
 *   SETTINGS_ITEM(FWRetract::settings). See settings_list.h.
 *
 * Storage (settings.cpp)
 *   EEPROM_BLOCK_LAYOUT stores each feature as an IFF-style block:
 *
 *     char     id[4];     // Four-letter ID, e.g., "FWRT"
 *     uint16_t version;   // Bumped when stored fields are removed, reordered, or retyped
 *     uint16_t length;    // Payload length in bytes
 *     uint16_t crc;       // CRC16 of the payload
 *     uint8_t  data[length];
 *
 *   An unknown block is skipped. A bad block only resets its own feature.
 *   New fields may be appended without a version bump. A shorter (older) payload
 *   is applied over the defaults, so the new settings keep their defaults.
 *
 *   EEPROM_COMPACT_LAYOUT (default for AVR) stores the same payloads back to back with
 *   one CRC and no block headers. A change to any feature's ID, version, or size resets
 *   all settings, as before.
 */

#include "../../inc/MarlinConfigPre.h"
#include "../../core/value_format.h"
#ifdef __AVR__
  #include <avr/pgmspace.h>   // Descriptor tables in PROGMEM. Other platforms don't need it here,
#endif                        // and HAL/shared/progmem.h would hide Teensy's own pgmspace.h.

// Make a four-letter ID whose bytes spell the ID in memory (and in an EEPROM dump)
constexpr uint32_t fourcc(const char (&s)[5]) {
  return uint32_t(uint8_t(s[0])) | (uint32_t(uint8_t(s[1])) << 8) | (uint32_t(uint8_t(s[2])) << 16) | (uint32_t(uint8_t(s[3])) << 24);
}

// Setting methods only pass constants to shared code, so they always inline
#define SETTING_INLINE __attribute__((always_inline)) inline

/**
 * Units used to convert a stored value to and from G-code parameters
 */
enum class SettingUnits : uint8_t {
  NONE,         // Raw value
  LINEAR,       // mm <-> current linear units (G20/G21)
  E_UNITS,      // mm <-> current E units
  E_FEEDRATE,   // mm/s <-> current E units per minute
  CELSIUS,      // °C <-> current temperature units (M149)
  E_VOLUMETRIC, // mm <-> current E units, shown in volumetric units when those are on (M201, M203)
  PER_LINEAR,   // steps/mm <-> steps per current linear unit (M92)
  PER_E_VOLUMETRIC // steps/mm <-> steps per current E unit, volumetric when on (M92 E)
};

/**
 * Run-time copy of a float setting's properties, kept in flash.
 * Shared code takes a pointer to one of these instead of several float arguments.
 */
typedef struct {
  float dflt, vmin, vmax;
  SettingUnits units;
} float_setting_desc_t;

// Descriptor tables are function-local statics in inline functions, so they can't share PROGMEM's
// named section with ordinary PROGMEM data on Teensy 4, which would copy plain const data into RAM.
// Give them a section of their own that still goes to flash. Elsewhere const data is in flash already.
#ifdef __AVR__
  #define SETTING_PROGMEM PROGMEM
#elif defined(__IMXRT1062__)
  #define SETTING_PROGMEM __attribute__((section(".progmem.settings")))
#else
  #define SETTING_PROGMEM
#endif

/**
 * SETTING_INFO(NAME, FORMAT, UNITS, DEFAULT, MIN, MAX)
 *   Declare the compile-time properties of a numeric setting.
 *   FORMAT is a ValueFormat name from core/value_format.h (e.g., float52sign, int3).
 *   UNITS is a SettingUnits name.
 *
 * SETTING_INFO_BOOL(NAME, DEFAULT)
 *   Declare an On/Off setting. It has no range, units, or format.
 */
#define SETTING_INFO(NAME, FORMAT, UNITS, DEFV, MINV, MAXV) \
  struct NAME { \
    typedef ValueFormat_##FORMAT format_t; \
    typedef format_t::type_t type_t; \
    static constexpr SettingUnits units() { return SettingUnits::UNITS; } \
    static constexpr type_t dflt() { return type_t(DEFV); } \
    static constexpr type_t vmin() { return type_t(MINV); } \
    static constexpr type_t vmax() { return type_t(MAXV); } \
    /* Descriptor in flash, only emitted if a float setting uses it */ \
    static const float_setting_desc_t* desc() { \
      static const float_setting_desc_t d SETTING_PROGMEM = { float(DEFV), float(MINV), float(MAXV), SettingUnits::UNITS }; \
      return &d; \
    } \
  }

#define SETTING_INFO_BOOL(NAME, DEFV) \
  struct NAME { \
    typedef ValueFormat_bool format_t; \
    typedef bool type_t; \
    static constexpr bool dflt() { return bool(DEFV); } \
  }

/**
 * EEPROM access for stored settings, implemented in settings.cpp
 */
struct SettingsIO {
  // Write bytes at the current position
  static void write(const void * const data, const uint16_t size);
  // Read bytes at the current position. While validating, the bytes are only checked, not stored.
  // Block layout: Return false (reading nothing) if the current block is too short.
  static bool read(void * const data, const uint16_t size);
  // True during the validation pass, when values must not be changed
  static bool validating();

  #if ENABLED(EEPROM_BLOCK_LAYOUT)
    // Reserve a block header. Return its position.
    static int begin_block();
    // Fill in the header once the payload is written
    static void end_block(const int header_pos, const uint32_t id, const uint16_t version);
    // Report a block that was reset to defaults
    static void block_reset(const uint32_t id);
  #endif

  // Load a value, clamped to its range, or reset to its default if missing or NaN
  static void load_float(float &v, const float_setting_desc_t * const d);
  // Load n floats, each with its own descriptor (d[0] ... d[n-1])
  static void load_floats(float * const v, const uint8_t n, const float_setting_desc_t * const d);
  template<typename T>
  static void load_value(T &v, const T dflt, const T vmin, const T vmax) {
    T t;
    if (!read(&t, sizeof(t))) { if (!validating()) v = dflt; return; }
    if (!validating()) v = t < vmin ? vmin : (t > vmax ? vmax : t);
  }
  // A value whose range is its whole type needs no clamp
  template<typename T>
  static void load_value(T &v, const T dflt) {
    T t;
    const bool ok = read(&t, sizeof(t));
    if (!validating()) v = ok ? t : dflt;
  }
};

// Shared code for float settings (setting.cpp)
void setting_reset_float(float &v, const float_setting_desc_t * const d);
void setting_reset_floats(float * const v, const uint8_t n, const float_setting_desc_t * const d);
float setting_clamp_float(const float f, const float_setting_desc_t * const d);

/**
 * Pick the leanest code for each type and layout, at compile time.
 *
 * Compact layout: The whole store has one CRC and a fixed layout, so values are read as-is.
 * Block layout: A block may come from a build with other ranges or fewer settings,
 *               so each value is checked against its range and missing values get defaults.
 */
template<typename INFO, typename T>
struct SettingOps {
  // True if the range is the whole of an unsigned type, e.g., 0-255 for uint8_t
  static constexpr bool full_range() { return INFO::vmin() == T(0) && INFO::vmax() == T(~T(0)) && T(~T(0)) > T(0); }

  static T constrained(const T v) { return v < INFO::vmin() ? INFO::vmin() : (v > INFO::vmax() ? INFO::vmax() : v); }
  SETTING_INLINE static void reset(T &v) { v = INFO::dflt(); }
  SETTING_INLINE static void load(T &v) {
    #if ENABLED(EEPROM_BLOCK_LAYOUT)
      if (full_range())
        SettingsIO::load_value(v, INFO::dflt());
      else
        SettingsIO::load_value(v, INFO::dflt(), INFO::vmin(), INFO::vmax());
    #else
      SettingsIO::read(&v, sizeof(v));
    #endif
  }
};
template<typename INFO>
struct SettingOps<INFO, float> {
  // Float compares are costly on AVR, so share one clamp
  SETTING_INLINE static float constrained(const float v) { return setting_clamp_float(v, INFO::desc()); }
  SETTING_INLINE static void reset(float &v) { setting_reset_float(v, INFO::desc()); }
  SETTING_INLINE static void load(float &v) {
    #if ENABLED(EEPROM_BLOCK_LAYOUT)
      SettingsIO::load_float(v, INFO::desc());
    #else
      SettingsIO::read(&v, sizeof(v));
    #endif
  }
};

/**
 * SettingValue<T> - What every setting has: the value, stored as-is.
 * A Setting is exactly the size of its value.
 */
template<typename T>
struct SettingValue {
  typedef T type_t;
  T value;

  // Act like the value itself in expressions. Writes through a reference are not checked.
  operator T&() { return value; }
  operator const T&() const { return value; }
  T* ptr() { return &value; }

  SETTING_INLINE void save() const { SettingsIO::write(&value, sizeof(value)); }
};

/**
 * Setting<INFO> - A numeric setting with a range, units, and format.
 * The type comes from INFO, and each type gets the class that suits it.
 */
template<typename INFO, typename T=typename INFO::type_t>
class Setting : public SettingValue<T> {
public:
  typedef INFO info_t;
  typedef T type_t;
  typedef typename INFO::format_t format_t;
  using SettingValue<T>::value;

  static constexpr SettingUnits units() { return INFO::units(); }
  static constexpr T dflt() { return INFO::dflt(); }
  static constexpr T vmin() { return INFO::vmin(); }
  static constexpr T vmax() { return INFO::vmax(); }

  static T constrained(const T v) { return SettingOps<INFO, T>::constrained(v); }

  SETTING_INLINE void reset() { SettingOps<INFO, T>::reset(value); }

  // Set a new value, clamped to the allowed range. Return true if the value changed.
  bool set(const T v) { const T c = constrained(v); const bool changed = (c != value); value = c; return changed; }
  Setting& operator=(const T v) { set(v); return *this; }

  // Display string in this setting's format (MarlinUI)
  const char* str() const { return format_t::strfunc(value); }

  // G-code support, defined in setting_gcode.h
  SETTING_INLINE bool parse(const char code);         // If 'code' has a value, set from it in current units. Return true if seen.
  SETTING_INLINE void echo() const;                   // Print the value in current units
  SETTING_INLINE void report(const char code) const;  // Print " <code><value>"

  // EEPROM support
  SETTING_INLINE void load() { SettingOps<INFO, T>::load(value); }
};

/**
 * SettingArray<INFO, N> - N float settings of one kind, e.g., one per axis.
 * INFO is like a SETTING_INFO but its desc(i) gives the default, range, and units of
 * element i, as a table of float_setting_desc_t in flash. INFO::desc(0) and the
 * format, vmin(), and vmax() describe the elements for menus and clamping.
 * Elements are Setting<INFO>, so a menu can edit one directly. The array is exactly
 * N floats, so it can be stored whole and uses the same shared code as a float Setting.
 */
template<typename INFO, uint8_t N>
struct SettingArray {
  Setting<INFO> item[N];

  Setting<INFO>& operator[](const uint8_t i) { return item[i]; }
  const Setting<INFO>& operator[](const uint8_t i) const { return item[i]; }

  SETTING_INLINE void reset() { setting_reset_floats(&item[0].value, N, INFO::desc(0)); }
  SETTING_INLINE void save() const { SettingsIO::write(item, sizeof(item)); }
  SETTING_INLINE void load() {
    #if ENABLED(EEPROM_BLOCK_LAYOUT)
      SettingsIO::load_floats(&item[0].value, N, INFO::desc(0));
    #else
      SettingsIO::read(item, sizeof(item));
    #endif
  }

  // G-code support, defined in setting_gcode.h
  SETTING_INLINE bool parse(const uint8_t i, const char code);         // If 'code' has a value, set element i from it. Return true if seen.
  SETTING_INLINE void report(const uint8_t i, const char code) const;  // Print " <code><value>" for element i
};

/**
 * Setting<INFO> for bool - An On/Off switch. No range, units, or format.
 */
template<typename INFO>
class Setting<INFO, bool> : public SettingValue<bool> {
public:
  typedef INFO info_t;
  typedef bool type_t;
  typedef typename INFO::format_t format_t;

  static constexpr bool dflt() { return INFO::dflt(); }

  SETTING_INLINE void reset() { value = dflt(); }

  // Return true if the value changed
  bool set(const bool v) { const bool changed = (v != value); value = v; return changed; }
  Setting& operator=(const bool v) { set(v); return *this; }
  void toggle() { value = !value; }

  // G-code support, defined in setting_gcode.h
  SETTING_INLINE bool parse(const char code);         // If 'code' is seen, set from its value. No value means On.
  SETTING_INLINE void echo() const;                   // Print 0 or 1
  SETTING_INLINE void report(const char code) const;  // Print " <code><0|1>"

  // EEPROM support
  SETTING_INLINE void load() {
    #if ENABLED(EEPROM_BLOCK_LAYOUT)
      // Any non-zero byte is On. A missing byte (older block) gives the default.
      uint8_t b;
      const bool ok = SettingsIO::read(&b, sizeof(b));
      if (!SettingsIO::validating()) value = ok ? bool(b) : dflt();
    #else
      SettingsIO::read(&value, sizeof(value));
    #endif
  }
};

/**
 * SettingRef<INFO> - A numeric setting whose value lives in another variable, such as one axis
 * of a widely used xyz_pos_t. It gives that variable the setting's range, units, and format for
 * G-code, reports, and menus without moving it, and compiles to the same code as a Setting.
 *   e.g., SettingRef<ProbeOffsetZ>(probe.offset.z).parse('Z');
 *         EDIT_SETTING(MSG_ZPROBE_ZOFFSET, SettingRef<ProbeOffsetZ>(probe.offset.z));
 */
template<typename INFO, typename T=typename INFO::type_t>
struct SettingRef {
  typedef INFO info_t;
  typedef T type_t;
  typedef typename INFO::format_t format_t;
  T &value;

  explicit SettingRef(T &v) : value(v) {}

  static constexpr SettingUnits units() { return INFO::units(); }
  static constexpr T dflt() { return INFO::dflt(); }
  static constexpr T vmin() { return INFO::vmin(); }
  static constexpr T vmax() { return INFO::vmax(); }
  static constexpr bool in_range(const T v) { return v >= vmin() && v <= vmax(); }

  T* ptr() const { return &value; }
  const char* str() const { return format_t::strfunc(value); }

  SETTING_INLINE void reset() const { SettingOps<INFO, T>::reset(value); }

  // G-code support, defined in setting_gcode.h
  SETTING_INLINE bool parse(const char code) const;         // If 'code' has a value, set from it in current units, clamped. Return true if seen.
  SETTING_INLINE void echo() const;                         // Print the value in current units
  SETTING_INLINE void report(const char code) const;        // Print " <code><value>"

  // EEPROM support
  SETTING_INLINE void save() const { SettingsIO::write(&value, sizeof(T)); }
  SETTING_INLINE void load() const { SettingOps<INFO, T>::load(value); }
};

/**
 * How the units of a per-axis array depend on the axis, for SettingArrayRef. Rotational axes
 * (AXISn_ROTATES) are unitless in all of them.
 */
enum class SettingAxisUnits : uint8_t {
  PER_UNIT,             // Steps per unit: PER_LINEAR, and PER_E_VOLUMETRIC for the extruders
  LINEAR_E_VOLUMETRIC,  // LINEAR, and E_VOLUMETRIC for the extruders
  LINEAR                // LINEAR for all
};

/**
 * SETTING_INFO_UNITS(NAME, FORMAT, UNITS)
 *   Declare a value whose G-code input is not limited (it never was), so there is no range or
 *   default: just the format and the units. For SettingElemRef.
 */
#define SETTING_INFO_UNITS(NAME, FORMAT, UNITS) \
  struct NAME { \
    typedef ValueFormat_##FORMAT format_t; \
    static constexpr SettingUnits units(const uint8_t=0) { return SettingUnits::UNITS; } \
  }

/**
 * SettingElemRef<INFO, T> - A value stored elsewhere that G-code sets without any limit, such as one
 * element of planner.settings.max_feedrate_mm_s. INFO gives format_t and units(i), the units of
 * element i, which may differ by axis (see SettingArrayRef). T is float, or uint32_t for a whole number shown as a float.
 * There is no range, so a menu gives its own limits with MenuItem_setting_range.
 * Get one from SettingArrayRef, or make a single value with index 0:
 *   SettingElemRef<PlannerAcceleration>(planner.settings.acceleration).parse('P');
 */
template<typename INFO, typename T=typename INFO::format_t::type_t>
struct SettingElemRef {
  typedef INFO info_t;
  typedef T type_t;
  typedef typename INFO::format_t format_t;
  T &value;
  SettingUnits u;

  SETTING_INLINE explicit SettingElemRef(T &v, const uint8_t i=0) : value(v), u(INFO::units(i)) {}

  T* ptr() const { return &value; }
  const char* str() const { return format_t::strfunc(value); }

  // G-code support, defined in setting_gcode.h
  SETTING_INLINE bool parse(const char code) const;                 // If 'code' has a value, set from it in current units. Return true if seen.
  SETTING_INLINE bool parse(const char code, float &f) const;       // If 'code' has a value, put it in f (not stored) in mm. Return true if seen.
  SETTING_INLINE void echo() const;                                 // Print the value in current units
  SETTING_INLINE void report(const char code) const;                // Print " <code><value>"
};

/**
 * SettingArrayRef<INFO, T> - An array of values stored elsewhere, such as the per-axis values
 * in planner.settings, that share a format and have units for each element (see SettingElemRef).
 * INFO also gives axis_units(), a SettingAxisUnits, for the shared code that handles whole arrays.
 *   e.g., SettingArrayRef<PlannerSteps>(planner.settings.axis_steps_per_mm)[a].report(AXIS_CHAR(a));
 */
template<typename INFO, typename T=typename INFO::format_t::type_t>
struct SettingArrayRef {
  T *array;
  explicit SettingArrayRef(T * const a) : array(a) {}
  SETTING_INLINE SettingElemRef<INFO, T> operator[](const uint8_t i) const { return SettingElemRef<INFO, T>(array[i], i); }
  // Shared code for whole arrays
  SETTING_INLINE bool parse(const uint8_t i, const char code, float &f) const;  // Parse the value of element i into f (not stored)
  SETTING_INLINE void parse_axes(const uint8_t n) const;                         // Parse and store each of the first n axes by its axis letter
  SETTING_INLINE void report_axes(const uint8_t n) const;                        // Print " X<v> Y<v> ..." for the first n axes
};

/**
 * ConstSetting<INFO> - A setting that can't be changed in this build.
 * It holds no value and always reads as its compile-time default,
 * so code can use one in place of a Setting without any cost.
 */
template<typename INFO>
struct ConstSetting {
  typedef INFO info_t;
  typedef typename INFO::type_t type_t;
  static constexpr type_t dflt() { return INFO::dflt(); }
  constexpr operator type_t() const { return INFO::dflt(); }
  void reset() {}
};

/**
 * SETTING_IF(EDITABLE, INFO) - A Setting if EDITABLE, otherwise a ConstSetting.
 *   e.g., SETTING_IF(ENABLED(CONTROLLER_FAN_EDITABLE), ControllerFanIdleSpeed) idle_speed;
 */
template<bool EDITABLE, typename INFO> struct SettingSelect { typedef Setting<INFO> type; };
template<typename INFO> struct SettingSelect<false, INFO> { typedef ConstSetting<INFO> type; };
#define SETTING_IF(EDITABLE, INFO) SettingSelect<bool(EDITABLE), INFO>::type

// Sum of the stored sizes of a list of settings
#define _SETTING_SIZEOF(S) + sizeof(S)
#define SETTINGS_SIZEOF(V...) uint16_t(0 MAP(_SETTING_SIZEOF, V))

// Parameter names avoid short names like ID, which some MCU headers define as macros (AT90USB1286)
template<uint32_t FEATURE_FOURCC, uint16_t FEATURE_VERSION>
struct SettingsFeature {
  static constexpr uint32_t settings_id() { return FEATURE_FOURCC; }
  static constexpr uint16_t settings_version() { return FEATURE_VERSION; }

  // SETTINGS_STORED structs are saved and loaded whole by SettingsItem (when padding allows)
  static constexpr bool settings_raw() { return false; }

  /**
   * Load a stored payload with an older (or newer) version than settings_version().
   * Return true if it was loaded, or false to have the feature reset to defaults.
   * Called only with EEPROM_LOAD_OLD_VERSIONS. A feature that can convert older versions
   * defines its own load_version, which hides this one. For example:
   *
   *   bool load_version(const uint16_t ver, const uint16_t len) {
   *     if (ver != 1) return false;
   *     old_v1_t old;                                  // The v1 struct
   *     if (!SettingsIO::read(&old, sizeof(old))) return false;
   *     if (!SettingsIO::validating()) {               // Change nothing while validating
   *       retract_length = old.retract_length;         // Convert each field, and either
   *       swap_retract_length.reset();                 // apply defaults to new fields
   *     }                                              // or leave them unchanged.
   *     return true;
   *   }
   *
   * SettingsIO::read only fills 'old' when not validating, and fails if the stored block is too short.
   */
  static bool load_version(const uint16_t, const uint16_t) { return false; }

  /**
   * Called before and after every reset and load of the feature's settings (M501, M502, boot).
   * A feature that must react to new values all at once (e.g., to keep derived state consistent)
   * defines these. They're also called while validating (M501 first pass, M504), when nothing changes,
   * so a hook with side effects must skip them when SettingsIO::validating() is true.
   */
  static void settings_will_change() {}
  static void settings_did_change() {}

  // Apply an operation to every setting in a list
  template<typename... S> static void settings_save_all(const S&... s) { const int _[] = { 0, (s.save(), 0)... }; UNUSED(_); }
  template<typename... S> static void settings_load_all(S&... s)       { const int _[] = { 0, (s.load(), 0)... }; UNUSED(_); }
  template<typename... S> static void settings_reset_all(S&... s)      { const int _[] = { 0, (s.reset(), 0)... }; UNUSED(_); }
};

/**
 * SETTINGS_STORED(settings...)
 *   Inside a SettingsFeature struct, list its stored settings in storage order.
 *   Removing, reordering, or retyping one requires a version bump. Appending does not.
 */
#define SETTINGS_STORED(V...) \
  static constexpr bool settings_raw() { return true; } \
  static constexpr uint16_t settings_size() { return SETTINGS_SIZEOF(V); } \
  void settings_reset() { settings_reset_all(V); } \
  /* Field by field, if the struct can't be stored whole */ \
  void settings_save() const { settings_save_all(V); } \
  bool settings_load(const uint16_t ver, const uint16_t) { \
    if (ver != settings_version()) return false; \
    settings_load_all(V); \
    return true; \
  }

/**
 * SettingsItem<T, OBJ>
 *   Binds a SettingsFeature instance (with external linkage) to the AllSettings list.
 *   Everything resolves at compile time to direct calls on that object.
 */
template<typename T, T &OBJ>
struct SettingsItem {
  static constexpr uint32_t settings_id()      { return T::settings_id(); }
  static constexpr uint16_t settings_version() { return T::settings_version(); }

  // A SETTINGS_STORED struct with no more padding than its alignment is stored whole
  static constexpr bool whole() { return T::settings_raw() && sizeof(T) < T::settings_size() + alignof(T); }
  static constexpr uint16_t settings_size()    { return whole() ? uint16_t(sizeof(T)) : T::settings_size(); }

  static void settings_reset() { OBJ.settings_will_change(); OBJ.settings_reset(); OBJ.settings_did_change(); }
  #if ENABLED(EEPROM_SETTINGS)
    static void settings_save() {
      if (whole()) SettingsIO::write(&OBJ, sizeof(T));
      else OBJ.settings_save();
    }
    static bool settings_load(const uint16_t ver, const uint16_t len) {
      OBJ.settings_will_change();
      const bool ok = load_payload(ver, len);
      OBJ.settings_did_change();
      return ok;
    }
    // Load the current version, or let the feature load another version
    static bool load_payload(const uint16_t ver, const uint16_t len) {
      if (ver != T::settings_version()) return TERN0(EEPROM_LOAD_OLD_VERSIONS, OBJ.load_version(ver, len));
      if (!whole()) return OBJ.settings_load(ver, len);
      #if ENABLED(EEPROM_BLOCK_LAYOUT)
        // An older, shorter payload is applied over the defaults
        if (len < sizeof(T)) {
          if (!SettingsIO::validating()) OBJ.settings_reset();
          SettingsIO::read(&OBJ, len);
          return true;
        }
      #else
        UNUSED(len);
      #endif
      SettingsIO::read(&OBJ, sizeof(T));
      return true;
    }
  #endif
};

// OBJ must be a global or a class-qualified static member (e.g., FWRetract::settings, not fwretract.settings).
// Older GCC (e.g., for DUE) rejects a static member named through an object as a template argument.
#define SETTINGS_ITEM(OBJ) SettingsItem<decltype(OBJ), OBJ>

// Size of a block header in EEPROM: id, length, version, crc.
// The id and length come first so a scan for one block only reads 6 bytes per block.
#define SETTINGS_BLOCK_HEADER_SIZE (sizeof(uint32_t) + 3 * sizeof(uint16_t))
