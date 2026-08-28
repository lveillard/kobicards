#ifndef KC_ICONS_H
#define KC_ICONS_H

#include <stdint.h>

typedef enum {
  ICON_NONE,
  ICON_BACK,
  ICON_EXIT,
  ICON_DECK,
  ICON_STUDY,
  ICON_EXPLORE,
  ICON_SETTINGS,
  ICON_EDIT,
  ICON_ADD,
  ICON_CHECK,
  ICON_PEN,
  ICON_KEYBOARD,
  ICON_COUNT,
} UiIcon;

/* Points use Tabler's 24x24 grid. (127,127) starts a new stroke; the second
   consecutive marker terminates the icon. */
typedef struct {
  int8_t x;
  int8_t y;
} KcIconPoint;

const KcIconPoint *kc_icon_points(UiIcon icon);

#endif
