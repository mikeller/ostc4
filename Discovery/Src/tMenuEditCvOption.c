///////////////////////////////////////////////////////////////////////////////
/// -*- coding: UTF-8 -*-
///
/// \file   Discovery/Src/tMenuEditCvOption.c
/// \brief  Menu for configuration depended items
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
#include "tMenuEditCvOption.h"
#include "tMenuCvOptionText.h"
#include "tMenuEditHardware.h"
#include "tMenuEdit.h"

#include "gfx_fonts.h"
#include "ostc.h"
#include "tMenuEdit.h"
#include "tHome.h"

#include "cv_heartbeat.h"
#include "logbook_miniLive.h"
#include "ascent_guide.h"
#include "air_break.h"
#include "unit.h"



/* Private function prototypes -----------------------------------------------*/

/* openEdit_CompassStyle is non-static (declared in tMenuEditCvOption.h) so the
   dive-mode Xtra menu can open the Compass Style page during a dive. */

/* Announced function prototypes -----------------------------------------------*/
uint8_t OnAction_Compass		(uint32_t editId, uint8_t blockNumber, uint8_t digitNumber, uint8_t digitContent, uint8_t action);
static uint8_t OnAction_CompassDeclination(uint32_t editId, uint8_t blockNumber, uint8_t digitNumber, uint8_t digitContent, uint8_t action);
uint8_t OnAction_Bearing		(uint32_t editId, uint8_t blockNumber, uint8_t digitNumber, uint8_t digitContent, uint8_t action);
uint8_t OnAction_BearingClear	(uint32_t editId, uint8_t blockNumber, uint8_t digitNumber, uint8_t digitContent, uint8_t action);
uint8_t OnAction_InertiaLevel	(uint32_t editId, uint8_t blockNumber, uint8_t digitNumber, uint8_t digitContent, uint8_t action);
static uint8_t OnAction_Timer(uint32_t editId, uint8_t blockNumber, uint8_t digitNumber, uint8_t digitContent, uint8_t action);
static uint8_t OnAction_CaveAutoStart(uint32_t editId, uint8_t blockNumber, uint8_t digitNumber, uint8_t digitContent, uint8_t action);
static uint8_t OnAction_CaveSwapMode(uint32_t editId, uint8_t blockNumber, uint8_t digitNumber, uint8_t digitContent, uint8_t action);
static uint8_t OnAction_CompassScaleVariant(uint32_t editId, uint8_t blockNumber, uint8_t digitNumber, uint8_t digitContent, uint8_t action);
static uint8_t OnAction_CompassSecondaryLabels(uint32_t editId, uint8_t blockNumber, uint8_t digitNumber, uint8_t digitContent, uint8_t action);
static uint8_t OnAction_CompassCourseTolerance(uint32_t editId, uint8_t blockNumber, uint8_t digitNumber, uint8_t digitContent, uint8_t action);
static uint8_t OnAction_CompassMinorTicks(uint32_t editId, uint8_t blockNumber, uint8_t digitNumber, uint8_t digitContent, uint8_t action);
static uint8_t OnAction_CompassMountTilt(uint32_t editId, uint8_t blockNumber, uint8_t digitNumber, uint8_t digitContent, uint8_t action);
static uint8_t OnAction_ManualCoor(uint32_t editId, uint8_t blockNumber, uint8_t digitNumber, uint8_t digitContent, uint8_t action);
static uint8_t OnAction_SetTargetCurrent(uint32_t editId, uint8_t blockNumber, uint8_t digitNumber, uint8_t digitContent, uint8_t action);
static uint8_t OnAction_SetTargetMemory(uint32_t editId, uint8_t blockNumber, uint8_t digitNumber, uint8_t digitContent, uint8_t action);
static uint8_t OnAction_SetTargetLog(uint32_t editId, uint8_t blockNumber, uint8_t digitNumber, uint8_t digitContent, uint8_t action);
static uint8_t OnAction_ResetTarget(uint32_t editId, uint8_t blockNumber, uint8_t digitNumber, uint8_t digitContent, uint8_t action);
static uint8_t OnAction_SaveTarget(uint32_t editId, uint8_t blockNumber, uint8_t digitNumber, uint8_t digitContent, uint8_t action);


/* Exported functions --------------------------------------------------------*/



/* Private functions ---------------------------------------------------------*/

static uint8_t OnAction_CompassDeclination(uint32_t editId, uint8_t blockNumber, uint8_t digitNumber, uint8_t digitContent, uint8_t action)
{
    SSettings *settings = settingsGetPointer();
    uint8_t digitContentNew;
    switch (action) {
    case ACTION_BUTTON_ENTER:

        return digitContent;
    case ACTION_BUTTON_ENTER_FINAL:
        {
            int32_t compassDeclinationDeg;
            evaluateNewString(editId, (uint32_t *)&compassDeclinationDeg, NULL, NULL, NULL);

            if (compassDeclinationDeg > 99) {
                compassDeclinationDeg = 99;
            } else if (compassDeclinationDeg < -99) {
                compassDeclinationDeg = -99;
            }

            settings->compassDeclinationDeg = compassDeclinationDeg;

            tMenuEdit_newInput(editId, ((input_u)compassDeclinationDeg).uint32, 0, 0, 0);
        }

        break;
    case ACTION_BUTTON_NEXT:
        if (digitNumber == 0) {
            digitContentNew = togglePlusMinus(digitContent);
        } else {
            digitContentNew = digitContent + 1;
            if (digitContentNew > '9') {
                digitContentNew = '0';
            }
        }

        return digitContentNew;
    case ACTION_BUTTON_BACK:
        if (digitNumber == 0) {
            digitContentNew = togglePlusMinus(digitContent);
        } else {
            digitContentNew = digitContent - 1;
            if (digitContentNew < '0') {
                digitContentNew = '9';
            }
        }

        return digitContentNew;
    }

    return UNSPECIFIC_RETURN;
}


static void showCompassDeclination(SSettings *settings, bool isRefresh)
{
    char text[16];
    snprintf(text, 16, "%c%c:", TXT_2BYTE, TXT2BYTE_CompassDeclination);
    write_label_var(30, 800, ME_Y_LINE6, &FontT48, text);
    if (isRefresh) {
        tMenuEdit_refresh_field(StMOption_Compass_Declination);
    } else {
        write_field_sdigit(StMOption_Compass_Declination, 500, 800, ME_Y_LINE6, &FontT48, "\034###`", settings->compassDeclinationDeg, 0, 0, 0);
    }
}


