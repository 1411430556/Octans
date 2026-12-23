#include "ui_taskbar.h"
#include "ui_tray.h"
#include "ui_fonts.h"
#include "ui_i18n.h"
#include "ui_theme.h"
#include <oleacc.h>
#include <uiautomationclient.h>
#include <algorithm>
#include <new>
#include <mmsystem.h>
#include <stdio.h>

namespace octans_ui {

static constexpr UINT_PTR kTimerTooltip = 2;
static constexpr UINT_PTR kTimerPlacement = 3;
static constexpr UINT_PTR kHostTimerRefresh = 8; /* Matches TIMER_TASKBAR_REFRESH in ui_api.cpp */

using AccessibleObjectFromWindowFn = HRESULT (WINAPI *)(HWND, DWORD, REFIID, void **);

struct BatteryCapsule {
    RECT cell = {};
    RECT from = {}, to = {};
    DisplayPrefs prefs;
    int rendered_px = 0;
    bool rendered_dark = false;
    CapsuleInk ink = {};
    HICON source = nullptr;
    HICON icon = nullptr;
    int percent = -1;
    bool is_logo = false;
    char device_id[64] = {};
    wchar_t tooltip[128] = {};
};

struct Span {
    LONG first;
    LONG end;
};

/* #159: a missing inventory and a measured zero-width gap are distinct.
 * Never delay a contraction. Only defer a large expansion if the previous
 * span still fits entirely inside the new one. */
struct SpanHistory {
    ULONGLONG last_good = 0;
    ULONGLONG miss_since = 0;
    LONG pending = 0;
    bool waiting = false;
};

static constexpr Span FilterSpan(SpanHistory &h, Span old, Span next, bool measured,
                                 bool same_layout, ULONGLONG now) {
    if (!same_layout) h = {};
    if (!measured) {
        h.waiting = false;
        if (!h.last_good) return Span{};
        if (!h.miss_since) h.miss_since = now;
        return now - h.miss_since < 3000 ? old : Span{};
    }
    h.miss_since = 0;
    const bool expanding = same_layout && old.end > old.first &&
        next.first <= old.first && next.end - old.end >= 16;
    const bool defer = expanding && (!h.waiting || h.pending != next.end);
    h.last_good = next.end > next.first ? now : 0;
    h.pending = next.end;
    h.waiting = defer;
    return defer ? old : next;
}

static constexpr bool CheckSpanFilter() {
    SpanHistory h = {};
    Span a = FilterSpan(h, {}, {-120, -20}, true, false, 10);
    // Single transient miss even after a long quiet interval must keep the cached span.
    if (FilterSpan(h, a, {}, false, true, 20000).end != -20 ||
        FilterSpan(h, a, {}, false, true, 22999).end != -20 ||
        FilterSpan(h, a, {}, false, true, 23000).end != 0) return false;
    if (FilterSpan(h, a, {-120, 10}, true, true, 23100).end != -20 ||
        FilterSpan(h, a, {-120, 10}, true, true, 23850).end != 10) return false;
    if (FilterSpan(h, a, {-120, -60}, true, true, 23900).end != -60 ||
        FilterSpan(h, a, {}, true, true, 24000).end != 0) return false;
    FilterSpan(h, {}, a, true, false, 24100);
    return FilterSpan(h, a, {}, false, false, 24200).end == 0;
}
static_assert(CheckSpanFilter());

/* The worker already walks these gaps. Keep the usable ones so a drag
 * can select the closest fit without another shell query. */
struct TaskbarGaps {
    Span items[257]; // at most one more than the 256 occupied intervals
    size_t count;
    Span apps = {}; // Start through the last app button, excluding widgets and system tray.
};

// Outside the slider's [0, kPositionScale] interval, never stored in the INI.
static constexpr int kBeforeApps = kPositionScale + 1, kAfterApps = kPositionScale + 2;

static constexpr LONG PreferredEnd(Span bar, Span space, LONG extent, LONG gap,
                                   int position, const TaskbarGaps &gaps) {
    if (position < 0) return space.end - gap;
    const LONG travel = bar.end - bar.first - extent - gap * 2;
    if (position > kPositionScale && gaps.apps.first >= gaps.apps.end) return space.end - gap;
    const LONG desired = position == kBeforeApps ? gaps.apps.first - gap :
        position == kAfterApps ? gaps.apps.end + gap + extent :
        bar.first + gap + extent +
        static_cast<LONG>((static_cast<long long>(travel) * position + kPositionScale / 2) / kPositionScale);
    LONG best = std::clamp(desired, space.first + gap + extent, space.end - gap);
    for (size_t i = 0; i < gaps.count; ++i) {
        const Span g = gaps.items[i];
        if (g.end - g.first < extent + 2 * gap) continue;
        const LONG candidate = std::clamp(desired, g.first + gap + extent, g.end - gap);
        const LONG dist = candidate > desired ? candidate - desired : desired - candidate;
        if (dist < (best > desired ? best - desired : desired - best)) best = candidate;
    }
    return best;
}

static constexpr bool CheckPreferredEnd() {
    constexpr TaskbarGaps gaps = {{{-900, -700}, {-500, -200}}, 2};
    constexpr Span bar = {-1000, 0}, space = {-500, -200};
    return PreferredEnd(bar, space, 90, 5, -1, gaps) == -205 &&
           PreferredEnd(bar, space, 90, 5, 0, gaps) == -805 &&
           PreferredEnd(bar, space, 90, 5, kPositionScale, gaps) == -205 &&
           PreferredEnd(bar, space, 200, 5, 0, gaps) == -295 &&
           PreferredEnd(bar, {-470, -370}, 90, 5, kPositionScale / 2, {}) == -375;
}
static_assert(CheckPreferredEnd());

static constexpr bool CheckTaskbarPresets() {
    constexpr TaskbarGaps gaps = {{{-1990, -1720}, {-1160, -970}}, 2, {-1720, -1160}};
    constexpr Span bar = {-2000, -700}, space = {-1990, -1720};
    return PreferredEnd(bar, space, 80, 5, 0, gaps) == -1905 &&
           PreferredEnd(bar, space, 80, 5, kBeforeApps, gaps) == -1725 &&
           PreferredEnd(bar, space, 80, 5, kAfterApps, gaps) == -1075 &&
           PreferredEnd(bar, space, 80, 5, kPositionScale, gaps) == -975 &&
           PreferredEnd(bar, space, 185, 5, kAfterApps, gaps) == -1725 &&
           PreferredEnd(bar, space, 80, 5, kBeforeApps, {}) == -1725;
}
static_assert(CheckTaskbarPresets());

// Enumerate valid anchors in screen order, skipping occupied intervals.
// Store an absolute preference so a temporary obstruction never moves it permanently.
struct TravelMap {
    Span bar, space;
    LONG extent, gap;
    const TaskbarGaps &gaps;

    constexpr TaskbarTravel lookup(int position, int wanted, int *result) const {
        const LONG anchor = PreferredEnd(bar, space, extent, gap, position, gaps);
        int index = 0, count = 0;
        const LONG start = bar.first + extent + gap;
        const LONG length = bar.end - gap - start;
        for (size_t i = 0; i < (gaps.count ? gaps.count : 1); ++i) {
            const Span g = gaps.count ? gaps.items[i] : space;
            const LONG first = g.first + extent + gap, last = g.end - gap;
            if (last < first) continue;
            const int n = last - first + 1;
            if (anchor >= first && anchor <= last) index = count + anchor - first;
            if (result && length > 0 && wanted >= count && wanted < count + n) {
                *result = static_cast<int>(((first - start + wanted - count) * static_cast<long long>(kPositionScale) + length / 2) / length);
            }
            count += n;
        }
        return {index, count ? count - 1 : 0};
    }
};

static constexpr bool CheckTravel() {
    constexpr TaskbarGaps gaps = {{{-900,-700},{-500,-200}},2};
    const TravelMap map{{-1000,0},{-500,-200},90,5,gaps};
    for (int i = 0; i <= 301; ++i) {
        int pos = -1;
        map.lookup(0, i, &pos);
        if (pos < 0 || map.lookup(pos, 0, nullptr).index != i) return false;
    }
    const TravelMap narrow{{0,1100},{0,240},90,5,{}};
    const TravelMap middle{{0,1100},{370,820},90,5,{}};
    return narrow.lookup(kPositionScale,0,nullptr).index == 140 &&
           middle.lookup(0,0,nullptr).index == 0 && middle.lookup(kPositionScale,0,nullptr).index == 350;
}
static_assert(CheckTravel());

struct TaskbarWidget {
    HWND window = nullptr;
    HWND tip_window = nullptr;
    HWND tracked_bar = nullptr;
    HWND owner_bar = nullptr;
    bool local_owner = false;
    ULONGLONG retry_order_ms = 0;
    HWINEVENTHOOK layout_hook = nullptr;
    HWINEVENTHOOK fg_hook = nullptr;
    bool host_timer_active = false;
    bool shutting_down = false;

    wchar_t display[CCHDEVICENAME] = {};
    BatteryCapsule items[MAX_DEVICES];
    size_t count = 0;
    size_t visible = 0;
    char moving_id[64] = {};
    char preview_id[64] = {};
    int gap = 0;
    int icon_px = 0;

    bool dark = false;
    bool ink_dark = false;
    bool dirty = true;
    bool available = false;
    bool suspended_layout = false;
    bool has_layout = false;
    RECT bounds = {};
    bool preset_changed = false;
    bool cross_gap = false;
    ULONGLONG motion_start = 0;
    int moving_opacity = 255;
    RECT bar_rect = {};
    RECT monitor_rect = {};
    UINT dpi = 0;
    bool vertical = false;

    int preview_position = -1;
    unsigned preview_field = 0;
    int preview_value = 0;
    TaskbarGaps cached_gaps = {};
    SpanHistory span_history = {};
    bool cached_space_valid = false;
    Span cached_space = {};
    HWND cached_space_bar = nullptr;
    RECT cached_space_bar_rect = {};
    bool cached_space_vertical = false;

    bool mouse_tracked = false;
    int hover_index = -1;
    int pressed_index = -1;
    int rpressed_index = -1;
    int tip_index = -1;
    bool tip_visible = false;

    SRWLOCK probe_lock = SRWLOCK_INIT;
    HANDLE probe_event = nullptr;
    HANDLE probe_thread = nullptr;
    bool probe_stop = false;
    bool probe_pending = false;
    bool probe_in_flight = false;
    uint64_t probe_req_gen = 0;
    HWND probe_host_hwnd = nullptr;
    HWND probe_bar = nullptr;
    RECT probe_bar_rect = {};
    bool probe_vertical = false;
    bool probe_allow_classic = false;

    uint64_t probe_res_gen = 0;
    bool probe_res_valid = false;
    bool probe_res_measured = false;
    bool probe_res_popup = false;
    TaskbarGaps probe_res_gaps = {};
    Span probe_res_space = {};
    HWND probe_res_bar = nullptr;
    RECT probe_res_bar_rect = {};
    bool probe_res_vertical = false;

    ULONGLONG last_probe_req_ms = 0;
    ULONGLONG last_activity_ms = 0;
    bool probe_fg_dirty = false;
    bool cleanup_pending = false;
    ULONGLONG last_cleanup_ms = 0;
    RECT tray_rect = {};

