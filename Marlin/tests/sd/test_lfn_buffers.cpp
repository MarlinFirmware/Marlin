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
 * Long filename tests against a FAT16 volume held in RAM, mounted with CardReader.
 */

#include "../test/unit_tests.h"
#include "src/inc/MarlinConfig.h"

#if ALL(HAS_MEDIA, LONG_FILENAME_WRITE_SUPPORT)

#include "src/sd/cardreader.h"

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
  uint16_t get16(const uint8_t * const p) { return p[0] | (p[1] << 8); }

  // Also drops the volume's block cache, needed after changing the disk directly
  void remount() {
    usb_serial.host_connected = false;  // Nothing reads the output, so don't let it block
    card.release();
    CardReader::changeMedia(&ramdisk);
    card.mount();
    TEST_ASSERT_TRUE_MESSAGE(card.isMounted(), "RAM disk did not mount");
  }

  void format_and_mount() {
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
    remount();
  }

  // Offsets of the 13 UTF-16 characters in a VFAT entry
  constexpr uint8_t lfn_offs[13] = { 1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30 };

  uint8_t* root_entry(const uint16_t n) { return &disk[ROOT_START * 512 + n * 32]; }

  uint8_t sfn_checksum(const uint8_t * const sfn) {
    uint8_t sum = 0;
    for (uint8_t i = 0; i < 11; ++i) sum = (sum >> 1) + (sum << 7) + sfn[i];
    return sum;
  }

  // Add an empty file to the root directory the way a PC would
  void add_host_file(const char16_t * const lname, const char (&sfn)[12]) {
    uint16_t slot = 0;
    while (root_entry(slot)[0]) ++slot;
    uint16_t len = 0;
    while (lname[len]) ++len;
    const uint8_t count = (len + 12) / 13;
    for (uint8_t seq = count; seq; --seq, ++slot) {
      uint8_t * const e = root_entry(slot);
      e[0] = seq | (seq == count ? 0x40 : 0);
      e[11] = 0x0F;
      e[13] = sfn_checksum((const uint8_t*)sfn);
      for (uint8_t i = 0; i < 13; ++i) {
        const uint16_t pos = (seq - 1) * 13 + i;
        put16(&e[lfn_offs[i]], pos < len ? lname[pos] : pos == len ? 0 : 0xFFFF);
      }
    }
    uint8_t * const e = root_entry(slot);
    memcpy(e, sfn, 11);
    e[11] = 0x20;
    remount();
  }

  // The UTF-16 long name and the 8.3 entry of the first file in the root directory
  uint16_t raw_name[20 * 13 + 1];
  uint8_t raw_sfn[11];
  void read_first_root_name() {
    memset(raw_name, 0, sizeof(raw_name));
    for (uint16_t n = 0; n < ROOT_ENTRIES; ++n) {
      const uint8_t * const e = root_entry(n);
      if (!e[0]) break;
      if (e[11] == 0x0F) {
        const uint8_t seq = e[0] & 0x1F;
        for (uint8_t i = 0; i < 13; ++i) {
          const uint16_t c = get16(&e[lfn_offs[i]]);
          if (c != 0xFFFF) raw_name[(seq - 1) * 13 + i] = c;
        }
      }
      else {
        memcpy(raw_sfn, e, 11);
        break;
      }
    }
  }

  uint16_t used_root_entries() {
    uint16_t n = 0;
    while (n < ROOT_ENTRIES && root_entry(n)[0]) ++n;
    return n;
  }

  bool can_open(const char * const name) {
    MediaFile root = CardReader::getroot(), file;
    const bool ok = file.open(&root, name, O_READ);
    if (ok) file.close();
    return ok;
  }

  bool create(const char * const name) {
    MediaFile root = CardReader::getroot(), file;
    const bool ok = file.open(&root, name, O_CREAT | O_WRITE);
    if (ok) file.close();
    return ok;
  }

  // A name of the given length, ending in ".gco": "abc...z012...abc.gco"
  template<typename T> void make_name(T * const name, const uint16_t len) {
    static const char seq[] = "abcdefghijklmnopqrstuvwxyz0123456789", ext[] = ".gco";
    for (uint16_t i = 0; i < len - 4; ++i) name[i] = seq[i % 36];
    for (uint8_t i = 0; i < 5; ++i) name[len - 4 + i] = ext[i];
  }

  // The long name of the first file in the root, read from the directory (not the sort cache)
  const char* listed_name() {
    static char longName[LONG_FILENAME_BYTES];
    MediaFile root = CardReader::getroot();
    root.rewind();
    dir_t entry;
    return root.readDir(&entry, longName) > 0 ? longName : "(none)";
  }

}

