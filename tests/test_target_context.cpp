// SPDX-License-Identifier: MPL-2.0
#include "target_context.hpp"

#include <cstdio>
#include <cstdlib>
#include <initializer_list>

using namespace methanol::target;

#define CHECK(expr) do { \
  if (!(expr)) { std::fprintf(stderr, "%s:%d: %s\n", __func__, __LINE__, #expr); std::exit(1); } \
} while (0)

namespace {

// Invented identifiers and timing bounds for off-car tests only.
constexpr Source kPark = static_cast<Source>(1), kSpeed = static_cast<Source>(2);
constexpr Source kOther = static_cast<Source>(3);
constexpr EditPolicy kPolicy = {kPark, kSpeed, 250, 150, 40};

Stamp park(uint64_t seq, uint64_t sampled, Quality status = Quality::Verified) {
  return {kPark, seq, sampled, status};
}

Stamp speed(uint64_t seq, uint64_t sampled, Quality status = Quality::Verified) {
  return {kSpeed, seq, sampled, status};
}

void evidence(EditGate& gate, uint64_t seq, uint64_t sampled, uint64_t now) {
  gate.observe(ParkObservation(park(seq, sampled), Gear::Park), now);
  gate.observe(SpeedObservation(speed(seq, sampled), 0), now);
}

void defaults_and_independent_signals() {
  const EditPolicy disabled[] = {{}, {kPark, kPark, 250, 150, 40},
         {Source::Unknown, kSpeed, 250, 150, 40}, {kPark, Source::Unknown, 250, 150, 40},
         {kPark, kSpeed, 0, 150, 40}, {kPark, kSpeed, 250, 0, 40}};
  for (const auto& p : disabled) {
    EditGate gate(p);
    gate.set_view(View::Foreground, 100);
    evidence(gate, 1, 101, 102);
    CHECK(!gate.allows_edit(103));
  }
  // Either source can arrive first; one must never stand in for the other.
  for (bool park_first : {false, true}) {
    EditGate gate(kPolicy);
    evidence(gate, 1, 95, 96);
    CHECK(!gate.allows_edit(99));
    gate.set_view(View::Foreground, 100);
    if (park_first) gate.observe(ParkObservation(park(2, 105), Gear::Park), 106);
    else gate.observe(SpeedObservation(speed(2, 105), 0), 106);
    CHECK(!gate.allows_edit(107));
    if (park_first) gate.observe(SpeedObservation(speed(2, 107), 0), 108);
    else gate.observe(ParkObservation(park(2, 107), Gear::Park), 108);
    CHECK(gate.allows_edit(109));
  }
}

void speed_must_be_exact_and_verified() {
  const int64_t unsafe[] = {1, -1, INT64_MAX, INT64_MIN};
  for (int64_t value : unsafe) {
    EditGate gate(kPolicy);
    gate.set_view(View::Foreground, 100);
    evidence(gate, 1, 101, 101);
    CHECK(gate.allows_edit(102));
    gate.observe(SpeedObservation(speed(2, 103), value), 103);
    CHECK(!gate.allows_edit(103));
    gate.observe(SpeedObservation(speed(3, 104), 0), 104);
    CHECK(!gate.allows_edit(104));  // invalidated Park too
    gate.observe(ParkObservation(park(2, 105), Gear::Park), 105);
    CHECK(gate.allows_edit(105));
  }
  for (Quality q : {Quality::Unknown, Quality::Conflicting, static_cast<Quality>(255)}) {
    EditGate gate(kPolicy);
    gate.set_view(View::Foreground, 100);
    gate.observe(ParkObservation(park(1, 101), Gear::Park), 101);
    gate.observe(SpeedObservation(speed(1, 102, q), 0), 103);
    CHECK(!gate.allows_edit(104));
  }
}

void park_must_be_explicit_and_verified() {
  for (Gear reported : {Gear::Unknown, Gear::NotPark, static_cast<Gear>(255)}) {
    EditGate gate(kPolicy);
    gate.set_view(View::Foreground, 100);
    evidence(gate, 1, 101, 101);
    CHECK(gate.allows_edit(101));
    gate.observe(ParkObservation(park(2, 102), reported), 102);
    CHECK(!gate.allows_edit(102));
    gate.observe(ParkObservation(park(3, 103), Gear::Park), 103);
    CHECK(!gate.allows_edit(103));
    gate.observe(SpeedObservation(speed(2, 104), 0), 104);
    CHECK(gate.allows_edit(104));
  }
  for (Quality q : {Quality::Unknown, Quality::Conflicting}) {
    EditGate gate(kPolicy);
    gate.set_view(View::Foreground, 100);
    gate.observe(ParkObservation(park(1, 101, q), Gear::Park), 102);
    gate.observe(SpeedObservation(speed(1, 103), 0), 103);
    CHECK(!gate.allows_edit(103));
  }
}

void age_skew_and_no_refresh_on_reread() {
  EditGate gate(kPolicy);
  gate.set_view(View::Foreground, 100);
  evidence(gate, 1, 101, 102);
  evidence(gate, 1, 101, 200); // identical reread, not a refreshed observation
  gate.set_view(View::Foreground, 249);  // don't clear valid evidence on an unchanged view
  CHECK(gate.allows_edit(250)); // speed age 149
  evidence(gate, 1, 101, 251);
  CHECK(!gate.allows_edit(251)); // speed max age is an exclusive bound

  // One independently fresh evidence source still cannot be used by itself.
  gate.observe(SpeedObservation(speed(2, 252), 0), 252);
  CHECK(!gate.allows_edit(252)); // producer skew 151 ms
  gate.observe(ParkObservation(park(2, 292), Gear::Park), 292);
  CHECK(gate.allows_edit(292)); // exact pair skew bound
  gate.observe(ParkObservation(park(3, 293), Gear::Park), 293);
  CHECK(!gate.allows_edit(293)); // 41 ms skew, both within individual window

  EditGate park_first({kPark, kSpeed, 150, 250, 40});
  park_first.set_view(View::Foreground, 100);
  evidence(park_first, 1, 101, 102);
  CHECK(park_first.allows_edit(250));
  CHECK(!park_first.allows_edit(251)); // independently expires Park
  EditGate same_ms({kPark, kSpeed, 10, 10, 0});
  same_ms.set_view(View::Foreground, 100);
  same_ms.observe(ParkObservation(park(1, 101), Gear::Park), 101);
  same_ms.observe(SpeedObservation(speed(1, 102), 0), 102);
  CHECK(!same_ms.allows_edit(102));
  same_ms.observe(ParkObservation(park(2, 102), Gear::Park), 102);
  CHECK(same_ms.allows_edit(102));
}

void preemption_and_visibility_require_new_proofs() {
  for (View lost : {View::Unknown, View::Hidden, View::Unfocused, View::Preempted,
                    static_cast<View>(255)}) {
    EditGate gate(kPolicy);
    gate.set_view(View::Foreground, 100);
    evidence(gate, 1, 101, 101);
    CHECK(gate.allows_edit(101));
    gate.set_view(lost, 102);
    CHECK(!gate.allows_edit(102));
    evidence(gate, 2, 103, 103);
    CHECK(!gate.allows_edit(103));
    gate.set_view(View::Foreground, 104);
    evidence(gate, 2, 103, 105); // provider cache from while app had no focus
    CHECK(!gate.allows_edit(105));
    evidence(gate, 3, 104, 105); // same millisecond as focus return
    CHECK(!gate.allows_edit(105));
    gate.observe(ParkObservation(park(4, 105), Gear::Park), 105);
    CHECK(!gate.allows_edit(105));
    gate.observe(SpeedObservation(speed(4, 106), 0), 106);
    CHECK(gate.allows_edit(106));
  }
}

void invalid_replays_and_contradictions() {
  const Stamp invalid[] = {
    {Source::Unknown, 2, 104, Quality::Verified},
    {kOther, 9999, 104, Quality::Verified},
    {kPark, 2, 104, Quality::Verified},           // wrong source
    speed(0, 104), speed(2, 0), speed(2, 105),    // zero stamp or future sample
    speed(1, 104), speed(2, 101), speed(2, 100),  // only one coordinate advanced
  };
  for (const Stamp& bad : invalid) {
    EditGate gate(kPolicy);
    gate.set_view(View::Foreground, 100);
    evidence(gate, 1, 101, 101);
    CHECK(gate.allows_edit(101));
    gate.observe(SpeedObservation(bad, 0), 104);
    CHECK(!gate.allows_edit(104));
    evidence(gate, 1, 101, 104); // cannot replay a pair across a revoked context
    CHECK(!gate.allows_edit(104));
    evidence(gate, 2, 105, 105);
    CHECK(gate.allows_edit(105)); // invalid samples did not poison the trusted watermark
  }
  EditGate gate(kPolicy);
  gate.set_view(View::Foreground, 100);
  evidence(gate, 1, 101, 101);
  gate.observe(ParkObservation(park(1, 101), Gear::NotPark), 102);
  CHECK(!gate.allows_edit(102)); // same producer event turned contradictory
  evidence(gate, 1, 101, 103);
  CHECK(!gate.allows_edit(103));
  evidence(gate, 2, 104, 104);
  CHECK(gate.allows_edit(104));
  gate.observe(SpeedObservation(speed(1, 101), 0), 105); // out of order, never accepted
  CHECK(!gate.allows_edit(105));
  evidence(gate, 3, 106, 106);
  CHECK(gate.allows_edit(106));
  gate.observe(SpeedObservation(speed(3, 106), 1), 107);
  CHECK(!gate.allows_edit(107));
}

void broken_clock_denies_until_restart() {
  EditGate down(kPolicy);
  down.set_view(View::Foreground, 100);
  evidence(down, 1, 101, 101);
  CHECK(down.allows_edit(102));
  CHECK(!down.allows_edit(100));
  down.set_view(View::Foreground, 103);
  evidence(down, 2, 104, 104);
  CHECK(!down.allows_edit(105));
  EditGate absent(kPolicy);
  absent.set_view(View::Foreground, 0);
  absent.set_view(View::Foreground, 100);
  evidence(absent, 1, 101, 101);
  CHECK(!absent.allows_edit(102));

  EditGate near_limit(kPolicy);
  near_limit.set_view(View::Foreground, UINT64_MAX - 2);
  evidence(near_limit, 1, UINT64_MAX - 1, UINT64_MAX - 1);
  CHECK(near_limit.allows_edit(UINT64_MAX)); // subtraction safe near the limit
  CHECK(!near_limit.allows_edit(1));        // wraps/backtracks fail closed
}

}  // namespace

int main() {
  defaults_and_independent_signals();
  park_must_be_explicit_and_verified();
  speed_must_be_exact_and_verified();
  age_skew_and_no_refresh_on_reread();
  preemption_and_visibility_require_new_proofs();
  invalid_replays_and_contradictions();
  broken_clock_denies_until_restart();
  std::puts("PASS: isolated edit gate requires fresh verified Park, exact zero and foreground");
}
