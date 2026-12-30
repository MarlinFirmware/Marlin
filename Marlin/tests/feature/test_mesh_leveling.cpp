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
 * Mesh-leveled moves through the Planner (UBL, MBL, Bilinear).
 *
 * A leveled move is planned into the block buffer (no stepper ISR consumes it) and
 * each block endpoint is checked against an independent bilinear mesh lookup.
 */

#include "../test/unit_tests.h"

#if HAS_MESH && ENABLED(ENABLE_LEVELING_FADE_HEIGHT) && IS_CARTESIAN && DISABLED(ABL_BILINEAR_SUBDIVISION)

#include "src/feature/bedlevel/bedlevel.h"
#include "src/module/planner.h"
#include "src/module/motion.h"
#include "src/module/settings.h"
#include "src/gcode/gcode.h"
#include "src/gcode/parser.h"

// A bowl with a ripple, about +/-0.25mm
static float test_mesh_z(const uint8_t i, const uint8_t j) {
  return 0.006f * (sq(i - 4.5f) + sq(j - 4.5f)) - 0.12f + 0.06f * sinf(i * 1.3f + j * 0.7f);
}

// Mesh geometry, read back from the leveling system
static xy_pos_t mesh_start, mesh_end, mesh_dist;

// Independent bilinear lookup, extrapolating from the edge cells
static float ref_mesh_z(float x, float y) {
  #if ENABLED(AUTO_BED_LEVELING_BILINEAR) && DISABLED(EXTRAPOLATE_BEYOND_GRID)
    // Bilinear keeps the edge height beyond the grid
    x = constrain(x, mesh_start.x, mesh_end.x);
    y = constrain(y, mesh_start.y, mesh_end.y);
  #endif
  const float dx = mesh_dist.x, dy = mesh_dist.y;
  const int cx = constrain(int(floorf((x - mesh_start.x) / dx)), 0, GRID_MAX_CELLS_X - 1),
            cy = constrain(int(floorf((y - mesh_start.y) / dy)), 0, GRID_MAX_CELLS_Y - 1);
  const float fx = (x - (mesh_start.x + cx * dx)) / dx,
              fy = (y - (mesh_start.y + cy * dy)) / dy,
              z0 = test_mesh_z(cx, cy    ) + (test_mesh_z(cx + 1, cy    ) - test_mesh_z(cx, cy    )) * fx,
              z1 = test_mesh_z(cx, cy + 1) + (test_mesh_z(cx + 1, cy + 1) - test_mesh_z(cx, cy + 1)) * fx;
  return z0 + (z1 - z0) * fy;
}

static void load_test_mesh(const float fade=0) {
  #if ENABLED(AUTO_BED_LEVELING_BILINEAR)
    bedlevel.set_grid({ 20.0f, 20.0f }, { 10.0f, 10.0f });
  #endif
  GRID_LOOP(x, y) bedlevel.z_values[x][y] = test_mesh_z(x, y);
  TERN_(AUTO_BED_LEVELING_BILINEAR, bedlevel.refresh_bed_level());
  mesh_start.set(bedlevel.get_mesh_x(0), bedlevel.get_mesh_y(0));
  mesh_end.set(bedlevel.get_mesh_x(GRID_MAX_CELLS_X), bedlevel.get_mesh_y(GRID_MAX_CELLS_Y));
  mesh_dist = (mesh_end - mesh_start) / xy_pos_t({ float(GRID_MAX_CELLS_X), float(GRID_MAX_CELLS_Y) });
  planner.leveling_active = true;
  planner.set_z_fade_height(fade);
}

MARLIN_TEST(mesh_leveling, get_z_correction_matches_mesh) {
  load_test_mesh();
  for (float y = mesh_start.y - 5; y <= mesh_end.y + 5; y += 3.7f)
    for (float x = mesh_start.x - 5; x <= mesh_end.x + 5; x += 3.3f)
      TEST_ASSERT_FLOAT_WITHIN(1e-4f, ref_mesh_z(x, y), bedlevel.get_z_correction(xy_pos_t({ x, y })));
  GRID_LOOP(i, j)
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, test_mesh_z(i, j), bedlevel.get_z_correction(xy_pos_t({ bedlevel.get_mesh_x(i), bedlevel.get_mesh_y(j) })));
}

