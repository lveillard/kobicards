#include "kc_app.h"
#include "kc_keyboard.h"
#include "kc_scene.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define KC_CARD_INK_COLOR 0xff000000U
#define KC_CARD_INK_SIZE 5
#define KC_CARD_INK_STYLE 0
#define KC_CARD_INK_PRESSURE 1

static KcResult app_error(KcApp *app, KcResult result);

static void clear_card_drafts(KcApp *app) {
  if (!app)
    return;
  for (size_t i = 0; i < KC_APP_LAYERS; ++i) {
    free(app->card_drafts[i].scene);
    memset(&app->card_drafts[i], 0, sizeof(app->card_drafts[i]));
  }
  app->card_editor_layout_dirty = false;
}

static int64_t active_layer_id(const KcApp *app) {
  return app && app->active_cell < app->cell_count
             ? app->cells[app->active_cell].layer_id
             : 0;
}

static size_t cell_index_for_layer(const KcApp *app, int64_t layer_id) {
  if (!app || layer_id <= 0)
    return 0;
  for (size_t i = 0; i < app->cell_count; ++i)
    if (app->cells[i].layer_id == layer_id)
      return i;
  return 0;
}

static bool navigation_push(KcApp *app) {
  if (!app || app->navigation_depth >= KC_NAV_DEPTH)
    return false;
  KcNavFrame *frame = &app->navigation[app->navigation_depth++];
  *frame = (KcNavFrame){.screen = app->screen,
                        .card_concept_id = app->card_concept_id,
                        .active_layer_id = active_layer_id(app),
                        .full_card = app->full_card,
                        .stack_offset = app->stack_offset,
                        .text_reader_layer_id = app->text_reader_layer_id,
                        .text_reader_page = app->text_reader_page};
  return true;
}

static bool navigation_pop(KcApp *app) {
  if (!app || !app->navigation_depth)
    return false;
  const KcNavFrame *frame = &app->navigation[--app->navigation_depth];
  app->screen = frame->screen;
  app->card_concept_id = frame->card_concept_id;
  app->active_cell = cell_index_for_layer(app, frame->active_layer_id);
  app->full_card = frame->full_card;
  app->stack_offset = frame->stack_offset;
  app->text_reader_layer_id = frame->text_reader_layer_id;
  app->text_reader_page = frame->text_reader_page;
  return true;
}

static KcResult load_profile_definition(KcApp *app) {
  KcResult result =
      kc_db_list_profile_layers(app->db, app->profile_id, "input", app->inputs,
                                KC_APP_LAYERS, &app->input_count);
  if (result == KC_OK)
    result = kc_db_list_profile_layers(app->db, app->profile_id, "output",
                                       app->outputs, KC_APP_LAYERS,
                                       &app->output_count);
  return result;
}

static KcResult load_builder_content_layers(KcApp *app) {
  KcLayerRow all[KC_APP_LAYERS];
  size_t count = 0;
  KcResult result = kc_db_list_layers(app->db, app->deck_id, all,
                                      KC_APP_LAYERS, &count);
  if (result != KC_OK)
    return result;
  app->builder_layer_count = 0;
  for (size_t i = 0; i < count; ++i)
    if (all[i].content_enabled)
      app->builder_layers[app->builder_layer_count++] = all[i];
  return KC_OK;
}

static KcResult load_cell_ink(KcApp *app, int64_t concept_id) {
  for (size_t i = 0; i < KC_APP_LAYERS; ++i)
    kc_ink_clear(&app->cell_ink[i]);
  for (size_t i = 0; i < app->cell_count; ++i) {
    if (!app->cells[i].has_scene)
      continue;
    void *scene = NULL;
    size_t scene_size = 0;
    char text[KC_TEXT_CAP];
    bool visible = false;
    int sort_key = 0;
    KcResult result = kc_db_read_cell(
        app->db, app->deck_id, concept_id, app->cells[i].layer_id, text,
        sizeof(text), &scene, &scene_size, &visible, &sort_key);
    if (result != KC_OK)
      return result;
    char error[128];
    bool decoded = kc_scene_decode_ink(scene, scene_size, &app->cell_ink[i],
                                       error, sizeof(error));
    free(scene);
    if (!decoded) {
      snprintf(app->error, sizeof(app->error), "%s", error);
      return KC_ERR_CORRUPT;
    }
  }
  return KC_OK;
}

static KcResult app_error(KcApp *app, KcResult result) {
  const char *message = kc_db_error(app->db);
  snprintf(app->error, sizeof(app->error), "%s",
           message && *message ? message : "An internal invariant failed");
  app->screen = KC_SCREEN_ERROR;
  return result;
}

static KcResult load_card(KcApp *app, int64_t now_ms) {
  KcResult result = KC_OK;
  while (app->queue_index < app->queue_count) {
    result = kc_db_get_card_layers(app->db,
                             app->queue[app->queue_index].concept_id,
                             app->cells, KC_APP_LAYERS, &app->cell_count);
    if (result != KC_OK)
      return app_error(app, result);
    result = load_cell_ink(app, app->queue[app->queue_index].concept_id);
    if (result != KC_OK)
      return app_error(app, result);
    KcQueuePolicy policy = app->session_mode == KC_SESSION_REVIEW
                               ? KC_QUEUE_SCHEDULED
                               : KC_QUEUE_ALL_ELIGIBLE;
    result = kc_db_list_study_outputs(
        app->db, app->profile_id, app->queue[app->queue_index].concept_id,
        now_ms, app->include_new, policy, app->outputs, KC_APP_LAYERS,
        &app->output_count);
    if (result != KC_OK)
      return app_error(app, result);
    if (app->output_count)
      break;
    app->queue_index++;
  }
  if (app->queue_index >= app->queue_count) {
    app->screen = KC_SCREEN_SESSION_DONE;
    app->cell_count = 0;
    return KC_OK;
  }
  app->card_concept_id = app->queue[app->queue_index].concept_id;
  app->explore_stacked = app->queue[app->queue_index].stacked;
  for (size_t i = 0; i < KC_APP_LAYERS; ++i)
    kc_ink_clear(&app->attempts[i]);
  memset(app->attempt_text, 0, sizeof(app->attempt_text));
  app->active_input = 0;
  app->active_output = 0;
  app->active_cell = 0;
  app->rated_output_count = 0;
  memset(app->pending_ratings, 0, sizeof(app->pending_ratings));
  memset(app->output_rated, 0, sizeof(app->output_rated));
  app->attempt_pointer_active = false;
  app->pre_reveal_confidence = -1;
  app->shown_at_ms = now_ms;
  app->screen = KC_SCREEN_REVIEW_QUESTION;
  return KC_OK;
}

KcResult kc_app_open(KcApp *app, KcDb *db) {
  if (!app || !db)
    return KC_ERR_ARGUMENT;
  memset(app, 0, sizeof(*app));
  for (size_t i = 0; i < KC_APP_LAYERS; ++i)
    kc_ink_init(&app->attempts[i]);
  for (size_t i = 0; i < KC_APP_LAYERS; ++i)
    kc_ink_init(&app->cell_ink[i]);
  kc_ink_init(&app->editor_ink);
  app->db = db;
  app->session_limit = 20;
  app->session_mode = KC_SESSION_REVIEW;
  app->include_new = true;
  app->shuffle = true;
  app->pre_reveal_confidence = -1;
  KcResult result =
      kc_db_list_decks(db, 0, app->decks, KC_DECK_PAGE, &app->deck_count);
  if (result != KC_OK)
    return app_error(app, result);
  KcDeckRow next_deck;
  size_t next_count = 0;
  result = kc_db_list_decks(db, KC_DECK_PAGE, &next_deck, 1, &next_count);
  if (result != KC_OK)
    return app_error(app, result);
  app->deck_has_next = next_count > 0;
  app->screen = KC_SCREEN_DECKS;
  return KC_OK;
}

KcResult kc_app_page_decks(KcApp *app, int direction) {
  if (!app || !app->db || (direction != -1 && direction != 1))
    return KC_ERR_ARGUMENT;
  int offset = app->deck_offset + direction * KC_DECK_PAGE;
  if (offset < 0)
    offset = 0;
  KcDeckRow rows[KC_DECK_PAGE];
  size_t count = 0;
  KcResult result = kc_db_list_decks(app->db, offset, rows, KC_DECK_PAGE,
                                     &count);
  if (result != KC_OK)
    return app_error(app, result);
  if (!count && direction > 0)
    return KC_ERR_NOT_FOUND;
  memcpy(app->decks, rows, count * sizeof(*rows));
  app->deck_count = count;
  app->deck_offset = offset;
  KcDeckRow next_row;
  size_t next_count = 0;
  result = kc_db_list_decks(app->db, offset + KC_DECK_PAGE, &next_row, 1,
                            &next_count);
  if (result != KC_OK)
    return app_error(app, result);
  app->deck_has_next = next_count > 0;
  return KC_OK;
}