    ComPtr<IDWriteFactory> dwrite;
    ComPtr<IDWriteTextFormat> text, bold;
    ComPtr<IDWriteTextFormat> tip_fmt;
};

// One probe and layered window per selected screen. Construct only active slots.
static TaskbarWidget *widgets[MAX_DEVICES];
static unsigned timer_users;
static int HitCapsule(const TaskbarWidget &w, int x, int y) {
    POINT pt = {w.bounds.left + x, w.bounds.top + y};
    for (size_t i = 0; i < w.count; ++i)
        if (PtInRect(&w.items[i].cell, pt)) return static_cast<int>(i);
    return -1;
}

static HWND FindSelectedTaskbar(TaskbarWidget &widget, MONITORINFOEXW &monitor) {
    auto matches = [&](HWND bar) {
        if (!bar) return false;
        monitor.cbSize = sizeof(monitor);
        HMONITOR screen = MonitorFromWindow(bar, MONITOR_DEFAULTTONEAREST);
        return GetMonitorInfoW(screen, reinterpret_cast<MONITORINFO *>(&monitor)) &&
               _wcsicmp(monitor.szDevice, widget.display) == 0;
    };
    HWND primary = FindWindowW(L"Shell_TrayWnd", nullptr);
    if (matches(primary)) return primary;
    HWND secondary = nullptr;
    while ((secondary = FindWindowExW(nullptr, secondary, L"Shell_SecondaryTrayWnd", nullptr)) != nullptr) {
        if (matches(secondary)) return secondary;
    }
    return nullptr;
}

static Span AlongTaskbar(const RECT &rect, bool vertical) {
    return vertical ? Span{rect.top, rect.bottom} : Span{rect.left, rect.right};
}

struct TaskbarChildScan {
    RECT bar;
    bool vertical;
    HWND classic_list = nullptr;
    HWND xaml_bridge = nullptr;
    LONG bridge_length = 0;
};

static BOOL CALLBACK ScanTaskbarChildren(HWND child, LPARAM result) {
    auto &scan = *reinterpret_cast<TaskbarChildScan *>(result);
    wchar_t name[64] = {};
    if (!IsWindowVisible(child) || !GetClassNameW(child, name, ARRAYSIZE(name))) return TRUE;
    const bool bridge = !wcscmp(name, L"Windows.UI.Composition.DesktopWindowContentBridge");
    if (!bridge && wcscmp(name, L"MSTaskListWClass")) return TRUE;
    RECT raw = {}, visible = {};
    if (!GetWindowRect(child, &raw) || !IntersectRect(&visible, &raw, &scan.bar)) return TRUE;
    if (bridge) {
        // Ignore small XAML islands (e.g. a clock) on a classic taskbar.
        const auto span = AlongTaskbar(visible, scan.vertical);
        const auto bar = AlongTaskbar(scan.bar, scan.vertical);
        const auto cross = AlongTaskbar(visible, !scan.vertical);
        const auto thickness = AlongTaskbar(scan.bar, !scan.vertical);
        if (span.end - span.first > scan.bridge_length &&
            span.end - span.first >= (bar.end - bar.first) / 2 &&
            cross.end - cross.first >= (thickness.end - thickness.first) / 2) {
            scan.xaml_bridge = child;
            scan.bridge_length = span.end - span.first;
        }
    } else if (!scan.classic_list) {
        scan.classic_list = child;
    }
    return TRUE;
}

// Accept clipped buttons and individual rows at any DPI. A flyout with
// only a small edge on the taskbar is not part of the strip.
static constexpr bool IsTaskbarStripRect(const RECT &raw, const RECT &bar, bool vertical) {
    if (raw.right <= raw.left || raw.bottom <= raw.top) return false;
    const long long a = vertical ? raw.left : raw.top;
    const long long b = vertical ? raw.right : raw.bottom;
    const long long lo = vertical ? bar.left : bar.top;
    const long long hi = vertical ? bar.right : bar.bottom;
    return 2 * (std::min(b, hi) - std::max(a, lo)) >= b - a;
}

static constexpr bool IsTaskbarPopup(CONTROLTYPEID type, bool strip, bool covers_bar) {
    return type == UIA_MenuControlTypeId || type == UIA_ToolTipControlTypeId ||
           (!strip && (type == UIA_MenuItemControlTypeId ||
                       (type == UIA_WindowControlTypeId && !covers_bar)));
}

/* Windows 11 把时钟、日期和通知按钮放在同一个 SystemTrayIcon 组中。
 * 只有完整控件组参与占用区计算，才能避免只排除通知按钮而漏掉时钟。 */
static constexpr bool IsSystemTrayGroup(const wchar_t *id) {
    if (!id) return false;
    for (wchar_t expected : L"SystemTrayIcon")
        if (*id++ != expected) return false;
    return true;
}

static_assert(IsSystemTrayGroup(L"SystemTrayIcon") && !IsSystemTrayGroup(L"SystemTrayIconExtra") &&
              !IsSystemTrayGroup(nullptr) && !IsSystemTrayGroup(L"TaskbarFrame"));

static constexpr bool CheckTaskbarPopupFilter() {
    constexpr RECT bar = {0, 1020, 1920, 1080};
    constexpr RECT vbar = {-96, 0, 0, 1080};
    return IsTaskbarPopup(UIA_MenuControlTypeId, true, false) &&
           IsTaskbarPopup(UIA_WindowControlTypeId, false, false) &&
           !IsTaskbarPopup(UIA_WindowControlTypeId, false, true) &&
           !IsTaskbarPopup(UIA_MenuItemControlTypeId, true, false) &&
           !IsTaskbarPopup(UIA_ButtonControlTypeId, true, false) &&
           IsTaskbarStripRect({807, 1014, 862, 1086}, bar, false) &&
           IsTaskbarStripRect({-2560, -6, -2490, 78}, {-2560, 0, 0, 72}, false) &&
           IsTaskbarStripRect({0, 1020, 60, 1050}, bar, false) &&
           IsTaskbarStripRect({0, 1050, 60, 1080}, bar, false) &&
           !IsTaskbarStripRect({1180, 940, 1360, 1055}, bar, false) &&
           IsTaskbarStripRect({-104, 200, 8, 252}, vbar, true) &&
           !IsTaskbarStripRect({-220, 300, -72, 420}, vbar, true);
}
static_assert(CheckTaskbarPopupFilter());

static Span FindClassicSpaceOnWorker(
    AccessibleObjectFromWindowFn acc_fn,
    HWND task_list,
    const RECT &bar,
    bool vertical,
    bool &measured
) {
    if (!acc_fn || !task_list) return {};
    RECT task_list_rect = {};
    if (!GetWindowRect(task_list, &task_list_rect) || !IntersectRect(&task_list_rect, &task_list_rect, &bar)) {
        return {};
    }
    Span gap = AlongTaskbar(task_list_rect, vertical);
    ComPtr<IAccessible> accessible;
    LONG count = 0;
    if (FAILED(acc_fn(task_list, OBJID_CLIENT, __uuidof(IAccessible), accessible.PutVoid())) ||
        FAILED(accessible->get_accChildCount(&count))) {
        return {};
    }

    VARIANT child = {};
    child.vt = VT_I4;
    LONG valid_items = 0;
    for (child.lVal = 1; child.lVal <= count; ++child.lVal) {
        LONG x = 0, y = 0, width = 0, height = 0;
        if (FAILED(accessible->accLocation(&x, &y, &width, &height, child))) continue;
        ++valid_items;
        RECT rect = { x, y, x + width, y + height };
        if (IntersectRect(&rect, &rect, &task_list_rect)) {
            gap.first = std::max(gap.first, AlongTaskbar(rect, vertical).end);
        }
    }
    if (count > 0 && valid_items == 0) return {};
    measured = true;
    return gap;
}

struct TaskbarInventory {
    Span occupied[256];
    size_t used = 0;
    Span apps = {};
    bool popup = false;
};

static constexpr bool HasApplicationControls(const TaskbarInventory &items) {
    return items.apps.end > items.apps.first;
}

static constexpr bool CheckApplicationInventory() {
    TaskbarInventory tray_only{};
    tray_only.used = 1;
    tray_only.occupied[0] = {2419, 2510};
    TaskbarInventory with_apps{};
    with_apps.used = 1;
    with_apps.apps = with_apps.occupied[0] = {69, 459};
    return !HasApplicationControls(tray_only) && HasApplicationControls(with_apps);
}
static_assert(CheckApplicationInventory());

static bool ReadTaskbarControls(ComPtr<IUIAutomation> &automation, HWND taskbar,
                                const RECT &bar, bool vertical, TaskbarInventory &items) {
    if (!automation && FAILED(CoCreateInstance(__uuidof(CUIAutomation), nullptr,
        CLSCTX_INPROC_SERVER, __uuidof(IUIAutomation), automation.PutVoid()))) {
        return false;
    }
    ComPtr<IUIAutomationElement> root;
    ComPtr<IUIAutomationCondition> condition;
    ComPtr<IUIAutomationCacheRequest> cache;
    ComPtr<IUIAutomationElementArray> controls;
    auto *uia = automation.Get();
    if (FAILED(uia->ElementFromHandle(taskbar, root.Put())) || !root ||
        FAILED(uia->get_ControlViewCondition(condition.Put())) ||
        FAILED(uia->CreateCacheRequest(cache.Put())) ||
        FAILED(cache->AddProperty(UIA_ControlTypePropertyId)) ||
        FAILED(cache->AddProperty(UIA_BoundingRectanglePropertyId)) ||
        FAILED(cache->AddProperty(UIA_IsOffscreenPropertyId))) {
        return false;
    }
    // Only cached properties are read below. Older providers can retain the default mode.
    cache->put_AutomationElementMode(AutomationElementMode_None);
    // Use the existing batched query. Never issue another live UIA call per button.
    using FreeString = void (WINAPI *)(BSTR);
    const auto release = reinterpret_cast<FreeString>(
        GetProcAddress(GetModuleHandleW(L"oleaut32.dll"), "SysFreeString"));
    const bool read_ids = release && SUCCEEDED(cache->AddProperty(UIA_AutomationIdPropertyId));
    if (FAILED(root->FindAllBuildCache(TreeScope_Descendants, condition.Get(), cache.Get(), controls.Put())) || !controls) {
        return false;
    }

    int count = 0;
    if (FAILED(controls->get_Length(&count))) return false;
    const LONG bar_len = vertical ? (bar.bottom - bar.top) : (bar.right - bar.left);
    for (int i = 0; i < count; ++i) {
        ComPtr<IUIAutomationElement> element;
        CONTROLTYPEID type = 0;
        BOOL offscreen = TRUE;
        RECT raw = {}, rect = {};
        if (FAILED(controls->GetElement(i, element.Put())) || !element ||
            FAILED(element->get_CachedControlType(&type)) ||
            FAILED(element->get_CachedIsOffscreen(&offscreen)) || offscreen ||
            FAILED(element->get_CachedBoundingRectangle(&raw)) ||
            !IntersectRect(&rect, &raw, &bar)) continue;
        const bool strip = IsTaskbarStripRect(raw, bar, vertical);
        // #190: a flat UIA collection cannot distinguish popup descendants
        // from real buttons underneath. Keep the last layout for this sample,
        // even for long menus. The next clean sample is applied normally.
        if (IsTaskbarPopup(type, strip, EqualRect(&rect, &bar))) {
            items.popup = true;
            return false;
        }
        if (!strip) continue;
        switch (type) {
            case UIA_GroupControlTypeId: {
                BSTR id = nullptr;
                if (!read_ids || FAILED(element->get_CachedAutomationId(&id)) || !id) continue;
                const bool tray = IsSystemTrayGroup(id);
                release(id);
                if (!tray) continue;
                break;
            }
            case UIA_ButtonControlTypeId:
            case UIA_CheckBoxControlTypeId:
            case UIA_ComboBoxControlTypeId:
            case UIA_EditControlTypeId:
            case UIA_HyperlinkControlTypeId:
            case UIA_ListItemControlTypeId:
            case UIA_MenuItemControlTypeId:
            case UIA_ProgressBarControlTypeId:
            case UIA_SliderControlTypeId:
            case UIA_SplitButtonControlTypeId:
            case UIA_TabItemControlTypeId:
            case UIA_TextControlTypeId:
                break;
            default:
                continue;
        }
        Span item_span = AlongTaskbar(rect, vertical);
        LONG item_len = item_span.end - item_span.first;
        if (bar_len > 0 && item_len * 100 >= bar_len * 85) continue;
        if (items.used == ARRAYSIZE(items.occupied)) return false;
        items.occupied[items.used++] = item_span;
        if (read_ids && type == UIA_ButtonControlTypeId) {
            BSTR id = nullptr;
            if (SUCCEEDED(element->get_CachedAutomationId(&id)) && id) {
                if (!_wcsnicmp(id, L"Appid:", 6) || !wcscmp(id, L"StartButton") ||
                    !wcscmp(id, L"SearchButton") || !wcscmp(id, L"TaskViewButton")) {
                    auto &apps = items.apps;
                    if (apps.end <= apps.first) apps = item_span;
                    apps.first = std::min(apps.first, item_span.first);
                    apps.end = std::max(apps.end, item_span.end);
                }
                release(id);
            }
        }
    }
    return true;
}

static Span FindModernSpaceOnWorker(ComPtr<IUIAutomation> &automation, HWND bar_hwnd,
                                    HWND bridge, const RECT &bar, bool vertical,
                                    bool &measured, bool &popup, TaskbarGaps &gaps, bool secondary, bool &empty) {
    TaskbarInventory items;
    bool ok = ReadTaskbarControls(automation, bar_hwnd, bar, vertical, items);
    // #191: the shell root may expose only the tray. Retain those spans when
    // adding the bridge's buttons. UIA returns screen coordinates for both.
    if (bridge && !items.popup && (ok || !items.used) && items.apps.end <= items.apps.first) {
        const bool root_ok = ok;
        const size_t prior = items.used;
        const bool bridge_ok = ReadTaskbarControls(automation, bridge, bar, vertical, items);
        /* 托盘控件组不是应用按钮；桥接列表即使为空，也不能阻止回退。 */
        empty = root_ok && bridge_ok && !HasApplicationControls(items) && !items.popup;
        ok = bridge_ok && items.used > prior;
    } else {
        empty = ok && !HasApplicationControls(items) && !items.popup;
    }
    popup = items.popup;
    /* 缺少应用控件时，托盘左侧不能视为可用空间。保留旧布局或走副屏回退，
     * 避免周期探测重新采用会遮挡应用图标的 UIA gaps。 */
    if (secondary && empty) {
        // Preserve known shell rectangles even when no app button was exposed.
        // The worker intersects them with the classic fallback below.
        for (size_t i = 0; i < items.used; ++i) gaps.items[gaps.count++] = items.occupied[i];
        return {};
    }
    if (!ok || !items.used) return {};
    gaps.apps = items.apps;
    auto *occupied = items.occupied;
    const size_t used = items.used;
    std::sort(occupied, occupied + used, [](Span a, Span b) { return a.first < b.first; });
    Span full = AlongTaskbar(bar, vertical);
    Span best = {};
    LONG first = full.first;
    for (size_t i = 0; i <= used; ++i) {
        LONG end = i < used ? occupied[i].first : full.end;
        if (end > first) gaps.items[gaps.count++] = { first, end };
        if (end - first >= best.end - best.first) best = { first, end };
        if (i < used) first = std::max(first, occupied[i].end);
    }
    measured = true;
    return best;
}

/* 横向副屏的 XAML 桥接窗口可能只返回空控件列表。此时按应用列表左侧和
 * 任务栏厚度估算安全区，并至少为时钟预留三个任务栏厚度的右侧空间。
 * 竖向任务栏的时钟方向随系统布局而异，不套用此回退。 */
static constexpr Span SecondaryFallback(Span bar, Span list, LONG thickness, bool vertical) {
    if (vertical || thickness <= 0 || list.end <= list.first ||
        list.first < bar.first || list.end > bar.end) return {};
    const LONG middle = bar.first + (bar.end - bar.first) / 2;
    const LONG start = std::max(list.end + 4 * thickness, middle + (list.end - list.first) / 2 + 2 * thickness);
    const LONG end = bar.end - 3 * thickness;
    return end > start ? Span{start, end} : Span{};
}

static_assert(SecondaryFallback({0, 2560}, {69, 459}, 60, false).first >= 624 &&
              SecondaryFallback({0, 2560}, {69, 459}, 60, false).end <= 2419 &&
              SecondaryFallback({-2560, 0}, {-2491, -2101}, 60, false).end == -180 &&
              SecondaryFallback({0, 1024}, {64, 850}, 60, false).end == 0 &&
              SecondaryFallback({0, 1080}, {24, 1056}, 48, true).end == 0);

/* 回退安全区必须替换原 UIA gaps；否则 FreeSpace 仍会使用未识别应用区域。 */
static constexpr TaskbarGaps MakeFallbackGaps(Span space, Span apps) {
    TaskbarGaps gaps = {};
    gaps.apps = apps;
    if (space.end > space.first) {
        gaps.items[0] = space;
        gaps.count = 1;
    }
    return gaps;
}

static constexpr Span LimitSecondaryFallback(Span space, const TaskbarGaps &occupied) {
    for (size_t i = 0; i < occupied.count; ++i) {
        const Span used = occupied.items[i];
        if (used.end <= space.first || used.first >= space.end) continue;
        if (used.first <= space.first) space.first = used.end;
        else space.end = used.first;
    }
    return space.end > space.first ? space : Span{};
}

static constexpr bool CheckFallbackGaps() {
    constexpr auto fallback = MakeFallbackGaps({1595, 2380}, {69, 459});
    constexpr auto empty = MakeFallbackGaps({}, {});
    constexpr TaskbarGaps tray = {{{2290,2560}},1};
    return LimitSecondaryFallback(fallback.items[0], tray).end == 2290 &&
           LimitSecondaryFallback({2300,2350}, tray).end == 0 &&
           fallback.count == 1 && fallback.items[0].first == 1595 &&
           fallback.items[0].end == 2380 && fallback.apps.first == 69 &&
           fallback.apps.end == 459 && empty.count == 0;
}
static_assert(CheckFallbackGaps());

static DWORD WINAPI TaskbarProbeThreadProc(LPVOID ctx) {
    auto &widget = *static_cast<TaskbarWidget *>(ctx);
    HRESULT co_hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    bool com_init = SUCCEEDED(co_hr);

    {
        ComPtr<IUIAutomation> automation;
        HMODULE oleacc_mod = nullptr;
        AccessibleObjectFromWindowFn acc_fn = nullptr;

        for (;;) {
            // Keep the client across the 30 s fallback. Per-query UIA elements and
            // caches are local to ReadTaskbarControls and already released.
            if (WaitForSingleObject(widget.probe_event, INFINITE) != WAIT_OBJECT_0) break;

            HWND bar = nullptr;
            RECT bar_rect = {};
            bool vertical = false;
            bool allow_classic = false;
            uint64_t gen = 0;
            HWND host_hwnd = nullptr;
            bool stop = false;

            AcquireSRWLockExclusive(&widget.probe_lock);
            if (widget.probe_stop) {
                stop = true;
                widget.probe_pending = false;
                widget.probe_in_flight = false;
            } else if (widget.probe_pending) {
                bar = widget.probe_bar;
                bar_rect = widget.probe_bar_rect;
                vertical = widget.probe_vertical;
                allow_classic = widget.probe_allow_classic;
                gen = widget.probe_req_gen;
                host_hwnd = widget.probe_host_hwnd;
                widget.probe_pending = false;
                widget.probe_in_flight = true;
            }
            ReleaseSRWLockExclusive(&widget.probe_lock);

            if (stop) break;
            if (!bar) continue;

            TaskbarGaps gaps = {};
            bool measured = false, popup = false;
            Span space = {};
            TaskbarChildScan scan{bar_rect, vertical};
            EnumChildWindows(bar, ScanTaskbarChildren, reinterpret_cast<LPARAM>(&scan));
            bool empty = false;
            if (scan.xaml_bridge || !scan.classic_list)
                space = FindModernSpaceOnWorker(automation, bar, scan.xaml_bridge, bar_rect,
                                                vertical, measured, popup, gaps, allow_classic, empty);
            if (allow_classic && empty) {
                const auto occupied = gaps;
                gaps = {};
                RECT list = {}, visible = {};
                if (scan.xaml_bridge && scan.classic_list &&
                    GetWindowRect(scan.classic_list, &list) && IntersectRect(&visible, &list, &bar_rect)) {
                    const auto cross = AlongTaskbar(bar_rect, !vertical);
                    space = SecondaryFallback(AlongTaskbar(bar_rect, vertical),
                                              AlongTaskbar(visible, vertical), cross.end - cross.first, vertical);
                    space = LimitSecondaryFallback(space, occupied);
                    gaps = MakeFallbackGaps(space, AlongTaskbar(visible, vertical));
                    measured = true;
                }
            }
            if (!measured && scan.classic_list && !scan.xaml_bridge) {
                if (!oleacc_mod) {
                    oleacc_mod = LoadLibraryW(L"oleacc.dll");
                    if (oleacc_mod) {
                        acc_fn = reinterpret_cast<AccessibleObjectFromWindowFn>(
                            GetProcAddress(oleacc_mod, "AccessibleObjectFromWindow"));
                    }
                }
                if (acc_fn) {
                    space = FindClassicSpaceOnWorker(acc_fn, scan.classic_list, bar_rect, vertical, measured);
                }
            }
            if (!measured && scan.classic_list && !scan.xaml_bridge)
                space = FindModernSpaceOnWorker(automation, bar, nullptr, bar_rect,
                                                vertical, measured, popup, gaps, false, empty);

            bool post = false;
            AcquireSRWLockExclusive(&widget.probe_lock);
            widget.probe_in_flight = false;
            if (!widget.probe_stop && gen == widget.probe_req_gen) {
                if (popup) {
                    widget.probe_res_popup = true;
                } else {
                    widget.probe_res_popup = false;
                    widget.probe_res_gen = gen;
                    widget.probe_res_space = space;
                    widget.probe_res_measured = measured;
                    widget.probe_res_gaps = gaps;
                    widget.probe_res_bar = bar;
                    widget.probe_res_bar_rect = bar_rect;
                    widget.probe_res_vertical = vertical;
                    widget.probe_res_valid = true;
                    post = (host_hwnd != nullptr);
                }
            }
            bool more = (!widget.probe_stop && widget.probe_pending);
            ReleaseSRWLockExclusive(&widget.probe_lock);

            if (post) {
                PostMessageW(host_hwnd, WM_APP_TASKBAR_PROBE_DONE, 0, 0);
            }
            if (more) {
                SetEvent(widget.probe_event);
            }
        }

        automation.Reset();
        if (oleacc_mod) {
            FreeLibrary(oleacc_mod);
        }
    }

    if (com_init) {
        CoUninitialize();
    }
    return 0;
}

static bool RequestAsyncProbe(TaskbarWidget &widget, HWND bar,
                              const RECT &bar_rect, bool vertical) {
    if (!bar) return false;

    if (widget.probe_thread) {
        if (WaitForSingleObject(widget.probe_thread, 0) == WAIT_OBJECT_0) {
            CloseHandle(widget.probe_thread);
            widget.probe_thread = nullptr;
        }
    }

    if (!widget.probe_event) {
        widget.probe_event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (!widget.probe_event) return false;
    }

    if (!widget.probe_thread) {
        AcquireSRWLockExclusive(&widget.probe_lock);
        widget.probe_stop = false;
        widget.probe_pending = false;
        widget.probe_in_flight = false;
        ReleaseSRWLockExclusive(&widget.probe_lock);
        widget.probe_thread = CreateThread(nullptr, 0, TaskbarProbeThreadProc, &widget, 0, nullptr);
        if (!widget.probe_thread) return false;
    }

    bool signal = false;
    AcquireSRWLockExclusive(&widget.probe_lock);
    if (!widget.probe_stop) {
        bool target_changed = (widget.probe_bar != bar ||
                               !EqualRect(&widget.probe_bar_rect, &bar_rect) ||
                               widget.probe_vertical != vertical);
        if (target_changed || (!widget.probe_in_flight && !widget.probe_pending)) {
            widget.probe_host_hwnd = GetState().host_hwnd;
            widget.probe_bar = bar;
            widget.probe_bar_rect = bar_rect;
            widget.probe_vertical = vertical;
            wchar_t cls[48] = {};
            widget.probe_allow_classic = !vertical && GetClassNameW(bar, cls, ARRAYSIZE(cls)) &&
                                         !wcscmp(cls, L"Shell_SecondaryTrayWnd");
            widget.probe_res_popup = false;
            widget.probe_req_gen++;
            widget.probe_pending = true;
            signal = true;
        }
    }
    ReleaseSRWLockExclusive(&widget.probe_lock);

    if (signal) {
        widget.last_probe_req_ms = GetTickCount64();
        SetEvent(widget.probe_event);
    }
    return signal;
}

static void StopProbeWorker(TaskbarWidget &widget) {
    AcquireSRWLockExclusive(&widget.probe_lock);
    widget.probe_stop = true;
    widget.probe_pending = false;
    widget.probe_res_valid = false;
    widget.probe_res_popup = false;
    widget.probe_req_gen++;
    ReleaseSRWLockExclusive(&widget.probe_lock);

    if (widget.probe_event) {
        SetEvent(widget.probe_event);
    }

    if (widget.probe_thread) {
        if (WaitForSingleObject(widget.probe_thread, 250u) == WAIT_OBJECT_0) {
            CloseHandle(widget.probe_thread);
            widget.probe_thread = nullptr;
            if (widget.probe_event) {
                CloseHandle(widget.probe_event);
                widget.probe_event = nullptr;
            }
        }
    } else if (widget.probe_event) {
        CloseHandle(widget.probe_event);
        widget.probe_event = nullptr;
    }
}

static void SetHostRefreshTimer(TaskbarWidget &widget, bool enable) {
    HWND host = GetState().host_hwnd;
    if (enable) {
        if (host && !widget.host_timer_active) {
            if (timer_users || SetTimer(host, kHostTimerRefresh, 750u, nullptr) != 0) {
                ++timer_users;
                widget.host_timer_active = true;
            }
        }
    } else if (widget.host_timer_active) {
        if (!--timer_users && host) {
            KillTimer(host, kHostTimerRefresh);
        }
        widget.host_timer_active = false;
    }
}

static bool EnsureRenderResources(TaskbarWidget &widget, bool tooltip = false) {
    widget.cleanup_pending = true;
    bool regular = false, bold = false;
    if (!tooltip) {
        for (size_t i = 0; i < widget.count; ++i) {
            const auto &item = widget.items[i];
            if (item.is_logo || !item.prefs.capsule_numbers || IsRectEmpty(&item.cell)) continue;
            if (item.prefs.capsule_bold) bold = true;
            else regular = true;
        }
        if (!regular && !bold) return true;
    }
    if (!widget.dwrite && FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
        reinterpret_cast<IUnknown **>(widget.dwrite.Put())))) return false;
    if (regular && !widget.text && !CreateOctansTextFormat(widget.dwrite.Get(), DWRITE_FONT_WEIGHT_REGULAR, 12.0f,
            DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_FONT_STRETCH_NORMAL, false, widget.text)) return false;
    if (bold && !widget.bold && !CreateOctansTextFormat(widget.dwrite.Get(), DWRITE_FONT_WEIGHT_SEMI_BOLD, 12.f,
            DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_FONT_STRETCH_NORMAL, false, widget.bold)) return false;
    if (tooltip && !widget.tip_fmt) {
        if (CreateOctansTextFormat(widget.dwrite.Get(), DWRITE_FONT_WEIGHT_REGULAR, 11.8f,
                DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_FONT_STRETCH_NORMAL, false, widget.tip_fmt)) {
            widget.tip_fmt->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
            widget.tip_fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
        }
    }
    return true;
}

