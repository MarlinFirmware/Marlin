/**
 * Streaming decoder for "G-code delta" data: G-code as templates and number differences. The encoder only encodes a line
 * when the decoder prints it back exactly as it was, so the decoded file is the original byte for byte.
 *
 * A line with numbers is a template (the line with each number taken out) and its numbers. The numbers are kept as
 * text, and their differences are added to that text. X, Y and E of all moves are the same three numbers for all
 * templates. A move says how far E goes per length, so only what is left of E's difference is in the data. And a move is
 * often like one of the last 2048, so only what is left of that is in the data.
 *
 * The data starts with 0xE7: the lines are a stream of bits, the lowest first in each byte. Then records. The first byte of
 * each, and the count of lines, are 8 bits of the stream; what else a record has starts at the next whole byte, and ends at one.
 *   0x00-0xDF, lines     1 to 6 lines (bits 5-7: 0 to 5), or as many as the next 8 bits say (6; 0: 256), from the template in slot
 *                        (bits 0-4) on. After a line comes one of the template that this one names as its follower
 *   0xE0, slot, place, follower, text; and with numbers: formats, constants, move, layouts, constants
 *                        a new template for a slot (bits 0-4), at place * 4 in `memory`. What was there, or in this slot, is gone.
 *                        slot, bits 5-7: how many layouts. follower (bits 0-4), bit 5: a move, or with one number: it moves
 *                        the factor; bit 6: with constants; bit 7: place + 256.
 *                        text: the line up to and including '\n', each number replaced by a 0x01 byte. At most 48 bytes and 6
 *                        numbers; the other bytes + 12 for each number: at most 88; the whole record: at most 64.
 *                        constants: how many, 1 to 13; and at the end each of them, 4 bytes, the lowest first, signed: twice
 *                        its value, + 1 if it is not a difference but what the number becomes. Not for a move.
 *                        move: number X (Y comes next) + 8 * number E, 7: no E (a travel, an arc). Or 4 bytes: slope.
 *                        A layout: (5 * numbers + 9) / 8 bytes, the lowest first: bits 0-1 predictor; then 5 bits for each
 *                        number: 15 to 31: 32 - its width; 14: always 0; 1 to 13: that constant
 *   0xE1, slot + 32 * k, format   number k (from 0) of a template gets another format
 *   0xE1, 0xE0, n        the first two of E's ten digits become n: for a jump that is too big for a difference
 *   0xE8-0xEF, n         the older move is now the move (bits 0-2) * 256 + n + 1 back
 *                        (data made for little RAM: never more than 4 back)
 *   0xE2, n, n bytes     text as it is, up to 60 bytes
 *   0xFF                 nothing: the rest of this byte is not used. The end is filled up with ones
 * Format: bits 0-3 digits before the '.' (1-10; the others of the 10 are the decimals); bit 4 "trim": no zeros at the end of the
 * decimals, and no '.' without decimals (170.340 -> "170.34", 2.000 -> "2"), not with 10 digits before the '.'; bit 5 "no leading
 * zero": ".5" for 0.5; bit 6: it starts at 0 in every line (relative E); bit 7: a number of this template, else X, Y or E of all
 * moves, by the letter before it. 0xE1 does not change bit 7.
 * Line: the difference of each number to its last value, in units of its last decimal (for a number below 0: of its size).
 *   With layouts: 3 bits which one, then the signed differences in its widths. A layout that is not there: bytes follow (at any
 *   bit), as without layouts: 7 bits each, the lowest first, bit 7: more; less half of what so many bits can hold.
 * In a layout of a move X and Y are as they are, or with a predictor (not 0) what is left after an older move (x, y): the one 4 back,
 *   or what 0xE8 says; of its numbers the low 16 bits are kept, signed. What is left of its longer axis comes first (X, if they are
 *   the same): r. The other one goes along in the same direction: it is predicted as y + r * y / x, rounded to 0 (x: the longer one;
 *   r * y in 32 bits, signed; x = 0: y).
 *   And E is the difference to length * factor. In bytes the differences are as they are.
 *   All of this in 32 bits, more is cut off, also in the squares for the length (a move of 65.536 mm or more with 3 decimals gets a
 *   wrong one, but the same in the encoder). Length: get_length() / 2^shift; length * factor is rounded to the nearest.
 *   Then, if E's difference is more than 8 below length * factor, or 8 or more above it: if it is 0, factor = 0; if E grows, and shift < 10,
 *   factor = E's difference / length; and base = factor.
 * A template whose one number moves the factor (";WIDTH:0.45"): this number starts at 0. Its predictor: 1: its last difference; 2: the
 *   same, negative. After it: factor = base + (the number - what it was when base was set) * slope / 2^16, rounded down.
 * At the start all numbers, the moves and the factor are 0.
 */
