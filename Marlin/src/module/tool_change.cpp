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

#include "../inc/MarlinConfigPre.h"

#if HAS_TOOLCHANGE

#include "tool_change.h"

#include "motion.h"
#include "planner.h"
#include "temperature.h"

#include "../MarlinCore.h"
#include "../gcode/gcode.h"

//#define DEBUG_TOOL_CHANGE
//#define DEBUG_TOOLCHANGE_FILAMENT_SWAP

#if HAS_MULTI_EXTRUDER
  toolchange_settings_t toolchange_settings;  // Initialized by settings.load
#endif

#if ENABLED(TOOLCHANGE_MIGRATION_FEATURE)
  migration_settings_t migration = migration_defaults;
#endif

#if ENABLED(TOOLCHANGE_FS_INIT_BEFORE_SWAP)
  Flags<EXTRUDERS> toolchange_extruder_ready;
#endif

#if ANY(HAS_MARLINUI_MENU, TOOL_SENSOR)
  #include "../lcd/marlinui.h"
#endif

#if ENABLED(MAN_ST_EEPROM_STORAGE)
  #include "settings.h"
#endif

#if ANY(DUAL_X_CARRIAGE, MANUAL_SWITCHING_TOOLHEAD)
  #include "stepper.h"
#endif

#if ENABLED(MANUAL_SWITCHING_TOOLHEAD)
  #include "printcounter.h"
  #if ENABLED(HOST_PROMPT_SUPPORT)
    #include "../feature/host_actions.h"
  #endif
  #if ENABLED(EXTENSIBLE_UI)
    #include "../lcd/extui/ui_api.h"
  #endif
  #include "../libs/buzzer.h"
#endif

#if ANY(SWITCHING_EXTRUDER, SWITCHING_NOZZLE, SERVO_SWITCHING_TOOLHEAD)
  #include "servo.h"
#endif

#if ENABLED(EXT_SOLENOID) && DISABLED(PARKING_EXTRUDER)
  #include "../feature/solenoid.h"
#endif

#if ENABLED(MIXING_EXTRUDER)
  #include "../feature/mixing.h"
#endif

#if HAS_LEVELING
  #include "../feature/bedlevel/bedlevel.h"
#endif

#if HAS_FANMUX
  #include "../feature/fanmux.h"
#endif

#if HAS_PRUSA_MMU3
  #include "../feature/mmu3/mmu3.h"
#elif HAS_PRUSA_MMU2
  #include "../feature/mmu/mmu2.h"
#elif HAS_PRUSA_MMU1
  #include "../feature/mmu/mmu.h"
#elif HAS_CHAMELEON
  #include "../feature/mmu/chameleon.h"
#endif

#if ENABLED(ADVANCED_PAUSE_FEATURE)
  #include "../feature/pause.h"
#endif

#if HAS_BED_PROBE
  #include "probe.h"
#endif

#define DEBUG_OUT ENABLED(DEBUG_TOOL_CHANGE)
#include "../core/debug_out.h"

#if ENABLED(TOOLCHANGE_FILAMENT_SWAP)
  #if TOOLCHANGE_FS_WIPE_RETRACT <= 0
    #undef TOOLCHANGE_FS_WIPE_RETRACT
    #define TOOLCHANGE_FS_WIPE_RETRACT 0
  #endif
#endif

#if DO_SWITCH_EXTRUDER

  #if EXTRUDERS > 3
    #define _SERVO_NR(E) ((E) < 2 ? SWITCHING_EXTRUDER_SERVO_NR : SWITCHING_EXTRUDER_E23_SERVO_NR)
  #else
    #define _SERVO_NR(E) SWITCHING_EXTRUDER_SERVO_NR
  #endif

  void move_extruder_servo(const uint8_t e) {
    planner.synchronize();
    constexpr bool evenExtruders = !(EXTRUDERS & 1);
    if (evenExtruders || e < EXTRUDERS - 1) {
      servo[_SERVO_NR(e)].move(servo_angles[_SERVO_NR(e)][e & 1]);
      safe_delay(500);
    }
  }

#endif // DO_SWITCH_EXTRUDER

#if ENABLED(SWITCHING_NOZZLE)

  #if SWITCHING_NOZZLE_TWO_SERVOS

    inline void _move_nozzle_servo(const uint8_t e, const uint8_t angle_index) {
      constexpr int8_t  sns_index[2] = { SWITCHING_NOZZLE_SERVO_NR, SWITCHING_NOZZLE_E1_SERVO_NR };
      planner.synchronize();
      servo[sns_index[e]].move(servo_angles[sns_index[e]][angle_index]);
      safe_delay(SWITCHING_NOZZLE_SERVO_DWELL);
    }

    void lower_nozzle(const uint8_t e) { _move_nozzle_servo(e, 0); }
    void raise_nozzle(const uint8_t e) { _move_nozzle_servo(e, 1); }

  #else

    void move_nozzle_servo(const uint8_t angle_index) {
      planner.synchronize();
      servo[SWITCHING_NOZZLE_SERVO_NR].move(servo_angles[SWITCHING_NOZZLE_SERVO_NR][angle_index]);
      safe_delay(SWITCHING_NOZZLE_SERVO_DWELL);
    }

  #endif

#endif // SWITCHING_NOZZLE

// Move to position routines
void _line_to_current(const AxisEnum fr_axis, const float fscale=1) {
  motion.goto_current_position(planner.settings.max_feedrate_mm_s[fr_axis] * fscale);
}
void slow_line_to_current(const AxisEnum fr_axis) { _line_to_current(fr_axis, 0.2f); }
void fast_line_to_current(const AxisEnum fr_axis) { _line_to_current(fr_axis, 0.5f); }

#define DEBUG_OUT ENABLED(DEBUG_TOOL_CHANGE)
#include "../core/debug_out.h"

#if ENABLED(MAGNETIC_PARKING_EXTRUDER)

  float parkingposx[2],           // M951 R L
        parkinggrabdistance,      // M951 I
        parkingslowspeed,         // M951 J
        parkinghighspeed,         // M951 H
        parkingtraveldistance,    // M951 D
        compensationmultiplier;

  inline void magnetic_parking_extruder_tool_change(const uint8_t new_tool) {

    const float oldx = motion.position.x,
                grabpos = mpe_settings.parking_xpos[new_tool] + (new_tool ? mpe_settings.grab_distance : -mpe_settings.grab_distance),
                offsetcompensation = TERN0(HAS_TOOL_OFFSETS, motion.active_tool_offset().x * mpe_settings.compensation_factor);

    if (motion.homing_needed_error(_BV(X_AXIS))) return;

    /**
     * Z Lift and Nozzle Offset shift ar defined in caller method to work equal with any Multi Hotend realization
     *
     * Steps:
     *   1. Move high speed to park position of new extruder
     *   2. Move to couple position of new extruder (this also discouple the old extruder)
     *   3. Move to park position of new extruder
     *   4. Move high speed to approach park position of old extruder
     *   5. Move to park position of old extruder
     *   6. Move to starting position
     */

    // STEP 1

    motion.position.x = mpe_settings.parking_xpos[new_tool] + offsetcompensation;

    DEBUG_ECHOPGM("(1) Move extruder ", new_tool);
    DEBUG_POS(" to new extruder ParkPos", motion.position);

    planner.buffer_line(motion.position, mpe_settings.fast_feedrate, new_tool);
    planner.synchronize();

    // STEP 2

    motion.position.x = grabpos + offsetcompensation;

    DEBUG_ECHOPGM("(2) Couple extruder ", new_tool);
    DEBUG_POS(" to new extruder GrabPos", motion.position);

    planner.buffer_line(motion.position, mpe_settings.slow_feedrate, new_tool);
    planner.synchronize();

    // Delay before moving tool, to allow magnetic coupling
    gcode.dwell(150);

    // STEP 3

    motion.position.x = mpe_settings.parking_xpos[new_tool] + offsetcompensation;

    DEBUG_ECHOPGM("(3) Move extruder ", new_tool);
    DEBUG_POS(" back to new extruder ParkPos", motion.position);

    planner.buffer_line(motion.position, mpe_settings.slow_feedrate, new_tool);
    planner.synchronize();

    // STEP 4

    motion.position.x = mpe_settings.parking_xpos[motion.extruder] + (motion.extruder == 0 ? MPE_TRAVEL_DISTANCE : -MPE_TRAVEL_DISTANCE) + offsetcompensation;

    DEBUG_ECHOPGM("(4) Move extruder ", new_tool);
    DEBUG_POS(" close to old extruder ParkPos", motion.position);

    planner.buffer_line(motion.position, mpe_settings.fast_feedrate, new_tool);
    planner.synchronize();

    // STEP 5

    motion.position.x = mpe_settings.parking_xpos[motion.extruder] + offsetcompensation;

    DEBUG_ECHOPGM("(5) Park extruder ", new_tool);
    DEBUG_POS(" at old extruder ParkPos", motion.position);

    planner.buffer_line(motion.position, mpe_settings.slow_feedrate, new_tool);
    planner.synchronize();

    // STEP 6

    motion.position.x = oldx;

    DEBUG_ECHOPGM("(6) Move extruder ", new_tool);
    DEBUG_POS(" to starting position", motion.position);

    planner.buffer_line(motion.position, mpe_settings.fast_feedrate, new_tool);
    planner.synchronize();

    DEBUG_ECHOLNPGM("Autopark done.");
  }

