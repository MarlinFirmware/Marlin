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
 * LPC5528 on-chip temperature sensor (ADC channel 26, UM11126 39.7.6).
 *
 * One reading takes a pair of conversions (Vbe1, Vbe8) that the HAL turns
 * into a temperature itself, so the "raw" value Marlin gets is already the
 * temperature: kelvin times 8, which fits the 12-bit raw range up to 238°C.
 */
#define TEMP_SOC_RAW_PER_KELVIN 8

#define TEMP_SOC_SENSOR(RAW) ((RAW) / float((OVERSAMPLENR) * (TEMP_SOC_RAW_PER_KELVIN)) - 273.15f)
