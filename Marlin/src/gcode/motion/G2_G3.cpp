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

#if ENABLED(ARC_SUPPORT)

#include "../gcode.h"
#include "../../module/motion.h"
#include "../../module/planner.h"
#include "../../module/temperature.h"

#if ENABLED(CANCEL_OBJECTS)
  #include "../../feature/cancel_object.h"
#endif

#if N_ARC_CORRECTION < 1
  #undef N_ARC_CORRECTION
  #define N_ARC_CORRECTION 1
#endif
#ifndef MIN_CIRCLE_SEGMENTS
  #define MIN_CIRCLE_SEGMENTS 72  // 5° per segment
#endif
#if !defined(MAX_ARC_SEGMENT_MM) && defined(MIN_ARC_SEGMENT_MM)
  #define MAX_ARC_SEGMENT_MM MIN_ARC_SEGMENT_MM
#elif !defined(MIN_ARC_SEGMENT_MM) && defined(MAX_ARC_SEGMENT_MM)
  #define MIN_ARC_SEGMENT_MM MAX_ARC_SEGMENT_MM
#endif

#define ARC_LIJKUVW_CODE(L,I,J,K,U,V,W)    CODE_N(SUB2(NUM_AXES),L,I,J,K,U,V,W)
#define ARC_LIJKUVWE_CODE(L,I,J,K,U,V,W,E) ARC_LIJKUVW_CODE(L,I,J,K,U,V,W); CODE_ITEM_E(E)

/**
 * Plan an arc in 2 dimensions, with linear motion in the other axes.
 * The arc is traced with many small linear segments according to the configuration.
 */
