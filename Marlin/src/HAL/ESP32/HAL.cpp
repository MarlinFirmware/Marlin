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
#ifdef ARDUINO_ARCH_ESP32

#include "../../inc/MarlinConfig.h"

#include <esp_system.h>
#if ESP_IDF_VERSION_MAJOR >= 5
  #include <esp_adc/adc_oneshot.h>
  #include <esp_adc/adc_cali_scheme.h>
#else
  #include <driver/adc.h>
  #include <esp_adc_cal.h>
#endif
#include <HardwareSerial.h>

#if ANY(USE_ESP32_TASK_WDT, USE_WATCHDOG)
  #include <esp_task_wdt.h>
#endif

#if ENABLED(USE_WATCHDOG)
  static TaskHandle_t watchdog_task; // The Marlin loop task, while the watchdog watches it
  static bool watchdog_unwatched;    // Set by watchdog_unwatch, until watchdog_rewatch
#endif

#if ENABLED(WIFISUPPORT)
  #include <ESPAsyncWebServer.h>
  #include "wifi/wifi.h"
  #if ENABLED(OTASUPPORT)
    #include "wifi/ota.h"
  #endif
  #if ENABLED(WEBSUPPORT)
    #include "wifi/spiffs.h"
    #include "wifi/web.h"
  #endif
#endif

#if ENABLED(ESP3D_WIFISUPPORT)
  DefaultSerial1 MSerial0(false, Serial2Socket);
#endif

// ------------------------
// Externs
// ------------------------

portMUX_TYPE MarlinHAL::spinlock = portMUX_INITIALIZER_UNLOCKED;
#if CONFIG_FREERTOS_UNICORE
  volatile uint8_t MarlinHAL::isr_off_count = 0;
#endif

// ------------------------
// Local defines
// ------------------------

#define V_REF 1100

// ------------------------
// Public Variables
// ------------------------

uint16_t MarlinHAL::adc_result;
pwm_pin_t MarlinHAL::pwm_pin_data[MAX_EXPANDER_BITS];

// ------------------------
// Private Variables
// ------------------------

#if ESP_IDF_VERSION_MAJOR >= 5
  #define ADC_ATTEN_MAX (ADC_ATTEN_DB_12 + 1)
  adc_oneshot_unit_handle_t adc1_handle;
  adc_cali_handle_t characteristics[ADC_ATTEN_MAX];
  adc_atten_t attenuations[SOC_ADC_MAX_CHANNEL_NUM] = {};
#else
  esp_adc_cal_characteristics_t characteristics[ADC_ATTEN_MAX];
  adc_atten_t attenuations[ADC1_CHANNEL_MAX] = {};
#endif
uint32_t thresholds[ADC_ATTEN_MAX];

#if ESP32_CLASSIC
  #define ADC1_WIDTH   ADC_WIDTH_BIT_12
  #define ADC1_RAW_MAX 4095
#else
  #define ADC1_WIDTH   adc_bits_width_t(ADC_WIDTH_BIT_DEFAULT) // 13-bit on the ESP32-S2, 12-bit on the ESP32-S3
  #define ADC1_RAW_MAX ((1 << SOC_ADC_MAX_BITWIDTH) - 1)
#endif

volatile int numPWMUsed = 0;
volatile struct { pin_t pin; int value; } pwmState[MAX_PWM_PINS];

pin_t chan_pin[CHANNEL_MAX_NUM + 1] = { 0 }; // PWM capable IOpins - not 0 or >33 on ESP32

struct {
  uint32_t freq; // ledcReadFreq doesn't work if a duty hasn't been set yet!
  uint16_t res;
} pwmInfo[(CHANNEL_MAX_NUM + 1) / 2];

// ------------------------
// Public functions
// ------------------------

#if ENABLED(WIFI_CUSTOM_COMMAND)

  bool wifi_custom_command(char * const command_ptr) {
    #if ENABLED(ESP3D_WIFISUPPORT)
      // ESP3D commands such as a WiFi scan or a file system format can take longer
      // than the watchdog timeout, and can't refresh the watchdog themselves.
      hal.watchdog_unwatch();
      const bool handled = esp3dlib.parse(command_ptr);
      hal.watchdog_rewatch();
      return handled;
    #else
      UNUSED(command_ptr);
      return false;
    #endif
  }

#endif

