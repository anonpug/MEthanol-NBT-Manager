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

int main() {
  // Requests are reads only: OBD mode 01 and UDS 22.
  for (const Request& q : kRequests) assert(q.uds[0] == 0x01 || q.uds[0] == 0x22);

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
  unsigned code = 0;
  assert(fuel_type(answer({0x41, 0x51, 0x01}), &code) && code == 1);

  // DME alcohol is a distinct snapshot. Cover every byte and reject
  // partial replies, other identifiers, negative replies, and extra data.
  for (unsigned a = 0; a < 255; ++a) {
    assert(dme_alcohol_percent(answer({0x62, 0x55, 0x0D, static_cast<uint8_t>(a)}), &pct));
    assert(fabs(pct - a * 100.0 / 255.0) < 0.0001);
  }
  assert(!dme_alcohol_percent(answer({0x62, 0x55, 0x0D, 0xFF}), &pct));
  assert(!dme_alcohol_percent(answer({0x62, 0x55, 0x0D, 0}), nullptr));
  assert(!dme_alcohol_percent(answer({0x62, 0x55, 0x0D}), &pct));
  assert(!dme_alcohol_percent(answer({0x62, 0x55, 0x0D, 0, 1}), &pct));
  assert(!dme_alcohol_percent(answer({0x62, 0x55, 0x0E, 0}), &pct));
  assert(!dme_alcohol_percent(answer({0x7F, 0x22, 0x31}), &pct));
  assert(!dme_alcohol_percent(late, &pct));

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
  r[SgbdIndex] = answer({0x62, 0xF1, 0x50, 0x00, 0x12}, ViaMost);
  r[Software].status = NoRoute;
  r[Software].via = ViaMost;
  r[DmeAlcohol] = answer({0x62, 0x55, 0x0D, 0}, ViaMost);
  Screen s;
  summarize(r, true, &s);
  assert(!strcmp(s.line[0], "Route to engine computer: MOST tunnel"));
  assert(!strcmp(s.line[1], "Ethanol (OBD PID 52): E42  (42.0%)  - live, every 2 s"));
  assert(!strcmp(s.line[2], "Fuel type (PID 51): code 1 (gasoline)"));
  assert(!strcmp(s.line[3], "OBD support lists 01-20: yes, 21-40: yes, 41-60: yes"));
  assert(!strcmp(s.line[4], "DME alcohol (not CAN): 0.0% - snapshot"));
  assert(!strcmp(s.line[5], "22 F101: no route"));

  // PID 52 not supported: the engine refuses it, and the list says so.
  r[PidsC] = answer({0x41, 0x40, 0x7E, 0xD0, 0x00, 0x00});
  r[Ethanol] = answer({0x7F, 0x01, 0x12});
  r[DmeAlcohol] = answer({0x62, 0x55, 0x0D});
  summarize(r, false, &s);
  assert(!strcmp(s.line[4], "DME alcohol (not CAN): invalid length"));
  assert(!strcmp(s.line[1], "Ethanol (OBD PID 52): refused by engine (7F 12) - not listed as supported"));

  r[DmeAlcohol] = answer({0x62, 0x55, 0x0D, 0xFF});
  summarize(r, false, &s);
  assert(!strcmp(s.line[4], "DME alcohol (not CAN): no data"));

  // Nothing reached the engine computer.
  Result none[RequestCount];
  for (Result& x : none) x.status = NoRoute;
  summarize(none, false, &s);
  assert(!strcmp(s.line[0], "Route to engine computer: none answered"));
  assert(!strcmp(s.line[3], "OBD support lists 01-20: no route, 21-40: no route, 41-60: no route"));
  for (const auto& line : s.line) assert(strlen(line) < sizeof s.line[0] - 1);

  puts("Engine check model tests passed");
  return 0;
}
