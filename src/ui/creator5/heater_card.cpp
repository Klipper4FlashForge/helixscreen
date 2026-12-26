// Copyright (C) 2026 356C LLC
// SPDX-License-Identifier: GPL-3.0-or-later

#include "heater_card.h"

#include "ui_temperature_utils.h"

#include "app_globals.h"
#include "core/observer_factory.h"
#include "core/subject.h"
#include "helix-xml/src/xml/lv_xml.h"
#include "helix-xml/src/xml/lv_xml_parser.h"
#include "helix-xml/src/xml/lv_xml_widget.h"
#include "helix-xml/src/xml/parsers/lv_xml_obj_parser.h"
#include "helix_sparkline.h"
#include "printer_state.h"
#include "subject_managed_panel.h"
#include "tool_heads_model.h"
#include "tool_state.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <unordered_map>

namespace helix::creator5 {
namespace {

/// A card's own subjects and observers, released when its object is deleted.
struct CardData {
    CardRef ref;
    std::string heater;
    std::string current_name;
    std::string target_name;
    std::string temperature_name;
    char current_buf[24]{};
    char target_buf[24]{};
    helix::Subject current_subject{};
    helix::Subject target_subject{};
    helix::Subject temperature_subject{};
    SubjectManager subjects;
    ObserverGuard current_observer;
    ObserverGuard target_observer;
    ObserverGuard tools_observer;
    lv_obj_t* chart = nullptr;
};

std::unordered_map<const lv_obj_t*, std::unique_ptr<CardData>>& cards() {
    static std::unordered_map<const lv_obj_t*, std::unique_ptr<CardData>> map;
    return map;
}

void show_current(CardData* d, int deci) {
    lv_subject_set_int(&d->temperature_subject, deci);
    char text[24];
    std::snprintf(text, sizeof(text), "%d°", helix::temperature_rules::deci_to_degrees(deci));
    lv_subject_set_string(&d->current_subject, text);
    if (d->ref.kind == CardRef::Kind::Tool && d->chart) {
        lv_obj_invalidate(d->chart);
    }
}

void show_target(CardData* d, int deci) {
    char text[24];
    helix::ui::temperature::format_target_or_off(helix::temperature_rules::deci_to_degrees(deci),
                                                 text, sizeof(text), true);
    lv_subject_set_string(&d->target_subject, text);
}

void bind_heater(CardData* d) {
    // Always rebind on a topology update: the subjects may have been replaced
    // even when the heater name is unchanged.
    d->current_observer.reset();
    d->target_observer.reset();
    lv_subject_set_int(&d->temperature_subject, 0);
    lv_subject_set_string(&d->current_subject, "—");
    lv_subject_set_string(&d->target_subject, "—");

    auto& temps = get_printer_state().temperature_state();
    SubjectLifetime current_lifetime;
    SubjectLifetime target_lifetime;
    lv_subject_t* current = nullptr;
    lv_subject_t* target = nullptr;
    switch (d->ref.kind) {
    case CardRef::Kind::Bed:
        current = temps.get_bed_temp_subject(current_lifetime);
        target = temps.get_bed_target_subject(target_lifetime);
        break;
    case CardRef::Kind::Chamber:
        current = temps.get_chamber_temp_subject(current_lifetime);
        target = temps.get_chamber_effective_target_subject(target_lifetime);
        break;
    case CardRef::Kind::Tool:
        d->heater = head_extruder(d->ref.head);
        if (d->chart) {
            lv_obj_invalidate(d->chart);
        }
        if (d->heater.empty()) {
            return;
        }
        current = temps.get_extruder_temp_subject(d->heater, current_lifetime);
        target = temps.get_extruder_target_subject(d->heater, target_lifetime);
        break;
    }
    if (current) {
        d->current_observer = helix::ui::observe<int>(
            current, d, [](CardData* card, int value) { show_current(card, value); },
            current_lifetime);
    }
    if (target) {
        d->target_observer = helix::ui::observe<int>(
            target, d, [](CardData* card, int value) { show_target(card, value); },
            target_lifetime);
    }
}

std::string card_title(const CardRef& ref) {
    switch (ref.kind) {
    case CardRef::Kind::Bed:
        return "Bed";
    case CardRef::Kind::Chamber:
        return "Chamber";
    case CardRef::Kind::Tool:
        break;
    }
    return helix::ui::ToolHeadsModel::instance().row_label(ref.head, false);
}

void* card_create(lv_xml_parser_state_t* state, const char** attrs) {
    const char* heater = attrs ? lv_xml_get_value_of(attrs, "heater") : nullptr;
    const char* index = attrs ? lv_xml_get_value_of(attrs, "index") : nullptr;
    auto data = std::make_unique<CardData>();
    const bool is_tool = heater && std::strcmp(heater, "tool") == 0;
    const bool is_chamber = heater && std::strcmp(heater, "chamber") == 0;
    data->ref.kind = is_tool      ? CardRef::Kind::Tool
                     : is_chamber ? CardRef::Kind::Chamber
                                  : CardRef::Kind::Bed;
    data->ref.head = is_tool && index ? std::atoi(index) : -1;

    static uint64_t next_id = 0;
    const std::string prefix = "c5_card_" + std::to_string(++next_id);
    data->current_name = prefix + "_current";
    data->target_name = prefix + "_target";
    data->temperature_name = prefix + "_temperature";
    UI_MANAGED_SUBJECT_INT(data->temperature_subject, 0, data->temperature_name.c_str(),
                           data->subjects);
    UI_MANAGED_SUBJECT_STRING(data->current_subject, data->current_buf, "—",
                              data->current_name.c_str(), data->subjects);
    UI_MANAGED_SUBJECT_STRING(data->target_subject, data->target_buf, "—",
                              data->target_name.c_str(), data->subjects);

    const std::string title = card_title(data->ref);
    const std::string head = std::to_string(is_tool ? data->ref.head : 0);
    const char* card_attrs[] = {
        "heater",
        is_tool      ? "tool"
        : is_chamber ? "chamber"
                     : "bed",
        "index",
        head.c_str(),
        "title",
        title.c_str(),
        "accent",
        is_chamber ? "#temp_gradient_cold"
        : is_tool  ? "#temp_gradient_hot"
                   : "#temp_gradient_warm",
        "hide_tool_stripe",
        is_tool ? "false" : "true",
        "hide_heater_stripe",
        is_tool ? "true" : "false",
        "current_subject",
        data->current_name.c_str(),
        "target_subject",
        data->target_name.c_str(),
        "temperature_subject",
        data->temperature_name.c_str(),
        nullptr,
    };
    auto* parent = static_cast<lv_obj_t*>(lv_xml_state_get_parent(state));
    auto* card = static_cast<lv_obj_t*>(lv_xml_create(parent, "c5_heater_card", card_attrs));
    if (!card) {
        return nullptr;
    }
    data->chart = lv_obj_find_by_name(card, "c5_card_chart");
    CardData* d = data.get();
    cards()[card] = std::move(data);
    // DECLARATIVE_OK: DELETE has no XML form; observers must go before subjects.
    lv_obj_add_event_cb(
        card,
        [](lv_event_t* e) {
            cards().erase(static_cast<lv_obj_t*>(lv_event_get_current_target(e)));
        },
        LV_EVENT_DELETE, nullptr);

    if (is_tool) {
        if (d->chart) {
            helix::ui::HelixSparkline::set_history_reader(d->chart, [d]() {
                return helix::ui::HelixSparkline::temperature_history(d->heater);
            });
        }
        auto& tools = helix::ToolState::instance();
        d->tools_observer = helix::ui::observe<int>(
            tools.get_tools_version_subject(), d, [](CardData* c, int) { bind_heater(c); },
            tools.get_subjects_lifetime());
    } else {
        bind_heater(d);
    }
    return card;
}

} // namespace

void register_heater_card_widget() {
    lv_xml_register_widget("c5_card", card_create, lv_xml_obj_apply);
}

bool find_card(lv_obj_t* obj, CardRef& out) {
    for (; obj; obj = lv_obj_get_parent(obj)) {
        const auto it = cards().find(obj);
        if (it != cards().end()) {
            out = it->second->ref;
            return true;
        }
    }
    return false;
}

std::string head_extruder(int head) {
    const auto& heads = helix::ToolState::instance().physical_heads();
    if (head < 0 || head >= static_cast<int>(heads.size())) {
        return {};
    }
    return heads[static_cast<size_t>(head)].extruder_name.value_or(std::string{});
}

} // namespace helix::creator5
