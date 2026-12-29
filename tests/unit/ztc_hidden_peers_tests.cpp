// helpers/HiddenPeers.h: hidden-pair deferral of flood forwards (ztc ADR 0046).
#include "test.h"
#include <helpers/HiddenPeers.h>
#include "bbs/BbsSync.h"
#include <mesh/LbtBackoff.h>
#include <cstring>
#include <initializer_list>

namespace {

constexpr uint32_t NOW = 100000;
constexpr uint8_t X = 0x58, R1 = 0x11, R2 = 0x22;

mesh::Packet flood(std::initializer_list<uint8_t> path, uint8_t hash_size = 1)
{
    mesh::Packet p;
    p.header = (PAYLOAD_TYPE_GRP_TXT << PH_TYPE_SHIFT) | ROUTE_TYPE_FLOOD;
    p.payload_len = 20;
    memset(p.payload, 0, p.payload_len);
    memset(p.path, 0xEE, sizeof(p.path));
    p.setPathHashSizeAndCount(hash_size, uint8_t(path.size()));
    int i = 0;
    for (uint8_t id : path) p.path[hash_size * i++] = id;
    return p;
}

mesh::Packet advert(uint8_t id, uint8_t type, std::initializer_list<uint8_t> path, uint8_t route = ROUTE_TYPE_FLOOD)
{
    mesh::Packet p = flood(path);
    p.header = uint8_t((PAYLOAD_TYPE_ADVERT << PH_TYPE_SHIFT) | route);
    p.payload_len = PUB_KEY_SIZE + 4 + SIGNATURE_SIZE + 1;
    memset(p.payload, 0, p.payload_len);
    p.payload[0] = id;
    p.payload[p.payload_len - 1] = type;
    return p;
}

// Hears the packet as often as a pair needs to count, the last time now.
void hear(mesh::HiddenPeers &t, const mesh::Packet &p, uint8_t self, uint32_t now = NOW)
{
    for (uint32_t ago = mesh::HiddenPeers::SIGHTINGS; ago-- > 0;) {
        t.noteReceived(p, self, now - ago * mesh::HiddenPeers::PERIOD_S);
    }
}

void learn(mesh::HiddenPeers &t, uint8_t self, uint8_t peer, uint32_t now = NOW)
{
    hear(t, flood({peer, X}), self, now);
}

void pktHash(uint32_t n, uint8_t *h)
{
    for (int i = 0; i < MAX_HASH_SIZE; i++) h[i] = uint8_t(mesh::forwardSlotMix(n * 977u + i + 1u));
}

// Packets of 200 that self would yield on when it forwards what via sent.
unsigned yields(const mesh::HiddenPeers &t, uint8_t self, uint8_t via = X, uint32_t now = NOW)
{
    unsigned n = 0;
    for (uint32_t b = 0; b < 200; b++) {
        uint8_t h[MAX_HASH_SIZE];
        pktHash(b, h);
        n += t.shouldYield(via, h, self, now);
    }
    return n;
}

}  // namespace

TEST(hidden_peers_pair, "ZTC-HIDDEN-001", "Of a hidden pair that know each other exactly one yields, half the time each") {
    unsigned first = 0, wrong = 0;
    const uint32_t packets = 10000;
    for (uint32_t b = 0; b < packets; b++) {
        const uint8_t a = uint8_t(b % 251), c = uint8_t(a + 1 + b % 254);  // never equal
        if (a == X || c == X) continue;
        mesh::HiddenPeers ta, tc;
        learn(ta, a, c);
        learn(tc, c, a);
        uint8_t h[MAX_HASH_SIZE];
        pktHash(b, h);
        const bool ya = ta.shouldYield(X, h, a, NOW);
        const bool yc = tc.shouldYield(X, h, c, NOW);
        wrong += ya == yc;
        first += yc;
    }
    CHECK(wrong == 0);
    CHECK(first > 4700 && first < 5300);
}

