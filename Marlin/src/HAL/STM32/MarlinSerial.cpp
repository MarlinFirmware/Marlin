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

#include "../platforms.h"

#ifdef HAL_STM32

#include "../../inc/MarlinConfig.h"
#include "MarlinSerial.h"

#if ENABLED(EMERGENCY_PARSER)
  #include "../../feature/e_parser.h"
#endif

#ifndef USART4
  #define USART4 UART4
#endif
#ifndef USART5
  #define USART5 UART5
#endif
#ifndef USART6
  #define USART6 UART6
#endif
#ifndef USART7
  #define USART7 UART7
#endif
#ifndef USART8
  #define USART8 UART8
#endif
#ifndef USART9
  #define USART9 UART9
#endif

#if ENABLED(SERIAL_DMA)
  #define DECLARE_SERIAL_PORT(ser_num) \
    MSerialT MSerial ## ser_num (true, USART ## ser_num);
#else
  #define DECLARE_SERIAL_PORT(ser_num) \
    void _rx_complete_irq_ ## ser_num (serial_t * obj); \
    MSerialT MSerial ## ser_num (true, USART ## ser_num, &_rx_complete_irq_ ## ser_num); \
    void _rx_complete_irq_ ## ser_num (serial_t * obj) { MSerial ## ser_num ._rx_complete_irq(obj); }
#endif

#if USING_HW_SERIAL1
  DECLARE_SERIAL_PORT(1)
#endif
#if USING_HW_SERIAL2
  DECLARE_SERIAL_PORT(2)
#endif
#if USING_HW_SERIAL3
  DECLARE_SERIAL_PORT(3)
#endif
#if USING_HW_SERIAL4
  DECLARE_SERIAL_PORT(4)
#endif
#if USING_HW_SERIAL5
  DECLARE_SERIAL_PORT(5)
#endif
#if USING_HW_SERIAL6
  DECLARE_SERIAL_PORT(6)
#endif
#if USING_HW_SERIAL7
  DECLARE_SERIAL_PORT(7)
#endif
#if USING_HW_SERIAL8
  DECLARE_SERIAL_PORT(8)
#endif
#if USING_HW_SERIAL9
  DECLARE_SERIAL_PORT(9)
#endif
#if USING_HW_SERIAL10
  DECLARE_SERIAL_PORT(10)
#endif
#if USING_HW_SERIALLP1
  DECLARE_SERIAL_PORT(LP1)
#endif

void MarlinSerial::begin(unsigned long baud, uint8_t config) {
  #if ENABLED(SERIAL_DMA)
    HAL_HardwareSerial::begin(baud, config);
  #else
    #ifdef STM32H7xx
      // The handle keeps the FIFO mode of an earlier begin(), but the core starts the UART with the FIFO off
      _serial.handle.FifoMode = UART_FIFOMODE_DISABLE;
    #endif
    HardwareSerial::begin(baud, config);
    // If the UART clock is too slow for this rate the UART can stay off, and write() would wait forever
    if (_serial.uart->BRR < 16) HardwareSerial::begin(BAUDRATE, config);
    #ifdef STM32H7xx
      // Use the 16-byte FIFO, so an interrupt that comes late doesn't lose a byte (at 3 Mbaud a byte takes 3.3 us).
      // Only on STM32H7, where every UART has it: on some others (e.g., USART4 of STM32G0B1) this stops the UART.
      HAL_UARTEx_EnableFifoMode(&_serial.handle);
    #endif
    // Replace the IRQ callback with the one we have defined
    TERN_(EMERGENCY_PARSER, _serial.rx_callback = _rx_callback);
    TERN_(SERIAL_RX_DMA_AT_START, setRxDma(true));  // Only USART3: the others keep the interrupt
  #endif
}