static RECT GetCapsuleScreenRect(TaskbarWidget &widget, int idx) {
    return idx >= 0 && static_cast<size_t>(idx) < widget.count ? widget.items[idx].cell : RECT{};
}

static void HideCapsuleTooltip(TaskbarWidget &widget) {
    if (widget.window) {
        KillTimer(widget.window, kTimerTooltip);
    }
    widget.tip_index = -1;
    if (widget.tip_visible && widget.tip_window) {
        ShowWindow(widget.tip_window, SW_HIDE);
    }
    widget.tip_visible = false;
}

static bool EnsureTooltipWindow(TaskbarWidget &widget) {
    if (widget.tip_window) return true;
    static const wchar_t *kTipClass = L"OctansTaskbarTip";
    static bool registered = false;
    HINSTANCE instance = GetModuleHandleW(nullptr);
    if (!registered) {
        WNDCLASSW wc = {};
        wc.lpfnWndProc = DefWindowProcW;
        wc.hInstance = instance;
        wc.lpszClassName = kTipClass;
        registered = RegisterClassW(&wc) != 0;
        if (!registered) return false;
    }
    widget.tip_window = CreateWindowExW(
        WS_EX_TOOLWINDOW | WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOPMOST,
        kTipClass, L"", WS_POPUP, 0, 0, 0, 0, GetState().host_hwnd, nullptr, instance, nullptr);
    if (widget.tip_window) {
        DisableWindowIme(widget.tip_window);
    }
    return widget.tip_window != nullptr;
}

static void ShowCapsuleTooltip(TaskbarWidget &widget, int idx) {
    if (idx < 0 || static_cast<size_t>(idx) >= widget.visible ||
        IsRectEmpty(&widget.items[idx].cell) || GetState().modal_open || !widget.has_layout) {
        HideCapsuleTooltip(widget);
        return;
    }
    const wchar_t *tip_txt = widget.items[idx].tooltip;
    if (!tip_txt[0]) tip_txt = L"Octans";
    if (!EnsureRenderResources(widget, true) || !widget.tip_fmt || !EnsureTooltipWindow(widget)) return;

    UINT dpi = widget.dpi >= 72 ? widget.dpi : 96;
    float scale = static_cast<float>(dpi) / 96.0f;
    UINT32 len = static_cast<UINT32>(wcslen(tip_txt));

    ComPtr<IDWriteTextLayout> layout;
    if (FAILED(widget.dwrite->CreateTextLayout(tip_txt, len, widget.tip_fmt.Get(), 260.0f, 180.0f, layout.Put()))) {
        return;
    }
    DWRITE_TEXT_METRICS tm = {};
    if (FAILED(layout->GetMetrics(&tm))) return;

    const float pad_x = 10.0f;
    const float pad_y = 6.5f;
    float dip_w = ceilf(std::max(tm.widthIncludingTrailingWhitespace, 32.0f) + pad_x * 2.0f);
    float dip_h = ceilf(std::max(tm.height, 14.0f) + pad_y * 2.0f);
    SIZE size = {
        static_cast<LONG>(ceilf(dip_w * scale)),
        static_cast<LONG>(ceilf(dip_h * scale))
    };
    if (size.cx < 2 || size.cy < 2) return;

    BITMAPINFO bitmap = {};
    bitmap.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bitmap.bmiHeader.biWidth = size.cx;
    bitmap.bmiHeader.biHeight = -size.cy;
    bitmap.bmiHeader.biPlanes = 1;
    bitmap.bmiHeader.biBitCount = 32;
    bitmap.bmiHeader.biCompression = BI_RGB;
    void *pixels = nullptr;
    HDC dc = CreateCompatibleDC(nullptr);
    if (!dc) return;
    HBITMAP dib = CreateDIBSection(dc, &bitmap, DIB_RGB_COLORS, &pixels, nullptr, 0);
    if (!dib) { DeleteDC(dc); return; }
    HGDIOBJ prev = SelectObject(dc, dib);

    D2D1_RENDER_TARGET_PROPERTIES props = {};
    props.type = D2D1_RENDER_TARGET_TYPE_SOFTWARE;
    props.pixelFormat = { DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED };
    props.dpiX = props.dpiY = static_cast<float>(dpi);
    RECT surface = { 0, 0, size.cx, size.cy };
    ComPtr<ID2D1DCRenderTarget> target;
    ComPtr<ID2D1SolidColorBrush> brush;
    bool ok = false;
    if (SUCCEEDED(CreateTrayRenderTarget(props, target.Put())) &&
        SUCCEEDED(target->BindDC(dc, &surface)) &&
        SUCCEEDED(target->CreateSolidColorBrush(HexColor(0xFFFFFF), brush.Put()))) {
        bool dk = DeviceDark(widget.items[idx].device_id);
        ThemePalette pal = GetThemePalette(dk);
        target->BeginDraw();
        target->Clear(MakeColor(0, 0, 0, 0));
        target->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        target->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        ApplyCrispTextRenderingParams(widget.dwrite.Get(), target.Get());

        brush->SetColor(dk ? HexColor(0x232328, 0.97f) : HexColor(0xFFFFFF, 0.98f));
        target->FillRoundedRectangle(MakeRoundedRect(MakeRect(0.0f, 0.0f, dip_w, dip_h), 8.0f, 8.0f), brush.Get());

        brush->SetColor(dk ? MakeColor(1, 1, 1, 0.14f) : MakeColor(0, 0, 0, 0.10f));
        target->DrawRoundedRectangle(
            MakeRoundedRect(MakeRect(0.5f, 0.5f, dip_w - 0.5f, dip_h - 0.5f), 7.5f, 7.5f),
            brush.Get(), 1.0f);

        brush->SetColor(pal.text_primary);
        target->DrawTextLayout(MakePt(pad_x, pad_y), layout.Get(), brush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);

        if (SUCCEEDED(target->EndDraw())) {
            RECT cap_rc = GetCapsuleScreenRect(widget, idx);
            int margin = MulDiv(6, dpi, 96);
            int gap_px = MulDiv(8, dpi, 96);
            int x = 0, y = 0;
            LONG mon_mid_x = (widget.monitor_rect.left + widget.monitor_rect.right) / 2;
            LONG mon_mid_y = (widget.monitor_rect.top + widget.monitor_rect.bottom) / 2;

            if (widget.vertical) {
                y = (cap_rc.top + cap_rc.bottom - size.cy) / 2;
                if (widget.bar_rect.left < mon_mid_x) {
                    x = widget.bar_rect.right + gap_px;
                } else {
                    x = widget.bar_rect.left - gap_px - size.cx;
                }
            } else {
                x = (cap_rc.left + cap_rc.right - size.cx) / 2;
                if (widget.bar_rect.top < mon_mid_y) {
                    y = widget.bar_rect.bottom + gap_px;
                } else {
                    y = widget.bar_rect.top - gap_px - size.cy;
                }
            }
            if (x + size.cx > widget.monitor_rect.right - margin) x = widget.monitor_rect.right - margin - size.cx;
            if (x < widget.monitor_rect.left + margin) x = widget.monitor_rect.left + margin;
            if (y + size.cy > widget.monitor_rect.bottom - margin) y = widget.monitor_rect.bottom - margin - size.cy;
            if (y < widget.monitor_rect.top + margin) y = widget.monitor_rect.top + margin;

            POINT at = { x, y };
            POINT origin = {};
            BLENDFUNCTION blend = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
            ok = UpdateLayeredWindow(widget.tip_window, nullptr, &at, &size, dc, &origin, 0, &blend, ULW_ALPHA) != FALSE;
            if (ok) {
                SetWindowPos(widget.tip_window, HWND_TOPMOST, 0, 0, 0, 0,
                             SWP_SHOWWINDOW | SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE);
            }
        }
    }
    brush.Reset();
    target.Reset();
    SelectObject(dc, prev);
    DeleteObject(dib);
    DeleteDC(dc);

    if (ok) {
        widget.tip_index = idx;
        widget.tip_visible = true;
    }
}

