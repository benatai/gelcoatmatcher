/*
 * Line protocol shared by every transport (USB serial, BLE NUS).
 *   host -> device : plain-text commands, one per line ("measure", "stream 250")
 *   device -> host : one JSON object per line
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#pragma once

#include <stddef.h>
#include <zephyr/kernel.h>

#define PROTO_LINE_MAX 128

/* Transports call this with each received byte; lines are queued for main */
void proto_rx_byte(int transport_id, char c);

/* Main loop: fetch the next complete command line */
int proto_get_line(char *buf, size_t len, k_timeout_t timeout);

/* Send one line (a '\n' is appended) to every connected transport */
void proto_send(const char *line);
void proto_sendf(const char *fmt, ...);

/* Transport back-ends */
int usb_transport_init(void);
void usb_transport_write(const char *data, size_t len);

#ifdef CONFIG_GELCOAT_BLE
int ble_transport_init(void);
void ble_transport_write(const char *data, size_t len);
#endif

#define TRANSPORT_USB 0
#define TRANSPORT_BLE 1
