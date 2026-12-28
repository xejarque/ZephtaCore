// mesh/ForwardSlot.h: the neighbour-aware slot of a flood forward (ztc ADR 0045).
#include "test.h"
#include "dispatcher_fixture.h"
#include <mesh/ForwardSlot.h>
#include <mesh/Mesh.h>
#include <algorithm>
#include <cstring>
#include <vector>

namespace {

struct Key {
    uint8_t b[PUB_KEY_SIZE];
};

Key key(uint32_t n)
{
    Key k;
    for (int i = 0; i < PUB_KEY_SIZE; i++) k.b[i] = uint8_t(mesh::forwardSlotMix(n * 131u + i) >> 8);
    return k;
}

void pktHash(uint32_t n, uint8_t *h)
{
    for (int i = 0; i < MAX_HASH_SIZE; i++) h[i] = uint8_t(mesh::forwardSlotMix(n * 977u + i + 1u));
}

uint32_t slotOf(const Key &self, const std::vector<const Key *> &view, const uint8_t *h, uint32_t w)
{
    std::vector<const uint8_t *> v;
    for (auto *k : view) v.push_back(k->b);
    return mesh::forwardSlotIndex(self.b, v.data(), int(v.size()), h, w);
}

struct Rng : mesh::RNG {
    void random(uint8_t *dest, size_t len) override { memset(dest, 0x42, len); }
};
struct Rtc : mesh::RTCClock {
    uint32_t now = 1700000000;
    uint32_t getCurrentTime() override { return now; }
    void setCurrentTime(uint32_t t) override { now = t; }
};
struct Tables : mesh::MeshTables {
    bool wasSeen(const mesh::Packet *) override { return false; }
    void markSeen(const mesh::Packet *) override {}
    void clear(const mesh::Packet *) override {}
};
struct ViewMesh : mesh::Mesh {
    std::vector<const uint8_t *> view;
    ViewMesh(mesh::Radio &r, mesh::MillisecondClock &ms, mesh::RNG &rng, mesh::RTCClock &rtc,
             mesh::PacketManager &mgr, mesh::MeshTables &t) : mesh::Mesh(r, ms, rng, rtc, mgr, t) {}
    int forwardSlotView(const uint8_t **keys, int max) override {
        int n = std::min(int(view.size()), max);
        for (int i = 0; i < n; i++) keys[i] = view[i];
        return n;
    }
    using mesh::Mesh::computeForwardDelay;
    using mesh::Mesh::getCADFailRetryDelay;
    using mesh::Mesh::lbtWindowSlots;
};
struct Fixture {
    test_support::Clock clock;
    test_support::Radio radio;
    StaticPoolPacketManager pool;
    Rng rng;
    Rtc rtc;
    Tables tables;
    ViewMesh mesh{radio, clock, rng, rtc, pool, tables};
};

struct Neighbour {
    struct { uint8_t pub_key[PUB_KEY_SIZE]; } id;
    uint32_t heard_timestamp;
    int8_t snr;
};

}  // namespace

TEST(forward_slot_pair, "ZTC-FWDSLOT-001", "Two forwarders with the same view never draw the same slot") {
    const Key a = key(1), b = key(2), c = key(3);
    const uint32_t windows[] = {10, 16, 64};
    for (uint32_t w : windows) {
        unsigned ties = 0, ties_shared = 0;
        for (uint32_t p = 0; p < 10000; p++) {
            uint8_t h[MAX_HASH_SIZE];
            pktHash(p, h);
            ties += slotOf(a, {&b}, h, w) == slotOf(b, {&a}, h, w);
            ties_shared += slotOf(a, {&b, &c}, h, w) == slotOf(b, {&c, &a}, h, w);  // a third known by both
        }
        CHECK(ties == 0 && ties_shared == 0);
    }
}

TEST(forward_slot_shape, "ZTC-FWDSLOT-002", "The slot is in [0, W), deterministic and independent of the order of the view") {
    std::vector<Key> keys;
    for (uint32_t i = 0; i < 70; i++) keys.push_back(key(100 + i));
    const uint32_t windows[] = {10, 16, 64};
    for (uint32_t w : windows) {
        for (uint32_t p = 0; p < 500; p++) {
            uint8_t h[MAX_HASH_SIZE];
            pktHash(p, h);
            std::vector<const Key *> view;
            for (uint32_t i = 1; i < w; i++) view.push_back(&keys[(p + i) % keys.size()]);
            const uint32_t s = slotOf(keys[0], view, h, w);
            CHECK(s < w);
            CHECK(slotOf(keys[0], view, h, w) == s);
            std::reverse(view.begin(), view.end());
            CHECK(slotOf(keys[0], view, h, w) == s);
        }
    }
    uint8_t h[MAX_HASH_SIZE];
    pktHash(7, h);
    CHECK(slotOf(keys[0], {}, h, 0) == 0);                    // window clamped to 1
    CHECK(slotOf(keys[0], {}, h, 1000) < LBT_BACKOFF_SLOTS_MAX);
}

TEST(forward_slot_uniform, "ZTC-FWDSLOT-003", "With no view the slot spreads evenly over the W values") {
    const Key a = key(9);
    const uint32_t w = 16, draws = 16000;
    std::vector<unsigned> count(w, 0);
    for (uint32_t p = 0; p < draws; p++) {
        uint8_t h[MAX_HASH_SIZE];
        pktHash(p, h);
        count[slotOf(a, {}, h, w)]++;
    }
    for (unsigned c : count) CHECK(c > 880 && c < 1120);       // 1000 expected, about 4 sigma
}

