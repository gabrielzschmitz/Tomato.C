#include "app/draw.h"

#include <ncurses.h>
#include <stdio.h>
#include <string.h>

#include "app/init.h"
#include "app/tomato.h"
#include "app/ui/ui.h"
#include "core/config.h"
#include "core/error.h"
#include "core/util.h"
#include "features/animation/anim.h"
#include "features/notes/notes.h"
#include "input/input.h"

/* PRIVATE DRAW FUNCTIONS */
static void renderPanel(AppData* app, Border border);
static void renderPanelScene(AppData* app, Panel* panel, Rollfilm* animation,
                             Dimensions size, Vector2D position);
static bool animationFitsPanel(const Panel* panel, const Rollfilm* animation);
static bool menuFitsWithAnimation(const Panel* panel, const Menu* menu,
                                  const Rollfilm* animation);
static bool pomodoroFitsWithAnimation(const Panel* panel,
                                      const Rollfilm* animation);
static int centeredMenuOffset(const Panel* panel, const Menu* menu,
                              int line_spacing);
static void renderPomodoroScene(AppData* app, Rollfilm* animation,
                                SceneType scene, Dimensions size,
                                Vector2D position);
static void renderNotesScene(AppData* app, Panel* panel, Rollfilm* animation);
static void renderNotesPageIndicator(AppData* app, Panel* panel,
                                     Rollfilm* animation);
static void renderDialogPopups(AppData* app);
static void renderAnimationDebug(Panel* panel, Rollfilm* animation,
                                 Vector2D offset);
static void renderDebugInfo(AppData* app);

/**
 * Draw the entire screen based on the current app state.
 * Renders all visible panels, animations, and UI elements.
 * When the terminal is too small, renders a screen-size error message
 * instead and returns NO_ERROR so the app keeps running (not fatal).
 * @param app Pointer to the application data
 * @return ErrorType NO_ERROR on success, or an error code on failure
 */
ErrorType DrawScreen(AppData* app) {
  ErrorType status = NO_ERROR;
  erase();

  ClearClickRegions(app);

  if (!ValidateAndRenderScreenSize(app)) return NO_ERROR;

  Border border = InitBorder();
  renderPanel(app, border);

  RenderStatusBar(app->status_bar, app->screen, HasErrors());
  renderDialogPopups(app);

  if (DEBUG) renderDebugInfo(app);

  RenderErrorLine();
  refresh();
  return status;
}

/**
 * Render all visible panels.
 * Also handles scene-specific rendering and panel debug info.
 * @param app Pointer to the application data
 * @param border Border style to use
 */
static void renderPanel(AppData* app, Border border) {
  for (int i = 0; i < MAX_PANELS; i++) {
    Panel* current_panel = &app->screen->panels[i];
    if (!current_panel->visible) continue;

    Rollfilm* animation = NULL;

    int indices[] = {WORK_TIME, SHORT_PAUSE, LONG_PAUSE};
    int largest_index = RollfilmLargest(app->animations, indices, 3);
    if (largest_index == -1) {
      SetError(app, "renderPanel", UPDATE_ERROR);
      return;
    }
    if (app->animations[largest_index] == NULL) {
      SetError(app, "renderPanel", NULL_POINTER_ERROR);
      return;
    }
    int largest_width = RollfilmWidth(app->animations[largest_index]);
    int largest_height = RollfilmHeight(app->animations[largest_index]);
    Dimensions size = {.width = largest_width, .height = largest_height};
    Vector2D position = {
      .x = current_panel->position.x +
           (current_panel->size.width - largest_width) / 2,
      .y = current_panel->position.y +
           (current_panel->size.height - largest_height) / 2};

    renderPanelScene(app, current_panel, animation, size, position);

    if (DEBUG && current_panel->visible) {
      mvprintw(1, 2, "M:%d,%d[%#x] CS:%d L:%d CM:%d RG:%d", app->mouse_x,
               app->mouse_y, app->mouse_bstate, app->pomodoro_data.current_step,
               app->last_input, app->current_menu, app->click_region_count);
    }

    SetColor((app->screen->current_panel == i) ? FOCUSED_PANEL_COLOR
                                               : UNFOCUSED_PANEL_COLOR,
             NO_COLOR, A_NORMAL);
    RenderPanelBorder(*current_panel, border);
  }
}

