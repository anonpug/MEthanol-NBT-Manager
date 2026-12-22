// SPDX-License-Identifier: MPL-2.0
#ifndef ME_WORKSPACE_HPP
#define ME_WORKSPACE_HPP
#include "core/methanol_state.h"
#include "blend_range.hpp"
#include "theme.hpp"
#include <string.h>

namespace methanol {
struct Workspace {
  enum class Mode { Full, Partial, Minimum };
  static constexpr uint32_t DefaultAccent = theme::DefaultAccent;
  static constexpr double LitersPerUsGallon = 3.785411784;
  // MEW2 adds to MEW1 (accent + preferences) the entered tank ethanol and
  // the NBT Manager accent setting that was in effect when it was written.
  // MEW3 is MEW2's layout written by a version where the ethanol source
  // (Auto from the engine, or Manual) is the driver's choice: before it,
  // ethanol_manual was always 1. Its ethanol is the last hand-entered value,
  // kept as Manual's fallback while Auto is in use.
  // MEW4 adds to MEW3 the fueling state (FillMemo), so a restart between
  // Start fill, Fill done and the drive keeps the held plan, the last plan
  // and the waits after a fill.
  // MEW5 adds the Extras: the dashboard's target buttons, the tune's max
  // blend, three pump stations, and the fill being checked against the
  // engine's reading after a drive. MEW6 adds the station a check belongs
  // to, an earlier check set aside while a Fill done is unresolved, and the
  // amount the car measured for each fill in the history. MEW7 is MEW6's
  // layout with two more meanings: a check whose pump station is unknown
  // (loaded from MEW5), and an ethanol entered by hand after a Fill done.
  // It is written to its own file (preference_store.cpp), so an older build
  // never reads or replaces it. MEW8 is MEW7's layout with more fueling
  // flags and, in MEW7's reserved last word, the pump blends the held or
  // last plan was made with; it too has its own file. MEW9 is MEW8 plus
  // eight words before the checksum (Mew9Words): more fueling state (a
  // hand-entered blend from before a fill, the fill History is still
  // checking, an earlier fill's blend Auto still owes), in its own file.
  // MEWE is MEWD (MEW9's layout) plus four words before the checksum
  // (MewEWords): whether Tank size and Max blend were confirmed, which source
  // each kept ethanol value came from, the engine's blend last accepted as
  // the tank's, and the fuel level since then. It too has its own file.
  // MEWF is MEWE plus ten words before the checksum (MewFWords): a held
  // plan's mid-fill correction (what the driver entered as pumped so far and
  // what is still to add), which History entries were corrected, each
  // station's pump ranges, the ones the kept plan was made with, and whether
  // Blend uncertainty is on. Its own file too.
  enum { FillMemoWords = 12, Mew5ExtraWords = 16, ExtraWords = 34, Mew9Words = 8, MewEWords = 4, MewFWords = 10, Mew3Bytes = ME_PREF_BYTES + 20,
         Mew4Bytes = Mew3Bytes + FillMemoWords * 4, Mew5Bytes = Mew4Bytes + Mew5ExtraWords * 4,
         Mew8Bytes = Mew4Bytes + ExtraWords * 4, MewDBytes = Mew8Bytes + Mew9Words * 4,
         MewEBytes = MewDBytes + MewEWords * 4, PreferenceBytes = MewEBytes + MewFWords * 4,
         LegacyPreferenceBytes = ME_PREF_BYTES + 12 };
  enum { Stations = 3, Buttons = 4 };
  // Where a kept ethanol value came from. Values from two sources can't be
  // compared: one engine value may be right where another isn't.
  enum Origin { Unknown = 0, FromMhd = 1, FromBmw = 2, FromObd = 3, ByHand = 4, Origins = 5 };
  // How a History entry's amounts are known: the plan's (0), the driver's
  // entry plus the corrected recipe's rest, or all entered by the driver.
  enum Note { Planned = 0, Adjusted = 1, Entered = 2, Notes = 3 };
  struct Extras {
    unsigned buttons[Buttons] = {30, 40, 50, 60};  // the dashboard's target buttons (E%)
    unsigned max_blend = 100;                      // the tune's max blend; 100 = no limit
    unsigned station = 0;                          // the pump station in use
    unsigned station_mask = 0;                     // stations with saved blends
    double station_gas[Stations] = {}, station_flex[Stations] = {};
    // A fill being checked: 1 = Fill done, its level not measured yet;
    // 2 = measured and matching, waiting for the engine's settled reading.
    unsigned check = 0;
    double check_level = 0, check_e0 = 0, check_gas = 0, check_flex = 0;  // before the fill, and the pumps
    double check_flex_l = 0, check_gas_l = 0, check_target = 0;           // what the plan added and made
    unsigned check_station = 0;  // the pump station the checked fill used; Stations = unknown
    double suggest_flex = -1;  // the flex pump blend the last check points to; -1 = none
    // A check underway set aside at Fill done, until the fill is known.
    bool prev_valid = false;
    unsigned prev_station = 0;
    double prev_level = 0, prev_e0 = 0, prev_gas = 0, prev_flex = 0, prev_flex_l = 0, prev_gas_l = 0, prev_target = 0;
    double prev_suggest = -1;
    // What the car measured going in, per history entry (liters); -1 = not measured.
    double observed[ME_HISTORY_COUNT] = {-1, -1, -1, -1, -1, -1, -1, -1};
    // MEWE: where check_e0 and prev_e0 came from (Origin).
    unsigned check_from = Unknown, prev_from = Unknown;
    // MEWF: Note for each History entry, and for the fill not in it yet.
    unsigned note[ME_HISTORY_COUNT] = {};
    unsigned check_note = 0;
    // MEWF: Blend uncertainty (off unless turned on) and each station's pump
    // ranges, kept while it is off.
    bool uncertainty = false;
    PumpRange range[Stations];
  };
  const Extras& extras() const { return extras_; }
  void set_extras(const Extras& x) { extras_ = x; }
  // The fueling state. Volumes in liters, blends in percent. plan_* is the
  // held plan, or the plan the last Fill done followed.
  struct FillMemo {
    // EthanolEntered: Ethanol in tank entered by hand after the Fill done, so
    // the fill's planned blend never replaces it.
    enum { AfterFill = 1, EthanolWait = 2, Mismatch = 4, LastPlan = 8, Held = 16, ManualLevel = 32,
           EthanolEntered = 64, Cancelled = 128, Rose = 256, V7All = 511,
           // MEW8: a fill completed with Manual ethanol whose blend the engine
           // hasn't confirmed (Auto waits for it), and a fuel level left in
           // doubt by a Cancel (more fuel reported, then less or none).
           // And with Manual ethanol and the car's level: a fill whose amount
           // matched, waiting for the driver to say the two pumps' amounts were
           // pumped as shown (the gauge sees only the total).
           AutoPending = 512, LevelUnsure = 1024, AskSplit = 2048, All = 4095 };
    uint32_t flags = 0;
    double fill_ref = 0, fill_added = 0, fill_blend = 0, e_ref = 0;
    double plan_remaining = 0, plan_final = 0, plan_target = 0, plan_ethanol = 0, plan_flex = 0, plan_gas = 0;
    double manual_level = 0;  // Fuel in tank as entered by hand (ManualLevel)
    double plan_gas_pct = -1, plan_flex_pct = -1;  // the plan's pump blends; -1 = unknown (before MEW8)
    // MEW9. ManualStale: the hand-entered blend (the record's ethanol word)
    // is from before a fill: only where the editor starts. StaleWait: the
    // wait for an entry that set up. FillOpen: History's newest fill is the
    // one still being measured or checked. Owed: an earlier fill's blend Auto
    // still owes, set aside by a Done or Cancel not yet known to have added
    // fuel (OwedMismatch: that blend is unknown). YesWatch: the split was just
    // confirmed; a rise before the level settles again is part of that fill.
    // RiseSeen: the car reported more than the fill measured, not settled yet.
    // ShortFill: the fill was measured short of its plan (more may still settle).
    enum { ManualStale = 1, StaleWait = 2, FillOpen = 4, Owed = 8, OwedMismatch = 16, YesWatch = 32,
           RiseSeen = 64, ShortFill = 128, All2 = 255,
           TinyWatch = 256, All10 = 511,  // TinyWatch: MEWA and later
           // MEWB and MEWC. LegacyPending: an older build's blend wait, which
           // accepts only the plan's blend or a long steady one, still on.
           // HeldRise: the held plan saw a rise the gauge can show (1 L+).
           LegacyPending = 512, HeldRise = 1024, All11 = 2047 };
    uint32_t flags2 = 0;
    bool v9 = false;  // decoded from MEW9, MEWA or MEWB (flags2 and the words below are known)
    bool v10 = false;  // decoded from MEWA or MEWB (written by 0.4.0-beta.10 or later: its state is its own)
    bool v11 = false;  // decoded from MEWB or MEWC
    bool v13 = false;  // decoded from MEWD (0.4.0-beta.14 or later: the level word below is its own)
    double low = -1;   // MEWD: the lowest settled level the planner tracks (a closed fill's, or since Manual ethanol was entered); -1 none
    bool v12 = false;  // decoded from MEWC or MEWD (written by 0.4.0-beta.13 or later: 0.4.0-beta.11 and
                       // beta.12 both wrote MEWB, so a MEWB record may still carry older state)
    double owed_ref = 0, owed_added = 0, owed_blend = 0, owed_eref = 0;
    double owed_ealt = -1, e_alt = -1;  // a second blend that is not the new one; -1 = none
    // MEWE. The driver confirmed Tank size and Max blend; fuel went in that no
    // Start fill or Fill done accounts for (Auto waits for a long steady blend).
    bool v14 = false;  // decoded from MEWE: the fields below are known
    bool tank_confirmed = false, max_confirmed = false, unlogged = false;
    // MEWE's last word, zero before 1.0.0: which pump blends the driver
    // entered or confirmed (bit n station n's gasoline, bit 3 + n its flex).
    unsigned pumps_confirmed = 0;
    // Where e_ref, owed_eref, plan_ethanol and settled came from (Origin).
    unsigned e_ref_from = Unknown, owed_from = Unknown, plan_from = Unknown, settled_from = Unknown;
    double settled = -1;      // the engine's blend last accepted as the tank's; -1 none
    double settled_low = -1;  // the lowest settled level (L) since; -1 none
    // MEWF. The held plan's correction: FixOn with its kind and the fuels
    // available, or FixUnsure (entered, but to be entered again). Liters.
    enum { FixOn = 1, FixUnsure = 2, FixKindShift = 2, FixFuelsShift = 4 };
    unsigned fix = 0;
    double fix_flex_in = 0, fix_gas_in = 0, fix_flex = 0, fix_gas = 0;
    PumpRange plan_range;  // the pump ranges the held or last plan was made with
  };
  const FillMemo& fill_memo() const { return memo_; }
  void set_fill_memo(const FillMemo& m) { memo_ = m; }
  // A default instance has no view context until the runtime supplies one.
  me_state state;
  Workspace() : accent_(DefaultAccent), saved_ethanol_(0), manager_accent_(0), fallback_ethanol_(0),
                ethanol_choice_(false) { me_init(&state); }
  const me_prefs& prefs() const { return state.prefs; }
  Mode mode() const {
    return prefs().minimum ? Mode::Minimum : prefs().fill > 0 ? Mode::Partial : Mode::Full;
  }
  bool gallons() const { return prefs().units == 0; }
  double display_volume(double liters) const { return gallons() ? liters / LitersPerUsGallon : liters; }
  double liters_from_display(double input) const { return gallons() ? input * LitersPerUsGallon : input; }
  bool set_gallons(bool use_gallons) {
    auto p = prefs(); p.units = use_gallons ? 0u : 1u;
    return update_prefs(p);
  }
  uint32_t accent_rgb() const { return accent_; }
  bool set_accent_rgb(uint32_t rgb) {
    if (rgb > 0xffffffu || !may_edit()) return false;
    accent_ = rgb; return true;
  }
  bool may_edit() const {
    return state.visible && state.focused && !state.blocked && !state.locked;
  }
  me_view view(uint64_t now) const { return me_get(&state, now); }
  bool set_mode(Mode next, uint64_t now) {
    (void)now;
    auto p = prefs();
    if (next == Mode::Partial && p.fill <= 0) return false;
    p.minimum = next == Mode::Minimum ? 1u : 0u;
    if (next != Mode::Partial) p.fill = 0;
    return update_prefs(p);
  }
  bool set_partial_fill(double added_liters) {
    if (!(added_liters > 0)) return false;
    auto p = prefs(); p.minimum = 0; p.fill = added_liters;
    return update_prefs(p);
  }
  bool update_prefs(const me_prefs& next) { return me_update_prefs(&state, &next) != 0; }
  bool save_profile(unsigned slot) { return me_profile(&state, slot, 1) != 0; }
  bool load_profile(unsigned slot) { return me_profile(&state, slot, 0) != 0; }
  bool save_target(unsigned slot) { return me_saved_target(&state, slot, 1) != 0; }
  bool load_target(unsigned slot) { return me_saved_target(&state, slot, 0) != 0; }
  bool smart_target(uint64_t now) { return me_smart_target(&state, now) != 0; }
  bool lock(uint64_t now) { return me_lock(&state, now) != 0; }
  bool reset(uint64_t now) { return me_reset(&state, now) != 0; }
  bool begin_verify(uint64_t now) { return me_begin_verify(&state, now) != 0; }
  bool verify_fill(uint64_t now) { return me_verify_fill(&state, now) != 0; }
  bool discard_fill(uint64_t now) { return me_discard_fill(&state, now) != 0; }

