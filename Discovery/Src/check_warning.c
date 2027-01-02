/**
  ******************************************************************************
  * @file    check_warning.c
  * @author  heinrichs weikamp gmbh
  * @date    17-Nov-2014
  * @version V0.0.1
  * @since   17-Nov-2014
  * @brief   check and set warnings for warnings
  *
  @verbatim
  ==============================================================================
              ##### How to use #####
  ==============================================================================
  OSTC3 Warnings:
		niedriger Batteriezustand (
		zu hoher oder zu niedriger Sauerstoffpartialdruck (ppO2) 0.2 - 1.6
		zu hoher CNS (Gefahr der Sauerstoffvergiftung) 90%
		zu hohe Gradientenfaktoren 90 - 90
		Missachtung der Dekostopps (der �berschrittene Dekostopp wird rot angezeigt) 0 m
		zu hohe Aufstiegsgeschwindigkeit 30 m/min
		aGF-Warnung: die Berechnung der Dekompression wird �ber alternative GF-Werte durchgef�hrt
		Fallback-Warnung bei ausgefallenem Sensor

	@endverbatim
  ******************************************************************************
  * @attention
  *
  * <h2><center>&copy; COPYRIGHT(c) 2014 heinrichs weikamp</center></h2>
  *
  ******************************************************************************
  */

/* Includes ------------------------------------------------------------------*/

#include <stdbool.h>

#include "data_exchange.h"
#include "check_warning.h"
#include "settings.h"
#include "decom.h"
#include "tCCR.h"
#include "tHome.h"
#include "cavemode.h"
#include "air_break.h"
#include "tMenuEditGasOC.h"	/* for openEdit_DiveGasSelect_Subroutine() */


#define DEBOUNCE_FALLBACK_TIME_MS	(5000u)		/* set warning after 5 seconds of pending error condition */
#define GUI_BUZZER_TIMEOUT_MS		(200u)      /* the buzzer should be active while Warning string is shown, but diver may be in a menu... */

#define SETPOINT_DECO_START_RANGE_M 3.0
#define SWITCH_DEPTH_LOW_MINIMUM_M 1.0

/* Private variables with access ----------------------------------------------*/
static uint8_t betterGasId = 0;
static uint8_t betterBailoutGasId = 0;
static uint8_t betterSetpointId = 1;
static int8_t fallback = 0;

/* Air break regime (see air_break.h). Hints only, no influence on the decompression calculation. */
#define AIR_BREAK_CCR_CANDIDATES_MAX	(NUM_GASES)

static SAirBreak airBreak;
static const SDiveState *airBreakSource = NULL;			/* state which fed the regime */
static bool airBreakSuppressHints = false;				/* mute the better gas / better setpoint hints */
static uint8_t airBreakRemembered = 0;					/* gas id (OC) or setpoint [cbar] (loop) used on the high ppO2 */
static bool airBreakRememberedLoop = false;				/* airBreakRemembered is a loop setpoint */
static uint8_t airBreakHint = WARNING_AIR_BREAK_NONE;	/* published hint */
static uint8_t airBreakGasId = 0;						/* published target: OC gas id, 0 if none */
static uint8_t airBreakSetpoint_cbar = 0;				/* published target: loop setpoint, 0 if none */
static uint16_t debounceFallbackTimeMS = 0;
static uint8_t buzzerRequestActive = 0;

/* Private function prototypes -----------------------------------------------*/
static int8_t check_fallback(SDiveState * pDiveState);
static int8_t check_ppO2(SDiveState * pDiveState);
static int8_t check_O2_sensors(SDiveState * pDiveState);
static int8_t check_CNS(SDiveState * pDiveState);
static int8_t check_Deco(SDiveState * pDiveState);
static int8_t check_AscentRate(SDiveState * pDiveState);
static int8_t check_aGF(SDiveState * pDiveState);
static int8_t check_AirBreak(SDiveState * pDiveState);
static int8_t check_BetterGas(SDiveState * pDiveState);
static int8_t check_BetterSetpoint(SDiveState * pDiveState);
static int8_t check_Battery(SDiveState * pDiveState);
#ifdef ENABLE_BOTTLE_SENSOR
static int8_t check_pressureSensor(SDiveState * pDiveState);
#endif
#ifdef ENABLE_CO2_SUPPORT
static int8_t check_co2(SDiveState * pDiveState);
#endif
#ifdef ENABLE_CAVEMODE
static int8_t check_gasBudget(SDiveState * pDiveState);
#endif
static int8_t check_helper_same_oxygen_and_helium_content(SGasLine * gas1, SGasLine * gas2);
#ifdef HAVE_DEBUG_WARNINGS
static int8_t check_debug(SDiveState * pDiveState);
#endif
static uint8_t buzzerOn = 0;			/* current state of the buzzer */

static void handleBuzzer(int8_t warningActive);
/* Exported functions --------------------------------------------------------*/

void requestBuzzerActivation(uint8_t active)
{
	buzzerRequestActive = active;
}

uint8_t getBuzzerActivationRequest()
{
	return buzzerRequestActive;
}

uint8_t getBuzzerActivationState()
{
	return buzzerOn;
}

