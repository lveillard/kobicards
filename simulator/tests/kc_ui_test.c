#include "kc_panel.h"
#include "kc_ui.h"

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

static const KcControl *control_by_id(const KcUiFrame *frame, const char *id) {
  if (!frame || !id)
    return NULL;
  for (size_t i = 0; i < frame->control_count; ++i) {
    if (strcmp(frame->controls[i].id, id) == 0)
      return &frame->controls[i];
  }
  return NULL;
}

static KcResult put_text(KcDb *db, int64_t deck, int64_t concept,
                         int64_t layer, const char *value, int sort_key) {
  KcCellWrite cell = {.plain_text = value,
                      .visible = true,
                      .sort_key = sort_key,
                      .text_x = 500,
                      .text_y = 400,
                      .text_centered = true,
                      .editor_mode = KC_EDITOR_TEXT};
  return kc_db_put_cell(db, deck, concept, layer, &cell);
}

int main(int argc, char **argv) {
  if (argc != 3) {
    fprintf(stderr, "font paths required\n");
    return 2;
  }
  KcDb db;
  CHECK(kc_db_open(&db, ":memory:", true) == KC_OK);
  CHECK(kc_db_create_schema(&db) == KC_OK);
  int64_t deck, front, back, concept, second_concept, profile;
  CHECK(kc_db_create_deck(&db, "demo", "Demo", &deck) == KC_OK);
  CHECK(kc_db_create_layer(&db, deck, "front", "Question", 0, true,
                           KC_EDITOR_TEXT, 100,
                           &front) == KC_OK);
  CHECK(kc_db_create_layer(&db, deck, "back", "Answer", 0, true,
                           KC_EDITOR_TEXT, 200,
                           &back) == KC_OK);
  int64_t group, child;
  CHECK(kc_db_create_layer(&db, deck, "details", "Details", 0, false,
                           KC_EDITOR_TEXT, 250, &group) == KC_OK);
  CHECK(kc_db_create_layer(&db, deck, "details-notes", "Notes", group, true,
                           KC_EDITOR_MIXED, 260, &child) == KC_OK);
  CHECK(kc_db_create_concept(&db, deck, "one", "one", "concept", 1, &concept) ==
        KC_OK);
  CHECK(put_text(&db, deck, concept, front, "日本語", 100) == KC_OK);
  CHECK(put_text(&db, deck, concept, back, "ελληνικά", 200) == KC_OK);
  for (int i = 0; i < 7; ++i) {
    char key[24], label[32], value[48];
    int64_t layer;
    snprintf(key, sizeof(key), "extra-%d", i);
    snprintf(label, sizeof(label), "Extra layer %d", i + 1);
    snprintf(value, sizeof(value), "Extra value %d", i + 1);
    CHECK(kc_db_create_layer(&db, deck, key, label, 0, true, KC_EDITOR_MIXED,
                             300 + i * 100, &layer) == KC_OK);
    CHECK(put_text(&db, deck, concept, layer, value, 300 + i * 100) == KC_OK);
  }
  CHECK(kc_db_create_concept(&db, deck, "two", "two", "concept", 1,
                             &second_concept) == KC_OK);
  CHECK(put_text(&db, deck, second_concept, front, "二", 100) == KC_OK);
  CHECK(put_text(&db, deck, second_concept, back, "δύο", 200) == KC_OK);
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
  const KcControl *control = control_by_id(&frame, "deck.demo");
  CHECK(control && control->action == KC_ACTION_SELECT_DECK);
  KcPressTracker press = {0};
  int control_x = control->rect.x + control->rect.width / 2;
  int control_y = control->rect.y + control->rect.height / 2;
  kc_ui_press_begin(&frame, control_x, control_y, &press);
  CHECK(!kc_ui_press_end(&frame, control_x + 80, control_y, &press));
  kc_ui_press_begin(&frame, control_x, control_y, &press);
  const KcControl *captured =
      kc_ui_press_end(&frame, control_x, control_y, &press);
  CHECK(captured && captured->action == KC_ACTION_SELECT_DECK);
  CHECK(kc_ui_activate(&app, control, 1000, 20260827) == KC_OK);
  CHECK(app.screen == KC_SCREEN_DECK_HOME);
  kc_panel_begin_event(&panel);
  CHECK(kc_ui_render(&app, panel.desired, KC_SCREEN_WIDTH, &fonts, &frame));
  CHECK(kc_panel_present(&panel, &frame.refresh));
  CHECK(kc_panel_end_event(&panel));
  control = control_by_id(&frame, "deck.settings");
  CHECK(control && control->action == KC_ACTION_OPEN_DECK_SETTINGS);
  CHECK(kc_ui_activate(&app, control, 1025, 20260827) == KC_OK);
  CHECK(app.screen == KC_SCREEN_DECK_SETTINGS && app.deck_layer_count == 11);
  kc_panel_begin_event(&panel);
  CHECK(kc_ui_render(&app, panel.desired, KC_SCREEN_WIDTH, &fonts, &frame));
  CHECK(kc_panel_present(&panel, &frame.refresh));
  CHECK(kc_panel_end_event(&panel));
  control = control_by_id(&frame, "deck.layer.add-child.2");
  CHECK(control && control->action == KC_ACTION_ADD_SUBLAYER &&
        control->value == group);
  CHECK(control_by_id(&frame, "deck.group.add"));
  CHECK(control_by_id(&frame, "deck.layer.add"));
  control = control_by_id(&frame, "deck.layers.next");
  CHECK(control && kc_ui_activate(&app, control, 1026, 20260827) == KC_OK &&
        app.deck_layer_offset == 9);
  kc_panel_begin_event(&panel);
  CHECK(kc_ui_render(&app, panel.desired, KC_SCREEN_WIDTH, &fonts, &frame));
  CHECK(kc_panel_present(&panel, &frame.refresh));
  CHECK(kc_panel_end_event(&panel));
  CHECK(control_by_id(&frame, "deck.layer.default-mode.9"));
  KcRefreshRequest transition =
      kc_ui_refresh_after(&app, KC_SCREEN_DECK_HOME, KC_ACTION_OPEN_DECK_SETTINGS);
  CHECK(transition.mode == KC_REFRESH_PARTIAL && transition.flash &&
        transition.wait);
  kc_app_back(&app);
  kc_panel_begin_event(&panel);
  CHECK(kc_ui_render(&app, panel.desired, KC_SCREEN_WIDTH, &fonts, &frame));
  CHECK(kc_panel_present(&panel, &frame.refresh));
  CHECK(kc_panel_end_event(&panel));
  control = control_by_id(&frame, "deck.study");
  CHECK(control && control->action == KC_ACTION_OPEN_STUDY);
  CHECK(kc_ui_activate(&app, control, 1050, 20260827) == KC_OK);
  kc_panel_begin_event(&panel);
  CHECK(kc_ui_render(&app, panel.desired, KC_SCREEN_WIDTH, &fonts, &frame));
  CHECK(kc_panel_present(&panel, &frame.refresh));
  CHECK(kc_panel_end_event(&panel));
  control = control_by_id(&frame, "profile.forward");
  CHECK(control && control->action == KC_ACTION_SELECT_PROFILE);
  CHECK(kc_ui_activate(&app, control, 1100, 20260827) == KC_OK);
  kc_panel_begin_event(&panel);
  CHECK(kc_ui_render(&app, panel.desired, KC_SCREEN_WIDTH, &fonts, &frame));
  CHECK(kc_panel_present(&panel, &frame.refresh));
  CHECK(kc_panel_end_event(&panel));
  control = control_by_id(&frame, "session.start");
  CHECK(control && control->action == KC_ACTION_START_REVIEW);
  control = control_by_id(&frame, "session.mode.practice");
  CHECK(control && control->action == KC_ACTION_SET_SESSION_MODE);
  CHECK(kc_ui_activate(&app, control, 1120, 20260827) == KC_OK &&
        app.session_mode == KC_SESSION_PRACTICE);
  KcRefreshRequest setup_refresh = kc_ui_refresh_after(
      &app, KC_SCREEN_SESSION_SETUP, KC_ACTION_SET_SESSION_MODE);
  CHECK(setup_refresh.region.y == 132 &&
        setup_refresh.region.height == KC_SCREEN_HEIGHT - 132);
  control = control_by_id(&frame, "session.less");
  CHECK(control && kc_ui_activate(&app, control, 1130, 20260827) == KC_OK &&
        app.session_limit == 15);
  control = control_by_id(&frame, "session.new");
  CHECK(control && kc_ui_activate(&app, control, 1140, 20260827) == KC_OK &&
        !app.include_new);
  control = control_by_id(&frame, "session.shuffle");
  CHECK(control && kc_ui_activate(&app, control, 1150, 20260827) == KC_OK &&
        !app.shuffle);
  kc_panel_begin_event(&panel);
  CHECK(kc_ui_render(&app, panel.desired, KC_SCREEN_WIDTH, &fonts, &frame));
  CHECK(kc_panel_present(&panel, &setup_refresh));
  CHECK(kc_panel_end_event(&panel));
  control = control_by_id(&frame, "session.mode.review");
  CHECK(control && kc_ui_activate(&app, control, 1160, 20260827) == KC_OK &&
        app.session_mode == KC_SESSION_REVIEW);
  control = control_by_id(&frame, "session.new");
  CHECK(control && kc_ui_activate(&app, control, 1170, 20260827) == KC_OK &&
        app.include_new);
  control = control_by_id(&frame, "session.shuffle");
  CHECK(control && kc_ui_activate(&app, control, 1180, 20260827) == KC_OK &&
        app.shuffle);
  control = control_by_id(&frame, "session.start");
  CHECK(control && !control_by_id(&frame, "session.mode.exam.selected"));
  CHECK(kc_ui_activate(&app, control, 1200, 20260827) == KC_OK);
  kc_panel_begin_event(&panel);
  CHECK(kc_ui_render(&app, panel.desired, KC_SCREEN_WIDTH, &fonts, &frame));
  CHECK(kc_panel_present(&panel, &frame.refresh));
  CHECK(kc_panel_end_event(&panel));
  CHECK(control_by_id(&frame, "confidence.0"));
  CHECK(control_by_id(&frame, "confidence.3"));
  CHECK(control_by_id(&frame, "attempt.pen"));
  CHECK(!control_by_id(&frame, "review.ink-tools"));
  control = control_by_id(&frame, "review.exit");
  CHECK(control && kc_ui_activate(&app, control, 1205, 20260827) == KC_OK &&
        app.screen == KC_SCREEN_CONFIRM);
  kc_panel_begin_event(&panel);
  CHECK(kc_ui_render(&app, panel.desired, KC_SCREEN_WIDTH, &fonts, &frame));
  CHECK(kc_panel_present(&panel, &frame.refresh));
  CHECK(kc_panel_end_event(&panel));
  CHECK(control_by_id(&frame, "confirm.session.setup"));
  CHECK(control_by_id(&frame, "confirm.session.home"));
  CHECK(control_by_id(&frame, "confirm.session.app"));
  control = control_by_id(&frame, "confirm.cancel");
  CHECK(control && kc_ui_activate(&app, control, 1206, 20260827) == KC_OK &&
        app.screen == KC_SCREEN_REVIEW_QUESTION);
  kc_panel_begin_event(&panel);
  CHECK(kc_ui_render(&app, panel.desired, KC_SCREEN_WIDTH, &fonts, &frame));
  CHECK(kc_panel_present(&panel, &frame.refresh));
  CHECK(kc_panel_end_event(&panel));
  control = control_by_id(&frame, "attempt.keyboard");
  CHECK(control && kc_ui_activate(&app, control, 1210, 20260827) == KC_OK &&
        app.screen == KC_SCREEN_ATTEMPT_KEYBOARD);
  kc_panel_begin_event(&panel);
  CHECK(kc_ui_render(&app, panel.desired, KC_SCREEN_WIDTH, &fonts, &frame));
  CHECK(kc_panel_present(&panel, &frame.refresh));
  CHECK(kc_panel_end_event(&panel));
  control = control_by_id(&frame, "keyboard.layout");
  CHECK(control && kc_ui_activate(&app, control, 1220, 20260827) == KC_OK &&
        app.keyboard_layout_open);
  kc_panel_begin_event(&panel);
  CHECK(kc_ui_render(&app, panel.desired, KC_SCREEN_WIDTH, &fonts, &frame));
  CHECK(kc_panel_present(&panel, &frame.refresh));
  CHECK(kc_panel_end_event(&panel));
  CHECK(frame.control_count == 5);
  CHECK(control_by_id(&frame, "keyboard.language.0"));
  CHECK(control_by_id(&frame, "keyboard.language.3"));
  CHECK(!control_by_id(&frame, "keyboard.0.0"));
  control = control_by_id(&frame, "keyboard.language.2");
  CHECK(control && kc_ui_activate(&app, control, 1230, 20260827) == KC_OK &&
        !app.keyboard_layout_open && app.keyboard_layout == 2 &&
        app.keyboard_page == 0 && !app.keyboard_shift);
  kc_panel_begin_event(&panel);
  CHECK(kc_ui_render(&app, panel.desired, KC_SCREEN_WIDTH, &fonts, &frame));
  CHECK(kc_panel_present(&panel, &frame.refresh));
  CHECK(kc_panel_end_event(&panel));
  CHECK(control_by_id(&frame, "keyboard.page"));
  CHECK(!control_by_id(&frame, "keyboard.shift"));
  control = control_by_id(&frame, "keyboard.page");
  CHECK(control && kc_ui_activate(&app, control, 1231, 20260827) == KC_OK &&
        app.keyboard_page == 1);
  kc_panel_begin_event(&panel);
  CHECK(kc_ui_render(&app, panel.desired, KC_SCREEN_WIDTH, &fonts, &frame));
  CHECK(kc_panel_present(&panel, &frame.refresh));
  CHECK(kc_panel_end_event(&panel));
  control = control_by_id(&frame, "keyboard.0.0");
  CHECK(control && control->value == 0x307e &&
        kc_ui_activate(&app, control, 1232, 20260827) == KC_OK);
  kc_app_close_attempt_keyboard(&app);
  KcPointerEvent down = {KC_POINTER_DOWN, KC_POINTER_PEN, 100, 1000, 30000,
                         1300};
  KcRect dirty;
  kc_panel_begin_event(&panel);
  CHECK(kc_app_handle_attempt_pointer(&app, &down, &dirty));
  CHECK(kc_ui_render_live_ink(&app, panel.desired, KC_SCREEN_WIDTH, &dirty));
  KcRefreshRequest preview = {dirty, KC_REFRESH_FAST_MONO, false, false};
  CHECK(kc_panel_present(&panel, &preview));
  CHECK(kc_panel_end_event(&panel));
  KcPointerEvent up = {KC_POINTER_UP, KC_POINTER_PEN, 140, 1030, 30000,
                       1310};
  CHECK(kc_app_handle_attempt_pointer(&app, &up, &dirty));
  kc_app_set_pre_reveal_confidence(&app, 2);
  kc_app_reveal(&app);
  kc_panel_begin_event(&panel);
  CHECK(kc_ui_render(&app, panel.desired, KC_SCREEN_WIDTH, &fonts, &frame));
  CHECK(kc_panel_present(&panel, &frame.refresh));
  CHECK(kc_panel_end_event(&panel));
  CHECK(control_by_id(&frame, "review.edit-card"));
  CHECK(control_by_id(&frame, "review.full-card"));
  CHECK(!control_by_id(&frame, "cells.choose"));
  control = control_by_id(&frame, "review.full-card");
  CHECK(control && kc_ui_activate(&app, control, 1315, 20260827) == KC_OK &&
        app.screen == KC_SCREEN_CARD_VIEW && app.full_card);
  kc_panel_begin_event(&panel);
  CHECK(kc_ui_render(&app, panel.desired, KC_SCREEN_WIDTH, &fonts, &frame));
  CHECK(kc_panel_present(&panel, &frame.refresh));
  CHECK(kc_panel_end_event(&panel));
  CHECK(control_by_id(&frame, "card.stack.next"));
  CHECK(!control_by_id(&frame, "cells.choose"));
  kc_app_back(&app);
  CHECK(app.screen == KC_SCREEN_REVIEW_ANSWER);
  kc_panel_begin_event(&panel);
  CHECK(kc_ui_render(&app, panel.desired, KC_SCREEN_WIDTH, &fonts, &frame));
  CHECK(kc_panel_present(&panel, &frame.refresh));
  CHECK(kc_panel_end_event(&panel));
  control = control_by_id(&frame, "review.edit-card");
  CHECK(control && kc_ui_activate(&app, control, 1316, 20260827) == KC_OK &&
        app.screen == KC_SCREEN_CARD_EDITOR);
  kc_panel_begin_event(&panel);
  CHECK(kc_ui_render(&app, panel.desired, KC_SCREEN_WIDTH, &fonts, &frame));
  CHECK(kc_panel_present(&panel, &frame.refresh));
  CHECK(kc_panel_end_event(&panel));
  control = control_by_id(&frame, "card-editor.edit.0");
  CHECK(control && kc_ui_activate(&app, control, 1317, 20260827) == KC_OK &&
        app.screen == KC_SCREEN_EDITOR);
  kc_app_cancel_editor(&app);
  CHECK(app.screen == KC_SCREEN_CARD_EDITOR);
  kc_app_back(&app);
  CHECK(app.screen == KC_SCREEN_REVIEW_ANSWER);
  kc_panel_begin_event(&panel);
  CHECK(kc_ui_render(&app, panel.desired, KC_SCREEN_WIDTH, &fonts, &frame));
  CHECK(kc_panel_present(&panel, &frame.refresh));
  CHECK(kc_panel_end_event(&panel));
  CHECK(control_by_id(&frame, "rate.forgot"));
  CHECK(control_by_id(&frame, "rate.hard"));
  CHECK(control_by_id(&frame, "rate.good"));
  CHECK(control_by_id(&frame, "rate.easy"));
  CHECK(!control_by_id(&frame, "review.ink-tools"));
  control = control_by_id(&frame, "rate.easy");
  CHECK(control && kc_ui_activate(&app, control, 1320, 20260827) == KC_OK &&
        app.screen == KC_SCREEN_REVIEW_QUESTION && app.queue_index == 1);
  kc_panel_begin_event(&panel);
  CHECK(kc_ui_render(&app, panel.desired, KC_SCREEN_WIDTH, &fonts, &frame));
  CHECK(kc_panel_present(&panel, &frame.refresh));
  CHECK(kc_panel_end_event(&panel));
  control = control_by_id(&frame, "review.previous");
  CHECK(control && control->action == KC_ACTION_PREVIOUS_CARD);
  CHECK(kc_ui_activate(&app, control, 1330, 20260827) == KC_OK &&
        app.screen == KC_SCREEN_REVIEW_QUESTION && app.queue_index == 0 &&
        app.answered == 0);
  KcReviewState rewound_state;
  bool rewound_exists = true;
  CHECK(kc_db_get_review_state(
            &db, (KcReviewKey){deck, concept, profile, back}, &rewound_state,
            &rewound_exists) == KC_OK &&
        !rewound_exists);

  kc_app_exit_session(&app);
  kc_app_back(&app);
  CHECK(app.screen == KC_SCREEN_PROFILES);
  CHECK(kc_app_begin_name_task(&app, KC_NAME_NEW_PROFILE, 0) == KC_OK);
  kc_panel_begin_event(&panel);
  CHECK(kc_ui_render(&app, panel.desired, KC_SCREEN_WIDTH, &fonts, &frame));
  CHECK(kc_panel_present(&panel, &frame.refresh));
  CHECK(kc_panel_end_event(&panel));
  control = control_by_id(&frame, "create.next");
  CHECK(control && control->action == KC_ACTION_SUBMIT_NAME);
  CHECK(kc_app_editor_insert_text(&app, "Custom"));
  CHECK(kc_app_submit_name(&app, 1400) == KC_OK);
  kc_panel_begin_event(&panel);
  CHECK(kc_ui_render(&app, panel.desired, KC_SCREEN_WIDTH, &fonts, &frame));
  CHECK(kc_panel_present(&panel, &frame.refresh));
  CHECK(kc_panel_end_event(&panel));
  control = control_by_id(&frame, "builder.input.front");
  CHECK(control && control->action == KC_ACTION_TOGGLE_PROFILE_INPUT);

  kc_app_back(&app);
  kc_app_back(&app);
  CHECK(app.screen == KC_SCREEN_DECK_HOME);
  CHECK(kc_app_open_explore(&app) == KC_OK);
  CHECK(kc_app_select_explore_concept(&app, concept) == KC_OK);
  kc_panel_begin_event(&panel);
  CHECK(kc_ui_render(&app, panel.desired, KC_SCREEN_WIDTH, &fonts, &frame));
  CHECK(kc_panel_present(&panel, &frame.refresh));
  CHECK(kc_panel_end_event(&panel));
  control = control_by_id(&frame, "cells.choose");
  CHECK(control && control->action == KC_ACTION_OPEN_LAYER_PICKER);
  CHECK(kc_ui_activate(&app, control, 1500, 20260827) == KC_OK);
  CHECK(app.screen == KC_SCREEN_LAYER_PICKER);
  kc_panel_begin_event(&panel);
  CHECK(kc_ui_render(&app, panel.desired, KC_SCREEN_WIDTH, &fonts, &frame));
  CHECK(kc_panel_present(&panel, &frame.refresh));
  CHECK(kc_panel_end_event(&panel));
  CHECK(control_by_id(&frame, "picker.layer.8"));
  kc_app_back(&app);
  CHECK(kc_app_open_card_editor(&app) == KC_OK);
  kc_panel_begin_event(&panel);
  CHECK(kc_ui_render(&app, panel.desired, KC_SCREEN_WIDTH, &fonts, &frame));
  CHECK(kc_panel_present(&panel, &frame.refresh));
  CHECK(kc_panel_end_event(&panel));
  CHECK(control_by_id(&frame, "layout.stack"));
  CHECK(control_by_id(&frame, "layout.layer.0"));
  CHECK(control_by_id(&frame, "card-editor.save"));

  kc_app_back(&app);
  CHECK(app.screen == KC_SCREEN_CARD_VIEW);
  CHECK(kc_app_open_editor(&app, front) == KC_OK);
  kc_panel_begin_event(&panel);
  CHECK(kc_ui_render(&app, panel.desired, KC_SCREEN_WIDTH, &fonts, &frame));
  CHECK(kc_panel_present(&panel, &frame.refresh));
  CHECK(kc_panel_end_event(&panel));
  CHECK(control_by_id(&frame, "editor.mode"));
  kc_panel_begin_event(&panel);
  CHECK(kc_app_editor_insert_text(&app, " edited"));
  CHECK(kc_ui_render(&app, panel.desired, KC_SCREEN_WIDTH, &fonts, &frame));
  KcRefreshRequest edit_refresh =
      kc_ui_refresh_after(&app, KC_SCREEN_EDITOR, KC_ACTION_INSERT_CODEPOINT);
  CHECK(kc_panel_present(&panel, &edit_refresh));
  CHECK(kc_panel_end_event(&panel));
  kc_app_cancel_editor(&app);

  kc_app_request_confirmation(&app, KC_CONFIRM_EXIT_APP);
  kc_panel_begin_event(&panel);
  CHECK(kc_ui_render(&app, panel.desired, KC_SCREEN_WIDTH, &fonts, &frame));
  CHECK(kc_panel_present(&panel, &frame.refresh));
  CHECK(kc_panel_end_event(&panel));
  CHECK(control_by_id(&frame, "confirm.cancel"));
  CHECK(control_by_id(&frame, "confirm.accept"));
  kc_app_cancel_confirmation(&app);
  kc_panel_destroy(&panel);
  kc_app_close(&app);
  kc_fonts_destroy(&fonts);
  kc_db_close(&db);
  puts("kc_ui_test: ok");
  return 0;
}
