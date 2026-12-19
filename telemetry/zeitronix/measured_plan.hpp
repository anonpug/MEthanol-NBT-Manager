// SPDX-License-Identifier: MPL-2.0
#ifndef METHANOL_TELEMETRY_MEASURED_PLAN_HPP
#define METHANOL_TELEMETRY_MEASURED_PLAN_HPP
#if defined(__arm__) || defined(__aarch64__) || defined(__QNX__) || defined(__QNXNTO__) || defined(NBT_TARGET)
#error "Measured-plan fixtures are host-only; vehicle ingress is not qualified."
#endif
#include "eca.hpp"
#include "core/methanol_mix.h"
#include <cmath>

namespace methanol { namespace zeitronix {
enum class Mode { Exact, Within, Minimum };
enum class PlanState { Waiting, RefuelHold, NoMeasuredE, NoFreshLevel, NeedPumpInput, NoSolution, Ready };

struct Request {
  double capacity_l, target_e, gas_e, flex_e, final_l, tolerance;
  Mode mode;
  bool pump_inputs_confirmed;  // caller supplies actual pump data, never inferred
};
struct Plan {
  PlanState state = PlanState::Waiting;
  me_status status = ME_INVALID;
  me_input used {};
  me_result add {};
};

class MeasuredPlanner {
 public:
  // Provisional host limit. A vehicle source must prove age and continuity.
  static constexpr uint64_t level_timeout_ms() { return 15000; }

  // Inputs are qualified live samples in one monotonic clock domain. Call
  // only on a new connected session, after all prior queues are discarded.
  void start(Source source, uint64_t now) {
    if (refuel_hold_) return;
    active_ = true;
    eca_.start(source, now);
    floor_ = watermark_ = now_ = now;
    level_ok_ = false;
  }
  void stop() { active_ = level_ok_ = false; eca_.stop(); }
  void refueled() { stop(); refuel_hold_ = true; }
  // Re-enter only once independent evidence qualifies the sensor reading as
  // representative of tank contents again, not on a timer or "done" button.
  void requalified_after_refuel() { refuel_hold_ = false; }

  void measured(const Frame& frame, uint64_t now) {
    if (advance(now)) eca_.observe(frame, now);
  }

  void fuel_level(double liters, uint64_t captured, uint64_t now) {
    if (!advance(now) || captured <= floor_ || captured < watermark_) return;
    if (captured > now) { level_ok_ = false; return; }
    if (captured == watermark_) {
      if (liters != liters_) level_ok_ = false;
      return;
    }
    watermark_ = captured;
    level_ok_ = std::isfinite(liters) && liters >= 0 && now - captured < level_timeout_ms();
    liters_ = level_ok_ ? liters : 0;
  }

  Plan calculate(const Request& request, uint64_t now) {
    Plan p;  // always empty initially; never expose old amounts
    if (refuel_hold_) { p.state = PlanState::RefuelHold; return p; }
    if (!advance(now)) return p;
    const Reading measured = eca_.read(now);
    if (measured.state != State::Live) { p.state = PlanState::NoMeasuredE; return p; }
    if (!level_ok_) { p.state = PlanState::NoFreshLevel; return p; }
    if (!request.pump_inputs_confirmed) { p.state = PlanState::NeedPumpInput; return p; }
    const me_input input{request.capacity_l, liters_, double(measured.percent),
                         request.target_e, request.gas_e, request.flex_e, request.final_l};
    me_input solved = input;
    me_result amounts {};
    switch (request.mode) {
      case Mode::Exact: p.status = me_calculate(&input, &amounts); break;
      case Mode::Within: p.status = me_within(&input, request.tolerance, &solved, &amounts); break;
      case Mode::Minimum: p.status = me_minimum(&input, request.tolerance, &solved, &amounts); break;
    }
    if (p.status != ME_OK) { p.state = PlanState::NoSolution; return p; }
    p.state = PlanState::Ready;
    p.used = solved;
    p.add = amounts;
    return p;
  }

 private:
  bool advance(uint64_t now) {
    if (!active_) return false;
    if (now < now_) { stop(); return false; }
    now_ = now;
    if (level_ok_ && now - watermark_ >= level_timeout_ms()) level_ok_ = false;
    return true;
  }
  Reader eca_;
  bool active_ = false, level_ok_ = false, refuel_hold_ = false;
  uint64_t floor_ = 0, now_ = 0, watermark_ = 0;
  double liters_ = 0;
};
}}  // namespace methanol::zeitronix
#endif