void refresh_CompassEdit(void)
{
    SSettings *settings = settingsGetPointer();

    uint16_t heading;
    char text[32];
    uint8_t textIndex = 0;

    text[0] = '\001';
    text[1] = TXT_2BYTE;
    text[2] = TXT2BYTE_Compass;
    text[3] = 0;
    write_topline(text);

    if(settings->compassInertia)
    {
    	heading = (uint16_t)compass_getCompensated();
    }
    else
    {
    	heading = (uint16_t)stateUsed->lifeData.compass_heading;
    }
    snprintf(text,32,"\001%03i`",heading);
    write_label_var(   0, 800, ME_Y_LINE1, &FontT54, text);

    tMenuEdit_refresh_field(StMOption_Compass_SetCourse);
    tMenuEdit_refresh_field(StMOption_Compass_Calibrate);
    tMenuEdit_refresh_field(StMOption_Compass_ResetCourse);
    text[textIndex++] = TXT_2BYTE;
    text[textIndex++] = TXT2BYTE_CompassInertia;
    text[textIndex++] = ':';
    text[textIndex++] = ' ';
    text[textIndex++] = '0' + settings->compassInertia;

    write_label_var(30, 800, ME_Y_LINE5,  &FontT48, text);

    showCompassDeclination(settings, true);

    write_buttonTextline(TXT2BYTE_ButtonBack,TXT2BYTE_ButtonEnter,TXT2BYTE_ButtonNext);
}


void openEdit_Compass(void)
{
    SSettings *settings = settingsGetPointer();

    char text[10];
    uint8_t textIndex = 0;


    set_globalState(StMOption_Compass);
    resetMenuEdit(CLUT_MenuPageHardware);

    text[textIndex++] = '\001';
    text[textIndex++] = TXT_2BYTE;
    text[textIndex++] = TXT2BYTE_Compass;
    text[textIndex++] = 0;
    write_topline(text);

    text[0] = TXT_2BYTE;
    text[2] = 0;

    text[1] = TXT2BYTE_SetBearing;
    write_field_button(StMOption_Compass_SetCourse,	 30, 800, ME_Y_LINE2,  &FontT48, text);

    text[1] = TXT2BYTE_ResetBearing;
    write_field_button(StMOption_Compass_ResetCourse, 30, 800, ME_Y_LINE3,  &FontT48, text);

    text[1] = TXT2BYTE_CompassCalib;
    write_field_button(StMOption_Compass_Calibrate,	 30, 800, ME_Y_LINE4,  &FontT48, text);

    text[1] = TXT2BYTE_CompassInertia;
    textIndex = 2;
    text[textIndex++] = ':';
    text[textIndex++] = ' ';
    text[textIndex++] = '0' + settings->compassInertia;
    text[textIndex++] = 0;

    write_field_button(StMOption_Compass_Inertia, 30, 800, ME_Y_LINE5,  &FontT48, text);

    showCompassDeclination(settings, false);

    setEvent(StMOption_Compass_SetCourse,		(uint32_t)OnAction_Bearing);
    setEvent(StMOption_Compass_ResetCourse,	(uint32_t)OnAction_BearingClear);
    setEvent(StMOption_Compass_Calibrate,		(uint32_t)OnAction_Compass);
    setEvent(StMOption_Compass_Inertia,	(uint32_t)OnAction_InertiaLevel);
    setEvent(StMOption_Compass_Declination, (uint32_t)OnAction_CompassDeclination);

    tMenuEdit_select(StMOption_Compass_SetCourse);

    write_buttonTextline(TXT2BYTE_ButtonBack,TXT2BYTE_ButtonEnter,TXT2BYTE_ButtonNext);
}


uint8_t OnAction_Compass (uint32_t editId, uint8_t blockNumber, uint8_t digitNumber, uint8_t digitContent, uint8_t action)
{
    calibrateCompass();
    return EXIT_TO_INFO_COMPASS;
}


uint8_t OnAction_Bearing	(uint32_t editId, uint8_t blockNumber, uint8_t digitNumber, uint8_t digitContent, uint8_t action)
{
    if((int16_t)stateUsed->lifeData.compass_heading != -1)
	{
		settingsGetPointer()->compassBearing = (int16_t)stateUsed->lifeData.compass_heading;
	}
	else
	{
		settingsGetPointer()->compassBearing = 0;
	}

    if(settingsGetPointer()->compassBearing == 0)
        settingsGetPointer()->compassBearing = 360;
    return UPDATE_AND_EXIT_TO_MENU;
}


uint8_t OnAction_BearingClear	(uint32_t editId, uint8_t blockNumber, uint8_t digitNumber, uint8_t digitContent, uint8_t action)
{
    settingsGetPointer()->compassBearing = 0;
    return UPDATE_AND_EXIT_TO_MENU;
}


uint8_t OnAction_InertiaLevel	(uint32_t editId, uint8_t blockNumber, uint8_t digitNumber, uint8_t digitContent, uint8_t action)
{
	uint8_t newLevel = 0;

	newLevel = settingsGetPointer()->compassInertia + 1;
	if(newLevel > MAX_COMPASS_COMP)
	{
		newLevel = 0;
	}
	settingsGetPointer()->compassInertia = newLevel;
    return UPDATE_DIVESETTINGS;
}

void openEdit_Timer(void)
{
    SSettings *settings = settingsGetPointer();

    char text[32];
    snprintf(text, 32, "\001%c%c", TXT_2BYTE, TXT2BYTE_Timer);
    write_topline(text);

    set_globalState(StMOption_Timer);
    resetMenuEdit(CLUT_MenuPageCvOption);

    uint16_t yPos = ME_Y_LINE_BASE + get_globalState_Menu_Line() * ME_Y_LINE_STEP;
    snprintf(text, 32, "%c%c", TXT_2BYTE, TXT2BYTE_Timer);
    write_label_var(30, 299, yPos, &FontT48, text);
    write_field_udigit(StMOption_Timer_Value, 300, 392, yPos, &FontT48, "#:##", settings->timerDurationS / 60, settings->timerDurationS % 60, 0, 0);
    write_label_var(393, 800, yPos, &FontT48, "\016\016 [m:ss]\017");

    write_buttonTextline(TXT2BYTE_ButtonMinus, TXT2BYTE_ButtonEnter, TXT2BYTE_ButtonPlus);

    setEvent(StMOption_Timer_Value, (uint32_t)OnAction_Timer);
    startEdit();
}

/* Ascent rate page: target rate of the ascent rate guide.
 *
 * L1    target rate at the bottom: the rate at all depths, unless a line below applies.
 *       Without a rate there is no target.
 * L2-L4 optional lines: [] <= depth rate. An enabled line replaces the target rate
 *       at this depth and shallower. If several enabled lines apply, the one with
 *       the smallest depth is used. The lines may be in any order, the depths have
 *       to differ. Checking a line continues with its depth and rate.
 *
 * Depths and rates are shown in the unit system of the device and stored in
 * metres and 0.1 m/min. A value of 0 means "not set". A "!" at the end of a
 * line marks a line which prevents a target. */

