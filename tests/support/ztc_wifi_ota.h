#pragma once
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif

struct ztc_wifi_ota_fake {
	int fail_write;     /* the flash write that fails, from 1; 0 = none */
	int writes;
	size_t written;     /* since the last flash_img_init() */
	int upgrades, reboots;
	int status;         /* of the last upload: the first one sent wins */
	char body[32];
};
extern struct ztc_wifi_ota_fake ztc_wifi_ota_fake;

/* One POST of 1024-byte chunks; the client leaves before chunk abort_after (0 = never). */
void ztc_wifi_ota_upload(int chunks, int abort_after);

#ifdef __cplusplus
}
#endif
