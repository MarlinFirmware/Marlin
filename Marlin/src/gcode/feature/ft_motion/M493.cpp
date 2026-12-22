/**
 * Marlin 3D Printer Firmware
 * Copyright (c) 2023 MarlinFirmware [https://github.com/MarlinFirmware/Marlin]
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

#include "../../../inc/MarlinConfig.h"

#if ENABLED(FT_MOTION)

#include "../../gcode.h"
#include "../../../module/ft_motion.h"
#include "../../../module/stepper.h"
#include "../../../lcd/marlinui.h"

void say_shaper_type(const AxisEnum a, bool &sep, const char axis_name) {
  if (sep) SERIAL_ECHOPGM(" ; ");
  SERIAL_CHAR(axis_name, '=');
  switch (ftMotion.cfg.shaper[a]) {
    default: break;
    case ftMotionShaper_NONE:                          SERIAL_ECHOPGM("None");      break;
    TERN_(FTM_SHAPER_ZV,    case ftMotionShaper_ZV:    SERIAL_ECHOPGM("ZV");        break);
    TERN_(FTM_SHAPER_ZVD,   case ftMotionShaper_ZVD:   SERIAL_ECHOPGM("ZVD");       break);
    TERN_(FTM_SHAPER_ZVDD,  case ftMotionShaper_ZVDD:  SERIAL_ECHOPGM("ZVDD");      break);
    TERN_(FTM_SHAPER_ZVDDD, case ftMotionShaper_ZVDDD: SERIAL_ECHOPGM("ZVDDD");     break);
    TERN_(FTM_SHAPER_EI,    case ftMotionShaper_EI:    SERIAL_ECHOPGM("EI");        break);
    TERN_(FTM_SHAPER_2HEI,  case ftMotionShaper_2HEI:  SERIAL_ECHOPGM("2 Hump EI"); break);
    TERN_(FTM_SHAPER_3HEI,  case ftMotionShaper_3HEI:  SERIAL_ECHOPGM("3 Hump EI"); break);
    TERN_(FTM_SHAPER_MZV,   case ftMotionShaper_MZV:   SERIAL_ECHOPGM("MZV");       break);
  }
  sep = true;
}

void say_shaping() {
  const ft_config_t &c = ftMotion.cfg;

  // FT Enabled (No EOL here. Printed after shaping type)
  SERIAL_ECHO_TERNARY(c.active, "Fixed-Time Motion ", "en", "dis", "abled");

  // FT Shaping
  const bool is_shaping = AXIS_IS_SHAPING(X) || AXIS_IS_SHAPING(Y) || AXIS_IS_SHAPING(Z) || AXIS_IS_SHAPING(E);
  bool sep = false;
  if (is_shaping) {
    #define STEPPER_E_NAME 'E'
    #define _SAY_SHAPER(A) say_shaper_type(_AXIS(A), sep, STEPPER_##A##_NAME);
    SERIAL_ECHOPGM(" (");
    SHAPED_CODE(_SAY_SHAPER(A), _SAY_SHAPER(B), _SAY_SHAPER(C), _SAY_SHAPER(E));
    SERIAL_CHAR(')');
  }
  SERIAL_EOL();

  // Axis Sync Enabled
  if (c.active) SERIAL_ECHO_TERNARY(c.axis_sync_enabled, "Axis Sync. ", "en", "dis", "abled\n");

  const bool z_based = TERN0(HAS_DYNAMIC_FREQ_MM, c.dynFreqMode == dynFreqMode_Z_BASED),
             g_based = TERN0(HAS_DYNAMIC_FREQ_G,  c.dynFreqMode == dynFreqMode_MASS_BASED),
             dynamic = z_based || g_based;

  // FT Dynamic Frequency Mode
  if (is_shaping) {
    #if HAS_DYNAMIC_FREQ
      SERIAL_ECHOPGM("Dynamic Frequency Mode ");
      switch (c.dynFreqMode) {
        default:
        case dynFreqMode_DISABLED: SERIAL_ECHOPGM("disabled"); break;
        #if HAS_DYNAMIC_FREQ_MM
          case dynFreqMode_Z_BASED: SERIAL_ECHOPGM("Z-based"); break;
        #endif
        #if HAS_DYNAMIC_FREQ_G
          case dynFreqMode_MASS_BASED: SERIAL_ECHOPGM("Mass-based"); break;
        #endif
      }
      SERIAL_ECHOLNPGM(".");
    #endif

    #if HAS_X_AXIS
      if (ftMotion.cfg.shaper[X_AXIS]) {
        SERIAL_CHAR(STEPPER_A_NAME);
        SERIAL_ECHO_TERNARY(dynamic, " ", "base dynamic", "static", " shaper frequency: ");
        SERIAL_ECHO(p_float_t(c.baseFreq.x, 2), F(" Hz"));
        #if HAS_DYNAMIC_FREQ
          if (dynamic) SERIAL_ECHO(F(" scaling: "), p_float_t(c.dynFreqK.x, 2), F("Hz/"), z_based ? F("mm") : F("g"));
        #endif
        SERIAL_EOL();
      }
    #endif

    #if HAS_Y_AXIS
      if (ftMotion.cfg.shaper[Y_AXIS]) {
        SERIAL_CHAR(STEPPER_B_NAME);
        SERIAL_ECHO_TERNARY(dynamic, " ", "base dynamic", "static", " shaper frequency: ");
        SERIAL_ECHO(p_float_t(c.baseFreq.y, 2), F(" Hz"));
        #if HAS_DYNAMIC_FREQ
          if (dynamic) SERIAL_ECHO(F(" scaling: "), p_float_t(c.dynFreqK.y, 2), F("Hz/"), z_based ? F("mm") : F("g"));
        #endif
        SERIAL_EOL();
      }
    #endif

    #if ENABLED(FTM_SHAPER_Z)
      if (ftMotion.cfg.shaper[Z_AXIS])
        SERIAL_ECHOLN(C(STEPPER_C_NAME), F(" shaper frequency: "), p_float_t(c.baseFreq.z, 2), F(" Hz"));
    #endif

    #if ENABLED(FTM_SHAPER_E)
      if (ftMotion.cfg.shaper[E_AXIS])
        SERIAL_ECHOLN(C('E'), F(" shaper frequency: "), p_float_t(c.baseFreq.e, 2), F(" Hz"));
    #endif
  }
}

void GcodeSuite::M493_report(const bool forReplay/*=true*/) {
  TERN_(MARLIN_SMALL_BUILD, return);

  report_heading_etc(forReplay, F(STR_FT_MOTION));
  const ft_config_t &c = ftMotion.cfg;

  SERIAL_ECHOLNPGM(
    "  M493 S", c.active
    OPTARG(HAS_DYNAMIC_FREQ, " D", c.dynFreqMode)
    // Axis Synchronization
    , " H", c.axis_sync_enabled
  );

  // Dynamic Frequency scaling (dynFreqK) is XY-only, so only report for X and Y.
  #define F_REPORT_X , F(" F"), c.dynFreqK.X
  #define F_REPORT_Y , F(" F"), c.dynFreqK.Y
  #define F_REPORT_Z
  #define F_REPORT_E
  #define _REPORT_M493_AXIS(A) \
    SERIAL_ECHOLN(F("  M493 "), C(AXIS_CHAR(_AXIS(A))) \
      , F(" C"), c.shaper.A \
      , F(" A"), c.baseFreq.A \
      TERN_(HAS_DYNAMIC_FREQ, F_REPORT_##A) \
      , F(" I"), c.zeta.A \
      OPTARG(HAS_FTM_EI_SHAPING, F(" Q"), c.vtol.A) \
    );
  // Shaper type for each axis
  SHAPED_MAP(_REPORT_M493_AXIS);
}

/**
 * M493: Set Fixed-time Motion Control parameters
 *
 *    S<bool> Set Fixed-Time motion mode on or off. Ignored with NO_STANDARD_MOTION.
 *       0: Fixed-Time Motion OFF (Standard Motion)
 *       1: Fixed-Time Motion ON
 *
 *    V         Flag to request version (Version 2+). (No reply = Version < 2)
 *              Also reports FTM_FS (FS:) and the available Compensator Modes (C:).
 *
 *    H<bool> Enable (1) or Disable (0) Axis Synchronization.
 *
 * Linear / Pressure Advance:
 *
 *    P<bool> Enable (1) or Disable (0) Linear Advance pressure control
 *
 * Specifying Axes (for A,C,F,I,Q):
 *
 *    X/Y/Z/E : Flag the axes (or core steppers) on which to apply the given parameters
 *              If none are given then XY is assumed.
 *
 * Compensator / Input Shaper:
 *
 *    C<mode>   Set Compensator Mode (Input Shaper) for the specified axes
 *              Users / slicers must remember to set the mode for all relevant axes!
 *       0: NONE  : No input shaper
 *       1: ZV    : Zero Vibration
 *       2: ZVD   : Zero Vibration and Derivative
 *       3: ZVDD  : Zero Vibration, Derivative, and Double Derivative
 *       4: ZVDDD : Zero Vibration, Derivative, Double Derivative, and Triple Derivative
 *       5: EI    : Extra-Intensive
 *       6: 2HEI  : 2-Hump Extra-Intensive
 *       7: 3HEI  : 3-Hump Extra-Intensive
 *       8: MZV   : Modified Zero Vibration
 *
 *    A<Hz>     Set static/base frequency for the specified axes only X and Y axes
 *    I<flt>    Set damping ratio for the specified axes
 *    Q<flt>    Set vibration tolerance (vtol) for the specified axes
 *
 * Dynamic Frequency Mode:
 *
 *    D<mode> Set Dynamic Frequency mode (for all axis compensators)
 *       0: DISABLED
 *       1: Z-based (Requires a Z axis)
 *       2: Mass-based (Requires X and E axes)
 *
 *    F<Hz>     Set frequency scaling for the specified axes
 *
 */
void GcodeSuite::M493() {
  // Request version of FTM. (No response = Version < 2)
  if (parser.seen('V') && !parser.has_value()) {
    // Followed by the sample rate and available (C)ompensator modes
    SERIAL_ECHOLNPGM("FTM V" STRINGIFY(FTM_VERSION) " FS:", int(FTM_FS), " C:0"
      TERN_(FTM_SHAPER_ZV,    ",1")
      TERN_(FTM_SHAPER_ZVD,   ",2")
      TERN_(FTM_SHAPER_ZVDD,  ",3")
      TERN_(FTM_SHAPER_ZVDDD, ",4")
      TERN_(FTM_SHAPER_EI,    ",5")
      TERN_(FTM_SHAPER_2HEI,  ",6")
      TERN_(FTM_SHAPER_3HEI,  ",7")
      TERN_(FTM_SHAPER_MZV,   ",8")
    );
    return;
  }

  struct { bool update:1, report:1; } flag = { false };

  if (!parser.seen_any())
    flag.report = true;

  ft_config_t &c = ftMotion.cfg;

  #if HAS_STANDARD_MOTION
    // Parse 'S' mode parameter.
    if (parser.seen('S')) {
      const bool active = parser.value_bool();
      if (active != c.active) {
        ftMotion.toggle();
        flag.report = true;
      }
    }
  #endif

  #if NUM_AXES_SHAPED > 0

    const bool seenC = parser.seenval('C');
    const ftMotionShaper_t shaperVal = seenC ? (ftMotionShaper_t)parser.value_byte() : ftMotionShaper_NONE;
    constexpr uint16_t shaper_mask = _BV(ftMotionShaper_NONE)
      | TERN0(FTM_SHAPER_ZV,    _BV(ftMotionShaper_ZV))
      | TERN0(FTM_SHAPER_ZVD,   _BV(ftMotionShaper_ZVD))
      | TERN0(FTM_SHAPER_ZVDD,  _BV(ftMotionShaper_ZVDD))
      | TERN0(FTM_SHAPER_ZVDDD, _BV(ftMotionShaper_ZVDDD))
      | TERN0(FTM_SHAPER_EI,    _BV(ftMotionShaper_EI))
      | TERN0(FTM_SHAPER_2HEI,  _BV(ftMotionShaper_2HEI))
      | TERN0(FTM_SHAPER_3HEI,  _BV(ftMotionShaper_3HEI))
      | TERN0(FTM_SHAPER_MZV,   _BV(ftMotionShaper_MZV));
    const bool goodShaper = shaperVal <= ftMotionShaper_MZV && TEST(shaper_mask, shaperVal);
    if (seenC && !goodShaper) {
      SERIAL_ECHOLN(F("?Invalid "), F("(C)ompensator value. (Use M493 V to list)"));
      return;
    }
    auto set_shaper = [&](const AxisEnum axis, ftMotionShaper_t newsh) {
      if (c.setShaper(axis, newsh))
        flag.update = flag.report = true;
    };

  #endif // NUM_AXES_SHAPED > 0

  // Parse bool 'H' Axis Synchronization parameter.
  if (parser.seen('H') && c.setAxisSync(parser.value_bool()))
    flag.report = true;

  #if HAS_DYNAMIC_FREQ

    // Dynamic frequency mode parameter.
    if (parser.seenval('D')) {
      if (AXIS_IS_SHAPING(X) || AXIS_IS_SHAPING(Y)) {
        switch (c.setDynFreqMode(parser.value_byte())) {
          case 0: break; // Same value, no update
          case 1: flag.report = true; break; // New value, updated
          default: SERIAL_ECHOLN(F("?Invalid "), F("(D)ynamic Frequency Mode value.")); break;
        }
      }
      else
        SERIAL_ECHOLNPGM("?Shaper required for (D)ynamic Frequency Mode ", c.dynFreqMode, ".");
    }

    const bool modeUsesDynFreq = c.modeUsesDynFreq();

  #endif // HAS_DYNAMIC_FREQ

  // Frequency parameter
  const bool seenA = parser.seenval('A');
  const float baseFreqVal = seenA ? parser.value_float() : 0.0f;
  const bool goodBaseFreq = seenA && c.goodBaseFreq(baseFreqVal);
  if (seenA && !goodBaseFreq)
    SERIAL_ECHOLN(F("?Invalid "), F("(A) Base Frequency value. ("), int(FTM_MIN_SHAPE_FREQ), C('-'), int((FTM_FS) / 2), C(')'));

  #if HAS_DYNAMIC_FREQ
    // Dynamic Frequency parameter
    const bool seenF = parser.seenval('F');
    const float baseDynFreqVal = seenF ? parser.value_float() : 0.0f;
    if (seenF && !modeUsesDynFreq)
      SERIAL_ECHOLNPGM("?Wrong mode for (F)requency scaling.");
  #endif

  // Zeta parameter
  const bool seenI = parser.seenval('I');
  const float zetaVal = seenI ? parser.value_float() : 0.0f;
  const bool goodZeta = seenI && c.goodZeta(zetaVal);
  if (seenI && !goodZeta)
    SERIAL_ECHOLN(F("?Invalid "), F("(I) Zeta value. (0.00-" STRINGIFY(FTM_MAX_DAMPENING) ")")); // Zeta out of range

  #if HAS_FTM_EI_SHAPING
    // Vibration Tolerance parameter
    const bool seenQ = parser.seenval('Q');
    const float vtolVal = seenQ ? parser.value_float() : 0.0f;
    const bool goodVtol = seenQ && c.goodVtol(vtolVal);
    if (seenQ && !goodVtol)
      SERIAL_ECHOLN(F("?Invalid "), F("(Q) Vibration Tolerance value. (0.0-1.0)")); // VTol out of range
  #endif

  const bool apply_xy = !parser.seen("XYZE");

  #if HAS_X_AXIS

    if (apply_xy || parser.seen_test('X')) {

      // Set shaper if given
      if (seenC) set_shaper(X_AXIS, shaperVal);

      // Parse X frequency parameter
      if (seenA) {
        if (AXIS_IS_SHAPING(X)) {
          // TODO: Frequency minimum is dependent on the shaper used; the above check isn't always correct.
          if (goodBaseFreq && c.setBaseFreq(X_AXIS, baseFreqVal))
            flag.update = flag.report = true;
        }
        else // Mode doesn't use frequency.
          SERIAL_ECHOLNPGM("?Wrong mode for ", C(STEPPER_A_NAME), " (A) frequency.");
      }

      #if HAS_DYNAMIC_FREQ
        // Parse X frequency scaling parameter
        if (seenF && c.setDynFreqK(X_AXIS, baseDynFreqVal))
          flag.report = true;
      #endif

      // Parse X zeta parameter
      if (seenI) {
        if (AXIS_IS_SHAPING(X)) {
          if (goodZeta && c.setZeta(X_AXIS, zetaVal))
            flag.update = true;
        }
        else
          SERIAL_ECHOLNPGM("?Wrong mode for ", C(STEPPER_A_NAME), " (I) zeta parameter.");
      }

      #if HAS_FTM_EI_SHAPING
        // Parse X vtol parameter
        if (seenQ) {
          if (AXIS_IS_EISHAPING(X)) {
            if (goodVtol && c.setVtol(X_AXIS, vtolVal))
              flag.update = true;
          }
          else
            SERIAL_ECHOLNPGM("?Wrong mode for ", C(STEPPER_A_NAME), " (Q) vtol parameter.");
        }
      #endif
    }

  #endif // HAS_X_AXIS

  #if HAS_Y_AXIS

    if (apply_xy || parser.seen_test('Y')) {

      // Set shaper if given
      if (seenC) set_shaper(Y_AXIS, shaperVal);

      // Parse Y frequency parameter
      if (seenA) {
        if (AXIS_IS_SHAPING(Y)) {
          if (goodBaseFreq && c.setBaseFreq(Y_AXIS, baseFreqVal))
            flag.update = flag.report = true;
        }
        else // Mode doesn't use frequency.
          SERIAL_ECHOLNPGM("?Wrong mode for ", C(STEPPER_B_NAME), " (A) frequency.");
      }

      #if HAS_DYNAMIC_FREQ
        // Parse Y frequency scaling parameter
        if (seenF && c.setDynFreqK(Y_AXIS, baseDynFreqVal))
          flag.report = true;
      #endif

      // Parse Y zeta parameter
      if (seenI) {
        if (AXIS_IS_SHAPING(Y)) {
          if (goodZeta && c.setZeta(Y_AXIS, zetaVal))
            flag.update = true;
        }
        else
          SERIAL_ECHOLNPGM("?Wrong mode for ", C(STEPPER_B_NAME), " (I) zeta parameter.");
      }

      #if HAS_FTM_EI_SHAPING
        // Parse Y vtol parameter
        if (seenQ) {
          if (AXIS_IS_EISHAPING(Y)) {
            if (goodVtol && c.setVtol(Y_AXIS, vtolVal))
              flag.update = true;
          }
          else
            SERIAL_ECHOLNPGM("?Wrong mode for ", C(STEPPER_B_NAME), " (Q) vtol parameter.");
        }
      #endif
    }

  #endif // HAS_Y_AXIS

  #if ENABLED(FTM_SHAPER_Z)

    if (parser.seen_test('Z')) {

      // Set shaper if given
      if (seenC) set_shaper(Z_AXIS, shaperVal);

      // Parse Z frequency parameter
      if (seenA) {
        if (AXIS_IS_SHAPING(Z)) {
          if (goodBaseFreq && c.setBaseFreq(Z_AXIS, baseFreqVal))
            flag.update = flag.report = true;
        }
        else // Mode doesn't use frequency.
          SERIAL_ECHOLNPGM("?Wrong mode for ", C(STEPPER_C_NAME), " (A) frequency.");
      }

      #if HAS_DYNAMIC_FREQ
        // Parse Z frequency scaling parameter
        if (seenF)
          SERIAL_ECHOLNPGM("?Wrong axis for (F)requency scaling.");
      #endif

      // Parse Z zeta parameter
      if (seenI) {
        if (AXIS_IS_SHAPING(Z)) {
          if (goodZeta && c.setZeta(Z_AXIS, zetaVal))
            flag.update = true;
        }
        else
          SERIAL_ECHOLNPGM("?Wrong mode for ", C(STEPPER_C_NAME), " (I) zeta parameter.");
      }

      #if HAS_FTM_EI_SHAPING
        // Parse Z vtol parameter
        if (seenQ) {
          if (AXIS_IS_EISHAPING(Z)) {
            if (goodVtol && c.setVtol(Z_AXIS, vtolVal))
              flag.update = true;
          }
          else
            SERIAL_ECHOLNPGM("?Wrong mode for ", C(STEPPER_C_NAME), " (Q) vtol parameter.");
        }
      #endif
    }

  #endif // FTM_SHAPER_Z

  #if ENABLED(FTM_SHAPER_E)

    if (parser.seen_test('E')) {

      // Set shaper if given
      if (seenC) set_shaper(E_AXIS, shaperVal);

      // Parse E frequency parameter
      if (seenA) {
        if (AXIS_IS_SHAPING(E)) {
          if (goodBaseFreq && c.setBaseFreq(E_AXIS, baseFreqVal))
            flag.update = flag.report = true;
        }
        else // Mode doesn't use frequency.
          SERIAL_ECHOLNPGM("?Wrong mode for ", C('E'), " (A) frequency.");
      }

      #if HAS_DYNAMIC_FREQ
        // Parse E frequency scaling parameter
        if (seenF)
          SERIAL_ECHOLNPGM("?Wrong axis for (F)requency scaling.");
      #endif

      // Parse E zeta parameter
      if (seenI) {
        if (AXIS_IS_SHAPING(E)) {
          if (goodZeta && c.setZeta(E_AXIS, zetaVal))
            flag.update = true;
        }
        else
          SERIAL_ECHOLNPGM("?Wrong mode for ", C('E'), " (I) zeta parameter.");
      }

      #if HAS_FTM_EI_SHAPING
        // Parse E vtol parameter
        if (seenQ) {
          if (AXIS_IS_EISHAPING(E)) {
            if (goodVtol && c.setVtol(E_AXIS, vtolVal))
              flag.update = true;
          }
          else
            SERIAL_ECHOLNPGM("?Wrong mode for ", C('E'), " (Q) vtol parameter.");
        }
      #endif
    }

  #endif // FTM_SHAPER_E

  if (flag.update || flag.report)
    ui.refresh();

  if (flag.report) say_shaping();
}

#endif // FT_MOTION
