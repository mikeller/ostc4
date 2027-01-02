/*
 * Host test of the air break regime (Discovery/Src/air_break.c).
 *
 * Covers the configuration (defaults, sanitising), the choice of the break
 * candidate and the state machine: trigger, full cycle, early exit from a
 * break, voluntary break during the high period, reset, and the handling of
 * time steps backwards and forwards.
 *
 * Usage:
 *   test_air_break    run the checks (exit status 1 on failure)
 */

#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "air_break.h"

#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))

#define HIGH_PPO2		(130u)		/* [cbar] a typical setpoint on the high period */
#define LOW_PPO2		(50u)		/* [cbar] the default low target */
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

/* Test driver -------------------------------------------------------------------*/

typedef struct
{
	SAirBreak ab;
	SAirBreakCfg cfg;
	SAirBreakInput in;
} Rig;

static void rigInit(Rig *r)
{
	airBreak_cfgDefaults(&r->cfg);
	r->cfg.enable = 1;
	airBreak_reset(&r->ab);
	memset(&r->in, 0, sizeof(r->in));
	r->in.inDive = true;
	r->in.decoObligation = true;
	r->in.cns_pct = 85.0f;
	r->in.currentPpO2_cbar = HIGH_PPO2;
	r->in.lowAvailable = true;
}

static void rigStep(Rig *r)
{
	airBreak_update(&r->ab, &r->cfg, &r->in);
}

/* Advance the dive time to now_s and update once. */
static void rigAt(Rig *r, uint32_t now_s)
{
	r->in.now_s = now_s;
	rigStep(r);
}

/* Advance by duration_s in steps of 10 s (the last step may be shorter). */
static void rigRun(Rig *r, uint32_t duration_s)
{
	uint32_t end = r->in.now_s + duration_s;

	while(r->in.now_s < end)
	{
		uint32_t next = r->in.now_s + 10u;

		rigAt(r, (next > end) ? end : next);
	}
}

/* Get a rig to AB_BREAK_DUE at t = 100 s, on the high ppO2. */
static void rigDue(Rig *r)
{
	rigInit(r);
	rigAt(r, 100);
}

/* Get a rig to AB_ON_BREAK at t = 110 s. */
static void rigOnBreak(Rig *r)
{
	rigDue(r);
	r->in.currentPpO2_cbar = LOW_PPO2;
	rigAt(r, 110);
}

/* Configuration ---------------------------------------------------------------*/

static void testCfgDefaults(void)
{
	SAirBreakCfg cfg;

	memset(&cfg, 0xA5, sizeof(cfg));
	airBreak_cfgDefaults(&cfg);
	CHECK(cfg.enable == 0, "disabled by default: %u", cfg.enable);
	CHECK(cfg.cnsTrigger_pct == 80, "trigger %u", cfg.cnsTrigger_pct);
	CHECK(cfg.highMinutes == 25, "high %u", cfg.highMinutes);
	CHECK(cfg.lowMinutes == 5, "low %u", cfg.lowMinutes);
	CHECK(cfg.lowTarget_cbar == 50, "target %u", cfg.lowTarget_cbar);
	CHECK(airBreak_cfgSanitize(&cfg) == 0, "the defaults are valid");
	cfg.enable = 1;
	CHECK(airBreak_cfgSanitize(&cfg) == 0, "enable 1 is valid");
}

