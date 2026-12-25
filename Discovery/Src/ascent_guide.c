///////////////////////////////////////////////////////////////////////////////
/// -*- coding: UTF-8 -*-
///
/// \file   Discovery/Src/ascent_guide.c
/// \brief  Ascent rate guide: vertical speed estimate, target ascent rate,
///         colour classification and bar geometry. See ascent_guide.h.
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

/* Includes ------------------------------------------------------------------*/
#include <math.h>
#include <stdio.h>

#include "ascent_guide.h"

/* Private defines -----------------------------------------------------------*/
#define TICK_DIFF_BACKWARDS		(0x80000000u)	/* a uint32_t time difference above this value means "time went backwards" */
#define FEET_PER_METER			(3.2808f)		/* same factor as unit_depth_float() */
#define METER_PER_FEET			(0.3048f)

/* Private function prototypes -----------------------------------------------*/
static uint8_t ringIndex(const SAscentGuideEstimator *est, uint8_t age);
static bool rateValid(uint8_t rate_dm);
static int16_t roundToInt(float value);
static int16_t clipToBar(float value, int16_t bottomY, int16_t topY);

/* Vertical speed estimator --------------------------------------------------*/

void ascentGuide_estReset(SAscentGuideEstimator *est)
{
	est->next = 0;
	est->count = 0;
	est->lastTick_ms = 0;
}

/* age 0 = newest sample */
static uint8_t ringIndex(const SAscentGuideEstimator *est, uint8_t age)
{
	return (uint8_t)((est->next + ASCENT_GUIDE_RING_SIZE - 1u - age) % ASCENT_GUIDE_RING_SIZE);
}

void ascentGuide_estAddSample(SAscentGuideEstimator *est, uint32_t tick_ms, float depth_m)
{
	if(!isfinite(depth_m))
	{
		return;										/* invalid sample: ignore, the estimate turns stale */
	}

	if(est->count > 0)
	{
		uint32_t dt = tick_ms - est->lastTick_ms;	/* unsigned: correct over a wrap of the time base */

		if(dt == 0)
		{
			return;									/* repeated sample */
		}
		if(dt >= TICK_DIFF_BACKWARDS)
		{
			ascentGuide_estReset(est);				/* time base jumped backwards */
		}
		else if(dt < ASCENT_GUIDE_MIN_SPACING_MS)
		{
			return;									/* closer than the update rate of the sensor */
		}
		else if(dt > ASCENT_GUIDE_MAX_GAP_MS)
		{
			ascentGuide_estReset(est);				/* data was missing: history no longer reliable */
		}
		else
		{
			float change = depth_m - est->depth_m[ringIndex(est, 0)];

			if(fabsf(change) > ASCENT_GUIDE_MAX_PLAUSIBLE_MPS * (float)dt * 0.001f)
			{
				ascentGuide_estReset(est);			/* abrupt depth change: measurement error or reset of the sensor */
			}
		}
	}

	est->dtPrev_ms[est->next] = (est->count > 0) ? (uint16_t)(tick_ms - est->lastTick_ms) : 0u;		/* 150 ms to MAX_GAP_MS */
	est->depth_m[est->next] = depth_m;
	est->next = (uint8_t)((est->next + 1u) % ASCENT_GUIDE_RING_SIZE);
	if(est->count < ASCENT_GUIDE_RING_SIZE)
	{
		est->count++;
	}
	est->lastTick_ms = tick_ms;
}

/* Least squares slope of depth over time for the samples of the window.
 * Time is taken relative to the newest sample and the means are removed, so
 * float precision is sufficient (depth differences of millimetres). */
