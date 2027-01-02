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
 * Binary G-code (.bgcode) reader tests, with the files on a FAT16 volume held in RAM.
 */

#include "../test/unit_tests.h"
#include "src/inc/MarlinConfig.h"

#if ENABLED(BINARY_GCODE)

#include "src/sd/cardreader.h"
#include "src/libs/crc32.h"
#include "src/libs/heatshrink/heatshrink_decoder.h"

#include <string.h>

namespace {

  // FAT16: boot sector, one FAT, 512 root entries, 5000 one-sector clusters
  constexpr uint32_t FAT_SECTORS = 20, ROOT_ENTRIES = 512,
                     ROOT_START = 1 + FAT_SECTORS,
                     TOTAL_SECTORS = ROOT_START + ROOT_ENTRIES / 16 + 5000;

  uint8_t disk[TOTAL_SECTORS * 512];

  class RamDisk : public DiskIODriver {
  public:
    bool init(const uint8_t, const pin_t) override { return true; }
    bool readCSD(csd_t * const) override { return false; }
    bool readStart(const uint32_t) override { return false; }
    bool readData(uint8_t * const) override { return false; }
    bool readStop() override { return false; }
    bool writeStart(const uint32_t, const uint32_t) override { return false; }
    bool writeData(const uint8_t*) override { return false; }
    bool writeStop() override { return false; }
    bool readBlock(const uint32_t block, uint8_t * const dst) override {
      if (block >= TOTAL_SECTORS) return false;
      memcpy(dst, &disk[block * 512], 512);
      return true;
    }
    bool writeBlock(const uint32_t block, const uint8_t * const src) override {
      if (block >= TOTAL_SECTORS) return false;
      memcpy(&disk[block * 512], src, 512);
      return true;
    }
    uint32_t cardSize() override { return TOTAL_SECTORS; }
    bool isReady() override { return true; }
    void idle() override {}
  } ramdisk;

  void put16(uint8_t * const p, const uint16_t v) { p[0] = v & 0xFF; p[1] = v >> 8; }
  void put32(uint8_t * const p, const uint32_t v) { put16(p, v & 0xFFFF); put16(p + 2, v >> 16); }

  void format_and_mount() {
    usb_serial.host_connected = false;  // Nothing reads the output, so don't let it block
    card.release();
    memset(disk, 0, sizeof(disk));
    put16(&disk[11], 512);            // Bytes per sector
    disk[13] = 1;                     // Sectors per cluster
    put16(&disk[14], 1);              // Reserved sectors
    disk[16] = 1;                     // FAT count
    put16(&disk[17], ROOT_ENTRIES);
    put16(&disk[19], TOTAL_SECTORS);
    put16(&disk[22], FAT_SECTORS);
    put16(&disk[512], 0xFFF8);
    put16(&disk[514], 0xFFFF);
    CardReader::changeMedia(&ramdisk);
    card.mount();
    TEST_ASSERT_TRUE_MESSAGE(card.isMounted(), "RAM disk did not mount");
  }

  //
  // Build a binary G-code file in memory
  //
  enum : uint16_t { FILE_METADATA, GCODE, SLICER_METADATA, PRINTER_METADATA, PRINT_METADATA, THUMBNAIL };
  enum : uint16_t { COMPRESS_NONE, COMPRESS_DEFLATE, COMPRESS_HEATSHRINK_11_4, COMPRESS_HEATSHRINK_12_4 };

  uint8_t image[4096];
  uint16_t image_len;

  void start_file(const uint32_t version=1, const uint16_t checksum=1) {
    memcpy(image, "GCDE", 4);
    put32(&image[4], version);
    put16(&image[8], checksum);
    image_len = 10;
  }

