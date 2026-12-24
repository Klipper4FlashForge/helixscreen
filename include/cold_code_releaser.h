// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "cold_code.h"
#include "core/timer_guard.h"

namespace helix {

/**
 * @brief Polls for a moment to drop unused program code, and has a worker do it
 *
 * The decision is should_release_cold_code(), taken on the main thread every
 * kColdCodePollMs from the printer's state and the touchscreen's idle time. The
 * page-out blocks, so it runs on an HttpExecutor worker. Main thread only.
 */
class ColdCodeReleaser {
  public:
    static ColdCodeReleaser& instance();

    /// Start polling. Does nothing where the kernel cannot do it, or with
    /// HELIX_COLD_CODE_RELEASE off.
    void start();
    void stop();

  private:
    ColdCodeReleaser() = default;
    static void on_timer(lv_timer_t* timer);

    helix::ui::LvglTimerGuard timer_;
    ColdCodeState state_;
};

} // namespace helix
