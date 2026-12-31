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
 * feature/spindle_laser.cpp
 */

#include "../inc/MarlinConfig.h"

#if HAS_CUTTER

#include "spindle_laser.h"

#if ENABLED(SPINDLE_SERVO)
  #include "../module/servo.h"
#endif

#if ENABLED(I2C_AMMETER)
  #include "ammeter.h"
#endif

#if ALL(HAS_MARLINUI_MENU, LASER_FEATURE) && LASER_SAFETY_TIMEOUT_MS > 0
  #include "../gcode/gcode.h"
#endif

#if ENABLED(LASER_DOOR_INTERLOCK)
  #include "../MarlinCore.h"
  #include "../lcd/marlinui.h"
  #include "../module/motion.h"
  #include "../module/endstops.h"
  #if HAS_MEDIA
    #include "../sd/cardreader.h"
  #endif
  #ifdef ACTION_ON_CANCEL
    #include "host_actions.h"
  #endif
  #include "../module/printcounter.h"
#endif

SpindleLaser cutter;
bool SpindleLaser::enable_state;                                      // Virtual enable state, controls enable pin if present and or apply power if > 0
uint8_t SpindleLaser::power,                                          // Actual power output 0-255 ocr or "0 = off" > 0 = "on"
        SpindleLaser::last_power_applied; // = 0                      // Basic power state tracking

#if HAS_SPINDLE_ACCELERATION
  uint32_t SpindleLaser::acceleration_spindle_deg_per_s2;             // (°/s/s) Spindle acceleration. Initialized by settings.load
#endif

#if ENABLED(LASER_FEATURE)
  cutter_test_pulse_t SpindleLaser::testPulse = 50;                   // (ms) Test fire pulse default duration
  uint8_t SpindleLaser::last_block_power; // = 0                      // Track power changes for dynamic inline power
  bool SpindleLaser::travel_move; // = false                          // Planning a G0, which gets no power in standard mode
  feedRate_t SpindleLaser::feedrate_mm_m = 1500,
             SpindleLaser::last_feedrate_mm_m; // = 0                 // (mm/min) Track feedrate changes for dynamic power
#endif

bool SpindleLaser::isReadyForUI = false;                              // Ready to apply power setting from the UI to OCR
CutterMode SpindleLaser::cutter_mode = TERN(LASER_INLINE_ALWAYS, CUTTER_MODE_CONTINUOUS, CUTTER_MODE_STANDARD); // Standard mode, unless moves always fire

#if ENABLED(LASER_RASTER)
  uint8_t SpindleLaser::raster_rows[LASER_RASTER_ROWS][LASER_RASTER_MAX_PIXELS];
  uint8_t SpindleLaser::raster_next, // = 0
          SpindleLaser::raster_power, // = 0
          SpindleLaser::raster_chars, // = 0
          SpindleLaser::raster_pixels; // = 0
  bool SpindleLaser::raster_forward = true;
  float SpindleLaser::raster_mm_per_pixel = LASER_RASTER_MM_PER_PIXEL;
#endif

#if ENABLED(LASER_PULSED)
  bool SpindleLaser::pulsed; // = false
  float SpindleLaser::pulses_per_mm; // = 0
  uint32_t SpindleLaser::pulse_us; // = 0
  float SpindleLaser::pulse_phase = 1.0f;
#endif

constexpr cutter_cpower_t SpindleLaser::power_floor;
cutter_power_t SpindleLaser::menuPower = 0,                           // Power value via LCD menu in PWM, PERCENT, or RPM based on configured format set by CUTTER_POWER_UNIT.
               SpindleLaser::unitPower = 0;                           // Unit power is in PWM, PERCENT, or RPM based on CUTTER_POWER_UNIT.

cutter_frequency_t SpindleLaser::frequency;                           // PWM frequency setting; range: 2K - 50K

#define SPINDLE_LASER_PWM_OFF TERN(SPINDLE_LASER_PWM_INVERT, 255, 0)