void kc_app_close(KcApp *app) {
  if (!app)
    return;
  for (size_t i = 0; i < KC_APP_LAYERS; ++i)
    kc_ink_destroy(&app->attempts[i]);
  for (size_t i = 0; i < KC_APP_LAYERS; ++i)
    kc_ink_destroy(&app->cell_ink[i]);
  kc_ink_destroy(&app->editor_ink);
  clear_card_drafts(app);
  memset(app, 0, sizeof(*app));
}

KcResult kc_app_select_deck(KcApp *app, int64_t deck_id) {
  if (!app || !app->db)
    return KC_ERR_ARGUMENT;
  bool found = false;
  for (size_t i = 0; i < app->deck_count; ++i)
    if (app->decks[i].deck_id == deck_id) {
      found = true;
      snprintf(app->deck_title, sizeof(app->deck_title), "%s",
               app->decks[i].title);
    }
  if (!found)
    return KC_ERR_NOT_FOUND;
  app->deck_id = deck_id;
  app->screen = KC_SCREEN_DECK_HOME;
  return KC_OK;
}

KcResult kc_app_open_study(KcApp *app) {
  if (!app || !app->db || app->deck_id <= 0)
    return KC_ERR_ARGUMENT;
  app->profile_offset = 0;
  KcResult result = kc_db_list_profiles(app->db, app->deck_id, 0,
                                        app->profiles, KC_PROFILE_PAGE,
                                        &app->profile_count);
  if (result != KC_OK)
    return app_error(app, result);
  KcProfileRow next_profile;
  size_t next_count = 0;
  result = kc_db_list_profiles(app->db, app->deck_id, KC_PROFILE_PAGE,
                               &next_profile, 1, &next_count);
  if (result != KC_OK)
    return app_error(app, result);
  app->profile_has_next = next_count > 0;
  app->screen = KC_SCREEN_PROFILES;
  return KC_OK;
}

KcResult kc_app_open_deck_settings(KcApp *app) {
  if (!app || !app->db || app->deck_id <= 0)
    return KC_ERR_ARGUMENT;
  KcResult result = kc_db_list_layers(app->db, app->deck_id, app->deck_layers,
                                      KC_APP_LAYERS, &app->deck_layer_count);
  if (result != KC_OK)
    return app_error(app, result);
  app->deck_layer_offset = 0;
  app->screen = KC_SCREEN_DECK_SETTINGS;
  return KC_OK;
}

KcResult kc_app_cycle_layer_default_mode(KcApp *app, size_t index) {
  if (!app || app->screen != KC_SCREEN_DECK_SETTINGS ||
      index >= app->deck_layer_count)
    return KC_ERR_ARGUMENT;
  KcLayerRow *layer = &app->deck_layers[index];
  if (!layer->content_enabled)
    return KC_ERR_ARGUMENT;
  KcEditorMode next =
      (KcEditorMode)(((int)layer->default_editor_mode + 1) % 3);
  KcResult result = kc_db_update_layer(app->db, app->deck_id, layer->layer_id,
                                       layer->label, next);
  if (result != KC_OK)
    return app_error(app, result);
  layer->default_editor_mode = next;
  return KC_OK;
}

KcResult kc_app_page_profiles(KcApp *app, int direction) {
  if (!app || !app->db || (direction != -1 && direction != 1))
    return KC_ERR_ARGUMENT;
  int offset = app->profile_offset + direction * KC_PROFILE_PAGE;
  if (offset < 0)
    offset = 0;
  KcProfileRow rows[KC_PROFILE_PAGE];
  size_t count = 0;
  KcResult result = kc_db_list_profiles(app->db, app->deck_id, offset, rows,
                                        KC_PROFILE_PAGE, &count);
  if (result != KC_OK)
    return app_error(app, result);
  if (!count && direction > 0)
    return KC_ERR_NOT_FOUND;
  memcpy(app->profiles, rows, count * sizeof(*rows));
  app->profile_count = count;
  app->profile_offset = offset;
  KcProfileRow next_row;
  size_t next_count = 0;
  result = kc_db_list_profiles(app->db, app->deck_id,
                               offset + KC_PROFILE_PAGE, &next_row, 1,
                               &next_count);
  if (result != KC_OK)
    return app_error(app, result);
  app->profile_has_next = next_count > 0;
  return KC_OK;
}

static KcResult query_explore(KcApp *app, int offset, KcConceptRow *rows,
                              size_t capacity, size_t *count) {
  return app->explore_query[0]
             ? kc_db_search_concepts(app->db, app->deck_id, app->explore_query,
                                     offset, rows, capacity, count)
             : kc_db_list_concepts(app->db, app->deck_id, offset, rows,
                                   capacity, count);
}

static KcResult load_explore_page(KcApp *app, int offset) {
  KcConceptRow rows[KC_APP_PAGE];
  size_t count = 0;
  KcResult result =
      query_explore(app, offset, rows, KC_APP_PAGE, &count);
  if (result != KC_OK)
    return app_error(app, result);
  KcConceptRow next_concept;
  size_t next_count = 0;
  result = query_explore(app, offset + KC_APP_PAGE, &next_concept, 1,
                         &next_count);
  if (result != KC_OK)
    return app_error(app, result);
  memcpy(app->explore_concepts, rows, count * sizeof(*rows));
  app->explore_count = count;
  app->explore_offset = offset;
  app->explore_has_next = next_count > 0;
  result = kc_db_count_concepts(app->db, app->deck_id, app->explore_query,
                                &app->explore_total);
  return result == KC_OK ? KC_OK : app_error(app, result);
}

KcResult kc_app_open_explore(KcApp *app) {
  if (!app || !app->db || app->deck_id <= 0)
    return KC_ERR_ARGUMENT;
  KcResult result = load_explore_page(app, 0);
  if (result != KC_OK)
    return result;
  app->screen = KC_SCREEN_EXPLORE_LIST;
  return KC_OK;
}

KcResult kc_app_clear_search(KcApp *app) {
  if (!app || !app->db)
    return KC_ERR_ARGUMENT;
  app->explore_query[0] = '\0';
  KcResult result = load_explore_page(app, 0);
  if (result == KC_OK)
    app->screen = KC_SCREEN_EXPLORE_LIST;
  return result;
}

KcResult kc_app_page_explore(KcApp *app, int direction) {
  if (!app || !app->db || (direction != -1 && direction != 1))
    return KC_ERR_ARGUMENT;
  int offset = app->explore_offset + direction * KC_APP_PAGE;
  if (offset < 0)
    offset = 0;
  if (direction > 0 && !app->explore_has_next)
    return KC_ERR_NOT_FOUND;
  return load_explore_page(app, offset);
}

KcResult kc_app_select_explore_concept(KcApp *app, int64_t concept_id) {
  if (!app || !app->db || concept_id <= 0)
    return KC_ERR_ARGUMENT;
  bool found = false;
  for (size_t i = 0; i < app->explore_count; ++i)
    if (app->explore_concepts[i].concept_id == concept_id) {
      found = true;
      app->explore_stacked = app->explore_concepts[i].stacked;
    }
  if (!found)
    return KC_ERR_NOT_FOUND;
  if (!navigation_push(app))
    return KC_ERR_CONFLICT;
  KcResult result = kc_db_get_card_layers(app->db, concept_id, app->cells,
                                    KC_APP_LAYERS, &app->cell_count);
  if (result != KC_OK) {
    (void)navigation_pop(app);
    return app_error(app, result);
  }
  result = load_cell_ink(app, concept_id);
  if (result != KC_OK) {
    (void)navigation_pop(app);
    return app_error(app, result);
  }
  app->card_concept_id = concept_id;
  app->full_card = false;
  app->active_cell = 0;
  app->stack_offset = 0;
  app->screen = KC_SCREEN_CARD_VIEW;
  return KC_OK;
}

void kc_app_select_cell(KcApp *app, size_t index) {
  if (app && index < app->cell_count)
    app->active_cell = index;
}

KcResult kc_app_toggle_explore_layout(KcApp *app) {
  if (!app || (app->screen != KC_SCREEN_CARD_VIEW &&
               app->screen != KC_SCREEN_CARD_EDITOR) ||
      app->card_concept_id <= 0)
    return KC_ERR_ARGUMENT;
  if (app->screen == KC_SCREEN_CARD_EDITOR) {
    app->explore_stacked = !app->explore_stacked;
    app->card_editor_layout_dirty =
        app->explore_stacked != app->card_editor_original_stacked;
    app->stack_offset = 0;
    return KC_OK;
  }
  const char *mode = app->explore_stacked ? "focus" : "stack";
  KcResult result = kc_db_set_concept_layout(
      app->db, app->deck_id, app->card_concept_id, mode);
  if (result != KC_OK)
    return app_error(app, result);
  app->explore_stacked = !app->explore_stacked;
  app->stack_offset = 0;
  for (size_t i = 0; i < app->explore_count; ++i)
    if (app->explore_concepts[i].concept_id == app->card_concept_id)
      app->explore_concepts[i].stacked = app->explore_stacked;
  return KC_OK;
}