/**
 * Route scene-specific rendering to appropriate handlers.
 * Dispatches to menu, pomodoro, or notes renderers based on scene type.
 * @param app Pointer to the application data
 * @param panel Pointer to the panel to render
 * @param animation Pointer to the animation to render (may be NULL)
 * @param size Dimensions of the animation frame
 * @param position Position for status text rendering
 */
static void renderPanelScene(AppData* app, Panel* panel, Rollfilm* animation,
                             Dimensions size, Vector2D position) {
  SceneType scene = panel->scene_history->present;

  switch (scene) {
    case MAIN_MENU: {
      animation = app->animations[MAIN_MENU];
      bool fits =
        animation && menuFitsWithAnimation(panel, app->menus[0], animation);
      if (ANIMATIONS) {
        if (fits) {
          if (DEBUG) renderAnimationDebug(panel, animation, (Vector2D){0, 0});
          RenderAnimationAtPanelCenter(panel, animation, (Vector2D){0, 0});
        }
      } else if (animation) {
        RollfilmSeekDefault(animation);
        if (fits)
          RenderAnimationAtPanelCenter(panel, animation, (Vector2D){0, 0});
      }

      Vector2D menu_offset;
      if (fits) {
        int menu_height = RollfilmHeight(animation);
        menu_offset = (Vector2D){0, menu_height / 2 + (DEBUG ? 3 : 2)};
      } else {
        menu_offset =
          (Vector2D){0, centeredMenuOffset(panel, app->menus[0], 0)};
      }
      PrintMenuAtCenter(app, panel, app->menus[0], menu_offset, 0);
      break;
    }
    case WORK_TIME:
    case SHORT_PAUSE:
    case LONG_PAUSE: {
      animation = app->animations[scene];
      bool fits = animation && pomodoroFitsWithAnimation(panel, animation);
      if (ANIMATIONS) {
        if (fits) {
          if (DEBUG) renderAnimationDebug(panel, animation, (Vector2D){0, 0});
          RenderAnimationAtPanelCenter(panel, animation, (Vector2D){0, 0});
        }
      } else if (animation) {
        RollfilmSeekDefault(animation);
        if (fits)
          RenderAnimationAtPanelCenter(panel, animation, (Vector2D){0, 0});
      }

      Dimensions status_size = size;
      Vector2D status_pos = position;
      if (!fits) {
        int inner_width = panel->size.width - 2;
        if (inner_width < 1) inner_width = 1;
        status_size.width = inner_width;
        status_size.height = 0;
        status_pos.x = panel->position.x + 1;
        status_pos.y = panel->position.y + panel->size.height / 2 - 1;
      }
      renderPomodoroScene(app, animation, scene, status_size, status_pos);
      break;
    }
    case NOTES: {
      bool transition = app->notes && app->notes->transitioning;
      animation =
        transition ? app->animations[NOTES_TRANSITION] : app->animations[NOTES];
      bool fits = animation && animationFitsPanel(panel, animation);

      if (fits) {
        if (!transition) renderNotesScene(app, panel, animation);
        if (ANIMATIONS) {
          if (DEBUG) renderAnimationDebug(panel, animation, (Vector2D){0, 0});
        } else {
          RollfilmSeekDefault(animation);
        }
        RenderAnimationAtPanelCenter(panel, animation, (Vector2D){0, 0});
        renderNotesPageIndicator(app, panel, animation);
      } else {
        renderNotesScene(app, panel, NULL);
        renderNotesPageIndicator(app, panel, NULL);
      }
      break;
    }
    case NOTES_TRANSITION:
      break;
    case HELP:
    case CONTINUE:
      if (ANIMATIONS) animation = app->animations[scene];
      break;
    default:
      break;
  }
}

/**
 * Check whether an animation fits inside a panel's interior.
 * @param panel Pointer to the panel
 * @param animation Pointer to the animation (may be NULL)
 * @return true when the full animation fits inside the panel borders
 */
static bool animationFitsPanel(const Panel* panel, const Rollfilm* animation) {
  if (panel == NULL || animation == NULL) return false;
  int inner_width = panel->size.width - 2;
  int inner_height = panel->size.height - 2;
  if (inner_width <= 0 || inner_height <= 0) return false;
  return RollfilmWidth(animation) <= inner_width &&
         RollfilmHeight(animation) <= inner_height;
}