#if ENABLED(LASER_DOOR_INTERLOCK)
  #define LASER_DOOR_DEBOUNCE_TICKS uint8_t(TEMP_TIMER_FREQUENCY / 20) // 50ms, only for closing

  volatile bool SpindleLaser::door_locked = true,   // Locked until the door is seen to be closed
                SpindleLaser::door_opened, // = false
                SpindleLaser::door_request; // = false
  volatile uint8_t SpindleLaser::door_timer = LASER_DOOR_DEBOUNCE_TICKS;
  bool SpindleLaser::door_ready, // = false
       SpindleLaser::door_stopped, // = false
       SpindleLaser::door_drop_moves; // = false
#endif

/**
 * Init the cutter to a safe OFF state
 */
void SpindleLaser::init() {
  #if ENABLED(SPINDLE_SERVO)
    servo[SPINDLE_SERVO_NR].move(SPINDLE_SERVO_MIN);
  #elif PIN_EXISTS(SPINDLE_LASER_ENA)
    OUT_WRITE(SPINDLE_LASER_ENA_PIN, !SPINDLE_LASER_ACTIVE_STATE);    // Init spindle to off
  #endif
  #if ENABLED(SPINDLE_CHANGE_DIR)
    OUT_WRITE(SPINDLE_DIR_PIN, SPINDLE_INVERT_DIR);                   // Init rotation to clockwise (M3)
  #endif
  #if ENABLED(HAL_CAN_SET_PWM_FREQ) && SPINDLE_LASER_FREQUENCY
    frequency = SPINDLE_LASER_FREQUENCY;
    hal.set_pwm_frequency(pin_t(SPINDLE_LASER_PWM_PIN), SPINDLE_LASER_FREQUENCY);
  #endif
  #if ENABLED(SPINDLE_LASER_USE_PWM)
    SET_PWM(SPINDLE_LASER_PWM_PIN);
    hal.set_pwm_duty(pin_t(SPINDLE_LASER_PWM_PIN), SPINDLE_LASER_PWM_OFF); // Set to lowest speed
  #endif
  #if ENABLED(AIR_EVACUATION)
    OUT_WRITE(AIR_EVACUATION_PIN, !AIR_EVACUATION_ACTIVE);            // Init Vacuum/Blower OFF
  #endif
  #if ENABLED(AIR_ASSIST)
    OUT_WRITE(AIR_ASSIST_PIN, !AIR_ASSIST_ACTIVE);                    // Init Air Assist OFF
  #endif
  TERN_(I2C_AMMETER, ammeter.init());                                 // Init I2C Ammeter
  #if ENABLED(LASER_DOOR_INTERLOCK)
    SET_INPUT_PULLUP(LASER_DOOR_PIN);                                 // A broken wire reads as an open door
    door_ready = true;
  #endif
}

