/*
 * Host test of the ascent rate guide (Discovery/Src/ascent_guide.c).
 *
 * Covers the vertical speed estimator, the target selection, the colour
 * classification (with persistence, grace time and the stop or ceiling input),
 * the bar geometry of the bottom left field and the unit conversion. The estimator is
 * driven with synthetic depth traces. The trace generator models the pressure
 * path of the OSTC 4 (see the comments at the model below); noise values are
 * assumptions, not measurements.
 *
 * Usage:
 *   test_ascent_guide            run the checks (exit status 1 on failure)
 *   test_ascent_guide --report   additionally print the estimator figures
 *                                and example bar layouts
 *   test_ascent_guide --render DIR
 *                                additionally write images (PPM) of the field.
 *                                The images are drawn from the shapes of the
 *                                painter interface; text is shown as boxes of
 *                                the size of the glyphs. They are not captures
 *                                of the firmware frame buffer.
 */

#include <math.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ascent_guide.h"

#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static unsigned checks = 0;
static unsigned failures = 0;
static bool report = false;
static const char *renderDir = NULL;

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

/* Random numbers ------------------------------------------------------------*/

static uint32_t rngState = 2463534242u;

static double urand(void)
{
	rngState ^= rngState << 13;
	rngState ^= rngState >> 17;
	rngState ^= rngState << 5;
	return (double)(rngState & 0xFFFFFFu) / (double)0x1000000u;
}

static double grand(void)
{
	return sqrt(-2.0 * log(urand() + 1e-12)) * cos(2.0 * M_PI * urand());
}

/* Trace generator -------------------------------------------------------------
 *
 * Pressure path of the OSTC 4 (Small_CPU/Src/pressure.c, scheduler.c):
 *  - the MS5803 conversion alternates between pressure and temperature, so a
 *    new pressure value is available every 200 ms
 *  - the pressure is calculated every 100 ms and averaged with a weight of
 *    1/11 for the newest value (a first order low pass, 1.1 s time constant)
 *  - the pressure is resolved in 0.1 mbar
 *  - the sample is time stamped by the RTE (pressure_uTick), one sample per
 *    100 ms, with a few ms of jitter
 * Assumed: white noise of 0.2 mbar RMS per pressure conversion (order of
 * magnitude of a 30 bar sensor at the highest oversampling) and optional
 * sinusoidal depth motion (surge, fin movement).
 */

#define MAX_SAMPLES		(6000)
#define STEP_MS			(100)
#define MBAR_PER_METER	(98.07)

typedef struct
{
	double t_end_s;									/* end of the segment */
	double rate_mpm;								/* ascent rate in the segment [m/min], negative = descent */
} Segment;

typedef struct
{
	const Segment *segment;
	unsigned numSegments;
	double startDepth_m;
	double duration_s;
	double sigma_mbar;								/* noise per pressure conversion */
	double waveAmplitude_m;
	double wavePeriod_s;							/* <= 0: random period 3..8 s per trace */
	double jitter_ms;								/* time stamp jitter (peak) */
	double dropProbability;							/* frame lost: no new sample */
	double repeatProbability;						/* frame repeated: sample with the same time stamp again */
	double invalidProbability;						/* sample delivered as NaN */
	uint32_t startTick;
	bool filter;									/* apply the 1/11 average of the RTE */
} Trace;

typedef struct
{
	uint32_t tick;
	float depth;
	double t;										/* true time [s] */
	double vTrue;									/* true ascent rate [m/min] */
} Sample;

static double traceDepth(const Trace *tr, double t, double *rate)
{
	double depth = tr->startDepth_m;
	double start = 0.0;
	unsigned i;

	*rate = 0.0;
	for(i = 0; i < tr->numSegments; i++)
	{
		double end = tr->segment[i].t_end_s;
		double span = (t < end ? t : end) - start;

		if(span > 0.0)
		{
			depth -= tr->segment[i].rate_mpm / 60.0 * span;
		}
		if(t >= start && t < end)
		{
			*rate = tr->segment[i].rate_mpm;
		}
		start = end;
	}
	return depth;
}

static unsigned generate(const Trace *tr, Sample *out)
{
	unsigned n = 0;
	unsigned step;
	double ema = 0.0;
	double held = 0.0;
	bool init = false;
	double wavePeriod = (tr->wavePeriod_s > 0.0) ? tr->wavePeriod_s : (3.0 + 5.0 * urand());
	double wavePhase = 2.0 * M_PI * urand();
	unsigned steps = (unsigned)(tr->duration_s * 1000.0 / STEP_MS);

	for(step = 0; (step < steps) && (n < MAX_SAMPLES); step++)
	{
		double t = (double)step * STEP_MS / 1000.0;
		double rate;
		double depth = traceDepth(tr, t, &rate);
		double pressure;

		depth += tr->waveAmplitude_m * sin(2.0 * M_PI * t / wavePeriod + wavePhase);
		pressure = 1013.0 + depth * MBAR_PER_METER;

		if((step % 2) == 0)							/* new pressure conversion */
		{
			held = floor((pressure + grand() * tr->sigma_mbar) * 10.0 + 0.5) / 10.0;
		}
		if(!init)
		{
			ema = held;
			init = true;
		}
		else if(tr->filter)
		{
			ema = (10.0 * ema + held) / 11.0;
		}
		else
		{
			ema = held;
		}

		if(urand() < tr->dropProbability)
		{
			continue;
		}

		out[n].tick = tr->startTick + (uint32_t)((int64_t)step * STEP_MS + (int64_t)((urand() - 0.5) * 2.0 * tr->jitter_ms) + 1000);
		out[n].depth = (urand() < tr->invalidProbability) ? NAN : (float)((ema - 1013.0) / MBAR_PER_METER);
		out[n].t = t;
		out[n].vTrue = rate;
		n++;

		if((urand() < tr->repeatProbability) && (n < MAX_SAMPLES))
		{
			out[n] = out[n - 1];
			n++;
		}
	}
	return n;
}

static Trace baseTrace(const Segment *seg, unsigned numSeg, double duration)
{
	Trace tr;

	memset(&tr, 0, sizeof(tr));
	tr.segment = seg;
	tr.numSegments = numSeg;
	tr.startDepth_m = 20.0;
	tr.duration_s = duration;
	tr.sigma_mbar = 0.2;
	tr.jitter_ms = 5.0;
	tr.startTick = 5000;
	tr.filter = true;
	return tr;
}

/* Estimates of a trace --------------------------------------------------------*/

typedef struct
{
	double t;
	bool valid;
	double speed;
	double vTrue;
} Estimate;

static unsigned estimateTrace(const Sample *s, unsigned n, Estimate *e)
{
	SAscentGuideEstimator est;
	unsigned i;

	ascentGuide_estReset(&est);
	for(i = 0; i < n; i++)
	{
		float speed = 0.0f;

		ascentGuide_estAddSample(&est, s[i].tick, s[i].depth);
		e[i].t = s[i].t;
		e[i].vTrue = s[i].vTrue;
		e[i].valid = ascentGuide_estGetSpeed(&est, s[i].tick, &speed);
		e[i].speed = speed;
	}
	return n;
}

/* Legacy estimator of the RTE (Small_CPU/Src/scheduler.c, evaluateAscentSpeed),
 * evaluated for comparison on every fourth sample as the RTE does. */
static void legacyTrace(const Sample *s, unsigned n, Estimate *e)
{
	unsigned i;
	uint32_t lastTick = 0;
	float lastDepth = 0.0f;
	int state = 0;				/* 0 none, 1 rising, 2 falling */
	int stableCnt = 0;
	double rateOut = 0.0;

	for(i = 0; i < n; i++)
	{
		e[i].t = s[i].t;
		e[i].vTrue = s[i].vTrue;
		e[i].valid = true;
		if(((i % 4) == 3) && isfinite(s[i].depth))
		{
			uint32_t dt = s[i].tick - lastTick;

			if(dt != 0 && lastTick != 0)
			{
				double rate = (lastDepth - s[i].depth) * (60000.0 / dt);

				if(fabs(rate) < 1.0)
				{
					state = 0;
					stableCnt = 0;
				}
				else if(rate > 0.0)
				{
					if(state != 2)
					{
						if(stableCnt < 5) { stableCnt++; } else { state = 1; }
					}
					else { state = 0; stableCnt = 0; }
				}
				else
				{
					if(state != 1)
					{
						if(stableCnt < 5) { stableCnt++; } else { state = 2; }
					}
					else { state = 0; stableCnt = 0; }
				}
				rateOut = (state != 0) ? rate : 0.0;
			}
			lastTick = s[i].tick;
			lastDepth = s[i].depth;
		}
		e[i].speed = rateOut;
	}
}

typedef struct
{
	double mean;
	double sd;
	double maxAbs;
	unsigned count;
} Stats;

/* error against the true speed for t in [t0, t1) */
static Stats errorStats(const Estimate *e, unsigned n, double t0, double t1)
{
	Stats st = {0.0, 0.0, 0.0, 0};
	double sum = 0.0;
	double sum2 = 0.0;
	unsigned i;

	for(i = 0; i < n; i++)
	{
		if(e[i].valid && e[i].t >= t0 && e[i].t < t1)
		{
			double err = e[i].speed - e[i].vTrue;

			sum += err;
			sum2 += err * err;
			if(fabs(err) > st.maxAbs)
			{
				st.maxAbs = fabs(err);
			}
			st.count++;
		}
	}
	if(st.count)
	{
		st.mean = sum / st.count;
		st.sd = sqrt(fmax(0.0, sum2 / st.count - st.mean * st.mean));
	}
	return st;
}

/* time after tChange until the estimate covers `fraction` of the step */
static double responseTime(const Estimate *e, unsigned n, double tChange, double v1, double v2, double fraction)
{
	unsigned i;
	double target = v1 + fraction * (v2 - v1);

	for(i = 0; i < n; i++)
	{
		if(e[i].valid && e[i].t >= tChange)
		{
			if(((v2 > v1) && (e[i].speed >= target)) || ((v2 < v1) && (e[i].speed <= target)))
			{
				return e[i].t - tChange;
			}
		}
	}
	return NAN;
}

static Sample samples[MAX_SAMPLES];
static Estimate estimates[MAX_SAMPLES];

/* Estimator tests ---------------------------------------------------------------*/

static void testSteadyState(void)
{
	static const double rates[] = {0.0, 0.5, 1.0, 2.0, 3.0, 6.0, 9.0, 12.0, 20.0, -0.5, -1.0, -10.0, -20.0};
	unsigned i;

	if(report)
	{
		printf("\nSteady state error of the guide estimator (sensor noise, 1.1 s low pass, t = 40..180 s)\n");
		printf("  rate [m/min]   mean err   sd      max|err|   legacy RTE estimate: mean err   sd\n");
	}
	for(i = 0; i < ARRAY_SIZE(rates); i++)
	{
		Segment seg[1];
		Trace tr;
		unsigned n;
		Stats st, stOld;
		static Estimate old[MAX_SAMPLES];

		seg[0].t_end_s = 1e9;
		seg[0].rate_mpm = rates[i];
		tr = baseTrace(seg, 1, 180.0);
		tr.startDepth_m = (rates[i] > 0.0) ? 120.0 : 5.0;
		n = generate(&tr, samples);
		estimateTrace(samples, n, estimates);
		legacyTrace(samples, n, old);
		st = errorStats(estimates, n, 40.0, 180.0);
		stOld = errorStats(old, n, 40.0, 180.0);

		if(report)
		{
			printf("  %8.1f       %+.3f    %.3f   %.3f             %+.3f   %.3f\n", rates[i], st.mean, st.sd, st.maxAbs, stOld.mean, stOld.sd);
		}
		CHECK(st.count > 500, "rate %.1f: only %u estimates", rates[i], st.count);
		CHECK(fabs(st.mean) < 0.02, "rate %.1f: steady state error %.3f", rates[i], st.mean);
		CHECK(st.sd < 0.02, "rate %.1f: estimate variability %.3f", rates[i], st.sd);
		CHECK(st.maxAbs < 0.08, "rate %.1f: maximum error %.3f", rates[i], st.maxAbs);
	}
}

static void testConstantDepthNoNoise(void)
{
	Segment seg[1] = {{1e9, 0.0}};
	Trace tr = baseTrace(seg, 1, 60.0);
	unsigned n;
	Stats st;

	tr.sigma_mbar = 0.0;
	tr.jitter_ms = 0.0;
	n = generate(&tr, samples);
	estimateTrace(samples, n, estimates);
	st = errorStats(estimates, n, 15.0, 60.0);
	CHECK(st.count > 100, "no estimates");
	CHECK(st.maxAbs < 0.005, "constant depth without noise: max %.4f", st.maxAbs);
}

static void testTransitions(void)
{
	static const struct { double v1, v2; } steps[] = {{0.0, 1.0}, {1.0, 0.0}, {3.0, 1.0}, {1.0, 3.0}, {0.0, 9.0}, {9.0, 0.0}, {0.0, -1.0}};
	unsigned i, rep;

	if(report)
	{
		printf("\nResponse to a change of the ascent rate at t = 60 s (mean of 20 traces)\n");
		printf("  from -> to [m/min]   50 %% after [s]   90 %% after [s]\n");
	}
	for(i = 0; i < ARRAY_SIZE(steps); i++)
	{
		double t50 = 0.0;
		double t90 = 0.0;

		for(rep = 0; rep < 20; rep++)
		{
			Segment seg[2];
			Trace tr;
			unsigned n;

			seg[0].t_end_s = 60.0;
			seg[0].rate_mpm = steps[i].v1;
			seg[1].t_end_s = 1e9;
			seg[1].rate_mpm = steps[i].v2;
			tr = baseTrace(seg, 2, 130.0);
			tr.startDepth_m = 60.0;
			n = generate(&tr, samples);
			estimateTrace(samples, n, estimates);
			t50 += responseTime(estimates, n, 60.0, steps[i].v1, steps[i].v2, 0.5);
			t90 += responseTime(estimates, n, 60.0, steps[i].v1, steps[i].v2, 0.9);
		}
		t50 /= 20.0;
		t90 /= 20.0;
		if(report)
		{
			printf("  %5.1f -> %5.1f          %5.1f            %5.1f\n", steps[i].v1, steps[i].v2, t50, t90);
		}
		CHECK(t50 > 3.0 && t50 < 8.0, "%.1f -> %.1f: t50 %.1f s", steps[i].v1, steps[i].v2, t50);
		CHECK(t90 > 6.0 && t90 < 11.0, "%.1f -> %.1f: t90 %.1f s", steps[i].v1, steps[i].v2, t90);
	}
}

