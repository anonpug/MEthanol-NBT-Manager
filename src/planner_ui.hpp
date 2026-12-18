// SPDX-License-Identifier: MPL-2.0
#ifndef METHANOL_PLANNER_UI_HPP
#define METHANOL_PLANNER_UI_HPP
#include <stdio.h>
#include <string.h>
#include "core/methanol_display.h"
#include "dashboard.hpp"
#include "planner_access.hpp"
#include "workspace.hpp"
#include "nbt/ui/nav.hpp"

namespace methanol {
// Shared rotary canvas. The session owns the workspace and allows input.
template <typename Session>
class PlannerUi {
 public:
  enum Screen { Menu, Plan, Sources, Profiles, Vehicle, Targets, Verify, History, Live, Appearance };
  explicit PlannerUi(Session& session) : session_(session), model_(session.model()), screen_(Plan), now_(0),
              adjust_(None), draft_(0), capacity_review_(None), shown_estimate_(0),
              review_liters_(0), review_capacity_(0), review_opened_(0),
              history_(0), focus_(0), restore_action_(None), preset_focus_(0), notice_(NULL),
              rows_used_(0), categories_(true), view_{draw_settings, NULL, this, 1}, messages_count_(0),
              locked_("--","--","--","--","--","--","--",0,-1,true),
              locked_view_{draw_dashboard,NULL,&locked_,1} {}
  PlannerUi(const PlannerUi&) = delete;
  PlannerUi& operator=(const PlannerUi&) = delete;

  struct FrameTicket { uint64_t epoch, page; };
  FrameTicket frame_ticket() const { return {epoch_, frame_}; }

  void open(Screen screen = Menu) {
    if (!synchronize()) return;
    if (screen != Menu) screen_ = screen;
    capacity_review_ = adjust_ = restore_action_ = None; shown_estimate_ = 0;
    notice_ = NULL; categories_ = screen == Menu;
    focus_ = categories_ ? 0 : entry_focus();
  }
  Screen screen() const { return screen_; }
  bool up() {
    if (!input_available()) return false;
    if (capacity_review_ != None) { leave_capacity_review(); return true; }
    if (categories_) return false;
    categories_ = true;
    focus_ = 0;
    return true;
  }
  bool navigate(nbt::ui::NavKey key) {
    if (!input_available()) return false;
    using namespace nbt::ui;
    if (capacity_review_ != None && key == kNavLeft) { leave_capacity_review(); return true; }
    if (capacity_review_ != None && (key == kNavOption || key == kNavQuit)) leave_capacity_review();
    if (key == kNavLeft && !categories_) return up();
    if (!categories_) return false;
    if (key == kNavRight || key == kNavSelect) { categories_ = false; focus_ = entry_focus(); return true; }
    if (key == kNavNext || key == kNavDown || key == kNavPrev || key == kNavUp) {
      constexpr int sections = Appearance - Plan + 1;
      const int increment = key == kNavNext || key == kNavDown ? 1 : sections - 1;
      screen_ = static_cast<Screen>(Plan + (int(screen_) - Plan + increment) % sections);
      focus_ = 0; notice_ = NULL;
      return true;
    }
    return false;
  }

