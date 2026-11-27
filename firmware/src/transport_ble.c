/*
 * Wireless transport: Bluetooth LE, Nordic UART Service (NUS).
 * Same text commands in / JSON lines out as USB. The web client connects
 * with Web Bluetooth (Chrome/Edge desktop and Android).
 *
 * NUS UUIDs (standard):
 *   service 6e400001-b5a3-f393-e0a9-e50e24dcca9e
 *   RX (write)  6e400002-...   TX (notify) 6e400003-...
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "protocol.h"

#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/conn.h>
#include <zephyr/bluetooth/gatt.h>
#include <zephyr/bluetooth/services/nus.h>
#include <zephyr/kernel.h>

static struct bt_conn *current;
static bool notify_on;

static const struct bt_data ad[] = {
	BT_DATA_BYTES(BT_DATA_FLAGS, (BT_LE_AD_GENERAL | BT_LE_AD_NO_BREDR)),
	BT_DATA(BT_DATA_NAME_COMPLETE, CONFIG_BT_DEVICE_NAME, sizeof(CONFIG_BT_DEVICE_NAME) - 1),
};

static const struct bt_data sd[] = {
	BT_DATA_BYTES(BT_DATA_UUID128_ALL, BT_UUID_NUS_SRV_VAL),
};

static void adv_restart(struct k_work *w)
{
	ARG_UNUSED(w);
	bt_le_adv_start(BT_LE_ADV_CONN_FAST_1, ad, ARRAY_SIZE(ad), sd, ARRAY_SIZE(sd));
}
static K_WORK_DEFINE(adv_work, adv_restart);

static void connected(struct bt_conn *conn, uint8_t err)
{
	if (!err) {
		current = bt_conn_ref(conn);
	}
}

static void disconnected(struct bt_conn *conn, uint8_t reason)
{
	ARG_UNUSED(reason);
	if (current) {
		bt_conn_unref(current);
		current = NULL;
	}
	notify_on = false;
}

static void recycled(void)
{
	k_work_submit(&adv_work);
}

BT_CONN_CB_DEFINE(conn_cbs) = {
	.connected = connected,
	.disconnected = disconnected,
	.recycled = recycled,
};

static void nus_notif(bool enabled, void *ctx)
{
	ARG_UNUSED(ctx);
	notify_on = enabled;
}

static void nus_rx(struct bt_conn *conn, const void *data, uint16_t len, void *ctx)
{
	const char *p = data;

	ARG_UNUSED(conn);
	ARG_UNUSED(ctx);
	for (uint16_t i = 0; i < len; i++) {
		proto_rx_byte(TRANSPORT_BLE, p[i]);
	}
	/* Web Bluetooth writes usually carry a whole command without '\n' */
	proto_rx_byte(TRANSPORT_BLE, '\n');
}

static struct bt_nus_cb nus_cb = {
	.notif_enabled = nus_notif,
	.received = nus_rx,
};

int ble_transport_init(void)
{
	int err = bt_nus_cb_register(&nus_cb, NULL);

	if (err) {
		return err;
	}
	err = bt_enable(NULL);
	if (err) {
		return err;
	}
	return bt_le_adv_start(BT_LE_ADV_CONN_FAST_1, ad, ARRAY_SIZE(ad), sd, ARRAY_SIZE(sd));
}

void ble_transport_write(const char *data, size_t len)
{
	if (!current || !notify_on) {
		return;
	}
	/* Chunk to the negotiated ATT MTU; client re-assembles on '\n' */
	size_t chunk = bt_gatt_get_mtu(current) - 3;

	if (chunk < 20) {
		chunk = 20;
	}
	while (len) {
		size_t n = len < chunk ? len : chunk;

		if (bt_nus_send(current, data, n) < 0) {
			return;
		}
		data += n;
		len -= n;
	}
}