#if ENABLED(LASER_DOOR_INTERLOCK)

  // Turn the outputs off, leaving nothing that could turn them on again
  void SpindleLaser::door_off() {
    #if PIN_EXISTS(SPINDLE_LASER_ENA)
      WRITE(SPINDLE_LASER_ENA_PIN, !SPINDLE_LASER_ACTIVE_STATE);
    #endif
    #if ENABLED(SPINDLE_LASER_USE_PWM)
      hal.set_pwm_duty(pin_t(SPINDLE_LASER_PWM_PIN), SPINDLE_LASER_PWM_OFF);
    #endif
    enable_state = false;
    last_power_applied = 0;   // So apply_power() writes the outputs again
  }

  /**
   * Called by the temperature ISR, about every 1ms. An open door acts at once.
   * The outputs are held off for as long as they are locked, in case one
   * was being switched on when the door opened.
   */
  void SpindleLaser::door_isr() {
    if (!door_ready) return;  // The temperature ISR starts before init()
    if (READ(LASER_DOOR_PIN) != LASER_DOOR_CLOSED_STATE) {
      door_timer = LASER_DOOR_DEBOUNCE_TICKS;
      if (!door_locked) {
        door_locked = door_opened = true;
        if (enable_state || last_power_applied) door_request = true;
      }
    }
    else if (door_timer)
      --door_timer;

    if (door_locked) door_off();
  }

  void SpindleLaser::door_report() {
    if (door_timer) {
      SERIAL_ECHO_MSG("Laser door open");
      LCD_MESSAGE(MSG_LASER_DOOR_OPEN);
    }
    else {
      SERIAL_ECHO_MSG("Laser locked. Send M999");
      LCD_MESSAGE(MSG_LASER_LOCKED);
    }
  }

  // Forget all power settings, so only a new command can turn the laser on
  void SpindleLaser::door_disarm() {
    power = 0;
    last_block_power = 0;
    isReadyForUI = false;
    inline_power(0);
    set_inline_enabled(false);
    TERN_(ADVANCED_PAUSE_FEATURE, pause());   // Also forget the power saved for resume
    TERN_(LASER_PULSED, pulse_phase = 1.0f);
    if (cutter_mode != CUTTER_MODE_ERROR)
      cutter_mode = TERN(LASER_INLINE_ALWAYS, CUTTER_MODE_CONTINUOUS, CUTTER_MODE_STANDARD);
  }

  // Stop the job. Moves are then ignored until M999.
  void SpindleLaser::door_stop_job() {
    door_stopped = true;
    // Homing moves are harmless with the laser off. Stopping them would halt the machine.
    if (!TERN0(HAS_ENDSTOPS, endstops.homing())) {
      door_drop_moves = true;                 // Arcs and waiting moves add no more segments
      motion.quickstop_stepper();             // Drop the queued moves
    }
    #if HAS_DISPLAY
      ui.abort_print();                       // Stop an SD or host job
    #else
      #if HAS_MEDIA
        if (card.isStillPrinting()) card.abortFilePrintSoon();
      #endif
      #ifdef ACTION_ON_CANCEL
        hostui.cancel();
      #endif
      print_job_timer.stop();
    #endif
    marlin.stop();
    SERIAL_ERROR_MSG("Laser door open. Job stopped");
    LCD_ALERTMESSAGE(MSG_LASER_DOOR_OPEN);
  }

  // Dropped moves left the current position at their targets
  void SpindleLaser::door_command_done() {
    if (!door_drop_moves) return;
    door_drop_moves = false;
    motion.set_current_from_steppers_for_axis(ALL_AXES_ENUM);
    motion.sync_plan_position();
  }

  void SpindleLaser::door_task() {
    static bool busy; // = false
    if (busy) return; // Stopping the job calls idle()
    busy = true;

    if (door_opened || door_request) {
      const bool was_opened = door_opened,
                 in_use = door_request || planner.has_blocks_queued()
                       || marlin.printJobOngoing() || marlin.printingIsPaused();
      door_opened = door_request = false;
      door_disarm();
      if (in_use && marlin.isRunning())
        door_stop_job();
      else if (was_opened)
        door_report();
    }
    else if (door_locked && !door_timer && marlin.isRunning()) {
      CRITICAL_SECTION_START();
      if (!door_timer) door_locked = false;   // Unless the ISR just saw it open
      CRITICAL_SECTION_END();
      door_stopped = false;
    }

    busy = false;
  }

  #if ALL(HAS_MARLINUI_MENU, LASER_FEATURE)

    // Refuse a laser action from the LCD. The message only shows on the status screen, so also make a sound.
    void SpindleLaser::door_refuse() {
      door_report();
      ui.completion_feedback(false);
    }

    /**
     * Unlock from the LCD after the door stopped the job. Like M999, this
     * doesn't turn the laser on. door_task() releases the outputs.
     */
    void SpindleLaser::door_unlock() {
      if (door_timer || !door_stopped) return door_refuse();
      door_stopped = false;
      marlin.setState(MF_RUNNING);
      ui.reset_alert_level();
      ui.reset_status();
    }

  #endif

#endif // LASER_DOOR_INTERLOCK

