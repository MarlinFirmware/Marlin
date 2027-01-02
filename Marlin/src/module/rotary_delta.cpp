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

/**
 * rotary_delta.cpp - Rotary Delta ("delta robot") kinematics
 */

#include "../inc/MarlinConfig.h"

#if ENABLED(ROTARY_DELTA)

#include "rotary_delta.h"
#include "motion.h"
#include "planner.h"
#include "endstops.h"

#if ENABLED(SENSORLESS_HOMING)
  #include "../feature/tmc_util.h"
  #include "stepper/indirection.h"
#endif

#define DEBUG_OUT ENABLED(DEBUG_LEVELING_FEATURE)
#include "../core/debug_out.h"

// Initialized by settings.load
float segments_per_second;
rotary_delta_t rotary_delta;

// Unit vectors from the bed center toward arms A (210°), B (330°), and C (90°)
static constexpr float arm_cos[3] = { -0.8660254f, 0.8660254f, 0.0f },
                       arm_sin[3] = { -0.5f, -0.5f, 1.0f };

static float arm_offset,      // Arm pivot radius less the effector joint radius
             upper_arm_2,     // Upper arm length squared
             lower_arm_2;     // Lower arm length squared

static abc_float_t last_angle;  // The last angles from inverse kinematics

static void update_factors() {
  arm_offset  = rotary_delta.base_radius - rotary_delta.effector_radius;
  upper_arm_2 = sq(rotary_delta.upper_arm);
  lower_arm_2 = sq(rotary_delta.lower_arm);
}

void recalc_rotary_delta_settings() {
  update_factors();
  LOOP_ABC(arm) last_angle[arm] = rotary_delta.home_angle + rotary_delta.angle_trim[arm];
  motion.update_software_endstops(Z_AXIS);
  motion.set_all_unhomed();
}

static bool arm_angle(const xyz_pos_t &raw, const uint8_t arm, float &angle);

/**
 * Check a geometry before it's applied. The arm lengths must be positive, the
 * home angles usable, and the arms able to reach home and the bed center.
 */
bool rotary_delta_is_valid(const rotary_delta_t &geom) {
  // The negated tests also catch NaN
  if (!(geom.upper_arm > 0 && geom.lower_arm > 0 && geom.base_radius > 0 && geom.effector_radius >= 0)) return false;
  abc_float_t home;
  LOOP_ABC(arm) {
    home[arm] = geom.home_angle + geom.angle_trim[arm];
    if (!(home[arm] > float(ROTARY_DELTA_MIN_ANGLE) && home[arm] < 90.0f)) return false;
  }

  // Try the new geometry, then put the current one back
  const rotary_delta_t old_geom = rotary_delta;
  rotary_delta = geom;
  update_factors();
  forward_kinematics(home);
  const xyz_pos_t home_pos = motion.cartes;
  bool valid = home_pos.z > 0;
  LOOP_ABC(arm) {
    float angle;
    valid &= arm_angle(home_pos, arm, angle) && ABS(angle - home[arm]) < 0.1f;
  }
  valid &= rotary_delta_can_reach(xyz_pos_t({ 0, 0, 0 }));
  rotary_delta = old_geom;
  update_factors();
  return valid;
}

/**
 * Get the angle of one arm for a machine position.
 * Return false if the arm can't reach the position.
 *
 * Seen in the arm's vertical plane the pivot is at the origin, the elbow is
 * on a circle of the upper arm's length, and the effector joint is at (a, b).
 * The rod reaches from the elbow to the effector joint, shortened in this
 * plane by the joint's sideways distance (t) from the plane.
 */
static bool arm_angle(const xyz_pos_t &raw, const uint8_t arm, float &angle) {
  const float a = raw.x * arm_cos[arm] + raw.y * arm_sin[arm] - arm_offset,
              b = raw.z - rotary_delta.height,
              t = raw.y * arm_cos[arm] - raw.x * arm_sin[arm],
              rod_2 = lower_arm_2 - sq(t),
              dist_2 = HYPOT2(a, b);

  if (rod_2 <= 0 || dist_2 <= 0) return false;

  // Cosine of the angle between the upper arm and the line from pivot to effector joint
  const float c = (upper_arm_2 + dist_2 - rod_2) / (2.0f * rotary_delta.upper_arm * SQRT(dist_2));
  if (ABS(c) > 1.0f) return false;

  // Take the solution with the elbow outside that line
  angle = DEGREES(ATAN2(b, a) + ACOS(c));
  return true;
}

