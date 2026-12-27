/*
 * SPDX-License-Identifier: MIT
 * See ChannelFile.h.
 */

#include "ChannelFile.h"

#include <errno.h>
#include <zephyr/fs/fs.h>

bool channel_file_load(const char *path, channel_file_sink_t sink, void *ctx)
{
	struct fs_dirent ent;
	int rc = fs_stat(path, &ent);

	if (rc < 0) {
		return rc == -ENOENT;
	}

	struct fs_file_t file;

	fs_file_t_init(&file);
	if (fs_open(&file, path, FS_O_READ) < 0) {
		return false;
	}

	uint8_t rec[CHANNEL_RECORD_SZ];
	ssize_t n;

	while ((n = fs_read(&file, rec, sizeof(rec))) == (ssize_t)sizeof(rec)) {
		if (!sink(ctx, rec)) {
			break;
		}
	}
	fs_close(&file);
	return n >= 0;
}