  // Add a block with a CRC. Return the offset of its data.
  uint16_t add_block(const uint16_t type, const char * const data, const uint16_t compression=COMPRESS_NONE, const uint16_t encoding=0) {
    const uint16_t start = image_len, len = strlen(data);
    put16(&image[image_len], type);
    put16(&image[image_len + 2], compression);
    put32(&image[image_len + 4], len);
    image_len += 8;
    if (compression != COMPRESS_NONE) { put32(&image[image_len], len); image_len += 4; }
    const uint8_t params = type == THUMBNAIL ? 6 : 2;
    memset(&image[image_len], 0, params);
    put16(&image[image_len], encoding);
    image_len += params;
    const uint16_t data_pos = image_len;
    memcpy(&image[image_len], data, len);
    image_len += len;
    put32(&image[image_len], crc32(0, &image[start], image_len - start));
    image_len += 4;
    return data_pos;
  }

  // Store a file on the card and open it for printing. Return true if it opened.
  bool open_file(const uint8_t * const data, const uint16_t len) {
    format_and_mount();
    card.openFileWrite("TEST.BGC");
    TEST_ASSERT_TRUE_MESSAGE(card.isFileOpen(), "Test file not created");
    card.write((void*)data, len);
    card.closefile();
    card.openFileRead("TEST.BGC");
    return card.isFileOpen();
  }
  bool open_image() { return open_file(image, image_len); }

  // Read G-code from the open file until it ends or fails
  char text[1024];
  uint16_t read_all() {
    uint16_t n = 0;
    while (n < sizeof(text) - 1 && !card.eof()) {
      const int16_t c = card.get();
      if (c < 0) break;
      text[n++] = c;
    }
    text[n] = '\0';
    return n;
  }

  const char block1[] = "G28\nG1 X10 Y10\n",
             block2[] = "G1 X20 Y20\nM400\nG1 X30 Y30\n",
             block3[] = "M84\n",
             all_blocks[] = "G28\nG1 X10 Y10\nG1 X20 Y20\nM400\nG1 X30 Y30\nM84\n";

  // Metadata, a thumbnail, then three plain G-code blocks
  void three_block_file() {
    start_file();
    add_block(PRINTER_METADATA, "printer_model=Test\n");
    add_block(THUMBNAIL, "picture");
    add_block(GCODE, block1);
    add_block(GCODE, block2);
    add_block(GCODE, block3);
  }

  // The same G-code as PrusaSlicer writes it: heatshrink 12/4, MeatPack with comments
  const char sample_text[] =
    "; test file\n"
    "G28\n"
    "G1 X10.5 Y20 E0.123 F1500\n"
    "M104 S200 ; heat\n"
    "G1 X0 Y0\n"
    "G1 X10 Y10 E1.5\n"
    "G1 X20 Y10 E2.25\n"
    "M84\n";
  const uint8_t sample_hs12_meatpack_comments[] = {
    0x47, 0x43, 0x44, 0x45, 0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1A, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x50, 0x72, 0x6F, 0x64, 0x75, 0x63, 0x65, 0x72, 0x3D, 0x4D, 0x61, 0x72,
    0x6C, 0x69, 0x6E, 0x20, 0x62, 0x67, 0x63, 0x6F, 0x64, 0x65, 0x2E, 0x70, 0x79, 0x0A, 0x03, 0x3E,
    0x39, 0x15, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x75, 0xD3, 0xBD, 0x08,
    0x04, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0xC8, 0x61, 0xEA, 0x02, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x4B, 0xB8, 0x7F, 0xE7, 0x01, 0x00, 0x03, 0x00,
    0x52, 0x00, 0x00, 0x00, 0x57, 0x00, 0x00, 0x00, 0x02, 0x00, 0xFF, 0xFF, 0xFF, 0x7B, 0xF9, 0xDF,
    0xFE, 0xE9, 0x65, 0xFF, 0xDC, 0xEE, 0x9F, 0xBB, 0x37, 0xFE, 0xD3, 0x6C, 0xE7, 0xD9, 0x65, 0xBC,
    0x88, 0xEF, 0xAE, 0x03, 0x5A, 0xFD, 0xD6, 0x60, 0x5F, 0xBA, 0x2E, 0x82, 0x43, 0xB3, 0x8F, 0xD1,
    0xA0, 0xBC, 0x08, 0xFD, 0x36, 0x81, 0xFB, 0xA9, 0xC0, 0xB6, 0x00, 0x27, 0x2B, 0x45, 0x97, 0xFF,
    0x61, 0xBA, 0x43, 0x23, 0xBE, 0xBD, 0x84, 0x3E, 0xB2, 0x00, 0x52, 0x80, 0xFE, 0xEB, 0x30, 0x1F,
    0xDD, 0x17, 0x43, 0xC5, 0x8E, 0xFA, 0xE0, 0x40, 0x09, 0x4D, 0x15, 0x4A, 0x19, 0x8F, 0xA6, 0xF1,
    0x00, 0x9A, 0xDC, 0xD7, 0x09
  };

