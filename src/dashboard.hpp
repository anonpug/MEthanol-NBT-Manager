// SPDX-License-Identifier: MPL-2.0
#ifndef METHANOL_DASHBOARD_HPP
#define METHANOL_DASHBOARD_HPP
#include "theme.hpp"
#include "nbt/ui/draw.hpp"
#include "nbt/ui/renderer.hpp"

namespace methanol {
struct Dashboard {
  const char* ethanol;
  const char* remaining;
  const char* target;
  const char* capacity;
  const char* flex;
  const char* gas;
  const char* total;
  int ticks;
  int selected;
  bool locked;  // No active view: blank readings, presets disabled.
  uint32_t accent;
  int focus;
  const char* planned;
  bool plan_locked;  // Frozen estimate; independent current readings may still change.
  const char* info;
  const char* flex_label;
  const char* gas_label;
  const char* footer;  // vehicle footer status; NULL keeps the default text
  // The fifth button: NULL keeps the E85 preset (desktop harness); the car
  // shows its fueling button there, highlighted while a plan is held.
  const char* fuel_button;
  bool fuel_active;
  // Why there is nothing to add (car only): shown in the ADD FUEL panel in
  // place of the amounts. NULL draws the amounts (or their dashes).
  const char* reason;
  const char* reason_detail;
  // The four target buttons' labels (car: the driver's own); NULL keeps E30..E60.
  const char* buttons[4];
  const char* range;  // Blend uncertainty: a second line under the target; NULL when off
  Dashboard(const char* e, const char* r, const char* t, const char* c, const char* f,
            const char* g, const char* total_text, int marks, int picked, bool closed)
      : ethanol(e), remaining(r), target(t), capacity(c), flex(f), gas(g), total(total_text),
        ticks(marks), selected(picked), locked(closed), accent(theme::DefaultAccent), focus(-1), planned(NULL),
        plan_locked(false), info(NULL), flex_label("FLEX FUEL"), gas_label("GASOLINE"), footer(NULL),
        fuel_button(NULL), fuel_active(false), reason(NULL), reason_detail(NULL), buttons{NULL, NULL, NULL, NULL}, range(NULL) {}
};

// The original NBT (x86) hands OPTION and MENU to iDrive, so there the Custom
// button opens the fuel settings and BACK leaves them; the NBT Evo keeps OPTION.
#if defined(__QNXNTO__) && defined(__X86__)
#define ME_SETTINGS_KEY "Custom"
#define ME_DASHBOARD_KEY "BACK"
#else
#define ME_SETTINGS_KEY "OPTION"
#define ME_DASHBOARD_KEY "OPTION"
#endif

namespace dash_art {
static const uint32_t border = 0x3f484f, cyan = 0x74cdef;
struct Bounds { int x, y, w, h; };
constexpr Bounds logo = {36, 14, 26, 26}, gauge = {120, 96, 216, 184};

inline double scale_for(int32_t w, int32_t h) {
  const double sx = w / 1280.0, sy = h / 480.0;
  return sx < sy ? sx : sy;
}

// Compact panels have enough rows but cannot fit a wide panel's fonts.
// Keep a uniform x/art scale and give rows and panel backgrounds the full height.
inline bool narrow(int32_t w, int32_t h) {
  return w >= h && w*10 < h*24;
}
inline nbt::ui::Fonts layout_fonts(bool compact, const nbt::ui::Fonts& fallback) {
  if (!compact) return fallback;
  const nbt::ui::Fonts sm = nbt::ui::fonts(nbt::ui::language(), 1);
  const nbt::ui::Fonts lg = nbt::ui::fonts(nbt::ui::language(), 2);
  nbt::ui::Fonts out = sm;
  out.line = sm.item; out.item = sm.title; out.title = lg.item;
  return out;
}

// Two bounded paint objects replace the logo pieces and 126 gauge dots.
// Use LVGL's native (anti-aliased) fill, not a bitmap or a second framebuffer.
// Both fills respect the renderer's clips and keep their original stacking order.
inline void paint(lv_event_t* e) {
  lv_obj_t* obj = lv_event_get_current_target_obj(e);
  lv_layer_t* layer = lv_event_get_layer(e);
  const uint8_t* ticks = static_cast<const uint8_t*>(lv_event_get_user_data(e));  // null = logo
  lv_display_t* display = lv_obj_get_display(obj);
  const double scale = scale_for(lv_display_get_horizontal_resolution(display),
                                 lv_display_get_vertical_resolution(display));
  const auto px = [scale](double v) { return int32_t(v * scale + 0.5); };
  lv_area_t area;
  lv_obj_get_coords(obj, &area);
  const Bounds& b = ticks ? gauge : logo;
  const int32_t ox = area.x1 - px(b.x), oy = area.y1 - px(b.y);
  lv_draw_fill_dsc_t fill;
  lv_draw_fill_dsc_init(&fill);
  fill.base.obj = obj;
  const auto draw = [&](double x, double y, int w, int h) {
    lv_area_t a = {ox + px(x), oy + px(y), ox + px(x + w) - 1, oy + px(y + h) - 1};
    if (a.x2 >= a.x1 && a.y2 >= a.y1) lv_draw_fill(layer, &fill, &a);
  };
  if (!ticks) {
    // The app icon's tile and "E", in its orange whatever the accent.
    fill.color = lv_color_hex(0xff5500);
    fill.radius = px(5);
    draw(36, 14, 26, 26);
    fill.color = lv_color_hex(0xffffff);
    fill.radius = 0;
    draw(43, 19, 4, 16);
    draw(43, 19, 12, 3); draw(43, 25.5, 10, 3); draw(43, 32, 12, 3);
    return;
  }
  // Start at 135 degrees. Rotate once per mark by 270/41 degrees instead of
  // evaluating two transcendental functions per mark on each dashboard redraw.
  const double dc = 0.993402089759675, ds = 0.11468342539840043;
  double c = -0.7071067811865476, s = 0.7071067811865476;
  fill.radius = px(1);
  for (int i = 0; i < 42; ++i) {
    fill.color = lv_color_hex(i < *ticks ? cyan : border);
    for (int r = 89; r <= 101; r += 6) draw(225.0 + r * c, 200.0 + r * s, 5, 5);
    const double next_c = c * dc - s * ds;
    s = s * dc + c * ds;
    c = next_c;
  }
}

inline bool add(lv_obj_t* screen, int x, int y, int w, int h, int marks) {
  if (w < 1 || h < 1) return true;  // Scaled to nothing.
  lv_obj_t* obj = nbt::ui::draw::box(screen, x, y, w, h, 0, LV_OPA_TRANSP, 0);
  if (!obj) return false;
  lv_obj_set_clickable(obj, false);
  lv_obj_set_scrollable(obj, false);
  // LVGL retains draw callbacks between refreshes. A stable, read-only count
  // avoids borrowing Dashboard (which may be temporary) or allocating per draw.
  static uint8_t counts[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13,
      14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30,
      31, 32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42};
  return lv_obj_add_event_cb(obj, paint, LV_EVENT_DRAW_MAIN,
                             marks < 0 ? NULL : &counts[marks > 42 ? 42 : marks]) != NULL;
}
}  // namespace dash_art

inline int draw_dashboard(void* context, const nbt::ui::DrawContext& where) {
  using namespace nbt::ui;
  const Dashboard& d = *static_cast<const Dashboard*>(context);
  // The renderer bounds describe its content area, not the framebuffer. In
  // particular bottom can move if a hint exists. Use the LVGL screen size.
  lv_display_t* display = lv_obj_get_display(where.screen);
  if (!display) return -1;
  const int32_t width = lv_display_get_horizontal_resolution(display);
  const int32_t height = lv_display_get_vertical_resolution(display);
  if (width <= 0 || height <= 0) return -1;
  const double scale = dash_art::scale_for(width, height);
  const bool compact = dash_art::narrow(width, height);
  const double yscale = compact ? height / 480.0 : scale;
  const Fonts ff = dash_art::layout_fonts(compact, where.fonts);
  const int32_t offset_x = (width - int32_t(1280 * scale)) / 2;
  const int32_t offset_y = (height - int32_t(480 * yscale)) / 2;
  const uint32_t bg = 0x0d1013, panel = 0x1a1f23, border = dash_art::border, white = 0xeff3f7,
                 muted = 0xa6b0b9, cyan = dash_art::cyan;
  bool ok = true;
  const auto px = [&](double value) -> int32_t { return int32_t(value * scale + 0.5); };
  const auto py = [&](double value) -> int32_t { return int32_t(value * yscale + 0.5); };
  const auto rect = [&](double x, double y, double w, double h, uint32_t color, int radius) {
    const int32_t sw = px(x + w) - px(x), sh = py(y + h) - py(y);
    if (sw < 1 || sh < 1) return;
    ok = draw::box(where.screen, offset_x + px(x), offset_y + py(y), sw, sh,
                   color, LV_OPA_COVER, px(radius)) != NULL && ok;
  };
  const auto outlined = [&](int x, int y, int w, int h, uint32_t fill, uint32_t stroke, int edge) {
    rect(x, y, w, h, stroke, 5);
    rect(x + edge, y + edge, w - 2 * edge, h - 2 * edge, fill, 4);
  };
  const auto text_px = [&](int x, int y, int32_t width_px, const char* value, const lv_font_t* font,
                           uint32_t color, lv_text_align_t align) {
    lv_obj_t* label = draw::label(where.screen, value, font, color, offset_x + px(x),
                                  offset_y + py(y) - lv_font_get_line_height(font) / 2, width_px);
    if (label) lv_obj_set_style_text_align(label, align, 0);
    else ok = false;
  };
  const auto text = [&](int x, int y, int w, const char* value, const lv_font_t* font,
                        uint32_t color, lv_text_align_t align) {
    text_px(x, y, px(w), value, font, color, align);
  };

  // Adapt the original 1280x480 native generator's canvas, panels and preset geometry.
  ok = draw::box(where.screen, 0, 0, width, height, bg, LV_OPA_COVER, 0) != NULL;
  outlined(36, 56, 384, 304, panel, border, 2);
  outlined(435, 56, 395, 304, panel, border, 2);
  outlined(845, 56, 399, 304, panel, border, 2);
  outlined(475, 115, 315, 154, 0x22282c, border, 2);
  const auto art = [&](const dash_art::Bounds& b, int marks) {
    ok = dash_art::add(where.screen, offset_x + px(b.x), offset_y + (compact ? py(b.y + b.h * 0.5) - px(b.h * 0.5) : px(b.y)),
                       px(b.x + b.w) - px(b.x), px(b.y + b.h) - px(b.y), marks) && ok;
  };
  art(dash_art::logo, -1);
  text(74, 27, 440, "MEthanol", ff.item, white, LV_TEXT_ALIGN_LEFT);
  // Let the source/mode line use more of the empty space after the wordmark.
  // Keep the previous pixel-rounded right edge, including at fractional scales.
  if (d.info) {
    const int start = 360;
    const int32_t status_width = px(530) + px(714) - px(start);
    text_px(start, 27, status_width, d.info, ff.line, muted, LV_TEXT_ALIGN_RIGHT);
  }
  // Always show the selected accent, even when the car dashboard is locked.
  // Measurement and locked-status colors retain their separate meanings.
  rect(36, 51, 128, 2, d.accent, 0);
  rect(164, 51, 1080, 2, border, 0);
  text(36, 82, 384, "CURRENT ETHANOL", ff.line, muted, LV_TEXT_ALIGN_CENTER);
  text(435, 82, 395, d.planned ? "REQUESTED BLEND" : "TARGET BLEND", ff.line, muted, LV_TEXT_ALIGN_CENTER);
  text(845, 82, 399, "ADD FUEL", ff.line, muted, LV_TEXT_ALIGN_CENTER);
  art(dash_art::gauge, d.ticks < 0 ? 0 : d.ticks);
  text(86, 202, 284, d.ethanol, ff.title, white, LV_TEXT_ALIGN_CENTER);
  text(36, 293, 384, "EST. FUEL REMAINING", ff.line, muted, LV_TEXT_ALIGN_CENTER);
  text(36, 327, 384, d.remaining, ff.item, white, LV_TEXT_ALIGN_CENTER);
  text(475, 192, 315, d.target, ff.title, white, LV_TEXT_ALIGN_CENTER);
  if (d.range) text(475, 240, 315, d.range, ff.line, muted, LV_TEXT_ALIGN_CENTER);
  if (d.planned) text(475, d.range ? 143 : 240, 315, d.planned, ff.line, muted, LV_TEXT_ALIGN_CENTER);
  text(435, 293, 395, "TANK CAPACITY", ff.line, muted, LV_TEXT_ALIGN_CENTER);
  text(435, 327, 395, d.capacity, ff.item, white, LV_TEXT_ALIGN_CENTER);
  if (d.reason) {
    text(compact ? 850 : 860, 190, compact ? 389 : 369, d.reason, ff.item, white, LV_TEXT_ALIGN_CENTER);
    if (d.reason_detail) text(860, 236, 369, d.reason_detail, ff.line, muted, LV_TEXT_ALIGN_CENTER);
  } else {
    text(870, 120, 347, d.flex_label, ff.line, muted, LV_TEXT_ALIGN_LEFT);
    text(870, 162, 347, d.flex, ff.title, cyan, LV_TEXT_ALIGN_RIGHT);
    rect(870, 197, 348, 2, border, 0);
    text(870, 219, 347, d.gas_label, ff.line, muted, LV_TEXT_ALIGN_LEFT);
    text(870, 261, 347, d.gas, ff.title, white, LV_TEXT_ALIGN_RIGHT);
    rect(870, 296, 348, 2, border, 0);
    text(870, 327, 200, "TOTAL ADD", ff.line, muted, LV_TEXT_ALIGN_LEFT);
    text(1070, 327, 147, d.total, ff.line, white, LV_TEXT_ALIGN_RIGHT);
  }
  static const char* const presets[] = {"E30","E40","E50","E60","E85","Custom"};
  for (int i = 0; i < 6; ++i) {
    const int x = 36 + 203 * i;
    const bool disabled = d.locked || d.plan_locked;
    const bool fuel = i == 4 && d.fuel_button;
    const bool lit = fuel ? d.fuel_active : i == d.selected;
    outlined(x, 369, 192, 55, 0x23292e, !disabled && lit ? d.accent : border, 2);
    if (!disabled && i == d.focus) {
      rect(x + 4, 373, 184, 47, cyan, 4);
      rect(x + 7, 376, 178, 41, 0x23292e, 3);
    }
    const char* label = fuel ? d.fuel_button : i < 4 && d.buttons[i] ? d.buttons[i] : presets[i];
    text(x, 396, 192, label, ff.item, disabled ? muted : (lit ? d.accent : white),
         LV_TEXT_ALIGN_CENTER);
  }
  rect(0, 433, 1280, 2, border, 0);
#if defined(ME_HOST_PREVIEW)
  text(36, 457, 690, d.plan_locked ? "Desktop preview only  |  Plan locked" : "Desktop preview only",
       ff.line, d.plan_locked ? d.accent : muted, LV_TEXT_ALIGN_LEFT);
  text(740, 457, 504, d.plan_locked ? "OPTION: VERIFY OR RESET" : "OPTION: FUEL SETTINGS",
       ff.line, muted, LV_TEXT_ALIGN_RIGHT);
#else
  text(36, 457, 690, d.plan_locked ? "Manual fuel inputs  |  Plan locked" : d.footer ? d.footer : "Manual fuel inputs",
       ff.line, d.plan_locked ? d.accent : muted, LV_TEXT_ALIGN_LEFT);
  text(740, 457, 504, d.plan_locked ? ME_SETTINGS_KEY ": verify or reset" : "BACK: close  |  " ME_SETTINGS_KEY ": settings",
       ff.line, muted, LV_TEXT_ALIGN_RIGHT);
#endif
  return ok ? 0 : -1;
}
}  // namespace methanol
#endif
