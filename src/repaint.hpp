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

// On the original NBT a display can refuse a frame for a moment (its window
// hidden for the reversing camera, say). The app keeps running and posts the
// frame again a few times a second, and gives up only when kTries in a row,
// each at least kGapMs after the last, were refused. A paused app's time
// doesn't count: only tries do.
class RefusedFrames {
 public:
  static const uint64_t kGapMs = 250;
  static const unsigned kTries = 40;  // about 10 s
  // After a refused frame: false once it's time to give up.
  bool wait(uint64_t now) {
    if (!tries_ || now - last_ >= kGapMs) { ++tries_; last_ = now; }
    return tries_ < kTries;
  }
  bool due(uint64_t now) const { return tries_ && now - last_ >= kGapMs; }
  bool waiting() const { return tries_ != 0; }
  bool first() const { return tries_ == 1; }
  void shown() { tries_ = 0; }

 private:
  unsigned tries_ = 0;
  uint64_t last_ = 0;
};

}  // namespace methanol