static void testCfgSanitize(void)
{
	SAirBreakCfg cfg;

	/* every field below its range */
	airBreak_cfgDefaults(&cfg);
	cfg.cnsTrigger_pct = AIR_BREAK_CNS_TRIGGER_MIN - 1;
	CHECK(airBreak_cfgSanitize(&cfg) == 1, "trigger low");
	CHECK(cfg.cnsTrigger_pct == AIR_BREAK_CNS_TRIGGER_MIN, "trigger low clamped %u", cfg.cnsTrigger_pct);
	airBreak_cfgDefaults(&cfg);
	cfg.highMinutes = AIR_BREAK_HIGH_MIN_MIN - 1;
	CHECK(airBreak_cfgSanitize(&cfg) == 1, "high low");
	CHECK(cfg.highMinutes == AIR_BREAK_HIGH_MIN_MIN, "high low clamped %u", cfg.highMinutes);
	airBreak_cfgDefaults(&cfg);
	cfg.lowMinutes = AIR_BREAK_LOW_MIN_MIN - 1;
	CHECK(airBreak_cfgSanitize(&cfg) == 1, "low low");
	CHECK(cfg.lowMinutes == AIR_BREAK_LOW_MIN_MIN, "low low clamped %u", cfg.lowMinutes);
	airBreak_cfgDefaults(&cfg);
	cfg.lowTarget_cbar = AIR_BREAK_LOW_TARGET_MIN - 1;
	CHECK(airBreak_cfgSanitize(&cfg) == 1, "target low");
	CHECK(cfg.lowTarget_cbar == AIR_BREAK_LOW_TARGET_MIN, "target low clamped %u", cfg.lowTarget_cbar);

	/* every field above its range */
	airBreak_cfgDefaults(&cfg);
	cfg.cnsTrigger_pct = AIR_BREAK_CNS_TRIGGER_MAX + 1;
	CHECK(airBreak_cfgSanitize(&cfg) == 1, "trigger high");
	CHECK(cfg.cnsTrigger_pct == AIR_BREAK_CNS_TRIGGER_MAX, "trigger high clamped %u", cfg.cnsTrigger_pct);
	airBreak_cfgDefaults(&cfg);
	cfg.highMinutes = AIR_BREAK_HIGH_MIN_MAX + 1;
	CHECK(airBreak_cfgSanitize(&cfg) == 1, "high high");
	CHECK(cfg.highMinutes == AIR_BREAK_HIGH_MIN_MAX, "high high clamped %u", cfg.highMinutes);
	airBreak_cfgDefaults(&cfg);
	cfg.lowMinutes = AIR_BREAK_LOW_MIN_MAX + 1;
	CHECK(airBreak_cfgSanitize(&cfg) == 1, "low high");
	CHECK(cfg.lowMinutes == AIR_BREAK_LOW_MIN_MAX, "low high clamped %u", cfg.lowMinutes);
	airBreak_cfgDefaults(&cfg);
	cfg.lowTarget_cbar = AIR_BREAK_LOW_TARGET_MAX + 1;
	CHECK(airBreak_cfgSanitize(&cfg) == 1, "target high");
	CHECK(cfg.lowTarget_cbar == AIR_BREAK_LOW_TARGET_MAX, "target high clamped %u", cfg.lowTarget_cbar);

	/* the former lower limit of 50 is no longer a limit: 20 .. 49 are valid and kept, 19 is raised to 20 */
	airBreak_cfgDefaults(&cfg);
	cfg.cnsTrigger_pct = 49;
	CHECK(airBreak_cfgSanitize(&cfg) == 0 && cfg.cnsTrigger_pct == 49, "trigger 49 is valid: %u", cfg.cnsTrigger_pct);
	cfg.cnsTrigger_pct = 20;
	CHECK(airBreak_cfgSanitize(&cfg) == 0 && cfg.cnsTrigger_pct == 20, "trigger 20 is valid: %u", cfg.cnsTrigger_pct);
	cfg.cnsTrigger_pct = 19;
	CHECK(airBreak_cfgSanitize(&cfg) == 1 && cfg.cnsTrigger_pct == 20, "trigger 19 is raised to 20: %u", cfg.cnsTrigger_pct);
	CHECK(AIR_BREAK_CNS_TRIGGER_MIN == 20 && AIR_BREAK_CNS_TRIGGER_MAX == 90 && AIR_BREAK_CNS_TRIGGER_DEFAULT == 80, "trigger range 20 .. 90, default 80");

	/* the limits themselves are valid */
	airBreak_cfgDefaults(&cfg);
	cfg.cnsTrigger_pct = AIR_BREAK_CNS_TRIGGER_MIN;
	cfg.highMinutes = AIR_BREAK_HIGH_MIN_MAX;
	cfg.lowMinutes = AIR_BREAK_LOW_MIN_MIN;
	cfg.lowTarget_cbar = AIR_BREAK_LOW_TARGET_MAX;
	CHECK(airBreak_cfgSanitize(&cfg) == 0, "limits are valid");

	/* invalid enable is repaired to off, a valid configuration is otherwise kept */
	airBreak_cfgDefaults(&cfg);
	cfg.enable = 2;
	CHECK(airBreak_cfgSanitize(&cfg) == 1, "enable 2");
	CHECK(cfg.enable == 0, "enable 2 repaired to off: %u", cfg.enable);
	airBreak_cfgDefaults(&cfg);
	cfg.enable = 0xFF;
	CHECK(airBreak_cfgSanitize(&cfg) == 1, "enable 0xFF");
	CHECK(cfg.enable == 0, "enable 0xFF repaired to off: %u", cfg.enable);

	/* erased flash: all fields 0xFF */
	memset(&cfg, 0xFF, sizeof(cfg));
	CHECK(airBreak_cfgSanitize(&cfg) == 5, "all five fields corrected");
	CHECK(cfg.enable == 0 && cfg.cnsTrigger_pct == AIR_BREAK_CNS_TRIGGER_MAX && cfg.highMinutes == AIR_BREAK_HIGH_MIN_MAX
			&& cfg.lowMinutes == AIR_BREAK_LOW_MIN_MAX && cfg.lowTarget_cbar == AIR_BREAK_LOW_TARGET_MAX, "erased flash clamped");

	/* all zero: only the enable is valid */
	memset(&cfg, 0, sizeof(cfg));
	CHECK(airBreak_cfgSanitize(&cfg) == 4, "four fields corrected from zero");
	CHECK(cfg.cnsTrigger_pct == AIR_BREAK_CNS_TRIGGER_MIN && cfg.highMinutes == AIR_BREAK_HIGH_MIN_MIN
			&& cfg.lowMinutes == AIR_BREAK_LOW_MIN_MIN && cfg.lowTarget_cbar == AIR_BREAK_LOW_TARGET_MIN, "zero clamped to the minima");

	/* sanitising is idempotent */
	CHECK(airBreak_cfgSanitize(&cfg) == 0, "second pass has nothing to do");
}

/* Stepping of the menu fields: every value reachable by the menu is inside the range */
static void testStepValue(void)
{
	struct { uint8_t min, max; } ranges[] = {
		{AIR_BREAK_CNS_TRIGGER_MIN, AIR_BREAK_CNS_TRIGGER_MAX},
		{AIR_BREAK_HIGH_MIN_MIN, AIR_BREAK_HIGH_MIN_MAX},
		{AIR_BREAK_LOW_MIN_MIN, AIR_BREAK_LOW_MIN_MAX},
		{AIR_BREAK_LOW_TARGET_MIN, AIR_BREAK_LOW_TARGET_MAX},
	};
	unsigned i;

	for(i = 0; i < sizeof(ranges) / sizeof(ranges[0]); i++)
	{
		uint8_t min = ranges[i].min;
		uint8_t max = ranges[i].max;
		unsigned v;
		uint8_t walk;

		/* single steps, and the wrap around at both ends */
		CHECK(airBreak_cfgStepValue(min, min, max, true) == min + 1, "range %u: up from min", i);
		CHECK(airBreak_cfgStepValue((uint8_t)(max - 1), min, max, true) == max, "range %u: up to max", i);
		CHECK(airBreak_cfgStepValue(max, min, max, true) == min, "range %u: up from max wraps to min", i);
		CHECK(airBreak_cfgStepValue(max, min, max, false) == max - 1, "range %u: down from max", i);
		CHECK(airBreak_cfgStepValue((uint8_t)(min + 1), min, max, false) == min, "range %u: down to min", i);
		CHECK(airBreak_cfgStepValue(min, min, max, false) == max, "range %u: down from min wraps to max", i);

		/* from any byte value the result is inside the range, in both directions */
		for(v = 0; v <= 255; v++)
		{
			uint8_t up = airBreak_cfgStepValue((uint8_t)v, min, max, true);
			uint8_t down = airBreak_cfgStepValue((uint8_t)v, min, max, false);

			CHECK((up >= min) && (up <= max), "range %u: %u up gives %u", i, v, up);
			CHECK((down >= min) && (down <= max), "range %u: %u down gives %u", i, v, down);
		}

		/* going up visits every value of the range once and comes back to the start */
		walk = min;
		for(v = 0; v < (unsigned)(max - min + 1); v++)
		{
			walk = airBreak_cfgStepValue(walk, min, max, true);
		}
		CHECK(walk == min, "range %u: a full turn ends at min: %u", i, walk);
	}
}

/* selectLow -------------------------------------------------------------------------*/