#pragma once
#ifndef GCODE_DELTA_MOVES
  #define GCODE_DELTA_MOVES 2048   // the last moves that are kept, 4 bytes each: 2048, or 4 for data made for little RAM
#endif
// What is not used for every line is made small
#define GCODE_DELTA_COLD __attribute__((noinline, optimize("Os")))
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

struct GCodeDeltaTables {
  uint16_t text[100];                                                 // 0 to 99 as text
  uint16_t root[49];                                                  // for i = 0 to 48: sqrt((32 + 2 * i) << 25), at most 65535
  constexpr GCodeDeltaTables() : text(), root() {
    for (int i = 0; i < 100; i++) text[i] = ('0' + i / 10) | ('0' + i % 10) << 8;
    uint32_t v = 32768;
    for (uint32_t i = 0; i < 49; i++) {
      while (v < 65535 && uint64_t(v) * v < uint64_t(32 + 2 * i) << 25) v++;
      root[i] = v;
    }
  }
};
static constexpr GCodeDeltaTables gcode_delta_tables;

struct GCodeDelta {
  static constexpr uint8_t SLOTS = 32, NUMBERS = 6, TEXT_SIZE = 48, HOLE = 0x01, DIGITS = 10, START = 0xE7;
  static constexpr uint8_t CONSTANTS = 13;                            // the most in a template
  static constexpr uint16_t MEMORY = 1088;                            // for the templates
  static constexpr size_t LONGEST = 88,                               // line; the encoder knows it too
                          RECORD = 64,                                // the longest one, without text
                          MARGIN = LONGEST + 8;                       // and what copy() may write after it

  // A template in memory: Head; a word for each layout; the info of each number; its text without the numbers; at a multiple
  // of 4 the constants and the digits of its own numbers. `move`: or where its constants are, from the start of the template.
  // Layout: bits 0-1 predictor; from bit 2 on 5 bits for each number, the first one lowest: 32 - its width
  struct Head { uint8_t follower, layouts, move, size; };             // follower: + flags; layouts: + 8 * numbers; size of the text before the first one
  enum : uint8_t { TEXT_ONLY = 0x80, MOVE = 0x40, DRIVE = 0x20 };
  // info: bits 0-7 the size of the text after the number, 8-11 its digits before the '.', flags, 16-31 where its digits are
  typedef uint32_t __attribute__((may_alias)) Word;
  enum : uint32_t { POINT = 8, TRIM = 1 << 12, NO_ZERO = 1 << 13, FRESH = 1 << 14, LAST = 1 << 15, AT = 16 };
  static constexpr uint8_t NO_CHANGE = 14;                            // in a layout with constants, instead of 32 - a width
  // A number: how many zeros come first, + MINUS; its digits as text; the last four as a number, and the four before them.
  // In the text both fours are at a multiple of 4
  struct Digits { alignas(4) uint16_t zeros; uint8_t digit[DIGITS]; uint16_t low, mid; };
  static constexpr uint16_t MINUS = 256;

  uint8_t *out;                  // the output buffer: `size` bytes (at least MARGIN), and MARGIN more
  uint16_t used, size;           // used: bytes in out
  uint8_t run, slot,             // lines left of this run, and the template of the next one
          have;                  // bytes in rest
  bool failed;
  uint8_t bit;                   // where in the byte `in` the next line starts
  const uint8_t *next_in, *stop; uint8_t *next_out, *full;   // for lines(): here and not on the stack, which is in slow RAM on the STM32H7
  uint32_t factor;                // the last move, and E per length, in 1/4096
  uint32_t drive, step, slope, drive_then, base;   // factor = base + (drive - drive_then) * slope / 2^16
  static constexpr uint16_t PAST = GCODE_DELTA_MOVES;  // the moves that are kept
  uint32_t past_at;                               // the next move goes to past[past_at]
  uint32_t back;                 // how many moves back the older move is
  int32_t change[NUMBERS + 3];                        // the differences of a line
  Digits shared[3];              // X, Y, E
  uint16_t place[SLOTS];         // in 4 bytes: bits 0-9 where the template is, from the start of this struct, the end of memory: none; bits 10-15 its size (at most 50)
  uint8_t rest[2 * RECORD];      // the end of the last input: a record may go on in the next
  alignas(4) uint8_t memory[MEMORY + 8];         // and an empty template, and what copy() reads after a text
  int16_t past[PAST][2];         // the last moves, a ring. place[] can not count so far: behind the memory

