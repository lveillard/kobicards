#include "kc_scene.h"

#include <stdio.h>
#include <string.h>

#define KC_SCENE_MAGIC 0x3143534bU /* KSC1, little-endian */
#define KC_SCENE_HEADER_SIZE 24U

static uint32_t read_u32(const uint8_t *p) {
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8U) | ((uint32_t)p[2] << 16U) |
         ((uint32_t)p[3] << 24U);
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