KcResult kc_app_open_card_editor(KcApp *app) {
  if (!app || (app->screen != KC_SCREEN_CARD_VIEW &&
               app->screen != KC_SCREEN_REVIEW_ANSWER) ||
      app->card_concept_id <= 0)
    return KC_ERR_ARGUMENT;
  if (!navigation_push(app))
    return KC_ERR_CONFLICT;
  clear_card_drafts(app);
  for (size_t i = 0; i < app->cell_count; ++i) {
    app->card_drafts[i].visible = app->cells[i].visible;
    app->card_drafts[i].sort_key = app->cells[i].sort_key;
    app->card_drafts[i].editor_mode = app->cells[i].editor_mode;
    app->card_drafts[i].text_x = app->cells[i].text_x;
    app->card_drafts[i].text_y = app->cells[i].text_y;
    app->card_drafts[i].text_centered = app->cells[i].text_centered;
  }
  app->card_editor_original_stacked = app->explore_stacked;
  app->screen = KC_SCREEN_CARD_EDITOR;
  app->card_editor_offset = 0;
  return KC_OK;
}

KcResult kc_app_open_full_card(KcApp *app) {
  if (!app || app->screen != KC_SCREEN_REVIEW_ANSWER ||
      app->queue_index >= app->queue_count)
    return KC_ERR_ARGUMENT;
  if (!navigation_push(app))
    return KC_ERR_CONFLICT;
  app->card_concept_id = app->queue[app->queue_index].concept_id;
  app->full_card = true;
  app->active_cell = 0;
  app->stack_offset = 0;
  app->screen = KC_SCREEN_CARD_VIEW;
  return KC_OK;
}

KcResult kc_app_toggle_cell_visible(KcApp *app, size_t index) {
  if (!app || app->screen != KC_SCREEN_CARD_EDITOR || index >= app->cell_count)
    return KC_ERR_ARGUMENT;
  bool visible = !app->cells[index].visible;
  if (!visible) {
    size_t visible_count = 0;
    for (size_t i = 0; i < app->cell_count; ++i)
      visible_count += app->cells[i].visible ? 1U : 0U;
    if (visible_count <= 1U) {
      snprintf(app->error, sizeof(app->error),
               "Keep at least one layer visible");
      return KC_OK;
    }
  }
  app->cells[index].visible = visible;
  app->card_drafts[index].visible = visible;
  app->card_drafts[index].visibility_dirty = true;
  app->error[0] = '\0';
  return KC_OK;
}

KcResult kc_app_save_card_editor(KcApp *app) {
  if (!app || app->screen != KC_SCREEN_CARD_EDITOR ||
      app->card_concept_id <= 0)
    return KC_ERR_ARGUMENT;
  KcResult result = kc_db_begin(app->db);
  if (result != KC_OK)
    return result;
  for (size_t i = 0; i < app->cell_count && result == KC_OK; ++i) {
    KcCellDraft *draft = &app->card_drafts[i];
    if (draft->content_dirty) {
      KcCellWrite cell = {
          .plain_text = draft->text,
          .scene = draft->scene,
          .scene_size = draft->scene_size,
          .scene_version = draft->scene ? KC_SCENE_VERSION : 0,
          .visible = draft->visible,
          .sort_key = draft->sort_key,
          .text_x = draft->text_x,
          .text_y = draft->text_y,
          .text_centered = draft->text_centered,
          .editor_mode = draft->editor_mode,
      };
      result = kc_db_put_cell(app->db, app->deck_id, app->card_concept_id,
                              app->cells[i].layer_id, &cell);
    } else if (draft->visibility_dirty) {
      if (app->cells[i].has_cell) {
        result = kc_db_set_cell_visible(app->db, app->deck_id,
                                        app->card_concept_id,
                                        app->cells[i].layer_id,
                                        draft->visible);
      } else {
        KcCellWrite cell = {
            .plain_text = NULL,
            .visible = draft->visible,
            .sort_key = draft->sort_key,
            .text_x = draft->text_x,
            .text_y = draft->text_y,
            .text_centered = draft->text_centered,
            .editor_mode = draft->editor_mode,
        };
        result = kc_db_put_cell(app->db, app->deck_id, app->card_concept_id,
                                app->cells[i].layer_id, &cell);
      }
    }
  }
  if (result == KC_OK && app->card_editor_layout_dirty)
    result = kc_db_set_concept_layout(app->db, app->deck_id,
                                      app->card_concept_id,
                                      app->explore_stacked ? "stack" : "focus");
  if (result == KC_OK)
    result = kc_db_commit(app->db);
  if (result != KC_OK) {
    kc_db_rollback(app->db);
    snprintf(app->error, sizeof(app->error), "%s",
             kc_db_error(app->db)[0] ? kc_db_error(app->db)
                                     : "Could not save this card");
    return result;
  }
  clear_card_drafts(app);
  app->last_operation_id = 0;
  app->has_last_rating = false;
  result = kc_db_get_card_layers(app->db, app->card_concept_id, app->cells,
                                 KC_APP_LAYERS, &app->cell_count);
  if (result == KC_OK)
    result = load_cell_ink(app, app->card_concept_id);
  if (result != KC_OK)
    return app_error(app, result);
  if (!navigation_pop(app))
    return app_error(app, KC_ERR_INVARIANT);
  return KC_OK;
}

void kc_app_cancel_card_editor(KcApp *app) {
  if (!app || app->screen != KC_SCREEN_CARD_EDITOR)
    return;
  app->explore_stacked = app->card_editor_original_stacked;
  clear_card_drafts(app);
  KcResult result = kc_db_get_card_layers(app->db, app->card_concept_id,
                                          app->cells, KC_APP_LAYERS,
                                          &app->cell_count);
  if (result == KC_OK)
    result = load_cell_ink(app, app->card_concept_id);
  if (result != KC_OK) {
    app_error(app, result);
    return;
  }
  if (!navigation_pop(app))
    app->screen = KC_SCREEN_CARD_VIEW;
}

void kc_app_page_stack(KcApp *app, int direction) {
  if (!app || (direction != -1 && direction != 1))
    return;
  int page_size = app->full_card ? KC_FULL_CARD_PAGE : KC_STACK_PAGE;
  int next = app->stack_offset + direction * page_size;
  if (next < 0)
    next = 0;
  app->stack_offset = next;
}

KcResult kc_app_open_text_reader(KcApp *app, int64_t layer_id) {
  if (!app || layer_id <= 0)
    return KC_ERR_ARGUMENT;
  bool found = false;
  for (size_t i = 0; i < app->cell_count; ++i)
    if (app->cells[i].layer_id == layer_id && app->cells[i].has_text)
      found = true;
  if (!found)
    return KC_ERR_NOT_FOUND;
  if (!navigation_push(app))
    return KC_ERR_CONFLICT;
  app->text_reader_layer_id = layer_id;
  app->text_reader_page = 0;
  app->screen = KC_SCREEN_TEXT_READER;
  return KC_OK;
}

void kc_app_page_text(KcApp *app, int direction) {
  if (!app || app->screen != KC_SCREEN_TEXT_READER ||
      (direction != -1 && direction != 1))
    return;
  int next = app->text_reader_page + direction;
  if (next >= 0)
    app->text_reader_page = next;
}

void kc_app_exit_session(KcApp *app) {
  if (!app)
    return;
  for (size_t i = 0; i < KC_APP_LAYERS; ++i)
    kc_ink_clear(&app->attempts[i]);
  app->queue_count = 0;
  app->queue_index = 0;
  app->cell_count = 0;
  app->last_operation_id = 0;
  app->has_last_rating = false;
  memset(app->operation_history, 0, sizeof(app->operation_history));
  memset(app->remembered_history, 0, sizeof(app->remembered_history));
  memset(app->completed_history, 0, sizeof(app->completed_history));
  KcResult result = load_profile_definition(app);
  if (result != KC_OK) {
    app_error(app, result);
    return;
  }
  app->screen = KC_SCREEN_SESSION_SETUP;
}

void kc_app_request_confirmation(KcApp *app, KcConfirmation confirmation) {
  if (!app || confirmation == KC_CONFIRM_NONE)
    return;
  app->confirmation_return_screen = app->screen;
  app->confirmation = confirmation;
  app->screen = KC_SCREEN_CONFIRM;
}

void kc_app_cancel_confirmation(KcApp *app) {
  if (!app || app->screen != KC_SCREEN_CONFIRM)
    return;
  app->screen = app->confirmation_return_screen;
  app->confirmation = KC_CONFIRM_NONE;
}