// Reserve only the pixels actually used. Adjacent capsules share one margin.
static constexpr Span LargestGap(const TaskbarGaps &gaps) {
    Span best = {};
    for (size_t i = 0; i < gaps.count; ++i) {
        const auto g = gaps.items[i];
        if (g.end - g.first >= best.end - best.first) best = g;
    }
    return best;
}

static constexpr void Reserve(TaskbarGaps &gaps, Span taken) {
    for (size_t i = 0; i < gaps.count; ++i) {
        const Span g = gaps.items[i];
        if (taken.first < g.first || taken.end > g.end) continue;
        gaps.items[i].end = taken.first;
        if (gaps.count < ARRAYSIZE(gaps.items)) {
            for (size_t j = gaps.count++; j > i + 1; --j) gaps.items[j] = gaps.items[j - 1];
            gaps.items[i + 1] = {taken.end, g.end};
        }
        break;
    }
}

static constexpr bool CheckSeparateCapsules() {
    TaskbarGaps gaps = {{{0,400},{620,1000}},2};
    Reserve(gaps, {4,72});
    Reserve(gaps, {966,996});
    return gaps.count == 4 && LargestGap(gaps).first == 620 &&
        PreferredEnd({0,1000}, LargestGap(gaps), 68, 4, 0, gaps) == 144 &&
        PreferredEnd({0,1000}, LargestGap(gaps), 68, 4, kPositionScale, gaps) == 962;
}
static_assert(CheckSeparateCapsules());

static bool PreviewMatches(const TaskbarWidget &w, const BatteryCapsule &item) {
    return !w.preview_id[0] || !strcmp(w.preview_id, item.device_id);
}

static int OptionFor(const TaskbarWidget &w, const BatteryCapsule &item, unsigned field, int saved) {
    return w.preview_field == field && PreviewMatches(w, item) ? w.preview_value : saved;
}

static int GapFor(const TaskbarWidget &w, const BatteryCapsule &item) {
    return OptionFor(w, item, DISP_GAP, item.prefs.capsule_gap);
}

// Only the horizontal text box has extra side bearings to tighten.
static constexpr int GapOffset(bool vertical, int gap) {
    return (vertical && gap < 0 ? 0 : gap) - kDefaultCapsuleGap;
}

// Keep the original text area at every spacing, including bold 100%.
static constexpr int CapsuleLength(bool digits, bool vertical, int gap) {
    return digits ? (vertical ? 39 : 68) + GapOffset(vertical, gap) : 30;
}
static_assert(CapsuleLength(true, false, kDefaultCapsuleGap) == 68 &&
              CapsuleLength(true, true, kDefaultCapsuleGap) == 39 &&
              CapsuleLength(true, false, kMinCapsuleGap) == 60 &&
              CapsuleLength(true, true, kMinCapsuleGap) == CapsuleLength(true, true, 0) &&
              CapsuleLength(false, false, kMaxCapsuleGap) == 30 &&
              CapsuleLength(true, false, kMaxCapsuleGap) - CapsuleLength(true, false, 0) == kMaxCapsuleGap);

static int PositionFor(const TaskbarWidget &w, const BatteryCapsule &item) {
    if (w.preview_position >= 0 && PreviewMatches(w, item)) return w.preview_position;
    switch (item.prefs.capsule_anchor) {
        case ANCHOR_FIRST: return 0;
        case ANCHOR_BEFORE_APPS: return kBeforeApps;
        case ANCHOR_AFTER_APPS: return kAfterApps;
        case ANCHOR_LAST: return kPositionScale;
        case ANCHOR_CUSTOM: return item.prefs.capsule_position;
        default: return -1;
    }
}

/* 系统托盘窗口的矩形可能比 UIA 控件组更宽；排除它可覆盖通知区折叠
 * 或自动化树暂时缺失的情况，保证电量标签不会盖住应用图标和系统时钟。 */
static constexpr void ExcludeTray(TaskbarGaps &gaps, Span tray) {
    if (tray.end <= tray.first) return;
    for (size_t index = 0; index < gaps.count; ++index) {
        auto &space = gaps.items[index];
        if (space.end <= tray.first || space.first >= tray.end) continue;
        if (tray.first <= space.first) space.first = std::min(space.end, tray.end);
        else space.end = tray.first;
    }
}

static constexpr bool CheckClockClearance() {
    TaskbarGaps gaps = {{{624, 2510}, {2545, 2560}}, 2};
    ExcludeTray(gaps, {2419, 2510});
    if (PreferredEnd({0, 2560}, LargestGap(gaps), 165, 5, kPositionScale, gaps) != 2414) return false;
    TaskbarGaps left = {{{-1920, -800}, {-500, 0}}, 2};
    ExcludeTray(left, {-1920, -1670});
    return PreferredEnd({-1920, 0}, LargestGap(left), 165, 5, 0, left) == -1500;
}

static_assert(CheckClockClearance());

static TaskbarGaps FreeSpace(const TaskbarWidget &w) {
    auto gaps = w.cached_gaps;
    if (!gaps.count) gaps.items[gaps.count++] = w.cached_space;
    RECT tray = {};
    if (IntersectRect(&tray, &w.bar_rect, &w.tray_rect))
        ExcludeTray(gaps, AlongTaskbar(tray, w.cached_space_vertical));
    return gaps;
}

static void EndMotion(TaskbarWidget &w) {
    if (w.motion_start && w.window) KillTimer(w.window, kTimerPlacement);
    if (w.moving_opacity != 255) w.dirty = true;
    w.motion_start = 0;
    w.moving_opacity = 255;
    w.preset_changed = false;
}

// A switch across occupied pixels fades out at the old anchor, then in at the new one.
// A short move within one empty interval can safely slide without crossing an app.
static RECT PlacementFrame(TaskbarWidget &w) {
    const float t = std::min(1.f, static_cast<float>(GetTickCount64() - w.motion_start) / 140.f);
    const float eased = t * t * (3.f - 2.f * t);
    w.moving_opacity = w.cross_gap ? static_cast<int>(255 * fabsf(2 * t - 1)) : 255;
    RECT bounds = {};
    for (size_t i = 0; i < w.count; ++i) {
        auto &item = w.items[i];
        if (w.cross_gap) item.cell = t < .5f ? item.from : item.to;
        else {
            item.cell = item.from;
            OffsetRect(&item.cell, lroundf((item.to.left - item.from.left) * eased),
                       lroundf((item.to.top - item.from.top) * eased));
        }
        UnionRect(&bounds, &bounds, &item.cell);
    }
    if (t >= 1.f) EndMotion(w);
    return bounds;
}

static RECT PlaceCapsules(TaskbarWidget &w, bool vertical, UINT dpi, LONG thickness, int gap) {
    RECT bounds = {};
    auto gaps = FreeSpace(w);
    const Span bar = AlongTaskbar(w.bar_rect, vertical);
    LONG lengths[MAX_DEVICES] = {};
    RECT cells[MAX_DEVICES] = {};
    bool placed[MAX_DEVICES] = {};
    for (size_t i = 0; i < w.count; ++i) {
        const bool digits = !w.items[i].is_logo && w.items[i].prefs.capsule_numbers;
        lengths[i] = MulDiv(CapsuleLength(digits, vertical, GapFor(w, w.items[i])), dpi, 96);
    }
    const auto available = gaps;
    const char *moving_id = w.preview_position >= 0 ? w.preview_id : w.moving_id;
    // Automatic groups keep their pinned order. A locally moved device uses
    // the remaining gaps so the other devices stay put during a drag.
    for (int pass = 0; pass < 3; ++pass) {
        for (size_t i = 0; i < w.count; ++i) {
            if (placed[i]) continue;
            const int pos = PositionFor(w, w.items[i]);
            const bool moving = moving_id[0] && !strcmp(w.items[i].device_id, moving_id);
            if (pass != (moving ? 2 : pos < 0 ? 0 : 1)) continue;
            const Span space = LargestGap(gaps);
            LONG extent = 0;
            size_t group[MAX_DEVICES], n = 0;
            for (size_t j = i; j < w.count; ++j) {
                if (placed[j] || PositionFor(w, w.items[j]) != pos) continue;
                if (!moving && moving_id[0] && !strcmp(w.items[j].device_id, moving_id)) continue;
                LONG next = extent + (n ? gap : 0) + lengths[j];
                if (next + 2 * gap > space.end - space.first) break;
                group[n++] = j;
                extent = next;
                if (moving) break;
            }
            if (!n) continue;
            LONG end = PreferredEnd(bar, space, extent, gap, pos, gaps);
            LONG start = end - extent;
            Reserve(gaps, {start,end});
            for (size_t k = 0; k < n; ++k) {
                size_t j = group[k];
                placed[j] = true;
                const auto &item = w.items[j];
                LONG cross = vertical ? std::min<LONG>(MulDiv(item.is_logo || !item.prefs.capsule_numbers ? 36 : 54, dpi, 96),
                                                        thickness - MulDiv(6, dpi, 96)) : MulDiv(26, dpi, 96);
                LONG a = (vertical ? w.bar_rect.left : w.bar_rect.top) + (thickness - cross) / 2;
                cells[j] = vertical ? RECT{a,start,a+cross,start+lengths[j]}
                                    : RECT{start,a,start+lengths[j],a+cross};
                UnionRect(&bounds, &bounds, &cells[j]);
                start += lengths[j] + gap;
            }
        }
    }
    const bool animate = w.preset_changed && w.has_layout && w.dpi == dpi && w.vertical == vertical &&
                         w.preview_position < 0 && w.visible == w.count && ClientAnimationsEnabled();
    EndMotion(w);
    if (animate) {
        bool moved = false, safe = true;
        w.cross_gap = false;
        for (size_t i = 0; i < w.count; ++i) {
            auto &item = w.items[i];
            item.from = item.cell;
            item.to = cells[i];
            if (EqualRect(&item.to, &item.from)) continue;
            moved = true;
            const Span a = AlongTaskbar(item.from, vertical), b = AlongTaskbar(item.to, vertical);
            if (IsRectEmpty(&item.from) || IsRectEmpty(&item.to) || a.end-a.first != b.end-b.first) safe = false;
            bool same_gap = false;
            const auto &free = available;
            for (size_t j = 0; j < free.count; ++j) {
                if (free.items[j].first <= std::min(a.first, b.first) &&
                    free.items[j].end >= std::max(a.end, b.end)) same_gap = true;
            }
            if (!same_gap || abs(a.first - b.first) > MulDiv(240, dpi, 96)) w.cross_gap = true;
            for (size_t j = 0; j < i; ++j) {
                if ((AlongTaskbar(w.items[j].cell, vertical).first < a.first) !=
                    (AlongTaskbar(cells[j], vertical).first < b.first)) w.cross_gap = true;
            }
        }
        if (safe && moved && SetTimer(w.window, kTimerPlacement, 15, nullptr)) {
            w.motion_start = GetTickCount64();
            HideCapsuleTooltip(w);
            return PlacementFrame(w);
        }
    }
    for (size_t i = 0; i < w.count; ++i) {
        // The layered window retains its pixels when the entire group moves.
        // Compare each cell in local coordinates, including visibility changes.
        RECT translated = w.items[i].cell;
        if (!IsRectEmpty(&translated))
            OffsetRect(&translated, bounds.left - w.bounds.left, bounds.top - w.bounds.top);
        if (!EqualRect(&cells[i], &translated)) w.dirty = true;
        w.items[i].cell = cells[i];
    }
    return bounds;
}

static unsigned VisibleMask(const TaskbarWidget &w) {
    unsigned mask = 0;
    for (size_t i = 0; i < w.count; ++i)
        if (!IsRectEmpty(&w.items[i].cell)) mask |= 1u << i;
    return mask;
}

static int Transparency(const TaskbarWidget &w, const BatteryCapsule &item) {
    if (!item.prefs.capsule_background) return 100;
    return OptionFor(w, item, DISP_TRANSPARENCY, item.prefs.capsule_transparency);
}

static bool CapsuleDark(const TaskbarWidget &w, const BatteryCapsule &item) {
    return item.prefs.theme_mode == THEME_MODE_SYSTEM ? w.ink_dark : item.prefs.theme_mode == THEME_MODE_DARK;
}

static bool ContentDark(const TaskbarWidget &w, const BatteryCapsule &item) {
    return Transparency(w, item) >= 50 ? w.ink_dark : CapsuleDark(w, item);
}

// A negative gap consumes the unused space in the 39 DIP label box. Keep
// the visible pair centered without changing the hit area as the battery drains.
static constexpr float CompactMargin(float width, float icon, float text, int gap) {
    const float space = std::max(1.f, (39.f - text) * .5f + gap);
    return (width - icon - space - text) * .5f;
}
static_assert(CompactMargin(60, 17, 30, -6) == 6.f &&
              CompactMargin(60, 17, 23, -6) == 9.f);

