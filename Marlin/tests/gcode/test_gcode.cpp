/**
 * Marlin 3D Printer Firmware
 * Copyright (c) 2024 MarlinFirmware [https://github.com/MarlinFirmware/Marlin]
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

#include "../test/unit_tests.h"
#include "src/gcode/gcode.h"
#include "src/gcode/parser.h"
#if ENABLED(LIN_ADVANCE)
  #include "src/module/planner.h"
#endif

#include "src/module/motion.h"
#include "src/module/planner.h"
#include "src/module/settings.h"

#if ANY(ARC_P_CIRCLES, CANCEL_OBJECTS)
  #include "src/MarlinCore.h"
#endif
#if ENABLED(CANCEL_OBJECTS)
  #include "src/feature/cancel_object.h"
#endif

MARLIN_TEST(gcode, process_parsed_command) {
  GcodeSuite suite;
  parser.command_letter = 'G';
  parser.codenum = 0;
  suite.process_parsed_command(false);
}

#if USE_GCODE_SUBCODES

MARLIN_TEST(gcode, parse_g_code_subcode_limit) {
  char max_subcode[] = "G38.255";
  parser.parse(max_subcode);
  TEST_ASSERT_TRUE(parser.is_command('G', 38));
  TEST_ASSERT_EQUAL(255, parser.subcode);

  char overflow_subcode[] = "G38.256";
  parser.parse(overflow_subcode);
  TEST_ASSERT_EQUAL('?', parser.command_letter);
}

MARLIN_TEST(gcode, reject_g_code_subcode_overflow_alias) {
  char alias_command[] = "G38.258";
  parser.parse(alias_command);
  TEST_ASSERT_FALSE(parser.is_command('G', 38) && parser.subcode == 2);
}

#endif

MARLIN_TEST(gcode, parse_g_code_number_limit) {
  char max_command[] = "G65535";
  parser.parse(max_command);
  TEST_ASSERT_TRUE(parser.is_command('G', UINT16_MAX));

  char overflow_command[] = "G65536";
  parser.parse(overflow_command);
  TEST_ASSERT_EQUAL('?', parser.command_letter);
}

MARLIN_TEST(gcode, reject_m_code_overflow_alias) {
  char current_command[] = "M65648";
  parser.parse(current_command);
  TEST_ASSERT_EQUAL('?', parser.command_letter);
  TEST_ASSERT_FALSE(parser.is_command('M', 112));
}

MARLIN_TEST(gcode, parse_g1_xz) {
  char current_command[] = "G0 X10 Z30";
  parser.command_letter = -128;
  parser.codenum = -1;
  parser.parse(current_command);
  TEST_ASSERT_EQUAL('G', parser.command_letter);
  TEST_ASSERT_EQUAL(0, parser.codenum);
  TEST_ASSERT_TRUE(parser.seen('X'));
  TEST_ASSERT_FALSE(parser.seen('Y'));
  TEST_ASSERT_TRUE(parser.seen('Z'));
  TEST_ASSERT_FALSE(parser.seen('E'));
}

MARLIN_TEST(gcode, parse_g1_nxz) {
  char current_command[] = "N123 G0 X10 Z30";
  parser.command_letter = -128;
  parser.codenum = -1;
  parser.parse(current_command);
  TEST_ASSERT_EQUAL('G', parser.command_letter);
  TEST_ASSERT_EQUAL(0, parser.codenum);
  TEST_ASSERT_TRUE(parser.seen('X'));
  TEST_ASSERT_FALSE(parser.seen('Y'));
  TEST_ASSERT_TRUE(parser.seen('Z'));
  TEST_ASSERT_FALSE(parser.seen('E'));
}

MARLIN_TEST(gcode, dec_to_long) {
  TEST_ASSERT_EQUAL_INT32(0, GCodeParser::dec_to_long(""));
  TEST_ASSERT_EQUAL_INT32(0, GCodeParser::dec_to_long("abc"));
  TEST_ASSERT_EQUAL_INT32(12, GCodeParser::dec_to_long("12"));
  TEST_ASSERT_EQUAL_INT32(12, GCodeParser::dec_to_long("  12"));
  TEST_ASSERT_EQUAL_INT32(7, GCodeParser::dec_to_long("+7"));
  TEST_ASSERT_EQUAL_INT32(-45, GCodeParser::dec_to_long("-45"));
  TEST_ASSERT_EQUAL_INT32(3, GCodeParser::dec_to_long("3.99"));        // Stops at the point
  TEST_ASSERT_EQUAL_INT32(1, GCodeParser::dec_to_long("1e5"));         // No exponent
  TEST_ASSERT_EQUAL_INT32(0, GCodeParser::dec_to_long("0x10"));        // No hex
  TEST_ASSERT_EQUAL_INT32(0, GCodeParser::dec_to_long("--5"));
  TEST_ASSERT_EQUAL_INT32(0, GCodeParser::dec_to_long("-"));
  TEST_ASSERT_EQUAL_INT32(INT32_MAX, GCodeParser::dec_to_long("2147483647"));
  TEST_ASSERT_EQUAL_INT32(INT32_MAX, GCodeParser::dec_to_long("2147483648"));
  TEST_ASSERT_EQUAL_INT32(INT32_MAX, GCodeParser::dec_to_long("99999999999999"));
  TEST_ASSERT_EQUAL_INT32(INT32_MIN, GCodeParser::dec_to_long("-2147483648"));
  TEST_ASSERT_EQUAL_INT32(INT32_MIN, GCodeParser::dec_to_long("-2147483649"));
  TEST_ASSERT_EQUAL_INT32(INT32_MIN, GCodeParser::dec_to_long("-99999999999999"));
}

MARLIN_TEST(gcode, dec_to_ulong) {
  TEST_ASSERT_EQUAL_UINT32(0, GCodeParser::dec_to_ulong(""));
  TEST_ASSERT_EQUAL_UINT32(1234, GCodeParser::dec_to_ulong("1234"));
  TEST_ASSERT_EQUAL_UINT32(2147483648UL, GCodeParser::dec_to_ulong("2147483648"));
  TEST_ASSERT_EQUAL_UINT32(UINT32_MAX, GCodeParser::dec_to_ulong("4294967295"));
  TEST_ASSERT_EQUAL_UINT32(UINT32_MAX, GCodeParser::dec_to_ulong("4294967296"));
  TEST_ASSERT_EQUAL_UINT32(UINT32_MAX, GCodeParser::dec_to_ulong("99999999999999"));
  TEST_ASSERT_EQUAL_UINT32(UINT32_MAX, GCodeParser::dec_to_ulong("-1"));  // A minus sign negates, as strtoul does
}

MARLIN_TEST(gcode, dec_to_float) {
  TEST_ASSERT_EQUAL_FLOAT(0, GCodeParser::dec_to_float(""));
  TEST_ASSERT_EQUAL_FLOAT(0, GCodeParser::dec_to_float("abc"));
  TEST_ASSERT_EQUAL_FLOAT(0, GCodeParser::dec_to_float("nan"));
  TEST_ASSERT_EQUAL_FLOAT(0, GCodeParser::dec_to_float("inf"));
  TEST_ASSERT_EQUAL_FLOAT(10, GCodeParser::dec_to_float("10"));
  TEST_ASSERT_EQUAL_FLOAT(0.5f, GCodeParser::dec_to_float(".5"));
  TEST_ASSERT_EQUAL_FLOAT(5, GCodeParser::dec_to_float("5."));
  TEST_ASSERT_EQUAL_FLOAT(-0.5f, GCodeParser::dec_to_float("-.5"));
  TEST_ASSERT_EQUAL_FLOAT(12.34f, GCodeParser::dec_to_float(" +12.34"));
  TEST_ASSERT_EQUAL_FLOAT(0.001f, GCodeParser::dec_to_float("0.001"));
  TEST_ASSERT_EQUAL_FLOAT(0.0001f, GCodeParser::dec_to_float("0.0001"));
  TEST_ASSERT_EQUAL_FLOAT(123.456f, GCodeParser::dec_to_float("123.456"));
  TEST_ASSERT_EQUAL_FLOAT(-1234.5678f, GCodeParser::dec_to_float("-1234.5678"));
  TEST_ASSERT_EQUAL_FLOAT(8388607, GCodeParser::dec_to_float("8388607"));
  TEST_ASSERT_EQUAL_FLOAT(1, GCodeParser::dec_to_float("1E5"));        // No exponent
  TEST_ASSERT_EQUAL_FLOAT(0, GCodeParser::dec_to_float("0x10"));       // No hex
  TEST_ASSERT_EQUAL_FLOAT(1.5f, GCodeParser::dec_to_float("1.5.7"));   // Stops at the second point
  TEST_ASSERT_EQUAL_FLOAT(10000000000.0f, GCodeParser::dec_to_float("10000000000"));  // Digits past the 9th scale the value
}

MARLIN_TEST(gcode, value_of_parameters) {
  char current_command[] = "G1 X-12.5 Y0.25 F3000 E1e3 S4294967295";
  parser.parse(current_command);
  TEST_ASSERT_EQUAL_FLOAT(-12.5f, parser.floatval('X'));
  TEST_ASSERT_EQUAL_FLOAT(0.25f, parser.floatval('Y'));
  TEST_ASSERT_EQUAL_INT32(3000, parser.longval('F'));
  TEST_ASSERT_EQUAL_FLOAT(1, parser.floatval('E'));                    // 'E' ends a number, so no scientific notation
  TEST_ASSERT_EQUAL_UINT32(UINT32_MAX, parser.ulongval('S'));
}

MARLIN_TEST(gcode, value_millis_not_negative) {
  char current_command[] = "G4 P-1 S-2 A1500 B2.5 C99999999999999";
  parser.parse(current_command);
  TEST_ASSERT_TRUE(parser.seenval('P'));
  TEST_ASSERT_EQUAL_UINT32(0, parser.value_millis());                   // A negative time is 0, not 49.7 days
  TEST_ASSERT_TRUE(parser.seenval('S'));
  TEST_ASSERT_EQUAL_UINT32(0, parser.value_millis_from_seconds());
  TEST_ASSERT_TRUE(parser.seenval('A'));
  TEST_ASSERT_EQUAL_UINT32(1500, parser.value_millis());
  TEST_ASSERT_TRUE(parser.seenval('B'));
  TEST_ASSERT_EQUAL_UINT32(2500, parser.value_millis_from_seconds());
  TEST_ASSERT_TRUE(parser.seenval('C'));
  TEST_ASSERT_EQUAL_UINT32(uint32_t(INT32_MAX), parser.value_millis()); // Saturates at ~24.8 days
}

MARLIN_TEST(gcode, value_byte_saturates) {
  char current_command[] = "M106 S-1 T65536 P300 A128";
  parser.parse(current_command);
  TEST_ASSERT_EQUAL_UINT8(0, parser.byteval('S'));                      // Not 255
  TEST_ASSERT_EQUAL_UINT8(255, parser.byteval('T'));                    // Not 0
  TEST_ASSERT_EQUAL_UINT8(255, parser.byteval('P'));
  TEST_ASSERT_EQUAL_UINT8(128, parser.byteval('A'));
}

#if HAS_EXTRUDERS

static void parse_t_parameter(const long t) {
  static char command[24];
  sprintf(command, "M104 T%ld S200", t);
  parser.parse(command);
}

MARLIN_TEST(gcode, target_extruder_range) {
  usb_serial.host_connected = false;  // Nothing reads the output, so don't let it block

  for (int8_t e = 0; e < EXTRUDERS; ++e) {
    parse_t_parameter(e);
    TEST_ASSERT_EQUAL_INT8(e, GcodeSuite::get_target_extruder_from_command());
  }

  for (const long t : { -257L, -256L, -1L, long(EXTRUDERS), 127L, 128L, 255L, 256L, 65536L }) {
    parse_t_parameter(t);
    TEST_ASSERT_EQUAL_INT8(-1, GcodeSuite::get_target_extruder_from_command());
  }
}

MARLIN_TEST(gcode, target_e_stepper_range) {
  usb_serial.host_connected = false;  // Nothing reads the output, so don't let it block

  for (int8_t e = 0; e < E_STEPPERS; ++e) {
    parse_t_parameter(e);
    TEST_ASSERT_EQUAL_INT8(e, GcodeSuite::get_target_e_stepper_from_command());
  }

  for (const long t : { -256L, -1L, long(E_STEPPERS), 128L, 255L, 256L, 65536L }) {
    parse_t_parameter(t);
    TEST_ASSERT_EQUAL_INT8(-1, GcodeSuite::get_target_e_stepper_from_command());
    TEST_ASSERT_EQUAL_INT8(-2, GcodeSuite::get_target_e_stepper_from_command(-2));
  }
}

#endif // HAS_EXTRUDERS

MARLIN_TEST(gcode, integer_parameters_saturate) {
  char min_command[] = "M303 C-32769";
  parser.parse(min_command);
  TEST_ASSERT_EQUAL_INT16(INT16_MIN, parser.intval('C'));

  char max_command[] = "M220 S65536";
  parser.parse(max_command);
  TEST_ASSERT_EQUAL_INT16(INT16_MAX, parser.intval('S'));
  TEST_ASSERT_EQUAL_UINT16(UINT16_MAX, parser.ushortval('S'));
}

#if ALL(PIDTEMP, PID_PARAMS_PER_HOTEND) && HAS_MULTI_HOTEND

MARLIN_TEST(gcode, M301_hotend_range) {
  const bool connected = usb_serial.host_connected;
  usb_serial.host_connected = false;  // Nothing reads the output, so don't let it block

  const auto set_kp = [](const char * const params) {
    char command[24];
    sprintf(command, "M301 %s", params);
    parser.parse(command);
    gcode.process_parsed_command(true);
  };
  const auto kp = [](const uint8_t h) { return thermalManager.temp_hotend[h].pid.p(); };

  HOTEND_LOOP() SET_HOTEND_PID(Kp, e, 10 + e);

  // Out of range values must not change any hotend. (254 and 255 were -2 and -1.)
  for (const char * const params : { "E-2 P99", "E128 P99", "E254 P99", "E255 P99", "E256 P99", "E65536 P99" }) {
    set_kp(params);
    HOTEND_LOOP() TEST_ASSERT_EQUAL_FLOAT(10 + e, kp(e));
  }

  set_kp("E1 P42");
  TEST_ASSERT_EQUAL_FLOAT(10, kp(0));
  TEST_ASSERT_EQUAL_FLOAT(42, kp(1));
  set_kp("P43");                      // The first hotend by default
  TEST_ASSERT_EQUAL_FLOAT(43, kp(0));
  TEST_ASSERT_EQUAL_FLOAT(42, kp(1));

  usb_serial.host_connected = connected;
}

#endif

#if ENABLED(LIN_ADVANCE) && HAS_MULTI_EXTRUDER

MARLIN_TEST(gcode, M900_tool_range) {
  const bool connected = usb_serial.host_connected;
  usb_serial.host_connected = false;  // Nothing reads the output, so don't let it block

  const auto run = [](const char * const line) {
    char command[24];
    strcpy(command, line);
    parser.parse(command);
    gcode.process_parsed_command(true);
  };

  run("M900 T0 K0.1");
  run("M900 T1 K0.2");
  for (const char * const line : { "M900 T-1 K0.9", "M900 T255 K0.9", "M900 T256 K0.9", "M900 T257 K0.9" }) {
    run(line);
    TEST_ASSERT_EQUAL_FLOAT(0.1f, planner.get_advance_k(0));
    TEST_ASSERT_EQUAL_FLOAT(TERN(DISTINCT_E_FACTORS, 0.2f, 0.1f), planner.get_advance_k(1));
  }

  usb_serial.host_connected = connected;
}

#endif

#if ENABLED(ARC_P_CIRCLES)

MARLIN_TEST(gcode, arc_p_circle_limits) {
  const bool connected = usb_serial.host_connected;
  const MarlinState old_state = marlin.state;
  const xyze_pos_t start = motion.position, destination = motion.destination;
  const feedRate_t feedrate = motion.feedrate_mm_s;
  usb_serial.host_connected = false;  // Nothing reads the output, so don't let it block
  marlin.setState(MF_RUNNING);
  settings.reset();
  planner.clear_block_buffer();
  motion.feedrate_mm_s = 50;

  const auto planned_moves = [](char * const command) {
    motion.position.set(0, 0, 0);
    motion.sync_plan_position();
    parser.parse(command);
    gcode.process_parsed_command(true);
    const uint8_t count = planner.movesplanned();
    planner.clear_block_buffer();
    return count;
  };

  char negative[] = "G3 X0.1 I0.05 P-1", excess[] = "G2 X0.1 I0.05 P101",
       zero[] = "G3 X0.1 I0.05 P0", maximum[] = "G2 X0.1 I0.05 P100";
  const uint8_t negative_moves = planned_moves(negative), excess_moves = planned_moves(excess),
                zero_moves = planned_moves(zero), maximum_moves = planned_moves(maximum);

  motion.position = start;
  motion.destination = destination;
  motion.sync_plan_position();
  motion.feedrate_mm_s = feedrate;
  marlin.setState(old_state);
  usb_serial.host_connected = connected;
  TEST_ASSERT_EQUAL_UINT8(0, negative_moves);
  TEST_ASSERT_EQUAL_UINT8(0, excess_moves);
  TEST_ASSERT_GREATER_THAN_UINT8(0, zero_moves);
  TEST_ASSERT_GREATER_THAN_UINT8(0, maximum_moves);
}

#endif

#if ALL(CANCEL_OBJECTS, ARC_SUPPORT, BEZIER_CURVE_SUPPORT)

MARLIN_TEST(gcode, canceled_object_skips_curves) {
  const bool connected = usb_serial.host_connected;
  const MarlinState old_state = marlin.state;
  const xyze_pos_t start = motion.position, destination = motion.destination;
  const feedRate_t feedrate = motion.feedrate_mm_s;
  usb_serial.host_connected = false;  // Nothing reads the output, so don't let it block
  marlin.setState(MF_RUNNING);
  settings.reset();
  planner.clear_block_buffer();
  motion.feedrate_mm_s = 50;
  cancelable.reset();

  const auto run = [](const char * const line) {
    char command[40];
    strcpy(command, line);
    parser.parse(command);
    gcode.process_parsed_command(true);
  };

  struct { uint8_t skipped_moves, printed_moves; xyze_pos_t skipped_pos; } result[4];
  const char * const curves[] = {
    "G2 X1 Y0 I0.5 J0 E2", "G3 X1 Y0 I0.5 J0 E2", "G2 X1 Y0 R0.5 E2", "G5 X1 Y0 I0 J1 P0 Q1 E2"
  };
  static_assert(COUNT(curves) == COUNT(result), "Each curve needs a result.");
  for (uint8_t i = 0; i < COUNT(curves); ++i) {
    motion.position.reset();
    motion.sync_plan_position();

    run("M486 S0");
    run("M486 C");
    run(curves[i]);
    result[i].skipped_moves = planner.movesplanned();
    result[i].skipped_pos = motion.position;
    planner.clear_block_buffer();

    run("M486 S-1");                  // No longer in the canceled object
    run(curves[i]);
    result[i].printed_moves = planner.movesplanned();
    planner.clear_block_buffer();
  }

  cancelable.reset();
  motion.position = start;
  motion.destination = destination;
  motion.sync_plan_position();
  motion.feedrate_mm_s = feedrate;
  marlin.setState(old_state);
  usb_serial.host_connected = connected;
  for (uint8_t i = 0; i < COUNT(curves); ++i) {
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(0, result[i].skipped_moves, curves[i]);
    TEST_ASSERT_EQUAL_FLOAT_MESSAGE(0, result[i].skipped_pos.x, curves[i]);
    TEST_ASSERT_EQUAL_FLOAT_MESSAGE(0, result[i].skipped_pos.y, curves[i]);
    TEST_ASSERT_EQUAL_FLOAT_MESSAGE(2, result[i].skipped_pos.e, curves[i]);
    TEST_ASSERT_GREATER_THAN_UINT8_MESSAGE(0, result[i].printed_moves, curves[i]);
  }
}

#endif

MARLIN_TEST(gcode, motion_settings_range) {
  const bool connected = usb_serial.host_connected;
  const xyze_pos_t start = motion.position;
  usb_serial.host_connected = false;  // Nothing reads the output, so don't let it block
  settings.reset();

  const auto run = [](const char * const line) {
    char command[32];
    strcpy(command, line);
    parser.parse(command);
    gcode.process_parsed_command(true);
  };
  const auto &s = planner.settings;

  run("M92 X80 Y81");
  run("M92 X0 Y-1");                    // Rejected
  TEST_ASSERT_EQUAL_FLOAT(80, s.axis_steps_per_mm[X_AXIS]);
  TEST_ASSERT_EQUAL_FLOAT(81, s.axis_steps_per_mm[Y_AXIS]);
  run("M92 X0 Y90");                    // A bad value doesn't block a good one
  TEST_ASSERT_EQUAL_FLOAT(80, s.axis_steps_per_mm[X_AXIS]);
  TEST_ASSERT_EQUAL_FLOAT(90, s.axis_steps_per_mm[Y_AXIS]);

  run("M201 X500 Y501");
  run("M201 X0 Y-500");
  TEST_ASSERT_EQUAL_FLOAT(500, s.max_acceleration_mm_per_s2[X_AXIS]);
  TEST_ASSERT_EQUAL_FLOAT(501, s.max_acceleration_mm_per_s2[Y_AXIS]);

  run("M203 X100 Y101");
  run("M203 X0 Y-100");
  TEST_ASSERT_EQUAL_FLOAT(100, s.max_feedrate_mm_s[X_AXIS]);
  TEST_ASSERT_EQUAL_FLOAT(101, s.max_feedrate_mm_s[Y_AXIS]);

  run("M204 P600 R601 T602");
  run("M204 P0 R-1 T0");
  run("M204 S0");
  TEST_ASSERT_EQUAL_FLOAT(600, s.acceleration);
  TEST_ASSERT_EQUAL_FLOAT(601, s.retract_acceleration);
  TEST_ASSERT_EQUAL_FLOAT(602, s.travel_acceleration);

  #if HAS_EXTRUDERS
    run("M92 E500");
    run("M92 E0");
    TEST_ASSERT_EQUAL_FLOAT(500, s.axis_steps_per_mm[E_AXIS]);
    TEST_ASSERT_GREATER_THAN_FLOAT(0, s.max_feedrate_mm_s[E_AXIS]);
  #endif

  #if ENABLED(CLASSIC_JERK)
    run("M205 X5");
    run("M205 X-5");
    TEST_ASSERT_EQUAL_FLOAT(5, planner.max_jerk.x);
    run("M205 X0");                     // Zero jerk is valid
    TEST_ASSERT_EQUAL_FLOAT(0, planner.max_jerk.x);
  #endif

  settings.reset();
  motion.position = start;
  motion.sync_plan_position();
  usb_serial.host_connected = connected;
}
