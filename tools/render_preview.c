#include "kc_ui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void put_u16(FILE *file, unsigned value) {
  fputc(value & 255U, file);
  fputc((value >> 8U) & 255U, file);
}
static void put_u32(FILE *file, unsigned value) {
  put_u16(file, value & 65535U);
  put_u16(file, value >> 16U);
}

static int write_bmp(const char *path, const uint32_t *pixels) {
  FILE *file = fopen(path, "wb");
  if (!file)
    return 1;
  unsigned image_size = KC_SCREEN_WIDTH * KC_SCREEN_HEIGHT * 4U;
  fputs("BM", file);
  put_u32(file, 54U + image_size);
  put_u32(file, 0);
  put_u32(file, 54);
  put_u32(file, 40);
  put_u32(file, KC_SCREEN_WIDTH);
  put_u32(file, KC_SCREEN_HEIGHT);
  put_u16(file, 1);
  put_u16(file, 32);
  put_u32(file, 0);
  put_u32(file, image_size);
  put_u32(file, 2835);
  put_u32(file, 2835);
  put_u32(file, 0);
  put_u32(file, 0);
  for (int y = KC_SCREEN_HEIGHT - 1; y >= 0; --y)
    fwrite(pixels + (size_t)y * KC_SCREEN_WIDTH, 4, KC_SCREEN_WIDTH, file);
  int failed = ferror(file);
  fclose(file);
  return failed;
}

