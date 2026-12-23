#include "ui_internal.h"
#include "ui_i18n.h"
#include "ui_theme.h"
#include "ui_fonts.h"
#include "ui_tray.h"
#include "ui_taskbar.h"
#include "ui_panel.h"
#include "ui_menu.h"
#include "ui_rename_dlg.h"
#include "ui_about_dlg.h"
#include "ui_feedback_dlg.h"
#include "ui_agent_dlg.h"
#include "ui_diagnostics.h"
#include "octans_capture.h"
#include "ui_updater.h"
#include "octans_version.h"
#include <stdio.h>
#include <stdlib.h>

namespace octans_ui {

static UiState g_state;
static UINT g_msg_taskbar_created = 0;
static constexpr UINT_PTR TIMER_SCAN_SETTLE      = 2;
static constexpr UINT_PTR TIMER_SCAN_DONE_FADE   = 3;
static constexpr UINT_PTR TIMER_IDLE_TRIM        = 4;
static constexpr UINT_PTR TIMER_AUTO_UPDATE_BOOT = 5;
static constexpr UINT_PTR TIMER_AUTO_UPDATE_POLL  = 6;
static constexpr UINT_PTR TIMER_SCAN_WATCHDOG     = 7;
static constexpr UINT_PTR TIMER_TASKBAR_REFRESH   = 8;
static constexpr UINT_PTR TIMER_DIAG_SETTLE       = 9;
static constexpr uint64_t kAutoUpdateIntervalSec = 86400ULL;
static octans_device_view_t g_deferred_devices[OCTANS_SNAPSHOT_CAP] = {};
static size_t g_deferred_count = 0;
static bool g_has_deferred = false;

static UpdateInfo g_cached_update = {};
static UpdateInfo g_bg_update_result = {};
static bool g_bg_update_ok = false;
static SRWLOCK g_bg_update_lock = SRWLOCK_INIT;
static HANDLE g_bg_update_thread = nullptr;
static volatile LONG g_bg_cancel = 0;

struct PendingTaskbarMenu {
    int x = 0;
    int y = 0;
    char device_id[64] = {};
    bool valid = false;
};
static PendingTaskbarMenu g_pending_tb_menu;

static constexpr BatteryDisplayMode ResolveDisplayModeConfig(int raw_mode, bool has_display) {
    if (raw_mode == static_cast<int>(DISPLAY_MODE_TRAY_ONLY)) return DISPLAY_MODE_TRAY_ONLY;
    if (raw_mode == static_cast<int>(DISPLAY_MODE_TASKBAR_ONLY)) return DISPLAY_MODE_TASKBAR_ONLY;
    if (raw_mode == static_cast<int>(DISPLAY_MODE_BOTH)) return DISPLAY_MODE_BOTH;
    return has_display ? DISPLAY_MODE_BOTH : DISPLAY_MODE_TRAY_ONLY;
}

static_assert(ResolveDisplayModeConfig(-1, false) == DISPLAY_MODE_TRAY_ONLY);
static_assert(ResolveDisplayModeConfig(-1, true) == DISPLAY_MODE_BOTH);
static_assert(ResolveDisplayModeConfig(0, true) == DISPLAY_MODE_TRAY_ONLY);
static_assert(ResolveDisplayModeConfig(1, true) == DISPLAY_MODE_TASKBAR_ONLY);
static_assert(ResolveDisplayModeConfig(2, false) == DISPLAY_MODE_BOTH);

static constexpr ThemeMode ResolveThemeModeConfig(int raw_mode) {
    if (raw_mode == static_cast<int>(THEME_MODE_LIGHT)) return THEME_MODE_LIGHT;
    if (raw_mode == static_cast<int>(THEME_MODE_DARK))  return THEME_MODE_DARK;
    return THEME_MODE_SYSTEM;
}

static bool ResolveEffectiveDarkMode(ThemeMode mode) {
    if (mode == THEME_MODE_LIGHT) return false;
    if (mode == THEME_MODE_DARK)  return true;
    return DetectSystemDarkMode();
}

static void EnsureDefaultTaskbarDisplay(wchar_t (&display)[CCHDEVICENAME]) {
    if (display[0]) return;
    HMONITOR primary = MonitorFromPoint(POINT{ 0, 0 }, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFOEXW mi = {};
    mi.cbSize = sizeof(mi);
    if (primary && GetMonitorInfoW(primary, reinterpret_cast<MONITORINFO *>(&mi)) && mi.szDevice[0]) {
        wcsncpy(display, mi.szDevice, CCHDEVICENAME - 1);
        display[CCHDEVICENAME - 1] = L'\0';
    }
}

static void GetUiIniPath(wchar_t out_dir[MAX_PATH], wchar_t out_ini[MAX_PATH]) {
    wchar_t appdata[MAX_PATH] = {};
    DWORD n = GetEnvironmentVariableW(L"APPDATA", appdata, MAX_PATH);
    if (n > 0 && n < MAX_PATH - 32) {
        _snwprintf(out_dir, MAX_PATH - 1, L"%ls\\Octans", appdata);
        out_dir[MAX_PATH - 1] = L'\0';
        _snwprintf(out_ini, MAX_PATH - 1, L"%ls\\Octans\\config.ini", appdata);
        out_ini[MAX_PATH - 1] = L'\0';
    } else {
        out_dir[0] = L'\0';
        wcscpy(out_ini, L"octans.ini");
    }
}

static constexpr void CopyDisplayFields(DisplayPrefs &dst, const DisplayPrefs &src, unsigned mask) {
    if (mask & DISP_TRANSPARENCY) dst.capsule_transparency = src.capsule_transparency;
    if (mask & DISP_THEME) dst.theme_mode = src.theme_mode;
    if (mask & DISP_INK) dst.nebula_white = src.nebula_white;
    if (mask & DISP_POLL) dst.poll_interval_seconds = src.poll_interval_seconds;
    if (mask & DISP_MODE) dst.display_mode = src.display_mode;
    if (mask & DISP_SCREEN) {
        for (size_t i = 0; i < CCHDEVICENAME; ++i) dst.taskbar_display[i] = src.taskbar_display[i];
    }
    if (mask & DISP_POSITION) {
        dst.capsule_anchor = src.capsule_anchor;
        dst.capsule_position = src.capsule_position;
    }
    if (mask & DISP_GAP) dst.capsule_gap = src.capsule_gap;
    if (mask & DISP_NUMBERS) dst.capsule_numbers = src.capsule_numbers;
    if (mask & DISP_BOLD) dst.capsule_bold = src.capsule_bold;
    if (mask & DISP_BACKGROUND) dst.capsule_background = src.capsule_background;
    if (mask & DISP_ROUNDNESS) dst.capsule_roundness = src.capsule_roundness;
}

static constexpr bool CheckDisplayOverrides() {
    DisplayPrefs local, global;
    local.display_mode = DISPLAY_MODE_TASKBAR_ONLY;
    local.capsule_anchor = ANCHOR_CUSTOM;
    local.capsule_position = 345678;
    local.capsule_gap = 0;
    local.capsule_bold = true;
    local.capsule_numbers = false;
    local.taskbar_display[0] = L'B';
    global.capsule_roundness = 25;
    // A global bold change removes only the weight override.
    unsigned fields = DISP_MODE | DISP_POSITION | DISP_BOLD | DISP_NUMBERS | DISP_SCREEN | DISP_GAP;
    DisplayPrefs effective = global;
    CopyDisplayFields(effective, local, fields & ~DISP_BOLD);
    return effective.display_mode == DISPLAY_MODE_TASKBAR_ONLY && effective.taskbar_display[0] == L'B' &&
           effective.capsule_position == 345678 && effective.capsule_anchor == ANCHOR_CUSTOM &&
           !effective.capsule_bold && !effective.capsule_numbers && effective.capsule_roundness == 25 &&
           effective.capsule_gap == 0 && global.capsule_gap == kDefaultCapsuleGap &&
           global.display_mode == DISPLAY_MODE_TRAY_ONLY && global.capsule_numbers;
}
static_assert(CheckDisplayOverrides());

static DeviceDisplay *FindDisplay(const char *id, bool create = false) {
    if (!id || !*id) return nullptr;
    DeviceDisplay *empty = nullptr;
    for (auto &entry : g_state.displays) {
        if (entry.mask && !strcmp(entry.id, id)) return &entry;
        if (!entry.mask && !empty) empty = &entry;
    }
    if (!create || !empty) return nullptr;
    *empty = {};
    strncpy(empty->id, id, sizeof(empty->id) - 1);
    return empty;
}

DisplayPrefs DisplayFor(const char *id) {
    DisplayPrefs p = g_state;
    if (auto *entry = FindDisplay(id)) CopyDisplayFields(p, entry->prefs, entry->mask);
    if (p.display_mode != DISPLAY_MODE_TRAY_ONLY) EnsureDefaultTaskbarDisplay(p.taskbar_display);
    return p;
}

bool HasCustomField(unsigned field) {
    for (const auto &entry : g_state.displays) if (entry.mask & field) return true;
    return false;
}

bool DeviceDark(const char *id) {
    const auto *entry = FindDisplay(id);
    if (!entry || !(entry->mask & DISP_THEME)) return g_state.is_dark;
    const auto mode = entry->prefs.theme_mode;
    return mode == THEME_MODE_SYSTEM ? g_state.system_dark : mode == THEME_MODE_DARK;
}

int NebulaInkStep(const char *id) {
    if (g_state.nebula_ink_step >= 0 && (!g_state.ink_preview_id[0] || !strcmp(g_state.ink_preview_id, id)))
        return g_state.nebula_ink_step;
    const auto *entry = FindDisplay(id);
    return (entry && (entry->mask & DISP_INK) ? entry->prefs.nebula_white : g_state.nebula_white) ? 4 : 0;
}

// Store only explicit overrides. The device ID, not the transient slot, owns the row.
static void StoreDisplay(const DeviceDisplay &entry) {
    if (g_state.demo_hooks.on_action) return;
    wchar_t dir[MAX_PATH] = {}, ini[MAX_PATH] = {}, key[64] = {}, value[160] = {};
    GetUiIniPath(dir, ini);
    if (dir[0]) CreateDirectoryW(dir, nullptr);
    if (!MultiByteToWideChar(CP_UTF8, 0, entry.id, -1, key, 64)) return;
    const auto &p = entry.prefs;
    const unsigned display_mask = entry.mask & DISP_ALL;
    wchar_t gap[8] = {};
    if (display_mask & DISP_GAP) _snwprintf(gap, 7, L"%d,", p.capsule_gap);
    _snwprintf(value, 159, L"%u,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%ls%ls", display_mask,
        static_cast<int>(p.display_mode), p.capsule_anchor, p.capsule_position, p.capsule_numbers,
        p.capsule_bold, p.capsule_background, p.capsule_roundness, p.capsule_transparency, p.theme_mode, p.nebula_white, gap, p.taskbar_display);
    WritePrivateProfileStringW(L"DeviceDisplay", key, display_mask ? value : nullptr, ini);
}

static void LoadDeviceDisplays(const wchar_t *ini) {
    for (auto &entry : g_state.displays) entry = {};
    wchar_t rows[4096] = {};
    GetPrivateProfileSectionW(L"DeviceDisplay", rows, ARRAYSIZE(rows), ini);
    for (wchar_t *row = rows, *next; *row; row = next) {
        next = row + wcslen(row) + 1;
        wchar_t *data = wcschr(row, L'=');
        if (!data) continue;
        *data++ = 0;
        char id[64] = {};
        if (!WideCharToMultiByte(CP_UTF8, 0, row, -1, id, sizeof(id), nullptr, nullptr)) continue;
        // Eight (v2.1.8) or eleven integers, optional gap, then the display name.
        int v[12] = {};
        bool valid = true;
        size_t fields = 0;
        for (int &n : v) {
            if ((fields == 8 || fields == 11) && !wcschr(data, L',')) break;
            ++fields;
            wchar_t *end = nullptr;
            n = wcstol(data, &end, 10);
            if (end == data || *end != L',' || (n < 0 && fields != 12)) { valid = false; break; }
            data = end + 1;
        }
        if (!valid || v[8] > 100 || v[9] > 2 || v[10] > 1 || !v[0] || (v[0] & ~DISP_ALL) || v[1] > 2 || v[3] > kPositionScale ||
            v[7] > 100 || wcslen(data) >= CCHDEVICENAME) continue;
        auto *entry = FindDisplay(id, true);
        if (!entry) continue;
        entry->mask = v[0];
        auto &p = entry->prefs;
        p.display_mode = static_cast<BatteryDisplayMode>(v[1]);
        p.capsule_anchor = v[2] <= ANCHOR_LAST ? static_cast<CapsuleAnchor>(v[2]) : ANCHOR_AUTO;
        p.capsule_position = v[3];
        p.capsule_numbers = v[4] != 0;
        p.capsule_bold = v[5] != 0;
        p.capsule_background = v[6] != 0;
        p.capsule_roundness = v[7];
        p.capsule_transparency = v[8];
        p.theme_mode = static_cast<ThemeMode>(v[9]);
        p.nebula_white = v[10] != 0;
        if (fields == 12 && v[11] >= kMinCapsuleGap && v[11] <= kMaxCapsuleGap) p.capsule_gap = v[11];
        else entry->mask &= ~DISP_GAP;
        wcscpy(p.taskbar_display, data);
    }
    GetPrivateProfileSectionW(L"DevicePoll", rows, ARRAYSIZE(rows), ini);
    for (wchar_t *row = rows, *next; *row; row = next) {
        next = row + wcslen(row) + 1;
        wchar_t *value = wcschr(row, L'=');
        if (!value) continue;
        *value++ = 0;
        int seconds = _wtoi(value);
        char id[64] = {};
        if (seconds < 15 || seconds > 300 || !WideCharToMultiByte(CP_UTF8, 0, row, -1, id, 64, nullptr, nullptr)) continue;
        if (auto *entry = FindDisplay(id, true)) {
            entry->mask |= DISP_POLL;
            entry->prefs.poll_interval_seconds = seconds;
        }
    }
}

static void LoadUiConfig() {
    wchar_t dir[MAX_PATH] = {};
    wchar_t ini[MAX_PATH] = {};
    GetUiIniPath(dir, ini);

    LoadDeviceDisplays(ini);
    int poll_interval_seconds = static_cast<int>(GetPrivateProfileIntW(L"General", L"PollIntervalSeconds", 15, ini));
    if (poll_interval_seconds < 15) poll_interval_seconds = 15;
    if (poll_interval_seconds > 300) poll_interval_seconds = 300;
    g_state.poll_interval_seconds = poll_interval_seconds;

    int style_v = static_cast<int>(GetPrivateProfileIntW(L"UI", L"TrayStyle", 0, ini));
    if (style_v == 1) g_state.tray_style = TRAY_STYLE_NEBULA;
    else if (style_v == 2) g_state.tray_style = TRAY_STYLE_PULSAR;
    else if (style_v == 3) g_state.tray_style = TRAY_STYLE_QUASAR;
    else g_state.tray_style = TRAY_STYLE_OCTANS;

    int scale_pct = static_cast<int>(GetPrivateProfileIntW(L"UI", L"TrayScalePct", 50, ini));
    g_state.tray_scale = ClampF(static_cast<float>(scale_pct) / 100.0f, 0.0f, kMaxTrayScale);

    g_state.has_custom_panel_pos = (GetPrivateProfileIntW(L"UI", L"PanelPosCustom", 0, ini) != 0);
    wchar_t pos_w[32] = {};
    GetPrivateProfileStringW(L"UI", L"PanelPosX", L"0", pos_w, 32, ini);
    g_state.custom_panel_x = _wtoi(pos_w);
    GetPrivateProfileStringW(L"UI", L"PanelPosY", L"0", pos_w, 32, ini);
    g_state.custom_panel_y = _wtoi(pos_w);

    g_state.auto_check_updates = (GetPrivateProfileIntW(L"UI", L"AutoCheckUpdates", 1, ini) != 0);
    g_state.theme_mode = ResolveThemeModeConfig(static_cast<int>(GetPrivateProfileIntW(L"UI", L"ThemeMode", 0, ini)));
    g_state.is_dark = ResolveEffectiveDarkMode(g_state.theme_mode);
    GetPrivateProfileStringW(L"UI", L"TaskbarDisplay", L"", g_state.taskbar_display, CCHDEVICENAME, ini);
    int raw_disp_mode = static_cast<int>(GetPrivateProfileIntW(L"UI", L"DisplayMode", -1, ini));
    g_state.display_mode = ResolveDisplayModeConfig(raw_disp_mode, g_state.taskbar_display[0] != L'\0');
    const UINT legacy_anchor = GetPrivateProfileIntW(L"UI", L"CapsuleFixedPos", 0, ini) ? ANCHOR_CUSTOM : ANCHOR_AUTO;
    const UINT anchor = GetPrivateProfileIntW(L"UI", L"CapsuleAnchor", legacy_anchor, ini);
    g_state.capsule_anchor = anchor <= ANCHOR_LAST ? static_cast<CapsuleAnchor>(anchor) : ANCHOR_AUTO;
    g_state.nebula_white = GetPrivateProfileIntW(L"UI", L"NebulaWhite", 0, ini) != 0;
    g_state.nebula_ink_step = -1;
    g_state.system_dark = DetectSystemDarkMode();
    UINT transparency = GetPrivateProfileIntW(L"UI", L"CapsuleTransparency", 0, ini);
    g_state.capsule_transparency = transparency <= 100 ? static_cast<int>(transparency) : 0;
    const int legacy = static_cast<int>(GetPrivateProfileIntW(L"UI", L"CapsuleFixedPct", 100, ini));
    const int fallback = legacy < 0 ? 0 : legacy > 100 ? kPositionScale : legacy * (kPositionScale / 100);
    g_state.capsule_position = static_cast<int>(GetPrivateProfileIntW(L"UI", L"CapsulePosition", fallback, ini));
    g_state.hide_sleeping_capsules = GetPrivateProfileIntW(L"UI", L"HideSleepingCapsules", 0, ini) != 0;
    g_state.capsule_numbers = GetPrivateProfileIntW(L"UI", L"CapsuleNumbers", 1, ini) != 0;
    const int gap = static_cast<int>(GetPrivateProfileIntW(L"UI", L"CapsuleGap", kDefaultCapsuleGap, ini));
    g_state.capsule_gap = gap >= kMinCapsuleGap && gap <= kMaxCapsuleGap ? gap : kDefaultCapsuleGap;
    g_state.capsule_bold = GetPrivateProfileIntW(L"UI", L"CapsuleBold", 0, ini) != 0;
    g_state.capsule_background = GetPrivateProfileIntW(L"UI", L"CapsuleBackground", 1, ini) != 0;
    const int roundness = static_cast<int>(GetPrivateProfileIntW(L"UI", L"CapsuleRoundness", 100, ini));
    g_state.capsule_roundness = roundness < 0 ? 0 : roundness > 100 ? 100 : roundness;
    if (g_state.capsule_position < 0) g_state.capsule_position = 0;
    if (g_state.capsule_position > kPositionScale) g_state.capsule_position = kPositionScale;
    if (g_state.display_mode != DISPLAY_MODE_TRAY_ONLY && !g_state.taskbar_display[0]) {
        EnsureDefaultTaskbarDisplay(g_state.taskbar_display);
    }
    wchar_t lang_w[16] = {};
    GetPrivateProfileStringW(L"UI", L"Language", L"", lang_w, 16, ini);
    UiLanguage parsed_lang = UI_LANG_ZH_CN;
    if (lang_w[0] && ParseLanguageCode(lang_w, &parsed_lang)) {
        g_state.language = parsed_lang;
    } else {
        g_state.language = DetectSystemLanguage();
    }
    wchar_t chk_w[32] = {};
    GetPrivateProfileStringW(L"UI", L"LastUpdateCheckSec", L"0", chk_w, 32, ini);
    g_state.last_update_check_sec = static_cast<uint64_t>(_wcstoui64(chk_w, nullptr, 10));

    wchar_t pins_w[1024] = {};
    GetPrivateProfileStringW(L"UI", L"PinnedIds", L"", pins_w, 1024, ini);
    g_state.pinned_count = 0;
    for (size_t i = 0; i < MAX_DEVICES; ++i) g_state.pinned_ids[i][0] = '\0';

    if (pins_w[0] != L'\0') {
        char pins_u8[1024] = {};
        WideCharToMultiByte(CP_UTF8, 0, pins_w, -1, pins_u8, sizeof(pins_u8), nullptr, nullptr);
        const char *p = pins_u8;
        while (*p && g_state.pinned_count < MAX_DEVICES) {
            const char *comma = strchr(p, ',');
            size_t len = comma ? static_cast<size_t>(comma - p) : strlen(p);
            if (len > 0) {
                if (len >= sizeof(g_state.pinned_ids[0])) len = sizeof(g_state.pinned_ids[0]) - 1;
                memcpy(g_state.pinned_ids[g_state.pinned_count], p, len);
                g_state.pinned_ids[g_state.pinned_count][len] = '\0';
                g_state.pinned_count++;
            }
            if (!comma) break;
            p = comma + 1;
        }
    }

    wchar_t hid_w[1024] = {};
    GetPrivateProfileStringW(L"UI", L"HiddenIds", L"", hid_w, 1024, ini);
    g_state.hidden_count = 0;
    for (size_t i = 0; i < MAX_DEVICES; ++i) g_state.hidden_ids[i][0] = '\0';

    if (hid_w[0] != L'\0') {
        char hid_u8[1024] = {};
        WideCharToMultiByte(CP_UTF8, 0, hid_w, -1, hid_u8, sizeof(hid_u8), nullptr, nullptr);
        const char *p = hid_u8;
        while (*p && g_state.hidden_count < MAX_DEVICES) {
            const char *comma = strchr(p, ',');
            size_t len = comma ? static_cast<size_t>(comma - p) : strlen(p);
            if (len > 0) {
                if (len >= sizeof(g_state.hidden_ids[0])) len = sizeof(g_state.hidden_ids[0]) - 1;
                memcpy(g_state.hidden_ids[g_state.hidden_count], p, len);
                g_state.hidden_ids[g_state.hidden_count][len] = '\0';
                g_state.hidden_count++;
            }
            if (!comma) break;
            p = comma + 1;
        }
    }

    g_state.kind_override_count = 0;
    for (size_t i = 0; i < MAX_DEVICES; ++i) {
        g_state.kind_overrides[i].id[0] = '\0';
        g_state.kind_overrides[i].kind = OCTANS_DEV_UNKNOWN;
    }
    wchar_t icon_sec[2048] = {};
    if (GetPrivateProfileSectionW(L"DeviceIcons", icon_sec, 2048, ini) > 0) {
        const wchar_t *p = icon_sec;
        while (*p != L'\0' && g_state.kind_override_count < MAX_DEVICES) {
            const wchar_t *eq = wcschr(p, L'=');
            if (eq && eq > p && eq[1] != L'\0') {
                int kv = _wtoi(eq + 1);
                if (kv >= static_cast<int>(OCTANS_DEV_MOUSE) && kv <= static_cast<int>(OCTANS_DEV_OTHER)) {
                    wchar_t wid[64] = {};
                    size_t wlen = static_cast<size_t>(eq - p);
                    if (wlen >= 64) wlen = 63;
                    wmemcpy(wid, p, wlen);
                    wid[wlen] = L'\0';
                    char id_u8[64] = {};
                    WideCharToMultiByte(CP_UTF8, 0, wid, -1, id_u8, sizeof(id_u8), nullptr, nullptr);
                    if (id_u8[0]) {
                        strncpy(g_state.kind_overrides[g_state.kind_override_count].id, id_u8, 63);
                        g_state.kind_overrides[g_state.kind_override_count].id[63] = '\0';
                        g_state.kind_overrides[g_state.kind_override_count].kind = static_cast<octans_device_kind_t>(kv);
                        g_state.kind_override_count++;
                    }
                }
            }
            p += wcslen(p) + 1;
        }
    }

    g_state.style_override_count = 0;
    for (size_t i = 0; i < MAX_DEVICES; ++i) {
        g_state.style_overrides[i].id[0] = '\0';
        g_state.style_overrides[i].style = 0;
    }
    wchar_t style_sec[2048] = {};
    if (GetPrivateProfileSectionW(L"DeviceStyles", style_sec, 2048, ini) > 0) {
        const wchar_t *p = style_sec;
        while (*p != L'\0' && g_state.style_override_count < MAX_DEVICES) {
            const wchar_t *eq = wcschr(p, L'=');
            if (eq && eq > p && eq[1] != L'\0') {
                int sv = _wtoi(eq + 1);
                if (sv >= 0 && sv <= 3) {
                    wchar_t wid[64] = {};
                    size_t wlen = static_cast<size_t>(eq - p);
                    if (wlen >= 64) wlen = 63;
                    wmemcpy(wid, p, wlen);
                    wid[wlen] = L'\0';
                    char id_u8[64] = {};
                    WideCharToMultiByte(CP_UTF8, 0, wid, -1, id_u8, sizeof(id_u8), nullptr, nullptr);
                    if (id_u8[0]) {
                        auto &so = g_state.style_overrides[g_state.style_override_count++];
                        strncpy(so.id, id_u8, 63);
                        so.id[63] = '\0';
                        so.style = static_cast<uint8_t>(sv);
                    }
                }
            }
            p += wcslen(p) + 1;
        }
    }

    g_state.scale_override_count = 0;
    for (size_t i = 0; i < MAX_DEVICES; ++i) {
        g_state.scale_overrides[i].id[0] = '\0';
        g_state.scale_overrides[i].scale = kDefaultTrayScale;
    }
    wchar_t scale_sec[2048] = {};
    if (GetPrivateProfileSectionW(L"DeviceScales", scale_sec, 2048, ini) > 0) {
        const wchar_t *p = scale_sec;
        while (*p != L'\0' && g_state.scale_override_count < MAX_DEVICES) {
            const wchar_t *eq = wcschr(p, L'=');
            if (eq && eq > p && eq[1] != L'\0') {
                int spct = _wtoi(eq + 1);
                if (spct >= 0 && spct <= 150) {
                    wchar_t wid[64] = {};
                    size_t wlen = static_cast<size_t>(eq - p);
                    if (wlen >= 64) wlen = 63;
                    wmemcpy(wid, p, wlen);
                    wid[wlen] = L'\0';
                    char id_u8[64] = {};
                    WideCharToMultiByte(CP_UTF8, 0, wid, -1, id_u8, sizeof(id_u8), nullptr, nullptr);
                    if (id_u8[0]) {
                        auto &sc = g_state.scale_overrides[g_state.scale_override_count++];
                        strncpy(sc.id, id_u8, 63);
                        sc.id[63] = '\0';
                        sc.scale = ClampF(static_cast<float>(spct) / 100.0f, 0.0f, kMaxTrayScale);
                    }
                }
            }
            p += wcslen(p) + 1;
        }
    }

    g_state.alert_config_count = 0;
    for (size_t i = 0; i < MAX_DEVICES; ++i) {
        g_state.alert_configs[i].id[0] = '\0';
        g_state.alert_configs[i].enabled = 0;
        g_state.alert_configs[i].threshold = static_cast<uint8_t>(kDefaultLowBatteryAlertPct);
    }
    wchar_t alert_sec[2048] = {};
    if (GetPrivateProfileSectionW(L"DeviceAlerts", alert_sec, 2048, ini) > 0) {
        const wchar_t *p = alert_sec;
        while (*p != L'\0' && g_state.alert_config_count < MAX_DEVICES) {
            const wchar_t *eq = wcschr(p, L'=');
            if (eq && eq > p && eq[1] != L'\0') {
                int raw = _wtoi(eq + 1);
                bool en = (raw > 0);
                int thr = (raw == 0) ? kDefaultLowBatteryAlertPct : (raw < 0 ? -raw : raw);
                if (thr < kMinAlertPct) thr = kMinAlertPct;
                if (thr > kMaxAlertPct) thr = kMaxAlertPct;

                wchar_t wid[64] = {};
                size_t wlen = static_cast<size_t>(eq - p);
                if (wlen >= 64) wlen = 63;
                wmemcpy(wid, p, wlen);
                wid[wlen] = L'\0';
                char id_u8[64] = {};
                WideCharToMultiByte(CP_UTF8, 0, wid, -1, id_u8, sizeof(id_u8), nullptr, nullptr);
                if (id_u8[0]) {
                    auto &ac = g_state.alert_configs[g_state.alert_config_count++];
                    strncpy(ac.id, id_u8, 63);
                    ac.id[63] = '\0';
                    ac.enabled = en ? 1u : 0u;
                    ac.threshold = static_cast<uint8_t>(thr);
                }
            }
            p += wcslen(p) + 1;
        }
    }
}

static void SaveUiConfig() {
    if (g_state.demo_hooks.on_action != nullptr) return;

    wchar_t dir[MAX_PATH] = {};
    wchar_t ini[MAX_PATH] = {};
    GetUiIniPath(dir, ini);
    if (dir[0]) CreateDirectoryW(dir, nullptr);

    wchar_t buf[32] = {};
    _snwprintf(buf, 31, L"%d", static_cast<int>(g_state.tray_style));
    WritePrivateProfileStringW(L"UI", L"TrayStyle", buf, ini);

    int pct = static_cast<int>(roundf(ClampF(g_state.tray_scale, 0.0f, kMaxTrayScale) * 100.0f));
    _snwprintf(buf, 31, L"%d", pct);
    WritePrivateProfileStringW(L"UI", L"TrayScalePct", buf, ini);

    WritePrivateProfileStringW(L"UI", L"PanelPosCustom", g_state.has_custom_panel_pos ? L"1" : L"0", ini);
    _snwprintf(buf, 31, L"%d", g_state.custom_panel_x);
    WritePrivateProfileStringW(L"UI", L"PanelPosX", buf, ini);
    _snwprintf(buf, 31, L"%d", g_state.custom_panel_y);
    WritePrivateProfileStringW(L"UI", L"PanelPosY", buf, ini);

    WritePrivateProfileStringW(L"UI", L"AutoCheckUpdates", g_state.auto_check_updates ? L"1" : L"0", ini);
    _snwprintf(buf, 31, L"%d", static_cast<int>(g_state.theme_mode));
    WritePrivateProfileStringW(L"UI", L"ThemeMode", buf, ini);
    _snwprintf(buf, 31, L"%d", static_cast<int>(g_state.display_mode));
    WritePrivateProfileStringW(L"UI", L"DisplayMode", buf, ini);
    WritePrivateProfileStringW(L"UI", L"CapsuleFixedPos", g_state.capsule_anchor == ANCHOR_CUSTOM ? L"1" : L"0", ini);
    _snwprintf(buf, 31, L"%d", static_cast<int>(g_state.capsule_anchor));
    WritePrivateProfileStringW(L"UI", L"CapsuleAnchor", buf, ini);
    WritePrivateProfileStringW(L"UI", L"NebulaWhite", g_state.nebula_white ? L"1" : L"0", ini);
    _snwprintf(buf, 31, L"%d", g_state.capsule_position);
    WritePrivateProfileStringW(L"UI", L"CapsulePosition", buf, ini);
    WritePrivateProfileStringW(L"UI", L"HideSleepingCapsules", g_state.hide_sleeping_capsules ? L"1" : L"0", ini);
    WritePrivateProfileStringW(L"UI", L"CapsuleNumbers", g_state.capsule_numbers ? L"1" : L"0", ini);
    WritePrivateProfileStringW(L"UI", L"CapsuleBold", g_state.capsule_bold ? L"1" : L"0", ini);
    WritePrivateProfileStringW(L"UI", L"CapsuleBackground", g_state.capsule_background ? L"1" : L"0", ini);
    _snwprintf(buf, 31, L"%d", g_state.capsule_gap);
    WritePrivateProfileStringW(L"UI", L"CapsuleGap", buf, ini);
    _snwprintf(buf, 31, L"%d", g_state.capsule_roundness);
    WritePrivateProfileStringW(L"UI", L"CapsuleRoundness", buf, ini);
    _snwprintf(buf, 31, L"%d", g_state.capsule_transparency);
    WritePrivateProfileStringW(L"UI", L"CapsuleTransparency", buf, ini);
    WritePrivateProfileStringW(L"UI", L"TaskbarDisplay", g_state.taskbar_display, ini);
    WritePrivateProfileStringW(L"UI", L"Language", GetLanguageCode(g_state.language), ini);
    _snwprintf(buf, 31, L"%llu", static_cast<unsigned long long>(g_state.last_update_check_sec));
    WritePrivateProfileStringW(L"UI", L"LastUpdateCheckSec", buf, ini);


    char pins_u8[1024] = {};
    size_t pos = 0;
    for (size_t i = 0; i < g_state.pinned_count && i < MAX_DEVICES; ++i) {
        if (!g_state.pinned_ids[i][0]) continue;
        size_t len = strlen(g_state.pinned_ids[i]);
        if (pos + len + 2 >= sizeof(pins_u8)) break;
        if (pos > 0) pins_u8[pos++] = ',';
        memcpy(pins_u8 + pos, g_state.pinned_ids[i], len);
        pos += len;
    }
    pins_u8[pos] = '\0';

    wchar_t pins_w[1024] = {};
    if (pos > 0) {
        MultiByteToWideChar(CP_UTF8, 0, pins_u8, -1, pins_w, 1024);
    }
    WritePrivateProfileStringW(L"UI", L"PinnedIds", pins_w, ini);

    char hid_u8[1024] = {};
    size_t hpos = 0;
    for (size_t i = 0; i < g_state.hidden_count && i < MAX_DEVICES; ++i) {
        if (!g_state.hidden_ids[i][0]) continue;
        size_t len = strlen(g_state.hidden_ids[i]);
        if (hpos + len + 2 >= sizeof(hid_u8)) break;
        if (hpos > 0) hid_u8[hpos++] = ',';
        memcpy(hid_u8 + hpos, g_state.hidden_ids[i], len);
        hpos += len;
    }
    hid_u8[hpos] = '\0';

    wchar_t hid_w[1024] = {};
    if (hpos > 0) {
        MultiByteToWideChar(CP_UTF8, 0, hid_u8, -1, hid_w, 1024);
    }
    WritePrivateProfileStringW(L"UI", L"HiddenIds", hid_w, ini);
}

UiState &GetState() {
    return g_state;
}

bool IsDevicePinned(const UiState &st, const char *device_id) {
    if (!device_id || !device_id[0]) return false;
    for (size_t i = 0; i < st.pinned_count && i < MAX_DEVICES; ++i) {
        if (strcmp(st.pinned_ids[i], device_id) == 0) {
            return true;
        }
    }
    return false;
}

bool IsDeviceHidden(const UiState &st, const char *device_id) {
    if (!device_id || !device_id[0]) return false;
    for (size_t i = 0; i < st.hidden_count && i < MAX_DEVICES; ++i) {
        if (strcmp(st.hidden_ids[i], device_id) == 0) {
            return true;
        }
    }
    return false;
}

bool HasDeviceKindOverride(const UiState &st, const char *device_id) {
    return GetDeviceKindOverride(st, device_id) != OCTANS_DEV_UNKNOWN;
}

octans_device_kind_t GetDeviceKindOverride(const UiState &st, const char *device_id) {
    if (!device_id || !device_id[0]) return OCTANS_DEV_UNKNOWN;
    for (size_t i = 0; i < st.kind_override_count && i < MAX_DEVICES; ++i) {
        if (strcmp(st.kind_overrides[i].id, device_id) == 0) {
            return st.kind_overrides[i].kind;
        }
    }
    return OCTANS_DEV_UNKNOWN;
}

bool HasDeviceStyleOverride(const UiState &st, const char *device_id) {
    if (!device_id || !device_id[0]) return false;
    for (size_t i = 0; i < st.style_override_count && i < MAX_DEVICES; ++i) {
        if (strcmp(st.style_overrides[i].id, device_id) == 0) return true;
    }
    return false;
}

TrayStyle GetEffectiveDeviceStyle(const UiState &st, const char *device_id) {
    if (device_id && device_id[0]) {
        for (size_t i = 0; i < st.style_override_count && i < MAX_DEVICES; ++i) {
            if (strcmp(st.style_overrides[i].id, device_id) == 0) {
                uint8_t s = st.style_overrides[i].style;
                if (s == 1) return TRAY_STYLE_NEBULA;
                if (s == 2) return TRAY_STYLE_PULSAR;
                if (s == 3) return TRAY_STYLE_QUASAR;
                return TRAY_STYLE_OCTANS;
            }
        }
    }
    return st.tray_style;
}

bool HasDeviceScaleOverride(const UiState &st, const char *device_id) {
    if (!device_id || !device_id[0]) return false;
    for (size_t i = 0; i < st.scale_override_count && i < MAX_DEVICES; ++i) {
        if (strcmp(st.scale_overrides[i].id, device_id) == 0) return true;
    }
    return false;
}

float GetEffectiveDeviceScale(const UiState &st, const char *device_id) {
    if (device_id && device_id[0]) {
        for (size_t i = 0; i < st.scale_override_count && i < MAX_DEVICES; ++i) {
            if (strcmp(st.scale_overrides[i].id, device_id) == 0) {
                return ClampF(st.scale_overrides[i].scale, 0.0f, kMaxTrayScale);
            }
        }
    }
    return st.tray_scale;
}

bool IsDeviceAlertEnabled(const UiState &st, const char *device_id) {
    if (!device_id || !device_id[0]) return false;
    for (size_t i = 0; i < st.alert_config_count && i < MAX_DEVICES; ++i) {
        if (strcmp(st.alert_configs[i].id, device_id) == 0) {
            return st.alert_configs[i].enabled != 0;
        }
    }
    return false;
}

int GetDeviceAlertThreshold(const UiState &st, const char *device_id) {
    if (!device_id || !device_id[0]) return kDefaultLowBatteryAlertPct;
    for (size_t i = 0; i < st.alert_config_count && i < MAX_DEVICES; ++i) {
        if (strcmp(st.alert_configs[i].id, device_id) == 0) {
            int t = static_cast<int>(st.alert_configs[i].threshold);
            if (t < kMinAlertPct) t = kMinAlertPct;
            if (t > kMaxAlertPct) t = kMaxAlertPct;
            return t;
        }
    }
    return kDefaultLowBatteryAlertPct;
}

static UiState::DeviceAlertLatch *FindOrCreateAlertLatch(const char *device_id) {
    if (!device_id || !device_id[0]) return nullptr;
    for (size_t i = 0; i < g_state.alert_latch_count && i < MAX_DEVICES; ++i) {
        if (strcmp(g_state.alert_latches[i].id, device_id) == 0) {
            return &g_state.alert_latches[i];
        }
    }
    size_t slot = MAX_DEVICES;
    if (g_state.alert_latch_count < MAX_DEVICES) {
        slot = g_state.alert_latch_count++;
    } else {
        /* Replace only departed devices. A new device must not evict
         * another member of the batch being assembled. */
        for (size_t i = 0; i < MAX_DEVICES; ++i) {
            size_t d = 0;
            while (d < g_state.device_count &&
                   strcmp(g_state.alert_latches[i].id, g_state.devices[d].id)) ++d;
            if (d == g_state.device_count) { slot = i; break; }
        }
        if (slot == MAX_DEVICES) return nullptr;
    }
    strncpy(g_state.alert_latches[slot].id, device_id, 63);
    g_state.alert_latches[slot].id[63] = '\0';
    g_state.alert_latches[slot].delivery = {};
    return &g_state.alert_latches[slot];
}

static UINT alert_uid;
static uint64_t alert_expires;
static size_t alert_members;
static char alert_target[64];

static void EndAlert() {
    UINT uid = alert_uid;
    alert_uid = 0;
    alert_members = 0;
    alert_target[0] = 0;
    TrayRemoveWarningBalloon(uid);
}

static void SubmitAlert(const size_t *indices, size_t count, uint64_t now,
                        const wchar_t *title, const wchar_t *body) {
    static UINT next_uid = 0x4000u;
    if (!count || alert_uid) return;
    if (++next_uid > 0xFFFFu) next_uid = 0x4000u;
    const UINT uid = next_uid;
    alert_uid = uid;
    alert_members = count;
    memcpy(alert_target, g_state.devices[indices[0]].id, sizeof(alert_target));
    alert_expires = now + 45000u;
    /* Shell can call back during NIM_MODIFY. Publish the batch first. */
    for (size_t i = 0; i < count; ++i) {
        auto *latch = FindOrCreateAlertLatch(g_state.devices[indices[i]].id);
        if (latch) latch->delivery.Submit(uid, now);
    }
    if (!TrayShowWarningBalloon(uid, title, body) && uid == alert_uid) EndAlert();
}

static void EvaluateLowBatteryAlerts() {
    const uint64_t now = GetTickCount64();
    if (alert_uid && now >= alert_expires) EndAlert();
    size_t trig[MAX_DEVICES];
    size_t trig_n = 0, remaining = 0;

    for (size_t i = 0; i < g_state.device_count && i < MAX_DEVICES; ++i) {
        const octans_device_view_t &d = g_state.devices[i];
        if (!d.id[0]) continue;
        auto *latch = FindOrCreateAlertLatch(d.id);
        if (!latch) continue;

        bool en = IsDeviceAlertEnabled(g_state, d.id);
        int thr = GetDeviceAlertThreshold(g_state, d.id);
        auto &delivery = latch->delivery;
        if (!delivery.Active(en, d.power_state == OCTANS_PWR_CHARGING || d.power_state == OCTANS_PWR_FULL,
                             d.power_state == OCTANS_PWR_DISCHARGING, d.cached_reading != 0,
                             d.battery_percent, thr + kAlertHysteresisPct)) continue;
        if (alert_uid && delivery.request == alert_uid) ++remaining;
        if (d.battery_percent <= thr && delivery.Ready(now)) trig[trig_n++] = i;
    }

    /* Never show a stale member of an aggregated notification. The other
     * members retain their individual retry budgets and original deadlines. */
    if (alert_uid && remaining != alert_members) EndAlert();
    if (!trig_n || alert_uid) return;

    wchar_t body[256] = {};
    if (trig_n == 1) {
        const octans_device_view_t &d = g_state.devices[trig[0]];
        const wchar_t *nm = d.name[0] ? d.name : Tr(STR_GENERIC_PERIPH);
        _snwprintf(body, 255, Tr(STR_LOW_BAT_BODY_ONE_FMT),
                   nm, static_cast<int>(d.battery_percent));
        body[255] = L'\0';
        SubmitAlert(trig, 1, now, Tr(STR_LOW_BAT_TITLE), body);
        return;
    }

    size_t pos = 0;
    size_t shown = 0;
    for (size_t k = 0; k < trig_n; ++k) {
        const octans_device_view_t &d = g_state.devices[trig[k]];
        const wchar_t *nm = d.name[0] ? d.name : Tr(STR_GENERIC_DEV_SHORT);
        wchar_t item[96] = {};
        _snwprintf(item, 95, L"%ls%ls (%d%%)", (shown > 0 ? L"\u3001" : L""), nm, static_cast<int>(d.battery_percent));
        item[95] = L'\0';
        size_t ilen = wcslen(item);
        if (pos + ilen + 48 >= 255) break;
        wmemcpy(body + pos, item, ilen);
        pos += ilen;
        body[pos] = L'\0';
        shown++;
    }
    if (shown < trig_n) {
        _snwprintf(body + pos, 255 - pos, Tr(STR_LOW_BAT_DEVS_AND_MORE_FMT),
                   static_cast<unsigned>(trig_n));
    } else {
        _snwprintf(body + pos, 255 - pos, Tr(STR_LOW_BAT_DEVS_LOW_END));
    }
    body[255] = L'\0';
    SubmitAlert(trig, shown, now, Tr(STR_LOW_BAT_TITLE_MULTI), body);
}

size_t CountActivePinnedDevices(const UiState &st) {
    size_t n = 0;
    for (size_t i = 0; i < st.device_count && i < MAX_DEVICES; ++i) {
        if (IsDevicePinned(st, st.devices[i].id)) {
            ++n;
        }
    }
    return n;
}

int SelectFallbackTrayDeviceIndex(const octans_device_view_t *devices, size_t count) {
    if (!devices || count == 0) return -1;

    /* 1. Lowest-battery active low-battery device (attention priority) */
    int low_idx = -1;
    int low_pct = 101;
    for (size_t i = 0; i < count; ++i) {
        if (devices[i].power_state == OCTANS_PWR_OFFLINE) continue;
        bool is_low = devices[i].is_low_battery ||
                      (devices[i].battery_percent >= 0 && devices[i].battery_percent <= 10);
        if (is_low && devices[i].battery_percent >= 0 && devices[i].battery_percent < low_pct) {
            low_pct = devices[i].battery_percent;
            low_idx = static_cast<int>(i);
        }
    }
    if (low_idx >= 0) return low_idx;

    /* 2. First active non-offline device */
    for (size_t i = 0; i < count; ++i) {
        if (devices[i].power_state != OCTANS_PWR_OFFLINE) {
            return static_cast<int>(i);
        }
    }

    return 0;
}

static void FilterAndStoreDevices(const octans_device_view_t *devices, size_t count) {
    size_t out_n = 0;
    if (devices) {
        /* Filter the whole backend snapshot before applying the display cap.
         * Preserve ordinary panel ordering unless capacity is under pressure. */
        for (int tier = 0; tier < (count > MAX_DEVICES ? 4 : 1); ++tier)
        for (size_t i = 0; i < count && out_n < MAX_DEVICES; ++i) {
            if (IsDeviceHidden(g_state, devices[i].id)) continue;
            if (count > MAX_DEVICES) {
                bool live = devices[i].power_state != OCTANS_PWR_OFFLINE &&
                            devices[i].power_state != OCTANS_PWR_SLEEPING;
                int rank = (IsDevicePinned(g_state, devices[i].id) ? 0 : 2) + (live ? 0 : 1);
                if (rank != tier) continue;
            }
            g_state.raw_kinds[out_n] = devices[i].kind;
            g_state.devices[out_n] = devices[i];
            octans_device_kind_t ov = GetDeviceKindOverride(g_state, devices[i].id);
            if (ov != OCTANS_DEV_UNKNOWN) {
                g_state.devices[out_n].kind = ov;
            }
            out_n++;
        }
    }
    g_state.device_count = out_n;
}

void ScheduleDiagnosticCleanup() {
    ScheduleIdleCleanup(400u);
    // Reader teardown and deferred system work can fault pages back in after the first trim.
    if (g_state.initialized && g_state.host_hwnd)
        SetTimer(g_state.host_hwnd, TIMER_DIAG_SETTLE, 14000u, nullptr);
}

void ScheduleIdleCleanup(UINT delay_ms) {
    if (g_state.initialized && g_state.host_hwnd)
        SetTimer(g_state.host_hwnd, TIMER_IDLE_TRIM, delay_ms, nullptr);
}

// Keep inactive dialogs warm too. Persistent taskbar capsules and tooltips
// use WS_EX_NOACTIVATE and can remain visible while Octans is idle.
static BOOL CALLBACK IsHiddenOrNonActivating(HWND window, LPARAM) {
    return !IsWindowVisible(window) || (GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_NOACTIVATE);
}

static void ReleaseIdleResources(bool settled) {
    if (g_state.modal_open || g_state.active_settings_hwnd || PanelIsVisible() ||
        !EnumThreadWindows(g_state.ui_thread_id, IsHiddenOrNonActivating, 0) ||
        !TaskbarReleaseIdleResources(settled)) return;

    if (!settled) {
        PanelReleaseIdleResources();
        TrayReleaseRenderCache();
        HEAP_OPTIMIZE_RESOURCES_INFORMATION info = {HEAP_OPTIMIZE_RESOURCES_CURRENT_VERSION, 0};
        HeapSetInformation(nullptr, HeapOptimizeResources, &info, sizeof(info));
    }
    SetProcessWorkingSetSizeEx(GetCurrentProcess(), static_cast<SIZE_T>(-1), static_cast<SIZE_T>(-1), 0);
}

static void CompleteScanTransition() {
    if (g_state.host_hwnd) {
        KillTimer(g_state.host_hwnd, TIMER_SCAN_SETTLE);
        KillTimer(g_state.host_hwnd, TIMER_SCAN_WATCHDOG);
    }
    g_state.is_scanning = false;
    g_state.initial_scan_done = true;

    if (PanelIsVisible() && g_state.demo_hooks.on_action == nullptr && g_state.host_hwnd) {
        g_state.scan_phase = SCAN_COMPLETE;
        g_state.scan_completed_ms = GetTickCount64();
        PanelOnScanStateChanged();
        SetTimer(g_state.host_hwnd, TIMER_SCAN_DONE_FADE, 1150, nullptr);
    } else {
        g_state.scan_phase = SCAN_IDLE;
        PanelOnScanStateChanged();
        ScheduleIdleCleanup(1500u);
    }
}

static void CommitDeviceSnapshotNow(const octans_device_view_t *devices, size_t count) {
    bool was_scanning = (g_state.scan_phase == SCAN_ACTIVE || g_state.is_scanning);
    bool was_refreshing = g_state.refresh_pending;
    g_state.refresh_pending = false;

    FilterAndStoreDevices(devices, count);
    if (g_state.active_settings_hwnd) PostMessageW(g_state.active_settings_hwnd, WM_APP_SETTINGS_CONTENT, 0, 0);
    PanelOnDevicesChanged(g_state.devices, g_state.device_count);
    TraySyncAll(g_state.devices, g_state.device_count, g_state.pinned_ids, g_state.pinned_count, g_state.tray_style, g_state.tray_scale);
    if (g_state.active_menu_hwnd && IsWindow(g_state.active_menu_hwnd)) {
        InvalidateRect(g_state.active_menu_hwnd, nullptr, FALSE);
    }
    EvaluateLowBatteryAlerts();

    if (was_scanning) {
        CompleteScanTransition();
    } else if (was_refreshing) {
        PanelOnRefreshCompleted();
    }
}

static void ApplyDeviceSnapshotOnUiThread(const octans_device_view_t *devices, size_t count) {
    if (count > OCTANS_SNAPSHOT_CAP) count = OCTANS_SNAPSHOT_CAP;

    if (devices && count && devices[0].startup_preview) {
        const auto preview = devices[0].startup_preview;
        const bool startup = preview == OCTANS_PREVIEW_STARTUP || preview == OCTANS_PREVIEW_CLEAR_STARTUP;
        if ((startup && g_state.initial_scan_done) || g_has_deferred || g_state.refresh_pending) return;
        if (preview == OCTANS_PREVIEW_CLEAR_STARTUP || preview == OCTANS_PREVIEW_CLEAR_ARRIVAL) count = 0;
        FilterAndStoreDevices(devices, count);
        PanelOnDevicesChanged(g_state.devices, g_state.device_count);
        TraySyncAll(g_state.devices, g_state.device_count, g_state.pinned_ids, g_state.pinned_count, g_state.tray_style, g_state.tray_scale);
        return;
    }

    /* During active scan while panel is visible: immediately reflect discovered devices behind
     * the frosted scan veil so the user sees them appearing live, while keeping the scan overlay
     * active for at least 1150ms before smoothly playing the "扫描完成" confirmation bloom. */
    if (g_state.scan_phase == SCAN_ACTIVE && PanelIsVisible() && g_state.host_hwnd &&
        g_state.demo_hooks.on_action == nullptr) {
        FilterAndStoreDevices(devices, count);
        PanelOnDevicesChanged(g_state.devices, g_state.device_count);
        TraySyncAll(g_state.devices, g_state.device_count, g_state.pinned_ids, g_state.pinned_count, g_state.tray_style, g_state.tray_scale);

        uint64_t now = GetTickCount64();
        uint64_t elapsed = (now >= g_state.scan_started_ms) ? (now - g_state.scan_started_ms) : 1150ULL;
        if (elapsed < 1150ULL) {
            if (devices && count > 0) {
                memcpy(g_deferred_devices, devices, count * sizeof(octans_device_view_t));
            }
            g_deferred_count = count;
            g_has_deferred = true;
            SetTimer(g_state.host_hwnd, TIMER_SCAN_SETTLE, static_cast<UINT>(1150ULL - elapsed), nullptr);
            return;
        }
        g_has_deferred = false;
        EvaluateLowBatteryAlerts();
        CompleteScanTransition();
        return;
    }

    if (g_state.host_hwnd) {
        KillTimer(g_state.host_hwnd, TIMER_SCAN_SETTLE);
    }
    g_has_deferred = false;
    CommitDeviceSnapshotNow(devices, count);
}

static void TriggerRefresh(void (*request)(void *ctx), bool manual = false) {
    g_state.refresh_pending = true;
    PanelTriggerRefreshSpin(manual);
    if (request) request(g_state.backend_ctx);
}

static void DiscardSupersededScan() {
    AcquireSRWLockExclusive(&g_state.pending_lock);
    g_state.has_pending_devices = false;
    ReleaseSRWLockExclusive(&g_state.pending_lock);
    g_has_deferred = false;
    if (g_state.host_hwnd) KillTimer(g_state.host_hwnd, TIMER_SCAN_SETTLE);
}

void ActionTriggerRefresh() {
    DiscardSupersededScan();
    TriggerRefresh(g_state.ops.request_refresh, true);
}

// Open only after both nested popup loops return, including a scan from a capsule.
static struct {
    int x, y;
    UINT uid;
    char device_id[64];
    bool valid;
} pending_open;

void ActionTriggerFullScan(const char *taskbar_device) {
    DiscardSupersededScan();
    /* Full scan clears hidden device exclusions so previously deleted devices can be rediscovered. */
    if (g_state.hidden_count > 0) {
        g_state.hidden_count = 0;
        for (size_t i = 0; i < MAX_DEVICES; ++i) g_state.hidden_ids[i][0] = '\0';
        SaveUiConfig();
    }
    if (g_state.host_hwnd) {
        KillTimer(g_state.host_hwnd, TIMER_SCAN_SETTLE);
        KillTimer(g_state.host_hwnd, TIMER_SCAN_DONE_FADE);
        SetTimer(g_state.host_hwnd, TIMER_SCAN_WATCHDOG, 20000u, nullptr);
    }
    g_has_deferred = false;
    g_state.is_scanning = true;
    g_state.scan_phase = SCAN_ACTIVE;
    g_state.scan_started_ms = GetTickCount64();
    g_state.refresh_pending = false;

    if (taskbar_device && g_state.modal_open) {
        POINT anchor = {};
        if (!TaskbarGetAnchorPoint(&anchor, taskbar_device)) TrayGetTaskbarAnchorPoint(&anchor);
        pending_open = {anchor.x, anchor.y, 0, {}, true};
        snprintf(pending_open.device_id, sizeof(pending_open.device_id), "%s", taskbar_device);
    } else if (!PanelIsVisible() && g_state.host_hwnd) {
        PostMessageW(g_state.host_hwnd, WM_APP_SHOW_PANEL, static_cast<WPARAM>(-1), static_cast<LPARAM>(-1));
    }
    PanelTriggerRefreshSpin();
    PanelOnScanStateChanged();
    if (g_state.ops.request_refresh) {
        g_state.ops.request_refresh(g_state.backend_ctx);
    }
}

void ActionRemoveDevice(const char *device_id) {
    if (!device_id || !device_id[0]) return;

    if (DeviceQueryMode(device_id)) SetDeviceQueryMode(device_id, 0);
    if (auto *entry = FindDisplay(device_id)) {
        if ((entry->mask & DISP_POLL) && !g_state.demo_hooks.on_action) {
            wchar_t dir[MAX_PATH] = {}, ini[MAX_PATH] = {}, key[64] = {};
            GetUiIniPath(dir, ini);
            if (MultiByteToWideChar(CP_UTF8, 0, device_id, -1, key, 64))
                WritePrivateProfileStringW(L"DevicePoll", key, nullptr, ini);
            if (g_state.request_background_refresh) g_state.request_background_refresh(g_state.backend_ctx);
        }
        entry->mask = 0;
        StoreDisplay(*entry);
    }
    /* Record in hidden list so routine background polls do not resurrect it until full scan */
    if (!IsDeviceHidden(g_state, device_id) && g_state.hidden_count < MAX_DEVICES) {
        strncpy(g_state.hidden_ids[g_state.hidden_count], device_id, 63);
        g_state.hidden_ids[g_state.hidden_count][63] = '\0';
        g_state.hidden_count++;
    }

    /* Unpin if currently pinned */
    for (size_t i = 0; i < g_state.pinned_count && i < MAX_DEVICES; ++i) {
        if (strcmp(g_state.pinned_ids[i], device_id) == 0) {
            for (size_t j = i; j + 1 < g_state.pinned_count; ++j) {
                memcpy(g_state.pinned_ids[j], g_state.pinned_ids[j + 1], sizeof(g_state.pinned_ids[j]));
            }
            g_state.pinned_count--;
            g_state.pinned_ids[g_state.pinned_count][0] = '\0';
            if (g_state.ops.set_pinned_device) {
                g_state.ops.set_pinned_device(
                    g_state.backend_ctx,
                    (g_state.pinned_count > 0) ? g_state.pinned_ids[0] : ""
                );
            }
            break;
        }
    }

    /* Remove immediately from live devices list */
    for (size_t i = 0; i < g_state.device_count; ++i) {
        if (strcmp(g_state.devices[i].id, device_id) == 0) {
            for (size_t j = i; j + 1 < g_state.device_count; ++j) {
                g_state.devices[j] = g_state.devices[j + 1];
                g_state.raw_kinds[j] = g_state.raw_kinds[j + 1];
            }
            g_state.device_count--;
            break;
        }
    }

    SaveUiConfig();
    PanelOnDevicesChanged(g_state.devices, g_state.device_count);
    PanelOnPinnedChanged();
    TraySyncAll(g_state.devices, g_state.device_count, g_state.pinned_ids, g_state.pinned_count, g_state.tray_style, g_state.tray_scale);
}

void ActionSetDeviceKind(const char *device_id, octans_device_kind_t kind) {
    if (!device_id || !device_id[0]) return;

    int found = -1;
    for (size_t i = 0; i < g_state.kind_override_count && i < MAX_DEVICES; ++i) {
        if (strcmp(g_state.kind_overrides[i].id, device_id) == 0) {
            found = static_cast<int>(i);
            break;
        }
    }

    if (kind == OCTANS_DEV_UNKNOWN) {
        if (found >= 0) {
            for (size_t j = static_cast<size_t>(found); j + 1 < g_state.kind_override_count; ++j) {
                g_state.kind_overrides[j] = g_state.kind_overrides[j + 1];
            }
            g_state.kind_override_count--;
            g_state.kind_overrides[g_state.kind_override_count].id[0] = '\0';
            g_state.kind_overrides[g_state.kind_override_count].kind = OCTANS_DEV_UNKNOWN;
        }
    } else {
        if (found >= 0) {
            g_state.kind_overrides[found].kind = kind;
        } else {
            size_t slot = (g_state.kind_override_count < MAX_DEVICES) ? g_state.kind_override_count++ : 0;
            strncpy(g_state.kind_overrides[slot].id, device_id, 63);
            g_state.kind_overrides[slot].id[63] = '\0';
            g_state.kind_overrides[slot].kind = kind;
        }
    }

    if (g_state.demo_hooks.on_action == nullptr) {
        wchar_t dir[MAX_PATH] = {};
        wchar_t ini[MAX_PATH] = {};
        GetUiIniPath(dir, ini);
        if (dir[0]) CreateDirectoryW(dir, nullptr);
        wchar_t wid[64] = {};
        MultiByteToWideChar(CP_UTF8, 0, device_id, -1, wid, 64);
        if (wid[0]) {
            if (kind == OCTANS_DEV_UNKNOWN) {
                WritePrivateProfileStringW(L"DeviceIcons", wid, nullptr, ini);
            } else {
                wchar_t vbuf[16] = {};
                _snwprintf(vbuf, 15, L"%d", static_cast<int>(kind));
                WritePrivateProfileStringW(L"DeviceIcons", wid, vbuf, ini);
            }
        }
    }

    for (size_t i = 0; i < g_state.device_count && i < MAX_DEVICES; ++i) {
        if (strcmp(g_state.devices[i].id, device_id) == 0) {
            g_state.devices[i].kind = (kind == OCTANS_DEV_UNKNOWN) ? g_state.raw_kinds[i] : kind;
            break;
        }
    }

    PanelOnDevicesChanged(g_state.devices, g_state.device_count);
    PanelOnPinnedChanged();
    TraySyncAll(g_state.devices, g_state.device_count, g_state.pinned_ids, g_state.pinned_count, g_state.tray_style, g_state.tray_scale);
}

void ActionSetDeviceStyle(const char *device_id, int style_or_reset) {
    if (!device_id || !device_id[0]) return;

    int found = -1;
    for (size_t i = 0; i < g_state.style_override_count && i < MAX_DEVICES; ++i) {
        if (strcmp(g_state.style_overrides[i].id, device_id) == 0) {
            found = static_cast<int>(i);
            break;
        }
    }

    if (style_or_reset < 0 || style_or_reset > 3) {
        if (found >= 0) {
            for (size_t j = static_cast<size_t>(found); j + 1 < g_state.style_override_count; ++j) {
                g_state.style_overrides[j] = g_state.style_overrides[j + 1];
            }
            g_state.style_override_count--;
            g_state.style_overrides[g_state.style_override_count].id[0] = '\0';
            g_state.style_overrides[g_state.style_override_count].style = 0;
        }
    } else {
        if (found < 0 && g_state.style_override_count >= MAX_DEVICES) return;
        size_t slot = found >= 0 ? static_cast<size_t>(found) : g_state.style_override_count++;
        strncpy(g_state.style_overrides[slot].id, device_id, 63);
        g_state.style_overrides[slot].id[63] = '\0';
        g_state.style_overrides[slot].style = static_cast<uint8_t>(style_or_reset);
    }

    if (g_state.demo_hooks.on_action == nullptr) {
        wchar_t dir[MAX_PATH] = {};
        wchar_t ini[MAX_PATH] = {};
        GetUiIniPath(dir, ini);
        if (dir[0]) CreateDirectoryW(dir, nullptr);
        wchar_t wid[64] = {};
        MultiByteToWideChar(CP_UTF8, 0, device_id, -1, wid, 64);
        if (wid[0]) {
            if (style_or_reset < 0 || style_or_reset > 3) {
                WritePrivateProfileStringW(L"DeviceStyles", wid, nullptr, ini);
            } else {
                wchar_t vbuf[16] = {};
                _snwprintf(vbuf, 15, L"%d", style_or_reset);
                WritePrivateProfileStringW(L"DeviceStyles", wid, vbuf, ini);
            }
        }
    }

    if (g_state.active_settings_hwnd) PostMessageW(g_state.active_settings_hwnd, WM_APP_SETTINGS_CONTENT, 0, 0);
    PanelOnStyleChanged();
    TraySyncAll(g_state.devices, g_state.device_count, g_state.pinned_ids, g_state.pinned_count, g_state.tray_style, g_state.tray_scale);
}

void ActionSetDeviceScale(const char *device_id, float scale_or_reset) {
    if (!device_id || !device_id[0]) return;

    int found = -1;
    for (size_t i = 0; i < g_state.scale_override_count && i < MAX_DEVICES; ++i) {
        if (strcmp(g_state.scale_overrides[i].id, device_id) == 0) {
            found = static_cast<int>(i);
            break;
        }
    }

    if (scale_or_reset < 0.0f) {
        if (found >= 0) {
            for (size_t j = static_cast<size_t>(found); j + 1 < g_state.scale_override_count; ++j) {
                g_state.scale_overrides[j] = g_state.scale_overrides[j + 1];
            }
            g_state.scale_override_count--;
            g_state.scale_overrides[g_state.scale_override_count].id[0] = '\0';
            g_state.scale_overrides[g_state.scale_override_count].scale = kDefaultTrayScale;
        }
    } else {
        float clamped = ClampF(scale_or_reset, 0.0f, kMaxTrayScale);
        if (found < 0 && g_state.scale_override_count >= MAX_DEVICES) return;
        size_t slot = found >= 0 ? static_cast<size_t>(found) : g_state.scale_override_count++;
        strncpy(g_state.scale_overrides[slot].id, device_id, 63);
        g_state.scale_overrides[slot].id[63] = '\0';
        g_state.scale_overrides[slot].scale = clamped;
    }

    if (g_state.demo_hooks.on_action == nullptr) {
        wchar_t dir[MAX_PATH] = {};
        wchar_t ini[MAX_PATH] = {};
        GetUiIniPath(dir, ini);
        if (dir[0]) CreateDirectoryW(dir, nullptr);
        wchar_t wid[64] = {};
        MultiByteToWideChar(CP_UTF8, 0, device_id, -1, wid, 64);
        if (wid[0]) {
            if (scale_or_reset < 0.0f) {
                WritePrivateProfileStringW(L"DeviceScales", wid, nullptr, ini);
            } else {
                int pct = static_cast<int>(roundf(ClampF(scale_or_reset, 0.0f, kMaxTrayScale) * 100.0f));
                wchar_t vbuf[16] = {};
                _snwprintf(vbuf, 15, L"%d", pct);
                WritePrivateProfileStringW(L"DeviceScales", wid, vbuf, ini);
            }
        }
    }

    TraySyncAll(g_state.devices, g_state.device_count, g_state.pinned_ids, g_state.pinned_count, g_state.tray_style, g_state.tray_scale);
}

void ActionSetDeviceAlert(const char *device_id, bool enabled, int threshold) {
    if (!device_id || !device_id[0]) return;
    if (threshold < kMinAlertPct) threshold = kMinAlertPct;
    if (threshold > kMaxAlertPct) threshold = kMaxAlertPct;
    const bool changed = enabled != IsDeviceAlertEnabled(g_state, device_id) ||
                         threshold != GetDeviceAlertThreshold(g_state, device_id);

    int found = -1;
    for (size_t i = 0; i < g_state.alert_config_count && i < MAX_DEVICES; ++i) {
        if (strcmp(g_state.alert_configs[i].id, device_id) == 0) {
            found = static_cast<int>(i);
            break;
        }
    }

    if (!enabled && threshold == kDefaultLowBatteryAlertPct) {
        if (found >= 0) {
            for (size_t j = static_cast<size_t>(found); j + 1 < g_state.alert_config_count; ++j) {
                g_state.alert_configs[j] = g_state.alert_configs[j + 1];
            }
            g_state.alert_config_count--;
            g_state.alert_configs[g_state.alert_config_count].id[0] = '\0';
        }
    } else {
        size_t slot = (found >= 0)
            ? static_cast<size_t>(found)
            : ((g_state.alert_config_count < MAX_DEVICES) ? g_state.alert_config_count++ : 0);
        strncpy(g_state.alert_configs[slot].id, device_id, 63);
        g_state.alert_configs[slot].id[63] = '\0';
        g_state.alert_configs[slot].enabled = enabled ? 1u : 0u;
        g_state.alert_configs[slot].threshold = static_cast<uint8_t>(threshold);
    }

    if (changed) {
        auto *latch = FindOrCreateAlertLatch(device_id);
        if (latch) {
            const bool cancel = alert_uid && latch->delivery.request == alert_uid;
            latch->delivery = {};
            if (cancel) EndAlert();
        }
    }

    if (g_state.demo_hooks.on_action == nullptr) {
        wchar_t dir[MAX_PATH] = {};
        wchar_t ini[MAX_PATH] = {};
        GetUiIniPath(dir, ini);
        if (dir[0]) CreateDirectoryW(dir, nullptr);
        wchar_t wid[64] = {};
        MultiByteToWideChar(CP_UTF8, 0, device_id, -1, wid, 64);
        if (wid[0]) {
            if (!enabled && threshold == kDefaultLowBatteryAlertPct) {
                WritePrivateProfileStringW(L"DeviceAlerts", wid, nullptr, ini);
            } else {
                wchar_t vbuf[16] = {};
                _snwprintf(vbuf, 15, L"%d", enabled ? threshold : -threshold);
                WritePrivateProfileStringW(L"DeviceAlerts", wid, vbuf, ini);
            }
        }
    }
}

void ActionTogglePinDevice(const char *device_id) {
    if (!device_id || !device_id[0]) return;

    int found = -1;
    for (size_t i = 0; i < g_state.pinned_count && i < MAX_DEVICES; ++i) {
        if (strcmp(g_state.pinned_ids[i], device_id) == 0) {
            found = static_cast<int>(i);
            break;
        }
    }

    if (found >= 0) {
        /* Unpin: allow unpinning down to 0 so the last taskbar slot cleanly returns to Octans Logo! */
        for (size_t i = static_cast<size_t>(found); i + 1 < g_state.pinned_count; ++i) {
            memcpy(g_state.pinned_ids[i], g_state.pinned_ids[i + 1], sizeof(g_state.pinned_ids[i]));
        }
        g_state.pinned_count--;
        g_state.pinned_ids[g_state.pinned_count][0] = '\0';
    } else if (g_state.pinned_count < MAX_DEVICES) {
        /* Pin: add dedicated tray icon for this device */
        strncpy(g_state.pinned_ids[g_state.pinned_count], device_id, 63);
        g_state.pinned_ids[g_state.pinned_count][63] = '\0';
        g_state.pinned_count++;
    }

    /* Notify backend via stable C ABI (first pinned ID or empty string) */
    if (g_state.ops.set_pinned_device) {
        g_state.ops.set_pinned_device(
            g_state.backend_ctx,
            (g_state.pinned_count > 0) ? g_state.pinned_ids[0] : ""
        );
    }

    SaveUiConfig();
    PanelOnPinnedChanged();
    TraySyncAll(g_state.devices, g_state.device_count, g_state.pinned_ids, g_state.pinned_count, g_state.tray_style, g_state.tray_scale);
}

void ActionRenameDeviceInline(int device_index, const wchar_t *raw_name) {
    if (device_index < 0 || static_cast<size_t>(device_index) >= g_state.device_count) return;
    const octans_device_view_t &dev = g_state.devices[device_index];

    char id_copy[64] = {};
    strncpy(id_copy, dev.id, sizeof(id_copy) - 1);

    wchar_t trimmed[64] = {};
    if (raw_name) {
        size_t s = 0;
        while (raw_name[s] == L' ' || raw_name[s] == L'\t' || raw_name[s] == L'\r' || raw_name[s] == L'\n') ++s;
        size_t e = wcslen(raw_name);
        while (e > s && (raw_name[e - 1] == L' ' || raw_name[e - 1] == L'\t' || raw_name[e - 1] == L'\r' || raw_name[e - 1] == L'\n')) --e;
        if (e > s) {
            size_t n = e - s;
            if (n > 63) n = 63;
            wmemcpy(trimmed, raw_name + s, n);
            trimmed[n] = L'\0';
        }
    }

    if (g_state.ops.set_device_alias) {
        g_state.ops.set_device_alias(g_state.backend_ctx, id_copy, trimmed);
    }
    if (trimmed[0] != L'\0') {
        for (size_t i = 0; i < g_state.device_count; ++i) {
            if (strcmp(g_state.devices[i].id, id_copy) == 0) {
                wcsncpy(g_state.devices[i].name, trimmed, 63);
                g_state.devices[i].name[63] = L'\0';
                break;
            }
        }
        PanelOnDevicesChanged(g_state.devices, g_state.device_count);
        PanelOnPinnedChanged();
        TraySyncAll(g_state.devices, g_state.device_count, g_state.pinned_ids, g_state.pinned_count, g_state.tray_style, g_state.tray_scale);
    }
}

void ActionPromptRenameDevice(int device_index) {
    if (device_index < 0 || static_cast<size_t>(device_index) >= g_state.device_count) return;
    const octans_device_view_t &dev = g_state.devices[device_index];

    char id_copy[64] = {};
    strncpy(id_copy, dev.id, sizeof(id_copy) - 1);
    wchar_t cur_name[64] = {};
    wcsncpy(cur_name, dev.name, 63);

    wchar_t new_alias[64] = {};
    g_state.modal_open = true;
    bool ok = ShowRenameAliasDialog(PanelGetHwnd(), g_state.is_dark, cur_name, new_alias, 64);
    g_state.modal_open = false;

    if (ok) {
        /* Trim whitespace; empty input restores default device name (never blank). */
        size_t s = 0;
        while (new_alias[s] == L' ' || new_alias[s] == L'\t') ++s;
        size_t e = wcslen(new_alias);
        while (e > s && (new_alias[e - 1] == L' ' || new_alias[e - 1] == L'\t')) --e;
        wchar_t trimmed[64] = {};
        if (e > s) {
            size_t n = e - s;
            if (n > 63) n = 63;
            wmemcpy(trimmed, new_alias + s, n);
            trimmed[n] = L'\0';
        }
        if (g_state.ops.set_device_alias) {
            g_state.ops.set_device_alias(g_state.backend_ctx, id_copy, trimmed);
        }
        if (trimmed[0] != L'\0') {
            /* Reflect locally right away in case backend updates asynchronously */
            for (size_t i = 0; i < g_state.device_count; ++i) {
                if (strcmp(g_state.devices[i].id, id_copy) == 0) {
                    wcsncpy(g_state.devices[i].name, trimmed, 63);
                    g_state.devices[i].name[63] = L'\0';
                    break;
                }
            }
            PanelOnDevicesChanged(g_state.devices, g_state.device_count);
            PanelOnPinnedChanged(); /* Synchronous immediate repaint */
            TraySyncAll(g_state.devices, g_state.device_count, g_state.pinned_ids, g_state.pinned_count, g_state.tray_style, g_state.tray_scale);
        } else if (g_state.request_background_refresh) {
            g_state.request_background_refresh(g_state.backend_ctx);
        }
    }
    if (PanelIsVisible()) {
        SetForegroundWindow(PanelGetHwnd());
    }
}

void ActionToggleTrayStyle(TrayStyle style) {
    bool had_overrides = (g_state.style_override_count > 0);
    if (g_state.tray_style != style || had_overrides) {
        g_state.tray_style = style;
        if (had_overrides) {
            g_state.style_override_count = 0;
            for (size_t i = 0; i < MAX_DEVICES; ++i) {
                g_state.style_overrides[i].id[0] = '\0';
                g_state.style_overrides[i].style = 0;
            }
            if (g_state.demo_hooks.on_action == nullptr) {
                wchar_t dir[MAX_PATH] = {};
                wchar_t ini[MAX_PATH] = {};
                GetUiIniPath(dir, ini);
                WritePrivateProfileStringW(L"DeviceStyles", nullptr, nullptr, ini);
            }
        }
        SaveUiConfig();
        PanelOnStyleChanged();
        TraySyncAll(g_state.devices, g_state.device_count, g_state.pinned_ids, g_state.pinned_count, g_state.tray_style, g_state.tray_scale);
    }
}

void ActionSetTrayScale(float scale) {
    float clamped = ClampF(scale, 0.0f, kMaxTrayScale);
    bool had_overrides = (g_state.scale_override_count > 0);
    if (fabsf(g_state.tray_scale - clamped) >= 0.005f || had_overrides) {
        g_state.tray_scale = clamped;
        if (had_overrides) {
            g_state.scale_override_count = 0;
            for (size_t i = 0; i < MAX_DEVICES; ++i) {
                g_state.scale_overrides[i].id[0] = '\0';
                g_state.scale_overrides[i].scale = kDefaultTrayScale;
            }
            if (g_state.demo_hooks.on_action == nullptr) {
                wchar_t dir[MAX_PATH] = {};
                wchar_t ini[MAX_PATH] = {};
                GetUiIniPath(dir, ini);
                WritePrivateProfileStringW(L"DeviceScales", nullptr, nullptr, ini);
            }
        }
        SaveUiConfig();
        TraySyncAll(g_state.devices, g_state.device_count, g_state.pinned_ids, g_state.pinned_count, g_state.tray_style, g_state.tray_scale);
    }
}

void ActionResetPanelPosition() {
    if (!g_state.has_custom_panel_pos) return;
    g_state.has_custom_panel_pos = false;
    g_state.custom_panel_x = g_state.custom_panel_y = 0;
    SaveUiConfig();
}

void ActionSavePanelPosition(int x, int y) {
    g_state.has_custom_panel_pos = true;
    g_state.custom_panel_x = x;
    g_state.custom_panel_y = y;
    SaveUiConfig();
}

static DWORD WINAPI BgUpdateWorkerProc(LPVOID param) {
    (void)param;
    UpdateInfo info = {};
    bool ok = CheckForUpdatesSync(&info);
    if (InterlockedCompareExchange(&g_bg_cancel, 0, 0) == 0 && g_state.host_hwnd) {
        AcquireSRWLockExclusive(&g_bg_update_lock);
        g_bg_update_result = info;
        g_bg_update_ok = ok;
        ReleaseSRWLockExclusive(&g_bg_update_lock);
        PostMessageW(g_state.host_hwnd, WM_APP_BG_UPDATE_DONE, 0, 0);
    }
    return 0;
}

static void MaybeStartBackgroundUpdateCheck(bool force = false) {
    if (!g_state.auto_check_updates || g_state.demo_hooks.on_action != nullptr ||
        g_state.update_check_running || !g_state.host_hwnd) {
        return;
    }
    uint64_t now_sec = GetCurrentUnixTimeSec();
    if (!force && g_state.last_update_check_sec > 0 && now_sec >= g_state.last_update_check_sec &&
        (now_sec - g_state.last_update_check_sec) < kAutoUpdateIntervalSec) {
        return;
    }
    if (g_bg_update_thread) {
        CloseHandle(g_bg_update_thread);
        g_bg_update_thread = nullptr;
    }
    g_state.update_check_running = true;
    g_bg_update_thread = CreateThread(nullptr, 65536u, BgUpdateWorkerProc, nullptr, 0, nullptr);
    if (!g_bg_update_thread) {
        g_state.update_check_running = false;
    }
}

void ActionToggleAutostart() {
    if (!g_state.ops.set_autostart) return;
    int cur = g_state.ops.get_autostart ? g_state.ops.get_autostart(g_state.backend_ctx) : 0;
    g_state.ops.set_autostart(g_state.backend_ctx, cur ? 0 : 1);
}

void ActionToggleSleepingCapsules() {
    g_state.hide_sleeping_capsules = !g_state.hide_sleeping_capsules;
    SaveUiConfig();
    TraySyncAll(g_state.devices, g_state.device_count, g_state.pinned_ids, g_state.pinned_count,
                g_state.tray_style, g_state.tray_scale);
}

void ActionToggleAutoCheckUpdates() {
    g_state.auto_check_updates = !g_state.auto_check_updates;
    SaveUiConfig();
    PanelOnUpdateStateChanged();
    if (g_state.auto_check_updates && !g_state.update_available) {
        MaybeStartBackgroundUpdateCheck(true);
    }
}

int DeviceQueryMode(const char *id) {
    wchar_t dir[MAX_PATH] = {}, ini[MAX_PATH] = {}, key[64] = {}, value[4] = {};
    if (!id || !*id || g_state.demo_hooks.on_action ||
        !MultiByteToWideChar(CP_UTF8, 0, id, -1, key, 64)) return 0;
    GetUiIniPath(dir, ini);
    if (GetPrivateProfileStringW(L"DeviceQuery", key, L"", value, ARRAYSIZE(value), ini) != 1) return 0;
    return value[0] == L'1' ? 1 : value[0] == L'2' ? 2 : 0;
}

bool SetDeviceQueryMode(const char *id, int mode) {
    if (!id || !*id || mode < 0 || mode > 2) return false;
    if (g_state.demo_hooks.on_action) return true;
    wchar_t dir[MAX_PATH] = {}, ini[MAX_PATH] = {}, key[64] = {};
    if (!MultiByteToWideChar(CP_UTF8, 0, id, -1, key, 64)) return false;
    GetUiIniPath(dir, ini);
    if (dir[0]) CreateDirectoryW(dir, nullptr);
    if (!WritePrivateProfileStringW(L"DeviceQuery", key, mode == 1 ? L"1" : mode == 2 ? L"2" : nullptr, ini))
        return false;
    if (g_state.request_background_refresh) g_state.request_background_refresh(g_state.backend_ctx);
    return true;
}

void ActionSetPollIntervalSeconds(int seconds, const char *id) {
    if (seconds < 15 || seconds > 300) return;
    wchar_t dir[MAX_PATH] = {}, ini[MAX_PATH] = {}, key[64] = {}, value[16] = {};
    GetUiIniPath(dir, ini);
    if (dir[0]) CreateDirectoryW(dir, nullptr);
    _snwprintf(value, ARRAYSIZE(value) - 1, L"%d", seconds);
    const bool demo = g_state.demo_hooks.on_action != nullptr;
    if (id && *id) {
        auto *entry = FindDisplay(id, true);
        if (!entry || ((entry->mask & DISP_POLL) && entry->prefs.poll_interval_seconds == seconds)) return;
        if (!MultiByteToWideChar(CP_UTF8, 0, id, -1, key, 64)) return;
        if (!demo && !WritePrivateProfileStringW(L"DevicePoll", key, value, ini)) return;
        entry->mask |= DISP_POLL;
        entry->prefs.poll_interval_seconds = seconds;
    } else {
        const bool custom = HasCustomField(DISP_POLL);
        if (!custom && g_state.poll_interval_seconds == seconds) return;
        if (!demo && !WritePrivateProfileStringW(L"General", L"PollIntervalSeconds", value, ini)) return;
        g_state.poll_interval_seconds = seconds;
        if (custom && (demo || WritePrivateProfileStringW(L"DevicePoll", nullptr, nullptr, ini)))
            for (auto &entry : g_state.displays) entry.mask &= ~DISP_POLL;
    }
    if (g_state.request_background_refresh) g_state.request_background_refresh(g_state.backend_ctx);
}

void ActionSetThemeMode(ThemeMode mode) {
    mode = ResolveThemeModeConfig(static_cast<int>(mode));
    bool mode_changed = (g_state.theme_mode != mode);
    g_state.theme_mode = mode;
    if (mode_changed) {
        SaveUiConfig();
    }
    bool dark = ResolveEffectiveDarkMode(mode);
    if (dark != g_state.is_dark) {
        g_state.is_dark = dark;
        PanelOnThemeChanged(dark);
        AgentOnThemeChanged();
        if (g_state.active_menu_hwnd && IsWindow(g_state.active_menu_hwnd)) {
            BOOL dark_val = dark ? TRUE : FALSE;
            DwmSetWindowAttribute(g_state.active_menu_hwnd, 20, &dark_val, sizeof(dark_val));
            InvalidateRect(g_state.active_menu_hwnd, nullptr, FALSE);
        }
        TraySyncAll(g_state.devices, g_state.device_count, g_state.pinned_ids, g_state.pinned_count, g_state.tray_style, g_state.tray_scale);
    } else if (mode_changed) {
        /* Same effective brightness (e.g. System -> Dark on a dark taskbar):
         * tray icons/capsule must still pick up the manual override now. */
        TraySyncAll(g_state.devices, g_state.device_count, g_state.pinned_ids, g_state.pinned_count, g_state.tray_style, g_state.tray_scale);
    }
}

static void SyncDisplay() {
    TraySyncAll(g_state.devices, g_state.device_count, g_state.pinned_ids, g_state.pinned_count,
                g_state.tray_style, g_state.tray_scale);
}

// Quantize the animated icon to five levels and stop previewing at rest.
void PreviewNebulaInk(const char *id, float amount) {
    const int step = amount < 0 ? -1 : static_cast<int>(roundf(ClampF(amount, 0.f, 1.f) * 4));
    if (g_state.nebula_ink_step == step) return;
    g_state.nebula_ink_step = step;
    strcpy(g_state.ink_preview_id, id);
    SyncDisplay();
}

void ApplyDisplay(const char *id, const DisplayPrefs &prefs, unsigned fields) {
    if (id && *id) {
        auto *entry = FindDisplay(id, true);
        if (!entry) return;
        if (fields & DISP_POSITION) SetTaskbarPositionTarget(id);
        entry->mask |= fields;
        CopyDisplayFields(entry->prefs, prefs, fields);
        StoreDisplay(*entry);
        if ((fields & DISP_MODE) && !IsDevicePinned(g_state, id)) {
            ActionTogglePinDevice(id);
            return;
        }
    } else {
        if (fields & DISP_POSITION) SetTaskbarPositionTarget(nullptr);
        CopyDisplayFields(g_state, prefs, fields);
        if (g_state.display_mode != DISPLAY_MODE_TRAY_ONLY) EnsureDefaultTaskbarDisplay(g_state.taskbar_display);
        for (auto &entry : g_state.displays) {
            if (!(entry.mask & fields)) continue;
            entry.mask &= ~fields;
            StoreDisplay(entry);
        }
        SaveUiConfig();
    }
    if (fields & DISP_THEME) {
        g_state.system_dark = DetectSystemDarkMode();
        g_state.is_dark = ResolveEffectiveDarkMode(g_state.theme_mode);
        PanelOnThemeChanged(g_state.is_dark);
        AgentOnThemeChanged();
        if (g_state.active_menu_hwnd) {
            BOOL dark = DeviceDark(id);
            DwmSetWindowAttribute(g_state.active_menu_hwnd, 20, &dark, sizeof(dark));
            InvalidateRect(g_state.active_menu_hwnd, nullptr, FALSE);
        }
    }
    SyncDisplay();
}

void ActionSetLanguage(UiLanguage lang) {
    if (static_cast<uint8_t>(lang) >= UI_LANG_COUNT) lang = UI_LANG_ZH_CN;
    if (g_state.language == lang) return;
    g_state.language = lang;
    AgentOnThemeChanged();
    SaveUiConfig();
    PanelOnPinnedChanged();
    TraySyncAll(g_state.devices, g_state.device_count, g_state.pinned_ids, g_state.pinned_count, g_state.tray_style, g_state.tray_scale);
    if (g_state.active_menu_hwnd && IsWindow(g_state.active_menu_hwnd)) {
        InvalidateRect(g_state.active_menu_hwnd, nullptr, FALSE);
    }
}

// The backend returns one untagged result at a time. After cancellation
// discard that result before starting a fresh scan for the new window.
static DiagnosticHandler pending_handler;
static bool draining_diagnostic;
static octans_diag_request_t next_diagnostic;

bool RequestDiagnostic(const octans_diag_request_t &req, DiagnosticHandler handler) {
    auto &st = GetState();
    if (pending_handler || !handler || !st.ops.request_diagnostics) return false;
    pending_handler = handler;
    if (draining_diagnostic) {
        next_diagnostic = req;
        return true;
    }
    if (st.ops.request_diagnostics(st.backend_ctx, &req) == 0) return true;
    pending_handler = nullptr;
    return false;
}

void DiscardDiagnostic(DiagnosticHandler handler) {
    if (pending_handler != handler) return;
    pending_handler = nullptr;
    draining_diagnostic = true;
    next_diagnostic = {};
}

static void DeliverDiagnostic(int status, const char *report, size_t len) {
    if (status == OCTANS_DIAG_SHOW) {
        OpenDiagnostics(nullptr, {}, nullptr);
        return;
    }
    auto handler = pending_handler;
    pending_handler = nullptr;
    if (draining_diagnostic) {
        draining_diagnostic = false;
        auto req = next_diagnostic;
        next_diagnostic = {};
        if (handler && !RequestDiagnostic(req, handler)) handler(-1, nullptr, 0);
    } else if (handler) handler(status, report, len);
}

void ActionShowFeedbackWindow(HMONITOR monitor) {
    ShowFeedbackWindow(monitor);
}

void ActionShowAboutDialog() {
    HWND owner = PanelIsVisible() ? PanelGetHwnd() : g_state.host_hwnd;
    g_state.modal_open = true;
    const UpdateInfo *prefetched = (g_state.update_available && g_cached_update.has_update) ? &g_cached_update : nullptr;
    bool should_quit = ShowAboutDialog(owner, g_state.is_dark, prefetched);
    g_state.modal_open = false;

    if (should_quit) {
        ActionRequestQuit();
        return;
    }
    if (PanelIsVisible()) {
        SetForegroundWindow(PanelGetHwnd());
    }
}

void ActionRunDemoAction(int action_id) {
    if (g_state.demo_hooks.on_action) {
        g_state.demo_hooks.on_action(action_id, g_state.demo_hooks.user_ctx);
    }
}

void ActionRequestQuit() {
    PanelHide();
    if (g_state.ops.request_quit) {
        g_state.ops.request_quit(g_state.backend_ctx);
    } else {
        PostQuitMessage(0);
    }
}

void ActionSetDemoHooks(const DemoMenuHooks *hooks) {
    if (hooks) {
        g_state.demo_hooks = *hooks;
        for (auto &entry : g_state.displays) entry = {};
        g_state.is_scanning = false;
        g_state.scan_phase = SCAN_IDLE;
        g_state.initial_scan_done = true;
        g_state.tray_style = TRAY_STYLE_OCTANS;
        g_state.tray_scale = kDefaultTrayScale;
        g_state.display_mode = DISPLAY_MODE_TRAY_ONLY;
        g_state.taskbar_display[0] = L'\0';
        g_state.has_custom_panel_pos = false;
        g_state.pinned_count = 0;
        g_state.hidden_count = 0;
        g_state.kind_override_count = 0;
        g_state.style_override_count = 0;
        g_state.scale_override_count = 0;
        for (size_t i = 0; i < MAX_DEVICES; ++i) {
            g_state.pinned_ids[i][0] = '\0';
            g_state.hidden_ids[i][0] = '\0';
            g_state.kind_overrides[i].id[0] = '\0';
            g_state.kind_overrides[i].kind = OCTANS_DEV_UNKNOWN;
            g_state.style_overrides[i].id[0] = '\0';
            g_state.style_overrides[i].style = 0;
            g_state.scale_overrides[i].id[0] = '\0';
            g_state.scale_overrides[i].scale = kDefaultTrayScale;
        }
        TraySyncAll(g_state.devices, g_state.device_count, g_state.pinned_ids, g_state.pinned_count, g_state.tray_style, g_state.tray_scale);
    } else {
        g_state.demo_hooks = {};
    }
}

static void MaybeAutoRefreshEmptyPanelOnShow(bool was_visible) {
    if (!was_visible && PanelIsVisible() &&
        g_state.device_count == 0 &&
        g_state.scan_phase == SCAN_IDLE &&
        !g_state.refresh_pending &&
        g_state.demo_hooks.on_action == nullptr) {
        TriggerRefresh(g_state.request_background_refresh);
    }
}

void ActionShowContextMenu(int screen_x, int screen_y, int clicked_device_index, MenuMode mode) {
    // Tray callbacks are dispatched even inside the settings message loop.
    if (g_state.modal_open) return;
    g_state.modal_open = true;
    HWND owner = PanelIsVisible() ? PanelGetHwnd() : g_state.host_hwnd;
    ShowApplePopoverMenu(owner, screen_x, screen_y, clicked_device_index, mode);
    g_state.modal_open = false;
    if (pending_open.valid) {
        auto target = pending_open;
        pending_open = {};
        PanelShow(target.x, target.y, false, target.uid, target.uid ? nullptr : target.device_id);
        MaybeAutoRefreshEmptyPanelOnShow(false);
    }
    if (!PanelIsVisible()) ScheduleIdleCleanup();
}

static void SelectBatteryIcon(int x, int y, UINT uid, const char *device_id) {
    HWND popup = g_state.active_settings_hwnd ? g_state.active_settings_hwnd : g_state.active_menu_hwnd;
    if (popup && IsWindow(popup)) {
        pending_open.x = x;
        pending_open.y = y;
        pending_open.uid = uid;
        snprintf(pending_open.device_id, sizeof(pending_open.device_id), "%s", device_id ? device_id : "");
        pending_open.valid = true;
        SendMessageW(popup, WM_APP_DISMISS_FOR_PANEL, 0, 0);
        return;
    }
    if (g_state.modal_open) return;
    const bool visible = PanelIsVisible();
    if (!visible && GetTickCount64() - g_state.last_inactive_hide_ms < 260ULL) return;
    PanelShow(x, y, true, uid, device_id);
    MaybeAutoRefreshEmptyPanelOnShow(visible);
}

void ActionTaskbarLeftClick(int anchor_x, int anchor_y, const char *device_id) {
    SelectBatteryIcon(anchor_x, anchor_y, 0, device_id);
}

void ActionTaskbarRightClick(int screen_x, int screen_y, const char *device_id) {
    if (g_state.active_menu_hwnd && IsWindow(g_state.active_menu_hwnd)) {
        SendMessageW(g_state.active_menu_hwnd, WM_CANCELMODE, 0, 0);
    }
    if (g_state.modal_open || !g_state.host_hwnd) return;
    g_pending_tb_menu.x = screen_x;
    g_pending_tb_menu.y = screen_y;
    if (device_id && device_id[0]) {
        strncpy(g_pending_tb_menu.device_id, device_id, sizeof(g_pending_tb_menu.device_id) - 1);
        g_pending_tb_menu.device_id[sizeof(g_pending_tb_menu.device_id) - 1] = '\0';
    } else {
        g_pending_tb_menu.device_id[0] = '\0';
    }
    g_pending_tb_menu.valid = true;
    PostMessageW(g_state.host_hwnd, WM_APP_TASKBAR_RIGHT_CLICK, 0, 0);
}

void ActionTaskbarAvailabilityChanged() {
    if (g_state.host_hwnd) {
        PostMessageW(g_state.host_hwnd, WM_APP_TASKBAR_STATE_CHANGED, 0, 0);
    }
}

static LRESULT CALLBACK HostWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (g_msg_taskbar_created != 0 && msg == g_msg_taskbar_created) {
        EndAlert();
        TrayHandleTaskbarCreated();
        return 0;
    }

    switch (msg) {
        case WM_TIMER:
            if (wp == TIMER_SCAN_SETTLE) {
                KillTimer(hwnd, TIMER_SCAN_SETTLE);
                if (g_has_deferred) {
                    g_has_deferred = false;
                    FilterAndStoreDevices(g_deferred_devices, g_deferred_count);
                    PanelOnDevicesChanged(g_state.devices, g_state.device_count);
                    TraySyncAll(g_state.devices, g_state.device_count, g_state.pinned_ids, g_state.pinned_count, g_state.tray_style, g_state.tray_scale);
                }
                CompleteScanTransition();
                return 0;
            }
            if (wp == TIMER_SCAN_DONE_FADE) {
                KillTimer(hwnd, TIMER_SCAN_DONE_FADE);
                if (g_state.scan_phase == SCAN_COMPLETE) {
                    g_state.scan_phase = SCAN_IDLE;
                    PanelOnScanStateChanged();
                }
                return 0;
            }
            if (wp == TIMER_SCAN_WATCHDOG) {
                KillTimer(hwnd, TIMER_SCAN_WATCHDOG);
                if (g_state.scan_phase == SCAN_ACTIVE || g_state.is_scanning) {
                    CompleteScanTransition();
                }
                return 0;
            }
            if (wp == TIMER_IDLE_TRIM || wp == TIMER_DIAG_SETTLE) {
                KillTimer(hwnd, wp);
                ReleaseIdleResources(wp == TIMER_DIAG_SETTLE);
                return 0;
            }
            if (wp == TIMER_AUTO_UPDATE_BOOT) {
                KillTimer(hwnd, TIMER_AUTO_UPDATE_BOOT);
                MaybeStartBackgroundUpdateCheck();
                return 0;
            }
            if (wp == TIMER_AUTO_UPDATE_POLL) {
                MaybeStartBackgroundUpdateCheck();
                return 0;
            }
            if (wp == TIMER_TASKBAR_REFRESH) {
                OnTaskbarRefreshTimer();
                return 0;
            }
            break;

        case WM_APP_BG_UPDATE_DONE: {
            if (g_bg_update_thread) {
                CloseHandle(g_bg_update_thread);
                g_bg_update_thread = nullptr;
            }
            g_state.update_check_running = false;

            UpdateInfo info = {};
            bool ok = false;
            AcquireSRWLockExclusive(&g_bg_update_lock);
            info = g_bg_update_result;
            ok = g_bg_update_ok;
            ReleaseSRWLockExclusive(&g_bg_update_lock);

            if (ok) {
                g_state.last_update_check_sec = GetCurrentUnixTimeSec();
                SaveUiConfig();
                if (info.has_update && CompareSemver(info.latest_version, OCTANS_VERSION_STR) > 0) {
                    g_cached_update = info;
                    g_state.update_available = true;
                    strncpy(g_state.update_version, info.latest_version, sizeof(g_state.update_version) - 1);
                    g_state.update_version[sizeof(g_state.update_version) - 1] = '\0';
                    PanelOnUpdateStateChanged();
                } else if (g_state.update_available) {
                    g_state.update_available = false;
                    g_state.update_version[0] = '\0';
                    PanelOnUpdateStateChanged();
                }
            }
            if (!PanelIsVisible() && !g_state.modal_open) ScheduleIdleCleanup(800u);
            return 0;
        }

        case WM_APP_ALERT_CALLBACK: {
            if (!alert_uid || wp != alert_uid) return 0;
            if (lp == NIN_BALLOONSHOW || lp == NIN_BALLOONUSERCLICK) {
                for (size_t i = 0; i < g_state.alert_latch_count; ++i)
                    g_state.alert_latches[i].delivery.Displayed(alert_uid);
            }
            if (lp == NIN_BALLOONUSERCLICK) {
                /* Deleting a Shell icon may reenter this window procedure. */
                char target[64];
                memcpy(target, alert_target, sizeof(target));
                EndAlert();
                bool was_vis = PanelIsVisible();
                POINT anchor = {};
                if (TaskbarShowsDevice(target) && TaskbarGetAnchorPoint(&anchor, target)) {
                    PanelShow(anchor.x, anchor.y, false, 0, target);
                } else {
                    UINT uid = TrayUidForDevice(target);
                    anchor = TrayGetAnchorPoint(uid);
                    PanelShow(anchor.x, anchor.y, false, uid);
                }
                MaybeAutoRefreshEmptyPanelOnShow(was_vis);
            } else if (lp == NIN_BALLOONHIDE || lp == NIN_BALLOONTIMEOUT) {
                EndAlert();
            }
            return 0;
        }
        case WM_APP_TRAY_CALLBACK: {
            UINT ev = LOWORD(lp);
            UINT clicked_uid = HIWORD(lp);
            if (ev == WM_MOUSEMOVE || ev == NIN_POPUPOPEN) {
                WatchTrayPress(clicked_uid);
                return 0;
            }
            if (ev == WM_LBUTTONDOWN) {
                int idx = TrayFindDeviceIndexForUid(clicked_uid);
                if (idx >= 0) ArmDeviceDrag(g_state.devices[idx].id, true);
                return 0;
            }
            if (ev == NIN_SELECT && ConsumeDeviceDragClick(true)) return 0;
            /* NOTIFYICON_VERSION_4 emits both WM_LBUTTONUP and NIN_SELECT on one click;
             * handle only the canonical v4 NIN_SELECT / NIN_KEYSELECT to avoid instant open+close. */
            if (ev == NIN_SELECT || ev == NIN_KEYSELECT) {
                POINT anchor = TrayGetAnchorPoint(clicked_uid);
                SelectBatteryIcon(anchor.x, anchor.y, clicked_uid, nullptr);
                return 0;
            }
            if (ev == NIN_BALLOONUSERCLICK) {
                bool was_vis = PanelIsVisible();
                POINT anchor = TrayGetAnchorPoint(clicked_uid);
                PanelShow(anchor.x, anchor.y, false, clicked_uid);
                MaybeAutoRefreshEmptyPanelOnShow(was_vis);
                return 0;
            }
            if (ev == WM_CONTEXTMENU) {
                RECT icon_rc = {};
                int mx = 0;
                int my = 0;
                if (TrayGetIconRectForUid(clicked_uid, &icon_rc)) {
                    mx = icon_rc.left;
                    my = icon_rc.top;
                } else {
                    POINT cur = {};
                    GetCursorPos(&cur);
                    mx = cur.x;
                    my = cur.y;
                }
                int dev_idx = TrayFindDeviceIndexForUid(clicked_uid);
                ActionShowContextMenu(mx, my, dev_idx, MENU_MODE_TRAY);
                return 0;
            }
            return 0;
        }

        case WM_APP_DEVICES_UPDATED: {
            octans_device_view_t local[OCTANS_SNAPSHOT_CAP];
            size_t count = 0;
            bool has = false;
            AcquireSRWLockExclusive(&g_state.pending_lock);
            if (g_state.has_pending_devices) {
                count = g_state.pending_count;
                if (count > 0) {
                    memcpy(local, g_state.pending_devices, count * sizeof(octans_device_view_t));
                }
                g_state.has_pending_devices = false;
                has = true;
            }
            ReleaseSRWLockExclusive(&g_state.pending_lock);
            if (has) {
                ApplyDeviceSnapshotOnUiThread(local, count);
            }
            return 0;
        }

        case WM_APP_SHOW_PANEL: {
            bool was_vis = PanelIsVisible();
            int ax = static_cast<int>(static_cast<intptr_t>(wp));
            int ay = static_cast<int>(static_cast<intptr_t>(lp));
            PanelShowDefault(ax, ay);
            MaybeAutoRefreshEmptyPanelOnShow(was_vis);
            return 0;
        }

        case WM_APP_HIDE_PANEL:
            PanelHide();
            return 0;

        case WM_APP_THEME_CHANGED: {
            if (g_state.theme_mode == THEME_MODE_SYSTEM) {
                bool dark = (wp != 0);
                g_state.is_dark = dark;
                PanelOnThemeChanged(dark);
                FeedbackOnThemeChanged(dark);
                AgentOnThemeChanged();
            }
            TraySyncAll(g_state.devices, g_state.device_count, g_state.pinned_ids, g_state.pinned_count, g_state.tray_style, g_state.tray_scale);
            return 0;
        }

        case WM_APP_TASKBAR_RIGHT_CLICK: {
            if (!g_pending_tb_menu.valid || g_state.modal_open) return 0;
            PendingTaskbarMenu req = g_pending_tb_menu;
            g_pending_tb_menu.valid = false;
            int dev_idx = -1;
            if (req.device_id[0]) {
                for (size_t i = 0; i < g_state.device_count; ++i) {
                    if (strcmp(g_state.devices[i].id, req.device_id) == 0) {
                        dev_idx = static_cast<int>(i);
                        break;
                    }
                }
            }
            ActionShowContextMenu(req.x, req.y, dev_idx, MENU_MODE_TASKBAR);
            return 0;
        }

        case WM_APP_TASKBAR_STATE_CHANGED:
            TraySyncAll(g_state.devices, g_state.device_count, g_state.pinned_ids, g_state.pinned_count, g_state.tray_style, g_state.tray_scale);
            PanelOnTaskbarAvailable();
            return 0;

        case WM_APP_TASKBAR_PROBE_DONE:
            OnTaskbarProbeDone();
            return 0;

        case WM_APP_DIAG_READY: {
            char *report = reinterpret_cast<char *>(lp);
            DeliverDiagnostic(static_cast<int>(wp), report, report ? strlen(report) : 0);
            if (report) HeapFree(GetProcessHeap(), 0, report);
            return 0;
        }

        case WM_SETTINGCHANGE: {
            if (lp && wcscmp(reinterpret_cast<const wchar_t *>(lp), L"ImmersiveColorSet") == 0) {
                g_state.system_dark = DetectSystemDarkMode();
                if (g_state.theme_mode == THEME_MODE_SYSTEM) {
                    bool dark = g_state.system_dark;
                    g_state.is_dark = dark;
                    PanelOnThemeChanged(dark);
                    AgentOnThemeChanged();
                }
            } else if (wp != SPI_SETWORKAREA || !IsTaskbarBatteryActive()) {
                return 0;
            }
            TraySyncAll(g_state.devices, g_state.device_count, g_state.pinned_ids, g_state.pinned_count, g_state.tray_style, g_state.tray_scale);
            return 0;
        }

        case WM_DISPLAYCHANGE:
        case WM_DPICHANGED:
            TraySyncAll(g_state.devices, g_state.device_count, g_state.pinned_ids, g_state.pinned_count, g_state.tray_style, g_state.tray_scale);
            return 0;

        default:
            break;
    }

    return DefWindowProcW(hwnd, msg, wp, lp);
}

} /* namespace octans_ui */

