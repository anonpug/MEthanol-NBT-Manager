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
  enum { PreferenceBytes = ME_PREF_BYTES + 12 };
  // Only the runtime may supply positively verified Park + zero speed.
  // A default instance has no verified vehicle context.
  me_state state;
  Workspace() : accent_(DefaultAccent) { me_init(&state); }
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
    return state.visible && state.focused && state.parked && !state.blocked && !state.locked;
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

  // Persistence excludes samples, confirmations and context. Load only on
  // startup, before any vehicle or view context has been applied.
  bool encode(unsigned char* out, unsigned size) const {
    if (!out || size != PreferenceBytes || !me_encode_prefs(&prefs(), out + 8)) return false;
    memcpy(out, "MEW1", 4);
    put32(out + 4, accent_);
    put32(out + size - 4, checksum(out, size - 4));
    return true;
  }
  bool decode(const unsigned char* data, unsigned size) {
    if (!data || state.opened || state.visible || state.focused || state.parked ||
        state.blocked || state.last_frame || state.locked || state.verifying) return false;
    me_prefs p;
    uint32_t accent = DefaultAccent;
    if (size == PreferenceBytes) {
      if (memcmp(data, "MEW1", 4) || get32(data + size - 4) != checksum(data, size - 4)) return false;
      accent = get32(data + 4);
      if (accent > 0xffffffu || !me_decode_prefs(data + 8, ME_PREF_BYTES, &p)) return false;
    } else if (!me_decode_prefs(data, size, &p)) {
      return false;
    }
    state.prefs = p; accent_ = accent; return true;
  }
private:
  uint32_t accent_;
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