  // NBT Manager's accent setting as last seen (0 = unknown). An accent the
  // driver picks in the app is kept only while this setting is unchanged.
  uint32_t manager_accent() const { return manager_accent_; }
  void note_manager_accent(uint32_t rgb) { if (rgb <= 0xffffffu) manager_accent_ = rgb; }

  // The ethanol in the tank as last entered by hand, from a decoded record.
  // It is a reading, not a preference: the caller decides whether to use it.
  bool saved_ethanol(double* pct) const {
    if (!saved_ethanol_ || !pct) return false;
    *pct = (saved_ethanol_ - 1) / 1000.;
    return true;
  }

  // True when the record says which ethanol source the driver picked (MEW3).
  bool ethanol_choice_saved() const { return ethanol_choice_; }
  // The hand-entered tank ethanol to keep while the source is Auto.
  void set_fallback_ethanol(double pct) {
    fallback_ethanol_ = pct >= 0 && pct <= 100 ? uint32_t(pct * 1000. + .5) + 1 : 0;
  }

  // Persistence excludes samples, confirmations and context, and of the
  // readings keeps only a hand-entered tank ethanol. Load only on startup,
  // before any vehicle or view context has been applied.
  bool encode(unsigned char* out, unsigned size) const {
    if (!out || size != PreferenceBytes || !me_encode_prefs(&prefs(), out + 16)) return false;
    memcpy(out, "MEWF", 4);
    if (!encode_extras(out + Mew4Bytes - 4)) return false;
    put32(out + Mew4Bytes - 4 + 132, pump_word(memo_.plan_gas_pct, memo_.plan_flex_pct));
    {
      const double values[FillMemoWords - 1] = {memo_.fill_ref, memo_.fill_added, memo_.fill_blend, memo_.e_ref,
          memo_.plan_remaining, memo_.plan_final, memo_.plan_target, memo_.plan_ethanol, memo_.plan_flex, memo_.plan_gas,
          memo_.manual_level};
      unsigned char* m = out + Mew3Bytes - 4;
      put32(m, memo_.flags & FillMemo::All);
      for (unsigned i = 0; i < FillMemoWords - 1; ++i)
        put32(m + 4 + i * 4, values[i] >= 0 && values[i] <= kMemoMax ? uint32_t(values[i] * 1000. + .5) : 0);
      if (memo_.flags & ~uint32_t(FillMemo::All)) return false;
    }
    {
      if (memo_.flags2 & ~uint32_t(FillMemo::All11)) return false;
      unsigned char* n = out + Mew8Bytes - 4;
      const double owed[4] = {memo_.owed_ref, memo_.owed_added, memo_.owed_blend, memo_.owed_eref};
      put32(n, memo_.flags2);
      for (unsigned i = 0; i < 4; ++i) put32(n + 4 + i * 4, milli(owed[i]));
      put32(n + 20, plus_one(memo_.owed_ealt));
      put32(n + 24, plus_one(memo_.e_alt));
      put32(n + 28, memo_.low >= 0 && memo_.low <= kMemoMax ? uint32_t(memo_.low * 1000. + .5) + 1 : 0);  // MEWD: the level word (reserved, zero, before it)
    }
    {
      const unsigned from[6] = {extras_.check_from, extras_.prev_from, memo_.e_ref_from, memo_.owed_from,
                                memo_.plan_from, memo_.settled_from};
      uint32_t w = (memo_.tank_confirmed ? 1u : 0u) | (memo_.max_confirmed ? 2u : 0u) | (memo_.unlogged ? 4u : 0u);
      for (unsigned i = 0; i < 6; ++i) {
        if (from[i] >= Origins) return false;
        w |= uint32_t(from[i]) << (8 + i * 4);
      }
      unsigned char* n = out + MewDBytes - 4;
      put32(n, w);
      put32(n + 4, plus_one(memo_.settled));
      put32(n + 8, memo_.settled_low >= 0 && memo_.settled_low <= kMemoMax ? uint32_t(memo_.settled_low * 1000. + .5) + 1 : 0);
      if (memo_.pumps_confirmed > 63) return false;
      put32(n + 12, memo_.pumps_confirmed);
    }
    {
      if (!valid_fix(memo_.fix, extras_.check_note)) return false;
      uint32_t notes = 0;
      for (unsigned i = 0; i < ME_HISTORY_COUNT; ++i) {
        if (extras_.note[i] >= Notes) return false;
        notes |= uint32_t(extras_.note[i]) << (i * 2);
      }
      unsigned char* n = out + MewEBytes - 4;
      const double in[4] = {memo_.fix_flex_in, memo_.fix_gas_in, memo_.fix_flex, memo_.fix_gas};
      put32(n, memo_.fix | extras_.check_note << 8 | notes << 16);
      for (unsigned i = 0; i < 4; ++i) put32(n + 4 + i * 4, milli(in[i]));
      for (unsigned i = 0; i < Stations; ++i) if (!put_range(n + 20 + i * 4, extras_.range[i])) return false;
      if (!put_range(n + 32, memo_.plan_range)) return false;
      put32(n + 36, extras_.uncertainty);
    }
    put32(out + 4, accent_);
    put32(out + 12, manager_accent_);
    const bool ethanol = state.prefs.ethanol_manual && state.manual_ethanol_set &&
                         state.manual_ethanol >= 0 && state.manual_ethanol <= 100;
    // A blend from before a fill is kept as the editor's start (ManualStale).
    put32(out + 8, ethanol ? uint32_t(state.manual_ethanol * 1000. + .5) + 1 :
                   state.prefs.ethanol_manual && !(memo_.flags2 & FillMemo::ManualStale) ? 0 : fallback_ethanol_);
    put32(out + size - 4, checksum(out, size - 4));
    return true;
  }
  bool decode(const unsigned char* data, unsigned size) {
    if (!data || state.opened || state.visible || state.focused ||
        state.blocked || state.last_frame || state.locked || state.verifying) return false;
    me_prefs p;
    uint32_t accent = DefaultAccent, ethanol = 0, manager = 0;
    bool choice = false;
    FillMemo memo;
    Extras extras;
    if (size == PreferenceBytes || size == MewEBytes || size == MewDBytes || size == Mew8Bytes || size == Mew5Bytes || size == Mew4Bytes) {
      const bool v15 = size == PreferenceBytes;
      const bool v14 = v15 || size == MewEBytes;
      const bool v9 = v14 || size == MewDBytes;
      const bool v8 = v9 || (size == Mew8Bytes && !memcmp(data, "MEW8", 4));
      const bool v7 = v8 || (size == Mew8Bytes && !memcmp(data, "MEW7", 4));
      const bool v13 = v14 || (v9 && !memcmp(data, "MEWD", 4));
      const bool v12 = v13 || (v9 && !memcmp(data, "MEWC", 4));
      const bool v11 = v12 || (v9 && !memcmp(data, "MEWB", 4));
      const bool v10 = v11 || (v9 && !memcmp(data, "MEWA", 4));
      const char* tag = v15 ? "MEWF" : v14 ? "MEWE" : v13 ? "MEWD" : v12 ? "MEWC" : v11 ? "MEWB" : v10 ? "MEWA" : v9 ? "MEW9" : size == Mew8Bytes ? (v8 ? "MEW8" : v7 ? "MEW7" : "MEW6") : size == Mew5Bytes ? "MEW5" : "MEW4";
      if (memcmp(data, tag, 4) || get32(data + size - 4) != checksum(data, size - 4)) return false;
      if (size != Mew4Bytes &&
          !decode_extras(data + Mew4Bytes - 4, size == Mew5Bytes ? 5 : v8 ? 8 : v7 ? 7 : 6, &extras)) return false;
      if (v9) {
        const unsigned char* n = data + Mew8Bytes - 4;
        memo.v9 = true; memo.v10 = v10; memo.v11 = v11; memo.v12 = v12; memo.v13 = v13;
        memo.flags2 = get32(n);
        if (memo.flags2 & ~uint32_t(v11 ? FillMemo::All11 : v10 ? FillMemo::All10 : FillMemo::All2) || (!v13 && get32(n + 28)))
          return false;
        if (v13) {
          const uint32_t lw = get32(n + 28);
          if (lw > uint32_t(kMemoMax * 1000.) + 1) return false;
          memo.low = lw ? (lw - 1) / 1000. : -1;
        }
        double* owed[4] = {&memo.owed_ref, &memo.owed_added, &memo.owed_blend, &memo.owed_eref};
        for (unsigned i = 0; i < 4; ++i) {
          const uint32_t v = get32(n + 4 + i * 4);
          if (v > uint32_t(kMemoMax * 1000.)) return false;
          *owed[i] = v / 1000.;
        }
        if (!un_plus_one(get32(n + 20), &memo.owed_ealt) || !un_plus_one(get32(n + 24), &memo.e_alt)) return false;
      }
      if (v14) {
        const unsigned char* n = data + MewDBytes - 4;
        const uint32_t w = get32(n), low = get32(n + 8);
        if ((w & ~0xffffff07u) || low > uint32_t(kMemoMax * 1000.) + 1 || get32(n + 12) > 63 ||
            !un_plus_one(get32(n + 4), &memo.settled)) return false;
        unsigned* const from[6] = {&extras.check_from, &extras.prev_from, &memo.e_ref_from, &memo.owed_from,
                                   &memo.plan_from, &memo.settled_from};
        for (unsigned i = 0; i < 6; ++i) {
          *from[i] = (w >> (8 + i * 4)) & 15u;
          if (*from[i] >= Origins) return false;
        }
        memo.v14 = true;
        memo.tank_confirmed = w & 1u; memo.max_confirmed = w & 2u; memo.unlogged = w & 4u;
        memo.pumps_confirmed = get32(n + 12);
        memo.settled_low = low ? (low - 1) / 1000. : -1;
      }
      if (v15) {
        const unsigned char* n = data + MewEBytes - 4;
        const uint32_t w = get32(n);
        memo.fix = w & 0xff; extras.check_note = (w >> 8) & 0xff;
        if (!valid_fix(memo.fix, extras.check_note)) return false;
        for (unsigned i = 0; i < ME_HISTORY_COUNT; ++i) {
          extras.note[i] = (w >> (16 + i * 2)) & 3u;
          if (extras.note[i] >= Notes) return false;
        }
        double* const in[4] = {&memo.fix_flex_in, &memo.fix_gas_in, &memo.fix_flex, &memo.fix_gas};
        for (unsigned i = 0; i < 4; ++i) {
          const uint32_t v = get32(n + 4 + i * 4);
          if (v > uint32_t(kMemoMax * 1000.)) return false;
          *in[i] = v / 1000.;
        }
        for (unsigned i = 0; i < Stations; ++i) if (!get_range(n + 20 + i * 4, &extras.range[i])) return false;
        if (!get_range(n + 32, &memo.plan_range) || get32(n + 36) > 1) return false;
        extras.uncertainty = get32(n + 36) != 0;
      }
      if (v8 && !unpump_word(get32(data + Mew4Bytes - 4 + 132), &memo.plan_gas_pct, &memo.plan_flex_pct)) return false;
      const unsigned char* m = data + Mew3Bytes - 4;
      memo.flags = get32(m);
      double* values[FillMemoWords - 1] = {&memo.fill_ref, &memo.fill_added, &memo.fill_blend, &memo.e_ref,
          &memo.plan_remaining, &memo.plan_final, &memo.plan_target, &memo.plan_ethanol, &memo.plan_flex, &memo.plan_gas,
          &memo.manual_level};
      for (unsigned i = 0; i < FillMemoWords - 1; ++i) {
        const uint32_t v = get32(m + 4 + i * 4);
        if (v > uint32_t(kMemoMax * 1000.)) return false;
        *values[i] = v / 1000.;
      }
      if (memo.flags & ~uint32_t(v8 ? FillMemo::All : v7 ? FillMemo::V7All :
                                      FillMemo::All & ~(FillMemo::EthanolEntered | FillMemo::Cancelled | FillMemo::Rose)))
        return false;
      choice = true;
      accent = get32(data + 4); ethanol = get32(data + 8); manager = get32(data + 12);
      if (accent > 0xffffffu || ethanol > 100001 || manager > 0xffffffu ||
          !me_decode_prefs(data + 16, ME_PREF_BYTES, &p)) return false;
    } else if (size == Mew3Bytes || size == LegacyPreferenceBytes) {
      const bool v2 = size == Mew3Bytes;
      const bool v3 = v2 && !memcmp(data, "MEW3", 4);
      if ((!v3 && memcmp(data, v2 ? "MEW2" : "MEW1", 4)) || get32(data + size - 4) != checksum(data, size - 4)) return false;
      choice = v3;
      accent = get32(data + 4);
      if (v2) { ethanol = get32(data + 8); manager = get32(data + 12); }
      if (accent > 0xffffffu || ethanol > 100001 || manager > 0xffffffu ||
          !me_decode_prefs(data + (v2 ? 16 : 8), ME_PREF_BYTES, &p)) return false;
    } else if (!me_decode_prefs(data, size, &p)) {
      return false;
    }
    state.prefs = p; accent_ = theme::from_saved(accent); saved_ethanol_ = ethanol;
    manager_accent_ = theme::from_saved_manager(manager);
    ethanol_choice_ = choice; memo_ = memo; extras_ = extras; return true;
  }
private:
  uint32_t accent_;
  uint32_t saved_ethanol_;  // milli-percent + 1; 0 = none
  uint32_t manager_accent_;
  uint32_t fallback_ethanol_;  // milli-percent + 1; 0 = none
  bool ethanol_choice_;
  FillMemo memo_;
  Extras extras_;
  static constexpr double kMemoMax = 1000.;  // liters or percent
  // Nothing, FixUnsure alone, or FixOn with a known kind and choice of fuels.
  static bool valid_fix(unsigned fix, unsigned note) {
    const unsigned kind = (fix >> FillMemo::FixKindShift) & 3u, fuels = (fix >> FillMemo::FixFuelsShift) & 3u;
    return note < Notes && (!fix || fix == FillMemo::FixUnsure ||
                            (fix < 64 && (fix & 3u) == FillMemo::FixOn && kind < 3 && fuels < 3));
  }
  // One byte each for gasoline low, high, flex low, high: percent + 1, 0 = not set.
  static bool range_ok(const PumpRange& r) {
    for (unsigned i = 0; i < 4; ++i) if (r.at(i) < -1 || r.at(i) > 100) return false;
    return (r.gas_lo < 0 || r.gas_hi < 0 || r.gas_lo <= r.gas_hi) && (r.flex_lo < 0 || r.flex_hi < 0 || r.flex_lo <= r.flex_hi);
  }
  static bool put_range(unsigned char* out, const PumpRange& r) {
    for (unsigned i = 0; i < 4; ++i) out[i] = static_cast<unsigned char>(r.at(i) + 1);
    return range_ok(r);
  }
  static bool get_range(const unsigned char* in, PumpRange* r) {
    for (unsigned i = 0; i < 4; ++i) r->at(i) = int(in[i]) - 1;
    return range_ok(*r);
  }
  static uint32_t milli(double v) { return v >= 0 && v <= kMemoMax ? uint32_t(v * 1000. + .5) : 0; }
  // A blend that may be absent: milli-percent + 1, 0 = none.
  static uint32_t plus_one(double e) { return e >= 0 && e <= 100 ? uint32_t(e * 1000. + .5) + 1 : 0; }
  static bool un_plus_one(uint32_t w, double* e) {
    if (w > 100001) return false;
    *e = w ? (w - 1) / 1000. : -1;
    return true;
  }
  bool encode_extras(unsigned char* m) const {
    const Extras& x = extras_;
    for (unsigned i = 0; i < Buttons; ++i) if (x.buttons[i] > 100) return false;
    if (x.max_blend < 1 || x.max_blend > 100 || x.station >= Stations || x.station_mask > 7 || x.check > 2) return false;
    put32(m, x.buttons[0] | x.buttons[1] << 8 | x.buttons[2] << 16 | uint32_t(x.buttons[3]) << 24);
    put32(m + 4, x.max_blend | x.station << 8 | x.station_mask << 16 | x.check << 24);
    for (unsigned i = 0; i < Stations; ++i) { put32(m + 8 + i * 8, milli(x.station_gas[i])); put32(m + 12 + i * 8, milli(x.station_flex[i])); }
    // Stations = unknown (a check loaded from MEW5), for either record.
    if (x.check_station > Stations || x.prev_station > Stations) return false;
    // The checked fill's inputs stay after the check: a suggestion is only
    // offered while its station's pumps still match them.
    const double c[7] = {x.check_level, x.check_e0, x.check_gas, x.check_flex, x.check_flex_l, x.check_gas_l, x.check_target};
    for (unsigned i = 0; i < 7; ++i) put32(m + 32 + i * 4, milli(c[i]));
    put32(m + 60, suggest_word(x.suggest_flex) | uint32_t(x.check_station + 1) << 24);
    put32(m + 64, x.prev_valid ? 1u | uint32_t(x.prev_station + 1) << 8 : 0);
    const double q[7] = {x.prev_level, x.prev_e0, x.prev_gas, x.prev_flex, x.prev_flex_l, x.prev_gas_l, x.prev_target};
    for (unsigned i = 0; i < 7; ++i) put32(m + 68 + i * 4, x.prev_valid ? milli(q[i]) : 0);
    put32(m + 96, x.prev_valid ? suggest_word(x.prev_suggest) : 0);
    for (unsigned i = 0; i < ME_HISTORY_COUNT; ++i)
      put32(m + 100 + i * 4, x.observed[i] >= 0 && x.observed[i] <= 200 ? uint32_t(x.observed[i] * 1000. + .5) + 1 : 0);
    put32(m + 132, 0);
    return true;
  }
  // The plan's pump blends in tenths: bit 31 set when known.
  static uint32_t pump_word(double gas, double flex) {
    if (!(gas >= 0 && gas <= 100 && flex >= 0 && flex <= 100)) return 0;
    return 0x80000000u | uint32_t(gas * 10. + .5) | uint32_t(flex * 10. + .5) << 11;
  }
  static bool unpump_word(uint32_t w, double* gas, double* flex) {
    if (!w) return true;
    if ((w & ~(0x80000000u | 0x3fffffu)) || !(w & 0x80000000u)) return false;
    const uint32_t g = w & 0x7ff, f = (w >> 11) & 0x7ff;
    if (g > 1000 || f > 1000) return false;
    *gas = g / 10.; *flex = f / 10.;
    return true;
  }
  static uint32_t suggest_word(double e) { return e >= 0 && e <= 100 ? uint32_t(e * 1000. + .5) + 1 : 0; }
  static bool decode_extras(const unsigned char* m, unsigned version, Extras* out) {
    Extras x;
    const uint32_t b = get32(m), f = get32(m + 4);
    for (unsigned i = 0; i < Buttons; ++i) x.buttons[i] = (b >> (i * 8)) & 0xff;
    x.max_blend = f & 0xff; x.station = (f >> 8) & 0xff; x.station_mask = (f >> 16) & 0xff; x.check = f >> 24;
    for (unsigned i = 0; i < Buttons; ++i) if (x.buttons[i] > 100) return false;
    if (x.max_blend < 1 || x.max_blend > 100 || x.station >= Stations || x.station_mask > 7 || x.check > 2) return false;
    for (unsigned i = 0; i < Stations; ++i) {
      const uint32_t g = get32(m + 8 + i * 8), fl = get32(m + 12 + i * 8);
      if (g > 100000 || fl > 100000) return false;
      if ((x.station_mask & (1u << i)) && g + 10 > fl) return false;
      x.station_gas[i] = g / 1000.; x.station_flex[i] = fl / 1000.;
    }
    double* c[7] = {&x.check_level, &x.check_e0, &x.check_gas, &x.check_flex, &x.check_flex_l, &x.check_gas_l, &x.check_target};
    for (unsigned i = 0; i < 7; ++i) {
      const uint32_t v = get32(m + 32 + i * 4);
      if (v > uint32_t(kMemoMax * 1000.)) return false;
      *c[i] = v / 1000.;
    }
    const uint32_t s = get32(m + 60);
    if (version == 5) {
      // MEW5 kept no station for a check: it stays unknown (its engine
      // reading still goes into the history, but no station gets a pump
      // estimate from it), and a suggestion is dropped.
      if (s > 100001) return false;
      x.check_station = Stations;
      x.suggest_flex = -1;
      *out = x;
      return true;
    }
    const uint32_t low = s & 0xffffff, st = s >> 24;
    if (low > 100001 || st < 1 || st > (version >= 7 ? Stations + 1u : unsigned(Stations))) return false;
    x.check_station = st - 1;
    x.suggest_flex = low ? (low - 1) / 1000. : -1;
    const uint32_t pf = get32(m + 64);
    if (pf & ~0xff01u) return false;
    x.prev_valid = pf & 1;
    if (x.prev_valid) {
      const uint32_t ps = (pf >> 8) & 0xff;
      if (ps < 1 || ps > (version >= 7 ? Stations + 1u : unsigned(Stations))) return false;
      x.prev_station = ps - 1;
    } else if (pf) return false;
    double* q[7] = {&x.prev_level, &x.prev_e0, &x.prev_gas, &x.prev_flex, &x.prev_flex_l, &x.prev_gas_l, &x.prev_target};
    for (unsigned i = 0; i < 7; ++i) {
      const uint32_t v = get32(m + 68 + i * 4);
      if (v > uint32_t(kMemoMax * 1000.)) return false;
      *q[i] = v / 1000.;
    }
    const uint32_t ps = get32(m + 96);
    if (ps > 100001) return false;
    x.prev_suggest = ps ? (ps - 1) / 1000. : -1;
    for (unsigned i = 0; i < ME_HISTORY_COUNT; ++i) {
      const uint32_t v = get32(m + 100 + i * 4);
      if (v > 200001) return false;
      x.observed[i] = v ? (v - 1) / 1000. : -1;
    }
    if (version < 8 && get32(m + 132)) return false;  // MEW8: the plan's pumps (decode())
    *out = x;
    return true;
  }
  static uint32_t checksum(const unsigned char* data, unsigned size) {
    uint32_t hash = 2166136261u;
    for (unsigned i = 0; i < size; ++i) { hash ^= data[i]; hash *= 16777619u; }
    return hash;
  }
  static void put32(unsigned char* data, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) data[i] = static_cast<unsigned char>(value >> (i * 8));
  }
  static uint32_t get32(const unsigned char* data) {
    uint32_t value = 0;
    for (unsigned i = 0; i < 4; ++i) value |= uint32_t(data[i]) << (i * 8);
    return value;
  }
};
}  // namespace methanol
#endif
