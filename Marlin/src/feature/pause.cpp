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

/**
 * feature/pause.cpp - Pause feature support functions
 * This may be combined with related G-codes if features are consolidated.
 *
 * Note: Calls to ui.pause_show_message are passed to either ExtUI or MarlinUI.
 */

#include "../inc/MarlinConfigPre.h"

#if ENABLED(ADVANCED_PAUSE_FEATURE)

//#define DEBUG_PAUSE_RESUME

#include "../MarlinCore.h"
#include "../gcode/gcode.h"
#include "../module/motion.h"
#include "../module/planner.h"
#include "../module/printcounter.h"
#include "../module/temperature.h"

#if HAS_EXTRUDERS
  #include "../module/stepper.h"
#endif

#if ENABLED(AUTO_BED_LEVELING_UBL)
  #include "bedlevel/bedlevel.h"
#endif

#if ENABLED(FWRETRACT)
  #include "fwretract.h"
#endif

#if HAS_FILAMENT_SENSOR
  #include "runout.h"
#endif

#if ENABLED(HOST_ACTION_COMMANDS)
  #include "host_actions.h"
#endif

#if ENABLED(EXTENSIBLE_UI)
  #include "../lcd/extui/ui_api.h"
#elif ENABLED(SOVOL_SV06_RTS)
  #include "../lcd/sovol_rts/sovol_rts.h"
#endif

#include "../lcd/marlinui.h"

#if ENABLED(CREALITY_RTS)
  #include "../lcd/rts/lcd_rts.h"
#endif

#if HAS_SOUND
  #include "../libs/buzzer.h"
#endif

#if ENABLED(POWER_LOSS_RECOVERY)
  #include "powerloss.h"
#endif

#if ENABLED(LASER_FEATURE)
  #include "spindle_laser.h"
#endif

#include "../libs/nozzle.h"
#include "pause.h"

#define DEBUG_OUT ENABLED(DEBUG_PAUSE_RESUME)
#include "../core/debug_out.h"

// private:

static xyze_pos_t resume_position;

#if M600_PURGE_MORE_RESUMABLE
  PauseMenuResponse pause_menu_response = PAUSE_RESPONSE_RESUME_PRINT; // WAIT_FOR only while load_filament() is waiting
  PauseMode pause_mode = PAUSE_MODE_PAUSE_PRINT;
#endif

#if ENABLED(CONFIGURE_FILAMENT_CHANGE)
  fil_change_settings_t fc_settings[EXTRUDERS];
#endif

#if HAS_MEDIA
  #include "../sd/cardreader.h"
#endif

#if ENABLED(EMERGENCY_PARSER)
  #define _PMSG(L) L##_M108
#else
  #define _PMSG(L) L##_LCD
#endif

#if HAS_SOUND
  static void impatient_beep(const int8_t max_beep_count, const bool restart=false) {

    if (TERN0(HAS_MARLINUI_MENU, pause_mode == PAUSE_MODE_PAUSE_PRINT)) return;

    static MTimeout24 buzz_timer;
    static int8_t runout_beep = 0;

    if (restart) { buzz_timer.cancel(); runout_beep = 0; }

    const bool always = max_beep_count < 0;

    const millis_t ms = millis();
    if (buzz_timer.elapsed(ms)) {
      if (always || runout_beep < max_beep_count + 5) { // Only beep as long as we're supposed to
        buzz_timer.start((always || runout_beep < max_beep_count) ? 1000 : 500, ms);
        BUZZ(50, 880 - (runout_beep & 1) * 220);
        runout_beep++;
      }
    }
  }
  inline void first_impatient_beep(const int8_t max_beep_count) { impatient_beep(max_beep_count, true); }
#else
  inline void impatient_beep(const int8_t, const bool=false) {}
  inline void first_impatient_beep(const int8_t) {}
#endif

/**
 * Ensure a safe temperature for extrusion
 *
 * - Fail if the TARGET temperature is too low
 * - Display LCD placard with temperature status
 * - Return when heating is done or aborted
 *
 * Returns 'true' if heating was completed, 'false' for abort
 */
