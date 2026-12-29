/*
 * SPDX-License-Identifier: MIT
 * Zephtacore: the repeater's Meshtastic side. It repeats Meshtastic floods on
 * the radio it shares with MeshCore, announces itself with a NodeInfo on its
 * primary channel, and answers the "z.mt." CLI commands. Nothing here enters the
 * MeshCore routing path.
 */

#include "RepeaterMesh.h"

#if IS_ENABLED(CONFIG_ZEPHTACORE_MESHTASTIC)

#include <adapters/sensors/ZephyrSensorManager.h>
#include <helpers/meshtastic/MtConfig.h>
#include <helpers/meshtastic/MtContactKey.h>
#include <helpers/battery_curve.h>
#include <Serial.h>
#include <stdio.h>
#include <string.h>

#include <zephyr/logging/log.h>
LOG_MODULE_DECLARE(zephcore_repeater, CONFIG_ZEPHCORE_MAIN_LOG_LEVEL);

static constexpr uint8_t kPrimaryChannel = 0;
static constexpr uint8_t kBotChannel = 1;

/* The position MeshCore adverts carry, the battery and the radio's utilisation. */
bool RepeaterMesh::MtSource::position(mt::Position &pos)
{
	return MtRelayPort::advertPosition(m._prefs, sensors.node_lat, sensors.node_lon, m.getRTCClock()->getCurrentTime(), pos);
}

/* Channel utilisation is the share of the time since the last report that the
 * radio spent receiving or sending. */
bool RepeaterMesh::MtSource::metrics(mt::DeviceMetrics &d)
{
	const uint32_t now = (uint32_t)m._ms->getMillis();
	const uint32_t tx = (uint32_t)m.getTotalAirTime();
	const uint32_t rx = (uint32_t)m.getReceiveAirTime();
	const uint32_t span = now - at;
	const uint16_t mv = m._board.getBattMilliVolts();

	if (span > 0) {
		d.channel_utilization = 100.0f * (float)((tx - last_tx) + (rx - last_rx)) / (float)span;
		d.air_util_tx = 100.0f * (float)(tx - last_tx) / (float)span;
		if (d.channel_utilization > 100.0f) {
			d.channel_utilization = 100.0f;
		}
	}
	at = now;
	last_tx = tx;
	last_rx = rx;
	/* No battery reading: powered, which Meshtastic says as a level above 100. */
	d.battery_level = mv ? battery_curve_lookup(&battery_curve_default, mv) : 101;
	d.has_voltage = mv != 0;
	d.voltage = (float)mv / 1000.0f;
	d.uptime_s = (uint32_t)(k_uptime_get() / 1000);
	const uint32_t now_s = m.getRTCClock()->getCurrentTime();

	d.time = now_s > MtRelayPort::kClockSetAfter ? now_s : 0;
	return true;
}

/* A companion adds " (MT)" to a contact name and cuts it at 31 bytes: the BBS suffix stays. */
static constexpr size_t kMtBbsNameCap = 27;

const char *RepeaterMesh::mtNodeName(char *buf, size_t cap) const
{
#if IS_ENABLED(CONFIG_ZEPHCORE_REPEATER_BBS)
	if (_bbs_running) {
		bbs::formatBbsName(_prefs.node_name, _prefs.bbs.access, buf, cap);
		return buf;
	}
#endif
	(void)buf; (void)cap;
	return _prefs.node_name;
}

/* Only the BBS answers a direct message to a repeater. */
bool RepeaterMesh::mtTakesMessages() const
{
#if IS_ENABLED(CONFIG_ZEPHCORE_REPEATER_BBS)
	return _bbs_running;
#else
	return false;
#endif
}

/* The name changed: our NodeInfo says so as soon as its gate lets it. */
void RepeaterMesh::mtRefreshName()
{
	char name[kMtBbsNameCap];

	if (!_mt_ready) {
		return;
	}
	MtRelayPort::renameSelf(_mt, mtNodeName(name, sizeof(name)));
	_mt.setTakesMessages(mtTakesMessages());
	_mtport.arm((uint32_t)_ms->getMillis(), _prefs.mt);
}

