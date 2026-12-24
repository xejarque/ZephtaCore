/*
 * SPDX-License-Identifier: MIT
 * A Meshtastic contact has no MeshCore path, so the first 32 bytes of its out_path hold the
 * node's X25519 public key; all zero is no key. Pure code, host tested.
 */

#pragma once

#include <stdint.h>
#include <string.h>

namespace mt {

static constexpr size_t kContactKeySz = 32;

enum class ContactKey { Stored, Same, Conflict };

inline bool contactKeyGet(const uint8_t *out_path, uint8_t key[kContactKeySz])
{
	uint8_t any = 0;

	for (size_t i = 0; i < kContactKeySz; i++) {
		any |= out_path[i];
	}
	if (any == 0) {
		return false;
	}
	memcpy(key, out_path, kContactKeySz);
	return true;
}

/* A node's first key is kept, as in Meshtastic. */
inline ContactKey contactKeyPut(uint8_t *out_path, const uint8_t key[kContactKeySz])
{
	uint8_t have[kContactKeySz];

	if (contactKeyGet(out_path, have)) {
		return memcmp(have, key, kContactKeySz) == 0 ? ContactKey::Same : ContactKey::Conflict;
	}
	memcpy(out_path, key, kContactKeySz);
	return ContactKey::Stored;
}

/* Whether a NodeInfo is taken: from a node whose key we know (null: none) it must carry that same
 * key, or nothing of it is used (NodeDB::updateUser). */
inline bool nodeInfoTaken(const uint8_t *known, bool has_key, const uint8_t key[kContactKeySz])
{
	return !known || (has_key && memcmp(known, key, kContactKeySz) == 0);
}

}  // namespace mt
