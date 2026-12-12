/**
 * Streaming decoder for "G-code delta" data: G-code as templates and number differences. The encoder
 * (gcode-compress, pip install gcode-compress) only encodes a line when the decoder prints it back exactly as it was, so
 * the decoded file is the original byte for byte.
 *
 * A line with numbers is a template (the line with each number taken out) and its numbers. Both sides keep
 * 32 slots of templates; the encoder says which slot a new template goes in. A line whose template is in a
 * slot comes as the slot and its numbers, each as the difference to that number in the last line of the
 * same template.
 *
 * Records:
 *   0x00, text up to and including '\n'     a line as it is (the last one may end without '\n')
 *   0x80 + i, template, per number: format, value
 *                                           a new template, in slot i (0-31), in place of the one there.
 *                                           template: the line up to and including '\n', each number
 *                                           replaced by a 0x01 byte; 1 to 6 numbers, at most 32 bytes
 *   0x40 + i, values                        the template in slot i
 *   0x60 + i, changed, formats, values      the same, and the numbers whose bit k is set in "changed" (number k
 *                                           of the line) get a new format: one format byte each, in order
 * value: zigzag varint of the number as an integer at its decimals (143.068 at 3 decimals -> 143068), minus
 * the same number of the last line of this template; the number itself in a new template, and for a number
 * with a new format.
 * Format of a number: bits 0-3 decimals (0-9); bit 4 "trim": no zeros at the end of the decimals, and no '.'
 * without decimals (170.340 -> "170.34", 2.000 -> "2"); bit 5 "no leading zero": ".5" for 0.5.
 */
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>

struct GCodeDelta {
  static constexpr uint8_t TEMPLATES = 32, NUMBERS = 6, TEMPLATE_SIZE = 32, HOLE = 0x01,
                           LINE_SIZE = TEMPLATE_SIZE + NUMBERS * 12;  // a number: '-', 10 digits and '.'

  enum State : uint8_t { RECORD, TEXT, TEMPLATE, CHANGED, FORMAT, NUMBER_FORMAT, VALUE };

  struct Template {
    uint8_t text[TEMPLATE_SIZE];  // the line, each number replaced by HOLE, with its '\n'
    uint8_t len, numbers;
    int32_t last[NUMBERS];        // the numbers of the last line of this template
    uint8_t format[NUMBERS];
  };
  Template tpl[TEMPLATES];        // an empty slot has len 0
  uint8_t state, slot, changed, number, pos, shift;
  bool fresh;                     // a new template: each number comes with its format
  uint32_t acc;                   // the varint read so far
  uint8_t line[LINE_SIZE];        // the template line made so far: it goes out whole, in one put()
  uint8_t line_len;

  void reset() { memset(this, 0, sizeof(*this)); }

