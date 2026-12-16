#ifndef OCTANS_UI_TASKBAR_H
#define OCTANS_UI_TASKBAR_H

#include "ui_internal.h"

namespace octans_ui {

bool SystemTaskbarDarkMode();
struct CapsuleInk { int left, right; }; // Visible pixel columns [left, right).
HICON RenderCapsuleIcon(const char *id, int px, bool dark, CapsuleInk &ink);

struct TaskbarBatteryView {
    HICON icon;
    const octans_device_view_t *device; /* nullptr => standalone Octans Logo capsule */
    const wchar_t *tooltip;             /* hover tooltip text matching system tray */
};

/* Sync taskbar battery capsules. Returns true if the taskbar widget is available on the
 * selected display (visible or temporarily hidden only by a fullscreen app). */
bool SyncTaskbarBattery(const TaskbarBatteryView *items, size_t count, bool dark);
bool TaskbarShowsDevice(const char *id);
void WatchTrayPress(UINT uid);
void ArmDeviceDrag(const char *id, bool from_tray);
bool ConsumeDeviceDragClick(bool from_tray);
void CancelDeviceDrag();
bool IsTaskbarBatteryActive();
bool TaskbarGetAnchorPoint(POINT *out_pt, const char *device_id = nullptr);
void OnTaskbarRefreshTimer();
/* A negative value ends the preview and uses the saved preference. */
void PreviewTaskbarPosition(int position, const char *id = nullptr);
void SetTaskbarPositionTarget(const char *id);
// Negative spacing is valid. Reserve a distinct value for cancelling a slider preview.
constexpr int kNoSliderValue = kMinCapsuleGap - 1;
void PreviewTaskbarOption(int value, const char *id, unsigned field);
// Slider coordinates count only usable physical pixels.
struct TaskbarTravel { int index, last; };
TaskbarTravel GetTaskbarTravel(int position, const char *id = nullptr);
int TaskbarPositionAt(int index, const char *id = nullptr);
void OnTaskbarProbeDone();
bool TaskbarReleaseIdleResources(bool settled);
void ShutdownTaskbarBattery();

} /* namespace octans_ui */

#endif /* OCTANS_UI_TASKBAR_H */
