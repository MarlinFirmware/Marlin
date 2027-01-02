/**
 * Marlin 3D Printer Firmware
 * Copyright (c) 2027 MarlinFirmware [https://github.com/MarlinFirmware/Marlin]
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

/**
 * Tests for the decision logic of M49 StallGuard Tuning.
 * The logic is hardware independent, so these run with any test configuration.
 */

#include "../test/unit_tests.h"
#include "src/feature/stallguard/load_analysis.h"

using namespace sgtune;

// Fill Stats with n readings spread evenly from lo to hi (the mean falls near the middle)
static Stats band(const uint16_t lo, const uint16_t hi, const uint16_t n=40) {
  Stats s;
  for (uint16_t i = 0; i < n; i++) s.add(lo + uint32_t(hi - lo) * i / (n - 1));
  return s;
}

static Contacts contacts(const uint16_t trip, const uint16_t low, const uint8_t n=3) {
  Contacts c;
  for (uint8_t i = 0; i < n; i++) c.add(trip, low);
  return c;
}

MARLIN_TEST(stallguard_tuning, stats_min_mean_max) {
  Stats s;
  TEST_ASSERT_EQUAL_UINT16(0, s.mean());
  TEST_ASSERT_EQUAL_UINT16(0, s.lowest());
  TEST_ASSERT_EQUAL_UINT16(0, s.highest());
  s.add(100); s.add(300); s.add(200);
  TEST_ASSERT_EQUAL_UINT16(3, s.n);
  TEST_ASSERT_EQUAL_UINT16(100, s.lowest());
  TEST_ASSERT_EQUAL_UINT16(200, s.mean());
  TEST_ASSERT_EQUAL_UINT16(300, s.highest());
}

MARLIN_TEST(stallguard_tuning, contact_level_is_just_below_the_band) {
  TEST_ASSERT_EQUAL_UINT16(150, contact_level(band(200, 400)));  // mean 300 dips 100: half of that under 200
  TEST_ASSERT_EQUAL_UINT16(200 - min_margin, contact_level(band(200, 202)));  // Quiet band: at least min_margin
  Stats noisy;                                                   // Wide band: no room under the minimum
  for (uint8_t i = 0; i < 20; i++) { noisy.add(10); noisy.add(490); }
  TEST_ASSERT_EQUAL_UINT16(10, contact_level(noisy));
}

MARLIN_TEST(stallguard_tuning, shallow_stall_is_a_contact) {
  // Readings from a TMC2209 with a 0.9 degree motor at 30 RPM: free 228-262, stalled 176-200
  const uint16_t level = contact_level(band(228, 262)),
                 free_run[] = { 256, 242, 252, 226, 254, 262 }, stalled[] = { 178, 194 };
  uint8_t run = 0;
  for (const uint16_t v : free_run) TEST_ASSERT_FALSE(contact_seen(run, v, level));
  TEST_ASSERT_FALSE(contact_seen(run, stalled[0], level));
  TEST_ASSERT_TRUE(contact_seen(run, stalled[1], level));
}

MARLIN_TEST(stallguard_tuning, ramp_reading_at_the_stall_level_stops_homing) {
  Stats ramp;
  TEST_ASSERT_FALSE(ramp_stalls(sg4_tmc2209, ramp, 100));        // Nothing read
  ramp.add(250); ramp.add(201);
  TEST_ASSERT_FALSE(ramp_stalls(sg4_tmc2209, ramp, 100));
  ramp.add(200);
  TEST_ASSERT_TRUE(ramp_stalls(sg4_tmc2209, ramp, 100));         // 2 * 100
  TEST_ASSERT_FALSE(ramp_stalls(sg4_tmc2240, ramp, 100));        // Factor 1
  TEST_ASSERT_FALSE(ramp_stalls(sg2, ramp, 5));
  ramp.add(0);
  TEST_ASSERT_TRUE(ramp_stalls(sg2, ramp, 5));                   // StallGuard2 stalls at 0
}

MARLIN_TEST(stallguard_tuning, contact_needs_two_low_readings_close_together) {
  uint8_t recent = 0;
  TEST_ASSERT_FALSE(contact_seen(recent, 50, 100));
  TEST_ASSERT_FALSE(contact_seen(recent, 150, 100));
  TEST_ASSERT_FALSE(contact_seen(recent, 100, 100));  // Equal to the level is not below it
  TEST_ASSERT_FALSE(contact_seen(recent, 99, 100));   // The first low reading is now too old
  TEST_ASSERT_TRUE(contact_seen(recent, 10, 100));
}

MARLIN_TEST(stallguard_tuning, swinging_stall_is_a_contact) {
  // A TMC2209 bed axis pushing on its end: every other reading looks normal
  uint8_t recent = 0;
  TEST_ASSERT_FALSE(contact_seen(recent, 192, 188));
  TEST_ASSERT_FALSE(contact_seen(recent, 142, 188));
  TEST_ASSERT_FALSE(contact_seen(recent, 196, 188));
  TEST_ASSERT_TRUE(contact_seen(recent, 142, 188));
}

