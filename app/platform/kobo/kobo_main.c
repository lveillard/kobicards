#define _GNU_SOURCE

#include "kc_app.h"
#include "kc_ui.h"

#include <errno.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <linux/input.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#ifndef ABS_MT_SLOT
#define ABS_MT_SLOT 0x2f
#endif
#ifndef SYN_DROPPED
#define SYN_DROPPED 3
#endif

#define KC_KOBO_SLOTS 16
#define KC_KOBO_EVENTS 256
#define KC_LOG_LIMIT (1024 * 1024)

#define HWTCON_FLAG_USE_DITHERING 0x1U
#define HWTCON_FLAG_CFA_EINK_G1 0x100U
#define HWTCON_DITHER_Y8_Y1_FS 0x302
#define HWTCON_DITHER_Y8_Y4 0x102
#define HWTCON_WAVEFORM_GC16 2U
#define HWTCON_WAVEFORM_A2 6U
#define HWTCON_WAVEFORM_GLRC16 11U
#define UPDATE_MODE_PARTIAL 0U
#define UPDATE_MODE_FULL 1U

struct hwtcon_rect {
  uint32_t top, left, width, height;
};

struct hwtcon_update_data {
  struct hwtcon_rect update_region;
  uint32_t waveform_mode;
  uint32_t update_mode;
  uint32_t update_marker;
  uint32_t flags;
  int32_t dither_mode;
};

struct hwtcon_update_marker_data {
  uint32_t update_marker;
  uint32_t collision_test;
};

#define HWTCON_SEND_UPDATE _IOW('F', 0x2E, struct hwtcon_update_data)
#define HWTCON_WAIT_FOR_UPDATE_SUBMISSION _IOW('F', 0x37, uint32_t)
#define HWTCON_WAIT_FOR_UPDATE_COMPLETE                                  \
  _IOWR('F', 0x2F, struct hwtcon_update_marker_data)

_Static_assert(sizeof(struct hwtcon_update_data) == 36,
               "Unexpected HWTCON update ABI size");
_Static_assert(HWTCON_SEND_UPDATE == 0x4024462EU,
               "Unexpected HWTCON send ioctl");
_Static_assert(HWTCON_WAIT_FOR_UPDATE_SUBMISSION == 0x40044637U,
               "Unexpected HWTCON submission-wait ioctl");
_Static_assert(HWTCON_WAIT_FOR_UPDATE_COMPLETE == 0xC008462FU,
               "Unexpected HWTCON completion-wait ioctl");

typedef struct {
  int tracking_id;
  int tool;
  int raw_x;
  int raw_y;
  int pressure;
  bool changed;
  bool contact;
} KoboSlot;

typedef struct {
  KcPlatform platform;
  int framebuffer_fd;
  int touch_fd;
  int power_fd;
  uint8_t *framebuffer;
  size_t framebuffer_size;
  struct fb_var_screeninfo variable;
  struct fb_fix_screeninfo fixed;
  uint32_t *surface;
  uint32_t marker;
  uint64_t last_epdc_wake_ms;
  unsigned refresh_submissions;
  unsigned refresh_failures;
  unsigned refresh_wait_failures;
  int pressure_min;
  int pressure_max;
  bool ink_dirty;
  KcRect ink_region;
  uint64_t last_ink_submit_ms;
  unsigned ink_submissions;
  unsigned ink_coalesced;
  bool color_dirty;
  KcRect color_region;
  uint64_t color_due_ms;
  unsigned color_submissions;
  bool rubber_key;
  KoboSlot slots[KC_KOBO_SLOTS];
  int current_slot;
  KcEvent events[KC_KOBO_EVENTS];
  size_t event_read;
  size_t event_write;
  unsigned input_coalesced;
  unsigned input_dropped;
  FILE *log_file;
  bool fatal_event;
} KoboContext;

static volatile sig_atomic_t stop_requested;

static void on_signal(int signal_number) {
  (void)signal_number;
  stop_requested = 1;
}

static uint64_t monotonic_ms(void) {
  struct timespec value;
  clock_gettime(CLOCK_MONOTONIC, &value);
  return (uint64_t)value.tv_sec * 1000ULL +
         (uint64_t)value.tv_nsec / 1000000ULL;
}

static int64_t wall_clock_ms(void) {
  struct timespec value;
  if (clock_gettime(CLOCK_REALTIME, &value) != 0)
    return 0;
  return (int64_t)value.tv_sec * 1000 + value.tv_nsec / 1000000;
}

static int clamp_int(int value, int low, int high) {
  if (value < low)
    return low;
  if (value > high)
    return high;
  return value;
}

static void log_event(KcPlatform *platform, const char *event,
                      const char *detail) {
  KoboContext *context = platform ? platform->context : NULL;
  FILE *output = context && context->log_file ? context->log_file : stderr;
  fprintf(output, "ts_ms=%llu event=%s detail=%s\n",
          (unsigned long long)monotonic_ms(), event ? event : "unknown",
          detail ? detail : "");
  fflush(output);
}

