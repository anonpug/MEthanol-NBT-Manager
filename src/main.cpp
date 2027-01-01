// SPDX-License-Identifier: MPL-2.0
/* MEthanol's NBT Manager entry point. Check launches render the same first
 * dashboard as user launches without opening a screen or accepting input. */
#include <string.h>
#include <time.h>

#include "back_link.hpp"
#include "repaint.hpp"
#include "core/methanol_mix.h"
#include "dashboard.hpp"
#include "theme.hpp"
#if defined(ME_HOST_PREVIEW) && (defined(__arm__) || defined(__QNXNTO__))
#error "Synthetic preview must not be compiled for the vehicle"
#endif
#if defined(ME_HOST_PREVIEW)
#include <stdio.h>
#include "settings_ui.hpp"
typedef methanol::Preview PlannerView;  // desktop QA harness with synthetic data
#else
#include <errno.h>
#include "app_ui.hpp"
#include "input_wait.hpp"
#include "second_push.hpp"
typedef methanol::LiveUi PlannerView;  // fuel planner for the head unit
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

// True only for a frame the display took (src/repaint.hpp).
bool repaint(nbt::ui::Window& window, nbt::ui::Page& page, uint64_t now) {
  return methanol::repaint_frame<nbt::ui::Area>(window, page, now, nbt::app::kPixelsXrgb8888, methanol::Swap());
}

#if !defined(__arm__) && !defined(__QNXNTO__)
// The host window can be resized, even back to exactly the same size within
// one poll. Its SDK framebuffer was replaced; dimensions alone cannot tell.
struct ResizeObserver : methanol::BackLink {
  bool resized;
  explicit ResizeObserver(nbt::ui::Window& window) : methanol::BackLink(window), resized(false) {}
  void on_host_event(const nbt::app::HostEvent& event) override {
    if (event.type == nbt::app::HostEvent::kResize) resized = true;
  }
};
#endif

#if !defined(ME_HOST_PREVIEW)
bool rest(unsigned ms) {
  const timespec delay = {0, long(ms) * 1000000L};
  if (nanosleep(&delay, NULL) == 0 || errno == EINTR) return true;
  nbt::app::log_info("idle wait failed (%d); stopping", errno);
  return false;
}
#endif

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
  const bool check = lifecycle.is_check_mode();
#if !defined(ME_HOST_PREVIEW)
  // The Manager's health check deliberately has no surface. A user launch,
  // however, must not report a successful screen if no surface was granted.
  if (!check && (!lifecycle.is_user_mode() || !lifecycle.can_show() || lifecycle.surface_id() <= 0)) {
    nbt::app::log_info("startup: no granted Manager application surface");
    return 1;
  }
#endif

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
  bool needs_frame = false;
  PlannerView preview;
  bool settings_visible = false;
#if !defined(ME_HOST_PREVIEW)
  // Start from the Manager's accent setting; the in-app Appearance page can
  // still change it afterwards.
  uint32_t manager_accent = methanol::theme::from_id(lifecycle.settings().get("accent"));
  preview.apply_accent(manager_accent);
  // A user launch restores saved settings (an accent picked in the app wins
  // over Manager's setting) and reads the car's fuel level. A health check
  // touches neither the data folder nor car data.
  if (!check && lifecycle.is_user_mode()) preview.start();
#endif
  preview.update_dashboard(dashboard);
  // The custom canvas extends above/below the SDK's built-in body rectangle.
  // Invalidate the full frame only when an input changes visible state.
  const auto draw_settings = [&]() {
    preview.render(page);
    needs_frame = true;
  };
  page.custom = &dashboard_view;
  page.backdrop = nbt::ui::kBackdropDim;

  // The manager treats READY (and later heartbeats) as a successful launch.
  // Test the real locked dashboard, not an empty page or a placeholder frame.
  if (lifecycle.stopping()) return 0;
  // The display can refuse it for a moment, as later: tried again for as long
  // as the manager's READY deadline leaves room. A health check has no display.
  methanol::RefusedFrames starting(methanol::RefusedFrames::kStartTries);
  while (!repaint(window, page, nbt::app::monotonic_ms())) {
    if (check || !starting.wait(nbt::app::monotonic_ms())) {
      nbt::app::log_info("startup: first dashboard frame failed (%dx%d)", window.width(), window.height());
      return 1;
    }
    if (starting.first()) nbt::app::log_info("startup: the display refused the first frame; trying again");
    const timespec gap = {0, long(methanol::RefusedFrames::kGapMs) * 1000000L};
    nanosleep(&gap, NULL);  // cut short by a signal, it is only tried sooner
    if (lifecycle.stopping()) return 0;
  }
  preview.frame_presented();  // the fueling button a press now means
  // Digest the 2.34 MiB framebuffer only for diagnostic comparisons.
  if (check && nbt::app::log_debug_enabled())
    nbt::app::log_debug("first frame %08x", window.frame().digest());
  if (lifecycle.stopping()) return 0;
  if (!lifecycle.send_ready()) {
    nbt::app::log_info("startup: manager did not accept READY");
    return 1;
  }
  nbt::app::log_info("ready, %dx%d, caps %s", window.width(), window.height(), lifecycle.bridge_caps());

  // Health checks never handle SHOW or input. The first actual dashboard
  // passed; return the framebuffer and LVGL tree while keeping the lease
  // and the Manager's heartbeat. Only a real user launch needs a window.
  if (check) window.close();
