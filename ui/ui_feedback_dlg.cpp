#include "ui_feedback_dlg.h"
#include "ui_diagnostics.h"
#include "ui_feedback_send.h"
#include "ui_i18n.h"
#include "ui_theme.h"
#include "ui_fonts.h"
#include "ui_glyphs.h"
#include "octans_version.h"
#include "octans_fb_fmt.h"

#include <shellapi.h>
#include <mmsystem.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

namespace octans_ui {

static constexpr UINT_PTR TIMER_FB_ANIM = 1;

static constexpr int IDC_FB_BRAND = 3001;
static constexpr int IDC_FB_MODEL = 3002;
static constexpr int IDC_FB_DESC = 3003;
static constexpr int IDC_FB_CONTACT = 3004;
static constexpr int IDC_FB_SHEET = 3005;
static constexpr int IDC_FB_TITLE = 3006;

enum FbHit : int {
    FB_HIT_NONE = 0,
    FB_HIT_CLOSE,
    FB_HIT_SEG_GITHUB,
    FB_HIT_SEG_DIRECT,
    FB_HIT_TYPE_0,
    FB_HIT_TYPE_1,
    FB_HIT_TYPE_2,
    FB_HIT_BRAND,
    FB_HIT_MODEL,
    FB_HIT_CONN_0,
    FB_HIT_CONN_1,
    FB_HIT_CONN_2,
    FB_HIT_TITLE,
    FB_HIT_DESC,
    FB_HIT_CONFIRM,
    FB_HIT_DIAG,
    FB_HIT_DIAG_VIEW,
    FB_HIT_CONTACT,
    FB_HIT_SUBMIT,
    FB_HIT_TOAST_COPY,
    FB_HIT_ERR_ACTION,
    FB_HIT_TICKET_COPY,
    FB_HIT_DONE,
    FB_HIT_SHEET_PREV,
    FB_HIT_SHEET_NEXT,
    FB_HIT_SHEET_COPY,
    FB_HIT_SHEET_CLOSE,
    FB_HIT_SHEET_BACKDROP,
    FB_HIT_SHEET_SCROLL,
    FB_HIT_GH_OK,
    FB_HIT_GH_CANCEL,
    FB_HIT_GH_BACKDROP,
    FB_HIT_MAX
};

enum FbDiagState : int {
    FB_DIAG_IDLE = 0,
    FB_DIAG_RUNNING,
    FB_DIAG_SUCCESS,
    FB_DIAG_FAILED
};

struct FbDraft {
    bool has;
    wchar_t brand[48];
    wchar_t model[64];
    wchar_t title[81];
    wchar_t idea[1001];
    wchar_t desc[1001];
    wchar_t contact[64];
    int type;
    int conn;
    int route;
};

struct FeedbackState {
    HWND hwnd = nullptr;
    HWND brand = nullptr;
    HWND model = nullptr;
    HWND title = nullptr;
    HWND desc = nullptr;
    HWND contact = nullptr;
    HWND sheet = nullptr;
    HFONT font_edit = nullptr;
    HFONT font_sheet = nullptr;
    HBRUSH edit_brush = nullptr;
    HBRUSH sheet_brush = nullptr;

    UINT dpi = 96;
    bool compact = false;
    float logical_w = 420.0f;
    float logical_h = 600.0f;

    int type = -1;          /* 0 adaptation, 1 bug, 2 suggestion */
    int conn = -1;          /* 0 2.4G, 1 Bluetooth, 2 Wired */
    int route = 0;          /* 0 GitHub, 1 direct */
    bool direct_available = false;
    bool confirm = false;
    bool content_ok = false;
    bool step3_ok = false;
    int gh_toast_kind = 0;  /* 0 none, 1 diag (adapt/bug), 2 idea only */

    int diag_state = FB_DIAG_IDLE;
    octans_diag_request_t diag_request = {};
    float diag_vis_t = 0.0f;  /* smoothed 0 idle, 1 running, 2 success */
    uint64_t diag_fail_ms = 0;
    char *report = nullptr;
    size_t report_len = 0;
    bool NeedsAttachment() const { return type != 2 && report_len > 60000u; }
    int SheetPages() const { return int((report_len + SheetPageBytes - 1) / SheetPageBytes); }
    fb_diag_summary_t summary = {};

    bool sending = false;
    bool submitted = false;
    int send_error = 0;
    bool remote_off = false;
    char ticket[16] = {};

    bool sheet_open = false;
    bool sheet_edit_shown = false;
    bool gh_confirm_open = false;   /* GitHub paste-confirm modal is showing */
    float gh_confirm_t = 0.0f;      /* modal fade-in */
    char gh_url[FB_GITHUB_URL_CAP] = {};
    int gh_url_status = -1;
    bool gh_url_ready = false;
    bool clearing = false;
    int sheet_scroll_drag = 0;
    int sheet_scroll_drag_y = 0;
    int sheet_scroll_start_line = 0;
    uint64_t copied_until = 0;
    uint64_t toast_until = 0;
    uint64_t ticket_copied_until = 0;

    bool mouse_tracked = false;
    int hover_hit = FB_HIT_NONE;
    int pressed_hit = FB_HIT_NONE;
    int focused_hit = FB_HIT_NONE;
    int focused_edit = 0;   /* 1 brand, 2 model, 3 desc, 4 contact, 5 sheet, 6 title */
    bool keyboard_nav = false;
    int mouse_x = -1;
    int mouse_y = -1;

    uint64_t intro_start_ms = 0;
    uint64_t shake_start_ms = 0;
    int shake_hit = FB_HIT_NONE;

    bool anim_active = false;
    bool anim_period_active = false;
    LARGE_INTEGER qpc_freq = {};
    LARGE_INTEGER qpc_last = {};

    float dv[FB_HIT_MAX] = {};   /* hover */
    float pr[FB_HIT_MAX] = {};   /* press */
    float check_t[5] = {};
    float confirm_t = 0.0f;
    float focus_t[7] = {};
    float seg_pos = 0.0f;
    float seg_target = 0.0f;
    float main_col = 0.0f;
    float main_col_target = 0.0f;
    float main_text = 0.0f;
    float main_text_target = 0.0f;
    float short_t = 1.0f;
    float form_t = 1.0f;
    float start_short = 1.0f;
    float start_device = 1.0f;
    float device_t = 1.0f;
    float diag_t = 1.0f;
    float warn_t = 0.0f;
    float contact_t = 0.0f;
    float timeline_pos = 0.0f;
    float timeline_target = 0.0f;
    float theme_blend = 0.0f;
    float theme_target = 0.0f;
    float sheet_t = 0.0f;
    float sheet_target = 0.0f;
    int sheet_page = 0;
    float toast_t = 0.0f;
    float toast_target = 0.0f;
    float err_t = 0.0f;
    float err_target = 0.0f;
    float success_t = 0.0f;
    float spinner = 0.0f;
    float breath = 0.0f;

    D2D1_RECT_F rc_header = {};
    D2D1_RECT_F rc_close = {};
    D2D1_RECT_F rc_seg = {};
    D2D1_RECT_F rc_seg_btn[2] = {};
    D2D1_RECT_F rc_hint = {};
    D2D1_RECT_F rc_step_title[3] = {};
    D2D1_RECT_F rc_type_chip[3] = {};
    D2D1_RECT_F rc_lbl_brand = {};
    D2D1_RECT_F rc_lbl_model = {};
    D2D1_RECT_F rc_lbl_conn = {};
    D2D1_RECT_F rc_lbl_title = {};
    D2D1_RECT_F rc_title = {};
    D2D1_RECT_F rc_lbl_desc = {};
    D2D1_RECT_F rc_lbl_contact = {};
    D2D1_RECT_F rc_brand = {};
    D2D1_RECT_F rc_model = {};
    D2D1_RECT_F rc_conn_chip[3] = {};
    D2D1_RECT_F rc_desc = {};
    D2D1_RECT_F rc_confirm = {};
    D2D1_RECT_F rc_warn = {};
    D2D1_RECT_F rc_diag = {};
    D2D1_RECT_F rc_diag_view = {};
    D2D1_RECT_F rc_contact = {};
    D2D1_RECT_F rc_submit = {};
    D2D1_RECT_F rc_toast = {};
    D2D1_RECT_F rc_err = {};
    D2D1_RECT_F rc_err_action = {};
    D2D1_RECT_F rc_ticket = {};
    D2D1_RECT_F rc_ticket_copy = {};
    D2D1_RECT_F rc_done = {};
    D2D1_RECT_F rc_sheet = {};
    D2D1_RECT_F rc_sheet_edit = {};
    D2D1_RECT_F rc_sheet_prev = {};
    D2D1_RECT_F rc_sheet_next = {};
    D2D1_RECT_F rc_sheet_copy = {};
    D2D1_RECT_F rc_sheet_close = {};
    D2D1_RECT_F rc_sheet_scroll = {};
    D2D1_RECT_F rc_gh_panel = {};
    D2D1_RECT_F rc_gh_ok = {};
    D2D1_RECT_F rc_gh_cancel = {};
    D2D1_RECT_F rc_toast_copy = {};
    float badge_cy[4] = {};
    uint64_t success_start_ms = 0;

    ComPtr<ID2D1Factory> d2d_factory;
    ComPtr<ID2D1DCRenderTarget> rt;
    ComPtr<ID2D1StrokeStyle> round_stroke;
    ComPtr<ID2D1Layer> layer;
    ComPtr<IDWriteFactory> dwrite;
    ComPtr<IDWriteTextFormat> fmt_title;
    ComPtr<IDWriteTextFormat> fmt_title_c;
    ComPtr<IDWriteTextFormat> fmt_step;
    ComPtr<IDWriteTextFormat> fmt_lbl;
    ComPtr<IDWriteTextFormat> fmt_body;
    ComPtr<IDWriteTextFormat> fmt_hint;
    ComPtr<IDWriteTextFormat> fmt_gh_body;
    ComPtr<IDWriteTextFormat> fmt_chip;
    ComPtr<IDWriteTextFormat> fmt_badge;
    ComPtr<IDWriteTextFormat> fmt_btn;
    ComPtr<IDWriteTextFormat> fmt_mono;
};

static FeedbackState g_fb;
static FbDraft g_draft;

static void ClearReport(FeedbackState &s) {
    if (s.report) HeapFree(GetProcessHeap(), 0, s.report);
    s.report = nullptr;
    s.report_len = 0;
    s.summary = {};
    s.diag_state = FB_DIAG_IDLE;
    s.gh_toast_kind = 0;
}

static bool StoreReport(FeedbackState &s, const char *report, size_t len) {
    if (!report || !len || len >= OCTANS_AGENT_REPORT_CAP || memchr(report, 0, len)) return false;
    s.report = static_cast<char *>(HeapAlloc(GetProcessHeap(), 0, len + 1));
    if (!s.report) return false;
    memcpy(s.report, report, len);
    s.report[len] = '\0';
    s.report_len = len;
    fb_parse_diag_summary(s.report, &s.summary);
    s.diag_state = FB_DIAG_SUCCESS;
    return true;
}

static bool PtIn(const D2D1_RECT_F &r, float x, float y) {
    return r.right > r.left && r.bottom > r.top &&
           x >= r.left && x <= r.right && y >= r.top && y <= r.bottom;
}

static D2D1_COLOR_F LerpC(const D2D1_COLOR_F &a, const D2D1_COLOR_F &b, float t) {
    float k = ClampF(t, 0.0f, 1.0f);
    return MakeColor(LerpF(a.r, b.r, k), LerpF(a.g, b.g, k),
                     LerpF(a.b, b.b, k), LerpF(a.a, b.a, k));
}

static D2D1_COLOR_F WithA(const D2D1_COLOR_F &c, float a) {
    D2D1_COLOR_F r = c;
    r.a *= ClampF(a, 0.0f, 1.0f);
    return r;
}

struct FbColors {
    D2D1_COLOR_F bg;
    D2D1_COLOR_F field;
    D2D1_COLOR_F border;
    D2D1_COLOR_F text;
    D2D1_COLOR_F text2;
    D2D1_COLOR_F muted;
    D2D1_COLOR_F accent;
    D2D1_COLOR_F ink;
    D2D1_COLOR_F ink_text;
    D2D1_COLOR_F danger;
    D2D1_COLOR_F amber;
    D2D1_COLOR_F track;
    D2D1_COLOR_F row_hover;
    D2D1_COLOR_F divider;
};

static FbColors Colors(const FeedbackState &s) {
    float tb = ClampF(s.theme_blend, 0.0f, 1.0f);
    FbColors c;
    c.bg = LerpC(HexColor(0xF3F4F7), HexColor(0x1C1C20), tb);
    c.field = LerpC(HexColor(0xFFFFFF), MakeColor(1, 1, 1, 0.06f), tb);
    c.border = LerpC(MakeColor(0, 0, 0, 0.10f), MakeColor(1, 1, 1, 0.12f), tb);
    c.text = LerpC(HexColor(0x1D1D1F), HexColor(0xF5F5F7), tb);
    c.text2 = LerpC(MakeColor(0, 0, 0, 0.50f), MakeColor(1, 1, 1, 0.52f), tb);
    c.muted = LerpC(MakeColor(0, 0, 0, 0.38f), MakeColor(1, 1, 1, 0.40f), tb);
    c.accent = LerpC(HexColor(0x28B857), HexColor(0x30D158), tb);
    c.ink = LerpC(HexColor(0x1F2328), HexColor(0xF0F3F6), tb);
    c.ink_text = LerpC(HexColor(0xFFFFFF), HexColor(0x1F2328), tb);
    c.danger = LerpC(HexColor(0xFF3B30), HexColor(0xFF453A), tb);
    c.amber = LerpC(HexColor(0xFF9F0A), HexColor(0xFFB340), tb);
    c.track = LerpC(MakeColor(0, 0, 0, 0.055f), MakeColor(1, 1, 1, 0.07f), tb);
    c.row_hover = LerpC(MakeColor(0, 0, 0, 0.045f), MakeColor(1, 1, 1, 0.075f), tb);
    c.divider = LerpC(MakeColor(0, 0, 0, 0.065f), MakeColor(1, 1, 1, 0.085f), tb);
    return c;
}

static bool EnsureResources(FeedbackState &s) {
    if (!s.d2d_factory) {
        D2D1_FACTORY_OPTIONS fo = {};
        if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED,
                                     __uuidof(ID2D1Factory), &fo, s.d2d_factory.PutVoid()))) {
            return false;
        }
        D2D1_STROKE_STYLE_PROPERTIES sp = {};
        sp.startCap = D2D1_CAP_STYLE_ROUND;
        sp.endCap = D2D1_CAP_STYLE_ROUND;
        sp.lineJoin = D2D1_LINE_JOIN_ROUND;
        s.d2d_factory->CreateStrokeStyle(sp, nullptr, 0, s.round_stroke.Put());
    }
    if (!s.dwrite) {
        if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED,
                                       __uuidof(IDWriteFactory),
                                       reinterpret_cast<IUnknown **>(s.dwrite.Put())))) {
            return false;
        }
        auto mk = [&](ComPtr<IDWriteTextFormat> &out, DWRITE_FONT_WEIGHT w, float size,
                      DWRITE_TEXT_ALIGNMENT al) {
            CreateOctansTextFormat(s.dwrite.Get(), w, size, al,
                                   DWRITE_FONT_STRETCH_NORMAL, true, out);
        };
        mk(s.fmt_title, DWRITE_FONT_WEIGHT_SEMI_BOLD, 14.5f, DWRITE_TEXT_ALIGNMENT_LEADING);
        mk(s.fmt_title_c, DWRITE_FONT_WEIGHT_SEMI_BOLD, 14.5f, DWRITE_TEXT_ALIGNMENT_CENTER);
        mk(s.fmt_step,  DWRITE_FONT_WEIGHT_SEMI_BOLD, 12.6f, DWRITE_TEXT_ALIGNMENT_LEADING);
        mk(s.fmt_lbl,   DWRITE_FONT_WEIGHT_SEMI_BOLD, 10.2f, DWRITE_TEXT_ALIGNMENT_LEADING);
        mk(s.fmt_body,  DWRITE_FONT_WEIGHT_REGULAR,   12.6f, DWRITE_TEXT_ALIGNMENT_LEADING);
        mk(s.fmt_hint,  DWRITE_FONT_WEIGHT_REGULAR,   10.2f, DWRITE_TEXT_ALIGNMENT_LEADING);
        if (CreateOctansTextFormat(s.dwrite.Get(), DWRITE_FONT_WEIGHT_REGULAR, 12.6f,
                                   DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_FONT_STRETCH_NORMAL,
                                   false, s.fmt_gh_body)) {
            s.fmt_gh_body->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
            s.fmt_gh_body->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_UNIFORM, 22.0f, 16.0f);
        }
        mk(s.fmt_chip,  DWRITE_FONT_WEIGHT_REGULAR,   11.6f, DWRITE_TEXT_ALIGNMENT_CENTER);
        mk(s.fmt_badge, DWRITE_FONT_WEIGHT_SEMI_BOLD, 11.0f, DWRITE_TEXT_ALIGNMENT_CENTER);
        mk(s.fmt_btn,   DWRITE_FONT_WEIGHT_REGULAR,   14.0f, DWRITE_TEXT_ALIGNMENT_CENTER);
        if (s.dwrite) {
            s.dwrite->CreateTextFormat(L"Consolas", nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD,
                                       DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                       15.0f, L"en-us", s.fmt_mono.Put());
            if (s.fmt_mono) {
                s.fmt_mono->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
                s.fmt_mono->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            }
        }
    }
    if (!s.rt) {
        D2D1_RENDER_TARGET_PROPERTIES rtp = {};
        rtp.type = D2D1_RENDER_TARGET_TYPE_SOFTWARE;
        rtp.pixelFormat.format = DXGI_FORMAT_B8G8R8A8_UNORM;
        rtp.pixelFormat.alphaMode = D2D1_ALPHA_MODE_IGNORE;
        rtp.dpiX = static_cast<float>(s.dpi);
        rtp.dpiY = static_cast<float>(s.dpi);
        if (FAILED(s.d2d_factory->CreateDCRenderTarget(&rtp, s.rt.Put()))) return false;
        s.layer.Reset();
    }
    return s.rt.Get() != nullptr;
}

static void ReleaseResources(FeedbackState &s) {
    s.layer.Reset();
    s.rt.Reset();
    s.fmt_mono.Reset();
    s.fmt_badge.Reset();
    s.fmt_btn.Reset();
    s.fmt_chip.Reset();
    s.fmt_gh_body.Reset();
    s.fmt_hint.Reset();
    s.fmt_body.Reset();
    s.fmt_lbl.Reset();
    s.fmt_step.Reset();
    s.fmt_title_c.Reset();
    s.fmt_title.Reset();
    s.dwrite.Reset();
    s.round_stroke.Reset();
    s.d2d_factory.Reset();
}

static float TextWidth(FeedbackState &s, const wchar_t *text, IDWriteTextFormat *fmt) {
    if (!s.dwrite || !fmt || !text) return 0.0f;
    ComPtr<IDWriteTextLayout> lay;
    if (FAILED(s.dwrite->CreateTextLayout(text, static_cast<UINT32>(wcslen(text)),
                                          fmt, 400.0f, 60.0f, lay.Put()))) {
        return static_cast<float>(wcslen(text)) * 6.0f;
    }
    DWRITE_TEXT_METRICS tm = {};
    if (FAILED(lay->GetMetrics(&tm))) return static_cast<float>(wcslen(text)) * 6.0f;
    return tm.widthIncludingTrailingWhitespace;
}

static void GetEditText(HWND edit, wchar_t *out, size_t cap) {
    if (!out || cap == 0) return;
    out[0] = L'\0';
    if (edit) GetWindowTextW(edit, out, static_cast<int>(cap));
    out[cap - 1] = L'\0';
}

static bool HasNonSpace(const wchar_t *s) {
    if (!s) return false;
    for (; *s; ++s) {
        if (*s != L' ' && *s != L'\t' && *s != L'\r' && *s != L'\n') return true;
    }
    return false;
}

/* Only the GitHub device form collects these details on the next page. */
static bool DeviceOnGithub(const FeedbackState &s) {
    return s.route == 0 && s.type <= 0;
}

static bool ShowConnection(const FeedbackState &s) {
    return s.type != 2 && !DeviceOnGithub(s);
}

static void ReadForm(FeedbackState &s, FbForm &f) {
    f = FbForm{};
    f.kind = s.type < 0 ? 0 : s.type;
    if (s.type == 2) {
        GetEditText(s.title, f.title, _countof(f.title));
    } else {
        f.conn = ShowConnection(s) && s.conn >= 0 ? s.conn + 1 : 0;
        f.official_battery_visible = s.confirm;
        GetEditText(s.brand, f.brand, 48);
        GetEditText(s.model, f.model, 64);
    }
    if (!DeviceOnGithub(s)) GetEditText(s.desc, f.desc, 1001);
    GetEditText(s.contact, f.contact, 64);
}

