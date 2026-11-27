/*
 * Measurement pipeline:
 *   1. (optional) auto-gain: pick the highest gain that keeps the brightest
 *      channel between ~20 % and ~80 % of full scale with the LED on
 *   2. dark frame with LED off  -> removes ambient light leaking into the
 *      probe and the sensor's own offset
 *   3. N lit frames, averaged
 *   4. normalise to basic counts = (lit - dark) / (gain * t_int)
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "measure.h"

#include <errno.h>
#include <string.h>
#include <zephyr/kernel.h>

#define LED_SETTLE_MS  15
#define AG_HIGH        0.80f
#define AG_LOW         0.20f
#define AG_MAX_STEPS   8

static uint32_t seq;

static float peak_frac(const struct as7343 *s, const uint16_t raw[AS7343_RAW_CHANNELS])
{
	uint16_t peak = 0;

	for (int i = 0; i < AS7343_NUM_CH; i++) {
		uint16_t v = raw[as7343_ch_raw_idx[i]];

		if (v > peak) {
			peak = v;
		}
	}
	return (float)peak / (float)as7343_full_scale(s);
}

static int apply_cfg(struct as7343 *s, const struct meas_cfg *cfg)
{
	int err = 0;

	if (s->gain_code != cfg->gain_code) {
		err |= as7343_set_gain(s, cfg->gain_code);
	}
	if (s->atime != cfg->atime || s->astep != cfg->astep) {
		err |= as7343_set_timing(s, cfg->atime, cfg->astep);
	}
	return err ? -EIO : 0;
}

static int autogain(struct as7343 *s, struct meas_cfg *cfg)
{
	uint16_t raw[AS7343_RAW_CHANNELS];
	bool sat;
	int err;

	for (int step = 0; step < AG_MAX_STEPS; step++) {
		err = as7343_read(s, raw, &sat);
		if (err) {
			return err;
		}
		float p = peak_frac(s, raw);

		if ((sat || p > AG_HIGH) && cfg->gain_code > 0) {
			/* too bright: halve the gain, or jump further if way over */
			cfg->gain_code -= (p >= 0.99f && cfg->gain_code > 2) ? 2 : 1;
		} else if (p < AG_LOW && cfg->gain_code < 12) {
			/* too dark: each gain step doubles the signal */
			int up = 1;

			/* jump several steps at once while the result stays < ~70 % */
			while (up < 4 && p * (float)(1 << (up + 1)) < 0.7f) {
				up++;
			}
			if (cfg->gain_code + up > 12) {
				up = 12 - cfg->gain_code;
			}
			cfg->gain_code += up;
		} else {
			break; /* in the sweet spot */
		}
		err = as7343_set_gain(s, cfg->gain_code);
		if (err) {
			return err;
		}
	}
	return 0;
}

int measure_run(struct as7343 *s, struct meas_cfg *cfg, struct meas_result *res,
		bool keep_led_on)
{
	uint16_t raw[AS7343_RAW_CHANNELS];
	float dark[AS7343_NUM_CH] = {0};
	float acc[AS7343_NUM_CH] = {0};
	bool sat_any = false, sat;
	float peak = 0.0f;
	int err;
	uint8_t n = cfg->avg ? cfg->avg : 1;

	err = apply_cfg(s, cfg);
	if (err) {
		return err;
	}

	/* LED on for auto-gain + lit frames */
	if (cfg->led_ma) {
		err = as7343_set_led(s, cfg->led_ma);
		if (err) {
			return err;
		}
		k_msleep(LED_SETTLE_MS);
	}

	if (cfg->autogain) {
		err = autogain(s, cfg);
		if (err) {
			goto out;
		}
	}

	for (int f = 0; f < n; f++) {
		err = as7343_read(s, raw, &sat);
		if (err) {
			goto out;
		}
		sat_any |= sat;
		float p = peak_frac(s, raw);

		if (p > peak) {
			peak = p;
		}
		for (int i = 0; i < AS7343_NUM_CH; i++) {
			acc[i] += raw[as7343_ch_raw_idx[i]];
		}
	}

	/* Dark frame (LED off) at the same gain/time */
	if (cfg->dark && cfg->led_ma) {
		as7343_set_led(s, 0);
		k_msleep(LED_SETTLE_MS);
		err = as7343_read(s, raw, &sat);
		if (err) {
			goto out;
		}
		for (int i = 0; i < AS7343_NUM_CH; i++) {
			dark[i] = raw[as7343_ch_raw_idx[i]];
		}
		if (keep_led_on) {
			as7343_set_led(s, cfg->led_ma);
		}
	}

	float gain_x = as7343_gain_x(s->gain_code);
	float tint = as7343_tint_ms(s);
	float norm = 1.0f / (gain_x * tint);

	memset(res, 0, sizeof(*res));
	res->seq = ++seq;
	res->t_ms = k_uptime_get();
	res->gain_x = gain_x;
	res->tint_ms = tint;
	res->led_ma = cfg->led_ma;
	res->avg = n;
	res->sat = sat_any;
	res->peak = peak;
	for (int i = 0; i < AS7343_NUM_CH; i++) {
		res->ch[i] = (acc[i] / n - dark[i]) * norm;
	}

out:
	if (!keep_led_on || err) {
		as7343_set_led(s, 0);
	}
	return err;
}
