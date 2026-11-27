/*
 * Gelcoat colour-matching probe - firmware entry point.
 *
 * Commands (one per line, case-insensitive, over USB serial or BLE):
 *   help                     list commands
 *   info                     firmware/sensor info + channel names/wavelengths
 *   get                      current settings
 *   set k=v [k=v ...]        gain=0..12 atime=0..255 astep=0..65534
 *                            led=0|4..100 (mA) avg=1..32 dark=0|1 auto=0|1
 *   measure | m              one measurement
 *   stream [ms]              continuous measurements (default 250 ms period;
 *                            the sensor sets the real minimum)
 *   stop                     stop streaming
 *   ping                     -> {"type":"pong"}
 *
 * Every reply is one JSON object per line: type = hello | info | cfg | meas
 * | ok | err | pong.  Pressing the BOOT button on the ESP32-S3-Zero takes a
 * measurement tagged "src":"button" (handy for capturing the boat sample
 * one-handed while the other hand holds the probe on the hull).
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include <ctype.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/kernel.h>

#include "as7343.h"
#include "measure.h"
#include "protocol.h"
#include "status_led.h"

#define FW_VERSION "1.0.0"
#define STREAM_DEFAULT_MS 250

static struct as7343 sensor;
static bool sensor_ok;

static struct meas_cfg cfg = {
	.gain_code = 7, /* 64x, autogain moves it */
	.atime = 29,
	.astep = 599,   /* (29+1)*(599+1)*2.78us = 50 ms per integration */
	.led_ma = CONFIG_GELCOAT_DEFAULT_LED_MA,
	.avg = 2,
	.dark = true,
	.autogain = true,
};

static bool streaming;
static uint32_t stream_period_ms = STREAM_DEFAULT_MS;

#if DT_NODE_EXISTS(DT_NODELABEL(button0))
static const struct gpio_dt_spec button = GPIO_DT_SPEC_GET(DT_NODELABEL(button0), gpios);
#define HAVE_BUTTON 1
#endif

/* ------------------------------------------------------------------------ */

static void send_err(const char *cmd, const char *msg)
{
	proto_sendf("{\"type\":\"err\",\"cmd\":\"%s\",\"msg\":\"%s\"}", cmd, msg);
}

static void send_cfg(const char *type)
{
	proto_sendf("{\"type\":\"%s\",\"gain\":%u,\"gain_x\":%.1f,\"atime\":%u,\"astep\":%u,"
		    "\"tint\":%.2f,\"led\":%u,\"avg\":%u,\"dark\":%d,\"auto\":%d,"
		    "\"streaming\":%d,\"period\":%u}",
		    type, cfg.gain_code, (double)as7343_gain_x(cfg.gain_code), cfg.atime,
		    cfg.astep,
		    (double)((cfg.atime + 1) * (cfg.astep + 1) * 2.78f / 1000.0f), cfg.led_ma,
		    cfg.avg, cfg.dark, cfg.autogain, streaming, stream_period_ms);
}

static void send_info(void)
{
	char buf[400];
	int n = snprintk(buf, sizeof(buf),
			 "{\"type\":\"info\",\"fw\":\"" FW_VERSION "\",\"sensor\":\"AS7343\","
			 "\"sensor_ok\":%d,\"ble\":%d,\"names\":[",
			 sensor_ok, IS_ENABLED(CONFIG_GELCOAT_BLE));

	for (int i = 0; i < AS7343_NUM_CH; i++) {
		n += snprintk(buf + n, sizeof(buf) - n, "%s\"%s\"", i ? "," : "",
			      as7343_ch_name[i]);
	}
	n += snprintk(buf + n, sizeof(buf) - n, "],\"nm\":[");
	for (int i = 0; i < AS7343_NUM_CH; i++) {
		n += snprintk(buf + n, sizeof(buf) - n, "%s%u", i ? "," : "", as7343_ch_nm[i]);
	}
	snprintk(buf + n, sizeof(buf) - n, "]}");
	proto_send(buf);
}

static void do_measure(const char *src)
{
	struct meas_result r;
	char buf[512];
	int n;

	if (!sensor_ok) {
		send_err("measure", "sensor not found - check wiring");
		status_led_set(STATUS_ERROR);
		return;
	}
	if (!streaming) {
		status_led_set(STATUS_MEASURING);
	}

	int err = measure_run(&sensor, &cfg, &r, streaming);

	if (err) {
		send_err("measure", err == -ETIMEDOUT ? "sensor timeout" : "i2c error");
		status_led_set(STATUS_ERROR);
		return;
	}

	n = snprintk(buf, sizeof(buf),
		     "{\"type\":\"meas\",\"src\":\"%s\",\"seq\":%u,\"t\":%lld,\"gain\":%.1f,"
		     "\"tint\":%.2f,\"led\":%u,\"avg\":%u,\"sat\":%d,\"peak\":%.3f,\"ch\":[",
		     src, r.seq, r.t_ms, (double)r.gain_x, (double)r.tint_ms, r.led_ma, r.avg,
		     r.sat, (double)r.peak);
	for (int i = 0; i < AS7343_NUM_CH; i++) {
		n += snprintk(buf + n, sizeof(buf) - n, "%s%.5g", i ? "," : "", (double)r.ch[i]);
	}
	snprintk(buf + n, sizeof(buf) - n, "]}");
	proto_send(buf);

	status_led_set(streaming ? STATUS_STREAMING : STATUS_IDLE);
}

