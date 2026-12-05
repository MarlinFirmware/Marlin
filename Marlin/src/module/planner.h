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

/**
 * planner.h
 *
 * Buffer movement commands and manage the acceleration profile plan
 *
 * Derived from Grbl
 * Copyright (c) 2009-2011 Simen Svale Skogsrud
 */

#include "../MarlinCore.h"

#include "temperature.h"

#if ENABLED(JD_HANDLE_SMALL_SEGMENTS)
  // Enable this option for perfect accuracy but maximum
  // computation. Should be fine on ARM processors.
  //#define JD_USE_MATH_ACOS

  // Disable this option to save 120 bytes of PROGMEM,
  // but incur increased computation and a reduction
  // in accuracy.
  #define JD_USE_LOOKUP_TABLE
#endif

#if ENABLED(SMOOTH_LIN_ADVANCE)
  #define SMOOTH_LIN_ADV_EXP_ORDER 5  // Closest to Gaussian smoothing between 3 and 7
  #define SMOOTH_LIN_ADV_INTERVAL (STEPPER_TIMER_RATE / (SMOOTH_LIN_ADV_HZ)) // Hz
#endif

#include "motion.h"
#include "volumetric.h"
#include "../gcode/queue.h"

#if HAS_FAN
  #include "temperature.h"
#endif

#if ENABLED(DELTA)
  #include "delta.h"
#elif ENABLED(POLARGRAPH)
  #include "polargraph.h"
#elif ENABLED(POLAR)
  #include "polar.h"
#endif

#if ABL_PLANAR
  #include "../libs/vector_3.h" // for matrix_3x3
#endif

#if ENABLED(FWRETRACT)
  #include "../feature/fwretract.h"
#endif

#if ENABLED(MIXING_EXTRUDER)
  #include "../feature/mixing.h"
#endif

#if HAS_CUTTER
  #include "../feature/spindle_laser_types.h"
#endif

#if ENABLED(DIRECT_STEPPING)
  #include "../feature/direct_stepping.h"
#endif

#if ENABLED(EXTERNAL_CLOSED_LOOP_CONTROLLER)
  #include "../feature/closedloop.h"
#endif

// Feedrate for manual moves
#ifdef MANUAL_FEEDRATE
  #define _RATE_MM_SEC(A) MMM_TO_MMS(manual_feedrate_mm_m.A),
  constexpr xyze_feedrate_t manual_feedrate_mm_m = MANUAL_FEEDRATE,
                            manual_feedrate_mm_s = { LOGICAL_AXIS_MAP_LC(_RATE_MM_SEC) };
  #undef _RATE_MM_SEC
#endif

#if ENABLED(BABYSTEPPING)
  #if ENABLED(BABYSTEP_MILLIMETER_UNITS)
    #define BABYSTEP_SIZE_X int32_t((BABYSTEP_MULTIPLICATOR_XY) * planner.settings.axis_steps_per_mm[X_AXIS])
    #define BABYSTEP_SIZE_Y int32_t((BABYSTEP_MULTIPLICATOR_XY) * planner.settings.axis_steps_per_mm[Y_AXIS])
    #define BABYSTEP_SIZE_Z int32_t((BABYSTEP_MULTIPLICATOR_Z)  * planner.settings.axis_steps_per_mm[Z_AXIS])
  #else
    #define BABYSTEP_SIZE_X (BABYSTEP_MULTIPLICATOR_XY)
    #define BABYSTEP_SIZE_Y (BABYSTEP_MULTIPLICATOR_XY)
    #define BABYSTEP_SIZE_Z (BABYSTEP_MULTIPLICATOR_Z)
  #endif
#endif

#if IS_KINEMATIC && HAS_JUNCTION_DEVIATION
  #define HAS_DIST_MM_ARG 1
#endif

/**
 * Planner block flags as boolean bit fields
 */
enum BlockFlagBit {
  // Recalculate trapezoids on entry junction. For optimization.
  BLOCK_BIT_RECALCULATE,

  // The block is segment 2+ of a longer move
  BLOCK_BIT_CONTINUED,

  // Sync the stepper counts from the block
  BLOCK_BIT_SYNC_POSITION

  // Direct stepping page
  OPTARG(DIRECT_STEPPING, BLOCK_BIT_PAGE)

  // Sync the fan speeds from the block
  OPTARG(LASER_SYNCHRONOUS_M106_M107, BLOCK_BIT_SYNC_FANS)

  // Sync laser power from a queued block
  OPTARG(LASER_POWER_SYNC, BLOCK_BIT_LASER_PWR)
};

/**
 * Planner block flags as boolean bit fields
 */
typedef struct {
  union {
    uint8_t bits;

    struct {
      bool recalculate:1;

      bool continued:1;

      bool sync_position:1;

      #if ENABLED(DIRECT_STEPPING)
        bool page:1;
      #endif

      #if ENABLED(LASER_SYNCHRONOUS_M106_M107)
        bool sync_fans:1;
      #endif

      #if ENABLED(LASER_POWER_SYNC)
        bool sync_laser_pwr:1;
      #endif
    };
  };

  void clear() volatile { bits = 0; }
  void apply(const uint8_t f) volatile { bits |= f; }
  void apply(const BlockFlagBit b) volatile { SBI(bits, b); }
  void reset(const BlockFlagBit b) volatile { bits = _BV(b); }

} block_flags_t;

#if ENABLED(LASER_FEATURE)

  typedef struct {
    bool isEnabled:1;                                 // Set to engage the inline laser power output.
    bool dir:1;
    bool isPowered:1;                                 // Set on any parsed G1, G2, G3, or G5 powered move, cleared on G0 and G28.
    bool isSyncPower:1;                               // Set on a M3 sync based set laser power, used to determine active trap power
    bool Reserved:4;
  } power_status_t;

  typedef struct {
    power_status_t status;                            // See planner settings for meaning
    uint8_t power;                                    // Ditto; When in trapezoid mode this is nominal power

    #if ENABLED(LASER_POWER_TRAP)
      float trap_ramp_active_pwr;                     // Laser power level during active trapezoid smoothing
      float trap_ramp_entry_incr;                     // Acceleration per step laser power increment (trap entry)
      float trap_ramp_exit_decr;                      // Deceleration per step laser power decrement (trap exit)
    #endif
  } block_laser_t;

#endif

typedef struct DistanceMM : abce_float_t {
  #if ANY(HAS_REAL_X, HAS_REAL_Y, HAS_REAL_Z)
    struct {
      #if HAS_REAL_X
        float x;
      #endif
      #if HAS_REAL_Y
        float y;
      #endif
      #if HAS_REAL_Z
        float z;
      #endif
    } real;
  #endif
  const float& operator[](const int n) const {
    switch (n) {
      #if HAS_REAL_X
        case X_REAL: return real.x;
      #endif
      #if HAS_REAL_Y
        case Y_REAL: return real.y;
      #endif
      #if HAS_REAL_Z
        case Z_REAL: return real.z;
      #endif
      default: break;
    }
    return pos[n];
  }
  float& operator[](const int n) {
    switch (n) {
      #if HAS_REAL_X
        case X_REAL: return real.x;
      #endif
      #if HAS_REAL_Y
        case Y_REAL: return real.y;
      #endif
      #if HAS_REAL_Z
        case Z_REAL: return real.z;
      #endif
      default: break;
    }
    return pos[n];
  }
} ext_distance_t;

/**
 * struct block_t
 *
 * A single entry in the planner buffer.
 * Tracks linear movement over multiple axes.
 *
 * The "nominal" values are as-specified by G-code, and
 * may never actually be reached due to acceleration limits.
 */
