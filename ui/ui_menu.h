#ifndef OCTANS_UI_MENU_H
#define OCTANS_UI_MENU_H

#include "ui_internal.h"

namespace octans_ui {

struct ThemePalette;

// Shared by the display-style selector and the connection picker.
void LayoutFourSegments(D2D1_RECT_F track, D2D1_RECT_F *segments);
void DrawFourSegments(ID2D1RenderTarget *rt, ID2D1SolidColorBrush *brush, IDWriteTextFormat *font,
                      const ThemePalette &palette, bool dark, float theme, float position,
                      D2D1_RECT_F track, const D2D1_RECT_F *segments, const wchar_t *const *names);
void DrawDeleteRow(ID2D1RenderTarget *rt, ID2D1SolidColorBrush *brush, ID2D1StrokeStyle *stroke,
                   IDWriteTextFormat *font, D2D1_RECT_F row, bool dark, bool hovered);

/* Show themed Apple-style Direct2D popover menu anchored near (screen_x, screen_y).
 * - MENU_MODE_TRAY          : Full tray right-click menu
 * - MENU_MODE_PANEL_DEVICE  : Minimal 2-item card menu (Pin/Unpin + Rename)
 * - MENU_MODE_PANEL_GENERAL : General settings menu (no device-specific Pin/Rename) */
void ShowApplePopoverMenu(HWND owner, int screen_x, int screen_y, int device_index, MenuMode mode);

} /* namespace octans_ui */

#endif /* OCTANS_UI_MENU_H */
