// SPDX-License-Identifier: MPL-2.0
// Host-only test double. No vehicle I/O, runtime integration, or app payload.
#if defined(__arm__) || defined(__QNXNTO__) || defined(ME_HOST_PREVIEW)
#error "Park transport bench is test-only, never an app build"
#endif
#include "target_manual_session.hpp"
#include <cstdio>
#include <cstdlib>
#include <type_traits>
#include <utility>

namespace {
namespace t = methanol::target;
constexpr t::Source kPark = static_cast<t::Source>(41);
constexpr t::Source kView = static_cast<t::Source>(42);
constexpr t::Source kInput = static_cast<t::Source>(43);
constexpr uint64_t kParkAge = 30; // Fixture values only, no production claim.
constexpr t::ManualPolicy kPolicy = {{kPark,kParkAge},kView,100,kInput,100};

uint64_t now = 0;
uint64_t clock_ms() { return now; }
unsigned checks = 0;
#define CHECK(e) do { ++checks; if (!(e)) { std::fprintf(stderr,"%s:%d: %s\n",__func__,__LINE__,#e); std::exit(1); } } while (0)

// A receipt from the v0.42.0-style latest-value cache is not proof. Its
// sequence/clock are distinct from the upstream physical source's stamps.
struct ManagerCache {
  uint64_t publications = 0;
  uint64_t last_receipt_ms = 0;
  int display_gear = -1;
  void publish(uint64_t t_ms, int gear) {
    ++publications; last_receipt_ms=t_ms; display_gear=gear;
  }
};

template<class U,class V=void> struct CanObserve : std::false_type {};
template<class U> struct CanObserve<U, decltype(void(
    std::declval<t::ManualSession&>().observe(std::declval<U>())))> : std::true_type {};
static_assert(!CanObserve<ManagerCache>::value, "a cached display must not authorize");
static_assert(!CanObserve<t::SpeedObservation>::value, "speed must not authorize");
static_assert(CanObserve<t::ParkObservation>::value, "expected qualified Park input");

struct Bench {
  t::ManualSession session;
  ManagerCache cache;
  uint64_t source_seq = 0, view_seq = 0, input_seq = 0;
  unsigned actions = 0;
  Bench() : session(clock_ms,kPolicy) { now=100; }
  void at(uint64_t tick) { CHECK(tick>=now);now=tick; }
  methanol::PlannerAccess refresh() { return session.refresh(); }
  void foreground(t::View v=t::View::Foreground) {
    session.observe(t::ViewObservation{{kView,++view_seq,now,t::Quality::Verified},v});
  }
  t::ParkObservation qualifying(t::Gear gear=t::Gear::Park,t::Quality quality=t::Quality::Verified) {
    return {{kPark,++source_seq,now,quality},gear};
  }
  t::ParkObservation sample(t::Gear gear=t::Gear::Park,t::Quality quality=t::Quality::Verified) {
    const auto p=qualifying(gear,quality); session.observe(p); return p;
  }
  bool input(uint64_t epoch,uint64_t page,t::InputEdge edge) {
    return session.dispatch({{kInput,++input_seq,now,t::Quality::Verified},epoch,page,edge},
                            [&]{++actions;});
  }
};

void cached_p_alone_never_opens() {
  Bench b;
  for(unsigned i=0;i<70;++i) {
    b.at(101+i);
    b.foreground();
    b.cache.publish(now,3);
    CHECK(!b.refresh().available);
    CHECK(!b.session.presented(b.refresh().epoch,1));
    CHECK(!b.input(b.refresh().epoch,1,t::InputEdge::NewAction));
  }
  CHECK(b.cache.publications==70 && b.cache.display_gear==3 && b.actions==0);
}

void freeze_revokes_at_expiry_and_requires_new_page_and_press() {
  Bench b;
  b.at(101); b.foreground();
  b.at(102); const auto old=b.sample();
  const auto first=b.refresh();
  CHECK(first.available);
  b.at(103); CHECK(b.session.presented(first.epoch,1));
  b.at(104); CHECK(!b.input(first.epoch,1,t::InputEdge::Neutral));
  b.at(105); CHECK(b.input(first.epoch,1,t::InputEdge::NewAction));
  CHECK(b.actions==1);

  // Manager keeps reporting P with increasing publication time and counter.
  // Preserve the genuine observation's immutable time and sequence on replay.
  for(uint64_t tick=106;tick<=172;++tick) {
    b.at(tick); b.foreground(); b.cache.publish(tick,3);
    if(tick%2==0) b.session.observe(old);
    CHECK(b.refresh().available==(tick<132));
    if(tick>=132) CHECK(!b.input(first.epoch,1,t::InputEdge::NewAction));
  }
  CHECK(b.actions==1 && b.cache.publications==67 && b.cache.display_gear==3);
  b.at(173); b.foreground(); b.sample();
  const auto resumed=b.refresh();
  CHECK(resumed.available && resumed.epoch>first.epoch);
  CHECK(!b.input(resumed.epoch,1,t::InputEdge::NewAction)); // no page yet
  b.at(174); CHECK(b.session.presented(resumed.epoch,2));
  b.at(175); CHECK(!b.input(first.epoch,1,t::InputEdge::NewAction));
  b.at(176); CHECK(!b.input(resumed.epoch,2,t::InputEdge::NewAction)); // no new neutral yet
  b.at(177); CHECK(!b.input(resumed.epoch,2,t::InputEdge::Neutral));
  b.at(178); CHECK(b.input(resumed.epoch,2,t::InputEdge::NewAction));
  CHECK(b.actions==2);
}

void non_park_unknown_conflict_and_preemption_revoke() {
  for(unsigned i=0;i<4;++i) {
    Bench b;
    b.at(101); b.foreground();
    b.at(102); b.sample();
    CHECK(b.refresh().available);
    b.at(103); b.cache.publish(now,3);
    if(i==0) b.sample(t::Gear::NotPark);
    if(i==1) b.sample(t::Gear::Unknown);
    if(i==2) b.sample(t::Gear::Park,t::Quality::Conflicting);
    if(i==3) b.foreground(t::View::Preempted);
    CHECK(!b.refresh().available);
    b.at(104); b.cache.publish(now,3);
    CHECK(!b.refresh().available);
  }
}

void delayed_sample_captured_before_loss_cannot_reopen() {
  Bench b;
  b.at(101); b.foreground();
  b.at(102); b.sample();
  CHECK(b.refresh().available);
  b.at(126); const auto delayed=b.qualifying();
  b.at(132);
  b.cache.publish(now,3);
  CHECK(!b.refresh().available);
  b.at(133); b.session.observe(delayed);
  CHECK(!b.refresh().available); // young on arrival, but captured before loss
  b.at(134); b.sample();
  CHECK(b.refresh().available);
}
}

int main() {
  cached_p_alone_never_opens();
  freeze_revokes_at_expiry_and_requires_new_page_and_press();
  non_park_unknown_conflict_and_preemption_revoke();
  delayed_sample_captured_before_loss_cannot_reopen();
  std::printf("PASS: %u checks; cached P cannot authorize, freeze expires, new Park re-arms\n",checks);
}
