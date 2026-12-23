// SPDX-License-Identifier: GPL-3.0-or-later

#include "ui_wizard_tool_offset.h"

#include "ui_emergency_stop.h"
#include "ui_modal.h"

#include "app_globals.h"
#include "calibration_abort.h"
#include "core/static_panel_registry.h"
#include "i_moonraker_api.h"
#include "i_moonraker_client.h"
#include "lvgl/lvgl.h"
#include "lvgl/src/others/translation/lv_translation.h"
#include "macro_param_cache.h"
#include "printer_state.h"
#include "tool_offset_calibration.h"
#include "tool_state.h"

#include <spdlog/fmt/fmt.h>
#include <spdlog/spdlog.h>

#include <string>

#include "hv/json.hpp"

// External wizard subjects (defined in ui_wizard.cpp)
extern helix::Subject wizard_show_skip;
extern helix::Subject connection_test_passed;

namespace {
constexpr const char* kConsoleHandler = "WizardToolOffsetStep";
constexpr size_t kLogLines = 6;
/// A run heats and probes every tool; four tools can pass the default macro
/// ceiling, so this matches the Tool Offsets panel's.
constexpr uint32_t kCalibrationTimeoutMs = 900000;
} // namespace

// ============================================================================
// Global Instance
// ============================================================================

WizardToolOffsetStep* get_wizard_tool_offset_step() {
    return &helix::lazy_global<WizardToolOffsetStep>("WizardToolOffsetStep");
}

// ============================================================================
// Constructor / Destructor
// ============================================================================

WizardToolOffsetStep::WizardToolOffsetStep() {
    spdlog::debug("[{}] Instance created", get_name());
}

WizardToolOffsetStep::~WizardToolOffsetStep() {
    elapsed_.cancel();
    unsubscribe_console();
    // NOTE: Do NOT log here - spdlog may be destroyed first
    screen_root_ = nullptr;
}

// ============================================================================
// Subjects
// ============================================================================

void WizardToolOffsetStep::init_subjects() {
    if (subjects_initialized_) {
        spdlog::debug("[{}] Subjects already initialized", get_name());
        return;
    }

    UI_MANAGED_SUBJECT_STRING(status_, status_buffer_, status_buffer_, "wizard_tool_offset_status",
                              subjects_);
    UI_MANAGED_SUBJECT_STRING(log_, log_buffer_, log_buffer_, "wizard_tool_offset_log", subjects_);
    UI_MANAGED_SUBJECT_STRING(hint_, hint_buffer_, hint_buffer_, "wizard_tool_offset_hint",
                              subjects_);
    UI_MANAGED_SUBJECT_INT(started_, 0, "wizard_tool_offset_started", subjects_);
    UI_MANAGED_SUBJECT_INT(active_, 0, "wizard_tool_offset_active", subjects_);
    UI_MANAGED_SUBJECT_INT(complete_, 0, "wizard_tool_offset_complete", subjects_);

    subjects_initialized_ = true;
    spdlog::debug("[{}] Subjects initialized", get_name());
}

// ============================================================================
// Callbacks
// ============================================================================

static void on_start_tool_offset_clicked(lv_event_t* /*e*/) {
    spdlog::debug("[Wizard Tool Offset] Start calibration clicked");
    auto* step = get_wizard_tool_offset_step();
    if (!step) {
        return;
    }
    // The macro's description carries the printer's preconditions (remove the
    // build plate, clean the nozzles, ...): moves that can crash a nozzle get
    // an explicit confirmation, not a muted hint line.
    const char* hint = lv_subject_get_string(step->get_hint_subject());
    if (!hint || !*hint) {
        step->start_calibration();
        return;
    }
    helix::ui::modal_confirm(lv_tr("Before calibrating"), hint, ModalSeverity::Warning,
                             lv_tr("Start"), [] {
                                 if (auto* s = get_wizard_tool_offset_step()) {
                                     s->start_calibration();
                                 }
                             });
}

static void on_cancel_tool_offset_clicked(lv_event_t* /*e*/) {
    spdlog::info("[Wizard Tool Offset] Cancel clicked");
    if (auto* step = get_wizard_tool_offset_step()) {
        step->abort_in_progress_calibration();
    }
}

void WizardToolOffsetStep::register_callbacks() {
    lv_xml_register_event_cb(nullptr, "on_start_tool_offset", on_start_tool_offset_clicked);
    lv_xml_register_event_cb(nullptr, "on_cancel_tool_offset", on_cancel_tool_offset_clicked);
}

// ============================================================================
// Screen Creation / Cleanup
// ============================================================================

