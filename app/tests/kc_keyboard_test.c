#include "kc_keyboard.h"

#include <stdio.h>

#define CHECK(condition)                                                       \
  do {                                                                         \
    if (!(condition)) {                                                        \
      fprintf(stderr, "CHECK failed %s:%d: %s\n", __FILE__, __LINE__,          \
              #condition);                                                     \
      return 1;                                                                \
    }                                                                          \
  } while (0)

int main(void) {
  CHECK(!kc_keyboard_layout(-1));
  CHECK(!kc_keyboard_layout(KC_KEYBOARD_LAYOUT_COUNT));
  CHECK(kc_keyboard_page_count(KC_KEYBOARD_LATIN) == 3);
  CHECK(kc_keyboard_page_count(KC_KEYBOARD_GREEK) == 3);
  CHECK(kc_keyboard_page_count(KC_KEYBOARD_HIRAGANA) == 4);
  CHECK(kc_keyboard_page_count(KC_KEYBOARD_KATAKANA) == 4);

  for (int layout = 0; layout < KC_KEYBOARD_LAYOUT_COUNT; ++layout) {
    const KcKeyboardLayout *layout_data = kc_keyboard_layout(layout);
    CHECK(layout_data && layout_data->label && layout_data->language);
    for (size_t page = 0; page < layout_data->page_count; ++page) {
      const KcKeyboardPage *page_data = kc_keyboard_page(layout, (int)page);
      CHECK(page_data && page_data->label);
      for (size_t key = 0; key < KC_KEYBOARD_KEY_COUNT; ++key) {
        CHECK(kc_keyboard_codepoint(layout, (int)page, false, key) > 0);
        if (page_data->shiftable)
          CHECK(kc_keyboard_codepoint(layout, (int)page, true, key) > 0);
      }
    }
  }

  CHECK(kc_keyboard_codepoint(KC_KEYBOARD_LATIN, 0, false, 19) == 0x00f1);
  CHECK(kc_keyboard_codepoint(KC_KEYBOARD_LATIN, 0, true, 19) == 0x00d1);
  CHECK(kc_keyboard_codepoint(KC_KEYBOARD_GREEK, 1, false, 8) == 0x0390);
  CHECK(kc_keyboard_codepoint(KC_KEYBOARD_HIRAGANA, 2, false, 25) == 0x3094);
  CHECK(kc_keyboard_codepoint(KC_KEYBOARD_KATAKANA, 1, false, 28) == 0x30c3);
  CHECK(!kc_keyboard_codepoint(KC_KEYBOARD_LATIN, 99, false, 0));
  CHECK(!kc_keyboard_codepoint(KC_KEYBOARD_LATIN, 0, false,
                               KC_KEYBOARD_KEY_COUNT));
  return 0;
}