void plan_arc(
  const xyze_pos_t &cart,   // Destination position
  const ab_float_t &offset, // Center of rotation relative to motion.position
  const bool clockwise,     // Clockwise?
  const uint8_t circles     // Take the scenic route
) {
  #if ENABLED(CNC_WORKSPACE_PLANES)
    AxisEnum axis_p, axis_q, axis_l;
    switch (gcode.workspace_plane) {
      default:
      case GcodeSuite::PLANE_XY: axis_p = X_AXIS; axis_q = Y_AXIS; axis_l = Z_AXIS; break;
      case GcodeSuite::PLANE_YZ: axis_p = Y_AXIS; axis_q = Z_AXIS; axis_l = X_AXIS; break;
      case GcodeSuite::PLANE_ZX: axis_p = Z_AXIS; axis_q = X_AXIS; axis_l = Y_AXIS; break;
    }
  #else
    constexpr AxisEnum axis_p = X_AXIS, axis_q = Y_AXIS OPTARG(HAS_Z_AXIS, axis_l = Z_AXIS);
  #endif

  const uint8_t stops = planner.quick_stop_count; // To end the arc on a quick stop

  // Radius vector from center to current location
  ab_float_t rvec = -offset;

  const float radius = HYPOT(rvec.a, rvec.b),
              center_P = motion.position[axis_p] - rvec.a,
              center_Q = motion.position[axis_q] - rvec.b,
              rt_X = cart[axis_p] - center_P,
              rt_Y = cart[axis_q] - center_Q;

  // Starting position of the move for all non-arc axes
  // i.e., only one of X, Y, or Z, plus the rest.
  ARC_LIJKUVWE_CODE(
    float start_L = motion.position[axis_l],
    float start_I = motion.position.i,
    float start_J = motion.position.j,
    float start_K = motion.position.k,
    float start_U = motion.position.u,
    float start_V = motion.position.v,
    float start_W = motion.position.w,
    float start_E = motion.position.e
  );

  // Angle of rotation between position and target from the circle center.
  float angular_travel, abs_angular_travel;

  // Minimum number of segments in an arc move
  uint16_t min_segments = 1;

  // Do a full circle if starting and ending positions are "identical"
  if (NEAR(motion.position[axis_p], cart[axis_p]) && NEAR(motion.position[axis_q], cart[axis_q])) {
    // Preserve direction for circles
    angular_travel = clockwise ? -RADIANS(360) : RADIANS(360);
    abs_angular_travel = RADIANS(360);
    min_segments = MIN_CIRCLE_SEGMENTS;
  }
  else {
    // Calculate the angle
    angular_travel = ATAN2(rvec.a * rt_Y - rvec.b * rt_X, rvec.a * rt_X + rvec.b * rt_Y);

    // Angular travel too small to detect (or not a number)? Just return.
    if (!angular_travel || isnan(angular_travel)) return;

    // Make sure angular travel over 180 degrees goes the other way around.
    switch (((angular_travel < 0) << 1) | clockwise) {
      case 1: angular_travel -= RADIANS(360); break; // Positive but CW? Reverse direction.
      case 2: angular_travel += RADIANS(360); break; // Negative but CCW? Reverse direction.
    }

    abs_angular_travel = ABS(angular_travel);

    // Apply minimum segments to the arc
    const float portion_of_circle = abs_angular_travel / RADIANS(360);  // Portion of a complete circle (0 < N < 1)
    min_segments = CEIL((MIN_CIRCLE_SEGMENTS) * portion_of_circle);     // Minimum segments for the arc
  }

  // Total travel on all the non-arc axes
  ARC_LIJKUVWE_CODE(
    float travel_L = cart[axis_l] - start_L,
    float travel_I = cart.i       - start_I,
    float travel_J = cart.j       - start_J,
    float travel_K = cart.k       - start_K,
    float travel_U = cart.u       - start_U,
    float travel_V = cart.v       - start_V,
    float travel_W = cart.w       - start_W,
    float travel_E = cart.e       - start_E
  );

  // If "P" specified circles, call plan_arc recursively then continue with the rest of the arc
  if (TERN0(ARC_P_CIRCLES, circles)) {

    #if ANY(HAS_Z_AXIS, HAS_EXTRUDERS)

      const float total_angular = abs_angular_travel + circles * RADIANS(360),  // Total rotation with all circles and remainder
                  part_per_circle = RADIANS(360) / total_angular; // Each circle's part of the total

      ARC_LIJKUVWE_CODE(
        const float per_circle_L = travel_L * part_per_circle,    // X, Y, or Z movement per circle
        const float per_circle_I = travel_I * part_per_circle,    // The rest are also non-arc
        const float per_circle_J = travel_J * part_per_circle,
        const float per_circle_K = travel_K * part_per_circle,
        const float per_circle_U = travel_U * part_per_circle,
        const float per_circle_V = travel_V * part_per_circle,
        const float per_circle_W = travel_W * part_per_circle,
        const float per_circle_E = travel_E * part_per_circle     // E movement per circle
      );

    #endif

    xyze_pos_t temp_position = motion.position;
    for (uint16_t n = circles; n--;) {
      ARC_LIJKUVWE_CODE(                                        // Destination Linear Axes
        temp_position[axis_l] += per_circle_L,                  // Linear X, Y, or Z
        temp_position.i       += per_circle_I,                  // The rest are also non-circular
        temp_position.j       += per_circle_J,
        temp_position.k       += per_circle_K,
        temp_position.u       += per_circle_U,
        temp_position.v       += per_circle_V,
        temp_position.w       += per_circle_W,
        temp_position.e       += per_circle_E                   // Destination E axis
      );
      plan_arc(temp_position, offset, clockwise, 0);            // Plan a single whole circle
      if (planner.quick_stop_count != stops) return;
    }

    // Get starting coordinates for the remainder from the current position
    ARC_LIJKUVWE_CODE(
      start_L = motion.position[axis_l],
      start_I = motion.position.i,
      start_J = motion.position.j,
      start_K = motion.position.k,
      start_U = motion.position.u,
      start_V = motion.position.v,
      start_W = motion.position.w,
      start_E = motion.position.e
    );

    // Update travel distance for the remainder
    ARC_LIJKUVWE_CODE(
      travel_L = cart[axis_l] - start_L,                        // Linear X, Y, or Z
      travel_I = cart.i       - start_I,                        // The rest are also non-arc
      travel_J = cart.j       - start_J,
      travel_K = cart.k       - start_K,
      travel_U = cart.u       - start_U,
      travel_V = cart.v       - start_V,
      travel_W = cart.w       - start_W,
      travel_E = cart.e       - start_E
    );
  }

  // Millimeters in the arc, assuming it's flat
  const float flat_mm = radius * abs_angular_travel;

  // Return if the move is near zero
  if (flat_mm < 0.0001f
    GANG_N(SUB2(NUM_AXES),                                      // Two axes for the arc
      && NEAR_ZERO(travel_L),                                   // Linear X, Y, or Z
      && NEAR_ZERO(travel_I),
      && NEAR_ZERO(travel_J),
      && NEAR_ZERO(travel_K),
      && NEAR_ZERO(travel_U),
      && NEAR_ZERO(travel_V),
      && NEAR_ZERO(travel_W)
    )
  ) {
    #if HAS_EXTRUDERS
      if (!NEAR_ZERO(travel_E)) gcode.G0_G1();                  // Handle retract/recover as G1
      return;
    #endif
  }

  // Feedrate for the move, scaled by the feedrate multiplier
  const feedRate_t scaled_fr_mm_s = motion.mms_scaled();

  // Get the ideal segment length for the move based on settings
  const float ideal_segment_mm = (
    #if ARC_SEGMENTS_PER_SEC  // Length based on segments per second and feedrate
      constrain(scaled_fr_mm_s * RECIPROCAL(ARC_SEGMENTS_PER_SEC), MIN_ARC_SEGMENT_MM, MAX_ARC_SEGMENT_MM)
    #else
      MAX_ARC_SEGMENT_MM      // Length using the maximum segment size
    #endif
  );

  // Number of whole segments based on the ideal segment length
  const float nominal_segments = _MAX(FLOOR(flat_mm / ideal_segment_mm), min_segments),
              nominal_segment_mm = flat_mm / nominal_segments;

  // The number of whole segments in the arc, with best attempt to honor MIN_ARC_SEGMENT_MM and MAX_ARC_SEGMENT_MM
  const uint16_t segments = nominal_segment_mm > (MAX_ARC_SEGMENT_MM) ? CEIL(flat_mm / (MAX_ARC_SEGMENT_MM)) :
                            nominal_segment_mm < (MIN_ARC_SEGMENT_MM) ? _MAX(1, FLOOR(flat_mm / (MIN_ARC_SEGMENT_MM))) :
                            nominal_segments;
  const float segment_mm = flat_mm / segments;

  // Add hints to help optimize the move
  PlannerHints hints;

  /**
   * Vector rotation by transformation matrix: r is the original vector, r_T is the rotated vector,
   * and phi is the angle of rotation. Based on the solution approach by Jens Geisler.
   *     r_T = [cos(phi) -sin(phi);
   *            sin(phi)  cos(phi)] * r ;
   *
   * For arc generation, the center of the circle is the axis of rotation and the radius vector is
   * defined from the circle center to the initial position. Each line segment is formed by successive
   * vector rotations. This requires only two cos() and sin() computations to form the rotation
   * matrix for the duration of the entire arc. Error may accumulate from numerical round-off, since
   * all double numbers are single precision on the Arduino. (True double precision will not have
   * round off issues for CNC applications.) Single precision error can accumulate to be greater than
   * tool precision in some cases. Therefore, arc path correction is implemented.
   *
   * Small angle approximation may be used to reduce computation overhead further. This approximation
   * holds for everything, but very small circles and large MAX_ARC_SEGMENT_MM values. In other words,
   * theta_per_segment would need to be greater than 0.1 rad and N_ARC_CORRECTION would need to be large
   * to cause an appreciable drift error. N_ARC_CORRECTION~=25 is more than small enough to correct for
   * numerical drift error. N_ARC_CORRECTION may be on the order a hundred(s) before error becomes an
   * issue for CNC machines with the single precision Arduino calculations.
   *
   * This approximation also allows plan_arc to immediately insert a line segment into the planner
   * without the initial overhead of computing cos() or sin(). By the time the arc needs to be applied
   * a correction, the planner should have caught up to the lag caused by the initial plan_arc overhead.
   * This is important when there are successive arc motions.
   */

  xyze_pos_t raw;

  // Don't calculate rotation parameters for trivial single-segment arcs
  if (segments > 1) {
    // Vector rotation matrix values
    const float theta_per_segment = angular_travel / segments,
                sq_theta_per_segment = sq(theta_per_segment),
                sin_T = theta_per_segment - sq_theta_per_segment * theta_per_segment / 6,
                cos_T = 1 - 0.5f * sq_theta_per_segment; // Small angle approximation

    ARC_LIJKUVWE_CODE(
      const float per_segment_L = travel_L / segments,
      const float per_segment_I = travel_I / segments,
      const float per_segment_J = travel_J / segments,
      const float per_segment_K = travel_K / segments,
      const float per_segment_U = travel_U / segments,
      const float per_segment_V = travel_V / segments,
      const float per_segment_W = travel_W / segments,
      const float per_segment_E = travel_E / segments
    );

    // Initialize all linear axes and E
    ARC_LIJKUVWE_CODE(
      raw[axis_l] = start_L,
      raw.i       = start_I,
      raw.j       = start_J,
      raw.k       = start_K,
      raw.u       = start_U,
      raw.v       = start_V,
      raw.w       = start_W,
      raw.e       = start_E
    );

    MTimeout24 idle_timer(200);

    #if N_ARC_CORRECTION > 1
      int8_t arc_recalc_count = N_ARC_CORRECTION;
    #endif

    // For very small angles (large radii) rounding in the incremental rotation accumulates
    // into visible path error, so skip the incremental rotation and compute every point exactly.
    #if N_ARC_CORRECTION > 1
      const bool exact_rotation = ABS(theta_per_segment) < 0.001f;
    #endif

    // An arc can always complete within limits from a speed which...
    // a) is <= any configured maximum speed,
    // b) does not require centripetal force greater than any configured maximum acceleration,
    // c) is <= nominal speed,
    // d) allows the print head to stop in the remaining length of the curve within all configured maximum accelerations.
    // The last has to be calculated every time through the loop.
    const float limiting_accel = _MIN(planner.settings.max_acceleration_mm_per_s2[axis_p], planner.settings.max_acceleration_mm_per_s2[axis_q]),
                limiting_speed = _MIN(planner.settings.max_feedrate_mm_s[axis_p], planner.settings.max_feedrate_mm_s[axis_q]),
                limiting_speed_sqr = _MIN(sq(limiting_speed), limiting_accel * radius, sq(scaled_fr_mm_s));

    for (uint16_t i = 1; i < segments; i++) { // Iterate (segments-1) times

      thermalManager.task();
      if (idle_timer.elapsed()) {
        idle_timer.start(200);
        marlin.idle();
      }
      if (planner.quick_stop_count != stops) return;

      #if N_ARC_CORRECTION > 1
        if (!exact_rotation && --arc_recalc_count) {
          // Apply vector rotation matrix to previous rvec.a / 1
          const float r_new_Y = rvec.a * sin_T + rvec.b * cos_T;
          rvec.a = rvec.a * cos_T - rvec.b * sin_T;
          rvec.b = r_new_Y;
        }
        else
      #endif
      {
        #if N_ARC_CORRECTION > 1
          arc_recalc_count = N_ARC_CORRECTION;
        #endif

        // Arc correction to radius vector. Computed only every N_ARC_CORRECTION increments.
        // Compute exact location by applying transformation matrix from initial radius vector(=-offset).
        // To reduce stuttering, the sin and cos could be computed at different times.
        // For now, compute both at the same time.
        const float Ti = i * theta_per_segment, cos_Ti = cos(Ti), sin_Ti = sin(Ti);
        rvec.a = -offset[0] * cos_Ti + offset[1] * sin_Ti;
        rvec.b = -offset[0] * sin_Ti - offset[1] * cos_Ti;
      }

      // Update raw location
      raw[axis_p] = center_P + rvec.a;
      raw[axis_q] = center_Q + rvec.b;
      ARC_LIJKUVWE_CODE(
        raw[axis_l] = start_L + per_segment_L * i,
        raw.i       = start_I + per_segment_I * i,
        raw.j       = start_J + per_segment_J * i,
        raw.k       = start_K + per_segment_K * i,
        raw.u       = start_U + per_segment_U * i,
        raw.v       = start_V + per_segment_V * i,
        raw.w       = start_W + per_segment_W * i,
        raw.e       = start_E + per_segment_E * i
      );

      TERN_(SOFT_ENDSTOPS_REPORT_CLAMP, const xyz_pos_t requested = raw);
      motion.apply_limits(raw);
      TERN_(SOFT_ENDSTOPS_REPORT_CLAMP, motion.report_clamp(requested, raw));

      // calculate safe speed for stopping by the end of the arc
      const float arc_mm_remaining = flat_mm - segment_mm * i;
      hints.safe_exit_speed_sqr = _MIN(limiting_speed_sqr, 2 * limiting_accel * arc_mm_remaining);

      if (!planner.buffer_line(raw, scaled_fr_mm_s, motion.extruder, hints))
        break;

      hints.curve_radius = radius;
    }
  }

  if (planner.quick_stop_count != stops) return;

  // Ensure last segment arrives at target location.
  raw = cart;

  TERN_(SOFT_ENDSTOPS_REPORT_CLAMP, const xyz_pos_t requested = raw);
  motion.apply_limits(raw);
  TERN_(SOFT_ENDSTOPS_REPORT_CLAMP, motion.report_clamp(requested, raw));

  hints.curve_radius = 0;
  hints.safe_exit_speed_sqr = 0.0f;
  planner.buffer_line(raw, scaled_fr_mm_s, motion.extruder, hints);

  // After a quick stop 'position' is where the machine stopped
  if (planner.quick_stop_count != stops) return;

  motion.position = cart;

} // plan_arc

