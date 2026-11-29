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

enum TempSensorID : uint8_t {
  #if ENABLED(PTC_PROBE)
    TSI_PROBE,
  #endif
  #if ENABLED(PTC_BED)
    TSI_BED,
  #endif
  #if ENABLED(PTC_HOTEND)
    TSI_EXT,
  #endif
  TSI_COUNT
};

typedef struct {
  uint8_t measurements;       // Max. number of measurements to be stored (35 - 80°C)
  celsius_t temp_resolution,  // Resolution in °C between measurements
            start_temp;       // Base measurement; z-offset == 0
} temp_calib_t;

/**
 * The measured Z offsets are stored in the "PTCC" block as raw calibration data (M871, G76),
 * only the arrays the build has. The struct holds just those arrays and is stored whole.
 */
struct ptc_settings_t : SettingsFeature<fourcc("PTCC"), 1> {
  #if ENABLED(PTC_PROBE)
    int16_t z_offsets_probe[PTC_PROBE_COUNT];   // (µm) M871 P I V
  #endif
  #if ENABLED(PTC_BED)
    int16_t z_offsets_bed[PTC_BED_COUNT];       // (µm) M871 B I V
  #endif
  #if ENABLED(PTC_HOTEND)
    int16_t z_offsets_hotend[PTC_HOTEND_COUNT]; // (µm) M871 E I V
  #endif

  static constexpr bool settings_raw() { return true; }
  static constexpr uint16_t settings_size() {
    return uint16_t(0
      + TERN0(PTC_PROBE, PTC_PROBE_COUNT) * sizeof(int16_t)
      + TERN0(PTC_BED, PTC_BED_COUNT) * sizeof(int16_t)
      + TERN0(PTC_HOTEND, PTC_HOTEND_COUNT) * sizeof(int16_t)
    );
  }
  void settings_reset();
  // Never used while stored whole (see SettingsItem::whole)
  void settings_save() const { SettingsIO::write(this, sizeof(*this)); }
  bool settings_load(const uint16_t ver, const uint16_t) { return ver == settings_version() && SettingsIO::read(this, sizeof(*this)); }

  // A new set of data ends any calibration in progress
  static void settings_did_change();
};

/**
 * Probe temperature compensation implementation.
 * Z-probes like the P.I.N.D.A V2 allow for compensation of
 * measurement errors/shifts due to changed temperature.
 */

class ProbeTempComp {
  public:

    static constexpr temp_calib_t cali_info[TSI_COUNT] = {
      #if ENABLED(PTC_PROBE)
        { PTC_PROBE_COUNT, PTC_PROBE_RES, PTC_PROBE_START },   // Probe
      #endif
      #if ENABLED(PTC_BED)
        { PTC_BED_COUNT, PTC_BED_RES, PTC_BED_START },   // Bed
      #endif
      #if ENABLED(PTC_HOTEND)
        { PTC_HOTEND_COUNT, PTC_HOTEND_RES, PTC_HOTEND_START }, // Extruder
      #endif
    };

    static ptc_settings_t settings;
    static int16_t *sensor_z_offsets[TSI_COUNT];

    static void reset_index() { calib_idx = 0; };
    static uint8_t get_index() { return calib_idx; }
    static void clear_all_offsets() {
      TERN_(PTC_PROBE, clear_offsets(TSI_PROBE));
      TERN_(PTC_BED, clear_offsets(TSI_BED));
      TERN_(PTC_HOTEND, clear_offsets(TSI_EXT));
    }
    static bool set_offset(const TempSensorID tsi, const uint8_t idx, const int16_t offset);
    static void print_offsets();
    static void prepare_new_calibration(const float init_meas_z);
    static void push_back_new_measurement(const TempSensorID tsi, const float meas_z);
    static bool finish_calibration(const TempSensorID tsi);
    static void set_enabled(const bool ena) { enabled = ena; }

    // Apply all temperature compensation adjustments
    static void apply_compensation(float &meas_z);

  private:
    static uint8_t calib_idx;
    static bool enabled;

    static void clear_offsets(const TempSensorID tsi);

    /**
     * Base value. Temperature compensation values will be deltas
     * to this value, set at first probe.
     */
    static float init_measurement;

    /**
     * Fit a linear function in measured temperature offsets
     * to allow generating values of higher temperatures.
     */
    static bool linear_regression(const TempSensorID tsi, float &k, float &d);

    static void compensate_measurement(const TempSensorID tsi, const celsius_t temp, float &meas_z);
};

extern ProbeTempComp ptc;