typedef struct PlannerBlock {

  volatile block_flags_t flag;              // Block flags

  bool is_sync_pos() const { return flag.sync_position; }
  bool is_sync_fan() const { return TERN0(LASER_SYNCHRONOUS_M106_M107, flag.sync_fans); }
  bool is_sync_pwr() const { return TERN0(LASER_POWER_SYNC, flag.sync_laser_pwr); }
  bool is_sync() const { return is_sync_pos() || is_sync_fan() || is_sync_pwr(); }
  bool is_page() const { return TERN0(DIRECT_STEPPING, flag.page); }
  bool is_move() const { return !(is_sync() || is_page()); }

  // Fields used by the motion planner to manage acceleration
  float nominal_speed,                      // The nominal speed for this block in (mm/sec)
        entry_speed_sqr,                    // Entry speed at previous-current junction in (mm/sec)^2
        min_entry_speed_sqr,                // Minimum allowable junction entry speed in (mm/sec)^2
        max_entry_speed_sqr,                // Maximum allowable junction entry speed in (mm/sec)^2
        millimeters,                        // The total travel of this block in mm
        steps_per_mm,                       // steps/mm
        acceleration;                       // acceleration mm/sec^2

  #if ENABLED(FTM_CONSTANT_JOLT)
    float vmax_junction;                    // Original junction speed limit (mm/sec), never modified by recalculate
  #endif

  union {
    abce_ulong_t steps;                     // Step count along each axis
    abce_long_t position;                   // New position to force when this sync block is executed
  };
  uint32_t step_event_count;                // The number of step events required to complete this block

  #if HAS_MULTI_EXTRUDER
    uint8_t extruder;                       // The extruder to move (if E move)
  #else
    static constexpr uint8_t extruder = 0;
  #endif

  #if ENABLED(MIXING_EXTRUDER)
    mixer_comp_t b_color[MIXING_STEPPERS];  // Normalized color for the mixing steppers
  #endif

  // Settings for the trapezoid generator
  uint32_t accelerate_before,               // The index of the step event where cruising starts
           decelerate_start;                // The index of the step event on which to start decelerating

  #if ENABLED(SMOOTH_LIN_ADVANCE)
    uint32_t cruise_time;                   // Cruise time in STEP timer counts
    int32_t e_step_ratio_q30;               // Ratio of e steps to block steps.
    #if ENABLED(INPUT_SHAPING_E_SYNC)
      uint32_t xy_length_inv_q30;           // Inverse of block->steps.x + block.steps.y
    #endif
  #endif
  #if ANY(S_CURVE_ACCELERATION, SMOOTH_LIN_ADVANCE)
    uint32_t cruise_rate,                   // The actual cruise rate to use, between end of the acceleration phase and start of deceleration phase
             acceleration_time,             // Acceleration time and deceleration time in STEP timer counts
             deceleration_time;
  #endif
  #if ENABLED(S_CURVE_ACCELERATION)
    uint32_t acceleration_time_inverse,     // Inverse of acceleration and deceleration periods, expressed as integer. Scale depends on CPU being used
             deceleration_time_inverse;
  #endif
  #if ENABLED(HAS_STANDARD_MOTION) && (DISABLED(S_CURVE_ACCELERATION) || ENABLED(FREEZE_FEATURE))
    uint32_t acceleration_rate;             // Acceleration rate in (2^24 steps)/timer_ticks*s
  #endif

  AxisBits direction_bits;                  // Direction bits set for this block, where 1 is forward motion

  #if ENABLED(FT_MOTION)
    ext_distance_t ext_distance_mm;         // The distance traveled in mm along each axis
  #endif

  #if ANY(SMOOTH_LIN_ADVANCE, FTM_HAS_LIN_ADVANCE)
    bool use_advance_lead;                  // Linear / Pressure Advance extrusion
  #endif

  #if ENABLED(LIN_ADVANCE)
    #if HAS_ROUGH_LIN_ADVANCE
      uint32_t la_advance_rate;             // The rate at which steps are added whilst accelerating
      uint8_t  la_scaling;                  // Scale ISR frequency down and step frequency up by 2 ^ la_scaling
      uint16_t max_adv_steps,               // Max advance steps to get cruising speed pressure
               final_adv_steps;             // Advance steps for exit speed pressure
    #endif
  #endif

  #if ENABLED(FT_MOTION)
    float entry_speed,                      // Block entry speed in steps units
          exit_speed;                       // Block exit speed in steps units
  #endif

  #if HAS_STANDARD_MOTION
    uint32_t nominal_rate,                  // The nominal step rate for this block in step_events/sec
             initial_rate,                  // The jerk-adjusted step rate at start of block
             final_rate,                    // The minimal rate at exit
             acceleration_steps_per_s2;     // acceleration steps/sec^2
  #endif

  #if ENABLED(DIRECT_STEPPING)
    page_idx_t page_idx;                    // Page index used for direct stepping
  #endif

  #if HAS_CUTTER
    cutter_power_t cutter_power;            // Power level for Spindle, Laser, etc.
  #endif

  #if HAS_FAN
    uint8_t fan_speed[FAN_COUNT];           // Speeds of all fans
  #endif

  #if ENABLED(BARICUDA)
    uint8_t valve_pressure, e_to_p_pressure;
  #endif

  #if HAS_WIRED_LCD
    uint32_t segment_time_us;
  #endif

  #if ENABLED(POWER_LOSS_RECOVERY)
    uint32_t sdpos;
    xyze_pos_t start_position;
  #endif

  #if ENABLED(LASER_FEATURE)
    block_laser_t laser;
  #endif

  void reset() { memset((char*)this, 0, sizeof(*this)); }

} block_t;

#if ANY(HAS_LIN_ADVANCE_K, FEEDRATE_SCALING, GRADIENT_MIX, LCD_SHOW_E_TOTAL, POWER_LOSS_RECOVERY)
  #define HAS_POSITION_FLOAT 1
#endif

constexpr uint8_t block_sub_mod(const uint8_t v1, const uint8_t v2) {
  return v1 >= v2 ? v1 - v2 : v1 - v2 + BLOCK_BUFFER_SIZE;
}

constexpr uint8_t block_add_mod(const uint8_t v1, const uint8_t v2) {
  return v1 + v2 < BLOCK_BUFFER_SIZE ? v1 + v2 : v1 + v2 - BLOCK_BUFFER_SIZE;
}

#if IS_POWER_OF_2(BLOCK_BUFFER_SIZE)
  #define BLOCK_MOD(n) ((n)&((BLOCK_BUFFER_SIZE)-1))
#else
  #define BLOCK_MOD(n) ((n)%(BLOCK_BUFFER_SIZE))
#endif

#if ENABLED(LASER_FEATURE)
  typedef struct {
    /**
     * Laser status flags
     */
    power_status_t status;
    /**
     * Laser power: 0 or 255 in case of PWM-less laser,
     * or the OCR (oscillator count register) value;
     * Using OCR instead of raw power, because it avoids
     * floating point operations during the move loop.
     */
    volatile uint8_t power;
  } laser_state_t;
#endif

#if DISABLED(EDITABLE_STEPS_PER_UNIT)
  static constexpr float _dasu[] = DEFAULT_AXIS_STEPS_PER_UNIT;
#endif

