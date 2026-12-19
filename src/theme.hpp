// SPDX-License-Identifier: MPL-2.0
#ifndef METHANOL_THEME_HPP
#define METHANOL_THEME_HPP
#include <stdint.h>
#include <string.h>

namespace methanol { namespace theme {
// IDs are stable Manager setting values. Labels are presentation only.
// BMW Orange, the original MEthanol default (see CREDITS.md).
constexpr uint32_t DefaultAccent = 0xff5500;
struct Accent { const char* id; const char* label; uint32_t rgb; };
enum { Count = 5 };
inline const Accent& choice(unsigned index) {
  static const Accent palette[] = {
    {"orange", "BMW Orange", DefaultAccent}, {"blue", "Blue", 0x60aaec},
    {"green", "Green", 0x9ee0a3}, {"lavender", "Lavender", 0xc5b5ff},
    {"rose", "Rose", 0xef7777}
  };
  static_assert(sizeof(palette) / sizeof(*palette) == Count, "palette count mismatch");
  return palette[index < Count ? index : 0];
}
inline uint32_t from_id(const char* id) {
  if (id) for (unsigned i = 0; i < Count; ++i) {
    const Accent& a = choice(i);
    if (!strcmp(a.id, id)) return a.rgb;
  }
  return DefaultAccent;
}
} }  // namespace methanol::theme
#endif
