#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include "stb_truetype.h"

#include "kc_ui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RGB(r, g, b)                                                           \
  (0xff000000U | ((uint32_t)(r) << 16U) | ((uint32_t)(g) << 8U) | (uint32_t)(b))

static const uint32_t PAPER = RGB(250, 248, 242);
static const uint32_t CARD = RGB(255, 255, 255);
static const uint32_t INK = RGB(28, 31, 38);
static const uint32_t MUTED = RGB(101, 106, 116);
static const uint32_t PURPLE = RGB(112, 63, 196);
static const uint32_t PURPLE_LIGHT = RGB(239, 232, 250);
static const uint32_t RED = RGB(184, 32, 58);
static const uint32_t AMBER = RGB(184, 111, 0);
static const uint32_t GREEN = RGB(0, 120, 76);

typedef struct {
  uint32_t *pixels;
  int stride, width, height;
  KcFonts *fonts;
} Canvas;

static unsigned char *read_file(const char *path, size_t *size) {
  FILE *file = fopen(path, "rb");
  if (!file)
    return NULL;
  fseek(file, 0, SEEK_END);
  long length = ftell(file);
  rewind(file);
  if (length <= 0) {
    fclose(file);
    return NULL;
  }
  unsigned char *data = malloc((size_t)length);
  if (!data || fread(data, 1, (size_t)length, file) != (size_t)length) {
    free(data);
    fclose(file);
    return NULL;
  }
  fclose(file);
  *size = (size_t)length;
  return data;
}

bool kc_fonts_load(KcFonts *fonts, const char *primary_path,
                   const char *fallback_path) {
  if (!fonts)
    return false;
  memset(fonts, 0, sizeof(*fonts));
  fonts->primary_data = read_file(primary_path, &fonts->primary_size);
  fonts->fallback_data = read_file(fallback_path, &fonts->fallback_size);
  if (!fonts->primary_data || !fonts->fallback_data) {
    kc_fonts_destroy(fonts);
    return false;
  }
  stbtt_fontinfo *primary = malloc(sizeof(*primary));
  stbtt_fontinfo *fallback = malloc(sizeof(*fallback));
  if (!primary || !fallback ||
      !stbtt_InitFont(primary, fonts->primary_data, 0) ||
      !stbtt_InitFont(fallback, fonts->fallback_data, 0)) {
    free(primary);
    free(fallback);
    kc_fonts_destroy(fonts);
    return false;
  }
  fonts->primary_info = primary;
  fonts->fallback_info = fallback;
  return true;
}

void kc_fonts_destroy(KcFonts *fonts) {
  if (!fonts)
    return;
  free(fonts->primary_info);
  free(fonts->fallback_info);
  free(fonts->primary_data);
  free(fonts->fallback_data);
  memset(fonts, 0, sizeof(*fonts));
}

static void fill(Canvas *c, KcRect r, uint32_t color) {
  if (r.x < 0) {
    r.width += r.x;
    r.x = 0;
  }
  if (r.y < 0) {
    r.height += r.y;
    r.y = 0;
  }
  if (r.x + r.width > c->width)
    r.width = c->width - r.x;
  if (r.y + r.height > c->height)
    r.height = c->height - r.y;
  for (int y = r.y; y < r.y + r.height; ++y)
    for (int x = r.x; x < r.x + r.width; ++x)
      c->pixels[y * c->stride + x] = color;
}

static void border(Canvas *c, KcRect r, int thickness, uint32_t color) {
  fill(c, (KcRect){r.x, r.y, r.width, thickness}, color);
  fill(c, (KcRect){r.x, r.y + r.height - thickness, r.width, thickness}, color);
  fill(c, (KcRect){r.x, r.y, thickness, r.height}, color);
  fill(c, (KcRect){r.x + r.width - thickness, r.y, thickness, r.height}, color);
}

