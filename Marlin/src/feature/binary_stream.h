/**
 * Marlin 3D Printer Firmware
 * Copyright (c) 2020 MarlinFirmware [https://github.com/MarlinFirmware/Marlin]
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

#include "../inc/MarlinConfig.h"
#include "../sd/cardreader.h"

#define BINARY_STREAM_COMPRESSION

/**
 * On the STM32H7 the D-cache is off, or (STM32H723Vx) on for the flash only, so every load from AXI SRAM
 * (where .bss and the stack are) waits for the bus: ~25 CPU cycles. DTCM answers in 0 wait states, but no
 * DMA reaches it: only for data that only the CPU touches (the packet buffer, the decoder state). The linker script
 * must have a .dtcm section (NOLOAD), so the build flag DTCM_SECTION says it has one.
 */
// The packet buffer may only be there while all data goes through the decode buffers (compression on).
#if defined(STM32H7xx) && defined(DTCM_SECTION) && ENABLED(BINARY_STREAM_COMPRESSION)
  #define BINARY_STREAM_FAST_RAM __attribute__((section(".dtcm")))
#else
  #define BINARY_STREAM_FAST_RAM
#endif

// Copy n bytes a word at a time. newlib-nano's memcpy goes a byte at a time, and with the D-cache off
// each byte is a bus access of its own. The M7 does unaligned word loads and stores (normal memory).
// The optimize attribute keeps GCC from turning the loop back into a memcpy() call.
__attribute__((optimize("no-tree-loop-distribute-patterns")))
static inline void binary_stream_copy(uint8_t *dst, const uint8_t *src, size_t n) {
  for (; n >= 8; n -= 8, src += 8, dst += 8) {
    uint32_t w0, w1;
    memcpy(&w0, src, 4); memcpy(&w1, src + 4, 4);
    memcpy(dst, &w0, 4); memcpy(dst + 4, &w1, 4);
  }
  while (n--) *dst++ = *src++;
}
#if ENABLED(BINARY_STREAM_COMPRESSION)
  // STM32 (and others?) require a word-aligned buffer for SD card transfers via DMA.
  // Two buffers in turn when the SD driver writes in the background: one fills while the other goes out.
  #ifdef SDIO_DEFERRED_WRITES
    #define BINARY_STREAM_DECODE_BUFFERS 2
    #define BINARY_STREAM_DEFER_SD  // all data goes through these buffers, so the SD writes may be deferred
  #else
    #define BINARY_STREAM_DECODE_BUFFERS 1
  #endif
  // Several blocks: the SD card gets them in one multi-block write (see BINARY_FILE_TRANSFER_SD_BUFFER_SIZE)
  #ifndef BINARY_FILE_TRANSFER_SD_BUFFER_SIZE
    #define BINARY_FILE_TRANSFER_SD_BUFFER_SIZE 512
  #endif
  static __attribute__((aligned(sizeof(size_t)))) uint8_t decode_buffers[BINARY_STREAM_DECODE_BUFFERS][BINARY_FILE_TRANSFER_SD_BUFFER_SIZE] = {};
  static uint8_t *decode_buffer = decode_buffers[0];  // the one that fills
  static constexpr size_t decode_size = BINARY_FILE_TRANSFER_SD_BUFFER_SIZE;
  // card.write() returns the count as int16_t: 32 KB comes back as -32768, so only -1 means an error
  static_assert(WITHIN(BINARY_FILE_TRANSFER_SD_BUFFER_SIZE, 512, 32768) && BINARY_FILE_TRANSFER_SD_BUFFER_SIZE % 512 == 0,
    "BINARY_FILE_TRANSFER_SD_BUFFER_SIZE must be 512 to 32768, a multiple of 512");
  // Heatshrink with a window of up to 2^BINARY_FILE_TRANSFER_HEATSHRINK_WINDOW bytes, and any lookahead:
  // the host gives both in OPEN. QUERY offers the largest window, with the lookahead that suits it best.
  #ifndef BINARY_FILE_TRANSFER_HEATSHRINK_WINDOW
    #define BINARY_FILE_TRANSFER_HEATSHRINK_WINDOW 8
  #endif
  static_assert(WITHIN(BINARY_FILE_TRANSFER_HEATSHRINK_WINDOW, 8, 15), "BINARY_FILE_TRANSFER_HEATSHRINK_WINDOW must be 8 to 15");
  #define BINARY_STREAM_HS_LOOKAHEAD (BINARY_FILE_TRANSFER_HEATSHRINK_WINDOW > 8 ? 5 : 4)  // best on G-code
  #include "../libs/fast_hsd.h"
  static BINARY_STREAM_FAST_RAM FastHSD<BINARY_FILE_TRANSFER_HEATSHRINK_WINDOW> hsd;  // much faster than heatshrink's own decoder, same format
  #if ENABLED(BINARY_FILE_TRANSFER_GCODE_DELTA)
    // G-code as templates and number differences (libs/gcode_delta.h): about a quarter of the size
    #include "../libs/gcode_delta.h"
    static BINARY_STREAM_FAST_RAM GCodeDelta gcode_delta;
    static BINARY_STREAM_FAST_RAM uint8_t gcode_delta_in[1024];  // heatshrink output, the G-code delta decoder's input
  #endif