  void render(nbt::ui::Page& page) {
    if (!synchronize()) {
      page = nbt::ui::Page();
      locked_.accent = model_.accent_rgb();
      ++locked_view_.key;
      page.custom = &locked_view_;
      page.backdrop = nbt::ui::kBackdropDim;
      return;
    }
    ++frame_;
    rows_.clear(); rows_used_ = 0;
    const me_prefs& p = model_.prefs();
    page.title = "";
    page.backdrop = nbt::ui::kBackdropDim;
    page.line_count = 0;
    page.add_line(session_.settings_notice());
    if (notice_) page.add_line(notice_);
    switch (screen_) {
      case Menu: break;
      case Plan: {
        const me_view v = model_.view(now_);
        row("Full tank", Full, model_.mode() == Workspace::Mode::Full ? "Selected" : "");
        row("Partial fill", Partial, model_.mode() == Workspace::Mode::Partial ? "Selected" : "");
        row("Minimum fill", Minimum, model_.mode() == Workspace::Mode::Minimum ? "Selected" : "");
        metric("Fill amount", Fill, p.fill, true);
        metric("Target ethanol", Target, p.target, false);
        metric("Tolerance (percentage points)", Tolerance, p.tolerance, false);
        row("Use nearest achievable target", Smart);
        row("Lock pre-refueling plan", Lock, model_.state.locked ? "Locked" : "");
        row("Reset plan / new fueling", Reset);
        if (adjusted_blend(v, p)) {
          char request[32], planned[32];
          snprintf(plan_status_, sizeof(plan_status_), "%s: requested %s, planned %s", phase(v.phase),
                   me_format_blend(p.target, 0, request, sizeof(request)),
                   me_format_blend(v.input.target_pct, 2, planned, sizeof(planned)));
          page.add_line(plan_status_);
        } else page.add_line(phase(v.phase));
        if (v.phase == ME_IMPOSSIBLE || v.phase == ME_READY || v.phase == ME_LOCKED) {
          snprintf(summary_, sizeof(summary_), "Reachable range E%.1f to E%.1f", v.result.min_pct,
                   v.result.max_pct);
          page.add_line(summary_);
        }
        break;
      }
      case Sources:
        row("Ethanol source", EthanolSource, session_.ethanol_source(p.ethanol_manual));
        row("Fuel level source", LevelSource, session_.ethanol_source(p.level_manual));
        manual_row("Manual ethanol", Ethanol);
        manual_row("Manual remaining fuel", Remaining);
        row("Confirm ethanol (no override)", ConfirmE, model_.state.active_confirmed ? "Confirmed" : "");
        if (Session::Synthetic) row("Confirm pump compositions", ConfirmP, model_.state.pump_confirmed ? "Confirmed" : "");
        else {
          char gas[32], flex[32];
          shown_pumps_ = session_.pump_known(0) && session_.pump_known(1);
          if (shown_pumps_) {
            shown_gas_ = p.gas; shown_flex_ = p.flex;
            snprintf(scratch_, sizeof(scratch_), "%.11s / %.11s",
                     exact_percent(p.gas, gas), exact_percent(p.flex, flex));
          }
          row("Confirm pump compositions", ConfirmP, model_.state.pump_confirmed ? "Confirmed" :
              shown_pumps_ ? scratch_ : "Enter both fuels", !shown_pumps_);
          row("Configured tank capacity", None, p.capacity > 0 ? volume(p.capacity, scratch_) : "Not set");
        }
        row("Confirm tank and remaining fuel", ConfirmT, model_.state.tank_confirmed ? "Confirmed" : "");
        break;
      case Profiles:
        if (!session_.pump_known(0) && adjust_ != Gas) row("Gasoline ethanol", Gas, "Not entered");
        else metric("Gasoline ethanol", Gas, p.gas, false);
        if (!session_.pump_known(1) && adjust_ != Flex) row("Flex fuel ethanol", Flex, "Not entered");
        else metric("Flex fuel ethanol", Flex, p.flex, false);
        slots(p, true);
        break;
      case Vehicle: vehicle_rows(page, me_get_readings(&model_.state, now_)); break;
      case Targets:
        slots(p, false);
        break;
      case Verify: {
        const me_view current = me_get_readings(&model_.state, now_);
        const me_fill_record* record = p.history_count ? &p.history[0] : NULL;
        const bool verified = record && record->status == ME_FILL_VERIFIED;
        const bool measuring = model_.state.verifying != 0;
        const bool pending = record && record->status <= ME_FILL_MATCHED;
        page.add_line(verified ? "Verified fill: saved result" :
                      measuring ? "Verification started: confirm a new post-fill reading" :
                      pending ? "Pre-fill estimate saved. Start after refueling." :
                      record ? "Fill marked unverified" : "Lock a pre-fill plan to start");
        if (verified) {
          saved_result(*record);
        } else {
          row("Start post-fill verification", StartVerify, measuring ? "Started" : "");
          if (record) row("Predicted blend", None, exact_percent(record->predicted_mp / 1000., scratch_));
          row("Ethanol source", None, session_.ethanol_source(p.ethanol_manual));
          const bool manual = measuring && p.ethanol_manual;
          const bool valid = measuring && current.has_ethanol;
          row("Measured ethanol", manual ? Ethanol : None, manual && adjust_ == Ethanol ?
              (draft_needs_entry_ && !draft_touched_ ? "Turn to enter" : exact_percent(draft_, scratch_)) :
              valid ? exact_percent(current.ethanol, scratch_) : "--");
          row("Confirm measured ethanol", ConfirmE, valid && model_.state.active_confirmed ? "Confirmed" : "");
          row("Save verified reading", SaveVerify);
          row("Mark fill unverified", DiscardVerify);
        }
        break;
      }
      case History:
        if (p.history_count) {
          if (history_ >= p.history_count) history_ = p.history_count - 1;
          const me_fill_record& r = p.history[history_];
          snprintf(summary_, sizeof(summary_), "Record %u of %u: %s", history_ + 1,
                   p.history_count, record_status(r.status));
          page.add_line(summary_);
          fuel_volumes(r.flex_ml / 1000.0, r.gas_ml / 1000.0, dash_[4], dash_[5], dash_[6]);
          row("Estimated flex fuel", None, dash_[4]);
          row("Estimated gasoline", None, dash_[5]);
          row("Estimated total add", None, dash_[6]);
          saved_result(r);
        } else page.add_line("No refueling records yet");
        row("Previous fill", Previous);
        row("Next fill", Next);
        break;
      case Live: {
        const me_view current = me_get_readings(&model_.state, now_);
        visible_trend_ = !p.ethanol_manual && current.has_ethanol ? model_.state.trend_count : 0;
        row("Current reading", None, current.has_ethanol ? percent(current.ethanol, scratch_) : "--");
        row("Ethanol source", None, session_.ethanol_source(p.ethanol_manual));
        row("Sensor stabilization", None, p.ethanol_manual ? "Manual source" :
            me_stable(&model_.state, now_) ? "Stable" : "Waiting");
        for (unsigned i = 0; i < visible_trend_; ++i) {
          snprintf(label_, sizeof(label_), "Sample %u", i + 1);
          row(label_, None, percent(me_trend_value(&model_.state, i), scratch_));
        }
        if (const char* sample = session_.sample_label(false)) row(sample, Sample);
        else if (!Session::LiveSources) page.add_line("Live signals unavailable. Use manual inputs.");
        break;
      }
      case Appearance:
        if (!notice_) page.add_line("Press a color to apply it.");
        for (unsigned i = 0; i < theme::Count; ++i) {
          const theme::Accent& a = theme::choice(i);
          const bool selected = a.rgb == model_.accent_rgb();
          row(a.label, Accent + i, selected ? "Selected" : a.rgb == theme::DefaultAccent ? "Default" : "");
        }
        row("Restore BMW Orange", RestoreAccent);
        break;
    }
    for (size_t i = 0; i < page.line_count; ++i) messages_[i] = page.lines[i];
    messages_count_ = page.line_count;
    page.line_count = 0;
    // Leave page.items available to the SDK's rotary handling; the custom view
    // draws a persistent navigator and scrolls the selected action into view.
    page.items = &rows_;
    page.custom = &view_;
    ++view_.key;
    if (restore_action_ != None) {
      for (size_t i = 0; i < rows_used_; ++i) if (actions_[i] == restore_action_) { focus_ = i; break; }
      restore_action_ = None;
    }
    page.focus = focus_ < rows_used_ ? focus_ : 0;
    page.hint = NULL;
  }

