/*
 * SPDX-License-Identifier: MIT
 * When our NodeInfo goes out, as Meshtastic's NodeInfoModule decides it: the channel's
 * utilisation, the nodes online, the timeout between two NodeInfo and the requests already
 * answered. Pure code, host tested.
 */

#pragma once

#include <stdint.h>
#include "MtConfig.h"
#include "MtPolicy.h"

namespace mt {

/* Share of the last minute the radio was busy receiving or sending, in six buckets of ten
 * seconds (AirTime::channelUtilizationPercent). Fed with the radio's running total of busy
 * milliseconds whenever it may have changed: what it gained since the last note counts in
 * the bucket of now. now_ms may wrap. */
class ChannelUtil {
public:
	static constexpr uint32_t kBucketMs = 10000;
	static constexpr int kBuckets = 6;

	void note(uint32_t now_ms, uint32_t busy_total_ms)
	{
		advance(now_ms);
		if (_noted) {
			_busy[_bucket] += busy_total_ms - _total;
		}
		_total = busy_total_ms;
		_noted = true;
	}

	/* AirTime::isTxAllowedChannelUtil: busy less than limit percent of the last minute. */
	bool below(uint32_t now_ms, uint32_t limit)
	{
		return percent(now_ms) < limit;
	}

	/* AirTime::channelUtilizationPercent, rounded down. */
	uint32_t percent(uint32_t now_ms)
	{
		uint64_t busy = 0;

		advance(now_ms);
		for (uint32_t b : _busy) {
			busy += b;
		}
		return (uint32_t)(busy * 100u / ((uint64_t)kBucketMs * kBuckets));
	}

private:
	uint32_t _busy[kBuckets] = {};
	uint32_t _bucket_ms = 0;  /* start of the current bucket */
	uint32_t _total = 0;
	uint8_t _bucket = 0;
	bool _started = false;
	bool _noted = false;

	void advance(uint32_t now_ms)
	{
		if (!_started) {
			_bucket_ms = now_ms;
			_started = true;
			return;
		}
		for (int i = 0; i < kBuckets && now_ms - _bucket_ms >= kBucketMs; i++) {
			_bucket = (uint8_t)((_bucket + 1) % kBuckets);
			_busy[_bucket] = 0;
			_bucket_ms += kBucketMs;
		}
		if (now_ms - _bucket_ms >= kBucketMs) {  /* a minute or more of silence */
			_bucket_ms = now_ms;
		}
	}
};

/* Nodes heard in the last two hours (NodeDB::getNumOnlineMeshNodes). A full table forgets the
 * node heard longest ago, so it counts up to kSlots. now_s may wrap. */
class OnlineNodes {
public:
	static constexpr int kSlots = 64;
	static constexpr uint32_t kOnlineS = 2u * 3600u;

	void heard(uint32_t node, uint32_t now_s)
	{
		int slot = 0;

		for (int i = 0; i < kSlots; i++) {
			if (_node[i] == node) {
				_at_s[i] = now_s;
				return;
			}
			if (!online(i, now_s)) {
				slot = i;
			} else if (online(slot, now_s) && now_s - _at_s[i] > now_s - _at_s[slot]) {
				slot = i;
			}
		}
		_node[slot] = node;
		_at_s[slot] = now_s;
	}

	bool has(uint32_t node, uint32_t now_s) const
	{
		for (int i = 0; i < kSlots; i++) {
			if (_node[i] == node && online(i, now_s)) {
				return true;
			}
		}
		return false;
	}

	/* The nodes online whose number ends in suffix, at most max of them in out; how many there are. */
	int withSuffix(uint16_t suffix, uint32_t now_s, uint32_t *out, int max) const
	{
		int n = 0;

		for (int i = 0; i < kSlots; i++) {
			if (online(i, now_s) && (uint16_t)_node[i] == suffix) {
				if (n < max) {
					out[n] = _node[i];
				}
				n++;
			}
		}
		return n;
	}

	uint32_t count(uint32_t now_s) const
	{
		uint32_t n = 0;

		for (int i = 0; i < kSlots; i++) {
			n += online(i, now_s) ? 1 : 0;
		}
		return n;
	}

private:
	uint32_t _node[kSlots] = {};
	uint32_t _at_s[kSlots] = {};