static void RefreshValidation(FeedbackState &s) {
    FbForm f;
    ReadForm(s, f);
    bool brand_ok = HasNonSpace(f.brand);
    bool model_ok = HasNonSpace(f.model);
    bool desc_ok = HasNonSpace(f.desc);
    bool conn_ok = !ShowConnection(s) || s.conn >= 0;
    if (s.type == 2) {
        size_t len = 0;
        for (const wchar_t *p = f.desc; *p; ++p) if (*p != L' ' && *p != L'\t' && *p != L'\r' && *p != L'\n') ++len;
        s.content_ok = HasNonSpace(f.title) && desc_ok && len >= 4;
    } else if (s.type == 1) {
        s.content_ok = brand_ok && model_ok && conn_ok && desc_ok;
    } else {
        s.content_ok = brand_ok && model_ok && conn_ok;
    }
    /* A completed report belongs to the device and transport that requested it.
     * This also catches a draft edited while the worker was running. */
    const octans_diag_request_t &req = s.diag_request;
    if (s.diag_state == FB_DIAG_SUCCESS && req.struct_size &&
        (req.kind != f.kind || req.conn_hint != f.conn ||
         wcscmp(req.brand_hint, f.brand) || wcscmp(req.model_hint, f.model))) {
        ClearReport(s);
    }
    s.step3_ok = (s.type >= 0 && s.type != 2 && s.confirm && s.diag_state == FB_DIAG_SUCCESS);
}

static bool CanSubmit(const FeedbackState &s) {
    if (s.type < 0 || !s.content_ok) return false;
    if (s.type == 2) return true;
    return s.step3_ok;
}

static void LayoutChipRow(FeedbackState &s, const StrId *ids, int count, D2D1_RECT_F *out,
                          float x, float max_right) {
    float widths[4] = {};
    float total = 0.0f;
    for (int i = 0; i < count; ++i) {
        const wchar_t *t = Tr(ids[i]);
        widths[i] = TextWidth(s, t, s.fmt_chip.Get()) + 24.0f;
        if (widths[i] < 50.0f) widths[i] = 50.0f;
        total += widths[i];
    }
    float gap = 8.0f;
    float avail = max_right - x;
    if (total + gap * (count - 1) > avail) {
        gap = (avail - total) / (count > 1 ? (count - 1) : 1);
        if (gap < 4.0f) gap = 4.0f;
    }
    float cx = x;
    for (int i = 0; i < count; ++i) {
        out[i] = MakeRect(cx, 0.0f, cx + widths[i], 0.0f);
        cx += widths[i] + gap;
    }
}

static void LayoutFeedback(FeedbackState &s) {
    if (!EnsureResources(s)) return;
    const float w = 420.0f;
    const float content_l = 48.0f;
    const float content_r = 404.0f;
    const float content_w = content_r - content_l;
    s.logical_w = w;

    float header_h = s.compact ? 38.0f : 46.0f;
    float close_sz = s.compact ? 24.0f : 28.0f;
    float close_y = (header_h - close_sz) * 0.5f;
    s.rc_header = MakeRect(0, 0, w, header_h);
    s.rc_close = MakeRect(w - 10.0f - close_sz, close_y, w - 10.0f, close_y + close_sz);

    float y = header_h + (s.compact ? 8.0f : 12.0f);
    if (s.direct_available) {
        s.rc_seg = MakeRect(16.0f, y, w - 16.0f, y + 32.0f);
        float half = (s.rc_seg.right - s.rc_seg.left) * 0.5f;
        s.rc_seg_btn[0] = MakeRect(s.rc_seg.left, s.rc_seg.top, s.rc_seg.left + half, s.rc_seg.bottom);
        s.rc_seg_btn[1] = MakeRect(s.rc_seg.left + half, s.rc_seg.top, s.rc_seg.right, s.rc_seg.bottom);
        s.rc_hint = MakeRect(20.0f, s.rc_seg.bottom + 4.0f, w - 20.0f, s.rc_seg.bottom + 18.0f);
        y = s.rc_hint.bottom + (s.compact ? 8.0f : 12.0f);
    } else {
        s.rc_seg = {};
        s.rc_seg_btn[0] = {};
        s.rc_seg_btn[1] = {};
        s.rc_hint = {};
        y = header_h + (s.compact ? 10.0f : 14.0f);
    }

    const float step_title_h = 18.0f;
    const float gap = (s.compact ? 10.0f : 14.0f) - 7.0f * s.contact_t * s.err_t;
    const float kLblH = 15.0f;

    /* Step 1: type */
    s.rc_step_title[0] = MakeRect(content_l, y, content_r, y + step_title_h);
    s.badge_cy[0] = y + step_title_h * 0.5f;
    static const StrId kTypeIds[3] = { STR_FB_TYPE_ADAPT, STR_FB_TYPE_BUG, STR_FB_TYPE_IDEA };
    float chips_top = y + step_title_h + 6.0f;
    LayoutChipRow(s, kTypeIds, 3, s.rc_type_chip, content_l,
                  (content_l + content_r) * 0.5f + 120.0f);
    for (int i = 0; i < 3; ++i) {
        s.rc_type_chip[i].top = chips_top;
        s.rc_type_chip[i].bottom = chips_top + 30.0f;
    }
    float step1_bottom = chips_top + 30.0f;

    /* Bottom-anchored submit step */
    // The short form ends just below the diagnosis row. Reserve room only
    // while a transient status message is visible.
    float full_h = s.compact ? 548.0f : 600.0f;
    float short_diag_bottom = step1_bottom + gap * 2.0f + (s.compact ? 8.0f : 12.0f)
        + step_title_h + 6.0f + kLblH + 4.0f + 34.0f + (s.compact ? 32.0f : 38.0f)
        + step_title_h + 10.0f + 26.0f + 12.0f + 32.0f;
    float status_h = fmaxf(20.0f * s.err_t, 42.0f * s.toast_t);
    float short_h = short_diag_bottom + gap + 40.0f + (s.compact ? 10.0f : 14.0f) + status_h;
    s.logical_h = LerpF(full_h, short_h, s.short_t);
    float submit_bottom = s.logical_h - (s.compact ? 10.0f : 14.0f);
    float submit_top = submit_bottom - 40.0f;
    s.rc_submit = MakeRect(content_l, submit_top, content_r, submit_bottom);
    s.rc_done = s.rc_submit;
    s.badge_cy[3] = (submit_top + submit_bottom) * 0.5f;

    /* Feedback rows take space above the submit button and contact row. */
    float action_w = TextWidth(s, Tr(STR_FB_ACT_USE_GH), s.fmt_hint.Get());
    float action_w2 = TextWidth(s, Tr(STR_FB_ACT_RETRY), s.fmt_hint.Get());
    if (action_w2 + 8.0f > action_w) action_w = action_w2 + 8.0f;
    float action_w3 = TextWidth(s, Tr(STR_FB_ACT_EDIT_CONTENT), s.fmt_hint.Get());
    if (action_w3 + 8.0f > action_w) action_w = action_w3 + 8.0f;
    if (action_w < 48.0f) action_w = 48.0f;
    float err_h = 20.0f * ClampF(s.err_t, 0.0f, 1.0f);
    float toast_h = (s.gh_toast_kind == 1 ? 42.0f : 30.0f) * ClampF(s.toast_t, 0.0f, 1.0f);
    float extra_h = err_h > toast_h ? err_h : toast_h;
    float stack_bottom = submit_top - 6.0f - extra_h;
    s.rc_err = MakeRect(content_l, stack_bottom, content_r, stack_bottom + err_h);
    s.rc_err_action = MakeRect(s.rc_err.right - action_w - 8.0f, s.rc_err.top,
                               s.rc_err.right - 8.0f, s.rc_err.bottom);
    s.rc_toast = MakeRect(content_l, stack_bottom, content_r, stack_bottom + toast_h);
    float copy_w = TextWidth(s, Tr(STR_FB_COPY_AGAIN), s.fmt_hint.Get());
    if (copy_w < 40.0f) copy_w = 40.0f;
    s.rc_toast_copy = MakeRect(s.rc_toast.right - 10.0f - copy_w, s.rc_toast.top,
                               s.rc_toast.right - 10.0f, s.rc_toast.top + toast_h * 0.5f);

    float contact_bottom = stack_bottom - (extra_h > 1.0f ? 6.0f : 0.0f);
    float contact_h = 34.0f * ClampF(s.contact_t, 0.0f, 1.0f);
    float contact_label_w = ClampF(TextWidth(s, Tr(STR_FB_LBL_CONTACT), s.fmt_lbl.Get()) + 8.0f,
                                   80.0f, 160.0f);
    s.rc_contact = MakeRect(content_l + contact_label_w, contact_bottom - contact_h,
                             content_r, contact_bottom);
    s.rc_lbl_contact = MakeRect(content_l, s.rc_contact.top,
                                s.rc_contact.left - 6.0f, contact_bottom);

    /* Step 2: device / content. Labels sit above their fields. */
    const float brief = s.short_t;
    float step2_top = step1_bottom + gap + brief * (s.compact ? 8.0f : 12.0f);
    s.rc_step_title[1] = MakeRect(content_l, step2_top, content_r, step2_top + step_title_h);
    s.badge_cy[1] = step2_top + step_title_h * 0.5f;
    float fields_top = step2_top + step_title_h + 6.0f;
    float dev = ClampF(s.device_t, 0.0f, 1.0f);
    const float first_row_h = kLblH + 4.0f + 34.0f;
    const float connection_h = (8.0f + kLblH + 4.0f + 30.0f) * (dev - brief);
    float gap_between = 8.0f;
    float brand_w = (content_w - gap_between) * 0.40f;
    s.rc_lbl_brand = MakeRect(content_l, fields_top,
                              content_l + brand_w, fields_top + kLblH);
    s.rc_lbl_model = MakeRect(content_l + brand_w + gap_between, fields_top,
                              content_r, fields_top + kLblH);
    float brand_top = fields_top + kLblH + 4.0f;
    s.rc_brand = MakeRect(content_l, brand_top, content_l + brand_w, brand_top + 34.0f);
    s.rc_model = MakeRect(content_l + brand_w + gap_between, brand_top,
                          content_r, brand_top + 34.0f);

    static const StrId kConnIds[3] = { STR_FB_CONN_24G, STR_FB_CONN_BT, STR_FB_CONN_WIRED };
    float conn_lbl_top = fields_top + 34.0f + 8.0f + (kLblH + 4.0f);
    s.rc_lbl_conn = MakeRect(content_l, conn_lbl_top, content_r, conn_lbl_top + kLblH);
    float conn_top = conn_lbl_top + kLblH + 4.0f;
    LayoutChipRow(s, kConnIds, 3, s.rc_conn_chip, content_l, content_r);
    for (int i = 0; i < 3; ++i) {
        s.rc_conn_chip[i].top = conn_top;
        s.rc_conn_chip[i].bottom = conn_top + 30.0f;
    }
    s.rc_lbl_title = MakeRect(content_l, fields_top, content_r, fields_top + kLblH);
    s.rc_title = MakeRect(content_l, fields_top + kLblH + 4.0f, content_r, fields_top + first_row_h);
    float desc_lbl_top = fields_top + first_row_h + connection_h + 8.0f * (1.0f - dev) + 2.0f;
    s.rc_lbl_desc = MakeRect(content_l, desc_lbl_top, content_r, desc_lbl_top + kLblH);
    float desc_top = desc_lbl_top + kLblH + 4.0f;

    /* Reserve step 3's height (title + confirm row + diag row) scaled by
     * diag_t so the reservation grows/shrinks smoothly together with the
     * device block collapse. The desc box always fills whatever remains
     * above the diagnostic block and footer. Keep room for one line of
     * description when the contact or error row is visible. */
    float step3_h = (step_title_h + 4.0f + 26.0f + 17.0f * ClampF(s.warn_t, 0.0f, 1.0f) +
                     4.0f + 32.0f + gap) * ClampF(s.diag_t, 0.0f, 1.0f);
    float desc_h = ClampF(s.rc_contact.top - 6.0f - step3_h - desc_top, 28.0f, 280.0f);
    s.rc_desc = MakeRect(content_l, desc_top, content_r, desc_top + desc_h);
    float brief_bottom = fields_top + first_row_h + (s.compact ? 32.0f : 38.0f);
    float step2_bottom = LerpF(s.rc_desc.bottom, brief_bottom, brief);

    /* Step 3: diagnostics (collapses for suggestions) */
    float step3_top = step2_bottom + gap;
    s.rc_step_title[2] = MakeRect(content_l, step3_top, content_r, step3_top + step_title_h);
    s.badge_cy[2] = step3_top + step_title_h * 0.5f;
    float confirm_top = step3_top + step_title_h + 4.0f + 6.0f * brief;
    s.rc_confirm = MakeRect(content_l + 2.0f, confirm_top, content_r, confirm_top + 26.0f);
    s.rc_warn = MakeRect(content_l + 2.0f, s.rc_confirm.bottom,
                         content_r, s.rc_confirm.bottom + 17.0f * ClampF(s.warn_t, 0.0f, 1.0f));
    float diag_top = s.rc_warn.bottom + 4.0f + 8.0f * brief;
    float label_w = TextWidth(s, Tr(STR_FB_DIAG_AGAIN), s.fmt_body.Get());
    float label_w2 = TextWidth(s, Tr(STR_FB_DIAG_RUNNING), s.fmt_body.Get());
    float label_w3 = TextWidth(s, Tr(STR_FB_DIAG_START), s.fmt_body.Get());
    if (label_w2 > label_w) label_w = label_w2;
    if (label_w3 > label_w) label_w = label_w3;
    float diag_w = 16.0f + 6.0f + label_w + 24.0f;
    if (diag_w < 96.0f) diag_w = 96.0f;
    s.rc_diag = MakeRect(content_l + 2.0f, diag_top, content_l + 2.0f + diag_w, diag_top + 32.0f);
    float view_w = TextWidth(s, Tr(STR_FB_DIAG_VIEW), s.fmt_hint.Get()) + 6.0f;
    if (view_w < 34.0f) view_w = 34.0f;
    s.rc_diag_view = MakeRect(content_r - view_w, diag_top, content_r, diag_top + 32.0f);

    /* Success page */
    float mid = s.compact ? 170.0f : 200.0f;
    float title_y = mid + 52.0f;
    s.rc_ticket = MakeRect(content_l, title_y + 30.0f, content_r - 26.0f, title_y + 58.0f);
    s.rc_ticket_copy = MakeRect(content_r - 22.0f, title_y + 32.0f, content_r, title_y + 54.0f);

    /* Diagnostic sheet */
    float sheet_h = s.logical_h * 0.86f * ClampF(s.sheet_t, 0.0f, 1.0f);
    s.rc_sheet = MakeRect(8.0f, s.logical_h - sheet_h, w - 8.0f, s.logical_h);
    /* The custom scroll track lives in a 12px gutter at the right of the
     * panel; ApplyEditRects insets the native EDIT 12px short of the edit
     * rect's right edge so the child window never covers the track. */
    s.rc_sheet_edit = MakeRect(s.rc_sheet.left + 16.0f, s.rc_sheet.top + 54.0f,
                               s.rc_sheet.right - 20.0f, s.rc_sheet.bottom - 56.0f);
    s.rc_sheet_scroll = MakeRect(s.rc_sheet_edit.right - 10.0f, s.rc_sheet_edit.top + 4.0f,
                                 s.rc_sheet_edit.right - 6.0f, s.rc_sheet_edit.bottom - 4.0f);
    float bbtn_y = s.rc_sheet.bottom - 44.0f;
    s.rc_sheet_prev = MakeRect(24, bbtn_y, 56, bbtn_y + 30);
    s.rc_sheet_next = MakeRect(138, bbtn_y, 170, bbtn_y + 30);
    s.rc_sheet_close = MakeRect(s.rc_sheet.right - 16.0f - 76.0f, bbtn_y,
                                s.rc_sheet.right - 16.0f, bbtn_y + 30.0f);
    s.rc_sheet_copy = MakeRect(s.rc_sheet_close.left - 8.0f - 76.0f, bbtn_y,
                               s.rc_sheet_close.left - 8.0f, bbtn_y + 30.0f);

    /* GitHub paste-confirm modal: centred card with one primary button. */
    float gh_w = 374.0f;
    float gh_h = s.type == 0 ? 244.0f : 218.0f;
    float gh_x = (w - gh_w) * 0.5f;
    float gh_y = (s.logical_h - gh_h) * 0.5f;
    s.rc_gh_panel = MakeRect(gh_x, gh_y, gh_x + gh_w, gh_y + gh_h);
    float gh_btn_y = s.rc_gh_panel.bottom - 16.0f - 34.0f;
    s.rc_gh_ok = MakeRect(s.rc_gh_panel.right - 16.0f - 104.0f, gh_btn_y,
                          s.rc_gh_panel.right - 16.0f, gh_btn_y + 34.0f);
    s.rc_gh_cancel = MakeRect(s.rc_gh_ok.left - 8.0f - 84.0f, gh_btn_y,
                              s.rc_gh_ok.left - 8.0f, gh_btn_y + 34.0f);
}

static float ShakeDX(const FeedbackState &s, int hit);
static int SheetVisibleLines(const FeedbackState &s);

struct RgnCache { HWND hwnd; int w; int h; };
static RgnCache g_rgn_cache[16];
static int g_rgn_count = 0;

static void ApplyRoundedRegion(HWND hwnd, int w, int h, float scale) {
    if (!hwnd || w <= 0 || h <= 0) return;
    for (int i = 0; i < g_rgn_count; ++i) {
        if (g_rgn_cache[i].hwnd == hwnd && g_rgn_cache[i].w == w && g_rgn_cache[i].h == h) return;
    }
    int d = static_cast<int>(roundf(14.0f * scale));
    if (d < 2) d = 2;
    HRGN rgn = CreateRoundRectRgn(0, 0, w + 1, h + 1, d, d);
    if (!rgn) return;
    if (!SetWindowRgn(hwnd, rgn, TRUE)) {
        DeleteObject(rgn);
        return;
    }
    int slot = -1;
    for (int i = 0; i < g_rgn_count; ++i) {
        if (g_rgn_cache[i].hwnd == hwnd) { slot = i; break; }
    }
    if (slot < 0 && g_rgn_count < 16) slot = g_rgn_count++;
    if (slot >= 0) {
        g_rgn_cache[slot].hwnd = hwnd;
        g_rgn_cache[slot].w = w;
        g_rgn_cache[slot].h = h;
    }
}

