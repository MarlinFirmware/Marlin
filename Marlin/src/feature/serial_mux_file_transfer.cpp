/**
 * Marlin 3D Printer Firmware
 * Serial multiplex framing peer for ESP3D communication protocol drafts.
 *
 * Copyright (c) 2026 MarlinFirmware
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */
#include "../inc/MarlinConfigPre.h"

#if ENABLED(SERIAL_MUX_FILE_TRANSFER)

#include "../sd/cardreader.h"
#include "serial_mux_file_transfer.h"

SerialMuxFileTransfer serialMuxFileTransfer;

void SerialMuxFileTransfer::setFrameWrite(FrameWriteCallback callback, void *context) {
  frame_write = callback;
  frame_write_context = context;
}

void SerialMuxFileTransfer::setFrameFlush(FrameFlushCallback callback, void *context) {
  frame_flush = callback;
  frame_write_context = context;
}

void SerialMuxFileTransfer::sendUploadPacketAck(const uint8_t reply[9]) {
  sendFrame(CLASS_FILE, reply, 9);
  sendFrame(CLASS_FILE, reply, 9);
}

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
  if (!frame_write) return;

  const uint8_t header[7] = {
    SERIAL_MUX_SOF0,
    SERIAL_MUX_SOF1,
    SERIAL_MUX_VERSION,
    cls,
    0,
    (uint8_t)(body_length & 0xFF),
    (uint8_t)((body_length >> 8) & 0xFF)
  };

  for (uint8_t i = 0; i < sizeof(header); ++i)
    frame_write(frame_write_context, header[i]);
  for (uint16_t i = 0; i < body_length; ++i)
    frame_write(frame_write_context, body[i]);
  if (frame_flush) frame_flush(frame_write_context);
}

void SerialMuxFileTransfer::sendDownloadPacket() {
  if (!download_active) return;

  if (download_size == 0) {
    uint8_t reply[4] = {'E', 'D', 0, 0};
    sendFrame(CLASS_FILE, reply, sizeof(reply));
    return;
  }

  const uint32_t offset = download_packet_id * 1024U;
  if (offset >= download_size) {
    uint8_t reply[4] = {'E', 'D', 0, 0};
    sendFrame(CLASS_FILE, reply, sizeof(reply));
    return;
  }

  card.setIndex(offset);
  const uint32_t remaining = download_size - offset;
  const uint16_t chunk_size = remaining > 1024 ? 1024 : (uint16_t)remaining;

  uint8_t *reply = payload;
  reply[0] = 'D'; reply[1] = 'P';
  reply[2] = (4 + chunk_size) & 0xFF;
  reply[3] = ((4 + chunk_size) >> 8) & 0xFF;
  reply[4] = download_packet_id & 0xFF;
  reply[5] = (download_packet_id >> 8) & 0xFF;
  reply[6] = (download_packet_id >> 16) & 0xFF;
  reply[7] = (download_packet_id >> 24) & 0xFF;

  if (card.read(reply + 8, chunk_size) != (int16_t)chunk_size) {
    abortDownload();
    return;
  }

  transfer_timeout = millis() + transfer_timeout_ms;
  sendFrame(CLASS_FILE, reply, 8 + chunk_size);
}

bool SerialMuxFileTransfer::handleStartDownload(const uint8_t *message,
                                                  const uint16_t length) {
  if (length < 4 || transfer_active || download_active || card.isStillPrinting()) return false;
  const uint8_t path_len = message[0];
  if ((uint16_t)length < (uint16_t)(1 + path_len)) return false;
  const uint16_t name_offset = 1 + path_len;
  if (name_offset >= length) return false;

  const uint8_t name_len = message[name_offset];
  if (name_len == 0 || name_offset + 1 + name_len > length) return false;
  if (name_len >= sizeof(transfer_filename)) return false;

  for (uint16_t i = 0; i + 1 < name_len; ++i)
    if (message[name_offset + 1 + i] == '.' && message[name_offset + 2 + i] == '.') return false;

  for (uint8_t i = 0; i < name_len; ++i)
    transfer_filename[i] = (char)message[name_offset + 1 + i];
  transfer_filename[name_len] = '\0';

  const uint8_t *path = message + 1;
  if (path_len >= 4 && path[0] == '/' && path[1] == 'l' && path[2] == 'c' && path[3] == 'd') {
#if ENABLED(VOLUME_SD_LCD)
    card.selectMediaSDCardLCD();
#endif
  } else if (path_len >= 4 && path[0] == '/' && path[1] == 'u' && path[2] == 's' && path[3] == 'b') {
#if HAS_USB_FLASH_DRIVE
    card.selectMediaFlashDrive();
#endif
  } else if (path_len >= 3 && path[0] == '/' && path[1] == 's' && path[2] == 'd') {
#if HAS_SDCARD
    card.selectMediaSDCard();
#endif
  }

  if (!card.isMounted()) card.mount();
  if (!card.isMounted() || !card.fileExists(transfer_filename)) {
    transfer_filename[0] = '\0';
    return false;
  }

  card.openFileRead(transfer_filename);
  if (!card.isFileOpen()) {
    transfer_filename[0] = '\0';
    return false;
  }

  download_active = true;
  download_packet_id = 0;
  download_size = card.getFileSize();
  transfer_timeout = millis() + transfer_timeout_ms;
  sendDownloadPacket();
  return true;
}