static void testSelectLow(void)
{
	const uint8_t ppO2[] = {130, 70, 48, 52, 40};
	const bool allValid[] = {true, true, true, true, true};
	bool valid[ARRAY_SIZE(ppO2)];
	int8_t sel;

	/* 48 and 52 are both 2 away from 50: tie, the lower ppO2 wins */
	sel = airBreak_selectLow(ppO2, allValid, ARRAY_SIZE(ppO2), 50, 16);
	CHECK(sel == 2, "tie goes to the lower ppO2: %d", sel);

	/* closest wins even if it is not the lowest: 52 (2) against 70 (20) and 40 (10) */
	{
		const uint8_t p[] = {70, 40, 52};
		const bool v[] = {true, true, true};

		sel = airBreak_selectLow(p, v, 3, 50, 16);
		CHECK(sel == 2, "closest to the target: %d", sel);
	}

	/* invalid candidates are skipped */
	memcpy(valid, allValid, sizeof(valid));
	valid[2] = false;
	sel = airBreak_selectLow(ppO2, valid, ARRAY_SIZE(ppO2), 50, 16);
	CHECK(sel == 3, "invalid skipped: %d", sel);

	/* ppO2Min rejects the lower ones: 48 and 40 below 49 */
	sel = airBreak_selectLow(ppO2, allValid, ARRAY_SIZE(ppO2), 50, 49);
	CHECK(sel == 3, "ppO2Min rejection: %d", sel);
	/* a candidate exactly at ppO2Min qualifies */
	sel = airBreak_selectLow(ppO2, allValid, ARRAY_SIZE(ppO2), 50, 48);
	CHECK(sel == 2, "ppO2Min is inclusive: %d", sel);

	/* band rejection: target 50 + 20 = 70 is the highest qualifying ppO2 */
	{
		const uint8_t p[] = {71, 130};
		const bool v[] = {true, true};

		sel = airBreak_selectLow(p, v, 2, 50, 16);
		CHECK(sel == AIR_BREAK_NO_CANDIDATE, "above the band: %d", sel);
	}
	{
		const uint8_t p[] = {71, 70};
		const bool v[] = {true, true};

		sel = airBreak_selectLow(p, v, 2, 50, 16);
		CHECK(sel == 1, "the band edge qualifies: %d", sel);
	}
	{
		/* the band follows the target */
		const uint8_t p[] = {90};
		const bool v[] = {true};

		CHECK(airBreak_selectLow(p, v, 1, 70, 16) == 0, "band edge for target 70");
		CHECK(airBreak_selectLow(p, v, 1, 69, 16) == AIR_BREAK_NO_CANDIDATE, "above the band for target 69");
	}

	/* identical ppO2 on two candidates: the lower index wins */
	{
		const uint8_t p[] = {130, 55, 55};
		const bool v[] = {true, true, true};

		sel = airBreak_selectLow(p, v, 3, 50, 16);
		CHECK(sel == 1, "equal ppO2: lower index: %d", sel);
	}

	/* no candidate */
	CHECK(airBreak_selectLow(ppO2, allValid, 0, 50, 16) == AIR_BREAK_NO_CANDIDATE, "empty list");
	{
		const bool none[] = {false, false, false, false, false};

		CHECK(airBreak_selectLow(ppO2, none, ARRAY_SIZE(ppO2), 50, 16) == AIR_BREAK_NO_CANDIDATE, "all invalid");
	}
	{
		const uint8_t p[] = {130, 100};
		const bool v[] = {true, true};

		CHECK(airBreak_selectLow(p, v, 2, 50, 16) == AIR_BREAK_NO_CANDIDATE, "only high candidates");
	}
	{
		const uint8_t p[] = {10, 15};
		const bool v[] = {true, true};

		CHECK(airBreak_selectLow(p, v, 2, 50, 16) == AIR_BREAK_NO_CANDIDATE, "only candidates below ppO2Min");
	}
}

/* State machine: start -------------------------------------------------------------------*/

static void testReset(void)
{
	SAirBreak ab;

	memset(&ab, 0xFF, sizeof(ab));
	airBreak_reset(&ab);
	CHECK(ab.state == AB_IDLE, "reset state");
	CHECK(airBreak_hint(&ab) == AIR_BREAK_HINT_NONE, "no hint");
	CHECK(!airBreak_suppressHighHints(&ab), "no suppression");
	CHECK(!airBreak_noCandidate(&ab), "no candidate flag");
}

static void testTrigger(void)
{
	Rig r;

	/* below the trigger: nothing */
	rigInit(&r);
	r.in.cns_pct = 79.9f;
	rigAt(&r, 10);
	rigAt(&r, 20);
	CHECK(r.ab.state == AB_IDLE, "below the trigger: %u", r.ab.state);
	CHECK(airBreak_hint(&r.ab) == AIR_BREAK_HINT_NONE, "no hint below the trigger");

	/* exactly at the trigger */
	r.in.cns_pct = 80.0f;
	rigAt(&r, 30);
	CHECK(r.ab.state == AB_BREAK_DUE, "trigger at exactly cnsTrigger: %u", r.ab.state);
	CHECK(airBreak_hint(&r.ab) == AIR_BREAK_HINT_BREAK, "break hint");
	CHECK(airBreak_remainingLow_s(&r.ab, &r.cfg) == 5 * MIN, "the full low time is owed");
	CHECK(!airBreak_suppressHighHints(&r.ab), "no suppression before the diver is low");

	/* the trigger follows the configuration */
	rigInit(&r);
	r.cfg.cnsTrigger_pct = AIR_BREAK_CNS_TRIGGER_MIN;
	r.in.cns_pct = 19.99f;
	rigAt(&r, 10);
	CHECK(r.ab.state == AB_IDLE, "configured trigger not reached");
	r.in.cns_pct = 20.0f;
	rigAt(&r, 20);
	CHECK(r.ab.state == AB_BREAK_DUE, "configured trigger reached");

	/* no trigger without a deco obligation */
	rigInit(&r);
	r.in.decoObligation = false;
	rigAt(&r, 10);
	rigAt(&r, 20);
	CHECK(r.ab.state == AB_IDLE, "no trigger without obligation");

	/* no trigger when disabled */
	rigInit(&r);
	r.cfg.enable = 0;
	rigAt(&r, 10);
	rigAt(&r, 20);
	CHECK(r.ab.state == AB_IDLE, "no trigger when disabled");

	/* no trigger outside of a dive */
	rigInit(&r);
	r.in.inDive = false;
	rigAt(&r, 10);
	CHECK(r.ab.state == AB_IDLE, "no trigger outside of a dive");

	/* a CNS that is not a number never triggers */
	rigInit(&r);
	r.in.cns_pct = NAN;
	rigAt(&r, 10);
	CHECK(r.ab.state == AB_IDLE, "NaN CNS does not trigger");

	/* a diver who is already low when the trigger is reached goes on break at once */
	rigInit(&r);
	r.in.currentPpO2_cbar = LOW_PPO2;
	rigAt(&r, 10);
	CHECK(r.ab.state == AB_ON_BREAK, "already low at the trigger: %u", r.ab.state);
	CHECK(airBreak_hint(&r.ab) == AIR_BREAK_HINT_NONE, "no hint while on break");
	CHECK(airBreak_suppressHighHints(&r.ab), "high hints muted on break");
}

