/*
 * SPDX-License-Identifier: Apache-2.0
 */
#include "protocol.h"

#include <stdarg.h>
#include <string.h>
#include <zephyr/sys/printk.h>

struct line_msg {
	char text[PROTO_LINE_MAX];
};

K_MSGQ_DEFINE(rx_q, sizeof(struct line_msg), 8, 4);
K_MUTEX_DEFINE(tx_lock);

/* One assembly buffer per transport so interleaved input can't mix */
static char asm_buf[2][PROTO_LINE_MAX];
static size_t asm_len[2];

void proto_rx_byte(int t, char c)
{
	if (t < 0 || t > 1) {
		return;
	}
	if (c == '\r' || c == '\n') {
		if (asm_len[t] > 0) {
			struct line_msg m;

			memcpy(m.text, asm_buf[t], asm_len[t]);
			m.text[asm_len[t]] = '\0';
			asm_len[t] = 0;
			(void)k_msgq_put(&rx_q, &m, K_NO_WAIT);
		}
		return;
	}
	if (asm_len[t] < PROTO_LINE_MAX - 1) {
		asm_buf[t][asm_len[t]++] = c;
	}
}

int proto_get_line(char *buf, size_t len, k_timeout_t timeout)
{
	struct line_msg m;
	int err = k_msgq_get(&rx_q, &m, timeout);

	if (err) {
		return err;
	}
	strncpy(buf, m.text, len - 1);
	buf[len - 1] = '\0';
	return 0;
}

void proto_send(const char *line)
{
	size_t n = strlen(line);

	k_mutex_lock(&tx_lock, K_FOREVER);
	usb_transport_write(line, n);
	usb_transport_write("\n", 1);
#ifdef CONFIG_GELCOAT_BLE
	ble_transport_write(line, n);
	ble_transport_write("\n", 1);
#endif
	k_mutex_unlock(&tx_lock);
}

void proto_sendf(const char *fmt, ...)
{
	static char buf[640];
	va_list ap;

	k_mutex_lock(&tx_lock, K_FOREVER); /* protects buf; mutex is recursive */
	va_start(ap, fmt);
	vsnprintk(buf, sizeof(buf), fmt, ap);
	va_end(ap);
	proto_send(buf);
	k_mutex_unlock(&tx_lock);
}
