---
name: marlin-planner-benchmark
description: Use when measuring how a change to the planner, leveling, kinematics or stepper code affects motion performance on a real board, especially 8-bit boards. Works on a bare board with no motors or sensors.
---

# Planner Benchmark on a Board

`D8` (requires `MARLIN_DEV_MODE`) measures how fast the firmware plans moves on real hardware. It needs no homing, probing, motors or endstops, so a bare board on USB is enough. `buildroot/share/scripts/planner_bench.py` runs a standard suite and compares builds.

The simulator can show whether moves are right, but not what they cost in CPU time on an 8-bit or 32-bit MCU. Use a board for that.

## D8

| Parameter | Meaning |
| --- | --- |
| `P0` | Plan N random moves with the stepper ISR held off and time `prepare_line_to_destination()`. Reports µs per move and per block, and the worst move. Nothing moves. (Default) |
| `P1` | Stream N short segments around a circle with the steppers running. Reports elapsed ms against the ideal time. Above some feedrate the planner can't keep up, so the time measures planning speed. Axes move if motors are connected! |
| `N` | Moves (P0, default 200) or segments (P1, default 2000) |
| `L` | Maximum move length (P0, default 60 mm) or segment length (P1, default 0.5 mm) |
| `F` | Feedrate in mm/s (default 100) |
| `E` | Include extrusion (cold extrusion is allowed during the test) |
| `S` | Leveling off/on during the test |
| `T` | Load a test mesh into RAM, replacing the current mesh until it is reloaded |

## Compare two builds

1. Make two checkouts of the same base with the same configuration, one with the change and one without (see skill marlin-worktrees). Check that `git diff` between them shows only the change.
2. In each, enable dev mode and build. For a leveling change, set up the leveling system and segmenting to test, as in skill marlin-config-options.

       buildroot/bin/opt_enable --base Marlin MARLIN_DEV_MODE
       pio run -e <env>

   Without `--base Marlin` the `opt_*` scripts edit the configuration in `$MARLIN_REPO` when that variable is set, which may be a different checkout. Record the RAM and flash usage from both builds.

3. For each build, upload it and run the suite. Close any other program using the port first.

       pio run -e <env> -t upload --upload-port <port>
       buildroot/share/scripts/planner_bench.py run --port <port> --tag base

   `--quick` streams at one feedrate instead of six. If the leveling type differs from the board's saved settings, the board boots with an EEPROM error and uses defaults. That doesn't affect the results; `--fix-eeprom` saves the defaults, overwriting the saved settings.

4. Compare. The first file is the reference:

       buildroot/share/scripts/planner_bench.py compare bench-results/base.json bench-results/pr.json

5. Upload the board's normal firmware afterward and check that its settings load (`M501`).

## Reading the results

- **Unleveled numbers are the control.** If they differ between builds, something other than the change differs (configuration, base commit, debug output).
- **Leveling µs/block** (P0 with leveling minus without) is the cost of leveling for each planned block.
- **Leveled stream** (the average of the F≥150 streams with leveling on) is the throughput limit a user would see with short segments.
- **Blocks** shows how moves were split. Different counts mean different splitting, not just different speed.
- Explain a difference from the code, not just the numbers. On AVR a float division takes about 50 µs, so three of them on every block show up clearly.
- Report a table with both builds, the control, sizes, and the cause.

## Board resets or hangs

On boards with little RAM, a reset during `D8` (a `start` line right after the command, which `planner_bench.py` reports) or a hang is usually a stack overflow. Check `Free Memory:` in the boot log; under about 600 bytes is risky with dev mode. Free RAM in both builds the same way, e.g. `buildroot/bin/opt_disable --base Marlin SDSUPPORT`, and rerun. Don't reduce `BLOCK_BUFFER_SIZE` to make room, since that changes the results.

A large local array in one `case` of a big `switch` is reserved on the stack for every case. To find the frame size of a function on AVR, disassemble the final ELF (not the LTO object files) and look for the `subi r28` / `sbci r29` pair after the function's prologue:

    avr-objdump -d -C .pio/build/<env>/firmware.elf | grep -A24 '<GcodeSuite::D(int)>:'

`avr-objdump` comes with PlatformIO's `toolchain-atmelavr` package.

Move large buffers into `__attribute__((noinline))` helpers.

## Adding a test to D8

D8 lives in `Marlin/src/gcode/gcode_d.cpp`.

- Set up any needed state inside the command, since G28 and G29 can't run on a bare board. For example, fill `bedlevel.z_values` and enable leveling (as `T` does), and set the position with `motion.position` + `motion.sync_plan_position()`.
- To time planning alone, disabling the stepper interrupt isn't enough, because queuing blocks wakes the stepper. Set `stepper.hold_wake` while planning (it exists only with dev mode). Each timed move must fit in the queue, or planning waits forever for a free block.
- Generate moves inside the firmware so serial speed doesn't limit the test, and print one result line per run.
- Keep large locals out of `GcodeSuite::D()` by putting each test in its own `noinline` function.
