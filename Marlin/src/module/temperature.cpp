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
 * temperature.cpp - temperature control
 */

// Useful when debugging thermocouples
//#define IGNORE_THERMOCOUPLE_ERRORS

#include "../MarlinCore.h"
#include "../HAL/shared/Delay.h"
#include "../lcd/marlinui.h"
#include "../gcode/gcode.h"

#include "temperature.h"
#include "endstops.h"
#include "planner.h"
#include "printcounter.h"

#if ANY(HAS_COOLER, LASER_COOLANT_FLOW_METER)
  #include "../feature/cooler.h"
  #include "../feature/spindle_laser.h"
#endif

#if ENABLED(USE_CONTROLLER_FAN)
  #include "../feature/controllerfan.h"
#endif

#if ENABLED(TEMP_STAT_LEDS)
  #include "../feature/leds/tempstat.h"
#endif

#if ENABLED(EMERGENCY_PARSER)
  #include "motion.h"
#endif

#if ENABLED(DWIN_CREALITY_LCD)
  #include "../lcd/dwin/creality/dwin.h"
#elif ENABLED(SOVOL_SV06_RTS)
  #include "../lcd/sovol_rts/sovol_rts.h"
#elif ENABLED(CREALITY_RTS)
  #include "../lcd/rts/lcd_rts.h"
#endif

#if ENABLED(EXTENSIBLE_UI)
  #include "../lcd/extui/ui_api.h"
#endif

#if ENABLED(HOST_PROMPT_SUPPORT)
  #include "../feature/host_actions.h"
#endif

#if ENABLED(NOZZLE_PARK_FEATURE)
  #include "../libs/nozzle.h"
#endif

#if HAS_CUTTER
  #include "../feature/spindle_laser.h"
#endif

#ifndef TEMP_SENSOR_0
  #define TEMP_SENSOR_0 0
#endif
#ifndef TEMP_SENSOR_1
  #define TEMP_SENSOR_1 0
#endif
#ifndef TEMP_SENSOR_2
  #define TEMP_SENSOR_2 0
#endif
#ifndef TEMP_SENSOR_3
  #define TEMP_SENSOR_3 0
#endif
#ifndef TEMP_SENSOR_4
  #define TEMP_SENSOR_4 0
#endif
#ifndef TEMP_SENSOR_5
  #define TEMP_SENSOR_5 0
#endif
#ifndef TEMP_SENSOR_6
  #define TEMP_SENSOR_6 0
#endif
#ifndef TEMP_SENSOR_7
  #define TEMP_SENSOR_7 0
#endif
#ifndef TEMP_SENSOR_BED
  #define TEMP_SENSOR_BED 0
#endif
#ifndef TEMP_SENSOR_BOARD
  #define TEMP_SENSOR_BOARD 0
#endif
#ifndef TEMP_SENSOR_CHAMBER
  #define TEMP_SENSOR_CHAMBER 0
#endif
#ifndef TEMP_SENSOR_COOLER
  #define TEMP_SENSOR_COOLER 0
#endif
#ifndef TEMP_SENSOR_PROBE
  #define TEMP_SENSOR_PROBE 0
#endif
#ifndef TEMP_SENSOR_REDUNDANT
  #define TEMP_SENSOR_REDUNDANT 0
#endif
#ifndef TEMP_SENSOR_SOC
  #define TEMP_SENSOR_SOC 0
#endif

// MAX TC related macros
#define TEMP_SENSOR_IS_MAX(n, M) (ENABLED(TEMP_SENSOR_##n##_IS_MAX##M) || (ENABLED(TEMP_SENSOR_REDUNDANT_IS_MAX##M) && REDUNDANT_TEMP_MATCH(SOURCE, E##n)))

// LIB_MAX6675 can be added to the build_flags in platformio.ini to use a user-defined library
// If LIB_MAX6675 is not on the build_flags then raw SPI reads will be used.
#if HAS_MAX6675 && USE_LIB_MAX6675
  #include <max6675.h>
  #define HAS_MAX6675_LIBRARY 1
#endif

// LIB_MAX31855 can be added to the build_flags in platformio.ini to use a user-defined library.
// If LIB_MAX31855 is not on the build_flags then raw SPI reads will be used.
#if HAS_MAX31855 && USE_ADAFRUIT_MAX31855
  #include <Adafruit_MAX31855.h>
  #define HAS_MAX31855_LIBRARY 1
  typedef Adafruit_MAX31855 MAX31855;
#endif

#if HAS_MAX31865
  #if USE_ADAFRUIT_MAX31865
    #include <Adafruit_MAX31865.h>
    typedef Adafruit_MAX31865 MAX31865;
  #else
    #include "../libs/MAX31865.h"
  #endif
#endif

#if HAS_MAX6675_LIBRARY || HAS_MAX31855_LIBRARY || HAS_MAX31865
  #define HAS_MAXTC_LIBRARIES 1
#endif

// If we have a MAX TC with SCK and MISO pins defined, it's either on a separate/dedicated Hardware
// SPI bus, or some pins for Software SPI. Alternate Hardware SPI buses are not supported yet, so
// your SPI options are:
//
//  1. Only CS pin(s) defined:                  Hardware SPI on the default bus (usually the SD card SPI).
//  2. CS, MISO, and SCK pins defined:          Software SPI on a separate bus, as defined by MISO, SCK.
//  3. CS, MISO, and SCK pins w/ FORCE_HW_SPI:  Hardware SPI on the default bus, ignoring MISO, SCK.
//
#if DISABLED(TEMP_SENSOR_FORCE_HW_SPI)
  #if TEMP_SENSOR_IS_ANY_MAX_TC(0) && TEMP_SENSOR_0_HAS_SPI_PINS
    #define TEMP_SENSOR_0_USES_SW_SPI 1
  #endif
  #if TEMP_SENSOR_IS_ANY_MAX_TC(1) && TEMP_SENSOR_1_HAS_SPI_PINS
    #define TEMP_SENSOR_1_USES_SW_SPI 1
  #endif
  #if TEMP_SENSOR_IS_ANY_MAX_TC(2) && TEMP_SENSOR_2_HAS_SPI_PINS
    #define TEMP_SENSOR_2_USES_SW_SPI 1
  #endif
  #if TEMP_SENSOR_IS_ANY_MAX_TC(BED) && TEMP_SENSOR_BED_HAS_SPI_PINS
    #define TEMP_SENSOR_BED_USES_SW_SPI 1
  #endif
#endif

#if (TEMP_SENSOR_0_USES_SW_SPI || TEMP_SENSOR_1_USES_SW_SPI || TEMP_SENSOR_2_USES_SW_SPI || TEMP_SENSOR_BED_USES_SW_SPI) && !HAS_MAXTC_LIBRARIES
  #include "../libs/private_spi.h"
  #define HAS_MAXTC_SW_SPI 1

  // Define pins for SPI-based sensors
  #if TEMP_SENSOR_0_USES_SW_SPI
    #define SW_SPI_SCK_PIN    TEMP_0_SCK_PIN
    #define SW_SPI_MISO_PIN   TEMP_0_MISO_PIN
    #if PIN_EXISTS(TEMP_0_MOSI)
      #define SW_SPI_MOSI_PIN TEMP_0_MOSI_PIN
    #endif
  #elif TEMP_SENSOR_1_USES_SW_SPI
    #define SW_SPI_SCK_PIN    TEMP_1_SCK_PIN
    #define SW_SPI_MISO_PIN   TEMP_1_MISO_PIN
    #if PIN_EXISTS(TEMP_1_MOSI)
      #define SW_SPI_MOSI_PIN TEMP_1_MOSI_PIN
    #endif
  #elif TEMP_SENSOR_2_USES_SW_SPI
    #define SW_SPI_SCK_PIN    TEMP_2_SCK_PIN
    #define SW_SPI_MISO_PIN   TEMP_2_MISO_PIN
    #if PIN_EXISTS(TEMP_2_MOSI)
      #define SW_SPI_MOSI_PIN TEMP_2_MOSI_PIN
    #endif
  #elif TEMP_SENSOR_BED_USES_SW_SPI
    #define SW_SPI_SCK_PIN    TEMP_BED_SCK_PIN
    #define SW_SPI_MISO_PIN   TEMP_BED_MISO_PIN
    #if PIN_EXISTS(TEMP_BED_MOSI)
      #define SW_SPI_MOSI_PIN TEMP_BED_MOSI_PIN
    #endif
  #endif
  #ifndef SW_SPI_MOSI_PIN
    #define SW_SPI_MOSI_PIN   SD_MOSI_PIN
  #endif
#endif

#if ENABLED(MPCTEMP)
  #include "probe.h"
#endif

#if ANY(MPCTEMP, PID_EXTRUSION_SCALING)
  #include "stepper.h"
#endif


#define TEMP_SENSOR_IS_ADS(n, M) (ENABLED(TEMP_SENSOR_##n##_IS_ADS##M) || (ENABLED(TEMP_SENSOR_REDUNDANT_IS_ADS##M) && REDUNDANT_TEMP_MATCH(SOURCE, E##n)))

#if HAS_ADS1118
  #include "../libs/adc/adc_ads1118.h"
#endif

#if HAS_ADS1115
  #include "../libs/adc/adc_ads1115.h"
#endif

#if ENABLED(FILAMENT_WIDTH_SENSOR)
  #include "../feature/filwidth.h"
#endif

#if HAS_POWER_MONITOR
  #include "../feature/power_monitor.h"
#endif

#if ENABLED(EMERGENCY_PARSER)
  #include "../feature/e_parser.h"
#endif

#if ENABLED(PRINTER_EVENT_LEDS)
  #include "../feature/leds/printer_event_leds.h"
#endif

#if ENABLED(JOYSTICK)
  #include "../feature/joystick.h"
#endif

#if HAS_BEEPER
  #include "../libs/buzzer.h"
#endif

#if HAS_SERVOS
  #include "servo.h"
#endif

#if ANY(TEMP_SENSOR_0_IS_THERMISTOR, TEMP_SENSOR_1_IS_THERMISTOR, TEMP_SENSOR_2_IS_THERMISTOR, TEMP_SENSOR_3_IS_THERMISTOR, \
        TEMP_SENSOR_4_IS_THERMISTOR, TEMP_SENSOR_5_IS_THERMISTOR, TEMP_SENSOR_6_IS_THERMISTOR, TEMP_SENSOR_7_IS_THERMISTOR )
  #define HAS_HOTEND_THERMISTOR 1
#endif

#if HAS_HOTEND_THERMISTOR
  #define NEXT_TEMPTABLE(N) ,TEMPTABLE_##N
  #define NEXT_TEMPTABLE_LEN(N) ,TEMPTABLE_##N##_LEN
  static const temp_entry_t* heater_ttbl_map[HOTENDS] = ARRAY_BY_HOTENDS(TEMPTABLE_0 REPEAT_S(1, HOTENDS, NEXT_TEMPTABLE));
  static constexpr uint8_t heater_ttbllen_map[HOTENDS] = ARRAY_BY_HOTENDS(TEMPTABLE_0_LEN REPEAT_S(1, HOTENDS, NEXT_TEMPTABLE_LEN));
#endif

#if HAS_BED_ZONES && TEMP_SENSOR_BED_IS_THERMISTOR
  // Per-zone thermistor dispatch table. Zone 0 always uses TEMPTABLE_BED.
  // Zones 1+ use their BED_ZONE_SENSOR_TYPE_n table (defaults to TEMPTABLE_BED if unset).
  static const temp_entry_t* zone_ttbl_map[BED_ZONES_COUNT] = {
    TEMPTABLE_BED
    #if BED_ZONES_COUNT > 1
      , TEMPTABLE_BED_ZONE1
    #endif
    #if BED_ZONES_COUNT > 2
      , TEMPTABLE_BED_ZONE2
    #endif
    #if BED_ZONES_COUNT > 3
      , TEMPTABLE_BED_ZONE3
    #endif
    #if BED_ZONES_COUNT > 4
      , TEMPTABLE_BED_ZONE4
    #endif
    #if BED_ZONES_COUNT > 5
      , TEMPTABLE_BED_ZONE5
    #endif
    #if BED_ZONES_COUNT > 6
      , TEMPTABLE_BED_ZONE6
    #endif
    #if BED_ZONES_COUNT > 7
      , TEMPTABLE_BED_ZONE7
    #endif
    #if BED_ZONES_COUNT > 8
      , TEMPTABLE_BED_ZONE8
    #endif
    #if BED_ZONES_COUNT > 9
      , TEMPTABLE_BED_ZONE9
    #endif
    #if BED_ZONES_COUNT > 10
      , TEMPTABLE_BED_ZONE10
    #endif
    #if BED_ZONES_COUNT > 11
      , TEMPTABLE_BED_ZONE11
    #endif
    #if BED_ZONES_COUNT > 12
      , TEMPTABLE_BED_ZONE12
    #endif
    #if BED_ZONES_COUNT > 13
      , TEMPTABLE_BED_ZONE13
    #endif
    #if BED_ZONES_COUNT > 14
      , TEMPTABLE_BED_ZONE14
    #endif
    #if BED_ZONES_COUNT > 15
      , TEMPTABLE_BED_ZONE15
    #endif
  };
  static constexpr uint8_t zone_ttbllen_map[BED_ZONES_COUNT] = {
    TEMPTABLE_BED_LEN
    #if BED_ZONES_COUNT > 1
      , TEMPTABLE_BED_ZONE1_LEN
    #endif
    #if BED_ZONES_COUNT > 2
      , TEMPTABLE_BED_ZONE2_LEN
    #endif
    #if BED_ZONES_COUNT > 3
      , TEMPTABLE_BED_ZONE3_LEN
    #endif
    #if BED_ZONES_COUNT > 4
      , TEMPTABLE_BED_ZONE4_LEN
    #endif
    #if BED_ZONES_COUNT > 5
      , TEMPTABLE_BED_ZONE5_LEN
    #endif
    #if BED_ZONES_COUNT > 6
      , TEMPTABLE_BED_ZONE6_LEN
    #endif
    #if BED_ZONES_COUNT > 7
      , TEMPTABLE_BED_ZONE7_LEN
    #endif
    #if BED_ZONES_COUNT > 8
      , TEMPTABLE_BED_ZONE8_LEN
    #endif
    #if BED_ZONES_COUNT > 9
      , TEMPTABLE_BED_ZONE9_LEN
    #endif
    #if BED_ZONES_COUNT > 10
      , TEMPTABLE_BED_ZONE10_LEN
    #endif
    #if BED_ZONES_COUNT > 11
      , TEMPTABLE_BED_ZONE11_LEN
    #endif
    #if BED_ZONES_COUNT > 12
      , TEMPTABLE_BED_ZONE12_LEN
    #endif
    #if BED_ZONES_COUNT > 13
      , TEMPTABLE_BED_ZONE13_LEN
    #endif
    #if BED_ZONES_COUNT > 14
      , TEMPTABLE_BED_ZONE14_LEN
    #endif
    #if BED_ZONES_COUNT > 15
      , TEMPTABLE_BED_ZONE15_LEN
    #endif
  };
#endif // HAS_BED_ZONES && TEMP_SENSOR_BED_IS_THERMISTOR

Temperature thermalManager;

PGMSTR(str_t_thermal_runaway, STR_T_THERMAL_RUNAWAY);
PGMSTR(str_t_heating_failed, STR_T_HEATING_FAILED);

//
// Initialize MAX TC objects/SPI
//
#if HAS_MAX_TC

  #if HAS_MAXTC_SW_SPI
    // Initialize SoftSPI for non-lib Software SPI; Libraries take care of it themselves.
    template<uint8_t MisoPin, uint8_t MosiPin, uint8_t SckPin>
      SoftSPI<MisoPin, MosiPin, SckPin> SPIclass<MisoPin, MosiPin, SckPin>::softSPI;
    SPIclass<SW_SPI_MISO_PIN, SW_SPI_MOSI_PIN, SW_SPI_SCK_PIN> max_tc_spi;

  #endif

  #define MAXTC_INIT(n, M) \
      MAX##M max##M##_##n = MAX##M( \
        TEMP_##n##_CS_PIN \
        OPTARG(_MAX31865_##n##_SW, TEMP_##n##_MOSI_PIN) \
        OPTARG(TEMP_SENSOR_##n##_USES_SW_SPI, TEMP_##n##_MISO_PIN, TEMP_##n##_SCK_PIN) \
        OPTARG(LARGE_PINMAP, HIGH) \
      )

  #if HAS_MAX6675_LIBRARY
    #if TEMP_SENSOR_IS_MAX(0, 6675)
      MAXTC_INIT(0, 6675);
    #endif
    #if TEMP_SENSOR_IS_MAX(1, 6675)
      MAXTC_INIT(1, 6675);
    #endif
    #if TEMP_SENSOR_IS_MAX(2, 6675)
      MAXTC_INIT(2, 6675);
    #endif
  #endif

  #if HAS_MAX31855_LIBRARY
    #if TEMP_SENSOR_IS_MAX(0, 31855)
      MAXTC_INIT(0, 31855);
    #endif
    #if TEMP_SENSOR_IS_MAX(1, 31855)
      MAXTC_INIT(1, 31855);
    #endif
    #if TEMP_SENSOR_IS_MAX(2, 31855)
      MAXTC_INIT(2, 31855);
    #endif
  #endif

  // MAX31865 always uses a library, unlike '55 & 6675
  #if HAS_MAX31865
    #define _MAX31865_0_SW TEMP_SENSOR_0_USES_SW_SPI
    #define _MAX31865_1_SW TEMP_SENSOR_1_USES_SW_SPI
    #define _MAX31865_2_SW TEMP_SENSOR_2_USES_SW_SPI
    #define _MAX31865_BED_SW TEMP_SENSOR_BED_USES_SW_SPI

    #if TEMP_SENSOR_IS_MAX(0, 31865)
      MAXTC_INIT(0, 31865);
    #endif
    #if TEMP_SENSOR_IS_MAX(1, 31865)
      MAXTC_INIT(1, 31865);
    #endif
    #if TEMP_SENSOR_IS_MAX(2, 31865)
      MAXTC_INIT(2, 31865);
    #endif
    #if TEMP_SENSOR_IS_MAX(BED, 31865)
      MAXTC_INIT(BED, 31865);
    #endif

    #undef _MAX31865_0_SW
    #undef _MAX31865_1_SW
    #undef _MAX31865_2_SW
    #undef _MAX31865_BED_SW
  #endif

  #undef MAXTC_INIT

#endif

/**
 * public:
 */

#if ENABLED(TEMP_TUNING_MAINTAIN_FAN)
  bool Temperature::adaptive_fan_slowing = true;
#endif

#if HAS_HOTEND
  hotend_info_t Temperature::temp_hotend[HOTENDS];
  constexpr celsius_t Temperature::hotend_maxtemp[HOTENDS];

  #if ENABLED(MPCTEMP)
    bool MPC::e_paused; // = false
    int32_t MPC::e_position; // = 0
  #endif

  // Sanity-check max readable temperatures
  #define CHECK_MAXTEMP_(N,M,S) static_assert( \
    S >= 998 || M <= _MAX(TT_NAME(S)[0].celsius, TT_NAME(S)[COUNT(TT_NAME(S)) - 1].celsius) - (HOTEND_OVERSHOOT), \
    "HEATER_" STRINGIFY(N) "_MAXTEMP (" STRINGIFY(M) ") is too high for thermistor_" STRINGIFY(S) ".h with HOTEND_OVERSHOOT=" STRINGIFY(HOTEND_OVERSHOOT) ".");
  // This solution requires TEMP_SENSOR_* for all HOTENDS to be defined or compile fails
  #define CHECK_MAXTEMP(N) TERN(TEMP_SENSOR_##N##_IS_THERMISTOR, CHECK_MAXTEMP_, CODE_0)(N, HEATER_##N##_MAXTEMP, TEMP_SENSOR_##N)
  REPEAT(HOTENDS, CHECK_MAXTEMP)

  #if HAS_PREHEAT
    #define CHECK_PREHEAT__(N,P,T,M) static_assert(T <= (M) - (HOTEND_OVERSHOOT), "PREHEAT_" STRINGIFY(P) "_TEMP_HOTEND (" STRINGIFY(T) ") must be less than HEATER_" STRINGIFY(N) "_MAXTEMP (" STRINGIFY(M) ") - " STRINGIFY(HOTEND_OVERSHOOT) ".");
    #define CHECK_PREHEAT_(N,P) CHECK_PREHEAT__(N, P, PREHEAT_##P##_TEMP_HOTEND, HEATER_##N##_MAXTEMP)
    #define CHECK_PREHEAT(P) REPEAT2(HOTENDS, CHECK_PREHEAT_, P)
    #if PREHEAT_COUNT >= 1
      CHECK_PREHEAT(1)
    #endif
    #if PREHEAT_COUNT >= 2
      CHECK_PREHEAT(2)
    #endif
    #if PREHEAT_COUNT >= 3
      CHECK_PREHEAT(3)
    #endif
    #if PREHEAT_COUNT >= 4
      CHECK_PREHEAT(4)
    #endif
    #if PREHEAT_COUNT >= 5
      CHECK_PREHEAT(5)
    #endif
    #if PREHEAT_COUNT >= 6
      CHECK_PREHEAT(6)
    #endif
    #if PREHEAT_COUNT >= 7
      CHECK_PREHEAT(7)
    #endif
    #if PREHEAT_COUNT >= 8
      CHECK_PREHEAT(8)
    #endif
    #if PREHEAT_COUNT >= 9
      CHECK_PREHEAT(9)
    #endif
    #if PREHEAT_COUNT >= 10
      CHECK_PREHEAT(10)
    #endif
  #endif // HAS_PREHEAT

#endif // HAS_HOTEND

#if ENABLED(AUTOTEMP)
  autotemp_t Temperature::autotemp;   // Initialized by settings.load
#endif

#if HAS_TEMP_REDUNDANT
  redundant_info_t Temperature::temp_redundant;
#endif

#if ANY(AUTO_POWER_E_FANS, HAS_FANCHECK)
  uint8_t Temperature::autofan_speed[HOTENDS] = ARRAY_N_1(HOTENDS, FAN_OFF_PWM);
#endif

#if ENABLED(AUTO_POWER_CHAMBER_FAN)
  uint8_t Temperature::chamberfan_speed = FAN_OFF_PWM;
#endif

#if ENABLED(AUTO_POWER_COOLER_FAN)
  uint8_t Temperature::coolerfan_speed = FAN_OFF_PWM;
#endif

// HAS_FAN does not include CONTROLLER_FAN
#if HAS_FAN
  /**
   * Set the print fan speed for a target extruder
   */
  void Temperature::set_fan_speed(uint8_t fan, uint16_t speed) {

    NOMORE(speed, 255U);

    #if ENABLED(SINGLENOZZLE_STANDBY_FAN)
      if (fan != motion.extruder) {
        if (fan < EXTRUDERS) singlenozzle_fan_speed[fan] = speed;
        return;
      }
    #endif

    TERN_(SINGLENOZZLE, if (fan < EXTRUDERS) fan = 0); // Always fan 0 for SINGLENOZZLE E fan

    if (fan >= FAN_COUNT) return;

    // Power up the PSU (with PSU_POWERUP_DELAY) before the fan gets power
    TERN_(AUTO_POWER_FANS, if (speed) powerManager.power_on());

    fans[fan].speed = speed;

    #if NUM_REDUNDANT_FANS
      if (fan == 0) {
        for (uint8_t f = REDUNDANT_PART_COOLING_FAN; f < REDUNDANT_PART_COOLING_FAN + NUM_REDUNDANT_FANS; ++f)
          fans[f].speed = speed;
      }
    #endif

    TERN_(REPORT_FAN_CHANGE, report_fan_speed(fan));
  }

  #if ENABLED(EXTRA_FAN_SPEED)
    /**
     * Handle the M106 P<fan> T<speed> command:
     *  T1       = Restore fan speed saved on the last T2
     *  T2       = Save the fan speed, then set to the last T<3-255> value
     *  T<3-255> = Set the "extra fan speed"
     */
    void Temperature::set_temp_fan_speed(const uint8_t fan, const uint16_t command_or_speed) {
      fans[fan].set_temp_speed(command_or_speed);
      switch (command_or_speed) {
        case 1: set_fan_speed(fan, fans[fan].extra.saved); break;
        case 2: set_fan_speed(fan, fans[fan].extra.speed); break;
        default: break;
      }
    }

  #endif

  #if ENABLED(REPORT_FAN_CHANGE)
    /**
     * Report print fan speed for a target extruder
     */
    void Temperature::report_fan_speed(const uint8_t fan) {
      if (fan >= FAN_COUNT) return;
      fans[fan].report_speed(fan);
    }
  #endif

#endif // HAS_FAN

#if WATCH_HOTENDS
  hotend_watch_t Temperature::watch_hotend[HOTENDS]; // = { { 0 } }
#endif
#if HEATER_IDLE_HANDLER
  Temperature::heater_idle_t Temperature::heater_idle[NR_HEATER_IDLE]; // = { { 0 } }
#endif

#if HAS_HEATED_BED
  #if HAS_BED_ZONES
    bed_info_t Temperature::temp_bed[BED_ZONES_COUNT]; // = { 0 }
    uint16_t   Temperature::bed_zone_mask = (1U << BED_ZONES_COUNT) - 1U; // all zones active
  #else
    bed_info_t Temperature::temp_bed; // = { 0 }
  #endif
  // Init min and max temp with extreme values to prevent false errors during startup
  temp_raw_range_t Temperature::temp_sensor_range_bed = { TEMP_SENSOR_BED_RAW_LO_TEMP, TEMP_SENSOR_BED_RAW_HI_TEMP };
  #if WATCH_BED
    #if HAS_BED_ZONES
      bed_watch_t Temperature::watch_bed_zone[BED_ZONES_COUNT];
    #else
      bed_watch_t Temperature::watch_bed; // = { 0 }
    #endif
  #endif
#endif

#if HAS_TEMP_CHAMBER
  chamber_info_t Temperature::temp_chamber; // = { 0 }
  #if HAS_HEATED_CHAMBER
    MTimeout24 cool_check_timer;
    celsius_float_t old_temp = 9999;
    temp_raw_range_t Temperature::temp_sensor_range_chamber = { TEMP_SENSOR_CHAMBER_RAW_LO_TEMP, TEMP_SENSOR_CHAMBER_RAW_HI_TEMP };
    #if WATCH_CHAMBER
      chamber_watch_t Temperature::watch_chamber; // = { 0 }
    #endif
  #endif
#endif

#if HAS_TEMP_COOLER
  cooler_info_t Temperature::temp_cooler; // = { 0 }
  #if HAS_COOLER
    bool flag_cooler_state;
    //bool flag_cooler_excess = false;
    celsius_float_t previous_temp = 9999;
    temp_raw_range_t Temperature::temp_sensor_range_cooler = { TEMP_SENSOR_COOLER_RAW_LO_TEMP, TEMP_SENSOR_COOLER_RAW_HI_TEMP };
    #if WATCH_COOLER
      cooler_watch_t Temperature::watch_cooler; // = { 0 }
    #endif
  #endif
#endif

#if HAS_TEMP_PROBE
  probe_info_t Temperature::temp_probe; // = { 0 }
#endif

#if HAS_TEMP_BOARD
  board_info_t Temperature::temp_board; // = { 0 }
  #if ENABLED(THERMAL_PROTECTION_BOARD)
    temp_raw_range_t Temperature::temp_sensor_range_board = { TEMP_SENSOR_BOARD_RAW_LO_TEMP, TEMP_SENSOR_BOARD_RAW_HI_TEMP };
  #endif
#endif

#if HAS_TEMP_SOC
  soc_info_t Temperature::temp_soc; // = { 0 }
  raw_adc_t Temperature::maxtemp_raw_SOC = TEMP_SENSOR_SOC_RAW_HI_TEMP;
#endif

#if ALL(HAS_MARLINUI_MENU, PREVENT_COLD_EXTRUSION) && E_MANUAL > 0
  bool Temperature::allow_cold_extrude_override = false;
#else
  constexpr bool Temperature::allow_cold_extrude_override;
#endif

#if ENABLED(PREVENT_COLD_EXTRUSION)
  bool Temperature::allow_cold_extrude = false;
  celsius_t Temperature::extrude_min_temp = EXTRUDE_MINTEMP;
#else
  constexpr bool Temperature::allow_cold_extrude;
  constexpr celsius_t Temperature::extrude_min_temp;
#endif

#if HAS_ADC_BUTTONS
  uint32_t Temperature::current_ADCKey_raw = HAL_ADC_RANGE;
  uint16_t Temperature::ADCKey_count = 0;
  volatile bool Temperature::ADCKey_seen; // = false
#endif

#if ENABLED(PID_EXTRUSION_SCALING)
  int16_t Temperature::lpq_len; // Initialized in settings.cpp
#endif

/**
 * private:
 */

volatile bool Temperature::raw_temps_ready = false;

#define TEMPDIR(N) ((TEMP_SENSOR_##N##_RAW_LO_TEMP) < (TEMP_SENSOR_##N##_RAW_HI_TEMP) ? 1 : -1)
#define TP_CMP(S,A,B) (TEMPDIR(S) < 0 ? ((A)<(B)) : ((A)>(B)))

#if HAS_HOTEND
  // Init mintemp and maxtemp with extreme values to prevent false errors during startup
  constexpr temp_range_t sensor_heater_0 { TEMP_SENSOR_0_RAW_LO_TEMP, TEMP_SENSOR_0_RAW_HI_TEMP, 0, 16383 },
                         sensor_heater_1 { TEMP_SENSOR_1_RAW_LO_TEMP, TEMP_SENSOR_1_RAW_HI_TEMP, 0, 16383 },
                         sensor_heater_2 { TEMP_SENSOR_2_RAW_LO_TEMP, TEMP_SENSOR_2_RAW_HI_TEMP, 0, 16383 },
                         sensor_heater_3 { TEMP_SENSOR_3_RAW_LO_TEMP, TEMP_SENSOR_3_RAW_HI_TEMP, 0, 16383 },
                         sensor_heater_4 { TEMP_SENSOR_4_RAW_LO_TEMP, TEMP_SENSOR_4_RAW_HI_TEMP, 0, 16383 },
                         sensor_heater_5 { TEMP_SENSOR_5_RAW_LO_TEMP, TEMP_SENSOR_5_RAW_HI_TEMP, 0, 16383 },
                         sensor_heater_6 { TEMP_SENSOR_6_RAW_LO_TEMP, TEMP_SENSOR_6_RAW_HI_TEMP, 0, 16383 },
                         sensor_heater_7 { TEMP_SENSOR_7_RAW_LO_TEMP, TEMP_SENSOR_7_RAW_HI_TEMP, 0, 16383 };

  temp_range_t Temperature::temp_range[HOTENDS] = ARRAY_BY_HOTENDS(sensor_heater_0, sensor_heater_1, sensor_heater_2, sensor_heater_3, sensor_heater_4, sensor_heater_5, sensor_heater_6, sensor_heater_7);
#endif

#if MAX_CONSECUTIVE_LOW_TEMPERATURE_ERROR_ALLOWED > 1
  #define MULTI_MAX_CONSECUTIVE_LOW_TEMP_ERR 1
  uint8_t Temperature::consecutive_low_temperature_error[HOTENDS]; // = { 0 }
#endif

#if PREHEAT_TIME_HOTEND_MS > 0
  MTimeout24 Temperature::preheat_timer_hotend[HOTENDS]; // Disabled
#endif
#if HAS_HEATED_BED && PREHEAT_TIME_BED_MS > 0
  MTimeout24 Temperature::preheat_timer_bed; // Disabled
#endif

#if HAS_FAN_LOGIC
  constexpr millis_t Temperature::fan_update_interval_ms;
  millis_t Temperature::fan_update_ms = 0;
#endif

#if ENABLED(SINGLENOZZLE_STANDBY_TEMP)
  celsius_t Temperature::singlenozzle_temp[EXTRUDERS];
#endif
#if ENABLED(SINGLENOZZLE_STANDBY_FAN)
  uint8_t Temperature::singlenozzle_fan_speed[EXTRUDERS];
#endif

#if ENABLED(PROBING_HEATERS_OFF)
  bool Temperature::paused_for_probing;
#endif

/**
 * public:
 * Class and Instance Methods
 */

#if HAS_ADS1115

  /**
   * Read the ADS1115 and stop if it has failed.
   * Must be called from every loop that uses its temperatures.
   */
  void Temperature::update_ads1115() {
    ads1115.update();
    // The range checks can't be relied on here. Readings are stale and MINTEMP waits for preheat.
    // Check before the readings are used, or a reading never taken (0) trips MAXTEMP instead.
    if (ads1115.faulted()) {
      #if TEMP_SENSOR_0_IS_ADS1115
        MINTEMP_ERROR(H_E0, degHotend(0));
      #elif TEMP_SENSOR_1_IS_ADS1115
        MINTEMP_ERROR(H_E1, degHotend(1));
      #elif TEMP_SENSOR_2_IS_ADS1115
        MINTEMP_ERROR(H_E2, degHotend(2));
      #elif TEMP_SENSOR_BED_IS_ADS1115
        MINTEMP_ERROR(H_BED, degBed());
      #else
        MINTEMP_ERROR(H_CHAMBER, degChamber());
      #endif
    }
  }

#endif // HAS_ADS1115

#if ANY(HAS_PID_HEATING, MPC_AUTOTUNE)

  /**
   * Run the minimal required activities during a tuning loop.
   * TODO: Allow tuning routines to call marlin.idle() for more complete keepalive.
   */
  bool Temperature::tuning_idle(const millis_t &ms) {

    // Run HAL idle tasks
    hal.idletask();

    TERN_(HAS_ADS1115, update_ads1115());

    const bool temp_ready = updateTemperaturesIfReady();

    #if HAS_FAN_LOGIC
      if (temp_ready) manage_extruder_fans(ms);
    #else
      UNUSED(ms);
    #endif

    // Run Controller Fan check (normally handled by manage_inactivity)
    TERN_(USE_CONTROLLER_FAN, controllerFan.update());

    // Update the temperature status LEDs (normally handled by manage_inactivity)
    TERN_(TEMP_STAT_LEDS, handle_status_leds());

    // Run UI update
    #if ANY(SOVOL_SV06_RTS, CREALITY_RTS)
      RTS_Update();
    #else
      ui.update();
    #endif

    // Update beeper queue
    TERN_(HAS_BEEPER, buzzer.tick());

    return temp_ready;
  }

#endif

void Temperature::factory_reset() {
  //
  // Hotend PID
  //
  #if ENABLED(PIDTEMP)
    #if ENABLED(PID_PARAMS_PER_HOTEND)
      constexpr float defKP[] = DEFAULT_KP_LIST, defKI[] = DEFAULT_KI_LIST, defKD[] = DEFAULT_KD_LIST;
      static_assert(WITHIN(COUNT(defKP), 1, HOTENDS), "DEFAULT_KP_LIST must have between 1 and HOTENDS items.");
      static_assert(WITHIN(COUNT(defKI), 1, HOTENDS), "DEFAULT_KI_LIST must have between 1 and HOTENDS items.");
      static_assert(WITHIN(COUNT(defKD), 1, HOTENDS), "DEFAULT_KD_LIST must have between 1 and HOTENDS items.");
      #if ENABLED(PID_EXTRUSION_SCALING)
        constexpr float defKC[] = DEFAULT_KC_LIST;
        static_assert(WITHIN(COUNT(defKC), 1, HOTENDS), "DEFAULT_KC_LIST must have between 1 and HOTENDS items.");
      #endif
      #if ENABLED(PID_FAN_SCALING)
        constexpr float defKF[] = DEFAULT_KF_LIST;
        static_assert(WITHIN(COUNT(defKF), 1, HOTENDS), "DEFAULT_KF_LIST must have between 1 and HOTENDS items.");
      #endif
      #define PID_DEFAULT(N,E) def##N[E]
    #else
      #define PID_DEFAULT(N,E) DEFAULT_##N
    #endif
    HOTEND_LOOP() {
      temp_hotend[e].pid.set(
        PID_DEFAULT(KP, ALIM(e, defKP)),
        PID_DEFAULT(KI, ALIM(e, defKI)),
        PID_DEFAULT(KD, ALIM(e, defKD))
      );
      TERN_(PID_EXTRUSION_SCALING, temp_hotend[e].pid.set_Kc(PID_DEFAULT(KC, ALIM(e, defKC))));
      TERN_(PID_FAN_SCALING, temp_hotend[e].pid.set_Kf(PID_DEFAULT(KF, ALIM(e, defKF))));
    }
  #endif // PIDTEMP

  //
  // PID Extrusion Scaling
  //
  TERN_(PID_EXTRUSION_SCALING, lpq_len = 20); // Default last-position-queue size

  //
  // Heated Bed PID
  //
  #if ENABLED(PIDTEMPBED)
    #if HAS_BED_ZONES
      #ifdef BED_ZONE_PID_VALUES
      {
        static constexpr raw_pid_t _zone_pid[BED_ZONES_COUNT] = BED_ZONE_PID_VALUES;
        for (uint8_t z = 0; z < BED_ZONES_COUNT; z++)
          temp_bed[z].pid.set(_zone_pid[z]);
      }
      #else
        for (uint8_t z = 0; z < BED_ZONES_COUNT; z++)
          temp_bed[z].pid.set(DEFAULT_BED_KP, DEFAULT_BED_KI, DEFAULT_BED_KD);
      #endif
    #else
      temp_bed.pid.set(DEFAULT_BED_KP, DEFAULT_BED_KI, DEFAULT_BED_KD);
    #endif
  #endif

  //
  // BED_ZONES active mask
  //
  #if HAS_BED_ZONES
    #if defined(BED_ZONE_MASK_COUNT) && BED_ZONE_MASK_COUNT > 0
    {
      static constexpr uint16_t _presets[] = BED_ZONE_MASKS;
      bed_zone_mask = _presets[0] & ((1U << BED_ZONES_COUNT) - 1U);
    }
    #else
      bed_zone_mask = (1U << BED_ZONES_COUNT) - 1U; // all zones
    #endif
  #endif

  //
  // Heated Chamber PID
  //
  #if ENABLED(PIDTEMPCHAMBER)
    temp_chamber.pid.set(DEFAULT_CHAMBER_KP, DEFAULT_CHAMBER_KI, DEFAULT_CHAMBER_KD);
  #endif

  // User-Defined Thermistors
  TERN_(HAS_USER_THERMISTORS, reset_user_thermistors());

} // factory_reset