static const char *decode_utf8(const char *s, int *codepoint) {
  unsigned char a = (unsigned char)*s++;
  if (a < 0x80) {
    *codepoint = a;
    return s;
  }
  if ((a & 0xe0) == 0xc0 && *s) {
    *codepoint = ((a & 0x1f) << 6) | ((unsigned char)*s++ & 0x3f);
    return s;
  }
  if ((a & 0xf0) == 0xe0 && s[0] && s[1]) {
    *codepoint = ((a & 0x0f) << 12) | (((unsigned char)s[0] & 0x3f) << 6) |
                 ((unsigned char)s[1] & 0x3f);
    return s + 2;
  }
  if ((a & 0xf8) == 0xf0 && s[0] && s[1] && s[2]) {
    *codepoint = ((a & 7) << 18) | (((unsigned char)s[0] & 0x3f) << 12) |
                 (((unsigned char)s[1] & 0x3f) << 6) |
                 ((unsigned char)s[2] & 0x3f);
    return s + 3;
  }
  *codepoint = 0xfffd;
  return s;
}

static stbtt_fontinfo *font_for(KcFonts *fonts, int cp) {
  stbtt_fontinfo *primary = fonts->primary_info,
                 *fallback = fonts->fallback_info;
  return stbtt_FindGlyphIndex(primary, cp) ? primary : fallback;
}

static int text_width(KcFonts *fonts, const char *text, float size) {
  int width = 0, previous = 0;
  const char *p = text;
  while (*p) {
    int cp;
    p = decode_utf8(p, &cp);
    stbtt_fontinfo *f = font_for(fonts, cp);
    float scale = stbtt_ScaleForPixelHeight(f, size);
    int advance, bearing;
    stbtt_GetCodepointHMetrics(f, cp, &advance, &bearing);
    if (previous && f == font_for(fonts, previous))
      width += (int)(stbtt_GetCodepointKernAdvance(f, previous, cp) * scale);
    width += (int)(advance * scale);
    previous = cp;
  }
  return width;
}

static void blend_pixel(Canvas *c, int x, int y, uint32_t color,
                        unsigned char alpha) {
  if (x < 0 || y < 0 || x >= c->width || y >= c->height)
    return;
  uint32_t old = c->pixels[y * c->stride + x];
  unsigned inv = 255 - alpha;
  unsigned r =
      (((color >> 16) & 255) * alpha + ((old >> 16) & 255) * inv) / 255;
  unsigned g = (((color >> 8) & 255) * alpha + ((old >> 8) & 255) * inv) / 255;
  unsigned b = ((color & 255) * alpha + (old & 255) * inv) / 255;
  c->pixels[y * c->stride + x] = RGB(r, g, b);
}

static void draw_text(Canvas *c, const char *text, int x, int baseline,
                      float size, uint32_t color, bool centered) {
  if (centered)
    x -= text_width(c->fonts, text, size) / 2;
  const char *p = text;
  int previous = 0;
  stbtt_fontinfo *previous_font = NULL;
  while (*p) {
    int cp;
    p = decode_utf8(p, &cp);
    stbtt_fontinfo *f = font_for(c->fonts, cp);
    float scale = stbtt_ScaleForPixelHeight(f, size);
    if (previous && f == previous_font)
      x += (int)(stbtt_GetCodepointKernAdvance(f, previous, cp) * scale);
    int advance, bearing;
    stbtt_GetCodepointHMetrics(f, cp, &advance, &bearing);
    int w, h, xoff, yoff;
    unsigned char *bitmap =
        stbtt_GetCodepointBitmap(f, 0, scale, cp, &w, &h, &xoff, &yoff);
    for (int by = 0; by < h; by++)
      for (int bx = 0; bx < w; bx++)
        blend_pixel(c, x + xoff + bx, baseline + yoff + by, color,
                    bitmap[by * w + bx]);
    stbtt_FreeBitmap(bitmap, NULL);
    x += (int)(advance * scale);
    previous = cp;
    previous_font = f;
  }
}

#define KC_WRAP_LINES 4
#define KC_WRAP_BYTES KC_TEXT_CAP

