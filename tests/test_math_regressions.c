/* SPDX-License-Identifier: MIT */
#include "core/methanol_mix.h"
#include <float.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

static unsigned trial;
#define CHECK(e) do { if (!(e)) { \
    fprintf(stderr, "blend regression, case %u, line %d: %s\n", trial, __LINE__, #e); \
    exit(EXIT_FAILURE); } } while (0)
static int near(long double a, long double b, long double eps) { return a >= b - eps && a <= b + eps; }
static int same_input(me_input a, me_input b) {
    return a.capacity == b.capacity && a.remaining == b.remaining && a.current_pct == b.current_pct &&
        a.target_pct == b.target_pct && a.gas_pct == b.gas_pct && a.flex_pct == b.flex_pct &&
        a.final_volume == b.final_volume;
}
static int same_result(me_result a, me_result b) {
    return a.gas == b.gas && a.flex == b.flex && a.min_pct == b.min_pct && a.max_pct == b.max_pct;
}
static long double endpoint(me_input i, long double v, long double pump) {
    return ((long double)i.remaining * i.current_pct + (v - i.remaining) * pump) / v;
}
static void check_recipe(me_input p, me_result r) {
    long double total = (long double)p.remaining + r.gas + r.flex;
    CHECK(r.gas >= 0 && r.flex >= 0 && r.gas + r.flex > 0);
    CHECK(p.final_volume >= p.remaining && p.final_volume <= p.capacity);
    CHECK(near(total, p.final_volume, 1e-12L * p.capacity));
    /* Normalize the volumes first: on ARM long double has no wider exponent
     * range than double, so weighting subnormal volumes first loses precision. */
    CHECK(near(((long double)p.remaining / total) * p.current_pct +
               ((long double)r.gas / total) * p.gas_pct +
               ((long double)r.flex / total) * p.flex_pct,
               p.target_pct, 2e-11L));
}
typedef me_status (*planner)(const me_input *, double, me_input *, me_result *);
/* All caller-visible fields must agree whether or not request/output alias. */
static me_status compare_alias(planner plan, me_input request, double tol, me_input *p, me_result *r) {
    me_input input = request, inplace = request;
    me_result other = {99, 98, 97, 96};
    me_status status = plan(&input, tol, p, r);
    CHECK(plan(&inplace, tol, &inplace, &other) == status);
    CHECK(same_input(input, request) && same_input(inplace, *p) && same_result(*r, other));
    if (status == ME_OK) check_recipe(*p, *r);
    else {
        CHECK(r->gas == 0 && r->flex == 0);
        if (status != ME_ALREADY) CHECK(same_input(*p, request));
    }
    return status;
}
static void examples(void) {
    me_input i = {60,20,20,80,10,85,40}, p;
    me_result r = {99,98,97,96};
    /* E80 is unreachable; in-place mutation must not silently convert it to E52.5. */
    CHECK(compare_alias(me_within, i, 0, &p, &r) == ME_UNREACHABLE);
    CHECK(r.min_pct == 15 && r.max_pct == 52.5);
    i.target_pct = 53;
    CHECK(compare_alias(me_within, i, 0.499, &p, &r) == ME_UNREACHABLE);
    CHECK(compare_alias(me_within, i, 0.5, &p, &r) == ME_OK && p.target_pct == 52.5 && r.flex == 20);
    i.target_pct = 14;
    CHECK(compare_alias(me_within, i, .999, &p, &r) == ME_UNREACHABLE);
    CHECK(compare_alias(me_within, i, 1, &p, &r) == ME_OK && p.target_pct == 15 && r.gas == 20);
    i.target_pct = 30;
    CHECK(compare_alias(me_within, i, 10, &p, &r) == ME_OK && p.target_pct == 30);
    CHECK(compare_alias(me_minimum, i, 10, &p, &r) == ME_ALREADY && p.target_pct == 20);
    CHECK(compare_alias(me_minimum, i, 0, &p, &r) == ME_OK && near(r.flex, 40.0L/11, 1e-13L));
    i.current_pct = 60;
    CHECK(compare_alias(me_minimum, i, 5, &p, &r) == ME_OK && p.target_pct == 35 && r.gas == 20);
    i.remaining = 60; i.final_volume = 60;
    CHECK(compare_alias(me_minimum, i, 5, &p, &r) == ME_NO_ROOM);
    CHECK(compare_alias(me_within, i, 5, &p, &r) == ME_NO_ROOM);
    i.remaining = 0;
    CHECK(compare_alias(me_minimum, i, 5, &p, &r) == ME_NEED_AMOUNT);
    /* Minimum must not leak a hypothetical full-tank recipe on empty input. */
    CHECK(r.gas == 0 && r.flex == 0 && r.min_pct == 10 && r.max_pct == 85);
    CHECK(compare_alias(me_within, i, 5, &p, &r) == ME_OK && p.target_pct == 30);
    CHECK(compare_alias(me_within, i, NAN, &p, &r) == ME_INVALID);
    CHECK(compare_alias(me_minimum, i, INFINITY, &p, &r) == ME_INVALID);
    CHECK(me_minimum(NULL, 0, &p, &r) == ME_INVALID && r.gas == 0 && r.flex == 0);
    CHECK(me_within(&i, 0, NULL, &r) == ME_INVALID && r.gas == 0 && r.flex == 0);
    CHECK(me_calculate(&i, NULL) == ME_INVALID);
    i.gas_pct = i.flex_pct;
    CHECK(compare_alias(me_within, i, 0, &p, &r) == ME_INVALID);
    CHECK(compare_alias(me_minimum, i, 0, &p, &r) == ME_INVALID);
    i.gas_pct = NAN;
    CHECK(me_calculate(&i, &r) == ME_INVALID && r.gas == 0 && r.flex == 0);
    i = (me_input){0.01,0,10,40,5,85,1e-9};
    CHECK(compare_alias(me_within, i, 0, &p, &r) == ME_OK); /* Positive fill, not a full tank. */
    i = (me_input){0.01,1e-9,10,45,10,80,0.01};
    CHECK(compare_alias(me_minimum, i, 0, &p, &r) == ME_OK && near(r.flex, 1e-9, 1e-20L));
    i = (me_input){1,0.43464173398071637,82.96399148728344,0,
                   2.2214270671556235,2.221427067155624,1};
    CHECK(compare_alias(me_within, i, 0, &p, &r) == ME_UNREACHABLE && r.min_pct <= r.max_pct);
    i = (me_input){1,0,0,50,0,100,DBL_MIN * DBL_EPSILON};
    if (i.final_volume > 0) { /* On an IEEE platform this is the smallest positive double. */
        CHECK(compare_alias(me_within, i, 0, &p, &r) == ME_INVALID);
        i.remaining = i.final_volume; i.final_volume = 1; i.target_pct = 30;
        CHECK(compare_alias(me_minimum, i, 0, &p, &r) == ME_INVALID);
        /* Multiplying the tiny starting volume by 0.5 first underflows.
         * The correct ratio is exactly 2 and this pure-pump recipe exists. */
        i.current_pct = 0; i.target_pct = .5; i.flex_pct = .75;
        CHECK(compare_alias(me_minimum, i, 0, &p, &r) == ME_OK);
        CHECK(r.gas == 0 && r.flex == i.remaining * 2 && p.final_volume == i.remaining * 3);
        /* Conversely delta/denom may overflow even though the required
         * amount for a subnormal remainder is finite and representable. */
        i.capacity = 200; i.current_pct = 100; i.target_pct = i.remaining;
        CHECK(compare_alias(me_minimum, i, 0, &p, &r) == ME_OK && r.gas == 100 && r.flex == 0);
    }
    i = (me_input){10000,5000,10,10.0100001,10,10.02,10000};
    CHECK(compare_alias(me_within, i, 0, &p, &r) == ME_UNREACHABLE);
    i.target_pct = 10.01;
    CHECK(compare_alias(me_within, i, 0, &p, &r) == ME_OK);
    CHECK(compare_alias(me_minimum, i, 0, &p, &r) == ME_OK);
}

