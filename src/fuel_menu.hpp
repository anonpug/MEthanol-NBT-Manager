// SPDX-License-Identifier: MPL-2.0
#ifndef METHANOL_FUEL_MENU_HPP
#define METHANOL_FUEL_MENU_HPP
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "core/methanol_display.h"
#include "dashboard.hpp"
#include "engine_ethanol.hpp"
#include "workspace.hpp"
#include "nbt/ui/nav.hpp"

namespace methanol {

// Where the automatic fuel level comes from: iDrive's `sensors.fuel` car data,
// {"fuel":{"range":<km>,"reserve":<n>,"tanklevel":<liters>}}. The vehicle
// reads NBT Manager's car-data file; tests supply their own values.
class FuelFeed {
 public:
  virtual ~FuelFeed() {}
  // False when NBT Manager did not grant car data to this app.
  virtual bool granted() const = 0;
  // The latest value and Manager's sequence for it; false while there is none.
  virtual bool read(char* value, size_t size, uint64_t* sequence) = 0;
};

// Where settings are kept between launches. The vehicle uses NBT Manager's
// data folder; tests supply their own.
class SettingsStore {
 public:
  enum class Saved { Ok, Failed, Uncertain };
  // None: nothing usable is saved (no file, or one that can't be decoded), so
  // saving replaces it. Unreadable: the file could not be read this time (an
  // I/O or folder error); it is left alone for the rest of the launch.
  enum class Loaded { Ok, None, Unreadable };
  virtual ~SettingsStore() {}
  // Fill a new, unused workspace with the saved settings.
  virtual Loaded load(Workspace& fresh) = 0;
  virtual Saved save(const Workspace& current) = 0;
};

// The vehicle's fuel settings: four short pages instead of the development
// harness's nine. Inputs the driver enters are used as entered; there are no
// separate confirmation steps.
class FuelMenu {
 public:
  // Live is the page main.cpp's UP shortcut opens: the one with the fuel level.
  enum Screen { Menu, Plan, Tank, Pumps, Display, History, Live = Tank };
  enum class Level { Manual, NoAccess, Waiting, Unreadable, TooHigh, Ready };
  // Ethanol in tank: hand-entered, or the engine's reading and why it is missing.
  enum class Ethanol { Manual, NoAccess, NotAllowed, NoMhd, Waiting, NoAnswer, Unreadable, Ready };
  typedef uint64_t (*Clock)();
  // A US 2017 340i xDrive sedan's tank: about 60 L / 15.8 US gal.
  static constexpr double factory_liters() { return 60.0; }
  // iDrive only sends sensors.fuel when the value changes. NBT Manager keeps
  // the latest one while the app runs, so it stays current; hand it to the
  // planner again well inside the planner's 15-second freshness window.
  static constexpr uint64_t repeat_ms() { return 5000; }

  FuelMenu(Clock clock, FuelFeed* feed, EthanolFeed* engine = NULL)
      : clock_(clock), feed_(feed), engine_(engine), view_{draw_settings, NULL, this, 1} {
    now_ = clock_();
    me_context(&model_.state, 1, 1, 0, now_);
    me_prefs p = model_.prefs();
    // Ethanol from the engine (MHD) unless Manual is picked; Manual only
    // where nothing can read the engine (the desktop and module builds).
    p.ethanol_manual = engine_ ? 0 : 1;
    p.level_manual = 0;    // fuel level from the car unless Manual is picked
    p.capacity = factory_liters();
    model_.update_prefs(p);
    // Pump station 1 holds the pump blends in use.
    x_.station_mask = 1; x_.station_gas[0] = model_.prefs().gas; x_.station_flex[0] = model_.prefs().flex;
  }
  FuelMenu(const FuelMenu&) = delete;
  FuelMenu& operator=(const FuelMenu&) = delete;

  Workspace& model() { return model_; }
  Screen screen() const { return screen_; }

  // Restore the saved settings, then keep each change. Call once, right
  // after construction, and only for a user launch (never a health check).
  // Kept: every setting on the four pages, the entered tank ethanol and
  // Fuel in tank, and the fueling state (held plan, last plan, waits).
  // The car's own readings come back from the car.
  void use_store(SettingsStore* store) {
    store_ = store;
    if (!store_) return;
    Workspace fresh;
    bool outdated = false;
    const SettingsStore::Loaded loaded = store_->load(fresh);
    store_blocked_ = loaded == SettingsStore::Loaded::Unreadable;
    if (loaded == SettingsStore::Loaded::Ok) {
      me_prefs p = fresh.prefs();
      // Before MEW3, Manual was the only choice, so it was not picked: start in Auto.
      if (!engine_) p.ethanol_manual = 1;
      else if (!fresh.ethanol_choice_saved()) p.ethanol_manual = 0;
      if (!(p.capacity > 0)) p.capacity = factory_liters();
      restored_ = model_.update_prefs(p);
      if (restored_) {
        // Keep the app's own color unless NBT Manager's setting changed since.
        if (!fresh.manager_accent() || fresh.manager_accent() == model_.manager_accent())
          model_.set_accent_rgb(fresh.accent_rgb());
        else outdated = true;  // record it, so a later change back is not mistaken for no change
        double ethanol = 0;
        if (fresh.saved_ethanol(&ethanol)) {
          if (model_.prefs().ethanol_manual) me_manual(&model_.state, 1, ethanol);
          else keep_fallback(ethanol);
        }
        restore_fill(fresh.fill_memo());
        x_ = fresh.extras();
        // Before MEW5 there were no stations: station 1 is the pumps in use.
        if (!(x_.station_mask & (1u << x_.station))) {
          x_.station_mask |= 1u << x_.station;
          x_.station_gas[x_.station] = model_.prefs().gas; x_.station_flex[x_.station] = model_.prefs().flex;
        }
        if (model_.prefs().target > x_.max_blend + 1e-9) {
          me_prefs q = model_.prefs(); q.target = x_.max_blend; model_.update_prefs(q);
        }
        drop_plans_over_max();
        // A check left at "level not measured" with no Fill done waiting for
        // it is over; an earlier check set aside for it carries on.
        if (x_.check == 1 && !after_fill_ && !held_after_ && !level_unsure_) resume_prev_check();
        if (x_.check == 2 && !(model_.prefs().history_count && model_.prefs().history[0].status == ME_FILL_MATCHED)) x_.check = 0;
      }
    }
    // What the store holds, or defaults, including the restored fueling
    // state: a wait that later ends on its own is then seen as a change.
    model_.set_fill_memo(fill_memo());
    model_.set_extras(x_);
    saved_valid_ = model_.encode(saved_, sizeof saved_) && !outdated;
    if (outdated) persist();
    refresh();
  }
  bool restored() const { return restored_; }
  // The message shown under the page's help lines (NULL when none).
  const char* notice() const { return notice_; }
  bool plan_held() const { return held_; }
  const Workspace::Extras& extras() const { return x_; }
  bool editing() const { return adjust_ != None; }
  // The planned total (L) of the held plan; for tests.
  double held_final_liters() const { return held_view_.input.final_volume; }
  // The Display page's line about saved settings.
  const char* save_line() const {
    return !store_ ? "Settings are not kept in this mode." :
           store_blocked_ ? "Saved settings could not be read; changes not saved." :
           save_failed_ ? "Settings could not be saved on this head unit." :
           save_uncertain_ ? "Settings saved; the head unit did not confirm the write." :
                             "Settings are kept between launches.";
  }
  // NBT Manager's accent setting: at startup (before use_store) and when it
  // changes while the app runs.
  bool apply_accent(uint32_t rgb) {
    model_.note_manager_accent(rgb);
    const bool ok = model_.set_accent_rgb(rgb);
    persist();
    return ok;
  }
  // What the car can change without any input: the fuel level and the plan
  // it feeds. Also keeps the car's value fresh. Redraw when this changes.
  uint64_t live_key() {
    refresh();
    return key_now();
  }
  // True when the car's data has changed since the last drawn frame (the
  // dashboard or a settings page). Every draw records the key of the
  // snapshot it drew, so a reading that arrives just after a draw is never
  // mistaken for one already on screen.
  // Pages that show the car's readings or the plan they feed. The Pumps and
  // Display pages don't, so a new reading never redraws them.
  bool page_shows_live() const { return screen_ == Plan || screen_ == Tank || screen_ == Menu; }
  // The Pump fuel and History pages show the blend check's result: they
  // redraw when it changes (a check finishing), not on every fuel reading.
  uint64_t results_key() const {
    const me_prefs& p = model_.prefs();
    uint64_t key = uint64_t(p.history_count) | uint64_t(x_.check) << 8 | uint64_t(suggest_valid()) << 10 |
                   uint64_t(p.history_count ? p.history[0].status : 0) << 11;
    key = key * 1000003u + (p.history_count ? p.history[0].measured_mp : 0);
    // The amount History shows as added (corrected when more fuel settles).
    key = key * 1000003u + uint64_t(int64_t(x_.observed[0] * 1000.) & 0xffffffff);
    return key * 1000003u + uint64_t(int64_t(x_.suggest_flex * 1000.));
  }
  // Every page's footer names the sources: a change there redraws it too.
  bool page_needs_live_redraw() const {
    if (page_shows_live() || sources_name() != drawn_sources_) return true;
    return (screen_ == Pumps || screen_ == History) && results_key() != drawn_results_;
  }
  bool live_changed() {
    refresh();
    return key_now() != drawn_key_;
  }
  uint64_t key_now() const {
    const me_view r = me_get_readings(&model_.state, now_);
    const me_view v = plan_view();
    uint64_t key = uint64_t(level()) | uint64_t(v.phase) << 4 | uint64_t(r.has_level) << 9 |
                   uint64_t(ethanol()) << 10 | uint64_t(r.has_ethanol) << 14 | uint64_t(held_) << 15 |
                   uint64_t(paused()) << 16 | uint64_t(awaiting_level()) << 17 | uint64_t(x_.check) << 18 |
                   uint64_t(check_new_) << 20 | uint64_t(after_fill_) << 21 | uint64_t(last_ok_) << 22 |
                   uint64_t(fuel_press()) << 23;  // the fueling button's label
    key = key * 1000003u + results_key();
    const double parts[] = {r.has_level ? r.remaining : -1, r.has_ethanol ? r.ethanol : -1,
                            v.result.flex, v.result.gas};
    for (double x : parts) key = key * 1000003u + uint64_t(int64_t(x * 1000. + .5) & 0xffffffff);
    return key;
  }
  // The dashboard frame built last is on screen now: its fueling button is
  // what a press means. Events handled in the same batch before the paint
  // build frames that were never seen, so they don't count until then.
  void frame_presented() { painted_press_ = drawn_press_; painted_amounts_ = drawn_amounts_; settings_presented(); }
  // A settings page was put on screen: a No fuel warning armed before it
  // has now been seen, so the next press may confirm it.
  void settings_presented() { if (nofuel_armed_) nofuel_shown_ = true; }
  unsigned preset_focus() const { return preset_focus_; }

  void open(Screen screen = Menu) {
    refresh();
    if (screen != Menu) screen_ = screen;
    adjust_ = None; notice_ = NULL; dash_notice_ = NULL;
    categories_ = screen == Menu;
    focus_ = categories_ ? 0 : entry_focus();
  }
  // BACK inside a page returns to the page list; false when already there.
  bool up() {
    if (adjust_ != None) { adjust_ = None; notice_ = NULL; return true; }
    if (categories_) return false;
    categories_ = true; focus_ = 0; notice_ = NULL;
    return true;
  }
  bool navigate(nbt::ui::NavKey key) {
    using namespace nbt::ui;
    if (adjust_ != None) return false;
    if (key == kNavLeft && !categories_) return up();
    if (!categories_) return false;
    if (key == kNavRight || key == kNavSelect) { categories_ = false; focus_ = entry_focus(); return true; }
    if (key == kNavNext || key == kNavDown || key == kNavPrev || key == kNavUp) {
      const int pages = History - Plan + 1;
      const int step = key == kNavNext || key == kNavDown ? 1 : pages - 1;
      screen_ = static_cast<Screen>(Plan + (int(screen_) - Plan + step) % pages);
      focus_ = 0; notice_ = NULL;
      return true;
    }
    return false;
  }
  void focus(size_t f) { focus_ = f; }

  void render(nbt::ui::Page& page) {
    refresh();
    // The row the knob is on, so a change in the rows above it (a fuel
    // reading can add or remove one) never moves the focus onto another
    // action. If that action is gone, the focus goes to the first row,
    // which only opens an editor or a message.
    const unsigned focused = focus_ < used_ ? actions_[focus_] : unsigned(None);
    const Screen drawn = screen_;
    rows_.clear(); used_ = 0; lines_ = 0;
    page.title = "";
    page.backdrop = nbt::ui::kBackdropDim;
    page.line_count = 0;
    switch (screen_) {
      case Menu: case Plan: plan_page(); break;
      case Tank: tank_page(); break;
      case Pumps: pump_page(); break;
      case Display: display_page(); break;
      case History: history_page(); break;
    }
    page.items = &rows_;
    page.custom = &view_;
    ++view_.key;
    if (focused != None && drawn == shown_screen_ && !categories_ &&
        (focus_ >= used_ || actions_[focus_] != focused)) {
      size_t at = 0;
      for (size_t i = 0; i < used_; ++i) if (actions_[i] == focused) { at = i; break; }
      focus_ = at;
    }
    if (focus_after_ != None) {
      for (size_t i = 0; i < used_; ++i) if (actions_[i] == focus_after_) { focus_ = i; break; }
      focus_after_ = None;
    }
    shown_screen_ = drawn;
    if (focus_ >= used_) focus_ = used_ ? used_ - 1 : 0;
    drawn_key_ = key_now();
    drawn_results_ = results_key();
    drawn_sources_ = sources_name();
    page.focus = focus_;
    page.hint = NULL;
  }

  bool edit(const nbt::ui::NavEvent& event) {
    using namespace nbt::ui;
    if (adjust_ == None) return false;
    switch (event.key) {
      case kNavPrev: case kNavUp: case kNavLeft: step(-1); guess_ = false; break;
      case kNavNext: case kNavDown: case kNavRight: step(1); guess_ = false; break;
      case kNavSelect: {
        // A starting guess (no reading or entry to start from) is never
        // taken as a measurement: it has to be turned to first.
        if (guess_) { notice_ = "Turn to set the value first."; break; }
        const bool ok = set_number(adjust_, draft_);
        adjust_ = None;
        // "Saved." only when the settings on the head unit hold this value.
        const char* warning = persist();
        notice_ = !ok ? "Not saved: value out of range." : warning ? warning :
                  store_blocked_ ? "Changed for now. Saved settings could not be read." :
                  failed_valid_ ? kNotSaved : "Saved.";
        break;
      }
      case kNavBack: adjust_ = None; notice_ = "Not changed."; break;
      case kNavOption: case kNavQuit: adjust_ = None; notice_ = NULL; return false;
      default: break;
    }
    return true;
  }

