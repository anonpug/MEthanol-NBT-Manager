/* SPDX-License-Identifier: MIT */
#ifndef METHANOL_MIX_H
#define METHANOL_MIX_H
/* Validation relies on ordered NaN comparisons and representable small
 * volumes. A release environment must not silently discard these checks. */
#if defined(__FAST_MATH__) || (defined(__FINITE_MATH_ONLY__) && __FINITE_MATH_ONLY__ > 0)
#error "MEthanol planner requires IEEE floating-point semantics; disable fast-math"
#endif
#ifdef __cplusplus
extern "C" {
#endif
/* All volumes use the same unit; percentages use 0..100. */
typedef struct {
    double capacity, remaining, current_pct, target_pct;
    double gas_pct, flex_pct, final_volume;
} me_input;
typedef struct {
    double gas, flex, min_pct, max_pct;
} me_result;
typedef enum { ME_OK, ME_INVALID, ME_UNREACHABLE, ME_NO_ROOM, ME_ALREADY, ME_NEED_AMOUNT } me_status;
/* Only ME_OK returns fuel to add. All other statuses leave gas and flex zero. */
me_status me_calculate(const me_input *in, me_result *out);
/* Both planners support planned == in. The planned output is the original
 * request on failure, or the actual volume and target on success/ME_ALREADY.
 * A separate input is never changed. Tolerance is in percentage points, 0..10. */
/* Compute the least positive addition that reaches the target band; the
 * requested final_volume is ignored. ME_ALREADY means zero addition; empty
 * tanks need an explicit fill quantity instead of a minimum. */
me_status me_minimum(const me_input *in, double tolerance, me_input *planned, me_result *out);
/* Fixed-volume fill: prefer the exact target; if impossible, allow the nearest
 * reachable blend only when it is within the explicitly selected tolerance. */
me_status me_within(const me_input *in, double tolerance, me_input *planned, me_result *out);
#ifdef __cplusplus
}
#endif
#endif
