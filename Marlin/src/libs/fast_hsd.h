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
  // noinline, and pointers instead of indexes: the loop state fits in registers. Inlined into its caller
  // it spilled to the stack, which is in uncached RAM on the STM32H7.
  __attribute__((noinline))
  size_t decode(const uint8_t *in, size_t inlen, uint8_t *out, size_t outcap, size_t *used) {
    // All state in locals: out[] is uint8_t, so the compiler must assume every store to it may change
    // the members, and reloads them per byte.
    const uint8_t *ip = in, * const iend = in + inlen;
    uint8_t *op = out, * const oend = out + outcap;
    uint32_t a = acc, nb = nbits, cl = copy_left, co = copy_off;
    uint8_t hp = hpos;
    uint8_t * const h = hist;
    for (;;) {
      if (cl) {                           // a copy: as much as fits
        uint32_t n = oend - op;
        if (n > cl) n = cl;
        cl -= n;
        while (n--) { const uint8_t c = h[uint8_t(hp - co)]; *op++ = c; h[hp++] = c; }
        if (cl) break;                    // output full
      }
      if (op >= oend) break;
      while (nb <= 24 && ip < iend) { a |= uint32_t(*ip++) << (24 - nb); nb += 8; }
      if (nb < 9) break;                  // not even a literal: wait for input
      if (a & 0x80000000u) {              // literal
        const uint8_t c = uint8_t(a >> 23);
        a <<= 9; nb -= 9;
        *op++ = c; h[hp++] = c;
      }
      else {                              // copy
        if (nb < 13) break;
        co = ((a >> 23) & 0xFF) + 1;      // 1..256; uint8_t(hp - 256) == hp, the oldest byte, as intended
        cl = ((a >> 19) & 0x0F) + 1;
        a <<= 13; nb -= 13;
      }
    }
    acc = a; nbits = uint8_t(nb); hpos = hp; copy_left = uint8_t(cl); copy_off = uint8_t(co);
    *used = ip - in;
    return op - out;
  }
};
