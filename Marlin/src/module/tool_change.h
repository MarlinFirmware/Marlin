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

#include "../inc/MarlinConfig.h"

//#define DEBUG_TOOLCHANGE_MIGRATION_FEATURE

#if HAS_MULTI_EXTRUDER

  #include "settings/setting.h"

  #if ENABLED(TOOLCHANGE_FILAMENT_SWAP)
    static constexpr float toolchange_max_extrude = TERN(PREVENT_LENGTHY_EXTRUDE, EXTRUDE_MAXLENGTH, 500);

    //           NAME                     FORMAT      UNITS   DEFAULT                           MIN  MAX
    SETTING_INFO(ToolChangeSwapLength,    float3,     LINEAR, TOOLCHANGE_FS_LENGTH,               0, toolchange_max_extrude);  // M217 S
    SETTING_INFO(ToolChangeExtraPrime,    float3,     LINEAR, TOOLCHANGE_FS_EXTRA_PRIME,          0, toolchange_max_extrude);  // M217 E
    SETTING_INFO(ToolChangeExtraResume,   float41sign,LINEAR, TOOLCHANGE_FS_EXTRA_RESUME_LENGTH, -10, 10);                     // M217 B
    SETTING_INFO(ToolChangePrimeSpeed,    int4,       LINEAR, TOOLCHANGE_FS_PRIME_SPEED,         10, 5400);                    // M217 P (mm/min)
    SETTING_INFO(ToolChangeWipeRetract,   int4,       LINEAR, TOOLCHANGE_FS_WIPE_RETRACT,         0, 100);                     // M217 G
    SETTING_INFO(ToolChangeRetractSpeed,  int4,       LINEAR, TOOLCHANGE_FS_RETRACT_SPEED,       10, 5400);                    // M217 R (mm/min)
    SETTING_INFO(ToolChangeUnretractSpeed,int4,       LINEAR, TOOLCHANGE_FS_UNRETRACT_SPEED,     10, 5400);                    // M217 U (mm/min)
    SETTING_INFO(ToolChangeFanSpeed,      uint8,      NONE,   TOOLCHANGE_FS_FAN_SPEED,            0, 255);                     // M217 F
    SETTING_INFO(ToolChangeFanTime,       uint8,      NONE,   TOOLCHANGE_FS_FAN_TIME,             1, 30);                      // M217 D
  #endif

  #if ENABLED(TOOLCHANGE_PARK)
    SETTING_INFO_BOOL(ToolChangeEnablePark, true);                                                                             // M217 W

    // Park position of each axis. Axes not given in TOOLCHANGE_PARK_XY default to 0.
    constexpr float toolchange_park_default_xy[] = TOOLCHANGE_PARK_XY;
    constexpr float toolchange_park_default(const uint8_t a) { return a < COUNT(toolchange_park_default_xy) ? toolchange_park_default_xy[a] : 0; }

    // Allowed range of each axis, widened if needed to include the default
    constexpr float toolchange_park_min_pos[] = { NUM_AXIS_LIST(X_MIN_POS, Y_MIN_POS, Z_MIN_POS, I_MIN_POS, J_MIN_POS, K_MIN_POS, U_MIN_POS, V_MIN_POS, W_MIN_POS) };
    constexpr float toolchange_park_max_pos[] = { NUM_AXIS_LIST(X_MAX_POS, Y_MAX_POS, Z_MAX_POS, I_MAX_POS, J_MAX_POS, K_MAX_POS, U_MAX_POS, V_MAX_POS, W_MAX_POS) };
    constexpr float toolchange_park_min(const uint8_t a) { return toolchange_park_default(a) < toolchange_park_min_pos[a] ? toolchange_park_default(a) : toolchange_park_min_pos[a]; }
    constexpr float toolchange_park_max(const uint8_t a) { return toolchange_park_default(a) > toolchange_park_max_pos[a] ? toolchange_park_default(a) : toolchange_park_max_pos[a]; }

    // Rotational axes use degrees. Others use linear units (mm or inches).
    constexpr SettingUnits toolchange_park_units(const uint8_t a) {
      return (a == 3 ? ENABLED(AXIS4_ROTATES) : a == 4 ? ENABLED(AXIS5_ROTATES) : a == 5 ? ENABLED(AXIS6_ROTATES)
            : a == 6 ? ENABLED(AXIS7_ROTATES) : a == 7 ? ENABLED(AXIS8_ROTATES) : a == 8 ? ENABLED(AXIS9_ROTATES) : 0)
            ? SettingUnits::NONE : SettingUnits::LINEAR;
    }

    constexpr float_setting_desc_t toolchange_park_desc(const uint8_t a) { return { toolchange_park_default(a), toolchange_park_min(a), toolchange_park_max(a), toolchange_park_units(a) }; }

    // Per-axis park position. Descriptors in flash give each axis its own default, range, and units.
    struct ToolChangeParkPos {
      typedef ValueFormat_float5 format_t;
      typedef float type_t;
      static constexpr SettingUnits units() { return toolchange_park_units(0); }
      static constexpr float dflt() { return toolchange_park_default(0); }
      static constexpr float vmin() { return toolchange_park_min(0); }
      static constexpr float vmax() { return toolchange_park_max(0); }
      static const float_setting_desc_t* desc(const uint8_t=0) {
        #define _TC_PARK_DESC(A) toolchange_park_desc(A),
        static const float_setting_desc_t d[NUM_AXES] SETTING_PROGMEM = { REPEAT(NUM_AXES, _TC_PARK_DESC) };
        #undef _TC_PARK_DESC
        return d;
      }
    };
  #endif

  // Z raise for every tool change, 0-999
  SETTING_INFO(ToolChangeZRaise, float3, LINEAR, TOOLCHANGE_ZRAISE, 0, 999);  // M217 Z

  // Tool-change settings, stored in the "TOOL" block
  struct toolchange_settings_t : SettingsFeature<fourcc("TOOL"), 1> {
    Setting<ToolChangeZRaise> z_raise;                              // M217 Z
    #if ENABLED(TOOLCHANGE_FILAMENT_SWAP)
      Setting<ToolChangeSwapLength> swap_length;                    // M217 S
      Setting<ToolChangeExtraPrime> extra_prime;                    // M217 E
      Setting<ToolChangeExtraResume> extra_resume;                  // M217 B
    #endif
    #if ENABLED(TOOLCHANGE_PARK)
      SettingArray<ToolChangeParkPos, NUM_AXES> change_point;       // M217 X Y I J K C H O
    #endif
    #if ENABLED(TOOLCHANGE_FILAMENT_SWAP)
      Setting<ToolChangePrimeSpeed> prime_speed;                    // M217 P
      Setting<ToolChangeWipeRetract> wipe_retract;                  // M217 G
      Setting<ToolChangeRetractSpeed> retract_speed;                // M217 R
      Setting<ToolChangeUnretractSpeed> unretract_speed;            // M217 U
      Setting<ToolChangeFanSpeed> fan_speed;                        // M217 F
      Setting<ToolChangeFanTime> fan_time;                          // M217 D
    #endif
    #if ENABLED(TOOLCHANGE_PARK)
      Setting<ToolChangeEnablePark> enable_park;                    // M217 W
    #endif

    SETTINGS_STORED(
      z_raise
      OPTARG(TOOLCHANGE_FILAMENT_SWAP, swap_length, extra_prime, extra_resume)
      OPTARG(TOOLCHANGE_PARK, change_point)
      OPTARG(TOOLCHANGE_FILAMENT_SWAP, prime_speed, wipe_retract, retract_speed, unretract_speed, fan_speed, fan_time)
      OPTARG(TOOLCHANGE_PARK, enable_park)
    )
  };

  extern toolchange_settings_t toolchange_settings;

  #if ENABLED(TOOLCHANGE_FS_PRIME_FIRST_USED)
    extern bool enable_first_prime; // M217 V
  #endif

  #if ENABLED(TOOLCHANGE_FILAMENT_SWAP)
    void tool_change_prime(); // Prime the currently selected extruder
  #endif

  #if ENABLED(TOOLCHANGE_FS_INIT_BEFORE_SWAP)
    extern Flags<EXTRUDERS> toolchange_extruder_ready;
  #endif

  #if ENABLED(TOOLCHANGE_MIGRATION_FEATURE)
    typedef struct {
      uint8_t target, last;
      bool automode, in_progress;
    } migration_settings_t;
    constexpr migration_settings_t migration_defaults = { 0, 0, false, false };
    extern migration_settings_t migration;
    bool extruder_migration();
  #endif

