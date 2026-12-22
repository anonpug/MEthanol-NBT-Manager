// SPDX-License-Identifier: MPL-2.0
// The tune's active ethanol from the engine computer (DME, address 0x12):
// MHD+'s monitor block, `2C 88 01`, as NBT Manager 0.45.0 and later allow it
// with the diagnostics class `12:mhd-monitor` (bridge 1.24). Pure logic; the
// vehicle's reader is in app_ui.hpp. Byte layout (see CREDITS.md) confirmed on
// a Gen1 B58 with MHD flex fuel: E10 in byte 17, matching MHD's own reading.
// An engine that has no MHD monitor is asked for its own ethanol value
// instead (class `read`): BMW's `22 550D`, then OBD `01 52` if it lists it.
#ifndef METHANOL_ENGINE_ETHANOL_HPP
#define METHANOL_ENGINE_ETHANOL_HPP
#include <stddef.h>
#include <stdint.h>

namespace methanol {
namespace engine {

const uint8_t kEngine = 0x12;
const uint8_t kRequest[3] = {0x2C, 0x88, 0x01};
const size_t kAnswerSize = 38, kEthanolAt = 17;
// Without MHD: BMW's "ethanol in fuel", OBD's list of values 41-60, and OBD's
// "ethanol fuel %". Both percentages are one byte, 255 meaning 100%.
const uint8_t kBmwRequest[3] = {0x22, 0x55, 0x0D};
const uint8_t kObdListRequest[2] = {0x01, 0x40};
const uint8_t kObdRequest[2] = {0x01, 0x52};
// One read every 2 s. The planner drops a value 6.5 s after it was read, so
// two missed answers in a row still keep it.
const uint64_t kPollMs = 2000;
// While another value stands in for MHD's, MHD's is asked for again this often.
const uint64_t kMhdAgainMs = 30000;

// What the latest attempt got.
enum class Status {
  None,        // nothing asked yet
  Ok,          // a value
  NoChannel,   // NBT Manager gave this app no diagnostics channel
  NotAllowed,  // NBT Manager refused the request (an older manager or package)
  NoMhd,       // the engine computer refused it (7F 2C nn): no MHD+ tune, and
               // it gave no ethanol value of its own either
  NoAnswer,    // no answer in time, no route or busy (ignition off, for example)
  Unreadable,  // an answer of another shape, or a value above 100
  Busy,        // the engine computer is busy (7F 2C 21) or still working (7F 2C 78),
               // or another tester holds the gateway (Manager's busy): no new
               // reading, but no gap in the engine's readings either
};

// Who worked out the value. Only MHD's is the flex fuel tune's own.
enum class Source { Mhd, Bmw, Obd };

struct Reading {
  Source source = Source::Mhd;  // when status is Ok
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

// An engine's own value: `62 55 0D nn` or `41 52 nn`. A raw 0 or 255 is no
// reading: an engine with no ethanol sensor can answer with either, and a
// blend planned from it would be wrong. NoMhd: it doesn't have this value.
inline Status parse_own(const uint8_t* request, size_t request_size, const uint8_t* answer, size_t size,
                        unsigned* percent) {
  if (size == 3 && answer[0] == 0x7F && answer[1] == request[0] && (answer[2] == 0x21 || answer[2] == 0x78))
    return Status::Busy;
  if (size != request_size + 1 || answer[0] != request[0] + 0x40) return Status::NoMhd;
  for (size_t i = 1; i < request_size; ++i) if (answer[i] != request[i]) return Status::NoMhd;
  const unsigned raw = answer[request_size];
  if (raw == 0 || raw == 255) return Status::NoMhd;
  *percent = (raw * 100 + 127) / 255;
  return Status::Ok;
}

// Which value this engine gives, and the reading of it. MHD's is always asked
// first; the others only once the engine has said it doesn't know MHD's
// request, and never after MHD has answered in this launch (a passing refusal
// must not swap the tune's value for another). A refusal at startup can pass
// too, so while another value is in use MHD's is asked for again every
// kMhdAgainMs, and is the one used from its first answer on (review B2-03).
class Reader {
 public:
  Source source() const { return source_; }

