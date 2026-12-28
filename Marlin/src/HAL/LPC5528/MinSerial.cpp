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
#ifdef TARGET_LPC5528

#include "../../inc/MarlinConfig.h"

#if ENABLED(POSTMORTEM_DEBUGGING)

#include "../shared/MinSerial.h"

/**
 * Nothing interrupt-driven runs once a fault handler owns the CPU.
 *
 * With a hardware serial port the characters go straight into the USART's
 * FIFO. With USB CDC (SERIAL_PORT -1) they go into the port's transmit
 * buffer, and the USB device's interrupt handler is called by hand to move
 * the buffer out to the host.
 */
#if SERIAL_PORT >= 1 && SERIAL_PORT <= 7
  #define MINSERIAL_USART CAT(USART, SERIAL_PORT)
#else
  extern "C" void USB0_IRQHandler();

  // Run the USB device by hand until the condition clears, or for about a second
  #define USB_PUMP_WHILE(COND) do{ \
    for (uint32_t tries = 2000000; (COND) && tries; --tries) { USB0_IRQHandler(); CDC_FlushBuffer(); } \
  }while(0)
#endif

static void TX(char c) {
  #ifdef MINSERIAL_USART
    while (!(MINSERIAL_USART->FIFOSTAT & USART_FIFOSTAT_TXNOTFULL_MASK)) { /* wait for FIFO space */ }
    MINSERIAL_USART->FIFOWR = (uint32_t)c & USART_FIFOWR_TXDATA_MASK;
  #else
    auto &tx = UsbSerial.transmit_buffer;
    USB_PUMP_WHILE(tx.full());
    if (tx.full()) return;                          // The host is not reading
    tx.write(c);
    if (c == '\n') USB_PUMP_WHILE(!tx.empty());     // Send each line, since a reset follows the report
  #endif
}

void install_min_serial() { HAL_min_serial_out = &TX; }

#if DISABLED(DYNAMIC_VECTORTABLE)
  extern "C" {
    __attribute__((naked)) void JumpHandler_ASM() {
      __asm__ __volatile__ (
        "b CommonHandler_ASM\n"
      );
    }
    void __attribute__((naked, alias("JumpHandler_ASM"))) HardFault_Handler();
    void __attribute__((naked, alias("JumpHandler_ASM"))) BusFault_Handler();
    void __attribute__((naked, alias("JumpHandler_ASM"))) UsageFault_Handler();
    void __attribute__((naked, alias("JumpHandler_ASM"))) MemManage_Handler();
    void __attribute__((naked, alias("JumpHandler_ASM"))) NMI_Handler();
  }
#endif

#endif // POSTMORTEM_DEBUGGING
#endif // TARGET_LPC5528
