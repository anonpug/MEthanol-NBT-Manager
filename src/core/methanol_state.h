/* SPDX-License-Identifier: MIT */
#ifndef METHANOL_STATE_H
#define METHANOL_STATE_H
#include <stdint.h>
#include "methanol_mix.h"
#ifdef __cplusplus
extern "C" {
#endif
/* Internally liters, percentages 0..100. All time values monotonic milliseconds. */
enum { ME_PROFILE_COUNT=3, ME_TARGET_COUNT=3, ME_HISTORY_COUNT=8, ME_TREND_COUNT=12 };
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
typedef enum { ME_WAITING, ME_NOT_PARKED, ME_CONFIRM_ETHANOL, ME_CONFIRM_PUMP, ME_CONFIRM_TANK, ME_READY, ME_IMPOSSIBLE, ME_FULL, ME_BAD_INPUT, ME_LOCKED, ME_SET_CAPACITY, ME_ALREADY_IN_BAND, ME_CHOOSE_AMOUNT } me_phase;
typedef struct { me_phase phase; me_input input; me_result result; unsigned has_ethanol, has_level, from_idrive; double ethanol, remaining; } me_view;
typedef struct { me_prefs prefs; me_sample ethanol, level, idrive; unsigned confirmed_idrive; double manual_ethanol, manual_remaining, confirmed_ethanol, confirmed_level; unsigned manual_ethanol_set, manual_remaining_set, active_confirmed, pump_confirmed, tank_confirmed, visible, focused, parked, drive_view, blocked, locked; uint64_t opened, last_frame, verify_started, trend_at[ME_TREND_COUNT]; double trend[ME_TREND_COUNT]; unsigned trend_count, verifying; me_view snapshot; double capacity_pairs[3], capacity_last_pct; uint64_t capacity_at[3], capacity_level_at; unsigned capacity_count; } me_state;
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
 * Pair distinct fresh readings with OBD fuel-level percent while parked.
 * Suggestion is ephemeral and requires explicit acceptance. */
int me_parse_fuel_liters(const char *payload,double *liters);
void me_idrive_fuel(me_state *s,uint64_t now,const char *payload);
void me_capacity_observe(me_state *s,uint64_t now,const char *payload);
int me_capacity_suggest(const me_state *s,uint64_t now,double *liters);
int me_capacity_accept(me_state *s,uint64_t now);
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
int me_encode_prefs(const me_prefs *p, unsigned char out[ME_PREF_BYTES]);
int me_decode_prefs(const unsigned char *data, unsigned size, me_prefs *p);
#ifdef __cplusplus
}
#endif
#endif
