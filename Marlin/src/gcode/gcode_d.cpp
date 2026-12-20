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

#if ENABLED(MARLIN_DEV_MODE)

#include "gcode.h"

#if ENABLED(BUFFER_MONITORING)
  #include "queue.h"
#endif

#include "../module/settings.h"
#include "../module/temperature.h"
#include "../module/planner.h"
#include "../module/stepper.h"
#include "../module/motion.h"
#if HAS_LEVELING
  #include "../feature/bedlevel/bedlevel.h"
#endif
#include "../libs/hex_print.h"
#include "../HAL/shared/eeprom_if.h"
#include "../HAL/shared/Delay.h"
#include "../sd/cardreader.h"
#include "../MarlinCore.h" // for kill

void dump_delay_accuracy_check();

/**
 * D8: Planner benchmark
 *
 * Measure how fast moves are planned, e.g., to compare two firmware versions
 * on the same board. Works on a bare board with no motors or sensors.
 *
 *   P<mode>   0 : Plan N random moves with the stepper ISR held off and report the
 *                 time spent in prepare_line_to_destination(). Nothing moves. (Default)
 *             1 : Stream N short segments around a circle with the steppers running
 *                 and report the elapsed time. Above some speed the planner can't keep
 *                 up, so the time measures planning speed. Axes move if connected!
 *   N<count>  Number of moves (P0, default 200) or segments (P1, default 2000)
 *   L<mm>     Maximum move length (P0, default 60) or segment length (P1, default 0.5)
 *   F<mm/s>   Feedrate (default 100)
 *   E         Include extrusion in the moves (allows cold extrusion during the test)
 *   S<bool>   Bed leveling off/on during the test (default: unchanged)
 *   T         Load a test mesh into RAM first (replaces the current mesh until reloaded)
 *
 * P0 restores the position afterward. P1 on an unhomed machine starts at an assumed
 * position; on a homed machine it moves to the start of the circle at the current Z.
 */
#if !IS_KINEMATIC
  static uint32_t bench_rng;
  static float bench_rand(const float lo, const float hi) {
    bench_rng = bench_rng * 1103515245UL + 12345UL;
    return lo + (hi - lo) * float((bench_rng >> 8) & 0xFFFF) * (1.0f / 65535.0f);
  }
#endif

// P0: Time the planning of random moves with the stepper ISR held off
__attribute__((noinline)) static void bench_plan(const uint16_t n, float len, const float de, const xy_pos_t &lo, const xy_pos_t &hi) {
  #if IS_KINEMATIC
    SERIAL_ECHOLNPGM("D8 P0 requires a Cartesian machine.");
  #else
    // Each move must fit in the planner queue since nothing empties it
    #if ENABLED(SEGMENT_LEVELED_MOVES)
      NOMORE(len, ((BLOCK_BUFFER_SIZE) - 3) * (LEVELED_SEGMENT_LENGTH));
    #elif HAS_MESH
      NOMORE(len, ((BLOCK_BUFFER_SIZE) - 3) / 2 * _MIN(hi.x - lo.x, hi.y - lo.y) / (GRID_MAX_POINTS_X * TERN(ABL_BILINEAR_SUBDIVISION, BILINEAR_SUBDIVISIONS, 1)));
    #endif

    const xyze_pos_t saved = motion.position;
    uint32_t us = 0, blocks = 0, worst = 0;
    bench_rng = 12345;
    stepper.hold_wake = true;
    DISABLE_STEPPER_DRIVER_INTERRUPT();
    for (uint16_t i = 0; i < n; ++i) {
      planner.clear_block_buffer();
      motion.position.set(bench_rand(lo.x, hi.x), bench_rand(lo.y, hi.y), 0.3f);
      motion.sync_plan_position();
      const float a = bench_rand(0, 2 * float(M_PI)), d = bench_rand(2, len);
      motion.destination = motion.position;
      motion.destination.x = constrain(motion.position.x + d * cosf(a), lo.x, hi.x);
      motion.destination.y = constrain(motion.position.y + d * sinf(a), lo.y, hi.y);
      TERN_(HAS_EXTRUDERS, motion.destination.e += de * d);
      const uint32_t t0 = micros();
      motion.prepare_line_to_destination();
      const uint32_t t = micros() - t0;
      us += t; NOLESS(worst, t);
      blocks += planner.movesplanned();
      thermalManager.task(); // Keep heaters managed and the watchdog fed
    }
    planner.clear_block_buffer();
    stepper.hold_wake = false;
    motion.position = saved;
    motion.sync_plan_position();
    TERN_(HAS_EXTRUDERS, motion.sync_plan_position_e());
    SERIAL_ECHOLNPGM("D8 P0 moves:", n, " blocks:", blocks, " us:", us, " us/move:", p_float_t(float(us) / n, 1),
      " us/block:", p_float_t(float(us) / blocks, 1), " worst:", worst);
  #endif
}