TEST(hidden_peers_direct, "ZTC-HIDDEN-002", "A peer heard directly, by a path or by its own advert, is never yielded to") {
    mesh::HiddenPeers t;
    learn(t, R1, R2);
    CHECK(yields(t, R1) > 50);
    CHECK(yields(t, R1, 0x59) == 0);                                    // only for what X sends
    mesh::HiddenPeers by_path = t, by_advert = t, by_zero_hop = t;
    by_path.noteReceived(flood({0x33, R2}), R1, NOW);
    CHECK(yields(by_path, R1) == 0);
    by_advert.noteReceived(advert(R2, ADV_TYPE_REPEATER, {}), R1, NOW);
    CHECK(yields(by_advert, R1) == 0);
    by_zero_hop.noteReceived(advert(R2, ADV_TYPE_REPEATER, {}, ROUTE_TYPE_DIRECT), R1, NOW);
    CHECK(yields(by_zero_hop, R1) == 0);
    mesh::Packet share = advert(R2, ADV_TYPE_REPEATER, {}, ROUTE_TYPE_TRANSPORT_DIRECT);
    share.transport_codes[0] = share.transport_codes[1] = 0;            // a companion shares R2's contact
    t.noteReceived(share, R1, NOW);
    CHECK(yields(t, R1) > 50);
}

TEST(hidden_peers_path, "ZTC-HIDDEN-003", "The node a flood came from is read from its path, any hash size; one heard from its origin is never yielded on") {
    unsigned yielded = 0;
    for (int peer = 1; peer < 255; peer++) {
        if (peer == R1 || peer == X) continue;
        mesh::HiddenPeers t;
        hear(t, flood({uint8_t(peer), X}, 2), R1);
        const bool y = t.shouldYield(flood({X, R1}), R1, NOW);
        CHECK(t.shouldYield(flood({0x44, X, R1}, 3), R1, NOW) == y);
        CHECK(!t.shouldYield(flood({X, 0x44, R1}), R1, NOW));
        CHECK(!t.shouldYield(flood({R1}), R1, NOW));
        yielded += y;
    }
    CHECK(yielded > 0 && yielded < 252);
}

TEST(hidden_peers_age, "ZTC-HIDDEN-004", "Entries expire, a sighting refreshes them, and a full table drops the one heard longest ago") {
    mesh::HiddenPeers t;
    learn(t, R1, R2);
    const uint32_t last = NOW + mesh::HiddenPeers::EXPIRY_S;
    CHECK(yields(t, R1, X, last) > 50);
    CHECK(yields(t, R1, X, last + 1) == 0);
    learn(t, R1, R2, last);
    CHECK(yields(t, R1, X, last + 1) > 50);

    mesh::HiddenPeers full;
    for (int i = 0; i < mesh::HiddenPeers::ENTRIES; i++) {
        hear(full, flood({R2, uint8_t(0x80 + i)}), R1, NOW + i);
    }
    full.noteReceived(flood({R2, 0x80}), R1, NOW + 100);                // 0x80 refreshed: 0x81 is now the oldest
    const uint32_t then = NOW + 101 + 2 * mesh::HiddenPeers::PERIOD_S;
    hear(full, flood({R2, 0x70}), R1, then);
    CHECK(yields(full, R1, 0x80, then) > 50);
    CHECK(yields(full, R1, 0x81, then) == 0);
    CHECK(yields(full, R1, 0x82, then) > 50);
    CHECK(yields(full, R1, 0x70, then) > 50);
}

TEST(hidden_peers_same_byte, "ZTC-HIDDEN-005", "Two repeaters with the same first hash byte do not yield to each other") {
    mesh::HiddenPeers t;
    learn(t, R1, R1);
    CHECK(yields(t, R1) == 0);
}

TEST(hidden_peers_advert, "ZTC-HIDDEN-006", "A repeater's advert relayed by X tells of a hidden peer; a companion's does not") {
    mesh::HiddenPeers t;
    hear(t, advert(R2, ADV_TYPE_CHAT, {X}), R1);
    CHECK(yields(t, R1) == 0);
    mesh::Packet cut = advert(R2, ADV_TYPE_REPEATER, {X});
    cut.payload_len--;                                                   // no application data
    hear(t, cut, R1);
    CHECK(yields(t, R1) == 0);
    mesh::Packet direct = flood({R2, X});
    direct.header = (PAYLOAD_TYPE_TXT_MSG << PH_TYPE_SHIFT) | ROUTE_TYPE_DIRECT;  // hops still to go, not hops done
    hear(t, direct, R1);
    CHECK(yields(t, R1) == 0);
    hear(t, advert(R2, ADV_TYPE_REPEATER, {X}), R1);
    CHECK(yields(t, R1) > 50);
}

