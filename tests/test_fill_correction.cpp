// SPDX-License-Identifier: MPL-2.0
// Mid-fill correction's arithmetic, checked against mass balances worked out
// here on their own (never with the code under test).
#undef NDEBUG
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include "fill_correction.hpp"

namespace {
using namespace methanol::correction;
const double G = 3.785411784;
bool near(double a, double b, double by) { return fabs(a - b) <= by; }
const Finish* find(const Review& r, Kind k) {
  for (unsigned i = 0; i < r.count; ++i) if (r.finish[i].kind == k) return &r.finish[i];
  return NULL;
}
double balance(const Plan& p, double flex, double gas) {
  return (p.start * p.ethanol + flex * p.flex_pct + gas * p.gas_pct) / (p.start + flex + gas);
}

// The gasoline that brings the tank back to its target, by the mass balance.
double balance_gas(const Plan& p, double flex) {
  return (p.start * (p.ethanol - p.target) + flex * (p.flex_pct - p.target)) / (p.target - p.gas_pct);
}

// 10.00 gal at E30, E75 and E10, 5.00 gal of room, target E40.
const Plan example = {10 * G, 30, 10, 75, 40, 15 * G, 15 * G, 100};

void the_brief_example() {
  Review r = review(example, 3.60 * G, 0, Fuels::GasOnly);
  assert(r.problem == Problem::None && !r.both_met && r.count == 3);
  const Finish* reach = find(r, Kind::Reach);
  assert(reach && reach->on_target && reach->flex == 0 && near(reach->gas / G, 0.867, 0.005) && near(reach->volume / G, 14.47, 0.01));
  const Finish* total = find(r, Kind::Total);
  assert(total && !total->on_target && total->flex == 0 && near(total->gas / G, 1.40, 0.001) && near(total->blend, 38.93, 0.01));
  assert(near(find(r, Kind::End)->blend, 41.91, 0.01));
  r = review(example, 3.60 * G, 0, Fuels::Both);
  assert(r.both_met && r.count == 2);  // no other alternative is needed
  total = find(r, Kind::Total);
  assert(near(total->flex / G, 0.246, 0.003) && near(total->gas / G, 1.154, 0.003) && total->blend == 40 && near(total->volume, 15 * G, 0.002));
}

void ends_and_limits() {
  // Nothing pumped: the original recipe again.
  Review r = review(example, 0, 0, Fuels::Both);
  assert(r.both_met && near(r.finish[0].flex / G, 3.846, 0.001) && near(r.finish[0].gas / G, 1.154, 0.001));
  // The planned amounts in: nothing left but to end.
  r = review(example, 3.846154 * G, 1.153846 * G, Fuels::Both);
  assert(r.count == 1 && r.finish[0].kind == Kind::End && r.both_met && r.finish[0].on_target);
  // Too much gasoline, only gasoline left: E40 can't be made, and none is claimed.
  r = review(example, 0, 2 * G, Fuels::GasOnly);
  assert(!find(r, Kind::Reach) && !r.both_met && find(r, Kind::Total)->blend < 40);
  // Too much gasoline with both: the nearest is flex alone.
  r = review(example, 0, 2 * G, Fuels::Both);
  assert(!r.both_met && find(r, Kind::Total)->gas == 0 && near(find(r, Kind::Total)->flex, 3 * G, 0.001) && !find(r, Kind::Reach));
  // More than the tank holds, or no numbers: no recipe at all.
  assert(review(example, 5.2 * G, 0, Fuels::Both).problem == Problem::OverCapacity);
  assert(review(example, -1, 0, Fuels::Both).problem == Problem::BadInput);
  assert(review(example, NAN, 0, Fuels::Both).problem == Problem::BadInput);
  Plan bad = example; bad.gas_pct = -1;
  assert(review(bad, 1, 0, Fuels::Both).problem == Problem::BadInput);
  // Max blend: a finish above it is left out; ending there is said as such.
  Plan capped = example; capped.max_blend = 40;
  r = review(capped, 4.5 * G, 0, Fuels::FlexOnly);
  assert(r.count == 1 && r.max_withheld && r.finish[0].kind == Kind::End && r.finish[0].over_max);
  r = review(capped, 3.60 * G, 0, Fuels::Both);
  assert(r.both_met && !r.max_withheld);  // exactly at Max is allowed, also after rounding
  // A partial fill overshot: room is left in the tank to bring the blend back.
  Plan partial = example; partial.total = 12 * G;
  r = review(partial, 3.5 * G, 0, Fuels::GasOnly);
  assert(r.count == 2 && r.finish[0].kind == Kind::Reach && near(r.finish[0].gas, balance_gas(partial, 3.5 * G), 0.002));
}

// Every offer on a wide grid keeps to the balance, the tank, the fuels and Max.
void grid() {
  long offers = 0;
  for (double start = 0; start <= 55; start += 11)
    for (double e0 = 0; e0 <= 85; e0 += 17)
      for (double target = 10; target <= 80; target += 10)
        for (double total = start + 1; total <= 60; total += 14.7)
          for (double f = 0; f <= 60 - start; f += 4.37)
            for (double g = 0; g <= 60 - start - f; g += 5.13)
              for (int k = 0; k < 3; ++k)
                for (int m = 0; m < 2; ++m) {
                  const Plan p = {start, e0, 10, 75, target, total, 60, m ? 100. : target};
                  const Fuels fuels = static_cast<Fuels>(k);
                  const Review r = review(p, f, g, fuels);
                  if (start + f + g <= 0) { assert(r.problem == Problem::BadInput); continue; }
                  assert(r.problem == Problem::None && r.count >= 1 && r.count <= 3);
                  assert(r.finish[r.count - 1].kind == Kind::End);
                  for (unsigned i = 0; i < r.count; ++i) {
                    const Finish& x = r.finish[i];
                    ++offers;
                    assert(x.flex >= 0 && x.gas >= 0 && x.volume <= 60 + 1e-9);
                    assert(near(x.volume, start + f + g + x.flex + x.gas, 0.0011));
                    assert(near(x.blend, balance(p, f + x.flex, g + x.gas), 0.03 * (start + f + g < 6) + 0.0061));
                    if (x.kind == Kind::End) { assert(x.flex == 0 && x.gas == 0); continue; }
                    assert(fuels != Fuels::GasOnly || x.flex == 0);
                    assert(fuels != Fuels::FlexOnly || x.gas == 0);
                    assert(x.blend <= p.max_blend + 1e-9);
                    if (x.kind == Kind::Total) assert(near(x.volume, total, 0.002));
                    if (x.kind == Kind::Reach) assert(x.on_target);
                  }
                }
  printf("Mid-fill correction: %ld ways to finish checked\n", offers);
}
}  // namespace

int main() { the_brief_example(); ends_and_limits(); grid(); return 0; }