bool ascentGuide_estGetSpeed(const SAscentGuideEstimator *est, uint32_t now_ms, float *speed_m_per_min)
{
	uint8_t n = 0;
	uint8_t age;
	float sumT = 0.0f;
	float sumD = 0.0f;
	float meanT, meanD, sxx = 0.0f, sxy = 0.0f;
	uint32_t dt = 0;								/* time of the sample before the newest one */
	uint32_t span = 0;

	if(est->count < ASCENT_GUIDE_MIN_SAMPLES)
	{
		return false;
	}

	uint32_t sinceNewest = now_ms - est->lastTick_ms;
	if((sinceNewest < TICK_DIFF_BACKWARDS) && (sinceNewest > ASCENT_GUIDE_STALE_MS))
	{
		return false;								/* no recent data */
	}

	for(age = 0; age < est->count; age++)
	{
		uint8_t idx = ringIndex(est, age);

		if(age > 0)
		{
			dt += est->dtPrev_ms[ringIndex(est, (uint8_t)(age - 1u))];		/* time back from the newest sample */
		}
		if(dt > ASCENT_GUIDE_WINDOW_MS)
		{
			break;
		}
		sumT -= (float)dt * 0.001f;
		sumD += est->depth_m[idx];
		span = dt;
		n++;
	}

	if((n < ASCENT_GUIDE_MIN_SAMPLES) || (span < ASCENT_GUIDE_MIN_SPAN_MS))
	{
		return false;
	}

	meanT = sumT / (float)n;
	meanD = sumD / (float)n;
	dt = 0;
	for(age = 0; age < n; age++)
	{
		uint8_t idx = ringIndex(est, age);
		float t;

		if(age > 0)
		{
			dt += est->dtPrev_ms[ringIndex(est, (uint8_t)(age - 1u))];
		}
		t = -(float)dt * 0.001f - meanT;

		sxx += t * t;
		sxy += t * (est->depth_m[idx] - meanD);
	}

	if(sxx < 1e-3f)
	{
		return false;
	}

	*speed_m_per_min = -(sxy / sxx) * 60.0f;		/* depth increases downwards, ascent is positive */
	return true;
}

/* Target ascent rate --------------------------------------------------------*/

void ascentGuide_targetReset(SAscentGuideTargetSel *sel)
{
	sel->band = -1;
}

static bool rateValid(uint8_t rate_dm)
{
	return (rate_dm >= ASCENT_GUIDE_RATE_MIN_DM) && (rate_dm <= ASCENT_GUIDE_RATE_MAX_DM);
}

static bool depthValid(uint8_t depth_m)
{
	return (depth_m >= ASCENT_GUIDE_DEPTH_MIN_M) && (depth_m <= ASCENT_GUIDE_DEPTH_MAX_M);
}

/* true if the configuration has anything set: it is then expected to provide a target */
bool ascentGuide_cfgConfigured(const SAscentGuideCfg *cfg)
{
	return (cfg->baseRate_dm != 0) || ((cfg->enable & ASCENT_GUIDE_ENABLE_BANDS) != 0);
}

/* Lines of the configuration which prevent a target. 0: no problem found, or
 * nothing configured.
 *  - base line: without a base rate there is no target, as soon as a band is enabled
 *  - band line: enabled and the depth or the rate is not set or out of range,
 *    or another enabled band has the same depth */
uint8_t ascentGuide_cfgCheck(const SAscentGuideCfg *cfg)
{
	uint8_t issues = 0;
	uint8_t i, j;

	if(!ascentGuide_cfgConfigured(cfg))
	{
		return 0;
	}
	if(!rateValid(cfg->baseRate_dm))
	{
		issues |= ASCENT_GUIDE_ISSUE_BASE;
	}
	for(i = 0; i < ASCENT_GUIDE_BANDS; i++)
	{
		if(!(cfg->enable & (1u << i)))
		{
			continue;
		}
		if(!depthValid(cfg->depth_m[i]) || !rateValid(cfg->rate_dm[i]))
		{
			issues |= ASCENT_GUIDE_ISSUE_BAND(i);
		}
		for(j = (uint8_t)(i + 1u); j < ASCENT_GUIDE_BANDS; j++)
		{
			if((cfg->enable & (1u << j)) && (cfg->depth_m[j] == cfg->depth_m[i]))
			{
				issues |= ASCENT_GUIDE_ISSUE_BAND(i) | ASCENT_GUIDE_ISSUE_BAND(j);
			}
		}
	}
	return issues;
}