  void focus(size_t f) { if (input_available()) focus_ = f; }
  bool edit(const nbt::ui::NavEvent& event) {
    using namespace nbt::ui;
    if (!input_available() || adjust_ == None) return false;
    switch (event.key) {
      case kNavPrev: case kNavUp: case kNavLeft: draft_touched_ = true; adjust_step(-1); break;
      case kNavNext: case kNavDown: case kNavRight: draft_touched_ = true; adjust_step(1); break;
      case kNavBack: adjust_ = None; notice_ = NULL; break;
      case kNavOption: adjust_ = None; notice_ = NULL; return false;
      case kNavSelect: {
        const bool ok = (!draft_needs_entry_ || draft_touched_) && set_number(adjust_, draft_);
        adjust_ = None; notice_ = ok ? "Updated" : "Not changed: check plan and input range";
        break;
      }
      case kNavQuit: adjust_ = None; return false;
      default: break;
    }
    return true;
  }

  void select(size_t i) {
    if (!input_available() || i >= rows_used_) return;
    focus_ = i; notice_ = NULL;
    const unsigned id = actions_[i];
    if (disabled_[i]) {
      notice_ = id == UseCapacity ? capacity_reason(me_capacity_progress(&model_.state, now_)) :
          id == ConfirmCapacity ? "Not changed. Go back to review." :
          id == Remaining && !model_.prefs().capacity ? "Set tank capacity before entering remaining fuel." :
          id == ConfirmP && !Session::Synthetic ? "Enter both pump readings or load a profile." :
          model_.state.locked ? "Plan locked: use Verify or reset the plan" :
          screen_ == Verify ? "Start verification and confirm a valid post-fill reading" :
                              "Unavailable for the selected source or plan";
      return;
    }
    if (id >= Accent && id <= RestoreAccent) {
      // Only an explicit press applies an appearance change. Focus never does.
      const bool reset = id == RestoreAccent;
      const uint32_t rgb = reset ? theme::DefaultAccent : theme::choice(id - Accent).rgb;
      if (model_.set_accent_rgb(rgb)) notice_ = reset ? "BMW Orange restored." : "Accent applied.";
      else notice_ = "Accent not changed.";
      return;
    }
    if (id >= SaveProfile && id < SaveProfile + 3) { outcome(model_.save_profile(id - SaveProfile)); return; }
    if (id >= LoadProfile && id < LoadProfile + 3) {
      const bool ok = model_.load_profile(id - LoadProfile);
      if (ok) session_.profile_loaded();
      outcome(ok); return;
    }
    if (id >= SaveTarget && id < SaveTarget + 3) { outcome(model_.save_target(id - SaveTarget)); return; }
    if (id >= LoadTarget && id < LoadTarget + 3) { outcome(model_.load_target(id - LoadTarget)); return; }
    me_prefs p = model_.prefs();
    switch (id) {
      case None: return;
      case Capacity: case Remaining: case Ethanol: case Target: case Gas: case Flex:
      case Fill: case Tolerance:
        start_edit(id, number(id, p)); return;
      case Full: outcome(model_.set_mode(Workspace::Mode::Full, now_)); return;
      case Partial:
        if (model_.mode() != Workspace::Mode::Partial) {
          start_edit(Fill, 0);
          if (focus_ != 3) focus_ = 3;
          notice_ = "Enter a positive partial fill amount";
        }
        return;
      case Minimum: outcome(model_.set_mode(Workspace::Mode::Minimum, now_)); return;
      case Smart: outcome(model_.smart_target(now_)); return;
      case Lock: outcome(model_.lock(now_)); return;
      case Reset: {
        const bool ok = model_.reset(now_);
        if (ok) session_.reset_pumps();
        outcome(ok); return;
      }
      case Units: p.units = !p.units; outcome(model_.update_prefs(p)); return;
      case CapDown: outcome(set_number(Capacity, p.capacity - (model_.gallons() ? 3.785411784 : 5))); return;
      case CapUp: outcome(set_number(Capacity, p.capacity + (model_.gallons() ? 3.785411784 : 5))); return;
      case UseCapacity: case FactoryCapacity: {
        if (!model_.may_edit()) return;
        const me_capacity_report report = me_capacity_progress(&model_.state, now_);
        if (id == UseCapacity && (report.status != ME_CAPACITY_READY || report.liters != shown_estimate_)) {
          notice_ = "Estimate changed. Review the latest readings."; return;
        }
        capacity_review_ = id;
        review_liters_ = id == UseCapacity ? shown_estimate_ : 60.;
        review_capacity_ = p.capacity; review_opened_ = model_.state.opened;
        focus_ = 0; return;  // the first, default action in review is Keep current capacity
      }
      case CancelCapacity: leave_capacity_review(); return;
      case ConfirmCapacity: {
        const unsigned kind = capacity_review_;
        const bool ok = model_.may_edit() && review_capacity_ == p.capacity &&
            review_opened_ == model_.state.opened &&
            (kind == UseCapacity ? me_capacity_accept_shown(&model_.state, now_, review_liters_) :
             kind == FactoryCapacity && me_capacity_select_nominal(&model_.state, review_liters_));
        leave_capacity_review();
        notice_ = ok ? "Capacity saved. Recheck the remaining fuel." :
            "Not changed. Review or enter capacity manually.";
        return;
      }
      case EthanolSource:
        if (Session::LiveSources) { p.ethanol_manual = !p.ethanol_manual; outcome(model_.update_prefs(p)); }
        return;
      case LevelSource:
        if (Session::LiveSources) { p.level_manual = !p.level_manual; outcome(model_.update_prefs(p)); }
        return;
      case ConfirmE: case ConfirmP: case ConfirmT:
        if (id == ConfirmP && !Session::Synthetic &&
            (!shown_pumps_ || !session_.pump_known(0) || !session_.pump_known(1) ||
             p.gas != shown_gas_ || p.flex != shown_flex_)) {
          outcome(false); return;
        }
        outcome(me_confirm(&model_.state, id == ConfirmE || model_.state.active_confirmed,
                           id == ConfirmP || model_.state.pump_confirmed,
                           id == ConfirmT || model_.state.tank_confirmed, now_)); return;
      case StartVerify: outcome(model_.begin_verify(now_)); return;
      case SaveVerify: outcome(model_.verify_fill(now_)); return;
      case DiscardVerify: outcome(model_.discard_fill(now_)); return;
      case Previous: if (history_ + 1 < p.history_count) ++history_; return;
      case Next: if (history_) --history_; return;
      case Sample: case FuelSample:
        if (session_.sample_label(id == FuelSample)) { session_.sample(id == FuelSample); restore_action_ = id; }
        return;
      default: return;
    }
  }

