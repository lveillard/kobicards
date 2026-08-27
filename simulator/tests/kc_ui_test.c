#include "kc_panel.h"
#include "kc_ui.h"

#include <stdio.h>

#define CHECK(condition)                                                       \
  do {                                                                         \
    if (!(condition)) {                                                        \
      fprintf(stderr, "CHECK failed %s:%d: %s\n", __FILE__, __LINE__,          \
              #condition);                                                     \
      return 1;                                                                \
    }                                                                          \
  } while (0)

int main(int argc, char **argv) {
  if (argc != 3) {
    fprintf(stderr, "font paths required\n");
    return 2;
  }
  KcDb db;
  CHECK(kc_db_open(&db, ":memory:", true) == KC_OK);
  CHECK(kc_db_create_schema(&db) == KC_OK);
  int64_t deck, front, back, concept, profile;
  CHECK(kc_db_create_deck(&db, "demo", "Demo", &deck) == KC_OK);
  CHECK(kc_db_create_layer(&db, deck, "front", "Question", KC_LAYER_TEXT, 100,
                           &front) == KC_OK);
  CHECK(kc_db_create_layer(&db, deck, "back", "Answer", KC_LAYER_TEXT, 200,
                           &back) == KC_OK);
  CHECK(kc_db_create_concept(&db, deck, "one", "one", "concept", 1, &concept) ==
        KC_OK);
  CHECK(kc_db_put_cell(&db, deck, concept, front, "日本語", NULL, 0, 0, true,
                       100) == KC_OK);
  CHECK(kc_db_put_cell(&db, deck, concept, back, "ελληνικά", NULL, 0, 0, true,
                       200) == KC_OK);
  CHECK(kc_db_create_profile(&db, deck, "forward", "Japanese → Greek", 100,
                             &profile) == KC_OK);
  CHECK(kc_db_add_profile_layer(&db, deck, profile, "input", front, 100) ==
        KC_OK);
  CHECK(kc_db_add_profile_layer(&db, deck, profile, "output", back, 100) ==
        KC_OK);
  KcFonts fonts;
  CHECK(kc_fonts_load(&fonts, argv[1], argv[2]));
  KcPanel panel;
  CHECK(kc_panel_init(&panel, KC_SCREEN_WIDTH, KC_SCREEN_HEIGHT));
  KcApp app;
  CHECK(kc_app_open(&app, &db) == KC_OK);
  KcUiFrame frame;
  kc_panel_begin_event(&panel);
  CHECK(kc_ui_render(&app, panel.desired, KC_SCREEN_WIDTH, &fonts, &frame));
  CHECK(kc_panel_present(&panel, &frame.refresh));
  CHECK(kc_panel_end_event(&panel));
  const KcControl *control = kc_ui_hit_test(&frame, 100, 260);
  CHECK(control && control->action == KC_ACTION_SELECT_DECK);
  CHECK(kc_ui_activate(&app, control, 1000, 20260827) == KC_OK);
  CHECK(app.screen == KC_SCREEN_DECK_HOME);
  kc_panel_begin_event(&panel);
  CHECK(kc_ui_render(&app, panel.desired, KC_SCREEN_WIDTH, &fonts, &frame));
  CHECK(kc_panel_present(&panel, &frame.refresh));
  CHECK(kc_panel_end_event(&panel));
  control = kc_ui_hit_test(&frame, 200, 330);
  CHECK(control && control->action == KC_ACTION_OPEN_STUDY);
  CHECK(kc_ui_activate(&app, control, 1050, 20260827) == KC_OK);
  kc_panel_begin_event(&panel);
  CHECK(kc_ui_render(&app, panel.desired, KC_SCREEN_WIDTH, &fonts, &frame));
  CHECK(kc_panel_present(&panel, &frame.refresh));
  CHECK(kc_panel_end_event(&panel));
  control = kc_ui_hit_test(&frame, 100, 220);
  CHECK(control && control->action == KC_ACTION_SELECT_PROFILE);
  CHECK(kc_ui_activate(&app, control, 1100, 20260827) == KC_OK);
  kc_panel_begin_event(&panel);
  CHECK(kc_ui_render(&app, panel.desired, KC_SCREEN_WIDTH, &fonts, &frame));
  CHECK(kc_panel_present(&panel, &frame.refresh));
  CHECK(kc_panel_end_event(&panel));
  control = kc_ui_hit_test(&frame, 500, 1500);
  CHECK(control && control->action == KC_ACTION_START_REVIEW);
  CHECK(kc_ui_activate(&app, control, 1200, 20260827) == KC_OK);
  kc_panel_begin_event(&panel);
  CHECK(kc_ui_render(&app, panel.desired, KC_SCREEN_WIDTH, &fonts, &frame));
  CHECK(kc_panel_present(&panel, &frame.refresh));
  CHECK(kc_panel_end_event(&panel));
  KcPointerEvent down = {KC_POINTER_DOWN, KC_POINTER_PEN, 100, 1000, 30000,
                         1300};
  KcRect dirty;
  kc_panel_begin_event(&panel);
  CHECK(kc_app_handle_attempt_pointer(&app, &down, &dirty));
  CHECK(kc_ui_render_live_ink(&app, panel.desired, KC_SCREEN_WIDTH, &dirty));
  KcRefreshRequest preview = {dirty, KC_REFRESH_FAST_MONO, false, false};
  CHECK(kc_panel_present(&panel, &preview));
  CHECK(kc_panel_end_event(&panel));

  kc_app_exit_session(&app);
  kc_app_back(&app);
  CHECK(app.screen == KC_SCREEN_PROFILES);
  CHECK(kc_app_begin_create(&app, KC_CREATE_PROFILE) == KC_OK);
  kc_panel_begin_event(&panel);
  CHECK(kc_ui_render(&app, panel.desired, KC_SCREEN_WIDTH, &fonts, &frame));
  CHECK(kc_panel_present(&panel, &frame.refresh));
  CHECK(kc_panel_end_event(&panel));
  control = kc_ui_hit_test(&frame, 1100, 60);
  CHECK(control && control->action == KC_ACTION_SUBMIT_NAME);
  CHECK(kc_app_editor_insert_text(&app, "Custom"));
  CHECK(kc_app_submit_name(&app, 1400) == KC_OK);
  kc_panel_begin_event(&panel);
  CHECK(kc_ui_render(&app, panel.desired, KC_SCREEN_WIDTH, &fonts, &frame));
  CHECK(kc_panel_present(&panel, &frame.refresh));
  CHECK(kc_panel_end_event(&panel));
  control = kc_ui_hit_test(&frame, 700, 250);
  CHECK(control && control->action == KC_ACTION_TOGGLE_PROFILE_INPUT);
  kc_panel_destroy(&panel);
  kc_app_close(&app);
  kc_fonts_destroy(&fonts);
  kc_db_close(&db);
  puts("kc_ui_test: ok");
  return 0;
}
