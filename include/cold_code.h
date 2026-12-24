// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>

/**
 * @file cold_code.h
 * @brief When and how to give the program code nobody is using back to the kernel
 *
 * Startup maps nearly all of the binary's text and constants; idle needs a few
 * MB of it. A board with free memory never reclaims the rest. The pages are
 * clean and file-backed, so dropping them loses nothing: the next use reads
 * them from flash again.
 */
namespace helix {

/// How often the decision is taken.
inline constexpr uint32_t kColdCodePollMs = 30 * 1000;
/// Time without a touch before the first release, which follows startup.
inline constexpr uint32_t kColdCodeFirstIdleMs = 60 * 1000;
/// Time without a touch before any later release.
inline constexpr uint32_t kColdCodeRepeatIdleMs = 5 * 60 * 1000;
/// Shortest gap between two releases.
inline constexpr uint32_t kColdCodeMinIntervalMs = 30 * 60 * 1000;
/// Growth of resident file pages since the last release that makes another worth its reads.
inline constexpr size_t kColdCodeRegrowthKb = 4 * 1024;
/// Consecutive samples that must find the printer quiet. One is not enough: a
/// print state can lag a reconnect, and Klipper's busy flag drops between moves.
inline constexpr int kColdCodeQuietSamples = 2;

/// What one decision looks at. The defaults refuse.
struct ColdCodeInputs {
    /// Connected with Klipper ready, so "no print" is the printer's own word.
    bool printer_ready = false;
    /// A job is preparing, printing or paused, or Klipper is running G-code.
    bool printer_busy = true;
    uint32_t idle_ms = 0;   ///< time since the last touch
    size_t file_rss_kb = 0; ///< resident file-backed pages of this process
    uint32_t now_ms = 0;    ///< monotonic; may wrap
};

struct ColdCodeState {
    int quiet_samples = 0;
    std::optional<uint32_t> last_release_ms;
    /// Lowest file_rss_kb seen since the last release, once a sample has followed it.
    std::optional<size_t> settled_kb;
};

/// Decide one sample. True means release now, and is recorded in @p state.
///
/// Releasing reads the working set back from flash shared with Klipper, where a
/// stall can fail a print: it never happens unless the printer is known to be
/// idle and nobody has touched the screen for a while.
bool should_release_cold_code(ColdCodeState& state, const ColdCodeInputs& in);

/// Whether this kernel can drop mapped file pages on request (MADV_PAGEOUT, Linux 5.4).
bool cold_code_release_supported();

/// Drop the read-only segments of the executable and its shared libraries from
/// memory, and turn off readahead on them so a later fault brings back only the
/// page it needs. Pages another process also maps stay. Blocks: never call it
/// on the UI thread. Returns the kB of address space advised, 0 if unsupported.
size_t release_cold_code();

} // namespace helix
