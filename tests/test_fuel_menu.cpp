// SPDX-License-Identifier: MPL-2.0
// Off-car test of the vehicle's fuel settings: the real rotary dispatch and
// SDK offscreen renderer, with invented car-data values and clock. With an
// output folder argument it also writes each page as a 1280x480 PPM.
#if defined(ME_HOST_PREVIEW) || defined(__arm__) || defined(__QNXNTO__)
#error "Compile this test without the desktop fixture and never for a vehicle"
#endif

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <algorithm>
#include <map>
#include <string>
#include <vector>
#include "fuel_menu.hpp"
#include "repaint.hpp"
#include "fixtures/beta2_records.h"
#include "fixtures/beta5_records.h"

namespace {
using methanol::FuelMenu;
using namespace nbt::ui;

uint64_t now = 1000;
uint64_t clock_ms() { return now; }
bool same(const char* a, const char* b) { return a && b && !strcmp(a, b); }

struct FakeFeed : methanol::FuelFeed {
  bool on = true, has = false;
  uint64_t seq = 0;
  std::string text;
  bool granted() const override { return on; }
  bool read(char* value, size_t size, uint64_t* sequence) override {
    if (!on || !has || text.size() >= size) return false;
    memcpy(value, text.c_str(), text.size() + 1);
    *sequence = seq;
    return true;
  }
  void set_range(uint64_t s, unsigned liters, unsigned range) {  // same level, another range
    char t[96];
    snprintf(t, sizeof t, "{\"fuel\":{\"range\":%u,\"reserve\":0,\"tanklevel\":%u}}", range, liters);
    has = true; seq = s; text = t;
  }
  void set_l(uint64_t s, double liters) {  // a level with decimals
    char t[96];
    snprintf(t, sizeof t, "{\"fuel\":{\"range\":%u,\"reserve\":0,\"tanklevel\":%.3f}}", unsigned(liters * 10), liters);
    has = true; seq = s; text = t;
  }
  void set(uint64_t s, unsigned liters) {
    char t[96];
    snprintf(t, sizeof t, "{\"fuel\":{\"range\":%u,\"reserve\":0,\"tanklevel\":%u}}", liters * 10, liters);
    has = true; seq = s; text = t;
  }
};

const char* out_dir = NULL;
int fit_failures = 0;  // labels cut short (dots) at some screen size: reported at the end
long fit_labels = 0, fit_renders = 0;  // what the check looked at

// Every label of a page fits its box at each screen size a head unit may have:
// the NBT Evo's 1280x480 and wider panels, and the 800x480 of smaller ones.
// LVGL cuts an overlong label by writing "..." over its end (dots mode), so a
// label ending in "..." was cut: the app's own texts never end that way.
static void count_cut_labels(lv_obj_t* node, const char* scene, size_t w, size_t h) {
  for (uint32_t i = 0; i < lv_obj_get_child_count(node); ++i) {
    lv_obj_t* const child = lv_obj_get_child(node, i);
    if (lv_obj_check_type(child, &lv_label_class)) {
      ++fit_labels;
      const char* const text = lv_label_get_text(child);
      const lv_font_t* const font = lv_obj_get_style_text_font(child, LV_PART_MAIN);
      const int32_t need = nbt::ui::draw::text_width(text, font), room = lv_obj_get_content_width(child);
      const size_t n = strlen(text);
      const bool dots = n >= 3 && !strcmp(text + n - 3, "...");
      lv_area_t a = {}; lv_obj_get_coords(child, &a);
      if (dots || need > room || a.x1 < 0 || a.y1 < 0 || a.x2 >= int32_t(w) || a.y2 >= int32_t(h)) {
        fprintf(stderr, "cut at %zux%zu in %s: \"%s\" needs %d px, has %d (x %d..%d, y %d..%d)\n",
                w, h, scene, text, int(need), int(room), int(a.x1), int(a.x2), int(a.y1), int(a.y2));
        ++fit_failures;
      }
    }
    count_cut_labels(child, scene, w, h);
  }
}
static void check_fit(Page& page, const char* scene) {
  static const size_t sizes[][2] = {{800, 480}, {1024, 480}, {1280, 480}, {1440, 540}, {1920, 720}};
  for (const auto& size : sizes) {
    PageRenderer renderer;
    std::vector<unsigned char> pixels(size[0] * size[1] * 4);
    Frame frame = {pixels.data(), size[0], size[1], size[0] * 4};
    renderer.animate(page, 0);
    assert(renderer.render(page, frame));
    ++fit_renders;
    count_cut_labels(renderer.surface().screen(), scene, size[0], size[1]);
    if (out_dir && size[0] != 1280) {  // the other sizes beside the 1280x480 captures
      char path[512];
      snprintf(path, sizeof path, "%s/%s-%zux%zu.ppm", out_dir, scene, size[0], size[1]);
      FILE* f = fopen(path, "wb"); assert(f);
      fprintf(f, "P6\n%zu %zu\n255\n", size[0], size[1]);
      for (size_t y = 0; y < size[1]; ++y) for (size_t x = 0; x < size[0]; ++x) {
        const unsigned char* q = frame.pixels + y * frame.stride + x * 4;
        const unsigned char rgb[3] = {q[2], q[1], q[0]};
        assert(fwrite(rgb, 1, 3, f) == 3);
      }
      assert(fclose(f) == 0);
    }
  }
}

static bool last_plan(const methanol::Dashboard& x) {
  return x.info && !strncmp(x.info, "Last plan", 9) && !x.reason && !same(x.flex, "--");
}

// The engine's MHD ethanol reading, set by hand; counts how often it is asked.
struct FakeEngine : methanol::EthanolFeed {
  methanol::engine::Reading r;
  int asks = 0;
  // Most tests start in a car whose blend the app has already accepted: the
  // first page or dashboard drawn after the first reading is preceded by 31 s
  // of it (Dial::warm). A test of the start itself clears this.
  bool warm = true;
  methanol::engine::Reading latest() override { ++asks; return r; }
  void set(unsigned percent) {
    r.status = methanol::engine::Status::Ok; r.percent = percent; r.at = now; ++r.sequence;
  }
  void fail(methanol::engine::Status status) { r.status = status; r.at = now; ++r.sequence; ++r.failures; }
  // A busy answer, counted as the engine thread counts it.
  void busy() {
    r.status = methanol::engine::Status::Busy; r.at = now; ++r.sequence;
    if (methanol::engine::breaks_run(r.status)) ++r.failures;
  }
};

struct MemoryStore : methanol::SettingsStore {
  std::vector<unsigned char> bytes;
  int saves = 0;
  Saved next = Saved::Ok;
  bool unreadable = false;  // the file is there but can't be read this time
  Loaded load(methanol::Workspace& fresh) override {
    if (unreadable) return Loaded::Unreadable;
    if (bytes.empty()) return Loaded::None;
    return fresh.decode(bytes.data(), unsigned(bytes.size())) ? Loaded::Ok : Loaded::Damaged;
  }
  Saved save(const methanol::Workspace& current) override {
    ++saves;
    if (next == Saved::Failed) return next;
    bytes.resize(methanol::Workspace::PreferenceBytes);
    assert(current.encode(bytes.data(), unsigned(bytes.size())));
    return next;
  }
};

// A drawn dashboard frame is presented (code before 0.4.0-beta.6 has no such call).
template <class T> auto present(T& ui, int) -> decltype(ui.frame_presented(), void()) { ui.frame_presented(); }
template <class T> void present(T&, long) {}
template <class T> auto present_page(T& ui, int) -> decltype(ui.settings_presented(), void()) { ui.settings_presented(); }
template <class T> void present_page(T&, long) {}

// The phone's row starting with `start`, or NULL.
static const char* phone_row(const methanol::PhonePage& page, const char* start) {
  for (unsigned i = 0; i < page.count; ++i)
    if (!strncmp(page.rows[i].text, start, strlen(start))) return page.rows[i].text;
  return NULL;
}
// The phone page never says more than the dashboard: it has a recipe only
// while the dashboard does, with the same amounts and readings. Checked at
// every dashboard frame of every test here.
static void phone_matches(FuelMenu& ui, const methanol::Dashboard& d) {
  const uint64_t key = ui.key_now();
  const double target = ui.model().prefs().target;
  methanol::PhonePage page;
  ui.phone_page(page);
  assert(ui.key_now() == key && ui.model().prefs().target == target);  // it only reads
  assert(page.count < methanol::PhonePage::Max);
  for (unsigned i = 0; i < page.count; ++i) assert(page.rows[i].text[0] && strlen(page.rows[i].text) < methanol::PhonePage::TextBytes - 1);
  const char* const e = phone_row(page, "Ethanol in tank: ");
  assert(e && !strncmp(e + 17, d.ethanol, strlen(d.ethanol)));
  const char* const flex = phone_row(page, "Flex fuel (");
  const char* const gas = phone_row(page, "Gasoline (");
  if (same(d.flex, "--")) assert(!flex && !gas);
  else if (flex) assert(gas && strstr(flex, d.flex) && strstr(gas, d.gas));
  else assert(phone_row(page, "Already within tolerance"));
  // Other blends only from readings a plan may use now: not while one is
  // held, and not during a wait.
  if (d.fuel_active || (d.info && !strncmp(d.info, "Last plan", 9))) assert(!phone_row(page, "Other blends"));
}

struct Dial {
  FakeEngine* engine_feed;
  FakeFeed feed;
  FuelMenu ui;
  Page page;
  PageRenderer renderer;
  std::vector<unsigned char> pixels;
  Frame frame;
  explicit Dial(FakeEngine* engine = NULL)
      : engine_feed(engine), ui(clock_ms, &feed, engine), pixels(1280 * 480 * 4), frame{pixels.data(), 1280, 480, 1280 * 4} {}
  void warm() {
    if (!engine_feed || !engine_feed->warm || engine_feed->r.status != methanol::engine::Status::Ok) return;
    engine_feed->warm = false;
    for (int i = 0; i < 31; ++i) {
      now += 1000; engine_feed->set(engine_feed->r.percent);
      methanol::Dashboard d("--", "--", "--", "--", "--", "--", "--", 0, -1, true);
      ui.update_dashboard(d);
    }
  }
  void draw() {
    warm();
    page = Page(); ui.render(page);
    renderer.invalidate(); assert(renderer.render(page, frame));
  }
  void open(FuelMenu::Screen s) { ui.open(s); draw(); present_page(ui, 0); }
  void key(NavKey k, uint64_t gap = 200) {
    now += gap;
    const NavEvent ev = {k, 0, 0};
    if (!ui.edit(ev) && !ui.navigate(k) && !(k == kNavBack && ui.up())) {
      const Action a = handle(page, ev, renderer); ui.focus(page.focus);
      if (a.kind == Action::kChoose) ui.select(a.index);
    }
    draw(); present_page(ui, 0);  // each key's page reaches the screen
  }
  size_t row(const char* label) const {
    for (size_t i = 0; i < page.item_count(); ++i) {
      Item item = {}; page.items->get(i, item);
      if (same(item.text, label)) return i;
    }
    return page.item_count();
  }
  bool has(const char* label) const { return row(label) < page.item_count(); }
  // The label of the row the knob is on.
  const char* focused() const {
    if (page.focus >= page.item_count()) return "";
    Item item = {}; page.items->get(page.focus, item); return item.text ? item.text : "";
  }
  const char* value(const char* label) const {
    const size_t i = row(label);
    if (i >= page.item_count()) fprintf(stderr, "no row \"%s\" on this page\n", label);
    assert(i < page.item_count());
    Item item = {}; page.items->get(i, item); return item.value ? item.value : "";
  }
  void press(const char* label) {
    draw(); present_page(ui, 0);  // this page is the one on screen when the driver looks for the row
    const size_t i = row(label);
    if (i >= page.item_count()) fprintf(stderr, "no row \"%s\" on this page\n", label);
    assert(i < page.item_count());
    for (size_t n = 0; n < page.item_count() && page.focus != i; ++n) key(kNavNext);
    assert(page.focus == i); key(kNavSelect);
  }
  void turn(int clicks) { for (int i = 0; i < (clicks < 0 ? -clicks : clicks); ++i) key(clicks < 0 ? kNavPrev : kNavNext); }
  methanol::Dashboard dashboard() {
    warm();
    methanol::Dashboard d("--", "--", "--", "--", "--", "--", "--", 0, -1, true);
    ui.update_dashboard(d); present(ui, 0); phone_matches(ui, d); return d;
  }
  // main.cpp builds the dashboard after each event but paints once per batch.
  methanol::Dashboard built_not_shown() {
    methanol::Dashboard d("--", "--", "--", "--", "--", "--", "--", 0, -1, true);
    ui.update_dashboard(d); return d;
  }
  void capture(const char* name) {
    check_fit(page, name);
    if (!out_dir) return;
    renderer.invalidate(); renderer.animate(page, 0); assert(renderer.render(page, frame));
    save(name);
  }
  void capture_dashboard(const char* name) {
    {
      methanol::Dashboard d = built_not_shown();  // not marked as painted: the test's own steps decide that
      Custom custom = {methanol::draw_dashboard, NULL, &d, 1};
      Page dash; dash.custom = &custom; dash.backdrop = kBackdropDim;
      check_fit(dash, name);
    }
    if (!out_dir) return;
    methanol::Dashboard d = dashboard();
    Custom custom = {methanol::draw_dashboard, NULL, &d, 1};
    Page dash; dash.custom = &custom; dash.backdrop = kBackdropDim;
    renderer.invalidate(); assert(renderer.render(dash, frame));
    save(name);
  }
  void save(const char* name) {
    const std::string path = std::string(out_dir) + "/" + name + ".ppm";
    FILE* f = fopen(path.c_str(), "wb"); assert(f);
    fprintf(f, "P6\n1280 480\n255\n");
    for (size_t y = 0; y < 480; ++y) for (size_t x = 0; x < 1280; ++x) {
      const unsigned char* p = frame.pixels + y * frame.stride + x * 4;
      const unsigned char rgb[3] = {p[2], p[1], p[0]};
      assert(fwrite(rgb, 1, 3, f) == 3);
    }
    assert(fclose(f) == 0);
  }
};

// A store as most tests use it: Tank size, Max blend and the pump blends
// already confirmed (a first run or an unusable save asks for them; see
// review_g2_f9_* and fresh_install_confirms_both_pumps).
static void attach(Dial& d, MemoryStore* store) {
  d.ui.use_store(store);
  d.ui.confirm_pumps();
  if (d.ui.setup_pending()) { const int before = store->saves; d.ui.confirm_setup(); store->saves = before; }  // tests count their own saves
}

// Let the car's fuel level hold for the 20 s a fill needs before it counts,
// keeping the engine's reading fresh (same value).
static void settle(Dial& d, FakeEngine* e = NULL) {
  for (int i = 0; i < 8; ++i) {
    now += 3000;
    if (e && e->r.status == methanol::engine::Status::Ok) e->set(e->r.percent);
    d.dashboard();
  }
}

// The engine reads `e` once a second for `ms` (a drive, or a steady new
// blend after a fill: it counts once it has held 30 s near the plan's).
static void drive(Dial& d, FakeEngine& engine, unsigned e, uint64_t ms) {
  for (uint64_t t = 0; t < ms; t += 1000) { now += 1000; engine.set(e); d.dashboard(); }
}

void defaults_and_pages() {
  Dial d;
  d.open(FuelMenu::Tank);
  assert(same(d.value("Fuel level"), "Auto (from car)"));
  assert(same(d.value("Fuel in tank"), "Waiting for car"));
  assert(same(d.value("Tank size"), "15.85 gal"));
  assert(same(d.value("Units"), "US gallons"));
  assert(same(d.value("Ethanol in tank"), "Not entered"));
  assert(d.ui.level() == FuelMenu::Level::Waiting);
  d.open(FuelMenu::Pumps);
  assert(same(d.value("Gasoline pump"), "E10") && same(d.value("Flex fuel pump"), "E75"));
  d.open(FuelMenu::Plan);
  assert(same(d.value("Target blend"), "E40") && same(d.value("Fill"), "Full tank"));
  assert(!d.has("Fill amount") && !d.has("Done fueling: update tank") && !d.has("Use closest reachable blend"));
  // Five pages, round and round; BACK goes from a page to the list.
  d.ui.open(); d.draw();
  for (FuelMenu::Screen s : {FuelMenu::Tank, FuelMenu::Pumps, FuelMenu::Display, FuelMenu::History, FuelMenu::Plan}) {
    d.key(kNavNext); assert(d.ui.screen() == s);
  }
  d.key(kNavPrev); d.key(kNavPrev); assert(d.ui.screen() == FuelMenu::Display);
  d.key(kNavSelect); assert(d.page.focus == 0);  // BMW Orange is selected
  d.key(kNavBack); d.key(kNavPrev); assert(d.ui.screen() == FuelMenu::Pumps);
  assert(!d.ui.up());  // already at the list: BACK then belongs to main.cpp
}

void car_fuel_level_stays_current() {
  Dial d;
  d.feed.set(1, 30);
  d.open(FuelMenu::Tank);
  assert(d.ui.level() == FuelMenu::Level::Ready);
  assert(same(d.value("Fuel in tank"), "7.93 gal"));
  // The car sends nothing more while the level is unchanged: the value must not lapse.
  for (int i = 0; i < 12; ++i) { now += 5000; d.draw(); }
  now += 60000; d.draw();
  assert(same(d.value("Fuel in tank"), "7.93 gal") && d.ui.level() == FuelMenu::Level::Ready);
  assert(same(d.dashboard().remaining, "7.93 gal  (50%)"));
  // A new value from the car.
  d.feed.set(2, 20); now += 100; d.draw();
  assert(same(d.value("Fuel in tank"), "5.28 gal"));
  // Manager subscribed again: its sequence starts over. A lower sequence
  // could also be an old message, so it counts once it has stood 10 s.
  d.feed.set(1, 25); now += 100; d.draw();
  assert(same(d.value("Fuel in tank"), "5.28 gal"));
  for (int i = 0; i < 11; ++i) { now += 1000; d.draw(); }
  // B15-01: one message, however long it stands, is under review...
  assert(same(d.value("Fuel in tank"), "5.28 gal"));
  // ...until the new stream runs on.
  for (uint64_t s = 2; s <= 4; ++s) { now += 5000; d.feed.set(s, 25); d.draw(); }
  assert(same(d.value("Fuel in tank"), "6.60 gal"));
  // The same text, the same sequence, read again and again: still one value.
  for (int i = 0; i < 40; ++i) { now += 25; d.draw(); }
  assert(same(d.value("Fuel in tank"), "6.60 gal"));
  // Pressing the read-only row explains how to type a level.
  d.press("Fuel in tank");
  assert(same(d.value("Fuel in tank"), "6.60 gal"));
  d.capture("tank-auto");
  // An unusable value replaces the reading at once.
  d.feed.seq = 5; d.feed.text = "{\"fuel\":{}}"; now += 100; d.draw();
  assert(d.ui.level() == FuelMenu::Level::Unreadable && same(d.value("Fuel in tank"), "Unreadable"));
  assert(same(d.dashboard().remaining, "--"));
  // More fuel than the tank holds: say so instead of planning with it.
  d.feed.set(6, 70); now += 100; d.draw();
  assert(d.ui.level() == FuelMenu::Level::TooHigh && same(d.value("Fuel in tank"), "Above tank size"));
  d.press("Tank size"); d.turn(4); d.key(kNavSelect);  // 15.90 -> 16.30 gal = 61.7 L
  d.feed.set(7, 61); now += 100; d.draw();
  assert(d.ui.level() == FuelMenu::Level::Ready && same(d.value("Fuel in tank"), "16.11 gal"));
  {
    Dial off; off.feed.on = false; off.feed.set(1, 30);
    off.open(FuelMenu::Tank);
    assert(off.ui.level() == FuelMenu::Level::NoAccess && same(off.value("Fuel in tank"), "No car data"));
    off.press("Fuel level");
    assert(same(off.value("Fuel level"), "Manual") && same(off.value("Fuel in tank"), "Not entered"));
  }
}

void plan_with_car_level() {
  Dial d;
  d.feed.set(7, 30);
  d.open(FuelMenu::Plan);
  d.capture("plan-waiting");
  d.open(FuelMenu::Tank);
  d.press("Ethanol in tank");
  assert(same(d.value("Ethanol in tank"), "E10"));  // starts at the gasoline pump's value
  d.turn(10); d.key(kNavSelect);
  assert(same(d.value("Ethanol in tank"), "E20"));
  methanol::Dashboard dash = d.dashboard();
  assert(same(dash.ethanol, "E20") && same(dash.total, "7.93 gal") && same(dash.footer, "Fuel level from car"));
  assert(same(dash.flex_label, "FLEX FUEL   E75") && same(dash.gas_label, "GASOLINE   E10"));
  d.capture_dashboard("dashboard-ready");
  d.open(FuelMenu::Plan);
  assert(d.has("Done fueling: update tank"));
  d.capture("plan-ready");
  // Unreachable target: offer the closest blend.
  d.press("Target blend"); d.turn(50); d.key(kNavSelect);
  assert(same(d.value("Target blend"), "E90"));
  assert(d.has("Use closest reachable blend") && !d.has("Done fueling: update tank"));
  d.press("Use closest reachable blend");
  assert(!d.has("Use closest reachable blend") && d.has("Done fueling: update tank"));
  // Back to E40 from the dashboard's presets.
  for (int i = 0; i < 1; ++i) assert(d.ui.dashboard_event(kNavNext));
  assert((d.dashboard(), d.ui.dashboard_event(kNavSelect)));
  assert(same(d.dashboard().target, "E40"));
  d.open(FuelMenu::Plan);
  d.press("Done fueling: update tank");
  // With the car's level, the blend is recorded once that level confirms the fill.
  // Until then the last plan stays on screen.
  assert(same(d.dashboard().ethanol, "E20") && !d.dashboard().reason && last_plan(d.dashboard()));
  d.feed.set(8, 60); now += 1000; d.draw();  // 30 L in, as planned
  assert(last_plan(d.dashboard()));  // counted once the level has held 20 s
  settle(d); d.draw();
  // The gauge saw the total; the driver confirms the two pumps' amounts.
  assert(same(d.dashboard().ethanol, "--") && same(d.dashboard().reason, "Pumped as shown?"));
  d.open(FuelMenu::Plan); d.press("Yes, pumped as shown");
  assert(same(d.dashboard().ethanol, "E40") && same(d.dashboard().reason, "Tank is full"));
  // Fill type: Full -> Partial -> Minimum -> Full.
  d.press("Fill"); assert(same(d.value("Fill"), "Partial fill") && same(d.value("Fill amount"), "5.00 gal"));
  d.press("Fill amount"); d.turn(-10); d.key(kNavSelect);
  assert(same(d.value("Fill amount"), "4.00 gal"));
  d.press("Fill"); assert(same(d.value("Fill"), "Minimum for target") && !d.has("Fill amount"));
  d.press("Fill"); assert(same(d.value("Fill"), "Full tank"));
  // BACK while editing cancels; the value stays.
  d.press("Tolerance"); d.turn(3); assert(same(d.value("Tolerance"), "+/- 3 pts"));
  d.key(kNavBack); assert(same(d.value("Tolerance"), "+/- 0 pts"));
  // The dashboard's Custom button opens Target blend without editing it:
  // turning moves to the next setting, and only a press starts the edit.
  Dial c;
  assert(c.ui.dashboard_event(kNavPrev) && c.ui.preset_focus() == 5);
  assert(!(c.dashboard(), c.ui.dashboard_event(kNavSelect)));
  c.draw();
  assert(c.ui.screen() == FuelMenu::Plan && !c.ui.editing() && same(c.focused(), "Target blend"));
  c.key(kNavNext);
  assert(!c.ui.editing() && same(c.value("Target blend"), "E40") && same(c.focused(), "Fill"));
  c.key(kNavPrev); c.key(kNavSelect);   // back to Target blend, press to edit
  assert(c.ui.editing());
  c.key(kNavNext); c.key(kNavSelect);
  assert(same(c.value("Target blend"), "E41"));
}

void manual_level_and_units() {
  Dial d;
  d.feed.set(1, 30);
  d.open(FuelMenu::Tank);
  d.press("Fuel level");
  assert(same(d.value("Fuel level"), "Manual") && same(d.value("Fuel in tank"), "Not entered"));
  assert(d.ui.level() == FuelMenu::Level::Manual);
  d.press("Fuel in tank");
  assert(same(d.value("Fuel in tank"), "7.93 gal"));  // starts at exactly half a tank
  d.turn(-9); d.key(kNavSelect);  // the first click lands on 7.90, then 0.1 gal each
  assert(same(d.value("Fuel in tank"), "7.10 gal"));
  d.capture("tank-manual");
  d.press("Units");
  assert(same(d.value("Units"), "Liters") && same(d.value("Tank size"), "60.00 L"));
  d.press("Fuel in tank"); d.turn(2); d.key(kNavSelect);
  assert(same(d.value("Fuel in tank"), "27.50 L"));
  // Fast turning speeds up after four quick clicks.
  d.press("Tank size");
  for (int i = 0; i < 8; ++i) d.key(kNavNext, 50);
  d.key(kNavSelect);
  assert(same(d.value("Tank size"), "72.00 L"));  // 4 x 0.5 + 4 x 2.5 = 12 L
  // Back to the car's level.
  d.press("Fuel level");
  assert(same(d.value("Fuel level"), "Auto (from car)") && same(d.value("Fuel in tank"), "30.00 L"));
}

void pumps_and_colors() {
  Dial d;
  d.open(FuelMenu::Pumps);
  d.press("Flex fuel pump"); d.turn(10); d.key(kNavSelect);
  assert(same(d.value("Flex fuel pump"), "E85"));
  d.press("Gasoline pump"); d.turn(-10); d.key(kNavSelect);
  assert(same(d.value("Gasoline pump"), "E0"));
  d.capture("pump-fuel");
  d.open(FuelMenu::Display);
  d.press("Electric Blue");
  assert(d.ui.model().accent_rgb() == 0x00a3ff && same(d.value("Electric Blue"), "Selected"));
  d.press("Restore BMW Orange");
  assert(d.ui.model().accent_rgb() == 0xff5500 && same(d.value("BMW Orange"), "Selected"));
}
}  // namespace

void live_redraw_key() {
  Dial d;
  const uint64_t waiting = d.ui.live_key();
  assert(d.ui.live_key() == waiting);
  d.feed.set(1, 30); now += 100;
  const uint64_t first = d.ui.live_key();
  assert(first != waiting);
  for (int i = 0; i < 20; ++i) { now += 1000; assert(d.ui.live_key() == first); }  // level unchanged: no redraws
  d.feed.set(2, 35); now += 1000;  // fueling
  assert(d.ui.live_key() != first);
}

void settings_are_kept() {
  MemoryStore store;
  std::string entered;
  {
    Dial d; d.feed.set(1, 30);
    attach(d, &store);
    assert(!d.ui.restored() && store.saves == 0);
    d.open(FuelMenu::Plan);
    d.press("Target blend"); d.turn(5);
    assert(store.saves == 0);  // turning is not saving
    d.key(kNavSelect);
    assert(store.saves == 1 && same(d.value("Target blend"), "E45"));
    d.press("Tolerance"); d.turn(2); d.key(kNavBack);
    assert(store.saves == 1);  // cancelled
    d.press("Fill");
    assert(store.saves == 2);
    d.open(FuelMenu::Tank);
    d.press("Ethanol in tank"); d.turn(12); d.key(kNavSelect);
    assert(store.saves == 3 && same(d.value("Ethanol in tank"), "E22"));
    d.press("Units");
    d.press("Fuel level");
    assert(store.saves == 5);
    d.press("Fuel in tank"); d.turn(3); d.key(kNavSelect);
    assert(store.saves == 6);  // Fuel in tank is kept too
    entered = d.value("Fuel in tank");
    d.open(FuelMenu::Display);
    d.press("Neon Green");
    assert(store.saves == 7);
    d.press("Neon Green");
    assert(store.saves == 7);  // nothing changed
    assert(d.ui.apply_accent(0xa033ff) && store.saves == 8);  // Manager's setting
    d.draw();
    assert(d.page.item_count() && store.saves == 8);
  }
  {
    Dial d; d.feed.set(1, 30);
    d.ui.apply_accent(0xa033ff);  // Manager's setting, as main.cpp applies it first
    attach(d, &store);
    assert(d.ui.restored() && store.saves == 8);
    d.open(FuelMenu::Plan);
    assert(same(d.value("Target blend"), "E45") && same(d.value("Fill"), "Partial fill"));
    assert(same(d.value("Fill amount"), "18.93 L"));
    d.open(FuelMenu::Tank);
    assert(same(d.value("Ethanol in tank"), "E22") && same(d.value("Units"), "Liters"));
    assert(same(d.value("Fuel level"), "Manual") && entered == d.value("Fuel in tank"));
    assert(d.ui.model().accent_rgb() == 0xa033ff);
    // A failed write is reported and tried again with the next change.
    store.next = MemoryStore::Saved::Failed;
    d.press("Units");
    d.open(FuelMenu::Display);
    assert(d.page.item_count() && store.saves == 9);
    d.capture("display-save-failed");
    store.next = MemoryStore::Saved::Ok;
    d.press("Electric Blue");
    assert(store.saves == 10);
    d.capture("display");
    Dial again; again.ui.apply_accent(0xa033ff); attach(again, &store);
    again.open(FuelMenu::Tank);
    assert(same(again.value("Units"), "US gallons") && again.ui.model().accent_rgb() == 0x00a3ff);
    // NBT Manager's accent changed while the app was closed: it wins.
    Dial changed; changed.ui.apply_accent(0xff1435); attach(changed, &store);
    assert(changed.ui.restored() && changed.ui.model().accent_rgb() == 0xff1435);
    assert(store.saves == 11);  // the new Manager setting is recorded once
    changed.open(FuelMenu::Pumps);
    assert(store.saves == 11);
    // Manager's setting changed back: the record now matches it, so it wins again.
    Dial back; back.ui.apply_accent(0xa033ff); attach(back, &store);
    assert(back.ui.model().accent_rgb() == 0xa033ff && store.saves == 12);
    Dial same_again; same_again.ui.apply_accent(0xa033ff); attach(same_again, &store);
    assert(same_again.ui.model().accent_rgb() == 0xa033ff && store.saves == 12);  // nothing to write
  }
  {
    // A record from before car data (no level choice) still restores.
    MemoryStore old;
    methanol::Workspace w;
    me_prefs p = w.prefs(); p.capacity = 50; p.level_manual = 1; p.ethanol_manual = 0; w.state.prefs = p;
    old.bytes.resize(ME_PREF_BYTES);
    assert(me_encode_prefs(&w.prefs(), old.bytes.data()));
    Dial d; attach(d, &old);
    d.open(FuelMenu::Tank);
    assert(d.ui.restored() && same(d.value("Tank size"), "13.21 gal") && same(d.value("Fuel level"), "Manual"));
    assert(same(d.value("Ethanol in tank"), "Not entered"));
  }
  {
    // No store (as in a health check): nothing is written.
    Dial d; d.open(FuelMenu::Display);
    d.press("Race Red");
    assert(d.ui.model().accent_rgb() == 0xff1435);
  }
}

// FNV-1a, as Workspace's record checksum.
uint32_t record_sum(const unsigned char* data, size_t size) {
  uint32_t hash = 2166136261u;
  for (size_t i = 0; i < size; ++i) { hash ^= data[i]; hash *= 16777619u; }
  return hash;
}

void engine_answers() {
  using namespace methanol::engine;
  unsigned char a[38] = {0x6C, 0x88};
  a[17] = 10;
  unsigned pct = 0;
  assert(parse(a, 38, &pct) == Status::Ok && pct == 10);
  a[17] = 100; assert(parse(a, 38, &pct) == Status::Ok && pct == 100);
  a[17] = 101; assert(parse(a, 38, &pct) == Status::Unreadable);
  a[17] = 10;
  assert(parse(a, 37, &pct) == Status::Unreadable && parse(a, 39, &pct) == Status::Unreadable);
  a[1] = 0x89; assert(parse(a, 38, &pct) == Status::Unreadable);
  const unsigned char refused[] = {0x7F, 0x2C, 0x31};
  assert(parse(refused, 3, &pct) == Status::NoMhd);
  // 4: busy or still pending is not "no MHD"; a cut-off refusal is unreadable.
  const unsigned char busy[] = {0x7F, 0x2C, 0x21}, pending[] = {0x7F, 0x2C, 0x78};
  assert(parse(busy, 3, &pct) == Status::Busy && parse(pending, 3, &pct) == Status::Busy);
  assert(parse(refused, 2, &pct) == Status::Unreadable);
  assert(kRequest[0] == 0x2C && kRequest[1] == 0x88 && kRequest[2] == 0x01 && kEngine == 0x12);
}

// Answers for each request, as an engine computer gives them.
struct FakeEcu {
  typedef std::vector<unsigned char> Bytes;
  std::map<Bytes, Bytes> answers;                              // none: no answer
  std::map<Bytes, methanol::engine::Status> failures;
  std::vector<Bytes> asked;
  methanol::engine::Status operator()(const uint8_t* q, size_t n, uint8_t* a, size_t cap, size_t* size) {
    const Bytes request(q, q + n);
    asked.push_back(request);
    if (failures.count(request)) return failures[request];
    if (!answers.count(request)) return methanol::engine::Status::NoAnswer;
    const Bytes& r = answers[request];
    assert(r.size() <= cap);
    std::copy(r.begin(), r.end(), a); *size = r.size();
    return methanol::engine::Status::Ok;
  }
};

// Without MHD, the engine's own ethanol value: BMW's, then OBD's if listed.
void engine_without_mhd() {
  using namespace methanol::engine;
  typedef FakeEcu::Bytes B;
  const B mhd = {0x2C, 0x88, 0x01}, bmw = {0x22, 0x55, 0x0D}, list = {0x01, 0x40}, obd = {0x01, 0x52};
  B good(38, 0); good[0] = 0x6C; good[1] = 0x88; good[17] = 40;
  const B listed = {0x41, 0x40, 0, 0, 0x40, 0}, unlisted = {0x41, 0x40, 0xFE, 0xD0, 0x84, 0x11};
  unsigned pct = 0;
  {  // MHD answers: nothing else is ever asked, not even after a later refusal.
    Reader r; FakeEcu ecu; ecu.answers = {{mhd, good}, {bmw, {0x62, 0x55, 0x0D, 26}}};
    assert(r.read(ecu, 1000, &pct) == Status::Ok && pct == 40 && r.source() == Source::Mhd);
    ecu.answers[mhd] = {0x7F, 0x2C, 0x31};
    assert(r.read(ecu, 3000, &pct) == Status::NoMhd && ecu.asked == std::vector<B>({mhd, mhd}));
  }
  {  // BMW's value: 26/255 is E10. Then only that one is asked.
    Reader r; FakeEcu ecu; ecu.answers = {{mhd, {0x7F, 0x2C, 0x12}}, {bmw, {0x62, 0x55, 0x0D, 26}}};
    assert(r.read(ecu, 1000, &pct) == Status::Ok && pct == 10 && r.source() == Source::Bmw);
    assert(r.read(ecu, 3000, &pct) == Status::Ok && ecu.asked == std::vector<B>({mhd, bmw, bmw}));
    ecu.answers[bmw] = {0x7F, 0x22, 0x21};
    assert(r.read(ecu, 5000, &pct) == Status::Busy && r.source() == Source::Bmw);
    ecu.answers.erase(bmw);
    assert(r.read(ecu, 7000, &pct) == Status::NoAnswer && r.source() == Source::Bmw);
    ecu.answers[bmw] = {0x7F, 0x22, 0x31};  // no longer given: MHD first again
    assert(r.read(ecu, 9000, &pct) == Status::NoMhd && r.source() == Source::Mhd);
    ecu.asked.clear(); r.read(ecu, 11000, &pct);
    assert(ecu.asked[0] == mhd);
  }
  {  // OBD's, only when the engine lists it.
    Reader r; FakeEcu ecu;
    ecu.answers = {{mhd, {0x7F, 0x2C, 0x12}}, {bmw, {0x7F, 0x22, 0x31}}, {list, listed}, {obd, {0x41, 0x52, 0x6B}}};
    assert(r.read(ecu, 1000, &pct) == Status::Ok && pct == 42 && r.source() == Source::Obd);
    // This project's 340i: refuses BMW's, doesn't list OBD's. Looked for once a minute.
    Reader n; FakeEcu none; none.answers = {{mhd, {0x7F, 0x2C, 0x12}}, {bmw, {0x7F, 0x22, 0x31}}, {list, unlisted}};
    assert(n.read(none, 1000, &pct) == Status::NoMhd && none.asked == std::vector<B>({mhd, bmw, list}));
    assert(n.read(none, 60999, &pct) == Status::NoMhd && none.asked.size() == 4);
    assert(n.read(none, 61000, &pct) == Status::NoMhd && none.asked.size() == 7);
  }
  for (unsigned char raw : {0, 255}) {  // what an engine without a sensor may say: no reading
    Reader r; FakeEcu ecu;
    ecu.answers = {{mhd, {0x7F, 0x2C, 0x12}}, {bmw, {0x62, 0x55, 0x0D, raw}}, {list, listed}, {obd, {0x41, 0x52, raw}}};
    assert(r.read(ecu, 1000, &pct) == Status::NoMhd && r.source() == Source::Mhd);
  }
  {  // Malformed answers are no reading.
    Reader r; FakeEcu ecu;
    ecu.answers = {{mhd, {0x7F, 0x2C, 0x12}}, {bmw, {0x62, 0x55, 0x0E, 26}}, {list, {0x41, 0x40, 0, 0, 0x40}}};
    assert(r.read(ecu, 1000, &pct) == Status::NoMhd && ecu.asked.size() == 3);
    ecu.answers[bmw] = {0x62, 0x55, 0x0D, 26, 0}; ecu.answers[list] = listed; ecu.answers[obd] = {0x41, 0x52};
    assert(r.read(ecu, 61000, &pct) == Status::NoMhd);
  }
  {  // No answer, busy, or a refusal that can pass doesn't mean "no MHD".
    Reader r; FakeEcu ecu; ecu.answers[bmw] = {0x62, 0x55, 0x0D, 26};
    assert(r.read(ecu, 1000, &pct) == Status::NoAnswer);
    ecu.answers[mhd] = {0x7F, 0x2C, 0x21}; assert(r.read(ecu, 3000, &pct) == Status::Busy);
    ecu.answers[mhd] = {0x7F, 0x2C, 0x22}; assert(r.read(ecu, 5000, &pct) == Status::NoMhd);
    ecu.failures[mhd] = Status::NotAllowed; assert(r.read(ecu, 7000, &pct) == Status::NotAllowed);
    assert(ecu.asked == std::vector<B>({mhd, mhd, mhd, mhd}));
  }
  {  // The fallback itself went unanswered: looked for again after 10 s.
    Reader r; FakeEcu ecu; ecu.answers[mhd] = {0x7F, 0x2C, 0x12};
    assert(r.read(ecu, 1000, &pct) == Status::NoMhd && ecu.asked.size() == 3);
    ecu.answers[bmw] = {0x62, 0x55, 0x0D, 26};
    assert(r.read(ecu, 10999, &pct) == Status::NoMhd && r.read(ecu, 11000, &pct) == Status::Ok);
  }
}

// A value that isn't MHD's says so, on the Tank page and the dashboard.
void engine_own_value_is_named() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 30); engine.r.source = methanol::engine::Source::Bmw; engine.set(10); now += 1000;
  assert(same(d.dashboard().ethanol, "E10") && same(d.dashboard().footer, "Not MHD's ethanol: set Manual (Tank page)."));
  d.capture_dashboard("dashboard-engine-own");
  methanol::PhonePage page; d.ui.phone_page(page);
  assert(same(phone_row(page, "Ethanol"), "Ethanol in tank: E10, the engine's own value, not MHD's: not used"));
  d.open(FuelMenu::Tank); d.capture("tank-engine-own");
  assert(d.ui.ethanol() == FuelMenu::Ethanol::Ready && same(d.value("Ethanol in tank"), "E10"));
  // MHD answers after all: its value counts from here, once it has held.
  engine.r.source = methanol::engine::Source::Mhd; now += 1000; engine.set(10);
  assert(same(d.dashboard().footer, "Waiting for a steady E% from the engine"));
  drive(d, engine, 10, 31000);
  assert(same(d.dashboard().footer, "Ethanol from engine, fuel level from car"));
}

static void partial(Dial& d, double target, double liters);
static void press_fuel(Dial& d);
static bool plans(Dial& d);

// An engine without a working ethanol sensor can report a fixed, wrong number,
// so its own value never makes a recipe, however steady: not on the dashboard,
// the Plan page or the phone. Manual, entered by the driver, does; so does
// MHD's value, the control.
void engine_own_value_makes_no_recipe() {
  using methanol::engine::Source;
  const Source all[] = {Source::Bmw, Source::Obd, Source::Mhd};
  for (Source source : all) {
    FakeEngine engine; Dial d(&engine);
    engine.r.source = source; d.feed.set(1, 20); engine.set(10); now += 1000; d.dashboard();
    partial(d, 30, 20);
    drive(d, engine, 10, 600000);
    const bool mhd = source == Source::Mhd;
    assert(plans(d) == mhd);
    methanol::PhonePage page; d.ui.phone_page(page);
    assert(!mhd == (phone_row(page, "Flex fuel") == NULL));
    d.open(FuelMenu::Plan); assert(d.has("Done fueling: update tank") == mhd);
    press_fuel(d); assert(d.ui.plan_held() == mhd);
    if (mhd) continue;
    assert(same(d.dashboard().reason, "Enter ethanol") && same(d.dashboard().reason_detail, "Set Manual on Tank page"));
    d.open(FuelMenu::Tank); d.press("Ethanol source");
    assert(!plans(d));                                                   // Manual, nothing entered: its value isn't taken over
    d.open(FuelMenu::Tank); d.press("Ethanol in tank"); d.turn(5); d.key(kNavSelect);
    assert(same(d.dashboard().ethanol, "E15") && plans(d));
    d.open(FuelMenu::Tank); d.press("Ethanol source"); assert(!plans(d));  // back to Auto: not used again
  }
}

// A plan made with MHD's value and held stays usable if the engine then
// answers only with its own; the next recipe doesn't use that value.
void engine_own_value_after_a_held_plan() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(10); now += 1000; d.dashboard();
  partial(d, 30, 20); press_fuel(d); assert(d.ui.plan_held());
  engine.r.source = methanol::engine::Source::Bmw;
  drive(d, engine, 10, 5000);
  assert(d.ui.plan_held() && !same(d.dashboard().flex, "--"));
  press_fuel(d); assert(!d.ui.plan_held());
  now += 1000; d.feed.set(2, 40); settle(d, &engine);
  drive(d, engine, 30, 900000);
  assert(!plans(d) && d.ui.model().prefs().history[0].status != ME_FILL_VERIFIED);
}

// The engine thread can store an answer just after the menu read its clock.
struct LateEngine : FakeEngine {
  methanol::engine::Reading latest() override {
    ++asks; ++now; r.at = now;  // answered 1 ms after the menu's clock
    return r;
  }
};

void engine_answer_after_clock() {
  LateEngine engine;
  Dial d(&engine);
  d.feed.set(1, 30);
  engine.set(10);
  for (int i = 0; i < 5; ++i) {
    now += 1000;
    d.open(FuelMenu::Tank);
    assert(d.ui.ethanol() == FuelMenu::Ethanol::Ready && same(d.value("Ethanol in tank"), "E10"));
    assert(same(d.dashboard().ethanol, "E10"));
  }
}

// 1: a plan held while fueling keeps its amounts as the tank fills, and
// Done fueling stays until it is used or the plan is cancelled.
void hold_plan_while_fueling() {
  FakeEngine engine;
  Dial d(&engine);
  d.feed.set(1, 20); engine.set(10); now += 1000;
  d.open(FuelMenu::Plan);
  assert(!d.has("Cancel held plan") && d.has("Done fueling: update tank"));
  const methanol::Dashboard before = d.dashboard();
  const std::string flex = before.flex, gas = before.gas;
  assert(flex != "--" && gas != "--");
  d.press("Start fueling: hold plan");
  assert(d.ui.plan_held() && same(d.ui.notice(), "Plan held until Done fueling or Cancel."));
  assert(d.has("Done fueling: update tank") && d.has("Cancel held plan") && !d.has("Target blend"));
  d.capture("plan-held");
  // Fuel goes in; the engine stops answering (ignition off) for a while.
  unsigned seq = 1;
  for (unsigned liters : {30u, 40u, 50u, 58u}) {
    now += 1000; d.feed.set(++seq, liters); engine.fail(methanol::engine::Status::NoAnswer);
    d.open(FuelMenu::Plan);
    const methanol::Dashboard during = d.dashboard();
    assert(flex == during.flex && gas == during.gas && same(during.footer, "Plan held while fueling"));
    assert(d.has("Done fueling: update tank"));
  }
  // What changes the plan waits for the hold to end; the dashboard presets too.
  d.open(FuelMenu::Pumps);
  d.press("Gasoline pump");
  assert(same(d.ui.notice(), "Cancel the held plan to change this.") && same(d.value("Gasoline pump"), "E10"));
  d.ui.dashboard_event(kNavNext); d.ui.dashboard_event(kNavNext); (d.dashboard(), d.ui.dashboard_event(kNavSelect));  // E50
  assert(d.ui.model().prefs().target == 40);
  d.open(FuelMenu::Plan);
  d.press("Done fueling: update tank");
  // The level counts once it has held 20 s since it last changed.
  assert(!d.ui.plan_held() && same(d.ui.notice(), "Fill done. Waiting for the new fuel level."));
  engine.set(10); settle(d, &engine);
  // After the fill the next plan waits for the engine's new blend.
  now += 1000; engine.set(10); d.open(FuelMenu::Plan);
  assert(!d.has("Start fueling: hold plan") && same(d.dashboard().reason, "Waiting for ethanol"));
  // Cancel releases a hold without changing the tank.
  now += 1000; d.feed.set(++seq, 20); drive(d, engine, 25, 301000);
  d.open(FuelMenu::Plan);
  d.press("Start fueling: hold plan");
  d.press("Cancel held plan");
  assert(!d.ui.plan_held() && same(d.ui.notice(), "Plan released.") && d.has("Target blend"));
}

// The dashboard's fueling button, in E85's old place: Start fill holds the
// plan, Fill done updates the tank and releases it, without opening settings.
void dashboard_fueling_button() {
  FakeEngine engine;
  Dial d(&engine);
  d.feed.set(1, 20); engine.set(10); now += 1000;
  methanol::Dashboard dash = d.dashboard();
  assert(same(dash.fuel_button, "Start fill") && !dash.fuel_active);
  const std::string flex = dash.flex, gas = dash.gas;
  for (int i = 0; i < 4; ++i) assert(d.ui.dashboard_event(kNavNext));
  assert(d.ui.preset_focus() == 4 && (d.dashboard(), d.ui.dashboard_event(kNavSelect)));
  dash = d.dashboard();
  assert(d.ui.plan_held() && same(dash.fuel_button, "Fill done") && dash.fuel_active);
  assert(same(dash.footer, "Plan held. Press Fill done after fueling."));
  d.capture_dashboard("dashboard-fueling");
  unsigned seq = 1;
  for (unsigned liters : {30u, 58u}) {  // close to the planned 60 L
    now += 1000; d.feed.set(++seq, liters); engine.set(10);
    dash = d.dashboard();
    assert(flex == dash.flex && gas == dash.gas);
  }
  // A preset waits for the hold to end and says why.
  for (int i = 0; i < 4; ++i) d.ui.dashboard_event(kNavPrev);
  assert(d.ui.preset_focus() == 0 && (d.dashboard(), d.ui.dashboard_event(kNavSelect)));
  assert(d.ui.model().prefs().target == 40 && same(d.dashboard().footer, "Plan held: press Fill done first."));
  for (int i = 0; i < 4; ++i) d.ui.dashboard_event(kNavNext);
  assert((d.dashboard(), d.ui.dashboard_event(kNavSelect)));
  dash = d.dashboard();
  // The level already rose: the last plan stays on screen, read only. The
  // button offers No fuel, which a risen level refuses; it never holds the
  // old amounts again.
  assert(!d.ui.plan_held() && same(dash.fuel_button, "No fuel") && !dash.fuel_active);
  assert(last_plan(dash));
  assert((d.dashboard(), d.ui.dashboard_event(kNavSelect)) && !d.ui.plan_held());
  assert(same(d.dashboard().footer, "The car reports more fuel: wait for it to settle."));
  // The level 58 L counts once it has held 20 s.
  settle(d, &engine);
  dash = d.dashboard();
  assert(!last_plan(dash) && same(dash.reason, "Waiting for ethanol"));
  // No plan yet: nothing is held, and the footer says so.
  Dial empty;
  for (int i = 0; i < 4; ++i) empty.ui.dashboard_event(kNavNext);
  assert((empty.dashboard(), empty.ui.dashboard_event(kNavSelect)) && !empty.ui.plan_held());
  assert(same(empty.dashboard().footer, "No plan to hold yet."));
  // Once a plan is ready, that message goes and the button can hold it.
  FakeEngine later_engine;
  Dial later(&later_engine);
  later_engine.fail(methanol::engine::Status::NoAnswer); now += 1000;
  for (int i = 0; i < 4; ++i) later.ui.dashboard_event(kNavNext);
  assert((later.dashboard(), later.ui.dashboard_event(kNavSelect)) && same(later.dashboard().footer, "No plan to hold yet."));
  later.feed.set(1, 20); later_engine.set(10); now += 1000;
  dash = later.dashboard();
  assert(!same(dash.footer, "No plan to hold yet.") && same(dash.footer, "Ethanol from engine, fuel level from car"));
  assert((later.dashboard(), later.ui.dashboard_event(kNavSelect)) && later.ui.plan_held());
}

// A dashboard press whose change can't be saved says so in the footer, as the
// settings pages do. A failed write is tried again when the settings change,
// not on every knob click in between.
void dashboard_save_warning() {
  FakeEngine engine;
  Dial d(&engine);
  MemoryStore store;
  attach(d, &store);
  d.feed.set(1, 20); engine.set(10); now += 1000; d.dashboard();
  store.saves = 0;  // the accepted blend was saved; count from here
  store.next = methanol::SettingsStore::Saved::Failed;
  assert((d.dashboard(), d.ui.dashboard_event(kNavSelect)) && d.ui.model().prefs().target == 30 && store.saves == 1);
  assert(same(d.dashboard().footer, "Changed, but not saved on the head unit."));
  store.next = methanol::SettingsStore::Saved::Ok;
  for (int i = 0; i < 3; ++i) d.ui.dashboard_event(i % 2 ? kNavPrev : kNavNext);
  assert(store.saves == 1 && same(d.dashboard().footer, "Changed, but not saved on the head unit."));
  // Pressing the same preset again changes nothing, so it writes nothing.
  assert(d.ui.preset_focus() == 1);
  d.ui.dashboard_event(kNavPrev);
  assert((d.dashboard(), d.ui.dashboard_event(kNavSelect)) && store.saves == 1);
  // The next change writes, and a confirmed save clears the warning. (E40 is
  // the saved default, so pressing it would write nothing: use E50.)
  d.ui.dashboard_event(kNavNext); d.ui.dashboard_event(kNavNext);
  assert((d.dashboard(), d.ui.dashboard_event(kNavSelect)) && d.ui.model().prefs().target == 50 && store.saves == 2);
  assert(same(d.dashboard().footer, "Ethanol from engine, fuel level from car"));
  store.next = methanol::SettingsStore::Saved::Uncertain;
  d.ui.dashboard_event(kNavNext);
  assert((d.dashboard(), d.ui.dashboard_event(kNavSelect)) && store.saves == 3);
  assert(same(d.dashboard().footer, "Changed; head unit didn't confirm the save."));
  // Pressing the preset that is already set writes nothing before the retry
  // is due, and still says the save wasn't confirmed.
  store.next = methanol::SettingsStore::Saved::Failed;
  d.ui.dashboard_event(kNavPrev); d.ui.dashboard_event(kNavNext);
  assert((d.dashboard(), d.ui.dashboard_event(kNavSelect)) && store.saves == 3);
  assert(same(d.dashboard().footer, "Changed; head unit didn't confirm the save."));
}

// Changing a value back to the saved one leaves nothing unsaved, so the
// Display page stops saying settings could not be saved.
void save_line_clears_on_revert() {
  FakeEngine engine; Dial d(&engine); MemoryStore store; attach(d, &store);
  d.feed.set(1, 20); engine.set(10); now += 1000; d.dashboard();
  store.saves = 0;  // the accepted blend was saved; count from here
  d.open(FuelMenu::Plan); d.press("Target blend"); d.turn(1); d.key(kNavSelect);
  assert(store.saves == 1 && same(d.ui.save_line(), "Settings are kept between launches."));
  store.next = methanol::SettingsStore::Saved::Failed;
  d.press("Target blend"); d.turn(1); d.key(kNavSelect);
  assert(store.saves == 2 && same(d.ui.save_line(), "Settings could not be saved on this head unit."));
  d.press("Target blend"); d.turn(-1); d.key(kNavSelect);
  assert(store.saves == 2 && same(d.ui.notice(), "Saved."));
  assert(same(d.ui.save_line(), "Settings are kept between launches."));
}

// A conflicting reading pauses a held plan at once: even one that arrives in
// the same millisecond as the last reading is used right away, the held
// amounts give way to the reason, and Fill done waits until it clears.
void conflict_pauses_held_plan() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(10); now += 1000;
  d.dashboard();                       // feeds 20 L at this millisecond
  for (int i = 0; i < 4; ++i) d.ui.dashboard_event(kNavNext);
  (d.dashboard(), d.ui.dashboard_event(kNavSelect));
  assert(d.ui.plan_held());
  methanol::Dashboard x = d.dashboard();
  assert(!x.reason && !same(x.flex, "--"));
  d.feed.set(2, 65);                   // arrives in the millisecond the last value was fed
  d.dashboard();                       // seen in that same millisecond
  now += 1;                            // the next check, long before the 5 s resend
  assert(d.ui.live_changed());
  x = d.dashboard();
  assert(same(x.reason, "Check Tank size") && same(x.reason_detail, "Fuel in tank is more"));
  assert(same(x.footer, "Plan paused: check Tank size"));
  assert(same(x.info, "Plan paused  |  Full tank"));
  d.capture_dashboard("dashboard-paused");
  (d.dashboard(), d.ui.dashboard_event(kNavSelect));    // Fill done waits
  assert(d.ui.plan_held());
  d.open(FuelMenu::Plan);
  assert(d.has("Done fueling: update tank"));
  now += 1000; d.feed.set(3, 59); engine.set(10); d.draw();
  x = d.dashboard();
  assert(!x.reason && !same(x.flex, "--"));
  assert(!same(x.footer, "More fuel than Tank size: check Tank page.") &&
         !same(x.footer, "Plan paused: check Tank size"));
  (d.dashboard(), d.ui.dashboard_event(kNavSelect));
  assert(!d.ui.plan_held());
}

// After Fill done with the car's fuel level, a reading still from before the
// fill never offers the same fill again: the app waits for a new level, or
// for the level to be entered by hand.
void wait_for_level_after_fill() {
  {
    FakeEngine engine; Dial d(&engine);
    d.feed.set(1, 20); engine.set(10); now += 1000;
    for (int i = 0; i < 4; ++i) d.ui.dashboard_event(kNavNext);
    (d.dashboard(), d.ui.dashboard_event(kNavSelect)); assert(d.ui.plan_held());
    const std::string flex = d.dashboard().flex, gas = d.dashboard().gas;
    now += 2000; engine.set(10);
    (d.dashboard(), d.ui.dashboard_event(kNavSelect)); assert(!d.ui.plan_held());
    now += 3000; d.feed.set(2, 20); engine.set(10);  // same level, fresh E%
    methanol::Dashboard x = d.dashboard();
    // No new plan from the pre-fill level, but the last one stays on screen.
    assert(!x.reason && last_plan(x) && flex == x.flex && gas == x.gas);
    assert(same(x.footer, "Last plan: waiting for new fuel level"));
    d.capture_dashboard("dashboard-after-fill");
    d.open(FuelMenu::Plan);
    assert(d.has("Start fueling: hold plan") && !d.has("Done fueling: update tank"));
    now += 1000; d.feed.set(3, 59); engine.set(10); d.draw();  // the new level
    settle(d, &engine); d.draw();  // counted once it has held 20 s
    x = d.dashboard();
    // The engine still reports the pre-fill E10: wait for its new blend.
    assert(same(x.reason, "Waiting for ethanol") && same(x.reason_detail, "Drive, or set Manual"));
    assert(same(x.footer, "Waiting for the new blend from the engine") && same(x.flex, "--"));
    d.capture_dashboard("dashboard-new-blend");
    assert(same(x.ethanol, "E10"));  // live E% stays on screen
    now += 1000; engine.set(38); x = d.dashboard();
    assert(same(x.reason, "Waiting for ethanol"));  // one new reading is not the new blend yet
    drive(d, engine, 38, 60000); x = d.dashboard();
    assert(same(x.reason, "Waiting for ethanol"));  // 2 points off the plan: not yet
    drive(d, engine, 38, 65000); x = d.dashboard();  // held 2 minutes
    assert(!same(x.reason, "Waiting for ethanol") && !same(x.reason, "Waiting for fuel"));
  }
  {
    FakeEngine engine; Dial d(&engine);
    d.feed.set(1, 20); engine.set(10); now += 1000;
    d.open(FuelMenu::Plan); d.press("Done fueling: update tank");
    assert(last_plan(d.dashboard()));
    d.open(FuelMenu::Tank); d.press("Fuel level");  // Manual: enter the new level
    assert(same(d.dashboard().reason, "Enter fuel in tank"));
  }
}

// Holds the plan on the dashboard at 20 L, E10 -> E40 (60 L tank), then
// presses Fill done a few seconds later.
static void fill_at_20(Dial& d, FakeEngine& engine, unsigned level_at_done) {
  d.feed.set(1, 20); engine.set(10); now += 1000;
  for (int i = 0; i < 4; ++i) d.ui.dashboard_event(kNavNext);
  (d.dashboard(), d.ui.dashboard_event(kNavSelect)); assert(d.ui.plan_held());
  now += 2000; d.feed.set(2, level_at_done); engine.set(10); d.dashboard();
  now += 2000; engine.set(10);
  (d.dashboard(), d.ui.dashboard_event(kNavSelect)); assert(!d.ui.plan_held());
  if (level_at_done != 20) settle(d, &engine);  // a risen level counts once it has held 20 s
}

// Start fill and Fill done pressed by mistake (or a fill that never
// started): the last plan stays, Start fill holds it again, and a level that
// drops afterwards (a drive) means no fuel went in, so nothing waits.
void accidental_start_and_done() {
  {
    FakeEngine engine; Dial d(&engine); fill_at_20(d, engine, 20);
    methanol::Dashboard x = d.dashboard();
    assert(last_plan(x) && same(x.fuel_button, "Start fill"));
    const std::string flex = x.flex, gas = x.gas, total = x.total;
    (d.dashboard(), d.ui.dashboard_event(kNavSelect));                         // Start fill again
    x = d.dashboard();
    assert(d.ui.plan_held() && same(x.fuel_button, "Fill done"));
    assert(flex == x.flex && gas == x.gas && total == x.total);
    now += 2000; d.feed.set(3, 59); engine.set(10); d.dashboard();  // this time it fills
    now += 2000; engine.set(10);
    (d.dashboard(), d.ui.dashboard_event(kNavSelect));
    settle(d, &engine);
    assert(!d.ui.plan_held() && same(d.dashboard().reason, "Waiting for ethanol"));
  }
  {  // held again by mistake, then cancelled: the Fill done before it is
     // still unresolved, so the last plan and the wait come back
    FakeEngine engine; Dial d(&engine); fill_at_20(d, engine, 20);
    const std::string flex = d.dashboard().flex;
    d.open(FuelMenu::Plan);
    d.press("Start fueling: hold plan"); assert(d.ui.plan_held());
    d.press("Cancel held plan");
    now += 1000; d.feed.set(3, 20); engine.set(10);
    methanol::Dashboard x = d.dashboard();
    assert(!d.ui.plan_held() && last_plan(x) && flex == x.flex);
    d.ui.dashboard_event(kNavNext); d.ui.dashboard_event(kNavNext);  // a new target (E30, wraps)
    (d.dashboard(), d.ui.dashboard_event(kNavSelect));
    assert(same(d.dashboard().reason, "Waiting for fuel"));
  }
  {  // the target it already has, from a preset or Custom: the last plan stays
    FakeEngine engine; Dial d(&engine); fill_at_20(d, engine, 20);
    const std::string flex = d.dashboard().flex;
    for (int i = 0; i < 3; ++i) d.ui.dashboard_event(kNavPrev);  // E40, the current target
    (d.dashboard(), d.ui.dashboard_event(kNavSelect));
    assert(same(d.dashboard().target, "E40") && last_plan(d.dashboard()) && flex == d.dashboard().flex);
    d.ui.dashboard_event(kNavPrev); d.ui.dashboard_event(kNavPrev);  // to Custom (wraps)
    assert(d.ui.preset_focus() == 5 && !(d.dashboard(), d.ui.dashboard_event(kNavSelect)));
    d.draw();
    d.press("Target blend"); d.key(kNavSelect);                    // press without turning
    assert(last_plan(d.dashboard()));
    d.press("Target blend"); d.turn(1); d.key(kNavSelect);         // E41: a real change
    methanol::Dashboard x = d.dashboard();
    // An unchanged level doesn't prove no fuel went in: still waiting.
    assert(same(x.reason, "Waiting for fuel") && !last_plan(x) && same(x.flex, "--"));
    assert(d.has("No fuel added: plan again"));
    d.press("No fuel added: plan again");
    x = d.dashboard();
    assert(!x.reason && !last_plan(x) && !same(x.flex, "--") && flex != x.flex);
  }
  {  // a preset changed after Fill done: waits, and the fueling button says
     // No fuel added; pressed, the plan is the same as with no Start and Done
    FakeEngine engine; Dial d(&engine); fill_at_20(d, engine, 20);
    for (int i = 0; i < 2; ++i) d.ui.dashboard_event(kNavPrev);  // E50
    (d.dashboard(), d.ui.dashboard_event(kNavSelect));
    methanol::Dashboard x = d.dashboard();
    assert(same(x.target, "E50") && same(x.reason, "Waiting for fuel") && same(x.fuel_button, "No fuel"));
    d.capture_dashboard("dashboard-no-fuel-added");
    for (int i = 0; i < 2; ++i) d.ui.dashboard_event(kNavNext);    // the fueling button
    (d.dashboard(), d.ui.dashboard_event(kNavSelect));
    x = d.dashboard();
    assert(!d.ui.plan_held() && !x.reason && same(x.fuel_button, "Start fill") && same(x.ethanol, "E10"));
    FakeEngine engine2; Dial fresh(&engine2);                      // never started a fill
    fresh.feed.set(1, 20); engine2.set(10); now += 1000;
    for (int i = 0; i < 4; ++i) fresh.ui.dashboard_event(kNavNext);
    for (int i = 0; i < 2; ++i) fresh.ui.dashboard_event(kNavPrev);
    (fresh.dashboard(), fresh.ui.dashboard_event(kNavSelect));
    const methanol::Dashboard y = fresh.dashboard();
    assert(same(x.flex, y.flex) && same(x.gas, y.gas) && same(x.total, y.total));
    now += 1000; engine.set(10); d.dashboard();                      // read meanwhile
    (d.dashboard(), d.ui.dashboard_event(kNavSelect));                              // Start fill holds it
    assert(d.ui.plan_held() && same(d.dashboard().flex, x.flex));
  }
  {  // a target out of reach, after No fuel added, says so
    FakeEngine engine; Dial d(&engine); fill_at_20(d, engine, 20);
    d.ui.dashboard_event(kNavNext);                                 // Custom
    assert(!(d.dashboard(), d.ui.dashboard_event(kNavSelect))); d.draw();
    d.press("Target blend"); d.turn(50); d.key(kNavSelect);         // E90
    now += 100; d.feed.set(3, 20); engine.set(10);                 // live readings keep coming
    assert(same(d.dashboard().reason, "Waiting for fuel"));
    d.draw();  // the Plan page redraws on new readings
    d.press("No fuel added: plan again");
    assert(same(d.dashboard().reason, "Target out of reach"));
  }
  {  // a risen level after a new target: checked as the fill once it settles
    FakeEngine engine; Dial d(&engine); fill_at_20(d, engine, 20);
    for (int i = 0; i < 2; ++i) d.ui.dashboard_event(kNavPrev);
    (d.dashboard(), d.ui.dashboard_event(kNavSelect));                               // E50
    now += 1000; d.feed.set(3, 22); engine.set(10); d.dashboard();  // still filling
    now += 3000; d.feed.set(4, 59); engine.set(10); d.dashboard();
    assert(same(d.dashboard().reason, "Waiting for fuel"));
    settle(d, &engine);
    assert(same(d.dashboard().target, "E50") && same(d.dashboard().reason, "Waiting for ethanol"));
  }
  {  // No fuel added is refused while a new level is arriving or has risen
    FakeEngine engine; Dial d(&engine); fill_at_20(d, engine, 20);
    for (int i = 0; i < 2; ++i) d.ui.dashboard_event(kNavPrev);
    (d.dashboard(), d.ui.dashboard_event(kNavSelect));
    now += 1000; d.feed.set(3, 40); engine.set(10); d.dashboard();
    d.open(FuelMenu::Plan);
    d.press("No fuel added: plan again");
    assert(same(d.ui.notice(), "The car reports more fuel: wait for it to settle."));
    assert(same(d.dashboard().reason, "Waiting for fuel"));
  }
  {  // no car level at all keeps the wait: nothing says what went in
    FakeEngine engine; Dial d(&engine); fill_at_20(d, engine, 20);
    d.feed.has = false;                                             // the car's file is gone
    now += 1000; engine.set(10); d.dashboard();
    now += 2500; engine.set(10);
    for (int i = 0; i < 2; ++i) d.ui.dashboard_event(kNavPrev);
    (d.dashboard(), d.ui.dashboard_event(kNavSelect));
    assert(same(d.dashboard().reason, "Waiting for fuel"));
    d.feed.has = true;
    now += 1000; d.feed.set(3, 45); engine.set(10);                 // then it comes in, risen
    settle(d, &engine);
    assert(same(d.dashboard().reason, "Waiting for ethanol"));      // checked as the fill
  }
  {  // no fuel went in, then a drive: a lower level alone proves nothing (a
     // gauge dip looks the same), so the wait stays until No fuel, which a
     // level that didn't rise allows
    FakeEngine engine; Dial d(&engine); fill_at_20(d, engine, 20);
    now += 60000; d.feed.set(3, 19); engine.set(10);
    settle(d, &engine);
    methanol::Dashboard x = d.dashboard();
    assert(last_plan(x) && same(x.fuel_button, "No fuel"));  // shown, but no longer held again
    assert((d.dashboard(), d.ui.dashboard_event(kNavSelect)) && same(d.ui.notice(), "No fuel added: planning from the tank as it is."));
    x = d.dashboard();
    assert(!x.reason && !last_plan(x) && !same(x.flex, "--") && same(x.ethanol, "E10"));
    d.open(FuelMenu::Plan);
    assert(d.has("Start fueling: hold plan") && d.has("Done fueling: update tank"));
  }
}

// iDrive can turn off while fueling: a restart keeps the held plan, the
// last plan and the waits after a fill, so the app is ready where it was.
void restart_keeps_fueling_state() {
  {  // restart while a plan is held
    MemoryStore store;
    FakeEngine engine; Dial d(&engine); attach(d, &store);
    d.feed.set(1, 20); engine.set(10); now += 1000;
    for (int i = 0; i < 4; ++i) d.ui.dashboard_event(kNavNext);
    (d.dashboard(), d.ui.dashboard_event(kNavSelect)); assert(d.ui.plan_held());
    const methanol::Dashboard before = d.dashboard();
    const std::string flex = before.flex, gas = before.gas, total = before.total;
    FakeEngine engine2; Dial r(&engine2); attach(r, &store);
    now += 5000; r.feed.set(1, 45); engine2.set(10);     // fuel went in while it was off
    methanol::Dashboard x = r.dashboard();
    assert(r.ui.plan_held() && same(x.fuel_button, "Fill done"));
    assert(flex == x.flex && gas == x.gas && total == x.total);
    now += 2000; r.feed.set(2, 60); engine2.set(10); r.dashboard();
    now += 2000; engine2.set(10);
    for (int i = 0; i < 4; ++i) r.ui.dashboard_event(kNavNext);
    (r.dashboard(), r.ui.dashboard_event(kNavSelect));                    // Fill done
    settle(r, &engine2);
    assert(!r.ui.plan_held() && same(r.dashboard().reason, "Waiting for ethanol"));
  }
  {  // restart after Fill done, before the drive: still waits for the new blend
    MemoryStore store;
    FakeEngine engine; Dial d(&engine); attach(d, &store);
    fill_at_20(d, engine, 59);
    assert(same(d.dashboard().reason, "Waiting for ethanol"));
    FakeEngine engine2; Dial r(&engine2); attach(r, &store);
    now += 1000; r.feed.set(1, 59); engine2.set(10);
    methanol::Dashboard x = r.dashboard();
    assert(same(x.reason, "Waiting for ethanol") && same(x.flex, "--") && same(x.ethanol, "E10"));
    drive(r, engine2, 39, 31000);  // the new blend, held 30 s
    assert(!same(r.dashboard().reason, "Waiting for ethanol") && same(r.dashboard().ethanol, "E39"));
    // The wait ended on its own after the restart: that is saved too.
    methanol::Workspace saved;
    assert(saved.decode(store.bytes.data(), unsigned(store.bytes.size())) && saved.fill_memo().flags == 0);
  }
  {  // Manual ethanol: a restart after the level wait ended on its own, then a
     // drive and another restart, never checks the fill again
    MemoryStore store;
    FakeEngine engine; Dial d(&engine); attach(d, &store);
    d.feed.set(1, 20); engine.set(10); now += 1000;
    d.open(FuelMenu::Tank); d.press("Ethanol source");
    d.press("Ethanol in tank"); d.key(kNavSelect);                 // E10, by hand
    d.open(FuelMenu::Plan); d.press("Start fueling: hold plan");
    now += 2000; d.feed.set(2, 20); d.draw();
    d.press("Done fueling: update tank");                         // the level hasn't moved yet
    assert(last_plan(d.dashboard()));
    FakeEngine e2; Dial r(&e2); attach(r, &store);
    now += 1000; r.feed.set(1, 60); r.draw();                      // the full tank arrives
    settle(r); r.draw();
    assert(same(r.dashboard().reason, "Pumped as shown?"));
    {  // the question survives a restart, with its amounts
      FakeEngine e4; Dial q(&e4); attach(q, &store);
      now += 1000; q.feed.set(1, 60); q.draw();
      assert(same(q.dashboard().reason, "Pumped as shown?") && same(q.dashboard().reason_detail, r.dashboard().reason_detail));
      q.open(FuelMenu::Plan); q.press("Yes, pumped as shown");
      assert(same(q.dashboard().ethanol, "E40"));
    }
    FakeEngine e3; Dial again(&e3); attach(again, &store);
    now += 600000; again.feed.set(1, 45); again.draw();            // after a drive
    const methanol::Dashboard x = again.dashboard();
    assert(same(x.ethanol, "E40") && !same(x.reason, "Enter ethanol"));
    assert(!same(x.footer, "Fill didn't match the plan: check ethanol"));
  }
  {  // restart with the last plan on screen: it stays, and Start fill holds it
    MemoryStore store;
    FakeEngine engine; Dial d(&engine); attach(d, &store);
    fill_at_20(d, engine, 20);
    const std::string flex = d.dashboard().flex;
    FakeEngine engine2; Dial r(&engine2); attach(r, &store);
    now += 1000; r.feed.set(1, 20); engine2.set(10);
    methanol::Dashboard x = r.dashboard();
    assert(last_plan(x) && flex == x.flex);
    for (int i = 0; i < 4; ++i) r.ui.dashboard_event(kNavNext);
    (r.dashboard(), r.ui.dashboard_event(kNavSelect));
    assert(r.ui.plan_held() && flex == r.dashboard().flex);
  }
}

// The reviewers' after-fill cases: the same fill never comes back from a
// reading that keeps the pre-fill level, and a level already reported while
// fueling ends the wait.
void after_fill_level_cases() {
  {  // a range-only update at the same 20 L
    FakeEngine engine; Dial d(&engine); fill_at_20(d, engine, 20);
    now += 3000; d.feed.set_range(3, 20, 123); engine.set(10);
    assert(last_plan(d.dashboard()) && same(d.dashboard().footer, "Last plan: waiting for new fuel level"));
  }
  {  // Auto -> Manual -> Auto without entering a level
    FakeEngine engine; Dial d(&engine); fill_at_20(d, engine, 20);
    d.open(FuelMenu::Tank); d.press("Fuel level");
    assert(same(d.dashboard().reason, "Enter fuel in tank"));
    d.press("Fuel level"); now += 1000; engine.set(10);
    assert(same(d.dashboard().reason, "Waiting for fuel") && same(d.dashboard().flex, "--"));
    // Entering a level by hand ends the wait.
    d.press("Fuel level"); d.press("Fuel in tank"); d.turn(5); d.key(kNavSelect);
    assert(!same(d.dashboard().reason, "Enter fuel in tank") && !same(d.dashboard().reason, "Waiting for fuel"));
  }
  {  // iDrive reported 59 L while fueling: nothing to wait for
    FakeEngine engine; Dial d(&engine); fill_at_20(d, engine, 59);
    assert(!same(d.dashboard().reason, "Waiting for fuel"));
  }
}

// Start fill and Fill done never act on a level the planner hasn't taken yet.
void presses_wait_for_a_pending_level() {
  {  // a new 15 L arrives in the millisecond of the last value fed
    FakeEngine engine; Dial d(&engine);
    d.feed.set(1, 20); engine.set(10); now += 1000;
    for (int i = 0; i < 4; ++i) d.ui.dashboard_event(kNavNext);
    now += 6000; engine.set(10); d.dashboard();   // feeds the 20 L resend at this ms
    d.feed.set(5, 15);  // fuel used: a rise would be a refill nobody logged
    (d.dashboard(), d.ui.dashboard_event(kNavSelect));             // Start fill in the same ms
    assert(!d.ui.plan_held() && same(d.dashboard().footer, "Fuel level just changed. Press again."));
    now += 1000; engine.set(10);
    assert(same(d.dashboard().remaining, "3.96 gal  (25%)"));  // the 15 L is in now
    (d.dashboard(), d.ui.dashboard_event(kNavSelect));
    assert(d.ui.plan_held());
  }
  {  // a 65 L reading (60 L tank) pending when Fill done is pressed
    FakeEngine engine; Dial d(&engine);
    d.feed.set(1, 20); engine.set(10); now += 1000;
    for (int i = 0; i < 4; ++i) d.ui.dashboard_event(kNavNext);
    (d.dashboard(), d.ui.dashboard_event(kNavSelect)); assert(d.ui.plan_held());
    now += 5000; engine.set(10); d.dashboard();   // feeds the 20 L resend at this ms
    d.feed.set(2, 65);
    (d.dashboard(), d.ui.dashboard_event(kNavSelect));             // Fill done in the same ms
    assert(d.ui.plan_held() && same(d.dashboard().footer, "Fuel level just changed. Press again."));
    now += 1; methanol::Dashboard x = d.dashboard();
    assert(same(x.reason, "Check Tank size") && same(x.footer, "Plan paused: check Tank size"));
    (d.dashboard(), d.ui.dashboard_event(kNavSelect));
    assert(d.ui.plan_held());
  }
}

// Two presses in one batch (Start fill, then at once Fill done) never finish
// a fill before the held amounts have been shown.
void quick_second_press_waits() {
  {
    FakeEngine engine; Dial d(&engine);
    d.feed.set(1, 20); engine.set(10); now += 1000;
    for (int i = 0; i < 4; ++i) d.ui.dashboard_event(kNavNext);
    (d.dashboard(), d.ui.dashboard_event(kNavSelect)); (d.dashboard(), d.ui.dashboard_event(kNavSelect));
    assert(d.ui.plan_held() && same(d.dashboard().footer, "Plan held. Press Fill done after fueling."));
  }
  {
    FakeEngine engine; Dial d(&engine);
    d.feed.set(1, 20); engine.set(10); now += 1000;
    d.open(FuelMenu::Plan); d.press("Start fueling: hold plan");
    assert(d.page.focus == d.row("Done fueling: update tank"));
    d.key(kNavSelect, 0);
    assert(d.ui.plan_held() && same(d.ui.notice(), "Plan held. Press Fill done after fueling."));
    d.key(kNavSelect, 1000);
    assert(!d.ui.plan_held());
  }
}

// Second review round: after a fill, a new tank level with the pre-fill E%
// never makes another recipe (Minimum and Partial fills), and an interrupted
// fill never records the target blend as what's in the tank.
void post_fill_needs_new_inputs() {
  for (int partial = 0; partial < 2; ++partial) {
    FakeEngine engine; Dial d(&engine);
    d.feed.set(1, 20); engine.set(10); now += 1000;
    d.open(FuelMenu::Plan); d.press("Fill");                 // Partial
    if (!partial) d.press("Fill");                           // Minimum
    assert(same(d.value("Fill"), partial ? "Partial fill" : "Minimum for target"));
    const methanol::Dashboard before = d.dashboard();
    assert(!same(before.flex, "--"));
    d.press("Start fueling: hold plan");
    // The car's new level, as planned (the planned total in liters).
    const double planned = d.ui.held_final_liters();
    now += 2000; d.feed.set(2, unsigned(planned + 0.5)); engine.set(10); d.draw();
    d.press("Done fueling: update tank");
    settle(d, &engine);                                      // the new level has held 20 s
    methanol::Dashboard x = d.dashboard();
    assert(same(x.reason, "Waiting for ethanol") && same(x.flex, "--") && same(x.ethanol, "E10"));
    now += 1000; engine.set(10); x = d.dashboard();         // still the pre-fill sample
    assert(same(x.reason, "Waiting for ethanol") && same(x.flex, "--"));
    now += 1000; engine.set(40); x = d.dashboard();         // the new blend reaches the sensor
    assert(same(x.reason, "Waiting for ethanol"));            // one reading isn't the blend yet
    drive(d, engine, 40, 31000); x = d.dashboard();          // held 30 s
    assert(!same(x.reason, "Waiting for ethanol"));
  }
  {  // Manual E%: planned to 60 L, stopped at 25 L
    FakeEngine engine; Dial d(&engine);
    d.feed.set(1, 20); engine.set(10); now += 1000;
    d.open(FuelMenu::Tank); d.press("Ethanol source");     // Manual, starts at E10
    d.press("Ethanol in tank"); d.key(kNavSelect);
    assert(same(d.value("Ethanol in tank"), "E10"));
    d.open(FuelMenu::Plan); d.press("Start fueling: hold plan");
    now += 2000; d.feed.set(2, 25); d.draw();
    d.press("Done fueling: update tank");
    settle(d);                                               // 25 L has held 20 s
    methanol::Dashboard x = d.dashboard();
    assert(same(x.ethanol, "--") && same(x.reason, "Enter ethanol") && same(x.flex, "--"));
    assert(same(x.footer, "Fill didn't match the plan: check ethanol"));
    d.capture_dashboard("dashboard-fill-mismatch");
    d.open(FuelMenu::Tank); d.press("Ethanol in tank"); d.turn(8); d.key(kNavSelect);  // E18, entered
    x = d.dashboard();
    assert(same(x.ethanol, "E18") && !same(x.reason, "Enter ethanol"));
  }
}

// Manual level starts from the car's last level, not a half-tank guess; a
// pure guess has to be turned first. E% can always be pressed as offered.
void manual_level_never_takes_a_guess() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 10); engine.set(10); now += 1000;          // 2.64 gal
  d.open(FuelMenu::Tank);
  assert(same(d.value("Fuel in tank"), "2.64 gal"));
  d.press("Fuel level");
  d.press("Fuel in tank");
  assert(same(d.value("Fuel in tank"), "2.64 gal"));
  d.key(kNavSelect);
  assert(!d.ui.editing() && same(d.value("Fuel in tank"), "2.64 gal"));
  assert(same(d.dashboard().remaining, "2.64 gal  (17%)"));
}

// A car fuel file that disappears stops counting after 2 s, not 15 s.
void vanished_car_level_is_dropped() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 30); engine.set(10); now += 1000;
  assert(same(d.dashboard().remaining, "7.93 gal  (50%)"));
  d.feed.has = false;
  now += 1000; engine.set(10);
  assert(same(d.dashboard().remaining, "7.93 gal  (50%)"));  // a moment's gap
  now += 2500; engine.set(10);  // 2 s after the app first saw it gone
  assert(same(d.dashboard().remaining, "--") && same(d.dashboard().reason, "Waiting for fuel"));
  d.feed.has = true; d.feed.set(2, 30); now += 1000; engine.set(10);
  assert(same(d.dashboard().remaining, "7.93 gal  (50%)"));
}

// No dashboard button stays lit for the current target.
void target_button_not_lit() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(10); now += 1000;
  assert(d.ui.model().prefs().target == 40 && d.dashboard().selected == -1);
  d.ui.dashboard_event(kNavNext); (d.dashboard(), d.ui.dashboard_event(kNavSelect));   // E40 pressed
  assert(d.dashboard().selected == -1 && d.dashboard().focus == 1);
}

// Fuel updates redraw only the pages that show them.
void live_redraw_only_where_shown() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 30); engine.set(10); now += 1000;
  d.open(FuelMenu::Display);
  assert(!d.ui.page_shows_live());
  d.open(FuelMenu::Pumps);
  assert(!d.ui.page_shows_live());
  d.open(FuelMenu::Tank);
  assert(d.ui.page_shows_live());
  d.open(FuelMenu::Plan);
  assert(d.ui.page_shows_live());
}

// Start fueling lands on Done fueling, the next step.
void hold_focuses_done_fueling() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(10); now += 1000;
  d.open(FuelMenu::Plan); d.press("Start fueling: hold plan");
  assert(d.ui.plan_held() && d.page.focus == d.row("Done fueling: update tank"));
  // A press there now finishes the fill.
  now += 1000; d.feed.set(2, 59); engine.set(10); d.draw();
  d.key(kNavSelect);
  assert(!d.ui.plan_held());
}

// The editor says "Saved." only when the head unit holds the value.
void saved_only_when_written() {
  FakeEngine engine;
  {
    Dial d(&engine); MemoryStore store; attach(d, &store);
    d.feed.set(1, 20); engine.set(10); now += 1000; d.dashboard();
    store.saves = 0;  // the accepted blend was saved; count from here
    store.next = methanol::SettingsStore::Saved::Failed;
    d.open(FuelMenu::Plan); d.press("Target blend"); d.turn(1); d.key(kNavSelect);
    assert(store.saves == 1 && same(d.ui.notice(), "Changed, but not saved on the head unit."));
    // Pressing the same value again: still not on the head unit, never "Saved."
    d.press("Target blend"); d.key(kNavSelect);
    assert(store.saves == 1 && same(d.ui.notice(), "Changed, but not saved on the head unit."));
    // Editor clicks don't write; the next change does.
    store.next = methanol::SettingsStore::Saved::Ok;
    d.press("Target blend"); d.turn(3);
    assert(store.saves == 1);
    d.key(kNavSelect);
    assert(store.saves == 2 && same(d.ui.notice(), "Saved."));
  }
  {
    MemoryStore store; store.unreadable = true;
    Dial d(&engine); attach(d, &store);
    d.feed.set(1, 20); engine.set(10); now += 1000;
    d.open(FuelMenu::Plan); d.press("Target blend"); d.turn(1); d.key(kNavSelect);
    assert(same(d.ui.notice(), "Changed for now. Saved settings could not be read."));
    d.press("Target blend"); d.key(kNavSelect);
    assert(store.saves == 0 && same(d.ui.notice(), "Changed for now. Saved settings could not be read."));
  }
}

// Fill done never applies a held plan that the current readings contradict,
// and inputs the plan depends on wait for the hold, so Fill done can't
// overwrite a correction. Normal fueling still holds right through.
void fill_done_checks_the_tank() {
  {
    FakeEngine engine; Dial d(&engine);
    d.feed.set(1, 20); engine.set(10); now += 1000;
    for (int i = 0; i < 4; ++i) d.ui.dashboard_event(kNavNext);
    (d.dashboard(), d.ui.dashboard_event(kNavSelect));
    assert(d.ui.plan_held());
    now += 1000; d.feed.set(2, 65); engine.set(10);  // more than the 60 L Tank size
    (d.dashboard(), d.ui.dashboard_event(kNavSelect));
    assert(d.ui.plan_held() && same(d.ui.notice(), "More fuel than Tank size: check Tank page."));
    assert(same(d.dashboard().footer, "Plan paused: check Tank size"));
    now += 1000; d.feed.set(3, 59); engine.set(10);
    (d.dashboard(), d.ui.dashboard_event(kNavSelect));
    assert(!d.ui.plan_held() && last_plan(d.dashboard()));
    settle(d, &engine);                              // 59 L has held 20 s: the fill counts
    assert(same(d.dashboard().reason, "Waiting for ethanol"));
  }
  {
    FakeEngine engine; Dial d(&engine);
    d.feed.set(1, 20); engine.set(10); now += 1000;
    d.open(FuelMenu::Tank); d.press("Fuel level");  // Manual
    d.press("Fuel in tank"); d.key(kNavSelect);
    d.open(FuelMenu::Plan); d.press("Start fueling: hold plan");
    assert(d.ui.plan_held());
    d.open(FuelMenu::Tank);
    const std::string level = d.value("Fuel in tank");
    d.press("Fuel in tank");
    assert(same(d.ui.notice(), "Cancel the held plan to change this.") && level == d.value("Fuel in tank"));
    d.press("Ethanol source");
    assert(same(d.ui.notice(), "Cancel the held plan to change this.") && !d.ui.model().prefs().ethanol_manual);
  }
}

// A reading that adds or removes a Plan row above the focus keeps the focus
// on the same action; a vanished action never hands its press to another.
void focus_stays_on_its_action() {
  FakeEngine engine; Dial d(&engine);
  me_prefs p = d.ui.model().prefs(); p.target = 40; assert(d.ui.model().update_prefs(p));
  d.feed.set(1, 32); engine.set(10); now += 1000;
  d.open(FuelMenu::Plan);
  const size_t start = d.row("Start fueling: hold plan");
  assert(start < d.page.item_count());
  for (size_t n = 0; n < 10 && d.page.focus != start; ++n) d.key(kNavNext);
  assert(d.page.focus == start);
  // Find a level at which the plan stops being ready (the Closest row appears).
  unsigned liters = 33, seq = 1;
  for (; liters <= 60; ++liters) {
    now += 1000; d.feed.set(++seq, liters); engine.set(10); d.draw();
    if (d.has("Use closest reachable blend") || !d.has("Start fueling: hold plan")) break;
  }
  assert(liters <= 60);
  Item item = {}; d.page.items->get(d.page.focus, item);
  assert(!same(item.text, "Use closest reachable blend"));
  d.key(kNavSelect);
  assert(d.ui.model().prefs().target == 40);
  printf("focus check: at %u L the focus went to \"%s\"\n", liters, item.text);
}

// What the car changes after a frame was drawn is noticed, so a reading that
// arrives just after the first draw is never left off the screen.
void redraw_after_late_reading() {
  FakeEngine engine; Dial d(&engine);
  engine.set(10); now += 1000;
  d.dashboard();
  assert(!d.ui.live_changed());
  d.feed.set(1, 30);  // arrives after the frame
  assert(d.ui.live_changed());
  assert(same(d.dashboard().remaining, "7.93 gal  (50%)") && !d.ui.live_changed());
}

// The dashboard's help names the right fix for each engine answer.
void engine_help_matches_the_answer() {
  using methanol::engine::Status;
  const struct { Status s; const char* what; const char* detail; const char* footer; } cases[] = {
    {Status::NoChannel, "Engine data off", "Allow it in NBT Manager", "Engine data not allowed in NBT Manager"},
    {Status::NotAllowed, "Ethanol refused", "Update NBT Manager", "Engine data needs NBT Manager 0.45 or later"},
    {Status::NoMhd, "No engine ethanol", "Set Manual on Tank page", "No engine ethanol: use Manual (Tank page)"},
    {Status::Unreadable, "Ethanol unreadable", "Set Manual on Tank page", "Engine ethanol unreadable: use Manual"},
    {Status::NoAnswer, "Waiting for ethanol", "Turn the ignition on", "Waiting for engine ethanol"},
  };
  for (const auto& c : cases) {
    FakeEngine engine; Dial d(&engine);
    d.feed.set(1, 20); engine.fail(c.s); now += 1000;
    const methanol::Dashboard x = d.dashboard();
    assert(same(x.reason, c.what) && same(x.reason_detail, c.detail) && same(x.footer, c.footer));
  }
}

// When there is nothing to add, the ADD FUEL panel says why instead of
// showing dashes; a ready plan shows the amounts.
void dashboard_no_plan_reason() {
  const auto reason = [](const methanol::Dashboard& x, const char* what, const char* detail) {
    return same(x.reason, what) && same(x.reason_detail, detail);
  };
  {
    FakeEngine e; Dial d(&e);
    d.feed.set(1, 20); e.set(10); now += 1000;
    methanol::Dashboard x = d.dashboard();
    assert(!x.reason && !x.reason_detail && !same(x.flex, "--"));
    me_prefs p = d.ui.model().prefs(); p.target = 90; assert(d.ui.model().update_prefs(p));
    x = d.dashboard();
    assert(reason(x, "Target out of reach", "Closest blend: Plan page"));
    d.capture_dashboard("dashboard-out-of-reach");
  }
  {
    FakeEngine e; Dial d(&e);
    d.feed.set(1, 60); e.set(10); now += 1000;
    assert(reason(d.dashboard(), "Tank is full", "Nothing to add"));
    d.capture_dashboard("reason-full");
  }
  {
    FakeEngine e; Dial d(&e);
    d.feed.set(1, 50); e.set(10); now += 1000;
    d.open(FuelMenu::Plan); d.press("Fill");
    assert(reason(d.dashboard(), "No room for this fill", "Lower Fill amount"));
    d.capture_dashboard("reason-no-room");
  }
  {
    FakeEngine e; Dial d(&e);
    d.feed.set(1, 20); e.fail(methanol::engine::Status::NoAnswer); now += 1000;
    assert(reason(d.dashboard(), "Waiting for ethanol", "Turn the ignition on"));
    d.capture_dashboard("dashboard-waiting");
    d.open(FuelMenu::Tank); d.press("Ethanol source");
    assert(reason(d.dashboard(), "Enter ethanol", "On the Tank page"));
    d.capture_dashboard("reason-ethanol-manual");
  }
  {
    FakeEngine e; Dial d(&e);
    e.set(10); now += 1000;
    assert(reason(d.dashboard(), "Waiting for fuel", "Level from the car"));
    d.capture_dashboard("reason-level");
    d.open(FuelMenu::Tank); d.press("Fuel level");
    assert(d.ui.model().prefs().level_manual);
    assert(reason(d.dashboard(), "Enter fuel in tank", "On the Tank page"));
    d.capture_dashboard("reason-level-manual");
    // With no reading to start from, the offered half tank is a guess: it has
    // to be turned to before it counts.
    d.press("Fuel in tank"); d.key(kNavSelect);
    assert(same(d.ui.notice(), "Turn to set the value first.") && d.ui.editing());
    assert(same(d.dashboard().reason, "Enter fuel in tank"));
    d.turn(1); d.key(kNavSelect);
    assert(!d.dashboard().reason);
  }
}

// 2 and 7: a file that can't be read now is never overwritten, and a change
// that isn't saved says so where it was made.
void unreadable_settings_are_kept() {
  MemoryStore store;
  {
    Dial d; d.feed.set(1, 30); attach(d, &store);
    d.open(FuelMenu::Plan); d.press("Target blend"); d.turn(5); d.key(kNavSelect);
    assert(store.saves == 1);
  }
  const std::vector<unsigned char> kept = store.bytes;
  store.unreadable = true;
  {
    Dial d; d.feed.set(1, 30); attach(d, &store);
    assert(!d.ui.restored());
    d.open(FuelMenu::Plan); d.press("Target blend"); d.turn(-5); d.key(kNavSelect);
    assert(store.saves == 1 && store.bytes == kept);
    assert(same(d.ui.notice(), "Changed for now. Saved settings could not be read."));
    d.open(FuelMenu::Display);
    assert(d.has("Electric Blue"));
  }
  store.unreadable = false;
  {
    Dial d; d.feed.set(1, 30); attach(d, &store);
    d.open(FuelMenu::Plan);
    assert(d.ui.restored() && same(d.value("Target blend"), "E45"));
    store.next = MemoryStore::Saved::Failed;
    d.press("Target blend"); d.turn(1); d.key(kNavSelect);
    assert(same(d.ui.notice(), "Changed, but not saved on the head unit."));
    store.next = MemoryStore::Saved::Uncertain;
    d.press("Target blend"); d.turn(1); d.key(kNavSelect);
    assert(same(d.ui.notice(), "Changed; head unit didn't confirm the save."));
    store.next = MemoryStore::Saved::Ok;
    d.press("Target blend"); d.turn(1); d.key(kNavSelect);
    assert(same(d.ui.notice(), "Saved."));
  }
}

// 3: pressing a volume without turning keeps it exactly; a new tank size
// keeps a hand-entered Fuel in tank that still fits.
void volumes_keep_their_value() {
  Dial d; d.feed.set(1, 30);
  me_prefs p = d.ui.model().prefs(); p.level_manual = 1; assert(d.ui.model().update_prefs(p));
  assert(me_manual(&d.ui.model().state, 0, 30.0));
  d.open(FuelMenu::Tank);
  assert(same(d.value("Tank size"), "15.85 gal"));
  d.press("Tank size"); d.key(kNavSelect);
  assert(d.ui.model().prefs().capacity == 60.0);
  assert(d.ui.model().state.manual_remaining_set && d.ui.model().state.manual_remaining == 30.0);
  d.press("Tank size"); d.turn(1);
  assert(same(d.value("Tank size"), "15.90 gal"));
  d.key(kNavBack);
  d.press("Tank size"); d.turn(-1);
  assert(same(d.value("Tank size"), "15.80 gal"));
  d.key(kNavSelect);
  assert(d.ui.model().prefs().capacity < 60.0 && d.ui.model().state.manual_remaining == 30.0);
  assert(d.ui.model().state.manual_remaining_set);
}

// 5 and 6: the closest blend when no whole E% is in reach, and the footer
// names automatic readings even when no plan is ready.
void closest_and_footer() {
  {
    Dial d; d.feed.set(1, 30);
    me_prefs p = d.ui.model().prefs(); p.level_manual = 1; p.target = 40; assert(d.ui.model().update_prefs(p));
    assert(me_manual(&d.ui.model().state, 1, 10.3) && me_manual(&d.ui.model().state, 0, 59.6));
    d.open(FuelMenu::Plan);
    assert(d.has("Use closest reachable blend"));
    d.press("Use closest reachable blend");
    assert(same(d.ui.notice(), "Target set to the closest reachable blend."));
    assert(d.ui.model().prefs().target > 10.7 && d.ui.model().prefs().target < 10.74);
    const me_view v = d.ui.model().view(now);
    assert(v.phase == ME_READY || v.phase == ME_ALREADY_IN_BAND);
  }
  {
    FakeEngine engine;
    Dial d(&engine);
    d.feed.set(1, 58); engine.set(10); now += 1000;
    me_prefs p = d.ui.model().prefs(); p.target = 85; assert(d.ui.model().update_prefs(p));
    d.open(FuelMenu::Plan);
    assert(d.ui.model().view(now).phase == ME_IMPOSSIBLE);
    assert(same(d.dashboard().footer, "Ethanol from engine, fuel level from car"));
  }
}

void engine_ethanol() {
  FakeEngine engine;
  Dial d(&engine);
  d.feed.set(1, 30);
  d.open(FuelMenu::Tank);
  // Auto by default, waiting for the first answer.
  assert(same(d.value("Ethanol source"), "Auto (from engine)"));
  assert(same(d.value("Ethanol in tank"), "Waiting for engine"));
  assert(d.ui.ethanol() == FuelMenu::Ethanol::Waiting);
  d.capture("tank-engine-waiting");
  engine.set(10); now += 1000;
  d.open(FuelMenu::Tank);
  assert(d.ui.ethanol() == FuelMenu::Ethanol::Ready && same(d.value("Ethanol in tank"), "E10"));
  d.capture("tank-engine");
  methanol::Dashboard dash = d.dashboard();
  assert(same(dash.ethanol, "E10") && same(dash.footer, "Ethanol from engine, fuel level from car"));
  d.capture_dashboard("dashboard-engine");
  // Pressing the read-only value says how to type one.
  d.press("Ethanol in tank");
  assert(same(d.value("Ethanol in tank"), "E10"));
  // A new value redraws; the same value, refreshed, does not.
  const uint64_t key = d.ui.live_key();
  for (int i = 0; i < 5; ++i) { now += 1000; engine.set(10); assert(d.ui.live_key() == key); }
  now += 1000; engine.set(30);
  assert(d.ui.live_key() != key);
  d.open(FuelMenu::Tank);
  assert(same(d.value("Ethanol in tank"), "E30"));
  // No new answer for 6.5 s: the value is dropped, not kept forever.
  for (int i = 0; i < 6; ++i) { now += 1000; d.ui.live_key(); }
  assert(d.ui.ethanol() == FuelMenu::Ethanol::Ready);
  now += 1000; d.ui.live_key();
  assert(d.ui.ethanol() == FuelMenu::Ethanol::Waiting);
  // Why there is no value.
  const struct { methanol::engine::Status st; FuelMenu::Ethanol e; const char* shown; } why[] = {
    {methanol::engine::Status::NoMhd, FuelMenu::Ethanol::NoMhd, "No engine reading"},
    {methanol::engine::Status::NotAllowed, FuelMenu::Ethanol::NotAllowed, "Update NBT Manager"},
    {methanol::engine::Status::NoChannel, FuelMenu::Ethanol::NoAccess, "No engine data"},
    {methanol::engine::Status::NoAnswer, FuelMenu::Ethanol::NoAnswer, "No answer"},
    {methanol::engine::Status::Unreadable, FuelMenu::Ethanol::Unreadable, "Unreadable"},
  };
  for (const auto& w : why) {
    now += 1000; engine.fail(w.st);
    d.open(FuelMenu::Tank);
    assert(d.ui.ethanol() == w.e && same(d.value("Ethanol in tank"), w.shown));
    if (w.e == FuelMenu::Ethanol::NoMhd) d.capture("tank-engine-no-mhd");
  }
  // Manual: typed, kept while Auto is used, and back when Manual is picked again.
  now += 1000; engine.set(12);
  d.press("Ethanol source");
  assert(same(d.value("Ethanol source"), "Manual") && same(d.value("Ethanol in tank"), "Not entered"));
  d.press("Ethanol in tank"); d.turn(10); d.key(kNavSelect);
  assert(same(d.value("Ethanol in tank"), "E20"));
  const int asked = engine.asks;
  for (int i = 0; i < 5; ++i) { now += 1000; d.ui.live_key(); }
  assert(engine.asks == asked);  // the engine is not read for Manual
  d.press("Ethanol source");
  now += 1000; engine.set(12); d.draw();
  assert(same(d.value("Ethanol source"), "Auto (from engine)") && same(d.value("Ethanol in tank"), "E12"));
  d.press("Ethanol source");
  assert(same(d.value("Ethanol in tank"), "E20"));
}

void engine_ethanol_settings() {
  MemoryStore store;
  {
    FakeEngine engine; Dial d(&engine); d.feed.set(1, 30);
    attach(d, &store);
    d.open(FuelMenu::Tank);
    d.press("Ethanol source");
    d.press("Ethanol in tank"); d.turn(5); d.key(kNavSelect);
    assert(same(d.value("Ethanol in tank"), "E15") && !memcmp(store.bytes.data(), "MEWF", 4));
  }
  {
    // MEW3: Manual was picked, and is kept.
    FakeEngine engine; Dial d(&engine); d.feed.set(1, 30);
    attach(d, &store);
    d.open(FuelMenu::Tank);
    assert(same(d.value("Ethanol source"), "Manual") && same(d.value("Ethanol in tank"), "E15"));
    // Auto, then a new launch: Auto, with E15 kept for Manual.
    d.press("Ethanol source");
    assert(same(d.value("Ethanol source"), "Auto (from engine)"));
  }
  {
    FakeEngine engine; Dial d(&engine); d.feed.set(1, 30);
    attach(d, &store);
    d.open(FuelMenu::Tank);
    assert(same(d.value("Ethanol source"), "Auto (from engine)"));
    d.press("Ethanol source");
    assert(same(d.value("Ethanol in tank"), "E15"));
  }
  {
    // A beta.3/beta.4 record (MEW2): Manual was forced, not picked. Auto, with
    // the entered ethanol kept for Manual.
    MemoryStore old;
    methanol::Workspace w;
    me_context(&w.state, 1, 1, 0, now);
    me_prefs p = w.prefs(); p.capacity = 60; p.ethanol_manual = 1; assert(w.update_prefs(p));
    assert(me_manual(&w.state, 1, 25));
    old.bytes.resize(methanol::Workspace::PreferenceBytes);
    assert(w.encode(old.bytes.data(), unsigned(old.bytes.size())));
    old.bytes.resize(methanol::Workspace::Mew3Bytes);  // the MEW2/MEW3 layout ends before the fueling state
    memcpy(old.bytes.data(), "MEW2", 4);
    const size_t n = old.bytes.size() - 4;
    const uint32_t sum = record_sum(old.bytes.data(), n);
    for (unsigned i = 0; i < 4; ++i) old.bytes[n + i] = (unsigned char)(sum >> (i * 8));
    FakeEngine engine; Dial d(&engine); d.feed.set(1, 30);
    attach(d, &old);
    assert(d.ui.restored());
    d.open(FuelMenu::Tank);
    assert(same(d.value("Ethanol source"), "Auto (from engine)"));
    d.press("Ethanol source");
    assert(same(d.value("Ethanol in tank"), "E25"));
    // Without an engine feed (module and desktop builds) the record means Manual.
    Dial m; attach(m, &old);
    m.open(FuelMenu::Tank);
    assert(!m.has("Ethanol source") && same(m.value("Ethanol in tank"), "E25"));
  }
  {
    // Done fueling with Auto ethanol: the engine reports the blend, and
    // Manual keeps the last number entered by hand (not the planned E40).
    FakeEngine engine; Dial d(&engine); d.feed.set(1, 30);
    engine.set(10); now += 1000;
    d.open(FuelMenu::Tank);
    d.press("Ethanol source");                        // Manual
    d.press("Ethanol in tank"); d.turn(5); d.key(kNavSelect);
    assert(same(d.value("Ethanol in tank"), "E15"));
    d.press("Ethanol source");                        // back to Auto
    drive(d, engine, 10, 31000);                      // the engine's blend counts once it has held
    d.open(FuelMenu::Plan);
    d.press("Done fueling: update tank");
    d.feed.set(2, 60); now += 1000; engine.set(10); d.draw();  // the car confirms the fill
    d.open(FuelMenu::Tank);
    d.press("Ethanol source");
    assert(same(d.value("Ethanol in tank"), "E15"));
  }
}


// Drive with the engine reading `e` for `ms`, refreshing once a second.

// The driver's own target buttons and the tune's max blend.
void buttons_and_max_blend() {
  MemoryStore store;
  FakeEngine engine; Dial d(&engine); attach(d, &store);
  d.feed.set(1, 20); engine.set(10); now += 1000;
  d.open(FuelMenu::Display);
  d.press("Target button 1"); d.turn(5); d.key(kNavSelect);         // E30 -> E35
  assert(same(d.value("Target button 1"), "E35") && same(d.dashboard().buttons[0], "E35"));
  (d.dashboard(), d.ui.dashboard_event(kNavSelect));                                // the first button
  assert(same(d.dashboard().target, "E35"));
  // Max blend E45: E50 and E60 are refused, and the target can't go above it.
  d.open(FuelMenu::Tank);
  assert(same(d.value("Max blend (tune)"), "No limit"));
  d.press("Max blend (tune)"); d.turn(-55); d.key(kNavSelect);
  assert(same(d.value("Max blend (tune)"), "E45"));
  for (int i = 0; i < 2; ++i) d.ui.dashboard_event(kNavNext);      // E50
  (d.dashboard(), d.ui.dashboard_event(kNavSelect));
  assert(same(d.dashboard().target, "E35") && same(d.dashboard().footer, "E50 is above Max blend E45 (Tank page)"));
  d.open(FuelMenu::Plan);
  d.press("Target blend"); d.turn(30); d.key(kNavSelect);
  assert(same(d.value("Target blend"), "E45"));
  d.open(FuelMenu::Tank);
  d.press("Max blend (tune)"); d.turn(-5); d.key(kNavSelect);       // E40: the target follows it down
  d.open(FuelMenu::Plan);
  assert(same(d.value("Target blend"), "E40"));
  // Kept across a restart.
  FakeEngine e2; Dial r(&e2); attach(r, &store);
  now += 1000; r.feed.set(1, 20); e2.set(10);
  assert(same(r.dashboard().buttons[0], "E35") && r.ui.extras().max_blend == 40 && same(r.dashboard().target, "E40"));
  r.capture_dashboard("dashboard-own-buttons");
  r.open(FuelMenu::Tank); r.capture("tank-max-blend");
  r.open(FuelMenu::Display); for (int i = 0; i < 6; ++i) r.key(kNavNext); r.capture("display-buttons");
}

// Three pump stations: each keeps its own blends.
void pump_stations() {
  MemoryStore store;
  Dial d; attach(d, &store);
  d.open(FuelMenu::Pumps);
  assert(same(d.value("Pump station"), "Station 1 of 3"));
  d.press("Flex fuel pump"); d.turn(10); d.key(kNavSelect);         // station 1: E85
  d.press("Pump station");
  assert(same(d.value("Pump station"), "Station 2 of 3") && same(d.value("Flex fuel pump"), "E75"));
  d.press("Flex fuel pump"); d.turn(5); d.key(kNavSelect);          // station 2: E80
  d.press("Pump station"); d.press("Pump station");                 // 3, then back to 1
  assert(same(d.value("Pump station"), "Station 1 of 3") && same(d.value("Flex fuel pump"), "E85"));
  d.press("Pump station");
  assert(same(d.value("Flex fuel pump"), "E80"));
  Dial r; attach(r, &store);
  r.open(FuelMenu::Pumps);
  assert(same(r.value("Pump station"), "Station 2 of 3") && same(r.value("Flex fuel pump"), "E80"));
  r.press("Pump station"); r.press("Pump station");
  assert(same(r.value("Flex fuel pump"), "E85"));
}

// Every page fits at each screen size (capture and capture_dashboard run the
// check): the page list, each page scrolled to its last row, an open editor,
// and the dashboard in both units. Other tests cover the many states.
void every_page_fits_each_screen() {
  static const char* const names[][2] = {{"fit-plan", "fit-plan-end"}, {"fit-tank", "fit-tank-end"},
      {"fit-pumps", "fit-pumps-end"}, {"fit-display", "fit-display-end"}, {"fit-history", "fit-history-end"}};
  static const FuelMenu::Screen pages[] = {FuelMenu::Plan, FuelMenu::Tank, FuelMenu::Pumps,
                                           FuelMenu::Display, FuelMenu::History};
  for (int liters = 0; liters < 2; ++liters) {
    Dial d;
    d.feed.set(1, 20); now += 1000;
    if (liters) { d.open(FuelMenu::Tank); d.press("Units"); assert(same(d.value("Units"), "Liters")); }
    d.ui.open(); d.draw(); d.capture(liters ? "fit-page-list-l" : "fit-page-list");
    for (int i = 0; i < 5; ++i) {
      d.open(pages[i]); d.capture(names[i][0]);
      // Every focus position, until the focus wraps back to where it began
      // (review gate 4: item_count() steps wrap to the start, not the end).
      const size_t start = d.page.focus;
      size_t visited = 1, last = start;
      for (d.key(kNavNext); d.page.focus != start; d.key(kNavNext)) {
        assert(d.page.focus != last && ++visited <= d.page.item_count());  // it moves, and ends
        last = d.page.focus;
        d.capture(names[i][1]);
      }
      assert(visited > 1 || d.page.item_count() <= 1);
    }
    d.open(FuelMenu::Plan); d.press("Target blend"); d.capture("fit-editing");
    d.key(kNavBack);
    d.capture_dashboard(liters ? "fit-dashboard-l" : "fit-dashboard");
  }
}

// F8: every message the dashboard footer can show fits it at each screen
// size (the late ones after a fill, a restart or a save, too), and the
// error and adjusted states have scenes of their own on the pages and the
// dashboard. A new footer message belongs in this list.
void review_f8_messages_fit_each_screen() {
  static const char* const footer[] = {
      // after a fill, a restart or a save
      "Confirm Tank size and Max blend (Tank page).", "Confirm Tank size, Max blend: save unusable.",
      "Changed; head unit didn't confirm the save.", "Changed, but not saved on the head unit.",
      "More fuel than Tank size: check Tank page.", "Plan paused: waiting for the fuel level", "Plan paused: check Tank size",
      "The car reports more fuel: wait for it to settle.", "Last fill's level still settling: wait a moment.",
      "More fuel reported: waiting for it to settle.", "Waiting for new fuel level, or set Manual",
      "Enter Fuel in tank after the fill", "Enter Ethanol in tank after the fill", "Pumped as shown? Yes, or No on Plan page",
      "Amounts changed: check and press again.", "Fuel reported: press again if none went in.",
      "Waiting for the new blend from the engine", "Waiting for a steady E% from the engine", "Fill didn't match the plan: check ethanol",
      "Fuel added since: waiting for ethanol.", "Level matched the plan: pumped as shown?",
      "Fill measured: waiting for new ethanol.", "Fuel went in before Cancel: check ethanol",
      "Fill done. Waiting for the new fuel level.", "Last plan: waiting for new fuel level",
      "Fuel level just changed. Press again.", "Plan held. Press Fill done after fueling.",
      "Saved plan is above Max blend: released.", "Fuel level rose: wait for it to settle.",
      "Level unconfirmed: wait 5 min or set Manual.", "Saved plan released: can't pump as shown.",
      "Saved plan released: pump blends unknown.", "Tank set to the plan (too small to gauge).",
      "Tank updated to the planned blend.", "Fill done = pumped as shown: estimated E85.",
      "Enter Ethanol in tank: used before the fill.", "Fuel used before the fill: wait for ethanol.",
      "Fuel used since the fill: enter Ethanol in tank.", "Enter Ethanol in tank: fuel level rose.",
      "Enter Ethanol in tank: level rose while off.", "Enter Ethanol in tank: amounts unknown.",
      "Less fuel than the plan: enter Ethanol in tank.", "More fuel than the plan: enter Ethanol in tank.",
      "Less fuel than the plan: waiting for ethanol.", "More fuel than the plan: waiting for ethanol.",
      "The car reported more fuel: enter Fuel in tank.", "No fuel added: planning from the tank as it is.",
      "Confirm both pump blends (Pump fuel page).", "Confirm Gasoline pump (Pump fuel page).",
      "Confirm Flex fuel pump (Pump fuel page).", "Not MHD's ethanol: set Manual (Tank page).",
      "Station 2: confirm both pump blends.",
      "Confirm Tank size (Tank page).", "Confirm Max blend (Tank page).", "Page changed: check and press again.",
      "Fill not checked: E% source changed.",
      "Enter the pumped amounts again: Plan page.", "Corrected: add these amounts, then Fill done",
      "Corrected: nothing more to add, press Fill done", "Fuel entered: press Fill done, or correct to 0.",
      "Button changed: check and press again.", "Plan held: press Fill done first.", "No plan to hold yet.",
      "E100 is above Max blend E99 (Tank page)", "Engine E100, planned E100: see Pump fuel",
      "Blend check: planned E100, engine E100",
      // errors
      "Engine data not allowed in NBT Manager", "Engine data needs NBT Manager 0.45 or later",
      "No engine ethanol: use Manual (Tank page)", "Engine ethanol unreadable: use Manual",
      "Ethanol from engine, fuel level from car", "Engine's own ethanol, not MHD's: check it"};
  for (const char* m : footer) {
    methanol::Dashboard d("--", "--", "--", "--", "--", "--", "--", 0, -1, true); d.footer = m;
    Custom custom = {methanol::draw_dashboard, NULL, &d, 1};
    Page dash; dash.custom = &custom; dash.backdrop = kBackdropDim;
    check_fit(dash, m);
  }
  // Errors: the car's level and the engine's reading, on the Tank and Plan
  // pages and the dashboard.
  {
    FakeEngine engine; Dial d(&engine);
    d.feed.on = false; now += 1000; engine.set(10);
    d.open(FuelMenu::Tank); d.capture("fit-level-off"); d.open(FuelMenu::Plan); d.capture("fit-level-off-plan");
    d.capture_dashboard("fit-level-off-dash");
    d.feed.on = true; d.feed.seq = 2; d.feed.text = "{\"fuel\":{}}"; now += 1000; d.draw();
    d.open(FuelMenu::Tank); d.capture("fit-level-unreadable"); d.capture_dashboard("fit-level-unreadable-dash");
    d.feed.set(3, 70); now += 1000; d.draw();
    d.open(FuelMenu::Tank); d.capture("fit-level-high"); d.open(FuelMenu::Plan); d.capture("fit-level-high-plan");
    d.capture_dashboard("fit-level-high-dash");
    d.feed.set(4, 20); now += 1000;
    static const methanol::engine::Status errors[] = {
        methanol::engine::Status::NoChannel, methanol::engine::Status::NotAllowed, methanol::engine::Status::NoMhd,
        methanol::engine::Status::NoAnswer, methanol::engine::Status::Busy, methanol::engine::Status::Unreadable};
    for (methanol::engine::Status e : errors) {
      for (int i = 0; i < 4; ++i) { engine.fail(e); now += 3000; d.dashboard(); }
      d.open(FuelMenu::Tank); d.capture("fit-engine-error"); d.open(FuelMenu::Plan); d.capture("fit-engine-error-plan");
      d.capture_dashboard("fit-engine-error-dash");
    }
  }
  // Adjusted: the plan's blend differs from the target (Planned E..).
  {
    FakeEngine engine; Dial d(&engine);
    d.feed.set(1, 55); engine.set(10); now += 1000; d.dashboard();
    // 55 L of E10 in a 60 L tank reaches E15.4 at most: E16 within 1 plans E15.4.
    d.open(FuelMenu::Plan); d.press("Tolerance"); d.turn(1); d.key(kNavSelect);
    d.press("Target blend"); d.turn(-24); d.key(kNavSelect);
    now += 1000; engine.set(10); d.dashboard();
    assert(d.dashboard().planned);
    d.capture("fit-adjusted-plan"); d.capture_dashboard("fit-adjusted-dash");
  }
}

// A real fill: progress while fueling, then History and the blend check.
void history_and_blend_check() {
  MemoryStore store;
  FakeEngine engine; Dial d(&engine); attach(d, &store);
  d.feed.set(1, 20); engine.set(10); now += 1000;
  for (int i = 0; i < 4; ++i) d.ui.dashboard_event(kNavNext);
  (d.dashboard(), d.ui.dashboard_event(kNavSelect)); assert(d.ui.plan_held());        // E40, full tank: 40 L to add
  now += 2000; d.feed.set(2, 30); engine.set(10);
  assert(same(d.dashboard().info, "Added 2.6 of 10.6 gal  |  Full tank"));
  d.capture_dashboard("dashboard-fill-progress");
  now += 2000; d.feed.set(3, 60); engine.set(10); d.dashboard();
  now += 2000; engine.set(10);
  (d.dashboard(), d.ui.dashboard_event(kNavSelect)); assert(!d.ui.plan_held());       // Fill done
  settle(d, &engine);                                                 // 60 L has held 20 s
  d.open(FuelMenu::History);
  assert(same(d.value("E40 plan:  7.3 flex + 3.3 gas gal"), "Checking"));
  // The drive: the engine reads the new fuel, then holds steady for 2 minutes.
  // Restart halfway: the check carries on.
  drive(d, engine, 30, 5000);
  FakeEngine e2; Dial r(&e2); attach(r, &store);
  now += 1000; r.feed.set(1, 60); e2.set(37);
  assert(r.ui.extras().check == 2);
  drive(r, e2, 37, 60000);
  assert(r.ui.extras().check == 2);                                   // not steady for 2 min yet
  drive(r, e2, 37, 61000);
  assert(r.ui.extras().check == 0 && same(r.dashboard().footer, "Engine E37, planned E40: see Pump fuel"));
  r.capture_dashboard("dashboard-blend-check");
  r.open(FuelMenu::History);
  r.capture("history");
  assert(same(r.value("E40 plan:  7.3 flex + 3.3 gas gal"), "Engine E37"));
  // The flex pump that explains E37: E69, not E75.
  r.open(FuelMenu::Pumps);
  assert(r.has("Pumped as planned? Flex E69"));
  r.capture("pump-suggest");
  r.press("Pumped as planned? Flex E69");
  assert(same(r.value("Flex fuel pump"), "E69") && !r.has("Pumped as planned? Flex E69") && r.ui.extras().suggest_flex < 0);
  // A press on the dashboard clears the check message; History keeps it.
  r.ui.dashboard_event(kNavNext);
  assert(!same(r.dashboard().footer, "Engine E37, planned E40: see Pump fuel"));
}

// No fuel went in (Start and Done by mistake, then a drive): nothing is recorded.
void no_fuel_no_history() {
  FakeEngine engine; Dial d(&engine); fill_at_20(d, engine, 20);
  now += 60000; d.feed.set(3, 19); engine.set(10); d.dashboard();
  settle(d, &engine);
  assert(d.ui.extras().check == 1);  // a lower level alone says nothing: still waiting
  (d.dashboard(), d.ui.dashboard_event(kNavSelect));  // No fuel
  d.open(FuelMenu::History);
  assert(d.has("No fills yet. Each Fill done is listed here.") || !d.has("Checking"));
  assert(d.ui.extras().check == 0 && d.ui.model().prefs().history_count == 0);
}

// Settings from beta.13 (MEW4) load: default buttons and max blend, and
// station 1 is the pumps in use.
void mew4_settings_load() {
  MemoryStore old;
  { Dial d; attach(d, &old); d.open(FuelMenu::Pumps); d.press("Flex fuel pump"); d.turn(10); d.key(kNavSelect); }
  methanol::Workspace w; assert(w.decode(old.bytes.data(), unsigned(old.bytes.size())));
  std::vector<unsigned char> m4(methanol::Workspace::Mew4Bytes);
  memcpy(m4.data(), old.bytes.data(), m4.size() - 4);
  memcpy(m4.data(), "MEW4", 4);
  uint32_t h = 2166136261u;
  for (size_t i = 0; i < m4.size() - 4; ++i) { h ^= m4[i]; h *= 16777619u; }
  for (unsigned i = 0; i < 4; ++i) m4[m4.size() - 4 + i] = (unsigned char)(h >> (i * 8));
  MemoryStore store; store.bytes = m4;
  Dial r; attach(r, &store);
  assert(r.ui.restored());
  r.open(FuelMenu::Pumps);
  assert(same(r.value("Pump station"), "Station 1 of 3") && same(r.value("Flex fuel pump"), "E85"));
  assert(same(r.dashboard().buttons[3], "E60") && r.ui.extras().max_blend == 100);
}

// Another pump station after Fill done: the last plan (made for the old
// pumps) goes; after No fuel added, a recipe for the new pumps takes its place.
void station_switch_replans() {
  FakeEngine engine; Dial d(&engine);
  d.open(FuelMenu::Pumps); d.press("Pump station"); d.press("Flex fuel pump"); d.turn(20); d.key(kNavSelect);
  d.press("Pump station"); d.press("Pump station");                   // back to station 1 (E75)
  assert(same(d.value("Flex fuel pump"), "E75"));
  fill_at_20(d, engine, 20);                                          // Start and Done, no fuel added
  methanol::Dashboard x = d.dashboard();
  assert(last_plan(x) && same(x.flex, "7.32 gal"));
  d.open(FuelMenu::Pumps); d.press("Pump station");                   // station 2: E95
  assert(same(d.value("Flex fuel pump"), "E95"));
  x = d.dashboard();
  assert(!last_plan(x) && same(x.flex_label, "FLEX FUEL   E95") && same(x.reason, "Waiting for fuel"));
  assert(d.ui.preset_focus() == 4 && same(x.fuel_button, "No fuel"));
  (d.dashboard(), d.ui.dashboard_event(kNavSelect));                                   // No fuel added
  x = d.dashboard();
  assert(!x.reason && !same(x.flex, "7.32 gal") && !same(x.flex, "--"));
  const std::string flex = x.flex;
  (d.dashboard(), d.ui.dashboard_event(kNavSelect));                                   // Start fill holds the E95 recipe
  x = d.dashboard();
  assert(d.ui.plan_held() && flex == x.flex);
  // Back to the same pumps changes nothing.
  (d.dashboard(), d.ui.dashboard_event(kNavSelect));
}

// Start and Done by mistake while an earlier fill is being checked: no fuel
// went in, so that check carries on and finishes.
void check_survives_mistaken_done() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(10); now += 1000;
  for (int i = 0; i < 4; ++i) d.ui.dashboard_event(kNavNext);
  (d.dashboard(), d.ui.dashboard_event(kNavSelect));
  now += 2000; d.feed.set(2, 60); engine.set(10); d.dashboard();
  now += 2000; engine.set(10); (d.dashboard(), d.ui.dashboard_event(kNavSelect));       // a real fill to E40
  settle(d, &engine);                                                  // 60 L has held 20 s
  now += 1000; d.feed.set(3, 35);                                      // driven: fuel used
  drive(d, engine, 40, 31000);                                         // the new blend has held
  assert(d.ui.extras().check == 2);
  (d.dashboard(), d.ui.dashboard_event(kNavSelect)); assert(d.ui.plan_held());          // Start fill by mistake
  now += 1500; engine.set(40); d.dashboard();
  (d.dashboard(), d.ui.dashboard_event(kNavSelect)); assert(!d.ui.plan_held());         // Fill done by mistake
  now += 30000; d.feed.set(4, 32); engine.set(37); d.dashboard();      // driving on: no fuel went in
  assert(d.ui.extras().check == 1 && d.ui.extras().prev_valid);        // set aside until the fill is known
  settle(d, &engine);
  assert(d.ui.extras().check == 1);                                    // a lower level alone proves nothing
  (d.dashboard(), d.ui.dashboard_event(kNavSelect));                                    // No fuel
  assert(d.ui.extras().check == 2);
  for (int i = 0; i < 130; ++i) { now += 1000; engine.set(37); d.dashboard(); }
  assert(d.ui.extras().check == 0 && d.ui.model().prefs().history_count == 1);
  d.open(FuelMenu::History);
  assert(same(d.value("E40 plan:  7.3 flex + 3.3 gas gal"), "Engine E37"));
}
// ---- Review of 0.4.0-beta.2 ---------------------------------------------

static void set_tolerance(Dial& d, unsigned tol) {
  me_prefs p = d.ui.model().prefs(); p.tolerance = tol; assert(d.ui.model().update_prefs(p));
}
static void set_max_blend(Dial& d, int from_no_limit) {
  d.open(FuelMenu::Tank); d.press("Max blend (tune)"); d.turn(from_no_limit); d.key(kNavSelect);
  assert(!d.ui.editing());
}
// A real fill to E40 at station 1 (20 L E10 -> 60 L), counted and checking.
static void real_fill(Dial& d, FakeEngine& engine) {
  d.feed.set(1, 20); engine.set(10); now += 1000;
  for (int i = 0; i < 4; ++i) d.ui.dashboard_event(kNavNext);
  (d.dashboard(), d.ui.dashboard_event(kNavSelect)); assert(d.ui.plan_held());
  now += 2000; d.feed.set(2, 60); engine.set(10); d.dashboard();
  now += 2000; engine.set(10);
  (d.dashboard(), d.ui.dashboard_event(kNavSelect)); assert(!d.ui.plan_held());
  settle(d, &engine);
  assert(d.ui.extras().check == 2);
}

// 1. Max blend caps the blend a plan ends at, Tolerance included.
void max_blend_is_a_hard_cap() {
  {  // Full tank: everything in reach (E42.5 and up) is above Max E40
    FakeEngine engine; Dial d(&engine);
    d.feed.set(1, 30); engine.set(75); now += 1000;
    set_tolerance(d, 3);
    set_max_blend(d, -60);
    assert(d.ui.extras().max_blend == 40 && d.ui.model().prefs().target == 40);
    now += 100; d.feed.set(2, 30); engine.set(75);                  // fresh readings after the turns
    methanol::Dashboard x = d.dashboard();
    assert(same(x.reason, "Above Max blend") && same(x.flex, "--"));
    d.capture_dashboard("dashboard-above-max");
    d.open(FuelMenu::Plan);
    assert(!d.has("Start fueling: hold plan"));
    d.ui.dashboard_event(kNavNext); d.ui.dashboard_event(kNavNext);
    d.ui.dashboard_event(kNavNext); d.ui.dashboard_event(kNavNext);
    (d.dashboard(), d.ui.dashboard_event(kNavSelect));
    assert(!d.ui.plan_held());
  }
  {  // Minimum fill: lowered into E37..E40, not to the E43 edge of the band
    FakeEngine engine; Dial d(&engine);
    d.feed.set(1, 20); engine.set(50); now += 1000;
    set_tolerance(d, 3);
    set_max_blend(d, -60);
    d.open(FuelMenu::Plan); d.press("Fill"); d.press("Fill");       // Minimum
    assert(same(d.value("Fill"), "Minimum for target"));
    now += 100; d.feed.set(2, 20); engine.set(50); d.draw();
    d.press("Start fueling: hold plan"); assert(d.ui.plan_held());
    const double final_l = d.ui.held_final_liters();
    // 20 L of E50 plus gasoline E10 to E40: 26.67 L (to E43 it would be 24.24 L).
    assert(final_l > 26.6 && final_l < 26.7);
  }
}

// 3. A pump suggestion belongs to the station the checked fill used.
void suggestion_stays_with_its_station() {
  MemoryStore store;
  FakeEngine engine; Dial d(&engine); attach(d, &store);
  real_fill(d, engine);
  drive(d, engine, 37, 125000);
  assert(d.ui.extras().check == 0 && d.ui.extras().suggest_flex == 69);
  d.open(FuelMenu::Pumps);
  d.press("Pump station");                                            // station 2
  assert(same(d.value("Pump station"), "Station 2 of 3") && same(d.value("Flex fuel pump"), "E75"));
  assert(d.has("As planned? Station 1 flex E69"));
  d.press("As planned? Station 1 flex E69");
  assert(same(d.value("Flex fuel pump"), "E75"));                     // station 2 unchanged
  assert(same(d.ui.notice(), "Station 1 flex fuel set to E69."));
  d.press("Pump station"); d.press("Pump station");                   // 3, then 1
  assert(same(d.value("Pump station"), "Station 1 of 3") && same(d.value("Flex fuel pump"), "E69"));
  // Pumps edited since the fill: the suggestion no longer applies.
  FakeEngine e2; Dial o(&e2);
  real_fill(o, e2);
  drive(o, e2, 37, 125000);
  o.open(FuelMenu::Pumps);
  assert(o.has("Pumped as planned? Flex E69"));
  o.press("Flex fuel pump"); o.turn(5); o.key(kNavSelect);           // E80 by hand
  assert(!o.has("Pumped as planned? Flex E69") && same(o.value("Flex fuel pump"), "E80"));
}

// 4. An estimate no flex pump can explain offers nothing, and only a
// continuous run of fresh engine answers counts as steady.
void blend_check_estimates_are_sound() {
  {
    FakeEngine engine; Dial d(&engine);
    real_fill(d, engine);
    drive(d, engine, 5, 305000);                                      // E5: below both pumps' mix
    assert(d.ui.extras().check == 0 && d.ui.extras().suggest_flex < 0);
    d.open(FuelMenu::Pumps);
    assert(!d.has("Pumped as planned? Flex E11") && !d.has("Use E11 for flex fuel"));
    d.open(FuelMenu::History);
    assert(same(d.value("E40 plan:  7.3 flex + 3.3 gas gal"), "Engine E5"));
  }
  {
    FakeEngine engine; Dial d(&engine);
    real_fill(d, engine);
    now += 1000; engine.set(37); d.dashboard();
    now += 121000; engine.set(37); d.dashboard();                     // no answers in between
    assert(d.ui.extras().check == 2);
    now += 1000; engine.set(37); d.dashboard();
    assert(d.ui.extras().check == 2);
  }
}

// 5. The fill is measured once the level settles, and History shows what the
// car measured apart from the planned split.
void history_waits_for_settled_level() {
  {
    FakeEngine engine; Dial d(&engine); fill_at_20(d, engine, 20);
    now += 1000; d.feed.set(3, 22); engine.set(10); d.dashboard();   // the gauge catching up
    now += 3000; d.feed.set(4, 60); engine.set(10); d.dashboard();
    settle(d, &engine);
    assert(d.ui.extras().check == 2);
    d.open(FuelMenu::History);
    assert(same(d.value("E40 plan:  7.3 flex + 3.3 gas gal"), "Checking"));
  }
  {  // stopped at 25 L of the planned 60 L
    FakeEngine engine; Dial d(&engine); fill_at_20(d, engine, 20);
    now += 1000; d.feed.set(3, 25); engine.set(10); d.dashboard();
    settle(d, &engine);
    d.open(FuelMenu::History);
    assert(same(d.value("E40 plan:  7.3 flex + 3.3 gas gal"), "Added 1.3 gal"));
  }
}

// 6. A check set aside by a mistaken Start and Done survives a restart.
void set_aside_check_survives_restart() {
  MemoryStore store;
  FakeEngine engine; Dial d(&engine); attach(d, &store);
  real_fill(d, engine);
  now += 1000; d.feed.set(3, 35); drive(d, engine, 40, 31000);        // driven; the new blend has held
  (d.dashboard(), d.ui.dashboard_event(kNavSelect)); assert(d.ui.plan_held());          // Start fill by mistake
  now += 1500; engine.set(40); d.dashboard();
  (d.dashboard(), d.ui.dashboard_event(kNavSelect)); assert(!d.ui.plan_held());         // Fill done by mistake
  assert(d.ui.extras().check == 1 && d.ui.extras().prev_valid);
  FakeEngine e2; Dial r(&e2); attach(r, &store);                  // iDrive restarts
  now += 30000; r.feed.set(1, 32); e2.set(37); r.dashboard();          // driving on: no fuel went in
  assert(r.ui.extras().prev_valid);
  settle(r, &e2);
  while (r.ui.preset_focus() != 4) r.ui.dashboard_event(kNavNext);
  assert(same(r.dashboard().fuel_button, "No fuel"));
  (r.dashboard(), r.ui.dashboard_event(kNavSelect));                                    // No fuel
  assert(r.ui.extras().check == 2);
  drive(r, e2, 37, 125000);
  assert(r.ui.extras().check == 0 && r.ui.model().prefs().history_count == 1);
  r.open(FuelMenu::History);
  assert(same(r.value("E40 plan:  7.3 flex + 3.3 gas gal"), "Engine E37"));
}

// 8. An edit that isn't accepted changes nothing else.
void refused_edit_changes_nothing() {
  FakeEngine engine; Dial d(&engine); fill_at_20(d, engine, 20);
  const std::string flex = d.dashboard().flex;
  d.open(FuelMenu::Pumps);
  d.press("Gasoline pump"); d.turn(70); d.key(kNavSelect);            // E80, above the E75 flex pump
  assert(same(d.value("Gasoline pump"), "E10"));
  now += 1000; d.feed.set(3, 20); engine.set(10);
  const methanol::Dashboard x = d.dashboard();
  assert(last_plan(x) && flex == x.flex);
}

// 9. A finished check repaints the History and Pump fuel pages, and its
// result replaces an older dashboard message.
void finished_check_is_shown() {
  FakeEngine engine; Dial d(&engine);
  real_fill(d, engine);
  set_max_blend(d, -50);                                              // Max E50
  while (d.ui.preset_focus() != 3) d.ui.dashboard_event(kNavNext);    // to E60
  (d.dashboard(), d.ui.dashboard_event(kNavSelect));
  assert(same(d.dashboard().footer, "E60 is above Max blend E50 (Tank page)"));
  d.open(FuelMenu::History);
  assert(!d.ui.page_needs_live_redraw());
  drive(d, engine, 37, 125000);
  assert(d.ui.extras().check == 0 && d.ui.page_needs_live_redraw());
  d.draw();
  assert(!d.ui.page_needs_live_redraw() && same(d.value("E40 plan:  7.3 flex + 3.3 gas gal"), "Engine E37"));
  assert(same(d.dashboard().footer, "Engine E37, planned E40: see Pump fuel"));
}
static void reseal(std::vector<unsigned char>& b, const char* tag) {
  memcpy(b.data(), tag, 4);
  uint32_t h = 2166136261u;
  for (size_t i = 0; i < b.size() - 4; ++i) { h ^= b[i]; h *= 16777619u; }
  for (unsigned i = 0; i < 4; ++i) b[b.size() - 4 + i] = (unsigned char)(h >> (i * 8));
}

// MEW7 (MEW6's layout plus an unknown check station and the entered-ethanol
// flag) keeps a check set aside, the station a suggestion belongs to and the
// measured amounts; MEW6 still loads, and MEW5 without a station to place a
// suggestion at.
void mew6_round_trip_and_mew5_load() {
  MemoryStore store;
  {
    FakeEngine engine; Dial d(&engine); attach(d, &store);
    real_fill(d, engine);
    drive(d, engine, 37, 125000);                                       // suggestion E69 for station 1
    d.open(FuelMenu::Pumps); d.press("Pump station");                   // now at station 2
    now += 1000; d.feed.set(9, 30); engine.set(37); d.dashboard();
    while (d.ui.preset_focus() != 4) d.ui.dashboard_event(kNavNext);
    (d.dashboard(), d.ui.dashboard_event(kNavSelect)); assert(d.ui.plan_held());
    now += 1500; engine.set(37); d.dashboard();
    (d.dashboard(), d.ui.dashboard_event(kNavSelect)); assert(!d.ui.plan_held());        // a Fill done, unresolved
  }
  assert(store.bytes.size() == methanol::Workspace::PreferenceBytes && !memcmp(store.bytes.data(), "MEWF", 4));
  methanol::Workspace w; assert(w.decode(store.bytes.data(), unsigned(store.bytes.size())));
  const methanol::Workspace::Extras& x = w.extras();
  assert(x.check == 1 && x.check_station == 1 && x.station == 1);
  assert(x.observed[0] > 39.9 && x.observed[0] < 40.1 && x.observed[1] < 0);
  // Encoding what was decoded gives the same bytes.
  std::vector<unsigned char> again(methanol::Workspace::PreferenceBytes);
  assert(w.encode(again.data(), unsigned(again.size())) && again == store.bytes);
  {  // the same record tagged MEW6 (0.4.0-beta.3) loads the same
    // MEW6 is MEW9 without its last eight words.
    std::vector<unsigned char> m6(store.bytes.begin(), store.bytes.begin() + methanol::Workspace::Mew8Bytes);
    // MEW6 had no plan pump blends: that word was always 0.
    memset(m6.data() + methanol::Workspace::Mew4Bytes - 4 + 132, 0, 4);
    reseal(m6, "MEW6");
    methanol::Workspace six; assert(six.decode(m6.data(), unsigned(m6.size())));
    assert(six.extras().check == 1 && six.extras().check_station == 1);
  }
  // A set-aside check comes back after a restart.
  {
    MemoryStore s2;
    FakeEngine engine; Dial d(&engine); attach(d, &s2);
    real_fill(d, engine);
    now += 1000; d.feed.set(3, 35); drive(d, engine, 40, 31000);       // driven; the new blend has held
    (d.dashboard(), d.ui.dashboard_event(kNavSelect)); assert(d.ui.plan_held());         // Start fill by mistake
    now += 1500; engine.set(40); d.dashboard();
    (d.dashboard(), d.ui.dashboard_event(kNavSelect)); assert(!d.ui.plan_held());        // Fill done by mistake
    methanol::Workspace v; assert(v.decode(s2.bytes.data(), unsigned(s2.bytes.size())));
    assert(v.extras().prev_valid && v.extras().prev_station == 0 && v.extras().prev_target == 40);
  }
  // MEW5: the same record without the MEW6 words.
  std::vector<unsigned char> m5(methanol::Workspace::Mew5Bytes);
  memcpy(m5.data(), store.bytes.data(), m5.size() - 4);
  unsigned char* w15 = m5.data() + methanol::Workspace::Mew4Bytes - 4 + 60;
  const uint32_t sug = 69001;                                           // E69, as MEW5 kept it
  for (unsigned i = 0; i < 4; ++i) w15[i] = (unsigned char)(sug >> (i * 8));
  reseal(m5, "MEW5");
  methanol::Workspace o; assert(o.decode(m5.data(), unsigned(m5.size())));
  // MEW5 never said which station a check used: unknown, so no estimate is
  // ever placed at a station from it.
  assert(o.extras().suggest_flex < 0 && o.extras().check_station == methanol::Workspace::Stations && !o.extras().prev_valid);
  assert(o.prefs().history_count == 1);
}
// ---- Review of 0.4.0-beta.3 (handoff at ba9139c) -------------------------
// Each test reproduces one finding as the review describes it; each fails on
// ba9139c (run it there with --only=NAME) and passes with the fix.

static void load_record(MemoryStore& store, const char* hex) {
  store.bytes.clear();
  for (const char* h = hex; h[0] && h[1]; h += 2) {
    unsigned v = 0; assert(sscanf(h, "%2x", &v) == 1);
    store.bytes.push_back((unsigned char)v);
  }
}
static void press_fuel(Dial& d) {
  while (d.ui.preset_focus() != 4) d.ui.dashboard_event(kNavNext);
  d.dashboard();  // the driver sees the button before pressing it
  (d.dashboard(), d.ui.dashboard_event(kNavSelect));
}
static const char* history_value(Dial& d, const char* label) {
  d.open(FuelMenu::History); return d.value(label);
}
static const char kE40Fill[] = "E40 plan:  7.3 flex + 3.3 gas gal";
static void manual_ethanol_e10(Dial& d) {
  d.open(FuelMenu::Tank); d.press("Ethanol source");               // Manual, from the engine's E10
  d.press("Ethanol in tank"); d.key(kNavSelect);
  assert(same(d.value("Ethanol in tank"), "E10"));
}

// P1-1: the Last plan is read only once the level moved, is unknown or
// conflicts with Tank size, and a conflicting reading never clears a wait.
void beta3_p1_1_last_plan_read_only_a() {
  // 55 L reported before it settled: 10.57 gal is never held again
  FakeEngine engine; Dial d(&engine); fill_at_20(d, engine, 20);
  now += 1000; d.feed.set(3, 55); engine.set(10); d.dashboard();
  now += 1000; engine.set(10); d.dashboard();
  press_fuel(d);
  assert(!d.ui.plan_held());
}

void beta3_p1_1_last_plan_read_only_b() {
  // 61 L in a 60 L tank: no hold, no "no fuel", the fill still waits
  FakeEngine engine; Dial d(&engine); fill_at_20(d, engine, 20);
  now += 1000; d.feed.set(3, 61); engine.set(10); d.dashboard();
  now += 1000; engine.set(10); d.dashboard();
  press_fuel(d);
  assert(!d.ui.plan_held() && d.ui.extras().check == 1);
}

void beta3_p1_1_last_plan_read_only_c() {
  // target changed first, then 61 L: No fuel is refused, so 35 L later is
   // checked as the fill instead of giving a fresh recipe from E10
  FakeEngine engine; Dial d(&engine); fill_at_20(d, engine, 20);
  for (int i = 0; i < 2; ++i) d.ui.dashboard_event(kNavPrev);
  (d.dashboard(), d.ui.dashboard_event(kNavSelect));                               // E50
  now += 1000; d.feed.set(3, 61); engine.set(10); d.dashboard();
  now += 1000; engine.set(10); d.dashboard();
  press_fuel(d);
  assert(!d.ui.plan_held() && d.ui.extras().check == 1);
  now += 1000; d.feed.set(4, 35); engine.set(10); d.dashboard();
  settle(d, &engine);
  const methanol::Dashboard x = d.dashboard();
  assert(same(x.flex, "--") && !d.ui.plan_held());
}

// P1-2: a beta.2 record whose held or last plan ends above Max blend.
void beta3_p1_2_beta2_plan_over_max_a() {
  // held when saved: released on load, never completed
  MemoryStore store; load_record(store, kBeta2HeldOverMax);
  FakeEngine engine; Dial d(&engine); attach(d, &store);
  d.feed.set(1, 30); engine.set(75); now += 1000;
  methanol::Dashboard x = d.dashboard();
  assert(!d.ui.plan_held() && !same(x.gas, "7.93 gal"));
  press_fuel(d);
  now += 1500; engine.set(75); d.dashboard();
  press_fuel(d);
  assert(!d.ui.plan_held() && d.ui.model().prefs().history_count == 0);
}

void beta3_p1_2_beta2_plan_over_max_b() {
  // kept as the Last plan after Fill done: not shown or held again, and
   // the fill it followed still waits
  MemoryStore store; load_record(store, kBeta2LastOverMax);
  FakeEngine engine; Dial d(&engine); attach(d, &store);
  d.feed.set(1, 30); engine.set(75); now += 1000;
  const methanol::Dashboard x = d.dashboard();
  assert(!last_plan(x) && !same(x.gas, "7.93 gal") && d.ui.extras().check == 1);
  press_fuel(d);
  assert(!d.ui.plan_held());
}

// P1-3: a beta.2 check (no station saved) gets the engine's reading but no
// station's pump estimate.
void beta3_p1_3_beta2_check_has_no_station() {
  MemoryStore store; load_record(store, kBeta2CheckStation2);
  FakeEngine engine; Dial d(&engine); attach(d, &store);
  d.feed.set(1, 60); engine.set(37); now += 1000;
  // An older build's record with its blend still pending: the engine's blend
  // counts once steady for the long settle (older blends are not known).
  drive(d, engine, 37, 300000);
  assert(d.ui.extras().check == 0 && d.ui.extras().suggest_flex < 0);
  assert(same(history_value(d, kE40Fill), "Engine E37"));
  d.open(FuelMenu::Pumps);
  assert(!d.has("Pumped as planned? Flex E69") && !d.has("As planned? Station 1 flex E69"));
}

// P1-4: a coarse gauge match proves neither the pump split nor the blend.
void beta3_p1_4_underfill_is_not_proof_a() {
  // 4 L less flex (56 L, about E37.5): E38 doesn't say the E75 pump is E71
  FakeEngine engine; Dial d(&engine); fill_at_20(d, engine, 56);
  drive(d, engine, 38, 160000);
  assert(d.ui.extras().suggest_flex < 0);
  d.open(FuelMenu::Pumps);
  assert(!d.has("Pumped as planned? Flex E71"));
}

void beta3_p1_4_underfill_is_not_proof_b() {
  // Manual E%: 1 L of E10, planned +2.5 L to E50, only 1 L went in (E42.5
   // at most): Manual never becomes E50
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 1); engine.set(10); now += 1000;
  manual_ethanol_e10(d);
  me_prefs p = d.ui.model().prefs(); p.fill = 2.5; p.target = 50; assert(d.ui.model().update_prefs(p));
  now += 1000; d.feed.set(2, 1); d.dashboard();
  press_fuel(d); assert(d.ui.plan_held());
  now += 2000; d.feed.set(3, 2); d.dashboard();
  press_fuel(d); assert(!d.ui.plan_held());
  settle(d);
  d.open(FuelMenu::Tank);
  assert(!same(d.value("Ethanol in tank"), "E50"));
}

// P1-5: one new engine sample isn't the new blend.
void beta3_p1_5_one_sample_is_not_the_blend() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(10); now += 1000;
  me_prefs p = d.ui.model().prefs(); p.fill = 20; p.target = 30; assert(d.ui.model().update_prefs(p));
  now += 1000; d.feed.set(2, 20); engine.set(10); d.dashboard();
  press_fuel(d); assert(d.ui.plan_held());
  now += 2000; d.feed.set(3, 40); engine.set(10); d.dashboard();
  now += 2000; engine.set(10); press_fuel(d); assert(!d.ui.plan_held());
  settle(d, &engine);                                               // 40 L counted
  now += 1000; engine.set(15); d.dashboard();                       // one odd sample
  for (int i = 0; i < 3; ++i) { now += 1000; engine.set(10); d.dashboard(); }
  press_fuel(d);
  assert(!d.ui.plan_held() && same(d.dashboard().flex, "--"));
}

// P1-6: Manual E% entered after the fill stays; a source switch re-checks.
void beta3_p1_6_entered_ethanol_and_source_switch_a() {
  // E22 entered while the level is pending: the planned E40 never replaces it
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(10); now += 1000;
  manual_ethanol_e10(d);
  press_fuel(d); assert(d.ui.plan_held());
  now += 2000; engine.set(10); d.dashboard();
  press_fuel(d); assert(!d.ui.plan_held());
  d.open(FuelMenu::Tank); d.press("Ethanol in tank"); d.turn(12); d.key(kNavSelect);
  assert(same(d.value("Ethanol in tank"), "E22"));
  now += 1000; d.feed.set(2, 60); d.dashboard();
  settle(d);
  d.open(FuelMenu::Tank);
  assert(same(d.value("Ethanol in tank"), "E22"));
}

void beta3_p1_6_entered_ethanol_and_source_switch_b() {
  // Manual -> Auto while the level is pending: the unchanged E10 is not
   // recorded as the engine's check of a fill planned to E40
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(10); now += 1000;
  manual_ethanol_e10(d);
  press_fuel(d); assert(d.ui.plan_held());
  now += 2000; engine.set(10); d.dashboard();
  press_fuel(d); assert(!d.ui.plan_held());
  d.open(FuelMenu::Tank); d.press("Ethanol source");               // Auto
  now += 1000; d.feed.set(2, 60); engine.set(10); d.dashboard();
  settle(d, &engine);
  drive(d, engine, 10, 100000);  // under the 2-minute steady wait
  assert(!same(history_value(d, kE40Fill), "Engine E10"));
}

// P2-1: a gauge gap restarts the settle wait.
void beta3_p2_1_gauge_gap_restarts_settle() {
  FakeEngine engine; Dial d(&engine); fill_at_20(d, engine, 20);
  now += 1000; d.feed.set(3, 22); engine.set(10); d.dashboard();
  d.feed.has = false;
  for (int i = 0; i < 22; ++i) { now += 1000; engine.set(10); d.dashboard(); }
  d.feed.has = true;
  now += 1000; d.feed.set(4, 22); engine.set(10); d.dashboard();
  now += 1000; d.feed.set(5, 60); engine.set(10); d.dashboard();
  settle(d, &engine);
  assert(d.ui.extras().observed[0] > 39.5 && d.ui.extras().observed[0] < 40.5);
}

// P2-2: an older message seen again doesn't hide a newer conflict.
void beta3_p2_2_replayed_level() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(10); now += 1000; d.dashboard();
  now += 1000; d.feed.set(2, 65); engine.set(10); d.dashboard();
  now += 1000; d.feed.set(1, 20); engine.set(10);
  assert(same(d.dashboard().flex, "--"));
}

// P2-3: neither Cancel nor a dip says no fuel went in.
void beta3_p2_3_cancel_and_dip_keep_the_fill_a() {
  // Cancel after the level rose 20 -> 30 L
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(10); now += 1000;
  press_fuel(d); assert(d.ui.plan_held());
  now += 1000; d.feed.set(2, 30); engine.set(10); d.dashboard();
  now += 1000; engine.set(10); d.dashboard();
  d.open(FuelMenu::Plan); d.press("Cancel held plan");
  assert(!d.ui.plan_held());
  now += 1000; engine.set(10);
  assert(same(d.dashboard().flex, "--"));
}

void beta3_p2_3_cancel_and_dip_keep_the_fill_b() {
  // 19 L settles after Fill done, then 30 L: that is the fill
  FakeEngine engine; Dial d(&engine); fill_at_20(d, engine, 20);
  now += 1000; d.feed.set(3, 19); engine.set(10); d.dashboard();
  settle(d, &engine);
  now += 1000; d.feed.set(4, 30); engine.set(10); d.dashboard();
  settle(d, &engine);
  assert(same(d.dashboard().flex, "--"));
  assert(d.ui.extras().observed[0] > 9.5 && d.ui.extras().observed[0] < 10.5);
}

// P2-4: a fill smaller than the gauge shows is completed by Fill done.
void beta3_p2_4_small_fill_completes() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(10); now += 1000;
  me_prefs p = d.ui.model().prefs(); p.fill = 0.10 * 3.785411784; p.target = 11; p.tolerance = 0;
  assert(d.ui.model().update_prefs(p));
  now += 1000; d.feed.set(2, 20); engine.set(10); d.dashboard();
  press_fuel(d); assert(d.ui.plan_held());
  now += 2000; d.feed.set_l(3, 20.379); engine.set(11); d.dashboard();
  now += 2000; engine.set(11); press_fuel(d); assert(!d.ui.plan_held());
  for (int i = 0; i < 96; ++i) { now += 1000; engine.set(11); d.dashboard(); }
  assert(!last_plan(d.dashboard()) && d.ui.model().prefs().history_count == 1);
}

// P2-6: a recipe whose shown amounts would end above Max is withheld.
void beta3_p2_6_rounded_recipe_above_max() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(10); now += 1000;
  set_max_blend(d, -60);
  d.open(FuelMenu::Tank); d.press("Fuel level");                    // Manual
  assert(me_manual(&d.ui.model().state, 0, 0.0));
  me_prefs p = d.ui.model().prefs(); p.fill = 0.10 * 3.785411784; p.target = 40; p.tolerance = 0;
  assert(d.ui.model().update_prefs(p));
  now += 1000; engine.set(10);
  const methanol::Dashboard x = d.dashboard();
  assert(!(same(x.flex, "0.05 gal") && same(x.gas, "0.05 gal")));
}

// P3-1: Minimum's band stops at E0.
void beta3_p3_1_minimum_low_blend() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 5); engine.set(8); now += 1000;
  set_max_blend(d, -99);
  assert(d.ui.extras().max_blend == 1);
  me_prefs p = d.ui.model().prefs(); p.target = 1; p.tolerance = 10; p.minimum = 1; p.fill = 0; p.gas = 0;
  assert(d.ui.model().update_prefs(p));
  now += 1000; d.feed.set(2, 5); engine.set(8);
  const methanol::Dashboard x = d.dashboard();
  assert(!x.reason && !same(x.gas, "--"));
}

// P3-2: labels that said the wrong thing.
void beta3_p3_2_labels_a() {
  // Manual ends a check against the engine: no "Checking" left behind
  FakeEngine engine; Dial d(&engine); real_fill(d, engine);
  d.open(FuelMenu::Tank); d.press("Ethanol source");
  assert(!same(history_value(d, kE40Fill), "Checking"));
}

void beta3_p3_2_labels_b() {
  // a settings page's footer names the sources: a change redraws it
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(10); now += 1000;
  d.open(FuelMenu::History);
  me_prefs p = d.ui.model().prefs(); p.ethanol_manual = 1; assert(d.ui.model().update_prefs(p));
  assert(d.ui.page_needs_live_redraw());
}

void beta3_p3_2_labels_c() {
  // no Closest while a fill's wait makes the inputs unfit for a new target
  FakeEngine engine; Dial d(&engine); fill_at_20(d, engine, 20);
  me_prefs p = d.ui.model().prefs(); p.target = 95; assert(d.ui.model().update_prefs(p));
  now += 1000; engine.set(10); d.dashboard();
  d.open(FuelMenu::Plan);
  assert(!d.has("Use closest reachable blend"));
}

// P3-3: an estimate ends with an edit of its pump, even one undone.
void beta3_p3_3_estimate_ends_with_an_edit() {
  FakeEngine engine; Dial d(&engine); real_fill(d, engine);
  drive(d, engine, 37, 125000);
  d.open(FuelMenu::Pumps);
  assert(d.has("Pumped as planned? Flex E69"));
  d.press("Flex fuel pump"); d.turn(5); d.key(kNavSelect);          // E80
  d.press("Flex fuel pump"); d.turn(-5); d.key(kNavSelect);         // back to E75
  assert(same(d.value("Flex fuel pump"), "E75") && !d.has("Pumped as planned? Flex E69"));
}

// P3-4: a failed engine read between two the screen saw restarts the check.
void beta3_p3_4_failed_read_restarts_check() {
  FakeEngine engine; Dial d(&engine); real_fill(d, engine);
  drive(d, engine, 37, 40000);
  now += 500; engine.fail(methanol::engine::Status::NoAnswer);      // never drawn
  now += 500; engine.set(37); d.dashboard();
  drive(d, engine, 37, 100000);                                     // 140 s since E37 began
  assert(d.ui.extras().check == 2);
  drive(d, engine, 37, 25000);                                      // 120 s since the failure
  assert(d.ui.extras().check == 0);
}

// ---- Review of main after the beta.3 fixes (f94ddd6) ----------------------

// 1. The wait for the engine's new blend: a steady blend near the plan's
// counts after 30 s, any other steady blend after 2 minutes, and a single odd
// sample still never does. The blend from before a fill that should have
// changed it is the exception (old_blend_never_counts_after_a_changing_fill).
void after_fill_wait_always_ends_a() {
  // planned E36 -> E40, but the pump is weaker: the engine settles at E37
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 30); engine.set(36); now += 1000;
  press_fuel(d); assert(d.ui.plan_held());
  now += 2000; d.feed.set(2, 60); engine.set(36); d.dashboard();
  now += 2000; engine.set(36); press_fuel(d); assert(!d.ui.plan_held());
  settle(d, &engine);
  drive(d, engine, 37, 100000);
  assert(same(d.dashboard().reason, "Waiting for ethanol"));     // not before 2 minutes
  drive(d, engine, 37, 40000);
  const methanol::Dashboard x = d.dashboard();
  assert(!same(x.reason, "Waiting for ethanol") && same(x.ethanol, "E37"));  // the full tank's blend is known
}
void after_fill_wait_always_ends_b() {
  // E40 -> E40 planned to 60 L, stopped at 45 L: the blend stays E40
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 30); engine.set(40); now += 1000;
  set_tolerance(d, 0);
  now += 1000; d.feed.set(2, 30); engine.set(40); d.dashboard();
  press_fuel(d); assert(d.ui.plan_held());
  now += 2000; d.feed.set(3, 45); engine.set(40); d.dashboard();
  now += 2000; engine.set(40); press_fuel(d); assert(!d.ui.plan_held());
  settle(d, &engine);
  assert(same(d.dashboard().reason, "Waiting for ethanol"));
  drive(d, engine, 40, 330000);
  assert(!same(d.dashboard().reason, "Waiting for ethanol"));
}
void after_fill_wait_always_ends_c() {
  // E39 -> E40 as planned; the engine reports whole percents: E39
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 30); engine.set(39); now += 1000;
  press_fuel(d); assert(d.ui.plan_held());
  now += 2000; d.feed.set(2, 60); engine.set(39); d.dashboard();
  now += 2000; engine.set(39); press_fuel(d); assert(!d.ui.plan_held());
  settle(d, &engine);
  drive(d, engine, 39, 35000);
  assert(!same(d.dashboard().reason, "Waiting for ethanol"));    // within 1 of the plan: 30 s is enough
}
void after_fill_wait_always_ends_d() {
  // Cancel after a 3 L top-up into 50 L at E30: the blend barely moves
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 50); engine.set(30); now += 1000;
  me_prefs p = d.ui.model().prefs(); p.fill = 3; p.target = 32; assert(d.ui.model().update_prefs(p));
  now += 1000; d.feed.set(2, 50); engine.set(30); d.dashboard();
  press_fuel(d); assert(d.ui.plan_held());
  now += 1000; d.feed.set(3, 53); engine.set(30); d.dashboard();
  now += 1000; engine.set(30); d.dashboard();
  d.open(FuelMenu::Plan); d.press("Cancel held plan");
  drive(d, engine, 31, 330000);
  assert(!same(d.dashboard().reason, "Waiting for ethanol"));
}

// 2. After Cancel with fuel in, the footer says so, not "didn't match".
void cancel_footer_names_the_cancel() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(10); now += 1000;
  press_fuel(d); assert(d.ui.plan_held());
  now += 1000; d.feed.set(2, 30); engine.set(10); d.dashboard();
  now += 1000; engine.set(10); d.dashboard();
  d.open(FuelMenu::Plan); d.press("Cancel held plan");
  now += 1000; engine.set(10);
  // How much went in is in doubt until the level settles; then the blend is.
  assert(same(d.dashboard().reason, "Waiting for fuel"));
  settle(d, &engine);
  assert(same(d.dashboard().footer, "Fuel went in before Cancel: check ethanol"));
}

// 3. A recipe too small to pump names a fix the fill type has.
void too_small_hint_by_fill_type() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(36); now += 1000;
  d.open(FuelMenu::Tank); d.press("Fuel level");                    // Manual
  assert(me_manual(&d.ui.model().state, 0, 0.5));
  me_prefs p = d.ui.model().prefs(); p.minimum = 1; p.fill = 0; p.target = 40; p.tolerance = 3;
  assert(d.ui.model().update_prefs(p));
  now += 1000; engine.set(36);
  const methanol::Dashboard x = d.dashboard();
  assert(same(x.reason, "Too small to pump") && same(x.reason_detail, "Choose another target"));
}

// 4. A busy answer (MHD's logger asking too) doesn't restart the blend check.
void busy_answers_keep_the_check() {
  const uint8_t busy[] = {0x7F, 0x2C, 0x21};
  unsigned pct = 0;
  assert(methanol::engine::parse(busy, 3, &pct) == methanol::engine::Status::Busy);
  FakeEngine engine; Dial d(&engine); real_fill(d, engine);
  for (int i = 0; i < 130; ++i) {
    now += 1000;
    if (i % 3 == 1) engine.busy(); else engine.set(37);
    d.dashboard();
  }
  assert(d.ui.extras().check == 0);
  assert(same(history_value(d, kE40Fill), "Engine E37"));
}

// ---- Second review of f94ddd6 (combinations) -----------------------------

// A beta.2 check (station unknown) set aside by another fill still saves.
void beta2_check_then_fill_still_saves() {
  MemoryStore store; load_record(store, kBeta2CheckStation2);
  {
    FakeEngine engine; Dial d(&engine); attach(d, &store);
    d.feed.set(1, 60); engine.set(37); now += 1000;
    drive(d, engine, 37, 35000);                           // an older build's pending blend: still waiting
    assert(d.ui.extras().check == 2);                       // the beta.2 check (no station) is open
    d.open(FuelMenu::Plan); d.press("Target blend"); d.turn(-1); d.key(kNavSelect);
    assert(same(d.ui.notice(), "Saved."));                 // it doesn't stop a save
  }
  {
    FakeEngine engine; Dial d(&engine); attach(d, &store);
    d.feed.set(4, 60); engine.set(37); now += 1000; d.dashboard();
    assert(d.ui.model().prefs().target == 39 && !d.ui.plan_held() && d.ui.extras().check == 2);
  }
  // That check set aside (as another fill would) still saves, its station unknown.
  methanol::Workspace w; assert(w.decode(store.bytes.data(), unsigned(store.bytes.size())));
  methanol::Workspace::Extras x = w.extras();
  assert(x.check_station == methanol::Workspace::Stations);
  x.prev_valid = true; x.prev_station = x.check_station; x.prev_suggest = x.suggest_flex;
  x.prev_level = x.check_level; x.prev_e0 = x.check_e0; x.prev_gas = x.check_gas; x.prev_flex = x.check_flex;
  x.prev_flex_l = x.check_flex_l; x.prev_gas_l = x.check_gas_l; x.prev_target = x.check_target;
  x.check = 1; w.set_extras(x);
  std::vector<unsigned char> out(methanol::Workspace::PreferenceBytes);
  assert(w.encode(out.data(), unsigned(out.size())));
  methanol::Workspace back; assert(back.decode(out.data(), unsigned(out.size())));
  assert(back.extras().prev_valid && back.extras().prev_station == methanol::Workspace::Stations);
}

// A held plan's amounts are rechecked in the units they'd be shown in.
void held_plan_units_rechecked() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set_l(1, 0.5); engine.set(5); now += 1000;
  d.open(FuelMenu::Tank); d.press("Units"); assert(same(d.value("Units"), "Liters"));
  set_tolerance(d, 0); set_max_blend(d, -86);
  assert(d.ui.extras().max_blend == 14);
  me_prefs p = d.ui.model().prefs(); p.fill = 0.5; p.target = 14; assert(d.ui.model().update_prefs(p));
  now += 1000; d.feed.set_l(2, 0.5); engine.set(5); d.dashboard();
  press_fuel(d); assert(d.ui.plan_held());
  d.open(FuelMenu::Tank); d.press("Units");                // 0.03 + 0.10 gal would make about E14.9
  assert(same(d.value("Units"), "Liters") && d.ui.plan_held());
  assert(same(d.ui.notice(), "Units not changed: the held amounts would round off the plan."));
}

// Evidence that fuel went in is kept through a dip and through a gap.
void fill_evidence_survives_a_dip() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(10); now += 1000;
  press_fuel(d); assert(d.ui.plan_held());
  now += 2000; engine.set(10); d.dashboard();
  press_fuel(d); assert(!d.ui.plan_held());                  // Done before the level moved
  now += 1000; d.feed.set(2, 55); engine.set(10); d.dashboard();
  now += 1000; d.feed.set(3, 20); engine.set(10); d.dashboard();
  now += 1000; engine.set(10);
  assert(!same(d.dashboard().fuel_button, "Start fill"));   // the old plan isn't held again
  press_fuel(d); assert(!d.ui.plan_held());
}
void fill_evidence_survives_a_gap_and_cancel() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(10); now += 1000;
  press_fuel(d); assert(d.ui.plan_held());
  d.feed.has = false; now += 1000; engine.set(10); d.dashboard();
  now += 2500; engine.set(10); d.dashboard();               // the car's level is gone
  d.open(FuelMenu::Plan); d.press("Cancel held plan"); assert(!d.ui.plan_held());
  now += 1000; d.feed.set(2, 30); engine.set(10); d.dashboard();
  now += 1000; engine.set(10);
  assert(same(d.dashboard().flex, "--"));                    // not a new plan from the old E10
}

// A replayed message must stay in place 10 s without a break.
void interrupted_replay_restarts_its_hold() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(10); now += 1000; d.dashboard();
  now += 1000; d.feed.set(2, 65); engine.set(10); d.dashboard();
  now += 1000; d.feed.set(1, 20); engine.set(10); d.dashboard();
  for (int i = 0; i < 11; ++i) { now += 1000; d.feed.set(2, 65); engine.set(10); d.dashboard(); }
  now += 500; d.feed.set(1, 20); engine.set(10);
  assert(same(d.dashboard().flex, "--"));
}

// An Ethanol in tank entered after Fill done survives a re-hold and restart.
void entered_ethanol_survives_restart() {
  MemoryStore store;
  {
    FakeEngine engine; Dial d(&engine); attach(d, &store);
    d.feed.set(1, 20); engine.set(10); now += 1000;
    manual_ethanol_e10(d);
    press_fuel(d); assert(d.ui.plan_held());
    now += 2000; d.dashboard();
    press_fuel(d); assert(!d.ui.plan_held());
    d.open(FuelMenu::Tank); d.press("Ethanol in tank"); d.key(kNavSelect);   // E10 confirmed
    now += 1000; d.dashboard();
    press_fuel(d); assert(d.ui.plan_held());                // the last plan held again
  }
  FakeEngine engine; Dial d(&engine); attach(d, &store);
  d.feed.set(2, 20); now += 1000; d.dashboard();
  assert(d.ui.plan_held());
  d.open(FuelMenu::Plan); d.press("Cancel held plan");
  now += 1000; d.feed.set(3, 60); d.dashboard();
  settle(d);
  d.open(FuelMenu::Tank);
  assert(same(d.value("Ethanol in tank"), "E10"));
}

// The car's level measures the total, not the split: a pump estimate is
// offered only as conditional on the planned amounts.
void pump_estimate_needs_the_amounts() {
  FakeEngine engine; Dial d(&engine); real_fill(d, engine);
  drive(d, engine, 37, 160000);
  d.open(FuelMenu::Pumps);
  assert(d.has("Pumped as planned? Flex E69"));
}

// Each test by name; --only=NAME runs one (to show a new test fails on an
// older build), with a folder for its page captures after it; otherwise an
// argument is that folder.
static const char* only = NULL;
static int ran = 0;  // with --only, a name that matches no test is an error, not a pass
static bool run(const char* name) {
  if (only && strcmp(only, name)) return false;
  fprintf(stderr, "-- %s\n", name);
  ++ran;
  return true;
}
#define RUN(f) do { if (run(#f)) f(); } while (0)
// ---- 0.4.0-beta.4 handoff: one test per finding (each fails on 22ad791) ----

// P1-01: a rise of exactly 0.5 L is latched and saved while held, so after a
// dip and a restart the old plan is never held again.
void b4_p1_01_rise_latch_survives_restart() {
  MemoryStore store;
  FakeEngine engine; Dial d(&engine); attach(d, &store);
  d.feed.set_l(1, 31.002); engine.set(10); now += 1000;
  press_fuel(d); assert(d.ui.plan_held());
  now += 1000; d.feed.set_l(2, 31.502); engine.set(10); d.dashboard();   // +0.500 L
  now += 1000; d.feed.set_l(3, 31.002); engine.set(10); d.dashboard();   // back down
  FakeEngine e2; Dial r(&e2); attach(r, &store);
  now += 1000; r.feed.set_l(1, 31.002); e2.set(10); r.dashboard();
  assert(r.ui.plan_held());
  press_fuel(r); assert(!r.ui.plan_held());                               // Fill done
  now += 1000; e2.set(10); r.dashboard();
  press_fuel(r);
  assert(!r.ui.plan_held());  // fuel was reported: the old recipe isn't offered again
}

// P1-02: a held plan restored after a restart keeps its pump blends, so the
// units check still refuses amounts that would round off the plan.
void b4_p1_02_restored_plan_keeps_pumps() {
  MemoryStore store;
  {
    FakeEngine engine; Dial d(&engine); attach(d, &store);
    d.feed.set_l(1, 0.5); engine.set(5); now += 1000;
    d.open(FuelMenu::Tank); d.press("Units"); assert(same(d.value("Units"), "Liters"));
    set_tolerance(d, 0); set_max_blend(d, -86);
    me_prefs p = d.ui.model().prefs(); p.fill = 0.5; p.target = 14; assert(d.ui.model().update_prefs(p));
    now += 1000; d.feed.set_l(2, 0.5); engine.set(5); d.dashboard();
    press_fuel(d); assert(d.ui.plan_held());
  }
  FakeEngine engine; Dial r(&engine); attach(r, &store);
  now += 1000; r.feed.set_l(1, 0.5); engine.set(5); r.dashboard();
  assert(r.ui.plan_held());
  r.open(FuelMenu::Tank); r.press("Units");
  assert(same(r.value("Units"), "Liters") && r.ui.plan_held());
}

// P1-03: a fill completed with Manual ethanol, then Auto: the engine's
// pre-fill E10 is not the new blend.
void b4_p1_03_manual_fill_then_auto_waits() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(10); now += 1000;
  manual_ethanol_e10(d);
  press_fuel(d); assert(d.ui.plan_held());
  now += 2000; d.feed.set(2, 60); engine.set(10); d.dashboard();
  press_fuel(d); assert(!d.ui.plan_held());
  settle(d, &engine);
  d.open(FuelMenu::Plan);
  if (d.has("Yes, pumped as shown")) d.press("Yes, pumped as shown");
  now += 600000; d.feed.set(3, 40); engine.set(10); d.dashboard();       // a drive later
  d.open(FuelMenu::Tank); d.press("Ethanol source");                     // Auto
  assert(!d.ui.model().prefs().ethanol_manual);
  now += 1000; engine.set(10);
  assert(same(d.dashboard().reason, "Waiting for ethanol"));
}

// P1-04: Cancel after the level rose, then a dip: a fresh blend doesn't
// settle how much went in.
void b4_p1_04_cancel_rise_dip_keeps_level_in_doubt() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(10); now += 1000;
  press_fuel(d); assert(d.ui.plan_held());
  now += 1000; d.feed.set(2, 30); engine.set(10); d.dashboard();
  d.open(FuelMenu::Plan); d.press("Cancel held plan");
  now += 1000; d.feed.set(3, 20); engine.set(25); d.dashboard();         // dips back
  drive(d, engine, 25, 40000);                                            // a steady new blend
  assert(same(d.dashboard().reason, "Waiting for fuel"));
}

// P1-05: engine answers from before the fill's evidence never count toward
// its blend.
void b4_p1_05_prefill_samples_dont_count() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(10); now += 1000;
  press_fuel(d); assert(d.ui.plan_held());
  now += 2000; engine.set(10);
  press_fuel(d); assert(!d.ui.plan_held());                               // Fill done, level not in yet
  drive(d, engine, 10, 360000);                                           // 6 min at the pump, E10
  now += 1000; d.feed.set(2, 60); engine.set(10); d.dashboard();
  settle(d, &engine);                                                     // the level counts
  assert(same(d.dashboard().reason, "Waiting for ethanol"));              // E10 is from before it
}

// P1-06: a steady new blend means the Last plan no longer applies.
void b4_p1_06_new_blend_stops_rehold() {
  FakeEngine engine; Dial d(&engine); fill_at_20(d, engine, 20);
  drive(d, engine, 25, 35000);                                            // the engine holds E25
  press_fuel(d);
  assert(!d.ui.plan_held());
}

// P1-07: a press queued behind one that acted does nothing until the
// button is drawn again.
void b4_p1_07_queued_press_waits_for_a_frame() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(10); now += 1000;
  press_fuel(d); assert(d.ui.plan_held());
  now += 2000; engine.set(10);
  press_fuel(d); assert(!d.ui.plan_held());                               // Fill done
  d.ui.dashboard_event(kNavSelect);                                       // queued, unseen
  assert(!d.ui.plan_held());
}

// P1-08: Manual ethanol with the car's level: the gauge saw the total, the
// driver confirms the split before the planned blend carries on.
void b4_p1_08_manual_fill_asks_about_the_split() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(10); now += 1000;
  manual_ethanol_e10(d);
  press_fuel(d); assert(d.ui.plan_held());
  now += 2000; d.feed.set(2, 60); engine.set(10); d.dashboard();
  press_fuel(d); assert(!d.ui.plan_held());
  settle(d, &engine);
  // The E10 entered before the fill is no longer the tank's: shown as unknown.
  assert(same(d.dashboard().reason, "Pumped as shown?") && same(d.dashboard().ethanol, "--"));
  d.open(FuelMenu::Plan); d.press("No / not sure");
  assert(same(d.dashboard().reason, "Enter ethanol") && same(d.dashboard().ethanol, "--"));
}

// P1-09: a failed read restarts the 20 s the level must hold.
void b4_p1_09_failed_read_restarts_the_dwell() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(10); now += 1000;
  press_fuel(d); assert(d.ui.plan_held());
  now += 2000; d.feed.set(2, 60); engine.set(10); d.dashboard();
  press_fuel(d); assert(!d.ui.plan_held());
  drive(d, engine, 10, 10000);
  d.feed.has = false; drive(d, engine, 10, 2000);                         // two failed reads
  d.feed.set(3, 60); drive(d, engine, 10, 11000);
  assert(d.ui.extras().check == 1);                                       // not counted yet
  drive(d, engine, 10, 10000);
  assert(d.ui.extras().check == 2);
}

// P1-10: a Cancel after fuel went in retires the earlier fill's check.
void b4_p1_10_cancel_retires_the_earlier_check() {
  FakeEngine engine; Dial d(&engine); real_fill(d, engine);
  now += 1000; d.feed.set(5, 40); engine.set(40); d.dashboard();         // a drive: new blend, less fuel
  drive(d, engine, 40, 40000);                                            // blend known, check running
  assert(d.ui.extras().check == 2);
  press_fuel(d); assert(d.ui.plan_held());
  now += 1000; d.feed.set(6, 50); engine.set(40); d.dashboard();         // fuel goes in
  d.open(FuelMenu::Plan); d.press("Cancel held plan");
  assert(d.ui.extras().check != 2);                                       // not running: set aside (B6-14)
  settle(d, &engine);                                                     // the fuel that went in is measured
  assert(d.ui.extras().check == 0 && d.ui.model().prefs().history[0].status != ME_FILL_MATCHED);
}

// P2-02: gauge noise of a hundredth doesn't stop the level settling.
void b4_p2_02_noise_still_settles() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(10); now += 1000;
  press_fuel(d); assert(d.ui.plan_held());
  now += 2000; d.feed.set(2, 60); engine.set(10); d.dashboard();
  press_fuel(d); assert(!d.ui.plan_held());
  for (int i = 0; i < 26; ++i) {
    now += 1000; d.feed.set_l(3 + i, i % 2 ? 59.99 : 60.0); engine.set(10); d.dashboard();
  }
  assert(d.ui.extras().check == 2);
}

// P2-03: Manual ethanol entered after Fill done stands when the amount differs.
void b4_p2_03_entered_ethanol_stands_on_mismatch() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(10); now += 1000;
  manual_ethanol_e10(d);
  press_fuel(d); assert(d.ui.plan_held());
  now += 2000; engine.set(10);
  press_fuel(d); assert(!d.ui.plan_held());
  d.open(FuelMenu::Tank); d.press("Ethanol in tank"); d.turn(25); d.key(kNavSelect);   // E35, by hand
  now += 1000; d.feed.set(2, 40); engine.set(10); d.dashboard();         // 20 L in, not 40
  settle(d, &engine);
  assert(!same(d.dashboard().reason, "Enter ethanol") && same(d.dashboard().ethanol, "E35"));
}

// P2-04: a busy engine keeps the last reading on the dashboard.
void b4_p2_04_busy_keeps_the_reading() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(30); now += 1000; d.dashboard();
  for (int i = 0; i < 2; ++i) { now += 2000; engine.busy(); d.dashboard(); }
  assert(same(d.dashboard().ethanol, "E30"));
}

// P2-06: a car level read long ago is only a starting point for Manual.
void b4_p2_06_stale_level_needs_a_turn() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 30); engine.set(10); now += 1000; d.dashboard();
  d.feed.has = false; now += 60000; d.dashboard();
  d.open(FuelMenu::Tank); d.press("Fuel level");                         // Manual
  d.press("Fuel in tank"); d.key(kNavSelect);                             // no turn
  assert(d.ui.editing());
}


// ---- 0.4.0-beta.5 handoff: one test per finding (each fails on 8c96046) ----

// Manual E10, the car's level: 20 L, partial +20 L to E30, Done, 40 L settles.
static void manual_partial_to_40(Dial& d, FakeEngine& engine) {
  d.feed.set(1, 20); engine.set(10); now += 1000;
  manual_ethanol_e10(d);
  d.open(FuelMenu::Plan);
  if (!same(d.value("Fill"), "Partial fill")) d.press("Fill");
  me_prefs p = d.ui.model().prefs(); p.target = 30; p.fill = 20; assert(d.ui.model().update_prefs(p));
  now += 1000; engine.set(10); d.dashboard();
  press_fuel(d); assert(d.ui.plan_held());
  now += 2000; d.feed.set(2, 40); engine.set(10); d.dashboard();
  press_fuel(d); assert(!d.ui.plan_held());
  settle(d, &engine);
}
static void source_round_trip(Dial& d, FakeEngine& engine) {
  d.open(FuelMenu::Tank); d.press("Ethanol source");                    // Auto
  now += 1000; engine.set(10); d.dashboard();
  d.open(FuelMenu::Tank); d.press("Ethanol source");                    // Manual again
  now += 1000; engine.set(10); d.dashboard();
}

// B5-01: a second queued press acts only on a frame that was presented.
void b5_01_queued_press_needs_a_presented_frame() {
  FakeEngine engine; Dial d(&engine); fill_at_20(d, engine, 20);
  d.dashboard();                                                          // Start fill, on screen
  now += 1000; d.feed.set(3, 19); engine.set(10);
  d.ui.dashboard_event(kNavSelect); d.built_not_shown();                  // declined: the label changed
  d.ui.dashboard_event(kNavSelect); d.built_not_shown();                  // never seen
  assert(d.ui.extras().check == 1 && !d.ui.plan_held());                  // the fill still waits
}

// B5-02: Manual -> Auto -> Manual keeps an unanswered or declined question.
void b5_02_source_round_trip_keeps_the_question() {
  {
    FakeEngine engine; Dial d(&engine); manual_partial_to_40(d, engine);
    assert(same(d.dashboard().reason, "Pumped as shown?"));
    source_round_trip(d, engine);
    assert(same(d.dashboard().reason, "Pumped as shown?"));
  }
  FakeEngine engine; Dial d(&engine); manual_partial_to_40(d, engine);
  d.open(FuelMenu::Plan); d.press("No / not sure");
  source_round_trip(d, engine);
  assert(same(d.dashboard().reason, "Enter ethanol"));
}

// B5-03: a target edit and a restart keep the amounts asked about.
void b5_03_question_keeps_its_amounts() {
  MemoryStore store;
  {
    FakeEngine engine; Dial d(&engine); attach(d, &store);
    d.feed.set(1, 20); engine.set(10); now += 1000;
    manual_ethanol_e10(d);
    press_fuel(d); assert(d.ui.plan_held());
    now += 2000; d.feed.set(2, 20); engine.set(10); d.dashboard();
    press_fuel(d); assert(!d.ui.plan_held());                             // Done, level not in yet
    d.open(FuelMenu::Plan); d.press("Target blend"); d.turn(-1); d.key(kNavSelect);   // E39
  }
  FakeEngine engine; Dial r(&engine); attach(r, &store);
  now += 1000; r.feed.set(1, 60); engine.set(10); r.dashboard();
  settle(r, &engine);
  const methanol::Dashboard x = r.dashboard();
  assert(same(x.reason, "Pumped as shown?") && same(x.reason_detail, "Flex 7.32 + gas 3.25 gal"));
}

// B5-04: more fuel settling after the question ends it: the blend is unknown.
void b5_04_more_fuel_ends_the_question() {
  FakeEngine engine; Dial d(&engine); manual_partial_to_40(d, engine);
  assert(same(d.dashboard().reason, "Pumped as shown?"));
  now += 1000; d.feed.set(3, 50); engine.set(10); d.dashboard();
  settle(d, &engine);
  assert(same(d.dashboard().reason, "Enter ethanol"));
  d.open(FuelMenu::Plan); assert(!d.has("Yes, pumped as shown"));
}

// B5-05: a steady new blend stops a re-hold for good, even after a failed read.
void b5_05_contradiction_survives_a_failed_read() {
  FakeEngine engine; Dial d(&engine); fill_at_20(d, engine, 20);
  drive(d, engine, 25, 35000);
  now += 1000; engine.fail(methanol::engine::Status::NoAnswer); d.dashboard();
  press_fuel(d);
  assert(!d.ui.plan_held());
}

// B5-06: after a rise, a dip and Cancel, a restart keeps the second No fuel press.
void b5_06_restart_keeps_the_rise_after_cancel() {
  MemoryStore store;
  {
    FakeEngine engine; Dial d(&engine); attach(d, &store);
    d.feed.set(1, 20); engine.set(10); now += 1000;
    press_fuel(d); assert(d.ui.plan_held());
    now += 1000; d.feed.set(2, 55); engine.set(10); d.dashboard();
    now += 1000; d.feed.set(3, 20); engine.set(10); d.dashboard();
    d.open(FuelMenu::Plan); d.press("Cancel held plan");
  }
  FakeEngine engine; Dial r(&engine); attach(r, &store);
  now += 1000; r.feed.set(1, 20); engine.set(10); r.dashboard();
  press_fuel(r);                                                          // No fuel, once
  assert(same(r.dashboard().reason, "Waiting for fuel"));
}

// B5-07: a restart during a second hold keeps the first Manual fill's Auto wait.
void b5_07_second_hold_restart_keeps_auto_wait() {
  MemoryStore store;
  {
    FakeEngine engine; Dial d(&engine); attach(d, &store); manual_partial_to_40(d, engine);
    d.open(FuelMenu::Plan);
    if (d.has("Yes, pumped as shown")) d.press("Yes, pumped as shown");
    now += 1000; engine.set(10); d.dashboard();
    press_fuel(d); assert(d.ui.plan_held());
  }
  FakeEngine engine; Dial r(&engine); attach(r, &store);
  now += 1000; r.feed.set(1, 40); engine.set(10); r.dashboard();
  assert(r.ui.plan_held());
  r.open(FuelMenu::Plan); r.press("Cancel held plan");
  r.open(FuelMenu::Tank); r.press("Ethanol source");                     // Auto, engine still E10
  now += 1000; engine.set(10);
  assert(same(r.dashboard().reason, "Waiting for ethanol"));
}

// B5-08: an old held plan that can't be restored keeps the fuel it saw.
static void old_held_record(MemoryStore& store, uint32_t flags) {
  methanol::Workspace w;
  methanol::Workspace::FillMemo m;
  m.flags = flags; m.plan_remaining = 20; m.plan_final = 60; m.plan_target = 40; m.plan_ethanol = 10;
  m.plan_flex = 27.69; m.plan_gas = 12.31;                                // no pump blends (before MEW8)
  w.set_fill_memo(m);
  store.bytes.resize(methanol::Workspace::PreferenceBytes);
  assert(w.encode(store.bytes.data(), unsigned(store.bytes.size())));
}
void b5_08_dropped_old_plan_keeps_its_rise() {
  typedef methanol::Workspace::FillMemo F;
  {
    MemoryStore store; old_held_record(store, F::Held | F::Rose);
    FakeEngine engine; Dial r(&engine); attach(r, &store);
    now += 1000; r.feed.set(1, 20); engine.set(10); r.dashboard();
    assert(!r.ui.plan_held());
    press_fuel(r);
    assert(!r.ui.plan_held() && same(r.dashboard().reason, "Waiting for fuel"));
  }
  MemoryStore store; old_held_record(store, F::Held);                    // no rise: planning goes on
  FakeEngine engine; Dial r(&engine); attach(r, &store);
  now += 1000; r.feed.set(1, 20); engine.set(10); r.dashboard();
  press_fuel(r); assert(r.ui.plan_held());
}

// B5-09: Cancel during a failed read waits for the level.
void b5_09_cancel_during_outage_is_unresolved() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(10); now += 1000;
  press_fuel(d); assert(d.ui.plan_held());
  d.feed.has = false; now += 500; engine.set(10); d.dashboard();          // first failed read
  d.open(FuelMenu::Plan); d.press("Cancel held plan");
  now += 500; d.feed.set(2, 30); engine.set(10); d.dashboard();
  settle(d, &engine);
  assert(same(d.dashboard().reason, "Waiting for ethanol"));
}

// B5-10: a Manual level entered after the Cancel settles the amount.
void b5_10_manual_level_settles_the_amount() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(10); now += 1000;
  press_fuel(d); assert(d.ui.plan_held());
  now += 1000; d.feed.set(2, 30); engine.set(10); d.dashboard();
  now += 1000; d.feed.set(3, 20); engine.set(10); d.dashboard();
  d.open(FuelMenu::Plan); d.press("Cancel held plan");
  d.open(FuelMenu::Tank); d.press("Fuel level");                          // Manual
  d.press("Fuel in tank"); d.turn(2); d.key(kNavSelect);
  assert(!d.ui.editing());
  drive(d, engine, 25, 40000);
  assert(!same(d.dashboard().reason, "Waiting for fuel"));
}

// B5-11: an old message being screened pauses the settle.
void b5_11_replay_pauses_the_settle() {
  FakeEngine engine; Dial d(&engine); fill_at_20(d, engine, 20);
  for (int i = 0; i < 19; ++i) { now += 1000; d.feed.set(3, 55); engine.set(10); d.dashboard(); }
  now += 500; d.feed.set(2, 20); engine.set(10); d.dashboard();           // seq 2 again
  for (int i = 0; i < 3; ++i) { now += 500; engine.set(10); d.dashboard(); }
  assert(d.ui.extras().check == 1);                                       // nothing committed
}

// B5-12: after a 2.1 s outage an old message is still screened.
void b5_12_outage_keeps_replay_screen() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(10); now += 1000; d.dashboard();
  now += 1000; d.feed.set(2, 65); engine.set(10); d.dashboard();          // more than the tank holds
  d.feed.has = false;
  for (int i = 0; i < 4; ++i) { now += 700; engine.set(10); d.dashboard(); }   // unreadable 2.1 s
  now += 100; d.feed.set(1, 20); engine.set(10); d.dashboard();           // seq 1 again
  press_fuel(d);
  assert(!d.ui.plan_held());
}

// B5-13: the button changing to No fuel asks for a redraw.
void b5_13_button_change_redraws() {
  FakeEngine engine; Dial d(&engine); fill_at_20(d, engine, 20);
  now += 1000; engine.set(30); d.dashboard();                             // Start fill, E30 begins
  bool redraw = false;
  for (int i = 0; i < 35; ++i) { now += 1000; engine.set(30); redraw = d.ui.live_changed() || redraw; }
  assert(redraw);
}

// B5-14: the question shows its amounts in the units chosen now.
void b5_14_question_follows_units() {
  FakeEngine engine; Dial d(&engine); manual_partial_to_40(d, engine);
  assert(same(d.dashboard().reason, "Pumped as shown?"));
  d.open(FuelMenu::Tank); d.press("Units");                               // liters
  const methanol::Dashboard x = d.dashboard();
  assert(x.reason_detail && strstr(x.reason_detail, " L") && !strstr(x.reason_detail, "gal"));
}

// B5-15: a level read well just now is a value, however long it's unchanged.
void b5_15_unchanged_level_is_fresh() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(10);
  for (int i = 0; i < 61; ++i) { now += 1000; engine.set(10); d.dashboard(); }
  d.open(FuelMenu::Tank); d.press("Fuel level");                          // Manual
  d.press("Fuel in tank"); d.key(kNavSelect);                             // no turn
  assert(!d.ui.editing());
}

// B5-16: Closest is offered when the recipe can't be pumped as shown.
void b5_16_closest_for_unpumpable_recipe() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set_l(1, 0.5); engine.set(5); now += 1000;
  set_tolerance(d, 0);
  d.open(FuelMenu::Plan);
  if (!same(d.value("Fill"), "Partial fill")) d.press("Fill");
  me_prefs p = d.ui.model().prefs(); p.fill = 0.5; p.target = 8; assert(d.ui.model().update_prefs(p));
  now += 1000; d.feed.set_l(2, 0.5); engine.set(5); d.dashboard();
  d.open(FuelMenu::Plan);
  assert(d.has("Use closest reachable blend"));
  d.press("Use closest reachable blend");
  assert(same(d.value("Target blend"), "E10"));
}

// ---- 0.4.0-beta.6 handoff: one test per finding (each fails on 5d09da1) ----
// DRAFT: not yet compiled. Helpers from the b5 block: manual_partial_to_40, source_round_trip.

void b6_01_stale_manual_needs_entry() {
  FakeEngine engine; Dial d(&engine); manual_partial_to_40(d, engine);
  d.open(FuelMenu::Plan); d.press("No / not sure");
  d.open(FuelMenu::Tank); d.press("Ethanol source");                     // Auto
  drive(d, engine, 30, 36000);                                            // Auto settles E30
  d.open(FuelMenu::Tank); d.press("Ethanol source");                     // Manual: old E10 is only a hint
  now += 1000; engine.set(30);
  assert(same(d.dashboard().reason, "Enter ethanol"));
}
void b6_02_mistaken_second_done_keeps_auto_baseline() {
  FakeEngine engine; Dial d(&engine); manual_partial_to_40(d, engine);
  d.open(FuelMenu::Plan); d.press("Yes, pumped as shown");
  now += 1000; engine.set(10); d.dashboard();
  press_fuel(d); assert(d.ui.plan_held());                                // second hold, no fuel
  now += 2000; engine.set(10); d.dashboard();
  press_fuel(d); assert(!d.ui.plan_held());                               // Done by mistake
  d.open(FuelMenu::Plan); d.press("No fuel added: plan again");
  d.open(FuelMenu::Tank); d.press("Ethanol source");                     // Auto, engine still E10
  drive(d, engine, 10, 35000);
  assert(same(d.dashboard().reason, "Waiting for ethanol"));
}
void b6_03_manual_entry_keeps_auto_obligation() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(10); now += 1000;
  press_fuel(d); assert(d.ui.plan_held());
  now += 1000; d.feed.set(2, 30); engine.set(10); d.dashboard();
  d.open(FuelMenu::Plan); d.press("Cancel held plan");
  d.open(FuelMenu::Tank); d.press("Ethanol source");                     // Manual
  d.press("Ethanol in tank"); d.turn(15); d.key(kNavSelect);             // E25
  d.press("Ethanol source");                                             // Auto again
  settle(d, &engine);                                                     // 30 L settles, engine E10
  assert(same(d.dashboard().reason, "Waiting for ethanol"));
}
void b6_04_yes_rechecks_the_level() {
  FakeEngine engine; Dial d(&engine); manual_partial_to_40(d, engine);
  now += 1000; d.feed.set(3, 50); engine.set(10); d.dashboard();
  now += 2000; engine.set(10); d.dashboard();
  d.open(FuelMenu::Plan); d.press("Yes, pumped as shown");               // 50 L not settled
  settle(d, &engine);
  assert(same(d.dashboard().reason, "Enter ethanol"));
}
void b6_06a_rehold_needs_a_read_now() {
  FakeEngine engine; Dial d(&engine); fill_at_20(d, engine, 20);
  d.feed.has = false; now += 500; engine.set(10); d.dashboard();
  press_fuel(d);
  assert(!d.ui.plan_held());
}
void b6_06b_no_fuel_needs_a_read_now() {
  FakeEngine engine; Dial d(&engine); fill_at_20(d, engine, 20);
  now += 1000; d.feed.set(3, 19); engine.set(10); d.dashboard();
  d.feed.has = false; now += 500; engine.set(10); d.dashboard();
  d.open(FuelMenu::Plan); d.press("No fuel added: plan again");
  d.feed.has = true; now += 500; d.feed.set(4, 30); engine.set(10); d.dashboard();
  settle(d, &engine);
  assert(same(d.dashboard().reason, "Waiting for ethanol"));
}
void b6_06c_cancel_while_screened_is_unresolved() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 30); engine.set(10); now += 1000; d.dashboard();
  now += 1000; d.feed.set(2, 20); engine.set(10); d.dashboard();
  press_fuel(d); assert(d.ui.plan_held());
  now += 500; d.feed.set(1, 30); engine.set(10); d.dashboard();         // old seq 1 being screened
  d.open(FuelMenu::Plan); d.press("Cancel held plan");
  now += 500; d.feed.set(3, 30); engine.set(10); d.dashboard();
  settle(d, &engine);
  assert(same(d.dashboard().reason, "Waiting for ethanol"));
}
void b6_07_queued_no_fuel_needs_the_warning_seen() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(10); now += 1000;
  press_fuel(d); assert(d.ui.plan_held());
  now += 1000; d.feed.set(2, 55); engine.set(10); d.dashboard();
  now += 1000; d.feed.set(3, 20); engine.set(10); d.dashboard();
  d.open(FuelMenu::Plan); d.press("Cancel held plan");
  d.open(FuelMenu::Plan);
  const size_t i = d.row("No fuel added: plan again");
  d.ui.select(i); d.ui.select(i);                                         // queued, no frame between
  assert(same(d.dashboard().reason, "Waiting for fuel"));
}
void b6_08_rehold_latches_new_blend() {
  FakeEngine engine; Dial d(&engine); fill_at_20(d, engine, 20);
  press_fuel(d); assert(d.ui.plan_held());                                // held again, unchanged gauge
  drive(d, engine, 25, 35000);
  now += 1000; engine.fail(methanol::engine::Status::NoAnswer); d.dashboard();
  d.open(FuelMenu::Plan); d.press("Cancel held plan");
  press_fuel(d);
  assert(!d.ui.plan_held());
}
void b6_09_old_message_after_many_updates_stays_screened() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(10); now += 1000; d.dashboard();
  for (int s = 2; s <= 10; ++s) { now += 500; d.feed.set(s, 65); engine.set(10); d.dashboard(); }
  now += 500; d.feed.set(1, 20); engine.set(10); d.dashboard();
  press_fuel(d);
  assert(!d.ui.plan_held());
}
void b6_10_unobserved_gap_restarts_the_dwell() {
  FakeEngine engine; Dial d(&engine); fill_at_20(d, engine, 20);
  now += 1000; d.feed.set(3, 40); engine.set(10); d.dashboard();
  now += 21000; engine.set(10); d.dashboard();
  assert(d.ui.extras().check == 1);                                       // not measured yet
}
// B6-05, B6-11..17: still to write (see the handoff repros).

// DRAFT 2 (not compiled): B6-05, 13, 14, 16, 17
static void auto_partial_done(Dial& d, FakeEngine& engine) {     // Auto E10, 20 L, +20 L to E30, Done
  d.feed.set(1, 20); engine.set(10); now += 1000;
  d.open(FuelMenu::Plan);
  if (!same(d.value("Fill"), "Partial fill")) d.press("Fill");
  me_prefs p = d.ui.model().prefs(); p.target = 30; p.fill = 20; assert(d.ui.model().update_prefs(p));
  now += 1000; engine.set(10); d.dashboard();
  press_fuel(d); assert(d.ui.plan_held());
  now += 2000; engine.set(10); d.dashboard();
  press_fuel(d); assert(!d.ui.plan_held());
}
void b6_05_later_rise_reconciles_auto_fill() {
  FakeEngine engine; Dial d(&engine); auto_partial_done(d, engine);
  now += 1000; d.feed.set(2, 40); engine.set(10); d.dashboard(); settle(d, &engine);
  now += 1000; d.feed.set(3, 50); engine.set(10); d.dashboard(); settle(d, &engine);
  drive(d, engine, 22, 180000);
  assert(d.ui.model().prefs().history[0].status != ME_FILL_VERIFIED);
}
void b6_13_start_binds_shown_amounts() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(10); now += 1000;
  while (d.ui.preset_focus() != 4) d.ui.dashboard_event(kNavNext);
  d.dashboard();                                                // 7.32 + 3.25 gal shown
  now += 500; engine.set(30);                                   // E30 before the press
  d.ui.dashboard_event(kNavSelect);
  assert(!d.ui.plan_held());
}
void b6_14_outage_cancel_keeps_earlier_check() {
  FakeEngine engine; Dial d(&engine); auto_partial_done(d, engine);
  now += 1000; d.feed.set(2, 40); engine.set(30); d.dashboard(); settle(d, &engine);
  drive(d, engine, 30, 35000);                                  // check underway
  press_fuel(d); assert(d.ui.plan_held());
  d.feed.has = false; now += 500; engine.set(30); d.dashboard();
  d.open(FuelMenu::Plan); d.press("Cancel held plan");
  d.feed.has = true; now += 500; d.feed.set(3, 40); engine.set(30); d.dashboard(); settle(d, &engine);
  d.open(FuelMenu::Plan); d.press("No fuel added: plan again");
  drive(d, engine, 30, 150000);
  assert(d.ui.model().prefs().history[0].status == ME_FILL_VERIFIED);
}
void b6_17_labels_fit() {
  FakeEngine engine; Dial d(&engine); manual_partial_to_40(d, engine);
  const methanol::Dashboard x = d.dashboard();
  assert(strlen(x.fuel_button) <= 10 && strstr(x.reason_detail, "Flex ") && strstr(x.reason_detail, "gas "));
}

// B6-11: a held recipe keeps its amounts across a restart, and a valid small hold stays.
void b6_11a_restart_keeps_held_amounts() {
  MemoryStore store;
  FakeEngine engine; Dial d(&engine); attach(d, &store);
  d.feed.set(1, 19); engine.set(10); now += 1000; d.dashboard();
  press_fuel(d); assert(d.ui.plan_held());
  const methanol::Dashboard x = d.dashboard();
  const std::string flex = x.flex, gas = x.gas;
  FakeEngine e2; Dial r(&e2); attach(r, &store);
  now += 1000; r.feed.set(1, 19); e2.set(10);
  const methanol::Dashboard y = r.dashboard();
  assert(r.ui.plan_held() && flex == y.flex && gas == y.gas);
}
void b6_11b_restart_keeps_small_hold() {
  MemoryStore store;
  FakeEngine engine; Dial d(&engine); attach(d, &store);
  d.feed.set(1, 2); engine.set(20); now += 1000;
  d.open(FuelMenu::Plan);
  if (!same(d.value("Fill"), "Partial fill")) d.press("Fill");
  set_tolerance(d, 0);
  me_prefs p = d.ui.model().prefs(); p.target = 22; p.fill = 0.10 * 3.785411784; assert(d.ui.model().update_prefs(p));
  now += 1000; engine.set(20); d.dashboard();
  press_fuel(d); assert(d.ui.plan_held());
  FakeEngine e2; Dial r(&e2); attach(r, &store);
  now += 1000; r.feed.set(1, 2); e2.set(20); r.dashboard();
  assert(r.ui.plan_held());
}
// B6-12: amounts converted to other units after the fill are marked approximate.
void b6_12_converted_split_is_about() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 1); engine.set(10); now += 1000;
  manual_ethanol_e10(d);
  d.open(FuelMenu::Tank); d.press("Units");                            // Liters
  set_max_blend(d, -70);                                               // Max E30
  set_tolerance(d, 0);
  d.open(FuelMenu::Plan);
  if (!same(d.value("Fill"), "Partial fill")) d.press("Fill");
  me_prefs p = d.ui.model().prefs(); p.target = 30; p.fill = 1.5; assert(d.ui.model().update_prefs(p));
  now += 1000; engine.set(10); d.dashboard();
  press_fuel(d); assert(d.ui.plan_held());
  now += 2000; d.feed.set(2, 2.5); engine.set(10); d.dashboard();
  press_fuel(d); assert(!d.ui.plan_held());
  settle(d, &engine);
  d.open(FuelMenu::Tank); d.press("Units"); assert(same(d.value("Units"), "US gallons"));
  const methanol::Dashboard x = d.dashboard();
  assert(same(x.reason, "Pumped about this?") && x.reason_detail && !strncmp(x.reason_detail, "Flex ", 5));
}
// B6-15: boundary blends the pumps can make are not missed.
void b6_15a_no_station_change_for_a_reachable_blend() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 21); engine.set(20); now += 1000;
  d.open(FuelMenu::Plan);
  if (!same(d.value("Fill"), "Partial fill")) d.press("Fill");
  me_prefs p = d.ui.model().prefs(); p.target = 30; p.fill = 5; assert(d.ui.model().update_prefs(p));
  now += 1000; engine.set(20); d.dashboard();
  press_fuel(d); assert(d.ui.plan_held());
  now += 2000; d.feed.set(2, 26); engine.set(20); d.dashboard();
  press_fuel(d); assert(!d.ui.plan_held());
  settle(d, &engine);
  drive(d, engine, 32, 160000);
  assert(d.ui.extras().suggest_flex < 0);
}
void b6_15b_boundary_fill_matches() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 11); engine.set(25); now += 1000;
  d.open(FuelMenu::Plan);
  if (!same(d.value("Fill"), "Partial fill")) d.press("Fill");
  me_prefs p = d.ui.model().prefs(); p.target = 40; p.fill = 5; assert(d.ui.model().update_prefs(p));
  now += 1000; engine.set(25); d.dashboard();
  press_fuel(d); assert(d.ui.plan_held());
  now += 2000; d.feed.set(2, 15); engine.set(25); d.dashboard();
  press_fuel(d); assert(!d.ui.plan_held());
  settle(d, &engine);
  assert(d.ui.model().prefs().history[0].status == ME_FILL_MATCHED);
}
// B6-16: an open History page redraws when the amount added is corrected.
void b6_16_history_redraws_corrected_amount() {
  FakeEngine engine; Dial d(&engine); manual_partial_to_40(d, engine);
  d.open(FuelMenu::History); d.ui.live_changed(); d.draw(); present_page(d.ui, 0);
  assert(!d.ui.page_needs_live_redraw());
  now += 1000; d.feed.set(3, 50); engine.set(10); d.ui.live_changed();
  for (int i = 0; i < 8; ++i) { now += 3000; engine.set(10); d.ui.live_changed(); }
  assert(d.ui.page_needs_live_redraw());
}

// ---- Review of merge #53 (cfbd056, 0.4.0-beta.7 source) ----------------------
// One test per finding, as the review describes it; each fails on cfbd056
// (run it there with --only=NAME) and passes with the fix.

static void manual_e30_from_gas(Dial& d) {  // Manual, E30 entered (from the gas pump's E10)
  d.open(FuelMenu::Tank); d.press("Ethanol source");
  d.press("Ethanol in tank"); d.turn(20); d.key(kNavSelect);
  assert(same(d.value("Ethanol in tank"), "E30"));
}
static void partial(Dial& d, double target, double liters) {
  d.open(FuelMenu::Plan);
  if (!same(d.value("Fill"), "Partial fill")) d.press("Fill");
  me_prefs p = d.ui.model().prefs(); p.target = target; p.fill = liters; assert(d.ui.model().update_prefs(p));
}
// Hold, let the car report `to`, Fill done, and let that level settle.
static void fill_to(Dial& d, FakeEngine& engine, uint64_t seq, unsigned to) {
  now += 1000; engine.set(engine.r.percent); d.dashboard();
  press_fuel(d); assert(d.ui.plan_held());
  now += 2000; d.feed.set(seq, to); engine.set(engine.r.percent); d.dashboard();
  press_fuel(d); assert(!d.ui.plan_held());
  settle(d, &engine);
}
static double observed0(Dial& d) { return d.ui.extras().observed[0]; }
static bool near(double a, double b) { return a > b - 0.05 && a < b + 0.05; }

// M53-01: a Manual E% from before a fill never plans again after a restart.
void m53_01_old_manual_ethanol_after_restart() {
  MemoryStore store;
  {
    FakeEngine engine; Dial d(&engine); attach(d, &store);
    d.feed.set(1, 20); engine.set(10); now += 1000;
    manual_ethanol_e10(d);
    d.open(FuelMenu::Tank); d.press("Ethanol source");                // Auto; E10 kept for Manual
    drive(d, engine, 10, 31000);                                      // the engine's blend counts once it has held
    partial(d, 30, 20);
    fill_to(d, engine, 2, 40);                                        // +20 L to E30, measured
    drive(d, engine, 30, 150000);                                     // verified
    assert(d.ui.model().prefs().history[0].status == ME_FILL_VERIFIED);
  }
  FakeEngine e2; Dial r(&e2); attach(r, &store);
  now += 1000; r.feed.set(1, 40); e2.set(30); r.dashboard();
  r.open(FuelMenu::Tank); r.press("Ethanol source");                  // Manual, no new entry
  methanol::Dashboard x = r.dashboard();
  assert(same(x.flex, "--") && same(x.reason, "Enter ethanol"));
  press_fuel(r); assert(!r.ui.plan_held());
  // Declined split, restart, a steady Auto E30, then Manual again.
  MemoryStore s2;
  {
    FakeEngine engine; Dial d(&engine); attach(d, &s2);
    manual_partial_to_40(d, engine);
    d.open(FuelMenu::Plan); d.press("No / not sure");
  }
  FakeEngine e3; Dial q(&e3); attach(q, &s2);
  now += 1000; q.feed.set(1, 40); e3.set(30); q.dashboard();
  q.open(FuelMenu::Tank); q.press("Ethanol source");                  // Auto
  drive(q, e3, 30, 36000);
  q.open(FuelMenu::Tank); q.press("Ethanol source");                  // Manual again
  x = q.dashboard();
  assert(same(x.flex, "--") && same(x.reason, "Enter ethanol"));
}
// M53-02: fuel that went in before a Cancel makes the Manual value old too.
void m53_02_cancel_with_fuel_invalidates_manual() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(10); now += 1000;
  manual_ethanol_e10(d);
  d.open(FuelMenu::Tank); d.press("Ethanol source");                  // Auto
  drive(d, engine, 10, 31000);
  press_fuel(d); assert(d.ui.plan_held());
  now += 2000; d.feed.set(2, 30); engine.set(10); d.dashboard();
  d.open(FuelMenu::Plan); d.press("Cancel held plan");
  settle(d, &engine);
  drive(d, engine, 30, 301000);
  methanol::Dashboard x = d.dashboard();
  assert(!same(x.flex, "--"));                                        // Auto plans from E30
  d.open(FuelMenu::Tank); d.press("Ethanol source");                  // Manual, no new entry
  x = d.dashboard();
  assert(same(x.flex, "--") && same(x.reason, "Enter ethanol"));
}
// M53-03: a second Fill done never revives a held-again plan a new blend contradicted.
void m53_03_second_done_keeps_the_contradiction() {
  FakeEngine engine; Dial d(&engine); fill_at_20(d, engine, 20);       // Start and Done, gauge unchanged
  press_fuel(d); assert(d.ui.plan_held());                             // the last plan held again
  drive(d, engine, 25, 35000);                                         // a steady E25
  now += 1000; engine.fail(methanol::engine::Status::NoAnswer); d.dashboard();
  now += 1000; d.dashboard();
  press_fuel(d); assert(!d.ui.plan_held());                            // a second Fill done
  d.open(FuelMenu::Plan);
  assert(!d.has("Start fueling: hold plan"));
  press_fuel(d); assert(!d.ui.plan_held());
}
// M53-04: No fuel brings back the earlier fill's whole obligation.
void m53_04_no_fuel_keeps_the_owed_blend() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(30); now += 1000;
  manual_e30_from_gas(d);
  partial(d, 35, 20);
  fill_to(d, engine, 2, 40);
  d.open(FuelMenu::Plan); d.press("Yes, pumped as shown");             // estimated E35
  me_prefs p = d.ui.model().prefs(); p.target = 30; assert(d.ui.model().update_prefs(p));
  now += 1000; engine.set(30); d.dashboard();
  press_fuel(d); assert(d.ui.plan_held());                             // Start and Done by mistake
  now += 2000; engine.set(30); d.dashboard();
  press_fuel(d); assert(!d.ui.plan_held());
  now += 1000; engine.set(30); d.dashboard();
  d.open(FuelMenu::Plan); d.press("No fuel added: plan again");
  d.open(FuelMenu::Tank); d.press("Ethanol source");                  // Auto; the engine still reads E30
  drive(d, engine, 30, 36000);
  const methanol::Dashboard x = d.dashboard();
  assert(same(x.flex, "--"));                                          // still waiting for E35
  press_fuel(d); assert(!d.ui.plan_held());
}
// M53-05: a later rise while History is checking is part of that fill.
void m53_05_late_rise_during_the_check() {
  FakeEngine engine; Dial d(&engine); auto_partial_done(d, engine);
  now += 1000; d.feed.set(3, 40); engine.set(10); d.dashboard(); settle(d, &engine);
  drive(d, engine, 22, 36000);                                         // the blend wait ends
  assert(d.ui.extras().check == 2);
  now += 1000; d.feed.set(4, 50); engine.set(22); d.dashboard();
  drive(d, engine, 22, 170000);
  assert(d.ui.model().prefs().history[0].status != ME_FILL_VERIFIED);
  assert(near(observed0(d), 30) && d.ui.extras().suggest_flex < 0);
}
// M53-06: Start fill needs a car level read just now.
void m53_06_start_needs_a_fresh_level() {
  {
    FakeEngine engine; Dial d(&engine);
    d.feed.set(1, 20); engine.set(10); now += 1000; d.dashboard();
    d.feed.has = false; now += 500; engine.set(10);                    // a failed read, within the grace
    press_fuel(d); assert(!d.ui.plan_held());
    now += 1100; engine.set(10);
    press_fuel(d); assert(!d.ui.plan_held());
  }
  {
    FakeEngine engine; Dial d(&engine);
    d.feed.set(1, 40); engine.set(10); now += 1000; d.dashboard();
    now += 1000; d.feed.set(2, 20); engine.set(10); d.dashboard();
    now += 1000; d.feed.set(1, 40); engine.set(10); d.dashboard();     // the old message again
    press_fuel(d); assert(!d.ui.plan_held());
  }
}
// M53-07: the Plan page's Start and Done act only on the amounts shown.
void m53_07_plan_page_binds_the_amounts() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(10); now += 1000; d.dashboard();
  d.open(FuelMenu::Plan);
  for (const char* label : {"Done fueling: update tank", "Start fueling: hold plan"}) {
    const size_t i = d.row(label);
    assert(i < d.page.item_count());
    while (d.page.focus != i) d.key(kNavNext);
    now += 500; engine.set(engine.r.percent == 10 ? 11 : 10);        // the reading changes before Select
    d.key(kNavSelect);
    assert(!d.ui.plan_held() && d.ui.model().prefs().history_count == 0);
  }
  d.key(kNavSelect);                                                   // pressed again on the new amounts
  assert(d.ui.plan_held());
}
// M53-08: a level entered after a Cancel retires the earlier check, restart or not.
void m53_08_entered_level_resolves_a_cancel() {
  MemoryStore store;
  {
    FakeEngine engine; Dial d(&engine); attach(d, &store);
    auto_partial_done(d, engine);
    now += 1000; d.feed.set(3, 40); engine.set(10); d.dashboard(); settle(d, &engine);
    drive(d, engine, 30, 36000);
    assert(d.ui.extras().check == 2);
    me_prefs p = d.ui.model().prefs(); p.target = 40; assert(d.ui.model().update_prefs(p));
    now += 1000; engine.set(30); d.dashboard();
    press_fuel(d); assert(d.ui.plan_held());
    now += 2000; d.feed.set(4, 50); engine.set(30); d.dashboard();
    d.open(FuelMenu::Plan); d.press("Cancel held plan");
    d.open(FuelMenu::Tank); d.press("Fuel level");                     // Manual
    d.press("Fuel in tank"); d.key(kNavSelect);                        // 50 L, accepted
    assert(d.ui.extras().check == 0 && !d.ui.extras().prev_valid);
  }
  FakeEngine e2; Dial r(&e2); attach(r, &store);
  now += 1000; e2.set(45); r.dashboard();
  drive(r, e2, 45, 170000);
  assert(r.ui.model().prefs().history[0].status != ME_FILL_VERIFIED);
}
// M53-09: a corrected amount is saved once it settles.
void m53_09_corrected_amount_is_saved() {
  MemoryStore store;
  FakeEngine engine; Dial d(&engine); attach(d, &store);
  auto_partial_done(d, engine);
  now += 1000; d.feed.set(3, 40); engine.set(10); d.dashboard(); settle(d, &engine);
  now += 1000; d.feed.set(4, 41); engine.set(10); d.dashboard(); settle(d, &engine);
  assert(near(observed0(d), 21));
  methanol::Workspace w; assert(w.decode(store.bytes.data(), unsigned(store.bytes.size())));
  assert(near(w.extras().observed[0], 21));
}
// M53-10: switching the level source never makes Yes skip a reported rise.
void m53_10_level_toggle_keeps_the_rise() {
  FakeEngine engine; Dial d(&engine); manual_partial_to_40(d, engine);
  now += 1000; d.feed.set(3, 50); engine.set(10); d.dashboard();
  now += 1000; engine.set(10); d.dashboard();                          // 50 L for two seconds
  d.open(FuelMenu::Tank); d.press("Fuel level");                       // Manual, nothing entered
  d.open(FuelMenu::Plan); d.press("Yes, pumped as shown");
  assert(!same(d.dashboard().ethanol, "E30"));
  d.open(FuelMenu::Tank); d.press("Fuel in tank"); d.key(kNavSelect);  // the car's 50 L, entered
  const methanol::Dashboard x = d.dashboard();
  assert(same(x.reason, "Enter ethanol") && near(observed0(d), 30));
}
// M53-11: an old or ambiguous level never clears Tank size's conflict early,
// and a new generation clears it once it has run on.
void m53_11_conflict_screening() {
  {  // an outage, then an old 20 L
    FakeEngine engine; Dial d(&engine);
    d.feed.set(1, 20); engine.set(10); now += 1000; d.dashboard();
    for (uint64_t s = 2; s <= 10; ++s) { now += 1000; d.feed.set(s, 65); engine.set(10); d.dashboard(); }
    assert(d.ui.level() == FuelMenu::Level::TooHigh);
    d.feed.has = false;
    for (int i = 0; i < 3; ++i) { now += 700; engine.set(10); d.dashboard(); }
    d.feed.set(1, 20); now += 500; engine.set(10); d.dashboard();
    press_fuel(d); assert(!d.ui.plan_held());
  }
  {  // Manager starts over: new 25 L at 1 Hz from sequence 1
    FakeEngine engine; Dial d(&engine);
    d.feed.set(9999, 20); engine.set(10); now += 1000; d.dashboard();
    now += 1000; d.feed.set(10000, 65); engine.set(10); d.dashboard();
    assert(d.ui.level() == FuelMenu::Level::TooHigh);
    for (uint64_t s = 1; s <= 15; ++s) { now += 1000; d.feed.set(s, 25); engine.set(10); d.dashboard(); }
    // B16-01: nothing in the feed says which run sent it: unconfirmed, never planned with.
    assert(d.ui.level() != FuelMenu::Level::Ready);
    press_fuel(d); assert(!d.ui.plan_held());
  }
  {  // two looks 11 s apart are not 10 s of the old message standing
    FakeEngine engine; Dial d(&engine);
    d.feed.set(1, 20); engine.set(10); now += 1000; d.dashboard();
    now += 1000; d.feed.set(2, 65); engine.set(10); d.dashboard();
    now += 1000; d.feed.set(1, 20); engine.set(10); d.dashboard();
    now += 11000; engine.set(10); d.dashboard();
    assert(d.ui.level() == FuelMenu::Level::TooHigh);
  }
}
// M53-12: No fuel's second press counts only after its warning was on screen.
void m53_12_no_fuel_warning_must_be_shown() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(10); now += 1000; d.dashboard();
  press_fuel(d); assert(d.ui.plan_held());
  now += 2000; d.feed.set(2, 55); engine.set(10); d.dashboard();
  now += 2000; d.feed.set(3, 20); engine.set(10); d.dashboard();
  d.open(FuelMenu::Plan); d.press("Cancel held plan");
  const size_t i = d.row("No fuel added: plan again");
  assert(i < d.page.item_count());
  while (d.page.focus != i) d.key(kNavNext);
  now += 200; d.ui.select(i);                                          // Select and OPTION in one batch:
  methanol::Dashboard x = d.dashboard();                               // only the dashboard is presented
  while (d.ui.preset_focus() != 4) d.ui.dashboard_event(kNavNext);
  x = d.dashboard();
  now += 500; d.ui.dashboard_event(kNavSelect);
  x = d.dashboard();
  assert(same(x.flex, "--"));                                          // asked again, not taken
}
// M53-13: Start fill holds exactly the amounts shown.
void m53_13_start_keeps_the_shown_split() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 19); engine.set(10); now += 1000;
  const methanol::Dashboard x = d.dashboard();
  const std::string flex = x.flex, gas = x.gas;
  press_fuel(d); assert(d.ui.plan_held());
  const methanol::Dashboard y = d.dashboard();
  assert(flex == y.flex && gas == y.gas);
}
// Every label of the frame drawn last fits its box (LVGL would cut it).
static int clipped_labels(Dial& d) {
  int n = 0;
  lv_obj_t* const screen = d.renderer.surface().screen();
  for (uint32_t i = 0; i < lv_obj_get_child_count(screen); ++i) {
    lv_obj_t* const node = lv_obj_get_child(screen, i);
    if (!lv_obj_check_type(node, &lv_label_class)) continue;
    const char* t = lv_label_get_text(node);
    const lv_font_t* font = lv_obj_get_style_text_font(node, LV_PART_MAIN);
    // LVGL shortens a label that doesn't fit to end in "..." (no app text does).
    const size_t len = t ? strlen(t) : 0;
    const bool dotted = len >= 3 && !strcmp(t + len - 3, "...");
    if (t && t[0] && (dotted || nbt::ui::draw::text_width(t, font) > lv_obj_get_content_width(node))) {
      fprintf(stderr, "clipped: \"%s\" (%d > %d)\n", t, int(nbt::ui::draw::text_width(t, font)),
              int(lv_obj_get_content_width(node)));
      ++n;
    }
  }
  return n;
}
static int clipped_dashboard(Dial& d, methanol::Dashboard x) {
  Custom custom = {methanol::draw_dashboard, NULL, &x, 1};
  Page dash; dash.custom = &custom; dash.backdrop = kBackdropDim;
  d.renderer.invalidate(); assert(d.renderer.render(dash, d.frame));
  return clipped_labels(d);
}
static int clipped_page(Dial& d, FuelMenu::Screen s) {
  d.ui.open(s); d.page = Page(); d.ui.render(d.page);
  d.renderer.invalidate(); assert(d.renderer.render(d.page, d.frame));
  return clipped_labels(d);
}
// M53-14: the pump question, its amounts and the press messages fit the screen.
void m53_14_messages_fit() {
  {
    FakeEngine engine; Dial d(&engine); manual_partial_to_40(d, engine);
    assert(clipped_dashboard(d, d.dashboard()) == 0 && clipped_page(d, FuelMenu::Plan) == 0);
  }
  {  // a big tank in gallons
    FakeEngine engine; Dial d(&engine);
    d.feed.set(1, 20); engine.set(10); now += 1000;
    me_prefs p = d.ui.model().prefs(); p.capacity = 150; assert(d.ui.model().update_prefs(p));
    manual_ethanol_e10(d);
    d.open(FuelMenu::Plan);
    fill_to(d, engine, 2, 150);
    assert(clipped_dashboard(d, d.dashboard()) == 0 && clipped_page(d, FuelMenu::Plan) == 0);
  }
  {  // converted to other units: the question asks about approximate amounts
    FakeEngine engine; Dial d(&engine);
    d.open(FuelMenu::Tank); d.press("Units");
    d.feed.set(1, 2); engine.set(10); now += 1000;
    manual_ethanol_e10(d);
    set_max_blend(d, -70);
    set_tolerance(d, 0);
    partial(d, 30, 1.5);
    fill_to(d, engine, 2, 2.5);
    d.open(FuelMenu::Tank); d.press("Units");
    assert(clipped_dashboard(d, d.dashboard()) == 0 && clipped_page(d, FuelMenu::Plan) == 0);
  }
  {  // what a press says when the button or the amounts changed
    FakeEngine engine; Dial d(&engine);
    d.feed.set(1, 20); engine.set(10); now += 1000;
    while (d.ui.preset_focus() != 4) d.ui.dashboard_event(kNavNext);
    d.dashboard();
    now += 500; engine.set(30); d.ui.dashboard_event(kNavSelect);
    assert(clipped_dashboard(d, d.built_not_shown()) == 0);
    d.dashboard();
    now += 500; d.feed.has = false; d.ui.dashboard_event(kNavSelect);
    assert(clipped_dashboard(d, d.built_not_shown()) == 0);
  }
}
// M53-15: a Cancel never rewrites an earlier, finished fill's record.
void m53_15_cancel_keeps_a_finished_record() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(10); now += 1000;
  partial(d, 20, 5);
  fill_to(d, engine, 2, 25);
  drive(d, engine, 20, 150000);
  assert(d.ui.model().prefs().history[0].status == ME_FILL_VERIFIED && near(observed0(d), 5));
  me_prefs p = d.ui.model().prefs(); p.target = 40; p.fill = 20; assert(d.ui.model().update_prefs(p));
  now += 1000; engine.set(20); d.dashboard();
  press_fuel(d); assert(d.ui.plan_held());
  now += 2000; d.feed.set(3, 45); engine.set(20); d.dashboard();
  d.open(FuelMenu::Plan); d.press("Cancel held plan");
  settle(d, &engine);
  assert(d.ui.model().prefs().history[0].status == ME_FILL_VERIFIED && near(observed0(d), 5));
}
// M53-16: a recipe shown as ready is one Start fill holds.
void m53_16_ready_means_startable() {
  {
    FakeEngine engine; Dial d(&engine);
    d.feed.set(1, 6); engine.set(48); now += 1000;
    set_max_blend(d, -50);                                             // Max E50
    set_tolerance(d, 0);
    partial(d, 50, 1.7 * 3.785411784);
    now += 1000; engine.set(48);
    const methanol::Dashboard x = d.dashboard();
    press_fuel(d);
    assert(!same(x.flex, "--") == d.ui.plan_held());
  }
  {
    FakeEngine engine; Dial d(&engine);
    d.open(FuelMenu::Tank); d.press("Units");                          // liters
    d.feed.set(1, 2); engine.set(20); now += 1000;
    set_max_blend(d, -75);                                             // Max E25
    set_tolerance(d, 0);
    partial(d, 25, 1.0);
    now += 1000; engine.set(20);
    const methanol::Dashboard x = d.dashboard();
    press_fuel(d);
    assert(!same(x.flex, "--") == d.ui.plan_held());
  }
}
// M53-17: a Manual E% from before the fill isn't shown as the tank's.
void m53_17_old_manual_ethanol_not_current() {
  FakeEngine engine; Dial d(&engine); manual_partial_to_40(d, engine);
  d.open(FuelMenu::Plan); d.press("No / not sure");
  const methanol::Dashboard x = d.dashboard();
  assert(same(x.reason, "Enter ethanol") && same(x.ethanol, "--"));
  d.open(FuelMenu::Tank);
  assert(!same(d.value("Ethanol in tank"), "E10"));
}
// M53-18: a fill that settles at the plan's amount after a stop on the way
// is checked as usual.
void m53_18_slow_arrival_still_checked() {
  {
    FakeEngine engine; Dial d(&engine); auto_partial_done(d, engine);
    now += 1000; d.feed.set(3, 25); engine.set(10); d.dashboard(); settle(d, &engine);
    now += 1000; d.feed.set(4, 40); engine.set(10); d.dashboard(); settle(d, &engine);
    drive(d, engine, 30, 150000);
    assert(d.ui.model().prefs().history[0].status == ME_FILL_VERIFIED);
  }
  {
    FakeEngine engine; Dial d(&engine);
    d.feed.set(1, 20); engine.set(10); now += 1000;
    manual_ethanol_e10(d);
    partial(d, 30, 20);
    fill_to(d, engine, 2, 25);
    now += 1000; d.feed.set(3, 40); engine.set(10); d.dashboard(); settle(d, &engine);
    assert(same(d.dashboard().reason, "Pumped as shown?"));
  }
  {
    FakeEngine engine; Dial d(&engine);
    d.feed.set(1, 20); engine.set(10); now += 1000;
    manual_ethanol_e10(d);
    partial(d, 30, 20);
    fill_to(d, engine, 2, 39);
    assert(same(d.dashboard().reason, "Pumped as shown?"));
    now += 1000; d.feed.set(3, 40); engine.set(10); d.dashboard(); settle(d, &engine);
    assert(same(d.dashboard().reason, "Pumped as shown?"));
  }
}
// M53-19: a restart while History checks a fill keeps that fill's reference.
void m53_19_restart_keeps_the_reference() {
  MemoryStore store;
  {
    FakeEngine engine; Dial d(&engine); attach(d, &store);
    auto_partial_done(d, engine);
    now += 1000; d.feed.set(3, 40); engine.set(10); d.dashboard(); settle(d, &engine);
    drive(d, engine, 22, 35000);
    assert(d.ui.extras().check == 2);
  }
  FakeEngine e2; Dial r(&e2); attach(r, &store);
  now += 1000; r.feed.set(5, 40); e2.set(22); r.dashboard();
  r.open(FuelMenu::Tank); r.press("Fuel level");
  r.press("Fuel in tank"); r.key(kNavSelect);                          // the unchanged 40 L
  assert(near(observed0(r), 20) && r.ui.model().prefs().history[0].status == ME_FILL_MATCHED);
}
// M53-20: a rise right after Yes is still that fill.
void m53_20_rise_after_yes() {
  FakeEngine engine; Dial d(&engine); manual_partial_to_40(d, engine);
  d.open(FuelMenu::Plan); d.press("Yes, pumped as shown");
  now += 1000; d.feed.set(3, 50); engine.set(10); d.dashboard(); settle(d, &engine);
  const methanol::Dashboard x = d.dashboard();
  assert(near(observed0(d), 30) && same(x.flex, "--") && same(x.reason, "Enter ethanol"));
}
// M53-21: a confirmed second Manual fill makes the first fill's blend the old one.
void m53_21_two_confirmed_manual_fills() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(10); now += 1000;
  manual_ethanol_e10(d);
  partial(d, 30, 20);
  fill_to(d, engine, 2, 40);
  d.open(FuelMenu::Plan); d.press("Yes, pumped as shown");             // E30
  partial(d, 35, 10);
  fill_to(d, engine, 3, 50);
  d.open(FuelMenu::Plan); d.press("Yes, pumped as shown");             // E35
  d.open(FuelMenu::Tank); d.press("Ethanol source");                  // Auto; the engine reads the first fill's E30
  drive(d, engine, 30, 36000);
  assert(same(d.dashboard().flex, "--"));
  press_fuel(d); assert(!d.ui.plan_held());
}
// M53-22: a failed save is tried again, and a restored last plan needs the blend.
void m53_22_failed_save_is_retried() {
  MemoryStore store;
  {
    FakeEngine engine; Dial d(&engine); attach(d, &store);
    fill_at_20(d, engine, 20);                                         // Start and Done, gauge unchanged
    store.next = methanol::SettingsStore::Saved::Failed;
    drive(d, engine, 25, 35000);                                       // the last plan no longer applies
    store.next = methanol::SettingsStore::Saved::Ok;
    for (int i = 0; i < 45; ++i) { now += 1000; engine.set(25); d.dashboard(); }
  }
  methanol::Workspace w; assert(w.decode(store.bytes.data(), unsigned(store.bytes.size())));
  assert(!(w.fill_memo().flags & methanol::Workspace::FillMemo::LastPlan));
  FakeEngine e2; Dial r(&e2); attach(r, &store);                  // the engine doesn't answer
  now += 1000; r.feed.set(1, 20); r.dashboard();
  press_fuel(r); assert(!r.ui.plan_held());
}

// ---- 0.4.0-beta.8 review: one test per finding (each fails on 4247c48) ----

// B8-01: a settings file from before MEW9, saved with Auto ethanol, never
// makes its old Manual value current: Manual asks for a new entry.
void b8_01_legacy_auto_record_keeps_manual_stale() {
  MemoryStore store;
  {
    FakeEngine engine; Dial d(&engine); attach(d, &store);
    d.feed.set(1, 20); engine.set(10); now += 1000;
    manual_ethanol_e10(d);
    d.open(FuelMenu::Tank); d.press("Ethanol source");                // Auto; E10 kept for Manual
    drive(d, engine, 10, 31000);                                      // the engine's blend counts once it has held
    partial(d, 30, 20);
    fill_to(d, engine, 2, 40);                                        // +20 L to E30, measured
    drive(d, engine, 30, 150000);
    assert(d.ui.model().prefs().history[0].status == ME_FILL_VERIFIED);
  }
  // As 0.4.0-beta.7 writes it: MEW8's layout, without MEW9's words.
  store.bytes.resize(methanol::Workspace::Mew8Bytes);
  reseal(store.bytes, "MEW8");
  FakeEngine e2; Dial r(&e2); attach(r, &store);
  now += 1000; r.feed.set(1, 40); e2.set(30); r.dashboard();
  assert(!same(r.dashboard().flex, "--"));                            // Auto plans from E30
  assert(r.ui.model().prefs().history_count == 1);                    // History kept
  r.open(FuelMenu::Tank); r.press("Ethanol source");                  // Manual, nothing entered
  methanol::Dashboard x = r.dashboard();
  assert(same(x.flex, "--") && same(x.reason, "Enter ethanol"));
  press_fuel(r); assert(!r.ui.plan_held());
  r.open(FuelMenu::Tank);
  assert(strstr(r.value("Ethanol in tank"), "E10"));                  // still the editor's start
}
// B8-02: History's check waits for a higher level to settle: +30 L, not +20 L.
void b8_02_check_waits_for_a_late_rise() {
  FakeEngine engine; Dial d(&engine); auto_partial_done(d, engine);
  now += 1000; d.feed.set(2, 40); engine.set(10); d.dashboard(); settle(d, &engine);
  drive(d, engine, 22, 110000);                                       // the check is 10 s from done
  assert(d.ui.extras().check == 2);
  now += 1000; d.feed.set(3, 50); engine.set(22); d.dashboard();
  drive(d, engine, 22, 60000);                                        // 50 L settles meanwhile
  assert(d.ui.model().prefs().history[0].status != ME_FILL_VERIFIED);
  assert(near(observed0(d), 30) && d.ui.extras().suggest_flex < 0);
}
// B8-03: a higher level after Yes blocks Start until it settles.
void b8_03_rise_after_yes_blocks_start() {
  FakeEngine engine; Dial d(&engine); manual_partial_to_40(d, engine);
  d.open(FuelMenu::Plan); d.press("Yes, pumped as shown");             // estimated E30
  now += 1000; d.feed.set(3, 50); engine.set(10); d.dashboard();      // not settled yet
  me_prefs p = d.ui.model().prefs(); p.fill = 0; p.minimum = 0; assert(d.ui.model().update_prefs(p));  // Full
  methanol::Dashboard x = d.dashboard();
  assert(same(x.flex, "--") && same(x.reason, "Waiting for fuel"));
  press_fuel(d); assert(!d.ui.plan_held());
  d.open(FuelMenu::Plan);
  assert(!d.has("Start fueling: hold plan") || (d.press("Start fueling: hold plan"), !d.ui.plan_held()));
  settle(d, &engine);
  x = d.dashboard();
  assert(same(x.reason, "Enter ethanol") && near(observed0(d), 30));
}
// B8-04: a small plan whose fill the gauge measured much larger is checked.
void b8_04_small_plan_large_rise() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 1); engine.set(10); now += 1000;
  manual_ethanol_e10(d);
  partial(d, 30, 0.5);
  now += 1000; d.dashboard();
  press_fuel(d); assert(d.ui.plan_held());
  now += 2000; d.feed.set(2, 10); d.dashboard();
  for (int i = 0; i < 8; ++i) { now += 3000; d.dashboard(); }        // 24 s at 10 L, held
  press_fuel(d); assert(!d.ui.plan_held());
  settle(d, &engine);
  methanol::Dashboard x = d.dashboard();
  assert(same(x.flex, "--") && same(x.reason, "Enter ethanol"));
  d.open(FuelMenu::Tank); assert(!same(d.value("Ethanol in tank"), "E30"));
}
// B8-05: Start acts only on amounts the frame on screen showed.
static void b8_05_setup(Dial& d, FakeEngine& engine) {
  auto_partial_done(d, engine);
  now += 1000; d.feed.set(2, 40); engine.set(10); d.dashboard(); settle(d, &engine);
  while (d.ui.preset_focus() != 4) d.ui.dashboard_event(kNavNext);
}
void b8_05_start_needs_shown_amounts() {
  int n = 0;  // seconds of E22 until the dashboard shows a recipe
  {
    FakeEngine e; Dial d(&e); b8_05_setup(d, e);
    for (;; ++n) { now += 1000; e.set(22); if (!same(d.dashboard().flex, "--")) break; assert(n < 400); }
  }
  {  // the dashboard: the press lands in the refresh that ends the wait
    FakeEngine engine; Dial d(&engine); b8_05_setup(d, engine);
    for (int i = 0; i < n; ++i) { now += 1000; engine.set(22); assert(same(d.dashboard().flex, "--")); }
    now += 1000; engine.set(22);
    d.ui.dashboard_event(kNavSelect);
    assert(!d.ui.plan_held());
    d.dashboard();                                                    // now it is shown
    d.ui.dashboard_event(kNavSelect);
    assert(d.ui.plan_held());
  }
  {  // the Plan page: its rows built, not shown, when Start is pressed
    FakeEngine engine; Dial d(&engine); b8_05_setup(d, engine);
    d.open(FuelMenu::Plan); present_page(d.ui, 0);
    for (int i = 0; i < n; ++i) { now += 1000; engine.set(22); d.draw(); present_page(d.ui, 0); }
    now += 1000; engine.set(22); d.draw();
    const size_t i = d.row("Start fueling: hold plan");
    assert(i < d.page.item_count());
    d.ui.select(i);
    assert(!d.ui.plan_held());
  }
}
// B8-06: No fuel undoes the mistaken fill whole: a later rise is measured
// from the checked fill's own level (+30 L), in one session and across a restart.
void b8_06_no_fuel_restores_the_reference() {
  for (int restart = 0; restart < 2; ++restart) {
    MemoryStore store;
    FakeEngine engine; Dial d(&engine); attach(d, &store);
    auto_partial_done(d, engine);
    now += 1000; d.feed.set(2, 40); engine.set(10); d.dashboard(); settle(d, &engine);
    drive(d, engine, 30, 36000);
    assert(d.ui.extras().check == 2);
    now += 1000; engine.set(30); press_fuel(d); assert(d.ui.plan_held());     // by mistake
    now += 1500; engine.set(30); press_fuel(d); assert(!d.ui.plan_held());
    d.open(FuelMenu::Plan); d.press("No fuel added: plan again");
    assert(d.ui.extras().check == 2);
    FakeEngine e2; Dial r(&e2);
    Dial& q = restart ? r : d;
    FakeEngine& qe = restart ? e2 : engine;
    uint64_t seq = 3;
    if (restart) { attach(r, &store); now += 1000; r.feed.set(1, 40); e2.set(30); r.dashboard(); seq = 2; }
    now += 1000; q.feed.set(seq, 50); qe.set(30); q.dashboard(); settle(q, &qe);
    drive(q, qe, 22, 310000);
    assert(q.ui.model().prefs().history[0].status != ME_FILL_VERIFIED);
    assert(near(observed0(q), 30) && q.ui.extras().suggest_flex < 0);
  }
}
// B8-07: three confirmed Manual fills keep the oldest blend in mind: Auto
// still reading the first one (E10) is old fuel, not the tank's blend.
void b8_07_three_manual_fills_keep_the_baseline() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 10); engine.set(10); now += 1000;
  manual_ethanol_e10(d);
  const unsigned targets[3] = {20, 25, 30};
  for (unsigned k = 0; k < 3; ++k) {
    partial(d, targets[k], 10);
    fill_to(d, engine, 2 + k, 20 + 10 * k);
    d.open(FuelMenu::Plan); d.press("Yes, pumped as shown");
  }
  d.open(FuelMenu::Tank); assert(same(d.value("Ethanol in tank"), "E30"));
  partial(d, 26, 20);
  assert(!same(d.dashboard().flex, "--"));                            // Manual plans from E30
  d.open(FuelMenu::Tank); d.press("Ethanol source");                  // Auto; the engine reads E10
  drive(d, engine, 10, 36000);
  assert(same(d.dashboard().flex, "--"));
  press_fuel(d); assert(!d.ui.plan_held());
}
// B8-08: a fill that stops at two plateaus on the way up is still the plan's
// fill once it settles there (Manual asks about the pumps; Auto verifies).
void b8_08_plateaus_keep_the_fill_open() {
  {
    FakeEngine engine; Dial d(&engine);
    d.feed.set(1, 20); engine.set(10); now += 1000;
    manual_ethanol_e10(d);
    partial(d, 30, 20);
    now += 1000; d.dashboard();
    press_fuel(d); assert(d.ui.plan_held());
    now += 2000; d.feed.set(2, 25); d.dashboard();
    press_fuel(d); assert(!d.ui.plan_held());
    settle(d, &engine);                                               // 24 s at 25 L
    now += 1000; d.feed.set(3, 30); d.dashboard(); settle(d, &engine);   // 24 s at 30 L
    now += 1000; d.feed.set(4, 40); d.dashboard(); settle(d, &engine);
    assert(same(d.dashboard().reason, "Pumped as shown?"));
  }
  {
    FakeEngine engine; Dial d(&engine); auto_partial_done(d, engine);
    now += 1000; d.feed.set(2, 30); engine.set(10); d.dashboard(); settle(d, &engine);
    drive(d, engine, 22, 35000);                                      // the wait ends on the short plateau
    now += 1000; d.feed.set(3, 40); engine.set(22); d.dashboard(); settle(d, &engine);
    drive(d, engine, 30, 150000);
    assert(d.ui.model().prefs().history[0].status == ME_FILL_VERIFIED && near(observed0(d), 20));
  }
}
// B8-09: a write the head unit didn't confirm is tried again.
void b8_09_unconfirmed_save_is_retried() {
  FakeEngine engine; Dial d(&engine); MemoryStore store; attach(d, &store);
  d.feed.set(1, 20); engine.set(10); now += 1000; d.dashboard();
  while (d.ui.preset_focus() != 0) d.ui.dashboard_event(kNavNext);   // E30 (E40 is the target now)
  d.dashboard();
  const int before = store.saves;
  store.next = methanol::SettingsStore::Saved::Uncertain;
  d.ui.dashboard_event(kNavSelect);
  assert(d.ui.model().prefs().target == 30 && store.saves == before + 1);
  store.next = methanol::SettingsStore::Saved::Ok;
  for (int i = 0; i < 240; ++i) { now += 1000; engine.set(10); d.dashboard(); }
  assert(store.saves == before + 2);                                  // once more, then confirmed
  d.open(FuelMenu::Display);
  assert(same(d.ui.save_line(), "Settings are kept between launches."));
}
// B8-11: an old message no longer remembered never replaces a newer level at once.
void b8_11_forgotten_old_message_needs_to_stand() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(10); now += 1000; d.dashboard();
  for (uint64_t s = 2; s <= 9; ++s) { now += 1000; d.feed.set(s, 50); engine.set(10); d.dashboard(); }
  methanol::Dashboard x = d.dashboard();
  assert(same(x.flex, "--") && same(x.reason, "Fuel level rose"));
  now += 1000; d.feed.set(1, 20); engine.set(10);
  x = d.dashboard();
  assert(same(x.flex, "--"));
  press_fuel(d); assert(!d.ui.plan_held());
}
// B8-12: a hold paused for more fuel than Tank size stays paused after a
// restart until the car reports a level within Tank size.
void b8_12_restart_keeps_the_pause() {
  MemoryStore store;
  {
    FakeEngine engine; Dial d(&engine); attach(d, &store);
    d.feed.set(1, 20); engine.set(10); now += 1000; d.dashboard();
    press_fuel(d); assert(d.ui.plan_held());
    now += 2000; d.feed.set(2, 65); engine.set(10); d.dashboard();
    for (int i = 0; i < 8; ++i) { now += 3000; engine.set(10); d.dashboard(); }
    assert(same(d.dashboard().footer, "Plan paused: check Tank size"));
  }
  FakeEngine e2; Dial r(&e2); attach(r, &store);
  r.feed.has = false; e2.set(10); now += 1000;
  methanol::Dashboard x = r.dashboard();
  assert(r.ui.plan_held() && same(x.flex, "--"));
  now += 1500; e2.set(10); press_fuel(r);
  assert(r.ui.plan_held());                                           // Done waits
  now += 1000; r.feed.set(1, 50); e2.set(10);
  x = r.dashboard();
  assert(!same(x.flex, "--") && !strstr(x.footer, "paused"));
}
// B8-13: each engine answer's labels fit the dashboard and the Tank page.
void b8_13_engine_labels_fit() {
  using methanol::engine::Status;
  const Status all[] = {Status::NoChannel, Status::NotAllowed, Status::NoMhd, Status::Unreadable, Status::NoAnswer};
  for (Status s : all) {
    FakeEngine e; Dial d(&e);
    d.feed.set(1, 20); e.fail(s); now += 1000;
    assert(clipped_dashboard(d, d.dashboard()) == 0 && clipped_page(d, FuelMenu::Tank) == 0);
  }
}

// ---- 0.4.0-beta.9 review: one test per finding (B9-01..15) ----
// B9-04: a sub-liter plan's large rise is kept when the level dips before Done.
void b9_04_small_plan_rise_then_dip() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 1); engine.set(10); now += 1000;
  manual_ethanol_e10(d);
  partial(d, 30, 0.5);
  now += 1000; d.dashboard();
  press_fuel(d); assert(d.ui.plan_held());
  now += 2000; d.feed.set(2, 10); d.dashboard();
  for (int i = 0; i < 8; ++i) { now += 3000; d.dashboard(); }        // 24 s at 10 L, held
  d.feed.set(3, 1);
  for (int i = 0; i < 3; ++i) { now += 2000; d.dashboard(); }        // back to 1 L before Done
  press_fuel(d); assert(!d.ui.plan_held());
  settle(d, &engine);
  now += 1000; d.feed.set(4, 10); settle(d, &engine);              // the 10 L comes back
  d.open(FuelMenu::Tank); assert(!same(d.value("Ethanol in tank"), "E30"));
}
// B9-06: a level over Tank size stops History's check and station advice.
void b9_06_capacity_conflict_blocks_check() {
  FakeEngine engine; Dial d(&engine);
  auto_partial_done(d, engine);
  now += 1000; d.feed.set(2, 40); engine.set(10); settle(d, &engine);
  drive(d, engine, 22, 110000);
  now += 1000; d.feed.set(3, 65); drive(d, engine, 22, 32000);   // more than the 60 L tank
  now += 1000; d.feed.set(4, 50); drive(d, engine, 22, 40000);
  const me_prefs& p = d.ui.model().prefs();
  assert(d.ui.extras().suggest_flex < 0);
  assert(!(p.history_count && p.history[0].status == ME_FILL_VERIFIED && p.history[0].measured_mp == 22000));
}
// B9-08: amounts that both round to 0.00 can't be held.
void b9_08_rounds_to_nothing() {
  FakeEngine engine; Dial d(&engine);
  d.feed.has = true; d.feed.seq = 1;
  d.feed.text = "{\"fuel\":{\"range\":600,\"reserve\":0,\"tanklevel\":59.9992}}";
  engine.set(40); now += 1000;
  me_prefs p = d.ui.model().prefs(); p.target = 40; assert(d.ui.model().update_prefs(p));
  settle(d, &engine);
  press_fuel(d);
  assert(!d.ui.plan_held());
}
// B9-15: a second late rise during an ethanol wait still settles.
void b9_15_second_late_rise_settles() {
  FakeEngine engine; Dial d(&engine);
  auto_partial_done(d, engine);
  now += 1000; d.feed.set(2, 40); engine.set(10); settle(d, &engine);
  now += 1000; d.feed.set(3, 50); engine.set(10); settle(d, &engine);
  drive(d, engine, 22, 24000);
  now += 1000; d.feed.set(4, 55); drive(d, engine, 22, 340000);
  assert(!same(d.dashboard().reason_detail, "Level still settling"));  // the line that says it
  assert(d.ui.extras().observed[0] > 34.5 && d.ui.extras().observed[0] < 35.5);
  partial(d, 25, 4);                                                   // a reachable recipe holds again
  now += 1000; engine.set(22); d.dashboard();
  press_fuel(d); assert(d.ui.plan_held());
}

// Enters `pct` as Ethanol in tank by hand.
static void enter_ethanol(Dial& d, int pct) {
  d.open(FuelMenu::Tank); d.press("Ethanol in tank");
  const char* v = d.value("Ethanol in tank");
  const int start = v && v[0] == 'E' ? atoi(v + 1) : 0;
  d.turn(pct - start); d.key(kNavSelect);
  char want[8]; snprintf(want, sizeof want, "E%d", pct);
  assert(same(d.value("Ethanol in tank"), want));
}
// B9-03: an E% entered after No / not sure is the next fill's starting blend.
void b9_03_entered_ethanol_survives_next_fill() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(10); now += 1000;
  manual_ethanol_e10(d);
  partial(d, 30, 20);
  now += 1000; d.dashboard();
  press_fuel(d); assert(d.ui.plan_held());
  now += 2000; d.feed.set(2, 40); d.dashboard();
  press_fuel(d); assert(!d.ui.plan_held());
  settle(d, &engine);
  assert(same(d.dashboard().reason, "Pumped as shown?"));
  d.open(FuelMenu::Plan); d.press("No / not sure");
  enter_ethanol(d, 15);
  partial(d, 20, 10);
  now += 1000; d.dashboard();
  press_fuel(d); assert(d.ui.plan_held());
  now += 2000; d.feed.set(3, 50); d.dashboard();
  press_fuel(d); assert(!d.ui.plan_held());
  settle(d, &engine);
  assert(same(d.dashboard().reason, "Pumped as shown?"));     // planned from E15, matched
}
// B9-07: No fuel after a mistaken Start/Done keeps the earlier Yes's watch.
void b9_07_no_fuel_keeps_yes_watch() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(10); now += 1000;
  manual_ethanol_e10(d);
  partial(d, 30, 20);
  now += 1000; d.dashboard();
  press_fuel(d); assert(d.ui.plan_held());
  now += 2000; d.feed.set(2, 40); d.dashboard();
  press_fuel(d); assert(!d.ui.plan_held());
  settle(d, &engine);
  d.open(FuelMenu::Plan); d.press("Yes, pumped as shown");
  now += 1000; d.dashboard();
  press_fuel(d); assert(d.ui.plan_held());                   // by mistake
  now += 2000; d.dashboard();
  press_fuel(d); assert(!d.ui.plan_held());
  d.open(FuelMenu::Plan); d.press("No fuel added: plan again");
  now += 1000; d.feed.set(3, 50); settle(d, &engine);          // more fuel within the Yes's watch
  assert(d.ui.extras().observed[0] > 29.5 && d.ui.extras().observed[0] < 30.5);
  d.open(FuelMenu::Tank); assert(!same(d.value("Ethanol in tank"), "E30"));
}
// B9-10: a short fill isn't completed by a separate fill after fuel was used.
void b9_10_short_fill_closed_by_use() {
  FakeEngine engine; Dial d(&engine);
  auto_partial_done(d, engine);
  now += 1000; d.feed.set(2, 25); engine.set(10); settle(d, &engine);   // stopped at 25 L
  drive(d, engine, 18, 180000);
  now += 1000; d.feed.set(3, 12); drive(d, engine, 18, 120000);           // driven down
  now += 86400000; d.feed.set(4, 40); drive(d, engine, 18, 30000);       // next day: an unplanned fill
  drive(d, engine, 30, 200000);
  const me_prefs& p = d.ui.model().prefs();
  assert(d.ui.extras().observed[0] > 4.5 && d.ui.extras().observed[0] < 5.5);
  assert(!(p.history_count && p.history[0].status == ME_FILL_VERIFIED));
}
// B9-14: a corrected amount isn't verified with engine samples from before it.
void b9_14_corrected_amount_needs_fresh_samples() {
  FakeEngine engine; Dial d(&engine);
  auto_partial_done(d, engine);
  now += 1000; d.feed.set(2, 40); engine.set(10); settle(d, &engine);
  drive(d, engine, 22, 110000);
  now += 1000; d.feed.set(3, 42); settle(d, &engine);
  const me_prefs& p = d.ui.model().prefs();
  assert(d.ui.extras().suggest_flex < 0);
  assert(!(p.history_count && p.history[0].status == ME_FILL_VERIFIED));
}

// B9-05: an old stream's message replayed after a restart isn't the level.
void b9_05_old_stream_replay_after_restart() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(100, 20); engine.set(10); now += 1000; d.dashboard();
  now += 1000; d.feed.set(101, 50); engine.set(10); d.dashboard();
  for (uint64_t s = 1; s <= 12; ++s) { now += 1000; d.feed.set(s, 50); engine.set(10); d.dashboard(); }  // Manager restarted
  assert(same(d.dashboard().flex, "--"));
  now += 1000; d.feed.set(100, 20); engine.set(10);                     // the old message, once
  assert(same(d.dashboard().flex, "--"));
  press_fuel(d); assert(!d.ui.plan_held());
}
// B9-09: a retry that saved clears the dashboard's and Display's warning.
void b9_09_retry_clears_warning() {
  FakeEngine engine; Dial d(&engine); MemoryStore store; attach(d, &store);
  d.feed.set(1, 20); engine.set(10); now += 1000; d.dashboard();
  while (d.ui.preset_focus() != 0) d.ui.dashboard_event(kNavNext);
  d.dashboard();
  const int before = store.saves;
  store.next = methanol::SettingsStore::Saved::Uncertain;
  d.ui.dashboard_event(kNavSelect);
  store.next = methanol::SettingsStore::Saved::Ok;
  for (int i = 0; i < 240; ++i) { now += 1000; engine.set(10); d.dashboard(); }
  assert(store.saves == before + 2);
  const methanol::Dashboard x = d.dashboard();
  assert(!x.footer || (!strstr(x.footer, "did not confirm") && !strstr(x.footer, "Not saved")));
  d.open(FuelMenu::Display);
  assert(!d.ui.notice() || (!strstr(d.ui.notice(), "did not confirm") && !strstr(d.ui.notice(), "Not saved")));
}
// B9-11: after a gauge blip the pump question is redrawn before Yes can act.
void b9_11_blip_then_yes_needs_the_question() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(10); now += 1000;
  manual_ethanol_e10(d);
  partial(d, 30, 20);
  now += 1000; d.dashboard();
  press_fuel(d); assert(d.ui.plan_held());
  now += 2000; d.feed.set(2, 40); d.dashboard();
  press_fuel(d); assert(!d.ui.plan_held());
  settle(d, &engine);
  while (d.ui.preset_focus() != 4) d.ui.dashboard_event(kNavNext);
  methanol::Dashboard x = d.dashboard();
  assert(same(x.reason, "Pumped as shown?"));
  now += 1000; d.feed.set(3, 42); x = d.dashboard();               // a blip
  now += 1000; d.feed.set(4, 40); x = d.dashboard();
  uint64_t k = d.ui.live_key();
  for (int i = 0; i < 60; ++i) {                                   // main.cpp: redraw on a new key only
    now += 1000; engine.set(10);
    if (d.ui.live_key() != k) { k = d.ui.live_key(); x = d.dashboard(); }
  }
  assert(same(x.reason, "Pumped as shown?"));                      // the question is on screen again
}
// B9-12: a press after OPTION acts only on a dashboard that was painted.
void b9_12_press_after_settings_needs_a_paint() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(10); now += 1000;
  press_fuel(d); assert(d.ui.plan_held());                          // Fill done focused, on screen
  d.dashboard();
  d.open(FuelMenu::Display); present_page(d.ui, 0);                 // Settings on screen
  now += 1500; engine.set(10);
  d.built_not_shown(); d.ui.dashboard_event(kNavSelect);            // OPTION, then Select, one batch
  assert(d.ui.plan_held());
}

// Records written by 0.4.0-beta.7's own code (MEW8), for the beta.9 review.
// Auto E10 at 20 L, +20 L to E30, verified E30.
static const char kB7Verified[] =
    "4d4557380055ff0000000000000000004d45503260ea00003075000010270000f8240100204e00000000000000000001"
    "0000000000000000000000000c1e00001430000030750000307500000300000000000000000000000000000000000000"
    "000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000"
    "000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000"
    "000000000000000000000000000000000000000000000000000000000000000000000000000000000000000078bdbd71"
    "000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000"
    "1e28323c6400010010270000f824010000000000000000000000000000000000204e00001027000010270000f8240100"
    "143000000c1e000030750000000000010000000000000000000000000000000000000000000000000000000000000000"
    "00000000214e000000000000000000000000000000000000000000000000000000000000000000007b312f5e";
// Manual E30 at 20 L, +20 L to E35, Yes at 40 L; target E30; Start/Done again by mistake.
static const char kB7Pending[] =
    "4d4557380055ff00b9880000000000004d45503260ea00003075000010270000f8240100204e00000001000000000001"
    "000000000000000000000000112a00000f240000b8880000000000000400000000000000000000000000000000000000"
    "000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000"
    "000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000"
    "00000000000000000000000000000000000000000000000000000000000000000000000000000000000000003ec7230f"
    "09020000409c0000204e00003075000030750000409c000060ea000030750000b8880000050c00001b42000000000000"
    "1e28323c6400010110270000f824010000000000000000000000000000000000409c0000b888000010270000f8240100"
    "050c00001b42000030750000000000010000000000000000000000000000000000000000000000000000000000000000"
    "00000000214e000000000000000000000000000000000000000000000000000000000000647017801d7d1168";
// Written by 0.4.0-beta.7 (Manual E10 entered, then Auto; E10 at 20 L, +20 L
// to E30, verified E30), then loaded by 0.4.0-beta.8 and saved again (MEW9)
// after an accent change, each by its own code.
static const char kB8FromB7[] =
    "4d4557397777ef0011270000000000004d45503260ea00003075000010270000f8240100204e00000000000000000001"
    "0000000000000000000000000c1e00001430000030750000307500000300000000000000000000000000000000000000"
    "000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000"
    "000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000"
    "000000000000000000000000000000000000000000000000000000000000000000000000000000000000000078bdbd71"
    "000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000"
    "1e28323c6400010010270000f824010000000000000000000000000000000000204e00001027000010270000f8240100"
    "143000000c1e000030750000000000010000000000000000000000000000000000000000000000000000000000000000"
    "00000000214e000000000000000000000000000000000000000000000000000000000000000000000400000000000000"
    "0000000000000000000000000000000000000000000000005d06ea37";
// B9-01: a MEW9 record from 0.4.0-beta.8 doesn't make an old Manual E% current.
void b9_01_beta8_record_keeps_manual_stale() {
  MemoryStore store; load_record(store, kB8FromB7);
  assert(!memcmp(store.bytes.data(), "MEW9", 4));
  FakeEngine engine; Dial d(&engine); attach(d, &store);
  d.feed.set(1, 40); engine.set(30); now += 1000; d.dashboard();
  d.open(FuelMenu::Tank); d.press("Ethanol source");                 // Manual, nothing entered
  now += 1000; d.dashboard();
  press_fuel(d);
  assert(!d.ui.plan_held());
}
// B9-02: a beta.7 record with a blend pending keeps waiting for a fresh one.
void b9_02_beta7_pending_waits() {
  MemoryStore store; load_record(store, kB7Pending);
  FakeEngine engine; Dial d(&engine); attach(d, &store);
  d.feed.set(1, 40); engine.set(30); now += 1000; d.dashboard();
  d.open(FuelMenu::Plan); d.press("No fuel added: plan again");
  d.open(FuelMenu::Tank); d.press("Ethanol source");                 // Auto
  drive(d, engine, 30, 36000);
  press_fuel(d);
  assert(!d.ui.plan_held());
}
// B9-13: a verified beta.7 fill isn't reopened and doubled.
void b9_13_beta7_verified_not_reopened() {
  MemoryStore store; load_record(store, kB7Verified);
  FakeEngine engine; Dial d(&engine); attach(d, &store);
  d.feed.set(1, 40); engine.set(30); now += 1000; d.dashboard();
  d.open(FuelMenu::Tank); d.press("Ethanol source");                 // Manual
  drive(d, engine, 30, 26000);
  const me_prefs& p = d.ui.model().prefs();
  assert(d.ui.extras().observed[0] > 19.5 && d.ui.extras().observed[0] < 20.5);
  assert(p.history_count && p.history[0].status == ME_FILL_VERIFIED);
  d.open(FuelMenu::Tank); d.press("Ethanol source");                 // Auto again
  drive(d, engine, 30, 60000);
  assert(!same(d.dashboard().reason_detail, "Level still settling"));  // the line that says it
  partial(d, 35, 10);                                                  // a reachable recipe holds again
  now += 1000; engine.set(30); d.dashboard();
  press_fuel(d); assert(d.ui.plan_held());
}

// ---- 0.4.0-beta.10 review: one test per finding ----
// An older build's record (MEW9 to MEWD) made from this build's encoder: the
// same layout without the words added since, relabelled with that build's tag,
// flags2 trimmed to what it knew, resealed.
static void relabel(MemoryStore& store, const char* tag, uint32_t flags2_mask) {
  std::vector<unsigned char>& b = store.bytes;
  assert(b.size() == methanol::Workspace::PreferenceBytes || b.size() == methanol::Workspace::MewDBytes);
  b.resize(methanol::Workspace::MewDBytes);
  memcpy(b.data(), tag, 4);
  unsigned char* f2 = b.data() + methanol::Workspace::Mew8Bytes - 4;
  uint32_t v = uint32_t(f2[0]) | uint32_t(f2[1]) << 8 | uint32_t(f2[2]) << 16 | uint32_t(f2[3]) << 24;
  v &= flags2_mask;
  for (unsigned i = 0; i < 4; ++i) f2[i] = (unsigned char)(v >> (i * 8));
  uint32_t h = 2166136261u;
  for (size_t i = 0; i + 4 < b.size(); ++i) { h ^= b[i]; h *= 16777619u; }
  for (unsigned i = 0; i < 4; ++i) b[b.size() - 4 + i] = (unsigned char)(h >> (i * 8));
}
static bool near_l(double a, double b) { return a > b - 0.5 && a < b + 0.5; }
// B10-01: an old stream's message stays known after many new ones.
void b10_01_old_stream_after_cache_rollover() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(100, 20); engine.set(10); now += 1000; d.dashboard();
  now += 1000; d.feed.set(101, 50); engine.set(10); d.dashboard();
  for (uint64_t s = 1; s <= 20; ++s) { now += 1000; d.feed.set(s, 50); engine.set(10); d.dashboard(); }  // Manager restarted
  assert(same(d.dashboard().flex, "--"));
  now += 1000; d.feed.set(100, 20); engine.set(10);                    // the old message, once
  assert(same(d.dashboard().flex, "--"));
  press_fuel(d); assert(!d.ui.plan_held());
}
// B10-02: the stricter wait of an older record survives a restart.
void b10_02_legacy_wait_survives_restart() {
  MemoryStore store; load_record(store, kB7Pending);
  FakeEngine engine;
  {
    Dial d(&engine); attach(d, &store);
    d.feed.set(1, 40); engine.set(30); now += 1000; d.dashboard();
    d.open(FuelMenu::Plan); d.press("No fuel added: plan again");
    d.open(FuelMenu::Tank); d.press("Ethanol source");               // Auto: saved
    assert(store.bytes.size() == methanol::Workspace::PreferenceBytes);
  }
  Dial d(&engine); attach(d, &store);                             // launched again
  d.feed.set(1, 40); engine.set(30); now += 1000; d.dashboard();
  drive(d, engine, 30, 36000);
  press_fuel(d);
  assert(!d.ui.plan_held());
  drive(d, engine, 30, 130000);                                        // past the two minutes
  press_fuel(d);
  assert(d.ui.plan_held());
}
// B10-03: a rise seen during a tiny held fill survives a restart.
void b10_03_held_rise_survives_restart() {
  MemoryStore store; FakeEngine engine;
  {
    Dial d(&engine); attach(d, &store);
    d.feed.set(1, 1); engine.set(10); now += 1000;
    manual_ethanol_e10(d);
    partial(d, 30, 0.5);
    now += 1000; d.dashboard();
    press_fuel(d); assert(d.ui.plan_held());
    now += 2000; d.feed.set(2, 10); d.dashboard();
    for (int i = 0; i < 8; ++i) { now += 3000; d.dashboard(); }      // 24 s at 10 L, held
    d.feed.set(3, 1);
    for (int i = 0; i < 3; ++i) { now += 2000; d.dashboard(); }      // back to 1 L
  }
  Dial d(&engine); attach(d, &store);                             // launched again, still held
  d.feed.set(1, 1); now += 1000; d.dashboard();
  assert(d.ui.plan_held());
  now += 1500; d.dashboard();
  press_fuel(d); assert(!d.ui.plan_held());                            // Done at 1 L
  settle(d); now += 4000; d.dashboard();
  now += 1000; d.feed.set(2, 10); settle(d); now += 4000; d.dashboard();  // the 10 L comes back
  d.open(FuelMenu::Tank); assert(!same(d.value("Ethanol in tank"), "E30"));
}
// B10-04: an older record already in Manual can't plan from an old E%.
void b10_04_legacy_manual_needs_entry() {
  MemoryStore store;
  {
    // As 0.4.0-beta.8 saves kB8FromB7 after Auto -> Manual with nothing entered.
    MemoryStore old; load_record(old, kB8FromB7);
    methanol::Workspace w; assert(w.decode(old.bytes.data(), unsigned(old.bytes.size())));
    w.state.prefs.ethanol_manual = 1;
    w.state.manual_ethanol = 10; w.state.manual_ethanol_set = 1;   // the switch put Manual's E10 back
    store.bytes.resize(methanol::Workspace::PreferenceBytes);
    assert(w.encode(store.bytes.data(), unsigned(store.bytes.size())));
    relabel(store, "MEW9", methanol::Workspace::FillMemo::All2);
  }
  FakeEngine engine; Dial d(&engine); attach(d, &store);
  d.feed.set(1, 40); engine.set(30); now += 1000; d.dashboard();
  partial(d, 30, 20);
  now += 1000; d.dashboard();
  press_fuel(d);
  assert(!d.ui.plan_held());
}
// B10-05: Ethanol entered while the level settles is the next fill's base.
void b10_05_early_entry_is_the_base() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(10); now += 1000;
  manual_ethanol_e10(d);
  partial(d, 30, 20);
  now += 1000; d.dashboard();
  press_fuel(d); assert(d.ui.plan_held());
  now += 2000; d.dashboard();
  press_fuel(d); assert(!d.ui.plan_held());                            // Done before the rise
  now += 1000; d.feed.set(2, 40); d.dashboard();
  enter_ethanol(d, 15);                                                // while it settles
  settle(d);
  partial(d, 20, 10);
  now += 1000; d.dashboard();
  press_fuel(d); assert(d.ui.plan_held());
  now += 2000; d.dashboard();
  press_fuel(d); assert(!d.ui.plan_held());
  now += 1000; d.feed.set(3, 50); settle(d);
  assert(same(d.dashboard().reason, "Pumped as shown?"));
}
// B10-06: once fuel was used, a later refill doesn't amend the old fill.
void b10_06_refill_after_use_is_its_own() {
  FakeEngine engine; Dial d(&engine);
  auto_partial_done(d, engine);
  now += 1000; d.feed.set(2, 25); engine.set(10); settle(d, &engine);  // +5 L only
  assert(near_l(d.ui.extras().observed[0], 5));
  engine.fail(methanol::engine::Status::NoChannel);
  now += 1000; d.feed.set(3, 12);
  for (int i = 0; i < 40; ++i) { now += 3000; d.dashboard(); }       // 120 s at 12 L
  now += 1000; d.feed.set(4, 40); settle(d); now += 4000; d.dashboard();  // next day's fill
  assert(near_l(d.ui.extras().observed[0], 5));
}
// B10-06 (Manual): an unanswered question ends when fuel goes in outside a plan.
void b10_06_unlogged_fill_ends_question() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(10); now += 1000;
  manual_ethanol_e10(d);
  partial(d, 30, 20);
  now += 1000; d.dashboard();
  press_fuel(d); now += 2000; d.dashboard(); press_fuel(d);
  now += 1000; d.feed.set(2, 40); settle(d);
  assert(same(d.dashboard().reason, "Pumped as shown?"));
  now += 1000; d.feed.set(3, 12);
  for (int i = 0; i < 40; ++i) { now += 3000; d.dashboard(); }
  now += 1000; d.feed.set(4, 35); settle(d); now += 4000; d.dashboard();  // E10 added, no plan
  assert(near_l(d.ui.extras().observed[0], 20));
  assert(!same(d.dashboard().reason, "Pumped as shown?"));
  d.open(FuelMenu::Tank); assert(!same(d.value("Ethanol in tank"), "E30"));
}
// B10-07: History doesn't verify through a restart of the fuel feed.
void b10_07_no_verify_on_unsettled_level() {
  FakeEngine engine; Dial d(&engine);
  auto_partial_done(d, engine);
  now += 1000; d.feed.set(2, 40); engine.set(10); settle(d, &engine);
  drive(d, engine, 22, 116000);
  now += 1000; d.feed.set(1, 50); drive(d, engine, 22, 8000);         // Manager starts over at 50 L
  drive(d, engine, 22, 40000);
  const me_prefs& p = d.ui.model().prefs();
  assert(d.ui.extras().suggest_flex < 0);
  assert(p.history_count && p.history[0].status != ME_FILL_VERIFIED);
  // B15-01: the restarted feed's single 50 L message stays under review.
  assert(near_l(d.ui.extras().observed[0], 20));
}
// B10-08: Select on a Plan row that wasn't on screen does nothing.
void b10_08_offscreen_row_needs_a_frame() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(10); now += 1000;
  manual_ethanol_e10(d);
  partial(d, 30, 20);
  now += 1000; d.dashboard();
  d.open(FuelMenu::Plan);
  d.press("Target blend"); d.key(kNavSelect);                         // saved unchanged: a notice line
  while (d.page.focus != 0) d.key(kNavPrev);
  const size_t last = d.page.item_count() - 1;
  { Item item = {}; d.page.items->get(last, item); assert(same(item.text, "Done fueling: update tank")); }
  // Previous (wraps to the last row) and Select in one batch, no frame between.
  const NavEvent prev = {kNavPrev, 0, 0}, sel = {kNavSelect, 0, 0};
  now += 50;
  Action a = handle(d.page, prev, d.renderer); d.ui.focus(d.page.focus);
  assert(d.page.focus == last);
  a = handle(d.page, sel, d.renderer);
  assert(a.kind == Action::kChoose); d.ui.select(a.index);
  assert(d.ui.notice() && strstr(d.ui.notice(), "Page changed"));      // not acted on
  d.draw(); present_page(d.ui, 0);                                     // now on screen: it works
  d.key(kNavSelect);
  assert(d.ui.notice() && strstr(d.ui.notice(), "Fill done"));
}
// B10-09: a beta.9 record saved just after Yes keeps the follow-up check.
void b10_09_beta9_yes_keeps_watch() {
  MemoryStore store; FakeEngine engine;
  {
    Dial d(&engine); attach(d, &store);
    d.feed.set(1, 20); engine.set(10); now += 1000;
    manual_ethanol_e10(d);
    partial(d, 30, 20);
    now += 1000; d.dashboard();
    press_fuel(d); now += 2000; d.dashboard(); press_fuel(d);
    now += 1000; d.feed.set(2, 40); settle(d);
    press_fuel(d);                                                     // Yes, as pumped
    assert(store.bytes.size() && (store.bytes[methanol::Workspace::Mew8Bytes - 4] & 32));  // YesWatch
  }
  relabel(store, "MEW9", methanol::Workspace::FillMemo::All2);         // as beta.9 saved it
  Dial d(&engine); attach(d, &store);
  d.feed.set(1, 50); now += 1000; d.dashboard();
  settle(d); now += 4000; d.dashboard();
  assert(near_l(d.ui.extras().observed[0], 30));
  partial(d, 35, 10);
  now += 1000; d.dashboard();
  press_fuel(d);
  assert(!d.ui.plan_held());
}
// B10-10: a verified fill stays closed when switching to Manual.
void b10_10_verified_fill_stays_closed() {
  MemoryStore store; FakeEngine engine;
  {
    Dial d(&engine); attach(d, &store);
    auto_partial_done(d, engine);
    now += 1000; d.feed.set(2, 40); engine.set(10); settle(d, &engine);
    drive(d, engine, 30, 200000);
    assert(d.ui.model().prefs().history[0].status == ME_FILL_VERIFIED);
  }
  Dial d(&engine); attach(d, &store);
  d.feed.set(1, 50); engine.set(30); now += 1000; d.dashboard();      // a separate fill since
  d.open(FuelMenu::Tank); d.press("Ethanol source");                   // Manual
  drive(d, engine, 30, 30000);
  assert(near_l(d.ui.extras().observed[0], 20));
  assert(d.ui.model().prefs().history[0].status == ME_FILL_VERIFIED);
}
// B10-11: a 1.00 L plan is a gauge-sized fill (compared to the milliliter).
void b10_11_one_liter_is_gauge_sized() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set_l(1, 15.002); engine.set(10); now += 1000;
  d.open(FuelMenu::Tank); d.press("Units");
  manual_ethanol_e10(d);
  partial(d, 12, 1.0);
  now += 1000; d.dashboard();
  press_fuel(d); assert(d.ui.plan_held());
  now += 2000; d.dashboard();
  press_fuel(d); assert(!d.ui.plan_held());
  settle(d);
  assert(d.ui.model().prefs().history_count == 0);
  d.open(FuelMenu::Tank); assert(same(d.value("Ethanol in tank"), "E10"));
}
// B10-12: one rise isn't counted into two back-to-back fills.
void b10_12_no_hold_while_tiny_fill_watched() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 1); engine.set(10); now += 1000;
  manual_ethanol_e10(d);
  partial(d, 30, 0.5);
  now += 1000; d.dashboard();
  press_fuel(d); now += 2000; d.dashboard(); press_fuel(d);            // +0.5 L, gauge unchanged
  assert(!d.ui.plan_held());
  partial(d, 30, 9);
  now += 1000; d.dashboard();
  press_fuel(d);
  assert(!d.ui.plan_held());
}
// B10-13: Display redraws once a save retry works.
void b10_13_display_redraws_after_retry() {
  FakeEngine engine; Dial d(&engine); MemoryStore store; attach(d, &store);
  d.feed.set(1, 20); engine.set(10); now += 1000; d.dashboard();
  d.open(FuelMenu::Display);
  store.next = methanol::SettingsStore::Saved::Failed;
  d.press("Electric Blue");
  now += 100; d.draw(); present_page(d.ui, 0);
  assert(d.ui.notice() && strstr(d.ui.notice(), "not saved"));
  store.next = methanol::SettingsStore::Saved::Ok;
  bool redrew = false;
  for (int i = 0; i < 240; ++i) {                                      // main.cpp's once-a-second check
    now += 1000; engine.set(10);
    if (d.ui.live_changed() && d.ui.page_needs_live_redraw()) { d.draw(); present_page(d.ui, 0); redrew = true; }
  }
  assert(!d.ui.notice() || !strstr(d.ui.notice(), "not saved"));
  assert(redrew);
}
// B10-14: a fill still short of the plan doesn't say "more fuel".
void b10_14_short_fill_says_less() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(10); now += 1000;
  manual_ethanol_e10(d);
  partial(d, 30, 20);
  now += 1000; d.dashboard();
  press_fuel(d); now += 2000; d.dashboard(); press_fuel(d);
  now += 1000; d.feed.set(2, 25); settle(d);
  now += 1000; d.feed.set(3, 30); settle(d); now += 4000;
  methanol::Dashboard x = d.dashboard();
  assert(!x.footer || !strstr(x.footer, "More fuel than the plan"));
  now += 1000; d.feed.set(4, 40); settle(d); now += 4000;
  x = d.dashboard();
  assert(same(x.reason, "Pumped as shown?"));
  assert(!x.footer || !strstr(x.footer, "More fuel than the plan"));
}
// B10-15: a held plan from an older record that rounds to nothing is released.
void b10_15_imported_empty_hold_released() {
  MemoryStore store;
  {
    methanol::Workspace w;
    w.state.prefs.target = 40;
    methanol::Workspace::FillMemo m;
    m.flags = methanol::Workspace::FillMemo::Held;
    m.plan_remaining = 59.999; m.plan_final = 60; m.plan_target = 40; m.plan_ethanol = 40;
    m.plan_flex = 0; m.plan_gas = 0; m.plan_gas_pct = 10; m.plan_flex_pct = 75;
    w.set_fill_memo(m);
    store.bytes.resize(methanol::Workspace::PreferenceBytes);
    assert(w.encode(store.bytes.data(), unsigned(store.bytes.size())));
    relabel(store, "MEW9", methanol::Workspace::FillMemo::All2);
  }
  FakeEngine engine; Dial d(&engine); attach(d, &store);
  d.feed.has = true; d.feed.seq = 1;
  d.feed.text = "{\"fuel\":{\"range\":600,\"reserve\":0,\"tanklevel\":59.9992}}";
  engine.set(40); now += 1000; d.dashboard();
  assert(!d.ui.plan_held());
  now += 2000; d.dashboard();
  press_fuel(d);
  assert(d.ui.model().prefs().history_count == 0);
}
// B10-16: "too small" follows the amounts as shown (rounded as a pair).
void b10_16_too_small_follows_display() {
  FakeEngine engine; Dial d(&engine);
  d.feed.has = true; d.feed.seq = 1;
  d.feed.text = "{\"fuel\":{\"range\":600,\"reserve\":0,\"tanklevel\":59.970}}";
  engine.set(40); now += 1000;
  me_prefs p = d.ui.model().prefs(); p.target = 40; assert(d.ui.model().update_prefs(p));
  settle(d, &engine);
  // 0.0037 + 0.0043 gal: each under half a hundredth, 0.00 + 0.01 gal as a pair.
  const methanol::Dashboard x = d.dashboard();
  assert(!same(x.flex, "--") && !same(x.gas, "--"));
  press_fuel(d);
  assert(d.ui.plan_held());
}
// B10-17: No fuel after a mistaken Start/Done keeps a finished estimate.
void b10_17_no_fuel_keeps_estimate() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(10); now += 1000;
  partial(d, 40, 20);
  now += 1000; engine.set(10); d.dashboard();
  press_fuel(d); now += 2000; engine.set(10); d.dashboard(); press_fuel(d);
  now += 1000; d.feed.set(2, 40); engine.set(10); settle(d, &engine);
  drive(d, engine, 37, 200000);
  const double est = d.ui.extras().suggest_flex;
  assert(est > 60);
  now += 1000; d.feed.set(3, 35); settle(d, &engine);                 // driven since
  press_fuel(d); now += 2000; engine.set(37); d.dashboard(); press_fuel(d);  // Start, Done by mistake
  now += 1000; engine.set(37); d.dashboard();
  d.open(FuelMenu::Plan); d.press("No fuel added: plan again");
  assert(d.ui.extras().suggest_flex == est);
}

// ---- 0.4.0-beta.11 review: one test per finding ----
static void reseal(MemoryStore& store, const char* tag, uint32_t keep, uint32_t add) {
  relabel(store, tag, keep);
  unsigned char* f2 = store.bytes.data() + methanol::Workspace::Mew8Bytes - 4;
  uint32_t v = uint32_t(f2[0]) | uint32_t(f2[1]) << 8 | uint32_t(f2[2]) << 16 | uint32_t(f2[3]) << 24;
  v |= add;
  for (unsigned i = 0; i < 4; ++i) f2[i] = (unsigned char)(v >> (i * 8));
  relabel(store, tag, 0xffffffffu);
}
// B11-01: an old message evicted before Manager started over is still screened.
void b11_01_evicted_old_message_screened() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(100, 20); engine.set(10); now += 1000; d.dashboard();
  for (uint64_t s = 101; s <= 118; ++s) { now += 1000; d.feed.set(s, 50); engine.set(10); d.dashboard(); }
  for (uint64_t s = 1; s <= 20; ++s) { now += 1000; d.feed.set(s, 50); engine.set(10); d.dashboard(); }  // restarted
  assert(same(d.dashboard().flex, "--"));
  now += 1000; d.feed.set(100, 20); engine.set(10);
  assert(same(d.dashboard().flex, "--"));
  press_fuel(d); assert(!d.ui.plan_held());
  now += 1000; d.feed.set(21, 50); engine.set(10); d.dashboard();     // the new stream goes on
  for (int i = 0; i < 3; ++i) { now += 1000; engine.set(10); d.dashboard(); }
  d.open(FuelMenu::Tank); assert(same(d.value("Fuel in tank"), "13.21 gal"));
}
// B11-02: fuel used with the pump question unanswered ends the question.
void b11_02_question_ends_when_fuel_used() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(10); now += 1000;
  manual_ethanol_e10(d);
  partial(d, 30, 20);
  now += 1000; d.dashboard();
  press_fuel(d); now += 2000; d.dashboard(); press_fuel(d);
  now += 1000; d.feed.set(2, 40); settle(d);
  assert(same(d.dashboard().reason, "Pumped as shown?"));
  now += 1000; d.feed.set(3, 12);
  for (int i = 0; i < 40; ++i) { now += 3000; d.dashboard(); }
  now += 1000; d.feed.set(4, 35); now += 2000; d.dashboard();        // E10 added, no plan, moments ago
  assert(!same(d.dashboard().reason, "Pumped as shown?"));
  press_fuel(d);
  d.open(FuelMenu::Tank); assert(!same(d.value("Ethanol in tank"), "E30"));
}
// B11-03: No fuel brings back the confirmed fill's pumps and split.
void b11_03_no_fuel_restores_watched_split() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(10); now += 1000;
  manual_ethanol_e10(d);
  partial(d, 30, 20);
  now += 1000; d.dashboard();
  press_fuel(d); now += 2000; d.dashboard(); press_fuel(d);
  now += 1000; d.feed.set(2, 40); settle(d);
  press_fuel(d);                                                     // Yes
  partial(d, 40, 20);
  now += 1000; d.dashboard();
  press_fuel(d); now += 2000; d.dashboard(); press_fuel(d);          // Start, Done by mistake
  now += 1000; d.dashboard();
  d.open(FuelMenu::Plan); d.press("No fuel added: plan again");
  now += 1000; d.feed.set(3, 41); settle(d); now += 4000;            // the gauge corrects
  const methanol::Dashboard x = d.dashboard();
  assert(!x.footer || !strstr(x.footer, "More fuel than the plan"));
  d.open(FuelMenu::Tank); assert(same(d.value("Ethanol in tank"), "E30"));
}
// A verified Auto fill (+20 L at E30, 40 L), saved; its store returned.
static void verified_fill(MemoryStore& store, FakeEngine& engine) {
  Dial d(&engine); attach(d, &store);
  auto_partial_done(d, engine);
  now += 1000; d.feed.set(2, 40); engine.set(10); settle(d, &engine);
  drive(d, engine, 30, 200000);
  assert(d.ui.model().prefs().history[0].status == ME_FILL_VERIFIED);
}
// B11-04: a beta.10 record's verified fill stays closed.
void b11_04_beta10_verified_stays_closed() {
  MemoryStore store; FakeEngine engine;
  verified_fill(store, engine);
  reseal(store, "MEWA", methanol::Workspace::FillMemo::All10, methanol::Workspace::FillMemo::FillOpen);  // as beta.10 left it
  Dial d(&engine); attach(d, &store);
  d.feed.set(1, 50); engine.set(30); now += 1000; d.dashboard();
  d.open(FuelMenu::Tank); d.press("Ethanol source");                 // Manual
  drive(d, engine, 30, 30000);
  assert(near_l(d.ui.extras().observed[0], 20));
}
// B11-05: a pending blend in a beta.10 record takes the stricter wait.
void b11_05_beta10_pending_waits() {
  MemoryStore store; load_record(store, kB7Pending);
  FakeEngine engine;
  {
    Dial d(&engine); attach(d, &store);
    d.feed.set(1, 40); engine.set(30); now += 1000; d.dashboard();
    d.open(FuelMenu::Plan); d.press("No fuel added: plan again");
    d.open(FuelMenu::Tank); d.press("Ethanol source");               // Auto: saved
  }
  relabel(store, "MEWA", methanol::Workspace::FillMemo::All10);      // as beta.10 saved it
  Dial d(&engine); attach(d, &store);
  d.feed.set(1, 40); engine.set(30); now += 1000; d.dashboard();
  drive(d, engine, 30, 36000);
  press_fuel(d);
  assert(!d.ui.plan_held());
}
// B11-06: a beta.10 record's held plan keeps a large rise (from Rose).
void b11_06_beta10_held_rise_kept() {
  MemoryStore store; FakeEngine engine;
  {
    Dial d(&engine); attach(d, &store);
    d.feed.set(1, 1); engine.set(10); now += 1000;
    manual_ethanol_e10(d);
    partial(d, 30, 0.5);
    now += 1000; d.dashboard();
    press_fuel(d); assert(d.ui.plan_held());
    now += 2000; d.feed.set(2, 10); d.dashboard();
    for (int i = 0; i < 8; ++i) { now += 3000; d.dashboard(); }
    d.feed.set(3, 1);
    for (int i = 0; i < 3; ++i) { now += 2000; d.dashboard(); }
  }
  relabel(store, "MEWA", methanol::Workspace::FillMemo::All10);      // no HeldRise in beta.10
  Dial d(&engine); attach(d, &store);
  d.feed.set(1, 1); now += 1000; d.dashboard();
  now += 1500; d.dashboard();
  press_fuel(d); assert(!d.ui.plan_held());
  settle(d); now += 4000; d.dashboard();
  now += 1000; d.feed.set(2, 10); settle(d); now += 4000; d.dashboard();
  d.open(FuelMenu::Tank); assert(!same(d.value("Ethanol in tank"), "E30"));
}
// B11-07: Plan-page Done waits for a tiny fill's level, as Start does.
void b11_07_done_waits_for_tiny_fill() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 1); engine.set(10); now += 1000;
  manual_ethanol_e10(d);
  partial(d, 30, 0.5);
  now += 1000; d.dashboard();
  press_fuel(d); now += 2000; d.dashboard(); press_fuel(d);
  assert(d.ui.model().prefs().history_count == 1);
  partial(d, 30, 9);
  now += 1000; d.dashboard();
  d.open(FuelMenu::Plan); d.press("Done fueling: update tank");
  assert(d.ui.notice() && strstr(d.ui.notice(), "still settling"));
  now += 1000; d.feed.set(2, 10); settle(d); now += 4000; d.dashboard();  // the rise is the first fill's
  assert(d.ui.model().prefs().history_count == 1);
}
// B11-08: a refill after fuel was used isn't credited to the earlier fill.
void b11_08_refill_not_credited_to_check() {
  FakeEngine engine; Dial d(&engine);
  auto_partial_done(d, engine);
  now += 1000; d.feed.set(2, 40); engine.set(10); settle(d, &engine);
  engine.fail(methanol::engine::Status::NoChannel);
  now += 1000; d.feed.set(3, 12);
  for (int i = 0; i < 40; ++i) { now += 3000; d.dashboard(); }
  now += 1000; d.feed.set(4, 35); settle(d);                          // E10 added, no plan
  drive(d, engine, 17, 180000);
  const me_prefs& p = d.ui.model().prefs();
  assert(!(p.history_count && p.history[0].status == ME_FILL_VERIFIED));
  assert(d.ui.extras().suggest_flex < 0);
}
// B11-09: a Manual value carried through beta.10's record needs entering once.
void b11_09_beta10_manual_needs_entry() {
  MemoryStore store;
  {
    MemoryStore old; load_record(old, kB8FromB7);
    methanol::Workspace w; assert(w.decode(old.bytes.data(), unsigned(old.bytes.size())));
    w.state.prefs.ethanol_manual = 1;
    w.state.manual_ethanol = 10; w.state.manual_ethanol_set = 1;
    store.bytes.resize(methanol::Workspace::PreferenceBytes);
    assert(w.encode(store.bytes.data(), unsigned(store.bytes.size())));
    relabel(store, "MEWA", methanol::Workspace::FillMemo::All2);
  }
  FakeEngine engine; Dial d(&engine); attach(d, &store);
  d.feed.set(1, 40); engine.set(30); now += 1000; d.dashboard();
  partial(d, 30, 20);
  now += 1000; d.dashboard();
  press_fuel(d);
  assert(!d.ui.plan_held());
}
// B11-10: a 0.500 L rise is measured whatever the decimals.
void b11_10_half_liter_from_any_baseline() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set_l(1, 15.516); engine.set(10); now += 1000;
  manual_ethanol_e10(d);
  partial(d, 24, 5);
  now += 1000; d.dashboard();
  press_fuel(d); now += 2000; d.dashboard(); press_fuel(d);
  now += 1000; d.feed.set_l(2, 16.016);
  for (int i = 0; i < 16; ++i) { now += 3000; d.dashboard(); }       // 48 s
  assert(d.ui.model().prefs().history_count == 1);
}
// B11-10: a 2.000 L drop closes the fill whatever the decimals.
void b11_10_two_liter_drop_from_any_baseline() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set_l(1, 22.001); engine.set(10); now += 1000;
  manual_ethanol_e10(d);
  partial(d, 30, 10);
  now += 1000; d.dashboard();
  press_fuel(d); now += 2000; d.dashboard(); press_fuel(d);
  now += 1000; d.feed.set_l(2, 32.001); settle(d);
  now += 1000; d.feed.set_l(3, 30.001);
  for (int i = 0; i < 20; ++i) { now += 3000; d.dashboard(); }       // 60 s
  now += 1000; d.feed.set_l(4, 38.001); settle(d); now += 4000; d.dashboard();
  assert(near_l(d.ui.extras().observed[0], 10));
}
// B11-11: two presses in one batch can't save a value never shown.
void b11_11_editor_needs_a_frame() {
  FakeEngine engine; Dial d(&engine);                                 // the engine never answers
  d.feed.set(1, 20); now += 1000; d.dashboard();
  d.open(FuelMenu::Tank); d.press("Ethanol source");                 // Manual
  assert(same(d.value("Ethanol in tank"), "Not entered"));
  while (!same(d.focused(), "Ethanol in tank")) d.key(kNavNext);
  const NavEvent sel = {kNavSelect, 0, 0};
  now += 50;
  assert(!d.ui.edit(sel));
  const Action a = handle(d.page, sel, d.renderer); assert(a.kind == Action::kChoose);
  d.ui.select(a.index);                                              // opens the editor
  d.ui.edit(sel);                                                    // the second press, same batch
  assert(!d.ui.model().state.manual_ethanol_set);
}
// B11-12: Display redraws after a retry, also after leaving and coming back.
void b11_12_display_redraws_after_reentry() {
  FakeEngine engine; Dial d(&engine); MemoryStore store; attach(d, &store);
  d.feed.set(1, 20); engine.set(10); now += 1000; d.dashboard();
  d.open(FuelMenu::Display);
  store.next = methanol::SettingsStore::Saved::Failed;
  d.press("Electric Blue");
  now += 100; d.draw(); present_page(d.ui, 0);
  d.open(FuelMenu::Tank); d.open(FuelMenu::Display); present_page(d.ui, 0);
  assert(strstr(d.ui.save_line(), "could not be saved"));
  store.next = methanol::SettingsStore::Saved::Ok;
  bool redrew = false;
  for (int i = 0; i < 240; ++i) {
    now += 1000; engine.set(10);
    if (d.ui.live_changed() && d.ui.page_needs_live_redraw()) { d.draw(); present_page(d.ui, 0); redrew = true; }
  }
  assert(!strstr(d.ui.save_line(), "could not be saved"));
  assert(redrew);
}
// B11-13: the "still settling" message clears once the wait is over.
void b11_13_settling_notice_clears() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 1); engine.set(10); now += 1000;
  manual_ethanol_e10(d);
  partial(d, 30, 0.5);
  now += 1000; d.dashboard();
  press_fuel(d); now += 2000; d.dashboard(); press_fuel(d);
  partial(d, 30, 9);
  now += 1000; d.dashboard();
  press_fuel(d); assert(!d.ui.plan_held());
  for (int i = 0; i < 20; ++i) { now += 3000; d.dashboard(); }       // 60 s, level unchanged
  const methanol::Dashboard x = d.dashboard();
  assert(!x.footer || !strstr(x.footer, "still settling"));
}

// ---- 0.4.0-beta.12 review: one test per finding ----
static const methanol::engine::Status kNoE = methanol::engine::Status::NoChannel;
static void quiet(Dial& d, unsigned seconds) { for (unsigned i = 0; i < seconds; i += 3) { now += 3000; d.dashboard(); } }
static void enter_level(Dial& d, double liters) {                    // Manual level, typed in liters
  me_prefs p = d.ui.model().prefs(); p.units = 1; assert(d.ui.model().update_prefs(p));
  d.open(FuelMenu::Tank); d.press("Fuel in tank"); d.turn(-200); d.turn(int(liters / 0.5 + .5)); d.key(kNavSelect);
}
static bool verified(Dial& d) {
  const me_prefs& p = d.ui.model().prefs();
  return p.history_count && p.history[0].status == ME_FILL_VERIFIED;
}
// B12-01: after a feed restart, an old level can't come back as the next sample.
void b12_01_old_level_after_restart() {
  for (int variant = 0; variant < 2; ++variant) {
    FakeEngine engine; Dial d(&engine);
    const uint64_t old0 = variant ? 100 : 21;
    d.feed.set(old0, 20); engine.set(10); now += 1000; d.dashboard();
    if (!variant) for (uint64_t s = 22; s <= 39; ++s) { now += 1000; d.feed.set(s, 50); engine.set(10); d.dashboard(); }
    else { now += 1000; d.feed.set(100, 50); engine.set(10); d.dashboard(); }
    for (uint64_t s = 1; s <= 20; ++s) { now += 1000; d.feed.set(s, 50); engine.set(10); d.dashboard(); }
    if (variant) {  // B16-01: two messages numbered 100 disagree: neither is planned with
      assert(same(d.dashboard().reason, "Checking fuel level"));
      press_fuel(d); assert(!d.ui.plan_held());
      continue;
    }
    d.open(FuelMenu::Tank); assert(same(d.value("Fuel in tank"), "13.21 gal"));
    now += 1000; d.feed.set(variant ? 101 : 21, 20); engine.set(10); d.dashboard();   // the old 20 L
    press_fuel(d); assert(!d.ui.plan_held());
    now += 1000; d.feed.set(variant ? 102 : 22, 50); engine.set(10); d.dashboard();    // the feed goes on
    for (int i = 0; i < 12; ++i) { now += 1000; engine.set(10); d.dashboard(); }
    d.open(FuelMenu::Tank); assert(same(d.value("Fuel in tank"), "13.21 gal"));
  }
}
// B12-06: gaps in a restarted feed's sequence don't stall the fill's measurement.
void b12_06_gapped_restart_settles() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(60000, 20); engine.set(10); now += 1000;
  partial(d, 30, 20);
  now += 1000; engine.set(10); d.dashboard();
  press_fuel(d); now += 2000; engine.set(10); d.dashboard(); press_fuel(d);
  for (uint64_t s = 1; s < 360; s += 2) { now += 1000; d.feed.set(s, 40); engine.set(30); d.dashboard(); }
  // B16-01: the restarted feed's 40 L is unconfirmed: the fill isn't measured
  // from it, and the dashboard says why.
  assert(d.ui.model().prefs().history_count == 0 && same(d.dashboard().reason, "Checking fuel level"));
  // Entering the level by hand measures it.
  d.open(FuelMenu::Tank); d.press("Fuel level"); assert(same(d.value("Fuel level"), "Manual"));
  assert(!same(d.dashboard().reason, "Checking fuel level"));
}
// B12-07: 200 mL of gauge motion settles whatever the decimals.
void b12_07_band_in_milliliters() {
  FakeEngine engine; Dial d(&engine);
  auto_partial_done(d, engine);
  for (uint64_t s = 2; s < 120; ++s) { now += 1000; d.feed.set_l(s, s % 2 ? 40.2 : 40.0); engine.set(30); d.dashboard(); }
  assert(d.ui.model().prefs().history_count == 1);
}
// B12-10: the +2 L matching limit is exact whatever the starting decimals.
void b12_10_match_in_milliliters() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set_l(1, 10.2); engine.set(10); now += 1000;
  partial(d, 30, 20);
  now += 1000; engine.set(10); d.dashboard();
  press_fuel(d); now += 2000; engine.set(10); d.dashboard(); press_fuel(d);
  now += 1000; d.feed.set_l(2, 32.2); engine.set(10); settle(d, &engine);
  const me_prefs& p = d.ui.model().prefs();
  assert(p.history_count == 1 && p.history[0].status != ME_FILL_UNVERIFIED);
}
// B12-02: after a restart, a refill made while closed never verifies the earlier fill.
static void b12_02_run(bool refill) {
  MemoryStore store; FakeEngine engine;
  {
    Dial d(&engine); attach(d, &store);
    auto_partial_done(d, engine);
    now += 1000; d.feed.set(2, 40); engine.set(10); settle(d, &engine);
    if (refill) { engine.fail(kNoE); now += 1000; d.feed.set(3, 12); quiet(d, 135); }
  }
  FakeEngine e2; Dial r(&e2); attach(r, &store);
  now += 1000; r.feed.set(1, refill ? 35 : 40); e2.set(refill ? 17 : 30); r.dashboard();
  drive(r, e2, refill ? 17 : 30, 200000);
  assert(verified(r) == !refill);
  if (refill) assert(r.ui.extras().suggest_flex < 0);
}
void b12_02_restart_refill_not_credited() { b12_02_run(true); b12_02_run(false); }
// B12-03: the same without a restart, the engine answering throughout.
void b12_03_refill_after_check_started() {
  FakeEngine engine; Dial d(&engine);
  auto_partial_done(d, engine);
  now += 1000; d.feed.set(2, 40); engine.set(10); settle(d, &engine);
  drive(d, engine, 30, 32000);
  assert(d.ui.extras().check == 2);
  now += 1000; d.feed.set(3, 12); drive(d, engine, 30, 30000);
  now += 1000; d.feed.set(4, 35); drive(d, engine, 17, 180000);
  assert(!verified(d) && d.ui.extras().suggest_flex < 0);
}
// B12-04: fuel used before a Done's fill was seen: a later refill isn't that fill.
void b12_04_refill_after_unseen_fill() {
  FakeEngine engine; Dial d(&engine);
  auto_partial_done(d, engine);
  engine.fail(kNoE);
  now += 1000; d.feed.set(2, 5); quiet(d, 135);
  now += 1000; d.feed.set(3, 40); settle(d);
  drive(d, engine, 17, 185000);
  assert(!verified(d) && !near_l(d.ui.extras().observed[0], 20));
}
// B12-05: switching the level to Manual doesn't let a refill verify the earlier fill.
void b12_05_manual_level_refill() {
  for (int entered = 0; entered < 2; ++entered) {
    FakeEngine engine; Dial d(&engine);
    auto_partial_done(d, engine);
    now += 1000; d.feed.set(2, 40); engine.set(10); settle(d, &engine);
    engine.fail(kNoE);
    now += 1000; d.feed.set(3, 12); quiet(d, 120);
    d.open(FuelMenu::Tank); d.press("Fuel level");                   // Manual
    if (entered) enter_level(d, 35);
    drive(d, engine, 17, 185000);
    assert(!verified(d) && d.ui.extras().suggest_flex < 0);
  }
}
// B12-16: an old "Pumped as shown?" can't be answered after typed-in use and refill.
void b12_16_manual_entries_end_question() {
  FakeEngine engine; Dial d(&engine); manual_partial_to_40(d, engine);
  settle(d, &engine);
  assert(same(d.dashboard().reason, "Pumped as shown?"));
  d.open(FuelMenu::Tank); d.press("Fuel level");                     // Manual
  enter_level(d, 12); enter_level(d, 35);
  d.open(FuelMenu::Plan); assert(!d.has("Yes, pumped as shown"));
  d.open(FuelMenu::Tank); assert(!same(d.value("Ethanol in tank"), "E30"));
}
// B12-17: a refill without Start fill makes Manual ethanol need entering again.
void b12_17_unlogged_refill() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(10); now += 1000;
  manual_ethanol_e10(d);
  quiet(d, 30);
  now += 1000; d.feed.set(2, 40); quiet(d, 48);
  partial(d, 30, 20);
  now += 1000; d.dashboard();
  press_fuel(d); assert(!d.ui.plan_held());
  d.open(FuelMenu::Tank); assert(!same(d.value("Ethanol in tank"), "E10"));
}
// B12-11: Done never says the tank was updated while its blend is still unknown.
void b12_11_done_notice_follows_state() {
  for (int manual = 0; manual < 2; ++manual) {
    FakeEngine engine; Dial d(&engine);
    d.feed.set(1, 20); engine.set(10); now += 1000;
    if (manual) manual_ethanol_e10(d);
    partial(d, 30, 20);
    now += 1000; engine.set(10); d.dashboard();
    press_fuel(d); assert(d.ui.plan_held());
    now += 1000; d.feed.set(2, 40); for (int i = 0; i < 8; ++i) { now += 3000; engine.set(10); d.dashboard(); }
    d.open(FuelMenu::Plan); d.press("Done fueling: update tank");
    assert(!d.ui.notice() || !strstr(d.ui.notice(), "Tank updated"));
  }
}
// B12-12: "Fuel added since" goes once the wait for ethanol has ended.
void b12_12_added_since_clears() {
  FakeEngine engine; Dial d(&engine);
  auto_partial_done(d, engine);
  now += 1000; d.feed.set(2, 40); engine.set(10); settle(d, &engine);
  engine.fail(kNoE);
  now += 1000; d.feed.set(3, 12); quiet(d, 120);
  now += 1000; d.feed.set(4, 35); settle(d);
  drive(d, engine, 17, 310000);
  const methanol::Dashboard x = d.dashboard();
  assert(!x.footer || !strstr(x.footer, "Fuel added since"));
}
// Station 1's E69 estimate (E40 planned, engine E37), on the Pumps page.
static void pump_estimate(Dial& d, FakeEngine& engine) {
  d.feed.set(1, 20); engine.set(10); now += 1000;
  for (int i = 0; i < 4; ++i) d.ui.dashboard_event(kNavNext);
  (d.dashboard(), d.ui.dashboard_event(kNavSelect)); assert(d.ui.plan_held());
  now += 2000; d.feed.set(3, 60); engine.set(10); d.dashboard();
  now += 2000; engine.set(10);
  (d.dashboard(), d.ui.dashboard_event(kNavSelect)); assert(!d.ui.plan_held());
  settle(d, &engine);
  drive(d, engine, 30, 5000);
  drive(d, engine, 37, 125000);
  d.open(FuelMenu::Pumps); assert(d.has("Pumped as planned? Flex E69"));
}
// B12-09: an estimate never shown can't change the station's pump.
void b12_09_unseen_estimate() {
  FakeEngine engine; Dial d(&engine); pump_estimate(d, engine);
  d.open(FuelMenu::Tank); present_page(d.ui, 0);                      // the Tank page on screen
  d.open(FuelMenu::Pumps);                                             // built, never shown
  d.ui.select(d.row("Pumped as planned? Flex E69"));
  assert(same(d.value("Flex fuel pump"), "E75") && d.ui.extras().suggest_flex >= 0);
  present_page(d.ui, 0);
  d.press("Pumped as planned? Flex E69");                              // shown: it applies
  assert(same(d.value("Flex fuel pump"), "E69"));
}
// B12-18: no estimate when flex is too small a share of the fill.
void b12_18_small_flex_share() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(10); now += 1000;
  partial(d, 15, 40);
  now += 1000; engine.set(10); d.dashboard();
  press_fuel(d); now += 2000; d.feed.set(2, 60); engine.set(10); d.dashboard(); press_fuel(d);
  settle(d, &engine);
  drive(d, engine, 13, 210000);
  assert(d.ui.extras().suggest_flex < 0);
}
// B12-19: No fuel doesn't bring back an estimate for pumps edited meanwhile.
void b12_19_edited_estimate_stays_gone() {
  FakeEngine engine; Dial d(&engine); pump_estimate(d, engine);
  now += 1000; d.feed.set(4, 35); settle(d, &engine);
  press_fuel(d); now += 2000; engine.set(37); d.dashboard(); press_fuel(d);   // Start, Done by mistake
  d.open(FuelMenu::Pumps);
  d.press("Flex fuel pump"); d.turn(1); d.key(kNavSelect);
  d.press("Flex fuel pump"); d.turn(-1); d.key(kNavSelect);
  assert(same(d.value("Flex fuel pump"), "E75"));
  d.open(FuelMenu::Plan); d.press("No fuel added: plan again");
  d.open(FuelMenu::Pumps); assert(!d.has("Pumped as planned? Flex E69"));
}
// B12-08: a beta.11/12 record (MEWB) gets the same care as a beta.10 one.
void b12_08_beta11_records() {
  {  // a verified fill stays closed
    MemoryStore store; FakeEngine engine;
    verified_fill(store, engine);
    reseal(store, "MEWB", methanol::Workspace::FillMemo::All11, methanol::Workspace::FillMemo::FillOpen);
    Dial d(&engine); attach(d, &store);
    d.feed.set(1, 50); engine.set(30); now += 1000; d.dashboard();
    d.open(FuelMenu::Tank); d.press("Ethanol source");
    drive(d, engine, 30, 30000);
    assert(near_l(d.ui.extras().observed[0], 20));
  }
  {  // a pending wait takes the stricter rule
    MemoryStore store; load_record(store, kB7Pending);
    FakeEngine engine;
    {
      Dial d(&engine); attach(d, &store);
      d.feed.set(1, 40); engine.set(30); now += 1000; d.dashboard();
      d.open(FuelMenu::Plan); d.press("No fuel added: plan again");
      d.open(FuelMenu::Tank); d.press("Ethanol source");
    }
    relabel(store, "MEWB", methanol::Workspace::FillMemo::All11 & ~methanol::Workspace::FillMemo::LegacyPending);
    Dial d(&engine); attach(d, &store);
    d.feed.set(1, 40); engine.set(30); now += 1000; d.dashboard();
    drive(d, engine, 30, 36000);
    press_fuel(d); assert(!d.ui.plan_held());
  }
  {  // a rise seen while a small plan was held (Rose, no HeldRise) is kept
    MemoryStore store; FakeEngine engine;
    {
      Dial d(&engine); attach(d, &store);
      d.feed.set(1, 1); engine.set(10); now += 1000;
      manual_ethanol_e10(d);
      partial(d, 30, 0.5);
      now += 1000; d.dashboard();
      press_fuel(d); assert(d.ui.plan_held());
      now += 2000; d.feed.set(2, 10); d.dashboard();
      for (int i = 0; i < 8; ++i) { now += 3000; d.dashboard(); }
      d.feed.set(3, 1);
      for (int i = 0; i < 3; ++i) { now += 2000; d.dashboard(); }
    }
    relabel(store, "MEWB", methanol::Workspace::FillMemo::All11 & ~methanol::Workspace::FillMemo::HeldRise);
    Dial d(&engine); attach(d, &store);
    d.feed.set(1, 1); now += 1000; d.dashboard();
    now += 1500; d.dashboard();
    press_fuel(d); assert(!d.ui.plan_held());
    settle(d); now += 4000; d.dashboard();
    now += 1000; d.feed.set(2, 10); settle(d); now += 4000; d.dashboard();
    d.open(FuelMenu::Tank); assert(!same(d.value("Ethanol in tank"), "E30"));
  }
  {  // a Manual value carried through needs entering
    MemoryStore store;
    {
      MemoryStore old; load_record(old, kB8FromB7);
      methanol::Workspace w; assert(w.decode(old.bytes.data(), unsigned(old.bytes.size())));
      w.state.prefs.ethanol_manual = 1; w.state.manual_ethanol = 10; w.state.manual_ethanol_set = 1;
      store.bytes.resize(methanol::Workspace::PreferenceBytes);
      assert(w.encode(store.bytes.data(), unsigned(store.bytes.size())));
      relabel(store, "MEWB", methanol::Workspace::FillMemo::All2);
    }
    FakeEngine engine; Dial d(&engine); attach(d, &store);
    d.feed.set(1, 40); engine.set(30); now += 1000; d.dashboard();
    partial(d, 30, 20); now += 1000; d.dashboard();
    press_fuel(d); assert(!d.ui.plan_held());
  }
}

// ---- 0.4.0-beta.13 review: failure and control cases per finding ----
// B13-01: neither one nor two stale levels after a feed restart authorize a recipe;
// a genuine recovery with gaps in its numbers still counts.
void b13_01_stale_levels_after_restart() {
  for (int stale = 1; stale <= 2; ++stale) {
    FakeEngine engine; Dial d(&engine);
    d.feed.set(21, 20); engine.set(10); now += 1000; d.dashboard();
    now += 1000; d.feed.set(22, 20); engine.set(10); d.dashboard();
    for (uint64_t s = 23; s <= 42; ++s) { now += 1000; d.feed.set(s, 50); engine.set(10); d.dashboard(); }
    for (uint64_t s = 1; s <= 20; ++s) { now += 1000; d.feed.set(s, 50); engine.set(10); d.dashboard(); }
    press_fuel(d); assert(!d.ui.plan_held());
    for (int k = 0; k < stale; ++k) { now += 1000; d.feed.set(21 + k, 20); engine.set(10); d.dashboard(); }
    press_fuel(d); assert(!d.ui.plan_held());
    d.open(FuelMenu::Tank); assert(same(d.value("Fuel in tank"), "13.21 gal"));
  }
  {  // a new level, numbers with gaps: B16-01: unconfirmed, whatever its count or time
    FakeEngine engine; Dial d(&engine);
    d.feed.set(500, 50); engine.set(10); now += 1000; d.dashboard();
    for (uint64_t s = 1; s <= 30; s += 2) { now += 1000; d.feed.set(s, 50); engine.set(10); d.dashboard(); }
    for (uint64_t s = 31; s <= 61; s += 2) { now += 1000; d.feed.set(s, 30); engine.set(10); d.dashboard(); }
    assert(same(d.dashboard().reason, "Checking fuel level"));
    d.open(FuelMenu::Tank); assert(same(d.value("Fuel in tank"), "13.21 gal"));
  }
}
// B13-02: a refill made while the app was closed never verifies the earlier
// fill, below, at or above its level; with no refill the check carries on.
static void b13_02_run(int to, unsigned e, bool restart, bool expect_verified) {
  MemoryStore store; FakeEngine engine;
  Dial d(&engine); attach(d, &store);
  auto_partial_done(d, engine);
  now += 1000; d.feed.set(2, 40); engine.set(10); settle(d, &engine);
  if (to != 40 || !expect_verified) { engine.fail(kNoE); now += 1000; d.feed.set(3, 12); quiet(d, 135); }
  if (!restart) {
    now += 1000; d.feed.set(4, to); engine.set(e); settle(d, &engine);
    drive(d, engine, e, 200000);
    assert(verified(d) == expect_verified);
    return;
  }
  FakeEngine e2; Dial r(&e2); attach(r, &store);
  now += 1000; r.feed.set(1, to); e2.set(e); r.dashboard();
  drive(r, e2, e, 200000);
  assert(verified(r) == expect_verified);
  if (!expect_verified) assert(r.ui.extras().suggest_flex < 0);
}
void b13_02_restart_refill_to_peak() {
  b13_02_run(40, 16, true, false);    // back to the fill's level
  b13_02_run(35, 17, true, false);    // below it
  b13_02_run(45, 15, true, false);    // above it
  b13_02_run(40, 16, false, false);   // control: the same without a restart
  b13_02_run(40, 30, true, true);     // control: restart, nothing used or added
}
// B13-03: Manual ethanol isn't used after a refill nobody logged, early or
// after a restart; ordinary use and brief noise leave it in use.
void b13_03_unlogged_refill_early_and_restart() {
  {  // early: the 40 L reading not settled yet
    FakeEngine engine; Dial d(&engine);
    d.feed.set(1, 20); engine.set(10); now += 1000;
    manual_ethanol_e10(d); quiet(d, 30);
    partial(d, 30, 20);
    now += 1000; d.feed.set(2, 40); d.dashboard(); now += 1000; d.dashboard();
    press_fuel(d); assert(!d.ui.plan_held());
  }
  {  // restart: closed at 20 L, relaunched at 40 L
    MemoryStore store; FakeEngine engine;
    {
      Dial d(&engine); attach(d, &store);
      d.feed.set(1, 20); engine.set(10); now += 1000;
      manual_ethanol_e10(d); quiet(d, 30);
      partial(d, 30, 20); now += 1000; d.dashboard();
    }
    Dial r(&engine); attach(r, &store);
    now += 1000; r.feed.set(1, 40); r.dashboard();
    for (int i = 0; i < 10; ++i) { now += 3000; r.dashboard(); }      // 30 s at 40 L
    press_fuel(r); assert(!r.ui.plan_held());
    r.open(FuelMenu::Tank); assert(!same(r.value("Ethanol in tank"), "E10"));
  }
  {  // control: fuel used, and a brief higher reading, keep E10 in use
    FakeEngine engine; Dial d(&engine);
    d.feed.set(1, 30); engine.set(10); now += 1000;
    manual_ethanol_e10(d); quiet(d, 30);
    now += 1000; d.feed.set(2, 20); quiet(d, 30);                      // driven
    now += 1000; d.feed.set_l(3, 20.6); d.dashboard(); now += 1000; d.feed.set(4, 20); quiet(d, 30);
    partial(d, 30, 20); now += 1000; d.dashboard();
    press_fuel(d); assert(d.ui.plan_held());
  }
}

// ---- 0.4.0-beta.14 review: failure and control cases per finding ----
static bool shows(const methanol::Dashboard& dash, const char* amount) {
  return std::string(dash.flex).find(amount) != std::string::npos || std::string(dash.gas).find(amount) != std::string::npos;
}
// B14-01: one stale message left in the feed, reread for 35 s, never counts.
void b14_01_one_stale_snapshot_reread() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(21, 20); engine.set(10); now += 1000; d.dashboard();
  now += 1000; d.feed.set(22, 20); engine.set(10); d.dashboard();
  for (uint64_t s = 23; s <= 42; ++s) { now += 1000; d.feed.set(s, 50); engine.set(10); d.dashboard(); }
  for (uint64_t s = 1; s <= 20; ++s) { now += 1000; d.feed.set(s, 50); engine.set(10); d.dashboard(); }
  now += 1000; d.feed.set(21, 20); engine.set(10); d.dashboard();
  for (int i = 0; i < 35; ++i) { now += 1000; engine.set(10); d.dashboard(); }   // the same message, reread
  press_fuel(d); assert(!d.ui.plan_held());
  d.open(FuelMenu::Tank); assert(same(d.value("Fuel in tank"), "13.21 gal"));
}
// B14-02: closed with Manual E10 before the first level settled, refilled while
// closed: E10 isn't used. Control: a settled baseline, no refill, keeps E10.
void b14_02_close_before_first_settle() {
  {
    MemoryStore store; FakeEngine engine;
    {
      Dial d(&engine); attach(d, &store);
      d.feed.set(1, 20); engine.set(10); now += 1000;
      manual_ethanol_e10(d); partial(d, 30, 20); now += 1000; d.dashboard();   // closed within the settle
      methanol::Workspace saved; assert(!store.bytes.empty() && saved.decode(store.bytes.data(), unsigned(store.bytes.size())));
      // The earliest reading is kept as the level to compare with (beta.14 kept none).
      assert(!memcmp(store.bytes.data(), "MEWF", 4) && saved.fill_memo().v13 && saved.fill_memo().low >= 0 &&
             saved.fill_memo().low <= 20);
    }
    Dial r(&engine); attach(r, &store);
    now += 1000; r.feed.set(1, 40); r.dashboard(); quiet(r, 30);
    partial(r, 30, 20); now += 1000; r.dashboard();
    press_fuel(r); assert(!r.ui.plan_held());
    r.open(FuelMenu::Tank); assert(!same(r.value("Ethanol in tank"), "E10"));
  }
  {  // no level read at all before closing: nothing to compare with
    MemoryStore store; FakeEngine engine;
    {
      Dial d(&engine); attach(d, &store);
      engine.set(10); now += 1000; d.dashboard();
      d.open(FuelMenu::Tank); d.press("Ethanol source"); d.press("Ethanol in tank"); d.key(kNavSelect);
      assert(!store.bytes.empty());
    }
    Dial r(&engine); attach(r, &store);
    now += 1000; r.feed.set(1, 40); r.dashboard(); quiet(r, 30);
    r.open(FuelMenu::Tank); assert(!same(r.value("Ethanol in tank"), "E10"));
  }
  {
    MemoryStore store; FakeEngine engine;
    {
      Dial d(&engine); attach(d, &store);
      d.feed.set(1, 20); engine.set(10); now += 1000;
      manual_ethanol_e10(d); quiet(d, 30); partial(d, 30, 20); now += 1000; d.dashboard();
    }
    Dial r(&engine); attach(r, &store);
    now += 1000; r.feed.set(1, 20); r.dashboard(); quiet(r, 30);
    partial(r, 30, 20); now += 1000; r.dashboard();
    press_fuel(r); assert(r.ui.plan_held());
  }
}
// B14-03: while a rise is unsettled the dashboard shows no pump amounts; a
// brief blip brings the plan back without entering E% again.
void b14_03_dashboard_hides_amounts_during_rise() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(10); now += 1000;
  manual_ethanol_e10(d); quiet(d, 30); partial(d, 30, 20);
  now += 1000; assert(shows(d.dashboard(), "3.25"));                   // this harness's plan: 3.25 + 2.03 gal
  now += 1000; d.feed.set(2, 40); d.dashboard(); now += 1000;
  const methanol::Dashboard during = d.dashboard();
  assert(!shows(during, "gal"));   // beta.14 showed 4.88 + 0.40 gal: the 40 L plan with the old E10
  now += 1000; d.feed.set(3, 20); quiet(d, 30);                        // it was a blip
  assert(shows(d.dashboard(), "3.25"));
  d.open(FuelMenu::Tank); assert(same(d.value("Ethanol in tank"), "E10"));
}
// B14-04: slow use alone doesn't save every sample; a refill after a
// restart is still caught.
void b14_04_slow_use_saves_rarely() {
  MemoryStore store; FakeEngine engine;
  double level = 30;
  {
    Dial d(&engine); attach(d, &store);
    d.feed.set(1, 30); engine.set(10); now += 1000;
    manual_ethanol_e10(d); quiet(d, 30);
    const int before = store.saves;
    for (uint64_t s = 2; s <= 61; ++s) { level -= .005; now += 1000; d.feed.set_l(s, level); d.dashboard(); }
    assert(store.saves - before <= 3);
  }
  {  // control: restarted with nothing added, E10 is still used
    MemoryStore copy = store;
    Dial r(&engine); attach(r, &copy);
    now += 1000; r.feed.set_l(1, level); r.dashboard(); quiet(r, 30);
    partial(r, 30, 20); now += 1000; r.dashboard();
    press_fuel(r); assert(r.ui.plan_held());
  }
  Dial r(&engine); attach(r, &store);
  now += 1000; r.feed.set_l(1, level + 2.5); r.dashboard(); quiet(r, 30);
  partial(r, 30, 20); now += 1000; r.dashboard();
  press_fuel(r); assert(!r.ui.plan_held());
}

// ---- 0.4.0-beta.15 review: failure and control cases per finding ----
static void old_then_new(Dial& d, FakeEngine& engine, unsigned a, unsigned b, uint64_t last_old, unsigned now_l) {
  d.feed.set(21, a); engine.set(10); now += 1000; d.dashboard();
  now += 1000; d.feed.set(22, a); engine.set(10); d.dashboard();
  for (uint64_t s = 23; s <= last_old; ++s) { now += 1000; d.feed.set(s, b); engine.set(10); d.dashboard(); }
  for (uint64_t s = 1; s <= 20; ++s) { now += 1000; d.feed.set(s, now_l); engine.set(10); d.dashboard(); }
}
static void sit(Dial& d, FakeEngine& engine, int seconds) { for (int i = 0; i < seconds; ++i) { now += 1000; engine.set(10); d.dashboard(); } }
// B15-01: no old sample authorizes a fill: a remembered one reread, or two 11 s apart.
void b15_01_old_samples_never_count() {
  {
    FakeEngine engine; Dial d(&engine);
    old_then_new(d, engine, 20, 50, 28, 50);
    now += 1000; d.feed.set(21, 20); sit(d, engine, 35);
    press_fuel(d); assert(!d.ui.plan_held());
    d.open(FuelMenu::Tank); assert(same(d.value("Fuel in tank"), "13.21 gal"));
  }
  {
    FakeEngine engine; Dial d(&engine);
    old_then_new(d, engine, 20, 50, 28, 50);
    now += 1000; d.feed.set(21, 20); sit(d, engine, 11);
    now += 1000; d.feed.set(22, 20); sit(d, engine, 20);
    press_fuel(d); assert(!d.ui.plan_held());
  }
  {  // a new stream that runs on: B16-01: still unconfirmed, until the driver enters it
    FakeEngine engine; Dial d(&engine);
    old_then_new(d, engine, 20, 50, 28, 50);
    for (uint64_t s = 21; s <= 33; ++s) { now += 1000; d.feed.set(s, 30); engine.set(10); d.dashboard(); }
    assert(same(d.dashboard().reason, "Checking fuel level"));
    d.open(FuelMenu::Tank); assert(same(d.value("Fuel in tank"), "13.21 gal"));
    d.press("Fuel level"); assert(same(d.value("Fuel level"), "Manual"));
    assert(!same(d.dashboard().reason, "Checking fuel level"));
  }
}
// B15-02: a level under review shows no recipe, and why.
void b15_02_review_hides_recipe() {
  FakeEngine engine; Dial d(&engine);
  old_then_new(d, engine, 50, 20, 42, 20);
  now += 1000; d.feed.set(21, 50); sit(d, engine, 35);
  const methanol::Dashboard dash = d.dashboard();
  assert(!shows(dash, "gal") && same(dash.reason, "Checking fuel level"));
  press_fuel(d); assert(!d.ui.plan_held());
  for (uint64_t s = 22; s <= 38; ++s) { now += 1000; d.feed.set(s, 50); engine.set(10); d.dashboard(); }
  assert(same(d.dashboard().reason, "Checking fuel level"));   // B16-01: no count of messages settles it
  // The level coming back to the one in use clears it.
  for (uint64_t s = 39; s <= 41; ++s) { now += 1000; d.feed.set(s, 20); engine.set(10); d.dashboard(); }
  assert(!same(d.dashboard().reason, "Checking fuel level"));
}
// B15-03: a refill before the first level settled doesn't use the old Manual E.
void b15_03_refill_before_first_settle() {
  {
    FakeEngine engine; Dial d(&engine);
    d.feed.set(1, 20); engine.set(10); now += 1000;
    manual_ethanol_e10(d); partial(d, 30, 20); now += 1000; d.dashboard();
    now += 1000; d.feed.set(2, 40); d.dashboard(); now += 1000;
    assert(!shows(d.dashboard(), "gal"));
    press_fuel(d); assert(!d.ui.plan_held());
    quiet(d, 30); partial(d, 30, 20); now += 1000; d.dashboard();
    press_fuel(d); assert(!d.ui.plan_held());
  }
  {  // control: a blip back to 20 L keeps E10
    FakeEngine engine; Dial d(&engine);
    d.feed.set(1, 20); engine.set(10); now += 1000;
    manual_ethanol_e10(d); partial(d, 30, 20); now += 1000; d.dashboard();
    now += 1000; d.feed.set(2, 40); d.dashboard();
    now += 1000; d.feed.set(3, 20); quiet(d, 30);
    press_fuel(d); assert(d.ui.plan_held());
  }
}
// B15-04: a restart doesn't credit a later refill to an unmeasured Done.
void b15_04_restart_after_drop() {
  MemoryStore store; FakeEngine engine;
  {
    Dial d(&engine); attach(d, &store);
    auto_partial_done(d, engine);
    now += 1000; d.feed.set(2, 5); engine.fail(kNoE); quiet(d, 135);
  }
  FakeEngine e2; Dial r(&e2); attach(r, &store);
  now += 1000; r.feed.set(1, 5); e2.set(17); r.dashboard();
  now += 1000; r.feed.set(2, 40); settle(r, &e2);
  drive(r, e2, 17, 200000);
  assert(!verified(r) && r.ui.extras().suggest_flex < 0);
}
// B15-05: Manual level picked while a check waits keeps waiting across a restart.
void b15_05_manual_level_restart() {
  MemoryStore store; FakeEngine engine;
  {
    Dial d(&engine); attach(d, &store);
    auto_partial_done(d, engine);
    now += 1000; d.feed.set(2, 40); engine.set(10); settle(d, &engine);
    now += 1000; d.feed.set(3, 12); engine.fail(kNoE); quiet(d, 30);
    d.open(FuelMenu::Tank); d.press("Fuel level");
  }
  FakeEngine e2; Dial r(&e2); attach(r, &store);
  now += 1000; r.feed.set(1, 35); e2.set(17); r.dashboard();
  drive(r, e2, 17, 200000);
  assert(!verified(r) && r.ui.extras().suggest_flex < 0);
}
// B15-06: a refill caught only through the saved level says so.
void b15_06_restart_band_is_said() {
  MemoryStore store; FakeEngine engine;
  {
    Dial d(&engine); attach(d, &store);
    d.feed.set_l(1, 30); engine.set(10); now += 1000;
    manual_ethanol_e10(d); quiet(d, 30);
  }
  Dial r(&engine); attach(r, &store);
  now += 1000; r.feed.set_l(1, 32.2); r.dashboard(); quiet(r, 30);
  assert(std::string(r.dashboard().footer).find("level rose while off") != std::string::npos);
}
// B15-07: Manual -> Auto -> Manual after a refill doesn't bring the old E10 back.
void b15_07_source_round_trip() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(10); now += 1000;
  manual_ethanol_e10(d); quiet(d, 30);
  d.open(FuelMenu::Tank); d.press("Ethanol source");                  // Auto
  now += 1000; d.feed.set(2, 40); engine.set(30); settle(d, &engine); drive(d, engine, 30, 45000);
  d.open(FuelMenu::Tank); d.press("Ethanol source");                  // Manual again
  partial(d, 30, 20); now += 1000; d.dashboard();
  press_fuel(d); assert(!d.ui.plan_held());
}
// B15-08: a 2 L refill after a fall that never settled is caught after a
// restart, to the milliliter (1 L until 1.0.3, see s1_a_liter_up_asks_nothing).
void b15_08_exact_liter_after_unsettled_fall() {
  MemoryStore store; FakeEngine engine;
  double level = 30;
  {
    Dial d(&engine); attach(d, &store);
    d.feed.set(1, 30); engine.set(10); now += 1000;
    manual_ethanol_e10(d); quiet(d, 30);
    for (uint64_t s = 2; s <= 61; ++s) { level -= .005; now += 1000; d.feed.set_l(s, level); d.dashboard(); }
  }
  Dial r(&engine); attach(r, &store);
  now += 1000; r.feed.set_l(1, level + 2.0); r.dashboard(); quiet(r, 30);
  partial(r, 30, 20); now += 1000; r.dashboard();
  press_fuel(r); assert(!r.ui.plan_held());
}
// B15-09: an E% confirmed while the level settles is kept.
void b15_09_entry_during_settle_kept() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(10); now += 1000;
  manual_ethanol_e10(d); quiet(d, 30);
  now += 1000; d.feed.set(2, 40); d.dashboard();
  d.open(FuelMenu::Tank); d.press("Ethanol in tank"); d.turn(20); d.draw(); d.key(kNavSelect);
  assert(same(d.value("Ethanol in tank"), "E30"));
  quiet(d, 30);
  d.open(FuelMenu::Tank); assert(same(d.value("Ethanol in tank"), "E30"));
}
// B15-10: the rising-level message goes once the blip has passed.
void b15_10_rise_notice_clears() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(10); now += 1000;
  manual_ethanol_e10(d); quiet(d, 30); partial(d, 30, 20);
  now += 1000; d.feed.set(2, 40); d.dashboard(); press_fuel(d); assert(!d.ui.plan_held());
  now += 1000; d.feed.set(3, 20); quiet(d, 30);
  assert(shows(d.dashboard(), "3.25") && !same(d.dashboard().footer, "Fuel level rose: wait for it to settle."));
}
// B15-11: a drop and refill while a second plan was held, then Cancel, ends the earlier check.
void b15_11_hold_cancel_after_refill() {
  FakeEngine engine; Dial d(&engine);
  auto_partial_done(d, engine);
  now += 1000; d.feed.set(2, 40); engine.set(30); settle(d, &engine);
  now += 1000; d.feed.set(3, 35); drive(d, engine, 30, 36000);
  press_fuel(d); assert(d.ui.plan_held());
  now += 1000; d.feed.set(4, 12); drive(d, engine, 30, 60000);
  now += 1000; d.feed.set(5, 35); drive(d, engine, 30, 60000);
  d.open(FuelMenu::Plan); d.press("Cancel held plan");
  drive(d, engine, 17, 185000);
  assert(!verified(d) && d.ui.extras().suggest_flex < 0);
}

// ---- 0.4.0-beta.16 review: failure and control cases per finding ----
// B16-01: three old snapshots replayed 6 s apart never authorize a recipe.
void b16_01_three_old_samples() {
  FakeEngine engine; Dial d(&engine);
  for (uint64_t s = 21; s <= 23; ++s) { now += 1000; d.feed.set(s, 20); engine.set(10); d.dashboard(); }
  for (uint64_t s = 24; s <= 42; ++s) { now += 1000; d.feed.set(s, 50); engine.set(10); d.dashboard(); }
  for (uint64_t s = 1; s <= 20; ++s) { now += 1000; d.feed.set(s, 50); engine.set(10); d.dashboard(); }
  for (uint64_t s = 21; s <= 23; ++s) { now += 1000; d.feed.set(s, 20); sit(d, engine, 6); }
  assert(!shows(d.dashboard(), "gal") && same(d.dashboard().reason, "Checking fuel level"));
  press_fuel(d); assert(!d.ui.plan_held());
  d.open(FuelMenu::Tank); assert(same(d.value("Fuel in tank"), "13.21 gal"));
  // Control: the feed back on the level in use clears it.
  now += 1000; d.feed.set(21, 50); sit(d, engine, 3);
  assert(!same(d.dashboard().reason, "Checking fuel level"));
}
// B16-02: a restart during a held plan keeps its low, so Cancel doesn't verify a later refill.
void b16_02_held_low_survives_restart() {
  MemoryStore store; FakeEngine engine;
  {
    Dial d(&engine); attach(d, &store);
    auto_partial_done(d, engine);
    now += 1000; d.feed.set(2, 40); engine.set(30); settle(d, &engine);
    now += 1000; d.feed.set(3, 35); drive(d, engine, 30, 36000);
    press_fuel(d); assert(d.ui.plan_held());
    now += 1000; d.feed.set(4, 12); drive(d, engine, 30, 60000);
    now += 1000; d.feed.set(5, 35); drive(d, engine, 30, 60000);
  }
  FakeEngine e2; Dial r(&e2); attach(r, &store);
  now += 1000; r.feed.set(1, 35); e2.set(30); r.dashboard();
  assert(r.ui.plan_held());
  r.open(FuelMenu::Plan); r.press("Cancel held plan");
  drive(r, e2, 17, 185000);
  assert(!verified(r) && r.ui.extras().suggest_flex < 0);
}
// B16-03: one downward blip is not a refill; a real fall and refill still is.
void b16_03_downward_blip() {
  {
    FakeEngine engine; Dial d(&engine);
    d.feed.set(1, 20); engine.set(10); now += 1000;
    manual_ethanol_e10(d); quiet(d, 30); partial(d, 30, 20);
    now += 1000; d.feed.set(2, 19); d.dashboard();
    now += 1000; d.feed.set(3, 20); quiet(d, 30);
    d.open(FuelMenu::Tank); assert(same(d.value("Ethanol in tank"), "E10"));
    press_fuel(d); assert(d.ui.plan_held());
  }
  {  // control: a fall over 200 readings, then 2.5 L added
    FakeEngine engine; Dial d(&engine);
    d.feed.set(1, 20); engine.set(10); now += 1000;
    manual_ethanol_e10(d); quiet(d, 30); partial(d, 30, 20);
    double l = 20; uint64_t s = 2;
    for (int i = 0; i < 200; ++i) { l -= .01; now += 1000; d.feed.set_l(s++, l); d.dashboard(); }
    now += 1000; d.feed.set_l(s++, l + 2.5); quiet(d, 30);
    press_fuel(d); assert(!d.ui.plan_held());
  }
}

// ---- 0.5.0-beta.1 review: one test per finding ----

// Gate 1: on the original NBT the SDK's Window::show ignores the display's
// answer. A frame the display refused (first post, later post) is not shown.
namespace fake_display {
struct Area { int x1, y1, x2, y2; bool empty() const { return x2 <= x1; } };
struct Frame { unsigned char* pixels; size_t width, height, stride; };
struct Renderer {
  int invalidated = 0;
  void invalidate() { ++invalidated; }
  int32_t row_height() const { return 1; }
  template <class P> void animate(P&, uint64_t) {}
  template <class P> bool render(P&, Frame&, Area* a) { a->x2 = 1; return true; }
};
struct Video {
  bool cpu = true, accept = true; int posts = 0;
  bool cpu_only() const { return cpu; }
  bool present_pixels(const void*, int, int, size_t, int) { ++posts; return accept; }
};
struct Nav { int touch = 0; void configure_touch(int, int, int, int) { ++touch; } };
struct Swap { bool answer; void clear() {} bool took() const { return answer; } };  // eglSwapBuffers' answer
struct Window {
  Renderer r; Video v; Nav n; unsigned char px[4] = {0}; Frame f = {px, 1, 1, 4};
  bool open = true, shows = true;
  Renderer& renderer() { return r; }
  Video& video() { return v; }
  Nav& nav() { return n; }
  int width() const { return 1; }
  int height() const { return 1; }
  Frame& frame() { return f; }
  bool has_window() const { return open; }
  template <class P> bool show(P&, uint64_t) { if (shows && v.cpu) v.posts++; return shows; }  // SDK: answer ignored
};
}  // namespace fake_display

void review_g1_refused_frame_is_not_shown() {
  using fake_display::Window;
  const fake_display::Swap took = {true}, refused = {false};
  int page = 0;
  Window w; w.v.accept = false;                       // the first post is refused
  assert(!methanol::repaint_frame<fake_display::Area>(w, page, 0, 0, took));  // no READY for it
  w.v.accept = true;
  assert(methanol::repaint_frame<fake_display::Area>(w, page, 1, 0, took));   // a later frame that shows counts
  w.v.accept = false;                                 // a later post is refused
  assert(!methanol::repaint_frame<fake_display::Area>(w, page, 2, 0, took));  // no "shown" receipt
  assert(w.v.posts == 3 && w.n.touch == 3);           // each frame is posted once (review O1)
  // NBT Evo: the frame must be shown and its swap accepted (review B2-06).
  Window gpu; gpu.v.cpu = false; gpu.v.accept = false;
  assert(methanol::repaint_frame<fake_display::Area>(gpu, page, 0, 0, took) && gpu.v.posts == 0);
  assert(!methanol::repaint_frame<fake_display::Area>(gpu, page, 0, 0, refused));
  gpu.shows = false;
  assert(!methanol::repaint_frame<fake_display::Area>(gpu, page, 0, 0, took));
  Window off; off.open = false;                       // a health check: drawing is the result
  assert(methanol::repaint_frame<fake_display::Area>(off, page, 0, 0, refused) && off.v.posts == 0);
}

// A frame the display refused for a moment is shown again; the app
// gives up only after RefusedFrames::kTries spaced refusals in a row.
void refused_frame_is_tried_again() {
  typedef methanol::RefusedFrames Refused;
  const unsigned tries = Refused::kTries;
  Refused r;
  assert(!r.due(100000));                               // nothing refused yet
  uint64_t t = 1000;
  assert(r.wait(t) && r.first() && !r.due(t + Refused::kGapMs - 1) && r.due(t + Refused::kGapMs));
  for (int i = 0; i < 200; ++i) assert(r.wait(t + 1));  // a burst of knob turns isn't 200 tries
  t += 600000;                                          // a long pause isn't either
  assert(r.due(t) && r.wait(t) && !r.first());
  assert(r.waiting());
  r.shown();
  assert(!r.waiting() && !r.due(t + 100000));
  for (unsigned i = 1; i < tries; ++i) assert(r.wait(t += Refused::kGapMs));
  assert(!r.wait(t += Refused::kGapMs));
  // The first frame gets less: NBT Manager ends a launch not READY within 5 s.
  assert(Refused::kStartTries * Refused::kGapMs <= 2500);
  Refused start(Refused::kStartTries);
  for (unsigned i = 1; i < Refused::kStartTries; ++i) assert(start.wait(t += Refused::kGapMs));
  assert(!start.wait(t += Refused::kGapMs));
}

// ---- 0.5.0-beta.2 review: one test per finding (each fails on be1402c) ----

static bool waits(Dial& d);
static bool plans(Dial& d) { return !same(d.dashboard().flex, "--"); }

// B2-01: one odd engine answer, at the start or later, never makes a recipe.
void review_b2_01_one_answer_is_no_blend() {
  {  // the first answer after a start, with nothing accepted yet
    FakeEngine engine; engine.warm = false; Dial d(&engine);
    d.feed.set(1, 20); engine.set(10); now += 1000;
    partial(d, 30, 20);
    assert(!plans(d) && waits(d) && same(d.dashboard().footer, "Waiting for a steady E% from the engine"));
    press_fuel(d); assert(!d.ui.plan_held());
    now += 2000; engine.set(10); assert(plans(d));                       // the second that agrees
    press_fuel(d); assert(d.ui.plan_held());
  }
  for (const unsigned odd : {13u, 60u}) {  // later: near or far off the accepted blend
    FakeEngine engine; Dial d(&engine);
    d.feed.set(1, 20); engine.set(10); now += 1000;
    partial(d, 30, 20); assert(plans(d));
    now += 2000; engine.set(odd);
    assert(!plans(d));
    press_fuel(d); assert(!d.ui.plan_held());
    now += 2000; engine.set(10); assert(plans(d));
  }
  {  // a small change that lasts is used after a few answers; 1 point at once
    FakeEngine engine; Dial d(&engine);
    d.feed.set(1, 20); engine.set(10); now += 1000;
    partial(d, 30, 20);
    now += 2000; engine.set(11); assert(plans(d));
    drive(d, engine, 13, 3000); assert(!plans(d));
    drive(d, engine, 13, 3000); assert(plans(d) && same(d.dashboard().ethanol, "E13"));
  }
}

// The first recipe comes with two answers in a row that agree, whatever came
// before them; an early pair that proves wrong costs no long wait.
void first_recipe_needs_two_answers() {
  {  // an odd first answer, then the real ones
    FakeEngine engine; engine.warm = false; Dial d(&engine);
    d.feed.set(1, 20); engine.set(60); now += 1000;
    partial(d, 30, 20); assert(!plans(d));
    now += 2000; engine.set(10); assert(!plans(d));
    now += 2000; engine.set(10); assert(plans(d) && same(d.dashboard().ethanol, "E10"));
  }
  {  // a failed read between them starts over
    FakeEngine engine; engine.warm = false; Dial d(&engine);
    d.feed.set(1, 20); engine.set(10); now += 1000;
    partial(d, 30, 20); assert(!plans(d));
    now += 2000; engine.fail(methanol::engine::Status::NoAnswer); assert(!plans(d));
    now += 2000; engine.set(10); assert(!plans(d));
    now += 2000; engine.set(10); assert(plans(d));
  }
  {  // two wrong answers right after the start: no 5-minute wait, and never saved
    MemoryStore store; FakeEngine engine; engine.warm = false; Dial d(&engine); attach(d, &store);
    d.feed.set(1, 20); engine.set(60); now += 1000;
    partial(d, 30, 20);
    now += 2000; engine.set(60); d.dashboard();
    methanol::Workspace w; assert(w.decode(store.bytes.data(), unsigned(store.bytes.size())) && w.fill_memo().settled < 0);
    now += 2000; engine.set(10); assert(!plans(d));
    now += 2000; engine.set(10); assert(!plans(d) || same(d.dashboard().ethanol, "E10"));
    now += 2000; engine.set(10); assert(plans(d) && same(d.dashboard().ethanol, "E10"));
    drive(d, engine, 10, 31000);                                         // held: saved, and a swing from here waits
    methanol::Workspace held; assert(held.decode(store.bytes.data(), unsigned(store.bytes.size())) && held.fill_memo().settled == 10);
    drive(d, engine, 30, 10000); assert(!plans(d));
  }
}

// B2-01: the accepted blend is kept across a restart: the same reading plans
// at once, another one waits as a swing does.
void review_b2_01_accepted_blend_is_kept() {
  MemoryStore store;
  {
    FakeEngine engine; Dial d(&engine); attach(d, &store);
    d.feed.set(1, 20); engine.set(40); now += 1000; d.dashboard();
  }
  const std::vector<unsigned char> saved = store.bytes;
  {
    FakeEngine engine; engine.warm = false; Dial d(&engine); d.ui.use_store(&store);
    d.feed.set(1, 20); engine.set(40); now += 1000;
    partial(d, 45, 20); assert(plans(d));
  }
  store.bytes = saved;
  FakeEngine engine; engine.warm = false; Dial d(&engine); d.ui.use_store(&store);
  d.feed.set(1, 20); engine.set(57); now += 1000;
  partial(d, 45, 20); assert(!plans(d));
  drive(d, engine, 57, 60000); assert(!plans(d));
  store.bytes = saved;                                                   // another source's 40 isn't MHD's 40
  FakeEngine bmw; bmw.warm = false; bmw.r.source = methanol::engine::Source::Bmw;
  Dial b(&bmw); b.ui.use_store(&store);
  b.feed.set(1, 20); bmw.set(40); now += 1000;
  partial(b, 45, 20); assert(!plans(b));
}

// A steady reading that flickers between two values never keeps saving.
void accepted_blend_saves_rarely() {
  MemoryStore store; FakeEngine engine; Dial d(&engine); attach(d, &store);
  d.feed.set(1, 20); engine.set(40); now += 1000; d.dashboard();
  const int before = store.saves;
  for (int i = 0; i < 600; ++i) { now += 1000; engine.set(i & 1 ? 41 : 40); d.dashboard(); }
  assert(store.saves == before);
}

// B2-02: fuel nobody logged. With Auto E% the old, unchanged reading isn't
// the tank's blend: no plan until a blend has held 5 minutes.
void review_b2_02_unlogged_refill_waits() {
  for (int restart = 0; restart < 2; ++restart) {
    MemoryStore store; FakeEngine engine, again;
    again.warm = false;
    Dial first(&engine), second(&again);
    attach(first, &store);
    first.feed.set(1, 20); engine.set(10); now += 1000;
    partial(first, 30, 20); settle(first, &engine); assert(plans(first));
    if (restart) { second.ui.use_store(&store); again.set(10); }
    Dial& d = restart ? second : first;
    FakeEngine& e = restart ? again : engine;
    now += 1000; d.feed.set(restart ? 1 : 2, 35); e.set(10);
    assert(!plans(d) && same(d.dashboard().reason, "Fuel level rose"));
    press_fuel(d); assert(!d.ui.plan_held());
    settle(d, &e);
    assert(waits(d) && same(d.dashboard().footer, "Fuel added since: waiting for ethanol."));
    drive(d, e, 10, 200000); assert(waits(d));                           // the old blend, however steady
    drive(d, e, 25, 200000); assert(waits(d));                           // the new one, not long enough yet
    drive(d, e, 25, 105000); assert(plans(d) && same(d.dashboard().ethanol, "E25"));
    settle(d, &e); assert(plans(d));                                     // counted once
  }
}

// B2-02: the wait survives a restart; slosh, a dip and normal use don't start it.
void review_b2_02_wait_is_kept_and_not_overdone() {
  {
    MemoryStore store;
    {
      FakeEngine engine; Dial d(&engine); attach(d, &store);
      d.feed.set(1, 20); engine.set(10); now += 1000; partial(d, 30, 20); settle(d, &engine);
      now += 1000; d.feed.set(2, 35); settle(d, &engine); assert(waits(d));
    }
    FakeEngine engine; engine.warm = false; Dial d(&engine); d.ui.use_store(&store);
    d.feed.set(1, 35); engine.set(10); now += 1000; d.dashboard();
    drive(d, engine, 10, 150000); assert(waits(d));
    drive(d, engine, 10, 160000); assert(plans(d));
  }
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 30); engine.set(10); now += 1000; partial(d, 30, 20); settle(d, &engine);
  uint64_t s = 2;
  for (const double l : {31.5, 29.0, 30.9, 29.5, 28.5}) {                // slosh, never 2 L up from a settled low
    now += 1000; d.feed.set_l(s++, l); engine.set(10); d.dashboard(); settle(d, &engine); assert(plans(d) || !waits(d));
  }
  now += 1000; d.feed.set_l(s++, 24); engine.set(10); d.dashboard();     // a dip that doesn't settle
  now += 1000; d.feed.set_l(s++, 28.5); engine.set(10); d.dashboard(); settle(d, &engine);
  assert(plans(d));
  for (double l = 28.5; l > 10; l -= .5) { now += 1000; d.feed.set_l(s++, l); settle(d, &engine); }
  assert(plans(d));
}

// B2-02: a refill seen while Manual E% was in use counts once Auto is picked.
void review_b2_02_refill_in_manual_then_auto() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(10); now += 1000;
  manual_ethanol_e10(d); partial(d, 30, 20); settle(d, &engine);
  now += 1000; d.feed.set(2, 35); settle(d, &engine);
  d.open(FuelMenu::Tank); d.press("Ethanol source");                     // Auto
  drive(d, engine, 10, 150000); assert(!plans(d));
  drive(d, engine, 10, 160000); assert(plans(d));
}

// B2-03: a refusal at startup doesn't keep MHD's value away for good.
void review_b2_03_mhd_is_asked_again() {
  using namespace methanol::engine;
  typedef FakeEcu::Bytes B;
  const B mhd = {0x2C, 0x88, 0x01}, bmw = {0x22, 0x55, 0x0D};
  B good(38, 0); good[0] = 0x6C; good[1] = 0x88; good[17] = 40;
  unsigned pct = 0;
  Reader r; FakeEcu ecu; ecu.answers = {{mhd, {0x7F, 0x2C, 0x12}}, {bmw, {0x62, 0x55, 0x0D, 26}}};
  uint64_t t = 1000;
  assert(r.read(ecu, t, &pct) == Status::Ok && pct == 10 && r.source() == Source::Bmw);
  for (; t < 30000; t += 2000) { pct = 0; assert(r.read(ecu, t, &pct) == Status::Ok && pct == 10); }
  assert(std::count(ecu.asked.begin(), ecu.asked.end(), mhd) == 1);
  for (const B& no : {B({0x7F, 0x2C, 0x12}), B({0x7F, 0x2C, 0x21}), B({0x6C, 0x88})}) {  // refused, busy, malformed
    ecu.answers[mhd] = no;
    t += 30000; pct = 0;
    assert(r.read(ecu, t, &pct) == Status::Ok && pct == 10 && r.source() == Source::Bmw);  // nothing lost
  }
  assert(std::count(ecu.asked.begin(), ecu.asked.end(), mhd) == 4);
  ecu.answers[mhd] = good;
  assert(r.read(ecu, t + 29000, &pct) == Status::Ok && pct == 10);
  assert(r.read(ecu, t + 30000, &pct) == Status::Ok && pct == 40 && r.source() == Source::Mhd);
  ecu.answers[mhd] = {0x7F, 0x2C, 0x12};                                  // and from then on only MHD's
  assert(r.read(ecu, t + 100000, &pct) == Status::NoMhd && r.source() == Source::Mhd);
}

// B2-04: the reading before a fill and the one after it from two sources: the
// fill is never checked with them, and no pump blend is estimated.
void review_b2_04_two_sources_never_verify() {
  for (int change = 0; change < 2; ++change) {
    FakeEngine engine; Dial d(&engine);
    auto_partial_done(d, engine);
    now += 1000; d.feed.set(2, 40); engine.set(10); settle(d, &engine);
    if (change) engine.r.source = methanol::engine::Source::Bmw;
    drive(d, engine, 25, 500000);
    assert(plans(d) == !change &&                                        // the engine's own value makes no recipe
            same(d.dashboard().ethanol, "E25"));
    const me_prefs& p = d.ui.model().prefs();
    assert((p.history[0].status == ME_FILL_VERIFIED) == !change);
    assert((d.ui.extras().suggest_flex >= 0) == !change && d.ui.extras().check == 0);
    assert(near(observed0(d), 20));                                      // the measured amount stays
    if (change) assert(p.history[0].status == ME_FILL_UNVERIFIED);
  }
}

// B2-04: also across a restart, and for a fill beta.2 left being checked
// (its record doesn't say where the first reading came from).
void review_b2_04_source_is_kept_and_old_records_end_unchecked() {
  for (int old = 0; old < 2; ++old) {
    MemoryStore store;
    {
      FakeEngine engine; Dial d(&engine); attach(d, &store);
      auto_partial_done(d, engine);
      now += 1000; d.feed.set(2, 40); engine.set(10); settle(d, &engine);
      drive(d, engine, 25, 10000);
    }
    if (old) relabel(store, "MEWD", 0xffffffffu);
    FakeEngine engine; engine.warm = false; Dial d(&engine); attach(d, &store);
    d.feed.set(1, 40); engine.set(25); now += 1000; d.dashboard();
    drive(d, engine, 25, 600000);
    assert(plans(d) && (d.ui.model().prefs().history[0].status == ME_FILL_VERIFIED) == !old);
    assert((d.ui.extras().suggest_flex >= 0) == !old);
  }
}

// B2-05: settings saved by an older build may hold a tank size and a max
// blend nobody confirmed: asked for once, with everything else kept.
void review_b2_05_old_defaults_are_confirmed_once() {
  for (int own = 0; own < 4; ++own) {  // bit 0: own tank size; bit 1: own max blend
    MemoryStore store;
    {
      FakeEngine engine; Dial d(&engine); attach(d, &store);
      d.feed.set(1, 20); engine.set(10); now += 1000;
      partial(d, 30, 20);
      me_prefs p = d.ui.model().prefs(); if (own & 1) p.capacity = 59; assert(d.ui.model().update_prefs(p));
      if (own & 2) { d.open(FuelMenu::Tank); d.press("Max blend (tune)"); d.turn(-15); d.key(kNavSelect); }
      d.dashboard();
    }
    relabel(store, "MEWD", 0xffffffffu);
    FakeEngine engine; Dial d(&engine); d.ui.use_store(&store); d.ui.confirm_pumps();
    d.feed.set(1, 20); engine.set(10); now += 1000;
    assert(d.ui.restored() && d.ui.model().prefs().target == 30 && d.ui.model().prefs().fill == 20);  // all kept
    assert(d.ui.setup_pending() == (own != 3));
    if (own == 3) { assert(plans(d)); continue; }
    const methanol::Dashboard x = d.dashboard();
    assert(same(x.flex, "--") && same(x.footer, own == 0 ? "Confirm Tank size and Max blend (Tank page)." :
                                       own == 1 ? "Confirm Max blend (Tank page)." : "Confirm Tank size (Tank page)."));
    d.capture_dashboard(own == 0 ? "dashboard-confirm-both" : own == 1 ? "dashboard-confirm-max" : "dashboard-confirm-tank");
    press_fuel(d); assert(!d.ui.plan_held());
    if (!(own & 1)) {
      d.open(FuelMenu::Tank); d.press("Tank size"); d.key(kNavSelect);
      if (!(own & 2)) {  // the first one confirmed is kept: only the other is asked for after a restart
        FakeEngine e2; Dial r(&e2); r.ui.use_store(&store);
        assert(r.ui.setup_pending() && same(r.ui.notice(), "Confirm Max blend (Tank page)."));
      }
    }
    if (!(own & 2)) { d.open(FuelMenu::Tank); d.press("Max blend (tune)"); d.key(kNavSelect); }
    assert(!d.ui.setup_pending() && plans(d));
    FakeEngine e3; Dial r(&e3); r.ui.use_store(&store);
    assert(!r.ui.setup_pending());                                       // asked once
  }
}

// B2-08: a turn and a press handled before the turn is on screen act on
// nothing; nor does a press on a frame the display refused.
void review_b2_08_press_needs_the_shown_focus() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(10); now += 1000; d.dashboard();
  while (d.ui.preset_focus() != 0) d.ui.dashboard_event(kNavNext);
  d.dashboard();                                                        // E30 lit
  const double before = d.ui.model().prefs().target;
  d.ui.dashboard_event(kNavNext); d.ui.dashboard_event(kNavNext);       // E50, not shown yet
  d.ui.dashboard_event(kNavSelect);
  assert(d.ui.model().prefs().target == before && same(d.built_not_shown().footer, "Button changed: check and press again."));
  d.ui.dashboard_event(kNavSelect); assert(d.ui.model().prefs().target == before);  // still not shown
  d.dashboard(); d.ui.dashboard_event(kNavSelect);
  assert(d.ui.model().prefs().target == 50);
  d.dashboard(); d.ui.frame_refused();                                  // the next frame was refused
  d.ui.dashboard_event(kNavNext); d.built_not_shown(); d.ui.frame_refused();
  d.ui.dashboard_event(kNavSelect); assert(d.ui.model().prefs().target == 50);
  d.dashboard(); d.ui.dashboard_event(kNavSelect); assert(d.ui.model().prefs().target == 60);

  // A settings page: the row that is lit, not the one just turned to.
  d.open(FuelMenu::Tank);
  const size_t units = d.row("Units");
  while (d.page.focus != units) d.key(kNavNext);
  const unsigned was = d.ui.model().prefs().units;
  d.ui.frame_refused(); d.ui.select(units);
  assert(d.ui.model().prefs().units == was && same(d.ui.notice(), "Page changed: check and press again."));
  d.draw(); present_page(d.ui, 0);
  d.key(kNavSelect); assert(d.ui.model().prefs().units != was);
  d.ui.select(d.row("Ethanol source")); assert(!d.ui.model().prefs().ethanol_manual);  // turned to, not shown
  // An editor's value is saved only by a press on an editor that was shown.
  d.press("Tank size");
  const double tank = d.ui.model().prefs().capacity;
  d.ui.frame_refused();
  d.ui.edit(NavEvent{kNavNext, 0, 0}); d.ui.edit(NavEvent{kNavSelect, 0, 0});
  assert(d.ui.model().prefs().capacity == tank);
}

// Independent synthetic regressions for cbcd8e2; these express expected behavior.
// Use --only=<name> to run each scenario separately. No vehicle or network.
void review_held_refill_invalidates_manual() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(10); now += 1000;
  manual_ethanol_e10(d); quiet(d,30); partial(d,30,20);
  now += 1000; d.dashboard(); press_fuel(d); assert(d.ui.plan_held());
  now += 1000; d.feed.set(2,5); quiet(d,45); // fuel used since hold
  now += 1000; d.feed.set(3,15); quiet(d,45); // +10 L; below the held 20 L
  d.open(FuelMenu::Plan); d.press("Cancel held plan");
  d.dashboard(); press_fuel(d);
  assert(!d.ui.plan_held()); // require a new ethanol value; don't reuse E10
}

void review_held_round_trip_ends_previous_check() {
  FakeEngine engine; Dial d(&engine);
  auto_partial_done(d,engine);
  now += 1000; d.feed.set(2,40); engine.set(30); settle(d,&engine);
  now += 1000; d.feed.set(3,35); drive(d,engine,30,36000);
  press_fuel(d); assert(d.ui.plan_held());
  now += 1000; d.feed.set(4,12); drive(d,engine,30,60000);
  now += 1000; d.feed.set(5,24); drive(d,engine,20,60000);
  now += 1000; d.feed.set(6,12); drive(d,engine,20,60000);
  d.open(FuelMenu::Plan); d.press("Cancel held plan");
  drive(d,engine,20,185000);
  assert(!verified(d) && d.ui.extras().suggest_flex < 0);
}

// Actual beta.16 (138c288) encoder output. Held second plan, 35->12->35 L
// while the prior +20 L check was pending; old MEWD did not save its held low.
void review_beta16_saved_hold_without_low() {
  MemoryStore store; FakeEngine e;
  static const char fixture[] =
      "4d4557440055ff0000000000000000004d45503260ea00003075000010270000f8240100204e0000"
      "00000000000000010000000000000000000000000c1e000014300000307500000000000002000000"
      "00000000000000000000000000000000000000000000000000000000000000000000000000000000"
      "00000000000000000000000000000000000000000000000000000000000000000000000000000000"
      "00000000000000000000000000000000000000000000000000000000000000000000000000000000"
      "000000000000000000000000000000000000000000000000000000000000000000000000fe5804f8"
      "10000000204e0000204e00003075000010270000b8880000d8d6000030750000307500000a180000"
      "16360000000000001e28323c6400010210270000f824010000000000000000000000000000000000"
      "204e00001027000010270000f8240100143000000c1e000030750000000000010000000000000000"
      "00000000000000000000000000000000000000000000000000000000214e00000000000000000000"
      "00000000000000000000000000000000000000006470178001000000000000000000000000000000"
      "000000000000000000000000000000000c33b61c"
      ;
  load_record(store, fixture);
  Dial r(&e); attach(r, &store);
  now += 1000; r.feed.set(1,35); e.set(30); r.dashboard();
  assert(r.ui.plan_held());
  r.open(FuelMenu::Plan); r.press("Cancel held plan");
  drive(r,e,17,185000);
  assert(!verified(r) && r.ui.extras().suggest_flex < 0);
}

// F7: a hard failure then Busy, polled only after Busy, doesn't revive the
// old reading or its recipe; Busy alone still keeps it (the control).
void review_f7_failure_then_busy_drops_old_reading() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(25); now += 1000; d.dashboard();
  assert(same(d.dashboard().ethanol, "E25"));
  now += 2000; engine.fail(methanol::engine::Status::NoMhd);  // not polled
  now += 2000; engine.busy();
  assert(!same(d.dashboard().ethanol, "E25"));
  d.dashboard(); press_fuel(d);
  assert(!d.ui.plan_held());                                  // no recipe from it
  FakeEngine e2; Dial c(&e2);                                 // control: Busy alone
  c.feed.set(1, 20); e2.set(25); now += 1000; c.dashboard();
  now += 2000; e2.busy(); assert(same(c.dashboard().ethanol, "E25"));
}

// F6: a batch of turns and Select can't save a value never on screen; once
// the turned value is shown, the press saves it (the control).
void review_f6_batch_turns_then_select() {
  Dial d;
  d.feed.set(1, 20); now += 1000;
  d.open(FuelMenu::Plan);
  const std::string before = d.value("Target blend");
  d.press("Target blend");                               // the editor is on screen
  for (int i = 0; i < 8; ++i) { now += 20; d.ui.edit(NavEvent{kNavNext, 0, 0}); }
  now += 20; d.ui.edit(NavEvent{kNavSelect, 0, 0});        // same batch: not saved
  d.draw(); present_page(d.ui, 0);
  d.key(kNavBack);
  assert(d.value("Target blend") == before);
  d.press("Target blend");
  for (int i = 0; i < 8; ++i) d.key(kNavNext, 20);        // each turn shown
  d.key(kNavSelect);
  assert(d.value("Target blend") != before);
}

// Follow-up: History keeps very small amounts (0.01 gal is not 0.0).
void review_history_small_amounts() {
  assert(FuelMenu::amount_decimals(0.01) == 2 && FuelMenu::amount_decimals(0.04) == 2);
  assert(FuelMenu::amount_decimals(0.0) == 1 && FuelMenu::amount_decimals(0.05) == 1);
  assert(FuelMenu::amount_decimals(7.3) == 1);
}

// The phone page: readings, the recipe, the other target buttons' recipes,
// and none of them while the dashboard hides its own.
void phone_page_follows_the_dashboard() {
  FakeEngine engine; Dial d(&engine);
  methanol::PhonePage page;
  d.dashboard(); d.ui.phone_page(page);
  assert(same(page.rows[0].text, "MEthanol") && page.rows[0].kind == methanol::PhonePage::Kind::Title);
  assert(phone_row(page, "Ethanol in tank: -- (Waiting for engine)"));
  assert(phone_row(page, "Fuel in tank: -- (Waiting for car)"));
  assert(phone_row(page, "No recipe now") && !phone_row(page, "Other blends"));

  d.feed.set(1, 20); engine.set(10); now += 1000;
  partial(d, 30, 20); now += 1000; engine.set(10);
  d.dashboard(); d.ui.phone_page(page);
  assert(same(phone_row(page, "Ethanol"), "Ethanol in tank: E10, from the engine"));
  assert(same(phone_row(page, "Fuel in"), "Fuel in tank: 5.28 gal of 15.85 gal, from the car"));
  assert(page.rows[1].kind == methanol::PhonePage::Kind::Bar && page.rows[1].percent == 10);
  assert(page.rows[2].kind == methanol::PhonePage::Kind::Bar && page.rows[2].percent == 33);
  assert(same(phone_row(page, "Target"), "Target: E30, partial fill"));
  assert(phone_row(page, "Add for E30") && phone_row(page, "Total: 5.28 gal"));
  assert(phone_row(page, "This page stops updating while the car shows another screen."));  // review B2-07
  // The other buttons (E40, E50, E60) in place of E30; each is what picking it gives.
  assert(phone_row(page, "Other blends") && !phone_row(page, "E30"));
  const std::string e40 = phone_row(page, "E40");
  assert(phone_row(page, "E60: Target out of reach"));
  partial(d, 40, 20); now += 1000; engine.set(10);
  const methanol::Dashboard at40 = d.dashboard();
  assert(e40 == std::string("E40: ") + at40.flex + " flex + " + at40.gas + " gasoline");

  // Held: the held amounts and what went in, no other recipes.
  press_fuel(d); assert(d.ui.plan_held());
  now += 2000; d.feed.set(2, 30); engine.set(10); d.dashboard(); d.ui.phone_page(page);
  assert(phone_row(page, "Fueling: add for E40") && phone_row(page, "Added so far: 2.64 gal of 5.28 gal"));
  assert(!phone_row(page, "Other blends"));
  // Done and measured: no recipe until the new blend is known.
  now += 2000; d.feed.set(3, 40); engine.set(10); d.dashboard();
  press_fuel(d); settle(d, &engine); d.dashboard(); d.ui.phone_page(page);
  assert(phone_row(page, "No recipe now") && !phone_row(page, "Other blends") && !phone_row(page, "This page stops"));
  assert(same(phone_row(page, "Ethanol"), "Ethanol in tank: E10, from the engine, not settled yet"));
}

// F2: after a rise nobody logged, switching Fuel level to Manual doesn't
// bring the old Manual E back; with the level unchanged it stays (control).
void review_f2_manual_level_after_rise() {
  for (int rise = 0; rise < 2; ++rise) {
    FakeEngine engine; Dial d(&engine);
    d.feed.set(1, 20); engine.set(10); now += 1000;
    manual_ethanol_e10(d); quiet(d, 30);
    if (rise) { now += 1000; d.feed.set(2, 40); d.dashboard(); }
    d.open(FuelMenu::Tank); d.press("Fuel level");          // Manual
    assert(d.ui.model().prefs().level_manual);
    assert((d.ui.model().state.manual_ethanol_set != 0) == !rise);
  }
}

// F10: restart with a held plan, Cancel before the level has settled, then
// a separate refill: the earlier fill's check must not take the new blend.
// Waiting past the settle before Cancel is the control (already safe).
void review_f10_cancel_before_level_settles() {
  for (int wait = 0; wait < 2; ++wait) {
    MemoryStore store; FakeEngine engine;
    {
      Dial d(&engine); attach(d, &store);
      auto_partial_done(d, engine);
      now += 1000; d.feed.set(2, 40); engine.set(30); settle(d, &engine);
      now += 1000; d.feed.set(3, 35); drive(d, engine, 30, 36000);
      press_fuel(d); assert(d.ui.plan_held());
      now += 1000; d.feed.set(4, 12); drive(d, engine, 20, 60000);
      assert(!verified(d));
    }
    Dial r(&engine); attach(r, &store);
    now += 1000; r.feed.set(1, 12); engine.set(20); r.dashboard();
    assert(r.ui.plan_held());
    if (wait) drive(r, engine, 20, 31000); else { now += 1000; engine.set(20); r.dashboard(); }
    r.open(FuelMenu::Plan); r.press("Cancel held plan");
    now += 1000; engine.set(20); r.dashboard();
    now += 1000; r.feed.set(2, 35); drive(r, engine, 17, 185000);
    assert(!verified(r) && r.ui.extras().suggest_flex < 0);
  }
}

// F4: a lower level not yet confirmed when the app closes is kept: a refill
// of 2 L or more from it is seen at the next launch. Reopening a little
// above the low is the control (Manual E10 stays in use).
void review_f4_provisional_low_kept_through_restart() {
  for (int refill = 0; refill < 2; ++refill) {
    MemoryStore store; FakeEngine engine;
    {
      Dial d(&engine); attach(d, &store);
      d.feed.set(1, 30); engine.set(10); now += 1000;
      manual_ethanol_e10(d); quiet(d, 30);
      now += 1000; d.feed.set_l(2, 29.9); d.dashboard();
      now += 1000; d.feed.set_l(3, 29.8); d.dashboard();
      now += 1000; d.feed.set_l(4, 29.7); d.dashboard();
    }
    Dial r(&engine); attach(r, &store);
    now += 1000; r.feed.set_l(1, refill ? 31.7 : 29.9); r.dashboard();
    for (int i = 0; i < 10; ++i) { now += 3000; r.dashboard(); }      // 30 s there
    partial(r, 30, 20); now += 1000; r.dashboard();
    press_fuel(r); assert(r.ui.plan_held() == !refill);
    r.open(FuelMenu::Tank); assert(same(r.value("Ethanol in tank"), "E10") == !refill);
  }
}

// Gate 2 and F9: a first run, or saved settings that can't be used, plans
// nothing until Tank size and Max blend are confirmed, and writes nothing
// until then (a restart asks again; a damaged file stays as it is). Settings
// that load are the control: they plan at once.
void review_g2_f9_unconfirmed_setup_holds_plans() {
  for (int kind = 0; kind < 3; ++kind) {  // 0 first run, 1 damaged, 2 control: saved settings
    MemoryStore store; FakeEngine engine;
    if (kind == 1) store.bytes.assign(methanol::Workspace::PreferenceBytes, 0x5a);
    if (kind == 2) { Dial s(&engine); attach(s, &store); s.open(FuelMenu::Tank); s.press("Units"); }
    const std::vector<unsigned char> before = store.bytes;
    for (int launch = 0; launch < 2; ++launch) {  // a restart before confirming asks again
      Dial d(&engine); d.ui.use_store(&store); d.ui.confirm_pumps();
      assert(d.ui.setup_pending() == (kind != 2));
      d.feed.set(1, 20); engine.set(10); now += 1000; d.dashboard();
      partial(d, 30, 20); now += 1000; engine.set(10); d.dashboard();
      press_fuel(d); assert(d.ui.plan_held() == (kind == 2));
      if (kind == 2) break;
      assert(same(d.ui.save_line(), "Kept once Tank size and Max blend are confirmed."));
      assert(store.bytes == before);
    }
    if (kind == 2) continue;
    Dial d(&engine); d.ui.use_store(&store); d.ui.confirm_pumps();
    d.feed.set(1, 20); engine.set(10); now += 1000; d.dashboard();
    partial(d, 30, 20);
    d.open(FuelMenu::Tank); d.press("Tank size"); d.key(kNavSelect);
    assert(d.ui.setup_pending() && store.bytes == before);   // Max blend still to confirm
    d.open(FuelMenu::Tank); d.press("Max blend (tune)"); d.key(kNavSelect);
    assert(!d.ui.setup_pending() && store.bytes != before);  // saved once both are confirmed
    drive(d, engine, 10, 31000);
    press_fuel(d); assert(d.ui.plan_held());
    Dial r(&engine); r.ui.use_store(&store);
    assert(!r.ui.setup_pending());
  }
}

// A fresh install, opened in the planner before and after its pump blends are
// confirmed. Tank size and Max blend are done and both readings are there, so
// the default pump blends are all that is missing: no recipe on the dashboard,
// the Plan page or the phone, and nothing to hold or record, until the driver
// has entered or confirmed both (turned or not, in either order). A restart in
// between keeps the one confirmed and asks for the other.
void fresh_install_confirms_both_pumps() {
  for (int way = 0; way < 4; ++way) {  // bit 0: flex first; bit 1: values turned, not only confirmed
    MemoryStore store; FakeEngine engine;
    const char* const rows[2] = {way & 1 ? "Flex fuel pump" : "Gasoline pump", way & 1 ? "Gasoline pump" : "Flex fuel pump"};
    const auto none = [](Dial& d) {
      drive(d, *d.engine_feed, 10, 31000);
      methanol::Dashboard x = d.dashboard();
      assert(same(x.flex, "--") && same(x.gas, "--") && same(x.total, "--"));
      methanol::PhonePage page; d.ui.phone_page(page);
      assert(!phone_row(page, "Flex fuel") && !phone_row(page, "E40"));
      d.open(FuelMenu::Plan);
      assert(!d.has("Done fueling: update tank") && !d.has("Start fueling: hold plan"));
      press_fuel(d); assert(!d.ui.plan_held() && d.ui.model().prefs().history_count == 0);
    };
    {
      Dial d(&engine); d.ui.use_store(&store);
      d.feed.set(1, 20); engine.set(10); now += 1000; d.dashboard();
      partial(d, 30, 20);
      d.open(FuelMenu::Tank); d.press("Tank size"); d.key(kNavSelect);
      d.press("Max blend (tune)"); d.key(kNavSelect);
      assert(!d.ui.setup_pending() && d.ui.pumps_pending() && same(d.ui.notice(), "Confirm both pump blends (Pump fuel page)."));
      none(d);                                                           // before
      assert(same(d.dashboard().reason, "Confirm pumps") &&
             same(d.dashboard().footer, "Confirm both pump blends (Pump fuel page)."));
      if (!way) d.capture_dashboard("dashboard-confirm-pumps");
      d.open(FuelMenu::Pumps);
      assert(same(d.value("Gasoline pump"), "E10: confirm") && same(d.value("Flex fuel pump"), "E75: confirm"));
      if (!way) d.capture("pump-confirm");
      d.press(rows[0]); d.key(kNavBack); assert(same(d.ui.notice(), "Not changed.") && d.ui.pumps_pending());
      none(d); assert(same(d.dashboard().reason, "Confirm pumps"));  // looked at, not confirmed
      d.open(FuelMenu::Pumps); d.press(rows[0]); if (way & 2) d.turn(1); d.key(kNavSelect);
      assert(d.ui.pumps_pending());
      none(d);                                                           // one of two
      assert(same(d.dashboard().reason, way & 1 ? "Confirm gas pump" : "Confirm flex pump"));
    }
    Dial d(&engine); d.ui.use_store(&store);
    d.feed.set(1, 20); engine.set(10); now += 1000; d.dashboard();
    assert(!d.ui.setup_pending() && d.ui.pumps_pending());
    none(d);                                                             // a restart confirms nothing
    assert(same(d.dashboard().footer, way & 1 ? "Confirm Gasoline pump (Pump fuel page)." : "Confirm Flex fuel pump (Pump fuel page)."));
    d.open(FuelMenu::Pumps); d.press(rows[1]); if (way & 2) d.turn(1); d.key(kNavSelect);
    assert(!d.ui.pumps_pending() && same(d.ui.notice(), "Saved."));
    drive(d, engine, 10, 5000);
    assert(plans(d));                                                    // after
    d.open(FuelMenu::Plan); assert(d.has("Done fueling: update tank"));
    // Another station's pumps are defaults of their own.
    d.open(FuelMenu::Pumps); d.press("Pump station");
    assert(d.ui.pumps_pending() && !plans(d) && same(d.dashboard().reason, "Confirm pumps"));
    d.open(FuelMenu::Pumps); d.press("Pump station"); d.press("Pump station");
    assert(!d.ui.pumps_pending() && plans(d));                           // back at station 1
    Dial r(&engine); r.ui.use_store(&store);
    assert(!r.ui.setup_pending() && !r.ui.pumps_pending());              // asked once
    press_fuel(d); assert(d.ui.plan_held());
  }
}

// ---- Updating from 0.5.0-beta.5 with a plan held ----------------------------
// That version could hold a plan made with pump blends nobody confirmed, or
// with the engine's own ethanol value. The plan is kept as a record, never as
// amounts to pump, until its inputs are confirmed (NBTFoundry's review).
static void beta5_open(Dial& d, MemoryStore& store, FakeEngine& engine, unsigned level) {
  d.ui.use_store(&store);
  now += 1000; d.feed.set(1, level); engine.set(10); d.dashboard();
  settle(d, &engine);
}
static void beta5_kept_as_history(Dial& d, const char* reason, const char* footer) {
  now += 2000; if (d.engine_feed) d.engine_feed->set(10);
  methanol::Dashboard x = d.dashboard();
  assert(d.ui.plan_held() && same(x.flex, "--") && same(x.gas, "--") && same(x.total, "--") && !x.planned && !x.range);
  assert(same(x.reason, reason) && same(x.footer, footer) && !strncmp(x.info, "Old plan kept", 13));
  d.capture_dashboard("dashboard-old-plan");
  methanol::PhonePage page; d.ui.phone_page(page);
  assert(phone_row(page, "Old plan kept") && !phone_row(page, "Flex fuel") && !phone_row(page, "Gasoline") && !phone_row(page, "E30"));
  const unsigned entries = d.ui.model().prefs().history_count;
  press_fuel(d);                                                   // Fill done
  assert(d.ui.plan_held() && d.ui.model().prefs().history_count == entries && same(d.dashboard().footer, footer));
  d.open(FuelMenu::Plan);
  assert(d.has("Old plan's target") && d.has("Cancel held plan"));
  assert(!d.has("Done fueling: update tank") && !d.has("Correct pumped amount") && !d.has("Still to add") && !d.has("Start fueling: hold plan"));
  d.capture("plan-old-plan");
}
static void beta5_pump(Dial& d, const char* row, int clicks) {
  d.open(FuelMenu::Pumps); d.press(row); d.turn(clicks); d.key(kNavSelect);
}

void beta5_hold_waits_for_its_pumps() {
  for (unsigned level : {20u, 0u}) {   // the car's level is there, or missing at first
    MemoryStore store; load_record(store, kBeta5HeldDefaultPumps);
    FakeEngine engine;
    for (int launch = 0; launch < 2; ++launch) {                   // a restart confirms nothing
      Dial d(&engine);
      if (level) beta5_open(d, store, engine, level);
      else { d.ui.use_store(&store); now += 1000; engine.set(10); d.dashboard(); }
      beta5_kept_as_history(d, "Confirm pumps", "Old plan kept: confirm its pump blends.");
    }
    Dial d(&engine); beta5_open(d, store, engine, 20);
    d.open(FuelMenu::Plan); assert(!d.has("Target blend"));
    d.open(FuelMenu::Pumps); d.press("Pump station");
    assert(same(d.ui.notice(), "Cancel the held plan to change this."));
    beta5_pump(d, "Gasoline pump", 0);                             // one of two
    beta5_kept_as_history(d, "Confirm flex pump", "Old plan kept: confirm its pump blends.");
    beta5_pump(d, "Flex fuel pump", 0);                            // both, as they were
    assert(d.ui.plan_held() && same(d.ui.notice(), "Confirmed. The held plan can be used again."));
    d.capture("pump-old-plan-confirmed");
    Dial r(&engine); beta5_open(r, store, engine, 20);             // also after a restart
    for (Dial* x : {&d, &r}) {
      const methanol::Dashboard y = x->dashboard();
      assert(x->ui.plan_held() && same(y.flex, "7.32 gal") && same(y.gas, "3.25 gal"));
    }
    now += 2000; d.feed.set(2, 60); engine.set(10); d.dashboard();
    press_fuel(d); assert(!d.ui.plan_held()); settle(d, &engine);
    assert(d.ui.model().prefs().history_count == 1);
  }
}

// Another blend at the pump: the old amounts are wrong, so the plan ends. With
// fuel in since, the level and the blend wait to be known, as after Cancel.
void beta5_hold_ends_with_another_pump_blend() {
  for (int filled = 0; filled < 2; ++filled) for (int row = 0; row < 2; ++row) {
    MemoryStore store; load_record(store, kBeta5HeldDefaultPumps);
    FakeEngine engine; Dial d(&engine); beta5_open(d, store, engine, filled ? 40 : 20);
    beta5_pump(d, row ? "Flex fuel pump" : "Gasoline pump", -1);
    assert(!d.ui.plan_held() && d.ui.model().prefs().history_count == 0);
    assert(same(d.ui.notice(), filled ? "Old plan released. Fuel went in: check ethanol." : "Saved. The old plan was released."));
    d.capture("pump-old-plan-released");
    assert(!plans(d));
    beta5_pump(d, row ? "Gasoline pump" : "Flex fuel pump", 0);
    drive(d, engine, 10, 5000);
    assert(!d.ui.pumps_pending() && plans(d) == !filled);
    if (!filled) assert(!same(d.dashboard().flex, "7.32 gal"));
    Dial r(&engine); beta5_open(r, store, engine, filled ? 40 : 20);
    assert(!r.ui.plan_held());
  }
}

// Everything the plan was made with was entered, or is MHD's: it goes on.
void beta5_hold_with_confirmed_inputs_goes_on() {
  MemoryStore store; load_record(store, kBeta5HeldEnteredPumps);
  FakeEngine engine; Dial d(&engine); beta5_open(d, store, engine, 20);
  const methanol::Dashboard x = d.dashboard();
  assert(d.ui.plan_held() && same(x.flex, "7.26 gal") && same(x.gas, "3.31 gal"));
  d.open(FuelMenu::Plan); assert(d.has("Done fueling: update tank") && d.has("Correct pumped amount"));
}

// The engine's own ethanol value can't be confirmed: only Cancel is left.
void beta5_hold_from_engine_value_only_cancels() {
  MemoryStore store; load_record(store, kBeta5HeldEngineValue);
  for (int mhd = 0; mhd < 2; ++mhd) {                              // also with MHD's value there now
    MemoryStore s = store; FakeEngine engine;
    if (!mhd) engine.r.source = methanol::engine::Source::Bmw;
    Dial d(&engine); beta5_open(d, s, engine, 20);
    assert(!d.ui.pumps_pending());
    beta5_kept_as_history(d, "Cancel old plan", "Old plan's ethanol is unconfirmed: cancel it.");
    d.open(FuelMenu::Plan); d.press("Cancel held plan");
    assert(!d.ui.plan_held() && d.ui.model().prefs().history_count == 0);
    drive(d, engine, 10, 31000);
    assert(plans(d) == !!mhd);
  }
}

// Corrected mid-fill with Fuel in tank entered by hand: fuel is in that
// nothing measures, so ending the plan asks for the level and the blend.
void beta5_corrected_hold_can_end() {
  for (int way = 0; way < 3; ++way) {
    MemoryStore store; load_record(store, kBeta5HeldCorrected);
    FakeEngine engine; Dial d(&engine); beta5_open(d, store, engine, 20);
    beta5_kept_as_history(d, "Confirm pumps", "Old plan kept: confirm its pump blends.");
    if (way == 0) {                                                // confirmed: the correction is back
      beta5_pump(d, "Gasoline pump", 0); beta5_pump(d, "Flex fuel pump", 0);
      assert(d.ui.plan_corrected() && same(d.dashboard().flex, "7.29 gal"));
      continue;
    }
    if (way == 1) { d.open(FuelMenu::Plan); d.press("Cancel held plan"); }
    else beta5_pump(d, "Flex fuel pump", 1);
    assert(!d.ui.plan_held() && !plans(d) && same(d.dashboard().reason, "Enter fuel in tank"));
    beta5_pump(d, "Gasoline pump", 0); beta5_pump(d, "Flex fuel pump", 0);
    assert(!d.ui.pumps_pending() && !plans(d));
    d.open(FuelMenu::Tank); d.press("Fuel in tank"); d.turn(40); d.key(kNavSelect);
    now += 1000; engine.set(10); assert(!plans(d));                // then the blend
    drive(d, engine, 30, 310000); assert(plans(d));
  }
}

// Tank size and Max blend confirmed as they are (nothing else changed) are
// written: the next launch doesn't ask again, on a first run or after a
// damaged save.
void unchanged_setup_is_saved() {
  for (int damaged = 0; damaged < 2; ++damaged) {
    MemoryStore store;
    if (damaged) store.bytes.assign(methanol::Workspace::PreferenceBytes, 0x5a);
    Dial d; d.ui.use_store(&store); d.ui.confirm_pumps(); assert(d.ui.setup_pending());
    d.open(FuelMenu::Tank); d.press("Tank size"); d.key(kNavSelect);
    assert(store.saves == 0);
    d.press("Max blend (tune)"); d.key(kNavSelect);
    assert(!d.ui.setup_pending() && same(d.ui.notice(), "Saved.") && store.saves == 1);
    Dial r; r.ui.use_store(&store);
    assert(!r.ui.setup_pending() && r.ui.restored());
  }
}

// A fill planned to change the blend: the engine still reading the old one is
// old fuel in its line, however long it holds and across a restart. The plan
// waits until the reading moves, or until Ethanol in tank is entered.
void old_blend_never_counts_after_a_changing_fill() {
  for (int way = 0; way < 2; ++way) {  // 0: the reading moves; 1: entered by hand
    MemoryStore store; FakeEngine engine;
    {
      Dial d(&engine); attach(d, &store);
      d.feed.set(1, 10); engine.set(20); now += 1000; d.dashboard();
      partial(d, 40, 20); fill_to(d, engine, 2, 30);
      drive(d, engine, 20, 400000);
      const methanol::Dashboard x = d.dashboard();
      assert(same(x.reason, "Waiting for ethanol") && same(x.flex, "--"));
      assert(d.ui.model().prefs().history[0].status == ME_FILL_MATCHED && d.ui.extras().suggest_flex < 0);
      // One point of flicker is not a move.
      for (int i = 0; i < 20; ++i) { drive(d, engine, 21, 5000); drive(d, engine, 20, 5000); }
      assert(same(d.dashboard().reason, "Waiting for ethanol"));
    }
    Dial d(&engine); d.ui.use_store(&store); d.feed.set(3, 30);
    drive(d, engine, 20, 300000);
    assert(same(d.dashboard().reason, "Waiting for ethanol"));
    if (way == 0) {
      drive(d, engine, 40, 130000);
      assert(!same(d.dashboard().reason, "Waiting for ethanol"));
      assert(d.ui.model().prefs().history[0].status == ME_FILL_VERIFIED &&
             d.ui.model().prefs().history[0].measured_mp == 40000);
    } else {
      d.open(FuelMenu::Tank); d.press("Ethanol source"); d.press("Ethanol in tank"); d.turn(1); d.key(kNavSelect);
      assert(!same(d.dashboard().reason, "Waiting for ethanol") && !same(d.dashboard().reason, "Enter ethanol"));
    }
  }
}

// A fill planned to keep the blend (E40 into E40): the reading has nothing to
// change to, so it only has to hold steady for 30 s after the level settled;
// one that is still moving holds the next plan back.
void same_blend_fill_waits_for_a_steady_reading() {
  for (int moving = 0; moving < 2; ++moving) {
    FakeEngine engine; Dial d(&engine);
    d.feed.set(1, 10); engine.set(40); now += 1000; d.dashboard();
    partial(d, 40, 20); fill_to(d, engine, 2, 30);
    drive(d, engine, 40, 20000);
    const methanol::Dashboard w = d.dashboard();
    assert(same(w.reason, "Waiting for ethanol") && same(w.reason_detail, "Until E% holds steady"));
    assert(same(w.footer, "Waiting for a steady E% from the engine"));
    d.capture_dashboard("dashboard-same-blend");
    if (moving) {
      for (unsigned e = 42; e <= 50; e += 2) drive(d, engine, e, 15000);
      assert(same(d.dashboard().reason, "Waiting for ethanol"));
      drive(d, engine, 50, 200000);  // far off the plan: 5 minutes
      assert(same(d.dashboard().reason, "Waiting for ethanol"));
      drive(d, engine, 50, 105000);
      assert(!same(d.dashboard().reason, "Waiting for ethanol") && same(d.dashboard().ethanol, "E50"));
      continue;
    }
    drive(d, engine, 40, 15000);
    const methanol::Dashboard x = d.dashboard();
    assert(!x.reason && !same(x.flex, "--"));
    drive(d, engine, 40, 100000);
    assert(d.ui.model().prefs().history[0].status == ME_FILL_VERIFIED);
  }
}

static bool waits(Dial& d) { return same(d.dashboard().reason, "Waiting for ethanol"); }
// One reading a second, moving a point every 4 s from `from` to `to`.
static void sweep(Dial& d, FakeEngine& engine, int from, int to) {
  const int step = from < to ? 1 : -1;
  for (int e = from; e != to + step; e += step) drive(d, engine, unsigned(e), 4000);
}

// While new fuel mixes in, the sensor can read far above or below the tank's
// blend before it settles. No pause on the way there or back is the tank's.
void swings_after_a_fill_are_waited_out() {
  const struct { int before, peak; } cases[] = {{20, 57}, {20, 12}, {60, 25}, {40, 57}, {40, 25}};
  for (const auto& c : cases) for (int restart = 0; restart < 2; ++restart) {
    MemoryStore store; FakeEngine engine; Dial first(&engine), second(&engine); attach(first, &store);
    first.feed.set(1, 10); engine.set(unsigned(c.before)); now += 1000; first.dashboard();
    partial(first, 40, 20); fill_to(first, engine, 2, 30);
    assert(waits(first));
    sweep(first, engine, c.before, c.peak);
    drive(first, engine, unsigned(c.peak), 200000);                      // a long pause at the peak
    assert(waits(first) && first.ui.model().prefs().history[0].status == ME_FILL_MATCHED);
    if (restart) { second.ui.use_store(&store); second.feed.set(1, 30); }
    Dial& d = restart ? second : first;
    drive(d, engine, unsigned(c.peak), 60000);
    assert(waits(d));
    for (int e = c.peak; e != 40; e += e < 40 ? 1 : -1) {
      drive(d, engine, unsigned(e), 4000);
      assert(waits(d));
    }
    drive(d, engine, 40, 20000); assert(waits(d));
    drive(d, engine, 40, 15000); assert(!waits(d));                      // settled at the plan's blend
    drive(d, engine, 40, 125000);
    assert(d.ui.model().prefs().history[0].status == ME_FILL_VERIFIED &&
           d.ui.model().prefs().history[0].measured_mp == 40000 && d.ui.extras().suggest_flex < 0);
  }
}

// A same-blend fill can look settled before the new fuel reaches the sensor:
// a swing after that hides the plan again until it is over.
void a_later_swing_waits_again() {
  for (const unsigned peak : {57u, 25u}) {
    FakeEngine engine; Dial d(&engine);
    d.feed.set(1, 10); engine.set(40); now += 1000; d.dashboard();
    partial(d, 40, 20); fill_to(d, engine, 2, 30);
    drive(d, engine, 40, 35000); assert(!waits(d));
    drive(d, engine, peak, 1000); assert(waits(d));                      // one odd answer is never planned with...
    drive(d, engine, 40, 1000); assert(!waits(d));                       // ...and isn't a swing: over with the next
    drive(d, engine, 40, 5000); assert(!waits(d));
    drive(d, engine, peak, 3000);
    assert(waits(d) && same(d.dashboard().flex, "--"));
    drive(d, engine, peak, 250000); assert(waits(d));
    assert(d.ui.model().prefs().history[0].status == ME_FILL_MATCHED);
    drive(d, engine, 40, 35000); assert(!waits(d));
    drive(d, engine, 40, 125000);
    assert(d.ui.model().prefs().history[0].status == ME_FILL_VERIFIED);
  }
}

// The dashboard's message set by a reading, not a press, redraws it: a refill
// after a mismatched fill replaces "Fill didn't match the plan".
void message_from_a_reading_redraws() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(20); now += 1000; d.dashboard();
  partial(d, 40, 20); fill_to(d, engine, 2, 25);  // 5 of 20 L: not the plan
  assert(same(d.dashboard().footer, "Fill didn't match the plan: check ethanol"));
  uint64_t seq = 3; bool added = false;
  for (const unsigned liters : {21u, 24u}) {
    d.feed.set(seq++, liters);
    for (int i = 0; i < 30; ++i) {
      const std::string before = d.dashboard().footer;
      now += 1000; engine.set(20);
      const bool redraw = d.ui.live_changed();
      const std::string after = d.built_not_shown().footer;
      assert(redraw || before == after);
      added = added || after == "Fuel added since: waiting for ethanol.";
    }
  }
  assert(added);
}

namespace {
// ---- Mid-fill correction --------------------------------------------------
// The brief's example: 10.00 gal of E30 in a 15.00 gal tank, pumps E75 and
// E10, a full tank of E40: 3.85 gal flex + 1.15 gal gasoline.
static const double kGal = methanol::Workspace::LitersPerUsGallon;
static const char kFix[] = "Correct pumped amount";
static void fix_setup(Dial& d, FakeEngine& engine, unsigned max_blend = 100, unsigned e = 30) {
  me_prefs p = d.ui.model().prefs(); p.capacity = 15 * kGal; p.target = 40;
  assert(d.ui.model().update_prefs(p));
  if (max_blend < 100) set_max_blend(d, int(max_blend) - 100);
  d.feed.set_l(1, 10 * kGal); engine.set(e); now += 1000; d.dashboard();
  settle(d, &engine);
}
static void fix_hold(Dial& d) {
  const methanol::Dashboard dash = d.dashboard();
  assert(same(dash.flex, "3.85 gal") && same(dash.gas, "1.15 gal"));
  press_fuel(d); assert(d.ui.plan_held()); now += 1500; d.dashboard();
}
// Turns the open editor to `text` (its value as shown), one click at a time.
static void turn_to(Dial& d, const char* label, const char* text) {
  const double want = atof(text);
  for (int i = 0; i < 4000 && !same(d.value(label), text); ++i) d.key(atof(d.value(label)) < want ? kNavNext : kNavPrev);
  assert(same(d.value(label), text));
}
static void enter_added(Dial& d, const char* flex, const char* gas) {
  d.press("Flex fuel added"); turn_to(d, "Flex fuel added", flex); d.key(kNavSelect);
  d.press("Gasoline added"); turn_to(d, "Gasoline added", gas); d.key(kNavSelect);
  assert(same(d.value("Flex fuel added"), flex) && same(d.value("Gasoline added"), gas));
}
static void fix_open(Dial& d) { d.open(FuelMenu::Plan); d.press(kFix); }
static void review_fix(Dial& d, const char* flex, const char* gas, const char* fuels = "Both") {
  fix_open(d); enter_added(d, flex, gas);
  for (int i = 0; i < 3 && !same(d.value("Fuel still available"), fuels); ++i) d.press("Fuel still available");
  assert(same(d.value("Fuel still available"), fuels));
  d.press("Review correction");
  assert(same(d.focused(), "Change amounts"));  // a double press never takes a recipe
}
static std::string page_labels(Dial& d) {
  std::string all;
  for (size_t i = 0; i < d.page.item_count(); ++i) { Item it = {}; d.page.items->get(i, it); all += it.text; all += '='; all += it.value ? it.value : ""; all += '\n'; }
  return all;
}

void fix_finishes_the_brief_example() {
  for (int way = 0; way < 3; ++way) {
    FakeEngine engine; Dial d(&engine); MemoryStore store; attach(d, &store);
    fix_setup(d, engine); fix_hold(d);
    review_fix(d, "3.60 gal", "0.00 gal", way == 2 ? "Both" : "Only gasoline");
    d.capture(way == 2 ? "fix-review-both" : "fix-review");
    double level;
    if (way == 0) {  // the blend
      assert(same(d.value("Fill to 15.00 gal: E38.9"), "0.00 + 1.40 gal"));
      d.press("Reach E40 at 14.47 gal"); level = 14.467;
    } else if (way == 1) {  // the full tank
      d.press("Fill to 15.00 gal: E38.9"); level = 15;
    } else {  // both fuels: the plan as it was
      assert(page_labels(d).find("Reach") == std::string::npos);
      d.press("Fill to 15.00 gal: E40.0"); level = 15;
    }
    assert(d.ui.plan_corrected() && same(d.focused(), "Done fueling: update tank"));
    d.capture("fix-held"); d.capture_dashboard("fix-dashboard");
    methanol::Dashboard dash = d.dashboard();
    assert(same(dash.flex, way == 2 ? "0.25 gal" : "0.00 gal") &&
           same(dash.gas, way == 0 ? "0.87 gal" : way == 1 ? "1.40 gal" : "1.15 gal"));
    assert(way == 1 ? same(dash.planned, "About E38.9") : dash.planned == NULL);
    d.feed.set_l(2, level * kGal); now += 2000;
    press_fuel(d); assert(!d.ui.plan_held());
    settle(d, &engine); drive(d, engine, way == 1 ? 39 : 40, 200000); drive(d, engine, way == 1 ? 39 : 40, 200000);
    const char* const label = way == 0 ? "E40 adjusted:  3.6 + 0.9 gal" :
                              way == 1 ? "E39 adjusted:  3.6 + 1.4 gal" : "E40 adjusted:  3.8 + 1.2 gal";
    assert(same(history_value(d, label), way == 1 ? "Engine E39" : "Engine E40"));
    d.capture("fix-history");
  }
}

void fix_replaces_never_adds() {
  FakeEngine engine; Dial d(&engine); MemoryStore store; attach(d, &store);
  fix_setup(d, engine); fix_hold(d);
  review_fix(d, "2.00 gal", "0.00 gal"); d.press("Fill to 15.00 gal: E40.0");
  assert(same(d.value("Still to add"), "1.85 + 1.15 gal"));
  d.press(kFix);
  assert(same(d.value("Flex fuel added"), "Enter (was 2.00 gal)"));  // asked again, not assumed
  d.press("Review correction"); assert(d.ui.notice() && d.has("Flex fuel added"));  // not reviewed without them
  enter_added(d, "3.60 gal", "0.50 gal"); d.press("Review correction");
  d.press("Fill to 15.00 gal: E40.0");
  assert(same(d.value("Still to add"), "0.25 + 0.65 gal"));  // from the totals, not 5.60 gal
  // A total entered too high is corrected down the same way, also to none.
  review_fix(d, "0.00 gal", "0.00 gal");
  assert(page_labels(d).find("Stop here") == std::string::npos);
  d.press("Fill to 15.00 gal: E40.0"); assert(same(d.value("Still to add"), "3.85 + 1.15 gal"));
  d.press("Cancel held plan"); assert(!d.ui.plan_held());
  now += 1000; engine.set(30); assert(same(d.dashboard().flex, "3.85 gal"));  // nothing went in: plans again
}

void fix_back_and_restarts() {
  FakeEngine engine; MemoryStore store;
  {
    Dial d(&engine); attach(d, &store);
    fix_setup(d, engine); fix_hold(d);
    const std::vector<unsigned char> held = store.bytes;
    review_fix(d, "3.60 gal", "0.00 gal");
    d.key(kNavBack); assert(d.has("Flex fuel added") && same(d.value("Flex fuel added"), "3.60 gal"));
    d.key(kNavBack); assert(d.has(kFix) && !d.ui.plan_corrected() && same(d.focused(), kFix));
    review_fix(d, "3.60 gal", "0.00 gal"); d.press("Cancel correction");
    assert(!d.ui.plan_corrected() && same(d.dashboard().flex, "3.85 gal"));
    review_fix(d, "3.60 gal", "0.00 gal");
    d.ui.open(FuelMenu::Plan); d.draw(); assert(d.has(kFix));  // left and came back: dropped
    assert(store.bytes == held);  // none of it was saved
  }
  {  // Restarted before a recipe was taken: the plan as held.
    engine.set(30); Dial d(&engine); d.ui.use_store(&store); d.feed.set_l(1, 10 * kGal); now += 1000;
    assert(d.ui.plan_held() && !d.ui.plan_corrected() && same(d.dashboard().flex, "3.85 gal"));
    review_fix(d, "3.60 gal", "0.00 gal", "Only gasoline"); 
    // The save fails at this moment: said so, and the record is the one before.
    const std::vector<unsigned char> before = store.bytes;
    store.next = methanol::SettingsStore::Saved::Failed;
    d.press("Reach E40 at 14.47 gal"); assert(d.ui.plan_corrected() && store.bytes == before);
    assert(d.ui.notice() && strstr(d.ui.notice(), "not saved"));
    store.next = methanol::SettingsStore::Saved::Ok;
    for (int i = 0; i < 20; ++i) { now += 1000; engine.set(30); d.dashboard(); }
    assert(store.bytes != before);  // tried again
  }
  {  // Restarted after: what went in and what is left are both there.
    engine.set(30); Dial d(&engine); d.ui.use_store(&store);
    assert(d.ui.plan_corrected());
    d.feed.set_l(1, 10 * kGal); now += 1000;
    assert(same(d.dashboard().flex, "0.00 gal") && same(d.dashboard().gas, "0.87 gal"));
    fix_open(d); assert(same(d.value("Flex fuel added"), "Enter (was 3.60 gal)"));
    assert(same(d.value("Fuel still available"), "Only gasoline"));
  }
  {  // A saved correction that doesn't fit its plan and tank is asked for again.
    methanol::Workspace w; assert(w.decode(store.bytes.data(), unsigned(store.bytes.size())));
    methanol::Workspace::FillMemo m = w.fill_memo(); m.fix_gas = 9; w.set_fill_memo(m);
    assert(w.encode(store.bytes.data(), unsigned(store.bytes.size())));
    engine.set(30); Dial d(&engine); d.ui.use_store(&store); d.feed.set_l(1, 10 * kGal); now += 1000;
    d.dashboard(); now += 1000;
    methanol::Dashboard dash = d.dashboard();
    assert(d.ui.plan_held() && !d.ui.plan_corrected() && same(dash.flex, "--") && same(dash.reason, "Enter pumped fuel"));
    d.capture_dashboard("fix-again");
    press_fuel(d); assert(d.ui.plan_held());  // Fill done waits for it too
    d.open(FuelMenu::Plan); d.capture("fix-again-plan");
    review_fix(d, "3.60 gal", "0.00 gal"); d.press("Fill to 15.00 gal: E40.0");
    assert(d.ui.plan_corrected() && same(d.dashboard().gas, "1.15 gal"));
  }
}

void fix_limits() {
  {  // Over-delivered flex with Max blend E40: no recipe above it, and the
     // fill can still be ended for what it is.
    FakeEngine engine; Dial d(&engine); fix_setup(d, engine, 40); fix_hold(d);
    review_fix(d, "4.50 gal", "0.00 gal", "Only flex fuel");
    assert(same(d.value("Stop here: E44.0"), "Above Max blend") && page_labels(d).find("Fill to") == std::string::npos);
    d.capture("fix-over-max");
    d.press("Cancel correction");
    review_fix(d, "4.50 gal", "0.00 gal");  // 0.50 gal of gasoline still helps, but not enough
    assert(page_labels(d).find("Fill to") == std::string::npos && page_labels(d).find("Reach") == std::string::npos);
    d.press("Cancel correction");
    review_fix(d, "3.60 gal", "0.00 gal"); d.press("Fill to 15.00 gal: E40.0");  // exactly at Max is fine
    assert(d.ui.plan_corrected());
  }
  {  // Too much gasoline: E40 is out of reach, and said so.
    FakeEngine engine; Dial d(&engine); fix_setup(d, engine); fix_hold(d);
    review_fix(d, "0.00 gal", "2.00 gal");
    assert(same(d.value("Fill to 15.00 gal: E36.3"), "3.00 + 0.00 gal") && page_labels(d).find("Reach") == std::string::npos);
    d.press("Cancel correction");
    // More than the tank holds: no recipe.
    review_fix(d, "4.00 gal", "1.50 gal");
    assert(d.page.item_count() == 2); d.capture("fix-over-tank");
    d.press("Cancel correction");
    // The gauge shows 4 gal in, 1.00 was entered: a pump was left out.
    d.feed.set_l(2, 14 * kGal); settle(d, &engine);
    review_fix(d, "1.00 gal", "0.00 gal");
    assert(d.page.item_count() == 2); d.capture("fix-gauge-more");
    d.press("Change amounts"); enter_added(d, "3.60 gal", "0.40 gal"); d.press("Review correction");
    assert(d.has("Fill to 15.00 gal: E40.0"));
    // More fuel than Tank size reported: everything waits.
    d.feed.set_l(3, 17 * kGal); now += 1000; engine.set(30); d.draw(); present_page(d.ui, 0);
    assert(!d.has("Fill to 15.00 gal: E40.0"));
    d.press(kFix); assert(!d.has("Flex fuel added") && d.ui.notice());
  }
}

// Stopped where it was, both amounts entered: that is the fill.
void fix_stop_here_is_the_fill() {
  FakeEngine engine; Dial d(&engine);
  fix_setup(d, engine);
  d.open(FuelMenu::Tank); d.press("Ethanol source");
  d.press("Ethanol in tank"); while (!same(d.value("Ethanol in tank"), "E30")) d.key(kNavNext);
  d.key(kNavSelect); now += 3000; d.dashboard(); fix_hold(d);
  review_fix(d, "3.60 gal", "0.00 gal"); d.press("Stop here: E41.9");
  assert(same(d.dashboard().flex, "0.00 gal") && same(d.dashboard().gas, "0.00 gal"));
  d.feed.set_l(2, 13.6 * kGal); now += 2000; press_fuel(d); assert(!d.ui.plan_held());
  settle(d);
  assert(!same(d.dashboard().fuel_button, "Yes"));  // not asked what was just entered
  assert(d.ui.model().state.manual_ethanol_set);
  assert(fabs(d.ui.model().state.manual_ethanol - 41.91) < 0.02);
  assert(same(history_value(d, "E42 entered:  3.6 + 0.0 gal"), "Added 3.6 gal"));
  assert(d.ui.extras().note[0] == methanol::Workspace::Entered && d.ui.extras().suggest_flex < 0);
  // The next fill is the plan's again, and the entry moves down with its label.
  settle(d); d.dashboard(); press_fuel(d);
  if (d.ui.plan_held()) {
    now += 1500; d.feed.set_l(3, 15 * kGal); d.dashboard(); press_fuel(d); settle(d);
    assert(d.ui.extras().note[0] == methanol::Workspace::Planned && d.ui.extras().note[1] == methanol::Workspace::Entered);
  } else assert(false);
}

// Fuel the driver entered is in the tank, whatever the gauge says.
void fix_cancel_knows_the_fuel() {
  {
    FakeEngine engine; Dial d(&engine); fix_setup(d, engine); fix_hold(d);
    review_fix(d, "3.60 gal", "0.00 gal"); d.press("Fill to 15.00 gal: E40.0");
    now += 1000; engine.set(30);
    d.press("Cancel held plan"); assert(!d.ui.plan_held());
    now += 1000; engine.set(30); assert(same(d.dashboard().flex, "--"));  // never a plan from the old E30
  }
  {
    FakeEngine engine; Dial d(&engine); fix_setup(d, engine);
    d.open(FuelMenu::Tank); d.press("Fuel level"); d.press("Fuel in tank"); d.key(kNavSelect);
    assert(same(d.value("Fuel in tank"), "10.00 gal"));
    now += 1000; engine.set(30); fix_hold(d);
    review_fix(d, "3.60 gal", "0.00 gal"); d.press("Fill to 15.00 gal: E40.0");
    d.press("Cancel held plan"); assert(d.ui.plan_held() && d.ui.plan_corrected());
    now += 1500; d.press("Done fueling: update tank"); assert(!d.ui.plan_held());
    d.open(FuelMenu::Tank); assert(same(d.value("Fuel in tank"), "15.00 gal"));
  }
}

// Presses act on the page that was on screen, one at a time.
void fix_presses_need_the_page() {
  FakeEngine engine; Dial d(&engine); fix_setup(d, engine); fix_hold(d);
  review_fix(d, "3.60 gal", "0.00 gal");
  Page built;
  d.ui.select(d.row("Change amounts")); d.ui.render(built);  // built, not shown
  d.ui.select(3); d.ui.render(built);                        // "Review correction" there
  assert(same(d.ui.notice(), "Page changed: check and press again."));
  d.draw(); present_page(d.ui, 0); d.press("Review correction");
  // Two presses in one batch: the second lands on a page never shown.
  d.ui.select(d.row("Cancel correction")); built = Page(); d.ui.render(built);
  d.ui.select(built.item_count() - 1); assert(d.ui.notice());
  d.draw(); present_page(d.ui, 0); d.press(kFix);
  enter_added(d, "3.60 gal", "0.00 gal"); d.press("Review correction");
  d.press("Fill to 15.00 gal: E40.0"); assert(d.ui.plan_corrected());
  d.ui.select(d.row("Done fueling: update tank")); assert(d.ui.plan_held());  // the new amounts come first
}

// Liters, and every focus position of the correction's pages at every size.
void fix_pages_fit() {
  for (int liters = 0; liters < 2; ++liters) {
    FakeEngine engine; Dial d(&engine); fix_setup(d, engine);
    if (liters) { d.open(FuelMenu::Tank); d.press("Units"); now += 1000; engine.set(30); d.dashboard(); press_fuel(d); now += 1500; }
    else fix_hold(d);
    assert(d.ui.plan_held());
    fix_open(d);
    for (size_t n = 0; n < d.page.item_count(); ++n) { d.capture("fix-enter"); d.key(kNavNext); }
    d.press("Flex fuel added"); d.capture("fix-enter-edit"); d.key(kNavBack);
    enter_added(d, liters ? "13.60 L" : "3.60 gal", liters ? "0.00 L" : "0.00 gal");
    d.press("Fuel still available"); d.press("Review correction");
    for (size_t n = 0; n < d.page.item_count(); ++n) { d.capture("fix-choose"); d.key(kNavNext); }
    d.press(liters ? "Fill to 56.78 L: E38.9" : "Fill to 15.00 gal: E38.9");
    for (size_t n = 0; n < d.page.item_count(); ++n) { d.capture("fix-corrected"); d.key(kNavNext); }
    d.press(kFix); d.capture("fix-enter-again");
    d.capture_dashboard("fix-corrected-dash");
    methanol::PhonePage phone; d.ui.phone_page(phone);
    assert(phone_row(phone, "Corrected fill: still add") && phone_row(phone, "Added so far, as entered: "));
  }
}
// ---- Blend uncertainty ----------------------------------------------------
static const char* const kRangeRows[] = {"Gasoline, lowest", "Gasoline, highest", "Flex fuel, lowest", "Flex fuel, highest"};
static void range_on(Dial& d) {
  d.open(FuelMenu::Pumps); d.press("Blend uncertainty"); assert(same(d.value("Blend uncertainty"), "On"));
}
static void set_range(Dial& d, unsigned i, int value) {
  char want[8]; snprintf(want, sizeof want, "E%d", value);
  if (!d.has(kRangeRows[i])) d.open(FuelMenu::Pumps);
  d.press(kRangeRows[i]);
  for (int n = 0; n < 200 && !same(d.value(kRangeRows[i]), want); ++n) d.key(atoi(d.value(kRangeRows[i]) + 1) < value ? kNavNext : kNavPrev);
  assert(same(d.value(kRangeRows[i]), want)); d.key(kNavSelect);
  assert(same(d.value(kRangeRows[i]), want));
}
static void set_ranges(Dial& d, int gl, int gh, int fl, int fh) {
  d.open(FuelMenu::Pumps);
  const int v[] = {gl, gh, fl, fh};
  for (unsigned i = 0; i < 4; ++i) set_range(d, i, v[i]);
}
// Turning takes a while: the engine has answered again since.
static methanol::Dashboard shown(Dial& d, FakeEngine& engine) { now += 1000; engine.set(30); return d.dashboard(); }
static const char* phone_range(Dial& d, methanol::PhonePage& phone) { d.ui.phone_page(phone); return phone_row(phone, "Possible"); }

void range_off_by_default() {
  FakeEngine engine; Dial d(&engine); MemoryStore store; attach(d, &store);
  fix_setup(d, engine);
  methanol::PhonePage phone;
  assert(!d.ui.extras().uncertainty && !shown(d, engine).range && !phone_range(d, phone));
  d.open(FuelMenu::Plan); assert(!d.has("Blend uncertainty"));
  d.open(FuelMenu::Pumps); assert(same(d.value("Blend uncertainty"), "Off")); for (const char* r : kRangeRows) assert(!d.has(r));
  // On without ranges: says what is missing, and the recipe is as it was.
  range_on(d); assert(d.ui.notice() && strstr(d.ui.notice(), "ranges below"));
  methanol::Dashboard dash = shown(d, engine);
  assert(same(dash.range, "Set pump ranges") && same(dash.flex, "3.85 gal") && same(dash.gas, "1.15 gal"));
  d.open(FuelMenu::Pumps); for (const char* r : kRangeRows) assert(same(d.value(r), "Not set"));
  // One pump's range isn't enough: both are used.
  set_range(d, 2, 70); set_range(d, 3, 80); assert(same(shown(d, engine).range, "Set pump ranges"));
  set_range(d, 0, 10); set_range(d, 1, 10);
  dash = shown(d, engine);
  assert(same(dash.range, "Possible E38 to E42") && same(dash.flex, "3.85 gal") && same(dash.gas, "1.15 gal"));
  assert(same(phone_range(d, phone), "Possible E38 to E42: estimate from your pump ranges."));
  // Off again: gone everywhere, but the ranges are kept, also over a restart.
  d.open(FuelMenu::Pumps); d.press("Blend uncertainty");
  assert(!shown(d, engine).range && !phone_range(d, phone));
  Dial again(&engine); again.ui.use_store(&store);
  assert(!again.ui.extras().uncertainty && again.ui.extras().range[0].flex_lo == 70 && again.ui.extras().range[0].gas_hi == 10);
}

void range_entries() {
  FakeEngine engine; Dial d(&engine); MemoryStore store; attach(d, &store);
  fix_setup(d, engine); range_on(d);
  // A press without a turn: the posted value, known exactly.
  d.open(FuelMenu::Pumps);
  for (const char* r : kRangeRows) { d.press(r); d.key(kNavSelect); }
  assert(same(d.value(kRangeRows[1]), "E10") && same(d.value(kRangeRows[2]), "E75") && same(shown(d, engine).range, "Possible E40"));
  // The knob never reaches a reversed range, or one without the posted value.
  d.open(FuelMenu::Pumps);
  d.press(kRangeRows[2]); d.turn(5); assert(same(d.value(kRangeRows[2]), "E75")); d.key(kNavBack);
  d.press(kRangeRows[3]); d.turn(-5); assert(same(d.value(kRangeRows[3]), "E75")); d.turn(200); assert(same(d.value(kRangeRows[3]), "E100")); d.key(kNavBack);
  assert(same(d.value(kRangeRows[3]), "E75"));
  // A posted value moved out of its range: no estimate until one is changed.
  d.press("Flex fuel pump"); d.turn(3); d.key(kNavSelect);
  assert(same(d.value(kRangeRows[3]), "E75: check") && same(d.value(kRangeRows[2]), "E75"));
  assert(same(shown(d, engine).range, "Check pump ranges"));
  set_range(d, 3, 80); assert(shown(d, engine).range && strstr(shown(d, engine).range, "Possible"));
  // Each station has its own.
  d.open(FuelMenu::Pumps); d.press("Pump station");
  assert(same(d.value(kRangeRows[3]), "Not set") && same(shown(d, engine).range, "Set pump ranges"));
  d.open(FuelMenu::Pumps); d.press("Pump station"); d.press("Pump station");
  assert(same(d.value(kRangeRows[3]), "E80"));
  // Units, accent and a restart change none of it.
  d.open(FuelMenu::Tank); d.press("Units"); d.press("Units");
  d.open(FuelMenu::Display); d.key(kNavNext); d.key(kNavSelect);
  Dial again(&engine); again.ui.use_store(&store);
  assert(again.ui.extras().uncertainty && again.ui.extras().range[0] == d.ui.extras().range[0]);
}

void range_max_blend() {
  FakeEngine engine; Dial d(&engine); fix_setup(d, engine, 41); range_on(d);
  set_ranges(d, 10, 10, 70, 78);  // up to E40.8, shown as E41: within Max
  assert(same(shown(d, engine).range, "Possible E38 to E41"));
  set_range(d, 3, 80);            // up to E41.3
  methanol::Dashboard dash = shown(d, engine);
  assert(!dash.range && same(dash.flex, "--") && same(dash.reason, "Could pass Max"));
  d.capture_dashboard("range-over");
  assert(d.ui.model().prefs().target == 40 && d.ui.extras().max_blend == 41 && d.ui.model().prefs().flex == 75);  // nothing changed for the driver
  press_fuel(d); assert(!d.ui.plan_held());
  methanol::PhonePage phone; d.ui.phone_page(phone); assert(phone_row(phone, "Could pass Max"));
  now += 1000; engine.set(30); d.open(FuelMenu::Plan); d.capture("range-over-plan"); assert(!d.has("Start fueling: hold plan"));
  // The driver can ask for the nearest target that fits.
  now += 1000; engine.set(30); d.press("Use closest reachable blend");
  assert(d.ui.model().prefs().target == 39);
  dash = shown(d, engine); assert(dash.range && !dash.reason && !same(dash.flex, "--"));
  press_fuel(d); assert(d.ui.plan_held());
  // While held, neither the switch nor the ranges change.
  d.open(FuelMenu::Pumps); d.press(kRangeRows[3]);
  assert(same(d.ui.notice(), "Cancel the held plan to change this."));
  assert(!d.ui.editing());
}

// Every way of planning, and nothing to say when there is nothing to add.
void range_fill_types() {
  FakeEngine engine; Dial d(&engine); fix_setup(d, engine); range_on(d); set_ranges(d, 8, 10, 70, 80);
  for (int mode = 0; mode < 3; ++mode) {
    const methanol::Dashboard dash = shown(d, engine);
    assert(same(dash.flex, "--") == (dash.range == NULL));
    if (dash.range) assert(strstr(dash.range, "Possible"));
    d.open(FuelMenu::Plan); d.press("Fill");
  }
  // At the target already: no fuel, so no range.
  me_prefs p = d.ui.model().prefs(); p.minimum = 1; p.target = 30; p.tolerance = 1; assert(d.ui.model().update_prefs(p));
  assert(!shown(d, engine).range);
  // Readings gone: hidden with the recipe.
  p.minimum = 0; p.target = 40; assert(d.ui.model().update_prefs(p));
  assert(shown(d, engine).range);
  now += 60000; assert(!d.dashboard().range);
  methanol::PhonePage phone; assert(!phone_range(d, phone));
}

void range_with_correction() {
  FakeEngine engine; MemoryStore store;
  {
    Dial d(&engine); attach(d, &store);
    fix_setup(d, engine, 43); range_on(d); set_ranges(d, 10, 10, 70, 80); fix_hold(d);
    assert(same(shown(d, engine).range, "Possible E38 to E42"));
    d.open(FuelMenu::Plan); d.capture("range-held");
    // Held: its own snapshot, over a restart too.
  }
  {
    engine.set(30); Dial d(&engine); d.ui.use_store(&store); d.feed.set_l(1, 10 * kGal); now += 1000; shown(d, engine); now += 1000;
    engine.set(30);
    assert(d.ui.plan_held() && same(shown(d, engine).range, "Possible E38 to E42"));
    // 3.60 gal in, only gasoline left: 38.93 nominal, (300 + 3.6 x 70..80 + 14) / 15.
    review_fix(d, "3.60 gal", "0.00 gal", "Only gasoline"); d.press("Fill to 15.00 gal: E38.9");
    methanol::Dashboard dash = shown(d, engine);
    assert(same(dash.range, "Possible E37 to E41") && same(dash.planned, "About E38.9"));
    d.capture_dashboard("range-corrected"); d.capture("range-corrected-plan");
    methanol::PhonePage phone; assert(same(phone_range(d, phone), "Possible E37 to E41: estimate from your pump ranges."));
    // Stopping at 3.60 gal: E41.9, but up to E43.2 with these ranges.
    d.open(FuelMenu::Plan); review_fix(d, "3.60 gal", "0.00 gal");
    assert(same(d.value("Stop here: E41.9"), "Could pass Max blend"));
    d.press("Stop here: E41.9"); assert(same(shown(d, engine).range, "Could pass Max: E44"));
    d.capture_dashboard("range-stop-over");
    // More flex than planned: finishes that could pass Max are left out.
    d.open(FuelMenu::Plan); review_fix(d, "4.50 gal", "0.00 gal", "Only gasoline");
    for (size_t i = 0; i < d.page.item_count(); ++i) { Item it = {}; d.page.items->get(i, it); assert(!strstr(it.text, "E43")); }
    d.capture("range-left-out");
  }
}

void range_pages_fit() {
  FakeEngine engine; Dial d(&engine); fix_setup(d, engine);
  range_on(d); d.capture("range-plan-unset"); d.capture_dashboard("range-dash-unset");
  d.open(FuelMenu::Pumps); d.capture("range-pumps-unset");
  set_ranges(d, 0, 100, 0, 100); d.open(FuelMenu::Pumps);
  for (size_t n = 0; n < d.page.item_count(); ++n) { d.capture("range-pumps"); d.key(kNavNext); }
  now += 1000; engine.set(30); d.capture_dashboard("range-dash-wide");
  now += 1000; engine.set(30); d.open(FuelMenu::Plan);
  for (size_t n = 0; n < d.page.item_count(); ++n) { d.capture("range-plan"); d.key(kNavNext); }
  me_prefs p = d.ui.model().prefs(); p.minimum = 1; p.tolerance = 3; assert(d.ui.model().update_prefs(p));  // both lines under the target
  assert(shown(d, engine).planned && shown(d, engine).range); d.capture_dashboard("range-dash-both");
}

// ---- What is on screen follows the readings -------------------------------
static std::string dash_words(const methanol::Dashboard& d) {
  std::string all;
  for (const char* t : {d.flex, d.gas, d.total, d.ethanol, d.remaining, d.planned, d.reason, d.reason_detail, d.info, d.footer, d.range}) { all += t ? t : "-"; all += '\n'; }
  return all;
}
static void drawn_words(lv_obj_t* node, std::string* all) {
  for (uint32_t i = 0; i < lv_obj_get_child_count(node); ++i) {
    lv_obj_t* const child = lv_obj_get_child(node, i);
    if (lv_obj_check_type(child, &lv_label_class)) { *all += lv_label_get_text(child); *all += '\n'; }
    drawn_words(child, all);
  }
}
// Every word of a page as drawn, not only its rows.
static std::string page_words(Dial& d) {
  std::string all;
  d.renderer.invalidate(); assert(d.renderer.render(d.page, d.frame));
  drawn_words(d.renderer.surface().screen(), &all);
  return all;
}
// One second as main.cpp spends it: the screen is redrawn only when
// live_changed() asks for it, and must then always say what a new frame would.
static void second_on_screen(Dial& d, FakeEngine& engine, bool on_page, std::string* shown) {
  now += 1000; engine.set(engine.r.percent);
  const bool redraw = d.ui.live_changed() && (!on_page || d.ui.page_needs_live_redraw());
  std::string fresh;
  if (on_page) { d.page = Page(); d.ui.render(d.page); fresh = page_words(d); }
  else fresh = dash_words(d.built_not_shown());
  if (!redraw && fresh != *shown) fprintf(stderr, "on screen:\n%s\nshould say:\n%s\n", shown->c_str(), fresh.c_str());
  assert(redraw || fresh == *shown);
  *shown = fresh;
  if (on_page) present_page(d.ui, 0); else present(d.ui, 0);
}

void screen_follows_the_wait() {
  FakeEngine engine; Dial d(&engine); fix_setup(d, engine);
  assert(!same(d.dashboard().flex, "--"));
  // Fuel added without Start fill, twice: each time the level settles first,
  // then E% has to. The second time only the wait's words change.
  for (int refill = 1; refill <= 2; ++refill) {
    d.feed.set_l(1 + refill, (10 + 1.5 * refill) * kGal);
    std::string shown = dash_words(d.dashboard());
    bool level = false, ethanol = false;
    for (int i = 0; i < 60; ++i) {
      second_on_screen(d, engine, false, &shown);
      level = level || shown.find("Level still settling") != std::string::npos;
      ethanol = ethanol || (level && shown.find("Waiting for ethanol") != std::string::npos);
    }
    assert(level && ethanol);
  }
}

void screen_follows_the_ethanol_source() {
  FakeEngine engine; Dial d(&engine); fix_setup(d, engine); fix_hold(d);
  d.open(FuelMenu::Tank);
  std::string shown = page_words(d);
  for (int i = 0; i < 3; ++i) second_on_screen(d, engine, true, &shown);
  engine.r.source = methanol::engine::Source::Obd;  // same percent, another source
  const std::string before = shown;
  for (int i = 0; i < 10; ++i) second_on_screen(d, engine, true, &shown);
  assert(shown != before);
}

void screen_follows_the_correction_check() {
  FakeEngine engine; Dial d(&engine); fix_setup(d, engine); fix_hold(d);
  d.feed.set_l(2, 14 * kGal); now += 1000; engine.set(30); d.dashboard();
  review_fix(d, "1.00 gal", "0.00 gal");
  // Entering the amounts took long enough to settle: the level moves once more.
  d.feed.set_l(3, 14.5 * kGal); now += 1000; engine.set(30); d.draw(); present_page(d.ui, 0);
  std::string shown = page_words(d);
  assert(shown.find("check the amounts") == std::string::npos);
  for (int i = 0; i < 40; ++i) second_on_screen(d, engine, true, &shown);
  assert(shown.find("check the amounts") != std::string::npos);
}

// Texts that were cut short at 800x480 (some at 1280x480 too).
void long_texts_fit() {
  FakeEngine engine; Dial d(&engine); fix_setup(d, engine);
  d.open(FuelMenu::Plan); d.press("Fill"); d.press("Fill");
  assert(same(d.value("Fill"), "Minimum for target")); d.capture("fit-minimum");
  d.press("Fill");
  me_prefs p = d.ui.model().prefs(); p.level_manual = 1; assert(d.ui.model().update_prefs(p));
  for (int s = FuelMenu::Plan; s <= FuelMenu::Display; ++s) { d.open(FuelMenu::Screen(s)); d.capture("fit-manual-level"); }
  p.level_manual = 0; assert(d.ui.model().update_prefs(p));
  range_on(d); set_ranges(d, 10, 10, 70, 80);
  p = d.ui.model().prefs(); p.flex = 85; assert(d.ui.model().update_prefs(p));
  now += 1000; engine.set(30); d.open(FuelMenu::Plan);
  assert(page_words(d).find("outside its range") != std::string::npos); d.capture("fit-range-outside");
  // Before Tank size and Max blend are confirmed.
  MemoryStore store; Dial first(&engine); first.ui.use_store(&store);
  first.feed.set(1, 20); engine.set(10); now += 1000; first.dashboard();
  first.open(FuelMenu::Plan); first.capture("fit-setup");
  first.press("Tolerance"); first.turn(1); first.key(kNavSelect); first.capture("fit-setup-changed");
  assert(same(first.ui.save_line(), "Kept once Tank size and Max blend are confirmed."));
}
}  // namespace

namespace {
// ---- Release check of the fuel math (r1) ----------------------------------

// Manual fuel level, a corrected full tank: the pump's rounded amounts can add
// up to a few hundredths over Tank size. Fill done still takes the fill.
void r1_corrected_full_tank_finishes() {
  int over = 0;
  for (int i = 0; i < 12; ++i) {
    FakeEngine engine; Dial d(&engine); MemoryStore store; attach(d, &store);
    engine.set(10); now += 1000;
    manual_ethanol_e10(d);
    d.open(FuelMenu::Tank); d.press("Fuel level");
    d.press("Fuel in tank"); d.turn(-9); d.key(kNavSelect);
    assert(me_manual(&d.ui.model().state, 0, 5 + i * 0.7));
    const methanol::Dashboard dash = d.dashboard();
    assert(!dash.reason);
    const double start = me_get_readings(&d.ui.model().state, now).remaining;
    const std::string flex = dash.flex, gas = dash.gas;
    press_fuel(d); assert(d.ui.plan_held()); now += 1500; d.dashboard();
    review_fix(d, flex.c_str(), gas.c_str());
    std::string stop = page_labels(d);
    const size_t at = stop.find("Stop here"); assert(at != std::string::npos);
    stop = stop.substr(at, stop.find('=', at) - at);
    d.press(stop.c_str());
    if (start + (atof(flex.c_str()) + atof(gas.c_str())) * kGal > d.ui.model().prefs().capacity + 1e-6) ++over;
    now += 2000; d.open(FuelMenu::Plan); d.press("Done fueling: update tank");
    assert(!d.ui.plan_held());
    d.open(FuelMenu::Tank); assert(same(d.value("Fuel in tank"), "15.85 gal"));
  }
  assert(over);  // the case this is about came up
}

// More fuel than Tank size pauses a held plan and says to check Tank size: a
// larger one can then be entered, and Fill done works. Nothing else can change.
void r1_paused_plan_takes_a_larger_tank() {
  FakeEngine engine; Dial d(&engine); MemoryStore store; attach(d, &store);
  d.feed.set(1, 20); engine.set(10); now += 1000; d.dashboard();
  press_fuel(d); assert(d.ui.plan_held());
  const std::string flex = d.dashboard().flex, gas = d.dashboard().gas;
  d.open(FuelMenu::Tank); d.press("Tank size");
  assert(same(d.ui.notice(), "Cancel the held plan to change this."));  // not paused: locked
  now += 1000; d.feed.set(2, 61); engine.set(10); settle(d, &engine);
  assert(same(d.dashboard().reason, "Check Tank size"));
  d.open(FuelMenu::Pumps); d.press("Flex fuel pump");
  assert(same(d.ui.notice(), "Cancel the held plan to change this."));
  d.open(FuelMenu::Tank);
  d.press("Tank size"); d.turn(-3); d.key(kNavSelect);  // smaller: refused
  assert(d.ui.model().prefs().capacity == 60);
  if (d.ui.editing()) d.key(kNavBack);
  d.press("Tank size"); d.turn(6); d.key(kNavSelect);
  assert(d.ui.model().prefs().capacity > 61 && d.ui.plan_held());
  const methanol::Dashboard x = d.dashboard();
  assert(!x.reason && flex == x.flex && gas == x.gas);  // the held amounts stay
  press_fuel(d); assert(!d.ui.plan_held());
}

// Auto E%: a fill that left the blend as it was (the flex pump gave nothing
// like its label) waits for a change that can't come. Once the engine has used
// 4 L of that fill, a reading steady for 5 minutes is the tank's.
void r1_unchanged_blend_ends_the_wait() {
  for (int restart = 0; restart < 2; ++restart) {
    FakeEngine engine; MemoryStore store;
    Dial* d = new Dial(&engine); attach(*d, &store);
    fill_at_20(*d, engine, 20);
    now += 1000; d->feed.set(3, 59); engine.set(10); settle(*d, &engine);
    // Parked, the old reading never counts, however long it holds.
    drive(*d, engine, 10, 900000);
    assert(same(d->dashboard().reason, "Waiting for ethanol"));
    now += 1000; d->feed.set(4, 56); drive(*d, engine, 10, 600000);  // 3 L used: not yet
    assert(same(d->dashboard().reason, "Waiting for ethanol"));
    if (restart) { delete d; d = new Dial(&engine); attach(*d, &store); d->feed.set(1, 56); drive(*d, engine, 10, 60000); }
    now += 1000; d->feed.set(5, 50); drive(*d, engine, 10, 400000);
    // It plans from E10 again (10 L of room can't reach E40, and it says so).
    assert(d->dashboard().reason && !strstr(d->dashboard().reason, "Waiting"));
    delete d;
  }
  // The usual case is untouched: a blend that did change is taken as before.
  FakeEngine engine; Dial d(&engine);
  fill_at_20(d, engine, 20);
  now += 1000; d.feed.set(3, 59); engine.set(10); settle(d, &engine);
  drive(d, engine, 10, 60000); drive(d, engine, 40, 40000);
  assert(!same(d.dashboard().reason, "Waiting for ethanol"));
}

// The dashboard is redrawn when one wait gives way to another: whatever it
// shows is what a fresh draw would show, unless live_changed() said so.
void r1_wait_reason_is_redrawn() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(10); now += 1000; d.dashboard(); settle(d, &engine);
  std::string shown;
  bool rise = false;
  for (int t = 0; t < 300; ++t) {
    now += 1000; engine.set(10);
    if (t == 5) d.feed.set(2, 40);    // fuel added without Start fill
    if (t == 100) d.feed.set(3, 60);  // and more, during the wait for its blend
    const bool changed = d.ui.live_changed();
    const methanol::Dashboard x = d.built_not_shown();
    const std::string is = std::string(x.reason ? x.reason : "") + "/" + (x.reason_detail ? x.reason_detail : "") + "/" +
                           (x.footer ? x.footer : "");
    if (t && !changed) assert(is == shown);
    shown = is; present(d.ui, 0);
    rise = rise || is.find("Fuel level rose") != std::string::npos;
  }
  assert(rise);
}

// ---- 1.0.3: found with random drives, each fails on 1.0.2 ------------------
static bool checking(Dial& d) { return same(d.dashboard().reason, "Checking fuel level"); }
static bool recipe(Dial& d) { const methanol::Dashboard x = d.dashboard(); return !x.reason && !same(x.flex, "--"); }
static std::string tank(Dial& d) { d.open(FuelMenu::Tank); return d.value("Fuel in tank"); }

// NBT Manager's fuel feed starts over (counting from 1) when its app host was
// held up. A level that had moved meanwhile never counted: "Checking fuel
// level" stayed until MEthanol was opened again. Now it counts once the feed
// has been read for 5 minutes (this changes B16-01).
void s1_restarted_feed_counts_in_the_end() {
  for (int kind = 0; kind < 4; ++kind) {
    // 0: a level 1 L lower that stays. 1: going down while driving. 2: the
    // number the last message had, with another level. 3: as 0, looked at for
    // 2 minutes at a time, with 10 minutes between.
    FakeEngine engine; Dial d(&engine);
    d.feed.set(kind == 2 ? 1 : 30, 40); engine.set(10); now += 1000; partial(d, 15, 10); settle(d, &engine);
    assert(recipe(d) && tank(d) == "10.57 gal");
    unsigned seq = 1, l = kind == 2 ? 50 : 39;
    now += 1000; d.feed.set(seq, l); engine.set(10); d.dashboard();
    for (int t = 1; t < 290; ++t) {
      if (kind == 1 && t % 60 == 0) d.feed.set(++seq, --l);
      if (kind == 3 && t % 120 == 0) now += 600000;
      now += 1000; engine.set(10); d.dashboard();
      if (t > 11) assert(checking(d) && !shows(d.dashboard(), "gal"));
    }
    press_fuel(d); assert(!d.ui.plan_held());
    drive(d, engine, 10, 20000);
    assert(!checking(d));
    if (kind != 2) assert(recipe(d));  // 10 L more in the tank: a refill, whose blend it waits for
    assert(tank(d) == (kind == 2 ? "13.21 gal" : l == 39 ? "10.30 gal" : "9.25 gal"));
    // From here on each new level counts at once.
    now += 1000; d.feed.set(++seq, l - 1); engine.set(10); d.dashboard();
    assert(!checking(d) && tank(d) == (kind == 2 ? "12.94 gal" : l == 39 ? "10.04 gal" : "8.98 gal"));
  }
  {  // Control: older and newer messages taking turns never count, however long.
    FakeEngine engine; Dial d(&engine);
    d.feed.set(5000, 40); engine.set(10); now += 1000; d.dashboard(); settle(d, &engine);
    for (int t = 0; t < 900; ++t) {
      if (t % 12 == 0) d.feed.set(1 + t / 12, 20);
      if (t % 12 == 6) d.feed.set(5000, 40);
      now += 1000; engine.set(10); d.dashboard();
      if (t % 30 == 0) assert(tank(d) == "10.57 gal");
    }
  }
  {  // A fill done before the feed started over is measured then (B12-06).
    FakeEngine engine; Dial d(&engine);
    d.feed.set(60000, 20); engine.set(10); now += 1000;
    partial(d, 30, 20);
    now += 1000; engine.set(10); d.dashboard();
    press_fuel(d); now += 2000; engine.set(10); d.dashboard(); press_fuel(d);
    for (unsigned s = 1; s < 290; ++s) { now += 1000; d.feed.set_range(s, 40, 400 - s); engine.set(30); d.dashboard(); }
    assert(d.ui.model().prefs().history_count == 0 && checking(d));
    for (unsigned s = 290; s < 340; ++s) { now += 1000; d.feed.set_range(s, 40, 400 - s); engine.set(30); d.dashboard(); }
    assert(d.ui.model().prefs().history_count == 1 && near(observed0(d), 20) && !checking(d));
  }
}

// The gauge climbs a liter every 2 s, as at the pump.
static void climb(Dial& d, FakeEngine& engine, uint64_t* seq, unsigned from, unsigned to, unsigned e) {
  for (unsigned l = from; l <= to; ++l) { now += 2000; d.feed.set(++*seq, l); engine.set(e); d.dashboard(); }
}
static void used_to(Dial& d, FakeEngine& engine, uint64_t seq, unsigned l, unsigned e) {
  now += 1000; d.feed.set(seq, l); engine.set(e); d.dashboard(); drive(d, engine, e, 40000);
}
// MEthanol opened while fuel goes in: no level settles before the fill is
// over, and the lowest one saved can be from before much of the tank was
// used. The fill was missed, and plans used the blend from before it.
void s1_opened_while_pumping() {
  for (int kind = 0; kind < 4; ++kind) {
    // 0: Auto ethanol. 1: Manual ethanol. 2: Auto, the level set to Manual
    // while it climbs. 3: Auto, an earlier fill still being checked.
    MemoryStore store; FakeEngine engine; uint64_t seq = 0;
    {
      Dial d(&engine); attach(d, &store);
      if (kind == 3) { auto_partial_done(d, engine); used_to(d, engine, 2, 40, 10); assert(near(observed0(d), 20)); }
      else {
        d.feed.set(1, 50); engine.set(10); now += 1000; partial(d, 15, 10); settle(d, &engine);
        if (kind == 1) manual_ethanol_e10(d);
        drive(d, engine, 10, 60000); assert(recipe(d));
      }
    }
    Dial r(&engine); attach(r, &store);      // opened at the pump, nearly empty
    climb(r, engine, &seq, 12, 30, 10);
    assert(!recipe(r));
    if (kind == 2) { r.open(FuelMenu::Tank); r.press("Fuel level"); enter_level(r, 35); }
    else { climb(r, engine, &seq, 31, 35, 10); settle(r, &engine); }
    if (kind == 1) {
      assert(same(r.dashboard().reason, "Enter ethanol"));
      press_fuel(r); assert(!r.ui.plan_held());
      r.open(FuelMenu::Tank); r.press("Ethanol in tank"); r.turn(20); r.key(kNavSelect);
      partial(r, 30, 10); assert(recipe(r) && same(r.dashboard().ethanol, "E30"));
      continue;
    }
    assert(same(r.dashboard().reason, "Waiting for ethanol"));
    press_fuel(r); assert(!r.ui.plan_held());
    drive(r, engine, 10, 60000); assert(same(r.dashboard().reason, "Waiting for ethanol"));  // still the old fuel
    drive(r, engine, 17, 330000);
    partial(r, 20, 10); assert(recipe(r) && same(r.dashboard().ethanol, "E17"));
    // The mix in the tank says nothing about the earlier fill.
    assert(!verified(r) && r.ui.extras().suggest_flex < 0);
  }
  {  // Control: a gauge that flickers by one liter at the launch isn't a fill.
    MemoryStore store; FakeEngine engine;
    { Dial d(&engine); attach(d, &store); d.feed.set(1, 50); engine.set(10); now += 1000; partial(d, 15, 10); settle(d, &engine); drive(d, engine, 10, 60000); }
    Dial r(&engine); attach(r, &store);
    for (int t = 0; t < 120; ++t) { now += 1000; r.feed.set(1 + t / 7, 12 + t / 7 % 2); engine.set(10); assert(t < 2 || recipe(r)); }
  }
  {  // Control: Ethanol in tank entered before the level has settled is kept.
    MemoryStore store; FakeEngine engine; uint64_t seq = 0;
    { Dial d(&engine); attach(d, &store); d.feed.set(1, 50); engine.set(10); now += 1000; partial(d, 15, 10); manual_ethanol_e10(d); settle(d, &engine); }
    Dial r(&engine); attach(r, &store);
    climb(r, engine, &seq, 12, 35, 10);
    r.open(FuelMenu::Tank); r.press("Ethanol in tank"); r.turn(5); r.key(kNavSelect);
    settle(r, &engine);
    assert(recipe(r) && same(r.dashboard().ethanol, "E15"));
  }
}
// Start fill and Fill done without any fuel, 8 L used, then a fill that ends
// below the level the plan was made at. No fuel was accepted while it went
// in, and a blend that stayed the same was waited for without end.
void s1_fill_after_fuel_was_used() {
  for (int kind = 0; kind < 4; ++kind) {
    const bool reopened = kind & 1, cancelled = kind & 2;  // used with the app closed, opened at the pump; Cancel, not Fill done
    MemoryStore store; FakeEngine engine; uint64_t seq = 1;
    Dial* d = new Dial(&engine); attach(*d, &store);
    d->feed.set(1, 20); engine.set(10); now += 1000; partial(*d, 20, 20);
    now += 1000; engine.set(10); d->dashboard();
    press_fuel(*d); assert(d->ui.plan_held());
    if (cancelled) {  // the level rose for a moment: how much went in is in doubt
      climb(*d, engine, &seq, 21, 22, 10); now += 1000; d->feed.set(++seq, 20); engine.set(10); d->dashboard();
      d->open(FuelMenu::Plan); d->press("Cancel held plan");
    } else { now += 2000; engine.set(10); d->dashboard(); press_fuel(*d); }
    assert(!d->ui.plan_held());
    if (reopened) { delete d; d = new Dial(&engine); attach(*d, &store); seq = 0; }
    else used_to(*d, engine, ++seq, 12, 10);
    climb(*d, engine, &seq, 12, 17, 10);
    d->open(FuelMenu::Plan); d->press("No fuel added: plan again");
    assert(same(d->ui.notice(), "The car reports more fuel: wait for it to settle."));
    assert(same(d->dashboard().fuel_button, "No fuel"));  // not taken: the fill is still waited for
    settle(*d, &engine);
    // Not the plan's fill: no amount is taken for it, and its blend is unknown
    // until the engine's reading has been steady (2 minutes after a Cancel).
    assert(same(d->dashboard().reason, "Waiting for ethanol") && !(observed0(*d) >= 0));
    drive(*d, engine, 10, cancelled ? 90000 : 250000); assert(same(d->dashboard().reason, "Waiting for ethanol"));
    drive(*d, engine, 10, 60000); assert(recipe(*d) && same(d->dashboard().ethanol, "E10"));
    delete d;
  }
}
// The dashboard's bottom line said "waiting for ethanol" or "wait for it to
// settle" beside the next recipe, until the knob was turned.
void s1_messages_end_with_what_they_say() {
  for (int kind = 0; kind < 5; ++kind) {
    const auto footer = [](Dial& d) { const methanol::Dashboard x = d.dashboard(); return std::string(x.footer ? x.footer : ""); };
    FakeEngine engine; Dial d(&engine); MemoryStore store; attach(d, &store);
    if (kind == 4) {  // asked for Ethanol in tank, which is then entered
      d.feed.set(1, 20); engine.set(10); now += 1000; partial(d, 15, 10); manual_ethanol_e10(d); settle(d, &engine);
      used_to(d, engine, 2, 40, 10);
      assert(same(d.ui.notice(), "Enter Ethanol in tank: fuel level rose."));
      d.press("Ethanol in tank"); d.turn(5); d.key(kNavSelect);
      assert(recipe(d) && footer(d).find("Enter") == std::string::npos);
      continue;
    }
    d.feed.set(1, 20); engine.set(10); now += 1000; partial(d, 30, 20);
    now += 1000; engine.set(10); d.dashboard(); press_fuel(d); assert(d.ui.plan_held());
    if (kind == 0) used_to(d, engine, 2, 40, 10);  // measured at Fill done
    now += 2000; engine.set(10); d.dashboard(); press_fuel(d); assert(!d.ui.plan_held());
    std::string said = footer(d);
    if (kind == 1) { used_to(d, engine, 2, 12, 10); used_to(d, engine, 3, 40, 10); said = footer(d); }
    if (kind == 2) { used_to(d, engine, 2, 40, 10); used_to(d, engine, 3, 45, 10); said = footer(d); }
    if (kind == 3) {
      now += 1000; d.feed.set(2, 40); engine.set(10); d.dashboard(); press_fuel(d); said = footer(d);
      drive(d, engine, 10, 30000);
      assert(near(observed0(d), 20) && footer(d).find("settle") == std::string::npos);
    }
    assert(said == (kind == 0 ? "Fill measured: waiting for new ethanol." :
                    kind == 1 ? "Fuel used before the fill: wait for ethanol." :
                    kind == 2 ? "More fuel than the plan: waiting for ethanol." :
                                "The car reports more fuel: wait for it to settle."));
    assert(same(d.dashboard().reason, "Waiting for ethanol"));
    used_to(d, engine, 9, 36, 10);
    me_prefs p = d.ui.model().prefs(); p.fill = 10; assert(d.ui.model().update_prefs(p));  // a plan there is room for
    for (int i = 0; i < 400 && !recipe(d); ++i) drive(d, engine, 30, 1000);
    assert(recipe(d) && footer(d).find("ait") == std::string::npos);
  }
}
// The car gives its level in whole liters. One that goes up by a liter while
// driving (slosh, a slope) isn't fuel that went in: it started the wait for
// ethanol again each time, and ended History's check of a fill.
void s1_a_liter_up_is_no_fuel() {
  for (int kind = 0; kind < 4; ++kind) {
    FakeEngine engine; Dial d(&engine);
    if (kind < 2) {  // the wait after a fill without Start fill; control: 2 L up is fuel
      d.feed.set(1, 20); engine.set(10); now += 1000; partial(d, 30, 15); settle(d, &engine);
      now += 1000; d.feed.set(2, 40); engine.set(10); settle(d, &engine);
      assert(same(d.dashboard().reason, "Waiting for ethanol"));
      for (int t = 0; t < 330; ++t) {
        if (t % 50 == 0) d.feed.set(3 + t / 50, t % 100 ? 40 : 39 - (kind == 1 && t == 200));
        now += 1000; engine.set(25); d.dashboard();
      }
      assert(recipe(d) == (kind == 0));
    } else {         // History's check, once some of the fill was used; the same control
      auto_partial_done(d, engine);
      used_to(d, engine, 2, 40, 10); used_to(d, engine, 3, 35, 20);
      assert(near(observed0(d), 20));
      drive(d, engine, 30, 60000);
      used_to(d, engine, 4, kind == 2 ? 36 : 37, 30); used_to(d, engine, 5, 35, 30);
      drive(d, engine, 30, 200000);
      assert(verified(d) == (kind == 2));
    }
  }
}
// The same with Manual ethanol: a gauge that went up by one liter for 20
// seconds, or while the app was closed, asked for Ethanol in tank again. With
// whole liters that is nearly every drive. 2 L up is fuel, as with Auto.
void s1_a_liter_up_asks_nothing() {
  for (int kind = 0; kind < 4; ++kind) {
    const unsigned up = kind & 1 ? 2 : 1; const bool closed = kind & 2;
    MemoryStore store; FakeEngine engine;
    Dial* d = new Dial(&engine); attach(*d, &store);
    d->feed.set(1, 30); engine.set(10); now += 1000; partial(*d, 30, 15); manual_ethanol_e10(*d); settle(*d, &engine);
    assert(recipe(*d));
    for (unsigned s = 2; s < 8; ++s) { used_to(*d, engine, s, s % 2 ? 29 : 30, 10); assert(recipe(*d)); }
    if (closed) { delete d; d = new Dial(&engine); attach(*d, &store); }
    used_to(*d, engine, closed ? 1 : 8, 29 + up, 10);
    assert(recipe(*d) == (up == 1));
    if (up == 1) { press_fuel(*d); assert(d->ui.plan_held()); }
    else assert(same(d->dashboard().reason, "Enter ethanol"));
    delete d;
  }
}
}  // namespace

int main(int argc, char** argv) {
  if (argc > 1 && !strncmp(argv[1], "--only=", 7)) { only = argv[1] + 7; if (argc > 2) out_dir = argv[2]; }
  else if (argc > 1) out_dir = argv[1];
  RUN(review_b2_01_one_answer_is_no_blend);
  RUN(fix_finishes_the_brief_example);
  RUN(fix_replaces_never_adds);
  RUN(fix_back_and_restarts);
  RUN(fix_limits);
  RUN(fix_stop_here_is_the_fill);
  RUN(fix_cancel_knows_the_fuel);
  RUN(fix_presses_need_the_page);
  RUN(fix_pages_fit);
  RUN(range_off_by_default);
  RUN(range_entries);
  RUN(range_max_blend);
  RUN(range_fill_types);
  RUN(range_with_correction);
  RUN(range_pages_fit);
  RUN(screen_follows_the_wait);
  RUN(screen_follows_the_ethanol_source);
  RUN(screen_follows_the_correction_check);
  RUN(long_texts_fit);
  RUN(first_recipe_needs_two_answers);
  RUN(review_b2_01_accepted_blend_is_kept);
  RUN(accepted_blend_saves_rarely);
  RUN(review_b2_02_unlogged_refill_waits);
  RUN(review_b2_02_wait_is_kept_and_not_overdone);
  RUN(review_b2_02_refill_in_manual_then_auto);
  RUN(review_b2_03_mhd_is_asked_again);
  RUN(review_b2_04_two_sources_never_verify);
  RUN(review_b2_04_source_is_kept_and_old_records_end_unchecked);
  RUN(review_b2_05_old_defaults_are_confirmed_once);
  RUN(review_b2_08_press_needs_the_shown_focus);
  RUN(review_g1_refused_frame_is_not_shown);
  RUN(refused_frame_is_tried_again);
  RUN(review_held_refill_invalidates_manual);
  RUN(review_held_round_trip_ends_previous_check);
  RUN(review_beta16_saved_hold_without_low);
  RUN(review_f7_failure_then_busy_drops_old_reading);
  RUN(review_f6_batch_turns_then_select);
  RUN(review_history_small_amounts);
  RUN(phone_page_follows_the_dashboard);
  RUN(review_f2_manual_level_after_rise);
  RUN(review_f10_cancel_before_level_settles);
  RUN(review_f4_provisional_low_kept_through_restart);
  RUN(review_g2_f9_unconfirmed_setup_holds_plans);
  RUN(defaults_and_pages);
  RUN(every_page_fits_each_screen);
  RUN(unchanged_setup_is_saved);
  RUN(old_blend_never_counts_after_a_changing_fill);
  RUN(same_blend_fill_waits_for_a_steady_reading);
  RUN(swings_after_a_fill_are_waited_out);
  RUN(a_later_swing_waits_again);
  RUN(message_from_a_reading_redraws);
  RUN(review_f8_messages_fit_each_screen);
  RUN(car_fuel_level_stays_current);
  RUN(plan_with_car_level);
  RUN(manual_level_and_units);
  RUN(pumps_and_colors);
  RUN(live_redraw_key);
  RUN(settings_are_kept);
  RUN(engine_answers); RUN(engine_without_mhd); RUN(engine_own_value_is_named);
  RUN(engine_own_value_makes_no_recipe); RUN(engine_own_value_after_a_held_plan); RUN(fresh_install_confirms_both_pumps);
  RUN(beta5_hold_waits_for_its_pumps); RUN(beta5_hold_ends_with_another_pump_blend); RUN(beta5_hold_with_confirmed_inputs_goes_on);
  RUN(beta5_hold_from_engine_value_only_cancels); RUN(beta5_corrected_hold_can_end);
  RUN(engine_answer_after_clock);
  RUN(hold_plan_while_fueling);
  RUN(dashboard_fueling_button);
  RUN(dashboard_save_warning);
  RUN(dashboard_no_plan_reason);
  RUN(saved_only_when_written);
  RUN(save_line_clears_on_revert);
  RUN(hold_focuses_done_fueling);
  RUN(conflict_pauses_held_plan);
  RUN(wait_for_level_after_fill);
  RUN(after_fill_level_cases);
  RUN(accidental_start_and_done);
  RUN(restart_keeps_fueling_state);
  RUN(buttons_and_max_blend);
  RUN(pump_stations);
  RUN(history_and_blend_check);
  RUN(no_fuel_no_history);
  RUN(mew4_settings_load);
  RUN(station_switch_replans);
  RUN(check_survives_mistaken_done);
  RUN(max_blend_is_a_hard_cap);
  RUN(suggestion_stays_with_its_station);
  RUN(blend_check_estimates_are_sound);
  RUN(history_waits_for_settled_level);
  RUN(set_aside_check_survives_restart);
  RUN(refused_edit_changes_nothing);
  RUN(finished_check_is_shown);
  RUN(mew6_round_trip_and_mew5_load);
  RUN(presses_wait_for_a_pending_level);
  RUN(quick_second_press_waits);
  RUN(post_fill_needs_new_inputs);
  RUN(manual_level_never_takes_a_guess);
  RUN(vanished_car_level_is_dropped);
  RUN(live_redraw_only_where_shown);
  RUN(target_button_not_lit);
  RUN(fill_done_checks_the_tank);
  RUN(focus_stays_on_its_action);
  RUN(redraw_after_late_reading);
  RUN(engine_help_matches_the_answer);
  RUN(unreadable_settings_are_kept);
  RUN(volumes_keep_their_value);
  RUN(closest_and_footer);
  RUN(engine_ethanol);
  RUN(engine_ethanol_settings);
  RUN(beta3_p1_1_last_plan_read_only_a);
  RUN(beta3_p1_1_last_plan_read_only_b);
  RUN(beta3_p1_1_last_plan_read_only_c);
  RUN(beta3_p1_2_beta2_plan_over_max_a);
  RUN(beta3_p1_2_beta2_plan_over_max_b);
  RUN(beta3_p1_3_beta2_check_has_no_station);
  RUN(beta3_p1_4_underfill_is_not_proof_a);
  RUN(beta3_p1_4_underfill_is_not_proof_b);
  RUN(beta3_p1_5_one_sample_is_not_the_blend);
  RUN(beta3_p1_6_entered_ethanol_and_source_switch_a);
  RUN(beta3_p1_6_entered_ethanol_and_source_switch_b);
  RUN(beta3_p2_1_gauge_gap_restarts_settle);
  RUN(beta3_p2_2_replayed_level);
  RUN(beta3_p2_3_cancel_and_dip_keep_the_fill_a);
  RUN(beta3_p2_3_cancel_and_dip_keep_the_fill_b);
  RUN(beta3_p2_4_small_fill_completes);
  RUN(beta3_p2_6_rounded_recipe_above_max);
  RUN(beta3_p3_1_minimum_low_blend);
  RUN(beta3_p3_2_labels_a);
  RUN(beta3_p3_2_labels_b);
  RUN(beta3_p3_2_labels_c);
  RUN(beta3_p3_3_estimate_ends_with_an_edit);
  RUN(beta3_p3_4_failed_read_restarts_check);
  RUN(after_fill_wait_always_ends_a);
  RUN(after_fill_wait_always_ends_b);
  RUN(after_fill_wait_always_ends_c);
  RUN(after_fill_wait_always_ends_d);
  RUN(cancel_footer_names_the_cancel);
  RUN(too_small_hint_by_fill_type);
  RUN(busy_answers_keep_the_check);
  RUN(beta2_check_then_fill_still_saves);
  RUN(held_plan_units_rechecked);
  RUN(fill_evidence_survives_a_dip);
  RUN(fill_evidence_survives_a_gap_and_cancel);
  RUN(interrupted_replay_restarts_its_hold);
  RUN(entered_ethanol_survives_restart);
  RUN(pump_estimate_needs_the_amounts);
  RUN(b4_p1_01_rise_latch_survives_restart);
  RUN(b4_p1_02_restored_plan_keeps_pumps);
  RUN(b4_p1_03_manual_fill_then_auto_waits);
  RUN(b4_p1_04_cancel_rise_dip_keeps_level_in_doubt);
  RUN(b4_p1_05_prefill_samples_dont_count);
  RUN(b4_p1_06_new_blend_stops_rehold);
  RUN(b4_p1_07_queued_press_waits_for_a_frame);
  RUN(b4_p1_08_manual_fill_asks_about_the_split);
  RUN(b4_p1_09_failed_read_restarts_the_dwell);
  RUN(b4_p1_10_cancel_retires_the_earlier_check);
  RUN(b4_p2_02_noise_still_settles);
  RUN(b4_p2_03_entered_ethanol_stands_on_mismatch);
  RUN(b4_p2_04_busy_keeps_the_reading);
  RUN(b4_p2_06_stale_level_needs_a_turn);
  RUN(b5_01_queued_press_needs_a_presented_frame);
  RUN(b5_02_source_round_trip_keeps_the_question);
  RUN(b5_03_question_keeps_its_amounts);
  RUN(b5_04_more_fuel_ends_the_question);
  RUN(b5_05_contradiction_survives_a_failed_read);
  RUN(b5_06_restart_keeps_the_rise_after_cancel);
  RUN(b5_07_second_hold_restart_keeps_auto_wait);
  RUN(b5_08_dropped_old_plan_keeps_its_rise);
  RUN(b5_09_cancel_during_outage_is_unresolved);
  RUN(b5_10_manual_level_settles_the_amount);
  RUN(b5_11_replay_pauses_the_settle);
  RUN(b5_12_outage_keeps_replay_screen);
  RUN(b5_13_button_change_redraws);
  RUN(b5_14_question_follows_units);
  RUN(b5_15_unchanged_level_is_fresh);
  RUN(b5_16_closest_for_unpumpable_recipe);
  RUN(b6_01_stale_manual_needs_entry);
  RUN(b6_02_mistaken_second_done_keeps_auto_baseline);
  RUN(b6_03_manual_entry_keeps_auto_obligation);
  RUN(b6_04_yes_rechecks_the_level);
  RUN(b6_06a_rehold_needs_a_read_now);
  RUN(b6_06b_no_fuel_needs_a_read_now);
  RUN(b6_06c_cancel_while_screened_is_unresolved);
  RUN(b6_07_queued_no_fuel_needs_the_warning_seen);
  RUN(b6_08_rehold_latches_new_blend);
  RUN(b6_09_old_message_after_many_updates_stays_screened);
  RUN(b6_10_unobserved_gap_restarts_the_dwell);
  RUN(b6_05_later_rise_reconciles_auto_fill);
  RUN(b6_13_start_binds_shown_amounts);
  RUN(b6_14_outage_cancel_keeps_earlier_check);
  RUN(b6_17_labels_fit);
  RUN(b6_11a_restart_keeps_held_amounts);
  RUN(b6_11b_restart_keeps_small_hold);
  RUN(b6_12_converted_split_is_about);
  RUN(b6_15a_no_station_change_for_a_reachable_blend);
  RUN(b6_15b_boundary_fill_matches);
  RUN(b6_16_history_redraws_corrected_amount);
  RUN(m53_01_old_manual_ethanol_after_restart);
  RUN(m53_02_cancel_with_fuel_invalidates_manual);
  RUN(m53_03_second_done_keeps_the_contradiction);
  RUN(m53_04_no_fuel_keeps_the_owed_blend);
  RUN(m53_05_late_rise_during_the_check);
  RUN(m53_06_start_needs_a_fresh_level);
  RUN(m53_07_plan_page_binds_the_amounts);
  RUN(m53_08_entered_level_resolves_a_cancel);
  RUN(m53_09_corrected_amount_is_saved);
  RUN(m53_10_level_toggle_keeps_the_rise);
  RUN(m53_11_conflict_screening);
  RUN(m53_12_no_fuel_warning_must_be_shown);
  RUN(m53_13_start_keeps_the_shown_split);
  RUN(m53_14_messages_fit);
  RUN(m53_15_cancel_keeps_a_finished_record);
  RUN(m53_16_ready_means_startable);
  RUN(m53_17_old_manual_ethanol_not_current);
  RUN(m53_18_slow_arrival_still_checked);
  RUN(m53_19_restart_keeps_the_reference);
  RUN(m53_20_rise_after_yes);
  RUN(m53_21_two_confirmed_manual_fills);
  RUN(m53_22_failed_save_is_retried);
  RUN(b8_01_legacy_auto_record_keeps_manual_stale);
  RUN(b8_02_check_waits_for_a_late_rise);
  RUN(b8_03_rise_after_yes_blocks_start);
  RUN(b8_04_small_plan_large_rise);
  RUN(b8_05_start_needs_shown_amounts);
  RUN(b8_06_no_fuel_restores_the_reference);
  RUN(b8_07_three_manual_fills_keep_the_baseline);
  RUN(b8_08_plateaus_keep_the_fill_open);
  RUN(b8_09_unconfirmed_save_is_retried);
  RUN(b8_11_forgotten_old_message_needs_to_stand);
  RUN(b8_12_restart_keeps_the_pause);
  RUN(b8_13_engine_labels_fit);
  RUN(b9_01_beta8_record_keeps_manual_stale);
  RUN(b9_02_beta7_pending_waits);
  RUN(b9_03_entered_ethanol_survives_next_fill);
  RUN(b9_04_small_plan_rise_then_dip);
  RUN(b9_05_old_stream_replay_after_restart);
  RUN(b9_06_capacity_conflict_blocks_check);
  RUN(b9_07_no_fuel_keeps_yes_watch);
  RUN(b9_08_rounds_to_nothing);
  RUN(b9_09_retry_clears_warning);
  RUN(b9_10_short_fill_closed_by_use);
  RUN(b9_11_blip_then_yes_needs_the_question);
  RUN(b9_12_press_after_settings_needs_a_paint);
  RUN(b9_13_beta7_verified_not_reopened);
  RUN(b9_14_corrected_amount_needs_fresh_samples);
  RUN(b9_15_second_late_rise_settles);
  RUN(b10_01_old_stream_after_cache_rollover);
  RUN(b10_02_legacy_wait_survives_restart);
  RUN(b10_03_held_rise_survives_restart);
  RUN(b10_04_legacy_manual_needs_entry);
  RUN(b10_05_early_entry_is_the_base);
  RUN(b10_06_refill_after_use_is_its_own);
  RUN(b10_06_unlogged_fill_ends_question);
  RUN(b10_07_no_verify_on_unsettled_level);
  RUN(b10_08_offscreen_row_needs_a_frame);
  RUN(b10_09_beta9_yes_keeps_watch);
  RUN(b10_10_verified_fill_stays_closed);
  RUN(b10_11_one_liter_is_gauge_sized);
  RUN(b10_12_no_hold_while_tiny_fill_watched);
  RUN(b10_13_display_redraws_after_retry);
  RUN(b10_14_short_fill_says_less);
  RUN(b10_15_imported_empty_hold_released);
  RUN(b10_16_too_small_follows_display);
  RUN(b10_17_no_fuel_keeps_estimate);
  RUN(b11_01_evicted_old_message_screened);
  RUN(b11_02_question_ends_when_fuel_used);
  RUN(b11_03_no_fuel_restores_watched_split);
  RUN(b11_04_beta10_verified_stays_closed);
  RUN(b11_05_beta10_pending_waits);
  RUN(b11_06_beta10_held_rise_kept);
  RUN(b11_07_done_waits_for_tiny_fill);
  RUN(b11_08_refill_not_credited_to_check);
  RUN(b11_09_beta10_manual_needs_entry);
  RUN(b11_10_half_liter_from_any_baseline);
  RUN(b11_10_two_liter_drop_from_any_baseline);
  RUN(b11_11_editor_needs_a_frame);
  RUN(b11_12_display_redraws_after_reentry);
  RUN(b11_13_settling_notice_clears);
  RUN(b12_01_old_level_after_restart);
  RUN(b12_06_gapped_restart_settles);
  RUN(b12_07_band_in_milliliters);
  RUN(b12_10_match_in_milliliters);
  RUN(b12_02_restart_refill_not_credited);
  RUN(b12_03_refill_after_check_started);
  RUN(b12_04_refill_after_unseen_fill);
  RUN(b12_05_manual_level_refill);
  RUN(b12_16_manual_entries_end_question);
  RUN(b12_17_unlogged_refill);
  RUN(b12_11_done_notice_follows_state);
  RUN(b12_12_added_since_clears);
  RUN(b12_09_unseen_estimate);
  RUN(b12_18_small_flex_share);
  RUN(b12_19_edited_estimate_stays_gone);
  RUN(b12_08_beta11_records);
  RUN(b13_01_stale_levels_after_restart);
  RUN(b13_02_restart_refill_to_peak);
  RUN(b13_03_unlogged_refill_early_and_restart);
  RUN(b14_01_one_stale_snapshot_reread);
  RUN(b14_02_close_before_first_settle);
  RUN(b14_03_dashboard_hides_amounts_during_rise);
  RUN(b14_04_slow_use_saves_rarely);
  RUN(b15_01_old_samples_never_count);
  RUN(b15_02_review_hides_recipe);
  RUN(b15_03_refill_before_first_settle);
  RUN(b15_04_restart_after_drop);
  RUN(b15_05_manual_level_restart);
  RUN(b15_06_restart_band_is_said);
  RUN(b15_07_source_round_trip);
  RUN(b15_08_exact_liter_after_unsettled_fall);
  RUN(b15_09_entry_during_settle_kept);
  RUN(b15_10_rise_notice_clears);
  RUN(b15_11_hold_cancel_after_refill);
  RUN(b16_01_three_old_samples);
  RUN(b16_02_held_low_survives_restart);
  RUN(b16_03_downward_blip);
  RUN(r1_corrected_full_tank_finishes);
  RUN(r1_paused_plan_takes_a_larger_tank);
  RUN(r1_unchanged_blend_ends_the_wait);
  RUN(r1_wait_reason_is_redrawn);
  RUN(s1_restarted_feed_counts_in_the_end);
  RUN(s1_opened_while_pumping);
  RUN(s1_fill_after_fuel_was_used);
  RUN(s1_messages_end_with_what_they_say);
  RUN(s1_a_liter_up_is_no_fuel);
  RUN(s1_a_liter_up_asks_nothing);
  printf("Fit check: %ld labels in %ld renders\n", fit_labels, fit_renders);
  if (fit_failures) { fprintf(stderr, "%d labels do not fit their boxes\n", fit_failures); return 1; }
  if (only) {
    if (!ran) { fprintf(stderr, "no test named %s\n", only); return 2; }
    return 0;
  }
  puts("Engine ethanol: answers, Auto and Manual, live updates, expiry and kept choice passed");
  puts("Fuel settings: pages, car fuel level, planning, manual level, units, colors and kept settings passed");
  return 0;
}
