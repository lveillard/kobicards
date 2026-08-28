#include "sqlite3.h"

#include <stdio.h>
#include <string.h>

#define CHECK(condition)                                                       \
  do {                                                                         \
    if (!(condition)) {                                                        \
      fprintf(stderr, "CHECK failed %s:%d: %s\n", __FILE__, __LINE__,          \
              #condition);                                                     \
      return 1;                                                                \
    }                                                                          \
  } while (0)

static int scalar(sqlite3 *db, const char *sql) {
  sqlite3_stmt *statement = NULL;
  if (sqlite3_prepare_v2(db, sql, -1, &statement, NULL) != SQLITE_OK)
    return -1;
  int value = sqlite3_step(statement) == SQLITE_ROW
                  ? sqlite3_column_int(statement, 0)
                  : -1;
  sqlite3_finalize(statement);
  return value;
}

int main(int argc, char **argv) {
  CHECK(argc == 2);
  sqlite3 *db = NULL;
  CHECK(sqlite3_open_v2(argv[1], &db, SQLITE_OPEN_READONLY, NULL) == SQLITE_OK);
  CHECK(scalar(db, "SELECT count(*) FROM decks") == 2);
  CHECK(scalar(db,
               "SELECT count(*) FROM concepts c JOIN decks d USING(deck_id) "
               "WHERE d.deck_key='languages'") == 500);
  CHECK(scalar(db,
               "SELECT count(*) FROM concepts c JOIN decks d USING(deck_id) "
               "WHERE d.deck_key='cell-biology'") == 20);
  CHECK(scalar(db,
               "SELECT count(*) FROM layers l JOIN decks d USING(deck_id) "
               "WHERE d.deck_key='languages' AND l.content_enabled=1") == 10);
  CHECK(scalar(db,
               "SELECT count(*) FROM layers l JOIN decks d USING(deck_id) "
               "WHERE d.deck_key='languages' AND l.content_enabled=0 AND "
               "l.parent_layer_id IS NULL") == 2);
  CHECK(scalar(db,
               "SELECT count(*) FROM layers child JOIN layers parent ON "
               "parent.deck_id=child.deck_id AND parent.layer_id=child.parent_layer_id "
               "JOIN decks d ON d.deck_id=child.deck_id WHERE "
               "d.deck_key='languages' AND child.content_enabled=1 AND "
               "parent.content_enabled=0") == 8);
  CHECK(scalar(db,
               "SELECT count(*) FROM study_profiles p JOIN decks d "
               "USING(deck_id) WHERE d.deck_key='languages'") == 4);
  CHECK(scalar(db,
               "SELECT count(*) FROM layers l JOIN decks d USING(deck_id) "
               "WHERE d.deck_key='cell-biology'") == 7);
  CHECK(scalar(db,
               "SELECT count(*) FROM study_profiles p JOIN decks d "
               "USING(deck_id) WHERE d.deck_key='cell-biology'") == 2);
  CHECK(scalar(db,
               "SELECT count(*) FROM concepts c JOIN decks d USING(deck_id) "
               "WHERE d.deck_key='cell-biology' AND c.layout_mode='stack'") ==
        2);
  CHECK(scalar(db,
               "SELECT count(*) FROM concepts WHERE concept_key='language-"
               "0001' AND canonical_key='I; me'") == 1);
  CHECK(scalar(db,
               "SELECT count(*) FROM cells c JOIN layers l "
               "ON l.deck_id=c.deck_id AND l.layer_id=c.layer_id "
               "WHERE l.layer_key='notes-jp' AND c.plain_text IS NOT NULL") ==
        500);
  CHECK(scalar(db,
               "SELECT count(*) FROM cells c JOIN layers l "
               "ON l.deck_id=c.deck_id AND l.layer_id=c.layer_id "
               "WHERE l.layer_key IN ('mnemonic-jp','mnemonic-gr') AND "
               "c.plain_text IS NULL") == 1000);
  CHECK(scalar(db,
               "SELECT count(*) FROM profile_layers pl JOIN study_profiles p "
               "ON p.deck_id=pl.deck_id AND p.profile_id=pl.profile_id "
               "JOIN layers l ON l.deck_id=pl.deck_id AND "
               "l.layer_id=pl.layer_id WHERE p.profile_key='romaji-es' AND "
               "pl.role='input' AND l.layer_key IN ('romaji','japanese')") ==
        2);
  CHECK(scalar(db,
               "SELECT count(*) FROM profile_layers pl JOIN study_profiles p "
               "ON p.deck_id=pl.deck_id AND p.profile_id=pl.profile_id "
               "JOIN layers l ON l.deck_id=pl.deck_id AND "
               "l.layer_id=pl.layer_id WHERE p.profile_key='romaji-es' AND "
               "pl.role='output' AND l.layer_key='spanish'") == 1);
  CHECK(scalar(db,
               "SELECT count(DISTINCT band) FROM concepts c JOIN decks d "
               "USING(deck_id) WHERE d.deck_key='languages'") == 5);
  CHECK(scalar(db,
               "SELECT count(*) FROM (SELECT canonical_key FROM concepts c "
               "JOIN decks d USING(deck_id) WHERE d.deck_key='languages' "
               "GROUP BY canonical_key HAVING count(*)>1)") > 0);
  CHECK(scalar(db, "SELECT count(*) FROM pragma_quick_check WHERE "
                   "quick_check='ok'") == 1);
  sqlite3_close(db);
  puts("kc_seed_test: ok");
  return 0;
}
