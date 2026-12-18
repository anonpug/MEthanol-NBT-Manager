// SPDX-License-Identifier: MPL-2.0
#ifndef ME_PARK_PROBE_HPP
#define ME_PARK_PROBE_HPP
#include <stdint.h>
#include <string.h>
namespace meprobe {
enum Value { NoValue, BadShape, UnmappedGear, ZeroToken, NonzeroToken };
enum Sequence { NoSequence, Baseline, Advanced, Interrupted };
enum Phase { Idle, Collecting, Snapshot, Aborted };
static inline const char* property(unsigned i) { return i == 0 ? "driving.gear" : "driving.speedActual"; }
// Accept the exact integer object v0.42's phoneCarValue consumes, not arbitrary
// JSON (or a partial string). Deliberately retain no gear number or actual speed.
static inline Value classify(unsigned i, const char* s) {
  if (!s || i > 1) return BadShape;
  const char* prefix = i == 0 ? "{\"gear\":" : "{\"speedActual\":";
  const size_t n = strlen(prefix);
  if (strncmp(s, prefix, n)) return BadShape;
  s += n;
  if (*s < '0' || *s > '9' || (*s == '0' && s[1] >= '0' && s[1] <= '9')) return BadShape;
  unsigned v = 0, digits = 0;
  do {
    if (++digits > 5) return BadShape;
    v = v * 10 + static_cast<unsigned>(*s++ - '0');
  } while (*s >= '0' && *s <= '9');
  if (v > 65535 || s[0] != '}' || s[1] != 0) return BadShape;
  return i == 0 ? UnmappedGear : v == 0 ? ZeroToken : NonzeroToken;
}
struct Stream {
  Value value;
  Sequence seq;
  uint64_t previous;
  bool have_previous;
  Stream() : value(NoValue), seq(NoSequence), previous(0), have_previous(false) {}
  void accept(bool ok, uint64_t at, Value v) {
    if (!ok || at == 0) {
      if (have_previous) seq = Interrupted;
      value = NoValue;
      previous = 0;
      have_previous = false;
      return;
    }
    // Even an unsupported shape is a transport observation, never a gear/speed.
    value = v;
    if (have_previous && at < previous) seq = Interrupted;
    else if (seq != Interrupted) {
      if (!have_previous) seq = Baseline;
      else if (at > previous) seq = Advanced;
    }
    previous = at;
    have_previous = true;
  }
};
class Probe {
 public:
  Phase phase;
  Stream rows[2];
  Probe() : phase(Idle), start_(0), last_(0), tick_(0), turns_(0), same_(0), polled_(false) {}
  void begin(uint64_t now) {
    if (phase != Idle) return;
    if (!now) { cancel(); return; }
    phase = Collecting; start_ = last_ = tick_ = now;
  }
  void cancel() {
    rows[0] = Stream(); rows[1] = Stream(); phase = Aborted;
  }
  template <typename Reader> void step(uint64_t now, Reader& reader) {
    if (phase != Collecting) return;
    // A suspend, clock error, or slow sample ends the window; no saved state.
    // nanosleep still yields between steps. The loop budgets bound a frozen
    // or implausibly slow clock independently of what that clock reports.
    if (!now || now < tick_ || now - last_ > 2500 || ++turns_ > 600) { cancel(); return; }
    if (now == tick_) { if (++same_ > 120) { cancel(); return; } }
    else { same_ = 0; }
    tick_ = now;
    if (now - start_ >= 10000) { phase = Snapshot; return; }
    if (polled_ && now - last_ < 1000) return;
    last_ = now; polled_ = true;
    for (unsigned i = 0; i < 2; ++i) {
      char buf[201] = {};
      uint64_t at = 0;
      const bool ok = reader.read(property(i), buf, sizeof(buf), &at);
      rows[i].accept(ok, at, ok ? classify(i, buf) : NoValue);
    }
  }
 private:
  uint64_t start_, last_, tick_;
  unsigned turns_, same_;
  bool polled_;
};
} // namespace meprobe
#endif
