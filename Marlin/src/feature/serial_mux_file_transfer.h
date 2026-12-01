/**
 * Marlin 3D Printer Firmware
 * Copyright (c) 2026 MarlinFirmware
 *
 * Serial multiplex framing peer for ESP3D communication protocol drafts.
 * GPLv3 License.
 */
#pragma once

#include "../inc/MarlinConfig.h"

#if ENABLED(SERIAL_MUX_FILE_TRANSFER)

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

  typedef void (*FrameWriteCallback)(void *context, uint8_t byte);
  typedef void (*FrameFlushCallback)(void *context);

  void setFrameWrite(FrameWriteCallback callback, void *context);
  void setFrameFlush(FrameFlushCallback callback, void *context);
  void sendFrameExtern(MessageClass cls, const uint8_t *body, const uint16_t body_length) { sendFrame(cls, body, body_length); }
  void receive(const uint8_t data);
  int read();
  int available();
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

  FrameWriteCallback frame_write = nullptr;
  FrameFlushCallback frame_flush = nullptr;
  void *frame_write_context = nullptr;

  State state = RESYNC;
  uint8_t message_class = 0;
  uint16_t payload_length = 0;
  uint16_t payload_received = 0;
  uint8_t payload[SERIAL_MUX_PAYLOAD_MAX] = {};
  uint8_t cmd_bytes[SERIAL_MUX_PAYLOAD_MAX] = {};
  uint16_t cmd_read = 0;
  uint16_t cmd_write = 0;

  char transfer_filename[256] = {};
  bool transfer_active = false;
  bool download_active = false;
  bool transfer_error = false;
  bool have_last_packet_id = false;
  uint32_t expected_size = 0;
  uint32_t processed_size = 0;
  uint32_t last_packet_id = 0;
  uint32_t download_packet_id = 0;
  uint32_t download_size = 0;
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
  bool handleStartDownload(const uint8_t *message, const uint16_t length);
  void handleDownloadPacketAck(const uint8_t *message, const uint16_t length);
  void handleDownloadRetransmit(const uint8_t *message, const uint16_t length);
  void handleDownloadEnd();
  void sendDownloadPacket();
  void abortDownload();
  void sendUploadPacketAck(const uint8_t reply[9]);
};

extern SerialMuxFileTransfer serialMuxFileTransfer;

template <typename SerialT>
struct MuxSerial : public SerialBase<MuxSerial<SerialT>> {
  typedef SerialBase<MuxSerial<SerialT>> BaseClassT;
  SerialT &out;

  uint8_t rsp_bytes[256] = {};
  uint16_t rsp_count = 0;

  static void writeFrame(void *context, uint8_t byte) {
    MuxSerial *self = static_cast<MuxSerial *>(context);
    self->out.write(byte);
  }

  static void flushFrame(void *context) {
    MuxSerial *self = static_cast<MuxSerial *>(context);
    self->out.flush();
    CALL_IF_EXISTS(void, &self->out, flushTX);
  }

  NO_INLINE size_t write(uint8_t c) {
    if (rsp_count < sizeof(rsp_bytes)) rsp_bytes[rsp_count++] = c;
    if (c == '\n') {
      serialMuxFileTransfer.sendFrameExtern(SerialMuxFileTransfer::CLASS_RSP, rsp_bytes, rsp_count);
      rsp_count = 0;
    }
    return 1;
  }

  void flush() { out.flush(); }
  void begin(long br) { out.begin(br); }
  void end() { out.end(); }
  void msgDone() {
    if (rsp_count) {
      serialMuxFileTransfer.sendFrameExtern(SerialMuxFileTransfer::CLASS_RSP, rsp_bytes, rsp_count);
      rsp_count = 0;
    }
    out.msgDone();
  }
  void flushTX() { CALL_IF_EXISTS(void, &out, flushTX); }
  bool connected() { return Private::HasMember_connected<SerialT>::value ? CALL_IF_EXISTS(bool, &out, connected) : (bool)out; }

  int available(serial_index_t index) {
    while (out.available(index) > 0) {
      const int byte = out.read(index);
      if (byte >= 0) serialMuxFileTransfer.receive((uint8_t)byte);
    }
    return serialMuxFileTransfer.available();
  }

  int read(serial_index_t index) { return serialMuxFileTransfer.read(); }
  int available() { return serialMuxFileTransfer.available(); }
  int read() { return serialMuxFileTransfer.read(); }

  SerialFeature features(serial_index_t index) const {
    return CALL_IF_EXISTS(SerialFeature, &out, features, index);
  }

  MuxSerial(const bool enabled, SerialT &serial) : BaseClassT(enabled), out(serial) {
    serialMuxFileTransfer.setFrameWrite(writeFrame, this);
    serialMuxFileTransfer.setFrameFlush(flushFrame, this);
  }
};

#endif // SERIAL_MUX_FILE_TRANSFER