MARLIN_TEST(mesh_leveling, apply_and_unapply_with_fade) {
  load_test_mesh(10);
  const float heights[] = { 0.2f, 3.0f, 9.5f, 12.0f };
  for (const float z : heights) {
    for (float y = mesh_start.y; y <= mesh_end.y; y += 17.3f) {
      for (float x = mesh_start.x; x <= mesh_end.x; x += 13.1f) {
        xyz_pos_t p = { x, y, z };
        planner.apply_leveling(p);
        const float fade = z >= 10 ? 0 : 1 - z / 10;
        TEST_ASSERT_FLOAT_WITHIN(1e-4f, z + ref_mesh_z(x, y) * fade, p.z);
        planner.unapply_leveling(p);
        TEST_ASSERT_FLOAT_WITHIN(1e-4f, z, p.z);
      }
    }
  }
  load_test_mesh();
}

// All planner.buffer_line callers are leveled
MARLIN_TEST(mesh_leveling, planner_modifiers_apply_leveling) {
  load_test_mesh();
  xyze_pos_t p{0};
  p.set(40.5f, 77.25f, 0.3f);
  planner.apply_modifiers(p);
  TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.3f + ref_mesh_z(40.5f, 77.25f), p.z);
  planner.unapply_modifiers(p);
  TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.3f, p.z);
}

/**
 * Plan a leveled move through Motion::prepare_line_to_destination
 * and walk the queued blocks to get each segment endpoint.
 */
static uint8_t plan_leveled_move(const xyz_pos_t &start, const xyz_pos_t &end, xyz_pos_t ends[]) {
  usb_serial.host_connected = false;  // Nothing reads the output, so don't let it block
  settings.reset();
  load_test_mesh();
  planner.clear_block_buffer();

  motion.position.set(start.x, start.y, start.z);
  motion.sync_plan_position();
  xyze_long_t steps = planner.position;

  motion.destination = motion.position;
  motion.destination.set(end.x, end.y, end.z);
  motion.feedrate_mm_s = 50;
  motion.prepare_line_to_destination();

  const uint8_t count = planner.movesplanned();
  for (uint8_t i = 0; i < count; ++i) {
    const block_t &b = planner.block_buffer[(planner.block_buffer_tail + i) % (BLOCK_BUFFER_SIZE)];
    steps.x += b.direction_bits.x ? int32_t(b.steps.x) : -int32_t(b.steps.x);
    steps.y += b.direction_bits.y ? int32_t(b.steps.y) : -int32_t(b.steps.y);
    steps.z += b.direction_bits.z ? int32_t(b.steps.z) : -int32_t(b.steps.z);
    ends[i].set(steps.x * planner.mm_per_step[X_AXIS], steps.y * planner.mm_per_step[Y_AXIS], steps.z * planner.mm_per_step[Z_AXIS]);
  }

  // The last block must end at the planner position
  TEST_ASSERT_EQUAL_INT32(planner.position.x, steps.x);
  TEST_ASSERT_EQUAL_INT32(planner.position.y, steps.y);
  TEST_ASSERT_EQUAL_INT32(planner.position.z, steps.z);

  planner.clear_block_buffer();
  return count;
}

#define SPLIT_ON_MESH_LINES DISABLED(SEGMENT_LEVELED_MOVES)

#if SPLIT_ON_MESH_LINES

  static bool on_mesh_line(const xyz_pos_t &p) {
    const float tx = 1.5f * planner.mm_per_step[X_AXIS], ty = 1.5f * planner.mm_per_step[Y_AXIS];
    for (uint8_t i = 0; i < GRID_MAX_POINTS_X; ++i) if (ABS(p.x - bedlevel.get_mesh_x(i)) < tx) return true;
    for (uint8_t j = 0; j < GRID_MAX_POINTS_Y; ++j) if (ABS(p.y - bedlevel.get_mesh_y(j)) < ty) return true;
    return false;
  }

  // Count the mesh lines strictly between a and b
  static uint8_t mesh_lines_crossed(const float a, const float b, const bool is_x) {
    uint8_t n = 0;
    const uint8_t points = is_x ? GRID_MAX_POINTS_X : GRID_MAX_POINTS_Y;
    for (uint8_t i = 1; i < points - 1; ++i) {
      const float m = is_x ? bedlevel.get_mesh_x(i) : bedlevel.get_mesh_y(i);
      if (m > _MIN(a, b) && m < _MAX(a, b)) ++n;
    }
    return n;
  }

