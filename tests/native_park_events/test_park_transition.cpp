// SPDX-License-Identifier: MPL-2.0
#include "park_transition_fixture.hpp"
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
using namespace me_host_transition;

// This driver supplies synthetic independent witnesses for ordinary cases.
// raw_witness_cases() calls the real model directly, including absent witnesses.
struct Fixture : Reducer {
    Id fg=0, producer=0;
    bool front=false;
    explicit Fixture(Id window) : Reducer(window) {}
    void foreground(bool on, Id t) {
        if (on && !front) ++fg;
        front=on; Reducer::foreground(on,fg,t);
    }
    Id open(Id g, Id t) {
        Id n=Reducer::open(g,t); if (n) producer=g; return n;
    }
    Witness witness() const {return {fg,producer,front,true,Proof::SyntheticQualified};}
    Id visible_epoch(Id t) {return Reducer::visible_epoch(t,witness());}
    bool apply(Id e, Id s, Input k, Id t) {
        return Reducer::accept_action({e,s,fg,k,Proof::SyntheticQualified},t,witness());
    }
};

static unsigned checks=0;
static void ck(bool b, const char* expression, int line) {
    ++checks;
    if (!b) { std::fprintf(stderr,"FAIL line %d: %s\n",line,expression); std::exit(1); }
}
#define CHECK(e) ck(!!(e),#e,__LINE__)
static Record rec(Id g, Id s, Kind k, Id n=0, Proof p=Proof::SyntheticQualified) {
    return {g,s,k,n,p};
}
static void initial(Fixture& r, Kind k=Kind::BaselinePark, Id g=1, Id t=0) {
    r.foreground(true,t); const Id n=r.open(g,t); CHECK(n!=0);
    CHECK(r.record(rec(g,1,k,n),t));
}
static bool key(Fixture& r, Id e, Id s, Input k, Id t) {
    return r.apply(e,s,k,t);
}
static void transitions() {
    Fixture r(10);
    CHECK(r.visible_epoch(0)==0); CHECK(r.open(1,0)==0);
    initial(r,Kind::BaselineOther);
    CHECK(r.visible_epoch(0)==0);
    const Id n=r.issue_fence(1); CHECK(n!=0);
    CHECK(r.record(rec(1,2,Kind::Fence,n),2)); CHECK(r.visible_epoch(2)==0);
    CHECK(r.record(rec(1,3,Kind::EnterPark),3));
    const Id first=r.visible_epoch(3); CHECK(first!=0);
    CHECK(!key(r,first,1,Input::NewPress,3));
    CHECK(!key(r,first,2,Input::Released,3));
    CHECK(key(r,first,3,Input::NewPress,3));
    CHECK(!key(r,first,3,Input::NewPress,3));  // same captured edge
    CHECK(!key(r,first,4,Input::Released,4));
    CHECK(r.record(rec(1,4,Kind::LeavePark),4)); CHECK(r.visible_epoch(4)==0);
    CHECK(!key(r,first,5,Input::NewPress,4));  // direct revocation
    CHECK(r.record(rec(1,5,Kind::LeavePark),5)); // another non-P still closed
    CHECK(r.record(rec(1,6,Kind::EnterPark),5));
    const Id second=r.visible_epoch(5); CHECK(second!=0 && second!=first);
    CHECK(!key(r,first,6,Input::Released,5)); CHECK(!key(r,first,7,Input::NewPress,5));
    CHECK(!key(r,second,8,Input::NewPress,5));
    CHECK(!key(r,second,9,Input::Released,5)); CHECK(!key(r,second,10,Input::Held,5));
    CHECK(!key(r,second,11,Input::NewPress,5));
    CHECK(!key(r,second,12,Input::Released,5)); CHECK(key(r,second,13,Input::NewPress,5));
    CHECK(!key(r,second,14,Input::Released,5)); r.page_changed(5);
    const Id third=r.visible_epoch(5); CHECK(third!=0 && third!=second);
    CHECK(!key(r,second,15,Input::NewPress,5));
    CHECK(!key(r,third,16,Input::NewPress,5));
    CHECK(!key(r,third,17,Input::Released,5)); CHECK(key(r,third,18,Input::NewPress,5));
    CHECK(!key(r,third,19,Input::Released,5));
    CHECK(!key(r,third,20,Input::Unknown,5)); CHECK(!key(r,third,21,Input::NewPress,5));
}
static void fences() {
    // Measured from challenge issuance, not receipt time, even on a delayed baseline.
    Fixture r(10); r.foreground(true,20); const Id b=r.open(8,20);
    CHECK(r.issue_fence(23)==b); CHECK(r.record(rec(8,1,Kind::BaselinePark,b),27));
    CHECK(r.visible_epoch(29)!=0);
    CHECK(!key(r,r.visible_epoch(29),1,Input::Released,29));
    CHECK(!key(r,1,2,Input::NewPress,30)); CHECK(r.visible_epoch(30)==0);
    CHECK(!r.record(rec(8,2,Kind::EnterPark),31)); CHECK(r.open(8,31)==0);
    // On-time response renews only to the new challenge's lower bound.
    Fixture q(10); initial(q); const Id e=q.visible_epoch(0);
    const Id n=q.issue_fence(3); CHECK(q.issue_fence(5)==n);
    CHECK(q.record(rec(1,2,Kind::Fence,n),9)); CHECK(q.visible_epoch(12)==e);
    const Id late=q.issue_fence(12); CHECK(late!=0);
    CHECK(!q.record(rec(1,3,Kind::Fence,late),13)); CHECK(q.visible_epoch(13)==0);
    // A timely, uniquely fenced heartbeat can maintain state through many periods without
    // a single repeated gear record. No new physical action or fresh gear is fabricated.
    Fixture h(10); initial(h);
    const Id e0=h.visible_epoch(0);
    for (Id i=1;i<=30;++i) {
        Id n2=h.issue_fence(5*i); CHECK(n2!=0);
        CHECK(h.record(rec(1,i+1,Kind::Fence,n2),5*i+1));
        CHECK(h.visible_epoch(5*i+1)==e0);
    }
    Fixture t(10); initial(t); CHECK(t.record(rec(1,2,Kind::LeavePark),7));
    CHECK(t.record(rec(1,3,Kind::EnterPark),8)); CHECK(t.visible_epoch(9)!=0);
    CHECK(t.visible_epoch(10)==0); // positive transitions don't extend the fence
    Fixture bad(10); initial(bad); const Id qn=bad.issue_fence(1);
    CHECK(bad.record(rec(1,2,Kind::Fence,qn),2));
    CHECK(!bad.record(rec(1,3,Kind::Fence,qn),3)); CHECK(bad.visible_epoch(3)==0);
    Fixture blank(10); initial(blank); CHECK(!blank.record(rec(1,2,Kind::Fence,0),1));
    CHECK(blank.visible_epoch(1)==0);
    // Mutations always recheck time (even without a render or timeout callback).
    Fixture mut(10); initial(mut); const Id me=mut.visible_epoch(0);
    CHECK(!key(mut,me,1,Input::Released,9)); CHECK(!key(mut,me,2,Input::NewPress,10));
    CHECK(mut.visible_epoch(10)==0);
}
static void reject_and_restart() {
    for (Proof p:{Proof::BridgeCache,Proof::Unverified}) {
        Fixture r(10); r.foreground(true,1); Id b=r.open(1,1);
        CHECK(!r.record(rec(1,1,Kind::BaselinePark,b,p),1)); CHECK(r.visible_epoch(1)==0);
        initial(r,Kind::BaselinePark,2,2); Id n=r.issue_fence(3);
        CHECK(!r.record(rec(2,2,Kind::Fence,n,p),3)); CHECK(r.visible_epoch(3)==0);
    }
    // Explicit faults are terminal for this generation; replays do not revive it.
    for (Loss loss:{Loss::EndOfStream,Loss::QueueOverflow,Loss::Disconnect,Loss::ProducerFault}) {
        Fixture r(10); initial(r); const Id old=r.visible_epoch(0);
        CHECK(!key(r,old,1,Input::Released,1)); r.fault(loss,1); CHECK(r.visible_epoch(1)==0);
        CHECK(!key(r,old,2,Input::NewPress,1)); CHECK(!r.record(rec(1,2,Kind::Fence,1),1));
        CHECK(r.open(1,2)==0); initial(r,Kind::BaselinePark,2,2);
        const Id fresh=r.visible_epoch(2); CHECK(fresh!=0 && fresh!=old);
        CHECK(!key(r,old,3,Input::NewPress,2)); CHECK(!key(r,fresh,4,Input::NewPress,2));
        CHECK(!key(r,fresh,5,Input::Released,2)); CHECK(key(r,fresh,6,Input::NewPress,2));
    }
    for (Record wrong:{
        rec(1,1,Kind::BaselinePark,1), // duplicate
        rec(1,1,Kind::LeavePark),      // conflicting duplicate
        rec(1,3,Kind::Fence,2),        // hidden missed transition
        rec(0,2,Kind::LeavePark),      // stale generation
        rec(2,2,Kind::EnterPark),      // unannounced generation
        rec(1,0,Kind::LeavePark), rec(1,max_id(),Kind::LeavePark),
        rec(1,2,Kind::EnterPark),      // periodic P is not a transition
        rec(1,2,Kind::BaselinePark,2), // second baseline in same generation
        rec(1,2,Kind::Unknown), rec(1,2,Kind::Fence,999), rec(1,2,Kind::LeavePark,2)}) {
        Fixture r(10); initial(r); CHECK(r.issue_fence(1)!=0);
        CHECK(!r.record(wrong,1)); CHECK(r.visible_epoch(1)==0);
        CHECK(!r.record(rec(1,2,Kind::BaselinePark,2),2));
    }
    for (Record wrong:{
        rec(1,1,Kind::BaselinePark,0), rec(1,1,Kind::BaselinePark,2),
        rec(1,1,Kind::EnterPark), rec(1,1,Kind::Fence,1),
        rec(1,7,Kind::BaselinePark,1), rec(2,1,Kind::BaselinePark,1),
        rec(1,0,Kind::BaselinePark,1), rec(1,1,Kind::Unknown)}) {
        Fixture r(10); r.foreground(true,0); CHECK(r.open(1,0)==1);
        CHECK(!r.record(wrong,0)); CHECK(r.visible_epoch(0)==0);
    }
    Fixture fg(10); initial(fg); const Id old=fg.visible_epoch(0);
    CHECK(!key(fg,old,1,Input::Released,0)); fg.foreground(false,1);
    CHECK(fg.visible_epoch(1)==0); CHECK(fg.open(2,1)==0);
    fg.foreground(true,1); CHECK(fg.visible_epoch(1)==0); CHECK(fg.open(1,1)==0);
    CHECK(!fg.record(rec(1,2,Kind::EnterPark),1));
    initial(fg,Kind::BaselineOther,2,1); CHECK(fg.visible_epoch(1)==0);
    CHECK(fg.record(rec(2,2,Kind::EnterPark),1)); CHECK(!key(fg,old,2,Input::NewPress,1));
    Fixture sw(10); initial(sw); const Id newer=sw.open(2,1); CHECK(newer!=0);
    CHECK(sw.visible_epoch(1)==0); CHECK(!sw.record(rec(1,1,Kind::BaselinePark,1),1));
    CHECK(sw.visible_epoch(1)==0); CHECK(sw.open(2,1)==0);
}
static void bounds() {
    Fixture r(10); initial(r,Kind::BaselinePark,1,max_id()-12);
    CHECK(r.visible_epoch(max_id()-3)!=0); CHECK(r.visible_epoch(max_id()-2)==0);
    Fixture late(10); late.foreground(true,1); const Id b=late.open(1,1);
    CHECK(!late.record(rec(1,1,Kind::BaselinePark,b),11)); CHECK(late.visible_epoch(11)==0);
    Fixture reg(10); initial(reg,Kind::BaselinePark,1,8); CHECK(reg.visible_epoch(9)!=0);
    CHECK(reg.visible_epoch(8)==0); CHECK(reg.open(2,10)==0);
    Fixture noz(0); noz.foreground(true,0); CHECK(noz.open(1,0)==0);
    Fixture gn(10); gn.foreground(true,0); CHECK(gn.open(0,0)==0);
    initial(gn,Kind::BaselinePark,max_id(),0); gn.fault(Loss::Disconnect,0);
    CHECK(gn.open(1,0)==0); CHECK(gn.open(max_id(),0)==0);
    Fixture k(10); initial(k); const Id e=k.visible_epoch(0);
    CHECK(!key(k,e,10,Input::Released,1)); CHECK(!key(k,e,9,Input::NewPress,1));
    CHECK(!key(k,e,11,Input::NewPress,1)); CHECK(!key(k,e,12,Input::Released,1));
    CHECK(!key(k,e,0,Input::NewPress,1)); CHECK(!key(k,e,13,Input::NewPress,1));
    CHECK(!key(k,e,14,Input::Released,1)); CHECK(!key(k,e,max_id(),Input::NewPress,1));
}
// Boundary sweep: enumerate all arrival times around cutoff and every failure mode
// at the point a captured button press would otherwise edit.
static void sweeps() {
    for (Id window=1;window<=12;++window) for (Id arrival=0;arrival<=window+1;++arrival) {
        Fixture r(window); r.foreground(true,0); Id b=r.open(4,0);
        CHECK(r.record(rec(4,1,Kind::BaselinePark,b),arrival)==(arrival<window));
        CHECK((r.visible_epoch(arrival)!=0)==(arrival<window));
    }
    for (Id window=1;window<=12;++window) for (Id ix=0;ix<window;++ix)
      for (Id answer=ix;answer<=window+1;++answer) {
        Fixture r(window); initial(r); Id n=r.issue_fence(ix); CHECK(n!=0);
        const bool valid=answer<window;
        CHECK(r.record(rec(1,2,Kind::Fence,n),answer)==valid);
        if (valid) {
            const Id epoch=r.visible_epoch(answer); CHECK(epoch!=0);
            CHECK(!key(r,epoch,1,Input::Released,ix+window-1));
            CHECK(!key(r,epoch,2,Input::NewPress,ix+window)); CHECK(r.visible_epoch(ix+window)==0);
        } else CHECK(r.visible_epoch(answer)==0);
    }
    for (unsigned mode=0;mode<8;++mode) {
        Fixture r(10); initial(r); const Id e=r.visible_epoch(0);
        CHECK(!key(r,e,1,Input::Released,0));
        switch(mode) {
          case 0: CHECK(r.record(rec(1,2,Kind::LeavePark),1)); break;
          case 1: r.foreground(false,1); break;
          case 2: r.fault(Loss::EndOfStream,1); break;
          case 3: r.fault(Loss::QueueOverflow,1); break;
          case 4: r.page_changed(1); break;
          case 5: CHECK(!r.record(rec(1,3,Kind::LeavePark),1)); break;
          case 6: CHECK(r.open(2,1)!=0); break;
          case 7: r.tick(10); break;
        }
        CHECK(!key(r,e,2,Input::NewPress,mode==7 ? 10 : 1));
    }
}
static void raw_witness_cases() {
    const Proof ok=Proof::SyntheticQualified;
    for (unsigned i=0;i<6;++i) {
        Reducer r(20);
        r.foreground(true,10,0); Id b=r.open(30,0);
        CHECK(r.record(rec(30,1,Kind::BaselinePark,b),0));
        Witness before={10,30,true,true,ok};
        Id page=r.visible_epoch(1,before); CHECK(page!=0);
        CHECK(!r.accept_action({page,1,10,Input::Released,ok},1,before));
        // SIGSTOP hid the loss event; an old, already captured push is queued.
        // No stop/fault/reset callback is delivered to the reducer. The fresh
        // outside witness, not a buffered reset event, must block the old push.
        Witness after=before;
        switch(i) {
          case 0: after.interaction=11; break; // stopped and active again
          case 1: after.producer=31; break;    // source/session replaced
          case 2: after.continuous=false; break; // discontinuity/overflow
          case 3: after.foreground=false; break;
          case 4: after.origin=Proof::BridgeCache; break;
          case 5: after.origin=Proof::Unverified; break;
        }
        Key queued={page,2,10,Input::NewPress,ok};
        CHECK(!r.accept_action(queued,2,after)); CHECK(r.visible_epoch(2,before)==0);
        r.foreground(true,10,2); CHECK(r.open(31,2)==0); // reuse cannot resurrect
        r.foreground(true,11,2); b=r.open(31,2); CHECK(b!=0);
        Witness fresh={11,31,true,true,ok}; CHECK(r.visible_epoch(2,fresh)==0);
        CHECK(r.record(rec(31,1,Kind::BaselinePark,b),3));
        Id next=r.visible_epoch(3,fresh); CHECK(next!=0 && next!=page);
        CHECK(!r.accept_action(queued,3,fresh));
        // Even if a dispatch layer updated the page ID, old hardware-origin
        // identity is different. A handler must not invent either identity.
        CHECK(!r.accept_action({next,3,10,Input::Released,ok},3,fresh));
        CHECK(!r.accept_action({next,4,11,Input::NewPress,ok},3,fresh));
        CHECK(!r.accept_action({next,5,11,Input::Released,Proof::Unverified},3,fresh));
        CHECK(!r.accept_action({next,6,11,Input::NewPress,ok},3,fresh));
        CHECK(!r.accept_action({next,7,11,Input::Released,ok},3,fresh));
        CHECK(r.accept_action({next,8,11,Input::NewPress,ok},3,fresh));
    }
}
int main() {
    transitions(); fences(); reject_and_restart(); bounds(); sweeps(); raw_witness_cases();
    std::printf("%u checks passed (synthetic ordered Park stream; no hardware)\n",checks);
}
