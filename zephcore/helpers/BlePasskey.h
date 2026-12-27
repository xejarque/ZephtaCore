/*
 * SPDX-License-Identifier: MIT
 * Zephtacore: the BLE pairing passkey in force (ztc ADR 0053). Pure code, host tested.
 */

#pragma once

#include <mesh/Utils.h>
#include <stdint.h>

static constexpr uint32_t BLE_PASSKEY_COMMON = 123456;  /* the one every build shares */

/* The saved PIN (six digits, first not 0), else the build's own. A build with the common one uses
 * a random one instead when the node has a screen to show it, as MeshCore does. */
inline uint32_t blePasskeyFor(uint32_t saved, uint32_t build, bool screen, mesh::RNG &rng)
{
	if (saved >= 100000 && saved <= 999999) {
		return saved;
	}
	return screen && build == BLE_PASSKEY_COMMON ? rng.nextInt(100000, 1000000) : build;
}
