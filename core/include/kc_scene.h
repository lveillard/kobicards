#ifndef KC_SCENE_H
#define KC_SCENE_H

#include "kc_ink.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define KC_SCENE_VERSION 1U
#define KC_SCENE_MAX_BYTES (8U * 1024U * 1024U)
#define KC_SCENE_MAX_ELEMENTS 4096U
#define KC_SCENE_MAX_POINTS 250000U

typedef enum {
  KC_SCENE_STROKE = 1,
  KC_SCENE_SHAPE = 2,
  KC_SCENE_TEXT = 3,
} KcSceneElementKind;

typedef struct {
  const uint8_t *data;
  size_t size;
  uint32_t element_count;
  uint32_t point_count;
} KcSceneView;

bool kc_scene_validate(const void *data, size_t size, KcSceneView *view,
                       char *error, size_t error_capacity);
uint32_t kc_scene_crc32(const void *data, size_t size);
bool kc_scene_encode_ink(const KcInkDocument *document, uint8_t **data,
                         size_t *size, char *error, size_t error_capacity);
bool kc_scene_decode_ink(const void *data, size_t size, KcInkDocument *document,
                         char *error, size_t error_capacity);

#endif
