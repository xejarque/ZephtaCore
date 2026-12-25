// The virtual room (app/RepeaterRoom.cpp), compiled from its source over a fake repeater.
#include "test.h"
#include "dispatcher_fixture.h"
#include <helpers/ClientACL.h>
#include <helpers/NodePrefs.h>
#include <helpers/RateLimiter.h>
#include <helpers/ReplyEchoGuard.h>
#include <helpers/TxtDataHelpers.h>
#include <helpers/UTF8Helpers.h>
#include <helpers/VirtualRoom.h>
#include <helpers/ZCommand.h>
#include <helpers/cli_reply.h>
#include <mesh/Maintenance.h>
#include <mesh/Mesh.h>
#include <mesh/Utils.h>
#include <zephyr/logging/log.h>
#include <cstring>
#include <string>
#include <vector>

namespace mesh {
/* The host build has no SHA-256 or AES: any hash that depends on every byte will do. */
struct RoleUtils : Utils {
	static void sha256(uint8_t *hash, size_t hash_len, const uint8_t *a, int a_len, const uint8_t *b, int b_len)
	{
		uint32_t h = 2166136261u;
		for (int i = 0; i < a_len + b_len; i++) {
			h = (h ^ (i < a_len ? a[i] : b[i - a_len])) * 16777619u;
		}
		CHECK(hash_len == sizeof(h));
		memcpy(hash, &h, hash_len);
	}
	static bool constantTimeEqual(const void *a, const void *b, size_t len) { return memcmp(a, b, len) == 0; }
};
}  // namespace mesh

namespace {

constexpr size_t CLI_REMOTE_REPLY_SIZE = cli_reply::REMOTE_REPLY_SIZE;
constexpr int MAX_UNSYNCED_POSTS = 32;
constexpr size_t MAX_POST_TEXT_LEN = 160 - 9;
constexpr uint32_t RTC_START = 1700000000;

struct Rng : mesh::RNG {
	uint8_t seq = 1;
	void random(uint8_t *dest, size_t len) override
	{
		for (size_t i = 0; i < len; i++) {
			dest[i] = seq++;
		}
	}
};

struct Rtc : mesh::RTCClock {
	uint32_t now = RTC_START;
	uint32_t getCurrentTime() override { return now; }
	void setCurrentTime(uint32_t t) override { now = t; }
};

struct Tables : mesh::MeshTables {
	bool wasSeen(const mesh::Packet *) override { return false; }
	void markSeen(const mesh::Packet *) override {}
	void clear(const mesh::Packet *) override {}
};

/* Keeps in RAM what the real one keeps in its file. */
struct FileAcl : ClientACL {
	std::vector<ClientInfo> stored;
	void save(FILESYSTEM *, bool (*filter)(ClientInfo *) = nullptr)
	{
		stored.clear();
		for (int i = 0; i < getNumClients(); i++) {
			ClientInfo *c = getClientByIdx(i);
			if (c->permissions != 0 && !c->shared_login && (!filter || filter(c))) {
				stored.push_back(*c);
			}
		}
	}
	void load(FILESYSTEM *, const mesh::LocalIdentity &)
	{
		static_cast<ClientACL &>(*this) = ClientACL();
		for (const ClientInfo &c : stored) {
			putClient(c.id, c.permissions);
		}
	}
	bool storedHas(const mesh::Identity &id) const
	{
		for (const ClientInfo &c : stored) {
			if (id.matches(c.id)) {
				return true;
			}
		}
		return false;
	}
};

struct Store {
	mesh::LocalIdentity room_id;
	FILESYSTEM *getFS() { return nullptr; }
	bool loadRoomIdentity(mesh::LocalIdentity &id) { id = room_id; return true; }
};

struct Cli {
	size_t replyCap(uint32_t) const { return CLI_REMOTE_REPLY_SIZE; }
};

struct BbsEngine {
	void revokeRoomAuth() {}
};

struct Sent {
	uint8_t type;
	mesh::Identity dest;
	std::string data;
};

/* Records the plaintext in place of encrypting it. */
struct RoleMesh : mesh::Mesh {
	std::vector<Sent> sent;
	NodePrefs _prefs = {};
	Store store;
	Store *_store = &store;
	Cli _cli;
	uint8_t reply_data[MAX_PACKET_PAYLOAD];
	uint32_t _replay_floor = 0;
	int default_scope = 0;

	RoleMesh(mesh::Radio &r, mesh::MillisecondClock &ms, mesh::RNG &rng, mesh::RTCClock &rtc,
		 mesh::PacketManager &mgr, mesh::MeshTables &t)
		: mesh::Mesh(r, ms, rng, rtc, mgr, t) {}

	mesh::Packet *createDatagram(uint8_t type, const mesh::Identity &dest, const uint8_t *, const uint8_t *data,
				     size_t len)
	{
		sent.push_back({type, dest, std::string((const char *)data, len)});
		mesh::Packet *pkt = obtainNewPacket();
		CHECK(pkt != nullptr);
		pkt->header = type << PH_TYPE_SHIFT;
		pkt->payload[0] = dest.pub_key[0];
		pkt->payload_len = 1;
		return pkt;
	}
	mesh::Packet *createDatagramFrom(const mesh::LocalIdentity &, uint8_t type, const mesh::Identity &dest,
					 const uint8_t *secret, const uint8_t *data, size_t len)
	{
		return createDatagram(type, dest, secret, data, len);
	}
	mesh::Packet *createPathReturnFrom(const mesh::LocalIdentity &, const mesh::Identity &dest,
					   const uint8_t *secret, const uint8_t *, uint8_t, uint8_t type,
					   const uint8_t *data, size_t len)
	{
		return createDatagram(type, dest, secret, data, len);
	}
	void sendFloodScoped(int, mesh::Packet *pkt, uint32_t delay, uint8_t hash_size) { sendFlood(pkt, delay, hash_size); }
	void sendFloodReply(mesh::Packet *pkt, uint32_t delay, uint8_t hash_size) { sendFlood(pkt, delay, hash_size); }
};

struct RoomPostInfo {
	mesh::Identity author;
	uint32_t post_timestamp = 0;
	char text[MAX_POST_TEXT_LEN + 1] = {};
};

struct RepeaterMesh : RoleMesh {
	using RoleMesh::RoleMesh;

