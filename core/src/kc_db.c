#include "kc_db.h"
#include "kc_scene.h"
#include "sqlite3.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define KC_APPLICATION_ID 0x4b434152 /* KCAR */
#define KC_SCHEMA_VERSION 1

static void set_error(KcDb *db, const char *message) {
  if (!db)
    return;
  snprintf(db->error, sizeof(db->error), "%s",
           message ? message : "unknown error");
}

static KcResult sqlite_error(KcDb *db) {
  set_error(db, db && db->handle ? sqlite3_errmsg(db->handle)
                                 : "database unavailable");
  return KC_ERR_SQLITE;
}

static KcResult exec_sql(KcDb *db, const char *sql) {
  char *message = NULL;
  int rc = sqlite3_exec(db->handle, sql, NULL, NULL, &message);
  if (rc == SQLITE_OK)
    return KC_OK;
  set_error(db, message ? message : sqlite3_errmsg(db->handle));
  sqlite3_free(message);
  return KC_ERR_SQLITE;
}

const char *kc_db_error(const KcDb *db) {
  return db && db->error[0] ? db->error : "";
}

KcResult kc_db_open(KcDb *db, const char *path, bool create) {
  if (!db || !path || !path[0])
    return KC_ERR_ARGUMENT;
  memset(db, 0, sizeof(*db));
  int flags = SQLITE_OPEN_READWRITE | SQLITE_OPEN_NOMUTEX;
  if (create)
    flags |= SQLITE_OPEN_CREATE;
  if (sqlite3_open_v2(path, &db->handle, flags, NULL) != SQLITE_OK) {
    KcResult result = sqlite_error(db);
    kc_db_close(db);
    return result;
  }
  sqlite3_extended_result_codes(db->handle, 1);
  sqlite3_busy_timeout(db->handle, 2000);
  KcResult result = exec_sql(db, "PRAGMA foreign_keys=ON;"
                                 "PRAGMA journal_mode=PERSIST;"
                                 "PRAGMA synchronous=EXTRA;"
                                 "PRAGMA journal_size_limit=1048576;"
                                 "PRAGMA temp_store=MEMORY;"
                                 "PRAGMA cache_size=-4096;");
  if (result != KC_OK) {
    kc_db_close(db);
    return result;
  }
  sqlite3_stmt *statement = NULL;
  if (sqlite3_prepare_v2(db->handle, "PRAGMA foreign_keys", -1, &statement,
                         NULL) != SQLITE_OK ||
      sqlite3_step(statement) != SQLITE_ROW ||
      sqlite3_column_int(statement, 0) != 1) {
    sqlite3_finalize(statement);
    set_error(db, "SQLite foreign keys could not be enabled");
    kc_db_close(db);
    return KC_ERR_INVARIANT;
  }
  sqlite3_finalize(statement);
  return KC_OK;
}

void kc_db_close(KcDb *db) {
  if (!db || !db->handle)
    return;
  int rc = sqlite3_close(db->handle);
  if (rc != SQLITE_OK) {
    set_error(db, sqlite3_errmsg(db->handle));
    sqlite3_close_v2(db->handle);
  }
  db->handle = NULL;
}

KcResult kc_db_begin(KcDb *db) { return exec_sql(db, "BEGIN IMMEDIATE"); }
KcResult kc_db_commit(KcDb *db) { return exec_sql(db, "COMMIT"); }
void kc_db_rollback(KcDb *db) {
  if (db && db->handle)
    sqlite3_exec(db->handle, "ROLLBACK", NULL, NULL, NULL);
}

static KcResult single_int(KcDb *db, const char *sql, int *value);

KcResult kc_db_create_schema(KcDb *db) {
  if (!db || !db->handle)
    return KC_ERR_ARGUMENT;
  int application_id = 0, version = 0, table_count = 0;
  if (single_int(db, "PRAGMA application_id", &application_id) != KC_OK ||
      single_int(db, "PRAGMA user_version", &version) != KC_OK ||
      single_int(db,
                 "SELECT count(*) FROM sqlite_schema WHERE type='table' AND "
                 "name NOT LIKE 'sqlite_%'",
                 &table_count) != KC_OK)
    return KC_ERR_SQLITE;
  if (application_id == KC_APPLICATION_ID && version == KC_SCHEMA_VERSION)
    return kc_db_check(db, false);
  if (application_id != 0 || version != 0 || table_count != 0) {
    set_error(db, "refusing to replace an unknown database schema");
    return KC_ERR_CONFLICT;
  }
  static const char schema[] =
      "BEGIN IMMEDIATE;"
      "CREATE TABLE IF NOT EXISTS app_state("
      " singleton INTEGER PRIMARY KEY CHECK(singleton=1),"
      " brush INTEGER NOT NULL DEFAULT 0 CHECK(brush "
      "BETWEEN 0 AND 7),"
      " brush_style INTEGER NOT NULL DEFAULT 0 CHECK(brush_style BETWEEN 0 AND "
      "7),"
      " color INTEGER NOT NULL DEFAULT 0 CHECK(color BETWEEN 0 AND 15),"
      " pressure_mode INTEGER NOT NULL DEFAULT 0 CHECK(pressure_mode BETWEEN 0 "
      "AND 2),"
      " brush_size INTEGER NOT NULL DEFAULT 5 CHECK(brush_size BETWEEN 1 AND "
      "96),"
      " updated_at_ms INTEGER NOT NULL DEFAULT 0"
      ") STRICT;"
      "CREATE TABLE IF NOT EXISTS decks("
      " deck_id INTEGER PRIMARY KEY, deck_key TEXT NOT NULL UNIQUE, title TEXT "
      "NOT NULL,"
      " status TEXT NOT NULL DEFAULT 'active' CHECK(status IN "
      "('active','archived'))"
      ") STRICT;"
      "CREATE TABLE IF NOT EXISTS layers("
      " layer_id INTEGER PRIMARY KEY, deck_id INTEGER NOT NULL, layer_key TEXT "
      "NOT NULL,"
      " label TEXT NOT NULL, default_editor_mode TEXT NOT NULL "
      "CHECK(default_editor_mode IN "
      "('text','ink','mixed')),"
      " sort_key INTEGER NOT NULL, archived INTEGER NOT NULL DEFAULT 0 "
      "CHECK(archived IN (0,1)),"
      " UNIQUE(deck_id,layer_key), UNIQUE(deck_id,layer_id),"
      " FOREIGN KEY(deck_id) REFERENCES decks(deck_id) ON DELETE CASCADE"
      ") STRICT;"
      "CREATE TABLE IF NOT EXISTS concepts("
      " concept_id INTEGER PRIMARY KEY, deck_id INTEGER NOT NULL, concept_key "
      "TEXT NOT NULL,"
      " canonical_key TEXT, kind TEXT NOT NULL DEFAULT 'concept' CHECK(kind IN "
      "('concept','word','expression','grammar','structure')),"
      " status TEXT NOT NULL DEFAULT 'active' CHECK(status IN "
      "('active','archived')),"
      " band INTEGER NOT NULL DEFAULT 1 CHECK(band BETWEEN 1 AND 1000000),"
      " layout_mode TEXT NOT NULL DEFAULT 'focus' CHECK(layout_mode IN "
      "('focus','stack')),"
      " UNIQUE(deck_id,concept_key), UNIQUE(deck_id,concept_id),"
      " FOREIGN KEY(deck_id) REFERENCES decks(deck_id) ON DELETE CASCADE"
      ") STRICT;"
      "CREATE TABLE IF NOT EXISTS cells("
      " deck_id INTEGER NOT NULL, concept_id INTEGER NOT NULL, layer_id "
      "INTEGER NOT NULL,"
      " plain_text TEXT, scene_document BLOB, scene_version INTEGER,"
      " visible INTEGER NOT NULL DEFAULT 1 CHECK(visible IN (0,1)), sort_key "
      "INTEGER NOT NULL DEFAULT 0,"
      " text_x INTEGER NOT NULL DEFAULT 500 CHECK(text_x BETWEEN 0 AND 1000),"
      " text_y INTEGER NOT NULL DEFAULT 400 CHECK(text_y BETWEEN 0 AND 1000),"
      " text_centered INTEGER NOT NULL DEFAULT 1 "
      "CHECK(text_centered IN (0,1)),"
      " editor_mode TEXT NOT NULL CHECK(editor_mode IN "
      "('text','ink','mixed')),"
      " revision INTEGER NOT NULL DEFAULT 1 CHECK(revision>0),"
      " PRIMARY KEY(deck_id,concept_id,layer_id),"
      " CHECK((scene_document IS NULL AND scene_version IS NULL) OR "
      "(scene_document IS NOT NULL AND scene_version=1)),"
      " FOREIGN KEY(deck_id,concept_id) REFERENCES "
      "concepts(deck_id,concept_id) ON DELETE CASCADE,"
      " FOREIGN KEY(deck_id,layer_id) REFERENCES layers(deck_id,layer_id) ON "
      "DELETE CASCADE"
      ") STRICT;"
      "CREATE TABLE IF NOT EXISTS study_profiles("
      " profile_id INTEGER PRIMARY KEY, deck_id INTEGER NOT NULL, profile_key "
      "TEXT NOT NULL, name TEXT NOT NULL,"
      " sort_key INTEGER NOT NULL, enabled INTEGER NOT NULL DEFAULT 1 "
      "CHECK(enabled IN (0,1)),"
      " unlocked_band INTEGER NOT NULL DEFAULT 1 CHECK(unlocked_band BETWEEN 1 "
      "AND 1000000),"
      " task_revision INTEGER NOT NULL DEFAULT 1 CHECK(task_revision>0),"
      " archived INTEGER NOT NULL DEFAULT 0 CHECK(archived IN (0,1)),"
      " UNIQUE(deck_id,profile_key), UNIQUE(deck_id,profile_id),"
      " FOREIGN KEY(deck_id) REFERENCES decks(deck_id) ON DELETE CASCADE"
      ") STRICT;"
      "CREATE TABLE IF NOT EXISTS profile_layers("
      " deck_id INTEGER NOT NULL, profile_id INTEGER NOT NULL, role TEXT NOT "
      "NULL CHECK(role IN ('input','output')),"
      " layer_id INTEGER NOT NULL, sort_key INTEGER NOT NULL,"
      " PRIMARY KEY(deck_id,profile_id,role,layer_id), "
      "UNIQUE(profile_id,layer_id),"
      " FOREIGN KEY(deck_id,profile_id) REFERENCES "
      "study_profiles(deck_id,profile_id) ON DELETE CASCADE,"
      " FOREIGN KEY(deck_id,layer_id) REFERENCES layers(deck_id,layer_id) ON "
      "DELETE RESTRICT"
      ") STRICT;"
      "CREATE TABLE IF NOT EXISTS review_states("
      " deck_id INTEGER NOT NULL, concept_id INTEGER NOT NULL, profile_id "
      "INTEGER NOT NULL,"
      " profile_role TEXT NOT NULL DEFAULT 'output' "
      "CHECK(profile_role='output'), output_layer_id INTEGER NOT NULL,"
      " due_at_ms INTEGER NOT NULL, last_review_at_ms INTEGER NOT NULL DEFAULT "
      "0, stability_days REAL NOT NULL DEFAULT 0,"
      " difficulty REAL NOT NULL DEFAULT 5 CHECK(difficulty BETWEEN 1 AND 10), "
      "reps INTEGER NOT NULL DEFAULT 0 CHECK(reps>=0),"
      " lapses INTEGER NOT NULL DEFAULT 0 CHECK(lapses>=0), last_rating "
      "INTEGER NOT NULL DEFAULT 0 CHECK(last_rating BETWEEN 0 AND 3),"
      " scheduler_state INTEGER NOT NULL DEFAULT 0 CHECK(scheduler_state "
      "BETWEEN 0 AND 3), learning_step INTEGER NOT NULL DEFAULT 0 "
      "CHECK(learning_step>=0),"
      " buried_until_ms INTEGER NOT NULL DEFAULT 0, scheduler_version INTEGER "
      "NOT NULL, cell_revision INTEGER NOT NULL DEFAULT 0,"
      " PRIMARY KEY(deck_id,concept_id,profile_id,output_layer_id),"
      " FOREIGN KEY(deck_id,concept_id) REFERENCES "
      "concepts(deck_id,concept_id) ON DELETE CASCADE,"
      " FOREIGN KEY(deck_id,profile_id) REFERENCES "
      "study_profiles(deck_id,profile_id) ON DELETE CASCADE,"
      " FOREIGN KEY(deck_id,profile_id,profile_role,output_layer_id) "
      "REFERENCES profile_layers(deck_id,profile_id,role,layer_id) ON DELETE "
      "CASCADE"
      ") STRICT;"
      "CREATE TABLE IF NOT EXISTS review_events("
      " event_id INTEGER PRIMARY KEY, operation_id INTEGER NOT NULL, sequence "
      "INTEGER NOT NULL,"
      " deck_id INTEGER NOT NULL, concept_id INTEGER NOT NULL, profile_id "
      "INTEGER NOT NULL, output_layer_id INTEGER NOT NULL,"
      " event_kind TEXT NOT NULL CHECK(event_kind IN "
      "('rating','bury','undo')), occurred_at_ms INTEGER NOT NULL, study_day "
      "INTEGER NOT NULL,"
      " rating INTEGER NOT NULL DEFAULT 0 CHECK(rating BETWEEN 0 AND 3), "
      "duration_ms INTEGER NOT NULL DEFAULT 0 CHECK(duration_ms>=0),"
      " introduced INTEGER NOT NULL DEFAULT 0 CHECK(introduced IN (0,1)), "
      "before_exists INTEGER NOT NULL CHECK(before_exists IN (0,1)),"
      " before_due INTEGER, before_last_review INTEGER, before_stability REAL, "
      "before_difficulty REAL, before_reps INTEGER, before_lapses INTEGER,"
      " before_rating INTEGER, before_state INTEGER, before_step INTEGER, "
      "before_buried INTEGER, before_scheduler_version INTEGER, "
      "before_cell_revision INTEGER,"
      " after_due INTEGER NOT NULL, after_last_review INTEGER NOT NULL, "
      "after_stability REAL NOT NULL, after_difficulty REAL NOT NULL,"
      " after_reps INTEGER NOT NULL, after_lapses INTEGER NOT NULL, "
      "after_rating INTEGER NOT NULL, after_state INTEGER NOT NULL,"
      " after_step INTEGER NOT NULL, after_buried INTEGER NOT NULL, "
      "after_scheduler_version INTEGER NOT NULL, after_cell_revision INTEGER "
      "NOT NULL,"
      " task_revision INTEGER NOT NULL, before_unlocked_band INTEGER NOT NULL,"
      " after_unlocked_band INTEGER NOT NULL, reverses_event_id INTEGER UNIQUE,"
      " UNIQUE(operation_id,sequence),"
      " FOREIGN KEY(deck_id,concept_id) REFERENCES "
      "concepts(deck_id,concept_id) ON DELETE RESTRICT,"
      " FOREIGN KEY(deck_id,profile_id) REFERENCES "
      "study_profiles(deck_id,profile_id) ON DELETE RESTRICT,"
      " FOREIGN KEY(deck_id,output_layer_id) REFERENCES "
      "layers(deck_id,layer_id) ON DELETE RESTRICT,"
      " FOREIGN KEY(reverses_event_id) REFERENCES review_events(event_id) ON "
      "DELETE RESTRICT"
      ") STRICT;"
      "CREATE INDEX IF NOT EXISTS idx_concepts_deck_band ON "
      "concepts(deck_id,status,band,concept_id);"
      "CREATE INDEX IF NOT EXISTS idx_concepts_canonical ON "
      "concepts(deck_id,canonical_key);"
      "CREATE INDEX IF NOT EXISTS idx_cells_concept_order ON "
      "cells(deck_id,concept_id,visible,sort_key,layer_id);"
      "CREATE INDEX IF NOT EXISTS idx_profile_layers_order ON "
      "profile_layers(profile_id,role,sort_key,layer_id);"
      "CREATE INDEX IF NOT EXISTS idx_review_due ON "
      "review_states(profile_id,due_at_ms,concept_id,output_layer_id);"
      "CREATE INDEX IF NOT EXISTS idx_events_key_time ON "
      "review_events(profile_id,concept_id,output_layer_id,occurred_at_ms);"
      "INSERT OR IGNORE INTO app_state(singleton) VALUES(1);"
      "PRAGMA application_id="
      "1262698834"
      ";"
      "PRAGMA user_version="
      "1"
      ";"
      "COMMIT;";
  KcResult result = exec_sql(db, schema);
  if (result != KC_OK)
    kc_db_rollback(db);
  return result;
}