static void testWaves(void)
{
	static const double amplitudes[] = {0.03, 0.05, 0.10};
	static const double limits[] = {0.08, 0.12, 0.25};		/* sd limit [m/min] */
	unsigned i, rep;

	if(report)
	{
		printf("\nConstant depth with sinusoidal depth motion (random period 3..8 s, 40 traces)\n");
		printf("  amplitude [cm]   sd of the estimate [m/min]\n");
	}
	for(i = 0; i < ARRAY_SIZE(amplitudes); i++)
	{
		double sum2 = 0.0;
		unsigned count = 0;

		for(rep = 0; rep < 40; rep++)
		{
			Segment seg[1] = {{1e9, 0.0}};
			Trace tr = baseTrace(seg, 1, 120.0);
			unsigned n, j;

			tr.waveAmplitude_m = amplitudes[i];
			n = generate(&tr, samples);
			estimateTrace(samples, n, estimates);
			for(j = 0; j < n; j++)
			{
				if(estimates[j].valid && estimates[j].t > 30.0)
				{
					sum2 += estimates[j].speed * estimates[j].speed;
					count++;
				}
			}
		}
		if(report)
		{
			printf("  %8.0f         %.3f\n", amplitudes[i] * 100.0, sqrt(sum2 / count));
		}
		CHECK(sqrt(sum2 / count) < limits[i], "amplitude %.2f m: sd %.3f", amplitudes[i], sqrt(sum2 / count));
	}
}

/* Colour behaviour with depth traces --------------------------------------------------
 * The estimator, the target selection and the classification as in the firmware, driven with the traces of the
 * generator. Counts the time in each colour class. */

typedef struct
{
	double total_s;
	double slow_s;
	double fast_s;
	double onTarget_s;
	double firstSlow_s;							/* time of the first too slow, < 0 if never */
	double firstFast_s;
	unsigned fastEvents;						/* changes into too fast */
	unsigned slowEvents;
} ClassCount;

static ClassCount runClasses(const Trace *tr, const SAscentGuideCfg *cfg, bool suppress, double fromTime_s)
{
	ClassCount cc;
	SAscentGuide guide;
	unsigned n = generate(tr, samples);
	unsigned i;
	int last = -1;

	memset(&cc, 0, sizeof(cc));
	cc.firstSlow_s = cc.firstFast_s = -1.0;
	ascentGuide_reset(&guide);
	for(i = 0; i < n; i++)
	{
		ascentGuide_addSample(&guide, samples[i].tick, samples[i].depth);
		ascentGuide_evaluate(&guide, cfg, samples[i].tick, isfinite(samples[i].depth), samples[i].depth, false, suppress);
		if(samples[i].t >= fromTime_s)
		{
			cc.total_s += 0.1;
			if(guide.cls == ASCENT_GUIDE_CLASS_TOO_SLOW)
			{
				cc.slow_s += 0.1;
				if(cc.firstSlow_s < 0.0) { cc.firstSlow_s = samples[i].t; }
				if(last != guide.cls) { cc.slowEvents++; }
			}
			if(guide.cls == ASCENT_GUIDE_CLASS_TOO_FAST)
			{
				cc.fast_s += 0.1;
				if(cc.firstFast_s < 0.0) { cc.firstFast_s = samples[i].t; }
				if(last != guide.cls) { cc.fastEvents++; }
			}
			if(guide.cls == ASCENT_GUIDE_CLASS_ON_TARGET) { cc.onTarget_s += 0.1; }
			last = guide.cls;
		}
	}
	return cc;
}

static SAscentGuideCfg baseOnly(double target)
{
	SAscentGuideCfg cfg;

	memset(&cfg, 0, sizeof(cfg));
	cfg.baseRate_dm = (uint8_t)(target * 10.0 + 0.5);
	return cfg;
}

/* Segments of a diver who holds v1 until t0, changes his rate linearly to v2 within ramp_s (steps of 0.5 s) and holds v2 */
#define RAMP_SEGMENTS	(100u)

static unsigned rampSegments(Segment *seg, double t0, double v1, double v2, double ramp_s)
{
	unsigned n = 0;
	unsigned steps = (unsigned)(ramp_s / 0.5 + 0.5);
	unsigned i;

	if(t0 > 0.0)
	{
		seg[n].t_end_s = t0;
		seg[n].rate_mpm = v1;
		n++;
	}
	for(i = 0; (i < steps) && (n < RAMP_SEGMENTS - 1u); i++)
	{
		seg[n].t_end_s = t0 + 0.5 * (double)(i + 1u);
		seg[n].rate_mpm = v1 + (v2 - v1) * ((double)i + 0.5) / (double)steps;
		n++;
	}
	seg[n].t_end_s = 1e9;
	seg[n].rate_mpm = v2;
	return n + 1u;
}

/* A diver who holds the target is not shown too slow or too fast, with depth motion. */
static void testHoldingTarget(void)
{
	static const double targets[] = {0.5, 1.0, 3.0, 9.0};
	static const double amplitudes[] = {0.0, 0.03, 0.05, 0.10, 0.15};
	unsigned t, a, rep;

	if(report)
	{
		printf("\nDiver holds the target (330 s, 20 traces each, after 30 s): time in too slow / too fast [%%], too fast events per minute\n");
		printf("  target [m/min]   depth motion [cm]: 0 / 3 / 5 / 10 / 15\n");
	}
	for(t = 0; t < ARRAY_SIZE(targets); t++)
	{
		if(report) { printf("  %5.1f           ", targets[t]); }
		for(a = 0; a < ARRAY_SIZE(amplitudes); a++)
		{
			double total = 0.0, slow = 0.0, fast = 0.0;
			unsigned events = 0;

			for(rep = 0; rep < 20; rep++)
			{
				Segment seg[1] = {{1e9, targets[t]}};
				Trace tr = baseTrace(seg, 1, 360.0);
				SAscentGuideCfg cfg = baseOnly(targets[t]);
				ClassCount cc;

				tr.startDepth_m = 200.0;
				tr.waveAmplitude_m = amplitudes[a];
				cc = runClasses(&tr, &cfg, false, 30.0);
				total += cc.total_s;
				slow += cc.slow_s;
				fast += cc.fast_s;
				events += cc.fastEvents + cc.slowEvents;
			}
			if(report) { printf("  %.2f/%.2f/%.2f", 100.0 * slow / total, 100.0 * fast / total, events / (total / 60.0)); }
			if(amplitudes[a] <= 0.10)
			{
				CHECK(slow == 0.0 && fast == 0.0, "target %.1f, depth motion %.2f m: too slow %.1f s, too fast %.1f s", targets[t], amplitudes[a], slow, fast);
			}
		}
		if(report) { printf("\n"); }
	}
}

/* A stationary diver or a descent is never shown too slow, a diver who holds a depth with depth motion neither.
 * Above 10 cm of depth motion the estimate of a stationary diver can reach the range of the target (reported). */
static void testStationaryNeutral(void)
{
	static const double amplitudes[] = {0.0, 0.03, 0.05, 0.10, 0.20};
	unsigned a, rep;
	double rates[] = {0.0, -1.0, -10.0};
	unsigned r;

	for(r = 0; r < ARRAY_SIZE(rates); r++)
	{
		for(a = 0; a < ARRAY_SIZE(amplitudes); a++)
		{
			double slow = 0.0, fast = 0.0, green = 0.0;

			for(rep = 0; rep < 10; rep++)
			{
				Segment seg[1] = {{1e9, rates[r]}};
				Trace tr = baseTrace(seg, 1, 300.0);
				SAscentGuideCfg cfg = baseOnly(1.0);
				ClassCount cc;

				tr.startDepth_m = 20.0;
				tr.waveAmplitude_m = amplitudes[a];
				cc = runClasses(&tr, &cfg, false, 0.0);
				slow += cc.slow_s;
				fast += cc.fast_s;
				green += cc.onTarget_s;
			}
			if(amplitudes[a] <= 0.10)
			{
				CHECK(slow == 0.0 && fast == 0.0 && green == 0.0, "rate %.0f, depth motion %.2f m: slow %.1f fast %.1f green %.1f s", rates[r], amplitudes[a], slow, fast, green);
			}
			else if(report)
			{
				printf("  rate %4.0f m/min, depth motion %.0f cm: too slow %.1f s, too fast %.1f s, on target %.1f s of 3000 s\n", rates[r], amplitudes[a] * 100.0, slow, fast, green);
			}
		}
	}
}

/* Starting and stopping an ascent does not give a false too slow or too fast */
static void testStartStop(void)
{
	static const double targets[] = {0.5, 1.0, 3.0, 6.0, 9.0};
	static const double ramps[] = {3.0, 10.0};
	unsigned t, q, rep;
	unsigned gentleSlow = 0;

	if(report)
	{
		printf("\nStart of an ascent from rest, linear acceleration over 3 s / 10 s / 20 s, traces (of 40) with a too slow or too fast:\n");
	}
	for(t = 0; t < ARRAY_SIZE(targets); t++)
	{
		unsigned slowTraces[3] = {0, 0, 0}, fastTraces[3] = {0, 0, 0}, stopSlow = 0, stopFast = 0;

		for(q = 0; q < 3; q++)
		{
			double ramp = (q < 2) ? ramps[q] : 20.0;

			for(rep = 0; rep < 40; rep++)
			{
				Segment seg[RAMP_SEGMENTS];
				Trace tr = baseTrace(seg, rampSegments(seg, 20.0, 0.0, targets[t], ramp), 130.0);
				SAscentGuideCfg cfg = baseOnly(targets[t]);
				ClassCount cc;

				tr.startDepth_m = 200.0;
				tr.waveAmplitude_m = 0.03;
				cc = runClasses(&tr, &cfg, false, 0.0);
				slowTraces[q] += (cc.slow_s > 0.0);
				fastTraces[q] += (cc.fast_s > 0.0);
			}
		}
		for(rep = 0; rep < 40; rep++)
		{
			Segment seg[RAMP_SEGMENTS];
			Trace tr = baseTrace(seg, rampSegments(seg, 60.0, targets[t], 0.0, 3.0), 200.0);
			SAscentGuideCfg cfg = baseOnly(targets[t]);
			ClassCount cc;

			tr.startDepth_m = 200.0;
			tr.waveAmplitude_m = 0.03;
			cc = runClasses(&tr, &cfg, false, 0.0);
			stopSlow += (cc.slow_s > 0.0);
			stopFast += (cc.fast_s > 0.0);
		}
		if(report)
		{
			printf("  target %.1f: start 3 s %u/%u, 10 s %u/%u, 20 s %u/%u | stop (target to 0): %u/%u\n", targets[t], slowTraces[0], fastTraces[0], slowTraces[1], fastTraces[1],
					slowTraces[2], fastTraces[2], stopSlow, stopFast);
		}
		CHECK(slowTraces[0] == 0 && fastTraces[0] == 0, "target %.1f: start in 3 s: %u too slow, %u too fast", targets[t], slowTraces[0], fastTraces[0]);
		CHECK(slowTraces[1] == 0 && fastTraces[1] == 0, "target %.1f: start in 10 s: %u too slow, %u too fast", targets[t], slowTraces[1], fastTraces[1]);
		CHECK(stopSlow == 0 && stopFast == 0, "target %.1f: stop: %u too slow, %u too fast", targets[t], stopSlow, stopFast);
		gentleSlow += slowTraces[2];
	}
	CHECK(gentleSlow > 0, "a start which takes 20 s is never shown too slow");
}

/* A diver who is too slow or too fast is shown that, and when */
static void testDeviationDelay(void)
{
	static const double targets[] = {0.5, 1.0, 3.0, 9.0};
	unsigned t, rep;

	if(report)
	{
		printf("\nAscent at 55 %% of the target / at the target plus twice the tolerance from rest (mean of 20 traces, ascent starts after 20 s at rest): time of the colour after the start of the ascent\n");
	}
	for(t = 0; t < ARRAY_SIZE(targets); t++)
	{
		double slowSum = 0.0, fastSum = 0.0;
		unsigned slowN = 0, fastN = 0;

		for(rep = 0; rep < 20; rep++)
		{
			Segment seg[RAMP_SEGMENTS], seg2[RAMP_SEGMENTS];
			Trace tr = baseTrace(seg, rampSegments(seg, 20.0, 0.0, 0.55 * targets[t], 3.0), 140.0);
			SAscentGuideCfg cfg = baseOnly(targets[t]);
			ClassCount cc;

			tr.startDepth_m = 200.0;
			tr.waveAmplitude_m = 0.03;
			cc = runClasses(&tr, &cfg, false, 0.0);
			if(cc.firstSlow_s >= 0.0) { slowSum += cc.firstSlow_s - 20.0; slowN++; }
			tr = baseTrace(seg2, rampSegments(seg2, 20.0, 0.0, targets[t] + 2.0 * ascentGuide_tolerance((float)targets[t]), 3.0), 140.0);
			tr.startDepth_m = 200.0;
			tr.waveAmplitude_m = 0.03;
			cc = runClasses(&tr, &cfg, false, 0.0);
			if(cc.firstFast_s >= 0.0) { fastSum += cc.firstFast_s - 20.0; fastN++; }
		}
		if(report)
		{
			printf("  target %.1f: too slow after %.1f s (%u/20), too fast after %.1f s (%u/20)\n", targets[t], slowN ? slowSum / slowN : -1.0, slowN, fastN ? fastSum / fastN : -1.0, fastN);
		}
		if(targets[t] >= 1.0)
		{
			CHECK(slowN == 20 && slowSum / slowN < 30.0, "target %.1f: too slow after %.1f s (%u of 20)", targets[t], slowN ? slowSum / slowN : -1.0, slowN);
		}
		CHECK(fastN == 20 && fastSum / fastN < 25.0, "target %.1f: too fast after %.1f s (%u of 20)", targets[t], fastN ? fastSum / fastN : -1.0, fastN);
	}
}

