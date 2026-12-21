// SPDX-License-Identifier: MPL-2.0
#ifndef METHANOL_APP_UI_HPP
#define METHANOL_APP_UI_HPP
#include "fuel_menu.hpp"
#include "preference_store.hpp"
#include "nbt/app/car_data.hpp"
#include "nbt/app/clock.hpp"
#include "nbt/app/companion.hpp"
#include "nbt/app/log.hpp"
#if defined(ME_ENGINE_DIAG)
#include <pthread.h>
#include <time.h>
#include "engine_ethanol.hpp"
#include "nbt/app/diag.hpp"
#endif

namespace methanol {

// iDrive's `sensors.fuel`, as NBT Manager publishes it for this app (the
// signed package names it in `bridge-cds`). Nothing is read until start(),
// which main.cpp calls only for a user launch, never in a health check.
class CarFuelFeed : public FuelFeed {
 public:
  void start() {
    granted_ = cds_.init();
    nbt::app::log_info("car data %s", granted_ ? "available" : "not granted; fuel level is manual only");
  }
  bool granted() const override { return granted_; }
  bool read(char* value, size_t size, uint64_t* sequence) override {
    if (!granted_ || !cds_.read("sensors.fuel", value, size, sequence)) return false;
    if (*sequence != logged_) {  // once per new car value, for on-car diagnosis
      logged_ = *sequence;
      nbt::app::log_debug("sensors.fuel #%llu %s", static_cast<unsigned long long>(*sequence), value);
    }
    return true;
  }

 private:
  nbt::app::CarData cds_;
  bool granted_ = false;
  uint64_t logged_ = 0;
};

// Settings in NBT Manager's private data folder for this app (NBT_DATA_DIR),
// one checksummed file replaced atomically. See docs/preference-storage.md.
class ManagerSettingsStore : public SettingsStore {
 public:
  Loaded load(Workspace& fresh) override {
    using preference_store::Status;
    const preference_store::Result r = preference_store::load(preference_store::Launch::UserApp, fresh);
    if (r.status == Status::Ok) { nbt::app::log_info("settings: restored"); return Loaded::Ok; }
    nbt::app::log_info("settings: none restored (status %d, errno %d)", int(r.status), r.error);
    // No file: a first run. One that can't be decoded is kept aside when
    // first replaced. Anything else (an I/O or folder error) leaves the file
    // as it is for this launch.
    return r.status == Status::Missing ? Loaded::None :
           r.status == Status::InvalidPreferences ? Loaded::Damaged : Loaded::Unreadable;
  }
  Saved save(const Workspace& current) override {
    const preference_store::Result r = preference_store::save(preference_store::Launch::UserApp, current);
    if (r.status == preference_store::Status::Ok) return Saved::Ok;
    nbt::app::log_info("settings: save status %d, errno %d", int(r.status), r.error);
    return r.status == preference_store::Status::CommitUncertain ? Saved::Uncertain : Saved::Failed;
  }
};

#if defined(ME_ENGINE_DIAG)
// The engine computer's ethanol (MHD's, else its own), through NBT Manager's
// diagnostics channel (native build only: SDK modules have no such channel).
// Requests can take up to 2 s, so they run on their own thread; the planner
// only takes the latest reading. The engine is asked every 2 s while the
// planner keeps asking for readings (Auto ethanol), and not at all otherwise.
// Nothing is sent until start(), which a health check never calls.
class EngineEthanolFeed : public EthanolFeed {
 public:
  ~EngineEthanolFeed() { stop(); }
  void start() {
    if (!diag_.init()) {
      reading_.status = engine::Status::NoChannel;
      nbt::app::log_info("engine data not granted; ethanol is manual only");
      return;
    }
    running_ = pthread_create(&thread_, NULL, run, this) == 0;
    nbt::app::log_info("engine data %s", running_ ? "available" : "thread failed; ethanol is manual only");
    if (!running_) reading_.status = engine::Status::NoChannel;
  }
  engine::Reading latest() override {
    pthread_mutex_lock(&mu_);
    asked_ = nbt::app::monotonic_ms();
    const engine::Reading r = reading_;
    pthread_mutex_unlock(&mu_);
    return r;
  }

 private:
  nbt::app::Diag diag_;
  pthread_t thread_;
  pthread_mutex_t mu_ = PTHREAD_MUTEX_INITIALIZER;
  bool running_ = false, quit_ = false;
  uint64_t asked_ = 0;
  engine::Reading reading_;