typedef struct PlannerSettings {
   uint32_t max_acceleration_mm_per_s2[DISTINCT_AXES]; // (mm/s^2) M201 XYZE
   uint32_t min_segment_time_us;                       // (µs) M205 B

  // (steps) M92 XYZE - Steps per millimeter
  #if ENABLED(EDITABLE_STEPS_PER_UNIT)
    float axis_steps_per_mm[DISTINCT_AXES];
  #else
    #define _DASU(N) _dasu[ALIM(N, _dasu)],
    #define _EASU(N) _dasu[ALIM(E_AXIS + N, _dasu)],
    static constexpr float axis_steps_per_mm[DISTINCT_AXES] = {
      REPEAT(NUM_AXES, _DASU)
      TERN_(HAS_EXTRUDERS, REPEAT(DISTINCT_E, _EASU))
    };
    #undef _EASU
    #undef _DASU
  #endif

  feedRate_t max_feedrate_mm_s[DISTINCT_AXES]; // (mm/s)   M203 XYZE - Max speeds
       float acceleration,                     // (mm/s^2) M204 S - Normal acceleration. DEFAULT ACCELERATION for all printing moves.
             retract_acceleration,             // (mm/s^2) M204 R - Retract acceleration. Filament pull-back and push-forward while standing still in the other axes
             travel_acceleration;              // (mm/s^2) M204 T - Travel acceleration. DEFAULT ACCELERATION for all NON printing moves.
  feedRate_t min_feedrate_mm_s,                // (mm/s)   M205 S - Minimum linear feedrate
             min_travel_feedrate_mm_s;         // (mm/s)   M205 T - Minimum travel feedrate
} planner_settings_t;

#include "settings/setting.h"

/**
 * The planner motion settings are stored in the "PLAN" block: planner.settings (M92, M201, M203,
 * M204, M205), then planner.max_jerk with CLASSIC_JERK or planner.junction_deviation_mm without.
 * The values stay where they are (used everywhere), so this holds no data of its own.
 * The array lengths depend on DISTINCT_AXES, so a stored block of any other length is
 * rejected and reset to defaults.
 */
struct planner_motion_settings_t : SettingsFeature<fourcc("PLAN"), 1> {
  static constexpr uint16_t settings_size() {
    return uint16_t(sizeof(planner_settings_t)
      + TERN0(CLASSIC_JERK, sizeof(xyze_pos_t))
      + TERN0(HAS_JUNCTION_DEVIATION, sizeof(float))
    );
  }
  static void settings_reset();
  static void settings_save();
  static bool settings_load(const uint16_t ver, const uint16_t len);
};

/**
 * Units and formats of the planner motion settings, for their G-codes, reports, and menus.
 * Use them with SettingArrayRef and SettingElemRef on the stored values, e.g.,
 *   SettingElemRef<PlannerAcceleration>(planner.settings.acceleration).parse('P');
 *   SettingArrayRef<PlannerMaxFeedrate>(planner.settings.max_feedrate_mm_s)[a].report(AXIS_CHAR(a));
 * G-code never limited these values, so they have no range here. Menus give their own limits
 * with MenuItem_setting_range. Defaults stay with settings_reset.
 */

// Rotational axes use degrees. Others use linear units (mm or inches).
constexpr bool planner_axis_rotates(const uint8_t a) {
  return a == 3 ? ENABLED(AXIS4_ROTATES) : a == 4 ? ENABLED(AXIS5_ROTATES) : a == 5 ? ENABLED(AXIS6_ROTATES)
       : a == 6 ? ENABLED(AXIS7_ROTATES) : a == 7 ? ENABLED(AXIS8_ROTATES) : a == 8 ? ENABLED(AXIS9_ROTATES) : 0;
}

// Units of axis a, with another for the extruders (axes from NUM_AXES up)
constexpr SettingUnits planner_axis_units(const uint8_t a, const SettingUnits lin, const SettingUnits e) {
  return a >= NUM_AXES ? e : planner_axis_rotates(a) ? SettingUnits::NONE : lin;
}

// A value for each axis, with the units of each
#define PLANNER_AXIS_INFO(NAME, FORMAT, KIND, LIN, E) \
  struct NAME { \
    typedef ValueFormat_##FORMAT format_t; \
    static constexpr SettingUnits units(const uint8_t a) { return planner_axis_units(a, SettingUnits::LIN, SettingUnits::E); } \
    static constexpr SettingAxisUnits axis_units() { return SettingAxisUnits::KIND; } \
  }

#if ENABLED(EDITABLE_STEPS_PER_UNIT)
  PLANNER_AXIS_INFO(PlannerSteps,       float72,    PER_UNIT,            PER_LINEAR, PER_E_VOLUMETRIC);  // M92 (steps per unit)
#endif
PLANNER_AXIS_INFO(PlannerMaxAccel,      long5_25,   LINEAR_E_VOLUMETRIC, LINEAR,     E_VOLUMETRIC);      // M201 (uint32_t)
PLANNER_AXIS_INFO(PlannerMaxFeedrate,   float5,     LINEAR_E_VOLUMETRIC, LINEAR,     E_VOLUMETRIC);      // M203
#if ENABLED(CLASSIC_JERK)
  PLANNER_AXIS_INFO(PlannerMaxJerk,     float3,     LINEAR,              LINEAR,     LINEAR);            // M205 X, Y, I... (in the menu)
  PLANNER_AXIS_INFO(PlannerMaxJerkFine, float52sign, LINEAR,             LINEAR,     LINEAR);            // M205 Z, E (in the menu)
#endif

//               NAME                        FORMAT     UNITS
SETTING_INFO_UNITS(PlannerAcceleration,        float5_25, LINEAR);  // M204 P
SETTING_INFO_UNITS(PlannerRetractAcceleration, float5,    LINEAR);  // M204 R
SETTING_INFO_UNITS(PlannerTravelAcceleration,  float5_25, LINEAR);  // M204 T
SETTING_INFO_UNITS(PlannerMinFeedrate,         float5,    LINEAR);  // M205 S
SETTING_INFO_UNITS(PlannerMinTravelFeedrate,   float5,    LINEAR);  // M205 T

// These two have a range
//           NAME                   FORMAT    UNITS   DEFAULT                 MIN     MAX
SETTING_INFO(PlannerMinSegmentTime, long5,    NONE,   DEFAULT_MINSEGMENTTIME, 0,      INT32_MAX);  // (µs) M205 B
#if HAS_JUNCTION_DEVIATION
  SETTING_INFO(JunctionDeviation,   float43,  LINEAR, JUNCTION_DEVIATION_MM,  0.001f,  0.3f);       // (mm) M205 J. The menu allows the same range.
#endif

#if ENABLED(IMPROVE_HOMING_RELIABILITY)
  struct motion_state_t {
    TERN(DELTA, xyz_ulong_t, xy_ulong_t) acceleration;
    #if ENABLED(CLASSIC_JERK)
      TERN(DELTA, xyz_float_t, xy_float_t) jerk_state;
    #endif
  };
#endif

#if ENABLED(SKEW_CORRECTION_GCODE)

  #include "settings/setting.h"

  //            NAME     FORMAT   UNITS  DEFAULT         MIN              MAX
  SETTING_INFO(SkewXY,   float43, NONE,  XY_SKEW_FACTOR, SKEW_FACTOR_MIN, SKEW_FACTOR_MAX); // M852 I
  #if ENABLED(SKEW_CORRECTION_FOR_Z)
    SETTING_INFO(SkewXZ, float43, NONE,  XZ_SKEW_FACTOR, SKEW_FACTOR_MIN, SKEW_FACTOR_MAX); // M852 J
    SETTING_INFO(SkewYZ, float43, NONE,  YZ_SKEW_FACTOR, SKEW_FACTOR_MIN, SKEW_FACTOR_MAX); // M852 K
  #endif

  // Skew factors, stored in the "SKEW" block
  struct skew_factor_t : SettingsFeature<fourcc("SKEW"), 1> {
    Setting<SkewXY> xy;
    #if ENABLED(SKEW_CORRECTION_FOR_Z)
      Setting<SkewXZ> xz;
      Setting<SkewYZ> yz;
      SETTINGS_STORED(xy, xz, yz)
    #else
      static constexpr float xz = XZ_SKEW_FACTOR, yz = YZ_SKEW_FACTOR;
      SETTINGS_STORED(xy)
    #endif
  };