void kc_app_confirm(KcApp *app) {
  if (!app || app->screen != KC_SCREEN_CONFIRM)
    return;
  KcConfirmation confirmation = app->confirmation;
  app->confirmation = KC_CONFIRM_NONE;
  if (confirmation == KC_CONFIRM_EXIT_APP) {
    app->quit_requested = true;
    return;
  }
  if (confirmation == KC_CONFIRM_EXIT_SESSION) {
    app->screen = app->confirmation_return_screen;
    kc_app_exit_session(app);
  }
}

void kc_app_confirm_session_exit(KcApp *app, KcSessionExit destination) {
  if (!app || app->screen != KC_SCREEN_CONFIRM ||
      app->confirmation != KC_CONFIRM_EXIT_SESSION ||
      destination < KC_SESSION_EXIT_SETUP || destination > KC_SESSION_EXIT_APP)
    return;
  app->confirmation = KC_CONFIRM_NONE;
  if (destination == KC_SESSION_EXIT_APP) {
    app->quit_requested = true;
    return;
  }
  kc_app_exit_session(app);
  if (destination == KC_SESSION_EXIT_HOME)
    app->screen = KC_SCREEN_DECKS;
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
  KcResult result = load_profile_definition(app);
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
  memset(app->operation_history, 0, sizeof(app->operation_history));
  memset(app->remembered_history, 0, sizeof(app->remembered_history));
  memset(app->completed_history, 0, sizeof(app->completed_history));
  KcQueuePolicy policy = app->session_mode == KC_SESSION_REVIEW
                             ? KC_QUEUE_SCHEDULED
                             : KC_QUEUE_ALL_ELIGIBLE;
  KcResult result = kc_db_study_queue(
      app->db, app->profile_id, now_ms, include_new, policy, limit, app->queue,
      KC_APP_SESSION, &app->queue_count);
  if (result != KC_OK)
    return app_error(app, result);
  if (app->shuffle && app->queue_count > 1) {
    uint64_t state = (uint64_t)now_ms ^ (uint64_t)app->profile_id;
    size_t start = 0;
    while (start < app->queue_count) {
      size_t end = start + 1;
      while (end < app->queue_count &&
             app->queue[end].band == app->queue[start].band)
        end++;
      for (size_t i = end; i > start + 1; --i) {
        state ^= state << 13;
        state ^= state >> 7;
        state ^= state << 17;
        size_t j = start + (size_t)(state % (i - start));
        KcConceptRow temporary = app->queue[i - 1];
        app->queue[i - 1] = app->queue[j];
        app->queue[j] = temporary;
      }
      start = end;
    }
  }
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
      rating < KC_RATING_FORGOT || rating > KC_RATING_EASY)
    return KC_ERR_ARGUMENT;
  if (app->active_output >= app->output_count ||
      app->output_rated[app->active_output])
    return KC_ERR_INVARIANT;
  app->pending_ratings[app->active_output] = rating;
  app->output_rated[app->active_output] = true;
  app->rated_output_count++;
  if (app->rated_output_count < app->output_count) {
    for (size_t i = 0; i < app->output_count; ++i)
      if (!app->output_rated[i]) {
        app->active_output = i;
        break;
      }
    return KC_OK;
  }
  bool all_remembered = true;
  for (size_t i = 0; i < app->output_count; ++i)
    if (app->pending_ratings[i] == KC_RATING_FORGOT)
      all_remembered = false;
  if (app->session_mode != KC_SESSION_REVIEW) {
    size_t completed_index = app->queue_index;
    app->answered++;
    if (all_remembered)
      app->remembered++;
    app->last_operation_id = 0;
    app->last_rating = all_remembered ? KC_RATING_EASY : KC_RATING_FORGOT;
    app->has_last_rating = true;
    app->completed_history[completed_index] = true;
    app->remembered_history[completed_index] = all_remembered;
    app->queue_index++;
    return load_card(app, now_ms);
  }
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
    KcRating output_rating = app->pending_ratings[i];
    transition->after =
        kc_schedule_output(&transition->before, transition->before_exists,
                           output_rating, now_ms, cell->revision);
    transition->event_kind = "rating";
    transition->rating = output_rating;
    transition->confidence = app->pre_reveal_confidence;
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
  size_t completed_index = app->queue_index;
  app->answered++;
  if (all_remembered)
    app->remembered++;
  app->last_rating = all_remembered ? KC_RATING_EASY : KC_RATING_FORGOT;
  app->has_last_rating = true;
  app->operation_history[completed_index] = app->last_operation_id;
  app->completed_history[completed_index] = true;
  app->remembered_history[completed_index] = all_remembered;
  app->queue_index++;
  return load_card(app, now_ms);
}

static KcResult rewind_previous_card(KcApp *app, int64_t now_ms) {
  if (!app || app->queue_index == 0)
    return KC_ERR_NOT_FOUND;
  size_t target = app->queue_index;
  do {
    target--;
  } while (target > 0 && !app->completed_history[target]);
  if (!app->completed_history[target])
    return KC_ERR_NOT_FOUND;
  int64_t operation = app->operation_history[target];
  if (app->session_mode == KC_SESSION_REVIEW) {
    if (operation <= 0)
      return KC_ERR_NOT_FOUND;
    KcResult result = kc_db_undo_operation(app->db, operation, now_ms);
    if (result != KC_OK)
      return result;
  }
  if (app->completed_history[target] && app->answered > 0)
    app->answered--;
  if (app->remembered_history[target] && app->remembered > 0)
    app->remembered--;
  app->operation_history[target] = 0;
  app->completed_history[target] = false;
  app->remembered_history[target] = false;
  app->queue_index = target;
  app->has_last_rating = target > 0 && app->completed_history[target - 1];
  app->last_rating = app->has_last_rating && app->remembered_history[target - 1]
                         ? KC_RATING_EASY
                         : KC_RATING_FORGOT;
  app->last_operation_id = target > 0 ? app->operation_history[target - 1] : 0;
  return load_card(app, now_ms);
}

KcResult kc_app_undo(KcApp *app, int64_t now_ms) {
  if (!app || app->last_operation_id <= 0)
    return KC_ERR_NOT_FOUND;
  return rewind_previous_card(app, now_ms);
}

KcResult kc_app_previous_card(KcApp *app, int64_t now_ms) {
  if (!app || app->screen != KC_SCREEN_REVIEW_QUESTION)
    return KC_ERR_ARGUMENT;
  return rewind_previous_card(app, now_ms);
}

void kc_app_back(KcApp *app) {
  if (!app)
    return;
  switch (app->screen) {
  case KC_SCREEN_NAME_ENTRY:
  case KC_SCREEN_PROFILE_BUILDER:
    app->screen = app->name_return_screen;
    break;
  case KC_SCREEN_EDITOR:
    kc_app_cancel_editor(app);
    break;
  case KC_SCREEN_ATTEMPT_KEYBOARD:
    app->screen = KC_SCREEN_REVIEW_QUESTION;
    break;
  case KC_SCREEN_LAYER_PICKER:
    kc_app_close_layer_picker(app);
    break;
  case KC_SCREEN_CONFIRM:
    kc_app_cancel_confirmation(app);
    break;
  case KC_SCREEN_REVIEW_ANSWER:
    app->active_output = 0;
    app->rated_output_count = 0;
    memset(app->pending_ratings, 0, sizeof(app->pending_ratings));
    memset(app->output_rated, 0, sizeof(app->output_rated));
    app->screen = KC_SCREEN_REVIEW_QUESTION;
    break;
  case KC_SCREEN_SESSION_SETUP:
    app->screen = KC_SCREEN_PROFILES;
    break;
  case KC_SCREEN_PROFILES:
  case KC_SCREEN_EXPLORE_LIST:
    app->screen = KC_SCREEN_DECK_HOME;
    break;
  case KC_SCREEN_DECK_SETTINGS:
    app->screen = KC_SCREEN_DECK_HOME;
    break;
  case KC_SCREEN_CARD_VIEW:
    if (!navigation_pop(app))
      app->screen = KC_SCREEN_EXPLORE_LIST;
    break;
  case KC_SCREEN_CARD_EDITOR:
    kc_app_cancel_card_editor(app);
    break;
  case KC_SCREEN_TEXT_READER:
    if (!navigation_pop(app))
      app->screen = KC_SCREEN_CARD_VIEW;
    break;
  case KC_SCREEN_DECK_HOME:
    app->screen = KC_SCREEN_DECKS;
    break;
  case KC_SCREEN_SESSION_DONE: {
    KcResult result = load_profile_definition(app);
    if (result != KC_OK) {
      app_error(app, result);
      break;
    }
    app->screen = KC_SCREEN_SESSION_SETUP;
    break;
  }
  default:
    break;
  }
}

void kc_app_select_input(KcApp *app, size_t index) {
  if (app && index < app->input_count)
    app->active_input = index;
}

void kc_app_select_output(KcApp *app, size_t index) {
  if (app && index < app->output_count)
    app->active_output = index;
}

static int clamp_int(int value, int low, int high) {
  if (value < low)
    return low;
  if (value > high)
    return high;
  return value;
}

