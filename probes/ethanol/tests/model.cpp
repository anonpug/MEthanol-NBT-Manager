// SPDX-License-Identifier: MPL-2.0
// Desktop checks of the probe's parsing and wording (no SDK, no car).
#include <assert.h>
#include <initializer_list>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "probe.hpp"

using namespace ethprobe;

static Result answer(std::initializer_list<uint8_t> bytes, int via = ViaGateway) {
  Result r;
  r.status = Ok;
  r.via = via;
  for (uint8_t b : bytes) r.answer[r.size++] = b;
  return r;
}

// A 38-byte MHD monitor answer: 6C 88, filler, ethanol in byte 17.
static Result mhd_block(uint8_t ethanol, int via = ViaMost) {
  Result r = answer({0x6C, 0x88}, via);
  for (; r.size < 38; ++r.size) r.answer[r.size] = uint8_t(0xA0 + r.size);
  r.answer[17] = ethanol;
  return r;
}

int main() {
  // Requests are reads only: OBD mode 01, UDS 22, and exactly MHD's 2C 88 01.
  for (const Request& q : kRequests)
    assert(q.uds[0] == 0x01 || q.uds[0] == 0x22 ||
           (q.uds[0] == 0x2C && q.uds[1] == 0x88 && q.uds[2] == 0x01 && q.size == 3));

  // Support bitmap: 41 40 A B C D; PID 0x52 is bit index 0x11 -> C bit 6.
  Result list = answer({0x41, 0x40, 0x00, 0x00, 0x40, 0x00});
  assert(pid_supported(list, 0x40, 0x52) == 1);
  assert(pid_supported(list, 0x40, 0x51) == 0);
  assert(pid_supported(list, 0x40, 0x41) == 0);
  assert(pid_supported(list, 0x00, 0x52) == -1);  // another range
  list.answer[4] = 0xBF;
  assert(pid_supported(list, 0x40, 0x52) == 0 && pid_supported(list, 0x40, 0x51) == 1);
  assert(pid_supported(answer({0x7F, 0x01, 0x12}), 0x40, 0x52) == -1);

  // 41 52 A: A * 100 / 255.
  double pct = 0;
  assert(ethanol_percent(answer({0x41, 0x52, 0x6B}), &pct) && fabs(pct - 41.96) < 0.01);
  assert(ethanol_percent(answer({0x41, 0x52, 0xFF}), &pct) && pct == 100.0);
  assert(!ethanol_percent(answer({0x41, 0x51, 0x6B}), &pct));
  assert(!ethanol_percent(answer({0x7F, 0x01, 0x31}), &pct));
  Result late;
  late.status = Timeout;
  assert(!ethanol_percent(late, &pct));
  // 6C 88 + 36 bytes: ethanol % in byte 17 of the 38, 0-100.
  Result block = mhd_block(42);
  unsigned e = 0;
  assert(mhd_ethanol(block, &e) && e == 42);
  block.answer[17] = 100;
  assert(mhd_ethanol(block, &e) && e == 100);
  block.answer[17] = 101;
  assert(!mhd_ethanol(block, &e));
  block = mhd_block(42);
  block.size = 37;
  assert(!mhd_ethanol(block, &e));
  block.size = 39;
  assert(!mhd_ethanol(block, &e));
  block = mhd_block(42);
  block.answer[1] = 0x89;
  assert(!mhd_ethanol(block, &e));
  assert(!mhd_ethanol(answer({0x7F, 0x2C, 0x31}), &e));
  unsigned code = 0;
  assert(fuel_type(answer({0x41, 0x51, 0x01}), &code) && code == 1);

  // Hex and descriptions.
  char text[96];
  const uint8_t bytes[] = {0xF1, 0x01, 0xAB};
  hex(bytes, 3, 2, text, sizeof text);
  assert(!strcmp(text, "F1 01 ..."));
  describe(kRequests[Software], answer({0x7F, 0x22, 0x31}), text, sizeof text);
  assert(!strcmp(text, "refused by engine (7F 31)"));
  describe(kRequests[SgbdIndex], answer({0x62, 0xF1, 0x50, 0x01, 0x02}), text, sizeof text);
  assert(!strcmp(text, "01 02"));
  describe(kRequests[Ethanol], late, text, sizeof text);
  assert(!strcmp(text, "no answer in time"));

  // A whole scan: PID 52 supported and answered through the MOST tunnel.
  Result r[RequestCount];
  r[PidsA] = answer({0x41, 0x00, 0xBE, 0x3F, 0xB8, 0x13}, ViaMost);
  r[PidsB] = answer({0x41, 0x20, 0x80, 0x05, 0x00, 0x01}, ViaMost);
  r[PidsC] = answer({0x41, 0x40, 0x7E, 0xD0, 0x40, 0x00}, ViaMost);
  r[FuelType] = answer({0x41, 0x51, 0x01}, ViaMost);
  r[Ethanol] = answer({0x41, 0x52, 0x6B}, ViaMost);
  r[Mhd] = mhd_block(85);
  r[SgbdIndex] = answer({0x62, 0xF1, 0x50, 0x00, 0x12}, ViaMost);
  r[Software].status = NoRoute;
  r[Software].via = ViaMost;
  Screen s;
  summarize(r, true, &s);
  assert(!strcmp(s.line[0], "Route to engine computer: MOST tunnel"));
  assert(!strcmp(s.line[1], "MHD active ethanol (2C 88 01): E85  - live, every 2 s"));
  assert(!strcmp(s.line[2], "Ethanol (OBD PID 52): E42  (42.0%)  - live, every 2 s"));
  assert(!strcmp(s.line[3], "Fuel type (PID 51): code 1 (gasoline)"));
  assert(!strcmp(s.line[4], "22 F150: 00 12"));
  assert(!strcmp(s.line[5], "22 F101: no route"));

  // PID 52 not supported: the engine refuses it, and the list says so.
  r[PidsC] = answer({0x41, 0x40, 0x7E, 0xD0, 0x00, 0x00});
  r[Ethanol] = answer({0x7F, 0x01, 0x12});
  r[Mhd] = answer({0x7F, 0x2C, 0x31});
  summarize(r, false, &s);
  assert(!strcmp(s.line[1], "MHD active ethanol (2C 88 01): refused by engine (7F 31)"));
  r[Mhd] = mhd_block(150);
  summarize(r, false, &s);
  assert(!strcmp(s.line[1], "MHD active ethanol (2C 88 01): 38-byte answer, byte 17 = over 100"));
  r[Mhd] = answer({0x6C, 0x88, 0x00, 0x01});
  summarize(r, false, &s);
  assert(!strcmp(s.line[1], "MHD active ethanol (2C 88 01): 4-byte answer, byte 17 = missing"));
  r[Mhd].status = Refused;
  summarize(r, false, &s);
  assert(!strcmp(s.line[1], "MHD active ethanol (2C 88 01): refused by policy"));
  assert(!strcmp(s.line[2], "Ethanol (OBD PID 52): refused by engine (7F 12) - not listed as supported"));

  // Nothing reached the engine computer.
  Result none[RequestCount];
  for (Result& x : none) x.status = NoRoute;
  summarize(none, false, &s);
  assert(!strcmp(s.line[0], "Route to engine computer: none answered"));
  assert(!strcmp(s.line[1], "MHD active ethanol (2C 88 01): no route"));
  for (const auto& line : s.line) assert(strlen(line) < sizeof s.line[0] - 1);

  puts("Engine check model tests passed");
  return 0;
}
