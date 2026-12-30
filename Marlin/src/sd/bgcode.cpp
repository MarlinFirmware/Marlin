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
 * sd/bgcode.cpp - Read Prusa binary G-code (.bgcode) files
 */

#include "../inc/MarlinConfig.h"

#if ENABLED(BINARY_GCODE)

#include "bgcode.h"
#include "SdFile.h"
#include "../libs/crc32.h"
#include "../libs/heatshrink/heatshrink_decoder.h"
#include "../feature/meatpack.h"

// File header: "GCDE", version 1, checksum type
#define BGC_MAGIC           0x45444347UL  // "GCDE"
#define BGC_VERSION         1
#define BGC_FILE_HEADER_SIZE  10

enum BGCChecksum    : uint16_t { BGC_CHECKSUM_NONE, BGC_CHECKSUM_CRC32 };
enum BGCBlockType   : uint16_t { BGC_FILE_METADATA, BGC_GCODE, BGC_SLICER_METADATA, BGC_PRINTER_METADATA, BGC_PRINT_METADATA, BGC_THUMBNAIL };
enum BGCCompression : uint16_t { BGC_COMPRESS_NONE, BGC_COMPRESS_DEFLATE, BGC_COMPRESS_HEATSHRINK_11_4, BGC_COMPRESS_HEATSHRINK_12_4 };
enum BGCEncoding    : uint16_t { BGC_ENCODE_NONE, BGC_ENCODE_MEATPACK, BGC_ENCODE_MEATPACK_COMMENTS };

typedef struct {
  uint16_t type, compression;
  uint32_t usize,       // Size of the data when decompressed
           csize;       // Size of the data in the file
  uint8_t  size;        // Size of the header itself: 8, or 12 if compressed
} bgc_header_t;

static SdFile *file;
static uint32_t file_size;
static bool has_crc;

static uint16_t compression, encoding;  // The same for every G-code block
static uint32_t first_block,            // File offset of the first G-code block header
                total;                  // Stream size of all the G-code

static bgcode_block_t cur;              // The current G-code block
static uint32_t pos,                    // Stream position of the next character
                block_left,             // Decompressed bytes left in the current block
                data_left;              // File bytes left in the current block's data
static bool failed;

static uint8_t dec_buf[32], dec_count, dec_index;  // Decompressed bytes

static MeatPack meatpack;
static char mp_buf[2];                  // MeatPack output
static uint8_t mp_count, mp_index;

static uint16_t get_u16(const uint8_t * const b) { return b[0] | (uint16_t(b[1]) << 8); }
static uint32_t get_u32(const uint8_t * const b) { return get_u16(b) | (uint32_t(get_u16(b + 2)) << 16); }

static bool read_bytes(void * const buf, const uint16_t len) { return file->read(buf, len) == int16_t(len); }

// Size of the parameters after the header
static uint8_t params_size(const uint16_t type) { return type == BGC_THUMBNAIL ? 6 : 2; }

// Read a block header at the current file position. Optionally keep the raw bytes for the CRC.
static bool read_header(bgc_header_t &h, uint8_t * const raw=nullptr) {
  uint8_t b[12];
  if (!read_bytes(b, 8)) return false;
  h.type = get_u16(b);
  h.compression = get_u16(b + 2);
  h.usize = get_u32(b + 4);
  h.size = 8;
  if (h.compression != BGC_COMPRESS_NONE) {
    if (!read_bytes(b + 8, 4)) return false;
    h.csize = get_u32(b + 8);
    h.size = 12;
  }
  else
    h.csize = h.usize;
  if (raw) memcpy(raw, b, h.size);
  return true;
}

// File offset of the block after this one
static uint32_t next_block_pos(const uint32_t block_pos, const bgc_header_t &h) {
  return block_pos + h.size + params_size(h.type) + h.csize + (has_crc ? 4 : 0);
}

static void fail(const char * const msg) {
  if (!failed) SERIAL_ERROR_MSG("Binary G-code: ", msg);
  failed = true;
}

