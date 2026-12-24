// Copyright (C) 2026 356C LLC
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "ui_context_menu.h"

namespace helix::creator5 {

/// Pick up / Park / Preheat / Filament for one head. Publishes nothing and
/// moves nothing itself: the screen acts on the chosen action.
class ToolMenu : public helix::ui::ContextMenu {
    HELIX_CONTEXT_MENU_KIND(ToolMenu)

  public:
    enum Action { Pick = 1, Park = 2, Preheat = 3, Filament = 4 };

    /// Register the menu's subject and callbacks, once, at install().
    static void register_xml();

    bool show_for_head(lv_obj_t* screen, int head, lv_obj_t* anchor);

  protected:
    const char* xml_component_name() const override {
        return "c5_tool_menu";
    }

    CardWidth card_width() const override {
        return {.pct = 28, .min = 180, .max = 260};
    }
};

} // namespace helix::creator5