static KcResult single_int(KcDb *db, const char *sql, int *value) {
  sqlite3_stmt *statement = NULL;
  if (sqlite3_prepare_v2(db->handle, sql, -1, &statement, NULL) != SQLITE_OK)
    return sqlite_error(db);
  int rc = sqlite3_step(statement);
  if (rc != SQLITE_ROW) {
    sqlite3_finalize(statement);
    return sqlite_error(db);
  }
  *value = sqlite3_column_int(statement, 0);
  sqlite3_finalize(statement);
  return KC_OK;
}

KcResult kc_db_check(KcDb *db, bool full) {
  if (!db || !db->handle)
    return KC_ERR_ARGUMENT;
  sqlite3_stmt *statement = NULL;
  const char *pragma = full ? "PRAGMA integrity_check" : "PRAGMA quick_check";
  if (sqlite3_prepare_v2(db->handle, pragma, -1, &statement, NULL) != SQLITE_OK)
    return sqlite_error(db);
  int rc = sqlite3_step(statement);
  bool ok = rc == SQLITE_ROW &&
            strcmp((const char *)sqlite3_column_text(statement, 0), "ok") == 0;
  sqlite3_finalize(statement);
  if (!ok) {
    set_error(db, "SQLite integrity check failed");
    return KC_ERR_CORRUPT;
  }
  if (sqlite3_prepare_v2(db->handle, "PRAGMA foreign_key_check", -1, &statement,
                         NULL) != SQLITE_OK)
    return sqlite_error(db);
  rc = sqlite3_step(statement);
  sqlite3_finalize(statement);
  if (rc == SQLITE_ROW) {
    set_error(db, "foreign key check failed");
    return KC_ERR_CORRUPT;
  }
  int app_id = 0, version = 0;
  if (single_int(db, "PRAGMA application_id", &app_id) != KC_OK ||
      app_id != KC_APPLICATION_ID) {
    set_error(db, "unexpected database application_id");
    return KC_ERR_CORRUPT;
  }
  if (single_int(db, "PRAGMA user_version", &version) != KC_OK ||
      version != KC_SCHEMA_VERSION) {
    set_error(db, "unsupported schema version");
    return KC_ERR_CORRUPT;
  }
  int overflow = 0;
  if (single_int(db,
                 "SELECT count(*) FROM (SELECT deck_id FROM layers GROUP BY "
                 "deck_id HAVING count(*)>32 UNION ALL SELECT deck_id FROM "
                 "cells GROUP BY deck_id,concept_id HAVING count(*)>32)",
                 &overflow) != KC_OK)
    return KC_ERR_SQLITE;
  if (overflow) {
    set_error(db, "a deck or card exceeds the 32-layer product limit");
    return KC_ERR_INVARIANT;
  }
  int invalid_text = 0;
  if (single_int(
          db,
          "SELECT count(*) FROM cells WHERE plain_text='' OR length(CAST("
          "plain_text AS BLOB))>=2048",
          &invalid_text) != KC_OK)
    return KC_ERR_SQLITE;
  if (invalid_text) {
    set_error(db, "cell text violates normalization or size limits");
    return KC_ERR_INVARIANT;
  }
  if (sqlite3_prepare_v2(db->handle,
                         "SELECT scene_document FROM cells WHERE scene_"
                         "document IS NOT NULL",
                         -1, &statement, NULL) != SQLITE_OK)
    return sqlite_error(db);
  while ((rc = sqlite3_step(statement)) == SQLITE_ROW) {
    const void *scene = sqlite3_column_blob(statement, 0);
    size_t size = (size_t)sqlite3_column_bytes(statement, 0);
    char scene_error[128];
    if (!kc_scene_validate(scene, size, NULL, scene_error,
                           sizeof(scene_error))) {
      sqlite3_finalize(statement);
      set_error(db, scene_error);
      return KC_ERR_CORRUPT;
    }
  }
  sqlite3_finalize(statement);
  if (rc != SQLITE_DONE)
    return sqlite_error(db);
  if (sqlite3_prepare_v2(db->handle,
                         "SELECT profile_id FROM study_profiles WHERE "
                         "archived=0",
                         -1, &statement, NULL) != SQLITE_OK)
    return sqlite_error(db);
  while ((rc = sqlite3_step(statement)) == SQLITE_ROW) {
    KcResult profile_result =
        kc_db_validate_profile(db, sqlite3_column_int64(statement, 0));
    if (profile_result != KC_OK) {
      sqlite3_finalize(statement);
      return profile_result;
    }
  }
  sqlite3_finalize(statement);
  if (rc != SQLITE_DONE)
    return sqlite_error(db);
  return KC_OK;
}

KcResult kc_db_optimize(KcDb *db) {
  if (!db || !db->handle)
    return KC_ERR_ARGUMENT;
  return exec_sql(db, "PRAGMA optimize");
}

KcResult kc_db_get_ink_preferences(KcDb *db, KcInkPreferences *preferences) {
  if (!db || !db->handle || !preferences)
    return KC_ERR_ARGUMENT;
  sqlite3_stmt *statement = NULL;
  if (sqlite3_prepare_v2(
          db->handle,
          "SELECT brush,brush_style,color,pressure_mode,brush_size "
          "FROM app_state WHERE singleton=1",
          -1, &statement, NULL) != SQLITE_OK)
    return sqlite_error(db);
  int rc = sqlite3_step(statement);
  if (rc != SQLITE_ROW) {
    sqlite3_finalize(statement);
    return rc == SQLITE_DONE ? KC_ERR_NOT_FOUND : sqlite_error(db);
  }
  preferences->tool = sqlite3_column_int(statement, 0);
  preferences->style = sqlite3_column_int(statement, 1);
  preferences->color = sqlite3_column_int(statement, 2);
  preferences->pressure_mode = sqlite3_column_int(statement, 3);
  preferences->brush_size = sqlite3_column_int(statement, 4);
  sqlite3_finalize(statement);
  return KC_OK;
}

KcResult kc_db_set_ink_preferences(KcDb *db,
                                   const KcInkPreferences *preferences,
                                   int64_t updated_at_ms) {
  if (!db || !db->handle || !preferences || preferences->tool < 0 ||
      preferences->tool > 7 || preferences->style < 0 ||
      preferences->style > 4 || preferences->color < 0 ||
      preferences->color > 15 || preferences->pressure_mode < 0 ||
      preferences->pressure_mode > 2 || preferences->brush_size < 1 ||
      preferences->brush_size > 96)
    return KC_ERR_ARGUMENT;
  sqlite3_stmt *statement = NULL;
  if (sqlite3_prepare_v2(
          db->handle,
          "UPDATE app_state SET brush=?1,brush_style=?2,color=?3,"
          "pressure_mode=?4,brush_size=?5,updated_at_ms=?6 WHERE singleton=1",
          -1, &statement, NULL) != SQLITE_OK)
    return sqlite_error(db);
  sqlite3_bind_int(statement, 1, preferences->tool);
  sqlite3_bind_int(statement, 2, preferences->style);
  sqlite3_bind_int(statement, 3, preferences->color);
  sqlite3_bind_int(statement, 4, preferences->pressure_mode);
  sqlite3_bind_int(statement, 5, preferences->brush_size);
  sqlite3_bind_int64(statement, 6, updated_at_ms);
  int rc = sqlite3_step(statement);
  sqlite3_finalize(statement);
  if (rc != SQLITE_DONE)
    return sqlite_error(db);
  return sqlite3_changes(db->handle) == 1 ? KC_OK : KC_ERR_INVARIANT;
}

