// SPDX-License-Identifier: MPL-2.0
#include <cassert>
#include "planner.hpp"
int main() {
  using namespace methanol;
  Planner p;
  me_result result = {};
  assert(p.calculate(&result) == ME_OK);
  assert(result.gas > 11.99 && result.gas < 12.01);
  assert(result.flex > 7.99 && result.flex < 8.01);
  assert(!p.begin(Fields));
  assert(p.begin(Target) && !p.begin(Gas));
  p.step(1);
  assert(p.values[Target] == 31);
  p.finish(false);
  assert(p.editing == -1 && p.values[Target] == 30);
  assert(p.begin(Target));
  for (int i = 0; i < 200; ++i) p.step(1);
  assert(p.values[Target] == 100);
  p.finish(true);
  assert(p.calculate(&result) == ME_UNREACHABLE);
  assert(p.begin(Final));
  for (int i = 0; i < 20; ++i) p.step(-1);
  p.finish(true);
  assert(p.calculate(&result) == ME_NO_ROOM);
  assert(p.begin(Remaining));
  p.step(1);
  p.finish(true);
  assert(p.calculate(&result) == ME_INVALID);
}
