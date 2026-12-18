// SPDX-License-Identifier: MPL-2.0
#ifndef METHANOL_TARGET_MANUAL_SESSION_HPP
#define METHANOL_TARGET_MANUAL_SESSION_HPP

#include "park_only_gate.hpp"
#include "planner_access.hpp"
#include "workspace.hpp"

namespace methanol {
namespace target {

struct ManualPolicy {
  ParkOnlyPolicy parked;
  Source foreground_source;
  uint32_t foreground_max_age_ms;
  Source controller_source;
  uint32_t controller_max_age_ms;
};

struct ViewObservation {
  Stamp stamp;
  View value;
};

enum class InputEdge : uint8_t { Unknown, Neutral, NewAction, Discontinuity };

struct InputObservation {
  Stamp stamp;
  uint64_t epoch, page;  // captured with the action, not filled in after a drain
  InputEdge edge;
};

// Manual, Park-only planner. Remains unwired until an adapter can independently
// authenticate engaged transmission Park, foreground ownership, and fresh physical
// input. There is no speed input. A selector request, an unmapped gear number,
// cached Manager reads, SHOW, or a local receipt time do not prove these facts.
class ManualSession {
 public:
  using Clock = uint64_t (*)();  // Manager-supported local monotonic clock.

  explicit ManualSession(Clock clock = nullptr, ManualPolicy policy = {})
      : clock_(clock), policy_(policy), gate_(policy.parked) {
    // Select manual entries without implying actual measured values.
    model_.state.prefs.ethanol_manual = model_.state.prefs.level_manual = 1;
  }

  ManualSession(const ManualSession&) = delete;
  ManualSession& operator=(const ManualSession&) = delete;

  void observe(const ParkObservation& event) {
    const uint64_t now = time();
    sync(now);  // Catch a lapse before a replacement reading could hide it.
    gate_.observe(event, now);
    sync(now);
  }
  void observe(const ViewObservation& event) {
    const uint64_t now = time();
    sync(now);
    const Stamp& s = event.stamp;
    if (!foreground_configured() || !now || s.source != policy_.foreground_source ||
        !s.sequence || !s.sampled_ms || s.sampled_ms > now ||
        now - s.sampled_ms >= policy_.foreground_max_age_ms) {
      if (foreground_configured() && s.source == policy_.foreground_source)
        consume(view_seq_, view_at_, s, now);
      drop_view(now);
      return;
    }
    const bool says_foreground = s.quality == Quality::Verified && event.value == View::Foreground;
    const bool affirmative = says_foreground && s.sampled_ms > view_after_;
    if (s.sequence == view_seq_ && s.sampled_ms == view_at_) {
      if (affirmative != view_positive_) drop_view(now);
      return;  // A duplicate never extends a foreground lease or rearms it.
    }
    if (s.sequence <= view_seq_ || s.sampled_ms <= view_at_) {
      consume(view_seq_, view_at_, s, now);
      drop_view(now);
      return;
    }
    if (view_positive_ && s.sequence - view_seq_ != 1) {
      // A skipped foreground event may have been a preemption. Do not let
      // the next observed foreground frame quietly keep the old workspace.
      view_seq_ = s.sequence;
      view_at_ = s.sampled_ms;
      drop_view(now);
      return;
    }
    view_seq_ = s.sequence;
    view_at_ = s.sampled_ms;
    view_positive_ = affirmative;
    if (!says_foreground && now > view_after_) view_after_ = now;
    gate_.set_view(affirmative ? View::Foreground : View::Unknown, now);
    sync(now);
  }

  // Local shutdown/focus/preemption denial can never grant permission.
  void revoke() { drop_view(time()); }

  PlannerAccess refresh() { return sync(time()); }

  // Call after successful presentation (not before drawing). A request or a
  // failed/unchanged render must not give queued controls a new destination.
  bool presented(uint64_t epoch, uint64_t page) {
    const PlannerAccess a = refresh();
    if (!a.available || a.epoch != epoch || !page || page <= page_) return false;
    page_ = page;
    presentation_at_ = a.now;
    return true;
  }

  // Called only for trusted, bound input, before it enters a gesture queue.
  // The SDK's derived NavEvent by itself is not an authenticated observation.
  // The callback handles exactly this synchronous physical action.
  template<typename Action>
  bool dispatch(const InputObservation& event, Action action) {
    const uint64_t now = time();
    const PlannerAccess a = sync(now);
    const Stamp& s = event.stamp;
    const bool from_controller = policy_.controller_source != Source::Unknown &&
                                 s.source == policy_.controller_source;
    // A controller fault is not a UI action: it can revoke even without a
    // presented-page ticket. Never turn a faulty frame into a grant on replay.
    if (from_controller &&
        (s.quality != Quality::Verified || !s.sequence || !s.sampled_ms || s.sampled_ms > now ||
         now - s.sampled_ms >= policy_.controller_max_age_ms ||
         (event.edge != InputEdge::Neutral && event.edge != InputEdge::NewAction))) {
      consume(input_seq_, input_at_, s, now);
      input_edge_ = InputEdge::Unknown;
      drop_view(now);
      return false;
    }
    if (!from_controller) {
      if (a.available && page_ && a.epoch == event.epoch) drop_view(now);
      return false;
    }
    if (s.sequence == input_seq_ && s.sampled_ms == input_at_) {
      if (event.edge != input_edge_) drop_view(now);
      return false;  // One producer event, at most one physical action.
    }
    if (s.sequence <= input_seq_ || s.sampled_ms <= input_at_ ||
        (input_stream_ && s.sequence - input_seq_ != 1)) {
      consume(input_seq_, input_at_, s, now);
      input_edge_ = InputEdge::Unknown;
      drop_view(now);  // Do not infer a release across a transport gap.
      return false;
    }
    // Consume an authenticated report even if it had no valid destination.
    // A later enqueue must not retag the same physical press to a new frame.
    input_stream_ = a.available;
    input_seq_ = s.sequence;
    input_at_ = s.sampled_ms;
    input_edge_ = event.edge;
    if (dispatching_ || !a.available || !page_ || event.epoch != a.epoch ||
        event.page != page_ || s.sampled_ms <= presentation_at_) {
      input_armed_ = false;
      return false;
    }
    if (event.edge == InputEdge::Neutral) {
      input_armed_ = true;
      return false;
    }
    if (!input_armed_) return false;
    dispatching_ = true;
    action();
    dispatching_ = false;
    return true;
  }

