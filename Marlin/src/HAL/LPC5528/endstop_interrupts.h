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

/**
 * Endstop Interrupts
 *
 * Without endstop interrupts the endstop pins must be polled continually in
 * the temperature-ISR via endstops.update(), most of the time finding no change.
 * With this feature endstops.update() is called only when we know that at
 * least one endstop has changed state, saving valuable CPU cycles.
 *
 * On LPC5528 any pin can raise an interrupt, but only eight at a time: the
 * pin interrupt block (PINT) has eight slots.
 */

#include "../../module/endstops.h"

// One ISR for all endstop pins
void endstop_ISR() { endstops.update(); }

#define _ENDSTOP_INT_COUNT (0 \
  TERN_(USE_X_MAX,  +1) TERN_(USE_X_MIN,  +1) TERN_(USE_Y_MAX,  +1) TERN_(USE_Y_MIN,  +1) \
  TERN_(USE_Z_MAX,  +1) TERN_(USE_Z_MIN,  +1) TERN_(USE_X2_MAX, +1) TERN_(USE_X2_MIN, +1) \
  TERN_(USE_Y2_MAX, +1) TERN_(USE_Y2_MIN, +1) TERN_(USE_Z2_MAX, +1) TERN_(USE_Z2_MIN, +1) \
  TERN_(USE_Z3_MAX, +1) TERN_(USE_Z3_MIN, +1) TERN_(USE_Z4_MAX, +1) TERN_(USE_Z4_MIN, +1) \
  TERN_(USE_Z_MIN_PROBE, +1) TERN_(USE_CALIBRATION, +1) \
  TERN_(USE_I_MAX,  +1) TERN_(USE_I_MIN,  +1) TERN_(USE_J_MAX,  +1) TERN_(USE_J_MIN,  +1) \
  TERN_(USE_K_MAX,  +1) TERN_(USE_K_MIN,  +1) TERN_(USE_U_MAX,  +1) TERN_(USE_U_MIN,  +1) \
  TERN_(USE_V_MAX,  +1) TERN_(USE_V_MIN,  +1) TERN_(USE_W_MAX,  +1) TERN_(USE_W_MIN,  +1))

static_assert(_ENDSTOP_INT_COUNT <= 8, "ENDSTOP_INTERRUPTS_FEATURE on LPC5528 is limited to 8 endstop pins (the pin interrupt block has 8 slots).");

void setup_endstop_interrupts() {
  // Take a slot for the pin and give its interrupt the priority of the temperature ISR,
  // which is where endstops.update() runs without this feature.
  static const IRQn_Type pint_irq[] = PINT_IRQS;
  #define _ATTACH(P) do{ \
    if (attachInterrupt(P, endstop_ISR, CHANGE)) \
      NVIC_SetPriority(pint_irq[digitalPinToInterruptSlot(P)], NVIC_EncodePriority(0, 2, 0)); \
  }while(0)
  TERN_(USE_X_MAX,       _ATTACH(X_MAX_PIN));
  TERN_(USE_X_MIN,       _ATTACH(X_MIN_PIN));
  TERN_(USE_Y_MAX,       _ATTACH(Y_MAX_PIN));
  TERN_(USE_Y_MIN,       _ATTACH(Y_MIN_PIN));
  TERN_(USE_Z_MAX,       _ATTACH(Z_MAX_PIN));
  TERN_(USE_Z_MIN,       _ATTACH(Z_MIN_PIN));
  TERN_(USE_X2_MAX,      _ATTACH(X2_MAX_PIN));
  TERN_(USE_X2_MIN,      _ATTACH(X2_MIN_PIN));
  TERN_(USE_Y2_MAX,      _ATTACH(Y2_MAX_PIN));
  TERN_(USE_Y2_MIN,      _ATTACH(Y2_MIN_PIN));
  TERN_(USE_Z2_MAX,      _ATTACH(Z2_MAX_PIN));
  TERN_(USE_Z2_MIN,      _ATTACH(Z2_MIN_PIN));
  TERN_(USE_Z3_MAX,      _ATTACH(Z3_MAX_PIN));
  TERN_(USE_Z3_MIN,      _ATTACH(Z3_MIN_PIN));
  TERN_(USE_Z4_MAX,      _ATTACH(Z4_MAX_PIN));
  TERN_(USE_Z4_MIN,      _ATTACH(Z4_MIN_PIN));
  TERN_(USE_Z_MIN_PROBE, _ATTACH(Z_MIN_PROBE_PIN));
  TERN_(USE_CALIBRATION, _ATTACH(CALIBRATION_PIN));
  TERN_(USE_I_MAX,       _ATTACH(I_MAX_PIN));
  TERN_(USE_I_MIN,       _ATTACH(I_MIN_PIN));
  TERN_(USE_J_MAX,       _ATTACH(J_MAX_PIN));
  TERN_(USE_J_MIN,       _ATTACH(J_MIN_PIN));
  TERN_(USE_K_MAX,       _ATTACH(K_MAX_PIN));
  TERN_(USE_K_MIN,       _ATTACH(K_MIN_PIN));
  TERN_(USE_U_MAX,       _ATTACH(U_MAX_PIN));
  TERN_(USE_U_MIN,       _ATTACH(U_MIN_PIN));
  TERN_(USE_V_MAX,       _ATTACH(V_MAX_PIN));
  TERN_(USE_V_MIN,       _ATTACH(V_MIN_PIN));
  TERN_(USE_W_MAX,       _ATTACH(W_MAX_PIN));
  TERN_(USE_W_MIN,       _ATTACH(W_MIN_PIN));
}
