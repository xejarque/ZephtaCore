// The second BLE client (ztc ADR 0056): which link becomes the app's (helpers/BleClientRole.h) and what
// CompanionSerial keeps apart for the private client (app/CompanionSerial.h).
#include "test.h"

#include <app/CompanionSerial.h>
#include <helpers/BleClientRole.h>
#include <helpers/MultiSerialInterface.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <deque>
#include <vector>

namespace {
using Frame = std::vector<uint8_t>;

struct Client : BaseSerialInterface {
    bool connected = true, full = false;
    std::vector<Frame> got;
    std::deque<Frame> commands;

    void enable() override {}
    void disable() override {}
    bool isEnabled() const override { return true; }
    bool isConnected() const override { return connected; }
    bool isWriteBusy() const override { return full; }
    size_t writeFrame(const uint8_t src[], size_t len) override {
        if (full) return 0;
        got.emplace_back(src, src + len);
        return len;
    }
    size_t checkRecvFrame(uint8_t dest[]) override {
        if (commands.empty()) return 0;
        const Frame f = commands.front();
        commands.pop_front();
        std::memcpy(dest, f.data(), f.size());
        return f.size();
    }
    size_t times(const Frame& f) const { return size_t(std::count(got.begin(), got.end(), f)); }
};

struct Companion {
    Client app, usb, second;
    MultiSerialInterface multi;
    CompanionSerial serial{multi};
    uint8_t buf[MAX_FRAME_SIZE] = {};

    Companion() {
        multi.addInterface(InterfaceType::Bluetooth, &app);
        multi.addInterface(InterfaceType::USB, &usb);
        multi.addInterface(InterfaceType::Bluetooth, &second);
        serial.setPrivate(&second);
        serial.enable();
    }
    size_t write(const Frame& f) { return serial.writeFrame(f.data(), f.size()); }
    bool command(Client& c) {
        c.commands.push_back({0x0A});
        return serial.checkRecvFrame(buf) == 1;
    }
};

const Frame REPLY = {0x10, 'a'};
const Frame PUSH = {0x83, 7};

bool is(BleNusPick p, BleNusRole role, bool remember) { return p.role == role && p.remember == remember; }
}  // namespace

TEST(ble_role_without_primary, "ZTC-BLE-001",
     "With no primary saved the first NUS client takes the app link and is remembered if its address is its identity; the next one is the second") {
    CHECK(is(bleNusPick(false, false, true, true, true), BleNusRole::APP, true));
    CHECK(is(bleNusPick(false, false, true, true, false), BleNusRole::APP, false));
    CHECK(is(bleNusPick(false, false, false, true, true), BleNusRole::SECOND, false));
    CHECK(is(bleNusPick(false, false, false, false, true), BleNusRole::REFUSED, false));
}

TEST(ble_role_with_primary, "ZTC-BLE-002",
     "With a primary saved only that client takes the app link, even when it connects last; any other is the second, or refused while there is one") {
    CHECK(is(bleNusPick(true, false, true, true, true), BleNusRole::SECOND, false));
    CHECK(is(bleNusPick(true, false, true, false, true), BleNusRole::REFUSED, false));
    CHECK(is(bleNusPick(true, true, true, false, true), BleNusRole::APP, false));
    CHECK(is(bleNusPick(true, true, false, true, true), BleNusRole::SECOND, false));
}

TEST(ble_second_replies_stay_apart, "ZTC-BLE-003",
     "The second client's reply reaches it alone, another client's reply is not copied to it, and pushes reach both") {
    Companion c;
    CHECK(c.command(c.second));
    CHECK(c.write(REPLY) == REPLY.size());
    CHECK(c.second.times(REPLY) == 1);
    CHECK(c.app.got.empty());
    CHECK(c.usb.got.empty());
    c.second.got.clear();
    CHECK(c.command(c.app));
    CHECK(c.write(REPLY) == REPLY.size());
    CHECK(c.app.times(REPLY) == 1);
    CHECK(c.usb.times(REPLY) == 1);
    CHECK(c.second.got.empty());
    c.write(PUSH);
    CHECK(c.app.times(PUSH) == 1);
    CHECK(c.second.times(PUSH) == 1);
}

TEST(ble_second_gone_leaks_nothing, "ZTC-BLE-004",
     "Once the second client is gone its replies reach nobody and hold nothing up, and its dropped held reply is not reported as the app's") {
    Companion c;
    CHECK(c.command(c.second));
    c.second.full = true;
    CHECK(c.write(REPLY) == REPLY.size());
    CHECK(c.serial.holding());
    c.serial.dropShared();                 // the app left: the second client's reply stays
    CHECK(c.serial.holding());
    c.second.connected = false;
    CHECK(!c.serial.retry());              // dropped, but the app's sync state is not concerned
    CHECK(!c.serial.holding());
    CHECK(c.write(REPLY) == REPLY.size());
    CHECK(!c.serial.holding());
    CHECK(c.app.got.empty());
    CHECK(c.usb.got.empty());
}

TEST(ble_second_is_not_shared, "ZTC-BLE-005",
     "With only the second client connected no shared client is, and the app's held reply still drops") {
    Companion c;
    CHECK(c.serial.sharedConnected());
    CHECK(c.command(c.app));
    c.app.full = true;
    CHECK(c.write(REPLY) == REPLY.size());
    c.serial.dropShared();
    CHECK(!c.serial.holding());
    c.app.connected = false;
    c.usb.connected = false;
    CHECK(!c.serial.sharedConnected());
    CHECK(c.serial.isConnected());
}
