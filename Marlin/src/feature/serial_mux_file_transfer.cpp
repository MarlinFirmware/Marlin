/**
 * Marlin 3D Printer Firmware
 * Serial multiplex framing peer for ESP3D communication protocol drafts.
 */
#include "../inc/MarlinConfigPre.h"

#if ENABLED(SERIAL_MUX_FILE_TRANSFER)

#include "../sd/cardreader.h"
#include "serial_mux_file_transfer.h"

SerialMuxFileTransfer serialMuxFileTransfer[NUM_SERIAL];

void SerialMuxFileTransfer::reset() {
  state = RESYNC;
  message_class = 0;
  payload_length = 0;
  payload_received = 0;
}

void SerialMuxFileTransfer::resyncTo(const uint8_t data) {
  state = data == SERIAL_MUX_SOF0 ? SOF1 : RESYNC;
}

void SerialMuxFileTransfer::sendFrame(const MessageClass cls,
                                      const uint8_t *body,
                                      const uint16_t body_length) {
  uint8_t frame[7 + SERIAL_MUX_PAYLOAD_MAX];
  frame[0] = SERIAL_MUX_SOF0;
  frame[1] = SERIAL_MUX_SOF1;
  frame[2] = SERIAL_MUX_VERSION;
  frame[3] = cls;
  frame[4] = 0;
  frame[5] = body_length & 0xFF;
  frame[6] = (body_length >> 8) & 0xFF;

  for (uint16_t i = 0; i < body_length; ++i)
    frame[7 + i] = body[i];

  for (uint16_t i = 0; i < 7 + body_length; ++i)
    SERIAL_IMPL.write(frame[i]);
}

void SerialMuxFileTransfer::handleStatusRequest() {
  const uint8_t transfer_state = transfer_active ? (uint8_t)'U' : (uint8_t)'O';
  uint8_t reply[6] = {'R', 'S', 2, 0, transfer_state, 1};
  sendFrame(CLASS_FILE, reply, sizeof(reply));
}

bool SerialMuxFileTransfer::handleStartUpload(const uint8_t *message,
                                               const uint16_t length) {
  if (length < 4 || transfer_active) return false;

  const uint8_t path_len = message[4];
  if (length < 5 + path_len) return false;

  const uint16_t name_offset = 5 + path_len;
  if (name_offset >= length) return false;

  const uint8_t name_len = message[name_offset];
  const uint16_t size_offset = name_offset + 1 + name_len;
  if (name_len == 0 || size_offset + 4 > length) return false;

  if (name_len >= sizeof(transfer_filename)) return false;
  for (uint8_t i = 0; i < name_len; ++i)
    transfer_filename[i] = (char)message[name_offset + 1 + i];
  transfer_filename[name_len] = '\0';

  expected_size = message[size_offset]
                | ((uint32_t)message[size_offset + 1] << 8)
                | ((uint32_t)message[size_offset + 2] << 16)
                | ((uint32_t)message[size_offset + 3] << 24);

  card.mount();
  card.openFileWrite(transfer_filename);
  if (!card.isFileOpen()) {
    transfer_filename[0] = '\0';
    return false;
  }

  transfer_active = true;
  transfer_error = false;
  processed_size = 0;
  last_packet_id = 0;
  have_last_packet_id = false;
  transfer_timeout = millis() + transfer_timeout_ms;
  return true;
}

void SerialMuxFileTransfer::handleUploadPacket(const uint8_t *message,
                                                const uint16_t length) {
  uint8_t reply[9] = {'P', 'U', 5, 0, 'E', 0, 0, 0, 0};
  if (length < 8 || !transfer_active) {
    sendFrame(CLASS_FILE, reply, sizeof(reply));
    return;
  }

  const uint32_t packet_id = message[4]
                           | ((uint32_t)message[5] << 8)
                           | ((uint32_t)message[6] << 16)
                           | ((uint32_t)message[7] << 24);

  reply[5] = message[4]; reply[6] = message[5];
  reply[7] = message[6]; reply[8] = message[7];

  if (transfer_error) {
    sendFrame(CLASS_FILE, reply, sizeof(reply));
    return;
  }

  if (have_last_packet_id && packet_id == last_packet_id) {
    reply[4] = 'O';
    sendFrame(CLASS_FILE, reply, sizeof(reply));
    return;
  }

  const uint32_t expected_id = have_last_packet_id ? last_packet_id + 1 : 0;
  if (packet_id != expected_id) {
    sendFrame(CLASS_FILE, reply, sizeof(reply));
    return;
  }

  const uint16_t chunk_size = length - 8;
  if (chunk_size && card.write((void *)(message + 8), chunk_size) != (int16_t)chunk_size) {
    transfer_error = true;
    abortTransfer();
    sendFrame(CLASS_FILE, reply, sizeof(reply));
    return;
  }

  processed_size += chunk_size;
  last_packet_id = packet_id;
  have_last_packet_id = true;
  reply[4] = 'O';
  transfer_timeout = millis() + transfer_timeout_ms;
  sendFrame(CLASS_FILE, reply, sizeof(reply));
}