void inverse_kinematics(const xyz_pos_t &raw) {
  // Only move destinations are checked for reach, so also keep arcs, curves,
  // and the middle of straight lines from driving an arm past its limits
  LOOP_ABC(arm) {
    float angle;
    if (arm_angle(raw, arm, angle))
      last_angle[arm] = constrain(angle, float(ROTARY_DELTA_MIN_ANGLE), rotary_delta.home_angle + rotary_delta.angle_trim[arm]);
  }
  motion.delta.set(last_angle.a, last_angle.b, last_angle.c);
}

bool rotary_delta_can_reach(const xyz_pos_t &raw) {
  LOOP_ABC(arm) {
    float angle;
    if (!arm_angle(raw, arm, angle)) return false;
    if (angle < float(ROTARY_DELTA_MIN_ANGLE) - 0.01f) return false;
    if (angle > rotary_delta.home_angle + rotary_delta.angle_trim[arm] + 0.01f) return false;
  }
  return true;
}

void forward_kinematics(const float a, const float b, const float c) {
  // Elbow positions, moved inward by the effector radius
  const float angle[3] = { a, b, c };
  float p[3][3];
  LOOP_ABC(arm) {
    const float rad = RADIANS(angle[arm]),
                r = arm_offset + rotary_delta.upper_arm * cos(rad);
    p[arm][0] = r * arm_cos[arm];
    p[arm][1] = r * arm_sin[arm];
    p[arm][2] = rotary_delta.height + rotary_delta.upper_arm * sin(rad);
  }

  // Trilateration, as in delta.cpp. All three spheres have the same radius.
  // See https://en.wikipedia.org/wiki/Trilateration

  // Unit vector ex from elbow A to elbow B
  float ex[3] = { p[1][0] - p[0][0], p[1][1] - p[0][1], p[1][2] - p[0][2] };
  const float d = SQRT(sq(ex[0]) + sq(ex[1]) + sq(ex[2])), inv_d = RECIPROCAL(d);
  ex[0] *= inv_d; ex[1] *= inv_d; ex[2] *= inv_d;

  // Vector from elbow A to elbow C, and its component along ex
  const float p13[3] = { p[2][0] - p[0][0], p[2][1] - p[0][1], p[2][2] - p[0][2] },
              i = ex[0] * p13[0] + ex[1] * p13[1] + ex[2] * p13[2];

  // Unit vector ey, at right angles to ex in the plane of the elbows
  float ey[3] = { p13[0] - i * ex[0], p13[1] - i * ex[1], p13[2] - i * ex[2] };
  const float j = SQRT(sq(ey[0]) + sq(ey[1]) + sq(ey[2])), inv_j = RECIPROCAL(j);
  ey[0] *= inv_j; ey[1] *= inv_j; ey[2] *= inv_j;

  // Unit vector ez is the cross product. It points up.
  const float ez[3] = {
    ex[1] * ey[2] - ex[2] * ey[1],
    ex[2] * ey[0] - ex[0] * ey[2],
    ex[0] * ey[1] - ex[1] * ey[0]
  };

  // The effector in the new coordinates, below the plane of the elbows
  const float Xnew = d * 0.5f,
              Ynew = ((sq(i) + sq(j)) * 0.5f - i * Xnew) * inv_j,
              Z2 = lower_arm_2 - HYPOT2(Xnew, Ynew),
              Znew = Z2 > 0 ? SQRT(Z2) : 0;

  motion.cartes.set(p[0][0] + ex[0] * Xnew + ey[0] * Ynew - ez[0] * Znew,
                    p[0][1] + ex[1] * Xnew + ey[1] * Ynew - ez[1] * Znew,
                    p[0][2] + ex[2] * Xnew + ey[2] * Ynew - ez[2] * Znew);
}

