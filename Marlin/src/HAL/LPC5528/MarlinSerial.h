/**
 * Marlin 3D Printer Firmware
 * Copyright (c) 2025 MarlinFirmware [https://github.com/MarlinFirmware/Marlin]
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

#include "LPC55S28.h"
#include <Arduino.h>

#include "../../inc/MarlinConfigPre.h"
#if ENABLED(EMERGENCY_PARSER)
  #include "../../feature/e_parser.h"
#endif
#include "../../core/serial_hook.h"

//
// Serial Ports --- if use USB CDC
//
#ifdef USBCON
  #include "../../core/serial_hook.h"
  #if ENABLED(SERIAL_RUNTIME_HOOK)
    // RuntimeSerial derives from the port it wraps, and so would be a second
    // CDCSerial with buffers of its own that the USB stack never services.
    // Give it a port that only passes everything on to UsbSerial.
    struct UsbSerialPort {
      void begin(const long baud)   { UsbSerial.begin(baud); }
      void end()                    { UsbSerial.end(); }
      int available()               { return UsbSerial.available(); }
      int read()                    { return UsbSerial.read(); }
      size_t write(const uint8_t c) { return UsbSerial.write(c); }
      void flush()                  { UsbSerial.flush(); }
      void flushTX()                { UsbSerial.flushTX(); }
      operator bool()               { return bool(UsbSerial); }
    };
    typedef RuntimeSerial<UsbSerialPort> DefaultSerial1;
  #else
    typedef ForwardSerial< decltype(UsbSerial) > DefaultSerial1;
  #endif
  extern DefaultSerial1 USBSerial;
#endif

#define SERIAL_INDEX_MIN 1
// Flexcomm 8 is dedicated to high-speed SPI and has no USART function
// (data sheet 2 "Serial interfaces"); USART8 is not defined in LPC55S28.h.
#define SERIAL_INDEX_MAX 7
#define USB_SERIAL_PORT(...) USBSerial
#include "../shared/serial_ports.h"

#if defined(LCD_SERIAL_PORT) && ANY(HAS_DGUS_LCD, EXTENSIBLE_UI)
  #define LCD_SERIAL_TX_BUFFER_FREE() LCD_SERIAL.availableForWrite()
#endif

class MarlinSerial : public HardwareSerial<RX_BUFFER_SIZE, TX_BUFFER_SIZE> {
public:

  MarlinSerial(USART_Type *UARTx) : HardwareSerial<RX_BUFFER_SIZE, TX_BUFFER_SIZE>(UARTx) { }

  void begin(uint32_t baud);

  void end() {}

  uint8_t availableForWrite() { /* flushTX(); */ return TX_BUFFER_SIZE; }

  #if ENABLED(EMERGENCY_PARSER)
    bool recv_callback(const char c) override;
  #endif
};

typedef ForwardSerial1Class<MarlinSerial> MSerialT;
extern MSerialT MSerial1;
extern MSerialT MSerial2;
extern MSerialT MSerial3;
extern MSerialT MSerial4;
extern MSerialT MSerial5;
extern MSerialT MSerial6;
extern MSerialT MSerial7;
