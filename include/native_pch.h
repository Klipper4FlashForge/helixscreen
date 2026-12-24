// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the native clang build precompiles for app sources (mk/pch.mk).
//
// Never include this header, and never rely on it: only a native clang build
// loads it. Cross builds, gcc, Android, the ESP32 firmware, scripts/syntax_check.py
// and the clang gate compile the same sources with include/lvgl_pch.h alone, so a
// source still includes what it uses beyond that header.
// `make PCH=0` builds the way they do.
//
// Third-party and standard headers only. Every object depends on every project
// header in here, so one that changes often would rebuild the tree each time.

#pragma once

#include "lvgl_pch.h"

#include <spdlog/fmt/fmt.h>
#include <spdlog/spdlog.h>

#include "hv/json.hpp" // JSON_HPP_OK: precompiled, so no source parses it for this
