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

#include "../../inc/MarlinConfig.h"

#if ENABLED(BAUD_RATE_GCODE)

#include "../gcode.h"

/**
 * M575 - Change serial baud rate
 *
 *   P<index>    - Serial port index. Omit for all.
 *   B<baudrate> - Baud rate (bits per second)
 */
static uint32_t baud_now = BAUDRATE, baud_old = BAUDRATE;
static millis_t baud_trial_end = 0;   // 0 = no trial running

static void baud_trial_start(const uint16_t secs, const uint32_t baud) {
  baud_old = baud_now;
  baud_trial_end = millis() + SEC_TO_MS(_MAX(secs, 1)) + 1;
  baud_now = baud;
}

// Called from the main loop: undo a trial rate that was not confirmed in time
#if SERIAL1_RX_DMA
  static millis_t dma_trial_end = 0;  // M575 D1 T<s>: DMA reception goes back off at this time
#endif

void baud_trial_check() {
  #if SERIAL1_RX_DMA
    if (dma_trial_end && ELAPSED(millis(), dma_trial_end)) {
      dma_trial_end = 0;
      MYSERIAL1.setRxDma(false);
      SERIAL_ECHO_MSG("Serial RX DMA trial over");
    }
  #endif
  if (!baud_trial_end || PENDING(millis(), baud_trial_end)) return;
  baud_trial_end = 0;
  baud_now = baud_old;
  MYSERIAL1.end(); MYSERIAL1.begin(baud_old);
  #if HAS_MULTI_SERIAL
    MYSERIAL2.end(); MYSERIAL2.begin(baud_old);
    #ifdef SERIAL_PORT_3
      MYSERIAL3.end(); MYSERIAL3.begin(baud_old);
    #endif
  #endif
  SERIAL_ECHO_MSG("Baud rate trial not confirmed, back to ", baud_old);
}

void GcodeSuite::M575() {
  #if SERIAL1_RX_DMA
    if (parser.seen('D')) {   // D1: the first port receives by DMA; D0: by interrupt (the default after a restart, without SERIAL_RX_DMA_AT_START)
      const bool on = parser.value_bool();
      SERIAL_ECHO_MSG("Serial RX DMA ", MYSERIAL1.setRxDma(on) ? (on ? "on" : "off") : "not possible");
      // T<seconds>: back off by itself after that time; "M575 D1" again without T keeps it on
      dma_trial_end = (on && parser.seenval('T')) ? millis() + SEC_TO_MS(parser.value_ushort()) : 0;
      return;
    }
  #endif
  if (parser.seen_test('C')) {   // confirm a trial rate
    if (baud_trial_end) { baud_trial_end = 0; SERIAL_ECHO_MSG("Baud rate ", baud_now, " confirmed"); }
    return;
  }
  int32_t baud = parser.ulongval('B');
  switch (baud) {
    case   24:
    case   96:
    case  192:
    case  384:
    case  576:
    case 1152: baud *= 100; break;
    case  250:
    case  500: baud *= 1000; break;
    case   19: baud = 19200; break;
    case   38: baud = 38400; break;
    case   57: baud = 57600; break;
    case  115: baud = 115200; break;
  }
  switch (baud) {
    case 2400: case 9600: case 19200: case 38400: case 57600:
    case 115200: case 250000: case 500000: case 1000000: case 2000000: case 3000000: case 4000000:
    case 5000000: case 6000000: case 8000000: {
      SERIAL_FLUSH();
      // T<seconds>: trial. Without "M575 C" within that time, every port goes back to the old rate.
      // A host can try a fast rate and can never lose the printer if the link does not work at it.
      if (parser.seenval('T')) baud_trial_start(parser.value_ushort(), baud);

      const int8_t port = parser.intval('P', -99);
      const bool set1 = (port == -99 || port == 0);
      if (set1) { MYSERIAL1.end(); MYSERIAL1.begin(baud); }
      #if HAS_MULTI_SERIAL
        const bool set2 = (port == -99 || port == 1);
        if (set2) { MYSERIAL2.end(); MYSERIAL2.begin(baud); }
        #ifdef SERIAL_PORT_3
          const bool set3 = (port == -99 || port == 2);
          if (set3) { MYSERIAL3.end(); MYSERIAL3.begin(baud); }
        #endif
      #endif

      if (!parser.seen('T')) baud_now = baud;
      if (set1) SERIAL_ECHO_MSG(" Serial ", AS_DIGIT(0), " baud rate set to ", baud);
      #if HAS_MULTI_SERIAL
        if (set2) SERIAL_ECHO_MSG(" Serial ", AS_DIGIT(1), " baud rate set to ", baud);
        #ifdef SERIAL_PORT_3
          if (set3) SERIAL_ECHO_MSG(" Serial ", AS_DIGIT(2), " baud rate set to ", baud);
        #endif
      #endif

    } break;
    default: SERIAL_ECHO_MSG("?(B)aud rate implausible.");
  }
}

#endif // BAUD_RATE_GCODE
