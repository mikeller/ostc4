///////////////////////////////////////////////////////////////////////////////
/// -*- coding: UTF-8 -*-
///
/// \file   Discovery/Inc/air_break.h
/// \brief  Air break regime: state machine, timers and choice of the break
///         candidate, from plain inputs.
///
/// The module is an informational aid. It has no influence on the
/// decompression calculation, the TTS or the decompression schedule: air
/// breaks are not modelled there. It uses standard C only (no HAL, no firmware
/// globals) so that it can be tested on the host (see tests/air_break).
///
/// The caller supplies the current dive time, the CNS, the decompression
/// obligation and the ppO2 of the current selection (and of the candidates for
/// a break) at the current depth. All ppO2 values are in cbar (0.01 bar).
///
/// Regime (see SAirBreakCfg in air_break_cfg.h): when the CNS has reached the
/// trigger during a decompression obligation, the diver owes a break of
/// lowMinutes on a low ppO2. After the break the diver spends highMinutes on
/// the high ppO2, and then owes the next break, and so on. The regime ends
/// when the obligation ends, the dive ends or the feature is switched off. It
/// does not end when the CNS falls below the trigger.
///
/// States:
///   AB_IDLE        no regime.
///   AB_BREAK_DUE   a break is owed, the diver is not on a low ppO2.
///   AB_ON_BREAK    the diver is on a low ppO2 and accumulates the low time.
///                  Leaving the low ppO2 early returns to AB_BREAK_DUE, the
///                  accumulated low time is kept (the remaining time is owed).
///   AB_BACK_DUE    the low time is complete, the diver should go back to the
///                  high ppO2.
///   AB_HIGH        the diver is back on the high ppO2. Any ppO2 above the low
///                  band counts as high. The time on a low ppO2 does not
///                  advance the high timer; if the diver stays low for
///                  lowMinutes without leaving it, this counts as a break
///                  that was taken without a hint and the high timer restarts.
///
/// Time: the timers use the difference of now_s between two calls. A time step
/// backwards counts as 0 s, a jump forwards (for example the simulator) counts
/// in full. The first call after airBreak_reset() counts as 0 s.
///
/// \par Copyright (c) 2026 Heinrichs Weikamp gmbh
///
///     This program is free software: you can redistribute it and/or modify
///     it under the terms of the GNU General Public License as published by
///     the Free Software Foundation, either version 3 of the License, or
///     (at your option) any later version.
///
///     This program is distributed in the hope that it will be useful,
///     but WITHOUT ANY WARRANTY; without even the implied warranty of
///     MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
///     GNU General Public License for more details.
///
///     You should have received a copy of the GNU General Public License
///     along with this program.  If not, see <http://www.gnu.org/licenses/>.
//////////////////////////////////////////////////////////////////////////////

#ifndef AIR_BREAK_H
#define AIR_BREAK_H

#include <stdint.h>
#include <stdbool.h>

#include "air_break_cfg.h"

