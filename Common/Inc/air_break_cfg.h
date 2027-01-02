///////////////////////////////////////////////////////////////////////////////
/// -*- coding: UTF-8 -*-
///
/// \file   Common/Inc/air_break_cfg.h
/// \brief  Configuration of the air break regime
///
/// An air break is a short period on a low ppO2 during a long decompression on
/// a high ppO2, to slow down the accumulation of CNS. The regime starts when
/// the CNS has reached cnsTrigger_pct. It then alternates lowMinutes on a ppO2
/// close to lowTarget_cbar with highMinutes on the high gas or setpoint. The
/// regime is an informational aid: it is not part of the decompression
/// calculation and it is off by default.
///
/// Units: CNS in percent, ppO2 in cbar (0.01 bar), durations in minutes.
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

#ifndef AIR_BREAK_CFG_H
#define AIR_BREAK_CFG_H

#include <stdint.h>

#ifdef __cplusplus
 extern "C" {
#endif

#define AIR_BREAK_ENABLE_DEFAULT		(0u)	/* off */

#define AIR_BREAK_CNS_TRIGGER_DEFAULT	(80u)	/* [%] */
#define AIR_BREAK_CNS_TRIGGER_MIN		(20u)	/* lowered from 50 as a test aid */
#define AIR_BREAK_CNS_TRIGGER_MAX		(90u)

#define AIR_BREAK_HIGH_MIN_DEFAULT		(25u)	/* [min] period on the high ppO2 */
#define AIR_BREAK_HIGH_MIN_MIN			(10u)
#define AIR_BREAK_HIGH_MIN_MAX			(60u)

#define AIR_BREAK_LOW_MIN_DEFAULT		(5u)	/* [min] period on the low ppO2 */
#define AIR_BREAK_LOW_MIN_MIN			(3u)
#define AIR_BREAK_LOW_MIN_MAX			(15u)

#define AIR_BREAK_LOW_TARGET_DEFAULT	(50u)	/* [cbar] */
#define AIR_BREAK_LOW_TARGET_MIN		(21u)
#define AIR_BREAK_LOW_TARGET_MAX		(70u)

/* A ppO2 counts as "low" if it is <= lowTarget_cbar + AIR_BREAK_LOW_BAND_CBAR. */
#define AIR_BREAK_LOW_BAND_CBAR			(20u)

typedef struct
{
	uint8_t enable;					/* 0 = off (default), 1 = on */
	uint8_t cnsTrigger_pct;			/* CNS at which the regime starts [%] */
	uint8_t highMinutes;			/* duration of the period on the high ppO2 [min] */
	uint8_t lowMinutes;				/* duration of the period on the low ppO2 [min] */
	uint8_t lowTarget_cbar;			/* ppO2 of the break [cbar] */
} SAirBreakCfg;

#ifdef __cplusplus
}
#endif

#endif /* AIR_BREAK_CFG_H */