static FILE *open_log(const char *path) {
  struct stat info;
  if (stat(path, &info) == 0 && info.st_size >= KC_LOG_LIMIT) {
    char previous[1024];
    size_t path_size = strlen(path);
    if (path_size + 2U < sizeof(previous)) {
      memcpy(previous, path, path_size);
      memcpy(previous + path_size, ".1", 3U);
      unlink(previous);
      rename(path, previous);
    }
  }
  FILE *file = fopen(path, "a");
  if (!file)
    file = fopen("/tmp/kobicards.log", "a");
  if (file)
    setvbuf(file, NULL, _IOLBF, 0);
  return file;
}

static int find_input_device(const char *wanted_name) {
  for (int index = 0; index < 32; ++index) {
    char path[64];
    snprintf(path, sizeof(path), "/dev/input/event%d", index);
    int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0)
      continue;
    char name[256] = {0};
    if (ioctl(fd, EVIOCGNAME(sizeof(name)), name) >= 0 &&
        strstr(name, wanted_name))
      return fd;
    close(fd);
  }
  return -1;
}

static uint32_t channel_bits(uint8_t channel, struct fb_bitfield field) {
  if (!field.length)
    return 0;
  uint32_t maximum =
      field.length >= 32 ? UINT32_MAX : ((1U << field.length) - 1U);
  return (((uint32_t)channel * maximum + 127U) / 255U) << field.offset;
}

static uint32_t framebuffer_pixel(const KoboContext *context, uint32_t argb) {
  uint32_t value = channel_bits((uint8_t)(argb >> 16U), context->variable.red) |
                   channel_bits((uint8_t)(argb >> 8U), context->variable.green) |
                   channel_bits((uint8_t)argb, context->variable.blue);
  if (context->variable.transp.length) {
    uint32_t alpha = context->variable.transp.length >= 32
                         ? UINT32_MAX
                         : ((1U << context->variable.transp.length) - 1U);
    value |= alpha << context->variable.transp.offset;
  }
  return value;
}

static uint32_t *surface(KcPlatform *platform, int *stride_pixels) {
  KoboContext *context = platform->context;
  if (stride_pixels)
    *stride_pixels = KC_SCREEN_WIDTH;
  return context->surface;
}

static bool copy_region(KoboContext *context, KcRect region) {
  int left = clamp_int(region.x, 0, KC_SCREEN_WIDTH);
  int top = clamp_int(region.y, 0, KC_SCREEN_HEIGHT);
  int right = clamp_int(region.x + region.width, left, KC_SCREEN_WIDTH);
  int bottom = clamp_int(region.y + region.height, top, KC_SCREEN_HEIGHT);
  int bytes = (int)context->variable.bits_per_pixel / 8;
  for (int y = top; y < bottom; ++y) {
    for (int x = left; x < right; ++x) {
      uint32_t value =
          framebuffer_pixel(context, context->surface[y * KC_SCREEN_WIDTH + x]);
      uint8_t *target =
          context->framebuffer +
          (size_t)(y + (int)context->variable.yoffset) *
              context->fixed.line_length +
          (size_t)(x + (int)context->variable.xoffset) * (size_t)bytes;
      if (bytes == 4)
        memcpy(target, &value, 4);
      else if (bytes == 2) {
        uint16_t value16 = (uint16_t)value;
        memcpy(target, &value16, 2);
      } else
        *target = (uint8_t)value;
    }
  }
  return true;
}

static void wake_epdc_if_needed(KoboContext *context) {
  uint64_t now = monotonic_ms();
  if (context->last_epdc_wake_ms && now - context->last_epdc_wake_ms < 1500U)
    return;
  int fd = open("/proc/hwtcon/cmd", O_WRONLY | O_CLOEXEC);
  if (fd < 0) {
    log_event(&context->platform, "epdc_wake_failed", strerror(errno));
    return;
  }
  static const char command[] = "fiti_power 1";
  if (write(fd, command, sizeof(command) - 1U) < 0)
    log_event(&context->platform, "epdc_wake_failed", strerror(errno));
  else
    context->last_epdc_wake_ms = now;
  close(fd);
}

