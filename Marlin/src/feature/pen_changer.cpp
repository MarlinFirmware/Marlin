/**
 * Marlin 3D Printer Firmware
 * Copyright (c) 2026 MarlinFirmware [https://github.com/MarlinFirmware/Marlin]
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
 * feature/pen_changer.cpp - Pen changer for plotters, with a passive dock
 *
 * The pens wait in a row of holders at one side of the machine. The pen-lift servo
 * works the latch that holds a pen on the carriage:
 *
 *   Pick up: Move in with the lift raised all the way (release), lower it onto the
 *            pen (engage), raise to the pen-up angle, and move out with the pen.
 *   Drop:    Move in with the pen, raise the lift all the way so the latch lets go,
 *            and move out empty.
 *
 * Dock moves are made in carriage coordinates. The pen tip offset is applied after.
 */

#include "../inc/MarlinConfig.h"

#if ENABLED(PEN_CHANGER)

#include "pen_changer.h"

#include "../module/motion.h"
#include "../module/planner.h"
#include "../module/servo.h"
#include "../MarlinCore.h"

PenChanger pen_changer;

int8_t PenChanger::pen = -1;
xy_pos_t PenChanger::offset[PEN_CHANGER_PENS]; // Initialized by settings

// DOCK moves into the holders. ROW runs along them.
static constexpr AxisEnum DOCK = CAT(PEN_CHANGER_DOCK_AXIS, _AXIS),
                          ROW = DOCK == X_AXIS ? Y_AXIS : X_AXIS;

// The direction from the dock toward the drawing area
static constexpr float dock_away = (PEN_CHANGER_DOCK_POS) < 0.5f * (DOCK == X_AXIS ? (X_MIN_POS) + (X_MAX_POS) : (Y_MIN_POS) + (Y_MAX_POS)) ? 1 : -1;

// Where the carriage can move along the row without touching the docked pens
static constexpr float clear_pos = (PEN_CHANGER_DOCK_POS) + dock_away * (PEN_CHANGER_CLEARANCE);

static constexpr float slot_pos[] = PEN_CHANGER_SLOT_POS;
static_assert(COUNT(slot_pos) == PEN_CHANGER_PENS, "PEN_CHANGER_SLOT_POS needs one position for each of the PEN_CHANGER_PENS.");

// Every position the carriage is sent to must be reachable, since these moves aren't clamped
static constexpr bool reachable(const AxisEnum axis, const float pos) {
  return axis == X_AXIS ? WITHIN(pos, X_MIN_POS, X_MAX_POS) : WITHIN(pos, Y_MIN_POS, Y_MAX_POS);
}
static constexpr bool slots_reachable(const uint8_t i=0) {
  return i >= COUNT(slot_pos) || (reachable(ROW, slot_pos[i]) && slots_reachable(i + 1));
}
static_assert(slots_reachable(), "PEN_CHANGER_SLOT_POS has a position outside the travel limits.");
static_assert(reachable(DOCK, clear_pos), "PEN_CHANGER_CLEARANCE puts the carriage outside the travel limits.");

static bool in_dock_area(const xy_pos_t &pos) { return (pos[DOCK] - clear_pos) * dock_away < 0; }

void PenChanger::servo_angle(const uint8_t angle) {
  servo[PEN_CHANGER_SERVO_NR].move(angle);  // Waits SERVO_DELAY
}

void PenChanger::init() { servo_angle(PEN_UP_ANGLE); }

// Move one axis. Return false if the move was cut short, as by M410.
bool PenChanger::move(const AxisEnum axis, const float pos, const feedRate_t fr_mm_s) {
  motion.position[axis] = pos;
  planner.buffer_line(motion.position, fr_mm_s);
  planner.synchronize();
  if (!marlin.isRunning()) return false;

  motion.get_cartesian_from_steppers();
  xyz_pos_t actual = motion.cartes;
  TERN_(HAS_POSITION_MODIFIERS, planner.unapply_modifiers(actual, true));
  if (ABS(actual.x - motion.position.x) < 0.5f && ABS(actual.y - motion.position.y) < 0.5f) return true;

  motion.set_current_from_steppers_for_axis(ALL_AXES_ENUM);
  motion.sync_plan_position();
  return false;
}