#endif

inline bool bs_serial_data_available(const serial_index_t index) {
  return SERIAL_IMPL.available(index);
}

inline int bs_read_serial(const serial_index_t index) {
  return SERIAL_IMPL.read(index);
}

class SDFileTransferProtocol  {
public:
  // 0.2: OPEN takes more (a format this build does not take is refused, with an echo that says what to change):
  //   compression byte: bit 0 heatshrink, bit 1 G-code delta data (libs/gcode_delta.h), alone or with bit 0
  //   after the file name's 0: heatshrink window and lookahead bits (else those QUERY gives)
  static const uint16_t VERSION_MAJOR = 0, VERSION_MINOR = TERN(BINARY_STREAM_COMPRESSION, 2, 1), VERSION_PATCH = 0, TIMEOUT = 10000, IDLE_PERIOD = 1000;

private:
  struct Packet {
    struct [[gnu::packed]] Open {
      // dummy, compression, the file name and its 0, then 0 or 2 bytes
      static bool validate(char *buffer, size_t length) {
        if (length <= sizeof(Open)) return false;
        const char * const end = (const char*)memchr(buffer + sizeof(Open), '\0', length - sizeof(Open));
        if (!end) return false;
        const size_t more = length - (end + 1 - buffer);
        return more == 0 || more == 2;
      }
      static Open& decode(char *buffer) {
        data = &buffer[2];
        return *reinterpret_cast<Open*>(buffer);
      }
      bool compression_enabled() { return compression & 0x1; }
      bool gcode_delta() { return compression & 0x2; }
      bool dummy_transfer() { return dummy & 0x1; }
      static char* filename() { return data; }
      private:
        uint8_t dummy, compression;
        static char* data;  // variable length strings complicate things
    };
  };

  static bool file_open(char *filename, const uint8_t hs_window, const uint8_t hs_lookahead) {
    if (!dummy_transfer) {
      was_mounted = card.isMounted();   // Leave the media as it was when the transfer ends
      if (!was_mounted) card.mount();   // mount() starts the card again, which takes some 50 ms
      card.openFileWrite(filename);
      if (!card.isFileOpen()) return false;
    }
    transfer_active = true;
    data_waiting = 0;
    // only a real transfer: file_close() switches it off in the same case
    TERN_(BINARY_STREAM_DEFER_SD, if (!dummy_transfer) SDIO_DeferWrites(true));
    #if ENABLED(BINARY_STREAM_COMPRESSION)
      hsd.reset(hs_window, hs_lookahead);
      TERN_(BINARY_FILE_TRANSFER_GCODE_DELTA, gcode_delta.reset());
    #endif
    return true;
  }