#define AR_MENU_LABEL_X			(30)
#define AR_MENU_CHECK_X1		(95)		/* checkbox 30 .. 95 */
#define AR_MENU_COMPARE_X		(100)
#define AR_MENU_DEPTH_X			(160)		/* depth field of the band lines */
#define AR_MENU_DEPTH_UNIT_X	(240)
#define AR_MENU_RATE_X			(333)		/* rate field of all lines, matches the depth template */
#define AR_MENU_RATE_UNIT_X		(440)
#define AR_MENU_ISSUE_X			(740)
#define AR_MENU_DEPTH_TEMPLATE	"###       ##.#"	/* 7 blanks of 14 pixel between the digits of the depth and the rate */

static const uint32_t ascentRateBandEnableId[ASCENT_GUIDE_BANDS] = {StMOption_AscentRate_Band1Enable, StMOption_AscentRate_Band2Enable, StMOption_AscentRate_Band3Enable};
static const uint32_t ascentRateBandId[ASCENT_GUIDE_BANDS] = {StMOption_AscentRate_Band1, StMOption_AscentRate_Band2, StMOption_AscentRate_Band3};
static const uint16_t ascentRateBandY[ASCENT_GUIDE_BANDS] = {ME_Y_LINE2, ME_Y_LINE3, ME_Y_LINE4};

/* index of the band of an edit ID of the page, ASCENT_GUIDE_BANDS if it is none */
static uint8_t ascentRateBandIndex(uint32_t editId)
{
    uint8_t band;

    for(band = 0; band < ASCENT_GUIDE_BANDS; band++)
    {
        if((editId == ascentRateBandId[band]) || (editId == ascentRateBandEnableId[band]))
        {
            break;
        }
    }
    return band;
}

/* "!" behind the lines which prevent a target */
static void ascentRateShowIssue(uint16_t y, bool issue)
{
    clean_content(AR_MENU_ISSUE_X, 799, y, &FontT48);		/* writing a blank does not remove a "!" written before */
    if(issue)
    {
        write_label_var(AR_MENU_ISSUE_X, 799, y, &FontT48, "!");
    }
}

static void ascentRateShowIssues(void)
{
    uint8_t issues = ascentGuide_cfgCheck(&settingsGetPointer()->ascentGuide);
    uint8_t band;

    ascentRateShowIssue(ME_Y_LINE1, (issues & ASCENT_GUIDE_ISSUE_BASE) != 0);
    for(band = 0; band < ASCENT_GUIDE_BANDS; band++)
    {
        ascentRateShowIssue(ascentRateBandY[band], (issues & ASCENT_GUIDE_ISSUE_BAND(band)) != 0);
    }
}

static uint8_t OnAction_AscentRateBandEnable(uint32_t editId, uint8_t blockNumber, uint8_t digitNumber, uint8_t digitContent, uint8_t action)
{
    SAscentGuideCfg *cfg = &settingsGetPointer()->ascentGuide;
    uint8_t band = ascentRateBandIndex(editId);

    if(band < ASCENT_GUIDE_BANDS)
    {
        cfg->enable ^= (uint8_t)(1u << band);
        tMenuEdit_set_on_off(editId, (cfg->enable >> band) & 1u);
        ascentRateShowIssues();
        if(cfg->enable & (1u << band))
        {
            return EXIT_TO_NEXT_MENU;				/* continue with the depth and the rate of the line */
        }
    }
    return UNSPECIFIC_RETURN;
}

static uint8_t OnAction_AscentRateValue(uint32_t editId, uint8_t blockNumber, uint8_t digitNumber, uint8_t digitContent, uint8_t action)
{
    SAscentGuideCfg *cfg = &settingsGetPointer()->ascentGuide;
    bool nonMetric = (settingsGetPointer()->nonMetricalSystem != 0);
    uint8_t digitContentNew;
    uint32_t value1 = 0;
    uint32_t value2 = 0;
    uint32_t value3 = 0;
    uint16_t rateDisplay;
    uint8_t band;

    switch(action)
    {
        case ACTION_BUTTON_ENTER:
            return digitContent;

        case ACTION_BUTTON_ENTER_FINAL:
            band = ascentRateBandIndex(editId);
            if(band < ASCENT_GUIDE_BANDS)
            {
                evaluateNewString(editId, &value1, &value2, &value3, 0);
                cfg->depth_m[band] = ascentGuide_depthFromDisplay((uint16_t)value1, nonMetric);
                cfg->rate_dm[band] = ascentGuide_rateFromDisplay_dm((uint16_t)(value2 * 10u + value3), nonMetric);
                rateDisplay = ascentGuide_rateToDisplay_dm(cfg->rate_dm[band], nonMetric);
                tMenuEdit_newInput(editId, ascentGuide_depthToDisplay(cfg->depth_m[band], nonMetric), rateDisplay / 10u, rateDisplay % 10u, 0);
            }
            else
            {
                evaluateNewString(editId, &value1, &value2, 0, 0);
                cfg->baseRate_dm = ascentGuide_rateFromDisplay_dm((uint16_t)(value1 * 10u + value2), nonMetric);
                rateDisplay = ascentGuide_rateToDisplay_dm(cfg->baseRate_dm, nonMetric);
                tMenuEdit_newInput(editId, rateDisplay / 10u, rateDisplay % 10u, 0, 0);
            }
            ascentRateShowIssues();
            break;

        case ACTION_BUTTON_NEXT:
            digitContentNew = digitContent + 1;
            if(digitContentNew > '9')
            {
                digitContentNew = '0';
            }
            return digitContentNew;

        case ACTION_BUTTON_BACK:
            digitContentNew = digitContent - 1;
            if(digitContentNew < '0')
            {
                digitContentNew = '9';
            }
            return digitContentNew;

        default:
            break;
    }
    return UNSPECIFIC_RETURN;
}