static bool join_word(char *target, size_t capacity, const char *line,
                      const char *word) {
  size_t line_size = strlen(line);
  size_t word_size = strlen(word);
  size_t separator_size = line_size ? 1U : 0U;
  if (line_size + separator_size + word_size >= capacity)
    return false;
  memcpy(target, line, line_size);
  if (separator_size)
    target[line_size] = ' ';
  memcpy(target + line_size + separator_size, word, word_size + 1U);
  return true;
}

static int wrap_text(KcFonts *fonts, const char *text, float size,
                     int max_width, char lines[KC_WRAP_LINES][KC_WRAP_BYTES]) {
  char copy[KC_WRAP_BYTES];
  snprintf(copy, sizeof(copy), "%s", text);
  memset(lines, 0, KC_WRAP_LINES * KC_WRAP_BYTES);

  int line_count = 0;
  char *cursor = copy;
  while (*cursor && line_count < KC_WRAP_LINES) {
    while (*cursor == ' ')
      cursor++;
    if (!*cursor)
      break;

    char *word = cursor;
    while (*cursor && *cursor != ' ' && *cursor != '\n')
      cursor++;
    char separator = *cursor;
    *cursor = '\0';

    char candidate[KC_WRAP_BYTES];
    bool candidate_fits =
        join_word(candidate, sizeof(candidate), lines[line_count], word);
    if (lines[line_count][0] &&
        (!candidate_fits || text_width(fonts, candidate, size) > max_width)) {
      line_count++;
      if (line_count >= KC_WRAP_LINES)
        break;
      if (!join_word(lines[line_count], KC_WRAP_BYTES, "", word))
        return KC_WRAP_LINES + 1;
    } else {
      if (!candidate_fits)
        return KC_WRAP_LINES + 1;
      memcpy(lines[line_count], candidate, strlen(candidate) + 1U);
    }

    if (!separator)
      break;
    cursor++;
    if (separator == '\n') {
      line_count++;
      if (line_count >= KC_WRAP_LINES)
        break;
    }
  }
  return line_count + 1;
}

static void draw_wrapped_center(Canvas *c, const char *text, KcRect bounds,
                                uint32_t color) {
  char lines[KC_WRAP_LINES][KC_WRAP_BYTES];
  float size = 46.0f;
  int line_count = 1;
  for (; size >= 28.0f; size -= 2.0f) {
    line_count = wrap_text(c->fonts, text, size, bounds.width, lines);
    bool fits = line_count <= 3;
    for (int i = 0; i < line_count && fits; ++i)
      fits = text_width(c->fonts, lines[i], size) <= bounds.width;
    if (fits)
      break;
  }

  int line_height = (int)(size * 1.22f);
  int first_baseline =
      bounds.y + (bounds.height - line_count * line_height) / 2 + (int)size;
  for (int i = 0; i < line_count; ++i)
    draw_text(c, lines[i], bounds.x + bounds.width / 2,
              first_baseline + i * line_height, size, color, true);
}

static void add_control(KcUiFrame *f, const char *id, KcRect rect,
                        KcAction action, int64_t value) {
  if (f->control_count >= KC_UI_CONTROLS)
    return;
  KcControl *c = &f->controls[f->control_count++];
  snprintf(c->id, sizeof(c->id), "%s", id);
  c->rect = rect;
  c->action = action;
  c->value = value;
}

static void button(Canvas *c, KcUiFrame *f, const char *id, KcRect r,
                   const char *label, KcAction action, int64_t value,
                   uint32_t background) {
  fill(c, r, background);
  border(c, r, 2, INK);
  draw_text(c, label, r.x + r.width / 2, r.y + r.height / 2 + 14, 34,
            background == CARD ? INK : CARD, true);
  add_control(f, id, r, action, value);
}

static void top(Canvas *c, KcUiFrame *f, const char *title, bool back) {
  fill(c, (KcRect){0, 0, c->width, 132}, CARD);
  fill(c, (KcRect){0, 130, c->width, 2}, INK);
  if (back)
    button(c, f, "nav.back", (KcRect){32, 26, 124, 78}, "ATRÁS", KC_ACTION_BACK,
           0, CARD);
  draw_text(c, title, c->width / 2, 84, 46, INK, true);
}