  #if ENABLED(BINARY_STREAM_COMPRESSION)
    // Write the buffer that filled, and fill the other one next. With deferred SD writes the card
    // takes this one while the next fills; the SD driver waits for it before any other access.
    static bool write_buffer() {
      if (!dummy_transfer && card.write(decode_buffer, data_waiting) == -1) return false;
      data_waiting = 0;
      #if BINARY_STREAM_DECODE_BUFFERS > 1
        decode_buffer = decode_buffers[decode_buffer == decode_buffers[0]];
      #endif
      return true;
    }
  #endif

  #if ENABLED(BINARY_FILE_TRANSFER_GCODE_DELTA)
    // G-code delta data to G-code, into the decode buffer
    static bool gcode_delta_write(const uint8_t *in, const size_t n) {
      return gcode_delta.decode(in, n, [](const uint8_t *p, size_t len) {
        while (len) {
          const size_t k = _MIN(len, decode_size - data_waiting);
          binary_stream_copy(&decode_buffer[data_waiting], p, k);
          data_waiting += k; p += k; len -= k;
          if (data_waiting == decode_size && !write_buffer()) return false;
        }
        return true;
      });
    }
  #endif

  static bool file_write(char *buffer, const size_t length) {
    #if ENABLED(BINARY_STREAM_COMPRESSION)
      #if ENABLED(BINARY_FILE_TRANSFER_GCODE_DELTA)
        if (delta) {
          const uint8_t * const in = reinterpret_cast<uint8_t*>(buffer);
          if (!compression) return gcode_delta_write(in, length);
          for (size_t taken = 0;;) {
            size_t used;
            const size_t n = hsd.decode(in + taken, length - taken, gcode_delta_in, sizeof(gcode_delta_in), &used);
            taken += used;
            if (n && !gcode_delta_write(gcode_delta_in, n)) return false;
            if (n < sizeof(gcode_delta_in) && taken == length) break;  // all input decoded
          }
          return true;
        }
      #endif
      if (compression) {
        const uint8_t * const in = reinterpret_cast<uint8_t*>(buffer);
        size_t taken = 0;
        for (;;) {
          size_t used;
          data_waiting += hsd.decode(in + taken, length - taken, &decode_buffer[data_waiting], decode_size - data_waiting, &used);
          taken += used;
          if (data_waiting == decode_size) {   // full: write it, then decode the rest
            if (!write_buffer()) return false;
          }
          else if (taken == length) break;              // all input decoded
        }
        return true;
      }
      // Plain data goes through the same buffer: the SD card gets whole multi-block writes, not one
      // small write per packet.
      for (size_t taken = 0; taken < length;) {
        const size_t n = _MIN(length - taken, decode_size - data_waiting);
        binary_stream_copy(&decode_buffer[data_waiting], reinterpret_cast<const uint8_t*>(buffer) + taken, n);
        data_waiting += n;
        taken += n;
        if (data_waiting == decode_size) {
          if (!write_buffer()) return false;
        }
      }
      return true;
    #else
      return (dummy_transfer || card.write(buffer, length) >= 0);
    #endif
  }

  static bool file_close() {
    // G-code delta data that stops inside a line is broken: no file
    if (TERN0(BINARY_FILE_TRANSFER_GCODE_DELTA, delta && !gcode_delta.finished())) { transfer_abort(); return false; }
    if (!dummy_transfer) {
      #if ENABLED(BINARY_STREAM_COMPRESSION)
        // flush any buffered data
        if (data_waiting && !write_buffer()) { TERN_(BINARY_STREAM_DEFER_SD, SDIO_DeferWrites(false)); return false; }
      #endif
      // the last deferred write has to be on the card before the file is closed
      #if ENABLED(BINARY_STREAM_DEFER_SD)
        if (!SDIO_DeferWrites(false)) return false;
      #endif
      card.closefile();
      if (!was_mounted) card.release();
    }
    transfer_active = false;
    return true;
  }