void SerialMuxFileTransfer::handleDownloadPacketAck(const uint8_t *message,
                                                     const uint16_t length) {
  if (!download_active || length < 5) { abortDownload(); return; }
  if (message[0] != 'O') { abortDownload(); return; }
  const uint32_t ack_id = message[1] | ((uint32_t)message[2] << 8)
                        | ((uint32_t)message[3] << 16) | ((uint32_t)message[4] << 24);
  if (ack_id != download_packet_id) { abortDownload(); return; }
  ++download_packet_id;
  transfer_timeout = millis() + transfer_timeout_ms;
  sendDownloadPacket();
}

void SerialMuxFileTransfer::handleDownloadRetransmit(const uint8_t *message,
                                                      const uint16_t length) {
  if (!download_active || length < 4) return;
  download_packet_id = message[0] | ((uint32_t)message[1] << 8)
                     | ((uint32_t)message[2] << 16) | ((uint32_t)message[3] << 24);
  transfer_timeout = millis() + transfer_timeout_ms;
  sendDownloadPacket();
}

void SerialMuxFileTransfer::handleDownloadEnd() {
  if (!download_active) return;
  card.closefile();
  download_active = false;
  transfer_filename[0] = '\0';
  download_packet_id = 0;
  download_size = 0;
  transfer_timeout = 0;
}

void SerialMuxFileTransfer::abortDownload() {
  if (download_active) card.closefile();
  download_active = false;
  transfer_filename[0] = '\0';
  download_packet_id = 0;
  download_size = 0;
  transfer_timeout = 0;
}

void SerialMuxFileTransfer::handleStatusRequest() {
  if (!transfer_active && !download_active) {
    uint8_t reply[6] = {'R', 'S', 2, 0, 'O', 1};
    sendFrame(CLASS_FILE, reply, sizeof(reply));
    return;
  }

  const bool upload = transfer_active;
  const char state = upload ? 'U' : 'D';
  const uint32_t total = upload ? expected_size : download_size;
  const uint32_t processed = upload ? processed_size : (download_packet_id * 1024U);
  const uint32_t last_id = upload
    ? (have_last_packet_id ? last_packet_id : 0xFFFFFFFFUL)
    : download_packet_id;

  const char *slash = strrchr(transfer_filename, '/');
  const char *name = slash ? slash + 1 : transfer_filename;
  const char *path = transfer_filename;
  char path_buf[256] = {};

  if (slash) {
    const size_t path_len = slash - transfer_filename;
    if (path_len >= sizeof(path_buf)) { sendFrame(CLASS_FILE, (const uint8_t *)"RS", 2); return; }
    memcpy(path_buf, transfer_filename, path_len);
    path_buf[path_len] = '\0';
    path = path_buf;
  } else {
    path = "/";
  }

  const uint8_t path_len = strnlen(path, 255);
  const uint8_t name_len = strnlen(name, 255);
  uint8_t reply[256];
  reply[0] = 'R'; reply[1] = 'S'; reply[4] = state;
  reply[5] = path_len;
  memcpy(reply + 6, path, path_len);
  reply[6 + path_len] = name_len;
  memcpy(reply + 7 + path_len, name, name_len);

  uint16_t pos = 7 + path_len + name_len;
  for (uint8_t i = 0; i < 4; ++i) reply[pos++] = (total >> (8 * i)) & 0xFF;
  for (uint8_t i = 0; i < 4; ++i) reply[pos++] = (processed >> (8 * i)) & 0xFF;
  for (uint8_t i = 0; i < 4; ++i) reply[pos++] = (last_id >> (8 * i)) & 0xFF;

  reply[2] = pos - 4;
  reply[3] = (reply[2] >> 8) & 0xFF;
  sendFrame(CLASS_FILE, reply, pos);
}

