// SPDX-License-Identifier: MPL-2.0
#include "shadow.hpp"
#include <assert.h>
#include <stdio.h>
using namespace parkshadow;
struct Reader {
  unsigned reads=0;
  uint64_t seq=11;
  bool available=true;
  const char* payload="{\"gear\":3}";
  bool read(const char* key,char* dst,size_t cap,uint64_t* n) {
    assert(!strcmp(key,"driving.gear") && strlen(payload)<cap);
    ++reads; strcpy(dst,payload); *n=seq; return available;
  }
};
int main() {
  char token[80];
  for (unsigned n=0;n<=65537;++n) {
    snprintf(token,sizeof(token),"{\"gear\":%u}",n);
    assert(classify(token)==(n==3 ? ReportedPark : n==1 || n==2 || (n>=5&&n<=12)
           ? ReportedOther : Unknown));
  }
  const char* invalid[]={nullptr,"","3","{\"gear\":03}","{\"gear\":-3}","{\"gear\":3.0}",
     "{\"gear\":\"3\"}","{\"Gear\":3}","{\"gear\":3}junk","{\"gear\":3","{\"gear\":3,\"gear\":2}",
     "{\"gear\":3e0}","{\"gear\":99999999999999999999999}"};
  for (const char* s:invalid) assert(classify(s)==Unknown);
  Reader r; Shadow v;
  v.step(100,r); assert(r.reads==0 && v.phase()==Idle && v.report()==Waiting);
  v.begin(100); v.step(100,r); assert(v.report()==CandidatePark && !v.advanced());
  r.seq++; v.step(1100,r); assert(v.report()==CandidatePark && v.advanced());
  r.seq++; r.payload="{\"gear\":2}"; v.step(2100,r); assert(v.report()==CandidateEnded);
  v.step(3100,r); assert(v.report()==CandidateEnded);
  r.seq++; r.payload="{\"gear\":4}"; v.step(4100,r); assert(v.report()==Unrecognized);
  r.seq++; r.payload="{\"gear\":3}"; v.step(5100,r); assert(v.report()==CandidatePark);
  v.step(6100,r); v.step(7100,r); v.step(8100,r); assert(v.report()==Waiting);
  v.step(9100,r); v.step(10100,r); assert(v.phase()==Finished && v.report()==Waiting && r.reads==10);
  v.begin(20000); v.step(20000,r); assert(r.reads==10);
  Shadow reset; assert(reset.report()==Waiting && !reset.advanced());
  Shadow unknown; unknown.begin(7); r.payload="{\"gear\":3junk}"; unknown.step(7,r); assert(unknown.report()==Unrecognized);
  r.payload="{\"gear\":3}"; r.available=false;
  Shadow missing; missing.begin(100); missing.step(100,r); assert(missing.report()==Unavailable);
  r.available=true; missing.step(1100,r); assert(missing.report()==CandidatePark && !missing.advanced());
  r.available=false; missing.step(2100,r); assert(missing.report()==Interrupted);
  r.available=true; r.seq++; missing.step(3100,r); assert(missing.report()==Interrupted);
  Shadow roll; roll.begin(100); roll.step(100,r); r.seq--; roll.step(1100,r); assert(roll.report()==Interrupted);
  Shadow mutate; mutate.begin(100); mutate.step(100,r); r.payload="{\"gear\":2}"; mutate.step(1100,r);
  assert(mutate.report()==Interrupted);
  Shadow zero; zero.begin(0); assert(zero.phase()==Aborted);
  Shadow stall; stall.begin(100); for(unsigned i=0;i<125;++i) stall.step(100,r); assert(stall.phase()==Aborted);
  Shadow gap; gap.begin(1); gap.step(2,r); gap.step(2503,r); assert(gap.phase()==Aborted);
  Shadow revoked; revoked.begin(1); revoked.step(2,r); revoked.cancel();
  const auto n=r.reads; revoked.step(100,r); assert(revoked.phase()==Aborted && revoked.report()==Waiting && r.reads==n);
  puts("shadow: conservative display enum, candidate ending, repeat/stall, missing/malformed, interruption, restart, clock bounds, no reads before/after passed");
}
