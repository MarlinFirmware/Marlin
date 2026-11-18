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

/**
 * Fast I/O interfaces for STM32
 * These use GPIO register access for fast port manipulation.
 */

// ------------------------
// Public Variables
// ------------------------

/**
 * Compile-time pin table.
 *
 * The variant defines every Arduino pin it has (e.g., '#define PD4 52'), and the name
 * tells the port and bit. FastIOPins maps each Arduino pin to (port letter << 4) | bit,
 * with A = 0 ... K = 10. On every STM32 so far the GPIO ports are 0x400 apart by letter,
 * so the port address is computed. (The PortName numbering can't be used for this: it
 * skips ports a chip lacks, e.g. PortJ is 8 on the H723, which has no port I.)
 *
 * With a constant pin WRITE / READ / TOGGLE fold to one access at a fixed address.
 * With a variable pin they read one byte from FastIOPinsRAM, a copy in RAM, which is
 * faster to read than flash on some MCUs (e.g., ~16 cycles less on the H7).
 * Pins numbered as analog inputs (PIN_Ax) come after the digital pins.
 */
#if NUM_ANALOG_INPUTS > 0
  #define FASTIO_PIN_COUNT (NUM_DIGITAL_PINS + NUM_ANALOG_INPUTS)
  #define FASTIO_INDEX(IO) ((uint32_t(IO) & PNUM_MASK) < NUM_DIGITAL_PINS ? (uint32_t(IO) & PNUM_MASK) : NUM_DIGITAL_PINS + (uint32_t(IO) & PNUM_ANALOG_INDEX))
#else
  #define FASTIO_PIN_COUNT NUM_DIGITAL_PINS
  #define FASTIO_INDEX(IO) (uint32_t(IO) & PNUM_MASK)
#endif

struct FastIOPinTable { uint8_t pn[FASTIO_PIN_COUNT]; };

constexpr FastIOPinTable fastio_pin_table() {
  FastIOPinTable t{};
  for (auto &v : t.pn) v = 0xFF;  // No such pin
  #define _FASTIO_PIN(P, PORT, BIT) t.pn[FASTIO_INDEX(P)] = uint8_t(((PORT) << 4) | (BIT));
  #include "fastio_pins.h"
  #undef _FASTIO_PIN
  return t;
}

inline constexpr FastIOPinTable FastIOPins = fastio_pin_table();
inline FastIOPinTable FastIOPinsRAM = FastIOPins;

// GPIO register base of each port letter A ... K (0 if the chip lacks it)
inline constexpr uint32_t FastIOPortBase[] = {
  GPIOA_BASE, GPIOB_BASE,
  #ifdef GPIOC_BASE
    GPIOC_BASE,
  #else
    0,
  #endif
  #ifdef GPIOD_BASE
    GPIOD_BASE,
  #else
    0,
  #endif
  #ifdef GPIOE_BASE
    GPIOE_BASE,
  #else
    0,
  #endif
  #ifdef GPIOF_BASE
    GPIOF_BASE,
  #else
    0,
  #endif
  #ifdef GPIOG_BASE
    GPIOG_BASE,
  #else
    0,
  #endif
  #ifdef GPIOH_BASE
    GPIOH_BASE,
  #else
    0,
  #endif
  #ifdef GPIOI_BASE
    GPIOI_BASE,
  #else
    0,
  #endif
  #ifdef GPIOJ_BASE
    GPIOJ_BASE,
  #else
    0,
  #endif
  #ifdef GPIOK_BASE
    GPIOK_BASE
  #else
    0
  #endif
};

// True when every port the chip has sits at GPIOA_BASE + letter * 0x400
constexpr bool fastio_ports_linear() {
  for (uint32_t i = 0; i < COUNT(FastIOPortBase); ++i)
    if (FastIOPortBase[i] && FastIOPortBase[i] != GPIOA_BASE + i * 0x400UL) return false;
  return true;
}