  void select(size_t i) {
    const KeepChanges keep(*this);
    refresh();
    if (i >= used_) return;
    focus_ = i; notice_ = NULL;
    const unsigned id = actions_[i];
    me_prefs p = model_.prefs();
    if (id >= Accent && id <= RestoreAccent) {
      const uint32_t rgb = id == RestoreAccent ? theme::DefaultAccent : theme::choice(id - Accent).rgb;
      notice_ = model_.set_accent_rgb(rgb) ? (id == RestoreAccent ? "BMW Orange restored." : "Color applied.")
                                            : "Color not changed.";
      return;
    }
    if (held_ && changes_plan(id)) { notice_ = "Cancel the held plan to change this."; return; }
    if (id >= Button && id < Button + Workspace::Buttons) { start_edit(id); return; }
    switch (id) {
      case Target: case FillAmount: case Tolerance: case Capacity: case Gas: case Flex: case MaxBlend:
        start_edit(id); return;
      case Station: next_station(); return;
      case UseSuggest: {
        if (!suggest_valid()) { x_.suggest_flex = -1; notice_ = "That station's pumps changed since the fill."; return; }
        const double e = x_.suggest_flex;
        const unsigned st = x_.check_station;
        bool ok;
        if (st == x_.station) {
          ok = set_number(Flex, e);  // the pumps in use: the plan follows
        } else {
          ok = e > x_.station_gas[st] + 0.01 && e <= 100;
          if (ok) x_.station_flex[st] = e;
        }
        if (ok) x_.suggest_flex = -1;
        if (ok) {
          x_.suggest_flex = -1;
          snprintf(status_, sizeof status_, "Station %u flex fuel set to E%.0f.", st + 1, e);
          notice_ = status_;
          focus_ = 0;
        } else notice_ = "Flex fuel not changed.";
        return;
      }
      case StartFill:
        hold_plan();
        // Land on Done fueling, the next step, not the read-only target row.
        if (held_) focus_after_ = Filled;
        return;
      case CancelFill: {
        // A level still arriving could be fuel going in: wait for it.
        if (level_arriving()) { notice_ = kLevelArriving; return; }
        const me_view r = me_get_readings(&model_.state, now_);
        const bool rose_while_held = rose();
        held_ = false;
        notice_ = "Plan released.";
        if (!held_after_ && !p.level_manual &&
            (rose_while_held || !r.has_level || !level_read_now() || r.capacity_conflict ||
             r.remaining - held_view_.remaining >= kLevelMoved)) {
          // Fuel went in while the plan was held (or may have: the car's
          // level is missing, or more than the tank holds): Cancel doesn't
          // say how much of which, so the blend in the tank is unknown until
          // the engine (or an entry) says what it is.
          // How much went in is in doubt too: the level must settle above the
          // plan's before a new plan (or the driver says none went in). A check
          // of an earlier fill no longer applies: this fuel changed the mix.
          // An earlier fill's blend not yet seen by the engine keeps its
          // baseline (the blend before it); its check waits aside until the
          // amount is known: more fuel retires it, none brings it back.
          keep_auto_baseline();
          if (!keeps_baseline_) e_ref_ = held_view_.ethanol;
          fill_blend_ = held_view_.ethanol; fill_ref_ = held_view_.remaining;
          e_wait_ = true; mismatch_ = true; cancelled_ = true; level_unsure_ = true;
          suspend_check(); anchor_engine();
          notice_ = "Plan released. Fuel went in: check ethanol.";
          return;
        }
        if (held_after_) {
          // A last plan held again and then cancelled: the Fill done before
          // it is still unresolved, so its waits and last plan come back.
          held_after_ = false;
          after_fill_ = true; e_wait_ = held_e_wait_; mismatch_ = held_mismatch_;
          last_ok_ = !held_moved_; held_moved_ = false;
        }
        return;
      }
      case NoFuel: no_fuel(); return;
      case SplitYes: answer_split(true); return;
      case SplitNo: answer_split(false); return;
      case EthanolValue:
        if (p.ethanol_manual) start_edit(id);
        else notice_ = "Set Ethanol source to Manual to enter it yourself.";
        return;
      case EthanolSource: {
        // Keep a hand-entered value for when Manual is picked again.
        if (p.ethanol_manual && model_.state.manual_ethanol_set) keep_fallback(model_.state.manual_ethanol);
        p.ethanol_manual = !p.ethanol_manual;
        if (!model_.update_prefs(p)) { notice_ = "Ethanol source not changed."; return; }
        // To Auto: a wait only for an entry in Manual doesn't apply.
        if (!p.ethanol_manual && stale_wait_) { e_wait_ = false; mismatch_ = false; stale_wait_ = false; }
        plan_changed(EthanolSource);
        source_changed();
        if (p.ethanol_manual && has_fallback_) me_manual(&model_.state, 1, fallback_);
        if (p.ethanol_manual && manual_stale_ && !e_wait_) { e_wait_ = true; mismatch_ = true; stale_wait_ = true; }
        engine_frame_ = 0;  // use the engine's value right away
        refresh();
        return;
      }
      case Remaining:
        if (p.level_manual) start_edit(id);
        else notice_ = "Set Fuel level to Manual to enter it yourself.";
        return;
      case FillMode: {
        const Workspace::Mode m = model_.mode();
        bool ok;
        if (m == Workspace::Mode::Full) {
          // A partial fill needs an amount: start with 5 gal / 20 L.
          const double start = model_.gallons() ? 5 * Workspace::LitersPerUsGallon : 20.0;
          ok = model_.set_partial_fill(p.capacity > 0 && start > p.capacity ? p.capacity : start);
        } else if (m == Workspace::Mode::Partial) {
          ok = model_.set_mode(Workspace::Mode::Minimum, now_);
        } else {
          ok = model_.set_mode(Workspace::Mode::Full, now_);
        }
        if (!ok) notice_ = "Fill type not changed.";
        else plan_changed(FillMode);
        return;
      }
      case Closest: {
        if (awaiting_level() || last_shown()) { notice_ = awaiting_text(); return; }
        const double before = p.target;
        // A reachable but unpumpable target has no closer reachable blend:
        // the search below starts from it.
        if (!model_.smart_target(now_) && !too_small(live_view())) { notice_ = "No reachable blend with these inputs."; return; }
        if (model_.prefs().target > x_.max_blend + 1e-9) {
          me_prefs q = model_.prefs(); q.target = before; model_.update_prefs(q);
          notice_ = "The closest blend is above Max blend (Tank page).";
          return;
        }
        // The closest blend must also be one whose amounts, as shown, can be
        // pumped: else the nearest whole blend that can, within Max blend.
        if (!pumpable_now()) {
          const double chosen = model_.prefs().target;
          bool found = false;
          for (int k = 1; k <= 100 && !found; ++k) {
            for (int sign = -1; sign <= 1 && !found; sign += 2) {
              const double t = chosen + sign * k;
              if (t < 0 || t > 100 || t > x_.max_blend + 1e-9) continue;
              me_prefs q = model_.prefs(); q.target = t; model_.update_prefs(q);
              found = pumpable_now();
            }
          }
          if (!found) {
            me_prefs q = model_.prefs(); q.target = before; model_.update_prefs(q);
            notice_ = "No reachable blend can be pumped accurately with this fill.";
            return;
          }
        }
        if (model_.prefs().target != before) plan_changed(Closest);
        notice_ = "Target set to the closest reachable blend.";
        return;
      }
      case Filled: filled(); return;
      case LevelSource:
        p.level_manual = !p.level_manual;
        if (model_.update_prefs(p)) { notice_ = NULL; plan_changed(LevelSource); }
        else notice_ = "Fuel level source not changed.";
        if (!p.level_manual) fed_at_ = 0;  // use the car's value right away
        refresh();
        return;
      case Units:
        p.units = !p.units;
        if (!model_.update_prefs(p)) { notice_ = "Units not changed."; return; }
        // A held plan's amounts, rounded in the new units, must still make
        // its blend: else the units stay as they were while it is held.
        if (held_ && !actionable(held_view_)) {
          p.units = !p.units; model_.update_prefs(p);
          notice_ = "Units not changed: the held amounts would round off the plan.";
        }
        return;
      default: return;
    }
  }

  // The dashboard's button row: E30..E60, the fueling button (Start fill
  // holds the plan; Fill done updates the tank and releases it), then
  // Custom (opens the target). The footer says what a press did, or that
  // the change it made could not be saved.
  bool dashboard_event(nbt::ui::NavKey key) {
    using namespace nbt::ui;
    const KeepChanges keep(*this, &dash_notice_);
    refresh();
    if (key == kNavPrev || key == kNavLeft) { preset_focus_ = (preset_focus_ + 5) % 6; dash_notice_ = NULL; check_new_ = false; return true; }
    if (key == kNavNext || key == kNavRight) { preset_focus_ = (preset_focus_ + 1) % 6; dash_notice_ = NULL; check_new_ = false; return true; }
    if (key != kNavSelect) return false;
    check_new_ = false;  // the blend check stays in History
    if (preset_focus_ == 5) {
      // Custom opens the Plan page on Target blend, not editing: turning
      // moves between the settings, and a press starts changing the target.
      open(Plan);
      focus_ = 0;  // Target blend is the first row
      return false;
    }
    if (preset_focus_ == FuelButton) {
      // A press does what the button showed when it was pressed: if the
      // readings changed what it does since the last frame, the new label is
      // shown and nothing happens until it is pressed again. A press queued
      // behind one that acted waits for a frame too.
      const FuelPress press = fuel_press();
      const int shown = painted_press_;
      painted_press_ = -1;
      if (shown != int(press)) { dash_notice_ = "The fueling button changed. Check it and press again."; return true; }
      // Start fill holds the amounts on screen: if they changed since that
      // frame, the new ones are shown first.
      if (press == FuelPress::Hold && amounts_hash() != painted_amounts_) {
        dash_notice_ = "The amounts changed. Check them and press again.";
        return true;
      }
      switch (press) {
        case FuelPress::NoFuel: no_fuel(); dash_notice_ = notice_; return true;
        case FuelPress::SplitYes: answer_split(true); dash_notice_ = notice_; return true;
        case FuelPress::Done: filled(); dash_notice_ = notice_; return true;
        case FuelPress::Hold:
          hold_plan();
          dash_notice_ = held_ ? "Plan held. Press Fill done after fueling." : notice_;
          return true;
      }
      return true;
    }
    if (held_) { dash_notice_ = "Plan held: press Fill done first."; return true; }
    dash_notice_ = NULL;
    const unsigned target = x_.buttons[preset_focus_];
    if (target > x_.max_blend) {
      snprintf(dash_text_, sizeof dash_text_, "E%u is above Max blend E%u (Tank page)", target, x_.max_blend);
      dash_notice_ = dash_text_;
      return true;
    }
    set_number(Target, target);
    return true;
  }

  // The flex and gas amounts Start fill would hold, as the dashboard shows
  // them (0 = none): what a press is bound to besides its label.
  uint32_t amounts_hash() const {
    const me_view v = resumable() ? last_view_ : live_view();
    if (v.phase != ME_READY && v.phase != ME_ALREADY_IN_BAND) return 0;
    char f[32], g[32], t[32];
    me_format_fuel_volumes(v.result.flex, v.result.gas, model_.prefs().units, f, g, t, sizeof t);
    return text_hash(f) * 31u + text_hash(g);
  }
  void update_dashboard(Dashboard& d) {
    refresh();
    const bool paused_now = paused();
    // Paused: show why, not the held amounts.
    const me_view v = paused_now ? live_view() : plan_view();
    const me_view current = me_get_readings(&model_.state, now_);
    const me_prefs& p = model_.prefs();
    if (current.has_ethanol) percent(current.ethanol, dash_[0]); else strcpy(dash_[0], "--");
    if (current.has_level) volume(current.remaining, dash_[1]); else strcpy(dash_[1], "--");
    me_format_blend(p.target, 0, dash_[2], sizeof dash_[2]);
    if (p.capacity > 0) volume(p.capacity, dash_[3]); else strcpy(dash_[3], "--");
    // The last plan stays on screen (read only once the level moved) until
    // the fill is known; never one above Max blend or with an impossible tank.
    const bool last = last_shown() && v.phase != ME_TANK_CAPACITY_CONFLICT;
    const bool awaiting = !last && awaiting_level() && v.phase != ME_TANK_CAPACITY_CONFLICT;
    if (last) {
      me_format_fuel_volumes(last_view_.result.flex, last_view_.result.gas, p.units, dash_[4], dash_[5], dash_[6], sizeof dash_[6]);
    } else if (!awaiting && (v.phase == ME_READY || v.phase == ME_ALREADY_IN_BAND)) {
      me_format_fuel_volumes(v.result.flex, v.result.gas, p.units, dash_[4], dash_[5], dash_[6], sizeof dash_[6]);
    } else for (unsigned i = 4; i < 7; ++i) strcpy(dash_[i], "--");
    // No button stays lit for the current target (it's shown in TARGET
    // BLEND); a button lights only while the knob is on it.
    const int selected = -1;
    d = {dash_[0], dash_[1], dash_[2], dash_[3], dash_[4], dash_[5], dash_[6],
         current.has_ethanol ? int(current.ethanol * 42 / 100 + 0.5) : 0, selected, false};
    d.accent = model_.accent_rgb();
    d.focus = int(preset_focus_);
    snprintf(dash_info_, sizeof dash_info_, "%s  |  %s",
             paused_now ? "Plan paused" : held_ ? fill_progress(current) : last ? "Last plan" : level_brief(),
             model_.mode() == Workspace::Mode::Minimum ? "Minimum fill" : mode_name());
    d.info = dash_info_;
    // A plan that has since become ready makes "No plan to hold yet." untrue.
    if (dash_notice_ == kNoPlanToHold && v.phase == ME_READY) dash_notice_ = NULL;
    // So does a refused Fill done once the reading is back within Tank size.
    if (dash_notice_ == kTooMuchFuel && !paused_now) dash_notice_ = NULL;
    // The footer says what the wait needs now, not what it needed when pressed.
    if (is_awaiting_text(dash_notice_)) dash_notice_ = NULL;
    d.footer = paused_now ? "Plan paused: check Tank size" :
               dash_notice_ ? dash_notice_ : last ? kLastPlan : awaiting ? awaiting_text() :
               check_new_ ? check_line() : hint_line(v);
    for (unsigned i = 0; i < Workspace::Buttons; ++i) {
      snprintf(dash_buttons_[i], sizeof dash_buttons_[i], "E%u", x_.buttons[i]);
      d.buttons[i] = dash_buttons_[i];
    }
    const FuelPress press = fuel_press();
    drawn_press_ = int(press);  // counts once that frame is presented
    drawn_amounts_ = amounts_hash();
    d.fuel_button = press == FuelPress::Done ? "Fill done" : press == FuelPress::NoFuel ? "No fuel" :
                    press == FuelPress::SplitYes ? "Yes" : "Start fill";
    d.fuel_active = held_;
    if (awaiting) {
      const char* footer;
      awaiting_reason(&d.reason, &d.reason_detail, &footer);
    }
    else if (!last && v.phase != ME_READY && v.phase != ME_ALREADY_IN_BAND) no_plan_reason(v, current, &d.reason, &d.reason_detail);
    snprintf(dash_flex_, sizeof dash_flex_, "FLEX FUEL   %s", blend(p.flex, scratch_));
    snprintf(dash_gas_, sizeof dash_gas_, "GASOLINE   %s", blend(p.gas, scratch_));
    d.flex_label = dash_flex_;
    d.gas_label = dash_gas_;
    if (current.has_level && p.capacity > 0) {
      snprintf(dash_level_, sizeof dash_level_, "%s  (%.0f%%)", dash_[1], current.remaining * 100. / p.capacity);
      d.remaining = dash_level_;
    }
    if (adjusted(v, p)) {
      snprintf(planned_, sizeof planned_, "Planned %s", me_format_blend(v.input.target_pct, 2, scratch_, sizeof scratch_));
      d.planned = planned_;
    }
    drawn_key_ = key_now();
  }

  Level level() const {
    if (model_.prefs().level_manual) return Level::Manual;
    if (!feed_ || !feed_->granted()) return Level::NoAccess;
    if (!car_seen_) return Level::Waiting;
    if (!car_ok_) return Level::Unreadable;
    const me_view r = me_get_readings(&model_.state, now_);
    if (r.capacity_conflict) return Level::TooHigh;
    return r.from_idrive ? Level::Ready : Level::Waiting;
  }
  Ethanol ethanol() const {
    if (model_.prefs().ethanol_manual) return Ethanol::Manual;
    if (!engine_) return Ethanol::NoAccess;
    const me_view r = me_get_readings(&model_.state, now_);
    if (r.has_ethanol) return Ethanol::Ready;
    switch (engine_seen_.status) {
      case engine::Status::NoChannel: return Ethanol::NoAccess;
      case engine::Status::NotAllowed: return Ethanol::NotAllowed;
      case engine::Status::NoMhd: return Ethanol::NoMhd;
      case engine::Status::NoAnswer: case engine::Status::Busy: return Ethanol::NoAnswer;
      case engine::Status::Unreadable: return Ethanol::Unreadable;
      default: return Ethanol::Waiting;
    }
  }

 private:
  enum Id { None, Target, FillMode, FillAmount, Tolerance, Closest, Filled,
            EthanolValue, LevelSource, Remaining, Capacity, Units, Gas, Flex, EthanolSource,
            StartFill, CancelFill, MaxBlend, Station, UseSuggest, NoFuel, SplitYes, SplitNo, Button = 24,
            Accent = 40, RestoreAccent = Accent + theme::Count };
  enum { Rows = 16, Lines = 3, CarText = 201 };
  // The dashboard's target presets; the fueling button takes the fifth place.
  enum { FuelButton = 4 };