MARLIN_TEST(stallguard_tuning, weakest_contact_sets_the_stall_side) {
  Contacts c;
  c.add(176, 148); c.add(142, 142); c.add(160, 150);
  const Result r = recommend(sg4_tmc2209, band(202, 260), c, 86);
  TEST_ASSERT_EQUAL_UINT16(150, r.stall_hi);
  TEST_ASSERT_EQUAL_INT16(88, r.threshold);           // (202 + 150) / 2 = 176 = 2 * 88
}

MARLIN_TEST(stallguard_tuning, tmc2209_separated_gives_middle_threshold) {
  const Result r = recommend(sg4_tmc2209, band(200, 400), contacts(40, 40), 95);
  TEST_ASSERT_EQUAL(VERDICT_GOOD, r.verdict);
  TEST_ASSERT_EQUAL_INT16(60, r.threshold);       // (200 + 40) / 2 = 120 = 2 * 60
  TEST_ASSERT_EQUAL_UINT16(120, r.level);
  TEST_ASSERT_EQUAL_INT16(80, r.margin_free);
  TEST_ASSERT_EQUAL_INT16(80, r.margin_stall);
}

MARLIN_TEST(stallguard_tuning, tmc2240_uses_factor_one) {
  const Result r = recommend(sg4_tmc2240, band(200, 400), contacts(40, 40), 95);
  TEST_ASSERT_EQUAL(VERDICT_GOOD, r.verdict);
  TEST_ASSERT_EQUAL_INT16(120, r.threshold);      // Stalls at SG_RESULT <= threshold
  TEST_ASSERT_EQUAL_UINT16(120, r.level);
}

MARLIN_TEST(stallguard_tuning, overlap_is_reported_without_a_threshold_claim) {
  // Contact readings as high as the free-running minimum
  Result r = recommend(sg4_tmc2209, band(200, 400), contacts(200, 200), 95);
  TEST_ASSERT_EQUAL(VERDICT_OVERLAP, r.verdict);
  TEST_ASSERT_EQUAL_INT16(95, r.threshold);       // Left at the current value
  r = recommend(sg4_tmc2209, band(200, 400), contacts(350, 350), 95);
  TEST_ASSERT_EQUAL(VERDICT_OVERLAP, r.verdict);
}

MARLIN_TEST(stallguard_tuning, thin_gap_is_marginal) {
  // Gap of 12 with a free band dipping 100 below its mean: margins of 6 are inside the noise
  const Result r = recommend(sg4_tmc2209, band(200, 400), contacts(188, 188), 95);
  TEST_ASSERT_EQUAL(VERDICT_MARGINAL, r.verdict);
  TEST_ASSERT_EQUAL_INT16(97, r.threshold);       // (200 + 188) / 2 = 194 = 2 * 97
  TEST_ASSERT_TRUE(r.margin_free > 0);
  TEST_ASSERT_TRUE(r.margin_stall > 0);
}

MARLIN_TEST(stallguard_tuning, too_few_samples) {
  // Not enough free-running readings
  TEST_ASSERT_EQUAL(VERDICT_NEED_DATA, recommend(sg4_tmc2209, band(200, 400, min_free_samples - 1), contacts(40, 40), 95).verdict);
  // Not enough contacts
  TEST_ASSERT_EQUAL(VERDICT_NEED_DATA, recommend(sg4_tmc2209, band(200, 400), contacts(40, 40, min_contacts - 1), 95).verdict);
  // Exactly enough
  TEST_ASSERT_EQUAL(VERDICT_GOOD, recommend(sg4_tmc2209, band(200, 400, min_free_samples), contacts(40, 40, min_contacts), 95).verdict);
  // No driver readout at all
  TEST_ASSERT_EQUAL(VERDICT_NEED_DATA, recommend(no_driver, band(200, 400), contacts(40, 40), 0).verdict);
}

MARLIN_TEST(stallguard_tuning, saturated_zero_free_readings_have_no_signal) {
  Stats zeros;
  for (uint8_t i = 0; i < 40; i++) zeros.add(0);
  TEST_ASSERT_EQUAL(VERDICT_NO_SIGNAL, recommend(sg4_tmc2209, zeros, contacts(0, 0), 95).verdict);

  // One stray zero in an otherwise healthy band: any threshold would stall on it
  Stats one_zero = band(200, 400);
  one_zero.add(0);
  TEST_ASSERT_EQUAL(VERDICT_NO_SIGNAL, recommend(sg4_tmc2209, one_zero, contacts(40, 40), 95).verdict);

  // A band so low there is nothing to separate
  TEST_ASSERT_EQUAL(VERDICT_NO_SIGNAL, recommend(sg4_tmc2209, band(2, 12), contacts(0, 0), 95).verdict);
}

