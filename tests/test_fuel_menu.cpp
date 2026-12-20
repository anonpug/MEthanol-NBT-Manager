// SPDX-License-Identifier: MPL-2.0
// Off-car test of the vehicle's fuel settings: the real rotary dispatch and
// SDK offscreen renderer, with invented car-data values and clock. With an
// output folder argument it also writes each page as a 1280x480 PPM.
#if defined(ME_HOST_PREVIEW) || defined(__arm__) || defined(__QNXNTO__)
#error "Compile this test without the desktop fixture and never for a vehicle"
#endif

#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include <vector>
#include "fuel_menu.hpp"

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
  void set(uint64_t s, unsigned liters) {
    char t[96];
    snprintf(t, sizeof t, "{\"fuel\":{\"range\":%u,\"reserve\":0,\"tanklevel\":%u}}", liters * 10, liters);
    has = true; seq = s; text = t;
  }
};

const char* out_dir = NULL;

static bool last_plan(const methanol::Dashboard& x) {
  return x.info && !strncmp(x.info, "Last plan", 9) && !x.reason && !same(x.flex, "--");
}

// The engine's MHD ethanol reading, set by hand; counts how often it is asked.
struct FakeEngine : methanol::EthanolFeed {
  methanol::engine::Reading r;
  int asks = 0;
  methanol::engine::Reading latest() override { ++asks; return r; }
  void set(unsigned percent) {
    r.status = methanol::engine::Status::Ok; r.percent = percent; r.at = now; ++r.sequence;
  }
  void fail(methanol::engine::Status status) { r.status = status; r.at = now; ++r.sequence; }
};

struct MemoryStore : methanol::SettingsStore {
  std::vector<unsigned char> bytes;
  int saves = 0;
  Saved next = Saved::Ok;
  bool unreadable = false;  // the file is there but can't be read this time
  Loaded load(methanol::Workspace& fresh) override {
    if (unreadable) return Loaded::Unreadable;
    return !bytes.empty() && fresh.decode(bytes.data(), unsigned(bytes.size())) ? Loaded::Ok : Loaded::None;
  }
  Saved save(const methanol::Workspace& current) override {
    ++saves;
    if (next == Saved::Failed) return next;
    bytes.resize(methanol::Workspace::PreferenceBytes);
    assert(current.encode(bytes.data(), unsigned(bytes.size())));
    return next;
  }
};

