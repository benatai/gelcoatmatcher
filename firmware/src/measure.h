/*
 * SPDX-License-Identifier: Apache-2.0
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "as7343.h"

struct meas_cfg {
	uint8_t gain_code; /* 0..12, adjusted in place when autogain is on */
	uint8_t atime;
	uint16_t astep;
	uint16_t led_ma;   /* illumination current, 0 = measure ambient only */
	uint8_t avg;       /* frames averaged per published measurement */
	bool dark;         /* subtract an LED-off frame (ambient/offset) */
	bool autogain;
};

struct meas_result {
	uint32_t seq;
	int64_t t_ms;
	float gain_x;
	float tint_ms;
	uint16_t led_ma;
	uint8_t avg;
	bool sat;
	float peak;                 /* highest channel as fraction of full scale */
	/* "Basic counts": (lit - dark) / (gain * tint_ms).  Independent of
	 * gain/integration settings, so values stay comparable when autogain
	 * changes the gain between measurements. */
	float ch[AS7343_NUM_CH];
};

int measure_run(struct as7343 *s, struct meas_cfg *cfg, struct meas_result *res,
		bool keep_led_on);