// P1: Stream short segments around a circle with the steppers running
__attribute__((noinline)) static void bench_stream(const uint16_t n, const float len, const feedRate_t fr, const float de, const xy_pos_t &lo, const xy_pos_t &hi) {
  const float r = 0.3f * _MIN(hi.x - lo.x, hi.y - lo.y), cx = (lo.x + hi.x) * 0.5f, cy = (lo.y + hi.y) * 0.5f;
  motion.destination = motion.position;
  motion.destination.x = cx + r;
  motion.destination.y = cy;
  if (motion.all_axes_homed()) {
    // Go to the start of the circle at the current Z
    motion.prepare_line_to_destination();
    planner.synchronize();
  }
  else {
    // No homing on a bare board, so start at an assumed position
    motion.destination.z = 0.3f;
    motion.position = motion.destination;
    motion.sync_plan_position();
  }
  uint16_t low = 0;
  const millis_t t0 = millis();
  for (uint16_t i = 1; i <= n; ++i) {
    const float a = len / r * i;
    motion.destination.x = cx + r * cosf(a);
    motion.destination.y = cy + r * sinf(a);
    TERN_(HAS_EXTRUDERS, motion.destination.e += de * len);
    if (i > 20 && planner.movesplanned() < 2) ++low;
    motion.prepare_line_to_destination();
  }
  planner.synchronize();
  const millis_t ms = millis() - t0;
  SERIAL_ECHOLNPGM("D8 P1 segments:", n, " ms:", ms, " ideal_ms:", uint32_t(1000.0f * n * len / fr), " queue_low:", low);
}

