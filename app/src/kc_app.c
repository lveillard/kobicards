#include "kc_app.h"
#include "kc_scene.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const uint32_t INK_PALETTE[] = {
    0xff000000U, 0xff343a40U, 0xffb8203aU, 0xffb86f00U,
    0xff00784cU, 0xff1769aaU, 0xff7040c4U, 0xff8f3f71U,
};

static KcResult app_error(KcApp *app, KcResult result);

static KcResult save_ink_preferences(KcApp *app, int64_t now_ms) {
  KcInkPreferences preferences = {
      app->ink_tool,       app->ink_style, app->ink_color_index,
      app->pressure_mode, app->brush_size,
  };
  KcResult result =
      kc_db_set_ink_preferences(app->db, &preferences, now_ms);
  return result == KC_OK ? KC_OK : app_error(app, result);
}

static KcResult app_error(KcApp *app, KcResult result) {
  const char *message = kc_db_error(app->db);
  snprintf(app->error, sizeof(app->error), "%s",
           message && *message ? message : "An internal invariant failed");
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
  for (size_t i = 0; i < KC_APP_LAYERS; ++i)
    kc_ink_clear(&app->attempts[i]);
  app->active_input = 0;
  app->active_output = 0;
  app->rated_output_count = 0;
  memset(app->pending_ratings, 0, sizeof(app->pending_ratings));
  app->attempt_pointer_active = false;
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
  kc_ink_init(&app->editor_ink);
  app->db = db;
  app->session_limit = 20;
  app->include_new = true;
  app->shuffle = true;
  app->brush_size = 5;
  app->ink_tool = 0;
  app->pressure_mode = 1;
  app->ink_style = 0;
  app->ink_color_index = 0;
  app->ink_color = 0xff000000U;
  KcInkPreferences preferences;
  KcResult result = kc_db_get_ink_preferences(db, &preferences);
  if (result != KC_OK)
    return app_error(app, result);
  app->ink_tool = preferences.tool;
  app->ink_style = (uint8_t)preferences.style;
  app->ink_color_index = (uint8_t)preferences.color;
  app->pressure_mode = preferences.pressure_mode;
  app->brush_size = (uint16_t)preferences.brush_size;
  if (app->ink_color_index >= sizeof(INK_PALETTE) / sizeof(INK_PALETTE[0]))
    app->ink_color_index = 0;
  app->ink_color = INK_PALETTE[app->ink_color_index];
  result = kc_db_list_decks(db, 0, app->decks, KC_APP_PAGE, &app->deck_count);
  if (result != KC_OK)
    return app_error(app, result);
  app->screen = KC_SCREEN_DECKS;
  return KC_OK;
}

