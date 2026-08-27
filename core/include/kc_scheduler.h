#ifndef KC_SCHEDULER_H
#define KC_SCHEDULER_H

#include "kc_db.h"

#include <stdint.h>

#define KC_SCHEDULER_VERSION 4

typedef enum {
  KC_RATING_FORGOT = 1,
  KC_RATING_EFFORT = 2,
  KC_RATING_INSTANT = 3,
} KcRating;

KcReviewState kc_schedule_output(const KcReviewState *before, bool exists,
                                 KcRating rating, int64_t now_ms,
                                 int64_t cell_revision);

#endif