lv_obj_t* WizardToolOffsetStep::create(lv_obj_t* parent) {
    spdlog::debug("[{}] Creating tool offset screen", get_name());

    if (screen_root_) {
        spdlog::warn("[{}] Screen pointer not null - cleanup may not have been called properly",
                     get_name());
        screen_root_ = nullptr; // wizard framework owns the widget tree
    }

    screen_root_ = static_cast<lv_obj_t*>(lv_xml_create(parent, "wizard_tool_offset", nullptr));
    if (!screen_root_) {
        spdlog::error("[{}] Failed to create screen from XML", get_name());
        return nullptr;
    }

    // Mandatory: no Skip, and Next only unlocks once the macro succeeded.
    lv_subject_set_int(&wizard_show_skip, 0);
    lv_subject_set_int(&connection_test_passed, calibration_complete_ ? 1 : 0);

    refresh_hint();
    return screen_root_;
}

void WizardToolOffsetStep::reset_ui_state() {
    if (!subjects_initialized_) {
        return;
    }
    lv_subject_set_int(&started_, 0);
    lv_subject_set_int(&active_, 0);
    lv_subject_set_int(&complete_, 0);
    log_lines_.clear();
    lv_subject_set_string(&log_, "");
    lv_subject_set_string(&status_, lv_tr("Ready to calibrate"));
}

void WizardToolOffsetStep::cleanup() {
    spdlog::debug("[{}] Cleaning up resources", get_name());

    // The macro blocks the gcode queue and keeps moving the printer when the
    // user backs out, so leaving mid-run stops it.
    if (calibration_active_) {
        abort_in_progress_calibration();
    }

    lifetime_.invalidate();
    elapsed_.cancel();
    unsubscribe_console();

    // Completion survives back -> forward so re-entry shows the result;
    // anything unfinished starts fresh.
    if (!calibration_complete_) {
        reset_ui_state();
    } else if (subjects_initialized_) {
        lv_subject_set_int(&active_, 0);
    }
    calibration_active_ = false;

    lv_subject_set_int(&wizard_show_skip, 0);
    lv_subject_set_int(&connection_test_passed, 1);

    screen_root_ = nullptr;
}

// ============================================================================
// Skip Logic
// ============================================================================

std::string WizardToolOffsetStep::calibration_macro() {
    namespace cal = helix::tool_offset_calibration;
    const cal::Procedure p = cal::resolve_procedure(get_printer_state().get_discovery());
    return p.kind == cal::ProcedureKind::Panel ? p.gcode : std::string{};
}

bool WizardToolOffsetStep::tools_already_calibrated() {
    // An uncalibrated tool reports all-zero offsets. Firmwares differ on
    // whether T0 is the zero reference, so only every tool carrying an offset
    // proves a full calibration was saved.
    const auto& tools = helix::ToolState::instance().tools();
    if (tools.empty()) {
        return false;
    }
    for (const auto& t : tools) {
        bool any = false;
        for (const auto& axis : t.gcode_offsets) {
            if (axis.known && axis.mm != 0.0f) {
                any = true;
            }
        }
        if (!any) {
            return false;
        }
    }
    return true;
}

bool WizardToolOffsetStep::should_skip(const helix::wizard::StepContext& /*ctx*/) const {
    if (calibration_macro().empty()) {
        spdlog::debug("[{}] No blocking tool offset calibration on this printer, skipping step",
                      get_name());
        return true;
    }
    if (!calibration_complete_ && tools_already_calibrated()) {
        spdlog::info("[{}] Tools already carry offsets - skipping step", get_name());
        return true;
    }
    return false;
}

// ============================================================================
// Calibration flow
// ============================================================================

void WizardToolOffsetStep::start_calibration() {
    if (calibration_active_) {
        return;
    }
    auto* api = get_moonraker_api();
    if (!api) {
        spdlog::warn("[{}] No API - cannot start calibration", get_name());
        return;
    }
    running_macro_ = calibration_macro();
    if (running_macro_.empty()) {
        spdlog::warn("[{}] No calibration macro resolved - cannot start", get_name());
        return;
    }

    calibration_active_ = true;
    calibration_complete_ = false;
    log_lines_.clear();
    lv_subject_set_string(&log_, "");
    lv_subject_set_int(&started_, 1);
    lv_subject_set_int(&active_, 1);
    lv_subject_set_int(&complete_, 0);

    // Neither Skip nor Next while the printer is busy
    lv_subject_set_int(&wizard_show_skip, 0);
    lv_subject_set_int(&connection_test_passed, 0);

    subscribe_console();
    elapsed_.begin(&status_, [](uint32_t elapsed_seconds) {
        return fmt::format(lv_tr("Calibrating tool offsets... {}s"), elapsed_seconds);
    });

    spdlog::info("[{}] Running {}", get_name(), running_macro_);
    // printer.gcode.script answers when the macro finishes, so the success
    // callback IS the completion signal.
    api->execute_gcode(running_macro_,
                       lifetime_.bg_cb("WizardToolOffsetStep::calibrate_done",
                                       [this]() { on_calibration_finished(true, ""); }),
                       lifetime_.bg_cb("WizardToolOffsetStep::calibrate_error",
                                       [this](const MoonrakerError& err) {
                                           on_calibration_finished(false, err.localized_message());
                                       }),
                       kCalibrationTimeoutMs);
}