/* State machine: cycle -----------------------------------------------------------------------*/

static void testFullCycle(void)
{
	Rig r;

	rigDue(&r);
	CHECK(r.ab.state == AB_BREAK_DUE, "due");
	CHECK(airBreak_hint(&r.ab) == AIR_BREAK_HINT_BREAK, "break hint");

	/* the diver stays high: the break stays due, the high time does not run */
	rigRun(&r, 10 * MIN);
	CHECK(r.ab.state == AB_BREAK_DUE, "still due: %u", r.ab.state);
	CHECK(airBreak_remainingLow_s(&r.ab, &r.cfg) == 5 * MIN, "owed time unchanged");

	/* low for 5 min */
	r.in.currentPpO2_cbar = LOW_PPO2;
	rigStep(&r);
	CHECK(r.ab.state == AB_ON_BREAK, "on break: %u", r.ab.state);
	CHECK(airBreak_hint(&r.ab) == AIR_BREAK_HINT_NONE, "no hint on break");
	CHECK(airBreak_suppressHighHints(&r.ab), "better gas muted on break");
	rigRun(&r, 5 * MIN - 10);
	CHECK(r.ab.state == AB_ON_BREAK, "not complete 10 s early: %u", r.ab.state);
	CHECK(airBreak_remainingLow_s(&r.ab, &r.cfg) == 10, "10 s remaining: %u", (unsigned)airBreak_remainingLow_s(&r.ab, &r.cfg));
	rigRun(&r, 10);
	CHECK(r.ab.state == AB_BACK_DUE, "back due after exactly 5 min: %u", r.ab.state);
	CHECK(airBreak_hint(&r.ab) == AIR_BREAK_HINT_BACK, "back hint");
	CHECK(!airBreak_suppressHighHints(&r.ab), "the better gas hint is no longer muted");
	CHECK(airBreak_remainingLow_s(&r.ab, &r.cfg) == 0, "nothing owed");

	/* the hint stays while the diver remains low */
	rigRun(&r, 3 * MIN);
	CHECK(r.ab.state == AB_BACK_DUE, "back due persists");
	CHECK(airBreak_hint(&r.ab) == AIR_BREAK_HINT_BACK, "back hint persists");

	/* back to high: the high timer starts */
	r.in.currentPpO2_cbar = HIGH_PPO2;
	rigRun(&r, 10);
	CHECK(r.ab.state == AB_HIGH, "high: %u", r.ab.state);
	CHECK(airBreak_hint(&r.ab) == AIR_BREAK_HINT_NONE, "no hint while high");
	CHECK(airBreak_remainingHigh_s(&r.ab, &r.cfg) == 25 * MIN, "full high time remains: %u", (unsigned)airBreak_remainingHigh_s(&r.ab, &r.cfg));
	rigRun(&r, 25 * MIN - 10);
	CHECK(r.ab.state == AB_HIGH, "high not over 10 s early: %u", r.ab.state);
	CHECK(airBreak_remainingHigh_s(&r.ab, &r.cfg) == 10, "10 s remaining");
	rigRun(&r, 10);
	CHECK(r.ab.state == AB_BREAK_DUE, "break due after exactly 25 min: %u", r.ab.state);
	CHECK(airBreak_hint(&r.ab) == AIR_BREAK_HINT_BREAK, "break hint again");
	CHECK(airBreak_remainingLow_s(&r.ab, &r.cfg) == 5 * MIN, "the full low time is owed again");
	CHECK(airBreak_remainingHigh_s(&r.ab, &r.cfg) == 0, "no high time outside AB_HIGH");

	/* second break works the same */
	r.in.currentPpO2_cbar = LOW_PPO2;
	rigRun(&r, 10);
	rigRun(&r, 5 * MIN);
	CHECK(r.ab.state == AB_BACK_DUE, "second break completes: %u", r.ab.state);
}

static void testNoCandidate(void)
{
	Rig r;

	rigDue(&r);
	r.in.lowAvailable = false;
	rigRun(&r, 60);
	CHECK(r.ab.state == AB_BREAK_DUE, "stays due without a candidate");
	CHECK(airBreak_hint(&r.ab) == AIR_BREAK_HINT_NONE, "no break hint without a candidate");
	CHECK(airBreak_noCandidate(&r.ab), "no candidate is exposed");

	r.in.lowAvailable = true;
	rigStep(&r);
	CHECK(airBreak_hint(&r.ab) == AIR_BREAK_HINT_BREAK, "hint appears with a candidate");
	CHECK(!airBreak_noCandidate(&r.ab), "no candidate flag cleared");

	/* the diver can still go low on his own without a candidate (e.g. manual gas) */
	r.in.lowAvailable = false;
	r.in.currentPpO2_cbar = LOW_PPO2;
	rigStep(&r);
	CHECK(r.ab.state == AB_ON_BREAK, "low without candidate: %u", r.ab.state);
	CHECK(!airBreak_noCandidate(&r.ab), "no candidate flag only while due");
}

static void testLowBand(void)
{
	Rig r;

	/* the low band is target + 20 cbar: 70 is low, 71 is not */
	rigDue(&r);
	r.in.currentPpO2_cbar = 71;
	rigAt(&r, 110);
	CHECK(r.ab.state == AB_BREAK_DUE, "71 is not low: %u", r.ab.state);
	r.in.currentPpO2_cbar = 70;
	rigAt(&r, 120);
	CHECK(r.ab.state == AB_ON_BREAK, "70 is low: %u", r.ab.state);

	/* the band follows the target */
	rigDue(&r);
	r.cfg.lowTarget_cbar = 60;
	r.in.currentPpO2_cbar = 80;
	rigAt(&r, 110);
	CHECK(r.ab.state == AB_ON_BREAK, "80 is low for target 60: %u", r.ab.state);

	/* a ppO2 below the target is low too */
	rigDue(&r);
	r.in.currentPpO2_cbar = 21;
	rigAt(&r, 110);
	CHECK(r.ab.state == AB_ON_BREAK, "21 is low: %u", r.ab.state);
}

/* State machine: break interrupted ----------------------------------------------------------------*/

