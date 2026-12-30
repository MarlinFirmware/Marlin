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

#include "../../inc/MarlinConfig.h"

#if ENABLED(G38_PROBE_TARGET)

#include "../gcode.h"

#include "../../module/endstops.h"
#include "../../module/motion.h"
#include "../../module/planner.h"
#include "../../module/probe.h"

#if ENABLED(BD_PRESSURE_PROBE)
  #include "../../feature/bd_pressure.h"
#endif

probe_target_t G38_move{0};

inline void G38_single_probe(const uint8_t move_value) {
  endstops.enable(true);
  G38_move.type = move_value;
  motion.prepare_line_to_destination();
  planner.synchronize();
  G38_move.type = 0;
  endstops.hit_on_purpose();
  motion.set_current_from_steppers_for_axis(ALL_AXES_ENUM);
  motion.sync_plan_position();
}

/**
 * Handle G38.N where N is the sub-code for the type of probe:
 *  2 - Probe toward workpiece, stop on contact, signal error if failure
 *  3 - Probe toward workpiece, stop on contact
 *  4 - Probe away from workpiece, stop on contact break, signal error if failure
 *  5 - Probe away from workpiece, stop on contact break
 */
FORCE_INLINE bool G38_run_probe() {

  bool G38_pass_fail = false;

  #if MULTIPLE_PROBING > 1
    // Get direction of move and retract
    xyz_float_t retract_mm;
    LOOP_NUM_AXES(i) {
      const float dist = motion.destination[i] - motion.position[i];
      retract_mm[i] = ABS(dist) < G38_MINIMUM_MOVE ? 0 : motion.home_bump_mm((AxisEnum)i) * (dist > 0 ? -1 : 1);
    }
  #endif

  planner.synchronize(); // Wait until the machine is idle

  // The bd_pressure module has to be in probe mode, and tared, to signal contact
  TERN_(BD_PRESSURE_PROBE, if (!bdp.probe_prep()) return false);

  // Move flag value
  #if ENABLED(G38_PROBE_AWAY)
    const uint8_t move_value = parser.subcode;
  #else
    constexpr uint8_t move_value = 1;
  #endif

  G38_move.triggered = false;

  // Move until destination reached or target hit
  G38_single_probe(move_value);

  if (G38_move.triggered) {

    G38_pass_fail = true;

    #if MULTIPLE_PROBING > 1
      // Move away by the retract distance
      motion.destination = motion.position + retract_mm;
      endstops.enable(false);
      motion.prepare_line_to_destination();
      planner.synchronize();

      REMEMBER(fr, motion.feedrate_mm_s, motion.feedrate_mm_s * 0.25);

      // Bump the target more slowly
      motion.destination -= retract_mm * 2;

      G38_single_probe(move_value);
    #endif
  }

  endstops.not_homing();
  return G38_pass_fail;
}

/**
 * G38 Probe Target
 *
 *  G38.2 - Probe toward workpiece, stop on contact, signal error if failure
 *  G38.3 - Probe toward workpiece, stop on contact
 *
 * With G38_PROBE_AWAY:
 *
 *  G38.4 - Probe away from workpiece, stop on contact break, signal error if failure
 *  G38.5 - Probe away from workpiece, stop on contact break
 */
void GcodeSuite::G38(const int8_t subcode) {

  // Get X Y Z E F
  get_destination_from_command();

  motion.remember_feedrate_scaling_off();

  const bool error_on_fail = TERN(G38_PROBE_AWAY, !TEST(subcode, 0), subcode == 2);

  // If any axis has enough movement, do the move
  LOOP_NUM_AXES(i)
    if (ABS(motion.destination[i] - motion.position[i]) >= G38_MINIMUM_MOVE) {
      if (!parser.seenval('F')) motion.feedrate_mm_s = motion.homing_feedrate((AxisEnum)i);
      // If G38.2 fails throw an error
      if (!G38_run_probe() && error_on_fail) SERIAL_ERROR_MSG("Failed to reach target");
      break;
    }

  motion.restore_feedrate_and_scaling();
}

#endif // G38_PROBE_TARGET
