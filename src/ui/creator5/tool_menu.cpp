// Copyright (C) 2026 356C LLC
// SPDX-License-Identifier: GPL-3.0-or-later

#include "tool_menu.h"

#include "ui_callback_helpers.h"

#include "core/subject.h"
#include "helix-xml/src/xml/lv_xml.h"
#include "tool_heads_model.h"

namespace helix::creator5 {
namespace {

/// 1 while the menu's head is the mounted one.
helix::Subject& mounted_subject() {
    static helix::Subject subject;
    return subject;
}

} // namespace

void ToolMenu::register_xml() {
    if (!mounted_subject().is_live()) {
        mounted_subject().init_int(0);
        lv_xml_register_subject(nullptr, "c5_menu_head_mounted", &mounted_subject());
    }
    register_xml_callbacks({
        {"c5_menu_pick_cb",
         [](lv_event_t*) {
             if (auto* menu = ContextMenu::active_as<ToolMenu>()) {
                 menu->dispatch_action(Pick);
             }
         }},
        {"c5_menu_park_cb",
         [](lv_event_t*) {
             if (auto* menu = ContextMenu::active_as<ToolMenu>()) {
                 menu->dispatch_action(Park);
             }
         }},
        {"c5_menu_preheat_cb",
         [](lv_event_t*) {
             if (auto* menu = ContextMenu::active_as<ToolMenu>()) {
                 menu->dispatch_action(Preheat);
             }
         }},
        {"c5_menu_filament_cb",
         [](lv_event_t*) {
             if (auto* menu = ContextMenu::active_as<ToolMenu>()) {
                 menu->dispatch_action(Filament);
             }
         }},
    });
}

bool ToolMenu::show_for_head(lv_obj_t* screen, int head, lv_obj_t* anchor) {
    const bool mounted = helix::ui::ToolHeadsModel::instance().mounted_head() == head;
    lv_subject_set_int(&mounted_subject(), mounted ? 1 : 0);
    return show_below_widget(screen, head, anchor, AnchorAlign::Center);
}

} // namespace helix::creator5
