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
 * fans.h - Fan class
 */

#include "../inc/MarlinConfig.h"

// Also used by the hotend auto fans, which don't need HAS_FAN
#if ENABLED(FAST_PWM_FAN)
  #define SET_FAST_PWM_FREQ(P) hal.set_pwm_frequency(pin_t(P), FAST_PWM_FAN_FREQUENCY)
#else
  #define SET_FAST_PWM_FREQ(P) NOOP
#endif

#if ANY(HAS_FAN, USE_CONTROLLER_FAN)
  // Init fans according to whether they're native PWM or Software PWM
  #ifdef BOARD_OPENDRAIN_MOSFETS
    #define _INIT_SOFT_FAN(P) OUT_WRITE_OD(P, ENABLED(FAN_INVERTING) ? LOW : HIGH)
  #else
    #define _INIT_SOFT_FAN(P) OUT_WRITE(P, ENABLED(FAN_INVERTING) ? LOW : HIGH)
  #endif
  #if ENABLED(FAN_SOFT_PWM)
    #define _INIT_FAN_PIN(P) _INIT_SOFT_FAN(P)
  #else
    #define _INIT_FAN_PIN(P) do{ if (PWM_PIN(P)) SET_PWM(P); else _INIT_SOFT_FAN(P); }while(0)
  #endif
  #define INIT_FAN_PIN(P) do{ _INIT_FAN_PIN(P); SET_FAST_PWM_FREQ(P); }while(0)
#endif

