/* SPDX-License-Identifier: MIT */
#include "methanol_mix.h"
#include <float.h>

/* Allow only roundoff on the 0..100 percentage scale. This is not the
 * user's blend tolerance and is never used as a cutoff for fuel volume. */
static const double pct_roundoff = 16.0 * DBL_EPSILON * 100.0;
static int range(double v, double lo, double hi) { return v >= lo && v <= hi; }

/* Evaluate a convex combination starting at the larger volume. This also
 * avoids multiplying a very small volume by a percentage before dividing. */
static double blend(double remaining, double added, double total,
                    double current, double pump) {
    if (remaining <= added) return pump + (remaining / total) * (current - pump);
    return current + (added / total) * (pump - current);
}

/* Bounds and range validation are shared; a minimum-fill request does not
 * need a hypothetical full-tank recipe to find its reachable interval. */
static me_status bounds(const me_input *in, me_result *out) {
    double add;
    if (!in || !range(in->capacity, 0.01, 10000.0) ||
        !range(in->remaining, 0, in->capacity) ||
        !range(in->final_volume, in->remaining, in->capacity) ||
        !range(in->current_pct, 0, 100) || !range(in->target_pct, 0, 100) ||
        !range(in->gas_pct, 0, 100) || !range(in->flex_pct, 0, 100) ||
        in->flex_pct <= in->gas_pct || in->final_volume <= 0) return ME_INVALID;

    add = in->final_volume - in->remaining;
    out->min_pct = blend(in->remaining, add, in->final_volume, in->current_pct, in->gas_pct);
    out->max_pct = blend(in->remaining, add, in->final_volume, in->current_pct, in->flex_pct);
    /* Extremely close pump percentages can round the independently computed
     * upper bound one ulp below the lower bound. They are indistinguishable. */
    if (out->max_pct < out->min_pct) out->max_pct = out->min_pct;
    return add == 0 ? ME_NO_ROOM : ME_OK;
}

me_status me_calculate(const me_input *in, me_result *out) {
    double add, fraction, added_pct, achieved;
    me_status status;
    if (!out) return ME_INVALID;
    *out = (me_result){0};
    status = bounds(in, out);
    if (status != ME_OK) return status;
    add = in->final_volume - in->remaining;
    if (in->target_pct < out->min_pct - pct_roundoff ||
        in->target_pct > out->max_pct + pct_roundoff) return ME_UNREACHABLE;
    /* A pure-pump recipe is exact at an endpoint, including when the two
     * reachable endpoints coincide at the available floating-point precision. */
    if (in->target_pct <= out->min_pct) out->gas = add;
    else if (in->target_pct >= out->max_pct) out->flex = add;
    else {
        fraction = (in->target_pct - out->min_pct) / (out->max_pct - out->min_pct);
        out->flex = fraction * add;
        out->gas = add - out->flex;
    }
    /* At subnormal volumes the individual components can round to a different
     * blend. Never report a recipe whose represented amounts miss the target. */
    added_pct = blend(out->gas, out->flex, add, in->gas_pct, in->flex_pct);
    achieved = blend(in->remaining, add, in->final_volume, in->current_pct, added_pct);
    if (!range(achieved, in->target_pct - pct_roundoff, in->target_pct + pct_roundoff)) {
        out->gas = out->flex = 0;
        return ME_INVALID;
    }
    return ME_OK;
}

me_status me_within(const me_input *in, double tolerance, me_input *planned, me_result *out) {
    me_status status;
    me_input candidate;
    double nearest;
    if (!out) return ME_INVALID;
    *out = (me_result){0};
    if (!in || !planned) return ME_INVALID;
    candidate = *in;
    *planned = candidate;
    if (!range(tolerance, 0, 10)) return ME_INVALID;

    status = me_calculate(&candidate, out);
    if (status != ME_UNREACHABLE) return status;
    nearest = candidate.target_pct < out->min_pct ? out->min_pct : out->max_pct;
    if (nearest < candidate.target_pct - tolerance - pct_roundoff ||
        nearest > candidate.target_pct + tolerance + pct_roundoff) return ME_UNREACHABLE;
    /* This is a validated pure-pump endpoint. Re-solving the exact same
     * physical bounds cannot improve the blend, including coincident bounds. */
    if (nearest == out->min_pct) out->gas = candidate.final_volume - candidate.remaining;
    else out->flex = candidate.final_volume - candidate.remaining;
    candidate.target_pct = nearest;
    *planned = candidate;
    return ME_OK;
}

me_status me_minimum(const me_input *in, double tolerance, me_input *planned, me_result *out) {
    me_status status;
    me_input candidate;
    me_result full;
    double lo, hi, target, pump, delta, denom, need, room;
    int raise;
    if (!out) return ME_INVALID;
    *out = (me_result){0};
    if (!in || !planned) return ME_INVALID;
    candidate = *in;
    *planned = candidate;
    if (!range(tolerance, 0, 10)) return ME_INVALID;

    /* Use the full tank only to validate inputs and bound feasibility. Its
     * amounts must never leak into the result of an empty or rejected plan. */
    candidate.final_volume = candidate.capacity;
    status = bounds(&candidate, &full);
    if (status == ME_INVALID) return status;
    if (candidate.remaining == 0) {
        out->min_pct = full.min_pct;
        out->max_pct = full.max_pct;
        return ME_NEED_AMOUNT;
    }
    out->min_pct = full.min_pct < candidate.current_pct ? full.min_pct : candidate.current_pct;
    out->max_pct = full.max_pct > candidate.current_pct ? full.max_pct : candidate.current_pct;
    lo = candidate.target_pct - tolerance;
    hi = candidate.target_pct + tolerance;
    if (candidate.current_pct >= lo - pct_roundoff && candidate.current_pct <= hi + pct_roundoff) {
        candidate.final_volume = candidate.remaining;
        candidate.target_pct = candidate.current_pct;
        *planned = candidate;
        return ME_ALREADY;
    }
    if (status == ME_NO_ROOM) return status;

    /* Until the first point in the target band is reached, only the most
     * effective pump can minimize the added volume. Solve its balance once. */
    raise = candidate.current_pct < lo;
    target = raise ? lo : hi;
    if (target < out->min_pct - pct_roundoff || target > out->max_pct + pct_roundoff)
        return ME_UNREACHABLE;
    pump = raise ? candidate.flex_pct : candidate.gas_pct;
    denom = raise ? pump - target : target - pump;
    if (denom <= 0) return ME_UNREACHABLE; /* A finite top-up cannot equal the pump from outside. */
    delta = raise ? target - candidate.current_pct : candidate.current_pct - target;
    /* Form the ratio first so even a representable multiple of the smallest
     * volume survives. Reverse the division only if that ratio overflows. */
    need = delta / denom;
    need = need <= DBL_MAX ? candidate.remaining * need : (candidate.remaining / denom) * delta;
    room = candidate.capacity - candidate.remaining;
    if (need > room) need = room; /* Boundary feasibility was checked above. */
    if (need <= 0) return ME_INVALID; /* No representable positive recipe. */
    candidate.final_volume = candidate.remaining + need;
    if (candidate.final_volume > candidate.capacity) candidate.final_volume = candidate.capacity;
    if (candidate.final_volume <= candidate.remaining ||
        !range(blend(candidate.remaining, need, candidate.final_volume, candidate.current_pct, pump),
               target - pct_roundoff, target + pct_roundoff)) return ME_INVALID;
    candidate.target_pct = target;
    if (raise) out->flex = need;
    else out->gas = need;
    *planned = candidate;
    return ME_OK;
}
