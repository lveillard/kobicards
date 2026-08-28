#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include "stb_truetype.h"

#include "kc_ui.h"
#include "kc_icons.h"
#include "kc_keyboard.h"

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
static const uint32_t RED = RGB(184, 32, 58);
static const uint32_t AMBER = RGB(184, 111, 0);
static const uint32_t GREEN = RGB(0, 120, 76);
static const uint32_t WARM = RGB(246, 241, 229);
static const uint32_t BLUE = RGB(0, 101, 189);
static const uint32_t HAIRLINE = RGB(220, 217, 209);

#define KC_DECK_LAYER_PAGE 9
#define KC_CARD_EDITOR_PAGE 9

typedef struct {
  uint32_t *pixels;
  int stride, width, height;
  KcFonts *fonts;
} Canvas;

static void circle(Canvas *c, int center_x, int center_y, int radius,
                   uint32_t color);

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

static bool inside_round_rect(int x, int y, int width, int height,
                              int radius) {
  if (radius <= 0)
    return true;
  int cx = x < radius ? radius : (x >= width - radius ? width - radius - 1 : x);
  int cy = y < radius ? radius : (y >= height - radius ? height - radius - 1 : y);
  int dx = x - cx;
  int dy = y - cy;
  return dx * dx + dy * dy <= radius * radius;
}

static void round_fill(Canvas *c, KcRect r, int radius, uint32_t color) {
  if (radius < 0)
    radius = 0;
  if (radius * 2 > r.width)
    radius = r.width / 2;
  if (radius * 2 > r.height)
    radius = r.height / 2;
  for (int y = 0; y < r.height; ++y)
    for (int x = 0; x < r.width; ++x)
      if (inside_round_rect(x, y, r.width, r.height, radius))
        fill(c, (KcRect){r.x + x, r.y + y, 1, 1}, color);
}

static void round_rect(Canvas *c, KcRect r, int radius, int thickness,
                       uint32_t background, uint32_t outline) {
  round_fill(c, r, radius, outline);
  if (thickness > 0 && r.width > thickness * 2 && r.height > thickness * 2)
    round_fill(c,
               (KcRect){r.x + thickness, r.y + thickness,
                        r.width - thickness * 2, r.height - thickness * 2},
               radius > thickness ? radius - thickness : 0, background);
}