static void testEarlyExit(void)
{
	Rig r;

	rigOnBreak(&r);
	rigRun(&r, 2 * MIN);
	CHECK(r.ab.state == AB_ON_BREAK, "on break");
	CHECK(airBreak_remainingLow_s(&r.ab, &r.cfg) == 3 * MIN, "2 min of the break done: %u", (unsigned)airBreak_remainingLow_s(&r.ab, &r.cfg));

	/* leave the low ppO2 after 2 min: back to due, the accumulated time is kept */
	r.in.currentPpO2_cbar = HIGH_PPO2;
	rigRun(&r, 10);
	CHECK(r.ab.state == AB_BREAK_DUE, "early exit returns to due: %u", r.ab.state);
	CHECK(airBreak_hint(&r.ab) == AIR_BREAK_HINT_BREAK, "break hint again");
	{
		uint32_t owed = airBreak_remainingLow_s(&r.ab, &r.cfg);

		CHECK(owed == 3 * MIN, "remaining time is still owed: %u", (unsigned)owed);
		/* time spent high in between is not credited */
		rigRun(&r, 5 * MIN);
		CHECK(airBreak_remainingLow_s(&r.ab, &r.cfg) == owed, "owed time does not change while high");
	}

	/* a second visit completes the remainder, not a full period */
	r.in.currentPpO2_cbar = LOW_PPO2;
	rigRun(&r, 10);
	CHECK(r.ab.state == AB_ON_BREAK, "on break again: %u", r.ab.state);
	rigRun(&r, 3 * MIN - 10);
	CHECK(r.ab.state == AB_ON_BREAK, "not complete yet: %u", r.ab.state);
	rigRun(&r, 10);
	CHECK(r.ab.state == AB_BACK_DUE, "remainder completes the break: %u", r.ab.state);
}

static void testBackDueExit(void)
{
	Rig r;

	/* leaving the low ppO2 in AB_BACK_DUE starts the high period with fresh timers */
	rigOnBreak(&r);
	rigRun(&r, 5 * MIN);
	CHECK(r.ab.state == AB_BACK_DUE, "back due");
	r.in.currentPpO2_cbar = HIGH_PPO2;
	rigRun(&r, 10);
	CHECK(r.ab.state == AB_HIGH, "high");
	CHECK(r.ab.lowAcc_s == 0 && r.ab.highAcc_s == 0, "timers reset on entering high: %u %u", (unsigned)r.ab.lowAcc_s, (unsigned)r.ab.highAcc_s);
}

static void testVoluntaryBreakInHigh(void)
{
	Rig r;

	rigOnBreak(&r);
	rigRun(&r, 5 * MIN);
	r.in.currentPpO2_cbar = HIGH_PPO2;
	rigRun(&r, 10);
	CHECK(r.ab.state == AB_HIGH, "high");

	/* 20 min high, then the diver goes low on his own for 5 min: the high timer restarts, without a hint */
	rigRun(&r, 20 * MIN);
	CHECK(airBreak_remainingHigh_s(&r.ab, &r.cfg) == 5 * MIN, "5 min of high time left: %u", (unsigned)airBreak_remainingHigh_s(&r.ab, &r.cfg));
	r.in.currentPpO2_cbar = LOW_PPO2;
	rigRun(&r, 10);
	CHECK(r.ab.state == AB_HIGH, "no state change on a voluntary break");
	CHECK(airBreak_hint(&r.ab) == AIR_BREAK_HINT_NONE, "no hint on a voluntary break");
	CHECK(!airBreak_suppressHighHints(&r.ab), "high hints are not muted outside the regime's break");
	rigRun(&r, 5 * MIN - 10);
	CHECK(r.ab.state == AB_HIGH, "still high state");
	CHECK(airBreak_hint(&r.ab) == AIR_BREAK_HINT_NONE, "no hint at the end of the voluntary break");
	r.in.currentPpO2_cbar = HIGH_PPO2;
	rigRun(&r, 10);
	CHECK(airBreak_remainingHigh_s(&r.ab, &r.cfg) == 25 * MIN - 10, "high timer restarted: %u", (unsigned)airBreak_remainingHigh_s(&r.ab, &r.cfg));
	rigRun(&r, 25 * MIN - 10);
	CHECK(r.ab.state == AB_BREAK_DUE, "next break due 25 min after the voluntary one: %u", r.ab.state);

	/* a short dip to a low ppO2 is not a break and does not advance the high timer */
	rigOnBreak(&r);
	rigRun(&r, 5 * MIN);
	r.in.currentPpO2_cbar = HIGH_PPO2;
	rigRun(&r, 10);
	rigRun(&r, 10 * MIN);
	CHECK(airBreak_remainingHigh_s(&r.ab, &r.cfg) == 15 * MIN, "15 min of high time left: %u", (unsigned)airBreak_remainingHigh_s(&r.ab, &r.cfg));
	r.in.currentPpO2_cbar = LOW_PPO2;
	rigRun(&r, 2 * MIN);
	r.in.currentPpO2_cbar = HIGH_PPO2;
	rigRun(&r, 10);
	CHECK(airBreak_remainingHigh_s(&r.ab, &r.cfg) == 15 * MIN - 10, "the dip does not count as high time: %u", (unsigned)airBreak_remainingHigh_s(&r.ab, &r.cfg));
	/* two dips of 3 min do not add up to a 5 min break */
	r.in.currentPpO2_cbar = LOW_PPO2;
	rigRun(&r, 3 * MIN);
	r.in.currentPpO2_cbar = HIGH_PPO2;
	rigRun(&r, 10);
	r.in.currentPpO2_cbar = LOW_PPO2;
	rigRun(&r, 3 * MIN);
	CHECK(airBreak_remainingHigh_s(&r.ab, &r.cfg) == 15 * MIN - 20, "dips do not add up to a break: %u", (unsigned)airBreak_remainingHigh_s(&r.ab, &r.cfg));
}

/* State machine: reset --------------------------------------------------------------------------------*/