// Move across the row, staying out of the dock area
bool PenChanger::travel(const xy_pos_t &pos, const feedRate_t fr_mm_s) {
  if (in_dock_area(motion.position) && !move(DOCK, clear_pos, fr_mm_s)) return false;
  motion.position.x = pos.x;
  motion.position.y = pos.y;
  return move(ROW, pos[ROW], fr_mm_s);
}

bool PenChanger::drop_pen() {
  xy_pos_t slot;
  slot[DOCK] = clear_pos;
  slot[ROW] = slot_pos[pen];
  if (!travel(slot, MMM_TO_MMS(PEN_CHANGER_FEEDRATE))) return false;
  if (!move(DOCK, PEN_CHANGER_DOCK_POS, MMM_TO_MMS(PEN_CHANGER_DOCK_FEEDRATE))) return false;
  servo_angle(PEN_CHANGER_RELEASE_ANGLE);
  pen = -1;
  if (!move(DOCK, clear_pos, MMM_TO_MMS(PEN_CHANGER_DOCK_FEEDRATE))) return false;
  servo_angle(PEN_UP_ANGLE);
  return true;
}

bool PenChanger::pick_pen(const uint8_t new_pen) {
  xy_pos_t slot;
  slot[DOCK] = clear_pos;
  slot[ROW] = slot_pos[new_pen];
  if (!travel(slot, MMM_TO_MMS(PEN_CHANGER_FEEDRATE))) return false;
  servo_angle(PEN_CHANGER_RELEASE_ANGLE);   // Pass above the docked pen
  if (!move(DOCK, PEN_CHANGER_DOCK_POS, MMM_TO_MMS(PEN_CHANGER_DOCK_FEEDRATE))) return false;
  servo_angle(PEN_CHANGER_ENGAGE_ANGLE);
  pen = new_pen;                            // Latched from here on
  servo_angle(PEN_UP_ANGLE);
  return move(DOCK, clear_pos, MMM_TO_MMS(PEN_CHANGER_DOCK_FEEDRATE));
}

// Record the held pen, keeping the position that of its tip
void PenChanger::set_pen(const int8_t new_pen) {
  motion.position.x -= held_offset(X_AXIS);
  motion.position.y -= held_offset(Y_AXIS);
  pen = new_pen;
  motion.position.x += held_offset(X_AXIS);
  motion.position.y += held_offset(Y_AXIS);
  motion.sync_plan_position();
}

void PenChanger::report() {
  SERIAL_ECHO_MSG("Active Pen: ", pen);
}

void PenChanger::change(const int8_t new_pen, const bool no_move) {
  if (!WITHIN(new_pen, -1, PEN_CHANGER_PENS - 1)) {
    SERIAL_ERROR_MSG("Invalid pen ", new_pen);
    return;
  }

  planner.synchronize();

  if (no_move) { set_pen(new_pen); return report(); }
  if (new_pen == pen) return report();

  if (motion.axes_should_home(_BV(X_AXIS) | _BV(Y_AXIS))) {
    SERIAL_ERROR_MSG("Home XY before changing pens");
    return;
  }

  const xy_pos_t resume = motion.position;  // Tip position to return to

  // Work in carriage coordinates while docking
  motion.position.x -= held_offset(X_AXIS);
  motion.position.y -= held_offset(Y_AXIS);
  motion.sync_plan_position();

  servo_angle(PEN_UP_ANGLE);

  const bool done = (pen < 0 || drop_pen()) && (new_pen < 0 || pick_pen(new_pen));

  // Back to tip coordinates for whatever is held now
  motion.position.x += held_offset(X_AXIS);
  motion.position.y += held_offset(Y_AXIS);
  motion.sync_plan_position();

  if (!done) {
    SERIAL_ERROR_MSG("Pen change stopped. Check the carriage, then set the pen with T<n> S1");
    return report();
  }

  // Return with the pen raised, but not into the dock area
  xy_pos_t target = resume;
  const xy_pos_t carriage = { target.x - held_offset(X_AXIS), target.y - held_offset(Y_AXIS) };
  if (in_dock_area(carriage)) target[DOCK] = clear_pos + held_offset(DOCK);
  motion.position.x = target.x;
  motion.position.y = target.y;
  planner.buffer_line(motion.position, MMM_TO_MMS(PEN_CHANGER_FEEDRATE));
  planner.synchronize();

  report();
}

#endif // PEN_CHANGER
