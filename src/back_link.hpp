// SPDX-License-Identifier: MPL-2.0
/* A lost controller link is not a press of BACK. The SDK's Nav takes BACK at
 * any length of press, on release; when the link to the controller drops,
 * every key it held is released too, though nobody let go. */
#ifndef METHANOL_BACK_LINK_HPP
#define METHANOL_BACK_LINK_HPP

#include "nbt/ui/window.hpp"

namespace methanol {

class BackLink : public nbt::ui::InputObserver {
 public:
  explicit BackLink(nbt::ui::Window& window) : window_(window) {}
  // Called before Nav sees the same event.
  void on_controller(const nbt_controller_wire_state& state,
                     const nbt::controller::Event& event) override {
    if (!state.connected && (event.released & NBT_CONTROLLER_BACK)) window_.nav().drop();
  }

 private:
  nbt::ui::Window& window_;
};

}  // namespace methanol

#endif  // METHANOL_BACK_LINK_HPP
