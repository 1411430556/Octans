#ifndef OCTANS_UI_INTERNAL_H
#define OCTANS_UI_INTERNAL_H

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif

#include "ui_alert.h"
#include <windows.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <d2d1_1.h>
#include <dwrite.h>

#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <math.h>

#include "octans_ui_api.h"

namespace octans_ui {

/* Fixed-size capacity — zero dynamic heap churn on hot UI updates. */
static constexpr size_t MAX_DEVICES = 16;

/* Internal Win32 messages marshaled to the UI thread. */
static constexpr UINT WM_APP_ALERT_CALLBACK   = WM_APP + 22;
static constexpr UINT WM_APP_TRAY_CALLBACK    = WM_APP + 10;
static constexpr UINT WM_APP_DEVICES_UPDATED  = WM_APP + 11;
static constexpr UINT WM_APP_SHOW_PANEL       = WM_APP + 12;
static constexpr UINT WM_APP_HIDE_PANEL       = WM_APP + 13;
static constexpr UINT WM_APP_THEME_CHANGED         = WM_APP + 14;
static constexpr UINT WM_APP_BG_UPDATE_DONE        = WM_APP + 15;
static constexpr UINT WM_APP_TASKBAR_RIGHT_CLICK   = WM_APP + 16;
static constexpr UINT WM_APP_TASKBAR_STATE_CHANGED = WM_APP + 17;
static constexpr UINT WM_APP_TASKBAR_PROBE_DONE    = WM_APP + 18;
static constexpr UINT WM_APP_DIAG_READY            = WM_APP + 19;
static constexpr UINT WM_APP_SETTINGS_CONTENT     = WM_APP + 20;
static constexpr UINT WM_APP_DISMISS_FOR_PANEL    = WM_APP + 21;

enum BatteryDisplayMode : uint8_t {
    DISPLAY_MODE_TRAY_ONLY    = 0, /* System tray only (default) */
    DISPLAY_MODE_TASKBAR_ONLY = 1, /* Taskbar capsule only (tray icons hidden when taskbar is available) */
    DISPLAY_MODE_BOTH         = 2  /* Both system tray and taskbar capsule */
};

enum ThemeMode : uint8_t {
    THEME_MODE_SYSTEM = 0, /* Follow Windows AppsUseLightTheme (default) */
    THEME_MODE_LIGHT  = 1, /* Force Light */
    THEME_MODE_DARK   = 2  /* Force Dark */
};

enum TrayStyle : uint8_t {
    TRAY_STYLE_OCTANS = 0, /* Scheme 1 (Default): Liquid silhouette fill with 3-stop gradient (+ flowing wave in panel) */
    TRAY_STYLE_NEBULA = 1, /* Scheme 2: Classic circular battery ring + sleek outline icons */
    TRAY_STYLE_PULSAR = 2, /* Scheme 3: 12-segment precision dial (panel) + stacked icon & battery number (tray) */
    TRAY_STYLE_QUASAR = 3  /* Scheme 4: 12-segment precision dial (panel) + hollow outline with centered hero digits (tray) */
};

enum UiLanguage : uint8_t {
    UI_LANG_ZH_CN = 0,
    UI_LANG_ZH_TW = 1,
    UI_LANG_EN    = 2,
    UI_LANG_JA    = 3,
    UI_LANG_KO    = 4,
    UI_LANG_RU    = 5,
    UI_LANG_COUNT = 6
};

constexpr float DeviceMenuWidth = 252.f;
constexpr float GlobalMenuWidth = 220.f;

enum MenuMode : uint8_t {
    MENU_MODE_TRAY          = 0, /* Right-click on taskbar tray icon: full menu */
    MENU_MODE_PANEL_DEVICE  = 1, /* Right-click on a device card in flyout: Pin/Unpin + Rename only */
    MENU_MODE_PANEL_GENERAL = 2, /* Panel '...' button: general settings, no Rename */
    MENU_MODE_TASKBAR       = 3  /* Same menu as tray, with a capsule scan target */
};

/* Continuous tray scale in [0.0f .. 1.50f]:
 *   0.00 = 小巧, 0.25 = 紧凑, 0.50 = 标准(默认), 0.75 = 大号, 1.00 = 超大, 1.50 = 极大 */
static constexpr float kDefaultTrayScale = 0.50f;
static constexpr float kMaxTrayScale     = 1.50f;

static constexpr int kDefaultLowBatteryAlertPct = 10;
static constexpr int kMinAlertPct               = 1;
static constexpr int kMaxAlertPct               = 50;
static constexpr int kAlertHysteresisPct        = 5;

/* Minimal zero-overhead COM smart pointer (no WRL/STL dependency). */
template <typename T>
class ComPtr {
public:
    ComPtr() : ptr_(nullptr) {}
    ~ComPtr() { Reset(); }

