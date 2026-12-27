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

/* Choice of the break candidate -------------------------------------------------*/

#define AIR_BREAK_NO_CANDIDATE			(-1)

/* A candidate qualifies if it is valid, ppO2 >= ppO2Min_cbar and
 * ppO2 <= lowTarget_cbar + AIR_BREAK_LOW_BAND_CBAR. The one closest to
 * lowTarget_cbar wins; on a tie the lower ppO2 wins, then the lower index.
 * Returns the index or AIR_BREAK_NO_CANDIDATE. */
int8_t airBreak_selectLow(const uint8_t ppO2_cbar[], const bool valid[], uint8_t n, uint8_t lowTarget_cbar, uint8_t ppO2Min_cbar);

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

#ifdef __cplusplus
}
#endif

#endif /* AIR_BREAK_H */
