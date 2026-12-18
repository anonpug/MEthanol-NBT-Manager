// SPDX-License-Identifier: MPL-2.0
#ifndef METHANOL_DASHBOARD_HPP
#define METHANOL_DASHBOARD_HPP
#include <math.h>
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
  bool locked;  // The target has no verified vehicle context.
  uint32_t accent;
  int focus;
  const char* planned;
  bool plan_locked;  // Frozen estimate; independent current readings may still change.
  const char* info;
  const char* flex_label;
  const char* gas_label;
  Dashboard(const char* e, const char* r, const char* t, const char* c, const char* f,
            const char* g, const char* total_text, int marks, int picked, bool closed)
      : ethanol(e), remaining(r), target(t), capacity(c), flex(f), gas(g), total(total_text),
        ticks(marks), selected(picked), locked(closed), accent(0xffae63), focus(-1), planned(NULL),
        plan_locked(false), info(NULL), flex_label("FLEX FUEL"), gas_label("GASOLINE") {}
};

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
  const double scale_x = width / 1280.0, scale_y = height / 480.0;
  const double scale = scale_x < scale_y ? scale_x : scale_y;
  const int32_t offset_x = (width - int32_t(1280 * scale)) / 2;
  const int32_t offset_y = (height - int32_t(480 * scale)) / 2;
  const uint32_t bg = 0x0d1013, panel = 0x1a1f23, border = 0x3f484f, white = 0xeff3f7,
                 muted = 0xa6b0b9, cyan = 0x74cdef, orange = 0xffa84c;
  const uint32_t selection = d.accent == 0xffae63 ? orange : d.accent;
  bool ok = true;
  const auto px = [&](double value) -> int32_t { return int32_t(value * scale + 0.5); };
  const auto rect = [&](double x, double y, double w, double h, uint32_t color, int radius) {
    const int32_t sw = px(x + w) - px(x), sh = px(y + h) - px(y);
    if (sw < 1 || sh < 1) return;
    ok = draw::box(where.screen, offset_x + px(x), offset_y + px(y), sw, sh,
                   color, LV_OPA_COVER, px(radius)) != NULL && ok;
  };
  const auto outlined = [&](int x, int y, int w, int h, uint32_t fill, uint32_t stroke, int edge) {
    rect(x, y, w, h, stroke, 5);
    rect(x + edge, y + edge, w - 2 * edge, h - 2 * edge, fill, 4);
  };
  const auto text = [&](int x, int y, int w, const char* value, const lv_font_t* font,
                        uint32_t color, lv_text_align_t align) {
    lv_obj_t* label = draw::label(where.screen, value, font, color, offset_x + px(x),
                                  offset_y + px(y) - lv_font_get_line_height(font) / 2, px(w));
    if (label) lv_obj_set_style_text_align(label, align, 0);
    else ok = false;
  };

  // Adapt the original 1280x480 native generator's canvas, panels and preset geometry.
  ok = draw::box(where.screen, 0, 0, width, height, bg, LV_OPA_COVER, 0) != NULL;
  outlined(36, 56, 384, 304, panel, border, 2);
  outlined(435, 56, 395, 304, panel, border, 2);
  outlined(845, 56, 399, 304, panel, border, 2);
  outlined(475, 115, 315, 154, 0x22282c, border, 2);
  static const uint32_t stripes[] = {0x63b8ed, 0x18539a, 0xed3638};
  for (int i = 0; i < 3; ++i)
    for (int row = 0; row < 24; row += 2)
      rect(49 + 15 * i - row / 2, 14 + row, 11, 2, stripes[i], 0);
  text(100, 27, 440, "MEthanol", where.fonts.item, white, LV_TEXT_ALIGN_LEFT);
  if (d.info) text(530, 27, 714, d.info, where.fonts.line, muted, LV_TEXT_ALIGN_RIGHT);
  rect(36, 51, 1208, 2, border, 0);
  text(36, 82, 384, "CURRENT ETHANOL", where.fonts.line, muted, LV_TEXT_ALIGN_CENTER);
  text(435, 82, 395, d.planned ? "REQUESTED BLEND" : "TARGET BLEND", where.fonts.line, muted, LV_TEXT_ALIGN_CENTER);
  text(845, 82, 399, "ADD FUEL", where.fonts.line, muted, LV_TEXT_ALIGN_CENTER);
  for (int i = 0; i < 42; ++i) {
    const double a = (135.0 + i * 270.0 / 41.0) * 3.141592653589793 / 180.0;
    const double c = cos(a), s = sin(a);
    // A radial tick is three adjoining, scaled dots; keeps the native 42 marks.
    for (int r = 89; r <= 101; r += 6)
      rect(225.0 + r * c, 200.0 + r * s, 5, 5, i < d.ticks ? cyan : border, 1);
  }
  text(86, 202, 284, d.ethanol, where.fonts.title, white, LV_TEXT_ALIGN_CENTER);
  text(36, 293, 384, "EST. FUEL REMAINING", where.fonts.line, muted, LV_TEXT_ALIGN_CENTER);
  text(36, 327, 384, d.remaining, where.fonts.item, white, LV_TEXT_ALIGN_CENTER);
  text(475, 192, 315, d.target, where.fonts.title, white, LV_TEXT_ALIGN_CENTER);
  if (d.planned) text(475, 240, 315, d.planned, where.fonts.line, muted, LV_TEXT_ALIGN_CENTER);
  text(435, 308, 395, "TANK CAPACITY", where.fonts.line, muted, LV_TEXT_ALIGN_CENTER);
  text(435, 337, 395, d.capacity, where.fonts.line, white, LV_TEXT_ALIGN_CENTER);
  text(870, 118, 347, d.flex_label, where.fonts.line, muted, LV_TEXT_ALIGN_LEFT);
  text(870, 163, 347, d.flex, where.fonts.title, cyan, LV_TEXT_ALIGN_RIGHT);
  rect(870, 204, 348, 2, border, 0);
  text(870, 226, 347, d.gas_label, where.fonts.line, muted, LV_TEXT_ALIGN_LEFT);
  text(870, 264, 347, d.gas, where.fonts.title, white, LV_TEXT_ALIGN_RIGHT);
  text(870, 333, 200, "TOTAL ADD", where.fonts.line, muted, LV_TEXT_ALIGN_LEFT);
  text(1070, 333, 147, d.total, where.fonts.line, white, LV_TEXT_ALIGN_RIGHT);
  static const char* const presets[] = {"E30","E40","E50","E60","E85","Custom"};
  for (int i = 0; i < 6; ++i) {
    const int x = 36 + 203 * i;
    const bool disabled = d.locked || d.plan_locked;
    outlined(x, 374, 192, 47, 0x23292e, !disabled && i == d.selected ? selection : border, 2);
    if (!disabled && i == d.focus) {
      rect(x + 4, 378, 184, 39, cyan, 4);
      rect(x + 7, 381, 178, 33, 0x23292e, 3);
    }
    text(x, 398, 192, presets[i], where.fonts.item, disabled ? muted : (i == d.selected ? d.accent : white), LV_TEXT_ALIGN_CENTER);
  }
  rect(0, 433, 1280, 2, border, 0);
#if defined(ME_HOST_PREVIEW)
  text(36, 457, 690, d.plan_locked ? "Desktop preview only  |  Plan locked" : "Desktop preview only",
       where.fonts.line, d.plan_locked ? d.accent : muted, LV_TEXT_ALIGN_LEFT);
  text(740, 457, 504, d.plan_locked ? "OPTION: VERIFY OR RESET" : "OPTION: FUEL SETTINGS",
       where.fonts.line, muted, LV_TEXT_ALIGN_RIGHT);
#else
  text(36, 457, 690, "Development build: controls locked", where.fonts.line, orange,
       LV_TEXT_ALIGN_LEFT);
  text(740, 457, 504, "Park and zero speed not verified", where.fonts.line, muted,
       LV_TEXT_ALIGN_RIGHT);
#endif
  return ok ? 0 : -1;
}
}  // namespace methanol
#endif
