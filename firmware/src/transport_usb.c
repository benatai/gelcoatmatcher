/*
 * USB transport: the ESP32-S3's built-in USB-Serial-JTAG peripheral.
 * It enumerates as a standard CDC-ACM serial port (/dev/ttyACM0, COMx,
 * /dev/cu.usbmodem*) with no driver install on any OS, and it is also the
 * port used for flashing - one cable does everything.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "protocol.h"

#include <errno.h>
#include <zephyr/device.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/kernel.h>

static const struct device *const uart = DEVICE_DT_GET(DT_CHOSEN(gelcoat_uart));

static void usb_rx_thread(void *a, void *b, void *c)
{
	unsigned char ch;

	ARG_UNUSED(a);
	ARG_UNUSED(b);
	ARG_UNUSED(c);

	for (;;) {
		bool got = false;

		while (uart_poll_in(uart, &ch) == 0) {
			proto_rx_byte(TRANSPORT_USB, (char)ch);
			got = true;
		}
		k_msleep(got ? 1 : 5);
	}
}

K_THREAD_DEFINE(usb_rx_tid, 1024, usb_rx_thread, NULL, NULL, NULL, 7, 0, 0);

int usb_transport_init(void)
{
	return device_is_ready(uart) ? 0 : -ENODEV;
}

void usb_transport_write(const char *data, size_t len)
{
	for (size_t i = 0; i < len; i++) {
		uart_poll_out(uart, data[i]);
	}
}
