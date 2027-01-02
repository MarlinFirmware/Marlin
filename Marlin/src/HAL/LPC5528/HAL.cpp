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
#ifdef TARGET_LPC5528

#include "../../inc/MarlinConfig.h"
#include "../shared/Delay.h"
#include <fsl_power.h>
#include "fastio.h"

extern "C" {
  void u8g_Delay(uint16_t val) { delay(val); }
  void U8g_delay(int msec) { u8g_Delay(uint16_t(msec)); }
  void u8g_MicroDelay() { DELAY_US(1); }
  void u8g_10MicroDelay() { DELAY_US(10); }
}

int freeMemory() {
  volatile char top;
  return &top - reinterpret_cast<char*>(_sbrk(0));
}

// ------------------------
// Public Variables
// ------------------------

uint16_t MarlinHAL::adc_result;
pin_t MarlinHAL::adc_pin = 0;

// ------------------------
// Public functions
// ------------------------

TERN_(POSTMORTEM_DEBUGGING, extern void install_min_serial());

extern "C" uint32_t __HeapLimit; // End of the heap, from the linker script

void MarlinHAL::init() {
  // Prefetch the next flash line. It is off at reset, and code in flash runs 10 to 17 % faster with it.
  // It has to be off while a flash command runs (UM11126 Table 113). Nothing in this HAL programs the flash.
  SYSCON->FMCCR |= SYSCON_FMCCR_PREFEN_MASK;

  // The startup code faults when the main stack passes 4 KB. Let it grow down to the end of the heap.
  __set_MSPLIM(uint32_t(&__HeapLimit));

  HAL_timer_init();
  TERN_(POSTMORTEM_DEBUGGING, install_min_serial());  // Set up the serial output for the crash dump
}

// ------------------------
// ADC
// ------------------------

// The framework's adc_init(pin) does the one-time LPADC setup (clock, power,
// calibration) on its first call, then configures the command and trigger for
// the given pin. Temperature::init calls adc_enable() for every ADC sensor it
// knows about, so hook there rather than hand-listing a few pins.
void MarlinHAL::adc_init() {}

#include <fsl_lpadc.h>

/**
 * Thermistor readings
 *
 * adc_start() starts a conversion and adc_ready() collects it on the
 * temperature ISR's next tick, so the ISR never waits for the ADC.
 *
 * The ISR is not the only user of the ADC: M43 reads analog pins from the
 * main loop with the core's analogRead(), which empties the result FIFO. A
 * result lost that way is asked for again, and only a result from the pin's
 * own command is accepted. With no result for ten ticks the reading is 0, so
 * a dead ADC stops the machine.
 */
#define ADC_NO_TRIGGER 0xFF
#define ADC_TIMEOUT    10         // Temperature ISR ticks

static uint8_t adc_trigger = ADC_NO_TRIGGER;  // The conversion being waited for. The pin's command is trigger + 1.
static uint8_t adc_ticks;

