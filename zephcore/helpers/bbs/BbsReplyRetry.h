/*
 * SPDX-License-Identifier: MIT
 * Replies and notifications the repeater BBS sent and nobody has acknowledged yet, on MeshCore
 * and on Meshtastic. Each one is kept to be sent again, TRIES times in all.
 */

#pragma once

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "BbsTypes.h"

namespace bbs {

class ReplyRetry {
public:
	/* A whole answer may take four. */
	static constexpr int SLOTS = 16;
	static constexpr uint8_t TRIES = 3;

	struct Entry {
		uint32_t node;       /* Meshtastic node number, 0 for a MeshCore user */
		uint32_t id;         /* Meshtastic packet id (0: the next try takes a new one), or the MeshCore timestamp */
		uint32_t ack[TRIES]; /* MeshCore: the ACK each try asks for */
		uint32_t due;
		uint32_t order;
		uint8_t tries;       /* sent so far; 0 is a free slot */
		uint8_t hop;         /* Meshtastic hop limit, or MeshCore path hash size */
		bool notice;         /* not the answer to the user's last message */
		bool flooded;        /* MeshCore: the first try flooded */
		uint8_t scope[16];   /* MeshCore: the region key a flood goes out in */
		uint8_t key[PUBKEY_LEN];
		char text[MAX_REPLY_BYTES + 1];
	};

	void clear() { memset(_entries, 0, sizeof(_entries)); }

	/* Keeps a text just sent for the first time; with no free slot the oldest one is given up. */
	Entry& add(const uint8_t key[PUBKEY_LEN], uint32_t node, uint32_t id, uint8_t hop, bool notice,
		   const char* text, uint32_t due_ms)
	{
		Entry* e = &_entries[0];

		for (int i = 0; i < SLOTS && e->tries != 0; i++) {
			if (_entries[i].tries == 0 || (int32_t)(_entries[i].order - e->order) < 0) {
				e = &_entries[i];
			}
		}
		memset(e, 0, sizeof(*e));
		memcpy(e->key, key, PUBKEY_LEN);
		e->node = node;
		e->id = id;
		e->hop = hop;
		e->notice = notice;
		e->due = due_ms;
		e->order = ++_order;
		e->tries = 1;
		snprintf(e->text, sizeof(e->text), "%s", text);
		return *e;
	}

	/* A MeshCore ACK, of any of the tries. */
	bool ack(uint32_t crc)
	{
		for (Entry& e : _entries) {
			for (uint8_t i = 0; e.node == 0 && i < e.tries; i++) {
				if (e.ack[i] == crc) {
					e.tries = 0;
					return true;
				}
			}
		}
		return false;
	}

	bool ackMt(uint32_t node, uint32_t id)
	{
		Entry* e = findMt(node, id);

		if (e != nullptr) {
			e->tries = 0;
		}
		return e != nullptr;
	}

	/* The node could not open id, but remembers it: it would drop a try with that id and still ACK it. */
	void unopenedMt(uint32_t node, uint32_t id)
	{
		if (Entry* e = findMt(node, id)) {
			e->id = 0;
		}
	}

	/* The user wrote something new: an answer to what came before is of no use now. */
	void answered(const uint8_t key[PUBKEY_LEN])
	{
		for (Entry& e : _entries) {
			if (!e.notice && memcmp(e.key, key, PUBKEY_LEN) == 0) {
				e.tries = 0;
			}
		}
	}

	/* A text to send again now, or nullptr. Those sent TRIES times are dropped here. */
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
	void resent(Entry& e, uint32_t due_ms)
	{
		e.tries++;
		e.due = due_ms;
	}

	void drop(Entry& e) { e.tries = 0; }

	/* The earliest due time, if anything is kept. */
	bool nextDue(uint32_t now_ms, uint32_t& due_ms) const
	{
		bool any = false;

		for (const Entry& e : _entries) {
			if (e.tries != 0 && (!any || (int32_t)(e.due - due_ms) < 0)) {
				due_ms = (int32_t)(e.due - now_ms) > 0 ? e.due : now_ms;
				any = true;
			}
		}
		return any;
	}

private:
	Entry* findMt(uint32_t node, uint32_t id)
	{
		for (Entry& e : _entries) {
			if (e.tries != 0 && e.node == node && e.node != 0 && e.id == id && id != 0) {
				return &e;
			}
		}
		return nullptr;
	}

	Entry _entries[SLOTS] = {};
	uint32_t _order = 0;
};

}  // namespace bbs