  // Whether this build decodes the data OPEN asks for. If not, it says what to change: an option of this
  // build, or of the host (ESP3D's gcode-compress, in parentheses).
  static bool format_ok(const uint8_t window, const uint8_t lookahead) {
    #if DISABLED(BINARY_FILE_TRANSFER_GCODE_DELTA)
      if (delta) { SERIAL_ECHO_MSG("Binary transfer: G-code delta needs BINARY_FILE_TRANSFER_GCODE_DELTA, or send it without (--no-delta)"); return false; }
    #endif
    if (compression && !hsd.fits(window, lookahead)) {
      if (window > BINARY_FILE_TRANSFER_HEATSHRINK_WINDOW)
        SERIAL_ECHO_MSG("Binary transfer: heatshrink window ", window, " needs BINARY_FILE_TRANSFER_HEATSHRINK_WINDOW ", window, ", or send window ", BINARY_FILE_TRANSFER_HEATSHRINK_WINDOW, " (--window=", BINARY_FILE_TRANSFER_HEATSHRINK_WINDOW, ")");
      else
        SERIAL_ECHO_MSG("Binary transfer: no heatshrink with window ", window, " and lookahead ", lookahead);
      return false;
    }
    return true;
  }

  static void transfer_abort() {
    TERN_(BINARY_STREAM_DEFER_SD, SDIO_DeferWrites(false));
    if (!dummy_transfer) {
      card.closefile();
      card.removeFile(card.filename);
      if (!was_mounted) card.release();
    }
    transfer_active = false;
    return;
  }

  enum class FileTransfer : uint8_t { QUERY, OPEN, CLOSE, WRITE, ABORT };

  static size_t data_waiting, idle_timeout;
  static TDelay<TIMEOUT> transfer_timeout;
  static bool transfer_active, dummy_transfer, compression, delta, was_mounted;

public:

  // The host is gone: close an unfinished file (it is removed)
  static void end() { if (transfer_active) transfer_abort(); }

  static void idle() {
    // If a transfer is interrupted and a file is left open, abort it after TIMEOUT ms
    static TDelay<IDLE_PERIOD> idle_timeout;
    const uint16_t ms = millis16();
    if (transfer_active && idle_timeout.elapsed(ms)) {
      idle_timeout.prime(ms);
      if (transfer_timeout.elapsed(ms)) transfer_abort();
    }
  }

  static void process(uint8_t packet_type, char *buffer, const uint16_t length) {
    transfer_timeout.prime();
    switch (static_cast<FileTransfer>(packet_type)) {
      case FileTransfer::QUERY:
        SERIAL_ECHO(F("PFT:version:"), VERSION_MAJOR, C('.'), VERSION_MINOR, C('.'), VERSION_PATCH);
        #if ENABLED(BINARY_STREAM_COMPRESSION)
          SERIAL_ECHOLN(F(":compression:heatshrink,"), BINARY_FILE_TRANSFER_HEATSHRINK_WINDOW, C(','), BINARY_STREAM_HS_LOOKAHEAD);
        #else
          SERIAL_ECHOLNPGM(":compression:none");
        #endif
        break;
      case FileTransfer::OPEN:
        // Opening a file for writing ends a print from the media (CardReader has one file), so a print
        // that runs or is paused keeps the media: the upload is refused.
        if (transfer_active || card.isPrinting() || card.isPaused())
          SERIAL_ECHOLNPGM("PFT:busy");
        else {
          if (Packet::Open::validate(buffer, length)) {
            auto packet = Packet::Open::decode(buffer);
            compression = packet.compression_enabled();
            delta = packet.gcode_delta();
            dummy_transfer = packet.dummy_transfer();
            // heatshrink window and lookahead after the name's 0, else those QUERY gives
            const size_t sizes_at = strlen(packet.filename()) + 3;
            const bool given = length == sizes_at + 2;
            const uint8_t w = given ? buffer[sizes_at] : TERN(BINARY_STREAM_COMPRESSION, BINARY_FILE_TRANSFER_HEATSHRINK_WINDOW, 0),
                          l = given ? buffer[sizes_at + 1] : TERN(BINARY_STREAM_COMPRESSION, BINARY_STREAM_HS_LOOKAHEAD, 0);
            if (format_ok(w, l) && file_open(packet.filename(), w, l)) {
              SERIAL_ECHOLNPGM("PFT:success");
              break;
            }
          }
          SERIAL_ECHOLNPGM("PFT:fail");
        }
        break;
      case FileTransfer::CLOSE:
        if (transfer_active) {
          if (file_close())
            SERIAL_ECHOLNPGM("PFT:success");
          else
            SERIAL_ECHOLNPGM("PFT:ioerror");
        }
        else SERIAL_ECHOLNPGM("PFT:invalid");
        break;
      case FileTransfer::WRITE:
        if (!transfer_active)
          SERIAL_ECHOLNPGM("PFT:invalid");
        else if (!file_write(buffer, length))
          SERIAL_ECHOLNPGM("PFT:ioerror");
        break;
      case FileTransfer::ABORT:
        transfer_abort();
        SERIAL_ECHOLNPGM("PFT:success");
        break;
      default:
        SERIAL_ECHOLNPGM("PTF:invalid");
        break;
    }
  }
};

