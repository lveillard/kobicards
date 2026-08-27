#ifndef KC_APP_H
#define KC_APP_H

#include "kc_db.h"
#include "kc_scheduler.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define KC_APP_PAGE 8
#define KC_APP_LAYERS 32
#define KC_APP_SESSION 30

typedef enum {
  KC_SCREEN_DECKS,
  KC_SCREEN_PROFILES,
  KC_SCREEN_SESSION_SETUP,
  KC_SCREEN_REVIEW_QUESTION,
  KC_SCREEN_REVIEW_ANSWER,
  KC_SCREEN_SESSION_DONE,
  KC_SCREEN_ERROR,
} KcScreen;

typedef struct {
  KcDb *db;
  KcScreen screen;
  char error[256];
  KcDeckRow decks[KC_APP_PAGE];
  size_t deck_count;
  int64_t deck_id;
  KcProfileRow profiles[KC_APP_PAGE];
  size_t profile_count;
  int64_t profile_id;
  KcLayerRow inputs[KC_APP_LAYERS];
  size_t input_count;
  KcLayerRow outputs[KC_APP_LAYERS];
  size_t output_count;
  KcConceptRow queue[KC_APP_SESSION];
  size_t queue_count;
  size_t queue_index;
  KcCellRow cells[KC_APP_LAYERS];
  size_t cell_count;
  int session_limit;
  bool include_new;
  int answered;
  int remembered;
  int64_t shown_at_ms;
  int64_t last_operation_id;
  KcRating last_rating;
  bool has_last_rating;
} KcApp;

KcResult kc_app_open(KcApp *app, KcDb *db);
KcResult kc_app_select_deck(KcApp *app, int64_t deck_id);
KcResult kc_app_select_profile(KcApp *app, int64_t profile_id);
KcResult kc_app_start_review(KcApp *app, int64_t now_ms, int limit,
                             bool include_new);
void kc_app_reveal(KcApp *app);
KcResult kc_app_rate(KcApp *app, KcRating rating, int64_t now_ms,
                     int study_day);
KcResult kc_app_undo(KcApp *app, int64_t now_ms);
void kc_app_back(KcApp *app);

#endif
