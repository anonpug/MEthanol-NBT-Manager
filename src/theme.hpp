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
enum { Count = 6 };
inline const Accent& choice(unsigned index) {
  static const Accent palette[] = {
    {"orange", "BMW Orange", DefaultAccent}, {"blue", "Electric Blue", 0x00a3ff},
    {"green", "Neon Green", 0x39ff14}, {"ultraviolet", "Ultraviolet", 0xa033ff},
    {"red", "Race Red", 0xff1435}, {"yellow", "Racing Yellow", 0xf2ff00}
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
// The settings file keeps colors, not IDs. Before 1.0.0 the palette was paler:
// a color picked from it becomes the one that took its place.
inline uint32_t from_saved(uint32_t rgb) {
  switch (rgb) {
    case 0x60aaec: return choice(1).rgb;
    case 0x9ee0a3: return choice(2).rgb;
    case 0xc5b5ff: return choice(3).rgb;
    case 0xef7777: return choice(4).rgb;
    default: return rgb;
  }
}
// The same for the Manager setting saved beside it. Its "lavender" and "rose"
// are gone, so Manager now gives the default for them: that is not a new
// choice there, and must not replace the color saved in the app.
inline uint32_t from_saved_manager(uint32_t rgb) {
  return rgb == 0xc5b5ff || rgb == 0xef7777 ? DefaultAccent : from_saved(rgb);
}
} }  // namespace methanol::theme
#endif
