// SPDX-License-Identifier: MPL-2.0
// MEthanol engine check: a native QNX program (built with the NBT toolchain,
// no QNX SDP) because only a native program has NBT Manager's diagnostics
// channel. It sends the read requests in probe.hpp to the engine computer and
// shows and logs the answers. Health checks never touch diagnostics.
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <time.h>
#include "probe.hpp"
#include "nbt/app/clock.hpp"
#include "nbt/app/diag.hpp"
#include "nbt/app/lifecycle.hpp"
#include "nbt/app/log.hpp"
#include "nbt/ui/window.hpp"

namespace {

using ethprobe::RequestCount;

// Shared between the drawing thread and the one that waits for answers.
struct Shared {
  pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
  nbt::app::Diag* diag = NULL;
  bool scan = false, quit = false, scanning = false, scanned = false, live = false;
  bool live_mhd = false, live_ethanol = false;
  unsigned generation = 0;
  ethprobe::Result results[RequestCount];
};

void log_answer(unsigned index, const ethprobe::Result& r) {
  const ethprobe::Request& q = ethprobe::kRequests[index];
  nbt::app::log_info("engine check: %s -> %s via %s, %u bytes", q.name, ethprobe::status_name(r.status),
                     ethprobe::via_name(r.via), unsigned(r.size));
  char text[160];
  for (size_t at = 0; at < r.size; at += 48) {
    ethprobe::hex(r.answer + at, r.size - at, 48, text, sizeof text);
    nbt::app::log_info("engine check:   +%03u %s", unsigned(at), text);
  }
}

ethprobe::Result ask(nbt::app::Diag& diag, unsigned index) {
  const ethprobe::Request& q = ethprobe::kRequests[index];
  ethprobe::Result r;
  size_t got = 0;
  r.status = diag.request(ethprobe::kEngine, q.uds, q.size, r.answer, sizeof r.answer, &got, 2000);
  r.size = got <= sizeof r.answer ? got : sizeof r.answer;
  r.via = diag.last_via();
  return r;
}

void* worker(void* arg) {
  Shared& s = *static_cast<Shared*>(arg);
  uint64_t polled = 0;
  for (;;) {
    pthread_mutex_lock(&s.mu);
    const bool quit = s.quit, scan = s.scan, live = s.live;
    const bool live_mhd = s.live_mhd, live_ethanol = s.live_ethanol;
    if (scan) { s.scan = false; s.scanning = true; ++s.generation; }
    pthread_mutex_unlock(&s.mu);
    if (quit) break;
    if (scan) {
      for (unsigned i = 0; i < RequestCount; ++i) {
        const ethprobe::Result r = ask(*s.diag, i);
        log_answer(i, r);
        pthread_mutex_lock(&s.mu);
        s.results[i] = r;
        ++s.generation;
        const bool stop = s.quit;
        pthread_mutex_unlock(&s.mu);
        if (stop) return NULL;
      }
      double pct = 0;
      unsigned mhd = 0;
      pthread_mutex_lock(&s.mu);
      s.scanning = false;
      s.scanned = true;
      s.live_mhd = ethprobe::mhd_ethanol(s.results[ethprobe::Mhd], &mhd);
      s.live_ethanol = ethprobe::ethanol_percent(s.results[ethprobe::Ethanol], &pct);
      s.live = s.live_mhd || s.live_ethanol;
      ++s.generation;
      pthread_mutex_unlock(&s.mu);
      polled = nbt::app::monotonic_ms();
    } else if (live && nbt::app::monotonic_ms() - polled >= 2000) {
      // Only the values that answered repeat, to compare with what MHD shows.
      polled = nbt::app::monotonic_ms();
      double pct = 0;
      unsigned mhd = 0;
      if (live_mhd) {
        const ethprobe::Result r = ask(*s.diag, ethprobe::Mhd);
        if (ethprobe::mhd_ethanol(r, &mhd))
          nbt::app::log_info("engine check: MHD ethanol E%u via %s", mhd, ethprobe::via_name(r.via));
        else log_answer(ethprobe::Mhd, r);
        pthread_mutex_lock(&s.mu);
        s.results[ethprobe::Mhd] = r;
        ++s.generation;
        pthread_mutex_unlock(&s.mu);
      }
      if (live_ethanol) {
        const ethprobe::Result r = ask(*s.diag, ethprobe::Ethanol);
        if (ethprobe::ethanol_percent(r, &pct)) nbt::app::log_info("engine check: ethanol (PID 52) %.1f%%", pct);
        else log_answer(ethprobe::Ethanol, r);
        pthread_mutex_lock(&s.mu);
        s.results[ethprobe::Ethanol] = r;
        ++s.generation;
        pthread_mutex_unlock(&s.mu);
      }
    }
    const timespec rest = {0, 100000000L};
    nanosleep(&rest, NULL);
  }
  return NULL;
}

struct View {
  nbt::ui::Page page;
  ethprobe::Screen screen;
};

void fill(View& v, Shared& s, bool channel) {
  nbt::ui::Page& p = v.page;
  p = nbt::ui::Page();
  p.title = "MEthanol | Engine check";
  p.status = "Read only";
  p.hint = "Press: read again  |  BACK: exit";
  pthread_mutex_lock(&s.mu);
  const bool scanning = s.scanning, scanned = s.scanned, live = s.live;
  ethprobe::Result results[RequestCount];
  for (unsigned i = 0; i < RequestCount; ++i) results[i] = s.results[i];
  pthread_mutex_unlock(&s.mu);
  if (!channel) {
    p.hint = "BACK: exit";
    p.add_line("NBT Manager did not grant the diagnostics channel.");
    p.add_line("Check the app's permissions in NBT Manager, then open it again.");
    return;
  }
  if (!scanned && !scanning) {
    p.hint = "Press: read  |  BACK: exit";
    p.add_line("Reads the engine computer when you press the knob.");
    p.add_line("Car stopped, ignition on or engine running.");
    p.add_line("Sends read requests only and changes nothing in the car.");
    p.add_line("Compare the MHD line with the ethanol % the MHD app shows.");
    return;
  }
  if (scanning) {
    p.busy = true;
    p.hint = "BACK: exit";
  }
  ethprobe::summarize(results, live && !scanning, &v.screen);
  for (unsigned i = 0; i < 6; ++i) p.add_line(v.screen.line[i]);
}

bool paint(nbt::ui::Window& w, nbt::ui::Page& page, uint64_t now) {
  w.renderer().invalidate();
  if (w.has_window()) return w.show(page, now);
  nbt::ui::Area a = {};
  return w.renderer().render(page, w.frame(), &a) && !a.empty();
}

}  // namespace

