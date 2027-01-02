/**
 * Marlin 3D Printer Firmware
 * Copyright (c) 2027 MarlinFirmware [https://github.com/MarlinFirmware/Marlin]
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

/**
 * lcd/extui/dgus/mks/mks_extui.cpp
 *
 * ExtUI event handlers used only by the MKS DGUS display.
 * Handlers shared with the other classic DGUS displays are in ../dgus_extui.cpp.
 * Any handler not defined here falls back to the weak default in ui_api.cpp.
 */

#include "../../../../inc/MarlinConfigPre.h"

#if DGUS_LCD_UI_MKS

#include "../../ui_api.h"
#include "../DGUSDisplayDef.h"
#include "../DGUSScreenHandler.h"
#include "../../../../module/printcounter.h"

namespace ExtUI {

  void onFactoryReset() { MKS_reset_settings(); }

  #if HAS_MEDIA

    // Return from the custom park position, except for the M24 S T of Power-Loss Recovery
    void onMediaPrintResuming() {
      if ((print_job_timer.isPaused() || print_job_timer.isRunning()) && !parser.seen("ST"))
        MKS_resume_print_move();
    }

    void onMediaPrintPaused() { MKS_pause_print_move(); }

    void onPrintDone() { screen.sdPrintingFinished(); }

  #endif

}

#endif // DGUS_LCD_UI_MKS