#elif ENABLED(PARKING_EXTRUDER)

  void pe_solenoid_init() {
    for (uint8_t n = 0; n <= 1; ++n) pe_solenoid_set_pin_state(n, !PARKING_EXTRUDER_SOLENOIDS_PINS_ACTIVE);
  }

  void pe_solenoid_set_pin_state(const uint8_t extruder_num, const uint8_t state) {
    switch (extruder_num) {
      case 1: OUT_WRITE(SOL1_PIN, state); break;
      default: OUT_WRITE(SOL0_PIN, state); break;
    }
    #if PARKING_EXTRUDER_SOLENOIDS_DELAY > 0
      gcode.dwell(PARKING_EXTRUDER_SOLENOIDS_DELAY);
    #endif
  }

  bool extruder_parked = true, do_solenoid_activation = true;

  // Modifies tool_change() behavior based on homing side
  bool parking_extruder_unpark_after_homing(const uint8_t final_tool, bool homed_towards_final_tool) {
    do_solenoid_activation = false; // Tell parking_extruder_tool_change to skip solenoid activation

    if (!extruder_parked) return false; // nothing to do

    if (homed_towards_final_tool) {
      pe_solenoid_magnet_off(1 - final_tool);
      DEBUG_ECHOLNPGM("Disengage magnet", 1 - final_tool);
      pe_solenoid_magnet_on(final_tool);
      DEBUG_ECHOLNPGM("Engage magnet", final_tool);
      parking_extruder_set_parked(false);
      return false;
    }

    return true;
  }

  inline void parking_extruder_tool_change(const uint8_t new_tool, bool no_move) {
    if (!no_move) {

      constexpr float parkingposx[] = PARKING_EXTRUDER_PARKING_X;

      #if HAS_TOOL_OFFSETS
        const float x_offset = motion.active_tool_offset().x;
      #else
        constexpr float x_offset = 0;
      #endif

      const float midpos = (parkingposx[0] + parkingposx[1]) * 0.5f + x_offset,
                  grabpos = parkingposx[new_tool] + (new_tool ? PARKING_EXTRUDER_GRAB_DISTANCE : -(PARKING_EXTRUDER_GRAB_DISTANCE)) + x_offset;

      /**
       * 1. Move to park position of old extruder
       * 2. Disengage magnetic field, wait for delay
       * 3. Move near new extruder
       * 4. Engage magnetic field for new extruder
       * 5. Move to parking incl. offset of new extruder
       * 6. Lower Z-Axis
       */

      // STEP 1

      DEBUG_POS("Start PE Tool-Change", motion.position);

      // Don't park the motion.extruder unless unparked
      if (!extruder_parked) {
        motion.position.x = parkingposx[motion.extruder] + x_offset;

        DEBUG_ECHOLNPGM("(1) Park extruder ", motion.extruder);
        DEBUG_POS("Moving ParkPos", motion.position);

        fast_line_to_current(X_AXIS);

        // STEP 2

        planner.synchronize();
        DEBUG_ECHOLNPGM("(2) Disengage magnet");
        pe_solenoid_magnet_off(motion.extruder);

        // STEP 3

        motion.position.x += motion.extruder ? -10 : 10; // move 10mm away from parked extruder

        DEBUG_ECHOLNPGM("(3) Move near new extruder");
        DEBUG_POS("Move away from parked extruder", motion.position);

        fast_line_to_current(X_AXIS);
      }

      // STEP 4

      planner.synchronize();
      DEBUG_ECHOLNPGM("(4) Engage magnetic field");

      // Just save power for inverted magnets
      TERN_(PARKING_EXTRUDER_SOLENOIDS_INVERT, pe_solenoid_magnet_on(motion.extruder));
      pe_solenoid_magnet_on(new_tool);

      // STEP 5

      motion.position.x = grabpos + (new_tool ? -10 : 10);
      fast_line_to_current(X_AXIS);

      motion.position.x = grabpos;

      DEBUG_SYNCHRONIZE();
      DEBUG_POS("(5) Unpark extruder", motion.position);

      slow_line_to_current(X_AXIS);

      // STEP 6

      motion.position.x = DIFF_TERN(HAS_TOOL_OFFSETS, midpos, motion.tool_offset[new_tool].x);

      DEBUG_SYNCHRONIZE();
      DEBUG_POS("(6) Move midway between hotends", motion.position);

      fast_line_to_current(X_AXIS);
      planner.synchronize(); // Always sync the final move

      DEBUG_POS("PE Tool-Change done.", motion.position);
      parking_extruder_set_parked(false);
    }
    else if (do_solenoid_activation) {
      // Deactivate current extruder solenoid
      pe_solenoid_set_pin_state(motion.extruder, !PARKING_EXTRUDER_SOLENOIDS_PINS_ACTIVE);
      // Engage new extruder magnetic field
      pe_solenoid_set_pin_state(new_tool, PARKING_EXTRUDER_SOLENOIDS_PINS_ACTIVE);
    }

    do_solenoid_activation = true; // Activate solenoid for subsequent tool_change()
  }

#elif ENABLED(MANUAL_SWITCHING_TOOLHEAD)

  uint8_t mst_next_tool; // = 0

  // Set the mounted tool, and let its hotend (if any) heat up
  static void mst_set_tool(const uint8_t new_tool) {
    motion.tool = new_tool;
    if (new_tool < EXTRUDERS) motion.extruder = new_tool;
    thermalManager.mount_hotend(new_tool < HOTENDS ? new_tool : -1);
  }

  void mst_init() {
    #if ENABLED(MAN_ST_EEPROM_STORAGE)
      const uint8_t t = toolchange_settings.selected_tool;
      mst_set_tool(t < NUM_TOOLS ? t : 0);
    #else
      mst_set_tool(0);
    #endif
    SERIAL_ECHO_MSG(STR_ACTIVE_EXTRUDER, motion.tool);
  }

  // Turn off the hotend and wait for the user to mount the new tool
  static void mst_tool_change(const uint8_t new_tool) {
    planner.synchronize();

    // Keep the bed and other heaters going, and keep all target temperatures
    thermalManager.mount_hotend(-1);
    stepper.disable_e_steppers();

    // Hold the print and prevent steppers from timing out
    ++paused_for_filament_change;
    const bool timer_running = print_job_timer.isRunning();
    if (timer_running) print_job_timer.pause();

    mst_next_tool = new_tool;
    SERIAL_ECHO_MSG("Mount T", new_tool, " and continue");
    TERN_(HAS_MARLINUI_MENU, ui.pause_show_message(PAUSE_MESSAGE_TOOL_CHANGE, PAUSE_MODE_TOOL_CHANGE));
    TERN_(HOST_PROMPT_SUPPORT, hostui.continue_prompt(FPSTR(tool_name(new_tool))));
    TERN_(EXTENSIBLE_UI, ExtUI::onUserConfirmRequired(FPSTR(tool_name(new_tool))));
    TERN_(HAS_BEEPER, BUZZ(200, 880));

    {
      KEEPALIVE_STATE(PAUSED_FOR_USER);
      marlin.wait_start();                  // LCD click or M108 will clear this
      while (marlin.wait_for_user) marlin.idle_no_sleep();
    }

    TERN_(HAS_MARLINUI_MENU, ui.pause_show_message(PAUSE_MESSAGE_STATUS));
    --paused_for_filament_change;

    gcode.dwell(500);                       // Get new readings from the newly-connected sensor
    mst_set_tool(new_tool);
    TERN_(MAN_ST_EEPROM_AUTOSAVE, (void)settings.save());

    // Get up to temperature before going back to the print
    if (new_tool < HOTENDS && thermalManager.degTargetHotend(new_tool) > 0)
      thermalManager.wait_for_hotend(new_tool);

    if (timer_running) print_job_timer.start();
  }

#endif // MANUAL_SWITCHING_TOOLHEAD

#if ENABLED(TOOL_SENSOR)

  bool tool_sensor_disabled; // = false

  // Return a bitmask of tool sensor states
  inline uint8_t poll_tool_sensor_pins() {
    return (0
      #if PIN_EXISTS(TOOL_SENSOR1)
        | (READ(TOOL_SENSOR1_PIN) << 0)
      #endif
      #if PIN_EXISTS(TOOL_SENSOR2)
        | (READ(TOOL_SENSOR2_PIN) << 1)
      #endif
      #if PIN_EXISTS(TOOL_SENSOR3)
        | (READ(TOOL_SENSOR3_PIN) << 2)
      #endif
      #if PIN_EXISTS(TOOL_SENSOR4)
        | (READ(TOOL_SENSOR4_PIN) << 3)
      #endif
      #if PIN_EXISTS(TOOL_SENSOR5)
        | (READ(TOOL_SENSOR5_PIN) << 4)
      #endif
      #if PIN_EXISTS(TOOL_SENSOR6)
        | (READ(TOOL_SENSOR6_PIN) << 5)
      #endif
      #if PIN_EXISTS(TOOL_SENSOR7)
        | (READ(TOOL_SENSOR7_PIN) << 6)
      #endif
      #if PIN_EXISTS(TOOL_SENSOR8)
        | (READ(TOOL_SENSOR8_PIN) << 7)
      #endif
    );
  }

  uint8_t check_tool_sensor_stats(const uint8_t tool_index, const bool kill_on_error/*=false*/, const bool disable/*=false*/) {
    static uint8_t sensor_tries; // = 0
    for (;;) {
      if (poll_tool_sensor_pins() == _BV(tool_index)) {
        sensor_tries = 0;
        return tool_index;
      }
      else if (kill_on_error && (!tool_sensor_disabled || disable)) {
        sensor_tries++;
        if (sensor_tries > 10) marlin.kill(F("Tool Sensor error"));
        safe_delay(5);
      }
      else {
        sensor_tries++;
        if (sensor_tries > 10) return -1;
        safe_delay(5);
      }
    }
  }

#endif // TOOL_SENSOR

#if ANY(SERVO_SWITCHING_TOOLHEAD, MAGNETIC_SWITCHING_TOOLHEAD, ELECTROMAGNETIC_SWITCHING_TOOLHEAD)
  // A Y distance from the dock toward the work area, as a signed offset from SWITCHING_TOOLHEAD_Y_POS
  constexpr float dock_away(const float dist) { return (SWITCHING_TOOLHEAD_DOCK_DIR) * dist; }
#endif