  // Heatshrink 11/4 and MeatPack, which drops the comments
  const char sample_text_no_comments[] =
    "G28\n"
    "G1 X10.5 Y20 E0.123 F1500\n"
    "M104 S200\n"
    "G1 X0 Y0\n"
    "G1 X10 Y10 E1.5\n"
    "G1 X20 Y10 E2.25\n"
    "M84\n";
  const uint8_t sample_hs11_meatpack[] = {
    0x47, 0x43, 0x44, 0x45, 0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1A, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x50, 0x72, 0x6F, 0x64, 0x75, 0x63, 0x65, 0x72, 0x3D, 0x4D, 0x61, 0x72,
    0x6C, 0x69, 0x6E, 0x20, 0x62, 0x67, 0x63, 0x6F, 0x64, 0x65, 0x2E, 0x70, 0x79, 0x0A, 0x03, 0x3E,
    0x39, 0x15, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x75, 0xD3, 0xBD, 0x08,
    0x04, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0xC8, 0x61, 0xEA, 0x02, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x4B, 0xB8, 0x7F, 0xE7, 0x01, 0x00, 0x02, 0x00,
    0x3A, 0x00, 0x00, 0x00, 0x3D, 0x00, 0x00, 0x00, 0x01, 0x00, 0xFF, 0xFF, 0xFF, 0x72, 0xDE, 0x44,
    0x77, 0xD7, 0x01, 0xAD, 0x7E, 0xEB, 0x30, 0x2F, 0xDD, 0x17, 0x41, 0x21, 0xD9, 0xC7, 0xE8, 0xD0,
    0x5E, 0x04, 0x7E, 0x9B, 0x40, 0xFD, 0xD4, 0xE0, 0x5C, 0x08, 0xEF, 0xAF, 0x61, 0x0F, 0xAC, 0xC3,
    0x00, 0x70, 0xBF, 0x75, 0x98, 0x0F, 0xEE, 0x8B, 0xA1, 0xE2, 0xC7, 0x7D, 0x70, 0x20, 0x09, 0x4D,
    0x15, 0x4A, 0x19, 0x8F, 0xA6, 0xF1, 0x00, 0xE7, 0x6F, 0xD8, 0x0F
  };

  // "G1 X1 Y1\nG1 X2 Y2\nG1 X3 Y3\nG1 X4 Y4\n" compressed with heatshrink 8/4, as binary file transfer sends it
  const char transfer_text[] = "G1 X1 Y1\nG1 X2 Y2\nG1 X3 Y3\nG1 X4 Y4\n";
  const uint8_t transfer_hs8[] = {
    0xA3, 0xCC, 0x64, 0x15, 0x80, 0x10, 0xD6, 0x66, 0x30, 0xA0, 0x41, 0xCC, 0x81, 0x03, 0x32, 0x04,
    0x24, 0xCC, 0x10, 0x33, 0x30, 0x42, 0x4D, 0x01, 0x03, 0x34, 0x85, 0x00
  };

} // namespace

MARLIN_TEST(bgcode, crc32_check_value) {
  TEST_ASSERT_EQUAL_HEX32(0xCBF43926, crc32(0, "123456789", 9));
  TEST_ASSERT_EQUAL_HEX32(0xCBF43926, crc32(crc32(0, "1234", 4), "56789", 5));
  TEST_ASSERT_EQUAL_HEX32(0, crc32(0, "", 0));
}