 private:
  template<typename Session> friend class ::methanol::PlannerUi;

  static constexpr bool Synthetic = false;
  static constexpr bool LiveSources = false;
  bool input_allowed() const { return dispatching_; }
  Workspace& model() { return model_; }
  const char* settings_notice() const { return "Manual only. Verify your fuel inputs."; }
  const char* footer() const { return "Parked use | Manual fuel inputs"; }
  const char* ethanol_source(bool) const { return "Manual"; }
  const char* dashboard_source(bool) const { return "Manual"; }
  const char* auto_level_source(const me_view&) const { return "Unavailable"; }
  const char* sample_label(bool) const { return nullptr; }
  void sample(bool) {}  // No producer for readings in the manual target.
  bool pump_known(unsigned i) const { return (pumps_entered_ & (1u << i)) != 0; }
  void pump_entered(unsigned i) {
    pumps_entered_ |= 1u << i;
    model_.state.pump_confirmed = 0;
  }
  void profile_loaded() {
    pumps_entered_ = 3;
    model_.state.pump_confirmed = 0;
  }
  void reset_pumps() { pumps_entered_ = 0; }

  const Clock clock_;
  const ManualPolicy policy_;
  ParkOnlyGate gate_;
  Workspace model_;
  uint64_t epoch_ = 0;
  uint64_t view_seq_ = 0, view_at_ = 0, view_after_ = 0;
  uint64_t page_ = 0, input_seq_ = 0, input_at_ = 0, presentation_at_ = 0;
  bool active_ = false, view_positive_ = false;
  // A page mismatch disarms actions, but cannot turn off controller-loss checks.
  bool input_stream_ = false, input_armed_ = false, dispatching_ = false;
  InputEdge input_edge_ = InputEdge::Unknown;
  unsigned pumps_entered_ = 0;

  uint64_t time() const { return clock_ ? clock_() : 0; }

  // Consume a rejected observation's usable watermarks separately. An
  // impossible future time must never become valid just because time passed.
  static void consume(uint64_t& sequence, uint64_t& at, const Stamp& s, uint64_t now) {
    if (s.sequence > sequence) sequence = s.sequence;
    if (s.sampled_ms <= now && s.sampled_ms > at) at = s.sampled_ms;
  }

  bool foreground_configured() const {
    return policy_.foreground_source != Source::Unknown &&
           policy_.foreground_source != policy_.parked.park_source &&
           policy_.foreground_max_age_ms != 0 &&
           policy_.controller_source != Source::Unknown &&
           policy_.controller_source != policy_.foreground_source &&
           policy_.controller_source != policy_.parked.park_source &&
           policy_.controller_max_age_ms != 0;
  }

  bool fresh_view(uint64_t now) const {
    return view_positive_ && view_at_ > view_after_ && view_at_ <= now &&
           now - view_at_ < policy_.foreground_max_age_ms;
  }

  void drop_view(uint64_t now) {
    if (now > view_after_) view_after_ = now;
    view_positive_ = false;
    gate_.set_view(View::Unknown, now);
    sync(now);
  }

  PlannerAccess sync(uint64_t now) {
    if (input_stream_ && (now < input_at_ || now - input_at_ >= policy_.controller_max_age_ms)) {
      if (now > view_after_) view_after_ = now;
      view_positive_ = false;
    }
    if (!fresh_view(now)) {
      // The first witnessed lapse ends this lease. A delayed pre-lapse
      // observation cannot restore foreground, even if its own age is small.
      if (view_positive_ && now > view_after_) view_after_ = now;
      view_positive_ = false;
      gate_.set_view(View::Unknown, now);
    }
    const bool permitted = gate_.allows_edit(now);
    if (permitted != active_) {
      active_ = permitted;
      ++epoch_;  // UI drops actions left over from the previous lease.
      page_ = presentation_at_ = 0;
      input_stream_ = input_armed_ = dispatching_ = false;
      me_context(&model_.state, permitted, permitted, permitted, !permitted, now);
      if (!permitted) {
        reset_pumps();
        // me_context ends operational planning and drops manual inputs and
        // approvals. Keep the old record as history, not pending verification.
        me_prefs& p = model_.state.prefs;
        if (p.history_count && (p.history[0].status == ME_FILL_PLANNED ||
                                p.history[0].status == ME_FILL_MATCHED)) {
          p.history[0].status = ME_FILL_UNVERIFIED;
          p.history[0].measured_mp = 0;
        }
      }
    }
    return {now, epoch_, active_};
  }
};

}  // namespace target
}  // namespace methanol
#endif
