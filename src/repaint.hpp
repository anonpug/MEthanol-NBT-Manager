// SPDX-License-Identifier: MPL-2.0
// A repaint that reports true only for a frame the display took.
#pragma once
#include <stdint.h>

namespace methanol {

// What the display answered to the last frame the GPU path swapped. The SDK's
// Window::show ignores eglSwapBuffers' answer (v0.22.0 src/video_egl.cpp), so
// the NBT Evo program keeps it at the link (src/swap_result.c). Builds without
// that count every swap as taken, as before.
struct AnySwap {
  void clear() {}
  bool took() const { return true; }
};
#if defined(ME_SWAP_RESULT)
extern "C" void me_swap_clear(void);
extern "C" int me_swap_took(void);
struct RealSwap {
  void clear() { me_swap_clear(); }
  bool took() const { return me_swap_took() != 0; }
};
typedef RealSwap Swap;
#else
typedef AnySwap Swap;
#endif

// Both app pages are static, custom canvases that draw outside the SDK body.
// Only call this for a real change; invalidation then makes the result
// unambiguous (Window::show returns false for an unchanged page too).
//
// On the original NBT (video().cpu_only()) the SDK's Window::show posts the
// CPU-drawn frame but ignores the display's answer too (ui/window.cpp,
// present_cpu). There the frame is drawn here as Window::show does it and
// posted once, and that answer counts: a frame the display refused never
// earns READY or a "shown" receipt. Window is nbt::ui::Window in the app and
// a fake in the tests.
template <class Area, class Window, class Page, class Pixels, class SwapResult>
bool repaint_frame(Window& window, Page& page, uint64_t now, Pixels layout, SwapResult swap) {
  window.renderer().invalidate();
  const bool on_screen = window.has_window();
  if (on_screen && !window.video().cpu_only()) {
    swap.clear();
    return window.show(page, now) && swap.took();
  }
  if (on_screen) window.renderer().animate(page, now);
  Area changed = {};
  if (!window.renderer().render(page, window.frame(), &changed) || changed.empty()) return false;
  if (!on_screen) return true;
  // A finger's travel per row, the slack and BACK's swipe, as Window::draw.
  window.nav().configure_touch(window.renderer().row_height(), window.height() / 20, window.width() / 4, 1000);
  return window.video().present_pixels(window.frame().pixels, static_cast<int>(window.frame().width),
                                       static_cast<int>(window.frame().height), window.frame().stride, layout);
}

// A display can refuse a frame for a moment (its window hidden for the
// reversing camera, say). The app keeps running and posts the
// frame again a few times a second, and gives up only when kTries in a row,
// each at least kGapMs after the last, were refused. A paused app's time
// doesn't count: only tries do.
class RefusedFrames {
 public:
  static const uint64_t kGapMs = 250;
  static const unsigned kTries = 40;  // about 10 s
  // Before READY: NBT Manager ends a launch that isn't READY within 5 s, so
  // the first frame gets about 2.5 s.
  static const unsigned kStartTries = 10;
  explicit RefusedFrames(unsigned tries = kTries) : limit_(tries) {}
  // After a refused frame: false once it's time to give up.
  bool wait(uint64_t now) {
    if (!tries_ || now - last_ >= kGapMs) { ++tries_; last_ = now; }
    return tries_ < limit_;
  }
  bool due(uint64_t now) const { return tries_ && now - last_ >= kGapMs; }
  bool waiting() const { return tries_ != 0; }
  bool first() const { return tries_ == 1; }
  void shown() { tries_ = 0; }

 private:
  unsigned limit_;
  unsigned tries_ = 0;
  uint64_t last_ = 0;
};

}  // namespace methanol