TEST(forward_slot_partial, "ZTC-FWDSLOT-004", "Forwarders that do not know each other both ways tie no more than 1 in W") {
    const Key a = key(21), b = key(22), c = key(23);
    const uint32_t w = 10, packets = 20000;
    unsigned ab = 0, bc = 0, ac = 0;
    for (uint32_t p = 0; p < packets; p++) {
        uint8_t h[MAX_HASH_SIZE];
        pktHash(p, h);
        const uint32_t sa = slotOf(a, {&b}, h, w);        // a knows b
        const uint32_t sb = slotOf(b, {}, h, w);          // b knows nobody
        const uint32_t sc = slotOf(c, {&a, &b}, h, w);    // c knows both, neither knows c
        ab += sa == sb;
        bc += sb == sc;
        ac += sa == sc;
    }
    const unsigned bound = packets / w + packets / (w * 10);   // 1/W plus 10 %
    CHECK(ab <= bound && bc <= bound && ac <= bound);
}

TEST(forward_slot_mismatch, "ZTC-FWDSLOT-007", "Forwarders that know each other but no common third node tie under 2 % at W = 16, with any view size") {
    const uint32_t w = 16, packets = 20000;
    for (int others : {1, 4, 14}) {
        unsigned ties = 0;
        for (uint32_t p = 0; p < packets; p++) {
            const uint32_t net = p % 200;                          // 200 pairs of forwarders
            std::vector<Key> keys;
            for (int i = 0; i < 2 + 2 * others; i++) keys.push_back(key(1000 + net * 40 + i));
            std::vector<const Key *> va{&keys[1]}, vb{&keys[0]};
            for (int i = 0; i < others; i++) {
                va.push_back(&keys[2 + i]);
                vb.push_back(&keys[2 + others + i]);
            }
            uint8_t h[MAX_HASH_SIZE];
            pktHash(p, h);
            ties += slotOf(keys[0], va, h, w) == slotOf(keys[1], vb, h, w);
        }
        CHECK(ties * 50 < packets);
    }
}

TEST(forward_slot_mesh, "ZTC-FWDSLOT-005", "A flood forward with a view takes its slot; a direct, a retry or an empty view keep the random draw") {
    Fixture f;
    const Key self = key(31), other = key(32);
    memcpy(f.mesh.self_id.pub_key, self.b, PUB_KEY_SIZE);
    auto *p = f.pool.allocNew();
    p->header = (PAYLOAD_TYPE_GRP_TXT << 2) | ROUTE_TYPE_FLOOD;
    p->payload_len = 12;
    for (int i = 0; i < 12; i++) p->payload[i] = uint8_t(i * 3);
    p->setPathHashSizeAndCount(1, 0);
    const uint32_t random_draw = f.mesh.getCADFailRetryDelay();
    CHECK(f.mesh.computeForwardDelay(p) == random_draw);             // no view
    f.mesh.view.push_back(other.b);
    uint8_t h[MAX_HASH_SIZE];
    p->calculatePacketHash(h);
    const uint32_t w = f.mesh.lbtWindowSlots();
    const uint32_t slot_ms = LBT_BACKOFF_SLOT_FALLBACK_MS;           // the fixture radio reports no slot
    CHECK(f.mesh.computeForwardDelay(p) == slot_ms * (1 + slotOf(self, {&other}, h, w)));
    p->setPathHashSizeAndCount(1, 3);                                // the path is not in the hash
    CHECK(f.mesh.computeForwardDelay(p) == slot_ms * (1 + slotOf(self, {&other}, h, w)));
    CHECK(f.mesh.computeForwardDelay() == random_draw);              // no packet: bot replies, retries
    p->header = (PAYLOAD_TYPE_GRP_TXT << 2) | ROUTE_TYPE_DIRECT;
    CHECK(f.mesh.computeForwardDelay(p) == random_draw);
    f.pool.free(p);
}

TEST(forward_slot_view, "ZTC-FWDSLOT-006", "The view skips unheard entries and this node, and keeps the best SNR when more are known") {
    Neighbour table[6] = {};
    const Key self = key(40);
    for (int i = 0; i < 6; i++) {
        const Key k = key(41 + i);
        memcpy(table[i].id.pub_key, k.b, PUB_KEY_SIZE);
        table[i].heard_timestamp = 1000 + i;
        table[i].snr = int8_t(i * 4);
    }
    table[1].heard_timestamp = 0;                                    // free slot
    memcpy(table[2].id.pub_key, self.b, PUB_KEY_SIZE);               // this node
    const uint8_t *keys[LBT_BACKOFF_SLOTS_MAX];
    CHECK(mesh::forwardSlotNeighbours(table, 6, self.b, keys, 9) == 4);
    CHECK(mesh::forwardSlotNeighbours(table, 6, self.b, keys, 0) == 0);
    CHECK(mesh::forwardSlotNeighbours(table, 6, self.b, keys, 2) == 2);
    const bool best = (keys[0] == table[4].id.pub_key && keys[1] == table[5].id.pub_key) ||
                      (keys[0] == table[5].id.pub_key && keys[1] == table[4].id.pub_key);
    CHECK(best);
}