#ifdef __cplusplus
 extern "C" {
#endif

/* Configuration ----------------------------------------------------------------*/

void airBreak_cfgDefaults(SAirBreakCfg *cfg);
/* Clamps every field to its range and repairs an invalid enable (to off).
 * Returns the number of corrected fields. */
uint8_t airBreak_cfgSanitize(SAirBreakCfg *cfg);
/* Next value of a field in the menu: one step up or down inside min..max, wrapping
 * around at the ends. A value outside of the range is first brought into it, so the
 * result is always inside min..max. */
uint8_t airBreak_cfgStepValue(uint8_t value, uint8_t min, uint8_t max, bool up);

/* Choice of the break candidate -------------------------------------------------*/

#define AIR_BREAK_NO_CANDIDATE			(-1)

/* A candidate qualifies if it is valid, ppO2 >= ppO2Min_cbar and
 * ppO2 <= lowTarget_cbar + AIR_BREAK_LOW_BAND_CBAR. The one closest to
 * lowTarget_cbar wins; on a tie the lower ppO2 wins, then the lower index.
 * Returns the index or AIR_BREAK_NO_CANDIDATE. */
int8_t airBreak_selectLow(const uint8_t ppO2_cbar[], const bool valid[], uint8_t n, uint8_t lowTarget_cbar, uint8_t ppO2Min_cbar);

/* ppO2 at the current depth and the back-to-high target ----------------------------*/

/* Upper limit of the low band: lowTarget + AIR_BREAK_LOW_BAND_CBAR [cbar]. A ppO2 above it counts as high. */
uint8_t airBreak_lowLimit_cbar(const SAirBreakCfg *cfg);

/* ppO2 of a gas breathed directly (open circuit or bailout): o2_percent * pDry_bar, with pDry_bar the ambient
 * pressure less the water vapour pressure (the caller supplies it, it is the formula used to colour the gas in
 * the dive screen). Rounded to the nearest cbar, limited to 255. */
uint8_t airBreak_ocPpO2_cbar(uint8_t o2_percent, float pDry_bar);

/* Effective ppO2 on a loop: the higher of the setpoint and the ppO2 of the diluent at depth, limited to the
 * ambient pressure. The diluent ppO2 is computed like airBreak_ocPpO2_cbar(). */
uint8_t airBreak_loopPpO2_cbar(uint8_t setpoint_cbar, uint8_t diluentO2_percent, float pAmb_bar, float pDry_bar);

/* Gas to go back to after a break (open circuit or bailout). Index = gas id, arrays as for airBreak_selectLow().
 * The remembered gas (the one used when the break started, AIR_BREAK_NO_CANDIDATE if none) is chosen if it is
 * valid and its ppO2 at the current depth is above the low band and not above ppO2MaxDeco_cbar. Otherwise
 * betterId (the gas the existing better gas logic recommends for this depth) is chosen if it is valid and above
 * the low band. Returns the index or AIR_BREAK_NO_CANDIDATE if there is no gas to go back to. */
int8_t airBreak_backTargetOc(int8_t rememberedId, int8_t betterId, const uint8_t ppO2_cbar[], const bool valid[], uint8_t n,
		uint8_t ppO2MaxDeco_cbar, uint8_t lowLimit_cbar);

/* Setpoint to go back to after a break (loop). The first one of the remembered setpoint (used when the break
 * started), the deco setpoint and the high setpoint that is above the low band (lowLimit_cbar); 0 means "not
 * available" for each of them and for the result. */
uint8_t airBreak_backTargetCcr(uint8_t remembered_cbar, uint8_t deco_cbar, uint8_t high_cbar, uint8_t lowLimit_cbar);

/* State machine -------------------------------------------------------------------*/

typedef enum
{
	AB_IDLE = 0,
	AB_BREAK_DUE,
	AB_ON_BREAK,
	AB_BACK_DUE,
	AB_HIGH
} airBreakState_t;

typedef enum
{
	AIR_BREAK_HINT_NONE = 0,
	AIR_BREAK_HINT_BREAK,							/* go on break */
	AIR_BREAK_HINT_BACK								/* go back to the high ppO2 */
} airBreakHint_t;

typedef struct
{
	uint8_t state;									/* airBreakState_t */
	bool timeValid;									/* lastNow_s is valid */
	bool lowNow;									/* the current ppO2 was in the low band at the last update */
	bool lowAvailable;								/* a break candidate existed at the last update */
	uint32_t lastNow_s;								/* now_s of the last update */
	uint32_t lowAcc_s;								/* accumulated time on the low ppO2 */
	uint32_t highAcc_s;								/* accumulated time on the high ppO2 (AB_HIGH) */
} SAirBreak;

typedef struct
{
	uint32_t now_s;									/* dive time */
	bool inDive;
	bool decoObligation;							/* a decompression stop is pending, a safety stop does not count */
	float cns_pct;
	uint8_t currentPpO2_cbar;						/* effective ppO2 of the current selection */
	bool lowAvailable;								/* a break candidate exists */
} SAirBreakInput;

void airBreak_reset(SAirBreak *ab);
void airBreak_update(SAirBreak *ab, const SAirBreakCfg *cfg, const SAirBreakInput *in);

/* Queries (read only) ----------------------------------------------------------------*/

airBreakHint_t airBreak_hint(const SAirBreak *ab);
/* True if the better gas and better setpoint hints should be muted: the diver is on a low ppO2 during the break. */
bool airBreak_suppressHighHints(const SAirBreak *ab);
/* True if a break is due but there is no candidate to switch to. */
bool airBreak_noCandidate(const SAirBreak *ab);
/* Time still owed on the low ppO2 [s]. 0 outside of a break. */
uint32_t airBreak_remainingLow_s(const SAirBreak *ab, const SAirBreakCfg *cfg);
/* Time until the next break is due [s]. 0 outside of AB_HIGH. */
uint32_t airBreak_remainingHigh_s(const SAirBreak *ab, const SAirBreakCfg *cfg);

/* Display of the hint (dive screen) ------------------------------------------------*/

/* Label of the air break state in the bottom left field of the dive screen. */
typedef enum
{
	AB_LABEL_NONE = 0,								/* no label: idle, high period */
	AB_LABEL_BREAK,									/* "Air break": a break is due */
	AB_LABEL_RUN,									/* "Break m:ss": on the break, remaining low time */
	AB_LABEL_END									/* "Break end": go back to the high ppO2 */
} airBreakLabel_t;

/* Content of the bottom left field of the dive screen. */
typedef enum
{
	AB_FIELD_ALGORITHM = 0,							/* GF / VPM / aGF, the existing content */
	AB_FIELD_CNS_HIGH,								/* "CNS high" warning */
	AB_FIELD_AIR_BREAK								/* label of the air break state */
} airBreakField_t;

/* Label for the hint (airBreak_hint()) and the on break state (AB_ON_BREAK). A hint takes precedence. */
airBreakLabel_t airBreak_labelKind(airBreakHint_t hint, bool onBreak);
/* True for the labels that call for an action (they blink between the warning and the normal colour). */
bool airBreak_labelBlinks(airBreakLabel_t kind);
/* Content of the field: the CNS high warning shows in its phase of the alternation (cnsPhase), in the other phase
 * the air break label replaces the algorithm line. */
airBreakField_t airBreak_fieldContent(bool cnsHigh, bool cnsPhase, airBreakLabel_t kind);
/* Write seconds as "m:ss" (minutes not limited to 2 digits are clamped to 99:59). Returns the length written,
 * always terminated if size > 0. */
uint8_t airBreak_formatMinSec(char *out, uint8_t size, uint32_t seconds);

#ifdef __cplusplus
}
#endif

#endif /* AIR_BREAK_H */