#if ENABLED(BINARY_GCODE_VERIFY_CRC)

  // Check the CRC of the block whose header was just read, then go back to its parameters
  static bool block_crc_ok(const bgc_header_t &h, const uint8_t * const raw) {
    if (!has_crc) return true;
    const uint32_t params_pos = file->curPosition();
    uint32_t crc = crc32(0, raw, h.size), left = params_size(h.type) + h.csize;
    uint8_t buf[32];
    while (left) {
      const uint16_t n = _MIN(left, sizeof(buf));
      if (!read_bytes(buf, n)) return false;
      crc = crc32(crc, buf, n);
      left -= n;
    }
    if (!read_bytes(buf, 4) || get_u32(buf) != crc) return false;
    return file->seekSet(params_pos);
  }

#endif

// Start reading the G-code block at a file offset, with the given stream position
static bool load_block(const uint32_t block_pos, const uint32_t start) {
  bgc_header_t h;
  uint8_t raw[12], b[2];
  if (!file->seekSet(block_pos) || !read_header(h, raw)) return false;
  if (h.type != BGC_GCODE || h.compression != compression) return false;
  #if ENABLED(BINARY_GCODE_VERIFY_CRC)
    if (!block_crc_ok(h, raw)) { fail("CRC error"); return false; }
  #endif
  if (!read_bytes(b, 2) || get_u16(b) != encoding) return false;

  cur.file_pos = block_pos;
  cur.start = pos = start;
  block_left = h.usize;
  data_left = h.csize;
  dec_count = dec_index = mp_count = mp_index = 0;
  meatpack.reset_state();
  if (compression != BGC_COMPRESS_NONE)
    heatshrink_decoder_reset_window(&heatshrink, compression == BGC_COMPRESS_HEATSHRINK_11_4 ? 11 : 12);
  return true;
}

bool BGCodeReader::is_bgcode(SdFile &f) {
  uint8_t b[4];
  const bool yes = f.seekSet(0) && f.read(b, 4) == 4 && get_u32(b) == BGC_MAGIC;
  f.seekSet(0);
  return yes;
}

const char* BGCodeReader::open(SdFile &f) {
  file = &f;
  file_size = f.fileSize();
  failed = false;

  uint8_t b[BGC_FILE_HEADER_SIZE];
  if (!f.seekSet(0) || !read_bytes(b, BGC_FILE_HEADER_SIZE) || get_u32(b) != BGC_MAGIC) return "Not a binary G-code file";
  if (get_u32(b + 4) != BGC_VERSION) return "Unsupported version";
  const uint16_t checksum = get_u16(b + 8);
  if (checksum > BGC_CHECKSUM_CRC32) return "Unsupported checksum";
  has_crc = checksum == BGC_CHECKSUM_CRC32;

  // Walk the block headers. The G-code blocks come last and must all be read the same way.
  uint32_t block_pos = BGC_FILE_HEADER_SIZE;
  bool gcode = false;
  total = 0;
  while (block_pos < file_size) {
    bgc_header_t h;
    hal.watchdog_refresh();   // A large file has thousands of blocks
    if (!f.seekSet(block_pos) || !read_header(h)) return "Read error";
    if (h.type > BGC_THUMBNAIL) return "Encrypted or unknown block";
    if (h.type == BGC_GCODE) {
      if (!read_bytes(b, 2)) return "Read error";
      if (!gcode) {
        compression = h.compression;
        encoding = get_u16(b);
        first_block = block_pos;
        gcode = true;
        if (compression == BGC_COMPRESS_DEFLATE) return "Deflate isn't supported";
        if (compression > BGC_COMPRESS_HEATSHRINK_12_4) return "Unknown compression";
        if (encoding > BGC_ENCODE_MEATPACK_COMMENTS) return "Unknown encoding";
      }
      else if (h.compression != compression || get_u16(b) != encoding)
        return "G-code blocks differ";
      total += h.usize;
    }
    else if (gcode)
      return "Block after the G-code";
    const uint32_t next_pos = next_block_pos(block_pos, h);
    if (next_pos <= block_pos) return "Bad block size";
    block_pos = next_pos;
  }
  if (block_pos != file_size) return "File is truncated";
  if (!gcode) return "No G-code";

  if (!load_block(first_block, 0)) return failed ? "CRC error" : "Read error";
  return nullptr;
}

