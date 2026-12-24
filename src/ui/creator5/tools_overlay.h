// Copyright (C) 2026 356C LLC
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "overlay_base.h"
#include "tool_menu.h"

namespace helix::creator5 {

/// The tools screen (c5_tools_overlay.xml). It overviews the heads and heaters;
/// heating opens upstream's temperature graph and filament work its panel.
class ToolsOverlay : public OverlayBase {
  public:
    const char* xml_component() const override {
        return "c5_tools_overlay";
    }

    const char* get_name() const override {
        return "Tools";
    }

    static void register_xml();

  private:
    void on_card(lv_obj_t* target);
    void on_card_menu(lv_obj_t* target);
    void on_menu_action(int action, int head);
    void cooldown();

    ToolMenu menu_;
};

ToolsOverlay& get_tools_overlay();

} // namespace helix::creator5
