#include "ui_about_dlg.h"
#include "ui_i18n.h"
#include "ui_updater.h"
#include "ui_theme.h"
#include "ui_brand.h"
#include "ui_fonts.h"
#include "octans_version.h"
#include <stdio.h>

namespace octans_ui {

static constexpr UINT WM_ABOUT_CHECK_DONE = WM_APP + 30;
static constexpr UINT WM_ABOUT_DL_PROG    = WM_APP + 31;
static constexpr UINT WM_ABOUT_DL_DONE    = WM_APP + 32;
static constexpr UINT_PTR TIMER_ABOUT_ANIM = 1;

enum AboutPhase : uint8_t {
    ABOUT_IDLE = 0,
    ABOUT_CHECKING,
    ABOUT_UP_TO_DATE,
    ABOUT_AVAILABLE,
    ABOUT_DOWNLOADING,
    ABOUT_VERIFYING,
    ABOUT_INSTALLING,
    ABOUT_ERROR
};

enum AboutBtnId : int {
    BTN_NONE      = 0,
    BTN_SECONDARY = 1,
    BTN_PRIMARY   = 2,
    BTN_CLOSE     = 3
};

struct AboutState {
    bool is_dark = true;
    bool done = false;
    bool launched_installer = false;
    bool ready_for_dismiss = false;
    uint64_t shown_ms = 0;
    UINT dpi = 96;
    float logical_w = 376.0f;
    float logical_h = 264.0f;

    AboutPhase phase = ABOUT_IDLE;
    int dl_percent = 0;
    float anim_dl_pct = 0.0f;
    float pulse_t = 0.0f;

    int hover_btn = BTN_NONE;
    int pressed_btn = BTN_NONE;
    bool tracking_mouse = false;
    bool anim_running = false;
    float hover_t[3] = { 0.0f, 0.0f, 0.0f }; /* [0]=secondary, [1]=primary, [2]=close */
    float press_t[3] = { 0.0f, 0.0f, 0.0f };

    LARGE_INTEGER qpc_freq = {};
    LARGE_INTEGER qpc_last = {};

    float notes_scroll_y = 0.0f;
    float notes_max_scroll = 0.0f;

    UpdateInfo upd = {};
    wchar_t downloaded_exe[MAX_PATH] = {};
    wchar_t status_line[160] = {};
    wchar_t detail_line[256] = {};

    HWND hwnd = nullptr;
    HANDLE worker = nullptr;
    volatile LONG cancel_flag = 0;

    D2D1_RECT_F card_rc = {};
    D2D1_RECT_F notes_rc = {};
    D2D1_RECT_F sec_btn_rc = {};
    D2D1_RECT_F pri_btn_rc = {};
    D2D1_RECT_F close_btn_rc = {};

    ComPtr<ID2D1Factory> d2d_factory;
    ComPtr<ID2D1DCRenderTarget> rt;
    ComPtr<IDWriteFactory> dwrite;
    ComPtr<ID2D1StrokeStyle> round_stroke;
    ComPtr<IDWriteTextFormat> fmt_meta;
    ComPtr<IDWriteTextFormat> fmt_status;
    ComPtr<IDWriteTextFormat> fmt_status_left;
    ComPtr<IDWriteTextFormat> fmt_pct;
    ComPtr<IDWriteTextFormat> fmt_detail;
    ComPtr<IDWriteTextFormat> fmt_notes;
    ComPtr<IDWriteTextFormat> fmt_btn;
};

static inline int GetLParamX(LPARAM lp) { return static_cast<int>(static_cast<short>(LOWORD(lp))); }
static inline int GetLParamY(LPARAM lp) { return static_cast<int>(static_cast<short>(HIWORD(lp))); }

static inline bool PtInRectF(const D2D1_RECT_F &r, float x, float y) {
    return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom;
}

static inline D2D1_COLOR_F LerpColor(const D2D1_COLOR_F &a, const D2D1_COLOR_F &b, float t) {
    float k = ClampF(t, 0.0f, 1.0f);
    return MakeColor(
        LerpF(a.r, b.r, k),
        LerpF(a.g, b.g, k),
        LerpF(a.b, b.b, k),
        LerpF(a.a, b.a, k)
    );
}

static bool IsPhaseAnimated(AboutPhase p) {
    return p == ABOUT_CHECKING || p == ABOUT_DOWNLOADING ||
           p == ABOUT_VERIFYING || p == ABOUT_INSTALLING;
}

static bool IsPrimaryBusy(const AboutState &st) {
    return IsPhaseAnimated(st.phase);
}

static int HitTestAboutBtn(const AboutState &st, float x_dip, float y_dip) {
    if (PtInRectF(st.close_btn_rc, x_dip, y_dip)) return BTN_CLOSE;
    if (PtInRectF(st.sec_btn_rc, x_dip, y_dip)) return BTN_SECONDARY;
    if (PtInRectF(st.pri_btn_rc, x_dip, y_dip)) {
        return IsPrimaryBusy(st) ? BTN_NONE : BTN_PRIMARY;
    }
    return BTN_NONE;
}

static bool NeedsAboutAnim(const AboutState &st) {
    if (IsPhaseAnimated(st.phase)) return true;
    for (int i = 0; i < 3; ++i) {
        float h_target = (st.hover_btn == (i + 1)) ? 1.0f : 0.0f;
        float p_target = (st.pressed_btn == (i + 1)) ? 1.0f : 0.0f;
        if (fabsf(st.hover_t[i] - h_target) > 0.015f) return true;
        if (fabsf(st.press_t[i] - p_target) > 0.015f) return true;
    }
    return false;
}

static void EnsureAboutAnimTimer(AboutState &st) {
    if (!st.hwnd) return;
    bool want = NeedsAboutAnim(st);
    if (want && !st.anim_running) {
        QueryPerformanceCounter(&st.qpc_last);
        SetTimer(st.hwnd, TIMER_ABOUT_ANIM, 10, nullptr);
        st.anim_running = true;
    } else if (!want && st.anim_running) {
        KillTimer(st.hwnd, TIMER_ABOUT_ANIM);
        st.anim_running = false;
    }
}

static void UpdateAboutLayoutForPhase(AboutState &st, bool reposition_window) {
    bool wide = (st.phase == ABOUT_AVAILABLE);
    st.logical_w = wide ? 412.0f : 376.0f;
    st.logical_h = wide ? 376.0f : 264.0f;

    st.card_rc = wide
        ? MakeRect(20.0f, 102.0f, st.logical_w - 20.0f, 308.0f)
        : MakeRect(20.0f, 102.0f, st.logical_w - 20.0f, 196.0f);
    st.notes_rc = wide
        ? MakeRect(st.card_rc.left + 16.0f, st.card_rc.top + 76.0f,
                   st.card_rc.right - 14.0f, st.card_rc.bottom - 10.0f)
        : MakeRect(0.0f, 0.0f, 0.0f, 0.0f);

    float btn_y = wide ? 322.0f : 210.0f;
    st.sec_btn_rc   = MakeRect(20.0f, btn_y, 132.0f, btn_y + 34.0f);
    st.pri_btn_rc   = MakeRect(142.0f, btn_y, st.logical_w - 20.0f, btn_y + 34.0f);
    st.close_btn_rc = MakeRect(st.logical_w - 38.0f, 10.0f, st.logical_w - 10.0f, 38.0f);

    if (reposition_window && st.hwnd) {
        float scale = static_cast<float>(st.dpi) / 96.0f;
        int px_w = static_cast<int>(ceilf(st.logical_w * scale));
        int px_h = static_cast<int>(ceilf(st.logical_h * scale));

        RECT wr = {};
        if (GetWindowRect(st.hwnd, &wr)) {
            int nx = (wr.left + wr.right - px_w) / 2;
            int ny = (wr.top + wr.bottom - px_h) / 2;
            HMONITOR mon = MonitorFromWindow(st.hwnd, MONITOR_DEFAULTTONEAREST);
            MONITORINFO mi = {};
            mi.cbSize = sizeof(mi);
            if (GetMonitorInfoW(mon, &mi)) {
                if (nx + px_w > mi.rcWork.right) nx = mi.rcWork.right - px_w;
                if (nx < mi.rcWork.left) nx = mi.rcWork.left;
                if (ny + px_h > mi.rcWork.bottom) ny = mi.rcWork.bottom - px_h;
                if (ny < mi.rcWork.top) ny = mi.rcWork.top;
            }
            SetWindowPos(st.hwnd, nullptr, nx, ny, px_w, px_h, SWP_NOZORDER | SWP_NOACTIVATE);
        }
    }
}

static bool EnsureAboutResources(AboutState &st) {
    if (!st.d2d_factory) {
        D2D1_FACTORY_OPTIONS fo = {};
        if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory), &fo, st.d2d_factory.PutVoid()))) {
            return false;
        }
    }
    if (!st.round_stroke && st.d2d_factory) {
        D2D1_STROKE_STYLE_PROPERTIES sp = {};
        sp.startCap = D2D1_CAP_STYLE_ROUND;
        sp.endCap   = D2D1_CAP_STYLE_ROUND;
        sp.lineJoin = D2D1_LINE_JOIN_ROUND;
        st.d2d_factory->CreateStrokeStyle(&sp, nullptr, 0, st.round_stroke.Put());
    }
    if (!st.dwrite) {
        if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown **>(st.dwrite.Put())))) {
            return false;
        }
        auto mk = [&](ComPtr<IDWriteTextFormat> &out, DWRITE_FONT_WEIGHT w, float sz, DWRITE_TEXT_ALIGNMENT al, bool ell) {
            CreateOctansTextFormat(st.dwrite.Get(), w, sz, al, DWRITE_FONT_STRETCH_NORMAL, ell, out);
        };
        mk(st.fmt_meta,        DWRITE_FONT_WEIGHT_REGULAR, 11.2f, DWRITE_TEXT_ALIGNMENT_CENTER,  false);
        mk(st.fmt_status,      DWRITE_FONT_WEIGHT_REGULAR, 12.6f, DWRITE_TEXT_ALIGNMENT_CENTER,  true);
        mk(st.fmt_status_left, DWRITE_FONT_WEIGHT_REGULAR, 12.4f, DWRITE_TEXT_ALIGNMENT_LEADING, true);
        mk(st.fmt_detail,      DWRITE_FONT_WEIGHT_REGULAR, 10.8f, DWRITE_TEXT_ALIGNMENT_CENTER,  false);
        if (st.fmt_detail) st.fmt_detail->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
        mk(st.fmt_notes,       DWRITE_FONT_WEIGHT_REGULAR, 11.2f, DWRITE_TEXT_ALIGNMENT_LEADING, false);
        if (st.fmt_notes) {
            st.fmt_notes->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
            st.fmt_notes->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
        }
        mk(st.fmt_btn,         DWRITE_FONT_WEIGHT_REGULAR, 12.4f, DWRITE_TEXT_ALIGNMENT_CENTER,  false);

        CreatePulsarDigitFormat(st.dwrite.Get(), DWRITE_FONT_WEIGHT_SEMI_BOLD, 12.2f, st.fmt_pct);
        if (st.fmt_pct) {
            st.fmt_pct->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
            st.fmt_pct->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        }
    }
    if (!st.rt) {
        D2D1_RENDER_TARGET_PROPERTIES rtp = {};
        rtp.type = D2D1_RENDER_TARGET_TYPE_SOFTWARE;
        rtp.pixelFormat.format = DXGI_FORMAT_B8G8R8A8_UNORM;
        rtp.pixelFormat.alphaMode = D2D1_ALPHA_MODE_IGNORE;
        rtp.dpiX = static_cast<float>(st.dpi);
        rtp.dpiY = static_cast<float>(st.dpi);
        if (FAILED(st.d2d_factory->CreateDCRenderTarget(&rtp, st.rt.Put()))) {
            return false;
        }
    }
    return st.rt.Get() != nullptr;
}