class BinaryStream {
public:
  enum class Protocol : uint8_t { CONTROL, FILE_TRANSFER };

  enum class ProtocolControl : uint8_t { SYNC = 1, CLOSE };

  enum class StreamState : uint8_t { PACKET_RESET, PACKET_WAIT, PACKET_HEADER, PACKET_DATA, PACKET_FOOTER,
                                     PACKET_PROCESS, PACKET_RESEND, PACKET_TIMEOUT, PACKET_ERROR };

  static const uint16_t PACKET_MAX_WAIT = 500, RX_TIMESLICE = 20, MAX_RETRIES = 0, VERSION_MAJOR = 0, VERSION_MINOR = 1, VERSION_PATCH = 0;

  struct Packet { // 10 byte protocol overhead, ascii with checksum and line number has a minimum of 7 increasing with line

    union Header {
      static constexpr uint16_t header_token = 0xB5AD;
      struct [[gnu::packed]] {
        uint16_t token;       // packet start token
        uint8_t sync;         // stream sync, resend id and packet loss detection
        uint8_t meta;         // 4 bit protocol,
                              // 4 bit packet type
        uint16_t size;        // data length
        uint16_t checksum;    // header checksum
      };
      uint8_t protocol() { return (meta >> 4) & 0xF; }
      uint8_t type() { return meta & 0xF; }
      void reset() { token = 0; sync = 0; meta = 0; size = 0; checksum = 0; }
      uint8_t data[2];
    };

    union Footer {
      struct [[gnu::packed]] {
        uint16_t checksum; // full packet checksum
      };
      void reset() { checksum = 0; }
      uint8_t data[1];
    };

    Header header;
    Footer footer;
    uint32_t bytes_received;
    uint16_t checksum, header_checksum;
    TDelay<PACKET_MAX_WAIT> max_wait;
    char* buffer;

    void reset() {
      header.reset();
      footer.reset();
      bytes_received = 0;
      checksum = 0;
      header_checksum = 0;
      max_wait.prime();
      buffer = nullptr;
    }
  } packet{};

  void reset() {
    sync = 0;
    packet_retries = 0;
    buffer_next_index = 0;
  }

  // fletchers 16 checksum
  uint32_t checksum(uint32_t cs, uint8_t value) {
    const uint16_t cs_low = (((cs & 0xFF) + value) % 255);
    return ((((cs >> 8) + cs_low) % 255) << 8) | cs_low;
  }

  // read the next byte from the data stream keeping track of
  // whether the stream times out from data starvation
  // takes the data variable by reference in order to return status
  bool stream_read(uint8_t& data) {
    if (stream_state != StreamState::PACKET_WAIT && packet.max_wait.elapsed()) {
      stream_state = StreamState::PACKET_TIMEOUT;
      return false;
    }
    if (!bs_serial_data_available(card.transfer_port_index)) return false;
    data = bs_read_serial(card.transfer_port_index);
    packet.max_wait.prime();
    silence.prime();
    return true;
  }