// Go to the next G-code block. Return false at the end of the file or on an error.
static bool next_block() {
  bgc_header_t h;
  if (!file->seekSet(cur.file_pos) || !read_header(h)) return false;
  const uint32_t next_pos = next_block_pos(cur.file_pos, h);
  if (next_pos >= file_size) return false;
  if (!load_block(next_pos, cur.start + h.usize)) { fail("Bad G-code block"); return false; }
  return true;
}

// The next decompressed byte, or -1 at the end or on an error
static int16_t next_byte() {
  for (;;) {
    if (failed) return -1;

    if (!block_left) {
      if (!next_block()) return -1;
      continue;
    }

    if (compression == BGC_COMPRESS_NONE) {
      const int16_t c = file->read();
      if (c < 0) { fail("Read error"); return -1; }
      --block_left;
      --data_left;
      return c;
    }

    if (dec_index < dec_count) {
      --block_left;
      return dec_buf[dec_index++];
    }

    size_t count;
    heatshrink_decoder_poll(&heatshrink, dec_buf, sizeof(dec_buf), &count);
    if (count) { dec_count = count; dec_index = 0; continue; }

    // The decoder needs more input
    if (!data_left) { fail("Block is shorter than its size"); return -1; }
    uint8_t in[HEATSHRINK_STATIC_INPUT_BUFFER_SIZE];
    const uint16_t n = _MIN(data_left, sizeof(in));
    if (!read_bytes(in, n)) { fail("Read error"); return -1; }
    data_left -= n;
    heatshrink_decoder_sink(&heatshrink, in, n, &count);  // The decoder's input is empty, so it takes all of it
  }
}

int16_t BGCodeReader::get() {
  for (;;) {
    // A byte's position is passed once all its characters are out
    if (mp_count) {
      const uint8_t c = mp_buf[mp_index++];   // Unsigned, so a character of 0x80 and up is not taken for an error
      if (!--mp_count) ++pos;
      return c;
    }

    const int16_t b = next_byte();
    if (b < 0) return -1;

    if (encoding == BGC_ENCODE_NONE) { ++pos; return b; }

    meatpack.decode_byte(uint8_t(b));
    mp_count = meatpack.get_result_char(mp_buf);
    mp_index = 0;
    if (!mp_count) ++pos;  // A command or a byte that only sets up the next ones
  }
}

bool BGCodeReader::seek(const uint32_t target, const bgcode_block_t * const from/*=nullptr*/) {
  failed = false;

  // Start from the given block, the current block, or the first block
  bgcode_block_t b = { first_block, 0 };
  if (from && from->start <= target) b = *from;
  else if (cur.start <= target) b = cur;

  // Walk forward to the block holding the target
  for (;;) {
    bgc_header_t h;
    hal.watchdog_refresh();
    if (!file->seekSet(b.file_pos) || !read_header(h) || h.type != BGC_GCODE) { fail("Seek error"); return false; }
    const uint32_t next_pos = next_block_pos(b.file_pos, h);
    if (target < b.start + h.usize || next_pos >= file_size) break;
    b = { next_pos, b.start + h.usize };
  }

  if (!load_block(b.file_pos, b.start)) { fail("Seek error"); return false; }

  // Decode up to the target
  while (pos < target) if (get() < 0) return false;
  return true;
}

uint32_t BGCodeReader::position() { return pos; }
uint32_t BGCodeReader::size() { return total; }
bgcode_block_t BGCodeReader::block() { return cur; }

#endif // BINARY_GCODE