struct Dial {
  FakeFeed feed;
  FuelMenu ui;
  Page page;
  PageRenderer renderer;
  std::vector<unsigned char> pixels;
  Frame frame;
  explicit Dial(methanol::EthanolFeed* engine = NULL)
      : ui(clock_ms, &feed, engine), pixels(1280 * 480 * 4), frame{pixels.data(), 1280, 480, 1280 * 4} {}
  void draw() {
    page = Page(); ui.render(page);
    renderer.invalidate(); assert(renderer.render(page, frame));
  }
  void open(FuelMenu::Screen s) { ui.open(s); draw(); }
  void key(NavKey k, uint64_t gap = 200) {
    now += gap;
    const NavEvent ev = {k, 0, 0};
    if (!ui.edit(ev) && !ui.navigate(k) && !(k == kNavBack && ui.up())) {
      const Action a = handle(page, ev, renderer); ui.focus(page.focus);
      if (a.kind == Action::kChoose) ui.select(a.index);
    }
    draw();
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
    const size_t i = row(label);
    if (i >= page.item_count()) fprintf(stderr, "no row \"%s\" on this page\n", label);
    assert(i < page.item_count());
    for (size_t n = 0; n < page.item_count() && page.focus != i; ++n) key(kNavNext);
    assert(page.focus == i); key(kNavSelect);
  }
  void turn(int clicks) { for (int i = 0; i < (clicks < 0 ? -clicks : clicks); ++i) key(clicks < 0 ? kNavPrev : kNavNext); }
  methanol::Dashboard dashboard() {
    methanol::Dashboard d("--", "--", "--", "--", "--", "--", "--", 0, -1, true);
    ui.update_dashboard(d); return d;
  }
  void capture(const char* name) {
    if (!out_dir) return;
    renderer.invalidate(); renderer.animate(page, 0); assert(renderer.render(page, frame));
    save(name);
  }
  void capture_dashboard(const char* name) {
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

// Let the car's fuel level hold for the 20 s a fill needs before it counts,
// keeping the engine's reading fresh (same value).
static void settle(Dial& d, FakeEngine* e = NULL) {
  for (int i = 0; i < 8; ++i) {
    now += 3000;
    if (e && e->r.status == methanol::engine::Status::Ok) e->set(e->r.percent);
    d.dashboard();
  }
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
  // Manager subscribed again: its sequence starts over.
  d.feed.set(1, 25); now += 100; d.draw();
  assert(same(d.value("Fuel in tank"), "6.60 gal"));
  // The same text, the same sequence, read again and again: still one value.
  for (int i = 0; i < 40; ++i) { now += 25; d.draw(); }
  assert(same(d.value("Fuel in tank"), "6.60 gal"));
  // Pressing the read-only row explains how to type a level.
  d.press("Fuel in tank");
  assert(same(d.value("Fuel in tank"), "6.60 gal"));
  d.capture("tank-auto");
  // An unusable value replaces the reading at once.
  d.feed.seq = 2; d.feed.text = "{\"fuel\":{}}"; now += 100; d.draw();
  assert(d.ui.level() == FuelMenu::Level::Unreadable && same(d.value("Fuel in tank"), "Unreadable"));
  assert(same(d.dashboard().remaining, "--"));
  // More fuel than the tank holds: say so instead of planning with it.
  d.feed.set(3, 70); now += 100; d.draw();
  assert(d.ui.level() == FuelMenu::Level::TooHigh && same(d.value("Fuel in tank"), "Above tank size"));
  d.press("Tank size"); d.turn(4); d.key(kNavSelect);  // 15.90 -> 16.30 gal = 61.7 L
  d.feed.set(4, 61); now += 100; d.draw();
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
  assert(d.ui.dashboard_event(kNavSelect));
  assert(same(d.dashboard().target, "E40"));
  d.open(FuelMenu::Plan);
  d.press("Done fueling: update tank");
  // With the car's level, the blend is recorded once that level confirms the fill.
  // Until then the last plan stays on screen.
  assert(same(d.dashboard().ethanol, "E20") && !d.dashboard().reason && last_plan(d.dashboard()));
  d.feed.set(8, 60); now += 1000; d.draw();  // 30 L in, as planned
  assert(last_plan(d.dashboard()));  // counted once the level has held 20 s
  settle(d); d.draw();
  assert(same(d.dashboard().ethanol, "E40") && same(d.dashboard().reason, "Tank is full"));
  // Fill type: Full -> Partial -> Minimum -> Full.
  d.press("Fill"); assert(same(d.value("Fill"), "Partial fill") && same(d.value("Fill amount"), "5.00 gal"));
  d.press("Fill amount"); d.turn(-10); d.key(kNavSelect);
  assert(same(d.value("Fill amount"), "4.00 gal"));
  d.press("Fill"); assert(same(d.value("Fill"), "Minimum to reach target") && !d.has("Fill amount"));
  d.press("Fill"); assert(same(d.value("Fill"), "Full tank"));
  // BACK while editing cancels; the value stays.
  d.press("Tolerance"); d.turn(3); assert(same(d.value("Tolerance"), "+/- 3 pts"));
  d.key(kNavBack); assert(same(d.value("Tolerance"), "+/- 0 pts"));
  // The dashboard's Custom button opens Target blend without editing it:
  // turning moves to the next setting, and only a press starts the edit.
  Dial c;
  assert(c.ui.dashboard_event(kNavPrev) && c.ui.preset_focus() == 5);
  assert(!c.ui.dashboard_event(kNavSelect));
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
  d.press("Blue");
  assert(d.ui.model().accent_rgb() == 0x60aaec && same(d.value("Blue"), "Selected"));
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
    d.ui.use_store(&store);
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
    d.press("Green");
    assert(store.saves == 7);
    d.press("Green");
    assert(store.saves == 7);  // nothing changed
    assert(d.ui.apply_accent(0xc5b5ff) && store.saves == 8);  // Manager's setting
    d.draw();
    assert(d.page.item_count() && store.saves == 8);
  }
  {
    Dial d; d.feed.set(1, 30);
    d.ui.apply_accent(0xc5b5ff);  // Manager's setting, as main.cpp applies it first
    d.ui.use_store(&store);
    assert(d.ui.restored() && store.saves == 8);
    d.open(FuelMenu::Plan);
    assert(same(d.value("Target blend"), "E45") && same(d.value("Fill"), "Partial fill"));
    assert(same(d.value("Fill amount"), "18.93 L"));
    d.open(FuelMenu::Tank);
    assert(same(d.value("Ethanol in tank"), "E22") && same(d.value("Units"), "Liters"));
    assert(same(d.value("Fuel level"), "Manual") && entered == d.value("Fuel in tank"));
    assert(d.ui.model().accent_rgb() == 0xc5b5ff);
    // A failed write is reported and tried again with the next change.
    store.next = MemoryStore::Saved::Failed;
    d.press("Units");
    d.open(FuelMenu::Display);
    assert(d.page.item_count() && store.saves == 9);
    d.capture("display-save-failed");
    store.next = MemoryStore::Saved::Ok;
    d.press("Blue");
    assert(store.saves == 10);
    d.capture("display");
    Dial again; again.ui.apply_accent(0xc5b5ff); again.ui.use_store(&store);
    again.open(FuelMenu::Tank);
    assert(same(again.value("Units"), "US gallons") && again.ui.model().accent_rgb() == 0x60aaec);
    // NBT Manager's accent changed while the app was closed: it wins.
    Dial changed; changed.ui.apply_accent(0xef7777); changed.ui.use_store(&store);
    assert(changed.ui.restored() && changed.ui.model().accent_rgb() == 0xef7777);
    assert(store.saves == 11);  // the new Manager setting is recorded once
    changed.open(FuelMenu::Pumps);
    assert(store.saves == 11);
    // Manager's setting changed back: the record now matches it, so it wins again.
    Dial back; back.ui.apply_accent(0xc5b5ff); back.ui.use_store(&store);
    assert(back.ui.model().accent_rgb() == 0xc5b5ff && store.saves == 12);
    Dial same_again; same_again.ui.apply_accent(0xc5b5ff); same_again.ui.use_store(&store);
    assert(same_again.ui.model().accent_rgb() == 0xc5b5ff && store.saves == 12);  // nothing to write
  }
  {
    // A record from before car data (no level choice) still restores.
    MemoryStore old;
    methanol::Workspace w;
    me_prefs p = w.prefs(); p.capacity = 50; p.level_manual = 1; p.ethanol_manual = 0; w.state.prefs = p;
    old.bytes.resize(ME_PREF_BYTES);
    assert(me_encode_prefs(&w.prefs(), old.bytes.data()));
    Dial d; d.ui.use_store(&old);
    d.open(FuelMenu::Tank);
    assert(d.ui.restored() && same(d.value("Tank size"), "13.21 gal") && same(d.value("Fuel level"), "Manual"));
    assert(same(d.value("Ethanol in tank"), "Not entered"));
  }
  {
    // No store (as in a health check): nothing is written.
    Dial d; d.open(FuelMenu::Display);
    d.press("Rose");
    assert(d.ui.model().accent_rgb() == 0xef7777);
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
  assert(parse(busy, 3, &pct) == Status::NoAnswer && parse(pending, 3, &pct) == Status::NoAnswer);
  assert(parse(refused, 2, &pct) == Status::Unreadable);
  assert(kRequest[0] == 0x2C && kRequest[1] == 0x88 && kRequest[2] == 0x01 && kEngine == 0x12);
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
  d.ui.dashboard_event(kNavNext); d.ui.dashboard_event(kNavNext); d.ui.dashboard_event(kNavSelect);  // E50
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
  now += 1000; d.feed.set(++seq, 20); engine.set(25); now += 1000;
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
  assert(d.ui.preset_focus() == 4 && d.ui.dashboard_event(kNavSelect));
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
  assert(d.ui.preset_focus() == 0 && d.ui.dashboard_event(kNavSelect));
  assert(d.ui.model().prefs().target == 40 && same(d.dashboard().footer, "Plan held: press Fill done first."));
  for (int i = 0; i < 4; ++i) d.ui.dashboard_event(kNavNext);
  assert(d.ui.dashboard_event(kNavSelect));
  dash = d.dashboard();
  assert(!d.ui.plan_held() && same(dash.fuel_button, "Start fill") && !dash.fuel_active);
  // The level 58 L counts once it has held 20 s: until then the last plan stays.
  assert(last_plan(dash));
  settle(d, &engine);
  dash = d.dashboard();
  assert(!last_plan(dash) && same(dash.reason, "Waiting for ethanol"));
  // No plan yet: nothing is held, and the footer says so.
  Dial empty;
  for (int i = 0; i < 4; ++i) empty.ui.dashboard_event(kNavNext);
  assert(empty.ui.dashboard_event(kNavSelect) && !empty.ui.plan_held());
  assert(same(empty.dashboard().footer, "No plan to hold yet."));
  // Once a plan is ready, that message goes and the button can hold it.
  FakeEngine later_engine;
  Dial later(&later_engine);
  later_engine.fail(methanol::engine::Status::NoAnswer); now += 1000;
  for (int i = 0; i < 4; ++i) later.ui.dashboard_event(kNavNext);
  assert(later.ui.dashboard_event(kNavSelect) && same(later.dashboard().footer, "No plan to hold yet."));
  later.feed.set(1, 20); later_engine.set(10); now += 1000;
  dash = later.dashboard();
  assert(!same(dash.footer, "No plan to hold yet.") && same(dash.footer, "Ethanol from engine, fuel level from car"));
  assert(later.ui.dashboard_event(kNavSelect) && later.ui.plan_held());
}

// A dashboard press whose change can't be saved says so in the footer, as the
// settings pages do. A failed write is tried again when the settings change,
// not on every knob click in between.
void dashboard_save_warning() {
  FakeEngine engine;
  Dial d(&engine);
  MemoryStore store;
  d.ui.use_store(&store);
  d.feed.set(1, 20); engine.set(10); now += 1000;
  store.next = methanol::SettingsStore::Saved::Failed;
  assert(d.ui.dashboard_event(kNavSelect) && d.ui.model().prefs().target == 30 && store.saves == 1);
  assert(same(d.dashboard().footer, "Changed, but not saved on the head unit."));
  store.next = methanol::SettingsStore::Saved::Ok;
  for (int i = 0; i < 3; ++i) d.ui.dashboard_event(i % 2 ? kNavPrev : kNavNext);
  assert(store.saves == 1 && same(d.dashboard().footer, "Changed, but not saved on the head unit."));
  // Pressing the same preset again changes nothing, so it writes nothing.
  assert(d.ui.preset_focus() == 1);
  d.ui.dashboard_event(kNavPrev);
  assert(d.ui.dashboard_event(kNavSelect) && store.saves == 1);
  // The next change writes, and a confirmed save clears the warning. (E40 is
  // the saved default, so pressing it would write nothing: use E50.)
  d.ui.dashboard_event(kNavNext); d.ui.dashboard_event(kNavNext);
  assert(d.ui.dashboard_event(kNavSelect) && d.ui.model().prefs().target == 50 && store.saves == 2);
  assert(same(d.dashboard().footer, "Ethanol from engine, fuel level from car"));
  store.next = methanol::SettingsStore::Saved::Uncertain;
  d.ui.dashboard_event(kNavNext);
  assert(d.ui.dashboard_event(kNavSelect) && store.saves == 3);
  assert(same(d.dashboard().footer, "Changed. The head unit did not confirm the save."));
  // Pressing the preset that is already set changes nothing and warns of nothing.
  store.next = methanol::SettingsStore::Saved::Failed;
  d.ui.dashboard_event(kNavPrev); d.ui.dashboard_event(kNavNext);
  assert(d.ui.dashboard_event(kNavSelect) && store.saves == 3);
  assert(same(d.dashboard().footer, "Ethanol from engine, fuel level from car"));
}

// Changing a value back to the saved one leaves nothing unsaved, so the
// Display page stops saying settings could not be saved.
void save_line_clears_on_revert() {
  FakeEngine engine; Dial d(&engine); MemoryStore store; d.ui.use_store(&store);
  d.feed.set(1, 20); engine.set(10); now += 1000;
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
  d.ui.dashboard_event(kNavSelect);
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
  d.ui.dashboard_event(kNavSelect);    // Fill done waits
  assert(d.ui.plan_held());
  d.open(FuelMenu::Plan);
  assert(d.has("Done fueling: update tank"));
  now += 1000; d.feed.set(3, 59); engine.set(10); d.draw();
  x = d.dashboard();
  assert(!x.reason && !same(x.flex, "--"));
  assert(!same(x.footer, "Fuel in tank is more than Tank size. Check Tank page.") &&
         !same(x.footer, "Plan paused: check Tank size"));
  d.ui.dashboard_event(kNavSelect);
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
    d.ui.dashboard_event(kNavSelect); assert(d.ui.plan_held());
    const std::string flex = d.dashboard().flex, gas = d.dashboard().gas;
    now += 2000; engine.set(10);
    d.ui.dashboard_event(kNavSelect); assert(!d.ui.plan_held());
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
    assert(same(x.reason, "Waiting for ethanol") && same(x.reason_detail, "New blend after a drive"));
    assert(same(x.footer, "Waiting for the new blend from the engine") && same(x.flex, "--"));
    d.capture_dashboard("dashboard-new-blend");
    assert(same(x.ethanol, "E10"));  // live E% stays on screen
    now += 1000; engine.set(38); x = d.dashboard();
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
  d.ui.dashboard_event(kNavSelect); assert(d.ui.plan_held());
  now += 2000; d.feed.set(2, level_at_done); engine.set(10); d.dashboard();
  now += 2000; engine.set(10);
  d.ui.dashboard_event(kNavSelect); assert(!d.ui.plan_held());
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
    d.ui.dashboard_event(kNavSelect);                         // Start fill again
    x = d.dashboard();
    assert(d.ui.plan_held() && same(x.fuel_button, "Fill done"));
    assert(flex == x.flex && gas == x.gas && total == x.total);
    now += 2000; d.feed.set(3, 59); engine.set(10); d.dashboard();  // this time it fills
    now += 2000; engine.set(10);
    d.ui.dashboard_event(kNavSelect);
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
    d.ui.dashboard_event(kNavSelect);
    assert(same(d.dashboard().reason, "Waiting for fuel"));
  }
  {  // the target it already has, from a preset or Custom: the last plan stays
    FakeEngine engine; Dial d(&engine); fill_at_20(d, engine, 20);
    const std::string flex = d.dashboard().flex;
    for (int i = 0; i < 3; ++i) d.ui.dashboard_event(kNavPrev);  // E40, the current target
    d.ui.dashboard_event(kNavSelect);
    assert(same(d.dashboard().target, "E40") && last_plan(d.dashboard()) && flex == d.dashboard().flex);
    d.ui.dashboard_event(kNavPrev); d.ui.dashboard_event(kNavPrev);  // to Custom (wraps)
    assert(d.ui.preset_focus() == 5 && !d.ui.dashboard_event(kNavSelect));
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
    d.ui.dashboard_event(kNavSelect);
    methanol::Dashboard x = d.dashboard();
    assert(same(x.target, "E50") && same(x.reason, "Waiting for fuel") && same(x.fuel_button, "No fuel"));
    d.capture_dashboard("dashboard-no-fuel-added");
    for (int i = 0; i < 2; ++i) d.ui.dashboard_event(kNavNext);    // the fueling button
    d.ui.dashboard_event(kNavSelect);
    x = d.dashboard();
    assert(!d.ui.plan_held() && !x.reason && same(x.fuel_button, "Start fill") && same(x.ethanol, "E10"));
    FakeEngine engine2; Dial fresh(&engine2);                      // never started a fill
    fresh.feed.set(1, 20); engine2.set(10); now += 1000;
    for (int i = 0; i < 4; ++i) fresh.ui.dashboard_event(kNavNext);
    for (int i = 0; i < 2; ++i) fresh.ui.dashboard_event(kNavPrev);
    fresh.ui.dashboard_event(kNavSelect);
    const methanol::Dashboard y = fresh.dashboard();
    assert(same(x.flex, y.flex) && same(x.gas, y.gas) && same(x.total, y.total));
    d.ui.dashboard_event(kNavSelect);                              // Start fill holds it
    assert(d.ui.plan_held() && same(d.dashboard().flex, x.flex));
  }
  {  // a target out of reach, after No fuel added, says so
    FakeEngine engine; Dial d(&engine); fill_at_20(d, engine, 20);
    d.ui.dashboard_event(kNavNext);                                 // Custom
    assert(!d.ui.dashboard_event(kNavSelect)); d.draw();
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
    d.ui.dashboard_event(kNavSelect);                               // E50
    now += 1000; d.feed.set(3, 22); engine.set(10); d.dashboard();  // still filling
    now += 3000; d.feed.set(4, 59); engine.set(10); d.dashboard();
    assert(same(d.dashboard().reason, "Waiting for fuel"));
    settle(d, &engine);
    assert(same(d.dashboard().target, "E50") && same(d.dashboard().reason, "Waiting for ethanol"));
  }
  {  // No fuel added is refused while a new level is arriving or has risen
    FakeEngine engine; Dial d(&engine); fill_at_20(d, engine, 20);
    for (int i = 0; i < 2; ++i) d.ui.dashboard_event(kNavPrev);
    d.ui.dashboard_event(kNavSelect);
    now += 1000; d.feed.set(3, 40); engine.set(10); d.dashboard();
    d.open(FuelMenu::Plan);
    d.press("No fuel added: plan again");
    assert(same(d.ui.notice(), "The car reports a new level: wait for it to settle."));
    assert(same(d.dashboard().reason, "Waiting for fuel"));
  }
  {  // no car level at all keeps the wait: nothing says what went in
    FakeEngine engine; Dial d(&engine); fill_at_20(d, engine, 20);
    d.feed.has = false;                                             // the car's file is gone
    now += 1000; engine.set(10); d.dashboard();
    now += 2500; engine.set(10);
    for (int i = 0; i < 2; ++i) d.ui.dashboard_event(kNavPrev);
    d.ui.dashboard_event(kNavSelect);
    assert(same(d.dashboard().reason, "Waiting for fuel"));
    d.feed.has = true;
    now += 1000; d.feed.set(3, 45); engine.set(10);                 // then it comes in, risen
    settle(d, &engine);
    assert(same(d.dashboard().reason, "Waiting for ethanol"));      // checked as the fill
  }
  {  // no fuel went in, then a drive: the level drops, nothing waits
    FakeEngine engine; Dial d(&engine); fill_at_20(d, engine, 20);
    now += 60000; d.feed.set(3, 19); engine.set(10);
    settle(d, &engine);
    methanol::Dashboard x = d.dashboard();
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
    FakeEngine engine; Dial d(&engine); d.ui.use_store(&store);
    d.feed.set(1, 20); engine.set(10); now += 1000;
    for (int i = 0; i < 4; ++i) d.ui.dashboard_event(kNavNext);
    d.ui.dashboard_event(kNavSelect); assert(d.ui.plan_held());
    const methanol::Dashboard before = d.dashboard();
    const std::string flex = before.flex, gas = before.gas, total = before.total;
    FakeEngine engine2; Dial r(&engine2); r.ui.use_store(&store);
    now += 5000; r.feed.set(1, 45); engine2.set(10);     // fuel went in while it was off
    methanol::Dashboard x = r.dashboard();
    assert(r.ui.plan_held() && same(x.fuel_button, "Fill done"));
    assert(flex == x.flex && gas == x.gas && total == x.total);
    now += 2000; r.feed.set(2, 60); engine2.set(10); r.dashboard();
    now += 2000; engine2.set(10);
    for (int i = 0; i < 4; ++i) r.ui.dashboard_event(kNavNext);
    r.ui.dashboard_event(kNavSelect);                    // Fill done
    settle(r, &engine2);
    assert(!r.ui.plan_held() && same(r.dashboard().reason, "Waiting for ethanol"));
  }
  {  // restart after Fill done, before the drive: still waits for the new blend
    MemoryStore store;
    FakeEngine engine; Dial d(&engine); d.ui.use_store(&store);
    fill_at_20(d, engine, 59);
    assert(same(d.dashboard().reason, "Waiting for ethanol"));
    FakeEngine engine2; Dial r(&engine2); r.ui.use_store(&store);
    now += 1000; r.feed.set(1, 59); engine2.set(10);
    methanol::Dashboard x = r.dashboard();
    assert(same(x.reason, "Waiting for ethanol") && same(x.flex, "--") && same(x.ethanol, "E10"));
    now += 1000; engine2.set(39);
    assert(!same(r.dashboard().reason, "Waiting for ethanol") && same(r.dashboard().ethanol, "E39"));
    // The wait ended on its own after the restart: that is saved too.
    methanol::Workspace saved;
    assert(saved.decode(store.bytes.data(), unsigned(store.bytes.size())) && saved.fill_memo().flags == 0);
  }
  {  // Manual ethanol: a restart after the level wait ended on its own, then a
     // drive and another restart, never checks the fill again
    MemoryStore store;
    FakeEngine engine; Dial d(&engine); d.ui.use_store(&store);
    d.feed.set(1, 20); engine.set(10); now += 1000;
    d.open(FuelMenu::Tank); d.press("Ethanol source");
    d.press("Ethanol in tank"); d.key(kNavSelect);                 // E10, by hand
    d.open(FuelMenu::Plan); d.press("Start fueling: hold plan");
    now += 2000; d.feed.set(2, 20); d.draw();
    d.press("Done fueling: update tank");                         // the level hasn't moved yet
    assert(last_plan(d.dashboard()));
    FakeEngine e2; Dial r(&e2); r.ui.use_store(&store);
    now += 1000; r.feed.set(1, 60); r.draw();                      // the full tank arrives
    settle(r); r.draw();
    assert(same(r.dashboard().ethanol, "E40"));
    FakeEngine e3; Dial again(&e3); again.ui.use_store(&store);
    now += 600000; again.feed.set(1, 45); again.draw();            // after a drive
    const methanol::Dashboard x = again.dashboard();
    assert(same(x.ethanol, "E40") && !same(x.reason, "Enter ethanol"));
    assert(!same(x.footer, "Fill didn't match the plan: check ethanol"));
  }
  {  // restart with the last plan on screen: it stays, and Start fill holds it
    MemoryStore store;
    FakeEngine engine; Dial d(&engine); d.ui.use_store(&store);
    fill_at_20(d, engine, 20);
    const std::string flex = d.dashboard().flex;
    FakeEngine engine2; Dial r(&engine2); r.ui.use_store(&store);
    now += 1000; r.feed.set(1, 20); engine2.set(10);
    methanol::Dashboard x = r.dashboard();
    assert(last_plan(x) && flex == x.flex);
    for (int i = 0; i < 4; ++i) r.ui.dashboard_event(kNavNext);
    r.ui.dashboard_event(kNavSelect);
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
  {  // a new 25 L arrives in the millisecond of the last value fed
    FakeEngine engine; Dial d(&engine);
    d.feed.set(1, 20); engine.set(10); now += 1000;
    for (int i = 0; i < 4; ++i) d.ui.dashboard_event(kNavNext);
    now += 6000; engine.set(10); d.dashboard();   // feeds the 20 L resend at this ms
    d.feed.set(5, 25);
    d.ui.dashboard_event(kNavSelect);             // Start fill in the same ms
    assert(!d.ui.plan_held() && same(d.dashboard().footer, "Fuel level just changed. Press again."));
    now += 1000; engine.set(10);
    assert(same(d.dashboard().remaining, "6.60 gal  (42%)"));  // the 25 L is in now
    d.ui.dashboard_event(kNavSelect);
    assert(d.ui.plan_held());
  }
  {  // a 65 L reading (60 L tank) pending when Fill done is pressed
    FakeEngine engine; Dial d(&engine);
    d.feed.set(1, 20); engine.set(10); now += 1000;
    for (int i = 0; i < 4; ++i) d.ui.dashboard_event(kNavNext);
    d.ui.dashboard_event(kNavSelect); assert(d.ui.plan_held());
    now += 5000; engine.set(10); d.dashboard();   // feeds the 20 L resend at this ms
    d.feed.set(2, 65);
    d.ui.dashboard_event(kNavSelect);             // Fill done in the same ms
    assert(d.ui.plan_held() && same(d.dashboard().footer, "Fuel level just changed. Press again."));
    now += 1; methanol::Dashboard x = d.dashboard();
    assert(same(x.reason, "Check Tank size") && same(x.footer, "Plan paused: check Tank size"));
    d.ui.dashboard_event(kNavSelect);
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
    d.ui.dashboard_event(kNavSelect); d.ui.dashboard_event(kNavSelect);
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
    assert(same(d.value("Fill"), partial ? "Partial fill" : "Minimum to reach target"));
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
    assert(same(x.ethanol, "E10") && same(x.reason, "Enter ethanol") && same(x.flex, "--"));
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
  d.ui.dashboard_event(kNavNext); d.ui.dashboard_event(kNavSelect);   // E40 pressed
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
    Dial d(&engine); MemoryStore store; d.ui.use_store(&store);
    d.feed.set(1, 20); engine.set(10); now += 1000;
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
    Dial d(&engine); d.ui.use_store(&store);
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
    d.ui.dashboard_event(kNavSelect);
    assert(d.ui.plan_held());
    now += 1000; d.feed.set(2, 65); engine.set(10);  // more than the 60 L Tank size
    d.ui.dashboard_event(kNavSelect);
    assert(d.ui.plan_held() && same(d.ui.notice(), "Fuel in tank is more than Tank size. Check Tank page."));
    assert(same(d.dashboard().footer, "Plan paused: check Tank size"));
    now += 1000; d.feed.set(3, 59); engine.set(10);
    d.ui.dashboard_event(kNavSelect);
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
    {Status::NotAllowed, "Engine data refused", "Update NBT Manager", "Engine data needs NBT Manager 0.45 or later"},
    {Status::NoMhd, "No MHD ethanol", "Set Manual on Tank page", "No MHD ethanol: use Manual (Tank page)"},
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
    Dial d; d.feed.set(1, 30); d.ui.use_store(&store);
    d.open(FuelMenu::Plan); d.press("Target blend"); d.turn(5); d.key(kNavSelect);
    assert(store.saves == 1);
  }
  const std::vector<unsigned char> kept = store.bytes;
  store.unreadable = true;
  {
    Dial d; d.feed.set(1, 30); d.ui.use_store(&store);
    assert(!d.ui.restored());
    d.open(FuelMenu::Plan); d.press("Target blend"); d.turn(-5); d.key(kNavSelect);
    assert(store.saves == 1 && store.bytes == kept);
    assert(same(d.ui.notice(), "Changed for now. Saved settings could not be read."));
    d.open(FuelMenu::Display);
    assert(d.has("Blue"));
  }
  store.unreadable = false;
  {
    Dial d; d.feed.set(1, 30); d.ui.use_store(&store);
    d.open(FuelMenu::Plan);
    assert(d.ui.restored() && same(d.value("Target blend"), "E45"));
    store.next = MemoryStore::Saved::Failed;
    d.press("Target blend"); d.turn(1); d.key(kNavSelect);
    assert(same(d.ui.notice(), "Changed, but not saved on the head unit."));
    store.next = MemoryStore::Saved::Uncertain;
    d.press("Target blend"); d.turn(1); d.key(kNavSelect);
    assert(same(d.ui.notice(), "Changed. The head unit did not confirm the save."));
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
    {methanol::engine::Status::NoMhd, FuelMenu::Ethanol::NoMhd, "No MHD reading"},
    {methanol::engine::Status::NotAllowed, FuelMenu::Ethanol::NotAllowed, "Needs newer NBT Manager"},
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
    d.ui.use_store(&store);
    d.open(FuelMenu::Tank);
    d.press("Ethanol source");
    d.press("Ethanol in tank"); d.turn(5); d.key(kNavSelect);
    assert(same(d.value("Ethanol in tank"), "E15") && !memcmp(store.bytes.data(), "MEW6", 4));
  }
  {
    // MEW3: Manual was picked, and is kept.
    FakeEngine engine; Dial d(&engine); d.feed.set(1, 30);
    d.ui.use_store(&store);
    d.open(FuelMenu::Tank);
    assert(same(d.value("Ethanol source"), "Manual") && same(d.value("Ethanol in tank"), "E15"));
    // Auto, then a new launch: Auto, with E15 kept for Manual.
    d.press("Ethanol source");
    assert(same(d.value("Ethanol source"), "Auto (from engine)"));
  }
  {
    FakeEngine engine; Dial d(&engine); d.feed.set(1, 30);
    d.ui.use_store(&store);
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
    d.ui.use_store(&old);
    assert(d.ui.restored());
    d.open(FuelMenu::Tank);
    assert(same(d.value("Ethanol source"), "Auto (from engine)"));
    d.press("Ethanol source");
    assert(same(d.value("Ethanol in tank"), "E25"));
    // Without an engine feed (module and desktop builds) the record means Manual.
    Dial m; m.ui.use_store(&old);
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
    d.open(FuelMenu::Plan);
    d.press("Done fueling: update tank");
    d.feed.set(2, 60); now += 1000; engine.set(10); d.draw();  // the car confirms the fill
    d.open(FuelMenu::Tank);
    d.press("Ethanol source");
    assert(same(d.value("Ethanol in tank"), "E15"));
  }
}


// Drive with the engine reading `e` for `ms`, refreshing once a second.
static void drive(Dial& d, FakeEngine& engine, unsigned e, uint64_t ms) {
  for (uint64_t t = 0; t < ms; t += 1000) { now += 1000; engine.set(e); d.dashboard(); }
}

// The driver's own target buttons and the tune's max blend.
void buttons_and_max_blend() {
  MemoryStore store;
  FakeEngine engine; Dial d(&engine); d.ui.use_store(&store);
  d.feed.set(1, 20); engine.set(10); now += 1000;
  d.open(FuelMenu::Display);
  d.press("Target button 1"); d.turn(5); d.key(kNavSelect);         // E30 -> E35
  assert(same(d.value("Target button 1"), "E35") && same(d.dashboard().buttons[0], "E35"));
  d.ui.dashboard_event(kNavSelect);                                // the first button
  assert(same(d.dashboard().target, "E35"));
  // Max blend E45: E50 and E60 are refused, and the target can't go above it.
  d.open(FuelMenu::Tank);
  assert(same(d.value("Max blend (tune)"), "No limit"));
  d.press("Max blend (tune)"); d.turn(-55); d.key(kNavSelect);
  assert(same(d.value("Max blend (tune)"), "E45"));
  for (int i = 0; i < 2; ++i) d.ui.dashboard_event(kNavNext);      // E50
  d.ui.dashboard_event(kNavSelect);
  assert(same(d.dashboard().target, "E35") && same(d.dashboard().footer, "E50 is above Max blend E45 (Tank page)"));
  d.open(FuelMenu::Plan);
  d.press("Target blend"); d.turn(30); d.key(kNavSelect);
  assert(same(d.value("Target blend"), "E45"));
  d.open(FuelMenu::Tank);
  d.press("Max blend (tune)"); d.turn(-5); d.key(kNavSelect);       // E40: the target follows it down
  d.open(FuelMenu::Plan);
  assert(same(d.value("Target blend"), "E40"));
  // Kept across a restart.
  FakeEngine e2; Dial r(&e2); r.ui.use_store(&store);
  now += 1000; r.feed.set(1, 20); e2.set(10);
  assert(same(r.dashboard().buttons[0], "E35") && r.ui.extras().max_blend == 40 && same(r.dashboard().target, "E40"));
  r.capture_dashboard("dashboard-own-buttons");
  r.open(FuelMenu::Tank); r.capture("tank-max-blend");
  r.open(FuelMenu::Display); for (int i = 0; i < 6; ++i) r.key(kNavNext); r.capture("display-buttons");
}

// Three pump stations: each keeps its own blends.
void pump_stations() {
  MemoryStore store;
  Dial d; d.ui.use_store(&store);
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
  Dial r; r.ui.use_store(&store);
  r.open(FuelMenu::Pumps);
  assert(same(r.value("Pump station"), "Station 2 of 3") && same(r.value("Flex fuel pump"), "E80"));
  r.press("Pump station"); r.press("Pump station");
  assert(same(r.value("Flex fuel pump"), "E85"));
}

// A real fill: progress while fueling, then History and the blend check.
void history_and_blend_check() {
  MemoryStore store;
  FakeEngine engine; Dial d(&engine); d.ui.use_store(&store);
  d.feed.set(1, 20); engine.set(10); now += 1000;
  for (int i = 0; i < 4; ++i) d.ui.dashboard_event(kNavNext);
  d.ui.dashboard_event(kNavSelect); assert(d.ui.plan_held());        // E40, full tank: 40 L to add
  now += 2000; d.feed.set(2, 30); engine.set(10);
  assert(same(d.dashboard().info, "Added 2.6 of 10.6 gal  |  Full tank"));
  d.capture_dashboard("dashboard-fill-progress");
  now += 2000; d.feed.set(3, 60); engine.set(10); d.dashboard();
  now += 2000; engine.set(10);
  d.ui.dashboard_event(kNavSelect); assert(!d.ui.plan_held());       // Fill done
  settle(d, &engine);                                                 // 60 L has held 20 s
  d.open(FuelMenu::History);
  assert(same(d.value("E40 plan:  7.3 flex + 3.3 gas gal"), "Checking"));
  // The drive: the engine reads the new fuel, then holds steady for 2 minutes.
  // Restart halfway: the check carries on.
  drive(d, engine, 30, 5000);
  FakeEngine e2; Dial r(&e2); r.ui.use_store(&store);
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
  assert(r.has("Use estimate E69 for flex fuel"));
  r.capture("pump-suggest");
  r.press("Use estimate E69 for flex fuel");
  assert(same(r.value("Flex fuel pump"), "E69") && !r.has("Use estimate E69 for flex fuel") && r.ui.extras().suggest_flex < 0);
  // A press on the dashboard clears the check message; History keeps it.
  r.ui.dashboard_event(kNavNext);
  assert(!same(r.dashboard().footer, "Engine E37, planned E40: see Pump fuel"));
}

// No fuel went in (Start and Done by mistake, then a drive): nothing is recorded.
void no_fuel_no_history() {
  FakeEngine engine; Dial d(&engine); fill_at_20(d, engine, 20);
  now += 60000; d.feed.set(3, 19); engine.set(10); d.dashboard();
  settle(d, &engine);  // the lower level counts once it has held 20 s
  d.open(FuelMenu::History);
  assert(d.has("No fills yet. Each Fill done is listed here.") || !d.has("Checking"));
  assert(d.ui.extras().check == 0 && d.ui.model().prefs().history_count == 0);
}

// Settings from beta.13 (MEW4) load: default buttons and max blend, and
// station 1 is the pumps in use.
void mew4_settings_load() {
  MemoryStore old;
  { Dial d; d.ui.use_store(&old); d.open(FuelMenu::Pumps); d.press("Flex fuel pump"); d.turn(10); d.key(kNavSelect); }
  methanol::Workspace w; assert(w.decode(old.bytes.data(), unsigned(old.bytes.size())));
  std::vector<unsigned char> m4(methanol::Workspace::Mew4Bytes);
  memcpy(m4.data(), old.bytes.data(), m4.size() - 4);
  memcpy(m4.data(), "MEW4", 4);
  uint32_t h = 2166136261u;
  for (size_t i = 0; i < m4.size() - 4; ++i) { h ^= m4[i]; h *= 16777619u; }
  for (unsigned i = 0; i < 4; ++i) m4[m4.size() - 4 + i] = (unsigned char)(h >> (i * 8));
  MemoryStore store; store.bytes = m4;
  Dial r; r.ui.use_store(&store);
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
  d.ui.dashboard_event(kNavSelect);                                   // No fuel added
  x = d.dashboard();
  assert(!x.reason && !same(x.flex, "7.32 gal") && !same(x.flex, "--"));
  const std::string flex = x.flex;
  d.ui.dashboard_event(kNavSelect);                                   // Start fill holds the E95 recipe
  x = d.dashboard();
  assert(d.ui.plan_held() && flex == x.flex);
  // Back to the same pumps changes nothing.
  d.ui.dashboard_event(kNavSelect);
}

// Start and Done by mistake while an earlier fill is being checked: no fuel
// went in, so that check carries on and finishes.
void check_survives_mistaken_done() {
  FakeEngine engine; Dial d(&engine);
  d.feed.set(1, 20); engine.set(10); now += 1000;
  for (int i = 0; i < 4; ++i) d.ui.dashboard_event(kNavNext);
  d.ui.dashboard_event(kNavSelect);
  now += 2000; d.feed.set(2, 60); engine.set(10); d.dashboard();
  now += 2000; engine.set(10); d.ui.dashboard_event(kNavSelect);       // a real fill to E40
  settle(d, &engine);                                                  // 60 L has held 20 s
  for (int i = 0; i < 10; ++i) { now += 1000; engine.set(30); d.dashboard(); }
  now += 1000; d.feed.set(3, 35); engine.set(36); d.dashboard();       // driven: fuel used
  assert(d.ui.extras().check == 2);
  d.ui.dashboard_event(kNavSelect); assert(d.ui.plan_held());          // Start fill by mistake
  now += 1500; engine.set(36); d.dashboard();
  d.ui.dashboard_event(kNavSelect); assert(!d.ui.plan_held());         // Fill done by mistake
  now += 30000; d.feed.set(4, 32); engine.set(37); d.dashboard();      // driving on: no fuel went in
  assert(d.ui.extras().check == 1 && d.ui.extras().prev_valid);        // set aside until the level settles
  settle(d, &engine);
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
  d.ui.dashboard_event(kNavSelect); assert(d.ui.plan_held());
  now += 2000; d.feed.set(2, 60); engine.set(10); d.dashboard();
  now += 2000; engine.set(10);
  d.ui.dashboard_event(kNavSelect); assert(!d.ui.plan_held());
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
    d.ui.dashboard_event(kNavSelect);
    assert(!d.ui.plan_held());
  }
  {  // Minimum fill: lowered into E37..E40, not to the E43 edge of the band
    FakeEngine engine; Dial d(&engine);
    d.feed.set(1, 20); engine.set(50); now += 1000;
    set_tolerance(d, 3);
    set_max_blend(d, -60);
    d.open(FuelMenu::Plan); d.press("Fill"); d.press("Fill");       // Minimum
    assert(same(d.value("Fill"), "Minimum to reach target"));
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
  FakeEngine engine; Dial d(&engine); d.ui.use_store(&store);
  real_fill(d, engine);
  drive(d, engine, 37, 125000);
  assert(d.ui.extras().check == 0 && d.ui.extras().suggest_flex == 69);
  d.open(FuelMenu::Pumps);
  d.press("Pump station");                                            // station 2
  assert(same(d.value("Pump station"), "Station 2 of 3") && same(d.value("Flex fuel pump"), "E75"));
  assert(d.has("Station 1 flex: estimate E69"));
  d.press("Station 1 flex: estimate E69");
  assert(same(d.value("Flex fuel pump"), "E75"));                     // station 2 unchanged
  assert(same(d.ui.notice(), "Station 1 flex fuel set to E69."));
  d.press("Pump station"); d.press("Pump station");                   // 3, then 1
  assert(same(d.value("Pump station"), "Station 1 of 3") && same(d.value("Flex fuel pump"), "E69"));
  // Pumps edited since the fill: the suggestion no longer applies.
  FakeEngine e2; Dial o(&e2);
  real_fill(o, e2);
  drive(o, e2, 37, 125000);
  o.open(FuelMenu::Pumps);
  assert(o.has("Use estimate E69 for flex fuel"));
  o.press("Flex fuel pump"); o.turn(5); o.key(kNavSelect);           // E80 by hand
  assert(!o.has("Use estimate E69 for flex fuel") && same(o.value("Flex fuel pump"), "E80"));
}

// 4. An estimate no flex pump can explain offers nothing, and only a
// continuous run of fresh engine answers counts as steady.
void blend_check_estimates_are_sound() {
  {
    FakeEngine engine; Dial d(&engine);
    real_fill(d, engine);
    drive(d, engine, 5, 125000);                                      // E5: below both pumps' mix
    assert(d.ui.extras().check == 0 && d.ui.extras().suggest_flex < 0);
    d.open(FuelMenu::Pumps);
    assert(!d.has("Use estimate E11 for flex fuel") && !d.has("Use E11 for flex fuel"));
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
  FakeEngine engine; Dial d(&engine); d.ui.use_store(&store);
  real_fill(d, engine);
  for (int i = 0; i < 10; ++i) { now += 1000; engine.set(30); d.dashboard(); }
  now += 1000; d.feed.set(3, 35); engine.set(36); d.dashboard();
  d.ui.dashboard_event(kNavSelect); assert(d.ui.plan_held());          // Start fill by mistake
  now += 1500; engine.set(36); d.dashboard();
  d.ui.dashboard_event(kNavSelect); assert(!d.ui.plan_held());         // Fill done by mistake
  assert(d.ui.extras().check == 1 && d.ui.extras().prev_valid);
  FakeEngine e2; Dial r(&e2); r.ui.use_store(&store);                  // iDrive restarts
  now += 30000; r.feed.set(1, 32); e2.set(37); r.dashboard();          // driving on: no fuel went in
  assert(r.ui.extras().prev_valid);
  settle(r, &e2);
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
  d.ui.dashboard_event(kNavSelect);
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

// MEW6 keeps a check set aside, the station a suggestion belongs to and the
// measured amounts; MEW5 still loads, without a suggestion it can't place.
void mew6_round_trip_and_mew5_load() {
  MemoryStore store;
  {
    FakeEngine engine; Dial d(&engine); d.ui.use_store(&store);
    real_fill(d, engine);
    drive(d, engine, 37, 125000);                                       // suggestion E69 for station 1
    d.open(FuelMenu::Pumps); d.press("Pump station");                   // now at station 2
    now += 1000; d.feed.set(9, 30); engine.set(37); d.dashboard();
    while (d.ui.preset_focus() != 4) d.ui.dashboard_event(kNavNext);
    d.ui.dashboard_event(kNavSelect); assert(d.ui.plan_held());
    now += 1500; engine.set(37); d.dashboard();
    d.ui.dashboard_event(kNavSelect); assert(!d.ui.plan_held());        // a Fill done, unresolved
  }
  assert(store.bytes.size() == methanol::Workspace::PreferenceBytes && !memcmp(store.bytes.data(), "MEW6", 4));
  methanol::Workspace w; assert(w.decode(store.bytes.data(), unsigned(store.bytes.size())));
  const methanol::Workspace::Extras& x = w.extras();
  assert(x.check == 1 && x.check_station == 1 && x.station == 1);
  assert(x.observed[0] > 39.9 && x.observed[0] < 40.1 && x.observed[1] < 0);
  // Encoding what was decoded gives the same bytes.
  std::vector<unsigned char> again(methanol::Workspace::PreferenceBytes);
  assert(w.encode(again.data(), unsigned(again.size())) && again == store.bytes);
  // A set-aside check comes back after a restart.
  {
    MemoryStore s2;
    FakeEngine engine; Dial d(&engine); d.ui.use_store(&s2);
    real_fill(d, engine);
    now += 1000; d.feed.set(3, 35); engine.set(36); d.dashboard();      // driven: fuel used
    d.ui.dashboard_event(kNavSelect); assert(d.ui.plan_held());         // Start fill by mistake
    now += 1500; engine.set(36); d.dashboard();
    d.ui.dashboard_event(kNavSelect); assert(!d.ui.plan_held());        // Fill done by mistake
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
  assert(o.extras().suggest_flex < 0 && o.extras().check_station == o.extras().station && !o.extras().prev_valid);
  assert(o.prefs().history_count == 1);
}
int main(int argc, char** argv) {
  if (argc > 1) out_dir = argv[1];
  defaults_and_pages();
  car_fuel_level_stays_current();
  plan_with_car_level();
  manual_level_and_units();
  pumps_and_colors();
  live_redraw_key();
  settings_are_kept();
  engine_answers();
  engine_answer_after_clock();
  hold_plan_while_fueling();
  dashboard_fueling_button();
  dashboard_save_warning();
  dashboard_no_plan_reason();
  saved_only_when_written();
  save_line_clears_on_revert();
  hold_focuses_done_fueling();
  conflict_pauses_held_plan();
  wait_for_level_after_fill();
  after_fill_level_cases();
  accidental_start_and_done();
  restart_keeps_fueling_state();
  buttons_and_max_blend();
  pump_stations();
  history_and_blend_check();
  no_fuel_no_history();
  mew4_settings_load();
  station_switch_replans();
  check_survives_mistaken_done();
  max_blend_is_a_hard_cap();
  suggestion_stays_with_its_station();
  blend_check_estimates_are_sound();
  history_waits_for_settled_level();
  set_aside_check_survives_restart();
  refused_edit_changes_nothing();
  finished_check_is_shown();
  mew6_round_trip_and_mew5_load();
  presses_wait_for_a_pending_level();
  quick_second_press_waits();
  post_fill_needs_new_inputs();
  manual_level_never_takes_a_guess();
  vanished_car_level_is_dropped();
  live_redraw_only_where_shown();
  target_button_not_lit();
  fill_done_checks_the_tank();
  focus_stays_on_its_action();
  redraw_after_late_reading();
  engine_help_matches_the_answer();
  unreadable_settings_are_kept();
  volumes_keep_their_value();
  closest_and_footer();
  engine_ethanol();
  engine_ethanol_settings();
  puts("Engine ethanol: answers, Auto and Manual, live updates, expiry and kept choice passed");
  puts("Fuel settings: pages, car fuel level, planning, manual level, units, colors and kept settings passed");
  return 0;
}