    ComPtr(const ComPtr &) = delete;
    ComPtr &operator=(const ComPtr &) = delete;
    ComPtr(ComPtr &&other) : ptr_(other.ptr_) { other.ptr_ = nullptr; }
    ComPtr &operator=(ComPtr &&other) {
        if (this != &other) {
            Reset();
            ptr_ = other.ptr_;
            other.ptr_ = nullptr;
        }
        return *this;
    }

    T *Get() const { return ptr_; }
    T *operator->() const { return ptr_; }
    explicit operator bool() const { return ptr_ != nullptr; }

    T **Put() {
        Reset();
        return &ptr_;
    }

    void **PutVoid() {
        Reset();
        return reinterpret_cast<void **>(&ptr_);
    }

    void Reset(T *p = nullptr) {
        if (ptr_) {
            ptr_->Release();
        }
        ptr_ = p;
    }

private:
    T *ptr_;
};

/* Lightweight Direct2D value constructors (avoid d2d1helper.h quirks). */
static inline D2D1_COLOR_F MakeColor(float r, float g, float b, float a = 1.0f) {
    D2D1_COLOR_F c = { r, g, b, a };
    return c;
}

static inline D2D1_COLOR_F HexColor(uint32_t rgb, float a = 1.0f) {
    return MakeColor(
        static_cast<float>((rgb >> 16) & 0xFF) / 255.0f,
        static_cast<float>((rgb >> 8) & 0xFF) / 255.0f,
        static_cast<float>(rgb & 0xFF) / 255.0f,
        a
    );
}

static inline D2D1_POINT_2F MakePt(float x, float y) {
    D2D1_POINT_2F p = { x, y };
    return p;
}

static inline D2D1_RECT_F MakeRect(float l, float t, float r, float b) {
    D2D1_RECT_F rc = { l, t, r, b };
    return rc;
}

static inline D2D1_ROUNDED_RECT MakeRoundedRect(const D2D1_RECT_F &r, float rx, float ry) {
    D2D1_ROUNDED_RECT rr = { r, rx, ry };
    return rr;
}

static inline D2D1_ELLIPSE MakeEllipse(float cx, float cy, float rx, float ry) {
    D2D1_ELLIPSE e = { { cx, cy }, rx, ry };
    return e;
}

static inline D2D1_MATRIX_3X2_F MatrixIdentity() {
    D2D1_MATRIX_3X2_F m = {};
    m._11 = 1.0f; m._12 = 0.0f;
    m._21 = 0.0f; m._22 = 1.0f;
    m._31 = 0.0f; m._32 = 0.0f;
    return m;
}

static inline D2D1_MATRIX_3X2_F MatrixRotation(float deg, float cx, float cy) {
    float rad = deg * 0.017453292519943295f;
    float c = cosf(rad);
    float s = sinf(rad);
    D2D1_MATRIX_3X2_F m = {};
    m._11 = c;  m._12 = s;
    m._21 = -s; m._22 = c;
    m._31 = cx - cx * c + cy * s;
    m._32 = cy - cx * s - cy * c;
    return m;
}

static inline D2D1_MATRIX_3X2_F MatrixScaleTranslate(float sx, float sy, float cx, float cy, float tx, float ty) {
    D2D1_MATRIX_3X2_F m = {};
    m._11 = sx; m._12 = 0.0f;
    m._21 = 0.0f; m._22 = sy;
    m._31 = cx - cx * sx + tx;
    m._32 = cy - cy * sy + ty;
    return m;
}

static inline float ClampF(float v, float lo, float hi) {
    return (v < lo) ? lo : ((v > hi) ? hi : v);
}

static inline float LerpF(float a, float b, float t) {
    return a + (b - a) * t;
}

static inline float EaseOutCubic(float t) {
    float u = 1.0f - ClampF(t, 0.0f, 1.0f);
    return 1.0f - u * u * u;
}

static inline float EaseOutQuint(float t) {
    float u = 1.0f - ClampF(t, 0.0f, 1.0f);
    float u2 = u * u;
    return 1.0f - u2 * u2 * u;
}

static inline float EaseInCubic(float t) {
    float u = ClampF(t, 0.0f, 1.0f);
    return u * u * u;
}

static inline void EnablePerMonitorDpiV2() {
    typedef BOOL (WINAPI *SetProcessDpiAwarenessContextFn)(HANDLE);
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (user32) {
        auto fn = reinterpret_cast<SetProcessDpiAwarenessContextFn>(
            GetProcAddress(user32, "SetProcessDpiAwarenessContext"));
        if (fn) {
            /* DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 == (HANDLE)-4 */
            fn(reinterpret_cast<HANDLE>(static_cast<intptr_t>(-4)));
        }
    }
}

static inline UINT GetWindowDpiSafe(HWND hwnd) {
    typedef UINT (WINAPI *GetDpiForWindowFn)(HWND);
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (user32 && hwnd) {
        auto fn = reinterpret_cast<GetDpiForWindowFn>(
            GetProcAddress(user32, "GetDpiForWindow"));
        if (fn) {
            UINT d = fn(hwnd);
            if (d >= 72) return d;
        }
    }
    HDC dc = GetDC(nullptr);
    UINT dpi = dc ? static_cast<UINT>(GetDeviceCaps(dc, LOGPIXELSX)) : 96;
    if (dc) ReleaseDC(nullptr, dc);
    return dpi >= 72 ? dpi : 96;
}

static inline UINT GetMonitorDpiSafe(HMONITOR mon, HWND fallback_hwnd) {
    if (mon) {
        typedef HRESULT (WINAPI *GetDpiForMonitorFn)(HMONITOR, int, UINT *, UINT *);
        HMODULE shcore = GetModuleHandleW(L"shcore.dll");
        if (!shcore) shcore = LoadLibraryW(L"shcore.dll");
        if (shcore) {
            auto fn = reinterpret_cast<GetDpiForMonitorFn>(GetProcAddress(shcore, "GetDpiForMonitor"));
            if (fn) {
                UINT dx = 0, dy = 0;
                if (SUCCEEDED(fn(mon, 0, &dx, &dy)) && dx >= 72) {
                    return dx;
                }
            }
        }
    }
    return GetWindowDpiSafe(fallback_hwnd);
}

static inline int GetSystemMetricsDpiSafe(int index, UINT dpi) {
    typedef int (WINAPI *GetSystemMetricsForDpiFn)(int, UINT);
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (user32) {
        auto fn = reinterpret_cast<GetSystemMetricsForDpiFn>(
            GetProcAddress(user32, "GetSystemMetricsForDpi"));
        if (fn) {
            return fn(index, dpi);
        }
    }
    return MulDiv(GetSystemMetrics(index), static_cast<int>(dpi), 96);
}

/* Detach IME from non-text windows so third-party IMEs (e.g. Sogou ~35MB) never inject into tray/panel. */
static inline void DisableWindowIme(HWND hwnd) {
    if (!hwnd) return;
    typedef HANDLE (WINAPI *ImmAssociateContextFn)(HWND, HANDLE);
    HMODULE imm32 = GetModuleHandleW(L"imm32.dll");
    if (!imm32) imm32 = LoadLibraryW(L"imm32.dll");
    if (imm32) {
        auto fn = reinterpret_cast<ImmAssociateContextFn>(GetProcAddress(imm32, "ImmAssociateContext"));
        if (fn) fn(hwnd, nullptr);
    }
}

/* Coalesce UI teardown on the host window, including nested popups. */
void ScheduleIdleCleanup(UINT delay_ms = 1200u);
void ScheduleDiagnosticCleanup();

/* Optional internal hook for standalone demo_main.cpp (never exposed in octans_ui_api.h). */
struct DemoMenuHooks {
    void (*on_action)(int action_id, void *user_ctx); /* 1=drain/charge, 2=toggle_chg, 3=toggle_theme, 4=cycle_count */
    bool (*handle_key)(WPARAM vk, void *user_ctx);
    void *user_ctx;
};

enum ScanPhase : uint8_t {
    SCAN_IDLE     = 0,
    SCAN_ACTIVE   = 1,
    SCAN_COMPLETE = 2
};

// Keep 0/1 compatible with the saved automatic/manual device field.
enum CapsuleAnchor : uint8_t {
    ANCHOR_AUTO, ANCHOR_CUSTOM, ANCHOR_FIRST, ANCHOR_BEFORE_APPS, ANCHOR_AFTER_APPS, ANCHOR_LAST
};

constexpr int kMinCapsuleGap = -6;
constexpr int kDefaultCapsuleGap = 2;
constexpr int kMaxCapsuleGap = 12;

struct DisplayPrefs {
    BatteryDisplayMode display_mode = DISPLAY_MODE_TRAY_ONLY;
    wchar_t taskbar_display[CCHDEVICENAME] = {};
    CapsuleAnchor capsule_anchor = ANCHOR_AUTO;
    int capsule_position = 1000000; // millionths of full taskbar travel
    bool capsule_numbers = true;
    bool capsule_bold = false;
    bool capsule_background = true;
    int capsule_gap = kDefaultCapsuleGap;
    int capsule_roundness = 100;
    int capsule_transparency = 0;
    ThemeMode theme_mode = THEME_MODE_SYSTEM;
    bool nebula_white = false;
    int poll_interval_seconds = 15;
};

enum DisplayField : unsigned {
    DISP_MODE = 1, DISP_SCREEN = 2, DISP_POSITION = 4, DISP_NUMBERS = 8,
    DISP_BOLD = 16, DISP_BACKGROUND = 32, DISP_ROUNDNESS = 64, DISP_TRANSPARENCY = 128,
    DISP_THEME = 256, DISP_INK = 512, DISP_POLL = 1024, DISP_GAP = 2048,
    DISP_ALL = 1023 | DISP_GAP // Poll intervals are stored separately.
};

struct DeviceDisplay {
    char id[64] = {};
    unsigned mask = 0;
    DisplayPrefs prefs;
};

DisplayPrefs DisplayFor(const char *id);
void ApplyDisplay(const char *id, const DisplayPrefs &prefs, unsigned fields);
bool HasCustomField(unsigned field);
bool DeviceDark(const char *id);
int NebulaInkStep(const char *id);
void PreviewNebulaInk(const char *id, float amount);

/* Global UI state owned by ui_api.cpp and shared with ui_panel/ui_tray. */
struct UiState : DisplayPrefs {
    DeviceDisplay displays[MAX_DEVICES] = {};
    int nebula_ink_step = -1;
    char ink_preview_id[64] = {};
    bool system_dark = false;
    DWORD ui_thread_id = 0;
    bool initialized = false;
    bool com_initialized = false;
    bool is_dark = false;
    bool modal_open = false;
    bool is_scanning = false;
    bool initial_scan_done = false;
    ScanPhase scan_phase = SCAN_IDLE;
    uint64_t scan_started_ms = 0;
    uint64_t scan_completed_ms = 0;
    bool refresh_pending = false;
    uint64_t last_inactive_hide_ms = 0;
    TrayStyle tray_style = TRAY_STYLE_OCTANS;
    UiLanguage language = UI_LANG_ZH_CN;
    float tray_scale = 0.0f;
    bool has_custom_panel_pos = false;
    int custom_panel_x = 0;
    int custom_panel_y = 0;