void kc_app_close(KcApp *app) {
  if (!app)
    return;
  for (size_t i = 0; i < KC_APP_LAYERS; ++i)
    kc_ink_destroy(&app->attempts[i]);
  kc_ink_destroy(&app->editor_ink);
  memset(app, 0, sizeof(*app));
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
      rating < KC_RATING_FORGOT || rating > KC_RATING_INSTANT)
    return KC_ERR_ARGUMENT;
  if (app->active_output >= app->output_count ||
      app->rated_output_count != app->active_output)
    return KC_ERR_INVARIANT;
  app->pending_ratings[app->active_output] = rating;
  app->rated_output_count++;
  if (app->rated_output_count < app->output_count) {
    app->active_output = app->rated_output_count;
    return KC_OK;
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
  bool all_remembered = true;
  for (size_t i = 0; i < app->output_count; ++i)
    if (app->pending_ratings[i] == KC_RATING_FORGOT)
      all_remembered = false;
  if (all_remembered)
    app->remembered++;
  app->last_rating = all_remembered ? KC_RATING_INSTANT : KC_RATING_FORGOT;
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
  case KC_SCREEN_EDITOR:
    kc_app_cancel_editor(app);
    break;
  case KC_SCREEN_REVIEW_ANSWER:
    app->active_output = 0;
    app->rated_output_count = 0;
    memset(app->pending_ratings, 0, sizeof(app->pending_ratings));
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
  int radius = clamp_int(app->brush_size * 3, 12, 72);
  if (event->tool == KC_POINTER_ERASER || app->ink_tool != 0) {
    if (!inside)
      return false;
    bool pixel = event->tool != KC_POINTER_ERASER && app->ink_tool == 2;
    bool changed = (pixel ? kc_ink_erase_pixels(document, event->x, event->y,
                                                radius)
                          : kc_ink_erase_strokes(document, event->x, event->y,
                                                  radius)) > 0;
    if (changed && dirty)
      *dirty = canvas;
    return changed;
  }
  uint16_t pressure = (uint16_t)clamp_int(event->pressure, 0, 65535);
  if (event->phase == KC_POINTER_DOWN && inside) {
    app->attempt_pointer_active =
        kc_ink_begin_stroke(document, event->x, event->y, pressure,
                            app->ink_color, app->brush_size, app->ink_style,
                            (uint8_t)app->pressure_mode);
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
  if (!app || !app->db || app->queue_index >= app->queue_count || layer_id <= 0)
    return KC_ERR_ARGUMENT;
  int64_t concept_id = app->queue[app->queue_index].concept_id;
  void *scene = NULL;
  size_t scene_size = 0;
  bool visible = true;
  int sort_key = 0;
  char text[KC_TEXT_CAP];
  KcResult result =
      kc_db_read_cell(app->db, app->deck_id, concept_id, layer_id, text,
                      sizeof(text), &scene, &scene_size, &visible, &sort_key);
  if (result != KC_OK)
    return app_error(app, result);
  kc_ink_clear(&app->editor_ink);
  if (scene) {
    char error[128];
    if (!kc_scene_decode_ink(scene, scene_size, &app->editor_ink, error,
                             sizeof(error))) {
      free(scene);
      snprintf(app->error, sizeof(app->error), "%s", error);
      app->screen = KC_SCREEN_ERROR;
      return KC_ERR_CORRUPT;
    }
    free(scene);
  }
  snprintf(app->editor_text, sizeof(app->editor_text), "%s", text);
  app->editor_layer_id = layer_id;
  app->editor_visible = visible;
  app->editor_sort_key = sort_key;
  app->editor_return_screen = app->screen;
  app->editor_pointer_active = false;
  app->keyboard_visible = false;
  app->screen = KC_SCREEN_EDITOR;
  return KC_OK;
}

KcResult kc_app_save_editor(KcApp *app) {
  if (!app || app->screen != KC_SCREEN_EDITOR ||
      app->queue_index >= app->queue_count)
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
  int64_t concept_id = app->queue[app->queue_index].concept_id;
  KcResult result = kc_db_put_cell(
      app->db, app->deck_id, concept_id, app->editor_layer_id, app->editor_text,
      scene, scene_size, scene ? KC_SCENE_VERSION : 0, app->editor_visible,
      app->editor_sort_key);
  free(scene);
  if (result != KC_OK)
    return app_error(app, result);
  result = kc_db_get_cells(app->db, concept_id, app->cells, KC_APP_LAYERS,
                           &app->cell_count);
  if (result != KC_OK)
    return app_error(app, result);
  app->screen = app->editor_return_screen;
  return KC_OK;
}

void kc_app_cancel_editor(KcApp *app) {
  if (app && app->screen == KC_SCREEN_EDITOR) {
    kc_ink_clear(&app->editor_ink);
    app->screen = app->editor_return_screen;
  }
}

bool kc_app_handle_editor_pointer(KcApp *app, const KcPointerEvent *event,
                                  KcRect *dirty) {
  if (!app || !event || app->screen != KC_SCREEN_EDITOR ||
      event->tool == KC_POINTER_FINGER)
    return false;
  KcRect canvas = {KC_EDITOR_X, KC_EDITOR_Y, KC_EDITOR_WIDTH,
                   app->keyboard_visible ? 400 : KC_EDITOR_HEIGHT};
  bool inside = event->x >= canvas.x && event->y >= canvas.y &&
                event->x < canvas.x + canvas.width &&
                event->y < canvas.y + canvas.height;
  int radius = clamp_int(app->brush_size * 3, 12, 72);
  if (event->tool == KC_POINTER_ERASER || app->ink_tool != 0) {
    if (!inside)
      return false;
    bool pixel = event->tool != KC_POINTER_ERASER && app->ink_tool == 2;
    bool changed =
        (pixel ? kc_ink_erase_pixels(&app->editor_ink, event->x, event->y,
                                     radius)
               : kc_ink_erase_strokes(&app->editor_ink, event->x, event->y,
                                       radius)) > 0;
    if (changed && dirty)
      *dirty = canvas;
    return changed;
  }
  uint16_t pressure = (uint16_t)clamp_int(event->pressure, 0, 65535);
  if (event->phase == KC_POINTER_DOWN && inside) {
    app->editor_pointer_active =
        kc_ink_begin_stroke(&app->editor_ink, event->x, event->y, pressure,
                            app->ink_color, app->brush_size, app->ink_style,
                            (uint8_t)app->pressure_mode);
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

bool kc_app_editor_insert_text(KcApp *app, const char *utf8) {
  if (!app || app->screen != KC_SCREEN_EDITOR || !utf8)
    return false;
  size_t current = strlen(app->editor_text);
  size_t added = strlen(utf8);
  if (current + added >= sizeof(app->editor_text))
    return false;
  memcpy(app->editor_text + current, utf8, added + 1U);
  return added > 0;
}

bool kc_app_editor_backspace(KcApp *app) {
  if (!app || app->screen != KC_SCREEN_EDITOR)
    return false;
  size_t length = strlen(app->editor_text);
  if (!length)
    return false;
  size_t start = length - 1;
  while (start > 0 && ((unsigned char)app->editor_text[start] & 0xc0U) == 0x80U)
    start--;
  app->editor_text[start] = '\0';
  return true;
}

void kc_app_toggle_keyboard(KcApp *app) {
  if (app && app->screen == KC_SCREEN_EDITOR)
    app->keyboard_visible = !app->keyboard_visible;
}

void kc_app_cycle_keyboard_layout(KcApp *app) {
  if (app && app->screen == KC_SCREEN_EDITOR)
    app->keyboard_layout = (app->keyboard_layout + 1) % 3;
}

KcResult kc_app_set_ink_tool(KcApp *app, int tool, int64_t now_ms) {
  if (!app || tool < 0 || tool > 2)
    return KC_ERR_ARGUMENT;
  app->ink_tool = tool;
  return save_ink_preferences(app, now_ms);
}

KcResult kc_app_set_ink_style(KcApp *app, int style, int64_t now_ms) {
  if (!app || style < 0 || style > 4)
    return KC_ERR_ARGUMENT;
  app->ink_style = (uint8_t)style;
  return save_ink_preferences(app, now_ms);
}

KcResult kc_app_set_ink_pressure(KcApp *app, int mode, int64_t now_ms) {
  if (!app || mode < 0 || mode > 2)
    return KC_ERR_ARGUMENT;
  app->pressure_mode = mode;
  return save_ink_preferences(app, now_ms);
}

KcResult kc_app_set_ink_color(KcApp *app, int color, int64_t now_ms) {
  if (!app || color < 0 ||
      (size_t)color >= sizeof(INK_PALETTE) / sizeof(INK_PALETTE[0]))
    return KC_ERR_ARGUMENT;
  app->ink_color_index = (uint8_t)color;
  app->ink_color = INK_PALETTE[color];
  return save_ink_preferences(app, now_ms);
}

KcResult kc_app_change_brush_size(KcApp *app, int delta, int64_t now_ms) {
  if (!app || !delta)
    return KC_ERR_ARGUMENT;
  app->brush_size = (uint16_t)clamp_int(app->brush_size + delta, 1, 96);
  return save_ink_preferences(app, now_ms);
}

size_t kc_app_ink_palette_count(void) {
  return sizeof(INK_PALETTE) / sizeof(INK_PALETTE[0]);
}

uint32_t kc_app_ink_palette_color(size_t index) {
  return index < kc_app_ink_palette_count() ? INK_PALETTE[index]
                                             : INK_PALETTE[0];
}

void kc_app_change_session_limit(KcApp *app, int delta) {
  if (app && delta)
    app->session_limit = clamp_int(app->session_limit + delta, 1,
                                   KC_APP_SESSION);
}

void kc_app_toggle_include_new(KcApp *app) {
  if (app)
    app->include_new = !app->include_new;
}

void kc_app_toggle_shuffle(KcApp *app) {
  if (app)
    app->shuffle = !app->shuffle;
}
