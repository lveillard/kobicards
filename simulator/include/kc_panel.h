#ifndef KC_PANEL_H
#define KC_PANEL_H

#include "kc_platform.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
  int width, height;
  uint32_t *desired;
  uint32_t *visible;
  uint32_t *baseline;
  KcRect refreshed[256];
  size_t refresh_count;
  bool violation;
  KcRect missed_pixels;
} KcPanel;

bool kc_panel_init(KcPanel *panel, int width, int height);
void kc_panel_destroy(KcPanel *panel);
void kc_panel_begin_event(KcPanel *panel);
bool kc_panel_present(KcPanel *panel, const KcRefreshRequest *request);
bool kc_panel_end_event(KcPanel *panel);

#endif
