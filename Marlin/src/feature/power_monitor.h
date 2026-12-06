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
#pragma once

#include "../inc/MarlinConfig.h"
#include "../module/settings/setting.h"

#define PM_SAMPLE_RANGE HAL_ADC_RANGE
#define PM_K_VALUE      6
#define PM_K_SCALE      6

template <const float & SCALE, int K_VALUE, int K_SCALE>
struct pm_lpf_t {
  uint32_t filter_buf;
  float value;
  void add_sample(const uint16_t sample) {
    filter_buf += (uint32_t(sample) << K_SCALE) - (filter_buf >> K_VALUE);
  }
  void capture() {
    value = filter_buf * (SCALE * (1.0f / (1UL << (PM_K_VALUE + PM_K_SCALE))));
  }
  void reset(uint16_t reset_value = 0) {
    filter_buf = uint32_t(reset_value) << (K_VALUE + K_SCALE);
    capture();
  }
};

// Power monitor display flags, stored in the "PMON" block.
#if ENABLED(POWER_MONITOR_CURRENT)
  SETTING_INFO_BOOL(PowerMonitorCurrent, false);  // M430 I - Display current on the LCD
#endif
#if ENABLED(POWER_MONITOR_VOLTAGE)
  SETTING_INFO_BOOL(PowerMonitorVoltage, false);  // M430 V - Display voltage on the LCD
#endif
#if HAS_POWER_MONITOR_WATTS
  SETTING_INFO_BOOL(PowerMonitorPower, false);    // M430 W - Display power on the LCD
#endif

struct power_monitor_settings_t : SettingsFeature<fourcc("PMON"), 1> {
  #if ENABLED(POWER_MONITOR_CURRENT)
    Setting<PowerMonitorCurrent> current;
  #endif
  #if ENABLED(POWER_MONITOR_VOLTAGE)
    Setting<PowerMonitorVoltage> voltage;
  #endif
  #if HAS_POWER_MONITOR_WATTS
    Setting<PowerMonitorPower> power;
  #endif
  #if HAS_POWER_MONITOR_WATTS && ENABLED(POWER_MONITOR_VOLTAGE)
    SETTINGS_STORED(current, voltage, power)
  #elif HAS_POWER_MONITOR_WATTS
    SETTINGS_STORED(current, power)
  #elif ENABLED(POWER_MONITOR_CURRENT)
    SETTINGS_STORED(current)
  #else
    SETTINGS_STORED(voltage)
  #endif
};

class PowerMonitor {
private:
  #if ENABLED(POWER_MONITOR_CURRENT)
    static constexpr float amps_adc_scale = (float(ADC_VREF_MV) / 1000.0f) / (POWER_MONITOR_VOLTS_PER_AMP * PM_SAMPLE_RANGE);
    static pm_lpf_t<amps_adc_scale, PM_K_VALUE, PM_K_SCALE> amps;
  #endif
  #if ENABLED(POWER_MONITOR_VOLTAGE)
    static constexpr float volts_adc_scale = (float(ADC_VREF_MV) / 1000.0f) / (POWER_MONITOR_VOLTS_PER_VOLT * PM_SAMPLE_RANGE);
    static pm_lpf_t<volts_adc_scale, PM_K_VALUE, PM_K_SCALE> volts;
  #endif

public:
  static power_monitor_settings_t settings;  // M430 flags to display current, voltage, power

  static MTimeout24 display_item_timer;
  static uint8_t display_item;

  PowerMonitor() { reset(); }

  #if ENABLED(POWER_MONITOR_CURRENT)
    FORCE_INLINE static float getAmps() { return amps.value + (POWER_MONITOR_CURRENT_OFFSET); }
    void add_current_sample(const uint16_t value) { amps.add_sample(value); }
  #endif

  #if ENABLED(POWER_MONITOR_VOLTAGE)
    FORCE_INLINE static float getVolts() { return volts.value + (POWER_MONITOR_VOLTAGE_OFFSET); }
    void add_voltage_sample(const uint16_t value) { volts.add_sample(value); }
  #else
    FORCE_INLINE static float getVolts() { return POWER_MONITOR_FIXED_VOLTAGE; }
  #endif

  #if HAS_POWER_MONITOR_WATTS
    FORCE_INLINE static float getPower() { return getAmps() * getVolts(); }
  #endif

  #if HAS_WIRED_LCD
    #if HAS_MARLINUI_U8GLIB && DISABLED(LIGHTWEIGHT_UI)
      FORCE_INLINE static bool display_enabled() {
        return false
          TERN_(POWER_MONITOR_CURRENT, || settings.current)
          TERN_(POWER_MONITOR_VOLTAGE, || settings.voltage)
          TERN_(HAS_POWER_MONITOR_WATTS, || settings.power);
      }
    #endif
    #if ENABLED(POWER_MONITOR_CURRENT)
      static void draw_current();
    #endif
    #if ENABLED(POWER_MONITOR_VOLTAGE)
      static void draw_voltage();
    #endif
    #if HAS_POWER_MONITOR_WATTS
      static void draw_power();
    #endif
  #endif

  static void reset() {
    #if ENABLED(POWER_MONITOR_CURRENT)
      amps.reset();
    #endif

    #if ENABLED(POWER_MONITOR_VOLTAGE)
      volts.reset();
    #endif

    #if HAS_MEDIA
      display_item_timer.cancel();
      display_item = 0;
    #endif
  }

  static void capture_values() {
    #if ENABLED(POWER_MONITOR_CURRENT)
     amps.capture();
    #endif
    #if ENABLED(POWER_MONITOR_VOLTAGE)
      volts.capture();
    #endif
  }
};

extern PowerMonitor power_monitor;
