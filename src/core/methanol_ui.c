/* SPDX-License-Identifier: MIT */
#include "methanol_ui.h"
#include "methanol_display.h"
#include <stdio.h>
#include <string.h>

void me_render(const me_state *s, uint64_t now, me_ui *u) {
    static const char *const msg[] = {
        "Waiting for valid fuel readings", "Waiting for Park and zero speed",
        "Confirm ethanol value is measured", "Confirm pump fuel composition",
        "Confirm estimated remaining fuel / tank capacity", "Estimate only - stop at pump shutoff",
        "Target unreachable with selected fuels", "Insufficient tank space", "Invalid fuel settings",
        "Saved pre-refueling estimate - reset after fueling", "Set your vehicle tank capacity in OPTION",
        "Already within target band - no fuel needed", "Empty tank - choose full or partial fill"
    };
    static const unsigned preset[] = {30, 40, 50, 60, 85};
    const me_view v = me_get(s, now), current = me_get_readings(s, now);
    const unsigned units = s->prefs.units;
    const size_t n = sizeof u->label[0];
    char flex[32], gas[32], requested[32], planned[32];
    unsigned i;
    memset(u, 0, sizeof *u);
    u->preset = 5;
    for (i = 0; i < 5; i++) if (s->prefs.target == preset[i]) u->preset = i;

    if (current.has_ethanol) {
        snprintf(u->label[ME_UI_ETHANOL], n, "E%d", me_ethanol_percent(current.ethanol));
        u->gauge = (unsigned)(current.ethanol * 42 / 100 + .5) + 1;
    } else strcpy(u->label[ME_UI_ETHANOL], "--");
    if (current.has_level) me_format_volume(current.remaining, units, u->label[ME_UI_REMAINING], n);
    else strcpy(u->label[ME_UI_REMAINING], "--");
    me_format_blend(s->prefs.target, 0, requested, sizeof requested);
    snprintf(u->label[ME_UI_TARGET], n, "%s", requested);
    snprintf(u->label[ME_UI_PUMPS], n, "PUMP %s / GAS %s",
             me_format_blend(s->prefs.flex, 0, flex, sizeof flex),
             me_format_blend(s->prefs.gas, 0, gas, sizeof gas));
    if (s->prefs.capacity > 0) me_format_volume(s->prefs.capacity, units, u->label[ME_UI_CAPACITY], n);
    else strcpy(u->label[ME_UI_CAPACITY], "NOT SET");

    if (v.phase == ME_READY || v.phase == ME_LOCKED || v.phase == ME_ALREADY_IN_BAND) {
        me_format_fuel_volumes(v.result.flex, v.result.gas, units, u->label[ME_UI_FLEX],
                               u->label[ME_UI_GAS], u->label[ME_UI_TOTAL], n);
        me_format_blend(v.input.target_pct, 2, planned, sizeof planned);
    } else {
        strcpy(u->label[ME_UI_FLEX], "--"); strcpy(u->label[ME_UI_GAS], "--"); strcpy(u->label[ME_UI_TOTAL], "--");
    }
    if (v.phase == ME_LOCKED)
        snprintf(u->label[ME_UI_STATUS], n, "Locked: requested %.12s, planned %.12s - stop at pump shutoff", requested, planned);
    else if ((v.phase == ME_READY || v.phase == ME_ALREADY_IN_BAND) && v.input.target_pct != s->prefs.target)
        snprintf(u->label[ME_UI_STATUS], n, "%s: requested %.12s, planned %.12s",
                 v.phase == ME_ALREADY_IN_BAND ? "Already in band" : "Within tolerance", requested, planned);
    else if (v.phase == ME_READY && s->prefs.minimum)
        snprintf(u->label[ME_UI_STATUS], n, "Minimum fill - estimated %s", planned);
    else if (v.phase == ME_NOT_PARKED && s->drive_view && s->visible && s->focused && !s->blocked)
        snprintf(u->label[ME_UI_STATUS], n, "Drive: live readings only - park to edit");
    else if (v.phase == ME_IMPOSSIBLE)
        snprintf(u->label[ME_UI_STATUS], n, "Reachable range E%.1f - E%.1f", v.result.min_pct, v.result.max_pct);
    else snprintf(u->label[ME_UI_STATUS], n, "%s", msg[v.phase]);
    snprintf(u->label[ME_UI_SOURCE], n, "%s / %s",
             s->prefs.ethanol_manual ? "MANUAL ETHANOL" : "LIVE ETHANOL",
             s->prefs.level_manual ? "MANUAL LEVEL" : current.from_idrive ? "iDRIVE FUEL" :
             current.has_level ? "OBD ESTIMATE" : "WAITING");
}