#if ENABLED(SERVO_SWITCHING_TOOLHEAD)

  inline void servo_switching_toolhead_lock(const bool locked) {
    #ifdef SST_SERVO_ANGLES
      const uint16_t swt_angles[2] = SST_SERVO_ANGLES;
      servo[SST_SERVO_NR].move(swt_angles[locked ? 0 : 1]);
    #elif PIN_EXISTS(SWT_SOLENOID)
      OUT_WRITE(SWT_SOLENOID_PIN, locked);
      gcode.dwell(10);
    #else
      #error "No toolhead locking mechanism configured."
    #endif
  }

  void sst_init() {
    servo_switching_toolhead_lock(true);

    #if ENABLED(TOOL_SENSOR)
      // Init tool sensors
      #if PIN_EXISTS(TOOL_SENSOR1)
        SET_INPUT_PULLUP(TOOL_SENSOR1_PIN);
      #endif
      #if PIN_EXISTS(TOOL_SENSOR2)
        SET_INPUT_PULLUP(TOOL_SENSOR2_PIN);
      #endif
      #if PIN_EXISTS(TOOL_SENSOR3)
        SET_INPUT_PULLUP(TOOL_SENSOR3_PIN);
      #endif
      #if PIN_EXISTS(TOOL_SENSOR4)
        SET_INPUT_PULLUP(TOOL_SENSOR4_PIN);
      #endif
      #if PIN_EXISTS(TOOL_SENSOR5)
        SET_INPUT_PULLUP(TOOL_SENSOR5_PIN);
      #endif
      #if PIN_EXISTS(TOOL_SENSOR6)
        SET_INPUT_PULLUP(TOOL_SENSOR6_PIN);
      #endif
      #if PIN_EXISTS(TOOL_SENSOR7)
        SET_INPUT_PULLUP(TOOL_SENSOR7_PIN);
      #endif
      #if PIN_EXISTS(TOOL_SENSOR8)
        SET_INPUT_PULLUP(TOOL_SENSOR8_PIN);
      #endif

      if (check_tool_sensor_stats(0)) {
        LCD_MESSAGE_F("TC error");
        servo_switching_toolhead_lock(false);
        while (check_tool_sensor_stats(0)) { /* nada */ }
        servo_switching_toolhead_lock(true);
      }
      LCD_MESSAGE_F("TC Success");
    #endif // TOOL_SENSOR
  }

  inline void servo_switching_toolhead_tool_change(const uint8_t new_tool, bool no_move/*=false*/) {
    if (no_move) return;

    // Dock positions are for the carriage, so add the active tool's offset
    constexpr float toolheadposx[] = SWITCHING_TOOLHEAD_X_POS;
    const xyz_pos_t &hoffs = motion.active_tool_offset();
    const float placexpos = hoffs.x + toolheadposx[motion.extruder],
                grabxpos = hoffs.x + toolheadposx[new_tool],
                docky = hoffs.y + SWITCHING_TOOLHEAD_Y_POS;
    #ifdef SWITCHING_TOOLHEAD_Z_POS
      const float dockz = hoffs.z + SWITCHING_TOOLHEAD_Z_POS,
                  startz = motion.position.z;
    #endif

    (void)check_tool_sensor_stats(motion.extruder, true);

    /**
     * 1. Move to switch position of current toolhead
     * 2. Unlock tool and drop it in the dock
     * 3. Move to the new toolhead
     * 4. Grab and lock the new toolhead
     *
     * With SWITCHING_TOOLHEAD_Z_POS the carriage moves to the dock height first.
     * With SWITCHING_TOOLHEAD_Z_CLEAR the tools are lowered into the docks from above.
     */

    // 1. Move to switch position of current toolhead

    DEBUG_POS("Start ST Tool-Change", motion.position);

    motion.position.x = placexpos;

    DEBUG_ECHOLNPGM("(1) Place old tool ", motion.extruder);
    DEBUG_POS("Move X SwitchPos", motion.position);

    fast_line_to_current(X_AXIS);

    #ifdef SWITCHING_TOOLHEAD_Z_POS
      // Move Y clear of the docks before changing Z to the dock height
      motion.position.y = docky + dock_away(SWITCHING_TOOLHEAD_Y_CLEAR);
      DEBUG_POS("Move Y SwitchPos + Clear", motion.position);
      fast_line_to_current(Y_AXIS);

      motion.position.z = dockz + TERN0(SWITCHING_TOOLHEAD_DOCK_VERTICAL, SWITCHING_TOOLHEAD_Z_CLEAR);
      DEBUG_SYNCHRONIZE();
      DEBUG_POS("Move Z SwitchPos", motion.position);
      fast_line_to_current(Z_AXIS);
    #endif

    #if ENABLED(SWITCHING_TOOLHEAD_DOCK_VERTICAL)

      // Move over the dock, then lower the tool into it
      motion.position.y = docky;
      DEBUG_SYNCHRONIZE();
      DEBUG_POS("Move Y SwitchPos", motion.position);
      fast_line_to_current(Y_AXIS);

      motion.position.z = dockz;
      DEBUG_SYNCHRONIZE();
      DEBUG_POS("Move Z SwitchPos", motion.position);
      slow_line_to_current(Z_AXIS);

    #else

      motion.position.y = docky + dock_away(SWITCHING_TOOLHEAD_Y_SECURITY);

      DEBUG_SYNCHRONIZE();
      DEBUG_POS("Move Y SwitchPos + Security", motion.position);

      slow_line_to_current(Y_AXIS);

    #endif

    // 2. Unlock tool and drop it in the dock
    TERN_(TOOL_SENSOR, tool_sensor_disabled = true);

    planner.synchronize();
    DEBUG_ECHOLNPGM("(2) Unlock and Place Toolhead");
    servo_switching_toolhead_lock(false);
    safe_delay(500);

    #if DISABLED(SWITCHING_TOOLHEAD_DOCK_VERTICAL)
      motion.position.y = docky;
      DEBUG_POS("Move Y SwitchPos", motion.position);
      slow_line_to_current(Y_AXIS);
    #endif

    // Wait for move to complete, then another 0.2s
    planner.synchronize();
    safe_delay(200);

    #if ENABLED(SWITCHING_TOOLHEAD_DOCK_VERTICAL)
      motion.position.z += SWITCHING_TOOLHEAD_Z_CLEAR;
      DEBUG_POS("Move back Z clear", motion.position);
      slow_line_to_current(Z_AXIS); // move up away from the docked toolhead
    #else
      motion.position.y += dock_away(SWITCHING_TOOLHEAD_Y_CLEAR);
      DEBUG_POS("Move back Y clear", motion.position);
      slow_line_to_current(Y_AXIS); // move away from docked toolhead
    #endif

    (void)check_tool_sensor_stats(motion.extruder);

    // 3. Move to the new toolhead

    motion.position.x = grabxpos;

    DEBUG_SYNCHRONIZE();
    DEBUG_ECHOLNPGM("(3) Move to new toolhead position");
    DEBUG_POS("Move to new toolhead X", motion.position);

    fast_line_to_current(X_AXIS);

    #if DISABLED(SWITCHING_TOOLHEAD_DOCK_VERTICAL)
      motion.position.y = docky + dock_away(SWITCHING_TOOLHEAD_Y_SECURITY);

      DEBUG_SYNCHRONIZE();
      DEBUG_POS("Move Y SwitchPos + Security", motion.position);

      slow_line_to_current(Y_AXIS);
    #endif

    // 4. Grab and lock the new toolhead

    DEBUG_SYNCHRONIZE();
    DEBUG_ECHOLNPGM("(4) Grab and lock new toolhead");

    #if ENABLED(SWITCHING_TOOLHEAD_DOCK_VERTICAL)
      motion.position.z = dockz;
      DEBUG_POS("Move Z SwitchPos", motion.position);
      slow_line_to_current(Z_AXIS);
    #else
      motion.position.y = docky;
      DEBUG_POS("Move Y SwitchPos", motion.position);
      slow_line_to_current(Y_AXIS);
    #endif

    // Wait for move to finish, pause 0.2s, move servo, pause 0.5s
    planner.synchronize();
    safe_delay(200);

    (void)check_tool_sensor_stats(new_tool, true, true);

    servo_switching_toolhead_lock(true);
    safe_delay(500);

    #if ENABLED(SWITCHING_TOOLHEAD_DOCK_VERTICAL)
      motion.position.z += SWITCHING_TOOLHEAD_Z_CLEAR;
      DEBUG_POS("Move back Z clear", motion.position);
      slow_line_to_current(Z_AXIS); // Lift the new toolhead out of the dock
    #endif

    motion.position.y += dock_away(SWITCHING_TOOLHEAD_Y_CLEAR);
    DEBUG_POS("Move back Y clear", motion.position);
    slow_line_to_current(Y_AXIS); // Move away from docked toolhead

    #ifdef SWITCHING_TOOLHEAD_Z_POS
      // Raise before moving back over the print
      if (motion.position.z < startz) {
        motion.position.z = startz;
        DEBUG_SYNCHRONIZE();
        DEBUG_POS("Move back Z start", motion.position);
        fast_line_to_current(Z_AXIS);
      }
    #endif

    planner.synchronize();        // Always sync the final move

    (void)check_tool_sensor_stats(new_tool, true, true);

    DEBUG_POS("ST Tool-Change done.", motion.position);
  }

