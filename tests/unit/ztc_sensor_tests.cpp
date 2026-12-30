// The sensor role's requests, subscriptions and telemetry lookups, compiled from app/SensorMesh.cpp over a fake node.
#include "test.h"
#include <GPSLocHelper.h>
#include <helpers/ClientACL.h>
#include <helpers/SensorManager.h>
#include <helpers/cli_reply.h>
#include <helpers/sensors/LPPDataHelpers.h>
#include <helpers/sensors/SensorRules.h>
#include <helpers/sensors/TimeSeriesData.h>

#include <cmath>
#include <cstring>
#include <string>
#include <vector>

namespace {

using std::isnan;

constexpr uint32_t NOW = 1700000000;

struct Rtc {
	uint32_t getCurrentTime() { return NOW; }
};

struct Rng {
	void random(uint8_t *dest, size_t len) { memset(dest, 0x5A, len); }
};

struct Board {
	uint16_t getBattMilliVolts() { return 4000; }
	float getMCUTemperature() { return NAN; }
};

struct Sensors {
	void querySensors(uint8_t, CayenneLPP &) {}
};

struct RegionEntry {
	uint16_t id;
	char name[16];
	bool isWildcard() const { return id == 0; }
};

struct Regions {
	RegionEntry region = {7, "bcn"};
	RegionEntry *getDefaultRegion() { return &region; }
};

bool gps_is_enabled() { return false; }
void gps_request_fresh_fix() {}

struct SensorMesh {
	Board _board;
	Sensors sensors;
	Regions region_map;
	RegionEntry *recv_pkt_region = nullptr;
	ClientACL acl;
	CayenneLPP telemetry{MAX_PACKET_PAYLOAD - 4};
	uint8_t reply_data[MAX_PACKET_PAYLOAD] = {};
	Rtc rtc;
	Rng rng;
	std::vector<MinMaxAvg> series;

	Rtc *getRTCClock() { return &rtc; }
	Rng *getRNG() { return &rng; }
	int querySeriesData(uint32_t, uint32_t, MinMaxAvg dest[], int max_num)
	{
		int n = 0;
		for (; n < (int)series.size() && n < max_num; n++) {
			dest[n] = series[n];
		}
		return n;
	}

	bool telemHasChanged(ClientInfo *c);
	uint8_t handleRequest(ClientInfo *from, uint32_t sender_timestamp, uint8_t req_type, uint8_t *payload,
			      size_t payload_len, size_t max_len);
	bool findTelemValueIf(uint8_t channel, uint8_t type, float &value);

	/* True when the reply grants the subscription. */
	bool subscribe(ClientInfo *c, const std::vector<uint8_t> &deltas, uint8_t declared_len)
	{
		std::vector<uint8_t> payload = {1, 2, 3, 4, 0x58, 0x02, 0, declared_len};   // tag, 600 s
		payload.insert(payload.end(), deltas.begin(), deltas.end());
		CHECK(handleRequest(c, NOW, 0x08, payload.data(), payload.size(), sizeof(reply_data)) >= 8);
		return reply_data[4] != 0 || reply_data[5] != 0;
	}
	bool subscribe(ClientInfo *c, const std::vector<uint8_t> &deltas)
	{
		return subscribe(c, deltas, (uint8_t)deltas.size());
	}
};

#include "ztc_role_sensor_requests.inc"

constexpr size_t CLI_REPLY_SIZE = cli_reply::LOCAL_REPLY_SIZE;
constexpr size_t CLI_REMOTE_REPLY_SIZE = cli_reply::REMOTE_REPLY_SIZE;

struct CustomCli {
	virtual ~CustomCli() = default;
	virtual bool handleCustomCommand(uint32_t sender_timestamp, char *command, char *reply) = 0;
};

struct MyMesh : CustomCli {
	SensorRules cfg;
	void applyConfig() {}
	void saveConfig() {}
#include "ztc_role_sensor_cli.inc"
};

}  // namespace