#elif ENABLED(SKEW_CORRECTION)

  typedef struct {
    const float xy = XY_SKEW_FACTOR,
                xz = XZ_SKEW_FACTOR, yz = YZ_SKEW_FACTOR;
  } skew_factor_t;

#endif

#if ABL_PLANAR

  #include "settings/setting.h"

  /**
   * The Planar Bed Leveling matrix is stored in the "ABLP" block as raw measured data.
   * The matrix stays in Planner::bed_level_matrix (used everywhere), so this holds no data.
   */
  struct abl_planar_settings_t : SettingsFeature<fourcc("ABLP"), 1> {
    static constexpr uint16_t settings_size() { return sizeof(matrix_3x3); }
    static void settings_reset();
    static void settings_save();
    static bool settings_load(const uint16_t ver, const uint16_t);
  };

#endif

#if HAS_LIN_ADVANCE_K

  #include "settings/setting.h"

  // Default K and tau of each extruder. A short ADVANCE_K / ADVANCE_TAU array repeats its last value.
  #if ENABLED(DISTINCT_E_FACTORS)
    constexpr float la_k_init[] = ADVANCE_K;
    constexpr float la_k_default(const uint8_t e) { return la_k_init[ALIM(e, la_k_init)]; }
    #if ENABLED(SMOOTH_LIN_ADVANCE)
      constexpr float la_tau_init[] = ADVANCE_TAU;
      constexpr float la_tau_default(const uint8_t e) { return la_tau_init[ALIM(e, la_tau_init)]; }
    #endif
  #else
    constexpr float la_k_default(const uint8_t) { return ADVANCE_K; }
    #if ENABLED(SMOOTH_LIN_ADVANCE)
      constexpr float la_tau_default(const uint8_t) { return ADVANCE_TAU; }
    #endif
  #endif

  // Linear Advance K (mm of filament per mm/s of extruder speed), per extruder
  struct AdvanceK {
    typedef ValueFormat_float42_52 format_t;
    typedef float type_t;
    static constexpr SettingUnits units() { return SettingUnits::NONE; }
    static constexpr float dflt() { return la_k_default(0); }
    static constexpr float vmin() { return 0; }
    static constexpr float vmax() { return 10; }
    static const float_setting_desc_t* desc(const uint8_t=0) {
      #define _ADVANCE_K_DESC(N) { la_k_default(N), 0, 10, SettingUnits::NONE },
      static const float_setting_desc_t d[DISTINCT_E] SETTING_PROGMEM = { REPEAT(DISTINCT_E, _ADVANCE_K_DESC) };
      #undef _ADVANCE_K_DESC
      return d;
    }
  };

  #if ENABLED(SMOOTH_LIN_ADVANCE)
    // Smoothing time (s) per extruder, also the lookahead time of the smoother
    struct AdvanceTau {
      typedef ValueFormat_float54 format_t;
      typedef float type_t;
      static constexpr SettingUnits units() { return SettingUnits::NONE; }
      static constexpr float dflt() { return la_tau_default(0); }
      static constexpr float vmin() { return 0; }
      static constexpr float vmax() { return 0.5f; }
      static const float_setting_desc_t* desc(const uint8_t=0) {
        #define _ADVANCE_TAU_DESC(N) { la_tau_default(N), 0, 0.5f, SettingUnits::NONE },
        static const float_setting_desc_t d[DISTINCT_E] SETTING_PROGMEM = { REPEAT(DISTINCT_E, _ADVANCE_TAU_DESC) };
        #undef _ADVANCE_TAU_DESC
        return d;
      }
    };
  #endif

  // Linear Advance settings, stored in the "LADV" block. Items are indexed by extruder (DISTINCT_E).
  struct lin_advance_settings_t : SettingsFeature<fourcc("LADV"), 1> {
    SettingArray<AdvanceK, DISTINCT_E> K;           // M900 K
    #if ENABLED(SMOOTH_LIN_ADVANCE)
      SettingArray<AdvanceTau, DISTINCT_E> tau;     // M900 U
      SETTINGS_STORED(K, tau)
      // Apply the derived K and tau values after M501 / M502 / boot
      static void settings_did_change();
    #else
      SETTINGS_STORED(K)
    #endif
  };

#endif // HAS_LIN_ADVANCE_K

#if ENABLED(DISABLE_OTHER_EXTRUDERS)
  typedef uvalue_t((BLOCK_BUFFER_SIZE) * 2) last_move_t;
#endif

#if ENABLED(ARC_SUPPORT)
  #define HINTS_CURVE_RADIUS
  #define HINTS_SAFE_EXIT_SPEED
#endif

struct PlannerHints {
  float millimeters = 0.0;            // Move Length, if known, else 0.
  #if ENABLED(FEEDRATE_SCALING)
    float inv_duration = 0.0;         // Reciprocal of the move duration, if known
  #endif
  #if ENABLED(HINTS_CURVE_RADIUS)
    float curve_radius = 0.0;         // Radius of curvature of the motion path - to calculate cornering speed
  #else
    static constexpr float curve_radius = 0.0;
  #endif
  #if ENABLED(HINTS_SAFE_EXIT_SPEED)
    float safe_exit_speed_sqr = 0.0;  // Square of the speed considered "safe" at the end of the segment
                                      // i.e., at or below the exit speed of the segment that the planner
                                      // would calculate if it knew the as-yet-unbuffered path
  #endif

  #if HAS_ROTATIONAL_AXES
    bool cartesian_move = true;       // True if linear motion of the tool centerpoint relative to the workpiece occurs.
                                      // False if no movement of the tool center point relative to the work piece occurs
                                      // (i.e. the tool rotates around the tool centerpoint)
  #endif
  PlannerHints(const float mm=0.0f) : millimeters(mm) {}
};

class Planner {
  public:

    /**
     * The move buffer, calculated in stepper steps
     *
     * block_buffer is a ring buffer...
     *
     *             head,tail : indexes for write,read
     *            head==tail : the buffer is empty
     *            head!=tail : blocks are in the buffer
     *   head==(tail-1)%size : the buffer is full
     *
     *  Writer of head is Planner::buffer_segment().
     *  Reader of tail is Stepper::isr(). Always consider tail busy / read-only
     */
    static block_t block_buffer[BLOCK_BUFFER_SIZE];
    static volatile uint8_t block_buffer_head,      // Index of the next block to be pushed
                            block_buffer_nonbusy,   // Index of the first non busy block
                            block_buffer_tail;      // Index of the busy block, if any
    static uint16_t cleaning_buffer_counter;        // A counter to disable queuing of blocks
    static uint8_t delay_before_delivering;         // This counter delays delivery of blocks when queue becomes empty to allow the opportunity of merging blocks

    #if ENABLED(DISTINCT_E_FACTORS)
      static uint8_t last_extruder;                 // Respond to extruder change
    #endif

    #if ENABLED(DIRECT_STEPPING)
      static uint32_t last_page_step_rate;          // Last page step rate given
      static AxisBits last_page_dir;                // Last page direction given, where 1 represents forward or positive motion
    #endif

    #if HAS_EXTRUDERS
      static int16_t flow_percentage[EXTRUDERS];    // Extrusion factor for each extruder
      static float e_factor[EXTRUDERS];             // The flow percentage and volumetric multiplier combine to scale E movement
      static float e_step_remainder[EXTRUDERS];     // (steps) Fraction of a step left over from scaling E by e_factor, carried to the next block
    #endif

    #if HAS_VOLUMETRIC_EXTRUSION
      static float volumetric_area_nominal;           // (mm^3) Nominal cross-sectional area
      static float volumetric_multiplier[EXTRUDERS];  // (1/mm^2) Reciprocal of cross-sectional area of filament. Pre-calculated to reduce computation in the planner
                                                      // May be auto-adjusted by a filament width sensor
    #endif