bool SerialMuxFileTransfer::handleStartUpload(const uint8_t *message,
                                               const uint16_t length) {
  if (length < 5 || transfer_active || download_active || card.isStillPrinting()) return false;

  const uint8_t path_len = message[0];
  if ((uint16_t)length < (uint16_t)(1 + path_len)) return false;

  // Marlin media selection is explicit: a path beginning with /sd uses SD;
  // a root path uses the currently selected media. Nested directories are
  // accepted only when CardReader can resolve them in the current volume.
  const uint8_t *path = message + 1;
  if (path_len >= 4 && path[0] == '/' && path[1] == 'l' && path[2] == 'c' && path[3] == 'd') {
#if ENABLED(VOLUME_SD_LCD)
    card.selectMediaSDCardLCD();
#endif
  } else if (path_len >= 4 && path[0] == '/' && path[1] == 'u' && path[2] == 's' && path[3] == 'b') {
#if HAS_USB_FLASH_DRIVE
    card.selectMediaFlashDrive();
#endif
  } else if (path_len >= 3 && path[0] == '/' && path[1] == 's' && path[2] == 'd') {
#if HAS_SDCARD
    card.selectMediaSDCard();
#endif
  }

  const uint16_t name_offset = 1 + path_len;
  if (name_offset >= length) return false;

  const uint8_t name_len = message[name_offset];
  const uint16_t size_offset = name_offset + 1 + name_len;
  if (name_len == 0 || size_offset + 4 > length) return false;

  if (name_len >= sizeof(transfer_filename)) return false;
  if (message[name_offset + 1] == '/') return false;
  for (uint16_t i = 0; i + 1 < name_len; ++i)
    if (message[name_offset + 1 + i] == '.' && message[name_offset + 2 + i] == '.') return false;

  for (uint8_t i = 0; i < name_len; ++i)
    transfer_filename[i] = (char)message[name_offset + 1 + i];
  transfer_filename[name_len] = '\0';

  expected_size = message[size_offset]
                | ((uint32_t)message[size_offset + 1] << 8)
                | ((uint32_t)message[size_offset + 2] << 16)
                | ((uint32_t)message[size_offset + 3] << 24);

  if (!card.isMounted()) card.mount();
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
  if (length < 4 || !transfer_active) {
    sendUploadPacketAck(reply);
    return;
  }

  const uint32_t packet_id = message[0]
                           | ((uint32_t)message[1] << 8)
                           | ((uint32_t)message[2] << 16)
                           | ((uint32_t)message[3] << 24);

  reply[5] = message[0]; reply[6] = message[1];
  reply[7] = message[2]; reply[8] = message[3];

  if (transfer_error) {
    sendUploadPacketAck(reply);
    return;
  }

  if (have_last_packet_id && packet_id == last_packet_id) {
    reply[4] = 'O';
    sendUploadPacketAck(reply);
    return;
  }

  const uint32_t expected_id = have_last_packet_id ? last_packet_id + 1 : 0;
  if (packet_id != expected_id) {
    sendUploadPacketAck(reply);
    return;
  }

  const uint16_t chunk_size = length - 4;
  if (chunk_size && card.write((void *)(message + 4), (uint16_t)chunk_size) != (int16_t)chunk_size) {
    transfer_error = true;
    abortTransfer();
    sendUploadPacketAck(reply);
    return;
  }

  processed_size += chunk_size;
  last_packet_id = packet_id;
  have_last_packet_id = true;
  reply[4] = 'O';
  transfer_timeout = millis() + transfer_timeout_ms;
  sendUploadPacketAck(reply);
}

void SerialMuxFileTransfer::handleUploadEnd() {
  uint8_t reply[5] = {'U', 'E', 1, 0, 'E'};
  if (!transfer_active) {
    sendFrame(CLASS_FILE, reply, sizeof(reply));
    return;
  }

  if (!transfer_error && processed_size == expected_size) {
    card.closefile();
    transfer_active = false;
    transfer_filename[0] = '\0';
    transfer_timeout = 0;
    have_last_packet_id = false;
    last_packet_id = 0;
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
  }
  transfer_active = false;
  transfer_error = false;
  transfer_timeout = 0;
  transfer_filename[0] = '\0';
  processed_size = 0;
  expected_size = 0;
  have_last_packet_id = false;
  last_packet_id = 0;
}

