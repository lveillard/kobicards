#ifndef KC_APP_H
#define KC_APP_H

#include "kc_db.h"
#include "kc_ink.h"
#include "kc_platform.h"
#include "kc_scheduler.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define KC_APP_PAGE 8
#define KC_DECK_PAGE 6
#define KC_PROFILE_PAGE 7
#define KC_APP_LAYERS 32
#define KC_APP_SESSION 30
#define KC_ATTEMPT_X 52
#define KC_ATTEMPT_Y 940
#define KC_ATTEMPT_WIDTH 1160
#define KC_ATTEMPT_HEIGHT 400
#define KC_EDITOR_X 52
#define KC_EDITOR_Y 670
#define KC_EDITOR_WIDTH 1160
#define KC_EDITOR_HEIGHT 670

typedef enum {
  KC_SCREEN_DECKS,
  KC_SCREEN_DECK_HOME,
  KC_SCREEN_PROFILES,
  KC_SCREEN_EXPLORE_LIST,
  KC_SCREEN_EXPLORE_CARD,
  KC_SCREEN_NAME_ENTRY,
  KC_SCREEN_PROFILE_BUILDER,
  KC_SCREEN_SESSION_SETUP,
  KC_SCREEN_REVIEW_QUESTION,
  KC_SCREEN_REVIEW_ANSWER,
  KC_SCREEN_SESSION_DONE,
  KC_SCREEN_EDITOR,
  KC_SCREEN_ERROR,
} KcScreen;

typedef enum {
  KC_CREATE_DECK,
  KC_CREATE_CONCEPT,
  KC_CREATE_PROFILE,
} KcCreateKind;

typedef struct {
  KcDb *db;
  KcScreen screen;
  char error[256];
  KcDeckRow decks[KC_APP_PAGE];
  size_t deck_count;
  int deck_offset;
  bool deck_has_next;
  int64_t deck_id;
  char deck_title[KC_LABEL_CAP];
  KcConceptRow explore_concepts[KC_APP_PAGE];
  size_t explore_count;
  int explore_offset;
  bool explore_has_next;
  int64_t explore_concept_id;
  bool explore_stacked;
  size_t active_cell;
  KcProfileRow profiles[KC_APP_PAGE];
  size_t profile_count;
  int profile_offset;
  bool profile_has_next;
  int64_t profile_id;
  KcLayerRow inputs[KC_APP_LAYERS];
  size_t input_count;
  KcLayerRow outputs[KC_APP_LAYERS];
  size_t output_count;
  KcConceptRow queue[KC_APP_SESSION];
  size_t queue_count;
  size_t queue_index;
  KcCellRow cells[KC_APP_LAYERS];
  KcInkDocument cell_ink[KC_APP_LAYERS];
  size_t cell_count;
  int session_limit;
  bool include_new;
  bool shuffle;
  bool quit_requested;
  int answered;
  int remembered;
  int64_t shown_at_ms;
  int64_t last_operation_id;
  KcRating last_rating;
  bool has_last_rating;
  size_t active_input;
  size_t active_output;
  KcInkDocument attempts[KC_APP_LAYERS];
  bool attempt_pointer_active;
  uint64_t attempt_started_ms;
  uint16_t brush_size;
  int ink_tool;
  int pressure_mode;
  uint8_t ink_style;
  uint8_t ink_color_index;
  uint32_t ink_color;
  KcRating pending_ratings[KC_APP_LAYERS];
  size_t rated_output_count;
  KcInkDocument editor_ink;
  char editor_text[KC_TEXT_CAP];
  int64_t editor_layer_id;
  KcLayerCapability editor_capability;
  int64_t editor_concept_id;
  bool editor_visible;
  int editor_sort_key;
  KcScreen editor_return_screen;
  bool editor_pointer_active;
  uint64_t editor_started_ms;
  bool keyboard_visible;
  int keyboard_layout;
  bool keyboard_shift;
  KcCreateKind create_kind;
  KcScreen create_return_screen;
  char create_text[KC_LABEL_CAP];
  KcLayerRow builder_layers[KC_APP_LAYERS];
  size_t builder_layer_count;
  bool builder_inputs[KC_APP_LAYERS];
  bool builder_outputs[KC_APP_LAYERS];
  int builder_offset;
  bool builder_editing;
  int64_t builder_profile_id;
} KcApp;

KcResult kc_app_open(KcApp *app, KcDb *db);
void kc_app_close(KcApp *app);
KcResult kc_app_select_deck(KcApp *app, int64_t deck_id);
KcResult kc_app_page_decks(KcApp *app, int direction);
KcResult kc_app_open_study(KcApp *app);
KcResult kc_app_page_profiles(KcApp *app, int direction);
KcResult kc_app_open_explore(KcApp *app);
KcResult kc_app_page_explore(KcApp *app, int direction);
KcResult kc_app_select_explore_concept(KcApp *app, int64_t concept_id);
void kc_app_select_cell(KcApp *app, size_t index);
KcResult kc_app_toggle_explore_layout(KcApp *app);
void kc_app_exit_session(KcApp *app);
KcResult kc_app_select_profile(KcApp *app, int64_t profile_id);
KcResult kc_app_start_review(KcApp *app, int64_t now_ms, int limit,
                             bool include_new);
void kc_app_reveal(KcApp *app);
KcResult kc_app_rate(KcApp *app, KcRating rating, int64_t now_ms,
                     int study_day);
KcResult kc_app_undo(KcApp *app, int64_t now_ms);
void kc_app_back(KcApp *app);
void kc_app_select_input(KcApp *app, size_t index);
void kc_app_select_output(KcApp *app, size_t index);
bool kc_app_handle_attempt_pointer(KcApp *app, const KcPointerEvent *event,
                                   KcRect *dirty);
KcResult kc_app_open_editor(KcApp *app, int64_t layer_id);
KcResult kc_app_save_editor(KcApp *app);
void kc_app_cancel_editor(KcApp *app);
bool kc_app_handle_editor_pointer(KcApp *app, const KcPointerEvent *event,
                                  KcRect *dirty);
bool kc_app_editor_insert_text(KcApp *app, const char *utf8);
bool kc_app_editor_backspace(KcApp *app);
void kc_app_toggle_keyboard(KcApp *app);
void kc_app_cycle_keyboard_layout(KcApp *app);
void kc_app_toggle_keyboard_shift(KcApp *app);
KcResult kc_app_begin_create(KcApp *app, KcCreateKind kind);
KcResult kc_app_submit_name(KcApp *app, int64_t now_ms);
void kc_app_toggle_builder_layer(KcApp *app, size_t index, bool output);
KcResult kc_app_save_profile(KcApp *app, int64_t now_ms);
KcResult kc_app_edit_profile(KcApp *app);
KcResult kc_app_set_ink_tool(KcApp *app, int tool, int64_t now_ms);
KcResult kc_app_set_ink_style(KcApp *app, int style, int64_t now_ms);
KcResult kc_app_set_ink_pressure(KcApp *app, int mode, int64_t now_ms);
KcResult kc_app_set_ink_color(KcApp *app, int color, int64_t now_ms);
KcResult kc_app_change_brush_size(KcApp *app, int delta, int64_t now_ms);
void kc_app_change_session_limit(KcApp *app, int delta);
void kc_app_toggle_include_new(KcApp *app);
void kc_app_toggle_shuffle(KcApp *app);
size_t kc_app_ink_palette_count(void);
uint32_t kc_app_ink_palette_color(size_t index);

#endif