bool kc_app_handle_attempt_pointer(KcApp *app, const KcPointerEvent *event,
                                   KcRect *dirty) {
  if (!app || !event || app->screen != KC_SCREEN_REVIEW_QUESTION ||
      app->active_output >= app->output_count ||
      event->tool == KC_POINTER_FINGER)
    return false;
  KcRect canvas = {KC_ATTEMPT_X, KC_ATTEMPT_Y, KC_ATTEMPT_WIDTH,
                   KC_ATTEMPT_HEIGHT};
  bool inside = event->x >= canvas.x && event->y >= canvas.y &&
                event->x < canvas.x + canvas.width &&
                event->y < canvas.y + canvas.height;
  KcInkDocument *document = &app->attempts[app->active_output];
  int radius = KC_CARD_INK_SIZE * 3;
  if (event->tool == KC_POINTER_ERASER) {
    if (!inside)
      return false;
    bool changed =
        kc_ink_erase_strokes(document, event->x, event->y, radius) > 0;
    if (changed && dirty)
      *dirty = canvas;
    return changed;
  }
  uint16_t pressure = (uint16_t)clamp_int(event->pressure, 0, 65535);
  if (event->phase == KC_POINTER_DOWN && inside) {
    app->attempt_pointer_active =
        kc_ink_begin_stroke(document, event->x, event->y, pressure,
                            KC_CARD_INK_COLOR, KC_CARD_INK_SIZE,
                            KC_CARD_INK_STYLE, KC_CARD_INK_PRESSURE);
    app->attempt_started_ms = event->timestamp_ms;
  } else if (event->phase == KC_POINTER_MOVE && app->attempt_pointer_active) {
    uint64_t elapsed = event->timestamp_ms - app->attempt_started_ms;
    kc_ink_add_point(document, event->x, event->y, pressure,
                     (uint16_t)(elapsed > UINT16_MAX ? UINT16_MAX : elapsed));
  } else if (event->phase == KC_POINTER_UP && app->attempt_pointer_active) {
    if (inside)
      kc_ink_add_point(document, event->x, event->y, pressure, 0);
    kc_ink_end_stroke(document);
    app->attempt_pointer_active = false;
  } else {
    return false;
  }
  if (dirty)
    *dirty = canvas;
  return true;
}

KcResult kc_app_open_editor(KcApp *app, int64_t layer_id) {
  if (!app || !app->db || layer_id <= 0)
    return KC_ERR_ARGUMENT;
  int64_t concept_id = (app->screen == KC_SCREEN_CARD_VIEW ||
                        app->screen == KC_SCREEN_CARD_EDITOR)
                           ? app->card_concept_id
                           : (app->queue_index < app->queue_count
                                  ? app->queue[app->queue_index].concept_id
                                  : 0);
  if (concept_id <= 0)
    return KC_ERR_ARGUMENT;
  const KcCellRow *selected = NULL;
  app->editor_mode = KC_EDITOR_MIXED;
  app->editor_text_x = 500;
  app->editor_text_y = 400;
  app->editor_text_centered = true;
  for (size_t i = 0; i < app->cell_count; ++i)
    if (app->cells[i].layer_id == layer_id) {
      selected = &app->cells[i];
      app->editor_mode = app->cells[i].editor_mode;
      app->editor_text_x = app->cells[i].text_x;
      app->editor_text_y = app->cells[i].text_y;
      app->editor_text_centered = app->cells[i].text_centered;
    }
  if (!selected)
    return KC_ERR_NOT_FOUND;
  void *scene = NULL;
  size_t scene_size = 0;
  bool scene_owned = false;
  bool visible = true;
  int sort_key = 0;
  char text[KC_TEXT_CAP];
  text[0] = '\0';
  visible = selected->visible;
  sort_key = selected->sort_key;
  KcResult result = KC_OK;
  size_t selected_index = (size_t)(selected - app->cells);
  KcCellDraft *draft = &app->card_drafts[selected_index];
  bool editing_card_draft =
      app->screen == KC_SCREEN_CARD_EDITOR && draft->content_dirty;
  if (editing_card_draft) {
    snprintf(text, sizeof(text), "%s", draft->text);
    scene = draft->scene;
    scene_size = draft->scene_size;
    visible = draft->visible;
    sort_key = draft->sort_key;
    app->editor_mode = draft->editor_mode;
    app->editor_text_x = draft->text_x;
    app->editor_text_y = draft->text_y;
    app->editor_text_centered = draft->text_centered;
  } else if (selected->has_cell) {
    result = kc_db_read_cell(app->db, app->deck_id, concept_id, layer_id, text,
                             sizeof(text), &scene, &scene_size, &visible,
                             &sort_key);
    if (result != KC_OK)
      return app_error(app, result);
    scene_owned = true;
  }
  if (app->screen == KC_SCREEN_CARD_EDITOR)
    visible = draft->visible;
  kc_ink_clear(&app->editor_ink);
  if (scene) {
    char error[128];
    if (!kc_scene_decode_ink(scene, scene_size, &app->editor_ink, error,
                             sizeof(error))) {
      if (scene_owned)
        free(scene);
      snprintf(app->error, sizeof(app->error), "%s", error);
      app->screen = KC_SCREEN_ERROR;
      return KC_ERR_CORRUPT;
    }
    if (scene_owned)
      free(scene);
  }
  snprintf(app->editor_text, sizeof(app->editor_text), "%s", text);
  app->editor_layer_id = layer_id;
  app->editor_concept_id = concept_id;
  app->editor_visible = visible;
  app->editor_sort_key = sort_key;
  if (!navigation_push(app)) {
    kc_ink_clear(&app->editor_ink);
    return KC_ERR_CONFLICT;
  }
  app->editor_pointer_active = false;
  app->editor_positioning_text = false;
  app->editor_pointer_is_text = false;
  app->keyboard_visible = false;
  app->screen = KC_SCREEN_EDITOR;
  return KC_OK;
}

KcResult kc_app_save_editor(KcApp *app) {
  if (!app || app->screen != KC_SCREEN_EDITOR || app->editor_concept_id <= 0)
    return KC_ERR_ARGUMENT;
  uint8_t *scene = NULL;
  size_t scene_size = 0;
  if (kc_ink_has_content(&app->editor_ink)) {
    char error[128];
    if (!kc_scene_encode_ink(&app->editor_ink, &scene, &scene_size, error,
                             sizeof(error))) {
      snprintf(app->error, sizeof(app->error), "%s", error);
      return KC_ERR_INVARIANT;
    }
  }
  int64_t concept_id = app->editor_concept_id;
  KcCellWrite cell = {.plain_text = app->editor_text,
                      .scene = scene,
                      .scene_size = scene_size,
                      .scene_version = scene ? KC_SCENE_VERSION : 0,
                      .visible = app->editor_visible,
                      .sort_key = app->editor_sort_key,
                      .text_x = app->editor_text_x,
                      .text_y = app->editor_text_y,
                      .text_centered = app->editor_text_centered,
                      .editor_mode = app->editor_mode};
  bool card_draft = app->navigation_depth &&
                    app->navigation[app->navigation_depth - 1U].screen ==
                        KC_SCREEN_CARD_EDITOR;
  if (card_draft) {
    size_t index = cell_index_for_layer(app, app->editor_layer_id);
    if (index >= app->cell_count) {
      free(scene);
      return KC_ERR_NOT_FOUND;
    }
    KcCellDraft *draft = &app->card_drafts[index];
    free(draft->scene);
    draft->scene = scene;
    draft->scene_size = scene_size;
    draft->content_dirty = true;
    draft->visible = app->editor_visible;
    draft->sort_key = app->editor_sort_key;
    draft->editor_mode = app->editor_mode;
    draft->text_x = app->editor_text_x;
    draft->text_y = app->editor_text_y;
    draft->text_centered = app->editor_text_centered;
    snprintf(draft->text, sizeof(draft->text), "%s", app->editor_text);
    KcCellRow *row = &app->cells[index];
    snprintf(row->text, sizeof(row->text), "%s", app->editor_text);
    row->has_text = app->editor_text[0] != '\0';
    row->has_scene = scene != NULL;
    row->visible = app->editor_visible;
    row->sort_key = app->editor_sort_key;
    row->editor_mode = app->editor_mode;
    row->text_x = app->editor_text_x;
    row->text_y = app->editor_text_y;
    row->text_centered = app->editor_text_centered;
    kc_ink_clear(&app->cell_ink[index]);
    if (scene) {
      char error[128];
      if (!kc_scene_decode_ink(scene, scene_size, &app->cell_ink[index], error,
                               sizeof(error))) {
        snprintf(app->error, sizeof(app->error), "%s", error);
        return KC_ERR_CORRUPT;
      }
    }
    if (!navigation_pop(app))
      return KC_ERR_INVARIANT;
    return KC_OK;
  }
  KcResult result = kc_db_put_cell(app->db, app->deck_id, concept_id,
                                   app->editor_layer_id, &cell);
  free(scene);
  if (result != KC_OK)
    return app_error(app, result);
  /* A content edit invalidates learning state for this task. Undo is deliberately
     session-local, so an older rating must not resurrect pre-edit state. */
  app->last_operation_id = 0;
  app->has_last_rating = false;
  result = kc_db_get_card_layers(app->db, concept_id, app->cells, KC_APP_LAYERS,
                           &app->cell_count);
  if (result != KC_OK)
    return app_error(app, result);
  result = load_cell_ink(app, concept_id);
  if (result != KC_OK)
    return app_error(app, result);
  if (!navigation_pop(app))
    return app_error(app, KC_ERR_INVARIANT);
  return KC_OK;
}

