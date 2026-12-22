// SPDX-License-Identifier: MPL-2.0
// How the main loop rests between passes.
#pragma once
#include <stdint.h>

namespace methanol {

// The SDK's Window::wait sleeps on the controller and touch descriptors, so a
// turn or press is handled as it comes, not at the end of a fixed 25 ms sleep.
// It also returns at once, every time, when a link was closed or where poll()
// isn't available (the module build): a wait that ended early and brought no
// input is followed by a plain sleep, so the loop can never spin.
class InputWait {
 public:
  static const unsigned kWaitMs = 50;  // the longest wait for input (the SDK's own hosts use the same)
  static const unsigned kNapMs = 25;   // the plain sleep, and what counts as ending early
  // `input`: the pass before this wait handled input. True: sleep kNapMs
  // instead of waiting for input.
  bool nap(bool input) {
    const bool rest = early_ && !input;
    early_ = false;
    return rest;
  }
  // A wait for input ran from `start` to `end` (monotonic ms).
  void waited(uint64_t start, uint64_t end) { early_ = end - start < kNapMs; }

 private:
  bool early_ = false;
};

}  // namespace methanol
