#include "kc_ink.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

static int16_t coordinate(int value) {
  if (value < INT16_MIN)
    return INT16_MIN;
  if (value > INT16_MAX)
    return INT16_MAX;
  return (int16_t)value;
}

static bool reserve_points(KcInkDocument *document, size_t needed) {
  if (needed > KC_INK_MAX_POINTS)
    return false;
  if (needed <= document->point_capacity)
    return true;
  size_t capacity =
      document->point_capacity ? document->point_capacity * 2 : 256;
  while (capacity < needed && capacity < KC_INK_MAX_POINTS)
    capacity *= 2;
  if (capacity > KC_INK_MAX_POINTS)
    capacity = KC_INK_MAX_POINTS;
  KcInkPoint *points = realloc(document->points, capacity * sizeof(*points));
  if (!points)
    return false;
  document->points = points;
  document->point_capacity = capacity;
  return true;
}

static bool reserve_strokes(KcInkDocument *document, size_t needed) {
  if (needed > KC_INK_MAX_STROKES)
    return false;
  if (needed <= document->stroke_capacity)
    return true;
  size_t capacity =
      document->stroke_capacity ? document->stroke_capacity * 2 : 32;
  while (capacity < needed && capacity < KC_INK_MAX_STROKES)
    capacity *= 2;
  if (capacity > KC_INK_MAX_STROKES)
    capacity = KC_INK_MAX_STROKES;
  KcInkStroke *strokes =
      realloc(document->strokes, capacity * sizeof(*strokes));
  if (!strokes)
    return false;
  document->strokes = strokes;
  document->stroke_capacity = capacity;
  return true;
}

void kc_ink_init(KcInkDocument *document) {
  if (!document)
    return;
  memset(document, 0, sizeof(*document));
  document->active_stroke = -1;
  document->next_id = 1;
}

void kc_ink_destroy(KcInkDocument *document) {
  if (!document)
    return;
  free(document->points);
  free(document->strokes);
  kc_ink_init(document);
}

void kc_ink_clear(KcInkDocument *document) {
  if (!document)
    return;
  document->point_count = 0;
  document->stroke_count = 0;
  document->active_stroke = -1;
  document->next_id = 1;
}

bool kc_ink_begin_stroke(KcInkDocument *document, int x, int y,
                         uint16_t pressure, uint32_t color,
                         uint16_t base_size, uint8_t style,
                         uint8_t pressure_mode) {
  if (!document || document->active_stroke >= 0 || base_size == 0 ||
      style > 4 || pressure_mode > 2 ||
      !reserve_strokes(document, document->stroke_count + 1) ||
      !reserve_points(document, document->point_count + 1))
    return false;
  KcInkStroke *stroke = &document->strokes[document->stroke_count];
  memset(stroke, 0, sizeof(*stroke));
  stroke->id = document->next_id++;
  stroke->first_point = (uint32_t)document->point_count;
  stroke->color = color;
  stroke->base_size = base_size;
  stroke->style = style;
  stroke->pressure_mode = pressure_mode;
  stroke->left = stroke->right = coordinate(x);
  stroke->top = stroke->bottom = coordinate(y);
  document->active_stroke = (int)document->stroke_count;
  document->stroke_count++;
  return kc_ink_add_point(document, x, y, pressure, 0);
}

bool kc_ink_add_point(KcInkDocument *document, int x, int y, uint16_t pressure,
                      uint16_t elapsed_ms) {
  if (!document || document->active_stroke < 0 ||
      !reserve_points(document, document->point_count + 1))
    return false;
  KcInkStroke *stroke = &document->strokes[document->active_stroke];
  KcInkPoint point = {coordinate(x), coordinate(y), pressure, elapsed_ms};
  document->points[document->point_count++] = point;
  stroke->point_count++;
  if (point.x < stroke->left)
    stroke->left = point.x;
  if (point.x > stroke->right)
    stroke->right = point.x;
  if (point.y < stroke->top)
    stroke->top = point.y;
  if (point.y > stroke->bottom)
    stroke->bottom = point.y;
  return true;
}

void kc_ink_end_stroke(KcInkDocument *document) {
  if (document)
    document->active_stroke = -1;
}