static bool DrawWidget(TaskbarWidget &widget, const RECT &bounds, int icon_px,
                       size_t visible, UINT dpi, bool vertical) {
    if (!EnsureRenderResources(widget)) return false;
    SIZE size = { bounds.right - bounds.left, bounds.bottom - bounds.top };
    if (size.cx < 2 || size.cy < 2) return false;
    BITMAPINFO bitmap = {};
    bitmap.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bitmap.bmiHeader.biWidth = size.cx;
    bitmap.bmiHeader.biHeight = -size.cy;
    bitmap.bmiHeader.biPlanes = 1;
    bitmap.bmiHeader.biBitCount = 32;
    bitmap.bmiHeader.biCompression = BI_RGB;
    void *pixels = nullptr;
    HDC dc = CreateCompatibleDC(nullptr);
    if (!dc) return false;
    HBITMAP dib = CreateDIBSection(dc, &bitmap, DIB_RGB_COLORS, &pixels, nullptr, 0);
    if (!dib) { DeleteDC(dc); return false; }
    HGDIOBJ previous = SelectObject(dc, dib);
    bool drawn = false;

    D2D1_RENDER_TARGET_PROPERTIES props = {};
    props.type = D2D1_RENDER_TARGET_TYPE_SOFTWARE;
    props.pixelFormat = { DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED };
    props.dpiX = props.dpiY = static_cast<float>(dpi);
    RECT surface = { 0, 0, size.cx, size.cy };
    ComPtr<ID2D1DCRenderTarget> target;
    ComPtr<ID2D1SolidColorBrush> brush;
    if (SUCCEEDED(CreateTrayRenderTarget(props, target.Put())) &&
        SUCCEEDED(target->BindDC(dc, &surface)) &&
        SUCCEEDED(target->CreateSolidColorBrush(HexColor(0xFFFFFF), brush.Put()))) {
        const float to_dip = 96.0f / static_cast<float>(dpi);
        int icon_left[MAX_DEVICES] = {};
        target->BeginDraw();
        target->Clear(MakeColor(0, 0, 0, 0));
        target->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        target->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        for (size_t i = 0; i < visible; ++i) {
            BatteryCapsule &item = widget.items[i];
            bool hovered = (static_cast<int>(i) == widget.hover_index);
            if (IsRectEmpty(&item.cell)) continue;
            const bool ink_dark = ContentDark(widget, item);
            if (item.rendered_px != icon_px || item.rendered_dark != ink_dark) {
                HICON sharp = RenderCapsuleIcon(item.device_id, icon_px, ink_dark, item.ink);
                if (sharp) {
                    if (item.icon) DestroyIcon(item.icon);
                    item.icon = sharp;
                    item.rendered_px = icon_px;
                    item.rendered_dark = ink_dark;
                }
            }
            const bool dark = CapsuleDark(widget, item);
            const float alpha = (100 - Transparency(widget, item)) * 0.01f;
            const auto fill_idle = HexColor(dark ? 0x303034 : 0xF7F7F9, alpha);
            const auto fill_hov = HexColor(dark ? 0x3E3E45 : 0xEAECEF, alpha);
            const auto bd_hov = dark ? MakeColor(1, 1, 1, 0.16f * alpha) : MakeColor(0, 0, 0, 0.12f * alpha);
            const auto palette = GetThemePalette(ContentDark(widget, item));
            float x = (item.cell.left - bounds.left) * to_dip;
            float y = (item.cell.top - bounds.top) * to_dip;
            float width = (item.cell.right - item.cell.left) * to_dip;
            float height = (item.cell.bottom - item.cell.top) * to_dip;
            if (alpha <= 0.f) {
                // Layered windows pass clicks through fully transparent pixels.
                brush->SetColor(MakeColor(0, 0, 0, 1.f / 255));
                target->FillRectangle(MakeRect(x, y, x + width, y + height), brush.Get());
            } else {
                int roundness = OptionFor(widget, item, DISP_ROUNDNESS, item.prefs.capsule_roundness);
                float radius = std::min(width, height) * 0.005f * roundness;
                brush->SetColor(hovered ? fill_hov : fill_idle);
                target->FillRoundedRectangle(MakeRoundedRect(MakeRect(x, y, x + width, y + height), radius, radius), brush.Get());
                if (hovered) {
                    brush->SetColor(bd_hov);
                    target->DrawRoundedRectangle(
                        MakeRoundedRect(MakeRect(x + 0.5f, y + 0.5f, x + width - 0.5f, y + height - 0.5f),
                                        std::max(0.0f, radius - 0.5f), std::max(0.0f, radius - 0.5f)),
                        brush.Get(), 1.0f);
                }
            }
            if (!item.is_logo && item.prefs.capsule_numbers) {
                wchar_t value[12] = L"--";
                if (item.percent >= 0) _snwprintf(value, ARRAYSIZE(value) - 1, L"%d%%", item.percent);
                brush->SetColor(palette.text_primary);
                const int gap = GapFor(widget, item);
                const int offset = GapOffset(vertical, gap);
                icon_left[i] = MulDiv(6, dpi, 96);
                auto *format = item.prefs.capsule_bold ? widget.bold.Get() : widget.text.Get();
                const UINT32 length = static_cast<UINT32>(wcslen(value));
                if (!vertical && gap < 0 && item.icon) {
                    ComPtr<IDWriteTextLayout> layout;
                    DWRITE_OVERHANG_METRICS ink = {};
                    if (SUCCEEDED(widget.dwrite->CreateTextLayout(value, length, format, 39.f, height, layout.Put())) &&
                        SUCCEEDED(layout->GetOverhangMetrics(&ink))) {
                        const auto edges = item.rendered_px == icon_px ? item.ink : CapsuleInk{0, icon_px};
                        const float label = 39.f + ink.left + ink.right;
                        const float margin = CompactMargin(width, (edges.right - edges.left) * to_dip, label, gap);
                        icon_left[i] = lroundf(margin / to_dip) - edges.left;
                        target->DrawTextLayout(MakePt(x + width - margin - 39.f - ink.right, y),
                                               layout.Get(), brush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
                        continue;
                    }
                }
                D2D1_RECT_F text_bounds = vertical ? MakeRect(x, y + 20 + offset, x + width, y + height - 1)
                    : MakeRect(x + (item.icon ? 25.0f + offset : 0.0f), y, x + width - 4, y + height);
                target->DrawText(value, length, format, text_bounds, brush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
            }
        }
        if (SUCCEEDED(target->EndDraw())) {
            for (size_t i = 0; i < visible; ++i) {
                BatteryCapsule &item = widget.items[i];
                if (IsRectEmpty(&item.cell)) continue;
                HICON icon = item.icon;
                if (!icon) continue;
                const bool digits = !item.is_logo && item.prefs.capsule_numbers;
                int x = item.cell.left - bounds.left + (digits && !vertical ? icon_left[i]
                    : (item.cell.right - item.cell.left - icon_px) / 2);
                int y = item.cell.top - bounds.top + (digits && vertical ? MulDiv(3, dpi, 96)
                    : (item.cell.bottom - item.cell.top - icon_px) / 2);
                DrawIconEx(dc, x, y, icon, icon_px, icon_px, 0, nullptr, DI_NORMAL);
            }
            if (widget.moving_opacity < 255) {
                // Only fade relocated capsules. Keep the DIB premultiplied.
                GdiFlush();
                for (size_t i = 0; i < visible; ++i) {
                    const auto &item = widget.items[i];
                    if (EqualRect(&item.from, &item.to) || IsRectEmpty(&item.cell)) continue;
                    for (LONG y = item.cell.top; y < item.cell.bottom; ++y) {
                        auto *row = static_cast<BYTE *>(pixels) + 4 * ((y - bounds.top) * size.cx + item.cell.left - bounds.left);
                        for (LONG n = 0; n < (item.cell.right - item.cell.left) * 4; ++n)
                            row[n] = static_cast<BYTE>(row[n] * widget.moving_opacity / 255);
                    }
                }
            }
            POINT at = { bounds.left, bounds.top };
            POINT origin = {};
            BLENDFUNCTION blend = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
            drawn = UpdateLayeredWindow(widget.window, nullptr, &at, &size, dc, &origin, 0, &blend, ULW_ALPHA) != FALSE;
        }
    }
    brush.Reset();
    target.Reset();
    SelectObject(dc, previous);
    DeleteObject(dib);
    DeleteDC(dc);
    return drawn;
}

static bool GetWindowVisibleRect(HWND hwnd, RECT *out) {
    if (!hwnd || !out) return false;
    if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, out, sizeof(*out)))) {
        return true;
    }
    return GetWindowRect(hwnd, out) != FALSE;
}

struct FullscreenContext {
    HWND bar;
    HWND self;
    HWND tip;
    DWORD own_pid;
    RECT monitor_rect;
};

static bool IsWindowAbove(HWND top, HWND bottom) {
    HWND cur = GetWindow(bottom, GW_HWNDPREV);
    for (int steps = 0; cur && steps < 4096; ++steps) {
        if (cur == top) return true;
        cur = GetWindow(cur, GW_HWNDPREV);
    }
    return false;
}

static constexpr bool CoversMonitorRect(const RECT &rect, const RECT &monitor) {
    /* Two physical pixels of slack absorb DWM/DPI rounding while still
     * rejecting work-area-sized maximized windows. */
    const LONG slack = 2;
    return rect.left <= monitor.left + slack &&
           rect.top <= monitor.top + slack &&
           rect.right >= monitor.right - slack &&
           rect.bottom >= monitor.bottom - slack;
}

static_assert(CoversMonitorRect({-1918, 2, -2, 1078}, {-1920, 0, 0, 1080}));
static_assert(!CoversMonitorRect({-1920, 0, 0, 1080}, {0, 0, 1920, 1080}));
static_assert(!CoversMonitorRect({0, 0, 1920, 1032}, {0, 0, 1920, 1080}));

static bool IsFullscreenCandidate(HWND hwnd, const FullscreenContext &ctx) {
    if (!hwnd || hwnd == ctx.bar || hwnd == ctx.self || hwnd == ctx.tip ||
        hwnd == GetShellWindow()) {
        return false;
    }
    if (!IsWindowVisible(hwnd) || IsIconic(hwnd)) return false;
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid == ctx.own_pid) return false;
    LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if ((ex & WS_EX_TOOLWINDOW) || ((ex & WS_EX_LAYERED) && (ex & WS_EX_TRANSPARENT))) {
        return false;
    }
    if (IsZoomed(hwnd) && (GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_CAPTION) == WS_CAPTION) {
        return false;
    }
    DWORD cloaked = 0;
    if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked != 0) {
        return false;
    }
    wchar_t cls[32] = {};
    if (GetClassNameW(hwnd, cls, ARRAYSIZE(cls))) {
        if (wcscmp(cls, L"WorkerW") == 0 || wcscmp(cls, L"Progman") == 0 ||
            wcscmp(cls, L"Shell_TrayWnd") == 0 || wcscmp(cls, L"Shell_SecondaryTrayWnd") == 0) {
            return false;
        }
    }
    RECT rect = {};
    if (!GetWindowVisibleRect(hwnd, &rect) || !CoversMonitorRect(rect, ctx.monitor_rect)) {
        return false;
    }
    return true;
}

static bool IsMonitorCoveredByFullscreen(TaskbarWidget &widget, HWND bar, const RECT &monitor_rect) {
    FullscreenContext ctx = {};
    ctx.bar = bar;
    ctx.self = widget.window;
    ctx.tip = widget.tip_window;
    ctx.own_pid = GetCurrentProcessId();
    ctx.monitor_rect = monitor_rect;

    /* A fullscreen app does not have to sit above the topmost taskbar in
     * z-order. Check the foreground window and the window actually visible
     * at the monitor centre without that requirement. */
    HWND foreground = GetAncestor(GetForegroundWindow(), GA_ROOT);
    if (IsFullscreenCandidate(foreground, ctx)) {
        return true;
    }
    POINT center = {
        (monitor_rect.left + monitor_rect.right) / 2,
        (monitor_rect.top + monitor_rect.bottom) / 2
    };
    HWND top = GetAncestor(WindowFromPoint(center), GA_ROOT);
    if (top != foreground && IsFullscreenCandidate(top, ctx)) {
        return true;
    }

    // The common case has only a handful of windows above the bar. Do
    // not compare DPI-virtualized bounds with physical DWM coordinates.
    HWND cur = GetWindow(bar, GW_HWNDPREV);
    for (unsigned steps = 0; cur; ++steps) {
        if (steps == 256 || !IsWindow(cur)) {
            // Restart from the desktop on an interrupted or unusually long walk.
            // Stop at this monitor's bar, ignoring ordinary windows below it.
            struct Scan { FullscreenContext *ctx; bool covered; } scan{&ctx, false};
            EnumWindows([](HWND hwnd, LPARAM param) -> BOOL {
                auto &state = *reinterpret_cast<Scan *>(param);
                if (hwnd == state.ctx->bar) return FALSE;
                state.covered = IsFullscreenCandidate(hwnd, *state.ctx);
                return !state.covered;
            }, reinterpret_cast<LPARAM>(&scan));
            return scan.covered;
        }
        if (cur != top && cur != foreground && IsFullscreenCandidate(cur, ctx)) return true;
        cur = GetWindow(cur, GW_HWNDPREV);
    }
    return false;
}

static bool ShellPopupActive() {
    GUITHREADINFO gui = {};
    gui.cbSize = sizeof(gui);
    if (GetGUIThreadInfo(0, &gui) &&
        (gui.flags & (GUI_INMENUMODE | GUI_POPUPMENUMODE | GUI_SYSTEMMENUMODE))) return true;
    wchar_t cls[64] = {};
    GetClassNameW(GetForegroundWindow(), cls, ARRAYSIZE(cls));
    return !wcscmp(cls, L"Windows.UI.Core.CoreWindow") ||
           !wcscmp(cls, L"XamlExplorerHostIslandWindow") ||
           !wcscmp(cls, L"TaskListThumbnailWnd") || !wcscmp(cls, L"#32768");
}

// Owning a popup across threads attaches their input queues. In particular,
// Explorer must be free to slide away while we update notification icons.
// Work area overlap detects an unreserved edge without calling SHAppBarMessage.
static constexpr bool UnreservedEdge(const RECT &bar, const RECT &work) {
    const bool vertical = bar.bottom - bar.top > bar.right - bar.left;
    const LONG middle = vertical ? bar.left + (bar.right - bar.left) / 2
                                 : bar.top + (bar.bottom - bar.top) / 2;
    return vertical ? middle >= work.left && middle < work.right
                    : middle >= work.top && middle < work.bottom;
}

static constexpr bool BarSliding(const RECT &bar, const RECT &screen) {
    if (bar.bottom - bar.top > bar.right - bar.left)
        return bar.left < screen.left - 2 || bar.right > screen.right + 2;
    return bar.top < screen.top - 2 || bar.bottom > screen.bottom + 2;
}

static_assert(UnreservedEdge({0,1040,1920,1080}, {0,0,1920,1080}));
static_assert(!UnreservedEdge({0,1040,1920,1080}, {0,0,1920,1040}));
static_assert(UnreservedEdge({-1920,0,-1880,1080}, {-1918,0,0,1080}));
static_assert(BarSliding({0,1078,1920,1118}, {0,0,1920,1080}));
static_assert(BarSliding({-1958,0,-1918,1080}, {-1920,0,0,1080}));
static_assert(BarSliding({0,-18,1920,22}, {0,0,1920,1080}));
static_assert(!BarSliding({0,1040,1920,1080}, {0,0,1920,1080}));

static bool EnsureAboveTaskbar(TaskbarWidget &widget, HWND bar) {
    HWND window = widget.window;
    if (!window || !bar || !IsWindow(bar) || !IsWindowVisible(bar) ||
        widget.suspended_layout || !widget.has_layout) return false;

    const ULONGLONG now = GetTickCount64();
    // Start temporarily hides the real GW_OWNER. Reassigning the very
    // same owner during this transition can break the next Win key.
    if (!widget.local_owner && widget.owner_bar != bar && now >= widget.retry_order_ms && !ShellPopupActive()) {
        SetLastError(0);
        if (SetWindowLongPtrW(window, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(bar)) ||
            GetLastError() == 0) widget.owner_bar = bar;
    }
    const UINT flags = SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE | SWP_NOOWNERZORDER;
    if (!IsWindowVisible(window))
        SetWindowPos(window, nullptr, 0, 0, 0, 0, flags | SWP_SHOWWINDOW | SWP_NOZORDER);
    if (now < widget.retry_order_ms) return IsWindowVisible(window) != FALSE;
    if (!widget.local_owner && widget.owner_bar != bar) widget.retry_order_ms = now + 5000;

    // Start may temporarily take the two windows out of the same enumerable
    // z-order. Missing our popup is not proof that the bar covers it.
    if (!IsWindowAbove(window, bar) && !ShellPopupActive() && IsWindowAbove(bar, window)) {
        HWND prev = GetWindow(bar, GW_HWNDPREV);
        // Insert immediately below any shell preview, tooltip or menu. Only
        // use TOPMOST if the bar itself heads the topmost list.
        if (prev != window && (prev || (GetWindowLongPtrW(bar, GWL_EXSTYLE) & WS_EX_TOPMOST))) {
            if (!SetWindowPos(window, prev ? prev : HWND_TOPMOST, 0, 0, 0, 0, flags) ||
                !IsWindowAbove(window, bar)) widget.retry_order_ms = now + 5000;
        }
    }
    return IsWindowVisible(window) != FALSE;
}

static void RefreshWidget(TaskbarWidget &widget, bool notify_availability_change);