static void MoveEdit(HWND edit, const D2D1_RECT_F &r, float scale, bool visible,
                     D2D1_RECT_F logical, float dx) {
    if (!edit) return;
    (void)r;
    if (!visible || r.right - r.left < 2.0f || r.bottom - r.top < 2.0f) {
        ShowWindow(edit, SW_HIDE);
        return;
    }
    int x = static_cast<int>(roundf((logical.left + dx) * scale));
    int y = static_cast<int>(roundf(logical.top * scale));
    int w = static_cast<int>(ceilf((logical.right - logical.left) * scale));
    int h = static_cast<int>(ceilf((logical.bottom - logical.top) * scale));
    RECT cur = {};
    GetWindowRect(edit, &cur);
    POINT cur_pt = {cur.left, cur.top};
    ScreenToClient(GetParent(edit), &cur_pt);
    bool moved = !(cur_pt.x == x && cur_pt.y == y &&
                   cur.right - cur.left == w && cur.bottom - cur.top == h);
    if (moved) {
        SetWindowPos(edit, nullptr, x, y, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
        ApplyRoundedRegion(edit, w, h, scale);
        /* Only erase when the box actually moves/resizes; per-frame
         * whole-rect erasure would flash the text while it is still. */
        InvalidateRect(edit, nullptr, FALSE);
    }
    if (!IsWindowVisible(edit)) ShowWindow(edit, SW_SHOWNA);
}

/* Labels above fields replaced the old in-box placeholders, so there is
 * nothing to overlay here; kept as a no-op for the existing call sites. */
static void UpdatePlaceholders(FeedbackState &) {}

/* Native EDITs paint the caret and first line at their client area's top.
 * Center single lines, but cap the inset for a multiline description. */
static D2D1_RECT_F EditInner(const FeedbackState &s, const D2D1_RECT_F &fr,
                            bool multiline = false) {
    float scale = static_cast<float>(s.dpi) / 96.0f;
    if (scale <= 0.0f) scale = 1.0f;
    float line_h = 20.0f; /* logical px fallback */
    if (s.font_edit && s.hwnd) {
        HDC dc = GetDC(s.hwnd);
        if (dc) {
            HGDIOBJ old = SelectObject(dc, s.font_edit);
            TEXTMETRICW tm = {};
            if (GetTextMetricsW(dc, &tm) && tm.tmHeight > 0) {
                line_h = static_cast<float>(tm.tmHeight) / scale;
            }
            SelectObject(dc, old);
            ReleaseDC(s.hwnd, dc);
        }
    }
    float fh = fr.bottom - fr.top;
    float pad = (fh - line_h) * 0.5f;
    float max_pad = multiline ? 10.0f : fh * 0.5f - 2.0f;
    if (pad < 2.0f) pad = 2.0f;
    if (pad > max_pad) pad = max_pad;
    return MakeRect(fr.left + 2.0f, fr.top + pad, fr.right - 2.0f, fr.bottom - pad);
}

static void ApplyEditRects(FeedbackState &s) {
    if (!s.hwnd) return;
    float scale = static_cast<float>(s.dpi) / 96.0f;
    uint64_t now = GetTickCount64();
    bool intro_ready = (now - s.intro_start_ms) > 260u;
    /* Native EDIT children paint above the D2D panel, so hide the form while
     * either overlay is open. */
    bool sheet_mode = s.sheet_open || s.gh_confirm_open;
    bool step2_on = s.form_t >= 1.0f && (s.type >= 0) && !s.submitted && intro_ready && !sheet_mode;
    bool dev_visible = step2_on && s.type != 2 && s.device_t > 0.98f;
    bool title_visible = step2_on && s.type == 2 && s.device_t < 0.02f;
    bool desc_visible = step2_on && !DeviceOnGithub(s);
    bool contact_visible = step2_on && s.direct_available && s.route == 1 && s.contact_t > 0.95f;

    float brand_dx = ShakeDX(s, FB_HIT_BRAND);
    D2D1_RECT_F brand_in = EditInner(s, s.rc_brand);
    D2D1_RECT_F model_in = EditInner(s, s.rc_model);
    MoveEdit(s.brand, s.rc_brand, scale, dev_visible, brand_in, brand_dx);
    MoveEdit(s.model, s.rc_model, scale, dev_visible, model_in, 0.0f);
    MoveEdit(s.title, s.rc_title, scale, title_visible, EditInner(s, s.rc_title), ShakeDX(s, FB_HIT_TITLE));
    D2D1_RECT_F desc_in = EditInner(s, s.rc_desc, true);
    MoveEdit(s.desc, s.rc_desc, scale, desc_visible, desc_in, 0.0f);
    D2D1_RECT_F contact_in = EditInner(s, s.rc_contact);
    MoveEdit(s.contact, s.rc_contact, scale, contact_visible, contact_in, 0.0f);

    if (s.sheet && s.sheet_open && s.sheet_t >= 0.995f && !s.submitted) {
        D2D1_RECT_F sheet_in = MakeRect(s.rc_sheet_edit.left + 2.0f, s.rc_sheet_edit.top + 2.0f,
                                        s.rc_sheet_edit.right - 12.0f, s.rc_sheet_edit.bottom - 2.0f);
        MoveEdit(s.sheet, s.rc_sheet_edit, scale, true, sheet_in, 0.0f);
        s.sheet_edit_shown = true;
    }

    EnableWindow(s.brand, step2_on && s.type != 2);
    EnableWindow(s.model, step2_on && s.type != 2);
    EnableWindow(s.title, title_visible);
    EnableWindow(s.desc, desc_visible);
    EnableWindow(s.contact, contact_visible);
    UpdatePlaceholders(s);
}

static float ShakeDX(const FeedbackState &s, int hit) {
    if (s.shake_hit != hit) return 0.0f;
    uint64_t now = GetTickCount64();
    if (now < s.shake_start_ms || now - s.shake_start_ms > 340u) return 0.0f;
    float t = static_cast<float>(now - s.shake_start_ms) / 340.0f;
    return 6.0f * sinf(t * 6.0f * 3.1415926535f) * (1.0f - t);
}

static void StartAnim(FeedbackState &s) {
    if (!s.hwnd || s.anim_active) return;
    QueryPerformanceCounter(&s.qpc_last);
    if (!s.anim_period_active) {
        timeBeginPeriod(1);
        s.anim_period_active = true;
    }
    SetTimer(s.hwnd, TIMER_FB_ANIM, 8, nullptr);
    s.anim_active = true;
}

static void StopAnim(FeedbackState &s) {
    if (s.anim_active && s.hwnd) {
        KillTimer(s.hwnd, TIMER_FB_ANIM);
        s.anim_active = false;
    }
    if (s.anim_period_active) {
        timeEndPeriod(1);
        s.anim_period_active = false;
    }
}

static void Repaint(FeedbackState &s) {
    if (s.hwnd) InvalidateRect(s.hwnd, nullptr, FALSE);
}

static void StepAnim(FeedbackState &s) {
    if (!s.hwnd) return;
    LARGE_INTEGER now = {};
    QueryPerformanceCounter(&now);
    float dt = (s.qpc_freq.QuadPart > 0)
        ? static_cast<float>(now.QuadPart - s.qpc_last.QuadPart) / static_cast<float>(s.qpc_freq.QuadPart)
        : 0.016f;
    s.qpc_last = now;
    dt = ClampF(dt, 0.001f, 0.05f);

    RefreshValidation(s);
    bool can_submit = CanSubmit(s);
    uint64_t tick = GetTickCount64();
    float prev_device = s.device_t;
    float prev_contact = s.contact_t;
    float prev_warn = s.warn_t;
    float prev_sheet = s.sheet_t;
    float prev_success = s.success_t;
    float prev_err = s.err_t;
    float prev_toast = s.toast_t;

    /* Targets derived from state. */
    bool transitioning = s.form_t < 1.0f;
    s.form_t = ClampF(s.form_t + dt / 0.245f, 0.0f, 1.0f);
    float ease = s.form_t * s.form_t * (3.0f - 2.0f * s.form_t);
    s.device_t = LerpF(s.start_device, s.type == 2 ? 0.0f : 1.0f, ease);
    s.diag_t = s.device_t;
    s.short_t = LerpF(s.start_short, DeviceOnGithub(s) ? 1.0f : 0.0f, ease);
    s.warn_t = LerpF(s.warn_t, (s.type == 0 && ShowConnection(s) && s.conn == 0) ? 1.0f : 0.0f, 1.0f - expf(-dt * 14.0f));
    s.contact_t = LerpF(s.contact_t, (s.route == 1 && s.direct_available) ? 1.0f : 0.0f,
                        1.0f - expf(-dt * 14.0f));
    s.seg_target = (s.route == 1 && s.direct_available) ? 1.0f : 0.0f;
    s.seg_pos = LerpF(s.seg_pos, s.seg_target, 1.0f - expf(-dt * 18.0f));
    s.main_col_target = s.seg_target;
    s.main_col = LerpF(s.main_col, s.main_col_target, 1.0f - expf(-dt * 13.0f));
    s.main_text_target = s.seg_target;
    s.main_text = LerpF(s.main_text, s.main_text_target, 1.0f - expf(-dt * 13.0f));
    s.theme_blend = LerpF(s.theme_blend, s.theme_target, 1.0f - expf(-dt * 13.0f));
    if (s.sheet_open && s.sheet_t < s.sheet_target) {
        s.sheet_t = LerpF(s.sheet_t, s.sheet_target, 1.0f - expf(-dt * 18.0f));
        if (s.sheet_t >= 0.995f) s.sheet_t = s.sheet_target;
    }
    if (s.gh_confirm_open && s.gh_confirm_t < 1.0f) {
        s.gh_confirm_t = LerpF(s.gh_confirm_t, 1.0f, 1.0f - expf(-dt * 16.0f));
        if (s.gh_confirm_t >= 0.995f) s.gh_confirm_t = 1.0f;
    }
    if (s.submitted) {
        s.success_t = ClampF(static_cast<float>(tick - s.success_start_ms) / 220.0f, 0.0f, 1.0f);
    } else {
        s.success_t = 0.0f;
    }
    s.toast_t = LerpF(s.toast_t, (s.toast_until > tick && s.send_error == 0) ? 1.0f : 0.0f,
                      1.0f - expf(-dt * 16.0f));
    s.err_t = LerpF(s.err_t, s.send_error != 0 ? 1.0f : 0.0f, 1.0f - expf(-dt * 16.0f));

    bool step_type = (s.type >= 0);
    bool step_diag = s.step3_ok;
    s.check_t[0] = LerpF(s.check_t[0], step_type ? 1.0f : 0.0f, 1.0f - expf(-dt * 12.0f));
    s.check_t[1] = LerpF(s.check_t[1], s.content_ok ? 1.0f : 0.0f, 1.0f - expf(-dt * 12.0f));
    s.check_t[2] = LerpF(s.check_t[2], step_diag ? 1.0f : 0.0f, 1.0f - expf(-dt * 12.0f));
    s.check_t[3] = 0.0f;
    s.confirm_t = LerpF(s.confirm_t, s.confirm ? 1.0f : 0.0f, 1.0f - expf(-dt * 14.0f));
    float diag_target_t = (s.diag_state == FB_DIAG_RUNNING) ? 1.0f
                        : (s.diag_state == FB_DIAG_SUCCESS) ? 2.0f : 0.0f;
    s.diag_vis_t = LerpF(s.diag_vis_t, diag_target_t, 1.0f - expf(-dt * 10.0f));

    int done = (step_type ? 1 : 0) + (s.content_ok ? 1 : 0) +
               ((s.type != 2 && step_diag) ? 1 : 0);
    float target_y = s.badge_cy[0];
    if (done >= 1) target_y = s.badge_cy[1];
    if (done >= 2) target_y = (s.type == 2) ? s.badge_cy[1] : s.badge_cy[2];
    if (done >= 3) target_y = s.badge_cy[3];
    s.timeline_target = target_y;
    s.timeline_pos = LerpF(s.timeline_pos, s.timeline_target, 1.0f - expf(-dt * 10.0f));

    for (int i = 0; i < FB_HIT_MAX; ++i) {
        float ht = (s.hover_hit == i && !s.sending && !s.submitted) ? 1.0f : 0.0f;
        s.dv[i] = LerpF(s.dv[i], ht, 1.0f - expf(-dt * 20.0f));
        s.pr[i] = LerpF(s.pr[i], 0.0f, 1.0f - expf(-dt * 20.0f));
    }
    for (int i = 0; i < 7; ++i) {
        s.focus_t[i] = LerpF(s.focus_t[i], s.focused_edit == i ? 1.0f : 0.0f,
                             1.0f - expf(-dt * 16.0f));
    }

    if (s.diag_state == FB_DIAG_RUNNING || s.sending) s.spinner += dt * 300.0f;
    if (s.spinner > 3600.0f) s.spinner = fmodf(s.spinner, 360.0f);
    s.breath += dt;

    if (s.diag_state == FB_DIAG_FAILED && tick - s.diag_fail_ms > 2500u) {
        s.diag_state = FB_DIAG_IDLE;
    }

    bool layout_dirty = transitioning || (tick - s.intro_start_ms) < 620u ||
        fabsf(s.device_t - prev_device) > 0.0005f ||
        fabsf(s.contact_t - prev_contact) > 0.0005f ||
        fabsf(s.warn_t - prev_warn) > 0.0005f ||
        fabsf(s.success_t - prev_success) > 0.0005f ||
        fabsf(s.err_t - prev_err) > 0.0005f ||
        fabsf(s.toast_t - prev_toast) > 0.0005f;
    bool reveal_sheet = s.sheet && s.sheet_open && !s.sheet_edit_shown && s.sheet_t >= 0.995f;
    if (layout_dirty || s.sheet_t != prev_sheet || reveal_sheet) {
        LayoutFeedback(s);
        if (transitioning || s.short_t > 0.0f) {
            RECT wr = {};
            GetWindowRect(s.hwnd, &wr);
            int height = static_cast<int>(ceilf(s.logical_h * s.dpi / 96.0f));
            MONITORINFO mi = { };
            mi.cbSize = sizeof(mi);
            int top = wr.top;
            if (GetMonitorInfoW(MonitorFromWindow(s.hwnd, MONITOR_DEFAULTTONEAREST), &mi) &&
                top + height > mi.rcWork.bottom) {
                top = mi.rcWork.bottom - height;
            }
            if (height != wr.bottom - wr.top)
                SetWindowPos(s.hwnd, nullptr, wr.left, top, wr.right - wr.left, height,
                             SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS);
        }
    }
    if ((layout_dirty && !s.sheet_open && !s.gh_confirm_open) || reveal_sheet) ApplyEditRects(s);
    Repaint(s);

    bool active = s.form_t < 1.0f;
    auto changed = [](float a, float b, float eps) { return fabsf(a - b) > eps; };
    if (changed(s.device_t, s.type == 2 ? 0.0f : 1.0f, 0.002f)) active = true;
    if (changed(s.diag_t, s.type == 2 ? 0.0f : 1.0f, 0.002f)) active = true;
    if (changed(s.warn_t, (s.type == 0 && ShowConnection(s) && s.conn == 0) ? 1.0f : 0.0f, 0.002f)) active = true;
    if (changed(s.contact_t, (s.route == 1 && s.direct_available) ? 1.0f : 0.0f, 0.002f)) active = true;
    if (changed(s.seg_pos, s.seg_target, 0.002f)) active = true;
    if (changed(s.main_col, s.main_col_target, 0.002f)) active = true;
    if (changed(s.main_text, s.main_text_target, 0.002f)) active = true;
    if (changed(s.theme_blend, s.theme_target, 0.002f)) active = true;
    if (changed(s.sheet_t, s.sheet_target, 0.002f)) active = true;
    if (s.gh_confirm_open && s.gh_confirm_t < 1.0f) active = true;
    if (changed(s.success_t, s.submitted ? 1.0f : 0.0f, 0.002f)) active = true;
    if (changed(s.toast_t, (s.toast_until > tick && s.send_error == 0) ? 1.0f : 0.0f, 0.004f)) active = true;
    if (changed(s.err_t, s.send_error != 0 ? 1.0f : 0.0f, 0.004f)) active = true;
    if (changed(s.timeline_pos, s.timeline_target, 0.4f)) active = true;
    for (int i = 0; i < 5; ++i) {
        float tgt = (i == 0) ? (step_type ? 1.0f : 0.0f)
                  : (i == 1) ? (s.content_ok ? 1.0f : 0.0f)
                  : (i == 2) ? (step_diag ? 1.0f : 0.0f) : 0.0f;
        if (changed(s.check_t[i], tgt, 0.004f)) active = true;
    }
    if (changed(s.confirm_t, s.confirm ? 1.0f : 0.0f, 0.004f)) active = true;
    for (int i = 0; i < FB_HIT_MAX; ++i) {
        float ht = (s.hover_hit == i && !s.sending && !s.submitted) ? 1.0f : 0.0f;
        if (changed(s.dv[i], ht, 0.004f) || changed(s.pr[i], 0.0f, 0.004f)) active = true;
    }
    for (int i = 0; i < 7; ++i) {
        if (changed(s.focus_t[i], s.focused_edit == i ? 1.0f : 0.0f, 0.004f)) active = true;
    }
    if (s.sending || changed(s.diag_vis_t, diag_target_t, 0.004f)) active = true;
    if (tick - s.intro_start_ms < 520u) active = true;
    if (s.shake_hit != FB_HIT_NONE && tick - s.shake_start_ms < 360u) active = true;
    if (s.diag_state == FB_DIAG_FAILED) active = true;
    if (s.toast_until > tick) active = true;
    if (s.copied_until > tick || s.ticket_copied_until > tick) active = true;
    if (s.submitted && tick - s.success_start_ms < 900u) active = true;

    (void)can_submit;
    if (!active) StopAnim(s);
}

static void FillRR(ID2D1RenderTarget *rt, ID2D1SolidColorBrush *b,
                   const D2D1_RECT_F &r, float rad, const D2D1_COLOR_F &c) {
    b->SetColor(c);
    rt->FillRoundedRectangle(MakeRoundedRect(r, rad, rad), b);
}

static void StrokeRR(ID2D1RenderTarget *rt, ID2D1SolidColorBrush *b,
                     const D2D1_RECT_F &r, float rad, const D2D1_COLOR_F &c, float w) {
    b->SetColor(c);
    rt->DrawRoundedRectangle(MakeRoundedRect(r, rad, rad), b, w);
}

static void Txt(ID2D1RenderTarget *rt, ID2D1SolidColorBrush *b, IDWriteTextFormat *fmt,
                const wchar_t *text, const D2D1_RECT_F &r, const D2D1_COLOR_F &c,
                float alpha, bool clip = false) {
    if (!fmt || !text || !text[0]) return;
    b->SetColor(WithA(c, alpha));
    rt->DrawText(text, static_cast<UINT32>(wcslen(text)), fmt, r, b,
                 clip ? D2D1_DRAW_TEXT_OPTIONS_CLIP : D2D1_DRAW_TEXT_OPTIONS_NONE);
}

static D2D1_COLOR_F Brighten(const D2D1_COLOR_F &c, float amount) {
    D2D1_COLOR_F r = c;
    r.r = ClampF(r.r + amount, 0.0f, 1.0f);
    r.g = ClampF(r.g + amount, 0.0f, 1.0f);
    r.b = ClampF(r.b + amount, 0.0f, 1.0f);
    return r;
}

static float IntroT(uint64_t now, uint64_t start, int block) {
    float ms = static_cast<float>(now - start) - static_cast<float>(block) * 35.0f;
    if (ms <= 0.0f) return 0.0f;
    if (ms >= 220.0f) return 1.0f;
    return EaseOutCubic(ms / 220.0f);
}

static void SetYOffset(ID2D1RenderTarget *rt, float dy) {
    D2D1_MATRIX_3X2_F m = MatrixIdentity();
    m._32 = dy;
    rt->SetTransform(m);
}

static void DrawChip(ID2D1RenderTarget *rt, ID2D1SolidColorBrush *b, IDWriteTextFormat *fmt,
                     const FbColors &c, const D2D1_RECT_F &raw_rect, const wchar_t *text,
                     bool selected, float hover_t, float press, float alpha, float dx,
                     bool focused) {
    if (raw_rect.right - raw_rect.left < 2.0f) return;
    D2D1_RECT_F r = raw_rect;
    r.left += dx;
    r.right += dx;
    float inset = 1.5f * EaseOutCubic(ClampF(press, 0.0f, 1.0f));
    r.left += inset; r.right -= inset;
    r.top += inset * 0.7f; r.bottom -= inset * 0.7f;

    float hv = EaseOutCubic(ClampF(hover_t, 0.0f, 1.0f));
    if (hv > 0.01f && !selected) {
        FillRR(rt, b, r, 15.0f, WithA(c.row_hover, alpha * hv));
    }
    FillRR(rt, b, r, 15.0f, WithA(selected ? WithA(c.accent, 0.12f) : c.field, alpha));
    StrokeRR(rt, b, MakeRect(r.left + 0.5f, r.top + 0.5f, r.right - 0.5f, r.bottom - 0.5f),
             14.5f, WithA(selected ? c.accent : c.border, alpha), selected ? 1.2f : 1.0f);
    Txt(rt, b, fmt, text, r, selected ? c.accent : c.text, alpha, true);
    if (focused) {
        StrokeRR(rt, b, r, 15.0f, WithA(c.accent, alpha * 0.55f), 2.0f);
    }
}

static void DrawBadge(FeedbackState &s, ID2D1RenderTarget *rt, ID2D1SolidColorBrush *b,
                      const FbColors &c, int index, int number, bool unlocked,
                      bool completed, float alpha, float check_p) {
    float cx = 26.0f;
    float cy = s.badge_cy[index];
    float r = 10.0f;
    bool current = false;
    if (index == 0) current = unlocked && !completed;
    else if (index == 1) current = unlocked && !completed;
    else if (index == 2) current = unlocked && !completed;
    else current = unlocked;

    if (current) {
        float halo = 0.10f + 0.12f * (0.5f + 0.5f * sinf(s.breath * (6.2831853f / 1.6f)));
        b->SetColor(WithA(c.accent, halo * alpha));
        rt->FillEllipse(MakeEllipse(cx, cy, 15.5f, 15.5f), b);
    }

    if (!unlocked) {
        b->SetColor(WithA(c.bg, alpha));
        rt->FillEllipse(MakeEllipse(cx, cy, r, r), b);
        StrokeRR(rt, b, MakeRect(cx - r, cy - r, cx + r, cy + r), r, WithA(c.muted, alpha), 1.2f);
        wchar_t num[8];
        _snwprintf(num, 7, L"%d", number);
        Txt(rt, b, s.fmt_badge.Get(), num, MakeRect(cx - 12, cy - 10, cx + 12, cy + 10),
            c.muted, alpha);
        return;
    }

    b->SetColor(WithA(c.accent, 0.16f * alpha));
    rt->FillEllipse(MakeEllipse(cx, cy, r, r), b);
    b->SetColor(WithA(c.accent, alpha));
    rt->FillEllipse(MakeEllipse(cx, cy, r, r), b);

    float cp = ClampF(check_p, 0.0f, 1.0f);
    if (cp > 0.01f) {
        float p0x = cx - 3.6f, p0y = cy + 0.2f;
        float p1x = cx - 1.0f, p1y = cy + 2.8f;
        float p2x = cx + 3.8f, p2y = cy - 2.6f;
        float leg1 = EaseOutCubic(ClampF(cp / 0.42f, 0.0f, 1.0f));
        b->SetColor(WithA(HexColor(0xFFFFFF), alpha));
        rt->DrawLine(MakePt(p0x, p0y), MakePt(LerpF(p0x, p1x, leg1), LerpF(p0y, p1y, leg1)),
                     b, 1.7f, s.round_stroke.Get());
        if (cp > 0.40f) {
            float leg2 = EaseOutCubic(ClampF((cp - 0.40f) / 0.60f, 0.0f, 1.0f));
            rt->DrawLine(MakePt(p1x, p1y), MakePt(LerpF(p1x, p2x, leg2), LerpF(p1y, p2y, leg2)),
                         b, 1.7f, s.round_stroke.Get());
        }
    }
    if (cp < 0.92f) {
        wchar_t num[8];
        _snwprintf(num, 7, L"%d", number);
        Txt(rt, b, s.fmt_badge.Get(), num, MakeRect(cx - 12, cy - 10, cx + 12, cy + 10),
            HexColor(0xFFFFFF), alpha * (1.0f - cp));
    }
}

static void DrawField(ID2D1RenderTarget *rt, ID2D1SolidColorBrush *b, const FbColors &c,
                      const D2D1_RECT_F &r, float alpha, float focus, float dx) {
    if (r.right - r.left < 2.0f || r.bottom - r.top < 2.0f) return;
    D2D1_RECT_F rc = r;
    rc.left += dx;
    rc.right += dx;
    float fe = EaseOutCubic(ClampF(focus, 0.0f, 1.0f));
    if (fe > 0.01f) {
        /* Two layered glows: a wide faint halo plus a tighter core. Drawn
         * before the fill so the field body always sits on top. */
        D2D1_RECT_F halo = MakeRect(rc.left - 3.0f, rc.top - 3.0f, rc.right + 3.0f, rc.bottom + 3.0f);
        StrokeRR(rt, b, halo, 11.0f, WithA(c.accent, 0.10f * fe * alpha), 3.0f);
        D2D1_RECT_F glow = MakeRect(rc.left - 1.5f, rc.top - 1.5f, rc.right + 1.5f, rc.bottom + 1.5f);
        StrokeRR(rt, b, glow, 9.5f, WithA(c.accent, 0.22f * fe * alpha), 2.0f);
    }
    FillRR(rt, b, rc, 8.0f, WithA(c.field, alpha));
    /* Border width and colour ease with the same focus curve so the ring
     * fades in instead of snapping at the halfway point. */
    float sw = LerpF(1.0f, 1.5f, fe);
    float inset = sw * 0.5f;
    D2D1_COLOR_F border = LerpC(c.border, c.accent, fe);
    StrokeRR(rt, b, MakeRect(rc.left + inset, rc.top + inset,
                             rc.right - inset, rc.bottom - inset),
             7.5f, WithA(border, alpha), sw);
}


static void DrawForm(FeedbackState &s, ID2D1RenderTarget *rt, ID2D1SolidColorBrush *b,
                     const FbColors &c) {
    uint64_t now = GetTickCount64();
    const float content_r = 404.0f;

    /* Outer border + specular (matches Settings). */
    b->SetColor(WithA(LerpC(MakeColor(0, 0, 0, 0.085f), MakeColor(1, 1, 1, 0.11f), s.theme_blend), 1.0f));
    rt->DrawRoundedRectangle(
        MakeRoundedRect(MakeRect(0.5f, 0.5f, s.logical_w - 0.5f, s.logical_h - 0.5f), 7.5f, 7.5f),
        b, 1.0f);
    b->SetColor(WithA(LerpC(MakeColor(1, 1, 1, 0.90f), MakeColor(1, 1, 1, 0.055f), s.theme_blend), 1.0f));
    rt->DrawLine(MakePt(10.0f, 1.5f), MakePt(s.logical_w - 10.0f, 1.5f), b, 1.0f);

    float t_header = IntroT(now, s.intro_start_ms, 0);
    SetYOffset(rt, (1.0f - t_header) * 8.0f);
    {
        float hcy = (s.rc_header.top + s.rc_header.bottom) * 0.5f;
        b->SetColor(WithA(c.accent, 1.0f));
        DrawFeedbackGlyph(rt, b, s.round_stroke.Get(), 22.0f, hcy + 0.5f, 5.6f);
        Txt(rt, b, s.fmt_title.Get(), Tr(STR_FB_TITLE),
            MakeRect(34.0f, s.rc_header.top + 4.0f, s.rc_close.left - 8.0f, s.rc_header.bottom - 2.0f),
            c.text, 1.0f);
        float ccx = (s.rc_close.left + s.rc_close.right) * 0.5f;
        float ccy = (s.rc_close.top + s.rc_close.bottom) * 0.5f;
        float ch = s.dv[FB_HIT_CLOSE];
        float close_a = s.sending ? 0.3f : 1.0f;
        if (ch > 0.004f) {
            b->SetColor(WithA(c.row_hover, ch * close_a));
            rt->FillEllipse(MakeEllipse(ccx, ccy, 12.0f, 12.0f), b);
        }
        b->SetColor(WithA(LerpC(c.text2, c.text, ch), close_a));
        float d = 4.1f;
        rt->DrawLine(MakePt(ccx - d, ccy - d), MakePt(ccx + d, ccy + d), b, 1.35f, s.round_stroke.Get());
        rt->DrawLine(MakePt(ccx + d, ccy - d), MakePt(ccx - d, ccy + d), b, 1.35f, s.round_stroke.Get());
    }
    SetYOffset(rt, 0.0f);

    if (s.direct_available) {
        float t_seg = IntroT(now, s.intro_start_ms, 1);
        SetYOffset(rt, (1.0f - t_seg) * 8.0f);
        FillRR(rt, b, s.rc_seg, 9.0f, c.track);
        StrokeRR(rt, b, MakeRect(s.rc_seg.left + 0.5f, s.rc_seg.top + 0.5f,
                                 s.rc_seg.right - 0.5f, s.rc_seg.bottom - 0.5f),
                 8.5f, c.border, 1.0f);
        float half = (s.rc_seg.right - s.rc_seg.left) * 0.5f;
        float thumb_l = s.rc_seg.left + s.seg_pos * half;
        float press_d = s.pr[FB_HIT_SEG_GITHUB] > s.pr[FB_HIT_SEG_DIRECT]
            ? s.pr[FB_HIT_SEG_GITHUB] : s.pr[FB_HIT_SEG_DIRECT];
        D2D1_RECT_F thumb = MakeRect(thumb_l + 2.0f + press_d, s.rc_seg.top + 2.0f + press_d * 0.6f,
                                     thumb_l + half - 2.0f - press_d, s.rc_seg.bottom - 2.0f - press_d * 0.6f);
        b->SetColor(MakeColor(0, 0, 0, 0.075f * (1.0f - s.theme_blend)));
        rt->FillRoundedRectangle(
            MakeRoundedRect(MakeRect(thumb.left, thumb.top + 1.0f, thumb.right, thumb.bottom + 1.0f), 7.5f, 7.5f), b);
        FillRR(rt, b, thumb, 7.5f, LerpC(HexColor(0xFFFFFF, 0.99f), MakeColor(1, 1, 1, 0.155f), s.theme_blend));
        StrokeRR(rt, b, MakeRect(thumb.left + 0.5f, thumb.top + 0.5f, thumb.right - 0.5f, thumb.bottom - 0.5f),
                 7.0f, LerpC(MakeColor(0, 0, 0, 0.06f), MakeColor(1, 1, 1, 0.14f), s.theme_blend), 1.0f);
        float act[2] = { 1.0f - s.seg_pos, s.seg_pos };
        const wchar_t *labels[2] = { Tr(STR_FB_ROUTE_GITHUB), Tr(STR_FB_ROUTE_DIRECT) };
        for (int i = 0; i < 2; ++i) {
            D2D1_COLOR_F ink = LerpC(c.text2, c.text, act[i]);
            Txt(rt, b, s.fmt_chip.Get(), labels[i], s.rc_seg_btn[i], ink, 1.0f, true);
            if (s.keyboard_nav && s.focused_hit == FB_HIT_SEG_GITHUB + i) {
                StrokeRR(rt, b, s.rc_seg_btn[i], 7.5f, WithA(c.accent, 0.55f), 1.6f);
            }
        }
        const wchar_t *hint_gh = Tr(STR_FB_HINT_GITHUB);
        const wchar_t *hint_direct = Tr(STR_FB_HINT_DIRECT);
        Txt(rt, b, s.fmt_hint.Get(), hint_gh, s.rc_hint, c.text2, 1.0f - s.main_text, true);
        Txt(rt, b, s.fmt_hint.Get(), hint_direct, s.rc_hint, c.text2, s.main_text, true);
        SetYOffset(rt, 0.0f);
    }

    bool can_submit = CanSubmit(s);
    bool step_type = (s.type >= 0);
    float a1 = 1.0f;
    float a2 = step_type ? 1.0f : 0.38f;
    float a3 = (s.content_ok ? 1.0f : 0.38f) * ClampF(s.diag_t, 0.0f, 1.0f);
    float a4 = can_submit ? 1.0f : 0.38f;

    /* Timeline base + progress, drawn segment by segment between badge
     * edges so the line never runs under the circles themselves. */
    {
        float x = 26.0f;
        float r = 10.0f;
        float segs[3][2] = {
            { s.badge_cy[0] + r, s.badge_cy[1] - r },
            { s.badge_cy[1] + r, s.badge_cy[2] - r },
            { s.badge_cy[2] + r, s.badge_cy[3] - r },
        };
        if (s.type == 2) {
            segs[1][0] = s.badge_cy[1] + r;
            segs[1][1] = s.badge_cy[3] - r;
        }
        b->SetColor(WithA(c.border, 1.0f));
        for (int i = 0; i < 3; ++i) {
            if (s.type == 2 && i == 2) continue;
            if (segs[i][1] > segs[i][0]) {
                rt->DrawLine(MakePt(x, segs[i][0]), MakePt(x, segs[i][1]), b, 2.0f);
            }
        }
        b->SetColor(WithA(c.accent, 0.9f));
        for (int i = 0; i < 3; ++i) {
            if (s.type == 2 && i == 2) continue;
            float top = segs[i][0];
            float bot = segs[i][1];
            float done_end = s.timeline_pos;
            if (done_end <= top) continue;
            if (done_end > bot) done_end = bot;
            rt->DrawLine(MakePt(x, top), MakePt(x, done_end), b, 2.0f);
        }
    }

    float t1 = IntroT(now, s.intro_start_ms, 2);
    SetYOffset(rt, (1.0f - t1) * 8.0f);
    DrawBadge(s, rt, b, c, 0, 1, true, step_type, a1, s.check_t[0]);
    Txt(rt, b, s.fmt_step.Get(), Tr(STR_FB_STEP_TYPE),
        s.rc_step_title[0], c.text, a1, true);
    static const StrId kTypeIds[3] = { STR_FB_TYPE_ADAPT, STR_FB_TYPE_BUG, STR_FB_TYPE_IDEA };
    float shake_chips = 0.0f;
    if (s.shake_hit == FB_HIT_TYPE_0) shake_chips = ShakeDX(s, FB_HIT_TYPE_0);
    for (int i = 0; i < 3; ++i) {
        bool sel = (s.type == i);
        DrawChip(rt, b, s.fmt_chip.Get(), c, s.rc_type_chip[i], Tr(kTypeIds[i]), sel,
                 s.dv[FB_HIT_TYPE_0 + i], s.pr[FB_HIT_TYPE_0 + i], a1, shake_chips,
                 s.keyboard_nav && s.focused_hit == FB_HIT_TYPE_0 + i);
    }
    SetYOffset(rt, 0.0f);

    /* Step 2: device / content. */
    float t2 = IntroT(now, s.intro_start_ms, 3);
    SetYOffset(rt, (1.0f - t2) * 8.0f);
    DrawBadge(s, rt, b, c, 1, 2, step_type, s.content_ok, a2, s.check_t[1]);
    {
        float dv = ClampF(s.device_t, 0.0f, 1.0f);
        const wchar_t *title_dev = Tr(STR_FB_STEP_DEVICE);
        const wchar_t *title_cnt = Tr(STR_FB_STEP_CONTENT);
        Txt(rt, b, s.fmt_step.Get(), title_dev, s.rc_step_title[1], c.text, a2 * ClampF(2 * dv - 1, 0, 1), true);
        Txt(rt, b, s.fmt_step.Get(), title_cnt, s.rc_step_title[1], c.text, a2 * ClampF(1 - 2 * dv, 0, 1), true);
    }
    float dev = ClampF(s.device_t, 0.0f, 1.0f);
    // Cross-fade the two first rows in place. Their coordinates already
    // include layout motion, so no second slide transform is applied.
    float device_alpha = a2 * ClampF(2.0f * dev - 1.0f, 0, 1);
    float idea_alpha = a2 * ClampF(1.0f - 2.0f * dev, 0, 1);
    if (device_alpha > 0.0f) {
        Txt(rt, b, s.fmt_lbl.Get(), Tr(STR_FB_LBL_BRAND), s.rc_lbl_brand, c.text2, device_alpha, true);
        Txt(rt, b, s.fmt_lbl.Get(), Tr(STR_FB_LBL_MODEL), s.rc_lbl_model, c.text2, device_alpha, true);
        DrawField(rt, b, c, s.rc_brand, device_alpha, s.focus_t[1], ShakeDX(s, FB_HIT_BRAND));
        DrawField(rt, b, c, s.rc_model, device_alpha, s.focus_t[2], ShakeDX(s, FB_HIT_MODEL));
        float ca = device_alpha * (1.0f - s.short_t);
        if (ca > 0.001f) {
            rt->PushAxisAlignedClip(MakeRect(s.rc_lbl_conn.left - 5.0f, s.rc_lbl_conn.top,
                content_r, fmaxf(s.rc_lbl_conn.top, s.rc_lbl_desc.top)), D2D1_ANTIALIAS_MODE_ALIASED);
            Txt(rt, b, s.fmt_lbl.Get(), Tr(STR_FB_LBL_CONN), s.rc_lbl_conn, c.text2, ca, true);
            static const StrId kConnIds[3] = { STR_FB_CONN_24G, STR_FB_CONN_BT, STR_FB_CONN_WIRED };
            for (int i = 0; i < 3; ++i) {
                DrawChip(rt, b, s.fmt_chip.Get(), c, s.rc_conn_chip[i], Tr(kConnIds[i]), s.conn == i,
                         s.dv[FB_HIT_CONN_0 + i], s.pr[FB_HIT_CONN_0 + i], ca,
                         ShakeDX(s, FB_HIT_CONN_0), s.keyboard_nav && s.focused_hit == FB_HIT_CONN_0 + i);
            }
            rt->PopAxisAlignedClip();
        }
    }
    if (idea_alpha > 0.0f) {
        Txt(rt, b, s.fmt_lbl.Get(), Tr(STR_FB_LBL_TITLE), s.rc_lbl_title, c.text2, idea_alpha, true);
        DrawField(rt, b, c, s.rc_title, idea_alpha, s.focus_t[6], ShakeDX(s, FB_HIT_TITLE));
    }
    if (DeviceOnGithub(s)) {
        Txt(rt, b, s.fmt_hint.Get(), Tr(STR_FB_GH_DEVICE_HINT),
            MakeRect(s.rc_brand.left, s.rc_brand.bottom + 7.0f, content_r, s.rc_brand.bottom + 28.0f),
            c.text2, a2 * s.short_t, true);
    } else {
        float desc_alpha = a2 * (1.0f - s.short_t);
        const wchar_t *desc_lbl = (s.type == 2) ? Tr(STR_FB_LBL_DESC_IDEA)
                                : (s.type == 1) ? Tr(STR_FB_LBL_DESC_REQ)
                                : Tr(STR_FB_LBL_DESC_OPT);
        Txt(rt, b, s.fmt_lbl.Get(), desc_lbl, s.rc_lbl_desc, c.text2, desc_alpha, true);
        float f_desc = s.focus_t[3] + (s.focused_hit == FB_HIT_DESC ? 1.0f : 0.0f);
        DrawField(rt, b, c, s.rc_desc, desc_alpha, ClampF(f_desc, 0, 1), ShakeDX(s, FB_HIT_DESC));
    }
    SetYOffset(rt, 0.0f);

    /* Step 3: diagnostics. */
    if (s.diag_t > 0.01f) {
        float t3 = IntroT(now, s.intro_start_ms, 4);
        SetYOffset(rt, (1.0f - t3) * 8.0f);
        bool clip_step3 = s.diag_t < 0.99f;
        if (clip_step3) {
            rt->PushAxisAlignedClip(
                MakeRect(0.0f, s.rc_step_title[2].top - 2.0f, s.logical_w, s.rc_contact.top - 1.0f),
                D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        }
        DrawBadge(s, rt, b, c, 2, 3, s.content_ok, s.step3_ok, a3, s.check_t[2]);
        Txt(rt, b, s.fmt_step.Get(), Tr(STR_FB_STEP_DIAG),
            s.rc_step_title[2], c.text, a3, true);

        bool confirm_hover = s.hover_hit == FB_HIT_CONFIRM;
        D2D1_RECT_F row = s.rc_confirm;
        row.left += ShakeDX(s, FB_HIT_CONFIRM);
        row.right += ShakeDX(s, FB_HIT_CONFIRM);
        if (confirm_hover) {
            FillRR(rt, b, MakeRect(row.left - 2.0f, row.top, row.right + 2.0f, row.bottom), 7.0f,
                   WithA(c.row_hover, a3));
        }
        float box = 18.0f;
        float by = (row.top + row.bottom) * 0.5f;
        D2D1_RECT_F brc = MakeRect(row.left + 2.0f, by - box * 0.5f, row.left + 2.0f + box, by + box * 0.5f);
        float cp = ClampF(s.confirm_t, 0.0f, 1.0f);
        FillRR(rt, b, brc, 5.0f, WithA(s.confirm ? c.accent : c.field, a3));
        StrokeRR(rt, b, MakeRect(brc.left + 0.5f, brc.top + 0.5f, brc.right - 0.5f, brc.bottom - 0.5f),
                 4.5f, WithA(s.confirm ? c.accent : c.border, a3), 1.0f);
        if (s.confirm) {
            b->SetColor(WithA(HexColor(0xFFFFFF), a3));
            float cx = (brc.left + brc.right) * 0.5f;
            float cy = (brc.top + brc.bottom) * 0.5f;
            float leg1 = EaseOutCubic(ClampF(cp / 0.45f, 0.0f, 1.0f));
            rt->DrawLine(MakePt(cx - 4.4f, cy + 0.2f), MakePt(LerpF(cx - 4.4f, cx - 1.2f, leg1),
                         LerpF(cy + 0.2f, cy + 3.2f, leg1)), b, 1.8f, s.round_stroke.Get());
            if (cp > 0.35f) {
                float leg2 = EaseOutCubic(ClampF((cp - 0.35f) / 0.65f, 0.0f, 1.0f));
                rt->DrawLine(MakePt(cx - 1.2f, cy + 3.2f), MakePt(LerpF(cx - 1.2f, cx + 4.6f, leg2),
                             LerpF(cy + 3.2f, cy - 3.4f, leg2)), b, 1.8f, s.round_stroke.Get());
            }
        }
        const wchar_t *ok_text = (DeviceOnGithub(s) || s.conn == 1) ? Tr(STR_FB_DRIVER_OK_BT) : Tr(STR_FB_DRIVER_OK);
        Txt(rt, b, s.fmt_body.Get(), ok_text,
            MakeRect(brc.right + 8.0f, row.top, row.right, row.bottom), c.text, a3, true);

        if (s.warn_t > 0.02f) {
            D2D1_RECT_F wr = s.rc_warn;
            float wy = (wr.top + wr.bottom) * 0.5f;
            b->SetColor(WithA(c.amber, a3 * s.warn_t));
            rt->FillEllipse(MakeEllipse(wr.left + 5.0f, wy, 2.6f, 2.6f), b);
            Txt(rt, b, s.fmt_hint.Get(), Tr(STR_FB_WARN_24G),
                MakeRect(wr.left + 13.0f, wr.top, wr.right, wr.bottom), c.text2, a3 * s.warn_t, true);
        }

        bool diag_enabled = s.confirm && s.content_ok;
        float da = a3 * (diag_enabled ? 1.0f : 0.70f);
        bool running = (s.diag_state == FB_DIAG_RUNNING);
        bool success = (s.diag_state == FB_DIAG_SUCCESS);
        bool failed = (s.diag_state == FB_DIAG_FAILED);
        D2D1_RECT_F dr = s.rc_diag;
        float diag_dx = ShakeDX(s, FB_HIT_DIAG);
        dr.left += diag_dx;
        dr.right += diag_dx;
        FillRR(rt, b, dr, 8.5f, WithA(success ? WithA(c.accent, 0.10f) : c.field, da));
        float dhv = EaseOutCubic(ClampF(s.dv[FB_HIT_DIAG], 0.0f, 1.0f));
        if (success && dhv > 0.01f) {
            FillRR(rt, b, dr, 8.5f, WithA(c.row_hover, da * 0.8f * dhv));
        }
        D2D1_COLOR_F diag_border = failed ? c.danger
            : success ? WithA(c.accent, 0.55f)
            : LerpC(c.border, c.accent, dhv);
        StrokeRR(rt, b, MakeRect(dr.left + 0.5f, dr.top + 0.5f, dr.right - 0.5f, dr.bottom - 0.5f),
                 8.0f, WithA(diag_border, da), failed ? 1.4f : 1.0f);
        float icy = (dr.top + dr.bottom) * 0.5f + 0.5f;
        /* Icons cross-fade with diag_vis_t (0 idle, 1 running, 2 success). */
        float vt = ClampF(s.diag_vis_t, 0.0f, 2.0f);
        float w_idle = ClampF(1.0f - vt, 0.0f, 1.0f);
        float w_run = ClampF(1.0f - fabsf(vt - 1.0f), 0.0f, 1.0f);
        float w_ok = ClampF(vt - 1.0f, 0.0f, 1.0f);
        if (w_run > 0.01f) {
            DrawOrbitalSpinner(s.d2d_factory.Get(), rt, dr.left + 19.0f, icy, 6.0f, s.spinner,
                               WithA(c.border, da * w_run), WithA(c.accent, da * w_run),
                               1.6f, b, s.round_stroke.Get());
        }
        if (w_ok > 0.01f) {
            b->SetColor(WithA(c.accent, da * w_ok));
            rt->DrawLine(MakePt(dr.left + 14.0f, icy + 0.5f), MakePt(dr.left + 17.0f, icy + 3.5f),
                         b, 1.6f, s.round_stroke.Get());
            rt->DrawLine(MakePt(dr.left + 17.0f, icy + 3.5f), MakePt(dr.left + 23.0f, icy - 3.0f),
                         b, 1.6f, s.round_stroke.Get());
        }
        if (w_idle > 0.01f) {
            b->SetColor(WithA(LerpC(c.text, c.accent, dhv), da * w_idle));
            DrawRefreshIcon(s.d2d_factory.Get(), rt, b, s.round_stroke.Get(),
                            dr.left + 19.0f, icy, 5.6f, 0.0f);
        }
        const wchar_t *dlabel = running ? Tr(STR_FB_DIAG_RUNNING)
                              : success ? Tr(STR_FB_DIAG_AGAIN) : Tr(STR_FB_DIAG_START);
        float label_ok = ClampF((vt - 1.0f) * 0.5f + 0.5f, 0.0f, 1.0f);
        Txt(rt, b, s.fmt_body.Get(), dlabel,
            MakeRect(dr.left + 30.0f, dr.top + 1.0f, dr.right - 6.0f, dr.bottom - 1.0f),
            LerpC(c.text, c.accent, label_ok), da, true);
        /* No travelling bar: the orbital spinner on the left already reads
         * as progress. State changes cross-fade via diag_state_t below. */
        if (success) {
            wchar_t meta[80];
            double kb = static_cast<double>(s.report_len) / 1024.0;
            if (s.summary.truncated) wcscpy_s(meta, Tr(STR_FB_DIAG_LIMIT));
            else _snwprintf(meta, 79, Tr(STR_FB_DIAG_DONE_FMT), static_cast<int>(s.summary.ifaces), kb);
            meta[79] = L'\0';
            {
                D2D1_RECT_F mr = MakeRect(dr.right + 8.0f, dr.top, s.rc_diag_view.left - 4.0f, dr.bottom);
                float avail = mr.right - mr.left;
                if (avail > 30.0f && TextWidth(s, meta, s.fmt_hint.Get()) > avail) {
                    /* Ellipsize instead of hard-clipping mid-glyph. */
                    wchar_t cut[80];
                    wcsncpy_s(cut, meta, 79);
                    cut[79] = L'\0';
                    while (cut[0] && TextWidth(s, cut, s.fmt_hint.Get()) + 14.0f > avail) {
                        size_t len = wcslen(cut);
                        cut[len - 1] = L'\0';
                    }
                    wcscat_s(cut, L"\u2026");
                    Txt(rt, b, s.fmt_hint.Get(), cut, mr, s.summary.truncated ? c.danger : c.text2, a3, true);
                } else {
                    Txt(rt, b, s.fmt_hint.Get(), meta, mr, s.summary.truncated ? c.danger : c.text2, a3, true);
                }
            }
            Txt(rt, b, s.fmt_hint.Get(), Tr(STR_FB_DIAG_VIEW), s.rc_diag_view,
                c.accent, a3, true);
        } else if (failed && now - s.diag_fail_ms < 2500u) {
            Txt(rt, b, s.fmt_hint.Get(), Tr(STR_FB_DIAG_FAIL),
                MakeRect(dr.right + 8.0f, dr.top, content_r, dr.bottom), c.danger, a3, true);
        } else if (!running) {
            Txt(rt, b, s.fmt_hint.Get(), Tr(STR_FB_DIAG_KEEP),
                MakeRect(dr.right + 8.0f, dr.top, content_r, dr.bottom), c.text2, a3, true);
        }
        if (clip_step3) rt->PopAxisAlignedClip();
        SetYOffset(rt, 0.0f);
    }

    /* Step 4: submit. */
    float t4 = IntroT(now, s.intro_start_ms, 5);
    SetYOffset(rt, (1.0f - t4) * 8.0f);
    {
        int number = (s.type == 2) ? 3 : 4;
        int other = (s.type == 2) ? 4 : 3;
        float idea = 1.0f - ClampF(s.device_t, 0.0f, 1.0f);
        DrawBadge(s, rt, b, c, 3, number, can_submit, false, a4, 0.0f);
        /* Crossfade the visible number when the suggestion type collapses step 3. */
        if (idea > 0.01f && idea < 0.99f) {
            wchar_t num[8];
            _snwprintf(num, 7, L"%d", other);
            Txt(rt, b, s.fmt_badge.Get(), num, MakeRect(14.0f, s.badge_cy[3] - 10.0f,
                                                       38.0f, s.badge_cy[3] + 10.0f),
                HexColor(0xFFFFFF), a4 * (1.0f - idea));
        }
    }
    if (s.direct_available && s.contact_t > 0.02f) {
        float fc = s.focus_t[4];
        float ca = LerpF(a4, 1.0f, ClampF(s.contact_t, 0.0f, 1.0f));
        if (s.rc_lbl_contact.bottom - s.rc_lbl_contact.top > 1.0f) {
            Txt(rt, b, s.fmt_lbl.Get(), Tr(STR_FB_LBL_CONTACT), s.rc_lbl_contact,
                c.text2, ca * ClampF(s.contact_t, 0.0f, 1.0f), true);
        }
        if (s.rc_contact.bottom - s.rc_contact.top > 2.0f) {
            DrawField(rt, b, c, s.rc_contact, ca, ClampF(fc, 0, 1), 0.0f);
        }
    }

    if (s.send_error && s.err_t > 0.01f && s.rc_err.bottom - s.rc_err.top > 1.0f) {
        FillRR(rt, b, s.rc_err, 6.0f, WithA(c.danger, 0.10f * s.err_t));
        const wchar_t *msg = (s.send_error == FB_SEND_CLIPBOARD) ? Tr(STR_FB_ERR_CLIPBOARD)
                          : (s.send_error == FB_SEND_TEXT_TOO_LONG) ? Tr(STR_FB_ERR_TEXT_TOO_LONG)
                          : (s.send_error == FB_SEND_GITHUB_URL) ? Tr(STR_FB_ERR_GITHUB_URL)
                          : (s.send_error == FB_SEND_BROWSER) ? Tr(STR_FB_ERR_BROWSER)
                          : (s.send_error == FB_SEND_RATE) ? Tr(STR_FB_ERR_RATE)
                          : (s.send_error == FB_SEND_OFF || s.send_error == FB_SEND_CRED) ? Tr(STR_FB_ERR_OFF)
                          : Tr(STR_FB_ERR_NET);
        Txt(rt, b, s.fmt_hint.Get(), msg,
            MakeRect(s.rc_err.left + 8.0f, s.rc_err.top, s.rc_err_action.left - 4.0f, s.rc_err.bottom),
            c.danger, s.err_t, true);
        bool use_gh = (s.send_error == FB_SEND_OFF || s.send_error == FB_SEND_CRED ||
                       s.send_error == FB_SEND_RATE);
        bool edit_content = s.send_error == FB_SEND_TEXT_TOO_LONG || s.send_error == FB_SEND_GITHUB_URL;
        const wchar_t *action = use_gh ? Tr(STR_FB_ACT_USE_GH)
                               : edit_content ? Tr(STR_FB_ACT_EDIT_CONTENT)
                               : Tr(STR_FB_ACT_RETRY);
        Txt(rt, b, s.fmt_hint.Get(), action, s.rc_err_action,
            s.hover_hit == FB_HIT_ERR_ACTION ? c.danger : c.accent, s.err_t, true);
    } else if (s.gh_toast_kind && s.toast_t > 0.01f && s.rc_toast.bottom - s.rc_toast.top > 1.0f) {
        FillRR(rt, b, s.rc_toast, 7.0f, WithA(c.accent, 0.13f * s.toast_t));
        if (s.gh_toast_kind == 1) {
            /* Two lines so the paste step is unmissable. */
            float line_h = (s.rc_toast.bottom - s.rc_toast.top) * 0.5f;
            Txt(rt, b, s.fmt_hint.Get(), Tr(STR_FB_GH_COPIED),
                MakeRect(s.rc_toast.left + 10.0f, s.rc_toast.top,
                         s.rc_toast_copy.left - 8.0f, s.rc_toast.top + line_h),
                c.text, s.toast_t, true);
            Txt(rt, b, s.fmt_hint.Get(), Tr(s.NeedsAttachment() ? STR_FB_GH_ATTACH :
                                            s.type == 0 ? STR_FB_GH_DEVICE_PASTE : STR_FB_GH_PASTE),
                MakeRect(s.rc_toast.left + 10.0f, s.rc_toast.top + line_h,
                         s.rc_toast.right - 10.0f, s.rc_toast.bottom),
                c.text, s.toast_t, true);
            if (s.toast_t > 0.5f) {
                Txt(rt, b, s.fmt_hint.Get(), Tr(STR_FB_COPY_AGAIN), s.rc_toast_copy,
                    s.hover_hit == FB_HIT_TOAST_COPY ? c.accent : c.text2,
                    s.toast_t, true);
            }
        } else {
            Txt(rt, b, s.fmt_hint.Get(), Tr(STR_FB_GH_OPENED_IDEA),
                MakeRect(s.rc_toast.left + 10.0f, s.rc_toast.top,
                         s.rc_toast.right - 10.0f, s.rc_toast.bottom),
                c.text, s.toast_t, true);
        }
    }

    /* Main submit button. */
    {
        bool enabled = can_submit && !s.sending;
        float press = EaseOutCubic(ClampF(s.pr[FB_HIT_SUBMIT], 0.0f, 1.0f));
        D2D1_RECT_F br = s.rc_submit;
        float inset = 1.5f * press;
        br.left += inset; br.right -= inset; br.top += inset * 0.7f; br.bottom -= inset * 0.7f;
        /* Both routes use the green accent fill with white regular-weight
         * text (author preference; keep hover/focus rings on the accent). */
        D2D1_COLOR_F fill = c.accent;
        if (enabled && s.hover_hit == FB_HIT_SUBMIT) {
            fill = Brighten(fill, 0.05f);
        }
        float ba = enabled ? 1.0f : 0.35f;
        if (s.sending) ba = 1.0f;
        FillRR(rt, b, br, 10.0f, WithA(fill, ba));
        const wchar_t *label = s.sending ? Tr(STR_FB_BTN_SENDING)
                             : (s.route == 1 ? Tr(STR_FB_BTN_SUBMIT) : Tr(STR_FB_BTN_GITHUB));
        D2D1_COLOR_F on = HexColor(0xFFFFFF);
        if (s.sending) {
            DrawOrbitalSpinner(s.d2d_factory.Get(), rt, br.left + 34.0f,
                               (br.top + br.bottom) * 0.5f, 6.0f, s.spinner,
                               WithA(on, 0.34f), WithA(on, 1.0f), 1.6f, b, s.round_stroke.Get());
        }
        Txt(rt, b, s.fmt_btn.Get(), label, br, on, ba);
        if (s.keyboard_nav && s.focused_hit == FB_HIT_SUBMIT) {
            StrokeRR(rt, b, br, 10.0f, WithA(HexColor(0xFFFFFF), 0.65f), 2.0f);
        }
    }
    SetYOffset(rt, 0.0f);
}

static void DrawSuccess(FeedbackState &s, ID2D1RenderTarget *rt, ID2D1SolidColorBrush *b,
                        const FbColors &c) {
    uint64_t now = GetTickCount64();
    bool is_dark = s.theme_blend > 0.5f;
    float cx = 210.0f;
    float cy = s.compact ? 170.0f : 200.0f;
    float elapsed = static_cast<float>(now - s.success_start_ms);
    float anim = ClampF((elapsed - 120.0f) / 520.0f, 0.0f, 1.0f);
    float content_a = EaseOutCubic(ClampF((elapsed - 300.0f) / 240.0f, 0.0f, 1.0f));
    DrawScanCompleteAnim(s.d2d_factory.Get(), rt, s.round_stroke.Get(), cx, cy, 28.0f,
                         is_dark, anim, 1.0f);

    float title_y = cy + 52.0f;
    Txt(rt, b, s.fmt_title_c.Get(), Tr(STR_FB_DONE_TITLE),
        MakeRect(48.0f, title_y, 372.0f, title_y + 24.0f), c.text, content_a, true);

    D2D1_RECT_F tr = s.rc_ticket;
    wchar_t ticket_w[24] = L"OC000000-0000";
    if (s.ticket[0]) MultiByteToWideChar(CP_UTF8, 0, s.ticket, -1, ticket_w, 24);
    Txt(rt, b, s.fmt_mono.Get(), ticket_w, tr, c.text, content_a, true);
    float ix = (s.rc_ticket_copy.left + s.rc_ticket_copy.right) * 0.5f;
    float iy = (s.rc_ticket_copy.top + s.rc_ticket_copy.bottom) * 0.5f;
    bool copied = s.ticket_copied_until > now;
    b->SetColor(WithA(copied ? c.accent : c.text2, content_a));
    rt->DrawRoundedRectangle(MakeRoundedRect(MakeRect(ix - 7.0f, iy - 7.0f, ix + 2.0f, iy + 2.0f), 2.0f, 2.0f), b, 1.2f);
    b->SetColor(WithA(copied ? c.accent : c.text2, 0.75f * content_a));
    rt->DrawRoundedRectangle(MakeRoundedRect(MakeRect(ix - 2.0f, iy - 2.0f, ix + 7.0f, iy + 7.0f), 2.0f, 2.0f), b, 1.2f);
    if (copied) {
        Txt(rt, b, s.fmt_hint.Get(), Tr(STR_FB_COPIED),
            MakeRect(48.0f, tr.bottom + 2.0f, 372.0f, tr.bottom + 20.0f), c.accent, content_a, true);
    }

    D2D1_RECT_F br = s.rc_done;
    float press = EaseOutCubic(ClampF(s.pr[FB_HIT_DONE], 0.0f, 1.0f));
    br.left += press * 1.5f; br.right -= press * 1.5f;
    br.top += press; br.bottom -= press;
    D2D1_COLOR_F fill = c.accent;
    if (s.hover_hit == FB_HIT_DONE) fill = Brighten(fill, 0.06f);
    FillRR(rt, b, br, 10.0f, WithA(fill, content_a));
    Txt(rt, b, s.fmt_btn.Get(), Tr(STR_FB_BTN_DONE), br, HexColor(0xFFFFFF), content_a);
}

static void DrawSheet(FeedbackState &s, ID2D1RenderTarget *rt, ID2D1SolidColorBrush *b,
                      const FbColors &c) {
    if (!s.sheet_open && s.sheet_t <= 0.002f) return;
    uint64_t now = GetTickCount64();
    float a = s.sheet_open ? 1.0f : ClampF(s.sheet_t, 0.0f, 1.0f);
    b->SetColor(MakeColor(0, 0, 0, 0.25f * a));
    rt->FillRectangle(MakeRect(0, 0, s.logical_w, s.logical_h), b);

    D2D1_COLOR_F panel = LerpC(HexColor(0xFAFAFC), HexColor(0x242429), s.theme_blend);
    b->SetColor(panel);
    rt->FillRoundedRectangle(MakeRoundedRect(s.rc_sheet, 12.0f, 12.0f), b);
    b->SetColor(WithA(c.border, 1.0f));
    rt->DrawRoundedRectangle(
        MakeRoundedRect(MakeRect(s.rc_sheet.left + 0.5f, s.rc_sheet.top + 0.5f,
                                 s.rc_sheet.right - 0.5f, s.rc_sheet.bottom - 0.5f), 11.5f, 11.5f),
        b, 1.0f);

    /* Clip everything to the panel rect: while the sheet grows/shrinks the
     * bottom buttons must never paint outside it (white boxes on the
     * submit button). */
    rt->PushAxisAlignedClip(s.rc_sheet, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);

    Txt(rt, b, s.fmt_title.Get(), Tr(STR_FB_SHEET_TITLE),
        MakeRect(s.rc_sheet.left + 18.0f, s.rc_sheet.top + 14.0f,
                 s.rc_sheet.right - 18.0f, s.rc_sheet.top + 38.0f), c.text, a, true);
    Txt(rt, b, s.fmt_hint.Get(), Tr(STR_FB_SHEET_NOTE),
        MakeRect(s.rc_sheet.left + 18.0f, s.rc_sheet.top + 38.0f,
                 s.rc_sheet.right - 18.0f, s.rc_sheet.top + 54.0f), c.text2, a, true);

    if (s.rc_sheet_edit.bottom - s.rc_sheet_edit.top > 4.0f) {
        FillRR(rt, b, s.rc_sheet_edit, 8.0f, c.field);
        StrokeRR(rt, b, MakeRect(s.rc_sheet_edit.left + 0.5f, s.rc_sheet_edit.top + 0.5f,
                                 s.rc_sheet_edit.right - 0.5f, s.rc_sheet_edit.bottom - 0.5f),
                 7.5f, c.border, 1.0f);
    }
    if (s.sheet_edit_shown) {
        int total = static_cast<int>(SendMessageW(s.sheet, EM_GETLINECOUNT, 0, 0));
        int first = static_cast<int>(SendMessageW(s.sheet, EM_GETFIRSTVISIBLELINE, 0, 0));
        int visible = SheetVisibleLines(s);
        if (total > visible && s.rc_sheet_scroll.bottom > s.rc_sheet_scroll.top) {
            float track_h = s.rc_sheet_scroll.bottom - s.rc_sheet_scroll.top;
            float thumb_h = track_h * static_cast<float>(visible) / static_cast<float>(total);
            if (thumb_h < 28.0f) thumb_h = 28.0f;
            if (thumb_h > track_h) thumb_h = track_h;
            float frac = (total > visible) ? static_cast<float>(first) / static_cast<float>(total - visible) : 0.0f;
            if (frac < 0.0f) frac = 0.0f;
            if (frac > 1.0f) frac = 1.0f;
            float thumb_top = s.rc_sheet_scroll.top + (track_h - thumb_h) * frac;
            FillRR(rt, b, s.rc_sheet_scroll, 2.0f, WithA(c.border, 0.30f * a));
            FillRR(rt, b, MakeRect(s.rc_sheet_scroll.left, thumb_top,
                                   s.rc_sheet_scroll.right, thumb_top + thumb_h),
                   2.0f, WithA(c.text2, 0.78f * a));
        }
    }

    if (s.SheetPages() > 1) {
        wchar_t counter[32];
        swprintf(counter, _countof(counter), L"%d / %d", s.sheet_page + 1, s.SheetPages());
        Txt(rt, b, s.fmt_chip.Get(), counter,
            MakeRect(s.rc_sheet_prev.right, s.rc_sheet_prev.top, s.rc_sheet_next.left, s.rc_sheet_prev.bottom),
            c.text2, a);
        FillRR(rt, b, s.rc_sheet_prev, 8.0f, c.field);
        FillRR(rt, b, s.rc_sheet_next, 8.0f, c.field);
        Txt(rt, b, s.fmt_btn.Get(), L"‹", s.rc_sheet_prev, s.sheet_page ? c.accent : c.muted, a);
        Txt(rt, b, s.fmt_btn.Get(), L"›", s.rc_sheet_next,
            s.sheet_page + 1 < s.SheetPages() ? c.accent : c.muted, a);
    }
    bool copied = s.copied_until > now;
    const wchar_t *copy_label = copied ? Tr(STR_FB_COPIED) : Tr(STR_FB_SHEET_COPY);
    FillRR(rt, b, s.rc_sheet_copy, 8.0f, c.field);
    StrokeRR(rt, b, MakeRect(s.rc_sheet_copy.left + 0.5f, s.rc_sheet_copy.top + 0.5f,
                             s.rc_sheet_copy.right - 0.5f, s.rc_sheet_copy.bottom - 0.5f),
             7.5f, copied ? c.accent : c.border, 1.0f);
    Txt(rt, b, s.fmt_chip.Get(), copy_label, s.rc_sheet_copy,
        copied ? c.accent : c.text, a, true);
    FillRR(rt, b, s.rc_sheet_close, 8.0f, c.accent);
    Txt(rt, b, s.fmt_chip.Get(), Tr(STR_FB_SHEET_CLOSE), s.rc_sheet_close,
        HexColor(0xFFFFFF), a, true);
    rt->PopAxisAlignedClip();
}

/* The confirmation precedes any clipboard or browser action. */
static void DrawGhConfirm(FeedbackState &s, ID2D1RenderTarget *rt,
                          ID2D1SolidColorBrush *b, const FbColors &c) {
    if (!s.gh_confirm_open) return;
    float a = ClampF(s.gh_confirm_t, 0.0f, 1.0f);
    b->SetColor(MakeColor(0, 0, 0, 0.32f * a));
    rt->FillRectangle(MakeRect(0, 0, s.logical_w, s.logical_h), b);

    D2D1_COLOR_F panel = LerpC(HexColor(0xFFFFFF), HexColor(0x2B2B30), s.theme_blend);
    FillRR(rt, b, s.rc_gh_panel, 12.0f, WithA(panel, a));
    StrokeRR(rt, b, MakeRect(s.rc_gh_panel.left + 0.5f, s.rc_gh_panel.top + 0.5f,
                             s.rc_gh_panel.right - 0.5f, s.rc_gh_panel.bottom - 0.5f),
             11.5f, WithA(c.border, a), 1.0f);

    Txt(rt, b, s.fmt_title.Get(), Tr(STR_FB_GH_DLGTITLE),
        MakeRect(s.rc_gh_panel.left + 20.0f, s.rc_gh_panel.top + 16.0f,
                 s.rc_gh_panel.right - 20.0f, s.rc_gh_panel.top + 44.0f),
        c.text, a, true);
    const wchar_t *body = Tr(s.NeedsAttachment() ? STR_FB_GH_ATTACH_BODY :
                             s.type == 0 ? STR_FB_GH_DEVICE_BODY :
                             s.type == 2 ? STR_FB_GH_DLGBODY_FULL : STR_FB_GH_DLGBODY);
    Txt(rt, b, s.fmt_gh_body.Get(), body,
        MakeRect(s.rc_gh_panel.left + 20.0f, s.rc_gh_panel.top + 50.0f,
                 s.rc_gh_panel.right - 20.0f, s.rc_gh_cancel.top - 10.0f),
        c.text, a * 0.85f, true);

    float ok_press = EaseOutCubic(ClampF(s.pr[FB_HIT_GH_OK], 0.0f, 1.0f));
    float ok_hv = EaseOutCubic(ClampF(s.dv[FB_HIT_GH_OK], 0.0f, 1.0f));
    D2D1_COLOR_F ok_fill = Brighten(c.accent, 0.05f * ok_hv);
    D2D1_RECT_F okr = s.rc_gh_ok;
    okr.left += 1.5f * ok_press; okr.right -= 1.5f * ok_press;
    okr.top += 1.0f * ok_press; okr.bottom -= 1.0f * ok_press;
    FillRR(rt, b, okr, 9.0f, WithA(ok_fill, a));
    Txt(rt, b, s.fmt_btn.Get(), Tr(STR_FB_OK), okr, HexColor(0xFFFFFF), a);

    float cn_press = EaseOutCubic(ClampF(s.pr[FB_HIT_GH_CANCEL], 0.0f, 1.0f));
    float cn_hv = EaseOutCubic(ClampF(s.dv[FB_HIT_GH_CANCEL], 0.0f, 1.0f));
    D2D1_RECT_F cnr = s.rc_gh_cancel;
    cnr.left += 1.5f * cn_press; cnr.right -= 1.5f * cn_press;
    cnr.top += 1.0f * cn_press; cnr.bottom -= 1.0f * cn_press;
    FillRR(rt, b, cnr, 9.0f, WithA(c.field, a));
    if (cn_hv > 0.01f) FillRR(rt, b, cnr, 9.0f, WithA(c.row_hover, a * cn_hv));
    StrokeRR(rt, b, MakeRect(cnr.left + 0.5f, cnr.top + 0.5f, cnr.right - 0.5f, cnr.bottom - 0.5f),
             8.5f, WithA(c.border, a), 1.0f);
    Txt(rt, b, s.fmt_btn.Get(), Tr(STR_FB_CANCEL), cnr, c.text, a);
}

static bool PushLayerOpacity(ID2D1RenderTarget *rt, ID2D1Layer *layer, float opacity) {
    if (!layer || opacity >= 0.999f) return false;
    D2D1_LAYER_PARAMETERS lp = {};
    lp.contentBounds = MakeRect(-10000.0f, -10000.0f, 10000.0f, 10000.0f);
    lp.opacity = ClampF(opacity, 0.0f, 1.0f);
    lp.layerOptions = D2D1_LAYER_OPTIONS_NONE;
    rt->PushLayer(lp, layer);
    return true;
}

/* During a page switch the native EDITs stay hidden. Paint their drafts in
 * the same back buffer, with the actual EDIT font and pixel margins. */
static void DrawMovingEdits(FeedbackState &s, HDC dc, const FbColors &c) {
    if (s.form_t >= 1.0f || s.type < 0 || s.sheet_open || s.gh_confirm_open || s.submitted) return;
    float scale = s.dpi / 96.0f;
    int saved = SaveDC(dc);
    SelectObject(dc, s.font_edit);
    SetBkMode(dc, TRANSPARENT);
    auto draw = [&](HWND edit, const D2D1_RECT_F &frame, float alpha) {
        if (!edit || alpha <= 0.001f) return;
        wchar_t text[1002] = {};
        GetWindowTextW(edit, text, _countof(text));
        if (!text[0]) return;
        bool multi = edit == s.desc;
        D2D1_RECT_F box = EditInner(s, frame, multi);
        LONG margin = static_cast<LONG>(roundf(12.0f * scale));
        RECT rect = { static_cast<LONG>(roundf(box.left * scale)) + margin,
                      static_cast<LONG>(roundf(box.top * scale)),
                      static_cast<LONG>(ceilf(box.right * scale)) - margin,
                      static_cast<LONG>(ceilf(box.bottom * scale)) };
        D2D1_COLOR_F color = LerpC(LerpC(c.bg, c.field, alpha), c.text, alpha);
        SetTextColor(dc, RGB(roundf(color.r * 255), roundf(color.g * 255), roundf(color.b * 255)));
        DrawTextW(dc, text, -1, &rect, DT_NOPREFIX | DT_EDITCONTROL |
                  (multi ? DT_WORDBREAK : DT_SINGLELINE));
    };
    float dev = ClampF(2.0f * s.device_t - 1.0f, 0, 1);
    draw(s.brand, s.rc_brand, dev);
    draw(s.model, s.rc_model, dev);
    draw(s.title, s.rc_title, ClampF(1.0f - 2.0f * s.device_t, 0, 1));
    if (!DeviceOnGithub(s)) draw(s.desc, s.rc_desc, s.form_t * (2.0f - s.form_t));
    if (s.contact_t > 0.5f) draw(s.contact, s.rc_contact, 2.0f * s.contact_t - 1.0f);
    RestoreDC(dc, saved);
}

static void RenderFeedbackToDC(FeedbackState &s, HDC target_dc) {
    if (!target_dc || !s.hwnd || !EnsureResources(s)) return;
    LayoutFeedback(s);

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

    FbColors c = Colors(s);
    ID2D1DCRenderTarget *rt = s.rt.Get();
    if (SUCCEEDED(rt->BindDC(mem_dc, &crc))) {
        rt->BeginDraw();
        rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        ApplyCrispTextRenderingParams(s.dwrite.Get(), rt);
        rt->Clear(c.bg);

        ComPtr<ID2D1SolidColorBrush> brush;
        rt->CreateSolidColorBrush(c.text, brush.Put());
        if (brush) {
            uint64_t now = GetTickCount64();
            float intro_a = ClampF(static_cast<float>(now - s.intro_start_ms) / 220.0f, 0.0f, 1.0f);
            if (!s.layer) rt->CreateLayer(s.layer.Put());

            if (s.success_t < 0.995f) {
                bool pushed = PushLayerOpacity(rt, s.layer.Get(), intro_a * (1.0f - s.success_t));
                SetYOffset(rt, -8.0f * s.success_t);
                DrawForm(s, rt, brush.Get(), c);
                SetYOffset(rt, 0.0f);
                if (pushed) rt->PopLayer();
            }
            if (s.submitted || s.success_t > 0.005f) {
                bool pushed = PushLayerOpacity(rt, s.layer.Get(), s.success_t);
                SetYOffset(rt, 8.0f * (1.0f - s.success_t));
                DrawSuccess(s, rt, brush.Get(), c);
                SetYOffset(rt, 0.0f);
                if (pushed) rt->PopLayer();
            }
            DrawSheet(s, rt, brush.Get(), c);
            DrawGhConfirm(s, rt, brush.Get(), c);
        }

        HRESULT hr = rt->EndDraw();
        if (hr == D2DERR_RECREATE_TARGET) {
            s.rt.Reset();
            s.layer.Reset();
        }
    }

    DrawMovingEdits(s, mem_dc, c);
    BitBlt(target_dc, 0, 0, pw, ph, mem_dc, 0, 0, SRCCOPY);
    SelectObject(mem_dc, old_bmp);
    DeleteObject(bmp);
    DeleteDC(mem_dc);
}

static int HitTest(const FeedbackState &s, float x, float y) {
    if (s.gh_confirm_open) {
        if (PtIn(s.rc_gh_ok, x, y)) return FB_HIT_GH_OK;
        if (PtIn(s.rc_gh_cancel, x, y)) return FB_HIT_GH_CANCEL;
        if (PtIn(s.rc_gh_panel, x, y)) return FB_HIT_NONE;
        return FB_HIT_GH_BACKDROP;
    }
    if (s.submitted || s.success_t > 0.5f) {
        if (PtIn(s.rc_ticket_copy, x, y) || PtIn(s.rc_ticket, x, y)) return FB_HIT_TICKET_COPY;
        if (PtIn(s.rc_done, x, y)) return FB_HIT_DONE;
        return FB_HIT_NONE;
    }
    if (s.sheet_open) {
        if (s.sheet_page > 0 && PtIn(s.rc_sheet_prev, x, y)) return FB_HIT_SHEET_PREV;
        if (s.sheet_page + 1 < s.SheetPages() && PtIn(s.rc_sheet_next, x, y)) return FB_HIT_SHEET_NEXT;
        if (PtIn(s.rc_sheet_copy, x, y)) return FB_HIT_SHEET_COPY;
        if (PtIn(s.rc_sheet_close, x, y)) return FB_HIT_SHEET_CLOSE;
        if (s.sheet_edit_shown && PtIn(s.rc_sheet_scroll, x, y)) return FB_HIT_SHEET_SCROLL;
        if (PtIn(s.rc_sheet, x, y)) return FB_HIT_NONE;
        return FB_HIT_SHEET_BACKDROP;
    }
    if (s.sending) return FB_HIT_NONE;

    if (PtIn(s.rc_close, x, y)) return FB_HIT_CLOSE;
    if (s.direct_available) {
        if (PtIn(s.rc_seg_btn[0], x, y)) return FB_HIT_SEG_GITHUB;
        if (PtIn(s.rc_seg_btn[1], x, y)) return FB_HIT_SEG_DIRECT;
    }
    for (int i = 0; i < 3; ++i) {
        if (PtIn(s.rc_type_chip[i], x, y)) return FB_HIT_TYPE_0 + i;
    }
    if (s.type >= 0) {
        if (s.type != 2 && s.device_t > 0.98f) {
            if (PtIn(s.rc_brand, x, y)) return FB_HIT_BRAND;
            if (PtIn(s.rc_model, x, y)) return FB_HIT_MODEL;
            for (int i = 0; i < 3; ++i) {
                if (ShowConnection(s) && PtIn(s.rc_conn_chip[i], x, y)) return FB_HIT_CONN_0 + i;
            }
        }
        if (s.type == 2 && s.device_t < 0.02f && PtIn(s.rc_title, x, y)) return FB_HIT_TITLE;
        if (!DeviceOnGithub(s) && PtIn(s.rc_desc, x, y)) return FB_HIT_DESC;
        if (s.type != 2 && s.content_ok && s.diag_t > 0.5f) {
            if (PtIn(s.rc_confirm, x, y)) return FB_HIT_CONFIRM;
            if (PtIn(s.rc_diag, x, y)) return FB_HIT_DIAG;
            if (s.diag_state == FB_DIAG_SUCCESS && PtIn(s.rc_diag_view, x, y)) return FB_HIT_DIAG_VIEW;
        }
        if (s.route == 1 && s.contact_t > 0.5f && PtIn(s.rc_contact, x, y)) return FB_HIT_CONTACT;
    }
    if (!s.send_error && s.gh_toast_kind == 1 && s.toast_t > 0.5f && PtIn(s.rc_toast_copy, x, y)) {
        return FB_HIT_TOAST_COPY;
    }
    if (s.send_error && s.err_t > 0.5f && PtIn(s.rc_err_action, x, y)) return FB_HIT_ERR_ACTION;
    if (PtIn(s.rc_submit, x, y)) return FB_HIT_SUBMIT;
    return FB_HIT_NONE;
}

static void SaveDraft(FeedbackState &s) {
    g_draft.has = true;
    GetEditText(s.brand, g_draft.brand, 48);
    GetEditText(s.model, g_draft.model, 64);
    GetEditText(s.title, g_draft.title, _countof(g_draft.title));
    GetEditText(s.desc, s.type == 2 ? g_draft.idea : g_draft.desc, 1001);
    GetEditText(s.contact, g_draft.contact, 64);
    g_draft.type = s.type;
    g_draft.conn = s.conn;
    g_draft.route = s.route;
}

static void ClearDraft(FeedbackState &s) {
    g_draft = FbDraft{};
    s.clearing = true;
    if (s.brand) SetWindowTextW(s.brand, L"");
    if (s.model) SetWindowTextW(s.model, L"");
    if (s.title) SetWindowTextW(s.title, L"");
    if (s.desc) SetWindowTextW(s.desc, L"");
    if (s.contact) SetWindowTextW(s.contact, L"");
    s.clearing = false;
}

static void CloseFeedback(FeedbackState &s, bool force) {
    if (!s.hwnd) return;
    if (s.sending && !force) return;
    if (!s.submitted && !force) SaveDraft(s);
    if (!force) FadePopup(s.hwnd, false);
    DestroyWindow(s.hwnd);
}

static void ShakeFirstIncomplete(FeedbackState &s) {
    uint64_t now = GetTickCount64();
    auto shake = [&](int hit) {
        s.shake_hit = hit;
        s.shake_start_ms = now;
    };
    FbForm f;
    ReadForm(s, f);
    if (s.type < 0) {
        shake(FB_HIT_TYPE_0);
        s.focused_hit = FB_HIT_TYPE_0;
        SetFocus(s.hwnd);
    } else if (s.type != 2 && !HasNonSpace(f.brand)) {
        shake(FB_HIT_BRAND);
        s.focused_hit = FB_HIT_NONE;
        SetFocus(s.brand);
    } else if (s.type != 2 && !HasNonSpace(f.model)) {
        shake(FB_HIT_MODEL);
        SetFocus(s.model);
    } else if (s.type == 2 && !HasNonSpace(f.title)) {
        shake(FB_HIT_TITLE);
        SetFocus(s.title);
    } else if (ShowConnection(s) && s.conn < 0) {
        shake(FB_HIT_CONN_0);
        s.focused_hit = FB_HIT_CONN_0;
        SetFocus(s.hwnd);
    } else if ((s.type == 1 || s.type == 2) && !s.content_ok) {
        shake(FB_HIT_DESC);
        SetFocus(s.desc);
    } else if (s.type != 2 && !s.confirm) {
        shake(FB_HIT_CONFIRM);
        s.focused_hit = FB_HIT_CONFIRM;
        SetFocus(s.hwnd);
    } else if (s.type != 2 && s.diag_state != FB_DIAG_SUCCESS) {
        shake(FB_HIT_DIAG);
        s.focused_hit = FB_HIT_DIAG;
        SetFocus(s.hwnd);
    }
    StartAnim(s);
}

static void StartDiagnostic(FeedbackState &s) {
    if (s.diag_state == FB_DIAG_RUNNING) return;
    if (!s.confirm) {
        s.shake_hit = FB_HIT_CONFIRM;
        s.shake_start_ms = GetTickCount64();
        StartAnim(s);
        return;
    }
    if (!s.content_ok) {
        ShakeFirstIncomplete(s);
        return;
    }
    octans_diag_request_t req = {};
    req.struct_size = sizeof(req);
    GetEditText(s.brand, req.brand_hint, 48);
    GetEditText(s.model, req.model_hint, 64);
    req.conn_hint = static_cast<uint8_t>(ShowConnection(s) && s.conn >= 0 ? s.conn + 1 : 0);
    req.kind = static_cast<uint8_t>(s.type == 1 ? 1 : 0);

    s.diag_request = req;
    s.diag_state = FB_DIAG_RUNNING;
    s.step3_ok = false;
    if (!OpenDiagnostics(s.hwnd, req, FeedbackOnDiagnosticsReady))
        FeedbackOnDiagnosticsReady(-1, nullptr, 0);
    StartAnim(s);
}

static void ClearGithubConfirmation(FeedbackState &s) {
    bool was_open = s.gh_confirm_open;
    s.gh_url_ready = false;
    s.gh_url_status = -1;
    s.gh_url[0] = '\0';
    s.gh_confirm_open = false;
    s.gh_confirm_t = 0.0f;
    if (was_open) {
        LayoutFeedback(s);
        ApplyEditRects(s);
        StartAnim(s);
        Repaint(s);
    }
}

static void TrySubmit(FeedbackState &s) {
    if (s.sending || s.submitted || s.gh_confirm_open || s.sheet_open) return;
    if (!CanSubmit(s)) {
        ShakeFirstIncomplete(s);
        return;
    }
    FbForm f;
    ReadForm(s, f);
    if (s.route == 1 && s.direct_available) {
        if (FeedbackRateLimitedNow()) {
            s.send_error = FB_SEND_RATE;
            StartAnim(s);
            return;
        }
        s.send_error = 0;
        s.sending = true;
        if (!FeedbackStartSend(s.hwnd, f, s.report, s.report_len)) {
            s.sending = false;
            s.send_error = FB_SEND_NET;
        }
        StartAnim(s);
        return;
    }
    s.gh_toast_kind = 0;
    s.toast_until = 0;
    s.gh_url_ready = FeedbackBuildGithubUrl(f, s.gh_url, sizeof(s.gh_url), &s.gh_url_status);
    if (!s.gh_url_ready) {
        s.send_error = s.gh_url_status == -2 ? FB_SEND_TEXT_TOO_LONG : FB_SEND_GITHUB_URL;
        ClearGithubConfirmation(s);
        SetFocus(DeviceOnGithub(s) ? s.model : s.desc);
        StartAnim(s);
        return;
    }
    s.gh_confirm_open = true;
    s.send_error = 0;
    SetFocus(s.hwnd);
    ApplyEditRects(s);
    StartAnim(s);
}

static void ConfirmGithubOpen(FeedbackState &s) {
    if (!s.gh_confirm_open || !s.gh_url_ready) return;
    s.gh_url_ready = false;
    bool needs_diagnostics = s.type != 2;
    if (needs_diagnostics && !FeedbackCopyUtf8(s.hwnd, s.report)) {
        s.send_error = FB_SEND_CLIPBOARD;
    } else if (!FeedbackOpenGithub(s.gh_url)) {
        s.send_error = FB_SEND_BROWSER;
    } else {
        s.send_error = 0;
        s.gh_toast_kind = needs_diagnostics ? 1 : 2;
        s.toast_until = GetTickCount64() + (needs_diagnostics ? 12000u : 4000u);
    }
    ClearGithubConfirmation(s);
}

// Limit only the native EDIT's wrapping work. Copy and submission use the entire UTF-8 report.
static void ShowSheetPage(FeedbackState &s, int page) {
    if (!s.sheet || page < 0 || page >= s.SheetPages()) return;
    if (SetDiagnosticPage(s.sheet, s.report, s.report_len, page)) s.sheet_page = page;
    else SetWindowTextW(s.sheet, Tr(STR_FB_DIAG_FAIL));
    Repaint(s);
}

static void OpenSheet(FeedbackState &s) {
    if (!s.sheet || s.sheet_open || s.gh_confirm_open || s.submitted) return;
    ShowWindow(s.sheet, SW_HIDE);
    s.sheet_edit_shown = false;
    int width = MulDiv(int(s.rc_sheet_edit.right - s.rc_sheet_edit.left - 14), s.dpi, 96);
    SetWindowPos(s.sheet, nullptr, 0, 0, width, 100, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    ShowSheetPage(s, 0);
    s.sheet_open = true;
    s.sheet_t = 0.0f;
    s.sheet_target = 1.0f;
    SetFocus(s.hwnd);
    LayoutFeedback(s);
    ApplyEditRects(s);
    StartAnim(s);
}

static void CloseSheet(FeedbackState &s) {
    bool was_open = s.sheet_open;
    if (s.sheet) {
        if (GetFocus() == s.sheet) SetFocus(s.hwnd);
        ShowWindow(s.sheet, SW_HIDE);
        SetWindowTextW(s.sheet, L"");
    }
    s.sheet_open = false;
    s.sheet_edit_shown = false;
    s.sheet_t = 0.0f;
    s.sheet_target = 0.0f;
    s.sheet_scroll_drag = 0;
    s.sheet_scroll_drag_y = 0;
    s.sheet_scroll_start_line = 0;
    s.copied_until = 0;
    if (was_open) {
        s.pressed_hit = FB_HIT_NONE;
        s.hover_hit = FB_HIT_NONE;
        if (GetCapture() == s.hwnd) ReleaseCapture();
    }
    LayoutFeedback(s);
    ApplyEditRects(s);
    StartAnim(s);
    Repaint(s);
}

static void FocusTarget(FeedbackState &s, int target) {
    switch (target) {
        case 0:
            s.focused_hit = FB_HIT_TYPE_0 + (s.type >= 0 ? s.type : 0);
            s.focused_edit = 0;
            if (s.hwnd) SetFocus(s.hwnd);
            break;
        case 1:
            s.focused_hit = FB_HIT_NONE;
            s.focused_edit = s.type == 2 ? 6 : 1;
            SetFocus(s.type == 2 ? s.title : s.brand);
            break;
        case 2:
            s.focused_hit = FB_HIT_NONE;
            s.focused_edit = 2;
            if (s.model) SetFocus(s.model);
            break;
        case 3:
            s.focused_hit = FB_HIT_CONN_0 + (s.conn >= 0 ? s.conn : 0);
            s.focused_edit = 0;
            if (s.hwnd) SetFocus(s.hwnd);
            break;
        case 4:
            s.focused_hit = FB_HIT_NONE;
            s.focused_edit = 3;
            if (s.desc) SetFocus(s.desc);
            break;
        case 5:
            s.focused_hit = FB_HIT_CONFIRM;
            s.focused_edit = 0;
            if (s.hwnd) SetFocus(s.hwnd);
            break;
        case 6:
            s.focused_hit = FB_HIT_DIAG;
            s.focused_edit = 0;
            if (s.hwnd) SetFocus(s.hwnd);
            break;
        case 7:
            s.focused_hit = FB_HIT_NONE;
            s.focused_edit = 4;
            if (s.contact) SetFocus(s.contact);
            break;
        default:
            s.focused_hit = FB_HIT_SUBMIT;
            s.focused_edit = 0;
            if (s.hwnd) SetFocus(s.hwnd);
            break;
    }
    StartAnim(s);
}

static int CurrentFocusIndex(const FeedbackState &s) {
    if (s.focused_edit == 1 || s.focused_edit == 6) return 1;
    if (s.focused_edit == 2) return 2;
    if (s.focused_edit == 3) return 4;
    if (s.focused_edit == 4) return 7;
    if (s.focused_hit >= FB_HIT_TYPE_0 && s.focused_hit <= FB_HIT_TYPE_2) return 0;
    if (s.focused_hit >= FB_HIT_CONN_0 && s.focused_hit <= FB_HIT_CONN_2) return 3;
    if (s.focused_hit == FB_HIT_CONFIRM) return 5;
    if (s.focused_hit == FB_HIT_DIAG) return 6;
    if (s.focused_hit == FB_HIT_SUBMIT) return 8;
    return -1;
}

static void MoveFocus(FeedbackState &s, bool backward) {
    static const int order[] = { 0, 1, 2, 3, 4, 5, 6, 7, 8 };
    bool allowed[9] = {};
    allowed[0] = true;
    allowed[1] = s.type >= 0;
    allowed[2] = s.type >= 0 && s.type != 2;
    allowed[3] = s.type >= 0 && ShowConnection(s);
    allowed[4] = s.type >= 0 && !DeviceOnGithub(s);
    allowed[5] = allowed[6] = (s.type >= 0 && s.type != 2 && s.content_ok);
    allowed[7] = (s.route == 1 && s.direct_available);
    allowed[8] = true;
    int cur = CurrentFocusIndex(s);
    int pos = 0;
    for (int i = 0; i < 9; ++i) if (order[i] == cur) { pos = i; break; }
    for (int step = 1; step <= 9; ++step) {
        int p = backward ? (pos - step + 9 * 2) % 9 : (pos + step) % 9;
        if (allowed[order[p]]) {
            FocusTarget(s, order[p]);
            return;
        }
    }
}

static void RefreshFormLayout(FeedbackState &s) {
    s.start_device = s.device_t;
    s.start_short = s.short_t;
    s.form_t = 0.0f;
    RefreshValidation(s);
    LayoutFeedback(s);
    ApplyEditRects(s);
    StartAnim(s);
}

static void OnClick(FeedbackState &s, int hit) {
    uint64_t now = GetTickCount64();
    switch (hit) {
        case FB_HIT_CLOSE:
            if (!s.sending) CloseFeedback(s, false);
            break;
        case FB_HIT_SEG_GITHUB:
            if (s.route != 0) {
                s.route = 0;
                s.send_error = 0;
                s.toast_until = 0;
                s.gh_toast_kind = 0;
                SetFocus(s.hwnd);
                s.focused_edit = 0;
                s.focused_hit = FB_HIT_NONE;
                SaveDraft(s);
                RefreshFormLayout(s);
            }
            break;
        case FB_HIT_SEG_DIRECT:
            if (s.direct_available && s.route != 1) {
                s.route = 1;
                s.send_error = 0;
                s.toast_until = 0;
                s.gh_toast_kind = 0;
                SetFocus(s.hwnd);
                s.focused_edit = 0;
                s.focused_hit = FB_HIT_NONE;
                SaveDraft(s);
                RefreshFormLayout(s);
            }
            break;
        case FB_HIT_TYPE_0:
        case FB_HIT_TYPE_1:
        case FB_HIT_TYPE_2: {
            if (s.type == hit - FB_HIT_TYPE_0) break;
            bool was_idea = s.type == 2;
            SaveDraft(s);
            s.type = hit - FB_HIT_TYPE_0;
            s.focused_hit = hit;
            s.focused_edit = 0;
            SetFocus(s.hwnd);
            if (was_idea != (s.type == 2)) {
                s.clearing = true;
                SetWindowTextW(s.desc, s.type == 2 ? g_draft.idea : g_draft.desc);
                s.clearing = false;
            }
            s.send_error = 0;
            s.gh_toast_kind = 0;
            s.toast_until = 0;
            SaveDraft(s);
            RefreshFormLayout(s);
            break;
        }
        case FB_HIT_BRAND:
            SetFocus(s.brand);
            break;
        case FB_HIT_MODEL:
            SetFocus(s.model);
            break;
        case FB_HIT_CONN_0:
        case FB_HIT_CONN_1:
        case FB_HIT_CONN_2:
            s.conn = hit - FB_HIT_CONN_0;
            s.focused_hit = hit;
            s.focused_edit = 0;
            SetFocus(s.hwnd);
            SaveDraft(s);
            RefreshValidation(s);
            StartAnim(s);
            break;
        case FB_HIT_TITLE:
            SetFocus(s.title);
            break;
        case FB_HIT_DESC:
            SetFocus(s.desc);
            break;
        case FB_HIT_CONTACT:
            SetFocus(s.contact);
            break;
        case FB_HIT_CONFIRM:
            s.confirm = !s.confirm;
            if (!s.confirm && s.diag_state != FB_DIAG_RUNNING) ClearReport(s);
            s.focused_hit = FB_HIT_CONFIRM;
            s.focused_edit = 0;
            SetFocus(s.hwnd);
            RefreshValidation(s);
            StartAnim(s);
            break;
        case FB_HIT_DIAG:
            if (!s.confirm) {
                s.shake_hit = FB_HIT_CONFIRM;
                s.shake_start_ms = now;
                StartAnim(s);
            } else {
                StartDiagnostic(s);
            }
            break;
        case FB_HIT_DIAG_VIEW:
            if (s.diag_state == FB_DIAG_SUCCESS) OpenSheet(s);
            break;
        case FB_HIT_TOAST_COPY:
            if (FeedbackCopyUtf8(s.hwnd, s.report)) {
                s.toast_until = now + 12000;
                StartAnim(s);
            }
            break;
        case FB_HIT_ERR_ACTION:
            if (s.send_error == FB_SEND_OFF || s.send_error == FB_SEND_CRED ||
                s.send_error == FB_SEND_RATE) {
                s.route = 0;
                s.send_error = 0;
                SaveDraft(s);
                RefreshFormLayout(s);
            } else if (s.send_error == FB_SEND_TEXT_TOO_LONG || s.send_error == FB_SEND_GITHUB_URL) {
                s.send_error = 0;
                SetFocus(DeviceOnGithub(s) ? s.model : s.desc);
            } else {
                s.send_error = 0;
                TrySubmit(s);
            }
            StartAnim(s);
            break;
        case FB_HIT_SUBMIT:
            TrySubmit(s);
            break;
        case FB_HIT_DONE:
            CloseFeedback(s, false);
            break;
        case FB_HIT_TICKET_COPY:
            if (s.ticket[0]) {
                wchar_t t[24] = {};
                MultiByteToWideChar(CP_UTF8, 0, s.ticket, -1, t, 24);
                if (FeedbackCopyText(s.hwnd, t)) {
                    s.ticket_copied_until = now + 1200;
                    StartAnim(s);
                }
            }
            break;
        case FB_HIT_SHEET_PREV:
        case FB_HIT_SHEET_NEXT:
            ShowSheetPage(s, s.sheet_page + (hit == FB_HIT_SHEET_NEXT ? 1 : -1));
            break;
        case FB_HIT_SHEET_COPY:
            if (FeedbackCopyUtf8(s.hwnd, s.report)) {
                s.copied_until = now + 1200;
                StartAnim(s);
            }
            break;
        case FB_HIT_GH_OK:
            ConfirmGithubOpen(s);
            break;
        case FB_HIT_GH_CANCEL:
        case FB_HIT_GH_BACKDROP:
            ClearGithubConfirmation(s);
            break;
        case FB_HIT_SHEET_CLOSE:
        case FB_HIT_SHEET_BACKDROP:
            CloseSheet(s);
            break;
        default:
            break;
    }
}

static void CreateEditFonts(FeedbackState &s) {
    if (s.font_edit) DeleteObject(s.font_edit);
    if (s.font_sheet) DeleteObject(s.font_sheet);
    int sc = static_cast<int>(roundf(12.6f * static_cast<float>(s.dpi) / 96.0f));
    s.font_edit = CreateFontW(-sc, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                              DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                              CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_ROMAN,
                              GetEditControlFontFamilyForText(L"中"));
    int sc2 = static_cast<int>(roundf(13.0f * static_cast<float>(s.dpi) / 96.0f));
    s.font_sheet = CreateFontW(-sc2, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                               DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                               CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, L"Consolas");
    HWND edits[] = { s.brand, s.model, s.title, s.desc, s.contact };
    for (size_t i = 0; i < _countof(edits); ++i) {
        if (!edits[i]) continue;
        SendMessageW(edits[i], WM_SETFONT, reinterpret_cast<WPARAM>(s.font_edit), TRUE);
        int margin = static_cast<int>(roundf(12.0f * s.dpi / 96.0f));
        SendMessageW(edits[i], EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(margin, margin));
    }
    if (s.sheet && s.font_sheet) SendMessageW(s.sheet, WM_SETFONT,
                                              reinterpret_cast<WPARAM>(s.font_sheet), TRUE);
}

static void RebuildBrushes(FeedbackState &s) {
    if (s.edit_brush) DeleteObject(s.edit_brush);
    if (s.sheet_brush) DeleteObject(s.sheet_brush);
    bool dark = GetState().is_dark;
    s.edit_brush = CreateSolidBrush(dark ? RGB(42, 42, 47) : RGB(255, 255, 255));
    s.sheet_brush = CreateSolidBrush(dark ? RGB(36, 36, 41) : RGB(250, 250, 252));
    HWND children[] = { s.brand, s.model, s.title, s.desc, s.contact, s.sheet };
    for (size_t i = 0; i < _countof(children); ++i) {
        if (children[i]) InvalidateRect(children[i], nullptr, TRUE);
    }
    if (s.hwnd) InvalidateRect(s.hwnd, nullptr, FALSE);
}

static LRESULT CALLBACK FbEditProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto old = reinterpret_cast<WNDPROC>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    FeedbackState &s = g_fb;
    if (hwnd == s.desc && msg == WM_MOUSEWHEEL) {
        int notches = GET_WHEEL_DELTA_WPARAM(wp) / WHEEL_DELTA;
        if (notches == 0) notches = GET_WHEEL_DELTA_WPARAM(wp) > 0 ? 1 : -1;
        SendMessageW(hwnd, EM_LINESCROLL, 0, -notches * 3);
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    if (msg == WM_MOUSEMOVE || msg == WM_SETCURSOR) {
        /* The parent cannot see movement over child EDITs; mirror the
         * position so hover/cursor stay correct inside the fields. */
        POINT pt = {};
        GetCursorPos(&pt);
        if (s.hwnd && ScreenToClient(s.hwnd, &pt)) {
            s.mouse_x = pt.x;
            s.mouse_y = pt.y;
        }
        if (msg == WM_SETCURSOR) {
            SetCursor(LoadCursorW(nullptr, IDC_IBEAM));
            return TRUE;
        }
        if (s.mouse_x >= 0) {
            float esc = static_cast<float>(s.dpi) / 96.0f;
            float x = static_cast<float>(s.mouse_x) / esc;
            float y = static_cast<float>(s.mouse_y) / esc;
            int hz = HitTest(s, x, y);
            if (hz != s.hover_hit) {
                s.hover_hit = hz;
                StartAnim(s);
            }
        }
        return old ? CallWindowProcW(old, hwnd, msg, wp, lp) : DefWindowProcW(hwnd, msg, wp, lp);
    }
    if (msg == WM_KEYDOWN) {
        if (s.gh_confirm_open) {
            if (wp == VK_RETURN) ConfirmGithubOpen(s);
            else if (wp == VK_ESCAPE) ClearGithubConfirmation(s);
            return 0;
        }
        bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        if (wp == VK_TAB) {
            s.keyboard_nav = true;
            MoveFocus(s, (GetKeyState(VK_SHIFT) & 0x8000) != 0);
            return 0;
        }
        if (wp == VK_ESCAPE) {
            if (s.sheet_open) {
                CloseSheet(s);
            } else if (!s.sending) {
                CloseFeedback(s, false);
            }
            return 0;
        }
        if (wp == VK_RETURN) {
            if (ctrl) {
                TrySubmit(s);
                return 0;
            }
            if (GetDlgCtrlID(hwnd) != IDC_FB_DESC) {
                MoveFocus(s, false);
                return 0;
            }
        }
    }
    if (msg == WM_CHAR && (wp == L'\r' || wp == 27)) {
        if (wp == 27 || GetDlgCtrlID(hwnd) != IDC_FB_DESC ||
            (GetKeyState(VK_CONTROL) & 0x8000) != 0) {
            return 0;
        }
    }
    return old ? CallWindowProcW(old, hwnd, msg, wp, lp) : DefWindowProcW(hwnd, msg, wp, lp);
}

static LRESULT CALLBACK FbSheetProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto old = reinterpret_cast<WNDPROC>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    FeedbackState &s = g_fb;
    if (msg == WM_KEYDOWN && wp == VK_ESCAPE) {
        CloseSheet(s);
        return 0;
    }
    if (msg == WM_CHAR && wp == 27) {
        return 0;
    }
    if (msg == WM_MOUSEWHEEL) {
        int delta = GET_WHEEL_DELTA_WPARAM(wp);
        int lines = -delta / WHEEL_DELTA * 3;
        if (lines == 0) lines = (delta > 0) ? -1 : 1;
        SendMessageW(hwnd, EM_LINESCROLL, 0, lines);
        InvalidateRect(s.hwnd, nullptr, FALSE);
        return 0;
    }
    if (msg == WM_VSCROLL || msg == WM_KEYDOWN) {
        LRESULT r = old ? CallWindowProcW(old, hwnd, msg, wp, lp) : DefWindowProcW(hwnd, msg, wp, lp);
        if (msg == WM_VSCROLL || wp == VK_UP || wp == VK_DOWN || wp == VK_PRIOR ||
            wp == VK_NEXT || wp == VK_HOME || wp == VK_END) {
            InvalidateRect(s.hwnd, nullptr, FALSE);
        }
        return r;
    }
    return old ? CallWindowProcW(old, hwnd, msg, wp, lp) : DefWindowProcW(hwnd, msg, wp, lp);
}

static int SheetVisibleLines(const FeedbackState &s) {
    int h = static_cast<int>(s.rc_sheet_edit.bottom - s.rc_sheet_edit.top) - 8;
    if (h < 16) return 1;
    return h / 16;
}

static LRESULT CALLBACK FeedbackProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    FeedbackState &s = g_fb;
    switch (msg) {
        case WM_NCCREATE: {
            auto *cs = reinterpret_cast<CREATESTRUCTW *>(lp);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
            return DefWindowProcW(hwnd, msg, wp, lp);
        }
        case WM_CREATE: {
            if (!s.hwnd) s.hwnd = hwnd;
            HINSTANCE hinst = GetModuleHandleW(nullptr);
            HICON icon = LoadIconW(hinst, MAKEINTRESOURCEW(101));
            if (!icon) icon = LoadIconW(nullptr, IDI_APPLICATION);
            if (icon) {
                SendMessageW(hwnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(icon));
                SendMessageW(hwnd, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(icon));
            }
            BOOL dark_val = GetState().is_dark ? TRUE : FALSE;
            DwmSetWindowAttribute(hwnd, 20, &dark_val, sizeof(dark_val));
            DWORD corner = 2;
            DwmSetWindowAttribute(hwnd, 33, &corner, sizeof(corner));
            CreateEditFonts(s);
            RebuildBrushes(s);

            auto mk_edit = [&](const wchar_t *text, DWORD style, int id) {
                HWND e = CreateWindowExW(0, L"EDIT", text,
                                         WS_CHILD | WS_VISIBLE | WS_TABSTOP | style,
                                         0, 0, 10, 10, hwnd,
                                         reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                                         hinst, nullptr);
                if (e) {
                    SendMessageW(e, WM_SETFONT, reinterpret_cast<WPARAM>(s.font_edit), TRUE);
                    int margin = static_cast<int>(roundf(12.0f * static_cast<float>(s.dpi) / 96.0f));
                    SendMessageW(e, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN,
                                 MAKELPARAM(margin, margin));
                    WNDPROC old = reinterpret_cast<WNDPROC>(
                        SetWindowLongPtrW(e, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(FbEditProc)));
                    SetWindowLongPtrW(e, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(old));
                }
                return e;
            };
            /* EDIT creation can send EN_CHANGE before the other draft fields exist. */
            s.clearing = true;
            s.brand = mk_edit(g_draft.has ? g_draft.brand : L"", ES_AUTOHSCROLL, IDC_FB_BRAND);
            s.model = mk_edit(g_draft.has ? g_draft.model : L"", ES_AUTOHSCROLL, IDC_FB_MODEL);
            s.title = mk_edit(g_draft.has ? g_draft.title : L"", ES_AUTOHSCROLL, IDC_FB_TITLE);
            s.desc = mk_edit(g_draft.has ? (s.type == 2 ? g_draft.idea : g_draft.desc) : L"",
                             ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN, IDC_FB_DESC);
            s.contact = mk_edit(g_draft.has ? g_draft.contact : L"", ES_AUTOHSCROLL, IDC_FB_CONTACT);
            s.clearing = false;
            SendMessageW(s.brand, EM_SETLIMITTEXT, 47, 0);
            SendMessageW(s.model, EM_SETLIMITTEXT, 63, 0);
            SendMessageW(s.title, EM_SETLIMITTEXT, _countof(g_draft.title) - 1, 0);
            SendMessageW(s.desc, EM_SETLIMITTEXT, 1000, 0);
            SendMessageW(s.contact, EM_SETLIMITTEXT, 63, 0);

            s.sheet = CreateWindowExW(0, L"EDIT", L"",
                                      WS_CHILD | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL,
                                      0, 0, 10, 10, hwnd,
                                      reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_FB_SHEET)),
                                      hinst, nullptr);
            if (s.sheet) {
                SendMessageW(s.sheet, EM_SETLIMITTEXT, 2 * (SheetPageBytes + 512), 0);
                SendMessageW(s.sheet, WM_SETFONT, reinterpret_cast<WPARAM>(s.font_sheet), TRUE);
                SendMessageW(s.sheet, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(8, 8));
                WNDPROC old_sheet = reinterpret_cast<WNDPROC>(
                    SetWindowLongPtrW(s.sheet, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(FbSheetProc)));
                SetWindowLongPtrW(s.sheet, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(old_sheet));
            }
            return 0;
        }
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORSTATIC: {
            HDC hdc = reinterpret_cast<HDC>(wp);
            HWND child = reinterpret_cast<HWND>(lp);
            if (child != s.brand && child != s.model && child != s.title && child != s.desc &&
                child != s.contact && child != s.sheet) {
                break;
            }
            bool is_sheet = (child == s.sheet);
            SetBkColor(hdc, GetState().is_dark ? (is_sheet ? RGB(36, 36, 41) : RGB(42, 42, 47))
                                               : (is_sheet ? RGB(250, 250, 252) : RGB(255, 255, 255)));
            SetTextColor(hdc, GetState().is_dark ? RGB(245, 245, 247) : RGB(29, 29, 31));
            return reinterpret_cast<LRESULT>(is_sheet ? s.sheet_brush : s.edit_brush);
        }
        case WM_COMMAND: {
            int id = LOWORD(wp);
            int code = HIWORD(wp);
            if (code == EN_CHANGE) {
                if (id != IDC_FB_SHEET && !s.clearing) {
                    if (s.send_error == FB_SEND_TEXT_TOO_LONG || s.send_error == FB_SEND_GITHUB_URL) {
                        s.send_error = 0;
                    }
                    SaveDraft(s);
                    RefreshValidation(s);
                    StartAnim(s);
                }
                UpdatePlaceholders(s);
            } else if (code == EN_SETFOCUS) {
                if (id == IDC_FB_BRAND) s.focused_edit = 1;
                else if (id == IDC_FB_MODEL) s.focused_edit = 2;
                else if (id == IDC_FB_TITLE) s.focused_edit = 6;
                else if (id == IDC_FB_DESC) s.focused_edit = 3;
                else if (id == IDC_FB_CONTACT) s.focused_edit = 4;
                else if (id == IDC_FB_SHEET) s.focused_edit = 5;
                s.focused_hit = FB_HIT_NONE;
                InvalidateRect(reinterpret_cast<HWND>(lp), nullptr, TRUE);
                UpdatePlaceholders(s);
                StartAnim(s);
            } else if (code == EN_KILLFOCUS) {
                InvalidateRect(reinterpret_cast<HWND>(lp), nullptr, TRUE);
                UpdatePlaceholders(s);
                if ((id == IDC_FB_BRAND && s.focused_edit == 1) ||
                    (id == IDC_FB_MODEL && s.focused_edit == 2) ||
                    (id == IDC_FB_TITLE && s.focused_edit == 6) ||
                    (id == IDC_FB_DESC && s.focused_edit == 3) ||
                    (id == IDC_FB_CONTACT && s.focused_edit == 4) ||
                    (id == IDC_FB_SHEET && s.focused_edit == 5)) {
                    s.focused_edit = 0;
                    StartAnim(s);
                }
            }
            return 0;
        }
        case WM_TIMER:
            if (wp == TIMER_FB_ANIM) {
                StepAnim(s);
                return 0;
            }
            break;
        case WM_MOUSEWHEEL: {
            if (s.gh_confirm_open || s.submitted) return 0;
            POINT pt = { static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp)) };
            if (ScreenToClient(hwnd, &pt)) {
                float scale = static_cast<float>(s.dpi) / 96.0f;
                if (s.sheet_open) {
                    if (s.sheet_edit_shown && PtIn(s.rc_sheet_edit, pt.x / scale, pt.y / scale)) {
                        SendMessageW(s.sheet, WM_MOUSEWHEEL, wp, lp);
                    }
                    return 0;
                }
                if (PtIn(s.rc_desc, static_cast<float>(pt.x) / scale,
                         static_cast<float>(pt.y) / scale)) {
                    SendMessageW(s.desc, WM_MOUSEWHEEL, wp, lp);
                    return 0;
                }
            }
            break;
        }
        case WM_MOUSEMOVE: {
            if (!s.mouse_tracked) {
                TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, hwnd, 0 };
                s.mouse_tracked = (TrackMouseEvent(&tme) != FALSE);
            }
            float scale = static_cast<float>(s.dpi) / 96.0f;
            float x = static_cast<float>(static_cast<short>(LOWORD(lp))) / scale;
            float y = static_cast<float>(static_cast<short>(HIWORD(lp))) / scale;
            s.mouse_x = static_cast<int>(LOWORD(lp));
            s.mouse_y = static_cast<int>(HIWORD(lp));
            if (s.sheet_scroll_drag && s.sheet) {
                int total = static_cast<int>(SendMessageW(s.sheet, EM_GETLINECOUNT, 0, 0));
                int visible = SheetVisibleLines(s);
                int first = static_cast<int>(SendMessageW(s.sheet, EM_GETFIRSTVISIBLELINE, 0, 0));
                float track_h = s.rc_sheet_scroll.bottom - s.rc_sheet_scroll.top;
                if (total > visible && track_h > 1.0f) {
                    int target = s.sheet_scroll_start_line +
                        static_cast<int>(roundf((y - static_cast<float>(s.sheet_scroll_drag_y)) /
                                               track_h * (total - visible)));
                    if (target < 0) target = 0;
                    if (target > total - visible) target = total - visible;
                    SendMessageW(s.sheet, EM_LINESCROLL, 0, target - first);
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
                return 0;
            }
            int hz = HitTest(s, x, y);
            if (hz != s.hover_hit) {
                s.hover_hit = hz;
                StartAnim(s);
            }
            return 0;
        }
        case WM_MOUSELEAVE:
            s.mouse_tracked = false;
            s.mouse_x = -1;
            s.mouse_y = -1;
            if (s.hover_hit != FB_HIT_NONE) {
                s.hover_hit = FB_HIT_NONE;
                StartAnim(s);
            }
            return 0;
        case WM_SETCURSOR:
            if (LOWORD(lp) == HTCLIENT) {
                /* Hit-test the live cursor position: hover_hit is only
                 * refreshed by WM_MOUSEMOVE on the parent, which never
                 * fires while the pointer is over a child EDIT. */
                int hz = s.hover_hit;
                if (s.mouse_x >= 0 && s.mouse_y >= 0) {
                    float csc = static_cast<float>(s.dpi) / 96.0f;
                    hz = HitTest(s, static_cast<float>(s.mouse_x) / csc,
                                 static_cast<float>(s.mouse_y) / csc);
                }
                if (hz == FB_HIT_BRAND || hz == FB_HIT_MODEL || hz == FB_HIT_TITLE || hz == FB_HIT_DESC || hz == FB_HIT_CONTACT)
                    SetCursor(LoadCursorW(nullptr, IDC_IBEAM));
                else
                    SetCursor(LoadCursorW(nullptr, hz != FB_HIT_NONE ? IDC_HAND : IDC_ARROW));
                return TRUE;
            }
            break;
        case WM_LBUTTONDOWN: {
            s.keyboard_nav = false;
            float scale = static_cast<float>(s.dpi) / 96.0f;
            float x = static_cast<float>(static_cast<short>(LOWORD(lp))) / scale;
            float y = static_cast<float>(static_cast<short>(HIWORD(lp))) / scale;
            int hz = HitTest(s, x, y);
            if (hz == FB_HIT_SHEET_SCROLL && s.sheet) {
                s.sheet_scroll_drag = 1;
                s.sheet_scroll_drag_y = static_cast<int>(y);
                s.sheet_scroll_start_line = static_cast<int>(SendMessageW(s.sheet, EM_GETFIRSTVISIBLELINE, 0, 0));
                SetCapture(hwnd);
                return 0;
            }
            if (hz != FB_HIT_NONE) {
                s.pressed_hit = hz;
                if (hz > 0 && hz < FB_HIT_MAX) s.pr[hz] = 1.0f;
                SetCapture(hwnd);
                /* Clicking a non-edit control also drops edit focus. */
                if (hz != FB_HIT_BRAND && hz != FB_HIT_MODEL && hz != FB_HIT_TITLE &&
                    hz != FB_HIT_DESC && hz != FB_HIT_CONTACT) {
                    SetFocus(hwnd);
                }
                StartAnim(s);
            } else if (PtIn(s.rc_header, x, y)) {
                SendMessageW(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
            } else {
                /* Blank area: take focus back so the EDIT loses its glow. */
                SetFocus(hwnd);
            }
            return 0;
        }
        case WM_LBUTTONUP: {
            if (s.sheet_scroll_drag) {
                s.sheet_scroll_drag = 0;
                if (GetCapture() == hwnd) ReleaseCapture();
                return 0;
            }
            if (s.pressed_hit != FB_HIT_NONE) {
                if (GetCapture() == hwnd) ReleaseCapture();
                float scale = static_cast<float>(s.dpi) / 96.0f;
                float x = static_cast<float>(static_cast<short>(LOWORD(lp))) / scale;
                float y = static_cast<float>(static_cast<short>(HIWORD(lp))) / scale;
                int hz = HitTest(s, x, y);
                int pressed = s.pressed_hit;
                s.pressed_hit = FB_HIT_NONE;
                if (hz == pressed) OnClick(s, hz);
                StartAnim(s);
            }
            return 0;
        }
        case WM_KEYDOWN:
            if (s.gh_confirm_open) {
                if (wp == VK_RETURN) ConfirmGithubOpen(s);
                else if (wp == VK_ESCAPE) ClearGithubConfirmation(s);
                return 0;
            }
            if (s.sheet_open) {
                if (wp == VK_ESCAPE) CloseSheet(s);
                if (wp == VK_LEFT || wp == VK_RIGHT) ShowSheetPage(s, s.sheet_page + (wp == VK_RIGHT ? 1 : -1));
                return 0;
            }
            if (wp == VK_ESCAPE) {
                if (!s.sending) CloseFeedback(s, false);
                return 0;
            }
            if (wp == VK_TAB) {
                s.keyboard_nav = true;
                MoveFocus(s, (GetKeyState(VK_SHIFT) & 0x8000) != 0);
                return 0;
            }
            if (wp == VK_RETURN) {
                s.keyboard_nav = true;
                if ((GetKeyState(VK_CONTROL) & 0x8000) != 0) {
                    TrySubmit(s);
                } else if (s.focused_hit == FB_HIT_SUBMIT || s.focused_hit == FB_HIT_DONE) {
                    OnClick(s, s.focused_hit);
                } else if (s.focused_hit == FB_HIT_DIAG) {
                    OnClick(s, FB_HIT_DIAG);
                } else if (s.focused_hit == FB_HIT_CONFIRM) {
                    OnClick(s, FB_HIT_CONFIRM);
                }
                return 0;
            }
            if (wp == VK_SPACE) {
                if (s.focused_hit == FB_HIT_CONFIRM || s.focused_hit == FB_HIT_DIAG ||
                    s.focused_hit == FB_HIT_SUBMIT) {
                    OnClick(s, s.focused_hit);
                    return 0;
                }
            }
            if (wp == VK_LEFT || wp == VK_RIGHT) {
                int dir = (wp == VK_RIGHT) ? 1 : -1;
                if (s.focused_hit >= FB_HIT_TYPE_0 && s.focused_hit <= FB_HIT_TYPE_2) {
                    OnClick(s, FB_HIT_TYPE_0 + (s.type + dir + 3) % 3);
                    return 0;
                }
                if (s.focused_hit >= FB_HIT_CONN_0 && s.focused_hit <= FB_HIT_CONN_2) {
                    s.conn = (s.conn + dir + 3) % 3;
                    s.focused_hit = FB_HIT_CONN_0 + s.conn;
                    SaveDraft(s);
                    RefreshValidation(s);
                    StartAnim(s);
                    return 0;
                }
            }
            break;
        case WM_PRINTCLIENT:
            RenderFeedbackToDC(s, reinterpret_cast<HDC>(wp));
            return 0;
        case WM_PAINT: {
            PAINTSTRUCT ps = {};
            HDC hdc = BeginPaint(hwnd, &ps);
            RenderFeedbackToDC(s, hdc);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_SETTINGCHANGE:
            if (lp && wcscmp(reinterpret_cast<const wchar_t *>(lp), L"ImmersiveColorSet") == 0) {
                if (GetState().theme_mode == THEME_MODE_SYSTEM) {
                    ActionSetThemeMode(THEME_MODE_SYSTEM);
                    bool dark = GetState().is_dark;
                    s.theme_target = dark ? 1.0f : 0.0f;
                    BOOL dv = dark ? TRUE : FALSE;
                    DwmSetWindowAttribute(hwnd, 20, &dv, sizeof(dv));
                    RebuildBrushes(s);
                    StartAnim(s);
                }
            }
            return 0;
        case WM_DPICHANGED: {
            s.dpi = HIWORD(wp);
            RECT *sug = reinterpret_cast<RECT *>(lp);
            if (sug) SetWindowPos(hwnd, nullptr, sug->left, sug->top,
                                  sug->right - sug->left, sug->bottom - sug->top,
                                  SWP_NOZORDER | SWP_NOACTIVATE);
            ReleaseResources(s);
            if (EnsureResources(s)) CreateEditFonts(s);
            LayoutFeedback(s);
            ApplyEditRects(s);
            StartAnim(s);
            Repaint(s);
            return 0;
        }
        case WM_FB_SEND_DONE: {
            auto *res = reinterpret_cast<FbSendResult *>(lp);
            s.sending = false;
            if (res) {
                if (res->status == FB_SEND_OK) {
                    strncpy(s.ticket, res->ticket, sizeof(s.ticket) - 1);
                    s.ticket[sizeof(s.ticket) - 1] = '\0';
                    s.submitted = true;
                    s.success_start_ms = GetTickCount64();
                    s.send_error = 0;
                    ClearReport(s);
                    ClearDraft(s);
                } else {
                    s.send_error = res->status;
                    s.shake_hit = FB_HIT_SUBMIT;
                    s.shake_start_ms = GetTickCount64();
                    if (res->status == FB_SEND_OFF || res->status == FB_SEND_CRED) {
                        s.direct_available = FeedbackDirectAvailable();
                        if (!s.direct_available) {
                            s.route = 0;
                            RefreshFormLayout(s);
                        }
                    }
                }
                HeapFree(GetProcessHeap(), 0, res);
            }
            CloseSheet(s);
            return 0;
        }
        case WM_ACTIVATE:
            return 0;
        case WM_MOUSEACTIVATE:
            return MA_ACTIVATE;
        case WM_CLOSE:
            if (!s.sending) CloseFeedback(s, false);
            return 0;
        case WM_DESTROY:
            CancelDiagnostics(FeedbackOnDiagnosticsReady);
            ClearReport(s);
            StopAnim(s);
            ReleaseResources(s);
            if (s.font_edit) { DeleteObject(s.font_edit); s.font_edit = nullptr; }
            if (s.font_sheet) { DeleteObject(s.font_sheet); s.font_sheet = nullptr; }
            if (s.edit_brush) { DeleteObject(s.edit_brush); s.edit_brush = nullptr; }
            if (s.sheet_brush) { DeleteObject(s.sheet_brush); s.sheet_brush = nullptr; }
            s.hwnd = nullptr;
            s.brand = s.model = s.title = s.desc = s.contact = s.sheet = nullptr;
            g_rgn_count = 0;
            ScheduleIdleCleanup();
            return 0;
        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

/* Demo-only: seed the draft so the feedback window opens in a finished
 * state for visual inspection. When the window already exists, refresh the
 * live state in place. */
void FeedbackSeedDraftForDemo(int kind, int diag_done, int sheet_open) {
    g_draft = FbDraft{};
    g_draft.has = true;
    g_draft.type = kind;
    g_draft.conn = 0;
    g_draft.route = 0;
    wcscpy_s(g_draft.brand, L"罗技");
    wcscpy_s(g_draft.model, L"G PRO 无线");
    wcscpy_s(g_draft.title, L"托盘图标显示电量");
    wcscpy_s(g_draft.idea, L"希望能直接在托盘图标上看到剩余电量。");
    wcscpy_s(g_draft.desc, L"连接 receiver 后没有电量读数，麻烦看一下。");
    if (!g_fb.hwnd) return;
    FeedbackState &s = g_fb;
    s.type = kind;
    s.conn = 0;
    s.start_device = s.device_t = (kind == 2) ? 0.0f : 1.0f;
    s.diag_t = s.device_t;
    s.warn_t = 0.0f;
    if (diag_done && kind != 2 && s.report_len == 0) {
        static const char kFakeReport[] =
            "Octans diagnostic report (demo)\n"
            "[env] Octans v2.1.6 / Windows 11 24H2 x64\n"
            "[device] Logitech G PRO Wireless\n\n"
            "---- full diagnostic output ----\n"
            "hid: vid=046d pid=c53f usage=ff00 report=ok\n"
            "battery: 62% discharging\n"
            "line: usb path 00 07 05 skipped\n"
            "line: hid caps usage_page=ff00 usage=0001\n"
            "line: feature report 0x01 len=32 ok\n"
            "line: battery level raw=62 state=00\n"
            "line: poll seq=1012 dt=149ms\n"
            "line: poll seq=1013 dt=151ms\n"
            "line: poll seq=1014 dt=150ms\n"
            "line: poll seq=1015 dt=152ms\n"
            "line: poll seq=1016 dt=149ms\n"
            "line: poll seq=1017 dt=150ms\n"
            "line: poll seq=1018 dt=151ms\n"
            "line: poll seq=1019 dt=150ms\n"
            "line: poll seq=1020 dt=152ms\n"
            "line: poll seq=1021 dt=149ms\n"
            "line: poll seq=1022 dt=150ms\n"
            "line: end of diagnostic output\n";
        StoreReport(s, kFakeReport, sizeof(kFakeReport) - 1);
    }
    if (sheet_open && kind != 2 && s.diag_state == FB_DIAG_SUCCESS) OpenSheet(s);
    RefreshValidation(s);
    StartAnim(s);
}

void ShowFeedbackWindow(HMONITOR hint_monitor) {
    if (g_fb.hwnd) {
        ShowWindow(g_fb.hwnd, SW_RESTORE);
        SetForegroundWindow(g_fb.hwnd);
        return;
    }

    const UiState &st = GetState();
    FeedbackState fresh;
    fresh.direct_available = FeedbackDirectAvailable();
    fresh.theme_blend = fresh.theme_target = st.is_dark ? 1.0f : 0.0f;
    if (g_draft.has) {
        fresh.type = g_draft.type;
        fresh.conn = g_draft.conn;
        fresh.route = (g_draft.route == 1 && fresh.direct_available) ? 1 : 0;
    }
    fresh.seg_pos = fresh.seg_target = static_cast<float>(fresh.route);
    fresh.main_col = fresh.main_col_target = static_cast<float>(fresh.route);
    fresh.main_text = fresh.main_text_target = static_cast<float>(fresh.route);
    fresh.device_t = (fresh.type == 2) ? 0.0f : 1.0f;
    fresh.diag_t = fresh.device_t;
    fresh.warn_t = (fresh.type == 0 && ShowConnection(fresh) && fresh.conn == 0) ? 1.0f : 0.0f;
    fresh.contact_t = (fresh.route == 1 && fresh.direct_available) ? 1.0f : 0.0f;
    g_fb = static_cast<FeedbackState &&>(fresh);

    HMONITOR mon = hint_monitor;
    if (!mon) {
        POINT cur = {};
        GetCursorPos(&cur);
        mon = MonitorFromPoint(cur, MONITOR_DEFAULTTONEAREST);
    }
    MONITORINFO mi = {};
    mi.cbSize = sizeof(mi);
    if (!mon || !GetMonitorInfoW(mon, &mi)) {
        mon = MonitorFromPoint(POINT{ 0, 0 }, MONITOR_DEFAULTTOPRIMARY);
        GetMonitorInfoW(mon, &mi);
    }
    g_fb.dpi = GetMonitorDpiSafe(mon, nullptr);
    float scale = static_cast<float>(g_fb.dpi) / 96.0f;
    int margin = static_cast<int>(ceilf(8.0f * scale));
    float max_logical_h = (static_cast<float>(mi.rcWork.bottom - mi.rcWork.top) - margin * 2.0f) / scale;
    g_fb.compact = (max_logical_h < 610.0f);
    g_fb.short_t = g_fb.start_short = DeviceOnGithub(g_fb) ? 1.0f : 0.0f;
    g_fb.start_device = g_fb.device_t;
    LayoutFeedback(g_fb);

    static const wchar_t *kClass = L"OctansFeedbackWnd";
    static bool registered = false;
    HINSTANCE hinst = GetModuleHandleW(nullptr);
    if (!registered) {
        WNDCLASSEXW wc = {};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = FeedbackProc;
        wc.hInstance = hinst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = kClass;
        RegisterClassExW(&wc);
        registered = true;
    }

    int px_w = static_cast<int>(ceilf(g_fb.logical_w * scale));
    int px_h = static_cast<int>(ceilf(g_fb.logical_h * scale));
    int x = (mi.rcWork.left + mi.rcWork.right - px_w) / 2;
    int y = (mi.rcWork.top + mi.rcWork.bottom - px_h) / 2;
    if (y + px_h > mi.rcWork.bottom - margin) y = mi.rcWork.bottom - margin - px_h;
    if (y < mi.rcWork.top + margin) y = mi.rcWork.top + margin;
    if (x + px_w > mi.rcWork.right - margin) x = mi.rcWork.right - margin - px_w;
    if (x < mi.rcWork.left + margin) x = mi.rcWork.left + margin;

    g_fb.intro_start_ms = GetTickCount64();
    QueryPerformanceFrequency(&g_fb.qpc_freq);
    QueryPerformanceCounter(&g_fb.qpc_last);

    wchar_t caption[96] = {};
    _snwprintf(caption, 95, L"Octans · %ls", Tr(STR_FB_TITLE));
    HWND hwnd = CreateWindowExW(
        WS_EX_APPWINDOW,
        kClass,
        caption,
        WS_POPUP | WS_CLIPCHILDREN,
        x, y, px_w, px_h,
        nullptr, nullptr, hinst, &g_fb);
    if (!hwnd) return;
    g_fb.hwnd = hwnd;
    RefreshValidation(g_fb);
    LayoutFeedback(g_fb);
    ApplyEditRects(g_fb);

    FadePopup(hwnd, true);
    SetForegroundWindow(hwnd);
    SetActiveWindow(hwnd);
    SetFocus(hwnd);
    InvalidateRect(hwnd, nullptr, FALSE);
    UpdateWindow(hwnd);
    StartAnim(g_fb);
}

void FeedbackShutdown() {
    if (g_fb.hwnd) {
        DestroyWindow(g_fb.hwnd);
        g_fb.hwnd = nullptr;
    }
}

void FeedbackOnThemeChanged(bool dark) {
    FeedbackState &s = g_fb;
    if (!s.hwnd) return;
    s.theme_target = dark ? 1.0f : 0.0f;
    BOOL dv = dark ? TRUE : FALSE;
    DwmSetWindowAttribute(s.hwnd, 20, &dv, sizeof(dv));
    RebuildBrushes(s);
    StartAnim(s);
    Repaint(s);
}

void FeedbackOnDiagnosticsReady(int status, const char *utf8_report, size_t len) {
    FeedbackState &s = g_fb;
    if (!s.hwnd || s.diag_state != FB_DIAG_RUNNING) return;
    if (status == -2) {
        s.diag_state = s.report ? FB_DIAG_SUCCESS : FB_DIAG_IDLE;
    } else {
        ClearReport(s);
        if (status != 0 || !StoreReport(s, utf8_report, len)) {
            s.diag_state = FB_DIAG_FAILED;
            s.diag_fail_ms = GetTickCount64();
            s.shake_hit = FB_HIT_DIAG;
            s.shake_start_ms = s.diag_fail_ms;
        }
    }
    RefreshValidation(s);
    StartAnim(s);
    Repaint(s);
}

} /* namespace octans_ui */