  Workspace model_;
  Clock clock_;
  FuelFeed* feed_;
  EthanolFeed* engine_;
  // The engine's latest reading, the last frame handed to the planner, and
  // the hand-entered ethanol kept for Manual while Auto is in use.
  engine::Reading engine_seen_;
  uint64_t engine_frame_ = 0;
  bool has_fallback_ = false;
  // A fill went in since Manual's value was entered (and nothing confirmed
  // the blend for Manual since): that value is only where the editor starts,
  // never a reading. stale_wait_: the wait for an entry this set up.
  bool manual_stale_ = false, stale_wait_ = false;
  bool keeps_baseline_ = false;  // the last Done/Cancel kept an earlier fill's baseline
  double fallback_ = 0;
  // Settings kept between launches: the store and the record it last took.
  SettingsStore* store_ = NULL;
  bool restored_ = false, saved_valid_ = false, save_failed_ = false, save_uncertain_ = false;
  bool store_blocked_ = false;  // the saved file could not be read: never overwrite it
  // A plan held while fueling: the car's rising fuel level (and an engine
  // that stops answering with the ignition off) must not change it.
  bool held_ = false;
  me_view held_view_ = {};
  const char* dash_notice_ = NULL;  // what the last dashboard press did, in the footer
  uint64_t drawn_key_ = 0;          // key_now() of the last frame drawn
  Screen shown_screen_ = Menu;      // the page the last render drew
  unsigned focus_after_ = None;     // the row to focus on the next render
  // The settings record of the last failed write: retried only once it changes.
  unsigned char failed_[Workspace::PreferenceBytes] = {};
  bool failed_valid_ = false;
  static constexpr const char* kNoPlanToHold = "No plan to hold yet.";
  static constexpr const char* kNotSaved = "Changed, but not saved on the head unit.";
  static constexpr const char* kTooMuchFuel = "Fuel in tank is more than Tank size. Check Tank page.";
  static constexpr const char* kAwaitingLevel = "Waiting for new fuel level, or set Manual";
  static constexpr const char* kEnterLevel = "Enter Fuel in tank after the fill";
  static constexpr const char* kEnterEthanol = "Enter Ethanol in tank after the fill";
  static constexpr const char* kAskSplit = "Did you pump these amounts? Yes, or No / not sure (Plan)";
  static constexpr const char* kAwaitingBlend = "Waiting for the new blend from the engine";
  static constexpr const char* kMismatch = "Fill didn't match the plan: check ethanol";
  static constexpr const char* kCancelledFuel = "Fuel went in before Cancel: check ethanol";
  static constexpr const char* kFillPending = "Fill done. Waiting for the new fuel level.";
  static constexpr const char* kLastPlan = "Last plan: waiting for new fuel level";
  static constexpr const char* kLevelArriving = "Fuel level just changed. Press again.";
  static constexpr const char* kHeldJustNow = "Plan held. Press Fill done after fueling.";
  static constexpr const char* kOverMaxDropped = "Saved plan can't be checked against Max blend: released.";
  static constexpr double kLevelMoved = 0.5;  // L: a real change in the car's level
  static constexpr double kSettleBand = 0.2;  // L: the most a settled level may wander
  static constexpr uint64_t kConfirmMs = 10000;  // a second press confirms within this
  static constexpr uint64_t kCarLevelFreshMs = 15000;  // the car's level counts this long, as in the planner
  unsigned char saved_[Workspace::PreferenceBytes] = {};
  // Saves what an input changed once it is handled. With `note`, a save
  // warning also replaces that message (the dashboard's footer).
  struct KeepChanges {
    FuelMenu& menu;
    const char** note;
    explicit KeepChanges(FuelMenu& m, const char** shown = NULL) : menu(m), note(shown) {}
    ~KeepChanges() {
      const char* warning = menu.persist();
      if (note && warning) *note = warning;
    }
  };
  uint64_t now_ = 0;
  Screen screen_ = Plan;
  bool categories_ = true;
  size_t focus_ = 0;
  unsigned adjust_ = None;
  double draft_ = 0;
  uint64_t last_step_ = 0;
  int streak_ = 0;
  const char* notice_ = NULL;
  unsigned preset_focus_ = 0;
  // The car's fuel level as last received, and what was handed to the planner.
  bool car_seen_ = false, car_ok_ = false;
  uint64_t car_seq_ = 0, fed_seq_ = 0, fed_at_ = 0;
  bool car_pending_ = false;  // a new car value not yet given to the planner
  uint64_t level_since_ = 0;   // since when the car's level has been usable and unchanged (0 = not)
  uint64_t level_seen_at_ = 0; // when the level was last looked at
  static const uint64_t kLevelGapMs = 5000;  // longer without a look breaks the dwell
  double level_l_ = -1;        // that level
  static constexpr uint64_t kLevelSettleMs = 20000;  // a fill's level counts once it held this long
  // Older messages seen again (a sequence lower than the latest, with a text
  // seen before at that sequence) count only once they have stayed this long.
  static constexpr uint64_t kReplayMs = 10000;
  struct Seen { uint64_t seq; uint32_t hash; };
  Seen seen_[8] = {};
  unsigned seen_n_ = 0;
  uint64_t max_seq_ = 0;  // the highest sequence of the car's level ever taken
  uint64_t replay_since_ = 0, replay_seq_ = 0;
  uint32_t replay_hash_ = 0;
  // Steady runs of the engine's answers.
  struct Run {
    uint64_t at = 0, last = 0, seq = 0, fails = 0;
    double lo = 0, hi = 0, e = 0;
    void reset() { at = 0; }
    uint64_t span() const { return at ? last - at : 0; }
    bool fresh(uint64_t now) const { return at && now <= last + kSampleGapMs; }
    // A new answer: it carries the run on when it follows the last one
    // within kSampleGapMs with no failed attempt in between, and stays
    // within 1 point; otherwise it starts a new run.
    void add(const engine::Reading& s) {
      if (at && s.sequence == seq) return;
      const double v = s.percent;
      if (!at || s.failures != fails || s.at > last + kSampleGapMs || v < hi - 1 || v > lo + 1) {
        at = s.at ? s.at : 1; lo = hi = v;
      }
      if (v < lo) lo = v;
      if (v > hi) hi = v;
      last = s.at; seq = s.sequence; fails = s.failures; e = v;
    }
  };
  Run e_run_;   // the engine's answers since its blend last moved: the wait after a fill
  Run c_run_;   // the same, for the blend check after the drive
  // Buttons, max blend, pump stations and the fill being checked (saved).
  Workspace::Extras x_;
  bool check_new_ = false;       // a blend check just finished: say so on the dashboard
  static constexpr uint64_t kSettleMs = 120000;      // blend check: 2 min within 1 point
  static constexpr uint64_t kBlendSettleMs = 30000;  // a new blend after a fill: 30 s within 1 point
  static constexpr uint64_t kLongSettleMs = 300000;  // any steady blend after a fill: 5 min within 1 point
  static constexpr uint64_t kSampleGapMs = 5000;     // a longer gap between answers starts a run again
  static constexpr double kGaugeL = 0.5;             // L: how far the car's gauge may be off a fill
  static constexpr double kGaugeMinL = 1.0;          // L: a smaller fill is below what the gauge shows
  double fill_observed_ = -1;    // liters the car measured going in, for the history
  // A last plan held again (Start fill after Fill done): the Fill done it
  // set aside, brought back if the hold is cancelled.
  bool held_after_ = false, held_e_wait_ = false, held_mismatch_ = false;
  // While a last plan is held again: a steady blend away from it was seen,
  // so Cancel never makes that plan actionable again (saved: LastPlan clear).
  bool held_moved_ = false;
  uint64_t drawn_results_ = 0;   // results_key() of the last settings page drawn
  const char* drawn_sources_ = NULL;  // sources_name() in that page's footer
  char dash_buttons_[Workspace::Buttons][8] = {};
  char dash_text_[64] = {}, progress_[48] = {}, check_text_[64] = {}, hist_label_[64] = {}, hist_value_[32] = {};
  bool after_fill_ = false;   // Fill done; waiting for a new fuel level
  double fill_ref_ = 0;       // the level (L) the fill was planned on
  bool rose_ = false;         // the car reported a level kLevelMoved above the plan's since it was held
  bool level_unsure_ = false; // after a Cancel: more fuel was reported (or none), the level is in doubt
  bool auto_pending_ = false; // a fill completed with Manual ethanol: Auto must see the new blend first
  uint64_t nofuel_armed_ = 0; // the first No fuel press after a reported rise (0 = none)
  bool nofuel_shown_ = false;  // that press's warning has been on screen since
  int painted_press_ = -1;  // the fueling button's action on the last presented frame (-1 = none since a press)
  int drawn_press_ = -1;    // its action as last built, not yet presented
  uint32_t painted_amounts_ = 0, drawn_amounts_ = 0;  // the amounts shown with it, the same way
  // Manual ethanol, car's level: the fill's total matched; the split between
  // the pumps is the driver's to confirm. The amounts are the checked fill's
  // (x_.check_flex_l / check_gas_l, saved with the extras).
  bool ask_split_ = false;
  mutable char split_text_[112] = "";
  char answer_text_[48] = "";
  uint64_t e_anchor_ = 0;     // engine answers older than this predate the fill's evidence
  double level_lo_ = 0, level_hi_ = 0;  // the band the car's level has stayed in since level_since_
  double fill_added_ = 0;     // the fuel (L) the plan added
  double fill_blend_ = 0;     // the blend the plan made
  double e_ref_ = 0;          // the blend the fill was planned on
  bool e_wait_ = false;       // waiting for a new blend (engine, or entered)
  bool guess_ = false;        // the editor starts from a guess, not a value
  bool e_entered_ = false;    // Ethanol in tank entered by hand after the Fill done
  bool cancelled_ = false;    // the blend is unknown because fuel went in before a Cancel
  uint64_t e_wait_at_ = 0;    // when the wait for the engine's new blend began (0 = not waiting)
  double last_car_l_ = -1;    // the car's last usable level (L)
  uint64_t last_car_at_ = 0;  // when it was read (0 = never)
  me_sample last_ok_e_ = {0., 0, 0u};  // the engine's last good answer
  uint64_t missing_since_ = 0;  // when the car's value went missing
  bool mismatch_ = false;     // the measured fill didn't match the plan
  uint64_t held_at_ = 0;      // when the plan was held
  me_view last_view_ = {};    // the plan the last Fill done followed
  bool last_ok_ = false;      // it still applies (no input changed since)
  char car_text_[CarText] = {};
  // This frame's rows and lines.
  nbt::ui::ItemList<Rows> rows_;
  unsigned actions_[Rows] = {};
  bool muted_[Rows] = {};
  size_t used_ = 0;
  const char* lines_text_[Lines] = {};
  size_t lines_ = 0;
  nbt::ui::Custom view_;
  char scratch_[32] = {}, value_[32] = {}, ethanol_text_[32] = {}, status_[96] = {}, range_[96] = {}, dash_[7][32] = {};
  char dash_info_[96] = {}, dash_level_[72] = {}, dash_flex_[48] = {}, dash_gas_[48] = {}, planned_[48] = {};

  // Write the settings only when they differ from what was last written.
  // A change that isn't saved says so where it was made: the warning is
  // returned (NULL when there was nothing to write or it was written).
  const char* persist() {
    if (!store_) return NULL;
    unsigned char record[Workspace::PreferenceBytes];
    model_.set_fill_memo(fill_memo());
    model_.set_extras(x_);
    if (!model_.encode(record, sizeof record)) {
      // Settings that can't be written are never reported as saved.
      save_failed_ = true; failed_valid_ = false; save_uncertain_ = false;
      return notice_ = kNotSaved;
    }
    if (saved_valid_ && !memcmp(record, saved_, sizeof record)) {
      // Back to what the head unit holds: nothing is left unsaved.
      failed_valid_ = false; save_failed_ = false;
      return NULL;
    }
    if (store_blocked_) {
      notice_ = "Changed for now. Saved settings could not be read.";
      memcpy(saved_, record, sizeof saved_); saved_valid_ = true;  // say so once per change
      return notice_;
    }
    // A write that failed is tried again once the settings change, not on
    // every knob click in between.
    if (failed_valid_ && !memcmp(record, failed_, sizeof record)) return kNotSaved;
    const SettingsStore::Saved result = store_->save(model_);
    save_failed_ = result == SettingsStore::Saved::Failed;
    failed_valid_ = save_failed_;
    if (save_failed_) memcpy(failed_, record, sizeof failed_);
    save_uncertain_ = result == SettingsStore::Saved::Uncertain;
    if (save_failed_) notice_ = kNotSaved;
    else if (save_uncertain_) notice_ = "Changed. The head unit did not confirm the save.";
    if (!save_failed_) { memcpy(saved_, record, sizeof saved_); saved_valid_ = true; }  // a failure retries next change
    return save_failed_ || save_uncertain_ ? notice_ : NULL;
  }

  // Start fueling: keep the plan on screen as it is now.
  void hold_plan() {
    const me_view v = live_view();  // Max blend applies to what is held
    if (level_arriving()) { notice_ = kLevelArriving; return; }
    if (resumable()) {
      // Set the unresolved Fill done aside: Cancel brings it back.
      held_after_ = true; held_e_wait_ = e_wait_; held_mismatch_ = mismatch_; held_moved_ = false;
      held_ = true; held_view_ = last_view_; held_at_ = now_;
      after_fill_ = false; e_wait_ = false; mismatch_ = false; last_ok_ = false;
      notice_ = "Last plan held again.";
      return;
    }
    if (awaiting_level() && v.phase != ME_TANK_CAPACITY_CONFLICT) { notice_ = awaiting_text(); return; }
    if (v.phase != ME_READY) { notice_ = kNoPlanToHold; return; }
    const me_view kept = as_saved(v);
    if (!measurable(v) || !actionable(kept)) { notice_ = kNoPlanToHold; return; }
    held_ = true; held_view_ = kept; held_at_ = now_; check_new_ = false; rose_ = false;
    notice_ = "Plan held until Done fueling or Cancel.";
  }