  void stop() {
    if (!running_) return;
    pthread_mutex_lock(&mu_);
    quit_ = true;
    pthread_mutex_unlock(&mu_);
    diag_.cancel();
    pthread_join(thread_, NULL);
    running_ = false;
  }
  // One request; the time it was sent and how it ended are kept for the
  // reading's age and the log.
  struct Ask {
    nbt::app::Diag& diag;
    nbt::app::Diag::Status last;
    size_t size;
    uint64_t sent;
    engine::Status operator()(const uint8_t* request, size_t n, uint8_t* answer, size_t capacity, size_t* got) {
      if (last == nbt::app::Diag::kCancelled) return engine::Status::NoAnswer;  // closing: ask nothing more
      sent = nbt::app::monotonic_ms();
      last = diag.request(engine::kEngine, request, n, answer, capacity, got);
      size = *got;
      switch (last) {
        case nbt::app::Diag::kOk: return engine::Status::Ok;
        case nbt::app::Diag::kRefused: return engine::Status::NotAllowed;
        case nbt::app::Diag::kNoChannel: return engine::Status::NoChannel;
        case nbt::app::Diag::kBusy: return engine::Status::Busy;  // another tester (MHD's logger) has the gateway
        default: return engine::Status::NoAnswer;
      }
    }
  };
  static void* run(void* self) { static_cast<EngineEthanolFeed*>(self)->loop(); return NULL; }
  void loop() {
    uint64_t tried = 0, sequence = 0, failures = 0;
    engine::Status logged = engine::Status::None;
    engine::Source logged_source = engine::Source::Mhd;
    engine::Reader reader;
    for (;;) {
      pthread_mutex_lock(&mu_);
      const bool quit = quit_;
      const uint64_t asked = asked_;
      pthread_mutex_unlock(&mu_);
      if (quit) return;
      const uint64_t now = nbt::app::monotonic_ms();
      if (asked && now - asked < 10000 && (!tried || now - tried >= engine::kPollMs)) {
        tried = now;
        engine::Reading r;
        Ask ask = {diag_, nbt::app::Diag::kOk, 0, now};
        r.status = reader.read(ask, now, &r.percent);
        if (ask.last == nbt::app::Diag::kCancelled) return;
        r.source = reader.source();
        r.sequence = ++sequence;
        // Aged from when it was asked, not when the answer came: an answer
        // held up (the app suspended mid-request) is as old as its question,
        // so it can't pass for a fresh reading after a resume (review F12).
        r.at = ask.sent;
        if (engine::breaks_run(r.status)) ++failures;
        r.failures = failures;
        if (r.status != logged || r.source != logged_source) {  // each change once, for on-car diagnosis
          logged = r.status; logged_source = r.source;
          nbt::app::log_info("engine ethanol: status %d, source %d (diag %d via %d, %u bytes)", int(r.status),
                             int(r.source), int(ask.last), int(diag_.last_via()), unsigned(ask.size));
        }
        if (r.status == engine::Status::Ok) nbt::app::log_debug("engine ethanol E%u", r.percent);
        pthread_mutex_lock(&mu_);
        reading_ = r;
        pthread_mutex_unlock(&mu_);
      }
      const timespec rest = {0, 100000000L};
      nanosleep(&rest, NULL);
    }
  }
};
#endif

struct CarFuelFeedHolder {
  CarFuelFeed car_fuel;
  ManagerSettingsStore settings;
#if defined(ME_ENGINE_DIAG)
  EngineEthanolFeed engine_ethanol;
  EthanolFeed* engine_feed() { return &engine_ethanol; }
#else
  EthanolFeed* engine_feed() { return NULL; }
#endif
};

// Publishes the read-only page to the NBT Manager phone app, which reads it
// every 2 s while it shows it. Off when NBT Manager gives no page; the phone's
// events are never read, since the page has nothing to tap.
class PhonePublisher {
 public:
  void start() { nbt::app::log_info("phone page %s", page_.init() ? "on" : "off"); }
  void show(FuelMenu& menu) {
    if (!page_.available()) return;
    menu.phone_page(rows_);
    page_.begin();
    for (unsigned i = 0; i < rows_.count; ++i) {
      const PhonePage::Row& r = rows_.rows[i];
      if (r.kind == PhonePage::Kind::Title) page_.title(r.text);
      else if (r.kind == PhonePage::Kind::Bar) page_.progress(r.text, r.percent);
      else page_.text(r.text);
    }
    const bool ok = page_.publish();  // written only when it changed
    if (!ok && !failed_) nbt::app::log_info("phone page could not be written");
    failed_ = !ok;
  }

 private:
  nbt::app::Companion page_;
  PhonePage rows_;
  bool failed_ = false;
};

// The head-unit planner: the simplified fuel settings with the car's fuel level.
class LiveUi : private CarFuelFeedHolder, public FuelMenu {
 public:
  LiveUi() : CarFuelFeedHolder(), FuelMenu(nbt::app::monotonic_ms, &car_fuel, engine_feed()) {}
  // A user launch only: restore and keep settings, then read car and engine data.
  void start() {
    use_store(&settings);
    car_fuel.start();
#if defined(ME_ENGINE_DIAG)
    engine_ethanol.start();
#endif
    phone_.start();
  }
  // After live_changed(), which brings the readings up to date.
  void update_phone() { phone_.show(*this); }

 private:
  PhonePublisher phone_;
};

}  // namespace methanol
#endif
