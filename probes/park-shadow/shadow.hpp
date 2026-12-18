// SPDX-License-Identifier: MPL-2.0
#ifndef ME_PARK_SHADOW_HPP
#define ME_PARK_SHADOW_HPP
#include <stdint.h>
#include <string.h>

namespace parkshadow {
enum Gear { Unknown, ReportedPark, ReportedOther };
enum Phase { Idle, Observing, Finished, Aborted };
enum State { Waiting, Unavailable, Unrecognized, CandidatePark, CandidateOther, CandidateEnded, Interrupted };
static constexpr char kProperty[] = "driving.gear";
static inline Gear classify(const char* p) {
  static constexpr char prefix[] = "{\"gear\":";
  if (!p || strncmp(p,prefix,sizeof(prefix)-1)) return Unknown;
  p += sizeof(prefix)-1;
  if (*p < '0' || *p > '9' || (*p == '0' && p[1] >= '0' && p[1] <= '9')) return Unknown;
  unsigned v=0, n=0;
  do {
    if (++n > 5) return Unknown;
    v = v*10 + static_cast<unsigned>(*p++ - '0');
  } while (*p >= '0' && *p <= '9');
  if (v > 65535 || p[0] != '}' || p[1] != 0) return Unknown;
  // MShift v2.0.1 shift_view.h display convention only; not transmission authority.
  return v == 3 ? ReportedPark : (v == 1 || v == 2 || (5 <= v && v <= 12)) ? ReportedOther : Unknown;
}

// No success/approval state, train-control dependency, or storage.
// No sequence transition proves anything about the physical vehicle.
class Shadow {
 public:
  Phase phase() const { return phase_; }
  State report() const { return state_; }
  bool advanced() const { return advanced_; }
  void begin(uint64_t now) {
    if (phase_ != Idle) return;
    if (!now) { cancel(); return; }
    start_ = tick_ = sampled_ = now;
    phase_ = Observing;
  }
  void cancel() {
    *this = Shadow();
    phase_ = Aborted;
  }
  template <typename Reader> void step(uint64_t now, Reader& r) {
    if (phase_ != Observing) return;
    if (!now || now < tick_ || now - tick_ > 2500 || ++steps_ > 600) { cancel(); return; }
    if (now == tick_) { if (++unchanged_ > 120) { cancel(); return; } }
    else { unchanged_ = 0; }
    tick_ = now;
    if (now - start_ >= 10000) { phase_ = Finished; return; }
    if (polled_ && now - sampled_ < 1000) return;
    polled_ = true; sampled_ = now;
    char text[201] = {};
    uint64_t seq = 0;
    const bool got = r.read(kProperty,text,sizeof(text),&seq);
    ingest(got && seq,seq,got ? classify(text) : Unknown,now);
  }
 private:
  void ingest(bool ok,uint64_t seq,Gear gear,uint64_t now) {
    if (state_ == Interrupted) return;
    if (!ok) {
      state_ = seen_ ? Interrupted : Unavailable;
      return;
    }
    if (seen_ && (seq < seq_ || (seq == seq_ && gear != shown_))) {
      state_ = Interrupted;
      return;
    }
    if (seen_ && seq == seq_) {
      // A repeated publication can be described as waiting, never current P.
      if (now - publication_ >= 2500) {
        state_ = gear == Unknown ? Unrecognized : Waiting;
        prior_candidate_ = false;
      }
      return;
    }
    const bool left = prior_candidate_ && gear == ReportedOther;
    advanced_ = seen_;
    seen_ = true; seq_ = seq; shown_ = gear; publication_ = now;
    state_ = gear == ReportedPark ? CandidatePark : gear == ReportedOther
             ? (left ? CandidateEnded : CandidateOther) : Unrecognized;
    prior_candidate_ = gear == ReportedPark;
  }
  Phase phase_ = Idle;
  State state_ = Waiting;
  Gear shown_ = Unknown;
  uint64_t start_ = 0, tick_ = 0, sampled_ = 0, seq_ = 0, publication_ = 0;
  unsigned steps_ = 0, unchanged_ = 0;
  bool polled_ = false, seen_ = false, advanced_ = false, prior_candidate_ = false;
};
} // namespace parkshadow
#endif
