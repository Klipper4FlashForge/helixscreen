// SPDX-License-Identifier: GPL-3.0-or-later

// WizardToolOffsetStep is capability-gated: it appears only where
// helix::tool_offset_calibration resolves a blocking (Panel) procedure, and a
// preset never hides it. Tools that all carry offsets already skip it.

#include "ui_wizard_tool_offset.h"

#include "../../src/ui/wizard/wizard_step_registry.h"
#include "../lvgl_test_fixture.h"
#include "../test_helpers/printer_state_test_access.h"
#include "app_globals.h"
#include "core/update_queue.h"
#include "printer_discovery.h"
#include "printer_state.h"
#include "tool_state.h"

#include "../catch_amalgamated.hpp"
#include "hv/json.hpp"

using helix::wizard::StepId;

namespace {

class WizardToolOffsetFixture : public LVGLTestFixture {
  public:
    WizardToolOffsetFixture() {
        helix::PrinterStateTestAccess::reset(get_printer_state());
        get_printer_state().init_subjects(true);
    }
    ~WizardToolOffsetFixture() override {
        helix::ui::UpdateQueue::instance().drain();
        helix::PrinterStateTestAccess::reset(get_printer_state());
    }

    helix::PrinterDiscovery set_printer_objects(const nlohmann::json& objects) {
        helix::PrinterDiscovery hw;
        hw.parse_objects(objects);
        get_printer_state().set_hardware(hw);
        auto& ts = helix::ToolState::instance();
        ts.deinit_subjects();
        ts.init_subjects(true);
        ts.init_tools(hw);
        helix::ui::UpdateQueue::instance().drain();
        return hw;
    }
};

} // namespace

TEST_CASE_METHOD(WizardToolOffsetFixture, "WizardToolOffsetStep - should_skip",
                 "[wizard][tool-offset]") {
    WizardToolOffsetStep step;
    helix::wizard::StepContext ctx;

    SECTION("a single-tool printer skips it, even with the macro") {
        set_printer_objects({"heater_bed", "extruder", "gcode_macro CALIBRATE_TOOL_OFFSETS"});
        CHECK(WizardToolOffsetStep::calibration_macro().empty());
        CHECK(step.should_skip(ctx));
    }

    SECTION("a tool changer without the calibration macro skips it") {
        set_printer_objects({"extruder", "toolchanger", "tool T0", "tool T1"});
        CHECK(step.should_skip(ctx));
    }

    SECTION("a tool changer with the macro shows it, under a preset too") {
        set_printer_objects({"extruder", "extruder1", "toolchanger", "tool T0", "tool T1",
                             "gcode_macro CALIBRATE_TOOL_OFFSETS"});
        CHECK(WizardToolOffsetStep::calibration_macro() == "CALIBRATE_TOOL_OFFSETS");
        ctx.preset.skip_hardware = true;
        ctx.preset.first_run = true;
        CHECK_FALSE(step.should_skip(ctx));
    }

    SECTION("it skips only once every tool carries an offset") {
        set_printer_objects({"extruder", "extruder1", "toolchanger", "tool T0", "tool T1",
                             "gcode_macro CALIBRATE_TOOL_OFFSETS"});
        auto& ts = helix::ToolState::instance();
        REQUIRE(ts.tools().size() == 2);
        CHECK_FALSE(WizardToolOffsetStep::tools_already_calibrated());

        ts.update_from_status({{"tool T1", {{"gcode_y_offset", -0.12}}}});
        helix::ui::UpdateQueue::instance().drain();
        CHECK_FALSE(WizardToolOffsetStep::tools_already_calibrated());
        CHECK_FALSE(step.should_skip(ctx));

        ts.update_from_status({{"tool T0", {{"gcode_x_offset", 0.25}}}});
        helix::ui::UpdateQueue::instance().drain();
        CHECK(WizardToolOffsetStep::tools_already_calibrated());
        CHECK(step.should_skip(ctx));
    }
}

TEST_CASE_METHOD(WizardToolOffsetFixture, "WizardToolOffsetStep - registry and gating",
                 "[wizard][tool-offset]") {
    REQUIRE(helix::wizard::steps().size() == static_cast<size_t>(helix::wizard::STEP_COUNT));
    auto* s = helix::wizard::step_by_id(StepId::ToolOffset);
    REQUIRE(s != nullptr);
    CHECK(std::string(s->component_name()) == "wizard_tool_offset");
    // The shaper run needs a mounted tool, and the macro leaves one on the carriage.
    CHECK(static_cast<int>(StepId::ToolOffset) + 1 == static_cast<int>(StepId::InputShaper));
    CHECK(std::string(helix::wizard::to_string(StepId::ToolOffset)) == "ToolOffset");

    WizardToolOffsetStep step;
    step.init_subjects();
    CHECK_FALSE(step.is_validated());
    CHECK(lv_subject_get_int(step.get_started_subject()) == 0);
}