void kc_app_cancel_editor(KcApp *app) {
  if (app && app->screen == KC_SCREEN_EDITOR) {
    kc_ink_clear(&app->editor_ink);
    if (!navigation_pop(app))
      app->screen = KC_SCREEN_CARD_EDITOR;
  }
}

bool kc_app_handle_editor_pointer(KcApp *app, const KcPointerEvent *event,
                                  KcRect *dirty) {
  if (!app || !event || app->screen != KC_SCREEN_EDITOR ||
      app->editor_mode == KC_EDITOR_TEXT)
    return false;
  KcRect canvas = {KC_EDITOR_X, KC_EDITOR_Y, KC_EDITOR_WIDTH,
                   app->keyboard_visible ? 400 : KC_EDITOR_HEIGHT};
  bool inside = event->x >= canvas.x && event->y >= canvas.y &&
                event->x < canvas.x + canvas.width &&
                event->y < canvas.y + canvas.height;
  if (app->editor_positioning_text) {
    if (!inside || event->phase == KC_POINTER_PROXIMITY)
      return false;
    app->editor_pointer_is_text = true;
    app->editor_text_x =
        clamp_int((event->x - canvas.x) * 1000 / canvas.width, 0, 1000);
    app->editor_text_y =
        clamp_int((event->y - canvas.y) * 1000 / canvas.height, 0, 1000);
    if (event->phase == KC_POINTER_UP)
      app->editor_positioning_text = false;
    if (dirty)
      *dirty = canvas;
    return true;
  }
  if (event->tool == KC_POINTER_FINGER)
    return false;
  if (event->phase == KC_POINTER_DOWN)
    app->editor_pointer_is_text = false;
  int radius = KC_CARD_INK_SIZE * 3;
  if (event->tool == KC_POINTER_ERASER) {
    if (!inside)
      return false;
    bool changed = kc_ink_erase_strokes(&app->editor_ink, event->x, event->y,
                                        radius) > 0;
    if (changed && dirty)
      *dirty = canvas;
    return changed;
  }
  uint16_t pressure = (uint16_t)clamp_int(event->pressure, 0, 65535);
  if (event->phase == KC_POINTER_DOWN && inside) {
    app->editor_pointer_active =
        kc_ink_begin_stroke(&app->editor_ink, event->x, event->y, pressure,
                            KC_CARD_INK_COLOR, KC_CARD_INK_SIZE,
                            KC_CARD_INK_STYLE, KC_CARD_INK_PRESSURE);
    app->editor_started_ms = event->timestamp_ms;
  } else if (event->phase == KC_POINTER_MOVE && app->editor_pointer_active) {
    uint64_t elapsed = event->timestamp_ms - app->editor_started_ms;
    kc_ink_add_point(&app->editor_ink, event->x, event->y, pressure,
                     (uint16_t)(elapsed > UINT16_MAX ? UINT16_MAX : elapsed));
  } else if (event->phase == KC_POINTER_UP && app->editor_pointer_active) {
    if (inside)
      kc_ink_add_point(&app->editor_ink, event->x, event->y, pressure, 0);
    kc_ink_end_stroke(&app->editor_ink);
    app->editor_pointer_active = false;
  } else {
    return false;
  }
  if (dirty)
    *dirty = canvas;
  return true;
}

void kc_app_place_editor_text(KcApp *app) {
  if (app && app->screen == KC_SCREEN_EDITOR &&
      app->editor_mode == KC_EDITOR_MIXED)
    app->editor_positioning_text = !app->editor_positioning_text;
}

void kc_app_toggle_editor_text_alignment(KcApp *app) {
  if (app && app->screen == KC_SCREEN_EDITOR &&
      app->editor_mode != KC_EDITOR_INK)
    app->editor_text_centered = !app->editor_text_centered;
}

void kc_app_cycle_editor_mode(KcApp *app) {
  if (!app || app->screen != KC_SCREEN_EDITOR)
    return;
  app->editor_mode = (KcEditorMode)(((int)app->editor_mode + 1) % 3);
  app->keyboard_visible = false;
  app->editor_positioning_text = false;
  app->editor_pointer_active = false;
}

void kc_app_finish_pointer(KcApp *app) {
  if (!app)
    return;
  if (app->attempt_pointer_active && app->active_output < app->output_count) {
    kc_ink_end_stroke(&app->attempts[app->active_output]);
    app->attempt_pointer_active = false;
  }
  if (app->editor_pointer_active) {
    kc_ink_end_stroke(&app->editor_ink);
    app->editor_pointer_active = false;
  }
}

bool kc_app_editor_insert_text(KcApp *app, const char *utf8) {
  if (!app || (app->screen != KC_SCREEN_EDITOR &&
               app->screen != KC_SCREEN_NAME_ENTRY &&
               app->screen != KC_SCREEN_ATTEMPT_KEYBOARD) ||
      !utf8)
    return false;
  if (app->screen == KC_SCREEN_EDITOR &&
      app->editor_mode == KC_EDITOR_INK)
    return false;
  char *target = app->screen == KC_SCREEN_EDITOR
                     ? app->editor_text
                     : (app->screen == KC_SCREEN_ATTEMPT_KEYBOARD
                            ? app->attempt_text[app->active_output]
                            : app->create_text);
  size_t capacity = app->screen == KC_SCREEN_EDITOR
                        ? sizeof(app->editor_text)
                        : (app->screen == KC_SCREEN_ATTEMPT_KEYBOARD
                               ? sizeof(app->attempt_text[0])
                               : sizeof(app->create_text));
  size_t current = strlen(target);
  size_t added = strlen(utf8);
  if (current + added >= capacity)
    return false;
  memcpy(target + current, utf8, added + 1U);
  if (app->screen == KC_SCREEN_NAME_ENTRY)
    app->error[0] = '\0';
  return added > 0;
}

bool kc_app_editor_backspace(KcApp *app) {
  if (!app || (app->screen != KC_SCREEN_EDITOR &&
               app->screen != KC_SCREEN_NAME_ENTRY &&
               app->screen != KC_SCREEN_ATTEMPT_KEYBOARD))
    return false;
  char *target = app->screen == KC_SCREEN_EDITOR
                     ? app->editor_text
                     : (app->screen == KC_SCREEN_ATTEMPT_KEYBOARD
                            ? app->attempt_text[app->active_output]
                            : app->create_text);
  size_t length = strlen(target);
  if (!length)
    return false;
  size_t start = length - 1;
  while (start > 0 && ((unsigned char)target[start] & 0xc0U) == 0x80U)
    start--;
  target[start] = '\0';
  return true;
}

void kc_app_toggle_keyboard(KcApp *app) {
  if (app && (app->screen == KC_SCREEN_EDITOR ||
              app->screen == KC_SCREEN_NAME_ENTRY))
    app->keyboard_visible = !app->keyboard_visible;
}

void kc_app_set_keyboard_layout(KcApp *app, int layout) {
  if (!app || !kc_keyboard_layout(layout))
    return;
  app->keyboard_layout = layout;
  app->keyboard_page = 0;
  app->keyboard_shift = false;
  app->keyboard_layout_open = false;
}

void kc_app_cycle_keyboard_page(KcApp *app) {
  if (!app)
    return;
  size_t count = kc_keyboard_page_count(app->keyboard_layout);
  if (!count)
    return;
  app->keyboard_page = (app->keyboard_page + 1) % (int)count;
  app->keyboard_shift = false;
}

void kc_app_open_keyboard_layout(KcApp *app) {
  if (app && (app->screen == KC_SCREEN_EDITOR ||
              app->screen == KC_SCREEN_NAME_ENTRY ||
              app->screen == KC_SCREEN_ATTEMPT_KEYBOARD))
    app->keyboard_layout_open = true;
}

void kc_app_close_keyboard_layout(KcApp *app) {
  if (app)
    app->keyboard_layout_open = false;
}

void kc_app_toggle_keyboard_shift(KcApp *app) {
  if (app && (app->screen == KC_SCREEN_EDITOR ||
              app->screen == KC_SCREEN_NAME_ENTRY ||
              app->screen == KC_SCREEN_ATTEMPT_KEYBOARD))
    app->keyboard_shift = !app->keyboard_shift;
}