/* true if the configuration provides a target */
bool ascentGuide_cfgValid(const SAscentGuideCfg *cfg)
{
	return rateValid(cfg->baseRate_dm) && (ascentGuide_cfgCheck(cfg) == 0);
}

/* Resets values of a stored configuration which can not be used to "not set"
 * (0) and unused enable bits. A configuration which is incomplete or has
 * equal depths is kept, the menu shows it and it provides no target.
 * Returns the number of corrected items. */
uint8_t ascentGuide_sanitizeCfg(SAscentGuideCfg *cfg)
{
	uint8_t corrections = 0;
	uint8_t i;

	if(cfg->enable & ~ASCENT_GUIDE_ENABLE_BANDS)
	{
		cfg->enable &= (uint8_t)ASCENT_GUIDE_ENABLE_BANDS;
		corrections++;
	}
	if((cfg->baseRate_dm != 0) && !rateValid(cfg->baseRate_dm))
	{
		cfg->baseRate_dm = 0;
		corrections++;
	}
	for(i = 0; i < ASCENT_GUIDE_BANDS; i++)
	{
		if((cfg->rate_dm[i] != 0) && !rateValid(cfg->rate_dm[i]))
		{
			cfg->rate_dm[i] = 0;
			corrections++;
		}
		if((cfg->depth_m[i] != 0) && !depthValid(cfg->depth_m[i]))
		{
			cfg->depth_m[i] = 0;
			corrections++;
		}
	}
	return corrections;
}

/* The enabled bands sorted by depth, shallowest first. Returns the number of bands. */
static uint8_t sortedBands(const SAscentGuideCfg *cfg, uint8_t *depth_m, uint8_t *rate_dm)
{
	uint8_t n = 0;
	uint8_t i, j;

	for(i = 0; i < ASCENT_GUIDE_BANDS; i++)
	{
		if(cfg->enable & (1u << i))
		{
			j = n++;
			while((j > 0) && (depth_m[j - 1u] > cfg->depth_m[i]))
			{
				depth_m[j] = depth_m[j - 1u];
				rate_dm[j] = rate_dm[j - 1u];
				j--;
			}
			depth_m[j] = cfg->depth_m[i];
			rate_dm[j] = cfg->rate_dm[i];
		}
	}
	return n;
}

/* Band n (0 = shallowest) applies from the depth of the band n - 1 (exclusive) up to its own depth (inclusive).
 * The base rate is the last band, deeper than all bands. */
bool ascentGuide_selectTarget(const SAscentGuideCfg *cfg, SAscentGuideTargetSel *sel, bool depthKnown, float depth_m, float *target_m_per_min)
{
	uint8_t depths[ASCENT_GUIDE_BANDS];
	uint8_t rates[ASCENT_GUIDE_BANDS];
	int8_t n;

	if(!ascentGuide_cfgValid(cfg))
	{
		sel->band = -1;
		return false;
	}

	n = (int8_t)sortedBands(cfg, depths, rates);
	if(n == 0)
	{
		sel->band = -1;
		*target_m_per_min = (float)cfg->baseRate_dm * 0.1f;
		return true;
	}
	if(sel->band > n)
	{
		sel->band = -1;								/* configuration changed */
	}

	if(depthKnown)
	{
		if(sel->band < 0)
		{
			sel->band = 0;
			while((sel->band < n) && (depth_m > (float)depths[sel->band]))
			{
				sel->band++;
			}
		}
		else
		{
			/* move to a shallower band only after the depth was passed by the hysteresis, same for a deeper band */
			while((sel->band > 0) && (depth_m <= (float)depths[sel->band - 1] - ASCENT_GUIDE_DEPTH_HYST_M))
			{
				sel->band--;
			}
			while((sel->band < n) && (depth_m > (float)depths[sel->band] + ASCENT_GUIDE_DEPTH_HYST_M))
			{
				sel->band++;
			}
		}
	}

	if(sel->band < 0)
	{
		return false;								/* depth never available: no target */
	}
	*target_m_per_min = (float)((sel->band < n) ? rates[sel->band] : cfg->baseRate_dm) * 0.1f;
	return true;
}

