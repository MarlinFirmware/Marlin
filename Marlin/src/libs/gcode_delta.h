/**
 * Streaming decoder for "G-code delta" data: G-code as templates and number differences. The encoder only encodes a line
 * when the decoder prints it back exactly as it was, so the decoded file is the original byte for byte.
 *
 * A line with numbers is a template (the line with each number taken out) and the differences of its numbers. X, Y and E of all
 * moves are the same three numbers for all templates. Marlin works out E from the length of the move, and a move is often like an
 * older one, so only what is left of them is in the data.
 *
 * The decoder has a memory of words, and the data writes what it wants there: the templates, which numbers they have, and which
 * widths their differences. So all of that can change without a new decoder. Nothing in this memory can make the decoder read or
 * write outside: it is not checked when it comes in, only bounded where it is used.
 *
 * The data: the byte 0xE8 (another one: another format). Then a stream of bits, the lowest first in each byte; nothing starts at a
 * whole byte. The decoder is always in a slot (0 to 31), at first in 0. The next bits are the code of an entry of its template, and
 * the entry says all of the line: the widths of the differences, which follow, and the slot of the next line.
 *
 * Memory: 476 words of 32 bits (352 in data made for little RAM), all 0 at the start.
 *   1: W, a number that moves the factor (";WIDTH:0.45")     2: its slope     3: the last difference of W
 *   4-19: 16 bits for each slot: the word where its template has its head. Slot 0 stays empty: word 0 is always 0
 *   from 20 on: constants, then templates and numbers, as the encoder likes it
 * Template: its entries, (5 * numbers + 14) / 8 bytes each, the last one first, up to the head; the head; the text before the
 *   first number, up to a whole word; then for each number a word, and the text after it, up to a whole word.
 * Head: 0: no template
 *   bit 0      a move
 *   bits 1-5   in a move: 1-2: which of its numbers is X (Y comes next); 3-5: which one is E, 7: none
 *              else: where its constants are: at word 20 + 4 * this
 *   bit 6      no move, and its one number is W
 *   bits 7-9   how many numbers, at most 5
 *   bits 10-15 bytes of text before the first one
 *   bits 16-31 up to 4 groups of entries, 4 bits each: bits 0-2: e, it has 2^e entries; bit 3: it is the last one
 * Code of an entry: a 1 for each group before its own, a 0 (not in the last group), then e bits: which one of the group. At least
 *   1 bit, and at most 31 entries.
 * Entry: bits 0-4: the slot of the next line; bits 5-6: predictor; then 5 bits for each number, the first one lowest:
 *   15 to 31   a signed difference of 32 - this many bits follows
 *   3 to 14    the difference is constant 0 to 11 of its template
 *   2          it follows in bytes: 7 bits each, the lowest first, bit 7: more; less half of what so many bits can hold; at most 5
 *   1          it is 0
 * Predictor 3: no line. Go to the slot of bits 0-4. But if that is this slot, or if this slot has no template (and so no code):
 *   0, slot                 5 bits: go to this slot
 *   1, 0, n                 11 bits: the older move is from now on n + 1 back. Not more than the decoder keeps: 1872, or 4 in data
 *                           for little RAM. Others are bad data, and free for a later format
 *   1, 1, 0 (2 bits)        the end
 *   1, 1, 1 (2 bits), at, n, n bytes     11 and 5 bits: they go into the memory, from byte `at` on
 *   1, 1, 2 or 3 (2 bits), n, text       5 bits; n characters of 7 (2) or 8 bits (3)
 * Number: bits 0-3: bytes of text after it
 *   bits 4-6   8 - its decimals - the fewest digits before the '.'
 *   bits 7-8   the fewest digits before the '.' (0: ".5")
 *   bit 12     no zeros at the end of the decimals, and no '.' without decimals (170.340 -> "170.34", 2.000 -> "2")
 *   bit 13     0: it is X, Y or E of all moves: 0 to 2 in bits 16-17     1: it is the word of the memory in bits 16-24
 *   bit 14     and that word is not used: it starts at 0 in every line (relative E)
 * Difference: in units of the last decimal. For a word of the memory: if bit 31 is not as bit 30, it is no difference, but with bit
 *   31 the other way the new value.
 * Move: X and Y are as they are, or with predictor 1 what is left after the older move (x, y), the one 4 back or what the data
 *   said; of its numbers the low 16 bits are kept, signed. What is left of its longer axis comes first (X, if they are the same): r.
 *   The other one goes along in the same direction: it is predicted as y + r * y / x, rounded to 0 (x: the longer one; x = 0: y).
 *   E is what is left after length * factor, rounded to the nearest. The length is get_length() / 2^shift, and
 *   factor = base + (W - W then) * slope / 2^16, rounded down. If E was more than 8 below that, or 8 or more above it:
 *   base = E / length if E > 0 and shift < 10; 0 if E = 0; else factor. And "W then" is W now.
 * W: as it is, or with predictor 1: what is left after the last difference of W, negative; 2: after the last difference.
 * All of this in 32 bits, more is cut off, also in the squares for the length: the encoder does the same.
 */
