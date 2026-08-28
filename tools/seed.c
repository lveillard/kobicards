#include "kc_db.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <io.h>
#define unlink _unlink
#else
#include <unistd.h>
#endif

#define FIELD_CAP 16
#define LINE_CAP 16384

typedef struct {
  const char *key;
  const char *label;
  KcEditorMode default_editor_mode;
  int64_t id;
} LayerSeed;

static int split_tsv(char *line, char **fields, int capacity) {
  int count = 0;
  char *start = line;
  for (char *p = line;; ++p) {
    if (*p == '\t' || *p == '\r' || *p == '\n' || *p == '\0') {
      if (count >= capacity)
        return -1;
      fields[count++] = start;
      char ended = *p;
      *p = '\0';
      if (ended == '\0' || ended == '\r' || ended == '\n')
        break;
      start = p + 1;
    }
  }
  return count;
}

static int fail(KcDb *db, const char *context) {
  fprintf(stderr, "seed failed: %s: %s\n", context, kc_db_error(db));
  return 1;
}

static KcResult add_profile(KcDb *db, int64_t deck, const char *key,
                            const char *name, int sort, const int64_t *inputs,
                            size_t input_count, const int64_t *outputs,
                            size_t output_count) {
  int64_t profile = 0;
  KcResult result = kc_db_create_profile(db, deck, key, name, sort, &profile);
  if (result != KC_OK)
    return result;
  for (size_t i = 0; i < input_count; ++i) {
    result = kc_db_add_profile_layer(db, deck, profile, "input", inputs[i],
                                     (int)(100 * (i + 1)));
    if (result != KC_OK)
      return result;
  }
  for (size_t i = 0; i < output_count; ++i) {
    result = kc_db_add_profile_layer(db, deck, profile, "output", outputs[i],
                                     (int)(100 * (i + 1)));
    if (result != KC_OK)
      return result;
  }
  return kc_db_validate_profile(db, profile);
}

