/*
 * SPDX-License-Identifier: MIT
 * ZTC: Which NUS client a new BLE link becomes (ztc ADR 0056). Pure code,
 * host tested.
 *
 * The app link is the companion's usual client, with the offline queue. The
 * second one has its own. Once the node knows its primary client, only that
 * one takes the app link, whichever connects first.
 */

#pragma once

#include <stdint.h>

enum class BleNusRole : uint8_t { REFUSED, APP, SECOND };

struct BleNusPick {
	BleNusRole role;
	bool remember;  /* save this peer as the primary */
};

/* stable_address: the peer's address is its identity, not one that will change. */
inline BleNusPick bleNusPick(bool has_primary, bool is_primary, bool app_free, bool second_free,
			     bool stable_address)
{
	if (app_free && (!has_primary || is_primary)) {
		return { BleNusRole::APP, !has_primary && stable_address };
	}
	return { second_free ? BleNusRole::SECOND : BleNusRole::REFUSED, false };
}

/* The one CMD_SIGN_* buffer, taken with SIGN_START by the app's side or by the
 * second client. The app's side may take it over; the second client may not. */
inline bool signMayStart(bool taken, bool by_second, bool asked_by_second)
{
	return !taken || by_second || !asked_by_second;
}

/* Whether SIGN_DATA, SIGN_FINISH and a session's end act on the buffer. */
inline bool signIsFor(bool taken, bool by_second, bool asked_by_second)
{
	return taken && asked_by_second == by_second;
}