#pragma once
#ifndef GCODE_DELTA_MOVES
  #define GCODE_DELTA_MOVES 1872   // 4 bytes each; or 4 for data made for little RAM
#endif
#ifndef GCODE_DELTA_WORDS
  #define GCODE_DELTA_WORDS (GCODE_DELTA_MOVES > 4 ? 476 : 352)   // 4 bytes each, for the templates
#endif
#ifndef GCODE_DELTA_WRITE
  #ifdef __ARM_ARCH_6M__
    #define GCODE_DELTA_WRITE noinline       // it has too few registers for all of it at once
  #else
    #define GCODE_DELTA_WRITE always_inline
  #endif
#endif
// What is not used for every line is made small
#define GCODE_DELTA_COLD __attribute__((noinline, optimize("Os")))
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

struct GCodeDeltaTables {
  uint16_t root[49];                                                  // for i = 0 to 48: sqrt((32 + 2 * i) << 25), at most 65535
  constexpr GCodeDeltaTables() : root() {
    uint32_t v = 32768;
    for (uint32_t i = 0; i < 49; i++) {
      while (v < 65535 && uint64_t(v) * v < uint64_t(32 + 2 * i) << 25) v++;
      root[i] = v;
    }
  }
};
static constexpr GCodeDeltaTables gcode_delta_tables;

struct GCodeDelta {
  static constexpr uint32_t WORDS = GCODE_DELTA_WORDS, PAST = GCODE_DELTA_MOVES,
                            FORMAT = 0xE8,             // the first byte of the data
                            NEED = 44,                 // bytes: the longest record, and what peek() reads behind it
                            FAR = (PAST < 96 ? 1 : 512 - WORDS) + 60,      // words: how far behind mem a template can reach
                            // The longest line that any memory can give, and what copy() may write after it. Whole words: buffers in a row are aligned
                            MARGIN = (63 + 7 * (15 + 13) + 8 + 3) & ~3;
  enum : uint32_t { MOVE = 1, DRIVE = 1 << 6, TRIM = 1 << 12, OWN = 1 << 13, FRESH = 1 << 14, ZEROS = 0x30303030 };
  // A word of mem. Bad data may name others: with little RAM they become word 0, and else they are in `past`
  __attribute__((always_inline)) static uint32_t index(const uint32_t i) { const uint32_t k = i & 511; return PAST < 96 && k >= WORDS ? 0 : k; }
  enum : uint8_t { BYTES = 2, CONSTANT, WIDTH = 15 };   // in an entry: 1, 2, 3 to 14, 15 to 31
  enum : uint8_t { W = 1, SLOPE, STEP, PLACES, CONSTANTS = 20 };       // words of mem

  typedef uint32_t __attribute__((may_alias)) Word;
  // A number from 0 to 99999999 is high * 10000 + low, and its 8 digits are there as text: most differences only change the last four.
  // Others: low is the whole number, and high 0
  struct Number { uint32_t low; uint16_t high, zeros; uint32_t text[2]; };    // zeros: how many come first in text[0]