int main(int argc, char **argv) {
  if (argc != 6) {
    fprintf(stderr, "usage: %s DB FONT FALLBACK SCREEN OUT.bmp\n", argv[0]);
    return 2;
  }
  KcDb db;
  KcFonts fonts;
  KcApp app;
  KcUiFrame frame;
  if (kc_db_open(&db, argv[1], false) != KC_OK ||
      !kc_fonts_load(&fonts, argv[2], argv[3]) ||
      kc_app_open(&app, &db) != KC_OK)
    return 1;
  if (strcmp(argv[4], "decks")) {
    if (!app.deck_count ||
        kc_app_select_deck(&app, app.decks[0].deck_id) != KC_OK)
      return 1;
  }
  if (!strcmp(argv[4], "profiles") || !strcmp(argv[4], "setup") ||
      !strcmp(argv[4], "question") ||
      !strcmp(argv[4], "question-answered") || !strcmp(argv[4], "answer") ||
      !strcmp(argv[4], "session-exit") ||
      !strncmp(argv[4], "keyboard-", 9)) {
    if (kc_app_open_study(&app) != KC_OK)
      return 1;
    if (!app.profile_count ||
        kc_app_select_profile(&app, app.profiles[0].profile_id) != KC_OK)
      return 1;
  }
  if (!strcmp(argv[4], "explore") || !strcmp(argv[4], "card") ||
      !strcmp(argv[4], "full-card") ||
      !strcmp(argv[4], "editor") || !strcmp(argv[4], "newcard") ||
      !strcmp(argv[4], "layout") || !strcmp(argv[4], "picker") ||
      !strcmp(argv[4], "reader")) {
    if (kc_app_open_explore(&app) != KC_OK)
      return 1;
    if ((!strcmp(argv[4], "card") || !strcmp(argv[4], "full-card") ||
         !strcmp(argv[4], "editor") ||
         !strcmp(argv[4], "layout") || !strcmp(argv[4], "picker") ||
         !strcmp(argv[4], "reader")) &&
        (!app.explore_count ||
         kc_app_select_explore_concept(
             &app, app.explore_concepts[0].concept_id) != KC_OK))
      return 1;
    if (!strcmp(argv[4], "full-card"))
      app.full_card = true;
    if (!strcmp(argv[4], "layout") && kc_app_open_card_editor(&app) != KC_OK)
      return 1;
    if (!strcmp(argv[4], "picker"))
      kc_app_open_layer_picker(&app, KC_LAYER_TARGET_CELL);
    if (!strcmp(argv[4], "reader") &&
        (!app.cell_count ||
         kc_app_open_text_reader(&app, app.cells[0].layer_id) != KC_OK))
      return 1;
    if (!strcmp(argv[4], "editor") &&
        (!app.cell_count ||
         kc_app_open_editor(&app, app.cells[0].layer_id) != KC_OK))
      return 1;
  }
  if (!strcmp(argv[4], "newdeck")) {
    kc_app_back(&app);
    if (kc_app_begin_name_task(&app, KC_NAME_NEW_DECK, 0) != KC_OK)
      return 1;
  } else if (!strcmp(argv[4], "settings")) {
    if (kc_app_open_deck_settings(&app) != KC_OK)
      return 1;
  } else if (!strcmp(argv[4], "confirm")) {
    kc_app_request_confirmation(&app, KC_CONFIRM_EXIT_APP);
  } else if (!strcmp(argv[4], "newcard")) {
    if (kc_app_begin_name_task(&app, KC_NAME_NEW_CONCEPT, 0) != KC_OK)
      return 1;
  } else if (!strcmp(argv[4], "newpath") ||
             !strcmp(argv[4], "builder")) {
    if (kc_app_open_study(&app) != KC_OK ||
        kc_app_begin_name_task(&app, KC_NAME_NEW_PROFILE, 0) != KC_OK)
      return 1;
    if (!strcmp(argv[4], "builder")) {
      if (!kc_app_editor_insert_text(&app, "Custom recall") ||
          kc_app_submit_name(&app, 2000000000000LL) != KC_OK)
        return 1;
    }
  }
  if (!strcmp(argv[4], "question") ||
      !strcmp(argv[4], "question-answered") ||
      !strcmp(argv[4], "answer") || !strcmp(argv[4], "session-exit")) {
    KcResult result = kc_app_start_review(&app, 2000000000000LL, 20, true);
    if (result != KC_OK) {
      fprintf(stderr, "start review: %d %s\n", result, kc_db_error(&db));
      return 1;
    }
    if (app.screen == KC_SCREEN_SESSION_DONE) {
      fprintf(stderr, "start review: empty queue\n");
      return 1;
    }
    if (!strcmp(argv[4], "answer"))
      kc_app_reveal(&app);
    if (!strcmp(argv[4], "question-answered")) {
      KcRect dirty;
      KcPointerEvent down = {KC_POINTER_DOWN, KC_POINTER_PEN, 220, 850,
                             30000, 2000000000010LL};
      KcPointerEvent up = {KC_POINTER_UP, KC_POINTER_PEN, 520, 970,
                           30000, 2000000000020LL};
      if (!kc_app_handle_attempt_pointer(&app, &down, &dirty) ||
          !kc_app_handle_attempt_pointer(&app, &up, &dirty))
        return 1;
    }
    if (!strcmp(argv[4], "session-exit"))
      kc_app_request_confirmation(&app, KC_CONFIRM_EXIT_SESSION);
  }
  if (!strncmp(argv[4], "keyboard-", 9)) {
    KcResult result = kc_app_start_review(&app, 2000000000000LL, 20, true);
    if (result != KC_OK || app.screen == KC_SCREEN_SESSION_DONE)
      return 1;
    kc_app_open_attempt_keyboard(&app);
    if (!strcmp(argv[4], "keyboard-greek"))
      kc_app_set_keyboard_layout(&app, 1);
    else if (!strcmp(argv[4], "keyboard-japanese")) {
      kc_app_set_keyboard_layout(&app, 2);
      kc_app_cycle_keyboard_page(&app);
    } else if (!strcmp(argv[4], "keyboard-modal"))
      kc_app_open_keyboard_layout(&app);
  }
  uint32_t *pixels = calloc((size_t)KC_SCREEN_WIDTH * KC_SCREEN_HEIGHT, 4);
  if (!pixels || !kc_ui_render(&app, pixels, KC_SCREEN_WIDTH, &fonts, &frame))
    return 1;
  int result = write_bmp(argv[5], pixels);
  free(pixels);
  kc_fonts_destroy(&fonts);
  kc_app_close(&app);
  kc_db_close(&db);
  return result;
}
