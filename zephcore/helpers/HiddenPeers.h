#pragma once

/* ZTC: hidden-pair deferral, HPD (ztc ADR 0046). Two repeaters that both hear
 * X but not each other forward X's flood at the same time and collide at any
 * node that hears both. This table learns such pairs from the floods heard: the
 * last hop of a path is heard directly, and the hop before it is a neighbour of
 * that last hop. Of a hidden pair, the one that ranks lower for a packet waits
 * until the other's copy is over. Identities are the first byte of the path
 * hash, the only part every path carries. Zephyr-free so the host tests build
 * it. */

#include <stdint.h>
#include <helpers/AdvertDataHelpers.h>
#include <mesh/ForwardSlot.h>
#include <mesh/Packet.h>

namespace mesh {

class HiddenPeers {
public:
	static constexpr int ENTRIES = 32;
	/* Longer than the 47 h flood advert interval of installed and upstream nodes. */
	static constexpr uint32_t EXPIRY_S = 48U * 3600U;
	/* A pair counts once heard in this many different periods: paths are not
	 * authenticated, and one burst of forged ones must not teach any. */
	static constexpr uint8_t SIGHTINGS = 3;
	static constexpr uint32_t PERIOD_S = 15U * 60U;

	/* Learn from a packet as received, duplicates included. */
	void noteReceived(const Packet &pkt, uint8_t self, uint32_t now_s)
	{
		const uint8_t hops = pkt.getPathHashCount();

		if (pkt.isRouteFlood() && hops > 0) {
			const uint8_t size = pkt.getPathHashSize();
			const uint8_t last_hop = pkt.path[(hops - 1) * size];

			noteDirect(last_hop, now_s);
			if (hops > 1) {
				notePair(last_hop, pkt.path[(hops - 2) * size], self, now_s);
			} else if (isRepeaterAdvert(pkt)) {
				notePair(last_hop, pkt.payload[0], self, now_s);
			}
		} else if (hops == 0 && isRepeaterAdvert(pkt)) {
			noteDirect(pkt.payload[0], now_s);
		}
	}

	/* fwd: a flood about to be forwarded, this node already the last hop of its
	 * path. A flood heard from its origin has no sender in the path: no change. */
	bool shouldYield(const Packet &fwd, uint8_t self, uint32_t now_s) const
	{
		const uint8_t hops = fwd.getPathHashCount();

		if (hops < 2) {
			return false;
		}
		uint8_t hash[MAX_HASH_SIZE];

		fwd.calculatePacketHash(hash);
		return shouldYield(fwd.path[(hops - 2) * fwd.getPathHashSize()], hash, self, now_s, &fwd);
	}

	/* True if a hidden peer that also hears last_hop ranks above self for this
	 * packet. With fwd, a peer that already sent it does not count. */
	bool shouldYield(uint8_t last_hop, const uint8_t *pkt_hash, uint8_t self, uint32_t now_s,
			 const Packet *fwd = nullptr) const
	{
		const uint32_t self_rank = rank(self, pkt_hash);

		for (const Entry &e : _pairs) {
			if (e.sightings >= SIGHTINGS && isFresh(e, now_s) && e.via == last_hop && rank(e.peer, pkt_hash) > self_rank &&
			    !isDirect(e.peer, now_s) && !(fwd && hasSent(*fwd, e.peer))) {
				return true;
			}
		}
		return false;
	}

	/* Added to the usual draw of the node that yields: the other copy, its
	 * window and two slots for the CAD and the TX start. */
	static uint32_t yieldDelayMs(uint32_t airtime_ms, uint32_t window_slots, uint32_t slot_ms)
	{
		return airtime_ms + (window_slots + 2U) * slot_ms;
	}

private:
	struct Entry {
		uint32_t heard_s;
		uint8_t via;   /* the node heard; 0 in _direct */
		uint8_t peer;
		uint8_t sightings;  /* periods it was heard in, up to SIGHTINGS; 0: free */
	};
	Entry _direct[ENTRIES] = {};
	Entry _pairs[ENTRIES] = {};

	static uint32_t rank(uint8_t id, const uint8_t *pkt_hash)
	{
		return forwardSlotRank(forwardSlotSeed(&id, pkt_hash, 1));
	}

	static bool isRepeaterAdvert(const Packet &pkt)
	{
		const int data = PUB_KEY_SIZE + 4 + SIGNATURE_SIZE;  /* key, timestamp, signature */

		if (pkt.getPayloadType() != PAYLOAD_TYPE_ADVERT || pkt.payload_len <= data) {
			return false;
		}
		/* A shared contact replays an advert its owner did not send now: codes { 0, 0 }. */
		if (pkt.hasTransportCodes() && pkt.transport_codes[0] == 0 && pkt.transport_codes[1] == 0) {
			return false;
		}
		return (pkt.payload[data] & 0x0F) == ADV_TYPE_REPEATER;
	}

	/* The peer is in the packet's path or is the repeater the advert is about. */
	static bool hasSent(const Packet &pkt, uint8_t peer)
	{
		const uint8_t size = pkt.getPathHashSize();

		for (int i = 0; i < pkt.getPathHashCount(); i++) {
			if (pkt.path[i * size] == peer) {
				return true;
			}
		}
		return isRepeaterAdvert(pkt) && pkt.payload[0] == peer;
	}

	static bool isFresh(const Entry &e, uint32_t now_s) { return e.sightings && now_s - e.heard_s <= EXPIRY_S; }

	bool isDirect(uint8_t peer, uint32_t now_s) const
	{
		for (const Entry &e : _direct) {
			if (e.peer == peer && isFresh(e, now_s)) {
				return true;
			}
		}
		return false;
	}

	void noteDirect(uint8_t peer, uint32_t now_s) { note(_direct, 1, 0, peer, now_s); }  /* one sighting is enough */

	void notePair(uint8_t via, uint8_t peer, uint8_t self, uint32_t now_s)
	{
		if (peer != self && peer != via && !isDirect(peer, now_s)) {
			note(_pairs, SIGHTINGS, via, peer, now_s);
		}
	}

	/* True if a gives way to a new entry before b: expired, then fewer sightings,
	 * then heard longer ago. */
	static bool isLessKnown(const Entry &a, const Entry &b, uint32_t now_s)
	{
		const uint8_t known_a = isFresh(a, now_s) ? a.sightings : 0;
		const uint8_t known_b = isFresh(b, now_s) ? b.sightings : 0;

		return known_a != known_b ? known_a < known_b : now_s - a.heard_s > now_s - b.heard_s;
	}

	/* Refreshes the entry, its sightings counted up to max, or takes a free one, or the least known. */
	static void note(Entry (&table)[ENTRIES], uint8_t max, uint8_t via, uint8_t peer, uint32_t now_s)
	{
		Entry *slot = &table[0];
		uint8_t sightings = 1;

		for (Entry &e : table) {
			if (e.sightings && e.via == via && e.peer == peer) {
				if (isFresh(e, now_s)) {
					const bool again = e.sightings < max && now_s / PERIOD_S != e.heard_s / PERIOD_S;

					sightings = uint8_t(e.sightings + again);
				}
				slot = &e;
				break;
			}
			if (slot->sightings && (!e.sightings || isLessKnown(e, *slot, now_s))) {
				slot = &e;
			}
		}
		*slot = {now_s, via, peer, sightings};
	}
};

} /* namespace mesh */