static bool present(KcPlatform *platform, const KcRefreshRequest *request) {
  KoboContext *context = platform->context;
  if (!request || request->region.width < 1 || request->region.height < 1)
    return false;
  KcRect region = request->region;
  int left = clamp_int(region.x, 0, KC_SCREEN_WIDTH - 1);
  int top = clamp_int(region.y, 0, KC_SCREEN_HEIGHT - 1);
  int right = clamp_int(region.x + region.width, left + 1, KC_SCREEN_WIDTH);
  int bottom = clamp_int(region.y + region.height, top + 1, KC_SCREEN_HEIGHT);
  if (request->mode != KC_REFRESH_FULL_COLOR) {
    left &= ~15;
    top &= ~15;
    right = clamp_int((right + 15) & ~15, left + 1, KC_SCREEN_WIDTH);
    bottom = clamp_int((bottom + 15) & ~15, top + 1, KC_SCREEN_HEIGHT);
  }
  KcRect aligned = {left, top, right - left, bottom - top};
  if (!copy_region(context, aligned))
    return false;

  uint32_t waveform = HWTCON_WAVEFORM_GC16;
  uint32_t update_mode = UPDATE_MODE_PARTIAL;
  uint32_t flags = 0;
  int32_t dither = 0;
  if (request->mode == KC_REFRESH_FAST_MONO) {
    waveform = HWTCON_WAVEFORM_A2;
    flags = HWTCON_FLAG_USE_DITHERING | HWTCON_FLAG_CFA_EINK_G1;
    dither = HWTCON_DITHER_Y8_Y1_FS;
  } else if (request->mode == KC_REFRESH_FULL_COLOR) {
    waveform = HWTCON_WAVEFORM_GLRC16;
    update_mode = UPDATE_MODE_FULL;
    flags = HWTCON_FLAG_USE_DITHERING;
    dither = HWTCON_DITHER_Y8_Y4;
  } else if (request->flash) {
    waveform = HWTCON_WAVEFORM_GC16;
    update_mode = UPDATE_MODE_FULL;
  }
  wake_epdc_if_needed(context);
  struct hwtcon_update_data update = {
      .update_region = {(uint32_t)top, (uint32_t)left,
                        (uint32_t)(right - left),
                        (uint32_t)(bottom - top)},
      .waveform_mode = waveform,
      .update_mode = update_mode,
      .update_marker = ++context->marker,
      .flags = flags,
      .dither_mode = dither,
  };
  if (ioctl(context->framebuffer_fd, HWTCON_SEND_UPDATE, &update) != 0) {
    context->refresh_failures++;
    char detail[160];
    snprintf(detail, sizeof(detail), "errno=%d region=%d,%d,%d,%d", errno,
             left, top, right - left, bottom - top);
    log_event(platform, "refresh_failed", detail);
    return false;
  }
  context->refresh_submissions++;
  if (request->wait || update_mode == UPDATE_MODE_FULL) {
    struct hwtcon_update_marker_data marker = {update.update_marker, 0};
    if (ioctl(context->framebuffer_fd, HWTCON_WAIT_FOR_UPDATE_COMPLETE,
              &marker) != 0) {
      context->refresh_wait_failures++;
      log_event(platform, "refresh_wait_failed", strerror(errno));
    }
  } else if (waveform != HWTCON_WAVEFORM_A2) {
    uint32_t marker = update.update_marker;
    (void)ioctl(context->framebuffer_fd, HWTCON_WAIT_FOR_UPDATE_SUBMISSION,
                &marker);
  }
  return true;
}

#define KC_INK_PREVIEW_INTERVAL_MS 16U
#define KC_COLOR_COMMIT_DELAY_MS 250U

static void merge_region(KcRect *pending, KcRect region) {
  int left = pending->x < region.x ? pending->x : region.x;
  int top = pending->y < region.y ? pending->y : region.y;
  int pending_right = pending->x + pending->width;
  int region_right = region.x + region.width;
  int right = pending_right > region_right ? pending_right : region_right;
  int pending_bottom = pending->y + pending->height;
  int region_bottom = region.y + region.height;
  int bottom = pending_bottom > region_bottom ? pending_bottom : region_bottom;
  *pending = (KcRect){left, top, right - left, bottom - top};
}

static void queue_ink_region(KoboContext *context, KcRect region) {
  int left = clamp_int(region.x, 0, KC_SCREEN_WIDTH - 1);
  int top = clamp_int(region.y, 0, KC_SCREEN_HEIGHT - 1);
  int right = clamp_int(region.x + region.width, left + 1, KC_SCREEN_WIDTH);
  int bottom = clamp_int(region.y + region.height, top + 1, KC_SCREEN_HEIGHT);
  if (!context->ink_dirty) {
    context->ink_region = (KcRect){left, top, right - left, bottom - top};
    context->ink_dirty = true;
    return;
  }
  merge_region(&context->ink_region,
               (KcRect){left, top, right - left, bottom - top});
}

static void queue_color_region(KoboContext *context, KcRect region) {
  if (!context->color_dirty) {
    context->color_region = region;
    context->color_dirty = true;
  } else {
    merge_region(&context->color_region, region);
  }
  context->color_due_ms = monotonic_ms() + KC_COLOR_COMMIT_DELAY_MS;
}

