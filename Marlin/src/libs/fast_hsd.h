/**
 * Fast streaming decoder for heatshrink data (window 2^W, lookahead 2^L), as made by
 * heatshrink or by ESP3D's fast_lzss. About 10x faster than the generic heatshrink decoder:
 * it reads bits from a 32-bit accumulator instead of one at a time.
 *
 * Format: tag bit 1 + 8 bits = a literal byte; tag bit 0 + W bits (offset-1) + L bits (length-1)
 * = copy from earlier output. Bits are MSB first. Output before the start reads as zeros.
 *
 * W and L are given when a stream starts; the history holds 2^MAX_W bytes, so any W up to MAX_W works.
 */
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>

template<uint8_t MAX_W>
struct FastHSD {
  static_assert(MAX_W >= 4 && MAX_W <= 15, "heatshrink windows are 4 to 15 bits");
  static constexpr uint32_t SIZE = 1u << MAX_W, MASK = SIZE - 1;

  // The window and lookahead this decoder takes: a copy token (1 + W + L bits) must fit in the
  // 25 bits there are at least after a refill.
  static constexpr bool fits(const uint8_t w, const uint8_t l) { return w >= 4 && w <= MAX_W && l >= 3 && l < w && 1 + w + l <= 25; }

  uint8_t hist[SIZE];  // the last 2^MAX_W output bytes, a ring
  uint32_t hpos;       // where the next output byte goes in hist (masked when used)
  uint32_t nbits;      // bits waiting in acc (top-aligned)
  uint32_t copy_left;  // a copy that did not fit in the output yet
  uint32_t copy_off;
  uint32_t acc;
  uint8_t wbits, lbits;

  void reset(const uint8_t w, const uint8_t l) { memset(this, 0, sizeof(*this)); wbits = w; lbits = l; }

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
    uint32_t a = acc, nb = nbits, cl = copy_left, co = copy_off, hp = hpos;
    const uint32_t w = wbits, l = lbits, copy_bits = 1 + w + l, wmask = (1u << w) - 1, lmask = (1u << l) - 1;
    uint8_t * const h = hist;
    for (;;) {
      if (cl) {                           // a copy: as much as fits
        uint32_t n = oend - op;
        if (n > cl) n = cl;
        cl -= n;
        while (n--) { const uint8_t c = h[(hp - co) & MASK]; *op++ = c; h[hp++ & MASK] = c; }
        if (cl) break;                    // output full
      }
      if (op >= oend) break;
      while (nb <= 24 && ip < iend) { a |= uint32_t(*ip++) << (24 - nb); nb += 8; }
      if (nb < 9) break;                  // not even a literal: wait for input
      if (a & 0x80000000u) {              // literal
        const uint8_t c = uint8_t(a >> 23);
        a <<= 9; nb -= 9;
        *op++ = c; h[hp++ & MASK] = c;
      }
      else {                              // copy
        if (nb < copy_bits) break;
        co = ((a >> (31 - w)) & wmask) + 1;   // 1..2^w; before the start the ring holds zeros
        cl = ((a >> (31 - w - l)) & lmask) + 1;
        a <<= copy_bits; nb -= copy_bits;
      }
    }
    acc = a; nbits = nb; hpos = hp; copy_left = cl; copy_off = co;
    *used = ip - in;
    return op - out;
  }
};
