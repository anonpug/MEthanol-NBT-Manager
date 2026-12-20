// SPDX-License-Identifier: MPL-2.0
// Settings records written by MEthanol 0.4.0-beta.2 (v0.4.0-beta.2, 81dd656),
// for tests of loading them in later builds. Each was produced by that tag's
// own code: its tests/test_fuel_menu.cpp with main() replaced by the
// generator below, which saves the MemoryStore bytes as hex.
//
// - beta2_held_over_max: Max blend E40, Tolerance 3, 30 L of E75 in a 60 L
//   tank. Beta.2 held a gasoline-only recipe (7.93 gal) ending at E42.5.
// - beta2_last_over_max: the same, after Fill done with the level unchanged:
//   that recipe kept as the Last plan, the fill still waiting.
// - beta2_check_station2: a fill to E40 at station 1 being checked against
// the engine, then station 2 picked. MEW5 kept no station for the check.
//
// Generator (beta.2 code):
//   int main(int argc, char** argv) {
//     assert(argc > 1); out_dir = argv[1];
//     {  // Max E40, tolerance 3: 30 L of E75 in a 60 L tank. Beta.2 holds a gasoline-only plan to E42.5.
//       MemoryStore store;
//       FakeEngine engine; Dial d(&engine); d.ui.use_store(&store);
//       d.feed.set(1, 30); engine.set(75); now += 1000;
//       me_prefs p = d.ui.model().prefs(); p.tolerance = 3; assert(d.ui.model().update_prefs(p));
//       d.open(FuelMenu::Tank); d.press("Max blend (tune)"); d.turn(-60); d.key(kNavSelect);
//       assert(d.ui.extras().max_blend == 40);
//       now += 100; d.feed.set(2, 30); engine.set(75);
//       methanol::Dashboard x = d.dashboard();
//       printf("beta.2 recipe: flex %s gas %s total %s\n", x.flex, x.gas, x.total);
//       while (d.ui.preset_focus() != 4) d.ui.dashboard_event(kNavNext);
//       d.ui.dashboard_event(kNavSelect); assert(d.ui.plan_held());
//       dump(store, "beta2-held-over-max");
//       now += 1500; engine.set(75); d.dashboard();
//       d.ui.dashboard_event(kNavSelect); assert(!d.ui.plan_held());     // Fill done: level unchanged
//       x = d.dashboard();
//       printf("beta.2 after Fill done: info %s, flex %s gas %s\n", x.info, x.flex, x.gas);
//       dump(store, "beta2-last-over-max");
//     }
//     {  // A fill at station 1 being checked, then station 2 (same pump values) picked.
//       MemoryStore store;
//       FakeEngine engine; Dial d(&engine); d.ui.use_store(&store);
//       d.feed.set(1, 20); engine.set(10); now += 1000;
//       while (d.ui.preset_focus() != 4) d.ui.dashboard_event(kNavNext);
//       d.ui.dashboard_event(kNavSelect); assert(d.ui.plan_held());
//       now += 2000; d.feed.set(2, 60); engine.set(10); d.dashboard();
//       now += 2000; engine.set(10);
//       d.ui.dashboard_event(kNavSelect); assert(!d.ui.plan_held());
//       for (int i = 0; i < 5; ++i) { now += 1000; engine.set(10); d.dashboard(); }
//       assert(d.ui.extras().check == 2);
//       d.open(FuelMenu::Pumps); d.press("Pump station");
//       assert(d.ui.extras().station == 1);
//       dump(store, "beta2-check-station2");
//     }
//     return 0;
//   }
#pragma once

static const char kBeta2HeldOverMax[] =
    "4d4557350055ff0000000000000000004d45503260ea0000409c000010270000"
    "f824010000000000000000000300000000000000000000000000000000000000"
    "0000000000000000000000000000000000000000000000000000000000000000"
    "0000000000000000000000000000000000000000000000000000000000000000"
    "0000000000000000000000000000000000000000000000000000000000000000"
    "0000000000000000000000000000000000000000000000000000000000000000"
    "0000000000000000000000000000000000000000000000000000000000000000"
    "0000000000000000000000008c6ea01310000000000000000000000000000000"
    "000000003075000060ea000004a60000f8240100000000003075000000000000"
    "1e28323c2800010010270000f824010000000000000000000000000000000000"
    "0000000000000000000000000000000000000000000000000000000000000000"
    "e1830072";

static const char kBeta2LastOverMax[] =
    "4d4557350055ff0000000000000000004d45503260ea0000409c000010270000"
    "f824010000000000000000000300000000000000000000000000000000000000"
    "0000000000000000000000000000000000000000000000000000000000000000"
    "0000000000000000000000000000000000000000000000000000000000000000"
    "0000000000000000000000000000000000000000000000000000000000000000"
    "0000000000000000000000000000000000000000000000000000000000000000"
    "0000000000000000000000000000000000000000000000000000000000000000"
    "0000000000000000000000008c6ea0130b000000307500003075000004a60000"
    "f82401003075000060ea000004a60000f8240100000000003075000000000000"
    "1e28323c2800010110270000f824010000000000000000000000000000000000"
    "30750000f824010010270000f8240100000000003075000004a6000000000000"
    "b1edb004";

static const char kBeta2CheckStation2[] =
    "4d4557350055ff0000000000000000004d45503260ea0000409c000010270000"
    "f824010000000000000000000000000100000000000000000000000014300000"
    "2c6c0000409c0000000000000200000000000000000000000000000000000000"
    "0000000000000000000000000000000000000000000000000000000000000000"
    "0000000000000000000000000000000000000000000000000000000000000000"
    "0000000000000000000000000000000000000000000000000000000000000000"
    "0000000000000000000000000000000000000000000000000000000000000000"
    "000000000000000000000000f67d2e9e02000000204e0000409c0000409c0000"
    "1027000000000000000000000000000000000000000000000000000000000000"
    "1e28323c6401030210270000f824010010270000f82401000000000000000000"
    "204e00001027000010270000f82401002c6c000014300000409c000000000000"
    "79df5511";