static uint32_t seed = UINT32_C(0x4d457468);
static unsigned pick(unsigned n) {
    seed = seed * UINT32_C(1664525) + UINT32_C(1013904223);
    return (unsigned)((seed >> 8) % n);
}
static void properties(void) {
    unsigned ok_f = 0, ok_m = 0, adjusted = 0, rejected = 0;
    for (trial = 1; trial <= 16000; ++trial) {
        unsigned cap = 1 + pick(800), rem = pick(cap+1), fin = rem + pick(cap-rem+1);
        unsigned gas = pick(200), flex = gas + 1 + pick(200-gas), current = pick(201), target = pick(201);
        double tol = pick(21) / 2.;
        me_input i = {cap/4., rem/4., current/2., target/2., gas/2., flex/2., fin/4.}, p;
        me_result r;
        me_status want, status;
        long double lo = 0, hi = 0, nearest = 0;
        if (!fin) want = ME_INVALID;
        else if (fin == rem) want = ME_NO_ROOM;
        else {
            lo = endpoint(i, i.final_volume, i.gas_pct);
            hi = endpoint(i, i.final_volume, i.flex_pct);
            nearest = i.target_pct < lo ? lo : i.target_pct > hi ? hi : i.target_pct;
            want = near(nearest, i.target_pct, tol + 1e-13L) ? ME_OK : ME_UNREACHABLE;
        }
        status = compare_alias(me_within, i, tol, &p, &r);
        CHECK(status == want);
        if (status == ME_OK) {
            ++ok_f;
            CHECK(p.final_volume == i.final_volume && near(p.target_pct, nearest, 2e-12L));
            CHECK(near(r.min_pct, lo, 2e-12L) && near(r.max_pct, hi, 2e-12L));
            if (p.target_pct != i.target_pct) ++adjusted;
        } else if (status == ME_UNREACHABLE) ++rejected;
        if (!rem) want = ME_NEED_AMOUNT;
        else if (near(i.current_pct, i.target_pct, tol)) want = ME_ALREADY;
        else if (cap == rem) want = ME_NO_ROOM;
        else {
            /* Independent full-tank endpoint determines whether the band is reachable. */
            lo = endpoint(i, i.capacity, i.gas_pct);
            hi = endpoint(i, i.capacity, i.flex_pct);
            want = (i.current_pct < i.target_pct ? hi >= i.target_pct - tol - 1e-13L
                                                : lo <= i.target_pct + tol + 1e-13L) ? ME_OK : ME_UNREACHABLE;
        }
        status = compare_alias(me_minimum, i, tol, &p, &r);
        CHECK(status == want);
        if (status == ME_ALREADY) CHECK(p.final_volume == i.remaining && p.target_pct == i.current_pct);
        if (status == ME_OK) {
            int raise = i.current_pct < i.target_pct;
            double pump = raise ? i.flex_pct : i.gas_pct;
            long double half = i.remaining + ((long double)p.final_volume - i.remaining)/2;
            ++ok_m;
            CHECK(p.target_pct == (raise ? i.target_pct-tol : i.target_pct+tol));
            /* Only the extreme pump can reach this boundary with the least fuel;
             * even that pump cannot enter the band with half the recipe. */
            CHECK(raise ? r.gas == 0 : r.flex == 0);
            CHECK(raise ? endpoint(i, half, pump) < p.target_pct : endpoint(i, half, pump) > p.target_pct);
        }
    }
    CHECK(ok_f > 100 && ok_m > 100 && adjusted > 100 && rejected > 100);
}
int main(void) {
    examples();
    properties();
    puts("Blend math regressions passed (16000 deterministic cases, both planners, in-place and separate).");
    return 0;
}
