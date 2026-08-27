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

static void circle(Canvas *c, int center_x, int center_y, int radius,
                   uint32_t color) {
  if (radius < 1)
    radius = 1;
  int squared = radius * radius;
  for (int y = -radius; y <= radius; ++y)
    for (int x = -radius; x <= radius; ++x)
      if (x * x + y * y <= squared)
        fill(c, (KcRect){center_x + x, center_y + y, 1, 1}, color);
}

static int stroke_radius(const KcInkStroke *stroke, const KcInkPoint *point) {
  int diameter = stroke->base_size;
  if (stroke->pressure_mode == 1)
    diameter += (int)((uint32_t)stroke->base_size * point->pressure / 65535U);
  if (stroke->style == 3)
    diameter = diameter * 3 / 2;
  else if (stroke->style == 4)
    diameter *= 2;
  if (diameter < 2)
    diameter = 2;
  return diameter / 2;
}

static uint32_t mix_with_white(uint32_t color, unsigned amount) {
  unsigned red = (color >> 16U) & 0xffU;
  unsigned green = (color >> 8U) & 0xffU;
  unsigned blue = color & 0xffU;
  red += (255U - red) * amount / 255U;
  green += (255U - green) * amount / 255U;
  blue += (255U - blue) * amount / 255U;
  return 0xff000000U | (red << 16U) | (green << 8U) | blue;
}

static uint32_t stroke_color(const KcInkStroke *stroke,
                             const KcInkPoint *point) {
  if (stroke->style == 4)
    return mix_with_white(stroke->color, 90U);
  if (stroke->pressure_mode != 2)
    return stroke->color;
  unsigned lighten = 168U - (unsigned)point->pressure * 144U / 65535U;
  return mix_with_white(stroke->color, lighten);
}

static void draw_ink_stroke(Canvas *c, const KcInkDocument *document,
                            const KcInkStroke *stroke, uint32_t first,
                            KcRect source, KcRect target) {
  if (!document || !stroke || stroke->deleted || !stroke->point_count)
    return;
  if (first >= stroke->point_count)
    first = stroke->point_count - 1U;
  const KcInkPoint *previous =
      &document->points[stroke->first_point + first];
    int previous_x =
        target.x + (previous->x - source.x) * target.width / source.width;
    int previous_y =
        target.y + (previous->y - source.y) * target.height / source.height;
    int radius_scale =
        target.width < target.height ? target.width : target.height;
    int source_scale =
        source.width < source.height ? source.width : source.height;
    int initial_radius =
        stroke_radius(stroke, previous) * radius_scale / source_scale;
    circle(c, previous_x, previous_y, initial_radius,
           stroke_color(stroke, previous));
    for (uint32_t i = first + 1U; i < stroke->point_count; ++i) {
      const KcInkPoint *point = &document->points[stroke->first_point + i];
      int point_x =
          target.x + (point->x - source.x) * target.width / source.width;
      int point_y =
          target.y + (point->y - source.y) * target.height / source.height;
      int dx = point_x - previous_x;
      int dy = point_y - previous_y;
      int steps = abs(dx) > abs(dy) ? abs(dx) : abs(dy);
      if (steps < 1)
        steps = 1;
      for (int step = 1; step <= steps; ++step) {
        int x = previous_x + dx * step / steps;
        int y = previous_y + dy * step / steps;
        int radius0 =
            stroke_radius(stroke, previous) * radius_scale / source_scale;
        int radius1 =
            stroke_radius(stroke, point) * radius_scale / source_scale;
        int radius = radius0 + (radius1 - radius0) * step / steps;
        uint32_t color = step * 2 < steps ? stroke_color(stroke, previous)
                                         : stroke_color(stroke, point);
        circle(c, x, y, radius, color);
      }
      previous_x = point_x;
      previous_y = point_y;
      previous = point;
    }
}