//
// Reading and matching names already on the card
//

MARLIN_TEST(lfn_open, finds_a_host_name_ignoring_case) {
  format_and_mount();
  add_host_file(u"Long_Filename.gco", "LONG_F~1GCO");
  TEST_ASSERT_TRUE(can_open("long_filename.GCO"));
}

MARLIN_TEST(lfn_open, finds_a_name_filling_its_entries) {
  format_and_mount();
  add_host_file(u"abcdefghi.gco", "ABCDEF~1GCO");                       // 13 characters
  add_host_file(u"abcdefghijklmnopqrstuv.gco", "ABCDEF~2GCO");          // 26 characters
  TEST_ASSERT_TRUE(can_open("abcdefghi.gco"));
  TEST_ASSERT_TRUE(can_open("abcdefghijklmnopqrstuv.gco"));
}

// The card name uses one VFAT entry more than the longest name this build keeps
MARLIN_TEST(lfn_open, longer_card_name_does_not_overflow) {
  format_and_mount();
  char16_t hostName[LONG_FILENAME_CHARS + 14];
  make_name(hostName, LONG_FILENAME_CHARS + 13);
  add_host_file(hostName, "ABCDEF~1GCO");
  char name[LONG_FILENAME_CHARS + 1];
  make_name(name, LONG_FILENAME_CHARS);
  TEST_ASSERT_FALSE(can_open(name));
}

MARLIN_TEST(lfn_open, does_not_match_a_prefix) {
  format_and_mount();
  add_host_file(u"long_filename.gcode", "LONG_F~1GCO");
  TEST_ASSERT_FALSE(can_open("long_filename.gco"));
}

//
// Writing names
//

MARLIN_TEST(lfn_write, accepts_the_longest_name) {
  format_and_mount();
  char name[LONG_FILENAME_CHARS + 1];
  make_name(name, LONG_FILENAME_CHARS);
  TEST_ASSERT_TRUE(create(name));
  TEST_ASSERT_EQUAL_STRING(name, listed_name());
  TEST_ASSERT_TRUE(can_open(name));
}

MARLIN_TEST(lfn_write, rejects_a_name_too_long_to_read_back) {
  format_and_mount();
  char name[LONG_FILENAME_CHARS + 2];
  make_name(name, LONG_FILENAME_CHARS + 1);
  TEST_ASSERT_FALSE(create(name));
  TEST_ASSERT_EQUAL(0, used_root_entries());
}