__attribute__((noinline)) static void planner_benchmark() {
  const bool stream = parser.boolval('P');
  const uint16_t n = parser.ushortval('N', stream ? 2000 : 200);
  const float len = parser.floatval('L', stream ? 0.5f : 60.0f);
  const feedRate_t fr = parser.floatval('F', 100);
  const bool use_e = parser.seen_test('E');

  // Moves stay within the bed, 10mm from the edges
  const xy_pos_t lo = { _MAX(X_MIN_BED + 10, X_MIN_POS), _MAX(Y_MIN_BED + 10, Y_MIN_POS) },
                 hi = { _MIN(X_MAX_BED - 10, X_MAX_POS), _MIN(Y_MAX_BED - 10, Y_MAX_POS) };

  planner.synchronize();

  #if HAS_MESH
    if (parser.seen_test('T')) {
      #if ENABLED(AUTO_BED_LEVELING_BILINEAR)
        bedlevel.set_grid((hi - lo) / xy_pos_t({ float(GRID_MAX_CELLS_X), float(GRID_MAX_CELLS_Y) }), lo);
      #endif
      // A bowl with a ripple
      constexpr float ci = (GRID_MAX_POINTS_X - 1) * 0.5f, cj = (GRID_MAX_POINTS_Y - 1) * 0.5f;
      GRID_LOOP(i, j) bedlevel.z_values[i][j] = 0.006f * (sq(i - ci) + sq(j - cj)) - 0.12f + 0.06f * sinf(i * 1.3f + j * 0.7f);
      TERN_(AUTO_BED_LEVELING_BILINEAR, bedlevel.refresh_bed_level());
    }
  #endif

  #if HAS_LEVELING
    const bool was_leveling = planner.leveling_active;
    if (parser.seen('S')) set_bed_leveling_enabled(parser.value_bool());
  #endif

  #if ENABLED(PREVENT_COLD_EXTRUSION)
    const bool was_cold_ok = thermalManager.allow_cold_extrude;
    if (use_e) thermalManager.allow_cold_extrude = true;
  #endif

  SERIAL_ECHOLNPGM("D8 P", stream, " N", n, " L", p_float_t(len, 2), " F", fr, " E", use_e
    OPTARG(HAS_LEVELING, " leveling:", planner.leveling_active), " BLOCK_BUFFER_SIZE:", BLOCK_BUFFER_SIZE);

  REMEMBER(fr, motion.feedrate_mm_s, fr);

  const float de = use_e ? 0.03f : 0.0f; // mm of filament per mm of travel
  if (stream)
    bench_stream(n, len, fr, de, lo, hi);
  else
    bench_plan(n, len, de, lo, hi);

  #if ENABLED(PREVENT_COLD_EXTRUSION)
    thermalManager.allow_cold_extrude = was_cold_ok;
  #endif
  #if HAS_LEVELING
    set_bed_leveling_enabled(was_leveling);
  #endif
}

#if HAS_MEDIA

  // Not inlined, so the 512-byte buffers are only on the stack during these tests

  __attribute__((noinline)) static void sd_write_test() {
    card.openFileWrite("test.gco");
    if (!card.isFileOpen()) {
      SERIAL_ECHOLNPGM("Failed to open test.gco to write.");
      return;
    }
    __attribute__((aligned(sizeof(size_t)))) uint8_t buf[512];

    uint16_t c;
    for (c = 0; c < COUNT(buf); c++)
      buf[c] = 'A' + (c % ('Z' - 'A'));

    c = 1024 * 4;
    while (c--) {
      hal.watchdog_refresh();
      card.write(buf, COUNT(buf));
    }
    SERIAL_ECHOLNPGM(" done");
    card.closefile();
  }

  __attribute__((noinline)) static void sd_read_test() {
    char testfile[] = "test.gco";
    card.openFileRead(testfile);
    if (!card.isFileOpen()) {
      SERIAL_ECHOLNPGM("Failed to open test.gco to read.");
      return;
    }
    __attribute__((aligned(sizeof(size_t)))) uint8_t buf[512];
    uint16_t c = 1024 * 4;
    while (c--) {
      hal.watchdog_refresh();
      card.read(buf, COUNT(buf));
      bool error = false;
      for (uint16_t i = 0; i < COUNT(buf); i++) {
        if (buf[i] != ('A' + (i % ('Z' - 'A')))) {
          error = true;
          break;
        }
      }
      if (error) {
        SERIAL_ECHOLNPGM(" Read error!");
        break;
      }
    }
    SERIAL_ECHOLNPGM(" done");
    card.closefile();
  }

#endif // HAS_MEDIA

/**
 * Dn: G-code for development and testing
 *
 * See https://reprap.org/wiki/G-code#D:_Debug_codes
 *
 * Put whatever else you need here to test ongoing development.
 */