MARLIN_TEST(bgcode, blocks_read_in_order) {
  three_block_file();
  TEST_ASSERT_TRUE(open_image());
  TEST_ASSERT_EQUAL(strlen(all_blocks), card.getFileSize());
  TEST_ASSERT_EQUAL(0, card.getIndex());
  read_all();
  TEST_ASSERT_EQUAL_STRING(all_blocks, text);
  TEST_ASSERT_TRUE(card.eof());
  TEST_ASSERT_EQUAL(-1, card.get());
}

MARLIN_TEST(bgcode, seek_to_a_position) {
  three_block_file();
  TEST_ASSERT_TRUE(open_image());

  // Into the second block, then back into the first, then to the last
  const uint16_t in2 = strlen(block1) + 11, in1 = 4, in3 = strlen(block1) + strlen(block2);
  card.setIndex(in2);
  TEST_ASSERT_EQUAL(in2, card.getIndex());
  read_all();
  TEST_ASSERT_EQUAL_STRING(&all_blocks[in2], text);

  card.setIndex(in1);
  read_all();
  TEST_ASSERT_EQUAL_STRING(&all_blocks[in1], text);

  card.setIndex(in3);
  read_all();
  TEST_ASSERT_EQUAL_STRING(block3, text);
}

MARLIN_TEST(bgcode, seek_from_a_saved_block) {
  three_block_file();
  TEST_ASSERT_TRUE(open_image());

  // Save a position in the second block, as M808 L does
  const uint16_t marker = strlen(block1) + 11;
  card.setIndex(marker);
  const bgcode_block_t block = card.getBlock();
  TEST_ASSERT_EQUAL(strlen(block1), block.start);

  read_all();
  card.setIndex(marker, &block);
  TEST_ASSERT_EQUAL(marker, card.getIndex());
  read_all();
  TEST_ASSERT_EQUAL_STRING(&all_blocks[marker], text);
}

#if ENABLED(BINARY_GCODE_VERIFY_CRC)

  MARLIN_TEST(bgcode, crc_error_stops_at_the_block) {
    start_file();
    add_block(GCODE, block1);
    const uint16_t data2 = add_block(GCODE, block2);
    add_block(GCODE, block3);
    image[data2 + 3] ^= 0x01;
    TEST_ASSERT_TRUE(open_image());
    read_all();
    TEST_ASSERT_EQUAL_STRING(block1, text);   // All of the good block, none of the bad one
    TEST_ASSERT_FALSE(card.eof());
    TEST_ASSERT_EQUAL(-1, card.get());
  }

  MARLIN_TEST(bgcode, crc_error_in_first_block_fails_open) {
    start_file();
    const uint16_t data1 = add_block(GCODE, block1);
    image[data1] ^= 0x01;
    TEST_ASSERT_FALSE(open_image());
  }

#endif

MARLIN_TEST(bgcode, rejects_files_it_cannot_print) {
  // Deflate
  start_file();
  add_block(GCODE, block1, COMPRESS_DEFLATE);
  TEST_ASSERT_FALSE(open_image());

  // Blocks compressed differently
  start_file();
  add_block(GCODE, block1);
  add_block(GCODE, block2, COMPRESS_HEATSHRINK_12_4);
  TEST_ASSERT_FALSE(open_image());

  // Blocks encoded differently
  start_file();
  add_block(GCODE, block1);
  add_block(GCODE, block2, COMPRESS_NONE, 1);
  TEST_ASSERT_FALSE(open_image());

  // An unknown (or encrypted) block type
  start_file();
  add_block(THUMBNAIL + 1, "key");
  add_block(GCODE, block1);
  TEST_ASSERT_FALSE(open_image());

  // No G-code
  start_file();
  add_block(PRINTER_METADATA, "printer_model=Test\n");
  TEST_ASSERT_FALSE(open_image());

  // A newer version, and an unknown checksum type
  start_file(2);
  add_block(GCODE, block1);
  TEST_ASSERT_FALSE(open_image());
  start_file(1, 2);
  add_block(GCODE, block1);
  TEST_ASSERT_FALSE(open_image());

  // Cut short
  three_block_file();
  image_len -= 3;
  TEST_ASSERT_FALSE(open_image());
}

