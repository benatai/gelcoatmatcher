/*
 * Minimal AS7343 driver (ams OSRAM 14-channel spectral sensor).
 * Register map cross-checked against the ams datasheet DS001046 and the
 * Adafruit_CircuitPython_AS7343 library.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <zephyr/device.h>

#define AS7343_I2C_ADDR 0x39
#define AS7343_CHIP_ID  0x81

/* 18 raw values come out of the sensor in 18-channel auto-SMUX mode */
#define AS7343_RAW_CHANNELS 18

/* We publish 13 useful channels, sorted by wavelength:
 * 12 filtered channels + the clear/VIS channel. */
#define AS7343_NUM_CH 13

extern const char *const as7343_ch_name[AS7343_NUM_CH];
extern const uint16_t as7343_ch_nm[AS7343_NUM_CH]; /* centre wavelength, 0 = broadband */
extern const uint8_t as7343_ch_raw_idx[AS7343_NUM_CH];

struct as7343 {
	const struct device *i2c;
	uint16_t addr;
	uint8_t gain_code; /* 0..12  -> 0.5x .. 2048x */
	uint8_t atime;     /* 0..255 */
	uint16_t astep;    /* 0..65534 */
};

int as7343_init(struct as7343 *s, const struct device *i2c);
int as7343_set_gain(struct as7343 *s, uint8_t gain_code);
int as7343_set_timing(struct as7343 *s, uint8_t atime, uint16_t astep);
/* ma == 0 -> LED off, otherwise 4..258 mA in 2 mA steps */
int as7343_set_led(struct as7343 *s, uint16_t ma);

/* Blocking single-shot measurement of all 18 raw channels.
 * *saturated is set when the analog or digital front end saturated. */
int as7343_read(struct as7343 *s, uint16_t raw[AS7343_RAW_CHANNELS], bool *saturated);

float as7343_gain_x(uint8_t gain_code);
float as7343_tint_ms(const struct as7343 *s);
/* Largest possible count for current timing (ADC full-scale) */
uint32_t as7343_full_scale(const struct as7343 *s);