#if ENABLED(SPINDLE_LASER_USE_PWM)
  /**
   * Set the cutter PWM directly to the given ocr value
   *
   * @param ocr Power value
   */
  void SpindleLaser::_set_ocr(const uint8_t ocr) {
    #if ENABLED(HAL_CAN_SET_PWM_FREQ) && SPINDLE_LASER_FREQUENCY
      hal.set_pwm_frequency(pin_t(SPINDLE_LASER_PWM_PIN), frequency);
    #endif
    #if HAS_SPINDLE_ACCELERATION
      const int16_t diff = ocr - last_power_applied;
      const uint8_t abs_diff = ABS(diff);
      uint8_t current_ocr = last_power_applied;
      // Duration between ocr increments. SPEED_POWER_MAX is in RPM.
      const millis_t duration = (float(SPEED_POWER_MAX) * (60000.f / 2550.f) / float(acceleration_spindle_deg_per_s2)) * abs_diff;
      MTimeout ocr_timer(duration);
      while (current_ocr != ocr) {
        ocr_timer.idle();
        current_ocr += diff > 0 ? 1 : -1;
        hal.set_pwm_duty(pin_t(SPINDLE_LASER_PWM_PIN), current_ocr ^ SPINDLE_LASER_PWM_OFF);
        ocr_timer.start_ms += duration; // Advance by a whole interval to avoid drift
      }
    #else
      hal.set_pwm_duty(pin_t(SPINDLE_LASER_PWM_PIN), ocr ^ SPINDLE_LASER_PWM_OFF);
    #endif
  }

  void SpindleLaser::set_ocr(const uint8_t ocr) {
    // This writes the enable pin active even for 0
    if (TERN0(LASER_DOOR_INTERLOCK, door_locked)) return ocr_off();
    #if PIN_EXISTS(SPINDLE_LASER_ENA)
      WRITE(SPINDLE_LASER_ENA_PIN,  SPINDLE_LASER_ACTIVE_STATE); // Cutter ON
    #endif
    _set_ocr(ocr);
  }

  void SpindleLaser::ocr_off() {
    _set_ocr(0);
    #if PIN_EXISTS(SPINDLE_LASER_ENA)
      WRITE(SPINDLE_LASER_ENA_PIN, !SPINDLE_LASER_ACTIVE_STATE); // Cutter OFF
    #endif
  }

  #if HAS_LASER_STEP_SYNC
    /**
     * Set the output for a raster pixel or a pulse. Called from the Stepper ISR,
     * up to once per pixel, so only the duty cycle is written.
     */
    void SpindleLaser::isr_set_power(uint8_t ocr) {
      if (!enabled() || TERN0(LASER_DOOR_INTERLOCK, door_locked)) ocr = 0; // Blocks may still run after the cutter is disabled or killed
      if (ocr == last_power_applied) return;
      hal.set_pwm_duty(pin_t(SPINDLE_LASER_PWM_PIN), ocr ^ SPINDLE_LASER_PWM_OFF);
      last_power_applied = ocr;
    }
  #endif
#endif // SPINDLE_LASER_USE_PWM

/**
 * Apply power for Laser or Spindle
 *
 * Apply cutter power value for PWM, Servo, and on/off pin.
 *
 * @param opwr Power value. Range 0 to MAX.
 */
void SpindleLaser::apply_power(const uint8_t opwr) {
  if (enabled() || opwr == 0) {                                   // 0 check allows us to disable where no ENA pin exists
    // Test the last power used to improve performance
    if (opwr == last_power_applied) return;
    // Handle PWM driven or just simple on/off
    #if ENABLED(SPINDLE_LASER_USE_PWM)
      if (CUTTER_UNIT_IS(RPM) && unitPower == 0)
        ocr_off();
      else if (ENABLED(CUTTER_POWER_RELATIVE) || enabled() || opwr == 0) {
        set_ocr(opwr);
        isReadyForUI = true;
      }
      else
        ocr_off();
    #elif ENABLED(SPINDLE_SERVO)
      servo[SPINDLE_SERVO_NR].move(opwr);
    #else
      WRITE(SPINDLE_LASER_ENA_PIN, (opwr && enabled()) ? SPINDLE_LASER_ACTIVE_STATE : !SPINDLE_LASER_ACTIVE_STATE);
      isReadyForUI = true;
    #endif
    last_power_applied = opwr;
  }
  else {
    #if PIN_EXISTS(SPINDLE_LASER_ENA)
      WRITE(SPINDLE_LASER_ENA_PIN, !SPINDLE_LASER_ACTIVE_STATE);
    #endif
    isReadyForUI = false; // Only used for UI display updates.
    TERN_(SPINDLE_LASER_USE_PWM, ocr_off());
  }
}