#elif ENABLED(MAGNETIC_SWITCHING_TOOLHEAD)

  inline void magnetic_switching_toolhead_tool_change(const uint8_t new_tool, bool no_move/*=false*/) {
    if (no_move) return;

    // Dock positions are for the carriage, so add the active tool's offset
    constexpr float toolheadposx[] = SWITCHING_TOOLHEAD_X_POS,
                    toolheadclearx[] = MAG_ST_X_SECURITY;
    const xyz_pos_t &hoffs = motion.active_tool_offset();
    const float placexpos = hoffs.x + toolheadposx[motion.extruder],
                placexclear = hoffs.x + toolheadclearx[motion.extruder],
                grabxpos = hoffs.x + toolheadposx[new_tool],
                grabxclear = hoffs.x + toolheadclearx[new_tool],
                docky = hoffs.y + SWITCHING_TOOLHEAD_Y_POS;

    /**
     * 1. Move to switch position of current toolhead
     * 2. Release and place toolhead in the dock
     * 3. Move to the new toolhead
     * 4. Grab the new toolhead and move to security position
     */

    DEBUG_POS("Start MST Tool-Change", motion.position);

    // 1. Move to switch position current toolhead

    motion.position.y = docky + dock_away(SWITCHING_TOOLHEAD_Y_CLEAR);

    SERIAL_ECHOLNPGM("(1) Place old tool ", motion.extruder);
    DEBUG_POS("Move Y SwitchPos + Security", motion.position);

    fast_line_to_current(Y_AXIS);

    motion.position.x = placexclear;

    DEBUG_SYNCHRONIZE();
    DEBUG_POS("Move X SwitchPos + Security", motion.position);

    fast_line_to_current(X_AXIS);

    motion.position.y = docky;

    DEBUG_SYNCHRONIZE();
    DEBUG_POS("Move Y SwitchPos", motion.position);

    fast_line_to_current(Y_AXIS);

    motion.position.x = placexpos;

    DEBUG_SYNCHRONIZE();
    DEBUG_POS("Move X SwitchPos", motion.position);

    motion.goto_current_position(planner.settings.max_feedrate_mm_s[X_AXIS] * 0.25f);

    // 2. Release and place toolhead in the dock

    DEBUG_SYNCHRONIZE();
    DEBUG_ECHOLNPGM("(2) Release and Place Toolhead");

    motion.position.y = docky + dock_away(MAG_ST_Y_RELEASE);
    DEBUG_POS("Move Y SwitchPos + Release", motion.position);
    motion.goto_current_position(planner.settings.max_feedrate_mm_s[Y_AXIS] * 0.1f);

    motion.position.y = docky + dock_away(SWITCHING_TOOLHEAD_Y_SECURITY);

    DEBUG_SYNCHRONIZE();
    DEBUG_POS("Move Y SwitchPos + Security", motion.position);

    motion.goto_current_position(planner.settings.max_feedrate_mm_s[Y_AXIS]);

    // 3. Move to new toolhead position

    DEBUG_SYNCHRONIZE();
    DEBUG_ECHOLNPGM("(3) Move to new toolhead position");

    motion.position.x = grabxpos;
    DEBUG_POS("Move to new toolhead X", motion.position);
    fast_line_to_current(X_AXIS);

    // 4. Grab the new toolhead and move to security position

    DEBUG_SYNCHRONIZE();
    DEBUG_ECHOLNPGM("(4) Grab new toolhead, move to security position");

    motion.position.y = docky + dock_away(MAG_ST_Y_RELEASE);
    DEBUG_POS("Move Y SwitchPos + Release", motion.position);
    motion.goto_current_position(planner.settings.max_feedrate_mm_s[Y_AXIS]);

    motion.position.y = docky;

    DEBUG_SYNCHRONIZE();
    DEBUG_POS("Move Y SwitchPos", motion.position);

    _line_to_current(Y_AXIS, 0.2f);

    #if ENABLED(MAG_ST_PRIME_BEFORE_REMOVE) && (MAG_ST_PRIME_MM || MAG_ST_RETRACT_MM)
      #if MAG_ST_PRIME_MM
        motion.position.e += MAG_ST_PRIME_MM;
        planner.buffer_line(motion.position, MMM_TO_MMS(MAG_ST_PRIME_FEEDRATE), new_tool);
      #endif
      #if MAG_ST_RETRACT_MM
        motion.position.e -= MAG_ST_RETRACT_MM;
        planner.buffer_line(motion.position, MMM_TO_MMS(MAG_ST_RETRACT_FEEDRATE), new_tool);
      #endif
    #else
      planner.synchronize();
      safe_delay(100); // Give switch time to settle
    #endif

    motion.position.x = grabxclear;
    DEBUG_POS("Move to new toolhead X + Security", motion.position);
    _line_to_current(X_AXIS, 0.1f);
    planner.synchronize();
    safe_delay(100); // Give switch time to settle

    motion.position.y += dock_away(SWITCHING_TOOLHEAD_Y_CLEAR);
    DEBUG_POS("Move back Y clear", motion.position);
    fast_line_to_current(Y_AXIS); // move away from docked toolhead
    planner.synchronize(); // Always sync last tool-change move

    DEBUG_POS("MST Tool-Change done.", motion.position);
  }

#elif ENABLED(ELECTROMAGNETIC_SWITCHING_TOOLHEAD)

  inline void est_activate_solenoid()   { OUT_WRITE(SOL0_PIN, HIGH); }
  inline void est_deactivate_solenoid() { OUT_WRITE(SOL0_PIN, LOW); }
  void est_init() { est_activate_solenoid(); }

  inline void em_switching_toolhead_tool_change(const uint8_t new_tool, bool no_move) {
    if (no_move) return;

    constexpr float toolheadposx[] = SWITCHING_TOOLHEAD_X_POS;
    const float placexpos = toolheadposx[motion.extruder],
                grabxpos = toolheadposx[new_tool];
    const xyz_pos_t &hoffs = motion.active_tool_offset();

    /**
     * 1. Raise Z-Axis to give enough clearance
     * 2. Move to position near active extruder parking
     * 3. Move gently to park position of active extruder
     * 4. Disengage magnetic field, wait for delay
     * 5. Leave extruder and move to position near new extruder parking
     * 6. Move gently to park position of new extruder
     * 7. Engage magnetic field for new extruder parking
     * 8. Unpark extruder
     * 9. Apply Z hotend offset to current position
     */

    DEBUG_POS("Start EMST Tool-Change", motion.position);

    // 1. Raise Z-Axis to give enough clearance

    motion.position.z += EM_ST_Z_HOP;
    DEBUG_POS("(1) Raise Z-Axis ", motion.position);
    fast_line_to_current(Z_AXIS);

    // 2. Move to position near active extruder parking

    DEBUG_SYNCHRONIZE();
    DEBUG_ECHOLNPGM("(2) Move near active extruder parking", motion.extruder);
    DEBUG_POS("Moving ParkPos", motion.position);

    motion.position.set(hoffs.x + placexpos,
                        hoffs.y + SWITCHING_TOOLHEAD_Y_POS + dock_away(SWITCHING_TOOLHEAD_Y_CLEAR));
    fast_line_to_current(X_AXIS);

    // 3. Move gently to park position of active extruder

    DEBUG_SYNCHRONIZE();
    SERIAL_ECHOLNPGM("(3) Move gently to park position of active extruder", motion.extruder);
    DEBUG_POS("Moving ParkPos", motion.position);

    motion.position.y -= dock_away(SWITCHING_TOOLHEAD_Y_CLEAR);
    slow_line_to_current(Y_AXIS);

    // 4. Disengage magnetic field, wait for delay

    planner.synchronize();
    DEBUG_ECHOLNPGM("(4) Disengage magnet");
    est_deactivate_solenoid();

    // 5. Leave extruder and move to position near new extruder parking

    DEBUG_ECHOLNPGM("(5) Move near new extruder parking");
    DEBUG_POS("Moving ParkPos", motion.position);

    motion.position.y += dock_away(SWITCHING_TOOLHEAD_Y_CLEAR);
    slow_line_to_current(Y_AXIS);
    motion.position.set(hoffs.x + grabxpos,
                         hoffs.y + SWITCHING_TOOLHEAD_Y_POS + dock_away(SWITCHING_TOOLHEAD_Y_CLEAR));
    fast_line_to_current(X_AXIS);

    // 6. Move gently to park position of new extruder

    motion.position.y -= dock_away(SWITCHING_TOOLHEAD_Y_CLEAR);
    if (DEBUGGING(LEVELING)) {
      planner.synchronize();
      DEBUG_ECHOLNPGM("(6) Move near new extruder");
    }
    slow_line_to_current(Y_AXIS);

    // 7. Engage magnetic field for new extruder parking

    planner.synchronize(); // The carriage must be at the new dock before the magnet engages
    DEBUG_ECHOLNPGM("(7) Engage magnetic field");
    est_activate_solenoid();

    // 8. Unpark extruder

    motion.position.y += dock_away(SWITCHING_TOOLHEAD_Y_CLEAR);
    DEBUG_ECHOLNPGM("(8) Unpark extruder");
    slow_line_to_current(X_AXIS);
    planner.synchronize(); // Always sync the final move

    // 9. Apply Z hotend offset to current position

    DEBUG_POS("(9) Applying Z-offset", motion.position);
    motion.position.z += hoffs.z - motion.tool_offset[new_tool].z;

    DEBUG_POS("EMST Tool-Change done.", motion.position);
  }

#endif // ELECTROMAGNETIC_SWITCHING_TOOLHEAD

#if HAS_EXTRUDERS
  inline void invalid_extruder_error(const uint8_t e) {
    SERIAL_ECHO_START();
    SERIAL_CHAR('T'); SERIAL_ECHO(e);
    SERIAL_CHAR(' '); SERIAL_ECHOLNPGM(STR_INVALID_EXTRUDER);
  }
#endif

#if ENABLED(DUAL_X_CARRIAGE)

  /**
   * @brief Dual X Tool Change
   * @details Change tools, with extra behavior based on current mode
   *
   * @param new_tool Tool index to activate
   * @param no_move Flag indicating no moves should take place
   */
  inline void dualx_tool_change(const uint8_t new_tool, bool &no_move) {

    DEBUG_ECHOPGM("Dual X Carriage Mode ");
    switch (motion.idex_mode) {
      case DXC_FULL_CONTROL_MODE: DEBUG_ECHOLNPGM("FULL_CONTROL"); break;
      case DXC_AUTO_PARK_MODE:    DEBUG_ECHOLNPGM("AUTO_PARK");    break;
      case DXC_DUPLICATION_MODE:  DEBUG_ECHOLNPGM("DUPLICATION");  break;
      case DXC_MIRRORED_MODE:     DEBUG_ECHOLNPGM("MIRRORED");     break;
    }

    // Get the home position of the currently-active tool
    const float xhome = motion.x_home_pos(motion.extruder);

    if (motion.idex_mode == DXC_AUTO_PARK_MODE                      // If Auto-Park mode is enabled
        && marlin.isRunning() && !no_move                           // ...and movement is permitted
        && (motion.delayed_move_interval || motion.position.x != xhome) // ...and delayed_move_interval is set OR not "already parked"...
    ) {
      DEBUG_ECHOLNPGM("Move X to ", xhome);
      motion.position.x = xhome;
      motion.goto_current_position(planner.settings.max_feedrate_mm_s[X_AXIS]); // Park the current head
      planner.synchronize();
    }

    // Activate the new extruder ahead of calling motion.set_axis_is_at_home!
    motion.extruder = new_tool;

    // This function resets the max/min values - the current position may be overwritten below.
    // It also clears the X workspace offset (G92), which must survive a tool change.
    #if HAS_WORKSPACE_OFFSET
      const float old_workspace_x = motion.workspace_offset.x;
    #endif
    motion.set_axis_is_at_home(X_AXIS);
    TERN_(HAS_WORKSPACE_OFFSET, motion.workspace_offset.x = old_workspace_x);

    DEBUG_POS("New Extruder", motion.position);

    switch (motion.idex_mode) {
      case DXC_FULL_CONTROL_MODE:
        // New current position is the position of the activated extruder
        motion.position.x = motion.inactive_extruder_x;
        // Save the inactive extruder's position (from the old motion.position)
        motion.inactive_extruder_x = motion.destination.x;
        DEBUG_ECHOLNPGM("DXC Full Control curr.x=", motion.position.x, " dest.x=", motion.destination.x);
        break;
      case DXC_AUTO_PARK_MODE:
        motion.idex_set_parked();
        break;
      default:
        break;
    }

    // Ensure X axis DIR pertains to the correct carriage
    stepper.apply_directions();

    DEBUG_ECHOLNPGM("Active extruder parked: ", motion.active_extruder_parked ? "yes" : "no");
    DEBUG_POS("New extruder (parked)", motion.position);
  }

