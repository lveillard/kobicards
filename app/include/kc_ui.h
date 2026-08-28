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
  KC_ACTION_RATE_HARD,
  KC_ACTION_RATE_GOOD,
  KC_ACTION_RATE_EASY,
  KC_ACTION_SET_PRE_REVEAL_CONFIDENCE,
  KC_ACTION_PREVIOUS_CARD,
  KC_ACTION_BACK,
  KC_ACTION_UNDO,
  KC_ACTION_SELECT_INPUT,
  KC_ACTION_SELECT_OUTPUT,
  KC_ACTION_SAVE_EDITOR,
  KC_ACTION_CANCEL_EDITOR,
  KC_ACTION_CHANGE_SESSION_LIMIT,
  KC_ACTION_SET_SESSION_MODE,
  KC_ACTION_TOGGLE_INCLUDE_NEW,
  KC_ACTION_TOGGLE_SHUFFLE,
  KC_ACTION_EXIT,
  KC_ACTION_TOGGLE_KEYBOARD,
  KC_ACTION_OPEN_KEYBOARD_LAYOUT,
  KC_ACTION_CLOSE_KEYBOARD_LAYOUT,
  KC_ACTION_SET_KEYBOARD_LAYOUT,
  KC_ACTION_CYCLE_KEYBOARD_PAGE,
  KC_ACTION_INSERT_CODEPOINT,
  KC_ACTION_BACKSPACE,
  KC_ACTION_OPEN_STUDY,
  KC_ACTION_OPEN_DECK_SETTINGS,
  KC_ACTION_RENAME_DECK,
  KC_ACTION_ADD_LAYER,
  KC_ACTION_ADD_GROUP,
  KC_ACTION_ADD_SUBLAYER,
  KC_ACTION_RENAME_LAYER,
  KC_ACTION_CYCLE_LAYER_DEFAULT_MODE,
  KC_ACTION_PAGE_DECK_LAYERS,
  KC_ACTION_OPEN_EXPLORE,
  KC_ACTION_PAGE_EXPLORE,
  KC_ACTION_SEARCH,
  KC_ACTION_CLEAR_SEARCH,
  KC_ACTION_SELECT_CONCEPT,
  KC_ACTION_SELECT_CELL,
  KC_ACTION_EDIT_CELL,
  KC_ACTION_EXIT_SESSION,
  KC_ACTION_CONFIRM,
  KC_ACTION_CANCEL_CONFIRMATION,
  KC_ACTION_EXIT_SESSION_TO_SETUP,
  KC_ACTION_EXIT_SESSION_TO_HOME,
  KC_ACTION_EXIT_SESSION_TO_APP,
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
  KC_ACTION_OPEN_FULL_CARD,
  KC_ACTION_OPEN_CARD_EDITOR,
  KC_ACTION_SAVE_CARD_EDITOR,
  KC_ACTION_TOGGLE_CELL_VISIBLE,
  KC_ACTION_PAGE_STACK,
  KC_ACTION_PAGE_CARD_EDITOR,
  KC_ACTION_OPEN_TEXT_READER,
  KC_ACTION_PAGE_TEXT,
  KC_ACTION_OPEN_ATTEMPT_KEYBOARD,
  KC_ACTION_USE_ATTEMPT_PEN,
  KC_ACTION_CLEAR_ATTEMPT,
  KC_ACTION_UNDO_INK,
  KC_ACTION_USE_ATTEMPT_TEXT,
  KC_ACTION_OPEN_LAYER_PICKER,
  KC_ACTION_PAGE_LAYER_PICKER,
  KC_ACTION_PLACE_TEXT,
  KC_ACTION_TOGGLE_TEXT_ALIGNMENT,
  KC_ACTION_CYCLE_EDITOR_MODE,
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
  KcControl control;
  int down_x;
  int down_y;
  bool active;
} KcPressTracker;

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
bool kc_ui_render_ink_canvas(const KcApp *app, uint32_t *pixels, int stride,
                             KcRect *dirty);
const KcControl *kc_ui_hit_test(const KcUiFrame *frame, int x, int y);
void kc_ui_press_begin(const KcUiFrame *frame, int x, int y,
                       KcPressTracker *tracker);
const KcControl *kc_ui_press_end(const KcUiFrame *frame, int x, int y,
                                KcPressTracker *tracker);
void kc_ui_press_cancel(KcPressTracker *tracker);
KcResult kc_ui_activate(KcApp *app, const KcControl *control, int64_t now_ms,
                        int study_day);
KcRefreshRequest kc_ui_refresh_after(const KcApp *app, KcScreen previous,
                                     KcAction action);

#endif