/**
 * G2: Clockwise Arc
 * G3: Counterclockwise Arc
 *
 * This command has two forms: IJ-form (JK, KI) and R-form.
 *
 *  - Depending on the current Workspace Plane orientation,
 *    use parameters IJ/JK/KI to specify the XY/YZ/ZX offsets.
 *    At least one of the IJ/JK/KI parameters is required.
 *    XY/YZ/ZX can be omitted to do a complete circle.
 *    The given XY/YZ/ZX is not error-checked. The arc ends
 *    based on the angle of the destination.
 *    Mixing IJ/JK/KI with R will throw an error.
 *
 *  - R specifies the radius. X or Y (Y or Z / Z or X) is required.
 *      Omitting both XY/YZ/ZX will throw an error.
 *      XY/YZ/ZX must differ from the current XY/YZ/ZX.
 *      Mixing R with IJ/JK/KI will throw an error.
 *      R less than half the move (by over 0.01mm + 0.1%) will throw an error.
 *
 *  - Offsets too large to represent will throw an error.
 *
 *  - P specifies the number of full circles to do
 *      before the specified arc move.
 *
 *  Examples:
 *
 *    G2 I10           ; CW circle centered at X+10
 *    G3 X20 Y12 R14   ; CCW circle with r=14 ending at X20 Y12
 */