static const KcCellRow *cell_for(const KcApp *app, int64_t layer) {
  for (size_t i = 0; i < app->cell_count; i++)
    if (app->cells[i].layer_id == layer)
      return &app->cells[i];
  return NULL;
}

static void content_box(Canvas *c, int y, const char *label, const char *text) {
  KcRect r = {52, y, c->width - 104, 250};
  fill(c, r, CARD);
  border(c, r, 2, INK);
  draw_text(c, label, r.x + 28, r.y + 55, 28, PURPLE, false);
  const char *value = text && *text ? text : "SIN CONTENIDO";
  draw_wrapped_center(c, value,
                      (KcRect){r.x + 28, r.y + 72, r.width - 56, r.height - 88},
                      text && *text ? INK : MUTED);
}

bool kc_ui_render(const KcApp *app, uint32_t *pixels, int stride,
                  KcFonts *fonts, KcUiFrame *frame) {
  if (!app || !pixels || !fonts || !frame || stride < KC_SCREEN_WIDTH)
    return false;
  memset(frame, 0, sizeof(*frame));
  Canvas c = {pixels, stride, KC_SCREEN_WIDTH, KC_SCREEN_HEIGHT, fonts};
  fill(&c, (KcRect){0, 0, c.width, c.height}, PAPER);
  if (app->screen == KC_SCREEN_DECKS) {
    top(&c, frame, "KOBICARDS", false);
    draw_text(&c, "MAZOS", 52, 205, 30, MUTED, false);
    int y = 246;
    for (size_t i = 0; i < app->deck_count; i++, y += 188) {
      KcRect r = {52, y, 1160, 154};
      fill(&c, r, CARD);
      border(&c, r, 2, INK);
      draw_text(&c, app->decks[i].title, r.x + 32, r.y + 91, 42, INK, false);
      char id[64];
      snprintf(id, sizeof(id), "deck.%s", app->decks[i].deck_key);
      add_control(frame, id, r, KC_ACTION_SELECT_DECK, app->decks[i].deck_id);
    }
  } else if (app->screen == KC_SCREEN_PROFILES) {
    top(&c, frame, "PERFILES", true);
    int y = 190;
    for (size_t i = 0; i < app->profile_count; i++, y += 172) {
      KcRect r = {52, y, 1160, 138};
      fill(&c, r, CARD);
      border(&c, r, 2, INK);
      draw_text(&c, app->profiles[i].name, r.x + 30, r.y + 82, 38, INK, false);
      char id[64];
      snprintf(id, sizeof(id), "profile.%s", app->profiles[i].profile_key);
      add_control(frame, id, r, KC_ACTION_SELECT_PROFILE,
                  app->profiles[i].profile_id);
    }
  } else if (app->screen == KC_SCREEN_SESSION_SETUP) {
    top(&c, frame, "PREPARAR REPASO", true);
    draw_text(&c, "ENTRADA", 52, 220, 28, MUTED, false);
    int y = 260;
    for (size_t i = 0; i < app->input_count; i++, y += 76)
      draw_text(&c, app->inputs[i].label, 74, y + 42, 34, INK, false);
    y += 34;
    draw_text(&c, "RESPUESTA", 52, y, 28, MUTED, false);
    y += 32;
    for (size_t i = 0; i < app->output_count; i++, y += 76)
      draw_text(&c, app->outputs[i].label, 74, y + 42, 34, INK, false);
    button(&c, frame, "session.start", (KcRect){282, 1450, 700, 118}, "EMPEZAR",
           KC_ACTION_START_REVIEW, 0, PURPLE);
  } else if (app->screen == KC_SCREEN_REVIEW_QUESTION ||
             app->screen == KC_SCREEN_REVIEW_ANSWER) {
    top(&c, frame,
        app->screen == KC_SCREEN_REVIEW_QUESTION ? "PREGUNTA" : "COMPROBAR",
        true);
    int y = 178;
    for (size_t i = 0; i < app->input_count && y < 850; i++) {
      const KcCellRow *cell = cell_for(app, app->inputs[i].layer_id);
      content_box(&c, y, app->inputs[i].label,
                  cell && cell->has_text ? cell->text : "");
      y += 276;
    }
    if (app->screen == KC_SCREEN_REVIEW_ANSWER) {
      for (size_t i = 0; i < app->output_count && y < 1210; i++) {
        const KcCellRow *cell = cell_for(app, app->outputs[i].layer_id);
        content_box(&c, y, app->outputs[i].label,
                    cell && cell->has_text ? cell->text : "");
        y += 276;
      }
      button(&c, frame, "rate.forgot", (KcRect){52, 1460, 356, 112}, "NO",
             KC_ACTION_RATE_FORGOT, 0, RED);
      button(&c, frame, "rate.effort", (KcRect){454, 1460, 356, 112},
             "ESFUERZO", KC_ACTION_RATE_EFFORT, 0, AMBER);
      button(&c, frame, "rate.instant", (KcRect){856, 1460, 356, 112}, "SÍ",
             KC_ACTION_RATE_INSTANT, 0, GREEN);
    } else
      button(&c, frame, "review.reveal", (KcRect){382, 1460, 500, 112},
             "REVELAR", KC_ACTION_REVEAL, 0, PURPLE);
  } else if (app->screen == KC_SCREEN_SESSION_DONE) {
    top(&c, frame, "SESIÓN COMPLETA", true);
    char summary[128];
    snprintf(summary, sizeof(summary), "%d de %d recordadas", app->remembered,
             app->answered);
    draw_text(&c, summary, c.width / 2, 660, 52, INK, true);
    if (app->last_operation_id)
      button(&c, frame, "review.undo", (KcRect){382, 820, 500, 110}, "DESHACER",
             KC_ACTION_UNDO, 0, CARD);
  } else {
    top(&c, frame, "NO SE PUDO ABRIR", false);
    draw_text(&c, app->error, c.width / 2, 600, 34, RED, true);
  }
  frame->refresh = (KcRefreshRequest){{0, 0, KC_SCREEN_WIDTH, KC_SCREEN_HEIGHT},
                                      KC_REFRESH_FULL_COLOR,
                                      false,
                                      true};
  return true;
}

