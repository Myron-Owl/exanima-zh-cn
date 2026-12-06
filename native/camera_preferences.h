#ifndef EXANIMA_ZH_CAMERA_PREFERENCES_H
#define EXANIMA_ZH_CAMERA_PREFERENCES_H
#include <windows.h>

/* Owned by the game's UI thread. Do not call transactions concurrently.
 * The caller supplies an absolute, local path to this patch's preferences.ini;
 * its parent directory must already exist. This module never touches game
 * settings or creates directories, and the preference file must not be shipped
 * in an overlay package that would reset the user's choice. */
typedef struct {
    BOOL applied;
    BOOL pending;
    BOOL dialog_open;
} ZhCameraPreferences;

typedef enum {
    ZH_CAMERA_PREFS_LOADED = 0,
    ZH_CAMERA_PREFS_DEFAULT_MISSING,
    ZH_CAMERA_PREFS_DEFAULT_INVALID,
    ZH_CAMERA_PREFS_DEFAULT_IO_ERROR,
    ZH_CAMERA_PREFS_DEFAULT_BAD_PATH
} ZhCameraPreferencesLoad;

void zh_camera_preferences_init(ZhCameraPreferences *state);
ZhCameraPreferencesLoad zh_camera_preferences_load(ZhCameraPreferences *state,
    const wchar_t *path, DWORD *error);
void zh_camera_preferences_open(ZhCameraPreferences *state);
BOOL zh_camera_preferences_set_pending(ZhCameraPreferences *state, BOOL enabled);
BOOL zh_camera_preferences_toggle(ZhCameraPreferences *state);
BOOL zh_camera_preferences_defaults(ZhCameraPreferences *state);
void zh_camera_preferences_cancel(ZhCameraPreferences *state);
/* Commit only after a durable write and atomic replacement succeed. On failure
 * applied/pending/dialog_open are unchanged. Success leaves the dialog open;
 * the native UI owner decides whether Apply closes it. Other INI fields remain.
 * Failed temporary files are retained rather than deleted. */
BOOL zh_camera_preferences_apply(ZhCameraPreferences *state,
    const wchar_t *path, DWORD *error);
#endif
