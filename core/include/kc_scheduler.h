#ifndef KC_SCHEDULER_H
#define KC_SCHEDULER_H

#include "kc_db.h"

#include <stdint.h>

#define KC_SCHEDULER_VERSION 5

typedef enum {
  KC_RATING_FORGOT = 1,
  KC_RATING_HARD = 2,
  KC_RATING_GOOD = 3,
  KC_RATING_EASY = 4,
} KcRating;

KcReviewState kc_schedule_output(const KcReviewState *before, bool exists,
                                 KcRating rating, int64_t now_ms,
                                 int64_t cell_revision);

#endif
