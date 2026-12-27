/*
 * SPDX-License-Identifier: MIT
 * ZephtaCore: reads the companion's channels file, telling one that is absent from one that
 * cannot be read. Host tested on LittleFS.
 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* unused(4) name(32) secret(32), as upstream's DataStore */
#define CHANNEL_RECORD_SZ 68

/* Takes a record; false stops the reading (no room for more). */
typedef bool (*channel_file_sink_t)(void *ctx, const uint8_t rec[CHANNEL_RECORD_SZ]);

/* Hands every record of path to sink. False when the file is there, or may be, and was not read to its end. */
bool channel_file_load(const char *path, channel_file_sink_t sink, void *ctx);

#ifdef __cplusplus
}
#endif