    #if ENABLED(VOLUMETRIC_EXTRUDER_LIMIT)
      static float volumetric_extruder_feedrate_limit[EXTRUDERS]; // (mm/s) Feedrate limit calculated from volumetric.extruder_limit
    #endif

    static planner_settings_t settings;
    static planner_motion_settings_t motion_settings; // The "PLAN" block

    #if ENABLED(LASER_FEATURE)
      static laser_state_t laser_inline;
    #endif

    static uint32_t max_acceleration_steps_per_s2[DISTINCT_AXES]; // (steps/s^2) Derived from mm_per_s2

    #if ENABLED(EDITABLE_STEPS_PER_UNIT)
      static float mm_per_step[DISTINCT_AXES];        // Millimeters per step
    #else
      #define _RSTEP(N) RECIPROCAL(settings.axis_steps_per_mm[N]),
      static constexpr float mm_per_step[DISTINCT_AXES] = { REPEAT(DISTINCT_AXES, _RSTEP) };
      #undef _RSTEP
    #endif

    #if HAS_JUNCTION_DEVIATION
      static float junction_deviation_mm;             // (mm) M205 J
      #if HAS_LINEAR_E_JERK
        static float max_e_jerk[DISTINCT_E];          // Calculated from junction_deviation_mm
      #endif
    #else // CLASSIC_JERK
      // (mm/s^2) M205 XYZ(E) - The largest speed change requiring no acceleration.
      static xyze_pos_t max_jerk;
    #endif

    #if HAS_LEVELING
      static bool leveling_active;          // Flag that bed leveling is enabled
      #if ABL_PLANAR
        static abl_planar_settings_t abl_planar;
        static matrix_3x3 bed_level_matrix; // Transform to compensate for bed level
      #endif
      #if ENABLED(ENABLE_LEVELING_FADE_HEIGHT)
        static float z_fade_height, inverse_z_fade_height;
      #endif
    #else
      static constexpr bool leveling_active = false;
    #endif

    #if HAS_LIN_ADVANCE_K
      static lin_advance_settings_t lin_advance; // Initialized by settings.load
      static void set_advance_k(const float k, const uint8_t e=motion.extruder); // Clamped to the allowed range
      static float get_advance_k(const uint8_t e=motion.extruder) {
        UNUSED(e);
        return lin_advance.K[E_INDEX_N(e)];
      }
    #endif

    #if ENABLED(SMOOTH_LIN_ADVANCE)
      static void apply_advance_k(const uint8_t e); // Update K in Q27 after K changes
      static uint32_t get_advance_k_q27(const uint8_t e=motion.extruder) {
        UNUSED(e);
        return extruder_advance_K_q27[E_INDEX_N(e)];
      }
    #endif

    /**
     * The current position of the tool in absolute steps
     * Recalculated if any axis_steps_per_mm are changed by G-code
     */
    static xyze_long_t position;

    #if HAS_POSITION_FLOAT
      static xyze_pos_t position_float;
    #endif

    #if IS_KINEMATIC
      static xyze_pos_t position_cart;
    #endif

    #if ENABLED(SKEW_CORRECTION)
      static skew_factor_t skew_factor;
    #endif

    #if ENABLED(SD_ABORT_ON_ENDSTOP_HIT)
      static bool abort_on_endstop_hit;
    #endif
    #ifdef XY_FREQUENCY_LIMIT
      static int8_t xy_freq_limit_hz;         // Minimum XY frequency setting
      static float xy_freq_min_speed_factor;  // Minimum speed factor setting
      static int32_t xy_freq_min_interval_us; // Minimum segment time based on xy_freq_limit_hz
      static void refresh_frequency_limit() {
        //xy_freq_min_interval_us = xy_freq_limit_hz ?: LROUND(1000000.0f / xy_freq_limit_hz);
        if (xy_freq_limit_hz)
          xy_freq_min_interval_us = LROUND(1000000.0f / xy_freq_limit_hz);
      }
      static void set_min_speed_factor_u8(const uint8_t v255) {
        xy_freq_min_speed_factor = float(ui8_to_percent(v255)) / 100;
      }
      static void set_frequency_limit(const uint8_t hz) {
        xy_freq_limit_hz = constrain(hz, 0, 100);
        refresh_frequency_limit();
      }
    #endif

  private:

    /**
     * Speed of previous path line segment
     */
    static xyze_float_t previous_speed;

    /**
     * Nominal speed of previous path line segment (mm/s)^2
     */
    static float previous_nominal_speed;

    /**
     * Limit where 64bit math is necessary for acceleration calculation
     */
    static uint32_t acceleration_long_cutoff;

    #ifdef MAX7219_DEBUG_SLOWDOWN
      friend class Max7219;
      static uint8_t slowdown_count;
    #endif

    #if ENABLED(ENABLE_LEVELING_FADE_HEIGHT)
      static float last_fade_z;
    #endif

    #if ENABLED(DISABLE_OTHER_EXTRUDERS)
      // Counters to manage disabling inactive extruder steppers
      static last_move_t extruder_last_move[E_STEPPERS];
    #endif

    #if HAS_WIRED_LCD
      volatile static uint32_t block_buffer_runtime_us; // Theoretical block buffer runtime in µs
    #endif

    #if ENABLED(SMOOTH_LIN_ADVANCE)
      static uint32_t extruder_advance_K_q27[DISTINCT_E];
    #endif

  public:

    /**
     * Instance Methods
     */

    Planner();

    void init();

    /**
     * Static (class) Methods
     */

    // Recalculate steps/s^2 accelerations based on mm/s^2 settings
    static void refresh_acceleration_rates();

    /**
     * Recalculate 'position' and 'mm_per_step'.
     * Must be called whenever settings.axis_steps_per_mm changes!
     */
    static void refresh_positioning();

    // For an axis set the Maximum Acceleration in mm/s^2
    static void set_max_acceleration(const AxisEnum axis, float inMaxAccelMMS2);

    // For an axis set the Maximum Feedrate in mm/s
    static void set_max_feedrate(const AxisEnum axis, float inMaxFeedrateMMS);

    // For an axis set the Maximum Jerk (instant change) in mm/s
    #if ENABLED(CLASSIC_JERK)
      static void set_max_jerk(const AxisEnum axis, float inMaxJerkMMS);
    #else
      static void set_max_jerk(const AxisEnum, const float) {}
    #endif

    #if HAS_EXTRUDERS
      FORCE_INLINE static void refresh_e_factor(const uint8_t e) {
        e_factor[e] = MUL_TERN(HAS_VOLUMETRIC_EXTRUSION, flow_percentage[e] * 0.01f, volumetric_multiplier[e]);
      }

      static void set_flow(const uint8_t e, const int16_t flow) {
        flow_percentage[e] = flow;
        refresh_e_factor(e);
      }

    #endif

    // Manage fans, paste pressure, etc.
    static void check_axes_activity();

    #if ENABLED(AUTOTEMP)
      static float get_high_e_speed();
    #endif

    #if ENABLED(FILAMENT_WIDTH_SENSOR)
      void apply_filament_width_sensor(const int8_t encoded_ratio);

      static float volumetric_percent(const bool vol) {
        return 100.0f * (vol
            ? volumetric_area_nominal / volumetric_multiplier[FILAMENT_SENSOR_EXTRUDER_NUM]
            : volumetric_multiplier[FILAMENT_SENSOR_EXTRUDER_NUM]
        );
      }
    #endif

    #if ENABLED(IMPROVE_HOMING_RELIABILITY)
      void enable_stall_prevention(const bool onoff);
    #endif

    #if HAS_VOLUMETRIC_EXTRUSION

      // Update multipliers based on new diameter measurements
      static void calculate_volumetric_multipliers();

