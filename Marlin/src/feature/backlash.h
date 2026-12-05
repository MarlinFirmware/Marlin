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

#include "../inc/MarlinConfigPre.h"
#include "../module/planner.h"

#if ENABLED(BACKLASH_GCODE)

  #include "../module/settings/setting.h"

  // Default distance for each axis. Axes without a value in BACKLASH_DISTANCE_MM get 0.
  constexpr float backlash_default_mm[] = BACKLASH_DISTANCE_MM;
  constexpr float backlash_default(const uint8_t a) { return a < COUNT(backlash_default_mm) ? backlash_default_mm[a] : 0; }

  // Rotational axes use degrees. Others use linear units (mm or inches).
  constexpr SettingUnits backlash_units(const uint8_t a) {
    return (a == 3 ? ENABLED(AXIS4_ROTATES) : a == 4 ? ENABLED(AXIS5_ROTATES) : a == 5 ? ENABLED(AXIS6_ROTATES)
          : a == 6 ? ENABLED(AXIS7_ROTATES) : a == 7 ? ENABLED(AXIS8_ROTATES) : a == 8 ? ENABLED(AXIS9_ROTATES) : 0)
          ? SettingUnits::NONE : SettingUnits::LINEAR;
  }

  constexpr float_setting_desc_t backlash_desc(const uint8_t a) { return { backlash_default(a), 0, 9.9f, backlash_units(a) }; }

  // Per-axis distance. Descriptors in flash give each axis its own default and units.
  struct BacklashDistance {
    typedef ValueFormat_float43 format_t;
    typedef float type_t;
    static constexpr SettingUnits units() { return backlash_units(0); }
    static constexpr float dflt() { return backlash_default(0); }
    static constexpr float vmin() { return 0; }
    static constexpr float vmax() { return 9.9f; }
    static const float_setting_desc_t* desc(const uint8_t=0) {
      #define _BACKLASH_DESC(A) backlash_desc(A),
      static const float_setting_desc_t d[NUM_AXES] SETTING_PROGMEM = { REPEAT(NUM_AXES, _BACKLASH_DESC) };
      #undef _BACKLASH_DESC
      return d;
    }
  };

  // Correction is stored as 0-255, which M425 F and ExtUI show as 0.0-1.0 and 0-100%
  //            NAME               FORMAT   UNITS  DEFAULT                      MIN  MAX
  SETTING_INFO(BacklashCorrection, percent, NONE,  (BACKLASH_CORRECTION) * 0xFF, 0,   0xFF); // 0 = off, 255 = full correction
  #ifdef BACKLASH_SMOOTHING_MM
    SETTING_INFO(BacklashSmoothing, float43, LINEAR, BACKLASH_SMOOTHING_MM,      0,   9.9f);   // (mm) Spread correction over this distance
  #endif

  // Backlash settings, stored in the "BKLS" block
  struct backlash_settings_t : SettingsFeature<fourcc("BKLS"), 1> {
    SettingArray<BacklashDistance, NUM_AXES> distance_mm;   // M425 X Y Z ...
    #ifdef BACKLASH_SMOOTHING_MM
      Setting<BacklashSmoothing> smoothing_mm;              // M425 S
    #endif
    Setting<BacklashCorrection> correction;                 // M425 F
    #ifdef BACKLASH_SMOOTHING_MM
      SETTINGS_STORED(distance_mm, smoothing_mm, correction)
    #else
      SETTINGS_STORED(distance_mm, correction)
    #endif
    // Keep the applied backlash steps unchanged across M501 / M502
    static void settings_will_change();
    static void settings_did_change();
  };

#endif

class Backlash {
public:
  static constexpr uint8_t all_on = 0xFF, all_off = 0x00;

  #if ENABLED(BACKLASH_GCODE)
    static backlash_settings_t settings;
  #endif

private:
  static AxisBits last_direction;
  static xyz_long_t residual_error;

  #if DISABLED(BACKLASH_GCODE)
    static constexpr uint8_t correction = (BACKLASH_CORRECTION) * all_on;
    static const xyz_float_t distance_mm;
    #ifdef BACKLASH_SMOOTHING_MM
      static constexpr float smoothing_mm = BACKLASH_SMOOTHING_MM;
    #endif
  #endif

  #if ENABLED(MEASURE_BACKLASH_WHEN_PROBING)
    static xyz_float_t measured_mm;
    static xyz_uint8_t measured_count;
  #endif

public:
  #if ENABLED(BACKLASH_GCODE)
    // Keeps the applied backlash steps unchanged while correction, distance, or smoothing change.
    // begin_adjust() before the change and end_adjust() after it, or use a StepAdjuster in a scope.
    static void begin_adjust();
    static void end_adjust();
    struct StepAdjuster {
      StepAdjuster() { begin_adjust(); }
      ~StepAdjuster() { end_adjust(); }
    };
  #endif

  static float get_measurement(const AxisEnum a) {
    UNUSED(a);
    // Return the measurement averaged over all readings
    return TERN(MEASURE_BACKLASH_WHEN_PROBING
      , measured_count[a] > 0 ? measured_mm[a] / measured_count[a] : 0
      , 0
    );
  }

  static bool has_measurement(const AxisEnum a) {
    UNUSED(a);
    return TERN0(MEASURE_BACKLASH_WHEN_PROBING, measured_count[a] > 0);
  }

  static bool has_any_measurement() {
    return has_measurement(X_AXIS) || has_measurement(Y_AXIS) || has_measurement(Z_AXIS);
  }

  static void add_correction_steps(const xyze_long_t &dist, const AxisBits dm, block_t * const block);
  static int32_t get_applied_steps(const AxisEnum axis);

  // The values in use, from the settings if BACKLASH_GCODE, otherwise constants
  static uint8_t get_correction_uint8() { return TERN(BACKLASH_GCODE, settings.correction, correction); }
  static float get_correction() { return float(get_correction_uint8()) / all_on; }
  static float get_distance_mm(const AxisEnum axis) { return TERN(BACKLASH_GCODE, settings.distance_mm[axis], distance_mm[axis]); }
  #ifdef BACKLASH_SMOOTHING_MM
    static float get_smoothing_mm() { return TERN(BACKLASH_GCODE, settings.smoothing_mm, smoothing_mm); }
  #endif

  #if ENABLED(BACKLASH_GCODE)
    static void set_correction_uint8(const uint8_t v);
    static void set_correction(const float v) { set_correction_uint8(_MAX(0, _MIN(1.0, v)) * all_on + 0.5f); }
    static void set_distance_mm(const AxisEnum axis, const float v);
    #ifdef BACKLASH_SMOOTHING_MM
      static void set_smoothing_mm(const float v);
    #endif
  #endif

  #if ENABLED(MEASURE_BACKLASH_WHEN_PROBING)
    static void measure_with_probe();
  #endif
};

extern Backlash backlash;