void openEdit_AscentRate(void)
{
    const SAscentGuideCfg *cfg = &settingsGetPointer()->ascentGuide;
    bool nonMetric = (settingsGetPointer()->nonMetricalSystem != 0);
    char text[32];
    char unitRate[24];
    char unitDepth[16];
    uint16_t rateDisplay;
    uint8_t band;

    set_globalState(StMOption_AscentRate);
    resetMenuEdit(CLUT_MenuPageCvOption);

    snprintf(text, 32, "\001%c%c", TXT_3BYTE, TXT3BYTE_AscentRate);
    write_topline(text);

    snprintf(unitRate, sizeof(unitRate), "\016\016%c%c/min\017", unit_depth_char1(), unit_depth_char2());
    snprintf(unitDepth, sizeof(unitDepth), "\016\016%c%c\017", unit_depth_char1(), unit_depth_char2());

    snprintf(text, 32, "%c%c:", TXT_3BYTE, TXT3BYTE_TargetRate);
    write_label_var(AR_MENU_LABEL_X, AR_MENU_RATE_X - 1, ME_Y_LINE1, &FontT48, text);
    rateDisplay = ascentGuide_rateToDisplay_dm(cfg->baseRate_dm, nonMetric);
    write_field_udigit(StMOption_AscentRate_Target, AR_MENU_RATE_X, 800, ME_Y_LINE1, &FontT48, "##.#", rateDisplay / 10u, rateDisplay % 10u, 0, 0);
    write_label_var(AR_MENU_RATE_UNIT_X, 800, ME_Y_LINE1, &FontT48, unitRate);

    for(band = 0; band < ASCENT_GUIDE_BANDS; band++)
    {
        rateDisplay = ascentGuide_rateToDisplay_dm(cfg->rate_dm[band], nonMetric);
        write_field_on_off(ascentRateBandEnableId[band], AR_MENU_LABEL_X, AR_MENU_CHECK_X1, ascentRateBandY[band], &FontT48, "", (cfg->enable >> band) & 1u);
        write_label_var(AR_MENU_COMPARE_X, AR_MENU_DEPTH_X - 1, ascentRateBandY[band], &FontT48, "<=");
        write_field_udigit(ascentRateBandId[band], AR_MENU_DEPTH_X, 800, ascentRateBandY[band], &FontT48, AR_MENU_DEPTH_TEMPLATE,
                ascentGuide_depthToDisplay(cfg->depth_m[band], nonMetric), rateDisplay / 10u, rateDisplay % 10u, 0);
        write_label_var(AR_MENU_DEPTH_UNIT_X, AR_MENU_RATE_X - 1, ascentRateBandY[band], &FontT48, unitDepth);
        write_label_var(AR_MENU_RATE_UNIT_X, 800, ascentRateBandY[band], &FontT48, unitRate);
    }
    ascentRateShowIssues();

    setEvent(StMOption_AscentRate_Target, (uint32_t)OnAction_AscentRateValue);
    for(band = 0; band < ASCENT_GUIDE_BANDS; band++)
    {
        setEvent(ascentRateBandEnableId[band], (uint32_t)OnAction_AscentRateBandEnable);
        setEvent(ascentRateBandId[band], (uint32_t)OnAction_AscentRateValue);
    }

    tMenuEdit_select(StMOption_AscentRate_Target);

    write_buttonTextline(TXT2BYTE_ButtonBack, TXT2BYTE_ButtonEnter, TXT2BYTE_ButtonNext);
}

/* Air break page: configuration of the air break hint.
 *
 * L1 on / off.
 * L2 CNS at which the regime starts [%].
 * L3 time on the high ppO2 between two breaks [min].
 * L4 duration of a break [min].
 * L5 ppO2 of the break [bar], stored in cbar.
 *
 * The number fields step through the range of their field (air_break_cfg.h) and wrap
 * around at its ends, so no value outside of the range can be entered. The settings
 * are saved when the page is left. */

#define AB_MENU_LABEL_X			(30)
#define AB_MENU_VALUE_X			(450)
#define AB_MENU_UNIT_X			(AB_MENU_VALUE_X + 56)		/* behind a field of two digits */
#define AB_MENU_UNIT_PPO2_X		(AB_MENU_VALUE_X + 99)		/* behind "0.##" */

typedef struct
{
    uint32_t editId;
    uint8_t min;
    uint8_t max;
    uint8_t textId;			/* TXT3BYTE_* of the label */
    uint16_t y;
    const char *format;		/* template of the number field */
} SAirBreakField;

static const SAirBreakField airBreakField[] =
{
    {StMOption_AirBreak_CnsTrigger, AIR_BREAK_CNS_TRIGGER_MIN, AIR_BREAK_CNS_TRIGGER_MAX, TXT3BYTE_AirBreakCnsTrigger, ME_Y_LINE2, "##"},
    {StMOption_AirBreak_HighTime, AIR_BREAK_HIGH_MIN_MIN, AIR_BREAK_HIGH_MIN_MAX, TXT3BYTE_AirBreakHighTime, ME_Y_LINE3, "##"},
    {StMOption_AirBreak_BreakTime, AIR_BREAK_LOW_MIN_MIN, AIR_BREAK_LOW_MIN_MAX, TXT3BYTE_AirBreakBreakTime, ME_Y_LINE4, "##"},
    {StMOption_AirBreak_BreakPpO2, AIR_BREAK_LOW_TARGET_MIN, AIR_BREAK_LOW_TARGET_MAX, TXT3BYTE_AirBreakBreakPpO2, ME_Y_LINE5, "0.##"},
};

#define AB_FIELD_COUNT		(sizeof(airBreakField) / sizeof(airBreakField[0]))

/* index of the field of an edit ID, AB_FIELD_COUNT if it is none */
static uint8_t airBreakFieldIndex(uint32_t editId)
{
    uint8_t index;

    for(index = 0; index < AB_FIELD_COUNT; index++)
    {
        if(airBreakField[index].editId == editId)
        {
            break;
        }
    }
    return index;
}

static uint8_t *airBreakFieldValue(SAirBreakCfg *cfg, uint8_t index)
{
    switch(index)
    {
        case 0:		return &cfg->cnsTrigger_pct;
        case 1:		return &cfg->highMinutes;
        case 2:		return &cfg->lowMinutes;
        default:	return &cfg->lowTarget_cbar;
    }
}

static uint8_t OnAction_AirBreakEnable(uint32_t editId, uint8_t blockNumber, uint8_t digitNumber, uint8_t digitContent, uint8_t action)
{
    SAirBreakCfg *cfg = &settingsGetPointer()->airBreak;

    cfg->enable = (cfg->enable == 0) ? 1 : 0;
    tMenuEdit_set_on_off(editId, cfg->enable);
    return UNSPECIFIC_RETURN;
}

static uint8_t OnAction_AirBreakValue(uint32_t editId, uint8_t blockNumber, uint8_t digitNumber, uint8_t digitContent, uint8_t action)
{
    SAirBreakCfg *cfg = &settingsGetPointer()->airBreak;
    uint8_t index = airBreakFieldIndex(editId);
    uint32_t value = 0;

    if(index >= AB_FIELD_COUNT)
    {
        return UNSPECIFIC_RETURN;
    }

    /* the field has two digits, the content is the value as offset to '0' */
    switch(action)
    {
        case ACTION_BUTTON_ENTER:
            return digitContent;

        case ACTION_BUTTON_ENTER_FINAL:
            evaluateNewString(editId, &value, 0, 0, 0);
            if(value < airBreakField[index].min)
            {
                value = airBreakField[index].min;
            }
            if(value > airBreakField[index].max)
            {
                value = airBreakField[index].max;
            }
            *airBreakFieldValue(cfg, index) = (uint8_t)value;
            tMenuEdit_newInput(editId, value, 0, 0, 0);
            break;

        case ACTION_BUTTON_NEXT:
            return (uint8_t)('0' + airBreak_cfgStepValue((uint8_t)(digitContent - '0'), airBreakField[index].min, airBreakField[index].max, true));

        case ACTION_BUTTON_BACK:
            return (uint8_t)('0' + airBreak_cfgStepValue((uint8_t)(digitContent - '0'), airBreakField[index].min, airBreakField[index].max, false));

        default:
            break;
    }
    return UNSPECIFIC_RETURN;
}