  template<const size_t buffer_size>
  void receive(char (&buffer)[buffer_size]) {
    uint8_t data = 0;
    const TDelay<RX_TIMESLICE> transfer_window;
    if (!running) { running = true; silence.prime(); }  // M28 B1 has just switched to binary mode

    #if HAS_MEDIA
      PORT_REDIRECT(SERIAL_PORTMASK(card.transfer_port_index));
    #endif

    #pragma GCC diagnostic push
    #pragma GCC diagnostic ignored "-Warray-bounds"

    while (transfer_window.pending()) {
      switch (stream_state) {
         /**
          * Data stream packet handling
          */
        case StreamState::PACKET_RESET:
          packet.reset();
          stream_state = StreamState::PACKET_WAIT;
        case StreamState::PACKET_WAIT:
          if (!stream_read(data)) { idle(); return; }  // no active packet so don't wait
          packet.header.data[1] = data;
          if (packet.header.token == packet.header.header_token) {
            packet.bytes_received = 2;
            stream_state = StreamState::PACKET_HEADER;
          }
          else {
            // stream corruption drop data
            packet.header.data[0] = data;
          }
          break;
        case StreamState::PACKET_HEADER:
          if (!stream_read(data)) break;

          packet.header.data[packet.bytes_received++] = data;
          packet.checksum = checksum(packet.checksum, data);

          // header checksum calculation can't contain the checksum
          if (packet.bytes_received == sizeof(Packet::header) - 2)
            packet.header_checksum = packet.checksum;

          if (packet.bytes_received == sizeof(Packet::header)) {
            if (packet.header.checksum == packet.header_checksum) {
              // The SYNC control packet is a special case in that it doesn't require the stream sync to be correct
              if (static_cast<Protocol>(packet.header.protocol()) == Protocol::CONTROL && static_cast<ProtocolControl>(packet.header.type()) == ProtocolControl::SYNC) {
                  SERIAL_ECHOLN(F("ss"), sync, C(','), buffer_size, C(','), VERSION_MAJOR, C('.'), VERSION_MINOR, C('.'), VERSION_PATCH);
                  stream_state = StreamState::PACKET_RESET;
                  break;
              }
              if (packet.header.sync == sync) {
                buffer_next_index = 0;
                packet.bytes_received = 0;
                if (packet.header.size) {
                  stream_state = StreamState::PACKET_DATA;
                  packet.buffer = static_cast<char *>(&buffer[0]); // multipacket buffering not implemented, always allocate whole buffer to packet
                }
                else
                  stream_state = StreamState::PACKET_PROCESS;
              }
              else if (packet.header.sync == sync - 1) {           // ok response must have been lost
                SERIAL_ECHOLNPGM("ok", packet.header.sync);  // transmit valid packet received and drop the payload
                stream_state = StreamState::PACKET_RESET;
              }
              else if (packet_retries) {
                stream_state = StreamState::PACKET_RESET; // could be packets already buffered on flow controlled connections, drop them without ack
              }
              else {
                SERIAL_ECHO_MSG("Datastream packet out of order");
                stream_state = StreamState::PACKET_RESEND;
              }
            }
            else {
              SERIAL_ECHO_MSG("Packet header(", packet.header.sync, "?) corrupt");
              stream_state = StreamState::PACKET_RESEND;
            }
          }
          break;
        case StreamState::PACKET_DATA: {
          // Take every byte that is there at once, with one checksum pass. Per byte, stream_read()
          // costs a timeout check and the port's available(), far more than the byte itself.
          const int avail = SERIAL_IMPL.available(card.transfer_port_index);  // a count, not just "any?"
          if (avail <= 0) {
            if (packet.max_wait.elapsed()) stream_state = StreamState::PACKET_TIMEOUT;
            break;
          }
          const uint16_t want = packet.header.size - packet.bytes_received;
          if (buffer_next_index + want > buffer_size) {
            SERIAL_ECHO_MSG("Datastream packet data buffer overrun");
            stream_state = StreamState::PACKET_ERROR;
            break;
          }
          // checksum()'s Fletcher-16 sums without the modulo per byte: 32 bits hold them up to 5802 bytes
          static_assert(buffer_size <= 5802, "Fletcher-16 sums would overflow");
          const uint16_t n = _MIN(uint16_t(avail), want);
          uint32_t lo = packet.checksum & 0xFF, hi = packet.checksum >> 8;
          uint8_t * const dst = reinterpret_cast<uint8_t*>(&packet.buffer[buffer_next_index]);
          for (uint16_t i = 0; i < n; i++) {
            const uint8_t d = bs_read_serial(card.transfer_port_index);
            dst[i] = d; lo += d; hi += lo;
          }
          packet.checksum = uint16_t(((hi % 255) << 8) | (lo % 255));
          packet.bytes_received += n;
          buffer_next_index += n;
          packet.max_wait.prime();

          if (packet.bytes_received == packet.header.size) {
            stream_state = StreamState::PACKET_FOOTER;
            packet.bytes_received = 0;
          }
          break;
        }
        case StreamState::PACKET_FOOTER:
          if (!stream_read(data)) break;

          packet.footer.data[packet.bytes_received++] = data;
          if (packet.bytes_received == sizeof(Packet::footer)) {
            if (packet.footer.checksum == packet.checksum) {
              stream_state = StreamState::PACKET_PROCESS;
            }
            else {
              SERIAL_ECHO_MSG("Packet(", packet.header.sync, ") payload corrupt");
              stream_state = StreamState::PACKET_RESEND;
            }
          }
          break;
        case StreamState::PACKET_PROCESS:
          sync++;
          packet_retries = 0;
          bytes_received += packet.header.size;

          SERIAL_ECHOLNPGM("ok", packet.header.sync); // transmit valid packet received
          dispatch();
          stream_state = StreamState::PACKET_RESET;
          break;
        case StreamState::PACKET_RESEND:
          if (packet_retries < MAX_RETRIES || MAX_RETRIES == 0) {
            packet_retries++;
            stream_state = StreamState::PACKET_RESET;
            SERIAL_ECHO_MSG("Resend request ", packet_retries);
            SERIAL_ECHOLNPGM("rs", sync);
          }
          else
            stream_state = StreamState::PACKET_ERROR;
          break;
        case StreamState::PACKET_TIMEOUT:
          SERIAL_ECHO_MSG("Datastream timeout");
          stream_state = StreamState::PACKET_RESEND;
          break;
        case StreamState::PACKET_ERROR:
          SERIAL_ECHOLNPGM("fe", packet.header.sync);
          reset(); // reset everything, resync required
          stream_state = StreamState::PACKET_RESET;
          break;
      }
    }

    #pragma GCC diagnostic pop
  }