static bool flush_ink_preview(KoboContext *context, bool force) {
  if (!context->ink_dirty)
    return true;
  uint64_t now = monotonic_ms();
  if (!force && context->last_ink_submit_ms &&
      now - context->last_ink_submit_ms < KC_INK_PREVIEW_INTERVAL_MS) {
    context->ink_coalesced++;
    return true;
  }
  KcRefreshRequest request = {context->ink_region, KC_REFRESH_FAST_MONO, false,
                              false};
  if (!present(&context->platform, &request))
    return false;
  context->ink_dirty = false;
  context->last_ink_submit_ms = now;
  context->ink_submissions++;
  return true;
}

static bool flush_color_commit(KoboContext *context, bool force,
                               bool pen_active) {
  if (!context->color_dirty || pen_active)
    return true;
  uint64_t now = monotonic_ms();
  if (!force && now < context->color_due_ms)
    return true;
  KcRect region = context->color_region;
  int64_t area = (int64_t)region.width * region.height;
  if (area * 4 > (int64_t)KC_SCREEN_WIDTH * KC_SCREEN_HEIGHT)
    region = (KcRect){0, 0, KC_SCREEN_WIDTH, KC_SCREEN_HEIGHT};
  KcRefreshRequest request = {region, KC_REFRESH_FULL_COLOR,
                              false, true};
  if (!present(&context->platform, &request))
    return false;
  context->color_dirty = false;
  context->color_submissions++;
  return true;
}

static void push_event(KoboContext *context, KcEvent event) {
  size_t next = (context->event_write + 1U) % KC_KOBO_EVENTS;
  if (next == context->event_read) {
    size_t last = (context->event_write + KC_KOBO_EVENTS - 1U) % KC_KOBO_EVENTS;
    KcEvent *queued = &context->events[last];
    if (event.kind == KC_EVENT_POINTER && queued->kind == KC_EVENT_POINTER &&
        queued->value.pointer.phase == KC_POINTER_MOVE &&
        queued->value.pointer.tool == event.value.pointer.tool &&
        (event.value.pointer.phase == KC_POINTER_MOVE ||
         event.value.pointer.phase == KC_POINTER_UP)) {
      *queued = event;
      context->input_coalesced++;
      return;
    }
    context->input_dropped++;
    if (context->input_dropped == 1U ||
        (context->input_dropped & (context->input_dropped - 1U)) == 0U)
      log_event(&context->platform, "input_queue_overflow", "event dropped");
    return;
  }
  context->events[context->event_write] = event;
  context->event_write = next;
}

static void translate_point(int raw_x, int raw_y, int *x, int *y) {
  *x = clamp_int(raw_y, 0, KC_SCREEN_WIDTH - 1);
  *y = clamp_int(KC_SCREEN_HEIGHT - 1 - raw_x, 0, KC_SCREEN_HEIGHT - 1);
}

static KcPointerTool pointer_tool(const KoboContext *context, int tool) {
  if (tool == 2 || context->rubber_key)
    return KC_POINTER_ERASER;
  return tool == 1 ? KC_POINTER_PEN : KC_POINTER_FINGER;
}

static void emit_slots(KoboContext *context) {
  for (int index = 0; index < KC_KOBO_SLOTS; ++index) {
    KoboSlot *slot = &context->slots[index];
    if (!slot->changed)
      continue;
    slot->changed = false;
    KcPointerTool tool = pointer_tool(context, slot->tool);
    bool contact = slot->tracking_id >= 0 &&
                   (tool == KC_POINTER_FINGER || slot->pressure > 0);
    if (!contact && !slot->contact)
      continue;
    int x, y;
    translate_point(slot->raw_x, slot->raw_y, &x, &y);
    int pressure_range = context->pressure_max - context->pressure_min;
    int pressure = pressure_range > 0
                       ? clamp_int((slot->pressure - context->pressure_min) *
                                       65535 / pressure_range,
                                   0, 65535)
                       : 65535;
    KcPointerPhase phase = !slot->contact && contact
                               ? KC_POINTER_DOWN
                               : (slot->contact && !contact ? KC_POINTER_UP
                                                           : KC_POINTER_MOVE);
    slot->contact = contact;
    push_event(context, (KcEvent){
                            .kind = KC_EVENT_POINTER,
                            .value.pointer = {phase, tool, x, y, pressure,
                                              monotonic_ms()},
                        });
  }
}