const KcControl *kc_ui_hit_test(const KcUiFrame *f, int x, int y) {
  if (!f)
    return NULL;
  for (size_t i = f->control_count; i > 0; i--) {
    const KcControl *c = &f->controls[i - 1];
    if (x >= c->rect.x && y >= c->rect.y && x < c->rect.x + c->rect.width &&
        y < c->rect.y + c->rect.height)
      return c;
  }
  return NULL;
}

KcResult kc_ui_activate(KcApp *app, const KcControl *c, int64_t now, int day) {
  if (!app || !c)
    return KC_ERR_ARGUMENT;
  switch (c->action) {
  case KC_ACTION_SELECT_DECK:
    return kc_app_select_deck(app, c->value);
  case KC_ACTION_SELECT_PROFILE:
    return kc_app_select_profile(app, c->value);
  case KC_ACTION_START_REVIEW:
    return kc_app_start_review(app, now, 20, true);
  case KC_ACTION_REVEAL:
    kc_app_reveal(app);
    return KC_OK;
  case KC_ACTION_RATE_FORGOT:
    return kc_app_rate(app, KC_RATING_FORGOT, now, day);
  case KC_ACTION_RATE_EFFORT:
    return kc_app_rate(app, KC_RATING_EFFORT, now, day);
  case KC_ACTION_RATE_INSTANT:
    return kc_app_rate(app, KC_RATING_INSTANT, now, day);
  case KC_ACTION_BACK:
    kc_app_back(app);
    return KC_OK;
  case KC_ACTION_UNDO:
    return kc_app_undo(app, now);
  default:
    return KC_ERR_ARGUMENT;
  }
}
