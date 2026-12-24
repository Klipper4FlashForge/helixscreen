// SPDX-License-Identifier: GPL-3.0-or-later

#include "cold_code.h"

#include <spdlog/spdlog.h>

#include <algorithm>

// Android manages its apps' pages itself.
#if defined(__linux__) && !defined(__ANDROID__)
#define HELIX_HAS_COLD_CODE_RELEASE 1
#include <cerrno>
#include <cstring>
#include <link.h>
#include <sys/auxv.h>
#include <sys/mman.h>
#include <unistd.h>
#include <vector>
#else
#define HELIX_HAS_COLD_CODE_RELEASE 0
#endif

namespace helix {

bool should_release_cold_code(ColdCodeState& state, const ColdCodeInputs& in) {
    if (state.last_release_ms) {
        state.settled_kb = std::min(state.settled_kb.value_or(in.file_rss_kb), in.file_rss_kb);
    }
    if (!in.printer_ready || in.printer_busy) {
        state.quiet_samples = 0;
        return false;
    }
    state.quiet_samples = std::min(state.quiet_samples + 1, kColdCodeQuietSamples);
    if (state.quiet_samples < kColdCodeQuietSamples) {
        return false;
    }
    if (state.last_release_ms) {
        const uint32_t since_ms = in.now_ms - *state.last_release_ms;
        if (in.idle_ms < kColdCodeRepeatIdleMs || since_ms < kColdCodeMinIntervalMs ||
            in.file_rss_kb < *state.settled_kb + kColdCodeRegrowthKb) {
            return false;
        }
    } else if (in.idle_ms < kColdCodeFirstIdleMs) {
        return false;
    }
    state.last_release_ms = in.now_ms;
    state.settled_kb.reset();
    return true;
}

#if HELIX_HAS_COLD_CODE_RELEASE

namespace {

// Absent from the headers of the older cross toolchains.
#ifdef MADV_PAGEOUT
constexpr int kAdvicePageOut = MADV_PAGEOUT;
#else
constexpr int kAdvicePageOut = 21;
#endif

/// Bytes advised per call: each call holds the address-space lock throughout.
constexpr uintptr_t kChunkBytes = 1024 * 1024;

struct Range {
    uintptr_t begin;
    uintptr_t end;
};

int collect_read_only_segments(dl_phdr_info* info, size_t /*size*/, void* user) {
    auto& ranges = *static_cast<std::vector<Range>*>(user);
    const auto base = static_cast<uintptr_t>(info->dlpi_addr);
    // The vDSO is kernel memory, not a file.
    if (base != 0 && base == static_cast<uintptr_t>(getauxval(AT_SYSINFO_EHDR))) {
        return 0;
    }
    const auto page_mask = static_cast<uintptr_t>(sysconf(_SC_PAGESIZE)) - 1;
    for (int i = 0; i < info->dlpi_phnum; ++i) {
        const auto& segment = info->dlpi_phdr[i];
        // Program headers rather than /proc/self/maps: RELRO data is mapped
        // read-only but belongs to a writable segment, and its relocated pages
        // are private memory that a page-out would send to swap.
        if (segment.p_type != PT_LOAD || (segment.p_flags & PF_W) != 0) {
            continue;
        }
        const uintptr_t start = base + segment.p_vaddr;
        ranges.push_back({start & ~page_mask, (start + segment.p_filesz + page_mask) & ~page_mask});
    }
    return 0;
}

} // namespace

bool cold_code_release_supported() {
    static const bool supported = [] {
        // A zero-length range checks the advice value and touches nothing.
        if (madvise(nullptr, 0, kAdvicePageOut) == 0) {
            return true;
        }
        spdlog::debug("[ColdCode] This kernel cannot page out mapped code ({}); left alone",
                      std::strerror(errno));
        return false;
    }();
    return supported;
}

size_t release_cold_code() {
    if (!cold_code_release_supported()) {
        return 0;
    }
    std::vector<Range> ranges;
    // Collected first, advised after: the walk holds the dynamic loader's lock.
    dl_iterate_phdr(&collect_read_only_segments, &ranges);

    size_t advised = 0;
    for (const Range& range : ranges) {
        // Before the page-out, so the first refaults already read single pages.
        // Linux 6.17 and later ignore this for executable segments.
        (void)madvise(reinterpret_cast<void*>(range.begin), range.end - range.begin, MADV_RANDOM);
        for (uintptr_t at = range.begin; at < range.end; at += kChunkBytes) {
            const size_t len = std::min(kChunkBytes, range.end - at);
            if (madvise(reinterpret_cast<void*>(at), len, kAdvicePageOut) != 0) {
                spdlog::debug("[ColdCode] Page-out refused at {:#x}: {}", at, std::strerror(errno));
                break;
            }
            advised += len;
        }
    }
    return advised / 1024;
}

#else

bool cold_code_release_supported() {
    return false;
}

size_t release_cold_code() {
    return 0;
}

#endif

} // namespace helix
