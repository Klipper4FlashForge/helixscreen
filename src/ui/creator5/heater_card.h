// Copyright (C) 2026 356C LLC
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "lvgl/lvgl.h"

#include <string>

/**
 * @file heater_card.h
 * @brief `<c5_card heater="bed|chamber|tool" index="n"/>`
 *
 * One heater's temperature, target and recent history, drawn by
 * c5_heater_card.xml. A tool card follows physical head `index` across
 * topology changes.
 */
namespace helix::creator5 {

struct CardRef {
    enum class Kind { Bed, Chamber, Tool };
    Kind kind = Kind::Bed;
    int head = -1; ///< physical head, tool cards only
};

void register_heater_card_widget();

/// The card that is @p obj or contains it. False when none does.
bool find_card(lv_obj_t* obj, CardRef& out);

/// The Klipper heater of physical head @p head, empty when it has none.
[[nodiscard]] std::string head_extruder(int head);

} // namespace helix::creator5