#if ENABLED(UTF_FILENAME_SUPPORT)

  MARLIN_TEST(lfn_write, utf8_is_stored_as_utf16) {
    format_and_mount();
    static const char name[] = u8"Pièce_über_Ж.gco";
    TEST_ASSERT_TRUE(create(name));
    read_first_root_name();
    static const char16_t expect[] = u"Pièce_über_Ж.gco";
    TEST_ASSERT_EQUAL_HEX16_ARRAY((const uint16_t*)expect, raw_name, COUNT(expect));
    TEST_ASSERT_EQUAL_STRING(name, listed_name());
    TEST_ASSERT_TRUE(can_open(name));
    // Opening it again must not add another copy
    const uint16_t used = used_root_entries();
    TEST_ASSERT_TRUE(create(name));
    TEST_ASSERT_EQUAL(used, used_root_entries());
  }

  MARLIN_TEST(lfn_write, longest_two_byte_name) {
    format_and_mount();
    char name[LONG_FILENAME_BYTES] = { 0 };
    for (uint8_t i = 0; i < LONG_FILENAME_CHARS; ++i) strcat(name, u8"ä");
    TEST_ASSERT_TRUE(create(name));
    TEST_ASSERT_EQUAL_STRING(name, listed_name());
    TEST_ASSERT_TRUE(can_open(name));
  }

  // 'x.gco' fits 8.3 by length, but its accented letter must be kept as a long name
  MARLIN_TEST(lfn_write, short_non_ascii_name_gets_a_long_name) {
    format_and_mount();
    static const char name[] = u8"été.gco";
    TEST_ASSERT_TRUE(create(name));
    TEST_ASSERT_EQUAL_STRING(name, listed_name());
    read_first_root_name();
    for (uint8_t i = 0; i < 11; ++i) TEST_ASSERT_LESS_THAN(0x80, raw_sfn[i]);
  }

  // These are too long for 8.3, so they could only be stored as long names
  MARLIN_TEST(lfn_write, rejects_names_it_cannot_store) {
    format_and_mount();
    TEST_ASSERT_FALSE(create(u8"price_in_\u20AC.gco"));                 // 3-byte UTF-8
    TEST_ASSERT_FALSE(create(u8"smiling_\U0001F600.gco"));              // 4-byte UTF-8
    TEST_ASSERT_FALSE(create("not_utf8_\xE9.gco"));                     // Latin-1, not UTF-8
    TEST_ASSERT_FALSE(create("overlong_\xC0\xAF.gco"));                  // Overlong '/'
    TEST_ASSERT_FALSE(create("cut_short_\xC3"));                        // Cut short
    TEST_ASSERT_EQUAL(0, used_root_entries());
  }

  // 8.3 names from a PC can hold OEM bytes. They must still open by those bytes.
  MARLIN_TEST(lfn_open, finds_an_8_3_name_with_oem_bytes) {
    format_and_mount();
    uint8_t * const e = root_entry(0);
    memcpy(e, "T\xD3ST    GCO", 11);                                    // Not UTF-8
    e[11] = 0x20;
    uint8_t * const e2 = root_entry(1);
    memcpy(e2, "\xC3\xA9T     GCO", 11);                                // Also valid UTF-8, no lowercase
    e2[11] = 0x20;
    remount();
    TEST_ASSERT_TRUE(can_open("T\xD3ST.GCO"));
    TEST_ASSERT_TRUE(can_open("\xC3\xA9T.GCO"));
  }

#else // !UTF_FILENAME_SUPPORT

  // Without UTF support each byte is one character, U+0000 to U+00FF
  MARLIN_TEST(lfn_write, high_bytes_are_not_sign_extended) {
    format_and_mount();
    static const char name[] = "caf\xE9_long_name.gco";
    TEST_ASSERT_TRUE(create(name));
    read_first_root_name();
    TEST_ASSERT_EQUAL_HEX16(0x00E9, raw_name[3]);
    TEST_ASSERT_EQUAL_STRING(name, listed_name());
    TEST_ASSERT_TRUE(can_open(name));
  }

#endif // !UTF_FILENAME_SUPPORT

// Names alike in their first characters get the same 8.3 start. Each 8.3 name must still be unique.
MARLIN_TEST(lfn_write, short_names_are_unique) {
  format_and_mount();
  constexpr uint8_t count = 60;
  char name[24];
  for (uint8_t n = 0; n < count; ++n) {
    sprintf(name, "same_start_name_%02u.gco", n);
    TEST_ASSERT_TRUE_MESSAGE(create(name), name);
  }
  for (uint8_t n = 0; n < count; ++n) {
    sprintf(name, "same_start_name_%02u.gco", n);
    TEST_ASSERT_TRUE_MESSAGE(can_open(name), name);
  }
  // Collect the 8.3 entries and compare each with the others
  const uint8_t *sfn[count];
  uint8_t found = 0;
  for (uint16_t e = 0; e < ROOT_ENTRIES && root_entry(e)[0]; ++e)
    if (root_entry(e)[11] != 0x0F && found < count) sfn[found++] = root_entry(e);
  TEST_ASSERT_EQUAL(count, found);
  for (uint8_t i = 0; i < count; ++i)
    for (uint8_t j = i + 1; j < count; ++j)
      TEST_ASSERT_FALSE_MESSAGE(memcmp(sfn[i], sfn[j], 11) == 0, "Two files share an 8.3 name");
}

//
// Directories longer than 256 entries
//