static void draw_ink(Canvas *c, const KcInkDocument *document, KcRect source,
                     KcRect target) {
  if (!document)
    return;
  for (size_t stroke_index = 0; stroke_index < document->stroke_count;
       ++stroke_index) {
    const KcInkStroke *stroke = &document->strokes[stroke_index];
    draw_ink_stroke(c, document, stroke, 0, source, target);
  }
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
    button(c, f, "nav.back", (KcRect){32, 26, 124, 78}, "BACK", KC_ACTION_BACK,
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
  const char *value = text && *text ? text : "EMPTY";
  draw_wrapped_center(c, value,
                      (KcRect){r.x + 28, r.y + 72, r.width - 56, r.height - 88},
                      text && *text ? INK : MUTED);
}

static void layer_tabs(Canvas *c, KcUiFrame *frame, const KcLayerRow *layers,
                       size_t count, size_t active, int y, KcAction action,
                       const char *id_prefix) {
  if (!count)
    return;
  size_t page_start = active / 6U * 6U;
  size_t page_count = count - page_start;
  if (page_count > 6)
    page_count = 6;
  int gap = 12;
  int width = (1160 - gap * ((int)page_count - 1)) / (int)page_count;
  for (size_t visible = 0; visible < page_count; ++visible) {
    size_t index = page_start + visible;
    KcRect rect = {52 + (width + gap) * (int)visible, y, width, 72};
    fill(c, rect, index == active ? PURPLE_LIGHT : CARD);
    border(c, rect, 2, index == active ? PURPLE : INK);
    draw_text(c, layers[index].label, rect.x + rect.width / 2, rect.y + 46, 24,
              INK, true);
    char id[64];
    snprintf(id, sizeof(id), "%s.%s", id_prefix, layers[index].layer_key);
    add_control(frame, id, rect, action, (int64_t)index);
  }
}

static void selector(Canvas *c, KcUiFrame *frame, const char *id, KcRect rect,
                     const char *label, KcAction action, int64_t value,
                     bool selected) {
  fill(c, rect, selected ? PURPLE_LIGHT : CARD);
  border(c, rect, selected ? 4 : 2, selected ? PURPLE : INK);
  draw_text(c, label, rect.x + rect.width / 2, rect.y + rect.height / 2 + 11,
            27, INK, true);
  if (action != KC_ACTION_NONE)
    add_control(frame, id, rect, action, value);
}

static void ink_toolbar(Canvas *c, KcUiFrame *frame, const KcApp *app, int y) {
  static const char *tools[] = {"PEN", "STROKE ERASER", "PIXEL ERASER"};
  static const char *styles[] = {"ROUND", "MARKER", "PENCIL", "BRUSH",
                                 "HIGHLIGHT"};
  static const char *pressure[] = {"FIXED", "PRESSURE SIZE", "PRESSURE TONE"};
  for (int i = 0; i < 3; ++i) {
    char id[32];
    snprintf(id, sizeof(id), "ink.tool.%d", i);
    selector(c, frame, id, (KcRect){52 + i * 250, y, 238, 64}, tools[i],
             KC_ACTION_SET_INK_TOOL, i, app->ink_tool == i);
  }
  selector(c, frame, "ink.size.less", (KcRect){826, y, 82, 64}, "−",
           KC_ACTION_CHANGE_BRUSH_SIZE, -1, false);
  char size[16];
  snprintf(size, sizeof(size), "%u", app->brush_size);
  selector(c, frame, "ink.size", (KcRect){920, y, 186, 64}, size,
           KC_ACTION_NONE, 0, true);
  selector(c, frame, "ink.size.more", (KcRect){1118, y, 94, 64}, "+",
           KC_ACTION_CHANGE_BRUSH_SIZE, 1, false);

  for (int i = 0; i < 5; ++i) {
    char id[32];
    snprintf(id, sizeof(id), "ink.style.%d", i);
    selector(c, frame, id, (KcRect){52 + i * 232, y + 76, 220, 64},
             styles[i], KC_ACTION_SET_INK_STYLE, i, app->ink_style == i);
  }

  for (int i = 0; i < 3; ++i) {
    char id[32];
    snprintf(id, sizeof(id), "ink.pressure.%d", i);
    selector(c, frame, id, (KcRect){52 + i * 240, y + 152, 228, 64},
             pressure[i], KC_ACTION_SET_INK_PRESSURE, i,
             app->pressure_mode == i);
  }
  size_t colors = kc_app_ink_palette_count();
  int swatch = 50;
  int gap = 6;
  int start_x = 766;
  for (size_t i = 0; i < colors; ++i) {
    KcRect rect = {start_x + (int)i * (swatch + gap), y + 157, swatch, swatch};
    fill(c, rect, kc_app_ink_palette_color(i));
    border(c, rect, app->ink_color_index == i ? 5 : 2,
           app->ink_color_index == i ? PURPLE : INK);
    char id[32];
    snprintf(id, sizeof(id), "ink.color.%u", (unsigned)i);
    add_control(frame, id, rect, KC_ACTION_SET_INK_COLOR, (int64_t)i);
  }
}

static int encode_codepoint(int codepoint, char output[5]) {
  if (codepoint < 0x80) {
    output[0] = (char)codepoint;
    output[1] = '\0';
    return 1;
  }
  if (codepoint < 0x800) {
    output[0] = (char)(0xc0 | (codepoint >> 6));
    output[1] = (char)(0x80 | (codepoint & 0x3f));
    output[2] = '\0';
    return 2;
  }
  output[0] = (char)(0xe0 | (codepoint >> 12));
  output[1] = (char)(0x80 | ((codepoint >> 6) & 0x3f));
  output[2] = (char)(0x80 | (codepoint & 0x3f));
  output[3] = '\0';
  return 3;
}

static void keyboard(Canvas *c, KcUiFrame *frame, const KcApp *app) {
  static const int keys[3][30] = {
      {'Q', 'W', 'E', 'R', 'T', 'Y', 'U', 'I', 'O', 'P',
       'A', 'S', 'D', 'F', 'G', 'H', 'J', 'K', 'L', 0x00d1,
       'Z', 'X', 'C', 'V', 'B', 'N', 'M', 0x00c1, 0x00c9, 0x00cd},
      {0x0391, 0x0392, 0x0393, 0x0394, 0x0395, 0x0396, 0x0397, 0x0398,
       0x0399, 0x039a, 0x039b, 0x039c, 0x039d, 0x039e, 0x039f, 0x03a0,
       0x03a1, 0x03a3, 0x03a4, 0x03a5, 0x03a6, 0x03a7, 0x03a8, 0x03a9,
       0x03ac, 0x03ad, 0x03ae, 0x03af, 0x03cc, 0x03ce},
      {0x3042, 0x3044, 0x3046, 0x3048, 0x304a, 0x304b, 0x304d, 0x304f,
       0x3051, 0x3053, 0x3055, 0x3057, 0x3059, 0x305b, 0x305d, 0x305f,
       0x3061, 0x3064, 0x3066, 0x3068, 0x306a, 0x306b, 0x306c, 0x306d,
       0x306e, 0x306f, 0x3072, 0x3075, 0x3078, 0x307b},
  };
  int layout = app->keyboard_layout;
  for (int row = 0; row < 3; ++row) {
    for (int column = 0; column < 10; ++column) {
      int codepoint = keys[layout][row * 10 + column];
      char label[5];
      encode_codepoint(codepoint, label);
      char id[32];
      snprintf(id, sizeof(id), "keyboard.%d.%d", row, column);
      selector(c, frame, id,
               (KcRect){52 + column * 116, 1090 + row * 90, 104, 76}, label,
               KC_ACTION_INSERT_CODEPOINT, codepoint, false);
    }
  }
  static const char *layout_names[] = {"LATIN", "GREEK", "KANA"};
  selector(c, frame, "keyboard.layout", (KcRect){52, 1360, 250, 76},
           layout_names[layout], KC_ACTION_CYCLE_KEYBOARD, 0, true);
  selector(c, frame, "keyboard.space", (KcRect){314, 1360, 454, 76}, "SPACE",
           KC_ACTION_INSERT_CODEPOINT, ' ', false);
  selector(c, frame, "keyboard.backspace", (KcRect){780, 1360, 270, 76},
           "BACKSPACE", KC_ACTION_BACKSPACE, 0, false);
  selector(c, frame, "keyboard.hide", (KcRect){1062, 1360, 150, 76}, "HIDE",
           KC_ACTION_TOGGLE_KEYBOARD, 0, false);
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
    button(&c, frame, "app.exit", (KcRect){1068, 26, 164, 78}, "EXIT",
           KC_ACTION_EXIT, 0, CARD);
    draw_text(&c, "DECKS", 52, 205, 30, MUTED, false);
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
    top(&c, frame, "STUDY PROFILES", true);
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
    top(&c, frame, "REVIEW SETUP", true);
    draw_text(&c, "PROMPT", 52, 220, 28, MUTED, false);
    int y = 260;
    for (size_t i = 0; i < app->input_count; i++, y += 76)
      draw_text(&c, app->inputs[i].label, 74, y + 42, 34, INK, false);
    y += 34;
    draw_text(&c, "ANSWER", 52, y, 28, MUTED, false);
    y += 32;
    for (size_t i = 0; i < app->output_count; i++, y += 76)
      draw_text(&c, app->outputs[i].label, 74, y + 42, 34, INK, false);
    draw_text(&c, "SESSION", 52, 1110, 28, MUTED, false);
    selector(&c, frame, "session.less", (KcRect){52, 1140, 110, 72}, "−",
             KC_ACTION_CHANGE_SESSION_LIMIT, -5, false);
    char session_size[32];
    snprintf(session_size, sizeof(session_size), "%d CARDS", app->session_limit);
    selector(&c, frame, "session.size", (KcRect){174, 1140, 250, 72},
             session_size, KC_ACTION_NONE, 0, true);
    selector(&c, frame, "session.more", (KcRect){436, 1140, 110, 72}, "+",
             KC_ACTION_CHANGE_SESSION_LIMIT, 5, false);
    selector(&c, frame, "session.new", (KcRect){582, 1140, 300, 72},
             "INCLUDE NEW", KC_ACTION_TOGGLE_INCLUDE_NEW, 0, app->include_new);
    selector(&c, frame, "session.shuffle", (KcRect){894, 1140, 318, 72},
             "SHUFFLE", KC_ACTION_TOGGLE_SHUFFLE, 0, app->shuffle);
    button(&c, frame, "session.start", (KcRect){282, 1450, 700, 118}, "START",
           KC_ACTION_START_REVIEW, 0, PURPLE);
  } else if (app->screen == KC_SCREEN_REVIEW_QUESTION ||
             app->screen == KC_SCREEN_REVIEW_ANSWER) {
    top(&c, frame,
        app->screen == KC_SCREEN_REVIEW_QUESTION ? "QUESTION" : "CHECK", true);
    layer_tabs(&c, frame, app->inputs, app->input_count, app->active_input, 160,
               KC_ACTION_SELECT_INPUT, "input");
    const KcCellRow *prompt =
        cell_for(app, app->inputs[app->active_input].layer_id);
    content_box(&c, 250, app->inputs[app->active_input].label,
                prompt && prompt->has_text ? prompt->text : "");
    if (app->screen == KC_SCREEN_REVIEW_ANSWER) {
      button(&c, frame, "review.edit", (KcRect){1068, 26, 164, 78}, "EDIT",
             KC_ACTION_EDIT_LAYER, 0, CARD);
      layer_tabs(&c, frame, app->outputs, app->output_count, app->active_output,
                 540, KC_ACTION_SELECT_OUTPUT, "output");
      const KcCellRow *answer =
          cell_for(app, app->outputs[app->active_output].layer_id);
      content_box(&c, 630, app->outputs[app->active_output].label,
                  answer && answer->has_text ? answer->text : "");
      draw_text(&c, "YOUR ATTEMPT", 52, 955, 28, MUTED, false);
      KcRect attempt_preview = {52, 985, 1160, 330};
      fill(&c, attempt_preview, CARD);
      border(&c, attempt_preview, 2, INK);
      draw_ink(&c, &app->attempts[app->active_output],
               (KcRect){KC_ATTEMPT_X, KC_ATTEMPT_Y, KC_ATTEMPT_WIDTH,
                        KC_ATTEMPT_HEIGHT},
               attempt_preview);
      button(&c, frame, "rate.forgot", (KcRect){52, 1460, 356, 112}, "NO",
             KC_ACTION_RATE_FORGOT, 0, RED);
      button(&c, frame, "rate.effort", (KcRect){454, 1460, 356, 112}, "EFFORT",
             KC_ACTION_RATE_EFFORT, 0, AMBER);
      button(&c, frame, "rate.instant", (KcRect){856, 1460, 356, 112}, "YES",
             KC_ACTION_RATE_INSTANT, 0, GREEN);
    } else {
      layer_tabs(&c, frame, app->outputs, app->output_count, app->active_output,
                 585, KC_ACTION_SELECT_OUTPUT, "attempt");
      ink_toolbar(&c, frame, app, 690);
      KcRect attempt = {KC_ATTEMPT_X, KC_ATTEMPT_Y, KC_ATTEMPT_WIDTH,
                        KC_ATTEMPT_HEIGHT};
      fill(&c, attempt, CARD);
      border(&c, attempt, 2, INK);
      draw_ink(&c, &app->attempts[app->active_output], attempt, attempt);
      button(&c, frame, "review.reveal", (KcRect){382, 1460, 500, 112},
             "REVEAL", KC_ACTION_REVEAL, 0, PURPLE);
    }
  } else if (app->screen == KC_SCREEN_EDITOR) {
    top(&c, frame, "EDIT LAYER", false);
    button(&c, frame, "editor.cancel", (KcRect){32, 26, 164, 78}, "CANCEL",
           KC_ACTION_CANCEL_EDITOR, 0, CARD);
    button(&c, frame, "editor.save", (KcRect){1068, 26, 164, 78}, "SAVE",
           KC_ACTION_SAVE_EDITOR, 0, PURPLE);
    draw_text(&c, "TEXT", 52, 180, 28, MUTED, false);
    selector(&c, frame, "editor.keyboard", (KcRect){982, 150, 230, 60},
             "KEYBOARD", KC_ACTION_TOGGLE_KEYBOARD, 0,
             app->keyboard_visible);
    KcRect text_box = {52, 205, 1160, 180};
    fill(&c, text_box, CARD);
    border(&c, text_box, 2, INK);
    draw_wrapped_center(
        &c, app->editor_text[0] ? app->editor_text : "TYPE OR DRAW BELOW",
        (KcRect){80, 220, 1104, 145}, app->editor_text[0] ? INK : MUTED);
    ink_toolbar(&c, frame, app, 410);
    KcRect editor_canvas = {KC_EDITOR_X, KC_EDITOR_Y, KC_EDITOR_WIDTH,
                            app->keyboard_visible ? 400 : KC_EDITOR_HEIGHT};
    fill(&c, editor_canvas, CARD);
    border(&c, editor_canvas, 2, INK);
    draw_ink(&c, &app->editor_ink, editor_canvas, editor_canvas);
    if (app->keyboard_visible)
      keyboard(&c, frame, app);
  } else if (app->screen == KC_SCREEN_SESSION_DONE) {
    top(&c, frame, "SESSION COMPLETE", true);
    char summary[128];
    snprintf(summary, sizeof(summary), "%d of %d recalled", app->remembered,
             app->answered);
    draw_text(&c, summary, c.width / 2, 660, 52, INK, true);
    if (app->last_operation_id)
      button(&c, frame, "review.undo", (KcRect){382, 820, 500, 110}, "UNDO",
             KC_ACTION_UNDO, 0, CARD);
  } else {
    top(&c, frame, "UNABLE TO OPEN", false);
    draw_text(&c, app->error, c.width / 2, 600, 34, RED, true);
  }
  frame->refresh = (KcRefreshRequest){{0, 0, KC_SCREEN_WIDTH, KC_SCREEN_HEIGHT},
                                      KC_REFRESH_FULL_COLOR,
                                      false,
                                      true};
  return true;
}

