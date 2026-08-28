#include "kc_panel.h"
#include "kc_ui.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <string.h>
#include <stdio.h>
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
                   SDL_Texture *texture, SDL_Renderer *renderer,
                   const KcRefreshRequest *override) {
  kc_panel_begin_event(panel);
  if (!kc_ui_render(app, panel->desired, KC_SCREEN_WIDTH, fonts, frame) ||
      !kc_panel_present(panel, override ? override : &frame->refresh) ||
      !kc_panel_end_event(panel)) {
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
  SDL_StartTextInput(window);
  if (!render(&app, &panel, &fonts, &frame, texture, renderer, NULL))
    return 1;

  bool running = true;
  float pressure = 0.0f;
  KcPressTracker press = {0};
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
    if (event.type == SDL_EVENT_TEXT_INPUT &&
        kc_app_editor_insert_text(&app, event.text.text)) {
      if (!render(&app, &panel, &fonts, &frame, texture, renderer, NULL))
        running = false;
      continue;
    }
    if (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_BACKSPACE &&
        kc_app_editor_backspace(&app)) {
      if (!render(&app, &panel, &fonts, &frame, texture, renderer, NULL))
        running = false;
      continue;
    }
    float window_x = 0, window_y = 0;
    bool activate = false;
    bool mouse_down = event.type == SDL_EVENT_MOUSE_BUTTON_DOWN;
    if (event.type == SDL_EVENT_MOUSE_BUTTON_UP || mouse_down) {
      window_x = event.button.x;
      window_y = event.button.y;
      activate = !mouse_down;
    } else if (event.type == SDL_EVENT_PEN_UP) {
      window_x = event.ptouch.x;
      window_y = event.ptouch.y;
      activate = true;
    }
    bool pointer_event = event.type == SDL_EVENT_PEN_DOWN ||
                         event.type == SDL_EVENT_PEN_MOTION ||
                         event.type == SDL_EVENT_PEN_UP;
    if (pointer_event) {
      if (event.type == SDL_EVENT_PEN_MOTION) {
        window_x = event.pmotion.x;
        window_y = event.pmotion.y;
      } else {
        window_x = event.ptouch.x;
        window_y = event.ptouch.y;
      }
    }
    if (!activate && !pointer_event && !mouse_down)
      continue;
    int window_width, window_height;
    SDL_GetWindowSize(window, &window_width, &window_height);
    int x = (int)(window_x * KC_SCREEN_WIDTH /
                  (window_width > 0 ? window_width : 1));
    int y = (int)(window_y * KC_SCREEN_HEIGHT /
                  (window_height > 0 ? window_height : 1));
    if (mouse_down || event.type == SDL_EVENT_PEN_DOWN)
      kc_ui_press_begin(&frame, x, y, &press);
    if (pointer_event) {
      SDL_PenInputFlags state = event.type == SDL_EVENT_PEN_MOTION
                                    ? event.pmotion.pen_state
                                    : event.ptouch.pen_state;
      KcPointerEvent pointer = {
          .phase = event.type == SDL_EVENT_PEN_DOWN
                       ? KC_POINTER_DOWN
                       : (event.type == SDL_EVENT_PEN_UP ? KC_POINTER_UP
                                                         : KC_POINTER_MOVE),
          .tool = (state & SDL_PEN_INPUT_ERASER_TIP) ? KC_POINTER_ERASER
                                                     : KC_POINTER_PEN,
          .x = x,
          .y = y,
          .pressure = (int)(pressure * 65535.0f),
          .timestamp_ms = SDL_GetTicks(),
      };
      KcRect dirty;
      bool changed = kc_app_handle_attempt_pointer(&app, &pointer, &dirty) ||
                     kc_app_handle_editor_pointer(&app, &pointer, &dirty);
      if (changed) {
        KcRefreshRequest request = {dirty, KC_REFRESH_FAST_MONO, false, false};
        if (!render(&app, &panel, &fonts, &frame, texture, renderer, &request))
          running = false;
      }
      if (changed && event.type == SDL_EVENT_PEN_UP)
        kc_ui_press_cancel(&press);
      if (!activate)
        continue;
    }
    const KcControl *control = kc_ui_press_end(&frame, x, y, &press);
    if (control) {
      int64_t now = (int64_t)time(NULL) * 1000;
      KcResult result = kc_ui_activate(&app, control, now, study_day());
      if (result != KC_OK)
        fprintf(stderr, "action %s failed: %s\n", control->id,
                kc_db_error(&db));
      if (app.quit_requested) {
        running = false;
        continue;
      }
      if (!render(&app, &panel, &fonts, &frame, texture, renderer, NULL))
        running = false;
    }
    (void)pressure;
  }
  SDL_DestroyTexture(texture);
  SDL_DestroyRenderer(renderer);
  SDL_DestroyWindow(window);
  SDL_Quit();
  kc_panel_destroy(&panel);
  kc_app_close(&app);
  kc_fonts_destroy(&fonts);
  kc_db_close(&db);
  return 0;
}
