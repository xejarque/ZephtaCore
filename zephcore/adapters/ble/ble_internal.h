/*
 * SPDX-License-Identifier: MIT
 * ZephCore BLE - hooks between ZephyrBLE.cpp and the parts split out of it
 */

#pragma once

#include <zephyr/bluetooth/addr.h>
#include <zephyr/bluetooth/conn.h>

/* GATT layout versioning / Service Changed (ble_gatt_layout.cpp,
 * CONFIG_BT_GATT_SERVICE_CHANGED). */
void ble_gatt_layout_check_after_settings_load(void);
void ble_gatt_layout_security_ready(struct bt_conn *conn);
void ble_gatt_layout_disconnected(void);
#if IS_ENABLED(CONFIG_ZEPHCORE_COMPANION_BBS_BLE)  /* ZTC: BBS modem */
/* Clears the Service Changed state only when it belongs to conn. */
void ble_gatt_layout_link_disconnected(struct bt_conn *conn);
#endif
void ble_gatt_layout_paired(const bt_addr_le_t *addr);
void ble_gatt_layout_bond_deleted(const bt_addr_le_t *addr);

/* Buttonless DFU (ble_dfu.cpp, CONFIG_ZEPHCORE_BLE_DFU): the control-point
 * write asks ZephyrBLE to run main's on_dfu_request. */
void zephcore_ble_dfu_request(void);

#if IS_ENABLED(CONFIG_ZEPHCORE_COMPANION_BBS_BLE)  /* ZTC: second NUS client (ZephyrBLESecond.cpp) */
struct bt_gatt_attr;
struct companion_link_cbs;
enum class BleNusRole : uint8_t;

void ble_second_init(const struct bt_gatt_attr *nus_tx, const struct companion_link_cbs *link);
bool ble_second_is(const struct bt_conn *conn);
/* The role of a link that sends its first NUS command. */
BleNusRole ble_second_pick(struct bt_conn *conn, bool app_free);
void ble_second_adopt(struct bt_conn *conn);
ssize_t ble_second_rx(const void *buf, uint16_t len);
/* No-op unless conn is the second client's. */
void ble_second_disconnected(struct bt_conn *conn);
void ble_primary_load(void);
/* The app link was taken, and a command came over it. */
void ble_primary_linked(void);
void ble_primary_command(const bt_addr_le_t *peer);
void ble_primary_bond_deleted(const bt_addr_le_t *peer);
#endif
