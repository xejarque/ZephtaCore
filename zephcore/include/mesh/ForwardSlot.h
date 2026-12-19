#pragma once

/* ZTC: deterministic slot for a flood forward (ztc ADR 0045). A node's slot
 * comes from its public key and the packet hash, so any node that knows the
 * key can work it out. The nodes of a view take, in descending rank, the first
 * slot of their own sequence that a higher-ranked node did not take: two
 * forwarders with the same view never draw the same slot, and two that know
 * each other but differ in the rest seldom do. Zephyr-free so the host tests
 * build it. */

#include <stdint.h>
#include <string.h>
#include <mesh/LbtBackoff.h>
#include <mesh/MeshCore.h>

namespace mesh {

static inline uint32_t forwardSlotMix(uint32_t x)
{
	x ^= x >> 16;
	x *= 0x7feb352dU;
	x ^= x >> 15;
	x *= 0x846ca68bU;
	x ^= x >> 16;
	return x;
}

static inline uint32_t forwardSlotSeed(const uint8_t *key, const uint8_t *pkt_hash, int key_len = PUB_KEY_SIZE)
{
	uint32_t h = 0x811c9dc5U;

	for (int i = 0; i < key_len; i++) {
		h = (h ^ key[i]) * 0x01000193U;
	}
	for (int i = 0; i < MAX_HASH_SIZE; i++) {
		h = (h ^ pkt_hash[i]) * 0x01000193U;
	}
	return forwardSlotMix(h);
}

static inline uint32_t forwardSlotRank(uint32_t seed)
{
	return forwardSlotMix(seed ^ 0x9e3779b9U);
}

/* Equal ranks are ordered by key, so every node sorts a view the same way. */
static inline bool forwardSlotAbove(uint32_t rank_a, const uint8_t *key_a, uint32_t rank_b, const uint8_t *key_b)
{
	return rank_a != rank_b ? rank_a > rank_b : memcmp(key_a, key_b, PUB_KEY_SIZE) > 0;
}

/* First slot of the seed's sequence that taken leaves free. */
static inline uint32_t forwardSlotProbe(uint32_t seed, uint32_t window, uint64_t taken)
{
	for (uint32_t k = 0; k < 4U * window; k++) {
		uint32_t s = forwardSlotMix(seed + k * 0x9e3779b9U) % window;

		if (!((taken >> s) & 1U)) {
			return s;
		}
	}
	for (uint32_t s = 0; s < window; s++) {
		if (!((taken >> s) & 1U)) {
			return s;
		}
	}
	return 0;
}

/* This node's slot in [0, window) for a packet. view: keys of up to
 * window - 1 neighbours, in any order; window is clamped to
 * [1, LBT_BACKOFF_SLOTS_MAX]. Only neighbours that rank above this node move
 * it, so they are the only ones placed. */
static inline uint32_t forwardSlotIndex(const uint8_t *self_key, const uint8_t *const *view, int n,
					const uint8_t *pkt_hash, uint32_t window)
{
	if (window > LBT_BACKOFF_SLOTS_MAX) {
		window = LBT_BACKOFF_SLOTS_MAX;
	}
	if (window == 0) {
		window = 1;
	}
	if (n > (int)window - 1) {
		n = (int)window - 1;
	}

	const uint32_t self_seed = forwardSlotSeed(self_key, pkt_hash);
	const uint32_t self_rank = forwardSlotRank(self_seed);
	uint32_t seeds[LBT_BACKOFF_SLOTS_MAX];
	const uint8_t *keys[LBT_BACKOFF_SLOTS_MAX];
	int m = 0;

	for (int i = 0; i < n; i++) {
		if (memcmp(view[i], self_key, PUB_KEY_SIZE) == 0) {
			continue;
		}
		uint32_t seed = forwardSlotSeed(view[i], pkt_hash);
		uint32_t rank = forwardSlotRank(seed);

		if (forwardSlotAbove(rank, view[i], self_rank, self_key)) {
			seeds[m] = seed;
			keys[m] = view[i];
			m++;
		}
	}

	uint64_t taken = 0;
	uint64_t placed = 0;

	for (int done = 0; done < m; done++) {
		int best = -1;

		for (int i = 0; i < m; i++) {
			if (!((placed >> i) & 1U) &&
			    (best < 0 || forwardSlotAbove(forwardSlotRank(seeds[i]), keys[i],
						  forwardSlotRank(seeds[best]), keys[best]))) {
				best = i;
			}
		}
		placed |= 1ULL << best;
		taken |= 1ULL << forwardSlotProbe(seeds[best], window, taken);
	}
	return forwardSlotProbe(self_seed, window, taken);
}

/* Keys of up to max entries of a repeater neighbour table (heard, not this
 * node), the best SNR kept when more are known. Returns how many. */
template <typename Neighbour>
static inline int forwardSlotNeighbours(const Neighbour *table, int count, const uint8_t *self_key,
					const uint8_t **keys, int max)
{
	int8_t snr[LBT_BACKOFF_SLOTS_MAX];
	int n = 0;

	if (max > LBT_BACKOFF_SLOTS_MAX) {
		max = LBT_BACKOFF_SLOTS_MAX;
	}
	for (int i = 0; i < count && max > 0; i++) {
		const uint8_t *key = table[i].id.pub_key;

		if (table[i].heard_timestamp == 0 || memcmp(key, self_key, PUB_KEY_SIZE) == 0) {
			continue;
		}
		if (n < max) {
			keys[n] = key;
			snr[n] = table[i].snr;
			n++;
			continue;
		}
		int weakest = 0;

		for (int j = 1; j < n; j++) {
			if (snr[j] < snr[weakest]) {
				weakest = j;
			}
		}
		if (table[i].snr > snr[weakest]) {
			keys[weakest] = key;
			snr[weakest] = table[i].snr;
		}
	}
	return n;
}

} /* namespace mesh */