#endif // DUAL_X_CARRIAGE

/**
 * Prime active tool using TOOLCHANGE_FILAMENT_SWAP settings
 */
#if ENABLED(TOOLCHANGE_FILAMENT_SWAP)

  #define DEBUG_OUT ENABLED(DEBUG_TOOLCHANGE_FILAMENT_SWAP)
  #include "../core/debug_out.h"

  // Define any variables required
  static Flags<EXTRUDERS> extruder_was_primed; // Extruders primed status

  #if ENABLED(TOOLCHANGE_FS_PRIME_FIRST_USED)
    bool enable_first_prime; // As set by M217 V
  #endif

  // Cool down with fan
  inline void filament_swap_cooling() {
    #if HAS_FAN && TOOLCHANGE_FS_FAN >= 0
      fans[TOOLCHANGE_FS_FAN].speed = toolchange_settings.fan_speed;
      gcode.dwell(SEC_TO_MS(toolchange_settings.fan_time));
      fans[TOOLCHANGE_FS_FAN].speed = FAN_OFF_PWM;
    #endif
  }

  /**
   * Check if too cold to move the specified tool
   *
   * Returns TRUE if too cold to move (also echos message: STR_ERR_HOTEND_TOO_COLD)
   * Returns FALSE if able to  move.
   */
  bool too_cold(uint8_t toolID) {
    if (!DEBUGGING(DRYRUN) && thermalManager.targetTooColdToExtrude(toolID)) {
      SERIAL_ECHO_MSG(STR_ERR_HOTEND_TOO_COLD);
      return true;
    }
    return false;
  }

  /**
   * Cutting recovery -- Recover from cutting retraction that occurs at the end of nozzle priming
   *
   * If the motion.extruder is up to temp (!too_cold):
   *  Extrude filament distance = toolchange_settings.extra_resume + toolchange_settings.wipe_retract
   *  set_and_sync_e(e);
   */
  void extruder_cutting_recover(const float e) {
    if (too_cold(motion.extruder)) return;
    const float dist = toolchange_settings.extra_resume + toolchange_settings.wipe_retract;
    DEBUG_ECHOLNPGM("Performing Cutting Recover | Distance: ", dist, " | Speed: ", MMM_TO_MMS(toolchange_settings.unretract_speed), "mm/s");
    motion.unscaled_e_move(dist, MMM_TO_MMS(toolchange_settings.unretract_speed));

    DEBUG_ECHOLNPGM("Set E position: ", e);
    motion.set_and_sync_e(e);  // Resume new E Position
  }

  /**
   * Prime the currently selected extruder (Filament loading only)
   * Leave the E position unchanged so subsequent extrusion works properly.
   *
   * If too_cold(toolID) returns TRUE -> returns without moving extruder.
   * Extruders filament = swap_length + extra prime, then performs cutting retraction if enabled.
   * If cooling fan is enabled, calls filament_swap_cooling();
   */
  void extruder_prime() {
    if (too_cold(motion.extruder)) {
      DEBUG_ECHOLNPGM("Priming Aborted -  Nozzle Too Cold!");
      return; // Extruder too cold to prime
    }

    feedRate_t fr_mm_s = MMM_TO_MMS(toolchange_settings.unretract_speed); // Set default speed for unretract

    const float resume_current_e = motion.position.e;

    #if ENABLED(TOOLCHANGE_FS_SLOW_FIRST_PRIME)
      /**
       * Perform first unretract movement at the slower Prime_Speed to avoid breakage on first prime
       */
      static Flags<EXTRUDERS> extruder_did_first_prime;  // Extruders first priming status
      if (!extruder_did_first_prime[motion.extruder]) {
        extruder_did_first_prime.set(motion.extruder);   // Log first prime complete
        // new nozzle - prime at user-specified speed.
        const feedRate_t prime_mm_s = MMM_TO_MMS(toolchange_settings.prime_speed);
        DEBUG_ECHOLNPGM("First time priming T", motion.extruder, ", reducing speed from ", fr_mm_s, " to ",  prime_mm_s, "mm/s");
        fr_mm_s = prime_mm_s;
        motion.unscaled_e_move(0, fr_mm_s);      // Init planner with 0 length move
      }
    #endif

    // Calculate and perform the priming distance
    if (toolchange_settings.extra_prime >= 0) {
      // Positive extra_prime value
      // - Return filament at speed (fr_mm_s) then extra_prime at prime speed
      DEBUG_ECHOLNPGM("Loading Filament for T", motion.extruder, " | Distance: ", toolchange_settings.swap_length, " | Speed: ", fr_mm_s, "mm/s");
      motion.unscaled_e_move(toolchange_settings.swap_length, fr_mm_s); // Prime (Unretract) filament by extruding equal to Swap Length (Unretract)

      if (toolchange_settings.extra_prime > 0) {
        DEBUG_ECHOLNPGM("Performing Extra Priming for T", motion.extruder, " | Distance: ", toolchange_settings.extra_prime, " | Speed: ", MMM_TO_MMS(toolchange_settings.prime_speed), "mm/s");
        motion.unscaled_e_move(toolchange_settings.extra_prime, MMM_TO_MMS(toolchange_settings.prime_speed)); // Extra Prime Distance
      }
    }
    else {
      // Negative extra_prime value
      // - Unretract distance (swap length) is reduced by the value of extra_prime
      const float eswap = toolchange_settings.swap_length + toolchange_settings.extra_prime;
      DEBUG_ECHOLNPGM("Negative ExtraPrime value - Swap Return Length has been reduced from ", toolchange_settings.swap_length, " to ", eswap);
      DEBUG_ECHOLNPGM("Loading Filament for T", motion.extruder, " | Distance: ", eswap, " | Speed: ", fr_mm_s, "mm/s");
      motion.unscaled_e_move(eswap, fr_mm_s);
    }

    extruder_was_primed.set(motion.extruder); // Log that this extruder has been primed

    // Cutting retraction
    #if TOOLCHANGE_FS_WIPE_RETRACT
      DEBUG_ECHOLNPGM("Performing Cutting Retraction | Distance: ", -toolchange_settings.wipe_retract, " | Speed: ", MMM_TO_MMS(toolchange_settings.retract_speed), "mm/s");
      motion.unscaled_e_move(-toolchange_settings.wipe_retract, MMM_TO_MMS(toolchange_settings.retract_speed));
    #endif

    // Leave E unchanged when priming
    motion.set_and_sync_e(resume_current_e);

    // Cool down with fan
    filament_swap_cooling();
  }

  /**
   * Sequence to Prime the currently selected extruder
   * Raise Z, move the ToolChange_Park if enabled, prime the extruder, move back.
   */
  void tool_change_prime() {

    DEBUG_SECTION(tcp, "tool_change_prime", true);

    if (!too_cold(motion.extruder)) {
      motion.destination = motion.position; // Remember the old position

      const bool ok = TERN0(TOOLCHANGE_PARK, motion.all_axes_homed() && toolchange_settings.enable_park);

      #if HAS_FAN && TOOLCHANGE_FS_FAN >= 0
        // Store and stop fan. Restored on any exit.
        REMEMBER(fan, fans[TOOLCHANGE_FS_FAN].speed, 0);
      #endif

      // Z raise
      if (ok) {
        // Do a small lift to avoid the workpiece in the move back (below)
        motion.position.z += toolchange_settings.z_raise;
        TERN_(HAS_SOFTWARE_ENDSTOPS, NOMORE(motion.position.z, motion.soft_endstop.max.z));
        fast_line_to_current(Z_AXIS);
        planner.synchronize();
      }

      // Park
      #if ENABLED(TOOLCHANGE_PARK)
        if (ok) {
          #if DISABLED(TOOLCHANGE_PARK_Y_ONLY)
            motion.position.x = toolchange_settings.change_point.x;
            // Keep an IDEX carriage out of the other carriage's path
            #if ALL(DUAL_X_CARRIAGE, HAS_SOFTWARE_ENDSTOPS)
              LIMIT(motion.position.x, motion.soft_endstop.min.x, motion.soft_endstop.max.x);
            #endif
          #endif
          IF_DISABLED(TOOLCHANGE_PARK_X_ONLY, motion.position.y = toolchange_settings.change_point.y);
          #if NONE(TOOLCHANGE_PARK_X_ONLY, TOOLCHANGE_PARK_Y_ONLY)
            SECONDARY_AXIS_CODE(
              motion.position.i = toolchange_settings.change_point.i,
              motion.position.j = toolchange_settings.change_point.j,
              motion.position.k = toolchange_settings.change_point.k,
              motion.position.u = toolchange_settings.change_point.u,
              motion.position.v = toolchange_settings.change_point.v,
              motion.position.w = toolchange_settings.change_point.w
            );
          #endif
          planner.buffer_line(motion.position, MMM_TO_MMS(TOOLCHANGE_PARK_XY_FEEDRATE), motion.extruder);
          planner.synchronize();
        }
      #endif

      // Prime without changing E
      extruder_prime();

      // Move back
      #if ENABLED(TOOLCHANGE_PARK)
        if (ok) {
          #if ENABLED(TOOLCHANGE_NO_RETURN)
            motion.destination.x = motion.position.x;
            motion.destination.y = motion.position.y;
          #endif
          motion.blocking_move_xy(motion.destination, MMM_TO_MMS(TOOLCHANGE_PARK_XY_FEEDRATE));
          motion.blocking_move_z(motion.destination.z, planner.settings.max_feedrate_mm_s[Z_AXIS]);
          planner.synchronize();
        }
      #endif

      // Clone previous position
      extruder_cutting_recover(motion.destination.e); // Cutting recover

      // Retract if previously retracted
      #if ENABLED(FWRETRACT)
        if (fwretract.retracted[motion.extruder])
          motion.unscaled_e_move(-fwretract.settings.retract_length, fwretract.settings.retract_feedrate_mm_s);
      #endif

      // If resume_position is negative
      if (motion.position.e < 0) motion.unscaled_e_move(motion.position.e, MMM_TO_MMS(toolchange_settings.retract_speed));

      planner.synchronize();
      motion.sync_plan_position_e(); // Extruder primed and ready
    }
  }

#endif // TOOLCHANGE_FILAMENT_SWAP

/**
 * Perform a tool-change, which may result in moving the
 * previous tool out of the way and the new tool into place.
 */