static bool ensure_safe_temperature(const bool wait=true, const PauseMode mode=PAUSE_MODE_SAME) {
  DEBUG_SECTION(est, "ensure_safe_temperature", true);
  DEBUG_ECHOLNPGM("... wait:", wait, " mode:", mode);

  #if ENABLED(PREVENT_COLD_EXTRUSION)
    if (!DEBUGGING(DRYRUN) && thermalManager.targetTooColdToExtrude(motion.extruder))
      thermalManager.setTargetHotend(thermalManager.extrude_min_temp, motion.extruder);
  #endif

  ui.pause_show_message(PAUSE_MESSAGE_HEATING, mode);

  #if ENABLED(SOVOL_SV06_RTS)
    rts.gotoPage(ID_Cold_L, ID_Cold_D);
    rts.updateTempE0();
  #endif

  if (wait) return thermalManager.wait_for_hotend(motion.extruder);

  #if DISABLED(CREALITY_RTS)
    // Allow interruption by Emergency Parser M108
    marlin.wait_for_heatup = TERN1(PREVENT_COLD_EXTRUSION, !thermalManager.allow_cold_extrude);
    while (marlin.is_heating() && !thermalManager.hotendReachedTarget(motion.extruder))
      marlin.idle();
    marlin.heatup_done();
  #endif

  #if ENABLED(PREVENT_COLD_EXTRUSION)
    // A user can cancel wait-for-heating with M108
    if (!DEBUGGING(DRYRUN) && thermalManager.targetTooColdToExtrude(motion.extruder)) {
      SERIAL_ECHO_MSG(STR_ERR_HOTEND_TOO_COLD);
      return false;
    }
  #endif

  return true;
}

/**
 * Load filament into the hotend
 *
 * - Fail if the a safe temperature was not reached
 * - If pausing for confirmation, wait for a click or M108
 * - Show "wait for load" placard
 * - Load and purge filament
 * - Show "Purge more" / "Continue" menu
 * - Return when "Continue" is selected
 *
 * Returns 'true' if load was completed, 'false' for abort
 */