/* Colour classification -----------------------------------------------------*/

float ascentGuide_tolerance(float target_m_per_min)
{
	float tol = target_m_per_min * ASCENT_GUIDE_TOL_REL;

	return (tol > ASCENT_GUIDE_TOL_ABS) ? tol : ASCENT_GUIDE_TOL_ABS;
}

/* true if the diver is held back by a decompression stop or ceiling, by a running
 * safety stop countdown (safetyStopHold), or if this is not known: a slow ascent is
 * then no deviation. Read only use of the deco information. */
bool ascentGuide_ascentConstrained(bool decoKnown, float depth_m, float ceiling_m, float stopDepth_m, bool safetyStopHold)
{
	if(safetyStopHold)
	{
		return true;								/* the diver holds the safety stop: not a deviation, also without a deco obligation */
	}
	if(!decoKnown)
	{
		return true;
	}
	if((stopDepth_m > 0.0f) && (depth_m <= stopDepth_m + ASCENT_GUIDE_CONSTRAINT_MARGIN_M))
	{
		return true;
	}
	return (ceiling_m > 0.0f) && (depth_m <= ceiling_m + ASCENT_GUIDE_CONSTRAINT_MARGIN_M);
}

/* range of the speed, with hysteresis at the limits of the previous range.
 * A stationary depth and a descent are no ascent, so they never are a deviation. */
static uint8_t zoneOfSpeed(uint8_t previous, float speed, float target)
{
	float tol = ascentGuide_tolerance(target);
	float hyst = tol * ASCENT_GUIDE_TOL_HYST;
	float upper = target + tol;
	float lower = target - tol;
	float slowMin = target * ASCENT_GUIDE_SLOW_MIN_FRAC;

	if(lower < target * 0.5f)
	{
		lower = target * 0.5f;
	}
	if(slowMin < ASCENT_GUIDE_SLOW_MIN_ABS)
	{
		slowMin = ASCENT_GUIDE_SLOW_MIN_ABS;
	}
	if(slowMin > lower * 0.5f)
	{
		slowMin = lower * 0.5f;						/* very low targets */
	}

	if(speed <= 0.0f)
	{
		return ASCENT_GUIDE_ZONE_NONE;
	}
	if((previous == ASCENT_GUIDE_ZONE_ABOVE) && (speed > upper - hyst))
	{
		return ASCENT_GUIDE_ZONE_ABOVE;
	}
	if((previous == ASCENT_GUIDE_ZONE_ON) && (speed >= lower - hyst) && (speed <= upper + hyst))
	{
		return ASCENT_GUIDE_ZONE_ON;
	}
	if(speed > upper)
	{
		return ASCENT_GUIDE_ZONE_ABOVE;
	}
	if(speed >= lower)
	{
		return ASCENT_GUIDE_ZONE_ON;
	}
	if((speed >= slowMin) || ((previous == ASCENT_GUIDE_ZONE_BELOW) && (speed >= slowMin * 0.8f)))
	{
		return ASCENT_GUIDE_ZONE_BELOW;
	}
	return ASCENT_GUIDE_ZONE_NONE;
}

/* Colour class of the speed relative to the target.
 *  - the existing excessive ascent warning has the highest priority and is not delayed
 *  - on target is shown at once
 *  - too fast is shown after FAST_PERSIST, too slow after SLOW_PERSIST in the range. Until then the normal colour is shown.
 *  - too slow is never shown while the ascent is constrained by a stop, a ceiling or a running safety stop (slowSuppressed)
 *  - neither too slow nor too fast is shown for GRACE after a change of the target (the time in the range starts
 *    after that), because the diver and the estimate need time to follow. The bar still shows the deviation.
 *  - without a valid speed or target, at a stationary depth and in a descent the colour is normal
 * A target rate does not imply that an ascent is permitted. */