namespace {
  // 23 characters: 2 VFAT entries and the 8.3 entry. The number comes first so the 8.3 names differ.
  void numbered_name(char * const name, const uint16_t n) {
    sprintf(name, "%03u_directory_entry.gco", n);
  }

  // Create 'count' files in 'dir' and check each one opens and is listed in order
  void fill_directory(MediaFile &dir, const uint16_t count) {
    char name[24];
    for (uint16_t n = 0; n < count; ++n) {
      numbered_name(name, n);
      MediaFile file;
      TEST_ASSERT_TRUE_MESSAGE(file.open(&dir, name, O_CREAT | O_WRITE), name);
      file.close();
    }
    for (uint16_t n = 0; n < count; ++n) {
      numbered_name(name, n);
      MediaFile file;
      TEST_ASSERT_TRUE_MESSAGE(file.open(&dir, name, O_READ), name);
      file.close();
    }
    dir.rewind();
    dir_t entry;
    char longName[LONG_FILENAME_BYTES];
    for (uint16_t n = 0; n < count; ++n) {
      TEST_ASSERT_GREATER_THAN(0, dir.readDir(&entry, longName));
      numbered_name(name, n);
      TEST_ASSERT_EQUAL_STRING(name, longName);
    }
  }
}

// 100 files take 300 entries. The ones past entry 255 must not land back at the start.
MARLIN_TEST(lfn_write, root_past_256_entries) {
  format_and_mount();
  MediaFile root = CardReader::getroot();
  fill_directory(root, 100);
  TEST_ASSERT_EQUAL(300, used_root_entries());
}

// A folder grows a one-sector cluster (16 entries) at a time
MARLIN_TEST(lfn_write, folder_past_256_entries) {
  format_and_mount();
  MediaFile root = CardReader::getroot(), dir;
  TEST_ASSERT_TRUE(dir.mkdir(&root, "folder"));
  fill_directory(dir, 100);
  dir.close();
}

//
// Long name for an 8.3 path
//

#if ENABLED(LONG_FILENAME_HOST_SUPPORT)

  namespace {
    // Make /<folder>/<file> and return the file's 8.3 path
    void make_nested(char * const shortPath, const char * const folder, const char * const file) {
      MediaFile root = CardReader::getroot(), dir, item;
      TEST_ASSERT_TRUE(dir.mkdir(&root, folder));
      TEST_ASSERT_TRUE(item.open(&dir, file, O_CREAT | O_WRITE));
      char dos[SHORT_FILENAME_BYTES];
      shortPath[0] = '/';
      TEST_ASSERT_TRUE(dir.getDosName(dos));
      strcpy(shortPath + 1, dos);
      strcat(shortPath, "/");
      TEST_ASSERT_TRUE(item.getDosName(dos));
      strcat(shortPath, dos);
      item.close();
      dir.close();
    }
  }

  MARLIN_TEST(lfn_long_path, gets_the_name_of_a_nested_file) {
    format_and_mount();
    char shortPath[MAXPATHNAMELENGTH], longName[64];
    make_nested(shortPath, "folder_with_long_name", "file_with_long_name.gco");
    TEST_ASSERT_GREATER_THAN(SHORT_FILENAME_BYTES, strlen(shortPath));
    const char * const before = strdup(shortPath);
    card.getLongPath(longName, shortPath, sizeof(longName));
    TEST_ASSERT_EQUAL_STRING("file_with_long_name.gco", longName);
    TEST_ASSERT_EQUAL_STRING(before, shortPath);                        // Input is unchanged
    free((void*)before);
  }

  MARLIN_TEST(lfn_long_path, uses_the_short_name_when_there_is_no_long_one) {
    format_and_mount();
    TEST_ASSERT_TRUE(create("PLAIN.GCO"));
    char longName[64];
    card.getLongPath(longName, "/PLAIN.GCO", sizeof(longName));
    TEST_ASSERT_EQUAL_STRING("PLAIN.GCO", longName);
  }

  MARLIN_TEST(lfn_long_path, is_empty_for_a_missing_path) {
    format_and_mount();
    TEST_ASSERT_TRUE(create("some_long_name.gco"));
    char longName[64] = "stale";
    card.getLongPath(longName, "/NOSUCH~1/FILE.GCO", sizeof(longName));
    TEST_ASSERT_EQUAL_STRING("", longName);
  }

  MARLIN_TEST(lfn_long_path, clips_to_the_buffer) {
    format_and_mount();
    char shortPath[MAXPATHNAMELENGTH], longName[9];
    make_nested(shortPath, "folder_with_long_name", "file_with_long_name.gco");
    card.getLongPath(longName, shortPath, sizeof(longName));
    TEST_ASSERT_EQUAL_STRING("file_wit", longName);
  }

