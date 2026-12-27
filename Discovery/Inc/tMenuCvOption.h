///////////////////////////////////////////////////////////////////////////////
/// -*- coding: UTF-8 -*-
///
/// \file   Discovery/Inc/tMenuCvOption.h
/// \brief  Header file of Menu Lines for System settings
/// \author heinrichs weikamp gmbh
/// \date   24-April-2025
///
/// $Id$
///////////////////////////////////////////////////////////////////////////////
/// \par Copyright (c) 2014-2025 Heinrichs Weikamp gmbh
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

/* Define to prevent recursive inclusion -------------------------------------*/
#ifndef TMENU_CVOPTION_H
#define TMENU_CVOPTION_H

/* Includes ------------------------------------------------------------------*/
#include "stm32f4xx_hal.h"
#include "gfx_engine.h"

/** @addtogroup Template
	* @{
	*/
/* Exported variables --------------------------------------------------------*/

enum CVOPTIONS						/* the order defines the priority as well */
{
		CVOPT_O2_Sensor = 0,
		CVOPT_CO2_Sensor,
		CVOPT_Pressure_Sensor,
		CVOPT_Tempstick,
		CVOPT_GNSS,
		CVOPT_Compass,
		CVOPT_CompassStyle,
		CVOPT_HUD,
		CVOPT_Cave,
		CVOPT_Timer,
		CVOPT_AscentRate,
		CVOPT_AirBreak,
		CVOPT_END,
		CVOPT_NEXT					/* not a view but the next button */
};

typedef uint8_t (*refreshFunc_t)(char *);



/* Exported functions --------------------------------------------------------*/

void openEdit_CvOption(uint8_t line);
uint32_t tMCvOption_refresh(uint8_t line, char *text, uint16_t *tab, char *subtext);
void tMCvOption_checkLineStatus(void);
uint8_t tMCvOption_BuildDynamicContentList();
refreshFunc_t* tMCvOption_GetTable();
uint8_t tMCvOption_GetTableItemCnt();



#endif /* TMENU_CVOPTION_H */
