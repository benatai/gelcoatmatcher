/*
 * SPDX-License-Identifier: Apache-2.0
 */
#include "status_led.h"

#include <zephyr/device.h>
#include <zephyr/drivers/led_strip.h>

#if DT_NODE_EXISTS(DT_ALIAS(led_strip))
static const struct device *const strip = DEVICE_DT_GET(DT_ALIAS(led_strip));
#else
static const struct device *const strip;
#endif

static const struct led_rgb colors[] = {
	[STATUS_BOOT] = {.r = 8, .g = 8, .b = 8},
	[STATUS_IDLE] = {.r = 0, .g = 0, .b = 6},
	[STATUS_MEASURING] = {.r = 0, .g = 12, .b = 0},
	[STATUS_STREAMING] = {.r = 0, .g = 6, .b = 6},
	[STATUS_ERROR] = {.r = 16, .g = 0, .b = 0},
};

void status_led_init(void)
{
	status_led_set(STATUS_BOOT);
}

void status_led_set(enum status st)
{
	if (!strip || !device_is_ready(strip)) {
		return;
	}
	struct led_rgb px = colors[st];

	led_strip_update_rgb(strip, &px, 1);
}
