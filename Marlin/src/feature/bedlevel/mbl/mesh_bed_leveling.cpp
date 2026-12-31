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

#include "../../../inc/MarlinConfig.h"

#if ENABLED(MESH_BED_LEVELING)

  #include "../bedlevel.h"

  #include "../../../module/motion.h"

  #if ENABLED(EXTENSIBLE_UI)
    #include "../../../lcd/extui/ui_api.h"
  #endif

  mesh_bed_leveling bedlevel;

  float mesh_bed_leveling::z_values[GRID_MAX_POINTS_X][GRID_MAX_POINTS_Y],
        mesh_bed_leveling::index_to_xpos[GRID_MAX_POINTS_X],
        mesh_bed_leveling::index_to_ypos[GRID_MAX_POINTS_Y];

  mesh_bed_leveling::mesh_bed_leveling() { initialize(); }

  void mesh_bed_leveling::initialize() {
    for (uint8_t i = 0; i < GRID_MAX_POINTS_X; ++i)
      index_to_xpos[i] = mesh_min.x + i * (MESH_X_DIST);
    for (uint8_t i = 0; i < GRID_MAX_POINTS_Y; ++i)
      index_to_ypos[i] = mesh_min.y + i * (MESH_Y_DIST);
    reset();
  }

  void mesh_bed_leveling::report_mesh() {
    SERIAL_ECHO(GRID_MAX_POINTS_X, C('x'), GRID_MAX_POINTS_Y, F(" mesh."));
    #if ENABLED(GLOBAL_MESH_Z_OFFSET)
      SERIAL_ECHOPGM(" Z offset: ", p_float_t(mesh_z_offset, 5));
    #endif
    SERIAL_ECHOLNPGM("\nMeasured points:");
    print_2d_array(GRID_MAX_POINTS_X, GRID_MAX_POINTS_Y, 5, z_values[0]);
  }

  void mesh_bed_leveling::reset() {
    TERN_(GLOBAL_MESH_Z_OFFSET, mesh_z_offset = 0.0f);
    ZERO(z_values);
    #if ENABLED(EXTENSIBLE_UI)
      GRID_LOOP(x, y) ExtUI::onMeshUpdate(x, y, 0);
    #endif
  }

  #if ENABLED(GLOBAL_MESH_Z_OFFSET)

    void mesh_bed_leveling::center_z_mesh_offset() {
      float z_low = 100.0f, z_high = -100.0f;
      GRID_LOOP(x, y) {
        const float z = z_values[x][y];
        NOLESS(z_high, z);
        NOMORE(z_low, z);
      }
      mesh_z_offset = (z_low + z_high) * 0.5f;
      GRID_LOOP(x, y) z_values[x][y] -= mesh_z_offset;
    }

  #endif

#endif // MESH_BED_LEVELING
