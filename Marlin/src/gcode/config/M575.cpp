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
#include "../queue.h"

static uint32_t baud_now[NUM_SERIAL] = {
  BAUDRATE
  OPTARG(HAS_MULTI_SERIAL, BAUDRATE_2)
  #ifdef SERIAL_PORT_3
    , BAUDRATE_3
  #endif
};
static uint32_t baud_old[NUM_SERIAL];   // The rate to go back to, for a port with a trial rate. Otherwise 0.
static millis_t baud_trial_end;

#if HAS_M575_RX_DMA
  static bool dma_trial;
  static millis_t dma_trial_end;
#endif

static millis_t get_trial_end() { return millis() + SEC_TO_MS(_MAX(parser.value_ushort(), 1)); }

static void set_baud(const uint8_t port, const uint32_t baud) {
  switch (port) {
    case 0: {
      TERN_(HAS_M575_RX_DMA, const bool dma = MYSERIAL1.rx_dma);
      MYSERIAL1.end(); MYSERIAL1.begin(baud);
      TERN_(HAS_M575_RX_DMA, MYSERIAL1.setRxDma(dma));
    } break;
    #if HAS_MULTI_SERIAL
      case 1: MYSERIAL2.end(); MYSERIAL2.begin(baud); break;
      #ifdef SERIAL_PORT_3
        case 2: MYSERIAL3.end(); MYSERIAL3.begin(baud); break;
      #endif
    #endif
  }
  baud_now[port] = baud;

  // Drop an unfinished line: bytes received at a wrong rate would spoil the next command
  queue.serial_state[port].count = 0;
  queue.serial_state[port].input_state = 0;
}

/**
 * Go back to the old rate on every port with a trial rate not confirmed in time,
 * and to reception by interrupt at the end of a DMA trial.
 * Called from manage_inactivity().
 */
void GcodeSuite::M575_check_trial(const millis_t ms) {
  #if HAS_M575_RX_DMA
    if (dma_trial && ELAPSED(ms, dma_trial_end)) {
      dma_trial = false;
      MYSERIAL1.setRxDma(false);
      SERIAL_ECHO_MSG("Serial RX DMA trial over");
    }
  #endif

  if (PENDING(ms, baud_trial_end)) return;
  for (uint8_t i = 0; i < NUM_SERIAL; ++i)
    if (baud_old[i]) set_baud(i, baud_old[i]);
  for (uint8_t i = 0; i < NUM_SERIAL; ++i)
    if (baud_old[i]) {
      SERIAL_ECHO_MSG(" Serial ", AS_DIGIT(i), " baud rate trial not confirmed, back to ", baud_old[i]);
      baud_old[i] = 0;
    }
}

/**
 * M575 - Change serial baud rate
 *
 *   P<index>    - Serial port index. Omit for all.
 *   B<baudrate> - Baud rate (bits per second)
 *   T<seconds>  - Trial: go back to the old rate if 'M575 C' is not executed within this time.
 *                 So a host can try a fast rate, and not lose the printer if the link does not work at it.
 *   C           - Confirm the trial rate
 *
 * With SERIAL_PORT 3 on STM32H7:
 *   D<bool>     - Receive by DMA (1) or by interrupt (0) on that port
 *   T<seconds>  - With D1: go back to the interrupt after this time. 'M575 D1' without T keeps the DMA on.
 */
void GcodeSuite::M575() {
  #if HAS_M575_RX_DMA
    if (parser.seen('D')) {
      const bool on = parser.value_bool();
      MYSERIAL1.setRxDma(on);
      SERIAL_ECHO_MSG("Serial RX DMA ", on ? "on" : "off");
      dma_trial = on && parser.seenval('T');
      if (dma_trial) dma_trial_end = get_trial_end();
      return;
    }
  #endif

  if (parser.seen_test('C')) {
    for (uint8_t i = 0; i < NUM_SERIAL; ++i)
      if (baud_old[i]) {
        baud_old[i] = 0;
        SERIAL_ECHO_MSG(" Serial ", AS_DIGIT(i), " baud rate ", baud_now[i], " confirmed");
      }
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
    case 115200: case 250000: case 500000: case 1000000:
    #ifndef __AVR__   // AVR can't make most of these
      case 2000000: case 3000000: case 4000000: case 5000000: case 6000000: case 8000000:
    #endif
    {
      SERIAL_FLUSH();

      const int8_t port = parser.intval('P', -99);
      const bool trial = parser.seenval('T');
      if (trial) baud_trial_end = get_trial_end();

      for (uint8_t i = 0; i < NUM_SERIAL; ++i)
        if (port == -99 || port == i) {
          if (!trial) baud_old[i] = 0;
          else if (!baud_old[i]) baud_old[i] = baud_now[i];   // A second trial keeps the last good rate
          set_baud(i, baud);
        }

      for (uint8_t i = 0; i < NUM_SERIAL; ++i)
        if (port == -99 || port == i)
          SERIAL_ECHO_MSG(" Serial ", AS_DIGIT(i), " baud rate set to ", baud);

    } break;
    default: SERIAL_ECHO_MSG("?(B)aud rate implausible.");
  }
}

#endif // BAUD_RATE_GCODE
