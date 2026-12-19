// SPDX-License-Identifier: MPL-2.0
#include "measured_plan.hpp"
#include <cassert>
#include <cstdio>
#include <limits>

using namespace methanol::zeitronix;
static void blocked(MeasuredPlanner& planner, const Request& r, uint64_t now, PlanState why) {
  const Plan p = planner.calculate(r, now);
  assert(p.state == why && p.add.gas == 0 && p.add.flex == 0);
  assert(p.used.remaining == 0 && p.used.target_pct == 0);
}
int main() {
  MeasuredPlanner p;
  const Source src{0xec, false};  // published factory default, fixture only
  uint8_t data[8] = {20, 0, 0, 0, 0, 0, 0, 0};
  auto e = [&](uint64_t stamp, uint64_t now) {
    p.measured({src.id, src.extended, Kind::ClassicData, data, sizeof data, stamp}, now);
  };
  Request r{60, 30, 10, 80, 50, 0, Mode::Exact, true};
  blocked(p, r, 99, PlanState::Waiting);
  p.start(src, 100);
  p.fuel_level(20, 101, 101);
  blocked(p, r, 101, PlanState::NoMeasuredE);
  e(102, 102);
  Plan first = p.calculate(r, 102);
  assert(first.state == PlanState::Ready && first.used.current_pct == 20);
  assert(std::abs(first.add.gas - 130.0 / 7) < 1e-8);
  assert(std::abs(first.add.flex - 80.0 / 7) < 1e-8);
  assert(std::abs(first.used.remaining * .20 + first.add.gas * .10 + first.add.flex * .80 - 15) < 1e-8);
  r.pump_inputs_confirmed = false;
  blocked(p, r, 103, PlanState::NeedPumpInput);
  r.pump_inputs_confirmed = true;
  r.mode = Mode::Within;
  assert(p.calculate(r, 104).state == PlanState::Ready);
  r.mode = Mode::Minimum;
  const Plan minimum = p.calculate(r, 104);
  assert(minimum.state == PlanState::Ready && minimum.add.flex > 0 && minimum.add.gas == 0);
  r.mode = Mode::Exact;
  r.target_e = 99;
  blocked(p, r, 104, PlanState::NoSolution);
  r.target_e = 30;
  e(102, 1101);  // original timestamp, no refresh
  blocked(p, r, 1102, PlanState::NoMeasuredE);
  e(15099, 15099);  // new E cannot rescue stale tank volume
  p.fuel_level(20, 101, 15101);
  blocked(p, r, 15101, PlanState::NoFreshLevel);
  p.fuel_level(20, 15102, 15102);
  assert(p.calculate(r, 15102).state == PlanState::Ready);
  p.fuel_level(21, 15102, 15103);
  blocked(p, r, 15103, PlanState::NoFreshLevel);
  p.fuel_level(std::numeric_limits<double>::quiet_NaN(), 15104, 15104);
  blocked(p, r, 15104, PlanState::NoFreshLevel);
  p.fuel_level(61, 15105, 15105);
  blocked(p, r, 15105, PlanState::NoSolution);
  p.fuel_level(10, 15106, 15106);
  data[0] = 0;
  e(15107, 15107);
  const Plan zero = p.calculate(r, 15107);
  assert(zero.state == PlanState::Ready && zero.used.current_pct == 0);
  data[7] = 1;  // fault is never E0
  e(15108, 15108);
  blocked(p, r, 15108, PlanState::NoMeasuredE);
  p.refueled();
  p.start(src, 15109);
  data[0] = 25; data[7] = 0;
  e(15110, 15110);
  p.fuel_level(30, 15111, 15111);
  blocked(p, r, 15111, PlanState::RefuelHold);
  p.requalified_after_refuel();
  blocked(p, r, 15112, PlanState::Waiting);
  p.start(src, 15113);
  p.fuel_level(30, 15111, 15114);
  e(15110, 15114);
  blocked(p, r, 15114, PlanState::NoMeasuredE);
  e(15115, 15115);
  blocked(p, r, 15115, PlanState::NoFreshLevel);
  p.fuel_level(30, 15116, 15116);
  assert(p.calculate(r, 15116).state == PlanState::Ready);
  blocked(p, r, 15115, PlanState::Waiting);  // clock rollback closes session
  blocked(p, r, 15117, PlanState::Waiting);
  p.start(src, 16000);
  p.fuel_level(20, 16001, 16001);
  e(16002, 16002);
  assert(p.calculate(r, 16002).state == PlanState::Ready);
  p.fuel_level(99, 18000, 16003);  // future readings fail closed
  blocked(p, r, 16003, PlanState::NoFreshLevel);
  p.fuel_level(20, 16004, 16004);
  assert(p.calculate(r, 16004).state == PlanState::Ready);
  p.stop();
  blocked(p, r, 16005, PlanState::Waiting);
  p.start(src, 16006);
  p.fuel_level(20, 16004, 16007); // pre-reconnect sample discarded
  e(16008, 16008);
  blocked(p, r, 16008, PlanState::NoFreshLevel);
  std::puts("Measured planner: freshness, refuel hold, blend and failure fixtures passed.");
}
