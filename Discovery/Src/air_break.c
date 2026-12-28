///////////////////////////////////////////////////////////////////////////////
/// -*- coding: UTF-8 -*-
///
/// \file   Discovery/Src/air_break.c
/// \brief  Air break regime: state machine, timers and choice of the break
///         candidate. See air_break.h.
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
#include "air_break.h"

/* Private defines -----------------------------------------------------------*/
#define SECONDS_PER_MINUTE		(60u)

/* Private function prototypes -----------------------------------------------*/
static uint8_t clampField(uint8_t *field, uint8_t min, uint8_t max);
static uint32_t lowTotal_s(const SAirBreakCfg *cfg);
static uint32_t highTotal_s(const SAirBreakCfg *cfg);
static uint32_t remaining_s(uint32_t total_s, uint32_t acc_s);

/* Configuration ---------------------------------------------------------------*/

void airBreak_cfgDefaults(SAirBreakCfg *cfg)
{
	cfg->enable = AIR_BREAK_ENABLE_DEFAULT;
	cfg->cnsTrigger_pct = AIR_BREAK_CNS_TRIGGER_DEFAULT;
	cfg->highMinutes = AIR_BREAK_HIGH_MIN_DEFAULT;
	cfg->lowMinutes = AIR_BREAK_LOW_MIN_DEFAULT;
	cfg->lowTarget_cbar = AIR_BREAK_LOW_TARGET_DEFAULT;
}

static uint8_t clampField(uint8_t *field, uint8_t min, uint8_t max)
{
	if(*field < min)
	{
		*field = min;
		return 1;
	}
	if(*field > max)
	{
		*field = max;
		return 1;
	}
	return 0;
}

uint8_t airBreak_cfgSanitize(SAirBreakCfg *cfg)
{
	uint8_t corrections = 0;

	if(cfg->enable > 1u)
	{
		cfg->enable = AIR_BREAK_ENABLE_DEFAULT;
		corrections++;
	}
	corrections += clampField(&cfg->cnsTrigger_pct, AIR_BREAK_CNS_TRIGGER_MIN, AIR_BREAK_CNS_TRIGGER_MAX);
	corrections += clampField(&cfg->highMinutes, AIR_BREAK_HIGH_MIN_MIN, AIR_BREAK_HIGH_MIN_MAX);
	corrections += clampField(&cfg->lowMinutes, AIR_BREAK_LOW_MIN_MIN, AIR_BREAK_LOW_MIN_MAX);
	corrections += clampField(&cfg->lowTarget_cbar, AIR_BREAK_LOW_TARGET_MIN, AIR_BREAK_LOW_TARGET_MAX);
	return corrections;
}

uint8_t airBreak_cfgStepValue(uint8_t value, uint8_t min, uint8_t max, bool up)
{
	(void)clampField(&value, min, max);
	if(up)
	{
		return (value >= max) ? min : (uint8_t)(value + 1u);
	}
	return (value <= min) ? max : (uint8_t)(value - 1u);
}

/* Choice of the break candidate -------------------------------------------------*/

int8_t airBreak_selectLow(const uint8_t ppO2_cbar[], const bool valid[], uint8_t n, uint8_t lowTarget_cbar, uint8_t ppO2Min_cbar)
{
	int8_t best = AIR_BREAK_NO_CANDIDATE;
	int16_t bestDist = 0;
	uint8_t i;

	for(i = 0; (i < n) && (i <= (uint8_t)INT8_MAX); i++)
	{
		int16_t dist;

		if(!valid[i] || (ppO2_cbar[i] < ppO2Min_cbar) || ((int16_t)ppO2_cbar[i] > ((int16_t)lowTarget_cbar + (int16_t)AIR_BREAK_LOW_BAND_CBAR)))
		{
			continue;
		}
		dist = (int16_t)ppO2_cbar[i] - (int16_t)lowTarget_cbar;
		if(dist < 0)
		{
			dist = (int16_t)-dist;
		}
		/* iterating upwards, so an equal candidate never replaces the one with the lower index */
		if((best == AIR_BREAK_NO_CANDIDATE) || (dist < bestDist) || ((dist == bestDist) && (ppO2_cbar[i] < ppO2_cbar[best])))
		{
			best = (int8_t)i;
			bestDist = dist;
		}
	}
	return best;
}

/* ppO2 at the current depth and the back-to-high target ----------------------------*/

uint8_t airBreak_lowLimit_cbar(const SAirBreakCfg *cfg)
{
	return (uint8_t)((uint16_t)cfg->lowTarget_cbar + (uint16_t)AIR_BREAK_LOW_BAND_CBAR);
}