bool kc_ui_render_live_ink(const KcApp *app, uint32_t *pixels, int stride,
                           KcRect *dirty) {
  if (!app || !pixels || stride < KC_SCREEN_WIDTH || !dirty)
    return false;
  const KcInkDocument *document = NULL;
  KcRect canvas = {0};
  if (app->screen == KC_SCREEN_REVIEW_QUESTION &&
      app->active_output < app->output_count) {
    document = &app->attempts[app->active_output];
    canvas = (KcRect){KC_ATTEMPT_X, KC_ATTEMPT_Y, KC_ATTEMPT_WIDTH,
                      KC_ATTEMPT_HEIGHT};
  } else if (app->screen == KC_SCREEN_EDITOR) {
    document = &app->editor_ink;
    canvas = (KcRect){KC_EDITOR_X, KC_EDITOR_Y, KC_EDITOR_WIDTH,
                      app->keyboard_visible ? 400 : KC_EDITOR_HEIGHT};
  }
  if (!document || !document->stroke_count)
    return false;
  const KcInkStroke *stroke = &document->strokes[document->stroke_count - 1U];
  if (stroke->deleted || !stroke->point_count)
    return false;
  uint32_t first = stroke->point_count > 1 ? stroke->point_count - 2U : 0U;
  Canvas canvas_target = {pixels, stride, KC_SCREEN_WIDTH, KC_SCREEN_HEIGHT,
                          NULL};
  draw_ink_stroke(&canvas_target, document, stroke, first, canvas, canvas);
  const KcInkPoint *a = &document->points[stroke->first_point + first];
  const KcInkPoint *b =
      &document->points[stroke->first_point + stroke->point_count - 1U];
  int radius_a = stroke_radius(stroke, a) + 4;
  int radius_b = stroke_radius(stroke, b) + 4;
  int radius = radius_a > radius_b ? radius_a : radius_b;
  int left = (a->x < b->x ? a->x : b->x) - radius;
  int top = (a->y < b->y ? a->y : b->y) - radius;
  int right = (a->x > b->x ? a->x : b->x) + radius + 1;
  int bottom = (a->y > b->y ? a->y : b->y) + radius + 1;
  if (left < canvas.x)
    left = canvas.x;
  if (top < canvas.y)
    top = canvas.y;
  if (right > canvas.x + canvas.width)
    right = canvas.x + canvas.width;
  if (bottom > canvas.y + canvas.height)
    bottom = canvas.y + canvas.height;
  *dirty = (KcRect){left, top, right - left, bottom - top};
  return dirty->width > 0 && dirty->height > 0;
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
    return kc_app_start_review(app, now, app->session_limit, app->include_new);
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
  case KC_ACTION_SELECT_INPUT:
    kc_app_select_input(app, (size_t)c->value);
    return KC_OK;
  case KC_ACTION_SELECT_OUTPUT:
    if (app->screen == KC_SCREEN_REVIEW_ANSWER &&
        (size_t)c->value != app->rated_output_count)
      return KC_ERR_CONFLICT;
    kc_app_select_output(app, (size_t)c->value);
    return KC_OK;
  case KC_ACTION_EDIT_LAYER:
    if (app->active_output >= app->output_count)
      return KC_ERR_INVARIANT;
    return kc_app_open_editor(app, app->outputs[app->active_output].layer_id);
  case KC_ACTION_SAVE_EDITOR:
    return kc_app_save_editor(app);
  case KC_ACTION_CANCEL_EDITOR:
    kc_app_cancel_editor(app);
    return KC_OK;
  case KC_ACTION_SET_INK_TOOL:
    return kc_app_set_ink_tool(app, (int)c->value, now);
  case KC_ACTION_SET_INK_STYLE:
    return kc_app_set_ink_style(app, (int)c->value, now);
  case KC_ACTION_SET_INK_PRESSURE:
    return kc_app_set_ink_pressure(app, (int)c->value, now);
  case KC_ACTION_SET_INK_COLOR:
    return kc_app_set_ink_color(app, (int)c->value, now);
  case KC_ACTION_CHANGE_BRUSH_SIZE:
    return kc_app_change_brush_size(app, (int)c->value, now);
  case KC_ACTION_CHANGE_SESSION_LIMIT:
    kc_app_change_session_limit(app, (int)c->value);
    return KC_OK;
  case KC_ACTION_TOGGLE_INCLUDE_NEW:
    kc_app_toggle_include_new(app);
    return KC_OK;
  case KC_ACTION_TOGGLE_SHUFFLE:
    kc_app_toggle_shuffle(app);
    return KC_OK;
  case KC_ACTION_EXIT:
    app->quit_requested = true;
    return KC_OK;
  case KC_ACTION_TOGGLE_KEYBOARD:
    kc_app_toggle_keyboard(app);
    return KC_OK;
  case KC_ACTION_CYCLE_KEYBOARD:
    kc_app_cycle_keyboard_layout(app);
    return KC_OK;
  case KC_ACTION_INSERT_CODEPOINT: {
    char utf8[5];
    encode_codepoint((int)c->value, utf8);
    return kc_app_editor_insert_text(app, utf8) ? KC_OK : KC_ERR_CONFLICT;
  }
  case KC_ACTION_BACKSPACE:
    return kc_app_editor_backspace(app) ? KC_OK : KC_ERR_CONFLICT;
  default:
    return KC_ERR_ARGUMENT;
  }
}