#if !defined(__arm__) && !defined(__QNXNTO__)
  ResizeObserver back(window);
#else
  methanol::BackLink back(window);
#endif
  if (!check) window.observe(&back);

#if !defined(ME_HOST_PREVIEW)
  // The car's fuel level can change with no input (while fueling).
  uint64_t live_checked = 0;
  methanol::InputWait idle;
  methanol::SecondPush push;
  push.shown(nbt::app::monotonic_ms());
#endif
  methanol::RefusedFrames refused;
  for (;;) {
    const uint64_t now = nbt::app::monotonic_ms();
    bool changed = false;
#if defined(ME_HOST_PREVIEW)
    lifecycle.tick(now, "Desktop preview", &changed);
#else
    lifecycle.tick(now, "Fuel planner", &changed);
#endif
    // The runner may have stopped or the heartbeat pipe closed during tick.
    if (lifecycle.stopping()) break;
    if (changed) apply_settings(lifecycle);
    const bool show_requested = lifecycle.consume_show_requested();
    if (check) {
#if defined(ME_HOST_PREVIEW)
      window.wait(1000);
#else
      if (!rest(250)) return 1;  // only a heartbeat to keep
#endif
      continue;
    }

#if !defined(ME_HOST_PREVIEW)
    if (changed) {
      const uint32_t accent = methanol::theme::from_id(lifecycle.settings().get("accent"));
      if (accent != manager_accent && preview.apply_accent(accent)) {
        manager_accent = accent;
        if (settings_visible) draw_settings();
        else preview.update_dashboard(dashboard);
        needs_frame = true;
      }
    }
#endif
#if !defined(ME_HOST_PREVIEW)
    push.pass(now);
    if (show_requested) push.shown(now);
#endif
    window.poll(now);
#if !defined(__arm__) && !defined(__QNXNTO__)
    needs_frame = needs_frame || back.resized;
    back.resized = false;
#endif
    bool input = false;
    for (nbt::ui::NavEvent event; window.next(now, &event);) {
      using namespace nbt::ui;
      input = true;
#if !defined(ME_HOST_PREVIEW)
      if (event.key == kNavSelect && push.early(now)) continue;
#endif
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
        needs_frame = true;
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
          if (shortcut) preview.open(event.key == kNavUp ? PlannerView::Live : PlannerView::Plan);
          else if (!open_custom) preview.open();
          draw_settings();
        } else {
          preview.update_dashboard(dashboard);
          page.custom = &dashboard_view;
          page.backdrop = kBackdropDim;
          needs_frame = true;
        }
        continue;
      }
      const size_t focus_before = page.focus;
      const nbt::ui::Action action = window.handle(page, event);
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
#if defined(ME_HOST_PREVIEW)
      const bool leave = event.key == nbt::ui::kNavQuit;
#else
      // Settings handle their own BACK above. On the dashboard, a press of
      // BACK closes the app, whatever its length; a long hold closes it from anywhere.
      const bool leave = event.key == nbt::ui::kNavBack || event.key == nbt::ui::kNavQuit;
#endif
      if (leave) {
        nbt::app::log_info("%s: closing", event.key == nbt::ui::kNavBack ? "BACK tapped" : "quit requested");
        lifecycle.request_stop();
        return 0;  // Window and Lifecycle release their resources in order.
      }
    }

#if !defined(ME_HOST_PREVIEW)
    // About once a second: redraw only if the fuel level or plan changed
    // since the frame on screen was drawn.
    if (now - live_checked >= 1000) {
      live_checked = now;
      // live_changed() also polls the car and engine, so it always runs.
      if (preview.live_changed() && (!settings_visible || preview.page_needs_live_redraw())) {
        if (settings_visible) draw_settings();
        else { preview.update_dashboard(dashboard); needs_frame = true; }
      }
      preview.update_phone();
    }
#endif
    // A heartbeat, debug setting or ignored knob movement is not a frame.
    // Multiple edits/SHOW in a single batch cost at most one full repaint.
    if (needs_frame || show_requested || refused.due(now)) {
      if (lifecycle.stopping()) break;
      if (repaint(window, page, now)) {
        refused.shown();
        if (!settings_visible) preview.frame_presented();  // the fueling button a press now means
        else preview.settings_presented();               // a warning on a settings page now seen
      } else if (!refused.wait(now)) {
        nbt::app::log_info("dashboard repaint failed (%dx%d); stopping", window.width(), window.height());
        return 1;
      } else if (refused.first()) {
        nbt::app::log_info("the display refused a frame; trying again");
      }
      // What is on screen is older than what a press would act on.
      if (refused.waiting()) preview.frame_refused();
    }
    needs_frame = false;
    if (show_requested && !refused.waiting()) nbt::app::log_debug("SHOW: dashboard repainted");
#if defined(ME_HOST_PREVIEW)
    (void)input;
    window.wait(1000);
#else
    if (idle.nap(input)) {
      if (!rest(methanol::InputWait::kNapMs)) return 1;
    } else {
      const uint64_t start = nbt::app::monotonic_ms();
      window.wait(methanol::InputWait::kWaitMs);
      idle.waited(start, nbt::app::monotonic_ms());
    }
#endif
  }

  // A clean end: status 0 when asked to stop.
  window.close();
  lifecycle.close_fds();
  return 0;
}
