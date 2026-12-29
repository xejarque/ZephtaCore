/* img_event_cb() of adapters/ota/ble_ota.c over a fake MCUmgr. */
#include <stdbool.h>
#include <stdint.h>
#include <zephyr/logging/log.h>
#include <bbs/OtaCompat.h>

#define ARG_UNUSED(x) (void)(x)
#define K_SECONDS(s) (s)
#define BLE_OTA_ACTIVITY_HOLD_S 60
typedef int64_t k_ticks_t;
enum mgmt_cb_return { MGMT_CB_OK, MGMT_CB_ERROR_RC, MGMT_CB_ERROR_ERR };
enum { MGMT_ERR_EINVAL = 3, MGMT_ERR_EACCESSDENIED = 13 };
enum { MGMT_EVT_OP_IMG_MGMT_DFU_CHUNK = 1, MGMT_EVT_OP_IMG_MGMT_DFU_STOPPED, MGMT_EVT_OP_IMG_MGMT_DFU_PENDING };
struct zcbor_string { const uint8_t *value; size_t len; };
struct img_mgmt_upload_req { size_t off; struct zcbor_string img_data; };
struct img_mgmt_upload_action { unsigned long long size; int write_bytes; };
struct img_mgmt_upload_check { struct img_mgmt_upload_action *action; struct img_mgmt_upload_req *req; };
static int ota_active = 1, ota_close_work;
static uint8_t last_pct_logged;
extern struct ztc_ota_scan_state ota_scan;
struct ztc_ota_scan_state ota_scan;
static int atomic_get(const int *v) { return *v; }
static k_ticks_t k_work_delayable_remaining_get(const int *work) { (void)work; return 0; }
static uint32_t k_ms_to_ticks_ceil32(uint32_t ms) { return ms; }
static void k_work_reschedule(int *work, int delay) { (void)work; (void)delay; }

#include "ztc_ble_ota.inc"

/* One accepted chunk; the MCUmgr error the client gets, or 0. */
int ztc_ble_ota_chunk(size_t off, const uint8_t *data, size_t len, size_t size)
{
	struct img_mgmt_upload_req req = { off, { data, len } };
	struct img_mgmt_upload_action action = { size, (int)len };
	struct img_mgmt_upload_check chk = { &action, &req };
	int32_t rc = 0;
	uint16_t group = 0;
	bool abort_more = false;

	if (img_event_cb(MGMT_EVT_OP_IMG_MGMT_DFU_CHUNK, MGMT_CB_OK, &rc, &group, &abort_more, &chk, sizeof(chk)) ==
	    MGMT_CB_OK) {
		return 0;
	}
	return rc;
}
