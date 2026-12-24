// Copyright (C) 2026 356C LLC
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ui_event_safety.h"

#include "creator5_tools.h"
#include "heater_card.h"
#include "helix-xml/src/xml/lv_xml.h"
#include "panel_widget_registry.h"
#include "src/ui/panel_widgets/full_page_tile_widget.h"
#include "tool_menu.h"
#include "tools_overlay.h"

#include <memory>

namespace helix::creator5 {
namespace {

constexpr const char* kToolsFunction = "c5_tools";

/// The Tools tile; its full page hosts the tools screen's own tree.
class ToolsTileWidget : public FullPageTileWidget {
  public:
    explicit ToolsTileWidget(const std::string& instance_id)
        : FullPageTileWidget(instance_id, TileSizing::Content{"", "", "Tools", false},
                             kToolsFunction, []() -> OverlayBase& { return get_tools_overlay(); }) {
    }

    static void clicked_cb(lv_event_t* e) {
        LVGL_SAFE_EVENT_CB_BEGIN("[ToolsTileWidget] clicked_cb");
        if (auto* self = panel_widget_from_event<ToolsTileWidget>(e)) {
            self->record_interaction();
            // A tap on a full page's frame asks for what it already shows.
            if (!self->showing_full_page() && !jump_to_full_page(kToolsFunction)) {
                get_tools_overlay().show(self->parent_screen());
            }
        }
        LVGL_SAFE_EVENT_CB_END();
    }
};

} // namespace

void install() {
    register_heater_card_widget();
    ToolMenu::register_xml();
    ToolsOverlay::register_xml();
    lv_xml_register_event_cb(nullptr, "c5_tools_tile_cb", ToolsTileWidget::clicked_cb);

    RuntimeWidgetDef def;
    def.id = "c5_tools";
    def.display_name = "Tools";
    def.icon = "filament";
    def.description = "Every tool head with the bed and chamber";
    def.factory = [](const std::string& instance_id) {
        return std::make_unique<ToolsTileWidget>(instance_id);
    };
    register_runtime_widget_def(std::move(def));
}

} // namespace helix::creator5
