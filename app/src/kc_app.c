#include "kc_app.h"

#include <stdio.h>
#include <string.h>

static KcResult app_error(KcApp *app, KcResult result) {
  snprintf(app->error, sizeof(app->error), "%s", kc_db_error(app->db));
  app->screen = KC_SCREEN_ERROR;
  return result;
}

static KcResult load_card(KcApp *app, int64_t now_ms) {
  if (app->queue_index >= app->queue_count) {
    app->screen = KC_SCREEN_SESSION_DONE;
    app->cell_count = 0;
    return KC_OK;
  }
  KcResult result =
      kc_db_get_cells(app->db, app->queue[app->queue_index].concept_id,
                      app->cells, KC_APP_LAYERS, &app->cell_count);
  if (result != KC_OK)
    return app_error(app, result);
  app->shown_at_ms = now_ms;
  app->screen = KC_SCREEN_REVIEW_QUESTION;
  return KC_OK;
}

KcResult kc_app_open(KcApp *app, KcDb *db) {
  if (!app || !db)
    return KC_ERR_ARGUMENT;
  memset(app, 0, sizeof(*app));
  app->db = db;
  app->session_limit = 20;
  app->include_new = true;
  KcResult result =
      kc_db_list_decks(db, 0, app->decks, KC_APP_PAGE, &app->deck_count);
  if (result != KC_OK)
    return app_error(app, result);
  app->screen = KC_SCREEN_DECKS;
  return KC_OK;
}

KcResult kc_app_select_deck(KcApp *app, int64_t deck_id) {
  if (!app || !app->db)
    return KC_ERR_ARGUMENT;
  bool found = false;
  for (size_t i = 0; i < app->deck_count; ++i)
    if (app->decks[i].deck_id == deck_id)
      found = true;
  if (!found)
    return KC_ERR_NOT_FOUND;
  app->deck_id = deck_id;
  KcResult result = kc_db_list_profiles(app->db, deck_id, app->profiles,
                                        KC_APP_PAGE, &app->profile_count);
  if (result != KC_OK)
    return app_error(app, result);
  app->screen = KC_SCREEN_PROFILES;
  return KC_OK;
}

KcResult kc_app_select_profile(KcApp *app, int64_t profile_id) {
  if (!app || !app->db)
    return KC_ERR_ARGUMENT;
  bool found = false;
  for (size_t i = 0; i < app->profile_count; ++i)
    if (app->profiles[i].profile_id == profile_id)
      found = true;
  if (!found)
    return KC_ERR_NOT_FOUND;
  app->profile_id = profile_id;
  KcResult result =
      kc_db_list_profile_layers(app->db, profile_id, "input", app->inputs,
                                KC_APP_LAYERS, &app->input_count);
  if (result == KC_OK)
    result =
        kc_db_list_profile_layers(app->db, profile_id, "output", app->outputs,
                                  KC_APP_LAYERS, &app->output_count);
  if (result != KC_OK)
    return app_error(app, result);
  if (!app->input_count || !app->output_count)
    return app_error(app, KC_ERR_INVARIANT);
  app->screen = KC_SCREEN_SESSION_SETUP;
  return KC_OK;
}

KcResult kc_app_start_review(KcApp *app, int64_t now_ms, int limit,
                             bool include_new) {
  if (!app || !app->profile_id || limit < 1 || limit > KC_APP_SESSION)
    return KC_ERR_ARGUMENT;
  app->session_limit = limit;
  app->include_new = include_new;
  app->queue_index = 0;
  app->answered = 0;
  app->remembered = 0;
  app->last_operation_id = 0;
  app->has_last_rating = false;
  KcResult result =
      kc_db_review_queue(app->db, app->profile_id, now_ms, include_new, limit,
                         app->queue, KC_APP_SESSION, &app->queue_count);
  if (result != KC_OK)
    return app_error(app, result);
  return load_card(app, now_ms);
}

void kc_app_reveal(KcApp *app) {
  if (app && app->screen == KC_SCREEN_REVIEW_QUESTION)
    app->screen = KC_SCREEN_REVIEW_ANSWER;
}

static const KcCellRow *cell_for_layer(const KcApp *app, int64_t layer_id) {
  for (size_t i = 0; i < app->cell_count; ++i)
    if (app->cells[i].layer_id == layer_id)
      return &app->cells[i];
  return NULL;
}

KcResult kc_app_rate(KcApp *app, KcRating rating, int64_t now_ms,
                     int study_day) {
  if (!app || app->screen != KC_SCREEN_REVIEW_ANSWER ||
      rating < KC_RATING_FORGOT || rating > KC_RATING_INSTANT)
    return KC_ERR_ARGUMENT;
  KcReviewTransition transitions[KC_APP_LAYERS];
  size_t count = 0;
  int64_t concept = app->queue[app->queue_index].concept_id;
  for (size_t i = 0; i < app->output_count; ++i) {
    const KcCellRow *cell = cell_for_layer(app, app->outputs[i].layer_id);
    if (!cell)
      continue;
    KcReviewTransition *transition = &transitions[count++];
    memset(transition, 0, sizeof(*transition));
    transition->key = (KcReviewKey){app->deck_id, concept, app->profile_id,
                                    app->outputs[i].layer_id};
    KcResult result =
        kc_db_get_review_state(app->db, transition->key, &transition->before,
                               &transition->before_exists);
    if (result != KC_OK)
      return app_error(app, result);
    transition->after =
        kc_schedule_output(&transition->before, transition->before_exists,
                           rating, now_ms, cell->revision);
    transition->event_kind = "rating";
    transition->rating = rating;
    transition->introduced = !transition->before_exists;
  }
  if (!count)
    return app_error(app, KC_ERR_INVARIANT);
  int duration = now_ms > app->shown_at_ms
                     ? (int)((now_ms - app->shown_at_ms) > 2147483647LL
                                 ? 2147483647LL
                                 : now_ms - app->shown_at_ms)
                     : 0;
  KcResult result =
      kc_db_record_review(app->db, now_ms, study_day, duration, transitions,
                          count, &app->last_operation_id);
  if (result != KC_OK)
    return app_error(app, result);
  app->answered++;
  if (rating != KC_RATING_FORGOT)
    app->remembered++;
  app->last_rating = rating;
  app->has_last_rating = true;
  app->queue_index++;
  return load_card(app, now_ms);
}

KcResult kc_app_undo(KcApp *app, int64_t now_ms) {
  if (!app || app->last_operation_id <= 0)
    return KC_ERR_NOT_FOUND;
  KcResult result =
      kc_db_undo_operation(app->db, app->last_operation_id, now_ms);
  if (result != KC_OK)
    return result;
  if (app->queue_index > 0)
    app->queue_index--;
  if (app->answered > 0)
    app->answered--;
  if (app->has_last_rating && app->last_rating != KC_RATING_FORGOT &&
      app->remembered > 0)
    app->remembered--;
  app->last_operation_id = 0;
  app->has_last_rating = false;
  return load_card(app, now_ms);
}

void kc_app_back(KcApp *app) {
  if (!app)
    return;
  switch (app->screen) {
  case KC_SCREEN_REVIEW_ANSWER:
    app->screen = KC_SCREEN_REVIEW_QUESTION;
    break;
  case KC_SCREEN_SESSION_SETUP:
    app->screen = KC_SCREEN_PROFILES;
    break;
  case KC_SCREEN_PROFILES:
    app->screen = KC_SCREEN_DECKS;
    break;
  default:
    break;
  }
}
