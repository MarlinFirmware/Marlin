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

#include "../gcode.h"
#include "../../MarlinCore.h"
#include "../../module/planner.h"
#include "../../module/settings/setting_gcode.h"

#if HAS_VOLUMETRIC_EXTRUSION

  /**
   * M200: Set filament diameter and set E axis units to cubic units
   *
   *    T<extruder> - Optional extruder number. Current extruder if omitted.
   *    D<linear>   - Set filament diameter and enable. D0 disables volumetric.
   *    S<bool>     - Turn volumetric ON or OFF.
   *
   * With VOLUMETRIC_EXTRUDER_LIMIT:
   *
   *    L<float>    - Volumetric extruder limit (in mm^3/sec). L0 disables the limit.
   */
  void GcodeSuite::M200() {
    if (!parser.seen("DST" TERN_(VOLUMETRIC_EXTRUDER_LIMIT, "L")))
      return M200_report();

    const int8_t target_extruder = get_target_extruder_from_command();
    if (target_extruder < 0) return;

    bool vol_enable = volumetric.enabled,
         can_enable = true;

    if (parser.seenval('D')) {
      const float dval = parser.value_linear_units();
      if (dval) { // Set filament size for volumetric calculation
        planner.set_filament_size(target_extruder, dval);
        vol_enable = true;    // Dn = enable for compatibility
      }
      else
        can_enable = false;   // D0 = disable for compatibility
    }

    // Enable or disable with S1 / S0
    volumetric.enabled = can_enable && parser.boolval('S', vol_enable);

    #if ENABLED(VOLUMETRIC_EXTRUDER_LIMIT)
      if (parser.seenval('L')) {
        // Set volumetric limit (in mm^3/sec)
        const float lval = parser.value_float();
        if (WITHIN(lval, 0, VOLUMETRIC_EXTRUDER_LIMIT_MAX))
          planner.set_volumetric_extruder_limit(target_extruder, lval);
        else
          SERIAL_ECHOLNPGM(GCODE_ERR_MSG("L value out of range (0-" STRINGIFY(VOLUMETRIC_EXTRUDER_LIMIT_MAX) ")."));
      }
    #endif

    planner.calculate_volumetric_multipliers();
  }

  void GcodeSuite::M200_report(const bool forReplay/*=true*/) {
    TERN_(MARLIN_SMALL_BUILD, return);

    if (!forReplay) {
      report_heading(false, F(STR_FILAMENT_SETTINGS), false);
      if (!volumetric.enabled) SERIAL_ECHOPGM(" (Disabled):");
      SERIAL_EOL();
      report_echo_start(false);
    }

    #if EXTRUDERS == 1
    {
      SERIAL_ECHOPGM("  M200");
      volumetric.enabled.report('S');
      volumetric.filament_size.report(0, 'D');
      #if ENABLED(VOLUMETRIC_EXTRUDER_LIMIT)
        volumetric.extruder_limit.report(0, 'L');
      #endif
      SERIAL_EOL();
    }
    #else
      SERIAL_ECHOPGM("  M200");
      volumetric.enabled.report('S');
      SERIAL_EOL();
      EXTRUDER_LOOP() {
        report_echo_start(forReplay);
        SERIAL_ECHOPGM("  M200 T", e);
        volumetric.filament_size.report(e, 'D');
        #if ENABLED(VOLUMETRIC_EXTRUDER_LIMIT)
          volumetric.extruder_limit.report(e, 'L');
        #endif
        SERIAL_EOL();
      }
    #endif
  }

#endif // HAS_VOLUMETRIC_EXTRUSION

/**
 * M201: Set max acceleration in units/s^2 for print moves.
 *
 *  X<accel> : Max Acceleration for X
 *  Y<accel> : Max Acceleration for Y
 *  Z<accel> : Max Acceleration for Z
 *       ... : etc
 *  E<accel> : Max Acceleration for Extruder
 *  T<index> : Extruder index to set
 *
 * With XY_FREQUENCY_LIMIT:
 *  F<Hz>      : Frequency limit for XY...IJKUVW
 *  S<percent> : Speed factor percentage.
 */
void GcodeSuite::M201() {
  if (!parser.seen("T" STR_AXES_LOGICAL
    #ifdef XY_FREQUENCY_LIMIT
      "FS"
    #endif
  )) {
    return M201_report();
  }

  const int8_t target_extruder = get_target_extruder_from_command();
  if (target_extruder < 0) return;

  #ifdef XY_FREQUENCY_LIMIT
    if (parser.seenval('F')) planner.set_frequency_limit(parser.value_byte());
    if (parser.seenval('S')) planner.xy_freq_min_speed_factor = constrain(parser.value_float(), 1, 100) / 100;
  #endif

  const SettingArrayRef<PlannerMaxAccel> max_accel(planner.settings.max_acceleration_mm_per_s2);

  LOOP_LOGICAL_AXES(i) {
    const AxisEnum a = TERN(HAS_EXTRUDERS, (i == E_AXIS ? E_AXIS_N(target_extruder) : (AxisEnum)i), (AxisEnum)i);
    float v;
    if (max_accel.parse(a, AXIS_CHAR(i), v)) planner.set_max_acceleration(a, v);
  }
}