  bool dashboard_event(nbt::ui::NavKey key) {
    if (!input_available()) return false;
    using namespace nbt::ui;
    if (model_.state.locked && (key == kNavPrev || key == kNavLeft || key == kNavNext ||
        key == kNavRight || key == kNavSelect)) return true;
    if (key == kNavPrev || key == kNavLeft) { preset_focus_ = (preset_focus_ + 5) % 6; return true; }
    if (key == kNavNext || key == kNavRight) { preset_focus_ = (preset_focus_ + 1) % 6; return true; }
    if (key != kNavSelect) return false;
    if (preset_focus_ == 5) {
      open(Plan); restore_action_ = Target; return false;
    }
    static const int presets[] = {30,40,50,60,85};
    outcome(set_number(Target, presets[preset_focus_]));
    return true;
  }
  unsigned preset_focus() const { return preset_focus_; }

  void update_dashboard(Dashboard& d) {
    if (!synchronize()) {
      d = Dashboard("--", "--", "--", "--", "--", "--", "--", 0, -1, true);
      d.accent = model_.accent_rgb();
      return;
    }
    ++frame_;
    const me_view v = model_.view(now_);
    // Only a locked result carries a snapshot instead of the current readings.
    const me_view current = v.phase == ME_LOCKED ? me_get_readings(&model_.state, now_) : v;
    const me_prefs& p = model_.prefs();
    if (current.has_ethanol) percent(current.ethanol, dash_[0]); else strcpy(dash_[0], "--");
    if (current.has_level) volume(current.remaining, dash_[1]); else strcpy(dash_[1], "--");
    exact_percent(p.target, dash_[2]);
    if (p.capacity > 0) volume(p.capacity, dash_[3]); else strcpy(dash_[3], "--");
    if (v.phase == ME_READY || v.phase == ME_LOCKED || v.phase == ME_ALREADY_IN_BAND) {
      fuel_volumes(v.result.flex, v.result.gas, dash_[4], dash_[5], dash_[6]);
    } else for (unsigned i = 4; i < 7; ++i) strcpy(dash_[i], "--");
    static const int presets[] = {30,40,50,60,85};
    int selected = 5;
    for (int i = 0; i < 5; ++i) if (presets[i] == p.target) selected = i;
    d = {dash_[0], dash_[1], dash_[2], dash_[3], dash_[4], dash_[5], dash_[6],
         current.has_ethanol ? int(current.ethanol * 42 / 100 + 0.5) : 0, selected, false};
    d.accent = model_.accent_rgb();
    d.focus = int(preset_focus_);
    d.plan_locked = model_.state.locked != 0;
    const char* mode = model_.mode() == Workspace::Mode::Full ? "Full tank" :
                       model_.mode() == Workspace::Mode::Partial ? "Partial fill" : "Minimum fill";
    snprintf(dash_info_, sizeof(dash_info_), "%s ethanol  |  %s  |  %s",
             session_.dashboard_source(p.ethanol_manual), level_source(current, p), mode);
    d.info = dash_info_;
    snprintf(dash_flex_, sizeof(dash_flex_), "FLEX FUEL   %s", exact_percent(p.flex, scratch_));
    snprintf(dash_gas_, sizeof(dash_gas_), "GASOLINE   %s", exact_percent(p.gas, scratch_));
    d.flex_label = session_.pump_known(1) ? dash_flex_ : "FLEX FUEL";
    d.gas_label = session_.pump_known(0) ? dash_gas_ : "GASOLINE";
    if (current.has_level && p.capacity > 0) {
      snprintf(dash_level_, sizeof(dash_level_), "%s  (%s)", dash_[1], level_percent(current, p, scratch_));
      d.remaining = dash_level_;
    }
    if (adjusted_blend(v, p)) {
      snprintf(planned_blend_, sizeof(planned_blend_), "Planned %s",
               me_format_blend(v.input.target_pct, 2, scratch_, sizeof(scratch_)));
      d.planned = planned_blend_;
    }
  }

 private:
  enum Id { None, Capacity, Remaining, Ethanol, Target, Gas, Flex, Fill, Tolerance,
     Full, Partial, Minimum, Smart, Lock, Reset, Units, CapDown, CapUp, UseCapacity,
     EthanolSource, LevelSource, ConfirmE, ConfirmP, ConfirmT, StartVerify, SaveVerify,
     DiscardVerify, Previous, Next, Sample, FactoryCapacity, ConfirmCapacity, CancelCapacity,
     FuelSample, Accent = 60, RestoreAccent = Accent + theme::Count,
     SaveProfile = 70, LoadProfile = 80, SaveTarget = 90, LoadTarget = 100 };
  Session& session_;
  Workspace& model_;
  Screen screen_;
  uint64_t now_;
  uint64_t epoch_ = 0, frame_ = 0;
  bool draft_needs_entry_ = false, draft_touched_ = false, shown_pumps_ = false;
  double shown_gas_ = 0, shown_flex_ = 0;
  unsigned adjust_;
  double draft_;
  unsigned capacity_review_;
  double shown_estimate_, review_liters_, review_capacity_;
  uint64_t review_opened_;
  unsigned history_;
  size_t focus_;
  unsigned restore_action_;
  unsigned preset_focus_;
  const char* notice_;
  nbt::ui::ItemList<20> rows_;
  unsigned actions_[20];
  bool disabled_[20];
  size_t rows_used_;
  char label_[32], scratch_[32], summary_[96], dash_[7][32];
  char plan_status_[144], planned_blend_[48], dash_info_[96], dash_level_[72], dash_flex_[48], dash_gas_[48];
  bool categories_;
  nbt::ui::Custom view_;
  const char* messages_[nbt::ui::kPageLines];
  size_t messages_count_;
  Dashboard locked_;
  nbt::ui::Custom locked_view_;
  unsigned visible_trend_ = 0;
  // LVGL retains its point array while drawing. Never hand it a stack array.
  lv_point_precise_t trend_points_[ME_TREND_COUNT];

