#ifndef OCTANS_UI_SETTINGS_DLG_H
#define OCTANS_UI_SETTINGS_DLG_H

#include "ui_internal.h"

namespace octans_ui {

// Shared by the device menu and global settings.
struct ThemeSelector {
    D2D1_RECT_F track = {}, segments[3] = {};
    float pos = 0, target = 0, press = 0;

    void Layout(D2D1_RECT_F bounds);
    int Hit(float x, float y) const;
    void Draw(ID2D1RenderTarget *rt, ID2D1SolidColorBrush *brush, ID2D1Factory *factory,
              ID2D1StrokeStyle *stroke, IDWriteFactory *write, IDWriteTextFormat *font,
              float blend, int hover, int focus, bool mixed) const;
};

/* Show the native borderless Settings window (General toggles + Interface Language).
 * Returns true when the calling menu should also close. */
bool ShowSettingsDialog(HWND owner, const char *device_id = nullptr);

/* Monitor captured when the user opens a ticket, or null if none is pending. */
HMONITOR ConsumePendingFeedbackMonitor();

} /* namespace octans_ui */

#endif /* OCTANS_UI_SETTINGS_DLG_H */