uint8_t ascentGuide_classify(SAscentGuideClassState *state, bool speedValid, float speed_m_per_min, bool targetValid, float target_m_per_min,
		bool warning, bool slowSuppressed, uint32_t now_ms)
{
	uint8_t zone = ASCENT_GUIDE_ZONE_NONE;
	uint8_t cls = ASCENT_GUIDE_CLASS_NEUTRAL;
	bool inGrace;
	bool targetUsable = targetValid && (target_m_per_min > 0.0f);

	if(!targetUsable)
	{
		state->targetKnown = false;
	}
	else if(!state->targetKnown || (target_m_per_min != state->lastTarget))
	{
		state->targetKnown = true;
		state->lastTarget = target_m_per_min;
		state->graceActive = true;
		state->graceUntil_ms = now_ms + ASCENT_GUIDE_GRACE_MS;
	}
	inGrace = state->graceActive && (((int32_t)(now_ms - state->graceUntil_ms)) < 0);

	if(speedValid && targetUsable)
	{
		zone = zoneOfSpeed(state->zone, speed_m_per_min, target_m_per_min);
	}
	if(zone != state->zone)
	{
		state->zone = zone;
		state->zoneSince_ms = now_ms;
	}
	if(((zone == ASCENT_GUIDE_ZONE_BELOW) && (slowSuppressed || inGrace)) || ((zone == ASCENT_GUIDE_ZONE_ABOVE) && inGrace))
	{
		state->zoneSince_ms = now_ms;				/* the time in the range starts when this ends */
	}

	switch(zone)
	{
		case ASCENT_GUIDE_ZONE_ON:
			cls = ASCENT_GUIDE_CLASS_ON_TARGET;
			break;
		case ASCENT_GUIDE_ZONE_ABOVE:
			if(!inGrace && ((now_ms - state->zoneSince_ms) >= ASCENT_GUIDE_FAST_PERSIST_MS))
			{
				cls = ASCENT_GUIDE_CLASS_TOO_FAST;
			}
			break;
		case ASCENT_GUIDE_ZONE_BELOW:
			if(!slowSuppressed && !inGrace && ((now_ms - state->zoneSince_ms) >= ASCENT_GUIDE_SLOW_PERSIST_MS))
			{
				cls = ASCENT_GUIDE_CLASS_TOO_SLOW;
			}
			break;
		default:
			break;
	}

	if(warning)
	{
		cls = ASCENT_GUIDE_CLASS_WARNING;
	}
	state->cls = cls;
	return cls;
}

/* Bar geometry --------------------------------------------------------------*/

static int16_t roundToInt(float value)
{
	return (int16_t)((value >= 0.0f) ? (value + 0.5f) : (value - 0.5f));
}

static int16_t clipToBar(float value, int16_t bottomY, int16_t topY)
{
	if(value >= (float)topY)
	{
		return topY;
	}
	if(value <= (float)bottomY)
	{
		return bottomY;
	}
	return roundToInt(value);
}

void ascentGuide_barLayout(int16_t bottomY, int16_t topY, bool speedValid, float speed_m_per_min, bool targetValid, float target_m_per_min, SAscentGuideBar *bar)
{
	float height = (float)(topY - bottomY);
	float reference = targetValid ? target_m_per_min : ASCENT_GUIDE_BAR_DEFAULT_REF;
	float pixelPerMpm;									/* pixel per m/min */
	float fill;

	bar->zeroY = (int16_t)(topY - roundToInt(height * ASCENT_GUIDE_BAR_ZERO_FRAC));
	bar->targetY = (int16_t)(topY - roundToInt(height * ASCENT_GUIDE_BAR_TARGET_FRAC));
	bar->saturation = 0;

	if(reference < 0.1f)
	{
		reference = 0.1f;
	}
	pixelPerMpm = (float)(bar->targetY - bar->zeroY) / reference;

	if(targetValid)
	{
		float tol = ascentGuide_tolerance(target_m_per_min) * pixelPerMpm;

		bar->tolLowY = clipToBar((float)bar->targetY - tol, bottomY, topY);
		bar->tolHighY = clipToBar((float)bar->targetY + tol, bottomY, topY);
	}
	else
	{
		bar->tolLowY = bar->targetY;
		bar->tolHighY = bar->targetY;
	}

	if(!speedValid)
	{
		bar->fillEndY = bar->zeroY;
		return;
	}

	fill = (float)bar->zeroY + speed_m_per_min * pixelPerMpm;
	if(fill > (float)topY)
	{
		bar->saturation = 1;
	}
	else if(fill < (float)bottomY)
	{
		bar->saturation = -1;
	}
	bar->fillEndY = clipToBar(fill, bottomY, topY);
}

