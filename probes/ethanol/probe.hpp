// SPDX-License-Identifier: MPL-2.0
// Read-only engine computer probe: what the DME (diagnostic address 0x12)
// answers to a fixed list of read requests, and how the head unit reached it.
// Pure logic, no SDK: tests/model.cpp runs it on the desktop.
#ifndef ETHPROBE_PROBE_HPP
#define ETHPROBE_PROBE_HPP
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

namespace ethprobe {

const uint8_t kEngine = 0x12;

// The only requests the probe ever sends. All are reads; the signed package
// policy (12:read+mhd-monitor) refuses anything else on the head unit as well.
// `echo`: how many leading bytes a positive answer repeats (service + 0x40 first).
struct Request {
  const char* name;
  uint8_t uds[3];
  uint8_t size;
  uint8_t echo;
};
enum Index { PidsA, PidsB, PidsC, FuelType, Ethanol, Mhd, SgbdIndex, Software, RequestCount };
static const Request kRequests[RequestCount] = {
    {"OBD 01 00 (PIDs 01-20)", {0x01, 0x00, 0}, 2, 2},
    {"OBD 01 20 (PIDs 21-40)", {0x01, 0x20, 0}, 2, 2},
    {"OBD 01 40 (PIDs 41-60)", {0x01, 0x40, 0}, 2, 2},
    {"OBD 01 51 (fuel type)", {0x01, 0x51, 0}, 2, 2},
    {"OBD 01 52 (ethanol %)", {0x01, 0x52, 0}, 2, 2},
    // MHD+'s monitor block (NBT Manager 0.45+, class mhd-monitor): a positive
    // answer is 6C 88 and its data. (0.2.0's 22 550D got 7F 31 on this car.)
    {"MHD 2C 88 01 (monitor)", {0x2C, 0x88, 0x01}, 3, 2},
    {"UDS 22 F150", {0x22, 0xF1, 0x50}, 3, 3},
    {"UDS 22 F101", {0x22, 0xF1, 0x01}, 3, 3},
};

// Mirrors nbt::app::Diag::Status and Via, so this header needs no SDK.
enum Status { Ok = 0, Timeout, Refused, NoRoute, NotParked, Busy, Malformed, NoChannel, Cancelled, NotSent = 99 };
enum Via { ViaNone = 0, ViaGateway = 1, ViaMost = 2 };

struct Result {
  int status = NotSent;
  int via = ViaNone;
  uint8_t answer[512] = {};
  size_t size = 0;
};

inline const char* status_name(int s) {
  switch (s) {
    case Ok: return "answered";
    case Timeout: return "no answer in time";
    case Refused: return "refused by policy";
    case NoRoute: return "no route";
    case NotParked: return "needs standstill";
    case Busy: return "busy (another tester)";
    case Malformed: return "malformed";
    case NoChannel: return "no diagnostics channel";
    case Cancelled: return "cancelled";
    default: return "not sent";
  }
}
inline const char* via_name(int v) {
  return v == ViaGateway ? "gateway" : v == ViaMost ? "MOST tunnel" : "none";
}

// A positive answer to this request: its service + 0x40 and its parameter.
inline bool positive(const Request& q, const Result& r) {
  if (r.status != Ok || r.size < q.echo) return false;
  if (r.answer[0] != uint8_t(q.uds[0] | 0x40)) return false;
  for (uint8_t i = 1; i < q.echo; ++i)
    if (r.answer[i] != q.uds[i]) return false;
  return true;
}
// 7F <service> <code>: the control unit's refusal.
inline bool negative(const Request& q, const Result& r, uint8_t* nrc) {
  if (r.status != Ok || r.size < 3 || r.answer[0] != 0x7F || r.answer[1] != q.uds[0]) return false;
  if (nrc) *nrc = r.answer[2];
  return true;
}

// 41 <base> A B C D: bit 7 of A is PID base+1 ... bit 0 of D is base+0x20.
// 1 supported, 0 not, -1 unknown (no positive answer or another range).
inline int pid_supported(const Result& r, uint8_t base, uint8_t pid) {
  const Request q = {"", {0x01, base, 0}, 2, 2};
  if (!positive(q, r) || r.size < 6 || pid <= base || pid > base + 0x20) return -1;
  const unsigned i = unsigned(pid - base - 1);
  return (r.answer[2 + i / 8] >> (7 - i % 8)) & 1;
}

// 41 52 A: ethanol fuel % = A * 100 / 255 (SAE J1979).
inline bool ethanol_percent(const Result& r, double* pct) {
  if (!positive(kRequests[Ethanol], r) || r.size < 3) return false;
  *pct = r.answer[2] * 100.0 / 255.0;
  return true;
}
// 6C 88 + 36 data bytes: the tune's active ethanol % is byte 17 of the whole
// 38-byte answer, 0-100, as iDriveDeck's BoostDeck reads it (MIT,
// source/native/src/workers/boost_deck_worker.c). Any other length, or a byte
// above 100, is not taken as a value.
const size_t kMhdSize = 38, kMhdEthanolAt = 17;
inline bool mhd_ethanol(const Result& r, unsigned* pct) {
  if (!positive(kRequests[Mhd], r) || r.size != kMhdSize || r.answer[kMhdEthanolAt] > 100) return false;
  *pct = r.answer[kMhdEthanolAt];
  return true;
}
// 41 51 A: fuel type code (SAE J1979: 1 gasoline, 3 ethanol, ...).
inline bool fuel_type(const Result& r, unsigned* code) {
  if (!positive(kRequests[FuelType], r) || r.size < 3) return false;
  *code = r.answer[2];
  return true;
}

// Up to `max_bytes` bytes as hex, "..." when there were more.
inline void hex(const uint8_t* data, size_t size, size_t max_bytes, char* out, size_t out_size) {
  if (!out_size) return;
  out[0] = 0;
  size_t used = 0;
  for (size_t i = 0; i < size && i < max_bytes && used + 4 < out_size; ++i)
    used += size_t(snprintf(out + used, out_size - used, i ? " %02X" : "%02X", data[i]));
  if (size > max_bytes && used + 4 < out_size) snprintf(out + used, out_size - used, " ...");
}

// One short line about a request's outcome.
inline void describe(const Request& q, const Result& r, char* out, size_t size) {
  uint8_t nrc = 0;
  char bytes[64];
  if (r.status != Ok) snprintf(out, size, "%s", status_name(r.status));
  else if (negative(q, r, &nrc)) snprintf(out, size, "refused by engine (7F %02X)", nrc);
  else if (positive(q, r)) {
    hex(r.answer + q.echo, r.size - q.echo, 12, bytes, sizeof bytes);
    snprintf(out, size, "%s", bytes[0] ? bytes : "(empty)");
  } else {
    hex(r.answer, r.size, 8, bytes, sizeof bytes);
    snprintf(out, size, "unexpected: %s", bytes);
  }
}

// The six screen lines for a finished scan (any results not sent say so).
struct Screen {
  char line[6][160];
};
inline void summarize(const Result (&r)[RequestCount], bool live, Screen* s) {
  const char* every = live ? "  - live, every 2 s" : "";
  // Route: the first request that reached anything.
  int via = ViaNone;
  for (unsigned i = 0; i < RequestCount && via == ViaNone; ++i)
    if (r[i].status == Ok) via = r[i].via;
  char text[96];
  snprintf(s->line[0], sizeof s->line[0], "Route to engine computer: %s", via == ViaNone ? "none answered" : via_name(via));

  unsigned mhd = 0;
  if (mhd_ethanol(r[Mhd], &mhd))
    snprintf(s->line[1], sizeof s->line[1], "MHD active ethanol (2C 88 01): E%u%s", mhd, every);
  else if (positive(kRequests[Mhd], r[Mhd]))
    snprintf(s->line[1], sizeof s->line[1], "MHD active ethanol (2C 88 01): %u-byte answer, byte 17 = %s",
             unsigned(r[Mhd].size), r[Mhd].size > kMhdEthanolAt ? "over 100" : "missing");
  else {
    describe(kRequests[Mhd], r[Mhd], text, sizeof text);
    snprintf(s->line[1], sizeof s->line[1], "MHD active ethanol (2C 88 01): %s", text);
  }

  double pct = 0;

  const int listed = pid_supported(r[PidsC], 0x40, 0x52);
  if (ethanol_percent(r[Ethanol], &pct))
    snprintf(s->line[2], sizeof s->line[2], "Ethanol (OBD PID 52): E%.0f  (%.1f%%)%s", pct, pct, every);
  else {
    describe(kRequests[Ethanol], r[Ethanol], text, sizeof text);
    snprintf(s->line[2], sizeof s->line[2], "Ethanol (OBD PID 52): %s%s", text,
             listed == 0 ? " - not listed as supported" : listed == 1 ? " - listed as supported" : "");
  }

  unsigned code = 0;
  if (fuel_type(r[FuelType], &code))
    snprintf(s->line[3], sizeof s->line[3], "Fuel type (PID 51): code %u%s", code,
             code == 1 ? " (gasoline)" : code == 3 ? " (ethanol)" : "");
  else {
    describe(kRequests[FuelType], r[FuelType], text, sizeof text);
    snprintf(s->line[3], sizeof s->line[3], "Fuel type (PID 51): %s", text);
  }

  describe(kRequests[SgbdIndex], r[SgbdIndex], text, sizeof text);
  snprintf(s->line[4], sizeof s->line[4], "22 F150: %s", text);
  describe(kRequests[Software], r[Software], text, sizeof text);
  snprintf(s->line[5], sizeof s->line[5], "22 F101: %s", text);
}

}  // namespace ethprobe
#endif