static void handleBuzzer(int8_t warningActive)
{
	static uint32_t guiTimeoutCnt = 0;		/* max delay till buzzer will be activated independend from gui request */
	static uint32_t stateTick = 0;			/* activation tick of current state */
	static uint8_t lastWarningState = 0;	/* the parameter value of the last call*/
	static uint8_t lastBuzzerRequest = 0;
	static uint8_t guiTrigger = 0;

	uint32_t tick =  HAL_GetTick();

	if(stateUsed->mode == MODE_SURFACE)
	{
		warningActive = 0;					/* no warning buzzer in surface mode => overwrite value */
	}

	/* There are two sources for buzzer activation: the warning detection and activation by gui => both need to be merged */
	if((buzzerRequestActive != REQUEST_BUZZER_OFF) &&  (lastBuzzerRequest == REQUEST_BUZZER_OFF))
	{
		guiTrigger = 1;
	}
	if((warningActive) || (buzzerRequestActive != REQUEST_BUZZER_OFF))
	{
		if((lastWarningState == 0) && (lastBuzzerRequest == REQUEST_BUZZER_OFF))			/* init structures */
		{
			guiTimeoutCnt = tick;
			stateTick = tick;
		}
		if(buzzerOn)
		{
			if(time_elapsed_ms(stateTick, tick) > EXT_INTERFACE_BUZZER_STABLE_TIME_MS)	/* buzzer has to be on for a certain time */
			{
				if((buzzerRequestActive == REQUEST_BUZZER_OFF)
						|| ((buzzerRequestActive == REQUEST_BUZZER_ONCE) && (time_elapsed_ms(stateTick, tick) > EXT_INTERFACE_BUZZER_PING_TIME_MS))
						||  (time_elapsed_ms(stateTick, tick) > EXT_INTERFACE_BUZZER_ON_TIME_MS))
				{
					buzzerOn = 0;
					stateTick = tick;
					guiTimeoutCnt = tick;
					buzzerRequestActive = REQUEST_BUZZER_OFF;
				}
			}
		}
		else
		{
			if((time_elapsed_ms(stateTick, tick) > EXT_INTERFACE_BUZZER_STABLE_TIME_MS) || ( guiTrigger))	/* buzzer has to be off for a certain time */
			{
				if((warningActive) || (buzzerRequestActive != REQUEST_BUZZER_OFF))
				{
					if(((stateUsed->mode != MODE_SURFACE) && (time_elapsed_ms(guiTimeoutCnt, tick)) > (EXT_INTERFACE_BUZZER_ON_TIME_MS + GUI_BUZZER_TIMEOUT_MS))
						|| ( guiTrigger))
					{
						buzzerOn = 1;
						stateTick = tick;
						guiTrigger = 0;
						if(buzzerRequestActive == REQUEST_BUZZER_ONCE)
						{
							buzzerRequestActive = REQUEST_BUZZER_OFF;
						}
					}
					if((time_elapsed_ms(guiTimeoutCnt, tick)) > (EXT_INTERFACE_BUZZER_ON_TIME_MS + EXT_INTERFACE_BUZZER_STABLE_TIME_MS))  /* timeout request */
					{
						buzzerRequestActive = REQUEST_BUZZER_OFF;
					}
				}
			}
		}
	}
	else
	{
		buzzerOn = 0;
	}
	lastBuzzerRequest = buzzerRequestActive;
	lastWarningState = warningActive;
}

void deactivateBuzzer()
{
	buzzerRequestActive = REQUEST_BUZZER_OFF;
	buzzerOn = 0;
}

void check_warning(void)
{
  check_warning2(stateUsedWrite);
}


void check_warning2(SDiveState * pDiveState)
{
  pDiveState->warnings.numWarnings = 0;

/* Warnings checked before the SetBuzzer call will activate the buzzer */
	pDiveState->warnings.numWarnings += check_AscentRate(pDiveState);
	pDiveState->warnings.numWarnings += check_Deco(pDiveState);
	pDiveState->warnings.numWarnings += check_ppO2(pDiveState);
	pDiveState->warnings.numWarnings += check_O2_sensors(pDiveState);
	pDiveState->warnings.numWarnings += check_fallback(pDiveState);
#ifdef ENABLE_CO2_SUPPORT
	pDiveState->warnings.numWarnings += check_co2(pDiveState);
#endif

	if(settingsGetPointer()->warningBuzzer)
	{
		handleBuzzer(pDiveState->warnings.numWarnings);
	}

/* Warnings checked after this line will not cause activation of the buzzer */
	pDiveState->warnings.numWarnings += check_aGF(pDiveState);
	pDiveState->warnings.numWarnings += check_CNS(pDiveState);
	pDiveState->warnings.numWarnings += check_AirBreak(pDiveState);		/* before the better gas / setpoint hints: they are muted during a break */
	pDiveState->warnings.numWarnings += check_BetterGas(pDiveState);
	pDiveState->warnings.numWarnings += check_BetterSetpoint(pDiveState);
	pDiveState->warnings.numWarnings += check_Battery(pDiveState);
#ifdef ENABLE_BOTTLE_SENSOR
	pDiveState->warnings.numWarnings += check_pressureSensor(pDiveState);
#endif

#ifdef HAVE_DEBUG_WARNINGS
	pDiveState->warnings.numWarnings += check_debug(pDiveState);
#endif
#ifdef ENABLE_CAVEMODE
	pDiveState->warnings.numWarnings += check_gasBudget(pDiveState);
#endif
}


void set_warning_fallback(void)
{
	fallback = 1;
}


void clear_warning_fallback(void)
{
	fallback = 0;
	debounceFallbackTimeMS = 0;
}


uint8_t actualBetterGasId(void)
{
	return betterGasId;
}


uint8_t actualBetterBailoutGasId(void)
{
	return betterBailoutGasId;
}


uint8_t actualBetterSetpointId(void)
{
	return betterSetpointId;
}


uint8_t actualAirBreakHint(void)
{
	return airBreakHint;
}


