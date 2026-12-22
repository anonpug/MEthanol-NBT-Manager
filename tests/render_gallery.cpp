// SPDX-License-Identifier: MPL-2.0
// Optional development check; never compiled into the vehicle module.
// The runner compiles this twice so the locked canvas cannot see synthetic inputs.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include <string>
#include <vector>
#include "dashboard.hpp"
#ifndef ME_QA_LOCKED_CANVAS
#include "settings_ui.hpp"
#endif

namespace {
using namespace nbt::ui;

void require(bool ok, const std::string& why) {
  if (!ok) throw std::runtime_error(why);
}

struct Canvas {
  Page page;
  PageRenderer renderer;
  std::vector<unsigned char> pixels;
  Frame frame;
  std::string dir;

  explicit Canvas(const char* output)
      : pixels(1280 * 480 * 4), frame{pixels.data(), 1280, 480, 1280 * 4}, dir(output) {}

  void paint(const char* name) {
    renderer.invalidate();
    renderer.animate(page, 0);
    std::fill(pixels.begin(), pixels.end(), 0);
    require(renderer.render(page, frame), "SDK renderer failed: " + std::string(name));
  }

  void capture(const char* name) {
    paint(name);
    std::string path = dir + "/" + name + ".ppm";
    FILE* out = std::fopen(path.c_str(), "wb");
    require(out != NULL, "Cannot create " + path);
    std::fprintf(out, "P6\n1280 480\n255\n");
    unsigned char rgb[1280 * 3];
    bool written = true;
    for (size_t y = 0; written && y < frame.height; ++y) {
      for (size_t x = 0; x < frame.width; ++x) {
        const unsigned char* p = frame.pixels + y * frame.stride + x * 4;
        rgb[x * 3] = p[2]; rgb[x * 3 + 1] = p[1]; rgb[x * 3 + 2] = p[0];
      }
      written = std::fwrite(rgb, 1, sizeof rgb, out) == sizeof rgb;
    }
    require(std::fclose(out) == 0 && written, "Incomplete image: " + path);
    std::printf("%-24s %08x\n", name, frame.digest());
  }