// (letter << 4) | bit of a pin that the variant names only by its analog number
// (e.g., PA0 = PIN_A0), so it has no entry at its digital number.
inline __attribute__((noinline, cold)) uint32_t fastio_pin_lookup(const uint32_t io) {
  const PinName pn = digitalPinToPinName(io);
  const uint32_t base = uint32_t(get_GPIO_Port(STM_PORT(pn)));
  for (uint32_t i = 0; i < COUNT(FastIOPortBase); ++i)
    if (FastIOPortBase[i] == base) return (i << 4) | STM_PIN(pn);
  return 0;
}

FORCE_INLINE uint32_t fastio_pin(const uint32_t io) {
  const uint8_t v = __builtin_constant_p(io) ? FastIOPins.pn[FASTIO_INDEX(io)] : FastIOPinsRAM.pn[FASTIO_INDEX(io)];
  return v != 0xFF ? v : fastio_pin_lookup(io);
}

FORCE_INLINE GPIO_TypeDef* fastio_port(const uint32_t v) {
  if constexpr (fastio_ports_linear())
    return (GPIO_TypeDef*)(GPIOA_BASE + (v >> 4) * 0x400UL);
  else
    return (GPIO_TypeDef*)FastIOPortBase[v >> 4];
}

#define FASTIO_PORT(IO) fastio_port(fastio_pin(IO))
#define FASTIO_MASK(IO) _BV32(fastio_pin(IO) & 0xF)

// ------------------------
// Defines
// ------------------------

#define _BV32(b) (1UL << (b))

#ifndef PWM
  #define PWM OUTPUT
#endif

#if defined(STM32F0xx) || defined(STM32F1xx) || defined(STM32F3xx) || defined(STM32L0xx) || defined(STM32L4xx)
  #define _WRITE(IO, V) do{ \
    if (V) FASTIO_PORT(IO)->BSRR = FASTIO_MASK(IO); \
    else   FASTIO_PORT(IO)->BRR  = FASTIO_MASK(IO); \
  }while(0)
#else
  #define _WRITE(IO, V) (FASTIO_PORT(IO)->BSRR = FASTIO_MASK(IO) << ((V) ? 0 : 16))
#endif

#define _READ(IO)               bool(FASTIO_PORT(IO)->IDR & FASTIO_MASK(IO))
#define _TOGGLE(IO)             (FASTIO_PORT(IO)->ODR ^= FASTIO_MASK(IO))

#define _GET_MODE(IO)
#define _SET_MODE(IO,M)         pinMode(IO, M)
#define _SET_OUTPUT(IO)         pinMode(IO, OUTPUT)                               //!< Output Push Pull Mode & GPIO_NOPULL
#define _SET_OUTPUT_OD(IO)      pinMode(IO, OUTPUT_OPEN_DRAIN)

#define WRITE(IO,V)             _WRITE(IO,V)
#define READ(IO)                _READ(IO)
#define TOGGLE(IO)              _TOGGLE(IO)

#define OUT_WRITE(IO,V)         do{ _SET_OUTPUT(IO); WRITE(IO,V); }while(0)
#define OUT_WRITE_OD(IO,V)      do{ _SET_OUTPUT_OD(IO); WRITE(IO,V); }while(0)

#define SET_INPUT(IO)           _SET_MODE(IO, INPUT)                              //!< Input Floating Mode
#define SET_INPUT_PULLUP(IO)    _SET_MODE(IO, INPUT_PULLUP)                       //!< Input with Pull-up activation
#define SET_INPUT_PULLDOWN(IO)  _SET_MODE(IO, INPUT_PULLDOWN)                     //!< Input with Pull-down activation
#define SET_OUTPUT(IO)          OUT_WRITE(IO, LOW)
#define SET_OUTPUT_OD(IO)       OUT_WRITE_OD(IO, LOW)
#define SET_PWM(IO)             _SET_MODE(IO, PWM)

#define IS_INPUT(IO)
#define IS_OUTPUT(IO)

#define PWM_PIN(P)              digitalPinHasPWM(P)
#define NO_COMPILE_TIME_PWM

// digitalRead/Write wrappers
#define extDigitalRead(IO)    digitalRead(IO)
#define extDigitalWrite(IO,V) digitalWrite(IO,V)
