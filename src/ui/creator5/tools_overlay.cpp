// Copyright (C) 2026 356C LLC
// SPDX-License-Identifier: GPL-3.0-or-later

#include "tools_overlay.h"

#include "ui_callback_helpers.h"
#include "ui_error_reporting.h"
#include "ui_nav.h"
#include "ui_overlay_temp_graph.h"
#include "ui_temperature_utils.h"

#include "app_globals.h"
#include "core/static_panel_registry.h"
#include "heater_card.h"
#include "i_moonraker_api.h"
#include "printer_state.h"
#include "target_tool.h"
#include "tool_change_request.h"
#include "tool_state.h"

#include <spdlog/spdlog.h>

namespace helix::creator5 {

ToolsOverlay& get_tools_overlay() {
    return helix::lazy_global<ToolsOverlay>("C5ToolsOverlay");
}

void ToolsOverlay::register_xml() {
    register_xml_callbacks({
        {"c5_card_cb",
         [](lv_event_t* e) {
             get_tools_overlay().on_card(static_cast<lv_obj_t*>(lv_event_get_current_target(e)));
         }},
        {"c5_card_menu_cb",
         [](lv_event_t* e) {
             get_tools_overlay().on_card_menu(
                 static_cast<lv_obj_t*>(lv_event_get_current_target(e)));
         }},
        {"c5_cooldown_cb", [](lv_event_t*) { get_tools_overlay().cooldown(); }},
    });
}

void ToolsOverlay::on_card(lv_obj_t* target) {
    CardRef card;
    if (!find_card(target, card)) {
        return;
    }
    auto& graph = get_global_temp_graph_overlay();
    lv_obj_t* screen = lv_obj_get_screen(target);
    switch (card.kind) {
    case CardRef::Kind::Bed:
        graph.open(TempGraphOverlay::Mode::Bed, screen);
        break;
    case CardRef::Kind::Chamber:
        graph.open(TempGraphOverlay::Mode::Chamber, screen);
        break;
    case CardRef::Kind::Tool:
        graph.open(TempGraphOverlay::Mode::Nozzle, screen, head_extruder(card.head));
        break;
    }
}

void ToolsOverlay::on_card_menu(lv_obj_t* target) {
    CardRef card;
    if (!find_card(target, card) || card.kind != CardRef::Kind::Tool) {
        return;
    }
    menu_.set_action_callback(
        [](int action, int head) { get_tools_overlay().on_menu_action(action, head); });
    menu_.show_for_head(lv_obj_get_screen(target), card.head, target);
}

void ToolsOverlay::on_menu_action(int action, int head) {
    auto& printer_state = get_printer_state();
    const auto& tool_state = helix::ToolState::instance();
    const auto& heads = tool_state.physical_heads();
    if (head < 0 || head >= static_cast<int>(heads.size())) {
        return;
    }
    switch (action) {
    case ToolMenu::Pick:
        helix::ui::offer_tool_change(
            printer_state,
            heads[static_cast<size_t>(head)].representative_tool(tool_state.active_tool_index()));
        break;
    case ToolMenu::Park:
        helix::ui::request_tool_park(printer_state);
        break;
    case ToolMenu::Preheat:
        get_global_temp_graph_overlay().open(TempGraphOverlay::Mode::Nozzle, lv_screen_active(),
                                             head_extruder(head));
        break;
    case ToolMenu::Filament:
        helix::ui::TargetTool::instance().pick_head(head);
        helix::nav::request_panel(helix::PanelId::Filament);
        break;
    default:
        break;
    }
}

void ToolsOverlay::cooldown() {
    auto* api = get_moonraker_api();
    if (!api) {
        return;
    }
    api->execute_gcode(
        helix::ui::temperature::resolve_cooldown_gcode(get_printer_state().temperature_state()),
        []() { helix::notify_tr(ToastSeverity::SUCCESS, TR_NOOP("Heaters off")); },
        [](const MoonrakerError& error) {
            helix::notify_error_tr(TR_NOOP("Failed to turn off heaters: {}"), error);
        });
}

} // namespace helix::creator5