static KcResult step_insert(KcDb *db, sqlite3_stmt *statement, int64_t *id) {
  int rc = sqlite3_step(statement);
  sqlite3_finalize(statement);
  if (rc != SQLITE_DONE)
    return rc == SQLITE_CONSTRAINT ? KC_ERR_CONFLICT : sqlite_error(db);
  if (id)
    *id = sqlite3_last_insert_rowid(db->handle);
  return KC_OK;
}

KcResult kc_db_create_deck(KcDb *db, const char *key, const char *title,
                           int64_t *id) {
  if (!db || !db->handle || !key || !*key || strlen(key) >= KC_KEY_CAP ||
      !title || !*title || strlen(title) >= KC_LABEL_CAP)
    return KC_ERR_ARGUMENT;
  sqlite3_stmt *s = NULL;
  if (sqlite3_prepare_v2(db->handle,
                         "INSERT INTO decks(deck_key,title) VALUES(?1,?2)", -1,
                         &s, NULL) != SQLITE_OK)
    return sqlite_error(db);
  sqlite3_bind_text(s, 1, key, -1, SQLITE_TRANSIENT);
  sqlite3_bind_text(s, 2, title, -1, SQLITE_TRANSIENT);
  return step_insert(db, s, id);
}

KcResult kc_db_update_deck(KcDb *db, int64_t deck, const char *title) {
  if (!db || !db->handle || deck <= 0 || !title || !*title ||
      strlen(title) >= KC_LABEL_CAP)
    return KC_ERR_ARGUMENT;
  sqlite3_stmt *statement = NULL;
  if (sqlite3_prepare_v2(db->handle,
                         "UPDATE decks SET title=?1 WHERE deck_id=?2", -1,
                         &statement, NULL) != SQLITE_OK)
    return sqlite_error(db);
  sqlite3_bind_text(statement, 1, title, -1, SQLITE_TRANSIENT);
  sqlite3_bind_int64(statement, 2, deck);
  if (sqlite3_step(statement) != SQLITE_DONE) {
    sqlite3_finalize(statement);
    return sqlite_error(db);
  }
  int changed = sqlite3_changes(db->handle);
  sqlite3_finalize(statement);
  return changed == 1 ? KC_OK : KC_ERR_NOT_FOUND;
}

KcResult kc_db_create_layer(KcDb *db, int64_t deck, const char *key,
                            const char *label, KcEditorMode editor_mode,
                            int sort, int64_t *id) {
  static const char *names[] = {"text", "ink", "mixed"};
  if (!db || !key || !*key || strlen(key) >= KC_KEY_CAP || !label ||
      !*label || strlen(label) >= KC_LABEL_CAP || editor_mode < 0 ||
      editor_mode > KC_EDITOR_MIXED)
    return KC_ERR_ARGUMENT;
  sqlite3_stmt *limit = NULL;
  if (sqlite3_prepare_v2(db->handle,
                         "SELECT count(*) FROM layers WHERE deck_id=?1", -1,
                         &limit, NULL) != SQLITE_OK)
    return sqlite_error(db);
  sqlite3_bind_int64(limit, 1, deck);
  if (sqlite3_step(limit) != SQLITE_ROW) {
    sqlite3_finalize(limit);
    return sqlite_error(db);
  }
  int layer_count = sqlite3_column_int(limit, 0);
  sqlite3_finalize(limit);
  if (layer_count >= 32) {
    set_error(db, "a deck supports at most 32 layers");
    return KC_ERR_CONFLICT;
  }
  sqlite3_stmt *s = NULL;
  if (sqlite3_prepare_v2(
          db->handle,
          "INSERT INTO layers(deck_id,layer_key,label,default_editor_mode,sort_key) "
          "VALUES(?1,?2,?3,?4,?5)",
          -1, &s, NULL) != SQLITE_OK)
    return sqlite_error(db);
  sqlite3_bind_int64(s, 1, deck);
  sqlite3_bind_text(s, 2, key, -1, SQLITE_TRANSIENT);
  sqlite3_bind_text(s, 3, label, -1, SQLITE_TRANSIENT);
  sqlite3_bind_text(s, 4, names[editor_mode], -1, SQLITE_STATIC);
  sqlite3_bind_int(s, 5, sort);
  return step_insert(db, s, id);
}

KcResult kc_db_update_layer(KcDb *db, int64_t deck, int64_t layer,
                            const char *label, KcEditorMode editor_mode) {
  if (!db || !db->handle || deck <= 0 || layer <= 0 || !label || !*label ||
      strlen(label) >= KC_LABEL_CAP || editor_mode < KC_EDITOR_TEXT ||
      editor_mode > KC_EDITOR_MIXED)
    return KC_ERR_ARGUMENT;
  const char *value = editor_mode == KC_EDITOR_TEXT
                          ? "text"
                      : editor_mode == KC_EDITOR_INK ? "ink"
                                                   : "mixed";
  sqlite3_stmt *statement = NULL;
  if (sqlite3_prepare_v2(
          db->handle,
          "UPDATE layers SET label=?1,default_editor_mode=?2 WHERE deck_id=?3 AND "
          "layer_id=?4",
          -1, &statement, NULL) != SQLITE_OK)
    return sqlite_error(db);
  sqlite3_bind_text(statement, 1, label, -1, SQLITE_TRANSIENT);
  sqlite3_bind_text(statement, 2, value, -1, SQLITE_STATIC);
  sqlite3_bind_int64(statement, 3, deck);
  sqlite3_bind_int64(statement, 4, layer);
  if (sqlite3_step(statement) != SQLITE_DONE) {
    sqlite3_finalize(statement);
    return sqlite_error(db);
  }
  int changed = sqlite3_changes(db->handle);
  sqlite3_finalize(statement);
  return changed == 1 ? KC_OK : KC_ERR_NOT_FOUND;
}

KcResult kc_db_create_concept(KcDb *db, int64_t deck, const char *key,
                              const char *canonical, const char *kind, int band,
                              int64_t *id) {
  if (!db || !key || !*key || strlen(key) >= KC_KEY_CAP ||
      (canonical && strlen(canonical) >= KC_LABEL_CAP) || !kind || !*kind ||
      strlen(kind) >= 32 || band < 1)
    return KC_ERR_ARGUMENT;
  sqlite3_stmt *s = NULL;
  if (sqlite3_prepare_v2(
          db->handle,
          "INSERT INTO concepts(deck_id,concept_key,canonical_key,kind,band) "
          "VALUES(?1,?2,?3,?4,?5)",
          -1, &s, NULL) != SQLITE_OK)
    return sqlite_error(db);
  sqlite3_bind_int64(s, 1, deck);
  sqlite3_bind_text(s, 2, key, -1, SQLITE_TRANSIENT);
  if (canonical && *canonical)
    sqlite3_bind_text(s, 3, canonical, -1, SQLITE_TRANSIENT);
  else
    sqlite3_bind_null(s, 3);
  sqlite3_bind_text(s, 4, kind, -1, SQLITE_TRANSIENT);
  sqlite3_bind_int(s, 5, band);
  return step_insert(db, s, id);
}

KcResult kc_db_set_concept_layout(KcDb *db, int64_t deck, int64_t concept,
                                  const char *mode) {
  if (!db || !mode || (strcmp(mode, "focus") && strcmp(mode, "stack")))
    return KC_ERR_ARGUMENT;
  sqlite3_stmt *s = NULL;
  if (sqlite3_prepare_v2(db->handle,
                         "UPDATE concepts SET layout_mode=?1 WHERE deck_id=?2 "
                         "AND concept_id=?3",
                         -1, &s, NULL) != SQLITE_OK)
    return sqlite_error(db);
  sqlite3_bind_text(s, 1, mode, -1, SQLITE_STATIC);
  sqlite3_bind_int64(s, 2, deck);
  sqlite3_bind_int64(s, 3, concept);
  int rc = sqlite3_step(s);
  int changes = sqlite3_changes(db->handle);
  sqlite3_finalize(s);
  if (rc != SQLITE_DONE)
    return sqlite_error(db);
  return changes == 1 ? KC_OK : KC_ERR_NOT_FOUND;
}