  // The plan on screen: the held one while fueling, else the live one.
  me_view plan_view() const { return held_ ? held_view_ : live_view(); }
  // The planner's view with Max blend applied to the blend a plan ends at,
  // including one moved by Tolerance: never a plan that ends above it.
  me_view live_view() const {
    me_view v = capped_view();
    if (v.phase == ME_READY && !measurable(v)) {
      v.phase = ME_IMPOSSIBLE; v.result.min_pct = v.result.max_pct = -1;  // too_small(v)
    }
    return v;
  }
  // A recipe whose amounts, as shown (to 0.01 gal or L), would make a blend
  // above Max blend or more than half a point off the one the exact amounts
  // make: too small to pump reliably, so it is withheld.
  // A saved plan's amounts, level and blend are kept to the milliliter and
  // 0.001 point, which moves its exact blend by up to this much: a plan that
  // was pumpable when held stays pumpable when it is restored.
  static double saved_drift(const me_view& v) {
    const double vol = v.remaining + v.result.flex + v.result.gas;
    if (!(vol > 0)) return 0;
    const double e = (v.remaining * v.ethanol + v.result.flex * v.input.flex_pct + v.result.gas * v.input.gas_pct) / vol;
    return 0.0005 * (fabs(v.ethanol - e) + v.remaining + fabs(v.input.flex_pct - e) + fabs(v.input.gas_pct - e)) / vol + 1e-9;
  }
  bool measurable_saved(const me_view& v) const { return measurable(v, saved_drift(v)); }
  bool measurable(const me_view& v, double slack = 0) const {
    const double unit = model_.gallons() ? Workspace::LitersPerUsGallon : 1;
    const double x = v.result.flex / unit * 100., y = v.result.gas / unit * 100.;
    int fx = int(floor(x)), gx = int(floor(y));
    const int extra = int(floor(x + y + .5)) - fx - gx;  // as me_format_fuel_volumes rounds them
    if (extra == 2) { ++fx; ++gx; } else if (extra == 1) { if (x - fx >= y - gx) ++fx; else ++gx; }
    const double f = fx / 100. * unit, g = gx / 100. * unit, vol = v.remaining + f + g;
    if (v.result.flex + v.result.gas > 0 && fx + gx == 0) return false;
    const double exact_vol = v.remaining + v.result.flex + v.result.gas;
    if (!(vol > 0) || !(exact_vol > 0)) return true;
    const double b = (v.remaining * v.ethanol + f * v.input.flex_pct + g * v.input.gas_pct) / vol;
    const double exact = (v.remaining * v.ethanol + v.result.flex * v.input.flex_pct + v.result.gas * v.input.gas_pct) / exact_vol;
    // Rounding to the display's 0.01 moves a real fill's blend by a few
    // thousandths of a point; past Max by more than 0.1 point is the recipe.
    if (x_.max_blend < 100 && b > x_.max_blend + 0.1) return false;
    return fabs(b - exact) <= 0.5 + slack;
  }
  bool pumpable_now() const {
    const me_view v = live_view();
    return (v.phase == ME_READY || v.phase == ME_ALREADY_IN_BAND) && !too_small(v);
  }
  static bool too_small(const me_view& v) { return v.phase == ME_IMPOSSIBLE && v.result.min_pct < 0; }
  me_view capped_view() const {
    me_view v = model_.view(now_);
    const double m = x_.max_blend;
    const me_prefs& p = model_.prefs();
    if (m >= 100 || p.target + p.tolerance <= m + 1e-9) return v;
    if (v.phase != ME_READY && v.phase != ME_ALREADY_IN_BAND) return v;
    me_input in = v.input;
    in.target_pct = p.target;
    if (!p.minimum) {
      // An exact target is never above Max (the target can't be); only a
      // nearest reachable blend within Tolerance can be. Then everything in
      // reach is above it.
      if (v.input.target_pct <= m + 1e-9) return v;
      v.input = in; v.phase = ME_IMPOSSIBLE; v.result.gas = v.result.flex = 0;
      return v;
    }
    // Minimum fill: plan into the part of the tolerance band at or below Max.
    in.final_volume = p.capacity;
    // The band never reaches below E0 (a low target with a wide tolerance).
    const double lo = p.target > p.tolerance ? p.target - p.tolerance : 0, hi = m;
    in.target_pct = (lo + hi) / 2;
    me_input planned;
    me_result out;
    const me_status st = me_minimum(&in, (hi - lo) / 2, &planned, &out);
    v.result = out;
    v.input = st == ME_OK || st == ME_ALREADY ? planned : in;
    if (st != ME_OK && st != ME_ALREADY) v.input.target_pct = p.target;
    v.phase = st == ME_OK ? ME_READY : st == ME_UNREACHABLE ? ME_IMPOSSIBLE : st == ME_NO_ROOM ? ME_FULL :
              st == ME_ALREADY ? ME_ALREADY_IN_BAND : st == ME_NEED_AMOUNT ? ME_CHOOSE_AMOUNT : ME_BAD_INPUT;
    return v;
  }
  // Nothing in reach is at or below Max blend.
  bool above_max(const me_view& v) const {
    return x_.max_blend < 100 && v.phase == ME_IMPOSSIBLE && !too_small(v) && v.result.min_pct > x_.max_blend + 1e-9;
  }
  // A held plan is paused while the car reports more fuel than Tank size:
  // its amounts can't be trusted, so they are hidden and Fill done waits.
  bool paused() const { return held_ && live_view().phase == ME_TANK_CAPACITY_CONFLICT; }
  // After Fill done with the car's level: no new plan until it reports a new level.
  bool awaiting_level() const { return (after_fill_ || e_wait_ || level_unsure_) && !held_; }
  // Until the fill is known, the last plan stays on screen. Start fill holds
  // it again (a Start and Done pressed by mistake, or a fill that never
  // started) only while the car still reports the level it was planned on,
  // within Tank size, and the plan is within Max blend.
  bool last_shown() const {
    return last_ok_ && after_fill_ && !held_ && !model_.prefs().level_manual && actionable(last_view_);
  }
  // Nor once the car has reported more fuel since the plan was held: a dip
  // or a gap after that is no proof that none went in.
  bool resumable() const {
    if (!last_shown() || rose() || blend_moved_from(last_view_.ethanol)) return false;
    const me_view r = me_get_readings(&model_.state, now_);
    return level_usable(r) && level_read_now() && !far(r.remaining, fill_ref_, kLevelMoved);
  }
  // The level the planner has is backed by a read that worked just now: not
  // one kept through a failed read, and not with an old message being
  // screened against it. Only such a level can show what a fill did.
  bool level_read_now() const { return !missing_since_ && !replay_since_; }
  // The car reported a level at least kLevelMoved above the one the plan was
  // held on, at any time since (while held, or after Fill done).
  bool rose() const { return rose_; }
  // Auto: the engine has held a blend at least 1 point from e for
  // kBlendSettleMs. One odd answer never does.
  bool blend_moved_from(double e) const {
    if (model_.prefs().ethanol_manual) return false;
    return e_run_.fresh(now_) && e_run_.span() >= kBlendSettleMs && far(e_run_.lo, e, 1) && far(e_run_.hi, e, 1);
  }
  // The car's level is in the planner, settled for this frame, and fits the tank.
  bool level_usable(const me_view& r) const {
    return r.has_level && !r.capacity_conflict && !level_arriving() && !model_.prefs().level_manual;
  }
  static bool within_max(unsigned max, const me_view& v) { return max >= 100 || v.input.target_pct <= max + 1e-9; }
  bool within_max(const me_view& v) const { return within_max(x_.max_blend, v); }
  // A saved held or last plan made before Max blend capped plans (0.4.0-beta.2
  // and earlier) is never made actionable: it is released, and a Fill done it
  // set aside keeps waiting for the fill to be known.
  // A plan whose pump blends are unknown (saved before MEW8) can't be
  // checked the same way, so it isn't actionable either.
  static bool pumps_known(const me_view& v) { return v.input.gas_pct >= 0 && v.input.flex_pct > v.input.gas_pct; }
  bool actionable(const me_view& v) const { return pumps_known(v) && within_max(v) && measurable_saved(v); }
  const char* drop_reason_ = kOverMaxDropped;
  const char* why_not_actionable(const me_view& v) const {
    if (!pumps_known(v)) return "Saved plan's pump blends are unknown: released.";
    if (!within_max(v)) return kOverMaxDropped;
    return "Saved plan can't be pumped as shown: released.";
  }
  void drop_plans_over_max() {
    bool dropped = false;
    if (held_ && !actionable(held_view_)) drop_reason_ = why_not_actionable(held_view_);
    else if (last_ok_ && !actionable(last_view_)) drop_reason_ = why_not_actionable(last_view_);
    if (held_ && !actionable(held_view_)) {
      held_ = false; dropped = true;
      if (rose_ && !held_after_) {
        // Its recipe can't be trusted, but the fuel reported while it was
        // held stays: as after a Cancel with fuel in, the amount and the
        // blend wait to be known.
        e_ref_ = held_view_.ethanol; fill_blend_ = held_view_.ethanol; fill_ref_ = held_view_.remaining;
        e_wait_ = true; mismatch_ = true; cancelled_ = true; level_unsure_ = true;
        anchor_engine();
      }
      if (held_after_) {
        held_after_ = false;
        after_fill_ = true; e_wait_ = held_e_wait_; mismatch_ = held_mismatch_;
      }
    }
    if (last_ok_ && !actionable(last_view_)) { last_ok_ = false; dropped = true; }
    if (dropped) dash_notice_ = notice_ = drop_reason_;
  }
  // The dashboard's fueling button: what its press does, and so its label.
  enum class FuelPress { Hold, Done, NoFuel, SplitYes };
  FuelPress fuel_press() const {
    if (held_) return FuelPress::Done;
    if (asking_split() && split_known()) return FuelPress::SplitYes;
    if (can_say_no_fuel() && !resumable()) return FuelPress::NoFuel;
    return FuelPress::Hold;
  }
  // What the wait after Fill done needs next, for the ADD FUEL panel and footer.
  void awaiting_reason(const char** what, const char** detail, const char** footer) const {
    const me_prefs& p = model_.prefs();
    if (after_fill_) {
      *what = p.level_manual ? "Enter fuel in tank" : "Waiting for fuel";
      *detail = p.level_manual ? "After the fill: Tank page" : "Or press No fuel";
      *footer = p.level_manual ? kEnterLevel : kAwaitingLevel;
    } else if (level_unsure_) {
      *what = "Waiting for fuel"; *detail = "Or press No fuel"; *footer = kAwaitingLevel;
    } else if (asking_split()) {
      *what = "Pumped as shown?"; *detail = split_text(); *footer = kAskSplit;
    } else {
      *what = p.ethanol_manual ? "Enter ethanol" : "Waiting for ethanol";
      *detail = p.ethanol_manual ? "After the fill: Tank page" : "New blend after a drive";
      *footer = mismatch_ ? (cancelled_ ? kCancelledFuel : kMismatch) : p.ethanol_manual ? kEnterEthanol : kAwaitingBlend;
    }
  }
  bool is_awaiting_text(const char* t) const {
    return t == kAwaitingLevel || t == kEnterLevel || t == kEnterEthanol || t == kAwaitingBlend || t == kAskSplit ||
           t == kMismatch || t == kCancelledFuel || t == kFillPending;
  }
  // A car value that arrived but isn't in the planner yet (same millisecond).
  const char* awaiting_text() const {
    const char *what, *detail, *footer;
    awaiting_reason(&what, &detail, &footer);
    return footer;
  }
  bool level_arriving() const { return car_pending_ && !model_.prefs().level_manual; }
  // What a held plan depends on: changing any of them waits for the hold to
  // end, so Fill done never overwrites a correction made while fueling.
  static bool changes_plan(unsigned id) {
    return id == Target || id == FillMode || id == FillAmount || id == Tolerance || id == Closest ||
           id == Capacity || id == Gas || id == Flex || id == EthanolValue || id == EthanolSource ||
           id == Remaining || id == LevelSource || id == MaxBlend || id == Station || id == UseSuggest;
  }

  void refresh() {
    const uint64_t t = clock_();
    if (t > now_) now_ = t;
    const uint32_t before = fill_memo().flags;
    poll_car();
    poll_engine();
    settle();
    track_level();
    track_engine();
    if (!e_wait_) e_wait_at_ = 0;
    else if (!e_wait_at_) e_wait_at_ = now_ ? now_ : 1;
    if (after_fill_ || e_wait_ || level_unsure_ || (held_ && held_after_)) settle_fill();
    if (fill_memo().flags != before && store_) persist();  // a restart keeps where the fill is
    check_tick();
  }

  // The fueling state as saved, and restored at launch: the held plan or
  // the last plan, and the waits after a fill.
  Workspace::FillMemo fill_memo() const {
    Workspace::FillMemo m;
    typedef Workspace::FillMemo F;
    // A last plan held again keeps the Fill done it set aside.
    const bool aside = held_ && held_after_;
    const bool af = after_fill_ || aside, ew = aside ? held_e_wait_ : e_wait_, mm = aside ? held_mismatch_ : mismatch_;
    m.flags = (af ? F::AfterFill : 0) | (ew ? F::EthanolWait : 0) | (mm ? F::Mismatch : 0) |
              ((aside ? !held_moved_ : last_ok_) ? F::LastPlan : 0) | (held_ ? F::Held : 0) | (e_entered_ && af ? F::EthanolEntered : 0) |
              (cancelled_ && mm && !aside ? F::Cancelled : 0) | ((held_ || af || level_unsure_) && rose() ? F::Rose : 0) |
              (level_unsure_ ? F::LevelUnsure : 0) | (auto_pending_ ? F::AutoPending : 0) |
              (ask_split_ ? F::AskSplit : 0);
    if (model_.state.manual_remaining_set) { m.flags |= F::ManualLevel; m.manual_level = model_.state.manual_remaining; }
    if (af || ew || level_unsure_ || auto_pending_ || ask_split_) {
      m.fill_ref = fill_ref_; m.fill_added = fill_added_; m.fill_blend = fill_blend_; m.e_ref = e_ref_;
    }
    if (held_ || last_ok_) {
      const me_view& v = held_ ? held_view_ : last_view_;
      m.plan_remaining = v.remaining; m.plan_final = v.input.final_volume; m.plan_target = v.input.target_pct;
      m.plan_ethanol = v.ethanol; m.plan_flex = v.result.flex; m.plan_gas = v.result.gas;
      if (pumps_known(v)) { m.plan_gas_pct = v.input.gas_pct; m.plan_flex_pct = v.input.flex_pct; }
    }
    return m;
  }
  // A plan as the settings file keeps it (thousandths, pump blends in
  // tenths): a held or last plan is kept this way from the start, so a
  // restart never changes its amounts on screen or whether it can be used.
  static double milli_of(double x) { return x >= 0 && x <= 1000. ? uint32_t(x * 1000. + .5) / 1000. : 0; }
  static me_view as_saved(const me_view& v) {
    me_view s = {};
    s.phase = ME_READY; s.has_ethanol = 1; s.has_level = 1;
    s.remaining = milli_of(v.remaining); s.ethanol = milli_of(v.ethanol);
    s.input.final_volume = milli_of(v.input.final_volume); s.input.target_pct = milli_of(v.input.target_pct);
    s.result.flex = milli_of(v.result.flex); s.result.gas = milli_of(v.result.gas);
    if (pumps_known(v)) {
      s.input.gas_pct = uint32_t(v.input.gas_pct * 10. + .5) / 10.;
      s.input.flex_pct = uint32_t(v.input.flex_pct * 10. + .5) / 10.;
    } else {
      s.input.gas_pct = -1; s.input.flex_pct = -1;
    }
    return s;
  }
  void restore_fill(const Workspace::FillMemo& m) {
    typedef Workspace::FillMemo F;
    if (m.flags & F::ManualLevel) me_manual(&model_.state, 0, m.manual_level);
    me_view v = {};
    v.phase = ME_READY; v.has_ethanol = 1; v.has_level = 1;
    v.remaining = m.plan_remaining; v.ethanol = m.plan_ethanol;
    v.input.final_volume = m.plan_final; v.input.target_pct = m.plan_target;
    v.result.flex = m.plan_flex; v.result.gas = m.plan_gas;
    v.input.gas_pct = m.plan_gas_pct; v.input.flex_pct = m.plan_flex_pct;  // -1: unknown (before MEW8)
    if (m.flags & F::Held) {
      held_ = true; held_view_ = v; held_at_ = now_;
      rose_ = (m.flags & F::Rose) != 0;
      if (m.flags & F::AfterFill) {
        // Held again after a Fill done: that Fill done is still aside, with
        // an Ethanol in tank entered by hand after it.
        held_after_ = true; held_e_wait_ = (m.flags & F::EthanolWait) != 0; held_mismatch_ = (m.flags & F::Mismatch) != 0;
        // Saved without LastPlan (by 0.4.0-beta.6 and earlier, or after a
        // steady new blend): Cancel never brings that plan back.
        held_moved_ = (m.flags & F::LastPlan) == 0;
        fill_ref_ = m.fill_ref; fill_added_ = m.fill_added; fill_blend_ = m.fill_blend; e_ref_ = m.e_ref;
        e_entered_ = (m.flags & F::EthanolEntered) != 0;
        last_view_ = v;
      }
      // What an earlier fill left unresolved stays, whatever is held now.
      level_unsure_ = (m.flags & F::LevelUnsure) != 0;
      auto_pending_ = (m.flags & F::AutoPending) != 0;
      if ((level_unsure_ || auto_pending_) && !(m.flags & F::AfterFill)) {
        fill_ref_ = m.fill_ref; fill_added_ = m.fill_added; fill_blend_ = m.fill_blend; e_ref_ = m.e_ref;
      }
      return;
    }
    after_fill_ = (m.flags & F::AfterFill) != 0;
    e_entered_ = after_fill_ && (m.flags & F::EthanolEntered) != 0;
    cancelled_ = (m.flags & F::Cancelled) != 0 && (m.flags & F::Mismatch) != 0;
    e_wait_ = (m.flags & F::EthanolWait) != 0;
    mismatch_ = (m.flags & F::Mismatch) != 0;
    fill_ref_ = m.fill_ref; fill_added_ = m.fill_added; fill_blend_ = m.fill_blend; e_ref_ = m.e_ref;
    rose_ = (after_fill_ || (m.flags & F::LevelUnsure)) && (m.flags & F::Rose) != 0;
    level_unsure_ = (m.flags & F::LevelUnsure) != 0;
    if (m.flags & F::AskSplit) ask_split();
    auto_pending_ = (m.flags & F::AutoPending) != 0;
    if ((m.flags & F::LastPlan) && after_fill_) { last_view_ = v; last_ok_ = true; }
  }

  void poll_car() {
    if (!feed_ || model_.prefs().level_manual || !feed_->granted()) return;
    char text[CarText];
    uint64_t sequence = 0;
    if (!feed_->read(text, sizeof text, &sequence)) {
      // No value at all (the car's fuel file is gone): after 2 s without one,
      // drop the old level instead of letting it count for up to 15 s. A
      // moment's gap while the file is rewritten doesn't count.
      replay_since_ = 0;  // an old message must stay in place without a break
      if (car_seen_ && !missing_since_) missing_since_ = now_ ? now_ : 1;
      if (car_seen_ && now_ - missing_since_ >= 2000) {
        missing_since_ = 0;
        car_seen_ = false; car_ok_ = false; car_pending_ = false; car_text_[0] = 0;
        me_idrive_fuel_event(&model_.state, now_, now_, ++fed_seq_, "");
        fed_at_ = 0;
      }
      return;
    }
    missing_since_ = 0;
    // (replay_since_ is cleared below by any read that isn't the replay:
    // the old message must stay in place kReplayMs without a break.)
    bool changed = !car_seen_ || sequence != car_seq_ || strcmp(text, car_text_) != 0;
    bool replay = false;
    // The messages seen before an outage still count: one of them coming
    // back after it is screened like any other replay.
    if (changed && seen_n_ && sequence < car_seq_) {
      // An older message seen again (a lower sequence, a text already seen
      // at it) is not a new feed session: it never hides a newer value
      // until it has stayed in place for kReplayMs. A lower sequence with
      // new content is Manager starting over, and counts at once.
      const uint32_t h = text_hash(text);
      if (was_seen(sequence, h)) {
        replay = true;
        if (!replay_since_ || replay_seq_ != sequence || replay_hash_ != h) {
          replay_since_ = now_ ? now_ : 1; replay_seq_ = sequence; replay_hash_ = h;
        }
        if (now_ - replay_since_ < kReplayMs) changed = false;
      }
    }
    // While the car's level says more fuel than the tank holds, a message
    // whose generation is ambiguous (a lower sequence not remembered, or one
    // no higher than any seen before Manager started over) must stay in
    // place kReplayMs before it can clear that: it may be an old one.
    if (changed && !replay && car_seen_ && (sequence < car_seq_ || sequence <= max_seq_) &&
        me_get_readings(&model_.state, now_).capacity_conflict) {
      const uint32_t h = text_hash(text);
      replay = true;
      if (!replay_since_ || replay_seq_ != sequence || replay_hash_ != h) {
        replay_since_ = now_ ? now_ : 1; replay_seq_ = sequence; replay_hash_ = h;
      }
      if (now_ - replay_since_ < kReplayMs) changed = false;
    }
    if (!replay) replay_since_ = 0;
    if (changed) {
      replay_since_ = 0;
      car_seen_ = true; car_seq_ = sequence;
      if (sequence > max_seq_) max_seq_ = sequence;
      snprintf(car_text_, sizeof car_text_, "%s", text);
      note_seen(sequence, text_hash(text));
      double liters = 0;
      car_ok_ = me_parse_fuel_liters(text, &liters) && liters > 0 && liters <= 150;
      if (car_ok_) last_car_l_ = liters;
      car_pending_ = car_ok_;  // a new value is fed as soon as it can be
      // A new value the planner can't use replaces the old one: drop it now.
      if (!car_ok_) me_idrive_fuel_event(&model_.state, now_, now_, ++fed_seq_, car_text_);
    }
    // A good read of the level now (new or the same), not one being screened.
    if (car_ok_ && !replay) last_car_at_ = now_ ? now_ : 1;
    // The planner takes one value per millisecond: one that arrives in the
    // same millisecond as the last one fed waits for the next check, not for
    // the next resend.
    if (!car_ok_ || now_ <= fed_at_) return;
    if (car_pending_ || !model_.state.idrive.valid || now_ - fed_at_ >= repeat_ms()) {
      car_pending_ = false;
      me_idrive_fuel_event(&model_.state, now_, now_, ++fed_seq_, car_text_);
      fed_at_ = now_;
    }
  }

