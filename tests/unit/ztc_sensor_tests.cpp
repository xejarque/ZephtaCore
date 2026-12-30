// The sensor role's requests, subscriptions and telemetry lookups, compiled from app/SensorMesh.cpp over a fake node.
#include "test.h"
#include <GPSLocHelper.h>
#include <helpers/ClientACL.h>
#include <helpers/SensorManager.h>
#include <helpers/sensors/LPPDataHelpers.h>
#include <helpers/sensors/TimeSeriesData.h>

#include <cmath>
#include <cstring>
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
			      size_t payload_len);
	bool findTelemValueIf(uint8_t channel, uint8_t type, float &value);

	/* True when the reply grants the subscription. */
	bool subscribe(ClientInfo *c, const std::vector<uint8_t> &deltas, uint8_t declared_len)
	{
		std::vector<uint8_t> payload = {1, 2, 3, 4, 0x58, 0x02, 0, declared_len};   // tag, 600 s
		payload.insert(payload.end(), deltas.begin(), deltas.end());
		CHECK(handleRequest(c, NOW, 0x08, payload.data(), payload.size()) >= 8);
		return reply_data[4] != 0 || reply_data[5] != 0;
	}
	bool subscribe(ClientInfo *c, const std::vector<uint8_t> &deltas)
	{
		return subscribe(c, deltas, (uint8_t)deltas.size());
	}
};

#include "ztc_role_sensor_requests.inc"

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