#if ENABLED(USE_ESP32_EXIO)

  HardwareSerial YSerial2(2);

  void Write_EXIO(uint8_t IO, uint8_t v) {
    if (hal.isr_state()) {
      hal.isr_off();
      YSerial2.write(0x80 | (((char)v) << 5) | (IO - 100));
      hal.isr_on();
    }
    else
      YSerial2.write(0x80 | (((char)v) << 5) | (IO - 100));
  }

#endif

#if HAS_NATIVE_USB_SERIAL && CONFIG_IDF_TARGET_ESP32S3
  // On the ESP32-S3 the ESP-IDF console writes to the native USB port as well as UART0.
  // Keep ESP-IDF log lines off the native USB port: a host reads them as G-code (see NativeUSBSerial.h).
  static int log_to_uart0(const char *fmt, va_list args) {
    char buf[160];
    const int len = vsnprintf(buf, sizeof(buf), fmt, args);
    if (len > 0) flushableSerial.write((const uint8_t*)buf, _MIN(len, int(sizeof(buf) - 1)));
    return len;
  }
#endif

#if ANY(USE_ESP32_TASK_WDT, USE_WATCHDOG)

  // Set the Task Watchdog timeout, with reset on timeout
  static void task_wdt_init(const uint32_t timeout_s) {
    #if ESP_IDF_VERSION_MAJOR >= 5
      // Arduino has already started the Task Watchdog for the idle task
      const esp_task_wdt_config_t config = {
        .timeout_ms = timeout_s * 1000,
        .idle_core_mask = TERN0(CONFIG_ESP_TASK_WDT_CHECK_IDLE_TASK_CPU0, BIT(0)) | TERN0(CONFIG_ESP_TASK_WDT_CHECK_IDLE_TASK_CPU1, BIT(1)),
        .trigger_panic = true
      };
      if (esp_task_wdt_reconfigure(&config) == ESP_ERR_INVALID_STATE) esp_task_wdt_init(&config);
    #else
      esp_task_wdt_init(timeout_s, true);
    #endif
  }

#endif

#if HAS_TMC_HW_SERIAL

  // ESP32 uses a GPIO matrix that allows pins to be assigned to hardware serial ports.
  // Without pins, begin() would route the port to its default pins (for Serial1, flash pins
  // on most modules) and they'd stay routed, so start it once on the board's pins.
  void tmc_hw_serial_begin(HardwareSerial &serial, const uint32_t baud) {
    #if defined(HARDWARE_SERIAL1_RX) && defined(HARDWARE_SERIAL1_TX)
      if (&serial == &Serial1) return serial.begin(baud, SERIAL_8N1, HARDWARE_SERIAL1_RX, HARDWARE_SERIAL1_TX);
    #endif
    #if defined(HARDWARE_SERIAL2_RX) && defined(HARDWARE_SERIAL2_TX)
      if (&serial == &Serial2) return serial.begin(baud, SERIAL_8N1, HARDWARE_SERIAL2_RX, HARDWARE_SERIAL2_TX);
    #endif
    serial.begin(baud);
  }

#endif

void MarlinHAL::init_board() {
  #if HAS_NATIVE_USB_SERIAL && CONFIG_IDF_TARGET_ESP32S3
    esp_log_set_vprintf(log_to_uart0);
  #endif
  #if ENABLED(USE_ESP32_TASK_WDT)
    task_wdt_init(10);
  #endif
  // Initialize the i2s peripheral only if the I2S stepper stream is enabled.
  // The following initialization is performed after Serial1 and Serial2 are defined as
  // their native pins might conflict with the i2s stream even when they are remapped.
  #if ENABLED(USE_ESP32_EXIO)
    YSerial2.begin(460800 * 3, SERIAL_8N1, 16, 17);
  #elif ENABLED(I2S_STEPPER_STREAM)
    i2s_init();
  #endif

  // Start WiFi last. wifi_init() waits for the network, and until the expander
  // is running its outputs (heaters, fans, ...) hold whatever state they powered up in.
  #if ENABLED(ESP3D_WIFISUPPORT)
    esp3dlib.init();
  #elif ENABLED(WIFISUPPORT)
    wifi_init();
    TERN_(OTASUPPORT, OTA_init());
    #if ENABLED(WEBSUPPORT)
      spiffs_init();
      web_init();
    #endif
    server.begin();
  #endif
}

