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
#pragma once

/**
 * A small formatter for the strings Marlin builds for the display and host.
 * It takes the place of snprintf_P where only these are needed:
 *
 *   %d %i %u   int / unsigned, with 'l' for long. 'h' is accepted.
 *   %c         a character
 *   %s         a string in RAM
 *   %S         a string in Program Memory (the same as %s where there is no PROGMEM)
 *   %%         a percent sign
 *
 * A width may be given, with '0' to pad with zeros or '-' to pad on the right.
 * There is no precision and no floating point.
 *
 * It is used on AVR, where it keeps the larger C library formatter out of the firmware.
 * Other platforms link that formatter anyway, so there these names are the C library functions.
 */

#include <stdarg.h>
#include <stddef.h>

#if defined(__AVR__) || defined(UNIT_TEST)

  // Format into buf, writing at most size bytes with the terminating nul. Return the length written.
  int mvsnprintf_P(char * const buf, const size_t size, const char * const pfmt, va_list args);
  int msnprintf_P(char * const buf, const size_t size, const char * const pfmt, ...);

  // For a buffer the caller knows is large enough
  int msprintf_P(char * const buf, const char * const pfmt, ...);

#else

  #define mvsnprintf_P vsnprintf_P
  #define msnprintf_P  snprintf_P
  #define msprintf_P   sprintf_P

#endif
