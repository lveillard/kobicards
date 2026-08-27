#include "kc_panel.h"
#include "kc_ui.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <stdio.h>
#include <string.h>
#include <time.h>

static int study_day(void) {
  time_t value = time(NULL);
  struct tm local;
#ifdef _WIN32
  localtime_s(&local, &value);
#else
  localtime_r(&value, &local);
#endif
  return (local.tm_year + 1900) * 10000 + (local.tm_mon + 1) * 100 +
         local.tm_mday;
}

static bool render(KcApp *app, KcPanel *panel, KcFonts *fonts, KcUiFrame *frame,
                   SDL_Texture *texture, SDL_Renderer *renderer) {
  kc_panel_begin_event(panel);
  if (!kc_ui_render(app, panel->desired, KC_SCREEN_WIDTH, fonts, frame) ||
      !kc_panel_present(panel, &frame->refresh) || !kc_panel_end_event(panel)) {
    fprintf(stderr, "refresh contract violation at %d,%d %dx%d\n",
            panel->missed_pixels.x, panel->missed_pixels.y,
            panel->missed_pixels.width, panel->missed_pixels.height);
    return false;
  }
  if (!SDL_UpdateTexture(texture, NULL, panel->visible,
                         KC_SCREEN_WIDTH * (int)sizeof(uint32_t)))
    return false;
  SDL_RenderClear(renderer);
  SDL_RenderTexture(renderer, texture, NULL, NULL);
  SDL_RenderPresent(renderer);
  return true;
}

int main(int argc, char **argv) {
  if (argc != 4) {
    fprintf(stderr,
            "usage: %s kobicards.db NotoSans-Regular.ttf "
            "NotoSansCJKjp-Regular.otf\n",
            argv[0]);
    return 2;
  }
  KcDb db;
  KcFonts fonts;
  KcPanel panel;
  KcApp app;
  KcUiFrame frame;
  if (kc_db_open(&db, argv[1], false) != KC_OK ||
      kc_db_check(&db, false) != KC_OK) {
    fprintf(stderr, "database: %s\n", kc_db_error(&db));
    return 1;
  }
  if (!kc_fonts_load(&fonts, argv[2], argv[3]) ||
      !kc_panel_init(&panel, KC_SCREEN_WIDTH, KC_SCREEN_HEIGHT) ||
      kc_app_open(&app, &db) != KC_OK) {
    fprintf(stderr, "simulator initialization failed\n");
    return 1;
  }
  if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS)) {
    fprintf(stderr, "SDL: %s\n", SDL_GetError());
    return 1;
  }
  SDL_Window *window =
      SDL_CreateWindow("Kobicards simulator", 632, 840, SDL_WINDOW_RESIZABLE);
  SDL_Renderer *renderer = window ? SDL_CreateRenderer(window, NULL) : NULL;
  SDL_Texture *texture =
      renderer ? SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888,
                                   SDL_TEXTUREACCESS_STREAMING, KC_SCREEN_WIDTH,
                                   KC_SCREEN_HEIGHT)
               : NULL;
  if (!window || !renderer || !texture) {
    fprintf(stderr, "SDL window: %s\n", SDL_GetError());
    return 1;
  }
  SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_LINEAR);
  if (!render(&app, &panel, &fonts, &frame, texture, renderer))
    return 1;

  bool running = true;
  float pressure = 0.0f;
  while (running) {
    SDL_Event event;
    if (!SDL_WaitEvent(&event))
      continue;
    if (event.type == SDL_EVENT_QUIT) {
      running = false;
      continue;
    }
    if (event.type == SDL_EVENT_PEN_AXIS &&
        event.paxis.axis == SDL_PEN_AXIS_PRESSURE)
      pressure = event.paxis.value;
    float window_x = 0, window_y = 0;
    bool activate = false;
    if (event.type == SDL_EVENT_MOUSE_BUTTON_UP) {
      window_x = event.button.x;
      window_y = event.button.y;
      activate = true;
    } else if (event.type == SDL_EVENT_PEN_UP) {
      window_x = event.ptouch.x;
      window_y = event.ptouch.y;
      activate = true;
    }
    if (!activate)
      continue;
    int window_width, window_height;
    SDL_GetWindowSize(window, &window_width, &window_height);
    int x = (int)(window_x * KC_SCREEN_WIDTH /
                  (window_width > 0 ? window_width : 1));
    int y = (int)(window_y * KC_SCREEN_HEIGHT /
                  (window_height > 0 ? window_height : 1));
    const KcControl *control = kc_ui_hit_test(&frame, x, y);
    if (control) {
      int64_t now = (int64_t)SDL_GetTicks();
      KcResult result = kc_ui_activate(&app, control, now, study_day());
      if (result != KC_OK)
        fprintf(stderr, "action %s failed: %s\n", control->id,
                kc_db_error(&db));
      if (!render(&app, &panel, &fonts, &frame, texture, renderer))
        running = false;
    }
    (void)pressure;
  }
  SDL_DestroyTexture(texture);
  SDL_DestroyRenderer(renderer);
  SDL_DestroyWindow(window);
  SDL_Quit();
  kc_panel_destroy(&panel);
  kc_fonts_destroy(&fonts);
  kc_db_close(&db);
  return 0;
}