    /* Lightweight daily background version check (read-only, user-toggleable) */
    bool auto_check_updates = true;
    bool hide_sleeping_capsules = false;
    uint64_t last_update_check_sec = 0;
    bool update_available = false;
    bool update_check_running = false;
    char update_version[32] = {};

    octans_backend_ops_t ops = {};
    void (*request_background_refresh)(void *ctx) = nullptr;
    void *backend_ctx = nullptr;

    HWND host_hwnd = nullptr;
    HWND active_settings_hwnd = nullptr;
    HWND active_menu_hwnd = nullptr;

    SRWLOCK pending_lock = SRWLOCK_INIT;
    octans_device_view_t pending_devices[OCTANS_SNAPSHOT_CAP] = {};
    size_t pending_count = 0;
    bool has_pending_devices = false;

    octans_device_view_t devices[MAX_DEVICES] = {};
    size_t device_count = 0;

    /* Multi-device tray pinning: user can pin any number of devices simultaneously. */
    char pinned_ids[MAX_DEVICES][64] = {};
    size_t pinned_count = 0;

    /* User-removed devices (hidden until user clicks "扫描设备"). */
    char hidden_ids[MAX_DEVICES][64] = {};
    size_t hidden_count = 0;

    /* Per-device manual icon overrides persisted under [DeviceIcons] in config.ini. */
    struct DeviceKindOverride {
        char id[64];
        octans_device_kind_t kind;
    };
    DeviceKindOverride kind_overrides[MAX_DEVICES] = {};
    size_t kind_override_count = 0;
    octans_device_kind_t raw_kinds[MAX_DEVICES] = {};

