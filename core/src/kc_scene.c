#include "kc_scene.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define KC_SCENE_MAGIC 0x3143534bU /* KSC1, little-endian */
#define KC_SCENE_HEADER_SIZE 24U
#define KC_SCENE_RECORD_SIZE 44U
#define KC_SCENE_POINT_SIZE 8U

static uint32_t read_u32(const uint8_t *p) {
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8U) | ((uint32_t)p[2] << 16U) |
         ((uint32_t)p[3] << 24U);
}

static uint16_t read_u16(const uint8_t *p) {
  return (uint16_t)(p[0] | ((uint16_t)p[1] << 8U));
}

static int32_t read_i32(const uint8_t *p) { return (int32_t)read_u32(p); }

static void write_u16(uint8_t *p, uint16_t value) {
  p[0] = (uint8_t)value;
  p[1] = (uint8_t)(value >> 8U);
}

static void write_u32(uint8_t *p, uint32_t value) {
  p[0] = (uint8_t)value;
  p[1] = (uint8_t)(value >> 8U);
  p[2] = (uint8_t)(value >> 16U);
  p[3] = (uint8_t)(value >> 24U);
}

uint32_t kc_scene_crc32(const void *data, size_t size) {
  const uint8_t *bytes = data;
  uint32_t crc = 0xffffffffU;
  for (size_t i = 0; i < size; ++i) {
    crc ^= bytes[i];
    for (int bit = 0; bit < 8; ++bit)
      crc = (crc >> 1U) ^ (0xedb88320U & (0U - (crc & 1U)));
  }
  return ~crc;
}

static bool fail(char *error, size_t capacity, const char *message) {
  if (error && capacity)
    snprintf(error, capacity, "%s", message);
  return false;
}

bool kc_scene_validate(const void *data, size_t size, KcSceneView *view,
                       char *error, size_t error_capacity) {
  if (!data || size < KC_SCENE_HEADER_SIZE)
    return fail(error, error_capacity, "scene header truncated");
  if (size > KC_SCENE_MAX_BYTES)
    return fail(error, error_capacity, "scene exceeds per-cell limit");
  const uint8_t *bytes = data;
  if (read_u32(bytes) != KC_SCENE_MAGIC ||
      read_u32(bytes + 4) != KC_SCENE_VERSION)
    return fail(error, error_capacity, "unsupported scene format");
  uint32_t declared_size = read_u32(bytes + 8);
  uint32_t declared_crc = read_u32(bytes + 12);
  uint32_t elements = read_u32(bytes + 16);
  uint32_t points = read_u32(bytes + 20);
  if (declared_size != size)
    return fail(error, error_capacity, "scene length mismatch");
  if (elements > KC_SCENE_MAX_ELEMENTS || points > KC_SCENE_MAX_POINTS)
    return fail(error, error_capacity, "scene element limit exceeded");
  if (kc_scene_crc32(bytes + KC_SCENE_HEADER_SIZE,
                     size - KC_SCENE_HEADER_SIZE) != declared_crc)
    return fail(error, error_capacity, "scene checksum mismatch");
  size_t offset = KC_SCENE_HEADER_SIZE;
  uint32_t parsed_points = 0;
  for (uint32_t index = 0; index < elements; ++index) {
    if (size - offset < KC_SCENE_RECORD_SIZE)
      return fail(error, error_capacity, "scene record truncated");
    const uint8_t *record = bytes + offset;
    uint32_t kind = read_u32(record);
    uint32_t record_size = read_u32(record + 4);
    uint32_t payload_count = read_u32(record + 24);
    if (record_size < KC_SCENE_RECORD_SIZE || record_size > size - offset)
      return fail(error, error_capacity, "invalid scene record length");
    if (kind == KC_SCENE_STROKE) {
      if (payload_count > KC_SCENE_MAX_POINTS ||
          record_size != KC_SCENE_RECORD_SIZE +
                             (size_t)payload_count * KC_SCENE_POINT_SIZE)
        return fail(error, error_capacity, "invalid stroke payload");
      if (parsed_points > KC_SCENE_MAX_POINTS - payload_count)
        return fail(error, error_capacity, "scene point limit exceeded");
      parsed_points += payload_count;
      if (read_u32(record + 20) == 0 || read_u32(record + 20) > UINT16_MAX)
        return fail(error, error_capacity, "invalid stroke size");
      uint32_t flags = read_u32(record + 12);
      if ((flags & 0xffU) > 4U || ((flags >> 8U) & 0xffU) > 2U ||
          (flags & 0xffff0000U) != 0)
        return fail(error, error_capacity, "invalid stroke style");
    } else if (kind == KC_SCENE_SHAPE) {
      if (payload_count != 0 || record_size != KC_SCENE_RECORD_SIZE)
        return fail(error, error_capacity, "invalid shape payload");
    } else if (kind == KC_SCENE_TEXT) {
      if (record_size != KC_SCENE_RECORD_SIZE + payload_count)
        return fail(error, error_capacity, "invalid text payload");
    } else {
      return fail(error, error_capacity, "unknown scene element");
    }
    if (read_i32(record + 28) > read_i32(record + 36) ||
        read_i32(record + 32) > read_i32(record + 40))
      return fail(error, error_capacity, "invalid scene bounds");
    for (size_t bound = 28; bound <= 40; bound += 4) {
      int32_t value = read_i32(record + bound);
      if (value < INT16_MIN || value > INT16_MAX)
        return fail(error, error_capacity, "scene bounds out of range");
    }
    offset += record_size;
  }
  if (offset != size || parsed_points != points)
    return fail(error, error_capacity, "scene contents do not match header");
  if (view) {
    view->data = bytes;
    view->size = size;
    view->element_count = elements;
    view->point_count = points;
  }
  if (error && error_capacity)
    error[0] = '\0';
  return true;
}

