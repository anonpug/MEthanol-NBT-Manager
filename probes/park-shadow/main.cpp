// SPDX-License-Identifier: MPL-2.0
#include <errno.h>
#include <time.h>
#include "shadow.hpp"
#include "nbt/app/car_data.hpp"
#include "nbt/app/clock.hpp"
#include "nbt/app/lifecycle.hpp"
#include "nbt/ui/window.hpp"

namespace {
const char* observation(parkshadow::State s) {
  using namespace parkshadow;
  switch (s) {
    case CandidatePark: return "Published gear token reports Park (candidate only).";
    case CandidateEnded: return "Reported Park candidate ended: published token reports other.";
    case CandidateOther: return "Published gear token reports other.";
    case Unrecognized: return "Published gear token: unknown.";
    case Unavailable: return "Gear stream unavailable.";
    case Interrupted: return "Gear stream interrupted. No current candidate.";
    default: return "Waiting for a gear publication or sequence change.";
  }
}
void fill(nbt::ui::Page& p,const parkshadow::Shadow& v) {
  using namespace parkshadow;
  p=nbt::ui::Page();
  p.title="MEthanol | Park shadow";
  p.status="Editing disabled";
  p.hint="Short BACK exits";
  p.add_line("Editing disabled. Gear display only, not proof of Park.");
  switch (v.phase()) {
    case Idle:
      p.add_line("Use only while parked with the parking brake set.");
      p.add_line("Press the knob once for a 10-second observation.");
      p.add_line("Do not drive or change gear for this check.");
      return;
    case Aborted:
      p.add_line("Check interrupted or gear access unavailable. No result.");
      return;
    case Observing:
      p.add_line("Observing. Stay parked.");
      break;
    case Finished:
      p.add_line("Finished. This snapshot can be stale.");
      break;
  }
  p.add_line(observation(v.report()));
  p.add_line(v.advanced() ? "Sequence advanced. This does not prove a new physical sample."
                          : "No sequence advance seen. This may be cached.");
}
bool paint(nbt::ui::Window& window,nbt::ui::Page& p,uint64_t now) {
  window.renderer().invalidate();
  if (window.has_window()) return window.show(p,now);
  nbt::ui::Area a = {};
  return window.renderer().render(p,window.frame(),&a) && !a.empty();
}
bool rest(bool check) {
  const timespec delay = {0, check ? 250000000L : 25000000L};
  return nanosleep(&delay,NULL)==0 || errno==EINTR;
}
} // namespace

int main(int argc,char** argv) {
  using namespace parkshadow;
  nbt::app::Lifecycle life;
  const int started=life.init(argc,argv);
  if (started) return started;
  const bool check=life.is_check_mode();
  if (!check && (!life.is_user_mode() || !life.can_show() || life.surface_id() <= 0)) return 1;
  nbt::ui::Window window;
  const nbt::ui::WindowConfig cfg={"Park shadow",0,0,false,NULL,0};
  if (!window.open(life,cfg)) return 1;
  Shadow shadow;
  nbt::ui::Page page;
  fill(page,shadow);
  if (life.stopping()) return 0;
  if (!paint(window,page,nbt::app::monotonic_ms())) return 1;
  if (life.stopping()) return 0;
  if (!life.send_ready()) return 1;
  if (check) window.close();
  nbt::app::CarData cds;
  while (!life.stopping()) {
    const uint64_t now=nbt::app::monotonic_ms();
    bool changed=false;
    life.tick(now,NULL,&changed);
    if (life.stopping()) break;
    const bool show=life.consume_show_requested();
    if (check) { if (!rest(true)) return 1; continue; }
    const Phase before=shadow.phase();
    const State observation_before=shadow.report();
    const bool advanced=shadow.advanced();
    if (show && (before==Observing || before==Finished)) shadow.cancel();
    window.poll(now);
    bool observe=false;
    for (nbt::ui::NavEvent e;window.next(now,&e);) {
      if (e.key==nbt::ui::kNavBack || e.key==nbt::ui::kNavQuit) {
        life.request_stop();
        return 0;
      }
      if (e.key==nbt::ui::kNavSelect) observe=true;
    }
    if (life.stopping()) break;
    if (observe && shadow.phase()==Idle && !show) {
      if (cds.init()) shadow.begin(now);
      else shadow.cancel();
    }
    shadow.step(now,cds);
    if (show || before!=shadow.phase() || observation_before!=shadow.report() || advanced!=shadow.advanced()) {
      fill(page,shadow);
      if (!paint(window,page,now)) return 1;
    }
    if (!rest(false)) return 1;
  }
  return 0;
}
