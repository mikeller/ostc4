///////////////////////////////////////////////////////////////////////////////
/// -*- coding: UTF-8 -*-
///
/// \file   Discovery/Src/tMenuCvOption.c
/// \brief  Main Template file for Menu Page System settings
/// \author heinrichs weikamp gmbh
/// \date   24-Apr-2025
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
#include "tMenu.h"
#include "tMenuCvOption.h"
#include "tMenuEditCvOption.h"
#include "tMenuCvOptionText.h"
#include "tHome.h"  // for enum CUSTOMVIEWS
#include "t3.h"
#include "t7.h"
#include "tMenuEditHardware.h"
#include "tMenuEdit.h"
#include "data_exchange_main.h"
/* Private function prototypes -----------------------------------------------*/

static openFunc_t openFctPointerTable[MAXLINES];		/* function pointer for refresh */
static refreshFunc_t refreshFctPointerTable[MAXLINES];		/* function pointer for refresh */
static uint8_t activeLines = 0;								/* number of active lines */
static uint8_t cvOptOffset = 0;								/* offset for the next view build request */

/* Exported functions --------------------------------------------------------*/

void openEdit_CvOption(uint8_t line)
{
    if(openFctPointerTable[line - 1] != NULL)
    {
    	openFctPointerTable[line  - 1]();
    }
}

void openEdit_Next(void)
{
	clearDisabledMenuLines();
	tMCvOption_BuildDynamicContentList();
}

refreshFunc_t* tMCvOption_GetTable()
{
	return refreshFctPointerTable;
}
uint8_t tMCvOption_GetTableItemCnt()
{
	return activeLines;
}

void tMCvOption_SetFnctTable(uint8_t cvOptId, uint8_t index)
{
	if(index < MAXLINES)
	{
		switch(cvOptId)
		{
			case CVOPT_Compass:	openFctPointerTable[index] = openEdit_Compass;
								refreshFctPointerTable[index] = tMCvOptText_refreshCompass;
				break;
			case CVOPT_CompassStyle: openFctPointerTable[index] = openEdit_CompassStyle;
									 refreshFctPointerTable[index] = tMCvOptText_refreshCompassStyle;
				break;
			case CVOPT_Timer: 	openFctPointerTable[index] = openEdit_Timer;
								refreshFctPointerTable[index] = tMCvOptText_refreshTimer;
				break;
			case CVOPT_AscentRate: 	openFctPointerTable[index] = openEdit_AscentRate;
								refreshFctPointerTable[index] = tMCvOptText_refreshAscentRate;
				break;
			case CVOPT_END: 	openFctPointerTable[index] = NULL;
								refreshFctPointerTable[index] = NULL;
				break;
			case CVOPT_AirBreak: 	openFctPointerTable[index] = openEdit_AirBreak;
								refreshFctPointerTable[index] = tMCvOptText_refreshAirBreak;
				break;
			case CVOPT_O2_Sensor: 	openFctPointerTable[index] = openEdit_SensorsO2;
									refreshFctPointerTable[index] = tMCvOptText_refreshO2;
				break;
			case CVOPT_CO2_Sensor: 	openFctPointerTable[index] = openEdit_SensorsCO2;
									refreshFctPointerTable[index] = tMCvOptText_refreshCO2;
				break;
			case CVOPT_HUD: 	openFctPointerTable[index] = openEdit_SensorsHUD;
								refreshFctPointerTable[index] = tMCvOptText_refreshHUD;
				break;
			case CVOPT_Cave: 	openFctPointerTable[index] = openEdit_Cave;
								refreshFctPointerTable[index] = tMCvOptText_refreshCave;
				break;
			case CVOPT_GNSS: 	openFctPointerTable[index] = openEdit_GNSS;
								refreshFctPointerTable[index] = tMCvOptText_refreshGNSS;
				break;
			case CVOPT_Pressure_Sensor: openFctPointerTable[index] = NULL;
										refreshFctPointerTable[index] = tMCvOptText_refreshPressure;
				break;
			case CVOPT_Tempstick: 	openFctPointerTable[index] = NULL;
									refreshFctPointerTable[index]  = tMCvOptText_refreshTempstick;
				break;
			case CVOPT_NEXT:		openFctPointerTable[index] = openEdit_Next;
									refreshFctPointerTable[index] = tMCvOptText_refreshNext;
				break;
			default:
				break;
		}
	}
}