void GcodeSuite::M201_report(const bool forReplay/*=true*/) {
  TERN_(MARLIN_SMALL_BUILD, return);

  report_heading_etc(forReplay, F(STR_MAX_ACCELERATION));

  const SettingArrayRef<PlannerMaxAccel> max_accel(planner.settings.max_acceleration_mm_per_s2);

  bool eol = false;

  #if NUM_AXES
    eol = true;
    SERIAL_ECHOPGM("  M201");
    max_accel.report_axes(NUM_AXES);
  #endif

  #if HAS_EXTRUDERS && DISABLED(DISTINCT_E_FACTORS)
    eol = true;
    max_accel[E_AXIS].report('E');
  #endif

  #ifdef XY_FREQUENCY_LIMIT
    eol = true;
    SERIAL_ECHOPGM_P(PSTR(" F"), planner.xy_freq_limit_hz);
    SERIAL_ECHOPGM_P(PSTR(" S"), (planner.xy_freq_min_speed_factor * 100));
  #endif

  if (eol) SERIAL_EOL();

  #if ENABLED(DISTINCT_E_FACTORS)
    for (uint8_t i = 0; i < E_STEPPERS; ++i) {
      report_echo_start(forReplay);
      SERIAL_ECHOPGM("  M201 T", i);
      max_accel[E_AXIS_N(i)].report('E');
      SERIAL_EOL();
    }
  #endif
}

/**
 * M203: Set maximum feedrate that your machine can sustain (M203 X200 Y200 Z300 E10000) in units/sec
 *
 *       With multiple extruders use T to specify which one.
 */
void GcodeSuite::M203() {
  if (!parser.seen("T" STR_AXES_LOGICAL))
    return M203_report();

  const int8_t target_extruder = get_target_extruder_from_command();
  if (target_extruder < 0) return;

  const SettingArrayRef<PlannerMaxFeedrate> max_feedrate(planner.settings.max_feedrate_mm_s);

  LOOP_LOGICAL_AXES(i) {
    const AxisEnum a = TERN(HAS_EXTRUDERS, (i == E_AXIS ? E_AXIS_N(target_extruder) : (AxisEnum)i), (AxisEnum)i);
    float v;
    if (max_feedrate.parse(a, AXIS_CHAR(i), v)) planner.set_max_feedrate(a, v);
  }
}

void GcodeSuite::M203_report(const bool forReplay/*=true*/) {
  TERN_(MARLIN_SMALL_BUILD, return);

  report_heading_etc(forReplay, F(STR_MAX_FEEDRATES));

  const SettingArrayRef<PlannerMaxFeedrate> max_feedrate(planner.settings.max_feedrate_mm_s);

  bool eol = false;

  #if NUM_AXES
    eol = true;
    SERIAL_ECHOPGM("  M203");
    max_feedrate.report_axes(NUM_AXES);
  #endif

  #if HAS_EXTRUDERS && DISABLED(DISTINCT_E_FACTORS)
    eol = true;
    max_feedrate[E_AXIS].report('E');
  #endif

  if (eol) SERIAL_EOL();

  #if ENABLED(DISTINCT_E_FACTORS)
    for (uint8_t i = 0; i < E_STEPPERS; ++i) {
      report_echo_start(forReplay);
      SERIAL_ECHOPGM("  M203 T", i);
      max_feedrate[E_AXIS_N(i)].report('E');
      SERIAL_EOL();
    }
  #endif
}

/**
 * M204: Set Accelerations in units/sec^2 (M204 P1200 R3000 T3000)
 *
 *    P<accel> Printing moves
 *    R<accel> Retract only (no X, Y, Z) moves
 *    T<accel> Travel (non printing) moves
 */
void GcodeSuite::M204() {
  if (!parser.seen("PRST"))
    return M204_report();
  else {
    //planner.synchronize();
    // 'S' for legacy compatibility. Should NOT BE USED for new development
    const SettingElemRef<PlannerAcceleration> accel(planner.settings.acceleration);
    if (accel.parse('S')) planner.settings.travel_acceleration = planner.settings.acceleration;
    accel.parse('P');
    SettingElemRef<PlannerRetractAcceleration>(planner.settings.retract_acceleration).parse('R');
    SettingElemRef<PlannerTravelAcceleration>(planner.settings.travel_acceleration).parse('T');
  }
}

void GcodeSuite::M204_report(const bool forReplay/*=true*/) {
  TERN_(MARLIN_SMALL_BUILD, return);

  report_heading_etc(forReplay, F(STR_ACCELERATION_P_R_T));
  SERIAL_ECHOPGM("  M204");
  SettingElemRef<PlannerAcceleration>(planner.settings.acceleration).report('P');
  SettingElemRef<PlannerRetractAcceleration>(planner.settings.retract_acceleration).report('R');
  SettingElemRef<PlannerTravelAcceleration>(planner.settings.travel_acceleration).report('T');
  SERIAL_EOL();
}