static void RepaintAbout(AboutState &st) {
    if (st.hwnd) {
        InvalidateRect(st.hwnd, nullptr, FALSE);
    }
}

static bool CreateLinearGradientBrush(
    ID2D1RenderTarget *rt,
    D2D1_POINT_2F p0,
    D2D1_POINT_2F p1,
    const D2D1_GRADIENT_STOP *stops,
    UINT32 stop_count,
    ComPtr<ID2D1LinearGradientBrush> &out
) {
    ComPtr<ID2D1GradientStopCollection> col;
    if (FAILED(rt->CreateGradientStopCollection(
            stops, stop_count, D2D1_GAMMA_2_2, D2D1_EXTEND_MODE_CLAMP, col.Put()))) {
        return false;
    }
    D2D1_LINEAR_GRADIENT_BRUSH_PROPERTIES lg = { p0, p1 };
    D2D1_BRUSH_PROPERTIES bp = { 1.0f, MatrixIdentity() };
    return SUCCEEDED(rt->CreateLinearGradientBrush(&lg, &bp, col.Get(), out.Put()));
}

static void FillVerticalGradientRoundedRect(
    ID2D1RenderTarget *rt,
    const D2D1_ROUNDED_RECT &rr,
    const D2D1_COLOR_F &top_col,
    const D2D1_COLOR_F &bot_col
) {
    D2D1_GRADIENT_STOP stops[2] = {
        { 0.0f, top_col },
        { 1.0f, bot_col }
    };
    ComPtr<ID2D1LinearGradientBrush> grad;
    if (CreateLinearGradientBrush(
            rt,
            MakePt(0.0f, rr.rect.top),
            MakePt(0.0f, rr.rect.bottom),
            stops, 2, grad)) {
        rt->FillRoundedRectangle(rr, grad.Get());
    }
}

static void DrawCircularArc(
    ID2D1Factory *factory,
    ID2D1RenderTarget *rt,
    float cx,
    float cy,
    float radius,
    float start_deg,
    float sweep_deg,
    ID2D1Brush *brush,
    float stroke_w,
    ID2D1StrokeStyle *stroke_style
) {
    if (!factory || !rt || !brush || radius <= 0.1f || fabsf(sweep_deg) < 1.0f) return;
    if (sweep_deg >= 359.5f) {
        rt->DrawEllipse(MakeEllipse(cx, cy, radius, radius), brush, stroke_w, stroke_style);
        return;
    }
    float s_rad = (start_deg - 90.0f) * 0.017453292519943295f;
    float e_rad = (start_deg + sweep_deg - 90.0f) * 0.017453292519943295f;
    D2D1_POINT_2F p_start = MakePt(cx + cosf(s_rad) * radius, cy + sinf(s_rad) * radius);
    D2D1_POINT_2F p_end   = MakePt(cx + cosf(e_rad) * radius, cy + sinf(e_rad) * radius);

    ComPtr<ID2D1PathGeometry> geo;
    if (FAILED(factory->CreatePathGeometry(geo.Put()))) return;
    ComPtr<ID2D1GeometrySink> sink;
    if (FAILED(geo->Open(sink.Put()))) return;

    sink->BeginFigure(p_start, D2D1_FIGURE_BEGIN_HOLLOW);
    D2D1_ARC_SEGMENT arc = {
        p_end,
        { radius, radius },
        0.0f,
        (sweep_deg >= 0.0f) ? D2D1_SWEEP_DIRECTION_CLOCKWISE : D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE,
        (fabsf(sweep_deg) >= 180.0f) ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL
    };
    sink->AddArc(&arc);
    sink->EndFigure(D2D1_FIGURE_END_OPEN);
    if (SUCCEEDED(sink->Close())) {
        rt->DrawGeometry(geo.Get(), brush, stroke_w, stroke_style);
    }
}

static void DrawOrbitalSpinner(
    ID2D1Factory *factory,
    ID2D1RenderTarget *rt,
    float cx,
    float cy,
    float radius,
    float angle_deg,
    const D2D1_COLOR_F &track_col,
    const D2D1_COLOR_F &arc_col,
    float stroke_w,
    ID2D1SolidColorBrush *brush,
    ID2D1StrokeStyle *stroke_style
) {
    brush->SetColor(track_col);
    rt->DrawEllipse(MakeEllipse(cx, cy, radius, radius), brush, stroke_w);
    brush->SetColor(arc_col);
    DrawCircularArc(factory, rt, cx, cy, radius, angle_deg, 108.0f, brush, stroke_w, stroke_style);
}

static void DrawCheckCircleBadge(
    ID2D1Factory *factory,
    ID2D1RenderTarget *rt,
    float cx,
    float cy,
    float radius,
    bool is_dark,
    ID2D1SolidColorBrush *brush,
    ID2D1StrokeStyle *stroke_style
) {
    D2D1_COLOR_F ink = is_dark ? HexColor(0x34D399, 1.0f) : HexColor(0x0F8A56, 1.0f);
    D2D1_COLOR_F fill = is_dark ? HexColor(0x34D399, 0.16f) : HexColor(0x10B981, 0.13f);
    D2D1_COLOR_F ring = is_dark ? HexColor(0x34D399, 0.34f) : HexColor(0x0F8A56, 0.28f);

    brush->SetColor(fill);
    rt->FillEllipse(MakeEllipse(cx, cy, radius, radius), brush);
    brush->SetColor(ring);
    rt->DrawEllipse(MakeEllipse(cx, cy, radius - 0.5f, radius - 0.5f), brush, 1.0f);

    ComPtr<ID2D1PathGeometry> geo;
    if (SUCCEEDED(factory->CreatePathGeometry(geo.Put()))) {
        ComPtr<ID2D1GeometrySink> sink;
        if (SUCCEEDED(geo->Open(sink.Put()))) {
            sink->BeginFigure(MakePt(cx - radius * 0.40f, cy + radius * 0.04f), D2D1_FIGURE_BEGIN_HOLLOW);
            sink->AddLine(MakePt(cx - radius * 0.10f, cy + radius * 0.34f));
            sink->AddLine(MakePt(cx + radius * 0.44f, cy - radius * 0.28f));
            sink->EndFigure(D2D1_FIGURE_END_OPEN);
            if (SUCCEEDED(sink->Close())) {
                brush->SetColor(ink);
                rt->DrawGeometry(geo.Get(), brush, 1.55f, stroke_style);
            }
        }
    }
}

static void DrawErrorCircleBadge(
    ID2D1RenderTarget *rt,
    float cx,
    float cy,
    float radius,
    bool is_dark,
    ID2D1SolidColorBrush *brush,
    ID2D1StrokeStyle *stroke_style
) {
    D2D1_COLOR_F ink = is_dark ? HexColor(0xFF5C6C, 1.0f) : HexColor(0xE11D48, 1.0f);
    D2D1_COLOR_F fill = is_dark ? HexColor(0xFF5C6C, 0.16f) : HexColor(0xF43F5E, 0.12f);
    D2D1_COLOR_F ring = is_dark ? HexColor(0xFF5C6C, 0.34f) : HexColor(0xE11D48, 0.26f);

    brush->SetColor(fill);
    rt->FillEllipse(MakeEllipse(cx, cy, radius, radius), brush);
    brush->SetColor(ring);
    rt->DrawEllipse(MakeEllipse(cx, cy, radius - 0.5f, radius - 0.5f), brush, 1.0f);

    brush->SetColor(ink);
    rt->DrawLine(MakePt(cx, cy - radius * 0.38f), MakePt(cx, cy + radius * 0.08f), brush, 1.55f, stroke_style);
    rt->FillEllipse(MakeEllipse(cx, cy + radius * 0.38f, 0.9f, 0.9f), brush);
}

static float MeasureTextWidth(
    IDWriteFactory *dwrite,
    const wchar_t *text,
    IDWriteTextFormat *fmt,
    float max_w,
    float max_h,
    ComPtr<IDWriteTextLayout> &out_layout
) {
    if (!dwrite || !fmt || !text || !text[0]) return 0.0f;
    UINT32 len = static_cast<UINT32>(wcslen(text));
    if (SUCCEEDED(dwrite->CreateTextLayout(text, len, fmt, max_w, max_h, out_layout.Put()))) {
        DWRITE_TEXT_METRICS tm = {};
        if (SUCCEEDED(out_layout->GetMetrics(&tm))) {
            return tm.widthIncludingTrailingWhitespace;
        }
    }
    return 0.0f;
}

