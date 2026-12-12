#include "ui_menu.h"
#include "ui_i18n.h"
#include "ui_theme.h"
#include "ui_glyphs.h"
#include "ui_fonts.h"
#include "ui_panel.h"
#include "ui_settings_dlg.h"
#include "ui_feedback_dlg.h"
#include <stdio.h>

namespace octans_ui {

static constexpr UINT_PTR TIMER_MENU_ANIM            = 1;
static constexpr UINT_PTR TIMER_MENU_UNFOCUSED_WATCH = 2;

static constexpr int kKindChoiceCount = 7;
static constexpr octans_device_kind_t kKindChoices[kKindChoiceCount] = {
    OCTANS_DEV_MOUSE,
    OCTANS_DEV_KEYBOARD,
    OCTANS_DEV_HEADSET,
    OCTANS_DEV_EARBUDS,
    OCTANS_DEV_GAMEPAD,
    OCTANS_DEV_STYLUS,
    OCTANS_DEV_SPEAKER
};

static const wchar_t *DescribeKindLabel(octans_device_kind_t k) {
    switch (k) {
        case OCTANS_DEV_MOUSE:    return Tr(STR_KIND_MOUSE);
        case OCTANS_DEV_KEYBOARD: return Tr(STR_KIND_KEYBOARD);
        case OCTANS_DEV_HEADSET:  return Tr(STR_KIND_HEADSET);
        case OCTANS_DEV_EARBUDS:  return Tr(STR_KIND_EARBUDS);
        case OCTANS_DEV_GAMEPAD:  return Tr(STR_KIND_GAMEPAD);
        case OCTANS_DEV_STYLUS:   return Tr(STR_KIND_STYLUS);
        case OCTANS_DEV_SPEAKER:  return Tr(STR_KIND_SPEAKER);
        default:                  return Tr(STR_KIND_AUTO);
    }
}

enum HitZone : int {
    HIT_NONE = 0,
    HIT_SCAN_DEVICES,
    HIT_RENAME_DEVICE,
    HIT_ALERT_TOGGLE,
    HIT_ALERT_MINUS,
    HIT_ALERT_PLUS,
    HIT_KIND_0,
    HIT_KIND_1,
    HIT_KIND_2,
    HIT_KIND_3,
    HIT_KIND_4,
    HIT_KIND_5,
    HIT_KIND_6,
    HIT_SEG_OCTANS,
    HIT_SEG_NEBULA,
    HIT_SEG_PULSAR,
    HIT_SEG_QUASAR,
    HIT_SLIDER,
    HIT_DELETE_DEVICE,
    HIT_SETTINGS,
    HIT_DEMO_DRAIN,
    HIT_DEMO_CHARGE,
    HIT_DEMO_THEME,
    HIT_DEMO_COUNT,
    HIT_ABOUT,
    HIT_QUIT
};

struct MenuState {
    HWND hwnd = nullptr;
    HWND owner = nullptr;
    UINT dpi = 96;
    MenuMode mode = MENU_MODE_TRAY;
    float logical_w = 252.0f;
    float logical_h = 320.0f;
    int device_index = -1;
    char device_id[64] = {};

    bool has_scan_devices = false;
    bool has_dev_card = false;
    bool has_rename = false;
    bool has_alert = false;
    bool has_kind_picker = false;
    bool has_style_size = false;
    bool style_size_per_device = false;
    bool has_delete_device = false;
    bool has_app_footer = false;
    bool has_demo = false;

    uint64_t created_ms = 0;
    uint64_t submodal_closed_ms = 0;
    bool ready_for_dismiss = false;
    bool child_modal_open = false;
    bool closing_settings = false;
    bool unfocused_watch_active = false;
    bool watch_prev_btn_down = false;
    bool done = false;
    bool dismissed_by_outside = false;
    bool dragging_slider = false;
    bool mouse_tracked = false;
    int hover_zone = HIT_NONE;
    int pending_post_action = 0; /* 2=quit, 3=full_scan, 4=delete, 5=about */

    /* Inline device rename editor state */
    bool is_editing_name = false;
    bool committing_edit = false;
    bool skip_next_rename_click = false;
    HWND edit_hwnd = nullptr;
    HFONT edit_font = nullptr;
    HBRUSH edit_brush = nullptr;

    /* Smooth animations (4-way segmented pill slide + low battery switch) */
    bool anim_active = false;
    LARGE_INTEGER qpc_freq = {};
    LARGE_INTEGER qpc_last = {};
    float seg_pos = 0.0f;         /* 0.0 = Octans, 1.0 = Nebula, 2.0 = Pulsar, 3.0 = Quasar */
    float seg_target = 0.0f;
    float alert_pos = 0.0f;       /* 0.0 = Off, 1.0 = On */
    float alert_target = 0.0f;
    float rename_t = 0.0f;        /* 0.0 = Idle display, 1.0 = Inline edit active */
    float rename_target = 0.0f;

    /* Layout rects (DIPs) */
    D2D1_RECT_F rc_scan_devices = {};
    D2D1_RECT_F rc_dev_card = {};
    D2D1_RECT_F rc_rename_name = {};
    D2D1_RECT_F rc_rename_box = {};
    D2D1_RECT_F rc_rename_btn = {};
    float div_rename_y = 0.0f;
    D2D1_RECT_F rc_alert = {};
    D2D1_RECT_F rc_alert_switch = {};
    D2D1_RECT_F rc_alert_step = {};
    D2D1_RECT_F rc_alert_minus = {};
    D2D1_RECT_F rc_alert_plus = {};
    float div_kind_y = 0.0f;
    float kind_label_y = 0.0f;
    D2D1_RECT_F rc_kind[kKindChoiceCount] = {};
    float div_style_y = 0.0f;
    float style_label_y = 0.0f;
    D2D1_RECT_F rc_seg_wrap = {};
    D2D1_RECT_F rc_seg[4] = {};
    D2D1_RECT_F rc_slider_hit = {};
    D2D1_RECT_F rc_slider_track = {};
    float slider_label_y = 0.0f;
    float div_dev_del_y = 0.0f;
    D2D1_RECT_F rc_delete = {};
    float div_footer_y = 0.0f;
    D2D1_RECT_F rc_settings = {};
    float div3_y = 0.0f;
    float demo_label_y = 0.0f;
    D2D1_RECT_F rc_demo[4] = {};
    float div4_y = 0.0f;
    D2D1_RECT_F rc_about = {};
    D2D1_RECT_F rc_quit = {};

    ComPtr<ID2D1Factory> d2d_factory;
    ComPtr<ID2D1DCRenderTarget> rt;
    ComPtr<ID2D1StrokeStyle> round_stroke;
    ComPtr<IDWriteFactory> dwrite;
    ComPtr<IDWriteTextFormat> fmt_item;
    ComPtr<IDWriteTextFormat> fmt_dev_name;
    ComPtr<IDWriteTextFormat> fmt_small;
    ComPtr<IDWriteTextFormat> fmt_seg;
    ComPtr<IDWriteTextFormat> fmt_right;
};

static constexpr int IDC_INLINE_RENAME_EDIT = 201;

static void RepaintMenu(MenuState &m);
static void StartMenuAnim(MenuState &m);
static void CommitInlineRename(MenuState &m);
static void CancelInlineRename(MenuState &m);

static void DestroyInlineRenameControls(MenuState &m) {
    if (m.edit_hwnd) {
        HWND eh = m.edit_hwnd;
        m.edit_hwnd = nullptr;
        DestroyWindow(eh);
    }
    if (m.edit_font) {
        DeleteObject(m.edit_font);
        m.edit_font = nullptr;
    }
    if (m.edit_brush) {
        DeleteObject(m.edit_brush);
        m.edit_brush = nullptr;
    }
    m.is_editing_name = false;
}

static LRESULT CALLBACK InlineRenameEditProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto orig = reinterpret_cast<WNDPROC>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    HWND parent = GetParent(hwnd);
    auto *m = parent ? reinterpret_cast<MenuState *>(GetWindowLongPtrW(parent, GWLP_USERDATA)) : nullptr;
    if (msg == WM_KEYDOWN && m) {
        if (wp == VK_RETURN) {
            CommitInlineRename(*m);
            return 0;
        }
        if (wp == VK_ESCAPE) {
            CancelInlineRename(*m);
            return 0;
        }
    }
    if (msg == WM_CHAR && (wp == L'\r' || wp == 27)) {
        return 0;
    }
    return orig ? CallWindowProcW(orig, hwnd, msg, wp, lp) : DefWindowProcW(hwnd, msg, wp, lp);
}

static void BeginInlineRename(MenuState &m) {
    const UiState &st = GetState();
    if (!m.hwnd || m.is_editing_name || m.device_index < 0 ||
        static_cast<size_t>(m.device_index) >= st.device_count) {
        return;
    }
    const octans_device_view_t &dev = st.devices[m.device_index];
    const wchar_t *cur_name = dev.name[0] ? dev.name : L"";
    float scale = static_cast<float>(m.dpi) / 96.0f;
    auto sc = [scale](float dp) { return static_cast<int>(roundf(dp * scale)); };

    m.edit_brush = CreateSolidBrush(st.is_dark ? RGB(46, 46, 51) : RGB(255, 255, 255));
    m.edit_font = CreateFontW(
        -sc(12.5f), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_ROMAN,
        GetEditControlFontFamilyForText(cur_name)
    );

    /* Match DirectWrite display baseline to GDI EDIT baseline (zero vertical jump) */
    float box_h = m.rc_rename_name.bottom - m.rc_rename_name.top;
    float baseline_dip = m.rc_rename_name.top + box_h * 0.5f + 4.5f;
    if (m.dwrite && m.fmt_dev_name) {
        const wchar_t *sample = cur_name[0] ? cur_name : L"Ag";
        ComPtr<IDWriteTextLayout> layout;
        if (SUCCEEDED(m.dwrite->CreateTextLayout(
                sample, static_cast<UINT32>(wcslen(sample)),
                m.fmt_dev_name.Get(), 1000.0f, box_h, layout.Put()))) {
            DWRITE_TEXT_METRICS dm = {};
            DWRITE_LINE_METRICS lm = {};
            UINT32 line_cnt = 0;
            if (SUCCEEDED(layout->GetMetrics(&dm)) &&
                SUCCEEDED(layout->GetLineMetrics(&lm, 1, &line_cnt)) && line_cnt >= 1) {
                baseline_dip = m.rc_rename_name.top + dm.top + lm.baseline;
            }
        }
    }

    TEXTMETRICW tm = {};
    HDC tmp_dc = GetDC(m.hwnd);
    if (tmp_dc) {
        HGDIOBJ old_f = m.edit_font ? SelectObject(tmp_dc, m.edit_font) : nullptr;
        GetTextMetricsW(tmp_dc, &tm);
        if (old_f) SelectObject(tmp_dc, old_f);
        ReleaseDC(m.hwnd, tmp_dc);
    }

    int inner_left = static_cast<int>(ceilf((m.rc_rename_box.left + 1.5f) * scale));
    int inner_top  = static_cast<int>(ceilf((m.rc_rename_box.top + 1.5f) * scale));
    int inner_bot  = static_cast<int>(floorf((m.rc_rename_box.bottom - 1.5f) * scale));

    int ex = sc(m.rc_rename_name.left);
    int ew = sc(m.rc_rename_name.right - m.rc_rename_name.left);
    int ey = (tm.tmAscent > 0)
        ? (static_cast<int>(roundf(baseline_dip * scale)) - tm.tmAscent)
        : sc(m.rc_rename_name.top + 3.0f);
    int eh_px = (tm.tmHeight > 0) ? tm.tmHeight : sc(box_h - 6.0f);
    if (ey < inner_top) ey = inner_top;
    if (ey + eh_px > inner_bot) eh_px = inner_bot - ey;
    if (eh_px < 10) eh_px = 10;

    HINSTANCE hinst = GetModuleHandleW(nullptr);
    HWND eh = CreateWindowExW(
        0,
        L"EDIT",
        cur_name,
        WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
        ex, ey, ew, eh_px,
        m.hwnd,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_INLINE_RENAME_EDIT)),
        hinst,
        nullptr
    );
    if (!eh) {
        DestroyInlineRenameControls(m);
        return;
    }
    m.edit_hwnd = eh;
    m.is_editing_name = true;
    SendMessageW(eh, WM_SETFONT, reinterpret_cast<WPARAM>(m.edit_font), TRUE);
    SendMessageW(eh, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(0, 0));
    SendMessageW(eh, EM_SETLIMITTEXT, 63, 0);

    if (cur_name[0]) {
        LRESULT pos0 = SendMessageW(eh, EM_POSFROMCHAR, 0, 0);
        if (pos0 != -1) {
            int dx0 = static_cast<short>(LOWORD(pos0));
            int dy0 = static_cast<short>(HIWORD(pos0));
            if ((dx0 > 0 && dx0 <= 4) || (dy0 > 0 && dy0 <= 4)) {
                int nx = ex - (dx0 > 0 && dx0 <= 4 ? dx0 : 0);
                int ny = ey - (dy0 > 0 && dy0 <= 4 ? dy0 : 0);
                if (nx < inner_left) nx = inner_left;
                if (ny < inner_top) ny = inner_top;
                int nw = ew + (ex - nx);
                int nh = eh_px + (ey - ny);
                if (ny + nh > inner_bot) nh = inner_bot - ny;
                if (nh >= 10) {
                    MoveWindow(eh, nx, ny, nw, nh, FALSE);
                }
            }
        }
    }

    WNDPROC old_proc = reinterpret_cast<WNDPROC>(
        SetWindowLongPtrW(eh, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(InlineRenameEditProc)));
    SetWindowLongPtrW(eh, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(old_proc));

    SetFocus(eh);
    SendMessageW(eh, EM_SETSEL, 0, -1);
    m.rename_target = 1.0f;
    StartMenuAnim(m);
    RepaintMenu(m);
}

