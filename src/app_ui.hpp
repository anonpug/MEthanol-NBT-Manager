// SPDX-License-Identifier: MPL-2.0
#ifndef METHANOL_APP_UI_HPP
#define METHANOL_APP_UI_HPP
#include "fuel_menu.hpp"
#include "preference_store.hpp"
#include "nbt/app/car_data.hpp"
#include "nbt/app/clock.hpp"
#include "nbt/app/log.hpp"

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
  bool load(Workspace& fresh) override {
    const preference_store::Result r = preference_store::load(preference_store::Launch::UserApp, fresh);
    if (r.status != preference_store::Status::Ok)
      nbt::app::log_info("settings: none restored (status %d, errno %d)", int(r.status), r.error);
    else nbt::app::log_info("settings: restored");
    return r.status == preference_store::Status::Ok;
  }
  Saved save(const Workspace& current) override {
    const preference_store::Result r = preference_store::save(preference_store::Launch::UserApp, current);
    if (r.status == preference_store::Status::Ok) return Saved::Ok;
    nbt::app::log_info("settings: save status %d, errno %d", int(r.status), r.error);
    return r.status == preference_store::Status::CommitUncertain ? Saved::Uncertain : Saved::Failed;
  }
};

struct CarFuelFeedHolder { CarFuelFeed car_fuel; ManagerSettingsStore settings; };

// The head-unit planner: the simplified fuel settings with the car's fuel level.
class LiveUi : private CarFuelFeedHolder, public FuelMenu {
 public:
  LiveUi() : CarFuelFeedHolder(), FuelMenu(nbt::app::monotonic_ms, &car_fuel) {}
  // A user launch only: restore and keep settings, then read car data.
  void start() {
    use_store(&settings);
    car_fuel.start();
  }
};

}  // namespace methanol
#endif
