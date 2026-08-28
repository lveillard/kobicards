#include "kc_app.h"
#include "kc_keyboard.h"
#include "sqlite3.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition)                                                       \
  do {                                                                         \
    if (!(condition)) {                                                        \
      fprintf(stderr, "CHECK failed at %s:%d: %s\n", __FILE__, __LINE__,       \
              #condition);                                                     \
      return 1;                                                                \
    }                                                                          \
  } while (0)

static KcResult put_text(KcDb *db, int64_t deck, int64_t concept,
                         int64_t layer, const char *text, int sort_key,
                         KcEditorMode editor_mode) {
  KcCellWrite cell = {.plain_text = text,
                      .visible = true,
                      .sort_key = sort_key,
                      .text_x = 500,
                      .text_y = 400,
                      .text_centered = true,
                      .editor_mode = editor_mode};
  return kc_db_put_cell(db, deck, concept, layer, &cell);
}

int main(void) {
  KcDb db;
  CHECK(kc_db_open(&db, ":memory:", true) == KC_OK);
  CHECK(kc_db_create_schema(&db) == KC_OK);
  int64_t deck, prompt, answer, explanation, concept, profile;
  CHECK(kc_db_create_deck(&db, "demo", "Demo", &deck) == KC_OK);
  CHECK(kc_db_create_layer(&db, deck, "prompt", "Prompt", 0, true,
                           KC_EDITOR_TEXT, 100,
                           &prompt) == KC_OK);
  CHECK(kc_db_create_layer(&db, deck, "answer", "Answer", 0, true,
                           KC_EDITOR_TEXT, 200,
                           &answer) == KC_OK);
  CHECK(kc_db_create_layer(&db, deck, "explanation", "Explanation", 0, true,
                           KC_EDITOR_MIXED, 300, &explanation) == KC_OK);
  CHECK(kc_db_create_concept(&db, deck, "one", "one", "concept", 1, &concept) ==
        KC_OK);
  CHECK(put_text(&db, deck, concept, prompt, "One?", 100, KC_EDITOR_TEXT) ==
        KC_OK);
  CHECK(put_text(&db, deck, concept, answer, "One!", 200, KC_EDITOR_TEXT) ==
        KC_OK);
  CHECK(put_text(&db, deck, concept, explanation, "The first integer.", 300,
                 KC_EDITOR_MIXED) == KC_OK);
  CHECK(kc_db_create_profile(&db, deck, "forward", "Forward", 100, &profile) ==
        KC_OK);
  CHECK(kc_db_add_profile_layer(&db, deck, profile, "input", prompt, 100) ==
        KC_OK);
  CHECK(kc_db_add_profile_layer(&db, deck, profile, "output", answer, 100) ==
        KC_OK);
  CHECK(kc_db_add_profile_layer(&db, deck, profile, "output", explanation,
                                200) == KC_OK);

  KcApp app;
  CHECK(kc_app_open(&app, &db) == KC_OK && app.screen == KC_SCREEN_DECKS);
  CHECK(kc_app_select_deck(&app, deck) == KC_OK &&
        app.screen == KC_SCREEN_DECK_HOME);
  CHECK(kc_app_open_explore(&app) == KC_OK && app.explore_count == 1);
  CHECK(kc_app_begin_name_task(&app, KC_NAME_SEARCH, 0) == KC_OK);
  CHECK(kc_app_editor_insert_text(&app, "integer"));
  CHECK(kc_app_submit_name(&app, 999999) == KC_OK && app.explore_count == 1);
  CHECK(kc_app_clear_search(&app) == KC_OK && !app.explore_query[0]);
  CHECK(kc_app_select_explore_concept(&app, concept) == KC_OK &&
        app.screen == KC_SCREEN_CARD_VIEW);
  CHECK(kc_app_open_editor(&app, prompt) == KC_OK);
  kc_app_cancel_editor(&app);
  CHECK(app.screen == KC_SCREEN_CARD_VIEW);
  kc_app_back(&app);
  kc_app_back(&app);
  CHECK(app.screen == KC_SCREEN_DECK_HOME);
  CHECK(kc_app_open_study(&app) == KC_OK && app.screen == KC_SCREEN_PROFILES);
  CHECK(kc_app_select_profile(&app, profile) == KC_OK &&
        app.screen == KC_SCREEN_SESSION_SETUP);
  CHECK(kc_app_start_review(&app, 1000000, 10, true) == KC_OK);
  CHECK(app.screen == KC_SCREEN_REVIEW_QUESTION && app.queue_count == 1);
  kc_app_open_attempt_keyboard(&app);
  CHECK(app.screen == KC_SCREEN_ATTEMPT_KEYBOARD);
  kc_app_set_keyboard_layout(&app, KC_KEYBOARD_HIRAGANA);
  CHECK(app.keyboard_layout == KC_KEYBOARD_HIRAGANA &&
        kc_keyboard_page_count(app.keyboard_layout) == 4);
  kc_app_cycle_keyboard_page(&app);
  CHECK(app.keyboard_page == 1 &&
        kc_keyboard_codepoint(app.keyboard_layout, app.keyboard_page, false,
                              0) == 0x307e);
  CHECK(kc_app_editor_insert_text(&app, "typed recall"));
  kc_app_close_attempt_keyboard(&app);
  CHECK(app.screen == KC_SCREEN_REVIEW_QUESTION &&
        !strcmp(app.attempt_text[0], "typed recall"));
  CHECK(app.screen == KC_SCREEN_REVIEW_QUESTION);
  KcRect dirty;
  KcPointerEvent down = {KC_POINTER_DOWN, KC_POINTER_PEN, 100, 1000,
                         20000,           1000010};
  KcPointerEvent move = {KC_POINTER_MOVE, KC_POINTER_PEN, 140, 1020,
                         40000,           1000020};
  KcPointerEvent up = {KC_POINTER_UP, KC_POINTER_PEN, 160, 1040, 30000,
                       1000030};
  CHECK(kc_app_handle_attempt_pointer(&app, &down, &dirty));
  CHECK(kc_app_handle_attempt_pointer(&app, &move, &dirty));
  CHECK(kc_app_handle_attempt_pointer(&app, &up, &dirty));
  CHECK(kc_ink_has_content(&app.attempts[0]));
  kc_app_set_pre_reveal_confidence(&app, 2);
  kc_app_reveal(&app);
  CHECK(app.screen == KC_SCREEN_REVIEW_ANSWER);
  CHECK(kc_app_open_editor(&app, explanation) == KC_OK);
  CHECK(kc_app_editor_insert_text(&app, " Updated."));
  kc_app_toggle_editor_text_alignment(&app);
  kc_app_place_editor_text(&app);
  KcPointerEvent place_down = {KC_POINTER_DOWN, KC_POINTER_FINGER, 300, 900,
                               0,               1000080};
  KcPointerEvent place_up = {KC_POINTER_UP, KC_POINTER_FINGER, 320, 920,
                             0,             1000090};
  CHECK(kc_app_handle_editor_pointer(&app, &place_down, &dirty));
  CHECK(kc_app_handle_editor_pointer(&app, &place_up, &dirty));
  CHECK(!app.editor_positioning_text && !app.editor_text_centered);
  KcPointerEvent editor_down = {KC_POINTER_DOWN, KC_POINTER_PEN, 100, 800,
                                30000,           1000100};
  KcPointerEvent editor_up = {KC_POINTER_UP, KC_POINTER_PEN, 180,
                              850,           30000,          1000120};
  CHECK(kc_app_handle_editor_pointer(&app, &editor_down, &dirty));
  CHECK(kc_app_handle_editor_pointer(&app, &editor_up, &dirty));
  CHECK(kc_app_save_editor(&app) == KC_OK);
  CHECK(app.screen == KC_SCREEN_REVIEW_ANSWER);
  bool rendered_ink_loaded = false;
  for (size_t i = 0; i < app.cell_count; ++i)
    if (app.cells[i].layer_id == explanation) {
      rendered_ink_loaded = kc_ink_has_content(&app.cell_ink[i]);
      CHECK(app.cells[i].text_x != 500 && app.cells[i].text_y != 400 &&
            !app.cells[i].text_centered);
    }
  CHECK(rendered_ink_loaded);
  char stored_text[KC_TEXT_CAP];
  void *stored_scene = NULL;
  size_t stored_scene_size = 0;
  bool stored_visible = false;
  int stored_sort = 0;
  CHECK(kc_db_read_cell(&db, deck, concept, explanation, stored_text,
                        sizeof(stored_text), &stored_scene, &stored_scene_size,
                        &stored_visible, &stored_sort) == KC_OK);
  CHECK(strstr(stored_text, "Updated") && stored_scene_size > 24);
  free(stored_scene);
  kc_app_select_output(&app, 1);
  CHECK(kc_app_rate(&app, KC_RATING_FORGOT, 1001000, 20260827) == KC_OK);
  CHECK(app.screen == KC_SCREEN_REVIEW_ANSWER && app.active_output == 0 &&
        app.output_rated[1]);
  CHECK(sqlite3_total_changes(db.handle) > 0);
  CHECK(kc_app_rate(&app, KC_RATING_EASY, 1001100, 20260827) == KC_OK);
  CHECK(app.screen == KC_SCREEN_SESSION_DONE && app.answered == 1);
  CHECK(app.remembered == 0);
  CHECK(kc_app_undo(&app, 1002000) == KC_OK);
  CHECK(app.screen == KC_SCREEN_REVIEW_QUESTION && app.answered == 0);

  KcReviewTransition future = {0};
  future.key = (KcReviewKey){deck, concept, profile, explanation};
  future.after = (KcReviewState){
      .due_at_ms = 9000000,
      .last_review_at_ms = 1002000,
      .stability_days = 3.0,
      .difficulty = 5.0,
      .reps = 2,
      .last_rating = KC_RATING_EASY,
      .scheduler_state = 1,
      .scheduler_version = 5,
      .cell_revision = 1,
  };
  future.event_kind = "rating";
  future.rating = KC_RATING_EASY;
  future.confidence = -1;
  future.introduced = true;
  CHECK(kc_db_record_review(&db, 1002000, 20260827, 100, &future, 1,
                            NULL) == KC_OK);
  kc_app_exit_session(&app);
  CHECK(kc_app_start_review(&app, 1002500, 10, true) == KC_OK);
  CHECK(app.screen == KC_SCREEN_REVIEW_QUESTION && app.output_count == 1 &&
        app.outputs[0].layer_id == answer);

  kc_app_exit_session(&app);
  kc_app_set_session_mode(&app, KC_SESSION_PRACTICE);
  CHECK(kc_app_start_review(&app, 1002600, 10, true) == KC_OK);
  CHECK(app.output_count == 2);
  kc_app_reveal(&app);
  CHECK(kc_app_rate(&app, KC_RATING_EASY, 1002700, 20260827) == KC_OK);
  CHECK(kc_app_rate(&app, KC_RATING_EASY, 1002800, 20260827) == KC_OK);
  CHECK(app.screen == KC_SCREEN_SESSION_DONE && app.last_operation_id == 0);
  KcReviewState unchanged;
  bool unchanged_exists = false;
  CHECK(kc_db_get_review_state(&db, future.key, &unchanged,
                               &unchanged_exists) == KC_OK);
  CHECK(unchanged_exists && unchanged.due_at_ms == future.after.due_at_ms);
  kc_app_back(&app);
  kc_app_set_session_mode(&app, KC_SESSION_REVIEW);

  kc_app_exit_session(&app);
  CHECK(app.output_count == 2);
  kc_app_back(&app);
  CHECK(app.screen == KC_SCREEN_PROFILES);
  CHECK(kc_app_begin_name_task(&app, KC_NAME_NEW_PROFILE, 0) == KC_OK);
  CHECK(kc_app_submit_name(&app, 1002999) == KC_OK);
  CHECK(app.screen == KC_SCREEN_NAME_ENTRY && app.error[0]);
  CHECK(kc_app_editor_insert_text(&app, "Custom recall"));
  CHECK(kc_app_submit_name(&app, 1003000) == KC_OK);
  CHECK(app.screen == KC_SCREEN_PROFILE_BUILDER);
  CHECK(kc_app_save_profile(&app, 1003001) == KC_OK);
  CHECK(app.screen == KC_SCREEN_PROFILES && app.profile_count == 2);
  CHECK(kc_app_select_profile(&app, app.profiles[1].profile_id) == KC_OK);
  CHECK(kc_app_edit_profile(&app) == KC_OK);
  kc_app_toggle_builder_layer(&app, 2, true);
  CHECK(kc_app_save_profile(&app, 1003002) == KC_OK);
  CHECK(app.screen == KC_SCREEN_SESSION_SETUP && app.output_count == 2);

  kc_app_back(&app);
  kc_app_back(&app);
  CHECK(kc_app_open_explore(&app) == KC_OK);
  CHECK(kc_app_begin_name_task(&app, KC_NAME_NEW_CONCEPT, 0) == KC_OK);
  CHECK(kc_app_editor_insert_text(&app, "Two"));
  CHECK(kc_app_submit_name(&app, 1004000) == KC_OK);
  CHECK(app.screen == KC_SCREEN_CARD_VIEW && app.cell_count == 3);
  for (size_t i = 0; i < app.cell_count; ++i)
    CHECK(!kc_ink_has_content(&app.cell_ink[i]));
  CHECK(kc_app_toggle_explore_layout(&app) == KC_OK && app.explore_stacked);
  CHECK(kc_app_open_card_editor(&app) == KC_OK);
  CHECK(kc_app_toggle_cell_visible(&app, 0) == KC_OK &&
        !app.cells[0].visible);
  CHECK(kc_app_toggle_cell_visible(&app, 1) == KC_OK &&
        !app.cells[1].visible);
  CHECK(kc_app_toggle_cell_visible(&app, 2) == KC_OK &&
        app.cells[2].visible && app.error[0]);
  char staged_text[KC_TEXT_CAP];
  void *staged_scene = NULL;
  size_t staged_scene_size = 0;
  bool staged_visible = false;
  int staged_sort = 0;
  CHECK(kc_db_read_cell(&db, app.deck_id, app.card_concept_id, prompt,
                        staged_text, sizeof(staged_text), &staged_scene,
                        &staged_scene_size, &staged_visible, &staged_sort) ==
            KC_OK &&
        staged_visible);
  free(staged_scene);
  kc_app_back(&app);
  CHECK(app.screen == KC_SCREEN_CARD_VIEW && app.cells[0].visible);
  CHECK(kc_app_open_card_editor(&app) == KC_OK);
  CHECK(kc_app_open_editor(&app, prompt) == KC_OK);
  CHECK(kc_app_editor_insert_text(&app, "Draft"));
  CHECK(kc_app_save_editor(&app) == KC_OK &&
        app.screen == KC_SCREEN_CARD_EDITOR);
  staged_scene = NULL;
  CHECK(kc_db_read_cell(&db, app.deck_id, app.card_concept_id, prompt,
                        staged_text, sizeof(staged_text), &staged_scene,
                        &staged_scene_size, &staged_visible, &staged_sort) ==
            KC_OK &&
        !staged_text[0]);
  free(staged_scene);
  CHECK(kc_app_save_card_editor(&app) == KC_OK &&
        app.screen == KC_SCREEN_CARD_VIEW);
  staged_scene = NULL;
  CHECK(kc_db_read_cell(&db, app.deck_id, app.card_concept_id, prompt,
                        staged_text, sizeof(staged_text), &staged_scene,
                        &staged_scene_size, &staged_visible, &staged_sort) ==
            KC_OK &&
        !strcmp(staged_text, "Draft"));
  free(staged_scene);
  CHECK(kc_app_open_editor(&app, prompt) == KC_OK);
  CHECK(kc_app_editor_insert_text(&app, "Two?"));
  CHECK(kc_app_save_editor(&app) == KC_OK);

  kc_app_back(&app);
  kc_app_back(&app);
  kc_app_back(&app);
  CHECK(app.screen == KC_SCREEN_DECKS);
  CHECK(kc_app_begin_name_task(&app, KC_NAME_NEW_DECK, 0) == KC_OK);
  CHECK(kc_app_editor_insert_text(&app, "Personal"));
  CHECK(kc_app_submit_name(&app, 1005000) == KC_OK);
  CHECK(app.screen == KC_SCREEN_DECK_HOME && app.deck_id != deck);
  KcLayerRow created_layers[KC_APP_LAYERS];
  size_t created_layer_count = 0;
  CHECK(kc_db_list_layers(&db, app.deck_id, created_layers, KC_APP_LAYERS,
                          &created_layer_count) == KC_OK);
  CHECK(created_layer_count == 2);
  CHECK(kc_app_open_deck_settings(&app) == KC_OK && app.deck_layer_count == 2);
  CHECK(kc_app_begin_name_task(&app, KC_NAME_ADD_LAYER, 0) == KC_OK);
  CHECK(kc_app_editor_insert_text(&app, "Notes"));
  CHECK(kc_app_submit_name(&app, 1005001) == KC_OK);
  CHECK(app.screen == KC_SCREEN_DECK_SETTINGS && app.deck_layer_count == 3);
  CHECK(kc_app_cycle_layer_default_mode(&app, 2) == KC_OK);
  CHECK(app.deck_layers[2].default_editor_mode == KC_EDITOR_TEXT);
  CHECK(kc_app_begin_name_task(&app, KC_NAME_RENAME_LAYER,
                               app.deck_layers[2].layer_id) == KC_OK);
  snprintf(app.create_text, sizeof(app.create_text), "%s", "Personal notes");
  CHECK(kc_app_submit_name(&app, 1005002) == KC_OK);
  CHECK(!strcmp(app.deck_layers[2].label, "Personal notes"));
  CHECK(kc_app_begin_name_task(&app, KC_NAME_ADD_GROUP, 0) == KC_OK);
  CHECK(kc_app_editor_insert_text(&app, "Japanese"));
  CHECK(kc_app_submit_name(&app, 1005003) == KC_OK &&
        app.deck_layer_count == 4);
  int64_t user_group = app.deck_layers[3].layer_id;
  CHECK(!app.deck_layers[3].content_enabled && !app.deck_layers[3].parent_layer_id);
  CHECK(kc_app_begin_name_task(&app, KC_NAME_ADD_SUBLAYER, user_group) == KC_OK);
  CHECK(kc_app_editor_insert_text(&app, "Origin"));
  CHECK(kc_app_submit_name(&app, 1005004) == KC_OK &&
        app.deck_layer_count == 5);
  CHECK(app.deck_layers[4].content_enabled &&
        app.deck_layers[4].parent_layer_id == user_group &&
        !strcmp(app.deck_layers[4].parent_label, "Japanese"));
  CHECK(kc_app_begin_name_task(&app, KC_NAME_RENAME_DECK, 0) == KC_OK);
  snprintf(app.create_text, sizeof(app.create_text), "%s", "Personal deck");
  CHECK(kc_app_submit_name(&app, 1005005) == KC_OK);
  CHECK(!strcmp(app.deck_title, "Personal deck"));
  kc_app_close(&app);
  kc_db_close(&db);
  puts("kc_app_test: ok");
  return 0;
}