static int seed_languages(KcDb *db, const char *path) {
  LayerSeed layers[] = {
      {"japanese", "Kanji", KC_EDITOR_MIXED, 0},
      {"kana", "Kana", KC_EDITOR_MIXED, 0},
      {"romaji", "Romaji", KC_EDITOR_TEXT, 0},
      {"english", "English", KC_EDITOR_MIXED, 0},
      {"origin", "Origin", KC_EDITOR_MIXED, 0},
      {"notes-jp", "Notes", KC_EDITOR_MIXED, 0},
      {"spanish", "Spanish", KC_EDITOR_MIXED, 0},
      {"greek", "Meaning", KC_EDITOR_MIXED, 0},
      {"mnemonic-jp", "Mnemonic", KC_EDITOR_MIXED, 0},
      {"mnemonic-gr", "Mnemonic", KC_EDITOR_MIXED, 0},
  };
  int64_t deck = 0;
  KcResult result = kc_db_create_deck(db, "languages", "Languages", &deck);
  if (result != KC_OK)
    return fail(db, "create languages deck");
  int64_t japanese_group = 0, greek_group = 0;
  result = kc_db_create_layer(db, deck, "group-japanese", "Japanese", 0,
                              false, KC_EDITOR_TEXT, 100, &japanese_group);
  if (result == KC_OK)
    result = kc_db_create_layer(db, deck, "group-greek", "Greek", 0, false,
                                KC_EDITOR_TEXT, 900, &greek_group);
  if (result != KC_OK)
    return fail(db, "create language groups");
  for (size_t i = 0; i < sizeof(layers) / sizeof(layers[0]); ++i) {
    int64_t parent = (i == 0 || i == 1 || i == 2 || i == 4 || i == 5 ||
                      i == 8)
                         ? japanese_group
                     : (i == 7 || i == 9) ? greek_group
                                          : 0;
    result = kc_db_create_layer(db, deck, layers[i].key, layers[i].label,
                                parent, true, layers[i].default_editor_mode,
                                (int)((i + 1) * 100),
                                &layers[i].id);
    if (result != KC_OK)
      return fail(db, "create language layer");
  }
  int64_t one_input[2], outputs[3];
  one_input[0] = layers[0].id;
  outputs[0] = layers[3].id;
  if (add_profile(db, deck, "read-jp-en", "Japanese → English", 100, one_input,
                  1, outputs, 1) != KC_OK)
    return fail(db, "profile read-jp-en");
  one_input[0] = layers[3].id;
  outputs[0] = layers[0].id;
  if (add_profile(db, deck, "produce-en-jp", "English → Japanese", 200,
                  one_input, 1, outputs, 1) != KC_OK)
    return fail(db, "profile produce-en-jp");
  one_input[0] = layers[6].id;
  outputs[0] = layers[0].id;
  outputs[1] = layers[7].id;
  if (add_profile(db, deck, "spanish-jp-gr", "Spanish → Japanese + Greek", 300,
                  one_input, 1, outputs, 2) != KC_OK)
    return fail(db, "profile spanish-jp-gr");
  one_input[0] = layers[2].id;
  one_input[1] = layers[0].id;
  outputs[0] = layers[6].id;
  if (add_profile(db, deck, "romaji-es", "Romaji + Japanese → Spanish", 400,
                  one_input, 2, outputs, 1) != KC_OK)
    return fail(db, "profile romaji-es");

  FILE *file = fopen(path, "rb");
  if (!file) {
    fprintf(stderr, "cannot open %s: %s\n", path, strerror(errno));
    return 1;
  }
  char line[LINE_CAP];
  int count = 0;
  while (fgets(line, sizeof(line), file)) {
    if (line[0] == '#')
      continue;
    char *fields[FIELD_CAP] = {0};
    int field_count = split_tsv(line, fields, FIELD_CAP);
    if (field_count != 13) {
      fprintf(stderr, "invalid language row %d: %d fields\n", count + 1,
              field_count);
      fclose(file);
      return 1;
    }
    char *end = NULL;
    long source_id = strtol(fields[0], &end, 10);
    long band = strtol(fields[12], &end, 10);
    if (source_id <= 0 || band <= 0) {
      fprintf(stderr, "invalid language identity\n");
      fclose(file);
      return 1;
    }
    char concept_key[40];
    snprintf(concept_key, sizeof(concept_key), "language-%04ld", source_id);
    int64_t concept = 0;
    result = kc_db_create_concept(db, deck, concept_key, fields[5], fields[1],
                                  (int)band, &concept);
    if (result != KC_OK) {
      fclose(file);
      return fail(db, "create language concept");
    }
    const char *values[] = {fields[2],  fields[3], fields[4], fields[5],
                            fields[6],  fields[7], fields[8], fields[9],
                            fields[10], fields[11]};
    for (size_t i = 0; i < 10; ++i) {
      /* Personal mnemonic cells are intentionally present but empty. */
      result = kc_db_put_cell(
          db, deck, concept, layers[i].id,
          &(KcCellWrite){.plain_text = values[i],
                         .visible = true,
                         .sort_key = (int)((i + 1) * 100),
                         .text_x = 500,
                         .text_y = 400,
                         .text_centered = true,
                         .editor_mode = layers[i].default_editor_mode});
      if (result != KC_OK) {
        fclose(file);
        return fail(db, "create language cell");
      }
    }
    count++;
  }
  fclose(file);
  if (count != 500) {
    fprintf(stderr, "expected 500 language concepts, got %d\n", count);
    return 1;
  }
  return 0;
}

