/* SPDX-License-Identifier: MIT */
#ifndef METHANOL_DISPLAY_H
#define METHANOL_DISPLAY_H
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

/* Formatting only: never round the mix, or turn a missing sensor into zero. */
static inline double me_display_volume(double liters, unsigned metric) {
    return metric ? liters : liters / 3.785411784;
}
static inline char *me_format_volume_units(int hundredths, unsigned metric, char *out, size_t size) {
    snprintf(out, size, "%d.%02d %s", hundredths / 100, hundredths % 100, metric ? "L" : "gal");
    return out;
}
static inline char *me_format_volume(double liters, unsigned metric, char *out, size_t size) {
    if (!(liters >= 0 && liters <= 10000)) { snprintf(out, size, "--"); return out; }
    return me_format_volume_units((int)floor(me_display_volume(liters, metric) * 100. + .5),
                                  metric, out, size);
}
/* Apportion the rounded total by largest fractional remainder; the displayed
 * components always add to the displayed total in the chosen units. */
static inline void me_format_fuel_volumes(double flex, double gas, unsigned metric,
                                          char *f, char *g, char *total, size_t size) {
    double x, y;
    int fx, gx, sum, extra;
    if (!(flex >= 0 && gas >= 0 && flex + gas <= 10000)) {
        snprintf(f, size, "--"); snprintf(g, size, "--"); snprintf(total, size, "--"); return;
    }
    x = me_display_volume(flex, metric) * 100.;
    y = me_display_volume(gas, metric) * 100.;
    fx = (int)floor(x); gx = (int)floor(y);
    sum = (int)floor(x + y + .5); extra = sum - fx - gx;
    if (extra == 2) { ++fx; ++gx; }
    else if (extra == 1) { if (x - fx >= y - gx) ++fx; else ++gx; }
    me_format_volume_units(fx, metric, f, size); me_format_volume_units(gx, metric, g, size);
    me_format_volume_units(sum, metric, total, size);
}
/* Preserve the milli-percentage-point precision available in a fill record.
 * Whole-percent current readouts use the separate me_ethanol_percent gate. */
static inline char *me_format_blend(double eth, unsigned min_decimals, char *out, size_t size) {
    char buf[32];
    unsigned mp, decimals = 3;
    size_t end;
    if (!(eth >= 0 && eth <= 100)) { snprintf(out, size, "--"); return out; }
    mp = (unsigned)(eth * 1000. + .5);
    snprintf(buf, sizeof(buf), "E%u.%03u", mp / 1000, mp % 1000);
    end = strlen(buf);
    while (decimals > min_decimals && buf[end-1] == '0') { buf[--end] = '\0'; --decimals; }
    if (buf[end-1] == '.') buf[end-1] = '\0';
    snprintf(out, size, "%s", buf);
    return out;
}
#endif
