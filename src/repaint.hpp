// SPDX-License-Identifier: MPL-2.0
// A repaint that reports true only for a frame the display took.
#pragma once
#include <stdint.h>

namespace methanol {

// Both app pages are static, custom canvases that draw outside the SDK body.
// Only call this for a real change; invalidation then makes the result
// unambiguous (Window::show returns false for an unchanged page too).
//
// On the original NBT (video().cpu_only()) the SDK's Window::show posts the
// CPU-drawn frame but ignores the display's answer (SDK v0.22.0 ui/window.cpp,
// present_cpu). There the frame just drawn is posted again and that answer
// counts, so a frame the display refused never earns READY or a "shown"
// receipt. Window is nbt::ui::Window in the app and a fake in the tests.
template <class Area, class Window, class Page, class Pixels>
bool repaint_frame(Window& window, Page& page, uint64_t now, Pixels layout) {
  window.renderer().invalidate();
  if (!window.has_window()) {
    Area changed = {};
    return window.renderer().render(page, window.frame(), &changed) && !changed.empty();
  }
  if (!window.show(page, now)) return false;
  if (!window.video().cpu_only()) return true;  // the GPU path reports the display's answer itself
  return window.video().present_pixels(window.frame().pixels, static_cast<int>(window.frame().width),
                                       static_cast<int>(window.frame().height), window.frame().stride, layout);
}

}  // namespace methanol