/**
 * Check whether the main menu fits below its animation.
 * @param panel Pointer to the panel
 * @param menu Pointer to the menu
 * @param animation Pointer to the animation
 * @return true when animation and menu fit together
 */
static bool menuFitsWithAnimation(const Panel* panel, const Menu* menu,
                                  const Rollfilm* animation) {
  if (menu == NULL || !animationFitsPanel(panel, animation)) return false;
  int inner_height = panel->size.height - 2;
  int required = RollfilmHeight(animation) + menu->item_count + 2;
  return required <= inner_height;
}

/**
 * Check whether the pomodoro animation and status text fit together.
 * @param panel Pointer to the panel
 * @param animation Pointer to the animation
 * @return true when animation and status fit together
 */
static bool pomodoroFitsWithAnimation(const Panel* panel,
                                      const Rollfilm* animation) {
  if (!animationFitsPanel(panel, animation)) return false;
  int inner_height = panel->size.height - 2;
  return RollfilmHeight(animation) + 3 <= inner_height;
}

/**
 * Calculate a menu offset that centers the menu block in a panel.
 * @param panel Pointer to the panel
 * @param menu Pointer to the menu
 * @param line_spacing Blank lines between menu items
 * @return Vertical offset from the panel center
 */
static int centeredMenuOffset(const Panel* panel, const Menu* menu,
                              int line_spacing) {
  if (panel == NULL || menu == NULL) return 0;
  int rows = menu->item_count + (menu->item_count - 1) * line_spacing;
  if (rows < 1) rows = 1;
  int inner_height = panel->size.height - 2;
  if (inner_height < rows) inner_height = rows;
  int top = panel->position.y + 1 + (inner_height - rows) / 2;
  int center = panel->position.y + panel->size.height / 2;
  return top - center;
}

/**
 * Render pomodoro status text (timer display) for pomodoro scenes.
 * Adjusts position offset for DEBUG mode.
 * @param app Pointer to the application data
 * @param animation Pointer to the animation (unused)
 * @param scene Scene type (WORK_TIME, SHORT_PAUSE, LONG_PAUSE)
 * @param size Dimensions for the status text
 * @param position Base position for rendering
 */
static void renderPomodoroScene(AppData* app, Rollfilm* animation,
                                SceneType scene, Dimensions size,
                                Vector2D position) {
  (void)animation;
  Vector2D status_pos = position;
  if (DEBUG) {
    if (scene == SHORT_PAUSE)
      status_pos.y += 2;
    else if (scene == LONG_PAUSE)
      status_pos.y += 1;
  }
  RenderPomodoroStatus(app, size, status_pos);
}

/**
 * Render notes content for the NOTES scene.
 * Calculates bounds based on animation blanks or panel size.
 * @param app Pointer to the application data
 * @param panel Pointer to the panel to render
 * @param animation Pointer to the animation (may be NULL)
 */
static void renderNotesScene(AppData* app, Panel* panel, Rollfilm* animation) {
  if (app->notes == NULL) return;

  int start_x, start_y, end_x, end_y;
  if (animation != NULL) {
    int panel_center_x = panel->position.x + panel->size.width / 2;
    int panel_center_y = panel->position.y + panel->size.height / 2;
    int anim_width = RollfilmWidth(animation);
    int anim_height = RollfilmHeight(animation);
    int anim_x = panel_center_x - anim_width / 2;
    int anim_y = panel_center_y - anim_height / 2;
    int blank_x, blank_y;
    if (RollfilmFirstBlank(animation, &blank_x, &blank_y)) {
      start_x = anim_x + blank_x;
      start_y = anim_y + blank_y;
    } else {
      start_x = anim_x;
      start_y = anim_y + anim_height;
    }
    if (RollfilmLastBlank(animation, &blank_x, &blank_y)) {
      end_x = anim_x + blank_x;
      end_y = anim_y + blank_y + 1;
    } else {
      end_x = anim_x + anim_width;
      end_y = anim_y + anim_height;
    }
  } else {
    start_x = panel->position.x + 1;
    start_y = panel->position.y + 1;
    end_x = panel->position.x + panel->size.width - 1;
    end_y = panel->position.y + panel->size.height - 1;
  }
  if (end_x <= start_x) end_x = start_x + 1;
  if (end_y <= start_y) end_y = start_y + 1;

  int current_mode = app->screen->panels[app->screen->current_panel].mode;
  InputState* input = panel->input;

  RenderNotes(app, app->notes, start_x, start_y, end_x, end_y, input,
              current_mode);

  if (DEBUG)
    RenderNotesHistoryDebug(app->notes, panel->position.x + panel->size.width,
                            panel->position.y);
}