#if HAS_PID_HEATING

  inline void say_default_() { SERIAL_ECHOPGM("#define DEFAULT_"); }

  /**
   * PID Autotuning (M303)
   *
   * Alternately heat and cool the nozzle, observing its behavior to
   * determine the best PID values to achieve a stable temperature.
   * Needs sufficient heater power to make some overshoot at target
   * temperature to succeed.
   */
  void Temperature::PID_autotune(const celsius_t target, const heater_id_t heater_id, const int8_t ncycles, const bool set_result/*=false*/, const uint8_t bed_zone/*=0*/) {
    if (ncycles < 3) return;

    celsius_float_t current_temp = 0.0;
    int cycles = 0;
    bool heating = true;

    millis_t next_temp_ms, t1, t2;
    next_temp_ms = t1 = t2 = millis();
    long t_high = 0, t_low = 0;

    raw_pid_t tune_pid = { 0, 0, 0 };
    celsius_float_t maxT = 0, minT = 10000;

    const bool isbed = TERN0(PIDTEMPBED,     heater_id == H_BED),
           ischamber = TERN0(PIDTEMPCHAMBER, heater_id == H_CHAMBER);

    // BED TEST ; BED VALUE ; HOTEND VALUE
    #define T_BH(T,B,H) TERN(PIDTEMPBED, ((T) ? (B) : (H)), (H))
    // CHAMBER TEST ; CHAMBER VALUE ; T_BH(...)
    #define T_CBH(T,C,BH) TERN(PIDTEMPCHAMBER, ((T) ? (C) : (BH)), (BH))
    // CHAMBER VALUE ; BED VALUE ; HOTEND VALUE
    #if ENABLED(PIDTEMP)
      #define PER_CBH(C,B,H) T_CBH(ischamber, C, T_BH(isbed, B, H))
    #elif ENABLED(PIDTEMPBED)
      #define PER_CBH(C,B,H) T_CBH(ischamber, C, B)
    #else
      #define PER_CBH(C,B,H) (C)
    #endif

    // Set a field value in the pertinent Temp Monitor
    #define SET_CBH(F,V) PER_CBH(temp_chamber.F = V, temp_bed.F = V, temp_hotend[heater_id].F = V)
    // When BED_ZONES is enabled, temp_bed is an array; redirect to the tuned zone
    #if HAS_BED_ZONES && ENABLED(PIDTEMPBED)
      #undef SET_CBH
      #define SET_CBH(F,V) PER_CBH(temp_chamber.F = V, temp_bed[bed_zone].F = V, temp_hotend[heater_id].F = V)
    #endif
    #define ONHEATINGSTART() PER_CBH(printerEventLEDs.onChamberHeatingStart(), printerEventLEDs.onBedHeatingStart(), printerEventLEDs.onHotendHeatingStart())
    #define ONHEATING(S,C,T) PER_CBH(printerEventLEDs.onChamberHeating(S,C,T), printerEventLEDs.onBedHeating(S,C,T), printerEventLEDs.onHotendHeating(S,C,T))

    #define WATCH_PID DISABLED(NO_WATCH_PID_TUNING) && (ALL(WATCH_CHAMBER, PIDTEMPCHAMBER) || ALL(WATCH_BED, PIDTEMPBED) || ALL(WATCH_HOTENDS, PIDTEMP))
    #if WATCH_PID
      // HOTEND TEST ; HOTEND VALUE
      #define W_H(T,H) TERN(THERMAL_PROTECTION_HOTENDS, ((T) ? (H) : 0), 0)
      // BED TEST ; BED VALUE ; W_H(...)
      #define W_BH(T,B,WH) TERN(THERMAL_PROTECTION_BED, T_BH(T,B,WH), (WH))
      // CHAMBER TEST ; CHAMBER VALUE ; W_BH(...)
      #define W_CBH(T,C,BH) TERN(THERMAL_PROTECTION_CHAMBER, T_CBH(T,C,BH), (BH))
      // CHAMBER VALUE ; BED VALUE ; HOTEND VALUE
      #define PER_WATCH_CBH(C,B,H) W_CBH(ischamber, C, W_BH(isbed, B, W_H(!isbed && !ischamber, H)))

      const uint16_t watch_temp_period = PER_WATCH_CBH(WATCH_CHAMBER_TEMP_PERIOD, WATCH_BED_TEMP_PERIOD, WATCH_TEMP_PERIOD);
      const uint8_t watch_temp_increase = PER_WATCH_CBH(WATCH_CHAMBER_TEMP_INCREASE, WATCH_BED_TEMP_INCREASE, WATCH_TEMP_INCREASE);
      const celsius_float_t watch_hysteresis = PER_WATCH_CBH(TEMP_CHAMBER_HYSTERESIS, TEMP_BED_HYSTERESIS, TEMP_HYSTERESIS),
                            watch_temp_target = celsius_float_t(target - (watch_temp_increase + watch_hysteresis + 1));
      millis_t temp_change_ms = next_temp_ms + SEC_TO_MS(watch_temp_period);
      celsius_float_t next_watch_temp = 0.0;
      bool heated = false;
    #endif

    TERN_(HAS_FAN_LOGIC, fan_update_ms = next_temp_ms + fan_update_interval_ms);

    TERN_(EXTENSIBLE_UI, ExtUI::onPIDTuning(PER_CBH(ExtUI::pidresult_t::PID_CHAMBER_STARTED, ExtUI::pidresult_t::PID_BED_STARTED, ExtUI::pidresult_t::PID_STARTED)));

    if (target > PER_CBH(CHAMBER_MAX_TARGET, BED_MAX_TARGET, hotend_max_target(heater_id))) {
      SERIAL_ECHOPGM(STR_PID_AUTOTUNE); SERIAL_ECHOLNPGM(STR_PID_TEMP_TOO_HIGH);
      TERN_(EXTENSIBLE_UI, ExtUI::onPIDTuning(ExtUI::pidresult_t::PID_TEMP_TOO_HIGH));
      TERN_(HOST_PROMPT_SUPPORT, hostui.notify(GET_TEXT_F(MSG_PID_TEMP_TOO_HIGH)));
      return;
    }

    SERIAL_ECHOPGM(STR_PID_AUTOTUNE); SERIAL_ECHOLNPGM(STR_PID_AUTOTUNE_START);

    disable_all_heaters();
    TERN_(AUTO_POWER_CONTROL, powerManager.power_on());

    long bias = PER_CBH(MAX_CHAMBER_POWER, MAX_BED_POWER, PID_MAX) >> 1, d = bias;
    SET_CBH(soft_pwm_amount, bias);

    #if ENABLED(PRINTER_EVENT_LEDS)
      const celsius_float_t start_temp = PER_CBH(degChamber(), TERN(HAS_BED_ZONES, degBedZone(bed_zone), degBed()), degHotend(heater_id));
      const LED1Color_t oldcolor = ONHEATINGSTART();
    #endif

    TERN_(TEMP_TUNING_MAINTAIN_FAN, adaptive_fan_slowing = false);

    LCD_MESSAGE(MSG_HEATING);

    // PID Tuning loop
    for (marlin.heatup_start(); marlin.is_heating(); ) { // Can be interrupted with M108

      const millis_t ms = millis();

      // Run minimal necessary machine tasks
      const bool temp_ready = tuning_idle(ms);

      // If a new sample has arrived process things
      if (temp_ready) {

        // Get the current temperature and constrain it
        current_temp = PER_CBH(degChamber(), TERN(HAS_BED_ZONES, degBedZone(bed_zone), degBed()), degHotend(heater_id));
        NOLESS(maxT, current_temp);
        NOMORE(minT, current_temp);

        #if ENABLED(PRINTER_EVENT_LEDS)
          ONHEATING(start_temp, current_temp, target);
        #endif

        // Logic for dynamic delay: fast response for hotends (3s), slower for beds/chambers (5s)
        const millis_t relay_delay = (isbed || ischamber) ? 5000UL : 3000UL;

        if (heating && current_temp > target && ELAPSED(ms, t2, relay_delay)) {
          heating = false;
          SET_CBH(soft_pwm_amount, (bias - d) >> 1);
          t1 = ms;
          t_high = t1 - t2;
          maxT = target;
        }

        if (!heating && current_temp < target && ELAPSED(ms, t1, relay_delay)) {
          heating = true;
          t2 = ms;
          t_low = t2 - t1;
          if (cycles > 0) {
            const long max_pow = PER_CBH(MAX_CHAMBER_POWER, MAX_BED_POWER, PID_MAX);

            const float delta_t = t_high - t_low, total_t = t_high + t_low;
            if (total_t) bias += LROUND(float(d) * delta_t / total_t);
            LIMIT(bias, 20, max_pow - 20);
            d = (bias > max_pow >> 1) ? max_pow - 1 - bias : bias;

            SERIAL_ECHOLNPGM(STR_BIAS, bias, STR_D_COLON, d, STR_T_MIN, minT, STR_T_MAX, maxT);
            if (cycles > 2) {
              const float diff = maxT - minT;
              if (diff > 0.001f) { // Division-by-zero guard
                const float Ku = (4.0f * d) / (float(M_PI) * diff * 0.5f),
                            Tu = total_t * 0.001f,
                            pf = (ischamber || isbed) ? 0.2f : 0.6f,
                            df = (ischamber || isbed) ? 1.0f / 3.0f : 1.0f / 8.0f;

                tune_pid.p = Ku * pf;
                tune_pid.i = tune_pid.p * 2.0f / Tu;
                tune_pid.d = tune_pid.p * Tu * df;

                SERIAL_ECHOLNPGM(STR_KU, Ku, STR_TU, Tu);
                if (ischamber || isbed)
                  SERIAL_ECHOLNPGM(" No overshoot");
                else
                  SERIAL_ECHOLNPGM(STR_CLASSIC_PID);
                SERIAL_ECHOLNPGM(STR_KP, tune_pid.p, STR_KI, tune_pid.i, STR_KD, tune_pid.d);
              }
            }
          }
          SET_CBH(soft_pwm_amount, (bias + d) >> 1);
          TERN_(HAS_STATUS_MESSAGE, ui.status_printf(0, F(S_FMT " %i/%i"), GET_TEXT(MSG_PID_CYCLE), cycles, ncycles));
          cycles++;
          minT = target;
        }
      }

      // Did the temperature overshoot very far?
      #ifndef MAX_OVERSHOOT_PID_AUTOTUNE
        #define MAX_OVERSHOOT_PID_AUTOTUNE 30
      #endif
      if (current_temp > target + MAX_OVERSHOOT_PID_AUTOTUNE) {
        SERIAL_ECHOPGM(STR_PID_AUTOTUNE); SERIAL_ECHOLNPGM(STR_PID_TEMP_TOO_HIGH);
        TERN_(EXTENSIBLE_UI, ExtUI::onPIDTuning(ExtUI::pidresult_t::PID_TEMP_TOO_HIGH));
        TERN_(HOST_PROMPT_SUPPORT, hostui.notify(GET_TEXT_F(MSG_PID_TEMP_TOO_HIGH)));
        break;
      }

      // Report heater states every 2 seconds
      if (ELAPSED(ms, next_temp_ms)) {
        #if HAS_TEMP_SENSOR
          print_heater_states(heater_id < 0 ? motion.extruder : static_cast<int8_t>(heater_id));
          SERIAL_EOL();
        #endif
        next_temp_ms = ms + 2000UL;

        // Make sure heating is actually working
        #if WATCH_PID
          if (PER_CBH(ENABLED(WATCH_CHAMBER), ENABLED(WATCH_BED), ENABLED(WATCH_HOTENDS))) {
            if (!heated) {                                            // If not yet reached target...
              if (current_temp > next_watch_temp) {                   // Over the watch temp?
                next_watch_temp = current_temp + watch_temp_increase; // - set the next temp to watch for
                temp_change_ms = ms + SEC_TO_MS(watch_temp_period);   // - move the expiration timer up
                if (current_temp > watch_temp_target) heated = true;  // - Flag if target temperature reached
              }
              else if (ELAPSED(ms, temp_change_ms)) {                 // Watch timer expired
                TERN_(SOVOL_SV06_RTS, rts.gotoPageBeep(ID_KillHeat_L, ID_KillHeat_D));
                TERN_(CREALITY_RTS, RTS_Error(heater_id == H_BED ? Error_10 : Error_07));
                _TEMP_ERROR(heater_id, FPSTR(str_t_heating_failed), MSG_ERR_HEATING_FAILED, current_temp);
              }
            }
            else if (current_temp < target - (MAX_OVERSHOOT_PID_AUTOTUNE)) { // Heated, then temperature fell too far?
              TERN_(SOVOL_SV06_RTS, rts.gotoPageBeep(ID_KillRunaway_L, ID_KillRunaway_D));
              TERN_(CREALITY_RTS, RTS_Error(heater_id == H_BED ? Error_10 : Error_07));
              _TEMP_ERROR(heater_id, FPSTR(str_t_thermal_runaway), MSG_ERR_THERMAL_RUNAWAY, current_temp);
            }
          }
        #endif
      } // Every 2 seconds

      // Timeout after PID_AUTOTUNE_MAX_CYCLE_MINS minutes since the last undershoot/overshoot cycle
      #ifndef PID_AUTOTUNE_MAX_CYCLE_MINS
        #define PID_AUTOTUNE_MAX_CYCLE_MINS 20L
      #endif
      if ((ms - _MIN(t1, t2)) > MIN_TO_MS(PID_AUTOTUNE_MAX_CYCLE_MINS)) {
        TERN_(DWIN_CREALITY_LCD, dwinPopupTemperature(0));
        TERN_(EXTENSIBLE_UI, ExtUI::onPIDTuning(ExtUI::pidresult_t::PID_TUNING_TIMEOUT));
        TERN_(HOST_PROMPT_SUPPORT, hostui.notify(GET_TEXT_F(MSG_PID_TIMEOUT)));
        TERN_(SOVOL_SV06_RTS, rts.gotoPageBeep(ID_KillHeat_L, ID_KillHeat_D));
        TERN_(CREALITY_RTS, RTS_Error(heater_id == H_BED ? Error_10 : Error_07));
        SERIAL_ECHOPGM(STR_PID_AUTOTUNE); SERIAL_ECHOLNPGM(STR_PID_TIMEOUT);
        break;
      }

      if (cycles > ncycles) {
        SERIAL_ECHOPGM(STR_PID_AUTOTUNE);
        #if ENABLED(PIDTEMPBED) && HAS_BED_ZONES
          if (isbed) SERIAL_ECHOLNPGM(" finished! Use M500 to save, or M304 with values below to apply manually.");
          else
        #endif
          SERIAL_ECHOLNPGM(STR_PID_AUTOTUNE_FINISHED);
        TERN_(HOST_PROMPT_SUPPORT, hostui.notify(GET_TEXT_F(MSG_PID_AUTOTUNE_DONE)));

        #if ENABLED(PIDTEMPBED) && HAS_BED_ZONES
          if (isbed)
            SERIAL_ECHOLNPGM("  M304 A", bed_zone, " P", tune_pid.p, " I", tune_pid.i, " D", tune_pid.d);
          else
        #endif
        {
          #if ANY(PIDTEMPBED, PIDTEMPCHAMBER)
            FSTR_P const estring = PER_CBH(F("CHAMBER_"), F("BED_"), FPSTR(NUL_STR));
            say_default_(); SERIAL_ECHOLN(estring, F("KP "), tune_pid.p);
            say_default_(); SERIAL_ECHOLN(estring, F("KI "), tune_pid.i);
            say_default_(); SERIAL_ECHOLN(estring, F("KD "), tune_pid.d);
          #else
            say_default_(); SERIAL_ECHOLNPGM("KP ", tune_pid.p);
            say_default_(); SERIAL_ECHOLNPGM("KI ", tune_pid.i);
            say_default_(); SERIAL_ECHOLNPGM("KD ", tune_pid.d);
          #endif
        }

        auto _set_hotend_pid = [](const uint8_t tool, const raw_pid_t &in_pid) {
          #if ENABLED(PIDTEMP)
            #if ENABLED(PID_PARAMS_PER_HOTEND)
              temp_hotend[tool].pid.set(in_pid);
            #else
              HOTEND_LOOP() temp_hotend[e].pid.set(in_pid);
            #endif
            updatePID();
          #endif
          UNUSED(tool); UNUSED(in_pid);
        };
        #if DISABLED(PIDTEMP)
          UNUSED(_set_hotend_pid);
        #endif

        #if ENABLED(PIDTEMPBED)
          auto _set_bed_pid = [bed_zone](const raw_pid_t &in_pid) {
            TERN(HAS_BED_ZONES, temp_bed[bed_zone], temp_bed).pid.set(in_pid);
          };
        #endif

        #if ENABLED(PIDTEMPCHAMBER)
          auto _set_chamber_pid = [](const raw_pid_t &in_pid) {
            temp_chamber.pid.set(in_pid);
          };
        #endif

        // Use the result? (As with "M303 U1")
        if (set_result)
          PER_CBH(_set_chamber_pid(tune_pid), _set_bed_pid(tune_pid), _set_hotend_pid(heater_id, tune_pid));

        goto EXIT_M303;
      }
    }

    disable_all_heaters();

    EXIT_M303:
      marlin.heatup_done();
      TERN_(PRINTER_EVENT_LEDS, printerEventLEDs.onPIDTuningDone(oldcolor));
      TERN_(EXTENSIBLE_UI, ExtUI::onPIDTuning(ExtUI::pidresult_t::PID_DONE));
      TERN_(TEMP_TUNING_MAINTAIN_FAN, adaptive_fan_slowing = true);
      return;
  }

#endif // HAS_PID_HEATING

#if ENABLED(MPC_AUTOTUNE)

  #if ANY(MPC_FAN_0_ALL_HOTENDS, MPC_FAN_0_ACTIVE_HOTEND)
    #define SINGLEFAN 1
  #endif

  millis_t Temperature::MPC_autotuner::curr_time_ms, Temperature::MPC_autotuner::next_report_ms;

  celsius_float_t Temperature::MPC_autotuner::temp_samples[16];
  uint8_t Temperature::MPC_autotuner::sample_count;
  uint16_t Temperature::MPC_autotuner::sample_distance;

  // Parameters from differential analysis
  celsius_float_t Temperature::MPC_autotuner::temp_fastest;

  #if HAS_FAN
    float Temperature::MPC_autotuner::power_fan255;
  #endif

  Temperature::MPC_autotuner::MPC_autotuner(const uint8_t extruderIdx) : e(extruderIdx) {
    TERN_(TEMP_TUNING_MAINTAIN_FAN, adaptive_fan_slowing = false);
  }

  Temperature::MPC_autotuner::~MPC_autotuner() {
    marlin.heatup_done();

    ui.reset_status();

    temp_hotend[e].target = 0.0f;
    temp_hotend[e].soft_pwm_amount = 0;
    #if HAS_FAN
      set_fan_speed(TERN(SINGLEFAN, 0, e), 0);
      Fan::sync_speeds();
    #endif

    motion.do_z_clearance(MPC_TUNING_END_Z, false);

    #ifdef EVENT_GCODE_AFTER_MPC_TUNE
      gcode.process_subcommands_now(F(EVENT_GCODE_AFTER_MPC_TUNE));
    #endif

    TERN_(TEMP_TUNING_MAINTAIN_FAN, adaptive_fan_slowing = true);
  }

  Temperature::MPC_autotuner::MeasurementState Temperature::MPC_autotuner::measure_ambient_temp() {
    init_timers();
    const millis_t test_interval_ms = 10000UL;
    millis_t next_test_ms = curr_time_ms + test_interval_ms;
    ambient_temp = current_temp = degHotend(e);

    for (marlin.heatup_start(); ;) { // Can be interrupted with M108
      if (housekeeping() == CANCELLED) return CANCELLED;

      if (ELAPSED(curr_time_ms, next_test_ms)) {
        if (current_temp >= ambient_temp) {
          ambient_temp = (ambient_temp + current_temp) * 0.5f;
          break;
        }
        ambient_temp = current_temp;
        next_test_ms += test_interval_ms;
      }
    }
    marlin.heatup_done();

    #if ENABLED(MPC_AUTOTUNE_DEBUG)
      SERIAL_ECHOLNPGM("MPC_autotuner::measure_ambient_temp() Completed\n=====\n"
                       "ambient_temp ", get_ambient_temp());
    #endif

    return SUCCESS;
  }

  Temperature::MPC_autotuner::MeasurementState Temperature::MPC_autotuner::measure_heatup() {
    init_timers();
    constexpr millis_t test_interval_ms = 1000UL;
    millis_t next_test_time_ms = curr_time_ms + test_interval_ms;
    MPCHeaterInfo &hotend = temp_hotend[e];

    current_temp = degHotend(e);
    millis_t heat_start_time_ms = curr_time_ms;
    sample_count = 0;
    sample_distance = 1;
    t1_time = 0;

    hotend.target = 200.0f;   // So M105 looks nice
    hotend.soft_pwm_amount = (MPC_MAX) >> 1;

    // Initialise rate of change to steady state at current time
    temp_samples[0] = temp_samples[1] = temp_samples[2] = current_temp;
    time_fastest = rate_fastest = 0;

    for (marlin.heatup_start(); ;) { // Can be interrupted with M108
      if (housekeeping() == CANCELLED) return CANCELLED;

      if (ELAPSED(curr_time_ms, next_test_time_ms)) {
        if (current_temp < 100.0f) {
          // Initial regime (below 100deg): Measure rate of change of heating for differential tuning

          // Update the buffer of previous readings
          temp_samples[0] = temp_samples[1];
          temp_samples[1] = temp_samples[2];
          temp_samples[2] = current_temp;

          // Measure the rate of change of temperature, https://en.wikipedia.org/wiki/Symmetric_derivative
          const float h = MS_TO_SEC_PRECISE(test_interval_ms),
              curr_rate = (temp_samples[2] - temp_samples[0]) / 2 / h;
          if (curr_rate > rate_fastest) {
            // Update fastest values
            rate_fastest = curr_rate;
            temp_fastest = temp_samples[1];
            time_fastest = MS_TO_SEC_PRECISE(curr_time_ms - heat_start_time_ms - h);
          }

          next_test_time_ms += test_interval_ms;
        }
        else if (current_temp < 200.0f) {
          // Second regime (after 100deg) measure 3 points to determine asymptotic temperature

          // If there are too many samples, space them more widely
          if (sample_count == COUNT(temp_samples)) {
            for (uint8_t i = 0; i < COUNT(temp_samples) / 2; i++)
              temp_samples[i] = temp_samples[i * 2];
            sample_count /= 2;
            sample_distance *= 2;
          }

          if (sample_count == 0) t1_time = MS_TO_SEC_PRECISE(curr_time_ms - heat_start_time_ms);
          temp_samples[sample_count++] = current_temp;

          next_test_time_ms += test_interval_ms * sample_distance;
        }
        else {
          // Third regime (after 200deg) finished gathering data so finish
          break;
        }
      }
    }
    marlin.heatup_done();

    hotend.soft_pwm_amount = 0;

    elapsed_heating_time = MS_TO_SEC_PRECISE(curr_time_ms - heat_start_time_ms);

    // Ensure sample count is odd so that we have 3 equally spaced samples
    if (sample_count == 0) return FAILED;
    if (sample_count % 2 == 0) sample_count--;

    #if ENABLED(MPC_AUTOTUNE_DEBUG)
      SERIAL_ECHOLNPGM("MPC_autotuner::measure_heatup() Completed");
      SERIAL_ECHOLNPGM("=====");
      SERIAL_ECHOLNPGM("t1_time ", t1_time, " sample_count ", sample_count, " sample_distance ", sample_distance);
      for (uint8_t i = 0; i < sample_count; i++) SERIAL_ECHOLNPGM("sample ", i, " : ", temp_samples[i]);
      SERIAL_ECHOLNPGM("t1 ", get_sample_1_temp(), " t2 ", get_sample_2_temp(), " t3 ", get_sample_3_temp());
    #endif

    return SUCCESS;
  }

  Temperature::MPC_autotuner::MeasurementState Temperature::MPC_autotuner::measure_transfer() {
    init_timers();
    const millis_t test_interval_ms = SEC_TO_MS(MPC_dT);
    millis_t next_test_ms = curr_time_ms + test_interval_ms;
    MPCHeaterInfo &hotend = temp_hotend[e];
    MPC_t &mpc = hotend.mpc;

    constexpr millis_t settle_time = 20000UL, test_duration = 20000UL;
    millis_t settle_end_ms = curr_time_ms + settle_time,
             test_end_ms = settle_end_ms + test_duration;
    float total_energy_fan0 = 0.0f;
    #if HAS_FAN
      bool fan0_done = false;
      float total_energy_fan255 = 0.0f;
    #endif
    float last_temp = current_temp;

    for (marlin.heatup_start(); ;) { // Can be interrupted with M108
      if (housekeeping() == CANCELLED) return CANCELLED;

      if (ELAPSED(curr_time_ms, next_test_ms)) {
        hotend.soft_pwm_amount = static_cast<int>(get_pid_output_hotend(e)) >> 1;

        if (ELAPSED(curr_time_ms, settle_end_ms) && PENDING(curr_time_ms, test_end_ms) && TERN1(HAS_FAN, !fan0_done))
          total_energy_fan0 += mpc.heater_power * hotend.soft_pwm_amount / 127 * MPC_dT + (last_temp - current_temp) * mpc.block_heat_capacity;
        #if HAS_FAN
          else if (ELAPSED(curr_time_ms, test_end_ms) && !fan0_done) {
            set_fan_speed(TERN(SINGLEFAN, 0, e), 255);
            Fan::sync_speeds();
            settle_end_ms = curr_time_ms + settle_time;
            test_end_ms = settle_end_ms + test_duration;
            fan0_done = true;
          }
          else if (ELAPSED(curr_time_ms, settle_end_ms) && PENDING(curr_time_ms, test_end_ms))
            total_energy_fan255 += mpc.heater_power * hotend.soft_pwm_amount / 127 * MPC_dT + (last_temp - current_temp) * mpc.block_heat_capacity;
        #endif
        else if (ELAPSED(curr_time_ms, test_end_ms)) break;

        last_temp = current_temp;
        next_test_ms += test_interval_ms;
      }

      // Ensure we don't drift too far from the window between the last sampled temp and the target temperature
      if (!WITHIN(current_temp, get_sample_3_temp() - 15.0f, hotend.target + 15.0f)) {
        SERIAL_ECHOLNPGM(STR_MPC_TEMPERATURE_ERROR);
        TERN_(EXTENSIBLE_UI, ExtUI::onMPCTuning(ExtUI::mpcresult_t::MPC_TEMP_ERROR));
        marlin.heatup_done();
        return FAILED;
      }
    }
    marlin.heatup_done();

    power_fan0 = total_energy_fan0 / MS_TO_SEC_PRECISE(test_duration);
    TERN_(HAS_FAN, power_fan255 = (total_energy_fan255 * 1000) / test_duration);

    #if ENABLED(MPC_AUTOTUNE_DEBUG)
      SERIAL_ECHOLNPGM("MPC_autotuner::measure_transfer() Completed");
      SERIAL_ECHOLNPGM("=====");
      SERIAL_ECHOLNPGM("power_fan0 ", power_fan0);
      TERN_(HAS_FAN, SERIAL_ECHOLNPGM("power_fan255 ", power_fan255));
    #endif

    return SUCCESS;
  }

  Temperature::MPC_autotuner::MeasurementState Temperature::MPC_autotuner::housekeeping() {
    constexpr millis_t report_interval_ms = 1000UL;
    curr_time_ms = millis();

    // Run minimal necessary machine tasks
    const bool temp_ready = tuning_idle(curr_time_ms);

    // Set MPC temp if a new sample is ready
    if (temp_ready) current_temp = degHotend(e);

    if (ELAPSED(curr_time_ms, next_report_ms)) {
      next_report_ms += report_interval_ms;
      print_heater_states(e);
      SERIAL_EOL();
    }

    if (!marlin.is_heating()) {
      SERIAL_ECHOLNPGM(STR_MPC_AUTOTUNE_INTERRUPTED);
      TERN_(EXTENSIBLE_UI, ExtUI::onMPCTuning(ExtUI::mpcresult_t::MPC_INTERRUPTED));
      return MeasurementState::CANCELLED;
    }

    return MeasurementState::SUCCESS;
  }

  void Temperature::MPC_autotune(const uint8_t e, MPCTuningType tuning_type=AUTO) {
    SERIAL_ECHOLNPGM(STR_MPC_AUTOTUNE_START, e);

    MPC_autotuner tuner(e);

    MPCHeaterInfo &hotend = temp_hotend[e];
    MPC_t &mpc = hotend.mpc;
    const MPC_t old_mpc = mpc; // Restored if tuning fails
    auto tuning_failed = [&]{
      mpc = old_mpc;
      SERIAL_ECHOLNPGM(STR_MPC_AUTOTUNE_FAILED);
      TERN_(EXTENSIBLE_UI, ExtUI::onMPCTuning(ExtUI::mpcresult_t::MPC_TEMP_ERROR));
    };

    // Move to center of bed, just above bed height and cool with max fan
    gcode.home_all_axes(true);
    if (motion.homing_needed_error()) {
      SERIAL_ECHOLNPGM(STR_MPC_AUTOTUNE_INTERRUPTED);
      TERN_(EXTENSIBLE_UI, ExtUI::onMPCTuning(ExtUI::mpcresult_t::MPC_INTERRUPTED));
      return;
    }
    disable_all_heaters();
    #if HAS_FAN
      zero_fan_speeds();
      set_fan_speed(TERN(SINGLEFAN, 0, e), 255);
      Fan::sync_speeds();
    #endif
    motion.blocking_move(xyz_pos_t(MPC_TUNING_POS));

    // Determine ambient temperature.
    SERIAL_ECHOLNPGM(STR_MPC_COOLING_TO_AMBIENT);
    TERN_(EXTENSIBLE_UI, ExtUI::onMPCTuning(ExtUI::mpcresult_t::MPC_STARTED));
    TERN(DWIN_LCD_PROUI, LCD_ALERTMESSAGE(MSG_MPC_COOLING_TO_AMBIENT), LCD_MESSAGE(MSG_COOLING));

    if (tuner.measure_ambient_temp() != MPC_autotuner::MeasurementState::SUCCESS) return;
    hotend.modeled_ambient_temp = tuner.get_ambient_temp();

    #if HAS_FAN
      set_fan_speed(TERN(SINGLEFAN, 0, e), 0);
      Fan::sync_speeds();
    #endif

    // Heat to 200 degrees
    SERIAL_ECHOLNPGM(STR_MPC_HEATING_PAST_200);
    LCD_ALERTMESSAGE(MSG_MPC_HEATING_PAST_200);

    if (tuner.measure_heatup() != MPC_autotuner::MeasurementState::SUCCESS) return;

    // Calculate physical constants from three equally-spaced samples
    const float t1 = tuner.get_sample_1_temp(),
                t2 = tuner.get_sample_2_temp(),
                t3 = tuner.get_sample_3_temp();
    float asymp_temp = (sq(t2) - t1 * t3) / (2 * t2 - t1 - t3),
          block_responsiveness = -log((t2 - asymp_temp) / (t1 - asymp_temp)) / tuner.get_sample_interval();

    #if ENABLED(MPC_AUTOTUNE_DEBUG)
      SERIAL_ECHOLNPGM("asymp_temp ", asymp_temp);
      SERIAL_ECHOLNPGM("block_responsiveness ", p_float_t(block_responsiveness, 4));
    #endif

    // Make initial guess at transfer coefficients
    mpc.ambient_xfer_coeff_fan0 = mpc.heater_power * (MPC_MAX) / 255 / (asymp_temp - tuner.get_ambient_temp());
    TERN_(MPC_INCLUDE_FAN, mpc.fan255_adjustment = 0.0f);

    if (tuning_type == AUTO || tuning_type == FORCE_ASYMPTOTIC) {
      // Analytic tuning
      mpc.block_heat_capacity = mpc.ambient_xfer_coeff_fan0 / block_responsiveness;
      mpc.sensor_responsiveness = block_responsiveness / (1.0f - (tuner.get_ambient_temp() - asymp_temp) * exp(-block_responsiveness * tuner.get_sample_1_time()) / (t1 - asymp_temp));
    }

    // If analytic tuning fails, fall back to differential tuning
    if (tuning_type == AUTO && (mpc.sensor_responsiveness <= 0 || mpc.block_heat_capacity <= 0))
      tuning_type = FORCE_DIFFERENTIAL;

    if (tuning_type == FORCE_DIFFERENTIAL) {
      #if ENABLED(MPC_AUTOTUNE_DEBUG)
        SERIAL_ECHOLNPGM("Fastest rate=", tuner.get_rate_fastest(),
                                " time=", tuner.get_time_fastest(),
                                 "temp=", tuner.get_temp_fastest());
      #endif
      // Differential tuning
      mpc.block_heat_capacity = mpc.heater_power / tuner.get_rate_fastest();
      mpc.sensor_responsiveness = tuner.get_rate_fastest() / (tuner.get_rate_fastest() * tuner.get_time_fastest() + tuner.get_ambient_temp() - tuner.get_temp_fastest());
    }

    // Measuring heat loss with invalid model only ends in temperature error
    if (!mpc.isValid()) return tuning_failed();

    hotend.modeled_block_temp = asymp_temp + (tuner.get_ambient_temp() - asymp_temp) * exp(-block_responsiveness * tuner.get_elapsed_heating_time());
    hotend.modeled_sensor_temp = tuner.get_last_measured_temp();

    // Allow the system to stabilize under MPC, then get a better measure of ambient loss with and without fan
    SERIAL_ECHOLNPGM(STR_MPC_MEASURING_AMBIENT, hotend.modeled_block_temp);
    TERN(DWIN_LCD_PROUI, LCD_ALERTMESSAGE(MSG_MPC_MEASURING_AMBIENT), LCD_MESSAGE(MSG_MPC_MEASURING_AMBIENT));

    // Use the estimated overshoot of the temperature as the target to achieve.
    hotend.target = hotend.modeled_block_temp;
    if (tuner.measure_transfer() != MPC_autotuner::MeasurementState::SUCCESS) {
      mpc = old_mpc;
      return;
    }

    // Update the transfer coefficients
    mpc.ambient_xfer_coeff_fan0 = tuner.get_power_fan0() / (hotend.target - tuner.get_ambient_temp());
    #if HAS_FAN
      const float ambient_xfer_coeff_fan255 = tuner.get_power_fan255() / (hotend.target - tuner.get_ambient_temp());
      mpc.applyFanAdjustment(ambient_xfer_coeff_fan255);
    #endif

    if (tuning_type == AUTO || tuning_type == FORCE_ASYMPTOTIC) {
      // Calculate a new and better asymptotic temperature and re-evaluate the other constants
      asymp_temp = tuner.get_ambient_temp() + mpc.heater_power * (MPC_MAX) / 255 / mpc.ambient_xfer_coeff_fan0;
      block_responsiveness = -log((t2 - asymp_temp) / (t1 - asymp_temp)) / tuner.get_sample_interval();

      #if ENABLED(MPC_AUTOTUNE_DEBUG)
        SERIAL_ECHOLNPGM(
          "Refining estimates for: asymp_temp=", asymp_temp,
          " block_responsiveness=", p_float_t(block_responsiveness, 4)
        );
      #endif

      // Update analytic tuning values based on the above
      mpc.block_heat_capacity = mpc.ambient_xfer_coeff_fan0 / block_responsiveness;
      mpc.sensor_responsiveness = block_responsiveness / (1.0f - (tuner.get_ambient_temp() - asymp_temp) * exp(-block_responsiveness * tuner.get_sample_1_time()) / (t1 - asymp_temp));

      // Check again: If analytic tuning fails, fall back to differential tuning
      if (tuning_type == AUTO && (mpc.sensor_responsiveness <= 0 || mpc.block_heat_capacity <= 0)) {
        #if ENABLED(MPC_AUTOTUNE_DEBUG)
        SERIAL_ECHOLNPGM("Fastest rate=", tuner.get_rate_fastest(),
                                " time=", tuner.get_time_fastest(),
                                 "temp=", tuner.get_temp_fastest());
        #endif
        tuning_type = FORCE_DIFFERENTIAL;
        mpc.block_heat_capacity = mpc.heater_power / tuner.get_rate_fastest();
        mpc.sensor_responsiveness = tuner.get_rate_fastest() / (tuner.get_rate_fastest() * tuner.get_time_fastest() + tuner.get_ambient_temp() - tuner.get_temp_fastest());
      }
    }

    if (!mpc.isValid()) return tuning_failed();

    SERIAL_ECHOLNPGM(STR_MPC_AUTOTUNE_FINISHED);
    TERN_(EXTENSIBLE_UI, ExtUI::onMPCTuning(ExtUI::mpcresult_t::MPC_DONE));

    SERIAL_ECHOLNPGM("MPC_BLOCK_HEAT_CAPACITY ", mpc.block_heat_capacity);
    SERIAL_ECHOLNPGM("MPC_SENSOR_RESPONSIVENESS ", p_float_t(mpc.sensor_responsiveness, 4));
    SERIAL_ECHOLNPGM("MPC_AMBIENT_XFER_COEFF ", p_float_t(mpc.ambient_xfer_coeff_fan0, 4));
    TERN_(HAS_FAN, SERIAL_ECHOLNPGM("MPC_AMBIENT_XFER_COEFF_FAN255 ", p_float_t(ambient_xfer_coeff_fan255, 4)));
  }