#endif // LONG_FILENAME_HOST_SUPPORT

//
// Names cached for sorting
//

#if ALL(SDCARD_SORT_ALPHA, SDSORT_CACHE_NAMES, UTF_FILENAME_SUPPORT)

  // Two files, so the sort runs. Return the cached name of the one sorted at 'index'.
  const char* sorted_name(const int16_t index) {
    card.cdroot();                                                      // Re-sort
    card.selectFileByIndexSorted(index);
    return card.longFilename;
  }

  MARLIN_TEST(lfn_sort_cache, keeps_all_the_characters_it_has_room_for) {
    format_and_mount();
    char name[LONG_FILENAME_BYTES] = "zz";                              // 'zz' + 10 accented letters = 26 bytes
    for (uint8_t i = 0; i < 10; ++i) strcat(name, u8"\u00E4");
    strcat(name, ".gco");
    TEST_ASSERT_TRUE(create(name));
    TEST_ASSERT_TRUE(create("b.gco"));
    TEST_ASSERT_EQUAL_STRING(name, sorted_name(1));
  }

  MARLIN_TEST(lfn_sort_cache, does_not_cut_a_character_in_half) {
    format_and_mount();
    char16_t hostName[42] = u"a";
    for (uint8_t i = 1; i <= 40; ++i) hostName[i] = u'\u00E4';
    hostName[41] = 0;
    add_host_file(hostName, "A~1     GCO");
    TEST_ASSERT_TRUE(create("b.gco"));
    char expect[LONG_FILENAME_BYTES] = "a";
    while (strlen(expect) + 2 <= SORTED_LONGNAME_STORAGE - 1) strcat(expect, u8"\u00E4");
    TEST_ASSERT_EQUAL_STRING(expect, sorted_name(0));
  }

#endif

//
// Two copies of one directory, as CardReader's root and workDir are
//

MARLIN_TEST(sd_dir, a_copy_sees_the_directory_grow) {
  format_and_mount();
  MediaFile root = CardReader::getroot(), dir, file;
  TEST_ASSERT_TRUE(dir.mkdir(&root, "GROW"));
  MediaFile copy = dir;

  // 40 files through 'dir': the folder grows from one 16-entry cluster to three
  char name[13];
  for (uint8_t i = 0; i < 40; ++i) {
    sprintf(name, "F%02u.GCO", i);
    TEST_ASSERT_TRUE_MESSAGE(file.open(&dir, name, O_CREAT | O_WRITE), "File could not be created");
    file.close();
  }

  // The copy lists them all
  uint8_t listed = 0;
  dir_t entry;
  char longName[LONG_FILENAME_BYTES];
  copy.rewind();
  while (copy.readDir(&entry, longName) > 0) if (entry.name[0] == 'F') ++listed;
  TEST_ASSERT_EQUAL_MESSAGE(40, listed, "The copy doesn't list every file");

  // The copy finds the last file, and adds a file without overwriting any
  TEST_ASSERT_TRUE_MESSAGE(file.open(&copy, "F39.GCO", O_READ), "The copy can't find the last file");
  file.close();
  TEST_ASSERT_TRUE(file.open(&copy, "NEW.GCO", O_CREAT | O_WRITE));
  file.close();
  for (uint8_t i = 0; i < 40; ++i) {
    sprintf(name, "F%02u.GCO", i);
    TEST_ASSERT_TRUE_MESSAGE(file.open(&dir, name, O_READ), "A file was overwritten");
    file.close();
  }
  TEST_ASSERT_TRUE(file.open(&dir, "NEW.GCO", O_READ));
  file.close();
}

#endif // HAS_MEDIA && LONG_FILENAME_WRITE_SUPPORT