void tool_change(const uint8_t new_tool, bool no_move/*=false*/) {
  DEBUG_ECHOLNPGM("tool change, new_tool: ", new_tool);

  if (TERN0(MAGNETIC_SWITCHING_TOOLHEAD, new_tool == motion.extruder))
    return;

  #if ENABLED(MANUAL_SWITCHING_TOOLHEAD)
    if (new_tool == motion.tool) return;
    const bool just_set = no_move;          // T<n> S1 : The tool is already mounted
  #endif

  #if ENABLED(MIXING_EXTRUDER)

    UNUSED(no_move);

    if (new_tool >= MIXING_VIRTUAL_TOOLS)
      return invalid_extruder_error(new_tool);

    #if MIXING_VIRTUAL_TOOLS > 1
      // T0-Tnnn: Switch virtual tool by changing the index to the mix
      mixer.T(new_tool);
    #endif

  #elif HAS_PRUSA_MMU3

    UNUSED(no_move);

    if (new_tool >= EXTRUDERS) return invalid_extruder_error(new_tool);

    mmu3.tool_change(new_tool);

  #elif HAS_CHAMELEON

    UNUSED(no_move);

    if (new_tool >= EXTRUDERS) return invalid_extruder_error(new_tool);

    chameleon.tool_change(new_tool);

  #elif HAS_PRUSA_MMU2

    UNUSED(no_move);

    if (new_tool >= EXTRUDERS) return invalid_extruder_error(new_tool);

    mmu2.tool_change(new_tool);

  #elif EXTRUDERS == 0

    // Nothing to do
    UNUSED(new_tool); UNUSED(no_move);

  #elif EXTRUDERS < 2 && DISABLED(MANUAL_SWITCHING_TOOLHEAD)

    UNUSED(no_move);

    if (new_tool) invalid_extruder_error(new_tool);
    return;

  #elif HAS_MULTI_EXTRUDER

    planner.synchronize();

    #if ENABLED(DUAL_X_CARRIAGE)  // Only T0 allowed if the Printer is in DXC_DUPLICATION_MODE or DXC_MIRRORED_MODE
      if (new_tool != 0 && motion.idex_is_duplicating())
         return invalid_extruder_error(new_tool);
    #endif

    if (new_tool >= TERN(MANUAL_SWITCHING_TOOLHEAD, NUM_TOOLS, EXTRUDERS))
      return invalid_extruder_error(new_tool);

    if (!no_move && motion.homing_needed()) {
      no_move = true;
      DEBUG_ECHOLNPGM("No move (not homed)");
    }

    TERN_(HAS_MARLINUI_MENU, if (!no_move) ui.update());

    const bool idex_full_control = TERN0(DUAL_X_CARRIAGE, motion.idex_mode == DXC_FULL_CONTROL_MODE);
    const uint8_t old_tool = motion.active_tool();
    const bool can_move_away = !no_move && !idex_full_control;

    #if ENABLED(AUTO_BED_LEVELING_UBL) || (HAS_LEVELING && HAS_TOOL_OFFSETS)
      // Suspend leveling for the tool change. With leveling active, applying the XY hotend
      // offset re-levels the planner position at a different XY, so Z drifts with every change.
      // (For UBL this is also a workaround for the mesh boundary.)
      #define TOOLCHANGE_SUSPENDS_LEVELING 1
      const bool was_leveled = planner.leveling_active;
      const float leveled_z = motion.position.z;
      TEMPORARY_BED_LEVELING_STATE(false);
      const float z_correction = motion.position.z - leveled_z;
    #endif

    // First tool priming. To prime again, reboot the machine. -- Should only occur for first T0 after powerup!
    #if ENABLED(TOOLCHANGE_FS_PRIME_FIRST_USED)
      if (enable_first_prime && old_tool == 0 && new_tool == 0 && !extruder_was_primed[0]) {
        tool_change_prime();
        TERN_(TOOLCHANGE_FS_INIT_BEFORE_SWAP, toolchange_extruder_ready.set(old_tool)); // Primed and initialized
      }
    #endif

    if (new_tool != old_tool || TERN0(PARKING_EXTRUDER, extruder_parked)) { // PARKING_EXTRUDER may need to attach old_tool when homing
      motion.destination = motion.position;

      #if ALL(TOOLCHANGE_FILAMENT_SWAP, HAS_FAN) && TOOLCHANGE_FS_FAN >= 0
        // Store and stop fan. Restored on any exit.
        REMEMBER(fan, fans[TOOLCHANGE_FS_FAN].speed, 0);
      #endif

      // Z raise before retraction
      #if ENABLED(TOOLCHANGE_ZRAISE_BEFORE_RETRACT) && !HAS_SWITCHING_NOZZLE
        if (can_move_away && TERN1(TOOLCHANGE_PARK, toolchange_settings.enable_park)) {
          // Do a small lift to avoid the workpiece in the move back (below)
          motion.position.z += toolchange_settings.z_raise;
          TERN_(HAS_SOFTWARE_ENDSTOPS, NOMORE(motion.position.z, motion.soft_endstop.max.z));
          fast_line_to_current(Z_AXIS);
          planner.synchronize();
        }
      #endif

      // Unload / Retract
      #if ENABLED(TOOLCHANGE_FILAMENT_SWAP)
        const bool should_swap = can_move_away && toolchange_settings.swap_length;
        if (should_swap) {
          if (too_cold(old_tool)) {
            // If SingleNozzle setup is too cold, unable to perform tool_change.
            if (ENABLED(SINGLENOZZLE)) { motion.extruder = new_tool; return; }
          }
          else if (extruder_was_primed[old_tool]) {
            // Retract the old extruder if it was previously primed
            // To-Do: Should SingleNozzle always retract?
            DEBUG_ECHOLNPGM("Retracting Filament for T", old_tool, ". | Distance: ", toolchange_settings.swap_length, " | Speed: ", MMM_TO_MMS(toolchange_settings.retract_speed), "mm/s");
            motion.unscaled_e_move(-toolchange_settings.swap_length, MMM_TO_MMS(toolchange_settings.retract_speed));
          }
        }
      #endif

      REMEMBER(fr, motion.feedrate_mm_s, XY_PROBE_FEEDRATE_MM_S);

      #if HAS_SOFTWARE_ENDSTOPS
        #if HAS_TOOL_OFFSETS
          #define _EXT_ARGS , old_tool, new_tool
        #else
          #define _EXT_ARGS
        #endif
        motion.update_software_endstops(X_AXIS _EXT_ARGS);
        #if DISABLED(DUAL_X_CARRIAGE)
          motion.update_software_endstops(Y_AXIS _EXT_ARGS);
          motion.update_software_endstops(Z_AXIS _EXT_ARGS);
        #endif
      #endif

      // Toolchange Z-Raise
      #if NONE(TOOLCHANGE_ZRAISE_BEFORE_RETRACT, HAS_SWITCHING_NOZZLE)
        if (can_move_away && TERN1(TOOLCHANGE_PARK, toolchange_settings.enable_park)) {
          // Do a small lift to avoid the workpiece in the move back (below)
          motion.position.z += toolchange_settings.z_raise;
          TERN_(HAS_SOFTWARE_ENDSTOPS, NOMORE(motion.position.z, motion.soft_endstop.max.z));
          fast_line_to_current(Z_AXIS);
        }
      #endif

      // Toolchange park
      #if ENABLED(TOOLCHANGE_PARK) && !HAS_SWITCHING_NOZZLE
        if (can_move_away && toolchange_settings.enable_park) {
          // With DUAL_X_CARRIAGE the old carriage is parked at its own home below,
          // so don't send it to an X change point that may be in the other carriage's path.
          #if NONE(TOOLCHANGE_PARK_Y_ONLY, DUAL_X_CARRIAGE)
            motion.position.x = toolchange_settings.change_point.x;
          #endif
          IF_DISABLED(TOOLCHANGE_PARK_X_ONLY, motion.position.y = toolchange_settings.change_point.y);
          #if NONE(TOOLCHANGE_PARK_X_ONLY, TOOLCHANGE_PARK_Y_ONLY)
            SECONDARY_AXIS_CODE(
              motion.position.i = toolchange_settings.change_point.i,
              motion.position.j = toolchange_settings.change_point.j,
              motion.position.k = toolchange_settings.change_point.k,
              motion.position.u = toolchange_settings.change_point.u,
              motion.position.v = toolchange_settings.change_point.v,
              motion.position.w = toolchange_settings.change_point.w
            );
          #endif
          planner.buffer_line(motion.position, MMM_TO_MMS(TOOLCHANGE_PARK_XY_FEEDRATE), motion.extruder);
          planner.synchronize();
        }
      #endif

      // Tool offsets
      #if HAS_TOOL_OFFSETS
        xyz_pos_t diff = motion.tool_offset[new_tool] - motion.tool_offset[old_tool];
        TERN_(DUAL_X_CARRIAGE, diff.x = 0);
      #else
        constexpr xyz_pos_t diff{0};
      #endif

      // Implementation-specific calls
      #if ENABLED(DUAL_X_CARRIAGE)
        dualx_tool_change(new_tool, no_move);
      #elif ENABLED(PARKING_EXTRUDER)                                   // Dual Parking extruder
        parking_extruder_tool_change(new_tool, no_move);
      #elif ENABLED(MAGNETIC_PARKING_EXTRUDER)                          // Magnetic Parking extruder
        magnetic_parking_extruder_tool_change(new_tool);
      #elif ENABLED(MANUAL_SWITCHING_TOOLHEAD)                          // Manual Switching Toolhead
        if (just_set) mst_set_tool(new_tool); else mst_tool_change(new_tool);
      #elif ENABLED(SERVO_SWITCHING_TOOLHEAD)                           // Servo Switching Toolhead
        servo_switching_toolhead_tool_change(new_tool, no_move);
      #elif ENABLED(MAGNETIC_SWITCHING_TOOLHEAD)                        // Magnetic Switching Toolhead
        magnetic_switching_toolhead_tool_change(new_tool, no_move);
      #elif ENABLED(ELECTROMAGNETIC_SWITCHING_TOOLHEAD)                 // Magnetic Switching ToolChanger
        em_switching_toolhead_tool_change(new_tool, no_move);
      #elif ENABLED(SWITCHING_NOZZLE)                                   // Switching Nozzle
        // Raise by a configured distance to avoid workpiece, except with
        // SWITCHING_NOZZLE_TWO_SERVOS, as both nozzles will lift instead.
        TERN_(SWITCHING_NOZZLE_TWO_SERVOS, raise_nozzle(old_tool));
        if (!no_move) {
          const float newz = motion.position.z + _MAX(-diff.z, 0.0);
          // Check if Z has space to compensate at least z_offset, and if not, just abort now
          const float maxz = _MIN(TERN(HAS_SOFTWARE_ENDSTOPS, motion.soft_endstop.max.z, Z_MAX_POS), Z_MAX_POS);
          if (newz > maxz) return;
          motion.position.z = _MIN(newz + toolchange_settings.z_raise, maxz);
          fast_line_to_current(Z_AXIS);
        }
        #if SWITCHING_NOZZLE_TWO_SERVOS                                 // Switching Nozzle with two servos
          lower_nozzle(new_tool);
        #else
          move_nozzle_servo(new_tool);
        #endif
      #elif ANY(MECHANICAL_SWITCHING_EXTRUDER, MECHANICAL_SWITCHING_NOZZLE)
        if (!no_move) {
          motion.position.z = _MIN(motion.position.z + toolchange_settings.z_raise, _MIN(TERN(HAS_SOFTWARE_ENDSTOPS, motion.soft_endstop.max.z, Z_MAX_POS), Z_MAX_POS));
          fast_line_to_current(Z_AXIS);
        }
      #endif

      #if NONE(DUAL_X_CARRIAGE, MANUAL_SWITCHING_TOOLHEAD)
        motion.extruder = new_tool; // Set the new active extruder
      #endif

      TERN_(TOOL_SENSOR, tool_sensor_disabled = false);

      (void)check_tool_sensor_stats(motion.extruder, true);

      // The newly-selected extruder XYZ is actually at...
      #if ENABLED(SCARA)
        // SCARA tool XY offsets turn with the forearm and are in its kinematics: the new tool is
        // where the arm puts it now, so get the XY from the steppers. Only Z offsets are simple.
        TERN_(HAS_TOOL_OFFSETS, diff.x = diff.y = 0);
        motion.get_cartesian_from_steppers();
        motion.position.x = motion.cartes.x;
        motion.position.y = motion.cartes.y;
      #endif
      DEBUG_ECHOLNPGM("Offset Tool XYZ by { ", diff.x, ", ", diff.y, ", ", diff.z, " }");
      motion.position += diff;

      // Tell the planner the new "current position"
      motion.sync_plan_position();

      #if ENABLED(DELTA)
        //LOOP_NUM_AXES(i) motion.update_software_endstops(i); // or modify the constrain function
        const bool safe_to_move = motion.position.z < delta_clip_start_height - 1;
      #else
        constexpr bool safe_to_move = true;
      #endif

      // Return to position and lower again
      const bool should_move = safe_to_move && !no_move && marlin.isRunning();
      if (should_move) {

        #if ANY(SINGLENOZZLE_STANDBY_TEMP, SINGLENOZZLE_STANDBY_FAN)
          thermalManager.singlenozzle_change(old_tool, new_tool);
        #endif

        #if ENABLED(TOOLCHANGE_FILAMENT_SWAP)
          if (should_swap && !too_cold(motion.extruder))
            extruder_prime(); // Prime selected Extruder
        #endif

        // Prevent a move outside physical bounds
        #if ENABLED(MAGNETIC_SWITCHING_TOOLHEAD)
          // If the original position is within tool store area, go to X origin at once
          if ((motion.destination.y - SWITCHING_TOOLHEAD_Y_POS) * (SWITCHING_TOOLHEAD_DOCK_DIR) < SWITCHING_TOOLHEAD_Y_CLEAR) {
            motion.position.x = X_MIN_POS;
            planner.buffer_line(motion.position, planner.settings.max_feedrate_mm_s[X_AXIS], new_tool);
            planner.synchronize();
          }
        #else
          motion.apply_limits(motion.destination);
        #endif

        // Should the nozzle move back to the old position?
        if (can_move_away) {
          #if ENABLED(TOOLCHANGE_NO_RETURN)
            // Just move back down
            DEBUG_ECHOLNPGM("Move back Z only");

            if (TERN1(TOOLCHANGE_PARK, toolchange_settings.enable_park))
              motion.blocking_move_z(motion.destination.z, planner.settings.max_feedrate_mm_s[Z_AXIS]);

          #else // !TOOLCHANGE_NO_RETURN
            // Move back to the original (or adjusted) position
            DEBUG_POS("Move back", motion.destination);

            #if ENABLED(TOOLCHANGE_PARK)
              if (toolchange_settings.enable_park) motion.blocking_move_xy_z(motion.destination, motion.destination.z, MMM_TO_MMS(TOOLCHANGE_PARK_XY_FEEDRATE));
            #else
              motion.blocking_move_xy(motion.destination, planner.settings.max_feedrate_mm_s[X_AXIS] * 0.5f);

              // If using MECHANICAL_SWITCHING extruder/nozzle, set HOTEND_OFFSET in Z axis after running EVENT_GCODE_TOOLCHANGE below.
              #if NONE(MECHANICAL_SWITCHING_EXTRUDER, MECHANICAL_SWITCHING_NOZZLE)
                motion.blocking_move_z(motion.destination.z, planner.settings.max_feedrate_mm_s[Z_AXIS]);
                SECONDARY_AXIS_CODE(
                  motion.blocking_move_i(motion.destination.i, planner.settings.max_feedrate_mm_s[I_AXIS]),
                  motion.blocking_move_j(motion.destination.j, planner.settings.max_feedrate_mm_s[J_AXIS]),
                  motion.blocking_move_k(motion.destination.k, planner.settings.max_feedrate_mm_s[K_AXIS]),
                  motion.blocking_move_u(motion.destination.u, planner.settings.max_feedrate_mm_s[U_AXIS]),
                  motion.blocking_move_v(motion.destination.v, planner.settings.max_feedrate_mm_s[V_AXIS]),
                  motion.blocking_move_w(motion.destination.w, planner.settings.max_feedrate_mm_s[W_AXIS])
                );
              #endif

            #endif // !TOOLCHANGE_PARK

          #endif // !TOOLCHANGE_NO_RETURN
        }

        else DEBUG_ECHOLNPGM("Move back skipped");

        #if ENABLED(TOOLCHANGE_FILAMENT_SWAP)
          if (should_swap && !too_cold(motion.extruder)) {
            extruder_cutting_recover(0); // New extruder primed and set to 0

            // Restart Fan
            #if HAS_FAN && TOOLCHANGE_FS_FAN >= 0
              RESTORE(fan);
            #endif
          }
        #endif

        TERN_(DUAL_X_CARRIAGE, motion.idex_set_parked(false));
      } // should_move

      #if HAS_SWITCHING_NOZZLE
        // Move back down. (Including when the new tool is higher.)
        if (!should_move)
          motion.blocking_move_z(motion.destination.z, planner.settings.max_feedrate_mm_s[Z_AXIS]);
      #endif

    } // (new_tool != old_tool)
    else {
      // For switching-nozzle-with-servos you may have manually-edited servo angles
      // or other functions that can affect angles. So here we ensure a T# command
      // restores active tool position even when recalling the same tool.
      TERN_(SWITCHING_NOZZLE_TWO_SERVOS, lower_nozzle(new_tool));
    }

    planner.synchronize();

    #if ENABLED(EXT_SOLENOID) && DISABLED(PARKING_EXTRUDER)
      disable_all_solenoids();
      enable_solenoid(motion.extruder);
    #endif

    #if HAS_PRUSA_MMU1
      if (new_tool >= E_STEPPERS) return invalid_extruder_error(new_tool);
      select_multiplexed_stepper(new_tool);
    #endif

    #if DO_SWITCH_EXTRUDER
      planner.synchronize();
      move_extruder_servo(motion.extruder);
    #endif

    TERN_(HAS_FANMUX, fanmux_switch(motion.extruder));

    #if defined(EVENT_GCODE_PARK_T0) || defined(EVENT_GCODE_PARK_T1) || defined(EVENT_GCODE_PARK_T2) || defined(EVENT_GCODE_PARK_T3) || defined(EVENT_GCODE_PARK_T4) || defined(EVENT_GCODE_PARK_T5) || defined(EVENT_GCODE_PARK_T6) || defined(EVENT_GCODE_PARK_T7)
      #define HAS_EVENT_GCODE_PARK 1
    #endif
    #if ANY(TC_GCODE_USE_GLOBAL_X, TC_GCODE_USE_GLOBAL_Y, TC_GCODE_USE_GLOBAL_Z)
      #define HAS_TC_GCODE_USE_GLOBAL 1
    #endif

    // Event G-code may call G28 or T, which call tool_change again. Don't recurse.
    static bool in_event_gcode; // = false

    if (!in_event_gcode && (ENABLED(EVENT_GCODE_TOOLCHANGE_ALWAYS_RUN) || !no_move)) {

      REMEMBER(evt, in_event_gcode, true);

      #if ANY(HAS_EVENT_GCODE_PARK, HAS_TC_GCODE_USE_GLOBAL)
        xyz_pos_t old_workspace_offset;
      #endif

      #if HAS_EVENT_GCODE_PARK

        old_workspace_offset = motion.workspace_offset;

        #if HAS_TC_GCODE_USE_GLOBAL
          const xyz_pos_t &ho = motion.tool_offset[new_tool];
          TERN_(TC_GCODE_USE_GLOBAL_X, motion.workspace_offset.x -= ho.x);
          TERN_(TC_GCODE_USE_GLOBAL_Y, motion.workspace_offset.y -= ho.y);
          TERN_(TC_GCODE_USE_GLOBAL_Z, motion.workspace_offset.z -= ho.z);
        #endif

        switch (old_tool) {
          default: break;
          #ifdef EVENT_GCODE_PARK_T0
            case 0: gcode.process_subcommands_now(F(EVENT_GCODE_PARK_T0)); break;
          #endif
          #ifdef EVENT_GCODE_PARK_T1
            case 1: gcode.process_subcommands_now(F(EVENT_GCODE_PARK_T1)); break;
          #endif
          #ifdef EVENT_GCODE_PARK_T2
            case 2: gcode.process_subcommands_now(F(EVENT_GCODE_PARK_T2)); break;
          #endif
          #ifdef EVENT_GCODE_PARK_T3
            case 3: gcode.process_subcommands_now(F(EVENT_GCODE_PARK_T3)); break;
          #endif
          #ifdef EVENT_GCODE_PARK_T4
            case 4: gcode.process_subcommands_now(F(EVENT_GCODE_PARK_T4)); break;
          #endif
          #ifdef EVENT_GCODE_PARK_T5
            case 5: gcode.process_subcommands_now(F(EVENT_GCODE_PARK_T5)); break;
          #endif
          #ifdef EVENT_GCODE_PARK_T6
            case 6: gcode.process_subcommands_now(F(EVENT_GCODE_PARK_T6)); break;
          #endif
          #ifdef EVENT_GCODE_PARK_T7
            case 7: gcode.process_subcommands_now(F(EVENT_GCODE_PARK_T7)); break;
          #endif
        }

        motion.workspace_offset = old_workspace_offset;

      #endif // HAS_EVENT_GCODE_PARK

      #if HAS_TC_GCODE_USE_GLOBAL
        // G0/G1/G2/G3/G5 moves are relative to the active tool.
        // Shift the workspace to make custom moves relative to T0.
        if (new_tool > 0) {
          old_workspace_offset = motion.workspace_offset;
          const xyz_pos_t &he = motion.tool_offset[new_tool];
          TERN_(TC_GCODE_USE_GLOBAL_X, motion.workspace_offset.x -= he.x);
          TERN_(TC_GCODE_USE_GLOBAL_Y, motion.workspace_offset.y -= he.y);
          TERN_(TC_GCODE_USE_GLOBAL_Z, motion.workspace_offset.z -= he.z);
        }
      #endif

      switch (new_tool) {
        default: break;
        #ifdef EVENT_GCODE_TOOLCHANGE_T0
          case 0: gcode.process_subcommands_now(F(EVENT_GCODE_TOOLCHANGE_T0)); break;
        #endif
        #ifdef EVENT_GCODE_TOOLCHANGE_T1
          case 1: gcode.process_subcommands_now(F(EVENT_GCODE_TOOLCHANGE_T1)); break;
        #endif
        #ifdef EVENT_GCODE_TOOLCHANGE_T2
          case 2: gcode.process_subcommands_now(F(EVENT_GCODE_TOOLCHANGE_T2)); break;
        #endif
        #ifdef EVENT_GCODE_TOOLCHANGE_T3
          case 3: gcode.process_subcommands_now(F(EVENT_GCODE_TOOLCHANGE_T3)); break;
        #endif
        #ifdef EVENT_GCODE_TOOLCHANGE_T4
          case 4: gcode.process_subcommands_now(F(EVENT_GCODE_TOOLCHANGE_T4)); break;
        #endif
        #ifdef EVENT_GCODE_TOOLCHANGE_T5
          case 5: gcode.process_subcommands_now(F(EVENT_GCODE_TOOLCHANGE_T5)); break;
        #endif
        #ifdef EVENT_GCODE_TOOLCHANGE_T6
          case 6: gcode.process_subcommands_now(F(EVENT_GCODE_TOOLCHANGE_T6)); break;
        #endif
        #ifdef EVENT_GCODE_TOOLCHANGE_T7
          case 7: gcode.process_subcommands_now(F(EVENT_GCODE_TOOLCHANGE_T7)); break;
        #endif
      }

      #if HAS_TC_GCODE_USE_GLOBAL
        if (new_tool > 0) motion.workspace_offset = old_workspace_offset;
      #endif

      // If using MECHANICAL_SWITCHING extruder/nozzle, set HOTEND_OFFSET in Z axis after running EVENT_GCODE_TOOLCHANGE
      // so that nozzle does not lower below print surface if new hotend Z offset is higher than old hotend Z offset.
      #if ANY(MECHANICAL_SWITCHING_EXTRUDER, MECHANICAL_SWITCHING_NOZZLE)
        #if HAS_TOOL_OFFSETS
          xyz_pos_t diff = motion.tool_offset[new_tool] - motion.tool_offset[old_tool];
          TERN_(DUAL_X_CARRIAGE, diff.x = 0);
        #else
          constexpr xyz_pos_t diff{0};
        #endif

        if (!no_move) {
          // Move to new hotend Z offset and reverse Z_RAISE
          motion.blocking_move_z(
            _MIN(
              _MAX((motion.destination.z - diff.z) - toolchange_settings.z_raise,
              _MAX(TERN(HAS_SOFTWARE_ENDSTOPS, motion.soft_endstop.min.z, Z_MIN_POS), Z_MIN_POS)
            ),
            _MIN(TERN(HAS_SOFTWARE_ENDSTOPS, motion.soft_endstop.max.z, Z_MAX_POS), Z_MAX_POS)),
            planner.settings.max_feedrate_mm_s[Z_AXIS]
          );
        }
      #endif

      #ifdef EVENT_GCODE_AFTER_TOOLCHANGE
        if (TERN1(DUAL_X_CARRIAGE, motion.idex_mode == DXC_AUTO_PARK_MODE))
          gcode.process_subcommands_now(F(EVENT_GCODE_AFTER_TOOLCHANGE));
      #endif

    } // EVENT_GCODE_TOOLCHANGE_ALWAYS_RUN || !no_move

    #if TOOLCHANGE_SUSPENDS_LEVELING
      // If the tool didn't return to the same XY the mesh height is different here.
      // Follow the mesh so the next moves aren't too high or low.
      if (was_leveled && !planner.leveling_active && !no_move && marlin.isRunning()) {
        const float new_z = motion.position.z - z_correction;
        set_bed_leveling_enabled(true);
        if (!NEAR(new_z, motion.position.z))
          motion.blocking_move_z(new_z, planner.settings.max_feedrate_mm_s[Z_AXIS]);
      }
    #endif

    SERIAL_ECHOLNPGM(STR_ACTIVE_EXTRUDER, motion.active_tool());

  #endif // HAS_MULTI_EXTRUDER
}