  void dispatch() {
    switch (static_cast<Protocol>(packet.header.protocol())) {
      case Protocol::CONTROL:
        switch (static_cast<ProtocolControl>(packet.header.type())) {
          case ProtocolControl::CLOSE: // revert back to ASCII mode
            card.flag.binary_mode = running = false;
            break;
          default:
            SERIAL_ECHO_MSG("Unknown BinaryProtocolControl Packet");
        }
        break;
      case Protocol::FILE_TRANSFER:
        SDFileTransferProtocol::process(packet.header.type(), packet.buffer, packet.header.size); // send user data to be processed
      break;
      default:
        SERIAL_ECHO_MSG("Unsupported Binary Protocol");
    }
  }

  void idle() {
    // Some Protocols may need periodic updates without new data
    SDFileTransferProtocol::idle();
    // Only the host ends binary mode. A host that is gone (it gave up while M28 B1 waited behind a long
    // command, or it lost the link) would leave Marlin deaf to G-code: go back to G-code after TIMEOUT ms
    // without a byte.
    if (silence.elapsed()) {
      SDFileTransferProtocol::end();
      card.flag.binary_mode = running = false;
      SERIAL_ECHO_MSG("Binary transfer: no data for ", SDFileTransferProtocol::TIMEOUT / 1000, " s, back to G-code");
    }
  }

  bool running = false;  // in binary mode since the last receive()
  TDelay<SDFileTransferProtocol::TIMEOUT> silence;

  uint8_t  packet_retries, sync;
  uint16_t buffer_next_index;
  uint32_t bytes_received;
  StreamState stream_state = StreamState::PACKET_RESET;
};

extern BinaryStream binaryStream[NUM_SERIAL];
