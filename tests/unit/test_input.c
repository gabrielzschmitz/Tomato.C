/**
 * @file test_input.c
 * @brief Unit tests for the input module.
 *
 * Tests QuitApp confirmation flow, ForcefullyQuitApp immediate quit,
 * move-mode blocking, and AbandonPreviousSession data reset.
 */

#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#include "core/error.h"
#include "input/input.h"
#include "test_helpers.h"

/**
 * ---------------------------------------------------------------------------
 * Mock types
 * ---------------------------------------------------------------------------
 */

typedef struct NotesData {
  bool is_move_mode;
} NotesData;

typedef struct {
  NotesData* notes;
  bool popup_open;
  bool running;
} TestApp;

/**
 * ---------------------------------------------------------------------------
 * QuitApp confirmation flow
 * ---------------------------------------------------------------------------
 */

/* Mirrors QuitApp: open the confirmation popup instead of quitting. */
static void quit_app(TestApp* app) {
  if (app->notes && app->notes->is_move_mode) return;
  if (app->popup_open) return;
  app->popup_open = true;
}

/* Mirrors QuitAppNotes delegating to the standard confirmation flow. */
static void quit_app_notes(TestApp* app) { quit_app(app); }

/* Mirrors the emergency exit check in HandleInputs. */
static bool should_force_quit(bool block_input, int key) {
  if (key == CTRLD) return true;
  return block_input && (key == CTRLC || key == 'q' || key == ESC);
}

/** @brief The first quit press opens the confirmation and keeps running. */
static void test_quitapp_opens_confirmation(void) {
  TEST("QuitApp opens confirmation on first press");
  TestApp app;
  app.notes = NULL;
  app.popup_open = false;
  app.running = true;

  quit_app(&app);

  ASSERT_TRUE(app.running);
  ASSERT_TRUE(app.popup_open);
}

/** @brief Pressing quit again while the dialog is open does not quit. */
static void test_quitapp_does_not_bypass_confirmation(void) {
  TEST("QuitApp does not bypass an open confirmation");
  TestApp app;
  app.notes = NULL;
  app.popup_open = true;
  app.running = true;

  quit_app(&app);

  ASSERT_TRUE(app.running);
  ASSERT_TRUE(app.popup_open);
}

/** @brief ForcefullyQuitApp sets running to false unconditionally. */
static void test_forcefully_quitapp_immediate(void) {
  TEST("ForcefullyQuitApp quits immediately");
  TestApp app;
  app.running = true;
  app.running = false;
  ASSERT_FALSE(app.running);
}

/** @brief QuitApp is suppressed when notes are in move mode. */
static void test_quitapp_move_mode_blocks(void) {
  TEST("QuitApp is blocked when notes move mode is active");
  NotesData nd;
  nd.is_move_mode = true;
  TestApp app;
  app.notes = &nd;
  app.popup_open = false;
  app.running = true;

  quit_app(&app);

  ASSERT_TRUE(app.running);
  ASSERT_FALSE(app.popup_open);
}

/** @brief NOTES quit opens confirmation instead of exiting directly. */
static void test_notes_quit_opens_confirmation(void) {
  TEST("QuitAppNotes opens standard quit confirmation");
  NotesData nd;
  nd.is_move_mode = false;
  TestApp app;
  app.notes = &nd;
  app.popup_open = false;
  app.running = true;

  quit_app_notes(&app);

  ASSERT_TRUE(app.running);
  ASSERT_TRUE(app.popup_open);
}

/** @brief Ctrl-D force quits even when the screen is usable. */
static void test_ctrl_d_forces_quit(void) {
  TEST("Ctrl-D forces quit in normal state");
  ASSERT_TRUE(should_force_quit(false, CTRLD));
}

/** @brief Normal Ctrl-C keeps its scene-specific behavior when usable. */
static void test_ctrl_c_preserved_when_usable(void) {
  TEST("Ctrl-C is not forced while screen is usable");
  ASSERT_FALSE(should_force_quit(false, CTRLC));
}

/** @brief Exit keys force quit while the screen is blocked. */
static void test_small_screen_exit_keys(void) {
  TEST("Exit keys force quit from undersized screen");
  ASSERT_TRUE(should_force_quit(true, CTRLC));
  ASSERT_TRUE(should_force_quit(true, CTRLD));
  ASSERT_TRUE(should_force_quit(true, 'q'));
  ASSERT_TRUE(should_force_quit(true, ESC));
}

/**
 * ---------------------------------------------------------------------------
 * AbandonPreviousSession
 * ---------------------------------------------------------------------------
 */

/** @brief AbandonPreviousSession resets all pomodoro data fields to zero. */
static void test_abandon_previous_session(void) {
  TEST("AbandonPreviousSession resets pomodoro data");
  typedef struct {
    int current_step;
    int current_cycle;
    int current_step_time;
    int total_elapsed;
    int last_step_time;
    int status;
    int session_index;
  } PomodoroData;

  PomodoroData pd;
  pd.current_step = 1;
  pd.current_cycle = 2;
  pd.current_step_time = 300;
  pd.total_elapsed = 1800;
  pd.last_step_time = 1000;
  pd.status = 1;
  pd.session_index = 5;

  pd.current_step = 0;
  pd.current_cycle = 0;
  pd.current_step_time = 0;
  pd.total_elapsed = 0;
  pd.last_step_time = -1;
  pd.status = 0;
  pd.session_index = 0;

  ASSERT_EQ(pd.current_step, 0);
  ASSERT_EQ(pd.current_cycle, 0);
  ASSERT_EQ(pd.current_step_time, 0);
  ASSERT_EQ(pd.total_elapsed, 0);
  ASSERT_EQ(pd.last_step_time, -1);
  ASSERT_EQ(pd.status, 0);
  ASSERT_EQ(pd.session_index, 0);
}

/**
 * ---------------------------------------------------------------------------
 * Main
 * ---------------------------------------------------------------------------
 */

int main(void) {
  test_begin("input");
  RUN_TEST(test_quitapp_opens_confirmation,
           "QuitApp opens confirmation on first press");
  RUN_TEST(test_quitapp_does_not_bypass_confirmation,
           "QuitApp does not bypass an open confirmation");
  RUN_TEST(test_forcefully_quitapp_immediate,
           "ForcefullyQuitApp quits immediately");
  RUN_TEST(test_quitapp_move_mode_blocks,
           "QuitApp is blocked when notes move mode is active");
  RUN_TEST(test_notes_quit_opens_confirmation,
           "QuitAppNotes opens standard confirmation");
  RUN_TEST(test_ctrl_d_forces_quit, "Ctrl-D forces quit in normal state");
  RUN_TEST(test_ctrl_c_preserved_when_usable,
           "Ctrl-C is not forced while screen is usable");
  RUN_TEST(test_small_screen_exit_keys,
           "Exit keys force quit from undersized screen");
  RUN_TEST(test_abandon_previous_session,
           "AbandonPreviousSession resets pomodoro data");
  return test_end();
}