  GCODE_DELTA_COLD void reset(uint8_t * const buffer, const uint16_t bytes) {
    memset(this, 0, sizeof(*this));
    out = buffer; size = bytes;
    for (Digits &d : shared) clear(&d);
    for (uint16_t &p : place) p = NOWHERE();
    back = 4;
    memory[MEMORY] = TEXT_ONLY;                        // what is there: text without text
  }

  // Decode in[0..n). When the output buffer is full, put(size) takes it, and returns the buffer for what follows (it may
  // be the same) or nullptr on a write error. Returns false on a write error or bad data, and from then on.
  template<typename Put>
  bool decode(const uint8_t *in, size_t n, Put &&put) {
    if (!failed) failed = !decode_more(in, n, put);
    return !failed;
  }

  // The end of the data: what waits goes out. False when a record is cut off
  template<typename Put>
  GCODE_DELTA_COLD bool finish(Put &&put) {
    if (failed) return false;
    failed = true;                                     // no more after this
    memset(rest + have, 0xFF, sizeof(rest) - have);    // 0xFF is no record
    const uint8_t * const p = records(rest, rest + have, 0, put);
    if (p != rest + have || run || bit) return false;
    return !used || put(size_t(used));
  }

  template<typename Put>
  GCODE_DELTA_COLD bool decode_more(const uint8_t *in, size_t n, Put &put) {
    if (have) {
      const uint8_t had = have;
      size_t k = sizeof(rest) - had; if (k > n) k = n;
      memcpy(rest + had, in, k);
      have += k;
      if (have < RECORD) return true;
      const uint8_t *p = records(rest, rest + have, RECORD, put);
      if (!p) return false;
      if (size_t(p - rest) < had) { have -= p - rest; memmove(rest, p, have); return true; }  // all the input is there
      in += (p - rest) - had; n -= (p - rest) - had;
      have = 0;
    }
    const uint8_t * const end = in + n, * const p = records(in, end, RECORD, put);
    if (!p) return false;
    have = end - p;
    memcpy(rest, p, have);
    return true;
  }

  // n bytes, at least; up to 4 more
  __attribute__((always_inline)) static uint8_t* copy(uint8_t *to, const uint8_t *from, const uint32_t n) {
    #ifdef __ARM_FEATURE_UNALIGNED
      uint32_t w; memcpy(&w, from, 4); memcpy(to, &w, 4);
      for (uint32_t k = 4; k < n; k += 4) { memcpy(&w, from + k, 4); memcpy(to + k, &w, 4); }
      return to + n;
    #else
      for (uint8_t * const end = to + n; to < end;) *to++ = *from++;
      return to;
    #endif
  }

  template<typename Put>
  GCODE_DELTA_COLD bool flush(Put &put) {
    const uint8_t * const more = out + size;
    out = put(size_t(size));           // the next buffer
    used -= size;
    if (out) memcpy(out, more, used);
    return out;
  }

  // Records, while at least `need` bytes are there. Returns where it stopped, nullptr on a write error or bad data
  template<typename Put>
  GCODE_DELTA_COLD const uint8_t* records(const uint8_t *in, const uint8_t * const end, const size_t need, Put &put) {
    while ((in < end || (run && in == end)) && size_t(end - in) >= need) {   // lines of text need no input
      if (run || ahead(in, bit) < 0xE0) { stop = end - need; full = out + size; in = lines(in); }
      else {
        const uint8_t c = ahead(in, bit);
        in += c == 0xFF ? 1 : (bit + 15) >> 3;
        bit = 0;
        if (c == 0xE0) in = new_template(in);
        else if (c == 0xE1) in = new_format(in);
        else if (c == 0xE2) in = copy_text(in);
        else if (c == START) {}
        else if ((c & 0xF8) == 0xE8) {
          back = ((c & 7) << 8 | *in++) + 1;
          if (back > PAST) return nullptr;             // the data needs more moves than are kept here
        }
        else if (c != 0xFF) return nullptr;
      }
      if (!in || (used >= size && !flush(put))) return nullptr;
    }
    return in;
  }

