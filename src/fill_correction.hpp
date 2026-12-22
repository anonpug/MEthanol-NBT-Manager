// SPDX-License-Identifier: MPL-2.0
// Finishing a fill that didn't go to plan: from the plan as it was held and
// the amounts the driver says went in so far, the ways left to finish it.
// Pure arithmetic on the held plan's own values, never on a reading taken
// while fueling. Volumes in liters, blends in percent.
#ifndef METHANOL_FILL_CORRECTION_HPP
#define METHANOL_FILL_CORRECTION_HPP
#include <math.h>
#include <stdint.h>
#include "core/methanol_mix.h"

namespace methanol {
namespace correction {

enum class Fuels { Both, GasOnly, FlexOnly };

// The plan as Start fill held it.
struct Plan {
  double start, ethanol;  // the tank before the fill
  double gas_pct, flex_pct;
  double target, total;   // the blend and tank volume it was to end at
  double capacity, max_blend;
};

// Total: up to the volume planned. Reach: the least fuel that makes the
// planned blend. End: nothing more, the tank as it is now.
enum class Kind { Total, Reach, End };
struct Finish {
  Kind kind;
  double flex, gas;      // still to add
  double volume, blend;  // what the tank then holds
  bool on_target;        // makes the planned blend
  bool over_max;         // ends above Max blend (End only: others are left out)
};

enum class Problem { None, BadInput, OverCapacity };
struct Review {
  Problem problem;
  double volume, blend;  // the tank with what was pumped so far
  Finish finish[3];
  unsigned count;
  bool both_met;         // some finish makes the planned blend at the planned volume
  bool max_withheld;     // a finish was left out because it ends above Max blend
};

// Amounts are kept to the milliliter, as the settings file keeps them, so a
// restart never changes one.
inline double milli(double v) { return floor(v * 1000. + .5) / 1000.; }

// The tank's blend once `flex` and `gas` liters (all of this fill) are in.
inline double blend_after(const Plan& p, double flex, double gas) {
  const double volume = p.start + flex + gas;
  if (!(volume > 0)) return p.ethanol;
  const double e = (p.start * p.ethanol + flex * p.flex_pct + gas * p.gas_pct) / volume;
  // Rounding to the milliliter moves a blend by less than this.
  return fabs(e - p.target) < 0.005 ? p.target : e;
}

namespace detail {
inline void offer(const Plan& p, double flex_in, double gas_in, Kind kind, double flex, double gas, Review* r) {
  flex = milli(flex > 0 ? flex : 0); gas = milli(gas > 0 ? gas : 0);
  if (kind != Kind::End && flex + gas < 0.0005) return;
  // Rounding never takes the tank past its size.
  const double over = p.start + flex_in + gas_in + flex + gas - p.capacity;
  if (over > 0 && kind != Kind::End) { if (gas >= over) gas = gas - over; else if (flex >= over) flex = flex - over; else return; }
  Finish f;
  f.kind = kind; f.flex = flex; f.gas = gas;
  f.volume = p.start + flex_in + gas_in + flex + gas;
  f.blend = blend_after(p, flex_in + flex, gas_in + gas);
  f.on_target = f.blend == p.target;
  f.over_max = p.max_blend < 100 && f.blend > p.max_blend + 1e-9;
  if (f.over_max && kind != Kind::End) { r->max_withheld = true; return; }
  r->finish[r->count++] = f;
}
}  // namespace detail

// flex_in, gas_in: the totals pumped in this fill so far, as entered.
inline Review review(const Plan& p, double flex_in, double gas_in, Fuels fuels) {
  Review r = {};
  r.problem = Problem::BadInput;
  if (!(p.start >= 0 && p.capacity > 0 && p.capacity <= 1000 && p.start <= p.capacity && p.total >= p.start &&
        p.total <= p.capacity + 0.002 && p.ethanol >= 0 && p.ethanol <= 100 && p.target >= 0 && p.target <= 100 &&
        p.gas_pct >= 0 && p.flex_pct > p.gas_pct && p.flex_pct <= 100 && p.max_blend >= 0 &&
        flex_in >= 0 && gas_in >= 0 && flex_in <= 1000 && gas_in <= 1000)) return r;
  flex_in = milli(flex_in); gas_in = milli(gas_in);
  r.volume = p.start + flex_in + gas_in;
  if (r.volume > p.capacity + 0.02) { r.problem = Problem::OverCapacity; return r; }
  if (!(r.volume > 0)) return r;
  r.problem = Problem::None;
  r.blend = blend_after(p, flex_in, gas_in);

  me_input in = {p.capacity, r.volume < p.capacity ? r.volume : p.capacity, r.blend, p.target, p.gas_pct, p.flex_pct, p.total};
  const double left = p.total - r.volume;
  if (left >= 0.0005) {
    double flex = 0, gas = 0;
    if (fuels == Fuels::GasOnly) gas = left;
    else if (fuels == Fuels::FlexOnly) flex = left;
    else {
      me_result out;
      if (in.final_volume > in.capacity) in.final_volume = in.capacity;
      // Out of reach: the nearest blend at that volume is one pump alone.
      if (me_calculate(&in, &out) == ME_OK) { flex = out.flex; gas = out.gas; }
      else if (p.target < r.blend) gas = left;
      else flex = left;
    }
    detail::offer(p, flex_in, gas_in, Kind::Total, flex, gas, &r);
    if (r.count && r.finish[0].on_target) r.both_met = true;
  } else {
    r.both_met = fabs(left) < 0.02 && r.blend == p.target;
  }
  // The planned blend with another volume: only when it can't be had with
  // the planned one, and only with a fuel that is there.
  if (!r.both_met && r.blend != p.target) {
    me_input planned;
    me_result out;
    if (me_minimum(&in, 0, &planned, &out) == ME_OK && !(out.flex > 0 && fuels == Fuels::GasOnly) &&
        !(out.gas > 0 && fuels == Fuels::FlexOnly))
      detail::offer(p, flex_in, gas_in, Kind::Reach, out.flex, out.gas, &r);
  }
  detail::offer(p, flex_in, gas_in, Kind::End, 0, 0, &r);
  return r;
}

}  // namespace correction
}  // namespace methanol
#endif