static void SuspendLayout(TaskbarWidget &widget) {
    if (widget.suspended_layout) return;
    EndMotion(widget);
    widget.suspended_layout = true;
    widget.span_history.waiting = false;
    widget.span_history.miss_since = 0;
    /* A probe started before entry can complete after exit. Discard its
     * generation so it cannot replace the last usable non-fullscreen span. */
    AcquireSRWLockExclusive(&widget.probe_lock);
    ++widget.probe_req_gen;
    widget.probe_pending = false;
    widget.probe_res_valid = false;
    widget.probe_res_popup = false;
    ReleaseSRWLockExclusive(&widget.probe_lock);
    KillTimer(widget.window, kTimerTooltip);
    widget.hover_index = widget.pressed_index = widget.rpressed_index = -1;
    HideCapsuleTooltip(widget);
    if (IsWindowVisible(widget.window)) ShowWindow(widget.window, SW_HIDE);
}

static void CALLBACK TaskbarWinEventProc(
    HWINEVENTHOOK hook,
    DWORD event,
    HWND hwnd, LONG object, LONG, DWORD, DWORD
) {
    for (auto *w : widgets) {
        if (!w || !w->window || !w->tracked_bar) continue;
        if (hook == w->layout_hook) {
            // Coalesce background app buttons and shell child changes on
            // the host timer. Do not run UIA in the accessibility callback.
            if (!hwnd || (object != OBJID_WINDOW && object != OBJID_CLIENT)) continue;
            if (hwnd != w->tracked_bar && !IsChild(w->tracked_bar, hwnd) &&
                (event == EVENT_OBJECT_REORDER || object != OBJID_WINDOW ||
                 (GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_CHILD) ||
                 (GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) ||
                 GetWindow(hwnd, GW_OWNER))) continue;
            w->probe_fg_dirty = true;
            w->last_activity_ms = GetTickCount64();
        } else if (hook == w->fg_hook) {
            w->last_activity_ms = GetTickCount64();
            w->probe_fg_dirty = true;
            RefreshWidget(*w, true);
        }
    }
}

static void RemoveBarHooks(TaskbarWidget &widget) {
    if (widget.fg_hook) UnhookWinEvent(widget.fg_hook);
    if (widget.layout_hook) UnhookWinEvent(widget.layout_hook);
    widget.fg_hook = widget.layout_hook = nullptr;
}

static void EnsureBarHooks(TaskbarWidget &widget, HWND bar) {
    if (!widget.fg_hook) {
        widget.fg_hook = SetWinEventHook(
            EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND,
            nullptr, TaskbarWinEventProc, 0, 0,
            WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    }
    if (!widget.layout_hook) {
        widget.layout_hook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_REORDER,
            nullptr, TaskbarWinEventProc, 0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    }
    widget.tracked_bar = bar;
}

static void HideUnavailableWidget(TaskbarWidget &widget, bool prev_available, bool notify_availability_change) {
    EndMotion(widget);
    widget.available = false;
    widget.has_layout = false;
    widget.suspended_layout = false;
    widget.span_history = {};
    widget.hover_index = widget.pressed_index = widget.rpressed_index = -1;
    HideCapsuleTooltip(widget);
    if (widget.window) {
        ShowWindow(widget.window, SW_HIDE);
    }
    if (notify_availability_change && prev_available != widget.available) {
        ActionTaskbarAvailabilityChanged();
    }
}

static constexpr ULONGLONG ProbeDelay(bool retry, bool changed, bool active, ULONGLONG quiet_ms) {
    if (retry) return 750;
    if (changed) return 1000;
    return active || quiet_ms < 30000 ? 3000 : 30000;
}
static_assert(ProbeDelay(true, true, false, 60000) == 750);
static_assert(ProbeDelay(false, true, false, 60000) == 1000);
static_assert(ProbeDelay(false, false, true, 60000) == 3000);
static_assert(ProbeDelay(false, false, false, 29999) == 3000);
static_assert(ProbeDelay(false, false, false, 30000) == 30000);

static void RefreshWidget(TaskbarWidget &widget, bool notify_availability_change) {
    bool prev_available = widget.available;
    MONITORINFOEXW monitor = {};
    HWND bar = FindSelectedTaskbar(widget, monitor);
    RECT bar_rect = {};
    if (bar && !GetWindowRect(bar, &bar_rect)) bar = nullptr;
    const bool unreserved = bar && UnreservedEdge(bar_rect, monitor.rcWork);
    const bool sliding = bar && (BarSliding(bar_rect, monitor.rcMonitor) ||
        (unreserved && (!IsWindowVisible(bar) || bar_rect.right - bar_rect.left <= 2 ||
                         bar_rect.bottom - bar_rect.top <= 2)));
    if (bar && !widget.local_owner && (sliding || unreserved)) {
        // Keep this window independent even if auto-hide is switched off again.
        if (widget.owner_bar) {
            SetLastError(0);
            if (SetWindowLongPtrW(widget.window, GWLP_HWNDPARENT,
                                  reinterpret_cast<LONG_PTR>(GetState().host_hwnd)) || !GetLastError())
                widget.owner_bar = nullptr;
        }
        widget.local_owner = !widget.owner_bar;
    }
    /* Freeze the last usable layout before probing a transient shell span.
     * A hidden or displaced taskbar during fullscreen is not a lost monitor. */
    if (bar && (sliding || IsMonitorCoveredByFullscreen(widget, bar, monitor.rcMonitor))) {
        EnsureBarHooks(widget, bar);
        widget.monitor_rect = monitor.rcMonitor;
        SuspendLayout(widget);
        return;
    }
    const bool restoring = widget.suspended_layout;
    if (restoring) {
        /* Restore cached geometry immediately. Let the next regular tick
         * sample the settled shell unless the display geometry changed. */
        widget.last_activity_ms = GetTickCount64();
        widget.probe_fg_dirty = true;
        widget.suspended_layout = false;
    }
    if (!bar || !IsWindowVisible(bar) ||
        !IntersectRect(&bar_rect, &bar_rect, &monitor.rcMonitor)) {
        widget.tracked_bar = nullptr;
        HideUnavailableWidget(widget, prev_available, notify_availability_change);
        return;
    }

    EnsureBarHooks(widget, bar);
    widget.bar_rect = bar_rect;
    widget.monitor_rect = monitor.rcMonitor;

    const bool vertical = bar_rect.bottom - bar_rect.top > bar_rect.right - bar_rect.left;
    const LONG thickness = vertical ? bar_rect.right - bar_rect.left : bar_rect.bottom - bar_rect.top;
    UINT dpi = GetWindowDpiSafe(bar);
    if (thickness < MulDiv(30, dpi, 96)) {
        HideUnavailableWidget(widget, prev_available, notify_availability_change);
        return;
    }

    bool cached_matches = widget.cached_space_valid &&
                          widget.cached_space_bar == bar &&
                          EqualRect(&widget.cached_space_bar_rect, &bar_rect) &&
                          widget.cached_space_vertical == vertical;
    if (widget.has_layout && widget.dpi != dpi) {
        widget.cached_space_valid = false;
        cached_matches = false;
    }

    const ULONGLONG now = GetTickCount64();
    RECT tray = {};
    if (HWND child = FindWindowExW(bar, nullptr, L"TrayNotifyWnd", nullptr))
        GetWindowRect(child, &tray);
    if (!EqualRect(&tray, &widget.tray_rect)) {
        widget.tray_rect = tray;
        EndMotion(widget);
        widget.probe_fg_dirty = true;
        widget.last_activity_ms = now;
    }
    if (!cached_matches) widget.last_activity_ms = now;
    AcquireSRWLockShared(&widget.probe_lock);
    const bool popup = widget.probe_res_popup;
    ReleaseSRWLockShared(&widget.probe_lock);

    const ULONGLONG quiet = now - widget.last_activity_ms;
    const bool retry = popup || widget.span_history.waiting || widget.span_history.miss_since ||
                       (!widget.has_layout && quiet < 3000);
    const bool active = GetState().active_settings_hwnd || !widget.layout_hook ||
                        !widget.fg_hook || !widget.has_layout;
    const auto delay = ProbeDelay(retry, widget.probe_fg_dirty, active, quiet);
    if ((!cached_matches || (!restoring && now - widget.last_probe_req_ms >= delay)) &&
        RequestAsyncProbe(widget, bar, bar_rect, vertical)) {
        widget.probe_fg_dirty = false;
    }
    if (!cached_matches) {
        HideUnavailableWidget(widget, prev_available, notify_availability_change);
        return;
    }

    if (widget.motion_start && !widget.dirty && widget.preview_position < 0 && !widget.preset_changed) {
        EnsureAboveTaskbar(widget, bar);
        return;
    }
    const int gap = MulDiv(4, dpi, 96);
    const unsigned before = VisibleMask(widget);
    const RECT bounds = PlaceCapsules(widget, vertical, dpi, thickness, gap);
    if (IsRectEmpty(&bounds)) {
        HideUnavailableWidget(widget, prev_available, notify_availability_change);
        return;
    }
    size_t visible = widget.count;
    int icon_px = MulDiv(17, dpi, 96);
    const bool repaint = widget.dirty || !widget.has_layout || widget.dpi != dpi ||
                         widget.vertical != vertical || widget.visible != visible ||
                         widget.motion_start || restoring;
    const bool layout_changed = repaint || !EqualRect(&widget.bounds, &bounds);
    if (layout_changed) {
        const bool moved = !repaint && SetWindowPos(widget.window, nullptr, bounds.left, bounds.top, 0, 0,
            SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOZORDER | SWP_NOOWNERZORDER);
        if (!moved && !DrawWidget(widget, bounds, icon_px, visible, dpi, vertical)) {
            HideUnavailableWidget(widget, prev_available, notify_availability_change);
            return;
        }
        widget.bounds = bounds;
        widget.dpi = dpi;
        widget.vertical = vertical;
        widget.visible = visible;
        widget.gap = gap;
        widget.icon_px = icon_px;
        widget.dirty = false;
    }

    widget.has_layout = true;
    if (widget.hover_index >= static_cast<int>(visible) ||
        (widget.hover_index >= 0 && IsRectEmpty(&widget.items[widget.hover_index].cell))) {
        widget.hover_index = -1;
        HideCapsuleTooltip(widget);
    }

    if (!EnsureAboveTaskbar(widget, bar)) {
        HideUnavailableWidget(widget, prev_available, notify_availability_change);
        return;
    }
    widget.available = true;
    if (widget.tip_visible && widget.tip_index >= 0 &&
        static_cast<size_t>(widget.tip_index) < widget.visible && layout_changed) {
        ShowCapsuleTooltip(widget, widget.tip_index);
    }

    if (notify_availability_change && (prev_available != widget.available || before != VisibleMask(widget))) {
        ActionTaskbarAvailabilityChanged();
    }
}

static void RedrawWidgetNow(TaskbarWidget &widget) {
    if (!widget.window || !widget.has_layout || !widget.visible || widget.suspended_layout) return;
    DrawWidget(widget, widget.bounds,
               widget.icon_px, widget.visible, widget.dpi, widget.vertical);
    widget.dirty = false;
}

static void SetCapsuleHover(TaskbarWidget &widget, int index) {
    const int old = widget.hover_index;
    widget.hover_index = index;
    // Fully transparent backgrounds keep their hit area but have no hover fill or border.
    auto paints = [&](int i) {
        return i >= 0 && static_cast<size_t>(i) < widget.count && Transparency(widget, widget.items[i]) < 100;
    };
    if (paints(old) || paints(index)) RedrawWidgetNow(widget);
}

static LRESULT CALLBACK WidgetWindowProc(HWND window, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCCREATE)
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW *>(lp)->lpCreateParams));
    auto *self = reinterpret_cast<TaskbarWidget *>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (!self) return DefWindowProcW(window, msg, wp, lp);
    auto &widget = *self;
    switch (msg) {
        case WM_TIMER:
            if (wp == kTimerPlacement) {
                if (widget.motion_start) {
                    widget.bounds = PlacementFrame(widget);
                    RedrawWidgetNow(widget);
                }
                return 0;
            }
            if (wp == kTimerTooltip) {
                KillTimer(window, kTimerTooltip);
                if (widget.hover_index >= 0 && !GetState().modal_open) {
                    ShowCapsuleTooltip(widget, widget.hover_index);
                }
                return 0;
            }
            break;

        case WM_NCDESTROY:
            if (window == widget.window) {
                EndMotion(widget);
                widget.window = nullptr;
                widget.owner_bar = nullptr;
                widget.tracked_bar = nullptr;
                widget.has_layout = false;
                widget.available = false;
                widget.suspended_layout = false;
                widget.cached_space_valid = false;
                widget.cached_space = {};
                widget.cached_space_bar = nullptr;
                widget.cached_space_bar_rect = {};
                widget.retry_order_ms = widget.last_cleanup_ms = 0;
                widget.last_probe_req_ms = 0;
                widget.last_activity_ms = 0;
                widget.probe_fg_dirty = false;
                widget.cleanup_pending = false;
                if (!widget.shutting_down) {
                    SetHostRefreshTimer(widget, false);
                    StopProbeWorker(widget);
                    RemoveBarHooks(widget);
                    if (widget.tip_window) {
                        DestroyWindow(widget.tip_window);
                        widget.tip_window = nullptr;
                    }
                    widget.tip_index = -1;
                    widget.tip_visible = false;
                    for (BatteryCapsule &item : widget.items) {
                        if (item.icon) DestroyIcon(item.icon);
                        item = {};
                    }
                    widget.count = 0;
                    widget.visible = 0;
                    widget.tip_fmt.Reset();
                    widget.text.Reset(); widget.bold.Reset();
                    widget.dwrite.Reset();
                    ActionTaskbarAvailabilityChanged();
                }
            }
            break;

        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;

        case WM_SETCURSOR:
            if (LOWORD(lp) == HTCLIENT) {
                SetCursor(LoadCursorW(nullptr, (widget.hover_index >= 0) ? IDC_HAND : IDC_ARROW));
                return TRUE;
            }
            break;

        case WM_MOUSEMOVE: {
            if (!widget.mouse_tracked) {
                TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, window, 0 };
                widget.mouse_tracked = (TrackMouseEvent(&tme) != FALSE);
            }
            int x = static_cast<short>(LOWORD(lp));
            int y = static_cast<short>(HIWORD(lp));
            int idx = HitCapsule(widget, x, y);
            if (idx != widget.hover_index) {
                SetCapsuleHover(widget, idx);
                SetCursor(LoadCursorW(nullptr, (idx >= 0) ? IDC_HAND : IDC_ARROW));
                if (idx < 0 || GetState().modal_open) {
                    HideCapsuleTooltip(widget);
                } else if (widget.tip_visible) {
                    ShowCapsuleTooltip(widget, idx);
                } else {
                    SetTimer(window, kTimerTooltip, 260, nullptr);
                }
            }
            return 0;
        }

        case WM_MOUSELEAVE:
            widget.mouse_tracked = false;
            widget.pressed_index = -1;
            widget.rpressed_index = -1;
            HideCapsuleTooltip(widget);
            if (widget.hover_index != -1) {
                SetCapsuleHover(widget, -1);
            }
            return 0;

        case WM_LBUTTONDOWN: {
            HideCapsuleTooltip(widget);
            int x = static_cast<short>(LOWORD(lp));
            int y = static_cast<short>(HIWORD(lp));
            widget.pressed_index = HitCapsule(widget, x, y);
            if (widget.pressed_index >= 0)
                ArmDeviceDrag(widget.items[widget.pressed_index].device_id, false);
            return 0;
        }

        case WM_LBUTTONUP: {
            HideCapsuleTooltip(widget);
            int x = static_cast<short>(LOWORD(lp));
            int y = static_cast<short>(HIWORD(lp));
            int idx = HitCapsule(widget, x, y);
            int pressed = widget.pressed_index;
            widget.pressed_index = -1;
            if (!ConsumeDeviceDragClick(false) && idx >= 0 && idx == pressed) {
                RECT cap_rc = GetCapsuleScreenRect(widget, idx);
                LONG mon_mid_y = (widget.monitor_rect.top + widget.monitor_rect.bottom) / 2;
                int ax = (cap_rc.left + cap_rc.right) / 2;
                int ay = widget.vertical
                    ? ((cap_rc.top + cap_rc.bottom) / 2)
                    : ((widget.bar_rect.top < mon_mid_y) ? cap_rc.bottom : cap_rc.top);
                ActionTaskbarLeftClick(ax, ay, widget.items[idx].device_id);
            }
            return 0;
        }

        case WM_RBUTTONDOWN: {
            HideCapsuleTooltip(widget);
            int x = static_cast<short>(LOWORD(lp));
            int y = static_cast<short>(HIWORD(lp));
            widget.rpressed_index = HitCapsule(widget, x, y);
            return 0;
        }

        case WM_RBUTTONUP: {
            HideCapsuleTooltip(widget);
            int x = static_cast<short>(LOWORD(lp));
            int y = static_cast<short>(HIWORD(lp));
            int idx = HitCapsule(widget, x, y);
            int pressed = widget.rpressed_index;
            widget.rpressed_index = -1;
            if (idx >= 0 && idx == pressed && static_cast<size_t>(idx) < widget.count) {
                RECT cap_rc = GetCapsuleScreenRect(widget, idx);
                const char *dev_id = widget.items[idx].is_logo ? nullptr : widget.items[idx].device_id;
                ActionTaskbarRightClick(cap_rc.left, cap_rc.top, dev_id);
            }
            return 0;
        }

        default:
            break;
    }
    return DefWindowProcW(window, msg, wp, lp);
}

