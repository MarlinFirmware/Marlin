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
 * rotary_delta.h - Rotary Delta ("delta robot") functions
 */

#include "../core/types.h"
#include "../core/macros.h"

/**
 * Rotary Delta geometry, set by M665 and saved to EEPROM.
 *
 * Three motors on a fixed base turn three upper arms. Each upper arm
 * carries a pair of parallel rods (the lower arm) down to the effector.
 *
 * The arms are spaced like the towers of a linear delta:
 * A at 210 degrees, B at 330 degrees, and C at 90 degrees.
 *
 * Arm angles are in degrees from horizontal. Positive is up, so a
 * positive motor move raises the effector, and the arms home upward.
 */
typedef struct {
  float height,             // (mm) Arm pivot plane above the bed, less the nozzle's distance below the effector joints. M665 H
        base_radius,        // (mm) Bed center axis to the arm pivots. M665 R
        effector_radius,    // (mm) Effector center to its rod joints. M665 E
        upper_arm,          // (mm) Arm pivot to the rod joints at the elbow. M665 U
        lower_arm,          // (mm) Rod length, elbow joint to effector joint. M665 L
        home_angle;         // (deg) Arm angle at the endstops. M665 T
  abc_float_t angle_trim;   // (deg) Added to the home angle of each arm. M665 A B C
} rotary_delta_t;

extern rotary_delta_t rotary_delta;
extern float segments_per_second;

/**
 * Recalculate factors used for the kinematics whenever
 * settings have been changed (e.g., by M665).
 */
void recalc_rotary_delta_settings();

// Return true if a geometry is safe to apply
bool rotary_delta_is_valid(const rotary_delta_t &geom);

/**
 * Rotary Delta Inverse Kinematics
 *
 * Calculate the arm angles for a given machine position,
 * storing the result in the motion.delta[] array.
 * Angles are limited to ROTARY_DELTA_MIN_ANGLE and the endstops.
 * An arm with no solution for the position keeps its last angle.
 */
void inverse_kinematics(const xyz_pos_t &raw);

/**
 * Return true if all three arms can reach the given machine position
 * with angles from ROTARY_DELTA_MIN_ANGLE up to the endstops.
 */
bool rotary_delta_can_reach(const xyz_pos_t &raw);

/**
 * Rotary Delta Forward Kinematics
 *
 * The effector is where three spheres meet, each with the radius of a
 * lower arm and centered on an elbow (moved inward by the effector radius).
 * The result is stored in the motion.cartes[] array.
 */
void forward_kinematics(const float a, const float b, const float c);

FORCE_INLINE void forward_kinematics(const abc_float_t &point) {
  forward_kinematics(point.a, point.b, point.c);
}

// The effector position with all arms at the endstops
xyz_pos_t rotary_delta_home_position();

void home_rotary_delta();
void rotary_delta_report_positions();