static int MenuDeviceIndex(const MenuState &m) {
    const auto &st = GetState();
    for (size_t i = 0; i < st.device_count; ++i)
        if (!strcmp(st.devices[i].id, m.device_id)) return static_cast<int>(i);
    return -1;
}

static void CommitInlineRename(MenuState &m) {
    if (!m.is_editing_name || m.committing_edit) return;
    m.committing_edit = true;

    wchar_t buf[64] = {};
    if (m.edit_hwnd) {
        GetWindowTextW(m.edit_hwnd, buf, 64);
    }
    int dev_idx = MenuDeviceIndex(m);
    DestroyInlineRenameControls(m);
    if (m.hwnd && !m.done) {
        SetFocus(m.hwnd);
    }
    ActionRenameDeviceInline(dev_idx, buf);
    m.rename_target = 0.0f;
    m.committing_edit = false;
    if (!m.done) {
        StartMenuAnim(m);
        RepaintMenu(m);
    }
}

static void CancelInlineRename(MenuState &m) {
    if (!m.is_editing_name || m.committing_edit) return;
    m.committing_edit = true;
    DestroyInlineRenameControls(m);
    if (m.hwnd && !m.done) {
        SetFocus(m.hwnd);
    }
    m.rename_target = 0.0f;
    m.committing_edit = false;
    if (!m.done) {
        StartMenuAnim(m);
        RepaintMenu(m);
    }
}

static void DismissMenu(MenuState &m, bool outside) {
    if (m.done) return;
    if (m.is_editing_name) {
        CommitInlineRename(m);
    }
    m.done = true;
    if (outside) m.dismissed_by_outside = true;
    if (m.hwnd) {
        if (IsWindowVisible(m.hwnd)) FadePopup(m.hwnd, false);
        PostMessageW(m.hwnd, WM_NULL, 0, 0);
    }
}

static bool PtInR(const D2D1_RECT_F &r, float x, float y) {
    return (r.right > r.left) && (r.bottom > r.top) &&
           x >= r.left && x <= r.right && y >= r.top && y <= r.bottom;
}

static D2D1_COLOR_F LerpColor(const D2D1_COLOR_F &a, const D2D1_COLOR_F &b, float t) {
    float k = ClampF(t, 0.0f, 1.0f);
    return MakeColor(
        LerpF(a.r, b.r, k),
        LerpF(a.g, b.g, k),
        LerpF(a.b, b.b, k),
        LerpF(a.a, b.a, k)
    );
}

static void LayoutMenu(MenuState &m) {
    const UiState &st = GetState();
    bool valid_dev = (m.device_index >= 0 && static_cast<size_t>(m.device_index) < st.device_count);

    if (m.mode == MENU_MODE_PANEL_DEVICE) {
        /* Right-click on a device card in flyout: wrapped per-device settings card only */
        m.has_scan_devices      = false;
        m.has_dev_card          = valid_dev;
        m.has_rename            = valid_dev;
        m.has_alert             = valid_dev;
        m.has_kind_picker       = valid_dev;
        m.has_style_size        = valid_dev;
        m.style_size_per_device = valid_dev;
        m.has_delete_device     = valid_dev;
        m.has_app_footer        = false;
        m.has_demo              = false;
    } else if (m.mode == MENU_MODE_PANEL_GENERAL) {
        /* Top-right '...' button / panel background: flat global settings list (no device card) */
        m.has_scan_devices      = (st.demo_hooks.on_action == nullptr);
        m.has_dev_card          = false;
        m.has_rename            = false;
        m.has_alert             = false;
        m.has_kind_picker       = false;
        m.has_style_size        = true;
        m.style_size_per_device = false;
        m.has_delete_device     = false;
        m.has_app_footer        = true;
        m.has_demo              = (st.demo_hooks.on_action != nullptr);
    } else if (valid_dev) {
        /* MENU_MODE_TRAY on a pinned device icon: wrapped device settings card + app footer */
        m.has_scan_devices      = false;
        m.has_dev_card          = true;
        m.has_rename            = true;
        m.has_alert             = true;
        m.has_kind_picker       = true;
        m.has_style_size        = true;
        m.style_size_per_device = true;
        m.has_delete_device     = true;
        m.has_app_footer        = true;
        m.has_demo              = (st.demo_hooks.on_action != nullptr);
    } else {
        /* MENU_MODE_TRAY on unpinned Octans logo: flat app-level actions only */
        m.has_scan_devices      = (st.demo_hooks.on_action == nullptr);
        m.has_dev_card          = false;
        m.has_rename            = false;
        m.has_alert             = false;
        m.has_kind_picker       = false;
        m.has_style_size        = false;
        m.style_size_per_device = false;
        m.has_delete_device     = false;
        m.has_app_footer        = true;
        m.has_demo              = (st.demo_hooks.on_action != nullptr);
    }

    m.logical_w = m.has_dev_card ? 252.0f : ((m.has_style_size || m.has_demo) ? 220.0f : 192.0f);

    float w = m.logical_w;
    float y = 8.0f;
    float row_h = 32.0f;
    bool has_content_above = false;

    float row_l   = m.has_dev_card ? 12.0f : 8.0f;
    float row_r   = m.has_dev_card ? (w - 12.0f) : (w - 8.0f);
    float inner_l = m.has_dev_card ? 16.0f : 12.0f;
    float inner_r = m.has_dev_card ? (w - 16.0f) : (w - 12.0f);
    float txt_l   = m.has_dev_card ? 18.0f : 14.0f;
    float txt_r   = m.has_dev_card ? (w - 18.0f) : (w - 14.0f);

    if (m.has_scan_devices) {
        m.rc_scan_devices = MakeRect(row_l, y, row_r, y + row_h);
        y += row_h + 2.0f;
        has_content_above = true;
    } else {
        m.rc_scan_devices = {};
    }

    float card_top = 0.0f;
    if (m.has_dev_card) {
        card_top = y;
        y += 8.0f;
    }

    if (m.has_rename) {
        float btn_w = 54.0f;
        float btn_h = 24.0f;
        m.rc_rename_btn  = MakeRect(txt_r - btn_w, y, txt_r, y + btn_h);
        m.rc_rename_name = MakeRect(txt_l, y, m.rc_rename_btn.left - 10.0f, y + btn_h);
        m.rc_rename_box  = MakeRect(m.rc_rename_name.left - 4.0f, y, m.rc_rename_btn.left - 6.0f, y + btn_h);
        y += btn_h + 7.0f;
        m.div_rename_y = y;
        y += 6.0f;
        has_content_above = true;
    } else {
        m.rc_rename_name = {};
        m.rc_rename_box = {};
        m.rc_rename_btn = {};
        m.div_rename_y = 0.0f;
    }

    if (m.has_alert) {
        m.rc_alert = MakeRect(row_l, y, row_r, y + row_h);
        float sw_r = m.rc_alert.right - 8.0f;
        float sw_l = sw_r - 34.0f;
        float cy = (m.rc_alert.top + m.rc_alert.bottom) * 0.5f;
        m.rc_alert_switch = MakeRect(sw_l - 1.5f, cy - 11.0f, sw_r + 1.5f, cy + 11.0f);
        float step_r = sw_l - 6.0f;
        float step_l = step_r - 62.0f;
        m.rc_alert_step  = MakeRect(step_l, cy - 11.0f, step_r, cy + 11.0f);
        m.rc_alert_minus = MakeRect(step_l, cy - 11.0f, step_l + 18.0f, cy + 11.0f);
        m.rc_alert_plus  = MakeRect(step_r - 18.0f, cy - 11.0f, step_r, cy + 11.0f);
        y += row_h + 2.0f;
        has_content_above = true;
    } else {
        m.rc_alert = {};
        m.rc_alert_switch = {};
        m.rc_alert_step = {};
        m.rc_alert_minus = {};
        m.rc_alert_plus = {};
    }

    if (m.has_kind_picker) {
        if (has_content_above) {
            y += 3.0f;
            m.div_kind_y = y;
            y += 7.0f;
        } else {
            m.div_kind_y = 0.0f;
        }
        m.kind_label_y = y;
        y += 20.0f;

        float gap = 4.0f;
        float btn_w = (inner_r - inner_l - gap * static_cast<float>(kKindChoiceCount - 1)) / static_cast<float>(kKindChoiceCount);
        float btn_h = 28.0f;
        for (int i = 0; i < kKindChoiceCount; ++i) {
            float bx = inner_l + static_cast<float>(i) * (btn_w + gap);
            m.rc_kind[i] = MakeRect(bx, y, bx + btn_w, y + btn_h);
        }
        y += btn_h + 4.0f;
        has_content_above = true;
    } else {
        m.div_kind_y = 0.0f;
        m.kind_label_y = 0.0f;
        for (int i = 0; i < kKindChoiceCount; ++i) m.rc_kind[i] = {};
    }

    if (m.has_style_size) {
        if (has_content_above) {
            y += 4.0f;
            m.div_style_y = y;
            y += 8.0f;
        } else {
            m.div_style_y = 0.0f;
        }

        /* Display Style Section Header + 4-Way Cosmic Segmented Control (Octans | Nebula | Pulsar | Quasar) */
        m.style_label_y = y;
        y += 19.0f;
        float seg_h = 30.0f;
        m.rc_seg_wrap = MakeRect(inner_l, y, inner_r, y + seg_h);
        float s_inner_l = m.rc_seg_wrap.left + 2.5f;
        float s_inner_r = m.rc_seg_wrap.right - 2.5f;
        float seg_w = (s_inner_r - s_inner_l) / 4.0f;
        for (int i = 0; i < 4; ++i) {
            m.rc_seg[i] = MakeRect(
                s_inner_l + seg_w * static_cast<float>(i),
                m.rc_seg_wrap.top + 2.5f,
                s_inner_l + seg_w * static_cast<float>(i + 1),
                m.rc_seg_wrap.bottom - 2.5f
            );
        }
        y += seg_h + 11.0f;

        /* Live Tray Size Slider Section */
        m.slider_label_y = y;
        y += 18.0f;
        m.rc_slider_hit = MakeRect(inner_l, y, inner_r, y + 26.0f);
        float trk_y = y + 11.0f;
        m.rc_slider_track = MakeRect(inner_l + 8.0f, trk_y - 2.2f, inner_r - 8.0f, trk_y + 2.2f);
        y += 28.0f;
        has_content_above = true;
    } else {
        m.div_style_y = 0.0f;
        m.style_label_y = 0.0f;
        m.rc_seg_wrap = {};
        for (int i = 0; i < 4; ++i) m.rc_seg[i] = {};
        m.slider_label_y = 0.0f;
        m.rc_slider_hit = {};
        m.rc_slider_track = {};
    }

    if (m.has_delete_device) {
        if (has_content_above) {
            y += 3.0f;
            m.div_dev_del_y = y;
            y += 6.0f;
        } else {
            m.div_dev_del_y = 0.0f;
        }
        m.rc_delete = MakeRect(row_l, y, row_r, y + row_h);
        y += row_h + 2.0f;
        has_content_above = true;
    } else {
        m.div_dev_del_y = 0.0f;
        m.rc_delete = {};
    }

    if (m.has_dev_card) {
        m.rc_dev_card = MakeRect(8.0f, card_top, w - 8.0f, y + 4.0f);
        y = m.rc_dev_card.bottom;
    } else {
        m.rc_dev_card = {};
    }

    if (!m.has_app_footer) {
        m.div_footer_y = 0.0f;
        m.rc_settings = {};
        if (m.style_size_per_device) {
            y += 6;
            m.rc_settings = MakeRect(8, y, w - 8, y + row_h);
            y += row_h;
        }
        m.div3_y = 0.0f;
        for (int i = 0; i < 4; ++i) m.rc_demo[i] = {};
        m.div4_y = 0.0f;
        m.rc_about = {};
        m.rc_quit = {};
        m.logical_h = y + 8.0f;
        return;
    }

    if (m.has_dev_card) {
        y += 8.0f;
        m.div_footer_y = 0.0f;
    } else if (has_content_above) {
        y += 4.0f;
        m.div_footer_y = y;
        y += 7.0f;
    } else {
        m.div_footer_y = 0.0f;
    }

    if (m.style_size_per_device || m.mode == MENU_MODE_PANEL_GENERAL) {
        m.rc_settings = MakeRect(8, y, w - 8, y + row_h);
        y += row_h + 2;
    }

    if (m.has_demo) {
        y += 4.0f;
        m.div3_y = y;
        y += 8.0f;
        m.demo_label_y = y;
        y += 18.0f;

        float chip_gap = 6.0f;
        float chip_w = (w - 24.0f - chip_gap) * 0.5f;
        float chip_h = 26.0f;
        float x0 = 12.0f;
        float x1 = x0 + chip_w + chip_gap;
        m.rc_demo[0] = MakeRect(x0, y, x0 + chip_w, y + chip_h);
        m.rc_demo[1] = MakeRect(x1, y, x1 + chip_w, y + chip_h);
        y += chip_h + 6.0f;
        m.rc_demo[2] = MakeRect(x0, y, x0 + chip_w, y + chip_h);
        m.rc_demo[3] = MakeRect(x1, y, x1 + chip_w, y + chip_h);
        y += chip_h + 4.0f;
    } else {
        m.div3_y = 0.0f;
        for (int i = 0; i < 4; ++i) m.rc_demo[i] = {};
    }

    y += 4.0f;
    m.div4_y = y;
    y += 7.0f;

    m.rc_about = MakeRect(8.0f, y, w - 8.0f, y + row_h);
    y += row_h + 2.0f;

    m.rc_quit = MakeRect(8.0f, y, w - 8.0f, y + row_h);
    y += row_h + 8.0f;

    m.logical_h = y;
}

