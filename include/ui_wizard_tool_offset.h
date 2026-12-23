// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "core/subject.h"
#include "core/timer_guard.h"

#include "async_lifetime_guard.h"
#include "lvgl/lvgl.h"
#include "subject_managed_panel.h"
#include "wizard_step.h"

#include <deque>
#include <string>

/**
 * @file ui_wizard_tool_offset.h
 * @brief Wizard tool offset calibration step for tool changers
 *
 * Shown when helix::tool_offset_calibration resolves a Panel procedure for the
 * printer: a blocking macro (klipper-toolchanger's CALIBRATE_TOOL_OFFSETS
 * convention) that heats, probes every tool and stages each tool's
 * gcode_x/y/z_offset. This step runs that macro and mirrors Klipper's console
 * while it runs. The staged offsets read as dirty in ToolState and are
 * persisted at Finish (ui_wizard_complete), or by the Input Shaper step's own
 * SAVE_CONFIG, which commits every staged change in the same restart.
 *
 * The macro's `description:` (MacroParamCache) is the on-screen instruction and
 * the confirmation shown before anything moves.
 *
 * ## Subject Bindings:
 *
 * - wizard_tool_offset_status (string) - one-line status
 * - wizard_tool_offset_log (string) - last few notify_gcode_response lines
 * - wizard_tool_offset_hint (string) - the macro's description
 * - wizard_tool_offset_started / _active / _complete (int) - visibility
 *
 * ## Validation:
 *
 * Mandatory: no Skip, and Next unlocks only once the macro succeeded, because a
 * tool changer with unknown offsets drives nozzles into the plate. Back stays
 * available; should_skip() removes the step on a printer whose tools already
 * all carry offsets.
 */
class WizardToolOffsetStep : public helix::wizard::Step {
  public:
    helix::wizard::StepId id() const override {
        return helix::wizard::StepId::ToolOffset;
    }
    const char* component_name() const override {
        return "wizard_tool_offset";
    }
    const char* log_name() const override {
        return "Wizard Tool Offset";
    }
    bool should_skip(const helix::wizard::StepContext& ctx) const override;

    WizardToolOffsetStep();
    ~WizardToolOffsetStep() override;

    // Non-copyable, non-movable (lv_subject_t members hold observer lists)
    WizardToolOffsetStep(const WizardToolOffsetStep&) = delete;
    WizardToolOffsetStep& operator=(const WizardToolOffsetStep&) = delete;
    WizardToolOffsetStep(WizardToolOffsetStep&&) = delete;
    WizardToolOffsetStep& operator=(WizardToolOffsetStep&&) = delete;

    void init_subjects() override;
    void register_callbacks() override;
    lv_obj_t* create(lv_obj_t* parent) override;
    void cleanup() override;
    bool is_validated() const override {
        return calibration_complete_;
    }

    /// The blocking calibration macro this printer runs, or empty when its tool
    /// offsets are calibrated some other way (or not at all).
    static std::string calibration_macro();

    /// Every tool already carries a non-zero offset on some axis: a full
    /// calibration was saved before, by whatever software. A single all-zero
    /// tool means the step is still worth offering.
    static bool tools_already_calibrated();

    /// Run the calibration macro (no-op while one is in flight)
    void start_calibration();

    /**
     * @brief Abort an in-progress calibration via M112 + firmware_restart.
     *
     * The macro blocks Klipper's gcode queue, so M112 is the only reliable
     * stop. Invalidates async callbacks and resets the UI to its Start-able
     * state.
     *
     * @return true if a calibration was aborted; false if nothing was running
     */
    bool abort_in_progress_calibration();

    /// Append one console line to the on-screen log (main thread only)
    void append_log_line(const std::string& line);

    const char* get_name() const {
        return "Wizard Tool Offset";
    }

    // State / subject access for tests
    bool is_calibration_complete() const {
        return calibration_complete_;
    }
    bool is_calibration_active() const {
        return calibration_active_;
    }
    lv_subject_t* get_status_subject() {
        return &status_;
    }
    lv_subject_t* get_log_subject() {
        return &log_;
    }
    lv_subject_t* get_hint_subject() {
        return &hint_;
    }
    lv_subject_t* get_started_subject() {
        return &started_;
    }
    lv_subject_t* get_active_subject() {
        return &active_;
    }
    lv_subject_t* get_complete_subject() {
        return &complete_;
    }
    lv_obj_t* get_screen_root() const {
        return screen_root_;
    }

  private:
    void on_calibration_finished(bool ok, const std::string& error);
    void refresh_hint();
    void subscribe_console();
    void unsubscribe_console();
    void reset_ui_state();

    lv_obj_t* screen_root_ = nullptr;

    // Declared ahead of the subjects it owns so it tears down after them.
    SubjectManager subjects_;

    helix::Subject status_{};
    helix::Subject log_{};
    helix::Subject hint_{};
    helix::Subject started_{};
    helix::Subject active_{};
    helix::Subject complete_{};

    bool subjects_initialized_ = false;
    bool calibration_complete_ = false;
    bool calibration_active_ = false;
    bool console_subscribed_ = false;
    std::string running_macro_;

    char status_buffer_[128] = "Ready to calibrate";
    char log_buffer_[512] = "";
    char hint_buffer_[256] = "";

    std::deque<std::string> log_lines_;
    helix::ui::ElapsedLabelTimer elapsed_;
    helix::AsyncLifetimeGuard lifetime_;
};

/// Singleton accessor (lazily created, destroyed via StaticPanelRegistry)
WizardToolOffsetStep* get_wizard_tool_offset_step();
