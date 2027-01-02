/**
 * Marlin 3D Printer Firmware
 * Copyright (c) 2026 MarlinFirmware [https://github.com/MarlinFirmware/Marlin]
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
#pragma once

/**
 * feature/stallguard/load_analysis.h
 *
 * Decision logic for M49 StallGuard Tuning. No hardware access and no Marlin
 * includes, so it can be unit tested natively (Marlin/tests/feature).
 *
 * M49 collects two sets of SG_RESULT readings (lower = more load):
 *   - "free" readings while the axis cruises in clear space, and
 *   - "contact" readings while it pushes against the end of its travel.
 * The threshold is then placed in the gap between them.
 *
 * How the threshold acts depends on the driver:
 *   - StallGuard4 (TMC2209, TMC2240): stall when SG_RESULT <= factor * threshold,
 *     where factor is 2 for the TMC2209 (datasheet) and 1 for the TMC2240 (per the
 *     TMCStepper comment). A HIGHER threshold is MORE sensitive.
 *   - StallGuard2 (TMC2130, 2160, 5130, 5160): stall when SG_RESULT reaches 0, and the
 *     signed SGT (-64..63) shifts the SG_RESULT scale itself. A LOWER SGT is MORE
 *     sensitive. SG_RESULT cannot be converted to an SGT value, so only a direction
 *     and a small step can be recommended; run M49 again after applying it.
 */

#include <stdint.h>

namespace sgtune {

  // Properties of a driver's stall detection
  struct Driver {
    uint16_t max_result;  // Largest SG_RESULT the driver reports. 0 = no SG readout available
    uint8_t  factor;      // StallGuard4: stall when SG_RESULT <= factor * threshold
    int16_t  thr_min, thr_max;
    bool     inverted;    // StallGuard2: lower threshold = more sensitive, stall at SG_RESULT == 0
  };

  constexpr Driver sg4_tmc2209 = { 510,  2,   0, 255, false };
  constexpr Driver sg4_tmc2240 = { 510,  1,   0, 255, false };
  constexpr Driver sg2         = { 1023, 1, -64,  63, true  };
  constexpr Driver no_driver   = { 0,    1,   0,   0, false };

  constexpr uint16_t min_free_samples = 20; // Cruising readings needed before a decision
  constexpr uint8_t  min_contacts     = 2;  // Contacts needed before a decision
  constexpr uint16_t min_signal       = 20; // A free-running mean below this leaves nothing to separate
  constexpr uint16_t min_margin       = 4;  // Smallest acceptable gap (SG_RESULT units) on each side of the level
  constexpr uint8_t  confirm_window   = 3;  // Two low readings within this many count as contact
  constexpr int16_t  sgt_step         = 2;  // StallGuard2 adjustment per run

  // Streaming min / mean / max of a series of readings. Needs no sample storage.
  struct Stats {
    uint32_t sum;
    uint16_t n, lo, hi;
    Stats() { reset(); }
    void reset() { sum = 0; n = 0; lo = 0xFFFF; hi = 0; }
    void add(const uint16_t v) {
      sum += v;
      if (n < 0xFFFF) ++n;
      if (v < lo) lo = v;
      if (v > hi) hi = v;
    }
    uint16_t mean() const { return n ? uint16_t((sum + n / 2) / n) : 0; }
    uint16_t lowest() const { return n ? lo : 0; }
    uint16_t highest() const { return n ? hi : 0; }
  };

  // What was seen at each contact with the end of the axis
  struct Contacts {
    uint8_t  n;         // Contacts detected
    uint16_t trip_hi;   // Highest reading that was counted as stalled (stall must be caught at least this high)
    uint16_t low_hi;    // The highest of the per-contact lowest readings (EVERY contact must reach the stall level)
    Contacts() { reset(); }
    void reset() { n = 0; trip_hi = 0; low_hi = 0; }
    void add(const uint16_t trip, const uint16_t low) {
      if (n < 0xFF) ++n;
      if (trip > trip_hi) trip_hi = trip;
      if (low > low_hi) low_hi = low;
    }
  };

  /**
   * Level (SG_RESULT) under which a reading is taken to be contact: below the whole
   * free-running band by half its dip under the mean, or min_margin if that is more.
   * A stall may only lower the load reading by a quarter, so don't wait for a deep drop.
   * Readings must be strictly lower.
   */
  inline uint16_t contact_level(const Stats &cruise) {
    const uint16_t lo = cruise.lowest(), dip = (cruise.mean() - lo) / 2,
                   gap = dip > min_margin ? dip : min_margin;
    return lo > gap ? lo - gap : lo;
  }

  /**
   * Would homing stop early while the axis speeds up? StallGuard is armed for the whole
   * homing move, so a reading at or under the stall level counts at any speed.
   */
  inline bool ramp_stalls(const Driver &d, const Stats &ramp, const int16_t threshold) {
    return ramp.n && ramp.lowest() <= (d.inverted ? 0 : threshold * d.factor);
  }