KcResult kc_db_put_cell(KcDb *db, int64_t deck, int64_t concept, int64_t layer,
                        const KcCellWrite *cell) {
  if (!cell)
    return KC_ERR_ARGUMENT;
  const char *text = cell->plain_text;
  const void *scene = cell->scene;
  size_t scene_size = cell->scene_size;
  int scene_version = cell->scene_version;
  if (!db || !db->handle || (text && strlen(text) >= KC_TEXT_CAP) ||
      (scene && scene_version != (int)KC_SCENE_VERSION) ||
      (!scene && scene_size) || cell->text_x < 0 || cell->text_x > 1000 ||
      cell->text_y < 0 || cell->text_y > 1000 ||
      cell->editor_mode < KC_EDITOR_TEXT ||
      cell->editor_mode > KC_EDITOR_MIXED)
    return KC_ERR_ARGUMENT;
  if (scene) {
    char error[128];
    if (!kc_scene_validate(scene, scene_size, NULL, error, sizeof(error))) {
      set_error(db, error);
      return KC_ERR_CORRUPT;
    }
  }
  KcResult transaction = exec_sql(db, "SAVEPOINT put_cell");
  if (transaction != KC_OK)
    return transaction;
  sqlite3_stmt *s = NULL;
  bool content_changed = true;
  if (sqlite3_prepare_v2(db->handle,
                         "SELECT plain_text,scene_document FROM cells WHERE "
                         "deck_id=?1 AND concept_id=?2 AND layer_id=?3",
                         -1, &s, NULL) != SQLITE_OK) {
    transaction = sqlite_error(db);
    goto fail;
  }
  sqlite3_bind_int64(s, 1, deck);
  sqlite3_bind_int64(s, 2, concept);
  sqlite3_bind_int64(s, 3, layer);
  int existing_rc = sqlite3_step(s);
  if (existing_rc == SQLITE_ROW) {
    const void *old_text = sqlite3_column_text(s, 0);
    size_t old_text_size = (size_t)sqlite3_column_bytes(s, 0);
    const char *new_text = text && *text ? text : NULL;
    size_t new_text_size = new_text ? strlen(new_text) : 0;
    const void *old_scene = sqlite3_column_blob(s, 1);
    size_t old_scene_size = (size_t)sqlite3_column_bytes(s, 1);
    bool text_equal = (!old_text && !new_text) ||
                      (old_text && new_text && old_text_size == new_text_size &&
                       memcmp(old_text, new_text, old_text_size) == 0);
    bool scene_equal = (!old_scene && !scene) ||
                       (old_scene && scene && old_scene_size == scene_size &&
                        memcmp(old_scene, scene, scene_size) == 0);
    content_changed = !(text_equal && scene_equal);
  } else if (existing_rc != SQLITE_DONE) {
    sqlite3_finalize(s);
    s = NULL;
    transaction = sqlite_error(db);
    goto fail;
  }
  sqlite3_finalize(s);
  s = NULL;
  const char *sql =
      "INSERT INTO "
      "cells(deck_id,concept_id,layer_id,plain_text,scene_document,scene_"
      "version,visible,sort_key,text_x,text_y,text_centered,editor_mode) "
      "VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9,?10,?11,?12) "
      "ON CONFLICT(deck_id,concept_id,layer_id) DO UPDATE SET "
      "plain_text=excluded.plain_text,scene_document=excluded.scene_document,"
      "scene_version=excluded.scene_version,visible=excluded.visible,sort_key="
      "excluded.sort_key,text_x=excluded.text_x,text_y=excluded.text_y,"
      "text_centered=excluded.text_centered,editor_mode=excluded.editor_mode,"
      "revision=cells.revision+CASE WHEN cells.plain_text IS "
      "NOT excluded.plain_text OR cells.scene_document IS NOT excluded.scene_"
      "document THEN 1 ELSE 0 END";
  if (sqlite3_prepare_v2(db->handle, sql, -1, &s, NULL) != SQLITE_OK) {
    transaction = sqlite_error(db);
    goto fail;
  }
  sqlite3_bind_int64(s, 1, deck);
  sqlite3_bind_int64(s, 2, concept);
  sqlite3_bind_int64(s, 3, layer);
  if (text && *text)
    sqlite3_bind_text(s, 4, text, -1, SQLITE_TRANSIENT);
  else
    sqlite3_bind_null(s, 4);
  if (scene) {
    sqlite3_bind_blob64(s, 5, scene, scene_size, SQLITE_TRANSIENT);
    sqlite3_bind_int(s, 6, scene_version);
  } else {
    sqlite3_bind_null(s, 5);
    sqlite3_bind_null(s, 6);
  }
  sqlite3_bind_int(s, 7, cell->visible ? 1 : 0);
  sqlite3_bind_int(s, 8, cell->sort_key);
  sqlite3_bind_int(s, 9, cell->text_x);
  sqlite3_bind_int(s, 10, cell->text_y);
  sqlite3_bind_int(s, 11, cell->text_centered ? 1 : 0);
  static const char *editor_modes[] = {"text", "ink", "mixed"};
  sqlite3_bind_text(s, 12, editor_modes[cell->editor_mode], -1, SQLITE_STATIC);
  KcResult result = step_insert(db, s, NULL);
  s = NULL;
  if (result != KC_OK)
    goto fail;
  if (!content_changed)
    return exec_sql(db, "RELEASE put_cell");
  const char *invalidate =
      "DELETE FROM review_states AS state WHERE state.deck_id=?1 AND "
      "state.concept_id=?2 AND (state.output_layer_id=?3 OR EXISTS(SELECT 1 "
      "FROM profile_layers input WHERE input.profile_id=state.profile_id AND "
      "input.role='input' AND input.layer_id=?3))";
  if (sqlite3_prepare_v2(db->handle, invalidate, -1, &s, NULL) != SQLITE_OK) {
    result = sqlite_error(db);
    goto fail;
  }
  sqlite3_bind_int64(s, 1, deck);
  sqlite3_bind_int64(s, 2, concept);
  sqlite3_bind_int64(s, 3, layer);
  if (sqlite3_step(s) != SQLITE_DONE) {
    sqlite3_finalize(s);
    result = sqlite_error(db);
    goto fail;
  }
  sqlite3_finalize(s);
  return exec_sql(db, "RELEASE put_cell");
fail:
  if (s)
    sqlite3_finalize(s);
  exec_sql(db, "ROLLBACK TO put_cell");
  exec_sql(db, "RELEASE put_cell");
  return transaction != KC_OK ? transaction : result;
}

KcResult kc_db_set_cell_visible(KcDb *db, int64_t deck, int64_t concept,
                                int64_t layer, bool visible) {
  if (!db || !db->handle || deck <= 0 || concept <= 0 || layer <= 0)
    return KC_ERR_ARGUMENT;
  KcResult result = exec_sql(db, "SAVEPOINT cell_visibility");
  if (result != KC_OK)
    return result;
  sqlite3_stmt *statement = NULL;
  if (sqlite3_prepare_v2(
          db->handle,
          "UPDATE cells SET visible=?1 WHERE deck_id=?2 AND concept_id=?3 AND "
          "layer_id=?4",
          -1, &statement, NULL) != SQLITE_OK) {
    result = sqlite_error(db);
    goto fail;
  }
  sqlite3_bind_int(statement, 1, visible ? 1 : 0);
  sqlite3_bind_int64(statement, 2, deck);
  sqlite3_bind_int64(statement, 3, concept);
  sqlite3_bind_int64(statement, 4, layer);
  if (sqlite3_step(statement) != SQLITE_DONE) {
    result = sqlite_error(db);
    goto fail;
  }
  sqlite3_finalize(statement);
  statement = NULL;
  if (sqlite3_changes(db->handle) != 1) {
    result = KC_ERR_NOT_FOUND;
    goto fail;
  }
  if (sqlite3_prepare_v2(db->handle,
                         "SELECT count(*) FROM cells WHERE deck_id=?1 AND "
                         "concept_id=?2 AND visible=1",
                         -1, &statement, NULL) != SQLITE_OK) {
    result = sqlite_error(db);
    goto fail;
  }
  sqlite3_bind_int64(statement, 1, deck);
  sqlite3_bind_int64(statement, 2, concept);
  int count_result = sqlite3_step(statement);
  if (count_result != SQLITE_ROW) {
    result = sqlite_error(db);
    goto fail;
  }
  if (sqlite3_column_int(statement, 0) < 1) {
    result = KC_ERR_CONFLICT;
    set_error(db, "a card layout needs at least one visible layer");
    goto fail;
  }
  sqlite3_finalize(statement);
  return exec_sql(db, "RELEASE cell_visibility");
fail:
  if (statement)
    sqlite3_finalize(statement);
  exec_sql(db, "ROLLBACK TO cell_visibility");
  exec_sql(db, "RELEASE cell_visibility");
  return result;
}

KcResult kc_db_create_profile(KcDb *db, int64_t deck, const char *key,
                              const char *name, int sort, int64_t *id) {
  if (!db || !key || !*key || strlen(key) >= KC_KEY_CAP || !name || !*name ||
      strlen(name) >= KC_LABEL_CAP)
    return KC_ERR_ARGUMENT;
  sqlite3_stmt *s = NULL;
  if (sqlite3_prepare_v2(
          db->handle,
          "INSERT INTO study_profiles(deck_id,profile_key,name,sort_key) "
          "VALUES(?1,?2,?3,?4)",
          -1, &s, NULL) != SQLITE_OK)
    return sqlite_error(db);
  sqlite3_bind_int64(s, 1, deck);
  sqlite3_bind_text(s, 2, key, -1, SQLITE_TRANSIENT);
  sqlite3_bind_text(s, 3, name, -1, SQLITE_TRANSIENT);
  sqlite3_bind_int(s, 4, sort);
  return step_insert(db, s, id);
}

KcResult kc_db_add_profile_layer(KcDb *db, int64_t deck, int64_t profile,
                                 const char *role, int64_t layer, int sort) {
  if (!db || !role || (strcmp(role, "input") && strcmp(role, "output")))
    return KC_ERR_ARGUMENT;
  sqlite3_stmt *s = NULL;
  if (sqlite3_prepare_v2(db->handle,
                         "INSERT INTO "
                         "profile_layers(deck_id,profile_id,role,layer_id,sort_"
                         "key) VALUES(?1,?2,?3,?4,?5)",
                         -1, &s, NULL) != SQLITE_OK)
    return sqlite_error(db);
  sqlite3_bind_int64(s, 1, deck);
  sqlite3_bind_int64(s, 2, profile);
  sqlite3_bind_text(s, 3, role, -1, SQLITE_STATIC);
  sqlite3_bind_int64(s, 4, layer);
  sqlite3_bind_int(s, 5, sort);
  return step_insert(db, s, NULL);
}

KcResult kc_db_validate_profile(KcDb *db, int64_t profile) {
  sqlite3_stmt *s = NULL;
  if (sqlite3_prepare_v2(db->handle,
                         "SELECT sum(role='input'),sum(role='output') FROM "
                         "profile_layers WHERE profile_id=?1",
                         -1, &s, NULL) != SQLITE_OK)
    return sqlite_error(db);
  sqlite3_bind_int64(s, 1, profile);
  int rc = sqlite3_step(s);
  int inputs = rc == SQLITE_ROW ? sqlite3_column_int(s, 0) : 0;
  int outputs = rc == SQLITE_ROW ? sqlite3_column_int(s, 1) : 0;
  sqlite3_finalize(s);
  if (rc != SQLITE_ROW)
    return sqlite_error(db);
  if (inputs < 1 || outputs < 1) {
    set_error(db, "a study profile needs at least one input and one output");
    return KC_ERR_INVARIANT;
  }
  return KC_OK;
}

static bool contains_id(const int64_t *ids, size_t count, int64_t id) {
  for (size_t i = 0; i < count; i++)
    if (ids[i] == id)
      return true;
  return false;
}

KcResult kc_db_redefine_profile(KcDb *db, int64_t profile,
                                const int64_t *inputs, size_t ni,
                                const int64_t *outputs, size_t no) {
  if (!db || !db->handle || !inputs || !outputs || ni == 0 || no == 0)
    return KC_ERR_ARGUMENT;
  for (size_t i = 0; i < ni; i++) {
    for (size_t j = i + 1; j < ni; j++)
      if (inputs[i] == inputs[j])
        return KC_ERR_ARGUMENT;
    if (contains_id(outputs, no, inputs[i]))
      return KC_ERR_ARGUMENT;
  }
  for (size_t i = 0; i < no; i++)
    for (size_t j = i + 1; j < no; j++)
      if (outputs[i] == outputs[j])
        return KC_ERR_ARGUMENT;
  KcResult result = kc_db_begin(db);
  if (result != KC_OK)
    return result;
  sqlite3_stmt *s = NULL;
  int64_t deck = 0;
  if (sqlite3_prepare_v2(db->handle,
                         "SELECT deck_id FROM study_profiles WHERE "
                         "profile_id=?1 AND archived=0",
                         -1, &s, NULL) != SQLITE_OK)
    goto sql_fail;
  sqlite3_bind_int64(s, 1, profile);
  if (sqlite3_step(s) != SQLITE_ROW) {
    sqlite3_finalize(s);
    kc_db_rollback(db);
    return KC_ERR_NOT_FOUND;
  }
  deck = sqlite3_column_int64(s, 0);
  sqlite3_finalize(s);
  s = NULL;
  bool inputs_changed = false;
  if (sqlite3_prepare_v2(db->handle,
                         "SELECT layer_id FROM profile_layers WHERE "
                         "profile_id=?1 AND role='input'",
                         -1, &s, NULL) != SQLITE_OK)
    goto sql_fail;
  sqlite3_bind_int64(s, 1, profile);
  size_t old_inputs = 0;
  int rc;
  while ((rc = sqlite3_step(s)) == SQLITE_ROW) {
    old_inputs++;
    if (!contains_id(inputs, ni, sqlite3_column_int64(s, 0)))
      inputs_changed = true;
  }
  if (rc != SQLITE_DONE)
    goto sql_fail;
  sqlite3_finalize(s);
  s = NULL;
  if (old_inputs != ni)
    inputs_changed = true;
  if (inputs_changed) {
    if (sqlite3_prepare_v2(db->handle,
                           "DELETE FROM review_states WHERE profile_id=?1", -1,
                           &s, NULL) != SQLITE_OK)
      goto sql_fail;
    sqlite3_bind_int64(s, 1, profile);
    if (sqlite3_step(s) != SQLITE_DONE)
      goto sql_fail;
    sqlite3_finalize(s);
    s = NULL;
  }
  if (sqlite3_prepare_v2(db->handle,
                         "DELETE FROM profile_layers WHERE profile_id=?1", -1,
                         &s, NULL) != SQLITE_OK)
    goto sql_fail;
  sqlite3_bind_int64(s, 1, profile);
  if (sqlite3_step(s) != SQLITE_DONE)
    goto sql_fail;
  sqlite3_finalize(s);
  s = NULL;
  for (size_t role_index = 0; role_index < 2; role_index++) {
    const int64_t *ids = role_index ? outputs : inputs;
    size_t count = role_index ? no : ni;
    const char *role = role_index ? "output" : "input";
    for (size_t i = 0; i < count; i++) {
      result = kc_db_add_profile_layer(db, deck, profile, role, ids[i],
                                       (int)((i + 1) * 100));
      if (result != KC_OK)
        goto result_fail;
    }
  }
  if (!inputs_changed) {
    if (sqlite3_prepare_v2(
            db->handle,
            "DELETE FROM review_states AS state WHERE profile_id=?1 AND NOT "
            "EXISTS(SELECT 1 FROM profile_layers AS layer WHERE "
            "layer.profile_id=state.profile_id AND layer.role='output' AND "
            "layer.layer_id=state.output_layer_id)",
            -1, &s, NULL) != SQLITE_OK)
      goto sql_fail;
    sqlite3_bind_int64(s, 1, profile);
    if (sqlite3_step(s) != SQLITE_DONE)
      goto sql_fail;
    sqlite3_finalize(s);
    s = NULL;
  }
  if (sqlite3_prepare_v2(db->handle,
                         "UPDATE study_profiles SET "
                         "task_revision=task_revision+1 WHERE profile_id=?1",
                         -1, &s, NULL) != SQLITE_OK)
    goto sql_fail;
  sqlite3_bind_int64(s, 1, profile);
  if (sqlite3_step(s) != SQLITE_DONE)
    goto sql_fail;
  sqlite3_finalize(s);
  s = NULL;
  result = kc_db_validate_profile(db, profile);
  if (result != KC_OK)
    goto result_fail;
  result = kc_db_commit(db);
  if (result != KC_OK)
    kc_db_rollback(db);
  return result;
sql_fail:
  if (s)
    sqlite3_finalize(s);
  result = sqlite_error(db);
result_fail:
  kc_db_rollback(db);
  return result;
}

