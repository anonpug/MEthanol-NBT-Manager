// SPDX-License-Identifier: MPL-2.0
#ifndef METHANOL_SETTINGS_UI_HPP
#define METHANOL_SETTINGS_UI_HPP
#if !defined(ME_HOST_PREVIEW) || defined(__arm__) || defined(__QNXNTO__)
#error "Desktop synthetic settings must never compile for the vehicle"
#endif

#include "planner_ui.hpp"

namespace methanol {

class PreviewSession {
 public:
  static constexpr bool Synthetic = true;
  static constexpr bool LiveSources = true;
  explicit PreviewSession(const Workspace& model, uint64_t now)
      : model_(model), now_(now),
        sample_seq_(model.state.capacity_event.sequence > model.state.idrive_event.sequence ?
                    model.state.capacity_event.sequence : model.state.idrive_event.sequence) {}
  PreviewSession() : PreviewSession(Workspace(), 1000) {
    // Hardcoded data is never part of the shared renderer.
    me_context(&model_.state, 1, 1, 0, now_);
    me_prefs p = model_.prefs();
    p.capacity = 60; p.target = 30; p.gas = 10; p.flex = 85;
    p.ethanol_manual = p.level_manual = 1;
    model_.update_prefs(p);
    model_.set_partial_fill(20);
    me_manual(&model_.state, 1, 20);
    me_manual(&model_.state, 0, 20);
    me_confirm(&model_.state, 1, 1, 1, now_);
  }
  Workspace& model() { return model_; }
  PlannerAccess refresh() { return {now_, 0, true}; }
  bool input_allowed() const { return true; }
  bool pump_known(unsigned) const { return true; }
  void pump_entered(unsigned) {}
  void profile_loaded() {}
  void reset_pumps() {}
  const char* settings_notice() const { return "Desktop preview only. Not for fueling."; }
  const char* footer() const { return "Desktop preview only"; }
  const char* ethanol_source(bool manual) const { return manual ? "Manual" : "Simulated live"; }
  const char* dashboard_source(bool manual) const { return manual ? "Manual" : "Simulated"; }
  const char* auto_level_source(const me_view& v) const {
    return v.from_idrive ? "Simulated iDrive" : v.has_level ? "Simulated OBD level" : "Auto level: waiting";
  }
  const char* sample_label(bool fuel_only) const {
    return fuel_only ? "Add simulated fuel sample" : "New simulated sample";
  }
  void advance_fixture_ms(uint64_t elapsed) {
    if (elapsed > UINT64_MAX - now_) return;
    now_ += elapsed; me_expire_live(&model_.state, now_);
  }
  void sample(bool fuel_only) {
    // Host-only QA: neither reading is calculated from the configured tank.
    // A fuel-only event must not refresh ethanol or invent ethanol trend points.
    if (sample_seq_ == UINT64_MAX || now_ > UINT64_MAX - 5000) return;
    const me_sample prior = model_.state.ethanol;
    if (model_.state.last_frame) {
      for (unsigned offset = 2000; offset <= 4000; offset += 2000) {
        const uint64_t t = now_ + offset;
        const me_sample level = {100.0 / 3.0, t, 1};
        me_samples(&model_.state, t, t, prior, level);
      }
    }
    now_ += 5000;
    const me_sample e = fuel_only ? prior : me_sample{20.0, now_, 1};
    const me_sample l = {100.0 / 3.0, now_, 1};
    me_samples(&model_.state, now_, now_, e, l);
    // One CDS observation populates the direct readout and feeds the estimator.
    const char* payload = "{\"fuel\":{\"tanklevel\":20,\"range\":140,\"reserve\":4}}";
    ++sample_seq_;
    me_idrive_fuel_event(&model_.state, now_, now_, sample_seq_, payload);
  }


 private:
  Workspace model_;
  uint64_t now_, sample_seq_;
};

// Keep the existing desktop QA harness API. The common UI has no synthetic
// Workspace constructor, and this header cannot compile for a target build.
class Preview : private PreviewSession, public PlannerUi<PreviewSession> {
 public:
  Preview() : PreviewSession(), PlannerUi<PreviewSession>(static_cast<PreviewSession&>(*this)) {}
  Preview(const Workspace& model, uint64_t now)
      : PreviewSession(model, now), PlannerUi<PreviewSession>(static_cast<PreviewSession&>(*this)) {}
  using PreviewSession::advance_fixture_ms;
  // The desktop preview has no fueling button bound to a presented frame.
  void frame_presented() {}
  void settings_presented() {}
  void frame_refused() {}
};

}  // namespace methanol
#endif