  /**
   * Feed one reading. True once two of the last confirm_window readings are below level.
   * The load can swing between low and normal as a stalled motor skips, so the low
   * readings may not be in a row. 'recent' is the caller's history, one bit per reading.
   */
  inline bool contact_seen(uint8_t &recent, const uint16_t v, const uint16_t level) {
    recent = ((recent << 1) | (v < level ? 1 : 0)) & ((1 << confirm_window) - 1);
    return recent & (recent - 1);   // More than one bit set
  }

  enum Verdict : uint8_t {
    VERDICT_NEED_DATA,  // Too few readings, or no usable driver readout
    VERDICT_NO_SIGNAL,  // Free-running load reaches (almost) zero. No threshold can avoid false stalls
    VERDICT_OVERLAP,    // Free and contact readings overlap, or the threshold cannot be moved far enough
    VERDICT_MARGINAL,   // A threshold exists but a margin is thinner than the free-running noise
    VERDICT_GOOD,       // Separated with margin on both sides (StallGuard2: keep the threshold)
    VERDICT_LESS,       // StallGuard2: free-running readings reach 0. Raise SGT (less sensitive)
    VERDICT_MORE        // StallGuard2: contact never reached 0. Lower SGT (more sensitive)
  };

  struct Result {
    Verdict  verdict;
    int16_t  threshold;     // Recommended threshold (M914 value)
    uint16_t free_lo;       // Lowest free-running reading
    uint16_t stall_hi;      // Lowest reading of the weakest contact
    uint16_t level;         // SG_RESULT at which the recommended threshold stalls (StallGuard4)
    int16_t  margin_free;   // Level below the free-running band (negative = false stalls)
    int16_t  margin_stall;  // Stalled readings below the level (negative = missed stalls)
  };

  inline int16_t clamp_thr(const Driver &d, const int32_t t) {
    return int16_t(t < d.thr_min ? d.thr_min : t > d.thr_max ? d.thr_max : t);
  }

  /**
   * Recommend a threshold from the readings.
   *
   *   d          Driver properties
   *   cruise     Readings taken while cruising TOWARD the home end (the direction homing uses)
   *   c          Contacts with the end
   *   current    The threshold the readings were taken with
   */
  inline Result recommend(const Driver &d, const Stats &cruise, const Contacts &c, const int16_t current) {
    Result r = { VERDICT_NEED_DATA, current, cruise.lowest(), c.low_hi, 0, 0, 0 };

    if (!d.max_result || cruise.n < min_free_samples || c.n < min_contacts) return r;

    const uint16_t F = cruise.lowest(),                          // Lowest free reading: must stay above the stall level
                   noise = cruise.mean() - F;                 // How far below its mean the band dips

    // StallGuard2: SG_RESULT must reach 0 at contact and stay above 0 in free space
    if (d.inverted) {
      r.level = 0;
      r.margin_free = int16_t(F);
      r.margin_stall = int16_t(-int16_t(c.low_hi));
      if (F == 0) {
        r.threshold = clamp_thr(d, int32_t(current) + sgt_step);
        r.verdict = r.threshold == current ? VERDICT_OVERLAP : VERDICT_LESS;
      }
      else if (c.low_hi > 0) {
        r.threshold = clamp_thr(d, int32_t(current) - sgt_step);
        r.verdict = r.threshold == current ? VERDICT_OVERLAP : VERDICT_MORE;
      }
      else {
        r.threshold = current;
        r.verdict = (F >= min_margin && F >= noise / 2) ? VERDICT_GOOD : VERDICT_MARGINAL;
      }
      return r;
    }

    // StallGuard4
    if (F == 0 || cruise.mean() < min_signal) { r.verdict = VERDICT_NO_SIGNAL; return r; }

    // One reading at the stall level stops homing, so use the lowest reading of the weakest contact
    const uint16_t S = c.low_hi;
    if (S >= F) { r.verdict = VERDICT_OVERLAP; return r; }

    // Aim for the middle of the gap, in whole threshold steps
    r.threshold = clamp_thr(d, ((int32_t(F) + S) / 2 + d.factor / 2) / d.factor);
    r.level = uint16_t(r.threshold * d.factor);
    r.margin_free = int16_t(F) - int16_t(r.level);
    r.margin_stall = int16_t(r.level) - int16_t(S);

    const int16_t need = int16_t(noise / 2 > min_margin ? noise / 2 : min_margin);
    if (r.margin_free <= 0 || r.margin_stall < 0) r.verdict = VERDICT_OVERLAP; // Clamped out of the gap
    else r.verdict = (r.margin_free >= need && r.margin_stall >= need) ? VERDICT_GOOD : VERDICT_MARGINAL;
    return r;
  }

} // namespace sgtune