	BbsEngine _bbs_engine;

	mesh::LocalIdentity _room_id;
	bool _room_id_loaded = false;
	FileAcl _room_acl;
	RoomPostInfo _room_posts[MAX_UNSYNCED_POSTS];
	int _room_next_post_idx = 0;
	int _room_next_client_idx = 0;
	uint32_t _room_next_push = 0;
	uint32_t _room_dirty_acl_expiry = 0;
	uint32_t _room_next_local_advert = 0;
	uint32_t _room_next_flood_advert = 0;
	uint16_t _room_num_posted = 0;
	uint16_t _room_num_post_pushes = 0;
	RateLimiter _room_login_fail_limiter{4, 180};
	int room_adverts = 0;

	bool savePrefs() { return true; }
	bool roomEnsureIdentity() { return true; }
	void roomSendSelfAdvert(int, bool) { room_adverts++; }

	void roomLoadAcl();
	void roomSaveAcl();
	void roomDropMembers();
	void roomOnAccessChanged();
	void roomAddPost(const mesh::Identity &author, const char *postData);
	void roomPushPostToClient(ClientInfo *client, RoomPostInfo &post);
	bool roomProcessAck(const uint8_t *data);
	void onSecondaryAnonDataRecv(mesh::Packet *packet, const uint8_t *secret, const mesh::Identity &sender,
				     uint8_t *data, size_t len) override;
	void roomLoop();
	uint32_t roomMsUntilNextMaintenance();
	bool roomHandleCommand(uint32_t sender_timestamp, const char *command, char *reply);
};

#define Utils RoleUtils
#include "ztc_role_room.inc"
#undef Utils

mesh::LocalIdentity key(uint8_t n)
{
	uint8_t seed[SEED_SIZE] = {n};
	mesh::LocalIdentity id;
	id.fromSeed(seed);
	return id;
}

template <typename Node> struct Fixture {
	test_support::Clock clock;
	test_support::Radio radio;
	StaticPoolPacketManager pool;
	Rng rng;
	Rtc rtc;
	Tables tables;
	Node mesh{radio, clock, rng, rtc, pool, tables};

	Fixture() { mesh.self_id = key(1); }
	~Fixture() { drop(); }

	int queued() { return pool.getOutboundTotal(); }
	void drop()
	{
		while (pool.getOutboundTotal() > 0) {
			pool.free(pool.removeOutboundByIdx(0));
		}
	}
	void advance(uint32_t ms)
	{
		clock.now += ms;
		rtc.now += ms / 1000;
	}
};

struct Room : Fixture<RepeaterMesh> {
	Room()
	{
		mesh.store.room_id = mesh._room_id = key(2);
		mesh._room_id_loaded = true;
		mesh._prefs.vroom.enabled = 1;
	}
	ClientInfo *member(uint8_t n, uint8_t perms)
	{
		ClientInfo *c = mesh._room_acl.putClient(key(n), perms);
		CHECK(c != nullptr);
		c->last_activity = rtc.now;
		return c;
	}
};

}  // namespace

TEST(ztc_room_timers, "ZTC-ROOM-001", "Room deadlines hold after 49.7 days of uptime and across the clock wrap") {
	for (uint32_t start : {5000u, 0xFFFFFF00u}) {
		Room f;
		f.clock.now = start;
		ClientInfo *c = f.member(10, PERM_ACL_READ_WRITE);
		f.mesh.roomAddPost(key(11), "one");
		f.mesh.roomAddPost(key(11), "two");
		f.mesh._room_next_flood_advert = f.mesh.futureMillis(30000);
		f.mesh._room_dirty_acl_expiry = f.mesh.futureMillis(30000);
		f.mesh.roomLoop();
		CHECK(f.queued() == 0);   // PUSH_NOTIFY_DELAY_MILLIS

		f.advance(3000);
		CHECK(f.mesh.roomMsUntilNextMaintenance() == 0);
		f.mesh.roomLoop();
		CHECK(f.queued() == 1 && c->extra.room.pending_ack != 0);
		CHECK(f.mesh.roomMsUntilNextMaintenance() == 12000);   // the flood push's ACK timeout

		f.advance(2000);
		f.mesh.roomLoop();
		CHECK(c->extra.room.pending_ack != 0 && c->extra.room.push_failures == 0);
		CHECK(f.queued() == 1);
		CHECK(f.mesh.room_adverts == 0 && f.mesh._room_dirty_acl_expiry != 0);

		const uint32_t ack = c->extra.room.pending_ack;
		CHECK(f.mesh.roomProcessAck((const uint8_t *)&ack));
		f.advance(200);
		f.mesh.roomLoop();
		CHECK(f.queued() == 2 && c->extra.room.push_failures == 0);
		f.advance(12001);
		f.mesh.roomLoop();
		CHECK(c->extra.room.push_failures == 1);

		f.advance(20000);
		f.mesh.roomLoop();
		CHECK(f.mesh.room_adverts == 1 && f.mesh._room_next_flood_advert == 0);
		CHECK(f.mesh._room_dirty_acl_expiry == 0);
	}
}