  // What is used for every line comes first: short offsets
  const uint8_t *from;           // the input: in rest, or where it came in
  uint32_t pos, stop;            // bits: where it is, and up to where a record may start
  uint8_t *o, *full;             // in the output buffer: where the next byte goes, and its end: MARGIN more bytes are there
  uint32_t at;                   // the slot of the next line
  uint32_t base, then, back, past_at;
  int32_t change[9];             // a move may name up to 9
  Number number[4];              // X, Y, E; and the one that is written now, if it is not one of these. copy_digits() reads up to 8 bytes more
  uint32_t rest[2 * NEED / 4];   // the input that waits: what is left of one packet, and the start of the next
  uint16_t size;                 // of the output buffer
  uint8_t have;                  // bytes in rest
  bool failed, ended;
  uint32_t mem[WORDS];           // rest and number are before it: entry() may read up to 192 bytes before the head of a template
  int16_t past[PAST < FAR ? FAR : PAST][2];   // and never so small that a template at the end of mem, with any sizes, goes on behind this struct

  GCODE_DELTA_COLD void reset(uint8_t * const buffer, const uint16_t bytes) {
    memset(this, 0, sizeof(*this));
    o = buffer; full = buffer + bytes; size = bytes;
    for (Number &n : number) { n.zeros = 4; n.text[0] = ZEROS; }
  }

  // Decode in[0..n). When the output buffer is full, put(size) takes it, and returns the buffer for what follows (it may
  // be the same) or nullptr on a write error. Returns false on a write error or bad data, and from then on. `back` says what
  // was bad: 0: data in another format; more than GCODE_DELTA_MOVES: it needs a decoder that keeps more moves.
  template<typename Put>
  GCODE_DELTA_COLD bool decode(const uint8_t *in, size_t n, Put &&put) {
    uint8_t * const r = reinterpret_cast<uint8_t*>(rest);
    if (!back && n) {                                  // the start
      if (*in++ == FORMAT) back = 4; else failed = true;
      n--;
    }
    while (n && !failed && !ended) {
      const uint32_t had = have;
      size_t k = had ? sizeof(rest) - had : n; if (k > n) k = n;
      if (had) { memcpy(r + had, in, k); k += had; }
      if (k >= NEED) run(had ? r : in, k, put);
      if (failed || ended) break;                      // what is left may be more than rest has room for
      uint32_t done = pos >> 3;
      if (had && done < had) { have = k - done; memmove(r, r + done, have); k -= had; }      // some of it still waits
      else if (had) { have = 0; k = done - had; }      // the input goes on where it is
      else { have = k - done; memcpy(r, in + done, have); }
      pos &= 7;
      in += k; n -= k;
    }
    return !failed;
  }

  template<typename Put>
  GCODE_DELTA_COLD void run(const uint8_t *in, const size_t n, Put &put) {
    from = in; stop = (n - NEED) * 8;
    #ifndef __ARM_FEATURE_UNALIGNED
      const uint32_t before = (uintptr_t(in) & 3) * 8;
      from -= before / 8; pos += before; stop += before;
    #endif
    do {
      lines();
      if (o >= full) {
        uint8_t * const next = put(size_t(size));
        const size_t more = o - full;
        if (next) { memcpy(next, full, more); o = next + more; full = next + size; } else failed = true;
      }
    } while (!failed && !ended && pos <= stop);
    #ifndef __ARM_FEATURE_UNALIGNED
      pos -= before;
    #endif
  }

  // The end of the data: what waits goes out. False when something is cut off
  template<typename Put>
  GCODE_DELTA_COLD bool finish(Put &&put) {
    const uint8_t zeros[NEED] = {0};
    const bool ok = decode(zeros, NEED, put) && ended;
    failed = true;
    const size_t used = size - (full - o);
    return ok && (!used || put(used));
  }

  #ifdef __ARM_FEATURE_UNALIGNED
    static constexpr int32_t PEEK = 25;
  #else
    static constexpr int32_t PEEK = 32;
  #endif
  // PEEK bits or more, from here on
  __attribute__((always_inline)) uint32_t peek(const uint32_t p) const {
    #ifdef __ARM_FEATURE_UNALIGNED
      uint32_t w; memcpy(&w, from + (p >> 3), 4); return w >> (p & 7);
    #else
      const Word *r = reinterpret_cast<const Word*>(from) + (p >> 5); const uint32_t s = p & 31; return r[0] >> s | r[1] << 1 << (31 - s);
    #endif
  }

