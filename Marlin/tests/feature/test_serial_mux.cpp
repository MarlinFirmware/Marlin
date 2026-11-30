/**
 * Marlin 3D Printer Firmware
 * Copyright (c) 2026 MarlinFirmware
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#include "../test/unit_tests.h"

static uint8_t make_v1_frame(uint8_t *frame,
                             const uint8_t cls,
                             const uint8_t *payload,
                             const uint16_t payload_len) {
  frame[0] = 0xE5;
  frame[1] = 0x3D;
  frame[2] = 1;
  frame[3] = cls;
  frame[4] = 0;
  frame[5] = payload_len & 0xFF;
  frame[6] = (payload_len >> 8) & 0xFF;
  for (uint16_t i = 0; i < payload_len; ++i)
    frame[7 + i] = payload[i];
  return payload_len > 1536 ? 0 : 7 + payload_len;
}

MARLIN_TEST(serial_mux, frame_header) {
  uint8_t frame[64] = { 0 };
  const uint8_t payload[] = { 'S', 'R', 0, 0 };
  const uint8_t len = make_v1_frame(frame, 0x10, payload, sizeof(payload));
  TEST_ASSERT_EQUAL_UINT8(11, len);
  TEST_ASSERT_EQUAL_HEX8(0xE5, frame[0]);
  TEST_ASSERT_EQUAL_HEX8(0x3D, frame[1]);
  TEST_ASSERT_EQUAL_UINT8(1, frame[2]);
  TEST_ASSERT_EQUAL_HEX8(0x10, frame[3]);
  TEST_ASSERT_EQUAL_UINT8(0, frame[4]);
  TEST_ASSERT_EQUAL_UINT8(4, frame[5]);
  TEST_ASSERT_EQUAL_UINT8(0, frame[6]);
  TEST_ASSERT_EQUAL_HEX8_ARRAY(payload, frame + 7, sizeof(payload));
}

MARLIN_TEST(serial_mux, upload_opcode_layout) {
  uint8_t frame[64] = { 0 };
  const uint8_t payload[] = { 'U', 'P', 8, 0, 0, 0, 0, 0, 'G', '1' };
  const uint8_t len = make_v1_frame(frame, 0x10, payload, sizeof(payload));
  TEST_ASSERT_EQUAL_UINT8(17, len);
  TEST_ASSERT_EQUAL_HEX8_ARRAY(payload, frame + 7, sizeof(payload));
  TEST_ASSERT_EQUAL_UINT32(0, uint32_t(payload[4]) | (uint32_t(payload[5]) << 8)
                         | (uint32_t(payload[6]) << 16) | (uint32_t(payload[7]) << 24));
}

MARLIN_TEST(serial_mux, download_opcode_layout) {
  uint8_t frame[64] = { 0 };
  const uint8_t payload[] = { 'D', 'P', 7, 0, 3, 0, 0, 0, 'a', 'b', 'c' };
  const uint8_t len = make_v1_frame(frame, 0x10, payload, sizeof(payload));
  TEST_ASSERT_EQUAL_UINT8(18, len);
  TEST_ASSERT_EQUAL_HEX8_ARRAY(payload, frame + 7, sizeof(payload));
}

MARLIN_TEST(serial_mux, payload_limit) {
  uint8_t frame[1536 + 7] = { 0 };
  uint8_t payload[1536] = { 0 };
  TEST_ASSERT_EQUAL_UINT8(1543, make_v1_frame(frame, 0x10, payload, sizeof(payload)));
  TEST_ASSERT_EQUAL_UINT8(0, make_v1_frame(frame, 0x10, payload, sizeof(payload) + 1));
}