  bool synchronize() {
    const PlannerAccess a = session_.refresh();
    now_ = a.now;
    if (epoch_ != a.epoch) {
      epoch_ = a.epoch;
      rows_.clear(); rows_used_ = messages_count_ = visible_trend_ = 0;
      capacity_review_ = adjust_ = restore_action_ = None;
      shown_estimate_ = review_liters_ = draft_ = 0;
      draft_needs_entry_ = draft_touched_ = shown_pumps_ = false;
      history_ = focus_ = preset_focus_ = 0;
      screen_ = Plan; categories_ = true; notice_ = NULL;
    }
    return a.available;
  }

  bool input_available() { return synchronize() && session_.input_allowed(); }

  void start_edit(unsigned id, double value) {
    adjust_ = id; draft_ = value; draft_touched_ = false;
    draft_needs_entry_ = !Session::Synthetic &&
       ((id == Gas && !session_.pump_known(0)) || (id == Flex && !session_.pump_known(1)) ||
        (id == Ethanol && !model_.state.manual_ethanol_set) ||
        (id == Remaining && !model_.state.manual_remaining_set));
  }

  size_t entry_focus() const {
    if (screen_ == Appearance) for (unsigned i = 0; i < theme::Count; ++i)
      if (theme::choice(i).rgb == model_.accent_rgb()) return i;
    return 0;
  }
  void leave_capacity_review() {
    restore_action_ = capacity_review_;
    capacity_review_ = None; review_liters_ = shown_estimate_ = 0;
    focus_ = 0; notice_ = NULL;
  }
  const char* capacity_reason(const me_capacity_report& r) const {
    switch (r.status) {
      case ME_CAPACITY_MANUAL: return Session::LiveSources ?
          "Manual source. Choose live fuel level to estimate." : "Automatic capacity unavailable. Enter a value.";
      case ME_CAPACITY_WAITING: return "Need fresh remaining liters and fuel-level %.";
      case ME_CAPACITY_GATHERING: return "Collecting pairs. Tank setting unchanged.";
      case ME_CAPACITY_FILL_CONFLICT: return "Planned fill exceeds estimate. Check fill amount.";
      case ME_CAPACITY_READY: return "Sensor estimate only. Review before applying.";
      default: return model_.state.locked ? "Plan locked. Capacity cannot change." :
          "Capacity changes need an active, parked session.";
    }
  }
  const char* estimate_value(const me_capacity_report& r) {
    switch (r.status) {
      case ME_CAPACITY_READY: return approximate_volume(r.liters);
      case ME_CAPACITY_MANUAL: return "Manual source";
      case ME_CAPACITY_WAITING: return "No fresh pair";
      case ME_CAPACITY_GATHERING:
        snprintf(scratch_, sizeof(scratch_), "%u/%u pairs", r.pairs, unsigned(ME_CAPACITY_REQUIRED_PAIRS));
        return scratch_;
      case ME_CAPACITY_FILL_CONFLICT: return "Fill too large";
      default: return "Unavailable";
    }
  }
  const char* approximate_volume(double liters) {
    if (model_.gallons()) snprintf(scratch_, sizeof(scratch_), "~%.1f gal", model_.display_volume(liters));
    else snprintf(scratch_, sizeof(scratch_), "~%.0f L", liters);
    return scratch_;
  }
  void vehicle_rows(nbt::ui::Page& page, const me_view& current) {
    const me_prefs& p = model_.prefs();
    const me_capacity_report r = me_capacity_progress(&model_.state, now_);
    if (capacity_review_ != None) {
      const bool estimate = capacity_review_ == UseCapacity;
      const bool unchanged = p.capacity == review_capacity_ && review_opened_ == model_.state.opened;
      const bool usable = model_.may_edit() && unchanged && (estimate ?
          r.status == ME_CAPACITY_READY && r.liters == review_liters_ : p.fill <= review_liters_);
      page.add_line(estimate ? "Check this estimate against the factory spec." :
          "US 2017 340i xDrive sedan, original tank only.");
      if (!usable) page.add_line(!estimate && p.fill > review_liters_ ?
          "The planned fill exceeds this capacity." : "No longer available. Keep your current setting.");
      else page.add_line(estimate ? "Remaining fuel must be confirmed separately." :
          "BMW: approx. 60 L / 15.8 US gal. Sets 60 L.");
      row("Keep current capacity", CancelCapacity);
      row(estimate ? "Apply sensor estimate" : "Apply factory capacity", ConfirmCapacity,
          estimate ? (usable ? approximate_volume(review_liters_) : "Unavailable") :
                     volume(review_liters_, scratch_), !usable);
      row("Current tank capacity", None, p.capacity > 0 ? volume(p.capacity, scratch_) : "Not set");
      return;
    }
    shown_estimate_ = r.status == ME_CAPACITY_READY ? r.liters : 0.;
    if (current.capacity_conflict) page.add_line("Fuel exceeds set capacity. Check tank size.");
    else if (!notice_) page.add_line(capacity_reason(r));
    if (p.capacity > 0 || adjust_ == Capacity) metric("Tank capacity", Capacity, p.capacity, true);
    else row("Tank capacity", Capacity, "Not set");
    row("Volume units", Units, model_.gallons() ? "US gallons" : "Liters");
    row("Fuel level source", LevelSource, session_.ethanol_source(p.level_manual));
    row("Review sensor estimate", UseCapacity, estimate_value(r), r.status != ME_CAPACITY_READY);
    row("Factory: 2017 US 340i xDrive sedan", FactoryCapacity, model_.gallons() ? "~15.8 gal" : "~60 L");
    if (!p.level_manual) {
      if (const char* sample = session_.sample_label(true)) row(sample, FuelSample);
    }
    manual_row("Manual remaining fuel", Remaining);
    row("Current remaining fuel", None, current.has_level ? volume(current.remaining, scratch_) : "--");
    row("Tank level", None, level_percent(current, p, scratch_));
    row("Level source", None, level_source(current, p));
    row("Confirm tank and remaining fuel", ConfirmT, model_.state.tank_confirmed ? "Confirmed" : "");
    row("Tank capacity coarse -", CapDown); row("Tank capacity coarse +", CapUp);
  }
  static const char* title(Screen screen) {
    static const char* const names[] = {"Fuel Settings", "Plan", "Sources and confirmation",
      "Fuel profiles", "Vehicle and units", "Saved targets", "Verify fill", "Refueling history",
      "Live data", "Appearance"};
    return names[screen];
  }