  // The length of a move, sqrt(dx^2 + dy^2), as l / 2^shift, l < 2^16; 1 for no move. The encoder does the same
  __attribute__((always_inline)) static uint32_t get_length(const int32_t dx, const int32_t dy, uint32_t &shift) {
    uint32_t s = (uint32_t(dx) * uint32_t(dx) + uint32_t(dy) * uint32_t(dy)) | 1, sh = 0;
    #if defined(__ARM_ARCH_6M__)                       // it has no CLZ
      if (!(s >> 16)) { s <<= 16; sh = 8; }
      if (!(s >> 24)) { s <<= 8; sh += 4; }
      if (!(s >> 28)) { s <<= 4; sh += 2; }
      if (!(s >> 30)) { s <<= 2; sh += 1; }
    #else
      sh = uint32_t(__builtin_clz(s)) >> 1;
      s <<= sh * 2;
    #endif
    shift = sh;
    const uint16_t * const p = gcode_delta_tables.root + (s >> 26) - 16;
    const uint32_t a = p[0];
    return a + (((p[1] - a) * ((s >> 14) & 0xFFF)) >> 12);
  }

  // n bytes; where words need not be aligned: at least 4, and up to 3 more
  __attribute__((always_inline)) static uint8_t* copy(uint8_t *to, const uint8_t *from, const uint32_t n) {
    #ifdef __ARM_FEATURE_UNALIGNED
      uint32_t w; memcpy(&w, from, 4); memcpy(to, &w, 4);
      for (uint32_t k = 4; k < n; k += 4) { memcpy(&w, from + k, 4); memcpy(to + k, &w, 4); }
      return to + n;
    #else
      for (int32_t k = n; --k >= 0;) to[k] = from[k];
      return to + n;
    #endif
  }

  // The same, n: 0 to 8
  __attribute__((always_inline)) static uint8_t* copy_digits(uint8_t *to, const uint8_t *from, const uint32_t n) {
    #ifdef __ARM_FEATURE_UNALIGNED
      uint32_t v, w; memcpy(&v, from, 4); memcpy(&w, from + 4, 4); memcpy(to, &v, 4); memcpy(to + 4, &w, 4); return to + n;
    #else
      return copy(to, from, n);
    #endif
  }

  // Four digits as text; v < 10000
  __attribute__((always_inline)) static uint32_t to_text(const uint32_t v) {
    const uint32_t q = v * 5243 >> 19;                 // v / 100
    const uint32_t two = q | (v - q * 100) << 16, tens = (two * 103 >> 10) & 0xF000F;
    return (tens | (two - tens * 10) << 8) + ZEROS;
  }

  // More than the last four digits change. Returns where the text is. The sign, and digits before the last eight, go to o
  __attribute__((noinline)) Number* far(Number *n, uint32_t low, uint8_t *o) {
    low += n->high * 10000;
    if (low >= 100000000) {                            // or below 0
      n->low = low; n->high = 0; n->zeros = 4; n->text[0] = ZEROS;
      n = &number[3];
      if (int32_t(low) < 0) { *o++ = '-'; low = -low; }
    }
    uint32_t top = 0;
    while (low >= 100000000) { low -= 100000000; top++; }      // at most 21 times
    if (top > 9) *o++ = '0' + top / 10;
    if (top) *o++ = '0' + top % 10;
    #if defined(__ARM_ARCH_6M__)
      uint32_t high = (low >> 11) * 13421 >> 16;       // low / 10000, or 1 less
      low -= high * 10000;
      if (low >= 10000) { low -= 10000; high++; }
    #else
      const uint32_t high = low / 10000;
      low -= high * 10000;
    #endif
    n->low = low; n->high = high; n->text[0] = to_text(high);
    n->zeros = top || high >= 1000 ? 0 : high >= 100 ? 1 : high >= 10 ? 2 : high ? 3 : 4;
    this->o = o;
    return n;
  }

