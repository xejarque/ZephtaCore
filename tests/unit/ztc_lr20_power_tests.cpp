// The LR2021 driver's 2.4 GHz drive limit (patches/.../lr20xx_lora.c).
#include "test.h"
#include <cstdint>

namespace {
#include "ztc_lr20_power.inc"
}

TEST(lr20_hf_limit, "ZTC-LR20PWR-001", "2.4 GHz drive stops at the board's limit, sub-GHz keeps the set power") {
    CHECK(lr20xx_limit_power(18, 869618000U, 0) == 18);
    CHECK(lr20xx_limit_power(18, 2400000000U, 0) == 0);
    CHECK(lr20xx_limit_power(-9, 2400000000U, 0) == -9);
    CHECK(lr20xx_limit_power(12, 2450000000U, 12) == 12);
}