  const uint8_t* copy_text(const uint8_t *in) {
    const uint32_t n = *in++;
    if (n > RECORD - 4) return nullptr;
    memcpy(out + used, in, n);
    used += n;
    return in + n;
  }

  typedef uint16_t __attribute__((may_alias)) Pair;

  __attribute__((always_inline)) static uint32_t word_at(const uint8_t *in) { uint32_t w; memcpy(&w, in, 4); return w; }

  // Two bytes, and the 8 bits from `bit` on
  __attribute__((always_inline)) static uint32_t pair(const uint8_t *in) {
    #ifdef __ARM_FEATURE_UNALIGNED
      uint16_t v; memcpy(&v, in, 2); return v;
    #else
      return in[0] | uint32_t(in[1]) << 8;
    #endif
  }
  __attribute__((always_inline)) static uint32_t ahead(const uint8_t *in, const uint32_t bit) { return pair(in) >> bit & 0xFF; }

  __attribute__((always_inline)) static void zero(Digits *d) {
    Word * const w = reinterpret_cast<Word*>(d);
    w[0] = 0x30300000 | DIGITS; w[1] = w[2] = 0x30303030; w[3] = 0;
  }

  GCODE_DELTA_COLD static void clear(Digits *d) { zero(d); }

  __attribute__((always_inline)) static const Word* first_info(const uint8_t *t, const uint32_t head) { return reinterpret_cast<const Word*>(t) + 1 + ((head >> 8) & 7); }
  __attribute__((always_inline)) static const uint8_t* first_text(const uint8_t *t, const uint32_t head) { return t + (1 + ((head >> 8) & 7) + ((head >> 11) & 7)) * sizeof(Word); }
  // Everything that a template refers to is counted from the start of this struct: one address is enough for lines()
  uint8_t* here(const uint32_t at) { return reinterpret_cast<uint8_t*>(this) + at; }
  static uint32_t BEGIN() { return offsetof(GCodeDelta, memory); }
  static uint32_t END() { return BEGIN() + MEMORY; }
  static uint16_t NOWHERE() { return END() / 4; }
  uint8_t* at_slot(const uint32_t s) { return here((place[s] & 0x3FF) * 4); }
  Digits* number(const uint32_t at) { return reinterpret_cast<Digits*>(here(at)); }

  // Bits 0-6 of a format are bits 8-14 of the info
  __attribute__((noinline)) static bool format_ok(const uint32_t f) { return (f & 15) - 1 < 10 - (f >> 4 & 1); }

  GCODE_DELTA_COLD const uint8_t* new_format(const uint8_t *in) {
    if (in[0] == 0xE0) {                               // no number 7: E of all moves gets other first digits
      Digits * const e = &shared[2];
      e->digit[0] = '0'; e->digit[1] = '0' + (in[1] & 127);
      add_large(e, e->low);
      return in + 2;
    }
    uint8_t * const t = at_slot(in[0] & 31);           // no template: it has 0 numbers
    const uint32_t k = in[0] >> 5, format = in[1];
    if (k >= t[1] >> 3 || !format_ok(format)) return nullptr;
    uint8_t * const f = t + (1 + (t[1] & 7) + k) * sizeof(Word) + 1;
    *f = (*f & 0x80) | (format & 0x7F);
    return in + 2;
  }