static uint8_t roundToCbar(float value_cbar)
{
	if(!(value_cbar > 0.0f))						/* also catches NaN */
	{
		return 0;
	}
	if(value_cbar >= 254.5f)
	{
		return 255;
	}
	return (uint8_t)(value_cbar + 0.5f);
}

uint8_t airBreak_ocPpO2_cbar(uint8_t o2_percent, float pDry_bar)
{
	return roundToCbar((float)o2_percent * pDry_bar);
}

uint8_t airBreak_loopPpO2_cbar(uint8_t setpoint_cbar, uint8_t diluentO2_percent, float pAmb_bar, float pDry_bar)
{
	uint8_t ppO2 = airBreak_ocPpO2_cbar(diluentO2_percent, pDry_bar);
	uint8_t ambient = roundToCbar(pAmb_bar * 100.0f);

	if(setpoint_cbar > ppO2)
	{
		ppO2 = setpoint_cbar;
	}
	if(ppO2 > ambient)
	{
		ppO2 = ambient;
	}
	return ppO2;
}

static bool isHighValid(int8_t id, const uint8_t ppO2_cbar[], const bool valid[], uint8_t n, uint8_t lowLimit_cbar)
{
	return (id >= 0) && ((uint8_t)id < n) && valid[id] && (ppO2_cbar[id] > lowLimit_cbar);
}

int8_t airBreak_backTargetOc(int8_t rememberedId, int8_t betterId, const uint8_t ppO2_cbar[], const bool valid[], uint8_t n,
		uint8_t ppO2MaxDeco_cbar, uint8_t lowLimit_cbar)
{
	if(isHighValid(rememberedId, ppO2_cbar, valid, n, lowLimit_cbar) && (ppO2_cbar[rememberedId] <= ppO2MaxDeco_cbar))
	{
		return rememberedId;
	}
	if(isHighValid(betterId, ppO2_cbar, valid, n, lowLimit_cbar))
	{
		return betterId;
	}
	return AIR_BREAK_NO_CANDIDATE;
}

uint8_t airBreak_backTargetCcr(uint8_t remembered_cbar, uint8_t deco_cbar, uint8_t high_cbar, uint8_t lowLimit_cbar)
{
	if(remembered_cbar > lowLimit_cbar)
	{
		return remembered_cbar;
	}
	if(deco_cbar > lowLimit_cbar)
	{
		return deco_cbar;
	}
	if(high_cbar > lowLimit_cbar)
	{
		return high_cbar;
	}
	return 0;
}

/* State machine -------------------------------------------------------------------*/

void airBreak_reset(SAirBreak *ab)
{
	ab->state = AB_IDLE;
	ab->timeValid = false;
	ab->lowNow = false;
	ab->lowAvailable = false;
	ab->lastNow_s = 0;
	ab->lowAcc_s = 0;
	ab->highAcc_s = 0;
}

static uint32_t lowTotal_s(const SAirBreakCfg *cfg)
{
	return (uint32_t)cfg->lowMinutes * SECONDS_PER_MINUTE;
}

static uint32_t highTotal_s(const SAirBreakCfg *cfg)
{
	return (uint32_t)cfg->highMinutes * SECONDS_PER_MINUTE;
}

static uint32_t remaining_s(uint32_t total_s, uint32_t acc_s)
{
	return (acc_s < total_s) ? (total_s - acc_s) : 0u;
}