static void read_touch(KoboContext *context) {
  struct input_event input;
  while (read(context->touch_fd, &input, sizeof(input)) == sizeof(input)) {
    KoboSlot *slot = &context->slots[context->current_slot];
    if (input.type == EV_ABS) {
      switch (input.code) {
      case ABS_MT_SLOT:
        context->current_slot =
            clamp_int(input.value, 0, KC_KOBO_SLOTS - 1);
        break;
      case ABS_MT_TRACKING_ID:
        slot->tracking_id = input.value;
        slot->changed = true;
        if (input.value < 0)
          slot->pressure = 0;
        break;
      case ABS_MT_TOOL_TYPE:
        slot->tool = input.value;
        slot->changed = true;
        break;
      case ABS_MT_POSITION_X:
      case ABS_X:
        slot->raw_x = input.value;
        slot->changed = true;
        break;
      case ABS_MT_POSITION_Y:
      case ABS_Y:
        slot->raw_y = input.value;
        slot->changed = true;
        break;
      case ABS_MT_PRESSURE:
      case ABS_PRESSURE:
        slot->pressure = input.value;
        slot->changed = true;
        break;
      default:
        break;
      }
    } else if (input.type == EV_KEY && input.code == BTN_TOOL_RUBBER) {
      context->rubber_key = input.value != 0;
      for (int index = 0; index < KC_KOBO_SLOTS; ++index)
        context->slots[index].changed = true;
    } else if (input.type == EV_SYN && input.code == SYN_REPORT) {
      emit_slots(context);
    } else if (input.type == EV_SYN && input.code == SYN_DROPPED) {
      for (int index = 0; index < KC_KOBO_SLOTS; ++index) {
        context->slots[index].tracking_id = -1;
        context->slots[index].pressure = 0;
        context->slots[index].changed = true;
      }
      emit_slots(context);
      log_event(&context->platform, "input_resync", "SYN_DROPPED");
    }
  }
}

static bool next_event(KcPlatform *platform, KcEvent *event, int timeout_ms) {
  KoboContext *context = platform->context;
  if (context->event_read != context->event_write) {
    *event = context->events[context->event_read];
    context->event_read = (context->event_read + 1U) % KC_KOBO_EVENTS;
    return true;
  }
  if (stop_requested) {
    *event = (KcEvent){.kind = KC_EVENT_QUIT};
    return true;
  }
  struct pollfd descriptors[2] = {{context->touch_fd, POLLIN, 0},
                                  {context->power_fd, POLLIN, 0}};
  nfds_t count = context->power_fd >= 0 ? 2 : 1;
  int result = poll(descriptors, count, timeout_ms);
  if (result < 0) {
    if (errno == EINTR)
      return false;
    log_event(platform, "poll_failed", strerror(errno));
    context->fatal_event = true;
    *event = (KcEvent){.kind = KC_EVENT_QUIT};
    return true;
  }
  if (descriptors[0].revents & POLLIN)
    read_touch(context);
  if (count > 1 && descriptors[1].revents & POLLIN) {
    struct input_event input;
    while (read(context->power_fd, &input, sizeof(input)) == sizeof(input))
      if (input.type == EV_KEY && input.code == KEY_POWER && input.value == 1)
        push_event(context, (KcEvent){.kind = KC_EVENT_POWER});
  }
  if (context->event_read == context->event_write)
    return false;
  *event = context->events[context->event_read];
  context->event_read = (context->event_read + 1U) % KC_KOBO_EVENTS;
  return true;
}

static uint64_t platform_now_ms(KcPlatform *platform) {
  (void)platform;
  return monotonic_ms();
}

static bool kobo_open(KoboContext *context, const char *log_path) {
  memset(context, 0, sizeof(*context));
  context->framebuffer_fd = context->touch_fd = context->power_fd = -1;
  context->log_file = open_log(log_path);
  context->platform = (KcPlatform){context, surface, present, next_event,
                                  platform_now_ms, log_event};
  context->framebuffer_fd = open("/dev/fb0", O_RDWR | O_CLOEXEC);
  if (context->framebuffer_fd < 0 ||
      ioctl(context->framebuffer_fd, FBIOGET_FSCREENINFO, &context->fixed) < 0 ||
      ioctl(context->framebuffer_fd, FBIOGET_VSCREENINFO, &context->variable) <
          0)
    return false;
  if ((context->variable.bits_per_pixel != 8 &&
       context->variable.bits_per_pixel != 16 &&
       context->variable.bits_per_pixel != 32) ||
      context->variable.xres != KC_SCREEN_WIDTH ||
      context->variable.yres != KC_SCREEN_HEIGHT) {
    errno = ENOTSUP;
    return false;
  }
  context->framebuffer_size = context->fixed.smem_len;
  context->framebuffer =
      mmap(NULL, context->framebuffer_size, PROT_READ | PROT_WRITE, MAP_SHARED,
           context->framebuffer_fd, 0);
  if (context->framebuffer == MAP_FAILED) {
    context->framebuffer = NULL;
    return false;
  }
  context->surface =
      calloc(KC_SCREEN_WIDTH * KC_SCREEN_HEIGHT, sizeof(*context->surface));
  context->touch_fd = find_input_device("Elan Touchscreen");
  context->power_fd = find_input_device("bd71828-pwrkey");
  if (!context->surface || context->touch_fd < 0)
    return false;
  context->pressure_min = 0;
  context->pressure_max = 4095;
  struct input_absinfo pressure;
  if (ioctl(context->touch_fd, EVIOCGABS(ABS_MT_PRESSURE), &pressure) == 0 &&
      pressure.maximum > pressure.minimum) {
    context->pressure_min = pressure.minimum;
    context->pressure_max = pressure.maximum;
  }
  for (int index = 0; index < KC_KOBO_SLOTS; ++index)
    context->slots[index].tracking_id = -1;
  return true;
}

