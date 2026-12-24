// SPDX-License-Identifier: GPL-3.0-or-later

#include "cold_code.h"

#include "../catch_amalgamated.hpp"

using namespace helix;

TEST_CASE("Cold code is released only from a quiet printer nobody is touching",
          "[memory_monitor][cold_code]") {
    ColdCodeState state;
    ColdCodeInputs in;
    in.printer_ready = true;
    in.printer_busy = false;
    in.idle_ms = kColdCodeFirstIdleMs;
    in.file_rss_kb = 45000;
    in.now_ms = UINT32_MAX - 1000; // the clock wraps during the test

    const auto sample = [&] { return should_release_cold_code(state, in); };

    // A job, or a printer whose state is unknown, refuses and restarts the count.
    REQUIRE_FALSE(sample());
    in.printer_busy = true;
    REQUIRE_FALSE(sample());
    in.printer_busy = false;
    REQUIRE_FALSE(sample());
    in.printer_ready = false;
    REQUIRE_FALSE(sample());
    in.printer_ready = true;
    REQUIRE_FALSE(sample());

    // Quiet, but somebody is at the screen.
    in.idle_ms = kColdCodeFirstIdleMs - 1;
    REQUIRE_FALSE(sample());
    in.idle_ms = kColdCodeFirstIdleMs;
    REQUIRE(sample());

    // Settled at 20 MB and staying there: nothing to gain however long it idles.
    in.file_rss_kb = 20000;
    in.idle_ms = kColdCodeRepeatIdleMs;
    in.now_ms += kColdCodeMinIntervalMs - 1;
    REQUIRE_FALSE(sample());
    in.file_rss_kb = 20000 + kColdCodeRegrowthKb;
    REQUIRE_FALSE(sample()); // regrown, one tick inside the rate limit
    in.now_ms += 1;
    in.file_rss_kb -= 1;
    REQUIRE_FALSE(sample());
    in.file_rss_kb += 1;
    in.idle_ms = kColdCodeRepeatIdleMs - 1;
    REQUIRE_FALSE(sample());
    in.idle_ms = kColdCodeRepeatIdleMs;
    in.printer_busy = true;
    REQUIRE_FALSE(sample());
    in.printer_busy = false;
    REQUIRE_FALSE(sample());
    REQUIRE(sample());
}