bool load_filament(
  const float     slow_load_length/*=0*/,
  const float     fast_load_length/*=0*/,
  const float     purge_length/*=0*/,
  const int8_t    max_beep_count/*=0*/,
  const bool      show_lcd/*=false*/,
  const bool      pause_for_user/*=false*/,
  const PauseMode mode/*=PAUSE_MODE_PAUSE_PRINT*/
  DXC_ARGS
) {
  DEBUG_SECTION(lf, "load_filament", true);
  DEBUG_ECHOLNPGM("... slowlen:", slow_load_length, " fastlen:", fast_load_length, " purgelen:", purge_length, " maxbeep:", max_beep_count, " showlcd:", show_lcd, " pauseforuser:", pause_for_user, " pausemode:", mode DXC_SAY);

  if (!ensure_safe_temperature(false, mode)) {
    if (show_lcd) ui.pause_show_message(PAUSE_MESSAGE_STATUS, mode);
    return false;
  }

  if (pause_for_user) {
    if (show_lcd) ui.pause_show_message(PAUSE_MESSAGE_INSERT, mode);
    SERIAL_ECHO_MSG(_PMSG(STR_FILAMENT_CHANGE_INSERT));

    first_impatient_beep(max_beep_count);

    KEEPALIVE_STATE(PAUSED_FOR_USER);
    marlin.wait_start();    // LCD click or M108 will clear this

    TERN_(EXTENSIBLE_UI, ExtUI::onUserConfirmRequired(GET_TEXT_F(MSG_FILAMENTLOAD)));

    #if ENABLED(HOST_PROMPT_SUPPORT)
      const char tool = '0' + TERN0(MULTI_FILAMENT_SENSOR, motion.extruder);
      hostui.prompt_do(PROMPT_USER_CONTINUE, F("Load Filament T"), tool, FPSTR(CONTINUE_STR));
    #endif

    while (marlin.wait_for_user) {
      impatient_beep(max_beep_count);
      if (TERN0(FILAMENT_CHANGE_RESUME_ON_INSERT, !active_filament_is_out()))
        marlin.user_resume();
      marlin.idle_no_sleep();
    }
  }

  if (show_lcd) ui.pause_show_message(PAUSE_MESSAGE_LOAD, mode);

  #if ENABLED(DUAL_X_CARRIAGE)
    const int8_t saved_ext        = motion.extruder;
    const bool saved_ext_dup_mode = motion.extruder_duplication;
    motion.set_extruder_duplication(false, DXC_ext);
  #endif

  TERN_(BELTPRINTER, motion.blocking_move_xy(0.00, 50.00));

  TERN_(MPCTEMP, MPC::e_paused = true);

  // Slow Load filament
  if (slow_load_length) motion.unscaled_e_move(slow_load_length, FILAMENT_CHANGE_SLOW_LOAD_FEEDRATE);

  // Fast Load Filament
  if (fast_load_length) {
    #if FILAMENT_CHANGE_FAST_LOAD_ACCEL > 0
      const float saved_acceleration = planner.settings.retract_acceleration;
      planner.settings.retract_acceleration = FILAMENT_CHANGE_FAST_LOAD_ACCEL;
    #endif

    motion.unscaled_e_move(fast_load_length, FILAMENT_CHANGE_FAST_LOAD_FEEDRATE);

    #if FILAMENT_CHANGE_FAST_LOAD_ACCEL > 0
      planner.settings.retract_acceleration = saved_acceleration;
    #endif
  }

  #if ENABLED(DUAL_X_CARRIAGE)      // Tie the two extruders movement back together.
    motion.set_extruder_duplication(saved_ext_dup_mode, saved_ext);
  #endif

  #if ENABLED(ADVANCED_PAUSE_CONTINUOUS_PURGE)

    if (show_lcd) ui.pause_show_message(PAUSE_MESSAGE_PURGE);

    TERN_(EXTENSIBLE_UI, ExtUI::onUserConfirmRequired(GET_TEXT_F(MSG_FILAMENT_CHANGE_PURGE)));
    TERN_(HOST_PROMPT_SUPPORT, hostui.continue_prompt(GET_TEXT_F(MSG_FILAMENT_CHANGE_PURGE)));
    marlin.wait_start(); // A click or M108 breaks the purge_length loop
    for (float purge_count = purge_length; purge_count > 0 && marlin.wait_for_user; --purge_count)
      motion.unscaled_e_move(1, ADVANCED_PAUSE_PURGE_FEEDRATE);
    marlin.user_resume();

  #else

    // "Purge More" repeats the purge. Without a requested length (e.g., the MMU has already
    // loaded the filament) it would repeat nothing, so use the default length.
    bool purge_more = false;
    do {
      const float purge_len = (purge_length > 0 || !purge_more) ? purge_length : float(ADVANCED_PAUSE_PURGE_LENGTH);
      if (purge_len > 0) {
        // "Wait for filament purge"
        if (show_lcd) ui.pause_show_message(PAUSE_MESSAGE_PURGE);

        #if ENABLED(SOVOL_SV06_RTS)
          rts.updateTempE0();
          rts.gotoPage(ID_Purge_L, ID_Purge_D);
        #endif

        // Extrude filament to get into hotend
        motion.unscaled_e_move(purge_len, ADVANCED_PAUSE_PURGE_FEEDRATE);
      }

      TERN_(HOST_PROMPT_SUPPORT, hostui.filament_load_prompt()); // Initiate another host prompt.

      #if M600_PURGE_MORE_RESUMABLE
        if (show_lcd) {
          // Show "Purge More" / "Resume" menu and wait for reply
          KEEPALIVE_STATE(PAUSED_FOR_USER);
          marlin.user_resume();
          pause_menu_response = PAUSE_RESPONSE_WAIT_FOR;
          #if ANY(HAS_MARLINUI_MENU, EXTENSIBLE_UI, DWIN_CREALITY_LCD_JYERSUI)
            ui.pause_show_message(PAUSE_MESSAGE_OPTION); // MarlinUI and MKS UI also set PAUSE_RESPONSE_WAIT_FOR
          #else
            TERN_(SOVOL_SV06_RTS, rts.gotoPage(ID_PurgeMore_L, ID_PurgeMore_D));
          #endif
          #if HAS_FILAMENT_SENSOR
            bool ran_out = runout.filament_ran_out;
          #endif
          while (pause_menu_response == PAUSE_RESPONSE_WAIT_FOR) {
            marlin.idle_no_sleep();
            #if HAS_FILAMENT_SENSOR
              // A runout can be detected after the prompt (e.g., a motion sensor at the end of
              // the purge) or cleared from the menu. Update the prompt and menu to match.
              if (runout.filament_ran_out != ran_out) {
                ran_out = !ran_out;
                TERN_(HOST_PROMPT_SUPPORT, hostui.filament_load_prompt());
                ui.refresh();
              }
            #endif
          }
        }
      #endif

      // Keep looping if "Purge More" was selected
      purge_more = TERN0(M600_PURGE_MORE_RESUMABLE, pause_menu_response == PAUSE_RESPONSE_EXTRUDE_MORE);
    } while (purge_more);

  #endif

  TERN_(MPCTEMP, MPC::e_paused = false);

  TERN_(HOST_PROMPT_SUPPORT, hostui.prompt_end());

  return true;
}

/**
 * Disabling E steppers for manual filament change should be fine
 * as long as users don't spin the E motor ridiculously fast and
 * send current back to their board, potentially frying it.
 */
inline void disable_active_extruder() {
  #if HAS_EXTRUDERS
    stepper.DISABLE_EXTRUDER(motion.extruder);
    safe_delay(100);
  #endif
}