static void line(Canvas *c, int x0, int y0, int x1, int y1, int thickness,
                 uint32_t color) {
  int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
  int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
  int error = dx + dy;
  for (;;) {
    circle(c, x0, y0, thickness / 2, color);
    if (x0 == x1 && y0 == y1)
      break;
    int twice = 2 * error;
    if (twice >= dy) {
      error += dy;
      x0 += sx;
    }
    if (twice <= dx) {
      error += dx;
      y0 += sy;
    }
  }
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

static void stamp(Canvas *c, int center_x, int center_y, int radius,
                  uint8_t style, uint32_t color) {
  if (style != 2) {
    circle(c, center_x, center_y, radius, color);
    return;
  }
  int major = radius * 3 / 2;
  int minor = radius / 2;
  if (major < 2)
    major = 2;
  if (minor < 1)
    minor = 1;
  int64_t major_squared = (int64_t)major * major;
  int64_t minor_squared = (int64_t)minor * minor;
  for (int y = -major; y <= major; ++y) {
    for (int x = -major; x <= major; ++x) {
      int u = (819 * x + 574 * y) / 1000;
      int v = (-574 * x + 819 * y) / 1000;
      if ((int64_t)u * u * minor_squared +
              (int64_t)v * v * major_squared <=
          major_squared * minor_squared)
        fill(c, (KcRect){center_x + x, center_y + y, 1, 1}, color);
    }
  }
}

static int stroke_radius(const KcInkStroke *stroke, const KcInkPoint *point) {
  int diameter = stroke->base_size;
  if (stroke->pressure_mode == 1)
    diameter = (int)((uint32_t)stroke->base_size *
                     (40U + (uint32_t)point->pressure * 120U / 65535U) /
                     100U);
  if (stroke->style == 1)
    diameter = diameter * 4 / 3;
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
  if (stroke->style == 4) {
    unsigned lighten = 173U;
    if (stroke->pressure_mode == 2)
      lighten +=
          (65535U - (unsigned)point->pressure) * (255U - 173U) / 65535U;
    return mix_with_white(stroke->color, lighten);
  }
  if (stroke->pressure_mode != 2)
    return stroke->color;
  unsigned lighten =
      (65535U - (unsigned)point->pressure) * 166U / 65535U;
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
    stamp(c, previous_x, previous_y, initial_radius, stroke->style,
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
        stamp(c, x, y, radius, stroke->style, color);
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

static bool ink_bounds(const KcInkDocument *document, KcRect *bounds) {
  if (!document || !bounds)
    return false;
  bool found = false;
  int left = 0, top = 0, right = 0, bottom = 0;
  for (size_t i = 0; i < document->stroke_count; ++i) {
    const KcInkStroke *stroke = &document->strokes[i];
    if (stroke->deleted || !stroke->point_count)
      continue;
    int padding = stroke->base_size + 8;
    if (!found) {
      left = stroke->left - padding;
      top = stroke->top - padding;
      right = stroke->right + padding;
      bottom = stroke->bottom + padding;
      found = true;
    } else {
      if (stroke->left - padding < left)
        left = stroke->left - padding;
      if (stroke->top - padding < top)
        top = stroke->top - padding;
      if (stroke->right + padding > right)
        right = stroke->right + padding;
      if (stroke->bottom + padding > bottom)
        bottom = stroke->bottom + padding;
    }
  }
  if (!found)
    return false;
  *bounds = (KcRect){left, top, right - left + 1, bottom - top + 1};
  return true;
}

static void draw_ink_fitted(Canvas *c, const KcInkDocument *document,
                            KcRect target) {
  KcRect source;
  if (!ink_bounds(document, &source) || source.width < 1 || source.height < 1)
    return;
  KcRect fitted = target;
  if ((int64_t)target.width * source.height <=
      (int64_t)target.height * source.width) {
    fitted.height = source.height * target.width / source.width;
    if (fitted.height < 1)
      fitted.height = 1;
    fitted.y += (target.height - fitted.height) / 2;
  } else {
    fitted.width = source.width * target.height / source.height;
    if (fitted.width < 1)
      fitted.width = 1;
    fitted.x += (target.width - fitted.width) / 2;
  }
  draw_ink(c, document, source, fitted);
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

static size_t utf8_sequence_size(const char *text) {
  unsigned char lead = (unsigned char)*text;
  if (lead < 0x80U)
    return 1;
  if ((lead & 0xe0U) == 0xc0U)
    return 2;
  if ((lead & 0xf0U) == 0xe0U)
    return 3;
  if ((lead & 0xf8U) == 0xf0U)
    return 4;
  return 1;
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

    if (text_width(fonts, word, size) > max_width) {
      if (lines[line_count][0] && ++line_count >= KC_WRAP_LINES)
        return KC_WRAP_LINES + 1;
      const char *part = word;
      while (*part) {
        size_t bytes = utf8_sequence_size(part);
        size_t used = strlen(lines[line_count]);
        if (used + bytes >= KC_WRAP_BYTES)
          return KC_WRAP_LINES + 1;
        char candidate[KC_WRAP_BYTES];
        memcpy(candidate, lines[line_count], used);
        memcpy(candidate + used, part, bytes);
        candidate[used + bytes] = '\0';
        if (lines[line_count][0] &&
            text_width(fonts, candidate, size) > max_width) {
          if (++line_count >= KC_WRAP_LINES)
            return KC_WRAP_LINES + 1;
          used = 0;
        }
        memcpy(lines[line_count] + used, part, bytes);
        lines[line_count][used + bytes] = '\0';
        part += bytes;
      }
      if (!separator)
        break;
      cursor++;
      if (separator == '\n' && ++line_count >= KC_WRAP_LINES)
        break;
      continue;
    }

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

  if (line_count > KC_WRAP_LINES) {
    line_count = KC_WRAP_LINES;
    size_t used = strlen(lines[line_count - 1]);
    if (used + 3U < KC_WRAP_BYTES) {
      memcpy(lines[line_count - 1] + used, "\xe2\x80\xa6", 4U);
    }
  }

  int line_height = (int)(size * 1.22f);
  int first_baseline =
      bounds.y + (bounds.height - line_count * line_height) / 2 + (int)size;
  for (int i = 0; i < line_count; ++i)
    draw_text(c, lines[i], bounds.x + bounds.width / 2,
              first_baseline + i * line_height, size, color, true);
}

static void draw_positioned_text(Canvas *c, const char *text, KcRect canvas,
                                 int x_permille, int y_permille,
                                 bool centered) {
  if (!text || !text[0])
    return;
  int anchor_x = canvas.x + canvas.width * x_permille / 1000;
  int anchor_y = canvas.y + canvas.height * y_permille / 1000;
  int side = anchor_x - canvas.x;
  int other_side = canvas.x + canvas.width - anchor_x;
  if (other_side < side)
    side = other_side;
  int available = centered ? side * 2 - 30
                           : canvas.x + canvas.width - anchor_x - 30;
  if (available < 180)
    available = 180;
  char lines[KC_WRAP_LINES][KC_WRAP_BYTES];
  float size = 42.0f;
  int count = wrap_text(c->fonts, text, size, available, lines);
  if (count > KC_WRAP_LINES)
    count = KC_WRAP_LINES;
  int vertical_lines =
      (canvas.y + canvas.height - anchor_y - (int)size) / 52 + 1;
  if (vertical_lines < 1)
    vertical_lines = 1;
  if (count > vertical_lines)
    count = vertical_lines;
  for (int i = 0; i < count; ++i)
    draw_text(c, lines[i], anchor_x,
              anchor_y + (int)size + i * 52, size, INK, centered);
}

#define KC_READER_LINES 20

static size_t reader_page(KcFonts *fonts, const char *text, size_t offset,
                          float size, int max_width,
                          char lines[KC_READER_LINES][KC_WRAP_BYTES],
                          int *line_count) {
  memset(lines, 0, KC_READER_LINES * KC_WRAP_BYTES);
  *line_count = 0;
  size_t length = strlen(text);
  if (offset >= length)
    return offset;
  const char *cursor = text + offset;
  int line_index = 0;
  while (*cursor && line_index < KC_READER_LINES) {
    while (*cursor == ' ')
      cursor++;
    if (!*cursor)
      break;
    const char *word_start = cursor;
    while (*cursor && *cursor != ' ' && *cursor != '\n')
      cursor++;
    size_t word_size = (size_t)(cursor - word_start);
    char word[KC_WRAP_BYTES];
    if (word_size >= sizeof(word))
      word_size = sizeof(word) - 1U;
    memcpy(word, word_start, word_size);
    word[word_size] = '\0';
    if (text_width(fonts, word, size) > max_width) {
      if (lines[line_index][0] && ++line_index >= KC_READER_LINES) {
        cursor = word_start;
        break;
      }
      cursor = word_start;
      const char *word_end = word_start + word_size;
      while (cursor < word_end) {
        size_t bytes = utf8_sequence_size(cursor);
        size_t used = strlen(lines[line_index]);
        char candidate[KC_WRAP_BYTES];
        if (used + bytes >= sizeof(candidate))
          break;
        memcpy(candidate, lines[line_index], used);
        memcpy(candidate + used, cursor, bytes);
        candidate[used + bytes] = '\0';
        if (lines[line_index][0] &&
            text_width(fonts, candidate, size) > max_width) {
          if (++line_index >= KC_READER_LINES)
            break;
          continue;
        }
        memcpy(lines[line_index] + used, cursor, bytes);
        lines[line_index][used + bytes] = '\0';
        cursor += bytes;
      }
      if (cursor < word_end)
        break;
      char separator = *cursor;
      if (separator)
        cursor++;
      if (separator == '\n' && ++line_index >= KC_READER_LINES)
        break;
      continue;
    }
    char candidate[KC_WRAP_BYTES];
    bool fits_buffer =
        join_word(candidate, sizeof(candidate), lines[line_index], word);
    if (lines[line_index][0] &&
        (!fits_buffer || text_width(fonts, candidate, size) > max_width)) {
      line_index++;
      if (line_index >= KC_READER_LINES) {
        cursor = word_start;
        break;
      }
      (void)join_word(lines[line_index], KC_WRAP_BYTES, "", word);
    } else if (fits_buffer) {
      memcpy(lines[line_index], candidate, strlen(candidate) + 1U);
    }
    char separator = *cursor;
    if (separator)
      cursor++;
    if (separator == '\n') {
      line_index++;
      if (line_index >= KC_READER_LINES)
        break;
    }
  }
  *line_count = line_index >= KC_READER_LINES
                    ? KC_READER_LINES
                    : line_index + (lines[line_index][0] ? 1 : 0);
  return (size_t)(cursor - text);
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

static void icon(Canvas *c, UiIcon value, int center_x, int center_y,
                 int size, uint32_t color) {
  const KcIconPoint *points = kc_icon_points(value);
  if (!points)
    return;
  int thickness = size >= 40 ? 4 : 3;
  bool have_previous = false;
  int previous_x = 0, previous_y = 0;
  for (size_t i = 0;; ++i) {
    if (points[i].x == 127 && points[i].y == 127) {
      if (i > 0 && points[i - 1].x == 127 && points[i - 1].y == 127)
        break;
      have_previous = false;
      continue;
    }
    int x = center_x + ((int)points[i].x - 12) * size / 24;
    int y = center_y + ((int)points[i].y - 12) * size / 24;
    if (have_previous)
      line(c, previous_x, previous_y, x, y, thickness, color);
    previous_x = x;
    previous_y = y;
    have_previous = true;
  }
}

static void button_icon(Canvas *c, KcUiFrame *f, const char *id, KcRect r,
                        const char *label, KcAction action, int64_t value,
                        uint32_t background, UiIcon symbol) {
  uint32_t foreground = background == CARD || background == WARM ? INK : CARD;
  uint32_t outline = background == CARD || background == WARM ? INK : background;
  round_rect(c, r, 20, 2, background, outline);
  draw_text(c, label, r.x + r.width / 2, r.y + r.height / 2 + 13, 32,
            foreground, true);
  if (symbol != ICON_NONE)
    icon(c, symbol, r.x + 38, r.y + r.height / 2, 28, foreground);
  add_control(f, id, r, action, value);
}

static void button(Canvas *c, KcUiFrame *f, const char *id, KcRect r,
                   const char *label, KcAction action, int64_t value,
                   uint32_t background) {
  button_icon(c, f, id, r, label, action, value, background, ICON_NONE);
}

static void icon_button(Canvas *c, KcUiFrame *f, const char *id, KcRect r,
                        UiIcon symbol, KcAction action, int64_t value,
                        uint32_t background, uint32_t foreground) {
  round_rect(c, r, 18, 0, background, background);
  icon(c, symbol, r.x + r.width / 2, r.y + r.height / 2, 30, foreground);
  add_control(f, id, r, action, value);
}

static void top_action(Canvas *c, KcUiFrame *f, const char *title,
                       KcAction navigation, bool centered) {
  fill(c, (KcRect){0, 0, c->width, 132}, CARD);
  fill(c, (KcRect){0, 130, c->width, 2}, INK);
  if (navigation != KC_ACTION_NONE) {
    KcRect r = {22, 25, 82, 72};
    round_rect(c, r, 18, 0, WARM, WARM);
    icon(c, ICON_BACK, r.x + r.width / 2, r.y + r.height / 2, 30, INK);
    add_control(f, navigation == KC_ACTION_PREVIOUS_CARD
                       ? "review.previous"
                       : "nav.back",
                r, navigation, 0);
  }
  draw_text(c, title, centered ? c->width / 2
                               : (navigation != KC_ACTION_NONE ? 126 : 32),
            82, 38, INK, centered);
}

static void top(Canvas *c, KcUiFrame *f, const char *title, bool back) {
  top_action(c, f, title, back ? KC_ACTION_BACK : KC_ACTION_NONE, false);
}

static const KcCellRow *cell_for(const KcApp *app, int64_t layer) {
  for (size_t i = 0; i < app->cell_count; i++)
    if (app->cells[i].layer_id == layer)
      return &app->cells[i];
  return NULL;
}

static const KcInkDocument *ink_for(const KcApp *app, int64_t layer) {
  for (size_t i = 0; i < app->cell_count; ++i)
    if (app->cells[i].layer_id == layer)
      return &app->cell_ink[i];
  return NULL;
}

static void layer_path(char *output, size_t capacity, const char *parent,
                       const char *label) {
  if (!output || !capacity)
    return;
  if (parent && *parent)
    snprintf(output, capacity, "%s / %s", parent, label);
  else
    snprintf(output, capacity, "%s", label);
}

static void layer_path_for(const KcApp *app, int64_t layer, char *output,
                           size_t capacity) {
  for (size_t i = 0; i < app->cell_count; ++i)
    if (app->cells[i].layer_id == layer) {
      layer_path(output, capacity, app->cells[i].parent_label,
                 app->cells[i].label);
      return;
    }
  for (size_t i = 0; i < app->builder_layer_count; ++i)
    if (app->builder_layers[i].layer_id == layer) {
      layer_path(output, capacity, app->builder_layers[i].parent_label,
                 app->builder_layers[i].label);
      return;
    }
  snprintf(output, capacity, "LAYER");
}

static const char *selected_deck_title(const KcApp *app) {
  return app->deck_title[0] ? app->deck_title : "DECK";
}

static void content_box_height(Canvas *c, int y, int height, const char *label,
                               const char *text, const KcInkDocument *ink) {
  KcRect r = {52, y, c->width - 104, height};
  round_rect(c, r, 24, 0, CARD, CARD);
  draw_text(c, label, r.x + 28, r.y + 52, 28, MUTED, false);
  bool has_ink = ink && kc_ink_has_content(ink);
  const char *value = text && *text ? text : (has_ink ? "" : "EMPTY");
  draw_wrapped_center(c, value,
                      (KcRect){r.x + 28, r.y + 68, r.width - 56, r.height - 82},
                      text && *text ? INK : MUTED);
  if (has_ink)
    draw_ink_fitted(c, ink,
                    (KcRect){r.x + 24, r.y + 70, r.width - 48,
                             r.height - 84});
}

static void cell_box_height(Canvas *c, int y, int height,
                            const KcCellRow *cell,
                            const KcInkDocument *ink) {
  if (!cell) {
    content_box_height(c, y, height, "LAYER", "", ink);
    return;
  }
  char path[2 * KC_LABEL_CAP + 4];
  layer_path(path, sizeof(path), cell->parent_label, cell->label);
  if (cell->editor_mode != KC_EDITOR_MIXED) {
    content_box_height(c, y, height, path,
                       cell->has_text ? cell->text : "", ink);
    return;
  }
  KcRect box = {52, y, c->width - 104, height};
  KcRect content = {box.x + 24, box.y + 68, box.width - 48,
                    box.height - 84};
  round_rect(c, box, 24, 0, CARD, CARD);
  draw_text(c, path, box.x + 28, box.y + 52, 30, MUTED, false);
  bool has_ink = ink && kc_ink_has_content(ink);
  if (!cell->has_text && !has_ink)
    draw_wrapped_center(c, "EMPTY", content, MUTED);
  if (cell->has_text)
    draw_positioned_text(c, cell->text, content, cell->text_x, cell->text_y,
                         cell->text_centered);
  if (has_ink)
    draw_ink_fitted(c, ink, content);
}

static void cell_box(Canvas *c, int y, const KcCellRow *cell,
                     const KcInkDocument *ink) {
  cell_box_height(c, y, 250, cell, ink);
}

static float label_size(KcFonts *fonts, const char *label, int width) {
  float size = 30.0f;
  while (size > 28.0f && text_width(fonts, label, size) > width - 20)
    size -= 1.0f;
  return size;
}

static void layer_tabs_status(Canvas *c, KcUiFrame *frame,
                              const KcLayerRow *layers, size_t count,
                              size_t active, int y, KcAction action,
                              const char *id_prefix, const bool *completed) {
  if (!count)
    return;
  if (count > 6) {
    KcRect rect = {52, y, 1160, 78};
    round_rect(c, rect, 16, 3, CARD, INK);
    char label[2 * KC_LABEL_CAP + 64];
    size_t completed_count = 0;
    if (completed)
      for (size_t i = 0; i < count; ++i)
        completed_count += completed[i] ? 1U : 0U;
    char path[2 * KC_LABEL_CAP + 4];
    layer_path(path, sizeof(path), layers[active].parent_label,
               layers[active].label);
    if (completed)
      snprintf(label, sizeof(label), "%s   %u / %u   %u ANSWERED   ›",
               path, (unsigned)(active + 1), (unsigned)count,
               (unsigned)completed_count);
    else
      snprintf(label, sizeof(label), "%s   %u / %u   ›", path,
               (unsigned)(active + 1), (unsigned)count);
    draw_text(c, label, rect.x + rect.width / 2, rect.y + 50, 27, INK, true);
    KcLayerTarget target = action == KC_ACTION_SELECT_INPUT
                               ? KC_LAYER_TARGET_INPUT
                               : KC_LAYER_TARGET_OUTPUT;
    char id[64];
    snprintf(id, sizeof(id), "%s.choose", id_prefix);
    add_control(frame, id, rect, KC_ACTION_OPEN_LAYER_PICKER, target);
    return;
  }
  size_t page_count = count;
  int gap = 12;
  int start_x = 52;
  int width = (1160 - gap * ((int)page_count - 1)) / (int)page_count;
  for (size_t visible = 0; visible < page_count; ++visible) {
    size_t index = visible;
    KcRect rect = {start_x + (width + gap) * (int)visible, y, width, 72};
    round_rect(c, rect, 16, index == active ? 3 : 0,
               index == active ? CARD : WARM,
               index == active ? INK : WARM);
    char path[2 * KC_LABEL_CAP + 4];
    layer_path(path, sizeof(path), layers[index].parent_label,
               layers[index].label);
    draw_text(c, path, rect.x + rect.width / 2, rect.y + 46,
              label_size(c->fonts, path, rect.width), INK,
              true);
    if (completed && completed[index] && rect.width >= 120) {
      int badge_x = rect.x + rect.width - 24;
      int badge_y = rect.y + 20;
      circle(c, badge_x, badge_y, 15, INK);
      icon(c, ICON_CHECK, badge_x, badge_y, 13, CARD);
    }
    char id[64];
    snprintf(id, sizeof(id), "%s.%s", id_prefix, layers[index].layer_key);
    add_control(frame, id, rect, action, (int64_t)index);
  }
}

static void layer_tabs(Canvas *c, KcUiFrame *frame, const KcLayerRow *layers,
                       size_t count, size_t active, int y, KcAction action,
                       const char *id_prefix) {
  layer_tabs_status(c, frame, layers, count, active, y, action, id_prefix,
                    NULL);
}

static void cell_tabs(Canvas *c, KcUiFrame *frame, const KcCellRow *cells,
                      size_t count, size_t active, int y) {
  if (!count)
    return;
  if (count > 6) {
    KcRect rect = {52, y, 1160, 78};
    round_rect(c, rect, 16, 3, CARD, INK);
    char label[2 * KC_LABEL_CAP + 64];
    char path[2 * KC_LABEL_CAP + 4];
    layer_path(path, sizeof(path), cells[active].parent_label,
               cells[active].label);
    snprintf(label, sizeof(label), "%s   %u / %u   ›", path,
             (unsigned)(active + 1), (unsigned)count);
    draw_text(c, label, rect.x + rect.width / 2, rect.y + 50, 27, INK, true);
    add_control(frame, "cells.choose", rect, KC_ACTION_OPEN_LAYER_PICKER,
                KC_LAYER_TARGET_CELL);
    return;
  }
  size_t page_count = count;
  int gap = 12;
  int start_x = 52;
  int width = (1160 - gap * ((int)page_count - 1)) / (int)page_count;
  for (size_t visible = 0; visible < page_count; ++visible) {
    size_t index = visible;
    KcRect rect = {start_x + (width + gap) * (int)visible, y, width, 72};
    round_rect(c, rect, 16, index == active ? 3 : 0,
               index == active ? CARD : WARM,
               index == active ? INK : WARM);
    char path[2 * KC_LABEL_CAP + 4];
    layer_path(path, sizeof(path), cells[index].parent_label,
               cells[index].label);
    draw_text(c, path, rect.x + rect.width / 2, rect.y + 46,
              label_size(c->fonts, path, rect.width), INK, true);
    char id[64];
    snprintf(id, sizeof(id), "cell.%s", cells[index].layer_key);
    add_control(frame, id, rect, KC_ACTION_SELECT_CELL, (int64_t)index);
  }
}

static void selector(Canvas *c, KcUiFrame *frame, const char *id, KcRect rect,
                     const char *label, KcAction action, int64_t value,
                     bool selected) {
  round_rect(c, rect, 16, selected ? 3 : 0,
             selected ? CARD : WARM, selected ? INK : WARM);
  draw_text(c, label, rect.x + rect.width / 2, rect.y + rect.height / 2 + 11,
            27, INK, true);
  if (selected && rect.width >= 150)
    icon(c, ICON_CHECK, rect.x + rect.width - 28,
         rect.y + rect.height / 2, 20, INK);
  if (action != KC_ACTION_NONE)
    add_control(frame, id, rect, action, value);
}

static void choice(Canvas *c, KcUiFrame *frame, const char *id, KcRect rect,
                   const char *label, KcAction action, int64_t value,
                   bool selected) {
  uint32_t background = selected ? INK : CARD;
  uint32_t foreground = selected ? CARD : INK;
  round_rect(c, rect, 16, selected ? 0 : 2, background, INK);
  draw_text(c, label, rect.x + rect.width / 2,
            rect.y + rect.height / 2 + 11, 27, foreground, true);
  add_control(frame, id, rect, action, value);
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

static void keyboard(Canvas *c, KcUiFrame *frame, const KcApp *app, int y) {
  int layout = app->keyboard_layout;
  const KcKeyboardLayout *layout_data = kc_keyboard_layout(layout);
  const KcKeyboardPage *page = kc_keyboard_page(layout, app->keyboard_page);
  if (!layout_data || !page)
    return;
  for (int row = 0; row < 3; ++row) {
    for (int column = 0; column < 10; ++column) {
      size_t key = (size_t)(row * 10 + column);
      int codepoint = kc_keyboard_codepoint(
          layout, app->keyboard_page, app->keyboard_shift, key);
      char label[5];
      encode_codepoint(codepoint, label);
      char id[32];
      snprintf(id, sizeof(id), "keyboard.%d.%d", row, column);
      selector(c, frame, id,
               (KcRect){52 + column * 116, y + row * 94, 104, 88}, label,
               KC_ACTION_INSERT_CODEPOINT, codepoint, false);
    }
  }
  char layout_label[32];
  snprintf(layout_label, sizeof(layout_label), "%s  ›", layout_data->label);
  button(c, frame, "keyboard.layout", (KcRect){52, y + 282, 184, 88},
         layout_label, KC_ACTION_OPEN_KEYBOARD_LAYOUT, 0, CARD);
  char page_label[32];
  snprintf(page_label, sizeof(page_label), "%s  %d/%d", page->label,
           app->keyboard_page + 1, (int)layout_data->page_count);
  button(c, frame, "keyboard.page", (KcRect){246, y + 282, 190, 88},
         page_label, KC_ACTION_CYCLE_KEYBOARD_PAGE, 0, CARD);
  KcRect shift = {446, y + 282, 150, 88};
  if (page->shiftable) {
    selector(c, frame, "keyboard.shift", shift, "SHIFT",
             KC_ACTION_TOGGLE_KEYBOARD_SHIFT, 0, app->keyboard_shift);
  } else {
    round_rect(c, shift, 16, 2, PAPER, HAIRLINE);
    draw_text(c, "SHIFT", shift.x + shift.width / 2,
              shift.y + shift.height / 2 + 10, 24, MUTED, true);
  }
  button(c, frame, "keyboard.space", (KcRect){606, y + 282, 210, 88}, "SPACE",
         KC_ACTION_INSERT_CODEPOINT, ' ', CARD);
  button(c, frame, "keyboard.backspace", (KcRect){826, y + 282, 246, 88},
         "BACKSPACE", KC_ACTION_BACKSPACE, 0, CARD);
  button(c, frame, "keyboard.hide", (KcRect){1082, y + 282, 130, 88}, "HIDE",
         KC_ACTION_TOGGLE_KEYBOARD, 0, CARD);
}

static void keyboard_layout_modal(Canvas *c, KcUiFrame *frame,
                                  const KcApp *app) {
  frame->control_count = 0;
  fill(c, (KcRect){0, 0, c->width, c->height}, WARM);
  KcRect dialog = {132, 325, 1000, 1010};
  round_rect(c, dialog, 32, 3, CARD, INK);
  draw_text(c, "KEYBOARD LANGUAGE", c->width / 2, 430, 42, INK, true);
  for (int i = 0; i < KC_KEYBOARD_LAYOUT_COUNT; ++i) {
    const KcKeyboardLayout *layout = kc_keyboard_layout(i);
    char id[32];
    snprintf(id, sizeof(id), "keyboard.language.%d", i);
    char label[48];
    snprintf(label, sizeof(label), "%s  ·  %s", layout->label,
             layout->language);
    choice(c, frame, id, (KcRect){222, 500 + i * 150, 820, 108}, label,
           KC_ACTION_SET_KEYBOARD_LAYOUT, i, app->keyboard_layout == i);
  }
  button(c, frame, "keyboard.language.cancel",
         (KcRect){352, 1145, 560, 94}, "CANCEL",
         KC_ACTION_CLOSE_KEYBOARD_LAYOUT, 0, CARD);
}

bool kc_ui_render(const KcApp *app, uint32_t *pixels, int stride,
                  KcFonts *fonts, KcUiFrame *frame) {
  if (!app || !pixels || !fonts || !frame || stride < KC_SCREEN_WIDTH)
    return false;
  memset(frame, 0, sizeof(*frame));
  Canvas c = {pixels, stride, KC_SCREEN_WIDTH, KC_SCREEN_HEIGHT, fonts};
  fill(&c, (KcRect){0, 0, c.width, c.height}, PAPER);
  if (app->screen == KC_SCREEN_DECKS) {
    top(&c, frame, "Kobicards", false);
    button_icon(&c, frame, "app.exit", (KcRect){1080, 25, 162, 72}, "EXIT",
                KC_ACTION_EXIT, 0, WARM, ICON_EXIT);
    draw_text(&c, "MY DECKS", 52, 205, 30, MUTED, false);
    int y = 235;
    for (size_t i = 0; i < app->deck_count; i++, y += 188) {
      KcRect r = {52, y, 1160, 154};
      round_rect(&c, r, 24, 0, CARD, CARD);
      KcRect badge = {r.x + 24, r.y + 25, 104, 104};
      round_rect(&c, badge, 22, 0, i % 2 ? BLUE : RED, i % 2 ? BLUE : RED);
      icon(&c, ICON_DECK, badge.x + badge.width / 2,
           badge.y + badge.height / 2, 42, CARD);
      draw_text(&c, app->decks[i].title, r.x + 158, r.y + 74, 40, INK, false);
      draw_text(&c, "›", r.x + r.width - 48, r.y + 94, 42, INK, true);
      char id[64];
      snprintf(id, sizeof(id), "deck.%s", app->decks[i].deck_key);
      add_control(frame, id, r, KC_ACTION_SELECT_DECK, app->decks[i].deck_id);
    }
    if (app->deck_offset > 0)
      button(&c, frame, "decks.previous", (KcRect){52, 1370, 260, 82},
             "PREVIOUS", KC_ACTION_PAGE_DECKS, -1, CARD);
    button_icon(&c, frame, "decks.new", (KcRect){52, 1480, 1160, 100},
                "NEW DECK", KC_ACTION_NEW_DECK, 0, INK, ICON_ADD);
    if (app->deck_has_next)
      button(&c, frame, "decks.next", (KcRect){952, 1370, 260, 82}, "NEXT",
             KC_ACTION_PAGE_DECKS, 1, CARD);
  } else if (app->screen == KC_SCREEN_DECK_HOME) {
    top(&c, frame, selected_deck_title(app), true);
    KcRect edit_deck = {1136, 25, 76, 72};
    round_rect(&c, edit_deck, 18, 0, WARM, WARM);
    icon(&c, ICON_SETTINGS, edit_deck.x + edit_deck.width / 2,
         edit_deck.y + edit_deck.height / 2, 30, INK);
    add_control(frame, "deck.settings", edit_deck,
                KC_ACTION_OPEN_DECK_SETTINGS, 0);
    KcRect deck_card = {36, 190, 1192, 590};
    round_rect(&c, deck_card, 30, 0, CARD, CARD);
    KcRect badge = {72, 235, 128, 128};
    round_rect(&c, badge, 26, 0, RED, RED);
    icon(&c, ICON_DECK, badge.x + badge.width / 2,
         badge.y + badge.height / 2, 54, CARD);
    draw_text(&c, selected_deck_title(app), 236, 300, 48, INK, false);
    button_icon(&c, frame, "deck.study", (KcRect){64, 430, 1136, 142},
                "STUDY", KC_ACTION_OPEN_STUDY, 0, INK, ICON_STUDY);
    button_icon(&c, frame, "deck.explore", (KcRect){64, 610, 1136, 126},
                "EXPLORE CARDS", KC_ACTION_OPEN_EXPLORE, 0, WARM,
                ICON_EXPLORE);
  } else if (app->screen == KC_SCREEN_DECK_SETTINGS) {
    top(&c, frame, "DECK SETTINGS", true);
    button(&c, frame, "deck.rename", (KcRect){944, 25, 268, 72},
           "RENAME DECK", KC_ACTION_RENAME_DECK, 0, WARM);
    draw_text(&c, "LAYERS", 52, 185, 28, MUTED, false);
    size_t start = (size_t)app->deck_layer_offset;
    size_t end = start + KC_DECK_LAYER_PAGE;
    if (end > app->deck_layer_count)
      end = app->deck_layer_count;
    int y = 215;
    static const char *capabilities[] = {"TEXT", "INK", "MIXED"};
    for (size_t i = start; i < end; ++i, y += 112) {
      KcRect row = {52, y, 1160, 88};
      round_rect(&c, row, 18, 0, CARD, CARD);
      const KcLayerRow *layer = &app->deck_layers[i];
      int label_x = layer->parent_layer_id ? 112 : 78;
      draw_text(&c, layer->label, label_x, y + 56,
                layer->content_enabled ? 31 : 35, INK, false);
      char id[64];
      if (layer->content_enabled) {
        snprintf(id, sizeof(id), "deck.layer.default-mode.%u", (unsigned)i);
        selector(&c, frame, id, (KcRect){790, y + 9, 250, 70},
                 capabilities[layer->default_editor_mode],
                 KC_ACTION_CYCLE_LAYER_DEFAULT_MODE, (int64_t)i, false);
      } else {
        snprintf(id, sizeof(id), "deck.layer.add-child.%u", (unsigned)i);
        button(&c, frame, id, (KcRect){790, y + 9, 250, 70}, "ADD CHILD",
               KC_ACTION_ADD_SUBLAYER, layer->layer_id, WARM);
      }
      snprintf(id, sizeof(id), "deck.layer.rename.%u", (unsigned)i);
      icon_button(&c, frame, id, (KcRect){1060, y + 9, 126, 70}, ICON_EDIT,
                  KC_ACTION_RENAME_LAYER, layer->layer_id, WARM,
                  INK);
    }
    if (start > 0)
      button(&c, frame, "deck.layers.previous", (KcRect){52, 1370, 280, 82},
             "PREVIOUS", KC_ACTION_PAGE_DECK_LAYERS, -1, CARD);
    if (end < app->deck_layer_count)
      button(&c, frame, "deck.layers.next", (KcRect){932, 1370, 280, 82},
             "NEXT", KC_ACTION_PAGE_DECK_LAYERS, 1, CARD);
    if (app->deck_layer_count < KC_APP_LAYERS) {
      button_icon(&c, frame, "deck.group.add", (KcRect){52, 1480, 550, 100},
                  "ADD GROUP", KC_ACTION_ADD_GROUP, 0, WARM, ICON_ADD);
      button_icon(&c, frame, "deck.layer.add", (KcRect){622, 1480, 590, 100},
                  "ADD LAYER", KC_ACTION_ADD_LAYER, 0, INK, ICON_ADD);
    }
  } else if (app->screen == KC_SCREEN_PROFILES) {
    top(&c, frame, "STUDY PATHS", true);
    button_icon(&c, frame, "profiles.new", (KcRect){1000, 25, 242, 72},
                "NEW PATH", KC_ACTION_NEW_PROFILE, 0, WARM, ICON_ADD);
    int y = 190;
    for (size_t i = 0; i < app->profile_count; i++, y += 172) {
      KcRect r = {52, y, 1160, 138};
      round_rect(&c, r, 22, 0, i == 0 ? CARD : WARM,
                 i == 0 ? CARD : WARM);
      KcRect number = {r.x + 22, r.y + 22, 94, 94};
      round_rect(&c, number, 18, 0, i == 0 ? INK : CARD,
                 i == 0 ? INK : CARD);
      char ordinal[12];
      snprintf(ordinal, sizeof(ordinal), "%u", (unsigned)(i + 1));
      draw_text(&c, ordinal, number.x + number.width / 2, number.y + 62, 32,
                i == 0 ? CARD : INK, true);
      draw_text(&c, app->profiles[i].name, r.x + 148, r.y + 82, 36, INK,
                false);
      draw_text(&c, "›", r.x + r.width - 48, r.y + 86, 40, INK, true);
      char id[64];
      snprintf(id, sizeof(id), "profile.%s", app->profiles[i].profile_key);
      add_control(frame, id, r, KC_ACTION_SELECT_PROFILE,
                  app->profiles[i].profile_id);
    }
    if (app->profile_offset > 0)
      button(&c, frame, "profiles.previous", (KcRect){52, 1480, 300, 90},
             "PREVIOUS", KC_ACTION_PAGE_PROFILES, -1, CARD);
    if (app->profile_has_next)
      button(&c, frame, "profiles.next", (KcRect){912, 1480, 300, 90},
             "NEXT", KC_ACTION_PAGE_PROFILES, 1, CARD);
  } else if (app->screen == KC_SCREEN_EXPLORE_LIST) {
    top(&c, frame, "EXPLORE", true);
    if (app->explore_query[0])
      button(&c, frame, "explore.clear-search", (KcRect){542, 25, 200, 72},
             "CLEAR", KC_ACTION_CLEAR_SEARCH, 0, WARM);
    button(&c, frame, "explore.search", (KcRect){760, 25, 222, 72},
           "SEARCH", KC_ACTION_SEARCH, 0, WARM);
    button_icon(&c, frame, "concept.new", (KcRect){1000, 25, 242, 72},
                "NEW CARD", KC_ACTION_NEW_CONCEPT, 0, WARM, ICON_ADD);
    char range[96];
    int first = app->explore_count ? app->explore_offset + 1 : 0;
    int last = app->explore_offset + (int)app->explore_count;
    snprintf(range, sizeof(range), "%d–%d OF %d", first, last,
             app->explore_total);
    draw_text(&c, range, 52, 176, 28, MUTED, false);
    int page = app->explore_offset / KC_APP_PAGE + 1;
    int pages = app->explore_total
                    ? (app->explore_total + KC_APP_PAGE - 1) / KC_APP_PAGE
                    : 1;
    char page_label[48];
    snprintf(page_label, sizeof(page_label), "PAGE %d / %d", page, pages);
    draw_text(&c, page_label, 1212, 176, 28, MUTED, true);
    int y = 205;
    for (size_t i = 0; i < app->explore_count; ++i, y += 158) {
      KcRect rect = {52, y, 1160, 128};
      round_rect(&c, rect, 22, 0, CARD, CARD);
      const char *label = app->explore_concepts[i].canonical_key[0]
                              ? app->explore_concepts[i].canonical_key
                              : app->explore_concepts[i].concept_key;
      draw_text(&c, label, rect.x + 30, rect.y + 78, 38, INK, false);
      draw_text(&c, "›", rect.x + rect.width - 44, rect.y + 82, 38, INK,
                true);
      char id[64];
      snprintf(id, sizeof(id), "concept.%s",
               app->explore_concepts[i].concept_key);
      add_control(frame, id, rect, KC_ACTION_SELECT_CONCEPT,
                  app->explore_concepts[i].concept_id);
    }
    if (app->explore_offset > 0)
      button(&c, frame, "explore.previous", (KcRect){52, 1480, 300, 90},
             "PREVIOUS", KC_ACTION_PAGE_EXPLORE, -1, CARD);
    if (app->explore_has_next)
      button(&c, frame, "explore.next", (KcRect){912, 1480, 300, 90}, "NEXT",
             KC_ACTION_PAGE_EXPLORE, 1, CARD);
  } else if (app->screen == KC_SCREEN_CARD_VIEW) {
    top(&c, frame, app->full_card ? "FULL CARD" : "CARD", true);
    button_icon(&c, frame, "card.edit", (KcRect){992, 25, 220, 72},
                "EDIT CARD", KC_ACTION_OPEN_CARD_EDITOR, 0, WARM, ICON_EDIT);
    if (!app->full_card)
      cell_tabs(&c, frame, app->cells, app->cell_count, app->active_cell, 180);
    if (!app->full_card && !app->explore_stacked &&
        app->active_cell < app->cell_count)
      cell_box_height(&c, 285, 1260, &app->cells[app->active_cell],
                      &app->cell_ink[app->active_cell]);
    if (!app->full_card && !app->explore_stacked &&
        app->active_cell < app->cell_count &&
        app->cells[app->active_cell].has_text &&
        strlen(app->cells[app->active_cell].text) > 160U)
      button(&c, frame, "card.read", (KcRect){1010, 305, 176, 64}, "READ",
             KC_ACTION_OPEN_TEXT_READER,
             app->cells[app->active_cell].layer_id, WARM);
    else if (app->full_card || app->explore_stacked) {
      size_t visible_count = 0;
      for (size_t i = 0; i < app->cell_count; ++i)
        visible_count += app->full_card || app->cells[i].visible ? 1U : 0U;
      size_t skipped = 0;
      size_t shown = 0;
      size_t page_size =
          app->full_card ? KC_FULL_CARD_PAGE : KC_STACK_PAGE;
      int y = app->full_card ? 180 : 285;
      for (size_t i = 0; i < app->cell_count && shown < page_size; ++i) {
        if (!app->full_card && !app->cells[i].visible)
          continue;
        if (skipped < (size_t)app->stack_offset) {
          skipped++;
          continue;
        }
        cell_box_height(&c, y, app->full_card ? 370 : 250, &app->cells[i],
                        &app->cell_ink[i]);
        if (app->cells[i].has_text && strlen(app->cells[i].text) > 160U) {
          char read_id[64];
          snprintf(read_id, sizeof(read_id), "card.read.%lld",
                   (long long)app->cells[i].layer_id);
          button(&c, frame, read_id, (KcRect){1000, y + 16, 180, 62}, "READ",
                 KC_ACTION_OPEN_TEXT_READER, app->cells[i].layer_id, WARM);
        }
        y += app->full_card ? 394 : 290;
        shown++;
      }
      if (app->stack_offset > 0)
        button(&c, frame, "card.stack.previous", (KcRect){52, 1480, 280, 82},
               "PREVIOUS", KC_ACTION_PAGE_STACK, -1, CARD);
      if ((size_t)app->stack_offset + shown < visible_count)
        button(&c, frame, "card.stack.next", (KcRect){932, 1480, 280, 82},
               "NEXT", KC_ACTION_PAGE_STACK, 1, CARD);
    }
  } else if (app->screen == KC_SCREEN_CARD_EDITOR) {
    top(&c, frame, "EDIT CARD", true);
    button_icon(&c, frame, "card-editor.save", (KcRect){1010, 25, 202, 72},
                "SAVE", KC_ACTION_SAVE_CARD_EDITOR, 0, INK, ICON_CHECK);
    choice(&c, frame, "layout.focus", (KcRect){52, 170, 560, 82},
           "ONE LAYER", KC_ACTION_TOGGLE_CARD_LAYOUT, 0,
           !app->explore_stacked);
    choice(&c, frame, "layout.stack", (KcRect){652, 170, 560, 82},
           "STACKED", KC_ACTION_TOGGLE_CARD_LAYOUT, 1,
           app->explore_stacked);
    draw_text(&c, "LAYERS", 52, 305, 28, MUTED, false);
    size_t start = (size_t)app->card_editor_offset;
    size_t end = start + KC_CARD_EDITOR_PAGE;
    if (end > app->cell_count)
      end = app->cell_count;
    int y = 335;
    for (size_t i = start; i < end; ++i, y += 112) {
      char id[64];
      snprintf(id, sizeof(id), "layout.layer.%u", (unsigned)i);
      char path[KC_LABEL_CAP * 2];
      layer_path(path, sizeof(path), app->cells[i].parent_label,
                 app->cells[i].label);
      selector(&c, frame, id, (KcRect){52, y, 910, 88}, path,
               KC_ACTION_TOGGLE_CELL_VISIBLE,
               (int64_t)i, app->cells[i].visible);
      snprintf(id, sizeof(id), "card-editor.edit.%u", (unsigned)i);
      icon_button(&c, frame, id, (KcRect){980, y, 232, 88}, ICON_EDIT,
                  KC_ACTION_EDIT_CELL, (int64_t)i, WARM, INK);
    }
    if (app->error[0])
      draw_text(&c, app->error, c.width / 2, 1395, 28, RED, true);
    if (start > 0)
      button(&c, frame, "layout.previous", (KcRect){52, 1480, 280, 82},
             "PREVIOUS", KC_ACTION_PAGE_CARD_EDITOR, -1, CARD);
    if (end < app->cell_count)
      button(&c, frame, "layout.next", (KcRect){932, 1480, 280, 82}, "NEXT",
             KC_ACTION_PAGE_CARD_EDITOR, 1, CARD);
  } else if (app->screen == KC_SCREEN_TEXT_READER) {
    const KcCellRow *cell = NULL;
    for (size_t i = 0; i < app->cell_count; ++i)
      if (app->cells[i].layer_id == app->text_reader_layer_id)
        cell = &app->cells[i];
    char reader_title[2 * KC_LABEL_CAP + 4];
    if (cell)
      layer_path(reader_title, sizeof(reader_title), cell->parent_label,
                 cell->label);
    else
      snprintf(reader_title, sizeof(reader_title), "TEXT");
    top(&c, frame, reader_title, true);
    if (cell && cell->has_text) {
      char lines[KC_READER_LINES][KC_WRAP_BYTES];
      int line_count = 0;
      size_t offset = 0;
      size_t next = 0;
      for (int page = 0; page <= app->text_reader_page; ++page) {
        next = reader_page(c.fonts, cell->text, offset, 40.0f, 1080, lines,
                           &line_count);
        if (page < app->text_reader_page)
          offset = next;
      }
      int first = 230 + (KC_READER_LINES - line_count) * 16;
      for (int i = 0; i < line_count; ++i)
        draw_text(&c, lines[i], c.width / 2, first + i * 62, 40, INK, true);
      char page_label[32];
      snprintf(page_label, sizeof(page_label), "PAGE %d",
               app->text_reader_page + 1);
      draw_text(&c, page_label, c.width / 2, 1435, 26, MUTED, true);
      if (app->text_reader_page > 0)
        button(&c, frame, "reader.previous", (KcRect){52, 1480, 360, 90},
               "PREVIOUS", KC_ACTION_PAGE_TEXT, -1, CARD);
      if (next < strlen(cell->text))
        button(&c, frame, "reader.next", (KcRect){852, 1480, 360, 90},
               "NEXT", KC_ACTION_PAGE_TEXT, 1, CARD);
    }
  } else if (app->screen == KC_SCREEN_NAME_ENTRY) {
    static const char *titles[] = {
        "NEW DECK", "NEW CARD", "NEW PATH", "RENAME DECK", "ADD LAYER",
        "ADD GROUP", "ADD SUBLAYER", "RENAME LAYER", "SEARCH CARDS"};
    static const char *labels[] = {
        "DECK NAME", "CARD NAME", "PATH NAME", "DECK NAME", "LAYER NAME",
        "GROUP NAME", "SUBLAYER NAME", "LAYER NAME", "ANY LAYER"};
    top(&c, frame, "", false);
    draw_text(&c, titles[app->name_task], c.width / 2, 82, 38, INK, true);
    button(&c, frame, "create.cancel", (KcRect){32, 26, 164, 78}, "CANCEL",
           KC_ACTION_BACK, 0, CARD);
    const char *name_action = app->name_task == KC_NAME_NEW_PROFILE
                                  ? "NEXT"
                              : app->name_task == KC_NAME_SEARCH
                                  ? "SEARCH"
                              : (app->name_task == KC_NAME_NEW_DECK ||
                                 app->name_task == KC_NAME_NEW_CONCEPT)
                                  ? "CREATE"
                                  : "SAVE";
    button(&c, frame, "create.next", (KcRect){1068, 26, 164, 78},
           name_action,
           KC_ACTION_SUBMIT_NAME, 0, PURPLE);
    draw_text(&c, labels[app->name_task], 52, 220, 28, MUTED, false);
    KcRect name_box = {52, 255, 1160, 190};
    round_rect(&c, name_box, 24, 3, CARD, INK);
    draw_wrapped_center(&c,
                        app->create_text[0] ? app->create_text : "ENTER A NAME",
                        (KcRect){82, 280, 1100, 140},
                        app->create_text[0] ? INK : MUTED);
    if (app->error[0])
      draw_text(&c, app->error, c.width / 2, 510, 30, RED, true);
    keyboard(&c, frame, app, 1090);
  } else if (app->screen == KC_SCREEN_PROFILE_BUILDER) {
    top(&c, frame, "BUILD PATH", true);
    draw_text(&c, "LAYER", 52, 185, 26, MUTED, false);
    draw_text(&c, "PROMPT", 760, 185, 26, MUTED, true);
    draw_text(&c, "ANSWER", 1060, 185, 26, MUTED, true);
    size_t start = (size_t)app->builder_offset;
    size_t end = start + 12U;
    if (end > app->builder_layer_count)
      end = app->builder_layer_count;
    int y = 215;
    for (size_t i = start; i < end; ++i, y += 92) {
      KcRect row = {36, y - 6, 1192, 82};
      round_rect(&c, row, 18, 0, i % 2 ? WARM : CARD,
                 i % 2 ? WARM : CARD);
      char path[KC_LABEL_CAP * 2];
      layer_path(path, sizeof(path), app->builder_layers[i].parent_label,
                 app->builder_layers[i].label);
      draw_text(&c, path, 58, y + 48, 30, INK, false);
      char id[64];
      snprintf(id, sizeof(id), "builder.input.%s",
               app->builder_layers[i].layer_key);
      selector(&c, frame, id, (KcRect){635, y, 250, 70}, "PROMPT",
               KC_ACTION_TOGGLE_PROFILE_INPUT, (int64_t)i,
               app->builder_inputs[i]);
      snprintf(id, sizeof(id), "builder.output.%s",
               app->builder_layers[i].layer_key);
      selector(&c, frame, id, (KcRect){915, y, 297, 70}, "ANSWER",
               KC_ACTION_TOGGLE_PROFILE_OUTPUT, (int64_t)i,
               app->builder_outputs[i]);
    }
    if (app->builder_offset > 0)
      button(&c, frame, "builder.previous", (KcRect){52, 1360, 280, 82},
             "PREVIOUS", KC_ACTION_PAGE_BUILDER, -1, CARD);
    if ((size_t)app->builder_offset + 12U < app->builder_layer_count)
      button(&c, frame, "builder.next", (KcRect){932, 1360, 280, 82}, "NEXT",
             KC_ACTION_PAGE_BUILDER, 1, CARD);
    if (app->error[0])
      draw_text(&c, app->error, c.width / 2, 1335, 28, RED, true);
    button(&c, frame, "builder.save", (KcRect){382, 1480, 500, 100},
           app->builder_editing ? "SAVE PATH" : "CREATE PATH",
           KC_ACTION_SAVE_PROFILE, 0, PURPLE);
  } else if (app->screen == KC_SCREEN_SESSION_SETUP) {
    top(&c, frame, "REVIEW SETUP", true);
    button_icon(&c, frame, "profile.edit", (KcRect){1000, 25, 242, 72},
                "EDIT PATH", KC_ACTION_EDIT_PROFILE, 0, WARM, ICON_EDIT);
    bool compact_route = app->input_count + app->output_count > 6U;
    size_t row_limit = compact_route ? 2U : 4U;
    size_t shown_inputs =
        app->input_count > row_limit ? row_limit : app->input_count;
    size_t shown_outputs =
        app->output_count > row_limit ? row_limit : app->output_count;
    int route_rows = (int)(shown_inputs + shown_outputs) +
                     (app->input_count > shown_inputs ? 1 : 0) +
                     (app->output_count > shown_outputs ? 1 : 0);
    int route_height = 240 + route_rows * 76;
    if (route_height < 390)
      route_height = 390;
    KcRect route_card = {36, 180, 1192, route_height};
    round_rect(&c, route_card, 28, 0, CARD, CARD);
    draw_text(&c, "PROMPT", 68, 240, 28, MUTED, false);
    int y = 260;
    for (size_t i = 0; i < shown_inputs; i++, y += 76) {
      char path[KC_LABEL_CAP * 2];
      layer_path(path, sizeof(path), app->inputs[i].parent_label,
                 app->inputs[i].label);
      draw_text(&c, path, 90, y + 42, 36, INK, false);
    }
    if (app->input_count > shown_inputs) {
      char more[48];
      snprintf(more, sizeof(more), "+ %u MORE",
               (unsigned)(app->input_count - shown_inputs));
      draw_text(&c, more, 90, y + 42, 30, MUTED, false);
      y += 76;
    }
    y += 34;
    draw_text(&c, "ANSWER", 68, y, 28, MUTED, false);
    y += 32;
    for (size_t i = 0; i < shown_outputs; i++, y += 76) {
      char path[KC_LABEL_CAP * 2];
      layer_path(path, sizeof(path), app->outputs[i].parent_label,
                 app->outputs[i].label);
      draw_text(&c, path, 90, y + 42, 36, INK, false);
    }
    if (app->output_count > shown_outputs) {
      char more[48];
      snprintf(more, sizeof(more), "+ %u MORE",
               (unsigned)(app->output_count - shown_outputs));
      draw_text(&c, more, 90, y + 42, 30, MUTED, false);
    }
    int mode_label_y = route_card.y + route_card.height + 52;
    int mode_y = mode_label_y + 28;
    int session_label_y = mode_y + 125;
    int session_y = session_label_y + 35;
    draw_text(&c, "MODE", 52, mode_label_y, 28, MUTED, false);
    choice(&c, frame, "session.mode.review", (KcRect){52, mode_y, 360, 72},
           "REVIEW", KC_ACTION_SET_SESSION_MODE, KC_SESSION_REVIEW,
           app->session_mode == KC_SESSION_REVIEW);
    choice(&c, frame, "session.mode.practice", (KcRect){452, mode_y, 360, 72},
           "PRACTICE", KC_ACTION_SET_SESSION_MODE, KC_SESSION_PRACTICE,
           app->session_mode == KC_SESSION_PRACTICE);
    choice(&c, frame, "session.mode.exam", (KcRect){852, mode_y, 360, 72},
           "TEST", KC_ACTION_SET_SESSION_MODE, KC_SESSION_EXAM,
           app->session_mode == KC_SESSION_EXAM);
    draw_text(&c, "SESSION", 52, session_label_y, 28, MUTED, false);
    selector(&c, frame, "session.less", (KcRect){52, session_y, 110, 72}, "−",
             KC_ACTION_CHANGE_SESSION_LIMIT, -5, false);
    char session_size[32];
    snprintf(session_size, sizeof(session_size), "%d CARDS", app->session_limit);
    round_rect(&c, (KcRect){174, session_y, 250, 72}, 16, 0, CARD, CARD);
    draw_text(&c, session_size, 299, session_y + 47, 27, INK, true);
    selector(&c, frame, "session.more", (KcRect){436, session_y, 110, 72}, "+",
             KC_ACTION_CHANGE_SESSION_LIMIT, 5, false);
    selector(&c, frame, "session.new", (KcRect){582, session_y, 300, 72},
             "INCLUDE NEW", KC_ACTION_TOGGLE_INCLUDE_NEW, 0, app->include_new);
    selector(&c, frame, "session.shuffle", (KcRect){894, session_y, 318, 72},
             "SHUFFLE", KC_ACTION_TOGGLE_SHUFFLE, 0, app->shuffle);
    const char *start_label = app->session_mode == KC_SESSION_REVIEW
                                  ? "START REVIEW"
                              : app->session_mode == KC_SESSION_PRACTICE
                                  ? "START PRACTICE"
                                  : "START TEST";
    button_icon(&c, frame, "session.start", (KcRect){90, 1450, 1084, 126},
                start_label, KC_ACTION_START_REVIEW, 0, INK, ICON_STUDY);
  } else if (app->screen == KC_SCREEN_REVIEW_QUESTION ||
             app->screen == KC_SCREEN_REVIEW_ANSWER) {
    bool has_previous = false;
    for (size_t i = 0; i < app->queue_index; ++i)
      has_previous = has_previous || app->completed_history[i];
    KcAction navigation = app->screen == KC_SCREEN_REVIEW_ANSWER
                              ? KC_ACTION_BACK
                          : has_previous ? KC_ACTION_PREVIOUS_CARD
                                         : KC_ACTION_NONE;
    top_action(&c, frame,
               app->screen == KC_SCREEN_REVIEW_QUESTION ? "ACTIVE RECALL"
                                                        : "CHECK",
               navigation, true);
    button(&c, frame, "review.exit", (KcRect){1052, 25, 190, 72},
           "EXIT", KC_ACTION_EXIT_SESSION, 0, WARM);
    char progress[48];
    snprintf(progress, sizeof(progress), "%u / %u", (unsigned)(app->queue_index + 1),
             (unsigned)app->queue_count);
    draw_text(&c, progress, 52, 176, 30, MUTED, false);
    const KcCellRow *prompt = cell_for(
        app, app->inputs[app->active_input].layer_id);
    if (app->screen == KC_SCREEN_REVIEW_ANSWER) {
      KcRect review_card = {52, 210, 1160, 1170};
      round_rect(&c, review_card, 28, 0, CARD, CARD);
      button_icon(&c, frame, "review.full-card", (KcRect){810, 230, 250, 72},
                  "FULL CARD", KC_ACTION_OPEN_FULL_CARD, 0, WARM,
                  ICON_EXPLORE);
      icon_button(&c, frame, "review.edit-card", (KcRect){1072, 230, 110, 72},
                  ICON_EDIT, KC_ACTION_OPEN_CARD_EDITOR, 0, WARM, INK);
      draw_text(&c, "PROMPT", 82, 345, 28, MUTED, false);
      layer_tabs(&c, frame, app->inputs, app->input_count, app->active_input,
                 365, KC_ACTION_SELECT_INPUT, "input");
      cell_box_height(&c, 455, 210, prompt,
                      ink_for(app, app->inputs[app->active_input].layer_id));
      draw_text(&c, "REVEALED ANSWER", 82, 720, 28, MUTED, false);
      layer_tabs(&c, frame, app->outputs, app->output_count, app->active_output,
                 740, KC_ACTION_SELECT_OUTPUT, "output");
      const KcCellRow *answer =
          cell_for(app, app->outputs[app->active_output].layer_id);
      cell_box_height(&c, 830, 245, answer,
                      ink_for(app, app->outputs[app->active_output].layer_id));
      if (answer && answer->has_text && strlen(answer->text) > 160U)
        button(&c, frame, "answer.read", (KcRect){990, 840, 176, 60},
               "READ", KC_ACTION_OPEN_TEXT_READER, answer->layer_id, WARM);
      draw_text(&c, "YOUR ATTEMPT", 82, 1130, 27, MUTED, false);
      KcRect attempt_preview = {250, 1100, 932, 160};
      round_rect(&c, attempt_preview, 22, 2, CARD, HAIRLINE);
      draw_ink_fitted(&c, &app->attempts[app->active_output], attempt_preview);
      if (app->attempt_text[app->active_output][0])
        draw_wrapped_center(&c, app->attempt_text[app->active_output],
                            (KcRect){attempt_preview.x + 24,
                                     attempt_preview.y + 24,
                                     attempt_preview.width - 48,
                                     attempt_preview.height - 48},
                            INK);
      if (!app->output_rated[app->active_output]) {
        button(&c, frame, "rate.forgot", (KcRect){52, 1450, 270, 122},
               "FORGOT", KC_ACTION_RATE_FORGOT, 0, RED);
        button(&c, frame, "rate.hard", (KcRect){342, 1450, 270, 122},
               "HARD", KC_ACTION_RATE_HARD, 0, AMBER);
        button(&c, frame, "rate.good", (KcRect){632, 1450, 270, 122},
               "GOOD", KC_ACTION_RATE_GOOD, 0, BLUE);
        button(&c, frame, "rate.easy", (KcRect){922, 1450, 270, 122},
               "EASY", KC_ACTION_RATE_EASY, 0, GREEN);
      } else {
        draw_text(&c, "RATED", 52, 1525, 30, MUTED, false);
        for (size_t i = 0; i < app->output_count; ++i)
          if (!app->output_rated[i]) {
            button(&c, frame, "rate.next-unrated",
                   (KcRect){700, 1450, 512, 122}, "NEXT UNRATED",
                   KC_ACTION_SELECT_OUTPUT, (int64_t)i, CARD);
            break;
          }
      }
    } else {
      bool attempt_complete[KC_APP_LAYERS] = {false};
      size_t answered_count = 0;
      for (size_t i = 0; i < app->output_count; ++i) {
        attempt_complete[i] = kc_ink_has_content(&app->attempts[i]) ||
                              app->attempt_text[i][0];
        answered_count += attempt_complete[i] ? 1U : 0U;
      }
      layer_tabs(&c, frame, app->inputs, app->input_count, app->active_input,
                 205, KC_ACTION_SELECT_INPUT, "input");
      cell_box_height(&c, 295, 260, prompt,
                      ink_for(app, app->inputs[app->active_input].layer_id));
      layer_tabs_status(&c, frame, app->outputs, app->output_count,
                        app->active_output, 585, KC_ACTION_SELECT_OUTPUT,
                        "attempt", attempt_complete);
      draw_text(&c, "YOUR ANSWER", c.width / 2, 695, 28, MUTED, true);
      KcRect attempt = {KC_ATTEMPT_X, KC_ATTEMPT_Y, KC_ATTEMPT_WIDTH,
                        KC_ATTEMPT_HEIGHT};
      KcRect attempt_panel = {KC_ATTEMPT_X, KC_ATTEMPT_Y, KC_ATTEMPT_WIDTH,
                              KC_ATTEMPT_HEIGHT + 120};
      round_rect(&c, attempt_panel, 22, 2, CARD, INK);
      draw_ink(&c, &app->attempts[app->active_output], attempt, attempt);
      if (app->attempt_text[app->active_output][0])
        draw_wrapped_center(&c, app->attempt_text[app->active_output],
                            (KcRect){attempt.x + 32, attempt.y + 32,
                                     attempt.width - 64, attempt.height - 64},
                            INK);
      fill(&c, (KcRect){52, 1100, 1160, 2}, HAIRLINE);
      button(&c, frame, "attempt.clear", (KcRect){68, 1118, 216, 78},
             "CLEAR", KC_ACTION_CLEAR_ATTEMPT, 0, WARM);
      choice(&c, frame, "attempt.pen", (KcRect){296, 1118, 430, 78},
             "PEN", KC_ACTION_USE_ATTEMPT_PEN, 0, true);
      button_icon(&c, frame, "attempt.keyboard",
                  (KcRect){738, 1118, 458, 78}, "KEYBOARD",
                  KC_ACTION_OPEN_ATTEMPT_KEYBOARD, 0, CARD, ICON_KEYBOARD);
      char answered[48];
      if (app->output_count > 1)
        snprintf(answered, sizeof(answered), "ANSWERED %u / %u",
                 (unsigned)answered_count, (unsigned)app->output_count);
      else
        snprintf(answered, sizeof(answered), "%s",
                 answered_count ? "ANSWERED" : "");
      if (answered[0])
        draw_text(&c, answered, c.width / 2, 1260, 25, INK, true);
      draw_text(&c, "CONFIDENCE BEFORE REVEAL", c.width / 2, 1305, 28,
                MUTED, true);
      static const char *confidence[] = {"NO IDEA", "UNSURE", "LIKELY",
                                         "CERTAIN"};
      for (int i = 0; i < 4; ++i) {
        char id[32];
        snprintf(id, sizeof(id), "confidence.%d", i);
        choice(&c, frame, id, (KcRect){52 + i * 290, 1330, 270, 78},
               confidence[i], KC_ACTION_SET_PRE_REVEAL_CONFIDENCE, i,
               app->pre_reveal_confidence == i);
      }
      button_icon(&c, frame, "review.reveal", (KcRect){382, 1450, 500, 122},
                  "REVEAL", KC_ACTION_REVEAL, 0, INK, ICON_CHECK);
    }
  } else if (app->screen == KC_SCREEN_ATTEMPT_KEYBOARD) {
    top(&c, frame, "TYPE ANSWER", true);
    const char *label = app->active_output < app->output_count
                            ? app->outputs[app->active_output].label
                            : "ANSWER";
    draw_text(&c, label, 52, 195, 28, MUTED, false);
    KcRect text_box = {52, 220, 1160, 260};
    round_rect(&c, text_box, 24, 2, CARD, HAIRLINE);
    draw_wrapped_center(&c,
                        app->attempt_text[app->active_output][0]
                            ? app->attempt_text[app->active_output]
                            : "TYPE YOUR ANSWER",
                        (KcRect){82, 250, 1100, 200},
                        app->attempt_text[app->active_output][0] ? INK : MUTED);
    keyboard(&c, frame, app, 560);
    button_icon(&c, frame, "attempt.use", (KcRect){90, 1060, 1084, 126},
                "USE ANSWER", KC_ACTION_USE_ATTEMPT_TEXT, 0, INK,
                ICON_CHECK);
  } else if (app->screen == KC_SCREEN_EDITOR) {
    char path[2 * KC_LABEL_CAP + 4];
    char editor_title[2 * KC_LABEL_CAP + 16];
    layer_path_for(app, app->editor_layer_id, path, sizeof(path));
    snprintf(editor_title, sizeof(editor_title), "EDIT · %s", path);
    top(&c, frame, "", false);
    draw_text(&c, editor_title, c.width / 2, 82, 36, INK, true);
    button(&c, frame, "editor.cancel", (KcRect){32, 26, 164, 78}, "CANCEL",
           KC_ACTION_CANCEL_EDITOR, 0, CARD);
    button_icon(&c, frame, "editor.save", (KcRect){1068, 26, 164, 78},
                "SAVE", KC_ACTION_SAVE_EDITOR, 0, INK, ICON_CHECK);
    static const char *editor_modes[] = {"TEXT", "STYLUS", "MIXED"};
    char mode_label[48];
    snprintf(mode_label, sizeof(mode_label), "%s  ›",
             editor_modes[app->editor_mode]);
    button(&c, frame, "editor.mode", (KcRect){52, 150, 300, 60}, mode_label,
           KC_ACTION_CYCLE_EDITOR_MODE, 0, CARD);
    if (app->editor_mode != KC_EDITOR_INK) {
      if (app->editor_mode == KC_EDITOR_MIXED) {
        selector(&c, frame, "editor.place-text", (KcRect){364, 150, 220, 60},
                 "PLACE TEXT", KC_ACTION_PLACE_TEXT, 0,
                 app->editor_positioning_text);
        selector(&c, frame, "editor.text-align",
                 (KcRect){596, 150, 280, 60},
                 app->editor_text_centered ? "CENTERED" : "LEFT ALIGNED",
                 KC_ACTION_TOGGLE_TEXT_ALIGNMENT, 0,
                 app->editor_text_centered);
      }
      button_icon(&c, frame, "editor.keyboard",
                  (KcRect){app->editor_mode == KC_EDITOR_MIXED ? 888 : 364,
                           150, 230, 60},
                  "KEYBOARD", KC_ACTION_TOGGLE_KEYBOARD, 0, CARD,
                  ICON_KEYBOARD);
      KcRect text_box = {52, 215, 1160,
                         app->editor_mode == KC_EDITOR_MIXED ? 100 : 180};
      round_rect(&c, text_box, 22, 2, CARD, HAIRLINE);
      draw_wrapped_center(
          &c, app->editor_text[0]
                  ? app->editor_text
                  : (app->editor_mode == KC_EDITOR_TEXT
                         ? "TYPE HERE"
                         : "TYPE OR DRAW BELOW"),
          (KcRect){80, 225, 1104,
                   app->editor_mode == KC_EDITOR_MIXED ? 80 : 145},
          app->editor_text[0] ? INK : MUTED);
    }
    if (app->editor_mode != KC_EDITOR_TEXT) {
      button(&c, frame, "editor.undo", (KcRect){1032, 370, 180, 70}, "UNDO",
             KC_ACTION_UNDO_INK, 0, WARM);
      KcRect editor_canvas = {KC_EDITOR_X, KC_EDITOR_Y, KC_EDITOR_WIDTH,
                              app->keyboard_visible ? 400 : KC_EDITOR_HEIGHT};
      round_rect(&c, editor_canvas, 22, 2, CARD, HAIRLINE);
      draw_ink(&c, &app->editor_ink, editor_canvas, editor_canvas);
      if (app->editor_mode == KC_EDITOR_MIXED)
        draw_positioned_text(&c, app->editor_text, editor_canvas,
                             app->editor_text_x, app->editor_text_y,
                             app->editor_text_centered);
      if (app->editor_positioning_text)
        draw_text(&c, "TAP OR DRAG TO PLACE TEXT", c.width / 2,
                  editor_canvas.y + editor_canvas.height - 34, 26, MUTED,
                  true);
    }
    if (app->keyboard_visible && app->editor_mode != KC_EDITOR_INK)
      keyboard(&c, frame, app, 1090);
  } else if (app->screen == KC_SCREEN_LAYER_PICKER) {
    top(&c, frame, "CHOOSE LAYER", true);
    const KcLayerRow *layers = app->layer_picker_target == KC_LAYER_TARGET_INPUT
                                   ? app->inputs
                                   : app->outputs;
    size_t count = app->layer_picker_target == KC_LAYER_TARGET_INPUT
                       ? app->input_count
                       : app->output_count;
    size_t active = app->layer_picker_target == KC_LAYER_TARGET_INPUT
                        ? app->active_input
                        : app->active_output;
    KcAction choose = app->layer_picker_target == KC_LAYER_TARGET_INPUT
                          ? KC_ACTION_SELECT_INPUT
                          : KC_ACTION_SELECT_OUTPUT;
    if (app->layer_picker_target == KC_LAYER_TARGET_CELL) {
      count = app->cell_count;
      active = app->active_cell;
      choose = KC_ACTION_SELECT_CELL;
    }
    size_t start = (size_t)app->layer_picker_offset;
    size_t end = start + 10U;
    if (end > count)
      end = count;
    int y = 190;
    for (size_t i = start; i < end; ++i, y += 116) {
      char path[KC_LABEL_CAP * 2];
      if (app->layer_picker_target == KC_LAYER_TARGET_CELL)
        layer_path(path, sizeof(path), app->cells[i].parent_label,
                   app->cells[i].label);
      else
        layer_path(path, sizeof(path), layers[i].parent_label,
                   layers[i].label);
      char id[64];
      snprintf(id, sizeof(id), "picker.layer.%u", (unsigned)i);
      choice(&c, frame, id, (KcRect){52, y, 1160, 88}, path, choose,
             (int64_t)i, i == active);
    }
    if (start > 0)
      button(&c, frame, "picker.previous", (KcRect){52, 1480, 300, 90},
             "PREVIOUS", KC_ACTION_PAGE_LAYER_PICKER, -1, CARD);
    if (end < count)
      button(&c, frame, "picker.next", (KcRect){912, 1480, 300, 90}, "NEXT",
             KC_ACTION_PAGE_LAYER_PICKER, 1, CARD);
  } else if (app->screen == KC_SCREEN_SESSION_DONE) {
    top(&c, frame,
        app->session_mode == KC_SESSION_EXAM
            ? "TEST COMPLETE"
            : (app->session_mode == KC_SESSION_PRACTICE
                   ? "PRACTICE COMPLETE"
                   : "SESSION COMPLETE"),
        true);
    char summary[128];
    snprintf(summary, sizeof(summary), "%d of %d recalled", app->remembered,
             app->answered);
    draw_text(&c, summary, c.width / 2, 660, 52, INK, true);
    if (app->session_mode == KC_SESSION_REVIEW && app->last_operation_id)
      button(&c, frame, "review.undo", (KcRect){382, 820, 500, 110}, "UNDO",
             KC_ACTION_UNDO, 0, CARD);
  } else if (app->screen == KC_SCREEN_CONFIRM) {
    fill(&c, (KcRect){0, 0, c.width, c.height}, WARM);
    const bool session = app->confirmation == KC_CONFIRM_EXIT_SESSION;
    if (session) {
      KcRect dialog = {132, 320, 1000, 1040};
      round_rect(&c, dialog, 32, 3, CARD, INK);
      draw_text(&c, "LEAVE THIS SESSION", c.width / 2, 455, 44, INK, true);
      button(&c, frame, "confirm.cancel", (KcRect){252, 570, 760, 110},
             "CONTINUE STUDYING", KC_ACTION_CANCEL_CONFIRMATION, 0, CARD);
      button(&c, frame, "confirm.session.setup", (KcRect){252, 720, 760, 110},
             "REVIEW SETUP", KC_ACTION_EXIT_SESSION_TO_SETUP, 0, WARM);
      button(&c, frame, "confirm.session.home", (KcRect){252, 870, 760, 110},
             "MAIN MENU", KC_ACTION_EXIT_SESSION_TO_HOME, 0, WARM);
      button(&c, frame, "confirm.session.app", (KcRect){252, 1020, 760, 110},
             "EXIT APP", KC_ACTION_EXIT_SESSION_TO_APP, 0, RED);
    } else {
      KcRect dialog = {132, 470, 1000, 650};
      round_rect(&c, dialog, 32, 3, CARD, INK);
      draw_text(&c, "EXIT KOBICARDS?", c.width / 2, 620, 44, INK, true);
      draw_wrapped_center(&c, "YOU WILL RETURN TO THE KOBO HOME SCREEN.",
                          (KcRect){210, 690, 844, 170}, MUTED);
      button(&c, frame, "confirm.cancel", (KcRect){210, 920, 370, 110},
             "CANCEL", KC_ACTION_CANCEL_CONFIRMATION, 0, CARD);
      button(&c, frame, "confirm.accept", (KcRect){684, 920, 370, 110},
             "EXIT APP", KC_ACTION_CONFIRM, 0, RED);
    }
  } else {
    top(&c, frame, "UNABLE TO OPEN", false);
    button(&c, frame, "error.exit", (KcRect){1068, 26, 164, 78}, "EXIT",
           KC_ACTION_EXIT, 0, CARD);
    draw_text(&c, app->error, c.width / 2, 600, 34, RED, true);
  }
  if (app->keyboard_layout_open)
    keyboard_layout_modal(&c, frame, app);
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

bool kc_ui_render_ink_canvas(const KcApp *app, uint32_t *pixels, int stride,
                             KcRect *dirty) {
  if (!app || !pixels || stride < KC_SCREEN_WIDTH || !dirty)
    return false;
  const KcInkDocument *document = NULL;
  KcRect bounds = {0};
  if (app->screen == KC_SCREEN_REVIEW_QUESTION &&
      app->active_output < app->output_count) {
    document = &app->attempts[app->active_output];
    bounds = (KcRect){KC_ATTEMPT_X, KC_ATTEMPT_Y, KC_ATTEMPT_WIDTH,
                      KC_ATTEMPT_HEIGHT};
  } else if (app->screen == KC_SCREEN_EDITOR) {
    document = &app->editor_ink;
    bounds = (KcRect){KC_EDITOR_X, KC_EDITOR_Y, KC_EDITOR_WIDTH,
                      app->keyboard_visible ? 400 : KC_EDITOR_HEIGHT};
  }
  if (!document || bounds.width < 1 || bounds.height < 1)
    return false;
  Canvas target = {pixels, stride, KC_SCREEN_WIDTH, KC_SCREEN_HEIGHT, NULL};
  round_rect(&target, bounds, 22, 2, CARD, INK);
  draw_ink(&target, document, bounds, bounds);
  if (app->screen == KC_SCREEN_EDITOR &&
      app->editor_mode == KC_EDITOR_MIXED)
    draw_positioned_text(&target, app->editor_text, bounds,
                         app->editor_text_x, app->editor_text_y,
                         app->editor_text_centered);
  *dirty = bounds;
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

void kc_ui_press_begin(const KcUiFrame *frame, int x, int y,
                       KcPressTracker *tracker) {
  if (!tracker)
    return;
  memset(tracker, 0, sizeof(*tracker));
  const KcControl *control = kc_ui_hit_test(frame, x, y);
  if (!control)
    return;
  tracker->control = *control;
  tracker->down_x = x;
  tracker->down_y = y;
  tracker->active = true;
}

const KcControl *kc_ui_press_end(const KcUiFrame *frame, int x, int y,
                                KcPressTracker *tracker) {
  if (!tracker || !tracker->active)
    return NULL;
  tracker->active = false;
  int dx = x - tracker->down_x;
  int dy = y - tracker->down_y;
  if (dx * dx + dy * dy > 24 * 24)
    return NULL;
  const KcControl *released = kc_ui_hit_test(frame, x, y);
  if (!released || strcmp(released->id, tracker->control.id) != 0)
    return NULL;
  return &tracker->control;
}

void kc_ui_press_cancel(KcPressTracker *tracker) {
  if (tracker)
    tracker->active = false;
}

KcRefreshRequest kc_ui_refresh_after(const KcApp *app, KcScreen previous,
                                     KcAction action) {
  KcRefreshRequest request = {{0, 0, KC_SCREEN_WIDTH, KC_SCREEN_HEIGHT},
                              KC_REFRESH_PARTIAL, false, false};
  if (!app || app->screen != previous) {
    /* Clean a replaced screen with monochrome GC16. GLRC16 visibly cycles
       Kaleido's colour planes and is reserved for actual colour commits. */
    request.mode = KC_REFRESH_PARTIAL;
    request.flash = true;
    request.wait = true;
    return request;
  }
  switch (action) {
  case KC_ACTION_CHANGE_SESSION_LIMIT:
  case KC_ACTION_SET_SESSION_MODE:
  case KC_ACTION_TOGGLE_INCLUDE_NEW:
  case KC_ACTION_TOGGLE_SHUFFLE:
    request.region = (KcRect){0, 132, KC_SCREEN_WIDTH,
                              KC_SCREEN_HEIGHT - 132};
    break;
  case KC_ACTION_INSERT_CODEPOINT:
  case KC_ACTION_BACKSPACE:
    request.region = app->screen == KC_SCREEN_ATTEMPT_KEYBOARD
                         ? (KcRect){36, 180, 1192, 320}
                     : app->screen == KC_SCREEN_EDITOR
                         ? (KcRect){36, 140, 1192, 1320}
                         : (KcRect){36, 140, 1192, 280};
    break;
  case KC_ACTION_TOGGLE_KEYBOARD_SHIFT:
  case KC_ACTION_CYCLE_KEYBOARD_PAGE:
    request.region = app->screen == KC_SCREEN_ATTEMPT_KEYBOARD
                         ? (KcRect){36, 520, 1192, 440}
                         : (KcRect){36, 1050, 1192, 450};
    break;
  case KC_ACTION_OPEN_KEYBOARD_LAYOUT:
  case KC_ACTION_CLOSE_KEYBOARD_LAYOUT:
  case KC_ACTION_SET_KEYBOARD_LAYOUT:
    request.region = (KcRect){0, 0, KC_SCREEN_WIDTH, KC_SCREEN_HEIGHT};
    request.flash = true;
    request.wait = true;
    break;
  default:
    request.region = (KcRect){0, 132, KC_SCREEN_WIDTH,
                              KC_SCREEN_HEIGHT - 132};
    break;
  }
  return request;
}

KcResult kc_ui_activate(KcApp *app, const KcControl *c, int64_t now, int day) {
  if (!app || !c)
    return KC_ERR_ARGUMENT;
  switch (c->action) {
  case KC_ACTION_SELECT_DECK:
    return kc_app_select_deck(app, c->value);
  case KC_ACTION_PAGE_DECKS:
    return kc_app_page_decks(app, (int)c->value);
  case KC_ACTION_PAGE_PROFILES:
    return kc_app_page_profiles(app, (int)c->value);
  case KC_ACTION_NEW_DECK:
    return kc_app_begin_name_task(app, KC_NAME_NEW_DECK, 0);
  case KC_ACTION_NEW_CONCEPT:
    return kc_app_begin_name_task(app, KC_NAME_NEW_CONCEPT, 0);
  case KC_ACTION_NEW_PROFILE:
    return kc_app_begin_name_task(app, KC_NAME_NEW_PROFILE, 0);
  case KC_ACTION_SUBMIT_NAME:
    return kc_app_submit_name(app, now);
  case KC_ACTION_TOGGLE_PROFILE_INPUT:
    kc_app_toggle_builder_layer(app, (size_t)c->value, false);
    return KC_OK;
  case KC_ACTION_TOGGLE_PROFILE_OUTPUT:
    kc_app_toggle_builder_layer(app, (size_t)c->value, true);
    return KC_OK;
  case KC_ACTION_PAGE_BUILDER: {
    int next = app->builder_offset + (int)c->value * 12;
    if (next < 0)
      next = 0;
    if ((size_t)next < app->builder_layer_count)
      app->builder_offset = next;
    return KC_OK;
  }
  case KC_ACTION_SAVE_PROFILE:
    return kc_app_save_profile(app, now);
  case KC_ACTION_EDIT_PROFILE:
    return kc_app_edit_profile(app);
  case KC_ACTION_TOGGLE_CARD_LAYOUT:
    if ((c->value == 0 && app->explore_stacked) ||
        (c->value == 1 && !app->explore_stacked))
      return kc_app_toggle_explore_layout(app);
    return KC_OK;
  case KC_ACTION_OPEN_FULL_CARD:
    return kc_app_open_full_card(app);
  case KC_ACTION_OPEN_CARD_EDITOR:
    return kc_app_open_card_editor(app);
  case KC_ACTION_SAVE_CARD_EDITOR:
    return kc_app_save_card_editor(app);
  case KC_ACTION_TOGGLE_CELL_VISIBLE:
    return kc_app_toggle_cell_visible(app, (size_t)c->value);
  case KC_ACTION_PAGE_STACK:
    kc_app_page_stack(app, (int)c->value);
    return KC_OK;
  case KC_ACTION_PAGE_CARD_EDITOR:
    app->card_editor_offset += (int)c->value * KC_CARD_EDITOR_PAGE;
    if (app->card_editor_offset < 0)
      app->card_editor_offset = 0;
    return KC_OK;
  case KC_ACTION_OPEN_TEXT_READER:
    return kc_app_open_text_reader(app, c->value);
  case KC_ACTION_PAGE_TEXT:
    kc_app_page_text(app, (int)c->value);
    return KC_OK;
  case KC_ACTION_OPEN_ATTEMPT_KEYBOARD:
    kc_app_open_attempt_keyboard(app);
    return KC_OK;
  case KC_ACTION_USE_ATTEMPT_PEN:
    return KC_OK;
  case KC_ACTION_CLEAR_ATTEMPT:
    kc_app_clear_attempt(app);
    return KC_OK;
  case KC_ACTION_UNDO_INK:
    (void)kc_app_undo_ink(app);
    return KC_OK;
  case KC_ACTION_USE_ATTEMPT_TEXT:
    kc_app_close_attempt_keyboard(app);
    return KC_OK;
  case KC_ACTION_OPEN_STUDY:
    return kc_app_open_study(app);
  case KC_ACTION_OPEN_DECK_SETTINGS:
    return kc_app_open_deck_settings(app);
  case KC_ACTION_RENAME_DECK:
    return kc_app_begin_name_task(app, KC_NAME_RENAME_DECK, 0);
  case KC_ACTION_ADD_LAYER:
    return kc_app_begin_name_task(app, KC_NAME_ADD_LAYER, 0);
  case KC_ACTION_ADD_GROUP:
    return kc_app_begin_name_task(app, KC_NAME_ADD_GROUP, 0);
  case KC_ACTION_ADD_SUBLAYER:
    return kc_app_begin_name_task(app, KC_NAME_ADD_SUBLAYER, c->value);
  case KC_ACTION_RENAME_LAYER:
    return kc_app_begin_name_task(app, KC_NAME_RENAME_LAYER, c->value);
  case KC_ACTION_CYCLE_LAYER_DEFAULT_MODE:
    return kc_app_cycle_layer_default_mode(app, (size_t)c->value);
  case KC_ACTION_PAGE_DECK_LAYERS:
    app->deck_layer_offset += (int)c->value * KC_DECK_LAYER_PAGE;
    if (app->deck_layer_offset < 0)
      app->deck_layer_offset = 0;
    return KC_OK;
  case KC_ACTION_OPEN_EXPLORE:
    return kc_app_open_explore(app);
  case KC_ACTION_SEARCH:
    return kc_app_begin_name_task(app, KC_NAME_SEARCH, 0);
  case KC_ACTION_CLEAR_SEARCH:
    return kc_app_clear_search(app);
  case KC_ACTION_PAGE_EXPLORE:
    return kc_app_page_explore(app, (int)c->value);
  case KC_ACTION_SELECT_CONCEPT:
    return kc_app_select_explore_concept(app, c->value);
  case KC_ACTION_SELECT_CELL:
    {
    bool picker = app->screen == KC_SCREEN_LAYER_PICKER;
    kc_app_select_cell(app, (size_t)c->value);
    if (picker)
      kc_app_close_layer_picker(app);
    return KC_OK;
    }
  case KC_ACTION_EDIT_CELL:
    if (app->screen == KC_SCREEN_CARD_EDITOR)
      app->active_cell = (size_t)c->value;
    if (app->active_cell >= app->cell_count)
      return KC_ERR_INVARIANT;
    return kc_app_open_editor(app, app->cells[app->active_cell].layer_id);
  case KC_ACTION_SELECT_PROFILE:
    return kc_app_select_profile(app, c->value);
  case KC_ACTION_START_REVIEW:
    return kc_app_start_review(app, now, app->session_limit, app->include_new);
  case KC_ACTION_REVEAL:
    kc_app_reveal(app);
    return KC_OK;
  case KC_ACTION_RATE_FORGOT:
    return kc_app_rate(app, KC_RATING_FORGOT, now, day);
  case KC_ACTION_RATE_HARD:
    return kc_app_rate(app, KC_RATING_HARD, now, day);
  case KC_ACTION_RATE_GOOD:
    return kc_app_rate(app, KC_RATING_GOOD, now, day);
  case KC_ACTION_RATE_EASY:
    return kc_app_rate(app, KC_RATING_EASY, now, day);
  case KC_ACTION_SET_PRE_REVEAL_CONFIDENCE:
    kc_app_set_pre_reveal_confidence(app, (int)c->value);
    return KC_OK;
  case KC_ACTION_PREVIOUS_CARD:
    return kc_app_previous_card(app, now);
  case KC_ACTION_BACK:
    kc_app_back(app);
    return KC_OK;
  case KC_ACTION_UNDO:
    return kc_app_undo(app, now);
  case KC_ACTION_SELECT_INPUT:
    {
    bool picker = app->screen == KC_SCREEN_LAYER_PICKER;
    kc_app_select_input(app, (size_t)c->value);
    if (picker)
      kc_app_close_layer_picker(app);
    return KC_OK;
    }
  case KC_ACTION_SELECT_OUTPUT:
    {
    bool picker = app->screen == KC_SCREEN_LAYER_PICKER;
    kc_app_select_output(app, (size_t)c->value);
    if (picker)
      kc_app_close_layer_picker(app);
    return KC_OK;
    }
  case KC_ACTION_OPEN_LAYER_PICKER:
    kc_app_open_layer_picker(app, (KcLayerTarget)c->value);
    return KC_OK;
  case KC_ACTION_PAGE_LAYER_PICKER:
    app->layer_picker_offset += (int)c->value * 10;
    if (app->layer_picker_offset < 0)
      app->layer_picker_offset = 0;
    return KC_OK;
  case KC_ACTION_PLACE_TEXT:
    kc_app_place_editor_text(app);
    return KC_OK;
  case KC_ACTION_TOGGLE_TEXT_ALIGNMENT:
    kc_app_toggle_editor_text_alignment(app);
    return KC_OK;
  case KC_ACTION_CYCLE_EDITOR_MODE:
    kc_app_cycle_editor_mode(app);
    return KC_OK;
  case KC_ACTION_SAVE_EDITOR:
    return kc_app_save_editor(app);
  case KC_ACTION_CANCEL_EDITOR:
    kc_app_cancel_editor(app);
    return KC_OK;
  case KC_ACTION_CHANGE_SESSION_LIMIT:
    kc_app_change_session_limit(app, (int)c->value);
    return KC_OK;
  case KC_ACTION_SET_SESSION_MODE:
    kc_app_set_session_mode(app, (KcSessionMode)c->value);
    return KC_OK;
  case KC_ACTION_TOGGLE_INCLUDE_NEW:
    kc_app_toggle_include_new(app);
    return KC_OK;
  case KC_ACTION_TOGGLE_SHUFFLE:
    kc_app_toggle_shuffle(app);
    return KC_OK;
  case KC_ACTION_EXIT:
    kc_app_request_confirmation(app, KC_CONFIRM_EXIT_APP);
    return KC_OK;
  case KC_ACTION_EXIT_SESSION:
    kc_app_request_confirmation(app, KC_CONFIRM_EXIT_SESSION);
    return KC_OK;
  case KC_ACTION_CONFIRM:
    kc_app_confirm(app);
    return KC_OK;
  case KC_ACTION_CANCEL_CONFIRMATION:
    kc_app_cancel_confirmation(app);
    return KC_OK;
  case KC_ACTION_EXIT_SESSION_TO_SETUP:
    kc_app_confirm_session_exit(app, KC_SESSION_EXIT_SETUP);
    return KC_OK;
  case KC_ACTION_EXIT_SESSION_TO_HOME:
    kc_app_confirm_session_exit(app, KC_SESSION_EXIT_HOME);
    return KC_OK;
  case KC_ACTION_EXIT_SESSION_TO_APP:
    kc_app_confirm_session_exit(app, KC_SESSION_EXIT_APP);
    return KC_OK;
  case KC_ACTION_TOGGLE_KEYBOARD:
    if (app->screen == KC_SCREEN_ATTEMPT_KEYBOARD)
      kc_app_close_attempt_keyboard(app);
    else
      kc_app_toggle_keyboard(app);
    return KC_OK;
  case KC_ACTION_OPEN_KEYBOARD_LAYOUT:
    kc_app_open_keyboard_layout(app);
    return KC_OK;
  case KC_ACTION_CLOSE_KEYBOARD_LAYOUT:
    kc_app_close_keyboard_layout(app);
    return KC_OK;
  case KC_ACTION_SET_KEYBOARD_LAYOUT:
    kc_app_set_keyboard_layout(app, (int)c->value);
    return KC_OK;
  case KC_ACTION_CYCLE_KEYBOARD_PAGE:
    kc_app_cycle_keyboard_page(app);
    return KC_OK;
  case KC_ACTION_TOGGLE_KEYBOARD_SHIFT:
    kc_app_toggle_keyboard_shift(app);
    return KC_OK;
  case KC_ACTION_INSERT_CODEPOINT: {
    char utf8[5];
    encode_codepoint((int)c->value, utf8);
    bool inserted = kc_app_editor_insert_text(app, utf8);
    if (inserted && app->keyboard_shift)
      kc_app_toggle_keyboard_shift(app);
    return inserted ? KC_OK : KC_ERR_CONFLICT;
  }
  case KC_ACTION_BACKSPACE:
    (void)kc_app_editor_backspace(app);
    return KC_OK;
  default:
    return KC_ERR_ARGUMENT;
  }
}