  // Entry k of the template with this head: its first bytes
  __attribute__((always_inline)) static uint32_t entry(const uint32_t *head, const uint32_t k, const uint32_t numbers) {
    const uint8_t * const e = reinterpret_cast<const uint8_t*>(head) - k * ((5 * numbers + 14) >> 3);
    #ifdef __ARM_FEATURE_UNALIGNED
      uint32_t w; memcpy(&w, e, 4); return w;
    #else
      const Word *r = reinterpret_cast<const Word*>(uintptr_t(e) & ~3); const uint32_t s = (uintptr_t(e) & 3) * 8; return r[0] >> s | r[1] << 1 << (31 - s);
    #endif
  }

  void lines();
  void escape(const uint32_t w, uint8_t *to);
  void write(const uint32_t *i, uint32_t head);
};
static_assert(offsetof(GCodeDelta, mem) >= 192 && 1 + 16 + 7 * 5 <= 60, "what a template can read before and behind mem");

// The text and the numbers of a line
__attribute__((GCODE_DELTA_WRITE, optimize("O2"))) inline void GCodeDelta::write(const uint32_t *i, uint32_t head) {
  uint8_t *o = this->o;
  const int32_t *d = change, * const end = d + (head >> 7 & 7);
  for (uint32_t size = head >> 10 & 63;;) {
    o = copy(o, reinterpret_cast<const uint8_t*>(i), size);
    if (d == end) break;
    i += (size + 3) >> 2;
    const uint32_t info = *i++;
    size = info & 15;
    uint32_t low = *d++;
    Number *u;
    if (info & OWN) {
      u = &number[3];
      u->high = 0; u->zeros = 4; u->text[0] = ZEROS;
      if (!(info & FRESH)) {
        uint32_t &m = mem[index(info >> 16)];
        if (int32_t(low ^ low << 1) < 0) low ^= 1U << 31; else low += m;      // a constant that is a value, or a difference
        m = low;
      }
    }
    else { u = &number[info >> 16 & 3]; low += u->low; }
    if (__builtin_expect(low >= 10000, 0)) { u = far(u, low, o); o = this->o; low = u->low; }
    u->low = low;
    u->text[1] = to_text(low);
    const uint8_t * const text = reinterpret_cast<const uint8_t*>(u->text);
    uint32_t first = u->zeros;
    if (first == 4) {
      #if defined(__ARM_ARCH_6M__)
        while (first < 8 && text[first] == '0') first++;
      #else
        if (low) first += __builtin_ctz(u->text[1] - ZEROS) >> 3; else first = 8;
      #endif
    }
    const uint32_t least = info >> 4 & 7, point = least + (info >> 7 & 3);
    if (first > least) first = least;
    o = copy_digits(o, text + first, point - first);
    if (point < 8) {
      *o++ = '.';
      o = copy_digits(o, text + point, 8 - point);
      if (info & TRIM && o[-1] == '0') {
        do o--; while (o[-1] == '0');
        if (o[-1] == '.' && (o--, first == point)) *o++ = '0';
      }
    }
  }
  this->o = o;
}

// Anything that is no line: w: the next bits, `to`: where the output goes on
GCODE_DELTA_COLD inline void GCodeDelta::escape(uint32_t w, uint8_t *to) {
  uint32_t p = pos;
  if (!(w & 1)) { at = w >> 1 & 31; p += 6; }
  else if (!(w & 2)) { back = (w >> 2 & 2047) + 1; p += 13; failed = back > PAST; }
  else {
    const uint32_t kind = w >> 2 & 3;
    w = peek(p += 4);
    if (!kind) { ended = true; return; }
    if (kind == 1) { to = reinterpret_cast<uint8_t*>(mem) + (w & 2047); w >>= 11; p += 11; }
    uint32_t k = w & 31;
    p += 5;
    if (kind != 1) o += k; else if (to + k > reinterpret_cast<uint8_t*>(mem + WORDS)) { failed = true; return; }
    const uint32_t bits = kind == 2 ? 7 : 8;
    for (; k--; p += bits) *to++ = peek(p) & ((1 << bits) - 1);
  }
  pos = p;
}