/* ============================================================================
 * Public extern "C" ABI (include/octans_ui_api.h — OCTANS_UI_API_VERSION == 1)
 * ============================================================================ */

extern "C" int octans_ui_init(const octans_backend_ops_t *ops, void *backend_ctx) {
    return octans_ui_init_with_background_refresh(ops, backend_ctx, nullptr);
}

extern "C" int octans_ui_init_with_background_refresh(const octans_backend_ops_t *ops, void *backend_ctx,
                                                      void (*request_background_refresh)(void *ctx)) {
    using namespace octans_ui;
    UiState &st = GetState();
    if (st.initialized) return 0;

    EnablePerMonitorDpiV2();

    HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    st.com_initialized = SUCCEEDED(hr);

    st.ui_thread_id = GetCurrentThreadId();
    if (ops) {
        st.ops = *ops;
    } else {
        st.ops = {};
    }
    st.request_background_refresh = request_background_refresh ? request_background_refresh : st.ops.request_refresh;
    st.backend_ctx = backend_ctx;
    st.theme_mode = THEME_MODE_SYSTEM;
    st.is_dark = DetectSystemDarkMode();
    st.tray_style = TRAY_STYLE_OCTANS;
    st.language = DetectSystemLanguage();
    st.tray_scale = kDefaultTrayScale;
    st.display_mode = DISPLAY_MODE_TRAY_ONLY;
    st.taskbar_display[0] = L'\0';
    st.has_custom_panel_pos = false;
    st.custom_panel_x = 0;
    st.custom_panel_y = 0;
    st.auto_check_updates = true;
    st.last_update_check_sec = 0;
    st.update_available = false;
    st.update_check_running = false;
    st.update_version[0] = '\0';
    g_cached_update = {};
    InterlockedExchange(&g_bg_cancel, 0);
    st.device_count = 0;
    st.pinned_count = 0;
    for (size_t i = 0; i < MAX_DEVICES; ++i) st.pinned_ids[i][0] = '\0';
    st.modal_open = false;
    st.is_scanning = true;
    st.scan_phase = SCAN_ACTIVE;
    st.initial_scan_done = false;
    st.scan_started_ms = GetTickCount64();
    st.scan_completed_ms = 0;
    st.refresh_pending = false;
    st.hidden_count = 0;
    for (size_t i = 0; i < MAX_DEVICES; ++i) st.hidden_ids[i][0] = '\0';
    st.alert_latch_count = 0;
    st.last_inactive_hide_ms = 0;
    g_has_deferred = false;
    LoadUiConfig();
    if (st.ops.request_diagnostics && st.ops.request_quit && !st.ops.request_refresh) {
        st.initialized = true;
        return OpenDiagnostics(nullptr, {}, nullptr) ? 0 : -1;
    }

    g_msg_taskbar_created = RegisterWindowMessageW(L"TaskbarCreated");

    static const wchar_t *kHostClass = L"OctansUiHostWnd";
    HINSTANCE hinst = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = HostWndProc;
    wc.hInstance = hinst;
    wc.lpszClassName = kHostClass;
    RegisterClassExW(&wc);

    /* Top-level invisible host window (not HWND_MESSAGE) so it receives WM_SETTINGCHANGE & TaskbarCreated. */
    st.host_hwnd = CreateWindowExW(
        0,
        kHostClass,
        L"OctansHost",
        WS_OVERLAPPED,
        0, 0, 0, 0,
        nullptr,
        nullptr,
        hinst,
        nullptr
    );
    if (!st.host_hwnd) {
        if (st.com_initialized) {
            CoUninitialize();
            st.com_initialized = false;
        }
        return -1;
    }
    DisableWindowIme(st.host_hwnd);

    // Text formats and native edit controls initialize fonts on first use.
    if (!PanelInit()) {
        DestroyWindow(st.host_hwnd);
        st.host_hwnd = nullptr;
        if (st.com_initialized) {
            CoUninitialize();
            st.com_initialized = false;
        }
        return -2;
    }

    TrayInit(st.host_hwnd);
    if (st.demo_hooks.on_action == nullptr) {
        SetTimer(st.host_hwnd, TIMER_SCAN_WATCHDOG, 20000u, nullptr);
        SetTimer(st.host_hwnd, TIMER_AUTO_UPDATE_BOOT, 30000u, nullptr);
        SetTimer(st.host_hwnd, TIMER_AUTO_UPDATE_POLL, 21600000u, nullptr);
    }
    st.initialized = true;
    return 0;
}

