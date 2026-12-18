// SPDX-License-Identifier: MPL-2.0
/* My App: the least an NBT Manager application does, on the NBT App SDK. It
 * opens its window and shows a page in NBT Manager's look (the SDK's UI kit:
 * the manager's theme, language and controls), sends its heartbeat and
 * status, follows its settings and stops when asked or on a long BACK hold.
 * Keep the order of main(); put the application where the comments say. */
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
#include "nbt/ui/kit_text.hpp"
#include "nbt/ui/window.hpp"

namespace {

bool planner_selfcheck() {
  // Synthetic smoke-test only; not a vehicle input or displayed fuel plan.
  const me_input in = {60, 20, 20, 30, 10, 85, 40};
  me_result result = {};
  const me_status status = me_calculate(&in, &result);
  const double lhs = result.gas * in.gas_pct + result.flex * in.flex_pct;
  return status == ME_OK && result.gas > 0 && result.flex > 0 &&
         lhs > 799.99 && lhs < 800.01;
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
  if (started != 0) return started;
  nbt::app::log_install_crash_handlers();
  apply_settings(lifecycle);

  /* 2. The window on a user launch; a health check (after an install or an
   * update) has no screen and no input, and draws off screen. */
  nbt::ui::Window window;
  const nbt::ui::WindowConfig look = {"MEthanol (development)", 0, 0, false, NULL, 0};
  if (!window.open(lifecycle, look)) return 1;

  /* 3. Load here what the application needs, also in a health check, so the
   * check covers it; then ready, within 5 seconds of the start. */
  nbt::app::log_info("ready, %dx%d, caps %s", window.width(), window.height(), lifecycle.bridge_caps());
  if (!planner_selfcheck()) return 1;
  if (!lifecycle.send_ready()) return 1;

  /* 4. The loop: input as actions, the application, the heartbeat with the
   * status line and the settings, the page drawn where it changed, then sleep
   * until input comes. A page (nbt/ui/page.hpp) holds a title, lines, a
   * list, a wait, a dialog: the SDK's docs/ui.md and the examples show them. */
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
        nbt::app::log_info("BACK held: closing");
        lifecycle.request_stop();
      }
    }

    bool changed = false;
#if defined(ME_HOST_PREVIEW)
    lifecycle.tick(now, "Desktop preview", &changed);
#else
    lifecycle.tick(now, "Locked", &changed);
#endif
    if (changed) apply_settings(lifecycle);
    (void)lifecycle.consume_show_requested();

    window.show(page, now);
    window.wait(1000);
  }

  /* 5. A clean end: status 0 when asked to stop. */
  window.close();
  lifecycle.close_fds();
  return 0;
}