void GcodeSuite::G2_G3(const bool clockwise) {
  if (motion.gcode_motion_ignored()) return;

  // In a canceled object the end point is the current position, which would make a full circle
  if (TERN0(CANCEL_OBJECTS, cancelable.state.skipping)) return G0_G1();

  TERN_(FULL_REPORT_TO_HOST_FEATURE, motion.set_and_report_grblstate(M_RUNNING));

  get_destination_from_command();   // Get X Y [Z[I[J[K...]]]] [E] F (and set cutter power)

  // Offset letters for the current plane
  #if ENABLED(CNC_WORKSPACE_PLANES)
    char achar, bchar;
    switch (workspace_plane) {
      default:
      case GcodeSuite::PLANE_XY: achar = 'I'; bchar = 'J'; break;
      case GcodeSuite::PLANE_YZ: achar = 'J'; bchar = 'K'; break;
      case GcodeSuite::PLANE_ZX: achar = 'K'; bchar = 'I'; break;
    }
  #else
    constexpr char achar = 'I', bchar = 'J';
  #endif

  // An arc offset of 0 is an error
  ab_float_t arc_offset = { 0, 0 };
  if (parser.seenval('R')) {
    // Mixing R with offsets is an error
    const float r = (parser.seen_test(achar) || parser.seen_test(bchar)) ? 0.0f : parser.value_linear_units();
    if (r) {
      const xy_pos_t p1 = motion.position, p2 = motion.destination;
      if (p1 != p2) {
        const xy_pos_t d2 = (p2 - p1) * 0.5f;          // XY vector to midpoint of move from current
        const float e = clockwise ^ (r < 0) ? -1 : 1,  // clockwise -1/1, counterclockwise 1/-1
                    len = d2.magnitude(),              // Distance to mid-point of move from current
                    h2 = (r - len) * (r + len);        // factored to reduce rounding error
        // A radius a little too small for the move (from rounding) makes a semicircle.
        // One that is too small by more than 0.01mm + 0.1% is an error.
        if (ABS(r) >= len - (0.01f + len * 0.001f)) {
          const float h = (h2 >= 0) ? SQRT(h2) : 0.0f; // Distance to the arc pivot-point from midpoint
          const xy_pos_t s = { -d2.y, d2.x };          // Perpendicular bisector. (Divide by len for unit vector.)
          arc_offset = d2 + s / len * e * h;           // The calculated offset (mid-point if |r| <= len)
        }
      }
    }
  }
  else {
    if (parser.seenval(achar)) arc_offset.a = parser.value_linear_units();
    if (parser.seenval(bchar)) arc_offset.b = parser.value_linear_units();
  }

  // Check the full circle count before narrowing it to a byte.
  const int32_t circles_to_do = TERN0(ARC_P_CIRCLES, parser.longval('P'));

  // Offsets too large for a float (e.g., a long run of digits) are an error
  if (WITHIN(circles_to_do, 0, 100) && arc_offset
      && !isnan(arc_offset.a) && !isinf(arc_offset.a) && !isnan(arc_offset.b) && !isinf(arc_offset.b)) {
    // Send the arc to the planner
    plan_arc(motion.destination, arc_offset, clockwise, uint8_t(circles_to_do));
    reset_stepper_timeout();
  }
  else
    SERIAL_ERROR_MSG(STR_ERR_ARC_ARGS);

  TERN_(FULL_REPORT_TO_HOST_FEATURE, motion.set_and_report_grblstate(M_IDLE));
}

#endif // ARC_SUPPORT