void kc_app_open_attempt_keyboard(KcApp *app) {
  if (!app || app->active_output >= app->output_count)
    return;
  app->keyboard_shift = false;
  app->screen = KC_SCREEN_ATTEMPT_KEYBOARD;
}

void kc_app_clear_attempt(KcApp *app) {
  if (!app || app->active_output >= app->output_count)
    return;
  kc_ink_clear(&app->attempts[app->active_output]);
  app->attempt_text[app->active_output][0] = '\0';
}

bool kc_app_undo_ink(KcApp *app) {
  if (!app)
    return false;
  if (app->screen == KC_SCREEN_REVIEW_QUESTION &&
      app->active_output < app->output_count)
    return kc_ink_undo_last_stroke(&app->attempts[app->active_output]);
  if (app->screen == KC_SCREEN_EDITOR)
    return kc_ink_undo_last_stroke(&app->editor_ink);
  return false;
}

void kc_app_close_attempt_keyboard(KcApp *app) {
  if (app && app->screen == KC_SCREEN_ATTEMPT_KEYBOARD)
    app->screen = KC_SCREEN_REVIEW_QUESTION;
}

void kc_app_open_layer_picker(KcApp *app, KcLayerTarget target) {
  if (!app || target < KC_LAYER_TARGET_INPUT || target > KC_LAYER_TARGET_CELL)
    return;
  app->layer_picker_return_screen = app->screen;
  app->layer_picker_target = target;
  size_t active = target == KC_LAYER_TARGET_INPUT
                      ? app->active_input
                  : target == KC_LAYER_TARGET_OUTPUT ? app->active_output
                                                     : app->active_cell;
  app->layer_picker_offset = (int)(active / 10U * 10U);
  app->screen = KC_SCREEN_LAYER_PICKER;
}

void kc_app_close_layer_picker(KcApp *app) {
  if (app && app->screen == KC_SCREEN_LAYER_PICKER)
    app->screen = app->layer_picker_return_screen;
}

KcResult kc_app_begin_name_task(KcApp *app, KcNameTask task,
                                int64_t target_layer_id) {
  if (!app || !app->db || task < KC_NAME_NEW_DECK || task > KC_NAME_SEARCH)
    return KC_ERR_ARGUMENT;
  if (task != KC_NAME_NEW_DECK && app->deck_id <= 0)
    return KC_ERR_ARGUMENT;
  if ((task == KC_NAME_RENAME_LAYER || task == KC_NAME_ADD_SUBLAYER) &&
      target_layer_id <= 0)
    return KC_ERR_ARGUMENT;
  app->name_task = task;
  app->name_target_layer_id = target_layer_id;
  app->name_return_screen = app->screen;
  app->create_text[0] = '\0';
  if (task == KC_NAME_RENAME_DECK) {
    snprintf(app->create_text, sizeof(app->create_text), "%s",
             app->deck_title);
  } else if (task == KC_NAME_RENAME_LAYER) {
    for (size_t i = 0; i < app->deck_layer_count; ++i)
      if (app->deck_layers[i].layer_id == target_layer_id)
        snprintf(app->create_text, sizeof(app->create_text), "%s",
                 app->deck_layers[i].label);
  } else if (task == KC_NAME_SEARCH && app->explore_query[0]) {
    snprintf(app->create_text, sizeof(app->create_text), "%s",
             app->explore_query);
  }
  app->error[0] = '\0';
  app->keyboard_visible = true;
  app->keyboard_shift = false;
  app->screen = KC_SCREEN_NAME_ENTRY;
  return KC_OK;
}

static KcResult rollback_error(KcApp *app, KcResult result) {
  kc_db_rollback(app->db);
  return app_error(app, result);
}

KcResult kc_app_submit_name(KcApp *app, int64_t now_ms) {
  if (!app || app->screen != KC_SCREEN_NAME_ENTRY)
    return KC_ERR_ARGUMENT;
  if (!app->create_text[0]) {
    snprintf(app->error, sizeof(app->error), "Enter a name");
    return KC_OK;
  }
  app->error[0] = '\0';
  char key[KC_KEY_CAP];
  KcResult result;
  if (app->name_task == KC_NAME_NEW_PROFILE) {
    result = load_builder_content_layers(app);
    if (result != KC_OK)
      return app_error(app, result);
    if (app->builder_layer_count < 2)
      return app_error(app, KC_ERR_INVARIANT);
    memset(app->builder_inputs, 0, sizeof(app->builder_inputs));
    memset(app->builder_outputs, 0, sizeof(app->builder_outputs));
    app->builder_offset = 0;
    app->builder_inputs[0] = true;
    app->builder_outputs[1] = true;
    app->builder_editing = false;
    app->builder_profile_id = 0;
    app->keyboard_visible = false;
    app->screen = KC_SCREEN_PROFILE_BUILDER;
    return KC_OK;
  }
  if (app->name_task == KC_NAME_SEARCH) {
    snprintf(app->explore_query, sizeof(app->explore_query), "%s",
             app->create_text);
    result = load_explore_page(app, 0);
    if (result != KC_OK)
      return result;
    app->screen = KC_SCREEN_EXPLORE_LIST;
    return KC_OK;
  }
  if (app->name_task == KC_NAME_RENAME_DECK) {
    result = kc_db_update_deck(app->db, app->deck_id, app->create_text);
    if (result != KC_OK)
      return app_error(app, result);
    snprintf(app->deck_title, sizeof(app->deck_title), "%s", app->create_text);
    app->screen = KC_SCREEN_DECK_SETTINGS;
    return KC_OK;
  }
  if (app->name_task == KC_NAME_ADD_LAYER ||
      app->name_task == KC_NAME_ADD_GROUP ||
      app->name_task == KC_NAME_ADD_SUBLAYER) {
    if (app->deck_layer_count >= KC_APP_LAYERS) {
      snprintf(app->error, sizeof(app->error),
               "This deck has reached its layer limit");
      return KC_OK;
    }
    int sort = app->deck_layer_count
                   ? app->deck_layers[app->deck_layer_count - 1U].sort_key + 100
                   : 100;
    int64_t layer_id = 0;
    snprintf(key, sizeof(key), "user-layer-%lld", (long long)now_ms);
    int64_t parent = app->name_task == KC_NAME_ADD_SUBLAYER
                         ? app->name_target_layer_id
                         : 0;
    bool content = app->name_task != KC_NAME_ADD_GROUP;
    result = kc_db_create_layer(app->db, app->deck_id, key, app->create_text,
                                parent, content, KC_EDITOR_MIXED, sort,
                                &layer_id);
    if (result != KC_OK)
      return app_error(app, result);
    return kc_app_open_deck_settings(app);
  }
  if (app->name_task == KC_NAME_RENAME_LAYER) {
    KcLayerRow *target = NULL;
    for (size_t i = 0; i < app->deck_layer_count; ++i)
      if (app->deck_layers[i].layer_id == app->name_target_layer_id)
        target = &app->deck_layers[i];
    if (!target)
      return app_error(app, KC_ERR_NOT_FOUND);
    result = kc_db_update_layer(app->db, app->deck_id, target->layer_id,
                                app->create_text, target->default_editor_mode);
    if (result != KC_OK)
      return app_error(app, result);
    return kc_app_open_deck_settings(app);
  }
  result = kc_db_begin(app->db);
  if (result != KC_OK)
    return app_error(app, result);
  if (app->name_task == KC_NAME_NEW_DECK) {
    int64_t deck = 0, prompt = 0, answer = 0, profile = 0;
    snprintf(key, sizeof(key), "user-deck-%lld", (long long)now_ms);
    result = kc_db_create_deck(app->db, key, app->create_text, &deck);
    if (result == KC_OK)
      result = kc_db_create_layer(app->db, deck, "prompt", "Prompt",
                                  0, true, KC_EDITOR_MIXED, 100, &prompt);
    if (result == KC_OK)
      result = kc_db_create_layer(app->db, deck, "answer", "Answer",
                                  0, true, KC_EDITOR_MIXED, 200, &answer);
    if (result == KC_OK)
      result = kc_db_create_profile(app->db, deck, "default", "Default",
                                    100, &profile);
    if (result == KC_OK)
      result = kc_db_add_profile_layer(app->db, deck, profile, "input", prompt,
                                       100);
    if (result == KC_OK)
      result = kc_db_add_profile_layer(app->db, deck, profile, "output",
                                       answer, 100);
    if (result == KC_OK)
      result = kc_db_validate_profile(app->db, profile);
    if (result != KC_OK)
      return rollback_error(app, result);
    result = kc_db_commit(app->db);
    if (result != KC_OK)
      return rollback_error(app, result);
    result = kc_db_list_decks(app->db, 0, app->decks, KC_DECK_PAGE,
                              &app->deck_count);
    if (result != KC_OK)
      return app_error(app, result);
    app->deck_offset = 0;
    KcDeckRow next_deck;
    size_t next_count = 0;
    result = kc_db_list_decks(app->db, KC_DECK_PAGE, &next_deck, 1,
                              &next_count);
    if (result != KC_OK)
      return app_error(app, result);
    app->deck_has_next = next_count > 0;
    app->deck_id = deck;
    snprintf(app->deck_title, sizeof(app->deck_title), "%s",
             app->create_text);
    app->screen = KC_SCREEN_DECK_HOME;
    return KC_OK;
  }

  int64_t concept = 0;
  snprintf(key, sizeof(key), "user-card-%lld", (long long)now_ms);
  result = kc_db_create_concept(app->db, app->deck_id, key, app->create_text,
                                "concept", 1, &concept);
  if (result == KC_OK)
    result = load_builder_content_layers(app);
  for (size_t i = 0; result == KC_OK && i < app->builder_layer_count; ++i)
    result = kc_db_put_cell(
        app->db, app->deck_id, concept, app->builder_layers[i].layer_id,
        &(KcCellWrite){.visible = true,
                       .sort_key = app->builder_layers[i].sort_key,
                       .text_x = 500,
                       .text_y = 400,
                       .text_centered = true,
                       .editor_mode =
                           app->builder_layers[i].default_editor_mode});
  if (result != KC_OK)
    return rollback_error(app, result);
  result = kc_db_commit(app->db);
  if (result != KC_OK)
    return rollback_error(app, result);
  app->explore_offset = 0;
  result = kc_db_list_concepts(app->db, app->deck_id, 0,
                               app->explore_concepts, KC_APP_PAGE,
                               &app->explore_count);
  if (result != KC_OK)
    return app_error(app, result);
  KcConceptRow next_concept;
  size_t next_count = 0;
  result = kc_db_list_concepts(app->db, app->deck_id, KC_APP_PAGE,
                               &next_concept, 1, &next_count);
  if (result != KC_OK)
    return app_error(app, result);
  app->explore_has_next = next_count > 0;
  result = kc_db_count_concepts(app->db, app->deck_id, NULL,
                                &app->explore_total);
  if (result != KC_OK)
    return app_error(app, result);
  result = kc_db_get_card_layers(app->db, concept, app->cells, KC_APP_LAYERS,
                           &app->cell_count);
  if (result != KC_OK)
    return app_error(app, result);
  app->card_concept_id = concept;
  app->explore_stacked = false;
  app->active_cell = 0;
  app->screen = KC_SCREEN_CARD_VIEW;
  result = load_cell_ink(app, concept);
  if (result != KC_OK)
    return app_error(app, result);
  return KC_OK;
}

