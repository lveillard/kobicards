#include "kc_db.h"
#include "kc_scheduler.h"
#include "sqlite3.h"

#include <stdio.h>
#include <string.h>

#define CHECK(condition)                                                       \
  do {                                                                         \
    if (!(condition)) {                                                        \
      fprintf(stderr, "CHECK failed at %s:%d: %s\n", __FILE__, __LINE__,       \
              #condition);                                                     \
      return 1;                                                                \
    }                                                                          \
  } while (0)

static int scalar(sqlite3 *db, const char *sql, int *out) {
  sqlite3_stmt *statement = NULL;
  if (sqlite3_prepare_v2(db, sql, -1, &statement, NULL) != SQLITE_OK)
    return 1;
  if (sqlite3_step(statement) != SQLITE_ROW) {
    sqlite3_finalize(statement);
    return 1;
  }
  *out = sqlite3_column_int(statement, 0);
  sqlite3_finalize(statement);
  return 0;
}

static KcResult put_text(KcDb *db, int64_t deck, int64_t concept,
                         int64_t layer, const char *text, int sort_key) {
  KcCellWrite cell = {.plain_text = text,
                      .visible = true,
                      .sort_key = sort_key,
                      .text_x = 500,
                      .text_y = 400,
                      .text_centered = true,
                      .editor_mode = KC_EDITOR_TEXT};
  return kc_db_put_cell(db, deck, concept, layer, &cell);
}

int main(void) {
  KcReviewState hard =
      kc_schedule_output(NULL, false, KC_RATING_HARD, 1000, 1);
  KcReviewState good =
      kc_schedule_output(NULL, false, KC_RATING_GOOD, 1000, 1);
  KcReviewState easy =
      kc_schedule_output(NULL, false, KC_RATING_EASY, 1000, 1);
  CHECK(hard.stability_days == 1.0 && good.stability_days == 3.0 &&
        easy.stability_days == 7.0);
  CHECK(hard.last_rating == 2 && good.last_rating == 3 &&
        easy.last_rating == 4);

  KcDb db;
  CHECK(kc_db_open(&db, ":memory:", true) == KC_OK);
  CHECK(kc_db_create_schema(&db) == KC_OK);
  CHECK(kc_db_check(&db, true) == KC_OK);
  int value = 0;
  CHECK(scalar(db.handle,
               "SELECT count(*) FROM sqlite_schema WHERE type='table' AND name "
               "NOT LIKE 'sqlite_%'",
               &value) == 0);
  CHECK(value == 8);

  int64_t deck = 0, front = 0, answer = 0, concept = 0, next_concept = 0,
          profile = 0;
  CHECK(kc_db_create_deck(&db, "languages", "Languages", &deck) == KC_OK);
  CHECK(kc_db_create_layer(&db, deck, "jp", "Kanji", 0, true,
                           KC_EDITOR_MIXED, 100,
                           &front) == KC_OK);
  CHECK(kc_db_create_layer(&db, deck, "es", "Meaning", 0, true,
                           KC_EDITOR_MIXED,
                           200, &answer) == KC_OK);
  CHECK(kc_db_create_concept(&db, deck, "concept-1", "person", "word", 2,
                             &concept) == KC_OK);
  CHECK(kc_db_create_concept(&db, deck, "concept-2", "next", "word", 3,
                             &next_concept) == KC_OK);
  CHECK(put_text(&db, deck, concept, front, "人", 100) == KC_OK);
  /* An implemented personal layer may deliberately be empty. */
  CHECK(put_text(&db, deck, concept, answer, NULL, 200) == KC_OK);
  CHECK(kc_db_create_profile(&db, deck, "jp-es", "Japanese → Spanish", 100,
                             &profile) == KC_OK);
  CHECK(kc_db_add_profile_layer(&db, deck, profile, "input", front, 100) ==
        KC_OK);
  CHECK(kc_db_add_profile_layer(&db, deck, profile, "output", answer, 100) ==
        KC_OK);
  CHECK(kc_db_validate_profile(&db, profile) == KC_OK);
  CHECK(sqlite3_exec(db.handle, "UPDATE study_profiles SET unlocked_band=2",
                     NULL, NULL, NULL) == SQLITE_OK);

  KcDeckRow decks[4];
  KcProfileRow profiles[4];
  KcCellRow cells[4];
  KcConceptRow queue[4];
  size_t count = 0;
  CHECK(kc_db_list_decks(&db, 0, decks, 4, &count) == KC_OK && count == 1);
  CHECK(decks[0].deck_id == deck && !strcmp(decks[0].deck_key, "languages"));
  CHECK(kc_db_list_profiles(&db, deck, 0, profiles, 4, &count) == KC_OK &&
        count == 1);
  CHECK(profiles[0].profile_id == profile);
  CHECK(kc_db_get_card_layers(&db, concept, cells, 4, &count) == KC_OK &&
        count == 2);
  CHECK(cells[0].layer_id == front && cells[0].editor_mode == KC_EDITOR_TEXT);
  KcLayerRow layer_rows[4];
  CHECK(kc_db_list_layers(&db, deck, layer_rows, 4, &count) == KC_OK &&
        count == 2 && layer_rows[0].default_editor_mode == KC_EDITOR_MIXED);
  int64_t group = 0, child = 0, grandchild = 0;
  CHECK(kc_db_create_layer(&db, deck, "jp-group", "Japanese", 0, false,
                           KC_EDITOR_MIXED, 300, &group) == KC_OK);
  CHECK(scalar(db.handle,
               "SELECT default_editor_mode IS NULL FROM layers WHERE "
               "layer_id=(SELECT max(layer_id) FROM layers)",
               &value) == 0 && value == 1);
  CHECK(kc_db_create_layer(&db, deck, "jp-notes", "Notes", group, true,
                           KC_EDITOR_MIXED, 310, &child) == KC_OK);
  CHECK(kc_db_create_layer(&db, deck, "too-deep", "Too deep", child, true,
                           KC_EDITOR_MIXED, 320, &grandchild) != KC_OK);
  CHECK(sqlite3_exec(db.handle,
                     "UPDATE layers SET content_enabled=1 WHERE "
                     "layer_key='jp-group'",
                     NULL, NULL, NULL) != SQLITE_OK);
  CHECK(kc_db_add_profile_layer(&db, deck, profile, "input", group, 300) !=
        KC_OK);
  CHECK(kc_db_get_card_layers(&db, concept, cells, 4, &count) == KC_OK &&
        count == 3 && !cells[2].has_cell &&
        cells[2].parent_layer_id == group &&
        !strcmp(cells[2].parent_label, "Japanese"));
  CHECK(kc_db_list_concepts(&db, deck, 0, queue, 4, &count) == KC_OK &&
        count == 2 && queue[0].concept_id == concept);
  CHECK(kc_db_count_concepts(&db, deck, NULL, &value) == KC_OK && value == 2);
  CHECK(kc_db_study_queue(&db, profile, 1000000, true, KC_QUEUE_SCHEDULED, 4,
                          queue, 4, &count) ==
            KC_OK &&
        count == 0);
  CHECK(put_text(&db, deck, concept, answer, "persona", 200) == KC_OK);
  CHECK(kc_db_search_concepts(&db, deck, "persona", 0, queue, 4, &count) ==
            KC_OK &&
        count == 1 && queue[0].concept_id == concept);
  CHECK(kc_db_count_concepts(&db, deck, "persona", &value) == KC_OK &&
        value == 1);
  CHECK(kc_db_search_concepts(&db, deck, "人", 0, queue, 4, &count) == KC_OK &&
        count == 1 && queue[0].concept_id == concept);
  CHECK(kc_db_study_queue(&db, profile, 1000000, true, KC_QUEUE_SCHEDULED, 4,
                          queue, 4, &count) ==
            KC_OK &&
        count == 1);
  CHECK(queue[0].concept_id == concept && queue[0].band == 2);

  KcReviewTransition transition = {0};
  transition.key = (KcReviewKey){deck, concept, profile, answer};
  transition.after = (KcReviewState){
      .due_at_ms = 2000000,
      .last_review_at_ms = 1000000,
      .stability_days = 3.0,
      .difficulty = 5.0,
      .reps = 2,
      .last_rating = 2,
      .scheduler_state = 1,
      .scheduler_version = 5,
      .cell_revision = 1,
  };
  transition.event_kind = "rating";
  transition.rating = KC_RATING_EASY;
  transition.confidence = 3;
  transition.introduced = true;
  int64_t operation = 0;
  CHECK(kc_db_record_review(&db, 1000000, 20260827, 1200, &transition, 1,
                            &operation) == KC_OK);
  CHECK(operation == 1);
  bool state_exists = false;
  KcReviewState loaded_state;
  CHECK(kc_db_get_review_state(&db, transition.key, &loaded_state,
                               &state_exists) == KC_OK);
  CHECK(state_exists && loaded_state.reps == 2 &&
        loaded_state.due_at_ms == 2000000);
  CHECK(scalar(db.handle,
               "SELECT unlocked_band FROM study_profiles WHERE profile_id=1",
               &value) == 0 &&
        value == 3);
  CHECK(scalar(db.handle, "SELECT count(*) FROM review_states", &value) == 0 &&
        value == 1);
  CHECK(scalar(db.handle, "SELECT count(*) FROM review_events", &value) == 0 &&
        value == 1);
  CHECK(scalar(db.handle, "SELECT confidence FROM review_events", &value) ==
            0 &&
        value == 3);
  CHECK(put_text(&db, deck, concept, answer, "persona", 200) == KC_OK);
  CHECK(scalar(db.handle, "SELECT count(*) FROM review_states", &value) == 0 &&
        value == 1);
  KcCellWrite moved = {.plain_text = "persona",
                       .visible = true,
                       .sort_key = 200,
                       .text_x = 250,
                       .text_y = 700,
                       .text_centered = false,
                       .editor_mode = KC_EDITOR_MIXED};
  CHECK(kc_db_put_cell(&db, deck, concept, answer, &moved) == KC_OK);
  CHECK(scalar(db.handle, "SELECT count(*) FROM review_states", &value) == 0 &&
        value == 1);
  CHECK(scalar(db.handle,
               "SELECT revision FROM cells WHERE layer_id=2 AND concept_id=1",
               &value) == 0 &&
        value == 2);
  CHECK(put_text(&db, deck, concept, answer, "persona editada", 200) == KC_OK);
  CHECK(scalar(db.handle, "SELECT count(*) FROM review_states", &value) == 0 &&
        value == 0);
  CHECK(kc_db_undo_operation(&db, operation, 1001000) == KC_OK);
  CHECK(scalar(db.handle, "SELECT count(*) FROM review_states", &value) == 0 &&
        value == 0);
  CHECK(scalar(db.handle, "SELECT count(*) FROM review_events", &value) == 0 &&
        value == 2);
  CHECK(scalar(db.handle, "SELECT unlocked_band FROM study_profiles", &value) ==
            0 &&
        value == 2);
  CHECK(kc_db_undo_operation(&db, operation, 1002000) == KC_OK);

  int64_t inputs[] = {answer};
  int64_t outputs[] = {front};
  CHECK(kc_db_redefine_profile(&db, profile, inputs, 1, outputs, 1) == KC_OK);
  CHECK(kc_db_validate_profile(&db, profile) == KC_OK);
  CHECK(scalar(db.handle, "SELECT task_revision FROM study_profiles", &value) ==
            0 &&
        value == 2);
  CHECK(kc_db_check(&db, true) == KC_OK);

  kc_db_close(&db);

  KcDb unknown;
  CHECK(kc_db_open(&unknown, ":memory:", true) == KC_OK);
  CHECK(sqlite3_exec(unknown.handle, "CREATE TABLE foreign_data(value TEXT)",
                     NULL, NULL, NULL) == SQLITE_OK);
  CHECK(kc_db_create_schema(&unknown) == KC_ERR_CONFLICT);
  CHECK(scalar(unknown.handle,
               "SELECT count(*) FROM sqlite_schema WHERE type='table' AND "
               "name='foreign_data'",
               &value) == 0 &&
        value == 1);
  CHECK(scalar(unknown.handle, "PRAGMA application_id", &value) == 0 &&
        value == 0);
  kc_db_close(&unknown);
  puts("kc_db_test: ok");
  return 0;
}