TEST(hidden_peers_burst, "ZTC-HIDDEN-008", "A burst of forged paths teaches no pair; it takes sightings in three different periods, each within the expiry") {
    using HP = mesh::HiddenPeers;
    const uint32_t start = NOW / HP::PERIOD_S * HP::PERIOD_S;
    mesh::HiddenPeers t;
    auto burst = [&](uint32_t now) {
        for (int i = 0; i < HP::ENTRIES; i++) t.noteReceived(flood({uint8_t(0x80 + i), X}), R1, now + i);
    };
    for (uint32_t s = 0; s < HP::PERIOD_S; s += 100) burst(start + s);   // all in one period
    CHECK(yields(t, R1, X, start + HP::PERIOD_S) == 0);
    burst(start + HP::PERIOD_S);
    CHECK(yields(t, R1, X, start + HP::PERIOD_S + 60) == 0);
    burst(start + 2 * HP::PERIOD_S);                                     // dearer, not impossible
    CHECK(yields(t, R1, X, start + 2 * HP::PERIOD_S + 60) > 150);

    mesh::HiddenPeers slow;                                              // expired: counted from one again
    learn(slow, R1, R2);
    const uint32_t late = NOW + HP::EXPIRY_S + 1;
    slow.noteReceived(flood({R2, X}), R1, late);
    CHECK(yields(slow, R1, X, late) == 0);
}

TEST(hidden_peers_sent, "ZTC-HIDDEN-009", "A hidden peer that already sent the packet, as a hop or as the advert's owner, is not yielded to") {
    constexpr uint8_t Z = 0x5A;                                          // brings X the packet; hidden from R1 and R2
    mesh::HiddenPeers t1, t2, chain;
    learn(t1, R1, R2);
    learn(t1, R1, Z);
    learn(t2, R2, R1);
    learn(t2, R2, Z);
    learn(chain, R1, Z);
    unsigned wrong = 0, chain_hop = 0, chain_owner = 0, chain_other = 0, chain_chat = 0;
    for (uint32_t b = 0; b < 200; b++) {
        uint8_t h[MAX_HASH_SIZE];                                        // the host sha256 is a stub: the hash is given
        pktHash(b, h);
        auto yield = [&h](const mesh::HiddenPeers &t, const mesh::Packet &p, uint8_t self) {
            return t.shouldYield(X, h, self, NOW, &p);
        };
        for (uint8_t size : {uint8_t(1), uint8_t(3)}) {
            wrong += yield(t1, flood({Z, X, R1}, size), R1) == yield(t2, flood({Z, X, R2}, size), R2);
            chain_hop += yield(chain, flood({Z, 0x44, X, R1}, size), R1);
        }
        wrong += yield(t1, advert(Z, ADV_TYPE_REPEATER, {X, R1}), R1) == yield(t2, advert(Z, ADV_TYPE_REPEATER, {X, R2}), R2);
        chain_owner += yield(chain, advert(Z, ADV_TYPE_REPEATER, {X, R1}), R1);
        chain_other += yield(chain, flood({0x44, X, R1}), R1);
        chain_chat += yield(chain, advert(Z, ADV_TYPE_CHAT, {X, R1}), R1);  // same byte, not the repeater
    }
    // The packet overload passes the packet on: whatever the hash, some peer id ranks above R1.
    unsigned plain = 0, sent = 0;
    for (int peer = 1; peer < 255; peer++) {
        if (peer == R1 || peer == X || peer == 0x44) continue;
        mesh::HiddenPeers t;
        learn(t, R1, uint8_t(peer));
        plain += t.shouldYield(flood({0x44, X, R1}), R1, NOW);
        sent += t.shouldYield(flood({uint8_t(peer), X, R1}), R1, NOW);
    }
    CHECK(plain > 0);
    CHECK(sent == 0);
    CHECK(wrong == 0);                                                   // exactly one of the pair yields
    CHECK(chain_hop == 0);
    CHECK(chain_owner == 0);
    CHECK(chain_other > 50);
    CHECK(chain_chat > 50);
}