bool kc_scene_encode_ink(const KcInkDocument *document, uint8_t **data,
                         size_t *size, char *error, size_t error_capacity) {
  if (!document || !data || !size)
    return fail(error, error_capacity, "invalid scene encode arguments");
  size_t active_strokes = 0;
  size_t active_points = 0;
  for (size_t i = 0; i < document->stroke_count; ++i) {
    const KcInkStroke *stroke = &document->strokes[i];
    if (!stroke->deleted && stroke->point_count) {
      active_strokes++;
      active_points += stroke->point_count;
    }
  }
  if (active_strokes > KC_SCENE_MAX_ELEMENTS ||
      active_points > KC_SCENE_MAX_POINTS)
    return fail(error, error_capacity, "ink document exceeds scene limits");
  size_t output_size = KC_SCENE_HEADER_SIZE +
                       active_strokes * KC_SCENE_RECORD_SIZE +
                       active_points * KC_SCENE_POINT_SIZE;
  if (output_size > KC_SCENE_MAX_BYTES)
    return fail(error, error_capacity, "ink scene exceeds per-cell limit");
  uint8_t *output = calloc(1, output_size);
  if (!output)
    return fail(error, error_capacity, "out of memory encoding ink scene");
  write_u32(output, KC_SCENE_MAGIC);
  write_u32(output + 4, KC_SCENE_VERSION);
  write_u32(output + 8, (uint32_t)output_size);
  write_u32(output + 16, (uint32_t)active_strokes);
  write_u32(output + 20, (uint32_t)active_points);
  size_t offset = KC_SCENE_HEADER_SIZE;
  for (size_t i = 0; i < document->stroke_count; ++i) {
    const KcInkStroke *stroke = &document->strokes[i];
    if (stroke->deleted || !stroke->point_count)
      continue;
    uint8_t *record = output + offset;
    uint32_t record_size =
        KC_SCENE_RECORD_SIZE + stroke->point_count * KC_SCENE_POINT_SIZE;
    write_u32(record, KC_SCENE_STROKE);
    write_u32(record + 4, record_size);
    write_u32(record + 8, stroke->id);
    write_u32(record + 12,
              (uint32_t)stroke->style |
                  ((uint32_t)stroke->pressure_mode << 8U));
    write_u32(record + 16, stroke->color);
    write_u32(record + 20, stroke->base_size);
    write_u32(record + 24, stroke->point_count);
    write_u32(record + 28, (uint32_t)(int32_t)stroke->left);
    write_u32(record + 32, (uint32_t)(int32_t)stroke->top);
    write_u32(record + 36, (uint32_t)(int32_t)stroke->right);
    write_u32(record + 40, (uint32_t)(int32_t)stroke->bottom);
    uint8_t *point_output = record + KC_SCENE_RECORD_SIZE;
    for (uint32_t point_index = 0; point_index < stroke->point_count;
         ++point_index) {
      const KcInkPoint *point =
          &document->points[stroke->first_point + point_index];
      write_u16(point_output, (uint16_t)point->x);
      write_u16(point_output + 2, (uint16_t)point->y);
      write_u16(point_output + 4, point->pressure);
      write_u16(point_output + 6, point->elapsed_ms);
      point_output += KC_SCENE_POINT_SIZE;
    }
    offset += record_size;
  }
  write_u32(output + 12, kc_scene_crc32(output + KC_SCENE_HEADER_SIZE,
                                        output_size - KC_SCENE_HEADER_SIZE));
  *data = output;
  *size = output_size;
  if (error && error_capacity)
    error[0] = '\0';
  return true;
}