uint8_t actualAirBreakGasId(void)
{
	return airBreakGasId;
}


uint8_t actualAirBreakSetpointCbar(void)
{
	return airBreakSetpoint_cbar;
}


bool airBreak_canSwitch(void)
{
	if(airBreakHint == WARNING_AIR_BREAK_NONE)
	{
		return false;
	}

	if(isLoopMode(stateUsed->diveSettings.diveMode))
	{
		/* In sensor mode the setpoint is regulated by the rebreather and actualGas.setPoint_cbar is overwritten with the
		 * measured ppO2 every cycle: there is nothing to switch here, the diver changes the setpoint on the unit. */
		return (airBreakSetpoint_cbar != 0) && (stateUsed->diveSettings.CCR_Mode != CCRMODE_Sensors);
	}

	return (airBreakGasId >= 1) && (airBreakGasId <= NUM_GASES);
}


bool airBreak_applySwitch(void)
{
	if(!airBreak_canSwitch())
	{
		return false;
	}

	if(isLoopMode(stateUsed->diveSettings.diveMode))
	{
		/* same path as openEdit_DiveSelectBetterSetpoint(), so that the setpoint change event is written to the logbook */
		setActualGas_DM(&stateUsedWrite->lifeData, stateUsed->lifeData.actualGas.GasIdInSettings, airBreakSetpoint_cbar);
		return true;
	}

	/* same path as the gas menu in the dive, so that the gas change event is written to the logbook */
	openEdit_DiveGasSelect_Subroutine(airBreakGasId, 0);
	return true;
}


bool actualAirBreakOnBreak(uint32_t *remaining_s)
{
	if(airBreak.state != AB_ON_BREAK)
	{
		return false;
	}
	if(remaining_s != NULL)
	{
		*remaining_s = airBreak_remainingLow_s(&airBreak, &settingsGetPointer()->airBreak);
	}
	return true;
}


uint8_t actualLeftMaxDepth(const SDiveState * pDiveState)
{
	if(pDiveState->lifeData.depth_meter > (pDiveState->lifeData.max_depth_meter - 3.0f))
		return 0;
	else
		return 1;
}


/* Private functions ---------------------------------------------------------*/
static int8_t check_fallback(SDiveState * pDiveState)
{
	if(fallback && ((pDiveState->mode != MODE_DIVE) || (!isLoopMode(pDiveState->diveSettings.diveMode))))
		fallback = 0;
	
	pDiveState->warnings.fallback = fallback;
	return pDiveState->warnings.fallback;
}


static int8_t check_ppO2(SDiveState * pDiveState)
{
	if((pDiveState->mode != MODE_DIVE) || ((isLoopMode(pDiveState->diveSettings.diveMode) && (pDiveState->warnings.fallback))))
	{
		pDiveState->warnings.ppO2Low = 0;
		pDiveState->warnings.ppO2High = 0;
		return 0;
	}

	uint8_t localPPO2, testPPO2high;

	if(pDiveState->lifeData.ppO2 < 0)
		localPPO2 = 0;
	else
	if(pDiveState->lifeData.ppO2 >= 2.5f)
		localPPO2 = 255;
	else
	localPPO2 = (uint8_t)(pDiveState->lifeData.ppO2 * 100);

	if((localPPO2 + 1) <= settingsGetPointer()->ppO2_min)
			pDiveState->warnings.ppO2Low = 1;
	else
			pDiveState->warnings.ppO2Low = 0;
	
	if(actualLeftMaxDepth(pDiveState))
		testPPO2high = settingsGetPointer()->ppO2_max_deco;
	else
		testPPO2high = settingsGetPointer()->ppO2_max_std;

	if(localPPO2 >= (testPPO2high + 1))
			pDiveState->warnings.ppO2High = 1;
	else
			pDiveState->warnings.ppO2High = 0;

	return pDiveState->warnings.ppO2Low + pDiveState->warnings.ppO2High;
}


static int8_t check_O2_sensors(SDiveState * pDiveState)
{
	pDiveState->warnings.sensorLinkLost = 0;
	pDiveState->warnings.sensorOutOfBounds[0] = 0;
	pDiveState->warnings.sensorOutOfBounds[1] = 0;
	pDiveState->warnings.sensorOutOfBounds[2] = 0;

	if(isLoopMode(pDiveState->diveSettings.diveMode) && (pDiveState->diveSettings.CCR_Mode == CCRMODE_Sensors))
	{
		if(settingsGetPointer()->ppo2sensors_source == O2_SENSOR_SOURCE_OPTIC)
		{
			{
				if(!get_HUD_battery_voltage_V())
					pDiveState->warnings.sensorLinkLost = 1;
			}
		}
		test_O2_sensor_values_outOfBounds(&pDiveState->warnings.sensorOutOfBounds[0], &pDiveState->warnings.sensorOutOfBounds[1], &pDiveState->warnings.sensorOutOfBounds[2]);
	}
	return 		pDiveState->warnings.sensorLinkLost
					+ pDiveState->warnings.sensorOutOfBounds[0]
					+ pDiveState->warnings.sensorOutOfBounds[1]
					+ pDiveState->warnings.sensorOutOfBounds[2];
}


