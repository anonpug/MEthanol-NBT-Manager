// SPDX-License-Identifier: MPL-2.0
#ifndef METHANOL_APP_UI_HPP
#define METHANOL_APP_UI_HPP
#include "fuel_menu.hpp"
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

struct CarFuelFeedHolder { CarFuelFeed car_fuel; };

// The head-unit planner: the simplified fuel settings with the car's fuel level.
class LiveUi : private CarFuelFeedHolder, public FuelMenu {
 public:
  LiveUi() : CarFuelFeedHolder(), FuelMenu(nbt::app::monotonic_ms, &car_fuel) {}
  void start_car_data() { car_fuel.start(); }
};

}  // namespace methanol
#endif
