///////////////////////////////////////////////////////////////////////////////
/// -*- coding: UTF-8 -*-
///
/// \file   Discovery/Inc/ascent_guide.h
/// \brief  Ascent rate guide: vertical speed estimate, target ascent rate,
///         colour classification and bar geometry for the ascent rate field.
///
/// The module is an informational display aid. It has no influence on the
/// decompression calculation, the maximum ascent rate warning or the existing
/// ascent rate indicator. It uses standard C only so that it can be tested on
/// the host (see tests/ascent_guide).
///
/// Units and sign convention: depth in metres, vertical speed in m/min with
/// ascent positive (same as SLifeData.ascent_rate_meter_per_min), time in ms.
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

#ifndef ASCENT_GUIDE_H
#define ASCENT_GUIDE_H

#include <stdint.h>
#include <stdbool.h>

#include "ascent_guide_cfg.h"

#ifdef __cplusplus
 extern "C" {
#endif

/* Vertical speed estimator --------------------------------------------------*/

/* The estimator fits a straight line to the depth samples of the last
 * ASCENT_GUIDE_WINDOW_MS (least squares, actual sample times). Samples closer
 * than ASCENT_GUIDE_MIN_SPACING_MS are skipped, because the pressure sensor
 * delivers a new pressure value only every 200 ms. */
#define ASCENT_GUIDE_RING_SIZE			(68u)		/* >= WINDOW_MS / MIN_SPACING_MS + 1 (67) */
#define ASCENT_GUIDE_WINDOW_MS			(10000u)	/* length of the fitted time window */
#define ASCENT_GUIDE_MIN_SPACING_MS		(150u)		/* samples closer to the last stored one are ignored */
#define ASCENT_GUIDE_MAX_GAP_MS			(2000u)		/* a longer gap between samples discards the history */
#define ASCENT_GUIDE_STALE_MS			(1500u)		/* no estimate if the newest sample is older than this */
#define ASCENT_GUIDE_MIN_SAMPLES		(20u)		/* minimum samples inside the window for an estimate */
#define ASCENT_GUIDE_MIN_SPAN_MS		(8000u)		/* minimum time covered by the samples for an estimate */
#define ASCENT_GUIDE_MAX_PLAUSIBLE_MPS	(4.0f)		/* faster depth change between samples = measurement error */

typedef struct
{
	uint16_t dtPrev_ms[ASCENT_GUIDE_RING_SIZE];		/* time since the sample before (at most MAX_GAP_MS, 0 for the first one) */
	float depth_m[ASCENT_GUIDE_RING_SIZE];
	uint8_t next;									/* ring index of the next sample to write */
	uint8_t count;									/* number of valid samples in the ring */
	uint32_t lastTick_ms;							/* time of the newest sample */
} SAscentGuideEstimator;

void ascentGuide_estReset(SAscentGuideEstimator *est);
void ascentGuide_estAddSample(SAscentGuideEstimator *est, uint32_t tick_ms, float depth_m);
bool ascentGuide_estGetSpeed(const SAscentGuideEstimator *est, uint32_t now_ms, float *speed_m_per_min);

/* Target ascent rate ---------------------------------------------------------*/

#define ASCENT_GUIDE_DEPTH_HYST_M		(0.5f)		/* depth band changes only after crossing the boundary by this margin */

typedef struct
{
	int8_t band;									/* active band (0 = shallowest enabled band, last = base rate), -1 = none selected yet */
} SAscentGuideTargetSel;

/* result of ascentGuide_cfgCheck(): the line of the configuration which causes a problem */
#define ASCENT_GUIDE_ISSUE_BASE			(0x01u)
#define ASCENT_GUIDE_ISSUE_BAND(n)		((uint8_t)(0x02u << (n)))

void ascentGuide_targetReset(SAscentGuideTargetSel *sel);
bool ascentGuide_cfgConfigured(const SAscentGuideCfg *cfg);
uint8_t ascentGuide_cfgCheck(const SAscentGuideCfg *cfg);
bool ascentGuide_cfgValid(const SAscentGuideCfg *cfg);
uint8_t ascentGuide_sanitizeCfg(SAscentGuideCfg *cfg);
bool ascentGuide_selectTarget(const SAscentGuideCfg *cfg, SAscentGuideTargetSel *sel, bool depthValid, float depth_m, float *target_m_per_min);

/* Colour classification ------------------------------------------------------
 * The goal is to hold the target rate: a diver who is ascending too slowly
 * (more time to on-gas) and a diver who is ascending too fast both deviate.
 * Stationary depth and descent are never a deviation. */

#define ASCENT_GUIDE_TOL_ABS			(0.3f)		/* [m/min] lowest tolerance around the target (user interface value, no safety limit) */
#define ASCENT_GUIDE_TOL_REL			(0.20f)		/* relative tolerance around the target */
#define ASCENT_GUIDE_TOL_HYST			(0.5f)		/* hysteresis in fractions of the tolerance */
#define ASCENT_GUIDE_SLOW_MIN_ABS		(0.15f)		/* [m/min] a speed below this and below SLOW_MIN_FRAC of the target is no ascent */
#define ASCENT_GUIDE_SLOW_MIN_FRAC		(0.30f)
#define ASCENT_GUIDE_SLOW_PERSIST_MS	(10000u)	/* too slow is shown after this time in the too slow range */
#define ASCENT_GUIDE_FAST_PERSIST_MS	(3000u)		/* too fast is shown after this time in the too fast range */
#define ASCENT_GUIDE_GRACE_MS			(15000u)	/* no too slow for this time after the target changed */
#define ASCENT_GUIDE_CONSTRAINT_MARGIN_M	(3.0f)	/* ascent is constrained by a stop or ceiling at this height above it */

typedef enum
{
	ASCENT_GUIDE_CLASS_NEUTRAL = 0,					/* normal information colour */
	ASCENT_GUIDE_CLASS_TOO_SLOW,					/* yellow */
	ASCENT_GUIDE_CLASS_ON_TARGET,					/* green */
	ASCENT_GUIDE_CLASS_TOO_FAST,					/* red, relative to the target */
	ASCENT_GUIDE_CLASS_WARNING						/* red, existing excessive ascent warning */
} ascentGuideClass_t;

typedef enum
{
	ASCENT_GUIDE_ZONE_NONE = 0,						/* stationary, descent, no ascent or nothing to compare with */
	ASCENT_GUIDE_ZONE_BELOW,						/* ascent below the tolerance of the target */
	ASCENT_GUIDE_ZONE_ON,							/* within the tolerance */
	ASCENT_GUIDE_ZONE_ABOVE							/* ascent above the tolerance */
} ascentGuideZone_t;

typedef struct
{
	uint8_t cls;									/* result of the last call */
	uint8_t zone;									/* range of the speed with hysteresis, before the persistence */
	uint32_t zoneSince_ms;							/* time at which the speed entered the zone (too slow: after grace and constraint) */
	bool targetKnown;
	float lastTarget;
	bool graceActive;
	uint32_t graceUntil_ms;
} SAscentGuideClassState;

float ascentGuide_tolerance(float target_m_per_min);
bool ascentGuide_ascentConstrained(bool decoKnown, float depth_m, float ceiling_m, float stopDepth_m, bool safetyStopHold);
uint8_t ascentGuide_classify(SAscentGuideClassState *state, bool speedValid, float speed_m_per_min, bool targetValid, float target_m_per_min,
		bool warning, bool slowSuppressed, uint32_t now_ms);

/* Bar geometry ---------------------------------------------------------------*/

#define ASCENT_GUIDE_BAR_ZERO_FRAC		(0.75f)		/* zero position, fraction of the bar height down from the top */
#define ASCENT_GUIDE_BAR_TARGET_FRAC	(0.30f)		/* target position, fraction of the bar height down from the top */
#define ASCENT_GUIDE_BAR_DEFAULT_REF	(10.0f)		/* [m/min] scale reference if no target is available */

typedef struct
{
	int16_t zeroY;									/* position of the zero tick */
	int16_t targetY;								/* position of the target tick */
	int16_t tolLowY;								/* lower end of the tolerance band, clipped to the bar */
	int16_t tolHighY;								/* upper end of the tolerance band, clipped to the bar */
	int16_t fillEndY;								/* free end of the bar, clipped to the bar */
	int8_t saturation;								/* +1: ascent exceeds the bar, -1: descent exceeds the bar */
} SAscentGuideBar;

/* Rows increase upwards (screen convention of the gfx engine). bottomY < topY. */
void ascentGuide_barLayout(int16_t bottomY, int16_t topY, bool speedValid, float speed_m_per_min, bool targetValid, float target_m_per_min, SAscentGuideBar *bar);

/* Unit conversion and formatting (display units are m, m/min or ft, ft/min) --*/

uint16_t ascentGuide_rateToDisplay_dm(uint8_t rate_dm, bool nonMetric);
uint8_t ascentGuide_rateFromDisplay_dm(uint16_t display_dm, bool nonMetric);
uint16_t ascentGuide_depthToDisplay(uint8_t depth_m, bool nonMetric);
uint8_t ascentGuide_depthFromDisplay(uint16_t display, bool nonMetric);
int8_t ascentGuide_formatSpeed(char *text, uint8_t size, float speedDisplay_per_min);
uint16_t ascentGuide_speedTextWidth(const char *text);
bool ascentGuide_arrowFits(const char *speedText);

/* Controller -------------------------------------------------------------------
 * Combines estimator, target selection and classification. The field only reads
 * the result. */

typedef struct
{
	SAscentGuideEstimator est;
	SAscentGuideTargetSel sel;
	SAscentGuideClassState classState;

	bool speedValid;								/* false: no valid estimate, show as unavailable */
	float speed_m_per_min;							/* ascent positive */
	bool targetValid;								/* false: no target, neutral colour, no target tick */
	float target_m_per_min;
	uint8_t cls;									/* ascentGuideClass_t */
} SAscentGuide;

void ascentGuide_reset(SAscentGuide *guide);
void ascentGuide_addSample(SAscentGuide *guide, uint32_t tick_ms, float depth_m);
void ascentGuide_evaluate(SAscentGuide *guide, const SAscentGuideCfg *cfg, uint32_t now_ms, bool depthValid, float depth_m, bool warning, bool slowSuppressed);

/* Drawing of the bar ----------------------------------------------------------
 * The shapes are described here with a painter supplied by the caller, so that
 * the geometry can be tested on the host. Coordinates are those of the screen
 * without flip: x to the right, y upwards (screen convention of the gfx
 * engine). Rectangles include x0 .. x1 - 1 and y0 .. y1 - 1. */

typedef enum
{
	ASCENT_GUIDE_COLOR_TRACK = 0,					/* outline of the bar */
	ASCENT_GUIDE_COLOR_TOLERANCE,					/* subdued band around the target */
	ASCENT_GUIDE_COLOR_FILL,						/* bar and arrows: colour of the classification */
	ASCENT_GUIDE_COLOR_TICK,						/* target and zero tick */
	ASCENT_GUIDE_COLOR_CUT							/* background colour, makes the target tick visible in the bar */
} ascentGuideColor_t;

typedef struct
{
	void (*fillRect)(void *ctx, int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint8_t color);
	void (*fillTriangle)(void *ctx, int16_t ax, int16_t ay, int16_t bx, int16_t by, int16_t cx, int16_t cy, uint8_t color);
} SAscentGuidePainter;

typedef struct
{
	int16_t x0;										/* first column of the bar */
	int16_t x1;										/* column behind the bar */
	int16_t bottom;									/* lowest row of the bar */
	int16_t top;									/* highest row of the bar */
	int16_t targetRows;								/* target tick: rows */
	int16_t targetExt;								/* target tick: columns beyond the bar on both sides */
	int16_t zeroRows;								/* zero tick: rows */
	int16_t zeroExt;								/* zero tick: columns beyond the bar on both sides */
	int16_t arrow;									/* height of the arrow head shown if the bar exceeds its range */
} SAscentGuideBarLayout;

/* Bottom left field "Ascent rate": the bar is in the column of the ascent bar of the depth field, but thinner,
 * with a track, a long target tick and a zero tick. The number (font T105), the label and the unit line (font T24) are written by the caller. */
extern const SAscentGuideBarLayout ascentGuideFieldBar;
#define ASCENT_GUIDE_FIELD_WIDTH			(248)		/* the field is 248 columns wide and 138 rows high */
#define ASCENT_GUIDE_FIELD_HEIGHT			(138)
#define ASCENT_GUIDE_FIELD_TEXT_ROWS		(28)		/* height of a line of font T24 */
#define ASCENT_GUIDE_FIELD_HEADER_Y0		(109)		/* lower edge of the label line (top aligned), unflipped: 137 - 28 */
#define ASCENT_GUIDE_FIELD_UNIT_Y0			(81)		/* lower edge of the unit line beneath the label: 109 - 28 */
#define ASCENT_GUIDE_FIELD_HEADER_WIDTH		(220)		/* the label (font T24) must not be wider: the bar track starts at 229 */
#define ASCENT_GUIDE_FIELD_UNIT_WIDTH		(80)		/* the unit "m/min" or "ft/min" (font T24) must not be wider */
#define ASCENT_GUIDE_FIELD_NUMBER_ROWS		(80)		/* font T105 */
#define ASCENT_GUIDE_FIELD_ARROW_X			(190)		/* direction arrow (centre), left of the bar, right of the number */
#define ASCENT_GUIDE_FIELD_ARROW_Y0			(22)
#define ASCENT_GUIDE_FIELD_ARROW_HEIGHT		(36)
#define ASCENT_GUIDE_FIELD_ARROW_WIDTH		(30)
#define ASCENT_GUIDE_FIELD_NUMBER_ARROW_GAP	(4)			/* minimum distance between the number and the direction arrow */

void ascentGuide_drawBar(const SAscentGuide *guide, const SAscentGuideBarLayout *layout, const SAscentGuidePainter *painter, void *ctx);
void ascentGuide_drawArrow(const SAscentGuidePainter *painter, void *ctx, int16_t xCenter, int16_t y0, int16_t height, int16_t width, int8_t direction);

/* Firmware glue (data_central.c) ---------------------------------------------*/
void ascentGuide_update(void);
const SAscentGuide* ascentGuide_get(void);

#ifdef __cplusplus
}
#endif

#endif /* ASCENT_GUIDE_H */
