// SPDX-License-Identifier: MPL-2.0
#ifndef ME_WORKSPACE_HPP
#define ME_WORKSPACE_HPP
#include "core/methanol_state.h"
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
  enum { FillMemoWords = 12, Mew3Bytes = ME_PREF_BYTES + 20,
         PreferenceBytes = Mew3Bytes + FillMemoWords * 4, LegacyPreferenceBytes = ME_PREF_BYTES + 12 };
  // The fueling state. Volumes in liters, blends in percent. plan_* is the
  // held plan, or the plan the last Fill done followed.
  struct FillMemo {
    enum { AfterFill = 1, EthanolWait = 2, Mismatch = 4, LastPlan = 8, Held = 16, ManualLevel = 32, All = 63 };
    uint32_t flags = 0;
    double fill_ref = 0, fill_added = 0, fill_blend = 0, e_ref = 0;
    double plan_remaining = 0, plan_final = 0, plan_target = 0, plan_ethanol = 0, plan_flex = 0, plan_gas = 0;
    double manual_level = 0;  // Fuel in tank as entered by hand (ManualLevel)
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
    memcpy(out, "MEW4", 4);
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
    put32(out + 4, accent_);
    put32(out + 12, manager_accent_);
    const bool ethanol = state.prefs.ethanol_manual && state.manual_ethanol_set &&
                         state.manual_ethanol >= 0 && state.manual_ethanol <= 100;
    put32(out + 8, ethanol ? uint32_t(state.manual_ethanol * 1000. + .5) + 1 :
                   state.prefs.ethanol_manual ? 0 : fallback_ethanol_);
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
    if (size == PreferenceBytes) {
      if (memcmp(data, "MEW4", 4) || get32(data + size - 4) != checksum(data, size - 4)) return false;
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
      if (memo.flags & ~uint32_t(FillMemo::All)) return false;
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
    state.prefs = p; accent_ = accent; saved_ethanol_ = ethanol; manager_accent_ = manager;
    ethanol_choice_ = choice; memo_ = memo; return true;
  }
private:
  uint32_t accent_;
  uint32_t saved_ethanol_;  // milli-percent + 1; 0 = none
  uint32_t manager_accent_;
  uint32_t fallback_ethanol_;  // milli-percent + 1; 0 = none
  bool ethanol_choice_;
  FillMemo memo_;
  static constexpr double kMemoMax = 1000.;  // liters or percent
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
