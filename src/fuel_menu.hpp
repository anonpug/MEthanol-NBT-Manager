// SPDX-License-Identifier: MPL-2.0
#ifndef METHANOL_FUEL_MENU_HPP
#define METHANOL_FUEL_MENU_HPP
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "core/methanol_display.h"
#include "dashboard.hpp"
#include "engine_ethanol.hpp"
#include "fill_correction.hpp"
#include "workspace.hpp"
#include "nbt/ui/nav.hpp"
#include "phone_page.hpp"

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
  // None: nothing is saved yet (a first run). Damaged: a file is there but
  // can't be decoded; the store keeps it aside when it first saves over it.
  // Unreadable: the file could not be read this time (an I/O or folder
  // error); it is left alone for the rest of the launch. Every one but Ok
  // holds plans until Tank size and Max blend are confirmed (review gate 2, F9).
  enum class Loaded { Ok, None, Damaged, Unreadable };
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
    // Ethanol from the engine (MHD's, else its own) unless Manual is picked; Manual only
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
    // Nothing usable saved: Tank size and Max blend are only the defaults.
    // No plan until both are confirmed, and nothing is written until then,
    // so a restart before that still asks, and a damaged file stays as it is.
    if (loaded != SettingsStore::Loaded::Ok) {
      setup_ = loaded == SettingsStore::Loaded::None ? Setup::Fresh : Setup::Damaged;
      cap_confirmed_ = max_confirmed_ = false;
      notice_ = confirm_text();
    } else {
      // A record can hold defaults nobody confirmed: before MEWE it never said
      // so. A value other than the default was entered by the driver; one
      // still at the default is asked for once (review B2-05). Everything else
      // in the record is kept, and is saved meanwhile.
      const Workspace::FillMemo& m = fresh.fill_memo();
      const double c = fresh.prefs().capacity;
      cap_confirmed_ = m.v14 ? m.tank_confirmed : c > 0 && far(c, factory_liters(), 1e-6);
      max_confirmed_ = m.v14 ? m.max_confirmed : fresh.extras().max_blend != Workspace::Extras().max_blend;
      if (!cap_confirmed_ || !max_confirmed_) { setup_ = Setup::Migrated; notice_ = confirm_text(); }
    }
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
        typedef Workspace::FillMemo F;
        // A hand-entered blend from before a fill is only the editor's start.
        manual_stale_ = (fresh.fill_memo().flags2 & F::ManualStale) != 0;
        // A record from before MEW9 has no such flag. One saved while Auto was
        // in use kept Manual's value through any fills since (0.4.0-beta.7
        // and earlier did), so that value is only where the editor starts.
        // MEW9 written by 0.4.0-beta.8 can carry such a value on from an older
        // file too: only a record this build wrote (MEWA) is trusted here.
        // With Manual picked too: such a value can't be told from one the
        // driver confirmed (a switch back to Manual entered nothing), so it is
        // used once entered again.
        // 0.4.0-beta.10's MEWA and beta.11/12's MEWB too: they may have kept
        // such a value from an older record.
        // 0.4.0-beta.13's MEWC too: it saved no level to compare a refill with.
        if (!fresh.fill_memo().v13 && fresh.ethanol_choice_saved()) manual_stale_ = true;
        if (fresh.saved_ethanol(&ethanol)) {
          if (model_.prefs().ethanol_manual && !manual_stale_) me_manual(&model_.state, 1, ethanol);
          else keep_fallback(ethanol);
        }
        x_ = fresh.extras();
        if (!fresh.fill_memo().v14) assume_origins(fresh.fill_memo());
        restore_fill(fresh.fill_memo());
        // A record of this build saved while Manual ethanol was being checked
        // against the car's level but with no level at all to compare a
        // refill with: one while the app was closed can't be ruled out.
        if (fresh.fill_memo().v13 && fresh.fill_memo().low < 0 && model_.prefs().ethanol_manual &&
            !model_.prefs().level_manual && model_.state.manual_ethanol_set && !unlogged_blocked())
          make_manual_stale();
        // Auto picked: the kept Manual value's tank is saved only while no
        // fill is waiting or being checked; otherwise after a restart it is
        // only where the editor starts.
        // (Records from before MEWD keep their older rules above.)
        if (!model_.prefs().ethanol_manual && has_fallback_ && fresh.fill_memo().v13 &&
            (fresh.fill_memo().low < 0 || x_.check == 1 || x_.check == 2 ||
             (fresh.fill_memo().flags & Workspace::FillMemo::AfterFill)))
          manual_stale_ = true;
        // Manual level picked while a check waits: it waits for an entry
        // again (that it had none isn't saved).
        if (model_.prefs().level_manual && (x_.check == 1 || x_.check == 2) && !after_fill_) level_unproven_ = true;
        if (legacy_pending_) e_alt_ = e_ref_;  // older blends unknown (see restore_fill)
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
        // A check saved without the fill's own reference (before MEW9): the
        // checked fill's level and blend before it are the same thing.
        if (x_.check == 2 && !(fill_ref_ > 0)) {
          fill_ref_ = x_.check_level; fill_added_ = x_.check_flex_l + x_.check_gas_l;
          fill_blend_ = x_.check_target; e_ref_ = x_.check_e0; e_ref_from_ = x_.check_from;
        }
      }
    }
    // What the store holds, or defaults, including the restored fueling
    // state: a wait that later ends on its own is then seen as a change.
    pumps_ok_ = 0;
    if (loaded == SettingsStore::Loaded::Ok) load_pumps_ok(fresh.fill_memo().pumps_confirmed);
    if (!setup_pending() && pumps_pending()) notice_ = pump_text();
    model_.set_fill_memo(fill_memo());
    model_.set_extras(x_);
    // Only a record that was loaded is on the head unit: defaults confirmed
    // unchanged on a first run (or after a damaged save) still get written.
    saved_valid_ = model_.encode(saved_, sizeof saved_) && !outdated && loaded == SettingsStore::Loaded::Ok;
    if (outdated) persist();
    refresh();
  }
  bool restored() const { return restored_; }
  // Tank size and Max blend still wait to be confirmed (a first run, or saved
  // settings that couldn't be used).
  bool setup_pending() const { return setup_ != Setup::Confirmed; }
  // Both confirmed: plans may show, and the settings are saved from now on.
  void confirm_setup() {
    if (!setup_pending()) return;
    if (is_confirm_text(notice_)) notice_ = NULL;
    if (is_confirm_text(dash_notice_)) dash_notice_ = NULL;
    setup_ = Setup::Confirmed; cap_confirmed_ = max_confirmed_ = true;
    persist();
  }
  // The driver never entered or confirmed one of the pump blends of the
  // station in use: they are only the defaults, so no recipe is made with them.
  bool pumps_pending() const { return (pumps_ok_ & pump_bits(x_.station)) != pump_bits(x_.station); }
  // Every station's pump blends count as the driver's own; for tests.
  void confirm_pumps() { pumps_ok_ = kAllPumps; if (is_pump_text(notice_)) notice_ = NULL; }
  // The message shown under the page's help lines (NULL when none).
  const char* notice() const { return notice_; }
  bool plan_held() const { return held_; }
  const Workspace::Extras& extras() const { return x_; }
  // The held plan carries a recipe revised to what was pumped so far.
  bool plan_corrected() const { return held_ && fix_.on; }
  double still_flex_liters() const { return fix_.on ? fix_.flex : held_view_.result.flex; }
  double still_gas_liters() const { return fix_.on ? fix_.gas : held_view_.result.gas; }
  bool editing() const { return adjust_ != None; }
  // The planned total (L) of the held plan; for tests.
  double held_final_liters() const { return held_view_.input.final_volume; }
  // The Display page's line about saved settings.
  const char* save_line() const {
    return !store_ ? "Settings are not kept in this mode." :
           unsaved_setup() ? kSaveAfterSetup :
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
    // Its notice or the save line (Display) changing too: a retry that worked.
    if (page_shows_live() || sources_name() != drawn_sources_ || notice_ != drawn_notice_ ||
        save_line() != drawn_save_line_) return true;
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
    // What the wait shows (a rise settling, the pump question) and whether
    // the last save held: each changes what is on screen.
    key = key * 1000003u + (uint64_t(rise_seen_) | uint64_t(asking_split()) << 1 | uint64_t(save_failed_) << 2 |
                            uint64_t(save_uncertain_) << 3 | uint64_t(tiny_watch_) << 4 |
                            uint64_t(mismatch_) << 5 | uint64_t(cancelled_) << 6 | uint64_t(reviewing()) << 7);
    // A message set or cleared by a reading, not by a press.
    key = key * 1000003u + (dash_notice_ ? text_hash(dash_notice_) : 0);
    key = key * 1000003u + (notice_ ? text_hash(notice_) : 0);
    // The wait's own words, and whose ethanol value it is: either can change
    // while every number stays the same.
    if (awaiting_level()) {
      const char *what = NULL, *detail = NULL, *footer = NULL;
      awaiting_reason(&what, &detail, &footer);
      key = (key * 1000003u + text_hash(what)) * 1000003u + text_hash(detail);
      key = key * 1000003u + text_hash(footer);
    }
    key = key * 1000003u + uint64_t(own_value());
    if (hold_unproven()) key = key * 1000003u + text_hash(old_plan_text()) + (pumps_ok_ << 2 | unsigned(cap_confirmed_) << 1 | unsigned(max_confirmed_));
    // The review checks the amounts against the car's level only once it settles.
    double more = 0;
    key = key * 1000003u + (fix_step_ == FixStep::Choose && gauge_shows_more(&more));
    key = key * 1000003u + results_key();
    const double parts[] = {r.has_level ? r.remaining : -1, r.has_ethanol ? r.ethanol : -1,
                            v.result.flex, v.result.gas};
    for (double x : parts) key = key * 1000003u + uint64_t(int64_t(x * 1000. + .5) & 0xffffffff);
    if (range_over(v)) key = key * 1000003u + uint64_t(llround(v.result.max_pct * 1000.));
    if (held_ && (fix_.on || fix_unsure_))
      key = key * 1000003u + (uint64_t(fix_unsure_) | uint64_t(llround(fix_.flex * 1000.)) << 1 | uint64_t(llround(fix_.gas * 1000.)) << 24);
    return key;
  }
  // The dashboard frame built last is on screen now: its fueling button is
  // what a press means. Events handled in the same batch before the paint
  // build frames that were never seen, so they don't count until then.
  // A No fuel warning counts as seen only when the frame put on screen
  // showed it (the dashboard's footer, or a settings page's notice).
  void frame_presented() {
    painted_press_ = drawn_press_; painted_amounts_ = drawn_amounts_; painted_split_ = drawn_split_;
    painted_dash_focus_ = drawn_dash_focus_; painted_row_ = None;
    painted_plan_ = false; painted_used_ = 0;  // a settings page is no longer on screen
    if (nofuel_armed_ && dash_drew_warning_) nofuel_shown_ = true;
  }
  // A settings page was put on screen: the Plan page's amounts are what its
  // Start and Done rows now mean, and a warning it showed has been seen.
  void settings_presented() {
    painted_plan_ = drawn_plan_; painted_plan_amounts_ = drawn_plan_amounts_;
    painted_used_ = drawn_used_; memcpy(painted_actions_, drawn_actions_, sizeof painted_actions_);
    painted_first_ = drawn_first_; painted_end_ = drawn_end_;
    painted_suggest_ = drawn_suggest_; painted_suggest_station_ = drawn_suggest_station_;
    if (adjust_ != None && drawn_adjust_ == adjust_) edit_shown_ = true;
    painted_row_ = drawn_row_; painted_dash_focus_ = -1;
    painted_press_ = -1; painted_amounts_ = 0; painted_split_ = 0;  // nor is the dashboard
    if (nofuel_armed_ && page_drew_warning_) nofuel_shown_ = true;
  }
  // The display refused the frame built last: what it still shows is older
  // than what a press would act on. Presses that change something wait for a
  // frame that is shown; turning, BACK and opening pages don't (review B2-08).
  void frame_refused() {
    painted_dash_focus_ = -1; painted_row_ = None;
    painted_press_ = -1; painted_amounts_ = 0; painted_split_ = 0;
    painted_plan_ = false; painted_used_ = 0;
    edit_shown_ = false;
  }
  unsigned preset_focus() const { return preset_focus_; }

  void open(Screen screen = Menu) {
    refresh();
    if (screen != Menu) screen_ = screen;
    adjust_ = None; notice_ = NULL; dash_notice_ = NULL;
    fix_step_ = FixStep::Off;  // totals not reviewed yet are dropped
    categories_ = screen == Menu;
    focus_ = categories_ ? 0 : entry_focus();
  }
  // BACK inside a page returns to the page list; false when already there.
  bool up() {
    if (adjust_ != None) { adjust_ = None; notice_ = NULL; return true; }
    if (categories_) return false;
    if (screen_ == Plan && fix_step_ != FixStep::Off) { fix_back(); return true; }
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
    drawn_row_ = !categories_ && focus_ < used_ ? actions_[focus_] : unsigned(None);
    drawn_plan_ = drawn == Plan || drawn == Menu;
    drawn_plan_amounts_ = amounts_hash();
    drawn_used_ = used_ < size_t(Rows) ? used_ : size_t(Rows);
    memcpy(drawn_actions_, actions_, drawn_used_ * sizeof *actions_);
    drawn_suggest_ = x_.suggest_flex; drawn_suggest_station_ = x_.check_station;
    page_drew_warning_ = notice_ == kNoFuelAgain;
    drawn_key_ = key_now();
    drawn_results_ = results_key();
    drawn_sources_ = sources_name();
    drawn_notice_ = notice_;
    drawn_save_line_ = save_line();
    drawn_adjust_ = adjust_;
    page.focus = focus_;
    page.hint = NULL;
  }

  bool edit(const nbt::ui::NavEvent& event) {
    using namespace nbt::ui;
    if (adjust_ == None) return false;
    switch (event.key) {
      // A turned value is saved only once a frame showing it is on screen: a
      // batch of turns and a press can't save a value never seen (review F6).
      case kNavPrev: case kNavUp: case kNavLeft: step(-1); guess_ = false; edit_shown_ = false; break;
      case kNavNext: case kNavDown: case kNavRight: step(1); guess_ = false; edit_shown_ = false; break;
      case kNavSelect: {
        // A starting guess (no reading or entry to start from) is never
        // taken as a measurement: it has to be turned to first.
        if (guess_) { notice_ = "Turn to set the value first."; break; }
        // A second press in the batch that opened the editor saves a value
        // never shown: it waits until a frame with the editor is on screen.
        if (!edit_shown_) { notice_ = "Check the value, then press to save."; break; }
        const unsigned id = adjust_;
        const bool old_plan = hold_unproven();
        const bool other = old_plan && confirms_plan(id) && !same_value(id, draft_) && !(id == Capacity && tank_conflict());
        const bool ok = set_number(adjust_, draft_);
        adjust_ = None;
        if (id == AddedFlex || id == AddedGas) {
          painted_used_ = 0;  // Review waits for a page showing this amount
          notice_ = !ok ? "Not entered: more than Tank size." : fix_in_[id == AddedFlex ? 1 : 0] < 0 ?
                    (id == AddedFlex ? "Now the gasoline added." : "Now the flex fuel added.") : "Entered. Press Review correction.";
          if (ok) focus_after_ = fix_in_[1] < 0 ? unsigned(AddedGas) : fix_in_[0] < 0 ? unsigned(AddedFlex) : unsigned(FixReview);
          break;
        }
        // Tank size and Max blend entered (changed or not): confirmed.
        if (ok && id == Capacity) cap_confirmed_ = true;
        if (ok && id == MaxBlend) max_confirmed_ = true;
        if (setup_pending() && cap_confirmed_ && max_confirmed_) confirm_setup();
        // A pump blend entered (changed or not): confirmed, for this station.
        if (ok && (id == Gas || id == Flex)) pumps_ok_ |= pump_bit(x_.station, id == Flex);
        // An older build's plan: made with another value, it ends (as with
        // Cancel); with all of its inputs confirmed, it can be used again.
        const char* plan_note = NULL;
        if (ok && other) plan_note = release_hold() ? kOldPlanFuel : kOldPlanEnded;
        else if (old_plan && !hold_unproven()) { plan_note = kOldPlanBack; held_at_ = now_; }
        // "Saved." only when the settings on the head unit hold this value.
        const char* warning = persist();
        notice_ = !ok ? "Not saved: value out of range." : warning ? warning :
                  unsaved_setup() ? kUnsavedSetup :
                  store_blocked_ ? "Changed for now. Saved settings could not be read." :
                  failed_valid_ ? kNotSaved :
                  plan_note ? plan_note :
                  setup_pending() && (id == Capacity || id == MaxBlend) ? confirm_text() :
                  pumps_pending() && (id == Capacity || id == MaxBlend || id == Gas || id == Flex) ? pump_text() : "Saved.";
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
    // So does every row that changes something at once; one that only opens
    // an editor doesn't have to wait (its value is saved by a press of its own).
    if (id != None && !fueling_row(id) && !opens_editor(id) && painted_row_ != id) { notice_ = kPageChanged; return; }
    if (id >= Accent && id <= RestoreAccent) {
      const uint32_t rgb = id == RestoreAccent ? theme::DefaultAccent : theme::choice(id - Accent).rgb;
      notice_ = model_.set_accent_rgb(rgb) ? (id == RestoreAccent ? "BMW Orange restored." : "Color applied.")
                                            : "Color not changed.";
      return;
    }
    // A fueling row acts on the page that was on screen: one built in the
    // same batch but never shown (or a second press on that frame) waits.
    if (fueling_row(id)) {
      const bool shown = painted_plan_ && i < painted_used_ && painted_actions_[i] == id &&
                         i >= painted_first_ && i < painted_end_;
      painted_used_ = 0;  // one fueling press per frame
      if (!shown) { notice_ = kPageChanged; return; }
    }
    // More fuel than Tank size pauses a held plan: a larger Tank size, which
    // leaves the held amounts as they are, is then the way to finish it.
    const bool tank_too_small = id == Capacity && held_ && tank_conflict();
    // An older build's plan waits for its inputs to be confirmed: they open.
    if (held_ && changes_plan(id) && !tank_too_small && !(hold_unproven() && confirms_plan(id))) { notice_ = "Cancel the held plan to change this."; return; }
    if ((id >= Button && id < Button + Workspace::Buttons) || range_row(id)) { start_edit(id); return; }
    switch (id) {
      case Target: case FillAmount: case Tolerance: case Capacity: case Gas: case Flex: case MaxBlend:
        start_edit(id); return;
      case Station: next_station(); return;
      case Uncertainty:
        x_.uncertainty = !x_.uncertainty;
        plan_changed(Uncertainty);
        notice_ = !x_.uncertainty ? "Off. The pump ranges are kept." : range_set(x_.range[x_.station]) ? "On." :
                                    "On. Now set the ranges below.";
        return;
      case UseSuggest: {
        // Only the estimate that was on screen, for the station shown, in a
        // row that was visible: a press queued before it was drawn waits.
        {
          const bool shown = i < painted_used_ && painted_actions_[i] == UseSuggest && i >= painted_first_ &&
                             i < painted_end_ && painted_suggest_ == x_.suggest_flex &&
                             painted_suggest_station_ == x_.check_station;
          painted_used_ = 0;
          if (!shown) { notice_ = kPageChanged; return; }
        }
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
        if (ok) {
          pumps_ok_ |= pump_bit(st, true);  // the driver took the value shown
          x_.suggest_flex = -1;
          snprintf(status_, sizeof status_, "Station %u flex fuel set to E%.0f.", st + 1, e);
          notice_ = status_;
          focus_ = 0;
        } else notice_ = "Flex fuel not changed.";
        return;
      }
      case StartFill:
        if (!plan_amounts_seen()) return;
        hold_plan();
        // Land on Done fueling, the next step, not the read-only target row.
        if (held_) focus_after_ = Filled;
        return;
      case Correct: fix_start(); return;
      case AddedFlex: case AddedGas: start_edit(id); return;
      case FixFuels:
        fix_fuels_ = fix_fuels_ == correction::Fuels::Both ? correction::Fuels::GasOnly :
                     fix_fuels_ == correction::Fuels::GasOnly ? correction::Fuels::FlexOnly : correction::Fuels::Both;
        return;
      case FixReview:
        if (fix_in_[0] < 0 || fix_in_[1] < 0) {
          notice_ = fix_in_[0] < 0 ? "Enter the flex fuel added first (0.00 if none)." : "Enter the gasoline added first (0.00 if none).";
          focus_after_ = fix_in_[0] < 0 ? AddedFlex : AddedGas;
          return;
        }
        fix_step_ = FixStep::Choose; focus_after_ = FixChange;
        return;
      case FixChange: fix_step_ = FixStep::Enter; focus_after_ = AddedFlex; return;
      case FixTotal: fix_apply(correction::Kind::Total); return;
      case FixReach: fix_apply(correction::Kind::Reach); return;
      case FixEnd: fix_apply(correction::Kind::End); return;
      case FixCancel: fix_step_ = FixStep::Enter; fix_back(); return;
      case CancelFill: {
        // Fuel the driver entered is in the tank: with a Fuel in tank typed
        // before the fill, nothing would measure it after a Cancel.
        // (An older build's plan that can't be used has no other way out: the
        // level and the blend are then asked for.)
        if (entered_fuel() && p.level_manual && !hold_unproven()) { notice_ = kFixCancel; return; }
        // A level still arriving could be fuel going in: wait for it.
        if (level_arriving()) { notice_ = kLevelArriving; return; }
        notice_ = release_hold() ? "Plan released. Fuel went in: check ethanol." : "Plan released.";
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
        if (p.ethanol_manual && has_fallback_ && !manual_stale_) me_manual(&model_.state, 1, fallback_);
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
          const bool ranged = range_over(live_view());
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
            notice_ = ranged ? "No reachable blend stays within Max blend with these pump ranges." :
                               "No reachable blend can be pumped accurately with this fill.";
            return;
          }
        }
        if (model_.prefs().target != before) plan_changed(Closest);
        notice_ = "Target set to the closest reachable blend.";
        return;
      }
      case Filled:
        // Unheld, Done records the plan on screen: the one presented.
        if (!held_ && !plan_amounts_seen()) return;
        filled();
        return;
      case LevelSource: {
        // A rise nobody logged, showing now, still needs a new Ethanol in
        // tank: switching to a Manual level (which pauses that watch) must
        // not bring the old value back (review F2).
        if (!p.level_manual && unlogged_rise()) {
          unlogged_low_ = -1; low_restored_ = false; prov_low_ = -1;
          make_manual_stale();
        }
        if (!p.level_manual && (refill_showing() || (engine_ && start_refill()))) { tank_low_ = -1; refilled_unlogged(); }
        if (start_refill()) start_low_ = -1;
        p.level_manual = !p.level_manual;
        if (model_.update_prefs(p)) { notice_ = NULL; plan_changed(LevelSource); level_source_changed(); }
        else notice_ = "Fuel level source not changed.";
        if (!p.level_manual) fed_at_ = 0;  // use the car's value right away
        refresh();
        return;
      }
      case Units:
        p.units = !p.units;
        if (!model_.update_prefs(p)) { notice_ = "Units not changed."; return; }
        // A held plan's amounts, rounded in the new units, must still make
        // its blend: else the units stay as they were while it is held.
        if (held_ && (!actionable(held_view_) || (fix_.on && !measurable_saved(plan_view())))) {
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
    // The button pressed is the one that was lit on screen: a turn handled in
    // the same batch, or built for a frame the display refused, wasn't seen.
    if (painted_dash_focus_ != int(preset_focus_)) { dash_notice_ = kButtonChanged; return true; }
    if (preset_focus_ == FuelButton) {
      // A press does what the button showed when it was pressed: if the
      // readings changed what it does since the last frame, the new label is
      // shown and nothing happens until it is pressed again. A press queued
      // behind one that acted waits for a frame too.
      const FuelPress press = fuel_press();
      const int shown = painted_press_;
      painted_press_ = -1;
      if (shown != int(press)) { dash_notice_ = kButtonChanged; return true; }
      // Start fill holds the amounts on screen: if they changed since that
      // frame, the new ones are shown first.
      // Yes acts only on a frame that showed the question with these amounts.
      const uint32_t split_seen = painted_split_;
      painted_split_ = 0;
      if (press == FuelPress::SplitYes && (!split_seen || split_seen != split_shown_hash())) {
        dash_notice_ = kAmountsChanged;
        return true;
      }
      if (press == FuelPress::Hold && amounts_hash() != painted_amounts_) {
        dash_notice_ = kAmountsChanged;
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

  // The recipe each other target button would give with the same fill, pumps
  // and limits: the planner's own answer with only the target replaced, put
  // back before returning.
  void phone_blends(PhonePage& page, const me_view& current) {
    const double target = model_.prefs().target;
    bool titled = false;
    for (unsigned i = 0; i < Workspace::Buttons; ++i) {
      const unsigned t = x_.buttons[i];
      bool listed = fabs(target - t) < 1e-9;
      for (unsigned j = 0; j < i; ++j) listed = listed || x_.buttons[j] == t;
      if (listed) continue;
      if (!titled) { page.title("Other blends"); titled = true; }
      if (t > x_.max_blend) { page.text("E%u: above Max blend E%u", t, x_.max_blend); continue; }
      model_.state.prefs.target = t;
      const me_view v = live_view();
      char near[48] = "", f[32], g[32], total[32];
      if (adjusted(v, model_.prefs())) snprintf(near, sizeof near, " (makes %s)", blend(v.input.target_pct, f));
      if (v.phase == ME_READY) {
        me_format_fuel_volumes(v.result.flex, v.result.gas, model_.prefs().units, f, g, total, sizeof f);
        page.text("E%u%s: %s flex + %s gasoline", t, near, f, g);
      } else if (v.phase == ME_ALREADY_IN_BAND) {
        page.text("E%u: nothing to add", t);
      } else {
        const char *what = NULL, *detail = NULL;
        no_plan_reason(v, current, &what, &detail);
        page.text("E%u: %s", t, what);
      }
    }
    model_.state.prefs.target = target;
  }

  // The flex and gas amounts Start fill would hold, as the dashboard shows
  // them (0 = none): what a press is bound to besides its label.
  // The dashboard shows the pump question with its amounts: the wait's own
  // reason is the question (no level wait or rise before it).
  uint32_t split_shown_hash() const {
    if (held_ || last_shown() || !asking_split() || !split_known() || after_fill_ || level_unsure_ || rise_seen_) return 0;
    return text_hash(split_text()) | 1u;
  }
  uint32_t amounts_hash() const {
    // While a wait after a fill shows dashes, no amounts are on screen.
    if (!resumable() && awaiting_level()) return 0;
    const me_view v = resumable() ? last_view_ : live_view();
    if (v.phase != ME_READY && v.phase != ME_ALREADY_IN_BAND) return 0;
    char f[32], g[32], t[32];
    me_format_fuel_volumes(v.result.flex, v.result.gas, model_.prefs().units, f, g, t, sizeof t);
    return text_hash(f) * 31u + text_hash(g);
  }
  // "7.32 + 3.25 gal": a plan's flex and gas amounts as the dashboard shows them.
  const char* amounts_text(const me_view& v) { return pair_text(v.result.flex, v.result.gas); }
  const char* pair_text(double flex, double gas) {
    char f[32], g[32], t[32];
    me_format_fuel_volumes(flex, gas, model_.prefs().units, f, g, t, sizeof t);
    char* unit = strchr(g, ' ');
    char* fu = strchr(f, ' ');
    if (fu) *fu = 0;
    if (unit) *unit++ = 0;
    snprintf(amounts_, sizeof amounts_, "%s + %s %s", f, g, unit ? unit : "");
    return amounts_;
  }
  // The Plan page's Start and Done act on the amounts last put on screen
  // there; if they changed since (or a press already acted on that frame),
  // the new ones are shown first.
  bool plan_amounts_seen() {
    if (painted_plan_ && amounts_hash() == painted_plan_amounts_) return true;
    notice_ = kAmountsChanged;
    return false;
  }
  void update_dashboard(Dashboard& d) {
    refresh();
    const bool paused_now = paused(), old_plan = hold_unproven();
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
    const bool ask_again = held_ && fix_unsure_ && !paused_now;
    const bool fixed = held_ && fix_.on && !paused_now;
    if (ask_again || old_plan) {  // never a live recipe in a held plan's place either
      for (unsigned i = 4; i < 7; ++i) strcpy(dash_[i], "--");
    } else if (fixed) {  // what is still to add, not what went in already
      me_format_fuel_volumes(fix_.flex, fix_.gas, p.units, dash_[4], dash_[5], dash_[6], sizeof dash_[6]);
    } else if (last) {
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
    drawn_dash_focus_ = d.focus;
    snprintf(dash_info_, sizeof dash_info_, "%s  |  %s",
             old_plan ? "Old plan kept" : paused_now ? "Plan paused" : held_ ? fill_progress(current) : last ? "Last plan" : level_brief(),
             model_.mode() == Workspace::Mode::Minimum ? "Minimum fill" : mode_name());
    d.info = dash_info_;
    // A plan that has since become ready makes "No plan to hold yet." untrue.
    if (dash_notice_ == kNoPlanToHold && v.phase == ME_READY) dash_notice_ = NULL;
    // So does a refused Fill done once the reading is back within Tank size.
    if ((dash_notice_ == kTooMuchFuel || dash_notice_ == kPausedNoLevel || is_old_plan_text(dash_notice_)) && !paused_now) dash_notice_ = NULL;
    // The footer says what the wait needs now, not what it needed when pressed.
    if (is_awaiting_text(dash_notice_)) dash_notice_ = NULL;
    d.footer = old_plan ? old_plan_text() : paused_now ? (paused_for_level() ? kPausedNoLevel : "Plan paused: check Tank size") :
               dash_notice_ ? dash_notice_ : last ? kLastPlan : awaiting ? awaiting_text() :
               check_new_ ? check_line() : hint_line(v);
    dash_drew_warning_ = d.footer == kNoFuelAgain;
    for (unsigned i = 0; i < Workspace::Buttons; ++i) {
      snprintf(dash_buttons_[i], sizeof dash_buttons_[i], "E%u", x_.buttons[i]);
      d.buttons[i] = dash_buttons_[i];
    }
    const FuelPress press = fuel_press();
    drawn_press_ = int(press);  // counts once that frame is presented
    drawn_amounts_ = amounts_hash();
    drawn_split_ = split_shown_hash();
    d.fuel_button = press == FuelPress::Done ? "Fill done" : press == FuelPress::NoFuel ? "No fuel" :
                    press == FuelPress::SplitYes ? "Yes" : "Start fill";
    d.fuel_active = held_;
    if (awaiting) {
      const char* footer;
      awaiting_reason(&d.reason, &d.reason_detail, &footer);
    }
    else if (old_plan) old_plan_reason(&d.reason, &d.reason_detail);
    else if (ask_again) { d.reason = "Enter pumped fuel"; d.reason_detail = "On the Plan page"; }
    else if (!last && v.phase != ME_READY && v.phase != ME_ALREADY_IN_BAND) no_plan_reason(v, current, &d.reason, &d.reason_detail);
    snprintf(dash_flex_, sizeof dash_flex_, fixed ? "MORE FLEX   %s" : "FLEX FUEL   %s", blend(p.flex, scratch_));
    snprintf(dash_gas_, sizeof dash_gas_, fixed ? "MORE GASOLINE   %s" : "GASOLINE   %s", blend(p.gas, scratch_));
    d.flex_label = dash_flex_;
    d.gas_label = dash_gas_;
    if (current.has_level && p.capacity > 0) {
      snprintf(dash_level_, sizeof dash_level_, "%s  (%.0f%%)", dash_[1], current.remaining * 100. / p.capacity);
      d.remaining = dash_level_;
    }
    if (!old_plan && adjusted(v, p)) {
      if (fixed) snprintf(planned_, sizeof planned_, "About %s", tenth(v.input.target_pct, scratch_));
      else snprintf(planned_, sizeof planned_, "Planned %s", me_format_blend(v.input.target_pct, 2, scratch_, sizeof scratch_));
      d.planned = planned_;
    }
    // Only for amounts on screen now, with the ranges they were made with.
    if (!paused_now && !awaiting && !ask_again) {
      const BlendRange r = range_of(last ? last_view_ : v, held_ || last ? plan_pumps_ : x_.range[x_.station]);
      if (r.status == BlendRange::Unset) d.range = "Set pump ranges";
      else if (r.status == BlendRange::Outside) d.range = "Check pump ranges";
      else if (r.above(x_.max_blend)) {
        snprintf(dash_range_, sizeof dash_range_, "Could pass Max: E%d", r.shown_hi());
        d.range = dash_range_;
      } else if (r.status == BlendRange::Known) d.range = range_words(r, dash_range_, sizeof dash_range_);
    }
    drawn_key_ = key_now();
  }

  // The phone app's page (phone_page.hpp): what the dashboard shows now, plus
  // the recipes for its other target buttons. It follows update_dashboard()'s
  // rules for when a recipe may be shown. It reads the state of the last
  // refresh() and records nothing: what the phone shows never counts as seen
  // on the car's screen.
  static constexpr const char* kPhoneAge = "This page stops updating while the car shows another screen. Check the car's screen before pumping.";
  void phone_page(PhonePage& page) {
    page.count = 0;
    const me_view current = me_get_readings(&model_.state, now_);
    const me_prefs& p = model_.prefs();
    char a[32], b[32], c[32];
    page.title("MEthanol");
    if (current.has_ethanol) {
      page.bar(current.ethanol, "Ethanol in tank: %s, %s", percent(current.ethanol, a),
               p.ethanol_manual ? "entered by hand" : own_value() ? "the engine's own value, not MHD's: not used" :
               (e_wait_ && !after_fill_) || blend_unproven() ? "from the engine, not settled yet" : "from the engine");
    } else page.text("Ethanol in tank: -- (%s)", p.ethanol_manual ? "not entered" : ethanol_short());
    if (current.has_level) {
      const char* const from = p.level_manual ? "entered by hand" : "from the car";
      if (p.capacity > 0)
        page.bar(current.remaining * 100. / p.capacity, "Fuel in tank: %s of %s, %s", volume(current.remaining, a),
                 volume(p.capacity, b), from);
      else page.text("Fuel in tank: %s, %s", volume(current.remaining, a), from);
    } else page.text("Fuel in tank: -- (%s)", p.level_manual ? "not entered" : level_short());
    page.text("Target: %s, %s", blend(p.target, a),
              model_.mode() == Workspace::Mode::Minimum ? "minimum fill" :
              model_.mode() == Workspace::Mode::Partial ? "partial fill" : "full tank");

    const bool paused_now = paused();
    const me_view live = live_view();
    const bool conflict = live.phase == ME_TANK_CAPACITY_CONFLICT;
    const bool last = last_shown() && !conflict;
    const bool awaiting = !last && awaiting_level() && !conflict;
    const me_view& v = last ? last_view_ : held_ && !paused_now ? held_view_ : live;
    if (paused_now) {
      page.title("%s", hold_unproven() ? "Old plan kept" : "Plan paused");
      page.text("%s", hold_unproven() ? old_plan_text() : paused_for_level() ? kPausedNoLevel : "Check Tank size.");
      return;
    }
    if (awaiting || (!last && v.phase != ME_READY && v.phase != ME_ALREADY_IN_BAND)) {
      const char *what = NULL, *detail = NULL, *footer = NULL;
      if (awaiting) awaiting_reason(&what, &detail, &footer);
      else no_plan_reason(v, current, &what, &detail);
      page.title("No recipe now");
      page.text("%s%s%s", what, detail ? ": " : "", detail ? detail : "");
    } else if (held_ && fix_unsure_) {
      page.title("Fueling");
      page.text("%s", kFixAgain);
    } else {
      if (held_ && fix_.on) {
        page.title("Corrected fill: still add");
        me_format_fuel_volumes(fix_.flex_in, fix_.gas_in, p.units, a, b, c, sizeof a);
        page.text("Added so far, as entered: %s flex + %s gasoline", a, b);
        page.text("Then the tank is at about %s", tenth(plan_view().input.target_pct, a));
      } else
      page.title("%s %s", last ? "Last plan:" : held_ ? "Fueling: add for" : "Add for", blend(v.input.target_pct, a));
      if (!last && !held_ && v.phase == ME_ALREADY_IN_BAND) page.text("Already within tolerance: nothing to add.");
      else {
        const bool fixed = held_ && fix_.on;
        me_format_fuel_volumes(fixed ? fix_.flex : v.result.flex, fixed ? fix_.gas : v.result.gas, p.units, a, b, c, sizeof a);
        char pump[32];
        page.text("Flex fuel (%s): %s", blend(v.input.flex_pct, pump), a);
        page.text("Gasoline (%s): %s", blend(v.input.gas_pct, pump), b);
        page.text("Total: %s", c);
        // NBT Manager pauses the app while iDrive shows another screen and
        // goes on serving its last page: only words the page always carries
        // can say so (review B2-07).
        page.text("%s", kPhoneAge);
      }
      const char* const possible = range_text(range_of(held_ ? plan_view() : v, held_ || last ? plan_pumps_ : x_.range[x_.station]));
      if (possible) page.text("%s", possible);
      if (last) page.text("%s", kLastPlan);
      if (held_ && !p.level_manual && current.has_level) {
        const me_view all = plan_view();
        const double planned = all.result.flex + all.result.gas, added = current.remaining - v.remaining;
        if (planned > 0 && added >= 0.1)
          page.bar(added * 100. / planned, fix_.on ? "The car's gauge: %s of %s added" : "Added so far: %s of %s", volume(added, a), volume(planned, b));
      }
    }
    if (!held_ && !last && !awaiting && !conflict && current.has_ethanol && current.has_level) phone_blends(page, current);
    if (p.history_count && p.history[0].status == ME_FILL_VERIFIED)
      page.text("Last checked fill: planned E%.0f, engine E%.0f", p.history[0].predicted_mp / 1000., p.history[0].measured_mp / 1000.);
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
            Correct = 28, AddedFlex, AddedGas, FixFuels, FixReview, FixChange, FixTotal, FixReach, FixEnd, FixCancel,
            Uncertainty = 38, Accent = 40, RestoreAccent = Accent + theme::Count,
            Range = RestoreAccent + 1 };  // Range + 0..3: gasoline low, high, flex low, high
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
  engine::Source ok_source_ = engine::Source::Mhd;  // of the last good reading
  uint64_t engine_frame_ = 0;
  bool has_fallback_ = false;
  // A fill went in since Manual's value was entered (and nothing confirmed
  // the blend for Manual since): that value is only where the editor starts,
  // never a reading. stale_wait_: the wait for an entry this set up.
  bool manual_stale_ = false, stale_wait_ = false;
  // An earlier fill's blend that Auto still owes, set aside by a Done or
  // Cancel whose fuel isn't known yet: none went in brings it back; fuel
  // that did makes its blend the one before the new fill.
  struct Owed { bool valid = false, mismatch = false; double ref = 0, added = 0, blend = 0, eref = 0, ealt = -1; unsigned from = 0; } owed_;
  // Where e_ref_ and the held or last plan's ethanol came from (Workspace::
  // Origin): a value from another source says nothing about a change.
  unsigned e_ref_from_ = Workspace::Unknown, plan_from_ = Workspace::Unknown;
  double e_alt_ = -1;  // a second blend that is not the new one (the older baseline); -1 = none
  bool fill_open_ = false;  // History's newest fill is the one being measured or checked
  // Yes to the split: until the car's level settles again after it, a rise
  // is more of that fill (yes_at_: when answered).
  bool yes_watch_ = false;
  uint64_t yes_at_ = 0;
  bool rise_seen_ = false;  // the car reported more than the fill measured, not settled yet
  bool short_fill_ = false;  // the fill was measured short of the plan (its blend unknown so far)
  bool legacy_pending_ = false;
  bool tiny_watch_ = false;  // a sub-liter Fill done whose level may still rise
  uint64_t tiny_at_ = 0;
  double held_peak_ = 0;     // the highest level the car reported while a plan was held
  double closed_low_ = -1;   // the lowest settled level since a fill was closed by fuel used
  static constexpr double kDropL = 2.0;  // L: fuel used since a fill (a settled level this far below it)  // an older build's record left an unconfirmed blend pending
  bool hold_unconfirmed_ = false;  // a held plan restored at launch, no car level within Tank size since
  // The Plan page's Start and Done rows act on the amounts last put on screen.
  bool drawn_plan_ = false, painted_plan_ = false;
  uint32_t drawn_plan_amounts_ = 0, painted_plan_amounts_ = 0;
  // The rows' actions as last built and as last put on screen: a fueling
  // row acts only if the page on screen had it there.
  unsigned drawn_actions_[Rows] = {}, painted_actions_[Rows] = {};
  size_t drawn_used_ = 0, painted_used_ = 0;
  const char* drawn_notice_ = NULL;  // the notice the page was last built with
  const char* drawn_save_line_ = NULL;  // the save line it was built with
  unsigned drawn_adjust_ = 0;        // the editor open when the page was last built (None = 0)
  // The rows the renderer drew (a page scrolls): only those were on screen.
  size_t drawn_first_ = 0, drawn_end_ = 0, painted_first_ = 0, painted_end_ = 0;
  double drawn_suggest_ = -1, painted_suggest_ = -1;  // the pump estimate a page showed
  unsigned drawn_suggest_station_ = 0, painted_suggest_station_ = 0;
  static bool fueling_row(unsigned id) {
    return id == StartFill || id == Filled || id == NoFuel || id == SplitYes || id == SplitNo || id == CancelFill ||
           id == Correct || (id >= FixFuels && id <= FixCancel);
  }
  static bool range_row(unsigned id) { return id >= Range && id < Range + 4; }
  static bool opens_editor(unsigned id) {
    return id == Target || id == FillAmount || id == Tolerance || id == Capacity || id == Gas || id == Flex ||
           id == MaxBlend || id == EthanolValue || id == Remaining || id == AddedFlex || id == AddedGas || range_row(id) ||
           (id >= Button && id < Button + Workspace::Buttons);
  }
  bool dash_drew_warning_ = false, page_drew_warning_ = false;  // the No fuel warning was drawn
  // A failed save is tried again a few times, kRetryMs apart.
  uint64_t retry_at_ = 0;
  unsigned retries_ = 0;
  static constexpr uint64_t kRetryMs = 15000;
  static constexpr unsigned kRetries = 4;
  bool keeps_baseline_ = false;  // the last Done/Cancel kept an earlier fill's baseline
  double fallback_ = 0;
  // Settings kept between launches: the store and the record it last took.
  SettingsStore* store_ = NULL;
  bool restored_ = false, saved_valid_ = false, save_failed_ = false, save_uncertain_ = false;
  bool store_blocked_ = false;  // the saved file could not be read: never overwrite it
  // Whether Tank size and Max blend are known to be the driver's own.
  // Migrated: settings were loaded, but not known to be confirmed. They are
  // saved as usual; Fresh and Damaged save nothing until both are confirmed.
  enum class Setup { Confirmed, Fresh, Damaged, Migrated };
  Setup setup_ = Setup::Confirmed;
  bool cap_confirmed_ = true, max_confirmed_ = true;
  static constexpr const char* kConfirmFresh = "Confirm Tank size and Max blend (Tank page).";
  static constexpr const char* kConfirmDamaged = "Confirm Tank size, Max blend: save unusable.";
  static constexpr const char* kConfirmTank = "Confirm Tank size (Tank page).";
  static constexpr const char* kConfirmMax = "Confirm Max blend (Tank page).";
  const char* confirm_text() const {
    return setup_ == Setup::Damaged ? kConfirmDamaged : cap_confirmed_ == max_confirmed_ ? kConfirmFresh :
           cap_confirmed_ ? kConfirmMax : kConfirmTank;
  }
  static bool is_confirm_text(const char* t) {
    return t == kConfirmFresh || t == kConfirmDamaged || t == kConfirmTank || t == kConfirmMax;
  }
  // Which pump blends the driver entered or confirmed, as saved: bit n is
  // station n's gasoline, bit 3 + n its flex fuel. Without saved settings
  // (tests, desktop) nothing is asked for, as for Tank size.
  static constexpr unsigned kAllPumps = 63;
  unsigned pumps_ok_ = kAllPumps;
  static unsigned pump_bit(unsigned station, bool flex) { return 1u << (station + (flex ? unsigned(Workspace::Stations) : 0u)); }
  static unsigned pump_bits(unsigned station) { return pump_bit(station, false) | pump_bit(station, true); }
  // A record from before 1.0.0 doesn't say. As for Tank size, a blend other
  // than the default was entered by the driver; one still at it is asked for.
  void load_pumps_ok(unsigned saved) {
    me_prefs d; me_defaults(&d);
    pumps_ok_ = saved & kAllPumps;
    for (unsigned i = 0; i < Workspace::Stations; ++i) {
      if (!(x_.station_mask & (1u << i))) continue;
      const bool here = i == x_.station;
      if (far(here ? model_.prefs().gas : x_.station_gas[i], d.gas, 1e-3)) pumps_ok_ |= pump_bit(i, false);
      if (far(here ? model_.prefs().flex : x_.station_flex[i], d.flex, 1e-3)) pumps_ok_ |= pump_bit(i, true);
    }
  }
  static constexpr const char* kConfirmPumps = "Confirm both pump blends (Pump fuel page).";
  static constexpr const char* kConfirmGas = "Confirm Gasoline pump (Pump fuel page).";
  static constexpr const char* kConfirmFlex = "Confirm Flex fuel pump (Pump fuel page).";
  const char* pump_text() const {
    return !(pumps_ok_ & pump_bits(x_.station)) ? kConfirmPumps :
           pumps_ok_ & pump_bit(x_.station, false) ? kConfirmFlex : kConfirmGas;
  }
  static bool is_pump_text(const char* t) { return t == kConfirmPumps || t == kConfirmGas || t == kConfirmFlex; }
  static constexpr const char* kNotMhd = "Not MHD's ethanol: set Manual (Tank page).";
  bool unsaved_setup() const { return setup_ == Setup::Fresh || setup_ == Setup::Damaged; }
  static constexpr const char* kSaveAfterSetup = "Kept once Tank size and Max blend are confirmed.";
  static constexpr const char* kUnsavedSetup = "Not kept until Tank size and Max blend are confirmed.";
  // A plan held while fueling: the car's rising fuel level (and an engine
  // that stops answering with the ignition off) must not change it.
  bool held_ = false;
  me_view held_view_ = {};
  // Mid-fill correction. held_view_ stays the plan as Start fill held it; the
  // correction is what the driver said went in so far (totals, not steps) and
  // what is still to add. A later one replaces both amounts. fix_unsure_: a
  // restored correction that doesn't add up: no recipe until entered again.
  struct Fix {
    bool on = false;
    double flex_in = 0, gas_in = 0, flex = 0, gas = 0;
    correction::Kind kind = correction::Kind::Total;
    correction::Fuels fuels = correction::Fuels::Both;
  } fix_;
  bool fix_unsure_ = false;
  // The correction being entered; never saved, and dropped by leaving.
  enum class FixStep { Off, Enter, Choose };
  FixStep fix_step_ = FixStep::Off;
  double fix_in_[2] = {-1, -1};  // flex, gas entered this time; -1 = not yet
  correction::Fuels fix_fuels_ = correction::Fuels::Both;
  char fix_text_[3][160] = {};
  // Blend uncertainty: the pump ranges the held or last plan was made with.
  // Changing them, or the switch, waits while a plan is held.
  PumpRange plan_pumps_;
  char range_line_[128] = {}, dash_range_[48] = {};
  const char* dash_notice_ = NULL;  // what the last dashboard press did, in the footer
  uint64_t drawn_key_ = 0;          // key_now() of the last frame drawn
  Screen shown_screen_ = Menu;      // the page the last render drew
  unsigned focus_after_ = None;     // the row to focus on the next render
  // The settings record of the last failed write: retried only once it changes.
  unsigned char failed_[Workspace::PreferenceBytes] = {};
  bool failed_valid_ = false;
  bool pending_valid_ = false;  // failed_ holds a record not confirmed on the head unit (failed or unconfirmed)
  static constexpr const char* kUncertain = "Changed; head unit didn't confirm the save.";
  static constexpr const char* kNoPlanToHold = "No plan to hold yet.";
  static constexpr const char* kNotSaved = "Changed, but not saved on the head unit.";
  static constexpr const char* kTooMuchFuel = "More fuel than Tank size: check Tank page.";
  static constexpr const char* kPausedNoLevel = "Plan paused: waiting for the fuel level";
  static constexpr const char* kOldPlanEthanol = "Old plan's ethanol is unconfirmed: cancel it.";
  static constexpr const char* kOldPlanTank = "Old plan kept: confirm Tank size and Max blend.";
  static constexpr const char* kOldPlanPumps = "Old plan kept: confirm its pump blends.";
  static constexpr const char* kOldPlanEnded = "Saved. The old plan was released.";
  static constexpr const char* kOldPlanFuel = "Old plan released. Fuel went in: check ethanol.";
  static constexpr const char* kOldPlanBack = "Confirmed. The held plan can be used again.";
  static constexpr const char* kLevelSettling = "The car reports more fuel: wait for it to settle.";
  static constexpr const char* kTinySettling = "Last fill's level still settling: wait a moment.";
  static constexpr const char* kRiseSettling = "More fuel reported: waiting for it to settle.";
  static constexpr const char* kAwaitingLevel = "Waiting for new fuel level, or set Manual";
  static constexpr const char* kEnterLevel = "Enter Fuel in tank after the fill";
  static constexpr const char* kEnterEthanol = "Enter Ethanol in tank after the fill";
  static constexpr const char* kAskSplit = "Pumped as shown? Yes, or No on Plan page";
  static constexpr const char* kAmountsChanged = "Amounts changed: check and press again.";
  static constexpr const char* kButtonChanged = "Button changed: check and press again.";
  static constexpr const char* kPageChanged = "Page changed: check and press again.";
  static constexpr const char* kNoFuelAgain = "Fuel reported: press again if none went in.";
  static constexpr const char* kWaitCarLevel = "Waiting for the car's fuel level.";
  static constexpr const char* kAwaitingBlend = "Waiting for the new blend from the engine";
  static constexpr const char* kAwaitingSteady = "Waiting for a steady E% from the engine";
  static constexpr const char* kMismatch = "Fill didn't match the plan: check ethanol";
  static constexpr const char* kAddedSince = "Fuel added since: waiting for ethanol.";
  static constexpr const char* kLessWait = "Less fuel than the plan: waiting for ethanol.";
  static constexpr const char* kMoreWait = "More fuel than the plan: waiting for ethanol.";
  static constexpr const char* kUsedWait = "Fuel used before the fill: wait for ethanol.";
  static constexpr const char* kLessEnter = "Less fuel than the plan: enter Ethanol in tank.";
  static constexpr const char* kMoreEnter = "More fuel than the plan: enter Ethanol in tank.";
  static constexpr const char* kUsedEnter = "Enter Ethanol in tank: used before the fill.";
  static constexpr const char* kUsedSince = "Fuel used since the fill: enter Ethanol in tank.";
  static constexpr const char* kRoseEnter = "Enter Ethanol in tank: fuel level rose.";
  static constexpr const char* kRoseOffEnter = "Enter Ethanol in tank: level rose while off.";
  static constexpr const char* kSourceChanged = "Fill not checked: E% source changed.";
  static constexpr const char* kAskPumped = "Level matched the plan: pumped as shown?";
  static constexpr const char* kWaitBlend = "Fill measured: waiting for new ethanol.";
  static constexpr const char* kCancelledFuel = "Fuel went in before Cancel: check ethanol";
  static constexpr const char* kFillPending = "Fill done. Waiting for the new fuel level.";
  static constexpr const char* kLastPlan = "Last plan: waiting for new fuel level";
  static constexpr const char* kLevelArriving = "Fuel level just changed. Press again.";
  static constexpr const char* kHeldJustNow = "Plan held. Press Fill done after fueling.";
  static constexpr const char* kOverMaxDropped = "Saved plan is above Max blend: released.";
  static constexpr const char* kFixAgain = "Enter the pumped amounts again: Plan page.";
  static constexpr const char* kFixCancel = "Fuel entered: press Fill done, or correct to 0.";
  static constexpr const char* kFixAdd = "Corrected: add these amounts, then Fill done";
  static constexpr const char* kFixNothing = "Corrected: nothing more to add, press Fill done";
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
  // The stream before Manager started over: its last messages stay known
  // (never pushed out by the new stream's) until the new one passes them.
  Seen old_seen_[8] = {};
  unsigned old_n_ = 0;
  uint64_t old_ceiling_ = 0;
  bool restarted_ = false;    // Manager's fuel feed started over while the app ran
  // Manager deletes the level's file and counts from 1 again each time it
  // subscribes to it (after its app host was held up, say), so a number lower
  // than the last one read, or the same one with another text, is its feed
  // starting over, and no older message can follow. The screening in
  // poll_car() doesn't rely on that; but a feed read for kStreamMs in all
  // without starting over again is the current one: what came before is
  // forgotten, and its levels count at once.
  static constexpr uint64_t kStreamMs = 300000;
  uint64_t read_seq_ = 0, read_at_ = 0;  // the message last read (taken or not), and when
  uint32_t read_hash_ = 0;
  bool started_over_ = false;
  uint64_t stream_ms_ = 0;    // how long the feed that started over has been read
  // restored with a closed fill still checked: its lowest level since isn't known
  bool low_unknown_ = false;
  bool legacy_low_ = false;   // restored from a record without the level word (before MEWD)
  static constexpr double kLowStep = .25;
  mutable double saved_low_ = -1;  // the low last handed to the saved record
  bool low_restored_ = false;  // unlogged_low_ came from the saved record (none lower seen since)
  double hold_low_ = -1;      // the lowest level while a plan is held
  double unlogged_low_ = -1;  // the lowest level since a Manual ethanol value was entered
  double prov_low_ = -1;      // a lower reading not yet confirmed (see watch_unlogged)
  uint64_t prov_since_ = 0;
  bool level_unproven_ = false;  // switched to Manual level with a check on: no entry yet
  double drop_low_ = -1;      // after Fill done (or a Cancel in doubt): the lowest settled level once fuel was used before the fill was seen
  // The first level read since the launch (or after kUnseenMs without one),
  // until one settles. Opened while pumping, or just before, the app never
  // sees a settled level from before the fill, and the lowest one saved can be
  // from before much of the tank was used: a level kRefillL or more above this
  // one is fuel that went in since (see settle_start()).
  double start_low_ = -1;
  bool start_typed_ = false;  // Ethanol in tank was entered since: Manual's value counts that fuel
  static constexpr uint64_t kUnseenMs = 300000;
  double at_level_ = -1;      // settle_start(): the level the watches are shown in place of the car's
  uint64_t jump_since_ = 0, jump_seq_ = 0, jump_last_ = 0, jump_new_ = 0;
  // A screened level that contradicts the one in use: not planned with.
  bool review_ = false;
  uint32_t jump_hash_ = 0;
  double jump_l_ = 0;
  uint64_t max_seq_ = 0;  // the highest sequence of the car's level ever taken
  uint64_t replay_since_ = 0, replay_seq_ = 0, replay_last_ = 0;
  bool replay_new_ = false;     // the message screened is new content (a possible new generation)
  bool conflict_latched_ = false;  // the car's level said more than Tank size; no level since cleared it
  static constexpr uint64_t kReplayGapMs = 5000;  // a longer gap between looks restarts the screening
  uint32_t replay_hash_ = 0;
  // Steady runs of the engine's answers.
  struct Run {
    uint64_t at = 0, last = 0, seq = 0, fails = 0;
    double lo = 0, hi = 0, e = 0;
    engine::Source source = engine::Source::Mhd;
    void reset() { at = 0; }
    uint64_t span() const { return at ? last - at : 0; }
    bool fresh(uint64_t now) const { return at && now <= last + kSampleGapMs; }
    // A new answer: it carries the run on when it follows the last one
    // within kSampleGapMs with no failed attempt in between, and stays
    // within 1 point and comes from the same source; otherwise it starts a new run.
    void add(const engine::Reading& s) {
      if (at && s.sequence == seq) return;
      const double v = s.percent;
      if (!at || s.source != source || s.failures != fails || s.at > last + kSampleGapMs || v < hi - 1 || v > lo + 1) {
        at = s.at ? s.at : 1; lo = hi = v;
      }
      if (v < lo) lo = v;
      if (v > hi) hi = v;
      last = s.at; seq = s.sequence; fails = s.failures; e = v; source = s.source;
    }
    unsigned from() const { return origin(source); }
  };
  static unsigned origin(engine::Source s) {
    return s == engine::Source::Mhd ? Workspace::FromMhd : s == engine::Source::Bmw ? Workspace::FromBmw : Workspace::FromObd;
  }
  // Where the tank ethanol in use now comes from.
  unsigned origin_now() const {
    return model_.prefs().ethanol_manual ? unsigned(Workspace::ByHand) : origin(ok_source_);
  }
  Run e_run_;   // the engine's answers since its blend last moved: the wait after a fill
  uint64_t e_off_at_ = 0;  // since when the answers have been off the blend before the fill (0 = not)
  double e_ok_ = -1;        // Auto: the blend last accepted as the tank's (-1 = none yet)
  unsigned e_ok_off_ = 0;   // answers in a row away from it
  uint64_t e_ok_seq_ = 0;   // the last answer compared with it
  unsigned e_ok_from_ = Workspace::Unknown;  // the source it came from
  // It has held kBlendSettleMs (or was saved after it had). Until then a
  // reading kSwing off it only starts over: two early answers are enough to
  // plan with, not to call the next ones a swing.
  bool e_ok_firm_ = false;
  // Fuel went in that no Start fill or Fill done accounts for: Auto takes any
  // blend only once it has held kSwingSettleMs, since an unchanged reading may
  // still be the old fuel (review B2-02). Kept until that wait ends.
  bool unlogged_ = false;
  double tank_low_ = -1;                // the lowest settled level since the blend was accepted (-1 = none)
  mutable double saved_tank_low_ = -1;  // that level as last handed to the saved record
  Run c_run_;   // the same, for the blend check after the drive
  // Buttons, max blend, pump stations and the fill being checked (saved).
  Workspace::Extras x_;
  bool check_new_ = false;       // a blend check just finished: say so on the dashboard
  static constexpr uint64_t kSettleMs = 120000;      // blend check: 2 min within 1 point
  static constexpr uint64_t kBlendSettleMs = 30000;  // a new blend after a fill: 30 s within 1 point
  static constexpr uint64_t kLongSettleMs = 120000;  // any steady blend after a fill: 2 min within 1 point
  static constexpr uint64_t kSwingSettleMs = 300000;  // a reading far past the expected blend: 5 min within 1 point
  static constexpr uint64_t kBriefMs = 4000;         // a reading off the accepted blend: at least three answers
  static constexpr double kSensorL = 4.0;            // L: used since a fill, the engine has long been running on it
  static constexpr double kRefillL = 2.0;            // L: a settled rise this big is a refill, not slosh, a slope or a step of the gauge
  static constexpr double kSwing = 4;                // points: that far off is a swing (or another blend), not noise
  static constexpr double kBlendChange = 2;          // points: a planned change the engine's reading must show
  static constexpr uint64_t kSampleGapMs = 5000;     // a longer gap between answers starts a run again
  static constexpr double kGaugeL = 0.5;             // L: how far the car's gauge may be off a fill
  static constexpr double kGaugeMinL = 1.0;          // L: a smaller fill is below what the gauge shows
  // At least kGaugeMinL, compared to the milliliter (as amounts are kept):
  // 16.002 - 15.002 L is 1 L, not 0.99999.
  static bool gauge_sized(double liters) { return llround(liters * 1000.) >= llround(kGaugeMinL * 1000.); }
  // The same for the level's other thresholds: a change of at least
  // kLevelMoved (or kDropL), to the milliliter, whatever the decimals.
  static bool moved_by(double liters) { return llround(liters * 1000.) >= llround(kLevelMoved * 1000.); }
  static bool far_l(double a, double b) { return moved_by(a - b) || moved_by(b - a); }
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
  // The dashboard button and the settings row the knob was on, as built last
  // and as last put on screen (-1, None: not on screen).
  int drawn_dash_focus_ = -1, painted_dash_focus_ = -1;
  unsigned drawn_row_ = None, painted_row_ = None;
  int painted_press_ = -1;  // the fueling button's action on the last presented frame (-1 = none since a press)
  int drawn_press_ = -1;    // its action as last built, not yet presented
  uint32_t painted_amounts_ = 0, drawn_amounts_ = 0;
  uint32_t painted_split_ = 0, drawn_split_ = 0;  // the pump question's amounts as shown (0: not shown)  // the amounts shown with it, the same way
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
  bool edit_shown_ = false;   // a frame showing the open editor was put on screen
  bool e_entered_ = false;    // Ethanol in tank entered by hand after the Fill done
  bool cancelled_ = false;    // the blend is unknown because fuel went in before a Cancel
  uint64_t e_wait_at_ = 0;    // when the wait for the engine's new blend began (0 = not waiting)
  double last_car_l_ = -1;    // the car's last usable level (L)
  uint64_t last_car_at_ = 0;  // when it was read (0 = never)
  me_sample last_ok_e_ = {0., 0, 0u};  // the engine's last good answer
  uint64_t last_ok_fails_ = 0;         // the engine's failure count at that answer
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
  char amounts_[80] = {};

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
      failed_valid_ = false; save_failed_ = false; pending_valid_ = false;
      return NULL;
    }
    // Before Tank size and Max blend are confirmed: nothing is written.
    if (unsaved_setup()) return NULL;
    if (store_blocked_) {
      notice_ = "Changed for now. Saved settings could not be read.";
      memcpy(saved_, record, sizeof saved_); saved_valid_ = true;  // say so once per change
      return notice_;
    }
    // A write that failed is tried again once the settings change, and the
    // same settings a few more times kRetryMs apart (refresh() calls this
    // every second), never on every knob click in between.
    // A write the head unit didn't confirm is retried the same way; what the
    // file holds is unknown meanwhile, so no record counts as on it.
    const bool same_failed = pending_valid_ && !memcmp(record, failed_, sizeof record);
    if (same_failed && (retries_ >= kRetries || now_ < retry_at_)) return save_uncertain_ ? kUncertain : kNotSaved;
    const SettingsStore::Saved result = store_->save(model_);
    save_failed_ = result == SettingsStore::Saved::Failed;
    failed_valid_ = save_failed_;
    save_uncertain_ = result == SettingsStore::Saved::Uncertain;
    pending_valid_ = save_failed_ || save_uncertain_;
    if (pending_valid_) {
      retries_ = same_failed ? retries_ + 1 : 0;
      retry_at_ = now_ + kRetryMs;
      memcpy(failed_, record, sizeof failed_);
    }
    if (save_failed_) notice_ = kNotSaved;
    else if (save_uncertain_) notice_ = kUncertain;
    if (result == SettingsStore::Saved::Ok) {
      memcpy(saved_, record, sizeof saved_); saved_valid_ = true;
      // A retry that worked: an earlier save's warning is no longer true.
      if (dash_notice_ == kNotSaved || dash_notice_ == kUncertain) dash_notice_ = NULL;
      if (notice_ == kNotSaved || notice_ == kUncertain) notice_ = NULL;
    }
    else if (save_uncertain_) saved_valid_ = false;  // the file may hold this record or the one before
    return save_failed_ || save_uncertain_ ? notice_ : NULL;
  }

  // Start fueling: keep the plan on screen as it is now.
  void hold_plan() {
    const me_view v = live_view();  // Max blend applies to what is held
    if (!held_) fix_clear();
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
    // Manual ethanol: a rise of kRefillL or more above the lowest level since it
    // was entered, not settled yet, may be a refill of its own. Its value
    // isn't used until the level settles (and then needs entering again).
    // A sub-liter Fill done whose level is still watched: a rise now could be
    // that fill's, so it can't also be measured as a new one.
    if (tiny_watch_ && !model_.prefs().level_manual) { notice_ = kTinySettling; return; }
    if (v.phase != ME_READY) { notice_ = kNoPlanToHold; return; }
    // A fresh plan from the car's level needs a read that worked just now:
    // not a level kept through a failed read, or one with an old message
    // being screened against it.
    if (!model_.prefs().level_manual && !level_read_now()) { notice_ = kWaitCarLevel; return; }
    // What is held is exactly what was shown (live_view() shows it as kept).
    const me_view kept = as_saved(v);
    if (!actionable(kept)) { notice_ = kNoPlanToHold; return; }
    held_ = true; held_view_ = kept; held_at_ = now_; check_new_ = false; rose_ = false;
    plan_from_ = origin_now(); plan_pumps_ = x_.range[x_.station];
    held_peak_ = kept.remaining;
    painted_plan_ = false;  // a queued second press waits for a frame
    notice_ = "Plan held until Done fueling or Cancel.";
  }

  // The held plan ends without a Fill done. True: fuel went in (or may have),
  // so the level and the blend wait to be known.
  bool release_hold() {
    const bool manual_level = model_.prefs().level_manual;
    const me_view r = me_get_readings(&model_.state, now_);
    const bool rose_while_held = rose();
    // An earlier fill's check can't be told apart from fuel that went
    // in after a drop while this plan was held: it ends.
    if (hold_low_ >= 0 && r.has_level && moved_by(r.remaining - hold_low_)) retire_check();
    // A level read but not yet settled (just after a restart, say) can't
    // show that nothing went in while held: a refill after this Cancel
    // would be credited to that earlier fill, so its check ends (F10).
    // A missing level takes the doubt path below, which sets it aside.
    if (r.has_level && level_read_now() && !level_settled()) retire_check();
    const bool entered = entered_fuel();
    if (entered) rose_ = true;
    held_ = false; fix_clear();
    if (!held_after_ && (!manual_level || entered) &&
        (rose_while_held || level_arriving() || entered || !r.has_level || !level_read_now() || r.capacity_conflict ||
         moved_by(r.remaining - held_view_.remaining))) {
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
      if (!keeps_baseline_) { e_ref_ = held_view_.ethanol; e_ref_from_ = plan_from_; e_alt_ = -1; }
      fill_blend_ = held_view_.ethanol; fill_ref_ = held_view_.remaining;
      e_wait_ = true; mismatch_ = true; cancelled_ = true; level_unsure_ = true; drop_low_ = -1;
      suspend_check(); anchor_engine();
      return true;
    }
    if (held_after_) {
      // A last plan held again and then cancelled: the Fill done before
      // it is still unresolved, so its waits and last plan come back.
      held_after_ = false;
      after_fill_ = true; drop_low_ = -1; e_wait_ = held_e_wait_; mismatch_ = held_mismatch_;
      last_ok_ = !held_moved_; held_moved_ = false;
    }
    return false;
  }

  // The plan on screen: the held one while fueling, else the live one.
  // One corrected mid-fill is the whole fill: what went in plus what is
  // still to add, from the level and blend it started at.
  me_view plan_view() const {
    if (!held_) return live_view();
    return fix_.on ? fixed_view(fix_.flex_in + fix_.flex, fix_.gas_in + fix_.gas) : held_view_;
  }
  me_view fixed_view(double flex, double gas) const {
    me_view v = held_view_;
    v.result.flex = flex; v.result.gas = gas;
    v.input.final_volume = v.remaining + flex + gas;
    v.input.target_pct = correction::blend_after(fix_plan(), flex, gas);
    return as_saved(v);
  }
  correction::Plan fix_plan() const {
    const me_view& h = held_view_;
    const correction::Plan p = {h.remaining, h.ethanol, h.input.gas_pct, h.input.flex_pct, h.input.target_pct,
                                h.input.final_volume, model_.prefs().capacity, double(x_.max_blend)};
    return p;
  }
  void fix_clear() { fix_ = Fix(); fix_unsure_ = false; fix_step_ = FixStep::Off; }
  // The driver entered fuel for this fill (or did, and the record is unclear).
  bool entered_fuel() const { return held_ && (fix_unsure_ || (fix_.on && fix_.flex_in + fix_.gas_in > 0)); }
  void fix_start() {
    if (!held_) { notice_ = kNoPlanToHold; return; }
    if (paused()) { notice_ = paused_text(); return; }
    if (!pumps_known(held_view_)) { notice_ = "This plan's pump blends are unknown."; return; }
    fix_step_ = FixStep::Enter; fix_in_[0] = fix_in_[1] = -1;
    fix_fuels_ = fix_.on ? fix_.fuels : correction::Fuels::Both;
    focus_after_ = AddedFlex;
  }
  void fix_back() {
    if (fix_step_ == FixStep::Choose) { fix_step_ = FixStep::Enter; focus_after_ = FixReview; return; }
    fix_step_ = FixStep::Off; focus_after_ = Correct;
    notice_ = "Correction cancelled. The plan is as it was.";
  }
  // The car's settled level shows clearly more fuel than was entered: a pump
  // was left out. Less says nothing, since the gauge lags while fueling (Fill
  // done still measures the fill). By how much is what amount_matches() allows.
  bool gauge_shows_more(double* added) const {
    const me_view r = me_get_readings(&model_.state, now_);
    if (!level_usable(r) || !level_read_now() || !level_settled()) return false;
    *added = r.remaining - held_view_.remaining;
    const double in = fix_in_[0] + fix_in_[1];
    return *added - in > (in * 0.1 > 2 ? in * 0.1 : 2);
  }
  // The ways to finish from the amounts entered, as they can be shown and pumped.
  // `ranged`: how many were left out because, with the pump ranges, they could
  // end above Max blend.
  correction::Review fix_review(unsigned* ranged = NULL) const {
    correction::Review r = correction::review(fix_plan(), fix_in_[0], fix_in_[1], fix_fuels_);
    double added;
    if (r.problem != correction::Problem::None || gauge_shows_more(&added)) { r.count = 0; return r; }
    unsigned n = 0;
    for (unsigned i = 0; i < r.count; ++i) {
      const correction::Finish f = r.finish[i];
      if (f.kind == correction::Kind::End) {
        if (fix_in_[0] + fix_in_[1] > 0) r.finish[n++] = f;  // nothing went in: that is Cancel held plan
        continue;
      }
      me_view more = {};
      more.result.flex = f.flex; more.result.gas = f.gas;
      if (rounds_to_nothing(more) || !actionable(fixed_view(fix_in_[0] + f.flex, fix_in_[1] + f.gas))) continue;
      if (may_pass_max(fixed_view(fix_in_[0] + f.flex, fix_in_[1] + f.gas), plan_pumps_)) { if (ranged) ++*ranged; continue; }
      r.finish[n++] = f;
    }
    r.count = n;
    return r;
  }
  void fix_apply(correction::Kind kind) {
    if (fix_step_ != FixStep::Choose || !held_) return;
    if (paused()) { notice_ = paused_text(); return; }
    if (level_arriving()) { notice_ = kLevelArriving; return; }
    const correction::Review r = fix_review();
    for (unsigned i = 0; i < r.count; ++i) {
      const correction::Finish& f = r.finish[i];
      if (f.kind != kind) continue;
      fix_clear();
      fix_.on = true; fix_.kind = kind; fix_.fuels = fix_fuels_;
      fix_.flex_in = correction::milli(fix_in_[0]); fix_.gas_in = correction::milli(fix_in_[1]);
      fix_.flex = correction::milli(f.flex); fix_.gas = correction::milli(f.gas);
      held_at_ = now_;  // Fill done waits for a look at the new amounts
      focus_after_ = Filled;
      notice_ = "Correction in use.";
      return;
    }
    notice_ = kAmountsChanged;
  }
  static const char* tenth(double e, char (&out)[32]) { snprintf(out, sizeof out, "E%.1f", e); return out; }
  // The planner's view with Max blend applied to the blend a plan ends at,
  // including one moved by Tolerance: never a plan that ends above it.
  // A ready recipe is shown, checked and held as it is saved (to the
  // milliliter): Start fill never changes the amounts on screen, and a
  // recipe that can't be pumped as kept is never shown as ready.
  // Both amounts show as 0.00 in the units on screen: nothing to pump.
  bool rounds_to_nothing(const me_view& v) const {
    int fx = 0, gx = 0;
    shown_pair(v, &fx, &gx);
    return fx + gx == 0;
  }
  // The two amounts in hundredths of the units on screen, rounded as a pair
  // the way me_format_fuel_volumes shows them.
  void shown_pair(const me_view& v, int* fx, int* gx) const {
    const double unit = model_.gallons() ? Workspace::LitersPerUsGallon : 1;
    const double x = v.result.flex / unit * 100., y = v.result.gas / unit * 100.;
    *fx = int(floor(x)); *gx = int(floor(y));
    const int extra = int(floor(x + y + .5)) - *fx - *gx;
    if (extra == 2) { ++*fx; ++*gx; } else if (extra == 1) { if (x - *fx >= y - *gx) ++*fx; else ++*gx; }
  }
  // Blend uncertainty (off: always None). For a recipe to add, a held plan or
  // a corrected fill: the amounts are the whole fill's.
  BlendRange range_of(const me_view& v, const PumpRange& pumps) const {
    const BlendRange none = {BlendRange::None, 0, 0};
    if (!x_.uncertainty || v.phase != ME_READY || !pumps_known(v)) return none;
    return blend_range(v.remaining, v.ethanol, v.result.flex, v.result.gas, v.input.flex_pct, v.input.gas_pct,
                       v.input.target_pct, pumps);
  }
  bool may_pass_max(const me_view& v, const PumpRange& pumps) const { return range_of(v, pumps).above(x_.max_blend); }
  // live_view() withheld a recipe for that.
  static bool range_over(const me_view& v) { return v.phase == ME_IMPOSSIBLE && v.result.min_pct < -1.5; }
  static bool range_set(const PumpRange& r) { return r.gas_lo >= 0 && r.gas_hi >= 0 && r.flex_lo >= 0 && r.flex_hi >= 0; }
  static const char* range_words(const BlendRange& r, char* out, size_t n) {
    if (r.shown_lo() == r.shown_hi()) snprintf(out, n, "Possible E%d", r.shown_lo());
    else snprintf(out, n, "Possible E%d to E%d", r.shown_lo(), r.shown_hi());
    return out;
  }
  // The Plan page's line about it, and the phone's. NULL = nothing to say.
  const char* range_text(const BlendRange& r) {
    char words[48];
    switch (r.status) {
      case BlendRange::None: return NULL;
      case BlendRange::Unset: return "Possible blend: set pump ranges (Pump fuel page).";
      case BlendRange::Outside: return "A pump is outside its range (Pump fuel page).";
      default: break;
    }
    if (r.above(x_.max_blend)) snprintf(range_line_, sizeof range_line_, "Could reach E%d, above Max blend E%u.", r.shown_hi(), x_.max_blend);
    else snprintf(range_line_, sizeof range_line_, "%s: estimate from your pump ranges.", range_words(r, words, sizeof words));
    return range_line_;
  }
  me_view live_view() const {
    me_view v = capped_view();
    if (v.phase == ME_READY) {
      const me_view kept = as_saved(v);
      v.result.flex = kept.result.flex; v.result.gas = kept.result.gas;
      // The same test Start fill applies to what it keeps (actionable()):
      // Max blend exactly, the display's rounding with the kept drift.
      if (!measurable_saved(kept) || rounds_to_nothing(kept)) {
        v.phase = ME_IMPOSSIBLE; v.result.min_pct = v.result.max_pct = -1;  // too_small(v)
      } else if (!held_ && may_pass_max(kept, x_.range[x_.station])) {
        // With these pump ranges it could end above Max blend: withheld. It
        // counts as too_small() (a target nearby may do), with its high end.
        v.phase = ME_IMPOSSIBLE; v.result.max_pct = range_of(kept, x_.range[x_.station]).hi; v.result.min_pct = -2;
      }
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
    int fx = 0, gx = 0;
    shown_pair(v, &fx, &gx);  // as me_format_fuel_volumes rounds them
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
  // So is one an older build made with inputs this build wouldn't use.
  bool paused() const { return held_ && (hold_unproven() || hold_unconfirmed_ || tank_conflict()); }
  bool tank_conflict() const { return live_view().phase == ME_TANK_CAPACITY_CONFLICT; }
  // Paused only for want of a level since launch (none above Tank size seen).
  bool paused_for_level() const { return held_ && hold_unconfirmed_ && !hold_unproven() && !tank_conflict(); }
  const char* paused_text() const {
    return hold_unproven() ? old_plan_text() : paused_for_level() ? kPausedNoLevel : kTooMuchFuel;
  }
  // The held or last plan's ethanol is one a recipe may use: MHD's, or
  // entered by hand. 0.5.0-beta.1 to beta.5 also used the engine's own value,
  // and records before MEWE don't say whose it was.
  bool plan_ethanol_ok() const { return plan_from_ == Workspace::FromMhd || plan_from_ == Workspace::ByHand; }
  // A held plan saved by an older build, made before its inputs had to be
  // confirmed: kept, but only as a record. No amounts, Fill done or correction
  // until they are; one confirmed at another value ends it, and an ethanol
  // value that can't be confirmed leaves only Cancel. This build never holds
  // such a plan itself.
  bool hold_unproven() const { return held_ && (!plan_ethanol_ok() || setup_pending() || pumps_pending()); }
  static bool confirms_plan(unsigned id) { return id == Capacity || id == MaxBlend || id == Gas || id == Flex; }
  const char* old_plan_text() const {
    return !plan_ethanol_ok() ? kOldPlanEthanol : setup_pending() ? kOldPlanTank : kOldPlanPumps;
  }
  static bool is_old_plan_text(const char* t) { return t == kOldPlanEthanol || t == kOldPlanTank || t == kOldPlanPumps; }
  // After Fill done with the car's level: no new plan until it reports a new level.
  // Nor while the car reports more fuel than the last fill measured, not
  // settled yet: that may be more of the fill, changing its amount and blend.
  bool reviewing() const { return review_ && !model_.prefs().level_manual; }
  bool awaiting_level() const {
    return (after_fill_ || e_wait_ || level_unsure_ || rise_seen_ || unlogged_rise() || reviewing() || setup_pending() ||
            pumps_pending() || own_unused() || blend_unproven()) && !held_;
  }
  // Auto: the engine answers with its own ethanol value, not MHD's. It is
  // shown, but no recipe is made from it: an engine without a working ethanol
  // sensor can report a fixed, wrong number, however steady. The driver
  // enters the tank's blend with Manual instead.
  bool own_unused() const {
    return engine_ && !model_.prefs().ethanol_manual && own_value() && me_get_readings(&model_.state, now_).has_ethanol;
  }
  // Auto: the reading on screen isn't known to be the tank's blend yet. One
  // odd answer must never make a recipe (review B2-01): there is no accepted
  // blend from this source yet (two answers in a row that agree give one: the
  // tank is stable before a fill, so the owner wants no longer wait here),
  // or the reading is off it and hasn't been repeated for kBriefMs. One kSwing
  // or more off it that repeats starts watch_swing()'s wait instead.
  bool blend_unproven() const {
    if (!engine_ || model_.prefs().ethanol_manual || held_) return false;
    const me_view r = me_get_readings(&model_.state, now_);
    if (!r.has_ethanol) return false;  // nothing to plan with anyway
    if (e_ok_ < 0 || e_ok_from_ != origin(ok_source_)) return true;
    if (!far(r.ethanol, e_ok_, kBlendChange)) return false;
    return !(e_run_.fresh(now_) && e_run_.span() >= kBriefMs);
  }
  // Until the fill is known, the last plan stays on screen. Start fill holds
  // it again (a Start and Done pressed by mistake, or a fill that never
  // started) only while the car still reports the level it was planned on,
  // within Tank size, and the plan is within Max blend.
  bool last_shown() const {
    return last_ok_ && !may_pass_max(last_view_, plan_pumps_) && after_fill_ && !held_ && !model_.prefs().level_manual && actionable(last_view_);
  }
  // Nor once the car has reported more fuel since the plan was held: a dip
  // or a gap after that is no proof that none went in.
  // With the engine's blend, it must also read the plan's blend now: a
  // missing reading can't show the tank is unchanged.
  bool resumable() const {
    if (!last_shown() || setup_pending() || pumps_pending() || !plan_ethanol_ok() || own_unused() || rose() || start_rise() ||
        blend_moved_from(last_view_.ethanol)) return false;
    const me_view r = me_get_readings(&model_.state, now_);
    if (!model_.prefs().ethanol_manual && !(r.has_ethanol && !far(r.ethanol, last_view_.ethanol, 1))) return false;
    return level_usable(r) && level_read_now() && !far_l(r.remaining, fill_ref_);
  }
  // The level the planner has is backed by a read that worked just now: not
  // one kept through a failed read, and not with an old message being
  // screened against it. Only such a level can show what a fill did.
  bool level_read_now() const { return !missing_since_ && !replay_since_ && !jump_since_; }
  // The car reported a level at least kLevelMoved above the one the plan was
  // held on, at any time since (while held, or after Fill done).
  bool rose() const { return rose_ || entered_fuel(); }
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
  bool actionable(const me_view& v) const {
    return pumps_known(v) && within_max(v) && measurable_saved(v) && !rounds_to_nothing(v);
  }
  const char* drop_reason_ = kOverMaxDropped;
  const char* why_not_actionable(const me_view& v) const {
    if (!pumps_known(v)) return "Saved plan released: pump blends unknown.";
    if (!within_max(v)) return kOverMaxDropped;
    return "Saved plan released: can't pump as shown.";
  }
  void drop_plans_over_max() {
    bool dropped = false;
    if (held_ && !actionable(held_view_)) drop_reason_ = why_not_actionable(held_view_);
    else if (last_ok_ && !actionable(last_view_)) drop_reason_ = why_not_actionable(last_view_);
    if (held_ && !actionable(held_view_)) {
      rose_ = rose();
      held_ = false; dropped = true; fix_clear();
      if (rose_ && !held_after_) {
        // Its recipe can't be trusted, but the fuel reported while it was
        // held stays: as after a Cancel with fuel in, the amount and the
        // blend wait to be known.
        keep_auto_baseline();
        if (!keeps_baseline_) { e_ref_ = held_view_.ethanol; e_ref_from_ = plan_from_; e_alt_ = -1; }
        fill_blend_ = held_view_.ethanol; fill_ref_ = held_view_.remaining;
        e_wait_ = true; mismatch_ = true; cancelled_ = true; level_unsure_ = true; drop_low_ = -1;
        suspend_check(); anchor_engine();
      }
      if (held_after_) {
        held_after_ = false;
        after_fill_ = true; drop_low_ = -1; e_wait_ = held_e_wait_; mismatch_ = held_mismatch_;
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
  void setup_reason(const char** what, const char** detail) const {
    const bool both = cap_confirmed_ == max_confirmed_;
    *what = both ? "Confirm tank" : cap_confirmed_ ? "Confirm Max blend" : "Confirm Tank size";
    *detail = both ? "Tank size, Max blend" : "On the Tank page";
  }
  void pump_reason(const char** what, const char** detail) const {
    *what = !(pumps_ok_ & pump_bits(x_.station)) ? "Confirm pumps" :
            pumps_ok_ & pump_bit(x_.station, false) ? "Confirm flex pump" : "Confirm gas pump";
    *detail = "On the Pump fuel page";
  }
  // What an older build's held plan waits for (hold_unproven()).
  void old_plan_reason(const char** what, const char** detail) const {
    if (!plan_ethanol_ok()) { *what = "Cancel old plan"; *detail = "On the Plan page"; }
    else if (setup_pending()) setup_reason(what, detail);
    else pump_reason(what, detail);
  }
  // What the wait after Fill done needs next, for the ADD FUEL panel and footer.
  void awaiting_reason(const char** what, const char** detail, const char** footer) const {
    const me_prefs& p = model_.prefs();
    // A level that can't be confirmed comes first: whatever is waited for,
    // it waits on a level the app can trust (or one entered by hand).
    if (setup_pending()) {
      setup_reason(what, detail); *footer = confirm_text();
    } else if (reviewing()) {
      *what = "Checking fuel level"; *detail = "Reading not confirmed"; *footer = kReviewing;
    } else if (after_fill_) {
      *what = p.level_manual ? "Enter fuel in tank" : "Waiting for fuel";
      *detail = p.level_manual ? "After the fill: Tank page" : "Or press No fuel";
      *footer = p.level_manual ? kEnterLevel : kAwaitingLevel;
    } else if (level_unsure_) {
      *what = p.level_manual ? "Enter fuel in tank" : "Waiting for fuel";
      *detail = p.level_manual ? "On the Tank page" : "Or press No fuel";
      *footer = p.level_manual ? kEnterLevel : kAwaitingLevel;
    } else if (rise_seen_) {
      *what = "Waiting for fuel"; *detail = "Level still settling"; *footer = kRiseSettling;
    } else if (unlogged_rise()) {
      *what = "Fuel level rose"; *detail = "Level still settling"; *footer = kUnloggedRise;
    } else if (asking_split()) {
      *what = split_about() ? "Pumped about this?" : "Pumped as shown?"; *detail = split_text(); *footer = kAskSplit;
    } else if (own_unused()) {
      *what = "Enter ethanol"; *detail = "Set Manual on Tank page"; *footer = kNotMhd;
    } else if (!e_wait_ && pumps_pending()) {
      pump_reason(what, detail); *footer = pump_text();
    } else if (!e_wait_ && blend_unproven()) {
      *what = "Waiting for ethanol"; *detail = "Until E% holds steady"; *footer = kAwaitingSteady;
    } else {
      *what = p.ethanol_manual ? "Enter ethanol" : "Waiting for ethanol";
      *detail = p.ethanol_manual ? "After the fill: Tank page" : expects_change() ? "Drive, or set Manual" : "Until E% holds steady";
      *footer = mismatch_ ? (cancelled_ ? kCancelledFuel : unlogged_ && !p.ethanol_manual ? kAddedSince : kMismatch) : p.ethanol_manual ? kEnterEthanol : expects_change() ? kAwaitingBlend : kAwaitingSteady;
    }
  }
  bool is_awaiting_text(const char* t) const {
    return t == kAwaitingLevel || t == kEnterLevel || t == kEnterEthanol || t == kAwaitingBlend || t == kAwaitingSteady || t == kAskSplit || t == kRiseSettling ||
           t == kMismatch || t == kCancelledFuel || t == kFillPending || t == kNotMhd || is_confirm_text(t) || is_pump_text(t);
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
           id == Remaining || id == LevelSource || id == MaxBlend || id == Station || id == UseSuggest ||
           id == Uncertainty || range_row(id);
  }

  void refresh() {
    const uint64_t t = clock_();
    if (t > now_) now_ = t;
    poll_car();
    poll_engine();
    settle();
    track_level();
    track_engine();
    // A restored hold counts again once the car reports a level, read just
    // now, within Tank size (or the level is entered by hand).
    if (hold_unconfirmed_) {
      const me_view r = me_get_readings(&model_.state, now_);
      if (!held_ || model_.prefs().level_manual || (level_usable(r) && level_read_now())) hold_unconfirmed_ = false;
    }
    if (!e_wait_) e_wait_at_ = 0;
    else if (!e_wait_at_) e_wait_at_ = now_ ? now_ : 1;
    settle_start();
    watch_fill();
    watch_swing();
    watch_unlogged();
    // A wait that has passed no longer says so (the dashboard's footer too).
    if (passed(notice_)) notice_ = NULL;
    if (passed(dash_notice_)) dash_notice_ = NULL;
    // A plan held: the lowest level meanwhile (a drop and refill during it).
    if (!held_) hold_low_ = -1;
    else {
      const me_view hr = me_get_readings(&model_.state, now_);
      // A settled rise above the held low is fuel going in, even if the level
      // later falls back or stays below where the plan started (review F1,
      // F3): the blend in the tank is no longer the one entered or measured,
      // and an earlier fill's check can't be told apart from it. Kept across
      // a restart: Rose is saved, and the check ends in the History now.
      if (level_usable(hr) && level_read_now() && hold_low_ >= 0 && level_settled() &&
          moved_by(hr.remaining - hold_low_)) {
        rose_ = true;
        retire_check();
      }
      if (level_usable(hr) && level_read_now() && (hold_low_ < 0 || hr.remaining < hold_low_)) hold_low_ = hr.remaining;
    }
    check_tick();
    // A restart keeps where the fill is, including an amount corrected since:
    // persist() writes only what differs from the record on the head unit.
    if (store_) persist();
  }

  // What a message waits for (or asks for) has come, also when the knob
  // wasn't touched since.
  bool passed(const char* t) const {
    if (!t) return false;
    const me_view r = me_get_readings(&model_.state, now_);
    return t == kUnloggedRise ? !unlogged_rise() :
           t == kReviewing ? !reviewing() :
           t == kAddedSince || t == kWaitBlend || t == kLessWait || t == kMoreWait || t == kUsedWait ? !e_wait_ :
           t == kLessEnter || t == kMoreEnter || t == kUsedEnter || t == kUsedSince || t == kRoseEnter || t == kRoseOffEnter ? r.has_ethanol :
           t == kLevelSettling ? model_.prefs().level_manual || (level_settled() && !rise_seen_) :
           t == kWaitCarLevel ? r.has_level && level_read_now() :
           t == kNoFuelAgain && !can_say_no_fuel();
  }

  // A fill History is still checking keeps being measured: more fuel
  // settling after the blend wait ended is still that fill.
  void watch_fill() {
    if (after_fill_ || e_wait_ || level_unsure_ || (held_ && held_after_) || fill_open() || rise_seen_ || tiny_watch_ ||
        short_fill_ || yes_watch_ || x_.check == 1 || x_.check == 2) settle_fill();
  }

  // The fueling state as saved, and restored at launch: the held plan or
  // the last plan, and the waits after a fill.
  // The level saved for a restart moves in steps of kLowStep, kept at or
  // below the tracked low (never above it, so a refill of kRefillL or more
  // is never hidden), so slow use alone saves once per kLowStep, not per
  // sample.
  double saved_low() const {
    const me_prefs& p = model_.prefs();
    // After Fill done: the lowest level once fuel was used before the fill
    // was seen (so a restart doesn't take a later refill as that fill).
    // Auto with a check waiting: that fill's low; otherwise the low since the
    // Manual value (entered, or kept while Auto is on) was last confirmed.
    const bool checking = x_.check == 1 || x_.check == 2;
    double low = after_fill_ ? drop_low_ : (!p.ethanol_manual && checking) ? closed_low_ : unlogged_low_;
    // After a Cancel with the amount in doubt: the same lowest level.
    if (level_unsure_ && !after_fill_ && drop_low_ >= 0 && (low < 0 || drop_low_ < low)) low = drop_low_;
    // A lower reading not confirmed yet is saved too: a restart can't confirm
    // it, and without it a refill from there could stay under a step (review F4).
    if (!after_fill_ && !(!p.ethanol_manual && checking) && unlogged_low_ >= 0 && prov_low_ >= 0 && prov_low_ < low) low = prov_low_;
    // A plan held meanwhile: its low too (Cancel compares with it, so a drop
    // and refill while held is never taken as the earlier fill's).
    if (!after_fill_ && !p.ethanol_manual && checking && held_ && hold_low_ >= 0 && (low < 0 || hold_low_ < low)) low = hold_low_;
    // Manual ethanol just entered: the save it makes already carries the
    // current reading (the next refresh would only save it again).
    const bool has_value = p.ethanol_manual ? model_.state.manual_ethanol_set != 0 : (has_fallback_ && !manual_stale_ && !checking);
    if (!after_fill_ && !p.level_manual && unlogged_low_ < 0 && has_value && !unlogged_blocked()) {
      const me_view r = me_get_readings(&model_.state, now_);
      if (level_usable(r) && level_read_now() && (low < 0 || r.remaining < low)) low = r.remaining;
    }
    if (low < 0) { saved_low_ = -1; return -1; }
    if (saved_low_ < 0 || low < saved_low_ || low - saved_low_ > kLowStep)
      saved_low_ = low > kLowStep ? low - kLowStep : 0;
    return saved_low_;
  }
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
    m.flags2 = (manual_stale_ ? F::ManualStale : 0) | (stale_wait_ ? F::StaleWait : 0) | (fill_open_ ? F::FillOpen : 0) |
               (owed_.valid ? F::Owed : 0) | (owed_.valid && owed_.mismatch ? F::OwedMismatch : 0) |
               (yes_watch_ ? F::YesWatch : 0) | (rise_seen_ ? F::RiseSeen : 0) | (short_fill_ ? F::ShortFill : 0) |
               (tiny_watch_ ? F::TinyWatch : 0) | (legacy_pending_ ? F::LegacyPending : 0) |
               (held_ && gauge_sized(held_peak_ - held_view_.remaining) ? F::HeldRise : 0);
    if (model_.state.manual_remaining_set) { m.flags |= F::ManualLevel; m.manual_level = model_.state.manual_remaining; }
    // The fill's reference stays while History still checks it, too.
    if (af || ew || level_unsure_ || auto_pending_ || ask_split_ || fill_open_ || x_.check == 2) {
      m.fill_ref = fill_ref_; m.fill_added = fill_added_; m.fill_blend = fill_blend_; m.e_ref = e_ref_;
    }
    if (owed_.valid) {
      m.owed_ref = owed_.ref; m.owed_added = owed_.added; m.owed_blend = owed_.blend; m.owed_eref = owed_.eref;
      m.owed_ealt = owed_.ealt;
    }
    m.e_alt = e_alt_;
    if (held_ || last_ok_) {
      const me_view& v = held_ ? held_view_ : last_view_;
      m.plan_range = plan_pumps_;
      m.plan_remaining = v.remaining; m.plan_final = v.input.final_volume; m.plan_target = v.input.target_pct;
      m.plan_ethanol = v.ethanol; m.plan_flex = v.result.flex; m.plan_gas = v.result.gas;
      if (pumps_known(v)) { m.plan_gas_pct = v.input.gas_pct; m.plan_flex_pct = v.input.flex_pct; }
    }
    // The lowest settled level tracked (Manual ethanol: since its value was
    // entered; Auto: since a checked fill closed), so a restart can tell a
    // refill from an unchanged tank.
    m.low = saved_low();
    m.tank_confirmed = cap_confirmed_; m.max_confirmed = max_confirmed_;
    m.pumps_confirmed = pumps_ok_;
    m.unlogged = unlogged_;
    m.e_ref_from = m.e_ref > 0 || m.fill_ref > 0 ? e_ref_from_ : unsigned(Workspace::Unknown);
    m.owed_from = owed_.valid ? owed_.from : unsigned(Workspace::Unknown);
    m.plan_from = held_ || last_ok_ ? plan_from_ : unsigned(Workspace::Unknown);
    if (e_ok_ >= 0 && e_ok_firm_ && !model_.prefs().ethanol_manual) { m.settled = e_ok_; m.settled_from = e_ok_from_; }
    m.settled_low = saved_tank_low();
    if (held_ && (fix_.on || fix_unsure_)) {
      m.fix = fix_unsure_ ? unsigned(F::FixUnsure) : F::FixOn | unsigned(fix_.kind) << F::FixKindShift | unsigned(fix_.fuels) << F::FixFuelsShift;
      if (fix_.on) { m.fix_flex_in = fix_.flex_in; m.fix_gas_in = fix_.gas_in; m.fix_flex = fix_.flex; m.fix_gas = fix_.gas; }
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
  // Records from before MEWE don't say where an ethanol value came from.
  // Builds up to 0.4.0-beta.13 (MEWC) read only MHD's from the engine. MEWD
  // was also written by 0.5.0-beta.2, which could use another value: unknown,
  // so a fill it was still checking ends unchecked, and its pump estimate goes.
  void assume_origins(const Workspace::FillMemo& m) {
    const unsigned from = m.v13 ? Workspace::Unknown : Workspace::FromMhd;
    x_.check_from = x_.prev_from = from;
    if (m.v13) x_.suggest_flex = x_.prev_suggest = -1;
    e_ref_from_ = model_.prefs().ethanol_manual ? unsigned(Workspace::ByHand) : from;
    owed_.from = plan_from_ = e_ref_from_;
  }
  // The correction saved with a held plan. One that no longer adds up with
  // that plan and this tank is not used: the amounts are asked for again.
  void restore_fix(const Workspace::FillMemo& m) {
    typedef Workspace::FillMemo F;
    fix_clear();
    if (!m.fix) return;
    const double sum = m.fix_flex_in + m.fix_gas_in + m.fix_flex + m.fix_gas;
    const unsigned kind = (m.fix >> F::FixKindShift) & 3u;
    fix_.on = true; fix_.kind = static_cast<correction::Kind>(kind);
    fix_.fuels = static_cast<correction::Fuels>((m.fix >> F::FixFuelsShift) & 3u);
    fix_.flex_in = m.fix_flex_in; fix_.gas_in = m.fix_gas_in; fix_.flex = m.fix_flex; fix_.gas = m.fix_gas;
    const bool end = fix_.kind == correction::Kind::End;
    if ((m.fix & F::FixUnsure) || !pumps_known(held_view_) || held_view_.remaining + sum > model_.prefs().capacity + 0.02 ||
        (end ? m.fix_flex + m.fix_gas > 0 || !(sum > 0) : !(m.fix_flex + m.fix_gas > 0) || !within_max(plan_view()))) {
      fix_clear(); fix_unsure_ = true;
    }
  }
  void restore_fill(const Workspace::FillMemo& m) {
    typedef Workspace::FillMemo F;
    if (m.v14) {
      e_ref_from_ = m.e_ref_from; owed_.from = m.owed_from; plan_from_ = m.plan_from;
      unlogged_ = m.unlogged;
      // The engine's blend accepted before closing, and the lowest level
      // since: a different blend, or more fuel, isn't taken as settled.
      if (!model_.prefs().ethanol_manual && m.settled >= 0) { e_ok_ = m.settled; e_ok_from_ = m.settled_from; e_ok_firm_ = true; }
      tank_low_ = saved_tank_low_ = m.settled_low;
    }
    if (m.flags & F::ManualLevel) me_manual(&model_.state, 0, m.manual_level);
    // MEW9's state; an older record had no such flags: History's newest fill
    // with a measured amount was treated as the one still open.
    stale_wait_ = (m.flags2 & F::StaleWait) != 0;
    // A record from an older build: only a fill History is still checking,
    // or one whose pump question is open, is still being measured; a
    // recorded volume alone never reopens a finished entry.
    if (m.v10) fill_open_ = (m.flags2 & F::FillOpen) != 0;
    else {
      const me_prefs& hp = model_.prefs();
      const bool checking = x_.check == 2 && hp.history_count && hp.history[0].status == ME_FILL_MATCHED;
      // So is one whose Yes or short fill is still watched (MEW9's flags).
      fill_open_ = x_.observed[0] >= 0 && (checking || (m.flags & F::AskSplit) != 0 ||
                                           (m.flags2 & (F::YesWatch | F::ShortFill)) != 0);
    }
    yes_watch_ = (m.flags2 & F::YesWatch) != 0; yes_at_ = now_;
    rise_seen_ = (m.flags2 & F::RiseSeen) != 0;
    short_fill_ = (m.flags2 & F::ShortFill) != 0;
    tiny_watch_ = (m.flags2 & F::TinyWatch) != 0; tiny_at_ = now_;
    owed_.valid = (m.flags2 & F::Owed) != 0;
    if (owed_.valid) {
      owed_.mismatch = (m.flags2 & F::OwedMismatch) != 0;
      owed_.ref = m.owed_ref; owed_.added = m.owed_added; owed_.blend = m.owed_blend; owed_.eref = m.owed_eref;
      owed_.ealt = m.owed_ealt;
    }
    e_alt_ = m.e_alt;
    // An older build's record with a blend the engine hasn't confirmed yet
    // doesn't hold every blend the engine may still read: Auto then waits
    // for the plan's blend or a long steady one, never a nearby old one.
    // Saved as such (MEWB) until that wait ends, also across restarts.
    if (!m.v10 && (m.flags & (F::AutoPending | F::EthanolWait | F::AfterFill))) legacy_pending_ = true;
    if (m.flags2 & F::LegacyPending) legacy_pending_ = true;
    // A record from 0.4.0-beta.10 to beta.12 (MEWA, MEWB) can't say whether a
    // pending blend came from an older build's: such a wait takes the
    // stricter rule too.
    if (m.v10 && !m.v12 && (m.flags & (F::AutoPending | F::EthanolWait | F::AfterFill))) legacy_pending_ = true;
    // Nor did they close a fill History verified: a verified entry stays closed.
    if (!m.v12 && fill_open_) {
      const me_prefs& hp = model_.prefs();
      if (hp.history_count && hp.history[0].status == ME_FILL_VERIFIED && !(m.flags2 & F::YesWatch)) fill_open_ = false;
    }
    // The lowest level since a closed fill isn't saved: after a restart, a
    // drop found then means it's unknown whether a refill came in between.
    low_unknown_ = true;
    legacy_low_ = !m.v13;
    if (m.v13 && m.low >= 0) {
      saved_low_ = m.low;  // already a step below what was tracked: not lowered again
      if (m.flags & (F::AfterFill | F::LevelUnsure)) drop_low_ = m.low;
      if (!(m.flags & F::AfterFill)) {
        if (model_.prefs().ethanol_manual || !(x_.check == 1 || x_.check == 2)) { unlogged_low_ = m.low; low_restored_ = true; prov_low_ = -1; }
        else {
          closed_low_ = m.low; low_unknown_ = false;
          if (m.flags & F::Held) hold_low_ = m.low;  // the held plan's low (Cancel compares with it)
        }
      }
    }
    // A held plan saved without its low (0.4.0-beta.16 and earlier left it
    // out): whether fuel went in while it was held is unknown, so an earlier
    // fill's check ends now, unverified; History and settings stay (review F5).
    if ((m.flags & F::Held) && !(m.v13 && m.low >= 0)) retire_check();
    // The fill's reference, whatever else is restored (zero when not saved).
    fill_ref_ = m.fill_ref; fill_added_ = m.fill_added; fill_blend_ = m.fill_blend; e_ref_ = m.e_ref;
    plan_pumps_ = m.plan_range;
    me_view v = {};
    v.phase = ME_READY; v.has_ethanol = 1; v.has_level = 1;
    v.remaining = m.plan_remaining; v.ethanol = m.plan_ethanol;
    v.input.final_volume = m.plan_final; v.input.target_pct = m.plan_target;
    v.result.flex = m.plan_flex; v.result.gas = m.plan_gas;
    v.input.gas_pct = m.plan_gas_pct; v.input.flex_pct = m.plan_flex_pct;  // -1: unknown (before MEW8)
    if (m.flags & F::Held) {
      held_ = true; held_view_ = v; held_at_ = now_; held_peak_ = v.remaining;
      // A rise the gauge could see while it was held is kept: Done measures it.
      if (m.flags2 & F::HeldRise) held_peak_ = v.remaining + kGaugeMinL;
      // An older record has only Rose (a rise of 0.5 L or more): taken as one
      // the gauge could see, so Done measures the fill.
      if (!m.v12 && (m.flags & F::Rose)) held_peak_ = v.remaining + kGaugeMinL;
      // A pause for more fuel than Tank size isn't saved: the restored hold
      // stays paused until the car reports a level within Tank size.
      hold_unconfirmed_ = !model_.prefs().level_manual;
      rose_ = (m.flags & F::Rose) != 0;
      restore_fix(m);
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
    // While the car's level says more than Tank size, that stays in mind
    // until a level the planner took clears it: an outage doesn't.
    {
      const me_view r = me_get_readings(&model_.state, now_);
      if (r.capacity_conflict) conflict_latched_ = true;
      else if (car_seen_ && car_ok_ && !car_pending_ && r.has_level && r.from_idrive) conflict_latched_ = false;
    }
    // Screening an old or ambiguous message needs it seen without a break:
    // two looks far apart are not ten seconds of it standing.
    if (replay_since_ && now_ - replay_last_ > kReplayGapMs) replay_since_ = 0;
    if (jump_since_ && now_ - jump_last_ > kReplayGapMs) jump_since_ = 0;
    if (!feed_->read(text, sizeof text, &sequence)) {
      // No value at all (the car's fuel file is gone): after 2 s without one,
      // drop the old level instead of letting it count for up to 15 s. A
      // moment's gap while the file is rewritten doesn't count.
      replay_since_ = 0; jump_since_ = 0;  // an old message must stay in place without a break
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
    watch_stream(sequence, text_hash(text));
    // (replay_since_ is cleared below by any read that isn't the replay:
    // the old message must stay in place kReplayMs without a break.)
    bool changed = !car_seen_ || sequence != car_seq_ || strcmp(text, car_text_) != 0;
    const bool fresh_msg = changed;
    bool replay = false, jumped = false;
    // The messages seen before an outage still count: one of them coming
    // back after it is screened like any other replay.
    // So is one seen before at a higher sequence (an older stream's, after
    // Manager started over): having been seen makes it old, not its number.
    if (changed && seen_n_ && (sequence < car_seq_ || was_seen(sequence, text_hash(text)))) {
      // An older message seen again (a lower sequence, a text already seen
      // at it) is not a new feed session: it never hides a newer value
      // until it has stayed in place for kReplayMs. A lower sequence with
      // new content is Manager starting over, and counts at once.
      const uint32_t h = text_hash(text);
      if (was_seen(sequence, h)) {
        replay = true;
        if (!replay_since_ || replay_new_ || replay_seq_ != sequence || replay_hash_ != h) {
          replay_since_ = now_ ? now_ : 1; replay_seq_ = sequence; replay_hash_ = h; replay_new_ = false;
        }
        replay_last_ = now_;
        if (now_ - replay_since_ < kReplayMs) changed = false;
      }
    }
    // While the car's level says more fuel than the tank holds, a message
    // whose generation is ambiguous (a lower sequence not remembered, or one
    // no higher than any seen before Manager started over) must stay in
    // place kReplayMs before it can clear that: it may be an old one.
    // A new generation (Manager starting over) sends new content with
    // advancing sequences: those count once they have run on for kReplayMs,
    // without each having to stand still that long.
    // The same for any such message, conflict or not: an old one no longer
    // remembered must never replace a newer level at once.
    // After Manager started over, a jump into the old stream's sequences
    // (not the next one of the new stream) may be one of its messages no
    // longer remembered: it too must stand kReplayMs.
    if (changed && !replay && (car_seen_ || seen_n_) && (sequence < car_seq_ || sequence <= max_seq_)) {
      const uint32_t h = text_hash(text);
      replay = true;
      const bool advancing = replay_since_ && replay_new_ && sequence > replay_seq_;
      if (!replay_since_ || !(advancing || (replay_new_ && replay_seq_ == sequence && replay_hash_ == h))) {
        replay_since_ = now_ ? now_ : 1;
      }
      replay_seq_ = sequence; replay_hash_ = h; replay_new_ = true;
      replay_last_ = now_;
      if (now_ - replay_since_ < kReplayMs) changed = false;
    }
    if (!replay) replay_since_ = 0;
    // After Manager started over, a sequence number can't tell an old
    // message from a new one: a level that contradicts the one in use (moved
    // kLevelMoved or more) counts only once new messages agreeing with it
    // (within kSettleBand) have spanned kReplayMs. Levels that agree
    // with it count at once, whatever gaps there are in the numbers.
    if (changed && !replay && restarted_ && car_ok_) {
      double l = 0;
      if (me_parse_fuel_liters(text, &l) && l > 0 && l <= 150 && far_l(l, last_car_l_)) {
        jumped = true;
        const uint32_t h = text_hash(text);
        // Messages agreeing with it (any sequence: neither a number nor a
        // count of messages says which stream sent them) keep its time
        // running; it counts once that has reached kReplayMs.
        // Rereading the same message is no evidence at all: only a new
        // message (another number or text) agreeing with it moves its time on.
        const bool agrees = jump_since_ && llround(fabs(l - jump_l_) * 1000.) <= llround(kSettleBand * 1000.);
        if (!agrees) { jump_since_ = now_ ? now_ : 1; jump_l_ = l; jump_new_ = jump_since_; }
        else if (sequence != jump_seq_ || h != jump_hash_) jump_new_ = now_;
        jump_seq_ = sequence; jump_hash_ = h;
        jump_last_ = now_;
        if (jump_new_ - jump_since_ < kReplayMs) { changed = false; replay = true; }
        else jump_since_ = 0;
      } else jump_since_ = 0;
    } else if (changed) jump_since_ = 0;
    // Whatever path screened it (an old message seen again, a sequence that
    // can't be placed, a jump after Manager started over): a level that
    // contradicts the one in use is under review, and neither level is
    // planned with. Neither a count of messages, nor a few seconds, nor a
    // higher number proves which run of Manager sent one (its line carries no
    // session mark, and an older run may have counted past what was seen). A
    // level that agrees with the one in use again settles it, or the feed
    // running on for kStreamMs (watch_stream()), or the driver setting Fuel
    // level to Manual and entering it.
    {
      double l = 0;
      const bool parsed = fresh_msg && me_parse_fuel_liters(text, &l) && l > 0 && l <= 150;
      if (parsed && last_car_l_ > 0 && !far_l(l, last_car_l_)) review_ = false;
      if (parsed && (replay || jumped) && last_car_l_ > 0 && far_l(l, last_car_l_)) {
        changed = false; review_ = true;
      }
    }
    if (changed) {
      review_ = false;
      replay_since_ = 0;
      car_seen_ = true; car_seq_ = sequence;
      // New content at a lower sequence that has run on kReplayMs is Manager
      // starting over: its sequences are the ones to compare with from now on,
      // so its next values count at once (during a conflict, each still waits).
      if (sequence > max_seq_ && old_ceiling_ && sequence > old_ceiling_) { old_n_ = 0; old_ceiling_ = 0; restarted_ = false; }  // past the old stream
      if (sequence <= max_seq_ && replay && replay_new_ && !conflict_latched_) {
        // A new stream: the old one's messages stay known, so one of them
        // seen again is screened like any replay however many new ones came.
        memcpy(old_seen_, seen_, sizeof seen_); old_n_ = seen_n_;
        restarted_ = true;
        if (max_seq_ > old_ceiling_ || !old_ceiling_) old_ceiling_ = max_seq_;
      }
      if (sequence > max_seq_ || (replay && replay_new_ && !conflict_latched_)) max_seq_ = sequence;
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

  // Each read of the car's level: whether its feed started over, and since
  // then has run on long enough (see kStreamMs). Only time the level was
  // looked at counts, in one go or in several.
  void watch_stream(uint64_t sequence, uint32_t hash) {
    const uint64_t since = now_ - read_at_;
    if (read_at_ && (sequence < read_seq_ || (sequence == read_seq_ && hash != read_hash_))) { started_over_ = true; stream_ms_ = 0; }
    else if (started_over_ && since <= kReplayGapMs) stream_ms_ += since;
    read_seq_ = sequence; read_hash_ = hash; read_at_ = now_ ? now_ : 1;
    if (!started_over_ || stream_ms_ < kStreamMs) return;
    started_over_ = false; restarted_ = false;
    seen_n_ = old_n_ = 0;
    car_seq_ = max_seq_ = old_ceiling_ = 0;
  }

  static uint32_t text_hash(const char* t) {
    uint32_t h = 2166136261u;
    for (; *t; ++t) { h ^= static_cast<unsigned char>(*t); h *= 16777619u; }
    return h;
  }
  bool was_seen(uint64_t seq, uint32_t h) const {
    for (unsigned i = 0; i < seen_n_; ++i) if (seen_[i].seq == seq && seen_[i].hash == h) return true;
    for (unsigned i = 0; i < old_n_; ++i) if (old_seen_[i].seq == seq && old_seen_[i].hash == h) return true;
    return false;
  }
  void note_seen(uint64_t seq, uint32_t h) {
    if (was_seen(seq, h)) return;
    const unsigned n = sizeof seen_ / sizeof *seen_;
    if (seen_n_ < n) ++seen_n_;
    memmove(seen_ + 1, seen_, (seen_n_ - 1) * sizeof *seen_);
    seen_[0].seq = seq; seen_[0].hash = h;
  }

  // Manual's value while Auto is in use (or, stale, only the editor's start).
  void keep_fallback(double pct) {
    has_fallback_ = true; fallback_ = pct;
    model_.set_fallback_ethanol(pct);  // saved with ManualStale when it is from before a fill
  }
  // A fill (or fuel that went in) since Manual's value was entered: the
  // value is from before it, so it is only where the editor starts.
  // The fuel level's source changed with an earlier fill still being
  // checked or asked about: levels from the new source can't be compared
  // with the ones that fill was measured on, so nothing more is its.
  void level_source_changed() {
    if (after_fill_ || held_) return;  // a fill still waiting for its level takes the new source's
    // Switched to Manual: History's check of an earlier fill waits for an
    // entered level (the car's readings no longer say whether fuel went in).
    level_unproven_ = model_.prefs().level_manual && (x_.check == 1 || x_.check == 2);
  }
  // A level typed in after a fill: kDropL or more below what the fill
  // measured is fuel used since, as when the car's level settles there; a
  // rise from the lowest level since is a refill of its own.
  void entered_level(double level) {
    if (after_fill_ || held_ || level_unsure_ || !(x_.observed[0] >= 0)) return;
    const double measured = fill_ref_ + x_.observed[0];
    const bool used = llround((measured - level) * 1000.) >= llround(kDropL * 1000.);
    if (used && (short_fill_ || yes_watch_ || fill_open_ || ask_split_)) {
      short_fill_ = false; yes_watch_ = false; fill_open_ = false; rise_seen_ = false;
      if (ask_split_) {
        blend_unknown();
        notice_ = dash_notice_ = kUsedSince;
      }
    }
    // History's check (Auto ethanol) of a closed fill: the same refill rule.
    const bool checking = (x_.check == 1 || x_.check == 2 || (e_wait_ && !model_.prefs().ethanol_manual)) && !fill_open_;
    level_unproven_ = false;
    if (!checking) return;
    if (low_unknown_ && used) {  // restarted: fuel used, a refill in between can't be ruled out
      low_unknown_ = false; closed_low_ = -1;
      retire_check(); if (e_wait_) mismatch_ = true; anchor_engine();
      notice_ = dash_notice_ = kAddedSince;
      return;
    }
    low_unknown_ = false;
    const double base = closed_low_ >= 0 ? closed_low_ : measured;
    if (moved_by(level - base)) {
      closed_low_ = -1;
      retire_check(); if (e_wait_) mismatch_ = true; anchor_engine();
      notice_ = dash_notice_ = kAddedSince;
    } else if (level < base) closed_low_ = level;
    else closed_low_ = base;
  }
  // Manual ethanol with the car's level: a settled rise of kRefillL or more
  // that no Start/Done accounts for is a refill of its own. The entered value
  // is kept as the editor's start, but needs entering again before planning.
  // (1 L until 1.0.3: the car sends whole liters, so that was one step of its
  // gauge, and most drives asked for the value again.)
  static constexpr const char* kUnloggedRise = "Fuel level rose: wait for it to settle.";
  static constexpr const char* kReviewing = "Level unconfirmed: wait 5 min or set Manual.";
  bool unlogged_blocked() const {
    return held_ || after_fill_ || level_unsure_ || fill_open() || ask_split_ || yes_watch_ ||
           short_fill_ || tiny_watch_ || rise_seen_;
  }
  bool unlogged_rise() const {
    const me_prefs& p = model_.prefs();
    if (start_refill()) return true;
    if (!p.ethanol_manual) return refill_showing();
    if (p.level_manual || !model_.state.manual_ethanol_set || unlogged_low_ < 0) return false;
    const me_view r = me_get_readings(&model_.state, now_);
    return r.has_level && refill_sized(r.remaining - unlogged_low_);
  }
  // The car's level is kRefillL or more above the lowest settled one since the
  // engine's blend was accepted, with no fill of the app's to explain it.
  bool refill_showing() const {
    if (!engine_ || tank_low_ < 0 || unlogged_blocked()) return false;
    const me_view r = me_get_readings(&model_.state, now_);
    return level_usable(r) && refill_sized(r.remaining - tank_low_);
  }
  static bool refill_sized(double liters) { return llround(liters * 1000.) >= llround(kRefillL * 1000.); }
  // Auto ethanol: fuel nobody logged (review B2-02). The engine goes on
  // reporting the old blend until the new fuel reaches its sensor, so once
  // such a rise settles, Auto waits for a blend that holds. Only settled
  // levels lower the mark: slosh and a short dip don't. Followed with Manual
  // ethanol too: picking Auto then starts the wait.
  void watch_refill() {
    if (!engine_ || unlogged_blocked()) { tank_low_ = -1; return; }
    if (model_.prefs().level_manual) return;  // kept for when the car's level is read again
    const me_view r = watched_level();
    if (!level_usable(r) || !level_read_now()) return;
    if (tank_low_ < 0) { tank_low_ = r.remaining; return; }
    if (!level_settled()) return;
    if (r.remaining < tank_low_) tank_low_ = r.remaining;
    else if (refill_sized(r.remaining - tank_low_)) {
      tank_low_ = r.remaining;
      refilled_unlogged();
    }
  }
  void refilled_unlogged() {
    unlogged_ = true;
    if (model_.prefs().ethanol_manual) return;
    wait_after_refill();
  }
  void wait_after_refill() {
    retire_check();  // no earlier fill can be checked against this mix
    if (!e_wait_ && e_ok_ >= 0) { e_ref_ = e_ok_; e_ref_from_ = e_ok_from_; }
    fill_blend_ = e_ref_; e_alt_ = -1; e_ok_off_ = 0;
    e_wait_ = true; mismatch_ = true; cancelled_ = false;
    anchor_engine();
    notice_ = dash_notice_ = kAddedSince;
  }
  // The level saved with the accepted blend: never below the tracked one, so a
  // restart never makes a refill out of rounding; it follows slow use in steps.
  double saved_tank_low() const {
    if (tank_low_ < 0 || saved_tank_low_ < 0 || tank_low_ > saved_tank_low_ || saved_tank_low_ - tank_low_ >= kLowStep)
      saved_tank_low_ = tank_low_;
    return saved_tank_low_;
  }
  void watch_unlogged() {
    watch_refill();
    const me_prefs& p = model_.prefs();
    const me_view r = watched_level();
    // A Manual value still usable (entered, or kept while Auto is picked):
    // its tank is watched for fuel nobody logged, whichever source is on.
    const bool has_value = p.ethanol_manual ? model_.state.manual_ethanol_set != 0 : (has_fallback_ && !manual_stale_);
    if (!has_value || unlogged_blocked()) { unlogged_low_ = -1; low_restored_ = false; prov_low_ = -1; return; }
    if (p.level_manual) return;  // paused while the car's level isn't read: kept for when it is
    if (!level_usable(r) || !level_read_now()) return;
    if (unlogged_low_ < 0) { unlogged_low_ = r.remaining; low_restored_ = false; prov_low_ = -1; return; }
    // A lower reading is provisional: it lowers the low once the next lower
    // one confirms it (a fall, settled or not, so a refill right after it is
    // measured from the bottom) or once it has held kLevelSettleMs. One that
    // bounces back (a gauge blip) never does.
    const double v = r.remaining;
    if (prov_low_ >= 0) {
      if (v > prov_low_ + kSettleBand) prov_low_ = -1;
      else if (v < prov_low_) { confirm_low(prov_low_); prov_low_ = v; prov_since_ = now_; }
      else if (now_ - prov_since_ >= kLevelSettleMs) { confirm_low(prov_low_); prov_low_ = -1; }
    } else if (v < unlogged_low_) { prov_low_ = v; prov_since_ = now_; }
    if (!level_settled() || !refill_sized(v - unlogged_low_)) return;
    const bool restored = low_restored_;
    unlogged_low_ = -1; low_restored_ = false; prov_low_ = -1;
    make_manual_stale();
    if (p.ethanol_manual)
      notice_ = dash_notice_ = restored ? kRoseOffEnter : kRoseEnter;
  }
  void confirm_low(double l) { if (l < unlogged_low_) { unlogged_low_ = l; low_restored_ = false; } }

  void make_manual_stale() {
    if (model_.prefs().ethanol_manual && model_.state.manual_ethanol_set) keep_fallback(model_.state.manual_ethanol);
    manual_stale_ = true;
    if (model_.prefs().ethanol_manual) model_.state.manual_ethanol_set = 0;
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
    // Only if nothing failed since that good answer (review F7): a hard
    // failure in between, even one this refresh never saw, ends it.
    if (engine_seen_.status == engine::Status::Busy && last_ok_e_.valid && engine_seen_.failures == last_ok_fails_)
      e = last_ok_e_;
    if (ok) { ok_source_ = engine_seen_.source; last_ok_e_ = e; last_ok_fails_ = engine_seen_.failures; }
    const me_sample none = {0., now_, 0u};  // no OBD fuel level: the car's own is separate
    me_samples(&model_.state, now_, now_, e, none);
  }

  // An entered or received value is the one the plan uses: except pump blends
  // the driver never confirmed, and an ethanol value that isn't MHD's.
  void settle() {
    me_state& s = model_.state;
    if (s.locked) return;
    const me_view r = me_get_readings(&s, now_);
    const unsigned active = r.has_ethanol && !own_unused(), pumps = !pumps_pending();
    if (!pumps) s.pump_confirmed = 0;
    if (s.active_confirmed && (!active || r.ethanol != s.confirmed_ethanol)) s.active_confirmed = 0;
    if (s.tank_confirmed && (!r.has_level || r.from_idrive != s.confirmed_idrive ||
                             r.remaining != s.confirmed_level)) s.tank_confirmed = 0;
    if (s.pump_confirmed == pumps && s.active_confirmed == active && s.tank_confirmed == r.has_level) return;
    me_confirm(&s, active, pumps, r.has_level, now_);
  }

  // After fueling as planned the tank holds the planned blend (and, with a
  // manual level, the planned volume), so the next plan starts from there.
  void filled() {
    if (hold_unproven()) { notice_ = old_plan_text(); return; }
    if (held_ && fix_unsure_) { notice_ = kFixAgain; return; }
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
      notice_ = held_ ? paused_text() : kTooMuchFuel;
      return;
    }
    const me_prefs& p = model_.prefs();
    // Unheld, Done is the plan on screen now: it needs a car level read just
    // now, as Start fill does. A held plan may finish while the car's level is
    // missing (it often is while fueling): the fill is measured once it's back.
    if (!held_ && !p.level_manual && !level_read_now()) { notice_ = kWaitCarLevel; return; }
    // A new (unheld) Done while a sub-liter fill's level is still watched:
    // a rise now could be that fill's, as for Start fill.
    if (!held_ && tiny_watch_ && !p.level_manual) { notice_ = kTinySettling; return; }
    // A last plan held again that a steady new blend has contradicted is
    // never made actionable again by this Done.
    const bool contradicted = held_ && held_after_ && held_moved_;
    // The plan this fill followed, from the inputs it was made with (at
    // Start fill when held). An earlier fill whose blend the engine hasn't
    // shown yet keeps its baseline: if no fuel went in, that wait goes on.
    keep_auto_baseline();
    fill_blend_ = v.input.target_pct;
    fill_ref_ = v.remaining;
    fill_added_ = v.input.final_volume - v.remaining;
    if (!held_) plan_from_ = origin_now();
    if (!keeps_baseline_) { e_ref_ = v.ethanol; e_ref_from_ = plan_from_; e_alt_ = -1; }
    // Amounts read off a pump (to 0.01) can add up to a few hundredths over a
    // full tank: the tank is then full.
    const double full = v.input.final_volume > p.capacity ? p.capacity : v.input.final_volume;
    if (p.level_manual && me_manual(&model_.state, 0, full) == 0) {
      notice_ = "Tank not updated.";
      return;
    }
    // A check of an earlier fill still underway waits aside (and is saved):
    // if no fuel goes in (Start and Done by mistake), it carries on. A Fill
    // done whose fill is still unresolved keeps the one already set aside.
    // So does a finished check's station estimate (No fuel restores it).
    // And an earlier fill still watched (after Yes, or measured short): its
    // pumps and split are what more fuel settling is checked against.
    if (x_.check == 2 || (x_.check == 0 && (x_.suggest_flex >= 0 || yes_watch_ || short_fill_ || fill_open_)))
      set_check_aside();
    else if (x_.check != 1) x_.prev_valid = false;
    held_after_ = false;  // a held-again plan finished: that is the fill now
    // What the blend check after the drive needs: the tank before the fill
    // and what the plan added from which pumps.
    x_.check = 1; x_.suggest_flex = -1; check_new_ = false; x_.check_station = x_.station;
    x_.check_level = v.remaining; x_.check_e0 = v.ethanol; x_.check_target = v.input.target_pct;
    x_.check_from = plan_from_;
    // A corrected fill's split isn't the plan's: History says so, and no
    // station's pump is estimated from it.
    const bool fixed = held_ && fix_.on;
    x_.check_note = !fixed ? 0 : fix_.flex + fix_.gas > 0 ? Workspace::Adjusted : Workspace::Entered;
    if (fixed) { x_.check_station = Workspace::Stations; rose_ = rose(); }
    x_.check_gas = v.input.flex_pct > 0 ? v.input.gas_pct : p.gas;
    x_.check_flex = v.input.flex_pct > 0 ? v.input.flex_pct : p.flex;
    x_.check_flex_l = v.result.flex; x_.check_gas_l = v.result.gas;
    const bool was_held = held_;
    if (!was_held) plan_pumps_ = x_.range[x_.station];
    held_ = false; fix_clear();
    mismatch_ = false; e_entered_ = false; cancelled_ = false;
    // An earlier fill's watches (after Yes, or a short fill) stay until this
    // fill is known to have added fuel: No fuel brings them back as they were.
    rise_seen_ = false; tiny_watch_ = false;
    painted_plan_ = false;
    last_view_ = as_saved(v); last_ok_ = !contradicted && !fixed;
    // Auto ethanol: the engine reports the old blend until the new fuel
    // reaches its sensor, so plan again only once its reading moves; after a
    // fill planned to keep the blend, once it has held steady.
    e_wait_ = !p.ethanol_manual;
    // A small plan is taken on the driver's word only while the car shows no
    // larger rise: one it can see is measured like any other fill.
    const me_view now_r = me_get_readings(&model_.state, now_);
    const bool rise_seen_now = !p.level_manual &&
        ((was_held && gauge_sized(held_peak_ - fill_ref_)) ||
         (now_r.has_level && gauge_sized(now_r.remaining - fill_ref_)));
    if (p.level_manual || (!gauge_sized(fill_added_) && !rise_seen_now)) {
      // No measured level to check the fill against (or a fill smaller than
      // the car's gauge can show): Fill done is the driver's word, so take
      // the plan.
      fill_observed_ = -1;
      anchor_engine();  // Fill done is the fill's evidence here
      const bool owed_unknown = corroborate();
      yes_watch_ = false; short_fill_ = false;  // this fill is the one now
      record_fill(true);
      if (owed_unknown) blend_unknown();
      // A rise the gauge can see arriving after this Done (its level read a
      // moment late) means more went in than planned: it is checked then.
      if (!p.level_manual) { tiny_watch_ = true; tiny_at_ = now_ ? now_ : 1; }
      notice_ = p.level_manual ? "Tank updated to the planned blend." :
                                 "Tank set to the plan (too small to gauge).";
      // Under 1 L the gauge can't check the split: Fill done is the driver
      // saying the amounts were pumped as shown, and the blend is an estimate.
      if (p.ethanol_manual && !p.level_manual) {
        snprintf(answer_text_, sizeof answer_text_, "Fill done = pumped as shown: estimated E%.0f.", fill_blend_);
        notice_ = answer_text_;
      }
    } else {
      // The car's level says how much went in; check it once the planner
      // has a level that moved from the one the fill was planned on.
      after_fill_ = true; drop_low_ = -1;
      settle_fill();
      notice_ = after_fill_ ? kFillPending : mismatch_ ? kMismatch : asking_split() ? kAskPumped :
                e_wait_ ? kWaitBlend : "Tank updated to the planned blend.";
    }
  }
  void ask_split() {
    ask_split_ = true;
    e_wait_ = true; mismatch_ = false;  // no new recipe until answered
  }
  bool split_known() const { return x_.check_flex_l >= 0 && x_.check_gas_l >= 0 && x_.check_flex_l + x_.check_gas_l > 0; }
  bool asking_split() const { return ask_split_ && model_.prefs().ethanol_manual; }
  // The amounts asked about, in the units shown now (the same fuel either way).
  // named: "Flex 7.32 + gas 3.25 gal" (the dashboard); otherwise the Plan
  // page's narrower slot, the way its Start and Done rows show amounts:
  // "7.32 + 3.25 gal", flex first.
  const char* split_text(bool named = true) const {
    if (!split_known()) return "--";
    char f[24], g[24], total[24];
    me_format_fuel_volumes(x_.check_flex_l, x_.check_gas_l, model_.prefs().units, f, g, total, sizeof f);
    // Each amount named by its pump, the unit once: "Flex 7.32 + gas 3.25 gal".
    char* unit = strchr(g, ' ');
    char* fu = strchr(f, ' ');
    if (fu) *fu = 0;
    if (unit) *unit++ = 0;
    snprintf(split_text_, sizeof split_text_, named ? "Flex %s + gas %s %s" : "%s + %s %s", f, g, unit ? unit : "");
    return split_text_;
  }
  // In units other than the fill's, the rounded amounts may not make the
  // plan's blend: the question then asks about them as approximate.
  bool split_about() const {
    if (!split_known()) return false;
    me_view c = {};
    c.remaining = x_.check_level; c.ethanol = x_.check_e0;
    c.input.flex_pct = x_.check_flex; c.input.gas_pct = x_.check_gas;
    c.result.flex = x_.check_flex_l; c.result.gas = x_.check_gas_l;
    return !measurable_saved(c);
  }
  // Yes: the planned blend is the tank's estimate. No / not sure: the fill is
  // logged, its blend unknown until entered.
  void answer_split(bool pumped) {
    if (!asking_split()) { notice_ = "Nothing is waiting for an answer."; return; }
    if (pumped && !split_known()) { notice_ = "Enter Ethanol in tank: amounts unknown."; return; }
    if (pumped) {
      // The amounts asked about must still be the fill: a level arriving,
      // unread or higher than the one measured says otherwise (a lower one
      // is fuel used since, and changes nothing).
      const me_view r = me_get_readings(&model_.state, now_);
      if (!model_.prefs().level_manual) {
        if (level_arriving()) { notice_ = kLevelArriving; return; }
        if (r.capacity_conflict) { notice_ = kTooMuchFuel; return; }
        if (!r.has_level || !level_read_now()) { notice_ = kWaitCarLevel; return; }
      } else if (!r.has_level) {
        // A switch to Manual is no level: the amount must be entered.
        notice_ = "Enter Fuel in tank first (Tank page).";
        return;
      }
      // The car reported more than was measured: that is part of the fill
      // until it settles (or an entered level says otherwise).
      if (rise_seen_) {
        notice_ = model_.prefs().level_manual ? "The car reported more fuel: enter Fuel in tank." : kLevelSettling;
        return;
      }
      if (r.has_level && more_than_measured(r.remaining)) {
        if (model_.prefs().level_manual) { more_fuel(r.remaining); return; }
        notice_ = kLevelSettling;
        return;
      }
    }
    ask_split_ = false;
    if (pumped) {
      me_manual(&model_.state, 1, fill_blend_);
      e_wait_ = false; mismatch_ = false; manual_stale_ = false; stale_wait_ = false;
      // Until the car's level settles again, a rise is more of this fill.
      yes_watch_ = !model_.prefs().level_manual; yes_at_ = now_;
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
    // Ethanol in tank entered after the Fill done, before the level settled:
    // the next fill counts from it, as from one entered after (History keeps
    // the plan's split as logged).
    if (model_.prefs().ethanol_manual && e_entered_ && model_.state.manual_ethanol_set)
      fill_blend_ = model_.state.manual_ethanol;
    // Manual's value is from before this fill, unless it was entered after
    // the Fill done (or is set to the plan's blend below).
    if (model_.prefs().ethanol_manual && e_entered_) manual_stale_ = false;
    else make_manual_stale();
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
        {
        ask_split();
        // Both amounts were entered as pumped: that is the answer.
        if (x_.check_note == Workspace::Entered) answer_split(true);
      }
      else if (model_.prefs().ethanol_manual && !e_entered_) { me_manual(&model_.state, 1, fill_blend_); manual_stale_ = false; }
    } else {
      // An interrupted or different fill: the blend in the tank is unknown,
      // unless the driver entered it after the Fill done (Manual).
      const bool entered = model_.prefs().ethanol_manual && e_entered_;
      mismatch_ = !entered; cancelled_ = false;
      e_wait_ = !entered;
      short_fill_ = !entered;  // more fuel settling at the plan's amount reopens it
    }
  }
  // The new fill is known to have added fuel: an earlier fill's blend set
  // aside for it is the blend before this one (the old baseline stays one
  // the engine may still read). True when that earlier blend is unknown.
  bool corroborate() {
    if (!owed_.valid) return false;
    owed_.valid = false;
    if (owed_.mismatch) return true;
    e_ref_ = owed_.blend; e_ref_from_ = owed_.from;
    // The older blends the engine may still read, kept as one range with the
    // new baseline at one end (e_alt_ the other). When the new baseline lies
    // inside the older ones' range, that range can't be kept that way:
    // e_alt_ == e_ref_ then means "older blends unknown".
    const double a = owed_.eref, b = owed_.ealt;  // b == a: the older ones were unknown already
    if (b >= 0 && b == a) {
      e_alt_ = e_ref_;
    } else {
      const double lo = b < 0 || a < b ? a : b, hi = b < 0 || a > b ? a : b;
      e_alt_ = e_ref_ >= hi ? lo : e_ref_ <= lo ? hi : e_ref_;
      if (e_alt_ == e_ref_ && lo == hi) e_alt_ = -1;  // one blend all along: nothing older to tell apart
    }
    if (x_.check == 1) { x_.check_e0 = owed_.blend; x_.check_from = owed_.from; }  // the tank before the checked fill
    return false;
  }
  // The blend before this fill is unknown, so its own is too.
  void blend_unknown() {
    mismatch_ = true; e_wait_ = true; ask_split_ = false; short_fill_ = false;
    retire_check();
    make_manual_stale();
  }
  // No fuel went in after all: the earlier fill's blend set aside comes back.
  void restore_owed() {
    if (!owed_.valid) return;
    owed_.valid = false;
    fill_ref_ = owed_.ref; fill_added_ = owed_.added; fill_blend_ = owed_.blend; e_ref_ = owed_.eref; e_alt_ = owed_.ealt;
    e_ref_from_ = owed_.from;
    mismatch_ = owed_.mismatch;
  }
  // Fuel that went in without a Fill done (before a Cancel), now measured:
  // no earlier fill's check or amount applies, and Manual's value is old.
  void fuel_went_in() {
    retire_check(); fill_open_ = false; yes_watch_ = false; rise_seen_ = false; short_fill_ = false;
    make_manual_stale();
    corroborate();
    anchor_engine();
  }
  // An entered Fuel in tank after a Cancel left the level in doubt: higher
  // is fuel that went in, the same or lower is none (as No fuel).
  void resolve_unsure(double level) {
    level_unsure_ = false;
    if (moved_by(level - fill_ref_)) { fuel_went_in(); return; }
    e_wait_ = false; mismatch_ = false; cancelled_ = false; rose_ = false;
    resume_prev_check(); restore_owed(); owed_blend_wait();
  }
  // The car (or an entry) measured the level after the fill: a level that
  // didn't rise means no fuel went in, so the tank and its blend are as
  // before and nothing waits; otherwise check the amount against the plan.
  // (The car's level only counts here once it rose and settled; a level
  // entered by hand counts as entered, a lower or unchanged one as no fuel.)
  // A measured fill whose blend isn't settled yet: the question about the
  // pumps, or the wait for (and check of) the engine's new blend.
  // Only History's newest fill, while it is still the one being measured.
  bool fill_open() const {
    return fill_open_ && x_.observed[0] >= 0 && !after_fill_ && !held_ && !level_unsure_ &&
           (ask_split_ || e_wait_ || x_.check == 2 || yes_watch_ || short_fill_ || rise_seen_);
  }
  bool more_than_measured(double level) const {
    return x_.observed[0] >= 0 && moved_by(level - (fill_ref_ + x_.observed[0]));
  }
  // More fuel than was measured went in: the fill is the new total. If the
  // plan's split can't explain it, the blend is unknown (the question ends,
  // Auto waits for any steady blend) and nothing is checked or estimated
  // from the old amount.
  void more_fuel(double level) {
    const double observed = level - fill_ref_;
    // A corrected amount is checked with engine answers from after it only.
    if (!(x_.observed[0] >= 0) || far_l(x_.observed[0], observed)) anchor_engine();
    x_.observed[0] = observed; fill_observed_ = observed;
    rise_seen_ = false;
    if (amount_matches(level)) {
      // Still the plan's fill. One measured short (the gauge stopped on the
      // way up) is checked as usual now, never taken as a confirmed blend.
      if (short_fill_) reopen_fill();
      return;
    }
    // Still short of the plan (the gauge stopping on the way up): settling
    // at the plan's amount later reopens it.
    short_fill_ = short_fill_ && observed < fill_added_;
    ask_split_ = false; yes_watch_ = false;
    e_wait_ = true; mismatch_ = true; auto_pending_ = false;
    make_manual_stale();
    retire_check();
    me_prefs q = model_.prefs();
    if (q.history_count && q.history[0].status == ME_FILL_MATCHED) {
      q.history[0].status = ME_FILL_UNVERIFIED; q.history[0].measured_mp = 0; model_.update_prefs(q);
    }
    anchor_engine();
    const bool less = observed < fill_added_;
    notice_ = dash_notice_ = model_.prefs().ethanol_manual ? (less ? kLessEnter : kMoreEnter) : (less ? kLessWait : kMoreWait);
  }
  // A fill first measured short whose level then settled at the plan's
  // amount: the question about the pumps, or the wait for the engine's new
  // blend and History's check, as for a fill measured that way at once.
  void reopen_fill() {
    short_fill_ = false; mismatch_ = false;
    anchor_engine();
    notice_ = dash_notice_ = NULL;  // an earlier "more/less fuel" no longer applies
    const me_prefs& p = model_.prefs();
    if (p.ethanol_manual) {
      if (!e_entered_ && !p.level_manual) ask_split();
      else if (!e_entered_) { me_manual(&model_.state, 1, fill_blend_); manual_stale_ = false; e_wait_ = false; }
      return;
    }
    e_wait_ = true;
    me_prefs q = p;
    if (q.history_count && q.history[0].status == ME_FILL_UNVERIFIED) {
      q.history[0].status = ME_FILL_MATCHED; q.history[0].measured_mp = 0;
      if (model_.update_prefs(q)) x_.check = 2;
    }
    c_run_.reset();
    notice_ = dash_notice_ = NULL;
  }
  void measured_fill(double level) {
    after_fill_ = false; last_ok_ = false;
    if (!moved_by(level - fill_ref_)) {
      e_wait_ = false; mismatch_ = false; resume_prev_check(); restore_owed(); owed_blend_wait();
      return;
    }
    anchor_engine();  // the fill is measured now: only later engine answers are its blend
    yes_watch_ = false; short_fill_ = false;  // an earlier fill's watches end with this one
    fill_observed_ = level - fill_ref_;
    const bool owed_unknown = corroborate();
    record_fill(amount_matches(level));
    if (owed_unknown) blend_unknown();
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
    if (!r.has_level || !level_read_now()) { notice_ = kWaitCarLevel; return; }
    // More than the plan's level, or than the lowest one since (fuel used, and
    // then a fill).
    if (moved_by(r.remaining - fill_ref_) || start_rise() || (drop_low_ >= 0 && refill_sized(r.remaining - drop_low_))) {
      notice_ = kLevelSettling;
      return;
    }
    // The car reported more fuel since Start fill: the level back where it
    // was says nothing on its own, so the driver presses again to confirm.
    if (rose_ && !(nofuel_armed_ && nofuel_shown_ && now_ - nofuel_armed_ <= kConfirmMs)) {
      nofuel_armed_ = now_ ? now_ : 1; nofuel_shown_ = false;
      notice_ = kNoFuelAgain;
      return;
    }
    nofuel_armed_ = 0; nofuel_shown_ = false;
    after_fill_ = false; e_wait_ = false; mismatch_ = false; last_ok_ = false; level_unsure_ = false; rose_ = false;
    cancelled_ = false;
    resume_prev_check();
    restore_owed();  // an earlier fill's blend still owed, with its baseline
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
    // To the milliliter, inclusive: the same fill matches whatever the decimals.
    const long long slack_ml = llround((fill_added_ * 0.1 > 2 ? fill_added_ * 0.1 : 2) * 1000.);
    const long long off_ml = llround(level * 1000.) - llround(fill_ref_ * 1000.) - llround(fill_added_ * 1000.);
    if (off_ml < -slack_ml || off_ml > slack_ml) return false;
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
  // The steady reading is kSwing or more off the blend expected, above or
  // below (the plan's; the one before the fill when it didn't go to plan).
  bool swung_off() const {
    return !legacy_pending_ && far(e_run_.e, mismatch_ ? e_ref_ : fill_blend_, kSwing);
  }
  // The tank's blend doesn't change without fuel: a reading that leaves the
  // accepted blend by kSwing (two answers in a row) is fuel still mixing, or
  // fuel nobody logged. Plans wait again until it is back (30 s) or has held
  // its new value (kSwingSettleMs).
  void watch_swing() {
    if (model_.prefs().ethanol_manual) { e_ok_ = -1; e_ok_off_ = 0; return; }
    // Another source's value: the accepted one says nothing about it.
    if (e_ok_ >= 0 && e_run_.fresh(now_) && e_run_.from() != e_ok_from_) { e_ok_ = -1; e_ok_off_ = 0; }
    if (after_fill_ || level_unsure_) { e_ok_off_ = 0; return; }
    if (e_wait_ || held_ || !e_run_.fresh(now_)) return;
    if (e_run_.seq == e_ok_seq_) return;
    e_ok_seq_ = e_run_.seq;
    if (e_ok_ < 0) {
      if (e_run_.span()) { e_ok_ = e_run_.e; e_ok_from_ = e_run_.from(); e_ok_firm_ = false; e_ok_off_ = 0; }
      return;
    }
    if (!e_ok_firm_) {
      if (far(e_run_.e, e_ok_, kSwing)) { e_ok_ = -1; e_ok_off_ = 0; return; }
      if (e_run_.span() >= kBlendSettleMs) { e_ok_ = e_run_.e; e_ok_firm_ = true; }
    }
    if (!far(e_run_.e, e_ok_, kSwing)) {
      e_ok_off_ = 0;
      // Followed in steps of 2 points: it is saved, and a reading that
      // flickers between two values must not save each time.
      if (e_run_.span() >= kLongSettleMs && !(fabs(e_run_.e - e_ok_) < kBlendChange)) e_ok_ = e_run_.e;
      return;
    }
    if (++e_ok_off_ < 2) return;
    // The plan's own blend stays the one to return to while it was accepted.
    if (far(fill_blend_, e_ok_, 1.001)) fill_blend_ = e_ok_;
    e_ref_ = fill_blend_; e_ref_from_ = e_ok_from_; e_alt_ = -1; e_ok_off_ = 0;
    e_wait_ = true; mismatch_ = false; cancelled_ = false;
    e_wait_at_ = now_ ? now_ : 1;
  }
  // The car's settled level is kSensorL or more below what the waited-for fill
  // reached: the engine runs on that fill now, so a reading that never left the
  // old blend is the tank's (the fill changed it less than planned, or not at
  // all). Without this, Auto would wait for a change that can't come. A level
  // typed in says so too, once the fill itself was measured: before that, a
  // lower one can also mean that less went in.
  bool fill_reached_engine(const me_view& r) const {
    const bool by_hand = model_.prefs().level_manual;
    if (by_hand ? !r.has_level || !(x_.observed[0] >= 0) : !level_usable(r) || !level_read_now() || !level_settled()) return false;
    double added = fill_added_;
    if (x_.observed[0] >= 0) {
      // Measured: only if that amount is this fill's, not an earlier one's.
      const me_prefs& p = model_.prefs();
      const me_fill_record& h = p.history[0];
      if (!p.history_count || fabs(x_.check_level - fill_ref_) > 0.0015 || h.flex_ml != uint32_t(x_.check_flex_l * 1000. + .5) ||
          h.gas_ml != uint32_t(x_.check_gas_l * 1000. + .5)) return false;
      added = x_.observed[0];
    }
    return fill_ref_ > 0 && added > 0 && llround((fill_ref_ + added - r.remaining) * 1000.) >= llround(kSensorL * 1000.);
  }
  // kDropL or more below the level the fill was planned on.
  bool used_since_plan(double level) const { return llround((fill_ref_ - level) * 1000.) >= llround(kDropL * 1000.); }
  // The waited-for fill was planned to change the blend enough to show.
  bool expects_change() const { return !legacy_pending_ && far(fill_blend_, e_ref_, kBlendChange); }
  // Ends the waits after Fill done once the planner's own inputs moved: a car
  // level away from the one the fill was planned on (a range-only update or
  // a value not yet in the planner doesn't count), and an engine blend away
  // from the pre-fill one. Entries by hand end them in set_number.
  // Only a rise counts: a level that dropped (or dipped) says nothing about
  // fuel going in, and the driver says No fuel when none did.
  void settle_fill() {
    const me_prefs& p = model_.prefs();
    const me_view r = watched_level();
    // The level counts once it has settled: a first rising sample while the
    // tank is still filling (or the gauge still catching up) is not the fill,
    // and a gap in the car's data starts the wait again.
    if (!after_fill_ && !level_unsure_) drop_low_ = -1;
    // Fuel used before the fill was ever seen (a settled level kDropL below
    // the one it was planned on): a later rise from there can't be told from
    // a refill of its own, so it is never this fill's amount. The fill stays
    // logged, unmeasured, and the tank's blend is whatever it reads (or is
    // entered) next. No fuel still answers it while the level stays low.
    if (after_fill_ && !held_ && level_usable(r) && level_settled()) {
      if (used_since_plan(r.remaining) && (drop_low_ < 0 || r.remaining < drop_low_))
        drop_low_ = r.remaining;
      else if (drop_low_ >= 0 && moved_by(r.remaining - drop_low_)) {
        drop_low_ = -1;
        after_fill_ = false; last_ok_ = false;
        blend_unknown();
        anchor_engine();
        refilled_unlogged();  // the plan says nothing of this fuel: its blend may also be the old one
        closed_low_ = r.remaining;
        notice_ = dash_notice_ = p.ethanol_manual ? kUsedEnter : kUsedWait;
      }
    }
    if (after_fill_ && drop_low_ < 0 && level_usable(r) && level_settled() && moved_by(r.remaining - fill_ref_)) {
      measured_fill(r.remaining);
    }
    // After a Cancel with the amount in doubt: a level above the plan's, or
    // (fuel used since) kRefillL or more above the lowest one.
    if (level_unsure_ && level_usable(r) && level_settled()) {
      if (used_since_plan(r.remaining) && (drop_low_ < 0 || r.remaining < drop_low_)) drop_low_ = r.remaining;
      if (moved_by(r.remaining - fill_ref_) || (drop_low_ >= 0 && refill_sized(r.remaining - drop_low_))) {
        drop_low_ = -1;
        level_unsure_ = false;  // the fuel that went in, measured: the blend counts from here
        fuel_went_in();         // and an earlier fill's check set aside no longer applies
      }
    }
    // More fuel settled in after the fill was measured (Auto or Manual):
    // the fill is the new total, checked again against the plan.
    if (fill_open() && level_usable(r) && level_settled() && more_than_measured(r.remaining)) more_fuel(r.remaining);
    // A higher reading that didn't last: once the level settles at the
    // measured amount again, it no longer holds anything up.
    // After a sub-liter Fill done: a rise the gauge can see, settled, is more
    // fuel than planned (checked as any other); a level that settled without
    // one after the Done ends the watch.
    if (tiny_watch_ && level_usable(r) && level_settled()) {
      if (gauge_sized(r.remaining - fill_ref_)) { tiny_watch_ = false; more_fuel(r.remaining); }
      else if (now_ - (level_since_ > tiny_at_ ? level_since_ : tiny_at_) >= kLevelSettleMs) { tiny_watch_ = false; rise_seen_ = false; }
    }
    if (!tiny_watch_) {  // "still settling" is over once the watch is
      if (notice_ == kTinySettling) notice_ = NULL;
      if (dash_notice_ == kTinySettling) dash_notice_ = NULL;
    }
    if (rise_seen_ && level_usable(r) && level_settled() && !more_than_measured(r.remaining) && !tiny_watch_) rise_seen_ = false;
    // Fuel used since (a settled level well below what the fill reached)
    // closes a short fill's or a Yes's watch: a later fill is a fill of its own.
    // History's amount is final then, whatever the blend still waits for.
    if ((short_fill_ || yes_watch_ || fill_open_) && !after_fill_ && !held_ && x_.observed[0] >= 0 && level_usable(r) &&
        level_settled() && llround((fill_ref_ + x_.observed[0] - r.remaining) * 1000.) >= llround(kDropL * 1000.)) {
      short_fill_ = false; yes_watch_ = false; fill_open_ = false; rise_seen_ = false;
      closed_low_ = r.remaining;
      // The pump question still unanswered: from now on a refill can't be
      // told from that fill, so its answer can't be trusted either.
      if (ask_split_) {
        blend_unknown();
        notice_ = dash_notice_ = kUsedSince;
      }
    }
    // A fill closed that way whose blend Auto still owes (History's check, or
    // the wait for it): a settled rise above the lowest level since is fuel
    // added without a plan. The engine's next blend is that mix, not the fill's.
    if (!fill_open_ && !after_fill_ && !held_ && !model_.prefs().ethanol_manual && (x_.check == 2 || e_wait_) &&
        level_usable(r) && level_settled()) {
      // Restarted: the lowest level while the app was closed isn't known.
      // Fuel used since the fill (the first settled level kDropL below it)
      // may have been followed by a refill: nothing from now on is the fill's.
      // An older record saved no level at all: a refill back to the fill's
      // level can't be told from an unchanged tank, so the check ends too.
      if (low_unknown_ && x_.observed[0] >= 0 &&
          (legacy_low_ || llround((fill_ref_ + x_.observed[0] - r.remaining) * 1000.) >= llround(kDropL * 1000.))) {
        low_unknown_ = false;
        closed_low_ = -1;
        retire_check();
        if (e_wait_) mismatch_ = true;
        anchor_engine();
        notice_ = dash_notice_ = kAddedSince;
      } else if (low_unknown_) {
        low_unknown_ = false;
        if (x_.observed[0] >= 0) closed_low_ = fill_ref_ + x_.observed[0];
      }
      if (closed_low_ < 0 || r.remaining < closed_low_) closed_low_ = r.remaining;
      else if (refill_sized(r.remaining - closed_low_)) {
        closed_low_ = -1;
        retire_check();
        if (e_wait_) mismatch_ = true;  // any steady blend is the tank's now
        anchor_engine();
        notice_ = dash_notice_ = kAddedSince;
      }
    } else if (fill_open_ || after_fill_ || held_) { closed_low_ = -1; low_unknown_ = false; }
    // After Yes, the level has settled again without more fuel.
    if (yes_watch_ && !after_fill_ && !held_ && level_usable(r) && level_since_ && now_ - (level_since_ > yes_at_ ? level_since_ : yes_at_) >= kLevelSettleMs &&
        !more_than_measured(r.remaining))
      yes_watch_ = false;
    // After Fill done, a steady blend that isn't the last plan's says the
    // tank changed: that plan is never held again, also after a failed read
    // or a restart (it's no longer saved).
    if (after_fill_ && last_ok_ && blend_moved_from(last_view_.ethanol)) last_ok_ = false;
    if (held_ && held_after_ && blend_moved_from(last_view_.ethanol)) held_moved_ = true;
    // The engine's blend counts once it is steady: fresh answers, none
    // failed, within 1 point. One odd sample is not the new fuel. It counts
    // after kBlendSettleMs within 1 point of the plan's, after a fill that
    // matched; any other after kLongSettleMs, or kSwingSettleMs when it is
    // kSwing or more off. Never the blend from before a fill that should
    // have changed it.
    if (e_wait_ && !after_fill_ && !level_unsure_ && !p.ethanol_manual) {
      // An older build's record with a blend pending: neither the plan it
      // restored nor the blends before it are known, so only a long steady
      // blend ends the wait.
      // A reading from another source than the blend before the fill: neither
      // that blend nor the plan's can be compared with it.
      const bool foreign = !legacy_pending_ && e_ref_from_ != Workspace::ByHand && e_ref_from_ != e_run_.from();
      const bool as_planned = !legacy_pending_ && !mismatch_ && !foreign && fabs(e_run_.lo - fill_blend_) <= 1 && fabs(e_run_.hi - fill_blend_) <= 1;
      const uint64_t from = e_run_.at > e_wait_at_ ? e_run_.at : e_wait_at_;
      // Not the blend from before a fill that should have changed it: new
      // fuel reaches the engine's sensor only after some driving, so an
      // unchanged reading is still the old fuel however long it holds. It
      // waits for the reading to move, or for an entry (Manual). A fill
      // planned to keep the blend (or change it too little to tell), or one
      // whose blend can't be foreseen (fuel in before a Cancel), has no such
      // change to wait for. Nor does one the engine has long been running on
      // (fill_reached_engine()): its reading counts after kSwingSettleMs.
      // While new fuel mixes in, the reading can swing far above or below the
      // tank's blend (E55-60 on the way to E40) before it settles: a reading
      // that far off must hold longer, so a pause in a swing isn't it.
      const uint64_t need = unlogged_ || foreign || swung_off() ? kSwingSettleMs : kLongSettleMs;
      const bool off_old = e_off_at_ && e_run_.last >= (e_off_at_ > from ? e_off_at_ : from) + need;
      const bool long_steady = e_wait_at_ && ((e_run_.last >= from + need && (off_old || foreign || !expects_change())) ||
                                              (e_run_.last >= from + kSwingSettleMs && fill_reached_engine(r)));
      if (e_run_.fresh(now_) && e_run_.span() >= kBlendSettleMs && (as_planned || long_steady)) {
        e_wait_ = false; mismatch_ = false; auto_pending_ = false; ask_split_ = false; e_alt_ = -1;
        legacy_pending_ = false;
        e_ok_ = e_run_.e; e_ok_from_ = e_run_.from(); e_ok_firm_ = true; e_ok_off_ = 0;
        unlogged_ = false; tank_low_ = -1;  // a rise from here on is new fuel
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
    // Since when every answer has been at least 1 point off the blend before
    // the fill (and an older one the engine may still read).
    const double v = s.percent;
    if (!far(v, e_ref_, 1) || (e_alt_ >= 0 && !far(v, e_alt_, 1))) e_off_at_ = 0;
    else if (!e_off_at_) e_off_at_ = s.at ? s.at : 1;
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
  // The level as the watches below see it.
  me_view watched_level() const {
    me_view r = me_get_readings(&model_.state, now_);
    if (at_level_ >= 0) r.remaining = at_level_;
    return r;
  }
  // No level has settled since the launch, and the car reports kRefillL or
  // more above the first one: fuel is going in, or just did.
  bool start_rise() const {
    if (start_low_ < 0 || model_.prefs().level_manual) return false;
    const me_view r = me_get_readings(&model_.state, now_);
    return level_usable(r) && refill_sized(r.remaining - start_low_);
  }
  // That rise, when no plan or Fill done accounts for it.
  bool start_refill() const {
    return !held_ && !after_fill_ && !level_unsure_ && !(start_typed_ && model_.prefs().ethanol_manual) && start_rise();
  }
  // The first level to settle since the launch. kRefillL or more above the
  // first one read, fuel went in meanwhile: the watches see the level it went
  // in at first, as if it had settled there before, and then the new one.
  void settle_start() {
    const me_view r = me_get_readings(&model_.state, now_);
    if (start_low_ < 0 || !level_usable(r) || !level_read_now() || !level_settled()) return;
    const double low = start_low_;
    start_low_ = -1;
    if (held_ || !refill_sized(r.remaining - low)) return;  // a held plan's own low follows every level
    if (after_fill_ || level_unsure_) {
      // The fill waited for is measured from where it was planned, unless
      // fuel was used before it.
      if (used_since_plan(low) && (drop_low_ < 0 || low < drop_low_)) drop_low_ = low;
      return;
    }
    at_level_ = low;
    watch_fill();
    if (start_typed_) watch_refill();
    else {
      watch_unlogged();
      if (unlogged_low_ >= 0) { confirm_low(low); prov_low_ = -1; }
    }
    at_level_ = -1;
  }
  // Each refresh: since when the car's level has been usable and unchanged.
  void track_level() {
    if (level_arriving()) return;  // the next refresh feeds it
    const me_view r = me_get_readings(&model_.state, now_);
    // A failed read (the file gone or unreadable, even within its grace
    // period) breaks the dwell: a level only settles on reads that worked.
    // An old message being screened disagrees with the level: neither counts
    // as settled until one of them wins.
    // More fuel than Tank size while a fill is still measured contradicts it:
    // nothing about that fill is final until a level within Tank size settles.
    if ((fill_open() || tiny_watch_) && r.capacity_conflict) rise_seen_ = true;
    if (!level_usable(r) || missing_since_ || replay_since_ || jump_since_) { level_since_ = 0; return; }
    // A long time without looking at the level (the app not running its
    // checks) is not time the level was seen to stay put: start again.
    const bool gap = level_seen_at_ && now_ - level_seen_at_ > kLevelGapMs;
    if ((!level_seen_at_ || now_ - level_seen_at_ >= kUnseenMs) && (start_low_ < 0 || r.remaining < start_low_)) {
      start_low_ = r.remaining; start_typed_ = false;
    }
    level_seen_at_ = now_ ? now_ : 1;
    if (gap) level_since_ = 0;
    if (held_ || after_fill_) {
      const double ref = held_ ? held_view_.remaining : fill_ref_;
      if (moved_by(r.remaining - ref)) rose_ = true;
    }
    if (held_ && r.remaining > held_peak_) held_peak_ = r.remaining;  // the most seen while held
    // Any read above what the open fill measured, even one that doesn't settle.
    if (fill_open() && more_than_measured(r.remaining)) rise_seen_ = true;
    // After a sub-liter Fill done: a rise the gauge can see is more fuel.
    if (tiny_watch_ && gauge_sized(r.remaining - fill_ref_)) rise_seen_ = true;
    // Settled = stayed within kSettleBand: gauge noise of a few hundredths
    // doesn't restart it, a climb or a drop does.
    if (level_since_) {
      const double lo = r.remaining < level_lo_ ? r.remaining : level_lo_, hi = r.remaining > level_hi_ ? r.remaining : level_hi_;
      if (llround(hi * 1000.) - llround(lo * 1000.) <= llround(kSettleBand * 1000.)) { level_lo_ = lo; level_hi_ = hi; level_l_ = r.remaining; return; }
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
    if (after_fill_) e_wait_ = mismatch_ || !manual;
    else if (auto_pending_) {
      // A fill finished with Manual ethanol: Auto's readings from before it
      // aren't its blend. Back in Manual, an unanswered or declined question
      // about the pumps still stands: nothing from before the fill counts.
      e_wait_ = manual ? (ask_split_ || mismatch_) : true;
      if (!manual) anchor_engine();
    } else if (!manual && unlogged_) wait_after_refill();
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
    if (!held_ || paused()) fix_step_ = FixStep::Off;
    if (fix_step_ == FixStep::Enter) { fix_enter_rows(); return; }
    if (fix_step_ == FixStep::Choose) { fix_choose_rows(); return; }
    line(plan_status(v));
    if (hold_unproven()) {
      line("Made by an earlier version: not for pumping.");
      row("Old plan's target", None, me_format_blend(held_view_.input.target_pct, 0, value_, sizeof value_), true);
      row("Cancel held plan", CancelFill);
      return;
    }
    if (held_) {
      if (fix_.on) {
        char e[32];
        snprintf(fix_text_[0], sizeof *fix_text_, "Added %s (flex + gas). Ends at about %s.", pair_text(fix_.flex_in, fix_.gas_in),
                 tenth(v.input.target_pct, e));
        line(fix_text_[0]);
      } else line("Fuel in tank still updates; the amounts do not.");
      if (!paused() && !fix_unsure_) line(range_text(range_of(v, plan_pumps_)));
      row("Held target", None, me_format_blend(held_view_.input.target_pct, 0, value_, sizeof value_), true);
      if (fix_.on) row("Still to add", None, pair_text(fix_.flex, fix_.gas), true);
      row("Done fueling: update tank", Filled);
      row("Cancel held plan", CancelFill);
      row("Correct pumped amount", Correct);
      return;
    }
    if ((v.phase == ME_READY || v.phase == ME_IMPOSSIBLE || v.phase == ME_ALREADY_IN_BAND) && !too_small(v)) {
      snprintf(range_, sizeof range_, "Reachable with this fill: E%.1f to E%.1f", v.result.min_pct, v.result.max_pct);
      line(range_);
    }
    if (resumable() || (!awaiting_level() && !last_shown()))
      line(range_text(resumable() ? range_of(last_view_, plan_pumps_) : range_of(v, x_.range[x_.station])));
    number_row("Target blend", Target, p.target);
    row("Fill", FillMode, mode_name());
    if (model_.mode() == Workspace::Mode::Partial) number_row("Fill amount", FillAmount, p.fill);
    number_row("Tolerance", Tolerance, p.tolerance);
    // Also when the recipe can't be pumped as shown: another blend may be.
    if ((v.phase == ME_IMPOSSIBLE || too_small(v)) && !awaiting_level() && !last_shown())
      row("Use closest reachable blend", Closest);
    // Start and Done show the amounts they act on (bound to the frame shown).
    if (v.phase == ME_READY && !awaiting_level()) {
      row("Start fueling: hold plan", StartFill, amounts_text(v));
      row("Done fueling: update tank", Filled, amounts_text(v));
    } else if (resumable()) {
      row("Start fueling: hold plan", StartFill, amounts_text(last_view_));
    }
    if (can_say_no_fuel()) row("No fuel added: plan again", NoFuel);
    if (asking_split()) {
      if (split_known()) row(split_about() ? "Yes, pumped about this" : "Yes, pumped as shown", SplitYes, split_text(false));
      row("No / not sure", SplitNo);
    }
  }

  void fix_enter_rows() {
    line("Totals added during this fill, not extra amounts.");
    for (unsigned i = 0; i < 2; ++i) {
      const unsigned id = i ? AddedGas : AddedFlex;
      const char* const label = i ? "Gasoline added" : "Flex fuel added";
      if (fix_in_[i] >= 0 || adjust_ == id) number_row(label, id, fix_in_[i]);
      else if (fix_.on) {
        char was[32];
        snprintf(ethanol_text_, sizeof ethanol_text_, "Enter (was %.16s)", volume(i ? fix_.gas_in : fix_.flex_in, was));
        row(label, id, ethanol_text_);
      } else row(label, id, "Not entered");
    }
    row("Fuel still available", FixFuels, fix_fuels_ == correction::Fuels::Both ? "Both" :
        fix_fuels_ == correction::Fuels::GasOnly ? "Only gasoline" : "Only flex fuel");
    row("Review correction", FixReview);
    row("Cancel correction", FixCancel);
  }
  void fix_choose_rows() {
    using correction::Kind;
    unsigned ranged = 0;
    const correction::Review r = fix_review(&ranged);
    char e[32], v[32];
    const me_view& h = held_view_;
    snprintf(fix_text_[0], sizeof *fix_text_, "Planned %s (flex + gas): %s at %s.", amounts_text(h),
             volume(h.input.final_volume, v), blend(h.input.target_pct, e));
    line(fix_text_[0]);
    const char* const in = pair_text(fix_in_[0], fix_in_[1]);
    if (r.problem == correction::Problem::None)
      snprintf(fix_text_[1], sizeof *fix_text_, "Added %s: now %s at about %s.", in, volume(r.volume, v), tenth(r.blend, e));
    else snprintf(fix_text_[1], sizeof *fix_text_, "Added %s (flex + gas).", in);
    line(fix_text_[1]);
    const correction::Finish *total = NULL, *reach = NULL, *end = NULL;
    for (unsigned i = 0; i < r.count; ++i)
      (r.finish[i].kind == Kind::Total ? total : r.finish[i].kind == Kind::Reach ? reach : end) = &r.finish[i];
    char* const why = fix_text_[2];
    const size_t n = sizeof *fix_text_;
    double added = 0;
    blend(h.input.target_pct, e);
    if (r.problem != correction::Problem::None) snprintf(why, n, "That is more than Tank size: check the amounts.");
    else if (gauge_shows_more(&added)) snprintf(why, n, "The car shows %s added: check the amounts.", volume(added, v));
    else if (ranged) snprintf(why, n, "With these pump ranges, %s could pass Max E%u.", total || reach ? "one way to finish" : "more fuel", x_.max_blend);
    else if (r.both_met && total) snprintf(why, n, "The plan can still be met. Press it to use it.");
    else if (r.both_met) snprintf(why, n, "The plan is met: nothing more to add.");
    else if (total && reach) snprintf(why, n, "%s and %s can't both be met: choose one.", e, volume(h.input.final_volume, v));
    else if (reach) snprintf(why, n, "%s needs another total than planned.", e);
    else if (r.max_withheld) snprintf(why, n, "More fuel would end above Max blend E%u.", x_.max_blend);
    else if (total) snprintf(why, n, "%s can't be reached with the fuel available.", e);
    else if (r.blend == h.input.target_pct) snprintf(why, n, "Nothing more to add for %s.", e);
    else snprintf(why, n, "%s can't be reached from here.", e);
    line(why);
    row("Change amounts", FixChange);
    char label[64];
    if (total) {
      snprintf(label, sizeof label, "Fill to %s: %s", volume(total->volume, v), tenth(total->blend, e));
      row(label, FixTotal, pair_text(total->flex, total->gas));
    }
    if (reach) {
      snprintf(label, sizeof label, "Reach %s at %s", blend(h.input.target_pct, e), volume(reach->volume, v));
      row(label, FixReach, pair_text(reach->flex, reach->gas));
    }
    if (end) {
      snprintf(label, sizeof label, "Stop here: %s", tenth(end->blend, e));
      row(label, FixEnd, end->over_max ? "Above Max blend" :
          may_pass_max(fixed_view(fix_in_[0], fix_in_[1]), plan_pumps_) ? "Could pass Max blend" : "Nothing more");
    }
    row("Cancel correction", FixCancel);
  }

  void tank_page() {
    const me_prefs& p = model_.prefs();
    const me_view r = me_get_readings(&model_.state, now_);
    line(ethanol_help());
    line(level_help());
    if (p.ethanol_manual) {
      if (model_.state.manual_ethanol_set || adjust_ == EthanolValue)
        number_row("Ethanol in tank", EthanolValue, adjust_ == EthanolValue ? draft_ : model_.state.manual_ethanol);
      else if (manual_stale_ && has_fallback_) {
        // An entry from before a fill: shown as the previous one, not the tank's.
        snprintf(ethanol_text_, sizeof ethanol_text_, "Enter new (was E%.0f)", fallback_);
        row("Ethanol in tank", EthanolValue, ethanol_text_);
      }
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
    if (x_.uncertainty) line("What each pump may hold. If known: same value twice.");
    snprintf(scratch_, sizeof scratch_, "Station %u of %u", x_.station + 1, unsigned(Workspace::Stations));
    row("Pump station", Station, scratch_);
    pump_row("Gasoline pump", Gas, p.gas, pumps_ok_ & pump_bit(x_.station, false));
    pump_row("Flex fuel pump", Flex, p.flex, pumps_ok_ & pump_bit(x_.station, true));
    // Here, with the ranges it needs, so that the Plan page is as it was.
    row("Blend uncertainty", Uncertainty, x_.uncertainty ? "On" : "Off");
    if (x_.uncertainty) {
      static const char* const names[] = {"Gasoline, lowest", "Gasoline, highest", "Flex fuel, lowest", "Flex fuel, highest"};
      const PumpRange& r = x_.range[x_.station];
      for (unsigned i = 0; i < 4; ++i) {
        const double posted = i < 2 ? p.gas : p.flex;
        const bool outside = r.at(i) >= 0 && (i % 2 ? r.at(i) < posted : r.at(i) > posted);
        if (r.at(i) < 0 && adjust_ != Range + i) row(names[i], Range + i, "Not set");
        else if (outside && adjust_ != Range + i) {
          snprintf(scratch_, sizeof scratch_, "E%d: check", r.at(i));
          row(names[i], Range + i, scratch_);
        } else number_row(names[i], Range + i, r.at(i));
      }
    }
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

  // A default nobody confirmed says so instead of looking like a set value.
  void pump_row(const char* label, unsigned id, double value, bool confirmed) {
    if (confirmed || adjust_ == id) { number_row(label, id, value); return; }
    char e[32], shown[48];
    snprintf(shown, sizeof shown, "%s: confirm", blend(value, e));
    row(label, id, shown);  // rows copy their text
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

  // History's amounts: one decimal, or two for an amount that would show as
  // 0.0 but isn't zero (a top-up of a few hundredths; review follow-up).
 public:
  static int amount_decimals(double x) { return x > 0 && llround(x * 10.) == 0 ? 2 : 1; }
 private:
  // Fills, newest first, with the engine's reading once a drive checked them.
  void history_page() {
    const me_prefs& p = model_.prefs();
    if (!p.history_count) { line("No fills yet. Each Fill done is listed here."); return; }
    line("Newest first. After a drive the engine's reading is added.");
    // A corrected fill's amounts are the driver's, not the plan's: all of
    // them, or the last part as the corrected recipe had it.
    unsigned notes = 0;
    for (unsigned i = 0; i < p.history_count && i < ME_HISTORY_COUNT; ++i) notes |= x_.note[i];
    if (notes) line(notes == Workspace::Adjusted ? "Adjusted: flex + gas, part entered, part estimated." :
                    notes == Workspace::Entered ? "Entered: flex + gas as you entered them." :
                                                  "Flex + gas. Entered: by you. Adjusted: part estimated.");
    const double unit = model_.gallons() ? Workspace::LitersPerUsGallon : 1;
    for (unsigned i = 0; i < p.history_count && i < ME_HISTORY_COUNT; ++i) {
      const me_fill_record& r = p.history[i];
      const double hf = r.flex_ml / 1000. / unit, hg = r.gas_ml / 1000. / unit;
      const char* const unit_name = model_.gallons() ? "gal" : "L";
      if (x_.note[i])
        snprintf(hist_label_, sizeof hist_label_, "E%.0f %s:  %.*f + %.*f %s", r.predicted_mp / 1000.,
                 x_.note[i] == Workspace::Entered ? "entered" : "adjusted", amount_decimals(hf), hf, amount_decimals(hg), hg, unit_name);
      else
      snprintf(hist_label_, sizeof hist_label_, "E%.0f plan:  %.*f flex + %.*f gas %s", r.predicted_mp / 1000.,
               amount_decimals(hf), hf, amount_decimals(hg), hg, unit_name);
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
    const bool pumps_change = !same_value(Gas, p.gas) || !same_value(Flex, p.flex) ||
                              (x_.uncertainty && !(x_.range[x_.station] == x_.range[next]));
    if (!model_.update_prefs(p)) { notice_ = "Station not changed."; return; }
    // Other pumps make another recipe: the last plan no longer applies.
    if (pumps_change) plan_changed(Station);
    x_.station = next;
    x_.station_gas[next] = model_.prefs().gas; x_.station_flex[next] = model_.prefs().flex;
    x_.station_mask |= 1u << next;
    if (pumps_pending()) snprintf(status_, sizeof status_, "Station %u: confirm both pump blends.", next + 1);
    else snprintf(status_, sizeof status_, "Station %u: gasoline E%.0f, flex E%.0f.", next + 1, p.gas, p.flex);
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
    memmove(x_.note + 1, x_.note, (ME_HISTORY_COUNT - 1) * sizeof *x_.note);
    x_.note[0] = x_.check_note;
    x_.observed[0] = fill_observed_ >= 0 && fill_observed_ <= 200 ? fill_observed_ : -1;
    me_fill_record r = {};
    r.flex_ml = uint32_t(x_.check_flex_l * 1000. + .5);
    r.gas_ml = uint32_t(x_.check_gas_l * 1000. + .5);
    r.predicted_mp = uint32_t(x_.check_target * 1000. + .5);
    const bool check = matches && !p.ethanol_manual;
    r.status = check ? ME_FILL_MATCHED : ME_FILL_UNVERIFIED;
    p.history[0] = r; p.history_count = n + 1;
    x_.check = model_.update_prefs(p) && check ? 2 : 0;
    fill_open_ = true;  // this fill is the one still being measured
    c_run_.reset();
  }
  // No fuel went in: an earlier fill's check that was underway carries on.
  void set_check_aside() {
    x_.prev_valid = true; x_.prev_station = x_.check_station; x_.prev_suggest = x_.suggest_flex;
    x_.prev_level = x_.check_level; x_.prev_e0 = x_.check_e0; x_.prev_gas = x_.check_gas; x_.prev_flex = x_.check_flex;
    x_.prev_flex_l = x_.check_flex_l; x_.prev_gas_l = x_.check_gas_l; x_.prev_target = x_.check_target;
    x_.prev_from = x_.check_from;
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
    if (!keeps_baseline_) { owed_.valid = false; return; }
    auto_pending_ = true;
    // What that earlier fill owes, as a unit: if no fuel goes in now, it
    // comes back whole (restore_owed); if fuel does, it is the new fill's
    // starting blend (corroborate). The oldest one set aside stays.
    if (!owed_.valid) {
      owed_.valid = true; owed_.mismatch = mismatch_;
      owed_.ref = fill_ref_; owed_.added = fill_added_; owed_.blend = fill_blend_; owed_.eref = e_ref_; owed_.ealt = e_alt_;
      owed_.from = e_ref_from_;
    }
  }
  void resume_prev_check() {
    const me_prefs& p = model_.prefs();
    // (A Manual fill confirmed with Yes is matched but never checked: only
    // its pumps and split come back.)
    const bool waiting = x_.prev_valid && p.history_count && p.history[0].status == ME_FILL_MATCHED &&
                         !(p.ethanol_manual && yes_watch_);
    // A finished check's estimate set aside: it is back as it was.
    // So does one set aside for a fill still watched (no check underway).
    const bool finished = x_.prev_valid && !waiting;
    x_.prev_valid = false;
    if (finished) {
      x_.check = 0; x_.check_station = x_.prev_station; x_.suggest_flex = x_.prev_suggest;
      x_.check_level = x_.prev_level; x_.check_e0 = x_.prev_e0; x_.check_gas = x_.prev_gas; x_.check_flex = x_.prev_flex;
      x_.check_flex_l = x_.prev_flex_l; x_.check_gas_l = x_.prev_gas_l; x_.check_target = x_.prev_target;
    x_.check_from = x_.prev_from;
      return;
    }
    if (!waiting) { x_.check = 0; return; }
    x_.check = 2; x_.check_station = x_.prev_station; x_.suggest_flex = x_.prev_suggest;
    x_.check_level = x_.prev_level; x_.check_e0 = x_.prev_e0; x_.check_gas = x_.prev_gas; x_.check_flex = x_.prev_flex;
    x_.check_flex_l = x_.prev_flex_l; x_.check_gas_l = x_.prev_gas_l; x_.check_target = x_.prev_target;
    x_.check_from = x_.prev_from;
    // The whole mistaken fill is undone: the checked fill's own level and
    // amount are what a later rise is measured against again.
    fill_ref_ = x_.check_level; fill_added_ = x_.check_flex_l + x_.check_gas_l;
    fill_blend_ = x_.check_target; e_ref_ = x_.check_e0; e_ref_from_ = x_.check_from;
    fill_open_ = x_.observed[0] >= 0;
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
    // A higher level not settled yet (or arriving) may be more of this fill:
    // nothing is recorded or suggested until it settles one way or the other.
    if (rise_seen_ || level_arriving() || tiny_watch_) return;
    // The car's level must be read just now and settled: through a gap or a
    // restart of its feed, more fuel may still be on its way.
    if (!model_.prefs().level_manual && !(level_read_now() && level_settled())) return;
    if (model_.prefs().level_manual && level_unproven_) return;  // switched to Manual: waits for an entry
    {
      const me_view r = me_get_readings(&model_.state, now_);
      if (!model_.prefs().level_manual && (r.capacity_conflict || conflict_latched_)) return;  // contradicts the tank
      if (r.has_level && !model_.prefs().level_manual && more_than_measured(r.remaining)) return;
    }
    const double e = c_run_.e;
    me_prefs p = model_.prefs();
    if (!p.history_count || p.history[0].status != ME_FILL_MATCHED) { x_.check = 0; return; }
    // The reading before the fill came from another source (or isn't known to
    // be from the same one): the two can't show what went in. The fill stays
    // in History with its measured amount, unchecked, and no pump is
    // estimated from it (review B2-04).
    if (x_.check_from != c_run_.from()) {
      retire_check();
      fill_open_ = false; short_fill_ = false; yes_watch_ = false;
      notice_ = dash_notice_ = kSourceChanged;
      if (store_) persist();
      return;
    }
    p.history[0].measured_mp = uint32_t(e * 1000. + .5);
    p.history[0].status = ME_FILL_VERIFIED;
    if (!model_.update_prefs(p)) return;
    x_.check = 0; c_run_.reset(); check_new_ = true;
    // Verified: the fill is closed. A later rise is fuel of its own.
    fill_open_ = false; short_fill_ = false; yes_watch_ = false;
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
    // Flex must be at least a quarter of the fuel added: with less, a small
    // error in the gasoline pump's blend (multiplied by gas/flex) moves the
    // estimate more than the reading can tell apart.
    if (x.check_flex_l * 3 < x.check_gas_l) return -1;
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
    if (fix_.on || fix_unsure_) return "Corrected fill";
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
           model_.mode() == Workspace::Mode::Partial ? "Partial fill" : "Minimum for target";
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
      case Level::Manual: return "Engine ethanol, manual level";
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
  // The reading in use isn't MHD's: the tune's blend may differ from it.
  // After a busy answer the last good one is still in use.
  bool own_value() const { return ok_source_ != engine::Source::Mhd; }
  const char* ethanol_short() const {
    switch (ethanol()) {
      case Ethanol::NoAccess: return "No engine data";
      case Ethanol::NotAllowed: return "Update NBT Manager";
      case Ethanol::NoMhd: return "No engine reading";
      case Ethanol::NoAnswer: return "No answer";
      case Ethanol::Unreadable: return "Unreadable";
      default: return "Waiting for engine";
    }
  }
  // NULL with Manual ethanol: the page then has only the fuel level's line.
  const char* ethanol_help() const {
    switch (ethanol()) {
      case Ethanol::Manual: return NULL;
      case Ethanol::Ready:
        return own_value() ? "Not MHD's value: not used. Set Manual and enter it." :
                             "Ethanol in tank updates from the engine (MHD).";
      case Ethanol::NoAccess: return "Engine data is off for this app. Or use Manual.";
      case Ethanol::NotAllowed: return "Reading MHD ethanol needs NBT Manager 0.45 or later.";
      case Ethanol::NoMhd: return "The engine gives no ethanol reading. Use Manual.";
      case Ethanol::NoAnswer: return "No engine answer (ignition off?). Or use Manual.";
      case Ethanol::Unreadable: return "Could not read the engine's ethanol. Use Manual.";
      default: return "Waiting for the engine's ethanol reading.";
    }
  }
  const char* plan_status(const me_view& v) {
    if (hold_unproven()) return old_plan_text();
    if (paused()) return paused_for_level() ? kPausedNoLevel : "Plan paused: more fuel than Tank size. Check Tank page.";
    if (resumable()) return "Last plan kept: Start fueling holds it again.";
    if (awaiting_level() && v.phase != ME_TANK_CAPACITY_CONFLICT) return awaiting_text();
    if (held_ && fix_unsure_) return kFixAgain;
    if (held_ && fix_.on) return fix_.flex + fix_.gas > 0 ? "Corrected: add what is shown below, then Done." : "Corrected: nothing more to add. Press Done.";
    if (held_) return "Fueling: plan held. Amounts stay as planned.";
    const me_view r = me_get_readings(&model_.state, now_);
    switch (v.phase) {
      case ME_READY: return "Plan ready. Amounts are on the dashboard.";
      case ME_ALREADY_IN_BAND: return "The tank is already within tolerance of the target.";
      case ME_IMPOSSIBLE:
        if (range_over(v)) {
          snprintf(status_, sizeof status_, "Could reach E%d with these pump ranges, over Max E%u.", int(ceil(v.result.max_pct - 1e-9)), x_.max_blend);
          return status_;
        }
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
        if (range_over(v)) { *what = "Could pass Max"; *detail = "Choose a lower target"; return; }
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
        case Ethanol::NotAllowed: *what = "Ethanol refused"; *detail = "Update NBT Manager"; return;
        case Ethanol::NoMhd: *what = "No engine ethanol"; *detail = "Set Manual on Tank page"; return;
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
    if (held_ && fix_unsure_) return kFixAgain;
    if (held_ && fix_.on) return fix_.flex + fix_.gas > 0 ? kFixAdd : kFixNothing;
    if (held_) return "Plan held while fueling";
    if (v.phase != ME_READY) {
      const me_view r = me_get_readings(&model_.state, now_);
      if (!r.has_ethanol) {
        switch (ethanol()) {
          case Ethanol::Manual: return "Enter ethanol in tank (Tank page)";
          case Ethanol::NoAccess: return "Engine data not allowed in NBT Manager";
          case Ethanol::NotAllowed: return "Engine data needs NBT Manager 0.45 or later";
          case Ethanol::NoMhd: return "No engine ethanol: use Manual (Tank page)";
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
      case FillAmount: case Remaining: case Capacity: case AddedFlex: case AddedGas: return volume(value, out);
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
    guess_ = false; edit_shown_ = false;
    const me_view r = me_get_readings(&model_.state, now_);
    switch (id) {
      case Target: draft_ = p.target; break;
      case FillAmount: draft_ = p.fill; break;
      case Tolerance: draft_ = p.tolerance; break;
      case Capacity: draft_ = p.capacity > 0 ? p.capacity : factory_liters(); break;
      case Gas: draft_ = p.gas; break;
      case Flex: draft_ = p.flex; break;
      case MaxBlend: draft_ = x_.max_blend; break;
      case AddedFlex: case AddedGas: {
        // Pressing at once enters what is shown: none, or the last total.
        const unsigned i = id == AddedGas ? 1 : 0;
        draft_ = fix_in_[i] >= 0 ? fix_in_[i] : fix_.on ? (i ? fix_.gas_in : fix_.flex_in) : 0;
        notice_ = draft_ > 0 ? "Turn to the total added so far, then press." : "None added? Press again. Or turn to the total.";
        break;
      }
      // Start from what is known: the last entry, else a sensible guess.
      case EthanolValue:
        if (model_.state.manual_ethanol_set) draft_ = model_.state.manual_ethanol;
        // An entry from before a fill is where the editor starts, not a
        // value: it has to be turned to (and back) before it counts.
        else if (has_fallback_) { draft_ = fallback_; guess_ = manual_stale_; }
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
        if (range_row(id)) {
          double lo, hi;
          range_limits(id, &lo, &hi);
          const int set = x_.range[x_.station].at(id - Range);
          // Not set: from the posted value; a press without a turn keeps it to that.
          draft_ = set >= 0 ? set : (id - Range) % 2 ? lo : hi;
          if (draft_ < lo) draft_ = lo;
          if (draft_ > hi) draft_ = hi;
          notice_ = "Turn to the value, then press.";
          break;
        }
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
    int times = streak_ >= 4 ? 5 : 1;
    const me_prefs& p = model_.prefs();
    double lo = 0, hi = 100, unit = 1;
    if (adjust_ == AddedFlex || adjust_ == AddedGas) {
      // Read off the pump: one click is 0.01, a quick turn 0.1, a long one
      // 0.5, on round values so that slowing down lands where wanted.
      unit = 0.01 * (model_.gallons() ? Workspace::LitersPerUsGallon : 1);
      hi = p.capacity;
      times = streak_ >= 12 ? 50 : streak_ >= 4 ? 10 : 1;
      unit *= times; times = 1;
    } else if (is_volume(adjust_)) {
      unit = model_.gallons() ? 0.1 * Workspace::LitersPerUsGallon : 0.5;
      hi = adjust_ == Capacity ? 200 : p.capacity;
      lo = adjust_ == Capacity ? 1 * Workspace::LitersPerUsGallon : adjust_ == FillAmount ? unit : 0;
    } else if (adjust_ == Tolerance) {
      hi = 10;
    } else if (adjust_ == Target) {
      hi = x_.max_blend;
    } else if (adjust_ == MaxBlend) {
      lo = 1;
    } else if (range_row(adjust_)) {
      range_limits(adjust_, &lo, &hi);
    }
    // Move to the next step in the units shown: from 60 L in gallons, one
    // click up is 15.9 gal, not 15.85 + 0.1.
    const double n = draft_ / unit;
    draft_ = (dir > 0 ? floor(n + 1e-6) + times : ceil(n - 1e-6) - times) * unit;
    if (draft_ < lo) draft_ = lo;
    if (draft_ > hi) draft_ = hi;
  }
  // A pump's lowest value is at most the one the recipe uses, its highest at
  // least that: so a range is never reversed.
  void range_limits(unsigned id, double* lo, double* hi) const {
    const unsigned i = id - Range;
    const double posted = i < 2 ? model_.prefs().gas : model_.prefs().flex;
    *lo = i % 2 ? ceil(posted - 1e-9) : 0; *hi = i % 2 ? 100 : floor(posted + 1e-9);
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
      default:
        if (!range_row(id)) return false;
        now = x_.range[x_.station].at(id - Range); break;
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
      case AddedFlex: case AddedGas:
        if (!(value >= 0 && value <= p.capacity)) return false;
        fix_in_[id == AddedGas ? 1 : 0] = correction::milli(value);
        return true;
      case Remaining: {
        const bool ok = me_manual(&model_.state, 0, value) != 0;
        if (!ok) return false;
        rise_seen_ = false;  // the entered level is the amount now
        if (after_fill_) {
          measured_fill(value);  // a level entered after the fill measures it
          if (level_unsure_) { level_unsure_ = false; anchor_engine(); }  // that fill's amount covers it
        } else if (level_unsure_) {
          resolve_unsure(value);  // after a Cancel: fuel went in, or none did
        } else if (fill_open() && more_than_measured(value)) {
          more_fuel(value);  // more than was measured
        } else {
          entered_level(value);  // less: fuel used since the fill
        }
        return true;
      }
      case EthanolValue: {
        const bool ok = me_manual(&model_.state, 1, value) != 0;
        // An entry settles Manual; Auto still owes the engine's new blend.
        if (ok && (e_wait_ || after_fill_ || level_unsure_) && !stale_wait_) auto_pending_ = true;
        if (ok) { e_wait_ = false; mismatch_ = false; ask_split_ = false; manual_stale_ = false; stale_wait_ = false; }  // the blend, entered after the fill
        if (ok) {  // watched from the level it was entered at (saved with it)
          const me_view lr = me_get_readings(&model_.state, now_);
          unlogged_low_ = lr.has_level && !lr.capacity_conflict && !model_.prefs().level_manual && level_read_now()
                              ? lr.remaining : -1;
          low_restored_ = false; prov_low_ = -1;
          start_typed_ = true;
        }
        // Entered once the fill is over, it is that fill's blend from now on:
        // a later fill counts from it, never from a plan's estimate it replaced.
        if (ok && !after_fill_) fill_blend_ = value;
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
        // So does one set aside (a mistaken Start/Done): No fuel never revives it.
        if (edited && x_.prev_valid && x_.prev_station == x_.station) x_.prev_suggest = -1;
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
        if (!(value >= 1 && value <= 200) || (held_ && !hold_unproven() && value < p.capacity)) return false;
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
        if (range_row(id)) {
          double lo, hi;
          range_limits(id, &lo, &hi);
          if (!(value >= lo && value <= hi)) return false;
          x_.range[x_.station].at(id - Range) = int(value + .5);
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
    const bool compact = dash_art::narrow(width, height);
    const double yscale = compact ? height / 480.0 : scale;
    const Fonts ff = dash_art::layout_fonts(compact, w.fonts);
    const int ox = (width - int(1280 * scale)) / 2, oy = (height - int(480 * yscale)) / 2;
    const auto px = [&](double n) { return int(n * scale + 0.5); };
    const auto py = [&](double n) { return int(n * yscale + 0.5); };
    const uint32_t bg = 0x0d1013, panel = 0x1a1f23, stroke = 0x3f484f, white = 0xeff3f7,
                   muted = 0xa6b0b9, cyan = 0x74cdef, field = 0x23292e, accent = m.model_.accent_rgb();
    bool ok = draw::box(w.screen, 0, 0, width, height, bg, LV_OPA_COVER, 0) != NULL;
    const auto box = [&](int x, int y, int bw, int bh, uint32_t color) {
      const int ww = px(x + bw) - px(x), hh = py(y + bh) - py(y);
      if (ww && hh) ok = draw::box(w.screen, ox + px(x), oy + py(y), ww, hh, color, LV_OPA_COVER, px(3)) && ok;
    };
    const auto text_px = [&](int x_px, int y, int width_px, const char* text, uint32_t color,
                             const lv_font_t* font, lv_text_align_t align) {
      if (!text || !text[0]) return;
      lv_obj_t* node = draw::label(w.screen, text, font, color, ox + x_px,
                                   oy + py(y) - lv_font_get_line_height(font) / 2, width_px);
      if (node) lv_obj_set_style_text_align(node, align, 0);
      else ok = false;
    };
    const auto text = [&](int x, int y, int tw, const char* s, uint32_t color, const lv_font_t* font,
                          lv_text_align_t align) { text_px(px(x), y, px(tw), s, color, font, align); };

    // The dashboard's mark and name, at the same place, so opening a page moves neither.
    const dash_art::Bounds& mark = dash_art::logo;
    ok = dash_art::add(w.screen, ox + px(mark.x), oy + (compact ? py(mark.y + mark.h * 0.5) - px(mark.h * 0.5) : px(mark.y)),
                       px(mark.x + mark.w) - px(mark.x), px(mark.y + mark.h) - px(mark.y), -1) && ok;
    text(74, 27, 620, "MEthanol   |   Fuel settings", white, ff.item, LV_TEXT_ALIGN_LEFT);
    box(36, 51, 1208, 2, stroke);
    box(36, 51, 128, 2, accent);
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
      text(66, y, 250, page_name(i), here ? accent : white, ff.item, LV_TEXT_ALIGN_LEFT);
    }
    text(378, 91, 840, page_name(m.screen_), white, ff.item, LV_TEXT_ALIGN_LEFT);
    int y = 127;
    for (size_t i = 0; i < m.lines_; ++i) { text(378, y, 840, m.lines_text_[i], muted, ff.line, LV_TEXT_ALIGN_LEFT); y += 30; }
    if (m.notice_) { text(378, y, 840, m.notice_, accent, ff.line, LV_TEXT_ALIGN_LEFT); y += 30; }
    y += 8;
    const int row_height = 40;
    const size_t visible = y < 412 ? size_t((412 - y) / row_height) + 1 : 1;
    const size_t count = m.rows_.count();
    const size_t first = w.focus >= visible ? w.focus - visible + 1 : 0;
    m.drawn_first_ = first; m.drawn_end_ = first + visible < count ? first + visible : count;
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
      text_px(px(text_x), y, px(860 - text_x), item.text, m.muted_[i] ? muted : white, ff.line, LV_TEXT_ALIGN_LEFT);
      const bool picked = swatch && theme::choice(id - Accent).rgb == accent;
      text_px(px(860), y, px(344), item.value, editing || picked ? accent : muted, ff.line, LV_TEXT_ALIGN_RIGHT);
      y += row_height;
    }
    box(0, 433, 1280, 2, stroke);
    text(36, 457, 480, m.sources_name(), muted, ff.line, LV_TEXT_ALIGN_LEFT);
    text(480, 457, 764, m.adjust_ != None ? "Turn to change  |  Press to save  |  BACK cancels" :
         m.categories_ ? "Turn: page  |  Press: open  |  " ME_DASHBOARD_KEY ": dashboard" :
         m.screen_ == History ? "Turn to scroll  |  BACK: pages" :
                         "Turn to choose  |  Press to change  |  BACK: pages",
         muted, ff.line, LV_TEXT_ALIGN_RIGHT);
    return ok ? 0 : -1;
  }
};

}  // namespace methanol
#endif
