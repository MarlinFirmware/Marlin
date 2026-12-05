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
 * Format a RAM disk as FAT32, then mount it with CardReader and use it.
 */

#include "../test/unit_tests.h"
#include "src/inc/MarlinConfig.h"

#if ENABLED(MEDIA_FORMAT)

#include "src/sd/cardreader.h"
#include "src/sd/format.h"

#include <string.h>

namespace {

  // Just big enough for FAT32 with 512-byte clusters after the 4 MiB partition offset
  constexpr uint32_t TOTAL_SECTORS = 8192 + 70000;

  uint8_t disk[TOTAL_SECTORS * 512];
  uint32_t disk_sectors = TOTAL_SECTORS;  // Reported size, to test media that's too small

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
      if (block >= disk_sectors) return false;
      memcpy(dst, &disk[block * 512], 512);
      return true;
    }
    bool writeBlock(const uint32_t block, const uint8_t * const src) override {
      if (block >= disk_sectors) return false;
      memcpy(&disk[block * 512], src, 512);
      return true;
    }
    uint32_t cardSize() override { return disk_sectors; }
    bool isReady() override { return true; }
    void idle() override {}
  } ramdisk;

  uint16_t get16(const uint32_t at) { return disk[at] | (disk[at + 1] << 8); }
  uint32_t get32(const uint32_t at) { return get16(at) | (uint32_t(get16(at + 2)) << 16); }

  // The working buffer is the volume's block cache on a printer, and idle() can run code that
  // reads a block into it, such as a mount when media is inserted. Overwrite it in every idle.
  uint8_t buffer[512];
  uint16_t idle_calls;
  void count_idle() { ++idle_calls; memset(buffer, 0x5A, sizeof(buffer)); }

  // Fill the disk with junk, as a used card would be, and format it
  FSTR_P format_junk_disk(const uint32_t sectors) {
    card.release();
    memset(disk, 0xA5, sizeof(disk));
    disk_sectors = sectors;
    idle_calls = 0;
    return format_fat32(&ramdisk, buffer, count_idle);
  }

  void mount() {
    usb_serial.host_connected = false;  // Nothing reads the output, so don't let it block
    CardReader::changeMedia(&ramdisk);
    card.mount();
  }

}

MARLIN_TEST(format, writes_a_fat32_partition) {
  TEST_ASSERT_NULL(format_junk_disk(TOTAL_SECTORS));
  TEST_ASSERT_GREATER_THAN(0, idle_calls);

  // Partition table: one FAT32 partition from 4 MiB to the end
  TEST_ASSERT_EQUAL_HEX16(0xAA55, get16(510));
  TEST_ASSERT_EQUAL_HEX8(0x0C, disk[446 + 4]);
  TEST_ASSERT_EQUAL(8192, get32(446 + 8));
  TEST_ASSERT_EQUAL(TOTAL_SECTORS - 8192, get32(446 + 12));
  for (uint16_t i = 446 + 16; i < 510; ++i) TEST_ASSERT_EQUAL_HEX8(0, disk[i]);  // No other partitions

  // Boot sector and its backup
  const uint32_t boot = 8192 * 512;
  TEST_ASSERT_EQUAL_HEX16(0xAA55, get16(boot + 510));
  TEST_ASSERT_EQUAL(512, get16(boot + 11));
  TEST_ASSERT_EQUAL(1, disk[boot + 13]);                   // 512-byte clusters at this size
  TEST_ASSERT_EQUAL(0, get16(boot + 17));                  // No fixed root directory: FAT32
  TEST_ASSERT_EQUAL(2, get32(boot + 44));                  // Root directory cluster
  TEST_ASSERT_EQUAL_MEMORY(&disk[boot], &disk[boot + 6 * 512], 512);

  // FSInfo: every cluster free except the root directory's
  const uint32_t fatBlocks = get32(boot + 36),
                 clusters = (TOTAL_SECTORS - 8192 - 32 - 2 * fatBlocks);
  TEST_ASSERT_GREATER_OR_EQUAL(65525, clusters);
  TEST_ASSERT_GREATER_OR_EQUAL(clusters + 2, fatBlocks * 128);     // The FAT covers every cluster
  TEST_ASSERT_EQUAL_HEX32(0x41615252, get32(boot + 512));
  TEST_ASSERT_EQUAL(clusters - 1, get32(boot + 512 + 488));

  // Both FATs: reserved entries, the root directory's end of chain, then free
  for (uint8_t f = 0; f < 2; ++f) {
    const uint32_t fat = (8192 + 32 + f * fatBlocks) * 512;
    TEST_ASSERT_EQUAL_HEX32(0x0FFFFFF8, get32(fat));
    TEST_ASSERT_EQUAL_HEX32(0x0FFFFFFF, get32(fat + 4));
    TEST_ASSERT_EQUAL_HEX32(0x0FFFFFFF, get32(fat + 8));
    for (uint32_t i = 12; i < fatBlocks * 512; i += 4) TEST_ASSERT_EQUAL_HEX32(0, get32(fat + i));
  }

  // The root directory is empty
  const uint32_t root = (8192 + 32 + 2 * fatBlocks) * 512;
  for (uint16_t i = 0; i < 512; ++i) TEST_ASSERT_EQUAL_HEX8(0, disk[root + i]);
}

MARLIN_TEST(format, mounts_and_takes_files) {
  TEST_ASSERT_NULL(format_junk_disk(TOTAL_SECTORS));
  mount();
  TEST_ASSERT_TRUE_MESSAGE(card.isMounted(), "Formatted RAM disk did not mount");

  // Write a file and read it back
  static const char text[] = "G28\nG1 X10 Y10\n";
  MediaFile root = CardReader::getroot(), file;
  TEST_ASSERT_TRUE(file.open(&root, "after_format.gco", O_CREAT | O_WRITE));
  TEST_ASSERT_EQUAL(int(sizeof(text)), file.write(text, sizeof(text)));
  file.close();

  char back[sizeof(text)] = { 0 };
  TEST_ASSERT_TRUE(file.open(&root, "after_format.gco", O_READ));
  TEST_ASSERT_EQUAL(int(sizeof(text)), file.read(back, sizeof(back)));
  file.close();
  TEST_ASSERT_EQUAL_STRING(text, back);
}

MARLIN_TEST(format, refuses_media_too_small_for_fat32) {
  TEST_ASSERT_NOT_NULL(format_junk_disk(8192 + 60000));
  TEST_ASSERT_EQUAL_HEX8(0xA5, disk[0]);                   // Nothing was written
  TEST_ASSERT_EQUAL_HEX8(0xA5, disk[8192 * 512]);
}

#endif // MEDIA_FORMAT
