// SPDX-License-Identifier: MPL-2.0
// Blend uncertainty: the blends a recipe could end at when each pump holds
// anything between the lowest and highest ethanol content the driver entered
// for it. It takes the tank's blend and all amounts as exact, so it is an
// estimate that depends on those entries, not a measurement or a confidence
// interval. Volumes in liters, blends in percent.
#ifndef METHANOL_BLEND_RANGE_HPP
#define METHANOL_BLEND_RANGE_HPP
#include <math.h>

namespace methanol {

// What the driver entered for one station, in whole percent; -1 = not set.
struct PumpRange {
  int gas_lo, gas_hi, flex_lo, flex_hi;
  PumpRange() : gas_lo(-1), gas_hi(-1), flex_lo(-1), flex_hi(-1) {}
  int& at(unsigned i) { return i == 0 ? gas_lo : i == 1 ? gas_hi : i == 2 ? flex_lo : flex_hi; }
  int at(unsigned i) const { return const_cast<PumpRange*>(this)->at(i); }
  bool operator==(const PumpRange& o) const {
    return gas_lo == o.gas_lo && gas_hi == o.gas_hi && flex_lo == o.flex_lo && flex_hi == o.flex_hi;
  }
};

struct BlendRange {
  // None: nothing to say (no fuel added, or an input is unknown). Unset: a
  // pump that is used has no range. Outside: its range doesn't hold the value
  // the recipe uses.
  enum Status { None, Unset, Outside, Known } status;
  double lo, hi;  // exact; Known only
  // For the screen: whole points, rounded outward, so they hold the exact ones.
  int shown_lo() const { return int(floor(lo + 1e-9)); }
  int shown_hi() const { return int(ceil(hi - 1e-9)); }
  // Judged on the exact blend. A whole-number limit is passed exactly when
  // shown_hi() is above it, so the screen never hides it. 100 = no limit.
  bool above(double max) const { return status == Known && max < 100 && hi > max + 1e-9; }
};

// `nominal`: the blend the recipe is planned to make. Amounts are kept to the
// milliliter, which moves a blend by less than 0.005: that is not a range.
inline BlendRange blend_range(double start, double ethanol, double flex, double gas, double flex_pct, double gas_pct,
                              double nominal, const PumpRange& p) {
  BlendRange r = {BlendRange::None, 0, 0};
  const double volume = start + flex + gas;
  if (!(start >= 0 && ethanol >= 0 && ethanol <= 100 && flex >= 0 && gas >= 0 && flex + gas > 0 && volume <= 1000 &&
        flex_pct >= 0 && flex_pct <= 100 && gas_pct >= 0 && gas_pct <= 100)) return r;
  // A pump nothing comes from doesn't matter.
  const bool f = flex > 0, g = gas > 0;
  if ((f && (p.flex_lo < 0 || p.flex_hi < 0)) || (g && (p.gas_lo < 0 || p.gas_hi < 0))) { r.status = BlendRange::Unset; return r; }
  if ((f && !(p.flex_lo <= flex_pct + 1e-9 && flex_pct <= p.flex_hi + 1e-9 && p.flex_hi <= 100)) ||
      (g && !(p.gas_lo <= gas_pct + 1e-9 && gas_pct <= p.gas_hi + 1e-9 && p.gas_hi <= 100))) { r.status = BlendRange::Outside; return r; }
  r.lo = (start * ethanol + (f ? flex * p.flex_lo : 0) + (g ? gas * p.gas_lo : 0)) / volume;
  r.hi = (start * ethanol + (f ? flex * p.flex_hi : 0) + (g ? gas * p.gas_hi : 0)) / volume;
  if (fabs(r.lo - nominal) < 0.005) r.lo = nominal;
  if (fabs(r.hi - nominal) < 0.005) r.hi = nominal;
  r.status = BlendRange::Known;
  return r;
}

}  // namespace methanol
#endif