extern "C" void octans_ui_shutdown(void) {
    using namespace octans_ui;
    UiState &st = GetState();
    if (!st.initialized) return;
    st.initialized = false;

    InterlockedExchange(&g_bg_cancel, 1);
    if (st.host_hwnd) {
        KillTimer(st.host_hwnd, TIMER_IDLE_TRIM);
        KillTimer(st.host_hwnd, TIMER_DIAG_SETTLE);
        KillTimer(st.host_hwnd, TIMER_AUTO_UPDATE_BOOT);
        KillTimer(st.host_hwnd, TIMER_AUTO_UPDATE_POLL);
        KillTimer(st.host_hwnd, TIMER_TASKBAR_REFRESH);
    }
    if (g_bg_update_thread) {
        WaitForSingleObject(g_bg_update_thread, 200u);
        CloseHandle(g_bg_update_thread);
        g_bg_update_thread = nullptr;
    }

    CancelDiagnostics(nullptr);
    AgentShutdown();
    pending_handler = nullptr;
    draining_diagnostic = false;
    next_diagnostic = {};
    MSG msg;
    while (PeekMessageW(&msg, st.host_hwnd, WM_APP_DIAG_READY, WM_APP_DIAG_READY, PM_REMOVE)) {
        if (msg.lParam) HeapFree(GetProcessHeap(), 0, reinterpret_cast<void *>(msg.lParam));
    }
    FeedbackShutdown();
    EndAlert();
    TrayShutdown();
    PanelShutdown();
    FontsShutdown();

    if (st.host_hwnd) {
        DestroyWindow(st.host_hwnd);
        st.host_hwnd = nullptr;
    }
    if (st.com_initialized) {
        CoUninitialize();
        st.com_initialized = false;
    }
}

