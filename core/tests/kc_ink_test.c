#include "kc_ink.h"
#include "kc_scene.h"

#include <stdio.h>
#include <stdlib.h>

#define CHECK(condition)                                                       \
  do {                                                                         \
    if (!(condition)) {                                                        \
      fprintf(stderr, "CHECK failed at %s:%d: %s\n", __FILE__, __LINE__,       \
              #condition);                                                     \
      return 1;                                                                \
    }                                                                          \
  } while (0)

int main(void) {
  KcInkDocument document;
  kc_ink_init(&document);
  CHECK(kc_ink_begin_stroke(&document, 100, 200, 2000, 0xff000000U, 5, 0,
                            1));
  CHECK(kc_ink_add_point(&document, 110, 210, 3000, 12));
  CHECK(kc_ink_add_point(&document, 120, 220, 4000, 24));
  kc_ink_end_stroke(&document);
  CHECK(document.stroke_count == 1 && document.point_count == 3);
  CHECK(document.strokes[0].left == 100 && document.strokes[0].right == 120);
  CHECK(kc_ink_has_content(&document));
  CHECK(kc_ink_erase_strokes(&document, 111, 211, 4) == 1);
  CHECK(!kc_ink_has_content(&document));
  CHECK(kc_ink_erase_strokes(&document, 111, 211, 4) == 0);
  kc_ink_clear(&document);
  CHECK(kc_ink_begin_stroke(&document, 100, 100, 1000, 0xff000000U, 5, 0,
                            0));
  CHECK(kc_ink_add_point(&document, 120, 100, 1000, 5));
  CHECK(kc_ink_add_point(&document, 140, 100, 1000, 10));
  CHECK(kc_ink_add_point(&document, 160, 100, 1000, 15));
  CHECK(kc_ink_add_point(&document, 180, 100, 1000, 20));
  kc_ink_end_stroke(&document);
  CHECK(kc_ink_erase_pixels(&document, 140, 100, 8) == 1);
  CHECK(document.stroke_count == 3 && document.strokes[0].deleted);
  CHECK(document.strokes[1].point_count == 2 &&
        document.strokes[2].point_count == 2);
  CHECK(kc_ink_has_content(&document));
  kc_ink_clear(&document);
  CHECK(document.point_count == 0 && document.stroke_count == 0);
  CHECK(kc_ink_begin_stroke(&document, 10, 20, 1234, 0xff112233U, 7, 3, 2));
  CHECK(kc_ink_add_point(&document, 30, 40, 4321, 16));
  kc_ink_end_stroke(&document);
  uint8_t *scene = NULL;
  size_t scene_size = 0;
  char error[128];
  CHECK(kc_scene_encode_ink(&document, &scene, &scene_size, error,
                            sizeof(error)));
  KcInkDocument decoded;
  kc_ink_init(&decoded);
  CHECK(kc_scene_decode_ink(scene, scene_size, &decoded, error, sizeof(error)));
  CHECK(decoded.stroke_count == 1 && decoded.point_count == 2);
  CHECK(decoded.strokes[0].color == 0xff112233U);
  CHECK(decoded.strokes[0].style == 3 &&
        decoded.strokes[0].pressure_mode == 2);
  CHECK(decoded.points[1].x == 30 && decoded.points[1].pressure == 4321);
  CHECK(kc_ink_undo_last_stroke(&decoded));
  CHECK(!kc_ink_has_content(&decoded));
  CHECK(!kc_ink_undo_last_stroke(&decoded));
  scene[12] ^= 1U;
  CHECK(
      !kc_scene_decode_ink(scene, scene_size, &decoded, error, sizeof(error)));
  free(scene);
  kc_ink_destroy(&decoded);
  kc_ink_destroy(&document);
  puts("kc_ink_test: ok");
  return 0;
}