/* Drawing of the bar -------------------------------------------------------*/

const SAscentGuideBarLayout ascentGuideFieldBar =
{
	.x0 = 231,
	.x1 = 239,
	.bottom = 14,
	.top = 124,
	.targetRows = 3,
	.targetExt = 8,
	.zeroRows = 2,
	.zeroExt = 4,
	.arrow = 8
};

void ascentGuide_drawArrow(const SAscentGuidePainter *painter, void *ctx, int16_t xCenter, int16_t y0, int16_t height, int16_t width, int8_t direction)
{
	int16_t apexY = (direction > 0) ? (int16_t)(y0 + height) : y0;
	int16_t baseY = (direction > 0) ? y0 : (int16_t)(y0 + height);

	painter->fillTriangle(ctx, (int16_t)(xCenter - width / 2), baseY, (int16_t)(xCenter + width / 2), baseY, xCenter, apexY, ASCENT_GUIDE_COLOR_FILL);
}

void ascentGuide_drawBar(const SAscentGuide *guide, const SAscentGuideBarLayout *layout, const SAscentGuidePainter *painter, void *ctx)
{
	const int16_t x0 = layout->x0;
	const int16_t x1 = layout->x1;
	const int16_t bottom = layout->bottom;
	const int16_t top = layout->top;
	SAscentGuideBar bar;

	ascentGuide_barLayout(bottom, top, guide->speedValid, guide->speed_m_per_min, guide->targetValid, guide->target_m_per_min, &bar);

	/* track and tolerance band */
	painter->fillRect(ctx, (int16_t)(x0 - 2), bottom, (int16_t)(x0 - 1), (int16_t)(top + 1), ASCENT_GUIDE_COLOR_TRACK);
	painter->fillRect(ctx, (int16_t)(x1 + 1), bottom, (int16_t)(x1 + 2), (int16_t)(top + 1), ASCENT_GUIDE_COLOR_TRACK);
	if(guide->targetValid)
	{
		painter->fillRect(ctx, x0, bar.tolLowY, x1, (int16_t)(bar.tolHighY + 1), ASCENT_GUIDE_COLOR_TOLERANCE);
	}

	/* bar: the rows of the zero tick stay free, a stationary depth gives an empty bar */
	if(bar.fillEndY > bar.zeroY)
	{
		painter->fillRect(ctx, x0, (int16_t)(bar.zeroY + 1), x1, (int16_t)(bar.fillEndY + 1), ASCENT_GUIDE_COLOR_FILL);
	}
	else if(bar.fillEndY <= bar.zeroY - layout->zeroRows)
	{
		painter->fillRect(ctx, x0, bar.fillEndY, x1, (int16_t)(bar.zeroY - layout->zeroRows + 1), ASCENT_GUIDE_COLOR_FILL);
	}

	/* arrow head at the end of the bar if the speed is beyond the range of the bar */
	if((bar.saturation > 0) && (layout->arrow > 0))
	{
		ascentGuide_drawArrow(painter, ctx, (int16_t)((x0 + x1) / 2), (int16_t)(top + 1), layout->arrow, (int16_t)(x1 - x0), 1);
	}
	else if((bar.saturation < 0) && (layout->arrow > 0))
	{
		ascentGuide_drawArrow(painter, ctx, (int16_t)((x0 + x1) / 2), (int16_t)(bottom - layout->arrow - 1), layout->arrow, (int16_t)(x1 - x0), -1);
	}

	/* zero tick and target tick. The target tick is cut out of the bar where the bar covers it. */
	painter->fillRect(ctx, (int16_t)(x0 - layout->zeroExt), (int16_t)(bar.zeroY - layout->zeroRows + 1),
			(int16_t)(x1 + layout->zeroExt), (int16_t)(bar.zeroY + 1), ASCENT_GUIDE_COLOR_TICK);
	if(guide->targetValid)
	{
		int16_t tickY0 = (int16_t)(bar.targetY - layout->targetRows / 2);
		int16_t tickY1 = (int16_t)(tickY0 + layout->targetRows);
		bool covered = guide->speedValid && (bar.fillEndY >= tickY1);		/* a bar ending in the tick stays visible */

		painter->fillRect(ctx, (int16_t)(x0 - layout->targetExt), tickY0, x0, tickY1, ASCENT_GUIDE_COLOR_TICK);
		painter->fillRect(ctx, x1, tickY0, (int16_t)(x1 + layout->targetExt), tickY1, ASCENT_GUIDE_COLOR_TICK);
		painter->fillRect(ctx, x0, tickY0, x1, tickY1, covered ? ASCENT_GUIDE_COLOR_CUT : ASCENT_GUIDE_COLOR_TICK);
	}
}