	bool online(int i, uint32_t now_s) const { return _node[i] != 0 && now_s - _at_s[i] < kOnlineS; }
};

/* Least time between two NodeInfo of ours (NodeInfoModule::allocReply): 30 minutes, longer
 * on a mesh of more than 40 nodes online by 2^sf / (bw * 100) for each node above 40, except
 * for a router, which never scales (Default::getConfiguredOrDefaultMsScaled). */
inline uint32_t nodeInfoTimeoutMs(uint8_t role, uint32_t online, uint8_t sf, float bw_khz)
{
	constexpr uint32_t kBaseMs = 30u * 60u * 1000u;
	constexpr double kMaxMs = 2147483647.0;

	if (role == ROLE_ROUTER || role == ROLE_ROUTER_LATE || online <= 40 || bw_khz <= 0.0f) {
		return kBaseMs;
	}
	const double ms = (double)kBaseMs +
			  (double)kBaseMs * (double)(online - 40) * (double)(1u << sf) / ((double)bw_khz * 100.0);

	return ms >= kMaxMs ? (uint32_t)kMaxMs : (uint32_t)ms;
}

/* What NodeInfoModule keeps to decide whether our NodeInfo goes out: when the last one did,
 * and when each node last asked for one. now_ms and now_s may wrap. */
class NodeInfoGate {
public:
	static constexpr uint32_t kAskedS = 12u * 3600u;  /* USERPREFS_NODEINFO_REPLY_SUPPRESS_SECS */
	static constexpr uint32_t kShortMs = 60u * 1000u;  /* a NodeInfo someone is waiting for */
	static constexpr int kAskers = 16;

	/* A node asked for a NodeInfo, of us or of anyone: true when it had asked within kAskedS.
	 * Every request is remembered, answered or not, so a node that keeps asking is not answered. */
	bool askedRecently(uint32_t node, uint32_t now_s)
	{
		int slot = 0;

		for (int i = 0; i < kAskers; i++) {
			if (_asker[i] == node) {
				const bool recent = now_s - _asked_s[i] < kAskedS;

				_asked_s[i] = now_s;
				return recent;
			}
			if (_asker[slot] != 0 && (_asker[i] == 0 || now_s - _asked_s[i] > now_s - _asked_s[slot])) {
				slot = i;  /* a free slot, else the node that asked longest ago */
			}
		}
		_asker[slot] = node;
		_asked_s[slot] = now_s;
		return false;
	}

	/* No NodeInfo of ours within timeout_ms, or within kShortMs when short. */
	bool clear(uint32_t now_ms, uint32_t timeout_ms, bool short_timeout) const
	{
		return !_sent || now_ms - _sent_ms >= (short_timeout ? kShortMs : timeout_ms);
	}
	/* Until clear() with the same timeout_ms, 0 when it is clear already. */
	uint32_t waitMs(uint32_t now_ms, uint32_t timeout_ms) const
	{
		return clear(now_ms, timeout_ms, false) ? 0 : timeout_ms - (now_ms - _sent_ms);
	}

	void sent(uint32_t now_ms)
	{
		_sent_ms = now_ms;
		_sent = true;
	}

private:
	uint32_t _asker[kAskers] = {};
	uint32_t _asked_s[kAskers] = {};
	uint32_t _sent_ms = 0;
	bool _sent = false;
};

/* When our NodeInfo goes out unasked: soon after boot or a change of settings, then once a period.
 * A round that could not send it waits a period, except while the change is still unannounced:
 * then it comes again when the gate opens, or after kRetryMs when something else held it.
 * now_ms may wrap. */
class NodeInfoTimer {
public:
	static constexpr uint32_t kFirstMs = 30u * 1000u;
	static constexpr uint32_t kRetryMs = PositionTimer::kRetryMs;

	void changed(uint32_t now_ms, bool on)
	{
		_unannounced = on;
		if (on) {
			_timer.arm(now_ms, kFirstMs);
		} else {
			_timer.stop();
		}
	}
	/* Our NodeInfo went to everyone. */
	void announced() { _unannounced = false; }
	/* The round that came due is over; gate_ms: until the gate opens. period_s 0: off. */
	void done(uint32_t now_ms, uint32_t period_s, uint32_t gate_ms)
	{
		if (_unannounced && period_s) {
			_timer.arm(now_ms, gate_ms ? gate_ms : kRetryMs);
		} else {
			_timer.rearm(now_ms, true, period_s);
		}
	}
	bool due(uint32_t now_ms) const { return _timer.due(now_ms); }
	const Timer &timer() const { return _timer; }

private:
	Timer _timer;
	bool _unannounced = false;
};

} /* namespace mt */