#if AXIS_COLLISION('B')
  #define M205_MIN_SEG_TIME_PARAM 'D'
  #define M205_MIN_SEG_TIME_STR "D"
  #warning "Use 'M205 D' for Minimum Segment Time."
#else
  #define M205_MIN_SEG_TIME_PARAM 'B'
  #define M205_MIN_SEG_TIME_STR "B"
#endif

/**
 * M205: Set Advanced Settings
 *
 *    B<µs>          : Min Segment Time
 *    S<units/s>     : Min Feed Rate
 *    T<units/s>     : Min Travel Feed Rate
 *
 * With CLASSIC_JERK:
 *    X<units/sec^2> : Max X Jerk
 *    Y<units/sec^2> : Max Y Jerk
 *    Z<units/sec^2> : Max Z Jerk
 *               ... : etc
 *    E<units/sec^2> : Max E Jerk
 *
 * Without CLASSIC_JERK:
 *    J(mm)          : Junction Deviation
 */
void GcodeSuite::M205() {
  if (!parser.seen_any()) return M205_report();

  //planner.synchronize();
  SettingRef<PlannerMinSegmentTime>(planner.settings.min_segment_time_us).parse(M205_MIN_SEG_TIME_PARAM);
  SettingElemRef<PlannerMinFeedrate>(planner.settings.min_feedrate_mm_s).parse('S');
  SettingElemRef<PlannerMinTravelFeedrate>(planner.settings.min_travel_feedrate_mm_s).parse('T');
  #if HAS_JUNCTION_DEVIATION
    if (parser.seenval('J')) {
      typedef SettingRef<JunctionDeviation> ref_t;
      const float junc_dev = parser.value_linear_units();
      if (ref_t::in_range(junc_dev)) {
        planner.junction_deviation_mm = junc_dev;
        TERN_(HAS_LINEAR_E_JERK, planner.recalculate_max_e_jerk());
      }
      else
      {
        static_assert(ref_t::vmin() == 0.001f && ref_t::vmax() == 0.3f, "Update the M205 J range in this message.");
        SERIAL_ERROR_MSG("?J out of range (0.001 to 0.3)");
      }
    }
  #endif
  #if ENABLED(CLASSIC_JERK)
    bool seenZ = false;
    const SettingArrayRef<PlannerMaxJerk> max_jerk(planner.max_jerk.pos);
    LOOP_LOGICAL_AXES(i) {
      float v;
      if (max_jerk.parse(i, AXIS_CHAR(i), v)) {
        planner.set_max_jerk((AxisEnum)i, v);
        TERN_(HAS_Z_AXIS, if (i == Z_AXIS) seenZ = true);
      }
    }
    #if HAS_MESH && DISABLED(LIMITED_JERK_EDITING)
      if (seenZ && planner.max_jerk.z <= 0.1f)
        SERIAL_ECHOLNPGM("WARNING! Low Z Jerk may lead to unwanted pauses.");
    #endif
  #endif // CLASSIC_JERK
}

void GcodeSuite::M205_report(const bool forReplay/*=true*/) {
  TERN_(MARLIN_SMALL_BUILD, return);

  report_heading_etc(forReplay, F(
    "Advanced (" M205_MIN_SEG_TIME_STR "<min_segment_time_us> S<min_feedrate> T<min_travel_feedrate>"
    TERN_(HAS_JUNCTION_DEVIATION, " J<junc_dev>")
    #if ENABLED(CLASSIC_JERK)
      NUM_AXIS_GANG(
        " X<max_jerk>", " Y<max_jerk>", " Z<max_jerk>",
        " " STR_I "<max_jerk>", " " STR_J "<max_jerk>", " " STR_K "<max_jerk>",
        " " STR_U "<max_jerk>", " " STR_V "<max_jerk>", " " STR_W "<max_jerk>"
      )
    #endif
    TERN_(HAS_CLASSIC_E_JERK, " E<max_jerk>")
    ")"
  ));
  SERIAL_ECHOPGM("  M205");
  SettingRef<PlannerMinSegmentTime>(planner.settings.min_segment_time_us).report(M205_MIN_SEG_TIME_PARAM);
  SettingElemRef<PlannerMinFeedrate>(planner.settings.min_feedrate_mm_s).report('S');
  SettingElemRef<PlannerMinTravelFeedrate>(planner.settings.min_travel_feedrate_mm_s).report('T');
  #if HAS_JUNCTION_DEVIATION
    SettingGcode::report('J', planner.junction_deviation_mm, JunctionDeviation::units()); // No descriptor needed
  #endif
  #if ENABLED(CLASSIC_JERK)
    const SettingArrayRef<PlannerMaxJerk> max_jerk(planner.max_jerk.pos);
    max_jerk.report_axes(NUM_AXES);
    #if HAS_CLASSIC_E_JERK
      max_jerk[E_AXIS].report('E');
    #endif
  #endif
  SERIAL_EOL();
}