xyz_pos_t rotary_delta_home_position() {
  forward_kinematics(
    rotary_delta.home_angle + rotary_delta.angle_trim.a,
    rotary_delta.home_angle + rotary_delta.angle_trim.b,
    rotary_delta.home_angle + rotary_delta.angle_trim.c
  );
  return motion.cartes;
}

/**
 * Raise all arms together until one reaches its endstop,
 * then home each arm on its own.
 */
void home_rotary_delta() {
  DEBUG_SECTION(log_home_rdelta, "home_rotary_delta", DEBUGGING(LEVELING));

  // Disable stealthChop if used. Enable diag1 pin on driver.
  #if ENABLED(SENSORLESS_HOMING)
    TERN_(X_SENSORLESS, sensorless_t stealth_states_x = motion.sensorless_axis_homing_start(X_AXIS));
    TERN_(Y_SENSORLESS, sensorless_t stealth_states_y = motion.sensorless_axis_homing_start(Y_AXIS));
    TERN_(Z_SENSORLESS, sensorless_t stealth_states_z = motion.sensorless_axis_homing_start(Z_AXIS));
    #if SENSORLESS_STALLGUARD_DELAY
      safe_delay(SENSORLESS_STALLGUARD_DELAY); // Short delay needed to settle
    #endif
  #endif

  {
    // Use the homing current and Hybrid Threshold for this move only
    TERN_(HAS_HOMING_CURRENT, const TemporaryHomingCurrent temp_current(Z_AXIS));
    TERN_(HOMING_HYBRID_THRESHOLD, const TemporaryHomingHybridThreshold temp_hybrid_thrs(Z_AXIS));

    // The arm angles are unknown, so turn the motors directly.
    // With the same move on all arms the effector rises without tilting the rods far apart.
    abce_pos_t target = planner.get_axis_positions_mm();
    target.a = target.b = target.c = 0;
    planner.set_machine_position_mm(target);

    #if HAS_DIST_MM_ARG
      const xyze_float_t cart_dist_mm{0};
    #endif
    target.a = target.b = target.c = 1.5f * (rotary_delta.home_angle - float(ROTARY_DELTA_MIN_ANGLE));
    planner.buffer_segment(target OPTARG(HAS_DIST_MM_ARG, cart_dist_mm), motion.homing_feedrate(Z_AXIS), motion.extruder);
    planner.synchronize();
  } // Restore homing current and Hybrid Threshold

  // Re-enable stealthChop if used. Disable diag1 pin on driver.
  #if ENABLED(SENSORLESS_HOMING) && DISABLED(ENDSTOPS_ALWAYS_ON_DEFAULT)
    TERN_(X_SENSORLESS, motion.sensorless_axis_homing_end(X_AXIS, stealth_states_x));
    TERN_(Y_SENSORLESS, motion.sensorless_axis_homing_end(Y_AXIS, stealth_states_y));
    TERN_(Z_SENSORLESS, motion.sensorless_axis_homing_end(Z_AXIS, stealth_states_z));
    #if SENSORLESS_STALLGUARD_DELAY
      safe_delay(SENSORLESS_STALLGUARD_DELAY); // Short delay needed to settle
    #endif
  #endif

  endstops.validate_homing_move();

  // At least one arm has reached its endstop.
  // Now re-home each arm separately.
  motion.homeaxis(A_AXIS);
  motion.homeaxis(B_AXIS);
  motion.homeaxis(C_AXIS);

  // Set the position from the arm angles at the endstops.
  // Do this here all at once, because XYZ isn't ABC.
  LOOP_ABC(i) motion.set_axis_is_at_home((AxisEnum)i);

  motion.sync_plan_position();
}

void rotary_delta_report_positions() {
  SERIAL_ECHOLNPGM("Rotary Delta A:", planner.get_axis_position_degrees(A_AXIS),
                               " B:", planner.get_axis_position_degrees(B_AXIS),
                               " C:", planner.get_axis_position_degrees(C_AXIS));
}

#endif // ROTARY_DELTA