  static int draw_settings(void* context, const nbt::ui::DrawContext& w) {
    using namespace nbt::ui;
    PlannerUi& p = *static_cast<PlannerUi*>(context);
    lv_display_t* disp = lv_obj_get_display(w.screen);
    if (!disp) return -1;
    const int width = lv_display_get_horizontal_resolution(disp), height = lv_display_get_vertical_resolution(disp);
    if (width <= 0 || height <= 0) return -1;
    const double x_scale = width / 1280.0, y_scale = height / 480.0;
    const double scale = x_scale < y_scale ? x_scale : y_scale;
    const int ox = (width - int(1280 * scale)) / 2, oy = (height - int(480 * scale)) / 2;
    const auto px = [&](double n) { return int(n * scale + 0.5); };
    const uint32_t bg = 0x0d1013, panel = 0x1a1f23, stroke = 0x3f484f, white = 0xeff3f7,
                   muted = 0xa6b0b9, cyan = 0x74cdef, accent = p.model_.accent_rgb();
    bool ok = draw::box(w.screen, 0, 0, width, height, bg, LV_OPA_COVER, 0);
    const auto box = [&](int x, int y, int bw, int bh, uint32_t color) {
      const int ww = px(x+bw)-px(x), hh = px(y+bh)-px(y);
      if (ww && hh) ok = draw::box(w.screen, ox+px(x), oy+px(y), ww, hh, color, LV_OPA_COVER, px(3)) && ok;
    };
    const auto label_at_pixels = [&](int x_px, int y, int width_px, const char* text, uint32_t color,
                                      const lv_font_t* font, lv_text_align_t align) {
      if (!text || !text[0]) return;
      lv_obj_t* node = draw::label(w.screen, text, font, color, ox+x_px,
          oy+px(y)-lv_font_get_line_height(font)/2, width_px);
      if (node) lv_obj_set_style_text_align(node, align, 0);
      else ok = false;
    };
    const auto label = [&](int x, int y, int lw, const char* text, uint32_t color,
                           const lv_font_t* font, lv_text_align_t align) {
      label_at_pixels(px(x), y, px(lw), text, color, font, align);
    };
    const auto left = [&](int x, int y, int lw, const char* text, uint32_t color) {
      label(x, y, lw, text, color, w.fonts.line, LV_TEXT_ALIGN_LEFT);
    };
    label(36, 30, 580, "MEthanol   |   FUEL SETTINGS", white, w.fonts.item, LV_TEXT_ALIGN_LEFT);
    box(36, 53, 1208, 2, stroke);
    box(36, 53, 128, 2, accent);
    box(36, 64, 350, 366, stroke); box(38, 66, 346, 362, panel);
    box(400, 64, 844, 366, stroke); box(402, 66, 840, 362, panel);
    for (unsigned i = Plan; i <= Appearance; ++i) {
      const int y = 84 + 38 * int(i - Plan);
      if (p.screen_ == static_cast<Screen>(i)) {
        box(48, y-17, 324, 34, p.categories_ ? cyan : accent);
        box(50, y-15, 320, 30, 0x23292e);
      }
      left(60, y, 304, i == Sources ? "Sources" : title(static_cast<Screen>(i)), p.screen_ == static_cast<Screen>(i) ? accent : white);
    }
    label(428, 91, 780, title(p.screen_), white, w.fonts.item, LV_TEXT_ALIGN_LEFT);
    int y = 127;
    if (p.messages_count_ > 1) {
      for (size_t i = 1; i < p.messages_count_; ++i) {
        left(428, y, 780, p.messages_[i], muted);
        y += 30;
      }
    }
    if (p.screen_ == Live) {
      // Reserve twelve positions, oldest on the left. Never invent a point.
      constexpr int chart_x = 464, chart_width = 696, chart_top = 140, chart_height = 90;
      box(chart_x, chart_top, chart_width, 96, bg);
      for (int i = 0; i <= 2; ++i) box(chart_x, chart_top + chart_height * i / 2, chart_width, 1, stroke);
      const unsigned count = p.visible_trend_;
      if (!count) label(chart_x, chart_top+45, chart_width, p.model_.prefs().ethanol_manual ?
          (Session::LiveSources ? "Select the live ethanol source to see its trend" :
                                  "Live ethanol is unavailable") : "Waiting for fresh sensor samples",
          muted, w.fonts.line, LV_TEXT_ALIGN_CENTER);
      for (unsigned i = 0; i < count; ++i) {
        const int x = 8 + int(i) * (chart_width - 20) / (ME_TREND_COUNT - 1);
        const int py = chart_height - int(me_trend_value(&p.model_.state, i) * chart_height / 100.);
        p.trend_points_[i].x = px(chart_x + x) - px(chart_x);
        p.trend_points_[i].y = px(chart_top + py) - px(chart_top);
        box(chart_x + x - 3, chart_top + py - 3, 7, 7, cyan);
      }
      // One SDK-native polyline replaces dozens of little widgets. Never
      // extend the trace through empty slots or across expired samples.
      if (count >= 2) {
        lv_obj_t* line = lv_line_create(w.screen);
        if (line) {
          lv_obj_remove_style_all(line);
          lv_obj_set_pos(line, ox + px(chart_x), oy + px(chart_top));
          lv_obj_set_size(line, px(chart_width), px(chart_height + 1));
          lv_obj_set_style_line_color(line, lv_color_hex(cyan), 0);
          const int line_width = px(2);
          lv_obj_set_style_line_width(line, line_width ? line_width : 1, 0);
          lv_line_set_points(line, p.trend_points_, count);
        } else ok = false;
      }
      y = 257;
    }
    const int row_height = 37;
    const size_t visible = y < 415 ? size_t((415 - y) / row_height) + 1 : 1;
    const size_t count = p.rows_.count();
    const size_t first = w.focus >= visible ? w.focus - visible + 1 : 0;
    if (count > visible) {
      const int track_y = y - 13, track_h = 415 - track_y;
      const int thumb_h = int(visible) * track_h / int(count);
      const int thumb_y = track_y + int(first) * (track_h - thumb_h) / int(count - visible);
      box(1228, track_y, 3, track_h, stroke);
      box(1228, thumb_y, 3, thumb_h, muted);
    }
    for (size_t i = first; i < count && i < first + visible; ++i) {
      Item item = {};
      p.rows_.get(i, item);
      const bool active = !p.categories_ && i == w.focus;
      if (active) {
        box(420, y-16, 800, 34, p.adjust_ != None ? accent : cyan);
        box(422, y-14, 796, 30, 0x23292e);
      }
      const unsigned id = p.actions_[i];
      const bool swatch = id >= Accent && id < RestoreAccent;
      if (swatch) box(432, y - 7, 16, 14, theme::choice(id - Accent).rgb);
      const int text_x = swatch ? 462 : 430;
      int text_w = px((item.value ? 969 : 1202) - text_x);
      int value_x = px(975), value_w = px(227);
      if (item.value) {
        // A long status may borrow unused label space, without shifting the
        // right edge, squeezing the row's gutter or shortening a fitting label.
        const int missing = draw::text_width(item.value, w.fonts.line) - value_w;
        if (missing > 0) {
          const int spare = text_w - draw::text_width(item.text, w.fonts.line);
          const int borrowed = spare > 0 ? (spare < missing ? spare : missing) : 0;
          text_w -= borrowed; value_x -= borrowed; value_w += borrowed;
        }
      }
      label_at_pixels(px(text_x), y, text_w, item.text, p.disabled_[i] ? muted : white,
                      w.fonts.line, LV_TEXT_ALIGN_LEFT);
      const bool selected = swatch && theme::choice(id - Accent).rgb == accent;
      label_at_pixels(value_x, y, value_w, item.value, selected ? accent : muted,
                      w.fonts.line, LV_TEXT_ALIGN_RIGHT);
      y += row_height;
    }
    box(0, 433, 1280, 2, stroke);
    left(36, 457, 440, p.session_.footer(), muted);
    label(480, 457, 764, p.adjust_ != None ? "Turn to change | Press to save | BACK cancels" :
          p.categories_ ? "Turn to browse | Press to open" : "Turn to choose | BACK returns",
          muted, w.fonts.line, LV_TEXT_ALIGN_RIGHT);
    return ok ? 0 : -1;
  }