  static uint32_t text_hash(const char* t) {
    uint32_t h = 2166136261u;
    for (; *t; ++t) { h ^= static_cast<unsigned char>(*t); h *= 16777619u; }
    return h;
  }
  bool was_seen(uint64_t seq, uint32_t h) const {
    for (unsigned i = 0; i < seen_n_; ++i) if (seen_[i].seq == seq && seen_[i].hash == h) return true;
    return false;
  }
  void note_seen(uint64_t seq, uint32_t h) {
    if (was_seen(seq, h)) return;
    const unsigned n = sizeof seen_ / sizeof *seen_;
    if (seen_n_ < n) ++seen_n_;
    memmove(seen_ + 1, seen_, (seen_n_ - 1) * sizeof *seen_);
    seen_[0].seq = seq; seen_[0].hash = h;
  }

  void keep_fallback(double pct) {
    has_fallback_ = true; fallback_ = pct;
    model_.set_fallback_ethanol(manual_stale_ ? -1 : pct);  // a stale value isn't kept as a reading
  }

  // Auto ethanol: hand the engine's latest reading to the planner once per
  // refresh (main.cpp refreshes every second), with the time it was read, so
  // the planner drops it 6.5 s after the last answer.
  void poll_engine() {
    if (!engine_ || model_.prefs().ethanol_manual) return;
    engine_seen_ = engine_->latest();
    // The engine thread may have stored this answer after refresh() read the
    // clock. The planner drops readings dated after the frame, so read the
    // clock again: the frame is never older than the answer it carries.
    const uint64_t t = clock_();
    if (t > now_) now_ = t;
    if (now_ <= engine_frame_) return;
    engine_frame_ = now_;
    // A failed attempt carries its own time (none before the first), never
    // the frame's, so it cannot block a later answer.
    const bool ok = engine_seen_.status == engine::Status::Ok;
    me_sample e = {ok ? double(engine_seen_.percent) : 0., engine_seen_.at, ok ? 1u : 0u};
    // A busy answer brings no reading: the last one is sent again with its
    // own time, so it stays until it expires on its own age (never
    // extended), and the dashboard doesn't blank meanwhile.
    if (engine_seen_.status == engine::Status::Busy && last_ok_e_.valid) e = last_ok_e_;
    if (ok) last_ok_e_ = e;
    const me_sample none = {0., now_, 0u};  // no OBD fuel level: the car's own is separate
    me_samples(&model_.state, now_, now_, e, none);
  }

  // An entered or received value is the one the plan uses.
  void settle() {
    me_state& s = model_.state;
    if (s.locked) return;
    const me_view r = me_get_readings(&s, now_);
    if (s.active_confirmed && (!r.has_ethanol || r.ethanol != s.confirmed_ethanol)) s.active_confirmed = 0;
    if (s.tank_confirmed && (!r.has_level || r.from_idrive != s.confirmed_idrive ||
                             r.remaining != s.confirmed_level)) s.tank_confirmed = 0;
    if (s.pump_confirmed && s.active_confirmed == r.has_ethanol && s.tank_confirmed == r.has_level) return;
    me_confirm(&s, r.has_ethanol, 1, r.has_level, now_);
  }

  // After fueling as planned the tank holds the planned blend (and, with a
  // manual level, the planned volume), so the next plan starts from there.
  void filled() {
    const me_view v = plan_view();
    if (v.phase != ME_READY) { notice_ = "No plan to apply yet."; return; }
    // A second press straight after Start fill (two presses in one batch)
    // never finishes a fill whose held amounts haven't been shown.
    if (held_ && now_ - held_at_ < 1000) { notice_ = kHeldJustNow; return; }
    // A new car level not yet in the planner could be a conflict: wait for it.
    if (level_arriving()) { notice_ = kLevelArriving; return; }
    // The held amounts stay fixed while fueling, but a reading that
    // contradicts the tank (more fuel than Tank size) means the plan can't
    // be trusted: say so and keep the hold.
    if (paused() || (!held_ && live_view().phase == ME_TANK_CAPACITY_CONFLICT)) {
      notice_ = kTooMuchFuel;
      return;
    }
    const me_prefs& p = model_.prefs();
    // The plan this fill followed, from the inputs it was made with (at
    // Start fill when held). An earlier fill whose blend the engine hasn't
    // shown yet keeps its baseline: if no fuel went in, that wait goes on.
    keep_auto_baseline();
    fill_blend_ = v.input.target_pct;
    fill_ref_ = v.remaining;
    fill_added_ = v.input.final_volume - v.remaining;
    if (!keeps_baseline_) e_ref_ = v.ethanol;
    if (p.level_manual && me_manual(&model_.state, 0, v.input.final_volume) == 0) {
      notice_ = "Tank not updated.";
      return;
    }
    // A check of an earlier fill still underway waits aside (and is saved):
    // if no fuel goes in (Start and Done by mistake), it carries on. A Fill
    // done whose fill is still unresolved keeps the one already set aside.
    if (x_.check == 2) set_check_aside();
    else if (x_.check != 1) x_.prev_valid = false;
    held_after_ = false;  // a held-again plan finished: that is the fill now
    // What the blend check after the drive needs: the tank before the fill
    // and what the plan added from which pumps.
    x_.check = 1; x_.suggest_flex = -1; check_new_ = false; x_.check_station = x_.station;
    x_.check_level = v.remaining; x_.check_e0 = v.ethanol; x_.check_target = v.input.target_pct;
    x_.check_gas = v.input.flex_pct > 0 ? v.input.gas_pct : p.gas;
    x_.check_flex = v.input.flex_pct > 0 ? v.input.flex_pct : p.flex;
    x_.check_flex_l = v.result.flex; x_.check_gas_l = v.result.gas;
    held_ = false;
    mismatch_ = false; e_entered_ = false; cancelled_ = false;
    last_view_ = as_saved(v); last_ok_ = true;
    // Auto ethanol: the engine reports the old blend until the new fuel
    // reaches its sensor, so plan again only once its reading moves.
    e_wait_ = !p.ethanol_manual && far(fill_blend_, e_ref_, 1);
    if (p.level_manual || fill_added_ < kGaugeMinL) {
      // No measured level to check the fill against (or a fill smaller than
      // the car's gauge can show): Fill done is the driver's word, so take
      // the plan.
      fill_observed_ = -1;
      anchor_engine();  // Fill done is the fill's evidence here
      record_fill(true);
      notice_ = p.level_manual ? "Tank updated to the planned blend." :
                                 "Too small for the gauge: tank updated to the plan.";
      // Under 1 L the gauge can't check the split: Fill done is the driver
      // saying the amounts were pumped as shown, and the blend is an estimate.
      if (p.ethanol_manual && !p.level_manual) {
        snprintf(answer_text_, sizeof answer_text_, "Fill done = pumped as shown: estimated E%.0f.", fill_blend_);
        notice_ = answer_text_;
      }
    } else {
      // The car's level says how much went in; check it once the planner
      // has a level that moved from the one the fill was planned on.
      after_fill_ = true;
      settle_fill();
      notice_ = after_fill_ ? kFillPending : mismatch_ ? kMismatch : "Tank updated to the planned blend.";
    }
  }
  void ask_split() {
    ask_split_ = true;
    e_wait_ = true; mismatch_ = false;  // no new recipe until answered
  }
  bool split_known() const { return x_.check_flex_l >= 0 && x_.check_gas_l >= 0 && x_.check_flex_l + x_.check_gas_l > 0; }
  bool asking_split() const { return ask_split_ && model_.prefs().ethanol_manual; }
  // The amounts asked about, in the units shown now (the same fuel either way).
  const char* split_text() const {
    if (!split_known()) return "--";
    char f[24], g[24], total[24];
    me_format_fuel_volumes(x_.check_flex_l, x_.check_gas_l, model_.prefs().units, f, g, total, sizeof f);
    // Each amount named by its pump, the unit once: "Flex 7.32 + gas 3.25 gal".
    char* unit = strchr(g, ' ');
    char* fu = strchr(f, ' ');
    if (fu) *fu = 0;
    if (unit) *unit++ = 0;
    // In units other than the fill's, the rounded amounts may not make the
    // plan's blend: they are marked as approximate, not the agreed amounts.
    me_view c = {};
    c.remaining = x_.check_level; c.ethanol = x_.check_e0;
    c.input.flex_pct = x_.check_flex; c.input.gas_pct = x_.check_gas;
    c.result.flex = x_.check_flex_l; c.result.gas = x_.check_gas_l;
    const bool about = !measurable_saved(c);
    snprintf(split_text_, sizeof split_text_, "%sFlex %s + gas %s %s", about ? "About: " : "", f, g, unit ? unit : "");
    return split_text_;
  }
  // Yes: the planned blend is the tank's estimate. No / not sure: the fill is
  // logged, its blend unknown until entered.
  void answer_split(bool pumped) {
    if (!asking_split()) { notice_ = "Nothing is waiting for an answer."; return; }
    if (pumped && !split_known()) { notice_ = "The pump amounts are unknown: enter Ethanol in tank."; return; }
    if (pumped) {
      // The amounts asked about must still be the fill: a level arriving,
      // unread or higher than the one measured says otherwise (a lower one
      // is fuel used since, and changes nothing).
      const me_view r = me_get_readings(&model_.state, now_);
      if (!model_.prefs().level_manual) {
        if (level_arriving()) { notice_ = kLevelArriving; return; }
        if (r.capacity_conflict) { notice_ = kTooMuchFuel; return; }
        if (!r.has_level || !level_read_now()) { notice_ = "Waiting for the car's fuel level."; return; }
      }
      if (r.has_level && more_than_measured(r.remaining)) {
        if (model_.prefs().level_manual) { more_fuel(r.remaining); return; }
        notice_ = "The car reports more fuel: wait for it to settle.";
        return;
      }
    }
    ask_split_ = false;
    if (pumped) {
      me_manual(&model_.state, 1, fill_blend_);
      e_wait_ = false; mismatch_ = false; manual_stale_ = false;
      snprintf(answer_text_, sizeof answer_text_, "Estimated E%.0f in the tank, as pumped.", fill_blend_);
      notice_ = answer_text_;
    } else {
      e_wait_ = true; mismatch_ = true;
      notice_ = kEnterEthanol;
    }
  }
  static bool far(double a, double b, double by) { return a - b >= by || b - a >= by; }
  // The fill is known (or not): record its blend only when the amount the
  // car measured matches the plan.
  void record_fill(bool matches) {
    add_to_history(matches);
    // Manual's value is from before this fill, unless it was entered after
    // the Fill done (or is set to the plan's blend below).
    manual_stale_ = !(model_.prefs().ethanol_manual && e_entered_);
    // With Manual ethanol, the engine hasn't confirmed this blend: switching
    // to Auto waits for it to move off the old one.
    auto_pending_ = model_.prefs().ethanol_manual;
    // Manual's starting value stays the last one entered by hand: a fill
    // with Auto ethanol never replaces it, and neither does the plan's blend
    // replace one entered after the Fill done.
    if (matches) {
      // The car's gauge measured the total, not each pump: with Manual
      // ethanol the driver confirms the split before the blend carries on.
      if (model_.prefs().ethanol_manual && !e_entered_ && fill_observed_ >= 0 && !model_.prefs().level_manual)
        ask_split();
      else if (model_.prefs().ethanol_manual && !e_entered_) { me_manual(&model_.state, 1, fill_blend_); manual_stale_ = false; }
    } else {
      // An interrupted or different fill: the blend in the tank is unknown,
      // unless the driver entered it after the Fill done (Manual).
      const bool entered = model_.prefs().ethanol_manual && e_entered_;
      mismatch_ = !entered; cancelled_ = false;
      e_wait_ = !entered;
    }
  }
  // The car (or an entry) measured the level after the fill: a level that
  // didn't rise means no fuel went in, so the tank and its blend are as
  // before and nothing waits; otherwise check the amount against the plan.
  // (The car's level only counts here once it rose and settled; a level
  // entered by hand counts as entered, a lower or unchanged one as no fuel.)
  // A measured fill whose blend isn't settled yet: the question about the
  // pumps, or the wait for (and check of) the engine's new blend.
  bool fill_open() const {
    return x_.observed[0] >= 0 && !after_fill_ && !held_ && !level_unsure_ &&
           (ask_split_ || e_wait_ || x_.check == 2);
  }
  bool more_than_measured(double level) const {
    return x_.observed[0] >= 0 && level - (fill_ref_ + x_.observed[0]) >= kLevelMoved;
  }
  // More fuel than was measured went in: the fill is the new total. If the
  // plan's split can't explain it, the blend is unknown (the question ends,
  // Auto waits for any steady blend) and nothing is checked or estimated
  // from the old amount.
  void more_fuel(double level) {
    const double observed = level - fill_ref_;
    x_.observed[0] = observed; fill_observed_ = observed;
    const bool was_asking = ask_split_;
    ask_split_ = false;
    if (!was_asking && amount_matches(level)) return;  // still the plan's fill
    e_wait_ = true; mismatch_ = true; auto_pending_ = false;
    retire_check();
    me_prefs q = model_.prefs();
    if (q.history_count && q.history[0].status == ME_FILL_MATCHED) {
      q.history[0].status = ME_FILL_UNVERIFIED; q.history[0].measured_mp = 0; model_.update_prefs(q);
    }
    anchor_engine();
    notice_ = dash_notice_ = model_.prefs().ethanol_manual ? "More fuel than the plan: enter Ethanol in tank."
                                                           : "More fuel than the plan: waiting for ethanol.";
  }
  void measured_fill(double level) {
    after_fill_ = false; last_ok_ = false;
    if (level - fill_ref_ < kLevelMoved) { e_wait_ = false; mismatch_ = false; resume_prev_check(); owed_blend_wait(); return; }
    anchor_engine();  // the fill is measured now: only later engine answers are its blend
    fill_observed_ = level - fill_ref_;
    record_fill(amount_matches(level));
  }
  // The driver says no fuel went in after Fill done (the car still reports
  // the level the fill was planned on): end the waits and plan from the tank
  // as it is. An unchanged reading alone never proves that.
  // A level that dropped (driven since) also means none went in; one that
  // rose, or one that is missing, arriving or above Tank size, says nothing.
  void no_fuel() {
    if (!(after_fill_ || level_unsure_) || held_) { notice_ = "Nothing is waiting for a fill."; return; }
    const me_view r = me_get_readings(&model_.state, now_);
    if (level_arriving()) { notice_ = kLevelArriving; return; }
    if (r.capacity_conflict) { notice_ = kTooMuchFuel; return; }
    if (!r.has_level || !level_read_now()) { notice_ = "Waiting for the car's fuel level."; return; }
    if (r.remaining - fill_ref_ >= kLevelMoved) {
      notice_ = "The car reports more fuel: wait for it to settle.";
      return;
    }
    // The car reported more fuel since Start fill: the level back where it
    // was says nothing on its own, so the driver presses again to confirm.
    if (rose_ && !(nofuel_armed_ && nofuel_shown_ && now_ - nofuel_armed_ <= kConfirmMs)) {
      nofuel_armed_ = now_ ? now_ : 1; nofuel_shown_ = false;
      notice_ = "Fuel was reported. Press again if none went in.";
      return;
    }
    nofuel_armed_ = 0; nofuel_shown_ = false;
    after_fill_ = false; e_wait_ = false; mismatch_ = false; last_ok_ = false; level_unsure_ = false; rose_ = false;
    resume_prev_check();
    owed_blend_wait();
    notice_ = "No fuel added: planning from the tank as it is.";
  }
  bool can_say_no_fuel() const { return (after_fill_ || level_unsure_) && !held_ && !model_.prefs().level_manual; }
  // An input of the plan changed (after it was accepted): the last plan no
  // longer applies. A wait after Fill done stays until the car's level
  // settles at a new value or the driver presses No fuel added.
  void plan_changed(unsigned) { last_ok_ = false; }
  // The measured amount is close to the plan, and some split of that amount
  // between the two pumps can make the planned blend. A gauge reading near
  // the plan's total alone never proves the blend.
  bool amount_matches(double level) const {
    const double added = level - fill_ref_;
    const double slack = fill_added_ * 0.1 > 2 ? fill_added_ * 0.1 : 2;  // L
    if (added < fill_added_ - slack || added > fill_added_ + slack) return false;
    double lo, hi;
    return fill_blends(x_, added, &lo, &hi) && fill_blend_ >= lo - 0.5 && fill_blend_ <= hi + 0.5;
  }
  // The blends the tank can hold after the checked fill (x's pumps and the
  // level before it), for any split between the pumps that fits what was
  // measured going in (observed liters, or the plan's total when nothing
  // was measured) to within kGaugeL. False when no split fits.
  static bool fill_blends(const Workspace::Extras& x, double observed, double* lo, double* hi) {
    const double F = x.check_flex_l, G = x.check_gas_l, planned = F + G;
    const double got = observed >= 0 ? observed : planned;
    const double d = fabs(planned - got) + kGaugeL;  // how far each pump's amount may be off
    const double t0 = got - kGaugeL > 0 ? got - kGaugeL : 0, t1 = got + kGaugeL;
    const double f0 = F - d > 0 ? F - d : 0, f1 = F + d;
    // Exact: for a total t the blend is linear in the flex amount f, so it
    // is extreme at f's bounds; along t, those bounds are linear between the
    // points where the binding limit changes, and a ratio of linear terms is
    // monotone between them. So the extremes are at the ends of t's range
    // and at those points.
    bool any = false;
    *lo = 100; *hi = 0;
    const double ts[5] = {t0, t1, f0 + G + d, f1, f1 + G - d};
    for (double t : ts) {
      if (t < t0 - 1e-12 || t > t1 + 1e-12) continue;
      const double vol = x.check_level + t;
      if (!(vol > 0)) continue;
      double flo = t - (G + d), fhi = t - (G - d);  // gas within G +- d
      if (flo < f0) flo = f0;
      if (fhi > f1) fhi = f1;
      if (fhi > t) fhi = t;                         // gas never below 0
      if (flo < 0) flo = 0;
      if (flo > fhi + 1e-12) continue;
      const double fs[2] = {flo, fhi};
      for (double f : fs) {
        const double g = t - f > 0 ? t - f : 0;
        const double b = (x.check_level * x.check_e0 + f * x.check_flex + g * x.check_gas) / vol;
        if (b < *lo) *lo = b;
        if (b > *hi) *hi = b;
        any = true;
      }
    }
    return any;
  }
  // Ends the waits after Fill done once the planner's own inputs moved: a car
  // level away from the one the fill was planned on (a range-only update or
  // a value not yet in the planner doesn't count), and an engine blend away
  // from the pre-fill one. Entries by hand end them in set_number.
  // Only a rise counts: a level that dropped (or dipped) says nothing about
  // fuel going in, and the driver says No fuel when none did.
  void settle_fill() {
    const me_prefs& p = model_.prefs();
    const me_view r = me_get_readings(&model_.state, now_);
    // The level counts once it has settled: a first rising sample while the
    // tank is still filling (or the gauge still catching up) is not the fill,
    // and a gap in the car's data starts the wait again.
    if (after_fill_ && level_usable(r) && level_settled() && r.remaining - fill_ref_ >= kLevelMoved) {
      measured_fill(r.remaining);
    }
    if (level_unsure_ && level_usable(r) && level_settled() && r.remaining - fill_ref_ >= kLevelMoved) {
      level_unsure_ = false;  // the fuel that went in, measured: the blend counts from here
      retire_check();         // and an earlier fill's check set aside no longer applies
      anchor_engine();
    }
    // More fuel settled in after the fill was measured (Auto or Manual):
    // the fill is the new total, checked again against the plan.
    if (fill_open() && level_usable(r) && level_settled() && more_than_measured(r.remaining)) more_fuel(r.remaining);
    // After Fill done, a steady blend that isn't the last plan's says the
    // tank changed: that plan is never held again, also after a failed read
    // or a restart (it's no longer saved).
    if (after_fill_ && last_ok_ && blend_moved_from(last_view_.ethanol)) last_ok_ = false;
    if (held_ && held_after_ && blend_moved_from(last_view_.ethanol)) held_moved_ = true;
    // The engine's blend counts once it is steady: fresh answers, none
    // failed, within 1 point. One odd sample is not the new fuel. It counts
    // after kBlendSettleMs when it has moved away from the pre-fill blend,
    // or sits within 1 point of the plan's after a fill that matched; any
    // steady blend counts once it has held kLongSettleMs since the wait
    // began (the same blend as before, or one the plan didn't expect), so
    // the wait always ends while the engine answers.
    if (e_wait_ && !after_fill_ && !level_unsure_ && !p.ethanol_manual) {
      const double half = (fill_blend_ - e_ref_) / 2;
      double by = half < 0 ? -half : half;
      if (mismatch_ || by < 1) by = 1;
      if (by > 5) by = 5;
      const bool moved = far(e_run_.lo, e_ref_, by) && far(e_run_.hi, e_ref_, by);
      const bool as_planned = !mismatch_ && fabs(e_run_.lo - fill_blend_) <= 1 && fabs(e_run_.hi - fill_blend_) <= 1;
      const uint64_t from = e_run_.at > e_wait_at_ ? e_run_.at : e_wait_at_;
      const bool long_steady = e_wait_at_ && e_run_.last >= from + kLongSettleMs;
      if (e_run_.fresh(now_) && e_run_.span() >= kBlendSettleMs && (moved || as_planned || long_steady)) {
        e_wait_ = false; mismatch_ = false; auto_pending_ = false; ask_split_ = false;
        c_run_ = e_run_;  // the same steady answers (all after the fill's evidence) start the blend check
      }
    }
  }
  // Each refresh: the engine's latest answer into the runs that use it.
  void track_engine() {
    const bool checking = x_.check == 2 && !e_wait_ && !after_fill_ && !held_;
    if (!engine_ || model_.prefs().ethanol_manual) { e_run_.reset(); c_run_.reset(); return; }
    if (!checking) c_run_.reset();
    const engine::Reading& s = engine_seen_;
    if (s.status != engine::Status::Ok || now_ > s.at + kSampleGapMs) {
      if (s.failures != e_run_.fails) e_run_.reset();
      if (s.failures != c_run_.fails) c_run_.reset();
      return;
    }
    if (e_anchor_ && s.at < e_anchor_) return;  // from before the fill's evidence
    e_run_.add(s);
    if (checking) c_run_.add(s);
  }
  // The fill's evidence arrived now (its level measured, or a Fill done
  // that needs no level): the blend after it is measured from here, and
  // the wait for it starts now, not when Fill done was pressed.
  void anchor_engine() {
    e_run_.reset(); c_run_.reset();
    e_anchor_ = now_ ? now_ : 1; e_wait_at_ = e_anchor_;
  }
  // A possible fill made an unfinished check of an earlier fill meaningless:
  // its fill stays in the history, unverified.
  void retire_check() {
    me_prefs p = model_.prefs();
    if ((x_.check == 1 || x_.check == 2) && p.history_count && p.history[0].status == ME_FILL_MATCHED) {
      p.history[0].status = ME_FILL_UNVERIFIED; p.history[0].measured_mp = 0;
      model_.update_prefs(p);
    }
    if (x_.check == 1 || x_.check == 2) x_.check = 0;
    x_.prev_valid = false; c_run_.reset();
  }
  // Each refresh: since when the car's level has been usable and unchanged.
  void track_level() {
    if (level_arriving()) return;  // the next refresh feeds it
    const me_view r = me_get_readings(&model_.state, now_);
    // A failed read (the file gone or unreadable, even within its grace
    // period) breaks the dwell: a level only settles on reads that worked.
    // An old message being screened disagrees with the level: neither counts
    // as settled until one of them wins.
    if (!level_usable(r) || missing_since_ || replay_since_) { level_since_ = 0; return; }
    // A long time without looking at the level (the app not running its
    // checks) is not time the level was seen to stay put: start again.
    const bool gap = level_seen_at_ && now_ - level_seen_at_ > kLevelGapMs;
    level_seen_at_ = now_ ? now_ : 1;
    if (gap) level_since_ = 0;
    if (held_ || after_fill_) {
      const double ref = held_ ? held_view_.remaining : fill_ref_;
      if (r.remaining - ref >= kLevelMoved) rose_ = true;
    }
    // Settled = stayed within kSettleBand: gauge noise of a few hundredths
    // doesn't restart it, a climb or a drop does.
    if (level_since_) {
      const double lo = r.remaining < level_lo_ ? r.remaining : level_lo_, hi = r.remaining > level_hi_ ? r.remaining : level_hi_;
      if (hi - lo <= kSettleBand) { level_lo_ = lo; level_hi_ = hi; level_l_ = r.remaining; return; }
    }
    level_since_ = now_ ? now_ : 1; level_l_ = level_lo_ = level_hi_ = r.remaining;
  }
  bool level_settled() const { return level_since_ && now_ - level_since_ >= kLevelSettleMs; }
  // The ethanol source changed: what a fill still waiting needs is the new
  // source's evidence. Auto waits for the engine to move off the pre-fill
  // blend; Manual for an entry if the fill didn't match. A check against the
  // engine's reading ends with Manual (nothing reads the engine then).
  void source_changed() {
    const bool manual = model_.prefs().ethanol_manual;
    e_run_.reset(); c_run_.reset();
    if (after_fill_) e_wait_ = mismatch_ || (!manual && far(fill_blend_, e_ref_, 1));
    else if (auto_pending_) {
      // A fill finished with Manual ethanol: Auto's readings from before it
      // aren't its blend. Back in Manual, an unanswered or declined question
      // about the pumps still stands: nothing from before the fill counts.
      e_wait_ = manual ? (ask_split_ || mismatch_) : true;
      if (!manual) anchor_engine();
    }
    if (manual && (x_.check == 2 || (x_.check == 1 && x_.prev_valid))) {
      me_prefs p = model_.prefs();
      if (p.history_count && p.history[0].status == ME_FILL_MATCHED) {
        p.history[0].status = ME_FILL_UNVERIFIED; p.history[0].measured_mp = 0;
        model_.update_prefs(p);
      }
      x_.prev_valid = false;
      if (x_.check == 2) x_.check = 0;
    }
  }

