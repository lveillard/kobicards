#ifndef KC_INK_H
#define KC_INK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define KC_INK_MAX_STROKES 4096U
#define KC_INK_MAX_POINTS 250000U

typedef struct {
  int16_t x;
  int16_t y;
  uint16_t pressure;
  uint16_t elapsed_ms;
} KcInkPoint;

typedef struct {
  uint32_t id;
  uint32_t first_point;
  uint32_t point_count;
  uint32_t color;
  uint16_t base_size;
  uint8_t style;
  uint8_t pressure_mode;
  int16_t left;
  int16_t top;
  int16_t right;
  int16_t bottom;
  bool deleted;
} KcInkStroke;

typedef struct {
  KcInkPoint *points;
  size_t point_count;
  size_t point_capacity;
  KcInkStroke *strokes;
  size_t stroke_count;
  size_t stroke_capacity;
  int active_stroke;
  uint32_t next_id;
} KcInkDocument;

void kc_ink_init(KcInkDocument *document);
void kc_ink_destroy(KcInkDocument *document);
void kc_ink_clear(KcInkDocument *document);
bool kc_ink_begin_stroke(KcInkDocument *document, int x, int y,
                         uint16_t pressure, uint32_t color, uint16_t base_size,
                         uint8_t style, uint8_t pressure_mode);
bool kc_ink_add_point(KcInkDocument *document, int x, int y, uint16_t pressure,
                      uint16_t elapsed_ms);
void kc_ink_end_stroke(KcInkDocument *document);
size_t kc_ink_erase_strokes(KcInkDocument *document, int x, int y, int radius);
size_t kc_ink_erase_pixels(KcInkDocument *document, int x, int y, int radius);
bool kc_ink_has_content(const KcInkDocument *document);
bool kc_ink_undo_last_stroke(KcInkDocument *document);

#endif