/**
 * Render page indicator below the notes animation.
 * Shows current page and total pages, e.g. "< 1/3 >".
 * Left/right arrows are clickable with hover highlight.
 * @param app Pointer to the application data
 * @param panel Pointer to the panel
 * @param animation Pointer to the animation (may be NULL)
 */
static void renderNotesPageIndicator(AppData* app, Panel* panel,
                                     Rollfilm* animation) {
  if (!app->notes) return;

  int indicator_y;
  int panel_center_x = panel->position.x + panel->size.width / 2;

  if (animation) {
    int panel_center_y = panel->position.y + panel->size.height / 2;
    int anim_height = RollfilmHeight(animation);
    int frame_y = panel_center_y - anim_height / 2;
    indicator_y = frame_y + anim_height;
  } else {
    indicator_y = panel->position.y + panel->size.height - 2;
  }

  int num = app->notes->current_page + 1;
  int total = app->notes->page_count;

  char page_str[24];
  snprintf(page_str, sizeof(page_str), " %02d/%02d ", num, total);
  int page_str_len = (int)strlen(page_str);

  int left_x = panel_center_x - page_str_len / 2 - 1;
  int right_x = panel_center_x + page_str_len / 2 + 1;

  bool hover_left = (app->mouse_y == indicator_y && app->mouse_x >= left_x &&
                     app->mouse_x < left_x + 1);
  bool hover_right = (app->mouse_y == indicator_y && app->mouse_x >= right_x &&
                      app->mouse_x < right_x + 1);

  /* Render left arrow with hover effect */
  if (hover_left)
    SetColor(COLOR_BLACK, COLOR_WHITE, A_NORMAL);
  else
    SetColor(COLOR_WHITE, NO_COLOR, A_DIM);
  mvaddch(indicator_y, left_x, '<');

  /* Render page number */
  SetColor(COLOR_WHITE, NO_COLOR, A_NORMAL);
  mvprintw(indicator_y, panel_center_x - page_str_len / 2, "%s", page_str);

  /* Render right arrow with hover effect */
  if (hover_right)
    SetColor(COLOR_BLACK, COLOR_WHITE, A_NORMAL);
  else
    SetColor(COLOR_WHITE, NO_COLOR, A_DIM);
  mvaddch(indicator_y, right_x, '>');

  SetColor(COLOR_WHITE, NO_COLOR, A_NORMAL);

  /* Register click regions */
  RegisterClickRegion(app, left_x, indicator_y, 1, 1, REGION_DIRECT,
                      NotesPrevPage, -1, -1, -1);
  RegisterClickRegion(app, right_x, indicator_y, 1, 1, REGION_DIRECT,
                      NotesNextPage, -1, -1, -1);
}

/**
 * Render dialog popups on top of the screen.
 * Only renders if a popup dialog exists and mode is NORMAL or DEFAULT.
 * @param app Pointer to the application data
 */