static void kobo_close(KoboContext *context) {
  if (!context)
    return;
  free(context->surface);
  if (context->framebuffer)
    munmap(context->framebuffer, context->framebuffer_size);
  if (context->touch_fd >= 0)
    close(context->touch_fd);
  if (context->power_fd >= 0)
    close(context->power_fd);
  if (context->framebuffer_fd >= 0)
    close(context->framebuffer_fd);
  if (context->log_file)
    fclose(context->log_file);
}

static int study_day(void) {
  time_t value = time(NULL);
  struct tm local;
  localtime_r(&value, &local);
  return (local.tm_year + 1900) * 10000 + (local.tm_mon + 1) * 100 +
         local.tm_mday;
}

static void heartbeat(const char *path, uint64_t *last_write_ms) {
  if (!path || !*path)
    return;
  uint64_t now = monotonic_ms();
  if (*last_write_ms && now - *last_write_ms < 1000U)
    return;
  FILE *file = fopen(path, "w");
  if (file) {
    fprintf(file, "%llu\n", (unsigned long long)now);
    fclose(file);
    *last_write_ms = now;
  } else
    fprintf(stderr, "event=heartbeat_write_failed errno=%d\n", errno);
}

static bool render(KoboContext *context, KcApp *app, KcFonts *fonts,
                   KcUiFrame *frame, const KcRefreshRequest *request) {
  if (!kc_ui_render(app, context->surface, KC_SCREEN_WIDTH, fonts, frame))
    return false;
  return present(&context->platform, request ? request : &frame->refresh);
}

static bool write_sysfs_value(const char *path, const char *value) {
  int fd = open(path, O_WRONLY | O_CLOEXEC);
  if (fd < 0)
    return false;
  size_t length = strlen(value);
  bool ok = write(fd, value, length) == (ssize_t)length;
  int saved_errno = errno;
  if (close(fd) != 0 && ok) {
    ok = false;
    saved_errno = errno;
  }
  errno = saved_errno;
  return ok;
}

static bool external_power_connected(bool *known) {
  char status[32] = {0};
  if (known)
    *known = false;
  int fd = open("/sys/class/power_supply/bd71827_bat/status",
                O_RDONLY | O_CLOEXEC);
  if (fd < 0)
    return false;
  ssize_t count = read(fd, status, sizeof(status) - 1U);
  close(fd);
  if (count <= 0)
    return false;
  while (count > 0 && (status[count - 1] == '\n' || status[count - 1] == '\r'))
    status[--count] = '\0';
  if (known)
    *known = true;
  return strcmp(status, "Discharging") != 0;
}

static void drain_input(int fd) {
  struct input_event events[16];
  if (fd >= 0)
    while (read(fd, events, sizeof(events)) > 0) {
    }
}

static bool suspend_and_resume(KoboContext *context, KcApp *app,
                               KcFonts *fonts, KcUiFrame *frame,
                               uint64_t *last_heartbeat_ms) {
  bool known = false;
  bool charging = external_power_connected(&known);
  if (!known || charging) {
    log_event(&context->platform, "suspend_skipped",
              known ? "external_power" : "battery_status_unknown");
    return false;
  }
  kc_app_finish_pointer(app);
  if (!flush_ink_preview(context, true) ||
      !flush_color_commit(context, true, false)) {
    log_event(&context->platform, "suspend_aborted", "ink_commit_failed");
    return false;
  }
  (void)kc_db_optimize(app->db);
  sync();
  log_event(&context->platform, "suspend_begin", "state_extended_mem");
  if (!write_sysfs_value("/sys/power/state-extended", "1")) {
    log_event(&context->platform, "suspend_failed", "state_extended_1");
    return false;
  }
  usleep(2000000);
  sync();
  bool slept = write_sysfs_value("/sys/power/state", "mem");
  int suspend_error = errno;
  bool resumed = write_sysfs_value("/sys/power/state-extended", "0");
  int resume_error = errno;
  usleep(100000);
  drain_input(context->power_fd);
  drain_input(context->touch_fd);
  context->event_read = context->event_write = 0;
  for (int i = 0; i < KC_KOBO_SLOTS; ++i) {
    context->slots[i].tracking_id = -1;
    context->slots[i].pressure = 0;
    context->slots[i].contact = false;
    context->slots[i].changed = false;
  }
  context->last_epdc_wake_ms = 0;
  KcRefreshRequest full = {{0, 0, KC_SCREEN_WIDTH, KC_SCREEN_HEIGHT},
                           KC_REFRESH_FULL_COLOR, false, true};
  bool repainted = render(context, app, fonts, frame, &full);
  if (last_heartbeat_ms) {
    *last_heartbeat_ms = 0;
    heartbeat(getenv("KOBICARDS_HEARTBEAT_FILE"), last_heartbeat_ms);
  }
  char detail[160];
  snprintf(detail, sizeof(detail),
           "slept=%d resumed=%d repainted=%d suspend_errno=%d resume_errno=%d",
           slept, resumed, repainted, slept ? 0 : suspend_error,
           resumed ? 0 : resume_error);
  log_event(&context->platform, "resume", detail);
  return slept && resumed && repainted;
}