static uint8_t getBetterGasId(bool getDiluent, uint8_t startingGasId, SDiveState *diveState)
{
    SDiveSettings diveSettings = diveState->diveSettings;
    SGasLine localGas;
    uint8_t betterGasIdLocal = startingGasId;
    uint8_t bestGasDepth = 255;
    uint8_t i;

    uint8_t gasIdOffset;
    if (getDiluent) {
        gasIdOffset = NUM_OFFSET_DILUENT;
    } else {
        gasIdOffset = 0;
    }

	/* life data is float, gas data is uint8 */
    if (actualLeftMaxDepth(diveState)) { /* deco gases */
        for (i=1+gasIdOffset; i<= 5+gasIdOffset; i++) {
        	memcpy(&localGas,&diveSettings.gas[i],sizeof(SGasLine));
        	if((localGas.note.ub.first) && (diveSettings.diveMode == DIVEMODE_PSCR))	/* handle first gas as if it would be a deco gas set to MOD */
        	{
        		localGas.note.ub.active = 1;
        		localGas.note.ub.deco = 1;
        		localGas.depth_meter = calc_MOD(i);
        	}
            if ((localGas.note.ub.active)
                && (localGas.note.ub.deco)
                && (localGas.depth_meter)
                && (localGas.depth_meter >= (diveState->lifeData.depth_meter - 0.9f ))
                && (localGas.depth_meter <= bestGasDepth)) {
                betterGasIdLocal = i;
                bestGasDepth = diveSettings.gas[i].depth_meter;
            }
        }
    } else { /* travel gases */
        bestGasDepth = 0;
        //check for travalgas
        for (i = 1 + gasIdOffset; i <= 5 + gasIdOffset; i++) {
            if ((diveSettings.gas[i].note.ub.active)
                && (diveSettings.gas[i].note.ub.travel)
                && (diveSettings.gas[i].depth_meter_travel)
                && (diveSettings.gas[i].depth_meter_travel <= (diveState->lifeData.depth_meter + 0.01f ))
                && (diveSettings.gas[i].depth_meter_travel >= bestGasDepth)) {
                betterGasIdLocal = i;
                bestGasDepth = diveSettings.gas[i].depth_meter;
            }
        }
    }
    if((!getDiluent) && (betterGasIdLocal > NUM_OFFSET_DILUENT))	/* an OC gas was requested but Id is pointing to a diluent => return first OC */
    {
    	for (i = 1 ; i <= NUM_OFFSET_DILUENT; i++)
    	{
    		if(diveSettings.gas[i].note.ub.first)
    		{
    			betterGasIdLocal = i;
    			break;
    		}
    	}
    }


    return betterGasIdLocal;
}


/* Air break regime. The module air_break.c holds the logic, this part feeds it with the data of the dive in progress and
 * publishes the hint. It has no influence on the decompression calculation or the TTS. */
static bool airBreakMutesHints(const SDiveState *diveState)
{
	/* the better gas / setpoint hints of a state which does not feed the regime (the planner) are never muted */
	return airBreakSuppressHints && (diveState == stateUsed);
}


static void airBreakClear(void)
{
	airBreak_reset(&airBreak);
	airBreakSuppressHints = false;
	airBreakRemembered = 0;
	airBreakRememberedLoop = false;
	airBreakHint = WARNING_AIR_BREAK_NONE;
	airBreakGasId = 0;
	airBreakSetpoint_cbar = 0;
}


/* Add a configured setpoint as break candidate (loop). Returns the new number of candidates. */
static uint8_t airBreakAddSetpoint(uint8_t n, uint8_t setpoint_cbar, uint8_t setpoints_cbar[], uint8_t ppO2_cbar[], bool valid[],
		uint8_t diluentO2_percent, float pAmb_bar, float pDry_bar)
{
	if((setpoint_cbar == 0) || (n >= AIR_BREAK_CCR_CANDIDATES_MAX))
	{
		return n;
	}
	setpoints_cbar[n] = setpoint_cbar;
	ppO2_cbar[n] = airBreak_loopPpO2_cbar(setpoint_cbar, diluentO2_percent, pAmb_bar, pDry_bar);
	valid[n] = true;
	return n + 1;
}


