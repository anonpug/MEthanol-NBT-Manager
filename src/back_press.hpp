// SPDX-License-Identifier: MPL-2.0
/* BACK at any length of press. The SDK's Nav counts BACK as a tap only when it
 * is released within 0.4 s, and as a hold from 1.4 s; a firm press in between
 * did nothing. This adds the missing one, on release. */
#ifndef METHANOL_BACK_PRESS_HPP
#define METHANOL_BACK_PRESS_HPP

#include <stdint.h>

#include "nbt/app/back_gesture.hpp"
#include "nbt/ui/window.hpp"

namespace methanol {

class BackPress : public nbt::ui::InputObserver {
 public:
  explicit BackPress(nbt::ui::Window& window) : window_(window), down_(false), now_(0), since_(0) {
    nbt::app::BackGestureConfig config;
    nbt::app::back_gesture_defaults(&config);
    tap_ms_ = config.tap_max_ms;
  }
  /* Instead of window.poll(now): both have to measure with the same clock, or
   * a press near the limit would count twice or not at all. */
  void poll(uint64_t now) {
    now_ = now;
    window_.poll(now);
  }
  void on_controller(const nbt_controller_wire_state& state,
                     const nbt::controller::Event& event) override {
    if (event.pressed & NBT_CONTROLLER_BACK) {
      down_ = true;
      since_ = now_;
    } else if (event.released & NBT_CONTROLLER_BACK) {
      // A lost link releases the keys too: nobody let go of this one.
      if (down_ && state.connected && now_ - since_ >= tap_ms_) window_.nav().push(nbt::ui::kNavBack);
      down_ = false;
    }
  }

 private:
  nbt::ui::Window& window_;
  bool down_;
  uint64_t now_, since_;
  uint32_t tap_ms_;
};

}  // namespace methanol

#endif  // METHANOL_BACK_PRESS_HPP
