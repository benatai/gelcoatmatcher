/*
 * SPDX-License-Identifier: Apache-2.0
 */
#include "as7343.h"

#include <errno.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/byteorder.h>

/* Bank 1 (CFG0.REG_BANK = 1) */
#define REG_ID      0x5A
/* Bank 0 (default) */
#define REG_ENABLE  0x80
#define REG_ATIME   0x81
#define REG_STATUS2 0x90
#define REG_STATUS  0x93
#define REG_ASTATUS 0x94 /* followed by DATA_0_L .. DATA_17_H (0x95..0xB8) */
#define REG_CFG0    0xBF
#define REG_CFG1    0xC6
#define REG_LED     0xCD
#define REG_ASTEP_L 0xD4
#define REG_ASTEP_H 0xD5
#define REG_CFG20   0xD6
#define REG_CONTROL 0xFA

#define ENABLE_PON   BIT(0)
#define ENABLE_SP_EN BIT(1)
#define CFG0_BANK    BIT(4)
#define STATUS2_AVALID BIT(6)
#define STATUS2_ASAT_DIG BIT(4)
#define STATUS2_ASAT_ANA BIT(3)
#define LED_ACT      BIT(7)
#define CONTROL_SW_RESET BIT(3)
#define CFG20_AUTO_SMUX_18CH (3 << 5)

/* Order of the 13 published channels, sorted by wavelength.
 * Raw index = position in the 18-value auto-SMUX output:
 *  0 FZ  1 FY  2 FXL 3 NIR 4 VIS 5 FD/VIS
 *  6 F2  7 F3  8 F4  9 F6 10 VIS 11 FD/VIS
 * 12 F1 13 F7 14 F8 15 F5 16 VIS 17 FD/VIS */
const char *const as7343_ch_name[AS7343_NUM_CH] = {
	"F1", "F2", "FZ", "F3", "F4", "F5", "FY", "FXL", "F6", "F7", "F8", "NIR", "VIS",
};
const uint16_t as7343_ch_nm[AS7343_NUM_CH] = {
	405, 425, 450, 475, 515, 550, 555, 600, 640, 690, 745, 855, 0,
};
const uint8_t as7343_ch_raw_idx[AS7343_NUM_CH] = {
	12, 6, 0, 7, 8, 15, 1, 2, 9, 13, 14, 3, 4,
};

static int wr(struct as7343 *s, uint8_t reg, uint8_t val)
{
	return i2c_reg_write_byte(s->i2c, s->addr, reg, val);
}

static int rd(struct as7343 *s, uint8_t reg, uint8_t *val)
{
	return i2c_reg_read_byte(s->i2c, s->addr, reg, val);
}

int as7343_init(struct as7343 *s, const struct device *i2c)
{
	uint8_t id = 0;
	int err;

	s->i2c = i2c;
	s->addr = AS7343_I2C_ADDR;

	if (!device_is_ready(i2c)) {
		return -ENODEV;
	}

	/* Read the part ID from bank 1 */
	err = wr(s, REG_CFG0, CFG0_BANK);
	if (!err) {
		err = rd(s, REG_ID, &id);
	}
	wr(s, REG_CFG0, 0);
	if (err) {
		return err; /* usually -EIO: nothing answers at 0x39 -> check wiring */
	}
	if (id != AS7343_CHIP_ID) {
		return -ENOTSUP;
	}

	/* Software reset; the part NAKs for a short while afterwards */
	wr(s, REG_CONTROL, CONTROL_SW_RESET);
	k_msleep(20);
	for (int i = 0; i < 20; i++) {
		if (rd(s, REG_ENABLE, &id) == 0) {
			break;
		}
		k_msleep(10);
	}

	err = wr(s, REG_ENABLE, ENABLE_PON);
	if (err) {
		return err;
	}
	k_msleep(2);

	/* 18-channel auto SMUX: one "measurement" = 3 integrations covering
	 * all 14 photodiode groups. */
	err = wr(s, REG_CFG20, CFG20_AUTO_SMUX_18CH);
	if (err) {
		return err;
	}

	/* Defaults: 64x gain, ~50 ms per integration (ATIME 29, ASTEP 599) */
	err = as7343_set_gain(s, 7);
	err |= as7343_set_timing(s, 29, 599);
	err |= as7343_set_led(s, 0);
	return err ? -EIO : 0;
}