static void bind_state(sqlite3_stmt *s, int first, const KcReviewState *v) {
  sqlite3_bind_int64(s, first + 0, v->due_at_ms);
  sqlite3_bind_int64(s, first + 1, v->last_review_at_ms);
  sqlite3_bind_double(s, first + 2, v->stability_days);
  sqlite3_bind_double(s, first + 3, v->difficulty);
  sqlite3_bind_int(s, first + 4, v->reps);
  sqlite3_bind_int(s, first + 5, v->lapses);
  sqlite3_bind_int(s, first + 6, v->last_rating);
  sqlite3_bind_int(s, first + 7, v->scheduler_state);
  sqlite3_bind_int(s, first + 8, v->learning_step);
  sqlite3_bind_int64(s, first + 9, v->buried_until_ms);
  sqlite3_bind_int(s, first + 10, v->scheduler_version);
  sqlite3_bind_int64(s, first + 11, v->cell_revision);
}

static KcResult put_review_state(KcDb *db, const KcReviewKey *k,
                                 const KcReviewState *v) {
  const char *sql =
      "INSERT INTO "
      "review_states(deck_id,concept_id,profile_id,output_layer_id,due_at_ms,"
      "last_review_at_ms,stability_days,difficulty,reps,lapses,last_rating,"
      "scheduler_state,learning_step,buried_until_ms,scheduler_version,cell_"
      "revision) "
      "VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9,?10,?11,?12,?13,?14,?15,?16) ON "
      "CONFLICT(deck_id,concept_id,profile_id,output_layer_id) DO UPDATE SET "
      "due_at_ms=excluded.due_at_ms,last_review_at_ms=excluded.last_review_at_"
      "ms,stability_days=excluded.stability_days,difficulty=excluded."
      "difficulty,reps=excluded.reps,lapses=excluded.lapses,last_rating="
      "excluded.last_rating,scheduler_state=excluded.scheduler_state,learning_"
      "step=excluded.learning_step,buried_until_ms=excluded.buried_until_ms,"
      "scheduler_version=excluded.scheduler_version,cell_revision=excluded."
      "cell_revision";
  sqlite3_stmt *s = NULL;
  if (sqlite3_prepare_v2(db->handle, sql, -1, &s, NULL) != SQLITE_OK)
    return sqlite_error(db);
  sqlite3_bind_int64(s, 1, k->deck_id);
  sqlite3_bind_int64(s, 2, k->concept_id);
  sqlite3_bind_int64(s, 3, k->profile_id);
  sqlite3_bind_int64(s, 4, k->output_layer_id);
  bind_state(s, 5, v);
  return step_insert(db, s, NULL);
}

static KcResult next_operation_id(KcDb *db, int64_t *id) {
  sqlite3_stmt *s = NULL;
  if (sqlite3_prepare_v2(
          db->handle,
          "SELECT coalesce(max(operation_id),0)+1 FROM review_events", -1, &s,
          NULL) != SQLITE_OK)
    return sqlite_error(db);
  if (sqlite3_step(s) != SQLITE_ROW) {
    sqlite3_finalize(s);
    return sqlite_error(db);
  }
  *id = sqlite3_column_int64(s, 0);
  sqlite3_finalize(s);
  return KC_OK;
}

static KcResult unlock_profile_if_mastered(KcDb *db, int64_t profile) {
  const char *eligible =
      " FROM study_profiles p JOIN concepts c ON c.deck_id=p.deck_id AND "
      "c.status='active' AND c.band=p.unlocked_band JOIN profile_layers outp "
      "ON outp.profile_id=p.profile_id AND outp.role='output' JOIN cells outc "
      "ON outc.deck_id=c.deck_id AND outc.concept_id=c.concept_id AND "
      "outc.layer_id=outp.layer_id WHERE p.profile_id=?1 AND "
      "(outc.plain_text IS NOT NULL OR outc.scene_document IS NOT NULL) AND "
      "NOT EXISTS(SELECT 1 FROM profile_layers need WHERE "
      "need.profile_id=p.profile_id AND need.role='input' AND NOT EXISTS("
      "SELECT 1 FROM cells have WHERE have.deck_id=c.deck_id AND "
      "have.concept_id=c.concept_id AND have.layer_id=need.layer_id AND "
      "(have.plain_text IS NOT NULL OR have.scene_document IS NOT NULL)))";
  char total_sql[2048];
  char mastered_sql[2304];
  snprintf(total_sql, sizeof(total_sql), "SELECT count(*)%s", eligible);
  snprintf(mastered_sql, sizeof(mastered_sql),
           "SELECT count(*)%s AND EXISTS(SELECT 1 FROM review_states rs "
           "WHERE rs.deck_id=c.deck_id AND rs.concept_id=c.concept_id AND "
           "rs.profile_id=p.profile_id AND rs.output_layer_id=outp.layer_id "
           "AND rs.reps>=2 AND rs.stability_days>=3.0 AND rs.last_rating>=2)",
           eligible);
  int counts[2] = {0, 0};
  const char *queries[2] = {total_sql, mastered_sql};
  for (int i = 0; i < 2; ++i) {
    sqlite3_stmt *statement = NULL;
    if (sqlite3_prepare_v2(db->handle, queries[i], -1, &statement, NULL) !=
        SQLITE_OK)
      return sqlite_error(db);
    sqlite3_bind_int64(statement, 1, profile);
    if (sqlite3_step(statement) != SQLITE_ROW) {
      sqlite3_finalize(statement);
      return sqlite_error(db);
    }
    counts[i] = sqlite3_column_int(statement, 0);
    sqlite3_finalize(statement);
  }
  if (!counts[0] || counts[1] * 100 < counts[0] * 85)
    return KC_OK;
  sqlite3_stmt *update = NULL;
  const char *sql =
      "UPDATE study_profiles AS p SET unlocked_band=(SELECT min(c.band) FROM "
      "concepts c WHERE c.deck_id=p.deck_id AND c.status='active' AND "
      "c.band>p.unlocked_band) WHERE p.profile_id=?1 AND EXISTS(SELECT 1 FROM "
      "concepts next WHERE next.deck_id=p.deck_id AND next.status='active' "
      "AND next.band>p.unlocked_band)";
  if (sqlite3_prepare_v2(db->handle, sql, -1, &update, NULL) != SQLITE_OK)
    return sqlite_error(db);
  sqlite3_bind_int64(update, 1, profile);
  int rc = sqlite3_step(update);
  sqlite3_finalize(update);
  return rc == SQLITE_DONE ? KC_OK : sqlite_error(db);
}

static KcResult get_profile_band(KcDb *db, int64_t profile, int *band) {
  sqlite3_stmt *statement = NULL;
  if (sqlite3_prepare_v2(db->handle,
                         "SELECT unlocked_band FROM study_profiles WHERE "
                         "profile_id=?1",
                         -1, &statement, NULL) != SQLITE_OK)
    return sqlite_error(db);
  sqlite3_bind_int64(statement, 1, profile);
  if (sqlite3_step(statement) != SQLITE_ROW) {
    sqlite3_finalize(statement);
    return KC_ERR_NOT_FOUND;
  }
  *band = sqlite3_column_int(statement, 0);
  sqlite3_finalize(statement);
  return KC_OK;
}