void SerialMuxFileTransfer::handleAbort() {
  abortTransfer();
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
    if (transfer_active || download_active) reply[4] = 'B';
    else if (handleStartUpload(payload, inner_length)) reply[4] = 'O';
    sendFrame(CLASS_FILE, reply, sizeof(reply));
  } else if (message[0] == 'S' && message[1] == 'D') {
    uint8_t reply[5] = {'D', 'S', 1, 0, 'E'};
    if (transfer_active || download_active) reply[4] = 'B';
    else if (handleStartDownload(payload, inner_length)) {
      uint8_t ds_reply[9] = {'D', 'S', 5, 0, 'O', 0, 0, 0, 0};
      ds_reply[5] = download_size & 0xFF;
      ds_reply[6] = (download_size >> 8) & 0xFF;
      ds_reply[7] = (download_size >> 16) & 0xFF;
      ds_reply[8] = (download_size >> 24) & 0xFF;
      sendFrame(CLASS_FILE, ds_reply, sizeof(ds_reply));
      sendDownloadPacket();
      return;
    }
    sendFrame(CLASS_FILE, reply, 5);
  } else if (message[0] == 'P' && message[1] == 'D') {
    handleDownloadPacketAck(payload, inner_length);
  } else if (message[0] == 'N' && message[1] == 'K') {
    handleDownloadRetransmit(payload, inner_length);
  } else if (message[0] == 'D' && message[1] == 'E') {
    handleDownloadEnd();
  } else if (message[0] == 'C' && message[1] == 'M') {
    if (inner_length && payload[0] == 'A') {
      if (download_active) abortDownload();
      if (transfer_active) handleAbort();
    }
  } else if (message[0] == 'U' && message[1] == 'P') {
    handleUploadPacket(payload, inner_length);
  } else if (message[0] == 'E' && message[1] == 'U') {
    handleUploadEnd();
  }
}

void SerialMuxFileTransfer::dispatch() {
  if (message_class == CLASS_FILE) {
    handleV1File(payload, payload_length);
  } else if (message_class == CLASS_CMD) {
    for (uint16_t i = 0; i < payload_length && cmd_write < sizeof(cmd_bytes); ++i)
      cmd_bytes[cmd_write++] = payload[i];
  }
}

int SerialMuxFileTransfer::available() {
  idle();
  return cmd_write - cmd_read;
}

int SerialMuxFileTransfer::read() {
  idle();
  if (cmd_read == cmd_write) return -1;
  const int data = cmd_bytes[cmd_read++];
  if (cmd_read == cmd_write) cmd_read = cmd_write = 0;
  return data;
}

void SerialMuxFileTransfer::receive(const uint8_t data) {
  switch (state) {
    case RESYNC:
      if (data == SERIAL_MUX_SOF0) state = SOF1;
      else if (cmd_write < sizeof(cmd_bytes)) cmd_bytes[cmd_write++] = data;
      break;
    case SOF1:
      if (data == SERIAL_MUX_SOF1) state = VER;
      else {
        if (cmd_write < sizeof(cmd_bytes)) cmd_bytes[cmd_write++] = SERIAL_MUX_SOF0;
        if (cmd_write < sizeof(cmd_bytes)) cmd_bytes[cmd_write++] = data;
        state = RESYNC;
      }
      break;
    case VER:
      if (data == SERIAL_MUX_VERSION) state = CLASS;
      else {
        if (cmd_write < sizeof(cmd_bytes)) cmd_bytes[cmd_write++] = SERIAL_MUX_SOF0;
        if (cmd_write < sizeof(cmd_bytes)) cmd_bytes[cmd_write++] = SERIAL_MUX_SOF1;
        if (cmd_write < sizeof(cmd_bytes)) cmd_bytes[cmd_write++] = data;
        reset();
      }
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
  if ((transfer_active || download_active) && transfer_timeout && ELAPSED(millis(), transfer_timeout)) {
    if (transfer_active) abortTransfer();
    else abortDownload();
  }
}

#endif // SERIAL_MUX_FILE_TRANSFER
