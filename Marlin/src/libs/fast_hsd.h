/**
 * Fast streaming decoder for heatshrink data (window 2^8, lookahead 2^4), as made by
 * heatshrink or by ESP3D's fast_lzss. About 10x faster than the generic heatshrink decoder:
 * it reads bits from a 32-bit accumulator instead of one at a time.
 *
 * Format: tag bit 1 + 8 bits = a literal byte; tag bit 0 + 8 bits (offset-1) + 4 bits (length-1)
 * = copy from earlier output. Bits are MSB first. Output before the start reads as zeros.
 */
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>

struct FastHSD {
  uint8_t hist[256];  // the last 256 output bytes, a ring indexed by a wrapping uint8_t
  uint8_t hpos;
  uint8_t nbits;      // bits waiting in acc (top-aligned)
  uint8_t copy_left;  // a copy that did not fit in the output yet
  uint8_t copy_off;
  uint32_t acc;

  void reset() { memset(this, 0, sizeof(*this)); }

  // Decode from in[0..inlen) into out[0..outcap). Stops when the input runs out (mid-token bits are
  // kept) or the output is full. *used = input bytes taken. Returns output bytes made.
  // Bits left at the very end (fewer than one token) are the encoder's padding.
  size_t decode(const uint8_t *in, size_t inlen, uint8_t *out, size_t outcap, size_t *used) {
    size_t i = 0, o = 0;
    uint32_t a = acc; uint8_t nb = nbits, hp = hpos;
    #define FHSD_REFILL() while (nb <= 24 && i < inlen) { a |= uint32_t(in[i++]) << (24 - nb); nb += 8; }
    for (;;) {
      while (copy_left && o < outcap) {   // finish a copy
        const uint8_t c = hist[uint8_t(hp - copy_off)];
        out[o++] = c; hist[hp++] = c; copy_left--;
      }
      if (o >= outcap) break;
      FHSD_REFILL();
      if (nb < 9) break;                  // not even a literal: wait for input
      if (a & 0x80000000u) {              // literal
        const uint8_t c = uint8_t(a >> 23);
        a <<= 9; nb -= 9;
        out[o++] = c; hist[hp++] = c;
      }
      else {                              // copy
        if (nb < 13) break;
        copy_off = uint8_t(((a >> 23) & 0xFF) + 1);  // 1..256; 256 wraps to 0 = the same index, as intended
        copy_left = uint8_t(((a >> 19) & 0x0F) + 1);
        a <<= 13; nb -= 13;
      }
    }
    #undef FHSD_REFILL
    acc = a; nbits = nb; hpos = hp;
    *used = i;
    return o;
  }
};
