/*
 * SPDX-License-Identifier: MIT
 * Requests the companion's BBS modem sent and nobody has confirmed yet. Each one is sent again
 * with the same timestamp, which the BBS takes for a retry and does not run twice.
 */

#pragma once

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "BbsTypes.h"

namespace bbs {

class ModemResend {
public:
	static constexpr int SLOTS = 4;
	static constexpr uint8_t TRIES = 3;
	static constexpr size_t TEXT_MAX = 175; /* a companion frame, so no try is cut shorter */
	static constexpr uint32_t MIN_WAIT_MS = 4000;
	static constexpr uint32_t MAX_WAIT_MS = 60000;
	/* Past the sender's own timeout, so a dead route has been given up by then. */
	static constexpr uint32_t MARGIN_MS = 500;

	struct Entry {
		uint32_t session;  /* of the client that asked */
		uint32_t wire_seq; /* of the request, which its reply carries */
		uint32_t timestamp;
		uint32_t ack[TRIES];
		uint32_t due;
		uint8_t tries; /* sent so far; 0 is a free slot */
		uint8_t peer[PUBKEY_LEN];
		char text[TEXT_MAX + 1];
	};

	/* How long to wait for the ACK, from the sender's own estimate. */
	static uint32_t wait(uint32_t estimate_ms)
	{
		const uint32_t ms = estimate_ms > MAX_WAIT_MS ? MAX_WAIT_MS : estimate_ms + MARGIN_MS;

		return ms < MIN_WAIT_MS ? MIN_WAIT_MS : ms > MAX_WAIT_MS ? MAX_WAIT_MS : ms;
	}

	/* A request just sent. An older one to the same BBS goes, its client having moved on. With
	 * no free slot the next one in turn makes room. */
	Entry& add(const uint8_t peer[PUBKEY_LEN], uint32_t wire_seq, uint32_t timestamp, uint32_t ack,
		   const char* text, uint32_t due_ms)
	{
		Entry* e = nullptr;

		for (Entry& x : _entries) {
			if (x.tries != 0 && memcmp(x.peer, peer, PUBKEY_LEN) == 0) {
				x.tries = 0;
			}
			if (!e && x.tries == 0) {
				e = &x;
			}
		}
		if (!e) {
			e = &_entries[_next];
			_next = (_next + 1) % SLOTS;
		}
		memset(e, 0, sizeof(*e));
		memcpy(e->peer, peer, PUBKEY_LEN);
		e->wire_seq = wire_seq;
		e->timestamp = timestamp;
		e->ack[0] = ack;
		e->due = due_ms;
		e->tries = 1;
		snprintf(e->text, sizeof(e->text), "%s", text);
		return *e;
	}

	/* The node could not open id: the next try takes a new one (MtDirect::unopened). */
	void unopened(uint32_t id)
	{
		for (Entry& e : _entries) {
			if (e.ack[0] == id) {
				e.ack[0] = 0;
			}
		}
	}

	/* The ACK of any of the tries. */
	void delivered(uint32_t ack)
	{
		for (Entry& e : _entries) {
			for (uint8_t i = 0; i < e.tries; i++) {
				if (ack != 0 && e.ack[i] == ack) {
					e.tries = 0;
				}
			}
		}
	}

	/* A reply came, so the request arrived. */
	void answered(uint32_t wire_seq)
	{
		for (Entry& e : _entries) {
			if (e.wire_seq == wire_seq) {
				e.tries = 0;
			}
		}
	}

	/* A request to send again now, or nullptr. Those sent TRIES times are dropped here. */
	Entry* due(uint32_t now_ms)
	{
		for (Entry& e : _entries) {
			if (e.tries == 0 || (int32_t)(now_ms - e.due) < 0) {
				continue;
			}
			if (e.tries < TRIES) {
				return &e;
			}
			e.tries = 0;
		}
		return nullptr;
	}

	/* The try due() gave was made, or could not be: it counts either way. */
	void resent(Entry& e, uint32_t ack, uint32_t due_ms)
	{
		e.ack[e.tries++] = ack;
		e.due = due_ms;
	}

	void drop(Entry& e) { e.tries = 0; }

private:
	Entry _entries[SLOTS] = {};
	int _next = 0;
};

}  // namespace bbs