static int seed_biology(KcDb *db, const char *path) {
  LayerSeed layers[] = {
      {"structure", "Structure", KC_EDITOR_TEXT, 0},
      {"location", "Location", KC_EDITOR_TEXT, 0},
      {"function", "Function", KC_EDITOR_TEXT, 0},
      {"mechanism", "Mechanism", KC_EDITOR_MIXED, 0},
      {"clue", "How to distinguish it", KC_EDITOR_TEXT, 0},
      {"sketch", "Sketch", KC_EDITOR_INK, 0},
      {"connection", "Connection", KC_EDITOR_MIXED, 0},
  };
  int64_t deck = 0;
  if (kc_db_create_deck(db, "cell-biology", "Cell biology", &deck) != KC_OK)
    return fail(db, "create biology deck");
  for (size_t i = 0; i < 7; ++i)
    if (kc_db_create_layer(db, deck, layers[i].key, layers[i].label,
                           0, true, layers[i].default_editor_mode,
                           (int)((i + 1) * 100),
                           &layers[i].id) != KC_OK)
      return fail(db, "create biology layer");
  int64_t inputs[] = {layers[0].id, layers[1].id};
  int64_t outputs[] = {layers[2].id, layers[3].id};
  if (add_profile(db, deck, "explain", "Structure → function", 100, inputs, 2,
                  outputs, 2) != KC_OK)
    return fail(db, "profile explain");
  int64_t identify_inputs[] = {layers[2].id, layers[4].id};
  int64_t identify_outputs[] = {layers[0].id, layers[1].id};
  if (add_profile(db, deck, "identify", "Function → structure", 200,
                  identify_inputs, 2, identify_outputs, 2) != KC_OK)
    return fail(db, "profile identify");

  FILE *file = fopen(path, "rb");
  if (!file) {
    fprintf(stderr, "cannot open %s\n", path);
    return 1;
  }
  int64_t concepts[128] = {0};
  char line[LINE_CAP];
  int count = 0;
  while (fgets(line, sizeof(line), file)) {
    if (line[0] == '#')
      continue;
    char *fields[FIELD_CAP] = {0};
    int n = split_tsv(line, fields, FIELD_CAP);
    if (n < 4) {
      fclose(file);
      fprintf(stderr, "invalid biology row\n");
      return 1;
    }
    int source_id = atoi(fields[1]);
    if (source_id < 1 || source_id >= 128) {
      fclose(file);
      return 1;
    }
    if (!strcmp(fields[0], "concept")) {
      char key[40];
      snprintf(key, sizeof(key), "biology-%04d", source_id);
      if (kc_db_create_concept(db, deck, key, fields[3], fields[2], 1,
                               &concepts[source_id]) != KC_OK) {
        fclose(file);
        return fail(db, "create biology concept");
      }
      if (source_id == 1 || source_id == 14)
        kc_db_set_concept_layout(db, deck, concepts[source_id], "stack");
      count++;
    } else if (!strcmp(fields[0], "cell")) {
      int layer = -1;
      for (int i = 0; i < 7; ++i)
        if (!strcmp(fields[2], layers[i].key))
          layer = i;
      if (!concepts[source_id] || layer < 0) {
        fclose(file);
        fprintf(stderr, "biology cell before concept\n");
        return 1;
      }
      if (kc_db_put_cell(
              db, deck, concepts[source_id], layers[layer].id,
              &(KcCellWrite){.plain_text = fields[3],
                             .visible = true,
                             .sort_key = (layer + 1) * 100,
                             .text_x = 500,
                             .text_y = 400,
                             .text_centered = true,
                             .editor_mode =
                                 layers[layer].default_editor_mode}) != KC_OK) {
        fclose(file);
        return fail(db, "create biology cell");
      }
    } else {
      fclose(file);
      fprintf(stderr, "unknown biology record\n");
      return 1;
    }
  }
  fclose(file);
  if (count != 20) {
    fprintf(stderr, "expected 20 biology concepts, got %d\n", count);
    return 1;
  }
  return 0;
}

int main(int argc, char **argv) {
  if (argc != 4) {
    fprintf(stderr,
            "usage: %s OUTPUT.db japanese_starter.tsv biology_cell_demo.tsv\n",
            argv[0]);
    return 2;
  }
  size_t output_length = strlen(argv[1]);
  bool sqlite_suffix = output_length >= 7 &&
                       strcmp(argv[1] + output_length - 7, ".sqlite") == 0;
  bool db_suffix = output_length >= 3 &&
                   strcmp(argv[1] + output_length - 3, ".db") == 0;
  if (!sqlite_suffix && !db_suffix) {
    fprintf(stderr, "refusing output path without .sqlite or .db suffix: %s\n",
            argv[1]);
    return 2;
  }
  unlink(argv[1]);
  KcDb db;
  if (kc_db_open(&db, argv[1], true) != KC_OK)
    return fail(&db, "open");
  if (kc_db_create_schema(&db) != KC_OK)
    return fail(&db, "schema");
  if (kc_db_begin(&db) != KC_OK)
    return fail(&db, "begin seed");
  if (seed_languages(&db, argv[2]) || seed_biology(&db, argv[3])) {
    kc_db_rollback(&db);
    kc_db_close(&db);
    unlink(argv[1]);
    return 1;
  }
  if (kc_db_commit(&db) != KC_OK)
    return fail(&db, "commit seed");
  if (kc_db_check(&db, true) != KC_OK)
    return fail(&db, "validate seed");
  if (kc_db_optimize(&db) != KC_OK)
    return fail(&db, "optimize seed");
  kc_db_close(&db);
  puts("kobicards seed: 500 languages + 20 biology");
  return 0;
}