static void DrawCenteredHeadlineWithIcon(
    AboutState &st,
    ID2D1DCRenderTarget *rt,
    float row_top,
    float row_bot,
    const wchar_t *text,
    const D2D1_COLOR_F &text_col,
    int icon_kind, /* 0=none, 1=spinner, 2=check, 3=error, 4=dot */
    ID2D1SolidColorBrush *brush
) {
    float max_w = (st.card_rc.right - st.card_rc.left) - 48.0f;
    float row_h = row_bot - row_top;
    ComPtr<IDWriteTextLayout> layout;
    float tw = MeasureTextWidth(st.dwrite.Get(), text, st.fmt_status_left.Get(), max_w, row_h, layout);
    if (!layout || tw <= 0.5f) {
        brush->SetColor(text_col);
        rt->DrawText(text, static_cast<UINT32>(wcslen(text)), st.fmt_status.Get(),
                     MakeRect(st.card_rc.left + 16.0f, row_top, st.card_rc.right - 16.0f, row_bot),
                     brush, D2D1_DRAW_TEXT_OPTIONS_CLIP);
        return;
    }

    float cx_mid = (st.card_rc.left + st.card_rc.right) * 0.5f;
    float cy_mid = (row_top + row_bot) * 0.5f;
    float icon_d = (icon_kind == 0) ? 0.0f : ((icon_kind == 4) ? 7.0f : 13.0f);
    float gap = (icon_kind == 0) ? 0.0f : 7.0f;
    float total_w = icon_d + gap + tw;
    float start_x = cx_mid - total_w * 0.5f;

    if (icon_kind == 1) {
        D2D1_COLOR_F trk = st.is_dark ? MakeColor(1.0f, 1.0f, 1.0f, 0.14f) : MakeColor(0.0f, 0.0f, 0.0f, 0.10f);
        D2D1_COLOR_F arc = st.is_dark ? HexColor(0x34D399, 0.95f) : HexColor(0x0E9F6E, 0.95f);
        float angle = fmodf(st.pulse_t * 320.0f, 360.0f);
        DrawOrbitalSpinner(st.d2d_factory.Get(), rt, start_x + icon_d * 0.5f, cy_mid,
                           5.6f, angle, trk, arc, 1.65f, brush, st.round_stroke.Get());
    } else if (icon_kind == 2) {
        DrawCheckCircleBadge(st.d2d_factory.Get(), rt, start_x + icon_d * 0.5f, cy_mid,
                             6.5f, st.is_dark, brush, st.round_stroke.Get());
    } else if (icon_kind == 3) {
        DrawErrorCircleBadge(rt, start_x + icon_d * 0.5f, cy_mid,
                             6.5f, st.is_dark, brush, st.round_stroke.Get());
    } else if (icon_kind == 4) {
        D2D1_COLOR_F glow = st.is_dark ? HexColor(0x34D399, 0.22f) : HexColor(0x10B981, 0.20f);
        D2D1_COLOR_F dot  = st.is_dark ? HexColor(0x34D399, 1.0f)  : HexColor(0x0E9F6E, 1.0f);
        brush->SetColor(glow);
        rt->FillEllipse(MakeEllipse(start_x + icon_d * 0.5f, cy_mid, 5.5f, 5.5f), brush);
        brush->SetColor(dot);
        rt->FillEllipse(MakeEllipse(start_x + icon_d * 0.5f, cy_mid, 3.0f, 3.0f), brush);
    }

    brush->SetColor(text_col);
    rt->DrawTextLayout(MakePt(start_x + icon_d + gap, row_top), layout.Get(), brush, D2D1_DRAW_TEXT_OPTIONS_CLIP);
}

static void DrawIndeterminateCometBar(
    AboutState &st,
    ID2D1DCRenderTarget *rt,
    const D2D1_RECT_F &track_rc,
    ID2D1SolidColorBrush *brush
) {
    float radius = (track_rc.bottom - track_rc.top) * 0.5f;
    D2D1_ROUNDED_RECT trk_rr = MakeRoundedRect(track_rc, radius, radius);

    /* Subtle recessed track */
    brush->SetColor(st.is_dark ? MakeColor(1.0f, 1.0f, 1.0f, 0.095f) : MakeColor(0.0f, 0.0f, 0.0f, 0.068f));
    rt->FillRoundedRectangle(trk_rr, brush);

    ComPtr<ID2D1RoundedRectangleGeometry> mask_geom;
    ComPtr<ID2D1Layer> layer;
    if (FAILED(st.d2d_factory->CreateRoundedRectangleGeometry(trk_rr, mask_geom.Put())) ||
        FAILED(rt->CreateLayer(nullptr, layer.Put()))) {
        return;
    }

    D2D1_LAYER_PARAMETERS lp = {
        track_rc,
        mask_geom.Get(),
        D2D1_ANTIALIAS_MODE_PER_PRIMITIVE,
        MatrixIdentity(),
        1.0f,
        nullptr,
        D2D1_LAYER_OPTIONS_NONE
    };
    rt->PushLayer(&lp, layer.Get());

    float tw = track_rc.right - track_rc.left;
    float comet_w = tw * 0.46f;
    float cyc = fmodf(st.pulse_t * 0.72f, 1.0f);
    if (cyc < 0.0f) cyc += 1.0f;
    float eased = cyc * cyc * (3.0f - 2.0f * cyc);
    float x0 = LerpF(track_rc.left - comet_w, track_rc.right, eased);
    float x1 = x0 + comet_w;

    D2D1_COLOR_F edge_c = st.is_dark ? HexColor(0x10B981, 0.0f) : HexColor(0x10B981, 0.0f);
    D2D1_COLOR_F mid_c  = st.is_dark ? HexColor(0x34D399, 0.90f) : HexColor(0x0E9F6E, 0.88f);
    D2D1_COLOR_F core_c = st.is_dark ? HexColor(0x9EF5CE, 1.0f)  : HexColor(0x28D493, 1.0f);
    D2D1_GRADIENT_STOP stops[5] = {
        { 0.00f, edge_c },
        { 0.24f, mid_c  },
        { 0.56f, core_c },
        { 0.82f, mid_c  },
        { 1.00f, edge_c }
    };
    ComPtr<ID2D1LinearGradientBrush> comet_brush;
    if (CreateLinearGradientBrush(
            rt, MakePt(x0, track_rc.top), MakePt(x1, track_rc.top), stops, 5, comet_brush)) {
        rt->FillRectangle(MakeRect(x0, track_rc.top, x1, track_rc.bottom), comet_brush.Get());
    }

    rt->PopLayer();
}

static void DrawDeterminateProgressBar(
    AboutState &st,
    ID2D1DCRenderTarget *rt,
    const D2D1_RECT_F &track_rc,
    ID2D1SolidColorBrush *brush
) {
    float radius = (track_rc.bottom - track_rc.top) * 0.5f;
    D2D1_ROUNDED_RECT trk_rr = MakeRoundedRect(track_rc, radius, radius);

    /* Recessed track with hairline border */
    brush->SetColor(st.is_dark ? MakeColor(1.0f, 1.0f, 1.0f, 0.095f) : MakeColor(0.0f, 0.0f, 0.0f, 0.072f));
    rt->FillRoundedRectangle(trk_rr, brush);

    float tw = track_rc.right - track_rc.left;
    float frac = ClampF(st.anim_dl_pct / 100.0f, 0.0f, 1.0f);
    float fill_w = (frac <= 0.005f) ? (track_rc.bottom - track_rc.top) : ClampF(tw * frac, track_rc.bottom - track_rc.top, tw);
    D2D1_RECT_F fill_rc = MakeRect(track_rc.left, track_rc.top, track_rc.left + fill_w, track_rc.bottom);
    D2D1_ROUNDED_RECT fill_rr = MakeRoundedRect(fill_rc, radius, radius);

    D2D1_COLOR_F c_left  = st.is_dark ? HexColor(0x0D9468, 1.0f) : HexColor(0x0B875B, 1.0f);
    D2D1_COLOR_F c_right = st.is_dark ? HexColor(0x34DE89, 1.0f) : HexColor(0x1EC67B, 1.0f);
    D2D1_GRADIENT_STOP fill_stops[2] = {
        { 0.0f, c_left  },
        { 1.0f, c_right }
    };
    ComPtr<ID2D1LinearGradientBrush> fill_brush;
    if (CreateLinearGradientBrush(
            rt, MakePt(fill_rc.left, fill_rc.top), MakePt(fill_rc.right, fill_rc.top),
            fill_stops, 2, fill_brush)) {
        rt->FillRoundedRectangle(fill_rr, fill_brush.Get());
    }

    /* Subtle travelling specular sheen inside filled segment */
    if (st.phase == ABOUT_DOWNLOADING && fill_w > 18.0f) {
        ComPtr<ID2D1RoundedRectangleGeometry> mask_geom;
        ComPtr<ID2D1Layer> layer;
        if (SUCCEEDED(st.d2d_factory->CreateRoundedRectangleGeometry(fill_rr, mask_geom.Put())) &&
            SUCCEEDED(rt->CreateLayer(nullptr, layer.Put()))) {
            D2D1_LAYER_PARAMETERS lp = {
                fill_rc, mask_geom.Get(), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE,
                MatrixIdentity(), 1.0f, nullptr, D2D1_LAYER_OPTIONS_NONE
            };
            rt->PushLayer(&lp, layer.Get());
            float sw = 44.0f;
            float scyc = fmodf(st.pulse_t * 0.85f, 1.0f);
            float sx0 = LerpF(fill_rc.left - sw, fill_rc.right + 12.0f, scyc);
            D2D1_GRADIENT_STOP s_stops[3] = {
                { 0.0f, MakeColor(1.0f, 1.0f, 1.0f, 0.0f)  },
                { 0.5f, MakeColor(1.0f, 1.0f, 1.0f, 0.30f) },
                { 1.0f, MakeColor(1.0f, 1.0f, 1.0f, 0.0f)  }
            };
            ComPtr<ID2D1LinearGradientBrush> sb;
            if (CreateLinearGradientBrush(
                    rt, MakePt(sx0, fill_rc.top), MakePt(sx0 + sw, fill_rc.top), s_stops, 3, sb)) {
                rt->FillRectangle(MakeRect(sx0, fill_rc.top, sx0 + sw, fill_rc.bottom), sb.Get());
            }
            rt->PopLayer();
        }
    }
}

static const wchar_t *GetPrimaryBtnLabel(const AboutState &st) {
    switch (st.phase) {
        case ABOUT_CHECKING:    return Tr(STR_ABOUT_BTN_CHECKING);
        case ABOUT_AVAILABLE:   return Tr(STR_ABOUT_BTN_UPDATE_NOW);
        case ABOUT_DOWNLOADING: return Tr(STR_ABOUT_BTN_DOWNLOADING);
        case ABOUT_VERIFYING:   return Tr(STR_ABOUT_BTN_VERIFYING);
        case ABOUT_INSTALLING:  return Tr(STR_ABOUT_BTN_INSTALLING);
        case ABOUT_ERROR:       return Tr(STR_ABOUT_BTN_OPEN_RELEASE);
        default:                return Tr(STR_ABOUT_BTN_CHECK);
    }
}

static const wchar_t *GetSecondaryBtnLabel(const AboutState &st) {
    if (st.phase == ABOUT_AVAILABLE || st.phase == ABOUT_ERROR) {
        return Tr(STR_ABOUT_BTN_MANUAL);
    }
    return Tr(STR_ABOUT_BTN_HOME);
}