// A size that wraps around to the block's own offset must not loop forever
MARLIN_TEST(bgcode, rejects_wrapping_block_size) {
  three_block_file();
  put32(&image[10 + 4], 0xFFFFFFF2);  // 8 header + 2 parameters + size + 4 CRC = 2^32
  TEST_ASSERT_FALSE(open_image());
}

MARLIN_TEST(bgcode, file_without_checksums) {
  start_file(1, 0);
  const char * const blocks[] = { block1, block2, block3 };
  for (const char * const b : blocks) {
    const uint16_t len = strlen(b);
    put16(&image[image_len], GCODE);
    put16(&image[image_len + 2], COMPRESS_NONE);
    put32(&image[image_len + 4], len);
    put16(&image[image_len + 8], 0);
    memcpy(&image[image_len + 10], b, len);
    image_len += 10 + len;
  }
  TEST_ASSERT_TRUE(open_image());
  read_all();
  TEST_ASSERT_EQUAL_STRING(all_blocks, text);
}

MARLIN_TEST(bgcode, heatshrink_12_meatpack_with_comments) {
  TEST_ASSERT_TRUE(open_file(sample_hs12_meatpack_comments, sizeof(sample_hs12_meatpack_comments)));
  read_all();
  TEST_ASSERT_EQUAL_STRING(sample_text, text);
  TEST_ASSERT_TRUE(card.eof());
}

// MeatPack passes characters it can't pack through whole. Those of 0x80 and up are not errors.
MARLIN_TEST(bgcode, meatpack_characters_above_127) {
  start_file();
  add_block(GCODE, "\xFF\xFF\xFB" "\xFF" ";\xC3" "\xFF" "\xA9\n", COMPRESS_NONE, 1);
  TEST_ASSERT_TRUE(open_image());
  TEST_ASSERT_EQUAL(4, read_all());
  TEST_ASSERT_EQUAL_STRING(";\xC3\xA9\n", text);
  TEST_ASSERT_TRUE(card.eof());
}

MARLIN_TEST(bgcode, heatshrink_11_meatpack) {
  TEST_ASSERT_TRUE(open_file(sample_hs11_meatpack, sizeof(sample_hs11_meatpack)));
  read_all();
  TEST_ASSERT_EQUAL_STRING(sample_text_no_comments, text);
  TEST_ASSERT_TRUE(card.eof());
}

// Binary file transfer uses the same decoder with its own 8-bit window
MARLIN_TEST(bgcode, shared_decoder_changes_window) {
  TEST_ASSERT_TRUE(open_file(sample_hs12_meatpack_comments, sizeof(sample_hs12_meatpack_comments)));
  read_all();
  card.closefile();

  TEST_ASSERT_TRUE(heatshrink_decoder_reset_window(&heatshrink, 8));
  size_t count = 0, total = 0;
  uint8_t in[sizeof(transfer_hs8)];
  memcpy(in, transfer_hs8, sizeof(in));
  heatshrink_decoder_sink(&heatshrink, in, sizeof(in), &count);
  TEST_ASSERT_EQUAL(sizeof(in), count);
  HSD_poll_res res;
  do {
    res = heatshrink_decoder_poll(&heatshrink, (uint8_t*)&text[total], sizeof(text) - total, &count);
    total += count;
  } while (res == HSDR_POLL_MORE);
  text[total] = '\0';
  TEST_ASSERT_EQUAL_STRING(transfer_text, text);

  TEST_ASSERT_FALSE(heatshrink_decoder_reset_window(&heatshrink, 13));  // Larger than the buffer

  // And back to a 12-bit file
  TEST_ASSERT_TRUE(open_file(sample_hs12_meatpack_comments, sizeof(sample_hs12_meatpack_comments)));
  read_all();
  TEST_ASSERT_EQUAL_STRING(sample_text, text);
}

#endif // BINARY_GCODE
