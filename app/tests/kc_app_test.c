#include "kc_app.h"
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

int main(void) {
  KcDb db;
  CHECK(kc_db_open(&db, ":memory:", true) == KC_OK);
  CHECK(kc_db_create_schema(&db) == KC_OK);
  int64_t deck, prompt, answer, explanation, concept, profile;
  CHECK(kc_db_create_deck(&db, "demo", "Demo", &deck) == KC_OK);
  CHECK(kc_db_create_layer(&db, deck, "prompt", "Prompt", KC_LAYER_TEXT, 100,
                           &prompt) == KC_OK);
  CHECK(kc_db_create_layer(&db, deck, "answer", "Answer", KC_LAYER_TEXT, 200,
                           &answer) == KC_OK);
  CHECK(kc_db_create_layer(&db, deck, "explanation", "Explanation",
                           KC_LAYER_MIXED, 300, &explanation) == KC_OK);
  CHECK(kc_db_create_concept(&db, deck, "one", "one", "concept", 1, &concept) ==
        KC_OK);
  CHECK(kc_db_put_cell(&db, deck, concept, prompt, "One?", NULL, 0, 0, true,
                       100) == KC_OK);
  CHECK(kc_db_put_cell(&db, deck, concept, answer, "One!", NULL, 0, 0, true,
                       200) == KC_OK);
  CHECK(kc_db_put_cell(&db, deck, concept, explanation, "The first integer.",
                       NULL, 0, 0, true, 300) == KC_OK);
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
  CHECK(kc_app_select_explore_concept(&app, concept) == KC_OK &&
        app.screen == KC_SCREEN_EXPLORE_CARD);
  CHECK(kc_app_open_editor(&app, prompt) == KC_OK);
  kc_app_cancel_editor(&app);
  CHECK(app.screen == KC_SCREEN_EXPLORE_CARD);
  kc_app_back(&app);
  kc_app_back(&app);
  CHECK(app.screen == KC_SCREEN_DECK_HOME);
  CHECK(kc_app_open_study(&app) == KC_OK && app.screen == KC_SCREEN_PROFILES);
  CHECK(kc_app_select_profile(&app, profile) == KC_OK &&
        app.screen == KC_SCREEN_SESSION_SETUP);
  CHECK(kc_app_start_review(&app, 1000000, 10, true) == KC_OK);
  CHECK(app.screen == KC_SCREEN_REVIEW_QUESTION && app.queue_count == 1);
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
  kc_app_reveal(&app);
  CHECK(app.screen == KC_SCREEN_REVIEW_ANSWER);
  CHECK(kc_app_open_editor(&app, explanation) == KC_OK);
  CHECK(kc_app_editor_insert_text(&app, " Updated."));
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
    if (app.cells[i].layer_id == explanation)
      rendered_ink_loaded = kc_ink_has_content(&app.cell_ink[i]);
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
  CHECK(kc_app_rate(&app, KC_RATING_INSTANT, 1001000, 20260827) == KC_OK);
  CHECK(app.screen == KC_SCREEN_REVIEW_ANSWER && app.active_output == 1);
  CHECK(sqlite3_total_changes(db.handle) > 0);
  CHECK(kc_app_rate(&app, KC_RATING_FORGOT, 1001100, 20260827) == KC_OK);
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
      .last_rating = KC_RATING_INSTANT,
      .scheduler_state = 1,
      .scheduler_version = 4,
      .cell_revision = 1,
  };
  future.event_kind = "rating";
  future.rating = KC_RATING_INSTANT;
  future.introduced = true;
  CHECK(kc_db_record_review(&db, 1002000, 20260827, 100, &future, 1,
                            NULL) == KC_OK);
  kc_app_exit_session(&app);
  CHECK(kc_app_start_review(&app, 1002500, 10, true) == KC_OK);
  CHECK(app.screen == KC_SCREEN_REVIEW_QUESTION && app.output_count == 1 &&
        app.outputs[0].layer_id == answer);

  kc_app_exit_session(&app);
  CHECK(app.output_count == 2);
  kc_app_back(&app);
  CHECK(app.screen == KC_SCREEN_PROFILES);
  CHECK(kc_app_begin_create(&app, KC_CREATE_PROFILE) == KC_OK);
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
  CHECK(kc_app_begin_create(&app, KC_CREATE_CONCEPT) == KC_OK);
  CHECK(kc_app_editor_insert_text(&app, "Two"));
  CHECK(kc_app_submit_name(&app, 1004000) == KC_OK);
  CHECK(app.screen == KC_SCREEN_EXPLORE_CARD && app.cell_count == 3);
  for (size_t i = 0; i < app.cell_count; ++i)
    CHECK(!kc_ink_has_content(&app.cell_ink[i]));
  CHECK(kc_app_toggle_explore_layout(&app) == KC_OK && app.explore_stacked);
  CHECK(kc_app_open_editor(&app, prompt) == KC_OK);
  CHECK(kc_app_editor_insert_text(&app, "Two?"));
  CHECK(kc_app_save_editor(&app) == KC_OK);

  kc_app_back(&app);
  kc_app_back(&app);
  kc_app_back(&app);
  CHECK(app.screen == KC_SCREEN_DECKS);
  CHECK(kc_app_begin_create(&app, KC_CREATE_DECK) == KC_OK);
  CHECK(kc_app_editor_insert_text(&app, "Personal"));
  CHECK(kc_app_submit_name(&app, 1005000) == KC_OK);
  CHECK(app.screen == KC_SCREEN_DECK_HOME && app.deck_id != deck);
  KcLayerRow created_layers[KC_APP_LAYERS];
  size_t created_layer_count = 0;
  CHECK(kc_db_list_layers(&db, app.deck_id, created_layers, KC_APP_LAYERS,
                          &created_layer_count) == KC_OK);
  CHECK(created_layer_count == 2);
  kc_app_close(&app);
  kc_db_close(&db);
  puts("kc_app_test: ok");
  return 0;
}