TEST(ztc_sensor_subscribe_bounds, "ZTC-SENSOR-001", "A subscription whose records do not fit is refused, and a snapshot stays inside its client") {
	SensorMesh node;
	ClientInfo *c = node.acl.getClientByIdx(0);
	ClientInfo *next = node.acl.getClientByIdx(1);
	c->permissions = PERM_ACL_READ_ONLY;
	memset(next->id.pub_key, 0xAA, PUB_KEY_SIZE);
	const std::vector<uint8_t> key(next->id.pub_key, next->id.pub_key + PUB_KEY_SIZE);
	node.telemetry.addVoltage(1, 4.0f);

	/* 4 + 4 + 3 bytes and the header of an 8-byte record. */
	const bool granted = node.subscribe(c, {1, LPP_VOLTAGE, 0, 10, 1, LPP_TEMPERATURE, 0, 5,
						1, LPP_RELATIVE_HUMIDITY, 2, 1, LPP_POLYLINE, 0});
	node.telemHasChanged(c);
	CHECK(std::vector<uint8_t>(next->id.pub_key, next->id.pub_key + PUB_KEY_SIZE) == key);
	CHECK(!granted);

	/* A length beyond the request, which leaves the subscription as it was. */
	CHECK(node.subscribe(c, {1, LPP_VOLTAGE, 0, 10}));
	CHECK(!node.subscribe(c, {1, LPP_VOLTAGE, 0, 10}, 8));
	CHECK(c->extra.sensor.min_deltas_len == 4);

	/* A full one: a distance for the GPS position, whose 9 bytes end the snapshot. */
	CHECK(node.subscribe(c, {1, LPP_RELATIVE_HUMIDITY, 2, 1, LPP_GPS, 0, 0, 0, 50}));
	node.telemetry.addGPS(1, 41.4f, 2.2f, 10.0f);
	CHECK(node.telemHasChanged(c));
	CHECK(!node.telemHasChanged(c));
	CHECK(std::vector<uint8_t>(next->id.pub_key, next->id.pub_key + PUB_KEY_SIZE) == key);
}

TEST(ztc_sensor_humidity, "ZTC-SENSOR-002", "Humidity reads back as it was sent, and keeps its bytes in the min/max/avg reply and the minimum change") {
	SensorMesh node;
	ClientInfo *c = node.acl.getClientByIdx(0);
	c->permissions = PERM_ACL_READ_ONLY;
	const auto read = [&](float sent) {
		float v = -1;
		node.telemetry.reset();
		node.telemetry.addRelativeHumidity(2, sent);
		CHECK(node.findTelemValueIf(2, LPP_RELATIVE_HUMIDITY, v));
		return v;
	};
	for (int half = 0; half <= 200; half++) {
		CHECK(read(half / 2.0f) == half / 2.0f);
	}

	/* The app divides by 2, as for the telemetry itself. */
	node.series.push_back({read(40.5f), read(85.0f), read(60.0f), LPP_RELATIVE_HUMIDITY, 2});
	uint8_t window[10] = {0x10, 0x0E};
	CHECK(node.handleRequest(c, NOW, 0x04, window, sizeof(window), sizeof(node.reply_data)) == 13);
	CHECK(std::vector<uint8_t>(&node.reply_data[8], &node.reply_data[13]) ==
	      std::vector<uint8_t>({2, LPP_RELATIVE_HUMIDITY, 81, 170, 120}));

	CHECK(node.subscribe(c, {2, LPP_RELATIVE_HUMIDITY, 10}));   // 5 %
	read(50.0f);
	CHECK(node.telemHasChanged(c));
	read(55.0f);
	CHECK(!node.telemHasChanged(c));
	read(55.5f);
	CHECK(node.telemHasChanged(c));
}

TEST(ztc_sensor_cli_cap, "ZTC-SENSOR-003", "A long alert list after an `xx|` prefix ends inside the reply buffer, on the console and over the air") {
	MyMesh app;
	char reply[CLI_REPLY_SIZE + 8];
	while (app.cfg.num_rules < SENSOR_MAX_RULES) {
		char add[] = "alert add 1 volt below 3.4 3.5 hi 0123456789012345678901234567890123456789";
		CHECK(app.handleCustomCommand(0, add, reply));
		CHECK(std::string(reply) == "OK");
	}
	for (SensorRule &r : app.cfg.rules) {
		strcpy(r.text, "0123456789012345678901234567890123456789");
	}
	for (uint32_t sender : {0u, NOW}) {
		const size_t size = sender == 0 ? CLI_REPLY_SIZE : CLI_REMOTE_REPLY_SIZE;
		char list[] = "alert list";
		memset(reply, 0x7F, sizeof(reply));
		CHECK(app.handleCustomCommand(sender, list, reply + 3));   // handleCommand() has written the prefix
		CHECK(strlen(reply + 3) == size - 3 - 1);                  // cut at the end of the buffer
		CHECK(reply[size] == 0x7F);
	}
}
