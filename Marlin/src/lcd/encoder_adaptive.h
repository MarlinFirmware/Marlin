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
 * Encoder decoder for contacts that drop out, made from 1 MHz recordings of a worn encoder.
 *
 * An open contact always reads open. A closed one can drop out thousands of times while it slides, for up to some ms.
 * So "closed" is always true, but "open" is only true once it lasted a while with no closed moment at all. That while
 * follows the speed, as a share of the time of the last cycle.
 *
 * The knob can rest with both contacts closed or both open, so the direction comes from the order of the contacts.
 * On the way to "both open" the one that opens first gives it, on the way to "both closed" the one that closes first.
 * If both changed between two calls, the direction stays the same.
 *
 * PULSES is ENCODER_PULSES_PER_STEP. With 4 there is one detent per cycle, else two.
 */
#include <stdint.h>

template<uint8_t PULSES>
class AdaptiveEncoder {
  static constexpr uint32_t OPEN_MIN_US = 1000, OPEN_MAX_US = 10000,  // An opening must last 1/8 of the last cycle, in these limits
                            STOP_MIN_US = 60000, STOP_MAX_US = 150000,// See click()
                            POLL_US = 1000,                           // Longest time between two calls
                            LONG_US = 1000000,                        // Older times are not compared, because micros() wraps
                            REST_US = 500000,                         // After this long without a click the knob rests
                            SETTLE_US = 100000;                       // At power-on only find out how it rests, for this long
  static constexpr int8_t REVERSE_CLICKS = 4;                         // See click()

  struct Contact {
    bool rising, open, was_open;    // Reads open now / open for real / has been open for real
    uint32_t start, opened, closed; // (us) This opening's start / the last real opening's start and end
  } c[2] = {};

  bool started = false, settling = true, both_open = false, rest_open = false;
  int8_t first_closed = -1, last_dir = 0, reversed = 0;
  uint32_t first_call = 0, last_click = 0, last_both_open = 0,
           cycle = LONG_US,         // (us) Time of the last cycle
           interval = LONG_US;      // (us) Time between clicks in this direction, smoothed

  static uint32_t limit(const uint32_t v, const uint32_t lo, const uint32_t hi) { return v < lo ? lo : v > hi ? hi : v; }

  /**
   * The knob came to "both open" or "both closed". Return the pulses to count.
   *
   * To turn back a hand must stop first, so the first click the other way comes later than the rhythm so far. One that
   * comes sooner is likely false, and then it takes some in a row to believe it. The ones before are dropped, not
   * counted later, because the menu must not jump.
   */
  int8_t click(const int8_t d, const uint32_t now) {
    if (settling || !d) return 0;
    const uint32_t since = now - last_click;
    last_click = now;
    if (d == last_dir)
      interval = since < LONG_US ? (interval + since) / 2 : LONG_US;
    else {
      if (last_dir && since < limit(interval + interval / 2, STOP_MIN_US, STOP_MAX_US) && ++reversed < REVERSE_CLICKS) return 0;
      interval = LONG_US;
    }
    last_dir = d; reversed = 0;
    if (PULSES == 4) return both_open == rest_open ? 4 * d : 0;       // Only the detent, never between two
    return 2 * d;
  }

public:
  /**
   * Call every ms or more often. Return the pulses since the last call, positive when contact 1 leads.
   *  open   : The contact reads open now.
   *  dipped : It was closed at some moment since the last call, if the hardware can tell.
   */
  int8_t update(const bool (&open)[2], const bool (&dipped)[2], const uint32_t now) {
    if (!started) {
      started = true; first_call = now;
      if (open[0] && open[1]) {
        both_open = true;
        for (Contact &k : c) { k.rising = k.open = k.was_open = true; k.start = k.opened = now; }
      }
    }
    if (settling && now - first_call > SETTLE_US) settling = false;

    for (uint8_t i = 0; i < 2; i++) {
      Contact &k = c[i];
      if (dipped[i] || !open[i]) {
        if (k.open) { k.open = false; k.closed = now; }
        k.rising = false;
      }
      if (open[i] && !k.rising) { k.rising = true; k.start = now; }
    }

    if (PULSES == 4 && now - last_click > REST_US && c[0].open == c[1].open) rest_open = both_open;

    int8_t pulses = 0;

    if (both_open) {
      if (first_closed < 0 && !(c[0].open && c[1].open)) first_closed = c[0].open ? 1 : c[1].open ? 0 : last_dir > 0;
      if (first_closed >= 0 && !c[0].open && !c[1].open) {
        both_open = false;
        pulses += click(first_closed ? 1 : -1, now);
      }
    }

    for (uint8_t i = 0; i < 2; i++) {
      Contact &k = c[i], &other = c[1 - i];
      if (!k.rising || k.open) continue;

      const uint32_t since = now - last_both_open;
      if (now - k.start < limit((since > cycle ? since : cycle) / 8, OPEN_MIN_US, OPEN_MAX_US)) continue;
      k.open = k.was_open = true; k.opened = k.start;

      if (both_open) {
        if (other.open) first_closed = -1;            // It closed and came back
      }
      else if (other.open || (other.was_open && now - other.closed < LONG_US
        && int32_t(other.closed - k.opened) >= -int32_t(POLL_US) && int32_t(k.opened - other.opened) > 0)
      ) {
        both_open = true;
        first_closed = other.open ? -1 : 1 - i;       // At high speed the first one may be closed again by now
        cycle = since < LONG_US ? since : LONG_US;
        last_both_open = now;
        const uint32_t age = now - k.opened, other_age = now - other.opened;
        pulses += click(age == other_age ? last_dir : ((other_age > age) == (i == 0)) ? 1 : -1, now);
      }
    }
    return pulses;
  }
};
