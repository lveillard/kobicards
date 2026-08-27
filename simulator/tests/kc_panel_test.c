#include "kc_panel.h"

#include <stdio.h>

#define CHECK(condition)                                                       \
  do {                                                                         \
    if (!(condition)) {                                                        \
      fprintf(stderr, "CHECK failed at %s:%d: %s\n", __FILE__, __LINE__,       \
              #condition);                                                     \
      return 1;                                                                \
    }                                                                          \
  } while (0)

int main(void) {
  KcPanel panel;
  CHECK(kc_panel_init(&panel, 64, 80));

  kc_panel_begin_event(&panel);
  panel.desired[10 * 64 + 10] = 0xffffffffU;
  KcRefreshRequest exact = {{8, 8, 8, 8}, KC_REFRESH_PARTIAL, false, false};
  CHECK(kc_panel_present(&panel, &exact));
  CHECK(kc_panel_end_event(&panel));
  CHECK(panel.visible[10 * 64 + 10] == 0xffffffffU);

  kc_panel_begin_event(&panel);
  panel.desired[50 * 64 + 50] = 0xff00ff00U;
  KcRefreshRequest wrong = {{0, 0, 16, 16}, KC_REFRESH_PARTIAL, false, false};
  CHECK(kc_panel_present(&panel, &wrong));
  CHECK(!kc_panel_end_event(&panel));
  CHECK(panel.missed_pixels.x == 50 && panel.missed_pixels.y == 50);

  kc_panel_destroy(&panel);
  puts("kc_panel_test: ok");
  return 0;
}