  // One attempt at time `now` (monotonic ms). `ask(request, size, answer,
  // capacity, &answer_size)` sends one request; it returns Ok when any answer
  // came, else why none did.
  template <class Ask>
  Status read(Ask& ask, uint64_t now, unsigned* percent) {
    uint8_t answer[64];
    size_t size = 0;
    if (source_ != Source::Mhd) {
      if (now >= mhd_again_) {
        mhd_again_ = now + kMhdAgainMs;
        // Anything but a value leaves the one in use as it is.
        unsigned mhd = 0;
        if (send(ask, kRequest, sizeof kRequest, answer, &size) == Status::Ok && parse(answer, size, &mhd) == Status::Ok) {
          source_ = Source::Mhd; mhd_ = true; *percent = mhd;
          return Status::Ok;
        }
      }
      const Status s = own(ask, source_, percent);
      if (s == Status::NoMhd) source_ = Source::Mhd;  // it stopped giving it: start over
      return s;
    }
    Status s = send(ask, kRequest, sizeof kRequest, answer, &size);
    if (s != Status::Ok) return s;
    s = parse(answer, size, percent);
    if (s == Status::Ok) mhd_ = true;
    if (s != Status::NoMhd || mhd_ || !unknown_request(answer[2]) || now < again_) return s;

    // No answer or busy here leaves the question open: ask again sooner.
    bool open = false;
    const Source others[] = {Source::Bmw, Source::Obd};
    for (Source other : others) {
      if (other == Source::Obd) {
        s = send(ask, kObdListRequest, sizeof kObdListRequest, answer, &size);
        if (s != Status::Ok || (size == 3 && answer[0] == 0x7F && (answer[2] == 0x21 || answer[2] == 0x78))) {
          open = open || s != Status::NotAllowed;
          continue;
        }
        // 41 40 and four bytes: 0x41 is the first one's top bit, 0x52 the third's 0x40.
        if (size != 6 || answer[0] != 0x41 || answer[1] != 0x40 || !(answer[4] & 0x40)) continue;
      }
      s = own(ask, other, percent);
      if (s == Status::Ok) { source_ = other; mhd_again_ = now + kMhdAgainMs; return s; }
      open = open || s == Status::NoAnswer || s == Status::Busy;
    }
    again_ = now + (open ? 10000 : 60000);
    return Status::NoMhd;
  }

 private:
  Source source_ = Source::Mhd;
  bool mhd_ = false;     // MHD has answered in this launch
  uint64_t again_ = 0;   // when to look for another value again
  uint64_t mhd_again_ = 0;  // another value in use: when to ask for MHD's again

  // Not supported: service, subfunction, length, out of range, or either in
  // this session. Anything else (conditions, for one) can pass.
  static bool unknown_request(uint8_t code) {
    return code == 0x11 || code == 0x12 || code == 0x13 || code == 0x31 || code == 0x7E || code == 0x7F;
  }
  template <class Ask>
  static Status send(Ask& ask, const uint8_t* request, size_t request_size, uint8_t (&answer)[64], size_t* size) {
    *size = 0;
    const Status s = ask(request, request_size, answer, sizeof answer, size);
    if (*size > sizeof answer) *size = 0;
    return s;
  }
  template <class Ask>
  static Status own(Ask& ask, Source source, unsigned* percent) {
    const uint8_t* request = source == Source::Bmw ? kBmwRequest : kObdRequest;
    const size_t request_size = source == Source::Bmw ? sizeof kBmwRequest : sizeof kObdRequest;
    uint8_t answer[64];
    size_t size = 0;
    const Status s = send(ask, request, request_size, answer, &size);
    return s == Status::Ok ? parse_own(request, request_size, answer, size, percent) : s;
  }
};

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
