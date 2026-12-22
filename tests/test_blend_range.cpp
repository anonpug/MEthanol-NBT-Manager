// SPDX-License-Identifier: MPL-2.0
// Blend uncertainty's arithmetic: checked against every mix of pump blends
// inside the ranges, not against its own formula.
#include "blend_range.hpp"
#include <assert.h>
#include <stdio.h>

using methanol::BlendRange;
using methanol::PumpRange;
using methanol::blend_range;

static PumpRange pumps(int gl, int gh, int fl, int fh) {
  PumpRange p; p.gas_lo = gl; p.gas_hi = gh; p.flex_lo = fl; p.flex_hi = fh; return p;
}

int main() {
  {  // The brief's example, in gallons (the units cancel out).
    const BlendRange r = blend_range(10, 30, 3.85, 1.15, 75, 10, 40.0, pumps(10, 10, 70, 80));
    assert(r.status == BlendRange::Known && fabs(r.lo - 38.7333) < 1e-3 && fabs(r.hi - 41.3) < 1e-3);
    assert(r.shown_lo() == 38 && r.shown_hi() == 42);
    assert(r.above(41) && !r.above(42) && !r.above(100));
  }
  {  // Known pumps: one blend, also when the amounts are kept to the milliliter.
    const BlendRange r = blend_range(37.854, 30, 14.561, 4.366, 75, 10, 40, pumps(10, 10, 75, 75));
    assert(r.status == BlendRange::Known && r.lo == 40 && r.hi == 40 && r.shown_lo() == 40 && r.shown_hi() == 40 && !r.above(40));
  }
  // Nothing to say, no range, or one that doesn't hold the value used.
  assert(blend_range(40, 30, 0, 0, 75, 10, 30, pumps(10, 10, 70, 80)).status == BlendRange::None);
  assert(blend_range(-1, 30, 5, 0, 75, 10, 40, pumps(10, 10, 70, 80)).status == BlendRange::None);
  assert(blend_range(40, NAN, 5, 0, 75, 10, 40, pumps(10, 10, 70, 80)).status == BlendRange::None);
  assert(blend_range(40, 30, NAN, 1, 75, 10, 40, pumps(10, 10, 70, 80)).status == BlendRange::None);
  assert(blend_range(40, 30, 5, 1, -1, 10, 40, pumps(10, 10, 70, 80)).status == BlendRange::None);
  assert(blend_range(40, 30, 5, 1, 75, 10, 40, PumpRange()).status == BlendRange::Unset);
  assert(blend_range(40, 30, 5, 1, 75, 10, 40, pumps(-1, 10, 70, 80)).status == BlendRange::Unset);
  assert(blend_range(40, 30, 5, 0, 75, 10, 40, pumps(-1, -1, 70, 80)).status == BlendRange::Known);  // no gasoline used
  assert(blend_range(40, 30, 5, 1, 75, 10, 40, pumps(10, 10, 80, 70)).status == BlendRange::Outside);
  assert(blend_range(40, 30, 5, 1, 75, 10, 40, pumps(10, 10, 76, 80)).status == BlendRange::Outside);
  assert(blend_range(40, 30, 5, 1, 75, 10, 40, pumps(10, 10, 70, 74)).status == BlendRange::Outside);
  assert(blend_range(40, 30, 5, 1, 75, 10, 40, pumps(11, 12, 70, 80)).status == BlendRange::Outside);
  assert(blend_range(40, 30, 5, 1, 75, 10, 40, pumps(10, 10, 70, 101)).status == BlendRange::Outside);
  assert(blend_range(40, 30, .001, .001, 75, 10, 30, pumps(10, 10, 70, 80)).status == BlendRange::Known);

  unsigned checked = 0;
  static const double starts[] = {0, 3, 25, 55}, amounts[] = {0, .02, 4.4, 20};
  for (double start : starts) for (double flex : amounts) for (double gas : amounts) for (int e = 0; e <= 100; e += 25) {
    if (!(flex + gas > 0)) continue;
    for (int gl = 0; gl <= 10; gl += 5) for (int gh = 10; gh <= 20; gh += 5)
      for (int fl = 60; fl <= 80; fl += 10) for (int fh = 80; fh <= 100; fh += 10) {
        const double nominal = (start * e + flex * 80 + gas * 10) / (start + flex + gas);
        const BlendRange r = blend_range(start, e, flex, gas, 80, 10, nominal, pumps(gl, gh, fl, fh));
        assert(r.status == BlendRange::Known && r.lo <= nominal && nominal <= r.hi);
        assert(r.shown_lo() <= r.lo + 1e-8 && r.shown_hi() >= r.hi - 1e-8 && r.shown_lo() > r.lo - 1 && r.shown_hi() < r.hi + 1);
        double lo = 1e9, hi = -1e9;
        for (int g = gl; g <= gh; ++g) for (int f = fl; f <= fh; f += 5) {
          const double b = (start / (start + flex + gas)) * e + (flex / (start + flex + gas)) * f + (gas / (start + flex + gas)) * g;
          assert(b >= r.lo - 0.0051 && b <= r.hi + 0.0051);
          if (b < lo) lo = b;
          if (b > hi) hi = b;
        }
        assert(fabs(lo - r.lo) < 0.0051 && fabs(hi - r.hi) < 0.0051);
        // Passing Max shows in the rounded figure, and only then.
        for (int max = 0; max < 100; ++max) assert(r.above(max) == (r.shown_hi() > max));
        // A wider range never gives a narrower one.
        const BlendRange w = blend_range(start, e, flex, gas, 80, 10, nominal, pumps(gl ? gl - 5 : 0, gh + 5, fl - 5, fh > 95 ? 100 : fh + 5));
        assert(w.lo <= r.lo + 0.0051 && w.hi >= r.hi - 0.0051);
        ++checked;
      }
  }
  printf("Blend uncertainty: %u ranges checked\n", checked);
  return 0;
}