void MarlinHAL::idletask() {
  #if ALL(WIFISUPPORT, OTASUPPORT)
    OTA_handle();
  #endif
  TERN_(ESP3D_WIFISUPPORT, esp3dlib.idletask());
}

uint8_t MarlinHAL::get_reset_source() {
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON:  return RST_POWER_ON;   // Includes the EN pin
    case ESP_RST_EXT:      return RST_EXTERNAL;
    case ESP_RST_BROWNOUT: return RST_BROWN_OUT;
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT:      return RST_WATCHDOG;
    case ESP_RST_SW:
    case ESP_RST_PANIC:    return RST_SOFTWARE;   // Restarted by software, or after a crash
    default:               return 0;
  }
}

void MarlinHAL::reboot() { ESP.restart(); }

void MarlinHAL::get_uid(uint32_t * const uid) {
  // The first octet of the MAC address is the lowest byte. Give the octets in the order they are written.
  const uint64_t mac = ESP.getEfuseMac();
  const uint8_t * const m = (const uint8_t*)&mac;
  uid[0] = (uint32_t(m[0]) << 8) | m[1];
  uid[1] = (uint32_t(m[2]) << 24) | (uint32_t(m[3]) << 16) | (uint32_t(m[4]) << 8) | m[5];
}

// Restart, as there's no in-application firmware update
void flashFirmware(const int16_t) { hal.reboot(); }

// return free memory between end of heap (or end bss) and whatever is current
int MarlinHAL::freeMemory() { return ESP.getFreeHeap(); }

// ------------------------
// Watchdog Timer
// ------------------------

#if ENABLED(USE_WATCHDOG)

  #define WDT_TIMEOUT_S TERN(WATCHDOG_DURATION_8S, 8, 4) // 4 or 8 second timeout

  void watchdogSetup() {
    // do whatever. don't remove this function.
  }

  // The IDF Task Watchdog is already running for the idle task. Set the timeout,
  // reset on timeout, and watch the Marlin loop task, which calls watchdog_refresh().
  void MarlinHAL::watchdog_init() {
    task_wdt_init(WDT_TIMEOUT_S);
    watchdog_task = xTaskGetCurrentTaskHandle();
    esp_task_wdt_add(watchdog_task);
  }

  // Reset watchdog. ESP3DLib may call Marlin code that does this from its own task,
  // or from the loop task while the watchdog isn't watching it (watchdog_unwatch).
  void MarlinHAL::watchdog_refresh() {
    if (xTaskGetCurrentTaskHandle() == watchdog_task) esp_task_wdt_reset();
  }

  void MarlinHAL::watchdog_unwatch() {
    if (!watchdog_task) return;
    esp_task_wdt_delete(watchdog_task);
    watchdog_task = nullptr;
    watchdog_unwatched = true;
  }

  void MarlinHAL::watchdog_rewatch() {
    if (!watchdog_unwatched) return;
    watchdog_unwatched = false;
    watchdog_task = xTaskGetCurrentTaskHandle();
    esp_task_wdt_add(watchdog_task);
  }

#endif

// ------------------------
// ADC
// ------------------------

#ifndef ADC_REFERENCE_VOLTAGE
  #define ADC_REFERENCE_VOLTAGE 3.3
#endif

#if ESP_IDF_VERSION_MAJOR >= 5

// https://docs.espressif.com/projects/esp-idf/en/release-v5.1/esp32/api-reference/peripherals/adc_oneshot.html
adc_channel_t get_channel(int pin) {
  adc_unit_t unit;
  adc_channel_t chan;
  if (adc_oneshot_io_to_channel(pin, &unit, &chan) == ESP_OK && unit == ADC_UNIT_1) return chan;
  return adc_channel_t(SOC_ADC_MAX_CHANNEL_NUM);
}

void adc1_set_attenuation(adc_channel_t chan, adc_atten_t atten) {
  if (chan < SOC_ADC_MAX_CHANNEL_NUM && attenuations[chan] != atten) {
    adc_oneshot_chan_cfg_t config = {};
    config.atten = atten;
    config.bitwidth = ADC_BITWIDTH_12;
    adc_oneshot_config_channel(adc1_handle, chan, &config);
    attenuations[chan] = atten;
  }
}