/* No too slow while a stop or a ceiling holds the diver back, even for a slow ascent along the ceiling */
static void testSuppressedSlowAscent(void)
{
	unsigned rep;
	double slowFree = 0.0, slowHeld = 0.0;

	for(rep = 0; rep < 10; rep++)
	{
		Segment seg[1] = {{1e9, 0.4}};				/* 0.4 m/min along a ceiling, the target is 1.0 m/min */
		Trace tr = baseTrace(seg, 1, 300.0);
		SAscentGuideCfg cfg = baseOnly(1.0);

		tr.startDepth_m = 100.0;
		tr.waveAmplitude_m = 0.03;
		slowFree += runClasses(&tr, &cfg, false, 0.0).slow_s;
		slowHeld += runClasses(&tr, &cfg, true, 0.0).slow_s;
	}
	CHECK(slowFree > 0.0, "a slow ascent is not shown without a stop or ceiling");
	CHECK(slowHeld == 0.0, "too slow shown along a ceiling: %.1f s", slowHeld);
}

/* The target changes at a boundary of the profile: a diver who follows is neither too slow nor too fast, one who does not is shown */
static void testTargetChange(void)
{
	struct { double from, to, reaction_s; bool expectFast; } cases[] = {{3.0, 1.0, 5.0, false}, {9.0, 3.0, 5.0, false}, {6.0, 1.0, 5.0, false}, {1.0, 3.0, 5.0, false}, {3.0, 1.0, 40.0, true}};
	unsigned c, rep;

	if(report)
	{
		printf("\nThe target changes at a depth boundary, the diver follows within the reaction time (30 traces): traces with too slow / too fast\n");
	}
	for(c = 0; c < ARRAY_SIZE(cases); c++)
	{
		unsigned slowTraces = 0, fastTraces = 0;

		for(rep = 0; rep < 30; rep++)
		{
			SAscentGuideCfg cfg = baseOnly(cases[c].from);
			SAscentGuide guide;
			Segment seg[RAMP_SEGMENTS];
			double crossing_s = (36.0 - (30.0 - ASCENT_GUIDE_DEPTH_HYST_M)) / (cases[c].from / 60.0);		/* the target changes here */
			Trace tr;
			unsigned n, i;
			bool anySlow = false, anyFast = false;

			cfg.enable = 1;
			cfg.depth_m[0] = 30;
			cfg.rate_dm[0] = (uint8_t)(cases[c].to * 10.0 + 0.5);
			/* the diver holds the rate of the bottom, and changes to the rate of the band after the boundary */
			tr = baseTrace(seg, rampSegments(seg, crossing_s, cases[c].from, cases[c].to, cases[c].reaction_s), 200.0);
			tr.waveAmplitude_m = 0.03;
			tr.startDepth_m = 36.0;
			n = generate(&tr, samples);
			ascentGuide_reset(&guide);
			for(i = 0; i < n; i++)
			{
				ascentGuide_addSample(&guide, samples[i].tick, samples[i].depth);
				ascentGuide_evaluate(&guide, &cfg, samples[i].tick, true, samples[i].depth, false, false);
				if(samples[i].t > crossing_s)
				{
					anySlow |= (guide.cls == ASCENT_GUIDE_CLASS_TOO_SLOW);
					anyFast |= (guide.cls == ASCENT_GUIDE_CLASS_TOO_FAST);
				}
			}
			slowTraces += anySlow;
			fastTraces += anyFast;
		}
		if(report)
		{
			printf("  %.0f -> %.0f m/min, reaction %.0f s: %u / %u\n", cases[c].from, cases[c].to, cases[c].reaction_s, slowTraces, fastTraces);
		}
		CHECK(slowTraces == 0, "%.0f -> %.0f: too slow after a target change in %u traces", cases[c].from, cases[c].to, slowTraces);
		if(cases[c].expectFast)
		{
			CHECK(fastTraces == 30, "%.0f -> %.0f with a late reaction: too fast in %u of 30", cases[c].from, cases[c].to, fastTraces);
		}
		else
		{
			CHECK(fastTraces == 0, "%.0f -> %.0f: too fast after a target change in %u traces", cases[c].from, cases[c].to, fastTraces);
		}
	}
}

static void testDataQuality(void)
{
	Segment seg[1] = {{1e9, 1.0}};
	Trace tr = baseTrace(seg, 1, 150.0);
	unsigned n;
	Stats st;
	unsigned i;

	/* lost, repeated and invalid samples, large time stamp jitter */
	tr.dropProbability = 0.05;
	tr.repeatProbability = 0.10;
	tr.invalidProbability = 0.02;
	tr.jitter_ms = 25.0;
	n = generate(&tr, samples);
	estimateTrace(samples, n, estimates);
	st = errorStats(estimates, n, 40.0, 150.0);
	if(report)
	{
		printf("\n1 m/min with 5%% lost, 10%% repeated, 2%% invalid samples and +-25 ms time stamp jitter:\n");
		printf("  mean err %+.3f  sd %.3f  max %.3f m/min  (%u estimates)\n", st.mean, st.sd, st.maxAbs, st.count);
	}
	CHECK(st.count > 500, "estimates missing: %u", st.count);
	CHECK(fabs(st.mean) < 0.03, "mean error %.3f", st.mean);
	CHECK(st.sd < 0.06, "variability %.3f", st.sd);

	/* irregular sampling: 100..300 ms between samples */
	{
		SAscentGuideEstimator est;
		uint32_t tick = 1000;
		double depth = 30.0;
		float speed = 0.0f;
		bool valid = false;

		ascentGuide_estReset(&est);
		for(i = 0; i < 400; i++)
		{
			unsigned dt = 100u + (unsigned)(urand() * 200.0);

			tick += dt;
			depth -= 2.0 / 60.0 * dt * 0.001;			/* 2 m/min */
			ascentGuide_estAddSample(&est, tick, (float)depth);
			valid = ascentGuide_estGetSpeed(&est, tick, &speed);
		}
		CHECK(valid, "irregular sampling: no estimate");
		CHECK(fabs(speed - 2.0) < 0.01, "irregular sampling: %.3f", speed);
	}
}

static void testRobustness(void)
{
	SAscentGuideEstimator est;
	float speed = 0.0f;
	uint32_t tick;
	unsigned i;

	/* initialisation: no estimate before the history covers MIN_SPAN */
	ascentGuide_estReset(&est);
	CHECK(!ascentGuide_estGetSpeed(&est, 0, &speed), "estimate without samples");
	tick = 1000;
	for(i = 0; i < 200; i++)
	{
		bool valid;

		ascentGuide_estAddSample(&est, tick, 10.0f);
		valid = ascentGuide_estGetSpeed(&est, tick, &speed);
		if((tick - 1000) < ASCENT_GUIDE_MIN_SPAN_MS)
		{
			CHECK(!valid, "estimate after %u ms", (unsigned)(tick - 1000));
		}
		tick += 200;
	}
	CHECK(ascentGuide_estGetSpeed(&est, tick - 200, &speed) && fabsf(speed) < 1e-4f, "stationary: %.5f", speed);

	/* stale data: no estimate, a valid zero must not be reported */
	CHECK(ascentGuide_estGetSpeed(&est, tick - 200 + ASCENT_GUIDE_STALE_MS, &speed), "estimate at the stale limit");
	CHECK(!ascentGuide_estGetSpeed(&est, tick - 200 + ASCENT_GUIDE_STALE_MS + 1, &speed), "stale estimate reported");

	/* repeated sample (same time stamp) is ignored */
	{
		uint8_t count = est.count;

		ascentGuide_estAddSample(&est, tick - 200, 99.0f);
		CHECK(est.count == count, "repeated sample stored");
	}

	/* invalid sample is ignored, estimate becomes stale */
	{
		uint8_t count = est.count;

		ascentGuide_estAddSample(&est, tick, NAN);
		ascentGuide_estAddSample(&est, tick + 200, INFINITY);
		CHECK(est.count == count, "invalid sample stored");
		CHECK(!ascentGuide_estGetSpeed(&est, tick + 3000, &speed), "estimate from invalid data");
	}

	/* missing data (gap) discards the history */
	ascentGuide_estReset(&est);
	tick = 1000;
	for(i = 0; i < 80; i++)
	{
		ascentGuide_estAddSample(&est, tick, 10.0f);
		tick += 200;
	}
	CHECK(ascentGuide_estGetSpeed(&est, tick - 200, &speed), "no estimate before the gap");
	tick += ASCENT_GUIDE_MAX_GAP_MS + 1;
	ascentGuide_estAddSample(&est, tick, 10.0f);
	CHECK(est.count == 1, "history kept over a gap: %u", est.count);
	CHECK(!ascentGuide_estGetSpeed(&est, tick, &speed), "estimate right after a gap");

	/* abrupt depth change discards the history */
	ascentGuide_estReset(&est);
	tick = 1000;
	for(i = 0; i < 80; i++)
	{
		ascentGuide_estAddSample(&est, tick, 10.0f);
		tick += 200;
	}
	ascentGuide_estAddSample(&est, tick, 18.0f);
	CHECK(est.count == 1, "history kept over a depth step: %u", est.count);

	/* time base going backwards discards the history */
	ascentGuide_estReset(&est);
	ascentGuide_estAddSample(&est, 100000, 10.0f);
	ascentGuide_estAddSample(&est, 100200, 10.0f);
	ascentGuide_estAddSample(&est, 50000, 10.0f);
	CHECK(est.count == 1, "history kept over a backwards time step: %u", est.count);

	/* wrap of the 32 bit time base in the middle of a 1 m/min ascent */
	ascentGuide_estReset(&est);
	tick = 0xFFFFFFFFu - 6000u;
	for(i = 0; i < 150; i++)
	{
		ascentGuide_estAddSample(&est, tick, (float)(20.0 - 1.0 / 60.0 * i * 0.2));
		tick += 200;
	}
	CHECK(ascentGuide_estGetSpeed(&est, tick - 200, &speed), "no estimate over a time wrap");
	CHECK(fabsf(speed - 1.0f) < 0.01f, "time wrap: %.3f", speed);

	/* ring overflow: more samples than the ring holds */
	ascentGuide_estReset(&est);
	tick = 1000;
	for(i = 0; i < 1000; i++)
	{
		ascentGuide_estAddSample(&est, tick, (float)(50.0 - 3.0 / 60.0 * i * 0.15));
		tick += 150;
	}
	CHECK(est.count == ASCENT_GUIDE_RING_SIZE, "ring count %u", est.count);
	CHECK(ascentGuide_estGetSpeed(&est, tick - 150, &speed) && fabsf(speed - 3.0f) < 0.01f, "ring overflow: %.3f", speed);

	/* samples closer than the minimum spacing are thinned out */
	ascentGuide_estReset(&est);
	for(i = 0; i < 100; i++)
	{
		ascentGuide_estAddSample(&est, 1000 + i * 100, 10.0f);
	}
	CHECK(est.count == 50, "thinning: %u samples", est.count);
}

/* Target selection --------------------------------------------------------------*/

static SAscentGuideCfg exampleProfile(void)
{
	/* An illustrative profile for the tests only, not a recommendation and not a default:
	 * 9 m/min at the bottom, <= 60 m 6 m/min, <= 30 m 3 m/min, <= 6 m 1 m/min.
	 * The lines are not sorted by depth. */
	SAscentGuideCfg cfg;

	memset(&cfg, 0, sizeof(cfg));
	cfg.baseRate_dm = 90;
	cfg.enable = 0x07;
	cfg.depth_m[0] = 6;
	cfg.rate_dm[0] = 10;
	cfg.depth_m[1] = 60;
	cfg.rate_dm[1] = 60;
	cfg.depth_m[2] = 30;
	cfg.rate_dm[2] = 30;
	return cfg;
}

static float targetAt(const SAscentGuideCfg *cfg, SAscentGuideTargetSel *sel, float depth)
{
	float target = -1.0f;

	if(!ascentGuide_selectTarget(cfg, sel, true, depth, &target))
	{
		return -1.0f;
	}
	return target;
}

