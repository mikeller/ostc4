///////////////////////////////////////////////////////////////////////////////
/// -*- coding: UTF-8 -*-
///
/// \file   Discovery/Src/tMenuCvOptionText.c
/// \brief  File providing functions for generation of text lines
/// \author heinrichs weikamp gmbh
/// \date   03-Feb-2026
///
/// \details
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

/* Includes ------------------------------------------------------------------*/
#include "tMenuCvOptionText.h"
#include "tMenuEditCvOption.h"
#include "tMenu.h"
#include "tHome.h"  // for enum CUSTOMVIEWS and init_t7_compass()
#include "t3.h"
#include "t7.h"
#include "data_exchange_main.h"
#include "ascent_guide.h"
#include "air_break.h"
#include "unit.h"

/* Private function prototypes -----------------------------------------------*/

/* Exported functions --------------------------------------------------------*/





uint8_t tMCvOptText_refreshCompass(char* pText)
{
	uint8_t textPointer = 0;
    pText[textPointer++] = TXT_2BYTE;
    pText[textPointer++] = TXT2BYTE_Compass;
    pText[textPointer++] = '\t';

    if(settingsGetPointer()->compassBearing != 0)
    {
        textPointer += snprintf(&pText[textPointer], 20, "(%03u`)", settingsGetPointer()->compassBearing % 360);
    }
    pText[textPointer] = 0;
    return strlen(pText);
}

uint8_t tMCvOptText_refreshCompassStyle(char* pText)
{
	uint8_t textPointer = 0;
    pText[textPointer++] = TXT_2BYTE;
    pText[textPointer++] = TXT2BYTE_CompassStyle;
    pText[textPointer] = 0;
    return strlen(pText);
}

uint8_t tMCvOptText_refreshTimer(char* pText)
{
	SSettings *settings = settingsGetPointer();
	snprintf(pText, 21, "%c%c\t%u:%02u \016\016[m:ss]\017", TXT_2BYTE, TXT2BYTE_Timer, settings->timerDurationS / 60, settings->timerDurationS % 60);
	return strlen(pText);
}

uint8_t tMCvOptText_refreshAscentRate(char* pText)
{
	const SAscentGuideCfg *cfg = &settingsGetPointer()->ascentGuide;
	uint8_t textPointer;
	uint8_t bands = 0;
	uint8_t band;

	textPointer = snprintf(pText, 30, "%c%c\t", TXT_3BYTE, TXT3BYTE_AscentRate);
	if(cfg->baseRate_dm != 0)
	{
		uint16_t rate = ascentGuide_rateToDisplay_dm(cfg->baseRate_dm, settingsGetPointer()->nonMetricalSystem != 0);

		textPointer += snprintf(&pText[textPointer], 30 - textPointer, "%u.%u \016\016%c%c/min\017", rate / 10, rate % 10, unit_depth_char1(), unit_depth_char2());
	}
	for(band = 0; band < ASCENT_GUIDE_BANDS; band++)
	{
		bands += (cfg->enable >> band) & 1u;
	}
	if(bands != 0)
	{
		textPointer += snprintf(&pText[textPointer], 30 - textPointer, " +%u", bands);
	}
	if(ascentGuide_cfgCheck(cfg) != 0)
	{
		snprintf(&pText[textPointer], 30 - textPointer, " !");
	}
	return strlen(pText);
}

/* The state is shown in front of the label, the summary behind it only if the hint is on:
 * CNS trigger [%], time on the high ppO2 / break time [min], ppO2 of the break [bar]. */
uint8_t tMCvOptText_refreshAirBreak(char* pText)
{
	const SAirBreakCfg *cfg = &settingsGetPointer()->airBreak;
	uint8_t textPointer;

	textPointer = snprintf(pText, 40, "%c %c%c\t", (cfg->enable != 0) ? '\005' : '\006', TXT_3BYTE, TXT3BYTE_AirBreaks);
	if(cfg->enable != 0)
	{
		snprintf(&pText[textPointer], 40 - textPointer, "%u\016\016%%\017 %u'/%u' %u.%02u"
				, cfg->cnsTrigger_pct
				, cfg->highMinutes
				, cfg->lowMinutes
				, cfg->lowTarget_cbar / 100u
				, cfg->lowTarget_cbar % 100u);
	}
	return strlen(pText);
}