/**
 * Unload filament from the hotend
 *
 * - Fail if the a safe temperature was not reached
 * - Show "wait for unload" placard
 * - Retract, pause, then unload filament
 * - Disable E stepper (on most machines)
 *
 * Returns 'true' if unload was completed, 'false' for abort
 */
bool unload_filament(
  const float     unload_length,
  const bool      show_lcd/*=false*/,
  const PauseMode mode/*=PAUSE_MODE_PAUSE_PRINT*/
  #if ALL(FILAMENT_UNLOAD_ALL_EXTRUDERS, MIXING_EXTRUDER)
    , const float mix_multiplier/*=1.0*/
  #endif
) {
  DEBUG_SECTION(uf, "unload_filament", true);
  DEBUG_ECHOLNPGM("... unloadlen:", unload_length, " showlcd:", show_lcd, " mode:", mode
    #if ALL(FILAMENT_UNLOAD_ALL_EXTRUDERS, MIXING_EXTRUDER)
      , " mixmult:", mix_multiplier
    #endif
  );

  #if !ALL(FILAMENT_UNLOAD_ALL_EXTRUDERS, MIXING_EXTRUDER)
    constexpr float mix_multiplier = 1.0f;
  #endif

  if (!ensure_safe_temperature(false, mode)) {
    if (show_lcd) ui.pause_show_message(PAUSE_MESSAGE_STATUS);
    return false;
  }

  if (show_lcd) ui.pause_show_message(PAUSE_MESSAGE_UNLOAD, mode);

  #if ENABLED(SOVOL_SV06_RTS)
    rts.updateTempE0();
    rts.gotoPage(ID_Unload_L, ID_Unload_D);
  #endif

  // Retract filament
  motion.unscaled_e_move(-(FILAMENT_UNLOAD_PURGE_RETRACT) * mix_multiplier, (PAUSE_PARK_RETRACT_FEEDRATE) * mix_multiplier);

  // Wait for filament to cool
  safe_delay(FILAMENT_UNLOAD_PURGE_DELAY);

  // Quickly purge
  motion.unscaled_e_move((FILAMENT_UNLOAD_PURGE_RETRACT + FILAMENT_UNLOAD_PURGE_LENGTH) * mix_multiplier,
                  (FILAMENT_UNLOAD_PURGE_FEEDRATE) * mix_multiplier);

  // Unload filament
  #if FILAMENT_CHANGE_UNLOAD_ACCEL > 0
    const float saved_acceleration = planner.settings.retract_acceleration;
    planner.settings.retract_acceleration = FILAMENT_CHANGE_UNLOAD_ACCEL;
  #endif

  motion.unscaled_e_move(unload_length * mix_multiplier, (FILAMENT_CHANGE_UNLOAD_FEEDRATE) * mix_multiplier);

  #if FILAMENT_CHANGE_FAST_LOAD_ACCEL > 0
    planner.settings.retract_acceleration = saved_acceleration;
  #endif

  // Disable the Extruder for manual change
  disable_active_extruder();

  return true;
}

// public:

/**
 * Pause procedure
 *
 * - Abort if already paused (returning false)
 *
 * - Tell the host to run Pause action
 * - Send a paused event to the controller
 * - If SD printing, pause it and raise the flag
 * - Pause the Print Job Timer
 * - Store the current position for resume
 * - Determine if the machine will be parking (yes if homed)
 * - For Power-Loss Recovery save the state now
 * - Wait for planner to finish all its buffered moves
 *
 * - Turn off the LASER!
 *
 * - Initial Filament Retract, if current temperature is hot enough
 * - Park the toolhead at the given park_point (minimum Z raise applies)
 * - If nozzle.park fails for any reason show an alert message
 *
 * - If an Unload Length was given:
 *   - For IDEX turn off duplication mode temporarily
 *   - Run the unload_filament routine
 *
 * - Return 'true' indicating pause completed
 */
uint8_t paused_for_filament_change = 0;

