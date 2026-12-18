/* SPDX-License-Identifier: MIT */
#include "methanol_mix.h"
#include <string.h>
static int range(double v, double lo, double hi) { return v >= lo && v <= hi; }
me_status me_calculate(const me_input *in, me_result *out) {
    double add, existing, required, flex;
    const double eps = 1e-8;
    if (!out) return ME_INVALID;
    memset(out, 0, sizeof *out);
    if (!in || !range(in->capacity, 0.01, 10000.0) ||
        !range(in->remaining, 0, in->capacity) ||
        !range(in->final_volume, in->remaining, in->capacity) ||
        !range(in->current_pct, 0, 100) || !range(in->target_pct, 0, 100) ||
        !range(in->gas_pct, 0, 100) || !range(in->flex_pct, 0, 100) ||
        in->flex_pct <= in->gas_pct || in->final_volume <= 0) return ME_INVALID;
    add = in->final_volume - in->remaining;
    existing = in->remaining * in->current_pct;
    out->min_pct = (existing + add * in->gas_pct) / in->final_volume;
    out->max_pct = (existing + add * in->flex_pct) / in->final_volume;
    if (add <= eps) return ME_NO_ROOM;
    if (in->target_pct < out->min_pct - eps || in->target_pct > out->max_pct + eps) return ME_UNREACHABLE;
    required = in->final_volume * in->target_pct - existing;
    flex = (required - add * in->gas_pct) / (in->flex_pct - in->gas_pct);
    if (flex < 0) flex = 0;
    if (flex > add) flex = add;
    out->flex = flex;
    out->gas = add - flex;
    return ME_OK;
}

/* Preserve the original requested target separately from the planned blend. */
me_status me_within(const me_input *in, double tolerance, me_input *planned, me_result *out) {
    me_status status;
    if (!in || !planned || !out || !range(tolerance,0,10)) return ME_INVALID;
    *planned=*in;
    status=me_calculate(planned,out);
    if(status!=ME_UNREACHABLE) return status;
    planned->target_pct=in->target_pct<out->min_pct?out->min_pct:out->max_pct;
    if(planned->target_pct<in->target_pct-tolerance-1e-8 || planned->target_pct>in->target_pct+tolerance+1e-8) {
        planned->target_pct=in->target_pct;return ME_UNREACHABLE;
    }
    return me_calculate(planned,out);
}
me_status me_minimum(const me_input *in, double tolerance, me_input *planned, me_result *out) {
    me_status status; me_input full; double low,high,target,need,denom,lo,hi;
    const double eps=1e-8;
    if(!in||!planned||!out||!range(tolerance,0,10)) return ME_INVALID;
    full=*in;full.final_volume=in->capacity;*planned=full;
    status=me_calculate(&full,out);
    if(status==ME_INVALID) return status;
    if(in->remaining<=eps) return ME_NEED_AMOUNT;
    low=out->min_pct<in->current_pct?out->min_pct:in->current_pct;
    high=out->max_pct>in->current_pct?out->max_pct:in->current_pct;
    lo=in->target_pct-tolerance;hi=in->target_pct+tolerance;
    if(lo<0)lo=0;
    if(hi>100)hi=100;
    out->min_pct=low;out->max_pct=high;
    if(in->current_pct>=lo-eps && in->current_pct<=hi+eps){
        planned->final_volume=in->remaining;planned->target_pct=in->current_pct;out->gas=out->flex=0;return ME_ALREADY;
    }
    if(status==ME_NO_ROOM) return status;
    target=in->current_pct<lo?lo:hi;
    if(target<low-eps||target>high+eps)return ME_UNREACHABLE;
    denom=in->current_pct<lo?in->flex_pct-target:target-in->gas_pct;
    if(denom<=0)return ME_UNREACHABLE;
    need=in->remaining*(target>in->current_pct?target-in->current_pct:in->current_pct-target)/denom;
    if(need>in->capacity-in->remaining+eps)return ME_UNREACHABLE;
    planned->final_volume=in->remaining+need;
    if(planned->final_volume>in->capacity)planned->final_volume=in->capacity;
    planned->target_pct=target;status=me_calculate(planned,out);
    out->min_pct=low;out->max_pct=high;return status;
}
