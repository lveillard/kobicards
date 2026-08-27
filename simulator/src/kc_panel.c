#include "kc_panel.h"

#include <stdlib.h>
#include <string.h>

static KcRect clamp_rect(KcRect r, int width, int height) {
  if (r.x < 0) {
    r.width += r.x;
    r.x = 0;
  }
  if (r.y < 0) {
    r.height += r.y;
    r.y = 0;
  }
  if (r.x + r.width > width)
    r.width = width - r.x;
  if (r.y + r.height > height)
    r.height = height - r.y;
  if (r.width < 0)
    r.width = 0;
  if (r.height < 0)
    r.height = 0;
  return r;
}

static bool contains(KcRect r, int x, int y) {
  return x >= r.x && y >= r.y && x < r.x + r.width && y < r.y + r.height;
}

bool kc_panel_init(KcPanel *panel, int width, int height) {
  if (!panel || width <= 0 || height <= 0)
    return false;
  memset(panel, 0, sizeof(*panel));
  size_t bytes = (size_t)width * (size_t)height * sizeof(uint32_t);
  panel->desired = calloc(1, bytes);
  panel->visible = calloc(1, bytes);
  panel->baseline = calloc(1, bytes);
  if (!panel->desired || !panel->visible || !panel->baseline) {
    kc_panel_destroy(panel);
    return false;
  }
  panel->width = width;
  panel->height = height;
  return true;
}

void kc_panel_destroy(KcPanel *panel) {
  if (!panel)
    return;
  free(panel->desired);
  free(panel->visible);
  free(panel->baseline);
  memset(panel, 0, sizeof(*panel));
}

void kc_panel_begin_event(KcPanel *panel) {
  if (!panel || !panel->desired)
    return;
  memcpy(panel->baseline, panel->desired,
         (size_t)panel->width * (size_t)panel->height * sizeof(uint32_t));
  panel->refresh_count = 0;
  panel->violation = false;
  panel->missed_pixels = (KcRect){0, 0, 0, 0};
}

bool kc_panel_present(KcPanel *panel, const KcRefreshRequest *request) {
  if (!panel || !request || panel->refresh_count >= 256)
    return false;
  KcRect region = clamp_rect(request->region, panel->width, panel->height);
  if (region.width == 0 || region.height == 0)
    return false;
  panel->refreshed[panel->refresh_count++] = region;
  for (int y = region.y; y < region.y + region.height; ++y) {
    size_t offset = (size_t)y * (size_t)panel->width + (size_t)region.x;
    memcpy(panel->visible + offset, panel->desired + offset,
           (size_t)region.width * sizeof(uint32_t));
  }
  return true;
}

bool kc_panel_end_event(KcPanel *panel) {
  if (!panel)
    return false;
  int min_x = panel->width, min_y = panel->height, max_x = -1, max_y = -1;
  for (int y = 0; y < panel->height; ++y) {
    for (int x = 0; x < panel->width; ++x) {
      size_t index = (size_t)y * (size_t)panel->width + (size_t)x;
      if (panel->desired[index] == panel->baseline[index])
        continue;
      bool covered = false;
      for (size_t i = 0; i < panel->refresh_count && !covered; ++i)
        covered = contains(panel->refreshed[i], x, y);
      if (!covered) {
        if (x < min_x)
          min_x = x;
        if (x > max_x)
          max_x = x;
        if (y < min_y)
          min_y = y;
        if (y > max_y)
          max_y = y;
      }
    }
  }
  panel->violation = max_x >= min_x;
  if (panel->violation)
    panel->missed_pixels =
        (KcRect){min_x, min_y, max_x - min_x + 1, max_y - min_y + 1};
  return !panel->violation;
}