bool pause_print(
  const float     retract,
  const xyz_pos_t &park_point,
  const bool      show_lcd/*=false*/,
  const float     unload_length/*=0*/
  DXC_ARGS
) {
  DEBUG_SECTION(pp, "pause_print", true);
  DEBUG_ECHOLNPGM("... park.x:", park_point.x, " y:", park_point.y, " z:", park_point.z, " unloadlen:", unload_length, " showlcd:", show_lcd DXC_SAY);

  // Guard if the printer is already paused
  if (paused_for_filament_change) return false;
  ++paused_for_filament_change;

  #if ENABLED(HOST_ACTION_COMMANDS)
    #ifdef ACTION_ON_PAUSED
      hostui.paused();
    #elif defined(ACTION_ON_PAUSE)
      hostui.pause();
    #endif
  #endif

  TERN_(HOST_PROMPT_SUPPORT, hostui.prompt_open(PROMPT_INFO, F("Pause"), FPSTR(DISMISS_STR)));
  TERN_(CREALITY_RTS, RTS_PausedPrint());

  // Pause the print job and timer
  #if HAS_MEDIA
    const bool was_sd_printing = card.isStillPrinting();
    if (was_sd_printing) {
      card.pauseSDPrint();
      ++paused_for_filament_change; // Indicate SD pause also
    }
  #endif

  print_job_timer.pause();

  // Save current position
  resume_position = motion.position;

  // Will the nozzle be parking?
  const bool do_park = !motion.axes_should_home();

  #if ENABLED(POWER_LOSS_RECOVERY)
    // Save PLR info in case the power goes out while parked
    if (was_sd_printing && recovery.enabled) {
      const float park_raise = do_park ? nozzle.park_mode_0_height(park_point.z) - motion.position.z : POWER_LOSS_ZRAISE;
      recovery.save(true, park_raise, do_park);
    }
  #endif

  // Wait for buffered blocks to complete
  planner.synchronize();

  // Turn off the laser to prevent fires
  TERN_(LASER_FEATURE, cutter.pause());

  #if ALL(ADVANCED_PAUSE_FANS_PAUSE, HAS_FAN)
    Fan::all_pause();
  #endif

  // Initial retract before move to filament change position
  if (retract && thermalManager.hotEnoughToExtrude(motion.extruder)) {
    DEBUG_ECHOLNPGM("... retract:", retract);

    #if ENABLED(AUTO_BED_LEVELING_UBL)
      const bool leveling_was_enabled = planner.leveling_active; // save leveling state
      set_bed_leveling_enabled(false);  // turn off leveling
    #endif

    motion.unscaled_e_move(retract, PAUSE_PARK_RETRACT_FEEDRATE);

    TERN_(AUTO_BED_LEVELING_UBL, set_bed_leveling_enabled(leveling_was_enabled)); // restore leveling
  }

  #if ENABLED(CREALITY_RTS)

    while (planner.movesplanned() < 2 && motion.destination != motion.position)
      marlin.idle();

    queue.clear();
    delay(20);
    if (!planner.has_blocks_queued()) {
      if (motion.axis_is_trusted(X_AXIS) && motion.axis_is_trusted(Y_AXIS)) {
        //if (!axes_need_homing())
        nozzle.park(0, park_point);
      }
    }

  #else

    // If axes don't need to home then the nozzle can park
    if (do_park) nozzle.park(0, park_point); // Park the nozzle by doing a Minimum Z Raise followed by an XY Move
    if (!do_park) LCD_MESSAGE(MSG_PARK_FAILED);

  #endif

  // ProUI: If Park failed set a Status Message
  TERN_(DWIN_LCD_PROUI, if (!do_park) ui.set_status(GET_TEXT_F(MSG_PARK_FAILED)));

  // Creality RTS has its own filament unload/reload handling (src/lcd/rts/lcd_rts.cpp)
  // So we don't use Marlin standard unload in that case.

  #if DISABLED(CREALITY_RTS)

    // Unload the filament, if specified
    if (unload_length) {

      // Disable IDEX duplication mode during the unload
      #if ENABLED(DUAL_X_CARRIAGE)
        const int8_t saved_ext        = motion.extruder;
        const bool saved_ext_dup_mode = motion.extruder_duplication;
        motion.set_extruder_duplication(false, DXC_ext);
      #endif

      unload_filament(unload_length, show_lcd, PAUSE_MODE_CHANGE_FILAMENT);

      // Re-enable IDEX duplication mode
      TERN_(DUAL_X_CARRIAGE, motion.set_extruder_duplication(saved_ext_dup_mode, saved_ext));
    }

  #endif

  // Disable the Extruder for manual unloading
  disable_active_extruder();

  TERN_(CREALITY_RTS, RTS_ReheatHotend(170));

  return true;
}

/**
 * For Paused Print:
 * - Show "Press button (or M108) to resume"
 *
 * For Filament Change:
 * - Show "Insert filament and press button to continue"
 *
 * - Wait for a click before returning
 * - Heaters can time out and must reheat before continuing
 *
 * Used by M125 and M600
 */

