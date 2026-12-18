// SPDX-License-Identifier: MPL-2.0
#ifndef ME_PLANNER_HPP
#define ME_PLANNER_HPP
#include "core/methanol_mix.h"

namespace methanol {
enum Field { Capacity, Remaining, Current, Target, Gas, Flex, Final, Fields };
struct Planner {
  int values[Fields];
  int editing;
  int saved;
  Planner() : values{60, 20, 20, 30, 10, 85, 40}, editing(-1), saved(0) {}
  bool begin(unsigned field) {
    if (field >= Fields || editing >= 0) return false;
    editing = static_cast<int>(field);
    saved = values[field];
    return true;
  }
  void step(int direction) {
    if (editing < 0) return;
    int& value = values[editing];
    const int minimum = editing == Capacity || editing == Final ? 1 : 0;
    const int maximum =
        editing == Capacity || editing == Remaining || editing == Final ? 200 : 100;
    if (direction > 0 && value < maximum) ++value;
    if (direction < 0 && value > minimum) --value;
  }
  void finish(bool accept) {
    if (editing >= 0 && !accept) values[editing] = saved;
    editing = -1;
  }
  me_status calculate(me_result* out) const {
    const me_input input = {
        double(values[Capacity]), double(values[Remaining]), double(values[Current]),
        double(values[Target]), double(values[Gas]), double(values[Flex]), double(values[Final])};
    return me_calculate(&input, out);
  }
};
}  // namespace methanol
#endif
