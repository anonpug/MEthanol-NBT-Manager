/* SPDX-License-Identifier: MIT */
#ifndef METHANOL_MIX_H
#define METHANOL_MIX_H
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
me_status me_calculate(const me_input *in, me_result *out);
/* Compute the least positive addition that reaches the target band. If the
 * current blend is already in band, return ME_ALREADY (zero addition). Empty
 * tanks require a specified fill quantity. Never alter the requested target. */
me_status me_minimum(const me_input *in, double tolerance, me_input *planned, me_result *out);
/* Fixed-volume fill: prefer the exact target; if impossible, allow the nearest
 * reachable blend only when it is within the explicitly selected tolerance. */
me_status me_within(const me_input *in, double tolerance, me_input *planned, me_result *out);
#ifdef __cplusplus
}
#endif
#endif
