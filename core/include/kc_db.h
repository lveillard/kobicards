#ifndef KC_DB_H
#define KC_DB_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct sqlite3 sqlite3;

typedef struct {
  sqlite3 *handle;
  char error[256];
} KcDb;

typedef enum {
  KC_OK = 0,
  KC_ERR_ARGUMENT,
  KC_ERR_SQLITE,
  KC_ERR_INVARIANT,
  KC_ERR_NOT_FOUND,
  KC_ERR_CONFLICT,
  KC_ERR_CORRUPT,
} KcResult;

typedef enum {
  KC_EDITOR_TEXT = 0,
  KC_EDITOR_INK = 1,
  KC_EDITOR_MIXED = 2,
} KcEditorMode;

typedef enum {
  KC_QUEUE_SCHEDULED,
  KC_QUEUE_ALL_ELIGIBLE,
} KcQueuePolicy;

typedef struct {
  int64_t deck_id;
  int64_t concept_id;
  int64_t profile_id;
  int64_t output_layer_id;
} KcReviewKey;

typedef struct {
  int64_t due_at_ms;
  int64_t last_review_at_ms;
  double stability_days;
  double difficulty;
  int reps;
  int lapses;
  int last_rating;
  int scheduler_state;
  int learning_step;
  int64_t buried_until_ms;
  int scheduler_version;
  int64_t cell_revision;
} KcReviewState;

typedef struct {
  KcReviewKey key;
  KcReviewState before;
  bool before_exists;
  KcReviewState after;
  const char *event_kind;
  int rating;
  int confidence;
  bool introduced;
} KcReviewTransition;

#define KC_KEY_CAP 64
#define KC_LABEL_CAP 160
#define KC_TEXT_CAP 2048

typedef struct {
  int64_t deck_id;
  char deck_key[KC_KEY_CAP];
  char title[KC_LABEL_CAP];
} KcDeckRow;

typedef struct {
  int64_t layer_id;
  int64_t parent_layer_id;
  char layer_key[KC_KEY_CAP];
  char label[KC_LABEL_CAP];
  char parent_label[KC_LABEL_CAP];
  bool content_enabled;
  KcEditorMode default_editor_mode;
  int sort_key;
} KcLayerRow;

typedef struct {
  int64_t profile_id;
  char profile_key[KC_KEY_CAP];
  char name[KC_LABEL_CAP];
  int unlocked_band;
  int task_revision;
} KcProfileRow;

typedef struct {
  int64_t concept_id;
  char concept_key[KC_KEY_CAP];
  char canonical_key[KC_LABEL_CAP];
  int band;
  bool stacked;
} KcConceptRow;

typedef struct {
  int64_t layer_id;
  int64_t parent_layer_id;
  char layer_key[KC_KEY_CAP];
  char label[KC_LABEL_CAP];
  char parent_label[KC_LABEL_CAP];
  char text[KC_TEXT_CAP];
  bool has_cell;
  bool has_text;
  bool has_scene;
  bool visible;
  int sort_key;
  int64_t revision;
  KcEditorMode editor_mode;
  int text_x;
  int text_y;
  bool text_centered;
} KcCellRow;

typedef struct {
  const char *plain_text;
  const void *scene;
  size_t scene_size;
  int scene_version;
  bool visible;
  int sort_key;
  int text_x;
  int text_y;
  bool text_centered;
  KcEditorMode editor_mode;
} KcCellWrite;

KcResult kc_db_open(KcDb *db, const char *path, bool create);
void kc_db_close(KcDb *db);
const char *kc_db_error(const KcDb *db);
KcResult kc_db_create_schema(KcDb *db);
KcResult kc_db_check(KcDb *db, bool full);
KcResult kc_db_optimize(KcDb *db);
KcResult kc_db_begin(KcDb *db);
KcResult kc_db_commit(KcDb *db);
void kc_db_rollback(KcDb *db);

KcResult kc_db_create_deck(KcDb *db, const char *deck_key, const char *title,
                           int64_t *deck_id);
