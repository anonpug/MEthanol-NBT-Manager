// SPDX-License-Identifier: MPL-2.0
// The tune's active ethanol from the engine computer (DME, address 0x12):
// MHD+'s monitor block, `2C 88 01`, as NBT Manager 0.45.0 and later allow it
// with the diagnostics class `12:mhd-monitor` (bridge 1.24). Pure logic; the
// vehicle's reader is in app_ui.hpp. Byte layout (see CREDITS.md) confirmed on
// a Gen1 B58 with MHD flex fuel: E10 in byte 17, matching MHD's own reading.
#ifndef METHANOL_ENGINE_ETHANOL_HPP
#define METHANOL_ENGINE_ETHANOL_HPP
#include <stddef.h>
#include <stdint.h>

namespace methanol {
namespace engine {

const uint8_t kEngine = 0x12;
const uint8_t kRequest[3] = {0x2C, 0x88, 0x01};
const size_t kAnswerSize = 38, kEthanolAt = 17;
// One read every 2 s. The planner drops a value 6.5 s after it was read, so
// two missed answers in a row still keep it.
const uint64_t kPollMs = 2000;

// What the latest attempt got.
enum class Status {
  None,        // nothing asked yet
  Ok,          // a value
  NoChannel,   // NBT Manager gave this app no diagnostics channel
  NotAllowed,  // NBT Manager refused the request (an older manager or package)
  NoMhd,       // the engine computer refused it (7F 2C nn): no MHD+ tune
  NoAnswer,    // no answer in time, no route or busy (ignition off, for example)
  Unreadable,  // an answer of another shape, or a value above 100
  Busy,        // the engine computer is busy (7F 2C 21) or still working (7F 2C 78),
               // or another tester holds the gateway (Manager's busy): no new
               // reading, but no gap in the engine's readings either
};

struct Reading {
  Status status = Status::None;
  unsigned percent = 0;   // 0-100, when status is Ok
  uint64_t at = 0;        // monotonic ms of the answer (or of the attempt)
  uint64_t sequence = 0;  // increases with every attempt
  uint64_t failures = 0;  // attempts so far that got no reading, so a reader
                          // that skips one still knows a run was broken
};

// An attempt that got no reading breaks a steady run of readings. A busy
// answer (MHD's own logger asking at the same time, say) doesn't: the engine
// computer is on and answering.
inline bool breaks_run(Status s) { return s != Status::Ok && s != Status::Busy; }

// 6C 88 + 36 data bytes; the ethanol % is byte 17 of the whole answer.
inline Status parse(const uint8_t* answer, size_t size, unsigned* percent) {
  if (size >= 2 && answer[0] == 0x7F && answer[1] == 0x2C) {
    if (size != 3) return Status::Unreadable;  // a refusal is exactly 7F 2C nn
    // 21 busy, try again; 78 answer still pending: not a refusal.
    if (answer[2] == 0x21 || answer[2] == 0x78) return Status::Busy;
    return Status::NoMhd;
  }
  if (size != kAnswerSize || answer[0] != 0x6C || answer[1] != 0x88 || answer[kEthanolAt] > 100)
    return Status::Unreadable;
  *percent = answer[kEthanolAt];
  return Status::Ok;
}

}  // namespace engine

// Where Auto ethanol comes from. The vehicle asks the engine computer on its
// own thread; tests supply their own readings.
class EthanolFeed {
 public:
  virtual ~EthanolFeed() {}
  // The latest reading. Asking also tells the feed it is in use: it reads the
  // engine only while the planner keeps asking.
  virtual engine::Reading latest() = 0;
};

}  // namespace methanol
#endif
