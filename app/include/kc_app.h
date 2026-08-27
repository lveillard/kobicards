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
#define KC_ATTEMPT_Y 740
#define KC_ATTEMPT_WIDTH 990
#define KC_ATTEMPT_HEIGHT 620
#define KC_EDITOR_X 52
#define KC_EDITOR_Y 470
#define KC_EDITOR_WIDTH 1160
#define KC_EDITOR_HEIGHT 890

typedef enum {
  KC_SCREEN_DECKS,
  KC_SCREEN_DECK_HOME,
  KC_SCREEN_DECK_SETTINGS,
  KC_SCREEN_PROFILES,
  KC_SCREEN_EXPLORE_LIST,
  KC_SCREEN_EXPLORE_CARD,
  KC_SCREEN_CARD_LAYOUT,
  KC_SCREEN_TEXT_READER,
  KC_SCREEN_NAME_ENTRY,
  KC_SCREEN_PROFILE_BUILDER,
  KC_SCREEN_SESSION_SETUP,
  KC_SCREEN_REVIEW_QUESTION,
  KC_SCREEN_REVIEW_ANSWER,
  KC_SCREEN_SESSION_DONE,
  KC_SCREEN_EDITOR,
  KC_SCREEN_ATTEMPT_KEYBOARD,
  KC_SCREEN_INK_SETTINGS,
  KC_SCREEN_LAYER_PICKER,
  KC_SCREEN_CONFIRM,
  KC_SCREEN_ERROR,
} KcScreen;

typedef enum {
  KC_NAME_NEW_DECK,
  KC_NAME_NEW_CONCEPT,
  KC_NAME_NEW_PROFILE,
  KC_NAME_RENAME_DECK,
  KC_NAME_ADD_LAYER,
  KC_NAME_RENAME_LAYER,
  KC_NAME_SEARCH,
} KcNameTask;

typedef enum {
  KC_SESSION_REVIEW,
  KC_SESSION_PRACTICE,
  KC_SESSION_EXAM,
} KcSessionMode;

typedef enum {
  KC_CONFIRM_NONE,
  KC_CONFIRM_EXIT_SESSION,
  KC_CONFIRM_EXIT_APP,
} KcConfirmation;

typedef enum {
  KC_LAYER_TARGET_INPUT,
  KC_LAYER_TARGET_OUTPUT,
  KC_LAYER_TARGET_CELL,
} KcLayerTarget;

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
  char explore_query[KC_LABEL_CAP];
  int64_t explore_concept_id;
  bool explore_stacked;
  int stack_offset;
  int card_layout_offset;
  KcScreen text_reader_return_screen;
  int64_t text_reader_layer_id;
  int text_reader_page;
  size_t active_cell;
  KcProfileRow profiles[KC_APP_PAGE];
  size_t profile_count;
  int profile_offset;
  bool profile_has_next;
  KcLayerRow deck_layers[KC_APP_LAYERS];
  size_t deck_layer_count;
  int deck_layer_offset;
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
  KcSessionMode session_mode;
  bool include_new;
  bool shuffle;
  bool quit_requested;
  KcConfirmation confirmation;
  KcScreen confirmation_return_screen;
  int answered;
  int remembered;
  int64_t shown_at_ms;
  int64_t last_operation_id;
  KcRating last_rating;
  bool has_last_rating;
  size_t active_input;
  size_t active_output;
  KcInkDocument attempts[KC_APP_LAYERS];
  uint8_t attempt_modes[KC_APP_LAYERS];
  char attempt_text[KC_APP_LAYERS][384];
  bool attempt_pointer_active;
  uint64_t attempt_started_ms;
  uint16_t brush_size;
  int ink_tool;
  int pressure_mode;
  uint8_t ink_style;
  uint8_t ink_color_index;
  uint32_t ink_color;
  KcRating pending_ratings[KC_APP_LAYERS];
  bool output_rated[KC_APP_LAYERS];
  size_t rated_output_count;
  KcInkDocument editor_ink;
  char editor_text[KC_TEXT_CAP];
  int64_t editor_layer_id;
  KcEditorMode editor_mode;
  int64_t editor_concept_id;
  bool editor_visible;
  int editor_sort_key;
  int editor_text_x;
  int editor_text_y;
  bool editor_text_centered;
  bool editor_positioning_text;
  bool editor_pointer_is_text;
  KcScreen editor_return_screen;
  KcScreen ink_settings_return_screen;
  KcScreen layer_picker_return_screen;
  KcLayerTarget layer_picker_target;
  int layer_picker_offset;
  bool editor_pointer_active;
  uint64_t editor_started_ms;
  bool keyboard_visible;
  int keyboard_layout;
  bool keyboard_shift;
  KcNameTask name_task;
  KcScreen name_return_screen;
  int64_t name_target_layer_id;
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
KcResult kc_app_open_deck_settings(KcApp *app);
KcResult kc_app_cycle_layer_default_mode(KcApp *app, size_t index);
KcResult kc_app_page_profiles(KcApp *app, int direction);
KcResult kc_app_open_explore(KcApp *app);
KcResult kc_app_clear_search(KcApp *app);
KcResult kc_app_page_explore(KcApp *app, int direction);
KcResult kc_app_select_explore_concept(KcApp *app, int64_t concept_id);
void kc_app_select_cell(KcApp *app, size_t index);
KcResult kc_app_toggle_explore_layout(KcApp *app);
KcResult kc_app_open_card_layout(KcApp *app);
KcResult kc_app_toggle_cell_visible(KcApp *app, size_t index);
void kc_app_page_stack(KcApp *app, int direction);
KcResult kc_app_open_text_reader(KcApp *app, int64_t layer_id);
void kc_app_page_text(KcApp *app, int direction);
void kc_app_exit_session(KcApp *app);
void kc_app_request_confirmation(KcApp *app, KcConfirmation confirmation);
void kc_app_cancel_confirmation(KcApp *app);
void kc_app_confirm(KcApp *app);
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
void kc_app_finish_pointer(KcApp *app);
bool kc_app_editor_insert_text(KcApp *app, const char *utf8);
bool kc_app_editor_backspace(KcApp *app);
void kc_app_place_editor_text(KcApp *app);
void kc_app_toggle_editor_text_alignment(KcApp *app);
void kc_app_cycle_editor_mode(KcApp *app);
void kc_app_set_attempt_mode(KcApp *app, int mode);
void kc_app_clear_attempt(KcApp *app);
bool kc_app_undo_ink(KcApp *app);
void kc_app_close_attempt_keyboard(KcApp *app);
KcResult kc_app_open_ink_settings(KcApp *app);
void kc_app_close_ink_settings(KcApp *app);
void kc_app_open_layer_picker(KcApp *app, KcLayerTarget target);
void kc_app_close_layer_picker(KcApp *app);
void kc_app_toggle_keyboard(KcApp *app);
void kc_app_cycle_keyboard_layout(KcApp *app);
void kc_app_toggle_keyboard_shift(KcApp *app);
KcResult kc_app_begin_name_task(KcApp *app, KcNameTask task,
                                int64_t target_layer_id);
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
void kc_app_set_session_mode(KcApp *app, KcSessionMode mode);
void kc_app_toggle_include_new(KcApp *app);
void kc_app_toggle_shuffle(KcApp *app);
size_t kc_app_ink_palette_count(void);
uint32_t kc_app_ink_palette_color(size_t index);

#endif