void openEdit_AirBreak(void)
{
    SAirBreakCfg *cfg = &settingsGetPointer()->airBreak;
    char text[32];
    uint8_t index;

    set_globalState(StMOption_AirBreak);
    resetMenuEdit(CLUT_MenuPageCvOption);

    snprintf(text, 32, "\001%c%c", TXT_3BYTE, TXT3BYTE_AirBreaks);
    write_topline(text);

    snprintf(text, 32, "%c%c", TXT_3BYTE, TXT3BYTE_AirBreaks);
    write_field_on_off(StMOption_AirBreak_Enable, AB_MENU_LABEL_X, 800, ME_Y_LINE1, &FontT48, text, cfg->enable);

    for(index = 0; index < AB_FIELD_COUNT; index++)
    {
        snprintf(text, 32, "%c%c", TXT_3BYTE, airBreakField[index].textId);
        write_label_var(AB_MENU_LABEL_X, AB_MENU_VALUE_X - 1, airBreakField[index].y, &FontT48, text);
        write_field_2digit(airBreakField[index].editId, AB_MENU_VALUE_X, 800, airBreakField[index].y, &FontT48, airBreakField[index].format, *airBreakFieldValue(cfg, index), 0, 0, 0);
    }
    write_label_var(AB_MENU_UNIT_X, 800, ME_Y_LINE2, &FontT48, "\016\016 %\017");
    write_label_var(AB_MENU_UNIT_X, 800, ME_Y_LINE3, &FontT48, "\016\016 min\017");
    write_label_var(AB_MENU_UNIT_X, 800, ME_Y_LINE4, &FontT48, "\016\016 min\017");
    write_label_var(AB_MENU_UNIT_PPO2_X, 800, ME_Y_LINE5, &FontT48, "\016\016 bar\017");

    setEvent(StMOption_AirBreak_Enable, (uint32_t)OnAction_AirBreakEnable);
    for(index = 0; index < AB_FIELD_COUNT; index++)
    {
        setEvent(airBreakField[index].editId, (uint32_t)OnAction_AirBreakValue);
    }

    tMenuEdit_select(StMOption_AirBreak_Enable);

    write_buttonTextline(TXT2BYTE_ButtonBack, TXT2BYTE_ButtonEnter, TXT2BYTE_ButtonNext);
}

void openEdit_Cave(void)
{
    SSettings *settings = settingsGetPointer();

    char text[10];
    uint8_t textIndex = 0;

    set_globalState(StMCustom3_CViewSelection1);
    resetMenuEdit(CLUT_MenuPageHardware);

    text[textIndex++] = '\001';
    text[textIndex++] = TXT_2BYTE;
    text[textIndex++] = TXT2BYTE_CaveMode;
    text[textIndex++] = 0;
    write_topline(text);

    text[0] = TXT_2BYTE;
    text[2] = 0;

    text[1] = TXT2BYTE_AutoStart;
    write_field_on_off(StMCustom3_CViewSelection1,	30, 800, ME_Y_LINE1,  &FontT48, text, settings->caveModeAutoStart);

    text[1] = TXT2BYTE_SwapMode;
    write_field_on_off(StMCustom3_CViewSelection2,	30, 800, ME_Y_LINE2,  &FontT48, text, settings->caveModeSwapMode);


    setEvent(StMCustom3_CViewSelection1,		(uint32_t)OnAction_CaveAutoStart);
    setEvent(StMCustom3_CViewSelection2,	(uint32_t)OnAction_CaveSwapMode);

    write_buttonTextline(TXT2BYTE_ButtonBack,TXT2BYTE_ButtonEnter,TXT2BYTE_ButtonNext);
}

static void getTexLineFromCoord(const SGnssCoord* pCoord, char* pText)
{
	   if((pCoord->fLat == 0.0) && (pCoord->fLon == 0.0))
	    {
			snprintf(pText, 20," --.----- ---.-----");
	    }
	    else
	    {
	    	snprintf(pText, 20," %2.5f %3.5f",pCoord->fLat ,pCoord->fLon);
	    }
}

static void update_CoordLineContent(const SGnssCoord* pCoord, uint32_t lineID)
{
	 int32_t preComma[2];
	 int32_t postComma[2];

	 preComma[0] = (int32_t)pCoord->fLat;		/* pre comma */
	 postComma[0] = (pCoord->fLat - preComma[0]) * 100000;  /* five post comma digits */
	 preComma[1] = (int32_t)pCoord->fLon;		/* pre comma */
	 postComma[1] = (pCoord->fLon - preComma[1]) * 100000;  /* five post comma digits */

	 tMenuEdit_newInput(lineID, preComma[0], postComma[0], preComma[1], postComma[1]);
}