int main(int argc, char** argv) {
  nbt::app::Lifecycle life;
  int result = life.init(argc, argv);
  if (result) return result;
  const bool check = life.is_check_mode();
  if (!check && (!life.is_user_mode() || !life.can_show() || life.surface_id() <= 0)) return 1;
  nbt::ui::Window window;
  const nbt::ui::WindowConfig cfg = {"Engine check", 0, 0, false, NULL, 0};
  if (!window.open(life, cfg)) return 1;

  Shared shared;
  View view;
  nbt::app::Diag diag;
  // A health check only proves the program starts: no diagnostics at all.
  const bool channel = !check && diag.init();
  if (!check) nbt::app::log_info("engine check: diagnostics channel %s", channel ? "granted" : "missing");
  fill(view, shared, channel);
  if (life.stopping()) return 0;
  if (!paint(window, view.page, nbt::app::monotonic_ms()) || !life.send_ready()) return 1;
  if (check) window.close();

  pthread_t thread;
  bool started = false;
  if (channel) {
    shared.diag = &diag;
    started = pthread_create(&thread, NULL, worker, &shared) == 0;
    if (!started) nbt::app::log_info("engine check: worker thread failed");
  }
  unsigned shown = 0;
  int code = 0;
  while (!life.stopping()) {
    const uint64_t now = nbt::app::monotonic_ms();
    life.tick(now, NULL, NULL);
    if (life.stopping()) break;
    const bool show = life.consume_show_requested();
    if (check) {
      const timespec rest = {0, 250000000L};
      if (nanosleep(&rest, NULL) != 0 && errno != EINTR) { code = 1; break; }
      continue;
    }
    window.poll(now);
    bool leave = false;
    for (nbt::ui::NavEvent e; window.next(now, &e);) {
      if (e.key == nbt::ui::kNavBack || e.key == nbt::ui::kNavQuit) leave = true;
      if (e.key == nbt::ui::kNavSelect && started) {
        pthread_mutex_lock(&shared.mu);
        if (!shared.scanning) shared.scan = true;
        pthread_mutex_unlock(&shared.mu);
      }
    }
    if (leave) {
      life.request_stop();
      break;
    }
    pthread_mutex_lock(&shared.mu);
    const unsigned generation = shared.generation;
    pthread_mutex_unlock(&shared.mu);
    if (show || generation != shown) {
      shown = generation;
      fill(view, shared, channel);
      if (!paint(window, view.page, now)) { code = 1; break; }
    }
    window.wait(25);
  }
  if (started) {
    pthread_mutex_lock(&shared.mu);
    shared.quit = true;
    pthread_mutex_unlock(&shared.mu);
    diag.cancel();
    pthread_join(thread, NULL);
  }
  return code;
}
