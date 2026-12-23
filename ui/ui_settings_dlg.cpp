#include "ui_settings_dlg.h"
#include "ui_taskbar.h"
#include "ui_agent_dlg.h"
#include "ui_diagnostics.h"
#include "ui_feedback_dlg.h"
#include "ui_panel.h"
#include "ui_i18n.h"
#include "ui_theme.h"
#include "ui_fonts.h"
#include "ui_glyphs.h"
#include <mmsystem.h>
#include <stdio.h>

namespace octans_ui {

static constexpr UINT_PTR TIMER_SETTINGS_ANIM = 1;
static constexpr UINT_PTR TIMER_DISMISS_STACK = 2;

struct DropdownPopupState;

enum SettingsHit : int {
    SET_HIT_NONE = 0,
    SET_HIT_CLOSE,
    SET_HIT_THEME_AUTO,
    SET_HIT_THEME_LIGHT,
    SET_HIT_THEME_DARK,
    SET_HIT_ALERT,
    SET_HIT_ALERT_MINUS,
    SET_HIT_ALERT_PLUS,
    SET_HIT_NEBULA,
    SET_HIT_AUTOSTART,
    SET_HIT_AUTO_UPDATE,
    SET_HIT_DISPLAY_MODE,
    SET_HIT_HIDE_SLEEPING,
    SET_HIT_TASKBAR_MONITOR,
    SET_HIT_POLL_INTERVAL,
    SET_HIT_QUERY_MODE,
    SET_HIT_ANCHOR,
    SET_HIT_CAPSULE_SLIDER,
    SET_HIT_NUMBERS,
    SET_HIT_BOLD,
    SET_HIT_GAP,
    SET_HIT_BACKGROUND,
    SET_HIT_RADIUS,
    SET_HIT_TRANSPARENCY,
    SET_HIT_LANGUAGE,
    SET_HIT_AGENT,
    SET_HIT_DIAGNOSTICS,
    SET_HIT_FEEDBACK
};

static constexpr StrId SettingsRows[] = {
    STR_SETTINGS_LANGUAGE, STR_AGENT_TITLE, STR_SETTINGS_DIAGNOSTICS, STR_SETTINGS_FEEDBACK
};
static constexpr int RowCount = SET_HIT_FEEDBACK - SET_HIT_LANGUAGE + 1;
static_assert(ARRAYSIZE(SettingsRows) == RowCount);
static HMONITOR g_page_monitor;
static int g_page_hit;

void ShowPendingSettingsPage() {
    HMONITOR m = g_page_monitor;
    g_page_monitor = nullptr;
    if (!m) return;
    if (g_page_hit == SET_HIT_AGENT) ShowAgentWindow(m);
    else if (g_page_hit == SET_HIT_DIAGNOSTICS) {
        if (!OpenDiagnostics(nullptr, {}, nullptr, m))
            MessageBoxW(nullptr, Tr(STR_AGENT_FAIL), Tr(STR_SETTINGS_DIAGNOSTICS), MB_OK | MB_ICONWARNING);
    } else if (g_page_hit == SET_HIT_FEEDBACK) ShowFeedbackWindow(m);
}

static constexpr float GlobalSettingsWidth = 252.f;

struct SettingsState {
    char id[64] = {};
    float nebula_pos = 0;
    struct Transition {
        float from = 0, to = -1, elapsed = 0;
    } details, numbers, background, position, nebula;
    DisplayPrefs prefs;
    HWND hwnd = nullptr;
    HWND owner = nullptr;
    UINT dpi = 96;
    float logical_w = GlobalSettingsWidth;
    float width_scale = 1;
    float logical_h = 396.0f;

    bool ready_for_dismiss = false;
    bool dropdown_open = false;
    DropdownPopupState *active_dropdown = nullptr;
    int open_dropdown_hit = SET_HIT_NONE;
    bool close_parent_chain = false;
    bool docked = false;
    LONG anchor_y = 0;
    float anchor_ratio = 0;
    int initial_height = 0;
    bool dismiss_panel = false;
    bool fading_stack = false;
    ULONGLONG fade_start = 0;
    bool open_page = false;
    bool done = false;
    bool mouse_tracked = false;
    int focused_hit = SET_HIT_NONE;
    int hover_zone = SET_HIT_NONE;
    float row_hover[RowCount] = {};

    bool anim_active = false;
    bool anim_period_active = false;
    LARGE_INTEGER qpc_freq = {};
    LARGE_INTEGER qpc_last = {};
    float alert_pos = 0;
    float auto_pos = 0.0f;
    float auto_target = 0.0f;
    float sleep_pos = 0;
    D2D1_RECT_F rc_sleep = {};
    float upd_pos = 0.0f;
    float upd_target = 0.0f;
    float fixed_pos = 0.0f;
    float ink_pos = 0.0f;
    D2D1_RECT_F rc_nebula = {};
    float layout_limit = 0.0f;
    float mode_pos = 0, expanded = 0, numbers_pos = 0, bold_pos = 0;
    bool keyboard_focus = false;
    int wheel_delta = 0;
    int drag_position = -1;
    int drag_hit = SET_HIT_NONE;
    int drag_value = kNoSliderValue;
    float background_pos = 1;
    float close_ht = 0.0f;
    ThemeSelector theme;
    float theme_blend = 0.0f;
    float theme_blend_target = 0.0f;

    D2D1_RECT_F rc_header = {};
    D2D1_RECT_F rc_close = {};
    D2D1_RECT_F rc_gen_card = {}, rc_display_card = {};
    D2D1_RECT_F rc_background = {}, rc_radius = {}, rc_transparency = {};
    D2D1_RECT_F rc_theme_row = {};
    D2D1_RECT_F rc_alert = {}, rc_step = {}, rc_minus = {}, rc_plus = {};
    D2D1_RECT_F rc_autostart = {};
    D2D1_RECT_F rc_auto_update = {};
    D2D1_RECT_F rc_anchor = {};
    D2D1_RECT_F rc_slider = {};
    D2D1_RECT_F rc_display_mode = {};
    D2D1_RECT_F rc_taskbar_monitor = {};
    D2D1_RECT_F rc_poll_interval = {}, rc_query_mode = {};
    int query_mode = -1;
    D2D1_RECT_F rows[RowCount] = {};
    D2D1_RECT_F rc_details = {}, rc_mode_track = {}, rc_numbers = {}, rc_bold = {}, rc_gap = {};

    ComPtr<ID2D1Factory> d2d_factory;
    ComPtr<ID2D1DCRenderTarget> rt;
    ComPtr<ID2D1StrokeStyle> round_stroke;
    ComPtr<IDWriteFactory> dwrite;
    ComPtr<IDWriteTextFormat> fmt_title;
    ComPtr<IDWriteTextFormat> fmt_sec;
    ComPtr<IDWriteTextFormat> fmt_item;
    ComPtr<IDWriteTextFormat> fmt_sub;
    ComPtr<IDWriteTextFormat> fmt_pill;
};

static bool PtInS(const D2D1_RECT_F &r, float x, float y) {
    return (r.right > r.left) && (r.bottom > r.top) &&
           x >= r.left && x <= r.right && y >= r.top && y <= r.bottom;
}

static D2D1_COLOR_F LerpColorS(const D2D1_COLOR_F &a, const D2D1_COLOR_F &b, float t) {
    float k = ClampF(t, 0.0f, 1.0f);
    return MakeColor(
        LerpF(a.r, b.r, k),
        LerpF(a.g, b.g, k),
        LerpF(a.b, b.b, k),
        LerpF(a.a, b.a, k)
    );
}

static bool UsesNebula(const char *id) {
    const auto &st = GetState();
    if (*id) return GetEffectiveDeviceStyle(st, id) == TRAY_STYLE_NEBULA;
    for (size_t i = 0; i < st.device_count; ++i)
        if (GetEffectiveDeviceStyle(st, st.devices[i].id) == TRAY_STYLE_NEBULA) return true;
    return false;
}

static void LayoutSettings(SettingsState &s, float max_logical_h = 0.0f) {
    const float w = (s.id[0] ? DeviceMenuWidth : GlobalSettingsWidth) * s.width_scale;
    s.logical_w = w;

    const bool compact = max_logical_h > 0 && max_logical_h < (s.id[0] ? (s.query_mode >= 0 ? 700 : 652) : 940);

    float header_h = compact ? 38.0f : 46.0f;
    float close_sz = compact ? 24.0f : 28.0f;
    float close_y  = (header_h - close_sz) * 0.5f;
    s.rc_header = MakeRect(0.0f, 0.0f, w, header_h);
    s.rc_close  = MakeRect(w - 10.0f - close_sz, close_y, w - 10.0f, close_y + close_sz);

    const float pad_x = 8.0f;
    const float card_l = pad_x;
    const float card_r = w - pad_x;

    float y = s.id[0] ? header_h : (compact ? 56.0f : 66.0f);
    float theme_h = compact ? 54.0f : 62.0f;
    const float tr_l = card_l + 8, tr_r = card_r - 8;
    const float first_h = s.id[0] ? (compact ? 38.f : 44.f) : theme_h;
    const float first_end = y + first_h;
    if (s.id[0]) {
        s.rc_alert = MakeRect(card_l + 4, y + 4, card_r - 4, first_end - 2);
        const float cy = (s.rc_alert.top + s.rc_alert.bottom) * .5f;
        const float right = s.rc_alert.right - 54;
        s.rc_step = MakeRect(right - 74, cy - 11, right, cy + 11);
        s.rc_minus = MakeRect(s.rc_step.left, cy - 11, s.rc_step.left + 21, cy + 11);
        s.rc_plus = MakeRect(right - 21, cy - 11, right, cy + 11);
    } else {
        s.rc_theme_row = MakeRect(card_l + 4, y + (compact ? 2 : 4), card_r - 4, first_end - 2);
        s.theme.Layout(MakeRect(tr_l, s.rc_theme_row.top + (compact ? 20 : 24),
                                tr_r, s.rc_theme_row.bottom - (compact ? 2 : 3)));
    }
    const float dropdown = compact ? 44 : 50;
    float gen_y = first_end + dropdown * s.nebula_pos;
    s.rc_nebula = MakeRect(card_l + 4, first_end + 3, card_r - 4, first_end + dropdown - 3);
    float row_h = compact ? 44.0f : 52.0f;
    float mode_y = gen_y + row_h * 2.0f;
    s.rc_autostart = MakeRect(card_l + 4, gen_y + 2, card_r - 4, gen_y + row_h - 2);
    s.rc_auto_update = MakeRect(card_l + 4, gen_y + row_h + 2, card_r - 4, mode_y - 2);
    s.rc_gen_card = MakeRect(card_l, y, card_r, (s.id[0] ? gen_y : mode_y) + 2);
    mode_y = s.rc_gen_card.bottom + (compact ? 8 : 12);
    s.rc_display_mode = MakeRect(card_l + 4, mode_y + 3, card_r - 4, mode_y + theme_h - 3);
    s.rc_mode_track = MakeRect(tr_l, mode_y + (compact ? 22 : 26), tr_r, s.rc_display_mode.bottom - 2);
    const float small = compact ? 32 : 38;
    const float option_h = compact ? 26 : 32;
    const float slider = option_h * s.fixed_pos;
    const float mode_end = mode_y + theme_h + 2;
    const float top = mode_end + (s.id[0] ? 0 : small);
    s.rc_sleep = s.id[0] ? D2D1_RECT_F{} : MakeRect(19, mode_end + 2, w - 19, top - 2);
    const float radius_h = option_h * s.background_pos;
    const float digits_h = (small + option_h) * s.numbers_pos;
    const float height = dropdown * 2 + small * 2 + digits_h + slider + 2 * radius_h;
    s.rc_details = MakeRect(16, top, w - 16, top + height * s.expanded);
    auto detail = [&](float y0, float h) { return MakeRect(19, y0 + 3, w - 19, y0 + h - 3); };
    s.rc_taskbar_monitor = detail(top, dropdown);
    s.rc_anchor = detail(top + dropdown, dropdown);
    const float sy = top + dropdown * 2;
    s.rc_slider = MakeRect(22, sy, w - 22, sy + slider);
    s.rc_numbers = detail(sy + slider, small);
    s.rc_bold = detail(sy + slider + small, small);
    const float gap_y = s.rc_bold.bottom + 3;
    s.rc_gap = MakeRect(22, gap_y, w - 22, gap_y + option_h);
    const float bg_y = sy + slider + small + digits_h;
    s.rc_background = detail(bg_y, small);
    s.rc_radius = MakeRect(22, bg_y + small, w - 22, bg_y + small + radius_h);
    s.rc_transparency = MakeRect(22, s.rc_radius.bottom, w - 22, s.rc_radius.bottom + radius_h);
    const float poll_y = s.rc_details.bottom + 6 * s.expanded;
    s.rc_poll_interval = MakeRect(card_l + 4, poll_y + 4, card_r - 4, poll_y + dropdown - 4);
    s.rc_display_card = MakeRect(card_l, mode_y, card_r, poll_y + dropdown);
    if (s.id[0]) {
        if (s.query_mode >= 0) {
            const float query_y = s.rc_display_card.bottom;
            s.rc_query_mode = MakeRect(card_l + 4, query_y + 4, card_r - 4, query_y + dropdown - 4);
            s.rc_display_card.bottom += dropdown;
        }
        s.logical_h = s.rc_display_card.bottom + (compact ? 10 : 16);
        return;
    }
    y = s.rc_display_card.bottom;
    for (auto &row : s.rows) {
        y += compact ? 8 : 12;
        row = MakeRect(card_l, y, card_r, y + small + 4);
        y = row.bottom;
    }
    s.logical_h = y + (compact ? 10.0f : 16.0f);
}

static bool EnsureSettingsResources(SettingsState &s) {
    if (!s.d2d_factory) {
        D2D1_FACTORY_OPTIONS fo = {};
        if (FAILED(D2D1CreateFactory(
                D2D1_FACTORY_TYPE_SINGLE_THREADED,
                __uuidof(ID2D1Factory),
                &fo,
                s.d2d_factory.PutVoid()))) {
            return false;
        }
        D2D1_STROKE_STYLE_PROPERTIES sp = {};
        sp.startCap = D2D1_CAP_STYLE_ROUND;
        sp.endCap = D2D1_CAP_STYLE_ROUND;
        sp.lineJoin = D2D1_LINE_JOIN_ROUND;
        s.d2d_factory->CreateStrokeStyle(sp, nullptr, 0, s.round_stroke.Put());
    }
    if (!s.dwrite) {
        if (FAILED(DWriteCreateFactory(
                DWRITE_FACTORY_TYPE_SHARED,
                __uuidof(IDWriteFactory),
                reinterpret_cast<IUnknown **>(s.dwrite.Put())))) {
            return false;
        }
        auto mk = [&](ComPtr<IDWriteTextFormat> &out, DWRITE_FONT_WEIGHT wt, float sz, DWRITE_TEXT_ALIGNMENT al) {
            CreateOctansTextFormat(s.dwrite.Get(), wt, sz, al, DWRITE_FONT_STRETCH_NORMAL, true, out);
        };
        mk(s.fmt_title, DWRITE_FONT_WEIGHT_SEMI_BOLD, 14.5f, DWRITE_TEXT_ALIGNMENT_LEADING);
        mk(s.fmt_sec,   DWRITE_FONT_WEIGHT_REGULAR,   11.0f, DWRITE_TEXT_ALIGNMENT_LEADING);
        mk(s.fmt_item,  DWRITE_FONT_WEIGHT_REGULAR,   12.6f, DWRITE_TEXT_ALIGNMENT_LEADING);
        mk(s.fmt_sub,   DWRITE_FONT_WEIGHT_REGULAR,   10.2f, DWRITE_TEXT_ALIGNMENT_LEADING);
        mk(s.fmt_pill,  DWRITE_FONT_WEIGHT_REGULAR,   11.6f, DWRITE_TEXT_ALIGNMENT_CENTER);
    }
    if (!s.rt) {
        D2D1_RENDER_TARGET_PROPERTIES rtp = {};
        rtp.type = D2D1_RENDER_TARGET_TYPE_SOFTWARE;
        rtp.pixelFormat.format = DXGI_FORMAT_B8G8R8A8_UNORM;
        rtp.pixelFormat.alphaMode = D2D1_ALPHA_MODE_IGNORE;
        rtp.dpiX = static_cast<float>(s.dpi);
        rtp.dpiY = static_cast<float>(s.dpi);
        if (FAILED(s.d2d_factory->CreateDCRenderTarget(&rtp, s.rt.Put()))) {
            return false;
        }
    }
    return s.rt.Get() != nullptr;
}

static float SliderLeft(const SettingsState &s) { return s.rc_slider.left + 8.0f; }
static float SliderRight(const SettingsState &s) { return s.rc_slider.right - 50.0f; }

static unsigned OptionField(int hit) {
    switch (hit) {
        case SET_HIT_GAP: return DISP_GAP;
        case SET_HIT_RADIUS: return DISP_ROUNDNESS;
        case SET_HIT_TRANSPARENCY: return DISP_TRANSPARENCY;
        default: return 0;
    }
}

static int &OptionValue(DisplayPrefs &prefs, int hit) {
    if (hit == SET_HIT_GAP) return prefs.capsule_gap;
    return hit == SET_HIT_RADIUS ? prefs.capsule_roundness : prefs.capsule_transparency;
}

static int OptionMin(int hit) { return hit == SET_HIT_GAP ? kMinCapsuleGap : 0; }
static int OptionMax(int hit) { return hit == SET_HIT_GAP ? kMaxCapsuleGap : 100; }

static float OptionLeft(const SettingsState &s) {
    const auto lang = GetState().language;
    return s.rc_radius.left + (lang == UI_LANG_EN || lang == UI_LANG_RU ? 90.f : 65.f);
}
static int OptionAt(const SettingsState &s, float x) {
    const float t = (x - OptionLeft(s)) / (SliderRight(s) - OptionLeft(s));
    const int lo = OptionMin(s.drag_hit);
    return lo + static_cast<int>(ClampF(t, 0, 1) * (OptionMax(s.drag_hit) - lo) + 0.5f);
}

static int SliderPosition(const SettingsState &s, float x) {
    float t = (x - SliderLeft(s)) / (SliderRight(s) - SliderLeft(s));
    const auto travel = GetTaskbarTravel(s.prefs.capsule_position, s.id);
    return TaskbarPositionAt(static_cast<int>(ClampF(t, 0, 1) * travel.last + 0.5f), s.id);
}

static void RepaintSettings(SettingsState &s) {
    if (s.hwnd) {
        InvalidateRect(s.hwnd, nullptr, FALSE);
    }
}

static void FormatDisplayName(const wchar_t *device, wchar_t (&name)[64]) {
    static constexpr wchar_t prefix[] = L"\\\\.\\DISPLAY";
    constexpr size_t prefix_len = ARRAYSIZE(prefix) - 1;
    const wchar_t *number = _wcsnicmp(device, prefix, prefix_len) == 0 ? device + prefix_len : device;
    _snwprintf(name, ARRAYSIZE(name) - 1, Tr(STR_TASKBAR_DISPLAY_FMT), number);
    name[ARRAYSIZE(name) - 1] = L'\0';
}

/* Unified Apple/Octans Direct2D custom dropdown popup (matches Settings & Popover Menu theme). */
static constexpr int kMaxDropdownItems = 12;

struct DropdownItem {
    wchar_t label[96] = {};
    wchar_t meta[48] = {};
    wchar_t value[CCHDEVICENAME] = {};
    bool selected = false;
};

struct DropdownPopupState {
    bool dark = false;
    HWND hwnd = nullptr;
    HWND owner = nullptr;
    UINT dpi = 96;
    float logical_w = 244.0f;
    float logical_h = 44.0f;
    const DropdownItem *items = nullptr;
    int count = 0;
    int hover_index = -1;
    int chosen_index = -1;
    bool ready_for_dismiss = false;
    bool done = false;
    bool dismissed_outside_owner = false;
    bool mouse_tracked = false;
    D2D1_RECT_F item_rc[kMaxDropdownItems] = {};