TEST(hidden_peers_delay, "ZTC-HIDDEN-007", "With equal windows the one that yields starts after the other's copy whatever slots they draw") {
    const struct { uint32_t airtime, slot; } presets[] = {{508, 12}, {1164, 20}, {1133, 36}};  // SF7/62.5, SF8/62.5 CR 4/8, SF11/250
    for (auto p : presets) {
        for (uint32_t w : {uint32_t(LBT_BACKOFF_SLOTS), uint32_t(LBT_BACKOFF_SLOTS_MAX)}) {
            const uint32_t other_end = w * p.slot + p.airtime;           // latest slot
            const uint32_t start = p.slot + mesh::HiddenPeers::yieldDelayMs(p.airtime, w, p.slot);  // earliest slot
            CHECK(start == other_end + 3 * p.slot);
        }
    }
}

TEST(hidden_peers_route, "ZTC-HIDDEN-010", "The BBS sync answer to a relayed Discover starts after a forward that yields to the answering node has ended") {
    constexpr uint8_t S = R2;                                            // answers, hidden from R1; X relayed the Discover to both
    mesh::HiddenPeers t;
    learn(t, R1, S);
    const struct { uint32_t airtime, slot; } presets[] = {{300, 12}, {673, 20}};  // SF7/62.5 CR 4/6, SF8/62.5 CR 4/8
    unsigned yielded = 0, overlaps = 0;
    for (auto p : presets) {
        for (uint32_t w : {uint32_t(LBT_BACKOFF_SLOTS), uint32_t(LBT_BACKOFF_SLOTS_MAX)}) {
            const uint32_t route = bbs::sync::routeDelayMs(p.slot, w, p.airtime, 1);
            for (uint32_t b = 0; b < 200; b++) {
                uint8_t h[MAX_HASH_SIZE];
                pktHash(b, h);
                const bool y = t.shouldYield(X, h, R1, NOW);
                const uint32_t start = mesh::lbtBackoffDelayMs(w * p.slot, p.slot, b) +
                                       (y ? mesh::HiddenPeers::yieldDelayMs(p.airtime, w, p.slot) : 0);
                yielded += y;
                overlaps += start + p.airtime > route;
            }
            // Heard from the asker itself: its forwarders never yield, so there is nothing more to wait for.
            CHECK(bbs::sync::routeDelayMs(p.slot, w, p.airtime, 0) == w * p.slot + p.airtime);
        }
    }
    CHECK(yielded > 0);
    CHECK(overlaps == 0);
}

TEST(hidden_peers_full, "ZTC-HIDDEN-011", "With more live pairs than entries the pairs in use stay; one heard for the first time takes the place of the least heard") {
    using HP = mesh::HiddenPeers;
    mesh::HiddenPeers t;
    auto used = [&t](int first, int n, uint32_t now) {
        int count = 0;
        for (int i = first; i < first + n; i++) count += yields(t, R1, uint8_t(i), now) > 0;
        return count;
    };
    for (int i = 0; i < HP::ENTRIES; i++) hear(t, flood({R2, uint8_t(0x80 + i)}), R1, NOW + i);
    CHECK(used(0x80, HP::ENTRIES, NOW + 100) == HP::ENTRIES);
    for (int i = 0; i < 2 * HP::ENTRIES; i++) t.noteReceived(flood({R2, uint8_t(0xA0 + i)}), R1, NOW + 100 + i);
    CHECK(used(0x80, HP::ENTRIES, NOW + 200) == HP::ENTRIES - 1);
    // Not heard for longer than the expiry, they give way.
    const uint32_t late = NOW + 200 + HP::EXPIRY_S + 2 * HP::PERIOD_S;
    for (int k = 2; k >= 0; k--) {
        for (int i = 0; i < HP::ENTRIES; i++) t.noteReceived(flood({R2, uint8_t(0xA0 + i)}), R1, late - k * HP::PERIOD_S);
    }
    CHECK(used(0xA0, HP::ENTRIES, late) == HP::ENTRIES);

    mesh::HiddenPeers busy;                                              // 40 live pairs, a copy every 30 s for three days
    uint32_t now = NOW;
    unsigned in_use = 0;
    for (uint32_t k = 0; k < 3 * 24 * 120; k++) {
        now += 30;
        busy.noteReceived(flood({R2, uint8_t(0x80 + mesh::forwardSlotMix(k + 1) % 40)}), R1, now);
    }
    for (int i = 0; i < 40; i++) in_use += yields(busy, R1, uint8_t(0x80 + i), now) > 0;
    CHECK(in_use >= HP::ENTRIES - 2);
}
