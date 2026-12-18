// SPDX-License-Identifier: MPL-2.0
/* MEthanol's NBT Manager entry point. Check launches render the same first
 * dashboard as user launches without opening a screen or accepting input. */
#include <string.h>

#include "core/methanol_mix.h"
#include "dashboard.hpp"
#if defined(ME_HOST_PREVIEW) && (defined(__arm__) || defined(__QNXNTO__))
#error "Synthetic preview must not be compiled for the vehicle"
#endif
#if defined(ME_HOST_PREVIEW)
#include <stdio.h>
#include "settings_ui.hpp"
#endif

#include "nbt/app/clock.hpp"
#include "nbt/app/lifecycle.hpp"
#include "nbt/app/log.hpp"
#include "nbt/ui/window.hpp"

namespace {

bool close_to(double actual, double expected) {
  // Both comparisons also reject NaN and infinity.
  return actual >= expected - 0.000001 && actual <= expected + 0.000001;
}

bool planner_selfcheck() {
  // Synthetic smoke-test only; not a vehicle input or displayed fuel plan.
  const me_input in = {60, 20, 20, 30, 10, 85, 40};
  me_result result = {};
  const me_status status = me_calculate(&in, &result);
  const double lhs = result.gas * in.gas_pct + result.flex * in.flex_pct;
  return status == ME_OK && close_to(result.gas, 12.0) && close_to(result.flex, 8.0) &&
         close_to(result.gas + result.flex, 20.0) && close_to(lhs, 800.0);
}

// A required full repaint must actually produce pixels. Window::show alone
// cannot answer "is this frame healthy?": it returns false on unchanged
// pages and *all* offscreen frames as well as on real rendering failures.
bool render_frame(nbt::ui::Window& window, nbt::ui::Page& page, uint64_t now, bool force) {
  nbt::ui::PageRenderer& renderer = window.renderer();
  if (force) renderer.invalidate();
  if (!window.has_window()) {
    nbt::ui::Area changed = {};
    return renderer.render(page, window.frame(), &changed) && (!force || !changed.empty());
  }
  if (window.show(page, now)) return true;
  if (force) return false;  // invalidation requires a full, visible frame
  // Most idle ticks: no pixels changed. Ask the renderer for the unambiguous
  // result. If this second attempt recovered a failed draw, present it too.
  nbt::ui::Area recovered = {};
  if (!renderer.render(page, window.frame(), &recovered)) return false;
  if (recovered.empty()) return true;
  renderer.invalidate();
  return window.show(page, now);
}

void apply_settings(const nbt::app::Lifecycle& lifecycle) {
  nbt::app::log_set_debug(!strcmp(lifecycle.settings().get("debug_log", "off"), "on"));
}

}  // namespace

