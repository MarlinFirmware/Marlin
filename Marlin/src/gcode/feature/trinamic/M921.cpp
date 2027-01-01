/**
 * Marlin 3D Printer Firmware
 * Copyright (c) 2027 MarlinFirmware [https://github.com/MarlinFirmware/Marlin]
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

#if ENABLED(STALLGUARD_TUNING)

#include "../../../feature/stallguard/stallguard_tuning.h"
#include "../../gcode.h"
#include "../../queue.h"
#include "../../../MarlinCore.h"

static void say_stallguard_tuning() {
  SERIAL_ECHO_START();
  SERIAL_ECHOLNPGM("M921 StallGuard Tuning");
  #if CORE_IS_XY || (X_SENSORLESS && Y_SENSORLESS)
    SERIAL_ECHOLNPGM("Tune: M921 [X|Y]");
  #elif (X_SENSORLESS && !Y_SENSORLESS)
    SERIAL_ECHOLNPGM("Tune: M921 X");
  #else
    SERIAL_ECHOLNPGM("Tune: M921 Y");
  #endif
  #if HAS_STANDARD_MOTION
    SERIAL_ECHOLNPGM("Save STD values : M921 S1");
  #endif
  #if ENABLED(FT_MOTION)
    SERIAL_ECHOLNPGM("Save FTM values : M921 S0");
  #endif
}

// Apply tuned values to the axis that was tuned, then save them
static void sg_tuning_save(const int16_t threshold) {
  const AxisEnum axis = stallguard_tuner.tunedAxis();

  #if ENABLED(EDITABLE_HOMING_CURRENT)
    // Home with the current used for tuning. CoreXY homes with both motors.
    const uint16_t mA = stallguard_tuner.tuningCurrent();
    #if X_SENSORLESS
      if (TERN0(CORE_IS_XY, true) || axis == X_AXIS) {
        homing_current_mA.X = mA;
        TERN_(X2_HAS_HOME_CURRENT, homing_current_mA.X2 = mA);
      }
    #endif
    #if Y_SENSORLESS
      if (TERN0(CORE_IS_XY, true) || axis == Y_AXIS) {
        homing_current_mA.Y = mA;
        TERN_(Y2_HAS_HOME_CURRENT, homing_current_mA.Y2 = mA);
      }
    #endif
  #endif // EDITABLE_HOMING_CURRENT

  #if X_SENSORLESS
    if (axis == X_AXIS) {
      stepperX.homing_threshold(threshold);
      TERN_(X2_SENSORLESS, stepperX2.homing_threshold(threshold));
    }
  #endif
  #if Y_SENSORLESS
    if (axis == Y_AXIS) {
      stepperY.homing_threshold(threshold);
      TERN_(Y2_SENSORLESS, stepperY2.homing_threshold(threshold));
    }
  #endif

  queue.inject(F("M500"));
}

/**
 * M921: Launch StallGuard2 or StallGuard4 autotuning for X or Y axis depending on the TMC driver type.
 * For cartesian and coreXY machines
 * For axes with 2 TMC stepper drivers, both must use the same StallGuard version. The TMC2240 counts as StallGuard4.
 * If both FT_MOTION and standard motion are enabled, tuning is done for the 2 motion systems.
 *
 * Park the axis near its home end first. It moves away and back by the distance it covers
 * in one second at the homing feedrate. The axis is left unhomed.
 *
 * Parameters:
 *   X       - Autotune X axis stepper(s)
 *   Y       - Autotune Y axis stepper(s)
 *   S<bool> - Save tuned SGT values, 0 FTM values, 1 STD values and homing current (EDITABLE_HOMING_CURRENT must be enabled) to EEPROM.
 */

void GcodeSuite::M921() {

  const bool seen_x = parser.seen_test('X'), seen_y = parser.seen_test('Y');
  if (seen_x || seen_y) {
    const AxisEnum axis = seen_x ? X_AXIS : Y_AXIS;
    if (marlin.printingIsActive())
      SERIAL_ECHOLNPGM("?Not while printing");
    else if ((axis == X_AXIS && ENABLED(X_SENSORLESS)) || (axis == Y_AXIS && ENABLED(Y_SENSORLESS)))
      stallguard_tuner.tune_axis(axis);
    else {
      SERIAL_ECHOLN((axis ? "Y" : "X"), " Axis is not sensorless");
      say_stallguard_tuning();
    }
  }
  else if (parser.seen('S')) {
    // Get motion system
    const bool m_system = parser.value_bool();
    if (!stallguard_tuner.hasResults())
      SERIAL_ECHOLNPGM("?Tuning must be done before saving");
    else if (m_system) {
      #if HAS_STANDARD_MOTION
        if (stallguard_tuner.sg_stdSuccess())
          sg_tuning_save(stallguard_tuner.get_std_threshold());
        else
          SERIAL_ECHOLNPGM("?Std Motion tuning failed");
      #else
        SERIAL_ECHOLNPGM("?Save with M921 S0");
      #endif
    }
    else {
      #if ENABLED(FT_MOTION)
        if (stallguard_tuner.sg_ftmSuccess())
          sg_tuning_save(stallguard_tuner.get_ftm_threshold());
        else
          SERIAL_ECHOLNPGM("?FTM tuning failed");
      #else
        SERIAL_ECHOLNPGM("?Save with M921 S1");
      #endif
    }
  }
  else
    say_stallguard_tuning();
}

#endif // STALLGUARD_TUNING