static int8_t check_AirBreak(SDiveState *diveState)
{
	SSettings *settings = settingsGetPointer();
	const SAirBreakCfg *cfg = &settings->airBreak;
	const SLifeData *life = &diveState->lifeData;
	const uint8_t diveMode = diveState->diveSettings.diveMode;
	uint8_t stopDepthM = 0;
	uint16_t stopTimeS = 0;
	uint8_t ppO2[AIR_BREAK_CCR_CANDIDATES_MAX + 1] = { 0 };		/* OC: index = gas id (0 unused), loop: index = candidate */
	bool valid[AIR_BREAK_CCR_CANDIDATES_MAX + 1] = { false };
	uint8_t setpoints[AIR_BREAK_CCR_CANDIDATES_MAX + 1] = { 0 };	/* loop: setpoint of the candidate [cbar] */
	uint8_t n;
	uint8_t i;
	uint8_t currentPpO2;
	uint8_t lowLimit;
	uint8_t o2Now;
	uint8_t setpointNow = life->actualGas.setPoint_cbar;
	int8_t lowIdx;
	bool loop;
	bool sensorMode;
	float pAmb = life->pressure_ambient_bar;
	float pDry = pAmb - WATER_VAPOUR_PRESSURE;
	SAirBreakInput in;

	diveState->warnings.airBreak = WARNING_AIR_BREAK_NONE;

	/* Only the dive in progress feeds the regime: the real dive or the interactive dive simulator, whichever is the state in use.
	 * The deco planner (simulation_decoplaner()) calls check_warning2() with &stateSim as well, but while stateUsed is still
	 * &stateReal at the surface, so comparing with &stateSim would not tell them apart; identity with the state in use does. The
	 * planner therefore neither changes the regime nor gets any hint, and its results are not affected. */
	if(diveState != stateUsed)
	{
		return 0;
	}

	/* PSCR, gauge and apnea have no air break; bailout from a loop runs with diveMode set to OC */
	if((diveState->mode != MODE_DIVE) || ((diveMode != DIVEMODE_OC) && (diveMode != DIVEMODE_CCR)) || !cfg->enable)
	{
		airBreakClear();
		airBreakSource = NULL;
		return 0;
	}

	if(airBreakSource != diveState)			/* start of the dive or switch between real dive and simulator */
	{
		airBreakClear();
		airBreakSource = diveState;
	}

	loop = (isLoopMode(diveMode) != 0);
	sensorMode = loop && (diveState->diveSettings.CCR_Mode == CCRMODE_Sensors);
	lowLimit = airBreak_lowLimit_cbar(cfg);
	o2Now = (uint8_t)(100 - life->actualGas.nitrogen_percentage - life->actualGas.helium_percentage);

	/* a decompression stop is pending: same source as check_BetterSetpoint() */
	tHome_findNextStop(getDecoInfo()->output_stop_length_seconds, &stopDepthM, &stopTimeS);

	if(loop)
	{
		/* Commanded setpoint, raised to the diluent ppO2 at depth. In sensor mode actualGas.setPoint_cbar is the measured
		 * ppO2 (see updateSetpointStateUsed()); it is not known if the sensors fail, which counts as high. */
		if(sensorMode && (diveState->warnings.fallback || (setpointNow == 0)))
		{
			currentPpO2 = UINT8_MAX;
		}
		else
		{
			currentPpO2 = airBreak_loopPpO2_cbar(setpointNow, o2Now, pAmb, pDry);
		}

		n = 0;
		if(settings->autoSetpoint)
		{
			uint8_t ids[3];
			ids[0] = getSetpointLowId();
			ids[1] = getSetpointHighId();
			ids[2] = getSetpointDecoId();				/* only if active */
			for(i = 0; i < 3; i++)
			{
				if(ids[i])
				{
					n = airBreakAddSetpoint(n, diveState->diveSettings.setpoint[ids[i]].setpoint_cbar, setpoints, ppO2, valid, o2Now, pAmb, pDry);
				}
			}
		}
		else
		{
			for(i = 1; i <= NUM_GASES; i++)
			{
				n = airBreakAddSetpoint(n, diveState->diveSettings.setpoint[i].setpoint_cbar, setpoints, ppO2, valid, o2Now, pAmb, pDry);
			}
		}
		lowIdx = airBreak_selectLow(ppO2, valid, n, cfg->lowTarget_cbar, settings->ppO2_min);
	}
	else
	{
		currentPpO2 = airBreak_ocPpO2_cbar(o2Now, pDry);

		/* every active gas is carried: bottom and travel gases as well as deco gases */
		for(i = 1; i <= NUM_GASES; i++)
		{
			const SGasLine *gas = &diveState->diveSettings.gas[i];

			valid[i] = (gas->note.ub.active != 0);
#ifdef ENABLE_UNUSED_GAS_HIDING
			if(gas->note.ub.off)					/* the gas menu does not select these */
			{
				valid[i] = false;
			}
#endif
			ppO2[i] = airBreak_ocPpO2_cbar(gas->oxygen_percentage, pDry);
		}
		lowIdx = airBreak_selectLow(ppO2, valid, NUM_GASES + 1, cfg->lowTarget_cbar, settings->ppO2_min);
	}

	/* remember what the diver uses on the high ppO2 to point back to it after the break */
	if(currentPpO2 > lowLimit)
	{
		airBreakRememberedLoop = loop;
		if(loop)
		{
			airBreakRemembered = sensorMode ? 0 : setpointNow;
		}
		else
		{
			airBreakRemembered = ((life->actualGas.GasIdInSettings >= 1) && (life->actualGas.GasIdInSettings <= NUM_GASES)) ? life->actualGas.GasIdInSettings : 0;
		}
	}

	in.now_s = (life->dive_time_seconds > 0) ? (uint32_t)life->dive_time_seconds : 0u;
	in.inDive = true;
	in.decoObligation = (stopDepthM != 0);
	in.cns_pct = life->cns;
	in.currentPpO2_cbar = currentPpO2;
	in.lowAvailable = (lowIdx != AIR_BREAK_NO_CANDIDATE);
	airBreak_update(&airBreak, cfg, &in);

	airBreakSuppressHints = airBreak_suppressHighHints(&airBreak);
	airBreakHint = WARNING_AIR_BREAK_NONE;
	airBreakGasId = 0;
	airBreakSetpoint_cbar = 0;

	if(airBreak_hint(&airBreak) == AIR_BREAK_HINT_BREAK)
	{
		if(loop)
		{
			airBreakSetpoint_cbar = setpoints[lowIdx];
			if(airBreakSetpoint_cbar != setpointNow)
			{
				airBreakHint = WARNING_AIR_BREAK_BREAK;
			}
		}
		else
		{
			airBreakGasId = (uint8_t)lowIdx;
			if(airBreakGasId != life->actualGas.GasIdInSettings)
			{
				airBreakHint = WARNING_AIR_BREAK_BREAK;
			}
		}
	}
	else if(airBreak_hint(&airBreak) == AIR_BREAK_HINT_BACK)
	{
		if(loop)
		{
			uint8_t decoId = settings->autoSetpoint ? getSetpointDecoId() : 0;
			uint8_t highId = getSetpointHighId();
			uint8_t decoCbar = decoId ? diveState->diveSettings.setpoint[decoId].setpoint_cbar : 0;
			uint8_t highCbar = highId ? diveState->diveSettings.setpoint[highId].setpoint_cbar : 0;
			uint8_t target;

			if(highCbar == 0)		/* no switch depths in manual mode: use the highest setpoint configured */
			{
				for(i = 1; i <= NUM_GASES; i++)
				{
					if(diveState->diveSettings.setpoint[i].setpoint_cbar > highCbar)
					{
						highCbar = diveState->diveSettings.setpoint[i].setpoint_cbar;
					}
				}
			}
			target = airBreak_backTargetCcr((airBreakRememberedLoop ? airBreakRemembered : 0), decoCbar, highCbar, lowLimit);
			if(target && (target != setpointNow))
			{
				airBreakSetpoint_cbar = target;
				airBreakHint = WARNING_AIR_BREAK_BACK;
			}
		}
		else
		{
			int8_t remembered = (!airBreakRememberedLoop && airBreakRemembered) ? (int8_t)airBreakRemembered : AIR_BREAK_NO_CANDIDATE;
			int8_t better = (int8_t)getBetterGasId(false, life->actualGas.GasIdInSettings, diveState);
			int8_t target = airBreak_backTargetOc(remembered, better, ppO2, valid, NUM_GASES + 1, settings->ppO2_max_deco, lowLimit);

			if((target != AIR_BREAK_NO_CANDIDATE) && ((uint8_t)target != life->actualGas.GasIdInSettings))
			{
				airBreakGasId = (uint8_t)target;
				airBreakHint = WARNING_AIR_BREAK_BACK;
			}
		}
	}

	diveState->warnings.airBreak = (int8_t)airBreakHint;
	return (airBreakHint != WARNING_AIR_BREAK_NONE) ? 1 : 0;
}


