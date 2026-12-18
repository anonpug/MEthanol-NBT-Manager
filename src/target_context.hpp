// SPDX-License-Identifier: MPL-2.0
#ifndef METHANOL_TARGET_CONTEXT_HPP
#define METHANOL_TARGET_CONTEXT_HPP

#include <stdint.h>

namespace methanol {
namespace target {

// These are application-owned provenance IDs for independently verified
// signals, not raw BMW encodings. Two confirmed signals may share a transport.
enum class Source : uint32_t { Unknown = 0 };
enum class Quality : uint8_t { Unknown, Verified, Conflicting };
enum class Gear : uint8_t { Unknown, Park, NotPark };
enum class View : uint8_t { Unknown, Foreground, Hidden, Unfocused, Preempted };

struct Stamp {
  Source source;
  uint64_t sequence;   // nonzero and increasing on actual observations only
  uint64_t sampled_ms; // producer's nonzero monotonic time, mapped to now's clock
  Quality quality;
};

struct ParkObservation {
  Stamp stamp;
  Gear gear;
  ParkObservation(Stamp evidence, Gear value) : stamp(evidence), gear(value) {}
};

struct SpeedObservation {
  Stamp stamp;
  int64_t exact_value;
  // Preserve exact zero in the verified producer's own resolution. Never round,
  // truncate or coerce unknown speed to zero while adapting a value.
  SpeedObservation(Stamp evidence, int64_t value) : stamp(evidence), exact_value(value) {}
};

// Leave the policy unconfigured until the sources, encodings, clocks and
// timing limits have been verified on the intended firmware. A zero max age
// disables the gate; zero skew requires the same producer millisecond.
struct EditPolicy {
  Source park_source, speed_source;
  uint32_t park_max_age_ms, speed_max_age_ms, max_pair_skew_ms;
};

// Only a predicate for a future runtime adapter. No provider, raw value map,
// telemetry, persistence or planner action belongs here. Use on one thread,
// rechecking the predicate at the point of every edit (not a cached permit).
class EditGate {
 public:
  explicit EditGate(EditPolicy policy = EditPolicy{})
      : policy_(policy), configured_(policy.park_source != Source::Unknown &&
          policy.speed_source != Source::Unknown && policy.park_source != policy.speed_source &&
          policy.park_max_age_ms != 0 && policy.speed_max_age_ms != 0),
        park_{}, speed_{}, last_now_(0), after_(0), foreground_(false), clock_failed_(false) {}

  EditGate(const EditGate&) = delete;
  EditGate& operator=(const EditGate&) = delete;

  // Foreground must be positively known visible, focused and not preempted.
  // A request to bring a window forward is not evidence that it has focus.
  // Internal page changes are not external view changes.
  void set_view(View view, uint64_t now) {
    if (!clock_ok(now)) return;
    const bool foreground = view == View::Foreground;
    if (foreground_ != foreground) after_ = now;
    foreground_ = foreground;
  }

  void observe(const ParkObservation& reading, uint64_t now) {
    accept(park_, policy_.park_source, reading.stamp, reading.gear == Gear::Park, now);
  }

  void observe(const SpeedObservation& reading, uint64_t now) {
    accept(speed_, policy_.speed_source, reading.stamp, reading.exact_value == 0, now);
  }

  bool allows_edit(uint64_t now) {
    if (!clock_ok(now) || !configured_ || !foreground_ ||
        !fresh(park_, now, policy_.park_max_age_ms) ||
        !fresh(speed_, now, policy_.speed_max_age_ms)) return false;
    const uint64_t a = park_.sampled_ms, b = speed_.sampled_ms;
    return (a >= b ? a - b : b - a) <= policy_.max_pair_skew_ms;
  }

 private:
  struct Watermark {
    uint64_t sequence, sampled_ms;
    bool affirmative;
  };

  const EditPolicy policy_;
  const bool configured_;
  Watermark park_, speed_;
  uint64_t last_now_, after_;
  bool foreground_, clock_failed_;

  bool clock_ok(uint64_t now) {
    // A failed read or clock regression must not revive retained evidence.
    if (!now || now < last_now_) clock_failed_ = true;
    if (clock_failed_) return false;
    last_now_ = now;
    return true;
  }

  bool fresh(const Watermark& w, uint64_t now, uint32_t max_age_ms) const {
    // Same-ms evidence cannot prove it was collected after a context change.
    return w.affirmative && w.sampled_ms > after_ && w.sampled_ms <= now &&
           now - w.sampled_ms < max_age_ms;
  }

  void accept(Watermark& w, Source expected, const Stamp& stamp, bool safe, uint64_t now) {
    if (!clock_ok(now) || !configured_) return;
    if (stamp.source != expected || !stamp.sequence || !stamp.sampled_ms || stamp.sampled_ms > now) {
      after_ = now;
      return;
    }
    const bool affirmative = stamp.quality == Quality::Verified && safe;
    if (stamp.sequence == w.sequence && stamp.sampled_ms == w.sampled_ms) {
      if (affirmative != w.affirmative) after_ = now;
      return;  // the same observation is never newer because it was reread
    }
    if (stamp.sequence <= w.sequence || stamp.sampled_ms <= w.sampled_ms) {
      after_ = now;
      return;
    }
    w = {stamp.sequence, stamp.sampled_ms, affirmative};
    // Any negative or contradictory observation revokes both current proofs.
    // Keep production watermarks so the old observations cannot re-arm it.
    if (!affirmative) after_ = now;
  }
};

}  // namespace target
}  // namespace methanol

#endif
