/* UI core: LVGL port on the board's RGB panel (direct mode, 2 PSRAM framebuffers swapped on the
 * panel's frame boundary), GT911 pointer input, LVGL task on core 1, and the UI lock. */
#pragma once

#include <stdbool.h>

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

#define UI_W 1024
#define UI_H 600

/**
 * Start LVGL and its task (core 1). `build` runs once inside the UI task with the lock held,
 * after the theme is initialised: create the screens there. Returns false if the task could not
 * be created; a missing panel is reported by ui_ready() staying false.
 * The board (brd_init) must be up before this is called.
 */
bool ui_start(void (*build)(void));

/** True once the display and input are registered and `build` has run. */
bool ui_ready(void);

/**
 * LVGL is not thread-safe: take this lock around every lv_* call made outside the UI task.
 * Recursive; the UI task holds it while it runs timers and drawing.
 * Never block on the network or take app_lock while holding it.
 */
void ui_lock(void);
void ui_unlock(void);

#ifdef __cplusplus
}
#endif
