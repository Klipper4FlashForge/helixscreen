// Copyright (C) 2026 356C LLC
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

/**
 * @file creator5_tools.h
 * @brief The Creator 5 fork's tools screen: a card per head, bed and chamber
 *
 * Fork-owned and kept apart from upstream's filament panel, so a rebase has
 * only the one install() call to carry. Reached from the "Tools" Home tile,
 * which is the screen itself when it fills a Home page.
 */
namespace helix::creator5 {

/// Register the screen's XML widgets, callbacks and Home tile. Call once, after
/// the XML components are registered and before the panels are built.
void install();

} // namespace helix::creator5