/* Unit conversion and formatting --------------------------------------------*/

static uint32_t roundToUint(float value)
{
	return (value > 0.0f) ? (uint32_t)(value + 0.5f) : 0u;
}

/* rate in 0.1 m/min -> 0.1 m/min or 0.1 ft/min */
uint16_t ascentGuide_rateToDisplay_dm(uint8_t rate_dm, bool nonMetric)
{
	return nonMetric ? (uint16_t)roundToUint((float)rate_dm * FEET_PER_METER) : (uint16_t)rate_dm;
}

/* 0 stays 0 (not set), everything else is limited to the valid range */
uint8_t ascentGuide_rateFromDisplay_dm(uint16_t display_dm, bool nonMetric)
{
	uint32_t rate_dm = nonMetric ? roundToUint((float)display_dm * METER_PER_FEET) : display_dm;

	if(display_dm == 0)							/* the input, not the converted value: 0.1 ft/min is converted to 0 but is set */
	{
		return 0;
	}
	if(rate_dm < ASCENT_GUIDE_RATE_MIN_DM)
	{
		rate_dm = ASCENT_GUIDE_RATE_MIN_DM;
	}
	if(rate_dm > ASCENT_GUIDE_RATE_MAX_DM)
	{
		rate_dm = ASCENT_GUIDE_RATE_MAX_DM;
	}
	return (uint8_t)rate_dm;
}

uint16_t ascentGuide_depthToDisplay(uint8_t depth_m, bool nonMetric)
{
	return nonMetric ? (uint16_t)roundToUint((float)depth_m * FEET_PER_METER) : (uint16_t)depth_m;
}

/* 0 stays 0 (not set), everything else is limited to the valid range */
uint8_t ascentGuide_depthFromDisplay(uint16_t display, bool nonMetric)
{
	uint32_t depth_m = nonMetric ? roundToUint((float)display * METER_PER_FEET) : display;

	if(display == 0)							/* the input, not the converted value: 1 ft is converted to 0 m but is set */
	{
		return 0;
	}
	if(depth_m < ASCENT_GUIDE_DEPTH_MIN_M)
	{
		depth_m = ASCENT_GUIDE_DEPTH_MIN_M;
	}
	if(depth_m > ASCENT_GUIDE_DEPTH_MAX_M)
	{
		depth_m = ASCENT_GUIDE_DEPTH_MAX_M;
	}
	return (uint8_t)depth_m;
}

/* The speed as shown on the display: one decimal below 10, none above, with a
 * leading minus sign for a descent. The return value is the direction (+1
 * ascent, -1 descent, 0 if the shown value is 0.0), so a speed which rounds
 * to 0.0 is shown without a sign and never as "-0.0". */
