// SPDX-License-Identifier: GPL-3.0-or-later

#include "cold_code_releaser.h"

#include "app_globals.h"
#include "connection_state.h"
#include "core/http_executor.h"
#include "env_knobs.h"
#include "klippy_state.h"
#include "memory_monitor.h"
#include "print_lifecycle_state.h"
#include "printer_calibration_state.h"
#include "printer_network_state.h"
#include "printer_print_state.h"
#include "printer_state.h"

#include <spdlog/spdlog.h>

#include <chrono>
#include <cstdlib>

namespace helix {

namespace {

/// A worker that starts later than this drops the job: the moment it was
/// approved for has passed.
constexpr auto kMaxStartDelay = std::chrono::seconds(2);

ColdCodeInputs sample_inputs() {
    ColdCodeInputs in;
    auto& printer = get_printer_state();
    auto& network = printer.network_state();
    in.printer_ready = lv_subject_get_int(network.get_printer_connection_state_subject()) ==
                           static_cast<int>(ConnectionState::CONNECTED) &&
                       lv_subject_get_int(network.get_klippy_state_subject()) ==
                           static_cast<int>(KlippyState::READY);
    // Klipper's raw busy flag beside the debounced guard: a homing or probing
    // move is as sensitive to a flash stall as a print.
    in.printer_busy =
        job_holds_machine(printer.print_state().get_print_lifecycle()) ||
        printer.is_blocking_operation_active() ||
        lv_subject_get_int(printer.calibration_state().get_idle_timeout_printing_subject()) != 0;
    in.idle_ms = lv_display_get_inactive_time(nullptr);
    in.file_rss_kb = MemoryMonitor::get_current_stats().rss_file_kb;
    in.now_ms = lv_tick_get();
    return in;
}

void release_on_worker(std::chrono::steady_clock::time_point approved) {
    const auto start = std::chrono::steady_clock::now();
    if (start - approved > kMaxStartDelay) {
        spdlog::debug("[ColdCode] Release dropped: the worker was busy");
        return;
    }
    const size_t before_kb = MemoryMonitor::get_current_stats().rss_file_kb;
    const size_t advised_kb = release_cold_code();
    const auto took = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - start);
    spdlog::debug("[ColdCode] Released unused code: file pages {} -> {} kB ({} kB advised) in {} "
                  "ms",
                  before_kb, MemoryMonitor::get_current_stats().rss_file_kb, advised_kb,
                  took.count());
}

} // namespace

ColdCodeReleaser& ColdCodeReleaser::instance() {
    // Never freed: its timer's callback reaches it until LVGL is gone.
    static auto* releaser = new ColdCodeReleaser();
    return *releaser;
}

void ColdCodeReleaser::start() {
    if (timer_.get()) {
        return;
    }
    const char* knob = std::getenv("HELIX_COLD_CODE_RELEASE");
    if (knob != nullptr && !env_truthy(knob)) {
        spdlog::info("[ColdCode] Off (HELIX_COLD_CODE_RELEASE={})", knob);
        return;
    }
    if (!cold_code_release_supported()) {
        return;
    }
    state_ = {};
    timer_.reset(lv_timer_create(&ColdCodeReleaser::on_timer, kColdCodePollMs, this));
}

void ColdCodeReleaser::stop() {
    timer_.reset();
}

void ColdCodeReleaser::on_timer(lv_timer_t* timer) {
    auto* self = static_cast<ColdCodeReleaser*>(lv_timer_get_user_data(timer));
    if (!should_release_cold_code(self->state_, sample_inputs())) {
        return;
    }
    http::HttpExecutor::fast().submit(
        [approved = std::chrono::steady_clock::now()] { release_on_worker(approved); });
}

} // namespace helix