/* Pushes our settings into the bridge; also the first start. */
void RepeaterMesh::mtApplyPrefs()
{
	const mt::RepeaterPrefs &p = _prefs.mt;

	_radio->setMtListen(p.enable != 0);
	_mt.setScreen(&_mt_screen);
	char name[kMtBbsNameCap];

	if (!_mt_ready) {
		MtRelayPort::initSelf(_mt, self_id, mtNodeName(name, sizeof(name)), *getRNG());
		MtRelayPort::initPki(_mt, self_id);
		_mt_ready = true;
	} else {
		MtRelayPort::renameSelf(_mt, mtNodeName(name, sizeof(name)));
	}
	_mt.setTakesMessages(mtTakesMessages());
	_mtport.apply(p);
	mtSetChannels();
	_mtport.arm((uint32_t)_ms->getMillis(), p);
}

/* The primary channel, and the ping bot's while the bot is on. */
void RepeaterMesh::mtSetChannels()
{
	const mt::RepeaterPrefs &p = _prefs.mt;

	_mt.clearChannels();
	_mt.setChannel(kPrimaryChannel, p.channel, p.psk, p.psk_len);
	if (_prefs.ping.mt.enable) {
		const uint8_t index = ping::kMtPskIndex;

		_mt.setChannel(kBotChannel, PING_MT_CHANNEL, &index, 1);
	}
}

/* Keys kept, as many as Meshtastic's NodeDB holds on nRF52 (MAX_NUM_NODES). */
static constexpr uint32_t kMtMaxKeys = 120;
/* Keys a full file drops at once, so it is not rewritten for every new node. */
static constexpr uint32_t kMtKeysDropped = kMtMaxKeys / 8;

/* At kMtMaxKeys, the keys learned longest ago of nodes not heard in two hours make room. */
void RepeaterMesh::mtStoreKey(uint32_t node, const uint8_t key[32])
{
	auto online = [](uint32_t n, void *self) { return static_cast<RepeaterMesh *>(self)->_mtport.isOnline(n); };
	mt::KeyEviction evict(online, this, kMtKeysDropped);
	auto hour = [](void *) { return (uint32_t)(k_uptime_get() / (3600 * 1000)); };

	switch (_store->putMtKey(node, key, kMtMaxKeys, mt::KeyEviction::keep, &evict, hour)) {
	case MTKEY_STORED:
		LOG_INF("mt: key of %08x stored", (unsigned)node);
		break;
	case MTKEY_FAILED:
		LOG_WRN("mt: key of %08x not stored", (unsigned)node);
		break;
	default:
		break;
	}
}

void RepeaterMesh::mtSendAck(uint32_t to, uint32_t request_id, uint8_t hop_limit)
{
	uint8_t key[32];

	if (_store->getMtKey(to, key)) {
		_mtport.sendAck(to, request_id, key, hop_limit);
	}
}

void RepeaterMesh::MtSink::onNodeInfo(uint32_t from, const mt::User &user)
{
	uint8_t known[32];
	const bool has_known = m._store->getMtKey(from, known);

	if (!mt::nodeInfoTaken(has_known ? known : nullptr, user.has_public_key, user.public_key)) {
		LOG_WRN("mt: NodeInfo of %08x without its known key, dropped", (unsigned)from);
		return;
	}
	m._mtport.neighbours().setName(from, user.short_name);
	m._mtport.noteRole(from, user.role);
	if (user.has_public_key && !has_known) {
		m.mtStoreKey(from, user.public_key);
	}
}

void RepeaterMesh::MtSink::onNodeInfoRequest(const mt::NodeInfoAsk &ask)
{
	m._mtport.answerNodeInfo(ask, (uint32_t)m._ms->getMillis(), m._prefs.mt, kPrimaryChannel);
}

void RepeaterMesh::MtSink::onPositionRequest(const mt::PositionAsk &ask)
{
	m._mtport.answerPosition(ask, (uint32_t)m._ms->getMillis(), m._mt_source);
}

