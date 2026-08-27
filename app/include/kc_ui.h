#ifndef KC_UI_H
#define KC_UI_H

#include "kc_app.h"
#include "kc_platform.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define KC_UI_CONTROLS 128

typedef enum {
  KC_ACTION_NONE,
  KC_ACTION_SELECT_DECK,
  KC_ACTION_SELECT_PROFILE,
  KC_ACTION_START_REVIEW,
  KC_ACTION_REVEAL,
  KC_ACTION_RATE_FORGOT,
  KC_ACTION_RATE_EFFORT,
  KC_ACTION_RATE_INSTANT,
  KC_ACTION_BACK,
  KC_ACTION_UNDO,
  KC_ACTION_SELECT_INPUT,
  KC_ACTION_SELECT_OUTPUT,
  KC_ACTION_EDIT_LAYER,
  KC_ACTION_SAVE_EDITOR,
  KC_ACTION_CANCEL_EDITOR,
  KC_ACTION_SET_INK_TOOL,
  KC_ACTION_SET_INK_STYLE,
  KC_ACTION_SET_INK_PRESSURE,
  KC_ACTION_SET_INK_COLOR,
  KC_ACTION_CHANGE_BRUSH_SIZE,
  KC_ACTION_CHANGE_SESSION_LIMIT,
  KC_ACTION_TOGGLE_INCLUDE_NEW,
  KC_ACTION_TOGGLE_SHUFFLE,
  KC_ACTION_EXIT,
  KC_ACTION_TOGGLE_KEYBOARD,
  KC_ACTION_CYCLE_KEYBOARD,
  KC_ACTION_INSERT_CODEPOINT,
  KC_ACTION_BACKSPACE,
  KC_ACTION_OPEN_STUDY,
  KC_ACTION_OPEN_EXPLORE,
  KC_ACTION_PAGE_EXPLORE,
  KC_ACTION_SELECT_CONCEPT,
  KC_ACTION_SELECT_CELL,
  KC_ACTION_EDIT_CELL,
  KC_ACTION_EXIT_SESSION,
  KC_ACTION_TOGGLE_KEYBOARD_SHIFT,
  KC_ACTION_NEW_DECK,
  KC_ACTION_NEW_CONCEPT,
  KC_ACTION_NEW_PROFILE,
  KC_ACTION_SUBMIT_NAME,
  KC_ACTION_TOGGLE_PROFILE_INPUT,
  KC_ACTION_TOGGLE_PROFILE_OUTPUT,
  KC_ACTION_SAVE_PROFILE,
  KC_ACTION_PAGE_DECKS,
  KC_ACTION_PAGE_BUILDER,
  KC_ACTION_PAGE_PROFILES,
  KC_ACTION_EDIT_PROFILE,
  KC_ACTION_TOGGLE_CARD_LAYOUT,
} KcAction;

typedef struct {
  char id[64];
  KcRect rect;
  KcAction action;
  int64_t value;
} KcControl;

typedef struct {
  KcControl controls[KC_UI_CONTROLS];
  size_t control_count;
  KcRefreshRequest refresh;
} KcUiFrame;

typedef struct {
  unsigned char *primary_data;
  size_t primary_size;
  unsigned char *fallback_data;
  size_t fallback_size;
  void *primary_info;
  void *fallback_info;
} KcFonts;

bool kc_fonts_load(KcFonts *fonts, const char *primary_path,
                   const char *fallback_path);
void kc_fonts_destroy(KcFonts *fonts);
bool kc_ui_render(const KcApp *app, uint32_t *pixels, int stride,
                  KcFonts *fonts, KcUiFrame *frame);
bool kc_ui_render_live_ink(const KcApp *app, uint32_t *pixels, int stride,
                           KcRect *dirty);
const KcControl *kc_ui_hit_test(const KcUiFrame *frame, int x, int y);
KcResult kc_ui_activate(KcApp *app, const KcControl *control, int64_t now_ms,
                        int study_day);

#endif