extern "C" void octans_ui_on_devices_changed(const octans_device_view_t *devices, size_t count) {
    using namespace octans_ui;
    UiState &st = GetState();
    if (!st.initialized) return;
    if (count > OCTANS_SNAPSHOT_CAP) count = OCTANS_SNAPSHOT_CAP;

    if (GetCurrentThreadId() == st.ui_thread_id) {
        ApplyDeviceSnapshotOnUiThread(devices, count);
    } else if (st.host_hwnd) {
        AcquireSRWLockExclusive(&st.pending_lock);
        /* An arrival preview must never replace an unconsumed scan completion. */
        if (devices && count && devices[0].startup_preview && st.has_pending_devices &&
            (!st.pending_count || !st.pending_devices[0].startup_preview)) {
            ReleaseSRWLockExclusive(&st.pending_lock);
            return;
        }
        if (devices && count > 0) {
            memcpy(st.pending_devices, devices, count * sizeof(octans_device_view_t));
        }
        st.pending_count = count;
        st.has_pending_devices = true;
        ReleaseSRWLockExclusive(&st.pending_lock);
        PostMessageW(st.host_hwnd, WM_APP_DEVICES_UPDATED, 0, 0);
    }
}

extern "C" void octans_ui_show_panel(int anchor_x, int anchor_y) {
    using namespace octans_ui;
    UiState &st = GetState();
    if (!st.initialized) return;

    if (GetCurrentThreadId() == st.ui_thread_id) {
        bool was_vis = PanelIsVisible();
        PanelShowDefault(anchor_x, anchor_y);
        MaybeAutoRefreshEmptyPanelOnShow(was_vis);
    } else if (st.host_hwnd) {
        PostMessageW(
            st.host_hwnd,
            WM_APP_SHOW_PANEL,
            static_cast<WPARAM>(static_cast<intptr_t>(anchor_x)),
            static_cast<LPARAM>(static_cast<intptr_t>(anchor_y))
        );
    }
}