int8_t ascentGuide_formatSpeed(char *text, uint8_t size, float speedDisplay_per_min)
{
	float magnitude = fabsf(speedDisplay_per_min);
	uint32_t tenths;
	int8_t direction;
	uint8_t pos = 0;

	if(magnitude > 999.0f)
	{
		magnitude = 999.0f;
	}
	tenths = roundToUint(magnitude * 10.0f);

	if(tenths == 0u)
	{
		direction = 0;
	}
	else
	{
		direction = (speedDisplay_per_min > 0.0f) ? 1 : -1;
	}
	if(direction < 0)
	{
		text[pos++] = '-';
	}
	if(tenths >= 100u)
	{
		snprintf(&text[pos], (uint8_t)(size - pos), "%u", (unsigned)roundToUint(magnitude));	/* from the value: not rounded twice */
	}
	else
	{
		snprintf(&text[pos], (uint8_t)(size - pos), "%u.%u", (unsigned)(tenths / 10u), (unsigned)(tenths % 10u));
	}
	return direction;
}

/* Width of a speed text in font T105 as the gfx engine writes it: digits 52 pixel, the decimal point
 * (font T54) 20, the minus sign 36, and 2 pixel between the characters. */
uint16_t ascentGuide_speedTextWidth(const char *text)
{
	uint16_t width = 0;

	for(; *text; text++)
	{
		width = (uint16_t)(width + ((*text == '.') ? 20u : ((*text == '-') ? 36u : 52u)));
		if(text[1])
		{
			width = (uint16_t)(width + 2u);
		}
	}
	return width;
}

/* The direction arrow is drawn left of the bar, right of the number. It is left out if the number (a descent of
 * 100 or more, with its sign) would reach it: the sign shows the direction then. */
bool ascentGuide_arrowFits(const char *speedText)
{
	return (ascentGuide_speedTextWidth(speedText) + ASCENT_GUIDE_FIELD_NUMBER_ARROW_GAP) <= (ASCENT_GUIDE_FIELD_ARROW_X - ASCENT_GUIDE_FIELD_ARROW_WIDTH / 2);
}

/* Controller ----------------------------------------------------------------*/

void ascentGuide_reset(SAscentGuide *guide)
{
	ascentGuide_estReset(&guide->est);
	ascentGuide_targetReset(&guide->sel);
	guide->classState.cls = ASCENT_GUIDE_CLASS_NEUTRAL;
	guide->classState.zone = ASCENT_GUIDE_ZONE_NONE;
	guide->classState.zoneSince_ms = 0;
	guide->classState.targetKnown = false;
	guide->classState.lastTarget = 0.0f;
	guide->classState.graceActive = false;
	guide->classState.graceUntil_ms = 0;
	guide->speedValid = false;
	guide->speed_m_per_min = 0.0f;
	guide->targetValid = false;
	guide->target_m_per_min = 0.0f;
	guide->cls = ASCENT_GUIDE_CLASS_NEUTRAL;
}

void ascentGuide_addSample(SAscentGuide *guide, uint32_t tick_ms, float depth_m)
{
	ascentGuide_estAddSample(&guide->est, tick_ms, depth_m);
}

void ascentGuide_evaluate(SAscentGuide *guide, const SAscentGuideCfg *cfg, uint32_t now_ms, bool depthKnown, float depth_m, bool warning, bool slowSuppressed)
{
	float speed = 0.0f;
	float target = 0.0f;

	guide->speedValid = ascentGuide_estGetSpeed(&guide->est, now_ms, &speed);
	guide->speed_m_per_min = guide->speedValid ? speed : 0.0f;

	guide->targetValid = ascentGuide_selectTarget(cfg, &guide->sel, depthKnown, depth_m, &target);
	guide->target_m_per_min = guide->targetValid ? target : 0.0f;

	guide->cls = ascentGuide_classify(&guide->classState, guide->speedValid, guide->speed_m_per_min, guide->targetValid, guide->target_m_per_min,
			warning, slowSuppressed, now_ms);
}
