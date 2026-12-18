// SPDX-License-Identifier: MPL-2.0
#include "probe.hpp"
#include <assert.h>
#include <stdio.h>
#include <string.h>
using namespace meprobe;
struct Source {
  unsigned reads[2];
  bool ok[2]; uint64_t seq[2]; const char* text[2];
  Source() : reads{0,0}, ok{true,true}, seq{4,9}, text{"{\"gear\":2}","{\"speedActual\":0}"} {}
  bool read(const char* name,char* dst,size_t cap,uint64_t* n) {
    const unsigned i = !strcmp(name, "driving.gear") ? 0 : 1;
    assert(!strcmp(name, i ? "driving.speedActual" : "driving.gear")); ++reads[i];
    *n=seq[i]; assert(strlen(text[i]) < cap); strcpy(dst,text[i]); return ok[i];
  }
};
int main() {
  assert(classify(0,"{\"gear\":0}")==UnmappedGear);
  assert(classify(0,"{\"gear\":65535}")==UnmappedGear);
  assert(classify(1,"{\"speedActual\":0}")==ZeroToken);
  assert(classify(1,"{\"speedActual\":65535}")==NonzeroToken);
  const char* bad[]={NULL,"","{}","{\"gear\":1}","{\"speedActual\":-0}","{\"speedActual\":00}",
    "{\"speedActual\":65536}","{\"speedActual\":99999999999}","{\"speedActual\":0}x",
    "{\"speedActual\":0.1}","{\"speedActual\":\"0\"}","{\"speedActual\":0,\"speedActual\":1}",
    "0","garbage","{\"speedActual\":0","{\"speedActual\":1e1}","{\"speedActual\":}"};
  for (auto s:bad) assert(classify(1,s)==BadShape);
  Source r; Probe p;
  p.step(100,r); assert(r.reads[0]==0 && r.reads[1]==0);
  p.begin(100); p.step(100,r); assert(p.rows[0].seq==Baseline && p.rows[1].seq==Baseline);
  r.seq[1]=13; p.step(1099,r); assert(r.reads[1]==1);
  p.step(1100,r); assert(p.rows[0].seq==Baseline && p.rows[1].seq==Advanced);
  r.seq[1]=14; r.seq[0]=8; p.step(2100,r);
  assert(p.rows[0].seq==Advanced && p.rows[0].value==UnmappedGear);
  r.seq[0]=3; r.text[1]="{\"speedActual\":5}"; p.step(3100,r);
  assert(p.rows[0].seq==Interrupted && p.rows[1].value==NonzeroToken);
  r.ok[1]=false; p.step(4100,r); assert(p.rows[1].value==NoValue && p.rows[1].seq==Interrupted);
  r.ok[1]=true; r.text[1]="x"; r.seq[1]=31; p.step(5100,r);
  assert(p.rows[1].value==BadShape && p.rows[1].seq==Interrupted);
  for(uint64_t t=6100;t<=10100;t+=1000) p.step(t,r);
  assert(p.phase==Snapshot && r.reads[0]==10 && r.reads[1]==10);
  p.begin(11500); p.step(15000,r); assert(r.reads[0]==10 && p.phase==Snapshot);
  Probe newLaunch; assert(newLaunch.phase==Idle && newLaunch.rows[0].value==NoValue);
  newLaunch.begin(30); newLaunch.step(30,r); newLaunch.step(29,r);
  assert(newLaunch.phase==Aborted && newLaunch.rows[0].value==NoValue);
  Probe suspend; suspend.begin(1); suspend.step(1,r); suspend.step(2601,r);
  assert(suspend.phase==Aborted && suspend.rows[1].seq==NoSequence);
  Probe invalid; r.seq[0]=0; invalid.begin(1); invalid.step(1,r);
  assert(invalid.rows[0].value==NoValue && invalid.rows[0].seq==NoSequence);
  Probe stop; stop.begin(1); stop.cancel(); auto reads=r.reads[0];
  stop.step(100,r); assert(stop.phase==Aborted && r.reads[0]==reads);
  Probe noClock; noClock.begin(0); noClock.step(11,r);
  assert(noClock.phase==Aborted && r.reads[0]==reads);
  Probe lostClock; lostClock.begin(1); lostClock.step(0,r); assert(lostClock.phase==Aborted);
  Probe stuck; stuck.begin(100); for(unsigned t=0;t<140;++t) stuck.step(100,r);
  assert(stuck.phase==Aborted && r.reads[0]==reads+1);
  Probe reverse; reverse.begin(100); reverse.step(100,r); reverse.step(190,r); reverse.step(170,r);
  assert(reverse.phase==Aborted);
  Probe slow; slow.begin(1); for(unsigned t=1;t<650;++t) slow.step(t,r); assert(slow.phase==Aborted);
  puts("model: strict shapes, independent sequences, gaps, bounds, no reads before/after, no retained samples passed");
}