void OnTaskbarRefreshTimer() {
    const auto now = GetTickCount64();
    for (auto *w : widgets) if (w && w->window) {
        RefreshWidget(*w, true);
        if (w->cleanup_pending && now - w->last_cleanup_ms >= 10000 &&
            !w->motion_start && !w->tip_visible && w->hover_index < 0 &&
            !GetState().modal_open && !GetState().active_settings_hwnd) {
            w->cleanup_pending = false;
            w->last_cleanup_ms = now;
            ScheduleIdleCleanup(1500u);
        }
    }
}

// The device slider excludes its neighbours. Global travel uses the combined
// width because committing it gives all capsules the same position preference.
static TaskbarTravel TravelFor(const char *id, int pos, int wanted, int *result) {
    const auto target_prefs = DisplayFor(id);
    for (auto *w : widgets) {
        if (!w || !w->window || !w->has_layout || !w->cached_space_valid || w->suspended_layout ||
            w->cached_space_bar != w->tracked_bar || !IsWindow(w->tracked_bar)) continue;
        if (target_prefs.taskbar_display[0] &&
            _wcsicmp(w->display, target_prefs.taskbar_display) != 0) continue;
        // Explorer may reuse a taskbar HWND on another monitor before the next refresh.
        MONITORINFOEXW current = {};
        current.cbSize = sizeof(current);
        if (!GetMonitorInfoW(MonitorFromWindow(w->tracked_bar, MONITOR_DEFAULTTONULL),
                             reinterpret_cast<MONITORINFO *>(&current)) ||
            _wcsicmp(current.szDevice, w->display) || !EqualRect(&current.rcMonitor, &w->monitor_rect)) continue;
        auto gaps = FreeSpace(*w);
        LONG extent = 0;
        for (size_t i = 0; i < w->count; ++i) {
            const auto &item = w->items[i];
            if (IsRectEmpty(&item.cell)) continue;
            auto cell = AlongTaskbar(item.cell, w->vertical);
            if (id && *id && strcmp(id, item.device_id)) Reserve(gaps, cell);
            else extent += cell.end - cell.first + (extent ? w->gap : 0);
        }
        auto best = LargestGap(gaps);
        if (!extent || best.end - best.first < extent + 2 * w->gap) continue;
        TravelMap map = {AlongTaskbar(w->bar_rect, w->vertical), best, extent, w->gap, gaps};
        return map.lookup(pos, wanted, result);
    }
    return {};
}

TaskbarTravel GetTaskbarTravel(int position, const char *id) {
    return TravelFor(id, position, 0, nullptr);
}

int TaskbarPositionAt(int index, const char *id) {
    int pos = DisplayFor(id).capsule_position;
    const auto t = GetTaskbarTravel(pos, id);
    if (t.last) TravelFor(id, pos, std::clamp(index, 0, t.last), &pos);
    return pos;
}

static bool UpdateCapsuleContrast(TaskbarWidget &widget) {
    const bool ink_dark = SystemTaskbarDarkMode();
    if (ink_dark == widget.ink_dark) return false;
    widget.ink_dark = ink_dark;
    for (size_t i = 0; i < widget.count; ++i) widget.items[i].rendered_px = 0;
    return true;
}

void PreviewTaskbarOption(int value, const char *id, unsigned field) {
    for (auto *w : widgets) if (w && w->window) {
        // Leave unrelated monitors alone during a device-specific drag.
        if (id && *id && !w->preview_field) {
            size_t i = 0;
            while (i < w->count && strcmp(id, w->items[i].device_id)) ++i;
            if (i == w->count) continue;
        }
        strcpy(w->preview_id, id ? id : "");
        w->preview_field = value == kNoSliderValue ? 0 : field;
        w->preview_value = value;
        w->dirty = true;
        if (field == DISP_GAP) {
            if (w->cached_space_valid) RefreshWidget(*w, true);
        } else if (w->has_layout) RedrawWidgetNow(*w);
    }
}

void SetTaskbarPositionTarget(const char *id) {
    for (auto *w : widgets) if (w && w->window) {
        if (!id || !*id) w->moving_id[0] = 0;
        else for (size_t i = 0; i < w->count; ++i) {
            if (!strcmp(id, w->items[i].device_id)) strcpy(w->moving_id, id);
        }
        w->dirty = true;
    }
}

void PreviewTaskbarPosition(int position, const char *id) {
    for (auto *w : widgets) if (w && w->window) {
        strcpy(w->preview_id, id ? id : "");
        w->preview_position = position;
        if (w->cached_space_valid) RefreshWidget(*w, true);
    }
}

static bool GapsEqual(const TaskbarGaps &a, const TaskbarGaps &b) {
    if (a.count != b.count || a.apps.first != b.apps.first || a.apps.end != b.apps.end) return false;
    for (size_t i = 0; i < a.count; ++i) {
        if (a.items[i].first != b.items[i].first || a.items[i].end != b.items[i].end) return false;
    }
    return true;
}

static void ApplyProbe(TaskbarWidget &widget) {
    const auto &st = GetState();
    if (!widget.window) return;
    bool applied = false;
    bool layout_inputs_changed = false;
    AcquireSRWLockExclusive(&widget.probe_lock);
    if (widget.probe_res_valid && widget.probe_res_gen == widget.probe_req_gen) {
        const bool same = widget.cached_space_valid &&
            widget.cached_space_bar == widget.probe_res_bar &&
            widget.cached_space_vertical == widget.probe_res_vertical &&
            EqualRect(&widget.cached_space_bar_rect, &widget.probe_res_bar_rect);
        const Span prev_space = widget.cached_space;
        widget.cached_space = FilterSpan(widget.span_history, widget.cached_space,
            widget.probe_res_space, widget.probe_res_measured, same, GetTickCount64());
        // PlaceCapsules uses the complete XAML gap list. Hold only the
        // expanding gap, so contractions elsewhere still take effect now.
        if (widget.span_history.waiting) {
            auto &gaps = widget.probe_res_gaps;
            for (size_t i = 0; i < gaps.count; ++i) {
                auto &gap = gaps.items[i];
                if (gap.first == widget.probe_res_space.first && gap.end == widget.probe_res_space.end)
                    gap = prev_space;
            }
        }
        const bool replace = widget.probe_res_measured;
        const bool clear = !replace && widget.cached_space.end <= widget.cached_space.first;
        layout_inputs_changed = !same || prev_space.first != widget.cached_space.first ||
            prev_space.end != widget.cached_space.end ||
            (replace && !GapsEqual(widget.cached_gaps, widget.probe_res_gaps)) ||
            (clear && widget.cached_gaps.count);
        if (replace && layout_inputs_changed) widget.cached_gaps = widget.probe_res_gaps;
        else if (clear) widget.cached_gaps = {};
        widget.cached_space_bar = widget.probe_res_bar;
        widget.cached_space_bar_rect = widget.probe_res_bar_rect;
        widget.cached_space_vertical = widget.probe_res_vertical;
        widget.cached_space_valid = true;
        widget.probe_res_valid = false;
        applied = true;
    }
    ReleaseSRWLockExclusive(&widget.probe_lock);

    if (applied) {
        widget.cleanup_pending = true;
        if (layout_inputs_changed) {
            widget.last_activity_ms = GetTickCount64();
            if (widget.motion_start) EndMotion(widget);
        }
        if (layout_inputs_changed || !widget.has_layout || !widget.available || widget.dirty)
            RefreshWidget(widget, true);
        if (st.active_settings_hwnd) InvalidateRect(st.active_settings_hwnd, nullptr, FALSE);
    }
}

void OnTaskbarProbeDone() {
    for (auto *w : widgets) if (w) ApplyProbe(*w);
}

static void ShutdownWidget(TaskbarWidget &widget) {
    widget.moving_id[0] = widget.preview_id[0] = 0;
    SetHostRefreshTimer(widget, false);
    StopProbeWorker(widget);

    RemoveBarHooks(widget);
    widget.tracked_bar = nullptr;

    HideCapsuleTooltip(widget);
    if (widget.tip_window) {
        DestroyWindow(widget.tip_window);
        widget.tip_window = nullptr;
    }
    if (widget.window) {
        widget.shutting_down = true;
        DestroyWindow(widget.window);
        widget.shutting_down = false;
        widget.window = nullptr;
    }
    for (BatteryCapsule &item : widget.items) {
        if (item.icon) DestroyIcon(item.icon);
        item = {};
    }
    widget.count = 0;
    widget.visible = 0;
    widget.available = false;
    widget.has_layout = false;
    widget.suspended_layout = false;
    widget.cached_space_valid = false;
    widget.cached_space = {};
    widget.cached_space_bar = nullptr;
    widget.cached_space_bar_rect = {};
    widget.last_probe_req_ms = 0;
    widget.last_activity_ms = 0;
    widget.probe_fg_dirty = false;
    widget.cleanup_pending = false;
    widget.preview_position = -1;
    widget.preview_field = 0;
    widget.cached_gaps = {};
    widget.cached_space_vertical = false;
    widget.mouse_tracked = false;
    widget.hover_index = -1;
    widget.pressed_index = -1;
    widget.rpressed_index = -1;
    widget.bounds = {};
    widget.tip_fmt.Reset();
    widget.text.Reset(); widget.bold.Reset();
    widget.dwrite.Reset();
}

bool TaskbarShowsDevice(const char *id) {
    for (auto *w : widgets) if (w && w->available) {
        for (size_t i = 0; i < w->count; ++i)
            if (!strcmp(id, w->items[i].device_id) && !IsRectEmpty(&w->items[i].cell)) return true;
    }
    return false;
}

bool IsTaskbarBatteryActive() {
    for (auto *w : widgets) if (w && w->window) return true;
    return false;
}

static bool WidgetAnchor(TaskbarWidget &widget, POINT *out_pt) {
    if (!out_pt || !widget.available || !widget.has_layout) return false;
    LONG mon_mid_y = (widget.monitor_rect.top + widget.monitor_rect.bottom) / 2;
    out_pt->x = (widget.bounds.left + widget.bounds.right) / 2;
    if (widget.vertical) {
        out_pt->y = (widget.bounds.top + widget.bounds.bottom) / 2;
    } else {
        out_pt->y = (widget.bar_rect.top < mon_mid_y) ? widget.bounds.bottom : widget.bounds.top;
    }
    return true;
}

bool TaskbarGetAnchorPoint(POINT *out_pt, const char *device_id) {
    if (device_id && *device_id) {
        for (auto *w : widgets) {
            if (!w || !w->available || !w->has_layout) continue;
            for (size_t i = 0; i < w->visible; ++i) {
                const auto &item = w->items[i];
                if (strcmp(item.device_id, device_id) || IsRectEmpty(&item.cell)) continue;
                *out_pt = { (item.cell.left + item.cell.right) / 2,
                            (item.cell.top + item.cell.bottom) / 2 };
                return true;
            }
        }
    }
    for (auto *w : widgets) if (w && WidgetAnchor(*w, out_pt)) return true;
    return false;
}

static bool SyncWidget(TaskbarWidget &widget, const wchar_t *display,
                       const TaskbarBatteryView *items, size_t count, bool dark) {
    const UiState &st = GetState();
    bool changed = count != widget.count || dark != widget.dark || wcscmp(display, widget.display) != 0;
    bool tip_changed = false;
    wcsncpy(widget.display, display, CCHDEVICENAME - 1);
    widget.display[CCHDEVICENAME - 1] = L'\0';
    if (!widget.window) {
        HINSTANCE instance = GetModuleHandleW(nullptr);
        static const wchar_t *kClass = L"OctansTaskbarBattery";
        static bool registered = false;
        if (!registered) {
            WNDCLASSW window_class = {};
            window_class.lpfnWndProc = WidgetWindowProc;
            window_class.hInstance = instance;
            window_class.hCursor = LoadCursorW(nullptr, IDC_ARROW);
            window_class.lpszClassName = kClass;
            registered = RegisterClassW(&window_class) != 0;
            if (!registered) return false;
        }
        MONITORINFOEXW monitor = {};
        HWND bar = FindSelectedTaskbar(widget, monitor);
        RECT raw = {};
        widget.local_owner = !bar || !GetWindowRect(bar, &raw) ||
            BarSliding(raw, monitor.rcMonitor) || UnreservedEdge(raw, monitor.rcWork);
        widget.owner_bar = widget.local_owner ? nullptr : bar;
        auto create = [&](HWND owner) {
            return CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_LAYERED | WS_EX_NOACTIVATE | WS_EX_TOPMOST,
                kClass, Tr(STR_TASKBAR_BATTERY), WS_POPUP, 0, 0, 0, 0, owner, nullptr, instance, &widget);
        };
        widget.window = widget.owner_bar ? create(widget.owner_bar) : nullptr;
        if (!widget.window) {
            widget.owner_bar = nullptr;
            widget.window = create(st.host_hwnd);
        }
        if (!widget.window) return false;
        DisableWindowIme(widget.window);
        SetHostRefreshTimer(widget, true);
        changed = true;
    }

    widget.dark = dark;
    if (UpdateCapsuleContrast(widget)) changed = true;

    for (size_t i = 0; i < count; ++i) {
        BatteryCapsule &item = widget.items[i];
        bool is_logo = (items[i].device == nullptr);
        int percent = -1;
        const char *dev_id = "";
        if (!is_logo) {
            const octans_device_view_t &device = *items[i].device;
            percent = device.power_state == OCTANS_PWR_OFFLINE ? -1 : device.battery_percent;
            dev_id = device.id;
        }
        if (item.is_logo != is_logo || item.percent != percent) {
            changed = true;
        }
        const auto p = DisplayFor(dev_id);
        const auto &old = item.prefs;
        if (!strcmp(item.device_id, dev_id) && old.capsule_anchor != p.capsule_anchor)
            widget.preset_changed = true;
        if (strcmp(item.device_id, dev_id)) {
            widget.pressed_index = widget.rpressed_index = -1;
            if (widget.hover_index == static_cast<int>(i)) {
                widget.hover_index = -1;
                HideCapsuleTooltip(widget);
            }
        }
        if (strcmp(item.device_id, dev_id) || old.capsule_numbers != p.capsule_numbers ||
            old.capsule_transparency != p.capsule_transparency || old.theme_mode != p.theme_mode ||
            old.capsule_background != p.capsule_background || old.capsule_bold != p.capsule_bold ||
            old.capsule_roundness != p.capsule_roundness || old.capsule_anchor != p.capsule_anchor ||
            old.capsule_position != p.capsule_position) {
            changed = true;
            item.rendered_px = 0;
        }
        if (old.capsule_gap != p.capsule_gap && p.capsule_numbers && !is_logo) changed = true;
        item.prefs = p;
        item.is_logo = is_logo;
        item.percent = percent;
        strncpy(item.device_id, dev_id, sizeof(item.device_id) - 1);
        item.device_id[sizeof(item.device_id) - 1] = '\0';

        const wchar_t *new_tip = (items[i].tooltip && items[i].tooltip[0]) ? items[i].tooltip : L"Octans";
        if (wcscmp(item.tooltip, new_tip) != 0) {
            wcsncpy(item.tooltip, new_tip, ARRAYSIZE(item.tooltip) - 1);
            item.tooltip[ARRAYSIZE(item.tooltip) - 1] = L'\0';
            tip_changed = true;
        }
        if (item.source != items[i].icon) {
            if (item.icon) DestroyIcon(item.icon);
            item.rendered_px = 0;
            item.icon = items[i].icon ? CopyIcon(items[i].icon) : nullptr;
            item.source = item.icon ? items[i].icon : nullptr;
            changed = true;
        }
    }
    for (size_t i = count; i < widget.count; ++i) {
        if (widget.items[i].icon) DestroyIcon(widget.items[i].icon);
        widget.items[i] = {};
    }
    widget.count = count;

    if (changed || widget.dirty || !widget.available) {
        widget.dirty = true;
        RefreshWidget(widget, false);
    }
    if (tip_changed && widget.tip_visible && widget.tip_index >= 0 &&
        static_cast<size_t>(widget.tip_index) < widget.visible) {
        ShowCapsuleTooltip(widget, widget.tip_index);
    }
    return widget.available;
}