static void testResetConditions(void)
{
	Rig r;

	/* obligation ends in every state: case 0 AB_BREAK_DUE, 1 AB_ON_BREAK, 2 AB_BACK_DUE, 3 AB_HIGH */
	{
		uint8_t i;

		for(i = 0; i < 4; i++)
		{
			rigOnBreak(&r);
			if(i == 0)
			{
				r.in.currentPpO2_cbar = HIGH_PPO2;
				rigRun(&r, 10);		/* AB_BREAK_DUE, owed time kept */
				CHECK(r.ab.state == AB_BREAK_DUE, "setup due");
			}
			else if(i >= 2)
			{
				rigRun(&r, 5 * MIN);	/* AB_BACK_DUE */
				CHECK(r.ab.state == AB_BACK_DUE, "setup back due");
				if(i == 3)
				{
					r.in.currentPpO2_cbar = HIGH_PPO2;
					rigRun(&r, 10);		/* AB_HIGH */
					CHECK(r.ab.state == AB_HIGH, "setup high");
				}
			}
			r.in.decoObligation = false;
			rigRun(&r, 10);
			CHECK(r.ab.state == AB_IDLE, "obligation ends in case %u: %u", i, r.ab.state);
			CHECK(airBreak_hint(&r.ab) == AIR_BREAK_HINT_NONE, "no hint after the obligation ends");
			CHECK(!airBreak_suppressHighHints(&r.ab), "no suppression after the obligation ends");
			CHECK(airBreak_remainingLow_s(&r.ab, &r.cfg) == 0 && airBreak_remainingHigh_s(&r.ab, &r.cfg) == 0, "no remaining time");
		}
	}

	/* the regime is not resumed with the old timers: it starts again with the full low time */
	r.in.decoObligation = true;
	rigRun(&r, 10);
	CHECK(r.ab.state == AB_BREAK_DUE || r.ab.state == AB_ON_BREAK, "regime starts again: CNS is still above the trigger");
	CHECK(r.ab.lowAcc_s == 0, "fresh low accumulator");

	/* end of the dive */
	rigOnBreak(&r);
	r.in.inDive = false;
	rigStep(&r);
	CHECK(r.ab.state == AB_IDLE, "dive ends");

	/* switched off during the regime */
	rigOnBreak(&r);
	r.cfg.enable = 0;
	rigStep(&r);
	CHECK(r.ab.state == AB_IDLE, "switched off");
	r.cfg.enable = 1;
	rigAt(&r, 1000);
	CHECK(r.ab.state != AB_IDLE, "switched on again, CNS is above the trigger");

	/* the regime does not end when the CNS falls below the trigger */
	rigDue(&r);
	r.in.cns_pct = 10.0f;
	rigRun(&r, MIN);
	CHECK(r.ab.state == AB_BREAK_DUE, "lower CNS does not end the regime: %u", r.ab.state);
	r.in.currentPpO2_cbar = LOW_PPO2;
	rigRun(&r, 10);
	rigRun(&r, 5 * MIN);
	CHECK(r.ab.state == AB_BACK_DUE, "regime continues with a low CNS: %u", r.ab.state);
	r.in.currentPpO2_cbar = HIGH_PPO2;
	rigRun(&r, 10);
	rigRun(&r, 25 * MIN);
	CHECK(r.ab.state == AB_BREAK_DUE, "and cycles with a low CNS: %u", r.ab.state);

	/* airBreak_reset() leaves nothing behind */
	airBreak_reset(&r.ab);
	CHECK(r.ab.state == AB_IDLE && r.ab.lowAcc_s == 0 && r.ab.highAcc_s == 0 && !r.ab.timeValid, "explicit reset");
}

/* State machine: time ------------------------------------------------------------------------------------*/

static void testTimeSteps(void)
{
	Rig r;

	/* a step backwards counts as 0 s and the timer continues from the new time */
	rigOnBreak(&r);			/* t = 110 s */
	rigRun(&r, 60);
	CHECK(airBreak_remainingLow_s(&r.ab, &r.cfg) == 5 * MIN - 60, "setup: %u", (unsigned)airBreak_remainingLow_s(&r.ab, &r.cfg));
	rigAt(&r, 100);			/* 70 s back */
	CHECK(airBreak_remainingLow_s(&r.ab, &r.cfg) == 5 * MIN - 60, "backwards step counts 0 s: %u", (unsigned)airBreak_remainingLow_s(&r.ab, &r.cfg));
	CHECK(r.ab.state == AB_ON_BREAK, "backwards step keeps the state");
	rigAt(&r, 130);			/* 30 s forward from the new time */
	CHECK(airBreak_remainingLow_s(&r.ab, &r.cfg) == 5 * MIN - 90, "continues from the new time: %u", (unsigned)airBreak_remainingLow_s(&r.ab, &r.cfg));

	/* backwards step in the high period */
	rigOnBreak(&r);
	rigRun(&r, 5 * MIN);
	r.in.currentPpO2_cbar = HIGH_PPO2;
	rigRun(&r, 10);
	rigRun(&r, 60);
	CHECK(airBreak_remainingHigh_s(&r.ab, &r.cfg) == 25 * MIN - 60, "setup high");
	rigAt(&r, 0);
	CHECK(airBreak_remainingHigh_s(&r.ab, &r.cfg) == 25 * MIN - 60, "backwards step in high counts 0 s");

	/* forward jump (simulator "+5 min") counts in full */
	rigOnBreak(&r);
	rigAt(&r, r.in.now_s + 5 * MIN);
	CHECK(r.ab.state == AB_BACK_DUE, "a 5 min jump completes the break: %u", r.ab.state);

	rigOnBreak(&r);
	rigRun(&r, 5 * MIN);
	r.in.currentPpO2_cbar = HIGH_PPO2;
	rigRun(&r, 10);
	CHECK(r.ab.state == AB_HIGH, "high");
	rigAt(&r, r.in.now_s + 25 * MIN);
	CHECK(r.ab.state == AB_BREAK_DUE, "a 25 min jump ends the high period: %u", r.ab.state);

	/* a jump over several periods advances one state per update: the owed break is not skipped */
	rigOnBreak(&r);
	rigAt(&r, r.in.now_s + 60 * MIN);
	CHECK(r.ab.state == AB_BACK_DUE, "a long jump does not skip states: %u", r.ab.state);

	/* the first call after a reset counts 0 s, whatever now_s is */
	rigInit(&r);
	r.in.currentPpO2_cbar = LOW_PPO2;
	rigAt(&r, 100000);
	CHECK(r.ab.state == AB_ON_BREAK, "starts on break");
	CHECK(airBreak_remainingLow_s(&r.ab, &r.cfg) == 5 * MIN, "no time credited on the first call: %u", (unsigned)airBreak_remainingLow_s(&r.ab, &r.cfg));

	/* repeated calls with the same time add nothing */
	rigAt(&r, 100000);
	rigAt(&r, 100000);
	CHECK(airBreak_remainingLow_s(&r.ab, &r.cfg) == 5 * MIN, "same time adds nothing");
}

static void testConfigChangeInRegime(void)
{
	Rig r;

	/* a changed duration applies to the accumulated time */
	rigOnBreak(&r);
	rigRun(&r, 3 * MIN);
	r.cfg.lowMinutes = 3;
	rigStep(&r);
	CHECK(r.ab.state == AB_BACK_DUE, "shorter break takes effect: %u", r.ab.state);
	CHECK(airBreak_remainingLow_s(&r.ab, &r.cfg) == 0, "no negative remaining time");

	rigOnBreak(&r);
	rigRun(&r, 2 * MIN);
	r.cfg.lowMinutes = AIR_BREAK_LOW_MIN_MIN;
	r.cfg.lowTarget_cbar = 60;
	r.in.currentPpO2_cbar = 80;
	rigRun(&r, 10);
	CHECK(r.ab.state == AB_ON_BREAK, "a changed target moves the band: %u", r.ab.state);
}