  // Decode in[0..n). put(p, len) takes len output bytes (a whole line, or text up to the end of the input)
  // and returns false on a write error. Returns false on a write error or bad data.
  template<typename Put>
  bool decode(const uint8_t *in, size_t n, Put &&put) {
    for (const uint8_t * const end = in + n; in < end;) {
      if (state == TEXT) {  // a text line: up to its '\n' at once
        const uint8_t * const nl = static_cast<const uint8_t*>(memchr(in, '\n', end - in)),
                      * const stop = nl ? nl + 1 : end;
        if (!put(in, size_t(stop - in))) return false;
        in = stop;
        if (nl) state = RECORD;
        continue;
      }
      const uint8_t c = *in++;
      Template &t = tpl[slot];
      switch (state) {
        case RECORD:
          if (c == 0) { state = TEXT; break; }
          changed = 0;
          slot = c & 0x1F;
          if ((c & 0xE0) == 0x80) {
            tpl[slot].len = tpl[slot].numbers = 0;
            fresh = true;
            state = TEMPLATE;
            break;
          }
          if ((c & 0xC0) != 0x40 || !tpl[slot].len) return false;
          fresh = false;
          if (c & 0x20) state = CHANGED;
          else if (!start_line(put)) return false;
          break;
        case TEXT: break;  // taken above
        case TEMPLATE:
          if (t.len == TEMPLATE_SIZE) return false;
          t.text[t.len++] = c;
          if (c == HOLE && ++t.numbers > NUMBERS) return false;
          if (c == '\n' && (!t.numbers || !start_line(put))) return false;
          break;
        case CHANGED:
          if (!c || c >> t.numbers) return false;
          changed = c;
          number = 0;
          next_format();
          break;
        case FORMAT:
          if (!valid_format(c)) return false;
          t.format[number++] = c;
          if (!next_format() && !start_line(put)) return false;
          break;
        case NUMBER_FORMAT:
          if (!valid_format(c)) return false;
          t.format[number] = c;
          state = VALUE;
          break;
        case VALUE: {
          if (shift > 28) return false;
          acc |= uint32_t(c & 0x7F) << shift;
          shift += 7;
          if (c & 0x80) break;
          const int32_t v = int32_t(acc >> 1) ^ -int32_t(acc & 1);   // zigzag back to signed
          int32_t &num = t.last[number];
          num = fresh || (changed >> number & 1) ? v : int32_t(uint32_t(num) + uint32_t(v));
          acc = 0; shift = 0;
          put_number(num, t.format[number]);
          number++;
          if (!put_text(put)) return false;
          break;
        }
      }
    }
    return true;
  }

  // the whole input was taken: a record must not be cut off (a text line without '\n' is fine at the end)
  bool finished() const { return state == RECORD || state == TEXT; }

private:
  static bool valid_format(const uint8_t c) { return (c & 0x0F) <= 9 && c <= 0x3F; }

  // to the next number whose format changes; false when there is none
  bool next_format() {
    while (number < tpl[slot].numbers && !(changed >> number & 1)) number++;
    if (number == tpl[slot].numbers) return false;
    state = FORMAT;
    return true;
  }

  template<typename Put>
  bool start_line(Put &put) {
    number = 0;
    pos = 0;
    line_len = 0;
    return put_text(put);
  }

  // add the template to the line up to its next number; at the end of the line, the line goes out
  template<typename Put>
  bool put_text(Put &put) {
    const Template &t = tpl[slot];
    uint8_t p = pos, l = line_len;
    for (;;) {
      const uint8_t b = t.text[p++];
      if (b == HOLE) { pos = p; line_len = l; state = fresh ? NUMBER_FORMAT : VALUE; return true; }
      line[l++] = b;
      if (b == '\n') { state = RECORD; return put(static_cast<const uint8_t*>(line), size_t(l)); }
    }
  }

  // add num in format fmt to the line: 3682 at 5 decimals -> "0.03682"; with "no leading zero" ".03682";
  // -5 at 1 -> "-0.5"; 170340 at 3 decimals with "trim" -> "170.34". The digits go straight into the line,
  // from its end: no digit array on the stack (uncached RAM on the STM32H7).
  void put_number(const int32_t num, const uint8_t fmt) {
    uint32_t a = num < 0 ? 0u - uint32_t(num) : uint32_t(num);
    uint8_t d = fmt & 0x0F;
    if (fmt & 0x10) while (d && a % 10 == 0) { a /= 10; d--; }  // trim: no zeros at the end of the decimals
    uint32_t x = a;                                             // the integer part
    for (uint8_t k = d; k; k--) x /= 10;
    uint8_t il = 1;                                             // its digits
    for (uint32_t y = x; y >= 10; y /= 10) il++;
    if ((fmt & 0x20) && !x && d) il = 0;                        // "no leading zero": ".5"
    const uint8_t len = (num < 0) + il + (d ? d + 1 : 0);
    uint8_t *p = line + line_len + len;
    for (uint8_t k = d; k; k--) { *--p = '0' + a % 10; a /= 10; }
    if (d) *--p = '.';
    for (uint8_t k = il; k; k--) { *--p = '0' + a % 10; a /= 10; }
    if (num < 0) *--p = '-';
    line_len += len;
  }
};