// Static storage keeps a worker's lock and event alive even when a slow
// shell probe finishes after the bounded shutdown wait.
static TaskbarWidget *GetWidget(size_t index) {
    alignas(TaskbarWidget) static unsigned char pool[MAX_DEVICES][sizeof(TaskbarWidget)];
    if (!widgets[index]) widgets[index] = new (pool[index]) TaskbarWidget();
    return widgets[index];
}

void ShutdownTaskbarBattery() {
    CancelDeviceDrag();
    for (auto *w : widgets) if (w) ShutdownWidget(*w);
}

bool SyncTaskbarBattery(const TaskbarBatteryView *items, size_t count, bool dark) {
    wchar_t screens[MAX_DEVICES][CCHDEVICENAME] = {};
    bool used[MAX_DEVICES] = {};
    bool available = false;
    count = items ? std::min(count, MAX_DEVICES) : 0;
    for (size_t i = 0; i < count; ++i)
        wcscpy(screens[i], DisplayFor(items[i].device ? items[i].device->id : nullptr).taskbar_display);
    for (size_t i = 0; i < count; ++i) {
        if (!screens[i][0]) continue;
        size_t slot = MAX_DEVICES;
        for (size_t j = 0; j < MAX_DEVICES; ++j) {
            if (used[j]) continue;
            if (slot == MAX_DEVICES) slot = j;
            if (widgets[j] && !_wcsicmp(widgets[j]->display, screens[i])) { slot = j; break; }
        }
        used[slot] = true;
        auto *w = GetWidget(slot);
        TaskbarBatteryView group[MAX_DEVICES] = {};
        size_t n = 0;
        group[n++] = items[i];
        for (size_t j = i + 1; j < count; ++j) {
            if (_wcsicmp(screens[i], screens[j])) continue;
            group[n++] = items[j];
            screens[j][0] = 0;
        }
        if (SyncWidget(*w, screens[i], group, n, dark)) available = true;
    }
    for (size_t i = 0; i < MAX_DEVICES; ++i)
        if (!used[i] && widgets[i] && (widgets[i]->window || widgets[i]->probe_thread)) ShutdownWidget(*widgets[i]);
    return available;
}

// Explorer owns the notification icon. Track only a press initiated on one
// of our devices, without capturing input from the shell or installing hooks.
static constexpr UINT_PTR kDragTimer = 9;
struct DeviceDrag {
    char id[64] = {};
    bool tray = false, held = false, moved = false;
    POINT origin = {};
    uint64_t start = 0;
    HWND hint = nullptr;
    HFONT font = nullptr;
    POINT last = {};
    bool hinted = false;
    bool fast_timer = false;
    int width = 0, height = 0;
    wchar_t label[96] = {};
};
static DeviceDrag drag;
static uint64_t suppress_until[2];
static constexpr UINT_PTR kTrayHover = 10;
static UINT hover_uid;
static RECT hover_rect;

bool TaskbarReleaseIdleResources(bool settled) {
    if (drag.id[0]) return false;
    for (auto *w : widgets) {
        if (w && w->window && (w->motion_start || w->tip_visible || w->hover_index >= 0 ||
            w->pressed_index >= 0 || w->rpressed_index >= 0 || w->preview_position >= 0 || w->preview_field)) {
            w->cleanup_pending = true;
            return false;
        }
    }
    if (settled) return true;
    for (auto *w : widgets) {
        if (!w || !w->window) continue;
        w->cleanup_pending = false;
        w->last_cleanup_ms = GetTickCount64();
        w->tip_fmt.Reset();
        w->text.Reset();
        w->bold.Reset();
        w->dwrite.Reset();
    }
    return true;
}

static bool PrimaryDown() {
    return (GetAsyncKeyState(GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON) & 0x8000) != 0;
}

static void StopTrayWatch() {
    if (hover_uid) KillTimer(GetState().host_hwnd, kTrayHover);
    hover_uid = 0;
}

static void CALLBACK TrayHoverTick(HWND, UINT, UINT_PTR, DWORD) {
    POINT pt = {};
    if (!hover_uid || !GetCursorPos(&pt) || !PtInRect(&hover_rect, pt)) {
        StopTrayWatch();
        return;
    }
    if (!PrimaryDown()) return;
    const auto uid = hover_uid;
    StopTrayWatch();
    // Explorer on Windows 11 may send WM_MOUSEMOVE but withhold WM_LBUTTONDOWN.
    // Revalidate both slot and rectangle before accepting the press.
    const int idx = TrayFindDeviceIndexForUid(uid);
    RECT r = {};
    if (idx >= 0 && TrayGetIconRectForUid(uid, &r) && PtInRect(&r, pt))
        ArmDeviceDrag(GetState().devices[idx].id, true);
}

void WatchTrayPress(UINT uid) {
    if (drag.id[0] || !uid || uid == hover_uid || PrimaryDown()) return;
    StopTrayWatch();
    if (TrayFindDeviceIndexForUid(uid) < 0 || !TrayGetIconRectForUid(uid, &hover_rect)) return;
    if (SetTimer(GetState().host_hwnd, kTrayHover, 20, TrayHoverTick)) hover_uid = uid;
}

struct DropTarget {
    HWND bar = nullptr;
    bool tray = false;
    int position = 0;
    wchar_t display[CCHDEVICENAME] = {};
};

static DropTarget DropAt(POINT pt) {
    DropTarget target;
    MONITORINFOEXW mi = {};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(MonitorFromPoint(pt, MONITOR_DEFAULTTONULL), reinterpret_cast<MONITORINFO *>(&mi)))
        return {};
    HWND bar = FindWindowW(L"Shell_TrayWnd", nullptr);
    HWND secondary = nullptr;
    RECT r = {};
    while (bar && (!IsWindowVisible(bar) || !GetWindowRect(bar, &r) || !PtInRect(&r, pt))) {
        secondary = FindWindowExW(nullptr, secondary, L"Shell_SecondaryTrayWnd", nullptr);
        bar = secondary;
    }
    // Dropping on the open hidden-icons flyout also means "tray".
    for (const auto *cls : {L"TopLevelWindowForOverflowXamlIsland", L"NotifyIconOverflowWindow"}) {
        HWND overflow = FindWindowW(cls, nullptr);
        RECT popup = {};
        if (overflow && IsWindowVisible(overflow) && GetWindowRect(overflow, &popup) && PtInRect(&popup, pt)) {
            target.bar = overflow;
            target.tray = true;
            return target;
        }
    }
    if (!bar) return {};
    target.bar = bar;
    wcscpy(target.display, mi.szDevice);
    const bool vertical = r.bottom - r.top > r.right - r.left;
    const Span full = AlongTaskbar(r, vertical);
    const LONG cursor = vertical ? pt.y : pt.x;
    HWND notify = FindWindowExW(bar, nullptr, L"TrayNotifyWnd", nullptr);
    RECT tray = {};
    if (notify && GetWindowRect(notify, &tray) && !IsRectEmpty(&tray))
        target.tray = PtInRect(&tray, pt);
    else if (!secondary)
        target.tray = cursor >= full.end - MulDiv(100, GetWindowDpiSafe(bar), 96);
    const auto prefs = DisplayFor(drag.id);
    const int dpi = GetWindowDpiSafe(bar);
    const LONG inset = MulDiv(4, dpi, 96) + MulDiv(CapsuleLength(prefs.capsule_numbers, vertical, prefs.capsule_gap), dpi, 96) / 2;
    const LONG length = std::max<LONG>(1, full.end - full.first - inset * 2);
    target.position = MulDiv(std::clamp(cursor - full.first - inset, 0L, length), kPositionScale, length);
    return target;
}

void CancelDeviceDrag() {
    StopTrayWatch();
    if (!drag.id[0]) return;
    KillTimer(GetState().host_hwnd, kDragTimer);
    if (drag.hint) DestroyWindow(drag.hint);
    if (drag.font) DeleteObject(drag.font);
    if (drag.fast_timer) timeEndPeriod(1);
    drag = {};
}

static void ShowDropHint(POINT pt, const DropTarget &t) {
    drag.last = pt;
    drag.hinted = true;
    if (!drag.hint) {
        drag.hint = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOPMOST | WS_EX_TOOLWINDOW |
            WS_EX_LAYERED | WS_EX_TRANSPARENT, L"STATIC", L"", WS_POPUP | SS_CENTER | SS_CENTERIMAGE,
            0, 0, 0, 0, GetState().host_hwnd, nullptr, GetModuleHandleW(nullptr), nullptr);
        if (!drag.hint) return;
        SetLayeredWindowAttributes(drag.hint, 0, 236, LWA_ALPHA);
        const UINT dpi = GetWindowDpiSafe(drag.hint);
        drag.font = CreateFontW(-MulDiv(13, dpi, 96), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                 DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, L"Segoe UI");
        if (drag.font) SendMessageW(drag.hint, WM_SETFONT, reinterpret_cast<WPARAM>(drag.font), FALSE);
    }
    wchar_t label[96] = {};
    if (!t.bar) wcscpy(label, Tr(STR_BTN_CANCEL));
    else if (t.tray) wcscpy(label, Tr(STR_DROP_TRAY));
    else _snwprintf(label, 95, L"%ls  %ls", t.position < kPositionScale / 2 ? L"\u2190" : L"\u2192", Tr(STR_MODE_BAR));
    if (wcscmp(label, drag.label)) {
        wcscpy(drag.label, label);
        HDC dc = GetDC(drag.hint);
        HGDIOBJ prev = drag.font ? SelectObject(dc, drag.font) : nullptr;
        SIZE text = {};
        GetTextExtentPoint32W(dc, label, static_cast<int>(wcslen(label)), &text);
        if (prev) SelectObject(dc, prev);
        ReleaseDC(drag.hint, dc);
        const UINT dpi = GetWindowDpiSafe(drag.hint);
        drag.width = text.cx + MulDiv(22, dpi, 96);
        drag.height = text.cy + MulDiv(11, dpi, 96);
        SetWindowTextW(drag.hint, label);
        SetPopupCorners(drag.hint, drag.width, drag.height, dpi, true);
    }
    MONITORINFO mi = {};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST), &mi);
    const int width = drag.width, height = drag.height;
    LONG x = std::max(mi.rcMonitor.left, std::min(pt.x - width / 2, mi.rcMonitor.right - width));
    LONG y = pt.y - height - 24;
    if (y < mi.rcMonitor.top) y = pt.y + 24;
    SetWindowPos(drag.hint, HWND_TOPMOST, x, y, width, height, SWP_SHOWWINDOW | SWP_NOACTIVATE);
}

static void CALLBACK DragTick(HWND, UINT, UINT_PTR, DWORD) {
    if (!drag.id[0]) return;
    POINT pt = {};
    const auto now = GetTickCount64();
    const bool down = PrimaryDown();
    if (!GetCursorPos(&pt) || (GetAsyncKeyState(VK_ESCAPE) & 0x8000) || now - drag.start > 30000 ||
        !IsDevicePinned(GetState(), drag.id)) {
        CancelDeviceDrag();
        return;
    }
    const bool moved = abs(pt.x - drag.origin.x) >= GetSystemMetrics(SM_CXDRAG) ||
                       abs(pt.y - drag.origin.y) >= GetSystemMetrics(SM_CYDRAG);
    if (!drag.held && now - drag.start < 160) {
        if (!down || moved) CancelDeviceDrag();
        return;
    }
    if (!drag.held && down) {
        drag.fast_timer = timeBeginPeriod(1) == TIMERR_NOERROR;
        SetTimer(GetState().host_hwnd, kDragTimer, 10, DragTick);
    }
    drag.held = true;
    drag.moved |= moved;
    if (down && drag.hinted && drag.last.x == pt.x && drag.last.y == pt.y) return;
    const auto target = DropAt(pt);
    if (down) {
        ShowDropHint(pt, target);
        return;
    }
    const auto finished = drag;
    CancelDeviceDrag();
    if (!finished.moved) return;
    suppress_until[finished.tray] = now + 250;
    if (!target.bar || (finished.tray && target.tray)) return;
    auto prefs = DisplayFor(finished.id);
    prefs.display_mode = target.tray ? DISPLAY_MODE_TRAY_ONLY : DISPLAY_MODE_TASKBAR_ONLY;
    if (!target.tray) {
        prefs.capsule_anchor = ANCHOR_CUSTOM;
        prefs.capsule_position = target.position;
        wcscpy(prefs.taskbar_display, target.display);
    }
    ApplyDisplay(finished.id, prefs, target.tray ? DISP_MODE : DISP_MODE | DISP_SCREEN | DISP_POSITION);
}

void ArmDeviceDrag(const char *id, bool from_tray) {
    CancelDeviceDrag();
    suppress_until[from_tray] = 0;
    if (!id || !*id || !GetCursorPos(&drag.origin)) return;
    strncpy(drag.id, id, sizeof(drag.id) - 1);
    drag.start = GetTickCount64();
    drag.tray = from_tray;
    if (!SetTimer(GetState().host_hwnd, kDragTimer, 16, DragTick)) CancelDeviceDrag();
}

bool ConsumeDeviceDragClick(bool from_tray) {
    if (drag.id[0] && drag.tray == from_tray) {
        if (drag.held && drag.moved) return true;
        CancelDeviceDrag();
    }
    return GetTickCount64() < suppress_until[from_tray];
}

} /* namespace octans_ui */