    /* Per-device tray/panel style overrides persisted under [DeviceStyles] in config.ini. */
    struct DeviceStyleOverride {
        char id[64];
        uint8_t style; /* TrayStyle (0..2) */
    };
    DeviceStyleOverride style_overrides[MAX_DEVICES] = {};
    size_t style_override_count = 0;

    /* Per-device tray icon scale overrides persisted under [DeviceScales] in config.ini. */
    struct DeviceScaleOverride {
        char id[64];
        float scale; /* 0.0f .. kMaxTrayScale */
    };
    DeviceScaleOverride scale_overrides[MAX_DEVICES] = {};
    size_t scale_override_count = 0;

    /* Per-device low-battery alert settings persisted under [DeviceAlerts] in config.ini. */
    struct DeviceAlertConfig {
        char id[64];
        uint8_t enabled;   /* 1 = enabled, 0 = disabled */
        uint8_t threshold; /* 1..50 (default 10) */
    };
    DeviceAlertConfig alert_configs[MAX_DEVICES] = {};
    size_t alert_config_count = 0;

    /* Per-device in-memory low-battery alert latch (prevents repeated popups until recharged). */
    struct DeviceAlertLatch {
        char id[64];
        AlertDelivery delivery;
    };
    DeviceAlertLatch alert_latches[MAX_DEVICES] = {};
    size_t alert_latch_count = 0;