static void DrawCloseButtonD2D(AboutState &st, ID2D1DCRenderTarget *rt, ID2D1SolidColorBrush *brush) {
    float cx = (st.close_btn_rc.left + st.close_btn_rc.right) * 0.5f;
    float cy = (st.close_btn_rc.top + st.close_btn_rc.bottom) * 0.5f;
    float ht = st.hover_t[2];
    float pt = st.press_t[2];

    float pill_alpha = LerpF(0.0f, st.is_dark ? 0.095f : 0.060f, ht) +
                       LerpF(0.0f, st.is_dark ? 0.060f : 0.045f, pt);
    if (pill_alpha > 0.002f) {
        brush->SetColor(st.is_dark ? MakeColor(1.0f, 1.0f, 1.0f, pill_alpha)
                                   : MakeColor(0.0f, 0.0f, 0.0f, pill_alpha));
        rt->FillEllipse(MakeEllipse(cx, cy, 12.0f, 12.0f), brush);
    }

    D2D1_COLOR_F base_ink = st.is_dark ? HexColor(0x9898A2, 0.85f) : HexColor(0x6E6E78, 0.85f);
    D2D1_COLOR_F hov_ink  = st.is_dark ? HexColor(0xF5F5F7, 1.0f)  : HexColor(0x1C1C1E, 1.0f);
    brush->SetColor(LerpColor(base_ink, hov_ink, ClampF(ht + pt * 0.35f, 0.0f, 1.0f)));

    float d = 4.1f;
    rt->DrawLine(MakePt(cx - d, cy - d), MakePt(cx + d, cy + d), brush, 1.35f, st.round_stroke.Get());
    rt->DrawLine(MakePt(cx + d, cy - d), MakePt(cx - d, cy + d), brush, 1.35f, st.round_stroke.Get());
}

static void DrawSecondaryButtonD2D(AboutState &st, ID2D1DCRenderTarget *rt, ID2D1SolidColorBrush *brush) {
    float ht = st.hover_t[0];
    float pt = st.press_t[0];
    float rad = 9.0f;

    /* Subtle ground shadow (fades when pressed) */
    float sh_alpha = (st.is_dark ? 0.24f : 0.045f) * (1.0f - pt * 0.75f);
    D2D1_RECT_F sh_rc = st.sec_btn_rc;
    sh_rc.top += 1.0f;
    sh_rc.bottom += 1.0f;
    brush->SetColor(MakeColor(0.0f, 0.0f, 0.0f, sh_alpha));
    rt->FillRoundedRectangle(MakeRoundedRect(sh_rc, rad, rad), brush);

    D2D1_COLOR_F top_c, bot_c, border_c, txt_c;
    if (st.is_dark) {
        top_c    = LerpColor(MakeColor(1.0f, 1.0f, 1.0f, 0.082f), MakeColor(1.0f, 1.0f, 1.0f, 0.130f), ht);
        bot_c    = LerpColor(MakeColor(1.0f, 1.0f, 1.0f, 0.044f), MakeColor(1.0f, 1.0f, 1.0f, 0.082f), ht);
        top_c    = LerpColor(top_c, MakeColor(1.0f, 1.0f, 1.0f, 0.045f), pt);
        bot_c    = LerpColor(bot_c, MakeColor(1.0f, 1.0f, 1.0f, 0.032f), pt);
        border_c = LerpColor(MakeColor(1.0f, 1.0f, 1.0f, 0.115f), MakeColor(1.0f, 1.0f, 1.0f, 0.195f), ht);
        txt_c    = LerpColor(HexColor(0xE8E8ED, 0.94f), HexColor(0xFFFFFF, 1.0f), ht);
    } else {
        top_c    = LerpColor(HexColor(0xFFFFFF, 1.0f), HexColor(0xF6F6FA, 1.0f), ht);
        bot_c    = LerpColor(HexColor(0xF6F6F9, 1.0f), HexColor(0xECECF2, 1.0f), ht);
        top_c    = LerpColor(top_c, HexColor(0xE8E8EE, 1.0f), pt);
        bot_c    = LerpColor(bot_c, HexColor(0xE4E4EB, 1.0f), pt);
        border_c = LerpColor(MakeColor(0.0f, 0.0f, 0.0f, 0.095f), MakeColor(0.0f, 0.0f, 0.0f, 0.155f), ht);
        txt_c    = HexColor(0x1D1D1F, 1.0f);
    }

    D2D1_ROUNDED_RECT rr = MakeRoundedRect(st.sec_btn_rc, rad, rad);
    FillVerticalGradientRoundedRect(rt, rr, top_c, bot_c);

    brush->SetColor(border_c);
    rt->DrawRoundedRectangle(MakeRoundedRect(MakeRect(
        st.sec_btn_rc.left + 0.5f, st.sec_btn_rc.top + 0.5f,
        st.sec_btn_rc.right - 0.5f, st.sec_btn_rc.bottom - 0.5f), rad - 0.5f, rad - 0.5f), brush, 1.0f);

    const wchar_t *lbl = GetSecondaryBtnLabel(st);
    brush->SetColor(txt_c);
    rt->DrawText(lbl, static_cast<UINT32>(wcslen(lbl)), st.fmt_btn.Get(),
                 st.sec_btn_rc, brush, D2D1_DRAW_TEXT_OPTIONS_CLIP);
}

static void DrawPrimaryButtonD2D(AboutState &st, ID2D1DCRenderTarget *rt, ID2D1SolidColorBrush *brush) {
    bool busy = IsPrimaryBusy(st);
    bool avail = (st.phase == ABOUT_AVAILABLE);
    float ht = busy ? 0.0f : st.hover_t[1];
    float pt = busy ? 0.0f : st.press_t[1];
    float rad = 9.0f;
    const wchar_t *lbl = GetPrimaryBtnLabel(st);

    if (busy) {
        D2D1_RECT_F rc = st.pri_btn_rc;
        D2D1_ROUNDED_RECT rr = MakeRoundedRect(rc, rad, rad);
        brush->SetColor(st.is_dark ? MakeColor(1.0f, 1.0f, 1.0f, 0.055f)
                                   : MakeColor(0.0f, 0.0f, 0.0f, 0.048f));
        rt->FillRoundedRectangle(rr, brush);
        brush->SetColor(st.is_dark ? MakeColor(1.0f, 1.0f, 1.0f, 0.085f)
                                   : MakeColor(0.0f, 0.0f, 0.0f, 0.075f));
        rt->DrawRoundedRectangle(MakeRoundedRect(MakeRect(
            rc.left + 0.5f, rc.top + 0.5f, rc.right - 0.5f, rc.bottom - 0.5f), rad - 0.5f, rad - 0.5f), brush, 1.0f);

        ComPtr<IDWriteTextLayout> layout;
        float tw = MeasureTextWidth(st.dwrite.Get(), lbl, st.fmt_btn.Get(),
                                    rc.right - rc.left - 32.0f, rc.bottom - rc.top, layout);
        D2D1_COLOR_F txt_c = st.is_dark ? MakeColor(1.0f, 1.0f, 1.0f, 0.56f) : MakeColor(0.0f, 0.0f, 0.0f, 0.52f);
        if (layout && tw > 0.5f) {
            float spin_r = 4.8f;
            float gap = 7.0f;
            float total_w = (spin_r * 2.0f) + gap + tw;
            float cx_mid = (rc.left + rc.right) * 0.5f;
            float cy_mid = (rc.top + rc.bottom) * 0.5f;
            float start_x = cx_mid - total_w * 0.5f;

            D2D1_COLOR_F trk = st.is_dark ? MakeColor(1.0f, 1.0f, 1.0f, 0.14f) : MakeColor(0.0f, 0.0f, 0.0f, 0.10f);
            D2D1_COLOR_F arc = st.is_dark ? HexColor(0x34D399, 0.88f) : HexColor(0x0E9F6E, 0.88f);
            DrawOrbitalSpinner(st.d2d_factory.Get(), rt, start_x + spin_r, cy_mid,
                               spin_r, fmodf(st.pulse_t * 320.0f, 360.0f), trk, arc, 1.5f,
                               brush, st.round_stroke.Get());

            /* Force leading alignment inside measured layout whose box height == rc height */
            layout->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
            brush->SetColor(txt_c);
            rt->DrawTextLayout(MakePt(start_x + spin_r * 2.0f + gap, rc.top), layout.Get(), brush);
        } else {
            brush->SetColor(txt_c);
            rt->DrawText(lbl, static_cast<UINT32>(wcslen(lbl)), st.fmt_btn.Get(), rc, brush, D2D1_DRAW_TEXT_OPTIONS_CLIP);
        }
        return;
    }

    /* Soft ambient drop shadow fades cleanly on hover/press (zero outward glow) */
    float inset_t = ClampF(ht * 0.72f + pt * 0.55f, 0.0f, 1.0f);
    float sh_alpha = (st.is_dark ? 0.24f : 0.095f) * (1.0f - ht) * (1.0f - pt);
    D2D1_RECT_F sh_rc = st.pri_btn_rc;
    sh_rc.top += 1.0f;
    sh_rc.bottom += 1.0f;
    if (sh_alpha > 0.004f) {
        brush->SetColor(MakeColor(0.0f, 0.0f, 0.0f, sh_alpha));
        rt->FillRoundedRectangle(MakeRoundedRect(sh_rc, rad, rad), brush);
    }

    D2D1_COLOR_F top_c, bot_c, border_c, sheen_c, txt_c, inset_rim_c, inset_top_c, inset_bot_c;
    if (avail) {
        /* Crisp emerald-jade update CTA: recessed inward cleanly on hover */
        if (st.is_dark) {
            top_c       = LerpColor(HexColor(0x139B62, 1.0f), HexColor(0x0B6C43, 1.0f), ht);
            bot_c       = LerpColor(HexColor(0x0E8151, 1.0f), HexColor(0x107E50, 1.0f), ht);
            top_c       = LerpColor(top_c, HexColor(0x095A38, 1.0f), pt);
            bot_c       = LerpColor(bot_c, HexColor(0x0D6B44, 1.0f), pt);
            border_c    = MakeColor(1.0f, 1.0f, 1.0f, LerpF(0.12f, 0.04f, ht));
            inset_rim_c = MakeColor(0.0f, 0.0f, 0.0f, 0.28f * inset_t);
            inset_top_c = MakeColor(0.0f, 0.0f, 0.0f, 0.38f * inset_t);
            inset_bot_c = MakeColor(1.0f, 1.0f, 1.0f, 0.13f * inset_t);
        } else {
            top_c       = LerpColor(HexColor(0x139B62, 1.0f), HexColor(0x09623C, 1.0f), ht);
            bot_c       = LerpColor(HexColor(0x0E8151, 1.0f), HexColor(0x0F7A4D, 1.0f), ht);
            top_c       = LerpColor(top_c, HexColor(0x075232, 1.0f), pt);
            bot_c       = LerpColor(bot_c, HexColor(0x0B6841, 1.0f), pt);
            border_c    = MakeColor(0.0f, 0.0f, 0.0f, LerpF(0.10f, 0.24f, ht));
            inset_rim_c = MakeColor(0.0f, 0.0f, 0.0f, 0.26f * inset_t);
            inset_top_c = MakeColor(0.0f, 0.0f, 0.0f, 0.36f * inset_t);
            inset_bot_c = MakeColor(1.0f, 1.0f, 1.0f, 0.12f * inset_t);
        }
        sheen_c = MakeColor(1.0f, 1.0f, 1.0f, 0.14f * (1.0f - ht) * (1.0f - pt));
        txt_c   = LerpColor(HexColor(0xFFFFFF, 1.0f), HexColor(0xE8F7F0, 1.0f), ht * 0.5f);
    } else if (st.is_dark) {
        /* Dark mode matte pearl CTA: subtle concave settle inward on hover */
        top_c       = LerpColor(HexColor(0xEFEFF4, 1.0f), HexColor(0xCECFD9, 1.0f), ht);
        bot_c       = LerpColor(HexColor(0xE5E5EC, 1.0f), HexColor(0xDCDDE6, 1.0f), ht);
        top_c       = LerpColor(top_c, HexColor(0xC2C3CE, 1.0f), pt);
        bot_c       = LerpColor(bot_c, HexColor(0xCFD0DA, 1.0f), pt);
        border_c    = MakeColor(1.0f, 1.0f, 1.0f, LerpF(0.14f, 0.03f, ht));
        sheen_c     = MakeColor(1.0f, 1.0f, 1.0f, 0.32f * (1.0f - ht) * (1.0f - pt));
        txt_c       = HexColor(0x141418, 1.0f);
        inset_rim_c = MakeColor(0.0f, 0.0f, 0.0f, 0.18f * inset_t);
        inset_top_c = MakeColor(0.0f, 0.0f, 0.0f, 0.28f * inset_t);
        inset_bot_c = MakeColor(1.0f, 1.0f, 1.0f, 0.22f * inset_t);
    } else {
        /* Light mode matte obsidian CTA: convex surface -> crisp inward cavity on hover */
        top_c       = LerpColor(HexColor(0x222328, 1.0f), HexColor(0x111216, 1.0f), ht);
        bot_c       = LerpColor(HexColor(0x1A1B1F, 1.0f), HexColor(0x202127, 1.0f), ht);
        top_c       = LerpColor(top_c, HexColor(0x0B0C0F, 1.0f), pt);
        bot_c       = LerpColor(bot_c, HexColor(0x191A20, 1.0f), pt);
        border_c    = MakeColor(0.0f, 0.0f, 0.0f, LerpF(0.18f, 0.34f, ht));
        sheen_c     = MakeColor(1.0f, 1.0f, 1.0f, 0.10f * (1.0f - ht) * (1.0f - pt));
        txt_c       = LerpColor(HexColor(0xFFFFFF, 1.0f), HexColor(0xEAEAF0, 1.0f), ht * 0.55f);
        inset_rim_c = MakeColor(0.0f, 0.0f, 0.0f, 0.40f * inset_t);
        inset_top_c = MakeColor(0.0f, 0.0f, 0.0f, 0.54f * inset_t);
        inset_bot_c = MakeColor(1.0f, 1.0f, 1.0f, 0.12f * inset_t);
    }

    D2D1_ROUNDED_RECT rr = MakeRoundedRect(st.pri_btn_rc, rad, rad);
    FillVerticalGradientRoundedRect(rt, rr, top_c, bot_c);

    if (sheen_c.a > 0.005f) {
        brush->SetColor(sheen_c);
        rt->DrawLine(
            MakePt(st.pri_btn_rc.left + rad, st.pri_btn_rc.top + 1.0f),
            MakePt(st.pri_btn_rc.right - rad, st.pri_btn_rc.top + 1.0f),
            brush, 1.0f
        );
    }

    if (inset_t > 0.01f) {
        brush->SetColor(inset_top_c);
        rt->DrawLine(
            MakePt(st.pri_btn_rc.left + rad * 0.65f, st.pri_btn_rc.top + 1.5f),
            MakePt(st.pri_btn_rc.right - rad * 0.65f, st.pri_btn_rc.top + 1.5f),
            brush, 1.8f
        );
        brush->SetColor(inset_bot_c);
        rt->DrawLine(
            MakePt(st.pri_btn_rc.left + rad * 0.65f, st.pri_btn_rc.bottom - 1.4f),
            MakePt(st.pri_btn_rc.right - rad * 0.65f, st.pri_btn_rc.bottom - 1.4f),
            brush, 1.0f
        );
        brush->SetColor(inset_rim_c);
        rt->DrawRoundedRectangle(MakeRoundedRect(MakeRect(
            st.pri_btn_rc.left + 1.3f, st.pri_btn_rc.top + 1.3f,
            st.pri_btn_rc.right - 1.3f, st.pri_btn_rc.bottom - 1.3f), rad - 1.3f, rad - 1.3f), brush, 1.15f);
    }

    brush->SetColor(border_c);
    rt->DrawRoundedRectangle(MakeRoundedRect(MakeRect(
        st.pri_btn_rc.left + 0.5f, st.pri_btn_rc.top + 0.5f,
        st.pri_btn_rc.right - 0.5f, st.pri_btn_rc.bottom - 0.5f), rad - 0.5f, rad - 0.5f), brush, 1.0f);

    D2D1_RECT_F txt_rc = st.pri_btn_rc;
    float sink_y = pt * 0.75f;
    txt_rc.top += sink_y;
    txt_rc.bottom += sink_y;
    brush->SetColor(txt_c);
    rt->DrawText(lbl, static_cast<UINT32>(wcslen(lbl)), st.fmt_btn.Get(),
                 txt_rc, brush, D2D1_DRAW_TEXT_OPTIONS_CLIP);
}