static int8_t check_BetterGas(SDiveState *diveState)
{
    diveState->warnings.betterGas = 0;

    if (stateUsed->mode != MODE_DIVE) {
        betterGasId = 0;

        return 0;
    }

    SDiveSettings diveSettings = diveState->diveSettings;
    SLifeData lifeData = diveState->lifeData;

    if (isLoopMode(diveSettings.diveMode)) {
        betterGasId = getBetterGasId(true, lifeData.actualGas.GasIdInSettings, diveState);
        betterBailoutGasId = getBetterGasId(false, lifeData.lastDiluent_GasIdInSettings, diveState);
    } else {
        betterGasId = getBetterGasId(false, lifeData.actualGas.GasIdInSettings, diveState);
    }

    if (betterGasId != lifeData.actualGas.GasIdInSettings && !check_helper_same_oxygen_and_helium_content(&diveSettings.gas[betterGasId], &diveSettings.gas[lifeData.actualGas.GasIdInSettings])
    		&& !airBreakMutesHints(diveState)) {
        diveState->warnings.betterGas = 1;
    }

    return diveState->warnings.betterGas;
}


uint8_t getSetpointLowId(void)
{
    SSettings *settings = settingsGetPointer();

    if (settings->autoSetpoint) {
        return SETPOINT_INDEX_AUTO_LOW;
    }

    uint8_t setpointLowId = 0;
    uint8_t setpointLowDepthM = UINT8_MAX;
    for (unsigned i = 1; i <= NUM_GASES; i++) {
        if (stateUsed->diveSettings.setpoint[i].depth_meter && stateUsed->diveSettings.setpoint[i].depth_meter < setpointLowDepthM) {
            setpointLowId = i;
            setpointLowDepthM = stateUsed->diveSettings.setpoint[i].depth_meter;
        }
    }

    return setpointLowId;
}


uint8_t getSetpointHighId(void)
{
    SSettings *settings = settingsGetPointer();

    if (settings->autoSetpoint) {
        return SETPOINT_INDEX_AUTO_HIGH;
    }

    uint8_t setpointHighId = 0;
    uint8_t setpointHighDepthM = 0;
    for (unsigned i = 1; i <= NUM_GASES; i++) {
        if (stateUsed->diveSettings.setpoint[i].depth_meter && stateUsed->diveSettings.setpoint[i].depth_meter >= setpointHighDepthM) {
            setpointHighId = i;
            setpointHighDepthM = stateUsed->diveSettings.setpoint[i].depth_meter;
        }
    }

    return setpointHighId;
}


uint8_t getSetpointDecoId(void)
{
    SSettings *settings = settingsGetPointer();

    if (settings->autoSetpoint && stateUsed->diveSettings.setpoint[SETPOINT_INDEX_AUTO_DECO].note.ub.active) {
        return SETPOINT_INDEX_AUTO_DECO;
    }

    return 0;
}


/* check for better travel!!! setpoint hw 151210
 */