#if TEMP_SENSOR_SOC

  /**
   * On-chip temperature sensor (UM11126 39.7.6).
   *
   * The sensor is ADC channel 26, read with a fixed command: differential,
   * 128 averages, longest sample time, four conversions. Of the four results
   * the last two are Vbe1 and Vbe8, and
   *
   *   T = A * alpha * (Vbe8 - Vbe1) / (Vbe8 + alpha * (Vbe8 - Vbe1)) - B
   *
   * with A, B and alpha from the device's feature header. The whole command
   * takes several milliseconds, so it is started in adc_start() and collected
   * by adc_ready(), which the temperature ISR polls once per tick. Its results
   * go to the second result FIFO. A pin read from M43 can still cut the
   * command short, in which case the last temperature stands.
   *
   * The data sheet asks for an ADC clock of 6 MHz or less for the sensor
   * (Table 41, note 2). The ADC clock divider stops at 8, so the slowest
   * clock available is 12 MHz (FRO 96 MHz). On an MKS OWL the reading was the
   * same at 12 MHz as at the core's 18.75 MHz, so the clock is left alone.
   */
  #define SOC_TEMP_COMMAND  15U   // The core uses commands 1 to 13 and triggers 0 to 12
  #define SOC_TEMP_TRIGGER  15U
  #define SOC_TEMP_FIFO     1U
  #define SOC_TEMP_RESULTS  FSL_FEATURE_LPADC_TEMP_SENS_BUFFER_SIZE
  #define SOC_TEMP_TIMEOUT  20    // Temperature ISR ticks to wait for the results (they take about 4)

  static bool soc_temp_pending = false;
  static uint8_t soc_temp_ticks = 0;
  static uint16_t soc_temp_raw = uint16_t((25 + 273.15f) * (TEMP_SOC_RAW_PER_KELVIN)); // Until the first reading

  static void soc_temp_setup() {
    ::adc_init(0xFF);                                 // The core's one-time ADC setup. 0xFF selects no pin.
    POWER_DisablePD(kPDRUNCFG_PD_TEMPSENS);           // Power up the sensor

    lpadc_conv_command_config_t command;
    LPADC_GetDefaultConvCommandConfig(&command);
    command.channelNumber            = 26U;
    command.sampleChannelMode        = kLPADC_SampleChannelDiffBothSide;
    command.sampleTimeMode           = kLPADC_SampleTimeADCK131;
    command.hardwareAverageMode      = kLPADC_HardwareAverageCount128;
    command.loopCount                = SOC_TEMP_RESULTS - 1U;
    command.conversionResolutionMode = kLPADC_ConversionResolutionHigh;
    LPADC_SetConvCommandConfig(ADC0, SOC_TEMP_COMMAND, &command);

    lpadc_conv_trigger_config_t trigger;
    LPADC_GetDefaultConvTriggerConfig(&trigger);
    trigger.targetCommandId       = SOC_TEMP_COMMAND;
    trigger.enableHardwareTrigger = false;
    trigger.priority              = 1U;               // Below the pins, so a pin read cuts in at once
    trigger.channelAFIFOSelect    = SOC_TEMP_FIFO;    // Kept apart from the pin readings in FIFO 0
    trigger.channelBFIFOSelect    = SOC_TEMP_FIFO;
    LPADC_SetConvTriggerConfig(ADC0, SOC_TEMP_TRIGGER, &trigger);
  }

  static bool soc_temp_ready() {
    if (LPADC_GetConvResultCount(ADC0, SOC_TEMP_FIFO) < SOC_TEMP_RESULTS) {
      if (++soc_temp_ticks < SOC_TEMP_TIMEOUT) return false;
      LPADC_DoResetFIFO1(ADC0);                       // Not all came. The last value stands.
    }
    else {
      // All of them must be from the sensor's command. Anything else means
      // another read got in the way, and the last value stands.
      lpadc_conv_result_t result;
      uint16_t vbe[SOC_TEMP_RESULTS];
      bool ours = true;
      for (uint8_t i = 0; i < SOC_TEMP_RESULTS; i++) {
        if (!LPADC_GetConvResult(ADC0, &result, SOC_TEMP_FIFO) || result.commandIdSource != SOC_TEMP_COMMAND) ours = false;
        vbe[i] = result.convValue;
      }
      if (ours) {
        const float vbe1 = vbe[SOC_TEMP_RESULTS - 2], vbe8 = vbe[SOC_TEMP_RESULTS - 1],
                    dv = (FSL_FEATURE_LPADC_TEMP_PARAMETER_ALPHA) * (vbe8 - vbe1),
                    celsius = (FSL_FEATURE_LPADC_TEMP_PARAMETER_A) * dv / (vbe8 + dv) - (FSL_FEATURE_LPADC_TEMP_PARAMETER_B);
        soc_temp_raw = uint16_t(constrain((celsius + 273.15f) * (TEMP_SOC_RAW_PER_KELVIN), 0.0f, 4095.0f));
      }
      else
        LPADC_DoResetFIFO1(ADC0);
    }
    MarlinHAL::adc_result = soc_temp_raw;
    soc_temp_pending = false;
    return true;
  }

#endif // TEMP_SENSOR_SOC

void MarlinHAL::adc_enable(const pin_t pin) {
  #if TEMP_SENSOR_SOC
    if (pin == HAL_ADC_MCU_TEMP_DUMMY_PIN) return soc_temp_setup();
  #endif
  if (pin < 0) return;
  pinMode(pin, INPUT);
  ::adc_init(uint8_t(pin));
}

void MarlinHAL::adc_start(const pin_t adc_pin) {
  #if TEMP_SENSOR_SOC
    if (adc_pin == HAL_ADC_MCU_TEMP_DUMMY_PIN) {
      soc_temp_pending = true;
      soc_temp_ticks = 0;
      LPADC_DoResetFIFO1(ADC0);
      LPADC_DoSoftwareTrigger(ADC0, 1UL << SOC_TEMP_TRIGGER);
      return;
    }
  #endif

  adc_trigger = adc_outtrigger_id(uint8_t(adc_pin));
  if (adc_trigger > 15) {             // Not an analog pin
    adc_trigger = ADC_NO_TRIGGER;
    adc_result = 0;
    return;
  }
  adc_ticks = 0;
  LPADC_DoResetFIFO0(ADC0);
  LPADC_DoSoftwareTrigger(ADC0, 1UL << adc_trigger);
}

bool MarlinHAL::adc_ready() {
  #if TEMP_SENSOR_SOC
    if (soc_temp_pending) return soc_temp_ready();
  #endif
  if (adc_trigger == ADC_NO_TRIGGER) return true;

  lpadc_conv_result_t result;
  while (LPADC_GetConvResult(ADC0, &result, 0U)) {
    if (result.commandIdSource == adc_trigger + 1U) {
      // A 12-bit single-ended result is in bits 14:3 (UM11126 39.6.19 Table 729)
      adc_result = result.convValue >> 3;
      adc_trigger = ADC_NO_TRIGGER;
      return true;
    }
  }

  if (++adc_ticks < ADC_TIMEOUT) {
    LPADC_DoSoftwareTrigger(ADC0, 1UL << adc_trigger);  // Lost. Ask again.
    return false;
  }

  adc_result = 0;
  adc_trigger = ADC_NO_TRIGGER;
  return true;
}