bool kc_scene_decode_ink(const void *data, size_t size, KcInkDocument *document,
                         char *error, size_t error_capacity) {
  KcSceneView view;
  if (!document || !kc_scene_validate(data, size, &view, error, error_capacity))
    return false;
  KcInkDocument decoded;
  kc_ink_init(&decoded);
  if (view.element_count) {
    decoded.strokes = calloc(view.element_count, sizeof(*decoded.strokes));
    decoded.stroke_capacity = view.element_count;
  }
  if (view.point_count) {
    decoded.points = calloc(view.point_count, sizeof(*decoded.points));
    decoded.point_capacity = view.point_count;
  }
  if ((view.element_count && !decoded.strokes) ||
      (view.point_count && !decoded.points)) {
    kc_ink_destroy(&decoded);
    return fail(error, error_capacity, "out of memory decoding ink scene");
  }
  size_t offset = KC_SCENE_HEADER_SIZE;
  uint32_t maximum_id = 0;
  for (uint32_t i = 0; i < view.element_count; ++i) {
    const uint8_t *record = view.data + offset;
    uint32_t kind = read_u32(record);
    uint32_t record_size = read_u32(record + 4);
    if (kind == KC_SCENE_STROKE) {
      KcInkStroke *stroke = &decoded.strokes[decoded.stroke_count++];
      stroke->id = read_u32(record + 8);
      uint32_t flags = read_u32(record + 12);
      stroke->style = (uint8_t)(flags & 0xffU);
      stroke->pressure_mode = (uint8_t)((flags >> 8U) & 0xffU);
      stroke->color = read_u32(record + 16);
      stroke->base_size = (uint16_t)read_u32(record + 20);
      stroke->point_count = read_u32(record + 24);
      stroke->first_point = (uint32_t)decoded.point_count;
      stroke->left = (int16_t)read_i32(record + 28);
      stroke->top = (int16_t)read_i32(record + 32);
      stroke->right = (int16_t)read_i32(record + 36);
      stroke->bottom = (int16_t)read_i32(record + 40);
      const uint8_t *point_input = record + KC_SCENE_RECORD_SIZE;
      for (uint32_t point_index = 0; point_index < stroke->point_count;
           ++point_index) {
        KcInkPoint *point = &decoded.points[decoded.point_count++];
        point->x = (int16_t)read_u16(point_input);
        point->y = (int16_t)read_u16(point_input + 2);
        point->pressure = read_u16(point_input + 4);
        point->elapsed_ms = read_u16(point_input + 6);
        point_input += KC_SCENE_POINT_SIZE;
      }
      if (stroke->id > maximum_id)
        maximum_id = stroke->id;
    }
    offset += record_size;
  }
  decoded.next_id = maximum_id + 1U;
  kc_ink_destroy(document);
  *document = decoded;
  return true;
}