  char* volume(double liters, char (&out)[32]) const {
    return me_format_volume(liters, model_.prefs().units, out, sizeof(out));
  }
  void fuel_volumes(double f, double g, char (&flex)[32], char (&gas)[32], char (&total)[32]) const {
    me_format_fuel_volumes(f, g, model_.prefs().units, flex, gas, total, sizeof(total));
  }
  static char* percent(double eth, char (&out)[32]) {
    const int shown = me_ethanol_percent(eth);
    if (shown < 0) strcpy(out, "--"); else snprintf(out, sizeof(out), "E%d", shown);
    return out;
  }
  static char* exact_percent(double eth, char (&out)[32]) {
    return me_format_blend(eth, 0, out, sizeof(out));
  }
  const char* level_source(const me_view& current, const me_prefs& p) const {
    return p.level_manual ? "Manual level" : current.capacity_conflict ? "Capacity mismatch" :
           session_.auto_level_source(current);
  }
  static const char* level_percent(const me_view& current, const me_prefs& p, char (&out)[32]) {
    if (!current.has_level || !(p.capacity > 0)) return "--";
    snprintf(out, sizeof(out), "%.1f%%", current.remaining * 100. / p.capacity);
    return out;
  }
  void saved_result(const me_fill_record& r) {
    row("Predicted blend", None, exact_percent(r.predicted_mp / 1000., scratch_));
    if (r.status != ME_FILL_VERIFIED) return;
    row("Saved measured blend", None, exact_percent(r.measured_mp / 1000., scratch_));
    const int delta = int(r.measured_mp) - int(r.predicted_mp);
    const unsigned magnitude = unsigned(delta < 0 ? -delta : delta);
    char blend[32];
    me_format_blend(magnitude / 1000., 0, blend, sizeof(blend));
    snprintf(scratch_, sizeof(scratch_), "%s%.12s pp", delta < 0 ? "-" : (delta ? "+" : ""), blend + 1);
    row("Measured minus predicted", None, scratch_);
  }
  static bool adjusted_blend(const me_view& view, const me_prefs& prefs) {
    return (view.phase == ME_READY || view.phase == ME_LOCKED || view.phase == ME_ALREADY_IN_BAND) &&
        static_cast<unsigned>(view.input.target_pct * 1000. + .5) !=
        static_cast<unsigned>(prefs.target * 1000. + .5);
  }
  static const char* phase(me_phase state) {
    switch (state) {
      case ME_NOT_PARKED: return "Parked session unavailable";
      case ME_SET_CAPACITY: return "Set tank capacity first";
      case ME_TANK_CAPACITY_CONFLICT: return "Fuel exceeds set capacity. Check tank size.";
      case ME_CONFIRM_ETHANOL: return "Confirm current ethanol";
      case ME_CONFIRM_PUMP: return "Confirm pump compositions";
      case ME_CONFIRM_TANK: return "Confirm tank and remaining fuel";
      case ME_READY: return "Plan ready";
      case ME_IMPOSSIBLE: return "Target is not achievable with these inputs";
      case ME_FULL: return "No room to add fuel";
      case ME_BAD_INPUT: return "Check fuel inputs";
      case ME_LOCKED: return "Plan locked";
      case ME_ALREADY_IN_BAND: return "Already within tolerance";
      case ME_CHOOSE_AMOUNT: return "Choose a fill amount";
      default: return "Waiting for fuel inputs";
    }
  }
  static const char* record_status(unsigned status) {
    switch (status) {
      case ME_FILL_VERIFIED: return "verified";
      case ME_FILL_MATCHED: return "matching";
      case ME_FILL_UNVERIFIED: return "unverified";
      default: return "estimated";
    }
  }
  void outcome(bool ok) { notice_ = ok ? "Updated" : "Not changed: check plan and inputs"; }
  bool disabled(unsigned id) const {
    const me_state& s = model_.state;
    if (id == None || id == Sample || id == FuelSample || id == CancelCapacity ||
        id == Previous || id == Next || id == Reset) return false;
    const bool pending = s.prefs.history_count && s.prefs.history[0].status <= ME_FILL_MATCHED;
    if (id == StartVerify) return !pending || s.verifying;
    if (id == DiscardVerify) return !pending;
    if (s.locked) return true;
    if (!Session::LiveSources && (id == EthanolSource || id == LevelSource || id == UseCapacity)) return true;
    if (!Session::Synthetic && (id == ConfirmP || (id >= SaveProfile && id < SaveProfile + 3)) &&
        (!session_.pump_known(0) || !session_.pump_known(1))) return true;
    if (id == Ethanol && !s.prefs.ethanol_manual) return true;
    if (id == Remaining && (!s.prefs.level_manual || !s.prefs.capacity)) return true;
    if (screen_ == Verify && (id == ConfirmE || id == SaveVerify)) {
      if (!s.verifying || !me_get_readings(&s, now_).has_ethanol) return true;
      if (id == SaveVerify && (!s.active_confirmed || (!s.prefs.ethanol_manual && !me_stable(&s, now_))))
        return true;
    }
    return false;
  }
  void row(const char* label, unsigned id, const char* value = "", bool unavailable = false) {
    if (rows_.add(label, nbt::ui::kItemEntry, value, id != None && adjust_ == id ? nbt::ui::kItemPicked : 0)) {
      disabled_[rows_used_] = unavailable || disabled(id);
      actions_[rows_used_++] = id;
    }
  }
  void metric(const char* label, unsigned id, double value, bool is_volume) {
    if (adjust_ == id) {
      if (draft_needs_entry_ && !draft_touched_) { row(label, id, "Turn to enter"); return; }
      value = draft_;
    }
    if (is_volume) volume(value, scratch_);
    else if (id == Tolerance) snprintf(scratch_, sizeof(scratch_), "%u pp", static_cast<unsigned>(value));
    else exact_percent(value, scratch_);
    row(label, id, scratch_);
  }
  void manual_row(const char* label, unsigned id) {
    const bool ethanol = id == Ethanol;
    const bool selected = ethanol ? model_.prefs().ethanol_manual : model_.prefs().level_manual;
    const bool present = ethanol ? model_.state.manual_ethanol_set : model_.state.manual_remaining_set;
    if (!selected) row(label, id, "Inactive source");
    else if (!present && adjust_ != id) row(label, id, "Not entered");
    else metric(label, id, number(id, model_.prefs()), !ethanol);
  }
  void slots(const me_prefs& p, bool profiles) {
    for (unsigned i = 0; i < 3; ++i) {
      const bool present = (profiles ? p.profile_mask : p.saved_mask) & (1u << i);
      snprintf(label_, sizeof(label_), "Load %s %u", profiles ? "fuel profile" : "target", i + 1);
      if (!present) strcpy(scratch_, "Empty");
      else if (profiles) snprintf(scratch_, sizeof(scratch_), "E%u / E%u", p.profile_gas[i], p.profile_flex[i]);
      else percent(p.saved_target[i], scratch_);
      row(label_, (profiles ? LoadProfile : LoadTarget) + i, scratch_);
      snprintf(label_, sizeof(label_), "Save %s %u", profiles ? "fuel profile" : "target", i + 1);
      row(label_, (profiles ? SaveProfile : SaveTarget) + i);
    }
  }
  double number(unsigned id, const me_prefs& p) const {
    switch (id) {
      case Capacity: return p.capacity;
      case Remaining: return model_.state.manual_remaining_set ? model_.state.manual_remaining : 0;
      case Ethanol: return model_.state.manual_ethanol_set ? model_.state.manual_ethanol : 0;
      case Target: return p.target;
      case Gas: return p.gas;
      case Flex: return p.flex;
      case Fill: return p.fill;
      case Tolerance: return p.tolerance;
      default: return 0;
    }
  }
  void adjust_step(int dir) {
    const bool is_volume = adjust_ == Capacity || adjust_ == Remaining || adjust_ == Fill;
    const double hi = adjust_ == Capacity ? 200 : adjust_ == Remaining || adjust_ == Fill ?
        model_.prefs().capacity : adjust_ == Tolerance ? 10 : 100;
    const double lo = adjust_ == Capacity ? 1 : 0;
    draft_ += dir * (is_volume ? (model_.gallons() ? 0.1 * 3.785411784 : 1.0) : 1.0);
    if (draft_ < lo) draft_ = lo;
    if (draft_ > hi) draft_ = hi;
  }
  bool set_number(unsigned id, double value) {
    me_prefs p = model_.prefs();
    switch (id) {
      case Capacity:
        if (!(value > 0)) return false;  // Blank entry is not a one-liter tank.
        p.capacity = value < 1 ? 1 : value > 200 ? 200 : value;
        if (p.fill > p.capacity) return false;
        break;
      case Remaining: return me_manual(&model_.state, 0, value);
      case Ethanol: return me_manual(&model_.state, 1, value);
      case Target: p.target = value; break;
      case Gas: p.gas = value; break;
      case Flex: p.flex = value; break;
      case Fill: return value > 0 && model_.set_partial_fill(value);
      case Tolerance: p.tolerance = static_cast<unsigned>(value); break;
      default: return false;
    }
    const bool ok = model_.update_prefs(p);
    if (ok && (id == Gas || id == Flex)) session_.pump_entered(id == Gas ? 0 : 1);
    return ok;
  }
};
}
#endif