static void testTargetSelection(void)
{
	SAscentGuideCfg cfg;
	SAscentGuideTargetSel sel;
	float target = 0.0f;
	double d;

	/* nothing set: no target and no problem */
	memset(&cfg, 0, sizeof(cfg));
	ascentGuide_targetReset(&sel);
	CHECK(!ascentGuide_cfgConfigured(&cfg) && ascentGuide_cfgCheck(&cfg) == 0 && !ascentGuide_cfgValid(&cfg), "empty configuration");
	CHECK(!ascentGuide_selectTarget(&cfg, &sel, true, 10.0f, &target), "empty configuration has a target");

	/* base rate only: the target at all depths, with and without depth */
	cfg.baseRate_dm = 10;
	CHECK(ascentGuide_cfgConfigured(&cfg) && ascentGuide_cfgCheck(&cfg) == 0 && ascentGuide_cfgValid(&cfg), "base rate only");
	CHECK(ascentGuide_selectTarget(&cfg, &sel, true, 10.0f, &target) && fabsf(target - 1.0f) < 1e-6f, "base 1.0: %.3f", target);
	CHECK(ascentGuide_selectTarget(&cfg, &sel, false, 0.0f, &target) && fabsf(target - 1.0f) < 1e-6f, "base without depth");
	cfg.baseRate_dm = ASCENT_GUIDE_RATE_MIN_DM;
	CHECK(ascentGuide_selectTarget(&cfg, &sel, true, 10.0f, &target) && fabsf(target - 0.5f) < 1e-6f, "base minimum");
	cfg.baseRate_dm = ASCENT_GUIDE_RATE_MAX_DM;
	CHECK(ascentGuide_selectTarget(&cfg, &sel, true, 10.0f, &target) && fabsf(target - 20.0f) < 1e-5f, "base maximum");

	/* base rate out of range */
	cfg.baseRate_dm = ASCENT_GUIDE_RATE_MIN_DM - 1;
	CHECK(!ascentGuide_cfgValid(&cfg) && (ascentGuide_cfgCheck(&cfg) == ASCENT_GUIDE_ISSUE_BASE), "base below minimum");
	CHECK(!ascentGuide_selectTarget(&cfg, &sel, true, 10.0f, &target), "base below minimum has a target");
	cfg.baseRate_dm = ASCENT_GUIDE_RATE_MAX_DM + 1;
	CHECK(!ascentGuide_cfgValid(&cfg) && (ascentGuide_cfgCheck(&cfg) == ASCENT_GUIDE_ISSUE_BASE), "base above maximum");

	/* bands without base rate: no target, the base line is marked */
	cfg = exampleProfile();
	cfg.baseRate_dm = 0;
	CHECK(!ascentGuide_cfgValid(&cfg) && (ascentGuide_cfgCheck(&cfg) == ASCENT_GUIDE_ISSUE_BASE), "bands without base rate: %02x", ascentGuide_cfgCheck(&cfg));
	ascentGuide_targetReset(&sel);
	CHECK(!ascentGuide_selectTarget(&cfg, &sel, true, 70.0f, &target), "bands without base rate have a target");

	/* a disabled band is ignored, whatever it contains */
	cfg = exampleProfile();
	cfg.enable = 0;
	cfg.depth_m[0] = 0;
	cfg.rate_dm[1] = 255;
	cfg.depth_m[2] = cfg.depth_m[1];
	CHECK(ascentGuide_cfgValid(&cfg) && ascentGuide_cfgCheck(&cfg) == 0, "disabled bands are checked");
	ascentGuide_targetReset(&sel);
	CHECK(fabsf(targetAt(&cfg, &sel, 100.0f) - 9.0f) < 1e-5f && fabsf(targetAt(&cfg, &sel, 2.0f) - 9.0f) < 1e-5f, "disabled bands used");

	/* an enabled band which is not complete or not valid prevents the target and is marked */
	{
		static const struct { uint8_t depth; uint8_t rate; } bad[] = {{0, 30}, {45, 0}, {0, 0}, {ASCENT_GUIDE_DEPTH_MAX_M + 1, 30}, {45, ASCENT_GUIDE_RATE_MIN_DM - 1}, {45, ASCENT_GUIDE_RATE_MAX_DM + 1}};
		unsigned i, band;

		for(i = 0; i < ARRAY_SIZE(bad); i++)
		{
			for(band = 0; band < ASCENT_GUIDE_BANDS; band++)
			{
				cfg = exampleProfile();
				cfg.depth_m[band] = bad[i].depth;
				cfg.rate_dm[band] = bad[i].rate;
				CHECK(!ascentGuide_cfgValid(&cfg) && (ascentGuide_cfgCheck(&cfg) == ASCENT_GUIDE_ISSUE_BAND(band)), "band %u with depth %u rate %u: %02x", band, bad[i].depth, bad[i].rate, ascentGuide_cfgCheck(&cfg));
				ascentGuide_targetReset(&sel);
				CHECK(!ascentGuide_selectTarget(&cfg, &sel, true, 20.0f, &target), "incomplete band %u has a target", band);
			}
		}
	}

	/* equal depths of enabled bands prevent the target, both lines are marked */
	cfg = exampleProfile();
	cfg.depth_m[1] = cfg.depth_m[2];
	CHECK(!ascentGuide_cfgValid(&cfg) && (ascentGuide_cfgCheck(&cfg) == (ASCENT_GUIDE_ISSUE_BAND(1) | ASCENT_GUIDE_ISSUE_BAND(2))), "equal depths: %02x", ascentGuide_cfgCheck(&cfg));
	cfg.enable &= (uint8_t)~0x04u;				/* one of them disabled */
	CHECK(ascentGuide_cfgValid(&cfg), "equal depths of an enabled and a disabled band");

	/* any order of the lines: the band with the smallest depth which applies is used, "<=" includes the depth itself */
	cfg = exampleProfile();
	CHECK(ascentGuide_cfgValid(&cfg), "example profile invalid");
	{
		static const struct { float depth; float rate; } points[] = {{100.0f, 9.0f}, {60.1f, 9.0f}, {60.0f, 6.0f}, {59.9f, 6.0f}, {30.1f, 6.0f}, {30.0f, 3.0f}, {29.9f, 3.0f}, {6.1f, 3.0f}, {6.0f, 1.0f}, {5.9f, 1.0f}, {0.0f, 1.0f}};
		unsigned i;

		for(i = 0; i < ARRAY_SIZE(points); i++)
		{
			ascentGuide_targetReset(&sel);
			CHECK(fabsf(targetAt(&cfg, &sel, points[i].depth) - points[i].rate) < 1e-5f, "depth %.1f: %.1f instead of %.1f", points[i].depth, targetAt(&cfg, &sel, points[i].depth), points[i].rate);
		}
	}

	/* only some of the bands enabled */
	cfg = exampleProfile();
	cfg.enable = 0x02;							/* only <= 60 m: 6.0 */
	ascentGuide_targetReset(&sel);
	CHECK(fabsf(targetAt(&cfg, &sel, 100.0f) - 9.0f) < 1e-5f && fabsf(targetAt(&cfg, &sel, 20.0f) - 6.0f) < 1e-5f, "band 1 only");
	cfg.enable = 0x05;							/* <= 6 m: 1.0 and <= 30 m: 3.0 */
	ascentGuide_targetReset(&sel);
	CHECK(fabsf(targetAt(&cfg, &sel, 100.0f) - 9.0f) < 1e-5f && fabsf(targetAt(&cfg, &sel, 10.0f) - 3.0f) < 1e-5f && fabsf(targetAt(&cfg, &sel, 2.0f) - 1.0f) < 1e-5f, "bands 0 and 2");

	/* all permutations of the lines give the same result: the order of entry does not matter */
	{
		static const uint8_t perm[6][3] = {{0, 1, 2}, {0, 2, 1}, {1, 0, 2}, {1, 2, 0}, {2, 0, 1}, {2, 1, 0}};
		static const float depths[] = {100.0f, 60.1f, 60.0f, 45.0f, 30.1f, 30.0f, 20.0f, 6.1f, 6.0f, 0.0f};
		SAscentGuideCfg ref = exampleProfile();
		unsigned p, i, k;

		for(p = 0; p < 6; p++)
		{
			SAscentGuideCfg permuted = ref;

			for(k = 0; k < 3; k++)
			{
				permuted.depth_m[k] = ref.depth_m[perm[p][k]];
				permuted.rate_dm[k] = ref.rate_dm[perm[p][k]];
			}
			for(i = 0; i < ARRAY_SIZE(depths); i++)
			{
				SAscentGuideTargetSel selRef, selPerm;

				ascentGuide_targetReset(&selRef);
				ascentGuide_targetReset(&selPerm);
				CHECK(targetAt(&ref, &selRef, depths[i]) == targetAt(&permuted, &selPerm, depths[i]), "order %u at %.1f m", p, depths[i]);
			}
		}
	}

	/* profile without depth and without history: no target, with history the band is kept */
	cfg = exampleProfile();
	ascentGuide_targetReset(&sel);
	CHECK(!ascentGuide_selectTarget(&cfg, &sel, false, 0.0f, &target), "target without depth");
	targetAt(&cfg, &sel, 40.0f);
	CHECK(ascentGuide_selectTarget(&cfg, &sel, false, 0.0f, &target) && fabsf(target - 6.0f) < 1e-5f, "band lost without depth");

	/* hysteresis around the 6 m boundary: the shallower rate (<= 6 m) is taken at 5.5 m or less on the way up,
	 * and kept up to 6.5 m on the way down; the depth of the boundary itself changes nothing */
	ascentGuide_targetReset(&sel);
	CHECK(fabsf(targetAt(&cfg, &sel, 8.0f) - 3.0f) < 1e-5f, "8 m");
	CHECK(fabsf(targetAt(&cfg, &sel, 6.0f) - 3.0f) < 1e-5f, "6.0 m on the way up, still the deeper rate");
	CHECK(fabsf(targetAt(&cfg, &sel, 5.6f) - 3.0f) < 1e-5f, "5.6 m inside the hysteresis");
	CHECK(fabsf(targetAt(&cfg, &sel, 5.5f) - 1.0f) < 1e-5f, "5.5 m");
	CHECK(fabsf(targetAt(&cfg, &sel, 6.4f) - 1.0f) < 1e-5f, "6.4 m inside the hysteresis");
	CHECK(fabsf(targetAt(&cfg, &sel, 6.5f) - 1.0f) < 1e-5f, "6.5 m");
	CHECK(fabsf(targetAt(&cfg, &sel, 6.6f) - 3.0f) < 1e-5f, "6.6 m on the way down");
	CHECK(fabsf(targetAt(&cfg, &sel, 6.0f) - 3.0f) < 1e-5f, "6.0 m after the way down, the same band");

	/* depth fluctuation around every boundary must not toggle the target */
	{
		static const float boundaries[] = {60.0f, 30.0f, 6.0f};
		unsigned b;

		for(b = 0; b < ARRAY_SIZE(boundaries); b++)
		{
			unsigned changes = 0;
			float last = -1.0f;
			unsigned i;

			ascentGuide_targetReset(&sel);
			for(i = 0; i < 1000; i++)
			{
				float rate = targetAt(&cfg, &sel, boundaries[b] + (float)(0.45 * sin(i * 0.7)));	/* +-0.45 m < hysteresis */

				if(last >= 0.0f && rate != last)
				{
					changes++;
				}
				last = rate;
			}
			CHECK(changes == 0, "boundary %.0f m: %u changes with +-0.45 m", boundaries[b], changes);
		}
	}

	/* a large depth change skips bands, ascent and descent follow the same bands */
	ascentGuide_targetReset(&sel);
	targetAt(&cfg, &sel, 3.0f);
	CHECK(fabsf(targetAt(&cfg, &sel, 80.0f) - 9.0f) < 1e-5f, "descent through all bands");
	CHECK(fabsf(targetAt(&cfg, &sel, 2.0f) - 1.0f) < 1e-5f, "ascent through all bands");
	ascentGuide_targetReset(&sel);
	for(d = 100.0; d > 0.0; d -= 0.1)
	{
		target = (float)targetAt(&cfg, &sel, (float)d);
	}
	CHECK(fabsf(target - 1.0f) < 1e-5f, "end of ascent: %.1f", target);

	/* a change of the configuration while a band is selected */
	ascentGuide_targetReset(&sel);
	targetAt(&cfg, &sel, 2.0f);					/* the band of 6 m */
	cfg.enable = 0;
	CHECK(fabsf(targetAt(&cfg, &sel, 2.0f) - 9.0f) < 1e-5f, "bands disabled");
	cfg = exampleProfile();
	CHECK(fabsf(targetAt(&cfg, &sel, 2.0f) - 1.0f) < 1e-5f, "bands enabled again");
}

static void testSanitize(void)
{
	SAscentGuideCfg cfg;
	SAscentGuideCfg before;

	/* erased flash (0xFF) is corrected to a configuration without target */
	memset(&cfg, 0xFF, sizeof(cfg));
	CHECK(ascentGuide_sanitizeCfg(&cfg) != 0, "erased flash not detected");
	CHECK(cfg.baseRate_dm == 0 && cfg.enable == ASCENT_GUIDE_ENABLE_BANDS && cfg.depth_m[0] == 0 && cfg.rate_dm[2] == 0, "erased flash: base %u enable %02x", cfg.baseRate_dm, cfg.enable);
	CHECK(!ascentGuide_cfgValid(&cfg), "erased flash gives a target");
	CHECK(ascentGuide_sanitizeCfg(&cfg) == 0, "second pass corrects again");

	/* valid, incomplete and empty configurations are kept */
	cfg = exampleProfile();
	before = cfg;
	CHECK(ascentGuide_sanitizeCfg(&cfg) == 0 && memcmp(&cfg, &before, sizeof(cfg)) == 0, "valid profile changed");
	cfg.depth_m[1] = cfg.depth_m[0];
	before = cfg;
	CHECK(ascentGuide_sanitizeCfg(&cfg) == 0 && memcmp(&cfg, &before, sizeof(cfg)) == 0, "equal depths changed");
	memset(&cfg, 0, sizeof(cfg));
	cfg.enable = 1;
	before = cfg;
	CHECK(ascentGuide_sanitizeCfg(&cfg) == 0 && memcmp(&cfg, &before, sizeof(cfg)) == 0, "incomplete band changed");
	memset(&cfg, 0, sizeof(cfg));
	CHECK(ascentGuide_sanitizeCfg(&cfg) == 0, "empty configuration changed");

	/* single wrong items */
	cfg = exampleProfile();
	cfg.rate_dm[1] = 4;
	CHECK(ascentGuide_sanitizeCfg(&cfg) == 1 && cfg.rate_dm[1] == 0 && cfg.rate_dm[0] == 10, "rate below minimum");
	cfg = exampleProfile();
	cfg.baseRate_dm = 201;
	CHECK(ascentGuide_sanitizeCfg(&cfg) == 1 && cfg.baseRate_dm == 0, "base rate above maximum");
	cfg = exampleProfile();
	cfg.depth_m[2] = 251;
	CHECK(ascentGuide_sanitizeCfg(&cfg) == 1 && cfg.depth_m[2] == 0 && cfg.depth_m[1] == 60, "depth above maximum");
	cfg = exampleProfile();
	cfg.enable = 0x0F;
	CHECK(ascentGuide_sanitizeCfg(&cfg) == 1 && cfg.enable == 0x07, "unused enable bit");
}

/* The "!" markers of the menu page are computed by ascentGuide_cfgCheck(): only the enabled lines which
 * prevent a target are marked. A line which is complete, disabled, or has the unused values of a
 * disabled line is never marked. A duplicate depth marks all lines involved. */