/* The route goes to the console as it arrives; a remote admin reads it with mt.trace. */
void RepeaterMesh::MtSink::onTraceAnswer(const mt::TraceAnswer &answer)
{
	const uint32_t now_ms = (uint32_t)m._ms->getMillis();
	char line[mt::TraceRun::kMaxText];

	if (m._mtport.traceAnswered(answer, now_ms)) {
		m._mtport.formatTrace(line, sizeof(line), now_ms);
		Serial.print("\r\n  -> ");
		Serial.print(line);
		Serial.print("\r\n");
	}
}

bool RepeaterMesh::MtSink::peerKey(uint32_t node, uint8_t key[32])
{
	return m._store->getMtKey(node, key);
}

/* With the BBS on, a direct message is a request to it. Else a repeater shows no message, but
 * acknowledges it as a router does. */
bool RepeaterMesh::MtSink::onDirectText(uint32_t from, uint32_t id, uint32_t reply_id, bool want_ack,
					const char *text, size_t len, int8_t snr_x4, uint8_t hops,
					uint8_t ack_hops)
{
	(void)reply_id; (void)text; (void)len; (void)snr_x4; (void)hops;
#if IS_ENABLED(CONFIG_ZEPHCORE_REPEATER_BBS)
	/* Not taken: no ACK, and the sender's next copy is offered again. */
	if (m._bbs_running && !m.bbsMtAccept(from, text, len, snr_x4, hops, ack_hops)) {
		return false;
	}
#endif
	if (want_ack) {
		m.mtSendAck(from, id, ack_hops);
	}
	return true;
}

void RepeaterMesh::MtSink::onDirectRepeat(uint32_t from, uint32_t id)
{
	m.mtSendAck(from, id, 0);
}

void RepeaterMesh::MtSink::onAckForAck(uint32_t from, uint32_t request_id)
{
	m.mtSendAck(from, request_id, 0);
}

void RepeaterMesh::MtSink::onAck(uint32_t from, uint32_t request_id, uint32_t error_reason)
{
#if IS_ENABLED(CONFIG_ZEPHCORE_REPEATER_BBS)
	if (error_reason == 0) {
		m._bbs_retry.ackMt(from, request_id);
	} else if (error_reason == mt::ROUTING_PKI_UNKNOWN_PUBKEY) {
		m._bbs_retry.unopenedMt(from, request_id);
	}
#else
	(void)request_id;
#endif
	if (error_reason == mt::ROUTING_PKI_UNKNOWN_PUBKEY) {
		m._mtport.sendNodeInfoSoon(from, kPrimaryChannel, (uint32_t)m._ms->getMillis(), m._prefs.mt);
	}
}

void RepeaterMesh::MtSink::onTraceRequest(const mt::TraceAsk &ask)
{
	m._mtport.answerTrace(ask);
}

void RepeaterMesh::MtSink::onNakDue(const mt::Nak &nak)
{
	m._mtport.sendNak(nak, kPrimaryChannel);
}

void RepeaterMesh::MtSink::onText(uint8_t channel_id, uint32_t from, uint32_t to, uint32_t id,
				  uint32_t reply_id, const char *text, size_t len, int8_t snr_x4,
				  uint8_t hops, uint8_t relay)
{
	/* A unicast text on a channel is a legacy direct message, which Meshtastic drops rather
	 * than answer it as a channel message. */
	if (to != mt::kBroadcast) {
		return;
	}
	(void)reply_id;
	if (channel_id == kBotChannel) {
		m.mtPing(text, len, id, snr_x4, hops, relay, hops == 0 && relay != 0 && (uint8_t)from != relay);
	}
}

