// SPDX-License-Identifier: MPL-2.0
#include <errno.h>
#include <time.h>
#include "probe.hpp"
#include "nbt/app/car_data.hpp"
#include "nbt/app/clock.hpp"
#include "nbt/app/lifecycle.hpp"
#include "nbt/ui/window.hpp"
namespace {
const char* seq(meprobe::Sequence s) {
  using namespace meprobe;
  switch (s) {
    case Baseline: return "one sequence only";
    case Advanced: return "sequence advanced";
    case Interrupted: return "sequence interrupted";
    default: return "no sequence";
  }
}
void fill(nbt::ui::Page& p, const meprobe::Probe& m) {
  using namespace meprobe;
  p = nbt::ui::Page();
  p.title = "MEthanol | Parked check"; p.status = "Read only"; p.hint = "BACK to exit";
  if (m.phase == Idle) {
    p.add_line("Use only while parked, with the parking brake set.");
    p.add_line("Press the knob once to observe for 10 seconds.");
    p.add_line("No fuel controls, logs or saved readings.");
  } else if (m.phase == Collecting) {
    p.add_line("Observing the two Manager data streams for 10 seconds.");
    p.add_line("Stay parked. No gear changes or driving tests.");
    p.add_line("BACK cancels.");
  } else if (m.phase == Snapshot) {
    p.add_line("Snapshot only. Not proof of Park or current speed.");
    p.add_line(m.rows[0].value == UnmappedGear ? "Gear: numeric token (unmapped)"
               : m.rows[0].value == BadShape ? "Gear: unrecognized value" : "Gear: unavailable");
    p.add_line(seq(m.rows[0].seq));
    p.add_line(m.rows[1].value == ZeroToken ? "Speed token: zero"
               : m.rows[1].value == NonzeroToken ? "Speed token: nonzero"
               : m.rows[1].value == BadShape ? "Speed: unrecognized value" : "Speed: unavailable");
    p.add_line(seq(m.rows[1].seq));
  } else {
    p.add_line("Check interrupted or data access unavailable. No result.");
  }
}
bool paint(nbt::ui::Window& w, nbt::ui::Page& page, uint64_t now) {
  w.renderer().invalidate();
  if (w.has_window()) return w.show(page, now);
  nbt::ui::Area a = {};
  return w.renderer().render(page, w.frame(), &a) && !a.empty();
}
bool rest(bool check) {
  const timespec delay = {0, check ? 250000000L : 25000000L};
  return nanosleep(&delay, NULL) == 0 || errno == EINTR;
}
}
int main(int argc, char** argv) {
  nbt::app::Lifecycle life;
  int result = life.init(argc, argv);
  if (result) return result;
  const bool check = life.is_check_mode();
  if (!check && (!life.is_user_mode() || !life.can_show() || life.surface_id() <= 0)) return 1;
  nbt::ui::Window window;
  const nbt::ui::WindowConfig cfg = {"Parked check", 0, 0, false, NULL, 0};
  if (!window.open(life, cfg)) return 1;
  meprobe::Probe probe;
  nbt::ui::Page page; fill(page, probe);
  if (life.stopping()) return 0;
  if (!paint(window, page, nbt::app::monotonic_ms()) || !life.send_ready()) return 1;
  if (check) window.close();
  nbt::app::CarData cds; // constructor sets an empty path; does not open a stream
  while (!life.stopping()) {
    const uint64_t now = nbt::app::monotonic_ms();
    bool settings = false;
    life.tick(now, NULL, &settings);
    if (life.stopping()) break;
    const bool show = life.consume_show_requested();
    if (check) { if (!rest(true)) return 1; continue; }
    const meprobe::Phase before = probe.phase;
    if (show && probe.phase == meprobe::Collecting) probe.cancel();
    window.poll(now);
    // Short BACK leaves, including while sampling and on the result page.
    for (nbt::ui::NavEvent e; window.next(now, &e);) {
      if (e.key == nbt::ui::kNavBack || e.key == nbt::ui::kNavQuit) {
        life.request_stop(); return 0;
      }
      if (e.key == nbt::ui::kNavSelect && probe.phase == meprobe::Idle) {
        if (cds.init()) probe.begin(now); else probe.cancel();
      }
    }
    probe.step(now, cds);
    if (show || before != probe.phase) {
      fill(page, probe);
      if (!paint(window, page, now)) return 1;
    }
    if (!rest(false)) return 1;
  }
  return 0;
}