  void dashboard(methanol::Dashboard& data, const char* name) {
    Custom custom = {methanol::draw_dashboard, NULL, &data, 1};
    page = Page();
    page.custom = &custom;
    page.backdrop = kBackdropDim;
    if (name) capture(name);
    else paint("dashboard accent check");
    // Same BGRA framebuffer as the vehicle's locked callback. Color is a
    // cosmetic hint; safety/status colors must not track this selection.
    const unsigned char* pixel = frame.pixels + 51 * frame.stride + 80 * 4;
    const uint32_t anchor = (uint32_t(pixel[2]) << 16) |
                            (uint32_t(pixel[1]) << 8) | pixel[0];
    require(anchor == data.accent, "Dashboard accent is not visible");
    // Regression guard against recreating an LVGL object for each gauge
    // tick or logo piece. Allow a few extra nodes for future captions.
    if (data.locked)
      require(lv_obj_get_child_count(renderer.surface().screen()) <= 55,
              "Locked dashboard rebuilt too many LVGL objects");
    page = Page();
  }
};

#ifndef ME_QA_LOCKED_CANVAS
using methanol::Preview;
struct Journey : Canvas {
  Preview preview;
  explicit Journey(const char* output) : Canvas(output) {}
  Journey(const char* output, const methanol::Workspace& workspace)
      : Canvas(output), preview(workspace, 1000) {}
  void model() { page = Page(); preview.render(page); }
  void screen(Preview::Screen id) { preview.open(id); model(); }
  void event(NavKey key) {
    const NavEvent e = {key, 0, 0};
    if (!preview.edit(e) && !preview.navigate(key)) {
      const Action a = handle(page, e, renderer);
      preview.focus(page.focus);
      if (a.kind == Action::kChoose) preview.select(a.index);
    }
    model();
  }
  size_t find(const std::string& label) const {
    for (size_t i = 0; i < page.item_count(); ++i) {
      Item item = {}; page.items->get(i, item);
      if (item.text && item.text == label) return i;
    }
    throw std::runtime_error("Missing action: " + label);
  }
  std::string value(const char* label) const {
    Item item = {}; page.items->get(find(label), item);
    return item.value ? item.value : "";
  }
  void focus(const char* label) {
    const size_t target = find(label);
    for (size_t i = 0; i <= page.item_count() && page.focus != target; ++i) event(kNavNext);
    require(page.focus == target, "Rotary focus failed: " + std::string(label));
  }
  void choose(const char* label) { focus(label); event(kNavSelect); }
  void photo(Preview::Screen id, const char* name) { screen(id); capture(name); }
  void dashboard(const char* name) {
    methanol::Dashboard d = {"--","--","--","--","--","--","--",0,-1,true};
    preview.update_dashboard(d);
    Canvas::dashboard(d, name);
  }
  void result() const {
    require(value("Predicted blend") == "E30" && value("Saved measured blend") == "E33",
            "History or Verify does not show the E30 prediction and the selected E33 reading");
    const std::string delta = value("Measured minus predicted");
    require(!delta.empty() && delta[0] == '+' && std::strtod(delta.c_str(), NULL) == 3.0,
            "Expected a positive three-point delta, got " + delta);
  }
};

void run(const char* output) {
  Journey q(output);
  q.dashboard("00-dashboard");
  q.photo(Preview::Menu, "01-fuel-settings");
  q.photo(Preview::Plan, "02-plan");
  q.photo(Preview::Sources, "03-sources-confirmation");

  q.screen(Preview::Profiles); q.choose("Save fuel profile 1");
  q.photo(Preview::Profiles, "04-fuel-profiles");
  q.photo(Preview::Vehicle, "05-vehicle-units");
  q.screen(Preview::Targets); q.choose("Save target 1");
  q.photo(Preview::Targets, "06-saved-targets");

  q.screen(Preview::Plan); q.choose("Lock pre-refueling plan");
  q.dashboard("12-plan-locked");
  q.screen(Preview::Verify); q.choose("Start post-fill verification");
  q.photo(Preview::Verify, "07-verify-fill");
  require(q.value("Measured ethanol") == "--", "Verify reused the pre-fill reading");
  q.choose("Measured ethanol");
  bool changed = false;
  for (unsigned i = 0; i <= 101; ++i) {
    const std::string value = q.value("Measured ethanol");
    const char* number = value.c_str() + (!value.empty() && value[0] == 'E' ? 1 : 0);
    char* end = NULL;
    const double read = std::strtod(number, &end);
    require(end != number, "Editable value is not numeric: " + value);
    if (read == 33) { changed = true; break; }
    q.event(read < 33 ? kNavNext : kNavPrev);
  }
  require(changed, "Rotary edits failed to reach E33");
  q.event(kNavSelect); q.choose("Confirm measured ethanol"); q.choose("Save verified reading");
  q.photo(Preview::Verify, "13-verify-complete"); q.result();
  q.photo(Preview::History, "08-refueling-history"); q.result();

  q.screen(Preview::Sources); q.choose("Ethanol source");
  q.screen(Preview::Live);
  for (unsigned i = 0; i < 4; ++i) {
    q.choose("New simulated sample");
    require(q.page.focus == q.find("New simulated sample"), "Inserting a sample moved rotary focus");
  }
  require(q.value("Current reading") == "E20" && q.value("Sensor stabilization") == "Stable" &&
          q.value("Sample 4") == "E20", "Live view lacks four distinct stable synthetic readings");
  q.focus("Current reading"); q.capture("09-live-data");

  q.photo(Preview::Appearance, "10-appearance");
  require(q.value("BMW Orange") == "Selected", "Missing BMW Orange default");
  q.choose("Electric Blue");
  q.photo(Preview::Appearance, "14-appearance-blue");
  require(q.value("Electric Blue") == "Selected", "Accent selection did not persist across a page switch");
  q.dashboard("15-dashboard-blue");
  const char* const colors[] = {"BMW Orange", "Electric Blue", "Neon Green", "Ultraviolet", "Race Red", "Racing Yellow"};
  for (size_t i = 0; i < sizeof colors / sizeof colors[0]; ++i) {
    q.screen(Preview::Appearance); q.choose(colors[i]);
    q.screen(Preview::Plan); q.screen(Preview::Appearance);
    for (size_t j = 0; j < sizeof colors / sizeof colors[0]; ++j)
      require((q.value(colors[j]) == "Selected") == (i == j), "Incorrect saved accent selection");
    q.dashboard(NULL);
  }

  // These are the capacity frames published in the README. The factory
  // preset is only a review; the sensor case starts with no set capacity.
  Journey factory(output);
  factory.screen(Preview::Vehicle); factory.choose("Factory: 2017 US 340i xDrive sedan");
  require(factory.page.focus == factory.find("Keep current capacity"), "Unsafe factory default");
  factory.capture("17-factory-preset-review");
  methanol::Workspace empty;
  me_context(&empty.state, 1, 1, 0, 1000);
  Journey estimate(output, empty);
  estimate.screen(Preview::Vehicle);
  for (unsigned i = 0; i < 3; ++i) estimate.choose("Add simulated fuel sample");
  estimate.screen(Preview::Vehicle); estimate.focus("Review sensor estimate");
  require(estimate.value("Tank capacity") == "Not set" &&
          estimate.value("Review sensor estimate") == "~15.9 gal", "Estimate silently applied or missing");
  estimate.capture("18-sensor-estimate-ready");
}
#else
void run(const char* output) {
  Canvas target(output);
  methanol::Dashboard d = {"--","--","--","--","--","--","--",0,-1,true};
  target.dashboard(d, "11-dashboard-inactive");
}
#endif
}  // namespace

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  try { run(argv[1]); }
  catch (const std::exception& ex) {
    std::fprintf(stderr, "Gallery: %s\n", ex.what()); return 1;
  }
  return 0;
}
