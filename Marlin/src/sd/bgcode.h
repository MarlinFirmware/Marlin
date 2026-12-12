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
 * sd/bgcode.h - Read Prusa binary G-code (.bgcode) files
 *
 * The file is a header followed by blocks: metadata, thumbnails, then G-code.
 * Each G-code block is MeatPack-encoded and then heatshrink-compressed.
 * https://github.com/prusa3d/libbgcode/blob/main/doc/specifications.md
 *
 * A stream position counts the decompressed (still MeatPack-encoded) bytes of
 * all G-code blocks. Lines end on a byte boundary, so a position saved after a
 * line (for power-loss recovery or M808) can be returned to exactly.
 */

#include <stdint.h>

class SdFile;

// Where a G-code block starts, to seek to it without walking the block headers
typedef struct {
  uint32_t file_pos;  // File offset of the block header
  uint32_t start;     // Stream position at the start of the block
} bgcode_block_t;

class BGCodeReader {
public:
  // Check a file for the binary G-code magic number
  static bool is_bgcode(SdFile &file);

  // Check the header and the block layout, and go to the start of the G-code.
  // Return nullptr on success, or a message saying why the file can't be printed.
  static const char* open(SdFile &file);

  // The next character of G-code, or -1 at the end or on an error
  static int16_t get();

  // Go to a stream position, starting the search from the block, if given
  static bool seek(const uint32_t pos, const bgcode_block_t * const from=nullptr);

  static uint32_t position();     // Stream position of the next character
  static uint32_t size();         // Total stream size of the G-code
  static bgcode_block_t block();  // The current G-code block
};
