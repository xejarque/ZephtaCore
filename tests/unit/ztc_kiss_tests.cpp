// The KISS modem's callbacks (src/main_kiss_modem.cpp).
#include "test.h"
#include <cstdint>

namespace {
#define MIN(a, b) ((a) < (b) ? (a) : (b))
struct { int8_t tx_power_dbm; } prefs;
#include "ztc_kiss_tx_power.inc"
#undef MIN

int set(int8_t dbm) {
    on_set_tx_power(static_cast<uint8_t>(dbm));
    return prefs.tx_power_dbm;
}
}

TEST(kiss_tx_power_signed, "ZTC-KISS-001", "The SetTxPower byte is signed: -9 dBm is not the maximum power") {
    CHECK(set(-9) == -9);
    CHECK(set(0) == 0);
    CHECK(set(22) == 22);
    CHECK(set(127) == 30);
}