static int8_t check_BetterSetpoint(SDiveState *diveState)
{
    diveState->warnings.betterSetpoint = 0;

    if (stateUsed->mode != MODE_DIVE) {
        betterSetpointId = 1;

        return 0;
    }

    SSettings *settings = settingsGetPointer();

    float currentDepthM = diveState->lifeData.depth_meter;
    float lastChangeDepthM = diveState->lifeData.lastSetpointChangeDepthM;
    if (settings->dive_mode == DIVEMODE_CCR && lastChangeDepthM != currentDepthM) {
        bool descending = currentDepthM > lastChangeDepthM;
        uint8_t betterSetpointIdLocal = 0;

        if (settings->autoSetpoint) {
            bool decoSetpointEnabled = diveState->diveSettings.setpoint[SETPOINT_INDEX_AUTO_DECO].note.ub.active;
            const SDecoinfo *decoInfo = getDecoInfo();
            uint8_t nextDecoStopDepthM;
            uint16_t nextDecoStopTimeRemainingS;
            tHome_findNextStop(decoInfo->output_stop_length_seconds, &nextDecoStopDepthM, &nextDecoStopTimeRemainingS);

            if (decoSetpointEnabled && nextDecoStopDepthM && currentDepthM < nextDecoStopDepthM + SETPOINT_DECO_START_RANGE_M && !diveState->lifeData.setpointDecoActivated) {
                betterSetpointIdLocal = SETPOINT_INDEX_AUTO_DECO;
                diveState->lifeData.setpointDecoActivated = true;
            }

            if (descending) {
                uint8_t switchDepthHighM = diveState->diveSettings.setpoint[SETPOINT_INDEX_AUTO_HIGH].depth_meter;

                if (lastChangeDepthM < switchDepthHighM && switchDepthHighM < currentDepthM && !diveState->lifeData.setpointDecoActivated) {
                    betterSetpointIdLocal = SETPOINT_INDEX_AUTO_HIGH;
                }
            } else {
                uint8_t switchDepthLowM = diveState->diveSettings.setpoint[SETPOINT_INDEX_AUTO_LOW].depth_meter;

                if (lastChangeDepthM > SWITCH_DEPTH_LOW_MINIMUM_M && SWITCH_DEPTH_LOW_MINIMUM_M > currentDepthM) {
                    // Avoid draining the oxygen supply by surfacing with a setpoint >= 1.0
                    betterSetpointIdLocal = SETPOINT_INDEX_AUTO_LOW;
                    diveState->lifeData.setpointLowDelayed = false;
                } else if (lastChangeDepthM > switchDepthLowM && switchDepthLowM > currentDepthM) {
                    if (nextDecoStopDepthM && settings->delaySetpointLow) {
                        diveState->lifeData.setpointLowDelayed = true;
                    } else {
                        betterSetpointIdLocal = SETPOINT_INDEX_AUTO_LOW;
                    }
                }
            }

            if (!nextDecoStopDepthM) {
                // Update the state when the decompression obligation ends
                diveState->lifeData.setpointDecoActivated = false;

                if (diveState->lifeData.setpointLowDelayed) {
                    betterSetpointIdLocal = SETPOINT_INDEX_AUTO_LOW;
                    diveState->lifeData.setpointLowDelayed = false;
                }
            }
        } else {
            uint8_t setpointLowId = getSetpointLowId();
            uint8_t setpointHighId = getSetpointHighId();
            uint8_t betterSetpointSwitchDepthM = descending ? 0 : UINT8_MAX;

            for (unsigned i = 1; i <= NUM_GASES; i++) {
                uint8_t switchDepthM = diveState->diveSettings.setpoint[i].depth_meter;
                if (!switchDepthM || (descending && i == setpointLowId) || (!descending && i == setpointHighId)) {
                    continue;
                }

                if ((descending && lastChangeDepthM < switchDepthM && switchDepthM < currentDepthM && switchDepthM > betterSetpointSwitchDepthM)
                    || (!descending && lastChangeDepthM > switchDepthM && switchDepthM > currentDepthM && switchDepthM <= betterSetpointSwitchDepthM)) {
                    betterSetpointIdLocal = i;
                    betterSetpointSwitchDepthM = switchDepthM;
                }
            }
        }

        if (betterSetpointIdLocal) {
            betterSetpointId = betterSetpointIdLocal;
            /* During an air break the hint is muted. As base.c applies the auto setpoint only while this hint is set, this also stops
             * the automatic switch to the high setpoint. The hint is raised once per depth crossing: one that is consumed during a break
             * is not repeated, the back-to-high hint of the air break covers the return. */
            if (diveState->diveSettings.diveMode == DIVEMODE_CCR && diveState->diveSettings.setpoint[betterSetpointIdLocal].setpoint_cbar != diveState->lifeData.actualGas.setPoint_cbar
            		&& !airBreakMutesHints(diveState)) {
                diveState->warnings.betterSetpoint = 1;
            }
        }
    }

    return diveState->warnings.betterSetpoint;
}


/* hw 151030
 */
static int8_t check_helper_same_oxygen_and_helium_content(SGasLine * gas1, SGasLine * gas2)
{
	if(gas1->helium_percentage != gas2->helium_percentage)
		return 0;
	else
	if(gas1->oxygen_percentage != gas2->oxygen_percentage)
		return 0;
	else
		return 1;
}


static int8_t check_CNS(SDiveState * pDiveState)
{
	if(stateUsed->mode != MODE_DIVE)
	{
		pDiveState->warnings.cnsHigh = 0;
		return 0;
	}
	
	if(pDiveState->lifeData.cns >= (float)(settingsGetPointer()->CNS_max))
			pDiveState->warnings.cnsHigh = 1;
	else
			pDiveState->warnings.cnsHigh = 0;
	return pDiveState->warnings.cnsHigh;
}


static int8_t check_Battery(SDiveState * pDiveState)
{
	if((pDiveState->lifeData.battery_charge > 0) && (pDiveState->lifeData.battery_charge < 10))
		pDiveState->warnings.lowBattery = 1;
	else
		pDiveState->warnings.lowBattery = 0;
	
  return pDiveState->warnings.lowBattery;
}


static int8_t check_Deco(SDiveState * pDiveState)
{
	if(stateUsed->mode != MODE_DIVE)
	{
		pDiveState->warnings.decoMissed = 0;
		return 0;
	}

	uint8_t depthNext = decom_get_actual_deco_stop(pDiveState);
	
	if(!depthNext)
      pDiveState->warnings.decoMissed = 0;
	else
  if(pDiveState->lifeData.depth_meter + 0.1f < (float)depthNext)
      pDiveState->warnings.decoMissed = 1;
  else
      pDiveState->warnings.decoMissed = 0;
	
  return pDiveState->warnings.decoMissed;
}