void openEdit_GNSS(void)
{
    SSettings *pSettings = settingsGetPointer();
    uint8_t textIndex = 0;
    char text[60];

    SGnssCoord logCoord;

    set_globalState(StMOption_GNSS);
    resetMenuEdit(CLUT_MenuPageHardware);

    snprintf(text, 60, "\001GNSS %c%c", TXT_3BYTE, TXT3BYTE_Coordinate);
    write_topline(text);

    textIndex = snprintf(text, 60, "%c%c:\033",TXT_3BYTE, TXT3BYTE_Target);
    write_label_var(  30, 800, ME_Y_LINE1, &FontT48, text);
   // getTexLineFromCoord(&stateUsed->targetCoord, &text[textIndex]);
    write_field_fpoint(StMCustom3_CViewSelection1, 250, 800, ME_Y_LINE1,  &FontT48, "###.###### ####.#####",stateUsed->targetCoord.fLat, stateUsed->targetCoord.fLon);
    //write_field_button(StMCustom3_CViewSelection1,	30, 800, ME_Y_LINE1,  &FontT48, text);

    textIndex = snprintf(text, 60, "%c%c:\033",TXT_2BYTE, TXT2BYTE_Current);
    if(stateUsed->lifeData.gnssData.fixType < 2)
    {
    	logCoord.fLat = 0.0;
    	logCoord.fLon = 0.0;
    	getTexLineFromCoord(&logCoord, &text[textIndex]);
    }
    else
    {
    	getTexLineFromCoord(&stateUsed->lifeData.gnssData.coord, &text[textIndex]);
    }
    write_field_button(StMCustom3_CViewSelection2,	30, 800, ME_Y_LINE2,  &FontT48, text);

    textIndex = snprintf(text, 60, "%c%c:\033",TXT_3BYTE, TXT3BYTE_Memory);
    getTexLineFromCoord(&pSettings->gnssCoord, &text[textIndex]);
    write_field_button(StMCustom3_CViewSelection3,	30, 800, ME_Y_LINE3,  &FontT48, text);

    textIndex = snprintf(text, 60, "%c:\033", TXT_Logbook);
    logCoord = getReplayDataCoordinate();
    getTexLineFromCoord(&logCoord, &text[textIndex]);
    write_field_button(StMCustom3_CViewSelection4,	30, 800, ME_Y_LINE4,  &FontT48, text);

    snprintf(text, 60, "%c%c",TXT_2BYTE, TXT2BYTE_Reset);
    write_field_button(StMCustom3_CViewSelection5,	30, 800, ME_Y_LINE5,  &FontT48, text);

    snprintf(text, 60, "%c%c",TXT_3BYTE, TXT3BYTE_Save);
    write_field_button(StMCustom3_CViewSelection6,	30, 800, ME_Y_LINE6,  &FontT48, text);

    setEvent(StMCustom3_CViewSelection1,	(uint32_t)OnAction_ManualCoor);
    setEvent(StMCustom3_CViewSelection2,	(uint32_t)OnAction_SetTargetCurrent);
    setEvent(StMCustom3_CViewSelection3,	(uint32_t)OnAction_SetTargetMemory);
    setEvent(StMCustom3_CViewSelection4,	(uint32_t)OnAction_SetTargetLog);
    setEvent(StMCustom3_CViewSelection5,	(uint32_t)OnAction_ResetTarget);
    setEvent(StMCustom3_CViewSelection6,	(uint32_t)OnAction_SaveTarget);

    write_buttonTextline(TXT2BYTE_ButtonBack,TXT2BYTE_ButtonEnter,TXT2BYTE_ButtonNext);
}


static uint8_t OnAction_Timer(uint32_t editId, uint8_t blockNumber, uint8_t digitNumber, uint8_t digitContent, uint8_t action)
{
    SSettings *settings = settingsGetPointer();
    uint8_t digitContentNew;
    switch (action) {
    case ACTION_BUTTON_ENTER:

        return digitContent;
    case ACTION_BUTTON_ENTER_FINAL:
        {
            uint32_t timerM;
            uint32_t timerS;
            evaluateNewString(editId, &timerM, &timerS, 0, 0);
            if (timerM > 9) {
                timerM = 9;
            }
            if (timerS > 59) {
                timerS = 59;
            }

            uint16_t timerDurationS = 60 * timerM + timerS;

            if (timerDurationS < 1) {
                timerDurationS = 1;
            }

            if (timerDurationS != settings->timerDurationS) {
                settings->timerDurationS = timerDurationS;

                disableTimer();

                tMenuEdit_newInput(editId, settings->timerDurationS / 60, settings->timerDurationS % 60, 0, 0);
            }

            settings->cv_configuration |= (1 << CVIEW_Timer);

            return EXIT_TO_MENU;
        }
    case ACTION_BUTTON_NEXT:
        digitContentNew = digitContent + 1;
        if ((blockNumber == 1 && digitNumber == 0 && digitContentNew > '5') || digitContentNew > '9') {
            digitContentNew = '0';
        }

        return digitContentNew;
    case ACTION_BUTTON_BACK:
        digitContentNew = digitContent - 1;
        if (digitContentNew < '0') {
            if (blockNumber == 1 && digitNumber == 0) {
                digitContentNew = '5';
            } else {
                digitContentNew = '9';
            }
        }

        return digitContentNew;
    }

    return EXIT_TO_MENU;
}

static uint8_t OnAction_CaveAutoStart(uint32_t editId, uint8_t blockNumber, uint8_t digitNumber, uint8_t digitContent, uint8_t action)
{
	SSettings *pSettings = settingsGetPointer();
	if(pSettings->caveModeAutoStart)
	{
		pSettings->caveModeAutoStart = 0;
	}
	else
	{
		pSettings->caveModeAutoStart = 1;
	}
	tMenuEdit_set_on_off(editId, pSettings->caveModeAutoStart);
	return UNSPECIFIC_RETURN;
}
static uint8_t OnAction_CaveSwapMode(uint32_t editId, uint8_t blockNumber, uint8_t digitNumber, uint8_t digitContent, uint8_t action)
{
	SSettings *pSettings = settingsGetPointer();
	if(pSettings->caveModeSwapMode)
	{
		pSettings->caveModeSwapMode = 0;
	}
	else
	{
		pSettings->caveModeSwapMode = 1;
	}
	tMenuEdit_set_on_off(editId, pSettings->caveModeSwapMode);
	return UNSPECIFIC_RETURN;
}



/* Append the scale-variant value label as plain ASCII into dst, returning the
   number of chars written. Inlined instead of using two TXT2BYTE tokens: the
   OSTC 2-byte text space is one byte wide and the compass menu would otherwise
   push TXT2BYTE_END past 255. The value is a short glyph string, not prose. */
static uint8_t compassScaleVariantStr(uint8_t variant, char *dst)
{
    const char *s = (variant == 0) ? "30`" : "8pt";   /* "30`" = 30 deg (`=deg glyph) / "8pt" */
    uint8_t n = 0;
    while(s[n]) { dst[n] = s[n]; n++; }
    return n;
}

/* Helper: map compassMountTilt to its display TXT2BYTE code */
static uint8_t compassMountTiltCode(uint8_t tilt)
{
    if(tilt == 1)
        return TXT2BYTE_TiltLeft;
    if(tilt == 2)
        return TXT2BYTE_TiltRight;
    return TXT2BYTE_TiltNone;
}