static void testIssueMarkers(void)
{
	SAscentGuideCfg cfg;
	unsigned mask, band;

	/* every combination of enabled lines of a valid profile: no marker */
	for(mask = 0; mask < (1u << ASCENT_GUIDE_BANDS); mask++)
	{
		cfg = exampleProfile();
		cfg.enable = (uint8_t)mask;
		CHECK(ascentGuide_cfgCheck(&cfg) == 0 && ascentGuide_cfgValid(&cfg), "valid profile, lines %02x: marker %02x", mask, ascentGuide_cfgCheck(&cfg));
	}

	/* the lines which are valid are not marked when another line is not */
	for(band = 0; band < ASCENT_GUIDE_BANDS; band++)
	{
		cfg = exampleProfile();
		cfg.rate_dm[band] = 0;
		CHECK(ascentGuide_cfgCheck(&cfg) == ASCENT_GUIDE_ISSUE_BAND(band), "line %u without rate: marker %02x", band, ascentGuide_cfgCheck(&cfg));
		cfg.enable &= (uint8_t)~(1u << band);
		CHECK(ascentGuide_cfgCheck(&cfg) == 0, "line %u without rate, disabled: marker %02x", band, ascentGuide_cfgCheck(&cfg));
	}

	/* duplicate depths: both lines of the pair, not the third */
	cfg = exampleProfile();
	cfg.depth_m[0] = cfg.depth_m[1];
	CHECK(ascentGuide_cfgCheck(&cfg) == (ASCENT_GUIDE_ISSUE_BAND(0) | ASCENT_GUIDE_ISSUE_BAND(1)), "duplicate 0/1: %02x", ascentGuide_cfgCheck(&cfg));
	cfg = exampleProfile();
	cfg.depth_m[0] = cfg.depth_m[2];
	CHECK(ascentGuide_cfgCheck(&cfg) == (ASCENT_GUIDE_ISSUE_BAND(0) | ASCENT_GUIDE_ISSUE_BAND(2)), "duplicate 0/2: %02x", ascentGuide_cfgCheck(&cfg));
	cfg = exampleProfile();
	cfg.depth_m[1] = cfg.depth_m[0];
	cfg.depth_m[2] = cfg.depth_m[0];
	CHECK(ascentGuide_cfgCheck(&cfg) == (ASCENT_GUIDE_ISSUE_BAND(0) | ASCENT_GUIDE_ISSUE_BAND(1) | ASCENT_GUIDE_ISSUE_BAND(2)), "triplicate: %02x", ascentGuide_cfgCheck(&cfg));

	/* the base line is marked only without a valid base rate while a line is enabled, and no other line is */
	cfg = exampleProfile();
	cfg.baseRate_dm = 0;
	CHECK(ascentGuide_cfgCheck(&cfg) == ASCENT_GUIDE_ISSUE_BASE, "no base rate: %02x", ascentGuide_cfgCheck(&cfg));
	cfg.enable = 0;
	CHECK(ascentGuide_cfgCheck(&cfg) == 0, "nothing configured: %02x", ascentGuide_cfgCheck(&cfg));

	/* the editing sequence of the menu: base rate, check a line (incomplete: marked), enter the depth and the rate
	 * (marked until both are valid), uncheck (not marked) */
	memset(&cfg, 0, sizeof(cfg));
	CHECK(ascentGuide_cfgCheck(&cfg) == 0, "empty page");
	cfg.baseRate_dm = 90;
	CHECK(ascentGuide_cfgCheck(&cfg) == 0, "base rate only");
	cfg.enable = 0x02;
	CHECK(ascentGuide_cfgCheck(&cfg) == ASCENT_GUIDE_ISSUE_BAND(1), "line checked without values");
	cfg.depth_m[1] = 30;
	CHECK(ascentGuide_cfgCheck(&cfg) == ASCENT_GUIDE_ISSUE_BAND(1), "depth without rate");
	cfg.rate_dm[1] = 30;
	CHECK(ascentGuide_cfgCheck(&cfg) == 0 && ascentGuide_cfgValid(&cfg), "line complete: %02x", ascentGuide_cfgCheck(&cfg));
	cfg.enable = 0x06;
	CHECK(ascentGuide_cfgCheck(&cfg) == ASCENT_GUIDE_ISSUE_BAND(2), "second line checked without values");
	cfg.enable = 0x02;
	CHECK(ascentGuide_cfgCheck(&cfg) == 0, "second line unchecked");
}

/* Classification -----------------------------------------------------------------
 * Time is simulated in steps of 100 ms. */

static uint32_t classNow = 100000u;

typedef struct
{
	SAscentGuideClassState state;
} Clf;

static void clfInit(Clf *c)
{
	memset(c, 0, sizeof(*c));
}

/* classify for `seconds` and return the last class */
static uint8_t clfRun(Clf *c, float speed, float target, bool suppress, double seconds)
{
	uint8_t cls = ASCENT_GUIDE_CLASS_NEUTRAL;
	unsigned steps = (unsigned)(seconds * 10.0 + 0.5);
	unsigned i;

	for(i = 0; i < steps; i++)
	{
		classNow += 100u;
		cls = ascentGuide_classify(&c->state, true, speed, target > 0.0f, target, false, suppress, classNow);
	}
	return cls;
}

/* start with the target known for longer than the grace time */
static void clfSettled(Clf *c, float target)
{
	clfInit(c);
	clfRun(c, 0.0f, target, false, (ASCENT_GUIDE_GRACE_MS / 1000.0) + 1.0);
}

static void testClassification(void)
{
	Clf c;
	static const float targets[] = {0.5f, 0.6f, 1.0f, 3.0f, 9.0f, 20.0f};
	unsigned t;
	const double persistSlow = ASCENT_GUIDE_SLOW_PERSIST_MS / 1000.0;
	const double persistFast = ASCENT_GUIDE_FAST_PERSIST_MS / 1000.0;

	CHECK(fabsf(ascentGuide_tolerance(0.5f) - 0.3f) < 1e-6f, "tolerance 0.5");
	CHECK(fabsf(ascentGuide_tolerance(1.0f) - 0.3f) < 1e-6f, "tolerance 1.0");
	CHECK(fabsf(ascentGuide_tolerance(1.5f) - 0.3f) < 1e-6f, "tolerance 1.5");
	CHECK(fabsf(ascentGuide_tolerance(3.0f) - 0.6f) < 1e-6f, "tolerance 3.0");
	CHECK(fabsf(ascentGuide_tolerance(9.0f) - 1.8f) < 1e-6f, "tolerance 9.0");
	CHECK(fabsf(ascentGuide_tolerance(20.0f) - 4.0f) < 1e-5f, "tolerance 20.0");

	/* limits for a target of 1 m/min: on target 0.7 .. 1.3 */
	clfSettled(&c, 1.0f);
	CHECK(clfRun(&c, 0.69f, 1.0f, false, persistSlow + 0.5) == ASCENT_GUIDE_CLASS_TOO_SLOW, "0.69 too slow");
	clfSettled(&c, 1.0f);
	CHECK(clfRun(&c, 0.71f, 1.0f, false, 1.0) == ASCENT_GUIDE_CLASS_ON_TARGET, "0.71 on target");
	clfSettled(&c, 1.0f);
	CHECK(clfRun(&c, 1.0f, 1.0f, false, 1.0) == ASCENT_GUIDE_CLASS_ON_TARGET, "1.0 on target");
	clfSettled(&c, 1.0f);
	CHECK(clfRun(&c, 1.29f, 1.0f, false, persistFast + 1.0) == ASCENT_GUIDE_CLASS_ON_TARGET, "1.29 on target");
	clfSettled(&c, 1.0f);
	CHECK(clfRun(&c, 1.31f, 1.0f, false, persistFast + 0.5) == ASCENT_GUIDE_CLASS_TOO_FAST, "1.31 too fast");

	/* relative tolerance, 9 m/min: 7.2 .. 10.8 */
	clfSettled(&c, 9.0f);
	CHECK(clfRun(&c, 7.1f, 9.0f, false, persistSlow + 0.5) == ASCENT_GUIDE_CLASS_TOO_SLOW, "7.1 too slow for 9");
	clfSettled(&c, 9.0f);
	CHECK(clfRun(&c, 7.3f, 9.0f, false, 1.0) == ASCENT_GUIDE_CLASS_ON_TARGET, "7.3 on 9");
	clfSettled(&c, 9.0f);
	CHECK(clfRun(&c, 10.7f, 9.0f, false, persistFast + 1.0) == ASCENT_GUIDE_CLASS_ON_TARGET, "10.7 on 9");
	clfSettled(&c, 9.0f);
	CHECK(clfRun(&c, 10.9f, 9.0f, false, persistFast + 0.5) == ASCENT_GUIDE_CLASS_TOO_FAST, "10.9 too fast for 9");

	/* low target 0.5: on target 0.25 .. 0.8, an ascent below 0.125 is no ascent */
	clfSettled(&c, 0.5f);
	CHECK(clfRun(&c, 0.20f, 0.5f, false, persistSlow + 0.5) == ASCENT_GUIDE_CLASS_TOO_SLOW, "0.20 too slow for 0.5");
	clfSettled(&c, 0.5f);
	CHECK(clfRun(&c, 0.10f, 0.5f, false, 60.0) == ASCENT_GUIDE_CLASS_NEUTRAL, "0.10 for 0.5");
	clfSettled(&c, 0.5f);
	CHECK(clfRun(&c, 0.30f, 0.5f, false, 1.0) == ASCENT_GUIDE_CLASS_ON_TARGET, "0.30 on target for 0.5");

	/* stationary depth, descent and drift are never a deviation, for any target, suppressed or not */
	for(t = 0; t < ARRAY_SIZE(targets); t++)
	{
		static const float speeds[] = {0.0f, -0.01f, -0.5f, -1.0f, -10.0f};
		unsigned s;

		for(s = 0; s < ARRAY_SIZE(speeds); s++)
		{
			clfSettled(&c, targets[t]);
			CHECK(clfRun(&c, speeds[s], targets[t], false, 120.0) == ASCENT_GUIDE_CLASS_NEUTRAL, "speed %.2f target %.1f not neutral", speeds[s], targets[t]);
		}
		/* below 30 % of the target is no ascent: stationary with depth motion */
		clfSettled(&c, targets[t]);
		CHECK(clfRun(&c, targets[t] * 0.2f, targets[t], false, 120.0) == ASCENT_GUIDE_CLASS_NEUTRAL, "20 %% of the target %.1f not neutral", targets[t]);
	}

	/* no target, no valid speed: neutral. A target of 0 is no target. */
	clfInit(&c);
	CHECK(ascentGuide_classify(&c.state, true, 1.0f, false, 0.0f, false, false, classNow += 100000u) == ASCENT_GUIDE_CLASS_NEUTRAL, "no target");
	CHECK(ascentGuide_classify(&c.state, false, 1.0f, true, 1.0f, false, false, classNow += 100000u) == ASCENT_GUIDE_CLASS_NEUTRAL, "no valid speed");
	CHECK(ascentGuide_classify(&c.state, true, 1.0f, true, 0.0f, false, false, classNow += 100000u) == ASCENT_GUIDE_CLASS_NEUTRAL, "target 0");
	clfInit(&c);
	CHECK(clfRun(&c, 0.5f, 0.0f, false, 120.0) == ASCENT_GUIDE_CLASS_NEUTRAL, "ascent without target for 2 minutes");

	/* the existing excessive ascent warning has precedence at once, with or without target, speed or stop */
	clfSettled(&c, 1.0f);
	CHECK(ascentGuide_classify(&c.state, true, 1.0f, true, 1.0f, true, false, classNow += 100u) == ASCENT_GUIDE_CLASS_WARNING, "warning on target");
	CHECK(ascentGuide_classify(&c.state, true, 40.0f, true, 9.0f, true, true, classNow += 100u) == ASCENT_GUIDE_CLASS_WARNING, "warning above target");
	CHECK(ascentGuide_classify(&c.state, false, 0.0f, false, 0.0f, true, true, classNow += 100u) == ASCENT_GUIDE_CLASS_WARNING, "warning without data");
	clfInit(&c);
	CHECK(ascentGuide_classify(&c.state, true, 40.0f, true, 9.0f, true, false, classNow += 100u) == ASCENT_GUIDE_CLASS_WARNING, "warning in the first call");
	CHECK(clfRun(&c, 1.0f, 9.0f, false, 0.1) != ASCENT_GUIDE_CLASS_WARNING, "warning kept");

	/* persistence: too slow after the time in the range, the normal colour until then */
	clfSettled(&c, 1.0f);
	CHECK(clfRun(&c, 0.5f, 1.0f, false, persistSlow - 0.3) == ASCENT_GUIDE_CLASS_NEUTRAL, "too slow before the persistence");
	CHECK(clfRun(&c, 0.5f, 1.0f, false, 0.4) == ASCENT_GUIDE_CLASS_TOO_SLOW, "too slow after the persistence");
	CHECK(clfRun(&c, 1.0f, 1.0f, false, 0.1) == ASCENT_GUIDE_CLASS_ON_TARGET, "on target after too slow");
	CHECK(clfRun(&c, 0.5f, 1.0f, false, persistSlow - 0.3) == ASCENT_GUIDE_CLASS_NEUTRAL, "the time starts again");
	/* a short visit to the range of the target restarts the time */
	clfSettled(&c, 1.0f);
	clfRun(&c, 0.5f, 1.0f, false, persistSlow - 1.0);
	clfRun(&c, 1.0f, 1.0f, false, 0.2);
	CHECK(clfRun(&c, 0.5f, 1.0f, false, persistSlow - 1.0) == ASCENT_GUIDE_CLASS_NEUTRAL, "short visit does not restart the time");
	/* too fast */
	clfSettled(&c, 1.0f);
	CHECK(clfRun(&c, 2.0f, 1.0f, false, persistFast - 0.3) == ASCENT_GUIDE_CLASS_NEUTRAL, "too fast before the persistence");
	CHECK(clfRun(&c, 2.0f, 1.0f, false, 0.4) == ASCENT_GUIDE_CLASS_TOO_FAST, "too fast after the persistence");
	CHECK(clfRun(&c, 1.0f, 1.0f, false, 0.1) == ASCENT_GUIDE_CLASS_ON_TARGET, "on target after too fast");

	/* a stop or ceiling holding the diver back: never too slow, and the time starts when it ends */
	clfSettled(&c, 1.0f);
	CHECK(clfRun(&c, 0.5f, 1.0f, true, 120.0) == ASCENT_GUIDE_CLASS_NEUTRAL, "too slow along a ceiling");
	CHECK(clfRun(&c, 0.5f, 1.0f, false, persistSlow - 0.3) == ASCENT_GUIDE_CLASS_NEUTRAL, "too slow at once after the ceiling");
	CHECK(clfRun(&c, 0.5f, 1.0f, false, 0.4) == ASCENT_GUIDE_CLASS_TOO_SLOW, "too slow after the ceiling");
	CHECK(clfRun(&c, 0.5f, 1.0f, true, 0.1) == ASCENT_GUIDE_CLASS_NEUTRAL, "too slow stays while a stop is reached");
	/* too fast is not suppressed by a stop */
	clfSettled(&c, 1.0f);
	CHECK(clfRun(&c, 2.0f, 1.0f, true, persistFast + 0.5) == ASCENT_GUIDE_CLASS_TOO_FAST, "too fast suppressed by a stop");

	/* a change of the target: nothing too slow or too fast for the grace time and the persistence after it */
	{
		const double grace = ASCENT_GUIDE_GRACE_MS / 1000.0;

		clfSettled(&c, 3.0f);
		clfRun(&c, 3.0f, 3.0f, false, 5.0);
		CHECK(clfRun(&c, 1.0f, 1.0f, false, 0.1) == ASCENT_GUIDE_CLASS_ON_TARGET, "on the new target");
		clfSettled(&c, 3.0f);
		CHECK(clfRun(&c, 3.0f, 1.0f, false, grace + persistFast - 0.5) == ASCENT_GUIDE_CLASS_NEUTRAL, "too fast after a target change");
		CHECK(clfRun(&c, 3.0f, 1.0f, false, 1.0) == ASCENT_GUIDE_CLASS_TOO_FAST, "too fast after the grace time");
		clfSettled(&c, 1.0f);
		CHECK(clfRun(&c, 1.0f, 3.0f, false, grace + persistSlow - 0.5) == ASCENT_GUIDE_CLASS_NEUTRAL, "too slow after a target change");
		CHECK(clfRun(&c, 1.0f, 3.0f, false, 1.0) == ASCENT_GUIDE_CLASS_TOO_SLOW, "too slow after the grace time");
		/* the warning is not delayed by the grace time */
		clfSettled(&c, 3.0f);
		clfRun(&c, 3.0f, 1.0f, false, 0.2);
		CHECK(ascentGuide_classify(&c.state, true, 40.0f, true, 1.0f, true, false, classNow += 100u) == ASCENT_GUIDE_CLASS_WARNING, "warning in the grace time");
		/* a target which becomes available starts the grace time */
		clfInit(&c);
		CHECK(clfRun(&c, 0.5f, 1.0f, false, grace + persistSlow - 0.5) == ASCENT_GUIDE_CLASS_NEUTRAL, "too slow right after the target became available");
	}

	/* hysteresis (target 1.0: on target 0.7 .. 1.3, hysteresis 0.15) */
	clfSettled(&c, 1.0f);
	clfRun(&c, 0.85f, 1.0f, false, 1.0);
	CHECK(clfRun(&c, 0.60f, 1.0f, false, 0.5) == ASCENT_GUIDE_CLASS_ON_TARGET, "stays green at 0.60");
	CHECK(clfRun(&c, 0.54f, 1.0f, false, 0.5) == ASCENT_GUIDE_CLASS_NEUTRAL, "leaves green at 0.54");
	CHECK(clfRun(&c, 0.60f, 1.0f, false, 0.5) == ASCENT_GUIDE_CLASS_NEUTRAL, "stays out at 0.60");
	clfRun(&c, 1.0f, 1.0f, false, 0.5);
	CHECK(clfRun(&c, 1.40f, 1.0f, false, 0.5) == ASCENT_GUIDE_CLASS_ON_TARGET, "stays green at 1.40");
	CHECK(clfRun(&c, 1.46f, 1.0f, false, persistFast + 0.5) == ASCENT_GUIDE_CLASS_TOO_FAST, "red at 1.46");
	CHECK(clfRun(&c, 1.20f, 1.0f, false, 0.5) == ASCENT_GUIDE_CLASS_TOO_FAST, "stays red at 1.20");
	CHECK(clfRun(&c, 1.10f, 1.0f, false, 0.5) == ASCENT_GUIDE_CLASS_ON_TARGET, "green at 1.10");

	/* noise of +-0.1 around the target does not change the colour */
	{
		unsigned changes = 0;
		uint8_t last = 255;
		unsigned i;

		clfSettled(&c, 1.0f);
		for(i = 0; i < 6000; i++)
		{
			uint8_t cls = clfRun(&c, 1.0f + (float)(0.1 * sin(i * 0.9)), 1.0f, false, 0.1);

			changes += (last != 255) && (cls != last);
			last = cls;
		}
		CHECK(changes == 0, "%u colour changes with noise at the target", changes);
	}
}