static bool EnsureMenuResources(MenuState &m) {
    if (!m.d2d_factory) {
        D2D1_FACTORY_OPTIONS fo = {};
        if (FAILED(D2D1CreateFactory(
                D2D1_FACTORY_TYPE_SINGLE_THREADED,
                __uuidof(ID2D1Factory),
                &fo,
                m.d2d_factory.PutVoid()))) {
            return false;
        }
        D2D1_STROKE_STYLE_PROPERTIES sp = {};
        sp.startCap = D2D1_CAP_STYLE_ROUND;
        sp.endCap = D2D1_CAP_STYLE_ROUND;
        sp.lineJoin = D2D1_LINE_JOIN_ROUND;
        m.d2d_factory->CreateStrokeStyle(sp, nullptr, 0, m.round_stroke.Put());
    }
    if (!m.dwrite) {
        if (FAILED(DWriteCreateFactory(
                DWRITE_FACTORY_TYPE_SHARED,
                __uuidof(IDWriteFactory),
                reinterpret_cast<IUnknown **>(m.dwrite.Put())))) {
            return false;
        }
        auto mk = [&](ComPtr<IDWriteTextFormat> &out, DWRITE_FONT_WEIGHT wt, float sz, DWRITE_TEXT_ALIGNMENT al) {
            CreateOctansTextFormat(m.dwrite.Get(), wt, sz, al, DWRITE_FONT_STRETCH_NORMAL, true, out);
        };
        mk(m.fmt_item,     DWRITE_FONT_WEIGHT_REGULAR,   12.5f, DWRITE_TEXT_ALIGNMENT_LEADING);
        mk(m.fmt_dev_name, DWRITE_FONT_WEIGHT_REGULAR,   12.5f, DWRITE_TEXT_ALIGNMENT_LEADING);
        mk(m.fmt_small,    DWRITE_FONT_WEIGHT_REGULAR,   11.0f, DWRITE_TEXT_ALIGNMENT_LEADING);
        mk(m.fmt_seg,      DWRITE_FONT_WEIGHT_REGULAR,   11.2f, DWRITE_TEXT_ALIGNMENT_CENTER);
        mk(m.fmt_right,    DWRITE_FONT_WEIGHT_REGULAR,   11.0f, DWRITE_TEXT_ALIGNMENT_TRAILING);
        if (m.fmt_dev_name) {
            m.fmt_dev_name->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
            ComPtr<IDWriteInlineObject> ellipsis;
            if (SUCCEEDED(m.dwrite->CreateEllipsisTrimmingSign(m.fmt_dev_name.Get(), ellipsis.Put()))) {
                DWRITE_TRIMMING tr = { DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0 };
                m.fmt_dev_name->SetTrimming(&tr, ellipsis.Get());
            }
        }
    }
    if (!m.rt) {
        D2D1_RENDER_TARGET_PROPERTIES rtp = {};
        rtp.type = D2D1_RENDER_TARGET_TYPE_SOFTWARE;
        rtp.pixelFormat.format = DXGI_FORMAT_B8G8R8A8_UNORM;
        rtp.pixelFormat.alphaMode = D2D1_ALPHA_MODE_IGNORE;
        rtp.dpiX = static_cast<float>(m.dpi);
        rtp.dpiY = static_cast<float>(m.dpi);
        if (FAILED(m.d2d_factory->CreateDCRenderTarget(&rtp, m.rt.Put()))) {
            return false;
        }
    }
    return m.rt.Get() != nullptr;
}

static const wchar_t *DescribeScaleLabel(float s) {
    if (s < 0.15f) return Tr(STR_SCALE_XS);
    if (s < 0.38f) return Tr(STR_SCALE_SM);
    if (s < 0.63f) return Tr(STR_SCALE_MD);
    if (s < 0.90f) return Tr(STR_SCALE_LG);
    if (s < 1.25f) return Tr(STR_SCALE_XL);
    return Tr(STR_SCALE_XXL);
}

static void DrawSettingsSlidersIcon(
    ID2D1RenderTarget *rt,
    ID2D1Brush *brush,
    ID2D1StrokeStyle *stroke,
    float cx,
    float cy,
    float r
) {
    float x0 = cx - r;
    float x1 = cx + r;
    float y1 = cy - r * 0.46f;
    float y2 = cy + r * 0.46f;
    float kr = r * 0.31f;
    float kx1 = cx + r * 0.30f;
    float kx2 = cx - r * 0.30f;

    rt->DrawLine(MakePt(x0, y1), MakePt(kx1 - kr, y1), brush, 1.3f, stroke);
    rt->DrawLine(MakePt(kx1 + kr, y1), MakePt(x1, y1), brush, 1.3f, stroke);
    rt->DrawEllipse(MakeEllipse(kx1, y1, kr, kr), brush, 1.3f);

    rt->DrawLine(MakePt(x0, y2), MakePt(kx2 - kr, y2), brush, 1.3f, stroke);
    rt->DrawLine(MakePt(kx2 + kr, y2), MakePt(x1, y2), brush, 1.3f, stroke);
    rt->DrawEllipse(MakeEllipse(kx2, y2, kr, kr), brush, 1.3f);
}