void SerialMuxFileTransfer::handleUploadEnd() {
  uint8_t reply[5] = {'U', 'E', 1, 0, 'E'};
  if (!transfer_active) {
    sendFrame(CLASS_FILE, reply, sizeof(reply));
    return;
  }

  if (!transfer_error && (expected_size == 0 || processed_size == expected_size)) {
    card.closefile();
    card.release();
    transfer_active = false;
    transfer_filename[0] = '\0';
    reply[4] = 'O';
  }
  else {
    abortTransfer();
  }

  sendFrame(CLASS_FILE, reply, sizeof(reply));
}

void SerialMuxFileTransfer::abortTransfer() {
  if (transfer_active) {
    card.closefile();
    if (transfer_filename[0]) card.removeFile(transfer_filename);
    card.release();
  }
  transfer_active = false;
  transfer_error = false;
  transfer_filename[0] = '\0';
  processed_size = 0;
  expected_size = 0;
}

void SerialMuxFileTransfer::handleAbort() {
  abortTransfer();
  uint8_t reply[5] = {'U', 'E', 1, 0, 'A'};
  sendFrame(CLASS_FILE, reply, sizeof(reply));
}

void SerialMuxFileTransfer::handleV1File(const uint8_t *message,
                                         const uint16_t length) {
  if (length < 4) return;

  const uint16_t inner_length = message[2] | ((uint16_t)message[3] << 8);
  if (4 + inner_length > length) return;

  const uint8_t *payload = message + 4;

  if (message[0] == 'S' && message[1] == 'R') {
    handleStatusRequest();
  } else if (message[0] == 'S' && message[1] == 'U') {
    uint8_t reply[5] = {'U', 'S', 1, 0, 'E'};
    if (transfer_active) reply[4] = 'B';
    else if (handleStartUpload(message, 4 + inner_length)) reply[4] = 'O';
    sendFrame(CLASS_FILE, reply, sizeof(reply));
  } else if (message[0] == 'U' && message[1] == 'P') {
    handleUploadPacket(message, 4 + inner_length);
  } else if (message[0] == 'E' && message[1] == 'U') {
    handleUploadEnd();
  } else if (message[0] == 'C' && message[1] == 'M') {
    if (inner_length && payload[0] == 'A') handleAbort();
  }
}

void SerialMuxFileTransfer::dispatch() {
  if (message_class == CLASS_FILE)
    handleV1File(payload, payload_length);
}

void SerialMuxFileTransfer::receive(const uint8_t data) {
  transfer_timeout = transfer_active ? transfer_timeout : transfer_timeout;

  switch (state) {
    case RESYNC:
      resyncTo(data);
      break;
    case SOF1:
      if (data == SERIAL_MUX_SOF1) state = VER;
      else resyncTo(data);
      break;
    case VER:
      if (data == SERIAL_MUX_VERSION) state = CLASS;
      else reset();
      break;
    case CLASS:
      if (data == CLASS_CMD || data == CLASS_RSP || data == CLASS_FILE) {
        message_class = data;
        state = FLAGS;
      } else reset();
      break;
    case FLAGS:
      if (data == 0) state = LEN_LOW;
      else reset();
      break;
    case LEN_LOW:
      payload_length = data;
      payload_received = 0;
      state = LEN_HIGH;
      break;
    case LEN_HIGH:
      payload_length |= (uint16_t)data << 8;
      if (payload_length > SERIAL_MUX_PAYLOAD_MAX) reset();
      else state = payload_length ? PAYLOAD : CLASS;
      if (payload_length == 0) {
        dispatch();
        reset();
      }
      break;
    case PAYLOAD:
      payload[payload_received++] = data;
      if (payload_received == payload_length) {
        dispatch();
        reset();
      }
      break;
  }
}

void SerialMuxFileTransfer::idle() {
  if (transfer_active && ELAPSED(millis(), transfer_timeout))
    abortTransfer();
}

#endif // SERIAL_MUX_FILE_TRANSFER
