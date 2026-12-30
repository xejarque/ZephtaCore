/* upload_handler() of adapters/ota/wifi_ota.c, called as Zephyr's
 * dynamic_post_put_req() (http_server_http1.c) does: the body goes on after an
 * error response, and a transaction ends with COMPLETE or ABORTED. */
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <zephyr/logging/log.h>
#include <bbs/OtaCompat.h>
#include "ztc_wifi_ota.h"

#define CONFIG_BOOTLOADER_MCUBOOT 1
#define DT_NODELABEL(label) label
#define DT_NODE_EXISTS(node) 0
#define K_SECONDS(s) (s)
enum http_transaction_status {
	HTTP_SERVER_TRANSACTION_ABORTED = -1,
	HTTP_SERVER_REQUEST_DATA_MORE = 0,
	HTTP_SERVER_REQUEST_DATA_FINAL = 1,
	HTTP_SERVER_TRANSACTION_COMPLETE = 2,
};
enum http_status { HTTP_200_OK = 200, HTTP_400_BAD_REQUEST = 400, HTTP_500_INTERNAL_SERVER_ERROR = 500 };
struct http_client_ctx { int unused; };
struct http_request_ctx { uint8_t *data; size_t data_len; };
struct http_response_ctx { enum http_status status; const uint8_t *body; size_t body_len; bool final_chunk; };
struct flash_img_context { const void *flash_area; };
enum { BOOT_UPGRADE_PERMANENT = 1 };

struct ztc_wifi_ota_fake ztc_wifi_ota_fake;
static int flash_img_init(struct flash_img_context *ctx) { (void)ctx; ztc_wifi_ota_fake.written = 0; return 0; }
static int flash_img_buffered_write(struct flash_img_context *ctx, const uint8_t *data, size_t len, bool flush)
{
	(void)ctx; (void)data; (void)flush;
	if (++ztc_wifi_ota_fake.writes == ztc_wifi_ota_fake.fail_write) return -5;
	ztc_wifi_ota_fake.written += len;
	return 0;
}
static int boot_request_upgrade(int permanent) { (void)permanent; ztc_wifi_ota_fake.upgrades++; return 0; }
static int ota_reboot_work;
static void k_work_schedule(int *work, int delay) { (void)work; (void)delay; ztc_wifi_ota_fake.reboots++; }

static struct flash_img_context flash_ctx;
static size_t total_bytes_received;
static bool flash_ctx_initialized;
extern bool upload_failed;
bool upload_failed;
static struct ztc_ota_scan_state ota_scan;

#include "ztc_wifi_ota.inc"

static void call(enum http_transaction_status status, uint8_t *data, size_t len)
{
	struct http_request_ctx req = { data, len };
	struct http_response_ctx rsp;

	memset(&rsp, 0, sizeof(rsp));
	upload_handler(NULL, status, &req, &rsp, NULL);
	if (rsp.status && !ztc_wifi_ota_fake.status) ztc_wifi_ota_fake.status = rsp.status;
	if (rsp.body_len) {
		strncat(ztc_wifi_ota_fake.body, (const char *)rsp.body, rsp.body_len);
	}
}

void ztc_wifi_ota_upload(int chunks, int abort_after)
{
	static uint8_t data[1024];

	ztc_wifi_ota_fake.status = 0;
	ztc_wifi_ota_fake.body[0] = '\0';
	for (int i = 1; i <= chunks; i++) {
		if (i == abort_after) {
			call(HTTP_SERVER_TRANSACTION_ABORTED, NULL, 0);
			return;
		}
		call(i < chunks ? HTTP_SERVER_REQUEST_DATA_MORE : HTTP_SERVER_REQUEST_DATA_FINAL, data, sizeof(data));
	}
	call(HTTP_SERVER_TRANSACTION_COMPLETE, NULL, 0);
}
