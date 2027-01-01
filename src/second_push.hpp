// SPDX-License-Identifier: MPL-2.0
// A push that was not meant for the page on screen.
#pragma once
#include <stdint.h>

namespace methanol {

// An app's entry in iDrive is often pushed twice. The second push comes when
// MEthanol's page is just up, or back, and would press whatever the knob is
// on: a target button, or Fill done. So would a push made as iDrive took the
// screen, which is read once NBT Manager lets the app go on. A push counts
// once the page has been there for kSettleMs; turning, BACK and OPTION always
// do.
class SecondPush {
 public:
  static const unsigned kSettleMs = 500;
  static const unsigned kStillMs = 3000;  // no pass of the main loop for this long: the app was set aside

  // The page is on screen from now on (at the start, and when NBT Manager asks for it again).
  void shown(uint64_t now) { since_ = now; }
  // Each pass of the main loop.
  void pass(uint64_t now) {
    if (now - last_ >= kStillMs) since_ = now;
    last_ = now;
  }
  bool early(uint64_t now) const { return now - since_ < kSettleMs; }

 private:
  uint64_t since_ = 0, last_ = 0;
};

}  // namespace methanol