      #if ENABLED(VOLUMETRIC_EXTRUDER_LIMIT)
        // Update pre calculated extruder feedrate limits based on volumetric values
        static void calculate_volumetric_extruder_limit(const uint8_t e);
        static void calculate_volumetric_extruder_limits();
        FORCE_INLINE static void set_volumetric_extruder_limit(const uint8_t e, const float v) {
          volumetric.extruder_limit[e] = v;
          calculate_volumetric_extruder_limit(e);
        }
      #endif

      FORCE_INLINE static void set_filament_size(const uint8_t e, const float v) {
        volumetric.filament_size[e] = v; // Clamped to its range
        volumetric_area_nominal = CIRCLE_AREA(volumetric.filament_size[e].value * 0.5); //TODO: should it be per extruder
        // make sure all extruders have some sane value for the filament size
        for (uint8_t i = 0; i < EXTRUDERS; ++i)
          if (!volumetric.filament_size[i]) volumetric.filament_size[i] = DEFAULT_NOMINAL_FILAMENT_DIA;
      }

    #endif

    #if ENABLED(ENABLE_LEVELING_FADE_HEIGHT)

      /**
       * Get the Z leveling fade factor based on the given Z height,
       * re-calculating only when needed.
       *
       *  Returns 1.0 if planner.z_fade_height is 0.0.
       *  Returns 0.0 if Z is past the specified 'Fade Height'.
       */
      static float fade_scaling_factor_for_z(const float rz) {
        static float z_fade_factor = 1;
        if (!z_fade_height || rz <= 0) return 1;
        if (rz >= z_fade_height) return 0;
        if (last_fade_z != rz) {
          last_fade_z = rz;
          z_fade_factor = 1 - rz * inverse_z_fade_height;
        }
        return z_fade_factor;
      }

      FORCE_INLINE static void force_fade_recalc() { last_fade_z = -999.999f; }

      FORCE_INLINE static void set_z_fade_height(const float zfh) {
        z_fade_height = zfh > 0 ? zfh : 0;
        inverse_z_fade_height = RECIPROCAL(z_fade_height);
        force_fade_recalc();
      }

      FORCE_INLINE static bool leveling_active_at_z(const float rz) {
        return !z_fade_height || rz < z_fade_height;
      }

    #else

      FORCE_INLINE static float fade_scaling_factor_for_z(const float) { return 1; }

      FORCE_INLINE static bool leveling_active_at_z(const float) { return true; }

    #endif

    #if ENABLED(SKEW_CORRECTION)

      FORCE_INLINE static void skew(float &cx, float &cy, const float cz) {
        if (COORDINATE_OKAY(cx, X_MIN_POS + 1, X_MAX_POS) && COORDINATE_OKAY(cy, Y_MIN_POS + 1, Y_MAX_POS)) {
          const float sx = cx - cy * skew_factor.xy - cz * (skew_factor.xz - (skew_factor.xy * skew_factor.yz)),
                      sy = cy - cz * skew_factor.yz;
          if (COORDINATE_OKAY(sx, X_MIN_POS, X_MAX_POS) && COORDINATE_OKAY(sy, Y_MIN_POS, Y_MAX_POS)) {
            cx = sx; cy = sy;
          }
        }
      }
      FORCE_INLINE static void skew(xyz_pos_t &raw) { skew(raw.x, raw.y, raw.z); }

      FORCE_INLINE static void unskew(float &cx, float &cy, const float cz) {
        if (COORDINATE_OKAY(cx, X_MIN_POS, X_MAX_POS) && COORDINATE_OKAY(cy, Y_MIN_POS, Y_MAX_POS)) {
          const float sx = cx + cy * skew_factor.xy + cz * skew_factor.xz,
                      sy = cy + cz * skew_factor.yz;
          if (COORDINATE_OKAY(sx, X_MIN_POS, X_MAX_POS) && COORDINATE_OKAY(sy, Y_MIN_POS, Y_MAX_POS)) {
            cx = sx; cy = sy;
          }
        }
      }
      FORCE_INLINE static void unskew(xyz_pos_t &raw) { unskew(raw.x, raw.y, raw.z); }

    #endif // SKEW_CORRECTION

    #if HAS_LEVELING
      /**
       * Apply leveling to transform a cartesian position
       * as it will be given to the planner and steppers.
       */
      static void apply_leveling(xyz_pos_t &raw);
      static void unapply_leveling(xyz_pos_t &raw);
      FORCE_INLINE static void force_unapply_leveling(xyz_pos_t &raw) {
        leveling_active = true;
        unapply_leveling(raw);
        leveling_active = false;
      }
    #else
      FORCE_INLINE static void apply_leveling(xyz_pos_t&) {}
      FORCE_INLINE static void unapply_leveling(xyz_pos_t&) {}
    #endif

    #if ENABLED(FWRETRACT)
      static void apply_retract(float &rz, float &e);
      FORCE_INLINE static void apply_retract(xyze_pos_t &raw) { apply_retract(raw.z, raw.e); }
      static void unapply_retract(float &rz, float &e);
      FORCE_INLINE static void unapply_retract(xyze_pos_t &raw) { unapply_retract(raw.z, raw.e); }
    #endif

    #if HAS_POSITION_MODIFIERS
      /**
       * @brief   Apply Skew, Leveling, and Retraction modifiers to the given cartesian position.
       * @details By default leveling is only applied if the planner is the leveling handler (i.e., PLANNER_LEVELING).
       *
       * @param pos       The position to modify
       * @param leveling  Optional bool whether to include the leveling modifier
       */
      FORCE_INLINE static void apply_modifiers(xyze_pos_t &pos, const bool leveling=ENABLED(PLANNER_LEVELING)) {
        TERN_(SKEW_CORRECTION, skew(pos));
        if (leveling) apply_leveling(pos);
        TERN_(FWRETRACT, apply_retract(pos));
      }

      /**
       * @brief   Un-apply Skew, Leveling, and Retraction modifiers to the given cartesian position.
       * @details By default leveling is only un-applied if the planner is the leveling handler (i.e., PLANNER_LEVELING).
       *
       * @param pos       The position to un-modify
       * @param leveling  Optional bool whether to include the leveling modifier
       */
      FORCE_INLINE static void unapply_modifiers(xyze_pos_t &pos, const bool leveling=ENABLED(PLANNER_LEVELING)) {
        TERN_(FWRETRACT, unapply_retract(pos));
        if (leveling) unapply_leveling(pos);
        TERN_(SKEW_CORRECTION, unskew(pos));
      }
    #endif // HAS_POSITION_MODIFIERS

    // Number of moves currently in the planner including the busy block, if any
    FORCE_INLINE static uint8_t movesplanned() { return block_sub_mod(block_buffer_head, block_buffer_tail); }

    // Number of nonbusy moves currently in the planner
    FORCE_INLINE static uint8_t nonbusy_movesplanned() { return block_sub_mod(block_buffer_head, block_buffer_nonbusy); }

    // Remove all blocks from the buffer
    FORCE_INLINE static void clear_block_buffer() {
      block_buffer_tail = 0;
      block_buffer_head = 0;
      block_buffer_nonbusy = 0;
    }

    // Check if movement queue is full
    FORCE_INLINE static bool is_full() { return block_buffer_tail == next_block_index(block_buffer_head); }

    // Get count of movement slots free
    FORCE_INLINE static uint8_t moves_free() { return (BLOCK_BUFFER_SIZE) - 1 - movesplanned(); }

    /**
     * @fn Planner::get_next_free_block
     *
     * @details Get the next head indices (passed by reference)
     *          Wait for the number of spaces to open up in the planner
     *
     * @return  The first head block
     */
    FORCE_INLINE static block_t* get_next_free_block(uint8_t &next_buffer_head, const uint8_t count=1) {

      // Wait until there are enough slots free
      while (moves_free() < count) { marlin.idle(); }

      // Return the first available block
      next_buffer_head = next_block_index(block_buffer_head);
      return &block_buffer[block_buffer_head];
    }