void MarlinHAL::adc_init() {
  adc_oneshot_unit_init_cfg_t unit_config = {};
  unit_config.unit_id = ADC_UNIT_1;
  adc_oneshot_new_unit(&unit_config, &adc1_handle);

  // Configure channels only if used as (re-)configuring a pin for ADC that is used elsewhere might have adverse effects
  TERN_(HAS_TEMP_ADC_0,        adc1_set_attenuation(get_channel(TEMP_0_PIN), ADC_ATTEN_DB_12));
  TERN_(HAS_TEMP_ADC_1,        adc1_set_attenuation(get_channel(TEMP_1_PIN), ADC_ATTEN_DB_12));
  TERN_(HAS_TEMP_ADC_2,        adc1_set_attenuation(get_channel(TEMP_2_PIN), ADC_ATTEN_DB_12));
  TERN_(HAS_TEMP_ADC_3,        adc1_set_attenuation(get_channel(TEMP_3_PIN), ADC_ATTEN_DB_12));
  TERN_(HAS_TEMP_ADC_4,        adc1_set_attenuation(get_channel(TEMP_4_PIN), ADC_ATTEN_DB_12));
  TERN_(HAS_TEMP_ADC_5,        adc1_set_attenuation(get_channel(TEMP_5_PIN), ADC_ATTEN_DB_12));
  TERN_(HAS_TEMP_ADC_6,        adc1_set_attenuation(get_channel(TEMP_6_PIN), ADC_ATTEN_DB_12));
  TERN_(HAS_TEMP_ADC_7,        adc1_set_attenuation(get_channel(TEMP_7_PIN), ADC_ATTEN_DB_12));
  TERN_(HAS_TEMP_ADC_BED,      adc1_set_attenuation(get_channel(TEMP_BED_PIN), ADC_ATTEN_DB_12));
  TERN_(HAS_TEMP_ADC_CHAMBER,  adc1_set_attenuation(get_channel(TEMP_CHAMBER_PIN), ADC_ATTEN_DB_12));
  TERN_(HAS_TEMP_ADC_PROBE,    adc1_set_attenuation(get_channel(TEMP_PROBE_PIN), ADC_ATTEN_DB_12));
  TERN_(HAS_TEMP_ADC_COOLER,   adc1_set_attenuation(get_channel(TEMP_COOLER_PIN), ADC_ATTEN_DB_12));
  TERN_(HAS_TEMP_ADC_BOARD,    adc1_set_attenuation(get_channel(TEMP_BOARD_PIN), ADC_ATTEN_DB_12));
  TERN_(HAS_FILWIDTH_ADC,      adc1_set_attenuation(get_channel(FILWIDTH_PIN), ADC_ATTEN_DB_12));
  TERN_(HAS_FILWIDTH2_ADC,     adc1_set_attenuation(get_channel(FILWIDTH2_PIN), ADC_ATTEN_DB_12));

  // Note that adc2 is shared with the WiFi module, which has higher priority, so the conversion may fail.
  // That's why we're not setting it up here.

  // Calibrate each attenuation level, using V_REF if the eFuse has no calibration
  for (int i = 0; i < ADC_ATTEN_MAX; i++) {
    adc_cali_line_fitting_config_t cali_config = {};
    cali_config.unit_id = ADC_UNIT_1;
    cali_config.atten = adc_atten_t(i);
    cali_config.bitwidth = ADC_BITWIDTH_12;
    cali_config.default_vref = V_REF;
    adc_cali_create_scheme_line_fitting(&cali_config, &characteristics[i]);

    // Change attenuation 100mV below the calibrated threshold
    int mv = 0;
    adc_cali_raw_to_voltage(characteristics[i], 4095, &mv);
    thresholds[i] = mv;
  }
}

void MarlinHAL::adc_start(const pin_t pin) {
  const adc_channel_t chan = get_channel(pin);
  if (chan >= SOC_ADC_MAX_CHANNEL_NUM) return;
  int raw = 0, mv = 0;
  adc_oneshot_read(adc1_handle, chan, &raw);
  adc_cali_raw_to_voltage(characteristics[attenuations[chan]], raw, &mv);

  static constexpr uint32_t adc_divisor = uint32_t((ADC_REFERENCE_VOLTAGE) * 1000UL);
  adc_result = (uint32_t(mv) * 1023UL) / adc_divisor;

  // Change the attenuation level based on the new reading
  adc_atten_t atten;
  if (uint32_t(mv) < thresholds[ADC_ATTEN_DB_0] - 100)
    atten = ADC_ATTEN_DB_0;
  else if (uint32_t(mv) > thresholds[ADC_ATTEN_DB_0] - 50 && uint32_t(mv) < thresholds[ADC_ATTEN_DB_2_5] - 100)
    atten = ADC_ATTEN_DB_2_5;
  else if (uint32_t(mv) > thresholds[ADC_ATTEN_DB_2_5] - 50 && uint32_t(mv) < thresholds[ADC_ATTEN_DB_6] - 100)
    atten = ADC_ATTEN_DB_6;
  else if (uint32_t(mv) > thresholds[ADC_ATTEN_DB_6] - 50)
    atten = ADC_ATTEN_DB_12;
  else return;

  adc1_set_attenuation(chan, atten);
}

