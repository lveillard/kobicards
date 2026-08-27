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
        app.screen == KC_SCREEN_PROFILES);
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
  CHECK(kc_app_open_editor(&app, answer) == KC_OK);
  CHECK(kc_app_editor_insert_text(&app, " Updated."));
  KcPointerEvent editor_down = {KC_POINTER_DOWN, KC_POINTER_PEN, 100, 800,
                                30000,           1000100};
  KcPointerEvent editor_up = {KC_POINTER_UP, KC_POINTER_PEN, 180,
                              850,           30000,          1000120};
  CHECK(kc_app_handle_editor_pointer(&app, &editor_down, &dirty));
  CHECK(kc_app_handle_editor_pointer(&app, &editor_up, &dirty));
  CHECK(kc_app_save_editor(&app) == KC_OK);
  CHECK(app.screen == KC_SCREEN_REVIEW_ANSWER);
  char stored_text[KC_TEXT_CAP];
  void *stored_scene = NULL;
  size_t stored_scene_size = 0;
  bool stored_visible = false;
  int stored_sort = 0;
  CHECK(kc_db_read_cell(&db, deck, concept, answer, stored_text,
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
  kc_app_close(&app);
  kc_db_close(&db);
  puts("kc_app_test: ok");
  return 0;
}