uint8_t tMCvOptText_refreshO2(char* pText)
{
	char sensorStatusColor[3];
	uint8_t textPointer = 0;
	SSettings *pSettings = settingsGetPointer();


	pText[textPointer++] = TXT_2BYTE;
	pText[textPointer++] = TXT2BYTE_Sensor;

	textPointer += snprintf(&pText[textPointer],20,"O2 %c%c",TXT_2BYTE,TXT2BYTE_Sensor);

	if((stateUsed->lifeData.ppO2Sensor_bar[0] != 0) || (stateUsed->lifeData.ppO2Sensor_bar[1] != 0) || (stateUsed->lifeData.ppO2Sensor_bar[2] != 0))
	{
		pText[textPointer++] = '\t';
		sensorStatusColor[0] = '\020';
		sensorStatusColor[1] = '\020';
		sensorStatusColor[2] = '\020';

		/* Warning */
		if(stateUsed->warnings.sensorOutOfBounds) sensorStatusColor[0] = '\024';
		if(stateUsed->warnings.sensorOutOfBounds) sensorStatusColor[1] = '\024';
		if(stateUsed->warnings.sensorOutOfBounds) sensorStatusColor[2] = '\024';
		/* Grey out */
		if(stateUsed->diveSettings.ppo2sensors_deactivated & 1) sensorStatusColor[0] = '\031';
		if(stateUsed->diveSettings.ppo2sensors_deactivated & 2) sensorStatusColor[1] = '\031';
		if(stateUsed->diveSettings.ppo2sensors_deactivated & 4) sensorStatusColor[2] = '\031';

		if((pSettings->ext_sensor_map[0] == SENSOR_ANALOG) || (pSettings->ext_sensor_map[0] == SENSOR_DIGO2M) || (pSettings->ext_sensor_map[0] == SENSOR_SENTINELM))
		{
			textPointer += snprintf(&pText[textPointer],20,"%c%01.1f \020\033",sensorStatusColor[0], stateUsed->lifeData.ppO2Sensor_bar[0]);
		}
		if((pSettings->ext_sensor_map[1] == SENSOR_ANALOG) || (pSettings->ext_sensor_map[1] == SENSOR_DIGO2M) || (pSettings->ext_sensor_map[1] == SENSOR_SENTINELM))
		{
			textPointer += snprintf(&pText[textPointer],20,"%c%01.1f \020\033",sensorStatusColor[1], stateUsed->lifeData.ppO2Sensor_bar[1]);
		}
		if((pSettings->ext_sensor_map[2] == SENSOR_ANALOG) || (pSettings->ext_sensor_map[2] == SENSOR_DIGO2M) || (pSettings->ext_sensor_map[2] == SENSOR_SENTINELM))
		{
			textPointer += snprintf(&pText[textPointer],20,"%c%01.1f",sensorStatusColor[2], stateUsed->lifeData.ppO2Sensor_bar[2]);
		}
	}
	pText[textPointer++] = '\020';
	pText[textPointer] = 0;
	return strlen(pText);
}

uint8_t tMCvOptText_refreshCO2(char* pText)
{
	char sensorStatusColor;
	uint8_t textPointer = 0;
	SSettings *pSettings = settingsGetPointer();


	pText[textPointer++] = TXT_2BYTE;
	pText[textPointer++] = TXT2BYTE_Sensor;

	textPointer += snprintf(&pText[textPointer],20,"CO2 %c%c",TXT_2BYTE,TXT2BYTE_Sensor);


	pText[textPointer++] = '\t';
	sensorStatusColor = '\020';

	/* Warning */
	if(stateUsed->warnings.co2High) sensorStatusColor = '\024';
	/* Grey out */
	if(pSettings->co2_sensor_active == 0) sensorStatusColor = '\031';

	textPointer += snprintf(&pText[textPointer],20,"%c%ld \020\033",sensorStatusColor, stateUsed->lifeData.CO2_data.CO2_ppm);

	pText[textPointer++] = '\020';
	pText[textPointer] = 0;
	return strlen(pText);
}

