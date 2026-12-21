// SPDX-License-Identifier: MPL-2.0
// MEthanol's page in the NBT Manager phone app (capability `companion`): the
// readings and recipes the dashboard shows, as text and bars. Read only: it
// has no button, toggle or choice, so the phone can't change a plan. The text
// is FuelMenu::phone_page()'s; app_ui.hpp publishes it.
#ifndef METHANOL_PHONE_PAGE_HPP
#define METHANOL_PHONE_PAGE_HPP
#include <stdarg.h>
#include <stdio.h>

namespace methanol {

struct PhonePage {
  enum class Kind { Title, Text, Bar };
  // NBT Manager's limits: 32 widgets of up to 120 bytes of text each.
  enum { Max = 24, TextBytes = 121 };
  struct Row {
    Kind kind;
    unsigned percent;  // Bar only, 0-100
    char text[TextBytes];
  };
  Row rows[Max];
  unsigned count = 0;

  void title(const char* format, ...) __attribute__((format(printf, 2, 3))) {
    va_list args;
    va_start(args, format);
    add(Kind::Title, 0, format, args);
    va_end(args);
  }
  void text(const char* format, ...) __attribute__((format(printf, 2, 3))) {
    va_list args;
    va_start(args, format);
    add(Kind::Text, 0, format, args);
    va_end(args);
  }
  void bar(double percent, const char* format, ...) __attribute__((format(printf, 3, 4))) {
    va_list args;
    va_start(args, format);
    add(Kind::Bar, percent >= 100 ? 100u : percent > 0 ? unsigned(percent + .5) : 0u, format, args);
    va_end(args);
  }

 private:
  void add(Kind kind, unsigned percent, const char* format, va_list args) {
    if (count >= Max) return;
    Row& r = rows[count++];
    r.kind = kind;
    r.percent = percent;
    vsnprintf(r.text, sizeof r.text, format, args);
  }
};

}  // namespace methanol
#endif
