/*
 * SPDX-License-Identifier: MIT
 * The ZTCOTA1 tag of this image: the board and slot map an update must match.
 */

#include "../../helpers/bbs/OtaCompat.h"

#include <zephyr/storage/flash_map.h>

_Static_assert(sizeof(CONFIG_BOARD) <= ZTC_OTA_BOARD_MAX, "board name exceeds OTA tag");
static const struct ztc_ota_tag self_tag __attribute__((used)) = {
	{ 'Z', 'T', 'C', 'O', 'T', 'A', '1', ':' },
	{
		(uint8_t)(PARTITION_SIZE(slot0_partition) & 0xffU),
		(uint8_t)((PARTITION_SIZE(slot0_partition) >> 8) & 0xffU),
		(uint8_t)((PARTITION_SIZE(slot0_partition) >> 16) & 0xffU),
		(uint8_t)((PARTITION_SIZE(slot0_partition) >> 24) & 0xffU),
	},
	CONFIG_BOARD,
};

void ztc_ota_scan_begin(struct ztc_ota_scan_state *state)
{
	/* Read through a volatile pointer, or the linker drops the tag. */
	const struct ztc_ota_tag *volatile ref = &self_tag;
	const struct ztc_ota_tag *tag = ref;

	ztc_ota_scan_init(state,
			  (uint32_t)tag->slot0_le[0] | ((uint32_t)tag->slot0_le[1] << 8) |
			  ((uint32_t)tag->slot0_le[2] << 16) | ((uint32_t)tag->slot0_le[3] << 24),
			  tag->board);
}