KcResult kc_db_record_review(KcDb *db, int64_t at, int day, int duration,
                             const KcReviewTransition *t, size_t count,
                             int64_t *operation) {
  if (!db || !db->handle || !t || count == 0 || count > 128 || day < 19700101 ||
      duration < 0)
    return KC_ERR_ARGUMENT;
  KcResult result = kc_db_begin(db);
  if (result != KC_OK)
    return result;
  int64_t op = 0;
  result = next_operation_id(db, &op);
  if (result != KC_OK)
    goto fail;
  int before_band = 0;
  result = get_profile_band(db, t[0].key.profile_id, &before_band);
  if (result != KC_OK)
    goto fail;
  const char *event_sql =
      "INSERT INTO "
      "review_events(operation_id,sequence,deck_id,concept_id,profile_id,"
      "output_layer_id,event_kind,occurred_at_ms,study_day,rating,duration_ms,"
      "introduced,before_exists,before_due,before_last_review,before_stability,"
      "before_difficulty,before_reps,before_lapses,before_rating,before_state,"
      "before_step,before_buried,before_scheduler_version,before_cell_revision,"
      "after_due,after_last_review,after_stability,after_difficulty,after_reps,"
      "after_lapses,after_rating,after_state,after_step,after_buried,after_"
      "scheduler_version,after_cell_revision,task_revision,before_unlocked_"
      "band,after_unlocked_band) SELECT "
      "?1,?2,?3,?4,?5,?6,?7,?8,?9,?10,?11,?12,?13,?14,?15,?16,?17,?18,?19,?20,?"
      "21,?22,?23,?24,?25,?26,?27,?28,?29,?30,?31,?32,?33,?34,?35,?36,?37,task_"
      "revision,?38,?39 FROM study_profiles WHERE profile_id=?5 AND deck_id=?3";
  for (size_t i = 0; i < count; i++) {
    if (t[i].key.profile_id != t[0].key.profile_id ||
        t[i].key.deck_id != t[0].key.deck_id) {
      result = KC_ERR_INVARIANT;
      goto fail;
    }
    result = put_review_state(db, &t[i].key, &t[i].after);
    if (result != KC_OK)
      goto fail;
    sqlite3_stmt *s = NULL;
    if (sqlite3_prepare_v2(db->handle, event_sql, -1, &s, NULL) != SQLITE_OK) {
      result = sqlite_error(db);
      goto fail;
    }
    sqlite3_bind_int64(s, 1, op);
    sqlite3_bind_int(s, 2, (int)i);
    sqlite3_bind_int64(s, 3, t[i].key.deck_id);
    sqlite3_bind_int64(s, 4, t[i].key.concept_id);
    sqlite3_bind_int64(s, 5, t[i].key.profile_id);
    sqlite3_bind_int64(s, 6, t[i].key.output_layer_id);
    sqlite3_bind_text(s, 7, t[i].event_kind ? t[i].event_kind : "rating", -1,
                      SQLITE_TRANSIENT);
    sqlite3_bind_int64(s, 8, at);
    sqlite3_bind_int(s, 9, day);
    sqlite3_bind_int(s, 10, t[i].rating);
    sqlite3_bind_int(s, 11, duration);
    sqlite3_bind_int(s, 12, t[i].introduced ? 1 : 0);
    sqlite3_bind_int(s, 13, t[i].before_exists ? 1 : 0);
    if (t[i].before_exists)
      bind_state(s, 14, &t[i].before);
    else
      for (int p = 14; p <= 25; p++)
        sqlite3_bind_null(s, p);
    bind_state(s, 26, &t[i].after);
    sqlite3_bind_int(s, 38, before_band);
    sqlite3_bind_int(s, 39, before_band);
    int rc = sqlite3_step(s);
    sqlite3_finalize(s);
    if (rc != SQLITE_DONE) {
      result = sqlite_error(db);
      goto fail;
    }
  }
  result = unlock_profile_if_mastered(db, t[0].key.profile_id);
  if (result != KC_OK)
    goto fail;
  int after_band = before_band;
  result = get_profile_band(db, t[0].key.profile_id, &after_band);
  if (result != KC_OK)
    goto fail;
  sqlite3_stmt *band_event = NULL;
  if (sqlite3_prepare_v2(db->handle,
                         "UPDATE review_events SET after_unlocked_band=?1 "
                         "WHERE operation_id=?2",
                         -1, &band_event, NULL) != SQLITE_OK) {
    result = sqlite_error(db);
    goto fail;
  }
  sqlite3_bind_int(band_event, 1, after_band);
  sqlite3_bind_int64(band_event, 2, op);
  int band_rc = sqlite3_step(band_event);
  sqlite3_finalize(band_event);
  if (band_rc != SQLITE_DONE) {
    result = sqlite_error(db);
    goto fail;
  }
  result = kc_db_commit(db);
  if (result == KC_OK) {
    if (operation)
      *operation = op;
    return KC_OK;
  }
fail:
  kc_db_rollback(db);
  return result;
}

KcResult kc_db_undo_operation(KcDb *db, int64_t original, int64_t at) {
  if (!db || !db->handle || original <= 0)
    return KC_ERR_ARGUMENT;
  KcResult result = kc_db_begin(db);
  if (result != KC_OK)
    return result;
  sqlite3_stmt *s = NULL;
  if (sqlite3_prepare_v2(
          db->handle,
          "SELECT count(*) FROM review_events WHERE reverses_event_id IN "
          "(SELECT event_id FROM review_events WHERE operation_id=?1)",
          -1, &s, NULL) != SQLITE_OK)
    goto sql_fail;
  sqlite3_bind_int64(s, 1, original);
  if (sqlite3_step(s) != SQLITE_ROW)
    goto sql_fail;
  if (sqlite3_column_int(s, 0) > 0) {
    sqlite3_finalize(s);
    kc_db_rollback(db);
    return KC_OK;
  }
  sqlite3_finalize(s);
  s = NULL;
  int64_t undo_op = 0;
  result = next_operation_id(db, &undo_op);
  if (result != KC_OK)
    goto fail;
  const char *query =
      "SELECT "
      "event_id,deck_id,concept_id,profile_id,output_layer_id,study_day,before_"
      "exists,before_due,before_last_review,before_stability,before_difficulty,"
      "before_reps,before_lapses,before_rating,before_state,before_step,before_"
      "buried,before_scheduler_version,before_cell_revision,after_due,after_"
      "last_review,after_stability,after_difficulty,after_reps,after_lapses,"
      "after_rating,after_state,after_step,after_buried,after_scheduler_"
      "version,after_cell_revision,task_revision,before_unlocked_band,after_"
      "unlocked_band FROM review_events WHERE "
      "operation_id=?1 ORDER BY sequence DESC";
  if (sqlite3_prepare_v2(db->handle, query, -1, &s, NULL) != SQLITE_OK)
    goto sql_fail;
  sqlite3_bind_int64(s, 1, original);
  int sequence = 0, rc;
  int restore_band = -1;
  while ((rc = sqlite3_step(s)) == SQLITE_ROW) {
    int64_t event_id = sqlite3_column_int64(s, 0);
    KcReviewKey key = {sqlite3_column_int64(s, 1), sqlite3_column_int64(s, 2),
                       sqlite3_column_int64(s, 3), sqlite3_column_int64(s, 4)};
    bool existed = sqlite3_column_int(s, 6) != 0;
    KcReviewState before = {
        sqlite3_column_int64(s, 7),  sqlite3_column_int64(s, 8),
        sqlite3_column_double(s, 9), sqlite3_column_double(s, 10),
        sqlite3_column_int(s, 11),   sqlite3_column_int(s, 12),
        sqlite3_column_int(s, 13),   sqlite3_column_int(s, 14),
        sqlite3_column_int(s, 15),   sqlite3_column_int64(s, 16),
        sqlite3_column_int(s, 17),   sqlite3_column_int64(s, 18)};
    KcReviewState after = {
        sqlite3_column_int64(s, 19),  sqlite3_column_int64(s, 20),
        sqlite3_column_double(s, 21), sqlite3_column_double(s, 22),
        sqlite3_column_int(s, 23),    sqlite3_column_int(s, 24),
        sqlite3_column_int(s, 25),    sqlite3_column_int(s, 26),
        sqlite3_column_int(s, 27),    sqlite3_column_int64(s, 28),
        sqlite3_column_int(s, 29),    sqlite3_column_int64(s, 30)};
    if (restore_band < 0)
      restore_band = sqlite3_column_int(s, 32);
    if (existed) {
      result = put_review_state(db, &key, &before);
      if (result != KC_OK)
        goto loop_fail;
    } else {
      sqlite3_stmt *d = NULL;
      if (sqlite3_prepare_v2(
              db->handle,
              "DELETE FROM review_states WHERE deck_id=?1 AND concept_id=?2 "
              "AND profile_id=?3 AND output_layer_id=?4",
              -1, &d, NULL) != SQLITE_OK) {
        result = sqlite_error(db);
        goto loop_fail;
      }
      sqlite3_bind_int64(d, 1, key.deck_id);
      sqlite3_bind_int64(d, 2, key.concept_id);
      sqlite3_bind_int64(d, 3, key.profile_id);
      sqlite3_bind_int64(d, 4, key.output_layer_id);
      int drc = sqlite3_step(d);
      sqlite3_finalize(d);
      if (drc != SQLITE_DONE) {
        result = sqlite_error(db);
        goto loop_fail;
      }
    }
    sqlite3_stmt *e = NULL;
    const char *insert =
        "INSERT INTO "
        "review_events(operation_id,sequence,deck_id,concept_id,profile_id,"
        "output_layer_id,event_kind,occurred_at_ms,study_day,rating,duration_"
        "ms,introduced,before_exists,before_due,before_last_review,before_"
        "stability,before_difficulty,before_reps,before_lapses,before_rating,"
        "before_state,before_step,before_buried,before_scheduler_version,"
        "before_cell_revision,after_due,after_last_review,after_stability,"
        "after_difficulty,after_reps,after_lapses,after_rating,after_state,"
        "after_step,after_buried,after_scheduler_version,after_cell_revision,"
        "task_revision,before_unlocked_band,after_unlocked_band,reverses_"
        "event_id) "
        "VALUES(?1,?2,?3,?4,?5,?6,'undo',?7,?8,0,0,0,1,?9,?10,?11,?12,?13,?14,?"
        "15,?16,?17,?18,?19,?20,?21,?22,?23,?24,?25,?26,?27,?28,?29,?30,?31,?"
        "32,?33,?34,?35,?36)";
    if (sqlite3_prepare_v2(db->handle, insert, -1, &e, NULL) != SQLITE_OK) {
      result = sqlite_error(db);
      goto loop_fail;
    }
    sqlite3_bind_int64(e, 1, undo_op);
    sqlite3_bind_int(e, 2, sequence++);
    sqlite3_bind_int64(e, 3, key.deck_id);
    sqlite3_bind_int64(e, 4, key.concept_id);
    sqlite3_bind_int64(e, 5, key.profile_id);
    sqlite3_bind_int64(e, 6, key.output_layer_id);
    sqlite3_bind_int64(e, 7, at);
    sqlite3_bind_int(e, 8, sqlite3_column_int(s, 5));
    bind_state(e, 9, &after);
    bind_state(e, 21, &before);
    sqlite3_bind_int(e, 33, sqlite3_column_int(s, 31));
    sqlite3_bind_int(e, 34, sqlite3_column_int(s, 33));
    sqlite3_bind_int(e, 35, sqlite3_column_int(s, 32));
    sqlite3_bind_int64(e, 36, event_id);
    int erc = sqlite3_step(e);
    sqlite3_finalize(e);
    if (erc != SQLITE_DONE) {
      result = sqlite_error(db);
      goto loop_fail;
    }
  }
  if (rc != SQLITE_DONE) {
    result = sqlite_error(db);
    goto loop_fail;
  }
  sqlite3_finalize(s);
  s = NULL;
  if (sequence == 0) {
    kc_db_rollback(db);
    set_error(db, "operation not found");
    return KC_ERR_NOT_FOUND;
  }
  sqlite3_stmt *restore = NULL;
  if (sqlite3_prepare_v2(db->handle,
                         "UPDATE study_profiles SET unlocked_band=?1 WHERE "
                         "profile_id=(SELECT profile_id FROM review_events "
                         "WHERE operation_id=?2 LIMIT 1)",
                         -1, &restore, NULL) != SQLITE_OK) {
    result = sqlite_error(db);
    goto fail;
  }
  sqlite3_bind_int(restore, 1, restore_band);
  sqlite3_bind_int64(restore, 2, original);
  int restore_rc = sqlite3_step(restore);
  sqlite3_finalize(restore);
  if (restore_rc != SQLITE_DONE) {
    result = sqlite_error(db);
    goto fail;
  }
  result = kc_db_commit(db);
  if (result == KC_OK)
    return KC_OK;
  goto fail;
loop_fail:
  sqlite3_finalize(s);
  s = NULL;
  goto fail;
sql_fail:
  if (s)
    sqlite3_finalize(s);
  result = sqlite_error(db);
fail:
  kc_db_rollback(db);
  return result;
}

static void copy_column(sqlite3_stmt *s, int column, char *target,
                        size_t capacity) {
  const unsigned char *value = sqlite3_column_text(s, column);
  snprintf(target, capacity, "%s", value ? (const char *)value : "");
}

KcResult kc_db_list_decks(KcDb *db, int offset, KcDeckRow *rows,
                          size_t capacity, size_t *count) {
  if (!db || !rows || !count || offset < 0 || capacity == 0)
    return KC_ERR_ARGUMENT;
  *count = 0;
  sqlite3_stmt *s = NULL;
  if (sqlite3_prepare_v2(
          db->handle,
          "SELECT deck_id,deck_key,title FROM decks WHERE status='active' "
          "ORDER BY deck_id LIMIT ?1 OFFSET ?2",
          -1, &s, NULL) != SQLITE_OK)
    return sqlite_error(db);
  sqlite3_bind_int64(s, 1, (sqlite3_int64)capacity);
  sqlite3_bind_int(s, 2, offset);
  int rc;
  while ((rc = sqlite3_step(s)) == SQLITE_ROW) {
    if (*count >= capacity) {
      sqlite3_finalize(s);
      set_error(db, "deck page overflow");
      return KC_ERR_INVARIANT;
    }
    KcDeckRow *row = &rows[(*count)++];
    memset(row, 0, sizeof(*row));
    row->deck_id = sqlite3_column_int64(s, 0);
    copy_column(s, 1, row->deck_key, sizeof(row->deck_key));
    copy_column(s, 2, row->title, sizeof(row->title));
  }
  if (rc != SQLITE_DONE) {
    sqlite3_finalize(s);
    return sqlite_error(db);
  }
  sqlite3_finalize(s);
  return KC_OK;
}