#else // ESP_IDF_VERSION_MAJOR < 5

// https://docs.espressif.com/projects/esp-idf/en/release-v4.4/esp32/api-reference/peripherals/adc.html
adc1_channel_t get_channel(int pin) {
  #if !ESP32_CLASSIC
    // Other ESP32 variants map ADC1 to different pins
    for (uint8_t c = 0; c < ADC1_CHANNEL_MAX; ++c) {
      gpio_num_t io;
      if (adc1_pad_get_io_num(adc1_channel_t(c), &io) == ESP_OK && io == pin) return adc1_channel_t(c);
    }
    return ADC1_CHANNEL_MAX;
  #endif
  switch (pin) {
    case 39: return ADC1_CHANNEL_3;
    case 36: return ADC1_CHANNEL_0;
    case 35: return ADC1_CHANNEL_7;
    case 34: return ADC1_CHANNEL_6;
    case 33: return ADC1_CHANNEL_5;
    case 32: return ADC1_CHANNEL_4;
    case 37: return ADC1_CHANNEL_1;
    case 38: return ADC1_CHANNEL_2;
  }
  return ADC1_CHANNEL_MAX;
}

void adc1_set_attenuation(adc1_channel_t chan, adc_atten_t atten) {
  if (attenuations[chan] != atten) {
    adc1_config_channel_atten(chan, atten);
    attenuations[chan] = atten;
  }
}

void MarlinHAL::adc_init() {
  // Configure ADC
  adc1_config_width(ADC1_WIDTH);

  // Configure channels only if used as (re-)configuring a pin for ADC that is used elsewhere might have adverse effects
  TERN_(HAS_TEMP_ADC_0,        adc1_set_attenuation(get_channel(TEMP_0_PIN), ADC_ATTEN_11db));
  TERN_(HAS_TEMP_ADC_1,        adc1_set_attenuation(get_channel(TEMP_1_PIN), ADC_ATTEN_11db));
  TERN_(HAS_TEMP_ADC_2,        adc1_set_attenuation(get_channel(TEMP_2_PIN), ADC_ATTEN_11db));
  TERN_(HAS_TEMP_ADC_3,        adc1_set_attenuation(get_channel(TEMP_3_PIN), ADC_ATTEN_11db));
  TERN_(HAS_TEMP_ADC_4,        adc1_set_attenuation(get_channel(TEMP_4_PIN), ADC_ATTEN_11db));
  TERN_(HAS_TEMP_ADC_5,        adc1_set_attenuation(get_channel(TEMP_5_PIN), ADC_ATTEN_11db));
  TERN_(HAS_TEMP_ADC_6,        adc2_set_attenuation(get_channel(TEMP_6_PIN), ADC_ATTEN_11db));
  TERN_(HAS_TEMP_ADC_7,        adc3_set_attenuation(get_channel(TEMP_7_PIN), ADC_ATTEN_11db));
  TERN_(HAS_TEMP_ADC_BED,      adc1_set_attenuation(get_channel(TEMP_BED_PIN), ADC_ATTEN_11db));
  TERN_(HAS_TEMP_ADC_CHAMBER,  adc1_set_attenuation(get_channel(TEMP_CHAMBER_PIN), ADC_ATTEN_11db));
  TERN_(HAS_TEMP_ADC_PROBE,    adc1_set_attenuation(get_channel(TEMP_PROBE_PIN), ADC_ATTEN_11db));
  TERN_(HAS_TEMP_ADC_COOLER,   adc1_set_attenuation(get_channel(TEMP_COOLER_PIN), ADC_ATTEN_11db));
  TERN_(HAS_TEMP_ADC_BOARD,    adc1_set_attenuation(get_channel(TEMP_BOARD_PIN), ADC_ATTEN_11db));
  TERN_(HAS_FILWIDTH_ADC,      adc1_set_attenuation(get_channel(FILWIDTH_PIN), ADC_ATTEN_11db));
  TERN_(HAS_FILWIDTH2_ADC,     adc1_set_attenuation(get_channel(FILWIDTH2_PIN), ADC_ATTEN_11db));

  // Note that adc2 is shared with the WiFi module, which has higher priority, so the conversion may fail.
  // That's why we're not setting it up here.

  // Calculate ADC characteristics (i.e., gain and offset factors for each attenuation level)
  for (int i = 0; i < ADC_ATTEN_MAX; i++) {
    esp_adc_cal_characterize(ADC_UNIT_1, (adc_atten_t)i, ADC1_WIDTH, V_REF, &characteristics[i]);

    // Change attenuation 100mV below the calibrated threshold
    thresholds[i] = esp_adc_cal_raw_to_voltage(ADC1_RAW_MAX, &characteristics[i]);
  }
}