// Lines and the rest, while the input goes on up to `stop` and the output buffer is not full
__attribute__((noinline, optimize("O2"))) inline void GCodeDelta::lines() {
  while (pos <= stop && o < full) {
    uint32_t p = pos;
    const uint32_t * const t = mem + index(reinterpret_cast<const uint16_t __attribute__((may_alias))*>(mem + PLACES)[at]);
    const uint32_t head = t[0];
    uint32_t bits = peek(p), w = at | 3 << 5;
    const uint32_t numbers = head >> 7 & 7;
    if (__builtin_expect(head, 1)) {
      uint32_t group = head >> 16, k = 0;
      for (; !(group & 8); group >>= 4) {
        const uint32_t more = bits & 1;
        bits >>= 1; p++;
        if (!more) break;
        k += 1 << (group & 7);
      }
      group &= 7;
      p += group;
      k += bits & ((1 << group) - 1);
      bits >>= group;
      if (__builtin_expect(p == pos, 0)) { failed = true; return; }      // a code without bits: it could go on forever
      w = entry(t, (k & 31) + 1, numbers);
    }
    if (__builtin_expect((w & 0x60) == 0x60, 0)) {
      pos = p;
      if ((w & 31) != at) at = w & 31; else { escape(peek(p), o); if (failed || ended) return; }
      continue;
    }

    // The differences
    at = w & 31;
    int32_t *x = change, * const last = x + numbers;
    int32_t left = PEEK - (p - pos);                   // bits in `bits`
    for (uint32_t widths = w >> 7; x != last; widths >>= 5) {
      const uint32_t c = widths & 31;
      int32_t v = 0;
      if (__builtin_expect(c >= WIDTH, 1)) {
        const uint32_t width = 32 - c;
        left -= width;
        if (left < 0) { bits = peek(p); left = PEEK - width; }
        v = int32_t(bits << c) >> c;
        bits >>= width; p += width;
      }
      else if (c >= CONSTANT) v = mem[CONSTANTS - CONSTANT + c + (head >> 1 & 31) * 4];
      else if (c == BYTES) {
        left = 0;
        uint32_t half = 1, b;
        do { b = peek(p); p += 8; v += (b & 127) * half; half <<= 7; } while (b & 128 && half);
        v -= half >> 1;
      }
      *x++ = v;
    }
    pos = p;

    if (head & MOVE) {
      int32_t * const xy = change + (head >> 1 & 3);
      int32_t dx = xy[0], dy = xy[1];
      if (w & 1 << 5) {
        const int16_t * const older = past[past_at >= back ? past_at - back : past_at + PAST - back];
        const int32_t a = older[0], b = older[1];
        if (b * b > a * a) {                           // the longer axis is Y
          const int32_t first = dx;
          dx = uint32_t(dy) + int32_t(uint32_t(first) * uint32_t(a)) / b; dy = first;
        }
        else if (a) dy = uint32_t(dy) + int32_t(uint32_t(dx) * uint32_t(b)) / a;
        xy[0] = dx = uint32_t(dx) + uint32_t(a); xy[1] = dy = uint32_t(dy) + uint32_t(b);
      }
      int16_t * const now = past[past_at];
      now[0] = dx; now[1] = dy;
      past_at = past_at + 1 == PAST ? 0 : past_at + 1;
      const uint32_t e = head >> 3 & 7;
      if (e != 7) {
        uint32_t shift;
        const uint32_t length = get_length(dx, dy, shift);
        const uint32_t factor = base + (int32_t((mem[W] - then) * mem[SLOPE]) >> 16);
        const int32_t guess = ((length * factor >> shift) + 2048) >> 12, off = change[e], v = uint32_t(off) + guess;
        change[e] = v;
        if (uint32_t(off) + 8 >= 16) {
          base = factor;
          if (v > 0 && shift < 10) base = (uint32_t(v) << 12 << shift) / length;
          if (!v) base = 0;                            // or an E that stays the same is never predicted again
          then = mem[W];
        }
      }
    }
    else if (head & DRIVE) {
      uint32_t d = change[0];
      if (w & 1 << 5) d -= mem[STEP];
      if (w & 2 << 5) d += mem[STEP];
      change[0] = mem[STEP] = d;
    }

    write(t + 1, head);
  }
}