static int64_t square(int value) { return (int64_t)value * value; }

size_t kc_ink_erase_strokes(KcInkDocument *document, int x, int y, int radius) {
  if (!document || radius < 1)
    return 0;
  size_t erased = 0;
  int64_t radius_squared = square(radius);
  for (size_t i = 0; i < document->stroke_count; ++i) {
    KcInkStroke *stroke = &document->strokes[i];
    if (stroke->deleted || x + radius < stroke->left ||
        x - radius > stroke->right || y + radius < stroke->top ||
        y - radius > stroke->bottom)
      continue;
    for (uint32_t point_index = 0; point_index < stroke->point_count;
         ++point_index) {
      KcInkPoint point = document->points[stroke->first_point + point_index];
      if (square(x - point.x) + square(y - point.y) <= radius_squared) {
        stroke->deleted = true;
        erased++;
        break;
      }
    }
  }
  return erased;
}

static void bounds_for_run(KcInkDocument *document, KcInkStroke *stroke) {
  KcInkPoint first = document->points[stroke->first_point];
  stroke->left = stroke->right = first.x;
  stroke->top = stroke->bottom = first.y;
  for (uint32_t i = 1; i < stroke->point_count; ++i) {
    KcInkPoint point = document->points[stroke->first_point + i];
    if (point.x < stroke->left)
      stroke->left = point.x;
    if (point.x > stroke->right)
      stroke->right = point.x;
    if (point.y < stroke->top)
      stroke->top = point.y;
    if (point.y > stroke->bottom)
      stroke->bottom = point.y;
  }
}

size_t kc_ink_erase_pixels(KcInkDocument *document, int x, int y, int radius) {
  if (!document || document->active_stroke >= 0 || radius < 1)
    return 0;
  size_t original_count = document->stroke_count;
  int64_t radius_squared = square(radius);
  size_t changed = 0;
  for (size_t i = 0; i < original_count; ++i) {
    KcInkStroke *source = &document->strokes[i];
    if (source->deleted || !source->point_count ||
        x + radius < source->left || x - radius > source->right ||
        y + radius < source->top || y - radius > source->bottom)
      continue;
    bool touched = false;
    for (uint32_t point_index = 0; point_index < source->point_count;
         ++point_index) {
      KcInkPoint point = document->points[source->first_point + point_index];
      if (square(x - point.x) + square(y - point.y) <= radius_squared) {
        touched = true;
        break;
      }
    }
    if (!touched)
      continue;
    uint32_t point_index = 0;
    while (point_index < source->point_count) {
      while (point_index < source->point_count) {
        KcInkPoint point = document->points[source->first_point + point_index];
        if (square(x - point.x) + square(y - point.y) > radius_squared)
          break;
        point_index++;
      }
      uint32_t run_start = point_index;
      while (point_index < source->point_count) {
        KcInkPoint point = document->points[source->first_point + point_index];
        if (square(x - point.x) + square(y - point.y) <= radius_squared)
          break;
        point_index++;
      }
      if (point_index == run_start)
        continue;
      if (!reserve_strokes(document, document->stroke_count + 1))
        return changed;
      source = &document->strokes[i];
      KcInkStroke *part = &document->strokes[document->stroke_count++];
      *part = *source;
      part->id = document->next_id++;
      part->first_point = source->first_point + run_start;
      part->point_count = point_index - run_start;
      part->deleted = false;
      bounds_for_run(document, part);
    }
    document->strokes[i].deleted = true;
    changed++;
  }
  return changed;
}

bool kc_ink_has_content(const KcInkDocument *document) {
  if (!document)
    return false;
  for (size_t i = 0; i < document->stroke_count; ++i)
    if (!document->strokes[i].deleted && document->strokes[i].point_count)
      return true;
  return false;
}

bool kc_ink_undo_last_stroke(KcInkDocument *document) {
  if (!document || document->active_stroke >= 0)
    return false;
  for (size_t i = document->stroke_count; i > 0; --i) {
    KcInkStroke *stroke = &document->strokes[i - 1U];
    if (!stroke->deleted && stroke->point_count) {
      stroke->deleted = true;
      return true;
    }
  }
  return false;
}
