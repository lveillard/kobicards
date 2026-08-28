#ifndef KC_KEYBOARD_H
#define KC_KEYBOARD_H

#include <stdbool.h>
#include <stddef.h>

#define KC_KEYBOARD_KEY_COUNT 30
#define KC_KEYBOARD_LAYOUT_COUNT 4

typedef enum {
  KC_KEYBOARD_LATIN,
  KC_KEYBOARD_GREEK,
  KC_KEYBOARD_HIRAGANA,
  KC_KEYBOARD_KATAKANA,
} KcKeyboardLayoutId;

typedef struct {
  const char *label;
  bool shiftable;
  int normal[KC_KEYBOARD_KEY_COUNT];
  int shifted[KC_KEYBOARD_KEY_COUNT];
} KcKeyboardPage;

typedef struct {
  const char *label;
  const char *language;
  const KcKeyboardPage *const *pages;
  size_t page_count;
} KcKeyboardLayout;

const KcKeyboardLayout *kc_keyboard_layout(int layout);
const KcKeyboardPage *kc_keyboard_page(int layout, int page);
size_t kc_keyboard_page_count(int layout);
int kc_keyboard_codepoint(int layout, int page, bool shifted, size_t key);

#endif
