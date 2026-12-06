/**
 * Marlin 3D Printer Firmware
 * Copyright (c) 2025 MarlinFirmware [https://github.com/MarlinFirmware/Marlin]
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
#include "../../../inc/MarlinConfigPre.h"

#if ENABLED(FT_MOTION)

#include "../../gcode.h"
#include "../../../module/settings/setting_gcode.h"
#include "../../../module/ft_motion.h"
#include "../../../module/stepper.h"
#include "../../../module/planner.h"
#include "../../../lcd/marlinui.h"

void say_ftm_settings() {
  #if ANY(FTM_POLYS, FTM_SMOOTHING, FTM_CONSTANT_JOLT)
    const ft_config_t &c = ftMotion.cfg;
  #endif

  #if HAS_FTM_TRAJECTORY_SELECTION
    SERIAL_ECHOLN(F("  Trajectory: "), ftMotion.getTrajectoryName(), C('('), (uint8_t)ftMotion.getTrajectoryType(), C(')'));
    #if ENABLED(FTM_POLYS)
      if (ftMotion.getTrajectoryType() == TrajectoryType::POLY6)
        SERIAL_ECHOLNPGM("  Poly6 Overshoot: ", p_float_t(c.poly6_acceleration_overshoot, 3));
    #endif
    #if ENABLED(FTM_CONSTANT_JOLT)
      if (ftMotion.getTrajectoryType() == TrajectoryType::CONSTANT_JOLT)
        SERIAL_ECHOLNPGM("  Jolt: ", p_float_t(c.jolt / 1000.0f, 1), " m/s^3");
    #endif
  #endif

  #if ENABLED(FTM_SMOOTHING)
    #define _SMOO_REPORT(A) SERIAL_ECHOLN(F("  "), C(IAXIS_CHAR(_AXIS(A))), F(" smoothing time: "), p_float_t(c.smoothingTime.A, 3), C('s'));
    CARTES_MAP(_SMOO_REPORT);
  #endif
}

void GcodeSuite::M494_report(const bool forReplay/*=true*/) {
  TERN_(MARLIN_SMALL_BUILD, return);

  report_heading_etc(forReplay, F("FT Motion"));
  SERIAL_ECHOPGM("  M494 T", (uint8_t)ftMotion.getTrajectoryType());

  #if ANY(FTM_POLYS, FTM_SMOOTHING, FTM_CONSTANT_JOLT)
    ft_config_t &c = ftMotion.cfg;
  #endif

  #if ENABLED(FTM_SMOOTHING)
    #define _SMOO_REPORT_AXIS(A) SettingRef<FtmSmoothing>(c.smoothingTime.A).report(IAXIS_CHAR(_AXIS(A)));
    CARTES_MAP(_SMOO_REPORT_AXIS);
  #endif

  #if ENABLED(FTM_POLYS)
    if (ftMotion.getTrajectoryType() == TrajectoryType::POLY6)
      SettingRef<FtmPoly6Overshoot>(c.poly6_acceleration_overshoot).report('O');
  #endif

  #if ENABLED(FTM_CONSTANT_JOLT)
    if (ftMotion.getTrajectoryType() == TrajectoryType::CONSTANT_JOLT)
      SERIAL_ECHOPGM(" J", c.jolt / 1000.0f);
  #endif

  SERIAL_EOL();
}

/**
 * M494: Set Fixed-time Motion Control parameters
 *
 * Parameters:
 *    T<type> Set trajectory generator type (0=TRAPEZOIDAL, 1=POLY5, 2=POLY6, 3=CONSTANT_JOLT)
 *    O<overshoot> Set acceleration overshoot for POLY6 (1.25-1.875)
 *    J<jolt> Set maximum jolt for CONSTANT_JOLT (m/s³, positive)
 *    X<time> Set smoothing time for the X axis
 *    Y<time> Set smoothing time for the Y axis
 *    Z<time> Set smoothing time for the Z axis
 *    E<time> Set smoothing time for the E axis
 */
void GcodeSuite::M494() {
  bool report = !parser.seen_any();

  #if HAS_FTM_TRAJECTORY_SELECTION

    // Parse trajectory type parameter.
    if (parser.seenval('T')) {
      if (ftMotion.updateTrajectoryType(TrajectoryType(parser.value_int())))
        report = true;
      else
        SERIAL_ECHOLN(F("?Invalid (T)rajectory type value. (0=TRAPEZOIDAL"
          TERN_(FTM_POLYS, ", 1=POLY5, 2=POLY6")
          TERN_(FTM_CONSTANT_JOLT, ", 3=CONSTANT_JOLT")
          ")"));
    }

  #endif // HAS_FTM_TRAJECTORY_SELECTION

  #if ENABLED(FTM_POLYS)

    // Parse overshoot parameter.
    if (parser.seenval('O')) {
      const float val = parser.value_float();
      if (SettingRef<FtmPoly6Overshoot>::in_range(val)) {
        ftMotion.cfg.poly6_acceleration_overshoot = val;
        report = true;
      }
      else
        SERIAL_ECHOLN(F("?Invalid "), F("(O)vershoot value. Range "), p_float_t(FtmPoly6Overshoot::vmin(), 2), C('-'), p_float_t(FtmPoly6Overshoot::vmax(), 3));
    }

  #endif // FTM_POLYS

  #if ENABLED(FTM_CONSTANT_JOLT)

    // Parse jolt parameter (user provides m/s³, stored internally as mm/s³).
    if (parser.seenval('J')) {
      ftMotion.cfg.set_jolt(parser.value_float() * 1000.0f);
      report = true;
    }

  #endif // FTM_CONSTANT_JOLT

  #if ENABLED(FTM_SMOOTHING)

    auto smooth_set = [](AxisEnum axis, char axis_name) {
      if (parser.seenval(IAXIS_CHAR(axis))) {
        if (ftMotion.set_smoothing_time(axis, parser.value_float()))
          return true;
        else
          SERIAL_ECHOLNPGM("?Invalid ", C(axis_name), " smoothing time (", C(IAXIS_CHAR(axis)), ") value.");
      }
      return false;
    };

    #define SMOOTH_SET(A,N) report |= smooth_set(_AXIS(A), N);
    CARTES_GANG(
      SMOOTH_SET(X, STEPPER_A_NAME), SMOOTH_SET(Y, STEPPER_B_NAME),
      SMOOTH_SET(Z, STEPPER_C_NAME), SMOOTH_SET(E, 'E')
    );

  #endif // FTM_SMOOTHING

  if (report) {
    ui.refresh();
    say_ftm_settings();
  }
}

#endif // FT_MOTION
