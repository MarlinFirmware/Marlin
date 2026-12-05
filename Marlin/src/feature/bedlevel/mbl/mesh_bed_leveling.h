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

#include "../../../inc/MarlinConfig.h"

enum MeshLevelingState : char {
  MeshReport,     // G29 S0
  MeshStart,      // G29 S1
  MeshNext,       // G29 S2
  MeshSet,        // G29 S3
  MeshSetZOffset, // G29 S4
  MeshReset       // G29 S5
};

#include "../../../module/motion.h"
#include "../../../module/settings/setting.h"

/**
 * The mesh and its Z offset are stored in the "MBLM" block as raw measured data.
 * The values stay in mesh_bed_leveling (used everywhere), so this holds no data.
 * The payload is the Z offset, the grid size (X, Y), and the Z values. The grid
 * size is stored so a mesh made with a different GRID_MAX_POINTS_X / _Y is never
 * loaded into the wrong shape. A mismatched mesh is dropped (block reset to defaults).
 */
// The Z offset: G29 S4 never limited it. Menus give their own limits. The format fits PROBE_OFFSET_ZMIN.
#if WITHIN(PROBE_OFFSET_ZMIN, -9, 9)
  SETTING_INFO_UNITS(MeshZOffset, float43, LINEAR);       // Values from -9.000 to +9.000
#else
  SETTING_INFO_UNITS(MeshZOffset, float42_52, LINEAR);    // Values from -99.99 to 99.99
#endif

struct mbl_settings_t : SettingsFeature<fourcc("MBLM"), 1> {
  static constexpr uint16_t settings_size() {
    return sizeof(float) + 2 * sizeof(uint8_t) + sizeof(float) * (GRID_MAX_POINTS_X) * (GRID_MAX_POINTS_Y);
  }
  static void settings_reset();
  static void settings_save();
  static bool settings_load(const uint16_t ver, const uint16_t);
};

class mesh_bed_leveling {
public:
  static mbl_settings_t settings;
  static float z_offset,
               z_values[GRID_MAX_POINTS_X][GRID_MAX_POINTS_Y],
               index_to_xpos[GRID_MAX_POINTS_X],
               index_to_ypos[GRID_MAX_POINTS_Y];

  mesh_bed_leveling();

  static void reset();

  static void initialize();

  static void report_mesh();

  FORCE_INLINE static bool has_mesh() {
    GRID_LOOP(x, y) if (z_values[x][y]) return true;
    return false;
  }

  static bool mesh_is_valid() { return has_mesh(); }

  static void set_z(const int8_t px, const int8_t py, const float z) { z_values[px][py] = z; }

  static void zigzag(const int8_t index, int8_t &px, int8_t &py) {
    px = index % (GRID_MAX_POINTS_X);
    py = index / (GRID_MAX_POINTS_X);
    if (py & 1) px = (GRID_MAX_POINTS_X) - 1 - px; // Zig zag
  }

  static void set_zigzag_z(const int8_t index, const float z) {
    int8_t px, py;
    zigzag(index, px, py);
    set_z(px, py, z);
  }

  static float get_mesh_x(const uint8_t i) { return index_to_xpos[i]; }
  static float get_mesh_y(const uint8_t i) { return index_to_ypos[i]; }

  static uint8_t cell_index_x(const float x) {
    const int8_t cx = (x - mesh_min.x) * RECIPROCAL(MESH_X_DIST);
    return constrain(cx, 0, GRID_MAX_CELLS_X - 1);
  }
  static uint8_t cell_index_y(const float y) {
    const int8_t cy = (y - mesh_min.y) * RECIPROCAL(MESH_Y_DIST);
    return constrain(cy, 0, GRID_MAX_CELLS_Y - 1);
  }
  static xy_uint8_t cell_indexes(const float x, const float y) {
    return { cell_index_x(x), cell_index_y(y) };
  }
  static xy_uint8_t cell_indexes(const xy_pos_t &xy) { return cell_indexes(xy.x, xy.y); }

  static int8_t probe_index_x(const float x) {
    const int8_t px = (x - mesh_min.x + 0.5f * (MESH_X_DIST)) * RECIPROCAL(MESH_X_DIST);
    return WITHIN(px, 0, (GRID_MAX_POINTS_X) - 1) ? px : -1;
  }
  static int8_t probe_index_y(const float y) {
    const int8_t py = (y - mesh_min.y + 0.5f * (MESH_Y_DIST)) * RECIPROCAL(MESH_Y_DIST);
    return WITHIN(py, 0, (GRID_MAX_POINTS_Y) - 1) ? py : -1;
  }
  static xy_int8_t probe_indexes(const float x, const float y) {
    return { probe_index_x(x), probe_index_y(y) };
  }
  static xy_int8_t probe_indexes(const xy_pos_t &xy) { return probe_indexes(xy.x, xy.y); }

  static float calc_z0(const float a0, const float a1, const float z1, const float a2, const float z2) {
    const float delta_z = (z2 - z1) / (a2 - a1),
                delta_a = a0 - a1;
    return z1 + delta_a * delta_z;
  }

  static float get_z_offset() { return z_offset; }

  static float get_z_correction(const xy_pos_t &pos) {
    const xy_uint8_t ind = cell_indexes(pos);
    const float x1 = index_to_xpos[ind.x], x2 = index_to_xpos[ind.x+1],
                y1 = index_to_ypos[ind.y], y2 = index_to_ypos[ind.y+1],
                z1 = calc_z0(pos.x, x1, z_values[ind.x][ind.y  ], x2, z_values[ind.x+1][ind.y  ]),
                z2 = calc_z0(pos.x, x1, z_values[ind.x][ind.y+1], x2, z_values[ind.x+1][ind.y+1]),
                zf = calc_z0(pos.y, y1, z1, y2, z2);

    return zf;
  }

  #if IS_CARTESIAN && DISABLED(SEGMENT_LEVELED_MOVES)
    static void line_to_destination(const feedRate_t scaled_fr_mm_s, uint8_t x_splits=0xFF, uint8_t y_splits=0xFF);
  #endif
};

extern mesh_bed_leveling bedlevel;
