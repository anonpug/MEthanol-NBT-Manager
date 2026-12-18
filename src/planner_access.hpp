// SPDX-License-Identifier: MPL-2.0
#ifndef METHANOL_PLANNER_ACCESS_HPP
#define METHANOL_PLANNER_ACCESS_HPP

#include <stdint.h>

namespace methanol {

// A snapshot for one synchronous UI operation, not a reusable edit permit.
// A changed epoch requires the UI to discard drafts, modal state and old rows.
struct PlannerAccess {
  uint64_t now, epoch;
  bool available;
};

template <typename Session> class PlannerUi;

}  // namespace methanol
#endif