  GCODE_DELTA_COLD const uint8_t* new_template(const uint8_t *in) {
    const uint32_t s = in[0] & 31, layouts = in[0] >> 5, start = BEGIN() + (in[1] | (in[2] & 128) << 1) * 4;
    const uint8_t * const record = in, * const text = in + 3;
    uint32_t count = 0;                                // of numbers
    in = text;
    do { if (in == text + TEXT_SIZE) return nullptr; count += *in == HOLE; } while (*in++ != '\n');
    const uint8_t * const formats = in;                // they start where the text ends
    const uint32_t chars = formats - text - count;
    if (count > NUMBERS || chars + count * 12 > LONGEST) return nullptr;
    uint32_t own = 0;
    while (in < formats + count) own += *in++ >> 7;
    uint32_t constants = record[2] & 64 ? *in++ : 0;
    if (constants > CONSTANTS) return nullptr;
    const uint32_t first = sizeof(Head) + layouts * 4;
    uint32_t at = (start + first + count * sizeof(Word) + chars + 3) & ~3;   // where the constants are, then the digits
    Word *constant = reinterpret_cast<Word*>(here(at));
    at += constants * sizeof(Word);
    const uint32_t end = at + own * sizeof(Digits);
    if (end > END()) return nullptr;
    for (uint16_t &q : place) {                        // the ones that were there are gone
      const uint32_t p = (q & 0x3FF) * 4;
      if (p < end && p + (q >> 10) * 4 > start) q = NOWHERE();
    }
    place[s] = start / 4 | (end - start) / 4 << 10;

    uint8_t * const t = here(start), size = 0;
    t[0] = record[2] & 31; if (!count) t[0] |= TEXT_ONLY; t[1] = layouts | count << 3;
    Word *n = reinterpret_cast<Word*>(t + first);
    uint8_t *to = reinterpret_cast<uint8_t*>(n + count), *last = t + 3;          // last: where the size of this text goes
    const uint8_t *format = formats;
    for (const uint8_t *p = text; p < formats; p++) {
      if (*p != HOLE) { *to++ = *p; size++; continue; }
      *last = size; size = 0;
      const uint8_t letter = p == text ? 0 : p[-1];
      uint32_t digits = offsetof(GCodeDelta, shared) + (letter == 'X' ? 0 : letter == 'Y' ? 1 : 2) * sizeof(Digits);
      const uint32_t f = *format++;
      if (!format_ok(f)) return nullptr;
      if (f >> 7) { digits = at; at += sizeof(Digits); clear(number(digits)); }
      *n = digits << AT | (f & 0x7F) << 8;
      last = reinterpret_cast<uint8_t*>(n++);
    }
    *last = size;
    if (!count) return in;
    n[-1] |= LAST;
    t[2] = reinterpret_cast<uint8_t*>(constant) - t;
    if (record[2] & 32 && count == 1) {                // this number moves the factor
      t[0] |= DRIVE;
      slope = word_at(in); in += 4;
      drive = step = 0;
    }
    else if (record[2] & 32) {
      const uint32_t move = *in++;
      if (move >= 64) return nullptr;
      t[0] |= MOVE; t[2] = move;
      constants = 0;
    }
    const uint32_t bytes = (5 * count + 9) >> 3;
    if (in - record + layouts * bytes + constants * 4 > RECORD - 2) return nullptr;
    Word *layout = reinterpret_cast<Word*>(t) + 1;
    for (uint32_t h = 0; h < layouts; h++) {
      uint32_t word = 0;                               // not word_at(): the input may end before 4 bytes
      for (uint32_t j = 0; j < bytes; j++) word |= uint32_t(*in++) << 8 * j;
      word &= (4U << 5 * count) - 1;
      for (uint32_t k = 2; k <= 5 * count; k += 5) if ((word >> k & 31) < NO_CHANGE && (word >> k & 31) - 1 >= constants) return nullptr;
      *layout++ = word;
    }
    for (uint32_t k = 0; k < constants; k++, in += 4) constant[k] = word_at(in);
    return in;
  }

  // Four digits as text; v < 10000
  __attribute__((always_inline)) static uint32_t to_text(const uint32_t v) {
    const uint32_t q = v * 5243 >> 19;                 // v / 100
    return gcode_delta_tables.text[q] | gcode_delta_tables.text[v - q * 100] << 16;
  }
  // v / 10000, rounded down, for -272000 to 272000. For others v - 10000 times this is not in 0 to 9999
  __attribute__((always_inline)) static int32_t tens_of_thousands(const int32_t v) { return int32_t(uint32_t(v >> 4) * 6711 + 3355) >> 22; }

  __attribute__((always_inline)) static uint32_t count_zeros(Digits *d, const uint8_t *from) {
    while (from < d->digit + DIGITS && *from == '0') from++;
    return d->zeros = (d->zeros & MINUS) + (from - d->digit);
  }