/* Is the ascent held back by a stop or ceiling? Read only input of the decompression state */
static void testConstrained(void)
{
	CHECK(ascentGuide_ascentConstrained(false, 30.0f, 0.0f, 0.0f, false), "unknown deco state is not constrained");
	CHECK(!ascentGuide_ascentConstrained(true, 30.0f, 0.0f, 0.0f, false), "no obligation is constrained");
	CHECK(!ascentGuide_ascentConstrained(true, 30.0f, 0.0f, 21.0f, false), "30 m with the next stop at 21 m");
	CHECK(ascentGuide_ascentConstrained(true, 24.0f, 0.0f, 21.0f, false), "24 m with the next stop at 21 m");
	CHECK(ascentGuide_ascentConstrained(true, 21.0f, 0.0f, 21.0f, false), "at the stop");
	CHECK(ascentGuide_ascentConstrained(true, 18.0f, 0.0f, 21.0f, false), "above the stop");
	CHECK(!ascentGuide_ascentConstrained(true, 30.0f, 20.0f, 0.0f, false), "30 m with a ceiling at 20 m");
	CHECK(!ascentGuide_ascentConstrained(true, 23.5f, 20.0f, 0.0f, false), "23.5 m with a ceiling at 20 m");
	CHECK(ascentGuide_ascentConstrained(true, 22.5f, 20.0f, 0.0f, false), "22.5 m with a ceiling at 20 m");
	CHECK(ascentGuide_ascentConstrained(true, 20.0f, 20.0f, 0.0f, false), "at the ceiling");
	/* a running safety stop countdown holds the diver, with or without a decompression obligation */
	CHECK(ascentGuide_ascentConstrained(true, 5.0f, 0.0f, 0.0f, true), "safety stop without obligation");
	CHECK(ascentGuide_ascentConstrained(true, 30.0f, 0.0f, 0.0f, true), "the safety stop flag does not depend on the depth");
	CHECK(ascentGuide_ascentConstrained(false, 5.0f, 0.0f, 0.0f, true), "safety stop with unknown deco state");
	CHECK(!ascentGuide_ascentConstrained(true, 5.0f, 0.0f, 0.0f, false), "no safety stop and no obligation");
}

/* Bar geometry --------------------------------------------------------------------*/

static void printBar(const char *title, bool speedValid, float speed, bool targetValid, float target)
{
	SAscentGuideBar bar;
	int16_t y;
	const int16_t bottom = 86;
	const int16_t top = 340;

	ascentGuide_barLayout(bottom, top, speedValid, speed, targetValid, target, &bar);
	printf("\n%s (speed %.1f, target %.1f): fill end %d, zero %d, target %d, saturation %d\n", title, speed, target, bar.fillEndY, bar.zeroY, bar.targetY, bar.saturation);
	for(y = top; y >= bottom; y -= 6)
	{
		char line[40];
		bool inFill = (bar.fillEndY >= bar.zeroY) ? (y > bar.zeroY - 3 && y <= bar.fillEndY) : (y < bar.zeroY + 3 && y >= bar.fillEndY);

		memset(line, ' ', sizeof(line));
		line[sizeof(line) - 1] = 0;
		line[0] = '|';
		line[9] = '|';
		if(inFill)
		{
			memset(&line[1], '#', 8);
		}
		if(targetValid && y <= bar.tolHighY + 3 && y >= bar.tolLowY - 3)
		{
			line[10] = '~';
		}
		if(targetValid && (y <= bar.targetY + 3) && (y > bar.targetY - 3))
		{
			memset(&line[0], '=', 10);
		}
		if((y <= bar.zeroY + 3) && (y > bar.zeroY - 3))
		{
			memset(&line[2], '-', 6);
		}
		printf("  %s\n", line);
	}
}

static void testBarLayout(void)
{
	static const float targets[] = {0.5f, 1.0f, 3.0f, 9.0f, 20.0f};
	SAscentGuideBar bar, ref;
	unsigned t;
	float v;

	ascentGuide_barLayout(86, 340, true, 0.0f, true, 1.0f, &ref);
	CHECK(ref.zeroY == 340 - 191, "zero position %d", ref.zeroY);			/* 75 % of 254 = 190.5 */
	CHECK(ref.targetY == 340 - 76, "target position %d", ref.targetY);		/* 30 % of 254 = 76.2 */
	CHECK(ref.fillEndY == ref.zeroY, "stationary bar is not empty");
	CHECK(ref.saturation == 0, "stationary bar saturated");

	for(t = 0; t < ARRAY_SIZE(targets); t++)
	{
		int16_t last;

		/* zero and target stay where they are if the target changes */
		ascentGuide_barLayout(86, 340, true, 0.0f, true, targets[t], &bar);
		CHECK(bar.zeroY == ref.zeroY && bar.targetY == ref.targetY, "target %.1f moves the ticks", targets[t]);

		/* the bar end is on the target tick at the target rate */
		ascentGuide_barLayout(86, 340, true, targets[t], true, targets[t], &bar);
		CHECK(abs(bar.fillEndY - bar.targetY) <= 1, "target %.1f: bar end %d, tick %d", targets[t], bar.fillEndY, bar.targetY);
		CHECK(bar.saturation == 0, "on target saturated");

		/* the tolerance band surrounds the target tick */
		CHECK(bar.tolLowY <= bar.targetY && bar.tolHighY >= bar.targetY && bar.tolHighY <= 340 && bar.tolLowY >= 86, "tolerance band");

		/* the bar end is monotonic in the speed and saturates at both ends */
		last = -32000;
		for(v = -3.0f * targets[t]; v <= 3.0f * targets[t]; v += targets[t] / 40.0f)
		{
			ascentGuide_barLayout(86, 340, true, v, true, targets[t], &bar);
			CHECK(bar.fillEndY >= last, "not monotonic at %.2f", v);
			CHECK(bar.fillEndY >= 86 && bar.fillEndY <= 340, "bar end %d outside", bar.fillEndY);
			CHECK((bar.saturation == 1) == (v * (float)(ref.targetY - ref.zeroY) / targets[t] > 340 - ref.zeroY + 0.5f) || fabsf(v * (float)(ref.targetY - ref.zeroY) / targets[t] - (340 - ref.zeroY)) < 1.0f, "saturation flag at %.2f", v);
			last = bar.fillEndY;
		}
		ascentGuide_barLayout(86, 340, true, 100.0f, true, targets[t], &bar);
		CHECK(bar.fillEndY == 340 && bar.saturation == 1, "positive saturation");
		ascentGuide_barLayout(86, 340, true, -100.0f, true, targets[t], &bar);
		CHECK(bar.fillEndY == 86 && bar.saturation == -1, "negative saturation");
	}

	/* ascent above the range is saturated for 1 m/min, the range for descent is 25 % of the bar */
	ascentGuide_barLayout(86, 340, true, 1.5f, true, 1.0f, &bar);
	CHECK(bar.saturation == 0, "1.5 m/min saturated at a target of 1");
	ascentGuide_barLayout(86, 340, true, 1.7f, true, 1.0f, &bar);
	CHECK(bar.saturation == 1, "1.7 m/min not saturated at a target of 1");

	/* a deviation of 0.1 m/min at 1 m/min is visible */
	ascentGuide_barLayout(86, 340, true, 1.1f, true, 1.0f, &bar);
	CHECK(bar.fillEndY - ref.targetY >= 10, "0.1 m/min deviation only %d pixel", bar.fillEndY - ref.targetY);

	/* invalid speed: empty bar at zero, never saturated */
	ascentGuide_barLayout(86, 340, false, 7.0f, true, 1.0f, &bar);
	CHECK(bar.fillEndY == bar.zeroY && bar.saturation == 0, "invalid speed draws a bar");

	/* no target: fixed scale */
	ascentGuide_barLayout(86, 340, true, ASCENT_GUIDE_BAR_DEFAULT_REF, false, 0.0f, &bar);
	CHECK(abs(bar.fillEndY - bar.targetY) <= 1, "no target scale");
	CHECK(bar.tolLowY == bar.targetY && bar.tolHighY == bar.targetY, "tolerance band without target");

	if(report)
	{
		printBar("Ascent below the target", true, 0.5f, true, 1.0f);
		printBar("Ascent on the target", true, 1.0f, true, 1.0f);
		printBar("Ascent above the target", true, 1.5f, true, 1.0f);
		printBar("Positive saturation", true, 3.0f, true, 1.0f);
		printBar("Stationary", true, 0.0f, true, 1.0f);
		printBar("Descent", true, -0.4f, true, 1.0f);
		printBar("Negative saturation", true, -2.0f, true, 1.0f);
		printBar("Target 9 m/min, ascent 9 m/min", true, 9.0f, true, 9.0f);
	}
}

/* Unit conversion and formatting ----------------------------------------------------*/