int main(int argc, char **argv) {
  const char *root = argc > 1 ? argv[1] : "/mnt/onboard/.adds/kobicards";
  char database_path[1024], primary_font[1024], fallback_font[1024], log_path[1024];
  snprintf(database_path, sizeof(database_path), "%s/data/kobicards.db", root);
  snprintf(primary_font, sizeof(primary_font), "%s/fonts/NotoSans-Regular.ttf", root);
  snprintf(fallback_font, sizeof(fallback_font),
           "%s/fonts/NotoSansCJKjp-Regular.otf", root);
  snprintf(log_path, sizeof(log_path), "%s/logs/kobicards.log", root);

  struct sigaction action = {0};
  action.sa_handler = on_signal;
  sigemptyset(&action.sa_mask);
  sigaction(SIGTERM, &action, NULL);
  sigaction(SIGINT, &action, NULL);
  sigaction(SIGQUIT, &action, NULL);

  KoboContext context;
  KcDb database;
  KcFonts fonts;
  KcApp app;
  KcUiFrame frame;
  bool database_open = false, fonts_open = false, app_open = false;
  int exit_code = 1;
  if (!kobo_open(&context, log_path)) {
    fprintf(stderr, "Kobicards platform initialization failed: %s\n",
            strerror(errno));
    kobo_close(&context);
    return 2;
  }
  log_event(&context.platform, "startup", "platform=kobo schema=1");
  if (kc_db_open(&database, database_path, false) != KC_OK) {
    log_event(&context.platform, "database_failed", kc_db_error(&database));
    goto cleanup;
  }
  database_open = true;
  if (kc_db_check(&database, false) != KC_OK) {
    log_event(&context.platform, "database_failed", kc_db_error(&database));
    goto cleanup;
  }
  if (!kc_fonts_load(&fonts, primary_font, fallback_font)) {
    log_event(&context.platform, "fonts_failed", "unable to load font assets");
    goto cleanup;
  }
  fonts_open = true;
  if (kc_app_open(&app, &database) != KC_OK) {
    log_event(&context.platform, "app_failed", app.error);
    goto cleanup;
  }
  app_open = true;
  if (!render(&context, &app, &fonts, &frame, NULL)) {
    log_event(&context.platform, "render_failed", "initial frame");
    goto cleanup;
  }

  bool running = true;
  bool clean_exit = false;
  bool pen_active = false;
  uint64_t ignore_finger_until_ms = 0;
  const char *heartbeat_path = getenv("KOBICARDS_HEARTBEAT_FILE");
  uint64_t last_heartbeat_ms = 0;
  while (running) {
    heartbeat(heartbeat_path, &last_heartbeat_ms);
    KcEvent event;
    if (!next_event(&context.platform, &event, 16)) {
      if (!flush_ink_preview(&context, false) ||
          !flush_color_commit(&context, false, pen_active)) {
        log_event(&context.platform, "render_failed", "deferred ink commit");
        break;
      }
      continue;
    }
    if (event.kind == KC_EVENT_POWER) {
      pen_active = false;
      (void)suspend_and_resume(&context, &app, &fonts, &frame,
                               &last_heartbeat_ms);
      ignore_finger_until_ms = monotonic_ms() + 1000U;
      continue;
    }
    if (event.kind == KC_EVENT_QUIT) {
      log_event(&context.platform, "shutdown_requested",
                "signal");
      clean_exit = !context.fatal_event;
      break;
    }
    if (event.kind != KC_EVENT_POINTER)
      continue;
    KcPointerEvent *pointer = &event.value.pointer;
    if (pointer->tool != KC_POINTER_FINGER) {
      if (pointer->phase == KC_POINTER_DOWN)
        pen_active = true;
      else if (pointer->phase == KC_POINTER_UP) {
        pen_active = false;
        ignore_finger_until_ms = pointer->timestamp_ms + 1000U;
      }
    } else if (pen_active || pointer->timestamp_ms < ignore_finger_until_ms) {
      continue;
    }
    KcRect dirty;
    bool ink_changed =
        kc_app_handle_attempt_pointer(&app, pointer, &dirty) ||
        kc_app_handle_editor_pointer(&app, pointer, &dirty);
    if (ink_changed) {
      bool direct_ink = pointer->tool == KC_POINTER_PEN && app.ink_tool == 0 &&
                        !app.editor_pointer_is_text;
      if (direct_ink)
        direct_ink = kc_ui_render_live_ink(&app, context.surface,
                                           KC_SCREEN_WIDTH, &dirty);
      bool direct_erase = !app.editor_pointer_is_text &&
                          (pointer->tool == KC_POINTER_ERASER ||
                           app.ink_tool != 0);
      if (direct_erase)
        direct_erase = kc_ui_render_ink_canvas(&app, context.surface,
                                               KC_SCREEN_WIDTH, &dirty);
      bool rendered = true;
      if (direct_ink || direct_erase) {
        bool needs_color = app.ink_color != 0xff000000U ||
                           app.ink_style == 4 || app.pressure_mode == 2 ||
                           direct_erase;
        queue_ink_region(&context, dirty);
        if (needs_color)
          queue_color_region(&context, dirty);
        rendered = flush_ink_preview(
            &context, pointer->phase == KC_POINTER_DOWN ||
                          pointer->phase == KC_POINTER_UP);
      } else {
        KcRefreshRequest request = {dirty, KC_REFRESH_FAST_MONO, false, false};
        rendered = render(&context, &app, &fonts, &frame, &request);
      }
      if (!rendered) {
        log_event(&context.platform, "render_failed", "ink preview");
        break;
      }
      if ((direct_ink || direct_erase) && pointer->phase == KC_POINTER_UP) {
        bool needs_color = app.ink_color != 0xff000000U ||
                           app.ink_style == 4 || app.pressure_mode == 2 ||
                           direct_erase;
        char detail[192];
        snprintf(detail, sizeof(detail),
                 "screen=%d tool=%d eraser=%d pressure=%d color=%d submissions=%u "
                 "coalesced=%u color_submissions=%u",
                 app.screen, app.ink_tool, direct_erase, pointer->pressure,
                 needs_color,
                 context.ink_submissions, context.ink_coalesced,
                 context.color_submissions);
        log_event(&context.platform, "ink_commit", detail);
      }
    }
    if (pointer->phase != KC_POINTER_UP || ink_changed)
      continue;
    const KcControl *control = kc_ui_hit_test(&frame, pointer->x, pointer->y);
    if (!control)
      continue;
    KcScreen previous_screen = app.screen;
    KcResult result = kc_ui_activate(&app, control, wall_clock_ms(), study_day());
    if (result != KC_OK) {
      char detail[192];
      snprintf(detail, sizeof(detail), "control=%s result=%d database=%s",
               control->id, result, kc_db_error(&database));
      log_event(&context.platform, "action_failed", detail);
      if (app.screen == KC_SCREEN_ERROR) {
        /* Do not replace a usable screen with an incomplete fatal frame.
           Exiting hands control back to the launcher, which restores Nickel. */
        context.fatal_event = true;
        break;
      }
      continue;
    } else {
      char detail[160];
      snprintf(detail, sizeof(detail), "control=%s from=%d to=%d", control->id,
               previous_screen, app.screen);
      log_event(&context.platform, "action", detail);
    }
    if (app.quit_requested) {
      log_event(&context.platform, "shutdown_requested", "exit control");
      running = false;
      clean_exit = true;
      continue;
    }
    context.color_dirty = false;
    KcRefreshRequest request =
        kc_ui_refresh_after(&app, previous_screen, control->action);
    if (!render(&context, &app, &fonts, &frame, &request)) {
      log_event(&context.platform, "render_failed", control->id);
      break;
    }
  }
  exit_code = clean_exit ? 0 : 1;

cleanup:
  if (app_open)
    kc_app_close(&app);
  if (fonts_open)
    kc_fonts_destroy(&fonts);
  if (database_open) {
    (void)kc_db_optimize(&database);
    kc_db_close(&database);
  }
  char refresh_detail[192];
  snprintf(refresh_detail, sizeof(refresh_detail),
           "status=%s refreshes=%u refresh_failures=%u wait_failures=%u "
           "ink_submissions=%u ink_coalesced=%u color_submissions=%u "
           "input_coalesced=%u input_dropped=%u",
           exit_code ? "failure" : "clean", context.refresh_submissions,
           context.refresh_failures, context.refresh_wait_failures,
           context.ink_submissions, context.ink_coalesced,
           context.color_submissions, context.input_coalesced,
           context.input_dropped);
  log_event(&context.platform, "shutdown", refresh_detail);
  kobo_close(&context);
  return exit_code;
}