void refresh_CompassStyle(void)
{
    SSettings *settings = settingsGetPointer();
    char text[32];
    uint8_t textIndex;

    /* page title */
    text[0] = '\001';
    text[1] = TXT_2BYTE;
    text[2] = TXT2BYTE_CompassStyle;
    text[3] = 0;
    write_topline(text);

    /* Scale row: label + current value name */
    textIndex = 0;
    text[textIndex++] = TXT_2BYTE;
    text[textIndex++] = TXT2BYTE_CompassScale;
    text[textIndex++] = ':';
    text[textIndex++] = ' ';
    textIndex += compassScaleVariantStr(settings->compassScaleVariant, &text[textIndex]);
    text[textIndex++] = 0;
    write_label_var(30, 800, ME_Y_LINE1, &FontT48, text);

    /* SecondaryLabels and MinorTicks: refresh the on/off indicator */
    tMenuEdit_refresh_field(StMOption_CompassStyle_Secondary);
    tMenuEdit_refresh_field(StMOption_CompassStyle_MinorTicks);

    /* Course tolerance row: label + current value */
    textIndex = 0;
    text[textIndex++] = TXT_2BYTE;
    text[textIndex++] = TXT2BYTE_CourseTol;
    text[textIndex++] = ':';
    text[textIndex++] = ' ';
    textIndex += snprintf(&text[textIndex], 5, "%u`", settings->compassCourseTolerance);
    write_label_var(30, 800, ME_Y_LINE4, &FontT48, text);

    /* Wrist offset row: label + current value name */
    textIndex = 0;
    text[textIndex++] = TXT_2BYTE;
    text[textIndex++] = TXT2BYTE_MountTilt;
    text[textIndex++] = ':';
    text[textIndex++] = ' ';
    text[textIndex++] = TXT_2BYTE;
    text[textIndex++] = compassMountTiltCode(settings->compassMountTilt);
    text[textIndex++] = 0;
    write_label_var(30, 800, ME_Y_LINE5, &FontT48, text);

    write_buttonTextline(TXT2BYTE_ButtonBack, TXT2BYTE_ButtonEnter, TXT2BYTE_ButtonNext);
}


void openEdit_CompassStyle(void)
{
    SSettings *settings = settingsGetPointer();
    char text[32];
    uint8_t textIndex;

    set_globalState(StMOption_CompassStyle);
    resetMenuEdit(CLUT_MenuPageHardware);

    text[0] = '\001';
    text[1] = TXT_2BYTE;
    text[2] = TXT2BYTE_CompassStyle;
    text[3] = 0;
    write_topline(text);

    /* LINE1: Scale cycler */
    textIndex = 0;
    text[textIndex++] = TXT_2BYTE;
    text[textIndex++] = TXT2BYTE_CompassScale;
    text[textIndex++] = ':';
    text[textIndex++] = ' ';
    textIndex += compassScaleVariantStr(settings->compassScaleVariant, &text[textIndex]);
    text[textIndex++] = 0;
    write_field_button(StMOption_CompassStyle_Scale, 30, 800, ME_Y_LINE1, &FontT48, text);

    /* LINE2: Minor labels on/off */
    textIndex = 0;
    text[textIndex++] = TXT_2BYTE;
    text[textIndex++] = TXT2BYTE_SecLabels;
    text[textIndex++] = 0;
    write_field_on_off(StMOption_CompassStyle_Secondary, 30, 800, ME_Y_LINE2, &FontT48, text, settings->compassSecondaryLabels);

    /* LINE3: Minor ticks on/off */
    textIndex = 0;
    text[textIndex++] = TXT_2BYTE;
    text[textIndex++] = TXT2BYTE_MinorTicks;
    text[textIndex++] = 0;
    write_field_on_off(StMOption_CompassStyle_MinorTicks, 30, 800, ME_Y_LINE3, &FontT48, text, settings->compassMinorTicks);

    /* LINE4: Course tolerance +/- */
    textIndex = 0;
    text[textIndex++] = TXT_2BYTE;
    text[textIndex++] = TXT2BYTE_CourseTol;
    text[textIndex++] = ':';
    text[textIndex++] = ' ';
    textIndex += snprintf(&text[textIndex], 5, "%u`", settings->compassCourseTolerance);
    write_field_button(StMOption_CompassStyle_CourseTol, 30, 800, ME_Y_LINE4, &FontT48, text);

    /* LINE5: Wrist offset cycler */
    textIndex = 0;
    text[textIndex++] = TXT_2BYTE;
    text[textIndex++] = TXT2BYTE_MountTilt;
    text[textIndex++] = ':';
    text[textIndex++] = ' ';
    text[textIndex++] = TXT_2BYTE;
    text[textIndex++] = compassMountTiltCode(settings->compassMountTilt);
    text[textIndex++] = 0;
    write_field_button(StMOption_CompassStyle_MountTilt, 30, 800, ME_Y_LINE5, &FontT48, text);

    setEvent(StMOption_CompassStyle_Scale,     (uint32_t)OnAction_CompassScaleVariant);
    setEvent(StMOption_CompassStyle_Secondary, (uint32_t)OnAction_CompassSecondaryLabels);
    setEvent(StMOption_CompassStyle_CourseTol, (uint32_t)OnAction_CompassCourseTolerance);
    setEvent(StMOption_CompassStyle_MinorTicks,(uint32_t)OnAction_CompassMinorTicks);
    setEvent(StMOption_CompassStyle_MountTilt, (uint32_t)OnAction_CompassMountTilt);

    tMenuEdit_select(StMOption_CompassStyle_Scale);

    write_buttonTextline(TXT2BYTE_ButtonBack, TXT2BYTE_ButtonEnter, TXT2BYTE_ButtonNext);
}


static uint8_t OnAction_CompassScaleVariant(uint32_t editId, uint8_t blockNumber, uint8_t digitNumber, uint8_t digitContent, uint8_t action)
{
    SSettings *settings = settingsGetPointer();
    uint8_t newVariant;

    newVariant = settings->compassScaleVariant + 1;
    if(newVariant > 1)
        newVariant = 0;
    settings->compassScaleVariant = newVariant;
    return UPDATE_DIVESETTINGS;
}


static uint8_t OnAction_CompassSecondaryLabels(uint32_t editId, uint8_t blockNumber, uint8_t digitNumber, uint8_t digitContent, uint8_t action)
{
    SSettings *settings = settingsGetPointer();
    uint8_t newVal;

    newVal = settings->compassSecondaryLabels ? 0u : 1u;
    settings->compassSecondaryLabels = newVal;
    tMenuEdit_set_on_off(editId, newVal);
    return UPDATE_DIVESETTINGS;
}


#define MIN_COURSE_TOLERANCE (2u)
#define MAX_COURSE_TOLERANCE (15u)

static uint8_t OnAction_CompassCourseTolerance(uint32_t editId, uint8_t blockNumber, uint8_t digitNumber, uint8_t digitContent, uint8_t action)
{
    SSettings *settings = settingsGetPointer();
    uint8_t newTol;

    if(action == ACTION_BUTTON_NEXT)
    {
        newTol = settings->compassCourseTolerance + 1;
        if(newTol > MAX_COURSE_TOLERANCE)
            newTol = MIN_COURSE_TOLERANCE;
    }
    else if(action == ACTION_BUTTON_BACK)
    {
        if(settings->compassCourseTolerance <= MIN_COURSE_TOLERANCE)
            newTol = MAX_COURSE_TOLERANCE;
        else
            newTol = settings->compassCourseTolerance - 1;
    }
    else
    {
        /* ACTION_BUTTON_ENTER: cycle forward */
        newTol = settings->compassCourseTolerance + 1;
        if(newTol > MAX_COURSE_TOLERANCE)
            newTol = MIN_COURSE_TOLERANCE;
    }
    settings->compassCourseTolerance = newTol;
    return UPDATE_DIVESETTINGS;
}