    ComPtr<ID2D1Factory> d2d_factory;
    ComPtr<ID2D1DCRenderTarget> rt;
    ComPtr<ID2D1StrokeStyle> round_stroke;
    ComPtr<IDWriteFactory> dwrite;
    ComPtr<IDWriteTextFormat> fmt_item;
    ComPtr<IDWriteTextFormat> fmt_meta;
};

static bool EnsureDropdownResources(DropdownPopupState &d) {
    if (!d.d2d_factory) {
        D2D1_FACTORY_OPTIONS fo = {};
        if (FAILED(D2D1CreateFactory(
                D2D1_FACTORY_TYPE_SINGLE_THREADED,
                __uuidof(ID2D1Factory),
                &fo,
                d.d2d_factory.PutVoid()))) {
            return false;
        }
        D2D1_STROKE_STYLE_PROPERTIES sp = {};
        sp.startCap = D2D1_CAP_STYLE_ROUND;
        sp.endCap = D2D1_CAP_STYLE_ROUND;
        sp.lineJoin = D2D1_LINE_JOIN_ROUND;
        d.d2d_factory->CreateStrokeStyle(sp, nullptr, 0, d.round_stroke.Put());
    }
    if (!d.dwrite) {
        if (FAILED(DWriteCreateFactory(
                DWRITE_FACTORY_TYPE_SHARED,
                __uuidof(IDWriteFactory),
                reinterpret_cast<IUnknown **>(d.dwrite.Put())))) {
            return false;
        }
        CreateOctansTextFormat(d.dwrite.Get(), DWRITE_FONT_WEIGHT_REGULAR, 12.2f,
                               DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_FONT_STRETCH_NORMAL, true, d.fmt_item);
        CreateOctansTextFormat(d.dwrite.Get(), DWRITE_FONT_WEIGHT_REGULAR, 10.4f,
                               DWRITE_TEXT_ALIGNMENT_TRAILING, DWRITE_FONT_STRETCH_NORMAL, true, d.fmt_meta);
    }
    if (!d.rt) {
        D2D1_RENDER_TARGET_PROPERTIES rtp = {};
        rtp.type = D2D1_RENDER_TARGET_TYPE_SOFTWARE;
        rtp.pixelFormat.format = DXGI_FORMAT_B8G8R8A8_UNORM;
        rtp.pixelFormat.alphaMode = D2D1_ALPHA_MODE_IGNORE;
        rtp.dpiX = static_cast<float>(d.dpi);
        rtp.dpiY = static_cast<float>(d.dpi);
        if (FAILED(d.d2d_factory->CreateDCRenderTarget(&rtp, d.rt.Put()))) {
            return false;
        }
    }
    return d.rt.Get() != nullptr;
}

static void RenderDropdownToDC(DropdownPopupState &d, HDC target_dc) {
    if (!target_dc || !d.hwnd || !EnsureDropdownResources(d)) return;

    RECT crc = {};
    GetClientRect(d.hwnd, &crc);
    int pw = crc.right - crc.left;
    int ph = crc.bottom - crc.top;
    if (pw < 2 || ph < 2) return;

    HDC mem_dc = CreateCompatibleDC(target_dc);
    HBITMAP bmp = CreateCompatibleBitmap(target_dc, pw, ph);
    if (!mem_dc || !bmp) {
        if (bmp) DeleteObject(bmp);
        if (mem_dc) DeleteDC(mem_dc);
        return;
    }
    HGDIOBJ old_bmp = SelectObject(mem_dc, bmp);

    bool dk = d.dark;
    ThemePalette pal = GetThemePalette(dk);
    ID2D1DCRenderTarget *rt = d.rt.Get();

    if (SUCCEEDED(rt->BindDC(mem_dc, &crc))) {
        rt->BeginDraw();
        rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        ApplyCrispTextRenderingParams(d.dwrite.Get(), rt);

        D2D1_COLOR_F bg_col  = dk ? HexColor(0x242429, 1.0f) : HexColor(0xFFFFFF, 1.0f);
        D2D1_COLOR_F bd_col  = dk ? MakeColor(1, 1, 1, 0.14f) : MakeColor(0, 0, 0, 0.10f);
        D2D1_COLOR_F row_hov = dk ? MakeColor(1, 1, 1, 0.085f) : MakeColor(0, 0, 0, 0.048f);
        D2D1_COLOR_F accent  = dk ? HexColor(0x30D158, 1.0f) : HexColor(0x28B857, 1.0f);

        rt->Clear(bg_col);

        ComPtr<ID2D1SolidColorBrush> b;
        rt->CreateSolidColorBrush(pal.text_primary, b.Put());
        if (b) {
            b->SetColor(bd_col);
            rt->DrawRoundedRectangle(
                MakeRoundedRect(MakeRect(0.5f, 0.5f, d.logical_w - 0.5f, d.logical_h - 0.5f), 7.5f, 7.5f),
                b.Get(), 1.0f
            );

            for (int i = 0; i < d.count && i < kMaxDropdownItems; ++i) {
                const DropdownItem &it = d.items[i];
                const D2D1_RECT_F &r = d.item_rc[i];
                bool hov = (d.hover_index == i);

                if (it.selected) {
                    b->SetColor(MakeColor(accent.r, accent.g, accent.b, dk ? (hov ? 0.24f : 0.17f) : (hov ? 0.16f : 0.11f)));
                    rt->FillRoundedRectangle(MakeRoundedRect(r, 6.5f, 6.5f), b.Get());
                } else if (hov) {
                    b->SetColor(row_hov);
                    rt->FillRoundedRectangle(MakeRoundedRect(r, 6.5f, 6.5f), b.Get());
                }

                float right_limit = r.right - (it.selected ? 26.0f : 10.0f);
                if (it.meta[0] && d.fmt_meta) {
                    float meta_w = 72.0f;
                    b->SetColor(pal.text_muted);
                    rt->DrawText(it.meta, static_cast<UINT32>(wcslen(it.meta)), d.fmt_meta.Get(),
                                 MakeRect(right_limit - meta_w, r.top, right_limit, r.bottom), b.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
                    right_limit -= (meta_w + 4.0f);
                }

                if (d.fmt_item) {
                    b->SetColor(it.selected ? accent : pal.text_primary);
                    rt->DrawText(it.label, static_cast<UINT32>(wcslen(it.label)), d.fmt_item.Get(),
                                 MakeRect(r.left + 10.0f, r.top, right_limit, r.bottom), b.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
                }

                if (it.selected) {
                    float cx = r.right - 14.0f;
                    float cy = (r.top + r.bottom) * 0.5f;
                    b->SetColor(accent);
                    rt->DrawLine(MakePt(cx - 3.6f, cy + 0.2f), MakePt(cx - 1.0f, cy + 2.8f), b.Get(), 1.55f, d.round_stroke.Get());
                    rt->DrawLine(MakePt(cx - 1.0f, cy + 2.8f), MakePt(cx + 3.8f, cy - 2.6f), b.Get(), 1.55f, d.round_stroke.Get());
                }
            }
        }

        HRESULT hr = rt->EndDraw();
        if (hr == D2DERR_RECREATE_TARGET) {
            d.rt.Reset();
        }
    }

    BitBlt(target_dc, 0, 0, pw, ph, mem_dc, 0, 0, SRCCOPY);
    SelectObject(mem_dc, old_bmp);
    DeleteObject(bmp);
    DeleteDC(mem_dc);
}

static int HitTestDropdown(const DropdownPopupState &d, float dx, float dy) {
    for (int i = 0; i < d.count && i < kMaxDropdownItems; ++i) {
        if (PtInS(d.item_rc[i], dx, dy)) return i;
    }
    return -1;
}

static void DismissDropdown(DropdownPopupState &d, bool outside_owner) {
    if (d.done) return;
    d.done = true;
    d.dismissed_outside_owner = outside_owner;
    if (d.hwnd) {
        if (GetCapture() == d.hwnd) ReleaseCapture();
        FadePopup(d.hwnd, false);
        PostMessageW(d.hwnd, WM_NULL, 0, 0);
    }
}

static LRESULT CALLBACK DropdownWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto *d = reinterpret_cast<DropdownPopupState *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_NCCREATE: {
            auto *cs = reinterpret_cast<CREATESTRUCTW *>(lp);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
            return DefWindowProcW(hwnd, msg, wp, lp);
        }

        case WM_SETCURSOR:
            if (d && LOWORD(lp) == HTCLIENT) {
                SetCursor(LoadCursorW(nullptr, (d->hover_index >= 0) ? IDC_HAND : IDC_ARROW));
                return TRUE;
            }
            break;

        case WM_MOUSEMOVE:
            if (d) {
                if (!d->mouse_tracked) {
                    TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, hwnd, 0 };
                    d->mouse_tracked = (TrackMouseEvent(&tme) != FALSE);
                }
                float scale = static_cast<float>(d->dpi) / 96.0f;
                float dx = static_cast<float>(static_cast<short>(LOWORD(lp))) / scale;
                float dy = static_cast<float>(static_cast<short>(HIWORD(lp))) / scale;
                int hz = HitTestDropdown(*d, dx, dy);
                if (hz != d->hover_index) {
                    d->hover_index = hz;
                    SetCursor(LoadCursorW(nullptr, (hz >= 0) ? IDC_HAND : IDC_ARROW));
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
            }
            return 0;

        case WM_MOUSELEAVE:
            if (d) {
                d->mouse_tracked = false;
                if (d->hover_index != -1) {
                    d->hover_index = -1;
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
            }
            return 0;

        case WM_LBUTTONUP:
            if (d) {
                float scale = static_cast<float>(d->dpi) / 96.0f;
                float dx = static_cast<float>(static_cast<short>(LOWORD(lp))) / scale;
                float dy = static_cast<float>(static_cast<short>(HIWORD(lp))) / scale;
                int hz = HitTestDropdown(*d, dx, dy);
                if (hz >= 0 && hz < d->count) {
                    d->chosen_index = hz;
                    DismissDropdown(*d, false);
                }
            }
            return 0;

        case WM_KEYDOWN:
            if (d) {
                if (wp == VK_ESCAPE) {
                    DismissDropdown(*d, false);
                    return 0;
                }
                if (wp == VK_DOWN && d->count > 0) {
                    d->hover_index = (d->hover_index + 1) % d->count;
                    InvalidateRect(hwnd, nullptr, FALSE);
                    return 0;
                }
                if (wp == VK_UP && d->count > 0) {
                    d->hover_index = (d->hover_index <= 0) ? (d->count - 1) : (d->hover_index - 1);
                    InvalidateRect(hwnd, nullptr, FALSE);
                    return 0;
                }
                if ((wp == VK_RETURN || wp == VK_SPACE) && d->hover_index >= 0 && d->hover_index < d->count) {
                    d->chosen_index = d->hover_index;
                    DismissDropdown(*d, false);
                    return 0;
                }
            }
            break;

        case WM_ACTIVATE:
            if (d && LOWORD(wp) == WA_INACTIVE && d->ready_for_dismiss) {
                HWND activated = reinterpret_cast<HWND>(lp);
                bool over_owner = false;
                if (d->owner) {
                    POINT cur = {};
                    RECT orc = {};
                    over_owner = GetCursorPos(&cur) && GetWindowRect(d->owner, &orc) &&
                                 PtInRect(&orc, cur) != FALSE;
                }
                /* Clicking the settings window that owns this popup: keep the popup
                 * alive so the owner's WM_LBUTTONUP can close it. Dismissing it here
                 * would make the same mouse release immediately re-open it, so the
                 * trigger row could never be toggled off. */
                if (activated == d->owner ||
                    (over_owner && (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0)) {
                    return 0;
                }
                DismissDropdown(*d, activated != d->owner && !over_owner);
            }
            return 0;

        case WM_ACTIVATEAPP:
            if (d && wp == FALSE && d->ready_for_dismiss) {
                DismissDropdown(*d, true);
            }
            return 0;

        case WM_CANCELMODE:
            if (d && d->ready_for_dismiss) {
                DismissDropdown(*d, false);
            }
            return 0;

        case WM_PRINTCLIENT:
            if (d) RenderDropdownToDC(*d, reinterpret_cast<HDC>(wp));
            return 0;
        case WM_PAINT: {
            PAINTSTRUCT ps = {};
            HDC hdc = BeginPaint(hwnd, &ps);
            if (d) RenderDropdownToDC(*d, hdc);
            EndPaint(hwnd, &ps);
            return 0;
        }

        case WM_ERASEBKGND:
            return 1;

        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static int ShowSettingsDropdown(
    SettingsState &s,
    const D2D1_RECT_F &trigger_rc,
    const DropdownItem *items,
    int count,
    bool *out_outside_owner
) {
    if (out_outside_owner) *out_outside_owner = false;
    if (!s.hwnd || !items || count <= 0) return -1;
    if (count > kMaxDropdownItems) count = kMaxDropdownItems;

    static const wchar_t *kDropdownClass = L"OctansSettingsDropdownWnd";
    static bool registered = false;
    HINSTANCE hinst = GetModuleHandleW(nullptr);
    if (!registered) {
        WNDCLASSEXW wc = {};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = DropdownWndProc;
        wc.hInstance = hinst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = kDropdownClass;
        RegisterClassExW(&wc);
        registered = true;
    }

    DropdownPopupState d = {};
    d.dark = DeviceDark(s.id);
    d.owner = s.hwnd;
    d.dpi = s.dpi;
    d.items = items;
    d.count = count;
    d.logical_w = trigger_rc.right - trigger_rc.left;
    if (d.logical_w < 180.0f) d.logical_w = 180.0f;

    const float pad = 5.0f;
    const float row_h = 31.0f;
    const float gap = 2.0f;
    float y = pad;
    for (int i = 0; i < count; ++i) {
        d.item_rc[i] = MakeRect(pad, y, d.logical_w - pad, y + row_h);
        if (items[i].selected) d.hover_index = i;
        y += row_h + ((i + 1 < count) ? gap : 0.0f);
    }
    d.logical_h = y + pad;

    float scale = static_cast<float>(d.dpi) / 96.0f;
    int px_w = static_cast<int>(ceilf(d.logical_w * scale));
    int px_h = static_cast<int>(ceilf(d.logical_h * scale));
    int gap_px = static_cast<int>(ceilf(4.0f * scale));
    int margin = static_cast<int>(ceilf(6.0f * scale));

    POINT tl = { static_cast<LONG>(roundf(trigger_rc.left * scale)), static_cast<LONG>(roundf(trigger_rc.top * scale)) };
    POINT bl = { static_cast<LONG>(roundf(trigger_rc.left * scale)), static_cast<LONG>(roundf(trigger_rc.bottom * scale)) };
    ClientToScreen(s.hwnd, &tl);
    ClientToScreen(s.hwnd, &bl);

    int x = bl.x;
    int py = bl.y + gap_px;
    HMONITOR mon = MonitorFromWindow(s.hwnd, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi = {};
    mi.cbSize = sizeof(mi);
    if (mon && GetMonitorInfoW(mon, &mi)) {
        if (s.open_dropdown_hit == SET_HIT_LANGUAGE || py + px_h > mi.rcWork.bottom - margin) {
            py = tl.y - gap_px - px_h;
        }
        if (py < mi.rcWork.top + margin) py = mi.rcWork.top + margin;
        if (x + px_w > mi.rcWork.right - margin) x = mi.rcWork.right - margin - px_w;
        if (x < mi.rcWork.left + margin) x = mi.rcWork.left + margin;
    }

    HWND hwnd = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
        kDropdownClass,
        L"OctansDropdown",
        WS_POPUP,
        x, py, px_w, px_h,
        s.hwnd,
        nullptr,
        hinst,
        &d
    );
    if (!hwnd) return -1;
    d.hwnd = hwnd;
    DisableWindowIme(hwnd);

    BOOL dark_val = d.dark ? TRUE : FALSE;
    DwmSetWindowAttribute(hwnd, 20, &dark_val, sizeof(dark_val));
    DWORD corner = 2; /* DWMWCP_ROUND */
    DwmSetWindowAttribute(hwnd, 33, &corner, sizeof(corner));

    s.dropdown_open = true;
    s.active_dropdown = &d;
    RepaintSettings(s);

    d.ready_for_dismiss = false;
    FadePopup(hwnd, true);
    SetForegroundWindow(hwnd);
    SetActiveWindow(hwnd);
    InvalidateRect(hwnd, nullptr, FALSE);
    UpdateWindow(hwnd);
    d.ready_for_dismiss = true;

    MSG msg = {};
    BOOL gm = 0;
    bool saw_wm_quit = false;
    WPARAM quit_wp = 0;
    while (!d.done && (gm = GetMessageW(&msg, nullptr, 0, 0)) > 0) {
        if (d.done) break;
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE) {
            DismissDropdown(d, false);
            break;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (gm == 0 && !d.done) {
        saw_wm_quit = true;
        quit_wp = msg.wParam;
    }

    int chosen = d.chosen_index;
    bool outside = d.dismissed_outside_owner;

    d.rt.Reset();
    d.round_stroke.Reset();
    d.fmt_meta.Reset();
    d.fmt_item.Reset();
    d.dwrite.Reset();
    d.d2d_factory.Reset();
    DestroyWindow(hwnd);

    if (outside && !s.close_parent_chain) {
        HWND next = GetForegroundWindow();
        s.close_parent_chain = !next || (next != s.owner && next != PanelGetHwnd() && next != s.hwnd);
    }
    s.dropdown_open = false;
    s.active_dropdown = nullptr;
    s.open_dropdown_hit = SET_HIT_NONE;

    if (saw_wm_quit) {
        PostQuitMessage(static_cast<int>(quit_wp));
    }
    if (out_outside_owner) *out_outside_owner = outside;
    return chosen;
}

struct MonitorCollectCtx {
    DropdownItem *items;
    int count;
    int cap;
};

static BOOL CALLBACK CollectMonitorOption(HMONITOR monitor, HDC, LPRECT, LPARAM data) {
    auto *ctx = reinterpret_cast<MonitorCollectCtx *>(data);
    if (!ctx || ctx->count >= ctx->cap) return FALSE;
    MONITORINFOEXW info = {};
    info.cbSize = sizeof(info);
    if (!GetMonitorInfoW(monitor, reinterpret_cast<MONITORINFO *>(&info))) return TRUE;

    DropdownItem &it = ctx->items[ctx->count++];
    it = {};
    wchar_t name[64] = {};
    FormatDisplayName(info.szDevice, name);
    wcsncpy(it.label, name, ARRAYSIZE(it.label) - 1);
    _snwprintf(it.meta, ARRAYSIZE(it.meta) - 1, L"%ld\u00d7%ld",
               info.rcMonitor.right - info.rcMonitor.left, info.rcMonitor.bottom - info.rcMonitor.top);
    wcsncpy(it.value, info.szDevice, CCHDEVICENAME - 1);

    return TRUE;
}

static void DismissSettings(SettingsState &s);

static constexpr StrId kAnchorNames[] = {
    STR_THEME_AUTO, STR_ANCHOR_CUSTOM, STR_ANCHOR_FIRST,
    STR_ANCHOR_BEFORE, STR_ANCHOR_AFTER, STR_ANCHOR_LAST
};
static_assert(ARRAYSIZE(kAnchorNames) == ANCHOR_LAST + 1);

static void ShowLanguageDropdown(SettingsState &s) {
    DropdownItem items[UI_LANG_COUNT] = {};
    for (int i = 0; i < UI_LANG_COUNT; ++i) {
        auto lang = static_cast<UiLanguage>(i);
        wcsncpy(items[i].label, GetLanguageNativeName(lang), ARRAYSIZE(items[i].label) - 1);
        items[i].selected = lang == GetState().language;
    }
    s.open_dropdown_hit = SET_HIT_LANGUAGE;
    bool outside = false;
    int choice = ShowSettingsDropdown(s, s.rows[0], items, UI_LANG_COUNT, &outside);
    if (choice >= 0) ActionSetLanguage(static_cast<UiLanguage>(choice));
    if (outside) DismissSettings(s);
    else RepaintSettings(s);
}

static void ShowTaskbarMonitorDropdown(SettingsState &s) {
    DropdownItem items[kMaxDropdownItems] = {};
    MonitorCollectCtx ctx = { items, 0, kMaxDropdownItems };
    EnumDisplayMonitors(nullptr, nullptr, CollectMonitorOption, reinterpret_cast<LPARAM>(&ctx));
    if (ctx.count <= 0) return;

    for (int i = 0; i < ctx.count; ++i)
        items[i].selected = !_wcsicmp(items[i].value, s.prefs.taskbar_display);
    s.open_dropdown_hit = SET_HIT_TASKBAR_MONITOR;
    bool outside = false;
    int chosen = ShowSettingsDropdown(s, s.rc_taskbar_monitor, items, ctx.count, &outside);
    if (chosen >= 0 && chosen < ctx.count && items[chosen].value[0]) {
        wcscpy(s.prefs.taskbar_display, items[chosen].value);
        ApplyDisplay(s.id, s.prefs, DISP_SCREEN);
    }
    if (outside && chosen < 0) {
        DismissSettings(s);
        return;
    }
    if (!s.done && s.hwnd) {
        SetForegroundWindow(s.hwnd);
        SetActiveWindow(s.hwnd);
        RepaintSettings(s);
    }
}

static const wchar_t *QueryModeLabel(int mode) {
    return Tr(mode == 1 ? STR_QUERY_PASSIVE : mode == 2 ? STR_QUERY_ACTIVE : STR_QUERY_AUTO);
}

static void ShowQueryModeDropdown(SettingsState &s) {
    if (!s.id[0] || s.query_mode < 0) return;
    DropdownItem items[3] = {};
    for (int i = 0; i < 3; ++i) {
        wcsncpy(items[i].label, QueryModeLabel(i), ARRAYSIZE(items[i].label) - 1);
        items[i].selected = s.query_mode == i;
    }
    s.open_dropdown_hit = SET_HIT_QUERY_MODE;
    bool outside = false;
    int chosen = ShowSettingsDropdown(s, s.rc_query_mode, items, 3, &outside);
    if (chosen >= 0 && chosen != s.query_mode && SetDeviceQueryMode(s.id, chosen)) s.query_mode = chosen;
    if (outside && chosen < 0) { DismissSettings(s); return; }
    if (!s.done && s.hwnd) {
        SetForegroundWindow(s.hwnd);
        SetActiveWindow(s.hwnd);
        RepaintSettings(s);
    }
}

static void ShowPollIntervalDropdown(SettingsState &s) {
    static const int intervals[] = {15, 30, 60, 120, 300};
    DropdownItem items[ARRAYSIZE(intervals)] = {};
    for (size_t i = 0; i < ARRAYSIZE(intervals); ++i) {
        _snwprintf(items[i].label, ARRAYSIZE(items[i].label) - 1,
                   Tr(STR_POLL_INTERVAL_FMT), intervals[i]);
        items[i].selected = (s.id[0] || !HasCustomField(DISP_POLL)) && s.prefs.poll_interval_seconds == intervals[i];
    }

    s.open_dropdown_hit = SET_HIT_POLL_INTERVAL;
    bool outside = false;
    int chosen = ShowSettingsDropdown(s, s.rc_poll_interval, items,
                                      static_cast<int>(ARRAYSIZE(items)), &outside);
    if (chosen >= 0 && static_cast<size_t>(chosen) < ARRAYSIZE(intervals)) {
        ActionSetPollIntervalSeconds(intervals[chosen], s.id);
        s.prefs = DisplayFor(s.id);
    }
    if (outside && chosen < 0) {
        DismissSettings(s);
        return;
    }
    if (!s.done && s.hwnd) {
        SetForegroundWindow(s.hwnd);
        SetActiveWindow(s.hwnd);
        RepaintSettings(s);
    }
}

static void DrawSettingsSlidersGlyph(
    ID2D1RenderTarget *rt,
    ID2D1Brush *brush,
    ID2D1StrokeStyle *stroke,
    float cx, float cy,
    float r
) {
    float x0 = cx - r;
    float x1 = cx + r;
    float y1 = cy - r * 0.46f;
    float y2 = cy + r * 0.46f;
    float kr = r * 0.31f;
    float kx1 = cx + r * 0.30f;
    float kx2 = cx - r * 0.30f;

    rt->DrawLine(MakePt(x0, y1), MakePt(kx1 - kr, y1), brush, 1.35f, stroke);
    rt->DrawLine(MakePt(kx1 + kr, y1), MakePt(x1, y1), brush, 1.35f, stroke);
    rt->DrawEllipse(MakeEllipse(kx1, y1, kr, kr), brush, 1.35f);

    rt->DrawLine(MakePt(x0, y2), MakePt(kx2 - kr, y2), brush, 1.35f, stroke);
    rt->DrawLine(MakePt(kx2 + kr, y2), MakePt(x1, y2), brush, 1.35f, stroke);
    rt->DrawEllipse(MakeEllipse(kx2, y2, kr, kr), brush, 1.35f);
}

static void DrawThemeSegGlyph(
    ID2D1Factory *factory,
    ID2D1RenderTarget *rt,
    ID2D1SolidColorBrush *b,
    ID2D1StrokeStyle *stroke,
    int idx,
    float cx, float cy,
    float tb
) {
    if (idx == 0) {
        /* Auto: crisp contrast half-filled circle */
        float r = 4.6f;
        rt->DrawEllipse(MakeEllipse(cx, cy, r, r), b, 1.2f);
        if (factory) {
            ComPtr<ID2D1PathGeometry> geo;
            if (SUCCEEDED(factory->CreatePathGeometry(geo.Put()))) {
                ComPtr<ID2D1GeometrySink> sink;
                if (SUCCEEDED(geo->Open(sink.Put()))) {
                    sink->BeginFigure(MakePt(cx, cy - r), D2D1_FIGURE_BEGIN_FILLED);
                    D2D1_ARC_SEGMENT arc = {};
                    arc.point = MakePt(cx, cy + r);
                    arc.size = { r, r };
                    arc.sweepDirection = D2D1_SWEEP_DIRECTION_CLOCKWISE;
                    arc.arcSize = D2D1_ARC_SIZE_SMALL;
                    sink->AddArc(arc);
                    sink->EndFigure(D2D1_FIGURE_END_CLOSED);
                    sink->Close();
                    rt->FillGeometry(geo.Get(), b);
                }
            }
        }
    } else if (idx == 1) {
        /* Light: mini sun with gently rotating rays */
        float rot_rad = (1.0f - tb) * 0.44f;
        rt->DrawEllipse(MakeEllipse(cx, cy, 2.35f, 2.35f), b, 1.15f);
        for (int k = 0; k < 8; ++k) {
            float a = rot_rad + static_cast<float>(k) * (3.14159265f * 0.25f);
            float ca = cosf(a), sa = sinf(a);
            rt->DrawLine(
                MakePt(cx + ca * 3.7f, cy + sa * 3.7f),
                MakePt(cx + ca * 5.1f, cy + sa * 5.1f),
                b, 1.1f, stroke
            );
        }
    } else if (factory) {
        /* Dark: tilted crescent moon + subtle star glint */
        D2D1_MATRIX_3X2_F prev_xf = {};
        rt->GetTransform(&prev_xf);
        float tilt_deg = LerpF(-18.0f, 0.0f, tb);
        rt->SetTransform(MatrixRotation(tilt_deg, cx, cy));
        ComPtr<ID2D1PathGeometry> moon;
        if (SUCCEEDED(factory->CreatePathGeometry(moon.Put()))) {
            ComPtr<ID2D1GeometrySink> sink;
            if (SUCCEEDED(moon->Open(sink.Put()))) {
                sink->BeginFigure(MakePt(cx + 0.6f, cy - 4.7f), D2D1_FIGURE_BEGIN_FILLED);
                D2D1_ARC_SEGMENT outer_arc = {};
                outer_arc.point = MakePt(cx + 3.9f, cy + 2.9f);
                outer_arc.size = { 4.8f, 4.8f };
                outer_arc.sweepDirection = D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE;
                outer_arc.arcSize = D2D1_ARC_SIZE_LARGE;
                sink->AddArc(outer_arc);
                D2D1_ARC_SEGMENT inner_arc = {};
                inner_arc.point = MakePt(cx + 0.6f, cy - 4.7f);
                inner_arc.size = { 3.7f, 3.7f };
                inner_arc.sweepDirection = D2D1_SWEEP_DIRECTION_CLOCKWISE;
                inner_arc.arcSize = D2D1_ARC_SIZE_SMALL;
                sink->AddArc(inner_arc);
                sink->EndFigure(D2D1_FIGURE_END_CLOSED);
                sink->Close();
                rt->FillGeometry(moon.Get(), b);
            }
        }
        rt->FillEllipse(MakeEllipse(cx + 3.2f, cy - 2.3f, 0.85f, 0.85f), b);
        rt->SetTransform(prev_xf);
    }
}

void ThemeSelector::Layout(D2D1_RECT_F bounds) {
    track = bounds;
    const float w = (bounds.right - bounds.left - 4) / 3;
    for (int i = 0; i < 3; ++i) {
        const float x = bounds.left + 2 + w * i;
        segments[i] = MakeRect(x, bounds.top + 2, x + w, bounds.bottom - 2);
    }
}

int ThemeSelector::Hit(float x, float y) const {
    for (int i = 0; i < 3; ++i)
        if (PtInS(segments[i], x, y)) return i;
    return -1;
}

void ThemeSelector::Draw(ID2D1RenderTarget *rt, ID2D1SolidColorBrush *brush, ID2D1Factory *factory,
                         ID2D1StrokeStyle *stroke, IDWriteFactory *write, IDWriteTextFormat *font,
                         float tb, int hover, int focus, bool mixed) const {
    const auto pal = LerpThemePalette(GetThemePalette(false), GetThemePalette(true), tb);
    const auto accent = LerpColorS(HexColor(0x28B857, 1), HexColor(0x30D158, 1), tb);
    const auto row_hov = LerpColorS(MakeColor(0, 0, 0, .045f), MakeColor(1, 1, 1, .075f), tb);
    D2D1_COLOR_F track_bg = LerpColorS(MakeColor(0, 0, 0, 0.055f), MakeColor(1, 1, 1, 0.068f), tb);
    D2D1_COLOR_F track_bd = LerpColorS(MakeColor(0, 0, 0, 0.045f), MakeColor(1, 1, 1, 0.080f), tb);
    brush->SetColor(track_bg);
    rt->FillRoundedRectangle(MakeRoundedRect(track, 8.0f, 8.0f), brush);
    brush->SetColor(track_bd);
    rt->DrawRoundedRectangle(
        MakeRoundedRect(MakeRect(track.left + 0.5f, track.top + 0.5f, track.right - 0.5f, track.bottom - 0.5f), 7.5f, 7.5f),
        brush, 1.0f
    );

    /* Hovered segment subtle backdrop */
    for (int i = 0; i < 3; ++i) {
        float act = mixed ? 0.f : ClampF(1.0f - fabsf(pos - static_cast<float>(i)), 0.0f, 1.0f);
        if (hover == i && act < 0.35f) {
            brush->SetColor(row_hov);
            rt->FillRoundedRectangle(MakeRoundedRect(segments[i], 6.5f, 6.5f), brush);
        }
    }

    /* Sliding pill thumb with tactile press squeeze */
    float seg_w = segments[0].right - segments[0].left;
    float thumb_l = LerpF(segments[0].left, segments[2].left, ClampF(pos * 0.5f, 0.0f, 1.0f));
    float press_d = ClampF(press, 0.0f, 1.0f) * 1.0f;
    D2D1_RECT_F thumb_rc = MakeRect(
        thumb_l + press_d,
        segments[0].top + press_d * 0.6f,
        thumb_l + seg_w - press_d,
        segments[0].bottom - press_d * 0.6f
    );
    if (!mixed) {
        if (tb < 0.99f) {
            brush->SetColor(MakeColor(0, 0, 0, 0.075f * (1.0f - tb)));
            rt->FillRoundedRectangle(MakeRoundedRect(MakeRect(thumb_rc.left, thumb_rc.top + 1.0f, thumb_rc.right, thumb_rc.bottom + 1.0f), 6.5f, 6.5f), brush);
        }
        brush->SetColor(LerpColorS(HexColor(0xFFFFFF, 0.99f), MakeColor(1, 1, 1, 0.155f), tb));
        rt->FillRoundedRectangle(MakeRoundedRect(thumb_rc, 6.5f, 6.5f), brush);
        brush->SetColor(LerpColorS(MakeColor(0, 0, 0, 0.06f), MakeColor(1, 1, 1, 0.14f), tb));
        rt->DrawRoundedRectangle(
            MakeRoundedRect(MakeRect(thumb_rc.left + 0.5f, thumb_rc.top + 0.5f, thumb_rc.right - 0.5f, thumb_rc.bottom - 0.5f), 6.0f, 6.0f),
            brush, 1.0f
        );
    }
    if (focus >= 0 && focus < 3) {
        const D2D1_RECT_F &fr = segments[focus];
        brush->SetColor(MakeColor(accent.r, accent.g, accent.b, 0.85f));
        rt->DrawRoundedRectangle(MakeRoundedRect(fr, 6.5f, 6.5f), brush, 1.2f);
    }

    static const StrId kThemeLabels[3] = { STR_THEME_AUTO, STR_THEME_LIGHT, STR_THEME_DARK };
    for (int i = 0; i < 3; ++i) {
        const D2D1_RECT_F &sr = segments[i];
        float act = mixed ? 0.f : ClampF(1.0f - fabsf(pos - static_cast<float>(i)), 0.0f, 1.0f);
        bool hov = (hover == i);
        D2D1_COLOR_F ink = LerpColorS(hov ? pal.text_primary : pal.text_secondary, pal.text_primary, act);
        D2D1_COLOR_F glyph_col = LerpColorS(ink, accent, act * 0.42f);

        const wchar_t *txt = Tr(kThemeLabels[i]);
        UINT32 tlen = static_cast<UINT32>(wcslen(txt));
        float text_w = 24.0f;
        ComPtr<IDWriteTextLayout> tlay;
        if (write && SUCCEEDED(write->CreateTextLayout(txt, tlen, font, (sr.right - sr.left) - 18.0f, sr.bottom - sr.top, tlay.Put()))) {
            DWRITE_TEXT_METRICS tm = {};
            if (SUCCEEDED(tlay->GetMetrics(&tm))) {
                text_w = tm.widthIncludingTrailingWhitespace;
            }
            tlay->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
        }
        float glyph_w = 10.0f;
        float gap = 4.0f;
        float total_w = glyph_w + gap + text_w;
        float scx = (sr.left + sr.right) * 0.5f;
        float scy = (sr.top + sr.bottom) * 0.5f;
        float start_x = scx - total_w * 0.5f;
        if (start_x < sr.left + 4.0f) start_x = sr.left + 4.0f;

        brush->SetColor(glyph_col);
        DrawThemeSegGlyph(factory, rt, brush, stroke, i, start_x + 5.0f, scy, tb);

        brush->SetColor(ink);
        if (tlay) {
            rt->DrawTextLayout(MakePt(start_x + glyph_w + gap, sr.top), tlay.Get(), brush, D2D1_DRAW_TEXT_OPTIONS_CLIP);
        } else {
            rt->DrawText(txt, tlen, font, MakeRect(start_x + glyph_w + gap, sr.top, sr.right - 2.0f, sr.bottom), brush, D2D1_DRAW_TEXT_OPTIONS_CLIP);
        }
    }
}

static void RenderSettingsToDC(SettingsState &s, HDC target_dc) {
    if (!target_dc || !s.hwnd || !EnsureSettingsResources(s)) return;

    RECT crc = {};
    GetClientRect(s.hwnd, &crc);
    int pw = crc.right - crc.left;
    int ph = crc.bottom - crc.top;
    if (pw < 2 || ph < 2) return;

    HDC mem_dc = CreateCompatibleDC(target_dc);
    HBITMAP bmp = CreateCompatibleBitmap(target_dc, pw, ph);
    if (!mem_dc || !bmp) {
        if (bmp) DeleteObject(bmp);
        if (mem_dc) DeleteDC(mem_dc);
        return;
    }
    HGDIOBJ old_bmp = SelectObject(mem_dc, bmp);

    const UiState &st = GetState();
    float tb = ClampF(s.theme_blend, 0.0f, 1.0f);
    ThemePalette pal = LerpThemePalette(GetThemePalette(false), GetThemePalette(true), tb);
    ID2D1DCRenderTarget *rt = s.rt.Get();

    if (SUCCEEDED(rt->BindDC(mem_dc, &crc))) {
        rt->BeginDraw();
        rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        ApplyCrispTextRenderingParams(s.dwrite.Get(), rt);

        D2D1_COLOR_F bg_col   = LerpColorS(HexColor(0xF3F4F7, 1.0f), HexColor(0x1C1C20, 1.0f), tb);
        D2D1_COLOR_F card_col = LerpColorS(HexColor(0xFFFFFF, 1.0f), MakeColor(1, 1, 1, 0.055f), tb);
        D2D1_COLOR_F card_bd  = LerpColorS(MakeColor(0, 0, 0, 0.068f), MakeColor(1, 1, 1, 0.095f), tb);
        D2D1_COLOR_F row_hov  = LerpColorS(MakeColor(0, 0, 0, 0.045f), MakeColor(1, 1, 1, 0.075f), tb);
        D2D1_COLOR_F div_col  = LerpColorS(MakeColor(0, 0, 0, 0.065f), MakeColor(1, 1, 1, 0.085f), tb);
        D2D1_COLOR_F accent   = LerpColorS(HexColor(0x28B857, 1.0f), HexColor(0x30D158, 1.0f), tb);

        rt->Clear(bg_col);

        ComPtr<ID2D1SolidColorBrush> b;
        rt->CreateSolidColorBrush(pal.text_primary, b.Put());
        if (b) {
            /* Outer window border & subtle top specular */
            b->SetColor(LerpColorS(MakeColor(0, 0, 0, 0.085f), MakeColor(1, 1, 1, 0.11f), tb));
            rt->DrawRoundedRectangle(
                MakeRoundedRect(MakeRect(0.5f, 0.5f, s.logical_w - 0.5f, s.logical_h - 0.5f), 7.5f, 7.5f),
                b.Get(), 1.0f
            );
            b->SetColor(LerpColorS(MakeColor(1, 1, 1, 0.90f), MakeColor(1, 1, 1, 0.055f), tb));
            rt->DrawLine(MakePt(10.0f, 1.5f), MakePt(s.logical_w - 10.0f, 1.5f), b.Get(), 1.0f);

            /* Header title + horizontal sliders icon */
            float hcy = (s.rc_header.top + s.rc_header.bottom) * 0.5f;
            b->SetColor(accent);
            DrawSettingsSlidersGlyph(rt, b.Get(), s.round_stroke.Get(), 22.0f, hcy + 1.0f, 5.8f);
            b->SetColor(pal.text_primary);
            const wchar_t *hdr_txt = Tr(s.id[0] ? STR_DEVICE_SETTINGS : STR_GLOBAL_SETTINGS);
            rt->DrawText(hdr_txt, static_cast<UINT32>(wcslen(hdr_txt)), s.fmt_title.Get(),
                         MakeRect(34.0f, s.rc_header.top + 4.0f, s.rc_close.left - 8.0f, s.rc_header.bottom - 2.0f), b.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);

            /* Top-right close 'X' button */
            {
                float ccx = (s.rc_close.left + s.rc_close.right) * 0.5f;
                float ccy = (s.rc_close.top + s.rc_close.bottom) * 0.5f;
                if (s.close_ht > 0.004f) {
                    D2D1_COLOR_F c_hov = LerpColorS(MakeColor(0, 0, 0, 0.060f), MakeColor(1, 1, 1, 0.095f), tb);
                    c_hov.a *= s.close_ht;
                    b->SetColor(c_hov);
                    rt->FillEllipse(MakeEllipse(ccx, ccy, 12.0f, 12.0f), b.Get());
                }
                D2D1_COLOR_F base_ink = LerpColorS(HexColor(0x6E6E78, 0.85f), HexColor(0x9898A2, 0.85f), tb);
                D2D1_COLOR_F hov_ink  = LerpColorS(HexColor(0x1C1C1E, 1.0f),  HexColor(0xF5F5F7, 1.0f), tb);
                b->SetColor(LerpColorS(base_ink, hov_ink, s.close_ht));
                float d = 4.1f;
                rt->DrawLine(MakePt(ccx - d, ccy - d), MakePt(ccx + d, ccy + d), b.Get(), 1.35f, s.round_stroke.Get());
                rt->DrawLine(MakePt(ccx + d, ccy - d), MakePt(ccx - d, ccy + d), b.Get(), 1.35f, s.round_stroke.Get());
            }

            if (!s.id[0]) {
                /* Section 1: General Card */
                b->SetColor(pal.text_secondary);
                const wchar_t *sec1 = Tr(STR_SETTINGS_GENERAL);
                rt->DrawText(sec1, static_cast<UINT32>(wcslen(sec1)), s.fmt_sec.Get(),
                             MakeRect(18.0f, s.rc_header.bottom, s.logical_w - 18.0f, s.rc_gen_card.top - 2.0f), b.Get());

            }
            auto draw_card = [&](const D2D1_RECT_F &rc) {
                if (tb < 0.99f) {
                    D2D1_RECT_F sh = MakeRect(rc.left, rc.top + 1.0f, rc.right, rc.bottom + 1.0f);
                    b->SetColor(MakeColor(0, 0, 0, 0.032f * (1.0f - tb)));
                    rt->FillRoundedRectangle(MakeRoundedRect(sh, 10.0f, 10.0f), b.Get());
                }
                b->SetColor(card_col);
                rt->FillRoundedRectangle(MakeRoundedRect(rc, 10.0f, 10.0f), b.Get());
                b->SetColor(card_bd);
                rt->DrawRoundedRectangle(
                    MakeRoundedRect(MakeRect(rc.left + 0.5f, rc.top + 0.5f, rc.right - 0.5f, rc.bottom - 0.5f), 9.5f, 9.5f),
                    b.Get(), 1.0f
                );
            };
            draw_card(s.rc_gen_card);

            /* Theme Switcher Row (Auto / Light / Dark) with silky sliding pill thumb & color crossfade */
            if (!s.id[0]) {
                const bool custom_theme = HasCustomField(DISP_THEME);
                if (custom_theme) {
                    const auto *status = Tr(STR_PER_DEVICE);
                    b->SetColor(pal.text_secondary);
                    rt->DrawText(status, static_cast<UINT32>(wcslen(status)), s.fmt_pill.Get(),
                                 MakeRect(s.logical_w - 108, s.rc_theme_row.top, s.theme.track.right, s.theme.track.top), b.Get());
                }
                const wchar_t *th_lbl = Tr(STR_THEME_MODE);
                b->SetColor(pal.text_primary);
                rt->DrawText(th_lbl, static_cast<UINT32>(wcslen(th_lbl)), s.fmt_item.Get(),
                             MakeRect(s.rc_theme_row.left + 10.0f, s.rc_theme_row.top + 1.0f, custom_theme ? s.logical_w - 108 : s.theme.track.right, s.theme.track.top - 1.0f), b.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);

                s.theme.Draw(rt, b.Get(), s.d2d_factory.Get(), s.round_stroke.Get(), s.dwrite.Get(),
                             s.fmt_sub.Get(), tb, s.hover_zone - SET_HIT_THEME_AUTO,
                             s.keyboard_focus ? s.focused_hit - SET_HIT_THEME_AUTO : -1, custom_theme);
                float top_div = (s.rc_theme_row.bottom + s.rc_nebula.top) * 0.5f;
                b->SetColor(div_col);
                rt->DrawLine(MakePt(s.rc_gen_card.left + 12.0f, top_div), MakePt(s.rc_gen_card.right - 12.0f, top_div), b.Get(), 1.0f);
            }

            auto draw_switch_row = [&](const D2D1_RECT_F &r, int hit, const wchar_t *title, const wchar_t *desc, float pos) {
                if (s.hover_zone == hit) {
                    b->SetColor(row_hov);
                    rt->FillRoundedRectangle(MakeRoundedRect(r, 7.5f, 7.5f), b.Get());
                }
                if (!desc) {
                    b->SetColor(pal.text_primary);
                    rt->DrawText(title, static_cast<UINT32>(wcslen(title)), s.fmt_item.Get(),
                                 MakeRect(r.left + 8, r.top, hit == SET_HIT_ALERT ? s.rc_step.left - 5 : r.right - 48, r.bottom), b.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
                    if (s.keyboard_focus && s.focused_hit == hit) {
                        b->SetColor(accent);
                        rt->DrawRoundedRectangle(MakeRoundedRect(r, 7, 7), b.Get(), 1);
                    }
                } else {
                    float title_t = ((r.bottom - r.top) >= 44.0f) ? (r.top + 6.0f) : (r.top + 3.0f);
                    float desc_t  = ((r.bottom - r.top) >= 44.0f) ? (r.top + 24.0f) : (r.top + 20.0f);
                    b->SetColor(pal.text_primary);
                    rt->DrawText(title, static_cast<UINT32>(wcslen(title)), s.fmt_item.Get(),
                                 MakeRect(r.left + 10.0f, title_t, r.right - 50.0f, title_t + 19.0f), b.Get());
                    b->SetColor(pal.text_muted);
                    rt->DrawText(desc, static_cast<UINT32>(wcslen(desc)), s.fmt_sub.Get(),
                                 MakeRect(r.left + 10.0f, desc_t, r.right - 50.0f, r.bottom - 2.0f), b.Get());

                }
                float ap = ClampF(pos, 0.0f, 1.0f);
                float sw_w = 34.0f, sw_h = 19.0f;
                float sw_r = r.right - 10.0f;
                float sw_l = sw_r - sw_w;
                float sw_cy = (r.top + r.bottom) * 0.5f;
                D2D1_RECT_F sw_rc = MakeRect(sw_l, sw_cy - sw_h * 0.5f, sw_r, sw_cy + sw_h * 0.5f);
                D2D1_COLOR_F off_col = LerpColorS(MakeColor(0, 0, 0, 0.16f), MakeColor(1, 1, 1, 0.18f), tb);
                b->SetColor(LerpColorS(off_col, accent, ap));
                rt->FillRoundedRectangle(MakeRoundedRect(sw_rc, sw_h * 0.5f, sw_h * 0.5f), b.Get());

                float knob_r = 7.2f;
                float knob_cx = LerpF(sw_l + knob_r + 2.3f, sw_r - knob_r - 2.3f, ap);
                b->SetColor(HexColor(0xFFFFFF, 0.99f));
                rt->FillEllipse(MakeEllipse(knob_cx, sw_cy, knob_r, knob_r), b.Get());
            };

            if (s.id[0]) {
                draw_switch_row(s.rc_alert, SET_HIT_ALERT, Tr(STR_LOW_BAT_ALERT), nullptr, s.alert_pos);
                const bool enabled = IsDeviceAlertEnabled(st, s.id);
                const int pct = GetDeviceAlertThreshold(st, s.id);
                const auto &step = s.rc_step;
                b->SetColor(LerpColorS(MakeColor(0, 0, 0, .055f), MakeColor(1, 1, 1, .08f), tb));
                rt->FillRoundedRectangle(MakeRoundedRect(step, 6, 6), b.Get());
                auto step_label = [&](const D2D1_RECT_F &r, const wchar_t *text, int hit, bool available) {
                    if (hit && available && s.hover_zone == hit) {
                        b->SetColor(row_hov);
                        rt->FillRoundedRectangle(MakeRoundedRect(r, 5, 5), b.Get());
                    }
                    b->SetColor(available ? pal.text_primary : pal.text_muted);
                    rt->DrawText(text, static_cast<UINT32>(wcslen(text)), s.fmt_pill.Get(), r, b.Get());
                };
                wchar_t value[8] = {};
                _snwprintf(value, 7, L"%d%%", pct);
                step_label(s.rc_minus, L"\u2212", SET_HIT_ALERT_MINUS, enabled && pct > 5);
                step_label(step, value, SET_HIT_NONE, enabled);
                step_label(s.rc_plus, L"+", SET_HIT_ALERT_PLUS, enabled && pct < 30);
                if (s.nebula_pos > 0) {
                    b->SetColor(div_col);
                    const float line = s.rc_nebula.top - 3;
                    rt->DrawLine(MakePt(26, line), MakePt(s.logical_w - 26, line), b.Get(), 1);
                }
            } else {
                draw_switch_row(s.rc_autostart, SET_HIT_AUTOSTART, Tr(STR_AUTOSTART), Tr(STR_AUTOSTART_DESC), s.auto_pos);
                float mid_y = (s.rc_autostart.bottom + s.rc_auto_update.top) * 0.5f;
                b->SetColor(div_col);
                rt->DrawLine(MakePt(s.rc_gen_card.left + 12.0f, mid_y), MakePt(s.rc_gen_card.right - 12.0f, mid_y), b.Get(), 1.0f);
                draw_switch_row(s.rc_auto_update, SET_HIT_AUTO_UPDATE, Tr(STR_AUTO_UPDATE), Tr(STR_AUTO_UPDATE_DESC), s.upd_pos);

            }
            auto draw_dropdown_row = [&](const D2D1_RECT_F &r, int hit, const wchar_t *title, const wchar_t *value) {
                bool is_open = (s.open_dropdown_hit == hit);
                bool is_focused = s.keyboard_focus && s.focused_hit == hit;
                if (is_open || s.hover_zone == hit) {
                    b->SetColor(row_hov);
                    rt->FillRoundedRectangle(MakeRoundedRect(r, 7.5f, 7.5f), b.Get());
                }
                if (is_focused) {
                    b->SetColor(accent);
                    rt->DrawRoundedRectangle(MakeRoundedRect(r, 7.5f, 7.5f), b.Get(), 1);
                }
                // Centre the two text rows together around the chevron.
                const float dd_mid = (r.top + r.bottom) * 0.5f;
                const float dd_title_t = dd_mid - 19.0f;
                const float dd_val_t = dd_mid - 1.0f;
                b->SetColor(pal.text_primary);
                rt->DrawText(title, static_cast<UINT32>(wcslen(title)), s.fmt_item.Get(),
                             MakeRect(r.left + 10.0f, dd_title_t, r.right - 28.0f, dd_title_t + 19.0f), b.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
                b->SetColor(pal.text_muted);
                rt->DrawText(value, static_cast<UINT32>(wcslen(value)), s.fmt_sub.Get(),
                             MakeRect(r.left + 10.0f, dd_val_t, r.right - 28.0f, dd_val_t + 18.0f), b.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
                float arrow_x = r.right - 16.0f;
                float arrow_y = (r.top + r.bottom) * 0.5f;
                float dir = is_open ? -1.0f : 1.0f;
                b->SetColor(pal.text_muted);
                rt->DrawLine(MakePt(arrow_x - 3.8f, arrow_y - 1.8f * dir), MakePt(arrow_x, arrow_y + 2.0f * dir), b.Get(), 1.35f, s.round_stroke.Get());
                rt->DrawLine(MakePt(arrow_x, arrow_y + 2.0f * dir), MakePt(arrow_x + 3.8f, arrow_y - 1.8f * dir), b.Get(), 1.35f, s.round_stroke.Get());
            };

            if (s.nebula_pos > 0) {
                float bottom = s.rc_autostart.top - 2;
                rt->PushAxisAlignedClip(MakeRect(18, s.rc_nebula.top - 3, s.logical_w - 18, bottom),
                                        D2D1_ANTIALIAS_MODE_ALIASED);
                draw_dropdown_row(s.rc_nebula, SET_HIT_NEBULA, Tr(STR_NEBULA_INK),
                                  Tr(!s.id[0] && HasCustomField(DISP_INK) ? STR_PER_DEVICE :
                                     s.prefs.nebula_white ? STR_WHITE : STR_FOLLOW_THEME));
                rt->PopAxisAlignedClip();
                b->SetColor(div_col);
                if (!s.id[0]) rt->DrawLine(MakePt(26, bottom), MakePt(s.logical_w - 26, bottom), b.Get(), 1);
            }
            draw_card(s.rc_display_card);
            const auto &track = s.rc_mode_track;
            const float segment = (track.right - track.left - 4) / 3;
            const auto *label = Tr(STR_TASKBAR_BATTERY);
            b->SetColor(pal.text_primary);
            rt->DrawText(label, static_cast<UINT32>(wcslen(label)), s.fmt_item.Get(),
                         MakeRect(22, s.rc_display_mode.top, track.right, track.top), b.Get());
            b->SetColor(LerpColorS(MakeColor(0,0,0,0.055f), MakeColor(1,1,1,0.068f), tb));
            rt->FillRoundedRectangle(MakeRoundedRect(track, 8, 8), b.Get());
            auto segment_rect = [&](float i) {
                float x = track.left + 2 + segment * i;
                return MakeRect(x, track.top + 2, x + segment, track.bottom - 2);
            };
            auto thumb_rc = MakeRoundedRect(segment_rect(s.mode_pos), 6, 6);
            b->SetColor(LerpColorS(HexColor(0xFFFFFF), MakeColor(1,1,1,0.16f), tb));
            rt->FillRoundedRectangle(thumb_rc, b.Get());
            b->SetColor(s.keyboard_focus && s.focused_hit == SET_HIT_DISPLAY_MODE ? accent : card_bd);
            rt->DrawRoundedRectangle(thumb_rc, b.Get(), 1);
            const StrId modes[] = {STR_MODE_TRAY, STR_MODE_BAR, STR_MODE_BOTH};
            for (int i = 0; i < 3; ++i) {
                const auto *name = Tr(modes[i]);
                b->SetColor(LerpColorS(pal.text_primary, pal.text_secondary, fabsf(s.mode_pos - i)));
                rt->DrawText(name, static_cast<UINT32>(wcslen(name)), s.fmt_pill.Get(),
                             segment_rect(static_cast<float>(i)), b.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
            }

            if (!s.id[0])
                draw_switch_row(s.rc_sleep, SET_HIT_HIDE_SLEEPING, Tr(STR_HIDE_SLEEPING_CAPSULES), nullptr, s.sleep_pos);
            if (s.expanded > 0) {
                auto line = [&](float y) {
                    b->SetColor(div_col);
                    rt->DrawLine(MakePt(34, y), MakePt(s.logical_w - 34, y), b.Get(), 1);
                };
                rt->PushAxisAlignedClip(s.rc_details, D2D1_ANTIALIAS_MODE_ALIASED);
                b->SetColor(LerpColorS(MakeColor(0,0,0,0.032f), MakeColor(1,1,1,0.05f), tb));
                rt->FillRoundedRectangle(MakeRoundedRect(s.rc_details, 9, 9), b.Get());
                wchar_t monitor_name[64] = {};
                FormatDisplayName(s.prefs.taskbar_display[0] ? s.prefs.taskbar_display : L"1", monitor_name);
                draw_dropdown_row(s.rc_taskbar_monitor, SET_HIT_TASKBAR_MONITOR, Tr(STR_TASKBAR_MONITOR), monitor_name);
                line(s.rc_anchor.top - 3);
                draw_dropdown_row(s.rc_anchor, SET_HIT_ANCHOR, Tr(STR_CAPSULE_ANCHOR),
                                  Tr(kAnchorNames[s.prefs.capsule_anchor]));
                auto draw_slider = [&](const D2D1_RECT_F &r, int hit, float left, float fraction, const wchar_t *text) {
                    rt->PushAxisAlignedClip(r, D2D1_ANTIALIAS_MODE_ALIASED);
                    if (s.keyboard_focus && s.focused_hit == hit) {
                        b->SetColor(accent);
                        rt->DrawRoundedRectangle(MakeRoundedRect(r, 7, 7), b.Get(), 1);
                    }
                    const float right = SliderRight(s);
                    const float cy = (r.top + r.bottom) * 0.5f;
                    const float thumb = LerpF(left, right, fraction);
                    b->SetColor(LerpColorS(MakeColor(0, 0, 0, 0.16f), MakeColor(1, 1, 1, 0.2f), tb));
                    rt->DrawLine(MakePt(left, cy), MakePt(right, cy), b.Get(), 4.0f, s.round_stroke.Get());
                    b->SetColor(accent);
                    rt->DrawLine(MakePt(left, cy), MakePt(thumb, cy), b.Get(), 4.0f, s.round_stroke.Get());
                    const bool dragging = hit == SET_HIT_CAPSULE_SLIDER ? s.drag_position >= 0 :
                        s.drag_hit == hit;
                    const float radius = dragging || s.hover_zone == hit ? 7 : 6;
                    rt->FillEllipse(MakeEllipse(thumb, cy, radius, radius), b.Get());
                    b->SetColor(HexColor(0xFFFFFF, 1.0f));
                    rt->DrawEllipse(MakeEllipse(thumb, cy, radius, radius), b.Get(), 1.25f);
                    b->SetColor(pal.text_primary);
                    rt->DrawText(text, static_cast<UINT32>(wcslen(text)), s.fmt_sub.Get(),
                                 MakeRect(right + 10, r.top, r.right, r.bottom), b.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
                    rt->PopAxisAlignedClip();
                };
                wchar_t text[12] = {};
                auto option = [&](const D2D1_RECT_F &r, int hit, const wchar_t *caption) {
                    const int value = s.drag_hit == hit ? s.drag_value : OptionValue(s.prefs, hit);
                    b->SetColor(pal.text_secondary);
                    rt->DrawText(caption, static_cast<UINT32>(wcslen(caption)), s.fmt_sub.Get(),
                                 MakeRect(r.left + 2, r.top, OptionLeft(s) - 5, r.bottom), b.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
                    _snwprintf(text, ARRAYSIZE(text) - 1, hit == SET_HIT_GAP ? L"%d px" : L"%d%%", value);
                    const int lo = OptionMin(hit);
                    draw_slider(r, hit, OptionLeft(s), static_cast<float>(value - lo) / (OptionMax(hit) - lo), text);
                };
                line(s.rc_numbers.top - 3);
                draw_switch_row(s.rc_numbers, SET_HIT_NUMBERS, Tr(STR_CAPSULE_NUMBERS), nullptr, s.numbers_pos);
                if (s.numbers_pos > 0) {
                    auto clip = s.rc_details;
                    clip.bottom = s.rc_background.top - 3;
                    rt->PushAxisAlignedClip(clip, D2D1_ANTIALIAS_MODE_ALIASED);
                    line(s.rc_bold.top - 3);
                    draw_switch_row(s.rc_bold, SET_HIT_BOLD, Tr(STR_CAPSULE_BOLD), nullptr, s.bold_pos);
                    option(s.rc_gap, SET_HIT_GAP, Tr(STR_CAPSULE_GAP));
                    rt->PopAxisAlignedClip();
                }
                line(s.rc_background.top - 3);
                draw_switch_row(s.rc_background, SET_HIT_BACKGROUND, Tr(STR_CAPSULE_BG), nullptr, s.background_pos);

                if (s.fixed_pos > 0) {
                    const auto travel = GetTaskbarTravel(s.drag_position >= 0 ? s.drag_position : s.prefs.capsule_position, s.id);
                    const float fraction = travel.last ? static_cast<float>(travel.index) / travel.last : 0;
                    if (!travel.last) wcscpy(text, L"—");
                    else if (travel.index == travel.last) wcscpy(text, L"100%");
                    else if (!travel.index) wcscpy(text, L"0%");
                    else _snwprintf(text, ARRAYSIZE(text) - 1, L"%.1f%%", fraction * 100);
                    draw_slider(s.rc_slider, SET_HIT_CAPSULE_SLIDER, SliderLeft(s), fraction, text);
                }
                if (s.background_pos > 0) {
                    option(s.rc_radius, SET_HIT_RADIUS, Tr(STR_CAPSULE_RADIUS));
                    option(s.rc_transparency, SET_HIT_TRANSPARENCY, Tr(STR_TRANSPARENCY));
                }
                rt->PopAxisAlignedClip();
            }
            const float poll_divider = s.rc_poll_interval.top - 4;
            b->SetColor(div_col);
            rt->DrawLine(MakePt(s.rc_display_card.left + 12, poll_divider),
                         MakePt(s.rc_display_card.right - 12, poll_divider), b.Get(), 1);
            wchar_t poll_interval[40] = {};
            _snwprintf(poll_interval, ARRAYSIZE(poll_interval) - 1,
                       Tr(STR_POLL_INTERVAL_FMT), s.prefs.poll_interval_seconds);
            draw_dropdown_row(s.rc_poll_interval, SET_HIT_POLL_INTERVAL, Tr(STR_POLL_INTERVAL),
                              !s.id[0] && HasCustomField(DISP_POLL) ? Tr(STR_PER_DEVICE) : poll_interval);
            if (s.query_mode >= 0) {
                const float y = s.rc_query_mode.top - 4;
                rt->DrawLine(MakePt(s.rc_display_card.left + 12, y),
                             MakePt(s.rc_display_card.right - 12, y), b.Get(), 1);
                draw_dropdown_row(s.rc_query_mode, SET_HIT_QUERY_MODE, Tr(STR_QUERY_MODE),
                                  QueryModeLabel(s.query_mode));
            }
            if (!s.id[0]) {
                for (int i = 0; i < RowCount; ++i) {
                    const auto &row = s.rows[i];
                    const int entry = SET_HIT_LANGUAGE + i;
                    const float hot = s.open_dropdown_hit == entry ? 1.f : s.row_hover[i];
                    draw_card(row);
                    if (s.hover_zone == entry || s.open_dropdown_hit == entry) {
                        b->SetColor(row_hov);
                        rt->FillRoundedRectangle(MakeRoundedRect(row, 10, 10), b.Get());
                    }
                    if (s.keyboard_focus && s.focused_hit == entry) {
                        b->SetColor(accent);
                        rt->DrawRoundedRectangle(MakeRoundedRect(row, 10, 10), b.Get(), 1);
                    }
                    const float cx = row.left + 18, cy = (row.top + row.bottom)*.5f;
                    auto line = [&](float x, float y, float end_x, float end_y) {
                        rt->DrawLine(MakePt(x,y), MakePt(end_x,end_y), b.Get(), 1.3f, s.round_stroke.Get());
                    };
                    b->SetColor(accent);
                    if (entry == SET_HIT_LANGUAGE) {
                        rt->DrawEllipse(MakeEllipse(cx, cy, 6.5f, 6.5f), b.Get(), 1.25f);
                        rt->DrawEllipse(MakeEllipse(cx, cy, 2.8f, 6.5f), b.Get(), 1.1f);
                        line(cx-6, cy, cx+6, cy);
                    } else if (entry == SET_HIT_AGENT) {
                        DrawAgentGlyph(rt, b.Get(), s.round_stroke.Get(), cx, cy);
                    } else if (entry == SET_HIT_DIAGNOSTICS) {
                        line(cx-7, cy, cx-4, cy);
                        line(cx-4, cy, cx-1.5f, cy-5);
                        line(cx-1.5f, cy-5, cx+1.5f, cy+5);
                        line(cx+1.5f, cy+5, cx+4, cy);
                        line(cx+4, cy, cx+7, cy);
                    } else DrawFeedbackGlyph(rt, b.Get(), s.round_stroke.Get(), cx, cy, 6.6f);
                    b->SetColor(pal.text_primary);
                    const auto *label_text = Tr(SettingsRows[i]);
                    rt->DrawText(label_text, static_cast<UINT32>(wcslen(label_text)), s.fmt_item.Get(),
                                 MakeRect(cx+15, row.top, row.right-28, row.bottom), b.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
                    float ax = row.right - 17;
                    b->SetColor(LerpColorS(pal.text_muted, pal.text_primary, hot));
                    if (entry == SET_HIT_LANGUAGE) {
                        const float dy = s.open_dropdown_hit == entry ? 2.f : -2.f;
                        line(ax-4, cy+dy, ax, cy-dy);
                        line(ax, cy-dy, ax+4, cy+dy);
                    } else {
                        ax += hot * 2;
                        line(ax-2, cy-3.5f, ax+1.5f, cy);
                        line(ax+1.5f, cy, ax-2, cy+3.5f);
                    }
                }
            }
        }

        HRESULT hr = rt->EndDraw();
        if (hr == D2DERR_RECREATE_TARGET) {
            s.rt.Reset();
        }
    }

    BitBlt(target_dc, 0, 0, pw, ph, mem_dc, 0, 0, SRCCOPY);
    SelectObject(mem_dc, old_bmp);
    DeleteObject(bmp);
    DeleteDC(mem_dc);
}

static void StopSettingsAnim(SettingsState &s) {
    if (s.anim_active && s.hwnd) {
        KillTimer(s.hwnd, TIMER_SETTINGS_ANIM);
        s.anim_active = false;
    }
    if (s.anim_period_active) {
        timeEndPeriod(1);
        s.anim_period_active = false;
    }
}

static void StartSettingsAnim(SettingsState &s) {
    if (!s.hwnd || s.anim_active) return;
    QueryPerformanceCounter(&s.qpc_last);
    if (!SetTimer(s.hwnd, TIMER_SETTINGS_ANIM, 8, nullptr)) return;
    s.anim_period_active = timeBeginPeriod(1) == TIMERR_NOERROR;
    s.anim_active = true;
}

static void StepSettingsAnim(SettingsState &s) {
    LARGE_INTEGER now = {};
    QueryPerformanceCounter(&now);
    float dt = (s.qpc_freq.QuadPart > 0)
        ? static_cast<float>(now.QuadPart - s.qpc_last.QuadPart) / static_cast<float>(s.qpc_freq.QuadPart)
        : 0.016f;
    s.qpc_last = now;
    dt = ClampF(dt, 0.001f, 0.050f);

    float k_fast = 1.0f - expf(-dt * 25.0f);
    float k_seg  = 1.0f - expf(-dt * 18.0f);
    float k_col  = 1.0f - expf(-dt * 13.0f);
    bool active = false;
    if (!ClientAnimationsEnabled()) k_fast = k_seg = k_col = 1.f;

    auto step_val = [&](float &pos, float target, float k, float eps) {
        if (fabsf(pos - target) > eps) {
            pos = LerpF(pos, target, k);
            active = true;
        } else {
            pos = target;
        }
    };
    const float ink_target = s.prefs.nebula_white ? 1.f : 0.f;
    step_val(s.ink_pos, ink_target, k_fast, 0.004f);
    PreviewNebulaInk(s.id, s.ink_pos == ink_target ? -1.f : s.ink_pos);
    if (s.id[0]) step_val(s.alert_pos, IsDeviceAlertEnabled(GetState(), s.id) ? 1.f : 0.f, k_fast, .004f);
    step_val(s.auto_pos, s.auto_target, k_fast, 0.004f);
    step_val(s.sleep_pos, GetState().hide_sleeping_capsules ? 1.f : 0.f, k_fast, 0.004f);
    step_val(s.upd_pos, s.upd_target, k_fast, 0.004f);
    step_val(s.mode_pos, static_cast<float>(s.prefs.display_mode), k_seg, 0.002f);
    // Interpolate from the current geometry, including reversals mid-transition.
    auto resize = [&](SettingsState::Transition &t, float &v, bool open) {
        const float goal = open ? 1.f : 0.f;
        if (goal != t.to) t = {v, goal, 0.f};
        if (v == goal) return;
        t.elapsed += dt;
        const float x = k_seg == 1.f ? 1.f : ClampF(t.elapsed / .205f, 0.f, 1.f);
        v = x >= 1.f ? goal : LerpF(t.from, goal, x * x * (3.f - 2.f * x));
        if (x < 1.f) active = true;
    };
    resize(s.details, s.expanded, s.prefs.display_mode != DISPLAY_MODE_TRAY_ONLY);
    resize(s.numbers, s.numbers_pos, s.prefs.capsule_numbers);
    resize(s.background, s.background_pos, s.prefs.capsule_background);
    resize(s.position, s.fixed_pos, s.prefs.capsule_anchor == ANCHOR_CUSTOM);
    resize(s.nebula, s.nebula_pos, UsesNebula(s.id));
    step_val(s.bold_pos, s.prefs.capsule_bold ? 1.f : 0.f, k_fast, 0.004f);
    for (int i = 0; i < RowCount; ++i)
        step_val(s.row_hover[i], s.hover_zone == SET_HIT_LANGUAGE+i ? 1.f : 0.f, k_fast, .004f);
    step_val(s.close_ht, (s.hover_zone == SET_HIT_CLOSE) ? 1.0f : 0.0f, k_fast, 0.004f);
    step_val(s.theme.pos, s.theme.target, k_seg, 0.002f);
    step_val(s.theme_blend, s.theme_blend_target, k_col, 0.002f);
    step_val(s.theme.press, 0.0f, k_fast, 0.004f);

    LayoutSettings(s, s.layout_limit);
    RECT wr = {};
    const int h = static_cast<int>(ceilf(s.logical_h * s.dpi / 96.f));
    if (GetWindowRect(s.hwnd, &wr) && h != wr.bottom - wr.top) {
        MONITORINFO mi = {};
        mi.cbSize = sizeof(mi);
        // Distribute growth between the two edges using a constant ratio.
        // Only clamping after reaching the taskbar would change direction mid-frame.
        LONG top = s.anchor_y - lroundf((h - s.initial_height) * s.anchor_ratio);
        if (GetMonitorInfoW(MonitorFromWindow(s.hwnd, MONITOR_DEFAULTTONEAREST), &mi)) {
            if (top + h > mi.rcWork.bottom) top = mi.rcWork.bottom - h;
            if (top < mi.rcWork.top) top = mi.rcWork.top;
            bool docked = top + h + MulDiv(64, s.dpi, 96) > mi.rcWork.bottom;
            if (!docked && s.docked) {
                SetWindowRgn(s.hwnd, nullptr, FALSE);
                SetPopupCorners(s.hwnd, wr.right - wr.left, h, s.dpi, false);
            }
            s.docked = docked;
        }
        SetWindowPos(s.hwnd, nullptr, wr.left, top, wr.right - wr.left, h,
                     SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS | SWP_NOREDRAW);
        if (s.docked) SetPopupCorners(s.hwnd, wr.right - wr.left, h, s.dpi, true);
    }
    RedrawWindow(s.hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW | RDW_NOERASE);
    if (!active) {
        StopSettingsAnim(s);
    }
}

static int HitTestSettings(const SettingsState &s, float dx, float dy) {
    if (PtInS(s.rc_close, dx, dy)) return SET_HIT_CLOSE;
    if (s.id[0] && PtInS(s.rc_alert, dx, dy)) {
        if (!PtInS(s.rc_step, dx, dy)) return SET_HIT_ALERT;
        if (!IsDeviceAlertEnabled(GetState(), s.id)) return SET_HIT_NONE;
        if (PtInS(s.rc_minus, dx, dy)) return SET_HIT_ALERT_MINUS;
        if (PtInS(s.rc_plus, dx, dy)) return SET_HIT_ALERT_PLUS;
        return SET_HIT_NONE;
    }
    if (!s.id[0]) {
        int segment = s.theme.Hit(dx, dy);
        if (segment >= 0) return SET_HIT_THEME_AUTO + segment;
    }
    if (s.nebula_pos > .98f && PtInS(s.rc_nebula, dx, dy)) return SET_HIT_NEBULA;
    if (!s.id[0]) {
        if (PtInS(s.rc_autostart, dx, dy)) return SET_HIT_AUTOSTART;
        if (PtInS(s.rc_sleep, dx, dy)) return SET_HIT_HIDE_SLEEPING;
        if (PtInS(s.rc_auto_update, dx, dy)) return SET_HIT_AUTO_UPDATE;
    }
    if (PtInS(s.rc_mode_track, dx, dy)) return SET_HIT_DISPLAY_MODE;
    if (s.query_mode >= 0 && PtInS(s.rc_query_mode, dx, dy)) return SET_HIT_QUERY_MODE;
    if (PtInS(s.rc_poll_interval, dx, dy)) return SET_HIT_POLL_INTERVAL;
    if (s.prefs.display_mode != DISPLAY_MODE_TRAY_ONLY && PtInS(s.rc_details, dx, dy)) {
        if (PtInS(s.rc_taskbar_monitor, dx, dy)) return SET_HIT_TASKBAR_MONITOR;
        if (PtInS(s.rc_anchor, dx, dy)) return SET_HIT_ANCHOR;
        if (s.prefs.capsule_anchor == ANCHOR_CUSTOM && PtInS(s.rc_slider, dx, dy) && dx <= SliderRight(s) + 8 &&
            GetTaskbarTravel(s.prefs.capsule_position, s.id).last) return SET_HIT_CAPSULE_SLIDER;
        if (PtInS(s.rc_numbers, dx, dy)) return SET_HIT_NUMBERS;
        if (PtInS(s.rc_background, dx, dy)) return SET_HIT_BACKGROUND;
        const bool on_track = dx >= OptionLeft(s) - 8 && dx <= SliderRight(s) + 8;
        if (s.prefs.capsule_background && on_track) {
            if (PtInS(s.rc_transparency, dx, dy)) return SET_HIT_TRANSPARENCY;
            if (PtInS(s.rc_radius, dx, dy)) return SET_HIT_RADIUS;
        }
        if (s.prefs.capsule_numbers && dy < s.rc_background.top - 3) {
            if (PtInS(s.rc_bold, dx, dy)) return SET_HIT_BOLD;
            if (on_track && PtInS(s.rc_gap, dx, dy)) return SET_HIT_GAP;
        }
    }
    if (!s.id[0]) {
        for (int i = 0; i < RowCount; ++i)
            if (PtInS(s.rows[i], dx, dy)) return SET_HIT_LANGUAGE + i;
    }
    return SET_HIT_NONE;
}

static void ChangeDeviceAlert(SettingsState &s, int hit) {
    if (!s.id[0]) return;
    const auto &st = GetState();
    const bool enabled = IsDeviceAlertEnabled(st, s.id);
    const int pct = GetDeviceAlertThreshold(st, s.id);
    if (hit == SET_HIT_ALERT) {
        ActionSetDeviceAlert(s.id, !enabled, pct);
        StartSettingsAnim(s);
    } else if (enabled) {
        const bool minus = hit == SET_HIT_ALERT_MINUS;
        if ((minus && pct <= 5) || (!minus && pct >= 30)) return;
        const int next = minus ? ((pct - 1) / 5) * 5 : (pct / 5 + 1) * 5;
        ActionSetDeviceAlert(s.id, true, next);
        RepaintSettings(s);
    }
}

static void ApplySettingsThemeSelection(SettingsState &s, ThemeMode mode) {
    s.prefs.theme_mode = mode;
    ApplyDisplay(s.id, s.prefs, DISP_THEME);
    s.theme.target = static_cast<float>(mode);
    s.theme_blend_target = DeviceDark(s.id) ? 1.f : 0.f;
    s.theme.press = 1.f;
    if (s.hwnd) {
        BOOL dark_val = DeviceDark(s.id);
        DwmSetWindowAttribute(s.hwnd, 20, &dark_val, sizeof(dark_val));
    }
    StartSettingsAnim(s);
}

static void ChangeMode(SettingsState &s, BatteryDisplayMode mode) {
    s.prefs.display_mode = mode;
    ApplyDisplay(s.id, s.prefs, DISP_MODE);
    s.prefs = DisplayFor(s.id);
}

static void ShowAppearanceDropdown(SettingsState &s, int hit) {
    const bool ink = hit == SET_HIT_NEBULA;
    if (ink ? !UsesNebula(s.id) : s.prefs.display_mode == DISPLAY_MODE_TRAY_ONLY) return;
    static constexpr CapsuleAnchor anchors[] = {
        ANCHOR_AUTO, ANCHOR_FIRST, ANCHOR_BEFORE_APPS, ANCHOR_AFTER_APPS, ANCHOR_LAST, ANCHOR_CUSTOM
    };
    DropdownItem items[ARRAYSIZE(anchors)] = {};
    const int count = ink ? 2 : static_cast<int>(ARRAYSIZE(anchors));
    for (int i = 0; i < count; ++i) {
        const auto label = ink ? (i ? STR_WHITE : STR_FOLLOW_THEME) : kAnchorNames[anchors[i]];
        wcsncpy(items[i].label, Tr(label), ARRAYSIZE(items[i].label) - 1);
        items[i].selected = ink ? (s.id[0] || !HasCustomField(DISP_INK)) && s.prefs.nebula_white == (i != 0) : s.prefs.capsule_anchor == anchors[i];
    }
    s.open_dropdown_hit = hit;
    bool outside = false;
    int choice = ShowSettingsDropdown(s, ink ? s.rc_nebula : s.rc_anchor, items, count, &outside);
    if (outside) { DismissSettings(s); return; }
    if (choice >= 0 && choice < count) {
        if (ink) {
            PreviewNebulaInk(s.id, s.ink_pos);
            s.prefs.nebula_white = choice != 0;
            ApplyDisplay(s.id, s.prefs, DISP_INK);
        }
        else {
            s.prefs.capsule_anchor = anchors[choice];
            ApplyDisplay(s.id, s.prefs, DISP_POSITION);
        }
        StartSettingsAnim(s);
    }
    RepaintSettings(s);
}

static void ToggleCapsuleOption(SettingsState &s, int hit) {
    if (hit == SET_HIT_BACKGROUND) {
        s.prefs.capsule_background = !s.prefs.capsule_background;
        ApplyDisplay(s.id, s.prefs, DISP_BACKGROUND);
    } else if (hit == SET_HIT_NUMBERS) {
        s.prefs.capsule_numbers = !s.prefs.capsule_numbers;
        ApplyDisplay(s.id, s.prefs, DISP_NUMBERS);
    } else {
        s.prefs.capsule_bold = !s.prefs.capsule_bold;
        ApplyDisplay(s.id, s.prefs, DISP_BOLD);
    }
    StartSettingsAnim(s);
}

static void NudgePosition(SettingsState &s, int step, WPARAM key = 0) {
    const auto t = GetTaskbarTravel(s.prefs.capsule_position, s.id);
    if (!t.last) return;
    s.prefs.capsule_position = TaskbarPositionAt(key == VK_HOME ? 0 : key == VK_END ? t.last : t.index + step, s.id);
    ApplyDisplay(s.id, s.prefs, DISP_POSITION);
    RepaintSettings(s);
}

static void EndSliderDrag(SettingsState &s, int position = kNoSliderValue) {
    if (s.drag_value != kNoSliderValue) {
        const int hit = s.drag_hit;
        s.drag_hit = SET_HIT_NONE;
        s.drag_value = kNoSliderValue;
        if (GetCapture() == s.hwnd) ReleaseCapture();
        if (position != kNoSliderValue) {
            OptionValue(s.prefs, hit) = position;
            ApplyDisplay(s.id, s.prefs, OptionField(hit));
        }
        PreviewTaskbarOption(kNoSliderValue, s.id, OptionField(hit));
        RepaintSettings(s);
        return;
    }
    if (s.drag_position < 0) return;
    s.drag_position = -1;
    if (GetCapture() == s.hwnd) ReleaseCapture();
    if (position >= 0) {
        s.prefs.capsule_position = position;
        ApplyDisplay(s.id, s.prefs, DISP_POSITION);
    }
    PreviewTaskbarPosition(-1, s.id);
    RepaintSettings(s);
}

static void FinishStackFade(SettingsState &s) {
    KillTimer(s.hwnd, TIMER_DISMISS_STACK);
    s.done = true;
    if (s.dismiss_panel) PanelDismissFrame(1.f);
    ShowWindow(s.hwnd, SW_HIDE);
    ShowWindow(s.owner, SW_HIDE);
    PostMessageW(s.hwnd, WM_NULL, 0, 0);
}

static void DismissSettings(SettingsState &s) {
    if (s.done || s.fading_stack) return;
    EndSliderDrag(s);
    // AnimateWindow blocks the calling thread. Share a clock with the menu and device panel.
    if (s.close_parent_chain && !s.open_page && s.owner && IsWindowVisible(s.owner)) {
        s.fading_stack = true;
        s.ready_for_dismiss = false;
        StopSettingsAnim(s);
        HWND pair[] = {s.hwnd, s.owner};
        for (HWND w : pair) {
            SetWindowLongPtrW(w, GWL_EXSTYLE, GetWindowLongPtrW(w, GWL_EXSTYLE) | WS_EX_LAYERED);
            SetLayeredWindowAttributes(w, 0, 255, LWA_ALPHA);
        }
        s.dismiss_panel = PanelIsVisible();
        if (s.dismiss_panel) PanelHide(true);
        s.fade_start = GetTickCount64();
        if (!ClientAnimationsEnabled() || !SetTimer(s.hwnd, TIMER_DISMISS_STACK, 10, nullptr)) FinishStackFade(s);
        return;
    }
    s.done = true;
    if (s.active_dropdown) DismissDropdown(*s.active_dropdown, false);
    if (s.hwnd) {
        FadePopup(s.hwnd, false);
        PostMessageW(s.hwnd, WM_NULL, 0, 0);
    }
}

static void OpenSettingsPage(SettingsState &s, int hit) {
    g_page_hit = hit;
    g_page_monitor = MonitorFromWindow(s.hwnd, MONITOR_DEFAULTTONEAREST);
    s.open_page = true;
    s.close_parent_chain = true;
    DismissSettings(s);
}

static LRESULT CALLBACK SettingsWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto *s = reinterpret_cast<SettingsState *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));

    switch (msg) {
        case WM_NCCREATE: {
            auto *cs = reinterpret_cast<CREATESTRUCTW *>(lp);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
            return DefWindowProcW(hwnd, msg, wp, lp);
        }

        case WM_APP_DISMISS_FOR_PANEL:
            if (s) {
                s->close_parent_chain = true;
                if (s->active_dropdown) DismissDropdown(*s->active_dropdown, true);
                else DismissSettings(*s);
            }
            return 0;

        case WM_APP_SETTINGS_CONTENT:
            if (s && UsesNebula(s->id) != (s->nebula_pos > .5f)) StartSettingsAnim(*s);
            return 0;

        case WM_EXITSIZEMOVE:
            if (s) {
                RECT wr = {};
                MONITORINFO mi = {};
                mi.cbSize = sizeof(mi);
                if (GetWindowRect(hwnd, &wr) && GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mi)) {
                    s->anchor_y = wr.top;
                    s->initial_height = wr.bottom - wr.top;
                    const LONG margin = mi.rcWork.bottom - wr.bottom + wr.top - mi.rcWork.top;
                    s->anchor_ratio = margin > 0 ? ClampF(static_cast<float>(wr.top - mi.rcWork.top) / margin, 0, 1) : 0;
                    bool docked = wr.bottom + MulDiv(64, s->dpi, 96) > mi.rcWork.bottom;
                    if (docked != s->docked) {
                        s->docked = docked;
                        if (!docked) SetWindowRgn(hwnd, nullptr, FALSE);
                        SetPopupCorners(hwnd, wr.right - wr.left, wr.bottom - wr.top, s->dpi, docked);
                        RepaintSettings(*s);
                    }
                }
            }
            break;
        case WM_TIMER:
            if (s && wp == TIMER_DISMISS_STACK && s->fading_stack) {
                const auto elapsed = GetTickCount64() - s->fade_start;
                const float progress = static_cast<float>(elapsed) / (s->dismiss_panel ? 155.f : 90.f);
                if (progress >= 1.f) FinishStackFade(*s);
                else {
                    if (s->dismiss_panel) PanelDismissFrame(progress);
                    const float fade = s->dismiss_panel ? progress * progress : progress;
                    BYTE opacity = static_cast<BYTE>(255 * (1.f - fade));
                    SetLayeredWindowAttributes(hwnd, 0, opacity, LWA_ALPHA);
                    SetLayeredWindowAttributes(s->owner, 0, opacity, LWA_ALPHA);
                }
                return 0;
            }
            if (s && wp == TIMER_SETTINGS_ANIM && !s->fading_stack) {
                StepSettingsAnim(*s);
                return 0;
            }
            break;

        case WM_SETCURSOR:
            if (s && LOWORD(lp) == HTCLIENT) {
                SetCursor(LoadCursorW(nullptr, (s->hover_zone != SET_HIT_NONE) ? IDC_HAND : IDC_ARROW));
                return TRUE;
            }
            break;

        case WM_MOUSEMOVE:
            if (s) {
                if (!s->mouse_tracked) {
                    TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, hwnd, 0 };
                    s->mouse_tracked = (TrackMouseEvent(&tme) != FALSE);
                }
                float scale = static_cast<float>(s->dpi) / 96.0f;
                float dx = static_cast<float>(static_cast<short>(LOWORD(lp))) / scale;
                float dy = static_cast<float>(static_cast<short>(HIWORD(lp))) / scale;
                if (s->drag_value != kNoSliderValue) {
                    int value = OptionAt(*s, dx);
                    if (value != s->drag_value) {
                        s->drag_value = value;
                        PreviewTaskbarOption(value, s->id, OptionField(s->drag_hit));
                        RepaintSettings(*s);
                    }
                    return 0;
                }
                if (s->drag_position >= 0) {
                    const int position = SliderPosition(*s, dx);
                    if (position != s->drag_position) {
                        s->drag_position = position;
                        PreviewTaskbarPosition(position, s->id);
                        RepaintSettings(*s);
                    }
                    return 0;
                }
                int hz = HitTestSettings(*s, dx, dy);
                if (hz != s->hover_zone) {
                    int prev = s->hover_zone;
                    s->hover_zone = hz;
                    SetCursor(LoadCursorW(nullptr, (hz != SET_HIT_NONE) ? IDC_HAND : IDC_ARROW));
                    if (prev == SET_HIT_CLOSE || hz == SET_HIT_CLOSE || prev >= SET_HIT_LANGUAGE || hz >= SET_HIT_LANGUAGE) {
                        StartSettingsAnim(*s);
                    }
                    RepaintSettings(*s);
                }
            }
            return 0;

        case WM_MOUSELEAVE:
            if (s) {
                s->mouse_tracked = false;
                if (s->hover_zone != SET_HIT_NONE) {
                    int prev = s->hover_zone;
                    s->hover_zone = SET_HIT_NONE;
                    if (prev == SET_HIT_CLOSE || prev >= SET_HIT_LANGUAGE) StartSettingsAnim(*s);
                    RepaintSettings(*s);
                }
            }
            return 0;

        case WM_MOUSEWHEEL:
            if (s && s->drag_position < 0 && s->drag_value == kNoSliderValue && !s->dropdown_open) {
                POINT pt = {static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp))};
                ScreenToClient(hwnd, &pt);
                if (s->prefs.display_mode != DISPLAY_MODE_TRAY_ONLY && s->prefs.capsule_anchor == ANCHOR_CUSTOM &&
                    PtInS(s->rc_slider, pt.x * 96.f / s->dpi, pt.y * 96.f / s->dpi)) {
                    s->wheel_delta += GET_WHEEL_DELTA_WPARAM(wp);
                    int steps = s->wheel_delta / WHEEL_DELTA;
                    s->wheel_delta %= WHEEL_DELTA;
                    if (steps) NudgePosition(*s, steps);
                }
            }
            return 0;

        case WM_LBUTTONDOWN:
            if (s) {
                s->keyboard_focus = false;
                s->focused_hit = SET_HIT_NONE;
                RepaintSettings(*s);
                if (s->dropdown_open) {
                    /* Hold the press so the matching release always lands here and
                     * toggles the open dropdown closed instead of re-opening it. */
                    SetCapture(hwnd);
                    return 0;
                }
                float scale = static_cast<float>(s->dpi) / 96.0f;
                float dx = static_cast<float>(static_cast<short>(LOWORD(lp))) / scale;
                float dy = static_cast<float>(static_cast<short>(HIWORD(lp))) / scale;
                int hz = HitTestSettings(*s, dx, dy);
                if (OptionField(hz)) {
                    SetCapture(hwnd);
                    if (GetCapture() != hwnd) return 0;
                    s->focused_hit = s->drag_hit = hz;
                    s->drag_value = OptionAt(*s, dx);
                    PreviewTaskbarOption(s->drag_value, s->id, OptionField(s->drag_hit));
                    RepaintSettings(*s);
                    return 0;
                }
                if (hz == SET_HIT_CAPSULE_SLIDER) {
                    SetCapture(hwnd);
                    if (GetCapture() != hwnd) return 0;
                    s->focused_hit = hz;
                    s->drag_position = SliderPosition(*s, dx);
                    PreviewTaskbarPosition(s->drag_position, s->id);
                    RepaintSettings(*s);
                    return 0;
                }
                if (hz == SET_HIT_NONE && PtInS(s->rc_header, dx, dy)) {
                    SendMessageW(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
                }
            }
            return 0;

        case WM_LBUTTONUP:
            if (s) {
                if (s->drag_position >= 0 || s->drag_value != kNoSliderValue) {
                    float x = static_cast<float>(static_cast<short>(LOWORD(lp))) * 96.0f / s->dpi;
                    EndSliderDrag(*s, s->drag_value != kNoSliderValue ? OptionAt(*s, x) : SliderPosition(*s, x));
                    return 0;
                }
                if (s->dropdown_open && s->active_dropdown) {
                    if (GetCapture() == hwnd) ReleaseCapture();
                    DismissDropdown(*s->active_dropdown, false);
                    return 0;
                }
                float scale = static_cast<float>(s->dpi) / 96.0f;
                float dx = static_cast<float>(static_cast<short>(LOWORD(lp))) / scale;
                float dy = static_cast<float>(static_cast<short>(HIWORD(lp))) / scale;
                int hz = HitTestSettings(*s, dx, dy);
                if (hz == SET_HIT_CLOSE) {
                    DismissSettings(*s);
                } else if (hz >= SET_HIT_THEME_AUTO && hz <= SET_HIT_THEME_DARK) {
                    ApplySettingsThemeSelection(*s, static_cast<ThemeMode>(hz - SET_HIT_THEME_AUTO));
                } else if (hz >= SET_HIT_ALERT && hz <= SET_HIT_ALERT_PLUS) {
                    ChangeDeviceAlert(*s, hz);
                } else if (hz == SET_HIT_AUTOSTART) {
                    ActionToggleAutostart();
                    const UiState &st = GetState();
                    bool on = (st.ops.get_autostart && st.ops.get_autostart(st.backend_ctx) != 0);
                    s->auto_target = on ? 1.0f : 0.0f;
                    StartSettingsAnim(*s);
                } else if (hz == SET_HIT_HIDE_SLEEPING) {
                    ActionToggleSleepingCapsules();
                    StartSettingsAnim(*s);
                } else if (hz == SET_HIT_AUTO_UPDATE) {
                    ActionToggleAutoCheckUpdates();
                    s->upd_target = GetState().auto_check_updates ? 1.0f : 0.0f;
                    StartSettingsAnim(*s);
                } else if (hz == SET_HIT_DISPLAY_MODE) {
                    const auto &r = s->rc_mode_track;
                    int idx = static_cast<int>(ClampF((dx - r.left - 2) * 3 / (r.right - r.left - 4), 0, 2));
                    ChangeMode(*s, static_cast<BatteryDisplayMode>(idx));
                    StartSettingsAnim(*s);
                } else if (hz == SET_HIT_TASKBAR_MONITOR) {
                    ShowTaskbarMonitorDropdown(*s);
                } else if (hz == SET_HIT_QUERY_MODE) {
                    ShowQueryModeDropdown(*s);
                } else if (hz == SET_HIT_POLL_INTERVAL) {
                    ShowPollIntervalDropdown(*s);
                } else if (hz == SET_HIT_ANCHOR || hz == SET_HIT_NEBULA) {
                    ShowAppearanceDropdown(*s, hz);
                } else if (hz == SET_HIT_NUMBERS || hz == SET_HIT_BOLD || hz == SET_HIT_BACKGROUND) {
                    ToggleCapsuleOption(*s, hz);
                } else if (hz == SET_HIT_LANGUAGE) {
                    ShowLanguageDropdown(*s);
                } else if (hz >= SET_HIT_AGENT && hz <= SET_HIT_FEEDBACK) {
                    OpenSettingsPage(*s, hz);
                }
            }
            return 0;

        case WM_CANCELMODE:
        case WM_CAPTURECHANGED:
            if (s && (s->drag_position >= 0 || s->drag_value != kNoSliderValue)) EndSliderDrag(*s);
            break;

        case WM_KEYDOWN:
            if (s && (s->drag_position >= 0 || s->drag_value != kNoSliderValue) && wp != VK_ESCAPE) return 0;
            if (s && wp == VK_ESCAPE) {
                DismissSettings(*s);
                return 0;
            }
            if (s) s->keyboard_focus = true;
            if (s && wp == VK_TAB) {
                bool has_mon = (s->prefs.display_mode != DISPLAY_MODE_TRAY_ONLY);
                if (s->focused_hit == SET_HIT_NONE) {
                    s->focused_hit = s->id[0] ? SET_HIT_ALERT : SET_HIT_THEME_AUTO + static_cast<int>(s->prefs.theme_mode);
                } else if (s->focused_hit == SET_HIT_ALERT ||
                           (s->focused_hit >= SET_HIT_THEME_AUTO && s->focused_hit <= SET_HIT_THEME_DARK)) {
                    s->focused_hit = UsesNebula(s->id) ? SET_HIT_NEBULA : SET_HIT_DISPLAY_MODE;
                } else if (s->focused_hit == SET_HIT_NEBULA) {
                    s->focused_hit = SET_HIT_DISPLAY_MODE;
                } else if (s->focused_hit == SET_HIT_DISPLAY_MODE && !s->id[0]) {
                    s->focused_hit = SET_HIT_HIDE_SLEEPING;
                } else if (s->focused_hit == SET_HIT_HIDE_SLEEPING) {
                    s->focused_hit = has_mon ? SET_HIT_TASKBAR_MONITOR : SET_HIT_POLL_INTERVAL;
                } else if (s->focused_hit == SET_HIT_DISPLAY_MODE && has_mon) {
                    s->focused_hit = SET_HIT_TASKBAR_MONITOR;
                } else if (s->focused_hit == SET_HIT_TASKBAR_MONITOR) {
                    s->focused_hit = SET_HIT_ANCHOR;
                } else if (s->focused_hit == SET_HIT_ANCHOR && s->prefs.capsule_anchor == ANCHOR_CUSTOM) {
                    s->focused_hit = SET_HIT_CAPSULE_SLIDER;
                } else if (s->focused_hit == SET_HIT_ANCHOR || s->focused_hit == SET_HIT_CAPSULE_SLIDER) {
                    s->focused_hit = SET_HIT_NUMBERS;
                } else if (s->focused_hit == SET_HIT_NUMBERS && s->prefs.capsule_numbers) {
                    s->focused_hit = SET_HIT_BOLD;
                } else if (s->focused_hit == SET_HIT_BOLD) {
                    s->focused_hit = SET_HIT_GAP;
                } else if (s->focused_hit == SET_HIT_NUMBERS || s->focused_hit == SET_HIT_GAP) {
                    s->focused_hit = SET_HIT_BACKGROUND;
                } else if (s->focused_hit == SET_HIT_BACKGROUND && s->prefs.capsule_background) {
                    s->focused_hit = SET_HIT_RADIUS;
                } else if (s->focused_hit == SET_HIT_DISPLAY_MODE || s->focused_hit == SET_HIT_BACKGROUND ||
                           s->focused_hit == SET_HIT_TRANSPARENCY) {
                    s->focused_hit = SET_HIT_POLL_INTERVAL;
                } else if (s->focused_hit == SET_HIT_RADIUS) {
                    s->focused_hit = SET_HIT_TRANSPARENCY;
                } else if (s->focused_hit == SET_HIT_POLL_INTERVAL) {
                    s->focused_hit = s->query_mode >= 0 ? SET_HIT_QUERY_MODE :
                                     s->id[0] ? SET_HIT_NONE : SET_HIT_LANGUAGE;
                } else if (s->focused_hit >= SET_HIT_LANGUAGE && s->focused_hit < SET_HIT_FEEDBACK) {
                    ++s->focused_hit;
                } else {
                    s->focused_hit = SET_HIT_NONE;
                }
                RepaintSettings(*s);
                return 0;
            }
            if (s && s->focused_hit == SET_HIT_ALERT && (wp == VK_LEFT || wp == VK_RIGHT)) {
                ChangeDeviceAlert(*s, wp == VK_LEFT ? SET_HIT_ALERT_MINUS : SET_HIT_ALERT_PLUS);
                return 0;
            }
            if (s && (wp == VK_LEFT || wp == VK_RIGHT) &&
                s->focused_hit >= SET_HIT_THEME_AUTO && s->focused_hit <= SET_HIT_THEME_DARK) {
                int idx = s->focused_hit - SET_HIT_THEME_AUTO + ((wp == VK_RIGHT) ? 1 : 2);
                idx %= 3;
                s->focused_hit = SET_HIT_THEME_AUTO + idx;
                ApplySettingsThemeSelection(*s, static_cast<ThemeMode>(idx));
                return 0;
            }
            if (s && OptionField(s->focused_hit) &&
                (wp == VK_LEFT || wp == VK_RIGHT || wp == VK_HOME || wp == VK_END)) {
                int &value = OptionValue(s->prefs, s->focused_hit);
                const int lo = OptionMin(s->focused_hit), hi = OptionMax(s->focused_hit);
                if (wp == VK_HOME) value = lo;
                else if (wp == VK_END) value = hi;
                else if (wp == VK_RIGHT && value < hi) ++value;
                else if (wp == VK_LEFT && value > lo) --value;
                ApplyDisplay(s->id, s->prefs, OptionField(s->focused_hit));
                RepaintSettings(*s);
                return 0;
            }
            if (s && s->focused_hit == SET_HIT_CAPSULE_SLIDER && s->rc_slider.bottom > 0 &&
                (wp == VK_LEFT || wp == VK_RIGHT || wp == VK_HOME || wp == VK_END)) {
                NudgePosition(*s, wp == VK_RIGHT ? 1 : -1, wp);
                return 0;
            }
            if (s && s->focused_hit == SET_HIT_DISPLAY_MODE &&
                (wp == VK_LEFT || wp == VK_RIGHT || wp == VK_RETURN || wp == VK_SPACE)) {
                ChangeMode(*s, static_cast<BatteryDisplayMode>((s->prefs.display_mode + (wp == VK_LEFT ? 2 : 1)) % 3));
                StartSettingsAnim(*s);
                return 0;
            }
            if (s && (wp == VK_RETURN || wp == VK_SPACE)) {
                if (s->focused_hit == SET_HIT_ALERT) {
                    ChangeDeviceAlert(*s, SET_HIT_ALERT);
                    return 0;
                }
                if (s->focused_hit == SET_HIT_HIDE_SLEEPING && !s->id[0]) {
                    ActionToggleSleepingCapsules();
                    StartSettingsAnim(*s);
                    return 0;
                }
                if (s->focused_hit == SET_HIT_NUMBERS || s->focused_hit == SET_HIT_BOLD ||
                    s->focused_hit == SET_HIT_BACKGROUND) {
                    ToggleCapsuleOption(*s, s->focused_hit);
                    return 0;
                }
                if (s->focused_hit == SET_HIT_ANCHOR || s->focused_hit == SET_HIT_NEBULA) {
                    ShowAppearanceDropdown(*s, s->focused_hit);
                    return 0;
                }
                if (s->focused_hit >= SET_HIT_THEME_AUTO && s->focused_hit <= SET_HIT_THEME_DARK) {
                    ApplySettingsThemeSelection(*s, static_cast<ThemeMode>(s->focused_hit - SET_HIT_THEME_AUTO));
                    return 0;
                }
                if (s->focused_hit == SET_HIT_LANGUAGE) {
                    ShowLanguageDropdown(*s);
                    return 0;
                }
                if (s->focused_hit == SET_HIT_TASKBAR_MONITOR && s->prefs.display_mode != DISPLAY_MODE_TRAY_ONLY) {
                    ShowTaskbarMonitorDropdown(*s);
                    return 0;
                }
                if (s->focused_hit == SET_HIT_QUERY_MODE) {
                    ShowQueryModeDropdown(*s);
                    return 0;
                }
                if (s->focused_hit == SET_HIT_POLL_INTERVAL) {
                    ShowPollIntervalDropdown(*s);
                    return 0;
                }
                if (s->focused_hit >= SET_HIT_AGENT && s->focused_hit <= SET_HIT_FEEDBACK) {
                    OpenSettingsPage(*s, s->focused_hit);
                    return 0;
                }
            }
            break;

        case WM_ACTIVATE:
            if (s && LOWORD(wp) == WA_INACTIVE && s->ready_for_dismiss && !s->dropdown_open && !s->done) {
                HWND next = reinterpret_cast<HWND>(lp);
                s->close_parent_chain = !next || (next != s->owner && next != PanelGetHwnd());
                DismissSettings(*s);
            }
            return 0;

        case WM_ACTIVATEAPP:
            if (s && wp == FALSE && s->ready_for_dismiss && !s->dropdown_open && !s->done) {
                s->close_parent_chain = true;
                DismissSettings(*s);
            }
            return 0;

        case WM_PRINTCLIENT:
            if (s) RenderSettingsToDC(*s, reinterpret_cast<HDC>(wp));
            return 0;
        case WM_PAINT: {
            PAINTSTRUCT ps = {};
            HDC hdc = BeginPaint(hwnd, &ps);
            if (s) RenderSettingsToDC(*s, hdc);
            EndPaint(hwnd, &ps);
            return 0;
        }

        case WM_ERASEBKGND:
            return 1;

        case WM_SETTINGCHANGE:
            if (s && lp && wcscmp(reinterpret_cast<const wchar_t *>(lp), L"ImmersiveColorSet") == 0) {
                if (s->prefs.theme_mode == THEME_MODE_SYSTEM) {
                    BOOL dark_val = DetectSystemDarkMode();
                    s->theme_blend_target = dark_val ? 1.0f : 0.0f;
                    DwmSetWindowAttribute(hwnd, 20, &dark_val, sizeof(dark_val));
                    StartSettingsAnim(*s);
                }
            }
            return 0;

        case WM_CLOSE:
            if (s) DismissSettings(*s);
            return 0;

        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

bool ShowSettingsDialog(HWND owner, const char *device_id) {
    static const wchar_t *kClassName = L"OctansSettingsWnd";
    static bool registered = false;
    HINSTANCE hinst = GetModuleHandleW(nullptr);
    if (!registered) {
        WNDCLASSEXW wc = {};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = SettingsWndProc;
        wc.hInstance = hinst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = kClassName;
        RegisterClassExW(&wc);
        registered = true;
    }

    const UiState &st = GetState();
    SettingsState s = {};
    if (device_id && *device_id) strncpy(s.id, device_id, sizeof(s.id) - 1);
    s.prefs = DisplayFor(s.id);
    if (s.id[0]) {
        for (size_t i = 0; i < st.device_count; ++i)
            if (st.devices[i].query_selectable && !strcmp(st.devices[i].id, s.id)) {
                s.query_mode = DeviceQueryMode(s.id);
                break;
            }
    }
    s.owner = owner;
    s.dpi = GetWindowDpiSafe(owner);
    QueryPerformanceFrequency(&s.qpc_freq);
    QueryPerformanceCounter(&s.qpc_last);
    bool auto_on = (st.ops.get_autostart && st.ops.get_autostart(st.backend_ctx) != 0);
    s.auto_pos = s.auto_target = auto_on ? 1.0f : 0.0f;
    s.alert_pos = s.id[0] && IsDeviceAlertEnabled(st, s.id) ? 1.f : 0.f;
    s.ink_pos = s.prefs.nebula_white ? 1.f : 0.f;
    s.sleep_pos = st.hide_sleeping_capsules ? 1.f : 0.f;
    s.upd_pos = s.upd_target = st.auto_check_updates ? 1.0f : 0.0f;
    s.theme.pos = s.theme.target = static_cast<float>(s.prefs.theme_mode);
    s.theme_blend = s.theme_blend_target = DeviceDark(s.id) ? 1.0f : 0.0f;

    float scale = static_cast<float>(s.dpi) / 96.0f;
    int margin = static_cast<int>(ceilf(8.0f * scale));

    MONITORINFO mi = {};
    mi.cbSize = sizeof(mi);
    RECT anchor_rc = {};
    bool has_owner_rc = (owner && IsWindowVisible(owner) && GetWindowRect(owner, &anchor_rc));
    if (has_owner_rc) {
        HMONITOR mon = MonitorFromWindow(owner, MONITOR_DEFAULTTONEAREST);
        GetMonitorInfoW(mon, &mi);
    } else {
        POINT cur = {};
        GetCursorPos(&cur);
        HMONITOR mon = MonitorFromPoint(cur, MONITOR_DEFAULTTONEAREST);
        GetMonitorInfoW(mon, &mi);
    }

    float max_logical_h = (static_cast<float>(mi.rcWork.bottom - mi.rcWork.top) - static_cast<float>(margin * 2)) / scale;
    // Use maximum height only to choose a density that still fits when expanded.
    s.layout_limit = max_logical_h;
    s.nebula_pos = s.expanded = s.fixed_pos = s.numbers_pos = s.background_pos = 1;
    LayoutSettings(s, s.layout_limit);
    const float expanded_h = s.logical_h;
    s.nebula_pos = UsesNebula(s.id) ? 1.f : 0.f;
    s.expanded = s.prefs.display_mode == DISPLAY_MODE_TRAY_ONLY ? 0.f : 1.f;
    s.mode_pos = static_cast<float>(s.prefs.display_mode);
    s.fixed_pos = s.prefs.capsule_anchor == ANCHOR_CUSTOM ? 1.f : 0.f;
    s.numbers_pos = s.prefs.capsule_numbers ? 1.f : 0.f;
    s.background_pos = s.prefs.capsule_background ? 1.f : 0.f;
    s.bold_pos = s.prefs.capsule_bold ? 1.f : 0.f;
    LayoutSettings(s, s.layout_limit);
    const int px_w = static_cast<int>(ceilf(s.logical_w * scale));
    if (max_logical_h > 0 && expanded_h > max_logical_h) {
        // Fit the tallest layout without changing the requested window width.
        const UINT menu_dpi = s.dpi;
        s.dpi = static_cast<UINT>(s.dpi * max_logical_h / expanded_h);
        if (!s.dpi) s.dpi = 1;
        scale = static_cast<float>(s.dpi) / 96.0f;
        s.width_scale = static_cast<float>(menu_dpi) / s.dpi;
        LayoutSettings(s, s.layout_limit);
    }

    int px_h = static_cast<int>(ceilf(s.logical_h * scale));
    int x = 0, y = 0;

    if (has_owner_rc) {
        /* Open beside the menu so language switches visibly update the menu/panel live. */
        if (anchor_rc.left - margin - px_w >= mi.rcWork.left + margin) {
            x = anchor_rc.left - margin - px_w;
        } else if (anchor_rc.right + margin + px_w <= mi.rcWork.right - margin) {
            x = anchor_rc.right + margin;
        } else {
            x = (anchor_rc.left + anchor_rc.right - px_w) / 2;
        }
        y = anchor_rc.bottom - px_h;
    } else {
        x = (mi.rcWork.left + mi.rcWork.right - px_w) / 2;
        y = (mi.rcWork.top + mi.rcWork.bottom - px_h) / 2;
    }
    // Align to the actual menu, even when only tray options are visible.
    const int bottom = mi.rcWork.bottom - (has_owner_rc ? 0 : margin);
    if (y + px_h > bottom) y = bottom - px_h;
    if (y < mi.rcWork.top + margin) y = mi.rcWork.top + margin;
    const bool anchor_bottom = has_owner_rc && anchor_rc.bottom >= mi.rcWork.bottom - margin;
    s.anchor_y = y;
    s.initial_height = px_h;
    const int growth = static_cast<int>(ceilf(expanded_h * scale)) - px_h;
    s.anchor_ratio = anchor_bottom ? 1.f : growth > 0 ?
        ClampF(static_cast<float>(y + px_h + growth - bottom) / growth, 0, 1) : 0.f;
    if (x + px_w > mi.rcWork.right - margin) x = mi.rcWork.right - margin - px_w;
    if (x < mi.rcWork.left + margin) x = mi.rcWork.left + margin;

    HWND hwnd = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
        kClassName,
        Tr(STR_SETTINGS),
        WS_POPUP,
        x, y, px_w, px_h,
        owner,
        nullptr,
        hinst,
        &s
    );
    if (!hwnd) return false;
    s.hwnd = hwnd;
    GetState().active_settings_hwnd = hwnd;
    DisableWindowIme(hwnd);

    BOOL dark_val = DeviceDark(s.id) ? TRUE : FALSE;
    DwmSetWindowAttribute(hwnd, 20, &dark_val, sizeof(dark_val));
    s.docked = y + px_h + MulDiv(64, s.dpi, 96) > mi.rcWork.bottom;
    SetPopupCorners(hwnd, px_w, px_h, s.dpi, s.docked);

    s.ready_for_dismiss = false;
    FadePopup(hwnd, true);
    SetForegroundWindow(hwnd);
    SetActiveWindow(hwnd);
    InvalidateRect(hwnd, nullptr, FALSE);
    UpdateWindow(hwnd);
    s.ready_for_dismiss = true;

    MSG msg = {};
    BOOL gm = 0;
    bool saw_wm_quit = false;
    WPARAM quit_wp = 0;
    while (!s.done && (gm = GetMessageW(&msg, nullptr, 0, 0)) > 0) {
        if (s.done) break;
        if (s.fading_stack && (msg.hwnd == hwnd || msg.hwnd == owner) &&
            ((msg.message >= WM_MOUSEFIRST && msg.message <= WM_MOUSELAST) ||
             (msg.message >= WM_KEYFIRST && msg.message <= WM_KEYLAST))) continue;
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE) {
            DismissSettings(s);
            break;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (gm == 0 && !s.done) {
        saw_wm_quit = true;
        quit_wp = msg.wParam;
    }

    GetState().active_settings_hwnd = nullptr;
    PreviewNebulaInk(s.id, -1);
    StopSettingsAnim(s);
    s.rt.Reset();
    s.round_stroke.Reset();
    s.fmt_pill.Reset();
    s.fmt_sub.Reset();
    s.fmt_item.Reset();
    s.fmt_sec.Reset();
    s.fmt_title.Reset();
    s.dwrite.Reset();
    s.d2d_factory.Reset();
    DestroyWindow(hwnd);

    if (saw_wm_quit) {
        PostQuitMessage(static_cast<int>(quit_wp));
    } else if (!s.close_parent_chain && owner && IsWindow(owner) && IsWindowVisible(owner)) {
        SetForegroundWindow(owner);
        SetActiveWindow(owner);
    }
    return s.close_parent_chain;
}

} /* namespace octans_ui */
