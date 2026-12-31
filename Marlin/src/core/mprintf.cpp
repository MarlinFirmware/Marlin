/**
 * Marlin 3D Printer Firmware
 * Copyright (c) 2026 MarlinFirmware [https://github.com/MarlinFirmware/Marlin]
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

#include "../inc/MarlinConfig.h"

#if defined(__AVR__) || defined(UNIT_TEST)

#include "mprintf.h"

int mvsnprintf_P(char * const buf, const size_t size, PGM_P pfmt, va_list args) {
  if (!size) return 0;
  char *p = buf;
  const char * const end = buf + size - 1;  // Where the nul goes when the buffer is full

  char c;
  while ((c = pgm_read_byte(pfmt++))) {
    char num[3 * sizeof(long) + 1];   // Room for any long with its sign. num[0] is kept for a single character.
    const char *s = num;
    uint8_t len = 1, width = 0;
    bool left = false, zero = false, is_long = false, pgm = false;

    if (c == '%') {
      // Flags, width and length
      for (;;) {
        c = pgm_read_byte(pfmt++);
        if (c == '-') left = true;
        else if (c == '0' && !width) zero = true;
        else if (c >= '0' && c <= '9') width = width * 10 + (c - '0');
        else if (c == 'l') is_long = true;
        else if (c != 'h') break;
      }

      switch (c) {
        case 'c': c = char(va_arg(args, int)); break;
        case 'S': pgm = true; // fall through
        case 's':
          s = va_arg(args, const char *);
          len = pgm ? strlen_P(s) : strlen(s);
          break;
        case 'd': case 'i': case 'u': {
          unsigned long v;
          bool neg = false;
          if (c == 'u')
            v = is_long ? va_arg(args, unsigned long) : va_arg(args, unsigned int);
          else {
            const long sv = is_long ? va_arg(args, long) : va_arg(args, int);
            neg = sv < 0;
            v = neg ? -(unsigned long)sv : sv;
          }
          // Zero padding is done with extra digits, so the sign stays in front
          const int8_t min_digits = (zero && !left) ? int8_t(width < sizeof(num) - 1 ? width : sizeof(num) - 1) - neg : 1;
          char *q = num + sizeof(num);
          int8_t digits = 0;
          do { *--q = '0' + v % 10; v /= 10; } while (++digits < min_digits || v);
          if (neg) *--q = '-';
          s = q;
          len = num + sizeof(num) - q;
        } break;
      }
    }
    num[0] = c;   // An ordinary character, %c, "%%", or anything unknown as itself (not used by a string or number)

    if (!left) for (; width > len; --width) if (p < end) *p++ = ' ';
    for (uint8_t i = 0; i < len; ++i) if (p < end) *p++ = pgm ? pgm_read_byte(s + i) : s[i];
    for (; width > len; --width) if (p < end) *p++ = ' ';
  }

  *p = '\0';
  return p - buf;
}

int msnprintf_P(char * const buf, const size_t size, PGM_P const pfmt, ...) {
  va_list args;
  va_start(args, pfmt);
  const int len = mvsnprintf_P(buf, size, pfmt, args);
  va_end(args);
  return len;
}

int msprintf_P(char * const buf, PGM_P const pfmt, ...) {
  va_list args;
  va_start(args, pfmt);
  const int len = mvsnprintf_P(buf, 0xFF, pfmt, args);
  va_end(args);
  return len;
}

#endif // __AVR__ || UNIT_TEST