void kc_app_toggle_builder_layer(KcApp *app, size_t index, bool output) {
  if (!app || app->screen != KC_SCREEN_PROFILE_BUILDER ||
      index >= app->builder_layer_count)
    return;
  bool *selected = output ? app->builder_outputs : app->builder_inputs;
  bool *opposite = output ? app->builder_inputs : app->builder_outputs;
  selected[index] = !selected[index];
  if (selected[index])
    opposite[index] = false;
  app->error[0] = '\0';
}

KcResult kc_app_save_profile(KcApp *app, int64_t now_ms) {
  if (!app || app->screen != KC_SCREEN_PROFILE_BUILDER)
    return KC_ERR_ARGUMENT;
  size_t input_count = 0, output_count = 0;
  for (size_t i = 0; i < app->builder_layer_count; ++i) {
    input_count += app->builder_inputs[i] ? 1U : 0U;
    output_count += app->builder_outputs[i] ? 1U : 0U;
  }
  if (!input_count || !output_count) {
    snprintf(app->error, sizeof(app->error),
             "Select at least one prompt and one answer");
    return KC_OK;
  }
  app->error[0] = '\0';
  int64_t input_ids[KC_APP_LAYERS], output_ids[KC_APP_LAYERS];
  size_t input_index = 0, output_index = 0;
  for (size_t i = 0; i < app->builder_layer_count; ++i) {
    if (app->builder_inputs[i])
      input_ids[input_index++] = app->builder_layers[i].layer_id;
    if (app->builder_outputs[i])
      output_ids[output_index++] = app->builder_layers[i].layer_id;
  }
  if (app->builder_editing) {
    KcResult edited = kc_db_redefine_profile(
        app->db, app->builder_profile_id, input_ids, input_count, output_ids,
        output_count);
    if (edited != KC_OK)
      return app_error(app, edited);
    edited = kc_db_list_profile_layers(app->db, app->builder_profile_id,
                                       "input", app->inputs, KC_APP_LAYERS,
                                       &app->input_count);
    if (edited == KC_OK)
      edited = kc_db_list_profile_layers(app->db, app->builder_profile_id,
                                         "output", app->outputs,
                                         KC_APP_LAYERS, &app->output_count);
    if (edited != KC_OK)
      return app_error(app, edited);
    app->screen = KC_SCREEN_SESSION_SETUP;
    return KC_OK;
  }
  KcResult result = kc_db_begin(app->db);
  if (result != KC_OK)
    return app_error(app, result);
  char key[KC_KEY_CAP];
  snprintf(key, sizeof(key), "user-path-%lld", (long long)now_ms);
  int64_t profile = 0;
  result = kc_db_create_profile(app->db, app->deck_id, key, app->create_text,
                                1000, &profile);
  int input_sort = 100, output_sort = 100;
  for (size_t i = 0; result == KC_OK && i < app->builder_layer_count; ++i) {
    if (app->builder_inputs[i]) {
      result = kc_db_add_profile_layer(app->db, app->deck_id, profile, "input",
                                       app->builder_layers[i].layer_id,
                                       input_sort);
      input_sort += 100;
    }
    if (result == KC_OK && app->builder_outputs[i]) {
      result = kc_db_add_profile_layer(app->db, app->deck_id, profile,
                                       "output",
                                       app->builder_layers[i].layer_id,
                                       output_sort);
      output_sort += 100;
    }
  }
  if (result == KC_OK)
    result = kc_db_validate_profile(app->db, profile);
  if (result != KC_OK)
    return rollback_error(app, result);
  result = kc_db_commit(app->db);
  if (result != KC_OK)
    return rollback_error(app, result);
  result = kc_db_list_profiles(app->db, app->deck_id, 0, app->profiles,
                               KC_PROFILE_PAGE, &app->profile_count);
  if (result != KC_OK)
    return app_error(app, result);
  app->profile_offset = 0;
  KcProfileRow next_profile;
  size_t next_count = 0;
  result = kc_db_list_profiles(app->db, app->deck_id, KC_PROFILE_PAGE,
                               &next_profile, 1, &next_count);
  if (result != KC_OK)
    return app_error(app, result);
  app->profile_has_next = next_count > 0;
  app->screen = KC_SCREEN_PROFILES;
  return KC_OK;
}

KcResult kc_app_edit_profile(KcApp *app) {
  if (!app || !app->db || app->profile_id <= 0 ||
      app->screen != KC_SCREEN_SESSION_SETUP)
    return KC_ERR_ARGUMENT;
  KcResult result = load_builder_content_layers(app);
  if (result != KC_OK)
    return app_error(app, result);
  memset(app->builder_inputs, 0, sizeof(app->builder_inputs));
  memset(app->builder_outputs, 0, sizeof(app->builder_outputs));
  for (size_t i = 0; i < app->builder_layer_count; ++i) {
    for (size_t j = 0; j < app->input_count; ++j)
      if (app->builder_layers[i].layer_id == app->inputs[j].layer_id)
        app->builder_inputs[i] = true;
    for (size_t j = 0; j < app->output_count; ++j)
      if (app->builder_layers[i].layer_id == app->outputs[j].layer_id)
        app->builder_outputs[i] = true;
  }
  app->builder_offset = 0;
  app->builder_editing = true;
  app->builder_profile_id = app->profile_id;
  app->name_return_screen = KC_SCREEN_SESSION_SETUP;
  app->screen = KC_SCREEN_PROFILE_BUILDER;
  return KC_OK;
}

void kc_app_set_pre_reveal_confidence(KcApp *app, int confidence) {
  if (app && app->screen == KC_SCREEN_REVIEW_QUESTION && confidence >= 0 &&
      confidence <= 3)
    app->pre_reveal_confidence = confidence;
}

void kc_app_change_session_limit(KcApp *app, int delta) {
  if (app && delta)
    app->session_limit = clamp_int(app->session_limit + delta, 1,
                                   KC_APP_SESSION);
}

void kc_app_set_session_mode(KcApp *app, KcSessionMode mode) {
  if (app && mode >= KC_SESSION_REVIEW && mode <= KC_SESSION_EXAM)
    app->session_mode = mode;
}

void kc_app_toggle_include_new(KcApp *app) {
  if (app)
    app->include_new = !app->include_new;
}

void kc_app_toggle_shuffle(KcApp *app) {
  if (app)
    app->shuffle = !app->shuffle;
}
