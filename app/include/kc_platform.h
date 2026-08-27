#ifndef KC_PLATFORM_H
#define KC_PLATFORM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define KC_SCREEN_WIDTH 1264
#define KC_SCREEN_HEIGHT 1680

typedef struct {
  int x, y, width, height;
} KcRect;

typedef enum {
  KC_REFRESH_FAST_MONO,
  KC_REFRESH_PARTIAL,
  KC_REFRESH_FULL_COLOR,
} KcRefreshMode;

typedef struct {
  KcRect region;
  KcRefreshMode mode;
  bool flash;
  bool wait;
} KcRefreshRequest;

typedef enum {
  KC_POINTER_FINGER,
  KC_POINTER_PEN,
  KC_POINTER_ERASER
} KcPointerTool;
typedef enum {
  KC_POINTER_PROXIMITY,
  KC_POINTER_DOWN,
  KC_POINTER_MOVE,
  KC_POINTER_UP
} KcPointerPhase;

typedef struct {
  KcPointerPhase phase;
  KcPointerTool tool;
  int x, y;
  int pressure;
  uint64_t timestamp_ms;
} KcPointerEvent;

typedef enum {
  KC_EVENT_NONE,
  KC_EVENT_POINTER,
  KC_EVENT_POWER,
  KC_EVENT_SUSPEND,
  KC_EVENT_RESUME,
  KC_EVENT_TIMER,
  KC_EVENT_QUIT,
} KcEventKind;

typedef struct {
  KcEventKind kind;
  union {
    KcPointerEvent pointer;
    uint64_t timestamp_ms;
  } value;
} KcEvent;

typedef struct KcPlatform KcPlatform;
struct KcPlatform {
  void *context;
  uint32_t *(*surface)(KcPlatform *platform, int *stride_pixels);
  bool (*present)(KcPlatform *platform, const KcRefreshRequest *request);
  bool (*next_event)(KcPlatform *platform, KcEvent *event, int timeout_ms);
  uint64_t (*now_ms)(KcPlatform *platform);
  void (*log)(KcPlatform *platform, const char *event, const char *detail);
};

#endif
