// ui_link_ble_ready() (helpers/ui/ui_task.h): when the Bluetooth page may drop the PIN (ztc ADR 0053).
#include "test.h"
#include "ui_task.h"

TEST(ble_link_pairing, "ZTC-BLEPIN-004", "A Bluetooth client counts as connected only once its link is encrypted") {
	CHECK(!ui_link_ble_ready(0));
	CHECK(!ui_link_ble_ready(UI_LINK_BLE | UI_LINK_BLE_PAIRING));
	CHECK(ui_link_ble_ready(UI_LINK_BLE));
	CHECK(!ui_link_ble_ready(UI_LINK_BLE_PAIRING));                        // the BBS modem's link, no app
	CHECK(ui_link_ble_ready(UI_LINK_BLE | UI_LINK_USB | UI_LINK_TCP));
	CHECK(!ui_link_ble_ready(UI_LINK_USB | UI_LINK_TCP));
}