    DemoMenuHooks demo_hooks = {};
};

UiState &GetState();

/* Multi-pin, hidden, custom icon, per-device style/scale & alert helpers */
bool IsDevicePinned(const UiState &st, const char *device_id);
bool IsDeviceHidden(const UiState &st, const char *device_id);
bool HasDeviceKindOverride(const UiState &st, const char *device_id);
octans_device_kind_t GetDeviceKindOverride(const UiState &st, const char *device_id);
bool HasDeviceStyleOverride(const UiState &st, const char *device_id);
TrayStyle GetEffectiveDeviceStyle(const UiState &st, const char *device_id);
bool HasDeviceScaleOverride(const UiState &st, const char *device_id);
float GetEffectiveDeviceScale(const UiState &st, const char *device_id);
bool IsDeviceAlertEnabled(const UiState &st, const char *device_id);
int GetDeviceAlertThreshold(const UiState &st, const char *device_id);
size_t CountActivePinnedDevices(const UiState &st);

/* Shared controller actions called by panel & tray. */
void ActionTriggerRefresh();
void ActionTriggerFullScan(const char *taskbar_device = nullptr);
void ActionTogglePinDevice(const char *device_id);
void ActionRemoveDevice(const char *device_id);
void ActionSetDeviceKind(const char *device_id, octans_device_kind_t kind);
void ActionSetDeviceStyle(const char *device_id, int style_or_reset);
void ActionSetDeviceScale(const char *device_id, float scale_or_reset);
void ActionSetDeviceAlert(const char *device_id, bool enabled, int threshold);
void ActionShowContextMenu(int screen_x, int screen_y, int clicked_device_index, MenuMode mode);
void ActionPromptRenameDevice(int device_index);
void ActionRenameDeviceInline(int device_index, const wchar_t *raw_name);
void ActionToggleTrayStyle(TrayStyle style);
void ActionSetTrayScale(float scale);
void ActionResetPanelPosition();
void ActionSavePanelPosition(int x, int y);
void ActionToggleAutostart();
void ActionToggleAutoCheckUpdates();
void ActionToggleSleepingCapsules();
int DeviceQueryMode(const char *id);
bool SetDeviceQueryMode(const char *id, int mode);
void ActionSetPollIntervalSeconds(int seconds, const char *id);
void ActionSetThemeMode(ThemeMode mode);

void ActionTaskbarLeftClick(int anchor_x, int anchor_y, const char *device_id);
void ActionTaskbarRightClick(int screen_x, int screen_y, const char *device_id);
void ActionTaskbarAvailabilityChanged();
void ActionSetLanguage(UiLanguage lang);
void ActionShowAboutDialog();
void ActionShowFeedbackWindow(HMONITOR monitor);
using DiagnosticHandler = void (*)(int, const char *, size_t);
bool RequestDiagnostic(const octans_diag_request_t &req, DiagnosticHandler handler);
void DiscardDiagnostic(DiagnosticHandler handler);
/* Demo-only visual preview hook: pre-fill the feedback draft so the window
 * opens in a chosen finished state. kind: 0 adapt, 1 bug, 2 idea. When
 * sheet_open is set the diagnostic viewer layer is opened too. */
void FeedbackSeedDraftForDemo(int kind, int diag_done, int sheet_open);
void ActionRunDemoAction(int action_id);
void ActionRequestQuit();
void ActionSetDemoHooks(const DemoMenuHooks *hooks);

/* Helper: choose fallback primary device index when 0 pinned devices are active (-1 if none). */
int SelectFallbackTrayDeviceIndex(const octans_device_view_t *devices, size_t count);

constexpr int kPositionScale = 1000000;

/* Taskbar-aware monitor work area helper (docks flush against Windows taskbar hairline). */
RECT ComputeMonitorSafeWorkRect(const MONITORINFO &mi);

// When docked, the native corner preference casts a shadow across the
// taskbar but under the layered battery widget. Clip the painted border instead.
inline void SetPopupCorners(HWND hwnd, int w, int h, UINT dpi, bool docked) {
    DWORD corner = docked ? 1 : 2;
    DwmSetWindowAttribute(hwnd, 33, &corner, sizeof(corner));
    if (docked) {
        int diameter = MulDiv(16, dpi, 96);
        HRGN region = CreateRoundRectRgn(0, 0, w + 1, h + 1, diameter, diameter);
        if (region && !SetWindowRgn(hwnd, region, FALSE)) DeleteObject(region);
    }
}

// Win32 asks each owner-drawn popup for WM_PRINTCLIENT during the blend.
inline bool ClientAnimationsEnabled() {
    BOOL enabled = TRUE;
    return !SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &enabled, 0) || enabled;
}

inline void FadePopup(HWND hwnd, bool show) {
    if (!ClientAnimationsEnabled() || !AnimateWindow(hwnd, show ? 105 : 75, AW_BLEND | (show ? AW_ACTIVATE : AW_HIDE)))
        ShowWindow(hwnd, show ? SW_SHOW : SW_HIDE);
}

} /* namespace octans_ui */

#endif /* OCTANS_UI_INTERNAL_H */