void show_continue_prompt(const bool is_reload, const PauseMessage message/*=PAUSE_MESSAGE_WAITING*/) {
  DEBUG_SECTION(scp, "pause_print", true);
  DEBUG_ECHOLNPGM("... is_reload:", is_reload);

  ui.pause_show_message(is_reload ? PAUSE_MESSAGE_INSERT : message);

  #if ENABLED(SOVOL_SV06_RTS)
    rts.updateTempE0();
    rts.gotoPage(ID_Insert_L, ID_Insert_D);
    rts.sendData(Beep, SoundAddr);
  #endif

  SERIAL_ECHO_START();
  SERIAL_ECHO(is_reload ? F(_PMSG(STR_FILAMENT_CHANGE_INSERT) "\n") : F(_PMSG(STR_FILAMENT_CHANGE_WAIT) "\n"));
}

void wait_for_confirmation(const bool is_reload/*=false*/, const int8_t max_beep_count/*=0*/, const PauseMessage message/*=PAUSE_MESSAGE_WAITING*/ DXC_ARGS) {
  DEBUG_SECTION(wfc, "wait_for_confirmation", true);
  DEBUG_ECHOLNPGM("... is_reload:", is_reload, " maxbeep:", max_beep_count DXC_SAY);

  bool nozzle_timed_out = false;

  show_continue_prompt(is_reload, message);

  first_impatient_beep(max_beep_count);

  // Start the heater idle timers
  const millis_t nozzle_timeout = SEC_TO_MS(PAUSE_PARK_NOZZLE_TIMEOUT);

  HOTEND_LOOP() thermalManager.heater_idle[e].start(nozzle_timeout);

  #if ENABLED(DUAL_X_CARRIAGE)
    const int8_t saved_ext        = motion.extruder;
    const bool saved_ext_dup_mode = motion.extruder_duplication;
    motion.set_extruder_duplication(false, DXC_ext);
  #endif

  // Wait for filament insert by user and press button
  KEEPALIVE_STATE(PAUSED_FOR_USER);
  TERN_(HOST_PROMPT_SUPPORT, hostui.continue_prompt(GET_TEXT_F(MSG_NOZZLE_PARKED)));
  TERN_(EXTENSIBLE_UI, ExtUI::onUserConfirmRequired(GET_TEXT_F(MSG_NOZZLE_PARKED)));
  marlin.wait_start();    // LCD click or M108 will clear this

  #if ENABLED(FILAMENT_CHANGE_RESUME_ON_INSERT)
    // Old filament may still be in the sensor, so wait for it to stay clear before
    // treating "filament present" as a new insert. This also rides out switch bounce.
    constexpr millis_t clear_ms = 500;
    MTimeout24 absent_timer(clear_ms); // Restarted whenever the filament is present
    bool cleared = false;
  #endif

  while (marlin.wait_for_user) {
    impatient_beep(max_beep_count);

    #if ENABLED(FILAMENT_CHANGE_RESUME_ON_INSERT)
      if (is_reload) {
        const millis_t ms = millis();
        if (active_filament_is_out()) {
          if (absent_timer.elapsed(ms)) cleared = true;
        }
        else if (cleared)
          marlin.user_resume();
        else
          absent_timer.start(clear_ms, ms);
      }
    #endif

    // If the nozzle has timed out...
    if (!nozzle_timed_out)
      HOTEND_LOOP() nozzle_timed_out |= thermalManager.heater_idle[e].timed_out;

    // Wait for the user to press the button to re-heat the nozzle, then
    // re-heat the nozzle, re-show the continue prompt, restart idle timers, start over
    if (nozzle_timed_out) {
      ui.pause_show_message(PAUSE_MESSAGE_HEAT);
      #if ENABLED(SOVOL_SV06_RTS)
        rts.updateTempE0();
        rts.gotoPage(ID_HeatNozzle_L, ID_HeatNozzle_D);
      #endif
      SERIAL_ECHO_MSG(_PMSG(STR_FILAMENT_CHANGE_HEAT));

      TERN_(HOST_PROMPT_SUPPORT, hostui.prompt_do(PROMPT_USER_CONTINUE, GET_TEXT_F(MSG_HEATER_TIMEOUT), GET_TEXT_F(MSG_REHEAT)));

      #if ENABLED(TOUCH_UI_FTDI_EVE)
        ExtUI::onUserConfirmRequired(GET_TEXT_F(MSG_FTDI_HEATER_TIMEOUT));
      #elif ENABLED(EXTENSIBLE_UI)
        ExtUI::onUserConfirmRequired(GET_TEXT_F(MSG_HEATER_TIMEOUT));
      #endif

      TERN_(HAS_RESUME_CONTINUE, marlin.wait_for_user_response(0, true)); // Wait for LCD click or M108

      TERN_(HOST_PROMPT_SUPPORT, hostui.prompt_do(PROMPT_INFO, GET_TEXT_F(MSG_REHEATING)));

      LCD_MESSAGE(MSG_REHEATING);

      // Re-enable the heaters if they timed out
      HOTEND_LOOP() thermalManager.reset_hotend_idle_timer(e);

      // Wait for the heaters to reach the target temperatures
      if (thermalManager.heating_enabled)
        ensure_safe_temperature(false);

      // Show the prompt to continue
      show_continue_prompt(is_reload, message);

      // Start the heater idle timers
      constexpr millis_t nozzle_timeout_ms = SEC_TO_MS(PAUSE_PARK_NOZZLE_TIMEOUT);
      HOTEND_LOOP() thermalManager.heater_idle[e].start(nozzle_timeout_ms);

      TERN_(HOST_PROMPT_SUPPORT, hostui.continue_prompt(GET_TEXT_F(MSG_REHEATDONE)));
      #if ENABLED(EXTENSIBLE_UI)
        ExtUI::onUserConfirmRequired(GET_TEXT_F(MSG_REHEATDONE));
      #else
        LCD_MESSAGE(MSG_REHEATDONE);
      #endif

      IF_DISABLED(PAUSE_REHEAT_FAST_RESUME, marlin.wait_start());

      nozzle_timed_out = false;
      first_impatient_beep(max_beep_count);
    }
    TERN_(CREALITY_RTS, marlin.wait_for_user = false);
    marlin.idle_no_sleep();
  }
  TERN_(DUAL_X_CARRIAGE, motion.set_extruder_duplication(saved_ext_dup_mode, saved_ext));
}

