/**
 * Marlin 3D Printer Firmware
 * Copyright (c) 2026 MarlinFirmware
 *
 * Serial multiplex framing peer for ESP3D communication protocol drafts.
 * LGPL-2.1-or-later.
 */
#pragma once

#include "../inc/MarlinConfig.h"

#if ENABLED(SERIAL_MUX_FILE_TRANSFER)

#include "../sd/cardreader.h"

#define SERIAL_MUX_SOF0 0xE5
#define SERIAL_MUX_SOF1 0x3D
#define SERIAL_MUX_VERSION 1
#define SERIAL_MUX_PAYLOAD_MAX 1536

class SerialMuxFileTransfer {
public:
  enum MessageClass : uint8_t {
    CLASS_CMD = 0x01,
    CLASS_RSP = 0x02,
    CLASS_FILE = 0x10
  };

  void receive(const uint8_t data);
  void idle();
  void reset();

private:
  enum State : uint8_t {
    RESYNC,
    SOF1,
    VER,
    CLASS,
    FLAGS,
    LEN_LOW,
    LEN_HIGH,
    PAYLOAD
  };

  State state = RESYNC;
  uint8_t message_class = 0;
  uint16_t payload_length = 0;
  uint16_t payload_received = 0;
  uint8_t payload[SERIAL_MUX_PAYLOAD_MAX] = {};

  char transfer_filename[256] = {};
  bool transfer_active = false;
  bool transfer_error = false;
  bool have_last_packet_id = false;
  uint32_t expected_size = 0;
  uint32_t processed_size = 0;
  uint32_t last_packet_id = 0;
  millis_t transfer_timeout = 0;

  static constexpr millis_t transfer_timeout_ms = 30000;

  void dispatch();
  void resyncTo(const uint8_t data);
  void sendFrame(const MessageClass cls,
                 const uint8_t *body,
                 const uint16_t body_length);

  void handleV1File(const uint8_t *message, const uint16_t length);
  void handleStatusRequest();
  bool handleStartUpload(const uint8_t *message, const uint16_t length);
  void handleUploadPacket(const uint8_t *message, const uint16_t length);
  void handleUploadEnd();
  void handleAbort();
  void abortTransfer();
};

extern SerialMuxFileTransfer serialMuxFileTransfer[NUM_SERIAL];

#endif // SERIAL_MUX_FILE_TRANSFER