static void testPpO2Helpers(void)
{
	const float vapour = 0.0493f;
	SAirBreakCfg cfg;

	airBreak_cfgDefaults(&cfg);
	CHECK(airBreak_lowLimit_cbar(&cfg) == 70, "low limit of the default: %u", airBreak_lowLimit_cbar(&cfg));
	cfg.lowTarget_cbar = AIR_BREAK_LOW_TARGET_MAX;
	CHECK(airBreak_lowLimit_cbar(&cfg) == 90, "low limit at the maximum target: %u", airBreak_lowLimit_cbar(&cfg));

	/* open circuit: o2% * (pAmb - vapour), air at 6 m (1.6 bar) and O2 at 6 m */
	CHECK(airBreak_ocPpO2_cbar(21, 1.6f - vapour) == 33, "air at 6 m: %u", airBreak_ocPpO2_cbar(21, 1.6f - vapour));
	CHECK(airBreak_ocPpO2_cbar(100, 1.6f - vapour) == 155, "O2 at 6 m: %u", airBreak_ocPpO2_cbar(100, 1.6f - vapour));
	CHECK(airBreak_ocPpO2_cbar(50, 2.0f - vapour) == 98, "EAN50 at 10 m: %u", airBreak_ocPpO2_cbar(50, 2.0f - vapour));
	CHECK(airBreak_ocPpO2_cbar(0, 1.6f - vapour) == 0, "no oxygen");
	CHECK(airBreak_ocPpO2_cbar(100, -1.0f) == 0, "a negative pressure gives 0");
	CHECK(airBreak_ocPpO2_cbar(100, 20.0f) == 255, "limited to 255: %u", airBreak_ocPpO2_cbar(100, 20.0f));

	/* loop: the setpoint, or the diluent if that is higher, limited to ambient */
	CHECK(airBreak_loopPpO2_cbar(50, 21, 4.0f, 4.0f - vapour) == 83, "air diluent at 30 m is above a 0.5 setpoint: %u", airBreak_loopPpO2_cbar(50, 21, 4.0f, 4.0f - vapour));
	CHECK(airBreak_loopPpO2_cbar(130, 21, 4.0f, 4.0f - vapour) == 130, "setpoint above the diluent");
	CHECK(airBreak_loopPpO2_cbar(50, 10, 4.0f, 4.0f - vapour) == 50, "hypoxic diluent at depth below the setpoint");
	CHECK(airBreak_loopPpO2_cbar(130, 21, 1.1f, 1.1f - vapour) == 110, "limited to ambient: %u", airBreak_loopPpO2_cbar(130, 21, 1.1f, 1.1f - vapour));
	CHECK(airBreak_loopPpO2_cbar(0, 21, 1.0f, 1.0f - vapour) == 20, "no setpoint: diluent only: %u", airBreak_loopPpO2_cbar(0, 21, 1.0f, 1.0f - vapour));
}

static void testBackTargetOc(void)
{
	/* gas ids 1..5, index 0 unused. air (1), EAN50 (2), O2 (3) at 6 m */
	const uint8_t ppO2[6] = {0, 33, 78, 155, 0, 0};
	const bool valid[6] = {false, true, true, true, false, false};

	/* remembered gas, within the deco limit: it wins over the better gas */
	CHECK(airBreak_backTargetOc(2, 3, ppO2, valid, 6, 160, 70) == 2, "remembered gas wins");
	/* remembered gas above the deco limit: the better gas */
	CHECK(airBreak_backTargetOc(3, 2, ppO2, valid, 6, 150, 70) == 2, "remembered gas above the deco limit");
	/* remembered gas at the deco limit is allowed */
	CHECK(airBreak_backTargetOc(3, 2, ppO2, valid, 6, 155, 70) == 3, "remembered gas at the limit");
	/* remembered gas inactive */
	CHECK(airBreak_backTargetOc(4, 3, ppO2, valid, 6, 160, 70) == 3, "remembered gas not valid: better gas");
	/* remembered gas has become a low gas at this depth */
	CHECK(airBreak_backTargetOc(1, 3, ppO2, valid, 6, 160, 70) == 3, "remembered gas is low now");
	/* none remembered */
	CHECK(airBreak_backTargetOc(AIR_BREAK_NO_CANDIDATE, 3, ppO2, valid, 6, 160, 70) == 3, "none remembered");
	/* the better gas is itself low: nothing to go back to */
	CHECK(airBreak_backTargetOc(AIR_BREAK_NO_CANDIDATE, 1, ppO2, valid, 6, 160, 70) == AIR_BREAK_NO_CANDIDATE, "better gas is low");
	/* the better gas is the extra gas / invalid */
	CHECK(airBreak_backTargetOc(AIR_BREAK_NO_CANDIDATE, 0, ppO2, valid, 6, 160, 70) == AIR_BREAK_NO_CANDIDATE, "better gas invalid");
	/* out of range ids are rejected */
	CHECK(airBreak_backTargetOc(6, 7, ppO2, valid, 6, 160, 70) == AIR_BREAK_NO_CANDIDATE, "ids out of range");
	CHECK(airBreak_backTargetOc(-2, -2, ppO2, valid, 6, 160, 70) == AIR_BREAK_NO_CANDIDATE, "negative ids");
}

static void testBackTargetCcr(void)
{
	/* low limit 70 cbar */
	CHECK(airBreak_backTargetCcr(130, 100, 160, 70) == 130, "remembered setpoint wins");
	CHECK(airBreak_backTargetCcr(50, 100, 130, 70) == 100, "remembered is in the low band: deco setpoint");
	CHECK(airBreak_backTargetCcr(0, 100, 130, 70) == 100, "none remembered: deco setpoint");
	CHECK(airBreak_backTargetCcr(0, 0, 130, 70) == 130, "no deco setpoint: high setpoint");
	CHECK(airBreak_backTargetCcr(0, 60, 130, 70) == 130, "a deco setpoint in the low band is skipped");
	CHECK(airBreak_backTargetCcr(70, 0, 70, 70) == 0, "nothing above the band");
	CHECK(airBreak_backTargetCcr(0, 0, 0, 70) == 0, "nothing available");
	CHECK(airBreak_backTargetCcr(71, 0, 0, 70) == 71, "just above the band");
}

/* Display helpers: label kind, content of the bottom left field and the m:ss format */
static airBreakLabel_t rigLabel(const Rig *r)
{
	return airBreak_labelKind(airBreak_hint(&r->ab), r->ab.state == AB_ON_BREAK);
}