static void testUnits(void)
{
	char text[12];
	unsigned v;

	/* metric: unchanged */
	CHECK(ascentGuide_rateToDisplay_dm(10, false) == 10, "metric rate");
	CHECK(ascentGuide_rateFromDisplay_dm(30, false) == 30, "metric rate back");
	CHECK(ascentGuide_depthToDisplay(30, false) == 30, "metric depth");

	/* imperial: 1 m/min = 3.28 ft/min, 30 m = 98 ft */
	CHECK(ascentGuide_rateToDisplay_dm(10, true) == 33, "1.0 m/min = %u", ascentGuide_rateToDisplay_dm(10, true));
	CHECK(ascentGuide_rateToDisplay_dm(30, true) == 98, "3.0 m/min = %u", ascentGuide_rateToDisplay_dm(30, true));
	CHECK(ascentGuide_depthToDisplay(30, true) == 98, "30 m = %u", ascentGuide_depthToDisplay(30, true));
	CHECK(ascentGuide_depthToDisplay(6, true) == 20, "6 m = %u", ascentGuide_depthToDisplay(6, true));

	/* every valid value survives the conversion to the display unit and back */
	for(v = ASCENT_GUIDE_RATE_MIN_DM; v <= ASCENT_GUIDE_RATE_MAX_DM; v++)
	{
		CHECK(ascentGuide_rateFromDisplay_dm(ascentGuide_rateToDisplay_dm((uint8_t)v, true), true) == v, "rate %u does not survive imperial editing", v);
	}
	for(v = ASCENT_GUIDE_DEPTH_MIN_M; v <= ASCENT_GUIDE_DEPTH_MAX_M; v++)
	{
		CHECK(ascentGuide_depthFromDisplay(ascentGuide_depthToDisplay((uint8_t)v, true), true) == v, "depth %u does not survive imperial editing", v);
	}

	/* limits and "not set" */
	CHECK(ascentGuide_rateFromDisplay_dm(0, false) == 0 && ascentGuide_rateFromDisplay_dm(0, true) == 0, "rate 0");
	CHECK(ascentGuide_rateFromDisplay_dm(1, false) == ASCENT_GUIDE_RATE_MIN_DM, "rate below minimum");
	CHECK(ascentGuide_rateFromDisplay_dm(1, true) == ASCENT_GUIDE_RATE_MIN_DM, "rate of 0.1 ft/min is set, to the minimum (imperial)");
	CHECK(ascentGuide_depthFromDisplay(1, false) == ASCENT_GUIDE_DEPTH_MIN_M, "depth below minimum");
	CHECK(ascentGuide_depthFromDisplay(1, true) == ASCENT_GUIDE_DEPTH_MIN_M, "depth of 1 ft is set, to the minimum (imperial)");
	CHECK(ascentGuide_depthFromDisplay(0, true) == 0, "depth 0 (imperial)");
	CHECK(ascentGuide_rateFromDisplay_dm(999, false) == ASCENT_GUIDE_RATE_MAX_DM, "rate above maximum");
	CHECK(ascentGuide_rateFromDisplay_dm(999, true) == ASCENT_GUIDE_RATE_MAX_DM, "rate above maximum (imperial)");
	CHECK(ascentGuide_depthFromDisplay(0, false) == 0, "depth 0");
	CHECK(ascentGuide_depthFromDisplay(999, false) == ASCENT_GUIDE_DEPTH_MAX_M, "depth above maximum");
	CHECK(ascentGuide_depthFromDisplay(9999, true) == ASCENT_GUIDE_DEPTH_MAX_M, "depth above maximum (imperial)");

	/* speed text and direction */
	CHECK(ascentGuide_formatSpeed(text, sizeof(text), 2.84f) == 1 && strcmp(text, "2.8") == 0, "2.84: %s", text);
	CHECK(ascentGuide_formatSpeed(text, sizeof(text), 2.86f) == 1 && strcmp(text, "2.9") == 0, "2.86: %s", text);
	CHECK(ascentGuide_formatSpeed(text, sizeof(text), -1.04f) == -1 && strcmp(text, "-1.0") == 0, "-1.04: %s", text);
	CHECK(ascentGuide_formatSpeed(text, sizeof(text), 0.04f) == 0 && strcmp(text, "0.0") == 0, "0.04: %s", text);
	CHECK(ascentGuide_formatSpeed(text, sizeof(text), -0.04f) == 0 && strcmp(text, "0.0") == 0, "-0.04: %s", text);
	CHECK(ascentGuide_formatSpeed(text, sizeof(text), 9.94f) == 1 && strcmp(text, "9.9") == 0, "9.94: %s", text);
	CHECK(ascentGuide_formatSpeed(text, sizeof(text), 9.96f) == 1 && strcmp(text, "10") == 0, "9.96: %s", text);
	CHECK(ascentGuide_formatSpeed(text, sizeof(text), 12.4f) == 1 && strcmp(text, "12") == 0, "12.4: %s", text);
	CHECK(ascentGuide_formatSpeed(text, sizeof(text), -63.6f) == -1 && strcmp(text, "-64") == 0, "-63.6: %s", text);
	CHECK(ascentGuide_formatSpeed(text, sizeof(text), 12.46f) == 1 && strcmp(text, "12") == 0, "12.46: %s", text);		/* not rounded twice: 12.46 -> 12.5 -> 13 */
	CHECK(ascentGuide_formatSpeed(text, sizeof(text), -99.46f) == -1 && strcmp(text, "-99") == 0, "-99.46: %s", text);
	CHECK(ascentGuide_formatSpeed(text, sizeof(text), 99.5f) == 1 && strcmp(text, "100") == 0, "99.5: %s", text);
	CHECK(ascentGuide_formatSpeed(text, sizeof(text), 5000.0f) == 1 && strcmp(text, "999") == 0, "5000: %s", text);

	/* a descent has a minus sign, a speed which shows as 0.0 has none, whatever its sign */
	CHECK(ascentGuide_formatSpeed(text, sizeof(text), -3.04f) == -1 && strcmp(text, "-3.0") == 0, "-3.04: %s", text);
	CHECK(ascentGuide_formatSpeed(text, sizeof(text), -0.05f) == -1 && strcmp(text, "-0.1") == 0, "-0.05: %s", text);	/* rounds to 0.1, not to 0.0 */
	CHECK(ascentGuide_formatSpeed(text, sizeof(text), -0.049f) == 0 && strcmp(text, "0.0") == 0, "-0.049: %s", text);
	CHECK(ascentGuide_formatSpeed(text, sizeof(text), 0.0f) == 0 && strcmp(text, "0.0") == 0, "0: %s", text);
	CHECK(ascentGuide_formatSpeed(text, sizeof(text), -0.0f) == 0 && strcmp(text, "0.0") == 0, "-0: %s", text);
	CHECK(ascentGuide_formatSpeed(text, sizeof(text), -9.96f) == -1 && strcmp(text, "-10") == 0, "-9.96: %s", text);
	CHECK(ascentGuide_formatSpeed(text, sizeof(text), -99.4f) == -1 && strcmp(text, "-99") == 0, "-99.4: %s", text);
	CHECK(ascentGuide_formatSpeed(text, sizeof(text), -100.0f) == -1 && strcmp(text, "-100") == 0, "-100: %s", text);
	CHECK(ascentGuide_formatSpeed(text, sizeof(text), -5000.0f) == -1 && strcmp(text, "-999") == 0, "-5000: %s", text);
	CHECK(ascentGuide_formatSpeed(text, 4, -99.4f) == -1 && strcmp(text, "-99") == 0, "short buffer: %s", text);

	/* widths in font T105: the longest texts, with and without sign, against the direction arrow (from x 175) and the bar track (x 229) */
	CHECK(ascentGuide_speedTextWidth("9.9") == 52 + 20 + 52 + 4 && ascentGuide_speedTextWidth("-9.9") == 36 + 52 + 20 + 52 + 6, "widths of 9.9: %u %u", ascentGuide_speedTextWidth("9.9"), ascentGuide_speedTextWidth("-9.9"));
	CHECK(ascentGuide_speedTextWidth("999") == 160 && ascentGuide_speedTextWidth("-999") == 198 && ascentGuide_speedTextWidth("---") == 112, "widths of 999: %u %u", ascentGuide_speedTextWidth("999"), ascentGuide_speedTextWidth("-999"));
	CHECK(ascentGuide_speedTextWidth("-999") < ascentGuideFieldBar.x0 - 2, "-999 reaches the bar");
	CHECK(ascentGuide_arrowFits("-9.9") && ascentGuide_arrowFits("-99") && ascentGuide_arrowFits("999") && ascentGuide_arrowFits("0.0"), "the arrow does not fit");
	CHECK(!ascentGuide_arrowFits("-100") && !ascentGuide_arrowFits("-999"), "the arrow is shown with a long negative number");
	{
		/* every displayable value: the arrow is drawn exactly when it does not touch the number, and the number never reaches the bar */
		int tenths;
		char t[12];

		for(tenths = -9990; tenths <= 9990; tenths++)
		{
			int8_t dir = ascentGuide_formatSpeed(t, sizeof(t), (float)tenths / 10.0f);
			int width = ascentGuide_speedTextWidth(t);

			CHECK(width < ascentGuideFieldBar.x0 - 2 - 4, "%s reaches the bar", t);
			CHECK((dir < 0) == (t[0] == '-'), "sign of %s", t);
			if(ascentGuide_arrowFits(t))
			{
				CHECK(width + ASCENT_GUIDE_FIELD_NUMBER_ARROW_GAP <= ASCENT_GUIDE_FIELD_ARROW_X - ASCENT_GUIDE_FIELD_ARROW_WIDTH / 2, "%s touches the arrow", t);
			}
		}
	}
}

/* Field drawing ------------------------------------------------------------------
 * The painter interface draws into a canvas. The checks verify that the shapes
 * of the bottom left field stay inside the field, do not touch the header and
 * the number, and that the numbers fit. */

#define CANVAS_W			(ASCENT_GUIDE_FIELD_WIDTH)
#define CANVAS_H			(ASCENT_GUIDE_FIELD_HEIGHT)

enum { PIX_NONE = 0, PIX_TRACK, PIX_TOLERANCE, PIX_FILL, PIX_TICK, PIX_CUT, PIX_TEXT };

typedef struct
{
	uint8_t pixel[CANVAS_H][CANVAS_W];
	uint8_t fillClass;
	int outside;							/* pixels drawn outside of the field */
	int overlapText;						/* pixels drawn into the text rectangles */
	int numberWidth;
} Canvas;

#define numberWidth(text) ((int)ascentGuide_speedTextWidth(text))

/* Widths of the texts in font T24 (from the font data): the label "Ascent rate" 125, German "Aufstiegsrate" 144,
 * the unit "m/min" 73 and "ft/min" 72. The label is on the first line, the unit on the line beneath it. */
#define LABEL_WIDTH_EN		(125)
#define LABEL_WIDTH_DE		(144)
#define UNIT_WIDTH_METRIC	(73)
#define UNIT_WIDTH_IMPERIAL	(72)
#define HEADER_WIDTH_MAX	(ASCENT_GUIDE_FIELD_HEADER_WIDTH)	/* rectangle of the label line */
#define UNIT_WIDTH_MAX		(ASCENT_GUIDE_FIELD_UNIT_WIDTH)		/* rectangle of the unit line */
#define HEADER_Y0			(ASCENT_GUIDE_FIELD_HEADER_Y0)
#define UNIT_Y0				(ASCENT_GUIDE_FIELD_UNIT_Y0)

static bool inTextRect(const Canvas *c, int x, int y)
{
	return (x < HEADER_WIDTH_MAX && y >= HEADER_Y0) || (x < UNIT_WIDTH_MAX && y >= UNIT_Y0 && y < UNIT_Y0 + ASCENT_GUIDE_FIELD_TEXT_ROWS)
			|| (x < c->numberWidth && y < ASCENT_GUIDE_FIELD_NUMBER_ROWS);
}

static void putPixel(Canvas *c, int x, int y, uint8_t value)
{
	if(x < 0 || x >= CANVAS_W || y < 0 || y >= CANVAS_H)
	{
		c->outside++;
		return;
	}
	if(inTextRect(c, x, y))
	{
		c->overlapText++;
	}
	c->pixel[y][x] = value;
}

static uint8_t pixelOfColor(uint8_t color)
{
	switch(color)
	{
		case ASCENT_GUIDE_COLOR_TRACK:		return PIX_TRACK;
		case ASCENT_GUIDE_COLOR_TOLERANCE:	return PIX_TOLERANCE;
		case ASCENT_GUIDE_COLOR_TICK:		return PIX_TICK;
		case ASCENT_GUIDE_COLOR_CUT:		return PIX_CUT;
		default:							return PIX_FILL;
	}
}

static void canvasFillRect(void *ctx, int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint8_t color)
{
	int x, y;

	for(x = x0; x < x1; x++)
	{
		for(y = y0; y < y1; y++)
		{
			putPixel((Canvas *)ctx, x, y, pixelOfColor(color));
		}
	}
}

static void canvasFillTriangle(void *ctx, int16_t ax, int16_t ay, int16_t bx, int16_t by, int16_t cx, int16_t cy, uint8_t color)
{
	int x, y;
	int minX = ax < bx ? (ax < cx ? ax : cx) : (bx < cx ? bx : cx);
	int maxX = ax > bx ? (ax > cx ? ax : cx) : (bx > cx ? bx : cx);
	int minY = ay < by ? (ay < cy ? ay : cy) : (by < cy ? by : cy);
	int maxY = ay > by ? (ay > cy ? ay : cy) : (by > cy ? by : cy);

	for(y = minY; y <= maxY; y++)
	{
		for(x = minX; x <= maxX; x++)
		{
			/* barycentric test */
			long d1 = (long)(x - bx) * (ay - by) - (long)(ax - bx) * (y - by);
			long d2 = (long)(x - cx) * (by - cy) - (long)(bx - cx) * (y - cy);
			long d3 = (long)(x - ax) * (cy - ay) - (long)(cx - ax) * (y - ay);
			bool neg = (d1 < 0) || (d2 < 0) || (d3 < 0);
			bool pos = (d1 > 0) || (d2 > 0) || (d3 > 0);

			if(!(neg && pos))
			{
				putPixel((Canvas *)ctx, x, y, pixelOfColor(color));
			}
		}
	}
}

static const SAscentGuidePainter canvasPainter = {canvasFillRect, canvasFillTriangle};

static void boxOutline(Canvas *c, int x0, int y0, int x1, int y1)
{
	int x, y;

	for(x = x0; x < x1 && x < CANVAS_W; x++)
	{
		c->pixel[y0][x] = PIX_TEXT;
		c->pixel[y1 - 1][x] = PIX_TEXT;
	}
	for(y = y0; y < y1 && y < CANVAS_H; y++)
	{
		c->pixel[y][x0] = PIX_TEXT;
		c->pixel[y][x1 - 1] = PIX_TEXT;
	}
}

/* The field as t7_ascentRateField() draws it: bar, arrow and the boxes of the texts */
static void drawField(Canvas *c, const SAscentGuide *guide, float displaySpeed)
{
	char number[12];
	int8_t direction = 0;

	memset(c, 0, sizeof(*c));
	if(guide->speedValid)
	{
		direction = ascentGuide_formatSpeed(number, sizeof(number), displaySpeed);
	}
	else
	{
		strcpy(number, "---");
	}
	c->numberWidth = numberWidth(number);
	CHECK(c->numberWidth < ascentGuideFieldBar.x0 - 2, "number %s (%d) reaches the bar", number, c->numberWidth);

	ascentGuide_drawBar(guide, &ascentGuideFieldBar, &canvasPainter, c);
	if((direction != 0) && ascentGuide_arrowFits(number))
	{
		CHECK(c->numberWidth < ASCENT_GUIDE_FIELD_ARROW_X - ASCENT_GUIDE_FIELD_ARROW_WIDTH / 2, "number %s (%d) reaches the arrow", number, c->numberWidth);
		ascentGuide_drawArrow(&canvasPainter, c, ASCENT_GUIDE_FIELD_ARROW_X, ASCENT_GUIDE_FIELD_ARROW_Y0,
				ASCENT_GUIDE_FIELD_ARROW_HEIGHT, ASCENT_GUIDE_FIELD_ARROW_WIDTH, direction);
	}
	boxOutline(c, 0, 0, c->numberWidth, ASCENT_GUIDE_FIELD_NUMBER_ROWS);
	boxOutline(c, 0, HEADER_Y0, HEADER_WIDTH_MAX, CANVAS_H);
	boxOutline(c, 0, UNIT_Y0, UNIT_WIDTH_MAX, UNIT_Y0 + ASCENT_GUIDE_FIELD_TEXT_ROWS);
}