    /**
     * @fn Planner::_buffer_steps
     *
     * @brief Add a new linear movement to the planner queue (in terms of steps).
     *
     * @param target        Target position in steps units
     * @param target_float  Target position in direct (mm, degrees) units.
     * @param cart_dist_mm  The pre-calculated move lengths for all axes, in mm
     * @param fr_mm_s       (Target) speed of the move
     * @param extruder      Target extruder
     * @param hints         Parameters to aid planner calculations
     *
     * @return  true if movement was properly queued, false otherwise (if cleaning)
     */
    static bool _buffer_steps(const xyze_long_t &target
      OPTARG(HAS_POSITION_FLOAT, const xyze_pos_t &target_float)
      OPTARG(HAS_DIST_MM_ARG, const xyze_float_t &cart_dist_mm)
      , feedRate_t fr_mm_s, const uint8_t extruder, const PlannerHints &hints
    );

    /**
     * @fn Planner::_populate_block
     *
     * @brief Populate a block in preparation for insertion.
     * @details Populate the fields of a new linear movement block
     *          that will be added to the queue and processed soon
     *          by the Stepper ISR.
     *
     * @param block         A block to populate
     * @param target        Target position in steps units
     * @param target_float  Target position in native mm
     * @param cart_dist_mm  The pre-calculated move lengths for all axes, in mm
     * @param fr_mm_s       (Target) speed of the move
     * @param extruder      Target extruder
     * @param hints         Parameters to aid planner calculations
     *
     * @return  true if movement is acceptable, false otherwise
     */
    static bool _populate_block(block_t * const block, const xyze_long_t &target
      OPTARG(HAS_POSITION_FLOAT, const xyze_pos_t &target_float)
      OPTARG(HAS_DIST_MM_ARG, const xyze_float_t &cart_dist_mm)
      , feedRate_t fr_mm_s, const uint8_t extruder, const PlannerHints &hints
      , float &minimum_planner_speed_sqr
    );

    /**
     * @fn Planner::buffer_sync_block
     *
     * @brief Add a block to the buffer that just updates the position.
     * @details Supports LASER_SYNCHRONOUS_M106_M107 and LASER_POWER_SYNC power sync block buffer queueing.
     *
     * @param sync_flag  The sync flag to set, determining the type of sync the block will do
     *                   Sets a condition bit to process additional items such as sync fan pwm
     *                   or sync M3/M4 laser power into a queued block
     */
    static void buffer_sync_block(const BlockFlagBit flag=BLOCK_BIT_SYNC_POSITION);

    /**
     * @fn Planner::buffer_segment
     *
     * @brief Add a single linear movement.
     * @details Add a new linear movement to the buffer in axis units.
     *          Leveling and kinematics should be applied before calling this.
     *
     * @param abce          Target position in mm and/or degrees
     * @param cart_dist_mm  The pre-calculated move lengths for all axes, in mm
     * @param fr_mm_s       (Target) speed of the move
     * @param extruder      Optional target extruder (otherwise motion.extruder)
     * @param hints         Optional parameters to aid planner calculations
     *
     * @return  false if no segment was queued due to cleaning, cold extrusion, full queue, etc.
     */
    static bool buffer_segment(const abce_pos_t &abce
      OPTARG(HAS_DIST_MM_ARG, const xyze_float_t &cart_dist_mm)
      , const feedRate_t fr_mm_s
      , const uint8_t extruder=motion.extruder
      , const PlannerHints &hints=PlannerHints()
    );

    /**
     * @fn Planner::buffer_line
     *
     * @brief Add a new linear movement to the buffer.
     * @details The target is cartesian. It's translated to
     *          DELTA/SCARA if needed.
     *
     * @param cart      Target position in mm or degrees
     * @param fr_mm_s   (Target) speed of the move (mm/s)
     * @param extruder  Optional target extruder (otherwise motion.extruder)
     * @param hints     Optional parameters to aid planner calculations
     *
     * @return  false if no segment was queued due to cleaning, cold extrusion, full queue, etc.
     */
    static bool buffer_line(const xyze_pos_t &cart, const feedRate_t fr_mm_s
      , const uint8_t extruder=motion.extruder
      , const PlannerHints &hints=PlannerHints()
    );

    #if HAS_EXTRUDERS
      /**
       * @fn Planner::buffer_e_move
       *
       * @brief Add an extruder-only movement relative to the end of the planner queue.
       * @details Starts from the planner's own end position, so no other axis moves and
       *          neither leveling nor kinematics need to be applied. Backlash is
       *          unaffected (no other axis changes direction).
       *
       * @param de_mm     Distance to extrude (+) or retract (-) in mm of filament
       * @param fr_mm_s   (Target) speed of the move (mm/s)
       * @param extruder  Optional target extruder (otherwise motion.extruder)
       *
       * @return  false if no segment was queued due to cleaning, cold extrusion, full queue, etc.
       */
      static bool buffer_e_move(const float de_mm, const feedRate_t fr_mm_s
        , const uint8_t extruder=motion.extruder
      );
    #endif

    #if ENABLED(DIRECT_STEPPING)
      static void buffer_page(const page_idx_t page_idx, const uint8_t extruder, const uint16_t num_steps);
    #endif

    /**
     * Set the planner.position and individual stepper positions.
     * Used by G92, G28, G29, and other procedures.
     *
     * The supplied position is in the cartesian coordinate space and is
     * translated in to machine space as needed. Modifiers such as leveling
     * and skew are also applied.
     *
     * Multiplies by axis_steps_per_mm[] and does necessary conversion
     * for COREXY / COREXZ / COREYZ to set the corresponding stepper positions.
     *
     * Clears previous speed values.
     */
    static void set_position_mm(const xyze_pos_t &xyze);

    #if HAS_EXTRUDERS
      static void set_e_position_mm(const float e);
    #endif

    /**
     * Set the planner.position and individual stepper positions.
     *
     * The supplied position is in machine space, and no additional
     * conversions are applied.
     */
    static void set_machine_position_mm(const abce_pos_t &abce);

    /**
     * Get an axis position according to stepper position(s)
     * For CORE machines apply translation from ABC to XYZ.
     */
    static float get_axis_position_mm(const AxisEnum axis);

    static abce_pos_t get_axis_positions_mm() {
      const abce_pos_t out = LOGICAL_AXIS_ARRAY(
        get_axis_position_mm(E_AXIS),
        get_axis_position_mm(A_AXIS), get_axis_position_mm(B_AXIS), get_axis_position_mm(C_AXIS),
        get_axis_position_mm(I_AXIS), get_axis_position_mm(J_AXIS), get_axis_position_mm(K_AXIS),
        get_axis_position_mm(U_AXIS), get_axis_position_mm(V_AXIS), get_axis_position_mm(W_AXIS)
      );
      return out;
    }

    // SCARA AB and Polar YB axes are in degrees, not mm
    #if ANY(IS_SCARA, POLAR)
      FORCE_INLINE static float get_axis_position_degrees(const AxisEnum axis) { return get_axis_position_mm(axis); }
    #endif

    // Called to force a quick stop of the machine (for example, when
    // a Full Shutdown is required, or when endstops are hit)
    static void quick_stop();

    #if ENABLED(REALTIME_REPORTING_COMMANDS)
      // Force a quick pause of the machine (e.g., when a pause is required in the middle of move).
      // NOTE: Hard-stops will lose steps so encoders are highly recommended if using these!
      static void quick_pause();
      static void quick_resume();
    #endif

    // Called when an endstop is triggered. Causes the machine to stop immediately
    static void endstop_triggered(const AxisEnum axis);