static int8_t check_AscentRate(SDiveState * pDiveState)
{
	if(stateUsed->mode != MODE_DIVE)
	{
		pDiveState->warnings.ascentRateHigh = 0;
		return 0;
	}

	float warnAscentRateFloat;

	warnAscentRateFloat = (float)(settingsGetPointer()->ascent_MeterPerMinute_max);

	if(pDiveState->lifeData.ascent_rate_meter_per_min >= warnAscentRateFloat)
			pDiveState->warnings.ascentRateHigh = 1;
	else
			pDiveState->warnings.ascentRateHigh = 0;
	return pDiveState->warnings.ascentRateHigh;
}


static int8_t check_aGF(SDiveState * pDiveState)
{
	if(stateUsed->mode != MODE_DIVE)
	{
		pDiveState->warnings.aGf = 0;
		return 0;
	}

  pDiveState->warnings.aGf = 0;
  if(pDiveState->diveSettings.deco_type.ub.standard == GF_MODE)
  {
    if((pDiveState->diveSettings.gf_high != settingsGetPointer()->GF_high) || (pDiveState->diveSettings.gf_low != settingsGetPointer()->GF_low))
      pDiveState->warnings.aGf = 1;
  }
  return pDiveState->warnings.aGf;
}

#ifdef ENABLE_BOTTLE_SENSOR
static int8_t check_pressureSensor(SDiveState * pDiveState)
{
	int8_t ret = 0;
	if(pDiveState->lifeData.bottle_bar_age_MilliSeconds[pDiveState->lifeData.actualGas.GasIdInSettings] < 50)	/* we received a new value */
	{
		pDiveState->warnings.newPressure = stateUsed->lifeData.bottle_bar[stateUsed->lifeData.actualGas.GasIdInSettings];
		ret = 1;
	}
	else
	{
		pDiveState->warnings.newPressure = 0;
	}
	return ret;
}
#endif

#ifdef ENABLE_CO2_SUPPORT
static int8_t check_co2(SDiveState * pDiveState)
{
	if((pDiveState->mode != MODE_DIVE) || (settingsGetPointer()->co2_sensor_active == 0))
	{
		pDiveState->warnings.co2High = 0;
	}
	else
	{
		if(pDiveState->lifeData.CO2_data.CO2_ppm > CO2_ALARM_LEVEL_PPM)
		{
			pDiveState->warnings.co2High = 1;
		}
		else
		{
			pDiveState->warnings.co2High = 0;
		}
	}
	return pDiveState->warnings.co2High;
}
#endif

#ifdef HAVE_DEBUG_WARNINGS
static int8_t check_debug(SDiveState * pDiveState)
{
	uint8_t index = 0;

	pDiveState->warnings.debug = 0;

	if((settingsGetPointer()->ppo2sensors_source == O2_SENSOR_SOURCE_DIGITAL) || (settingsGetPointer()->ppo2sensors_source == O2_SENSOR_SOURCE_ANADIG))
	{
	    for(index=0; index<3; index++)
	    {
        	if(((pDiveState->lifeData.extIf_sensor_map[index] == SENSOR_DIGO2M) && (((SSensorDataDiveO2*)(stateUsed->lifeData.extIf_sensor_data[index]))->status & DVO2_FATAL_ERROR)))
        	{
        		pDiveState->warnings.debug = 1;
        	}
	    }
	}
	return pDiveState->warnings.debug;
}
#endif

#ifdef ENABLE_CAVEMODE
static int8_t check_gasBudget(SDiveState * pDiveState)
{
	static uint32_t notifyTick = 0;
	static uint32_t notificationDone = 0;
	uint8_t gasId = 0;
	uint8_t warningActive = 0;

    const SGasLine* pGasLine;
	pDiveState->warnings.lowGasBudget = 0;

	if(!caveMode_isOff())
	{
		if(notifyTick != 0)
		{
			pDiveState->warnings.lowGasBudget = 1;
			if(time_elapsed_ms(notifyTick, HAL_GetTick()) > 10000)
			{
				notificationDone = 1;
				notifyTick = 0;
			}
		}
		else
		{
			pGasLine = settingsGetPointer()->gas;
			for(gasId=1; gasId<=NUM_GASES; gasId++)
			{
				if(stateUsed->lifeData.gasDemand_Ltr[gasId] > pGasLine[gasId].bottle_id_bar * pGasLine[gasId].bottle_size_liter)
				{
					warningActive = 1;
					break;
				}
			}
			if(warningActive)
			{
				if(notificationDone == 0)
				{
					pDiveState->warnings.lowGasBudget = 1;
					notifyTick = HAL_GetTick();
				}
			}
			else
			{
				notificationDone = 0;
			}
		}
	}
	return pDiveState->warnings.lowGasBudget;
}
#endif

uint8_t debounce_warning_fallback(uint16_t debounceStepms)
{
	uint8_t retVal = 0;

	debounceFallbackTimeMS += debounceStepms;
	if(debounceFallbackTimeMS > DEBOUNCE_FALLBACK_TIME_MS)
	{
		debounceFallbackTimeMS = DEBOUNCE_FALLBACK_TIME_MS;
		retVal = 1;
	}
	return retVal;
}
void reset_debounce_warning_fallback()
{
	debounceFallbackTimeMS = 0;
}
/************************ (C) COPYRIGHT heinrichs weikamp *****END OF FILE****/