#define IMAGE_SCALE (2)

static void writePpm(const Canvas *c, const char *name)
{
	char path[512];
	FILE *f;
	int x, y, sx, sy;
	static const uint8_t colorNormal[3] = {255, 255, 255};
	static const uint8_t colorOnTarget[3] = {0, 255, 0};
	static const uint8_t colorSlow[3] = {255, 255, 0};
	static const uint8_t colorFast[3] = {255, 0, 0};
	const uint8_t *fill = (c->fillClass == ASCENT_GUIDE_CLASS_ON_TARGET) ? colorOnTarget : (c->fillClass == ASCENT_GUIDE_CLASS_TOO_SLOW) ? colorSlow :
			((c->fillClass == ASCENT_GUIDE_CLASS_TOO_FAST) || (c->fillClass == ASCENT_GUIDE_CLASS_WARNING)) ? colorFast : colorNormal;

	snprintf(path, sizeof(path), "%s/%s.ppm", renderDir, name);
	f = fopen(path, "wb");
	if(!f)
	{
		printf("cannot write %s\n", path);
		return;
	}
	/* the field with a margin: the frame of the central box is on the right, the depth field above */
	fprintf(f, "P6\n%d %d\n255\n", (CANVAS_W + 4) * IMAGE_SCALE, (CANVAS_H + 4) * IMAGE_SCALE);
	for(y = CANVAS_H + 1; y >= -2; y--)
	{
		for(sy = 0; sy < IMAGE_SCALE; sy++)
		{
			for(x = -2; x < CANVAS_W + 2; x++)
			{
				uint8_t rgb[3] = {0, 0, 0};
				uint8_t p = (x >= 0 && x < CANVAS_W && y >= 0 && y < CANVAS_H) ? c->pixel[y][x] : PIX_NONE;

				if(x == CANVAS_W + 1 || y == CANVAS_H)
				{
					rgb[0] = rgb[1] = rgb[2] = 0x55;		/* frame */
				}
				switch(p)
				{
					case PIX_TRACK:		rgb[0] = rgb[1] = rgb[2] = 0x55; break;
					case PIX_TOLERANCE:	rgb[0] = rgb[1] = rgb[2] = 0x33; break;
					case PIX_FILL:		memcpy(rgb, fill, 3); break;
					case PIX_TICK:		rgb[0] = rgb[1] = rgb[2] = 255; break;
					case PIX_CUT:		rgb[0] = rgb[1] = rgb[2] = 0; break;
					case PIX_TEXT:		rgb[0] = rgb[1] = rgb[2] = 0xAA; break;
					default:			break;
				}
				for(sx = 0; sx < IMAGE_SCALE; sx++)
				{
					fwrite(rgb, 1, 3, f);
				}
			}
		}
	}
	fclose(f);
}

static void testFieldDrawing(void)
{
	static const struct
	{
		const char *name;
		bool speedValid;
		float speed;
		bool targetValid;
		float target;
		uint8_t cls;
	} cases[] = {
		{"01_stationary",			true,  0.0f,  true,  1.0f, ASCENT_GUIDE_CLASS_NEUTRAL},
		{"02_descent",				true, -0.6f,  true,  1.0f, ASCENT_GUIDE_CLASS_NEUTRAL},
		{"03_too_slow",				true,  0.5f,  true,  1.0f, ASCENT_GUIDE_CLASS_TOO_SLOW},
		{"04_below_tolerance_wait",	true,  0.5f,  true,  1.0f, ASCENT_GUIDE_CLASS_NEUTRAL},
		{"05_on_target",			true,  1.0f,  true,  1.0f, ASCENT_GUIDE_CLASS_ON_TARGET},
		{"06_too_fast",				true,  1.6f,  true,  1.0f, ASCENT_GUIDE_CLASS_TOO_FAST},
		{"07_saturation_up",		true,  4.2f,  true,  1.0f, ASCENT_GUIDE_CLASS_TOO_FAST},
		{"08_saturation_down",		true, -3.0f,  true,  1.0f, ASCENT_GUIDE_CLASS_NEUTRAL},
		{"09_warning",				true, 31.0f,  true,  9.0f, ASCENT_GUIDE_CLASS_WARNING},
		{"10_unavailable",			false, 0.0f,  true,  1.0f, ASCENT_GUIDE_CLASS_NEUTRAL},
		{"11_no_target",			true,  2.4f,  false, 0.0f, ASCENT_GUIDE_CLASS_NEUTRAL},
		{"12_target_9_on",			true,  9.0f,  true,  9.0f, ASCENT_GUIDE_CLASS_ON_TARGET},
		{"13_target_0_5_on",		true,  0.5f,  true,  0.5f, ASCENT_GUIDE_CLASS_ON_TARGET},
		{"14_two_digits",			true, 12.4f,  true,  9.0f, ASCENT_GUIDE_CLASS_TOO_FAST},
		{"15_three_digits",			true, 123.0f, true,  9.0f, ASCENT_GUIDE_CLASS_WARNING},
		{"16_descent_two_digits",	true, -12.4f, true,  9.0f, ASCENT_GUIDE_CLASS_NEUTRAL},
		{"17_descent_three_digits",	true, -123.0f, true, 9.0f, ASCENT_GUIDE_CLASS_NEUTRAL},
		{"18_descent_decimal",		true, -9.9f,  true,  9.0f, ASCENT_GUIDE_CLASS_NEUTRAL}
	};
	static Canvas canvas;
	unsigned i;

	for(i = 0; i < ARRAY_SIZE(cases); i++)
	{
		SAscentGuide guide;

		memset(&guide, 0, sizeof(guide));
		guide.speedValid = cases[i].speedValid;
		guide.speed_m_per_min = cases[i].speed;
		guide.targetValid = cases[i].targetValid;
		guide.target_m_per_min = cases[i].target;
		guide.cls = cases[i].cls;
		drawField(&canvas, &guide, cases[i].speed);
		canvas.fillClass = guide.cls;
		CHECK(canvas.outside == 0, "%s: %d pixel outside of the field", cases[i].name, canvas.outside);
		CHECK(canvas.overlapText == 0, "%s: %d pixel in the text rectangles", cases[i].name, canvas.overlapText);
		if(renderDir)
		{
			writePpm(&canvas, cases[i].name);
		}
	}

	/* the bar is in the column of the ascent bar of the depth field (x 234 .. 246) but thinner, and the ticks reach 247 at the most */
	CHECK(ascentGuideFieldBar.x0 >= 230 && ascentGuideFieldBar.x1 <= 242, "bar column");
	CHECK((ascentGuideFieldBar.x1 - ascentGuideFieldBar.x0) < 12, "bar as thick as the bar of the depth field");
	CHECK(ascentGuideFieldBar.x1 + ascentGuideFieldBar.targetExt <= ASCENT_GUIDE_FIELD_WIDTH, "target tick outside of the field");
	CHECK(ascentGuideFieldBar.x0 - ascentGuideFieldBar.targetExt > ASCENT_GUIDE_FIELD_ARROW_X + ASCENT_GUIDE_FIELD_ARROW_WIDTH / 2, "target tick reaches the arrow");
	CHECK(ascentGuideFieldBar.x0 - 2 > HEADER_WIDTH_MAX, "bar reaches the header");
	CHECK(ascentGuideFieldBar.x0 > HEADER_WIDTH_MAX, "saturation arrows reach the header");	/* the arrow head is as wide as the bar, from x0 */
	CHECK(ascentGuideFieldBar.top + ascentGuideFieldBar.arrow < CANVAS_H && ascentGuideFieldBar.bottom - ascentGuideFieldBar.arrow - 1 >= 0, "saturation arrows outside of the field");
	CHECK(ASCENT_GUIDE_FIELD_ARROW_Y0 + ASCENT_GUIDE_FIELD_ARROW_HEIGHT < ASCENT_GUIDE_FIELD_NUMBER_ROWS, "arrow higher than the number");
	CHECK(numberWidth("999") < ASCENT_GUIDE_FIELD_ARROW_X - ASCENT_GUIDE_FIELD_ARROW_WIDTH / 2 && numberWidth("12") < numberWidth("999") && numberWidth("9.9") < numberWidth("999"), "number widths");
	/* label and unit: widths, and clearance from the bar track (x0 - 2), the arrow heads of the bar (from x0), the direction arrow and the number */
	CHECK(LABEL_WIDTH_EN <= HEADER_WIDTH_MAX && LABEL_WIDTH_DE <= HEADER_WIDTH_MAX, "label width");
	CHECK(UNIT_WIDTH_METRIC <= UNIT_WIDTH_MAX && UNIT_WIDTH_IMPERIAL <= UNIT_WIDTH_MAX, "unit width");
	CHECK(ascentGuideFieldBar.x0 - 2 - LABEL_WIDTH_DE >= 80, "the German label is %d pixel from the bar track", ascentGuideFieldBar.x0 - 2 - LABEL_WIDTH_DE);
	CHECK(UNIT_WIDTH_MAX < ASCENT_GUIDE_FIELD_ARROW_X - ASCENT_GUIDE_FIELD_ARROW_WIDTH / 2, "unit line reaches the direction arrow column");
	CHECK(UNIT_Y0 >= ASCENT_GUIDE_FIELD_NUMBER_ROWS + 1, "unit line touches the number");
	CHECK(UNIT_Y0 + ASCENT_GUIDE_FIELD_TEXT_ROWS == HEADER_Y0 && HEADER_Y0 + ASCENT_GUIDE_FIELD_TEXT_ROWS <= CANVAS_H, "the lines of the label and the unit do not follow each other");
	CHECK(ASCENT_GUIDE_FIELD_ARROW_Y0 + ASCENT_GUIDE_FIELD_ARROW_HEIGHT < UNIT_Y0, "direction arrow reaches the unit line");
	/* positions of the lines as t7_ascentRateField() derives them from the height of the window of the field (137 rows, 150 rows flipped):
	 * label line at height - 28, line spacing height - 56 for the unit line, in both orientations */
	{
		static const int windowRows[] = {137, 150};
		unsigned w;

		for(w = 0; w < ARRAY_SIZE(windowRows); w++)
		{
			int label = windowRows[w] - ASCENT_GUIDE_FIELD_TEXT_ROWS;
			int unit = windowRows[w] - 2 * ASCENT_GUIDE_FIELD_TEXT_ROWS;

			CHECK(label == unit + ASCENT_GUIDE_FIELD_TEXT_ROWS, "window %d: label and unit line do not follow each other", windowRows[w]);
			CHECK(unit >= ASCENT_GUIDE_FIELD_NUMBER_ROWS + 1, "window %d: unit line at %d touches the number", windowRows[w], unit);
			if(windowRows[w] == 137)
			{
				CHECK((label == HEADER_Y0) && (unit == UNIT_Y0), "unflipped lines %d %d", label, unit);
			}
		}
	}
}

/* Controller: the field reads one result -------------------------------------------------*/

static void testController(void)
{
	SAscentGuide guide;
	SAscentGuideCfg cfg = exampleProfile();
	Segment seg[2] = {{60.0, 3.0}, {1e9, 1.0}};
	Trace tr = baseTrace(seg, 2, 200.0);
	unsigned n, i;
	bool sawOnTarget3 = false, sawOnTarget1 = false;
	bool warningSeen = false;
	bool unfinished = false;

	tr.startDepth_m = 9.0;				/* 9 m -> 6.0 m after 60 s at 3 m/min (line <= 30 m), then 1 m/min in the line <= 6 m */
	n = generate(&tr, samples);
	ascentGuide_reset(&guide);
	for(i = 0; i < n; i++)
	{
		bool warning = (samples[i].t > 190.0);

		ascentGuide_addSample(&guide, samples[i].tick, samples[i].depth);
		ascentGuide_evaluate(&guide, &cfg, samples[i].tick, isfinite(samples[i].depth), samples[i].depth, warning, false);
		if(guide.cls == ASCENT_GUIDE_CLASS_ON_TARGET && fabsf(guide.target_m_per_min - 3.0f) < 1e-5f)
		{
			sawOnTarget3 = true;
		}
		if(guide.cls == ASCENT_GUIDE_CLASS_ON_TARGET && fabsf(guide.target_m_per_min - 1.0f) < 1e-5f)
		{
			sawOnTarget1 = true;
		}
		if(warning && guide.cls == ASCENT_GUIDE_CLASS_WARNING)
		{
			warningSeen = true;
		}
		if(!guide.targetValid && samples[i].t > 1.0)
		{
			unfinished = true;
		}
	}
	CHECK(sawOnTarget3, "no on target state at 3 m/min");
	CHECK(sawOnTarget1, "no on target state at 1 m/min");
	CHECK(warningSeen, "warning not reported");
	CHECK(!unfinished, "no target");

	ascentGuide_reset(&guide);
	CHECK(!guide.speedValid && !guide.targetValid && guide.cls == ASCENT_GUIDE_CLASS_NEUTRAL, "reset state");

	/* no target configured: the speed is available, the colour is normal */
	{
		SAscentGuideCfg none;
		bool anyColour = false;

		memset(&none, 0, sizeof(none));
		ascentGuide_reset(&guide);
		for(i = 0; i < n; i++)
		{
			ascentGuide_addSample(&guide, samples[i].tick, samples[i].depth);
			ascentGuide_evaluate(&guide, &none, samples[i].tick, true, samples[i].depth, false, false);
			anyColour |= (guide.cls != ASCENT_GUIDE_CLASS_NEUTRAL);
		}
		CHECK(guide.speedValid && !guide.targetValid && !anyColour, "no target: speed %d target %d colour %d", guide.speedValid, guide.targetValid, anyColour);
	}
}

int main(int argc, char **argv)
{
	report = (argc > 1) && (strcmp(argv[1], "--report") == 0);
	if((argc > 2) && (strcmp(argv[1], "--render") == 0))
	{
		renderDir = argv[2];
	}

	testConstantDepthNoNoise();
	testSteadyState();
	testTransitions();
	testWaves();
	testDataQuality();
	testRobustness();
	testTargetSelection();
	testSanitize();
	testIssueMarkers();
	testClassification();
	testConstrained();
	testHoldingTarget();
	testStationaryNeutral();
	testStartStop();
	testDeviationDelay();
	testSuppressedSlowAscent();
	testTargetChange();
	testBarLayout();
	testFieldDrawing();
	testUnits();
	testController();

	printf("ascent guide: %u checks, %u failures\n", checks, failures);
	return failures ? 1 : 0;
}