/* ------------------------------------------------------------------------ */

static int parse_kv(char *tok, const char **key, long *val)
{
	char *eq = strchr(tok, '=');

	if (!eq) {
		return -EINVAL;
	}
	*eq = '\0';
	*key = tok;
	char *end;

	*val = strtol(eq + 1, &end, 0);
	return (*end == '\0' && end != eq + 1) ? 0 : -EINVAL;
}

static void cmd_set(char *args)
{
	char *save;
	struct meas_cfg c = cfg;

	for (char *tok = strtok_r(args, " ", &save); tok; tok = strtok_r(NULL, " ", &save)) {
		const char *k;
		long v;

		if (parse_kv(tok, &k, &v)) {
			send_err("set", "expected key=value");
			return;
		}
		if (!strcmp(k, "gain") && v >= 0 && v <= 12) {
			c.gain_code = v;
		} else if (!strcmp(k, "atime") && v >= 0 && v <= 255) {
			c.atime = v;
		} else if (!strcmp(k, "astep") && v >= 0 && v <= 65534) {
			c.astep = v;
		} else if (!strcmp(k, "led") && (v == 0 || (v >= 4 && v <= 100))) {
			c.led_ma = v;
		} else if (!strcmp(k, "avg") && v >= 1 && v <= 32) {
			c.avg = v;
		} else if (!strcmp(k, "dark") && (v == 0 || v == 1)) {
			c.dark = v;
		} else if (!strcmp(k, "auto") && (v == 0 || v == 1)) {
			c.autogain = v;
		} else {
			send_err("set", "unknown key or value out of range");
			return;
		}
	}
	cfg = c;
	if (sensor_ok && !streaming) {
		as7343_set_led(&sensor, 0);
	}
	send_cfg("cfg");
}

static void handle_line(char *line)
{
	for (char *p = line; *p; p++) {
		*p = tolower((unsigned char)*p);
	}
	while (*line == ' ') {
		line++;
	}

	char *args = strchr(line, ' ');

	if (args) {
		*args++ = '\0';
	} else {
		args = "";
	}

	if (!strcmp(line, "measure") || !strcmp(line, "m")) {
		do_measure("cmd");
	} else if (!strcmp(line, "stream")) {
		long p = *args ? strtol(args, NULL, 0) : STREAM_DEFAULT_MS;

		stream_period_ms = p < 0 ? 0 : (p > 60000 ? 60000 : p);
		streaming = true;
		status_led_set(STATUS_STREAMING);
		send_cfg("ok");
	} else if (!strcmp(line, "stop")) {
		streaming = false;
		if (sensor_ok) {
			as7343_set_led(&sensor, 0);
		}
		status_led_set(STATUS_IDLE);
		send_cfg("ok");
	} else if (!strcmp(line, "set")) {
		cmd_set(args);
	} else if (!strcmp(line, "get")) {
		send_cfg("cfg");
	} else if (!strcmp(line, "info")) {
		send_info();
	} else if (!strcmp(line, "ping")) {
		proto_send("{\"type\":\"pong\"}");
	} else if (!strcmp(line, "help")) {
		proto_send("{\"type\":\"help\",\"cmds\":[\"info\",\"get\",\"set gain= atime= "
			   "astep= led= avg= dark= auto=\",\"measure\",\"stream <ms>\",\"stop\","
			   "\"ping\"]}");
	} else {
		send_err(line, "unknown command (try help)");
	}
}

/* ------------------------------------------------------------------------ */

int main(void)
{
	char line[PROTO_LINE_MAX];

	status_led_init();
	usb_transport_init();

	int err = as7343_init(&sensor, DEVICE_DT_GET(DT_NODELABEL(i2c0)));

	sensor_ok = (err == 0);

#ifdef CONFIG_GELCOAT_BLE
	ble_transport_init();
#endif
#ifdef HAVE_BUTTON
	gpio_pin_configure_dt(&button, GPIO_INPUT);
	bool btn_prev = false;
#endif

	proto_sendf("{\"type\":\"hello\",\"fw\":\"" FW_VERSION "\",\"sensor_ok\":%d}", sensor_ok);
	status_led_set(sensor_ok ? STATUS_IDLE : STATUS_ERROR);

	int64_t next_stream = 0;

	for (;;) {
		k_timeout_t wait = K_MSEC(20);

		if (streaming) {
			int64_t dt = next_stream - k_uptime_get();

			wait = K_MSEC(dt > 20 ? 20 : (dt < 0 ? 0 : dt));
		}

		if (proto_get_line(line, sizeof(line), wait) == 0) {
			handle_line(line);
			continue;
		}

#ifdef HAVE_BUTTON
		bool btn = gpio_pin_get_dt(&button) > 0;

		if (btn && !btn_prev) {
			k_msleep(30); /* debounce */
			if (gpio_pin_get_dt(&button) > 0) {
				do_measure("button");
			}
		}
		btn_prev = btn;
#endif

		if (streaming && k_uptime_get() >= next_stream) {
			next_stream = k_uptime_get() + stream_period_ms;
			do_measure("stream");
		}
	}
	return 0;
}