static void RenderMenuToDC(MenuState &m, HDC target_dc) {
    if (!target_dc || !m.hwnd || !EnsureMenuResources(m)) return;

    RECT crc = {};
    GetClientRect(m.hwnd, &crc);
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
    ThemePalette pal = GetThemePalette(st.is_dark);
    bool dk = st.is_dark;
    ID2D1DCRenderTarget *rt = m.rt.Get();

    if (SUCCEEDED(rt->BindDC(mem_dc, &crc))) {
        rt->BeginDraw();
        rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        ApplyCrispTextRenderingParams(m.dwrite.Get(), rt);

        D2D1_COLOR_F bg_col = m.has_dev_card
            ? (dk ? HexColor(0x1C1C20, 1.0f) : HexColor(0xF3F4F7, 1.0f))
            : (dk ? HexColor(0x222226, 1.0f) : HexColor(0xF9F9FB, 1.0f));
        D2D1_COLOR_F row_hov = dk ? MakeColor(1, 1, 1, 0.09f) : MakeColor(0, 0, 0, 0.055f);
        D2D1_COLOR_F div_col = dk ? MakeColor(1, 1, 1, 0.09f) : MakeColor(0, 0, 0, 0.07f);
        D2D1_COLOR_F accent  = dk ? HexColor(0x30D158, 1.0f) : HexColor(0x34C759, 1.0f);
        D2D1_COLOR_F red_col = dk ? HexColor(0xFF453A, 1.0f) : HexColor(0xFF3B30, 1.0f);

        rt->Clear(bg_col);

        ComPtr<ID2D1SolidColorBrush> b;
        rt->CreateSolidColorBrush(pal.text_primary, b.Put());
        if (b) {
            b->SetColor(pal.panel_outer_border);
            rt->DrawRoundedRectangle(
                MakeRoundedRect(MakeRect(0.5f, 0.5f, m.logical_w - 0.5f, m.logical_h - 0.5f), 7.5f, 7.5f),
                b.Get(), 1.0f
            );

            auto draw_row_bg = [&](const D2D1_RECT_F &r, int zone, bool danger = false) {
                if (m.hover_zone == zone) {
                    b->SetColor(danger ? MakeColor(red_col.r, red_col.g, red_col.b, dk ? 0.16f : 0.11f) : row_hov);
                    rt->FillRoundedRectangle(MakeRoundedRect(r, 8.0f, 8.0f), b.Get());
                }
            };

            float div_l = m.has_dev_card ? (m.rc_dev_card.left + 10.0f) : 14.0f;
            float div_r = m.has_dev_card ? (m.rc_dev_card.right - 10.0f) : (m.logical_w - 14.0f);
            auto draw_div = [&](float dy, bool full_width = false) {
                b->SetColor(div_col);
                rt->DrawLine(
                    MakePt(full_width ? 14.0f : div_l, dy),
                    MakePt(full_width ? (m.logical_w - 14.0f) : div_r, dy),
                    b.Get(), 1.0f
                );
            };

            float lbl_l = m.has_dev_card ? 18.0f : 14.0f;
            float lbl_r = m.has_dev_card ? (m.logical_w - 18.0f) : (m.logical_w - 14.0f);

            /* 1. Scan Devices row (global / unpinned tray) */
            if (m.has_scan_devices) {
                draw_row_bg(m.rc_scan_devices, HIT_SCAN_DEVICES);
                float pcx = m.rc_scan_devices.left + 16.0f;
                float pcy = (m.rc_scan_devices.top + m.rc_scan_devices.bottom) * 0.5f;
                b->SetColor(pal.text_secondary);
                DrawScanRadarIcon(m.d2d_factory.Get(), rt, b.Get(), m.round_stroke.Get(), pcx, pcy, 5.8f);
                b->SetColor(pal.text_primary);
                const wchar_t *scan_lbl = Tr(STR_BTN_SCAN_DEVICES);
                rt->DrawText(scan_lbl, static_cast<UINT32>(wcslen(scan_lbl)), m.fmt_item.Get(),
                             MakeRect(m.rc_scan_devices.left + 32.0f, m.rc_scan_devices.top, m.rc_scan_devices.right - 8.0f, m.rc_scan_devices.bottom), b.Get());
            }

            /* 1b. Grouped Device Settings Elevated Card */
            if (m.has_dev_card) {
                if (!dk) {
                    D2D1_RECT_F csh = MakeRect(m.rc_dev_card.left, m.rc_dev_card.top + 1.0f, m.rc_dev_card.right, m.rc_dev_card.bottom + 1.5f);
                    b->SetColor(MakeColor(0, 0, 0, 0.036f));
                    rt->FillRoundedRectangle(MakeRoundedRect(csh, 10.0f, 10.0f), b.Get());
                }
                b->SetColor(dk ? MakeColor(1, 1, 1, 0.055f) : HexColor(0xFFFFFF, 1.0f));
                rt->FillRoundedRectangle(MakeRoundedRect(m.rc_dev_card, 10.0f, 10.0f), b.Get());
                b->SetColor(dk ? MakeColor(1, 1, 1, 0.095f) : MakeColor(0, 0, 0, 0.070f));
                rt->DrawRoundedRectangle(
                    MakeRoundedRect(MakeRect(
                        m.rc_dev_card.left + 0.5f, m.rc_dev_card.top + 0.5f,
                        m.rc_dev_card.right - 0.5f, m.rc_dev_card.bottom - 0.5f), 9.5f, 9.5f),
                    b.Get(), 1.0f
                );
            }

            auto draw_switch = [&](const D2D1_RECT_F &r, float pos) {
                float ap = ClampF(pos, 0.0f, 1.0f);
                float sw_w = 34.0f, sw_h = 19.0f;
                float sw_r = r.right - 8.0f;
                float sw_l = sw_r - sw_w;
                float sw_cy = (r.top + r.bottom) * 0.5f;
                D2D1_RECT_F sw_rc = MakeRect(sw_l, sw_cy - sw_h * 0.5f, sw_r, sw_cy + sw_h * 0.5f);
                D2D1_COLOR_F off_col = dk ? MakeColor(1, 1, 1, 0.18f) : MakeColor(0, 0, 0, 0.16f);
                b->SetColor(LerpColor(off_col, accent, ap));
                rt->FillRoundedRectangle(MakeRoundedRect(sw_rc, sw_h * 0.5f, sw_h * 0.5f), b.Get());

                float knob_r = 7.2f;
                float knob_cx = LerpF(sw_l + knob_r + 2.3f, sw_r - knob_r - 2.3f, ap);
                b->SetColor(HexColor(0xFFFFFF, 0.99f));
                rt->FillEllipse(MakeEllipse(knob_cx, sw_cy, knob_r, knob_r), b.Get());
            };

            /* 2. Inline editable Device Name + Rename / Confirm button */
            if (m.has_rename && m.device_index >= 0 && static_cast<size_t>(m.device_index) < st.device_count) {
                const octans_device_view_t &dev = st.devices[m.device_index];
                float rt_e = ClampF(m.rename_t, 0.0f, 1.0f);

                if (rt_e > 0.005f) {
                    float bx_in = (1.0f - rt_e) * 3.0f;
                    float by_in = (1.0f - rt_e) * 1.2f;
                    D2D1_RECT_F box_r = MakeRect(
                        m.rc_rename_box.left + bx_in,
                        m.rc_rename_box.top + by_in,
                        m.rc_rename_box.right - bx_in,
                        m.rc_rename_box.bottom - by_in
                    );
                    if (m.is_editing_name || rt_e > 0.02f) {
                        D2D1_COLOR_F box_bg = dk ? HexColor(0x2E2E33, rt_e) : HexColor(0xFFFFFF, rt_e);
                        b->SetColor(box_bg);
                        rt->FillRoundedRectangle(MakeRoundedRect(box_r, 6.5f, 6.5f), b.Get());
                    }
                    b->SetColor(MakeColor(accent.r, accent.g, accent.b, (dk ? 0.85f : 0.90f) * rt_e));
                    rt->DrawRoundedRectangle(
                        MakeRoundedRect(
                            MakeRect(box_r.left + 0.6f, box_r.top + 0.6f,
                                     box_r.right - 0.6f, box_r.bottom - 0.6f),
                            6.0f, 6.0f
                        ),
                        b.Get(), 1.25f
                    );
                }
                if (!m.is_editing_name) {
                    const wchar_t *dname = dev.name[0] ? dev.name : Tr(STR_GENERIC_PERIPH);
                    D2D1_COLOR_F name_c = pal.text_primary;
                    if (rt_e > 0.01f) {
                        name_c.a *= ClampF(1.0f - rt_e * 0.35f, 0.0f, 1.0f);
                    }
                    b->SetColor(name_c);
                    rt->DrawText(dname, static_cast<UINT32>(wcslen(dname)), m.fmt_dev_name.Get(),
                                 m.rc_rename_name, b.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
                }

                bool r_hov = (m.hover_zone == HIT_RENAME_DEVICE);
                D2D1_COLOR_F idle_bg = r_hov
                    ? MakeColor(accent.r, accent.g, accent.b, dk ? 0.22f : 0.15f)
                    : (dk ? MakeColor(1, 1, 1, 0.08f) : MakeColor(0, 0, 0, 0.055f));
                D2D1_COLOR_F edit_bg = r_hov
                    ? MakeColor(accent.r, accent.g, accent.b, 0.90f)
                    : accent;
                b->SetColor(LerpColor(idle_bg, edit_bg, rt_e));
                rt->FillRoundedRectangle(MakeRoundedRect(m.rc_rename_btn, 6.5f, 6.5f), b.Get());

                float rn_a = ClampF(1.0f - rt_e * 1.8f, 0.0f, 1.0f);
                if (rn_a > 0.01f) {
                    D2D1_COLOR_F rn_col = r_hov ? accent : pal.text_primary;
                    rn_col.a *= rn_a;
                    float rn_dy = -rt_e * 2.5f;
                    D2D1_RECT_F rn_rc = MakeRect(m.rc_rename_btn.left, m.rc_rename_btn.top + rn_dy,
                                                 m.rc_rename_btn.right, m.rc_rename_btn.bottom + rn_dy);
                    b->SetColor(rn_col);
                    const wchar_t *rn_lbl = Tr(STR_BTN_RENAME);
                    rt->DrawText(rn_lbl, static_cast<UINT32>(wcslen(rn_lbl)), m.fmt_seg.Get(), rn_rc, b.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
                }

                float cf_a = ClampF((rt_e - 0.35f) / 0.65f, 0.0f, 1.0f);
                if (cf_a > 0.01f) {
                    float cf_dy = (1.0f - rt_e) * 2.5f;
                    D2D1_RECT_F cf_rc = MakeRect(m.rc_rename_btn.left, m.rc_rename_btn.top + cf_dy,
                                                 m.rc_rename_btn.right, m.rc_rename_btn.bottom + cf_dy);
                    b->SetColor(HexColor(0xFFFFFF, cf_a));
                    const wchar_t *cf_lbl = Tr(STR_BTN_CONFIRM);
                    rt->DrawText(cf_lbl, static_cast<UINT32>(wcslen(cf_lbl)), m.fmt_seg.Get(), cf_rc, b.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
                }

                if (m.div_rename_y > 0.0f) {
                    draw_div(m.div_rename_y);
                }
            }

            /* 3-alert. Per-device Low Battery Warning (full row hover & click toggle + inline - 10% + stepper) */
            if (m.has_alert && m.device_index >= 0 && static_cast<size_t>(m.device_index) < st.device_count) {
                const octans_device_view_t &dev = st.devices[m.device_index];
                bool alert_en = IsDeviceAlertEnabled(st, dev.id);
                int alert_thr = GetDeviceAlertThreshold(st, dev.id);

                draw_row_bg(m.rc_alert, HIT_ALERT_TOGGLE);

                /* Minimalist warning badge icon (! inside circle) */
                float acx = m.rc_alert.left + 16.0f;
                float acy = (m.rc_alert.top + m.rc_alert.bottom) * 0.5f;
                b->SetColor(alert_en ? accent : pal.text_secondary);
                rt->DrawEllipse(MakeEllipse(acx, acy, 5.2f, 5.2f), b.Get(), 1.25f);
                rt->DrawLine(MakePt(acx, acy - 2.6f), MakePt(acx, acy + 0.6f), b.Get(), 1.35f, m.round_stroke.Get());
                rt->FillEllipse(MakeEllipse(acx, acy + 2.5f, 0.85f, 0.85f), b.Get());

                b->SetColor(pal.text_primary);
                const wchar_t *al_lbl = Tr(STR_LOW_BAT_ALERT);
                rt->DrawText(al_lbl, static_cast<UINT32>(wcslen(al_lbl)), m.fmt_item.Get(),
                             MakeRect(m.rc_alert.left + 32.0f, m.rc_alert.top, m.rc_alert_step.left - 4.0f, m.rc_alert.bottom), b.Get());

                /* Compact - 10% + stepper pill */
                float step_alpha = alert_en ? 1.0f : 0.35f;
                b->SetColor(dk ? MakeColor(1, 1, 1, 0.08f * step_alpha) : MakeColor(0, 0, 0, 0.06f * step_alpha));
                rt->FillRoundedRectangle(MakeRoundedRect(m.rc_alert_step, 6.0f, 6.0f), b.Get());

                if (alert_en && m.hover_zone == HIT_ALERT_MINUS && alert_thr > 5) {
                    b->SetColor(row_hov);
                    rt->FillRoundedRectangle(MakeRoundedRect(m.rc_alert_minus, 5.0f, 5.0f), b.Get());
                } else if (alert_en && m.hover_zone == HIT_ALERT_PLUS && alert_thr < 30) {
                    b->SetColor(row_hov);
                    rt->FillRoundedRectangle(MakeRoundedRect(m.rc_alert_plus, 5.0f, 5.0f), b.Get());
                }

                D2D1_COLOR_F minus_col = (alert_en && alert_thr > 5) ? pal.text_primary : pal.text_muted;
                D2D1_COLOR_F plus_col  = (alert_en && alert_thr < 30) ? pal.text_primary : pal.text_muted;
                minus_col.a *= step_alpha;
                plus_col.a  *= step_alpha;
                b->SetColor(minus_col);
                rt->DrawText(L"\u2212", 1, m.fmt_seg.Get(), m.rc_alert_minus, b.Get());
                b->SetColor(plus_col);
                rt->DrawText(L"+", 1, m.fmt_seg.Get(), m.rc_alert_plus, b.Get());

                wchar_t tbuf[12] = {};
                _snwprintf(tbuf, 11, L"%d%%", alert_thr);
                D2D1_COLOR_F pct_col = alert_en ? pal.text_primary : pal.text_muted;
                pct_col.a *= step_alpha;
                b->SetColor(pct_col);
                rt->DrawText(tbuf, static_cast<UINT32>(wcslen(tbuf)), m.fmt_seg.Get(),
                             MakeRect(m.rc_alert_step.left + 15.0f, m.rc_alert_step.top, m.rc_alert_step.right - 15.0f, m.rc_alert_step.bottom),
                             b.Get());

                draw_switch(m.rc_alert, m.alert_pos);
            }

            /* 3a. Inline Device Icon Picker (7 crisp glyphs, no redundant reset label) */
            if (m.has_kind_picker && m.device_index >= 0 && static_cast<size_t>(m.device_index) < st.device_count) {
                const octans_device_view_t &dev = st.devices[m.device_index];
                if (m.div_kind_y > 0.0f) {
                    draw_div(m.div_kind_y);
                }

                b->SetColor(pal.text_secondary);
                const wchar_t *icon_hdr = Tr(STR_DEVICE_ICON);
                rt->DrawText(icon_hdr, static_cast<UINT32>(wcslen(icon_hdr)), m.fmt_small.Get(),
                             MakeRect(lbl_l, m.kind_label_y, m.logical_w - 86.0f, m.kind_label_y + 18.0f), b.Get());

                int hov_ki = -1;
                if (m.hover_zone >= HIT_KIND_0 && m.hover_zone <= HIT_KIND_6) {
                    hov_ki = m.hover_zone - HIT_KIND_0;
                }
                const wchar_t *klbl = (hov_ki >= 0) ? DescribeKindLabel(kKindChoices[hov_ki]) : DescribeKindLabel(dev.kind);
                b->SetColor(hov_ki >= 0 ? accent : pal.text_muted);
                rt->DrawText(klbl, static_cast<UINT32>(wcslen(klbl)), m.fmt_right.Get(),
                             MakeRect(m.logical_w - 102.0f, m.kind_label_y, lbl_r, m.kind_label_y + 18.0f), b.Get());

                for (int i = 0; i < kKindChoiceCount; ++i) {
                    bool active = (dev.kind == kKindChoices[i]);
                    bool hov = (m.hover_zone == (HIT_KIND_0 + i));
                    if (active) {
                        b->SetColor(MakeColor(accent.r, accent.g, accent.b, dk ? 0.22f : 0.15f));
                        rt->FillRoundedRectangle(MakeRoundedRect(m.rc_kind[i], 7.0f, 7.0f), b.Get());
                        b->SetColor(MakeColor(accent.r, accent.g, accent.b, dk ? 0.72f : 0.65f));
                        rt->DrawRoundedRectangle(MakeRoundedRect(m.rc_kind[i], 7.0f, 7.0f), b.Get(), 1.0f);
                    } else if (hov) {
                        b->SetColor(row_hov);
                        rt->FillRoundedRectangle(MakeRoundedRect(m.rc_kind[i], 7.0f, 7.0f), b.Get());
                    } else {
                        b->SetColor(dk ? MakeColor(1, 1, 1, 0.045f) : MakeColor(0, 0, 0, 0.035f));
                        rt->FillRoundedRectangle(MakeRoundedRect(m.rc_kind[i], 7.0f, 7.0f), b.Get());
                    }

                    float gcx = (m.rc_kind[i].left + m.rc_kind[i].right) * 0.5f;
                    float gcy = (m.rc_kind[i].top + m.rc_kind[i].bottom) * 0.5f;
                    b->SetColor(active ? accent : (hov ? pal.text_primary : pal.text_secondary));
                    DrawDeviceGlyph(m.d2d_factory.Get(), rt, b.Get(), kKindChoices[i], gcx, gcy, 6.8f, false);
                }
            }

            /* 4. Display Style & Tray Icon Size (clean headers, no redundant reset/follow badges) */
            if (m.has_style_size) {
                if (m.div_style_y > 0.0f) {
                    draw_div(m.div_style_y);
                }

                const char *target_id = m.style_size_per_device ? m.device_id : nullptr;
                float cur_scale = target_id ? GetEffectiveDeviceScale(st, target_id) : st.tray_scale;

                b->SetColor(pal.text_secondary);
                const wchar_t *style_hdr = Tr(m.style_size_per_device ? STR_DISPLAY_STYLE : STR_DISPLAY_STYLE_GLOBAL);
                rt->DrawText(style_hdr, static_cast<UINT32>(wcslen(style_hdr)), m.fmt_small.Get(),
                             MakeRect(lbl_l, m.style_label_y, lbl_r, m.style_label_y + 18.0f), b.Get());

                b->SetColor(dk ? MakeColor(1, 1, 1, 0.08f) : MakeColor(0, 0, 0, 0.06f));
                rt->FillRoundedRectangle(MakeRoundedRect(m.rc_seg_wrap, 9.0f, 9.0f), b.Get());

                float sp = ClampF(m.seg_pos, 0.0f, 3.0f);
                float seg_w = m.rc_seg[0].right - m.rc_seg[0].left;
                float pill_l = m.rc_seg[0].left + sp * seg_w;
                D2D1_RECT_F pill_rc = MakeRect(pill_l, m.rc_seg[0].top, pill_l + seg_w, m.rc_seg[0].bottom);

                b->SetColor(MakeColor(0, 0, 0, dk ? 0.28f : 0.07f));
                rt->FillRoundedRectangle(
                    MakeRoundedRect(MakeRect(pill_rc.left, pill_rc.top + 0.8f, pill_rc.right, pill_rc.bottom + 0.8f), 7.0f, 7.0f),
                    b.Get()
                );
                b->SetColor(dk ? HexColor(0x3A3A40, 1.0f) : HexColor(0xFFFFFF, 1.0f));
                rt->FillRoundedRectangle(MakeRoundedRect(pill_rc, 7.0f, 7.0f), b.Get());
                b->SetColor(dk ? MakeColor(1, 1, 1, 0.12f) : MakeColor(0, 0, 0, 0.07f));
                rt->DrawRoundedRectangle(MakeRoundedRect(pill_rc, 7.0f, 7.0f), b.Get(), 0.8f);

                static const wchar_t *kStyleNames[4] = { L"Octans", L"Nebula", L"Pulsar", L"Quasar" };
                for (int i = 0; i < 4; ++i) {
                    float dist = fabsf(sp - static_cast<float>(i));
                    float active_w = ClampF(1.0f - dist, 0.0f, 1.0f);
                    b->SetColor(LerpColor(pal.text_secondary, pal.text_primary, active_w));
                    rt->DrawText(kStyleNames[i], static_cast<UINT32>(wcslen(kStyleNames[i])), m.fmt_seg.Get(), m.rc_seg[i], b.Get());
                }

                /* Live Continuous Tray Size Slider */
                b->SetColor(pal.text_secondary);
                const wchar_t *size_hdr = Tr(m.style_size_per_device ? STR_TRAY_SIZE : STR_TRAY_SIZE_GLOBAL);
                rt->DrawText(size_hdr, static_cast<UINT32>(wcslen(size_hdr)), m.fmt_small.Get(),
                             MakeRect(lbl_l, m.slider_label_y, m.logical_w - 80.0f, m.slider_label_y + 18.0f), b.Get());

                wchar_t sbuf[32] = {};
                int pct_lbl = static_cast<int>(roundf(ClampF(cur_scale, 0.0f, kMaxTrayScale) * 100.0f));
                _snwprintf(sbuf, 31, L"%ls \u00b7 %d%%", DescribeScaleLabel(cur_scale), pct_lbl);
                b->SetColor(accent);
                rt->DrawText(sbuf, static_cast<UINT32>(wcslen(sbuf)), m.fmt_right.Get(),
                             MakeRect(m.logical_w - 96.0f, m.slider_label_y, lbl_r, m.slider_label_y + 18.0f), b.Get());

                float tl = m.rc_slider_track.left;
                float tr = m.rc_slider_track.right;
                float ty = (m.rc_slider_track.top + m.rc_slider_track.bottom) * 0.5f;
                float norm_s = ClampF(cur_scale / kMaxTrayScale, 0.0f, 1.0f);
                float thumb_x = LerpF(tl, tr, norm_s);

                b->SetColor(dk ? MakeColor(1, 1, 1, 0.14f) : MakeColor(0, 0, 0, 0.11f));
                rt->FillRoundedRectangle(MakeRoundedRect(m.rc_slider_track, 2.2f, 2.2f), b.Get());

                D2D1_RECT_F fill_rc = MakeRect(tl, m.rc_slider_track.top, thumb_x, m.rc_slider_track.bottom);
                if (fill_rc.right > fill_rc.left + 1.0f) {
                    b->SetColor(accent);
                    rt->FillRoundedRectangle(MakeRoundedRect(fill_rc, 2.2f, 2.2f), b.Get());
                }

                for (int t = 0; t <= 6; ++t) {
                    float tx = LerpF(tl, tr, static_cast<float>(t) / 6.0f);
                    bool is_def = (t == 2);
                    b->SetColor(is_def ? accent : (dk ? MakeColor(1, 1, 1, 0.22f) : MakeColor(0, 0, 0, 0.18f)));
                    rt->FillEllipse(MakeEllipse(tx, ty + 9.5f, is_def ? 1.8f : 1.2f, is_def ? 1.8f : 1.2f), b.Get());
                }

                float thumb_r = (m.dragging_slider || m.hover_zone == HIT_SLIDER) ? 7.6f : 6.8f;
                b->SetColor(MakeColor(0, 0, 0, dk ? 0.35f : 0.16f));
                rt->FillEllipse(MakeEllipse(thumb_x, ty + 0.8f, thumb_r + 0.8f, thumb_r + 0.8f), b.Get());
                b->SetColor(HexColor(0xFFFFFF, 1.0f));
                rt->FillEllipse(MakeEllipse(thumb_x, ty, thumb_r, thumb_r), b.Get());
                b->SetColor(accent);
                rt->DrawEllipse(MakeEllipse(thumb_x, ty, thumb_r - 0.5f, thumb_r - 0.5f), b.Get(), 1.4f);
            }

            /* 5. Delete / Remove Device row (always destructive red) */
            if (m.has_delete_device) {
                if (m.div_dev_del_y > 0.0f) {
                    draw_div(m.div_dev_del_y);
                }
                draw_row_bg(m.rc_delete, HIT_DELETE_DEVICE, true);
                b->SetColor(red_col);
                DrawTrashIcon(rt, b.Get(), m.round_stroke.Get(),
                              m.rc_delete.left + 16.0f, (m.rc_delete.top + m.rc_delete.bottom) * 0.5f, 5.4f);
                const wchar_t *del_lbl = Tr(STR_DELETE_DEVICE);
                rt->DrawText(del_lbl, static_cast<UINT32>(wcslen(del_lbl)), m.fmt_item.Get(),
                             MakeRect(m.rc_delete.left + 32.0f, m.rc_delete.top, m.rc_delete.right - 8.0f, m.rc_delete.bottom), b.Get());
            }

            if (m.style_size_per_device || m.mode == MENU_MODE_PANEL_GENERAL) {
                if (m.div_footer_y > 0.0f) {
                    draw_div(m.div_footer_y, true);
                }

                /* 6. Single compact Settings row (opens dedicated Settings page) */
                draw_row_bg(m.rc_settings, HIT_SETTINGS);
                {
                    float gcx = m.rc_settings.left + 16.0f;
                    float gcy = (m.rc_settings.top + m.rc_settings.bottom) * 0.5f;
                    b->SetColor(pal.text_secondary);
                    DrawSettingsSlidersIcon(rt, b.Get(), m.round_stroke.Get(), gcx, gcy, 5.6f);

                    float ax = m.rc_settings.right - 13.0f;
                    b->SetColor(pal.text_muted);
                    rt->DrawLine(MakePt(ax - 2.2f, gcy - 3.6f), MakePt(ax + 1.4f, gcy), b.Get(), 1.35f, m.round_stroke.Get());
                    rt->DrawLine(MakePt(ax + 1.4f, gcy), MakePt(ax - 2.2f, gcy + 3.6f), b.Get(), 1.35f, m.round_stroke.Get());
                }
                b->SetColor(pal.text_primary);
                const wchar_t *set_lbl = Tr(m.style_size_per_device ? STR_DEVICE_SETTINGS : STR_GLOBAL_SETTINGS);
                rt->DrawText(set_lbl, static_cast<UINT32>(wcslen(set_lbl)), m.fmt_item.Get(),
                             MakeRect(m.rc_settings.left + 32.0f, m.rc_settings.top, m.rc_settings.right - 24.0f, m.rc_settings.bottom), b.Get());

            }
            if (m.has_app_footer) {
                /* 7. Optional Demo Quick Chips (2x2) */
                if (m.has_demo) {
                    draw_div(m.div3_y, true);
                    b->SetColor(pal.text_muted);
                    rt->DrawText(L"Demo \u5feb\u6377\u8c03\u8bd5", 9, m.fmt_small.Get(),
                                 MakeRect(14.0f, m.demo_label_y, m.logical_w - 14.0f, m.demo_label_y + 16.0f), b.Get());

                    const wchar_t *labels[4] = {
                        L"\u7535\u91cf\u52a8\u6548 (D)",
                        L"\u5207\u6362\u5145\u7535",
                        L"\u4eae\u6697\u5207\u6362 (T)",
                        L"\u589e\u5220\u8bbe\u5907 (C)"
                    };
                    int zones[4] = { HIT_DEMO_DRAIN, HIT_DEMO_CHARGE, HIT_DEMO_THEME, HIT_DEMO_COUNT };
                    for (int i = 0; i < 4; ++i) {
                        bool hov = (m.hover_zone == zones[i]);
                        b->SetColor(hov
                            ? (dk ? MakeColor(1, 1, 1, 0.14f) : MakeColor(0, 0, 0, 0.09f))
                            : (dk ? MakeColor(1, 1, 1, 0.06f) : MakeColor(0, 0, 0, 0.04f)));
                        rt->FillRoundedRectangle(MakeRoundedRect(m.rc_demo[i], 7.0f, 7.0f), b.Get());
                        b->SetColor(pal.text_primary);
                        rt->DrawText(labels[i], static_cast<UINT32>(wcslen(labels[i])), m.fmt_seg.Get(), m.rc_demo[i], b.Get());
                    }
                }

                draw_div(m.div4_y, true);

                /* 8. About Octans (version, author, manual update check) */
                draw_row_bg(m.rc_about, HIT_ABOUT);
                {
                    float icx = m.rc_about.left + 16.0f;
                    float icy = (m.rc_about.top + m.rc_about.bottom) * 0.5f;
                    b->SetColor(pal.text_secondary);
                    rt->DrawEllipse(MakeEllipse(icx, icy, 5.4f, 5.4f), b.Get(), 1.25f);
                    rt->FillEllipse(MakeEllipse(icx, icy - 2.3f, 0.85f, 0.85f), b.Get());
                    rt->DrawLine(MakePt(icx, icy - 0.3f), MakePt(icx, icy + 2.9f), b.Get(), 1.35f, m.round_stroke.Get());
                }
                b->SetColor(pal.text_primary);
                const wchar_t *ab_lbl = Tr(STR_ABOUT_OCTANS);
                rt->DrawText(ab_lbl, static_cast<UINT32>(wcslen(ab_lbl)), m.fmt_item.Get(),
                             MakeRect(m.rc_about.left + 32.0f, m.rc_about.top, m.rc_about.right - 56.0f, m.rc_about.bottom), b.Get());
                if (st.auto_check_updates && st.update_available) {
                    b->SetColor(accent);
                    const wchar_t *nv_lbl = Tr(STR_NEW_VERSION_BADGE);
                    rt->DrawText(nv_lbl, static_cast<UINT32>(wcslen(nv_lbl)), m.fmt_right.Get(),
                                 MakeRect(m.rc_about.right - 56.0f, m.rc_about.top, m.rc_about.right - 10.0f, m.rc_about.bottom), b.Get());
                }

                /* 9. Quit Octans */
                draw_row_bg(m.rc_quit, HIT_QUIT, true);
                b->SetColor(m.hover_zone == HIT_QUIT ? red_col : pal.text_primary);
                const wchar_t *qt_lbl = Tr(STR_QUIT_OCTANS);
                rt->DrawText(qt_lbl, static_cast<UINT32>(wcslen(qt_lbl)), m.fmt_item.Get(),
                             MakeRect(m.rc_quit.left + 12.0f, m.rc_quit.top, m.rc_quit.right - 8.0f, m.rc_quit.bottom), b.Get());
            }
        }

        HRESULT hr = rt->EndDraw();
        if (hr == D2DERR_RECREATE_TARGET) {
            m.rt.Reset();
        }
    }

    BitBlt(target_dc, 0, 0, pw, ph, mem_dc, 0, 0, SRCCOPY);
    SelectObject(mem_dc, old_bmp);
    DeleteObject(bmp);
    DeleteDC(mem_dc);
}

static void RepaintMenu(MenuState &m) {
    if (m.hwnd) {
        InvalidateRect(m.hwnd, nullptr, FALSE);
        UpdateWindow(m.hwnd);
    }
}

static void StartMenuAnim(MenuState &m) {
    if (!m.hwnd) return;
    if (!m.anim_active) {
        QueryPerformanceCounter(&m.qpc_last);
        SetTimer(m.hwnd, TIMER_MENU_ANIM, 10, nullptr);
        m.anim_active = true;
    }
}

static void StopMenuAnim(MenuState &m) {
    if (m.anim_active && m.hwnd) {
        KillTimer(m.hwnd, TIMER_MENU_ANIM);
        m.anim_active = false;
    }
}

static bool IsAnyMouseBtnDown() {
    return ((GetAsyncKeyState(VK_LBUTTON) | GetAsyncKeyState(VK_RBUTTON) | GetAsyncKeyState(VK_MBUTTON)) & 0x8000) != 0;
}

static void StartUnfocusedWatch(MenuState &m) {
    if (!m.hwnd || m.done) return;
    m.watch_prev_btn_down = IsAnyMouseBtnDown();
    if (!m.unfocused_watch_active) {
        SetTimer(m.hwnd, TIMER_MENU_UNFOCUSED_WATCH, 30, nullptr);
        m.unfocused_watch_active = true;
    }
}

static void StopUnfocusedWatch(MenuState &m) {
    if (m.unfocused_watch_active && m.hwnd) {
        KillTimer(m.hwnd, TIMER_MENU_UNFOCUSED_WATCH);
        m.unfocused_watch_active = false;
    }
}

static void StepMenuAnim(MenuState &m) {
    LARGE_INTEGER now = {};
    QueryPerformanceCounter(&now);
    float dt = (m.qpc_freq.QuadPart > 0)
        ? static_cast<float>(static_cast<double>(now.QuadPart - m.qpc_last.QuadPart) / static_cast<double>(m.qpc_freq.QuadPart))
        : 0.016f;
    m.qpc_last = now;
    dt = ClampF(dt, 0.001f, 0.050f);

    float k = 1.0f - expf(-dt * 22.0f);
    bool active = false;

    auto step_val = [&](float &pos, float target) {
        if (fabsf(pos - target) > 0.003f) {
            pos = LerpF(pos, target, k);
            active = true;
        } else {
            pos = target;
        }
    };
    step_val(m.seg_pos, m.seg_target);
    step_val(m.alert_pos, m.alert_target);

    float k_rn = 1.0f - expf(-dt * 28.0f);
    if (fabsf(m.rename_t - m.rename_target) > 0.006f) {
        m.rename_t = LerpF(m.rename_t, m.rename_target, k_rn);
        active = true;
    } else {
        m.rename_t = m.rename_target;
    }

    RepaintMenu(m);
    if (!active) {
        StopMenuAnim(m);
    }
}

static int HitTestMenu(const MenuState &m, float dx, float dy) {
    const UiState &st = GetState();
    bool valid_dev = (m.device_index >= 0 && static_cast<size_t>(m.device_index) < st.device_count);

    if (m.has_scan_devices && PtInR(m.rc_scan_devices, dx, dy)) return HIT_SCAN_DEVICES;
    if (m.has_rename && PtInR(m.rc_rename_btn, dx, dy)) return HIT_RENAME_DEVICE;
    if (m.has_alert && PtInR(m.rc_alert, dx, dy)) {
        if (valid_dev && IsDeviceAlertEnabled(st, st.devices[m.device_index].id)) {
            if (PtInR(m.rc_alert_minus, dx, dy)) return HIT_ALERT_MINUS;
            if (PtInR(m.rc_alert_plus, dx, dy)) return HIT_ALERT_PLUS;
            if (PtInR(m.rc_alert_step, dx, dy)) return HIT_NONE;
        }
        return HIT_ALERT_TOGGLE;
    }
    if (m.has_kind_picker) {
        for (int i = 0; i < kKindChoiceCount; ++i) {
            if (PtInR(m.rc_kind[i], dx, dy)) return HIT_KIND_0 + i;
        }
    }
    if (m.has_style_size) {
        if (PtInR(m.rc_seg[0], dx, dy)) return HIT_SEG_OCTANS;
        if (PtInR(m.rc_seg[1], dx, dy)) return HIT_SEG_NEBULA;
        if (PtInR(m.rc_seg[2], dx, dy)) return HIT_SEG_PULSAR;
        if (PtInR(m.rc_seg[3], dx, dy)) return HIT_SEG_QUASAR;
        if (PtInR(m.rc_slider_hit, dx, dy)) return HIT_SLIDER;
    }
    if (m.has_delete_device && PtInR(m.rc_delete, dx, dy)) return HIT_DELETE_DEVICE;
    if ((m.style_size_per_device || m.mode == MENU_MODE_PANEL_GENERAL) && PtInR(m.rc_settings, dx, dy))
        return HIT_SETTINGS;
    if (m.has_app_footer) {
        if (m.has_demo) {
            if (PtInR(m.rc_demo[0], dx, dy)) return HIT_DEMO_DRAIN;
            if (PtInR(m.rc_demo[1], dx, dy)) return HIT_DEMO_CHARGE;
            if (PtInR(m.rc_demo[2], dx, dy)) return HIT_DEMO_THEME;
            if (PtInR(m.rc_demo[3], dx, dy)) return HIT_DEMO_COUNT;
        }
        if (PtInR(m.rc_about, dx, dy)) return HIT_ABOUT;
        if (PtInR(m.rc_quit, dx, dy)) return HIT_QUIT;
    }
    return HIT_NONE;
}

static void UpdateSliderFromX(MenuState &m, float dx) {
    float tl = m.rc_slider_track.left;
    float tr = m.rc_slider_track.right;
    if (tr <= tl) return;
    float raw = ClampF((dx - tl) / (tr - tl), 0.0f, 1.0f) * kMaxTrayScale;
    for (int t = 0; t <= 6; ++t) {
        float tick = static_cast<float>(t) * 0.25f;
        if (fabsf(raw - tick) < 0.04f) {
            raw = tick;
            break;
        }
    }
    float quant = ClampF(roundf(raw * 50.0f) / 50.0f, 0.0f, kMaxTrayScale);
    const UiState &st = GetState();
    if (m.style_size_per_device) {
        const char *did = m.device_id;
        float cur = GetEffectiveDeviceScale(st, did);
        if (!HasDeviceScaleOverride(st, did) || fabsf(quant - cur) >= 0.015f) {
            ActionSetDeviceScale(did, quant);
            RepaintMenu(m);
        }
    } else {
        if (st.scale_override_count > 0 || fabsf(quant - st.tray_scale) >= 0.015f) {
            ActionSetTrayScale(quant);
            RepaintMenu(m);
        }
    }
}

static LRESULT CALLBACK AppleMenuProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto *m = reinterpret_cast<MenuState *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    // A refresh can reorder or remove devices while a popup is open.
    if (m && m->device_id[0] && (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONUP ||
        msg == WM_MOUSEMOVE || msg == WM_MOUSEWHEEL || msg == WM_LBUTTONDBLCLK || msg == WM_KEYDOWN)) {
        const int i = MenuDeviceIndex(*m);
        if (i < 0) {
            DismissMenu(*m, true);
            return 0;
        }
        m->device_index = i;
    }

    switch (msg) {
        case WM_NCCREATE: {
            auto *cs = reinterpret_cast<CREATESTRUCTW *>(lp);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
            return DefWindowProcW(hwnd, msg, wp, lp);
        }

        case WM_SETCURSOR:
            if (m && LOWORD(lp) == HTCLIENT) {
                if (m->edit_hwnd && reinterpret_cast<HWND>(wp) == m->edit_hwnd) {
                    SetCursor(LoadCursorW(nullptr, IDC_IBEAM));
                    return TRUE;
                }
                if (m->is_editing_name) {
                    POINT cur = {};
                    if (GetCursorPos(&cur) && ScreenToClient(hwnd, &cur)) {
                        float scale = static_cast<float>(m->dpi) / 96.0f;
                        float cx = static_cast<float>(cur.x) / scale;
                        float cy = static_cast<float>(cur.y) / scale;
                        if (PtInR(m->rc_rename_box, cx, cy)) {
                            SetCursor(LoadCursorW(nullptr, IDC_IBEAM));
                            return TRUE;
                        }
                    }
                }
                bool interactive = (m->hover_zone != HIT_NONE || m->dragging_slider);
                SetCursor(LoadCursorW(nullptr, interactive ? IDC_HAND : IDC_ARROW));
                return TRUE;
            }
            break;

        case WM_LBUTTONDBLCLK:
            if (m && m->has_rename && !m->is_editing_name) {
                float scale = static_cast<float>(m->dpi) / 96.0f;
                float dx = static_cast<float>(static_cast<short>(LOWORD(lp))) / scale;
                float dy = static_cast<float>(static_cast<short>(HIWORD(lp))) / scale;
                if (PtInR(m->rc_rename_box, dx, dy)) {
                    BeginInlineRename(*m);
                    return 0;
                }
            }
            return 0;

        case WM_TIMER:
            if (m && wp == TIMER_MENU_ANIM) {
                StepMenuAnim(*m);
                return 0;
            }
            if (m && wp == TIMER_MENU_UNFOCUSED_WATCH) {
                if (m->done || m->child_modal_open || GetForegroundWindow() == hwnd) {
                    StopUnfocusedWatch(*m);
                    return 0;
                }
                if (m->dragging_slider) {
                    m->watch_prev_btn_down = IsAnyMouseBtnDown();
                    return 0;
                }
                if ((GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0 &&
                    (GetTickCount64() - m->submodal_closed_ms) >= 80ULL) {
                    StopUnfocusedWatch(*m);
                    DismissMenu(*m, false);
                    return 0;
                }
                bool cur_down = IsAnyMouseBtnDown();
                if (cur_down && !m->watch_prev_btn_down &&
                    (GetTickCount64() - m->submodal_closed_ms) >= 80ULL) {
                    POINT pt = {};
                    RECT mrc = {};
                    if (GetCursorPos(&pt) && GetWindowRect(hwnd, &mrc) && !PtInRect(&mrc, pt)) {
                        bool clicked_owner = false;
                        if (m->owner && m->owner == PanelGetHwnd() && IsWindowVisible(m->owner)) {
                            RECT orc = {};
                            if (GetWindowRect(m->owner, &orc) && PtInRect(&orc, pt)) {
                                clicked_owner = true;
                            }
                        }
                        StopUnfocusedWatch(*m);
                        DismissMenu(*m, !clicked_owner);
                        return 0;
                    }
                }
                m->watch_prev_btn_down = cur_down;
                return 0;
            }
            break;

        case WM_MOUSEMOVE:
            if (m) {
                if (!m->mouse_tracked) {
                    TRACKMOUSEEVENT tme = {};
                    tme.cbSize = sizeof(tme);
                    tme.dwFlags = TME_LEAVE;
                    tme.hwndTrack = hwnd;
                    TrackMouseEvent(&tme);
                    m->mouse_tracked = true;
                }
                float scale = static_cast<float>(m->dpi) / 96.0f;
                float dx = static_cast<float>(static_cast<short>(LOWORD(lp))) / scale;
                float dy = static_cast<float>(static_cast<short>(HIWORD(lp))) / scale;
                if (m->dragging_slider) {
                    UpdateSliderFromX(*m, dx);
                    return 0;
                }
                int hz = HitTestMenu(*m, dx, dy);
                if (hz != m->hover_zone) {
                    m->hover_zone = hz;
                    LPWSTR cur_id = (m->is_editing_name && PtInR(m->rc_rename_box, dx, dy))
                        ? IDC_IBEAM
                        : (hz != HIT_NONE ? IDC_HAND : IDC_ARROW);
                    SetCursor(LoadCursorW(nullptr, cur_id));
                    RepaintMenu(*m);
                }
            }
            return 0;

        case WM_MOUSELEAVE:
            if (m) {
                m->mouse_tracked = false;
                if (!m->dragging_slider && m->hover_zone != HIT_NONE) {
                    m->hover_zone = HIT_NONE;
                    RepaintMenu(*m);
                }
            }
            return 0;

        case WM_COMMAND:
            if (m && LOWORD(wp) == IDC_INLINE_RENAME_EDIT && HIWORD(wp) == EN_KILLFOCUS) {
                if (m->is_editing_name && !m->committing_edit) {
                    CommitInlineRename(*m);
                }
                return 0;
            }
            break;

        case WM_CTLCOLOREDIT:
            if (m && reinterpret_cast<HWND>(lp) == m->edit_hwnd) {
                HDC hdc = reinterpret_cast<HDC>(wp);
                bool dk = GetState().is_dark;
                SetBkColor(hdc, dk ? RGB(46, 46, 51) : RGB(255, 255, 255));
                SetTextColor(hdc, dk ? RGB(245, 245, 247) : RGB(28, 28, 30));
                return reinterpret_cast<LRESULT>(m->edit_brush);
            }
            break;

        case WM_MOUSEACTIVATE:
            // Activation dismisses the owned settings popup before button-up.
            if (m && m->child_modal_open && HIWORD(lp) == WM_LBUTTONDOWN)
                m->closing_settings = true;
            break;
        case WM_LBUTTONDOWN:
            if (m) {
                if (GetForegroundWindow() != hwnd) {
                    SetForegroundWindow(hwnd);
                    SetActiveWindow(hwnd);
                }
                float scale = static_cast<float>(m->dpi) / 96.0f;
                float dx = static_cast<float>(static_cast<short>(LOWORD(lp))) / scale;
                float dy = static_cast<float>(static_cast<short>(HIWORD(lp))) / scale;
                int hz = HitTestMenu(*m, dx, dy);
                if (m->is_editing_name) {
                    if (hz == HIT_RENAME_DEVICE) {
                        m->skip_next_rename_click = true;
                        CommitInlineRename(*m);
                        return 0;
                    }
                    if (PtInR(m->rc_rename_box, dx, dy)) {
                        if (m->edit_hwnd) SetFocus(m->edit_hwnd);
                        return 0;
                    }
                    CommitInlineRename(*m);
                }
                if (hz == HIT_SLIDER) {
                    m->dragging_slider = true;
                    SetCapture(hwnd);
                    UpdateSliderFromX(*m, dx);
                }
            }
            return 0;

        case WM_LBUTTONUP:
            if (m) {
                if (m->dragging_slider) {
                    m->dragging_slider = false;
                    ReleaseCapture();
                    RepaintMenu(*m);
                    return 0;
                }
                float scale = static_cast<float>(m->dpi) / 96.0f;
                float dx = static_cast<float>(static_cast<short>(LOWORD(lp))) / scale;
                float dy = static_cast<float>(static_cast<short>(HIWORD(lp))) / scale;
                int hz = HitTestMenu(*m, dx, dy);
                bool closing_settings = m->closing_settings;
                m->closing_settings = false;
                bool skip_ren = m->skip_next_rename_click;
                m->skip_next_rename_click = false;

                switch (hz) {
                    case HIT_SCAN_DEVICES:
                        m->pending_post_action = 3;
                        DismissMenu(*m, false);
                        break;
                    case HIT_RENAME_DEVICE:
                        if (skip_ren) {
                            break;
                        } else if (m->is_editing_name) {
                            CommitInlineRename(*m);
                        } else {
                            BeginInlineRename(*m);
                        }
                        break;
                    case HIT_ALERT_TOGGLE: {
                        const UiState &st = GetState();
                        if (m->device_index >= 0 && static_cast<size_t>(m->device_index) < st.device_count) {
                            const char *did = m->device_id;
                            bool next_en = !IsDeviceAlertEnabled(st, did);
                            int thr = GetDeviceAlertThreshold(st, did);
                            ActionSetDeviceAlert(did, next_en, thr);
                            m->alert_target = next_en ? 1.0f : 0.0f;
                            StartMenuAnim(*m);
                        }
                        break;
                    }
                    case HIT_ALERT_MINUS:
                    case HIT_ALERT_PLUS: {
                        const UiState &st = GetState();
                        if (m->device_index >= 0 && static_cast<size_t>(m->device_index) < st.device_count) {
                            const char *did = m->device_id;
                            int cur = GetDeviceAlertThreshold(st, did);
                            int next = (hz == HIT_ALERT_MINUS)
                                ? (((cur - 1) / 5) * 5)
                                : (((cur / 5) + 1) * 5);
                            if (next < 5) next = 5;
                            if (next > 30) next = 30;
                            ActionSetDeviceAlert(did, true, next);
                            RepaintMenu(*m);
                        }
                        break;
                    }
                    case HIT_KIND_0:
                    case HIT_KIND_1:
                    case HIT_KIND_2:
                    case HIT_KIND_3:
                    case HIT_KIND_4:
                    case HIT_KIND_5:
                    case HIT_KIND_6: {
                        const UiState &st = GetState();
                        int ki = hz - HIT_KIND_0;
                        if (ki >= 0 && ki < kKindChoiceCount &&
                            m->device_index >= 0 && static_cast<size_t>(m->device_index) < st.device_count) {
                            ActionSetDeviceKind(st.devices[m->device_index].id, kKindChoices[ki]);
                            RepaintMenu(*m);
                        }
                        break;
                    }
                    case HIT_DELETE_DEVICE:
                        m->pending_post_action = 4;
                        DismissMenu(*m, false);
                        break;
                    case HIT_SEG_OCTANS:
                    case HIT_SEG_NEBULA:
                    case HIT_SEG_PULSAR:
                    case HIT_SEG_QUASAR: {
                        int si = (hz == HIT_SEG_OCTANS) ? 0
                            : ((hz == HIT_SEG_NEBULA) ? 1
                            : ((hz == HIT_SEG_PULSAR) ? 2 : 3));
                        if (m->style_size_per_device) {
                            ActionSetDeviceStyle(m->device_id, si);
                        } else {
                            ActionToggleTrayStyle(static_cast<TrayStyle>(si));
                        }
                        m->seg_target = static_cast<float>(si);
                        StartMenuAnim(*m);
                        break;
                    }
                    case HIT_SETTINGS: {
                        if (closing_settings || m->child_modal_open) break;
                        m->child_modal_open = true;
                        bool close_all = ShowSettingsDialog(hwnd, m->device_id);
                        HMONITOR feedback_monitor = ConsumePendingFeedbackMonitor();
                        m->submodal_closed_ms = GetTickCount64();
                        m->child_modal_open = false;
                        if (close_all) {
                            DismissMenu(*m, true);
                            if (PanelIsVisible()) {
                                PanelHide();
                            }
                            if (feedback_monitor) {
                                ShowFeedbackWindow(feedback_monitor);
                            }
                            break;
                        }
                        if (!m->done) {
                            SetForegroundWindow(hwnd);
                            SetActiveWindow(hwnd);
                            RepaintMenu(*m);
                            if (GetForegroundWindow() != hwnd) {
                                StartUnfocusedWatch(*m);
                            }
                        }
                        break;
                    }
                    case HIT_DEMO_DRAIN:
                        ActionRunDemoAction(1);
                        break;
                    case HIT_DEMO_CHARGE:
                        ActionRunDemoAction(2);
                        break;
                    case HIT_DEMO_THEME: {
                        ActionRunDemoAction(3);
                        BOOL dk = GetState().is_dark ? TRUE : FALSE;
                        DwmSetWindowAttribute(hwnd, 20, &dk, sizeof(dk));
                        RepaintMenu(*m);
                        break;
                    }
                    case HIT_DEMO_COUNT:
                        ActionRunDemoAction(4);
                        break;
                    case HIT_ABOUT:
                        m->pending_post_action = 5;
                        DismissMenu(*m, false);
                        break;
                    case HIT_QUIT:
                        m->pending_post_action = 2;
                        DismissMenu(*m, false);
                        break;
                    default:
                        break;
                }
            }
            return 0;

        case WM_MOUSEWHEEL:
            if (m && m->has_style_size) {
                short delta = GET_WHEEL_DELTA_WPARAM(wp);
                float step = (delta > 0) ? 0.05f : -0.05f;
                const UiState &st = GetState();
                if (m->style_size_per_device) {
                    const char *did = m->device_id;
                    ActionSetDeviceScale(did, ClampF(GetEffectiveDeviceScale(st, did) + step, 0.0f, kMaxTrayScale));
                } else {
                    ActionSetTrayScale(ClampF(st.tray_scale + step, 0.0f, kMaxTrayScale));
                }
                RepaintMenu(*m);
                return 0;
            }
            break;

        case WM_CAPTURECHANGED:
            if (m && m->dragging_slider) {
                m->dragging_slider = false;
                RepaintMenu(*m);
            }
            return 0;

        case WM_KEYDOWN:
            if (m && wp == VK_ESCAPE) {
                DismissMenu(*m, false);
                return 0;
            }
            break;

        case WM_ACTIVATE:
            if (m) {
                if (LOWORD(wp) != WA_INACTIVE) {
                    StopUnfocusedWatch(*m);
                } else if (m->ready_for_dismiss && !m->dragging_slider && !m->child_modal_open) {
                    if ((GetTickCount64() - m->submodal_closed_ms) >= 250ULL) {
                        HWND activated = reinterpret_cast<HWND>(lp);
                        DismissMenu(*m, activated != m->owner);
                    } else {
                        StartUnfocusedWatch(*m);
                    }
                }
            }
            return 0;

        case WM_ACTIVATEAPP:
            if (m && wp == FALSE && m->ready_for_dismiss && !m->dragging_slider &&
                !m->child_modal_open && (GetTickCount64() - m->submodal_closed_ms) >= 250ULL) {
                DismissMenu(*m, true);
            }
            return 0;

        case WM_KILLFOCUS:
            if (m && m->ready_for_dismiss && !m->dragging_slider &&
                !m->child_modal_open && (GetTickCount64() - m->submodal_closed_ms) >= 250ULL) {
                HWND next_w = reinterpret_cast<HWND>(wp);
                if (next_w != hwnd && next_w != m->edit_hwnd) {
                    DismissMenu(*m, next_w != m->owner);
                }
            }
            return 0;

        case WM_CANCELMODE:
            if (m && m->ready_for_dismiss && !m->dragging_slider &&
                !m->child_modal_open && (GetTickCount64() - m->submodal_closed_ms) >= 250ULL) {
                DismissMenu(*m, true);
            }
            return 0;

        case WM_PRINTCLIENT:
            if (m) RenderMenuToDC(*m, reinterpret_cast<HDC>(wp));
            return 0;
        case WM_PAINT: {
            PAINTSTRUCT ps = {};
            HDC hdc = BeginPaint(hwnd, &ps);
            if (m) RenderMenuToDC(*m, hdc);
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

void ShowApplePopoverMenu(HWND owner, int screen_x, int screen_y, int device_index, MenuMode mode) {
    static const wchar_t *kMenuClass = L"OctansAppleMenuWnd";
    static bool registered = false;
    HINSTANCE hinst = GetModuleHandleW(nullptr);
    if (!registered) {
        WNDCLASSEXW wc = {};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
        wc.lpfnWndProc = AppleMenuProc;
        wc.hInstance = hinst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = kMenuClass;
        RegisterClassExW(&wc);
        registered = true;
    }

    POINT pt = { screen_x, screen_y };
    HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi = {};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(mon, &mi);

    const UiState &st = GetState();
    MenuState m = {};
    m.owner = owner;
    m.mode = mode;
    m.device_index = device_index;
    m.dpi = GetMonitorDpiSafe(mon, owner);
    QueryPerformanceFrequency(&m.qpc_freq);
    bool valid_dev = (device_index >= 0 && static_cast<size_t>(device_index) < st.device_count);
    TrayStyle init_style = st.tray_style;
    if (valid_dev && (mode == MENU_MODE_PANEL_DEVICE || mode == MENU_MODE_TRAY)) {
        init_style = GetEffectiveDeviceStyle(st, st.devices[device_index].id);
        strcpy(m.device_id, st.devices[device_index].id);
    }
    m.seg_pos = m.seg_target = static_cast<float>(static_cast<int>(init_style));
    bool alert_on = valid_dev ? IsDeviceAlertEnabled(st, st.devices[device_index].id) : false;
    m.alert_pos = m.alert_target = alert_on ? 1.0f : 0.0f;
    LayoutMenu(m);

    if (m.logical_h < 24.0f) return;

    float scale = static_cast<float>(m.dpi) / 96.0f;
    int px_w = static_cast<int>(ceilf(m.logical_w * scale));
    int px_h = static_cast<int>(ceilf(m.logical_h * scale));
    int margin = static_cast<int>(ceilf(8.0f * scale));

    RECT safe = ComputeMonitorSafeWorkRect(mi);
    int x = screen_x;
    int y = screen_y;
    if (mode == MENU_MODE_TRAY) {
        /* Align left edge at cursor and expand to the right, docking 0px flush against taskbar edge */
        x = screen_x;
        if (x + px_w > safe.right - margin) x = safe.right - margin - px_w;
        if (x < safe.left + margin) x = safe.left + margin;

        if (screen_y < safe.top + static_cast<int>(64.0f * scale)) {
            y = safe.top;
        } else {
            y = safe.bottom - px_h;
        }
        if (y < safe.top) y = safe.top;
        if (y + px_h > safe.bottom) y = safe.bottom - px_h;
    } else {
        if (x + px_w > safe.right - margin) x = safe.right - margin - px_w;
        if (x < safe.left + margin) x = safe.left + margin;
        if (y + px_h > safe.bottom - margin) y = screen_y - px_h - margin;
        if (y + px_h > safe.bottom - margin) y = safe.bottom - margin - px_h;
        if (y < safe.top + margin) y = safe.top + margin;
    }

    HWND hwnd = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
        kMenuClass,
        L"OctansMenu",
        WS_POPUP | WS_CLIPCHILDREN,
        x, y, px_w, px_h,
        owner,
        nullptr,
        hinst,
        &m
    );
    if (!hwnd) return;
    m.hwnd = hwnd;
    GetState().active_menu_hwnd = hwnd;
    DisableWindowIme(hwnd);

    BOOL dark_val = GetState().is_dark ? TRUE : FALSE;
    DwmSetWindowAttribute(hwnd, 20, &dark_val, sizeof(dark_val));
    SetPopupCorners(hwnd, px_w, px_h, m.dpi, mode == MENU_MODE_TRAY ||
                    y + px_h + MulDiv(64, m.dpi, 96) > safe.bottom);

    m.created_ms = GetTickCount64();
    m.ready_for_dismiss = false;
    FadePopup(hwnd, true);
    SetForegroundWindow(hwnd);
    SetActiveWindow(hwnd);
    RepaintMenu(m);
    m.ready_for_dismiss = true;

    MSG msg = {};
    while (!m.done && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (m.done) break;
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE) {
            if (m.is_editing_name) {
                CancelInlineRename(m);
                continue;
            }
            DismissMenu(m, false);
            break;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    if (m.is_editing_name) {
        CommitInlineRename(m);
    }
    DestroyInlineRenameControls(m);
    StopMenuAnim(m);
    StopUnfocusedWatch(m);
    GetState().active_menu_hwnd = nullptr;

    int post_action = m.pending_post_action;
    bool dismissed_outside = m.dismissed_by_outside;

    m.rt.Reset();
    m.round_stroke.Reset();
    m.fmt_right.Reset();
    m.fmt_seg.Reset();
    m.fmt_small.Reset();
    m.fmt_dev_name.Reset();
    m.fmt_item.Reset();
    m.dwrite.Reset();
    m.d2d_factory.Reset();
    DestroyWindow(hwnd);

    if (owner && owner == PanelGetHwnd() && PanelIsVisible()) {
        if (post_action == 0 && dismissed_outside) {
            PanelHide();
        } else if (post_action == 0) {
            SetForegroundWindow(owner);
        }
    }

    if (post_action == 1) {
        ActionPromptRenameDevice(MenuDeviceIndex(m));
    } else if (post_action == 2) {
        ActionRequestQuit();
    } else if (post_action == 3) {
        ActionTriggerFullScan();
    } else if (post_action == 4) {
        if (MenuDeviceIndex(m) >= 0) ActionRemoveDevice(m.device_id);
    } else if (post_action == 5) {
        ActionShowAboutDialog();
    }
}

} /* namespace octans_ui */
