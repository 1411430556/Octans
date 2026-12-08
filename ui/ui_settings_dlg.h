#ifndef OCTANS_UI_SETTINGS_DLG_H
#define OCTANS_UI_SETTINGS_DLG_H

#include "ui_internal.h"

namespace octans_ui {

/* Show the native borderless Settings window (General toggles + Interface Language).
 * Dismisses ONLY itself on X click, ESC, or focus loss so the caller menu and flyout panel stay open. */
void ShowSettingsDialog(HWND owner);

} /* namespace octans_ui */

#endif /* OCTANS_UI_SETTINGS_DLG_H */