void MarlinHAL::adc_start(const pin_t pin) {
  const adc1_channel_t chan = get_channel(pin);
  uint32_t mv;
  esp_adc_cal_get_voltage((adc_channel_t)chan, &characteristics[attenuations[chan]], &mv);

  static constexpr uint32_t adc_divisor = uint32_t((ADC_REFERENCE_VOLTAGE) * 1000UL);
  adc_result = (mv * 1023UL) / adc_divisor;

  // Change the attenuation level based on the new reading
  adc_atten_t atten;
  if (mv < thresholds[ADC_ATTEN_DB_0] - 100)
    atten = ADC_ATTEN_DB_0;
  else if (mv > thresholds[ADC_ATTEN_DB_0] - 50 && mv < thresholds[ADC_ATTEN_DB_2_5] - 100)
    atten = ADC_ATTEN_DB_2_5;
  else if (mv > thresholds[ADC_ATTEN_DB_2_5] - 50 && mv < thresholds[ADC_ATTEN_DB_6] - 100)
    atten = ADC_ATTEN_DB_6;
  else if (mv > thresholds[ADC_ATTEN_DB_6] - 50)
    atten = ADC_ATTEN_DB_11;
  else return;

  adc1_set_attenuation(chan, atten);
}

#endif // ESP_IDF_VERSION_MAJOR < 5

// ------------------------
// PWM
// ------------------------

int8_t channel_for_pin(const uint8_t pin) {
  for (int i = 0; i <= CHANNEL_MAX_NUM; i++)
    if (chan_pin[i] == pin) return i;
  return -1;
}

// get PWM channel for pin - if none then attach a new one
// return -1 if fail or invalid pin#, channel # (0-15) if success
int8_t get_pwm_channel(const pin_t pin, const uint32_t freq, const uint16_t res) {
  if (!WITHIN(pin, 1, MAX_PWM_IOPIN)) return -1; // Not a hardware PWM pin!
  int8_t cid = channel_for_pin(pin);
  if (cid >= 0) return cid;

  // Find an empty adjacent channel (same timer & freq/res)
  for (int i = 0; i <= CHANNEL_MAX_NUM; i++) {
    if (chan_pin[i] == 0) {
      if (chan_pin[i ^ 0x1] != 0) {
        if (pwmInfo[i / 2].freq == freq && pwmInfo[i / 2].res == res) {
          chan_pin[i] = pin; // Allocate PWM to this channel
          #if ESP_IDF_VERSION_MAJOR >= 5
            ledcAttachChannel(pin, freq, res, i);
          #else
            ledcAttachPin(pin, i);
          #endif
          return i;
        }
      }
      else if (cid == -1)    // Pair of empty channels?
        cid = i & 0xFE;      // Save lower channel number
    }
  }
  // not attached, is an empty timer slot avail?
  if (cid >= 0) {
    chan_pin[cid] = pin;
    pwmInfo[cid / 2].freq = freq;
    pwmInfo[cid / 2].res = res;
    #if ESP_IDF_VERSION_MAJOR >= 5
      ledcAttachChannel(pin, freq, res, cid);
    #else
      ledcSetup(cid, freq, res);
      ledcAttachPin(pin, cid);
    #endif
  }
  return cid; // -1 if no channel avail
}