  // Rare: more than the last eight digits change, or the sign. v: with the last four digits
  GCODE_DELTA_COLD static void add_large(Digits *d, int32_t v) {
    int32_t q = floor_10000(v), mid = d->mid + q;
    v -= uint32_t(q) * 10000;
    q = floor_10000(mid);
    mid -= q * 10000;
    int32_t high = q + (d->digit[0] - '0') * 10 + d->digit[1] - '0';
    if (high < 0) {                                    // below 0: the sign changes, and so do all digits
      d->zeros ^= MINUS;
      high = -high; mid = -mid;
      if (v) { v = 10000 - v; mid--; }
      if (mid < 0) { mid += 10000; high--; }
    }
    if (high > 99) high -= 100;                        // only in damaged data
    *reinterpret_cast<Pair*>(d->digit) = gcode_delta_tables.text[high];
    d->mid = mid; d->low = v;
    reinterpret_cast<Word*>(d)[1] = to_text(mid);
    reinterpret_cast<Word*>(d)[2] = to_text(v);
    count_zeros(d, d->digit);
  }
  static int32_t floor_10000(const int32_t v) { const int32_t q = v / 10000; return q - (v < q * 10000); }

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

  // In a layout: the difference of number k, which has no bits
  __attribute__((noinline)) int32_t constant(const uint8_t * const t, const uint32_t w, const uint32_t k) {
    if (w == NO_CHANGE) return 0;
    const int32_t v = reinterpret_cast<const Word*>(t + t[2])[int32_t(w) - 1];
    if (v & 1) clear(number(first_info(t, *reinterpret_cast<const Word*>(t))[k] >> AT));
    return v >> 1;
  }

  const uint8_t* lines(const uint8_t *in);
};

static_assert(offsetof(GCodeDelta, memory) + GCodeDelta::MEMORY <= 4096, "place has 10 bits");

