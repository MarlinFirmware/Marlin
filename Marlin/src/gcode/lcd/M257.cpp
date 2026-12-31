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

#include "../../inc/MarlinConfig.h"

#if ENABLED(TFT_HDMI_SWITCH)

#include "../gcode.h"
#include "../../lcd/marlinui.h"
#include "../../lcd/tft_io/tft_io.h"

/**
 * M257: Switch the display source
 *
 *   S<0|1>  0 = Marlin UI, 1 = HDMI input (the knob button returns to Marlin)
 *
 * With no parameters report the current source.
 */
void GcodeSuite::M257() {
  if (parser.seen('S'))
    ui.set_hdmi_display(parser.value_bool());
  else
    SERIAL_ECHOLNPGM("Display: ", TFT_LTDC::hdmi_active ? F("HDMI") : F("Marlin"));
}

#endif // TFT_HDMI_SWITCH
