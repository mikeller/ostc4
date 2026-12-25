///////////////////////////////////////////////////////////////////////////////
/// -*- coding: UTF-8 -*-
///
/// \file   Common/Inc/ascent_guide_cfg.h
/// \brief  Target ascent rate configuration of the ascent rate guide
///
/// The ascent rate guide is an informational display aid. The configuration
/// defined here is independent of the maximum ascent rate warning and of the
/// ascent rates used by the decompression calculation.
///
/// Units and sign convention of the guide: depth in metres, vertical speed in
/// m/min with ascent positive (same as SLifeData.ascent_rate_meter_per_min).
/// Target rates are stored in 0.1 m/min.
///
/// The target rate is baseRate_dm, the rate at the bottom, which applies at all
/// depths unless a band applies. Up to three optional bands replace it close to
/// the surface: an enabled band applies from its depth upwards ("<= depth"),
/// and if several bands apply the one with the smallest depth wins. The bands
/// may be entered in any order, but their depths must differ.
///
/// A value of 0 means "not set". Without a base rate there is no target.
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

#ifndef ASCENT_GUIDE_CFG_H
#define ASCENT_GUIDE_CFG_H

#include <stdint.h>

#ifdef __cplusplus
 extern "C" {
#endif

#define ASCENT_GUIDE_BANDS				(3u)	/* number of optional depth bands */

#define ASCENT_GUIDE_ENABLE_BANDS		(0x07u)	/* bits of the bands in enable */

#define ASCENT_GUIDE_RATE_MIN_DM		(5u)	/* 0.5 m/min */
#define ASCENT_GUIDE_RATE_MAX_DM		(200u)	/* 20.0 m/min */
#define ASCENT_GUIDE_DEPTH_MIN_M		(1u)
#define ASCENT_GUIDE_DEPTH_MAX_M		(250u)

typedef struct
{
	uint8_t baseRate_dm;								/* target rate [0.1 m/min], 0 = not set = no target */
	uint8_t enable;									/* bit n set: band n is enabled */
	uint8_t depth_m[ASCENT_GUIDE_BANDS];				/* depth from which band n applies [m], 0 = not set */
	uint8_t rate_dm[ASCENT_GUIDE_BANDS];				/* target rate of band n [0.1 m/min], 0 = not set */
} SAscentGuideCfg;

#ifdef __cplusplus
}
#endif

#endif /* ASCENT_GUIDE_CFG_H */