#if HAS_FAN

  #define PWM_MASK TERN0(SOFT_PWM_DITHER, _BV(SOFT_PWM_SCALE) - 1)

  #if ENABLED(FAN_SOFT_PWM)

    #define _SOFT_PWM(N) do{ \
      soft_pwm_count &= PWM_MASK; \
      soft_pwm_count += (soft_pwm_amount >> 1); \
      write(N, soft_pwm_count > PWM_MASK ? HIGH : LOW); \
    }while(0)

    #define _SLOW_PWM(N) do{                  \
      soft_pwm_count = soft_pwm_amount >> 1;  \
      write(N, soft_pwm_count > 0 ? HIGH : LOW); \
    }while(0)

  #endif

  #define FANS_LOOP(I) for (uint8_t I = 0; I < FAN_COUNT; ++I)

  class Fan;
  extern Fan fans[FAN_COUNT];

  class Fan {
  public:
    #if FAN_KICKSTART_TIME
      MTimeout24 kick_timer;          // Placed first to avoid ARM alignment padding
      bool kicking = false;           // The last output was the kickstart power
      #if ENABLED(FAN_KICKSTART_LINEAR)
        uint8_t prev_fan_speed = 0;
      #endif
    #endif

    uint8_t index;

    Fan(const uint8_t fi) : index(fi) {}

    void init() {
      // Not a REPEAT / TERN_ : the pin of a disabled fan (-1) can't be passed to INIT_FAN_PIN, even unused
      #if HAS_FAN0
        if (index == 0) INIT_FAN_PIN(PART_COOLING_FAN0_PIN);
      #endif
      #if HAS_FAN1
        if (index == 1) INIT_FAN_PIN(PART_COOLING_FAN1_PIN);
      #endif
      #if HAS_FAN2
        if (index == 2) INIT_FAN_PIN(PART_COOLING_FAN2_PIN);
      #endif
      #if HAS_FAN3
        if (index == 3) INIT_FAN_PIN(PART_COOLING_FAN3_PIN);
      #endif
      #if HAS_FAN4
        if (index == 4) INIT_FAN_PIN(PART_COOLING_FAN4_PIN);
      #endif
      #if HAS_FAN5
        if (index == 5) INIT_FAN_PIN(PART_COOLING_FAN5_PIN);
      #endif
      #if HAS_FAN6
        if (index == 6) INIT_FAN_PIN(PART_COOLING_FAN6_PIN);
      #endif
      #if HAS_FAN7
        if (index == 7) INIT_FAN_PIN(PART_COOLING_FAN7_PIN);
      #endif
      #if HAS_FAN8
        if (index == 8) INIT_FAN_PIN(PART_COOLING_FAN8_PIN);
      #endif
      #if HAS_FAN9
        if (index == 9) INIT_FAN_PIN(PART_COOLING_FAN9_PIN);
      #endif
      #if HAS_FAN10
        if (index == 10) INIT_FAN_PIN(PART_COOLING_FAN10_PIN);
      #endif
      #if HAS_FAN11
        if (index == 11) INIT_FAN_PIN(PART_COOLING_FAN11_PIN);
      #endif
    }
    static void init_pins();

    static constexpr uint8_t pwmToPercent(const uint8_t spd) { return ui8_to_percent(spd); }

    #if ENABLED(FAN_SOFT_PWM)
      uint8_t soft_pwm_amount, soft_pwm_count;
      void soft_pwm_on() {
        #define _CASE(N) if (index == N) _SOFT_PWM(N);
        REPEAT(FAN_COUNT, _CASE)
        #undef _CASE
      }
      void slow_soft_pwm() {
        #define _CASE(N) if (index == N) _SLOW_PWM(N);
        REPEAT(FAN_COUNT, _CASE)
        #undef _CASE
      }
      void soft_pwm_off(const uint8_t count) {
        #define _CASE(N) if (index == N) if (soft_pwm_count <= count) write(LOW);
        REPEAT(FAN_COUNT, _CASE)
        #undef _CASE
      }
    #endif

    uint8_t speed;
    uint8_t speed_pct() { return pwmToPercent(speed); }

    #if ENABLED(REPORT_FAN_CHANGE)
      void report_speed(const uint8_t fan_index);
    #endif

    #if ANY(PROBING_FANS_OFF, ADVANCED_PAUSE_FANS_PAUSE)
      uint8_t pause_speed;
      static bool paused;
      static void all_pause(const bool p=true);
      static void all_resume();
      static void power_off() { paused = false; FANS_LOOP(i) fans[i].pause_speed = 0; }
      void pause(const bool p);
    #endif

    #if ENABLED(AUTO_POWER_FANS)
      static bool is_power_needed() {
        FANS_LOOP(f) if (fans[f].speed) return true;
        return false;
      }
    #endif

    #if FAN_KICKSTART_TIME
      // Return the kickstart-adjusted PWM value without mutating speed.
      uint8_t kick_out(const millis_t &ms, const uint8_t target) {
        if (target > FAN_OFF_PWM) {
          const bool first_kick = !kick_timer.enabled() && TERN1(FAN_KICKSTART_LINEAR, target > prev_fan_speed);
          if (first_kick)
            kick_timer.start(TERN(FAN_KICKSTART_LINEAR, millis_t(FAN_KICKSTART_TIME) * (target - prev_fan_speed) / 255, FAN_KICKSTART_TIME), ms);
          if (first_kick || kick_timer.pending(ms)) {
            kicking = true;
            return FAN_KICKSTART_POWER;
          }
        }
        else
          kick_timer.cancel();
        kicking = false;
        #if ENABLED(FAN_KICKSTART_LINEAR)
          kick_timer.cancel();          // Allow another kick when the speed increases
          prev_fan_speed = target;
        #endif
        return pwm(target);
      }
    #else
      uint8_t kick_out(const millis_t&, const uint8_t target) { return pwm(target); }
    #endif

    #if ENABLED(EXTRA_FAN_SPEED)
      struct { uint8_t saved, speed; } extra;
      void set_temp_speed(const uint16_t command_or_speed);
    #endif

    #if DISABLED(LASER_SYNCHRONOUS_M106_M107)
      #define HAS_TAIL_FAN_SPEED 1
      uint8_t tail_speed = 13;
    #endif

    #if ENABLED(FAN_MULTIPLIER)
      static bool locked;             // M106 L / U : Ignore speed changes from M106 / M107
      static float multiplier;        // M106 R : Scale the output of all part cooling fans
      int16_t locked_speed = -1;      // Speed requested by M106 / M107 while locked, or -1
      static void request_speed(uint8_t f, const uint16_t spd);
      static void job_started() { FANS_LOOP(f) fans[f].locked_speed = -1; }
      static void job_ended();
      static void set_multiplier(const float m) {
        multiplier = constrain(m, 0.1f, 10.0f);
        sync_speeds<bool(ENABLED(HAS_TAIL_FAN_SPEED))>();
      }
      static uint8_t multiplied(const uint8_t spd) {
        return spd ? uint8_t(constrain(spd * multiplier, 1, 255)) : 0; // Keep a running fan running
      }
    #else
      static constexpr uint8_t multiplied(const uint8_t spd) { return spd; }
    #endif

    #if ENABLED(ADAPTIVE_FAN_SLOWING)
      uint8_t speed_scaler = 128;
      uint8_t scaled_speed(const uint8_t fs) const { return (fs * uint16_t(speed_scaler)) >> 7; }
    #else
      static constexpr uint8_t scaled_speed(const uint8_t fs) { return fs; }
    #endif
    uint8_t scaled_speed() const { return scaled_speed(speed); }
    uint8_t speed_pct_scaled() const { return ui8_to_percent(scaled_speed()); }

    static uint8_t pwm(const uint8_t target) {
      #if FAN_MIN_PWM != 0 || FAN_MAX_PWM != 255
        return target ? map(target, 1, 255, FAN_MIN_PWM, FAN_MAX_PWM) : FAN_OFF_PWM;
      #else
        return target ?: FAN_OFF_PWM;
      #endif
    }

    template<bool use_tail_speed>
    void sync(const millis_t &ms, const pin_t pin) {
      const uint8_t target = multiplied(TERN(HAS_TAIL_FAN_SPEED, use_tail_speed ? tail_speed : speed, speed));
      const uint8_t out = kick_out(ms, target);
      #if ENABLED(FAN_SOFT_PWM)
        UNUSED(pin);
        soft_pwm_amount = out;
      #else
        hal.set_pwm_duty(pin, out);
      #endif
    }

    template<bool use_tail_speed = false>
    static void sync_speeds() {
      const millis_t ms = millis();
      #if HAS_FAN0
        fans[0].sync<use_tail_speed>(ms, pin_t(PART_COOLING_FAN0_PIN));
      #endif
      #if HAS_FAN1
        fans[1].sync<use_tail_speed>(ms, pin_t(PART_COOLING_FAN1_PIN));
      #endif
      #if HAS_FAN2
        fans[2].sync<use_tail_speed>(ms, pin_t(PART_COOLING_FAN2_PIN));
      #endif
      #if HAS_FAN3
        fans[3].sync<use_tail_speed>(ms, pin_t(PART_COOLING_FAN3_PIN));
      #endif
      #if HAS_FAN4
        fans[4].sync<use_tail_speed>(ms, pin_t(PART_COOLING_FAN4_PIN));
      #endif
      #if HAS_FAN5
        fans[5].sync<use_tail_speed>(ms, pin_t(PART_COOLING_FAN5_PIN));
      #endif
      #if HAS_FAN6
        fans[6].sync<use_tail_speed>(ms, pin_t(PART_COOLING_FAN6_PIN));
      #endif
      #if HAS_FAN7
        fans[7].sync<use_tail_speed>(ms, pin_t(PART_COOLING_FAN7_PIN));
      #endif
      #if HAS_FAN8
        fans[8].sync<use_tail_speed>(ms, pin_t(PART_COOLING_FAN8_PIN));
      #endif
      #if HAS_FAN9
        fans[9].sync<use_tail_speed>(ms, pin_t(PART_COOLING_FAN9_PIN));
      #endif
      #if HAS_FAN10
        fans[10].sync<use_tail_speed>(ms, pin_t(PART_COOLING_FAN10_PIN));
      #endif
      #if HAS_FAN11
        fans[11].sync<use_tail_speed>(ms, pin_t(PART_COOLING_FAN11_PIN));
      #endif
    }
    static void sync_speeds(uint8_t (&fanspeed)[FAN_COUNT]) {
      FANS_LOOP(f) fans[f].speed = fanspeed[f];
      sync_speeds();
    }

    #if ENABLED(LASER_SYNCHRONOUS_M106_M107)
      // Switch every fan output off now. With a laser on a fan header this stops the beam
      // without waiting for a queued M107 or for the next temperature ISR.
      static void laser_off() {
        FANS_LOOP(f) fans[f].speed = 0;
        sync_speeds();
        #if ENABLED(FAN_SOFT_PWM)
          FANS_LOOP(f) fans[f].write(LOW); // The ISR may be stopped (kill), so don't wait for it
        #endif
      }
    #endif

    static void write(const uint8_t fi, const uint8_t state) {
      #if HAS_FAN0
        if (fi == 0) WRITE(PART_COOLING_FAN0_PIN, (state) ^ ENABLED(FAN_INVERTING));
      #endif
      #if HAS_FAN1
        if (fi == 1) WRITE(PART_COOLING_FAN1_PIN, (state) ^ ENABLED(FAN_INVERTING));
      #endif
      #if HAS_FAN2
        if (fi == 2) WRITE(PART_COOLING_FAN2_PIN, (state) ^ ENABLED(FAN_INVERTING));
      #endif
      #if HAS_FAN3
        if (fi == 3) WRITE(PART_COOLING_FAN3_PIN, (state) ^ ENABLED(FAN_INVERTING));
      #endif
      #if HAS_FAN4
        if (fi == 4) WRITE(PART_COOLING_FAN4_PIN, (state) ^ ENABLED(FAN_INVERTING));
      #endif
      #if HAS_FAN5
        if (fi == 5) WRITE(PART_COOLING_FAN5_PIN, (state) ^ ENABLED(FAN_INVERTING));
      #endif
      #if HAS_FAN6
        if (fi == 6) WRITE(PART_COOLING_FAN6_PIN, (state) ^ ENABLED(FAN_INVERTING));
      #endif
      #if HAS_FAN7
        if (fi == 7) WRITE(PART_COOLING_FAN7_PIN, (state) ^ ENABLED(FAN_INVERTING));
      #endif
      #if HAS_FAN8
        if (fi == 8) WRITE(PART_COOLING_FAN8_PIN, (state) ^ ENABLED(FAN_INVERTING));
      #endif
      #if HAS_FAN9
        if (fi == 9) WRITE(PART_COOLING_FAN9_PIN, (state) ^ ENABLED(FAN_INVERTING));
      #endif
      #if HAS_FAN10
        if (fi == 10) WRITE(PART_COOLING_FAN10_PIN, (state) ^ ENABLED(FAN_INVERTING));
      #endif
      #if HAS_FAN11
        if (fi == 11) WRITE(PART_COOLING_FAN11_PIN, (state) ^ ENABLED(FAN_INVERTING));
      #endif
    }
    void write(const uint8_t state) { write(index, state); }
  };

#endif // HAS_FAN
