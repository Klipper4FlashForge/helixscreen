// SPDX-License-Identifier: GPL-3.0-or-later

// Android answers a resume whose GL context did not outlive the pause with
// SDL_RENDER_DEVICE_RESET. The window has to show LVGL's frame again without
// LVGL drawing anything: on a static panel nothing else is coming.
// TEST_MIRROR_OK: drives the patched LVGL SDL driver, which has no header of ours.

#include "../lvgl_test_fixture.h"
#include "lvgl/lvgl.h"

#include <SDL.h>
#include <cstdint>

#include "../catch_amalgamated.hpp"

namespace {

// 65 * 49 * 4 bytes is no multiple of LV_DRAW_BUF_ALIGN, so the driver cannot draw into SDL's
// window surface and keeps the renderer and texture an accelerated window has.
constexpr int kW = 65;
constexpr int kH = 49;

/// An SDL window on the software renderer, the one the dummy driver has. The
/// driver installs SDL's clock as LVGL's, so teardown puts the test clock back.
class SdlWindow {
  public:
    explicit SdlWindow(int w = kW, int h = kH) : previous_(lv_display_get_default()) {
        SDL_SetHint(SDL_HINT_RENDER_DRIVER, "software");
        display = lv_sdl_window_create(w, h);
    }
    ~SdlWindow() {
        if (display != nullptr) {
            lv_display_delete(display);
        }
        lv_sdl_quit();
        SDL_SetHint(SDL_HINT_RENDER_DRIVER, nullptr); // SDL_ResetHint needs SDL 2.24
        lv_tick_set_cb(nullptr);
        lv_delay_set_cb(nullptr);
        lv_display_set_default(previous_);
    }
    SdlWindow(const SdlWindow&) = delete;
    SdlWindow& operator=(const SdlWindow&) = delete;

    [[nodiscard]] SDL_Renderer* renderer() const {
        return static_cast<SDL_Renderer*>(lv_sdl_window_get_renderer(display));
    }
    /// The middle pixel of what the window holds, as 0xRRGGBB.
    [[nodiscard]] uint32_t pixel() const {
        uint32_t px = 0;
        const SDL_Rect at = {kW / 2, kH / 2, 1, 1};
        REQUIRE(SDL_RenderReadPixels(renderer(), &at, SDL_PIXELFORMAT_ARGB8888, &px, 4) == 0);
        return px & 0xFFFFFFu;
    }
    /// Runs the driver's event timer (5 ms on SDL's clock).
    static void pump() {
        SDL_Delay(10);
        lv_timer_handler();
    }

    lv_display_t* display = nullptr;

  private:
    lv_display_t* previous_;
};

} // namespace

TEST_CASE_METHOD(LVGLTestFixture, "SDL window: a lost render device shows the frame again",
                 "[display][sdl]") {
    SdlWindow window;
    REQUIRE(window.display != nullptr);
    lv_obj_t* screen = lv_display_get_screen_active(window.display);
    lv_obj_set_style_bg_color(screen, lv_color_hex(0xC02040), 0);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);
    lv_refr_now(window.display);
    REQUIRE(window.pixel() == 0xC02040);

    // What a new device holds: nothing.
    SDL_SetRenderDrawColor(window.renderer(), 0, 0, 0, 255);
    SDL_RenderClear(window.renderer());
    SDL_RenderPresent(window.renderer());
    window.pump();
    REQUIRE(window.pixel() == 0x000000);

    SDL_Event lost = {};
    lost.type = SDL_RENDER_DEVICE_RESET;
    REQUIRE(SDL_PushEvent(&lost) == 1);
    window.pump();
    CHECK(window.pixel() == 0xC02040);

    // And later frames keep arriving through the new renderer.
    lv_obj_set_style_bg_color(screen, lv_color_hex(0x2040C0), 0);
    lv_refr_now(window.display);
    CHECK(window.pixel() == 0x2040C0);
}

TEST_CASE_METHOD(LVGLTestFixture, "SDL window: a renderer that could not be remade is retried",
                 "[display][sdl]") {
    SdlWindow window;
    REQUIRE(window.display != nullptr);
    lv_obj_t* screen = lv_display_get_screen_active(window.display);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);
    lv_refr_now(window.display);

    // With no driver named, the dummy video driver has no accelerated renderer.
    SDL_SetHint(SDL_HINT_RENDER_DRIVER, "");
    SDL_Event lost = {};
    lost.type = SDL_RENDER_DEVICE_RESET;
    REQUIRE(SDL_PushEvent(&lost) == 1);
    window.pump();
    REQUIRE(window.renderer() == nullptr);

    SDL_SetHint(SDL_HINT_RENDER_DRIVER, "software");
    lv_obj_set_style_bg_color(screen, lv_color_hex(0x2040C0), 0);
    lv_refr_now(window.display);
    REQUIRE(window.renderer() != nullptr);
    CHECK(window.pixel() == 0x2040C0);
}

// SDL replaces the window surface when the window changes size, so a surface LVGL kept
// drawing into would be freed memory.
TEST_CASE_METHOD(LVGLTestFixture, "SDL window: software drawing follows a replaced window surface",
                 "[display][sdl]") {
    // Not under the driver's minimum window size, which would resize it at creation.
    SdlWindow window(480, 480);
    REQUIRE(window.display != nullptr);
    SDL_Window* sdl = lv_sdl_window_get_window(window.display);
    const auto drawn_in_surface = [&] {
        return lv_display_get_buf_active(window.display)->data ==
               static_cast<uint8_t*>(SDL_GetWindowSurface(sdl)->pixels);
    };
    lv_obj_t* screen = lv_display_get_screen_active(window.display);
    lv_obj_set_style_bg_color(screen, lv_color_hex(0xC02040), 0);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);
    lv_refr_now(window.display);
    REQUIRE(window.renderer() == nullptr);
    REQUIRE(drawn_in_surface());

    SDL_SetWindowSize(sdl, 512, 480);
    SDL_SetWindowSize(sdl, 480, 480);
    SDL_Event exposed = {};
    exposed.type = SDL_WINDOWEVENT;
    exposed.window.event = SDL_WINDOWEVENT_EXPOSED;
    exposed.window.windowID = SDL_GetWindowID(sdl);
    REQUIRE(SDL_PushEvent(&exposed) == 1);
    window.pump();
    CHECK(drawn_in_surface());
    const auto* px = static_cast<const uint32_t*>(SDL_GetWindowSurface(sdl)->pixels);
    CHECK((px[0] & 0xFFFFFFu) == 0xC02040u);
}