MARLIN_TEST(stallguard_tuning, saturated_510_readings) {
  Stats top;
  for (uint8_t i = 0; i < 40; i++) top.add(510);
  // Free readings pinned at the top of the range still separate from a real stall
  Result r = recommend(sg4_tmc2209, top, contacts(100, 100), 95);
  TEST_ASSERT_EQUAL(VERDICT_GOOD, r.verdict);
  TEST_ASSERT_EQUAL_INT16(153, r.threshold);      // (510 + 100) / 2 = 305 -> 152.5 -> 153
  TEST_ASSERT_TRUE(r.threshold * 2 < 510);

  // "Contact" readings pinned at the top never fell below the band: overlap
  TEST_ASSERT_EQUAL(VERDICT_OVERLAP, recommend(sg4_tmc2209, top, contacts(510, 510), 95).verdict);
}

MARLIN_TEST(stallguard_tuning, threshold_is_clamped_and_margins_recomputed) {
  // A driver whose readings exceed what the threshold register can express
  constexpr Driver wide = { 1023, 1, 0, 255, false };
  const Result r = recommend(wide, band(900, 1000), contacts(850, 850), 0);
  TEST_ASSERT_EQUAL_INT16(255, r.threshold);      // Wanted 925
  TEST_ASSERT_EQUAL(VERDICT_OVERLAP, r.verdict);  // 255 is far below the stalled readings: it would never stall
  TEST_ASSERT_TRUE(r.margin_stall < 0);
}

MARLIN_TEST(stallguard_tuning, result_stays_within_the_register_range) {
  for (uint16_t f = 30; f <= 510; f += 40)
    for (uint16_t s = 0; s < f; s += 25) {
      const Result r = recommend(sg4_tmc2209, band(f, f + 30 > 510 ? 510 : f + 30), contacts(s, s), 95);
      TEST_ASSERT_TRUE(r.threshold >= sg4_tmc2209.thr_min && r.threshold <= sg4_tmc2209.thr_max);
      if (r.verdict == VERDICT_GOOD) {
        TEST_ASSERT_TRUE(r.level > s);              // Stalled readings are at or under the level...
        TEST_ASSERT_TRUE(r.level < f);              // ...and the free readings stay above it
      }
    }
}

MARLIN_TEST(stallguard_tuning, stallguard2_lower_threshold_is_more_sensitive) {
  // Free-running readings reach 0 at the current SGT: it is too sensitive, so raise it
  Stats touchy = band(0, 300);
  Result r = recommend(sg2, touchy, contacts(0, 0), 5);
  TEST_ASSERT_EQUAL(VERDICT_LESS, r.verdict);
  TEST_ASSERT_TRUE(r.threshold > 5);
  TEST_ASSERT_EQUAL_INT16(5 + sgt_step, r.threshold);

  // Contact never reached 0 while the free band is healthy: too insensitive, so lower it
  r = recommend(sg2, band(300, 600), contacts(80, 60), 5);
  TEST_ASSERT_EQUAL(VERDICT_MORE, r.verdict);
  TEST_ASSERT_TRUE(r.threshold < 5);
  TEST_ASSERT_EQUAL_INT16(5 - sgt_step, r.threshold);

  // Contact reaches 0 and free readings stay well above it: keep
  r = recommend(sg2, band(300, 600), contacts(0, 0), 5);
  TEST_ASSERT_EQUAL(VERDICT_GOOD, r.verdict);
  TEST_ASSERT_EQUAL_INT16(5, r.threshold);

  // Reaches 0 at contact but the free band comes close to 0
  r = recommend(sg2, band(3, 600), contacts(0, 0), 5);
  TEST_ASSERT_EQUAL(VERDICT_MARGINAL, r.verdict);
}

MARLIN_TEST(stallguard_tuning, stallguard2_one_missed_contact_counts) {
  Contacts c;
  c.add(0, 0); c.add(0, 0); c.add(40, 25);        // One contact never reached 0
  TEST_ASSERT_EQUAL(VERDICT_MORE, recommend(sg2, band(300, 600), c, 0).verdict);
}

MARLIN_TEST(stallguard_tuning, stallguard2_clamps_at_the_register_limits) {
  // Wants to be less sensitive but SGT is already at its maximum
  Result r = recommend(sg2, band(0, 300), contacts(0, 0), sg2.thr_max);
  TEST_ASSERT_EQUAL(VERDICT_OVERLAP, r.verdict);
  TEST_ASSERT_EQUAL_INT16(sg2.thr_max, r.threshold);
  // Near the limit the step is clamped
  r = recommend(sg2, band(0, 300), contacts(0, 0), sg2.thr_max - 1);
  TEST_ASSERT_EQUAL(VERDICT_LESS, r.verdict);
  TEST_ASSERT_EQUAL_INT16(sg2.thr_max, r.threshold);
  // And the other way
  r = recommend(sg2, band(300, 600), contacts(80, 60), sg2.thr_min);
  TEST_ASSERT_EQUAL(VERDICT_OVERLAP, r.verdict);
  TEST_ASSERT_EQUAL_INT16(sg2.thr_min, r.threshold);
}
