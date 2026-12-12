#ifndef OCTANS_UI_SETTINGS_DLG_H
#define OCTANS_UI_SETTINGS_DLG_H

#include "ui_internal.h"

namespace octans_ui {

/* Show the native borderless Settings window (General toggles + Interface Language).
 * Returns true when the calling menu should also close. */
bool ShowSettingsDialog(HWND owner, const char *device_id = nullptr);

/* Monitor captured when the user opens a ticket, or null if none is pending. */
HMONITOR ConsumePendingFeedbackMonitor();

} /* namespace octans_ui */

#endif /* OCTANS_UI_SETTINGS_DLG_H */
