/*
 * SPDX-License-Identifier: MIT
 * ZTC: The second NUS client, on the link the app's does not use, and the
 * primary client's address (ztc ADR 0056).
 *
 * The connection is taken and released on the Bluetooth thread, written to by
 * the main thread and drained on the system work queue.
 */

#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/bluetooth/conn.h>
#include <zephyr/bluetooth/gatt.h>
#include <zephyr/logging/log.h>
#include <zephyr/settings/settings.h>

#include "ZephyrBLE.h"
#include "ble_internal.h"
#include "frame_txq.h"
#include <helpers/BleClientRole.h>

LOG_MODULE_DECLARE(zephcore_ble, CONFIG_ZEPHCORE_BLE_LOG_LEVEL);

#define SECOND_TX_QUEUE_SIZE 12
/* As the app's: a client may send its channel requests in one burst. */
#define SECOND_RX_QUEUE_SIZE CONFIG_ZEPHCORE_BLE_QUEUE_SIZE
#define SECOND_TX_RETRY_MS 20
#define SECOND_TX_TIMEOUT_MS 2000
#define PRIMARY_KEY "ble/primary"

K_MSGQ_DEFINE(second_send_queue, sizeof(struct frame), SECOND_TX_QUEUE_SIZE, 4);
K_MSGQ_DEFINE(second_recv_queue, sizeof(struct frame), SECOND_RX_QUEUE_SIZE, 4);
static struct frame_txq second_txq;
static struct frame second_tx_frame;  /* taken from the queue, not sent yet */
static bool second_tx_pending;
static bool second_tx_in_progress;
static int64_t second_tx_start_time;

static struct k_spinlock second_lock;
static struct bt_conn *second_conn;

static const struct bt_gatt_attr *tx_attr;
static const struct companion_link_cbs *cbs;

static bt_addr_le_t primary;
static bool has_primary;
static BlePrimaryCandidate candidate;

static void second_tx_work_fn(struct k_work *work);
static K_WORK_DELAYABLE_DEFINE(second_tx_work, second_tx_work_fn);

static void second_kick(void)
{
	k_work_schedule(&second_tx_work, K_NO_WAIT);
}

static struct bt_conn *second_ref(void)
{
	const auto key = k_spin_lock(&second_lock);
	struct bt_conn *conn = second_conn ? bt_conn_ref(second_conn) : NULL;

	k_spin_unlock(&second_lock, key);
	return conn;
}

/* Secured and subscribed: frames can be exchanged. */
static bool second_ready(struct bt_conn *conn)
{
	return bt_conn_get_security(conn) >= BT_SECURITY_L2 &&
	       bt_gatt_is_subscribed(conn, tx_attr, BT_GATT_CCC_NOTIFY);
}

static bool second_link_up(void)
{
	return second_conn != NULL;
}

static void second_reset(void)
{
	k_work_cancel_delayable(&second_tx_work);
	frame_txq_reset(&second_txq);
	k_msgq_purge(&second_recv_queue);
	second_tx_pending = false;
	second_tx_in_progress = false;
}

static void second_tx_complete_cb(struct bt_conn *conn, void *user_data)
{
	ARG_UNUSED(conn);
	ARG_UNUSED(user_data);

	second_tx_in_progress = false;
	second_kick();
}

static void second_tx_work_fn(struct k_work *work)
{
	ARG_UNUSED(work);
	struct bt_conn *conn = second_ref();

	if (!conn) {
		return;
	}
	if (!second_ready(conn) ||
	    (second_tx_in_progress &&
	     k_uptime_get() - second_tx_start_time <= SECOND_TX_TIMEOUT_MS)) {
		bt_conn_unref(conn);
		return;
	}
	second_tx_in_progress = false;

	if (!second_tx_pending) {
		if (frame_txq_get(&second_txq, &second_tx_frame) != 0) {
			if (cbs && cbs->on_tx_idle) {
				cbs->on_tx_idle();
			}
			bt_conn_unref(conn);
			return;
		}
		second_tx_pending = true;
	}

	struct bt_gatt_notify_params params = {};

	params.attr = tx_attr;
	params.data = second_tx_frame.buf;
	params.len = second_tx_frame.len;
	params.func = second_tx_complete_cb;

	second_tx_in_progress = true;
	second_tx_start_time = k_uptime_get();

	const int err = bt_gatt_notify_cb(conn, &params);

	if (err == 0) {
		second_tx_pending = false;
	} else if (err == -EAGAIN || err == -ENOMEM) {
		second_tx_in_progress = false;
		k_work_schedule(&second_tx_work, K_MSEC(SECOND_TX_RETRY_MS));
	} else {
		LOG_WRN("second client: send failed err=%d, dropped frame", err);
		second_tx_in_progress = false;
		second_tx_pending = false;
		second_kick();
	}
	bt_conn_unref(conn);
}

void ble_second_init(const struct bt_gatt_attr *nus_tx, const struct companion_link_cbs *link)
{
	tx_attr = nus_tx;
	cbs = link;
	frame_txq_init(&second_txq, &second_send_queue, SECOND_TX_QUEUE_SIZE, "ble2",
		       second_link_up, second_kick);
}