int main(int argc, char** argv) {
  /* 1. The bridge: NBT Manager's descriptors, the launch mode, the settings,
   * the language and the theme. */
  nbt::app::log_init("methanol");
  nbt::app::Lifecycle lifecycle;
  const int started = lifecycle.init(argc, argv);
  if (started != 0) {
    nbt::app::log_info("startup: manager bridge initialization failed (%d)", started);
    return started;
  }
  nbt::app::log_install_crash_handlers();
  apply_settings(lifecycle);

  /* 2. The window on a user launch; a health check (after an install or an
   * update) has no screen and no input, and draws off screen. */
  nbt::ui::Window window;
  const nbt::ui::WindowConfig look = {"MEthanol (development)", 0, 0, false, NULL, 0};
  if (!window.open(lifecycle, look)) {
    nbt::app::log_info("startup: could not open dashboard framebuffer");
    return 1;
  }
  if (!planner_selfcheck()) {
    nbt::app::log_info("startup: blend arithmetic self-check failed");
    return 1;
  }

  nbt::ui::Page page;
  methanol::Dashboard dashboard = {"--", "--", "--", "--", "--", "--", "--", 0, -1, true};
  nbt::ui::Custom dashboard_view = {methanol::draw_dashboard, NULL, &dashboard, 1};
#if defined(ME_HOST_PREVIEW)
  methanol::Preview preview;
  bool settings_visible = false;
  preview.update_dashboard(dashboard);
  // The custom canvas extends above/below the SDK's built-in body rectangle.
  // Invalidate the full frame only when an input changes visible state.
  const auto draw_settings = [&]() {
    preview.render(page);
    window.renderer().invalidate();
  };
#endif
  page.custom = &dashboard_view;
  page.backdrop = nbt::ui::kBackdropDim;

  // The manager treats READY (and later heartbeats) as a successful launch.
  // Test the real locked dashboard, not an empty page or a placeholder frame.
  if (lifecycle.stopping()) return 0;
  if (!render_frame(window, page, nbt::app::monotonic_ms(), true)) {
    nbt::app::log_info("startup: first dashboard frame failed (%dx%d)", window.width(), window.height());
    return 1;
  }
  if (!window.has_window()) nbt::app::log_info("first frame %08x", window.frame().digest());
  if (lifecycle.stopping()) return 0;
  if (!lifecycle.send_ready()) {
    nbt::app::log_info("startup: manager did not accept READY");
    return 1;
  }
  nbt::app::log_info("ready, %dx%d, caps %s", window.width(), window.height(), lifecycle.bridge_caps());

  while (!lifecycle.stopping()) {
    const uint64_t now = nbt::app::monotonic_ms();
    window.poll(now);
    for (nbt::ui::NavEvent event; window.next(now, &event);) {
#if defined(ME_HOST_PREVIEW)
      using namespace nbt::ui;
      if (settings_visible && preview.edit(event)) {
        draw_settings();
        continue;
      }
      if (settings_visible && preview.navigate(event.key)) {
        page = Page();
        draw_settings();
        continue;
      }
      if (!settings_visible && preview.dashboard_event(event.key)) {
        preview.update_dashboard(dashboard);
        ++dashboard_view.key;
        window.renderer().invalidate();
        continue;
      }
      const bool open_custom = !settings_visible && event.key == kNavSelect && preview.preset_focus() == 5;
      const bool shortcut = !settings_visible && (event.key == kNavUp || event.key == kNavDown);
      if (event.key == kNavOption || open_custom || shortcut || (settings_visible && event.key == kNavBack)) {
        if (settings_visible && event.key == kNavBack && preview.up()) {
          page = Page();
          draw_settings();
          continue;
        }
        settings_visible = !settings_visible;
        page = Page();
        if (settings_visible) {
          if (shortcut) preview.open(event.key == kNavUp ? methanol::Preview::Live : methanol::Preview::Plan);
          else if (!open_custom) preview.open();
          draw_settings();
        } else {
          preview.update_dashboard(dashboard);
          ++dashboard_view.key;
          page.custom = &dashboard_view;
          page.backdrop = kBackdropDim;
          window.renderer().invalidate();
        }
        continue;
      }
#endif
#if defined(ME_HOST_PREVIEW)
      const size_t focus_before = page.focus;
#endif
      const nbt::ui::Action action = window.handle(page, event);
#if defined(ME_HOST_PREVIEW)
      if (settings_visible) {
        preview.focus(page.focus);
        if (action.kind == nbt::ui::Action::kChoose) {
          preview.select(action.index);
          page = Page();
          draw_settings();
        } else if (page.focus != focus_before) {
          draw_settings();
        }
      }
#endif
      if (action.kind == nbt::ui::Action::kQuit) {
        nbt::app::log_info("quit requested: closing");
        lifecycle.request_stop();
        break;
      }
    }

    if (lifecycle.stopping()) break;
    // SHOW repaints the existing page; it never enables vehicle controls.
    const bool show_requested = lifecycle.consume_show_requested();
    if (!render_frame(window, page, now, show_requested)) {
      nbt::app::log_info("dashboard repaint failed (%dx%d); stopping", window.width(), window.height());
      return 1;
    }
    if (show_requested) nbt::app::log_debug("SHOW: dashboard repainted");
    bool changed = false;
#if defined(ME_HOST_PREVIEW)
    lifecycle.tick(now, "Desktop preview", &changed);
#else
    lifecycle.tick(now, "Locked", &changed);
#endif
    if (changed) apply_settings(lifecycle);
    window.wait(1000);
  }

  // A clean end: status 0 when asked to stop.
  window.close();
  lifecycle.close_fds();
  return 0;
}