void MarlinHAL::set_pwm_duty(const pin_t pin, const uint16_t v, const uint16_t v_size/*=_BV(PWM_RESOLUTION)-1*/, const bool invert/*=false*/) {
  #if ENABLED(I2S_STEPPER_STREAM)
    if (pin > 127) {
      const uint8_t pinlo = pin & 0x7F;
      pwm_pin_t &pindata = pwm_pin_data[pinlo];
      const uint32_t duty = map(invert ? v_size - v : v, 0, v_size, 0, pindata.pwm_cycle_ticks);
      if (duty == 0 || duty == pindata.pwm_cycle_ticks) { // max or min (i.e., on/off)
        pindata.pwm_duty_ticks = 0;  // turn off PWM for this pin
        duty ? SBI32(i2s_port_data, pinlo) : CBI32(i2s_port_data, pinlo); // set pin level
      }
      else
        pindata.pwm_duty_ticks = duty; // PWM duty count = # of 4µs ticks per full PWM cycle

      return;
    }
  #endif

  const int8_t cid = get_pwm_channel(pin, PWM_FREQUENCY, PWM_RESOLUTION);
  if (cid >= 0) {
    const uint32_t duty = map(invert ? v_size - v : v, 0, v_size, 0, _BV(PWM_RESOLUTION)-1);
    #if ESP_IDF_VERSION_MAJOR >= 5
      ledcWrite(pin, duty);
    #else
      ledcWrite(cid, duty);
    #endif
  }
}

int8_t MarlinHAL::set_pwm_frequency(const pin_t pin, const uint32_t f_desired) {
  #if ENABLED(I2S_STEPPER_STREAM)
    if (pin > 127) {
      pwm_pin_data[pin & 0x7F].pwm_cycle_ticks = 1000000UL / f_desired / 4; // # of 4µs ticks per full PWM cycle
      return 0;
    }
  #endif

  const int8_t cid = channel_for_pin(pin);
  if (cid >= 0) {
    #if ESP_IDF_VERSION_MAJOR >= 5
      if (f_desired == pwmInfo[cid / 2].freq) return cid; // no freq change
      ledcDetach(chan_pin[cid]);
    #else
      if (f_desired == ledcReadFreq(cid)) return cid; // no freq change
      ledcDetachPin(chan_pin[cid]);
    #endif
    chan_pin[cid] = 0;              // remove old freq channel
  }
  return get_pwm_channel(pin, f_desired, PWM_RESOLUTION); // try for new one
}

// use hardware PWM if avail, if not then ISR
void analogWrite(const pin_t pin, const uint16_t value, const uint32_t freq/*=PWM_FREQUENCY*/, const uint16_t res/*=8*/) { // always 8 bit resolution!
  // Use ledc hardware for internal pins
  const int8_t cid = get_pwm_channel(pin, freq, res);
  if (cid >= 0) {
    #if ESP_IDF_VERSION_MAJOR >= 5
      ledcWrite(pin, value); // set duty value
    #else
      ledcWrite(cid, value); // set duty value
    #endif
    return;
  }

  // not a hardware PWM pin OR no PWM channels available
  int idx = -1;

  // Search Pin
  for (int i = 0; i < numPWMUsed; ++i)
    if (pwmState[i].pin == pin) { idx = i; break; }

  // not found ?
  if (idx < 0) {
    // No slots remaining
    if (numPWMUsed >= MAX_PWM_PINS) return;

    // Take new slot for pin
    idx = numPWMUsed;
    pwmState[idx].pin = pin;
    // Start timer on first use
    if (idx == 0) HAL_timer_start(MF_TIMER_PWM, PWM_TIMER_FREQUENCY);

    ++numPWMUsed;
  }

  // Use 7bit internal value - add 1 to have 100% high at 255
  pwmState[idx].value = (value + 1) / 2;
}

// Handle PWM timer interrupt
HAL_PWM_TIMER_ISR() {
  HAL_timer_isr_prologue(MF_TIMER_PWM);

  static uint8_t count = 0;

  for (int i = 0; i < numPWMUsed; ++i) {
    if (count == 0)                   // Start of interval
      digitalWrite(pwmState[i].pin, pwmState[i].value ? HIGH : LOW);
    else if (pwmState[i].value == count)   // End of duration
      digitalWrite(pwmState[i].pin, LOW);
  }

  // 128 for 7 Bit resolution
  count = (count + 1) & 0x7F;

  HAL_timer_isr_epilogue(MF_TIMER_PWM);
}

#endif // ARDUINO_ARCH_ESP32
