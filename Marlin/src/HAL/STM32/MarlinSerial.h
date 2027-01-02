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

#include "../../inc/MarlinConfigPre.h"

#if ENABLED(EMERGENCY_PARSER)
  #include "../../feature/e_parser.h"
#endif

#if ENABLED(SERIAL_DMA)
  #include "HardwareSerial.h"
#endif

#include "../../core/serial_hook.h"

#ifdef USBCON
  #include <USBSerial.h>
  typedef ForwardSerial1Class< decltype(SerialUSB) > DefaultSerial1;
  extern DefaultSerial1 MSerialUSB;
  #define USB_SERIAL_PORT(...) MSerialUSB
#endif

#define SERIAL_INDEX_MIN 1
#define SERIAL_INDEX_MAX 9
#include "../shared/serial_ports.h"

// USART3 of an STM32H7 can receive by DMA: always (SERIAL_RX_DMA_AT_START), or switched by M575 D if it is the
// first port. The CPU would not see what the DMA writes with the D-cache on for the RAM.
#if defined(STM32H7xx) && defined(D_CACHE_DISABLED) && DISABLED(SERIAL_DMA)
  #if ENABLED(BAUD_RATE_GCODE) && SERIAL_PORT == 3
    #define HAS_M575_RX_DMA 1
  #endif
  #if ANY(HAS_M575_RX_DMA, SERIAL_RX_DMA_AT_START)
    #define HAS_RX_DMA 1
  #endif
#endif

#if defined(LCD_SERIAL_PORT) && ANY(HAS_DGUS_LCD, EXTENSIBLE_UI)
  #define LCD_SERIAL_TX_BUFFER_FREE() LCD_SERIAL.availableForWrite()
#endif

#if ENABLED(SERIAL_DMA)

  struct MarlinSerial : public HAL_HardwareSerial {
    MarlinSerial(void *peripheral) : HAL_HardwareSerial(peripheral) { }
    void begin(unsigned long baud, uint8_t config);
    inline void begin(unsigned long baud) { begin(baud, SERIAL_8N1); }
  };

#else // Arduino non-DMA

  /**
   * The core's HardwareSerial::write() queues the data, then starts the UART if it is idle.
   * An interrupt between those steps (e.g., the stepper ISR) can delay the main loop until
   * the UART has sent the data and gone idle, and write() then sends it again from an empty
   * queue, corrupting the output. To start the UART the core also masks the UART interrupt,
   * and an interrupt at that point leaves reception off until it returns, losing characters.
   * Seen in all core versions up to 3.1.0. Limit this by STM32_CORE_VERSION when one is fixed.
   */
  #define STM32_ATOMIC_SERIAL_WRITE 1

  typedef void (*usart_rx_callback_t)(serial_t * obj);

  struct MarlinSerial : public HardwareSerial {
    MarlinSerial(void *peripheral, usart_rx_callback_t rx_callback)
      : HardwareSerial(peripheral), _rx_callback(rx_callback) { }

    void begin(unsigned long baud, uint8_t config);
    inline void begin(unsigned long baud) { begin(baud, SERIAL_8N1); }

    // In single-wire half-duplex mode the core only switches back to
    // receive in read() and peek(). Do it here too, so a caller that
    // polls available() before reading (e.g., TMCStepper) sees the reply.
    int available() override {
      enableHalfDuplexRx();
      TERN_(HAS_RX_DMA, rxDmaHead());
      return HardwareSerial::available();
    }

    #if HAS_RX_DMA
      // Receive by circular DMA instead of one interrupt per byte (USART3 only)
      void setRxDma(const bool on);
      void rxDmaHead();
      // Bytes already counted by rxDmaHead() need no register reads (slow on the H7's peripheral bus):
      // the DMA position is read again only when the buffer looks empty
      int read() override { if (_serial.rx_head == _serial.rx_tail) rxDmaHead(); return HardwareSerial::read(); }
      int peek() override { if (_serial.rx_head == _serial.rx_tail) rxDmaHead(); return HardwareSerial::peek(); }
      void end() { setRxDma(false); HardwareSerial::end(); } // DMA off while the UART still has its clock
      bool rx_dma = false;
      rx_buffer_index_t rx_parsed = 0;
    #endif

    // In single-wire half-duplex mode a device such as a TMC2209 replies a
    // few bit-times after the request, so switch back to receive as soon as
    // the transmit completes instead of waiting for the next read().
    using HardwareSerial::write;
    size_t write(const uint8_t *buffer, size_t size) override;

    void _rx_complete_irq(serial_t *obj);
    FORCE_INLINE static uint8_t buffer_overruns() { return 0; } // Not implemented. Void to avoid platform-dependent code.

    protected:
      usart_rx_callback_t _rx_callback;
  };

#endif

typedef Serial1Class<MarlinSerial> MSerialT;
extern MSerialT MSerial1;
extern MSerialT MSerial2;
extern MSerialT MSerial3;
extern MSerialT MSerial4;
extern MSerialT MSerial5;
extern MSerialT MSerial6;
extern MSerialT MSerial7;
extern MSerialT MSerial8;
extern MSerialT MSerial9;
extern MSerialT MSerial10;
extern MSerialT MSerialLP1;
