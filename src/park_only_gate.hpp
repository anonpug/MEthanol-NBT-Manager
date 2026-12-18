// SPDX-License-Identifier: MPL-2.0
#ifndef METHANOL_PARK_ONLY_GATE_HPP
#define METHANOL_PARK_ONLY_GATE_HPP

#include "target_context.hpp"

namespace methanol {
namespace target {

// A source ID alone authenticates nothing. Leave this unconfigured until a
// reviewed adapter reports *engaged transmission Park* (not selector intent),
// with contiguous producer sequence numbers and original sample times mapped
// to our monotonic clock. A cache read or Manager reply is not a new sample.
struct ParkOnlyPolicy {
  Source park_source;
  uint32_t park_max_age_ms;  // exclusive; zero disables editing
};

// A single-threaded predicate for the manual planner, not a vehicle adapter.
// The owning session must authenticate and independently expire foreground
// ownership, recheck before replacing a sample and immediately before edits.
class ParkOnlyGate {
 public:
  explicit ParkOnlyGate(ParkOnlyPolicy policy = {}) : policy_(policy) {}
  ParkOnlyGate(const ParkOnlyGate&) = delete;
  ParkOnlyGate& operator=(const ParkOnlyGate&) = delete;

  // Pass Foreground only for a verified visible, focused, unpreempted view.
  // A SHOW request, drawn frame, or absence of a hide is not sufficient.
  void set_view(View view, uint64_t now) {
    if (!clock_ok(now)) return;
    const bool foreground = view == View::Foreground;
    if (foreground_ != foreground) revoke(now);
    foreground_ = foreground;
  }

  void observe(const ParkObservation& reading, uint64_t now) {
    if (!clock_ok(now) || policy_.park_source == Source::Unknown ||
        !policy_.park_max_age_ms) return;

    expire(now);  // Observe the loss even if a delayed frame arrives first.
    const Stamp& s = reading.stamp;
    if (s.source != policy_.park_source) {
      revoke(now);  // an unexpected sender cannot advance the trusted sequence
      return;
    }
    if (!s.sequence || !s.sampled_ms || s.sampled_ms > now) {
      if (s.sequence > sequence_) sequence_ = s.sequence;
      revoke(now);
      return;
    }
    if (s.sequence == sequence_ && s.sampled_ms == sampled_) {
      if (s.quality != quality_ || reading.gear != gear_) revoke(now);
      return;  // An identical reread can neither extend nor restore a grant.
    }
    if (s.sequence <= sequence_ || s.sampled_ms <= sampled_) {
      // Keep high-water marks even for an unusable event. A producer cannot
      // replay the same sequence later with a more convenient timestamp.
      if (s.sequence > sequence_) sequence_ = s.sequence;
      if (s.sampled_ms > sampled_) sampled_ = s.sampled_ms;
      revoke(now);
      return;
    }
    // A gap could hide a transition out of Park. Discard this frame and
    // terminate the old lease, even if both ends of the gap say Park.
    const bool gap = sequence_ && s.sequence - sequence_ != 1;
    sequence_ = s.sequence;
    sampled_ = s.sampled_ms;
    quality_ = s.quality;
    gear_ = reading.gear;

    if (gap || quality_ != Quality::Verified || gear_ != Gear::Park ||
        !foreground_ || sampled_ <= after_ || now - sampled_ >= policy_.park_max_age_ms) {
      revoke(now);
      return;
    }
    granted_ = true;
  }

  bool allows_edit(uint64_t now) {
    if (!clock_ok(now) || !foreground_ || !granted_) return false;
    expire(now);
    return granted_;
  }

 private:
  const ParkOnlyPolicy policy_;
  uint64_t sequence_ = 0, sampled_ = 0, last_now_ = 0, after_ = 0;
  Quality quality_ = Quality::Unknown;
  Gear gear_ = Gear::Unknown;
  bool foreground_ = false, granted_ = false, clock_failed_ = false;

  void expire(uint64_t now) {
    if (granted_ && now - sampled_ >= policy_.park_max_age_ms) revoke(now);
  }

  void revoke(uint64_t now) {
    granted_ = false;
    after_ = now;  // ambiguous same-millisecond evidence cannot restore a grant
  }
  bool clock_ok(uint64_t now) {
    // A broken time domain cannot be reconciled by reading the clock again.
    if (!now || now < last_now_) clock_failed_ = true;
    if (clock_failed_) return false;
    last_now_ = now;
    return true;
  }
};

}  // namespace target
}  // namespace methanol
#endif