#if DISABLED(SERIAL_DMA)

  size_t MarlinSerial::write(const uint8_t *buffer, size_t size) {
    #if STM32_ATOMIC_SERIAL_WRITE
      // Wait for space with interrupts enabled, then queue no more than
      // fits and start the UART as one step, with interrupts disabled.
      size_t n = 0;
      while (size) {
        int space;
        while (!(space = availableForWrite())) { /* The TX interrupt frees up space */ }
        const size_t len = _MIN(size, size_t(space));
        const uint32_t primask = __get_PRIMASK();
        __disable_irq();
        n += HardwareSerial::write(buffer, len);
        __set_PRIMASK(primask);
        buffer += len;
        size -= len;
      }
    #else
      const size_t n = HardwareSerial::write(buffer, size);
    #endif
    if (isHalfDuplex()) enableHalfDuplexRx();
    return n;
  }

  // This function Copyright (c) 2006 Nicholas Zambetti.
  void MarlinSerial::_rx_complete_irq(serial_t *obj) {
    // No Parity error, read byte and store it in the buffer if there is room
    unsigned char c;
    if (uart_getc(obj, &c) == 0) {

      rx_buffer_index_t i = (unsigned int)(obj->rx_head + 1) % SERIAL_RX_BUFFER_SIZE;

      // If tail overlaps head the buffer is overflowed
      // so don't write the character or advance the head.
      if (i != obj->rx_tail) {
        obj->rx_buff[obj->rx_head] = c;
        obj->rx_head = i;
      }

      #if ENABLED(EMERGENCY_PARSER)
        emergency_parser.update(static_cast<MSerialT*>(this)->emergency_state, c);
      #endif
    }
  }

  #if HAS_RX_DMA

    // Circular DMA reception (DMA1 stream 1, DMAMUX1 channel 1), like SERIAL_DMA but switched at run time
    void MarlinSerial::rxDmaHead() {
      if (!rx_dma) return;
      if (USART3->ISR & USART_ISR_ORE) USART3->ICR = USART_ICR_ORECF;  // an overrun must not stop reception
      _serial.rx_head = rx_buffer_index_t((SERIAL_RX_BUFFER_SIZE - DMA1_Stream1->NDTR) % SERIAL_RX_BUFFER_SIZE);
      #if ENABLED(EMERGENCY_PARSER)
        while (rx_parsed != _serial.rx_head) {
          emergency_parser.update(static_cast<MSerialT*>(this)->emergency_state, _serial.rx_buff[rx_parsed]);
          rx_parsed = rx_buffer_index_t((rx_parsed + 1) % SERIAL_RX_BUFFER_SIZE);
        }
      #endif
    }

    void MarlinSerial::setRxDma(const bool on) {
      if (_serial.uart != USART3 || on == rx_dma) return;
      UART_HandleTypeDef * const h = &_serial.handle;
      const uint32_t primask = __get_PRIMASK();
      __disable_irq();
      if (on) {
        HAL_UART_AbortReceive(h);                  // no more receive interrupts
        __HAL_RCC_DMA1_CLK_ENABLE();
        DMA1_Stream1->CR = 0;
        while (DMA1_Stream1->CR & DMA_SxCR_EN) { }
        DMA1->LIFCR = DMA_LIFCR_CTCIF1 | DMA_LIFCR_CHTIF1 | DMA_LIFCR_CTEIF1 | DMA_LIFCR_CDMEIF1 | DMA_LIFCR_CFEIF1;
        DMA1_Stream1->PAR = (uint32_t)&USART3->RDR;
        DMA1_Stream1->M0AR = (uint32_t)_serial.rx_buff;
        DMA1_Stream1->NDTR = SERIAL_RX_BUFFER_SIZE;
        DMA1_Stream1->FCR = 0;                     // direct mode
        DMAMUX1_Channel1->CCR = DMA_REQUEST_USART3_RX;
        DMA1_Stream1->CR = DMA_SxCR_MINC | DMA_SxCR_CIRC | DMA_SxCR_TRBUFF | DMA_SxCR_PL_1;
        _serial.rx_head = _serial.rx_tail = 0;     // bytes not read yet are dropped: switch when the line is quiet
        rx_parsed = 0;
        DMA1_Stream1->CR |= DMA_SxCR_EN;
        SET_BIT(USART3->CR3, USART_CR3_DMAR);
        rx_dma = true;
      }
      else {
        CLEAR_BIT(USART3->CR3, USART_CR3_DMAR);
        DMA1_Stream1->CR &= ~DMA_SxCR_EN;
        while (DMA1_Stream1->CR & DMA_SxCR_EN) { }
        rxDmaHead();
        rx_dma = false;
        HAL_UART_Receive_IT(h, &_serial.recv, 1); // receive interrupts again
      }
      __set_PRIMASK(primask);
    }

  #endif // HAS_RX_DMA

#endif // !SERIAL_DMA

#endif // HAL_STM32
