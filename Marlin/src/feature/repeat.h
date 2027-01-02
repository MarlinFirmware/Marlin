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

#include "../inc/MarlinConfigPre.h"
#include "../gcode/parser.h"

#include <stdint.h>

#if ENABLED(BINARY_GCODE)
  #include "../sd/bgcode.h"
#endif

#define MAX_REPEAT_NESTING 10

typedef struct {
  uint32_t sdpos;   // The repeat file position
  int16_t counter;  // The counter for looping
  #if ENABLED(BINARY_GCODE)
    bgcode_block_t block; // The binary G-code block holding sdpos, so a loop doesn't walk the block headers
  #endif
} repeat_marker_t;

// The full state of the repeat markers, saved for power-loss recovery
typedef struct {
  repeat_marker_t marker[MAX_REPEAT_NESTING];
  uint8_t index;
} repeat_state_t;

class Repeat {
private:
  static repeat_marker_t marker[MAX_REPEAT_NESTING];
  static uint8_t index;
public:
  static void save_state(repeat_state_t &state) {
    COPY(state.marker, marker);
    state.index = index;
  }
  static void restore_state(const repeat_state_t &state) {
    COPY(marker, state.marker);
    index = state.index;
  }
  static void reset() { index = 0; }
  static bool is_active() {
    for (uint8_t i = 0; i < index; ++i) if (marker[i].counter) return true;
    return false;
  }
  static bool is_command_M808(char * const cmd) { return cmd[0] == 'M' && cmd[1] == '8' && cmd[2] == '0' && cmd[3] == '8' && !NUMERIC(cmd[4]); }
  static void early_parse_M808(char * const cmd);
  static void add_marker(const uint32_t sdpos, const uint16_t count);
  static void loop();
  static void cancel();
};

extern Repeat repeat;