#if ENABLED(TOOLCHANGE_MIGRATION_FEATURE)

  #define DEBUG_OUT ENABLED(DEBUG_TOOLCHANGE_MIGRATION_FEATURE)
  #include "../core/debug_out.h"

  bool extruder_migration() {

    if (thermalManager.targetTooColdToExtrude(motion.extruder)) {
      DEBUG_ECHOLNPGM("Migration Source Too Cold");
      return false;
    }

    // No auto-migration or specified target?
    if (!migration.target && motion.extruder >= migration.last) {
      DEBUG_ECHO_MSG("No Migration Target");
      DEBUG_ECHO_MSG("Target: ", migration.target, " Last: ", migration.last, " Active: ", motion.extruder);
      migration.automode = false;
      return false;
    }

    // Migrate to a target or the next extruder

    uint8_t migration_extruder = motion.extruder;

    if (migration.target) {
      DEBUG_ECHOLNPGM("Migration using fixed target");
      // Specified target ok?
      const int16_t t = migration.target - 1;
      if (t != motion.extruder) migration_extruder = t;
    }
    else if (migration.automode && migration_extruder < migration.last && migration_extruder < EXTRUDERS - 1)
      migration_extruder++;

    if (migration_extruder == motion.extruder) {
      DEBUG_ECHOLNPGM("Migration source matches active");
      return false;
    }

    // Migration begins
    DEBUG_ECHOLNPGM("Beginning migration");

    migration.in_progress = true; // Prevent runout script
    planner.synchronize();

    // Remember position before migration
    const float resume_current_e = motion.position.e;

    // Migrate the flow
    planner.set_flow(migration_extruder, planner.flow_percentage[motion.extruder]);

    // Migrate the retracted state
    #if ENABLED(FWRETRACT)
      fwretract.retracted.set(migration_extruder, fwretract.retracted[motion.extruder]);
    #endif

    // Migrate the temperature to the new hotend
    #if HAS_MULTI_HOTEND
      thermalManager.setTargetHotend(thermalManager.degTargetHotend(motion.extruder), migration_extruder);
      TERN_(AUTOTEMP, thermalManager.autotemp_update());
      thermalManager.set_heating_message(0);
      thermalManager.wait_for_hotend(motion.extruder);
    #endif

    // Migrate Linear Advance K factor to the new extruder
    TERN_(HAS_LIN_ADVANCE_K, planner.set_advance_k(planner.get_advance_k(migration_extruder), motion.extruder));

    // Temporary migration toolchange_settings restored on exit. i.e., before next tool_change().
    #if defined(MIGRATION_FS_EXTRA_PRIME) \
     || defined(MIGRATION_FS_WIPE_RETRACT) \
     || defined(MIGRATION_FS_FAN_SPEED) \
     || defined(MIGRATION_FS_FAN_TIME) \
     || defined(MIGRATION_ZRAISE) \
     || defined(TOOLCHANGE_MIGRATION_DO_PARK)
      REMEMBER(tmp_mig_settings, toolchange_settings);
      #ifdef MIGRATION_FS_EXTRA_PRIME
        toolchange_settings.extra_prime = MIGRATION_FS_EXTRA_PRIME;
      #endif
      #ifdef MIGRATION_FS_WIPE_RETRACT
        toolchange_settings.wipe_retract = MIGRATION_FS_WIPE_RETRACT;
      #endif
      #ifdef MIGRATION_FS_FAN_SPEED
        toolchange_settings.fan_speed = MIGRATION_FS_FAN_SPEED;
      #endif
      #ifdef MIGRATION_FS_FAN_TIME
        toolchange_settings.fan_time = MIGRATION_FS_FAN_TIME;
      #endif
      #ifdef MIGRATION_ZRAISE
        toolchange_settings.z_raise = MIGRATION_ZRAISE;
      #endif
      #ifdef TOOLCHANGE_MIGRATION_DO_PARK
        toolchange_settings.enable_park = ENABLED(TOOLCHANGE_MIGRATION_DO_PARK);
      #endif
    #endif

    // Perform the tool change
    tool_change(migration_extruder);

    // Retract if previously retracted
    #if ENABLED(FWRETRACT)
      if (fwretract.retracted[motion.extruder])
        motion.unscaled_e_move(-fwretract.settings.retract_length, fwretract.settings.retract_feedrate_mm_s);
    #endif

    // If resume_position is negative
    if (resume_current_e < 0) motion.unscaled_e_move(resume_current_e, MMM_TO_MMS(toolchange_settings.retract_speed));

    // If no available extruder
    if (EXTRUDERS < 2 || motion.extruder >= EXTRUDERS - 2 || motion.extruder == migration.last)
      migration.automode = false;

    migration.in_progress = false;

    motion.position.e = resume_current_e;

    planner.synchronize();
    motion.sync_plan_position_e();  // New extruder primed and ready

    DEBUG_ECHOLNPGM("Migration Complete");
    return true;
  }

#endif // TOOLCHANGE_MIGRATION_FEATURE

#endif // HAS_TOOLCHANGE
