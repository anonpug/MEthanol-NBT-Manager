// SPDX-License-Identifier: MPL-2.0
// Run with make test-ui NBT_SDK_DIR=/path/to/pinned/sdk. No window, car or network.
#include <assert.h>
#include <string.h>
#include <vector>
#include "settings_ui.hpp"
#include "core/methanol_ui.h"

using methanol::Dashboard;
using methanol::Preview;
using methanol::Workspace;
using namespace nbt::ui;

namespace {
bool same(const char* a, const char* b) { return a && b && strcmp(a, b) == 0; }
size_t find_row(const Page& page, const char* name) {
    for (size_t i = 0; i < page.item_count(); ++i) {
        Item row = {}; page.items->get(i, row);
        if (same(row.text, name)) return i;
    }
    return page.item_count();
}
const char* value(const Page& page, const char* name) {
    const size_t i = find_row(page, name);
    assert(i < page.item_count());
    Item row = {}; page.items->get(i, row); return row.value;
}
void choose(Preview& ui, Page& page, const char* name) {
    const size_t i = find_row(page, name); assert(i < page.item_count());
    ui.select(i); page = Page(); ui.render(page);
}
void open(Preview& ui, Page& page, Preview::Screen s) { ui.open(s); page = Page(); ui.render(page); }
int cents(const char* str) {
    int whole, part; assert(sscanf(str, "%d.%d", &whole, &part) == 2);
    return whole * 100 + part;
}
Workspace fixture(bool live, double target, unsigned tolerance = 0) {
    Workspace w;
    me_context(&w.state, 1, 1, 1, 0, 1000);
    me_prefs p = w.prefs();
    p.gas = 10; p.flex = 85; p.capacity = 60; p.fill = 20;
    p.target = target; p.tolerance = tolerance; p.level_manual = p.ethanol_manual = !live;
    assert(w.update_prefs(p));
    if (live) {
        me_samples(&w.state, 1000, 1000, {20, 1000, 1}, {100. / 3., 1000, 1});
    } else {
        assert(me_manual(&w.state, 1, 20)); assert(me_manual(&w.state, 0, 20));
    }
    assert(me_confirm(&w.state, 1, 1, 1, 1000));
    return w;
}
Dashboard dashboard(Preview& ui) {
    Dashboard d("--", "--", "--", "--", "--", "--", "--", 0, -1, true);
    ui.update_dashboard(d); return d;
}
void locked_adjustment_and_current() {
    Workspace w = fixture(true, 53, 1);
    Preview ready(w, 1000);
    Dashboard a = dashboard(ready);
    assert(same(a.target, "E53") && same(a.planned, "Planned E52.50") && !a.plan_locked);
    assert(w.lock(1000));
    me_samples(&w.state, 2000, 2000, {40.5, 2000, 1}, {50., 2000, 1});
    Preview locked(w, 2000);
    Dashboard d = dashboard(locked);
    assert(d.plan_locked && same(d.target, "E53") && same(d.planned, a.planned));
    assert(same(d.ethanol, "E41") && strstr(d.remaining, "50.0%"));
    assert(same(d.total, a.total) && same(d.gas, a.gas) && same(d.flex, a.flex));
    const unsigned pos = locked.preset_focus();
    assert(locked.dashboard_event(kNavNext) && locked.dashboard_event(kNavSelect));
    assert(locked.preset_focus() == pos && same(dashboard(locked).target, "E53"));
    Page p; open(locked, p, Preview::Live);
    assert(same(value(p, "Current reading"), "E41"));

    Preview stale(w, 4500); d = dashboard(stale);
    assert(same(d.ethanol, "--") && same(d.remaining, "--") && same(d.total, a.total));
    open(stale, p, Preview::Live);
    assert(same(value(p, "Current reading"), "--") && find_row(p, "Sample 1") == p.item_count());
    open(stale, p, Preview::Vehicle);
    assert(same(value(p, "Current remaining fuel"), "--") && same(value(p, "Tank level"), "--"));
    me_ui cview;
    me_render(&w.state, 2000, &cview);
    assert(same(cview.label[ME_UI_ETHANOL], "E41") && strstr(cview.label[ME_UI_STATUS], "planned E52.50"));
    me_render(&w.state, 4500, &cview);
    assert(same(cview.label[ME_UI_ETHANOL], "--") && same(cview.label[ME_UI_REMAINING], "--"));
    assert(same(cview.label[ME_UI_TOTAL], a.total));
}
void verify_sources_and_result() {
    Workspace w = fixture(false, 30);
    assert(w.lock(1000));
    Preview manual(w, 1000);
    Page p; open(manual, p, Preview::Verify);
    assert(same(value(p, "Measured ethanol"), "--"));  // no pre-fill value on the post-fill page
    choose(manual, p, "Start post-fill verification");
    assert(same(value(p, "Measured ethanol"), "--"));
    choose(manual, p, "Measured ethanol");
    for (int i = 0; i < 33; ++i) assert(manual.edit({kNavNext, 0, 0}));
    assert(manual.edit({kNavSelect, 0, 0})); manual.render(p);
    assert(same(value(p, "Measured ethanol"), "E33"));
    choose(manual, p, "Confirm measured ethanol"); choose(manual, p, "Save verified reading");
    assert(same(value(p, "Predicted blend"), "E30") && same(value(p, "Saved measured blend"), "E33"));
    assert(same(value(p, "Measured minus predicted"), "+3 pp"));
    open(manual, p, Preview::History);
    assert(same(value(p, "Measured minus predicted"), "+3 pp"));

    Workspace auto_src = fixture(true, 30);
    assert(auto_src.lock(1000) && auto_src.begin_verify(1500));
    for (unsigned i = 1; i <= 13; ++i) {
        uint64_t t = 1500 + 1000*i;
        me_samples(&auto_src.state, t, t, {29.375, t, 1}, {50, t, 1});
    }
    Preview live(auto_src, 14500); open(live, p, Preview::Verify);
    assert(same(value(p, "Ethanol source"), "Simulated live") && same(value(p, "Measured ethanol"), "E29.375"));
    choose(live, p, "Measured ethanol"); assert(!live.edit({kNavNext, 0, 0})); // not a manual override
    choose(live, p, "Confirm measured ethanol"); choose(live, p, "Save verified reading");
    assert(same(value(p, "Saved measured blend"), "E29.375"));
    assert(same(value(p, "Measured minus predicted"), "-0.625 pp"));
    Preview stale(auto_src, 17000); open(stale, p, Preview::Verify);
    assert(same(value(p, "Measured ethanol"), "--"));
    choose(stale, p, "Confirm measured ethanol"); choose(stale, p, "Save verified reading");
    assert(find_row(p, "Saved measured blend") == p.item_count());
}
void units_focus_and_renderer() {
    Workspace w = fixture(false, 32);
    Preview ui(w, 1000);
    Dashboard d = dashboard(ui);
    assert(d.accent == Workspace::DefaultAccent && same(d.total, "5.28 gal"));
    assert(strstr(d.info, "Partial fill") && strstr(d.info, "Manual ethanol"));
    assert(strstr(d.gas_label, "E10") && strstr(d.flex_label, "E85"));
    assert(cents(d.flex) + cents(d.gas) == cents(d.total));
    Page p; open(ui, p, Preview::Vehicle); choose(ui, p, "Volume units");
    d = dashboard(ui); assert(same(d.total, "20.00 L") && cents(d.flex) + cents(d.gas) == 2000);
    for (unsigned unit = 0; unit < 2; ++unit) for (unsigned i = 0; i <= 250; ++i) {
        char f[32], g[32], total[32];
        me_format_fuel_volumes(i/7., (250-i)/13., unit, f, g, total, sizeof f);
        assert(cents(f) + cents(g) == cents(total));
        if (!i) assert(cents(f) == 0);
        if (i == 250) assert(cents(g) == 0);
    }
    open(ui, p, Preview::Sources); choose(ui, p, "Ethanol source");
    open(ui, p, Preview::Live);
    for (unsigned i = 0; i < ME_TREND_COUNT+3; ++i) {
        choose(ui, p, "New simulated sample");
        assert(p.focus == find_row(p, "New simulated sample"));
    }
    assert(find_row(p, "Sample 12") < p.item_count());

    PageRenderer renderer;
    std::vector<unsigned char> pixels(1280*480*4);
    Frame frame = {pixels.data(), 1280, 480, 1280*4};
    renderer.invalidate(); assert(renderer.render(p, frame));
    const uint32_t live_digest = frame.digest();
    assert(live_digest != 0);
    open(ui, p, Preview::Plan);
    renderer.invalidate(); assert(renderer.render(p, frame));
    assert(frame.digest() != live_digest);
}
}
int main() {
    locked_adjustment_and_current(); verify_sources_and_result(); units_focus_and_renderer();
    puts("MEthanol UI regressions passed");
    return 0;
}
