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
#include "planner.hpp"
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

#if defined(ME_HOST_PREVIEW)
// Compile-time desktop-only view. Target module has no edit handlers and no
// runtime flag, CLI option, or mock signal that can turn this view on.
class Preview {
 public:
  void render(nbt::ui::Page& page) {
    static const char* labels[] = {"Tank capacity (L)", "Fuel remaining (L)", "Current ethanol (%)",
                                  "Target ethanol (%)", "Gas ethanol (%)", "Flex fuel ethanol (%)",
                                  "Final fuel volume (L)"};
    rows.clear();
    for (unsigned i = 0; i < methanol::Fields; ++i) {
      char value[16];
      snprintf(value, sizeof(value), "%d", model.values[i]);
      rows.add(labels[i], nbt::ui::kItemEntry, value,
               int(i) == model.editing ? nbt::ui::kItemPicked : 0);
    }
    page.items = &rows;
    page.line_count = 0;
    page.add_line("Desktop preview only. Not for fueling.");
    me_result result = {};
    const me_status status = model.calculate(&result);
    if (status == ME_OK) {
      snprintf(output, sizeof(output), "Add %.2f L gas + %.2f L flex fuel",
               result.gas, result.flex);
      page.add_line(output);
    } else if (status == ME_UNREACHABLE) {
      snprintf(output, sizeof(output), "Unreachable. Available: E%.1f to E%.1f",
               result.min_pct, result.max_pct);
      page.add_line(output);
    } else {
      page.add_line(status == ME_NO_ROOM ? "No room at entered final volume" :
                                          "Check tank, fuel volumes and ethanol inputs");
    }
    page.hint = model.editing < 0 ? "Turn: choose   Press: edit   Hold BACK: exit" :
                                   "Turn: change   Press: confirm   BACK: cancel";
  }
  bool edit(const nbt::ui::NavEvent& event) {
    if (model.editing < 0) return false;
    switch (event.key) {
      case nbt::ui::kNavPrev: case nbt::ui::kNavUp: case nbt::ui::kNavLeft:
        model.step(-1);
        break;
      case nbt::ui::kNavNext: case nbt::ui::kNavDown: case nbt::ui::kNavRight:
        model.step(1);
        break;
      case nbt::ui::kNavSelect:
        model.finish(true);
        break;
      case nbt::ui::kNavBack:
        model.finish(false);
        break;
      case nbt::ui::kNavQuit:
        model.finish(false);
        return false;
      default:
        break;
    }
    return true;
  }
  void update_dashboard(methanol::Dashboard& d) {
    snprintf(dash_values[0], sizeof(dash_values[0]), "E%d", model.values[methanol::Current]);
    snprintf(dash_values[1], sizeof(dash_values[1]), "%d L", model.values[methanol::Remaining]);
    snprintf(dash_values[2], sizeof(dash_values[2]), "E%d", model.values[methanol::Target]);
    snprintf(dash_values[3], sizeof(dash_values[3]), "%d L", model.values[methanol::Capacity]);
    me_result fuel = {};
    if (model.calculate(&fuel) == ME_OK) {
      snprintf(dash_values[4], sizeof(dash_values[4]), "%.2f L", fuel.flex);
      snprintf(dash_values[5], sizeof(dash_values[5]), "%.2f L", fuel.gas);
      snprintf(dash_values[6], sizeof(dash_values[6]), "%.2f L", fuel.flex + fuel.gas);
    } else {
      for (unsigned i = 4; i < 7; ++i) strcpy(dash_values[i], "--");
    }
    static const int presets[] = {30,40,50,60,85};
    int selected = 5;
    for (int i = 0; i < 5; ++i)
      if (presets[i] == model.values[methanol::Target]) selected = i;
    d = {dash_values[0], dash_values[1], dash_values[2], dash_values[3], dash_values[4],
         dash_values[5], dash_values[6], (model.values[methanol::Current] * 42 + 50) / 100,
         selected, false};
  }
  void select(size_t i) {
    if (i < methanol::Fields) model.begin(static_cast<unsigned>(i));
  }
 private:
  methanol::Planner model;
  nbt::ui::ItemList<methanol::Fields> rows;
  char output[112];
  char dash_values[7][24];
};
#endif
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
  Preview preview;
  bool settings_visible = false;
  preview.update_dashboard(dashboard);
#endif
  page.custom = &dashboard_view;
  page.backdrop = nbt::ui::kBackdropDim;
  while (!lifecycle.stopping()) {
    const uint64_t now = nbt::app::monotonic_ms();
    window.poll(now);
    for (nbt::ui::NavEvent event; window.next(now, &event);) {
#if defined(ME_HOST_PREVIEW)
      if (settings_visible && preview.edit(event)) continue;
      if (event.key == nbt::ui::kNavOption || (settings_visible && event.key == nbt::ui::kNavBack)) {
        settings_visible = !settings_visible;
        page = nbt::ui::Page();
        if (settings_visible) {
          page.title = "MEthanol";
          preview.render(page);
        } else {
          preview.update_dashboard(dashboard);
          ++dashboard_view.key;
          page.custom = &dashboard_view;
          page.backdrop = nbt::ui::kBackdropDim;
        }
        continue;
      }
#endif
      const nbt::ui::Action action = window.handle(page, event);
#if defined(ME_HOST_PREVIEW)
      if (settings_visible && action.kind == nbt::ui::Action::kChoose) preview.select(action.index);
#endif
      if (action.kind == nbt::ui::Action::kQuit) {
        nbt::app::log_info("BACK held: closing");
        lifecycle.request_stop();
      }
    }

    bool changed = false;
#if defined(ME_HOST_PREVIEW)
    if (settings_visible) preview.render(page);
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
