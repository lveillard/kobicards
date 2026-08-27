#ifndef KC_UI_H
#define KC_UI_H

#include "kc_app.h"
#include "kc_platform.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define KC_UI_CONTROLS 48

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
const KcControl *kc_ui_hit_test(const KcUiFrame *frame, int x, int y);
KcResult kc_ui_activate(KcApp *app, const KcControl *control, int64_t now_ms,
                        int study_day);

#endif