uint8_t tMCvOptText_refreshHUD(char* pText)
{
	uint8_t textPointer = 0;
	textPointer += snprintf(&pText[textPointer],20,"HUD");
	pText[textPointer] = 0;
	return strlen(pText);
}

uint8_t tMCvOptText_refreshPressure(char* pText)
{
	static uint8_t o2Id = 0;
	static uint8_t diluentId = 0;
	uint8_t textPointer = 0;

	if((o2Id == 0) && (diluentId == 0))
	{
		DataEX_helper_Get_ID_Of_O2_Diluent(&o2Id, &diluentId);
	}
	textPointer += snprintf(&pText[textPointer],20,"%c%c\t", TXT_2BYTE, TXT2BYTE_Pressure);
	if(o2Id != 0)
	{
		textPointer += snprintf(&pText[textPointer],20,"%d\016\016O2\017\033", stateUsed->lifeData.bottle_bar[o2Id]);
	}
	if(diluentId != 0)
	{
		textPointer += snprintf(&pText[textPointer],20,"%d\016\016%c\017", stateUsed->lifeData.bottle_bar[diluentId],TXT_Diluent_Gas_Edit);
	}

	pText[textPointer] = 0;
	return strlen(pText);
}

uint8_t tMCvOptText_refreshCave(char* pText)
{
	SSettings *pSettings = settingsGetPointer();
	uint8_t textPointer = 0;

	textPointer += snprintf(&pText[textPointer],20,"%c%c\033", TXT_2BYTE, TXT2BYTE_CaveMode);
	if((pSettings->caveModeAutoStart) && (pSettings->caveModeSwapMode))
	{
		textPointer += snprintf(&pText[textPointer],20," \016\16%c%c\033%c%c\17", TXT_2BYTE, TXT2BYTE_AutoStart, TXT_2BYTE, TXT2BYTE_SwapMode);
	}
	else
	{
		if(pSettings->caveModeAutoStart)
		{
			textPointer += snprintf(&pText[textPointer],20,"\002%c%c", TXT_2BYTE, TXT2BYTE_AutoStart);
		}
		if(pSettings->caveModeSwapMode)
		{
			textPointer += snprintf(&pText[textPointer],20,"\002%c%c", TXT_2BYTE, TXT2BYTE_SwapMode);
		}
	}
	pText[textPointer] = 0;
	return strlen(pText);
}


uint8_t tMCvOptText_refreshTempstick(char* pText)
{
	uint8_t index = 0;
	uint32_t average = 0;
	uint8_t textPointer = 0;

	for(index = 0; index < EXT_INTERFACE_TEMPSTICK_MAX; index++)
	{
		average += stateUsed->lifeData.tempstick[index];
	}
	average /= EXT_INTERFACE_TEMPSTICK_MAX;
	textPointer += snprintf(&pText[textPointer],20,"Tempstick\t");

	for(index = 0; index < EXT_INTERFACE_TEMPSTICK_MAX; index++)
	{
		if((stateUsed->lifeData.tempstick[index] - average) > 50)
		{
			pText[textPointer++] = '-';
		}
		else
		{
			pText[textPointer++] = '_';
		}
	}
	pText[textPointer] = 0;
	return strlen(pText);
}

uint8_t tMCvOptText_refreshGNSS(char* pText)
{
	uint8_t textPointer = 0;
	textPointer += snprintf(&pText[textPointer],20,"GNSS");
	pText[textPointer] = 0;
	return strlen(pText);
}

uint8_t tMCvOptText_refreshNext(char* pText)
{
	uint8_t textPointer = 0;
	textPointer += snprintf(&pText[textPointer],20,"%c%c", TXT_2BYTE, TXT2BYTE_ButtonNext);
	pText[textPointer] = 0;
	return strlen(pText);
}


/* Private functions ---------------------------------------------------------*/
