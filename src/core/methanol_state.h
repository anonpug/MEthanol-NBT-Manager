/* SPDX-License-Identifier: MIT */
#ifndef METHANOL_STATE_H
#define METHANOL_STATE_H
#include <stdint.h>
#include "methanol_mix.h"
#ifdef __cplusplus
extern "C" {
#endif
/* Internally liters, percentages 0..100. All time values monotonic milliseconds. */
enum { ME_PROFILE_COUNT=3, ME_TARGET_COUNT=3, ME_HISTORY_COUNT=8, ME_TREND_COUNT=12, ME_STABILITY_BUCKETS=12 };
/* History contains estimates, never claims actual quantities without confirmation. */
enum { ME_FILL_PLANNED=1, ME_FILL_MATCHED, ME_FILL_VERIFIED, ME_FILL_UNVERIFIED };
typedef struct { uint32_t gas_ml, flex_ml, predicted_mp, measured_mp; unsigned status; } me_fill_record;
typedef struct {
 double capacity, target, gas, flex, fill;
 unsigned units, ethanol_manual, level_manual, minimum, tolerance;
 unsigned profile_mask, profile_gas[ME_PROFILE_COUNT], profile_flex[ME_PROFILE_COUNT];
 unsigned saved_mask, saved_target[ME_TARGET_COUNT], history_count;
 me_fill_record history[ME_HISTORY_COUNT]; /* newest first */
} me_prefs;
typedef struct { double value; uint64_t at; unsigned valid; } me_sample;
typedef enum { ME_WAITING, ME_NOT_PARKED, ME_CONFIRM_ETHANOL, ME_CONFIRM_PUMP, ME_CONFIRM_TANK, ME_READY, ME_IMPOSSIBLE, ME_FULL, ME_BAD_INPUT, ME_LOCKED, ME_SET_CAPACITY, ME_ALREADY_IN_BAND, ME_CHOOSE_AMOUNT, ME_TANK_CAPACITY_CONFLICT } me_phase;
typedef struct { me_phase phase; me_input input; me_result result; unsigned has_ethanol, has_level, from_idrive, capacity_conflict; double ethanol, remaining; } me_view;
/* A one-second bucket preserves every sample's extrema, including high-rate input.
 * At most 12 buckets are needed to cover a complete ten-second window. */
typedef struct { uint64_t first; double low, high; } me_stability_bucket;
typedef struct { uint64_t sequence, at; double value; unsigned valid; } me_event_stamp;
typedef struct { uint64_t at; double value; unsigned seen, conflict; } me_obd_stamp;
enum { ME_CAPACITY_REQUIRED_PAIRS=3, ME_CAPACITY_PAIR_SKEW_MS=500 };
typedef enum { ME_CAPACITY_UNAVAILABLE, ME_CAPACITY_MANUAL, ME_CAPACITY_WAITING,
 ME_CAPACITY_GATHERING, ME_CAPACITY_FILL_CONFLICT, ME_CAPACITY_READY } me_capacity_status;
typedef struct { me_capacity_status status; unsigned pairs; double liters; } me_capacity_report;
typedef struct { me_prefs prefs; me_sample ethanol, level, idrive; unsigned confirmed_idrive; double manual_ethanol, manual_remaining, confirmed_ethanol, confirmed_level, conflicting_liters; unsigned manual_ethanol_set, manual_remaining_set, active_confirmed, pump_confirmed, tank_confirmed, visible, focused, parked, drive_view, blocked, locked; uint64_t opened, last_frame, verify_started, trend_last_at; double trend_slots[ME_TREND_COUNT]; unsigned trend_count, trend_next, verifying; me_view snapshot; double capacity_pairs[ME_CAPACITY_REQUIRED_PAIRS], capacity_pct[ME_CAPACITY_REQUIRED_PAIRS], capacity_liters[ME_CAPACITY_REQUIRED_PAIRS]; uint64_t capacity_at[ME_CAPACITY_REQUIRED_PAIRS], capacity_level_at; unsigned capacity_count, capacity_pending, capacity_hold;
 me_stability_bucket stability[ME_STABILITY_BUCKETS]; unsigned stability_count, stability_newest; uint64_t stability_floor, stability_last_at;
 me_event_stamp idrive_event, capacity_event; me_obd_stamp ethanol_stamp, level_stamp;
} me_state;
void me_defaults(me_prefs *p);
int me_prefs_valid(const me_prefs *p);
void me_init(me_state *s);
void me_context(me_state *s, unsigned visible, unsigned focused, unsigned parked, unsigned blocked, uint64_t now);
/* Drive observation is opt-in for verified forward gear only. Never enables editing. */
void me_context_mode(me_state *s, unsigned visible, unsigned focused, unsigned parked, unsigned drive_view, unsigned blocked, uint64_t now);
int me_update_prefs(me_state *s, const me_prefs *p);
int me_manual(me_state *s, unsigned ethanol, double value);
int me_confirm(me_state *s, unsigned active, unsigned pump, unsigned tank, uint64_t now);
void me_samples(me_state *s, uint64_t now, uint64_t frame_at, me_sample ethanol, me_sample level);
void me_invalidate_live(me_state *s);
void me_expire_live(me_state *s, uint64_t now);
/* CDS sensors.fuel tanklevel is remaining liters, NOT nominal capacity.
 * Pair distinct fresh readings with independently REPORTED OBD fuel-level pct;
 * never derive that pct from liters or a stored tank size. Both clocks must use
 * the same monotonic time base. Events may arrive in either order. The result
 * is an estimate, not a manufacturer specification; never auto-apply it. */
int me_parse_fuel_liters(const char *payload,double *liters);
/* A source update needs its producer's monotonic timestamp and nonzero sequence
 * from the same observation, not a poll time/counter. Both must advance.
 * Legacy unsequenced calls invalidate that source rather than refreshing it. */
/* Normal CDS ingress feeds both the current volume and the estimator. Calling
 * the estimation-only entry with the same event is idempotent. */
void me_idrive_fuel_event(me_state *s,uint64_t now,uint64_t producer_at,uint64_t sequence,const char *payload);
void me_capacity_observe_event(me_state *s,uint64_t now,uint64_t producer_at,uint64_t sequence,const char *payload);
void me_idrive_fuel(me_state *s,uint64_t now,const char *payload);
void me_capacity_observe(me_state *s,uint64_t now,const char *payload);
int me_capacity_suggest(const me_state *s,uint64_t now,double *liters);
me_capacity_report me_capacity_progress(const me_state *s,uint64_t now);
/* A UI must pass the last displayed liters; reject a replaced/expired offer. */
int me_capacity_accept_shown(me_state *s,uint64_t now,double shown_liters);
/* Only after the user explicitly verifies a nominal spec for their vehicle. */
int me_capacity_select_nominal(me_state *s,double nominal_liters);
int me_capacity_accept(me_state *s,uint64_t now);
/* Independent of any locked plan. Only the current source fields are populated. */
me_view me_get_readings(const me_state *s,uint64_t now);
/* Whole-percent display/confirmation quantizer: 0.5 rounds up; invalid = -1. */
int me_ethanol_percent(double value);
me_view me_get(const me_state *s, uint64_t now);
int me_lock(me_state *s, uint64_t now);
int me_reset(me_state *s, uint64_t now);
/* Fixed versioned byte format; rejects corrupt data, never stores readings or confirmation. */
enum { ME_PREF_V1_BYTES=36, ME_PREF_BYTES=224 };
int me_smart_target(me_state *s,uint64_t now);
int me_profile(me_state *s,unsigned slot,unsigned save);
int me_saved_target(me_state *s,unsigned slot,unsigned save);
int me_begin_verify(me_state *s,uint64_t now);
int me_verify_fill(me_state *s,uint64_t now);
int me_discard_fill(me_state *s,uint64_t now);
int me_stable(const me_state *s,uint64_t now);
/* Chart samples oldest first. Unavailable indices return -1 (never an E%). */
double me_trend_value(const me_state *s,unsigned chronological_index);
int me_encode_prefs(const me_prefs *p, unsigned char out[ME_PREF_BYTES]);
int me_decode_prefs(const unsigned char *data, unsigned size, me_prefs *p);
#ifdef __cplusplus
}
#endif
#endif
