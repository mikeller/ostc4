/*
 * Host test of the air break integration in the dive mode.
 *
 * Compiles the real Discovery/Src/check_warning.c and runs check_warning2()
 * once per simulated second against stubs of the surrounding firmware. This
 * covers the glue between the dive state and the air break module: the inputs,
 * the choice of the break and back-to-high targets, the published hint and
 * accessors, the muting of the better gas / better setpoint hints, the resets,
 * and that the deco planner (which calls check_warning2() on its own state)
 * is not affected.
 *
 * What the stubs replace: settings, the deco information (stop pending or not),
 * the gas / setpoint switch (setActualGas_DM() and the gas menu routine record
 * the call and update the actual gas like the firmware does) and the
 * sensor, battery and deco helpers that check_warning.c calls for other
 * warnings. Timing, the display and the hardware are not covered.
 *
 * Usage:
 *   test_air_break_dive    run the checks (exit status 1 on failure)
 */

#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "data_central.h"
#include "data_exchange.h"
#include "settings.h"
#include "check_warning.h"
#include "air_break.h"

#define MIN				(60u)

static unsigned checks = 0;
static unsigned failures = 0;

#define CHECK(cond, ...) \
	do { \
		checks++; \
		if(!(cond)) \
		{ \
			failures++; \
			printf("FAIL %s:%d: %s: ", __FILE__, __LINE__, #cond); \
			printf(__VA_ARGS__); \
			printf("\n"); \
		} \
	} while(0)

/* Stubs of the firmware ----------------------------------------------------------*/

static SSettings settings;
static SDiveState stateReal;
SDiveState stateSim;
const SDiveState *stateUsed = &stateReal;
SDiveState *stateUsedWrite = &stateReal;

static SDecoinfo decoInfo;
static uint8_t stubStopDepthM;				/* next deco stop, 0 = none */

static unsigned gasSwitchCalls;				/* calls of the gas menu routine */
static unsigned setpointSwitchCalls;		/* calls of setActualGas_DM() */
static uint8_t lastGasLine;
static uint8_t lastDmGasId;
static uint8_t lastDmSetpoint;

SSettings *settingsGetPointer(void) { return &settings; }
const SDecoinfo *getDecoInfo(void) { return &decoInfo; }
uint32_t HAL_GetTick(void) { return 0; }
uint32_t time_elapsed_ms(uint32_t a, uint32_t b) { return b - a; }
uint8_t calc_MOD(uint8_t gasId) { (void)gasId; return 0; }
uint8_t decom_get_actual_deco_stop(SDiveState *s) { (void)s; return 0; }
float get_HUD_battery_voltage_V(void) { return 1.0f; }
void test_O2_sensor_values_outOfBounds(int8_t *a, int8_t *b, int8_t *c) { *a = 0; *b = 0; *c = 0; }
uint8_t isLoopMode(uint8_t mode) { return (mode == DIVEMODE_CCR) || (mode == DIVEMODE_PSCR); }

void tHome_findNextStop(const uint16_t *list, uint8_t *depthOutMeter, uint16_t *lengthOutSeconds)
{
	(void)list;
	*depthOutMeter = stubStopDepthM;
	*lengthOutSeconds = stubStopDepthM ? 60 : 0;
}

/* like setActualGas() of the firmware, for the gas table of the state in use */
static void applyActualGas(SLifeData *life, uint8_t gasId, uint8_t setpoint_cbar)
{
	const SGasLine *g = &stateUsed->diveSettings.gas[gasId];

	life->actualGas.GasIdInSettings = gasId;
	life->actualGas.helium_percentage = g->helium_percentage;
	life->actualGas.nitrogen_percentage = (uint8_t)(100 - g->oxygen_percentage - g->helium_percentage);
	life->actualGas.setPoint_cbar = setpoint_cbar;
	if(isLoopMode(stateUsed->diveSettings.diveMode) && (gasId > NUM_OFFSET_DILUENT))
	{
		life->lastDiluent_GasIdInSettings = gasId;
		life->lastSetpointChangeDepthM = life->depth_meter;
	}
}

void setActualGas_DM(SLifeData *life, uint8_t gasId, uint8_t setpoint_cbar)
{
	setpointSwitchCalls++;
	lastDmGasId = gasId;
	lastDmSetpoint = setpoint_cbar;
	applyActualGas(life, gasId, setpoint_cbar);
}

void openEdit_DiveGasSelect_Subroutine(uint8_t line, uint8_t ccr)
{
	gasSwitchCalls++;
	lastGasLine = line;
	stateUsedWrite->diveSettings.gas[line + (ccr ? NUM_OFFSET_DILUENT : 0)].note.ub.active = 1;
	setActualGas_DM(&stateUsedWrite->lifeData, (uint8_t)(line + (ccr ? NUM_OFFSET_DILUENT : 0)), ccr ? stateUsed->lifeData.actualGas.setPoint_cbar : 0);
	setpointSwitchCalls--;						/* counted as a gas switch only */
}

/* Rig ------------------------------------------------------------------------------*/

static void setGas(SDiveState *s, uint8_t id, uint8_t o2, uint8_t he, uint8_t active, uint8_t deco, uint8_t decoDepth)
{
	s->diveSettings.gas[id].oxygen_percentage = o2;
	s->diveSettings.gas[id].helium_percentage = he;
	s->diveSettings.gas[id].note.ub.active = active;
	s->diveSettings.gas[id].note.ub.deco = deco;
	s->diveSettings.gas[id].depth_meter = decoDepth;
}

static void setDepth(SDiveState *s, float depth_m)
{
	s->lifeData.depth_meter = depth_m;
	s->lifeData.pressure_ambient_bar = 1.0f + depth_m / 10.0f;
	if(depth_m > s->lifeData.max_depth_meter)
	{
		s->lifeData.max_depth_meter = depth_m;
	}
}

/* Common start: a dive of 40 minutes at 6 m, nothing configured yet. Settings default. */
static void rigReset(SDiveState *s)
{
	/* end any regime left by the previous case: the module keeps its state in check_warning.c */
	settings.airBreak.enable = 0;
	check_warning2(stateUsedWrite);

	memset(&settings, 0, sizeof(settings));
	memset(&decoInfo, 0, sizeof(decoInfo));
	memset(&stateReal, 0, sizeof(stateReal));
	memset(&stateSim, 0, sizeof(stateSim));
	stateUsed = stateUsedWrite = s;
	stubStopDepthM = 0;
	gasSwitchCalls = 0;
	setpointSwitchCalls = 0;

	settings.ppO2_min = 16;
	settings.ppO2_max_deco = 160;
	settings.ppO2_max_std = 140;
	settings.CNS_max = 100;
	settings.ascent_MeterPerMinute_max = 10;
	settings.warningBuzzer = 0;
	airBreak_cfgDefaults(&settings.airBreak);
	settings.airBreak.enable = 1;

	s->mode = MODE_DIVE;
	s->lifeData.pressure_surface_bar = 1.0f;
	s->lifeData.max_depth_meter = 30.0f;		/* deco gases are in use (left max depth) */
	s->lifeData.dive_time_seconds = 40 * MIN;
	s->lifeData.cns = 50.0f;
	s->lifeData.ppO2 = 1.0f;
	setDepth(s, 6.0f);
	stubStopDepthM = 6;
}

/* One check cycle per simulated second on the state in use. */
static void run(SDiveState *s, uint32_t seconds)
{
	uint32_t i;

	for(i = 0; i < seconds; i++)
	{
		s->lifeData.dive_time_seconds++;
		check_warning2(stateUsedWrite);
	}
}

static void rigOc(SDiveState *s)
{
	rigReset(s);
	s->diveSettings.diveMode = DIVEMODE_OC;
	settings.dive_mode = DIVEMODE_OC;
	setGas(s, 1, 21, 0, 1, 0, 0);				/* air, bottom gas */
	setGas(s, 2, 100, 0, 1, 1, 6);				/* O2, deco gas at 6 m */
	applyActualGas(&s->lifeData, 2, 0);
}

static void rigCcr(SDiveState *s, bool autoSetpoint)
{
	rigReset(s);
	s->diveSettings.diveMode = DIVEMODE_CCR;
	s->diveSettings.CCR_Mode = CCRMODE_FixedSetpoint;
	s->diveSettings.ccrOption = 1;
	settings.dive_mode = DIVEMODE_CCR;
	settings.CCR_Mode = CCRMODE_FixedSetpoint;
	settings.autoSetpoint = autoSetpoint;
	setGas(s, NUM_OFFSET_DILUENT + 1, 21, 0, 1, 0, 0);	/* air diluent */
	applyActualGas(&s->lifeData, NUM_OFFSET_DILUENT + 1, 130);
	if(autoSetpoint)
	{
		s->diveSettings.setpoint[SETPOINT_INDEX_AUTO_LOW].setpoint_cbar = 70;
		s->diveSettings.setpoint[SETPOINT_INDEX_AUTO_LOW].depth_meter = 20;
		s->diveSettings.setpoint[SETPOINT_INDEX_AUTO_HIGH].setpoint_cbar = 130;
		s->diveSettings.setpoint[SETPOINT_INDEX_AUTO_HIGH].depth_meter = 25;
		s->diveSettings.setpoint[SETPOINT_INDEX_AUTO_DECO].setpoint_cbar = 100;
		s->diveSettings.setpoint[SETPOINT_INDEX_AUTO_DECO].note.ub.active = 1;
	}
}

/* Open circuit ------------------------------------------------------------------------*/

static void testOcCycle(SDiveState *s, const char *label)
{
	rigOc(s);

	/* below the trigger: nothing */
	run(s, 60);
	CHECK(s->warnings.airBreak == WARNING_AIR_BREAK_NONE && actualAirBreakHint() == WARNING_AIR_BREAK_NONE, "%s: no hint below the trigger", label);
	CHECK(s->warnings.betterGas == 0 && s->warnings.numWarnings == 0, "%s: no warning at all: %d", label, s->warnings.numWarnings);

	/* CNS reaches the trigger during a deco obligation: break due with air */
	s->lifeData.cns = 81.0f;
	run(s, 1);
	CHECK(s->warnings.airBreak == WARNING_AIR_BREAK_BREAK, "%s: break due: %d", label, s->warnings.airBreak);
	CHECK(actualAirBreakHint() == WARNING_AIR_BREAK_BREAK, "%s: accessor kind", label);
	CHECK(actualAirBreakGasId() == 1, "%s: candidate is air: %u", label, actualAirBreakGasId());
	CHECK(actualAirBreakSetpointCbar() == 0, "%s: no setpoint in OC", label);
	CHECK(s->warnings.numWarnings == 1, "%s: the hint counts as a warning: %d", label, s->warnings.numWarnings);
	CHECK(s->warnings.betterGas == 0, "%s: current gas is the better gas", label);
	CHECK(!actualAirBreakOnBreak(NULL), "%s: not on the break while it is due", label);
	CHECK(airBreak_canSwitch(), "%s: the switch can be confirmed", label);

	/* switch to air via the gas menu path */
	CHECK(airBreak_applySwitch(), "%s: switch applied", label);
	CHECK(gasSwitchCalls == 1 && lastGasLine == 1, "%s: gas menu routine called for gas 1: %u %u", label, gasSwitchCalls, lastGasLine);
	CHECK(s->lifeData.actualGas.GasIdInSettings == 1, "%s: on air", label);

	/* on the break: the better gas hint for O2 is muted, no air break hint */
	run(s, 1);
	CHECK(s->warnings.airBreak == WARNING_AIR_BREAK_NONE && actualAirBreakGasId() == 0, "%s: no hint on the break", label);
	CHECK(s->warnings.betterGas == 0 && s->warnings.numWarnings == 0, "%s: better gas muted: %d %d", label, s->warnings.betterGas, s->warnings.numWarnings);
	CHECK(actualBetterGasId() == 2, "%s: the better gas itself is still computed", label);
	CHECK(!airBreak_applySwitch(), "%s: nothing to switch without a hint", label);
	CHECK(!airBreak_canSwitch(), "%s: nothing to confirm without a hint", label);
	{
		uint32_t remaining = 0;

		CHECK(actualAirBreakOnBreak(&remaining) && remaining >= 5 * MIN - 2 && remaining <= 5 * MIN, "%s: on the break, remaining low time: %u", label, (unsigned)remaining);
	}

	run(s, 4 * MIN + 40);
	{
		uint32_t remaining = 0;

		CHECK(actualAirBreakOnBreak(&remaining) && remaining >= 18 && remaining <= 22, "%s: 20 s left: %u", label, (unsigned)remaining);
	}
	CHECK(s->warnings.airBreak == WARNING_AIR_BREAK_NONE && s->warnings.betterGas == 0, "%s: still on the break at 4:40", label);

	/* low time complete: back due with O2 (remembered gas) */
	run(s, 30);
	CHECK(s->warnings.airBreak == WARNING_AIR_BREAK_BACK, "%s: back due: %d", label, s->warnings.airBreak);
	CHECK(actualAirBreakGasId() == 2, "%s: back to O2: %u", label, actualAirBreakGasId());
	CHECK(s->warnings.betterGas == 1, "%s: the better gas hint is no longer muted", label);
	CHECK(!actualAirBreakOnBreak(NULL) && airBreak_canSwitch(), "%s: back due: off the break, switch possible", label);
	CHECK(s->warnings.numWarnings == 2, "%s: both hints count: %d", label, s->warnings.numWarnings);

	CHECK(airBreak_applySwitch(), "%s: back switch applied", label);
	CHECK(gasSwitchCalls == 2 && lastGasLine == 2, "%s: gas menu routine called for gas 2", label);
	run(s, 1);
	CHECK(s->warnings.airBreak == WARNING_AIR_BREAK_NONE && s->warnings.betterGas == 0, "%s: back on O2", label);

	/* next break is due highMinutes later */
	run(s, 24 * MIN);
	CHECK(s->warnings.airBreak == WARNING_AIR_BREAK_NONE, "%s: not yet due at 24:00", label);
	run(s, 1 * MIN + 10);
	CHECK(s->warnings.airBreak == WARNING_AIR_BREAK_BREAK && actualAirBreakGasId() == 1, "%s: next break due after 25 min", label);
}

static void testOcDisabled(void)
{
	/* the same dive with the feature off (default): the better gas hint is shown on air, nothing else */
	rigOc(&stateReal);
	settings.airBreak.enable = 0;
	stateReal.lifeData.cns = 99.0f;
	run(&stateReal, 60);
	CHECK(stateReal.warnings.betterGas == 0 && stateReal.warnings.airBreak == 0, "disabled: on O2 without hints");
	applyActualGas(&stateReal.lifeData, 1, 0);
	run(&stateReal, 10 * MIN);
	CHECK(stateReal.warnings.betterGas == 1, "disabled: better gas shown on air");
	CHECK(stateReal.warnings.airBreak == 0 && actualAirBreakHint() == WARNING_AIR_BREAK_NONE, "disabled: no air break hint");
	CHECK(stateReal.warnings.numWarnings == 1, "disabled: one warning: %d", stateReal.warnings.numWarnings);
	CHECK(!airBreak_applySwitch(), "disabled: nothing to apply");
	CHECK(gasSwitchCalls == 0, "disabled: no switch");

	/* enabled on air with the same CNS: the better gas hint is muted only once the regime runs */
	settings.airBreak.enable = 1;
	run(&stateReal, 1);
	CHECK(stateReal.warnings.betterGas == 0, "enabled: muted on a break");
}

static void testOcCandidates(void)
{
	/* a travel / back gas is carried as well: EAN32 (50 cbar at 6 m) is closer to the 0.5 target than air (33 cbar) */
	rigOc(&stateReal);
	setGas(&stateReal, 3, 32, 0, 1, 0, 0);
	stateReal.lifeData.cns = 85.0f;
	run(&stateReal, 1);
	CHECK(stateReal.warnings.airBreak == WARNING_AIR_BREAK_BREAK && actualAirBreakGasId() == 3, "closest gas to the target: %u", actualAirBreakGasId());

	/* an inactive gas is not a candidate */
	stateReal.diveSettings.gas[3].note.ub.active = 0;
	run(&stateReal, 1);
	CHECK(actualAirBreakGasId() == 1, "inactive gas skipped: %u", actualAirBreakGasId());

	/* no gas in the band: no hint, nothing muted, no crash */
	rigOc(&stateReal);
	stateReal.diveSettings.gas[1].note.ub.active = 0;
	stateReal.lifeData.cns = 85.0f;
	run(&stateReal, 10 * MIN);
	CHECK(stateReal.warnings.airBreak == WARNING_AIR_BREAK_NONE && actualAirBreakGasId() == 0, "no candidate: no hint");
	CHECK(stateReal.warnings.numWarnings == 0, "no candidate: no warning: %d", stateReal.warnings.numWarnings);
	CHECK(!airBreak_applySwitch(), "no candidate: nothing to apply");
}

static void testOcBackTarget(void)
{
	/* a break that was started from the first gas: the remembered gas is used only if still sensible */
	rigOc(&stateReal);
	setGas(&stateReal, 3, 50, 0, 1, 1, 21);		/* EAN50 deco gas at 21 m */
	stateReal.lifeData.cns = 85.0f;
	applyActualGas(&stateReal.lifeData, 1, 0);	/* on air from the start: nothing high to remember */
	run(&stateReal, 1);
	CHECK(stateReal.warnings.airBreak == WARNING_AIR_BREAK_NONE, "the diver is on the break already");
	run(&stateReal, 5 * MIN + 10);
	CHECK(stateReal.warnings.airBreak == WARNING_AIR_BREAK_BACK, "back due");
	CHECK(actualAirBreakGasId() == 2, "no remembered gas: the better gas for the depth (O2 at 6 m): %u", actualAirBreakGasId());

	/* a remembered gas above ppO2_max_deco is not used */
	rigOc(&stateReal);
	stateReal.lifeData.cns = 85.0f;
	settings.ppO2_max_deco = 140;				/* O2 at 6 m is 155 cbar */
	setGas(&stateReal, 3, 50, 0, 1, 1, 9);
	stateReal.diveSettings.gas[2].depth_meter = 3;	/* O2 is no longer the deco gas for 6 m */
	run(&stateReal, 1);						/* on O2 (remembered) when the break becomes due */
	applyActualGas(&stateReal.lifeData, 1, 0);
	run(&stateReal, 5 * MIN + 10);
	CHECK(stateReal.warnings.airBreak == WARNING_AIR_BREAK_BACK, "back due");
	CHECK(actualAirBreakGasId() == 3, "remembered O2 above the limit: the better gas (EAN50 at 6 m): %u", actualAirBreakGasId());
}

/* Loop -------------------------------------------------------------------------------------*/

static void testCcrAuto(void)
{
	SDiveState *s = &stateReal;

	rigCcr(s, true);
	run(s, 30);
	CHECK(s->warnings.airBreak == 0 && s->warnings.numWarnings == 0, "below the trigger: nothing");

	s->lifeData.cns = 82.0f;
	run(s, 1);
	CHECK(s->warnings.airBreak == WARNING_AIR_BREAK_BREAK, "break due");
	CHECK(actualAirBreakSetpointCbar() == 70 && actualAirBreakGasId() == 0, "candidate is the low setpoint closest to the target: %u", actualAirBreakSetpointCbar());

	CHECK(airBreak_canSwitch(), "fixed setpoint: the switch can be confirmed");

	/* lowering the setpoint starts the break */
	CHECK(airBreak_applySwitch(), "setpoint switch applied");
	CHECK(setpointSwitchCalls == 1 && lastDmSetpoint == 70 && lastDmGasId == NUM_OFFSET_DILUENT + 1, "setActualGas_DM called: %u %u %u", setpointSwitchCalls, lastDmSetpoint, lastDmGasId);
	run(s, 1);
	CHECK(s->warnings.airBreak == 0 && actualAirBreakSetpointCbar() == 0, "on the break: no hint");

	/* the automatic switch to the deco setpoint is a better setpoint hint: muted during the break */
	s->lifeData.lastSetpointChangeDepthM = 20.0f;
	s->lifeData.setpointDecoActivated = false;
	run(s, 1);
	CHECK(s->warnings.betterSetpoint == 0, "better setpoint muted on the break (so base.c does not auto-apply it)");
	CHECK(s->lifeData.actualGas.setPoint_cbar == 70, "setpoint stays low");

	/* back due to the remembered high setpoint */
	run(s, 6 * MIN);
	CHECK(s->warnings.airBreak == WARNING_AIR_BREAK_BACK, "back due: %d", s->warnings.airBreak);
	CHECK(actualAirBreakSetpointCbar() == 130, "back to the remembered setpoint: %u", actualAirBreakSetpointCbar());
	CHECK(airBreak_applySwitch() && lastDmSetpoint == 130, "back applied");
	run(s, 1);
	CHECK(s->warnings.airBreak == 0, "back on high");
}

static void testCcrDisabled(void)
{
	SDiveState *s = &stateReal;

	/* the same situation with the feature off (default): the better setpoint hint is shown as before */
	rigCcr(s, true);
	settings.airBreak.enable = 0;
	s->lifeData.cns = 99.0f;
	applyActualGas(&s->lifeData, NUM_OFFSET_DILUENT + 1, 70);
	s->lifeData.lastSetpointChangeDepthM = 20.0f;
	s->lifeData.setpointDecoActivated = false;
	run(s, 1);
	CHECK(s->warnings.betterSetpoint == 1, "feature off: better setpoint hint unchanged");
	CHECK(s->warnings.airBreak == 0 && s->warnings.numWarnings == 1, "feature off: no air break hint: %d", s->warnings.numWarnings);
	CHECK(!airBreak_applySwitch() && setpointSwitchCalls == 0, "feature off: nothing to apply");
}

static void testCcrBackTargetWithoutRemembered(void)
{
	SDiveState *s = &stateReal;

	/* started on the low setpoint: back to the deco setpoint (auto setpoint, deco active) */
	rigCcr(s, true);
	applyActualGas(&s->lifeData, NUM_OFFSET_DILUENT + 1, 70);
	s->lifeData.lastSetpointChangeDepthM = s->lifeData.depth_meter;
	s->lifeData.cns = 85.0f;
	run(s, 5 * MIN + 10);
	CHECK(s->warnings.airBreak == WARNING_AIR_BREAK_BACK && actualAirBreakSetpointCbar() == 100, "deco setpoint: %u", actualAirBreakSetpointCbar());

	/* no deco setpoint: the high setpoint */
	rigCcr(s, true);
	s->diveSettings.setpoint[SETPOINT_INDEX_AUTO_DECO].note.ub.active = 0;
	applyActualGas(&s->lifeData, NUM_OFFSET_DILUENT + 1, 70);
	s->lifeData.lastSetpointChangeDepthM = s->lifeData.depth_meter;
	s->lifeData.cns = 85.0f;
	run(s, 5 * MIN + 10);
	CHECK(s->warnings.airBreak == WARNING_AIR_BREAK_BACK && actualAirBreakSetpointCbar() == 130, "high setpoint: %u", actualAirBreakSetpointCbar());
}

static void testCcrManual(void)
{
	SDiveState *s = &stateReal;

	rigCcr(s, false);
	s->diveSettings.setpoint[1].setpoint_cbar = 130;
	s->diveSettings.setpoint[2].setpoint_cbar = 50;
	s->diveSettings.setpoint[3].setpoint_cbar = 100;
	s->lifeData.lastSetpointChangeDepthM = s->lifeData.depth_meter;
	s->lifeData.cns = 85.0f;
	run(s, 1);
	CHECK(s->warnings.airBreak == WARNING_AIR_BREAK_BREAK && actualAirBreakSetpointCbar() == 50, "manual setpoints: closest to the target: %u", actualAirBreakSetpointCbar());

	/* a rich diluent at depth keeps the effective ppO2 above the band: no candidate (air at 30 m is 83 cbar) */
	rigCcr(s, false);
	s->diveSettings.setpoint[1].setpoint_cbar = 130;
	s->diveSettings.setpoint[2].setpoint_cbar = 50;
	setDepth(s, 30.0f);
	s->lifeData.lastSetpointChangeDepthM = s->lifeData.depth_meter;
	s->lifeData.cns = 85.0f;
	run(s, 10);
	CHECK(s->warnings.airBreak == 0 && actualAirBreakSetpointCbar() == 0, "diluent ppO2 above the band: no candidate");
}

static void testCcrNoCandidate(void)
{
	SDiveState *s = &stateReal;

	/* only 1.3 / 1.0 configured: no hint, nothing muted, no crash */
	rigCcr(s, false);
	s->diveSettings.setpoint[1].setpoint_cbar = 130;
	s->diveSettings.setpoint[2].setpoint_cbar = 100;
	s->lifeData.lastSetpointChangeDepthM = s->lifeData.depth_meter;
	s->lifeData.cns = 90.0f;
	run(s, 10 * MIN);
	CHECK(s->warnings.airBreak == 0 && actualAirBreakHint() == 0 && actualAirBreakSetpointCbar() == 0, "no hint");
	CHECK(s->warnings.numWarnings == 0, "no warning: %d", s->warnings.numWarnings);
	CHECK(!airBreak_applySwitch(), "nothing to apply");

	/* auto setpoint with 1.3 / 1.0 / 1.0 */
	rigCcr(s, true);
	s->diveSettings.setpoint[SETPOINT_INDEX_AUTO_LOW].setpoint_cbar = 100;
	s->lifeData.lastSetpointChangeDepthM = s->lifeData.depth_meter;
	s->lifeData.cns = 90.0f;
	run(s, 10);
	CHECK(s->warnings.airBreak == 0, "auto: no hint");
	/* the deco setpoint hint still works */
	s->lifeData.lastSetpointChangeDepthM = 20.0f;
	s->lifeData.setpointDecoActivated = false;
	run(s, 1);
	CHECK(s->warnings.betterSetpoint == 1, "better setpoint not muted without a break");
}

static void testCcrSensorMode(void)
{
	SDiveState *s = &stateReal;

	/* eCCR in sensor mode: actualGas.setPoint_cbar is the measured ppO2 */
	rigCcr(s, false);
	s->diveSettings.CCR_Mode = CCRMODE_Sensors;
	s->diveSettings.setpoint[1].setpoint_cbar = 130;
	s->diveSettings.setpoint[2].setpoint_cbar = 50;
	s->lifeData.lastSetpointChangeDepthM = s->lifeData.depth_meter;
	s->lifeData.cns = 85.0f;
	run(s, 1);
	CHECK(s->warnings.airBreak == WARNING_AIR_BREAK_BREAK && actualAirBreakSetpointCbar() == 50, "hint in sensor mode");
	CHECK(!airBreak_applySwitch() && setpointSwitchCalls == 0, "no setpoint switch in sensor mode");
	CHECK(!airBreak_canSwitch(), "sensor mode: the quick confirmation is not offered");

	/* the loop reaches the low ppO2 */
	s->lifeData.actualGas.setPoint_cbar = 52;
	run(s, 1);
	CHECK(s->warnings.airBreak == 0, "on the break once the measured ppO2 is low");

	/* sensors out: unknown counts as high, the break is not counted */
	rigCcr(s, false);
	s->diveSettings.CCR_Mode = CCRMODE_Sensors;
	s->diveSettings.setpoint[1].setpoint_cbar = 130;
	s->diveSettings.setpoint[2].setpoint_cbar = 50;
	s->lifeData.lastSetpointChangeDepthM = s->lifeData.depth_meter;
	s->lifeData.cns = 85.0f;
	s->lifeData.actualGas.setPoint_cbar = 0;
	run(s, 10);
	CHECK(s->warnings.airBreak == WARNING_AIR_BREAK_BREAK, "an unknown ppO2 is not taken as a break");
}

/* Resets and exclusions ----------------------------------------------------------------------*/

static void testResets(void)
{
	SDiveState *s = &stateReal;

	/* deco obligation ends: regime ends; hints and muting follow */
	rigOc(s);
	s->lifeData.cns = 85.0f;
	run(s, 1);
	airBreak_applySwitch();
	run(s, 2 * MIN);
	CHECK(s->warnings.betterGas == 0, "muted during the break");
	stubStopDepthM = 0;
	run(s, 1);
	CHECK(s->warnings.betterGas == 1 && s->warnings.airBreak == 0, "obligation ended: better gas shown again");
	/* obligation back (CNS still above the trigger): a new regime owes a full break */
	stubStopDepthM = 6;
	run(s, 1);
	CHECK(s->warnings.betterGas == 0, "new regime: on air = on break");
	run(s, 4 * MIN);
	CHECK(s->warnings.airBreak == 0, "no back hint after only 4 min of the new break");
	run(s, 70);
	CHECK(s->warnings.airBreak == WARNING_AIR_BREAK_BACK, "back after the full time of the new break");

	/* surfacing: everything cleared */
	s->mode = MODE_SURFACE;
	run(s, 1);
	CHECK(s->warnings.airBreak == 0 && actualAirBreakHint() == 0 && actualAirBreakGasId() == 0 && actualAirBreakSetpointCbar() == 0, "surface: cleared");
	s->mode = MODE_DIVE;
	run(s, 1);
	CHECK(s->warnings.airBreak == 0, "a new dive on air starts a new regime: on break, no hint: %d", s->warnings.airBreak);
	run(s, 2 * MIN);
	CHECK(s->warnings.airBreak == 0, "not back due after 2 min");

	/* feature switched off during the dive */
	settings.airBreak.enable = 0;
	run(s, 1);
	CHECK(s->warnings.airBreak == 0 && s->warnings.betterGas == 1, "off: hints as before");
	settings.airBreak.enable = 1;

	/* switch between real dive and simulator: the regime restarts */
	rigOc(&stateReal);
	stateReal.lifeData.cns = 85.0f;
	applyActualGas(&stateReal.lifeData, 1, 0);
	run(&stateReal, 5 * MIN - 10);
	CHECK(stateReal.warnings.airBreak == 0, "real: still on the break at 4:50");
	memcpy(&stateSim, &stateReal, sizeof(stateSim));
	stateUsed = stateUsedWrite = &stateSim;
	run(&stateSim, 30);
	CHECK(stateSim.warnings.airBreak == 0, "simulator: a fresh regime, the time of the real dive is not carried over");
	run(&stateSim, 5 * MIN);
	CHECK(stateSim.warnings.airBreak == WARNING_AIR_BREAK_BACK, "simulator: back due after its own full break");
	stateUsed = stateUsedWrite = &stateReal;
	stateReal.lifeData.dive_time_seconds += 1;
	check_warning2(stateUsedWrite);
	CHECK(stateReal.warnings.airBreak == 0, "back to the real dive: restarted, on its break");
}

static void testExcludedModes(void)
{
	SDiveState *s = &stateReal;
	uint8_t modes[] = { DIVEMODE_Gauge, DIVEMODE_Apnea, DIVEMODE_PSCR };
	unsigned i;

	for(i = 0; i < sizeof(modes); i++)
	{
		rigOc(s);
		s->diveSettings.diveMode = modes[i];
		s->lifeData.cns = 95.0f;
		run(s, 10);
		CHECK(s->warnings.airBreak == 0 && actualAirBreakHint() == 0, "mode %u: no hint", modes[i]);
	}

	/* bailout from a loop runs with diveMode OC: OC gases are the candidates */
	rigCcr(s, true);
	setGas(s, 1, 21, 0, 1, 0, 0);
	setGas(s, 2, 100, 0, 1, 1, 6);
	s->diveSettings.diveMode = DIVEMODE_OC;
	applyActualGas(&s->lifeData, 2, 0);
	s->lifeData.cns = 85.0f;
	run(s, 1);
	CHECK(s->warnings.airBreak == WARNING_AIR_BREAK_BREAK && actualAirBreakGasId() == 1 && actualAirBreakSetpointCbar() == 0, "bailout: OC candidate");
}

static void testPlanner(void)
{
	/* A real dive is on a break (better gas muted). The planner calls check_warning2() on stateSim while stateUsed is the real state. */
	rigOc(&stateReal);
	stateReal.lifeData.cns = 85.0f;
	run(&stateReal, 1);
	airBreak_applySwitch();
	run(&stateReal, 2 * MIN);
	CHECK(stateReal.warnings.betterGas == 0, "real dive on a break");
	{
		uint8_t hint = actualAirBreakHint();
		uint8_t gas = actualAirBreakGasId();

		/* planner state: air as the current gas at 6 m with O2 as the better deco gas, a high CNS and a stop pending */
		stateSim.mode = MODE_DIVE;
		stateSim.diveSettings = stateReal.diveSettings;
		stateSim.lifeData = stateReal.lifeData;
		stateSim.lifeData.cns = 99.0f;
		stateSim.lifeData.dive_time_seconds = 100;
		stateSim.lifeData.actualGas = stateReal.lifeData.actualGas;
		check_warning2(&stateSim);
		CHECK(stateSim.warnings.airBreak == 0, "planner: no air break hint");
		CHECK(stateSim.warnings.betterGas == 1, "planner: the better gas hint is not muted by the dive in progress");
		CHECK(actualAirBreakHint() == hint && actualAirBreakGasId() == gas, "planner: published hint unchanged");
		stateReal.lifeData.dive_time_seconds += 1;
		check_warning2(&stateReal);
		CHECK(stateReal.warnings.betterGas == 0, "planner: the real regime was not disturbed");
	}

	/* planner at the surface (the normal case): stateUsed real, mode surface; nothing happens at all */
	rigOc(&stateReal);
	stateReal.mode = MODE_SURFACE;
	memset(&stateSim, 0, sizeof(stateSim));
	stateSim.mode = MODE_DIVE;
	stateSim.diveSettings = stateReal.diveSettings;
	stateSim.lifeData = stateReal.lifeData;
	stateSim.lifeData.cns = 99.0f;
	{
		SWarnings before;
		int i;

		for(i = 0; i < 3000; i++)
		{
			stateSim.lifeData.dive_time_seconds++;
			check_warning2(&stateSim);
		}
		before = stateSim.warnings;
		CHECK(before.airBreak == 0 && actualAirBreakHint() == 0, "planner at the surface: no hint after 50 min");
	}
}

int main(void)
{
	testOcCycle(&stateReal, "real");
	testOcCycle(&stateSim, "simulator");
	testOcDisabled();
	testOcCandidates();
	testOcBackTarget();
	testCcrAuto();
	testCcrDisabled();
	testCcrBackTargetWithoutRemembered();
	testCcrManual();
	testCcrNoCandidate();
	testCcrSensorMode();
	testResets();
	testExcludedModes();
	testPlanner();

	printf("%u checks, %u failures\n", checks, failures);
	return (failures == 0) ? 0 : 1;
}