KcResult kc_db_update_deck(KcDb *db, int64_t deck_id, const char *title);
KcResult kc_db_create_layer(KcDb *db, int64_t deck_id, const char *layer_key,
                            const char *label, int64_t parent_layer_id,
                            bool content_enabled,
                            KcEditorMode default_editor_mode, int sort_key,
                            int64_t *layer_id);
KcResult kc_db_update_layer(KcDb *db, int64_t deck_id, int64_t layer_id,
                            const char *label,
                            KcEditorMode default_editor_mode);
KcResult kc_db_create_concept(KcDb *db, int64_t deck_id,
                              const char *concept_key,
                              const char *canonical_key, const char *kind,
                              int band, int64_t *concept_id);
KcResult kc_db_set_concept_layout(KcDb *db, int64_t deck_id, int64_t concept_id,
                                  const char *mode);
KcResult kc_db_put_cell(KcDb *db, int64_t deck_id, int64_t concept_id,
                        int64_t layer_id, const KcCellWrite *cell);
KcResult kc_db_set_cell_visible(KcDb *db, int64_t deck_id,
                                int64_t concept_id, int64_t layer_id,
                                bool visible);
KcResult kc_db_create_profile(KcDb *db, int64_t deck_id,
                              const char *profile_key, const char *name,
                              int sort_key, int64_t *profile_id);
KcResult kc_db_add_profile_layer(KcDb *db, int64_t deck_id, int64_t profile_id,
                                 const char *role, int64_t layer_id,
                                 int sort_key);
KcResult kc_db_validate_profile(KcDb *db, int64_t profile_id);
KcResult kc_db_redefine_profile(KcDb *db, int64_t profile_id,
                                const int64_t *inputs, size_t input_count,
                                const int64_t *outputs, size_t output_count);
KcResult kc_db_record_review(KcDb *db, int64_t occurred_at_ms, int study_day,
                             int duration_ms,
                             const KcReviewTransition *transitions,
                             size_t transition_count, int64_t *operation_id);
KcResult kc_db_undo_operation(KcDb *db, int64_t operation_id,
                              int64_t occurred_at_ms);
KcResult kc_db_list_decks(KcDb *db, int offset, KcDeckRow *rows,
                          size_t capacity, size_t *count);
KcResult kc_db_list_layers(KcDb *db, int64_t deck_id, KcLayerRow *rows,
                           size_t capacity, size_t *count);
KcResult kc_db_list_profiles(KcDb *db, int64_t deck_id, int offset,
                             KcProfileRow *rows, size_t capacity,
                             size_t *count);
KcResult kc_db_list_concepts(KcDb *db, int64_t deck_id, int offset,
                             KcConceptRow *rows, size_t capacity,
                             size_t *count);
KcResult kc_db_search_concepts(KcDb *db, int64_t deck_id, const char *query,
                               int offset, KcConceptRow *rows,
                               size_t capacity, size_t *count);
KcResult kc_db_count_concepts(KcDb *db, int64_t deck_id, const char *query,
                              int *count);
KcResult kc_db_list_profile_layers(KcDb *db, int64_t profile_id,
                                   const char *role, KcLayerRow *rows,
                                   size_t capacity, size_t *count);
KcResult kc_db_list_study_outputs(KcDb *db, int64_t profile_id,
                                  int64_t concept_id, int64_t now_ms,
                                  bool include_new, KcQueuePolicy policy,
                                  KcLayerRow *rows, size_t capacity,
                                  size_t *count);
KcResult kc_db_study_queue(KcDb *db, int64_t profile_id, int64_t now_ms,
                           bool include_new, KcQueuePolicy policy, int limit,
                           KcConceptRow *rows, size_t capacity, size_t *count);
KcResult kc_db_get_card_layers(KcDb *db, int64_t concept_id, KcCellRow *rows,
                               size_t capacity, size_t *count);
KcResult kc_db_read_cell(KcDb *db, int64_t deck_id, int64_t concept_id,
                         int64_t layer_id, char *text, size_t text_capacity,
                         void **scene, size_t *scene_size, bool *visible,
                         int *sort_key);
KcResult kc_db_get_review_state(KcDb *db, KcReviewKey key, KcReviewState *state,
                                bool *exists);

#endif