static KcEditorMode editor_mode_value(const unsigned char *value) {
  if (value && !strcmp((const char *)value, "ink"))
    return KC_EDITOR_INK;
  if (value && !strcmp((const char *)value, "mixed"))
    return KC_EDITOR_MIXED;
  return KC_EDITOR_TEXT;
}

KcResult kc_db_list_layers(KcDb *db, int64_t deck, KcLayerRow *rows,
                           size_t capacity, size_t *count) {
  if (!db || !rows || !count || capacity == 0)
    return KC_ERR_ARGUMENT;
  *count = 0;
  sqlite3_stmt *s = NULL;
  if (sqlite3_prepare_v2(
          db->handle,
          "SELECT layer_id,layer_key,label,default_editor_mode,sort_key FROM layers "
          "WHERE deck_id=?1 AND archived=0 ORDER BY sort_key,layer_id LIMIT ?2",
          -1, &s, NULL) != SQLITE_OK)
    return sqlite_error(db);
  sqlite3_bind_int64(s, 1, deck);
  sqlite3_bind_int64(s, 2, (sqlite3_int64)capacity);
  int rc;
  while ((rc = sqlite3_step(s)) == SQLITE_ROW) {
    if (*count >= capacity) {
      sqlite3_finalize(s);
      set_error(db, "layer page overflow");
      return KC_ERR_INVARIANT;
    }
    KcLayerRow *row = &rows[(*count)++];
    memset(row, 0, sizeof(*row));
    row->layer_id = sqlite3_column_int64(s, 0);
    copy_column(s, 1, row->layer_key, sizeof(row->layer_key));
    copy_column(s, 2, row->label, sizeof(row->label));
    row->default_editor_mode = editor_mode_value(sqlite3_column_text(s, 3));
    row->sort_key = sqlite3_column_int(s, 4);
  }
  if (rc != SQLITE_DONE) {
    sqlite3_finalize(s);
    return sqlite_error(db);
  }
  sqlite3_finalize(s);
  return KC_OK;
}

KcResult kc_db_list_profiles(KcDb *db, int64_t deck, int offset,
                             KcProfileRow *rows, size_t capacity,
                             size_t *count) {
  if (!db || !rows || !count || capacity == 0 || offset < 0)
    return KC_ERR_ARGUMENT;
  *count = 0;
  sqlite3_stmt *s = NULL;
  if (sqlite3_prepare_v2(
          db->handle,
          "SELECT profile_id,profile_key,name,unlocked_band,task_revision "
          "FROM study_profiles WHERE deck_id=?1 "
          "AND enabled=1 AND archived=0 ORDER BY sort_key,profile_id LIMIT ?2 "
          "OFFSET ?3",
          -1, &s, NULL) != SQLITE_OK)
    return sqlite_error(db);
  sqlite3_bind_int64(s, 1, deck);
  sqlite3_bind_int64(s, 2, (sqlite3_int64)capacity);
  sqlite3_bind_int(s, 3, offset);
  int rc;
  while ((rc = sqlite3_step(s)) == SQLITE_ROW) {
    if (*count >= capacity) {
      sqlite3_finalize(s);
      set_error(db, "profile page overflow");
      return KC_ERR_INVARIANT;
    }
    KcProfileRow *row = &rows[(*count)++];
    memset(row, 0, sizeof(*row));
    row->profile_id = sqlite3_column_int64(s, 0);
    copy_column(s, 1, row->profile_key, sizeof(row->profile_key));
    copy_column(s, 2, row->name, sizeof(row->name));
    row->unlocked_band = sqlite3_column_int(s, 3);
    row->task_revision = sqlite3_column_int(s, 4);
  }
  if (rc != SQLITE_DONE) {
    sqlite3_finalize(s);
    return sqlite_error(db);
  }
  sqlite3_finalize(s);
  return KC_OK;
}

KcResult kc_db_list_concepts(KcDb *db, int64_t deck, int offset,
                             KcConceptRow *rows, size_t capacity,
                             size_t *count) {
  if (!db || !db->handle || deck <= 0 || offset < 0 || !rows || !capacity ||
      !count)
    return KC_ERR_ARGUMENT;
  *count = 0;
  sqlite3_stmt *statement = NULL;
  if (sqlite3_prepare_v2(
          db->handle,
          "SELECT concept_id,concept_key,canonical_key,band,layout_mode FROM "
          "concepts WHERE deck_id=?1 AND status='active' "
          "ORDER BY band,concept_id LIMIT ?2 OFFSET ?3",
          -1, &statement, NULL) != SQLITE_OK)
    return sqlite_error(db);
  sqlite3_bind_int64(statement, 1, deck);
  sqlite3_bind_int64(statement, 2, (sqlite3_int64)capacity);
  sqlite3_bind_int(statement, 3, offset);
  int rc;
  while ((rc = sqlite3_step(statement)) == SQLITE_ROW) {
    KcConceptRow *row = &rows[(*count)++];
    memset(row, 0, sizeof(*row));
    row->concept_id = sqlite3_column_int64(statement, 0);
    copy_column(statement, 1, row->concept_key, sizeof(row->concept_key));
    copy_column(statement, 2, row->canonical_key, sizeof(row->canonical_key));
    row->band = sqlite3_column_int(statement, 3);
    row->stacked =
        !strcmp((const char *)sqlite3_column_text(statement, 4), "stack");
  }
  if (rc != SQLITE_DONE) {
    sqlite3_finalize(statement);
    return sqlite_error(db);
  }
  sqlite3_finalize(statement);
  return KC_OK;
}

KcResult kc_db_search_concepts(KcDb *db, int64_t deck, const char *query,
                               int offset, KcConceptRow *rows,
                               size_t capacity, size_t *count) {
  if (!db || !db->handle || deck <= 0 || !query || !*query || offset < 0 ||
      !rows || !capacity || !count)
    return KC_ERR_ARGUMENT;
  *count = 0;
  sqlite3_stmt *statement = NULL;
  const char *sql =
      "SELECT c.concept_id,c.concept_key,c.canonical_key,c.band,c.layout_mode "
      "FROM concepts c WHERE c.deck_id=?1 AND c.status='active' AND "
      "(c.canonical_key LIKE '%'||?2||'%' OR EXISTS(SELECT 1 FROM cells cell "
      "WHERE cell.deck_id=c.deck_id AND cell.concept_id=c.concept_id AND "
      "cell.plain_text LIKE '%'||?2||'%')) ORDER BY c.concept_id LIMIT ?3 "
      "OFFSET ?4";
  if (sqlite3_prepare_v2(db->handle, sql, -1, &statement, NULL) != SQLITE_OK)
    return sqlite_error(db);
  sqlite3_bind_int64(statement, 1, deck);
  sqlite3_bind_text(statement, 2, query, -1, SQLITE_TRANSIENT);
  sqlite3_bind_int64(statement, 3, (sqlite3_int64)capacity);
  sqlite3_bind_int(statement, 4, offset);
  int rc;
  while ((rc = sqlite3_step(statement)) == SQLITE_ROW) {
    KcConceptRow *row = &rows[(*count)++];
    memset(row, 0, sizeof(*row));
    row->concept_id = sqlite3_column_int64(statement, 0);
    copy_column(statement, 1, row->concept_key, sizeof(row->concept_key));
    copy_column(statement, 2, row->canonical_key, sizeof(row->canonical_key));
    row->band = sqlite3_column_int(statement, 3);
    row->stacked =
        !strcmp((const char *)sqlite3_column_text(statement, 4), "stack");
  }
  if (rc != SQLITE_DONE) {
    sqlite3_finalize(statement);
    return sqlite_error(db);
  }
  sqlite3_finalize(statement);
  return KC_OK;
}

KcResult kc_db_list_profile_layers(KcDb *db, int64_t profile, const char *role,
                                   KcLayerRow *rows, size_t capacity,
                                   size_t *count) {
  if (!db || !role || !rows || !count || capacity == 0 ||
      (strcmp(role, "input") && strcmp(role, "output")))
    return KC_ERR_ARGUMENT;
  *count = 0;
  sqlite3_stmt *s = NULL;
  if (sqlite3_prepare_v2(
          db->handle,
          "SELECT l.layer_id,l.layer_key,l.label,l.default_editor_mode,pl.sort_key FROM "
          "profile_layers pl JOIN layers l ON l.deck_id=pl.deck_id AND "
          "l.layer_id=pl.layer_id WHERE pl.profile_id=?1 AND pl.role=?2 AND "
          "l.archived=0 ORDER BY pl.sort_key,l.layer_id LIMIT ?3",
          -1, &s, NULL) != SQLITE_OK)
    return sqlite_error(db);
  sqlite3_bind_int64(s, 1, profile);
  sqlite3_bind_text(s, 2, role, -1, SQLITE_STATIC);
  sqlite3_bind_int64(s, 3, (sqlite3_int64)capacity);
  int rc;
  while ((rc = sqlite3_step(s)) == SQLITE_ROW) {
    if (*count >= capacity) {
      sqlite3_finalize(s);
      set_error(db, "profile layer page overflow");
      return KC_ERR_INVARIANT;
    }
    KcLayerRow *row = &rows[(*count)++];
    memset(row, 0, sizeof(*row));
    row->layer_id = sqlite3_column_int64(s, 0);
    copy_column(s, 1, row->layer_key, sizeof(row->layer_key));
    copy_column(s, 2, row->label, sizeof(row->label));
    row->default_editor_mode = editor_mode_value(sqlite3_column_text(s, 3));
    row->sort_key = sqlite3_column_int(s, 4);
  }
  if (rc != SQLITE_DONE) {
    sqlite3_finalize(s);
    return sqlite_error(db);
  }
  sqlite3_finalize(s);
  return KC_OK;
}