static uint8_t OnAction_CompassMinorTicks(uint32_t editId, uint8_t blockNumber, uint8_t digitNumber, uint8_t digitContent, uint8_t action)
{
    SSettings *settings = settingsGetPointer();
    uint8_t newVal;

    newVal = settings->compassMinorTicks ? 0u : 1u;
    settings->compassMinorTicks = newVal;
    tMenuEdit_set_on_off(editId, newVal);
    return UPDATE_DIVESETTINGS;
}


static uint8_t OnAction_CompassMountTilt(uint32_t editId, uint8_t blockNumber, uint8_t digitNumber, uint8_t digitContent, uint8_t action)
{
    SSettings *settings = settingsGetPointer();
    uint8_t newTilt;

    newTilt = settings->compassMountTilt + 1;
    if(newTilt > 2u)
        newTilt = 0;
    settings->compassMountTilt = newTilt;
    return UPDATE_DIVESETTINGS;
}



static uint8_t OnAction_SetTargetCurrent(uint32_t editId, uint8_t blockNumber, uint8_t digitNumber, uint8_t digitContent, uint8_t action)
{
	if(stateUsed->lifeData.gnssData.fixType >= 2)
	{
		stateUsedWrite->targetCoord.fLat = stateUsed->lifeData.gnssData.coord.fLat;
		stateUsedWrite->targetCoord.fLon = stateUsed->lifeData.gnssData.coord.fLon;
		update_CoordLineContent(&stateUsed->targetCoord, StMCustom3_CViewSelection1);
	}
	return UNSPECIFIC_RETURN;
}
static uint8_t OnAction_SetTargetMemory(uint32_t editId, uint8_t blockNumber, uint8_t digitNumber, uint8_t digitContent, uint8_t action)
{
	SSettings *pSettings = settingsGetPointer();
	stateUsedWrite->targetCoord.fLat = pSettings->gnssCoord.fLat;
	stateUsedWrite->targetCoord.fLon = pSettings->gnssCoord.fLon;
	update_CoordLineContent(&stateUsed->targetCoord, StMCustom3_CViewSelection1);
	return UNSPECIFIC_RETURN;
}
static uint8_t OnAction_SetTargetLog(uint32_t editId, uint8_t blockNumber, uint8_t digitNumber, uint8_t digitContent, uint8_t action)
{
	SGnssCoord logCoord;
	logCoord = getReplayDataCoordinate();
	stateUsedWrite->targetCoord.fLat = logCoord.fLat;
	stateUsedWrite->targetCoord.fLon = logCoord.fLon;
	update_CoordLineContent(&stateUsed->targetCoord, StMCustom3_CViewSelection1);
	return UNSPECIFIC_RETURN;
}
static uint8_t OnAction_ResetTarget(uint32_t editId, uint8_t blockNumber, uint8_t digitNumber, uint8_t digitContent, uint8_t action)
{
	stateUsedWrite->targetCoord.fLat = 0.0;
	stateUsedWrite->targetCoord.fLon = 0.0;
	update_CoordLineContent(&stateUsed->targetCoord, StMCustom3_CViewSelection1);
	return UNSPECIFIC_RETURN;
}

static uint8_t OnAction_SaveTarget(uint32_t editId, uint8_t blockNumber, uint8_t digitNumber, uint8_t digitContent, uint8_t action)
{
	char text[30];
	uint8_t textIndex = 0;
	SSettings *pSettings = settingsGetPointer();

	pSettings->gnssCoord.fLat = stateUsed->targetCoord.fLat;
	pSettings->gnssCoord.fLon = stateUsed->targetCoord.fLon;

	textIndex = snprintf(text, 30, "%c%c:\033",TXT_3BYTE, TXT3BYTE_Memory);
	getTexLineFromCoord(&pSettings->gnssCoord, &text[textIndex]);
	tMenuEdit_newButtonText(StMCustom3_CViewSelection3, text);

	return UNSPECIFIC_RETURN;
}
static uint8_t OnAction_ManualCoor(uint32_t editId, uint8_t blockNumber, uint8_t digitNumber, uint8_t digitContent, uint8_t action)
{
    SDiveState * pStateReal = stateRealGetPointerWrite();
    int32_t preComma[2];
    int32_t postComma[2];
    uint8_t digitContentNew;


    switch (action) {
    case ACTION_BUTTON_ENTER:

        return digitContent;
    case ACTION_BUTTON_ENTER_FINAL:
        {
            evaluateNewString(editId, (uint32_t*) &preComma[0], (uint32_t*)&postComma[0], (uint32_t*)&preComma[1], (uint32_t*)&postComma[1]);

            if(preComma[0] > 0)
            {
            	pStateReal->targetCoord.fLat = preComma[0] + (float)(postComma[0] / 100000.0);
            }
            else
            {
                pStateReal->targetCoord.fLat = preComma[0] - (float)(postComma[0] / 100000.0);
            }
            if(preComma[1] > 0)
            {
               	pStateReal->targetCoord.fLon = preComma[1] + (float)(postComma[1] / 100000.0);
            }
            else
            {
            	pStateReal->targetCoord.fLon = preComma[1] - (float)(postComma[1] / 100000.0);
            }
            tMenuEdit_newInput(editId, preComma[0], postComma[0], preComma[1], postComma[1]);
        }

        break;
    case ACTION_BUTTON_NEXT:
        if ((blockNumber % 2 == 0) && (digitNumber == 0))
        {
            digitContentNew = togglePlusMinus(digitContent);
        } else if (digitNumber == 1)
        {
            digitContentNew = digitContent + 1;
            if (digitContentNew > '1') {
                digitContentNew = '0';
            }
        } else
        {
            digitContentNew = digitContent + 1;
            if (digitContentNew > '9') {
                digitContentNew = '0';
            }
        }

        return digitContentNew;
    case ACTION_BUTTON_BACK:
    	if ((blockNumber % 2 == 0) && (digitNumber == 0))
    	{
            digitContentNew = togglePlusMinus(digitContent);
        } else if (digitNumber == 1)
        {
            digitContentNew = digitContent - 1;
            if (digitContentNew < '0') {
                digitContentNew = '1';
            }
        }else
        {
            digitContentNew = digitContent - 1;
            if (digitContentNew < '0') {
                digitContentNew = '9';
            }
        }
        return digitContentNew;
    }
    return UNSPECIFIC_RETURN;
}
