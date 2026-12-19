// SPDX-License-Identifier: MPL-2.0
#include "eca.hpp"
#include <assert.h>
#include <stdio.h>

using namespace methanol::zeitronix;
static const Source source = {0xec, false};  // factory defaults, fixture only
static void expect(Reader& r, uint64_t now, State s, int p = -1) {
  const Reading v = r.read(now); assert(v.state == s); assert(v.percent == p);
}
int main() {
  Reader r;
  uint8_t b[8] = {42, 0xff, 1, 2, 3, 4, 5, 0};
  Frame f = {source.id, false, Kind::ClassicData, b, sizeof b, 101};
  expect(r, 100, State::Offline); r.observe(f, 101); expect(r, 101, State::Offline);
  r.start({0x800, false}, 100); expect(r, 100, State::BadConfig);
  r.start({0x8000, true}, 100); expect(r, 100, State::BadConfig);
  r.start(source, 100); expect(r, 100, State::Waiting);

  f.id = 0xed; r.observe(f, 101); expect(r, 101, State::Waiting);
  f.id = source.id; f.extended = true; r.observe(f, 101); expect(r, 101, State::Waiting);
  f.extended = false; f.kind = Kind::Other; r.observe(f, 101); expect(r, 101, State::Waiting);
  f.kind = Kind::ClassicData; f.captured_ms = 100; r.observe(f, 101); expect(r, 101, State::Waiting);
  f.captured_ms = 101; r.observe(f, 102); expect(r, 102, State::Live, 42);
  r.observe(f, 1100); expect(r, 1100, State::Live, 42);  // repeat did not renew
  expect(r, 1101, State::Stale); r.observe(f, 1200); expect(r, 1200, State::Stale);
  f.captured_ms = 1201; b[0] = 0; r.observe(f, 1201); expect(r, 1201, State::Live, 0);
  b[0] = 1; r.observe(f, 1201); expect(r, 1201, State::Invalid);  // conflicting duplicate
  b[0] = 0; r.observe(f, 1201); expect(r, 1201, State::Invalid);
  f.captured_ms = 1202; b[0] = 100; r.observe(f, 1202); expect(r, 1202, State::Live, 100);
  f.captured_ms = 1203; b[7] = 1; r.observe(f, 1203); expect(r, 1203, State::Fault);
  f.captured_ms = 1202; b[7] = 0; r.observe(f, 1204); expect(r, 1204, State::Fault);
  f.captured_ms = 9999; r.observe(f, 1205); expect(r, 1205, State::Invalid);
  f.captured_ms = 1206; b[0] = 17; r.observe(f, 1206); expect(r, 1206, State::Live, 17);
  expect(r, 1205, State::ClockError); r.observe(f, 1207); expect(r, 1207, State::ClockError);
  r.stop(); r.start(source, 1208); r.observe(f, 1210); expect(r, 1210, State::Waiting);
  f.captured_ms = 1211; f.bytes = 0; r.observe(f, 1211); expect(r, 1211, State::Invalid);

  r.start({0x7fff, true}, 0); b[0] = 23; f.id = 0x7fff; f.extended = true; f.bytes = b;
  f.captured_ms = 1; r.observe(f, 1); expect(r, 1, State::Live, 23);
  for (size_t n = 0; n <= 64; ++n) {
    ++f.captured_ms; f.size = n; r.observe(f, f.captured_ms);
    expect(r, f.captured_ms, n == 8 ? State::Live : State::Invalid, n == 8 ? 23 : -1);
  }
  f.size = 8; r.start(source, 0); f.id = source.id; f.extended = false; f.captured_ms = 0;
  for (unsigned pct = 0; pct < 256; ++pct) for (unsigned status = 0; status < 256; ++status) {
    ++f.captured_ms; b[0] = static_cast<uint8_t>(pct); b[7] = static_cast<uint8_t>(status);
    r.observe(f, f.captured_ms);
    State want = status == 1 ? State::Fault : status != 0 || pct > 100 ? State::Invalid : State::Live;
    expect(r, f.captured_ms, want, want == State::Live ? static_cast<int>(pct) : -1);
  }
  // Subtraction, not capture + timeout: no overflow near max monotonic tick.
  r.start(source, UINT64_MAX - 1000); b[0] = 54; b[7] = 0; f.captured_ms = UINT64_MAX - 999;
  r.observe(f, UINT64_MAX); expect(r, UINT64_MAX, State::Live, 54);
  puts("ECA decode + freshness: all fixtures and 65,536 percent/status pairs passed.");
}