static void RenderAboutToDC(AboutState &st, HDC target_dc, const RECT *override_rc = nullptr) {
    if (!target_dc || !EnsureAboutResources(st)) return;

    RECT crc = {};
    if (override_rc) {
        crc = *override_rc;
    } else {
        if (!st.hwnd) return;
        GetClientRect(st.hwnd, &crc);
    }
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

    ThemePalette pal = GetThemePalette(st.is_dark);
    ID2D1DCRenderTarget *rt = st.rt.Get();

    if (SUCCEEDED(rt->BindDC(mem_dc, &crc))) {
        rt->BeginDraw();
        rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        ApplyCrispTextRenderingParams(st.dwrite.Get(), rt);

        /* Layered subtle canvas gradient */
        D2D1_COLOR_F bg_top = st.is_dark ? HexColor(0x1E1E23, 1.0f) : HexColor(0xF7F7FA, 1.0f);
        D2D1_COLOR_F bg_bot = st.is_dark ? HexColor(0x18181C, 1.0f) : HexColor(0xF1F2F6, 1.0f);
        FillVerticalGradientRoundedRect(
            rt, MakeRoundedRect(MakeRect(0.0f, 0.0f, st.logical_w, st.logical_h), 0.0f, 0.0f),
            bg_top, bg_bot);

        ComPtr<ID2D1SolidColorBrush> b;
        rt->CreateSolidColorBrush(pal.text_primary, b.Put());
        if (b) {
            /* Outer 1px hairline border + top specular edge */
            b->SetColor(st.is_dark ? MakeColor(1.0f, 1.0f, 1.0f, 0.11f) : MakeColor(0.0f, 0.0f, 0.0f, 0.085f));
            rt->DrawRoundedRectangle(
                MakeRoundedRect(MakeRect(0.5f, 0.5f, st.logical_w - 0.5f, st.logical_h - 0.5f), 7.5f, 7.5f),
                b.Get(), 1.0f
            );
            b->SetColor(st.is_dark ? MakeColor(1.0f, 1.0f, 1.0f, 0.055f) : MakeColor(1.0f, 1.0f, 1.0f, 0.90f));
            rt->DrawLine(MakePt(10.0f, 1.5f), MakePt(st.logical_w - 10.0f, 1.5f), b.Get(), 1.0f);

            /* Top-right close icon */
            DrawCloseButtonD2D(st, rt, b.Get());

            /* Centered single Octans 'O' emblem with soft radial halo (no duplicate wordmark) */
            float cx = st.logical_w * 0.5f;
            float logo_cy = 43.0f;
            {
                D2D1_GRADIENT_STOP halo_stops[2] = {
                    { 0.0f, st.is_dark ? HexColor(0x38BDF8, 0.10f) : HexColor(0x0EA5E9, 0.06f) },
                    { 1.0f, MakeColor(0.0f, 0.0f, 0.0f, 0.0f) }
                };
                ComPtr<ID2D1GradientStopCollection> hcol;
                ComPtr<ID2D1RadialGradientBrush> hbrush;
                if (SUCCEEDED(rt->CreateGradientStopCollection(
                        halo_stops, 2, D2D1_GAMMA_2_2, D2D1_EXTEND_MODE_CLAMP, hcol.Put()))) {
                    D2D1_RADIAL_GRADIENT_BRUSH_PROPERTIES rgp = { MakePt(cx, logo_cy), MakePt(0.0f, 0.0f), 34.0f, 34.0f };
                    if (SUCCEEDED(rt->CreateRadialGradientBrush(rgp, hcol.Get(), hbrush.Put()))) {
                        rt->FillEllipse(MakeEllipse(cx, logo_cy, 34.0f, 34.0f), hbrush.Get());
                    }
                }
            }
            DrawOctansLogo(st.d2d_factory.Get(), rt, cx, logo_cy, 20.5f, st.is_dark, false, 1.0f, 1.0f);

            /* Version / Author / License metadata line */
            b->SetColor(pal.text_secondary);
            wchar_t meta1[96] = {};
            _snwprintf(meta1, 95, Tr(STR_ABOUT_META_FMT), OCTANS_VERSION_WSTR);
            meta1[95] = L'\0';
            rt->DrawText(meta1, static_cast<UINT32>(wcslen(meta1)), st.fmt_meta.Get(),
                         MakeRect(20.0f, 73.0f, st.logical_w - 20.0f, 92.0f), b.Get());

            /* Elevated frosted status card */
            D2D1_RECT_F card_sh = st.card_rc;
            card_sh.top += 1.0f;
            card_sh.bottom += 1.0f;
            b->SetColor(st.is_dark ? MakeColor(0.0f, 0.0f, 0.0f, 0.24f) : MakeColor(0.0f, 0.0f, 0.0f, 0.032f));
            rt->FillRoundedRectangle(MakeRoundedRect(card_sh, 12.0f, 12.0f), b.Get());

            D2D1_ROUNDED_RECT crr = MakeRoundedRect(st.card_rc, 12.0f, 12.0f);
            if (st.is_dark) {
                FillVerticalGradientRoundedRect(rt, crr, MakeColor(1.0f, 1.0f, 1.0f, 0.056f), MakeColor(1.0f, 1.0f, 1.0f, 0.036f));
                b->SetColor(MakeColor(1.0f, 1.0f, 1.0f, 0.092f));
            } else {
                FillVerticalGradientRoundedRect(rt, crr, HexColor(0xFFFFFF, 1.0f), HexColor(0xFCFCFE, 1.0f));
                b->SetColor(MakeColor(0.0f, 0.0f, 0.0f, 0.068f));
            }
            rt->DrawRoundedRectangle(MakeRoundedRect(MakeRect(
                st.card_rc.left + 0.5f, st.card_rc.top + 0.5f,
                st.card_rc.right - 0.5f, st.card_rc.bottom - 0.5f), 11.5f, 11.5f), b.Get(), 1.0f);

            b->SetColor(st.is_dark ? MakeColor(1.0f, 1.0f, 1.0f, 0.055f) : MakeColor(1.0f, 1.0f, 1.0f, 0.95f));
            rt->DrawLine(MakePt(st.card_rc.left + 12.0f, st.card_rc.top + 1.5f),
                         MakePt(st.card_rc.right - 12.0f, st.card_rc.top + 1.5f), b.Get(), 1.0f);

            /* Card contents per update phase */
            if (st.phase == ABOUT_CHECKING || st.phase == ABOUT_VERIFYING) {
                DrawCenteredHeadlineWithIcon(
                    st, rt, st.card_rc.top + 14.0f, st.card_rc.top + 37.0f,
                    st.status_line, pal.text_primary, 1, b.Get());

                D2D1_RECT_F trk = MakeRect(
                    st.card_rc.left + 22.0f, st.card_rc.top + 47.0f,
                    st.card_rc.right - 22.0f, st.card_rc.top + 51.0f);
                DrawIndeterminateCometBar(st, rt, trk, b.Get());

                b->SetColor(pal.text_muted);
                rt->DrawText(st.detail_line, static_cast<UINT32>(wcslen(st.detail_line)), st.fmt_detail.Get(),
                             MakeRect(st.card_rc.left + 14.0f, st.card_rc.top + 61.0f,
                                      st.card_rc.right - 14.0f, st.card_rc.bottom - 10.0f),
                             b.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
            } else if (st.phase == ABOUT_DOWNLOADING || st.phase == ABOUT_INSTALLING) {
                D2D1_RECT_F title_rc = MakeRect(
                    st.card_rc.left + 22.0f, st.card_rc.top + 14.0f,
                    st.card_rc.right - 68.0f, st.card_rc.top + 37.0f);
                D2D1_RECT_F pct_rc = MakeRect(
                    st.card_rc.right - 72.0f, st.card_rc.top + 14.0f,
                    st.card_rc.right - 22.0f, st.card_rc.top + 37.0f);

                b->SetColor(pal.text_primary);
                rt->DrawText(st.status_line, static_cast<UINT32>(wcslen(st.status_line)),
                             st.fmt_status_left.Get(), title_rc, b.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);

                int pct_disp = (st.phase == ABOUT_INSTALLING)
                    ? 100
                    : static_cast<int>(ClampF(static_cast<float>(st.dl_percent), 0.0f, 100.0f));
                wchar_t pct_str[16] = {};
                _snwprintf(pct_str, 15, L"%d%%", pct_disp);
                b->SetColor(st.is_dark ? HexColor(0x34D399, 1.0f) : HexColor(0x0D8A56, 1.0f));
                if (st.fmt_pct) {
                    rt->DrawText(pct_str, static_cast<UINT32>(wcslen(pct_str)),
                                 st.fmt_pct.Get(), pct_rc, b.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
                }

                D2D1_RECT_F trk = MakeRect(
                    st.card_rc.left + 22.0f, st.card_rc.top + 46.0f,
                    st.card_rc.right - 22.0f, st.card_rc.top + 51.0f);
                DrawDeterminateProgressBar(st, rt, trk, b.Get());

                b->SetColor(pal.text_muted);
                rt->DrawText(st.detail_line, static_cast<UINT32>(wcslen(st.detail_line)), st.fmt_detail.Get(),
                             MakeRect(st.card_rc.left + 14.0f, st.card_rc.top + 61.0f,
                                      st.card_rc.right - 14.0f, st.card_rc.bottom - 10.0f),
                             b.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
            } else if (st.phase == ABOUT_AVAILABLE && st.fmt_notes) {
                D2D1_COLOR_F st_col = st.is_dark ? HexColor(0x34D399, 1.0f) : HexColor(0x0D8A56, 1.0f);
                DrawCenteredHeadlineWithIcon(
                    st, rt, st.card_rc.top + 12.0f, st.card_rc.top + 35.0f,
                    st.status_line, st_col, 4, b.Get());

                /* Soft tinted advisory pill */
                D2D1_RECT_F warn_rc = MakeRect(
                    st.card_rc.left + 16.0f, st.card_rc.top + 40.0f,
                    st.card_rc.right - 16.0f, st.card_rc.top + 63.0f);
                D2D1_ROUNDED_RECT warn_rr = MakeRoundedRect(warn_rc, 6.5f, 6.5f);
                b->SetColor(st.is_dark ? HexColor(0xFF5C6C, 0.11f) : HexColor(0xF43F5E, 0.07f));
                rt->FillRoundedRectangle(warn_rr, b.Get());
                b->SetColor(st.is_dark ? HexColor(0xFF5C6C, 0.20f) : HexColor(0xF43F5E, 0.14f));
                rt->DrawRoundedRectangle(warn_rr, b.Get(), 1.0f);

                const wchar_t *update_warn = Tr(STR_ABOUT_AVAIL_WARN);
                b->SetColor(st.is_dark ? HexColor(0xFF8390, 1.0f) : HexColor(0xD92D46, 1.0f));
                rt->DrawText(update_warn, static_cast<UINT32>(wcslen(update_warn)), st.fmt_detail.Get(),
                             MakeRect(warn_rc.left + 6.0f, warn_rc.top + 3.0f, warn_rc.right - 6.0f, warn_rc.bottom - 2.0f),
                             b.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);

                float div_y = st.card_rc.top + 70.0f;
                b->SetColor(pal.card_border);
                rt->DrawLine(MakePt(st.card_rc.left + 16.0f, div_y),
                             MakePt(st.card_rc.right - 16.0f, div_y), b.Get(), 1.0f);

                D2D1_RECT_F notes_box = st.notes_rc;
                const wchar_t *notes_txt = st.upd.release_notes[0] ? st.upd.release_notes : st.detail_line;
                float view_w = notes_box.right - notes_box.left - 8.0f;
                float view_h = notes_box.bottom - notes_box.top;
                UINT32 nlen = static_cast<UINT32>(wcslen(notes_txt));

                ComPtr<IDWriteTextLayout> layout;
                if (SUCCEEDED(st.dwrite->CreateTextLayout(notes_txt, nlen, st.fmt_notes.Get(), view_w, 4096.0f, layout.Put()))) {
                    DWRITE_TEXT_METRICS tm = {};
                    if (SUCCEEDED(layout->GetMetrics(&tm))) {
                        st.notes_max_scroll = (tm.height > view_h) ? (tm.height - view_h + 4.0f) : 0.0f;
                        st.notes_scroll_y = ClampF(st.notes_scroll_y, 0.0f, st.notes_max_scroll);
                    }
                    rt->PushAxisAlignedClip(notes_box, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
                    b->SetColor(pal.text_secondary);
                    rt->DrawTextLayout(MakePt(notes_box.left, notes_box.top - st.notes_scroll_y),
                                       layout.Get(), b.Get(), D2D1_DRAW_TEXT_OPTIONS_NONE);
                    rt->PopAxisAlignedClip();

                    if (st.notes_max_scroll > 1.0f) {
                        float content_h = view_h + st.notes_max_scroll;
                        float thumb_h = ClampF(view_h * (view_h / content_h), 24.0f, view_h - 4.0f);
                        float thumb_y = notes_box.top + (st.notes_scroll_y / st.notes_max_scroll) * (view_h - thumb_h);
                        float tx = notes_box.right - 2.0f;
                        b->SetColor(pal.scroll_thumb);
                        rt->FillRoundedRectangle(
                            MakeRoundedRect(MakeRect(tx - 1.5f, thumb_y, tx + 1.5f, thumb_y + thumb_h), 1.5f, 1.5f),
                            b.Get());
                    }
                }
            } else if (st.phase == ABOUT_UP_TO_DATE) {
                D2D1_COLOR_F st_col = st.is_dark ? HexColor(0x34D399, 1.0f) : HexColor(0x0D8A56, 1.0f);
                DrawCenteredHeadlineWithIcon(
                    st, rt, st.card_rc.top + 20.0f, st.card_rc.top + 43.0f,
                    st.status_line, st_col, 2, b.Get());

                b->SetColor(pal.text_secondary);
                rt->DrawText(st.detail_line, static_cast<UINT32>(wcslen(st.detail_line)), st.fmt_detail.Get(),
                             MakeRect(st.card_rc.left + 16.0f, st.card_rc.top + 50.0f,
                                      st.card_rc.right - 16.0f, st.card_rc.bottom - 10.0f),
                             b.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
            } else if (st.phase == ABOUT_ERROR) {
                D2D1_COLOR_F st_col = st.is_dark ? HexColor(0xFF5C6C, 1.0f) : HexColor(0xE11D48, 1.0f);
                DrawCenteredHeadlineWithIcon(
                    st, rt, st.card_rc.top + 18.0f, st.card_rc.top + 41.0f,
                    st.status_line, st_col, 3, b.Get());

                b->SetColor(pal.text_secondary);
                rt->DrawText(st.detail_line, static_cast<UINT32>(wcslen(st.detail_line)), st.fmt_detail.Get(),
                             MakeRect(st.card_rc.left + 16.0f, st.card_rc.top + 47.0f,
                                      st.card_rc.right - 16.0f, st.card_rc.bottom - 10.0f),
                             b.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
            } else {
                /* ABOUT_IDLE */
                b->SetColor(pal.text_primary);
                rt->DrawText(st.status_line, static_cast<UINT32>(wcslen(st.status_line)), st.fmt_status.Get(),
                             MakeRect(st.card_rc.left + 16.0f, st.card_rc.top + 20.0f,
                                      st.card_rc.right - 16.0f, st.card_rc.top + 43.0f),
                             b.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);

                b->SetColor(pal.text_secondary);
                rt->DrawText(st.detail_line, static_cast<UINT32>(wcslen(st.detail_line)), st.fmt_detail.Get(),
                             MakeRect(st.card_rc.left + 16.0f, st.card_rc.top + 49.0f,
                                      st.card_rc.right - 16.0f, st.card_rc.bottom - 10.0f),
                             b.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
            }

            /* Direct2D crisp footer buttons */
            DrawSecondaryButtonD2D(st, rt, b.Get());
            DrawPrimaryButtonD2D(st, rt, b.Get());
        }

        HRESULT hr = rt->EndDraw();
        if (hr == D2DERR_RECREATE_TARGET) {
            st.rt.Reset();
        }
    }

    BitBlt(target_dc, 0, 0, pw, ph, mem_dc, 0, 0, SRCCOPY);
    SelectObject(mem_dc, old_bmp);
    DeleteObject(bmp);
    DeleteDC(mem_dc);
}

static DWORD WINAPI CheckWorkerProc(LPVOID param) {
    auto *st = static_cast<AboutState *>(param);
    UpdateInfo info = {};
    bool ok = CheckForUpdatesSync(&info);
    if (InterlockedCompareExchange(&st->cancel_flag, 0, 0) == 0 && st->hwnd) {
        st->upd = info;
        PostMessageW(st->hwnd, WM_ABOUT_CHECK_DONE, ok ? 1 : 0, 0);
    }
    return 0;
}

static void OnDlProgress(int pct, bool verifying, void *ctx) {
    auto *st = static_cast<AboutState *>(ctx);
    if (InterlockedCompareExchange(&st->cancel_flag, 0, 0) == 0 && st->hwnd) {
        PostMessageW(st->hwnd, WM_ABOUT_DL_PROG, static_cast<WPARAM>(pct), verifying ? 1 : 0);
    }
}

static DWORD WINAPI DownloadWorkerProc(LPVOID param) {
    auto *st = static_cast<AboutState *>(param);
    wchar_t exe[MAX_PATH] = {};
    wchar_t err[128] = {};
    bool ok = DownloadAndVerifyInstallerSync(st->upd, OnDlProgress, st, exe, MAX_PATH, err, 128);
    if (InterlockedCompareExchange(&st->cancel_flag, 0, 0) == 0 && st->hwnd) {
        if (ok) {
            wcsncpy(st->downloaded_exe, exe, MAX_PATH - 1);
            st->downloaded_exe[MAX_PATH - 1] = L'\0';
        } else {
            wcsncpy(st->upd.error_msg, err, 127);
            st->upd.error_msg[127] = L'\0';
        }
        PostMessageW(st->hwnd, WM_ABOUT_DL_DONE, ok ? 1 : 0, 0);
    }
    return 0;
}

static void OpenReleasePage(const AboutState &st) {
    const wchar_t *url = st.upd.page_cn[0] ? st.upd.page_cn : L"https://github.com/s0ng1v/Octans/releases/latest";
    if (!st.upd.used_cn_mirror && st.upd.page_global[0]) {
        url = st.upd.page_global;
    }
    ShellExecuteW(nullptr, L"open", url, nullptr, nullptr, SW_SHOWNORMAL);
}

static void TriggerAboutButtonAction(AboutState &st, int btn_id) {
    if (btn_id == BTN_CLOSE) {
        st.done = true;
        if (st.hwnd) PostMessageW(st.hwnd, WM_NULL, 0, 0);
        return;
    }
    if (btn_id == BTN_SECONDARY) {
        if (st.phase == ABOUT_AVAILABLE || st.phase == ABOUT_ERROR) {
            OpenReleasePage(st);
        } else {
            ShellExecuteW(nullptr, L"open", L"https://github.com/s0ng1v/Octans", nullptr, nullptr, SW_SHOWNORMAL);
        }
        return;
    }
    if (btn_id == BTN_PRIMARY) {
        if (IsPrimaryBusy(st)) return;
        if (st.phase == ABOUT_ERROR) {
            OpenReleasePage(st);
            return;
        }
        if (st.phase == ABOUT_AVAILABLE) {
            st.phase = ABOUT_DOWNLOADING;
            st.dl_percent = 2;
            st.anim_dl_pct = 2.0f;
            st.hover_btn = BTN_NONE;
            st.pressed_btn = BTN_NONE;
            wcsncpy(st.status_line, Tr(STR_ABOUT_DL_STATUS), 159);
            wcsncpy(st.detail_line, Tr(STR_ABOUT_DL_DETAIL), 255);
            UpdateAboutLayoutForPhase(st, true);
            st.worker = CreateThread(nullptr, 0, DownloadWorkerProc, &st, 0, nullptr);
            EnsureAboutAnimTimer(st);
            RepaintAbout(st);
            return;
        }
        /* Start check for updates */
        st.phase = ABOUT_CHECKING;
        st.pulse_t = 0.0f;
        st.hover_btn = BTN_NONE;
        st.pressed_btn = BTN_NONE;
        wcsncpy(st.status_line, Tr(STR_ABOUT_CHECKING_STATUS), 159);
        wcsncpy(st.detail_line, Tr(STR_ABOUT_CHECKING_DETAIL), 255);
        EnsureAboutAnimTimer(st);
        st.worker = CreateThread(nullptr, 0, CheckWorkerProc, &st, 0, nullptr);
        RepaintAbout(st);
    }
}

static LRESULT CALLBACK AboutSheetProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto *st = reinterpret_cast<AboutState *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));

    switch (msg) {
        case WM_NCCREATE: {
            auto *cs = reinterpret_cast<CREATESTRUCTW *>(lp);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
            return DefWindowProcW(hwnd, msg, wp, lp);
        }

        case WM_TIMER:
            if (st && wp == TIMER_ABOUT_ANIM) {
                LARGE_INTEGER now = {};
                QueryPerformanceCounter(&now);
                float dt = 0.016f;
                if (st->qpc_freq.QuadPart > 0) {
                    dt = static_cast<float>(now.QuadPart - st->qpc_last.QuadPart) /
                         static_cast<float>(st->qpc_freq.QuadPart);
                }
                st->qpc_last = now;
                dt = ClampF(dt, 0.001f, 0.05f);

                if (IsPhaseAnimated(st->phase)) {
                    st->pulse_t += dt;
                }

                float k_in  = 1.0f - expf(-dt * 36.0f);
                float k_out = 1.0f - expf(-dt * 48.0f);
                float k_prs = 1.0f - expf(-dt * 52.0f);
                for (int i = 0; i < 3; ++i) {
                    float h_target = (st->hover_btn == (i + 1)) ? 1.0f : 0.0f;
                    float p_target = (st->pressed_btn == (i + 1)) ? 1.0f : 0.0f;
                    float kh = (h_target > st->hover_t[i]) ? k_in : k_out;
                    st->hover_t[i] = LerpF(st->hover_t[i], h_target, kh);
                    st->press_t[i] = LerpF(st->press_t[i], p_target, k_prs);
                    if (fabsf(st->hover_t[i] - h_target) <= 0.015f) st->hover_t[i] = h_target;
                    if (fabsf(st->press_t[i] - p_target) <= 0.015f) st->press_t[i] = p_target;
                }

                float pct_target = static_cast<float>(st->dl_percent);
                st->anim_dl_pct = LerpF(st->anim_dl_pct, pct_target, 1.0f - expf(-dt * 14.0f));
                if (fabsf(st->anim_dl_pct - pct_target) <= 0.1f) {
                    st->anim_dl_pct = pct_target;
                }

                RepaintAbout(*st);
                EnsureAboutAnimTimer(*st);
                return 0;
            }
            break;

        case WM_ABOUT_CHECK_DONE:
            if (st) {
                if (st->worker) { CloseHandle(st->worker); st->worker = nullptr; }
                if (wp == 1) {
                    if (st->upd.has_update) {
                        st->phase = ABOUT_AVAILABLE;
                        st->notes_scroll_y = 0.0f;
                        wchar_t vw[32] = {};
                        MultiByteToWideChar(CP_UTF8, 0, st->upd.latest_version, -1, vw, 32);
                        _snwprintf(st->status_line, 159, Tr(STR_ABOUT_FOUND_VER_FMT), vw, OCTANS_VERSION_WSTR);
                        if (st->upd.release_notes[0]) {
                            wcsncpy(st->detail_line, st->upd.release_notes, 255);
                        } else {
                            wcsncpy(st->detail_line, Tr(STR_ABOUT_DL_HINT), 255);
                        }
                    } else {
                        st->phase = ABOUT_UP_TO_DATE;
                        wcsncpy(st->status_line, Tr(STR_ABOUT_UP_TO_DATE), 159);
                        _snwprintf(st->detail_line, 255, Tr(STR_ABOUT_UP_TO_DATE_DETAIL_FMT), OCTANS_VERSION_WSTR);
                    }
                } else {
                    st->phase = ABOUT_ERROR;
                    wcsncpy(st->status_line, Tr(STR_ABOUT_CHECK_ERR), 159);
                    wcsncpy(st->detail_line, st->upd.error_msg[0] ? st->upd.error_msg : Tr(STR_ABOUT_OPEN_RELEASE_HINT), 255);
                }
                UpdateAboutLayoutForPhase(*st, true);
                EnsureAboutAnimTimer(*st);
                RepaintAbout(*st);
            }
            return 0;

        case WM_ABOUT_DL_PROG:
            if (st) {
                st->dl_percent = static_cast<int>(wp);
                if (lp != 0) {
                    st->phase = ABOUT_VERIFYING;
                    wcsncpy(st->status_line, Tr(STR_ABOUT_VERIFY_STATUS), 159);
                    wcsncpy(st->detail_line, Tr(STR_ABOUT_VERIFY_DETAIL), 255);
                } else {
                    st->phase = ABOUT_DOWNLOADING;
                    wcsncpy(st->status_line, Tr(STR_ABOUT_DL_STATUS), 159);
                    wcsncpy(st->detail_line, Tr(STR_ABOUT_DL_DETAIL), 255);
                }
                EnsureAboutAnimTimer(*st);
                RepaintAbout(*st);
            }
            return 0;

        case WM_ABOUT_DL_DONE:
            if (st) {
                if (st->worker) { CloseHandle(st->worker); st->worker = nullptr; }
                if (wp == 1 && st->downloaded_exe[0]) {
                    st->phase = ABOUT_INSTALLING;
                    st->dl_percent = 100;
                    st->anim_dl_pct = 100.0f;
                    wcsncpy(st->status_line, Tr(STR_ABOUT_INSTALL_STATUS), 159);
                    wcsncpy(st->detail_line, Tr(STR_ABOUT_INSTALL_DETAIL), 255);
                    RepaintAbout(*st);
                    UpdateWindow(hwnd);
                    if (LaunchSilentInstaller(st->downloaded_exe)) {
                        st->launched_installer = true;
                        st->done = true;
                        EnsureAboutAnimTimer(*st);
                        return 0;
                    }
                    st->phase = ABOUT_ERROR;
                    wcsncpy(st->status_line, Tr(STR_ABOUT_LAUNCH_ERR), 159);
                    wcsncpy(st->detail_line, Tr(STR_ABOUT_OPEN_RELEASE_HINT), 255);
                } else {
                    st->phase = ABOUT_ERROR;
                    wcsncpy(st->status_line, Tr(STR_ABOUT_UPDATE_ERR), 159);
                    wcsncpy(st->detail_line, st->upd.error_msg[0] ? st->upd.error_msg : Tr(STR_ABOUT_OPEN_RELEASE_HINT), 255);
                }
                EnsureAboutAnimTimer(*st);
                RepaintAbout(*st);
            }
            return 0;

        case WM_SETCURSOR:
            if (st && LOWORD(lp) == HTCLIENT) {
                POINT pt = {};
                GetCursorPos(&pt);
                ScreenToClient(hwnd, &pt);
                float scale = static_cast<float>(st->dpi) / 96.0f;
                int hit = HitTestAboutBtn(*st, static_cast<float>(pt.x) / scale, static_cast<float>(pt.y) / scale);
                SetCursor(LoadCursorW(nullptr, (hit != BTN_NONE) ? IDC_HAND : IDC_ARROW));
                return TRUE;
            }
            break;

        case WM_MOUSEMOVE:
            if (st) {
                if (!st->tracking_mouse) {
                    TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, hwnd, 0 };
                    st->tracking_mouse = (TrackMouseEvent(&tme) != FALSE);
                }
                float scale = static_cast<float>(st->dpi) / 96.0f;
                float xd = static_cast<float>(GetLParamX(lp)) / scale;
                float yd = static_cast<float>(GetLParamY(lp)) / scale;
                int hit = HitTestAboutBtn(*st, xd, yd);
                if (st->hover_btn != hit) {
                    st->hover_btn = hit;
                    EnsureAboutAnimTimer(*st);
                    RepaintAbout(*st);
                }
            }
            return 0;

        case WM_MOUSELEAVE:
            if (st) {
                st->tracking_mouse = false;
                if (st->hover_btn != BTN_NONE) {
                    st->hover_btn = BTN_NONE;
                    EnsureAboutAnimTimer(*st);
                    RepaintAbout(*st);
                }
            }
            return 0;

        case WM_LBUTTONDOWN:
            if (st) {
                float scale = static_cast<float>(st->dpi) / 96.0f;
                float xd = static_cast<float>(GetLParamX(lp)) / scale;
                float yd = static_cast<float>(GetLParamY(lp)) / scale;
                int hit = HitTestAboutBtn(*st, xd, yd);
                if (hit != BTN_NONE) {
                    st->pressed_btn = hit;
                    SetCapture(hwnd);
                    EnsureAboutAnimTimer(*st);
                    RepaintAbout(*st);
                    return 0;
                }
                if (st->phase == ABOUT_AVAILABLE && PtInRectF(st->notes_rc, xd, yd)) {
                    return 0;
                }
                SendMessageW(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
            }
            return 0;

        case WM_LBUTTONUP:
            if (st && st->pressed_btn != BTN_NONE) {
                int was_pressed = st->pressed_btn;
                st->pressed_btn = BTN_NONE;
                if (GetCapture() == hwnd) {
                    ReleaseCapture();
                }
                float scale = static_cast<float>(st->dpi) / 96.0f;
                float xd = static_cast<float>(GetLParamX(lp)) / scale;
                float yd = static_cast<float>(GetLParamY(lp)) / scale;
                int hit = HitTestAboutBtn(*st, xd, yd);
                EnsureAboutAnimTimer(*st);
                RepaintAbout(*st);
                if (hit == was_pressed) {
                    TriggerAboutButtonAction(*st, hit);
                }
                return 0;
            }
            break;

        case WM_CAPTURECHANGED:
            if (st && st->pressed_btn != BTN_NONE) {
                st->pressed_btn = BTN_NONE;
                EnsureAboutAnimTimer(*st);
                RepaintAbout(*st);
            }
            return 0;

        case WM_MOUSEWHEEL:
            if (st && st->phase == ABOUT_AVAILABLE && st->notes_max_scroll > 0.5f) {
                short delta = GET_WHEEL_DELTA_WPARAM(wp);
                st->notes_scroll_y = ClampF(
                    st->notes_scroll_y - (static_cast<float>(delta) / 120.0f) * 32.0f,
                    0.0f,
                    st->notes_max_scroll
                );
                RepaintAbout(*st);
                return 0;
            }
            break;

        case WM_PAINT: {
            PAINTSTRUCT ps = {};
            HDC hdc = BeginPaint(hwnd, &ps);
            if (st) RenderAboutToDC(*st, hdc);
            EndPaint(hwnd, &ps);
            return 0;
        }

        case WM_ERASEBKGND:
            return 1;

        case WM_ACTIVATE:
            if (st && LOWORD(wp) == WA_INACTIVE && st->ready_for_dismiss &&
                (GetTickCount64() - st->shown_ms) >= 120ULL && !IsPrimaryBusy(*st)) {
                st->done = true;
                PostMessageW(hwnd, WM_NULL, 0, 0);
            }
            return 0;

        case WM_ACTIVATEAPP:
            if (st && wp == FALSE && st->ready_for_dismiss &&
                (GetTickCount64() - st->shown_ms) >= 120ULL && !IsPrimaryBusy(*st)) {
                st->done = true;
                PostMessageW(hwnd, WM_NULL, 0, 0);
            }
            return 0;

        case WM_CLOSE:
            if (st) {
                st->done = true;
                PostMessageW(hwnd, WM_NULL, 0, 0);
            }
            return 0;

        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

bool ShowAboutDialog(HWND owner, bool is_dark, const UpdateInfo *prefetched_update) {
    static const wchar_t *kClassName = L"OctansAboutSheetWnd";
    static bool registered = false;
    HINSTANCE hinst = GetModuleHandleW(nullptr);
    if (!registered) {
        WNDCLASSEXW wc = {};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = AboutSheetProc;
        wc.hInstance = hinst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = kClassName;
        RegisterClassExW(&wc);
        registered = true;
    }

    AboutState st = {};
    st.is_dark = is_dark;
    st.dpi = GetWindowDpiSafe(owner);
    QueryPerformanceFrequency(&st.qpc_freq);
    QueryPerformanceCounter(&st.qpc_last);
    float scale = static_cast<float>(st.dpi) / 96.0f;

    if (prefetched_update && prefetched_update->has_update &&
        CompareSemver(prefetched_update->latest_version, OCTANS_VERSION_STR) > 0) {
        st.upd = *prefetched_update;
        st.phase = ABOUT_AVAILABLE;
        wchar_t vw[32] = {};
        MultiByteToWideChar(CP_UTF8, 0, st.upd.latest_version, -1, vw, 32);
        _snwprintf(st.status_line, 159, Tr(STR_ABOUT_FOUND_VER_FMT), vw, OCTANS_VERSION_WSTR);
        if (st.upd.release_notes[0]) {
            wcsncpy(st.detail_line, st.upd.release_notes, 255);
        } else {
            wcsncpy(st.detail_line, Tr(STR_ABOUT_DL_HINT), 255);
        }
    } else {
        wcsncpy(st.status_line, Tr(STR_ABOUT_TAGLINE), 159);
        if (GetState().auto_check_updates) {
            wcsncpy(st.detail_line, Tr(STR_ABOUT_DETAIL_AUTO), 255);
        } else {
            wcsncpy(st.detail_line, Tr(STR_ABOUT_DETAIL_MANUAL), 255);
        }
    }

    UpdateAboutLayoutForPhase(st, false);

    int px_w = static_cast<int>(ceilf(st.logical_w * scale));
    int px_h = static_cast<int>(ceilf(st.logical_h * scale));

    RECT anchor_rc = {};
    int x = 0, y = 0;
    if (owner && IsWindowVisible(owner) && GetWindowRect(owner, &anchor_rc)) {
        x = (anchor_rc.left + anchor_rc.right - px_w) / 2;
        y = (anchor_rc.top + anchor_rc.bottom - px_h) / 2;
    } else {
        POINT cur = {};
        GetCursorPos(&cur);
        HMONITOR mon = MonitorFromPoint(cur, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi = {};
        mi.cbSize = sizeof(mi);
        GetMonitorInfoW(mon, &mi);
        x = (mi.rcWork.left + mi.rcWork.right - px_w) / 2;
        y = (mi.rcWork.top + mi.rcWork.bottom - px_h) / 2;
    }

    HWND hwnd = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
        kClassName,
        Tr(STR_ABOUT_TITLE),
        WS_POPUP,
        x, y, px_w, px_h,
        owner, nullptr, hinst, &st
    );
    if (!hwnd) return false;
    st.hwnd = hwnd;
    DisableWindowIme(hwnd);

    BOOL dark_val = is_dark ? TRUE : FALSE;
    DwmSetWindowAttribute(hwnd, 20, &dark_val, sizeof(dark_val));
    DWORD corner = 2;
    DwmSetWindowAttribute(hwnd, 33, &corner, sizeof(corner));

    ShowWindow(hwnd, SW_SHOW);
    SetForegroundWindow(hwnd);
    SetActiveWindow(hwnd);
    RepaintAbout(st);
    st.shown_ms = GetTickCount64();
    st.ready_for_dismiss = true;

    MSG msg = {};
    BOOL gm = 0;
    bool saw_wm_quit = false;
    WPARAM quit_wp = 0;
    while (!st.done && (gm = GetMessageW(&msg, nullptr, 0, 0)) > 0) {
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE) {
            st.done = true;
            break;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (gm == 0 && !st.done) {
        saw_wm_quit = true;
        quit_wp = msg.wParam;
    }

    InterlockedExchange(&st.cancel_flag, 1);
    if (st.anim_running) {
        KillTimer(hwnd, TIMER_ABOUT_ANIM);
        st.anim_running = false;
    }
    if (st.worker) {
        WaitForSingleObject(st.worker, 1500);
        CloseHandle(st.worker);
        st.worker = nullptr;
    }

    bool launched = st.launched_installer;
    st.rt.Reset();
    st.round_stroke.Reset();
    st.fmt_btn.Reset();
    st.fmt_notes.Reset();
    st.fmt_detail.Reset();
    st.fmt_pct.Reset();
    st.fmt_status_left.Reset();
    st.fmt_status.Reset();
    st.fmt_meta.Reset();
    st.dwrite.Reset();
    st.d2d_factory.Reset();
    DestroyWindow(hwnd);
    if (saw_wm_quit) {
        PostQuitMessage(static_cast<int>(quit_wp));
    }
    return launched;
}

} /* namespace octans_ui */
