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
  if (!strcmp(argv[4], "setup") || !strcmp(argv[4], "question") ||
      !strcmp(argv[4], "answer")) {
    if (!app.profile_count ||
        kc_app_select_profile(&app, app.profiles[0].profile_id) != KC_OK)
      return 1;
  }
  if (!strcmp(argv[4], "question") || !strcmp(argv[4], "answer")) {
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