// HAL idle task
void MarlinHAL::idletask() { }

/**
 * The ROM boot code records the cause of the last reset in the always-on
 * domain register PMC->AOREG1 on every boot, and the application must not
 * modify it (UM11126 13.4.6), so there is nothing to clear there.
 */
void MarlinHAL::clear_reset_source() {
  TERN_(USE_WATCHDOG, watchdog_clear_timeout_flag());
}

uint8_t MarlinHAL::get_reset_source() {
  const uint32_t r = PMC->AOREG1;
  uint8_t flags = 0;
  if (r & PMC_AOREG1_POR_MASK)        flags |= RST_POWER_ON;
  if (r & PMC_AOREG1_PADRESET_MASK)   flags |= RST_EXTERNAL;
  if (r & PMC_AOREG1_BODRESET_MASK)   flags |= RST_BROWN_OUT;
  if (r & PMC_AOREG1_WDTRESET_MASK)   flags |= RST_WATCHDOG;
  // A CPU-requested system reset and an explicit software reset both come from
  // the firmware itself (NVIC_SystemReset, i.e. MarlinHAL::reboot).
  if (r & (PMC_AOREG1_SYSTEMRESET_MASK | PMC_AOREG1_SWRRESET_MASK)) flags |= RST_SOFTWARE;

  #if ENABLED(USE_WATCHDOG)
    if (watchdog_timed_out()) flags |= RST_WATCHDOG;
  #endif

  return flags ?: RST_POWER_ON;
}

#if ENABLED(USE_WATCHDOG)

  #include <fsl_wwdt.h>
  #include <fsl_clock.h>
  #include <fsl_power.h>

  /**
   * WDCLK is FRO 1 MHz divided by SYSCON->WDTCLKDIV, feeding a 24-bit
   * down-counter behind a fixed divide-by-4 prescaler (UM11126 30.2, 30.5):
   *
   *   timeout = timeoutValue * 4 / WDCLK
   *
   * FRO 1 MHz is trimmed to +/-15% (LPC55S2x data sheet, 7.19.1 Clock sources). The count
   * allows for a clock 15% fast, so the timeout is never shorter than the 4s
   * or 8s asked for, and is at most 5.5s or 11s. Both counts are within the
   * 24-bit range and above the 0xFF minimum reload value.
   */
  #define WDT_SECONDS       TERN(WATCHDOG_DURATION_8S, 8, 4)
  #define WDT_TIMEOUT_COUNT ((WDT_SECONDS) * 250000UL * 100UL / 85UL)

  void MarlinHAL::watchdog_init() {
    // WDTCLKDIV resets with HALT set (reset value 0x4000000), so the divider
    // is stopped and the counter never decrements. Reset the divider and set
    // divide-by-1, which also clears HALT. (UM11126 4.5.53 Table 105, 30.3)
    POWER_DisablePD(kPDRUNCFG_PD_FRO1M);          // WDCLK source must be running
    CLOCK_SetClkDiv(kCLOCK_DivWdtClk, 1U, true);  // reset divider, divide-by-1, clears HALT

    CLOCK_EnableClock(kCLOCK_Wwdt);               // AHB clock for the register interface
    wwdt_config_t config;
    WWDT_GetDefaultConfig(&config);
    config.enableWwdt            = true;       // Start the watchdog
    config.enableWatchdogReset   = true;       // Reset on timeout
    config.enableWatchdogProtect = false;      // Allow timeout updates
    config.windowValue           = 0xFFFFFFUL; // Windowing disabled
    config.timeoutValue          = WDT_TIMEOUT_COUNT;
    config.warningValue          = 0;
    config.clockFreq_Hz          = CLOCK_GetWdtClkFreq();
    WWDT_Init(WWDT, &config);
  }

  void MarlinHAL::watchdog_refresh() {
    WWDT_Refresh(WWDT);
    #if DISABLED(PINS_DEBUGGING) && PIN_EXISTS(LED)
      TOGGLE(LED_PIN);  // heartbeat indicator
    #endif
  }

  bool MarlinHAL::watchdog_timed_out() {
    return !!(WWDT_GetStatusFlags(WWDT) & kWWDT_TimeoutFlag);
  }

  void MarlinHAL::watchdog_clear_timeout_flag() {
    WWDT_ClearStatusFlags(WWDT, kWWDT_TimeoutFlag);
  }

#endif // USE_WATCHDOG

void MarlinHAL::reboot() { NVIC_SystemReset(); }

void flashFirmware(const int16_t) { MarlinHAL::reboot(); }

// Maple Compatibility
volatile uint32_t systick_uptime_millis = 0;
systickCallback_t systick_user_callback;
void systick_attach_callback(systickCallback_t cb) { systick_user_callback = cb; }
void SYSTICK_Callback() {
  systick_uptime_millis++;
  if (systick_user_callback) systick_user_callback();
}

#endif // TARGET_LPC5528