bool ble_second_is(const struct bt_conn *conn)
{
	return conn == second_conn;
}

BleNusRole ble_second_pick(struct bt_conn *conn, bool app_free)
{
	const bt_addr_le_t *peer = bt_conn_get_dst(conn);

	return bleNusPick(has_primary, has_primary && bt_addr_le_eq(peer, &primary), app_free,
			  second_conn == NULL);
}

void ble_second_adopt(struct bt_conn *conn)
{
	second_reset();

	const auto key = k_spin_lock(&second_lock);

	second_conn = bt_conn_ref(conn);
	k_spin_unlock(&second_lock, key);

	LOG_INF("second client connected");
#if defined(CONFIG_BT_USER_DATA_LEN_UPDATE)
	int err = bt_conn_le_data_len_update(conn, BT_LE_DATA_LEN_PARAM_MAX);

	if (err) {
		LOG_DBG("second client: data length update failed: %d", err);
	}
#endif
	if (cbs && cbs->on_connected) {
		cbs->on_connected();
	}
}

ssize_t ble_second_rx(const void *buf, uint16_t len)
{
	struct frame f;

	if (len == 0 || len > MAX_FRAME_SIZE) {
		return BT_GATT_ERR(BT_ATT_ERR_INVALID_ATTRIBUTE_LEN);
	}
	f.len = len;
	memcpy(f.buf, buf, len);
	if (k_msgq_put(&second_recv_queue, &f, K_NO_WAIT) != 0) {
		LOG_WRN("second client: recv queue full");
		return len;
	}
	if (cbs && cbs->on_rx) {
		cbs->on_rx();
	}
	return len;
}

void ble_second_disconnected(struct bt_conn *conn)
{
	const auto key = k_spin_lock(&second_lock);

	if (second_conn != conn) {
		k_spin_unlock(&second_lock, key);
		return;
	}
	second_conn = NULL;
	k_spin_unlock(&second_lock, key);
	bt_conn_unref(conn);
	second_reset();

	LOG_INF("second client disconnected");
	if (cbs && cbs->on_disconnected) {
		cbs->on_disconnected();
	}
}

/* ========== The primary client ========== */

void ble_primary_load(void)
{
	bt_addr_le_t saved;

	if (IS_ENABLED(CONFIG_SETTINGS) &&
	    settings_load_one(PRIMARY_KEY, &saved, sizeof(saved)) == sizeof(saved)) {
		primary = saved;
		has_primary = true;
	}
}

void ble_primary_linked(void)
{
	candidate.linked(has_primary);
}

void ble_primary_command(const bt_addr_le_t *peer)
{
	if (!candidate.command(!bt_addr_le_is_rpa(peer))) {
		return;
	}
	primary = *peer;
	has_primary = true;
	if (IS_ENABLED(CONFIG_SETTINGS)) {
		int err = settings_save_one(PRIMARY_KEY, &primary, sizeof(primary));

		if (err) {
			LOG_WRN("primary client not saved: %d", err);
		}
	}
}

void zephcore_ble_forget_primary(void)
{
	candidate.forget();
	has_primary = false;
	if (IS_ENABLED(CONFIG_SETTINGS)) {
		settings_delete(PRIMARY_KEY);
	}
}

void ble_primary_bond_deleted(const bt_addr_le_t *peer)
{
	if (has_primary && bt_addr_le_eq(peer, &primary)) {
		zephcore_ble_forget_primary();
	}
}

bool zephcore_ble_primary(char *out, size_t cap)
{
	if (!has_primary) {
		return false;
	}
	bt_addr_le_to_str(&primary, out, cap);
	return true;
}

/* ========== Public API ========== */

size_t zephcore_ble_second_send(const uint8_t *data, uint16_t len)
{
	if (!second_conn) {
		return 0;
	}
	const size_t sent = frame_txq_put(&second_txq, data, len);

	/* A full queue kicks nothing, and the drain stops while the client is unsubscribed */
	second_kick();
	return sent;
}

size_t zephcore_ble_second_recv(uint8_t *dest)
{
	struct frame f;

	if (k_msgq_get(&second_recv_queue, &f, K_NO_WAIT) != 0) {
		return 0;
	}
	memcpy(dest, f.buf, f.len);
	return f.len;
}

bool zephcore_ble_second_is_active(void)
{
	struct bt_conn *conn = second_ref();

	if (!conn) {
		return false;
	}

	const bool ready = second_ready(conn);

	bt_conn_unref(conn);
	return ready;
}

bool zephcore_ble_second_is_write_busy(void)
{
	return frame_txq_busy(&second_txq);
}

bool zephcore_ble_second_tx_idle(void)
{
	/* Unsubscribed: what is queued waits for it, the node does not */
	return !zephcore_ble_second_is_active() ||
	       (frame_txq_empty(&second_txq) && !second_tx_in_progress && !second_tx_pending);
}