// Lines, while the input goes on up to `stop` and the output buffer is not full
__attribute__((noinline, optimize("O2"))) inline const uint8_t* GCodeDelta::lines(const uint8_t *in) {
  uint8_t *o = out + used;
  while (in <= stop && o < full) {
    uint32_t left = run, s = slot;
    if (!left) {
      const uint32_t at = bit, c = ahead(in, at);
      if (c >= 0xE0) break;
      s = c & 31; left = (c >> 5) + 1;
      in++;
      if (left > 6) { left = ahead(in, at); in++; }
    }
    run = left - 1;
    uint8_t * const t = at_slot(s);
    uint32_t head = *reinterpret_cast<const Word*>(t);
    slot = head & 31;
    // The text before the first number
    {
      const uint32_t size = head >> 24;
      const uint8_t * const text = first_text(t, head);
      o = copy(o, text, size);
      if (head & TEXT_ONLY) { if (!size) return nullptr; continue; }
    }
    next_out = o;
    asm("" : "+r"(head));                              // gcc: forget what came from it, there are not enough registers to keep it

    // The differences
    const uint32_t layouts = (head >> 8) & 7, at = bit, which = pair(in) >> at & 7;
    if (which < layouts) {
      uint32_t widths = reinterpret_cast<const Word*>(t)[1 + which];
      head = (head & ~31U) | (widths & 3);             // instead of the follower: the predictor, or 8: as bytes
      widths >>= 2;
      int32_t *x = change;
      uint32_t pos = 3 + at;
      do {
        const uint32_t w = widths & 31;
        if (__builtin_expect(w <= NO_CHANGE, 0)) { *x = constant(t, w, x - change); x++; continue; }
        #ifdef __ARM_FEATURE_UNALIGNED
          uint32_t bits; memcpy(&bits, in + (pos >> 3), 4);
        #else
          const uint8_t * const p = in + (pos >> 3);
          const uint32_t bits = p[0] | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16;
        #endif
        *x++ = int32_t(bits << (w - (pos & 7))) >> w;
        pos += 32 - w;
      } while (widths >>= 5);                         // no width is 0
      in += pos >> 3; bit = pos & 7;
    }
    else {
      head = (head & ~31U) | 8;
      uint32_t from = at;
      if (layouts) { from += 3; in += from >> 3; from &= 7; bit = from; }
      const Word *info = first_info(t, head);
      int32_t *x = change;
      do {
        uint32_t c, v = 0, half = 1;
        do {
          c = pair(in++) >> from;
          v += (c & 0x7F) * half;
          if (!half) return nullptr;
          half <<= 7;
        } while (c & 0x80);
        *x++ = v - (half >> 1);
      } while (!(*info++ & LAST));
    }
    next_in = in;

    if (head & MOVE) {
      const uint32_t move = (head >> 16) & 0xFF;
      int32_t * const xy = change + (move & 7);
      int32_t dx = xy[0], dy = xy[1];
      int16_t * const old = past[past_at];
      if (head & 3) {
        const int16_t * const older = past[(past_at - back) % PAST];
        const int32_t x = older[0], y = older[1];
        if (abs(y) > abs(x)) {                    // the longer axis comes first; the other one goes along in the same direction
          const int32_t first = dx;
          dx = dy + int32_t(uint32_t(first) * uint32_t(x)) / y; dy = first;
        }
        else if (x) dy += int32_t(uint32_t(dx) * uint32_t(y)) / x;
        dx = uint32_t(dx) + uint32_t(x); dy = uint32_t(dy) + uint32_t(y);
        xy[0] = dx; xy[1] = dy;
      }
      old[0] = dx; old[1] = dy;
      past_at = (past_at + 1) % PAST;
      if (move >> 3 != 7) {
        int32_t * const e = change + (move >> 3);
        uint32_t shift;
        const uint32_t length = get_length(dx, dy, shift);
        asm volatile("" ::: "memory");                 // the factor is not needed before: gcc would put it on the stack
        const int32_t guess = ((length * factor >> shift) + 2048) >> 12;
        int32_t v = *e, off = v;
        if (!(head & 8)) *e = v = uint32_t(v) + guess; else off = uint32_t(v) - guess;
        if (uint32_t(off + 8) >= 16) {
          asm volatile("");                              // or gcc does the next two comparisons first
          if (v > 0 && shift < 10) factor = (uint32_t(v) << 12 << shift) / length;
          if (!v) factor = 0;                          // or an E that stays the same is never predicted again
          base = factor; drive_then = drive;
        }
      }
    }
    else if (head & DRIVE) {
      uint32_t d = change[0];
      if (head & 3) d += head & 1 ? step : -step;
      change[0] = step = d;
      drive = d += drive;
      factor = base + (int32_t((d - drive_then) * slope) >> 16);
    }

    // The numbers
    asm("" : "+r"(head));
    const Word *n = first_info(t, head);
    const uint8_t *text = first_text(t, head) + (head >> 24);
    o = next_out;
    for (const int32_t *x = change;;) {
      const uint32_t info = *n++;
      Digits *d = number(info >> AT);
      asm("" : "+r"(d));                               // or gcc keeps the parts of this sum too
      int32_t v = uint32_t(d->low) + uint32_t(*x++);
      if (__builtin_expect(uint32_t(v) >= 10000, 0)) {
        const int32_t q = tens_of_thousands(v), low = uint32_t(v) - q * 10000;
        const uint32_t mid = d->mid + q;
        if (uint32_t(low) < 10000 && mid < 10000) {
          d->mid = mid;
          reinterpret_cast<Word*>(d)[1] = to_text(mid);
          if ((d->zeros & 0xFF) >= 2) d->zeros = (d->zeros & MINUS) + (mid < 100 ? mid < 10 ? 6 - (mid > 0) : 4 : mid < 1000 ? 3 : 2);
          d->low = low;
        }
        else add_large(d, v);
        v = d->low;
      }
      d->low = v;
      reinterpret_cast<Word*>(d)[2] = to_text(v);
      uint32_t zeros = d->zeros;
      if (zeros >= DIGITS - 4) {                       // or below 0
        if ((zeros & 0xFF) >= DIGITS - 4) zeros = count_zeros(d, d->digit + DIGITS - 4);
        if (zeros & MINUS) {
          zeros -= MINUS;
          if (zeros == DIGITS) d->zeros = zeros; else *o++ = '-';
        }
      }

      const uint32_t point = (info >> POINT) & 15, whole = zeros < point ? point - zeros : info & NO_ZERO ? 0 : 1;
      const uint8_t *p = d->digit + point;
      o = copy(o, p - whole, whole);
      uint32_t decimals = DIGITS - point;
      if (info & TRIM && d->digit[DIGITS - 1] == '0') {
        do decimals--; while (decimals && p[decimals - 1] == '0');
        if (!decimals && !whole) *o++ = '0';
      }
      if (decimals) { *o++ = '.'; o = copy(o, p, decimals); }
      const uint32_t size = info & 0xFF;
      o = copy(o, text, size);
      text += size;
      if (info & (FRESH | LAST)) {
        if (info & FRESH) zero(d);
        if (info & LAST) break;
      }
    }
    in = next_in;
  }
  used = o - out;
  return in;
}