#endif // MPC_AUTOTUNE

int16_t Temperature::getHeaterPower(const heater_id_t heater_id) {
  switch (heater_id) {
    #if HAS_HEATED_BED
      #if HAS_BED_ZONES
        case H_BED: {
          // The highest zone power
          int16_t pwm = 0;
          for (uint8_t z = 0; z < BED_ZONES_COUNT; z++) NOLESS(pwm, temp_bed[z].soft_pwm_amount);
          return pwm;
        }
      #else
        case H_BED: return temp_bed.soft_pwm_amount;
      #endif
    #endif
    #if HAS_HEATED_CHAMBER
      case H_CHAMBER: return temp_chamber.soft_pwm_amount;
    #endif
    #if HAS_COOLER
      case H_COOLER: return temp_cooler.soft_pwm_amount;
    #endif
    #if HAS_HOTEND
      case 0 ... HOTENDS - 1: return temp_hotend[heater_id].soft_pwm_amount;
    #endif
    default: return 0;
  }
}

#if HAS_AUTO_FAN

  #define _EFANOVERLAP(I,N) ((I != N) && _FANOVERLAP(I,E##N))

  #define _INIT_FAN_PWM_PIN(P) do{ if (PWM_PIN(P)) { SET_PWM(P); SET_FAST_PWM_FREQ(P); } else SET_OUTPUT(P); }while(0)
  #if EXTRUDER_AUTO_FAN_SPEED != 255
    #define INIT_E_AUTO_FAN_PIN(P) _INIT_FAN_PWM_PIN(P)
  #else
    #define INIT_E_AUTO_FAN_PIN(P) SET_OUTPUT(P)
  #endif
  #if CHAMBER_AUTO_FAN_SPEED != 255
    #define INIT_CHAMBER_AUTO_FAN_PIN(P) _INIT_FAN_PWM_PIN(P)
  #else
    #define INIT_CHAMBER_AUTO_FAN_PIN(P) SET_OUTPUT(P)
  #endif
  #if COOLER_AUTO_FAN_SPEED != 255
    #define INIT_COOLER_AUTO_FAN_PIN(P) _INIT_FAN_PWM_PIN(P)
  #else
    #define INIT_COOLER_AUTO_FAN_PIN(P) SET_OUTPUT(P)
  #endif

  #ifndef CHAMBER_FAN_INDEX
    #define CHAMBER_FAN_INDEX HOTENDS
  #endif

  void Temperature::update_autofans() {
    #define _EFAN(I,N) _EFANOVERLAP(I,N) ? I :
    static const uint8_t fanBit[] PROGMEM = {
      0
      #if HAS_MULTI_HOTEND
        #define _NEXT_FAN(N) , REPEAT2(N,_EFAN,N) N
        RREPEAT_S(1, HOTENDS, _NEXT_FAN)
      #endif
      #define _NFAN HOTENDS
      #if HAS_AUTO_CHAMBER_FAN
        #define _CHFAN(I) _FANOVERLAP(I,CHAMBER) ? I :
        , (REPEAT(HOTENDS,_CHFAN) (_NFAN))
        #undef _NFAN
        #define _NFAN INCREMENT(HOTENDS)
      #endif
      #if HAS_AUTO_COOLER_FAN
        #define _COFAN(I) _FANOVERLAP(I,COOLER) ? I :
        , (REPEAT(HOTENDS,_COFAN) (_NFAN))
      #endif
    };

    uint8_t fanState = 0;
    HOTEND_LOOP() {
      if (temp_hotend[e].celsius >= EXTRUDER_AUTO_FAN_TEMPERATURE)
        SBI(fanState, pgm_read_byte(&fanBit[e]));
    }

    #if HAS_AUTO_CHAMBER_FAN
      if (temp_chamber.celsius >= CHAMBER_AUTO_FAN_TEMPERATURE)
        SBI(fanState, pgm_read_byte(&fanBit[CHAMBER_FAN_INDEX]));
    #endif

    #if HAS_AUTO_COOLER_FAN
      if (temp_cooler.celsius >= COOLER_AUTO_FAN_TEMPERATURE)
        SBI(fanState, pgm_read_byte(&fanBit[COOLER_FAN_INDEX]));
    #endif

    #define _UPDATE_AUTO_FAN(P,D,A) do{                   \
      if (PWM_PIN(P##_AUTO_FAN_PIN) && A < 255)           \
        hal.set_pwm_duty(pin_t(P##_AUTO_FAN_PIN), D ? A : 0); \
      else                                                \
        WRITE(P##_AUTO_FAN_PIN, D);                       \
    }while(0)

    uint8_t fanDone = 0;
    for (uint8_t f = 0; f < COUNT(fanBit); ++f) {
      const uint8_t realFan = pgm_read_byte(&fanBit[f]);
      if (TEST(fanDone, realFan)) continue;
      const bool fan_on = TEST(fanState, realFan);
      switch (f) {
        #if ENABLED(AUTO_POWER_CHAMBER_FAN)
          case CHAMBER_FAN_INDEX:
            chamberfan_speed = fan_on ? CHAMBER_AUTO_FAN_SPEED : 0;
            break;
        #endif
        #if ENABLED(AUTO_POWER_COOLER_FAN)
          case COOLER_FAN_INDEX:
            coolerfan_speed = fan_on ? COOLER_AUTO_FAN_SPEED : 0;
            break;
        #endif
        default:
          #if ANY(AUTO_POWER_E_FANS, HAS_FANCHECK)
            autofan_speed[realFan] = fan_on ? EXTRUDER_AUTO_FAN_SPEED : 0;
          #endif
          break;
      }

      #if ALL(HAS_FANCHECK, HAS_PWMFANCHECK)
        #define _AUTOFAN_SPEED() fan_check.is_measuring() ? 255 : EXTRUDER_AUTO_FAN_SPEED
      #else
        #define _AUTOFAN_SPEED() EXTRUDER_AUTO_FAN_SPEED
      #endif
      #define _AUTOFAN_CASE(N) case N: _UPDATE_AUTO_FAN(E##N, fan_on, _AUTOFAN_SPEED()); break;
      #define _AUTOFAN_NOT(N)
      #define AUTOFAN_CASE(N) TERN(HAS_AUTO_FAN_##N, _AUTOFAN_CASE, _AUTOFAN_NOT)(N)

      switch (f) {
        REPEAT(HOTENDS, AUTOFAN_CASE)
        #if HAS_AUTO_CHAMBER_FAN && !AUTO_CHAMBER_IS_E
          case CHAMBER_FAN_INDEX: _UPDATE_AUTO_FAN(CHAMBER, fan_on, CHAMBER_AUTO_FAN_SPEED); break;
        #endif
        #if HAS_AUTO_COOLER_FAN && !AUTO_COOLER_IS_E
          case COOLER_FAN_INDEX: _UPDATE_AUTO_FAN(COOLER, fan_on, COOLER_AUTO_FAN_SPEED); break;
        #endif
      }
      SBI(fanDone, realFan);
    }
  }

#endif // HAS_AUTO_FAN

//
// Temperature Error Handlers
//

/**
 * Loud Kill
 * @brief  Produce a loud alarm, park the head, "kill" the machine
 *         in response to a temperature error, e.g., a thermal runaway.
 * @param  lcd_msg:  The message to display on the LCD
 * @param  heater_id:  The heater that caused the error
 */
inline void loud_kill(FSTR_P const lcd_msg, const heater_id_t heater_id) {
  marlin.setState(MF_KILLED);
  thermalManager.disable_all_heaters();
  TERN_(HAS_CUTTER, cutter.kill());     // Off now, not after the beeps and parking
  #if HAS_BEEPER
    for (uint8_t i = 20; i--;) {
      hal.watchdog_refresh();
      buzzer.click(25);
      delay(80);
      hal.watchdog_refresh();
    }
    buzzer.on();
  #endif
  #if ENABLED(NOZZLE_PARK_FEATURE)
    if (!motion.homing_needed_error()) {
      nozzle.park(0);
      planner.synchronize();
    }
  #endif

  #define _FSTR_BED(h)     TERN(HAS_HEATED_BED,     (h) == H_BED      ? GET_TEXT_F(MSG_BED) :,)
  #define _FSTR_CHAMBER(h) TERN(HAS_HEATED_CHAMBER, (h) == H_CHAMBER  ? GET_TEXT_F(MSG_CHAMBER) :,)
  #define _FSTR_COOLER(h)  TERN(HAS_COOLER,         (h) == H_COOLER   ? GET_TEXT_F(MSG_COOLER) :,)
  #define _FSTR_E(h,N)     TERN(HAS_HOTEND,        ((h) == N && (HOTENDS) > N) ? F(STR_E##N) :,)
  #define HEATER_FSTR(h) _FSTR_BED(h) _FSTR_CHAMBER(h) _FSTR_COOLER(h) \
                         _FSTR_E(h,1) _FSTR_E(h,2) _FSTR_E(h,3) _FSTR_E(h,4) \
                         _FSTR_E(h,5) _FSTR_E(h,6) _FSTR_E(h,7) F(STR_E0)

  marlin.kill(lcd_msg, HEATER_FSTR(heater_id));
}

/**
 * Temperature Error
 * @brief  Handle a temperature error, e.g., a thermal runaway.
 * @param  heater_id:  The heater that caused the error
 * @param  serial_msg:  The message to display on the serial console
 * @param  lcd_msg:  The message to display on the LCD
 * @param  deg:  The detected temperature (if ERR_INCLUDE_TEMP)
 */
void Temperature::_temp_error(
  const heater_id_t heater_id, FSTR_P const serial_msg, FSTR_P const lcd_msg
  OPTARG(ERR_INCLUDE_TEMP, const celsius_float_t deg)
) {
  #if BOGUS_TEMPERATURE_GRACE_PERIOD
    #define HAS_BOGUS_TEMPERATURE_GRACE_PERIOD 1
  #endif
  static uint8_t killed = 0;

  if (marlin.isRunning() && killed == TERN(HAS_BOGUS_TEMPERATURE_GRACE_PERIOD, 2, 0)) {
    SERIAL_ERROR_START();
    SERIAL_ECHO(serial_msg);
    SERIAL_ECHOPGM(STR_STOPPED_HEATER);

    heater_id_t real_heater_id = heater_id;

    #if HAS_TEMP_REDUNDANT
      if (heater_id == H_REDUNDANT) {
        SERIAL_ECHOPGM(STR_REDUNDANT); // Print redundant and cascade to print target, too.
        real_heater_id = static_cast<heater_id_t>(HEATER_ID(TEMP_SENSOR_REDUNDANT_TARGET));
      }
    #endif

    switch (real_heater_id) {
      OPTCODE(HAS_TEMP_COOLER,  case H_COOLER:  SERIAL_ECHOPGM(STR_COOLER);         break)
      OPTCODE(HAS_TEMP_PROBE,   case H_PROBE:   SERIAL_ECHOPGM(STR_PROBE);          break)
      OPTCODE(HAS_TEMP_BOARD,   case H_BOARD:   SERIAL_ECHOPGM(STR_MOTHERBOARD);    break)
      OPTCODE(HAS_TEMP_SOC,     case H_SOC:     SERIAL_ECHOPGM(STR_SOC);            break)
      OPTCODE(HAS_TEMP_CHAMBER, case H_CHAMBER: SERIAL_ECHOPGM(STR_HEATER_CHAMBER); break)
      OPTCODE(HAS_TEMP_BED,     case H_BED:     SERIAL_ECHOPGM(STR_HEATER_BED);     break)
      default:
        if (real_heater_id >= 0) SERIAL_ECHO(C('E'), real_heater_id);
    }
    #if ENABLED(ERR_INCLUDE_TEMP)
      SERIAL_ECHOLNPGM(STR_DETECTED_TEMP_B, deg, STR_DETECTED_TEMP_E);
    #else
      SERIAL_EOL();
    #endif
  }

  disable_all_heaters(); // Always disable (even for bogus temp)
  hal.watchdog_refresh();

  #if HAS_BOGUS_TEMPERATURE_GRACE_PERIOD

    // During boot the temperature may be unreliable, so when killed ==
    //  0: Set the expire time
    //  1: Check the expiration time has elapsed
    //  2: Kill the machine
    // >2: Do nothing
    const millis_t ms = millis();
    static MTimeout24 expire_timer;
    switch (killed) {
      case 0:
        expire_timer.start(BOGUS_TEMPERATURE_GRACE_PERIOD, ms);
        ++killed;
        break;
      case 1:
        if (expire_timer.elapsed(ms)) ++killed;
        break;
      case 2:
        loud_kill(lcd_msg, heater_id);
        ++killed;
        break;
    }

  #else

    if (!killed) { killed = 1; loud_kill(lcd_msg, heater_id); }

  #endif
}

/**
 * Max Temp Error
 * @brief - The temperature reading is out of range, e.g., too high.
 *          May be caused by a shorted thermistor which has near zero resistance.
 * @param heater_id:  The heater that caused the error
 * @param deg:  The detected temperature (if ERR_INCLUDE_TEMP)
 */
void Temperature::maxtemp_error(const heater_id_t heater_id OPTARG(ERR_INCLUDE_TEMP, const celsius_float_t deg)) {
  #if HAS_HOTEND || HAS_HEATED_BED
    TERN_(SOVOL_SV06_RTS, rts.gotoPageBeep(ID_KillBadTemp_L, ID_KillBadTemp_D));
    TERN_(CREALITY_RTS, RTS_Error(heater_id == H_BED ? Error_11 : Error_08));
    TERN_(DWIN_CREALITY_LCD, dwinPopupTemperature(1));
    TERN_(EXTENSIBLE_UI, ExtUI::onMaxTempError(heater_id));
  #endif
  _TEMP_ERROR(heater_id, F(STR_T_MAXTEMP), MSG_ERR_MAXTEMP, deg);
}

/**
 * Min Temp Error
 * @brief - The temperature reading is out of range, e.g., too high.
 *          May be caused by a disconnected thermistor which has infinite resistance.
 * @param heater_id:  The heater that caused the error
 * @param deg:  The detected temperature (if ERR_INCLUDE_TEMP)
 */
void Temperature::mintemp_error(const heater_id_t heater_id OPTARG(ERR_INCLUDE_TEMP, const celsius_float_t deg)) {
  #if HAS_HOTEND || HAS_HEATED_BED
    TERN_(SOVOL_SV06_RTS, rts.gotoPageBeep(ID_KillBadTemp_L, ID_KillBadTemp_D));
    TERN_(CREALITY_RTS, RTS_Error(heater_id == H_BED ? Error_11 : Error_08));
    TERN_(DWIN_CREALITY_LCD, dwinPopupTemperature(0));
    TERN_(EXTENSIBLE_UI, ExtUI::onMinTempError(heater_id));
  #endif
  _TEMP_ERROR(heater_id, F(STR_T_MINTEMP), MSG_ERR_MINTEMP, deg);
}

#if HAS_PID_DEBUG
  bool Temperature::pid_debug_flag; // = false
#endif

#if HAS_PID_HEATING

  template<typename TT>
  class PIDRunner {
  public:
    TT &tempinfo;

    PIDRunner(TT &t) : tempinfo(t) { }

    float get_pid_output(const uint8_t extr=0) {
      #if ENABLED(PID_OPENLOOP)

        return constrain(tempinfo.target, 0, tempinfo.pid.high());

      #else // !PID_OPENLOOP

        float out = tempinfo.pid.get_pid_output(tempinfo.target, tempinfo.celsius);

        #if ENABLED(PID_FAN_SCALING)
          out += tempinfo.pid.get_fan_scale_output(fans[extr].speed);
        #endif

        #if ENABLED(PID_EXTRUSION_SCALING)
          out += tempinfo.pid.get_extrusion_scale_output(
            extr == motion.extruder, stepper.position(E_AXIS), planner.mm_per_step[E_AXIS], thermalManager.lpq_len
          );
        #endif

        // A zero target means OFF. Don't apply MIN_POWER or fan / extrusion scaling.
        return tempinfo.target ? constrain(out, tempinfo.pid.low(), tempinfo.pid.high()) : 0;

      #endif // !PID_OPENLOOP
    }

    FORCE_INLINE void debug(const celsius_float_t c, const float pid_out, FSTR_P const name=nullptr, const int8_t index=-1) {
      if (TERN0(HAS_PID_DEBUG, thermalManager.pid_debug_flag)) {
        SERIAL_ECHO_START();
        if (name) SERIAL_ECHO(name);
        if (index >= 0) SERIAL_ECHO(index);
        SERIAL_ECHOLNPGM(
          STR_PID_DEBUG_INPUT, c,
          STR_PID_DEBUG_OUTPUT, pid_out
          #if DISABLED(PID_OPENLOOP)
            , " pTerm ", tempinfo.pid.pTerm(), " iTerm ", tempinfo.pid.iTerm(), " dTerm ", tempinfo.pid.dTerm()
            , " cTerm ", tempinfo.pid.cTerm(), " fTerm ", tempinfo.pid.fTerm()
          #endif
        );
      }
    }
  };

#endif // HAS_PID_HEATING

#if HAS_HOTEND

  /**
   * PID Output Hotend
   * @brief Calculate the power output for the hotend (using PID or MPC)
   *        that is required to get closer to the target temperature.
   * @param E_NAME:  The extruder index
   * @return The power output for the hotend
   */
  float Temperature::get_pid_output_hotend(const uint8_t E_NAME) {
    const uint8_t ee = HOTEND_INDEX;

    const bool is_idling = TERN0(HEATER_IDLE_HANDLER, heater_idle[ee].timed_out);

    #if ENABLED(PIDTEMP)

      typedef PIDRunner<hotend_info_t> PIDRunnerHotend;

      static PIDRunnerHotend hotend_pid[HOTENDS] = {
        #define _HOTENDPID(E) temp_hotend[E],
        REPEAT(HOTENDS, _HOTENDPID)
      };

      const float pid_output = is_idling ? 0 : hotend_pid[ee].get_pid_output(ee);

      #if ENABLED(PID_DEBUG)
        if (ee == motion.extruder)
          hotend_pid[ee].debug(temp_hotend[ee].celsius, pid_output, F("E"), ee);
      #endif

    #elif ENABLED(MPCTEMP)

      MPCHeaterInfo &hotend = temp_hotend[ee];
      MPC_t &mpc = hotend.mpc;

      // Keep heater off with invalid model and restart model once it's fixed
      if (!mpc.isValid()) {
        hotend.modeled_block_temp = NAN;
        return 0;
      }

      // At startup, initialize modeled temperatures
      if (isnan(hotend.modeled_block_temp)) {
        hotend.modeled_ambient_temp = _MIN(30.0f, hotend.celsius);   // Cap initial value at reasonable max room temperature of 30C
        hotend.modeled_block_temp = hotend.modeled_sensor_temp = hotend.celsius;
      }

      #if HOTENDS == 1
        constexpr bool this_hotend = true;
      #else
        const bool this_hotend = (ee == motion.extruder);
      #endif

      float ambient_xfer_coeff = mpc.ambient_xfer_coeff_fan0;
      #if ENABLED(MPC_INCLUDE_FAN)
        const uint8_t fan_index = TERN(SINGLEFAN, 0, ee);
        const float fan_fraction = TERN0(MPC_FAN_0_ACTIVE_HOTEND, !this_hotend) ? 0.0f : fans[fan_index].speed * RECIPROCAL(255);
        ambient_xfer_coeff += fan_fraction * mpc.fan255_adjustment;
      #endif

      if (this_hotend) {
        const int32_t e_position = stepper.position(E_AXIS);
        const float e_speed = (e_position - MPC::e_position) * planner.mm_per_step[E_AXIS] / MPC_dT;

        // The position can appear to make big jumps when, e.g., homing
        if (fabs(e_speed) > planner.settings.max_feedrate_mm_s[E_AXIS])
          MPC::e_position = e_position;
        else if (e_speed > 0.0f) {  // Ignore retract/recover moves
          if (!MPC::e_paused) ambient_xfer_coeff += e_speed * mpc.filament_heat_capacity_permm;
          MPC::e_position = e_position;
        }
      }

      // Update the modeled temperatures
      const float _heater_power = DIV_TERN(MPC_PTC, mpc.heater_power, 1.0f + mpc.heater_alpha * (hotend.modeled_block_temp - mpc.heater_reftemp));
      float blocktempdelta = hotend.soft_pwm_amount * _heater_power * (MPC_dT / 127) / mpc.block_heat_capacity;
      blocktempdelta += (hotend.modeled_ambient_temp - hotend.modeled_block_temp) * ambient_xfer_coeff * MPC_dT / mpc.block_heat_capacity;
      hotend.modeled_block_temp += blocktempdelta;

      const float sensortempdelta = (hotend.modeled_block_temp - hotend.modeled_sensor_temp) * (mpc.sensor_responsiveness * MPC_dT);
      hotend.modeled_sensor_temp += sensortempdelta;

      // Any delta between hotend.modeled_sensor_temp and hotend.celsius is either model
      // error diverging slowly or (fast) noise. Slowly correct towards this temperature and noise will average out.
      const float delta_to_apply = (hotend.celsius - hotend.modeled_sensor_temp) * (MPC_SMOOTHING_FACTOR);
      hotend.modeled_block_temp += delta_to_apply;
      hotend.modeled_sensor_temp += delta_to_apply;

      // Only correct ambient when close to steady state (output power is not clipped or asymptotic temperature is reached).
      // Brief clipping is usually sensor noise. Skipping only those updates biases the ambient estimate (#28420)
      // so only skip when the output has been clipped for over a second, as in heat-up and cool-down.
      if (WITHIN(hotend.soft_pwm_amount, 1, 126))
        hotend.clipped_count = 0;
      else if (hotend.clipped_count < 255)
        hotend.clipped_count++;

      if (hotend.clipped_count * (MPC_dT) <= 1.0f || fabs(blocktempdelta + delta_to_apply) < (MPC_STEADYSTATE * MPC_dT))
        hotend.modeled_ambient_temp += delta_to_apply > 0.f ? _MAX(delta_to_apply, MPC_MIN_AMBIENT_CHANGE * MPC_dT) : _MIN(delta_to_apply, -MPC_MIN_AMBIENT_CHANGE * MPC_dT);

      float power = 0.0;
      if (hotend.target != 0 && !is_idling) {
        // Plan power level to get to target temperature in 2 seconds
        power = (hotend.target - hotend.modeled_block_temp) * mpc.block_heat_capacity * 0.5f;
        power -= (hotend.modeled_ambient_temp - hotend.modeled_block_temp) * ambient_xfer_coeff;
      }

      float pid_output = power * 254.0f / _heater_power + 1.0f; // Ensure correct quantization into a range of 0 to 127
      LIMIT(pid_output, 0, MPC_MAX);

      /* <-- add a slash to enable
        static uint32_t nexttime = millis() + 1000;
        if (ELAPSED(millis(), nexttime)) {
          nexttime += 1000;
          SERIAL_ECHOLNPGM("block temp ", hotend.modeled_block_temp,
                           ", celsius ", hotend.celsius,
                           ", blocktempdelta ", blocktempdelta,
                           ", delta_to_apply ", delta_to_apply,
                           ", ambient ", hotend.modeled_ambient_temp,
                           ", power ", power,
                           ", pid_output ", pid_output,
                           ", pwm ", static_cast<int>(pid_output) >> 1);
        }
      //*/

    #else // No PID or MPC enabled

      const float pid_output = (!is_idling && temp_hotend[ee].is_below_target()) ? BANG_MAX : 0;

    #endif

    return pid_output;
  }

#endif // HAS_HOTEND

#if ENABLED(PIDTEMPBED)

  /**
   * PID Output Bed
   * @brief Calculate the bed power output using PID that is required
   *        to get closer to the target temperature.
   * @return The power output for the bed
   */
  float Temperature::get_pid_output_bed(TERN_(HAS_BED_ZONES, const uint8_t z/*=0*/)) {
    #if HAS_BED_ZONES
      typedef PIDRunner<bed_info_t> PIDRunnerBed;
      static PIDRunnerBed bed_pid[BED_ZONES_COUNT] = {
        #define _BEDPID(Z) temp_bed[Z],
        REPEAT(BED_ZONES_COUNT, _BEDPID)
      };
      const float pid_output = bed_pid[z].get_pid_output();
      TERN_(PID_BED_DEBUG, bed_pid[z].debug(temp_bed[z].celsius, pid_output, F("(Bed)"), z));
      return pid_output;
    #else
      static PIDRunner<bed_info_t> bed_pid(temp_bed);
      const float pid_output = bed_pid.get_pid_output();
      TERN_(PID_BED_DEBUG, bed_pid.debug(temp_bed.celsius, pid_output, F("(Bed)")));
      return pid_output;
    #endif
  }

#endif // PIDTEMPBED

#if ENABLED(PIDTEMPCHAMBER)

  /**
   * PID Output Chamber
   * @brief Calculate the chamber power output using PID that is required
   *        to get closer to the target temperature.
   * @return The power output for the chamber
   */
  float Temperature::get_pid_output_chamber() {
    static PIDRunner<chamber_info_t> chamber_pid(temp_chamber);
    const float pid_output = chamber_pid.get_pid_output();
    TERN_(PID_CHAMBER_DEBUG, chamber_pid.debug(temp_chamber.celsius, pid_output, F("(Chamber)")));
    return pid_output;
  }

#endif // PIDTEMPCHAMBER

#if HAS_HOTEND

  /**
   * Manage Hotend Temperatures
   * @brief Task for managing hotends, called from Temperature::task()
   * @param ms Current Time
   */
  void Temperature::manage_hotends(const millis_t &ms) {
    // Note when each hotend comes into range of its target, and when it leaves
    {
      const uint16_t sec = uint16_t(MS_TO_SEC(ms));
      HOTEND_LOOP() temp_hotend[e].track_range(sec, TEMP_SETTLE_BAND, TEMP_HYSTERESIS);
    }

    HOTEND_LOOP() {
      #if ENABLED(THERMAL_PROTECTION_HOTENDS)
      {
        const auto deg = degHotend(e);
        if (deg > temp_range[e].maxtemp) {
          TERN_(SOVOL_SV06_RTS, rts.gotoPageBeep(ID_KillBadTemp_L, ID_KillBadTemp_D));
          TERN_(CREALITY_RTS, RTS_Error(Error_08));
          MAXTEMP_ERROR(e, deg);
        }
      }
      #endif

      TERN_(HEATER_IDLE_HANDLER, heater_idle[e].update(ms));

      #if ENABLED(THERMAL_PROTECTION_HOTENDS)
        // Check for thermal runaway
        tr_state_machine[e].run(temp_hotend[e].celsius, temp_hotend[e].target, static_cast<heater_id_t>(e), THERMAL_PROTECTION_PERIOD, THERMAL_PROTECTION_HYSTERESIS);
      #endif

      temp_hotend[e].soft_pwm_amount = (temp_hotend[e].celsius > temp_range[e].mintemp || is_hotend_preheating(e))
                                    && (temp_hotend[e].celsius < temp_range[e].maxtemp)
                                     ? static_cast<int>(get_pid_output_hotend(e)) >> 1 : 0;

      #if WATCH_HOTENDS
        // Make sure temperature is increasing
        if (watch_hotend[e].elapsed(ms)) {          // Enabled and time to check?
          auto temp = degHotend(e);
          if (watch_hotend[e].check(temp))          // Increased enough?
            start_watching_hotend(e);               // If temp reached, turn off elapsed check
          else {
            TERN_(SOVOL_SV06_RTS, rts.gotoPageBeep(ID_KillHeat_L, ID_KillHeat_D));
            TERN_(CREALITY_RTS, RTS_Error(Error_07));
            TERN_(DWIN_CREALITY_LCD, dwinPopupTemperature(0));
            TERN_(EXTENSIBLE_UI, ExtUI::onHeatingError(e));
            _TEMP_ERROR(e, FPSTR(str_t_heating_failed), MSG_ERR_HEATING_FAILED, temp);
          }
        }
      #endif

    } // HOTEND_LOOP
  }

#endif // HAS_HOTEND

#if HAS_HEATED_BED

  /**
   * Manage Heated Bed Temperature
   * @brief Task for managing the heated bed, called from Temperature::task()
   * @param ms Current Time
   */
  void Temperature::manage_heated_bed(const millis_t &ms) {
    #if HAS_BED_ZONES
    {
      const uint16_t sec = uint16_t(MS_TO_SEC(ms));
      for (uint8_t z = 0; z < BED_ZONES_COUNT; z++) temp_bed[z].track_range(sec, TEMP_BED_SETTLE_BAND, TEMP_BED_HYSTERESIS);
    }
    #else
      temp_bed.track_range(uint16_t(MS_TO_SEC(ms)), TEMP_BED_SETTLE_BAND, TEMP_BED_HYSTERESIS);
    #endif

    #if HAS_BED_ZONES
    {
      // Per-zone management: iterate every active zone
      #if DISABLED(PIDTEMPBED) || ENABLED(HEATER_IDLE_HANDLER)
        static constexpr pin_t _zone_heater_pins[BED_ZONES_COUNT] = BED_ZONE_HEATER_PINS;
      #endif

      #if DISABLED(PIDTEMPBED)
        // Bang-bang heating is decided once per interval, and at once when heaters are paused or resumed for probing.
        // The checks, the idle timeout and thermal protection below run every time.
        static MTimeout24 bed_check_timer;
        #if ALL(PROBING_HEATERS_OFF, BED_LIMIT_SWITCHING)
          static bool last_pause_state;
          const bool bang_due = !bed_check_timer.pending(ms) || paused_for_probing != last_pause_state;
          if (bang_due) last_pause_state = paused_for_probing;
        #else
          const bool bang_due = !bed_check_timer.pending(ms);
        #endif
        if (bang_due) bed_check_timer.start(BED_CHECK_INTERVAL, ms);
      #endif

      TERN_(HEATER_IDLE_HANDLER, heater_idle[IDLE_INDEX_BED].update(ms));

      for (uint8_t z = 0; z < BED_ZONES_COUNT; z++) {
        bed_info_t &zone = temp_bed[z];

        #if ENABLED(THERMAL_PROTECTION_BED)
          if (zone.celsius > BED_MAXTEMP) {
            SERIAL_ECHO_MSG("Bed zone ", z, " MAXTEMP");
            MAXTEMP_ERROR(H_BED, zone.celsius);
          }
          // Zone 0 also has the raw reading check. Other zones may use other sensor types, so check their temperature.
          if (z && zone.target && !is_bed_preheating() && zone.celsius < BED_MINTEMP) {
            SERIAL_ECHO_MSG("Bed zone ", z, " MINTEMP");
            MINTEMP_ERROR(H_BED, zone.celsius);
          }
        #endif

        #if HEATER_IDLE_HANDLER
          if (heater_idle[IDLE_INDEX_BED].timed_out) {
            zone.soft_pwm_amount = 0;
            extDigitalWrite(_zone_heater_pins[z], ENABLED(HEATER_BED_INVERTING));
            continue;
          }
        #endif

        // Full power for a zone being heated during PREHEAT_TIME_BED_MS, as for a single bed
        if (is_bed_preheating() && zone.target) {
          zone.soft_pwm_amount = MAX_BED_POWER >> 1;
          continue;
        }

        #if ENABLED(PIDTEMPBED)
          zone.soft_pwm_amount = WITHIN(zone.celsius, BED_MINTEMP, BED_MAXTEMP)
            ? (int)get_pid_output_bed(z) >> 1 : 0;
        #else
          if (!WITHIN(zone.celsius, BED_MINTEMP, BED_MAXTEMP)) {
            zone.soft_pwm_amount = 0;
            extDigitalWrite(_zone_heater_pins[z], ENABLED(HEATER_BED_INVERTING));
            continue;
          }
          if (!bang_due) continue;
          #if ENABLED(BED_LIMIT_SWITCHING)
            if (zone.is_above_target(BED_LIMIT_HYSTERESIS)) zone.soft_pwm_amount = 0;
            else if (zone.is_below_target(BED_LIMIT_HYSTERESIS)) zone.soft_pwm_amount = MAX_BED_POWER >> 1;
          #else
            zone.soft_pwm_amount = zone.is_below_target() ? MAX_BED_POWER >> 1 : 0;
          #endif
        #endif
      }

      // Per-zone thermal runaway — one state machine per zone
      #if ENABLED(THERMAL_PROTECTION_BED)
        for (uint8_t z = 0; z < BED_ZONES_COUNT; z++)
          tr_state_machine_bed[z].run(temp_bed[z].celsius, temp_bed[z].target, H_BED, THERMAL_PROTECTION_BED_PERIOD, THERMAL_PROTECTION_BED_HYSTERESIS);
      #endif

      // Per-zone heating watchdog
      #if WATCH_BED
        for (uint8_t z = 0; z < BED_ZONES_COUNT; z++) {
          if (watch_bed_zone[z].elapsed(ms)) {
            if (watch_bed_zone[z].check(temp_bed[z].celsius))
              watch_bed_zone[z].restart(temp_bed[z].celsius, temp_bed[z].target);
            else {
              SERIAL_ECHO_MSG("Bed zone ", z, " heating failed");
              TERN_(DWIN_CREALITY_LCD, dwinPopupTemperature(0));
              TERN_(EXTENSIBLE_UI, ExtUI::onHeatingError(H_BED));
              _TEMP_ERROR(H_BED, FPSTR(str_t_heating_failed), MSG_ERR_HEATING_FAILED, temp_bed[z].celsius);
            }
          }
        }
      #endif

      return;
    }
    #endif // HAS_BED_ZONES

    #if ENABLED(THERMAL_PROTECTION_BED)
    {
      const auto deg = degBed();
      if (deg > BED_MAXTEMP) {
        TERN_(SOVOL_SV06_RTS, rts.gotoPageBeep(ID_KillBadTemp_L, ID_KillBadTemp_D));
        TERN_(CREALITY_RTS, RTS_Error(Error_08));
        MAXTEMP_ERROR(H_BED, deg);
      }
    }
    #endif

    #if WATCH_BED && !HAS_BED_ZONES
    {
      // Make sure temperature is increasing
      if (watch_bed.elapsed(ms)) {              // Time to check the bed?
        const auto deg = degBed();
        if (watch_bed.check(deg))               // Increased enough?
          start_watching_bed();                 // If temp reached, turn off elapsed check
        else {
          TERN_(SOVOL_SV06_RTS, rts.gotoPageBeep(ID_KillHeat_L, ID_KillHeat_D));
          TERN_(CREALITY_RTS, RTS_Error(Error_10));
          TERN_(DWIN_CREALITY_LCD, dwinPopupTemperature(0));
          TERN_(EXTENSIBLE_UI, ExtUI::onHeatingError(H_BED));
          _TEMP_ERROR(H_BED, FPSTR(str_t_heating_failed), MSG_ERR_HEATING_FAILED, deg);
        }
      }
    }
    #endif // WATCH_BED && !HAS_BED_ZONES

    #if ALL(PROBING_HEATERS_OFF, BED_LIMIT_SWITCHING)
      #define PAUSE_CHANGE_REQD 1
    #endif

    #if PAUSE_CHANGE_REQD
      static bool last_pause_state;
    #endif

    #if !HAS_BED_ZONES
      do { // 'break' out of this block

        #if DISABLED(PIDTEMPBED)
          static MTimeout24 bed_check_timer;
          if (bed_check_timer.pending()
            && TERN1(PAUSE_CHANGE_REQD, paused_for_probing == last_pause_state)
          ) break;
          bed_check_timer.start(BED_CHECK_INTERVAL, ms);
          TERN_(PAUSE_CHANGE_REQD, last_pause_state = paused_for_probing);
        #endif

        TERN_(HEATER_IDLE_HANDLER, heater_idle[IDLE_INDEX_BED].update(ms));

        #if ENABLED(THERMAL_PROTECTION_BED)
          tr_state_machine[RUNAWAY_IND_BED].run(temp_bed.celsius, temp_bed.target, H_BED, THERMAL_PROTECTION_BED_PERIOD, THERMAL_PROTECTION_BED_HYSTERESIS);
        #endif

        #if HEATER_IDLE_HANDLER
          const bool bed_timed_out = heater_idle[IDLE_INDEX_BED].timed_out;
          if (bed_timed_out) {
            temp_bed.soft_pwm_amount = 0;
            if (DISABLED(PIDTEMPBED)) WRITE_HEATER_BED(LOW);
          }
        #else
          constexpr bool bed_timed_out = false;
        #endif

        if (bed_timed_out) break;

        if (is_bed_preheating()) {
          temp_bed.soft_pwm_amount = MAX_BED_POWER >> 1;
          break;
        }

        #if ENABLED(PIDTEMPBED)

          //
          // PID Bed Heating
          //
          temp_bed.soft_pwm_amount = WITHIN(temp_bed.celsius, BED_MINTEMP, BED_MAXTEMP) ? static_cast<int>(get_pid_output_bed()) >> 1 : 0;

        #else // !PIDTEMPBED

          //
          // Range-limited "bang-bang" bed heating
          //

          // Bed Off if the current bed temperature is outside the allowed range
          if (!WITHIN(temp_bed.celsius, BED_MINTEMP, BED_MAXTEMP)) {
            temp_bed.soft_pwm_amount = 0;
            WRITE_HEATER_BED(LOW);
            break;
          }

          #if ENABLED(PELTIER_BED)
            /**
             * Peltier bang-bang maintains max bed power but changes
             * current direction to switch between heating/cooling.
             */
            if (temp_bed.target && temp_bed.is_above_target(BED_LIMIT_HYSTERESIS)) { // Fast Cooling
              temp_bed.soft_pwm_amount = MAX_BED_POWER;
              temp_bed.peltier_dir_heating = false;
            }
            else if (temp_bed.is_below_target(BED_LIMIT_HYSTERESIS)) {  // Heating
              temp_bed.soft_pwm_amount = MAX_BED_POWER;
              temp_bed.peltier_dir_heating = true;
            }
            else
              temp_bed.soft_pwm_amount = 0;                             // Off (ambient cooling)

          #else // !PELTIER_BED

            #if ENABLED(BED_LIMIT_SWITCHING)
              if (temp_bed.is_above_target(BED_LIMIT_HYSTERESIS))       // Cooling (implicit off)
                temp_bed.soft_pwm_amount = 0;
              else if (temp_bed.is_below_target(BED_LIMIT_HYSTERESIS))  // Heating
                temp_bed.soft_pwm_amount = MAX_BED_POWER >> 1;
            #else                                                 // Not bed limit switching
              temp_bed.soft_pwm_amount = temp_bed.is_below_target() ? MAX_BED_POWER >> 1 : 0;
            #endif

          #endif // !PELTIER_BED

        #endif // !PIDTEMPBED

      } while (false);
    #endif // !HAS_BED_ZONES
  }

#endif // HAS_HEATED_BED

#if HAS_HEATED_CHAMBER

  /**
   * Manage Heated Chamber Temperature
   * @brief Task for managing the heated chamber, called from Temperature::task()
   * @param ms Current Time
   */
  void Temperature::manage_heated_chamber(const millis_t &ms) {

    #ifndef CHAMBER_CHECK_INTERVAL
      #define CHAMBER_CHECK_INTERVAL 1000UL
    #endif

    #if ENABLED(THERMAL_PROTECTION_CHAMBER)
    {
      const auto deg = degChamber();
      if (deg > CHAMBER_MAXTEMP) MAXTEMP_ERROR(H_CHAMBER, deg);
    }
    #endif

    #if WATCH_CHAMBER
    {
      // Make sure temperature is increasing
      if (watch_chamber.elapsed(ms)) {          // Time to check the chamber?
        const auto deg = degChamber();
        if (watch_chamber.check(deg))           // Increased enough? Error below.
          start_watching_chamber();             // If temp reached, turn off elapsed check.
        else
          _TEMP_ERROR(H_CHAMBER, FPSTR(str_t_heating_failed), MSG_ERR_HEATING_FAILED, deg);
      }
    }
    #endif

    #if ANY(CHAMBER_FAN, CHAMBER_VENT) || DISABLED(PIDTEMPCHAMBER)
      static bool flag_chamber_excess_heat; // = false
    #endif

    #if ANY(CHAMBER_FAN, CHAMBER_VENT)
      static bool flag_chamber_off; // = false

      if (temp_chamber.target > CHAMBER_MINTEMP) {
        flag_chamber_off = false;

        #if ENABLED(CHAMBER_FAN)
          int16_t fan_chamber_pwm;
          #if CHAMBER_FAN_MODE == 0
            fan_chamber_pwm = CHAMBER_FAN_BASE;
          #elif CHAMBER_FAN_MODE == 1
            fan_chamber_pwm = temp_chamber.is_above_target() ? (CHAMBER_FAN_BASE) + (CHAMBER_FAN_FACTOR) * (temp_chamber.celsius - temp_chamber.target) : 0;
          #elif CHAMBER_FAN_MODE == 2
            fan_chamber_pwm = (CHAMBER_FAN_BASE) + (CHAMBER_FAN_FACTOR) * ABS(temp_chamber.celsius - temp_chamber.target);
            if (temp_chamber.soft_pwm_amount) fan_chamber_pwm += (CHAMBER_FAN_FACTOR) * 2;
          #elif CHAMBER_FAN_MODE == 3
            fan_chamber_pwm = (CHAMBER_FAN_BASE) + _MAX((CHAMBER_FAN_FACTOR) * (temp_chamber.celsius - temp_chamber.target), 0);
          #endif
          NOMORE(fan_chamber_pwm, 255);
          set_fan_speed(CHAMBER_FAN_INDEX, fan_chamber_pwm);
        #endif

        #if ENABLED(CHAMBER_VENT)
          #ifndef MIN_COOLING_SLOPE_TIME_CHAMBER_VENT
            #define MIN_COOLING_SLOPE_TIME_CHAMBER_VENT 20
          #endif
          #ifndef MIN_COOLING_SLOPE_DEG_CHAMBER_VENT
            #define MIN_COOLING_SLOPE_DEG_CHAMBER_VENT 1.5
          #endif
          if (!flag_chamber_excess_heat && temp_chamber.is_above_target(HIGH_EXCESS_HEAT_LIMIT)) {
            // Open vent after MIN_COOLING_SLOPE_TIME_CHAMBER_VENT seconds if the
            // temperature didn't drop at least MIN_COOLING_SLOPE_DEG_CHAMBER_VENT
            if (cool_check_timer.elapsed(ms)) {
              if (temp_chamber.celsius - old_temp > MIN_COOLING_SLOPE_DEG_CHAMBER_VENT)
                flag_chamber_excess_heat = true; // the bed is heating the chamber too much
              cool_check_timer.start(SEC_TO_MS(MIN_COOLING_SLOPE_TIME_CHAMBER_VENT), ms);
              old_temp = temp_chamber.celsius;
            }
          }
          else {
            cool_check_timer.cancel();
            old_temp = 9999;
          }
          if (flag_chamber_excess_heat && temp_chamber.is_above_target(LOW_EXCESS_HEAT_LIMIT))
            flag_chamber_excess_heat = false;
        #endif
      }
      else if (!flag_chamber_off) {
        #if ENABLED(CHAMBER_FAN)
          flag_chamber_off = true;
          set_fan_speed(CHAMBER_FAN_INDEX, 0);
        #endif
        #if ENABLED(CHAMBER_VENT)
          flag_chamber_excess_heat = false;
          servo[CHAMBER_VENT_SERVO_NR].move(90);
        #endif
      }
    #endif

    #if ENABLED(PIDTEMPCHAMBER)
      // PIDTEMPCHAMBER doesn't support a CHAMBER_VENT yet.
      temp_chamber.soft_pwm_amount = WITHIN(temp_chamber.celsius, CHAMBER_MINTEMP, CHAMBER_MAXTEMP) ? static_cast<int>(get_pid_output_chamber()) >> 1 : 0;
    #else
      static MTimeout24 chamber_check_timer;
      if (chamber_check_timer.elapsed(ms)) {
        chamber_check_timer.start(CHAMBER_CHECK_INTERVAL, ms);

        if (WITHIN(temp_chamber.celsius, CHAMBER_MINTEMP, CHAMBER_MAXTEMP)) {
          if (flag_chamber_excess_heat) {
            temp_chamber.soft_pwm_amount = 0;
            #if ENABLED(CHAMBER_VENT)
              if (!flag_chamber_off) servo[CHAMBER_VENT_SERVO_NR].move(temp_chamber.is_below_target() ? 0 : 90);
            #endif
          }
          else {
            #if ENABLED(CHAMBER_LIMIT_SWITCHING)
              if (temp_chamber.is_above_target(CHAMBER_LIMIT_HYSTERESIS))
                temp_chamber.soft_pwm_amount = 0;
              else if (temp_chamber.is_below_target(CHAMBER_LIMIT_HYSTERESIS))
                temp_chamber.soft_pwm_amount = (MAX_CHAMBER_POWER) >> 1;
            #else
              temp_chamber.soft_pwm_amount = temp_chamber.is_below_target() ? (MAX_CHAMBER_POWER) >> 1 : 0;
            #endif
            #if ENABLED(CHAMBER_VENT)
              if (!flag_chamber_off) servo[CHAMBER_VENT_SERVO_NR].move(0);
            #endif
          }
        }
        else {
          temp_chamber.soft_pwm_amount = 0;
          WRITE_HEATER_CHAMBER(LOW);
        }
     }
     #if ENABLED(THERMAL_PROTECTION_CHAMBER)
       tr_state_machine[RUNAWAY_IND_CHAMBER].run(temp_chamber.celsius, temp_chamber.target, H_CHAMBER, THERMAL_PROTECTION_CHAMBER_PERIOD, THERMAL_PROTECTION_CHAMBER_HYSTERESIS);
     #endif
   #endif
  }

#endif // HAS_HEATED_CHAMBER

#if HAS_COOLER

  /**
   * Manage Heated Cooler Temperature
   * @brief Task for managing the cooler, called from Temperature::task()
   * @param ms Current Time
   */
  void Temperature::manage_cooler(const millis_t &ms) {

    #ifndef COOLER_CHECK_INTERVAL
      #define COOLER_CHECK_INTERVAL 2000UL
    #endif

    #if ENABLED(THERMAL_PROTECTION_COOLER)
    {
      const auto deg = degCooler();
      if (deg > COOLER_MAXTEMP) MAXTEMP_ERROR(H_COOLER, deg);
    }
    #endif

    #if WATCH_COOLER
      // Make sure temperature is decreasing
      if (watch_cooler.elapsed(ms)) {             // Time to check the cooler?
        const auto deg = degCooler();
        if (deg > watch_cooler.target)            // Failed to decrease enough?
          _TEMP_ERROR(H_COOLER, GET_TEXT_F(MSG_ERR_COOLING_FAILED), MSG_ERR_COOLING_FAILED, deg);
        else
          start_watching_cooler();                // Start again if the target is still far off
      }
    #endif

    static bool flag_cooler_state; // = false

    if (cooler.enabled) {
      flag_cooler_state = true; // Used to allow M106 fan control when cooler is disabled
      if (temp_cooler.target == 0) temp_cooler.target = COOLER_MIN_TARGET;
      static MTimeout24 cooler_check_timer;
      if (cooler_check_timer.elapsed(ms)) {
        cooler_check_timer.start(COOLER_CHECK_INTERVAL, ms);
        if (temp_cooler.is_above_target()) { // too warm?
          temp_cooler.soft_pwm_amount = MAX_COOLER_POWER;
          #if ENABLED(COOLER_FAN)
            const int16_t fan_cooler_pwm = (COOLER_FAN_BASE) + (COOLER_FAN_FACTOR) * ABS(temp_cooler.celsius - temp_cooler.target);
            set_fan_speed(COOLER_FAN_INDEX, _MIN(fan_cooler_pwm, 255)); // Set cooler fan pwm
          #endif
        }
        else {
          temp_cooler.soft_pwm_amount = 0;
          #if ENABLED(COOLER_FAN)
            set_fan_speed(COOLER_FAN_INDEX, temp_cooler.is_above_target(-2) ? COOLER_FAN_BASE : 0);
          #endif
          WRITE_HEATER_COOLER(LOW);
        }
      }
    }
    else {
      temp_cooler.soft_pwm_amount = 0;
      if (flag_cooler_state) {
        flag_cooler_state = false;
        set_fan_speed(COOLER_FAN_INDEX, 0);
      }
      WRITE_HEATER_COOLER(LOW);
    }

    #if ENABLED(THERMAL_PROTECTION_COOLER)
      tr_state_machine[RUNAWAY_IND_COOLER].run(temp_cooler.celsius, temp_cooler.target, H_COOLER, THERMAL_PROTECTION_COOLER_PERIOD, THERMAL_PROTECTION_COOLER_HYSTERESIS);
    #endif
  }

#endif // HAS_COOLER

/**
 * Manage heating activities for extruder hot-ends and a heated bed
 *  - Acquire updated temperature readings
 *    - Also resets the watchdog timer
 *  - Invoke thermal runaway protection
 *  - Manage extruder auto-fan
 *  - Apply filament width to the extrusion rate (may move)
 *  - Update the heated bed PID output value
 */
void Temperature::task() {
  if (marlin.is(MF_INITIALIZING)) return hal.watchdog_refresh(); // If Marlin isn't started, at least reset the watchdog!

  static bool no_reentry = false;  // Prevent recursion
  if (no_reentry) {
    // loud_kill() parks nozzle from inside task(), so keep watchdog fed until it halts
    if (marlin.is(MF_KILLED)) hal.watchdog_refresh();
    return;
  }
  REMEMBER(mh, no_reentry, true);

  #if ENABLED(EMERGENCY_PARSER)
    if (emergency_parser.killed_by_M112) gcode.M112();

    if (emergency_parser.quickstop_by_M410) {
      emergency_parser.quickstop_by_M410 = false; // quickstop_stepper may call idle so clear this now!
      gcode.M410();
    }

    #if HAS_MEDIA
      if (emergency_parser.sd_abort_by_M524) { // Abort SD print immediately
        emergency_parser.sd_abort_by_M524 = false;
        card.flag.abort_sd_printing = true;
        gcode.M524();
      }
    #endif
  #endif

  TERN_(HAS_ADS1115, update_ads1115());

  if (!updateTemperaturesIfReady()) return; // Will also reset the watchdog if temperatures are ready

  #if DISABLED(IGNORE_THERMOCOUPLE_ERRORS)
    #if TEMP_SENSOR_IS_MAX_TC(0)
    {
      const auto deg = degHotend(0);
      if (deg > _MIN(HEATER_0_MAXTEMP, TEMP_SENSOR_0_MAX_TC_TMAX - 1.00f)) MAXTEMP_ERROR(H_E0, deg);
      if (deg < _MAX(HEATER_0_MINTEMP, TEMP_SENSOR_0_MAX_TC_TMIN + 0.01f)) MINTEMP_ERROR(H_E0, deg);
    }
    #endif
    #if TEMP_SENSOR_IS_MAX_TC(1)
    {
      const auto deg = degHotend(1);
      if (deg > _MIN(HEATER_1_MAXTEMP, TEMP_SENSOR_1_MAX_TC_TMAX - 1.00f)) MAXTEMP_ERROR(H_E1, deg);
      if (deg < _MAX(HEATER_1_MINTEMP, TEMP_SENSOR_1_MAX_TC_TMIN + 0.01f)) MINTEMP_ERROR(H_E1, deg);
    }
    #endif
    #if TEMP_SENSOR_IS_MAX_TC(2)
    {
      const auto deg = degHotend(2);
      if (deg > _MIN(HEATER_2_MAXTEMP, TEMP_SENSOR_2_MAX_TC_TMAX - 1.00f)) MAXTEMP_ERROR(H_E2, deg);
      if (deg < _MAX(HEATER_2_MINTEMP, TEMP_SENSOR_2_MAX_TC_TMIN + 0.01f)) MINTEMP_ERROR(H_E2, deg);
    }
    #endif
    #if TEMP_SENSOR_IS_MAX_TC(REDUNDANT)
    {
      const auto deg = degRedundant();
      if (deg > TEMP_SENSOR_REDUNDANT_MAX_TC_TMAX - 1.00f) MAXTEMP_ERROR(H_REDUNDANT, deg);
      if (deg < TEMP_SENSOR_REDUNDANT_MAX_TC_TMIN + 0.01f) MINTEMP_ERROR(H_REDUNDANT, deg);
    }
    #endif
    #if TEMP_SENSOR_IS_MAX_TC(BED)
    {
      const auto deg = degBed();
      if (deg > _MIN(BED_MAXTEMP, TEMP_SENSOR_BED_MAX_TC_TMAX - 1.00f)) MAXTEMP_ERROR(H_BED, deg);
      if (deg < _MAX(BED_MINTEMP, TEMP_SENSOR_BED_MAX_TC_TMIN + 0.01f)) MINTEMP_ERROR(H_BED, deg);
    }
    #endif
  #endif

  const millis_t ms = millis();

  // Handle Hotend Temp Errors, Heating Watch, etc.
  TERN_(HAS_HOTEND, manage_hotends(ms));

  #if HAS_TEMP_REDUNDANT
  {
    const auto deg = degRedundant();
    // Make sure measured temperatures are close together
    if (ABS(degRedundantTarget() - deg) > TEMP_SENSOR_REDUNDANT_MAX_DIFF)
      _TEMP_ERROR(HEATER_ID(TEMP_SENSOR_REDUNDANT_TARGET), F(STR_REDUNDANCY), MSG_ERR_REDUNDANT_TEMP, deg);
  }
  #endif

  // Manage extruder auto fans and/or read fan tachometers
  TERN_(HAS_FAN_LOGIC, manage_extruder_fans(ms));

  /**
   * Dynamically set the volumetric multiplier based
   * on the delayed Filament Width measurement.
   */
  TERN_(FILAMENT_WIDTH_SENSOR, filwidth.update_volumetric());

  // Handle Bed Temp Errors, Heating Watch, etc.
  TERN_(HAS_HEATED_BED, manage_heated_bed(ms));

  // Handle Heated Chamber Temp Errors, Heating Watch, etc.
  TERN_(HAS_HEATED_CHAMBER, manage_heated_chamber(ms));

  // Handle Cooler Temp Errors, Cooling Watch, etc.
  TERN_(HAS_COOLER, manage_cooler(ms));

  #if ENABLED(LASER_COOLANT_FLOW_METER)
    cooler.flowmeter_task(ms);
    #if ENABLED(FLOWMETER_SAFETY)
      if (cooler.check_flow_too_low()) {
        TERN_(HAS_DISPLAY, if (cutter.enabled()) ui.flow_fault());
        cutter.disable();
        cutter.cutter_mode = CUTTER_MODE_ERROR;   // Immediately kill stepper inline power output
      }
    #endif
  #endif

  UNUSED(ms);
}

/**
 * Bisect search for the range of the 'raw' value, then interpolate
 * proportionally between the under and over values.
 */
#define SCAN_THERMISTOR_TABLE(TBL,LEN) do{                                \
  uint8_t l = 0, r = LEN, m;                                              \
  for (;;) {                                                              \
    m = (l + r) >> 1;                                                     \
    if (!m) return celsius_t(pgm_read_word(&TBL[0].celsius));             \
    if (m == l || m == r) return celsius_t(pgm_read_word(&TBL[LEN-1].celsius)); \
    raw_adc_t v00 = pgm_read_word(&TBL[m-1].value),                       \
              v10 = pgm_read_word(&TBL[m-0].value);                       \
         if (raw < v00) r = m;                                            \
    else if (raw > v10) l = m;                                            \
    else {                                                                \
      const celsius_t v01 = celsius_t(pgm_read_word(&TBL[m-1].celsius)),  \
                      v11 = celsius_t(pgm_read_word(&TBL[m-0].celsius));  \
      return v01 + (raw - v00) * float(v11 - v01) / float(v10 - v00);     \
    }                                                                     \
  }                                                                       \
}while(0)

#if HAS_USER_THERMISTORS

  user_thermistor_t Temperature::user_thermistor[USER_THERMISTORS]; // Initialized by settings.load

  void Temperature::reset_user_thermistors() {
    user_thermistor_t default_user_thermistor[USER_THERMISTORS] = {
      #if TEMP_SENSOR_0_IS_CUSTOM
        { true, HOTEND0_SH_C_COEFF, 0, HOTEND0_PULLUP_RESISTOR_OHMS, HOTEND0_RESISTANCE_25C_OHMS, 0, 0, HOTEND0_BETA, 0 },
      #endif
      #if TEMP_SENSOR_1_IS_CUSTOM
        { true, HOTEND1_SH_C_COEFF, 0, HOTEND1_PULLUP_RESISTOR_OHMS, HOTEND1_RESISTANCE_25C_OHMS, 0, 0, HOTEND1_BETA, 0 },
      #endif
      #if TEMP_SENSOR_2_IS_CUSTOM
        { true, HOTEND2_SH_C_COEFF, 0, HOTEND2_PULLUP_RESISTOR_OHMS, HOTEND2_RESISTANCE_25C_OHMS, 0, 0, HOTEND2_BETA, 0 },
      #endif
      #if TEMP_SENSOR_3_IS_CUSTOM
        { true, HOTEND3_SH_C_COEFF, 0, HOTEND3_PULLUP_RESISTOR_OHMS, HOTEND3_RESISTANCE_25C_OHMS, 0, 0, HOTEND3_BETA, 0 },
      #endif
      #if TEMP_SENSOR_4_IS_CUSTOM
        { true, HOTEND4_SH_C_COEFF, 0, HOTEND4_PULLUP_RESISTOR_OHMS, HOTEND4_RESISTANCE_25C_OHMS, 0, 0, HOTEND4_BETA, 0 },
      #endif
      #if TEMP_SENSOR_5_IS_CUSTOM
        { true, HOTEND5_SH_C_COEFF, 0, HOTEND5_PULLUP_RESISTOR_OHMS, HOTEND5_RESISTANCE_25C_OHMS, 0, 0, HOTEND5_BETA, 0 },
      #endif
      #if TEMP_SENSOR_6_IS_CUSTOM
        { true, HOTEND6_SH_C_COEFF, 0, HOTEND6_PULLUP_RESISTOR_OHMS, HOTEND6_RESISTANCE_25C_OHMS, 0, 0, HOTEND6_BETA, 0 },
      #endif
      #if TEMP_SENSOR_7_IS_CUSTOM
        { true, HOTEND7_SH_C_COEFF, 0, HOTEND7_PULLUP_RESISTOR_OHMS, HOTEND7_RESISTANCE_25C_OHMS, 0, 0, HOTEND7_BETA, 0 },
      #endif
      #if TEMP_SENSOR_BED_IS_CUSTOM
        { true, BED_SH_C_COEFF, 0, BED_PULLUP_RESISTOR_OHMS, BED_RESISTANCE_25C_OHMS, 0, 0, BED_BETA, 0 },
      #endif
      #if TEMP_SENSOR_CHAMBER_IS_CUSTOM
        { true, CHAMBER_SH_C_COEFF, 0, CHAMBER_PULLUP_RESISTOR_OHMS, CHAMBER_RESISTANCE_25C_OHMS, 0, 0, CHAMBER_BETA, 0 },
      #endif
      #if TEMP_SENSOR_COOLER_IS_CUSTOM
        { true, COOLER_SH_C_COEFF, 0, COOLER_PULLUP_RESISTOR_OHMS, COOLER_RESISTANCE_25C_OHMS, 0, 0, COOLER_BETA, 0 },
      #endif
      #if TEMP_SENSOR_PROBE_IS_CUSTOM
        { true, PROBE_SH_C_COEFF, 0, PROBE_PULLUP_RESISTOR_OHMS, PROBE_RESISTANCE_25C_OHMS, 0, 0, PROBE_BETA, 0 },
      #endif
      #if TEMP_SENSOR_BOARD_IS_CUSTOM
        { true, BOARD_SH_C_COEFF, 0, BOARD_PULLUP_RESISTOR_OHMS, BOARD_RESISTANCE_25C_OHMS, 0, 0, BOARD_BETA, 0 },
      #endif
      #if TEMP_SENSOR_REDUNDANT_IS_CUSTOM
        { true, REDUNDANT_SH_C_COEFF, 0, REDUNDANT_PULLUP_RESISTOR_OHMS, REDUNDANT_RESISTANCE_25C_OHMS, 0, 0, REDUNDANT_BETA, 0 },
      #endif
    };
    COPY(user_thermistor, default_user_thermistor);
  }

  void Temperature::M305_report(const uint8_t t_index, const bool forReplay/*=true*/) {
    TERN_(MARLIN_SMALL_BUILD, return);

    gcode.report_heading_etc(forReplay, F(STR_USER_THERMISTORS));
    SERIAL_ECHOPGM("  M305 P", AS_DIGIT(t_index));

    const user_thermistor_t &t = user_thermistor[t_index];

    SERIAL_ECHO(
      F(" R"), p_float_t(t.series_res, 1), FPSTR(SP_T_STR), p_float_t(t.res_25, 1),
      FPSTR(SP_B_STR), p_float_t(t.beta, 1), FPSTR(SP_C_STR), p_float_t(t.sh_c_coeff, 9),
      F(" ; ")
    );
    SERIAL_ECHOLN(
      TERN_(TEMP_SENSOR_0_IS_CUSTOM, t_index == CTI_HOTEND_0 ? F("HOTEND 0") :)
      TERN_(TEMP_SENSOR_1_IS_CUSTOM, t_index == CTI_HOTEND_1 ? F("HOTEND 1") :)
      TERN_(TEMP_SENSOR_2_IS_CUSTOM, t_index == CTI_HOTEND_2 ? F("HOTEND 2") :)
      TERN_(TEMP_SENSOR_3_IS_CUSTOM, t_index == CTI_HOTEND_3 ? F("HOTEND 3") :)
      TERN_(TEMP_SENSOR_4_IS_CUSTOM, t_index == CTI_HOTEND_4 ? F("HOTEND 4") :)
      TERN_(TEMP_SENSOR_5_IS_CUSTOM, t_index == CTI_HOTEND_5 ? F("HOTEND 5") :)
      TERN_(TEMP_SENSOR_6_IS_CUSTOM, t_index == CTI_HOTEND_6 ? F("HOTEND 6") :)
      TERN_(TEMP_SENSOR_7_IS_CUSTOM, t_index == CTI_HOTEND_7 ? F("HOTEND 7") :)
      TERN_(TEMP_SENSOR_BED_IS_CUSTOM, t_index == CTI_BED ? F("BED") :)
      TERN_(TEMP_SENSOR_CHAMBER_IS_CUSTOM, t_index == CTI_CHAMBER ? F("CHAMBER") :)
      TERN_(TEMP_SENSOR_COOLER_IS_CUSTOM, t_index == CTI_COOLER ? F("COOLER") :)
      TERN_(TEMP_SENSOR_PROBE_IS_CUSTOM, t_index == CTI_PROBE ? F("PROBE") :)
      TERN_(TEMP_SENSOR_BOARD_IS_CUSTOM, t_index == CTI_BOARD ? F("BOARD") :)
      TERN_(TEMP_SENSOR_REDUNDANT_IS_CUSTOM, t_index == CTI_REDUNDANT ? F("REDUNDANT") :)
      FSTR_P(nullptr)
    );
  }

  celsius_float_t Temperature::user_thermistor_to_deg_c(const uint8_t t_index, const raw_adc_t raw) {

    if (!WITHIN(t_index, 0, COUNT(user_thermistor) - 1)) return 25;

    user_thermistor_t &t = user_thermistor[t_index];
    if (t.pre_calc) { // Pre-calculate some variables
      t.pre_calc     = false;
      t.res_25_recip = 1.0f / t.res_25;
      t.res_25_log   = logf(t.res_25);
      t.beta_recip   = 1.0f / t.beta;
      t.sh_alpha     = RECIPROCAL(THERMISTOR_RESISTANCE_NOMINAL_C - (THERMISTOR_ABS_ZERO_C))
                        - (t.beta_recip * t.res_25_log) - (t.sh_c_coeff * cu(t.res_25_log));
    }

    // Maximum ADC value .. take into account the over sampling
    constexpr raw_adc_t adc_max = MAX_RAW_THERMISTOR_VALUE;
    const raw_adc_t adc_raw = constrain(raw, 1, adc_max - 1); // Constrain to prevent divide-by-zero

    const float adc_inverse = (adc_max - adc_raw) - 0.5f,
                resistance = t.series_res * (adc_raw + 0.5f) / adc_inverse,
                log_resistance = logf(resistance);

    float value = t.sh_alpha;
    value += log_resistance * t.beta_recip;
    if (t.sh_c_coeff != 0)
      value += t.sh_c_coeff * cu(log_resistance);
    value = 1.0f / value;

    // Return degrees C (up to 999, as the LCD only displays 3 digits)
    return _MIN(value + THERMISTOR_ABS_ZERO_C, 999);
  }
#endif

#if ANY_THERMISTOR_IS(-1)
  // For a 5V input the AD595 returns a value scaled with 10mV per °C. (Minimum input voltage is 5V.)
  static constexpr celsius_float_t temp_ad595(const raw_adc_t raw) {
    return raw * (float(ADC_VREF_MV) * 0.1f) / float(HAL_ADC_RANGE) / (OVERSAMPLENR)
               * (TEMP_SENSOR_AD595_GAIN) + (TEMP_SENSOR_AD595_OFFSET);
  }
#endif

#if ANY_THERMISTOR_IS(-4)
  // For a 5V input the AD8495 returns a value scaled with 5mV per °C. (Minimum input voltage is 2.7V.)
  static constexpr celsius_float_t temp_ad8495(const raw_adc_t raw) {
    return raw * (float(ADC_VREF_MV) /  5.0f) / float(HAL_ADC_RANGE) / (OVERSAMPLENR)
               * (TEMP_SENSOR_AD8495_GAIN) + (TEMP_SENSOR_AD8495_OFFSET);
  }
#endif


#if ANY_THERMISTOR_IS(-18)

  // Conversion for ADS1118 in differential mode (K-type)
  // Each LSB bit ≈ 62.5 µV → ~1.5 °C (no calibration).
  // Adjustable with GAIN and OFFSET from Configuration_adv.h

  static constexpr celsius_float_t temp_ads1118(const uint8_t e) {
    celsius_float_t temp = 0;
    switch (e) {
      case 0:
        temp = thck_0.calcTempCelsius();
        //SERIAL_ECHO("temp ads1118: "); SERIAL_ECHOLN(temp);
        break;
      case 1:
        temp = thck_1.calcTempCelsius();
        break;
      default:
        temp = -14.0f; // Fallback to error temperature
        break;
    }
    return temp;
  }

#endif // ANY_THERMISTOR_IS(-18)

#if HAS_HOTEND
  // Derived from RepRap FiveD extruder::getTemperature()
  // For hot end temperature measurement.
  celsius_float_t Temperature::analog_to_celsius_hotend(const raw_adc_t raw, const uint8_t e) {
    //SERIAL_ECHOLN(e);
    if (e >= HOTENDS) {
      SERIAL_ERROR_START();
      SERIAL_ECHO(e);
      SERIAL_ECHOLNPGM(STR_INVALID_EXTRUDER_NUM);
      marlin.kill();
      return 0;
    }

    switch (e) {
      case 0:
        #if TEMP_SENSOR_0_IS_CUSTOM
          return user_thermistor_to_deg_c(CTI_HOTEND_0, raw);
        #elif TEMP_SENSOR_IS_MAX_TC(0)
          #if TEMP_SENSOR_0_IS_MAX31865
            return TERN(LIB_INTERNAL_MAX31865,
              max31865_0.temperature(raw),
              max31865_0.temperature(MAX31865_SENSOR_OHMS_0, MAX31865_CALIBRATION_OHMS_0)
            );
          #else
            return static_cast<int16_t>(raw) * 0.25f;
          #endif
        #elif TEMP_SENSOR_0_IS_AD595
          return temp_ad595(raw);
        #elif TEMP_SENSOR_0_IS_AD8495
          return temp_ad8495(raw);
        #elif TEMP_SENSOR_0_IS_ADS1118
          return temp_ads1118(e);
        #else
          break;
        #endif
      case 1:
        #if TEMP_SENSOR_1_IS_CUSTOM
          return user_thermistor_to_deg_c(CTI_HOTEND_1, raw);
        #elif TEMP_SENSOR_IS_MAX_TC(1)
          #if TEMP_SENSOR_0_IS_MAX31865
            return TERN(LIB_INTERNAL_MAX31865,
              max31865_1.temperature(raw),
              max31865_1.temperature(MAX31865_SENSOR_OHMS_1, MAX31865_CALIBRATION_OHMS_1)
            );
          #else
            return static_cast<int16_t>(raw) * 0.25f;
          #endif
        #elif TEMP_SENSOR_1_IS_AD595
          return temp_ad595(raw);
        #elif TEMP_SENSOR_1_IS_AD8495
          return temp_ad8495(raw);
        #elif TEMP_SENSOR_1_IS_ADS1118
          return temp_ads1118(e);
        #else
          break;
        #endif
      case 2:
        #if TEMP_SENSOR_2_IS_CUSTOM
          return user_thermistor_to_deg_c(CTI_HOTEND_2, raw);
        #elif TEMP_SENSOR_IS_MAX_TC(2)
          #if TEMP_SENSOR_0_IS_MAX31865
            return TERN(LIB_INTERNAL_MAX31865,
              max31865_2.temperature(raw),
              max31865_2.temperature(MAX31865_SENSOR_OHMS_2, MAX31865_CALIBRATION_OHMS_2)
            );
          #else
            return static_cast<int16_t>(raw) * 0.25f;
          #endif
        #elif TEMP_SENSOR_2_IS_AD595
          return temp_ad595(raw);
        #elif TEMP_SENSOR_2_IS_AD8495
          return temp_ad8495(raw);
        #else
          break;
        #endif
      case 3:
        #if TEMP_SENSOR_3_IS_CUSTOM
          return user_thermistor_to_deg_c(CTI_HOTEND_3, raw);
        #elif TEMP_SENSOR_3_IS_AD595
          return temp_ad595(raw);
        #elif TEMP_SENSOR_3_IS_AD8495
          return temp_ad8495(raw);
        #else
          break;
        #endif
      case 4:
        #if TEMP_SENSOR_4_IS_CUSTOM
          return user_thermistor_to_deg_c(CTI_HOTEND_4, raw);
        #elif TEMP_SENSOR_4_IS_AD595
          return temp_ad595(raw);
        #elif TEMP_SENSOR_4_IS_AD8495
          return temp_ad8495(raw);
        #else
          break;
        #endif
      case 5:
        #if TEMP_SENSOR_5_IS_CUSTOM
          return user_thermistor_to_deg_c(CTI_HOTEND_5, raw);
        #elif TEMP_SENSOR_5_IS_AD595
          return temp_ad595(raw);
        #elif TEMP_SENSOR_5_IS_AD8495
          return temp_ad8495(raw);
        #else
          break;
        #endif
      case 6:
        #if TEMP_SENSOR_6_IS_CUSTOM
          return user_thermistor_to_deg_c(CTI_HOTEND_6, raw);
        #elif TEMP_SENSOR_6_IS_AD595
          return temp_ad595(raw);
        #elif TEMP_SENSOR_6_IS_AD8495
          return temp_ad8495(raw);
        #else
          break;
        #endif
      case 7:
        #if TEMP_SENSOR_7_IS_CUSTOM
          return user_thermistor_to_deg_c(CTI_HOTEND_7, raw);
        #elif TEMP_SENSOR_7_IS_AD595
          return temp_ad595(raw);
        #elif TEMP_SENSOR_7_IS_AD8495
          return temp_ad8495(raw);
        #else
          break;
        #endif
      default: break;
    }

    #if HAS_HOTEND_THERMISTOR
      // Thermistor with conversion table?
      const temp_entry_t(*tt)[] = (temp_entry_t(*)[])(heater_ttbl_map[e]);
      SCAN_THERMISTOR_TABLE((*tt), heater_ttbllen_map[e]);
    #endif

    return 0;
  }
#endif // HAS_HOTEND

#if HAS_HEATED_BED
  // For bed temperature measurement.
  celsius_float_t Temperature::analog_to_celsius_bed(const raw_adc_t raw OPTARG(HAS_BED_ZONES, const uint8_t zone/*=0*/)) {
    #if TEMP_SENSOR_BED_IS_CUSTOM
      return user_thermistor_to_deg_c(CTI_BED, raw);
    #elif TEMP_SENSOR_IS_MAX_TC(BED)
      #if TEMP_SENSOR_BED_IS_MAX31865
        return TERN(LIB_INTERNAL_MAX31865,
          max31865_BED.temperature(raw),
          max31865_BED.temperature(MAX31865_SENSOR_OHMS_BED, MAX31865_CALIBRATION_OHMS_BED)
        );
      #else
        return static_cast<int16_t>(raw) * 0.25f;
      #endif
    #elif TEMP_SENSOR_BED_IS_THERMISTOR
      #if HAS_BED_ZONES
        const temp_entry_t(*tt)[] = (temp_entry_t(*)[])(zone_ttbl_map[zone]);
        SCAN_THERMISTOR_TABLE((*tt), zone_ttbllen_map[zone]);
      #else
        SCAN_THERMISTOR_TABLE(TEMPTABLE_BED, TEMPTABLE_BED_LEN);
      #endif
    #elif TEMP_SENSOR_BED_IS_AD595
      return temp_ad595(raw);
    #elif TEMP_SENSOR_BED_IS_AD8495
      return temp_ad8495(raw);
    #else
      UNUSED(raw);
      return 0;
    #endif
  }
#endif // HAS_HEATED_BED

#if HAS_TEMP_CHAMBER
  // For chamber temperature measurement.
  celsius_float_t Temperature::analog_to_celsius_chamber(const raw_adc_t raw) {
    #if TEMP_SENSOR_CHAMBER_IS_CUSTOM
      return user_thermistor_to_deg_c(CTI_CHAMBER, raw);
    #elif TEMP_SENSOR_CHAMBER_IS_THERMISTOR
      SCAN_THERMISTOR_TABLE(TEMPTABLE_CHAMBER, TEMPTABLE_CHAMBER_LEN);
    #elif TEMP_SENSOR_CHAMBER_IS_AD595
      return temp_ad595(raw);
    #elif TEMP_SENSOR_CHAMBER_IS_AD8495
      return temp_ad8495(raw);
    #else
      UNUSED(raw);
      return 0;
    #endif
  }
#endif // HAS_TEMP_CHAMBER

#if HAS_TEMP_COOLER
  // For cooler temperature measurement.
  celsius_float_t Temperature::analog_to_celsius_cooler(const raw_adc_t raw) {
    #if TEMP_SENSOR_COOLER_IS_CUSTOM
      return user_thermistor_to_deg_c(CTI_COOLER, raw);
    #elif TEMP_SENSOR_COOLER_IS_THERMISTOR
      SCAN_THERMISTOR_TABLE(TEMPTABLE_COOLER, TEMPTABLE_COOLER_LEN);
    #elif TEMP_SENSOR_COOLER_IS_AD595
      return temp_ad595(raw);
    #elif TEMP_SENSOR_COOLER_IS_AD8495
      return temp_ad8495(raw);
    #else
      UNUSED(raw);
      return 0;
    #endif
  }
#endif // HAS_TEMP_COOLER

#if HAS_TEMP_PROBE
  // For probe temperature measurement.
  celsius_float_t Temperature::analog_to_celsius_probe(const raw_adc_t raw) {
    #if TEMP_SENSOR_PROBE_IS_CUSTOM
      return user_thermistor_to_deg_c(CTI_PROBE, raw);
    #elif TEMP_SENSOR_PROBE_IS_THERMISTOR
      SCAN_THERMISTOR_TABLE(TEMPTABLE_PROBE, TEMPTABLE_PROBE_LEN);
    #elif TEMP_SENSOR_PROBE_IS_AD595
      return temp_ad595(raw);
    #elif TEMP_SENSOR_PROBE_IS_AD8495
      return temp_ad8495(raw);
    #else
      UNUSED(raw);
      return 0;
    #endif
  }
#endif // HAS_TEMP_PROBE

#if HAS_TEMP_BOARD
  // For motherboard temperature measurement.
  celsius_float_t Temperature::analog_to_celsius_board(const raw_adc_t raw) {
    #if TEMP_SENSOR_BOARD_IS_CUSTOM
      return user_thermistor_to_deg_c(CTI_BOARD, raw);
    #elif TEMP_SENSOR_BOARD_IS_THERMISTOR
      SCAN_THERMISTOR_TABLE(TEMPTABLE_BOARD, TEMPTABLE_BOARD_LEN);
    #elif TEMP_SENSOR_BOARD_IS_AD595
      return temp_ad595(raw);
    #elif TEMP_SENSOR_BOARD_IS_AD8495
      return temp_ad8495(raw);
    #else
      UNUSED(raw);
      return 0;
    #endif
  }
#endif // HAS_TEMP_BOARD

#if HAS_TEMP_SOC
  // For SoC temperature measurement.
  celsius_float_t Temperature::analog_to_celsius_soc(const raw_adc_t raw) {
    #ifndef TEMP_SOC_SENSOR
      #error "TEMP_SENSOR_SOC requires the TEMP_SOC_SENSOR(RAW) macro to be defined for your board."
      #define TEMP_SOC_SENSOR(...) 0
    #endif
    return TEMP_SOC_SENSOR(raw);
  }
#endif

#if HAS_TEMP_REDUNDANT
  // For redundant temperature measurement.
  celsius_float_t Temperature::analog_to_celsius_redundant(const raw_adc_t raw) {
    #if TEMP_SENSOR_REDUNDANT_IS_CUSTOM
      return user_thermistor_to_deg_c(CTI_REDUNDANT, raw);
    #elif TEMP_SENSOR_IS_MAX_TC(REDUNDANT) && REDUNDANT_TEMP_MATCH(SOURCE, E0)
      return TERN(TEMP_SENSOR_REDUNDANT_IS_MAX31865, max31865_0.temperature(raw), static_cast<int16_t>(raw) * 0.25f);
    #elif TEMP_SENSOR_IS_MAX_TC(REDUNDANT) && REDUNDANT_TEMP_MATCH(SOURCE, E1)
      return TERN(TEMP_SENSOR_REDUNDANT_IS_MAX31865, max31865_1.temperature(raw), static_cast<int16_t>(raw) * 0.25f);
    #elif TEMP_SENSOR_IS_MAX_TC(REDUNDANT) && REDUNDANT_TEMP_MATCH(SOURCE, E2)
      return TERN(TEMP_SENSOR_REDUNDANT_IS_MAX31865, max31865_2.temperature(raw), static_cast<int16_t>(raw) * 0.25f);
    #elif TEMP_SENSOR_REDUNDANT_IS_THERMISTOR
      SCAN_THERMISTOR_TABLE(TEMPTABLE_REDUNDANT, TEMPTABLE_REDUNDANT_LEN);
    #elif TEMP_SENSOR_REDUNDANT_IS_AD595
      return temp_ad595(raw);
    #elif TEMP_SENSOR_REDUNDANT_IS_AD8495
      return temp_ad8495(raw);
    #else
      UNUSED(raw);
      return 0;
    #endif
  }
#endif // HAS_TEMP_REDUNDANT

/**
 * Convert the raw sensor readings into actual Celsius temperatures and
 * validate raw temperatures. Bad readings generate min/maxtemp errors.
 *
 * The raw values are generated entirely in interrupt context, and this
 * method is called from normal context once 'raw_temps_ready' has been
 * set by update_raw_temperatures().
 *
 * The watchdog is dependent on this method. If 'raw_temps_ready' stops
 * being set by the interrupt so that this method is not called for over
 * 4 seconds then something has gone afoul and the machine will be reset.
 */
void Temperature::updateTemperaturesFromRawValues() {

  hal.watchdog_refresh(); // Reset because raw_temps_ready was set by the interrupt

  #if TEMP_SENSOR_IS_MAX_TC(0)
    temp_hotend[0].setraw(READ_MAX_TC(0));
  #endif
  #if TEMP_SENSOR_IS_MAX_TC(1)
    temp_hotend[1].setraw(READ_MAX_TC(1));
  #endif
  #if TEMP_SENSOR_IS_MAX_TC(2)
    temp_hotend[2].setraw(READ_MAX_TC(2));
  #endif
  #if TEMP_SENSOR_IS_MAX_TC(REDUNDANT)
    temp_redundant.setraw(READ_MAX_TC(HEATER_ID(TEMP_SENSOR_REDUNDANT_SOURCE)));
  #endif
  #if TEMP_SENSOR_IS_MAX_TC(BED)
    #if HAS_BED_ZONES
      temp_bed[0].setraw(read_max_tc_bed());
    #else
      temp_bed.setraw(read_max_tc_bed());
    #endif
  #endif

  // Read ADC ADS1118
  // Note: For ADS1118, we don't call setraw() because read_ads1118() returns int16_t
  // (differential measurement can be negative) but raw_adc_t is uint16_t.
  // Instead, the ThermocoupleK object (thck_0/thck_1) handles the conversion
  // internally, and analog_to_celsius_hotend() will retrieve the computed
  // temperature via thck_0.getThot(). This avoids type overflow and keeps
  // the conversion logic centralized and ISR-light.
  #if TEMP_SENSOR_IS_ADS(0, 1118)
    #warning "ADS1118 is selected for hotend 0"
    temp_hotend[0].setraw(READ_ADS(0));
    //SERIAL_ECHOPGM("ADS1118 Tcold=");
    //SERIAL_ECHO(thck_0.getTcold());
    //SERIAL_ECHOPGM(" Thot=");
    //SERIAL_ECHOLN(thck_0.getThot());
  #endif

  #if TEMP_SENSOR_IS_ADS(1, 1118)
    #warning "ADS1118 is selected for hotend 1"
    temp_hotend[1].setraw(READ_ADS(1));
    //SERIAL_ECHOPGM("ADS1118 Tcold=");
    //SERIAL_ECHO(thck_1.getTcold());
    //SERIAL_ECHOPGM(" Thot=");
    //SERIAL_ECHOLN(thck_1.getThot());
  #endif

  #if HAS_ADS1115
    #define ADS1115_RAW(N) ads1115.raw(ADS1115_CHANNEL_##N, uint32_t(MAX_RAW_THERMISTOR_VALUE) + 1)
    #if TEMP_SENSOR_0_IS_ADS1115
      temp_hotend[0].setraw(ADS1115_RAW(0));
    #endif
    #if TEMP_SENSOR_1_IS_ADS1115
      temp_hotend[1].setraw(ADS1115_RAW(1));
    #endif
    #if TEMP_SENSOR_2_IS_ADS1115
      temp_hotend[2].setraw(ADS1115_RAW(2));
    #endif
    #if TEMP_SENSOR_BED_IS_ADS1115
      temp_bed.setraw(ADS1115_RAW(BED));
    #endif
    #if TEMP_SENSOR_CHAMBER_IS_ADS1115
      temp_chamber.setraw(ADS1115_RAW(CHAMBER));
    #endif
  #endif

  #if HAS_HOTEND
    HOTEND_LOOP() temp_hotend[e].celsius = analog_to_celsius_hotend(rawHotendTemp(e), e);
  #endif

  #if HAS_HEATED_BED
    #if HAS_BED_ZONES
      for (uint8_t z = 0; z < BED_ZONES_COUNT; z++)
        temp_bed[z].celsius = analog_to_celsius_bed(rawBedTemp(z), z);
    #else
      temp_bed.celsius     = analog_to_celsius_bed(rawBedTemp());
    #endif
  #endif
  TERN_(HAS_TEMP_CHAMBER,   temp_chamber.celsius   = analog_to_celsius_chamber(rawChamberTemp()));
  TERN_(HAS_TEMP_COOLER,    temp_cooler.celsius    = analog_to_celsius_cooler(rawCoolerTemp()));
  TERN_(HAS_TEMP_PROBE,     temp_probe.celsius     = analog_to_celsius_probe(rawProbeTemp()));
  TERN_(HAS_TEMP_BOARD,     temp_board.celsius     = analog_to_celsius_board(rawBoardTemp()));
  TERN_(HAS_TEMP_SOC,       temp_soc.celsius       = analog_to_celsius_soc(rawSocTemp()));
  TERN_(HAS_TEMP_REDUNDANT, temp_redundant.celsius = analog_to_celsius_redundant(rawRedundantTemp()));

  TERN_(FILAMENT_WIDTH_SENSOR, filwidth.update_measured_mm());
  TERN_(HAS_POWER_MONITOR,     power_monitor.capture_values());

  #if HAS_HOTEND

    #define _TEMPDIR(N) (TEMP_SENSOR_IS_ANY_MAX_TC(N) || TEMP_SENSOR_IS_ADS(N,1118)) ? 0 : TEMPDIR(N),
    static constexpr int8_t temp_dir[HOTENDS] = { REPEAT(HOTENDS, _TEMPDIR) };

    HOTEND_LOOP() {
      const raw_adc_t r = rawHotendTemp(e);
      const bool neg = temp_dir[e] < 0, pos = temp_dir[e] > 0;
      if ((neg && r < temp_range[e].raw_max) || (pos && r > temp_range[e].raw_max))
        MAXTEMP_ERROR(e, temp_hotend[e].celsius);

      /**
      // DEBUG PREHEATING TIME
      SERIAL_ECHOLNPGM("\nExtruder = ", e, " Preheat On/Off = ", is_preheating(e));
      const float test_is_preheating = preheat_timer_hotend[HOTEND_INDEX].remaining() * 0.001f;
      if (test_is_preheating < 31) SERIAL_ECHOLNPGM("Extruder = ", e, " Preheat remaining time = ", test_is_preheating, "s", "\n");
      //*/

      const bool heater_on = temp_hotend[e].target > 0;
      if (heater_on && !is_hotend_preheating(e) && ((neg && r > temp_range[e].raw_min) || (pos && r < temp_range[e].raw_min))) {
        if (TERN1(MULTI_MAX_CONSECUTIVE_LOW_TEMP_ERR, ++consecutive_low_temperature_error[e] >= MAX_CONSECUTIVE_LOW_TEMPERATURE_ERROR_ALLOWED))
          MINTEMP_ERROR(e, temp_hotend[e].celsius);
      }
      else {
        TERN_(MULTI_MAX_CONSECUTIVE_LOW_TEMP_ERR, consecutive_low_temperature_error[e] = 0);
      }
    }

  #endif // HAS_HOTEND

  #if ENABLED(THERMAL_PROTECTION_BED)
    if (TP_CMP(BED, rawBedTemp(), temp_sensor_range_bed.raw_max))
      MAXTEMP_ERROR(H_BED, TERN(HAS_BED_ZONES, temp_bed[0].celsius, temp_bed.celsius));
    if (TERN(HAS_BED_ZONES, temp_bed[0].target, temp_bed.target) > 0 && !is_bed_preheating() && TP_CMP(BED, temp_sensor_range_bed.raw_min, rawBedTemp()))
      MINTEMP_ERROR(H_BED, TERN(HAS_BED_ZONES, temp_bed[0].celsius, temp_bed.celsius));
  #endif

  #if ALL(HAS_HEATED_CHAMBER, THERMAL_PROTECTION_CHAMBER)
    if (TP_CMP(CHAMBER, rawChamberTemp(), temp_sensor_range_chamber.raw_max))
      MAXTEMP_ERROR(H_CHAMBER, temp_chamber.celsius);
    if (temp_chamber.target > 0 && TP_CMP(CHAMBER, temp_sensor_range_chamber.raw_min, rawChamberTemp()))
      MINTEMP_ERROR(H_CHAMBER, temp_chamber.celsius);
  #endif

  #if ALL(HAS_COOLER, THERMAL_PROTECTION_COOLER)
    if (cutter.unitPower > 0 && TP_CMP(COOLER, rawCoolerTemp(), temp_sensor_range_cooler.raw_max))
      MAXTEMP_ERROR(H_COOLER, temp_cooler.celsius);
    if (TP_CMP(COOLER, temp_sensor_range_cooler.raw_min, rawCoolerTemp()))
      MINTEMP_ERROR(H_COOLER, temp_cooler.celsius);
  #endif

  #if ALL(HAS_TEMP_BOARD, THERMAL_PROTECTION_BOARD)
    if (TP_CMP(BOARD, rawBoardTemp(), temp_sensor_range_board.raw_max))
      MAXTEMP_ERROR(H_BOARD, temp_board.celsius);
    if (TP_CMP(BOARD, temp_sensor_range_board.raw_min, rawBoardTemp()))
      MINTEMP_ERROR(H_BOARD, temp_board.celsius);
  #endif

  #if ALL(HAS_TEMP_SOC, THERMAL_PROTECTION_SOC)
    if (TP_CMP(SOC, rawSocTemp(), maxtemp_raw_SOC)) MAXTEMP_ERROR(H_SOC, temp_soc.celsius);
  #endif

} // Temperature::updateTemperaturesFromRawValues

/**
 * Initialize the temperature manager
 *
 * The manager is implemented by periodic calls to task()
 *
 *  - Init (and disable) SPI thermocouples like MAX6675 and MAX31865
 *  - Disable RUMBA JTAG to accommodate a thermocouple extension
 *  - Read-enable thermistors with a read-enable pin
 *  - Init HEATER and COOLER pins for OUTPUT in OFF state
 *  - Init the FAN pins as PWM or OUTPUT
 *  - Init the SPI interface for SPI thermocouples
 *  - Init ADC according to the HAL
 *  - Set thermistor pins to analog inputs according to the HAL
 *  - Start the Temperature ISR timer
 *  - Init the AUTO FAN pins as PWM or OUTPUT
 *  - Wait 250ms for temperatures to settle
 *  - Init temp_range[], used for catching min/maxtemp
 */
void Temperature::init() {

  TERN_(PROBING_HEATERS_OFF, paused_for_probing = false);

  //#define TEMP_0_CS_PIN    79  // E6
  //#define TEMP_0_SCK_PIN   78  // E2
  //#define TEMP_0_MISO_PIN  80  // E7
  //#define TEMP_0_MOSI_PIN  84  // H2

  TERN_(HAS_ADS1115, ads1115.init());

  #if HAS_ADS1118
    ads1118.init(TEMP_0_CS_PIN, TEMP_0_MOSI_PIN, TEMP_0_MISO_PIN, TEMP_0_SCK_PIN); // Initialize the ADS1118, global instance
    ads1118.readConfig();
  #endif

  // ADS TC related macros
  #if TEMP_SENSOR_IS_ADS(0, 1118)
    #warning "ADS1118 is selected for temp 0"
    thck_0.init();
    //SERIAL_ECHOLNPGM("ADS1118 start initial conversion for Tcold...");
    thck_0.setTcold (ads1118.readInternalTemp());

    ads1118.current_config  = ads1118.config_ADC_SS_TEMP;
    ads1118.previous_config = ads1118.current_config;
    //SERIAL_ECHOPGM("ADS1118 Tcold: ");
    //SERIAL_ECHOLN(thck_0.getTcold());
    //ads1118.readConfig();
  #endif

  // Init (and disable) SPI thermocouples
  #if TEMP_SENSOR_IS_ANY_MAX_TC(0) && PIN_EXISTS(TEMP_0_CS)
    OUT_WRITE(TEMP_0_CS_PIN, HIGH);
  #endif
  #if TEMP_SENSOR_IS_ANY_MAX_TC(1) && PIN_EXISTS(TEMP_1_CS)
    OUT_WRITE(TEMP_1_CS_PIN, HIGH);
  #endif
  #if TEMP_SENSOR_IS_ANY_MAX_TC(2) && PIN_EXISTS(TEMP_2_CS)
    OUT_WRITE(TEMP_2_CS_PIN, HIGH);
  #endif

  // Setup objects for library-based polling of MAX TCs
  #if HAS_MAXTC_LIBRARIES
    #define _MAX31865_WIRES(n) MAX31865_##n##WIRE
    #define MAX31865_WIRES(n) _MAX31865_WIRES(n)

    #if TEMP_SENSOR_IS_MAX(0, 6675) && HAS_MAX6675_LIBRARY
      max6675_0.begin();
    #elif TEMP_SENSOR_IS_MAX(0, 31855) && HAS_MAX31855_LIBRARY
      max31855_0.begin();
    #elif TEMP_SENSOR_IS_MAX(0, 31865)
      max31865_0.begin(
        MAX31865_WIRES(MAX31865_SENSOR_WIRES_0) // MAX31865_2WIRE, MAX31865_3WIRE, MAX31865_4WIRE
        OPTARG(LIB_INTERNAL_MAX31865, MAX31865_SENSOR_OHMS_0, MAX31865_CALIBRATION_OHMS_0, MAX31865_WIRE_OHMS_0)
      );
    #endif

    #if TEMP_SENSOR_IS_MAX(1, 6675) && HAS_MAX6675_LIBRARY
      max6675_1.begin();
    #elif TEMP_SENSOR_IS_MAX(1, 31855) && HAS_MAX31855_LIBRARY
      max31855_1.begin();
    #elif TEMP_SENSOR_IS_MAX(1, 31865)
      max31865_1.begin(
        MAX31865_WIRES(MAX31865_SENSOR_WIRES_1) // MAX31865_2WIRE, MAX31865_3WIRE, MAX31865_4WIRE
        OPTARG(LIB_INTERNAL_MAX31865, MAX31865_SENSOR_OHMS_1, MAX31865_CALIBRATION_OHMS_1, MAX31865_WIRE_OHMS_1)
      );
    #endif

    #if TEMP_SENSOR_IS_MAX(2, 6675) && HAS_MAX6675_LIBRARY
      max6675_2.begin();
    #elif TEMP_SENSOR_IS_MAX(2, 31855) && HAS_MAX31855_LIBRARY
      max31855_2.begin();
    #elif TEMP_SENSOR_IS_MAX(2, 31865)
      max31865_2.begin(
        MAX31865_WIRES(MAX31865_SENSOR_WIRES_2) // MAX31865_2WIRE, MAX31865_3WIRE, MAX31865_4WIRE
        OPTARG(LIB_INTERNAL_MAX31865, MAX31865_SENSOR_OHMS_2, MAX31865_CALIBRATION_OHMS_2, MAX31865_WIRE_OHMS_2)
      );
    #endif

    #if TEMP_SENSOR_IS_MAX(BED, 6675) && HAS_MAX6675_LIBRARY
      max6675_BED.begin();
    #elif TEMP_SENSOR_IS_MAX(BED, 31855) && HAS_MAX31855_LIBRARY
      max31855_BED.begin();
    #elif TEMP_SENSOR_IS_MAX(BED, 31865)
      max31865_BED.begin(
        MAX31865_WIRES(MAX31865_SENSOR_WIRES_BED) // MAX31865_BEDWIRE, MAX31865_3WIRE, MAX31865_4WIRE
        OPTARG(LIB_INTERNAL_MAX31865, MAX31865_SENSOR_OHMS_BED, MAX31865_CALIBRATION_OHMS_BED, MAX31865_WIRE_OHMS_BED)
      );
    #endif

    #undef MAX31865_WIRES
    #undef _MAX31865_WIRES
  #endif

  #if MB(RUMBA)
    // Disable RUMBA JTAG in case the thermocouple extension is plugged on top of JTAG connector
    #define _AD(N) (TEMP_SENSOR_##N##_IS_AD595 || TEMP_SENSOR_##N##_IS_AD8495)
    #if _AD(0) || _AD(1) || _AD(2) || _AD(BED) || _AD(CHAMBER) || _AD(REDUNDANT)
      MCUCR = _BV(JTD);
      MCUCR = _BV(JTD);
    #endif
  #endif

  // Thermistor activation by MCU pin
  #if PIN_EXISTS(TEMP_0_TR_ENABLE)
    OUT_WRITE(TEMP_0_TR_ENABLE_PIN, (
      #if TEMP_SENSOR_IS_ANY_MAX_TC(0)
        HIGH
      #else
        LOW
      #endif
    ));
  #endif
  #if PIN_EXISTS(TEMP_1_TR_ENABLE)
    OUT_WRITE(TEMP_1_TR_ENABLE_PIN, (
      #if TEMP_SENSOR_IS_ANY_MAX_TC(1)
        HIGH
      #else
        LOW
      #endif
    ));
  #endif
  #if PIN_EXISTS(TEMP_2_TR_ENABLE)
    OUT_WRITE(TEMP_2_TR_ENABLE_PIN, (
      #if TEMP_SENSOR_IS_ANY_MAX_TC(2)
        HIGH
      #else
        LOW
      #endif
    ));
  #endif

  #if ENABLED(MPCTEMP)
    HOTEND_LOOP() temp_hotend[e].modeled_block_temp = NAN;
  #endif

  #if HAS_HEATER_0
    #ifdef BOARD_OPENDRAIN_MOSFETS
      OUT_WRITE_OD(HEATER_0_PIN, ENABLED(HEATER_0_INVERTING));
    #else
      OUT_WRITE(HEATER_0_PIN, ENABLED(HEATER_0_INVERTING));
    #endif
  #endif
  #define _INIT_HEATER(N)  TERF(HAS_HEATER_##N, OUT_WRITE)(HEATER_##N##_PIN, ENABLED(HEATER_##N##_INVERTING));
  REPEAT_1(7, _INIT_HEATER);

  #if HAS_HEATED_BED
    #if ENABLED(PELTIER_BED)
      SET_OUTPUT(PELTIER_DIR_PIN);
      OUT_WRITE(PELTIER_DIR_PIN, !PELTIER_DIR_HEAT_STATE);
    #endif
    #if HAS_BED_ZONES
      // Initialise each zone heater pin
      static constexpr pin_t _zone_heater_pins[BED_ZONES_COUNT] = BED_ZONE_HEATER_PINS;
      for (uint8_t z = 0; z < BED_ZONES_COUNT; z++) {
        pinMode(_zone_heater_pins[z], OUTPUT);
        extDigitalWrite(_zone_heater_pins[z], ENABLED(HEATER_BED_INVERTING));
      }
    #else
      #ifdef BOARD_OPENDRAIN_MOSFETS
        OUT_WRITE_OD(HEATER_BED_PIN, ENABLED(HEATER_BED_INVERTING));
      #else
        OUT_WRITE(HEATER_BED_PIN, ENABLED(HEATER_BED_INVERTING));
      #endif
    #endif
  #endif

  #if HAS_HEATED_CHAMBER
    OUT_WRITE(HEATER_CHAMBER_PIN, ENABLED(HEATER_CHAMBER_INVERTING));
  #endif

  #if HAS_COOLER
    OUT_WRITE(COOLER_PIN, ENABLED(COOLER_INVERTING));
  #endif

  TERN_(HAS_FAN, Fan::init_pins());
  TERF(USE_CONTROLLER_FAN, INIT_FAN_PIN)(CONTROLLER_FAN_PIN);

  TERN_(HAS_MAXTC_SW_SPI, max_tc_spi.init());

  hal.adc_init();

  TERN_(HAS_TEMP_ADC_0,         hal.adc_enable(TEMP_0_PIN));
  TERN_(HAS_TEMP_ADC_1,         hal.adc_enable(TEMP_1_PIN));
  TERN_(HAS_TEMP_ADC_2,         hal.adc_enable(TEMP_2_PIN));
  TERN_(HAS_TEMP_ADC_3,         hal.adc_enable(TEMP_3_PIN));
  TERN_(HAS_TEMP_ADC_4,         hal.adc_enable(TEMP_4_PIN));
  TERN_(HAS_TEMP_ADC_5,         hal.adc_enable(TEMP_5_PIN));
  TERN_(HAS_TEMP_ADC_6,         hal.adc_enable(TEMP_6_PIN));
  TERN_(HAS_TEMP_ADC_7,         hal.adc_enable(TEMP_7_PIN));
  TERN_(HAS_JOY_ADC_X,          hal.adc_enable(JOY_X_PIN));
  TERN_(HAS_JOY_ADC_Y,          hal.adc_enable(JOY_Y_PIN));
  TERN_(HAS_JOY_ADC_Z,          hal.adc_enable(JOY_Z_PIN));
  TERN_(HAS_TEMP_ADC_BED,       hal.adc_enable(TEMP_BED_PIN));
  #if HAS_BED_ZONES && BED_ZONES_COUNT > 1
    {
      static constexpr pin_t _adc_zone_pins[BED_ZONES_COUNT] = BED_ZONE_SENSOR_PINS;
      for (uint8_t z = 1; z < BED_ZONES_COUNT; z++) hal.adc_enable(_adc_zone_pins[z]);
    }
  #endif
  TERN_(HAS_TEMP_ADC_CHAMBER,   hal.adc_enable(TEMP_CHAMBER_PIN));
  TERN_(HAS_TEMP_ADC_PROBE,     hal.adc_enable(TEMP_PROBE_PIN));
  TERN_(HAS_TEMP_ADC_COOLER,    hal.adc_enable(TEMP_COOLER_PIN));
  TERN_(HAS_TEMP_ADC_BOARD,     hal.adc_enable(TEMP_BOARD_PIN));
  TERN_(HAS_TEMP_ADC_SOC,       hal.adc_enable(TEMP_SOC_PIN));
  TERN_(HAS_TEMP_ADC_REDUNDANT, hal.adc_enable(TEMP_REDUNDANT_PIN));
  TERN_(HAS_FILWIDTH_ADC,       hal.adc_enable(FILWIDTH_PIN));
  TERN_(HAS_FILWIDTH2_ADC,      hal.adc_enable(FILWIDTH2_PIN));
  TERN_(HAS_ADC_BUTTONS,        hal.adc_enable(ADC_KEYPAD_PIN));
  TERN_(POWER_MONITOR_CURRENT,  hal.adc_enable(POWER_MONITOR_CURRENT_PIN));
  TERN_(POWER_MONITOR_VOLTAGE,  hal.adc_enable(POWER_MONITOR_VOLTAGE_PIN));

  TERF(HAS_JOY_ADC_EN, SET_INPUT_PULLUP)(JOY_EN_PIN);

  HAL_timer_start(MF_TIMER_TEMP, TEMP_TIMER_FREQUENCY);
  ENABLE_TEMPERATURE_INTERRUPT();

  #if HAS_AUTO_FAN
    #define _OREFAN(I,N) || _EFANOVERLAP(I,N)
    #if HAS_AUTO_FAN_0
      INIT_E_AUTO_FAN_PIN(E0_AUTO_FAN_PIN);
    #endif
    #if HAS_AUTO_FAN_1 && !_EFANOVERLAP(0,1)
      INIT_E_AUTO_FAN_PIN(E1_AUTO_FAN_PIN);
    #endif
    #if HAS_AUTO_FAN_2 && !(0 REPEAT2(2, _OREFAN, 2))
      INIT_E_AUTO_FAN_PIN(E2_AUTO_FAN_PIN);
    #endif
    #if HAS_AUTO_FAN_3 && !(0 REPEAT2(3, _OREFAN, 3))
      INIT_E_AUTO_FAN_PIN(E3_AUTO_FAN_PIN);
    #endif
    #if HAS_AUTO_FAN_4 && !(0 REPEAT2(4, _OREFAN, 4))
      INIT_E_AUTO_FAN_PIN(E4_AUTO_FAN_PIN);
    #endif
    #if HAS_AUTO_FAN_5 && !(0 REPEAT2(5, _OREFAN, 5))
      INIT_E_AUTO_FAN_PIN(E5_AUTO_FAN_PIN);
    #endif
    #if HAS_AUTO_FAN_6 && !(0 REPEAT2(6, _OREFAN, 6))
      INIT_E_AUTO_FAN_PIN(E6_AUTO_FAN_PIN);
    #endif
    #if HAS_AUTO_FAN_7 && !(0 REPEAT2(7, _OREFAN, 7))
      INIT_E_AUTO_FAN_PIN(E7_AUTO_FAN_PIN);
    #endif
    #if HAS_AUTO_CHAMBER_FAN && !AUTO_CHAMBER_IS_E
      INIT_CHAMBER_AUTO_FAN_PIN(CHAMBER_AUTO_FAN_PIN);
    #endif
    #if HAS_AUTO_COOLER_FAN && !AUTO_COOLER_IS_E
      INIT_COOLER_AUTO_FAN_PIN(COOLER_AUTO_FAN_PIN);
    #endif
  #endif // HAS_AUTO_FAN

  #if HAS_HOTEND
    #define _TEMP_MIN_E(NR) do{ \
      const celsius_t tmin_tmp = TERN(TEMP_SENSOR_##NR##_IS_CUSTOM, 0, int16_t(pgm_read_word(&TEMPTABLE_##NR [TEMP_SENSOR_##NR##_MINTEMP_IND].celsius))), \
                      tmin = _MAX(HEATER_##NR##_MINTEMP, tmin_tmp); \
      temp_range[NR].mintemp = tmin; \
      while (analog_to_celsius_hotend(temp_range[NR].raw_min, NR) < tmin) \
        temp_range[NR].raw_min += TEMPDIR(NR) * (OVERSAMPLENR); \
    }while(0)
    #define _TEMP_MAX_E(NR) do{ \
      const celsius_t tmax_tmp = TERN(TEMP_SENSOR_##NR##_IS_CUSTOM, 2000, int16_t(pgm_read_word(&TEMPTABLE_##NR [TEMP_SENSOR_##NR##_MAXTEMP_IND].celsius)) - 1), \
                      tmax = _MIN(HEATER_##NR##_MAXTEMP, tmax_tmp); \
      temp_range[NR].maxtemp = tmax; \
      while (analog_to_celsius_hotend(temp_range[NR].raw_max, NR) > tmax) \
        temp_range[NR].raw_max -= TEMPDIR(NR) * (OVERSAMPLENR); \
    }while(0)

    #define _MINMAX_TEST(N,M) (!TEMP_SENSOR_##N##_IS_DUMMY && HOTENDS > (N) && TEMP_SENSOR_##N##_IS_THERMISTOR && defined(HEATER_##N##_##M##TEMP))

    #if _MINMAX_TEST(0, MIN)
      _TEMP_MIN_E(0);
    #endif
    #if _MINMAX_TEST(0, MAX)
      _TEMP_MAX_E(0);
    #endif
    #if _MINMAX_TEST(1, MIN)
      _TEMP_MIN_E(1);
    #endif
    #if _MINMAX_TEST(1, MAX)
      _TEMP_MAX_E(1);
    #endif
    #if _MINMAX_TEST(2, MIN)
      _TEMP_MIN_E(2);
    #endif
    #if _MINMAX_TEST(2, MAX)
      _TEMP_MAX_E(2);
    #endif
    #if _MINMAX_TEST(3, MIN)
      _TEMP_MIN_E(3);
    #endif
    #if _MINMAX_TEST(3, MAX)
      _TEMP_MAX_E(3);
    #endif
    #if _MINMAX_TEST(4, MIN)
      _TEMP_MIN_E(4);
    #endif
    #if _MINMAX_TEST(4, MAX)
      _TEMP_MAX_E(4);
    #endif
    #if _MINMAX_TEST(5, MIN)
      _TEMP_MIN_E(5);
    #endif
    #if _MINMAX_TEST(5, MAX)
      _TEMP_MAX_E(5);
    #endif
    #if _MINMAX_TEST(6, MIN)
      _TEMP_MIN_E(6);
    #endif
    #if _MINMAX_TEST(6, MAX)
      _TEMP_MAX_E(6);
    #endif
    #if _MINMAX_TEST(7, MIN)
      _TEMP_MIN_E(7);
    #endif
    #if _MINMAX_TEST(7, MAX)
      _TEMP_MAX_E(7);
    #endif
  #endif // HAS_HOTEND

  // TODO: combine these into the macros above
  #if HAS_HEATED_BED
    while (analog_to_celsius_bed(temp_sensor_range_bed.raw_min) < BED_MINTEMP)
      temp_sensor_range_bed.raw_min += TEMPDIR(BED) * (OVERSAMPLENR);
    while (analog_to_celsius_bed(temp_sensor_range_bed.raw_max) > BED_MAXTEMP)
      temp_sensor_range_bed.raw_max -= TEMPDIR(BED) * (OVERSAMPLENR);
  #endif

  #if HAS_HEATED_CHAMBER
    while (analog_to_celsius_chamber(temp_sensor_range_chamber.raw_min) < CHAMBER_MINTEMP)
      temp_sensor_range_chamber.raw_min += TEMPDIR(CHAMBER) * (OVERSAMPLENR);
    while (analog_to_celsius_chamber(temp_sensor_range_chamber.raw_max) > CHAMBER_MAXTEMP)
      temp_sensor_range_chamber.raw_max -= TEMPDIR(CHAMBER) * (OVERSAMPLENR);
  #endif

  #if HAS_COOLER
    while (analog_to_celsius_cooler(temp_sensor_range_cooler.raw_min) > COOLER_MINTEMP)
      temp_sensor_range_cooler.raw_min += TEMPDIR(COOLER) * (OVERSAMPLENR);
    while (analog_to_celsius_cooler(temp_sensor_range_cooler.raw_max) < COOLER_MAXTEMP)
      temp_sensor_range_cooler.raw_max -= TEMPDIR(COOLER) * (OVERSAMPLENR);
  #endif

  #if ALL(HAS_TEMP_BOARD, THERMAL_PROTECTION_BOARD)
    while (analog_to_celsius_board(temp_sensor_range_board.raw_min) < BOARD_MINTEMP)
      temp_sensor_range_board.raw_min += TEMPDIR(BOARD) * (OVERSAMPLENR);
    while (analog_to_celsius_board(temp_sensor_range_board.raw_max) > BOARD_MAXTEMP)
      temp_sensor_range_board.raw_max -= TEMPDIR(BOARD) * (OVERSAMPLENR);
  #endif

  #if ALL(HAS_TEMP_SOC, THERMAL_PROTECTION_SOC)
    while (analog_to_celsius_soc(maxtemp_raw_SOC) > SOC_MAXTEMP) maxtemp_raw_SOC -= OVERSAMPLENR;
  #endif

  #if HAS_TEMP_REDUNDANT
    temp_redundant.target = &(
      #if REDUNDANT_TEMP_MATCH(TARGET, COOLER) && HAS_TEMP_COOLER
        temp_cooler
      #elif REDUNDANT_TEMP_MATCH(TARGET, PROBE) && HAS_TEMP_PROBE
        temp_probe
      #elif REDUNDANT_TEMP_MATCH(TARGET, BOARD) && HAS_TEMP_BOARD
        temp_board
      #elif REDUNDANT_TEMP_MATCH(TARGET, CHAMBER) && HAS_TEMP_CHAMBER
        temp_chamber
      #elif REDUNDANT_TEMP_MATCH(TARGET, BED) && HAS_TEMP_BED
        temp_bed
      #else
        temp_hotend[HEATER_ID(TEMP_SENSOR_REDUNDANT_TARGET)]
      #endif
    );
  #endif
}

#if HAS_THERMAL_PROTECTION

  #pragma GCC diagnostic push
  #if __has_cpp_attribute(fallthrough)
    #pragma GCC diagnostic ignored "-Wimplicit-fallthrough"
  #endif

  Temperature::tr_state_machine_t Temperature::tr_state_machine[NR_HEATER_RUNAWAY]; // = { { TRInactive, 0 } };
  #if HAS_BED_ZONES && ENABLED(THERMAL_PROTECTION_BED)
    Temperature::tr_state_machine_t Temperature::tr_state_machine_bed[BED_ZONES_COUNT];
  #endif

  /**
   * @brief Thermal Runaway state machine for a single heater
   * @param current          current measured temperature
   * @param target           current target temperature
   * @param heater_id        extruder index
   * @param period_seconds   missed temperature allowed time
   * @param hysteresis_degc  allowed distance from target
   *
   * TODO: Embed the last 3 parameters during init, if not less optimal
   */
  void Temperature::tr_state_machine_t::run(const celsius_float_t current, const celsius_float_t target, const heater_id_t heater_id, const uint16_t period_seconds, const celsius_float_t hysteresis_degc) {

    #if HEATER_IDLE_HANDLER
      // Convert the given heater_id_t to an idle array index
      const IdleIndex idle_index = idle_index_for_id(heater_id);
    #endif

    /**
      SERIAL_ECHO_START();
      SERIAL_ECHOPGM("Thermal Runaway Running. Heater ID: ");
      switch (heater_id) {
        case H_BED:     SERIAL_ECHOPGM("bed"); break;
        case H_CHAMBER: SERIAL_ECHOPGM("chamber"); break;
        default:        SERIAL_ECHO(heater_id);
      }
      SERIAL_ECHOLNPGM(
        " ; sizeof(running_temp):", sizeof(running_temp),
        " ;  State:", state, " ;  Timer:", timer.end_ms, " ;  Temperature:", current, " ;  Target Temp:", target
        #if HEATER_IDLE_HANDLER
          , " ;  Idle Timeout:", heater_idle[idle_index].timed_out
        #endif
      );
    */

    #if ENABLED(THERMAL_PROTECTION_VARIANCE_MONITOR)

      #ifdef THERMAL_PROTECTION_VARIANCE_MONITOR_PERIOD
        #define VARIANCE_WINDOW THERMAL_PROTECTION_VARIANCE_MONITOR_PERIOD
      #else
        #define VARIANCE_WINDOW period_seconds
      #endif

      if (state == TRMalfunction) {           // Temperature invariance may continue, regardless of heater state
        variance += ABS(current - last_temp); // No need for detection window now, a single change in variance is enough
        last_temp = current;
        if (variance > 0.25f) {               // Require meaningful temperature change, not just ADC noise
          variance_timer.start(SEC_TO_MS(VARIANCE_WINDOW));
          variance = 0.0;
          state = TRStable;                   // Resume from where we detected the problem
        }
      }
    #endif

    if (TERN1(THERMAL_PROTECTION_VARIANCE_MONITOR, state != TRMalfunction)) {
      // If the heater idle timeout expires, restart
      if (TERN0(HEATER_IDLE_HANDLER, heater_idle[idle_index].timed_out)) {
        state = TRInactive;
        running_temp = 0;
        TERN_(THERMAL_PROTECTION_VARIANCE_MONITOR, variance_timer.cancel());
      }
      else if (running_temp != target) { // If the target temperature changes, restart
        running_temp = target;
        state = target > 0 ? TRFirstHeating : TRInactive;
        TERN_(THERMAL_PROTECTION_VARIANCE_MONITOR, variance_timer.cancel());
      }
    }

    #if ENABLED(THERMAL_PROTECTION_STUCK_HEATER)
      // Stop watching for a stuck heater while it is in use
      if (state != TRInactive) reset_stuck();
    #endif

    switch (state) {
      // Inactive state waits for a target temperature to be set
      case TRInactive:
        #if ENABLED(THERMAL_PROTECTION_STUCK_HEATER)
          if (heater_stuck(current, heater_id)) {
            TERN_(DWIN_CREALITY_LCD, dwinPopupTemperature(0));
            TERN_(CREALITY_RTS, RTS_Error(heater_id == H_BED ? Error_09 : Error_06));
            TERN_(EXTENSIBLE_UI, ExtUI::onHeatingError(heater_id));
            _TEMP_ERROR(heater_id, F(STR_T_HEATER_STUCK), MSG_ERR_HEATER_STUCK, current);
          }
        #endif
        break;

      // When first heating, wait until within hysteresis of the target then go to Stable state.
      // The heating watchdog (WATCH_*) covers the heat-up until the same point.
      case TRFirstHeating:
        if (current < running_temp - hysteresis_degc) break;
        state = TRStable;

      // While the temperature is stable watch for a bad temperature
      case TRStable: {

        const celsius_float_t rdiff = running_temp - current;

        #if ENABLED(ADAPTIVE_FAN_SLOWING)
          if (adaptive_fan_slowing && heater_id >= 0) {
            const int_fast8_t fan_index = _MIN(heater_id, FAN_COUNT - 1);
            uint8_t scale;
            if (fans[fan_index].speed == 0 || rdiff <= hysteresis_degc * 0.25f)
              scale = 128;
            else if (rdiff <= hysteresis_degc * 0.3335f)
              scale = 96;
            else if (rdiff <= hysteresis_degc * 0.5f)
              scale = 64;
            else if (rdiff <= hysteresis_degc * 0.8f)
              scale = 32;
            else
              scale = 0;

            if (TERN0(REPORT_ADAPTIVE_FAN_SLOWING, DEBUGGING(INFO))) {
              const uint8_t fss7 = fans[fan_index].speed_scaler & 0x80;
              if (fss7 ^ (scale & 0x80))
                serial_ternary(F("Adaptive Fan Slowing "), fss7, nullptr, F("de"), F("activated.\n"));
            }

            fans[fan_index].speed_scaler = scale;
          }
        #endif // ADAPTIVE_FAN_SLOWING

        const millis_t now = millis();

        #if ENABLED(THERMAL_PROTECTION_VARIANCE_MONITOR)
          if (variance_timer.pending(now)) {
            variance += ABS(current - last_temp);
            last_temp = current;
          }
          else {
            if (NEAR_ZERO(variance) && variance_timer.enabled()) { // valid variance monitoring window
              state = TRMalfunction;
              break;
            }
            variance_timer.start(SEC_TO_MS(VARIANCE_WINDOW), now);
            variance = 0.0;
            last_temp = current;
          }
        #endif

        if (rdiff <= hysteresis_degc) {
          timer.start(SEC_TO_MS(period_seconds), now);
          break;
        }
        else if (timer.pending(now)) break;
        state = TRRunaway;

      } // fall through

      case TRRunaway:
        TERN_(SOVOL_SV06_RTS, rts.gotoPageBeep(ID_KillRunaway_L, ID_KillRunaway_D));
        TERN_(CREALITY_RTS, RTS_Error(heater_id == H_BED ? Error_09 : Error_06));
        TERN_(DWIN_CREALITY_LCD, dwinPopupTemperature(0));
        TERN_(EXTENSIBLE_UI, ExtUI::onHeatingError(heater_id));
        _TEMP_ERROR(heater_id, FPSTR(str_t_thermal_runaway), MSG_ERR_THERMAL_RUNAWAY, current);
        break;

      #if ENABLED(THERMAL_PROTECTION_VARIANCE_MONITOR)
        case TRMalfunction:
          TERN_(DWIN_CREALITY_LCD, dwinPopupTemperature(0));
          TERN_(CREALITY_RTS, RTS_Error(heater_id == H_BED ? Error_09 : Error_06));
          TERN_(EXTENSIBLE_UI, ExtUI::onHeatingError(heater_id));
          _TEMP_ERROR(heater_id, F(STR_T_THERMAL_MALFUNCTION), MSG_ERR_TEMP_MALFUNCTION, current);
          break;
      #endif
    }
  }

  #pragma GCC diagnostic pop

  #if ENABLED(THERMAL_PROTECTION_STUCK_HEATER)

    /**
     * @brief Check whether a heater that is turned off keeps heating up
     * @param current    current measured temperature
     * @param heater_id  heater index
     * @return true if the temperature has stayed STUCK_*_RISE above the lowest temperature
     *         seen while the heater was off for STUCK_HEATER_PERIOD seconds
     */
    bool Temperature::tr_state_machine_t::heater_stuck(const celsius_float_t current, const heater_id_t heater_id) {
      celsius_float_t min_temp, rise;
      #if ALL(HAS_HEATED_BED, THERMAL_PROTECTION_BED)
        if (heater_id == H_BED) { min_temp = STUCK_BED_MIN_TEMP; rise = STUCK_BED_RISE; }
        else
      #endif
      {
        #if ENABLED(THERMAL_PROTECTION_HOTENDS)
          if (heater_id < 0) return false;  // Only hotends and the bed are watched
          min_temp = STUCK_HOTEND_MIN_TEMP; rise = STUCK_HOTEND_RISE;
        #else
          return false;
        #endif
      }

      // Below the minimum temperature: nothing to watch
      if (current < min_temp) { reset_stuck(); return false; }

      // Track the lowest temperature seen while the heater is off
      if (!stuck_low || current < stuck_low) stuck_low = current;

      // The temperature must stay at least 'rise' above the lowest seen for the whole period
      if (current - stuck_low < rise) { stuck_timer = 0; return false; }

      const millis_t now = millis();
      if (!stuck_timer) { stuck_timer = now + SEC_TO_MS(STUCK_HEATER_PERIOD); return false; }
      return ELAPSED(now, stuck_timer);
    }

  #endif // THERMAL_PROTECTION_STUCK_HEATER

#endif // HAS_THERMAL_PROTECTION

void Temperature::disable_all_heaters() {

  // Heaters may have been on without the protection running (e.g., PID / MPC tuning), so start over
  #if ENABLED(THERMAL_PROTECTION_STUCK_HEATER)
    for (auto &sm : tr_state_machine) sm.reset_stuck();
  #endif

  // Disable autotemp, unpause and reset everything
  TERN_(AUTOTEMP, autotemp.enabled = false);
  TERN_(PROBING_HEATERS_OFF, pause_heaters(false));

  #if HAS_HOTEND
    HOTEND_LOOP() {
      setTargetHotend(0, e);
      temp_hotend[e].soft_pwm_amount = 0;
    }
  #endif

  #if HAS_TEMP_HOTEND
    #define DISABLE_HEATER(N) WRITE_HEATER_##N(LOW);
    REPEAT(HOTENDS, DISABLE_HEATER);
  #endif

  #if HAS_HEATED_BED
    setTargetBed(0);
    #if HAS_BED_ZONES
      for (uint8_t z = 0; z < BED_ZONES_COUNT; z++) temp_bed[z].soft_pwm_amount = 0;
    #else
      temp_bed.soft_pwm_amount = 0;
    #endif
    WRITE_HEATER_BED(LOW);
    #if HAS_BED_ZONES && BED_ZONES_COUNT > 1
      // Zones 1+ are otherwise only switched by the Temperature ISR, which may be about to stop (kill)
      static constexpr pin_t _off_zone_pins[BED_ZONES_COUNT] = BED_ZONE_HEATER_PINS;
      for (uint8_t z = 1; z < BED_ZONES_COUNT; z++)
        extDigitalWrite(_off_zone_pins[z], LOW ^ ENABLED(HEATER_BED_INVERTING));
    #endif
  #endif

  #if HAS_HEATED_CHAMBER
    setTargetChamber(0);
    temp_chamber.soft_pwm_amount = 0;
    WRITE_HEATER_CHAMBER(LOW);
  #endif

  #if HAS_COOLER
    setTargetCooler(0);
    temp_cooler.soft_pwm_amount = 0;
    WRITE_HEATER_COOLER(LOW);
  #endif
}

#if ENABLED(PRINTJOB_TIMER_AUTOSTART)

  bool Temperature::auto_job_over_threshold() {
    #if HAS_HOTEND
      HOTEND_LOOP() if (degTargetHotend(e) > (EXTRUDE_MINTEMP) / 2) return true;
    #endif
    return TERN0(HAS_HEATED_BED, degTargetBed(TERN_(HAS_BED_ZONES, 0xFFFF)) > BED_MINTEMP)   // Any zone, active or not
        || TERN0(HAS_HEATED_CHAMBER, degTargetChamber() > CHAMBER_MINTEMP);
  }

  void Temperature::auto_job_check_timer(const bool can_start, const bool can_stop) {
    if (auto_job_over_threshold()) {
      if (can_start) marlin.startOrResumeJob();
    }
    else if (can_stop) {
      print_job_timer.stop();
      ui.reset_status();
    }
  }

#endif // PRINTJOB_TIMER_AUTOSTART

#if ENABLED(PROBING_HEATERS_OFF)

  void Temperature::pause_heaters(const bool p) {
    if (p != paused_for_probing) {
      paused_for_probing = p;
      if (p) {
        HOTEND_LOOP() heater_idle[e].expire();    // Timeout immediately
        TERN_(HAS_HEATED_BED, heater_idle[IDLE_INDEX_BED].expire()); // Timeout immediately
      }
      else {
        HOTEND_LOOP() reset_hotend_idle_timer(e);
        TERN_(HAS_HEATED_BED, reset_bed_idle_timer());
      }
    }
  }

#endif // PROBING_HEATERS_OFF

#if ANY(SINGLENOZZLE_STANDBY_TEMP, SINGLENOZZLE_STANDBY_FAN)

  void Temperature::singlenozzle_change(const uint8_t old_tool, const uint8_t new_tool) {
    #if ENABLED(SINGLENOZZLE_STANDBY_FAN)
      singlenozzle_fan_speed[old_tool] = fans[0].speed;
      fans[0].speed = singlenozzle_fan_speed[new_tool];
    #endif
    #if ENABLED(SINGLENOZZLE_STANDBY_TEMP)
      singlenozzle_temp[old_tool] = temp_hotend[0].target;
      if (singlenozzle_temp[new_tool] && singlenozzle_temp[new_tool] != singlenozzle_temp[old_tool]) {
        setTargetHotend(singlenozzle_temp[new_tool], 0);
        TERN_(AUTOTEMP, autotemp_update());
        set_heating_message(0);
        (void)wait_for_hotend(0, false);  // Wait for heating or cooling
      }
    #endif
  }

#endif // SINGLENOZZLE_STANDBY_TEMP || SINGLENOZZLE_STANDBY_FAN

#if HAS_MAX_TC
  typedef TERN(HAS_MAX31855, uint32_t, uint16_t) max_tc_temp_t;

  #ifndef THERMOCOUPLE_MAX_ERRORS
    #define THERMOCOUPLE_MAX_ERRORS 15
  #endif
#endif

#if TEMP_SENSOR_IS_MAX_TC(0) || TEMP_SENSOR_IS_MAX_TC(1) || TEMP_SENSOR_IS_MAX_TC(2)
  /**
   * @brief Read MAX Thermocouple temperature.
   *
   * Reads the thermocouple board via HW or SW SPI, using a library (LIB_USR_x) or raw SPI reads.
   * Doesn't strictly return a temperature; returns an "ADC Value" (i.e. raw register content).
   *
   * @param  hindex  the hotend we're referencing (if MULTI_MAX_TC)
   * @return         integer representing the board's buffer, to be converted later if needed
   */
  raw_adc_t Temperature::read_max_tc(TERN_(HAS_MULTI_MAX_TC, const uint8_t hindex/*=0*/)) {
    #define MAXTC_HEAT_INTERVAL 250UL

    #if HAS_MAX31855
      #define MAX_TC_ERROR_MASK    7        // D2-0: SCV, SCG, OC
      #define MAX_TC_DISCARD_BITS 18        // Data D31-18; sign bit D31
      #define MAX_TC_SPEED_BITS    3        // ~1MHz
    #elif HAS_MAX31865
      #define MAX_TC_ERROR_MASK    1        // D0 Bit on fault only
      #define MAX_TC_DISCARD_BITS  1        // Data is in D15-D1
      #define MAX_TC_SPEED_BITS    3        // ~1MHz
    #else // MAX6675
      #define MAX_TC_ERROR_MASK    3        // D2 only; 1 = open circuit
      #define MAX_TC_DISCARD_BITS  3        // Data D15-D1
      #define MAX_TC_SPEED_BITS    2        // ~2MHz
    #endif

    #if HAS_MULTI_MAX_TC
      // Needed to return the correct temp when this is called between readings
      static raw_adc_t max_tc_temp_previous[MAX_TC_COUNT] = { 0 };
      #define THERMO_TEMP(I) max_tc_temp_previous[I]
      #if MAX_TC_COUNT > 2
        #define THERMO_SEL(A,B,C) (hindex > 1 ? (C) : hindex == 1 ? (B) : (A))
        #define MAXTC_CS_WRITE(V) do{ switch (hindex) { case 1: WRITE(TEMP_1_CS_PIN, V); break; case 2: WRITE(TEMP_2_CS_PIN, V); break; default: WRITE(TEMP_0_CS_PIN, V); } }while(0)
      #elif MAX_TC_COUNT > 1
        #define THERMO_SEL(A,B,C) (hindex == 1 ? (B) : (A))
        #define MAXTC_CS_WRITE(V) do{ switch (hindex) { case 1: WRITE(TEMP_1_CS_PIN, V); break; default: WRITE(TEMP_0_CS_PIN, V); } }while(0)
      #endif
    #else
      // When we have only 1 max tc, THERMO_SEL will pick the appropriate sensor
      // variable, and MAXTC_*() macros will be hardcoded to the correct CS pin.
      constexpr uint8_t hindex = 0;
      #define THERMO_TEMP(I) max_tc_temp
      #if TEMP_SENSOR_IS_ANY_MAX_TC(0)
        #define THERMO_SEL(A,B,C) A
        #define MAXTC_CS_WRITE(V)  WRITE(TEMP_0_CS_PIN, V)
      #elif TEMP_SENSOR_IS_ANY_MAX_TC(1)
        #define THERMO_SEL(A,B,C) B
        #define MAXTC_CS_WRITE(V)  WRITE(TEMP_1_CS_PIN, V)
      #elif TEMP_SENSOR_IS_ANY_MAX_TC(2)
        #define THERMO_SEL(A,B,C) C
        #define MAXTC_CS_WRITE(V)  WRITE(TEMP_2_CS_PIN, V)
      #endif
    #endif

    static TERN(HAS_MAX31855, uint32_t, uint16_t) max_tc_temp = THERMO_SEL(
      TEMP_SENSOR_0_MAX_TC_TMAX,
      TEMP_SENSOR_1_MAX_TC_TMAX,
      TEMP_SENSOR_2_MAX_TC_TMAX
    );

    static uint8_t max_tc_errors[MAX_TC_COUNT] = { 0 };
    static MTimeout24 max_tc_timer[MAX_TC_COUNT];

    // Return last-read value between readings
    const millis_t ms = millis();
    if (max_tc_timer[hindex].pending(ms))
      return THERMO_TEMP(hindex);

    max_tc_timer[hindex].start(MAXTC_HEAT_INTERVAL, ms);

    #if !HAS_MAXTC_LIBRARIES
      max_tc_temp = 0;

      #if !HAS_MAXTC_SW_SPI
        // Initialize SPI using the default Hardware SPI bus.
        // FIXME: spiBegin, spiRec and spiInit doesn't work when soft spi is used.
        spiBegin();
        spiInit(MAX_TC_SPEED_BITS);
      #endif

      MAXTC_CS_WRITE(LOW);  // Enable MAXTC
      DELAY_NS(100);        // Ensure 100ns delay

      // Read a big-endian temperature value without using a library
      for (uint8_t i = sizeof(max_tc_temp); i--;) {
        max_tc_temp |= TERN(HAS_MAXTC_SW_SPI, max_tc_spi.receive(), spiRec());
        if (i > 0) max_tc_temp <<= 8; // shift left if not the last byte
      }

      MAXTC_CS_WRITE(HIGH);  // Disable MAXTC
    #else
      #if HAS_MAX6675_LIBRARY
        MAX6675 &max6675ref = THERMO_SEL(max6675_0, max6675_1, max6675_2);
        max_tc_temp = max6675ref.readRaw16();
      #endif
      #if HAS_MAX31855_LIBRARY
        MAX31855 &max855ref = THERMO_SEL(max31855_0, max31855_1, max31855_2);
        max_tc_temp = max855ref.readRaw32();
      #endif
      #if HAS_MAX31865
        MAX31865 &max865ref = THERMO_SEL(max31865_0, max31865_1, max31865_2);
        max_tc_temp = TERN(LIB_INTERNAL_MAX31865, max865ref.readRaw(), max865ref.readRTD_with_Fault());
      #endif
    #endif

    // Handle an error. If there have been more than THERMOCOUPLE_MAX_ERRORS, send an error over serial.
    // Either way, return the TMAX for the thermocouple to trigger a maxtemp_error()
    if (max_tc_temp & MAX_TC_ERROR_MASK) {
      max_tc_errors[hindex]++;

      if (max_tc_errors[hindex] > THERMOCOUPLE_MAX_ERRORS) {
        SERIAL_ERROR_START();
        SERIAL_ECHOPGM("Temp measurement error! ");
        #if HAS_MAX31855
          SERIAL_ECHOPGM("MAX31855 Fault: (", max_tc_temp & 0x7, ") >> ");
               if (max_tc_temp & 0x1) SERIAL_ECHOLNPGM("Open Circuit");
          else if (max_tc_temp & 0x2) SERIAL_ECHOLNPGM("Short to GND");
          else if (max_tc_temp & 0x4) SERIAL_ECHOLNPGM("Short to VCC");
        #elif HAS_MAX31865
          const uint8_t fault_31865 = max865ref.readFault();
          max865ref.clearFault();
          if (fault_31865) {
            SERIAL_EOL();
            SERIAL_ECHOLNPGM("\nMAX31865 Fault: (", fault_31865, ")  >>");
            if (fault_31865 & MAX31865_FAULT_HIGHTHRESH) SERIAL_ECHOLNPGM("RTD High Threshold");
            if (fault_31865 & MAX31865_FAULT_LOWTHRESH)  SERIAL_ECHOLNPGM("RTD Low Threshold");
            if (fault_31865 & MAX31865_FAULT_REFINLOW)   SERIAL_ECHOLNPGM("REFIN- > 0.85 x V bias");
            if (fault_31865 & MAX31865_FAULT_REFINHIGH)  SERIAL_ECHOLNPGM("REFIN- < 0.85 x V bias (FORCE- open)");
            if (fault_31865 & MAX31865_FAULT_RTDINLOW)   SERIAL_ECHOLNPGM("REFIN- < 0.85 x V bias (FORCE- open)");
            if (fault_31865 & MAX31865_FAULT_OVUV)       SERIAL_ECHOLNPGM("Under/Over voltage");
          }
        #else // MAX6675
          SERIAL_ECHOLNPGM("MAX6675 Fault: Open Circuit");
        #endif

        // Set thermocouple above max temperature (TMAX)
        max_tc_temp = static_cast<typeof(max_tc_temp)>(THERMO_SEL(TEMP_SENSOR_0_MAX_TC_TMAX, TEMP_SENSOR_1_MAX_TC_TMAX, TEMP_SENSOR_2_MAX_TC_TMAX)) << (MAX_TC_DISCARD_BITS + 1);
      }
    }
    else {
      max_tc_errors[hindex] = 0; // No error bit, reset error count
    }

    max_tc_temp >>= MAX_TC_DISCARD_BITS;

    #if HAS_MAX31855
      // Support negative temperature for MAX38155
      if (max_tc_temp & 0x00002000) max_tc_temp |= 0xFFFFC000;
    #endif

    THERMO_TEMP(hindex) = max_tc_temp;

    return max_tc_temp;
  }

#endif // TEMP_SENSOR_IS_MAX_TC(0) || TEMP_SENSOR_IS_MAX_TC(1) || TEMP_SENSOR_IS_MAX_TC(2)

#if TEMP_SENSOR_IS_MAX_TC(BED)
  /**
   * @brief Read MAX Thermocouple temperature.
   *
   * Reads the thermocouple board via HW or SW SPI, using a library (LIB_USR_x) or raw SPI reads.
   * Doesn't strictly return a temperature; returns an "ADC Value" (i.e. raw register content).
   *
   * @return         integer representing the board's buffer, to be converted later if needed
   */
  raw_adc_t Temperature::read_max_tc_bed() {
    #define MAXTC_HEAT_INTERVAL 250UL

    #if TEMP_SENSOR_BED_IS_MAX31855
      #define BED_MAX_TC_ERROR_MASK    7    // D2-0: SCV, SCG, OC
      #define BED_MAX_TC_DISCARD_BITS 18    // Data D31-18; sign bit D31
      #define BED_MAX_TC_SPEED_BITS    3    // ~1MHz
    #elif TEMP_SENSOR_BED_IS_MAX31865
      #define BED_MAX_TC_ERROR_MASK    1    // D0 Bit on fault only
      #define BED_MAX_TC_DISCARD_BITS  1    // Data is in D15-D1
      #define BED_MAX_TC_SPEED_BITS    3    // ~1MHz
    #else // MAX6675
      #define BED_MAX_TC_ERROR_MASK    3    // D2 only; 1 = open circuit
      #define BED_MAX_TC_DISCARD_BITS  3    // Data D15-D1
      #define BED_MAX_TC_SPEED_BITS    2    // ~2MHz
    #endif

    static max_tc_temp_t max_tc_temp = TEMP_SENSOR_BED_MAX_TC_TMAX;

    static uint8_t max_tc_errors = 0;
    static MTimeout24 max_tc_timer;

    // Return last-read value between readings
    const millis_t ms = millis();
    if (max_tc_timer.pending(ms)) return max_tc_temp;
    max_tc_timer.start(MAXTC_HEAT_INTERVAL, ms);

    #if !HAS_MAXTC_LIBRARIES
      max_tc_temp = 0;

      #if !HAS_MAXTC_SW_SPI
        // Initialize SPI using the default Hardware SPI bus.
        // FIXME: spiBegin, spiRec and spiInit doesn't work when soft spi is used.
        spiBegin();
        spiInit(BED_MAX_TC_SPEED_BITS);
      #endif

      WRITE(TEMP_BED_CS_PIN, LOW);  // Enable MAXTC
      DELAY_NS(100);        // Ensure 100ns delay

      // Read a big-endian temperature value without using a library
      for (uint8_t i = sizeof(max_tc_temp); i--;) {
        max_tc_temp |= TERN(HAS_MAXTC_SW_SPI, max_tc_spi.receive(), spiRec());
        if (i > 0) max_tc_temp <<= 8; // shift left if not the last byte
      }

      WRITE(TEMP_BED_CS_PIN, HIGH);  // Disable MAXTC

    #elif ALL(TEMP_SENSOR_BED_IS_MAX6675, HAS_MAX6675_LIBRARY)
      MAX6675 &max6675ref = max6675_BED;
      max_tc_temp = max6675ref.readRaw16();
    #elif ALL(TEMP_SENSOR_BED_IS_MAX31855, HAS_MAX31855_LIBRARY)
      MAX31855 &max855ref = max31855_BED;
      max_tc_temp = max855ref.readRaw32();
    #elif TEMP_SENSOR_BED_IS_MAX31865
      MAX31865 &max865ref = max31865_BED;
      max_tc_temp = TERN(LIB_INTERNAL_MAX31865, max865ref.readRaw(), max865ref.readRTD_with_Fault());
    #endif

    // Handle an error. If there have been more than THERMOCOUPLE_MAX_ERRORS, send an error over serial.
    // Either way, return the TMAX for the thermocouple to trigger a maxtemp_error()
    if (max_tc_temp & BED_MAX_TC_ERROR_MASK) {
      max_tc_errors++;

      if (max_tc_errors > THERMOCOUPLE_MAX_ERRORS) {
        SERIAL_ERROR_START();
        SERIAL_ECHOPGM("Bed temp measurement error! ");
        #if TEMP_SENSOR_BED_IS_MAX31855
          SERIAL_ECHOPGM("MAX31855 Fault: (", max_tc_temp & 0x7, ") >> ");
               if (max_tc_temp & 0x1) SERIAL_ECHOLNPGM("Open Circuit");
          else if (max_tc_temp & 0x2) SERIAL_ECHOLNPGM("Short to GND");
          else if (max_tc_temp & 0x4) SERIAL_ECHOLNPGM("Short to VCC");
        #elif TEMP_SENSOR_BED_IS_MAX31865
          const uint8_t fault_31865 = max865ref.readFault();
          max865ref.clearFault();
          if (fault_31865) {
            SERIAL_EOL();
            SERIAL_ECHOLNPGM("\nMAX31865 Fault: (", fault_31865, ")  >>");
            if (fault_31865 & MAX31865_FAULT_HIGHTHRESH) SERIAL_ECHOLNPGM("RTD High Threshold");
            if (fault_31865 & MAX31865_FAULT_LOWTHRESH)  SERIAL_ECHOLNPGM("RTD Low Threshold");
            if (fault_31865 & MAX31865_FAULT_REFINLOW)   SERIAL_ECHOLNPGM("REFIN- > 0.85 x V bias");
            if (fault_31865 & MAX31865_FAULT_REFINHIGH)  SERIAL_ECHOLNPGM("REFIN- < 0.85 x V bias (FORCE- open)");
            if (fault_31865 & MAX31865_FAULT_RTDINLOW)   SERIAL_ECHOLNPGM("REFIN- < 0.85 x V bias (FORCE- open)");
            if (fault_31865 & MAX31865_FAULT_OVUV)       SERIAL_ECHOLNPGM("Under/Over voltage");
          }
        #else // MAX6675
          SERIAL_ECHOLNPGM("MAX6675 Fault: Open Circuit");
        #endif

        // Set thermocouple above max temperature (TMAX)
        max_tc_temp = max_tc_temp_t(TEMP_SENSOR_BED_MAX_TC_TMAX) << (BED_MAX_TC_DISCARD_BITS + 1);
      }
    }
    else {
      max_tc_errors = 0; // No error bit, reset error count
    }

    max_tc_temp >>= BED_MAX_TC_DISCARD_BITS;

    #if TEMP_SENSOR_BED_IS_MAX31855
      // Support negative temperature for MAX38155
      if (max_tc_temp & 0x00002000) max_tc_temp |= 0xFFFFC000;
    #endif

    return max_tc_temp;
  }

#endif // TEMP_SENSOR_IS_MAX_TC(BED)

#if HAS_ADS1118

  /**
   * @brief Read ADS Thermocouple temperature.
   *
   * Reads the thermocouple board via HW or SW SPI, using a library (LIB_USR_x) or raw SPI reads.
   * Doesn't strictly return a temperature; returns an "ADC Value" (i.e. raw register content).
   * Currently only supports channel 0 (single extruder)
   *
   * @param  hindex  the hotend we're referencing (different channel in ADS1118)
   * @return         integer representing the board's buffer, to be converted later if needed
   */
  raw_adc_t Temperature::read_ads1118(const uint8_t hindex/*=0*/) {
    #define ADS1118_HEAT_INTERVAL 250UL  // 250 ms

    //static raw_adc_t ads1118_coldJ_temp_current[2] = { 0, 0 };
    //static raw_adc_t ads1118_hotJ_temp_current[2] = { 0, 0 };

    static raw_adc_t ads1118_temp_previous[2] = { 0, 0 };
    static uint8_t ads1118_errors[2] = { 0, 0 };
    static MTimeout24 ads1118_timer[2];

    static raw_adc_t ads_val = TEMP_SENSOR_0_ADS_TMAX;

    static uint8_t sampleCount;

    //static millis_t lastmillis;

    const millis_t ms = millis();
    //SERIAL_ECHOPGM("ADS1118 elapsed: "); SERIAL_ECHOLN(ms- lastmillis);
    //lastmillis = ms;
    if (ads1118_timer[hindex].pending(ms))  // || !ads1118.checkDataReady()
      return ads1118_temp_previous[hindex];  // return cached value

    ads1118_timer[hindex].start(ADS1118_HEAT_INTERVAL, ms);

    // To do: If there are more hotends enabled, cycle through different channels
    int16_t raw;

    if (sampleCount < 1) {
      ads1118.previous_config = ads1118.current_config;
      ads1118.current_config = ads1118.config_ADC_SS_TEMP;
      sampleCount++;
    }
    else if (hindex == 0) {
      ads1118.previous_config = ads1118.current_config;
      ads1118.current_config = ads1118.config_ADC_SS_CH0;
      sampleCount = 0;
    }
    else if (hindex == 1) {
      ads1118.previous_config = ads1118.current_config;
      ads1118.current_config = ads1118.config_ADC_SS_CH1;
      sampleCount = 0;
    }

    raw = static_cast<int16_t>(ads1118.readWriteData(ads1118.current_config));

    if (ads1118.previous_config == ads1118.config_ADC_SS_TEMP) {
      //thck_0.setTcold(ads1118.convertInternalTemp(raw));
      thck_0.setRawCold(raw);
      //SERIAL_ECHOPGM("Last read Raw cold: "); SERIAL_ECHOLN(raw);
      //SERIAL_ECHOPGM("TCold "); SERIAL_ECHOLN(thck_0.getTcold());

    }
    else if (ads1118.previous_config  == ads1118.config_ADC_SS_CH0) {
      //ads1118_hotJ_temp_current[hindex] = raw;
      //thck_0.setThot(thck_0.tempReadtoCelsius(raw));
      thck_0.setRawHot(raw);
      //SERIAL_ECHOPGM("Last read Raw hot: "); SERIAL_ECHOLN(raw);
      //SERIAL_ECHOPGM("ADS1118 THot "); SERIAL_ECHOLN(thck_0.getThot());
    }

    //SERIAL_ECHOPGM("ADS1118 State:Read "); SERIAL_ECHOLN(curr_state); SERIAL_ECHOPGM(":"); SERIAL_ECHOLN(raw);

    // Handle read error or disconnection : raw = 0x7FFF or 0x8000 (-32768)
    if (raw == 0x7FFF || raw == -32768) {
      ads1118_errors[hindex]++;
      if (ads1118_errors[hindex] > 3) {
        SERIAL_ERROR_START();
        SERIAL_ECHOLNPGM("ADS1118 Fault: Conversion error!");
        ads_val = static_cast<raw_adc_t>(TEMP_SENSOR_0_ADS_TMAX << 4); // force error
      }
    }
    else if (raw < 32767){
      ads1118_errors[hindex] = 0; // reset errors if ok
      ads_val = static_cast<raw_adc_t>((static_cast<int16_t>(raw)) + 32768); // raw shift to unsigned int;
    } else { // if we add 32767 to raw it will overflow
      ads1118_errors[hindex] = 0; // reset errors if ok
      SERIAL_ECHOLNPGM("ADS1118 Warn: Cannot shift adc read from signed to unsigned!");
      ads_val = raw_adc_t(raw); // as is
    }
    //ads_val = raw_adc_t(3000); // raw;

    ads1118_temp_previous[hindex] = ads_val; // cache value
    //SERIAL_ECHOPGM("ADS1118 ads_val: "); SERIAL_ECHOLN(ads_val);
    return ads_val;  // return the raw value, it will not be used directly for conversion but for errors, (raw values are stored in thermocouple class)
  }

#endif // HAS_ADS1118

/**
 * Update raw temperatures
 *
 * Called by ISR => readings_ready when new temperatures have been set by updateTemperaturesFromRawValues.
 * Applies all the accumulators to the current raw temperatures.
 */
void Temperature::update_raw_temperatures() {

  // TODO: can this be collapsed into a HOTEND_LOOP()?
  #if HAS_TEMP_ADC_0 && !TEMP_SENSOR_IS_MAX_TC(0)
    temp_hotend[0].update();
  #endif

  #if HAS_TEMP_ADC_1 && !TEMP_SENSOR_IS_MAX_TC(1)
    temp_hotend[1].update();
  #endif

  #if HAS_TEMP_ADC_2 && !TEMP_SENSOR_IS_MAX_TC(2)
    temp_hotend[2].update();
  #endif

  #if HAS_TEMP_ADC_REDUNDANT && !TEMP_SENSOR_IS_MAX_TC(REDUNDANT)
    temp_redundant.update();
  #endif

  #if HAS_TEMP_ADC_BED && !TEMP_SENSOR_IS_MAX_TC(BED)
    #if HAS_BED_ZONES
      for (uint8_t z = 0; z < BED_ZONES_COUNT; z++) temp_bed[z].update();
    #else
      temp_bed.update();
    #endif
  #endif

  TERN_(HAS_TEMP_ADC_3,       temp_hotend[3].update());
  TERN_(HAS_TEMP_ADC_4,       temp_hotend[4].update());
  TERN_(HAS_TEMP_ADC_5,       temp_hotend[5].update());
  TERN_(HAS_TEMP_ADC_6,       temp_hotend[6].update());
  TERN_(HAS_TEMP_ADC_7,       temp_hotend[7].update());
  TERN_(HAS_TEMP_ADC_CHAMBER, temp_chamber.update());
  TERN_(HAS_TEMP_ADC_PROBE,   temp_probe.update());
  TERN_(HAS_TEMP_ADC_COOLER,  temp_cooler.update());
  TERN_(HAS_TEMP_ADC_BOARD,   temp_board.update());
  TERN_(HAS_TEMP_ADC_SOC,     temp_soc.update());

  TERN_(HAS_JOY_ADC_X, joystick.x.update());
  TERN_(HAS_JOY_ADC_Y, joystick.y.update());
  TERN_(HAS_JOY_ADC_Z, joystick.z.update());
}

/**
 * Called by the Temperature ISR when all the ADCs have been processed.
 * Reset all the ADC accumulators for another round of updates.
 */
void Temperature::readings_ready() {

  // Update raw values only if they're not already set.
  if (!raw_temps_ready) {
    update_raw_temperatures();
    raw_temps_ready = true;
  }

  // Filament Sensor - can be read any time since IIR filtering is used
  TERN_(FILAMENT_WIDTH_SENSOR, filwidth.reading_ready());

  #if HAS_HOTEND
    HOTEND_LOOP() temp_hotend[e].reset();
  #endif

  TERN_(HAS_TEMP_CHAMBER,   temp_chamber.reset());
  #if HAS_HEATED_BED
    #if HAS_BED_ZONES
      for (uint8_t z = 0; z < BED_ZONES_COUNT; z++) temp_bed[z].reset();
    #else
      temp_bed.reset();
    #endif
  #endif
  TERN_(HAS_TEMP_PROBE,     temp_probe.reset());
  TERN_(HAS_TEMP_COOLER,    temp_cooler.reset());
  TERN_(HAS_TEMP_BOARD,     temp_board.reset());
  TERN_(HAS_TEMP_SOC,       temp_soc.reset());
  TERN_(HAS_TEMP_REDUNDANT, temp_redundant.reset());

  TERN_(HAS_JOY_ADC_X, joystick.x.reset());
  TERN_(HAS_JOY_ADC_Y, joystick.y.reset());
  TERN_(HAS_JOY_ADC_Z, joystick.z.reset());
}

/**
 * Timer 0 is shared with millies so don't change the prescaler.
 *
 * On AVR this ISR uses the compare method so it runs at the base
 * frequency (16 MHz / 64 / 256 = 976.5625 Hz), but at the TCNT0 set
 * in OCR0B above (128 or halfway between OVFs).
 *
 *  - Manage PWM to all the heaters and fan
 *  - Prepare or Measure one of the raw ADC sensor values
 *  - Check new temperature values for MIN/MAX errors (kill on error)
 *  - Step the babysteps value for each axis towards 0
 *  - For PINS_DEBUGGING, monitor and report endstop pins
 *  - For ENDSTOP_INTERRUPTS_FEATURE check endstops if flagged
 *  - Call planner.isr to count down its "ignore" time
 */
HAL_TEMP_TIMER_ISR() {
  HAL_timer_isr_prologue(MF_TIMER_TEMP);

  Temperature::isr();

  HAL_timer_isr_epilogue(MF_TIMER_TEMP);
}

#if ENABLED(SLOW_PWM_HEATERS) && !defined(MIN_STATE_TIME)
  #define MIN_STATE_TIME 16 // MIN_STATE_TIME * 65.5 = time in milliseconds
#endif

class SoftPWM {
public:
  uint8_t count;
  inline bool add(const uint8_t mask, const uint8_t amount) {
    count = (count & mask) + amount; return (count > mask);
  }
  #if ENABLED(SLOW_PWM_HEATERS)
    bool state_heater;
    uint8_t state_timer_heater;
    inline void dec() { if (state_timer_heater > 0) state_timer_heater--; }
    inline bool ready(const bool v) {
      const bool rdy = !state_timer_heater;
      if (rdy && state_heater != v) {
        state_heater = v;
        state_timer_heater = MIN_STATE_TIME;
      }
      return rdy;
    }
  #endif
};

/**
 * Handle various ~1kHz tasks associated with temperature
 *  - Check laser safety timeout
 *  - Heater PWM (~1kHz with scaler)
 *  - LCD Button polling (~500Hz)
 *  - Start / Read one ADC sensor
 *  - Advance Babysteps
 *  - Endstop polling
 *  - Planner clean buffer
 */
void Temperature::isr() {

  // Turn the laser off as soon as its door opens
  TERN_(LASER_DOOR_INTERLOCK, cutter.door_isr());

  // Shut down the laser if steppers are inactive for > LASER_SAFETY_TIMEOUT_MS ms.
  // The move timer is only reset from idle(), so it may be stale when the first block of a move starts.
  #if LASER_SAFETY_TIMEOUT_MS > 0
    if (cutter.last_power_applied && !planner.has_blocks_queued() && gcode.move_timer.age() >= (LASER_SAFETY_TIMEOUT_MS)) {
      cutter.power = 0;       // Prevent planner idle from re-enabling power
      cutter.apply_power(0);
    }
  #endif

  static int8_t temp_count = -1;
  static ADCSensorState adc_sensor_state = StartupDelay;

  #ifndef SOFT_PWM_SCALE
    #define SOFT_PWM_SCALE 0
  #endif
  static uint8_t pwm_count = _BV(SOFT_PWM_SCALE);

  // Avoid multiple loads of pwm_count
  uint8_t pwm_count_tmp = pwm_count;

  #if HAS_ADC_BUTTONS
    static raw_adc_t raw_ADCKey_value = 0;
  #endif

  #if HAS_HOTEND
    static SoftPWM soft_pwm_hotend[HOTENDS];
  #endif

  #if HAS_HEATED_BED
    static SoftPWM soft_pwm_bed;
    #if HAS_BED_ZONES && BED_ZONES_COUNT > 1
      static SoftPWM soft_pwm_bed_zone[BED_ZONES_COUNT - 1]; // zones 1+
      static constexpr pin_t _isr_zone_pins[BED_ZONES_COUNT] = BED_ZONE_HEATER_PINS;
    #endif
  #endif

  #if HAS_HEATED_CHAMBER
    static SoftPWM soft_pwm_chamber;
  #endif

  #if HAS_COOLER
    static SoftPWM soft_pwm_cooler;
  #endif

  #if ALL(FAN_SOFT_PWM, USE_CONTROLLER_FAN)
    static SoftPWM soft_pwm_controllerfan;
  #endif

  #if DISABLED(SLOW_PWM_HEATERS)

    #if ANY(HAS_HOTEND, HAS_HEATED_BED, HAS_HEATED_CHAMBER, HAS_COOLER, FAN_SOFT_PWM)
      constexpr uint8_t pwm_mask = TERN0(SOFT_PWM_DITHER, _BV(SOFT_PWM_SCALE) - 1);
      #define _PWM_MOD(N,S,T) do{                           \
        const bool on = S.add(pwm_mask, T.soft_pwm_amount); \
        WRITE_HEATER_##N(on);                               \
      }while(0)
    #endif

    /**
     * Standard heater PWM modulation
     */
    if (pwm_count_tmp >= 127) {
      pwm_count_tmp -= 127;

      #if HAS_HOTEND
        #define _PWM_MOD_E(N) _PWM_MOD(N, soft_pwm_hotend[N], temp_hotend[N]);
        REPEAT(HOTENDS, _PWM_MOD_E);
      #endif

      #if HAS_HEATED_BED
        #if HAS_BED_ZONES
          _PWM_MOD(BED, soft_pwm_bed, temp_bed[0]); // Zone 0 drives the shared BED soft_pwm_bed counter
          TERF(PELTIER_BED, WRITE_PELTIER_DIR)(temp_bed[0].peltier_dir_heating);
          #if BED_ZONES_COUNT > 1
            // Zones 1+ use extDigitalWrite (runtime pin)
            for (uint8_t z = 1; z < BED_ZONES_COUNT; z++) {
              const bool on = soft_pwm_bed_zone[z - 1].add(pwm_mask, temp_bed[z].soft_pwm_amount);
              extDigitalWrite(_isr_zone_pins[z], on ^ ENABLED(HEATER_BED_INVERTING));
            }
          #endif
        #else
          _PWM_MOD(BED, soft_pwm_bed, temp_bed);
          TERF(PELTIER_BED, WRITE_PELTIER_DIR)(temp_bed.peltier_dir_heating);
        #endif
      #endif

      TERF(HAS_HEATED_CHAMBER, _PWM_MOD)(CHAMBER, soft_pwm_chamber, temp_chamber);

      TERF(HAS_COOLER, _PWM_MOD)(COOLER, soft_pwm_cooler, temp_cooler);

      #if ENABLED(FAN_SOFT_PWM)
        #if ENABLED(USE_CONTROLLER_FAN)
          WRITE(CONTROLLER_FAN_PIN, soft_pwm_controllerfan.add(pwm_mask, controllerFan.soft_pwm_speed));
        #endif
        #define _SOFT_PWM_ON(N) TERN_(HAS_FAN##N, fans[N].soft_pwm_on());
        REPEAT(FAN_COUNT, _SOFT_PWM_ON)
      #endif
    }
    else {

      #define _PWM_LOW(N,S) do{ if (S.count <= pwm_count_tmp) WRITE_HEATER_##N(LOW); }while(0)
      #if HAS_HOTEND
        #define _PWM_LOW_E(N) _PWM_LOW(N, soft_pwm_hotend[N]);
        REPEAT(HOTENDS, _PWM_LOW_E);
      #endif

      TERF(HAS_HEATED_BED,     _PWM_LOW)(BED, soft_pwm_bed);
      #if HAS_BED_ZONES && BED_ZONES_COUNT > 1
        for (uint8_t z = 1; z < BED_ZONES_COUNT; z++)
          if (soft_pwm_bed_zone[z - 1].count <= pwm_count_tmp)
            extDigitalWrite(_isr_zone_pins[z], LOW ^ ENABLED(HEATER_BED_INVERTING));
      #endif
      TERF(HAS_HEATED_CHAMBER, _PWM_LOW)(CHAMBER, soft_pwm_chamber);
      TERF(HAS_COOLER,         _PWM_LOW)(COOLER, soft_pwm_cooler);

      #if ENABLED(FAN_SOFT_PWM)
        #define _SOFT_PWM_2(N) fans[N].soft_pwm_off(pwm_count_tmp);
        REPEAT(FAN_COUNT, _SOFT_PWM_2)
        #if ENABLED(USE_CONTROLLER_FAN)
          if (soft_pwm_controllerfan.count <= pwm_count_tmp) WRITE(CONTROLLER_FAN_PIN, LOW);
        #endif
      #endif
    }

    // SOFT_PWM_SCALE to frequency:
    //
    // 0: 16000000/64/256/128 =   7.6294 Hz
    // 1:                / 64 =  15.2588 Hz
    // 2:                / 32 =  30.5176 Hz
    // 3:                / 16 =  61.0352 Hz
    // 4:                /  8 = 122.0703 Hz
    // 5:                /  4 = 244.1406 Hz
    pwm_count = pwm_count_tmp + _BV(SOFT_PWM_SCALE);

  #else // SLOW_PWM_HEATERS

    /**
     * SLOW PWM HEATERS
     *
     * For relay-driven heaters
     */
    #define _SLOW_SET(NR,PWM,V) do{ if (PWM.ready(V)) WRITE_HEATER_##NR(V); }while(0)
    #define _SLOW_PWM(NR,PWM,SRC) do{ PWM.count = SRC.soft_pwm_amount; _SLOW_SET(NR,PWM,(PWM.count > 0)); }while(0)
    #define _PWM_OFF(NR,PWM) do{ if (PWM.count < slow_pwm_count) _SLOW_SET(NR,PWM,0); }while(0)

    static uint8_t slow_pwm_count = 0;

    if (slow_pwm_count == 0) {

      #if HAS_HOTEND
        #define _SLOW_PWM_E(N) _SLOW_PWM(N, soft_pwm_hotend[N], temp_hotend[N]);
        REPEAT(HOTENDS, _SLOW_PWM_E);
      #endif

      #if HAS_BED_ZONES
        // Zone 0 via standard macro; zones 1+ via extDigitalWrite
        soft_pwm_bed.count = temp_bed[0].soft_pwm_amount;
        if (soft_pwm_bed.ready(soft_pwm_bed.count > 0)) WRITE_HEATER_BED(soft_pwm_bed.count > 0);
        #if BED_ZONES_COUNT > 1
          for (uint8_t z = 1; z < BED_ZONES_COUNT; z++) {
            SoftPWM &spz = soft_pwm_bed_zone[z - 1];
            spz.count = temp_bed[z].soft_pwm_amount;
            if (spz.ready(spz.count > 0))
              extDigitalWrite(_isr_zone_pins[z], (spz.count > 0) ^ ENABLED(HEATER_BED_INVERTING));
          }
        #endif
      #else
        TERF(HAS_HEATED_BED, _SLOW_PWM)(BED, soft_pwm_bed, temp_bed);
      #endif
      TERF(HAS_HEATED_CHAMBER, _SLOW_PWM)(CHAMBER, soft_pwm_chamber, temp_chamber);
      TERF(HAS_COOLER,         _SLOW_PWM)(COOLER, soft_pwm_cooler, temp_cooler);

    } // slow_pwm_count == 0

    #if HAS_HOTEND
      #define _PWM_OFF_E(N) _PWM_OFF(N, soft_pwm_hotend[N]);
      REPEAT(HOTENDS, _PWM_OFF_E);
    #endif

    TERF(HAS_HEATED_BED,     _PWM_OFF)(BED, soft_pwm_bed);
    #if HAS_BED_ZONES && BED_ZONES_COUNT > 1
      for (uint8_t z = 1; z < BED_ZONES_COUNT; z++) {
        SoftPWM &spz = soft_pwm_bed_zone[z - 1];
        if (spz.count < slow_pwm_count)
          extDigitalWrite(_isr_zone_pins[z], LOW ^ ENABLED(HEATER_BED_INVERTING));
      }
    #endif
    TERF(HAS_HEATED_CHAMBER, _PWM_OFF)(CHAMBER, soft_pwm_chamber);
    TERF(HAS_COOLER,         _PWM_OFF)(COOLER, soft_pwm_cooler, temp_cooler);

    #if ENABLED(FAN_SOFT_PWM)
      if (pwm_count_tmp >= 127) {
        pwm_count_tmp = 0;
        FANS_LOOP(f) fans[f].slow_soft_pwm();
      }
      FANS_LOOP(f) fans[f].soft_pwm_off(pwm_count_tmp);
    #endif

    // SOFT_PWM_SCALE to frequency:
    //
    // 0: 16000000/64/256/128 =   7.6294 Hz
    // 1:                / 64 =  15.2588 Hz
    // 2:                / 32 =  30.5176 Hz
    // 3:                / 16 =  61.0352 Hz
    // 4:                /  8 = 122.0703 Hz
    // 5:                /  4 = 244.1406 Hz
    pwm_count = pwm_count_tmp + _BV(SOFT_PWM_SCALE);

    // Increment slow_pwm_count only every 64th pwm_count,
    // i.e., yielding a PWM frequency of 16/128 Hz (8s).
    if (((pwm_count >> SOFT_PWM_SCALE) & 0x3F) == 0) {
      slow_pwm_count++;
      slow_pwm_count &= 0x7F;

      #if HAS_HOTEND
        HOTEND_LOOP() soft_pwm_hotend[e].dec();
      #endif
      TERN_(HAS_HEATED_BED, soft_pwm_bed.dec());
      #if HAS_BED_ZONES && BED_ZONES_COUNT > 1
        for (uint8_t z = 1; z < BED_ZONES_COUNT; z++) soft_pwm_bed_zone[z - 1].dec();
      #endif
      TERN_(HAS_HEATED_CHAMBER, soft_pwm_chamber.dec());
      TERN_(HAS_COOLER, soft_pwm_cooler.dec());
    }

  #endif // SLOW_PWM_HEATERS

  //
  // Update lcd buttons at ~488Hz or ~976Hz
  //
  #if ENABLED(FAST_BUTTON_POLLING)
    constexpr bool do_buttons = true;
  #else
    static bool do_buttons;
    FLIP(do_buttons);
  #endif
  if (do_buttons) ui.update_buttons();

  /**
   * One sensor is sampled on every other call of the ISR.
   * Each sensor is read 16 (OVERSAMPLENR) times, taking the average.
   *
   * On each Prepare pass, ADC is started for a sensor pin.
   * On the next pass, the ADC value is read and accumulated.
   *
   * This gives each ADC 0.9765ms to charge up.
   */
  #define ACCUMULATE_ADC(obj) do{ \
    if (!hal.adc_ready()) next_sensor_state = adc_sensor_state; \
    else obj.sample(hal.adc_value()); \
  }while(0)

  ADCSensorState next_sensor_state = adc_sensor_state < SensorsReady ? (ADCSensorState)(int(adc_sensor_state) + 1) : StartSampling;

  switch (adc_sensor_state) {

    #pragma GCC diagnostic push
    #if __has_cpp_attribute(fallthrough)
      #pragma GCC diagnostic ignored "-Wimplicit-fallthrough"
    #endif

    case SensorsReady: {
      // All sensors have been read. Stay in this state for a few
      // ISRs to save on calls to temp update/checking code below.
      constexpr int8_t extra_loops = MIN_ADC_ISR_LOOPS - static_cast<int8_t>(SensorsReady);
      static uint8_t delay_count = 0;
      if (extra_loops > 0) {
        if (delay_count == 0) delay_count = extra_loops;  // Init this delay
        if (--delay_count)                                // While delaying...
          next_sensor_state = SensorsReady;               // Retain this state (else, next state will be 0)
        break;
      }
      else {
        adc_sensor_state = StartSampling;                 // Fall-through to start sampling
        next_sensor_state = (ADCSensorState)(int(StartSampling) + 1);
      }
    }

    #pragma GCC diagnostic pop

    case StartSampling:                                   // Start of sampling loops. Do updates/checks.
      if (++temp_count >= OVERSAMPLENR) {                 // 10 * 16 * 1/(16000000/64/256)  = 164ms.
        temp_count = 0;
        readings_ready();
      }
      break;

    #if HAS_TEMP_ADC_0
      case PrepareTemp_0: hal.adc_start(TEMP_0_PIN); break;
      case MeasureTemp_0: ACCUMULATE_ADC(temp_hotend[0]); break;
    #endif

    #if HAS_TEMP_ADC_BED
      case PrepareTemp_BED: hal.adc_start(TEMP_BED_PIN); break;
      case MeasureTemp_BED: ACCUMULATE_ADC(TERN(HAS_BED_ZONES, temp_bed[0], temp_bed)); break;
    #endif

    #if HAS_BED_ZONES && BED_ZONES_COUNT > 1
      static constexpr pin_t _zone_sensor_pins[BED_ZONES_COUNT] = BED_ZONE_SENSOR_PINS;
      case PrepareTemp_BED_ZONE1: hal.adc_start(_zone_sensor_pins[1]); break;
      case MeasureTemp_BED_ZONE1: ACCUMULATE_ADC(temp_bed[1]); break;
    #endif
    #if HAS_BED_ZONES && BED_ZONES_COUNT > 2
      case PrepareTemp_BED_ZONE2: hal.adc_start(_zone_sensor_pins[2]); break;
      case MeasureTemp_BED_ZONE2: ACCUMULATE_ADC(temp_bed[2]); break;
    #endif
    #if HAS_BED_ZONES && BED_ZONES_COUNT > 3
      case PrepareTemp_BED_ZONE3: hal.adc_start(_zone_sensor_pins[3]); break;
      case MeasureTemp_BED_ZONE3: ACCUMULATE_ADC(temp_bed[3]); break;
    #endif
    #if HAS_BED_ZONES && BED_ZONES_COUNT > 4
      case PrepareTemp_BED_ZONE4: hal.adc_start(_zone_sensor_pins[4]); break;
      case MeasureTemp_BED_ZONE4: ACCUMULATE_ADC(temp_bed[4]); break;
    #endif
    #if HAS_BED_ZONES && BED_ZONES_COUNT > 5
      case PrepareTemp_BED_ZONE5: hal.adc_start(_zone_sensor_pins[5]); break;
      case MeasureTemp_BED_ZONE5: ACCUMULATE_ADC(temp_bed[5]); break;
    #endif
    #if HAS_BED_ZONES && BED_ZONES_COUNT > 6
      case PrepareTemp_BED_ZONE6: hal.adc_start(_zone_sensor_pins[6]); break;
      case MeasureTemp_BED_ZONE6: ACCUMULATE_ADC(temp_bed[6]); break;
    #endif
    #if HAS_BED_ZONES && BED_ZONES_COUNT > 7
      case PrepareTemp_BED_ZONE7: hal.adc_start(_zone_sensor_pins[7]); break;
      case MeasureTemp_BED_ZONE7: ACCUMULATE_ADC(temp_bed[7]); break;
    #endif
    #if HAS_BED_ZONES && BED_ZONES_COUNT > 8
      case PrepareTemp_BED_ZONE8: hal.adc_start(_zone_sensor_pins[8]); break;
      case MeasureTemp_BED_ZONE8: ACCUMULATE_ADC(temp_bed[8]); break;
    #endif
    #if HAS_BED_ZONES && BED_ZONES_COUNT > 9
      case PrepareTemp_BED_ZONE9: hal.adc_start(_zone_sensor_pins[9]); break;
      case MeasureTemp_BED_ZONE9: ACCUMULATE_ADC(temp_bed[9]); break;
    #endif
    #if HAS_BED_ZONES && BED_ZONES_COUNT > 10
      case PrepareTemp_BED_ZONE10: hal.adc_start(_zone_sensor_pins[10]); break;
      case MeasureTemp_BED_ZONE10: ACCUMULATE_ADC(temp_bed[10]); break;
    #endif
    #if HAS_BED_ZONES && BED_ZONES_COUNT > 11
      case PrepareTemp_BED_ZONE11: hal.adc_start(_zone_sensor_pins[11]); break;
      case MeasureTemp_BED_ZONE11: ACCUMULATE_ADC(temp_bed[11]); break;
    #endif
    #if HAS_BED_ZONES && BED_ZONES_COUNT > 12
      case PrepareTemp_BED_ZONE12: hal.adc_start(_zone_sensor_pins[12]); break;
      case MeasureTemp_BED_ZONE12: ACCUMULATE_ADC(temp_bed[12]); break;
    #endif
    #if HAS_BED_ZONES && BED_ZONES_COUNT > 13
      case PrepareTemp_BED_ZONE13: hal.adc_start(_zone_sensor_pins[13]); break;
      case MeasureTemp_BED_ZONE13: ACCUMULATE_ADC(temp_bed[13]); break;
    #endif
    #if HAS_BED_ZONES && BED_ZONES_COUNT > 14
      case PrepareTemp_BED_ZONE14: hal.adc_start(_zone_sensor_pins[14]); break;
      case MeasureTemp_BED_ZONE14: ACCUMULATE_ADC(temp_bed[14]); break;
    #endif
    #if HAS_BED_ZONES && BED_ZONES_COUNT > 15
      case PrepareTemp_BED_ZONE15: hal.adc_start(_zone_sensor_pins[15]); break;
      case MeasureTemp_BED_ZONE15: ACCUMULATE_ADC(temp_bed[15]); break;
    #endif

    #if HAS_TEMP_ADC_CHAMBER
      case PrepareTemp_CHAMBER: hal.adc_start(TEMP_CHAMBER_PIN); break;
      case MeasureTemp_CHAMBER: ACCUMULATE_ADC(temp_chamber); break;
    #endif

    #if HAS_TEMP_ADC_COOLER
      case PrepareTemp_COOLER: hal.adc_start(TEMP_COOLER_PIN); break;
      case MeasureTemp_COOLER: ACCUMULATE_ADC(temp_cooler); break;
    #endif

    #if HAS_TEMP_ADC_PROBE
      case PrepareTemp_PROBE: hal.adc_start(TEMP_PROBE_PIN); break;
      case MeasureTemp_PROBE: ACCUMULATE_ADC(temp_probe); break;
    #endif

    #if HAS_TEMP_ADC_BOARD
      case PrepareTemp_BOARD: hal.adc_start(TEMP_BOARD_PIN); break;
      case MeasureTemp_BOARD: ACCUMULATE_ADC(temp_board); break;
    #endif

    #if HAS_TEMP_ADC_SOC
      case PrepareTemp_SOC: hal.adc_start(TEMP_SOC_PIN); break;
      case MeasureTemp_SOC: ACCUMULATE_ADC(temp_soc); break;
    #endif

    #if HAS_TEMP_ADC_REDUNDANT
      case PrepareTemp_REDUNDANT: hal.adc_start(TEMP_REDUNDANT_PIN); break;
      case MeasureTemp_REDUNDANT: ACCUMULATE_ADC(temp_redundant); break;
    #endif

    #if HAS_TEMP_ADC_1
      case PrepareTemp_1: hal.adc_start(TEMP_1_PIN); break;
      case MeasureTemp_1: ACCUMULATE_ADC(temp_hotend[1]); break;
    #endif

    #if HAS_TEMP_ADC_2
      case PrepareTemp_2: hal.adc_start(TEMP_2_PIN); break;
      case MeasureTemp_2: ACCUMULATE_ADC(temp_hotend[2]); break;
    #endif

    #if HAS_TEMP_ADC_3
      case PrepareTemp_3: hal.adc_start(TEMP_3_PIN); break;
      case MeasureTemp_3: ACCUMULATE_ADC(temp_hotend[3]); break;
    #endif

    #if HAS_TEMP_ADC_4
      case PrepareTemp_4: hal.adc_start(TEMP_4_PIN); break;
      case MeasureTemp_4: ACCUMULATE_ADC(temp_hotend[4]); break;
    #endif

    #if HAS_TEMP_ADC_5
      case PrepareTemp_5: hal.adc_start(TEMP_5_PIN); break;
      case MeasureTemp_5: ACCUMULATE_ADC(temp_hotend[5]); break;
    #endif

    #if HAS_TEMP_ADC_6
      case PrepareTemp_6: hal.adc_start(TEMP_6_PIN); break;
      case MeasureTemp_6: ACCUMULATE_ADC(temp_hotend[6]); break;
    #endif

    #if HAS_TEMP_ADC_7
      case PrepareTemp_7: hal.adc_start(TEMP_7_PIN); break;
      case MeasureTemp_7: ACCUMULATE_ADC(temp_hotend[7]); break;
    #endif

    #if HAS_FILWIDTH_ADC
      case Prepare_FILWIDTH: hal.adc_start(FILWIDTH_PIN); break;
      case Measure_FILWIDTH:
        if (!hal.adc_ready())
          next_sensor_state = adc_sensor_state; // Redo this state
        else {
          TERN_(FILAMENT_WIDTH_SENSOR, filwidth.accumulate(hal.adc_value()));
        }
      break;
    #endif

    #if HAS_FILWIDTH2_ADC
      case Prepare_FILWIDTH2: hal.adc_start(FILWIDTH2_PIN); break;
      case Measure_FILWIDTH2:
        if (!hal.adc_ready())
          next_sensor_state = adc_sensor_state; // Redo this state
        else {
          TERN_(FILAMENT_WIDTH_SENSOR, filwidth.accumulate(hal.adc_value()));
        }
      break;
    #endif

    #if ENABLED(POWER_MONITOR_CURRENT)
      case Prepare_POWER_MONITOR_CURRENT:
        hal.adc_start(POWER_MONITOR_CURRENT_PIN);
        break;
      case Measure_POWER_MONITOR_CURRENT:
        if (!hal.adc_ready()) next_sensor_state = adc_sensor_state; // Redo this state
        else power_monitor.add_current_sample(hal.adc_value());
        break;
    #endif

    #if ENABLED(POWER_MONITOR_VOLTAGE)
      case Prepare_POWER_MONITOR_VOLTAGE:
        hal.adc_start(POWER_MONITOR_VOLTAGE_PIN);
        break;
      case Measure_POWER_MONITOR_VOLTAGE:
        if (!hal.adc_ready()) next_sensor_state = adc_sensor_state; // Redo this state
        else power_monitor.add_voltage_sample(hal.adc_value());
        break;
    #endif

    #if HAS_JOY_ADC_X
      case PrepareJoy_X: hal.adc_start(JOY_X_PIN); break;
      case MeasureJoy_X: ACCUMULATE_ADC(joystick.x); break;
    #endif

    #if HAS_JOY_ADC_Y
      case PrepareJoy_Y: hal.adc_start(JOY_Y_PIN); break;
      case MeasureJoy_Y: ACCUMULATE_ADC(joystick.y); break;
    #endif

    #if HAS_JOY_ADC_Z
      case PrepareJoy_Z: hal.adc_start(JOY_Z_PIN); break;
      case MeasureJoy_Z: ACCUMULATE_ADC(joystick.z); break;
    #endif

    #if HAS_ADC_BUTTONS
      case Prepare_ADC_KEY: hal.adc_start(ADC_KEYPAD_PIN); break;
      case Measure_ADC_KEY:
        if (!hal.adc_ready())
          next_sensor_state = adc_sensor_state; // Redo this state
        else {
          static uint8_t ADCKey_holdoff = 0;              // Samples to ignore after a key is released
          raw_ADCKey_value = hal.adc_value();
          const bool key_down = raw_ADCKey_value <= 900UL * HAL_ADC_RANGE / 1024UL;
          if (ADCKey_holdoff)
            ADCKey_holdoff--;                             // Ignore release bounce
          else if (ADCKey_count < ADC_BUTTON_DEBOUNCE_DELAY) {
            // Sample a press for ADC_BUTTON_DEBOUNCE_DELAY samples, keeping the lowest reading.
            // Once a press begins, the count runs on through any release, so a short tap is still seen.
            if (key_down) {
              if (!ADCKey_count) ADCKey_seen = false;
              NOMORE(current_ADCKey_raw, raw_ADCKey_value);
              ADCKey_count++;
            }
            else if (ADCKey_count)
              ADCKey_count++;
          }
          else if (!key_down && ADCKey_seen) {            // Released after the UI saw the key
            ADCKey_count = 0;
            current_ADCKey_raw = HAL_ADC_RANGE;
            ADCKey_holdoff = 3;
          }
        }
        break;
    #endif // HAS_ADC_BUTTONS

    case StartupDelay: break;

  } // switch(adc_sensor_state)

  // Go to the next state
  adc_sensor_state = next_sensor_state;

  /**
   * Additional ~1kHz Tasks
   */

  // Check fan tachometers
  TERN_(HAS_FANCHECK, fan_check.update_tachometers());

  // Poll endstops state, if required
  endstops.poll();

  // Periodically call the planner timer service routine
  planner.isr();
}

#if HAS_TEMP_SENSOR
  /**
   * Print a single heater state in the form:
   *     Extruder: " T0:nnn.nn /nnn.nn"
   *     With ADC: " T0:nnn.nn /nnn.nn (nnn.nn)"
   *          Bed: " B:nnn.nn /nnn.nn"
   *     Bed zone: " BZ0:nnn.nn /nnn.nn"  (BED_ZONES)
   *      Chamber: " C:nnn.nn /nnn.nn"
   *        Probe: " P:nnn.nn"
   *       Cooler: " L:nnn.nn /nnn.nn"
   *        Board: " M:nnn.nn"
   *          SoC: " S:nnn.nn"
   *    Redundant: " R:nnn.nn /nnn.nn"
   */
  static void print_heater_state(const heater_id_t e, const celsius_float_t c, const celsius_float_t t
    OPTARG(SHOW_TEMP_ADC_VALUES, const float r)
  ) {
    char k;
    bool show_t = true;
    switch (e) {
      default:
        #if HAS_TEMP_HOTEND
          k = 'T'; break;
        #endif
      #if HAS_TEMP_BED
        case H_BED: k = 'B'; break;
      #endif
      #if HAS_TEMP_CHAMBER
        case H_CHAMBER: k = 'C'; break;
      #endif
      #if HAS_TEMP_PROBE
        case H_PROBE: k = 'P'; show_t = false; break;
      #endif
      #if HAS_TEMP_COOLER
        case H_COOLER: k = 'L'; break;
      #endif
      #if HAS_TEMP_BOARD
        case H_BOARD: k = 'M'; show_t = false; break;
      #endif
      #if HAS_TEMP_SOC
        case H_SOC: k = 'S'; show_t = false; break;
      #endif
      #if HAS_TEMP_REDUNDANT
        case H_REDUNDANT: k = 'R'; break;
      #endif
    }
    #ifndef HEATER_STATE_FLOAT_PRECISION
      #define HEATER_STATE_FLOAT_PRECISION _MIN(SERIAL_FLOAT_PRECISION, 2)
    #endif

    // Print directly. Formatting the floats with SString / p_float_t calls dtostrf, which
    // links in the whole libc float formatter (about 1.7 KB on AVR).
    SERIAL_CHAR(' ', k);
    if (TERN0(HAS_MULTI_HOTEND, e >= 0)) SERIAL_CHAR('0' + e);
    SERIAL_CHAR(':');
    SERIAL_ECHO(p_float_t(c, HEATER_STATE_FLOAT_PRECISION));
    if (show_t) { SERIAL_ECHOPGM(" /"); SERIAL_ECHO(p_float_t(t, HEATER_STATE_FLOAT_PRECISION)); }
    #if ENABLED(SHOW_TEMP_ADC_VALUES)
      // Temperature MAX SPI boards do not have an OVERSAMPLENR defined
      SERIAL_ECHOPGM(" (", TERN(HAS_MAXTC_LIBRARIES, k == 'T', false) ? r : r * RECIPROCAL(OVERSAMPLENR));
      SERIAL_CHAR(')');
    #endif
    delay(2);
  }

  /**
   * Print all heater states followed by power data on a single line.
   * See print_heater_state for heater output strings.
   * Power output strings are in the format:
   *     Extruder: " @:nnn"
   *      Hotends: " @0:nnn @1:nnn ..."
   *          Bed: " B@:nnn"
   *      Peltier: " P@:H/C"
   *      Chamber: " C@:nnn"
   *       Cooler: " L@:nnn"
   *    Bed zones: " BZ0@:nnn BZ1@:nnn ..."  (BED_ZONES)
   */
  void Temperature::print_heater_states(const int8_t target_extruder
    OPTARG(HAS_TEMP_REDUNDANT, const bool include_r/*=false*/)
  ) {
    #if HAS_TEMP_HOTEND
      print_heater_state(H_NONE, degHotend(target_extruder), degTargetHotend(target_extruder) OPTARG(SHOW_TEMP_ADC_VALUES, rawHotendTemp(target_extruder)));
    #endif

    #if HAS_HEATED_BED
      #if ENABLED(BED_TEMP_COMP)
        celsius_float_t bedDisp = degBed();
        celsius_float_t bedTargetDisp = degTargetBed();
        if (degTargetBed() > 65 && degTargetBed() <= 86) {
          bedDisp -= (5 * bedDisp) / degTargetBed();
          bedTargetDisp -= 5;
        }
        else if (degTargetBed() > 86 && degTargetBed() <= 127) {
          bedDisp -= (7 * bedDisp) / degTargetBed();
          bedTargetDisp -= 7;
        }
        print_heater_state(H_BED, bedDisp, bedTargetDisp OPTARG(SHOW_TEMP_ADC_VALUES, rawBedTemp()));
      #else
        // With zones, B: is the hottest active zone and its highest target
        print_heater_state(H_BED, degBed(), degTargetBed() OPTARG(SHOW_TEMP_ADC_VALUES, rawBedTemp()));
      #endif
      #if HAS_BED_ZONES
        // Report each zone as " BZ0:actual /target"
        for (uint8_t z = 0; z < BED_ZONES_COUNT; z++) {
          const char zc = z < 10 ? '0' + z : 'A' + z - 10; // hex for zones 10-15
          SERIAL_ECHOPGM(" BZ");
          SERIAL_CHAR(zc, ':');
          SERIAL_ECHO(p_float_t(temp_bed[z].celsius, HEATER_STATE_FLOAT_PRECISION));
          SERIAL_ECHOPGM(" /");
          SERIAL_ECHO(p_float_t((celsius_float_t)temp_bed[z].target, HEATER_STATE_FLOAT_PRECISION));
        }
      #endif
    #endif

    #if HAS_TEMP_CHAMBER
      print_heater_state(H_CHAMBER, degChamber(), TERN0(HAS_HEATED_CHAMBER, degTargetChamber()) OPTARG(SHOW_TEMP_ADC_VALUES, rawChamberTemp()));
    #endif
    #if HAS_TEMP_PROBE
      print_heater_state(H_PROBE, degProbe(), 0 OPTARG(SHOW_TEMP_ADC_VALUES, rawProbeTemp()));
    #endif
    #if HAS_TEMP_COOLER
      print_heater_state(H_COOLER, degCooler(), TERN0(HAS_COOLER, degTargetCooler()) OPTARG(SHOW_TEMP_ADC_VALUES, rawCoolerTemp()));
    #endif
    #if HAS_TEMP_BOARD
      print_heater_state(H_BOARD, degBoard(), 0 OPTARG(SHOW_TEMP_ADC_VALUES, rawBoardTemp()));
    #endif
    #if HAS_TEMP_SOC
      print_heater_state(H_SOC, degSoc(), 0 OPTARG(SHOW_TEMP_ADC_VALUES, rawSocTemp()));
    #endif
    #if HAS_TEMP_REDUNDANT
      if (include_r) print_heater_state(H_REDUNDANT, degRedundant(), degRedundantTarget() OPTARG(SHOW_TEMP_ADC_VALUES, rawRedundantTemp()));
    #endif
    #if HAS_MULTI_HOTEND
      HOTEND_LOOP() print_heater_state(static_cast<heater_id_t>(e), degHotend(e), degTargetHotend(e) OPTARG(SHOW_TEMP_ADC_VALUES, rawHotendTemp(e)));
    #endif
    SString<120> s(F(" @:"), getHeaterPower(static_cast<heater_id_t>(target_extruder)));
    #if HAS_HEATED_BED
      s.append(F(" B@:"), getHeaterPower(H_BED));
      #if HAS_BED_ZONES
        for (uint8_t z = 0; z < BED_ZONES_COUNT; z++) {
          const char zc = z < 10 ? '0' + z : 'A' + z - 10;
          s.append(F(" BZ"), zc, F("@:"), temp_bed[z].soft_pwm_amount);
        }
      #else
        TERN_(PELTIER_BED, s.append(F(" P@:"), temp_bed.peltier_dir_heating ? 'H' : 'C'));
      #endif
    #endif
    TERN_(HAS_HEATED_CHAMBER, s.append(F(" C@:"), getHeaterPower(H_CHAMBER)));
    TERN_(HAS_COOLER,         s.append(F(" L@:"), getHeaterPower(H_COOLER)));
    #if HAS_MULTI_HOTEND
      HOTEND_LOOP() s.append(F(" @"), e, ':', getHeaterPower(static_cast<heater_id_t>(e)));
    #endif
    s.echo();
  }

  #if ENABLED(AUTO_REPORT_TEMPERATURES)
    AutoReporter<Temperature::AutoReportTemp> Temperature::auto_reporter;
    void Temperature::AutoReportTemp::report() {
      if (marlin.is_heating()) return;
      print_heater_states(motion.extruder OPTARG(HAS_TEMP_REDUNDANT, ENABLED(AUTO_REPORT_REDUNDANT)));
      SERIAL_EOL();
    }
  #endif

  #if HAS_HOTEND && HAS_STATUS_MESSAGE
    void Temperature::set_heating_message(const uint8_t e, const bool isM104/*=false*/) {
      const bool heating = isHeatingHotend(e);
      ui.status_printf(0,
        #if HAS_MULTI_HOTEND
          F("E%c " S_FMT), '1' + e
        #else
          F("E1 " S_FMT)
        #endif
        , heating ? GET_TEXT(MSG_HEATING) : GET_TEXT(MSG_COOLING)
      );

      if (isM104) {
        static uint8_t wait_e; wait_e = e;
        ui.set_status_reset_fn([]{
          const celsius_t c = degTargetHotend(wait_e);
          return c < 30 || degHotendNear(wait_e, c);
        });
      }
    }
  #endif

  // With BED_ZONES the bed has its own wait, over a mask of zones
  #if HAS_HEATED_BED && !HAS_BED_ZONES
    #define SHARED_BED_WAIT 1
  #endif

  #if HAS_TEMP_HOTEND || SHARED_BED_WAIT

    #ifndef MIN_COOLING_SLOPE_DEG
      #define MIN_COOLING_SLOPE_DEG 1.50
    #endif
    #ifndef MIN_COOLING_SLOPE_TIME
      #define MIN_COOLING_SLOPE_TIME 60
    #endif
    #ifndef MIN_COOLING_SLOPE_DEG_BED
      #define MIN_COOLING_SLOPE_DEG_BED 1.00
    #endif
    #ifndef MIN_COOLING_SLOPE_TIME_BED
      #define MIN_COOLING_SLOPE_TIME_BED 60
    #endif

    // Pick the value for the hotend (H) or the bed (B)
    #if HAS_TEMP_HOTEND && SHARED_BED_WAIT
      #define HOTEND_OR_BED(H,B) (is_bed ? (B) : (H))
    #elif SHARED_BED_WAIT
      #define HOTEND_OR_BED(H,B) (B)
    #else
      #define HOTEND_OR_BED(H,B) (H)
    #endif

    /**
     * Wait for a hotend (H_E0, H_E1, ...) or the bed (H_BED) to reach its target temperature.
     * Return false if the wait was canceled.
     */
    //static int s_cnt = 0;
    bool Temperature::wait_for_heater(const heater_id_t heater_id, const bool no_wait_for_cooling
      OPTARG(G26_CLICK_CAN_CANCEL, const bool click_to_cancel)
    ) {
      #if HAS_TEMP_HOTEND && SHARED_BED_WAIT
        const bool is_bed = heater_id == H_BED;
      #else
        constexpr bool is_bed = ENABLED(SHARED_BED_WAIT);
        UNUSED(heater_id);
      #endif
      const heater_info_t &heater = *HOTEND_OR_BED(
        static_cast<const heater_info_t*>(&temp_hotend[TERN0(HAS_MULTI_HOTEND, heater_id)]),
        static_cast<const heater_info_t*>(&temp_bed)
      );
      const int8_t report_extruder = HOTEND_OR_BED(heater_id, motion.extruder);
      const uint16_t residency_time = HOTEND_OR_BED(TEMP_RESIDENCY_TIME, TEMP_BED_RESIDENCY_TIME);
      const float cooling_slope_deg = HOTEND_OR_BED(MIN_COOLING_SLOPE_DEG, MIN_COOLING_SLOPE_DEG_BED);
      const millis_t cooling_slope_ms = SEC_TO_MS(HOTEND_OR_BED(MIN_COOLING_SLOPE_TIME, MIN_COOLING_SLOPE_TIME_BED));

      // With a residency time, loop until the temperature has stabilized, counting the time already spent in range.
      // Otherwise loop until the temperature is very close target.
      #define TEMP_CONDITIONS (residency_time ? !heater.settled(now_sec(), residency_time) \
                              : wants_to_cool ? heater.is_above_target() : heater.is_below_target())

      #if DISABLED(BUSY_WHILE_HEATING) && ENABLED(HOST_KEEPALIVE_FEATURE)
        KEEPALIVE_STATE(NOT_BUSY);
      #endif

      #if ENABLED(PRINTER_EVENT_LEDS)
        const celsius_float_t start_temp = heater.celsius;
        TERN_(HAS_TEMP_HOTEND, if (!is_bed) printerEventLEDs.onHotendHeatingStart());
        TERN_(HAS_HEATED_BED, if (is_bed) printerEventLEDs.onBedHeatingStart());
      #endif

      // Without a residency time the first test of TEMP_CONDITIONS needs to know the direction
      bool wants_to_cool = !residency_time && heater.is_above_target();
      celsius_float_t target_temp = -1.0, old_temp = 9999.0;
      millis_t now;
      MTimeout24 temp_timer, cool_timer;
      marlin.heatup_start();
      // The bed always goes through the loop once. A hotend only if it has to wait.
      for (bool once = is_bed; once || (marlin.is_heating() && TEMP_CONDITIONS); once = false) {
        // Target temperature might be changed during the loop
        //if (!(++s_cnt % 200)) SERIAL_ECHOLN("wait_for_heater");
        if (target_temp != heater.target) {
          wants_to_cool = heater.is_above_target();
          target_temp = heater.target;

          // Exit if S<lower>, continue if S<higher>, R<lower>, or R<higher>
          if (no_wait_for_cooling && wants_to_cool) break;
        }

        now = millis();
        if (temp_timer.elapsed(now)) { // Print temp & remaining time every 1s while waiting
          temp_timer.start(1000, now);
          print_heater_states(report_extruder);
          if (residency_time) {
            SString<20> s(F(" W:"));
            if (heater.is_in_range())
              s += long(residency_time) - long(heater.secs_in_range(now_sec()));
            else
              s += '?';
            s.echo();
          }
          SERIAL_EOL();
        }

        marlin.idle();
        gcode.reset_stepper_timeout(); // Keep steppers powered

        const celsius_float_t temp = heater.celsius;

        #if ENABLED(PRINTER_EVENT_LEDS)
          if (!wants_to_cool) {
            #if HAS_TEMP_HOTEND
              // Gradually change LED strip from violet to red as nozzle heats up
              if (!is_bed) printerEventLEDs.onHotendHeating(start_temp, temp, target_temp);
            #endif
            #if HAS_HEATED_BED
              // Gradually change LED strip from blue to violet as bed heats up
              if (is_bed) printerEventLEDs.onBedHeating(start_temp, temp, target_temp);
            #endif
          }
        #endif

        // Prevent a wait-forever situation if R is misused i.e. M109 R0
        if (wants_to_cool) {
          // Break after MIN_COOLING_SLOPE_TIME seconds
          // if the temperature did not drop at least MIN_COOLING_SLOPE_DEG
          if (cool_timer.elapsed(now)) {
            if (old_temp - temp < cooling_slope_deg) break;
            cool_timer.start(cooling_slope_ms, now);
            old_temp = temp;
          }
        }

        #if G26_CLICK_CAN_CANCEL
          if (click_to_cancel && ui.use_click()) {
            marlin.heatup_done();
            TERN_(HAS_MARLINUI_MENU, ui.quick_feedback());
          }
        #endif

      } // for ... is_heating ...

      // If wait_for_heatup is set, temperature was reached, no cancel
      // TODO: Use a common function to reset wait_for_heatup and update UI
      if (marlin.is_heating()) {
        marlin.heatup_done();
        #if HAS_TEMP_HOTEND
          if (!is_bed) {
            #if ENABLED(DWIN_CREALITY_LCD)
              hmiFlag.heat_flag = 0;
              duration_t elapsed = print_job_timer.duration();  // Print timer
              dwin_heat_time = elapsed.value;
            #elif ENABLED(SOVOL_SV06_RTS)
              update_time_value = RTS_UPDATE_VALUE;
              if (card.isStillPrinting()) rts.refreshTime();
              rts.start_print_flag = false;
            #elif ENABLED(CREALITY_RTS)
              update_time_value = RTS_UPDATE_VALUE;
            #endif
          }
        #endif
        ui.reset_status();
        #if HAS_TEMP_HOTEND
          TERN_(PRINTER_EVENT_LEDS, if (!is_bed) printerEventLEDs.onHeatingDone());
        #endif
        return true;
      }

      return false;
    } // Temperature::wait_for_heater

  #endif // HAS_TEMP_HOTEND || SHARED_BED_WAIT

  #if HAS_TEMP_HOTEND

    bool Temperature::wait_for_hotend(const uint8_t target_extruder, const bool no_wait_for_cooling/*=true*/
      OPTARG(G26_CLICK_CAN_CANCEL, const bool click_to_cancel/*=false*/)
    ) {
      #if ENABLED(AUTOTEMP)
        REMEMBER(1, autotemp.enabled, false);
      #endif
      return wait_for_heater(target_extruder, no_wait_for_cooling OPTARG(G26_CLICK_CAN_CANCEL, click_to_cancel));
    }

    #if ENABLED(WAIT_FOR_HOTEND)
      void Temperature::wait_for_hotend_heating(const uint8_t target_extruder) {
        // Only wait if the hotend is heating and isn't already in range
        if (isHeatingHotend(target_extruder) && !hotend_settled(target_extruder, 0)) {
          SERIAL_ECHOLNPGM(STR_WAIT_FOR_HOTEND);
          LCD_MESSAGE(MSG_HEATING);
          wait_for_settle(_BV(TERN0(HAS_MULTI_HOTEND, target_extruder)), false);
          ui.reset_status();
        }
      }
    #endif

  #endif // HAS_TEMP_HOTEND

  #if ENABLED(AUTOTEMP)

    void Temperature::_autotemp_update_from_hotend() {
      autotemp.oldt = 0;  // Don't smooth from a previous target
      TERN_(AUTOTEMP_PROPORTIONAL, autotemp.update(degTargetHotend(motion.extruder)));
    }

    /**
     * Called after changing tools to:
     *  - Reset or re-apply the default proportional autotemp factor.
     *  - Enable autotemp if the factor is non-zero.
     */
    void Temperature::autotemp_update() {
      _autotemp_update_from_hotend();
      autotemp.cfg.factor = TERN0(AUTOTEMP_PROPORTIONAL, AUTOTEMP_FACTOR_P);
      autotemp.enabled = autotemp.cfg.factor != 0;
    }

    /**
     * Called by the M104/M109 commands after setting Hotend Temperature
     */
    void Temperature::autotemp_M104_M109(const bool got_temp) {
      // Heater off? Stop autotemp so it won't set a new target.
      if (got_temp && !degTargetHotend(motion.extruder)) { autotemp.enabled = false; autotemp.last_target = 0; return; }

      // Only rebase on a new target, and not when it's just the target autotemp set (e.g., echoed by a host or TFT).
      if (got_temp && degTargetHotend(motion.extruder) != autotemp.last_target)
        _autotemp_update_from_hotend();

      if (parser.seenval('S')) autotemp.cfg.min = parser.value_celsius();
      if (parser.seenval('B')) autotemp.cfg.max = parser.value_celsius();

      // When AUTOTEMP_PROPORTIONAL is enabled, F0 disables autotemp.
      // Normally, leaving off F also disables autotemp.
      autotemp.cfg.factor = parser.seen('F') ? parser.value_float() : TERN0(AUTOTEMP_PROPORTIONAL, AUTOTEMP_FACTOR_P);
      autotemp.enabled = autotemp.cfg.factor != 0;
    }

    /**
     * Called every so often to adjust the hotend target temperature
     * based on the extrusion speed, which is calculated from the blocks
     * currently in the planner.
     */
    void Temperature::autotemp_task() {
      if (!autotemp.enabled) return;
      if (degTargetHotend(motion.extruder) < autotemp.cfg.min - 2) return; // Below the min?

      // Get a highest target proportion greater than zero
      float high = planner.get_high_e_speed();

      // Calculate a new target, with weighted correction for a drop
      float t = autotemp.calculate(high);

      #if WATCH_HOTENDS
        const celsius_t old_target = degTargetHotend(motion.extruder);
      #endif

      _setTargetHotend(t, motion.extruder);
      autotemp.last_target = degTargetHotend(motion.extruder);

      #if WATCH_HOTENDS
        // A new target sends Thermal Runaway back to TRFirstHeating, which relies on the heating watch.
        // Arm the watch if it's idle. Don't restart a running watch, or frequent changes would postpone it forever.
        // When the target drops, don't expect a running watch to reach more than the new target.
        if (degTargetHotend(motion.extruder) != old_target) {
          hotend_watch_t &watch = watch_hotend[TERN0(HAS_MULTI_HOTEND, motion.extruder)];
          if (watch.timer.enabled())
            NOMORE(watch.target, degTargetHotend(motion.extruder) - (THERMAL_PROTECTION_HYSTERESIS));
          else
            start_watching_hotend(motion.extruder);
        }
      #endif
    }

  #endif // AUTOTEMP

  #if HAS_HEATED_BED

    #if HAS_BED_ZONES

    #ifndef MIN_COOLING_SLOPE_DEG_BED
      #define MIN_COOLING_SLOPE_DEG_BED 1.00
    #endif
    #ifndef MIN_COOLING_SLOPE_TIME_BED
      #define MIN_COOLING_SLOPE_TIME_BED 60
    #endif

    // Wait for the zones in a mask. (Without zones wait_for_bed() is the shared wait_for_heater().)
    bool Temperature::wait_for_bed(const bool no_wait_for_cooling/*=true*/
      OPTARG(G26_CLICK_CAN_CANCEL, const bool click_to_cancel/*=false*/)
      OPTARG(HAS_BED_ZONES, const uint16_t mask/*=bed_zone_mask*/)
    ) {
      #define _BZM TERN_(HAS_BED_ZONES, mask)

      #if TEMP_BED_RESIDENCY_TIME > 0
        // Loop until the temperature has stabilized, counting the time already spent in range
        #define TEMP_BED_CONDITIONS (!bed_settled(TEMP_BED_RESIDENCY_TIME OPTARG(HAS_BED_ZONES, mask)))
      #else
        // Loop until the temperature is very close target
        #define TEMP_BED_CONDITIONS (wants_to_cool ? isCoolingBed(_BZM) : isHeatingBed(_BZM))
      #endif

      #if DISABLED(BUSY_WHILE_HEATING) && ENABLED(HOST_KEEPALIVE_FEATURE)
        KEEPALIVE_STATE(NOT_BUSY);
      #endif

      #if ENABLED(PRINTER_EVENT_LEDS)
        const celsius_float_t start_temp = degBed(_BZM);
        printerEventLEDs.onBedHeatingStart();
      #endif

      bool wants_to_cool = false;
      celsius_float_t target_temp = -1, old_temp = 9999;
      millis_t now;
      MTimeout24 temp_timer, cool_timer;
      marlin.heatup_start();
      do {
        //if (!(++s_cnt % 200)) SERIAL_ECHOLN("wait_for_bed");
        // Target temperature might be changed during the loop
        if (target_temp != degTargetBed(_BZM)) {
          // With zones, only cool when no zone still needs heating
          wants_to_cool = TERN_(HAS_BED_ZONES, !isHeatingBed(mask) &&) isCoolingBed(_BZM);
          target_temp = degTargetBed(_BZM);

          // Exit if S<lower>, continue if S<higher>, R<lower>, or R<higher>
          if (no_wait_for_cooling && wants_to_cool) break;
        }

        now = millis();
        if (temp_timer.elapsed(now)) { //Print Temp Reading every 1 second while heating up.
          temp_timer.start(1000, now);
          print_heater_states(motion.extruder);
          #if TEMP_BED_RESIDENCY_TIME > 0
            SString<20> s(F(" W:"));
            if (bed_in_range(_BZM))
              s += long(TEMP_BED_RESIDENCY_TIME) - long(bed_secs_in_range(now_sec() OPTARG(HAS_BED_ZONES, mask)));
            else
              s += '?';
            s.echo();
          #endif
          SERIAL_EOL();
        }

        marlin.idle();
        gcode.reset_stepper_timeout(); // Keep steppers powered

        const celsius_float_t temp = degBed(_BZM);

        #if ENABLED(PRINTER_EVENT_LEDS)
          // Gradually change LED strip from blue to violet as bed heats up
          if (!wants_to_cool) printerEventLEDs.onBedHeating(start_temp, temp, target_temp);
        #endif

        // Prevent a wait-forever situation if R is misused i.e. M190 R0
        if (wants_to_cool) {
          // Break after MIN_COOLING_SLOPE_TIME_BED seconds
          // if the temperature did not drop at least MIN_COOLING_SLOPE_DEG_BED
          if (cool_timer.elapsed(now)) {
            if (old_temp - temp < float(MIN_COOLING_SLOPE_DEG_BED)) break;
            cool_timer.start(SEC_TO_MS(MIN_COOLING_SLOPE_TIME_BED), now);
            old_temp = temp;
          }
        }

        #if G26_CLICK_CAN_CANCEL
          if (click_to_cancel && ui.use_click()) {
            marlin.heatup_done();
            TERN_(HAS_MARLINUI_MENU, ui.quick_feedback());
          }
        #endif

      } while (marlin.is_heating() && TEMP_BED_CONDITIONS);

      // If wait_for_heatup is set, temperature was reached, no cancel
      // TODO: Use a common function to reset wait_for_heatup and update UI
      if (marlin.is_heating()) {
        marlin.heatup_done();
        ui.reset_status();
        return true;
      }

      return false;
      #undef _BZM
    }

    #endif // HAS_BED_ZONES

    void Temperature::wait_for_bed_heating() {
      // Only wait if the bed is heating and isn't already in range
      if (isHeatingBed() && !bed_settled(0)) {
        SERIAL_ECHOLNPGM(STR_WAIT_FOR_BED);
        LCD_MESSAGE(MSG_BED_HEATING);
        wait_for_settle(HEATERS_BED, false);
        ui.reset_status();
      }
    }

  #endif // HAS_HEATED_BED

  #if HAS_TEMP_HOTEND || HAS_HEATED_BED

    // Called for each heater to find how long it has to go
    static uint16_t settle_secs(const bool residency, const uint16_t residency_secs, const uint16_t soak_secs) {
      return (residency ? residency_secs : 0) + soak_secs;
    }

    bool Temperature::heaters_settled(const uint16_t heaters, const bool residency, const uint16_t soak_secs/*=0*/) {
      const uint16_t sec = now_sec();
      #if HAS_TEMP_HOTEND
        HOTEND_LOOP() if (TEST(heaters, e) && temp_hotend[e].target
          && !temp_hotend[e].settled(sec, settle_secs(residency, TEMP_RESIDENCY_TIME, soak_secs))) return false;
      #endif
      #if HAS_HEATED_BED
        if ((heaters & HEATERS_BED) && degTargetBed()
          && !bed_settled(settle_secs(residency, TEMP_BED_RESIDENCY_TIME, soak_secs))) return false;
      #endif
      return true;
    }

    bool Temperature::wait_for_settle(const uint16_t heaters, const bool residency, const uint16_t soak_secs/*=0*/) {
      #if DISABLED(BUSY_WHILE_HEATING) && ENABLED(HOST_KEEPALIVE_FEATURE)
        KEEPALIVE_STATE(NOT_BUSY);
      #endif

      MTimeout24 temp_timer;
      bool soak_started = false;

      marlin.heatup_start();
      while (marlin.is_heating() && !heaters_settled(heaters, residency, soak_secs)) {
        const millis_t now = millis();

        // Report every second: the heaters, and how long until all of them have settled
        if (temp_timer.elapsed(now)) {
          temp_timer.start(1000, now);

          const uint16_t sec = now_sec();
          bool all_in_range = true;
          long remaining = 0;
          #if HAS_TEMP_HOTEND
            HOTEND_LOOP() if (TEST(heaters, e) && temp_hotend[e].target) {
              const long need = settle_secs(residency, TEMP_RESIDENCY_TIME, soak_secs);
              if (!temp_hotend[e].is_in_range()) all_in_range = false;
              remaining = _MAX(remaining, need - long(temp_hotend[e].secs_in_range(sec)));
            }
          #endif
          #if HAS_HEATED_BED
            if ((heaters & HEATERS_BED) && degTargetBed()) {
              const long need = settle_secs(residency, TEMP_BED_RESIDENCY_TIME, soak_secs);
              if (!bed_in_range()) all_in_range = false;
              remaining = _MAX(remaining, need - long(bed_secs_in_range(sec)));
            }
          #endif

          // Once every heater is in range, the rest of the time is the heat soak
          if (soak_secs && all_in_range && !soak_started) {
            soak_started = true;
            SERIAL_ECHOLN(F("Heat soak for "), remaining, C('s'));
          }

          print_heater_states(motion.extruder);
          if (all_in_range) SERIAL_ECHOPGM(" W:", remaining); else SERIAL_ECHOPGM(" W:?");
          SERIAL_EOL();
          #if HAS_STATUS_MESSAGE
            if (soak_secs && all_in_range)
              ui.status_printf(0, F(S_FMT " %lus"), GET_TEXT(MSG_HEAT_SOAK), remaining);
          #endif
        }

        marlin.idle();
        gcode.reset_stepper_timeout(); // Keep steppers powered
      }

      // If wait_for_heatup is set, the heaters settled, no cancel
      if (marlin.is_heating()) {
        marlin.heatup_done();
        ui.reset_status();
        return true;
      }

      return false;
    }

  #endif // HAS_TEMP_HOTEND || HAS_HEATED_BED

  #if HAS_TEMP_PROBE

    #ifndef MIN_DELTA_SLOPE_DEG_PROBE
      #define MIN_DELTA_SLOPE_DEG_PROBE 1.0
    #endif
    #ifndef MIN_DELTA_SLOPE_TIME_PROBE
      #define MIN_DELTA_SLOPE_TIME_PROBE 600
    #endif

    bool Temperature::wait_for_probe(const celsius_t target_temp, bool no_wait_for_cooling/*=true*/) {

      const bool wants_to_cool = isProbeAboveTemp(target_temp),
                 will_wait = !(wants_to_cool && no_wait_for_cooling);
      if (will_wait)
        SString<60>(F("Waiting for probe to "), wants_to_cool ? F("cool down") : F("heat up"), F(" to "), target_temp, F(" degrees.")).echoln();

      #if DISABLED(BUSY_WHILE_HEATING) && ENABLED(HOST_KEEPALIVE_FEATURE)
        KEEPALIVE_STATE(NOT_BUSY);
      #endif

      float old_temp = 9999;
      MTimeout24 temp_timer, delta_timer;
      marlin.heatup_start();
      while (will_wait && marlin.is_heating()) {

        // Print Temp Reading every 10 seconds while heating up.
        millis_t now = millis();
        if (temp_timer.elapsed(now)) {
          temp_timer.start(10000, now);
          print_heater_states(motion.extruder);
          SERIAL_EOL();
        }

        marlin.idle();
        gcode.reset_stepper_timeout(); // Keep steppers powered

        // Break after MIN_DELTA_SLOPE_TIME_PROBE seconds if the temperature
        // did not drop at least MIN_DELTA_SLOPE_DEG_PROBE. This avoids waiting
        // forever as the probe is not actively heated.
        if (delta_timer.elapsed(now)) {
          const float temp = degProbe(),
                      delta_temp = old_temp > temp ? old_temp - temp : temp - old_temp;
          if (delta_temp < float(MIN_DELTA_SLOPE_DEG_PROBE)) {
            SERIAL_ECHOLNPGM("Timed out waiting for probe temperature.");
            break;
          }
          delta_timer.start(SEC_TO_MS(MIN_DELTA_SLOPE_TIME_PROBE), now);
          old_temp = temp;
        }

        // Loop until the temperature is very close target
        if (!(wants_to_cool ? isProbeAboveTemp(target_temp) : isProbeBelowTemp(target_temp))) {
          SString<60>(wants_to_cool ? F("Cooldown") : F("Heatup"), F(" complete, target probe temperature reached.")).echoln();
          break;
        }
      }

      // If wait_for_heatup is set, temperature was reached, no cancel
      // TODO: Use a common function to reset wait_for_heatup and update UI
      if (marlin.is_heating()) {
        marlin.heatup_done();
        ui.reset_status();
        return true;
      }
      else if (will_wait)
        SERIAL_ECHOLNPGM("Canceled wait for probe temperature.");

      return false;
    }

  #endif // HAS_TEMP_PROBE

  #if HAS_HEATED_CHAMBER

    #ifndef MIN_COOLING_SLOPE_DEG_CHAMBER
      #define MIN_COOLING_SLOPE_DEG_CHAMBER 1.50
    #endif
    #ifndef MIN_COOLING_SLOPE_TIME_CHAMBER
      #define MIN_COOLING_SLOPE_TIME_CHAMBER 120
    #endif

    bool Temperature::wait_for_chamber(const bool no_wait_for_cooling/*=true*/) {
      #if TEMP_CHAMBER_RESIDENCY_TIME > 0
        MTimeout24 residency_timer; // Not running until the target is reached
        bool first_loop = true;
        // Loop until the temperature has stabilized
        #define TEMP_CHAMBER_CONDITIONS (!residency_timer.enabled() || residency_timer.pending(now))
      #else
        // Loop until the temperature is very close target
        #define TEMP_CHAMBER_CONDITIONS (wants_to_cool ? isCoolingChamber() : isHeatingChamber())
      #endif

      #if DISABLED(BUSY_WHILE_HEATING) && ENABLED(HOST_KEEPALIVE_FEATURE)
        KEEPALIVE_STATE(NOT_BUSY);
      #endif

      bool wants_to_cool = false;
      float target_temp = -1, old_temp = 9999;
      millis_t now;
      MTimeout24 temp_timer, cool_timer;
      marlin.heatup_start();
      do {
        // Target temperature might be changed during the loop
        if (target_temp != degTargetChamber()) {
          wants_to_cool = isCoolingChamber();
          target_temp = degTargetChamber();

          // Exit if S<lower>, continue if S<higher>, R<lower>, or R<higher>
          if (no_wait_for_cooling && wants_to_cool) break;
        }

        now = millis();
        if (temp_timer.elapsed(now)) { // Print Temp Reading every 1 second while heating up.
          temp_timer.start(1000, now);
          print_heater_states(motion.extruder);
          #if TEMP_CHAMBER_RESIDENCY_TIME > 0
            SString<20> s(F(" W:"));
            if (residency_timer.enabled())
              s += long(MS_TO_SEC(residency_timer.remaining(now) + 999)); // Seconds left, rounded up
            else
              s += '?';
            s.echo();
          #endif
          SERIAL_EOL();
        }

        marlin.idle();
        gcode.reset_stepper_timeout(); // Keep steppers powered

        const float temp = degChamber();

        #if TEMP_CHAMBER_RESIDENCY_TIME > 0

          const float temp_diff = ABS(target_temp - temp);

          if (!residency_timer.enabled()) {
            // Start the TEMP_CHAMBER_RESIDENCY_TIME timer when we reach target temp for the first time.
            if (temp_diff < TEMP_CHAMBER_WINDOW)
              residency_timer.start(SEC_TO_MS(TEMP_CHAMBER_RESIDENCY_TIME) + (first_loop ? SEC_TO_MS(TEMP_CHAMBER_RESIDENCY_TIME) / 3 : 0), now);
          }
          else if (temp_diff > TEMP_CHAMBER_HYSTERESIS) {
            // Restart the timer whenever the temperature falls outside the hysteresis.
            residency_timer.start(SEC_TO_MS(TEMP_CHAMBER_RESIDENCY_TIME), now);
          }

          first_loop = false;
        #endif // TEMP_CHAMBER_RESIDENCY_TIME > 0

        // Prevent a wait-forever situation if R is misused i.e. M191 R0
        if (wants_to_cool) {
          // Break after MIN_COOLING_SLOPE_TIME_CHAMBER seconds
          // if the temperature did not drop at least MIN_COOLING_SLOPE_DEG_CHAMBER
          if (cool_timer.elapsed(now)) {
            if (old_temp - temp < float(MIN_COOLING_SLOPE_DEG_CHAMBER)) break;
            cool_timer.start(SEC_TO_MS(MIN_COOLING_SLOPE_TIME_CHAMBER), now);
            old_temp = temp;
          }
        }
      } while (marlin.is_heating() && TEMP_CHAMBER_CONDITIONS);

      // If wait_for_heatup is set, temperature was reached, no cancel
      // TODO: Use a common function to reset wait_for_heatup and update UI
      if (marlin.is_heating()) {
        marlin.heatup_done();
        ui.reset_status();
        return true;
      }

      return false;
    }

  #endif // HAS_HEATED_CHAMBER

  #if HAS_COOLER

    #ifndef MIN_COOLING_SLOPE_DEG_COOLER
      #define MIN_COOLING_SLOPE_DEG_COOLER 1.50
    #endif
    #ifndef MIN_COOLING_SLOPE_TIME_COOLER
      #define MIN_COOLING_SLOPE_TIME_COOLER 120
    #endif

    bool Temperature::wait_for_cooler(const bool no_wait_for_cooling/*=true*/) {

      #if TEMP_COOLER_RESIDENCY_TIME > 0
        millis_t residency_start_ms = 0;
        bool first_loop = true;
        // Loop until the temperature has stabilized
        #define TEMP_COOLER_CONDITIONS (!residency_start_ms || PENDING(now, residency_start_ms, SEC_TO_MS(TEMP_COOLER_RESIDENCY_TIME)))
      #else
        // Loop until the temperature is very close target
        #define TEMP_COOLER_CONDITIONS (wants_to_cool ? isLaserHeating() : isLaserCooling())
      #endif

      #if DISABLED(BUSY_WHILE_HEATING) && ENABLED(HOST_KEEPALIVE_FEATURE)
        KEEPALIVE_STATE(NOT_BUSY);
      #endif

      bool wants_to_cool = false;
      float target_temp = -1, previous_temp = 9999;
      millis_t now, next_temp_ms = 0, next_cooling_check_ms = 0;
      marlin.heatup_start();
      do {
        // Target temperature might be changed during the loop
        if (target_temp != degTargetCooler()) {
          wants_to_cool = isLaserHeating();
          target_temp = degTargetCooler();

          // Exit if S<lower>, continue if S<higher>, R<lower>, or R<higher>
          if (no_wait_for_cooling && wants_to_cool) break;
        }

        now = millis();
        if (ELAPSED(now, next_temp_ms)) { // Print Temp Reading every 1 second while heating up.
          next_temp_ms = now + 1000UL;
          print_heater_states(motion.extruder);
          #if TEMP_COOLER_RESIDENCY_TIME > 0
            SString<20> s(F(" W:"));
            if (residency_start_ms)
              s += long((TEMP_COOLER_RESIDENCY_TIME) - MS_TO_SEC(now - residency_start_ms));
            else
              s += '?';
            s.echo();
          #endif
          SERIAL_EOL();
        }

        marlin.idle();
        gcode.reset_stepper_timeout(); // Keep steppers powered

        const celsius_float_t current_temp = degCooler();

        #if TEMP_COOLER_RESIDENCY_TIME > 0

          const celsius_float_t temp_diff = ABS(target_temp - current_temp);

          if (!residency_start_ms) {
            // Start the TEMP_COOLER_RESIDENCY_TIME timer when we reach target temp for the first time.
            if (temp_diff < TEMP_COOLER_WINDOW)
              residency_start_ms = now + (first_loop ? SEC_TO_MS(TEMP_COOLER_RESIDENCY_TIME) / 3 : 0);
          }
          else if (temp_diff > TEMP_COOLER_HYSTERESIS) {
            // Restart the timer whenever the temperature falls outside the hysteresis.
            residency_start_ms = now;
          }

          first_loop = false;
        #endif // TEMP_COOLER_RESIDENCY_TIME > 0

        // Prevent a wait-forever situation if R is misused i.e. M191 R0
        if (wants_to_cool) {
          // Break after MIN_COOLING_SLOPE_TIME_CHAMBER seconds
          // if the temperature did not drop at least MIN_COOLING_SLOPE_DEG_CHAMBER
          if (!next_cooling_check_ms || ELAPSED(now, next_cooling_check_ms)) {
            if (previous_temp - current_temp < float(MIN_COOLING_SLOPE_DEG_COOLER)) break;
            next_cooling_check_ms = now + SEC_TO_MS(MIN_COOLING_SLOPE_TIME_COOLER);
            previous_temp = current_temp;
          }
        }

      } while (marlin.is_heating() && TEMP_COOLER_CONDITIONS);

      // If wait_for_heatup is set, temperature was reached, no cancel
      // TODO: Use a common function to reset wait_for_heatup and update UI
      if (marlin.is_heating()) {
        marlin.heatup_done();
        ui.reset_status();
        return true;
      }

      return false;
    }
  #endif // HAS_COOLER

#endif // HAS_TEMP_SENSOR

#if ANY(PREHEAT_BEFORE_PROBING, PREHEAT_BEFORE_LEVELING)

  #define DEBUG_OUT ENABLED(DEBUG_LEVELING_FEATURE)
  #include "../core/debug_out.h"

  #if HAS_LEVELING_TEMP_EDIT
    Temperature::leveling_temp_t Temperature::leveling_temp; // Initialized by settings.load
  #else
    constexpr Temperature::leveling_temp_t Temperature::leveling_temp;
  #endif

  /**
   * Do preheating as required before leveling or probing.
   *  - If a preheat input is higher than the current target, raise the target temperature.
   *  - If a preheat input is higher than the current temperature, wait for stabilization.
   */
  void Temperature::preheat_for_probing(const bool early/*=false*/, const bool and_leveling/*=false*/) {
    DEBUG_ECHO(F("preheat_for_probing "), early, C(','), and_leveling, C(' '));

    #if HAS_HOTEND
      const celsius_t hotend_temp = and_leveling ? leveling_temp.hotend : PROBING_NOZZLE_TEMP;
      const bool wait_for_nozzle_heat = TERN0(HAS_HOTEND, hotend_temp > 0);
      const celsius_t hotendPreheat = wait_for_nozzle_heat && hotend_temp > degTargetHotend(0) ? hotend_temp : 0;
      if (hotendPreheat) {
        DEBUG_ECHO(F(" hotend ("), hotendPreheat, C(')'));
        setTargetHotend(hotendPreheat, 0);
      }
    #endif

    #if HAS_HEATED_BED
      const celsius_t bed_temp = TERN0(HAS_HEATED_BED, and_leveling ? leveling_temp.bed : PROBING_BED_TEMP);
      const bool wait_for_bed_heat = TERN0(HAS_HEATED_BED, bed_temp > 0);
      const celsius_t bedPreheat = wait_for_bed_heat && bed_temp > degTargetBed() ? bed_temp : 0;
      if (bedPreheat) {
        if (TERN0(HAS_HOTEND, wait_for_nozzle_heat && hotendPreheat)) DEBUG_ECHOPGM(" and ");
        DEBUG_ECHO(F(" bed ("), bedPreheat, C(')'));
        setTargetBed(bedPreheat);
      }
    #endif

    #ifdef LEVELING_HEAT_SOAK_TIME
      DEBUG_ECHO(F(" and soak for "), LEVELING_HEAT_SOAK_TIME, C('s'));
    #endif

    DEBUG_EOL();

    if (!early) {
      // Wait for the heaters to settle at their preheat temperatures, and then for the heat soak.
      // Time already spent in range counts, so heaters that have been there long enough (such as
      // after an earlier soak, or after a brief dip while the heaters were paused for probing)
      // are not waited for again.
      #ifdef LEVELING_HEAT_SOAK_TIME
        constexpr uint16_t soak_secs = LEVELING_HEAT_SOAK_TIME;
      #else
        constexpr uint16_t soak_secs = 0;
      #endif
      // With a preheat temperature that may be below the room (or chamber) temperature, a hotter
      // heater might never come into range of its target, so don't wait for it to cool down.
      constexpr celsius_t max_ambient = 50;
      const uint16_t heaters =
          TERN0(HAS_HOTEND, wait_for_nozzle_heat && (hotend_temp >= max_ambient || degHotend(0) < hotend_temp || temp_hotend[0].is_in_range()) ? 1 : 0)
        | TERN0(HAS_HEATED_BED, wait_for_bed_heat && (bed_temp >= max_ambient || degBed() < bed_temp || bed_in_range()) ? HEATERS_BED : 0);

      // Only announce a preheat when there is something to wait for. Each wait
      // clears the status line when it ends, so a notice with nothing to wait
      // for would be left on the display until something else replaced it.
      if (heaters && !heaters_settled(heaters, true, soak_secs)) {
        LCD_MESSAGE(MSG_PREHEATING);
        wait_for_settle(heaters, true, soak_secs);
      }
    }
  }

#endif // PREHEAT_BEFORE_PROBING || PREHEAT_BEFORE_LEVELING
