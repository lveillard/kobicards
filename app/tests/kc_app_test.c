#include "kc_app.h"

#include <stdio.h>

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
  int64_t deck, prompt, answer, concept, profile;
  CHECK(kc_db_create_deck(&db, "demo", "Demo", &deck) == KC_OK);
  CHECK(kc_db_create_layer(&db, deck, "prompt", "Prompt", KC_LAYER_TEXT, 100,
                           &prompt) == KC_OK);
  CHECK(kc_db_create_layer(&db, deck, "answer", "Answer", KC_LAYER_TEXT, 200,
                           &answer) == KC_OK);
  CHECK(kc_db_create_concept(&db, deck, "one", "one", "concept", 1, &concept) ==
        KC_OK);
  CHECK(kc_db_put_cell(&db, deck, concept, prompt, "One?", NULL, 0, 0, true,
                       100) == KC_OK);
  CHECK(kc_db_put_cell(&db, deck, concept, answer, "One!", NULL, 0, 0, true,
                       200) == KC_OK);
  CHECK(kc_db_create_profile(&db, deck, "forward", "Forward", 100, &profile) ==
        KC_OK);
  CHECK(kc_db_add_profile_layer(&db, deck, profile, "input", prompt, 100) ==
        KC_OK);
  CHECK(kc_db_add_profile_layer(&db, deck, profile, "output", answer, 100) ==
        KC_OK);

  KcApp app;
  CHECK(kc_app_open(&app, &db) == KC_OK && app.screen == KC_SCREEN_DECKS);
  CHECK(kc_app_select_deck(&app, deck) == KC_OK &&
        app.screen == KC_SCREEN_PROFILES);
  CHECK(kc_app_select_profile(&app, profile) == KC_OK &&
        app.screen == KC_SCREEN_SESSION_SETUP);
  CHECK(kc_app_start_review(&app, 1000000, 10, true) == KC_OK);
  CHECK(app.screen == KC_SCREEN_REVIEW_QUESTION && app.queue_count == 1);
  kc_app_reveal(&app);
  CHECK(app.screen == KC_SCREEN_REVIEW_ANSWER);
  CHECK(kc_app_rate(&app, KC_RATING_INSTANT, 1001000, 20260827) == KC_OK);
  CHECK(app.screen == KC_SCREEN_SESSION_DONE && app.answered == 1);
  CHECK(kc_app_undo(&app, 1002000) == KC_OK);
  CHECK(app.screen == KC_SCREEN_REVIEW_QUESTION && app.answered == 0);
  kc_db_close(&db);
  puts("kc_app_test: ok");
  return 0;
}
