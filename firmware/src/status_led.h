/*
 * SPDX-License-Identifier: Apache-2.0
 */
#pragma once

#include <stdint.h>

/* On-board WS2812 on GPIO21. Kept dim so it never lights the sample. */
enum status {
	STATUS_BOOT,      /* white   */
	STATUS_IDLE,      /* dim blue */
	STATUS_MEASURING, /* green flash */
	STATUS_STREAMING, /* cyan */
	STATUS_ERROR,     /* red */
};

void status_led_init(void);
void status_led_set(enum status st);