/**
 * Resume or Start print procedure
 *
 * - If not paused, do nothing and return
 * - Reset heater idle timers
 * - Load filament if specified, but only if:
 *   - a nozzle timed out, or
 *   - the nozzle is already heated.
 * - Display "wait for print to resume"
 * - Retract to prevent oozing
 * - Move the nozzle back to resume_position
 * - Unretract
 * - Re-prime the nozzle...
 *   -  FWRETRACT: Recover/prime from the prior G10.
 *   - !FWRETRACT: Retract by resume_position.e, if negative.
 *                 Not sure how this logic comes into use.
 * - Sync the planner E to resume_position.e
 * - Send host action for resume, if configured
 * - Resume the current SD print job, if any
 */
void resume_print(
  const float     slow_load_length/*=0*/,
  const float     fast_load_length/*=0*/,
  const float     purge_length/*=ADVANCED_PAUSE_PURGE_LENGTH*/,
  const int8_t    max_beep_count/*=0*/,
  const celsius_t targetTemp/*=0*/,
  const bool      show_lcd/*=true*/,
  const bool      pause_for_user/*=false*/
  DXC_ARGS
) {
  DEBUG_SECTION(rp, "resume_print", true);
  DEBUG_ECHOLNPGM(
      "... slowlen:", slow_load_length
    , " fastlen:", fast_load_length
    , " purgelen:", purge_length
    , " maxbeep:", max_beep_count
    , " targetTemp:", targetTemp
    , " show_lcd:", show_lcd
    , " pause_for_user:", pause_for_user
    DXC_SAY
  );

  /*
  SERIAL_ECHOLNPGM(
    "start of resume_print()\ndual_x_carriage_mode:", motion.idex_mode,
    "\nmotion.extruder_duplication:", motion.extruder_duplication,
    "\nmotion.extruder:", motion.extruder,
    "\n"
  );
  //*/

  // Guard resume if not actually paused
  if (!paused_for_filament_change) return;

  // Re-enable the heaters if they timed out
  bool nozzle_timed_out = pause_for_user;
  HOTEND_LOOP() {
    nozzle_timed_out |= thermalManager.heater_idle[e].timed_out;
    thermalManager.reset_hotend_idle_timer(e);
  }

  ui.pause_show_message(PAUSE_MESSAGE_RESUME);

  if (TERN1(MANUAL_SWITCHING_TOOLHEAD, motion.extruder < HOTENDS)) {

    if (targetTemp > thermalManager.degTargetHotend(motion.extruder))
      thermalManager.setTargetHotend(targetTemp, motion.extruder);

    // Load the new filament
    if (slow_load_length != 0 && fast_load_length != 0 && purge_length != 0)
      load_filament(slow_load_length, fast_load_length, purge_length, max_beep_count, show_lcd, nozzle_timed_out, PAUSE_MODE_SAME DXC_PASS);

    if (targetTemp > 0) {
      thermalManager.setTargetHotend(targetTemp, motion.extruder);
      thermalManager.wait_for_hotend(motion.extruder, false);

      // Check Temperature before moving hotend
      ensure_safe_temperature(DISABLED(BELTPRINTER));

      // Retract to prevent oozing
      motion.unscaled_e_move(-(PAUSE_PARK_RETRACT_LENGTH), feedRate_t(PAUSE_PARK_RETRACT_FEEDRATE));
    }
  }

  #if DISABLED(MANUAL_SWITCHING_TOOLHEAD)
    if (!motion.axes_should_home()) {
      #if ENABLED(CREALITY_RTS)
        motion.destination.set(resume_position.x, resume_position.y, resume_position.z, motion.position.e);
      #else
        // Move XY back to saved position
        motion.destination.set(resume_position.x, resume_position.y, motion.position.z, motion.position.e);
        motion.prepare_internal_move_to_destination(NOZZLE_PARK_XY_FEEDRATE);

        // Move Z back to saved position
        motion.destination.z = resume_position.z;
        motion.prepare_internal_move_to_destination(NOZZLE_PARK_Z_FEEDRATE);
      #endif
    }
  #endif

  #if ENABLED(AUTO_BED_LEVELING_UBL)
    const bool leveling_was_enabled = planner.leveling_active; // save leveling state
    set_bed_leveling_enabled(false);  // turn off leveling
  #endif

  // Unretract
  motion.unscaled_e_move(PAUSE_PARK_RETRACT_LENGTH, feedRate_t(PAUSE_PARK_RETRACT_FEEDRATE));

  TERN_(AUTO_BED_LEVELING_UBL, set_bed_leveling_enabled(leveling_was_enabled)); // restore leveling

  // Intelligent resuming
  #if ENABLED(FWRETRACT)
    // If retracted before goto pause
    if (fwretract.retracted[motion.extruder])
      motion.unscaled_e_move(-fwretract.settings.retract_length, fwretract.settings.retract_feedrate_mm_s);
  #endif

  // Unretract
  if (targetTemp > 0) {
    ensure_safe_temperature(DISABLED(BELTPRINTER));
    motion.unscaled_e_move(PAUSE_PARK_RETRACT_LENGTH, feedRate_t(PAUSE_PARK_RETRACT_FEEDRATE));

    // Intelligent resuming
    #if ENABLED(FWRETRACT)
      // If retracted before goto pause
      if (fwretract.retracted[motion.extruder])
        motion.unscaled_e_move(-fwretract.settings.retract_length, fwretract.settings.retract_feedrate_mm_s);
    #endif

    // If resume_position is negative
    if (resume_position.e < 0) motion.unscaled_e_move(resume_position.e, feedRate_t(PAUSE_PARK_RETRACT_FEEDRATE));
    #ifdef ADVANCED_PAUSE_RESUME_PRIME
      if (ADVANCED_PAUSE_RESUME_PRIME != 0)
        motion.unscaled_e_move(ADVANCED_PAUSE_RESUME_PRIME, feedRate_t(ADVANCED_PAUSE_PURGE_FEEDRATE));
    #endif
  }

  // Now all extrusion positions are resumed and ready to be confirmed
  // Set extruder to saved position
  planner.set_e_position_mm((motion.destination.e = motion.position.e = resume_position.e));

  ui.pause_show_message(PAUSE_MESSAGE_STATUS);
  #if ENABLED(SOVOL_SV06_RTS)
    if (pause_flag)
      rts.gotoPage(ID_PrintResume_L, ID_PrintResume_D);
    else
      rts.refreshTime();
  #endif

  #ifdef ACTION_ON_RESUMED
    hostui.resumed();
  #elif defined(ACTION_ON_RESUME)
    hostui.resume();
  #endif

  --paused_for_filament_change;

  TERN_(HOST_PROMPT_SUPPORT, hostui.prompt_open(PROMPT_INFO, F("Resuming"), FPSTR(DISMISS_STR)));

  // Resume the print job timer if it was running
  if (print_job_timer.isPaused()) print_job_timer.start();

  #if HAS_MEDIA
    if (paused_for_filament_change) {
      --paused_for_filament_change;
      card.startOrResumeFilePrinting();
      // Write PLR now to update the z axis value
      TERN_(POWER_LOSS_RECOVERY, if (recovery.enabled) recovery.save(true));
    }
  #endif

  #if ALL(ADVANCED_PAUSE_FANS_PAUSE, HAS_FAN)
    Fan::all_resume();
  #endif

  // Turn on the laser at the same power when paused
  TERN_(LASER_FEATURE, cutter.resume());

  TERN_(HAS_FILAMENT_SENSOR, runout.reset());

  ui.reset_status();
  ui.return_to_status();
}

#endif // ADVANCED_PAUSE_FEATURE
