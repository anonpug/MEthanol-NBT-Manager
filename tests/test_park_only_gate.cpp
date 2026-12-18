// SPDX-License-Identifier: MPL-2.0
#include "park_only_gate.hpp"

#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <type_traits>
#include <utility>

using namespace methanol::target;

#define CHECK(expr) do { if (!(expr)) { \
  std::fprintf(stderr, "%s:%d: %s\n", __func__, __LINE__, #expr); std::exit(1); \
} } while (0)

namespace {

// Fixture IDs and limits are deliberately not a vehicle mapping.
constexpr Source kPark = static_cast<Source>(31), kOther = static_cast<Source>(39);
constexpr ParkOnlyPolicy kPolicy = {kPark, 20};

template<typename T>
auto accepts(int) -> decltype(std::declval<ParkOnlyGate&>().observe(
    std::declval<const T&>(), uint64_t{}), std::true_type{});
template<typename> std::false_type accepts(...);
static_assert(decltype(accepts<ParkObservation>(0))::value, "missing Park input");
static_assert(!decltype(accepts<SpeedObservation>(0))::value, "unexpected speed input");

void report(ParkOnlyGate& g, uint64_t seq, uint64_t at, uint64_t now,
            Gear gear = Gear::Park, Quality quality = Quality::Verified, Source src = kPark) {
  g.observe(ParkObservation({src, seq, at, quality}, gear), now);
}
void arm(ParkOnlyGate& g) {
  g.set_view(View::Foreground, 100);
  report(g, 1, 101, 102);
  CHECK(g.allows_edit(102));
}

void requires_explicit_policy_foreground_and_park() {
  const ParkOnlyPolicy disabled[] = {{}, {kPark, 0}, {Source::Unknown, 20}};
  for (const auto p : disabled) {
    ParkOnlyGate g(p);
    g.set_view(View::Foreground, 100);
    report(g, 1, 101, 101);
    CHECK(!g.allows_edit(101));
  }
  ParkOnlyGate g(kPolicy);
  report(g, 127, 99, 99);  // no view; sequence may start anywhere
  CHECK(!g.allows_edit(99));
  g.set_view(View::Foreground, 100);
  CHECK(!g.allows_edit(100));  // neither focus nor old evidence grants edits
  report(g, 128, 100, 100);
  CHECK(!g.allows_edit(100));  // tie with focus transition
  report(g, 129, 101, 101);
  CHECK(g.allows_edit(101));   // no second vehicle signal is supplied
  g.set_view(View::Foreground, 102);
  CHECK(g.allows_edit(102));   // reaffirming unchanged ownership does not revoke
}

void denies_uncertain_or_non_park_and_relocks_immediately() {
  for (auto gear : {Gear::Park, Gear::Unknown, Gear::NotPark, static_cast<Gear>(255)}) {
    for (auto q : {Quality::Verified, Quality::Unknown, Quality::Conflicting,
                   static_cast<Quality>(255)}) {
      ParkOnlyGate g(kPolicy);
      arm(g);
      report(g, 2, 103, 103, gear, q);
      CHECK(g.allows_edit(103) == (gear == Gear::Park && q == Quality::Verified));
      if (gear != Gear::Park || q != Quality::Verified) {
        report(g, 1, 101, 104);
        CHECK(!g.allows_edit(104));  // old true observation cannot undo denial
        report(g, 3, 105, 105);
        CHECK(g.allows_edit(105));   // a later actual Park may permit again
      }
    }
  }
  for (auto src : {Source::Unknown, kOther}) {
    ParkOnlyGate g(kPolicy);
    arm(g);
    report(g, UINT64_MAX, 103, 103, Gear::Park, Quality::Verified, src);
    CHECK(!g.allows_edit(103));
    report(g, 2, 104, 104);
    CHECK(g.allows_edit(104));  // another origin did not poison the trusted sequence
  }
}

void age_is_exclusive_duplicates_do_not_refresh() {
  ParkOnlyGate g(kPolicy);
  arm(g);
  report(g, 1, 101, 120);
  CHECK(g.allows_edit(120));
  report(g, 1, 101, 121);
  CHECK(!g.allows_edit(121));  // age == limit
  report(g, 1, 101, 125);
  CHECK(!g.allows_edit(125));
  report(g, 2, 105, 126);      // new sequence but already old on arrival
  CHECK(!g.allows_edit(126));
  report(g, 3, 126, 127);
  CHECK(!g.allows_edit(127));  // collected at the denial boundary
  report(g, 4, 128, 128);
  CHECK(g.allows_edit(128));
}

void delayed_pre_expiry_samples_cannot_rearm() {
  for (bool check_first : {false, true}) {
    ParkOnlyGate g(kPolicy);
    arm(g);
    if (check_first) CHECK(!g.allows_edit(121));
    report(g, 2, 119, 121);  // fresh in isolation, but captured before the lease expired
    CHECK(!g.allows_edit(121));
    report(g, 2, 119, 122);  // duplicate also cannot revive it
    CHECK(!g.allows_edit(122));
    report(g, 3, 123, 123);  // independent producer sample after revocation
    CHECK(g.allows_edit(123));
  }
}

void gap_replay_conflict_and_watermarks() {
  ParkOnlyGate g(kPolicy);
  arm(g);
  report(g, 3, 103, 103);  // event 2 may have been not-Park
  CHECK(!g.allows_edit(103));
  report(g, 3, 103, 104);
  CHECK(!g.allows_edit(104));
  report(g, 4, 105, 105);
  CHECK(g.allows_edit(105));
  report(g, 4, 105, 106, Gear::NotPark);  // contradiction, same producer event
  CHECK(!g.allows_edit(106));
  report(g, 4, 105, 107);
  CHECK(!g.allows_edit(107));
  report(g, 5, 108, 108);
  CHECK(g.allows_edit(108));
  report(g, 5, 108, 109, Gear::Park, Quality::Conflicting);
  CHECK(!g.allows_edit(109));
  report(g, 6, 110, 110);
  CHECK(g.allows_edit(110));

  report(g, 7, 110, 111);  // nonadvancing producer time
  CHECK(!g.allows_edit(111));
  report(g, 7, 112, 112);  // cannot reuse the rejected sequence with a new time
  CHECK(!g.allows_edit(112));
  report(g, 8, 113, 113);
  CHECK(g.allows_edit(113));
  report(g, 1, 114, 114);  // restarted/decreasing sequence
  CHECK(!g.allows_edit(114));
  report(g, 2, 115, 115);
  CHECK(!g.allows_edit(115));
  report(g, 9, 116, 116);
  CHECK(g.allows_edit(116));

  report(g, 10, 150, 117); // source in the future
  CHECK(!g.allows_edit(117));
  report(g, 10, 118, 118);
  CHECK(!g.allows_edit(118));
  report(g, 11, 119, 119);
  CHECK(g.allows_edit(119));
  report(g, 12, 0, 120);
  CHECK(!g.allows_edit(120));
  report(g, 13, 121, 121);
  CHECK(g.allows_edit(121));
  report(g, 0, 122, 122);
  CHECK(!g.allows_edit(122));
}

void every_focus_loss_needs_post_return_park() {
  for (auto lost : {View::Unknown, View::Hidden, View::Unfocused, View::Preempted,
                    static_cast<View>(255)}) {
    ParkOnlyGate g(kPolicy);
    arm(g);
    g.set_view(lost, 103);
    CHECK(!g.allows_edit(103));
    report(g, 2, 104, 104);
    CHECK(!g.allows_edit(104));
    g.set_view(View::Foreground, 105);
    report(g, 2, 104, 106);
    CHECK(!g.allows_edit(106));
    report(g, 3, 105, 106);
    CHECK(!g.allows_edit(106));
    report(g, 4, 107, 107);
    CHECK(g.allows_edit(107));
  }
}

void clock_and_sequence_boundaries() {
  for (uint64_t invalid : {uint64_t(0), uint64_t(101)}) {
    for (int entry = 0; entry < 3; ++entry) {
      ParkOnlyGate g(kPolicy);
      arm(g);
      if (entry == 0) g.set_view(View::Foreground, invalid);
      if (entry == 1) report(g, 2, 101, invalid);
      if (entry == 2) CHECK(!g.allows_edit(invalid));
      g.set_view(View::Foreground, 104);
      report(g, 3, 105, 105);
      report(g, 4, 106, 106);
      CHECK(!g.allows_edit(106));  // broken clock is terminal for this instance
    }
  }
  ParkOnlyGate near(kPolicy);
  near.set_view(View::Foreground, UINT64_MAX - 3);
  report(near, UINT64_MAX - 1, UINT64_MAX - 2, UINT64_MAX - 2);
  report(near, UINT64_MAX, UINT64_MAX - 1, UINT64_MAX - 1);
  CHECK(near.allows_edit(UINT64_MAX));
  report(near, 1, UINT64_MAX, UINT64_MAX);
  CHECK(!near.allows_edit(UINT64_MAX));  // producer wrap/restart is not continuity
  CHECK(!near.allows_edit(1));
}

}  // namespace

int main() {
  requires_explicit_policy_foreground_and_park();
  denies_uncertain_or_non_park_and_relocks_immediately();
  age_is_exclusive_duplicates_do_not_refresh();
  delayed_pre_expiry_samples_cannot_rearm();
  gap_replay_conflict_and_watermarks();
  every_focus_loss_needs_post_return_park();
  clock_and_sequence_boundaries();
  std::puts("PASS: Park alone gates manual edits on verified, current evidence");
}