  // ---- Pages -------------------------------------------------------------
  void plan_page() {
    const me_prefs& p = model_.prefs();
    const me_view v = plan_view();
    line(plan_status(v));
    if (held_) {
      line("Fuel in tank still updates; the amounts do not.");
      row("Held target", None, me_format_blend(v.input.target_pct, 0, value_, sizeof value_), true);
      row("Done fueling: update tank", Filled);
      row("Cancel held plan", CancelFill);
      return;
    }
    if ((v.phase == ME_READY || v.phase == ME_IMPOSSIBLE || v.phase == ME_ALREADY_IN_BAND) && !too_small(v)) {
      snprintf(range_, sizeof range_, "Reachable with this fill: E%.1f to E%.1f", v.result.min_pct, v.result.max_pct);
      line(range_);
    }
    number_row("Target blend", Target, p.target);
    row("Fill", FillMode, mode_name());
    if (model_.mode() == Workspace::Mode::Partial) number_row("Fill amount", FillAmount, p.fill);
    number_row("Tolerance", Tolerance, p.tolerance);
    // Also when the recipe can't be pumped as shown: another blend may be.
    if ((v.phase == ME_IMPOSSIBLE || too_small(v)) && !awaiting_level() && !last_shown())
      row("Use closest reachable blend", Closest);
    if (v.phase == ME_READY && !awaiting_level()) {
      row("Start fueling: hold plan", StartFill);
      row("Done fueling: update tank", Filled);
    } else if (resumable()) {
      row("Start fueling: hold plan", StartFill);
    }
    if (can_say_no_fuel()) row("No fuel added: plan again", NoFuel);
    if (asking_split()) {
      if (split_known()) row("Yes, pumped as shown", SplitYes, split_text());
      row("No / not sure", SplitNo);
    }
  }

  void tank_page() {
    const me_prefs& p = model_.prefs();
    const me_view r = me_get_readings(&model_.state, now_);
    line(ethanol_help());
    line(level_help());
    if (p.ethanol_manual) {
      if (model_.state.manual_ethanol_set || adjust_ == EthanolValue)
        number_row("Ethanol in tank", EthanolValue, model_.state.manual_ethanol);
      else row("Ethanol in tank", EthanolValue, "Not entered");
    } else {
      row("Ethanol in tank", EthanolValue, r.has_ethanol ? percent(r.ethanol, ethanol_text_) : ethanol_short(), true);
    }
    if (engine_) row("Ethanol source", EthanolSource, p.ethanol_manual ? "Manual" : "Auto (from engine)");
    row("Fuel level", LevelSource, p.level_manual ? "Manual" : "Auto (from car)");
    if (p.level_manual) {
      if (model_.state.manual_remaining_set || adjust_ == Remaining) number_row("Fuel in tank", Remaining, model_.state.manual_remaining);
      else row("Fuel in tank", Remaining, "Not entered");
    } else {
      row("Fuel in tank", Remaining, r.has_level ? volume(r.remaining, value_) : level_short(), true);
    }
    number_row("Tank size", Capacity, p.capacity);
    row("Units", Units, model_.gallons() ? "US gallons" : "Liters");
    number_row("Max blend (tune)", MaxBlend, x_.max_blend);
  }

  void pump_page() {
    const me_prefs& p = model_.prefs();
    line("Enter the ethanol content posted on each pump.");
    const bool suggest = suggest_valid();
    if (suggest) line(suggest_help());
    snprintf(scratch_, sizeof scratch_, "Station %u of %u", x_.station + 1, unsigned(Workspace::Stations));
    row("Pump station", Station, scratch_);
    number_row("Gasoline pump", Gas, p.gas);
    number_row("Flex fuel pump", Flex, p.flex);
    if (suggest) {
      // An estimate, for the station that fill used, that holds only if
      // the pumps gave the planned amounts: the car's level measures the
      // total, not the split. Pressing it is the driver saying they did.
      if (x_.check_station == x_.station)
        snprintf(scratch_, sizeof scratch_, "Pumped as planned? Flex E%.0f", x_.suggest_flex);
      else
        snprintf(scratch_, sizeof scratch_, "As planned? Station %u flex E%.0f", x_.check_station + 1, x_.suggest_flex);
      row(scratch_, UseSuggest);  // rows copy their text
    }
  }

  void display_page() {
    line("Press a color to use it.");
    line(save_line());
    for (unsigned i = 0; i < theme::Count; ++i) {
      const theme::Accent& a = theme::choice(i);
      row(a.label, Accent + i, a.rgb == model_.accent_rgb() ? "Selected" :
                               a.rgb == theme::DefaultAccent ? "Default" : "");
    }
    row("Restore BMW Orange", RestoreAccent);
    static const char* const names[Workspace::Buttons] = {"Target button 1", "Target button 2",
                                                          "Target button 3", "Target button 4"};
    for (unsigned i = 0; i < Workspace::Buttons; ++i) number_row(names[i], Button + i, x_.buttons[i]);
  }

  // Fills, newest first, with the engine's reading once a drive checked them.
  void history_page() {
    const me_prefs& p = model_.prefs();
    if (!p.history_count) { line("No fills yet. Each Fill done is listed here."); return; }
    line("Newest first. After a drive the engine's reading is added.");
    const double unit = model_.gallons() ? Workspace::LitersPerUsGallon : 1;
    for (unsigned i = 0; i < p.history_count && i < ME_HISTORY_COUNT; ++i) {
      const me_fill_record& r = p.history[i];
      snprintf(hist_label_, sizeof hist_label_, "E%.0f plan:  %.1f flex + %.1f gas %s", r.predicted_mp / 1000.,
               r.flex_ml / 1000. / unit, r.gas_ml / 1000. / unit, model_.gallons() ? "gal" : "L");
      // The label is the plan; the value is what was measured, kept apart:
      // a fill not matched to its plan shows the total the car measured.
      const double got = x_.observed[i];
      if (r.status == ME_FILL_VERIFIED) snprintf(hist_value_, sizeof hist_value_, "Engine E%.0f", r.measured_mp / 1000.);
      else if (r.status == ME_FILL_MATCHED) snprintf(hist_value_, sizeof hist_value_, "Checking");
      else if (got >= 0)
        snprintf(hist_value_, sizeof hist_value_, "Added %.1f %s", got / unit, model_.gallons() ? "gal" : "L");
      else snprintf(hist_value_, sizeof hist_value_, "Not checked");
      row(hist_label_, None, hist_value_);
    }
  }