int as7343_set_gain(struct as7343 *s, uint8_t gain_code)
{
	if (gain_code > 12) {
		return -EINVAL;
	}
	int err = wr(s, REG_CFG1, gain_code);

	if (!err) {
		s->gain_code = gain_code;
	}
	return err;
}

int as7343_set_timing(struct as7343 *s, uint8_t atime, uint16_t astep)
{
	if (astep == 0xFFFF) {
		return -EINVAL; /* reserved */
	}
	int err = wr(s, REG_ATIME, atime);

	err |= wr(s, REG_ASTEP_L, astep & 0xFF);
	err |= wr(s, REG_ASTEP_H, astep >> 8);
	if (!err) {
		s->atime = atime;
		s->astep = astep;
	}
	return err ? -EIO : 0;
}

int as7343_set_led(struct as7343 *s, uint16_t ma)
{
	if (ma == 0) {
		return wr(s, REG_LED, 0);
	}
	if (ma < 4) {
		ma = 4;
	}
	if (ma > 258) {
		ma = 258;
	}
	uint8_t drive = (ma - 4) / 2; /* I = 4 mA + 2 mA * drive */

	return wr(s, REG_LED, LED_ACT | drive);
}

float as7343_gain_x(uint8_t gain_code)
{
	return gain_code == 0 ? 0.5f : (float)(1U << (gain_code - 1));
}

float as7343_tint_ms(const struct as7343 *s)
{
	return (s->atime + 1) * (s->astep + 1) * 2.78f / 1000.0f;
}

uint32_t as7343_full_scale(const struct as7343 *s)
{
	uint32_t fs = (uint32_t)(s->atime + 1) * (uint32_t)(s->astep + 1);

	return fs > 65535 ? 65535 : fs;
}

int as7343_read(struct as7343 *s, uint16_t raw[AS7343_RAW_CHANNELS], bool *saturated)
{
	uint8_t v;
	uint8_t buf[1 + 2 * AS7343_RAW_CHANNELS];
	int err;

	/* Stop, clear stale status */
	err = wr(s, REG_ENABLE, ENABLE_PON);
	err |= rd(s, REG_STATUS, &v);
	err |= wr(s, REG_STATUS, v);
	err |= rd(s, REG_ASTATUS, &v);
	if (err) {
		return -EIO;
	}

	err = wr(s, REG_ENABLE, ENABLE_PON | ENABLE_SP_EN);
	if (err) {
		return err;
	}

	/* 3 SMUX cycles of integration + generous margin */
	int64_t deadline = k_uptime_get() + (int64_t)(3.0f * as7343_tint_ms(s) * 1.5f) + 100;
	uint8_t st2 = 0;

	do {
		k_msleep(2);
		if (rd(s, REG_STATUS2, &st2)) {
			return -EIO;
		}
		if (k_uptime_get() > deadline) {
			wr(s, REG_ENABLE, ENABLE_PON);
			return -ETIMEDOUT;
		}
	} while (!(st2 & STATUS2_AVALID));

	/* Reading ASTATUS latches the data; burst read ASTATUS + 36 data bytes */
	err = i2c_burst_read(s->i2c, s->addr, REG_ASTATUS, buf, sizeof(buf));
	wr(s, REG_ENABLE, ENABLE_PON);
	if (err) {
		return err;
	}

	for (int i = 0; i < AS7343_RAW_CHANNELS; i++) {
		raw[i] = sys_get_le16(&buf[1 + 2 * i]);
	}
	if (saturated) {
		*saturated = (st2 & (STATUS2_ASAT_DIG | STATUS2_ASAT_ANA)) != 0;
	}
	return 0;
}