static void testDisplayHelpers(void)
{
	Rig r;
	char buf[16];

	/* label kind per hint / state */
	CHECK(airBreak_labelKind(AIR_BREAK_HINT_NONE, false) == AB_LABEL_NONE, "idle / high: no label");
	CHECK(airBreak_labelKind(AIR_BREAK_HINT_BREAK, false) == AB_LABEL_BREAK, "break due");
	CHECK(airBreak_labelKind(AIR_BREAK_HINT_BACK, false) == AB_LABEL_END, "back due");
	CHECK(airBreak_labelKind(AIR_BREAK_HINT_NONE, true) == AB_LABEL_RUN, "on break");
	CHECK(airBreak_labelKind(AIR_BREAK_HINT_BREAK, true) == AB_LABEL_BREAK, "a hint takes precedence");
	CHECK(airBreak_labelBlinks(AB_LABEL_BREAK) && airBreak_labelBlinks(AB_LABEL_END), "the two action labels blink");
	CHECK(!airBreak_labelBlinks(AB_LABEL_RUN) && !airBreak_labelBlinks(AB_LABEL_NONE), "run label is steady, none does not blink");

	/* content of the field: CNS high keeps its phase, the label replaces the algorithm line otherwise */
	CHECK(airBreak_fieldContent(false, false, AB_LABEL_NONE) == AB_FIELD_ALGORITHM, "nothing: algorithm");
	CHECK(airBreak_fieldContent(false, true, AB_LABEL_NONE) == AB_FIELD_ALGORITHM, "cns phase without cns high: algorithm");
	CHECK(airBreak_fieldContent(true, true, AB_LABEL_NONE) == AB_FIELD_CNS_HIGH, "cns high, its phase");
	CHECK(airBreak_fieldContent(true, false, AB_LABEL_NONE) == AB_FIELD_ALGORITHM, "cns high, other phase, no label");
	CHECK(airBreak_fieldContent(false, false, AB_LABEL_BREAK) == AB_FIELD_AIR_BREAK, "label without cns high");
	CHECK(airBreak_fieldContent(false, true, AB_LABEL_RUN) == AB_FIELD_AIR_BREAK, "label, cns phase but no cns high");
	CHECK(airBreak_fieldContent(true, true, AB_LABEL_END) == AB_FIELD_CNS_HIGH, "cns high wins in its phase");
	CHECK(airBreak_fieldContent(true, false, AB_LABEL_END) == AB_FIELD_AIR_BREAK, "label in the other phase of cns high");

	/* m:ss */
	CHECK((airBreak_formatMinSec(buf, sizeof(buf), 0) == 4) && (strcmp(buf, "0:00") == 0), "0:00: '%s'", buf);
	CHECK((airBreak_formatMinSec(buf, sizeof(buf), 1) == 4) && (strcmp(buf, "0:01") == 0), "0:01: '%s'", buf);
	CHECK(strcmp((airBreak_formatMinSec(buf, sizeof(buf), 59), buf), "0:59") == 0, "0:59: '%s'", buf);
	CHECK(strcmp((airBreak_formatMinSec(buf, sizeof(buf), 60), buf), "1:00") == 0, "1:00: '%s'", buf);
	CHECK(strcmp((airBreak_formatMinSec(buf, sizeof(buf), 5 * MIN), buf), "5:00") == 0, "5:00: '%s'", buf);
	CHECK((airBreak_formatMinSec(buf, sizeof(buf), 15 * MIN) == 5) && (strcmp(buf, "15:00") == 0), "15:00: '%s'", buf);
	CHECK(strcmp((airBreak_formatMinSec(buf, sizeof(buf), 14 * MIN + 59), buf), "14:59") == 0, "14:59: '%s'", buf);
	CHECK(strcmp((airBreak_formatMinSec(buf, sizeof(buf), 100000), buf), "99:59") == 0, "clamped: '%s'", buf);
	CHECK((airBreak_formatMinSec(buf, 4, 15 * MIN) == 3) && (strcmp(buf, "15:") == 0), "truncated and terminated: '%s'", buf);
	CHECK((airBreak_formatMinSec(buf, 1, 5 * MIN) == 0) && (buf[0] == 0), "size 1: empty string");
	buf[0] = 'x';
	CHECK(airBreak_formatMinSec(buf, 0, 5 * MIN) == 0 && buf[0] == 'x', "size 0: nothing written");

	/* the label follows a full cycle, the countdown runs from the configured low time to 0:01 */
	rigInit(&r);
	r.in.cns_pct = 50.0f;
	rigAt(&r, 0);
	CHECK(rigLabel(&r) == AB_LABEL_NONE, "no label before the trigger");
	r.in.cns_pct = 85.0f;
	rigAt(&r, 100);
	CHECK(rigLabel(&r) == AB_LABEL_BREAK, "break due: label");
	r.in.currentPpO2_cbar = LOW_PPO2;
	rigAt(&r, 110);
	CHECK(rigLabel(&r) == AB_LABEL_RUN, "on break: run label");
	airBreak_formatMinSec(buf, sizeof(buf), airBreak_remainingLow_s(&r.ab, &r.cfg));
	CHECK(strcmp(buf, "5:00") == 0, "countdown starts at the configured low time: '%s'", buf);
	rigRun(&r, 2 * MIN + 1);
	airBreak_formatMinSec(buf, sizeof(buf), airBreak_remainingLow_s(&r.ab, &r.cfg));
	CHECK(strcmp(buf, "2:59") == 0, "countdown: '%s'", buf);
	rigRun(&r, 2 * MIN + 58);
	CHECK(rigLabel(&r) == AB_LABEL_RUN, "still on break 1 s early");
	airBreak_formatMinSec(buf, sizeof(buf), airBreak_remainingLow_s(&r.ab, &r.cfg));
	CHECK(strcmp(buf, "0:01") == 0, "countdown ends at 0:01: '%s'", buf);
	rigRun(&r, 1);
	CHECK(rigLabel(&r) == AB_LABEL_END, "break complete: back label");
	r.in.currentPpO2_cbar = HIGH_PPO2;
	rigRun(&r, 10);
	CHECK(rigLabel(&r) == AB_LABEL_NONE, "high period: no label");
}

int main(void)
{
	testCfgDefaults();
	testCfgSanitize();
	testStepValue();
	testSelectLow();
	testPpO2Helpers();
	testBackTargetOc();
	testBackTargetCcr();
	testReset();
	testTrigger();
	testFullCycle();
	testNoCandidate();
	testLowBand();
	testEarlyExit();
	testBackDueExit();
	testVoluntaryBreakInHigh();
	testResetConditions();
	testTimeSteps();
	testConfigChangeInRegime();
	testDisplayHelpers();

	printf("%u checks, %u failures\n", checks, failures);
	return (failures == 0) ? 0 : 1;
}
