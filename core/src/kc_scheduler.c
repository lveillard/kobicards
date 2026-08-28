#include "kc_scheduler.h"

#include <math.h>

#define MINUTE_MS (60LL * 1000LL)
#define DAY_MS (24LL * 60LL * 60LL * 1000LL)

static double clamp_double(double value, double low, double high) {
  if (value < low)
    return low;
  if (value > high)
    return high;
  return value;
}

KcReviewState kc_schedule_output(const KcReviewState *before, bool exists,
                                 KcRating rating, int64_t now_ms,
                                 int64_t cell_revision) {
  KcReviewState next = exists && before ? *before : (KcReviewState){0};
  if (!exists)
    next.difficulty = 5.0;
  next.reps++;
  next.last_review_at_ms = now_ms;
  next.last_rating = rating;
  next.scheduler_version = KC_SCHEDULER_VERSION;
  next.cell_revision = cell_revision;
  next.buried_until_ms = 0;

  if (rating == KC_RATING_FORGOT) {
    next.lapses++;
    next.stability_days =
        exists ? clamp_double(next.stability_days * 0.30, 0.10, 2.0) : 0.10;
    next.difficulty = clamp_double(next.difficulty + 1.0, 1.0, 10.0);
    next.scheduler_state = 2;
    next.learning_step = 0;
    next.due_at_ms = now_ms + 10 * MINUTE_MS;
    return next;
  }

  double base = exists && next.stability_days > 0.0 ? next.stability_days : 1.0;
  if (rating == KC_RATING_HARD) {
    next.stability_days =
        exists ? clamp_double(base * 1.2, 1.0, 36500.0) : 1.0;
    next.difficulty = clamp_double(next.difficulty + 0.30, 1.0, 10.0);
  } else if (rating == KC_RATING_GOOD) {
    next.stability_days =
        exists ? clamp_double(base * 2.0, 2.0, 36500.0) : 3.0;
    next.difficulty = clamp_double(next.difficulty - 0.10, 1.0, 10.0);
  } else {
    next.stability_days =
        exists ? clamp_double(base * 3.0, 3.0, 36500.0) : 7.0;
    next.difficulty = clamp_double(next.difficulty - 0.50, 1.0, 10.0);
  }
  next.scheduler_state = 1;
  next.learning_step = 0;
  int64_t interval_days = (int64_t)llround(next.stability_days);
  if (interval_days < 1)
    interval_days = 1;
  next.due_at_ms = now_ms + interval_days * DAY_MS;
  return next;
}
