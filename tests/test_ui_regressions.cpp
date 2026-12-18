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
// Exercise the actual rotary dispatch and SDK offscreen renderer, not just
// the state functions underneath it. No car data is present in this harness.
struct Dial {
    Preview& ui; Page page; PageRenderer renderer;
    std::vector<unsigned char> pixels; Frame frame;
    explicit Dial(Preview& owner, size_t width = 1280, size_t height = 480)
        : ui(owner), pixels(width * height * 4), frame{pixels.data(), width, height, width * 4} {
        ui.open(Preview::Vehicle); draw();
    }
    void draw() {
        page = Page(); ui.render(page);
        renderer.invalidate(); assert(renderer.render(page, frame));
    }
    void key(NavKey k) {
        const NavEvent ev = {k, 0, 0};
        if (!ui.edit(ev) && !ui.navigate(k) && !(k == kNavBack && ui.up())) {
            const Action a = handle(page, ev, renderer); ui.focus(page.focus);
            if (a.kind == Action::kChoose) ui.select(a.index);
        }
        draw();
    }
    void press(const char* name) {
        const size_t target = find_row(page, name);
        assert(target < page.item_count());
        for (size_t i = 0; i < page.item_count() && page.focus != target; ++i) key(kNavNext);
        assert(page.focus == target); key(kNavSelect);
    }
    bool is(const char* label, const char* text) { return same(value(page, label), text); }
};
void capacity_estimate_and_factory_review() {
    const char* factory = "Factory: 2017 US 340i xDrive sedan";
    const char* estimate = "Review sensor estimate";
    const char* fuel = "Add simulated fuel sample";
    Workspace w; me_context(&w.state, 1, 1, 1, 0, 1000);
    me_prefs p = w.prefs(); p.level_manual = 1; assert(w.update_prefs(p));
    Preview ui(w, 1000); Dial ctl(ui);
    assert(ctl.is("Tank capacity", "Not set") && ctl.is(estimate, "Manual source"));
    ctl.press("Tank capacity"); ctl.key(kNavSelect);
    assert(ctl.is("Tank capacity", "Not set"));  // do not turn an empty entry into a 1 L tank
    ctl.press(estimate);
    assert(find_row(ctl.page, "Apply sensor estimate") == ctl.page.item_count());

    ctl.press(factory);
    assert(ctl.is("Current tank capacity", "Not set"));
    assert(ctl.page.focus == find_row(ctl.page, "Keep current capacity"));
    ctl.key(kNavSelect); assert(ctl.is("Tank capacity", "Not set"));
    ctl.press(factory); ctl.key(kNavBack);
    assert(ctl.is("Tank capacity", "Not set") && ctl.page.focus == find_row(ctl.page, factory));

    ctl.press("Fuel level source"); assert(ctl.is(estimate, "No fresh pair"));
    ctl.press(fuel); assert(ctl.is(estimate, "1/3 pairs"));
    ctl.press(fuel); assert(ctl.is(estimate, "2/3 pairs"));
    ctl.press(fuel); assert(ctl.is(estimate, "~15.9 gal") && ctl.is("Tank capacity", "Not set"));
    assert(same(dashboard(ui).ethanol, "--"));  // fuel-only demo is not a new ethanol observation
    ctl.press("Volume units");
    assert(ctl.is(estimate, "~60 L") && ctl.is(factory, "~60 L"));
    ctl.press(estimate);
    assert(ctl.is("Apply sensor estimate", "~60 L") && ctl.is("Current tank capacity", "Not set"));
    ctl.key(kNavLeft); assert(ctl.is("Tank capacity", "Not set"));
    // Even with the review open and the button already focused, old evidence
    // cannot change the configured capacity. Time advancing is not a sample.
    ctl.press(estimate); ctl.key(kNavNext);
    assert(ctl.page.focus == find_row(ctl.page, "Apply sensor estimate"));
    ui.advance_fixture_ms(16000); ctl.key(kNavSelect);
    assert(ctl.is("Tank capacity", "Not set") && ctl.is(estimate, "No fresh pair"));
    ctl.press(fuel); ctl.press(fuel); ctl.press(fuel);
    ctl.press(estimate); ctl.press("Apply sensor estimate");
    assert(ctl.is("Tank capacity", "60.00 L") && ctl.is(estimate, "No fresh pair"));
    assert(!value(ctl.page, "Confirm tank and remaining fuel"));
    ctl.press("Volume units"); assert(ctl.is("Tank capacity", "15.85 gal"));

    // After applying the same nominal size, old manually entered fuel and
    // its sign-off must not survive. Just reviewing/cancelling preserves both.
    Preview manual(fixture(false, 30), 1000); Page page; open(manual, page, Preview::Vehicle);
    assert(same(value(page, "Confirm tank and remaining fuel"), "Confirmed"));
    choose(manual, page, factory); choose(manual, page, "Keep current capacity");
    assert(same(value(page, "Manual remaining fuel"), "5.28 gal"));
    assert(same(value(page, "Confirm tank and remaining fuel"), "Confirmed"));
    choose(manual, page, factory); choose(manual, page, "Apply factory capacity");
    assert(same(value(page, "Manual remaining fuel"), "Not entered"));
    assert(!value(page, "Confirm tank and remaining fuel"));
    choose(manual, page, "Manual remaining fuel"); assert(manual.edit({kNavNext, 0, 0}));
    assert(manual.edit({kNavSelect, 0, 0})); manual.render(page);
    assert(same(value(page, "Manual remaining fuel"), "0.10 gal"));

    // A larger planned fill cannot be silently shrunk to make a preset fit.
    // Independent liters disagreeing with a configured tank must not fall
    // back silently to an OBD percentage multiplied by that same capacity.
    p.capacity = 100; p.fill = 65; p.level_manual = 0; assert(w.update_prefs(p));
    Preview conflict(w, 1000); open(conflict, page, Preview::Vehicle);
    for (unsigned i = 0; i < 3; ++i) choose(conflict, page, fuel);
    assert(same(value(page, estimate), "Fill too large"));
    choose(conflict, page, estimate);
    assert(find_row(page, "Apply sensor estimate") == page.item_count());
    choose(conflict, page, factory); choose(conflict, page, "Apply factory capacity");
    assert(same(value(page, "Current tank capacity"), "26.42 gal"));
    choose(conflict, page, "Keep current capacity");
    assert(same(value(page, "Tank capacity"), "26.42 gal"));
    p.capacity = 15; p.fill = 0; assert(w.update_prefs(p));
    Preview mismatch(w, 1000); open(mismatch, page, Preview::Vehicle); choose(mismatch, page, fuel);
    assert(same(value(page, "Level source"), "Capacity mismatch"));
    assert(same(value(page, "Current remaining fuel"), "--") && same(value(page, "Tank level"), "--"));
    me_samples(&w.state, 1100, 1100, {20, 1100, 1}, {50, 1100, 1});
    me_idrive_fuel_event(&w.state, 1100, 1100, 1, "{\"fuel\":{\"tanklevel\":20,\"range\":100,\"reserve\":4}}");
    assert(me_get(&w.state, 1100).phase == ME_TANK_CAPACITY_CONFLICT);
    me_ui drawn; me_render(&w.state, 1100, &drawn);
    assert(same(drawn.label[ME_UI_STATUS], "Fuel exceeds set capacity. Check tank size."));
    assert(strstr(drawn.label[ME_UI_SOURCE], "CAPACITY MISMATCH"));
    assert(same(drawn.label[ME_UI_REMAINING], "--") && same(drawn.label[ME_UI_TOTAL], "--"));
}
void settings_source_words_fit() {
    // Exercise the longest source values in the drawn UI, not just the model.
    const size_t sizes[][2] = {{1280,480}, {1440,540}, {800,480}};
    const char* states[] = {"Auto level: waiting", "Simulated OBD level", "Capacity mismatch"};
    for (const auto& size : sizes) for (unsigned state = 0; state < 3; ++state) {
        Workspace w = fixture(true, 30);
        const uint64_t now = state ? 1200 : 4500;
        if (state == 2)
            me_idrive_fuel_event(&w.state, now, now, 1, "{\"fuel\":{\"tanklevel\":70,\"range\":100,\"reserve\":4}}");
        Preview ui(w, now); Dial ctl(ui, size[0], size[1]);
        const size_t index = find_row(ctl.page, "Level source");
        assert(index < ctl.page.item_count() && ctl.is("Level source", states[state]));
        for (size_t i = 0; i <= index && ctl.page.focus != index; ++i) ctl.key(kNavNext);
        assert(ctl.page.focus == index);
        lv_obj_t* const screen = ctl.renderer.surface().screen();
        const lv_obj_t* name = NULL;
        const lv_obj_t* status = NULL;
        for (uint32_t i = 0; i < lv_obj_get_child_count(screen); ++i) {
            lv_obj_t* const node = lv_obj_get_child(screen, i);
            if (!lv_obj_check_type(node, &lv_label_class)) continue;
            const char* const word = lv_label_get_text(node);
            if (same(word, "Level source")) name = node;
            if (same(word, states[state])) status = node;
        }
        assert(name && status); // LVGL uses ellipsis text when its measured label doesn't fit.
        lv_area_t label_box = {}, value_box = {};
        lv_obj_get_coords(name, &label_box); lv_obj_get_coords(status, &value_box);
        const lv_font_t* font = lv_obj_get_style_text_font(status, LV_PART_MAIN);
        assert(nbt::ui::draw::text_width(states[state], font) <= lv_obj_get_content_width(status));
        assert(label_box.y1 == value_box.y1 && label_box.x2 < value_box.x1 - 2);
    }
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
void live_trace_order_and_expiry() {
    Workspace w = fixture(true, 30);
    for (unsigned i = 1; i <= 16; ++i) {
        const uint64_t t = 1000 + i*500;
        me_samples(&w.state, t, t, {double((i*7) % 101), t, 1}, {34, t, 1});
    }
    Preview ui(w, 9000); Dial ctl(ui);
    ui.open(Preview::Live); ctl.draw();
    const auto cyan = [&](unsigned x, unsigned y) {
        const unsigned char* p = &ctl.pixels[y * ctl.frame.stride + x * 4];
        return p[2] == 0x74 && p[1] == 0xcd && p[0] == 0xef;
    };
    int last_x=0, last_y=0;
    for (unsigned i = 0; i < ME_TREND_COUNT; ++i) {
        const unsigned pct = ((5+i)*7) % 101;
        char label[24], expected[12];
        snprintf(label, sizeof(label), "Sample %u", i+1);
        snprintf(expected, sizeof(expected), "E%u", pct);
        assert(ctl.is(label, expected)); // Text and chart agree after the ring wraps.
        const int x = 472 + int(i)*676/11, y = 230 - int(pct*90/100);
        assert(cyan(x,y));
        if (i) {
            const int mid_x = (last_x+x)/2, mid_y = (last_y+y)/2;
            bool connected = false;
            for (int dy=-2; dy<=2; ++dy) connected = connected || cyan(mid_x, mid_y+dy);
            assert(connected);
        }
        last_x=x; last_y=y;
    }
    ui.advance_fixture_ms(3000); ctl.draw();
    assert(ctl.is("Current reading", "--") && find_row(ctl.page, "Sample 1") == ctl.page.item_count());
    for (unsigned y=140; y<235; ++y) for (unsigned x=465; x<1160; ++x)
        assert(!cyan(x,y)); // Never leave a line painted across missing/stale readings.
}
// Color preferences must be explicit, reversible and independent of fuel data.
void appearance_through_rotary() {
    static const char* const names[] = {"BMW Orange", "Blue", "Green", "Lavender", "Rose"};
    const uint32_t colors[] = {0xffae63,0x60aaec,0x9ee0a3,0xc5b5ff,0xef7777};
    using namespace methanol;
    assert(theme::from_id(NULL) == colors[0] && theme::from_id("") == colors[0] &&
           theme::from_id("not-a-color") == colors[0] && theme::choice(theme::Count).rgb == colors[0]);
    Workspace w = fixture(false, 30);
    assert(w.lock(1000) && w.begin_verify(2000));
    assert(me_manual(&w.state, 1, 33) && me_confirm(&w.state, 1, 0, 0, 2000));
    Preview ui(w, 2000); Dial ctl(ui);
    ui.open(); ctl.draw(); // Category focus; nothing has been applied yet.
    for (int i = 0; i < 9 && ui.screen() != Preview::Appearance; ++i) ctl.key(kNavNext);
    assert(ui.screen() == Preview::Appearance); ctl.key(kNavSelect);
    assert(ctl.is(names[0], "Selected") && ctl.page.focus == 0);
    const auto rgb = [&](unsigned x, unsigned y) -> uint32_t {
        const unsigned char* p = &ctl.pixels[y * ctl.frame.stride + x * 4];
        return (uint32_t(p[2]) << 16) | (uint32_t(p[1]) << 8) | p[0];
    };
    for (unsigned i = 0; i < theme::Count; ++i) {
        assert(same(theme::choice(i).label, names[i]) && theme::from_id(theme::choice(i).id) == colors[i]);
        assert(rgb(440, 157 + 37*i) == colors[i]); // Actual five offscreen swatches.
        if (i) {
            ctl.key(kNavNext);
            assert(ctl.page.focus == i && ctl.is(names[i-1], "Selected"));
            assert(dashboard(ui).accent == colors[i-1]); // Browsing is not an edit.
            ctl.key(kNavSelect);
        }
        assert(ctl.is(names[i], "Selected") && dashboard(ui).accent == colors[i]);
        assert(rgb(72, 54) == colors[i] && rgb(600, 157 + 37*i - 15) == 0x74cdef);
        // Labels identify selection without relying on color alone.
        for (unsigned j = 0; j < theme::Count; ++j)
            assert((j == i) == same(value(ctl.page, names[j]), "Selected"));
    }
    ui.open(Preview::Appearance); ctl.draw();
    assert(ctl.page.focus == find_row(ctl.page, "Rose")); // Returning starts on the saved choice.
    ctl.press("Restore BMW Orange");
    assert(ctl.is("BMW Orange", "Selected") && dashboard(ui).accent == colors[0]);
    ui.open(Preview::Verify); ctl.draw();
    assert(ctl.is("Measured ethanol", "E33") && ctl.is("Confirm measured ethanol", "Confirmed"));
    ctl.press("Save verified reading");
    assert(ctl.is("Predicted blend", "E30") && ctl.is("Saved measured blend", "E33"));
    assert(ctl.is("Measured minus predicted", "+3 pp")); // The appearance changes did not cancel verification.

    Workspace inactive;
    Preview no_context(inactive, 2000); Page p;
    open(no_context, p, Preview::Appearance); choose(no_context, p, "Blue");
    assert(same(value(p, "BMW Orange"), "Selected"));

    Preview custom(fixture(false, 30), 1000);
    for (unsigned i = 0; i < 5; ++i) assert(custom.dashboard_event(kNavNext));
    assert(!custom.dashboard_event(kNavSelect)); // Outer controller opens the custom page.
    p = Page(); custom.render(p);
    assert(p.focus == find_row(p, "Target ethanol") && same(value(p, "Target ethanol"), "E30"));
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
    capacity_estimate_and_factory_review(); appearance_through_rotary(); live_trace_order_and_expiry();
    settings_source_words_fit();
    puts("MEthanol UI regressions passed");
    return 0;
}
