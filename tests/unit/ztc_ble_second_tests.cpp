// The second BLE client (ztc ADR 0056): which link becomes the app's (helpers/BleClientRole.h) and what
// CompanionSerial keeps apart for the private client (app/CompanionSerial.h, app/PrivateClientSerial.h).
#include "test.h"

#include <app/CompanionSerial.h>
#include <app/PrivateClientSerial.h>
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
    PrivateClientSerial second_serial{second};
    MultiSerialInterface multi;
    CompanionSerial serial{multi};
    uint8_t buf[MAX_FRAME_SIZE] = {};

    Companion() {
        multi.addInterface(InterfaceType::Bluetooth, &app);
        multi.addInterface(InterfaceType::USB, &usb);
        multi.addInterface(InterfaceType::Bluetooth, &second_serial);
        serial.setPrivate(&second_serial);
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

}  // namespace

TEST(ble_role_without_primary, "ZTC-BLE-001",
     "With no primary saved the first NUS client takes the app link; the next one is the second") {
    CHECK(bleNusPick(false, false, true, true) == BleNusRole::APP);
    CHECK(bleNusPick(false, false, false, true) == BleNusRole::SECOND);
    CHECK(bleNusPick(false, false, false, false) == BleNusRole::REFUSED);
}

TEST(ble_role_with_primary, "ZTC-BLE-002",
     "With a primary saved only that client takes the app link, even when it connects last; any other is the second, or refused while there is one") {
    CHECK(bleNusPick(true, false, true, true) == BleNusRole::SECOND);
    CHECK(bleNusPick(true, false, true, false) == BleNusRole::REFUSED);
    CHECK(bleNusPick(true, true, true, false) == BleNusRole::APP);
    CHECK(bleNusPick(true, true, false, true) == BleNusRole::SECOND);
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
    CHECK(c.second_serial.holding());
    c.serial.drop();                       // the app left: the second client's reply stays
    CHECK(c.second_serial.holding());
    c.second.connected = false;
    CHECK(!c.serial.retry());              // the app's sync state is not concerned
    CHECK(c.second_serial.retry());        // dropped unsent: its sync is not acknowledged
    CHECK(!c.second_serial.holding());
    CHECK(!c.second_serial.retry());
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
    c.serial.drop();
    CHECK(!c.serial.holding());
    c.app.connected = false;
    c.usb.connected = false;
    CHECK(!c.serial.sharedConnected());
    CHECK(c.serial.isConnected());
}

TEST(ble_second_held_reply_is_its_own, "ZTC-BLE-006",
     "While the second client cannot take its reply, pushes still reach the app, the app's commands are read and answered, and the second client's next command waits its turn") {
    Companion c;
    CHECK(c.command(c.second));
    c.second.full = true;
    CHECK(c.write(REPLY) == REPLY.size());  // held for it
    c.write(PUSH);
    CHECK(c.app.times(PUSH) == 1);
    c.second.commands.push_back({0x1F});
    CHECK(c.command(c.app));
    CHECK(c.buf[0] == 0x0A);
    CHECK(c.write(REPLY) == REPLY.size());
    CHECK(c.app.times(REPLY) == 1);
    CHECK(c.serial.checkRecvFrame(c.buf) == 0);
    c.second.full = false;
    c.second_serial.retry();
    CHECK(c.second.times(REPLY) == 1);
    CHECK(c.serial.checkRecvFrame(c.buf) == 1);
    CHECK(c.buf[0] == 0x1F);
}

TEST(ble_second_new_session_gets_no_old_reply, "ZTC-BLE-007",
     "A second client that left and came back before the main thread saw it does not get the reply held for its old session") {
    Companion c;
    CHECK(c.command(c.second));
    c.second.full = true;
    CHECK(c.write(REPLY) == REPLY.size());
    CHECK(c.second_serial.holding());
    c.second.full = false;                 // a new link, with an empty queue
    c.second_serial.sessionEnded();
    c.second_serial.retry();
    CHECK(!c.second_serial.holding());
    CHECK(c.second.got.empty());
    CHECK(c.command(c.second));
    CHECK(c.write(PUSH) == PUSH.size());
}

TEST(ble_second_sign_buffer, "ZTC-BLE-008",
     "The sign buffer serves who started it: the other client's data, finish and session end do not touch it, and only the app takes it over") {
    CHECK(signMayStart(false, false, true));
    CHECK(signMayStart(false, true, false));
    CHECK(signMayStart(true, true, true));     // each restarts its own
    CHECK(signMayStart(true, false, false));
    CHECK(signMayStart(true, true, false));    // the app takes over the second client's
    CHECK(!signMayStart(true, false, true));
    CHECK(signIsFor(true, true, true));
    CHECK(signIsFor(true, false, false));
    CHECK(!signIsFor(true, true, false));
    CHECK(!signIsFor(true, false, true));
    CHECK(!signIsFor(false, false, false));
}

TEST(ble_primary_saved_once_known, "ZTC-BLE-009",
     "The app link's client is saved as the primary once, with the first command that finds its identity address; not when one is saved already, nor after the primary is cleared on that link") {
    BlePrimaryCandidate c;
    CHECK(!c.command(true));   // no app link yet
    c.linked(false);
    CHECK(!c.command(false));  // the pairing has not given its identity yet
    CHECK(c.command(true));
    CHECK(!c.command(true));
    c.linked(true);
    CHECK(!c.command(true));
    c.linked(false);
    c.forget();
    CHECK(!c.command(true));
}

TEST(ble_second_last_reply_follows_held, "ZTC-BLE-010",
     "An error the second client has no room for follows the reply already held for it, and ends with its session") {
    const Frame error = {0x01, 0x04};
    Companion c;
    CHECK(c.command(c.second));
    c.second.full = true;
    CHECK(c.write(REPLY) == REPLY.size());
    c.second_serial.writeLast(error.data(), error.size());
    c.second.full = false;
    c.second_serial.retry();
    CHECK((c.second.got == std::vector<Frame>{REPLY, error}));
    CHECK(!c.second_serial.holding());

    c.second.got.clear();
    c.second_serial.writeLast(error.data(), error.size());  // room: sent at once
    CHECK((c.second.got == std::vector<Frame>{error}));

    c.second.got.clear();
    c.second.full = true;
    c.second_serial.writeLast(error.data(), error.size());  // no room, nothing held: held itself
    CHECK(c.second_serial.holding());
    c.second_serial.writeLast(error.data(), error.size());
    c.second_serial.sessionEnded();
    c.second.full = false;
    c.second_serial.retry();
    CHECK(c.second.got.empty());
}
