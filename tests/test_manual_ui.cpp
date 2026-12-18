// SPDX-License-Identifier: MPL-2.0
// Off-car only: exercise the actual rotary UI and deny transitions using
// invented producer stamps. Nothing here can be linked into the ARM module.
#if defined(ME_HOST_PREVIEW) || defined(__arm__) || defined(__QNXNTO__)
#error "Compile this test without the desktop fixture and never for a vehicle"
#endif

#include <assert.h>
#include <string.h>
#include <type_traits>
#include <utility>
#include <vector>
#include "planner_ui.hpp"
#include "target_manual_session.hpp"

namespace {
namespace t = methanol::target;
using Ui = methanol::PlannerUi<t::ManualSession>;
using namespace nbt::ui;

// Invented, separately identified evidence producers and timings for QA only.
constexpr t::Source park = static_cast<t::Source>(1),
    view = static_cast<t::Source>(3), ctrl = static_cast<t::Source>(4);
constexpr t::ManualPolicy policy = {{park,30},view,20,ctrl,20};

// The legacy two-signal model can coexist, but cannot supply this session.
template <typename S, typename = void> struct AcceptsSpeed : std::false_type {};
template <typename S> struct AcceptsSpeed<S,
    decltype(void(std::declval<S&>().observe(std::declval<t::SpeedObservation>())))>
    : std::true_type {};
static_assert(!AcceptsSpeed<t::ManualSession>::value, "Manual planner must not consume speed");
uint64_t now;
uint64_t clock_ms() { return now; }
bool equals(const char* a, const char* b) { return a && b && !strcmp(a,b); }

struct Trial {
  t::ManualSession session;
  Ui ui;
  Page page;
  PageRenderer renderer;
  std::vector<unsigned char> pixels;
  Frame frame;
  uint64_t view_seq = 0, park_seq = 0, input_seq = 0;
  explicit Trial(t::ManualPolicy p = policy)
      : session(clock_ms,p), ui(session), pixels(1280*480*4), frame{pixels.data(),1280,480,1280*4} { now=100; }
  t::Stamp stamp(t::Source s, uint64_t n) const { return {s,n,now,t::Quality::Verified}; }
  void foreground(t::View position = t::View::Foreground) {
    ++now; session.observe(t::ViewObservation{stamp(view,++view_seq),position});
  }
  void engaged(t::Gear gear = t::Gear::Park) {
    ++now; session.observe(t::ParkObservation(stamp(park,++park_seq),gear));
  }
  void lease(t::View position = t::View::Foreground, t::Gear gear = t::Gear::Park) {
    foreground(position);
    engaged(gear);
  }
  void draw() {
    page=Page(); ui.render(page);
    renderer.invalidate(); assert(renderer.render(page,frame));
    const auto ticket=ui.frame_ticket();
    if (session.refresh().available) assert(session.presented(ticket.epoch,ticket.page));
    else assert(!page.item_count() && !session.presented(ticket.epoch,ticket.page));
  }
  void open(Ui::Screen screen) { ui.open(screen); draw(); }
  methanol::Dashboard read_dashboard() {
    methanol::Dashboard d("--","--","--","--","--","--","--",0,-1,true);
    ui.update_dashboard(d); return d;
  }
  bool send(Ui::FrameTicket ticket, t::InputEdge edge, NavKey k) {
    ++now; ++input_seq;
    return session.dispatch({stamp(ctrl,input_seq),ticket.epoch,ticket.page,edge}, [&] {
      const NavEvent ev={k,0,0};
      if (!ui.edit(ev) && !ui.navigate(k) && !(k==kNavBack && ui.up())) {
        const Action a=handle(page,ev,renderer); ui.focus(page.focus);
        if (a.kind==Action::kChoose) ui.select(a.index);
      }
    });
  }
  void neutral() {
    lease();
    assert(!send(ui.frame_ticket(),t::InputEdge::Neutral,kNavNone));
  }
  void key(NavKey k) {
    lease();
    assert(send(ui.frame_ticket(),t::InputEdge::NewAction,k));
    draw();
  }
  size_t row(const char* label) {
    for (size_t i=0;i<page.item_count();++i) {
      Item item={}; page.items->get(i,item);
      if (equals(item.text,label)) return i;
    }
    return page.item_count();
  }
  const char* text(const char* label) {
    const size_t i=row(label); assert(i<page.item_count());
    Item item={}; page.items->get(i,item); return item.value;
  }
  void press(const char* label) {
    const size_t i=row(label); assert(i<page.item_count());
    for (size_t n=0;n<page.item_count() && page.focus!=i;++n) key(kNavNext);
    assert(page.focus==i); key(kNavSelect);
  }
  void locked() {
    draw(); assert(page.item_count()==0);
    const auto d=read_dashboard();
    assert(d.locked && equals(d.ethanol,"--") && equals(d.remaining,"--") && equals(d.total,"--"));
  }
};

void unconfigured_foreground_and_input() {
  {
    Trial denied(t::ManualPolicy{});
    denied.lease();
    denied.locked();
  }
  // No signal may vouch for two distinct facts.
  for (t::ManualPolicy invalid : {t::ManualPolicy{{park,30},park,20,ctrl,20},
                                  t::ManualPolicy{{park,30},view,20,park,20},
                                  t::ManualPolicy{{park,30},view,20,view,20}}) {
    Trial denied(invalid); denied.lease(); denied.locked();
  }
  Trial app;
  app.foreground();
  app.locked();  // authenticated foreground, but no Park report
  app.lease(t::View::Preempted);
  app.locked();
  app.lease(t::View::Foreground,t::Gear::Unknown);
  app.locked();
  app.lease(t::View::Foreground,t::Gear::NotPark);
  app.locked();
  app.lease();  // engaged Park and foreground, with no speed observation at all
  assert(app.session.refresh().available);
  app.open(Ui::Vehicle);
  const auto page=app.ui.frame_ticket();
  const size_t factory=app.row("Factory: 2017 US 340i xDrive sedan");
  app.ui.select(factory);  // direct UI call has no authenticated dispatch
  assert(!app.send(page,t::InputEdge::NewAction,kNavSelect)); // no neutral after rearming
  app.draw(); assert(equals(app.text("Tank capacity"),"Not set"));
  app.neutral();
  app.press("Factory: 2017 US 340i xDrive sedan");
  assert(equals(app.text("Current tank capacity"),"Not set"));
  const auto review=app.ui.frame_ticket();
  assert(!app.send(page,t::InputEdge::NewAction,kNavSelect));  // obsolete page, no click-through
  assert(!app.send(review,t::InputEdge::NewAction,kNavSelect)); // needs neutral again
  app.neutral();
  app.press("Keep current capacity");
  assert(equals(app.text("Tank capacity"),"Not set"));
  assert(app.row("Add simulated fuel sample")==app.page.item_count());
  app.open(Ui::Live);
  assert(app.row("New simulated sample")==app.page.item_count());
  now += policy.foreground_max_age_ms;  // all observations older than allowed
  app.locked();
}

void rejected_stamps_and_unbound_controller_faults() {
  {
    Trial app; app.lease(); app.open(Ui::Plan);
    ++now;
    const t::ViewObservation future={{view,++app.view_seq,now+5,t::Quality::Verified},
                                     t::View::Foreground};
    app.session.observe(future); app.locked();
    now=future.stamp.sampled_ms+1;
    app.session.observe(future); app.engaged(); // exact rejected frame, now seemingly timely
    app.locked();
    app.lease(); assert(app.session.refresh().available);
  }
  for (unsigned which=0;which<3;++which) {
    Trial app; app.lease(); app.open(Ui::Vehicle); app.neutral();
    ++now;
    auto bad=app.stamp(ctrl,++app.input_seq);
    auto edge=t::InputEdge::NewAction;
    if (!which) edge=t::InputEdge::Discontinuity;
    else if (which==1) bad.quality=t::Quality::Conflicting;
    else bad.sampled_ms+=5;
    // A source fault has no destination page. It must still end the session.
    assert(!app.session.dispatch({bad,0,0,edge}, [] { assert(false); }));
    app.locked();
    if (bad.sampled_ms>now) now=bad.sampled_ms+1;
    app.lease(); app.open(Ui::Vehicle);
    const auto ticket=app.ui.frame_ticket();
    ++now;
    // The sender may not reuse the fault's sequence as a new neutral.
    assert(!app.session.dispatch({app.stamp(ctrl,bad.sequence),ticket.epoch,ticket.page,
                                  t::InputEdge::Neutral}, [] { assert(false); }));
    app.locked();
    app.lease(); app.open(Ui::Vehicle); app.neutral(); app.key(kNavNext);
  }
}

void delayed_foreground_and_retagged_action() {
  for (bool preempted : {false,true}) {
    Trial app; app.lease(); app.open(Ui::Plan);
    if (preempted) {
      now+=4;
      app.session.observe(t::ViewObservation{{view,++app.view_seq,now-3,t::Quality::Verified},
                                             t::View::Preempted});
    } else {
      now+=policy.foreground_max_age_ms;
    }
    app.locked();
    // This sample is young enough, but it predates the observed loss.
    app.session.observe(t::ViewObservation{{view,++app.view_seq,now-1,t::Quality::Verified},
                                           t::View::Foreground});
    app.engaged(); app.locked();
    app.lease(); assert(app.session.refresh().available);
  }

  Trial app; app.lease(); app.open(Ui::Vehicle); app.neutral();
  const auto ticket=app.ui.frame_ticket();
  ++now;
  t::InputObservation press={app.stamp(ctrl,++app.input_seq),0,0,t::InputEdge::NewAction};
  assert(!app.session.dispatch(press, [] { assert(false); }));
  press.epoch=ticket.epoch; press.page=ticket.page;  // same event, different destination
  assert(!app.session.dispatch(press, [] { assert(false); }));
  assert(!app.send(ticket,t::InputEdge::NewAction,kNavSelect)); // no post-mismatch neutral
  app.neutral(); app.key(kNavNext);
}

void controller_loss_after_page_mismatch() {
  for (bool gap : {false,true}) {
    Trial app; app.lease(); app.open(Ui::Plan); app.neutral();
    const auto old=app.ui.frame_ticket();
    app.open(Ui::Vehicle);
    assert(!app.send(old,t::InputEdge::NewAction,kNavSelect));
    if (gap) {
      ++app.input_seq; // a report was lost while actions were disarmed
      assert(!app.send(app.ui.frame_ticket(),t::InputEdge::Neutral,kNavNone));
    } else {
      // Keep Park and foreground fresh without renewing the controller.
      const auto expiry=now+policy.controller_max_age_ms;
      while (now+2<=expiry) app.lease();
      now=expiry;
    }
    app.locked();
  }
}

void manual_planning_and_revocation(bool leave_park) {
  Trial app; app.lease(); app.open(Ui::Vehicle); app.neutral();
  app.press("Factory: 2017 US 340i xDrive sedan");
  app.press("Apply factory capacity");
  app.press("Volume units");
  assert(equals(app.text("Tank capacity"),"60.00 L"));
  app.open(Ui::Sources);
  assert(equals(app.text("Fuel level source"),"Manual"));
  app.press("Fuel level source");
  assert(equals(app.text("Fuel level source"),"Manual"));
  app.press("Confirm pump compositions");
  assert(equals(app.text("Confirm pump compositions"),"Enter both fuels"));
  app.press("Manual remaining fuel");
  assert(equals(app.text("Manual remaining fuel"),"Turn to enter"));
  app.key(kNavSelect);
  assert(equals(app.text("Manual remaining fuel"),"Not entered"));
  app.press("Manual remaining fuel");
  for (unsigned i=0;i<20;++i) app.key(kNavNext);
  app.key(kNavSelect);
  assert(equals(app.text("Manual remaining fuel"),"20.00 L"));
  app.press("Manual ethanol");
  app.key(kNavSelect);
  assert(equals(app.text("Manual ethanol"),"Not entered"));
  app.press("Manual ethanol");
  for (unsigned i=0;i<20;++i) app.key(kNavNext);
  app.key(kNavSelect);
  app.press("Confirm ethanol (no override)"); app.press("Confirm tank and remaining fuel");
  assert(equals(app.read_dashboard().total,"--"));

  app.open(Ui::Profiles);
  assert(equals(app.text("Gasoline ethanol"),"Not entered") &&
         equals(app.text("Flex fuel ethanol"),"Not entered"));
  app.press("Save fuel profile 1");
  assert(equals(app.text("Load fuel profile 1"),"Empty"));
  app.press("Gasoline ethanol"); app.key(kNavNext); app.key(kNavPrev); app.key(kNavSelect);
  app.press("Flex fuel ethanol"); app.key(kNavNext); app.key(kNavPrev); app.key(kNavSelect);
  app.press("Save fuel profile 1");
  app.open(Ui::Sources);
  assert(equals(app.text("Confirm pump compositions"),"E10 / E75"));
  app.press("Confirm pump compositions");
  assert(equals(app.text("Confirm pump compositions"),"Confirmed"));
  app.open(Ui::Profiles); app.press("Load fuel profile 1");
  app.open(Ui::Sources);
  assert(equals(app.text("Confirm pump compositions"),"E10 / E75")); // explicit sign-off again
  app.press("Confirm pump compositions");
  assert(equals(app.read_dashboard().total,"40.00 L"));
  app.open(Ui::Plan); app.press("Lock pre-refueling plan");
  assert(app.read_dashboard().plan_locked);
  app.open(Ui::Verify); app.press("Start post-fill verification");
  app.press("Measured ethanol"); app.key(kNavNext);
  assert(equals(app.text("Measured ethanol"),"E1"));
  const auto old=app.ui.frame_ticket();
  if (leave_park) app.engaged(t::Gear::NotPark);
  else app.foreground(t::View::Preempted);
  app.locked();
  app.lease(); app.open(Ui::Verify);
  assert(!app.send(old,t::InputEdge::NewAction,kNavSelect));
  assert(!app.send(app.ui.frame_ticket(),t::InputEdge::NewAction,kNavSelect));  // no new neutral
  assert(equals(app.text("Measured ethanol"),"--"));
  app.neutral(); app.press("Start post-fill verification");
  assert(equals(app.text("Measured ethanol"),"--")); // pending record demoted to history
  app.open(Ui::Sources);
  assert(equals(app.text("Manual remaining fuel"),"Not entered") &&
         equals(app.text("Manual ethanol"),"Not entered") &&
         equals(app.text("Confirm pump compositions"),"Enter both fuels"));
  assert(equals(app.read_dashboard().total,"--"));
  app.open(Ui::Vehicle);
  assert(equals(app.text("Tank capacity"),"60.00 L")); // configured preference survives, not plan
  app.press("Tank capacity"); app.key(kNavNext);
  const auto draft=app.ui.frame_ticket(); ++app.input_seq; // one lost input report
  ++now;
  assert(!app.send(draft,t::InputEdge::NewAction,kNavSelect));
  app.locked();
  app.lease(); app.open(Ui::Vehicle);
  assert(equals(app.text("Tank capacity"),"60.00 L"));
}
}

int main() {
  unconfigured_foreground_and_input();
  controller_loss_after_page_mismatch();
  rejected_stamps_and_unbound_controller_faults();
  delayed_foreground_and_retagged_action();
  manual_planning_and_revocation(true);
  manual_planning_and_revocation(false);
  puts("Park-only manual planner: off-car rotary, authority-loss and non-synthetic UI passed");
}