void WizardToolOffsetStep::on_calibration_finished(bool ok, const std::string& error) {
    elapsed_.cancel();
    unsubscribe_console();
    calibration_active_ = false;
    lv_subject_set_int(&active_, 0);

    if (ok) {
        spdlog::info("[{}] {} finished", get_name(), running_macro_);
        calibration_complete_ = true;
        lv_subject_set_int(&complete_, 1);
        lv_subject_set_string(&status_, lv_tr("Calibration complete!"));
        lv_subject_set_int(&wizard_show_skip, 0);
        lv_subject_set_int(&connection_test_passed, 1);
        return;
    }

    spdlog::error("[{}] {} failed: {}", get_name(), running_macro_, error);
    lv_subject_set_int(&started_, 0);
    lv_subject_set_string(&status_, error.empty() ? lv_tr("Calibration failed") : error.c_str());
    // Start is visible again for a retry; Next stays locked
    lv_subject_set_int(&wizard_show_skip, 0);
    lv_subject_set_int(&connection_test_passed, 0);
}

bool WizardToolOffsetStep::abort_in_progress_calibration() {
    if (!calibration_active_) {
        return false;
    }
    spdlog::info("[{}] Aborting in-progress calibration (M112 + firmware_restart)", get_name());

    // E-stop + firmware restart brings klippy back: an expected reconnect.
    helix::ui::begin_expected_klippy_restart("Firmware restarting...", get_moonraker_api());

    // Drop the in-flight execute_gcode callbacks: they would report the M112
    // shutdown as the run's failure.
    lifetime_.invalidate();
    elapsed_.cancel();
    unsubscribe_console();
    calibration_active_ = false;

    helix::emergency_stop_and_restart(get_moonraker_api(), "WizardToolOffset");

    reset_ui_state();
    if (subjects_initialized_) {
        lv_subject_set_string(&status_, lv_tr("Canceled"));
    }
    lv_subject_set_int(&wizard_show_skip, 0);
    lv_subject_set_int(&connection_test_passed, 0);
    return true;
}

// ============================================================================
// Console mirror + macro description
// ============================================================================

void WizardToolOffsetStep::append_log_line(const std::string& raw) {
    std::string line = raw;
    if (line.rfind("// ", 0) == 0) {
        line.erase(0, 3); // Klipper's respond_info prefix
    }
    if (line.empty()) {
        return;
    }
    log_lines_.push_back(line);
    while (log_lines_.size() > kLogLines) {
        log_lines_.pop_front();
    }
    std::string joined;
    for (const auto& l : log_lines_) {
        if (!joined.empty()) {
            joined += '\n';
        }
        joined += l;
    }
    lv_subject_set_string(&log_, joined.c_str());
}

void WizardToolOffsetStep::subscribe_console() {
    auto* client = get_moonraker_client();
    if (!client || console_subscribed_) {
        return;
    }
    // WS thread -> bg_cb queues the body to the main thread
    client->register_method_callback(
        "notify_gcode_response", kConsoleHandler,
        lifetime_.bg_cb("WizardToolOffsetStep::console", [this](const json& msg) {
            if (!msg.contains("params") || !msg["params"].is_array()) {
                return;
            }
            for (const auto& p : msg["params"]) {
                if (p.is_string()) {
                    append_log_line(p.get<std::string>());
                } else if (p.is_array()) {
                    for (const auto& line : p) {
                        if (line.is_string()) {
                            append_log_line(line.get<std::string>());
                        }
                    }
                }
            }
        }));
    console_subscribed_ = true;
}

void WizardToolOffsetStep::unsubscribe_console() {
    if (!console_subscribed_) {
        return;
    }
    if (auto* client = get_moonraker_client()) {
        client->unregister_method_callback("notify_gcode_response", kConsoleHandler);
    }
    console_subscribed_ = false;
}

void WizardToolOffsetStep::refresh_hint() {
    if (!subjects_initialized_) {
        return;
    }
    // The macro's own description: is the instruction text, read from the
    // cache discovery filled from configfile.config.
    const std::string macro = calibration_macro();
    const std::string desc =
        macro.empty() ? std::string{} : helix::MacroParamCache::instance().get(macro).description;
    lv_subject_set_string(&hint_, desc.c_str());
}