    // Triggered position of an axis in mm (not core-savvy)
    static float triggered_position_mm(const AxisEnum axis);

    // Blocks are queued, or we're running out moves, or the closed loop controller is waiting
    static bool busy();

    // Block until all buffered steps are executed / cleaned
    static void synchronize();

    // Wait for moves to finish and disable all steppers
    static void finish_and_disable();

    // Periodic handler to manage the cleaning buffer counter
    // Called from the Temperature ISR at ~1kHz
    static void isr() { if (cleaning_buffer_counter) --cleaning_buffer_counter; }

    /**
     * Does the buffer have any blocks queued?
     */
    FORCE_INLINE static bool has_blocks_queued() { return (block_buffer_head != block_buffer_tail); }

    /**
     * Get the current block for processing
     * and mark the block as busy.
     * Return nullptr if the buffer is empty
     * or if there is a first-block delay.
     *
     * WARNING: Called from Stepper ISR context!
     */
    static block_t* get_current_block();

    /**
     * Get a planned upcoming block from the buffer.
     * Return nullptr if the buffer doesn't have the `current + offset` yet.
     *
     * WARNING: Called from Stepper ISR context!
     */
    static block_t* get_future_block(const uint8_t offset);

    /**
     * "Release" the current block so its slot can be reused.
     * Called when the current block is no longer needed.
     */
    FORCE_INLINE static void release_current_block() {
      if (has_blocks_queued())
        block_buffer_tail = next_block_index(block_buffer_tail);
    }

    #if HAS_WIRED_LCD
      static uint16_t block_buffer_runtime();
      static void clear_block_buffer_runtime();
    #endif

    #if HAS_LINEAR_E_JERK
      FORCE_INLINE static void recalculate_max_e_jerk() {
        const float prop = junction_deviation_mm * SQRT(0.5) / (1.0f - SQRT(0.5));
        for (uint8_t i = 0; i < DISTINCT_E; ++i)
          max_e_jerk[i] = SQRT(prop * settings.max_acceleration_mm_per_s2[E_AXIS + i]);
      }
    #endif

  private:

    /**
     * Get the index of the next / previous block in the ring buffer
     */
    static constexpr uint8_t next_block_index(const uint8_t block_index) { return block_add_mod(block_index, 1); }
    static constexpr uint8_t prev_block_index(const uint8_t block_index) { return block_sub_mod(block_index, 1); }

    /**
     * Calculate the maximum allowable speed squared at this point, in order
     * to reach 'target_velocity_sqr' using 'acceleration' within a given
     * 'distance'.
     */
    static float max_allowable_speed_sqr(const float accel, const float target_velocity_sqr, const float distance) {
      return target_velocity_sqr - 2 * accel * distance;
    }

    #if ANY(S_CURVE_ACCELERATION, LIN_ADVANCE)
      /**
       * Calculate the speed reached given initial speed, acceleration and distance
       */
      static float final_speed(const float initial_velocity, const float accel, const float distance) {
        return SQRT(sq(initial_velocity) + 2 * accel * distance);
      }
    #endif

    static void calculate_trapezoid_for_block(block_t * const block, const float entry_speed, const float exit_speed);

    static bool reverse_pass_kernel(block_t * const current, const block_t * const next, const float safe_exit_speed_sqr);
    static void forward_pass_kernel(const block_t * const previous, block_t * const current);

    static void reverse_pass(const float safe_exit_speed_sqr);

    static void recalculate_trapezoids(const float safe_exit_speed_sqr);

    static void recalculate(const float safe_exit_speed_sqr);

    #if IS_KINEMATIC
      // Allow do_homing_move to access internal functions, such as buffer_segment.
      friend void Motion::do_homing_move(const AxisEnum, const float, const feedRate_t, const bool);
    #endif

    #if HAS_JUNCTION_DEVIATION


      // TODO: *might* need to increase a bit, e.g., 6.4e-5f
      #ifndef JD_VECTOR_NORMALIZE_M2_THRESHOLD
        #define JD_VECTOR_NORMALIZE_M2_THRESHOLD 2.0e-6f
      #endif
      // TODO: *might* need to increase a bit, e.g., 8e-3f
      #ifndef LIMIT_DIVISOR_THRESHOLD
        #define LIMIT_DIVISOR_THRESHOLD 1.5e-3f
      #endif

      // TODO: Might change to NOLESS(junction_cos_theta,-0.999968f) in planner.cpp also

      // Return 'true' if the magnitude_sq is insignificant
      FORCE_INLINE static bool normalize_junction_vector(xyze_float_t &vector) {
        float magnitude_sq = 0.0f;
        LOOP_LOGICAL_AXES(axis) if (vector[axis]) magnitude_sq += sq(vector[axis]);
        // Avoid divide by near-zero (to prevent stuttering).
        // Threshold consistent with junction_cos_theta.
        if (magnitude_sq > JD_VECTOR_NORMALIZE_M2_THRESHOLD) {
          vector *= RSQRT(magnitude_sq);
          return false;
        }
        return true;
      }

      // max_value is block->acceleration here used as our nominal or maximum
      // unit_vec is the direction of the normal (i.e., perpendicular) acceleration _only_
      FORCE_INLINE static float limit_jd_acceleration_by_axis_maximum(const float max_value, xyze_float_t &unit_vec) {
        float limit_value = max_value;
        LOOP_LOGICAL_AXES(axis) {
          const float abs_vec = ABS(unit_vec[axis]);
          // Skip small components, avoiding divide by almost-zero
          if (abs_vec > LIMIT_DIVISOR_THRESHOLD) {  // sqrt of normalize_junction_vector() threshold (for good measure)
            // i.e., NOMORE(limit_valuw, settings.max_acceleration_mm_per_s2[axis] / abs_vec)
            //       But we do it this way to avoid division unless limiting.
            if (limit_value * abs_vec > settings.max_acceleration_mm_per_s2[axis])
              limit_value = settings.max_acceleration_mm_per_s2[axis] / abs_vec;
          }
        }
        return limit_value;
      }

    #endif // HAS_JUNCTION_DEVIATION
};

#if HAS_Y_AXIS
  #define PLANNER_XY_FEEDRATE_MM_S _MIN(planner.settings.max_feedrate_mm_s[X_AXIS], planner.settings.max_feedrate_mm_s[Y_AXIS])
#elif HAS_X_AXIS
  #define PLANNER_XY_FEEDRATE_MM_S planner.settings.max_feedrate_mm_s[X_AXIS]
#else
  #define PLANNER_XY_FEEDRATE_MM_S 60.0f
#endif

#define XYZ_HAS_STEPS(B) NUM_AXIS_ANY( \
  B->steps.a, B->steps.b, B->steps.c,  \
  B->steps.i, B->steps.j, B->steps.k,  \
  B->steps.u, B->steps.v, B->steps.w)

#if MIN_STEPS_PER_SEGMENT <= 1
  #define XYZ_HAS_ENOUGH_STEPS XYZ_HAS_STEPS
#else
  #define XYZ_HAS_ENOUGH_STEPS(B) NUM_AXIS_ANY( \
    B->steps.a >= MIN_STEPS_PER_SEGMENT, B->steps.b >= MIN_STEPS_PER_SEGMENT, B->steps.c >= MIN_STEPS_PER_SEGMENT, \
    B->steps.i >= MIN_STEPS_PER_SEGMENT, B->steps.j >= MIN_STEPS_PER_SEGMENT, B->steps.k >= MIN_STEPS_PER_SEGMENT, \
    B->steps.u >= MIN_STEPS_PER_SEGMENT, B->steps.v >= MIN_STEPS_PER_SEGMENT, B->steps.w >= MIN_STEPS_PER_SEGMENT)
#endif

extern Planner planner;