  // ---- Stations, fill history and the blend check ------------------------
  // The next pump station: its saved blends, or the defaults for a new one.
  void next_station() {
    me_prefs p = model_.prefs();
    const unsigned next = (x_.station + 1) % Workspace::Stations;
    // The station being left keeps the pumps it has now, even never edited.
    x_.station_gas[x_.station] = p.gas; x_.station_flex[x_.station] = p.flex;
    x_.station_mask |= 1u << x_.station;
    me_prefs d; me_defaults(&d);
    const bool saved = x_.station_mask & (1u << next);
    p.gas = saved ? x_.station_gas[next] : d.gas;
    p.flex = saved ? x_.station_flex[next] : d.flex;
    const bool pumps_change = !same_value(Gas, p.gas) || !same_value(Flex, p.flex);
    if (!model_.update_prefs(p)) { notice_ = "Station not changed."; return; }
    // Other pumps make another recipe: the last plan no longer applies.
    if (pumps_change) plan_changed(Station);
    x_.station = next;
    x_.station_gas[next] = model_.prefs().gas; x_.station_flex[next] = model_.prefs().flex;
    x_.station_mask |= 1u << next;
    snprintf(status_, sizeof status_, "Station %u: gasoline E%.0f, flex E%.0f.", next + 1, p.gas, p.flex);
    notice_ = status_;
  }
  // A fill whose amount is known (or not) goes into the history: matched with
  // Auto ethanol, it is checked against the engine's reading after a drive.
  void add_to_history(bool matches) {
    if (x_.check != 1) return;
    x_.prev_valid = false;  // a real fill: the earlier check is over
    me_prefs p = model_.prefs();
    unsigned n = p.history_count;
    if (n > ME_HISTORY_COUNT) n = ME_HISTORY_COUNT;
    if (n && p.history[0].status <= ME_FILL_MATCHED) { p.history[0].status = ME_FILL_UNVERIFIED; p.history[0].measured_mp = 0; }
    if (n >= ME_HISTORY_COUNT) n = ME_HISTORY_COUNT - 1;
    memmove(p.history + 1, p.history, n * sizeof *p.history);
    memmove(x_.observed + 1, x_.observed, (ME_HISTORY_COUNT - 1) * sizeof *x_.observed);
    x_.observed[0] = fill_observed_ >= 0 && fill_observed_ <= 200 ? fill_observed_ : -1;
    me_fill_record r = {};
    r.flex_ml = uint32_t(x_.check_flex_l * 1000. + .5);
    r.gas_ml = uint32_t(x_.check_gas_l * 1000. + .5);
    r.predicted_mp = uint32_t(x_.check_target * 1000. + .5);
    const bool check = matches && !p.ethanol_manual;
    r.status = check ? ME_FILL_MATCHED : ME_FILL_UNVERIFIED;
    p.history[0] = r; p.history_count = n + 1;
    x_.check = model_.update_prefs(p) && check ? 2 : 0;
    c_run_.reset();
  }
  // No fuel went in: an earlier fill's check that was underway carries on.
  void set_check_aside() {
    x_.prev_valid = true; x_.prev_station = x_.check_station; x_.prev_suggest = x_.suggest_flex;
    x_.prev_level = x_.check_level; x_.prev_e0 = x_.check_e0; x_.prev_gas = x_.check_gas; x_.prev_flex = x_.check_flex;
    x_.prev_flex_l = x_.check_flex_l; x_.prev_gas_l = x_.check_gas_l; x_.prev_target = x_.check_target;
  }
  // Fuel may have gone in (Cancel with the level in doubt): a check underway
  // waits aside, as for a Fill done, until the amount is known.
  void suspend_check() {
    if (x_.check == 2) { set_check_aside(); x_.check = 1; c_run_.reset(); }
  }
  // An earlier fill still owes the engine's new blend (Auto waiting, or a
  // Manual fill not yet seen by Auto): its pre-fill blend stays the baseline,
  // and Auto keeps owing it even if the next Done or Cancel was a mistake.
  // No fuel after all: an earlier fill's blend that Auto still owes is
  // waited for again (from the baseline kept for it).
  void owed_blend_wait() {
    if (auto_pending_ && !model_.prefs().ethanol_manual) { e_wait_ = true; anchor_engine(); }
  }
  void keep_auto_baseline() {
    keeps_baseline_ = !after_fill_ && (auto_pending_ || e_wait_);
    if (keeps_baseline_) auto_pending_ = true;
  }
  void resume_prev_check() {
    const me_prefs& p = model_.prefs();
    const bool waiting = x_.prev_valid && p.history_count && p.history[0].status == ME_FILL_MATCHED;
    x_.prev_valid = false;
    if (!waiting) { x_.check = 0; return; }
    x_.check = 2; x_.check_station = x_.prev_station; x_.suggest_flex = x_.prev_suggest;
    x_.check_level = x_.prev_level; x_.check_e0 = x_.prev_e0; x_.check_gas = x_.prev_gas; x_.check_flex = x_.prev_flex;
    x_.check_flex_l = x_.prev_flex_l; x_.check_gas_l = x_.prev_gas_l; x_.check_target = x_.prev_target;
    c_run_.reset();
  }
  // After the drive: once the engine's reading has moved to the new fuel
  // and held within 1 point for 2 minutes, it is the blend that went in.
  // Only a continuous run counts: fresh engine answers, each within 5 s of
  // the one before, all within 1 point, spanning 2 minutes.
  // A failed attempt in between (even one this screen never saw) starts the
  // run again.
  void check_tick() {
    if (x_.check != 2 || e_wait_ || after_fill_ || held_ || model_.prefs().ethanol_manual || !engine_) return;
    if (!c_run_.fresh(now_) || c_run_.span() < kSettleMs) return;
    const double e = c_run_.e;
    me_prefs p = model_.prefs();
    if (!p.history_count || p.history[0].status != ME_FILL_MATCHED) { x_.check = 0; return; }
    p.history[0].measured_mp = uint32_t(e * 1000. + .5);
    p.history[0].status = ME_FILL_VERIFIED;
    if (!model_.update_prefs(p)) return;
    x_.check = 0; c_run_.reset(); check_new_ = true;
    dash_notice_ = NULL;  // the new result replaces an older press's message
    // A check whose pump station is unknown (saved by 0.4.0-beta.2) keeps
    // the engine's reading but estimates no station's pump.
    x_.suggest_flex = x_.check_station < Workspace::Stations ? flex_suggestion(e) : -1;
    if (store_) persist();
  }
  // The flex pump's blend that explains the engine's reading, when the fill
  // was mostly flex fuel and it differs by 3 points or more; else -1.
  // An estimate that can't be a flex pump's blend (above E100, or not above
  // the gasoline pump) means the reading isn't explained by the flex pump
  // alone: no suggestion then.
  // Nor when the reading fits some other split of the amount the car
  // measured going in (one pump stopped early, say): the pumps may be right.
  double flex_suggestion(double measured) const {
    const Workspace::Extras& x = x_;
    const double total = x.check_level + x.check_gas_l + x.check_flex_l;
    if (x.check_flex_l < 4 || total <= 0 || fabs(measured - x.check_target) < 2) return -1;
    double lo, hi;
    if (!fill_blends(x, x.observed[0], &lo, &hi) || (measured >= lo - 1 && measured <= hi + 1)) return -1;
    const double raw = (measured * total - x.check_level * x.check_e0 - x.check_gas_l * x.check_gas) / x.check_flex_l;
    if (!(raw <= 100 && raw >= x.check_gas + 1)) return -1;
    const double e = floor(raw + .5);
    return fabs(e - x.check_flex) >= 3 ? e : -1;
  }
  // A suggestion belongs to the station whose pumps the checked fill used,
  // and only while that station still has those pump values.
  bool suggest_valid() const {
    if (x_.suggest_flex < 0) return false;
    const unsigned s = x_.check_station;
    if (s >= Workspace::Stations) return false;
    const me_prefs& p = model_.prefs();
    // The station in use has its pumps in the settings; another one in its slot.
    const bool here = s == x_.station;
    if (!here && !(x_.station_mask & (1u << s))) return false;
    const double gas = here ? p.gas : x_.station_gas[s], flex = here ? p.flex : x_.station_flex[s];
    return !far(flex, x_.check_flex, 1e-6) && !far(gas, x_.check_gas, 1e-6);
  }
  const char* check_line() {
    const me_prefs& p = model_.prefs();
    if (!p.history_count || p.history[0].status != ME_FILL_VERIFIED) return hint_line(live_view());
    const me_fill_record& r = p.history[0];
    if (suggest_valid())
      snprintf(check_text_, sizeof check_text_, "Engine E%.0f, planned E%.0f: see Pump fuel", r.measured_mp / 1000., r.predicted_mp / 1000.);
    else
      snprintf(check_text_, sizeof check_text_, "Blend check: planned E%.0f, engine E%.0f", r.predicted_mp / 1000., r.measured_mp / 1000.);
    return check_text_;
  }
  const char* suggest_help() {
    const me_prefs& p = model_.prefs();
    if (!p.history_count || p.history[0].status != ME_FILL_VERIFIED) return NULL;
    // The amounts exactly as the dashboard showed them (rounded together).
    char f[24], g[24], total[24];
    me_format_fuel_volumes(x_.check_flex_l, x_.check_gas_l, p.units, f, g, total, sizeof f);
    snprintf(range_, sizeof range_, "E%.0f, plan E%.0f, if %s flex + %s gas:",
             p.history[0].measured_mp / 1000., p.history[0].predicted_mp / 1000., f, g);
    return range_;
  }
  // While fueling with the car's level: how much has gone in so far.
  const char* fill_progress(const me_view& current) {
    if (model_.prefs().level_manual || !current.has_level) return "Plan held while fueling";
    const double added = current.remaining - held_view_.remaining;
    if (added < 0.1) return "Plan held while fueling";
    const double unit = model_.gallons() ? Workspace::LitersPerUsGallon : 1;
    snprintf(progress_, sizeof progress_, "Added %.1f of %.1f %s", added / unit,
             (held_view_.result.flex + held_view_.result.gas) / unit, model_.gallons() ? "gal" : "L");
    return progress_;
  }

  // ---- Wording -----------------------------------------------------------
  const char* mode_name() const {
    return model_.mode() == Workspace::Mode::Full ? "Full tank" :
           model_.mode() == Workspace::Mode::Partial ? "Partial fill" : "Minimum to reach target";
  }
  const char* level_name() const {
    switch (level()) {
      case Level::Manual: return "Manual fuel level";
      case Level::Ready: return "Fuel level from car";
      case Level::Waiting: return "Waiting for car fuel level";
      default: return "Car fuel level unavailable";
    }
  }
  // The settings footer: both sources while the ethanol comes from the
  // engine, else the fuel level's alone. At most 33 characters.
  const char* sources_name() const {
    switch (ethanol()) {
      case Ethanol::Manual: return level_name();
      case Ethanol::Ready: break;
      case Ethanol::Waiting: return "Waiting for engine ethanol";
      default: return "Engine ethanol unavailable";
    }
    switch (level()) {
      case Level::Ready: return "Engine ethanol, car fuel level";
      case Level::Manual: return "Engine ethanol, manual fuel level";
      default: return level_name();
    }
  }
  const char* level_brief() const {
    switch (level()) {
      case Level::Manual: return "Manual fuel level";
      case Level::Ready: return "Fuel level from car";
      case Level::Waiting: return "Waiting for car";
      default: return "No car fuel level";
    }
  }
  const char* level_short() const {
    switch (level()) {
      case Level::NoAccess: return "No car data";
      case Level::Unreadable: return "Unreadable";
      case Level::TooHigh: return "Above tank size";
      default: return "Waiting for car";
    }
  }
  const char* level_help() const {
    switch (level()) {
      case Level::Manual: return "Read the fuel gauge and enter Fuel in tank.";
      case Level::Ready: return "Fuel in tank updates from the car.";
      case Level::NoAccess: return "Car data is off for this app. Set Fuel level to Manual.";
      case Level::Unreadable: return "The car's fuel reading was not understood. Use Manual.";
      case Level::TooHigh: return "Car reports more fuel than Tank size. Check Tank size.";
      default: return "Waiting for the car's fuel level. Or use Manual.";
    }
  }
  const char* ethanol_short() const {
    switch (ethanol()) {
      case Ethanol::NoAccess: return "No engine data";
      case Ethanol::NotAllowed: return "Needs newer NBT Manager";
      case Ethanol::NoMhd: return "No MHD reading";
      case Ethanol::NoAnswer: return "No answer";
      case Ethanol::Unreadable: return "Unreadable";
      default: return "Waiting for engine";
    }
  }
  // NULL with Manual ethanol: the page then has only the fuel level's line.
  const char* ethanol_help() const {
    switch (ethanol()) {
      case Ethanol::Manual: return NULL;
      case Ethanol::Ready: return "Ethanol in tank updates from the engine (MHD).";
      case Ethanol::NoAccess: return "Engine data is off for this app. Or use Manual.";
      case Ethanol::NotAllowed: return "Reading MHD ethanol needs NBT Manager 0.45 or later.";
      case Ethanol::NoMhd: return "The engine has no MHD ethanol reading. Use Manual.";
      case Ethanol::NoAnswer: return "No engine answer (ignition off?). Or use Manual.";
      case Ethanol::Unreadable: return "Could not read the engine's ethanol. Use Manual.";
      default: return "Waiting for the engine's ethanol reading.";
    }
  }
  const char* plan_status(const me_view& v) {
    if (paused()) return "Plan paused: more fuel than Tank size. Check Tank page.";
    if (resumable()) return "Last plan kept: Start fueling holds it again.";
    if (awaiting_level() && v.phase != ME_TANK_CAPACITY_CONFLICT) return awaiting_text();
    if (held_) return "Fueling: plan held. Amounts stay as planned.";
    const me_view r = me_get_readings(&model_.state, now_);
    switch (v.phase) {
      case ME_READY: return "Plan ready. Amounts are on the dashboard.";
      case ME_ALREADY_IN_BAND: return "The tank is already within tolerance of the target.";
      case ME_IMPOSSIBLE:
        if (too_small(v))
          return model_.mode() == Workspace::Mode::Partial ? "Too small to pump reliably. Raise Fill amount or the target." :
                                                             "Too small to pump reliably. Choose another target.";
        if (above_max(v)) {
          snprintf(status_, sizeof status_, "Everything in reach is above Max blend E%u (Tank page).", x_.max_blend);
          return status_;
        }
        return "The target can't be reached with this fill.";
      case ME_FULL:
        return model_.mode() == Workspace::Mode::Partial ? "No room for this fill. Lower Fill amount." :
               model_.mode() == Workspace::Mode::Full ? "The tank is full: nothing to add." :
                                                        "Not enough room to reach the target.";
      case ME_CHOOSE_AMOUNT: return "Set a Fill amount.";
      case ME_SET_CAPACITY: return "Set Tank size on the Tank page.";
      case ME_TANK_CAPACITY_CONFLICT: return "Fuel in tank is more than Tank size. Check Tank page.";
      case ME_BAD_INPUT: return "Check the values on the Tank and Pump fuel pages.";
      default: break;
    }
    if (!r.has_ethanol) return model_.prefs().ethanol_manual ? "Enter Ethanol in tank on the Tank page." :
                                                               "Waiting for the engine's ethanol (Tank page).";
    if (!r.has_level) return model_.prefs().level_manual ? "Enter Fuel in tank on the Tank page." :
                                                           "Waiting for the car's fuel level (Tank page).";
    snprintf(status_, sizeof status_, "Waiting for fuel inputs.");
    return status_;
  }
  // Why the dashboard has nothing to add: a short headline for the ADD FUEL
  // panel and where to fix it.
  void no_plan_reason(const me_view& v, const me_view& r, const char** what, const char** detail) const {
    const Workspace::Mode mode = model_.mode();
    *detail = NULL;
    switch (v.phase) {
      case ME_FULL:
        if (mode == Workspace::Mode::Full) { *what = "Tank is full"; *detail = "Nothing to add"; }
        else if (mode == Workspace::Mode::Partial) { *what = "No room for this fill"; *detail = "Lower Fill amount"; }
        else { *what = "Not enough room"; *detail = "for this target"; }
        return;
      case ME_IMPOSSIBLE:
        if (too_small(v)) {
          *what = "Too small to pump";
          *detail = model_.mode() == Workspace::Mode::Partial ? "Raise the Fill amount" : "Choose another target";
          return;
        }
        if (above_max(v)) { *what = "Above Max blend"; *detail = "Nothing in reach is lower"; return; }
        *what = "Target out of reach"; *detail = "Closest blend: Plan page"; return;
      case ME_CHOOSE_AMOUNT: *what = "Set a Fill amount"; *detail = "On the Plan page"; return;
      case ME_SET_CAPACITY: *what = "Set Tank size"; *detail = "On the Tank page"; return;
      case ME_TANK_CAPACITY_CONFLICT: *what = "Check Tank size"; *detail = "Fuel in tank is more"; return;
      case ME_BAD_INPUT: *what = "Check the inputs"; *detail = "Tank and Pump pages"; return;
      default: break;
    }
    const bool manual_l = model_.prefs().level_manual;
    if (!r.has_ethanol) {
      switch (ethanol()) {
        case Ethanol::Manual: *what = "Enter ethanol"; *detail = "On the Tank page"; return;
        case Ethanol::NoAccess: *what = "Engine data off"; *detail = "Allow it in NBT Manager"; return;
        case Ethanol::NotAllowed: *what = "Engine data refused"; *detail = "Update NBT Manager"; return;
        case Ethanol::NoMhd: *what = "No MHD ethanol"; *detail = "Set Manual on Tank page"; return;
        case Ethanol::Unreadable: *what = "Ethanol unreadable"; *detail = "Set Manual on Tank page"; return;
        default: *what = "Waiting for ethanol"; *detail = "Turn the ignition on"; return;
      }
    } else if (!r.has_level) {
      *what = manual_l ? "Enter fuel in tank" : "Waiting for fuel";
      *detail = manual_l ? "On the Tank page" : "Level from the car";
    } else {
      *what = "Waiting for inputs";
    }
  }
  const char* hint_line(const me_view& v) const {
    if (held_) return "Plan held while fueling";
    if (v.phase != ME_READY) {
      const me_view r = me_get_readings(&model_.state, now_);
      if (!r.has_ethanol) {
        switch (ethanol()) {
          case Ethanol::Manual: return "Enter ethanol in tank (Tank page)";
          case Ethanol::NoAccess: return "Engine data not allowed in NBT Manager";
          case Ethanol::NotAllowed: return "Engine data needs NBT Manager 0.45 or later";
          case Ethanol::NoMhd: return "No MHD ethanol: use Manual (Tank page)";
          case Ethanol::Unreadable: return "Engine ethanol unreadable: use Manual";
          default: return "Waiting for engine ethanol";
        }
      }
      if (!r.has_level) return model_.prefs().level_manual ? "Enter fuel in tank (Tank page)" :
                                                             "Waiting for car fuel level";
    }
    // Where the readings come from, whether or not a plan is ready.
    const bool e = ethanol() == Ethanol::Ready, l = level() == Level::Ready;
    return e && l ? "Ethanol from engine, fuel level from car" : e ? "Ethanol from engine" :
           l ? "Fuel level from car" : "Manual fuel inputs";
  }

