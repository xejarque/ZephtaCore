/*
 * SPDX-License-Identifier: MIT
 * Meshtastic node public keys (Zephtacore PKI) in a file of 36 byte records, node (u32 LE)
 * then the X25519 key, appended as learned. A repeater's store; a companion keeps keys in contacts.
 */

#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <helpers/meshtastic/MtKeyCache.h>

enum MtKeyResult { MTKEY_STORED, MTKEY_SAME, MTKEY_CONFLICT, MTKEY_FAILED };
typedef bool (*MtKeyKeep)(uint32_t node, void *ctx);
/* What keep() answers from; a full file is rewritten again only once it changes. */
typedef uint32_t (*MtKeyEpoch)(void *ctx);

static constexpr size_t MTKEY_REC_SZ = 36;  /* node u32 LE + X25519 key */
static constexpr size_t MTKEY_SCAN_RECS = 7;  /* records read at once */

/* The first record of node among those read(buf, cap) gives, MTKEY_SCAN_RECS at a time, up to
 * the first read that is not whole records or fills less than buf; *count is the number of
 * whole records. */
template <class Read> bool mtkeys_find(Read read, uint32_t node, uint8_t key[32], uint32_t *count)
{
	uint8_t buf[MTKEY_SCAN_RECS * MTKEY_REC_SZ];
	bool found = false;

	*count = 0;
	for (;;) {
		const long n = (long)read(buf, sizeof(buf));

		if (n <= 0) {
			break;
		}
		for (long at = 0; at + (long)MTKEY_REC_SZ <= n; at += MTKEY_REC_SZ) {
			uint32_t rn;

			memcpy(&rn, buf + at, 4);
			(*count)++;
			if (rn == node && !found) {
				memcpy(key, buf + at + 4, 32);
				found = true;
			}
		}
		if (n != (long)sizeof(buf)) {
			break;
		}
	}
	return found;
}

/* The node of the first record with key among those read(buf, cap) gives, as mtkeys_find. */
template <class Read> bool mtkeys_find_node(Read read, const uint8_t key[32], uint32_t *node)
{
	uint8_t buf[MTKEY_SCAN_RECS * MTKEY_REC_SZ];

	for (;;) {
		const long n = (long)read(buf, sizeof(buf));

		if (n <= 0) {
			return false;
		}
		for (long at = 0; at + (long)MTKEY_REC_SZ <= n; at += MTKEY_REC_SZ) {
			if (memcmp(buf + at + 4, key, 32) == 0) {
				memcpy(node, buf + at, 4);
				return true;
			}
		}
		if (n != (long)sizeof(buf)) {
			return false;
		}
	}
}

/* The node whose key this is, or false. */
bool mtkeys_scan_key(const char *path, const uint8_t key[32], uint32_t *node);
/* The record of node, or false; *count is the number of records. */
bool mtkeys_scan(const char *path, uint32_t node, uint8_t key[32], uint32_t *count);
bool mtkeys_append(const char *path, uint32_t node, const uint8_t key[32]);
/* Rewrites the file with the records keep() accepts; false leaves it as it was. */
bool mtkeys_rewrite(const char *path, MtKeyKeep keep, void *ctx, uint32_t *kept);

/* The file at path, with the last CacheN keys used kept in RAM. */
template <int CacheN> class MtKeyFile {
public:
	bool get(const char *path, uint32_t node, uint8_t key[32])
	{
		uint32_t count;

		if (_cache.get(node, key)) {
			return true;
		}
		if (!mtkeys_scan(path, node, key, &count)) {
			return false;
		}
		_cache.put(node, key);
		return true;
	}

	/* A node's first key is kept: a different one is MTKEY_CONFLICT, as in Meshtastic. At
	 * max_keys records, those keep() refuses are dropped first; when every record is kept, the
	 * file is not rewritten again until epoch() changes. epoch() is asked only of a full file. */
	MtKeyResult put(const char *path, uint32_t node, const uint8_t key[32], uint32_t max_keys,
			MtKeyKeep keep, void *ctx, MtKeyEpoch epoch)
	{
		uint8_t have[32];
		uint32_t count;

		if (mtkeys_scan(path, node, have, &count)) {
			return memcmp(have, key, 32) == 0 ? MTKEY_SAME : MTKEY_CONFLICT;
		}
		if (count >= max_keys) {
			const uint32_t now = epoch(ctx);

			if (_all_in_use && _epoch == now) {
				return MTKEY_FAILED;
			}
			_cache.clear();
			if (!mtkeys_rewrite(path, keep, ctx, &count)) {
				return MTKEY_FAILED;
			}
			_all_in_use = count >= max_keys;
			_epoch = now;
			if (_all_in_use) {
				return MTKEY_FAILED;
			}
		}
		if (!mtkeys_append(path, node, key)) {
			return MTKEY_FAILED;
		}
		_cache.put(node, key);
		return MTKEY_STORED;
	}

	/* The file is gone (format): nothing cached stands. */
	void forget()
	{
		_cache.clear();
	}

private:
	bool _all_in_use = false;
	uint32_t _epoch = 0;
	mt::KeyCache<CacheN> _cache;
};