static void renderDialogPopups(AppData* app) {
  int current_mode = app->screen->panels[app->screen->current_panel].mode;
  if (app->popup_dialog == NULL ||
      (current_mode != NORMAL && current_mode != DEFAULT))
    return;

  int current_scene =
    app->screen->panels[app->screen->current_panel].scene_history->present;
  if (app->popup_dialog->menu.items[0].action == ForcefullyQuitApp)
    RenderQuitConfirmation(app);
  else if (app->popup_dialog->menu.items[0].action ==
             ForcefullySkipPomodoroStep &&
           (POMODORO_SCENES & (1 << current_scene)))
    RenderSkipConfirmation(app);
  else if ((app->popup_dialog->menu.items[0].action == ResetPomodoroStep ||
            app->popup_dialog->menu.items[0].action == ResetPomodoroCycle) &&
           (POMODORO_SCENES & (1 << current_scene)))
    RenderResetMenu(app);
  else if (app->popup_dialog->slide_type == SLIDE_TYPE_WELCOME ||
           app->popup_dialog->slide_type == SLIDE_TYPE_CONTINUE ||
           app->popup_dialog->slide_type == SLIDE_TYPE_NOISE ||
           app->popup_dialog->slide_type == SLIDE_TYPE_HISTORY_OVERVIEW ||
           app->popup_dialog->slide_type == SLIDE_TYPE_HISTORY_DAY ||
           app->popup_dialog->slide_type == SLIDE_TYPE_HISTORY_STATS ||
           app->popup_dialog->slide_type == SLIDE_TYPE_PREFERENCES ||
           app->popup_dialog->slide_type == SLIDE_TYPE_PREFS_STEPPER ||
           app->popup_dialog->slide_type == SLIDE_TYPE_PREFS_SELECT ||
           app->popup_dialog->slide_type == SLIDE_TYPE_HELP) {
    int stride = app->popup_dialog->slide_count / 3;
    int icon_type = GetConfigIconType();
    int idx = icon_type * stride + app->popup_dialog->current_slide;
    if (!app->popup_dialog->slides) return;
    SlideDef* def = app->popup_dialog->slides[idx];
    if (!def) return;
    if (def->update) def->update(app, def);
    def->render(app, def);
  } else {
    UpdateFloatingDialog(app->popup_dialog, app->screen);
    RenderFloatingDialog(app, app->popup_dialog);
  }
}

/**
 * Debug overlay for animation rendering.
 * Shows frame count, width, duration, and frame index.
 * @param panel Pointer to the panel to render in
 * @param animation Pointer to the animation to render
 * @param offset Offset from the panel position
 */
static void renderAnimationDebug(Panel* panel, Rollfilm* animation,
                                 Vector2D offset) {
  const int DEBUG_INFO_WIDTH = 23;
  if (animation == NULL) return;

  int panel_center_x = panel->position.x + panel->size.width / 2;
  int panel_center_y = panel->position.y + panel->size.height / 2;

  int frame_width = RollfilmFrameWidth(animation);
  int frame_height = RollfilmFrameHeight(animation);
  int frame_x = panel_center_x - frame_width / 2 + offset.x;
  int frame_y = panel_center_y - frame_height / 2 + offset.y;

  int debug_y = frame_y + frame_height;
  int debug_x = frame_x + (frame_width - DEBUG_INFO_WIDTH) / 2;

  SetColor(COLOR_WHITE, COLOR_BLACK, A_BOLD);
  mvprintw(debug_y, debug_x, "%dC - %dW - %1.3lfS - %dID",
           RollfilmFrameCount(animation), frame_width,
           RollfilmFrameDurationMS(animation) / 1000.0,
           RollfilmFrameIndex(animation));
  mvprintw(debug_y + 1, debug_x + 5, "%.3lf",
           RollfilmFrameDurationMS(animation) / 1000.0);
}

/**
 * Render debug information (scene, paused state, panel size).
 * Only active when DEBUG flag is enabled.
 * @param app Pointer to the application data
 */
static void renderDebugInfo(AppData* app) {
  SetColor(COLOR_BLACK, COLOR_WHITE, A_BOLD);
  Panel* current_panel = &app->screen->panels[app->screen->current_panel];
  mvprintw(current_panel->position.y, current_panel->position.x,
           "%02dM - %dP - %02dWx%02dH", current_panel->scene_history->present,
           app->is_paused, current_panel->size.width,
           current_panel->size.height);
  mvprintw(current_panel->position.y, current_panel->position.x + 20, "%dx%d",
           app->screen->min_panel_size.width,
           app->screen->min_panel_size.height);
}

/**
 * Check if the screen size is sufficient and render the error screen.
 * Returns false if screen is too small, true otherwise.
 * @param app Pointer to the application data
 * @return true if screen is large enough, false otherwise
 */
bool ValidateAndRenderScreenSize(AppData* app) {
  if (app->screen->size.width < MIN_SCREEN_WIDTH ||
      app->screen->size.height < MIN_SCREEN_HEIGHT) {
    app->block_input = true;
    RenderScreenSizeError(app->screen);
    refresh();
    return false;
  }
  app->block_input = false;
  return true;
}