extern "C" void octans_ui_hide_panel(void) {
    using namespace octans_ui;
    UiState &st = GetState();
    if (!st.initialized) return;

    if (GetCurrentThreadId() == st.ui_thread_id) {
        PanelHide();
    } else if (st.host_hwnd) {
        PostMessageW(st.host_hwnd, WM_APP_HIDE_PANEL, 0, 0);
    }
}

extern "C" void octans_ui_on_diagnostics_ready(int status, const char *utf8_report, size_t len) {
    using namespace octans_ui;
    UiState &st = GetState();
    if (!st.initialized || !st.host_hwnd) return;
    if (len >= OCTANS_AGENT_REPORT_CAP) {
        status = -1;
        len = 0;
    }
    char *copy = (char *)HeapAlloc(GetProcessHeap(), 0, len + 1u);
    if (!copy || !utf8_report) {
        status = -1;
        len = 0;
    }
    if (len) memcpy(copy, utf8_report, len);
    if (copy) copy[len] = '\0';

    if (GetCurrentThreadId() == st.ui_thread_id) {
        DeliverDiagnostic(status, copy, len);
        if (copy) HeapFree(GetProcessHeap(), 0, copy);
    } else {
        if (!PostMessageW(st.host_hwnd, WM_APP_DIAG_READY,
                          static_cast<WPARAM>(status), reinterpret_cast<LPARAM>(copy))) {
            if (copy) HeapFree(GetProcessHeap(), 0, copy);
            // A full posted-message queue must not permanently block both windows.
            SendNotifyMessageW(st.host_hwnd, WM_APP_DIAG_READY, static_cast<WPARAM>(-1), 0);
        }
    }
}

extern "C" void octans_ui_on_theme_changed(int is_dark_mode) {
    using namespace octans_ui;
    UiState &st = GetState();
    if (!st.initialized) return;

    if (GetCurrentThreadId() == st.ui_thread_id) {
        if (st.theme_mode == THEME_MODE_SYSTEM) {
            st.is_dark = (is_dark_mode != 0);
            PanelOnThemeChanged(st.is_dark);
            FeedbackOnThemeChanged(st.is_dark);
            AgentOnThemeChanged();
        }
        TraySyncAll(st.devices, st.device_count, st.pinned_ids, st.pinned_count, st.tray_style, st.tray_scale);
    } else if (st.host_hwnd) {
        PostMessageW(st.host_hwnd, WM_APP_THEME_CHANGED, is_dark_mode ? 1 : 0, 0);
    }
}
