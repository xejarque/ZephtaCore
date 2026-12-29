/*
 * SPDX-License-Identifier: MIT
 * ZephtaCore: replay guard for the CLI commands a companion takes over the air, as the servers'
 * ClientInfo::last_timestamp: each sender's newest accepted timestamp, from a floor set at boot.
 * RAM only, main thread only. Pure code, host tested.
 */

#pragma once

#include <stdint.h>
#include <string.h>

class CliReplay {
public:
	static const int SLOTS = 8;
	static const int KEY_LEN = 6;
	static const uint32_t BOOT_SLACK_S = 10;  /* REPLAY_BOOT_SLACK of the servers */

	/* At boot: nothing stamped before now, less the slack, is taken. */
	void begin(uint32_t now) { _floor = _boot = now > BOOT_SLACK_S ? now - BOOT_SLACK_S : 0; }

	/* True once for each newer timestamp of a sender. */
	bool accept(const uint8_t *key, uint32_t timestamp)
	{
		Slot *slot = &_slots[0];
		bool known = false;

		for (Slot &s : _slots) {
			if (s.mark != 0 && memcmp(s.key, key, KEY_LEN) == 0) {
				slot = &s;
				known = true;
				break;
			}
			if (s.mark < slot->mark) {
				slot = &s;  /* a free slot, else the oldest mark */
			}
		}
		if (timestamp <= (known ? slot->mark : _floor)) {
			return false;
		}
		if (!known) {
			if (slot->mark > _floor) {
				_floor = slot->mark;  /* the sender forgotten here is not replayed either */
			}
			memcpy(slot->key, key, KEY_LEN);
		}
		slot->mark = timestamp;
		return true;
	}

	/* A sender not taken since boot whose command is not newer than the boot floor: its clock may
	 * be behind ours, which it cannot tell from silence. */
	bool behind(const uint8_t *key, uint32_t timestamp) const
	{
		for (const Slot &s : _slots) {
			if (s.mark != 0 && memcmp(s.key, key, KEY_LEN) == 0) {
				return false;
			}
		}
		return timestamp <= _boot;
	}

private:
	struct Slot {
		uint8_t key[KEY_LEN];
		uint32_t mark;  /* 0 = free */
	};
	Slot _slots[SLOTS] = {};
	uint32_t _floor = 0;  /* the boot's, then the newest mark forgotten */
	uint32_t _boot = 0;
};