#endif

static void check_leveled_move(const xyz_pos_t &start, const xyz_pos_t &end) {
  xyz_pos_t ends[BLOCK_BUFFER_SIZE];
  const uint8_t count = plan_leveled_move(start, end, ends);
  TEST_ASSERT_TRUE(count > 1);

  const xy_pos_t d = xy_pos_t(end) - xy_pos_t(start);
  const float len = d.magnitude(), zstep = planner.mm_per_step[Z_AXIS];

  for (uint8_t i = 0; i < count; ++i) {
    const xyz_pos_t &p = ends[i];
    // Every endpoint lies on the requested XY line...
    const float off_line = ABS(d.x * (p.y - start.y) - d.y * (p.x - start.x)) / len;
    TEST_ASSERT_FLOAT_WITHIN(0.02f, 0.0f, off_line);
    // ...with Z leveled to the mesh at that point
    const float frac = ((p.x - start.x) * d.x + (p.y - start.y) * d.y) / sq(len),
                raw_z = start.z + (end.z - start.z) * frac;
    TEST_ASSERT_FLOAT_WITHIN(2.5f * zstep, raw_z + ref_mesh_z(p.x, p.y), p.z);
  }

  #if SPLIT_ON_MESH_LINES
    // Split only where the move crosses mesh lines
    const uint8_t crossings = mesh_lines_crossed(start.x, end.x, true) + mesh_lines_crossed(start.y, end.y, false);
    TEST_ASSERT_EQUAL_UINT8(crossings + 1, count);
    for (uint8_t i = 0; i < count - 1; ++i) TEST_ASSERT_TRUE(on_mesh_line(ends[i]));
  #else
    // Uniform segments
    TEST_ASSERT_EQUAL_UINT8(_MAX(1, uint16_t(len / (LEVELED_SEGMENT_LENGTH))), count);
  #endif
}

#if ENABLED(MESH_BED_LEVELING)

  MARLIN_TEST(mesh_leveling, M421_sets_the_given_point) {
    const auto run = [](const char * const line) {
      char command[32];
      strcpy(command, line);
      parser.parse(command);
      gcode.process_parsed_command(true);
    };
    const float z00 = bedlevel.z_values[0][0], z12 = bedlevel.z_values[1][2];
    run("M421 I1 J2 Z0.5");
    TEST_ASSERT_EQUAL_FLOAT(0.5f, bedlevel.z_values[1][2]);
    run("M421 I1 J2 Q0.25");
    TEST_ASSERT_EQUAL_FLOAT(0.75f, bedlevel.z_values[1][2]);
    TEST_ASSERT_EQUAL_FLOAT(z00, bedlevel.z_values[0][0]);
    bedlevel.z_values[1][2] = z12;
  }

#endif

MARLIN_TEST(mesh_leveling, leveled_move_diagonal) {
  check_leveled_move({ 10.5f, 20.25f, 0.3f }, { 60.3f, 52.7f, 0.3f });
}

MARLIN_TEST(mesh_leveling, leveled_move_reverse_ramp) {
  check_leveled_move({ 70.1f, 66.6f, 0.6f }, { 18.2f, 31.4f, 0.2f });
}

MARLIN_TEST(mesh_leveling, leveled_move_horizontal) {
  check_leveled_move({ 5.0f, 44.4f, 0.3f }, { 64.0f, 44.4f, 0.3f });
}

#endif // HAS_MESH && ENABLE_LEVELING_FADE_HEIGHT && IS_CARTESIAN && !ABL_BILINEAR_SUBDIVISION