void airBreak_update(SAirBreak *ab, const SAirBreakCfg *cfg, const SAirBreakInput *in)
{
	uint32_t dt_s = 0;
	bool low;

	/* time step: the first call and a step backwards count as 0 s */
	if(ab->timeValid && (in->now_s > ab->lastNow_s))
	{
		dt_s = in->now_s - ab->lastNow_s;
	}
	ab->lastNow_s = in->now_s;
	ab->timeValid = true;

	low = ((uint16_t)in->currentPpO2_cbar <= ((uint16_t)cfg->lowTarget_cbar + (uint16_t)AIR_BREAK_LOW_BAND_CBAR));
	ab->lowNow = low;
	ab->lowAvailable = in->lowAvailable;

	if((cfg->enable == 0u) || !in->inDive || !in->decoObligation)
	{
		ab->state = AB_IDLE;
		ab->lowAcc_s = 0;
		ab->highAcc_s = 0;
		return;
	}

	if((ab->state == AB_IDLE) && (in->cns_pct >= (float)cfg->cnsTrigger_pct))
	{
		/* latched: the regime starts with the low period */
		ab->state = AB_BREAK_DUE;
		ab->lowAcc_s = 0;
		ab->highAcc_s = 0;
	}

	switch(ab->state)
	{
		case AB_BREAK_DUE:
			if(low)
			{
				ab->state = AB_ON_BREAK;
			}
			break;

		case AB_ON_BREAK:
			if(!low)
			{
				ab->state = AB_BREAK_DUE;		/* the time already accumulated is kept */
			}
			else
			{
				ab->lowAcc_s += dt_s;
				if(ab->lowAcc_s >= lowTotal_s(cfg))
				{
					ab->state = AB_BACK_DUE;
				}
			}
			break;

		case AB_BACK_DUE:
			if(!low)
			{
				ab->state = AB_HIGH;
				ab->lowAcc_s = 0;
				ab->highAcc_s = 0;
			}
			break;

		case AB_HIGH:
			if(low)
			{
				/* the diver took a break on his own: continuous time on a low ppO2 */
				ab->lowAcc_s += dt_s;
				if(ab->lowAcc_s >= lowTotal_s(cfg))
				{
					ab->lowAcc_s = 0;
					ab->highAcc_s = 0;
				}
			}
			else
			{
				ab->lowAcc_s = 0;
				ab->highAcc_s += dt_s;
				if(ab->highAcc_s >= highTotal_s(cfg))
				{
					ab->state = AB_BREAK_DUE;
					ab->lowAcc_s = 0;
					ab->highAcc_s = 0;
				}
			}
			break;

		case AB_IDLE:
		default:
			break;
	}
}

/* Queries ------------------------------------------------------------------------------*/

airBreakHint_t airBreak_hint(const SAirBreak *ab)
{
	if((ab->state == AB_BREAK_DUE) && ab->lowAvailable)
	{
		return AIR_BREAK_HINT_BREAK;
	}
	if(ab->state == AB_BACK_DUE)
	{
		return AIR_BREAK_HINT_BACK;
	}
	return AIR_BREAK_HINT_NONE;
}

bool airBreak_suppressHighHints(const SAirBreak *ab)
{
	return (ab->state == AB_ON_BREAK) || ((ab->state == AB_BREAK_DUE) && ab->lowNow);
}

bool airBreak_noCandidate(const SAirBreak *ab)
{
	return (ab->state == AB_BREAK_DUE) && !ab->lowAvailable;
}

uint32_t airBreak_remainingLow_s(const SAirBreak *ab, const SAirBreakCfg *cfg)
{
	if((ab->state == AB_BREAK_DUE) || (ab->state == AB_ON_BREAK))
	{
		return remaining_s(lowTotal_s(cfg), ab->lowAcc_s);
	}
	return 0;
}

uint32_t airBreak_remainingHigh_s(const SAirBreak *ab, const SAirBreakCfg *cfg)
{
	if(ab->state == AB_HIGH)
	{
		return remaining_s(highTotal_s(cfg), ab->highAcc_s);
	}
	return 0;
}

airBreakLabel_t airBreak_labelKind(airBreakHint_t hint, bool onBreak)
{
	if(hint == AIR_BREAK_HINT_BREAK)
	{
		return AB_LABEL_BREAK;
	}
	if(hint == AIR_BREAK_HINT_BACK)
	{
		return AB_LABEL_END;
	}
	return onBreak ? AB_LABEL_RUN : AB_LABEL_NONE;
}

bool airBreak_labelBlinks(airBreakLabel_t kind)
{
	return (kind == AB_LABEL_BREAK) || (kind == AB_LABEL_END);
}

airBreakField_t airBreak_fieldContent(bool cnsHigh, bool cnsPhase, airBreakLabel_t kind)
{
	if(cnsHigh && cnsPhase)
	{
		return AB_FIELD_CNS_HIGH;
	}
	return (kind != AB_LABEL_NONE) ? AB_FIELD_AIR_BREAK : AB_FIELD_ALGORITHM;
}

uint8_t airBreak_formatMinSec(char *out, uint8_t size, uint32_t seconds)
{
	uint32_t minutes;
	uint8_t n = 0;
	char tmp[8];
	uint8_t t = 0;

	if(size == 0)
	{
		return 0;
	}
	if(seconds > (99u * 60u + 59u))
	{
		seconds = 99u * 60u + 59u;
	}
	minutes = seconds / 60u;
	seconds %= 60u;

	if(minutes >= 10u)
	{
		tmp[t++] = (char)('0' + (minutes / 10u));
	}
	tmp[t++] = (char)('0' + (minutes % 10u));
	tmp[t++] = ':';
	tmp[t++] = (char)('0' + (seconds / 10u));
	tmp[t++] = (char)('0' + (seconds % 10u));

	while((n < t) && (n < (uint8_t)(size - 1)))
	{
		out[n] = tmp[n];
		n++;
	}
	out[n] = 0;
	return n;
}
