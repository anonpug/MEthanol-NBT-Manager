// SPDX-License-Identifier: MPL-2.0
#include "workspace.hpp"
#include <assert.h>
#include <math.h>

using methanol::Workspace;

static bool near(double a, double b) { return fabs(a - b) < 1e-6; }

int main() {
  Workspace w;
  assert(w.gallons() && w.prefs().capacity == 0);
  assert(w.accent_rgb() == Workspace::DefaultAccent);
  assert(near(w.display_volume(3.785411784), 1));
  assert(near(w.liters_from_display(1), 3.785411784));
  assert(w.view(10).phase == ME_WAITING);
  assert(!w.set_gallons(false) && !w.set_accent_rgb(0x123456));
  assert(!w.set_partial_fill(10) && !w.save_profile(0));
  assert(!w.lock(10));

  me_context(&w.state, 1, 1, 0, 20);
  assert(w.view(21).phase == ME_SET_CAPACITY);
  auto p = w.prefs();
  p.capacity = 60;
  p.gas = 10;
  p.flex = 85;
  p.target = 30;
  p.ethanol_manual = 1;
  p.level_manual = 1;
  assert(w.update_prefs(p));
  assert(!w.set_mode(Workspace::Mode::Partial, 22));
  assert(!w.set_partial_fill(-1));
  assert(w.set_gallons(false));
  assert(near(w.display_volume(15), 15));
  assert(w.set_accent_rgb(0x123456) && !w.set_accent_rgb(0x1000000));
  assert(w.save_target(0) && w.save_profile(0));
  assert(!w.save_profile(ME_PROFILE_COUNT) && !w.load_target(1));
  p = w.prefs(); p.target = 40; p.gas = 5; p.flex = 70;
  assert(w.update_prefs(p));
  assert(w.load_profile(0) && w.load_target(0));
  assert(w.prefs().gas == 10 && w.prefs().flex == 85 && w.prefs().target == 30);
  assert(me_manual(&w.state, 1, 20));
  assert(me_manual(&w.state, 0, 20));
  assert(me_confirm(&w.state, 1, 1, 1, 22));
  assert(w.mode() == Workspace::Mode::Full && w.view(22).phase == ME_READY);
  assert(near(w.view(22).input.final_volume, 60));
  assert(w.set_partial_fill(20) && w.mode() == Workspace::Mode::Partial);
  assert(w.view(22).phase == ME_READY && near(w.view(22).input.final_volume, 40));
  assert(w.set_partial_fill(41) && w.view(22).phase == ME_FULL);
  assert(w.set_mode(Workspace::Mode::Minimum, 22) && w.mode() == Workspace::Mode::Minimum);
  assert(w.view(22).phase == ME_READY);
  assert(near(w.view(22).input.final_volume, 20 + 40.0 / 11.0));
  assert(w.lock(22) && w.view(22).phase == ME_LOCKED);
  assert(w.prefs().history_count == 1 && !w.set_gallons(true));
  assert(w.begin_verify(23));
  assert(w.prefs().history[0].status == ME_FILL_MATCHED);
  assert(!w.verify_fill(23));
  assert(me_manual(&w.state, 1, 33) && me_confirm(&w.state, 1, 0, 0, 24));
  assert(w.verify_fill(24) && w.prefs().history[0].measured_mp == 33000);

  unsigned char bytes[Workspace::PreferenceBytes];
  assert(w.encode(bytes, sizeof bytes));
  Workspace restored;
  assert(restored.decode(bytes, sizeof bytes));
  assert(!restored.gallons() && restored.accent_rgb() == 0x123456);
  assert(restored.mode() == Workspace::Mode::Minimum);
  assert(restored.prefs().history[0].status == ME_FILL_VERIFIED);
  assert(restored.prefs().profile_mask == 1 && restored.prefs().saved_mask == 1);
  assert(restored.view(25).phase == ME_WAITING);
  assert(!restored.state.manual_ethanol_set && !restored.state.active_confirmed);
  assert(!w.decode(bytes, sizeof bytes));
  bytes[4] ^= 1;
  assert(!restored.decode(bytes, sizeof bytes));
  assert(restored.accent_rgb() == 0x123456);

  double kept = 0;
  const bool entered = w.prefs().ethanol_manual && w.state.manual_ethanol_set;
  assert(restored.saved_ethanol(&kept) == entered && (!entered || kept == w.state.manual_ethanol));

  {  // MEWE's words: confirmations, where each ethanol value came from, the
     // accepted blend and the level since. A record that breaks them is refused.
    Workspace a = w;
    Workspace::Extras x = a.extras();
    x.check_from = Workspace::FromMhd; x.prev_from = Workspace::FromBmw;
    a.set_extras(x);
    Workspace::FillMemo m = a.fill_memo();
    m.tank_confirmed = true; m.unlogged = true; m.pumps_confirmed = 0x2a;
    m.e_ref_from = Workspace::FromObd; m.owed_from = Workspace::ByHand; m.settled_from = Workspace::FromMhd;
    m.settled = 41; m.settled_low = 12.345;
    a.set_fill_memo(m);
    unsigned char rec[Workspace::PreferenceBytes], again[Workspace::PreferenceBytes];
    assert(a.encode(rec, sizeof rec) && !memcmp(rec, "MEWF", 4));
    Workspace b;
    assert(b.decode(rec, sizeof rec));
    const Workspace::FillMemo& n = b.fill_memo();
    assert(n.v14 && n.v13 && n.tank_confirmed && !n.max_confirmed && n.unlogged && n.pumps_confirmed == 0x2a);
    assert(b.extras().check_from == Workspace::FromMhd && b.extras().prev_from == Workspace::FromBmw);
    assert(n.e_ref_from == Workspace::FromObd && n.owed_from == Workspace::ByHand && n.plan_from == Workspace::Unknown &&
           n.settled_from == Workspace::FromMhd);
    assert(n.settled == 41 && n.settled_low > 12.3449 && n.settled_low < 12.3451);
    assert(b.encode(again, sizeof again) &&
           !memcmp(rec + Workspace::MewDBytes - 4, again + Workspace::MewDBytes - 4, Workspace::MewEWords * 4));
    const struct { unsigned at; unsigned char value; } bad[] = {
        {0, 0x0f}, {1, 0x51}, {3, 0xf0}, {7, 0x7f}, {11, 0x7f}, {12, 64}, {13, 1}};
    for (const auto& c : bad) {
      memcpy(again, rec, sizeof rec);
      again[Workspace::MewDBytes - 4 + c.at] = c.value;
      uint32_t sum = 2166136261u;
      for (unsigned i = 0; i < sizeof again - 4; ++i) { sum ^= again[i]; sum *= 16777619u; }
      for (unsigned i = 0; i < 4; ++i) again[sizeof again - 4 + i] = static_cast<unsigned char>(sum >> (i * 8));
      assert(!Workspace().decode(again, sizeof again));
    }
  }

  {  // MEWF's words: a held plan's correction and History's notes.
    Workspace a = w;
    Workspace::Extras x = a.extras();
    x.note[0] = Workspace::Entered; x.note[7] = Workspace::Adjusted; x.check_note = Workspace::Adjusted;
    a.set_extras(x);
    typedef Workspace::FillMemo F;
    F m = a.fill_memo();
    m.fix = F::FixOn | 2u << F::FixKindShift | 1u << F::FixFuelsShift;
    m.fix_flex_in = 13.627; m.fix_gas_in = 0.5; m.fix_flex = 0; m.fix_gas = 3.283;
    assert(!a.extras().uncertainty && a.extras().range[1] == methanol::PumpRange());  // off unless turned on
    x.uncertainty = true; x.range[1].flex_lo = 70; x.range[1].flex_hi = 100; x.range[2].gas_lo = 0;
    a.set_extras(x);
    m.plan_range.gas_lo = 0; m.plan_range.gas_hi = 10; m.plan_range.flex_lo = m.plan_range.flex_hi = 85;
    a.set_fill_memo(m);
    unsigned char rec[Workspace::PreferenceBytes], again[Workspace::PreferenceBytes];
    assert(a.encode(rec, sizeof rec));
    Workspace b;
    assert(b.decode(rec, sizeof rec));
    const F& n = b.fill_memo();
    assert(n.fix == m.fix && n.fix_flex_in == 13.627 && n.fix_gas_in == 0.5 && n.fix_flex == 0 && n.fix_gas == 3.283);
    assert(b.extras().note[0] == Workspace::Entered && b.extras().note[1] == Workspace::Planned &&
           b.extras().note[7] == Workspace::Adjusted && b.extras().check_note == Workspace::Adjusted);
    assert(b.extras().uncertainty && b.extras().range[0] == methanol::PumpRange() && b.extras().range[1] == x.range[1] &&
           b.extras().range[2] == x.range[2] && n.plan_range == m.plan_range);
    const struct { unsigned at; unsigned char value; } bad[] = {{0, 4}, {0, 3}, {0, 0x0d}, {0, 0x31}, {0, 0x41}, {1, 3}, {2, 3}, {7, 0x7f}, {20, 102}, {35, 200}, {36, 2}, {39, 1}};
    for (const auto& c : bad) {
      memcpy(again, rec, sizeof rec);
      again[Workspace::MewEBytes - 4 + c.at] = c.value;
      uint32_t sum = 2166136261u;
      for (unsigned i = 0; i < sizeof again - 4; ++i) { sum ^= again[i]; sum *= 16777619u; }
      for (unsigned i = 0; i < 4; ++i) again[sizeof again - 4 + i] = static_cast<unsigned char>(sum >> (i * 8));
      assert(!Workspace().decode(again, sizeof again));
    }
  }

  // The previous wrapped record (MEW1: no tank ethanol) still decodes.
  unsigned char legacy[Workspace::LegacyPreferenceBytes];
  assert(w.encode(bytes, sizeof bytes));
  memcpy(legacy, "MEW1", 4);
  memcpy(legacy + 4, bytes + 4, 4);
  memcpy(legacy + 8, bytes + 16, ME_PREF_BYTES);
  uint32_t hash = 2166136261u;
  for (unsigned i = 0; i < sizeof legacy - 4; ++i) { hash ^= legacy[i]; hash *= 16777619u; }
  for (unsigned i = 0; i < 4; ++i) legacy[sizeof legacy - 4 + i] = static_cast<unsigned char>(hash >> (i * 8));
  Workspace older;
  assert(older.decode(legacy, sizeof legacy) && older.accent_rgb() == 0x123456 && !older.saved_ethanol(&kept));
  // A color of the palette before 1.0.0 becomes the one that replaced it, also
  // when it was NBT Manager's setting: its "lavender" and "rose" now read as
  // the default there, which is no new choice.
  const uint32_t O = Workspace::DefaultAccent;
  const uint32_t paler[][3] = {{O, O, O}, {0x60aaec, 0x00a3ff, 0x00a3ff}, {0x9ee0a3, 0x39ff14, 0x39ff14},
                               {0xc5b5ff, 0xa033ff, O}, {0xef7777, 0xff1435, O}};
  for (const auto& c : paler) {
    Workspace before = w, after;
    unsigned char saved[Workspace::PreferenceBytes];
    assert(before.set_accent_rgb(c[0])); before.note_manager_accent(c[0]);
    assert(before.encode(saved, sizeof saved) && after.decode(saved, sizeof saved));
    assert(after.accent_rgb() == c[1] && after.manager_accent() == c[2]);
  }
  legacy[0] = 'X';
  assert(!Workspace().decode(legacy, sizeof legacy));

  unsigned char original[ME_PREF_BYTES];
  assert(me_encode_prefs(&w.prefs(), original));
  Workspace migrated;
  assert(migrated.decode(original, sizeof original));
  assert(migrated.accent_rgb() == Workspace::DefaultAccent && !migrated.gallons());
  assert(w.reset(26));  // a new fueling session clears confirmations and manual readings
  assert(!w.state.active_confirmed && !w.state.manual_ethanol_set);
  me_context(&w.state, 1, 0, 0, 27);  // focus lost: nothing is available or editable
  assert(w.view(27).phase == ME_WAITING && !w.set_partial_fill(5));
}
