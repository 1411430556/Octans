#ifndef OCTANS_UI_TRAY_H
#define OCTANS_UI_TRAY_H

#include "ui_internal.h"

namespace octans_ui {

bool TrayInit(HWND host_hwnd);
void TrayShutdown();

/* Sync all tray icons (1 fallback icon if 0 pinned devices are active, or 1 dedicated icon per pinned device). */
void TraySyncAll(
    const octans_device_view_t *devices,
    size_t count,
    const char (*pinned_ids)[64],
    size_t pinned_count,
    TrayStyle style,
    float tray_scale
);

/* Re-add all active tray icons after Explorer restart ("TaskbarCreated"). */
void TrayHandleTaskbarCreated();

/* Query exact screen rectangle for a tray icon uID (falls back across cursor/first active slot). */
bool TrayGetIconRectForUid(UINT tray_uid, RECT *out_rc);

/* Query screen anchor point for a specific tray icon uID (0 = first active icon, falls back to cursor). */
POINT TrayGetAnchorPoint(UINT tray_uid = 0);

/* Resolve taskbar-visible anchor point (prefers unpinned Octans logo, else pinned icon on taskbar,
 * else overflow/chevron area when all icons are inside the overflow popup). */
bool TrayGetTaskbarAnchorPoint(POINT *out_pt);

UINT TrayUidForDevice(const char *device_id);
/* Resolve which device index in UiState::devices corresponds to a clicked tray icon uID (-1 if fallback/none). */
int TrayFindDeviceIndexForUid(UINT tray_uid);

/* Drop cached Direct2D/DirectWrite factories when resident idle in tray (recreated lazily on next icon change). */
void TrayReleaseRenderCache();
// Tray icons and taskbar surfaces are drawn on the same UI thread.
HRESULT CreateTrayRenderTarget(const D2D1_RENDER_TARGET_PROPERTIES &props, ID2D1DCRenderTarget **out);

/* Each notification has its own callback identity, even with the tray hidden. */
bool TrayShowWarningBalloon(UINT uid, const wchar_t *title, const wchar_t *body);
void TrayRemoveWarningBalloon(UINT uid);

} /* namespace octans_ui */

#endif /* OCTANS_UI_TRAY_H */