  // ---- Rows and values ---------------------------------------------------
  void line(const char* text) { if (text && lines_ < Lines) lines_text_[lines_++] = text; }
  void row(const char* label, unsigned id, const char* value = "", bool muted = false) {
    if (used_ < Rows && rows_.add(label, nbt::ui::kItemEntry, value, id != None && adjust_ == id ? nbt::ui::kItemPicked : 0)) {
      actions_[used_] = id; muted_[used_] = muted; ++used_;
    }
  }
  void number_row(const char* label, unsigned id, double value) {
    if (adjust_ == id) value = draft_;
    row(label, id, format(id, value, value_));
  }
  const char* format(unsigned id, double value, char (&out)[32]) const {
    switch (id) {
      case FillAmount: case Remaining: case Capacity: return volume(value, out);
      case Tolerance: snprintf(out, sizeof out, "+/- %u pts", unsigned(value + .5)); return out;
      case MaxBlend:
        if (unsigned(value + .5) >= 100) { strcpy(out, "No limit"); return out; }
        snprintf(out, sizeof out, "E%u", unsigned(value + .5)); return out;
      default: return blend(value, out);
    }
  }
  char* volume(double liters, char (&out)[32]) const {
    return me_format_volume(liters, model_.prefs().units, out, sizeof out);
  }
  static char* blend(double e, char (&out)[32]) { return me_format_blend(e, 0, out, sizeof out); }
  static char* percent(double e, char (&out)[32]) {
    const int shown = me_ethanol_percent(e);
    if (shown < 0) strcpy(out, "--"); else snprintf(out, sizeof out, "E%d", shown);
    return out;
  }
  static bool adjusted(const me_view& v, const me_prefs& p) {
    return (v.phase == ME_READY || v.phase == ME_ALREADY_IN_BAND) &&
        unsigned(v.input.target_pct * 1000. + .5) != unsigned(p.target * 1000. + .5);
  }
  size_t entry_focus() const {
    if (screen_ == Display) for (unsigned i = 0; i < theme::Count; ++i)
      if (theme::choice(i).rgb == model_.accent_rgb()) return i;
    return 0;
  }

  // ---- Editing -----------------------------------------------------------
  bool is_volume(unsigned id) const { return id == FillAmount || id == Remaining || id == Capacity; }
  void start_edit(unsigned id) {
    const me_prefs& p = model_.prefs();
    guess_ = false;
    const me_view r = me_get_readings(&model_.state, now_);
    switch (id) {
      case Target: draft_ = p.target; break;
      case FillAmount: draft_ = p.fill; break;
      case Tolerance: draft_ = p.tolerance; break;
      case Capacity: draft_ = p.capacity > 0 ? p.capacity : factory_liters(); break;
      case Gas: draft_ = p.gas; break;
      case Flex: draft_ = p.flex; break;
      case MaxBlend: draft_ = x_.max_blend; break;
      // Start from what is known: the last entry, else a sensible guess.
      case EthanolValue:
        if (model_.state.manual_ethanol_set) draft_ = model_.state.manual_ethanol;
        else if (has_fallback_) draft_ = fallback_;
        else draft_ = p.gas;  // the gasoline pump's blend: a real choice, press to take it
        break;
      case Remaining:
        if (model_.state.manual_remaining_set) draft_ = model_.state.manual_remaining;
        else if (r.has_level) draft_ = r.remaining;
        else if (last_car_l_ > 0) {
          // The car's level before Manual: a value while it's recent, else
          // only a starting point that needs a turn before it counts.
          draft_ = last_car_l_;
          guess_ = !(last_car_at_ && now_ - last_car_at_ <= kCarLevelFreshMs);
        }
        else { draft_ = p.capacity / 2; guess_ = true; }
        break;
      default:
        if (id >= Button && id < Button + Workspace::Buttons) { draft_ = x_.buttons[id - Button]; break; }
        return;
    }
    // The exact value until the knob turns: pressing without a turn keeps it.
    adjust_ = id; streak_ = 0; last_step_ = 0;
  }
  void step(int dir) {
    // Turning quickly speeds up: after a few fast clicks each click counts five.
    const uint64_t t = clock_();
    streak_ = last_step_ && t - last_step_ < 150 ? streak_ + 1 : 0;
    last_step_ = t;
    const int times = streak_ >= 4 ? 5 : 1;
    const me_prefs& p = model_.prefs();
    double lo = 0, hi = 100, unit = 1;
    if (is_volume(adjust_)) {
      unit = model_.gallons() ? 0.1 * Workspace::LitersPerUsGallon : 0.5;
      hi = adjust_ == Capacity ? 200 : p.capacity;
      lo = adjust_ == Capacity ? 1 * Workspace::LitersPerUsGallon : adjust_ == FillAmount ? unit : 0;
    } else if (adjust_ == Tolerance) {
      hi = 10;
    } else if (adjust_ == Target) {
      hi = x_.max_blend;
    } else if (adjust_ == MaxBlend) {
      lo = 1;
    }
    // Move to the next step in the units shown: from 60 L in gallons, one
    // click up is 15.9 gal, not 15.85 + 0.1.
    const double n = draft_ / unit;
    draft_ = (dir > 0 ? floor(n + 1e-6) + times : ceil(n - 1e-6) - times) * unit;
    if (draft_ < lo) draft_ = lo;
    if (draft_ > hi) draft_ = hi;
  }
  bool same_value(unsigned id, double value) const {
    const me_prefs& p = model_.prefs();
    double now;
    switch (id) {
      case Target: now = p.target; break;
      case FillAmount: if (p.minimum || !(p.fill > 0)) return false; now = p.fill; break;
      case Tolerance: return unsigned(value + .5) == p.tolerance;
      case Gas: now = p.gas; break;
      case Flex: now = p.flex; break;
      case Capacity: now = p.capacity; break;
      case MaxBlend: return unsigned(value + .5) == x_.max_blend;
      case EthanolValue:
        if (!model_.state.manual_ethanol_set) return false;
        now = model_.state.manual_ethanol; break;
      default: return false;
    }
    return !far(value, now, 1e-6);
  }
  bool set_number(unsigned id, double value) {
    // The last plan no longer applies once an input it was made with
    // changes. Entering the value it already has (the same target again,
    // or a press without turning) changes nothing, and neither does a value
    // that isn't accepted.
    const bool changes = changes_plan(id) && id != Remaining && !same_value(id, value);
    const bool ok = apply_number(id, value);
    if (ok && changes) plan_changed(id);
    return ok;
  }
  bool apply_number(unsigned id, double value) {
    me_prefs p = model_.prefs();
    switch (id) {
      case Remaining: {
        const bool ok = me_manual(&model_.state, 0, value) != 0;
        if (ok && after_fill_) measured_fill(value);  // a level entered after the fill measures it
        else if (ok && fill_open() && more_than_measured(value)) more_fuel(value);  // more than was measured
        if (ok && level_unsure_) { level_unsure_ = false; anchor_engine(); }  // the amount, entered; the blend still waits
        return ok;
      }
      case EthanolValue: {
        const bool ok = me_manual(&model_.state, 1, value) != 0;
        // An entry settles Manual; Auto still owes the engine's new blend.
        if (ok && (e_wait_ || after_fill_ || level_unsure_) && !stale_wait_) auto_pending_ = true;
        if (ok) { e_wait_ = false; mismatch_ = false; ask_split_ = false; manual_stale_ = false; stale_wait_ = false; }  // the blend, entered after the fill
        if (ok && after_fill_) e_entered_ = true;          // never replaced by the planned one
        return ok;
      }
      case FillAmount: return model_.set_partial_fill(value);
      case Target:
        if (value > x_.max_blend + 1e-9) return false;
        p.target = value; break;
      case Gas: case Flex: {
        const bool edited = !same_value(id, value);
        (id == Gas ? p.gas : p.flex) = value;
        if (!model_.update_prefs(p)) return false;
        // An estimate for these pumps ends with an actual edit of them, even
        // one later undone: it was about the values the fill used.
        if (edited && x_.check_station == x_.station) x_.suggest_flex = -1;
        // The blends belong to the pump station in use.
        x_.station_gas[x_.station] = model_.prefs().gas; x_.station_flex[x_.station] = model_.prefs().flex;
        x_.station_mask |= 1u << x_.station;
        return true;
      }
      case MaxBlend: {
        const unsigned m = unsigned(value + .5);
        if (m < 1 || m > 100) return false;
        if (p.target > m) p.target = m;  // the target never stays above it
        if (!model_.update_prefs(p)) return false;
        x_.max_blend = m;
        return true;
      }
      case Tolerance: p.tolerance = unsigned(value + .5); break;
      case Capacity: {
        if (!(value >= 1 && value <= 200)) return false;
        p.capacity = value;
        if (p.fill > p.capacity) p.fill = p.capacity;
        // A new tank size clears a hand-entered Fuel in tank; keep it if it still fits.
        const bool kept = model_.state.manual_remaining_set;
        const double remaining = model_.state.manual_remaining;
        if (!model_.update_prefs(p)) return false;
        if (kept && remaining <= model_.prefs().capacity) me_manual(&model_.state, 0, remaining);
        return true;
      }
      default:
        if (id >= Button && id < Button + Workspace::Buttons) {
          const unsigned e = unsigned(value + .5);
          if (e > 100) return false;
          x_.buttons[id - Button] = e;
          return true;
        }
        return false;
    }
    return model_.update_prefs(p);
  }

  // ---- Drawing -----------------------------------------------------------
  static const char* page_name(unsigned s) {
    static const char* const names[] = {"Plan", "Plan", "Tank", "Pump fuel", "Display", "History"};
    return names[s < 6 ? s : 0];
  }

  static int draw_settings(void* context, const nbt::ui::DrawContext& w) {
    using namespace nbt::ui;
    FuelMenu& m = *static_cast<FuelMenu*>(context);
    lv_display_t* disp = lv_obj_get_display(w.screen);
    if (!disp) return -1;
    const int width = lv_display_get_horizontal_resolution(disp), height = lv_display_get_vertical_resolution(disp);
    if (width <= 0 || height <= 0) return -1;
    const double sx = width / 1280.0, sy = height / 480.0, scale = sx < sy ? sx : sy;
    const int ox = (width - int(1280 * scale)) / 2, oy = (height - int(480 * scale)) / 2;
    const auto px = [&](double n) { return int(n * scale + 0.5); };
    const uint32_t bg = 0x0d1013, panel = 0x1a1f23, stroke = 0x3f484f, white = 0xeff3f7,
                   muted = 0xa6b0b9, cyan = 0x74cdef, field = 0x23292e, accent = m.model_.accent_rgb();
    bool ok = draw::box(w.screen, 0, 0, width, height, bg, LV_OPA_COVER, 0) != NULL;
    const auto box = [&](int x, int y, int bw, int bh, uint32_t color) {
      const int ww = px(x + bw) - px(x), hh = px(y + bh) - px(y);
      if (ww && hh) ok = draw::box(w.screen, ox + px(x), oy + px(y), ww, hh, color, LV_OPA_COVER, px(3)) && ok;
    };
    const auto text_px = [&](int x_px, int y, int width_px, const char* text, uint32_t color,
                             const lv_font_t* font, lv_text_align_t align) {
      if (!text || !text[0]) return;
      lv_obj_t* node = draw::label(w.screen, text, font, color, ox + x_px,
                                   oy + px(y) - lv_font_get_line_height(font) / 2, width_px);
      if (node) lv_obj_set_style_text_align(node, align, 0);
      else ok = false;
    };
    const auto text = [&](int x, int y, int tw, const char* s, uint32_t color, const lv_font_t* font,
                          lv_text_align_t align) { text_px(px(x), y, px(tw), s, color, font, align); };

    text(36, 30, 580, "MEthanol   |   FUEL SETTINGS", white, w.fonts.item, LV_TEXT_ALIGN_LEFT);
    box(36, 53, 1208, 2, stroke);
    box(36, 53, 128, 2, accent);
    box(36, 64, 300, 366, stroke); box(38, 66, 296, 362, panel);
    box(350, 64, 894, 366, stroke); box(352, 66, 890, 362, panel);
    // Five large page tabs on the left.
    for (unsigned i = Plan; i <= History; ++i) {
      const int y = 104 + 64 * int(i - Plan);
      const bool here = m.screen_ == static_cast<Screen>(i);
      if (here) {
        box(48, y - 25, 276, 50, m.categories_ ? cyan : accent);
        box(51, y - 22, 270, 44, field);
      }
      text(66, y, 250, page_name(i), here ? accent : white, w.fonts.item, LV_TEXT_ALIGN_LEFT);
    }
    text(378, 91, 840, page_name(m.screen_), white, w.fonts.item, LV_TEXT_ALIGN_LEFT);
    int y = 127;
    for (size_t i = 0; i < m.lines_; ++i) { text(378, y, 840, m.lines_text_[i], muted, w.fonts.line, LV_TEXT_ALIGN_LEFT); y += 30; }
    if (m.notice_) { text(378, y, 840, m.notice_, accent, w.fonts.line, LV_TEXT_ALIGN_LEFT); y += 30; }
    y += 8;
    const int row_height = 40;
    const size_t visible = y < 412 ? size_t((412 - y) / row_height) + 1 : 1;
    const size_t count = m.rows_.count();
    const size_t first = w.focus >= visible ? w.focus - visible + 1 : 0;
    if (count > visible) {
      const int track_y = y - 15, track_h = 415 - track_y;
      const int thumb_h = int(visible) * track_h / int(count);
      const int thumb_y = track_y + int(first) * (track_h - thumb_h) / int(count - visible);
      box(1228, track_y, 3, track_h, stroke);
      box(1228, thumb_y, 3, thumb_h, muted);
    }
    for (size_t i = first; i < count && i < first + visible; ++i) {
      Item item = {};
      m.rows_.get(i, item);
      const unsigned id = m.actions_[i];
      const bool active = !m.categories_ && i == w.focus;
      const bool editing = active && m.adjust_ != None && m.adjust_ == id;
      if (active) {
        box(368, y - 18, 852, 36, editing ? accent : cyan);
        box(371, y - 15, 846, 30, field);
      }
      const bool swatch = id >= Accent && id < RestoreAccent;
      if (swatch) box(384, y - 8, 18, 16, theme::choice(id - Accent).rgb);
      const int text_x = swatch ? 416 : 384;
      text_px(px(text_x), y, px(860 - text_x), item.text, m.muted_[i] ? muted : white, w.fonts.line, LV_TEXT_ALIGN_LEFT);
      const bool picked = swatch && theme::choice(id - Accent).rgb == accent;
      text_px(px(860), y, px(344), item.value, editing || picked ? accent : muted, w.fonts.line, LV_TEXT_ALIGN_RIGHT);
      y += row_height;
    }
    box(0, 433, 1280, 2, stroke);
    text(36, 457, 480, m.sources_name(), muted, w.fonts.line, LV_TEXT_ALIGN_LEFT);
    text(480, 457, 764, m.adjust_ != None ? "Turn to change  |  Press to save  |  BACK cancels" :
         m.categories_ ? "Turn to pick a page  |  Press to open  |  OPTION: dashboard" :
         m.screen_ == History ? "Turn to scroll  |  BACK: pages" :
                         "Turn to choose  |  Press to change  |  BACK: pages",
         muted, w.fonts.line, LV_TEXT_ALIGN_RIGHT);
    return ok ? 0 : -1;
  }
};

}  // namespace methanol
#endif