#if ALL(HAS_MARLINUI_MENU, LASER_FEATURE)

  void SpindleLaser::menu_set_enabled(const bool state) {
    #if ENABLED(LASER_DOOR_INTERLOCK)
      if (state && door_locked) return door_refuse();
    #endif
    set_enabled(state);
    if (state) {
      // The user asked for the laser. Restart the laser safety timeout so it isn't cut immediately.
      #if LASER_SAFETY_TIMEOUT_MS > 0
        gcode.reset_stepper_timeout();
      #endif
      if (!menuPower) menuPower = cpwr_to_upwr(SPEED_POWER_STARTUP);
      power = TERN(SPINDLE_LASER_USE_PWM, upower_to_ocr(menuPower), 255);
      apply_power(power);
    }
    else
      apply_power(0);
  }

  void SpindleLaser::test_fire_pulse() {
    #if ENABLED(LASER_DOOR_INTERLOCK)
      if (door_locked) return door_refuse();
    #endif
    BUZZ(30, 3000);
    cutter_mode = CUTTER_MODE_STANDARD; // Menu needs standard mode.
    menu_set_enabled(true);             // Laser On
    #if LASER_SAFETY_TIMEOUT_MS > 0
      // Keep the safety timeout from cutting a pulse longer than the timeout. The pulse is bounded by testPulse.
      for (const MTimeout pulse(testPulse); pulse.pending();) {
        gcode.reset_stepper_timeout();
        delay(_MIN(millis_t(testPulse), millis_t(LASER_SAFETY_TIMEOUT_MS) / 2));
      }
    #else
      delay(testPulse);                 // Delay for time set by user in pulse ms menu screen.
    #endif
    menu_set_enabled(false);            // Laser Off
  }

#endif // HAS_MARLINUI_MENU && LASER_FEATURE

#if ENABLED(SPINDLE_CHANGE_DIR)
  /**
   * Set the spindle direction and apply immediately
   * With SPINDLE_CHANGE_DIR_STOP a running spindle is stopped and allowed to spin down
   * (SPINDLE_LASER_POWERDOWN_DELAY) before the direction changes. The caller turns it back on.
   */
  void SpindleLaser::set_reverse(const bool reverse) {
    const bool dir_state = (reverse == SPINDLE_INVERT_DIR); // Forward (M3) HIGH when not inverted
    #if ENABLED(SPINDLE_CHANGE_DIR_STOP)
      if (enabled() && READ(SPINDLE_DIR_PIN) != dir_state) { disable(); power_delay(false); }
    #endif
    WRITE(SPINDLE_DIR_PIN, dir_state);
  }
#endif

#if ENABLED(AIR_EVACUATION)
  // Enable / disable Cutter Vacuum or Laser Blower motor
  void SpindleLaser::air_evac_enable()  { WRITE(AIR_EVACUATION_PIN,  AIR_EVACUATION_ACTIVE); } // Turn ON
  void SpindleLaser::air_evac_disable() { WRITE(AIR_EVACUATION_PIN, !AIR_EVACUATION_ACTIVE); } // Turn OFF
  void SpindleLaser::air_evac_toggle()  { TOGGLE(AIR_EVACUATION_PIN); } // Toggle state
#endif

#if ENABLED(AIR_ASSIST)
  // Enable / disable air assist
  void SpindleLaser::air_assist_enable()  { WRITE(AIR_ASSIST_PIN,  AIR_ASSIST_ACTIVE); } // Turn ON
  void SpindleLaser::air_assist_disable() { WRITE(AIR_ASSIST_PIN, !AIR_ASSIST_ACTIVE); } // Turn OFF
  void SpindleLaser::air_assist_toggle()  { TOGGLE(AIR_ASSIST_PIN); } // Toggle state
#endif

#if ALL(ADVANCED_PAUSE_FEATURE, LASER_FEATURE)

  static uint8_t laser_power_on_pause, laser_inline_power_on_pause;

  // Laser OFF at when the machine is Paused, before Parking
  void SpindleLaser::pause() {
    // The laser safety timeout can't do this since the move timer stays alive while paused.
    laser_power_on_pause = power;
    laser_inline_power_on_pause = planner.laser_inline.power;
    power = 0; // Always
    inline_power(0);
    apply_power(0);
  }

  // Laser ON at when the machine is Resumed, after Return from Park
  void SpindleLaser::resume() {
    power = laser_power_on_pause;
    planner.laser_inline.power = laser_inline_power_on_pause;
  }

#endif

#endif // HAS_CUTTER
