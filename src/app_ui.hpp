// SPDX-License-Identifier: MPL-2.0
#ifndef METHANOL_APP_UI_HPP
#define METHANOL_APP_UI_HPP
#include "planner_ui.hpp"
#include "nbt/app/clock.hpp"

namespace methanol {

// The planner session for the vehicle build. Fuel values are typed in by the
// driver. Nothing is read from the car, and no gear or Park state is checked.
class AppSession {
 public:
  static constexpr bool Synthetic = false;
  static constexpr bool LiveSources = false;
  AppSession() {
    // Manual entry is the only source, so select it before the first frame.
    model_.state.prefs.ethanol_manual = model_.state.prefs.level_manual = 1;
    me_context(&model_.state, 1, 1, 1, 0, nbt::app::monotonic_ms());
  }
  AppSession(const AppSession&) = delete;
  AppSession& operator=(const AppSession&) = delete;

  Workspace& model() { return model_; }
  PlannerAccess refresh() { return {nbt::app::monotonic_ms(), 0, true}; }
  bool input_allowed() const { return true; }
  const char* settings_notice() const { return "Manual only. Verify your fuel inputs."; }
  const char* footer() const { return "Manual fuel inputs | Use while stopped"; }
  const char* ethanol_source(bool) const { return "Manual"; }
  const char* dashboard_source(bool) const { return "Manual"; }
  const char* auto_level_source(const me_view&) const { return "Unavailable"; }
  const char* sample_label(bool) const { return nullptr; }
  void sample(bool) {}  // No producer for readings in the manual planner.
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

 private:
  Workspace model_;
  unsigned pumps_entered_ = 0;
};

// Same shape as the desktop Preview, without any synthetic data.
class LiveUi : private AppSession, public PlannerUi<AppSession> {
 public:
  LiveUi() : AppSession(), PlannerUi<AppSession>(static_cast<AppSession&>(*this)) {}
  using AppSession::model;
};

}  // namespace methanol
#endif
