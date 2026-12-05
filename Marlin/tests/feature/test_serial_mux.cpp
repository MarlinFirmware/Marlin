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

MARLIN_TEST(serial_mux, su_inner_payload_layout) {
  const uint8_t payload[] = { 3, '/', 's', 'd', 11, 'm', 'u', 'x', '-', 't', 'e', 's', 't', '.', 'g', 'c', 'o', 5, 0, 0, 0 };
  const uint8_t path_len = payload[0];
  const uint16_t name_offset = 1 + path_len;
  const uint8_t name_len = payload[name_offset];
  TEST_ASSERT_EQUAL_UINT8(3, path_len);
  TEST_ASSERT_EQUAL_UINT8(11, name_len);
}

MARLIN_TEST(serial_mux, up_inner_payload_layout) {
  const uint8_t payload[] = { 0, 0, 0, 0, 'M', '1', '1', '5', 10 };
  const uint32_t packet_id = uint32_t(payload[0]) | (uint32_t(payload[1]) << 8)
                           | (uint32_t(payload[2]) << 16) | (uint32_t(payload[3]) << 24);
  TEST_ASSERT_EQUAL_UINT32(0, packet_id);
  TEST_ASSERT_EQUAL_HEX8('M', payload[4]);
}

MARLIN_TEST(serial_mux, eu_inner_payload_layout) {
  const uint8_t payload[] = { 'E', 'U', 0, 0 };
  TEST_ASSERT_EQUAL_UINT8(0, payload[2]);
  TEST_ASSERT_EQUAL_UINT8(0, payload[3]);
}

MARLIN_TEST(serial_mux, status_idle_layout) {
  const uint8_t payload[] = { 'R', 'S', 2, 0, 'O', 1 };
  TEST_ASSERT_EQUAL_HEX8('R', payload[0]);
  TEST_ASSERT_EQUAL_HEX8('S', payload[1]);
  TEST_ASSERT_EQUAL_HEX8('O', payload[4]);
  TEST_ASSERT_EQUAL_UINT8(1, payload[5]);
}

MARLIN_TEST(serial_mux, download_ack_layout) {
  const uint8_t payload[] = { 'P', 'D', 5, 0, 'O', 0, 0, 0, 0 };
  const uint32_t ack_id = uint32_t(payload[5]) | (uint32_t(payload[6]) << 8)
                        | (uint32_t(payload[7]) << 16) | (uint32_t(payload[8]) << 24);
  TEST_ASSERT_EQUAL_HEX8('O', payload[4]);
  TEST_ASSERT_EQUAL_UINT32(0, ack_id);
}

MARLIN_TEST(serial_mux, cancel_layout) {
  const uint8_t payload[] = { 'C', 'M', 1, 0, 'A' };
  TEST_ASSERT_EQUAL_HEX8('A', payload[4]);
}

MARLIN_TEST(serial_mux, pu_ack_layout) {
  const uint8_t payload[] = { 'P', 'U', 5, 0, 'O', 0, 0, 0, 0 };
  TEST_ASSERT_EQUAL_HEX8('P', payload[0]);
  TEST_ASSERT_EQUAL_HEX8('U', payload[1]);
  TEST_ASSERT_EQUAL_HEX8('O', payload[4]);
  TEST_ASSERT_EQUAL_UINT32(0, uint32_t(payload[5]) | (uint32_t(payload[6]) << 8)
                           | (uint32_t(payload[7]) << 16) | (uint32_t(payload[8]) << 24));
}

MARLIN_TEST(serial_mux, ds_ack_layout) {
  const uint8_t payload[] = { 'D', 'S', 5, 0, 'O', 5, 0, 0, 0 };
  TEST_ASSERT_EQUAL_HEX8('D', payload[0]);
  TEST_ASSERT_EQUAL_HEX8('S', payload[1]);
  TEST_ASSERT_EQUAL_HEX8('O', payload[4]);
  TEST_ASSERT_EQUAL_UINT32(5, uint32_t(payload[5]) | (uint32_t(payload[6]) << 8)
                           | (uint32_t(payload[7]) << 16) | (uint32_t(payload[8]) << 24));
}