#endif // HAS_MULTI_EXTRUDER

#if DO_SWITCH_EXTRUDER
  void move_extruder_servo(const uint8_t e);
#endif

#if ENABLED(SWITCHING_NOZZLE)
  #if SWITCHING_NOZZLE_TWO_SERVOS
    void lower_nozzle(const uint8_t e);
    void raise_nozzle(const uint8_t e);
  #else
    void move_nozzle_servo(const uint8_t angle_index);
  #endif
#endif

#if ENABLED(PARKING_EXTRUDER)

  void pe_solenoid_set_pin_state(const uint8_t extruder_num, const uint8_t state);

  #define PE_MAGNET_ON_STATE TERN_(PARKING_EXTRUDER_SOLENOIDS_INVERT, !)PARKING_EXTRUDER_SOLENOIDS_PINS_ACTIVE
  inline void pe_solenoid_magnet_on(const uint8_t extruder_num)  { pe_solenoid_set_pin_state(extruder_num,  PE_MAGNET_ON_STATE); }
  inline void pe_solenoid_magnet_off(const uint8_t extruder_num) { pe_solenoid_set_pin_state(extruder_num, !PE_MAGNET_ON_STATE); }

  void pe_solenoid_init();

  extern bool extruder_parked;
  inline void parking_extruder_set_parked(const bool parked) { extruder_parked = parked; }
  bool parking_extruder_unpark_after_homing(const uint8_t final_tool, bool homed_towards_final_tool);

#elif ENABLED(MAGNETIC_PARKING_EXTRUDER)

  typedef struct MPESettings {
      float parking_xpos[2],      // M951 L R
            grab_distance;        // M951 I
 feedRate_t slow_feedrate,        // M951 J
            fast_feedrate;        // M951 H
      float travel_distance,      // M951 D
            compensation_factor;  // M951 C
  } mpe_settings_t;

  extern mpe_settings_t mpe_settings;

  void mpe_settings_init();

#endif

#if ENABLED(ELECTROMAGNETIC_SWITCHING_TOOLHEAD)
  void est_init();
#elif ENABLED(SWITCHING_TOOLHEAD)
  void swt_init();
#endif

#if ENABLED(TOOL_SENSOR)
  uint8_t check_tool_sensor_stats(const uint8_t active_tool, const bool kill_on_error=false, const bool disable=false);
#else
  inline uint8_t check_tool_sensor_stats(const uint8_t, const bool=false, const bool=false) { return 0; }
#endif

/**
 * Perform a tool-change, which may result in moving the
 * previous tool out of the way and the new tool into place.
 */
void tool_change(const uint8_t tmp_extruder, bool no_move=false);
