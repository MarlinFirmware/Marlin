/**
 * Marlin 3D Printer Firmware
 * Copyright (c) 2026 MarlinFirmware [https://github.com/MarlinFirmware/Marlin]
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

#include "../../../inc/MarlinConfig.h"

#if ENABLED(I2C_AMMETER_GCODE)

#include "../../gcode.h"
#include "../../../feature/ammeter.h"

static void report_channel(const uint8_t channel) {
  SERIAL_ECHOLNPGM("Ammeter ", channel, ": ", ammeter.read_mA(channel), "mA ", ammeter.read_mV(channel), "mV");
}

/**
 * M3221: Report current and bus voltage from an INA226 or INA3221
 *
 * Parameters:
 *   C<channel>   Report only this channel (1-3). Default: all channels of the sensor.
 */
void GcodeSuite::M3221() {
  if (!ammeter.sensor_type) {
    SERIAL_ECHO_MSG("Ammeter not found");
    return;
  }
  const uint8_t channels = ammeter.sensor_type == 0x3220 ? 3 : 1;
  if (parser.seenval('C')) {
    const uint8_t c = parser.value_byte();
    if (WITHIN(c, 1, channels)) report_channel(c);
    else SERIAL_ECHO_MSG("?(C)hannel out of range.");
    return;
  }
  for (uint8_t c = 1; c <= channels; ++c) report_channel(c);
}

#endif // I2C_AMMETER_GCODE