void GcodeSuite::D(const int16_t dcode) {
  switch (dcode) {

    case -1:
      for (;;) { /* loop forever (watchdog reset) */ }

    case 0:
      hal.reboot();
      break;

    case 10:
      marlin.kill(F("D10"), F("KILL TEST"), parser.seen_test('P'));
      break;

    case 1: {
      // Zero or pattern-fill the EEPROM data
      #if ENABLED(EEPROM_SETTINGS)
        persistentStore.access_start();
        size_t total = persistentStore.capacity();
        int pos = 0;
        const uint8_t value = 0x0;
        while (total--) persistentStore.write_data(pos, &value, 1);
        persistentStore.access_finish();
      #else
        settings.reset();
        settings.save();
      #endif
      hal.reboot();
    } break;

    case 2: { // D2 Read / Write SRAM
      #define SRAM_SIZE 8192
      uint8_t *pointer = parser.hex_adr_val('A');
      uint16_t len = parser.ushortval('C', 1);
      uintptr_t addr = (uintptr_t)pointer;
      NOMORE(addr, size_t(SRAM_SIZE - 1));
      NOMORE(len, SRAM_SIZE - addr);
      if (parser.seenval('X')) {
        // Write the hex bytes after the X
        uint16_t val = parser.hex_val('X');
        while (len--) {
          *pointer = val;
          pointer++;
        }
      }
      else {
        while (len--) print_hex_byte(*(pointer++));
        SERIAL_EOL();
      }
    } break;

    #if ENABLED(EEPROM_SETTINGS)

      case 3: { // D3 Read / Write EEPROM
        uint8_t *pointer = parser.hex_adr_val('A');
        uint16_t len = parser.ushortval('C', 1);
        uintptr_t addr = (uintptr_t)pointer;
        NOMORE(addr, size_t(persistentStore.capacity() - 1));
        NOMORE(len, persistentStore.capacity() - addr);
        if (parser.seenval('X')) {
          uint16_t val = parser.hex_val('X');
          persistentStore.access_start();
          while (len--) {
            int pos = 0;
            persistentStore.write_data(pos, (uint8_t *)&val, sizeof(val));
          }
          SERIAL_EOL();
          persistentStore.access_finish();
        }
        else {
          // Read bytes from EEPROM
          persistentStore.access_start();
          int pos = 0;
          uint8_t val;
          while (len--) if (!persistentStore.read_data(pos, &val, 1)) print_hex_byte(val);
          SERIAL_EOL();
          persistentStore.access_finish();
          SERIAL_EOL();
        }
      } break;

    #endif // EEPROM_SETTINGS

    case 4: { // D4 Read / Write PIN
      //const bool is_out = parser.boolval('F');
      //const uint8_t pin = parser.byteval('P'),
      //              val = parser.byteval('V', LOW);
      if (parser.seenval('X')) {
        // TODO: Write the hex bytes after the X
        //while (len--) {
        //}
      }
      else {
        //while (len--) {
        //// TODO: Read bytes from EEPROM
        //  print_hex_byte(eeprom_read_byte(adr++));
        //}
        SERIAL_EOL();
      }
    } break;

    case 5: { // D5 Read / Write onboard Flash
              // This will overwrite program and data, so don't use it.
      #define ONBOARD_FLASH_SIZE 1024 // 0x400
      uint8_t *pointer = parser.hex_adr_val('A');
      uint16_t len = parser.ushortval('C', 1);
      uintptr_t addr = (uintptr_t)pointer;
      NOMORE(addr, size_t(ONBOARD_FLASH_SIZE - 1));
      NOMORE(len, ONBOARD_FLASH_SIZE - addr);
      if (parser.seenval('X')) {
        // TODO: Write the hex bytes after the X
        //while (len--) {}
      }
      else {
        //while (len--) {
        //// TODO: Read bytes from FLASH
        //  print_hex_byte(flash_read_byte(adr++));
        //}
        SERIAL_EOL();
      }
    } break;

    case 6: // D6 Check delay loop accuracy
      dump_delay_accuracy_check();
      break;

    case 7: // D7 dump the current serial port type (hence configuration)
      SERIAL_ECHOLNPGM("Current serial configuration RX_BS:", RX_BUFFER_SIZE, ", TX_BS:", TX_BUFFER_SIZE);
      SERIAL_ECHOLN(gtn(&SERIAL_IMPL));
      break;

    case 8: // D8 Planner benchmark
      planner_benchmark();
      break;

    case 100: { // D100 Disable heaters and attempt a hard hang (Watchdog Test)

      #ifdef __PLAT_RP2040__
        const uint8_t core = parser.byteval('C', 0); // C parameter: which core to freeze (0=Core 0, 1=Core 1)
      #else
        constexpr uint8_t core = 0;
      #endif

      SERIAL_ECHOLNPGM("Disabling heaters and attempting to trigger Watchdog");
      SERIAL_ECHOLNPGM("(USE_WATCHDOG " TERN(USE_WATCHDOG, "ENABLED", "DISABLED") ")");
      #ifdef __PLAT_RP2040__
        SERIAL_ECHOLNPGM("Freezing Core ", core);
      #endif

      thermalManager.disable_all_heaters();
      delay(1000); // Allow time to print

      if (core == 1) {
        #ifdef __PLAT_RP2040__
          // Freeze Core 1 by setting a flag it will check
          extern volatile bool core1_freeze_test;
          core1_freeze_test = true;
          delay(10000); // Wait 10 seconds for watchdog to trigger
          core1_freeze_test = false;
        #endif
      }
      else {
        // Freeze Core 0 (original behavior)
        hal.isr_off();
        // Use a low-level delay that does not rely on interrupts to function
        // Do not spin forever, to avoid thermal risks if heaters are enabled and
        // watchdog does not work.
        for (int i = 10000; i--;) DELAY_US(1000UL);
        hal.isr_on();
      }

      SERIAL_ECHOLNPGM("FAILURE: Watchdog did not trigger board reset.");

    } break;

    #if HAS_MEDIA

      case 101: sd_write_test(); break; // D101 Test SD Write
      case 102: sd_read_test(); break;  // D102 Test SD Read

    #endif // HAS_MEDIA

    #if ENABLED(POSTMORTEM_DEBUGGING)

      case 451: { // Trigger all kind of faults to test exception catcher
        SERIAL_ECHOLNPGM("Disabling heaters");
        thermalManager.disable_all_heaters();
        delay(1000); // Allow time to print
        volatile uint8_t type[5] = { parser.byteval('T', 1) };

        // The code below is obviously wrong and it's full of quirks to fool the compiler from optimizing away the code
        switch (type[0]) {
          case 1: default: *(int*)0 = 451; break; // Write at bad address
          case 2: { volatile int a = 0; volatile int b = 452 / a; *(int*)&a = b; } break; // Divide by zero (some CPUs accept this, like ARM)
          case 3: { *(uint32_t*)&type[1] = 453; volatile int a = *(int*)&type[1]; type[0] = a / 255; } break; // Unaligned access (some CPUs accept this)
          case 4: { volatile void (*func)() = (volatile void (*)()) 0xE0000000; func(); } break; // Invalid instruction
        }
        break;
      }

    #endif

    #if ENABLED(BUFFER_MONITORING)

      /**
       * D576: Return buffer stats or set the auto-report interval.
       * Usage: D576 [S<seconds>]
       *
       * With no parameters emits the following output:
       * "D576 P<nn> B<nn> PU<nn> PD<nn> BU<nn> BD<nn>"
       * Where:
       *   P : Planner buffers free
       *   B : Command buffers free
       *   PU: Planner buffer underruns (since the last report)
       *   PD: Longest duration (ms) the planner buffer was empty (since the last report)
       *   BU: Command buffer underruns (since the last report)
       *   BD: Longest duration (ms) command buffer was empty (since the last report)
       */
      case 576: {
        if (parser.seenval('S'))
          queue.set_auto_report_interval((uint8_t)parser.value_byte());
        else
          queue.report_buffer_statistics();
        break;
      }

    #endif // BUFFER_MONITORING
  }
}

#endif // MARLIN_DEV_MODE