uint32_t tMCvOption_refresh(uint8_t line, char *text, uint16_t *tab, char *subtext)
{
    uint8_t textPointer;
    refreshFunc_t* pRefreshTable;
    uint8_t index = 0;
    textPointer = 0;
    *tab = 450;
    *subtext = 0;

    pRefreshTable = tMCvOption_GetTable();

   	for(index = 1; index <= MAXLINES; index++)
   	{
   		if(pRefreshTable[index - 1] != 0)
   		{
			if((line == 0) || (index == line))
			{
				textPointer += pRefreshTable[index - 1](&text[textPointer]);
			}
   		}
   		nextline(text,&textPointer);
   	}
    text[textPointer] = 0;

    return StMOption;
}
void tMCvOption_checkLineStatus(void)
{
	uint8_t localLineMask = 0;
	uint8_t lineMask = getLineMask(StMOption);

	if(t7_customview_disabled(CVIEW_Timer))
    {
    	localLineMask |= 1 << 2;
    }

	if(lineMask != localLineMask)
	{
		updateMenu();
	}
}

uint8_t tMCvOption_BuildDynamicContentList()
{
	uint8_t cvOptIndex = cvOptOffset;
	uint8_t CvOptAvailable = 0;
	uint8_t index = 0;
	uint8_t SensorActive[SENSOR_END];
	uint8_t lastcvOpt = 0;
	uint8_t diluentId = 0;
	uint8_t o2Id = 0;
	uint8_t hasNextButton = 0;

	SSettings *settings = settingsGetPointer();
#ifdef ENABLE_SENTINEL_MODE
	SDiveState *pStateReal = stateRealGetPointerWrite();
#endif

	memset(SensorActive, 0, sizeof(SensorActive));
	activeLines = 0;

	DataEX_helper_Get_ID_Of_O2_Diluent(&o2Id, &diluentId);

    resetLineMask(StMOption);

	for (index = 0; index < EXT_INTERFACE_SENSOR_CNT; index++)
	{
		switch(settings->ext_sensor_map[index])
		{
			case SENSOR_ANALOG:	SensorActive[SENSOR_ANALOG] = 1;
				break;
			case SENSOR_SENTINEL:
			case SENSOR_DIGO2M:	SensorActive[SENSOR_DIGO2] = 1;
				break;
			case SENSOR_CO2:
			case SENSOR_SENTINEL_CO2: SensorActive[SENSOR_CO2] = 1;
				break;
#if defined ENABLE_GNSS_INTERNAL || defined ENABLE_GNSS_EXTERN
			case SENSOR_GNSS:	SensorActive[SENSOR_GNSS] = 1;
				break;
#endif
#ifdef ENABLE_HUD_SUPPORT
			case SENSOR_HUD:	SensorActive[SENSOR_HUD] = 1;
				break;
#endif
			default:
				break;
		}
#ifdef ENABLE_SENTINEL_MODE
		if(pStateReal->lifeData.extIf_sensor_map[index] == SENSOR_SENTINEL)
		{
			if(pStateReal->lifeData.extIf_sensor_data[index][0] & (SENTINEL_PRESSURE))
			{
				SensorActive[SENSOR_VIRTUAL_PRESSURE] = 1;
			}
			if(pStateReal->lifeData.extIf_sensor_data[index][0] & (SENTINEL_TEMPSTICK))
			{
				SensorActive[SENSOR_VIRTUAL_TEMPSTICK] = 1;
			}
		}
#endif
	}

	do
	{
		CvOptAvailable = 0;
		switch(cvOptIndex)
		{
			case CVOPT_Compass:	if((!t3_customview_disabled(CVIEW_T3_Compass, 0)) || (!t3_customview_disabled(CVIEW_T3_Navigation, 0)) || (!t7_customview_disabled(CVIEW_Compass)))
								{
									CvOptAvailable = 1;
								}
				break;
			case CVOPT_CompassStyle: if((!t3_customview_disabled(CVIEW_T3_Compass, 0)) || (!t3_customview_disabled(CVIEW_T3_Navigation, 0)) || (!t7_customview_disabled(CVIEW_Compass)))
								{

									CvOptAvailable = 1;
								}
				break;
			case CVOPT_Timer:  if(!t7_customview_disabled(CVIEW_Timer))
								{
									CvOptAvailable = 1;
								}
				break;
			case CVOPT_AscentRate:	CvOptAvailable = 1;		/* target rate of the ascent rate field, which is not a custom view */
				break;
			case CVOPT_AirBreak:	CvOptAvailable = 1;		/* settings of the air break hint, which is not a custom view */
				break;
			case CVOPT_O2_Sensor: if((SensorActive[SENSOR_ANALOG]) || (SensorActive[SENSOR_DIGO2]))
								{
									CvOptAvailable = 1;
								}
				break;
			case CVOPT_CO2_Sensor: 	if(SensorActive[SENSOR_CO2])
									{
										CvOptAvailable = 1;
									}
				break;
			case CVOPT_HUD:			if(SensorActive[SENSOR_HUD])
									{
										CvOptAvailable = 1;
									}
				break;
			case CVOPT_Pressure_Sensor: if((SensorActive[SENSOR_VIRTUAL_PRESSURE]) && ((o2Id != 0) || (diluentId != 0)))
										{
											CvOptAvailable = 1;
										}
				break;
			case CVOPT_Tempstick: 	if(SensorActive[SENSOR_VIRTUAL_TEMPSTICK])
									{
										CvOptAvailable = 1;
									}
				break;
#ifdef ENABLE_CAVEMODE
			case CVOPT_Cave:		if(!t7_customview_disabled(CVIEW_Cave))
									{
										CvOptAvailable = 1;
									}
				break;
#endif
#if defined ENABLE_GNSS_INTERNAL || defined ENABLE_GNSS_EXTERN
			case CVOPT_GNSS:		if(SensorActive[SENSOR_GNSS])
									{
										CvOptAvailable = 1;
									}
				break;
#endif
			default:
				break;
		}
		if((CvOptAvailable) && (activeLines < MAXLINES))
		{
			tMCvOption_SetFnctTable(cvOptIndex,activeLines);
			activeLines++;
			lastcvOpt = cvOptIndex;
		}
		cvOptIndex++;
	} while((cvOptIndex != CVOPT_END));

	if((activeLines >= MAXLINES) || (cvOptOffset != 0))		/* there are more views available than may be shown on one page => enable NEXT option */
	{
		if(activeLines < (MAXLINES - 1))
		{
			cvOptOffset = 0;
		}
		else
		{
			cvOptOffset = lastcvOpt;
		}
		tMCvOption_SetFnctTable(CVOPT_NEXT, MAXLINES-1);
		hasNextButton = 1;
	}

	for(index = activeLines; index < MAXLINES; index++)	/* delete pointers not in use */
	{
		if((index != MAXLINES - 1) || (hasNextButton == 0))
		{
			tMCvOption_SetFnctTable(CVOPT_END, index);
			disableLineOfMenu(StMOption, index + 1);
		}
	}
	return (hasNextButton != 0) ? MAXLINES : activeLines;		/* the NEXT button is in the last line: the cursor has to reach it, the lines between are disabled */
}

/* Private functions ---------------------------------------------------------*/