/* Answers as a reply to the message, on the channel it came on. The text has no sender, so no "@[name]", whatever it contains. */
void RepeaterMesh::mtPing(const char *text, size_t len, uint32_t id, int8_t snr_x4, uint8_t hops, uint8_t relay, bool relayed)
{
	char line[ping::kTriggerMax + 2];
	char out[96];
	const ping::Heard heard = {hops, snr_x4, (int16_t)_radio->getLastRSSI(),
				   {&relay, 1, (uint8_t)(hops || relayed ? 1 : 0)}, relayed, true};

	if (!_prefs.mt.enable || len >= sizeof(line)) {
		return;
	}
	memcpy(line, text, len);
	line[len] = '\0';
	size_t n = ping::reply(_prefs.ping, _ping_stats.mt, ping::PROTO_MT, line, heard, nullptr, nullptr,
			       out, sizeof(out), &_ping_limit_mt, getRTCClock()->getCurrentTime());
	uint8_t frame[mt::kMaxTxFrame];

	if (n == 0) {
		return;
	}
	n = _mt.buildText(kBotChannel, mt::kBroadcast, out, n, frame, sizeof(frame), id);
	if (n == 0 || !_mtport.send(frame, n, mt::OwnFrame::BotReply, snr_x4)) {
		ping::unsent(_ping_stats.mt);
	}
}

bool RepeaterMesh::onRecvForeign(const uint8_t raw[], int len, float snr, float rssi)
{
	(void)rssi;
	_mt_screen.setNow((uint32_t)_ms->getMillis());
	MtRelayPort::Policy policy = MtRelayPort::policyFor(_prefs.mt);
	policy.no_repeat = low_battery_eco_active();  /* eco: repeating is off (ADR 0020) */
	const mt::RxResult r = _mtport.onFrame(raw, len, snr, _mt_sink, policy);
	mt::Header h;

	if (r != mt::RX_NOT_MESHTASTIC && r != mt::RX_IGNORED && mt::parseHeader(raw, (size_t)len, h)) {
		_rx_mt.heard(h.hopStart() ? h.hopsAway() : rxstats::kUnknownHops,
			     &h.relay, h.relay ? 1 : 0, (uint32_t)(k_uptime_get() / 1000));
	}
	return r != mt::RX_NOT_MESHTASTIC;
}

/* NodeInfo, position and telemetry on the primary channel, as Meshtastic's own default does. */
void RepeaterMesh::mtTick()
{
	_mtport.tick((uint32_t)_ms->getMillis(), _prefs.mt, kPrimaryChannel, _mt_source);
}

const char* RepeaterMesh::sendMtNodeInfo()
{
	if (!_prefs.mt.enable) {
		return "Error: Meshtastic is off";
	}
	return _mtport.sendNodeInfo(kPrimaryChannel, (uint32_t)_ms->getMillis(), _prefs.mt) ? "OK - NodeInfo queued" : "Error: NodeInfo busy, rate limited or TX queue full";
}

namespace {
class MtNeighbours : public neighbours::TableList {
public:
	using TableList::TableList;

protected:
	void label(const neighbours::Entry &e, neighbours::Row &r) const override
	{
		neighbours::nameOrNode(e, r);
	}
};
} /* namespace */

void RepeaterMesh::mtFormatNeighbours(char *reply, size_t cap, size_t page, bool recent) const
{
	neighbours::format(reply, cap, "Meshtastic neighbors",
			   MtNeighbours(_mtport.neighbours(), (uint32_t)(k_uptime_get() / 1000)), page, recent);
}

void RepeaterMesh::mtStartTrace(const char *target, char *reply, size_t cap)
{
	if (!_prefs.mt.enable) {
		snprintf(reply, cap, "Error: Meshtastic is off");
		return;
	}
	uint32_t node;

	if (_mtport.findNode(target, node, reply, cap)) {
		_mtport.startTrace(node, kPrimaryChannel, (uint32_t)_ms->getMillis(), reply, cap);
	}
}

void RepeaterMesh::mtFormatTrace(char *reply, size_t cap) const
{
	_mtport.formatTrace(reply, cap, (uint32_t)_ms->getMillis());
}

void RepeaterMesh::mtFormatStats(char *reply, size_t cap) const
{
	_mtport.formatStats(reply, cap);
}

#endif /* CONFIG_ZEPHTACORE_MESHTASTIC */
