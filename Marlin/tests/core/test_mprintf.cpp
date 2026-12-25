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

#include "../test/unit_tests.h"
#include "src/core/mprintf.h"
#include "src/libs/duration_t.h"

#include <limits.h>

// Format with msnprintf_P and with snprintf, and expect the same string.
// When the result fits, expect the same length too.
#define EXPECT_SAME(SIZE, FMT, V...) do{ \
    char ref[96], got[96]; \
    const int rl = snprintf(ref, SIZE, FMT, ##V), gl = msnprintf_P(got, SIZE, FMT, ##V); \
    TEST_ASSERT_EQUAL_STRING(ref, got); \
    TEST_ASSERT_EQUAL(int(strlen(got)), gl); \
    if (rl < int(SIZE)) TEST_ASSERT_EQUAL(rl, gl); \
  }while(0)

static const size_t sizes[] = { 1, 2, 3, 5, 8, 12, 21, 64 };

MARLIN_TEST(mprintf, integers) {
  const int values[] = { 0, 1, -1, 9, 10, -42, 99, 100, 999, -1000, 12345, 32767, -32768, INT_MAX, INT_MIN };
  for (const size_t size : sizes) for (const int v : values) {
    EXPECT_SAME(size, "%d", v);
    EXPECT_SAME(size, "%i", v);
    EXPECT_SAME(size, "%3i", v);
    EXPECT_SAME(size, "%03i", v);
    EXPECT_SAME(size, "%02d", v);
    EXPECT_SAME(size, "%-4d|", v);
    EXPECT_SAME(size, "%10d", v);
    EXPECT_SAME(size, "%011d", v);
    EXPECT_SAME(size, "a%db", v);
    EXPECT_SAME(size, "%d/%d", v, 7);
    EXPECT_SAME(size, "%u", unsigned(v));
    EXPECT_SAME(size, "%03u", unsigned(v));
    EXPECT_SAME(size, "%-5u|", unsigned(v));
  }
}

MARLIN_TEST(mprintf, longs) {
  const long values[] = { 0, 1, -1, 59, 3600, 86400, -99999, 2147483647L, -2147483647L - 1, LONG_MAX, LONG_MIN };
  for (const size_t size : sizes) for (const long v : values) {
    EXPECT_SAME(size, "%ld", v);
    EXPECT_SAME(size, "%5ld", v);
    EXPECT_SAME(size, "%05ld", v);
    EXPECT_SAME(size, "%-6ld|", v);
    EXPECT_SAME(size, "%lu", (unsigned long)v);
    EXPECT_SAME(size, "%lus", (unsigned long)v);
  }
}

MARLIN_TEST(mprintf, strings_and_chars) {
  const char * const strs[] = { "", "a", "E0", "Heating", "A somewhat longer status message here" };
  for (const size_t size : sizes) {
    for (const char * const s : strs) {
      EXPECT_SAME(size, "%s", s);
      EXPECT_SAME(size, "[%s]", s);
      EXPECT_SAME(size, "%10s|", s);
      EXPECT_SAME(size, "%-10s|", s);
      EXPECT_SAME(size, "%s: %s", s, "tail");
    }
    EXPECT_SAME(size, "%c", 'A');
    EXPECT_SAME(size, "E%c ", '1');
    EXPECT_SAME(size, "%3c|", 'x');
    EXPECT_SAME(size, "%-3c|", 'x');
    EXPECT_SAME(size, "100%%");
    EXPECT_SAME(size, "plain text");
  }
}

// A string in Program Memory
MARLIN_TEST(mprintf, pgm_string) {
  char got[32];
  TEST_ASSERT_EQUAL(11, msnprintf_P(got, sizeof(got), PSTR("%S %i/%i"), PSTR("Probing"), 3, 9));
  TEST_ASSERT_EQUAL_STRING("Probing 3/9", got);
}

// The buffer is never written past its size, and is always terminated
MARLIN_TEST(mprintf, bounds) {
  char buf[8];
  memset(buf, 'x', sizeof(buf));
  TEST_ASSERT_EQUAL(3, msnprintf_P(buf, 4, PSTR("%d"), 123456));
  TEST_ASSERT_EQUAL_STRING("123", buf);
  TEST_ASSERT_EQUAL('x', buf[4]);
  TEST_ASSERT_EQUAL(0, msnprintf_P(buf, 0, PSTR("abc")));
  TEST_ASSERT_EQUAL_STRING("123", buf);
  TEST_ASSERT_EQUAL(0, msnprintf_P(buf, sizeof(buf), PSTR("")));
  TEST_ASSERT_EQUAL_STRING("", buf);
}

MARLIN_TEST(mprintf, duration) {
  char buf[32];
  TEST_ASSERT_EQUAL_STRING("59s", duration_t(59).toString(buf));
  TEST_ASSERT_EQUAL_STRING("1m 10s", duration_t(70).toString(buf));
  TEST_ASSERT_EQUAL_STRING("1d 1h 1m 1s", duration_t(90061UL).toString(buf));
  TEST_ASSERT_EQUAL_STRING("1y 0d 0h 0m 5s", duration_t(31536005UL).toString(buf));
  TEST_ASSERT_EQUAL(5, duration_t(754).toDigital(buf));
  TEST_ASSERT_EQUAL_STRING("12'34", buf);
  TEST_ASSERT_EQUAL(5, duration_t(45240UL).toDigital(buf));
  TEST_ASSERT_EQUAL_STRING("12:34", buf);
  TEST_ASSERT_EQUAL(6, duration_t(445500UL).toDigital(buf));
  TEST_ASSERT_EQUAL_STRING("123:45", buf);
  duration_t(131580UL).toDigital(buf, true);
  TEST_ASSERT_EQUAL_STRING("1d 12:33", buf);
}