KcResult kc_db_list_study_outputs(KcDb *db, int64_t profile, int64_t concept,
                                  int64_t now, bool include_new,
                                  KcQueuePolicy policy, KcLayerRow *rows,
                                  size_t capacity, size_t *count) {
  if (!db || !db->handle || profile <= 0 || concept <= 0 || !rows ||
      !capacity || !count ||
      (policy != KC_QUEUE_SCHEDULED && policy != KC_QUEUE_ALL_ELIGIBLE))
    return KC_ERR_ARGUMENT;
  *count = 0;
  sqlite3_stmt *s = NULL;
  const char *sql =
      "SELECT l.layer_id,l.layer_key,l.label,l.default_editor_mode,pl.sort_key FROM "
      "profile_layers pl JOIN layers l ON l.deck_id=pl.deck_id AND "
      "l.layer_id=pl.layer_id JOIN cells c ON c.deck_id=pl.deck_id AND "
      "c.concept_id=?2 AND c.layer_id=pl.layer_id LEFT JOIN review_states rs "
      "ON rs.deck_id=pl.deck_id AND rs.concept_id=c.concept_id AND "
      "rs.profile_id=pl.profile_id AND rs.output_layer_id=pl.layer_id WHERE "
      "pl.profile_id=?1 AND pl.role='output' AND (c.plain_text IS NOT NULL OR "
      "c.scene_document IS NOT NULL) AND (?6=1 OR ((rs.due_at_ms<=?3 AND "
      "rs.buried_until_ms<=?3) OR (?4=1 AND rs.concept_id IS NULL))) ORDER BY "
      "pl.sort_key,pl.layer_id LIMIT ?5";
  if (sqlite3_prepare_v2(db->handle, sql, -1, &s, NULL) != SQLITE_OK)
    return sqlite_error(db);
  sqlite3_bind_int64(s, 1, profile);
  sqlite3_bind_int64(s, 2, concept);
  sqlite3_bind_int64(s, 3, now);
  sqlite3_bind_int(s, 4, include_new ? 1 : 0);
  sqlite3_bind_int64(s, 5, (sqlite3_int64)capacity);
  sqlite3_bind_int(s, 6, policy == KC_QUEUE_ALL_ELIGIBLE ? 1 : 0);
  int rc;
  while ((rc = sqlite3_step(s)) == SQLITE_ROW) {
    KcLayerRow *row = &rows[(*count)++];
    memset(row, 0, sizeof(*row));
    row->layer_id = sqlite3_column_int64(s, 0);
    copy_column(s, 1, row->layer_key, sizeof(row->layer_key));
    copy_column(s, 2, row->label, sizeof(row->label));
    row->default_editor_mode = editor_mode_value(sqlite3_column_text(s, 3));
    row->sort_key = sqlite3_column_int(s, 4);
  }
  if (rc != SQLITE_DONE) {
    sqlite3_finalize(s);
    return sqlite_error(db);
  }
  sqlite3_finalize(s);
  return KC_OK;
}

KcResult kc_db_study_queue(KcDb *db, int64_t profile, int64_t now,
                           bool include_new, KcQueuePolicy policy, int limit,
                           KcConceptRow *rows, size_t capacity, size_t *count) {
  if (!db || !rows || !count || capacity == 0 || limit < 1)
    return KC_ERR_ARGUMENT;
  if (policy != KC_QUEUE_SCHEDULED && policy != KC_QUEUE_ALL_ELIGIBLE)
    return KC_ERR_ARGUMENT;
  *count = 0;
  if ((size_t)limit > capacity)
    limit = (int)capacity;
  const char *sql =
      "SELECT c.concept_id,c.concept_key,c.canonical_key,c.band,c.layout_mode,"
      " min(coalesce(rs.due_at_ms,0)) AS priority_due "
      "FROM study_profiles p JOIN concepts c ON c.deck_id=p.deck_id AND "
      "c.status='active' AND c.band<=p.unlocked_band "
      "JOIN profile_layers outp ON outp.profile_id=p.profile_id AND "
      "outp.role='output' "
      "JOIN cells outc ON outc.deck_id=c.deck_id AND "
      "outc.concept_id=c.concept_id AND outc.layer_id=outp.layer_id "
      "LEFT JOIN review_states rs ON rs.deck_id=c.deck_id AND "
      "rs.concept_id=c.concept_id AND rs.profile_id=p.profile_id AND "
      "rs.output_layer_id=outp.layer_id "
      "WHERE p.profile_id=?1 AND (outc.plain_text IS NOT NULL OR "
      "outc.scene_document IS NOT NULL) AND NOT EXISTS(SELECT 1 FROM "
      "profile_layers need WHERE need.profile_id=p.profile_id AND "
      "need.role='input' AND NOT EXISTS(SELECT 1 FROM cells "
      "have WHERE have.deck_id=c.deck_id AND have.concept_id=c.concept_id AND "
      "have.layer_id=need.layer_id AND (have.plain_text IS NOT NULL OR "
      "have.scene_document IS NOT NULL))) "
      "AND (?5=1 OR ((rs.due_at_ms<=?2 AND rs.buried_until_ms<=?2) OR "
      "(?3=1 AND rs.concept_id IS NULL))) "
      "GROUP BY c.concept_id ORDER BY "
      "(priority_due=0),priority_due,c.band,c.concept_id LIMIT ?4";
  sqlite3_stmt *s = NULL;
  if (sqlite3_prepare_v2(db->handle, sql, -1, &s, NULL) != SQLITE_OK)
    return sqlite_error(db);
  sqlite3_bind_int64(s, 1, profile);
  sqlite3_bind_int64(s, 2, now);
  sqlite3_bind_int(s, 3, include_new ? 1 : 0);
  sqlite3_bind_int(s, 4, limit);
  sqlite3_bind_int(s, 5, policy == KC_QUEUE_ALL_ELIGIBLE ? 1 : 0);
  int rc;
  while ((rc = sqlite3_step(s)) == SQLITE_ROW) {
    if (*count >= (size_t)limit) {
      sqlite3_finalize(s);
      set_error(db, "review queue overflow");
      return KC_ERR_INVARIANT;
    }
    KcConceptRow *row = &rows[(*count)++];
    memset(row, 0, sizeof(*row));
    row->concept_id = sqlite3_column_int64(s, 0);
    copy_column(s, 1, row->concept_key, sizeof(row->concept_key));
    copy_column(s, 2, row->canonical_key, sizeof(row->canonical_key));
    row->band = sqlite3_column_int(s, 3);
    row->stacked = !strcmp((const char *)sqlite3_column_text(s, 4), "stack");
  }
  if (rc != SQLITE_DONE) {
    sqlite3_finalize(s);
    return sqlite_error(db);
  }
  sqlite3_finalize(s);
  return KC_OK;
}

KcResult kc_db_get_cells(KcDb *db, int64_t concept, KcCellRow *rows,
                         size_t capacity, size_t *count) {
  if (!db || !rows || !count || capacity == 0)
    return KC_ERR_ARGUMENT;
  *count = 0;
  sqlite3_stmt *s = NULL;
  if (sqlite3_prepare_v2(
          db->handle,
          "SELECT l.layer_id,l.layer_key,l.label,c.plain_text,c.scene_document "
          "IS NOT NULL,c.visible,c.sort_key,c.revision,c.editor_mode,c.text_x,"
          "c.text_y,c.text_centered FROM cells c JOIN "
          "layers l ON l.deck_id=c.deck_id AND l.layer_id=c.layer_id WHERE "
          "c.concept_id=?1 ORDER BY c.sort_key,l.layer_id LIMIT ?2",
          -1, &s, NULL) != SQLITE_OK)
    return sqlite_error(db);
  sqlite3_bind_int64(s, 1, concept);
  sqlite3_bind_int64(s, 2, (sqlite3_int64)capacity);
  int rc;
  while ((rc = sqlite3_step(s)) == SQLITE_ROW) {
    if (*count >= capacity) {
      sqlite3_finalize(s);
      set_error(db, "cell page overflow");
      return KC_ERR_INVARIANT;
    }
    KcCellRow *row = &rows[(*count)++];
    memset(row, 0, sizeof(*row));
    row->layer_id = sqlite3_column_int64(s, 0);
    copy_column(s, 1, row->layer_key, sizeof(row->layer_key));
    copy_column(s, 2, row->label, sizeof(row->label));
    row->has_text = sqlite3_column_type(s, 3) != SQLITE_NULL;
    if (row->has_text)
      copy_column(s, 3, row->text, sizeof(row->text));
    row->has_scene = sqlite3_column_int(s, 4) != 0;
    row->visible = sqlite3_column_int(s, 5) != 0;
    row->sort_key = sqlite3_column_int(s, 6);
    row->revision = sqlite3_column_int64(s, 7);
    row->editor_mode = editor_mode_value(sqlite3_column_text(s, 8));
    row->text_x = sqlite3_column_int(s, 9);
    row->text_y = sqlite3_column_int(s, 10);
    row->text_centered = sqlite3_column_int(s, 11) != 0;
  }
  if (rc != SQLITE_DONE) {
    sqlite3_finalize(s);
    return sqlite_error(db);
  }
  sqlite3_finalize(s);
  return KC_OK;
}

KcResult kc_db_get_review_state(KcDb *db, KcReviewKey key, KcReviewState *state,
                                bool *exists) {
  if (!db || !state || !exists)
    return KC_ERR_ARGUMENT;
  *exists = false;
  memset(state, 0, sizeof(*state));
  sqlite3_stmt *s = NULL;
  if (sqlite3_prepare_v2(
          db->handle,
          "SELECT "
          "due_at_ms,last_review_at_ms,stability_days,difficulty,reps,lapses,"
          "last_rating,scheduler_state,learning_step,buried_until_ms,scheduler_"
          "version,cell_revision FROM review_states WHERE deck_id=?1 AND "
          "concept_id=?2 AND profile_id=?3 AND output_layer_id=?4",
          -1, &s, NULL) != SQLITE_OK)
    return sqlite_error(db);
  sqlite3_bind_int64(s, 1, key.deck_id);
  sqlite3_bind_int64(s, 2, key.concept_id);
  sqlite3_bind_int64(s, 3, key.profile_id);
  sqlite3_bind_int64(s, 4, key.output_layer_id);
  int rc = sqlite3_step(s);
  if (rc == SQLITE_ROW) {
    *exists = true;
    *state = (KcReviewState){
        sqlite3_column_int64(s, 0),  sqlite3_column_int64(s, 1),
        sqlite3_column_double(s, 2), sqlite3_column_double(s, 3),
        sqlite3_column_int(s, 4),    sqlite3_column_int(s, 5),
        sqlite3_column_int(s, 6),    sqlite3_column_int(s, 7),
        sqlite3_column_int(s, 8),    sqlite3_column_int64(s, 9),
        sqlite3_column_int(s, 10),   sqlite3_column_int64(s, 11)};
    sqlite3_finalize(s);
    return KC_OK;
  }
  sqlite3_finalize(s);
  return rc == SQLITE_DONE ? KC_OK : sqlite_error(db);
}

KcResult kc_db_read_cell(KcDb *db, int64_t deck_id, int64_t concept_id,
                         int64_t layer_id, char *text, size_t text_capacity,
                         void **scene, size_t *scene_size, bool *visible,
                         int *sort_key) {
  if (!db || !db->handle || !text || text_capacity == 0 || !scene ||
      !scene_size || !visible || !sort_key)
    return KC_ERR_ARGUMENT;
  *scene = NULL;
  *scene_size = 0;
  text[0] = '\0';
  sqlite3_stmt *statement = NULL;
  if (sqlite3_prepare_v2(
          db->handle,
          "SELECT plain_text,scene_document,visible,sort_key FROM cells WHERE "
          "deck_id=?1 AND concept_id=?2 AND layer_id=?3",
          -1, &statement, NULL) != SQLITE_OK)
    return sqlite_error(db);
  sqlite3_bind_int64(statement, 1, deck_id);
  sqlite3_bind_int64(statement, 2, concept_id);
  sqlite3_bind_int64(statement, 3, layer_id);
  int rc = sqlite3_step(statement);
  if (rc != SQLITE_ROW) {
    sqlite3_finalize(statement);
    return rc == SQLITE_DONE ? KC_ERR_NOT_FOUND : sqlite_error(db);
  }
  const unsigned char *stored_text = sqlite3_column_text(statement, 0);
  if (stored_text)
    snprintf(text, text_capacity, "%s", (const char *)stored_text);
  int bytes = sqlite3_column_bytes(statement, 1);
  if (bytes > 0) {
    void *copy = malloc((size_t)bytes);
    if (!copy) {
      sqlite3_finalize(statement);
      set_error(db, "out of memory reading cell scene");
      return KC_ERR_INVARIANT;
    }
    memcpy(copy, sqlite3_column_blob(statement, 1), (size_t)bytes);
    *scene = copy;
    *scene_size = (size_t)bytes;
  }
  *visible = sqlite3_column_int(statement, 2) != 0;
  *sort_key = sqlite3_column_int(statement, 3);
  sqlite3_finalize(statement);
  return KC_OK;
}
