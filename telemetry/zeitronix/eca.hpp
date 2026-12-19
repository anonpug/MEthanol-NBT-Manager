// SPDX-License-Identifier: MPL-2.0
// Passive Zeitronix ECA-2 CAN Bus decoder. No transport or vehicle actions.
// Wire format: https://www.zeitronix.com/Products/ECA/ECA2CAN.shtml
#ifndef METHANOL_TELEMETRY_ZEITRONIX_ECA_HPP
#define METHANOL_TELEMETRY_ZEITRONIX_ECA_HPP

#include <stddef.h>
#include <stdint.h>

namespace methanol { namespace zeitronix {

// ID/format must match the identified unit's configuration on a known input.
// The factory 11-bit 0xEC setting need not be the setting in a particular car.
struct Source { uint32_t id; bool extended; };
enum class Kind { ClassicData, Other };  // RTR, error and FD are not payloads.
struct Frame {
  uint32_t id;
  bool extended;
  Kind kind;
  const uint8_t* bytes;
  size_t size;
  uint64_t captured_ms;  // original capture; same monotonic clock as now
};
enum class State { Offline, BadConfig, Waiting, Live, Fault, Invalid, Stale, ClockError };
struct Reading { State state; int percent; };  // never numeric E0 on loss: -1 means absent

class Reader {
 public:
  // App policy, not a wire field: four missed 250 ms factory periods.
  static constexpr uint64_t timeout_ms() { return 1000; }
  // Call only when a *new*, loss-aware session is ready (old queues discarded).
  void start(Source source, uint64_t now) {
    source_ = source;
    floor_ = last_now_ = mark_ = now;
    value_ = -1;
    state_ = source.id <= (source.extended ? 0x7fffu : 0x7ffu)
        ? State::Waiting : State::BadConfig;
  }
  void stop() { set(State::Offline); }  // also on disconnect, suspend or loss

  void observe(const Frame& f, uint64_t now) {
    if (!advance(now) || f.id != source_.id || f.extended != source_.extended ||
        f.kind != Kind::ClassicData) return;
    if (f.captured_ms <= floor_ || f.captured_ms < mark_) return;
    if (f.captured_ms > now) { set(State::Invalid); return; }  // no future watermark
    if (now - f.captured_ms >= timeout_ms()) { mark_ = f.captured_ms; set(State::Stale); return; }

    const State decoded = (!f.bytes || f.size != 8) ? State::Invalid :
        f.bytes[7] == 1 ? State::Fault :
        f.bytes[7] != 0 || f.bytes[0] > 100 ? State::Invalid : State::Live;
    const int pct = decoded == State::Live ? static_cast<int>(f.bytes[0]) : -1;
    if (f.captured_ms == mark_) {
      // Identical repeats neither renew nor resurrect a measurement. Ambiguous
      // same-tick content needs another independent capture before use.
      if (state_ != decoded || value_ != pct) set(State::Invalid);
      return;
    }
    mark_ = f.captured_ms;
    state_ = decoded;
    value_ = pct;
  }

  Reading read(uint64_t now) { advance(now); return {state_, value_}; }

 private:
  void set(State s) { state_ = s; value_ = -1; }
  bool advance(uint64_t now) {
    if (state_ == State::Offline || state_ == State::BadConfig ||
        state_ == State::ClockError) return false;
    if (now < last_now_) { set(State::ClockError); return false; }
    last_now_ = now;
    if (state_ == State::Live && now - mark_ >= timeout_ms()) set(State::Stale);
    return true;
  }

  Source source_{0, false};
  uint64_t floor_ = 0, last_now_ = 0, mark_ = 0;
  State state_ = State::Offline;
  int value_ = -1;
};

}}  // namespace methanol::zeitronix
#endif
