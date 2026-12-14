#include "ui_diagnostics.h"
#include "ui_feedback_send.h"
#include "ui_theme.h"
#include "octans_capture.h"
#include <shlobj.h>
#include <dbt.h>
#include <hidsdi.h>
#include <mmsystem.h>
#include <math.h>
#include <stdio.h>

#include "ui_fonts.h"
#include "ui_glyphs.h"
#include <windowsx.h>

namespace octans_ui {
namespace {
constexpr int Width = 408, Height = 466;
constexpr float Margin = 16.f;
constexpr float Left = 48.f, Right = Width - Margin;
constexpr float WinMid = Width * 0.5f;
constexpr float Rail = 26.f;
constexpr UINT_PTR TimerPoll = 1, TimerHotplug = 2, TimerAnim = 3;

enum Step { Pick, Match, Normal, Off, On, Plug, Unplug, Extend, Complete, Failed };
enum Hit { None, FirstKind, FirstLink = FirstKind + 8, Reference = FirstLink + 5, Record, Secondary, Primary, Close, End };
constexpr octans_device_kind_t kinds[] = {
    OCTANS_DEV_MOUSE, OCTANS_DEV_KEYBOARD, OCTANS_DEV_HEADSET, OCTANS_DEV_GAMEPAD,
    OCTANS_DEV_EARBUDS, OCTANS_DEV_SPEAKER, OCTANS_DEV_STYLUS, OCTANS_DEV_OTHER
};

struct Wizard {
    HWND hwnd, parent;
    DiagnosticHandler handler;
    octans_capture_t *job;
    UINT dpi;
    int step, pending, result, kind, link, hover, pressed, focus, seconds;
    bool standalone, rescan, editing, marked, fixed_link, removed, matched_once;
    HDEVNOTIFY notify;
    int queued;
    bool timer_period;
    RECT spinner;
    wchar_t target[128], message[128], digits[4];
    D2D1_RECT_F rect[End];

    bool anim_init;
    UINT frame_ms;
    LARGE_INTEGER qpc_freq, qpc_last;
    float hover_t[End], press_t[End], sel_t[End];
    float cy_cur[3], rail_cur;
    float card_l, card_t, card_b;
    float stage_t, stage_dir, check_t, spin_phase;
    float edit_t, record_t, mark_t;

    ComPtr<ID2D1Factory> factory;
    ComPtr<ID2D1DCRenderTarget> rt;
    ComPtr<IDWriteFactory> write;
    ComPtr<IDWriteTextFormat> title, label, center, small, segment, heading, action, trailing, keycap;
    ComPtr<ID2D1StrokeStyle> stroke;
};
Wizard w;

const wchar_t *L10n(const wchar_t *zh, const wchar_t *en) {
    return GetState().language <= UI_LANG_ZH_TW ? zh : en;
}
int Px(int value) { return MulDiv(value, w.dpi, 96); }

LONG Read(volatile LONG &x) { return InterlockedCompareExchange(&x, 0, 0); }
void Repaint() { if (w.hwnd) InvalidateRect(w.hwnd, nullptr, FALSE); }

D2D1_COLOR_F MixColor(D2D1_COLOR_F a, D2D1_COLOR_F b, float t) {
    t = ClampF(t, 0.f, 1.f);
    return MakeColor(LerpF(a.r, b.r, t), LerpF(a.g, b.g, t), LerpF(a.b, b.b, t), LerpF(a.a, b.a, t));
}
D2D1_COLOR_F WithAlpha(D2D1_COLOR_F c, float a) {
    c.a *= ClampF(a, 0.f, 1.f);
    return c;
}

bool SilentHotplug() {
    return w.step == Match && w.pending == CAP_LIST && w.matched_once && !w.queued;
}
bool IsBusy() {
    return w.pending != 0 && w.pending != CAP_MARK && !SilentHotplug();
}
bool ShowReading() {
    return w.step == Normal && w.pending != CAP_BEGIN;
}
bool Wired() { return w.link == OCTANS_CONN_WIRED; }
bool CanRecord() { return w.editing && *w.digits && _wtoi(w.digits) <= 100; }

void TargetMetrics(float cy[3], float &rail, float &card_l, float &card_t, float &card_b) {
    bool pick = w.step == Pick, done = w.step >= Complete, matching = w.step == Match;
    int current = pick || matching ? 0 : done ? 2 : 1;
    cy[0] = 66.f;
    cy[1] = current == 0 ? 326.f : 104.f;
    cy[2] = done ? 142.f : 366.f;
    rail = cy[current];
    card_l = done ? Margin : Left;
    card_t = matching ? 88.f : done ? 166.f : 128.f;
    card_b = matching ? 294.f : done ? 376.f : 334.f;
}

void StopAnim() {
    if (w.frame_ms && w.hwnd) KillTimer(w.hwnd, TimerAnim);
    w.frame_ms = 0;
    if (w.timer_period) timeEndPeriod(1);
    w.timer_period = false;
}

void SnapAnim() {
    float cy[3];
    TargetMetrics(cy, w.rail_cur, w.card_l, w.card_t, w.card_b);
    for (int i = 0; i < 3; ++i) w.cy_cur[i] = cy[i];
    for (int i = 0; i < End; ++i) {
        w.hover_t[i] = (w.hover == i) ? 1.f : 0.f;
        w.press_t[i] = (w.pressed == i) ? 1.f : 0.f;
        bool sel = (i >= FirstKind && i < FirstLink && (i - FirstKind) == w.kind) ||
                   (i >= FirstLink && i < Reference && (i - FirstLink) == w.link);
        w.sel_t[i] = sel ? 1.f : 0.f;
    }
    w.stage_t = 1.f;
    w.check_t = (w.step == Complete) ? 1.f : 0.f;
    w.edit_t = w.editing ? 1.f : 0.f;
    w.record_t = CanRecord() ? 1.f : 0.f;
    w.mark_t = (w.marked || *w.message || (w.editing && _wtoi(w.digits) > 100)) ? 1.f : 0.f;
    w.anim_init = true;
}

void KickAnim() {
    if (!w.hwnd) return;
    if (!w.anim_init) SnapAnim();
    if (!ClientAnimationsEnabled()) {
        SnapAnim();
        StopAnim();
        Repaint();
        return;
    }
    // Match the settings dialog's demand-driven cadence (Win32 minimum).
    constexpr UINT interval = USER_TIMER_MINIMUM;
    if (w.frame_ms != interval) {
        QueryPerformanceFrequency(&w.qpc_freq);
        QueryPerformanceCounter(&w.qpc_last);
        w.timer_period = timeBeginPeriod(1) == TIMERR_NOERROR;
        if (SetTimer(w.hwnd, TimerAnim, interval, nullptr)) w.frame_ms = interval;
        else { StopAnim(); SnapAnim(); }
    }
    Repaint();
}

void BeginStage(float dir = 1.f) {
    if (!w.anim_init) SnapAnim();
    w.stage_t = ClientAnimationsEnabled() ? 0.f : 1.f;
    w.stage_dir = dir;
    if (w.step == Complete) w.check_t = ClientAnimationsEnabled() ? 0.f : 1.f;
    KickAnim();
}

bool StepApproach(float &val, float target, float speed, float dt) {
    float diff = target - val;
    if (fabsf(diff) <= 0.15f) {
        val = target;
        return false;
    }
    float k = 1.f - expf(-speed * dt);
    val += diff * k;
    if (fabsf(target - val) <= 0.15f) {
        val = target;
        return false;
    }
    return true;
}

bool StepLinear(float &val, float target, float duration, float dt) {
    if (fabsf(target - val) <= 0.001f) {
        val = target;
        return false;
    }
    float step = dt / duration;
    if (val < target) val = (val + step >= target) ? target : val + step;
    else val = (val - step <= target) ? target : val - step;
    return fabsf(target - val) > 0.001f;
}

void StepAnim() {
    if (!w.frame_ms) return;
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    float dt = w.qpc_freq.QuadPart
        ? float(double(now.QuadPart - w.qpc_last.QuadPart) / double(w.qpc_freq.QuadPart))
        : 0.016f;
    w.qpc_last = now;
    dt = ClampF(dt, 0.001f, 0.05f);

    bool active = false;
    float cy[3], rail, cl, ct, cb;
    TargetMetrics(cy, rail, cl, ct, cb);
    for (int i = 0; i < 3; ++i) active |= StepApproach(w.cy_cur[i], cy[i], 14.f, dt);
    active |= StepApproach(w.rail_cur, rail, 12.f, dt);
    active |= StepApproach(w.card_l, cl, 15.f, dt);
    active |= StepApproach(w.card_t, ct, 15.f, dt);
    active |= StepApproach(w.card_b, cb, 15.f, dt);

    active |= StepLinear(w.stage_t, 1.f, 0.24f, dt);
    if (w.step == Complete) active |= StepLinear(w.check_t, 1.f, 0.38f, dt);

    for (int i = 0; i < End; ++i) {
        float ht = (w.hover == i) ? 1.f : 0.f;
        float pt = (w.pressed == i) ? 1.f : 0.f;
        bool sel = (i >= FirstKind && i < FirstLink && (i - FirstKind) == w.kind) ||
                   (i >= FirstLink && i < Reference && (i - FirstLink) == w.link);
        float st = sel ? 1.f : 0.f;
        active |= StepLinear(w.hover_t[i], ht, 0.13f, dt);
        active |= StepLinear(w.press_t[i], pt, pt > w.press_t[i] ? 0.08f : 0.14f, dt);
        active |= StepLinear(w.sel_t[i], st, 0.18f, dt);
    }

    active |= StepLinear(w.edit_t, w.editing ? 1.f : 0.f, 0.16f, dt);
    active |= StepLinear(w.record_t, CanRecord() ? 1.f : 0.f, 0.16f, dt);
    bool has_mark = w.marked || *w.message || (w.editing && _wtoi(w.digits) > 100);
    active |= StepLinear(w.mark_t, has_mark ? 1.f : 0.f, 0.18f, dt);

    bool spin_only = !active && IsBusy() && !IsRectEmpty(&w.spinner);
    if (IsBusy()) {
        w.spin_phase += dt * 4.6f;
        if (w.spin_phase > 6.2831853f) w.spin_phase -= 6.2831853f;
        active = true;
    }

    if (spin_only) InvalidateRect(w.hwnd, &w.spinner, FALSE);
    else Repaint();
    if (!active) StopAnim();
}

bool Resources() {
    auto &s = w;
    if (!s.factory && FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED,
            __uuidof(ID2D1Factory), nullptr, s.factory.PutVoid()))) return false;
    if (!s.stroke) {
        D2D1_STROKE_STYLE_PROPERTIES props = {};
        props.startCap = props.endCap = D2D1_CAP_STYLE_ROUND;
        props.lineJoin = D2D1_LINE_JOIN_ROUND;
        s.factory->CreateStrokeStyle(props, nullptr, 0, s.stroke.Put());
    }
    if (!s.write) {
        if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                reinterpret_cast<IUnknown **>(s.write.Put())))) return false;
        auto format = [&](ComPtr<IDWriteTextFormat> &f, DWRITE_FONT_WEIGHT weight, float size, bool center) {
            return CreateOctansTextFormat(s.write.Get(), weight, size,
                center ? DWRITE_TEXT_ALIGNMENT_CENTER : DWRITE_TEXT_ALIGNMENT_LEADING,
                DWRITE_FONT_STRETCH_NORMAL, true, f);
        };
        if (!format(s.title, DWRITE_FONT_WEIGHT_SEMI_BOLD, 14.5f, false) ||
            !format(s.label, DWRITE_FONT_WEIGHT_SEMI_BOLD, 12.6f, false) ||
            !format(s.center, DWRITE_FONT_WEIGHT_REGULAR, 12.f, true) ||
            !format(s.small, DWRITE_FONT_WEIGHT_REGULAR, 11.f, false) ||
            !format(s.segment, DWRITE_FONT_WEIGHT_REGULAR, 11.6f, true) ||
            !format(s.heading, DWRITE_FONT_WEIGHT_BOLD, 17.5f, true) ||
            !format(s.action, DWRITE_FONT_WEIGHT_SEMI_BOLD, 13.f, true) ||
            !format(s.trailing, DWRITE_FONT_WEIGHT_REGULAR, 11.6f, false) ||
            !format(s.keycap, DWRITE_FONT_WEIGHT_SEMI_BOLD, 10.2f, true)) return false;
        s.trailing->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
    }
    if (!s.rt) {
        D2D1_RENDER_TARGET_PROPERTIES p = {};
        p.type = D2D1_RENDER_TARGET_TYPE_SOFTWARE;
        p.pixelFormat = {DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE};
        p.dpiX = p.dpiY = static_cast<float>(s.dpi);
        if (FAILED(s.factory->CreateDCRenderTarget(&p, s.rt.Put()))) return false;
        ApplyCrispTextRenderingParams(s.write.Get(), s.rt.Get());
    }
    return true;
}

const wchar_t *Kind(int i) {
    const wchar_t *names[] = {
        L10n(L"鼠标", L"Mouse"), L10n(L"键盘", L"Keyboard"), L10n(L"头戴耳机", L"Headset"),
        L10n(L"手柄", L"Gamepad"), L10n(L"耳塞", L"Earbuds"), L10n(L"音箱", L"Speaker"),
        L10n(L"手写笔", L"Stylus"), L10n(L"其他", L"Other")
    };
    return names[i];
}

const wchar_t *Link(int i) {
    const wchar_t *names[] = {
        L10n(L"自动", L"Auto"), L"2.4G", L10n(L"蓝牙", L"Bluetooth"),
        L10n(L"有线", L"Wired"), L10n(L"星闪", L"NearLink")
    };
    return names[i];
}

void Layout() {
    ZeroMemory(w.rect, sizeof(w.rect));
    w.rect[Close] = MakeRect(366, 11, 392, 37);
    if (w.step == Pick) {
        for (int i = 0; i < 8; ++i) {
            float x = Left + 88.f * (i % 4), y = 88.f + 68.f * (i / 4);
            w.rect[FirstKind + i] = MakeRect(x, y, x + 80.f, y + 60.f);
        }
        const float widths[] = {54, 54, 76, 59, 69};
        float x = Left;
        for (int i = 0; !w.fixed_link && i < 5; ++i) {
            float width = GetState().language <= UI_LANG_ZH_TW ? 62.4f : widths[i];
            w.rect[FirstLink + i] = MakeRect(x, 260.f, x + width, 290.f);
            x += width + 8.f;
        }
    }
    if (ShowReading()) {
        w.rect[Reference] = MakeRect(222.f, 287.f, 302.f, 319.f);
        w.rect[Record] = MakeRect(310.f, 287.f, 376.f, 319.f);
    }
    bool two_buttons = (w.step == Match && w.matched_once) ||
                       (w.step >= Off && w.step <= Unplug) ||
                       w.step == Complete;
    if (two_buttons) {
        w.rect[Secondary] = MakeRect(Margin, 404.f, WinMid - 5.f, 444.f);
        w.rect[Primary] = MakeRect(WinMid + 5.f, 404.f, Right, 444.f);
    } else {
        w.rect[Primary] = MakeRect(Margin, 404.f, Right, 444.f);
    }
    w.focus = w.hover = w.pressed = None;
    KickAnim();
}

void CancelReading() {
    if (!w.editing) return;
    w.editing = false;
    w.digits[0] = 0;
    if (w.focus == Reference) w.focus = None;
    KickAnim();
}

void Paint(HDC dc, const RECT *dirty = nullptr) {
    RECT rc;
    GetClientRect(w.hwnd, &rc);
    bool spinner = dirty && IsBusy() && EqualRect(dirty,&w.spinner);
    if (spinner) rc = *dirty;
    if (!Resources() || FAILED(w.rt->BindDC(dc, &rc))) return;
    if (!w.anim_init) SnapAnim();

    auto rt = w.rt.Get();
    ComPtr<ID2D1SolidColorBrush> brush;
    if (FAILED(rt->CreateSolidColorBrush(HexColor(0), brush.Put()))) return;
    auto b = brush.Get();

    // Unified fresh green palette (zero black buttons, zero black device icons)
    bool dark = GetState().is_dark;
    auto bg          = HexColor(dark ? 0x161b18 : 0xf4f8f5);
    auto surface     = HexColor(dark ? 0x202723 : 0xffffff);
    auto surface_hov = HexColor(dark ? 0x27332c : 0xf0faf3);
    auto edge        = HexColor(dark ? 0x334038 : 0xdbe7df);
    auto edge_soft   = HexColor(dark ? 0x3c5244 : 0xc5dfd0);
    auto accent      = HexColor(dark ? 0x30d158 : 0x26b355);
    auto primary_bg  = HexColor(dark ? 0x26b554 : 0x20a64d);
    auto primary_hov = HexColor(dark ? 0x2ec860 : 0x1b9644);
    auto primary_prs = HexColor(dark ? 0x1f9946 : 0x168039);
    auto primary_dis = HexColor(dark ? 0x24362b : 0xd9ece0);
    auto primary_dt  = HexColor(dark ? 0x6ea680 : 0x5c8f6e);
    auto green       = HexColor(dark ? 0x4ee07a : 0x157f38);
    auto glyph_idle  = HexColor(dark ? 0x66ba82 : 0x3d945b);
    auto badge_muted = HexColor(dark ? 0x3d6e4f : 0x5a9e72);
    auto tint        = HexColor(dark ? 0x1e3829 : 0xe3f6e9);
    auto ink         = HexColor(dark ? 0xf0f6f2 : 0x162b1f);
    auto sub         = HexColor(dark ? 0x99afa1 : 0x567060);
    auto white       = HexColor(0xffffff);
    auto warn        = HexColor(0xf29927);

    auto box = [&](D2D1_RECT_F r, D2D1_COLOR_F c, float radius, bool outline = false, float stroke_w = 1.f) {
        b->SetColor(c);
        auto rr = MakeRoundedRect(r, radius, radius);
        if (outline) rt->DrawRoundedRectangle(rr, b, stroke_w);
        else rt->FillRoundedRectangle(rr, b);
    };
    auto text = [&](const wchar_t *str, D2D1_RECT_F r, D2D1_COLOR_F c, IDWriteTextFormat *font,
                    float *out_width = nullptr) {
        if (spinner) return;
        b->SetColor(c);
        ComPtr<IDWriteTextLayout> layout;
        if (FAILED(w.write->CreateTextLayout(str, UINT32(wcslen(str)), font,
                r.right - r.left, r.bottom - r.top, layout.Put()))) return;
        DWRITE_OVERHANG_METRICS m{};
        layout->GetOverhangMetrics(&m);
        if (out_width) {
            DWRITE_TEXT_METRICS tm{};
            if (SUCCEEDED(layout->GetMetrics(&tm))) *out_width = tm.width;
        }
        float dx = font->GetTextAlignment() == DWRITE_TEXT_ALIGNMENT_CENTER ? (m.left - m.right) * 0.5f : 0;
        rt->DrawTextLayout(MakePt(r.left + dx, r.top + (m.top - m.bottom) * 0.5f),
                           layout.Get(), b, D2D1_DRAW_TEXT_OPTIONS_CLIP);
    };
    auto line = [&](float x, float y, float x2, float y2, D2D1_COLOR_F c, float weight = 1.4f) {
        b->SetColor(c);
        rt->DrawLine(MakePt(x, y), MakePt(x2, y2), b, weight, w.stroke.Get());
    };
    auto check_progress = [&](float x, float y, float k, D2D1_COLOR_F c, float prog) {
        prog = ClampF(prog, 0.f, 1.f);
        if (prog <= 0.f) return;
        float p1 = EaseOutCubic(ClampF(prog / 0.42f, 0.f, 1.f));
        float x0 = x - 4 * k, y0 = y, x1 = x - k, y1 = y + 3 * k, x2 = x + 4 * k, y2 = y - 3 * k;
        line(x0, y0, LerpF(x0, x1, p1), LerpF(y0, y1, p1), c, 1.8f * k);
        if (prog > 0.38f) {
            float p2 = EaseOutCubic(ClampF((prog - 0.38f) / 0.62f, 0.f, 1.f));
            line(x1, y1, LerpF(x1, x2, p2), LerpF(y1, y2, p2), c, 1.8f * k);
        }
    };
    auto draw_spinner = [&](float cx, float cy, float r, D2D1_COLOR_F c) {
        constexpr int segs = 14;
        constexpr float arc = 1.85f;
        for (int i = 0; i < segs; ++i) {
            float a0 = w.spin_phase + arc * (float(i) / segs);
            float a1 = w.spin_phase + arc * (float(i + 1) / segs);
            float alpha = 0.25f + 0.75f * (float(i + 1) / segs);
            line(cx + cosf(a0) * r, cy + sinf(a0) * r,
                 cx + cosf(a1) * r, cy + sinf(a1) * r, WithAlpha(c, alpha), 2.2f);
        }
    };
    auto focus_ring = [&](int id, float radius) {
        if (w.focus != id) return;
        auto r = w.rect[id];
        box(MakeRect(r.left - 2, r.top - 2, r.right + 2, r.bottom + 2), accent, radius + 2, true, 1.5f);
    };
    auto inset_rect = [](D2D1_RECT_F r, float d) {
        return MakeRect(r.left + d, r.top + d, r.right - d, r.bottom - d);
    };

    rt->BeginDraw();
    rt->SetTransform(D2D1::Matrix3x2F::Translation(-rc.left*96.f/w.dpi, -rc.top*96.f/w.dpi));
    rt->Clear(spinner ? surface : bg);
    if (!spinner) SetRectEmpty(&w.spinner);
    box(MakeRect(0.5f, 0.5f, Width - 0.5f, Height - 0.5f), edge, 8.f, true);

    // Header
    line(17, 24, 21, 24, accent, 1.6f);
    line(21, 24, 24, 18, accent, 1.6f);
    line(24, 18, 28, 30, accent, 1.6f);
    line(28, 30, 31, 24, accent, 1.6f);
    line(31, 24, 35, 24, accent, 1.6f);
    text(L10n(L"设备诊断", L"Device diagnostics"), MakeRect(Left, 5, 356, 43), ink, w.title.Get());
    {
        float ch = EaseOutCubic(w.hover_t[Close]);
        float cp = EaseOutCubic(w.press_t[Close]);
        if (ch > 0.01f || cp > 0.01f) {
            box(inset_rect(w.rect[Close], cp * 0.8f), WithAlpha(tint, ch * 0.85f + cp * 0.15f), 13.f);
        }
        focus_ring(Close, 13.f);
        auto xc = MixColor(sub, green, ch);
        line(375, 20, 383, 28, xc);
        line(375, 28, 383, 20, xc);
    }

    // Left 3-step vertical rail (strictly between node 1 and node 3, smoothly animated)
    auto j = w.job;
    bool pick = w.step == Pick, done = w.step >= Complete;
    int current = pick || w.step == Match ? 0 : done ? 2 : 1;
    wchar_t summary[192];
    swprintf(summary, ARRAYSIZE(summary), L"%ls  ·  %ls", Kind(w.kind),
             w.link ? Link(w.link) : L10n(L"自动识别", L"Automatic"));
    const wchar_t *titles[] = {
        pick ? L10n(L"设备类型", L"Device type") : summary,
        L10n(L"记录状态变化", L"Record changes"),
        L10n(L"诊断报告", L"Diagnostic report")
    };
    line(Rail, w.cy_cur[0], Rail, w.cy_cur[2], edge, 2.f);
    if (w.rail_cur > w.cy_cur[0] + 0.5f) {
        line(Rail, w.cy_cur[0], Rail, w.rail_cur, accent, 2.f);
    }
    for (int i = 0; i < 3; ++i) {
        float y = w.cy_cur[i];
        bool active = i == current;
        bool failed_node = w.step == Failed && i == 2;
        if (active) {
            box(MakeRect(Rail - 14, y - 14, Rail + 14, y + 14),
                failed_node ? MakeColor(1, 0.6f, 0.1f, 0.16f) : MakeColor(0.15f, 0.72f, 0.34f, 0.16f), 14.f);
        }
        auto badge = MakeRect(Rail - 10, y - 10, Rail + 10, y + 10);
        box(badge, failed_node ? warn : i <= current ? accent : edge, 10.f);
        if (failed_node) {
            text(L"!", badge, white, w.center.Get());
        } else if (i < current || w.step == Complete) {
            check_progress(Rail, y, 1.f, white, (w.step == Complete && i == 2) ? w.check_t : 1.f);
        } else {
            text(i == 0 ? L"1" : i == 1 ? L"2" : L"3", badge, active ? white : sub, w.center.Get());
        }
        float end = i == 0 ? (pick ? 154.f : 186.f) : 378.f;
        text(titles[i], MakeRect(Left, y - 13, end, y + 13), i > current ? sub : ink, w.label.Get());
    }

    float stage_e = EaseOutCubic(w.stage_t);
    float stage_y = (1.f - stage_e) * 10.f * w.stage_dir;

    auto choice = [&](int id, const wchar_t *name, int kind = -1) {
        float se = EaseOutCubic(w.sel_t[id]);
        float he = EaseOutCubic(w.hover_t[id]);
        float pe = EaseOutCubic(w.press_t[id]);
        auto r = inset_rect(w.rect[id], pe * 1.1f);
        r.top += stage_y;
        r.bottom += stage_y;
        float radius = kind < 0 ? 15.f : 10.f;
        auto fill = MixColor(MixColor(surface, surface_hov, he), tint, se);
        auto brd = MixColor(MixColor(edge, edge_soft, he), accent, se);
        box(r, WithAlpha(fill, stage_e), radius);
        box(r, WithAlpha(brd, stage_e), radius, true, LerpF(1.f, 1.4f, se));
        focus_ring(id, radius);
        if (kind >= 0) {
            auto gc = MixColor(MixColor(glyph_idle, green, he * 0.5f), green, se);
            b->SetColor(WithAlpha(gc, stage_e));
            DrawDeviceGlyph(w.factory.Get(), rt, b, kinds[kind], (r.left + r.right) * 0.5f, r.top + 21.f, 13.f);
            r.top += 32.f;
        }
        auto tc = MixColor(MixColor(ink, green, he * 0.45f), green, se);
        text(name, r, WithAlpha(tc, stage_e), w.segment.Get());
    };

    bool busy = IsBusy();
    const wchar_t *main = L10n(L"开始诊断", L"Start diagnostics");
    const wchar_t *other = nullptr;

    if (pick) {
        if (*j->req.model_hint || *j->req.brand_hint) {
            swprintf(summary, ARRAYSIZE(summary), L"%ls %ls", j->req.brand_hint, j->req.model_hint);
            text(summary, MakeRect(156, w.cy_cur[0] - 13, Right, w.cy_cur[0] + 13), sub, w.trailing.Get());
        }
        for (int i = 0; i < 8; ++i) choice(FirstKind + i, Kind(i), i);
        text(L10n(L"连接方式", L"Connection"),
             MakeRect(Left, 232 + stage_y, 260, 254 + stage_y), WithAlpha(ink, stage_e), w.label.Get());
        if (w.fixed_link) {
            auto pill = MakeRect(Left, 260 + stage_y, Left + 88, 290 + stage_y);
            box(pill, WithAlpha(tint, stage_e), 15.f);
            box(pill, WithAlpha(accent, stage_e), 15.f, true, 1.3f);
            text(Link(w.link), pill, WithAlpha(green, stage_e), w.segment.Get());
        } else {
            for (int i = 0; i < 5; ++i) choice(FirstLink + i, Link(i));
        }
    } else {
        bool matching = w.step == Match;
        float cardLeft = w.card_l, cardTop = w.card_t, cardBottom = w.card_b;
        float cardMid = (cardLeft + Right) * 0.5f;
        auto panel = MakeRect(cardLeft, cardTop, Right, cardBottom);
        box(panel, surface, 12.f);
        box(panel, edge, 12.f, true);

        bool showReading = ShowReading();
        bool good = w.step == Complete && !Read(j->limited);
        const wchar_t *heading = nullptr, *sub1 = nullptr, *sub2 = nullptr;
        wchar_t detail[160] = {};

        switch (w.step) {
        case Match:
            if (busy) {
                heading = w.pending == CAP_RESET ? L10n(L"正在停止记录", L"Stopping recording")
                                                  : L10n(L"正在记录连接状态", L"Recording connections");
                sub1 = L10n(L"请先保持连接", L"Keep the device connected");
            } else if (w.removed) {
                heading = (w.link == OCTANS_CONN_DONGLE_24G || w.link == OCTANS_CONN_NEARLINK)
                    ? L10n(L"请插回无线接收器", L"Plug the receiver back in")
                    : w.link == OCTANS_CONN_WIRED
                        ? L10n(L"请插回连接线", L"Plug the cable back in")
                        : w.link == OCTANS_CONN_BLUETOOTH
                            ? L10n(L"请重新连接蓝牙", L"Reconnect Bluetooth")
                            : L10n(L"请重新连接设备", L"Reconnect the device");
                sub1 = L10n(L"检测到重新连接后自动继续", L"Continues when reconnection is detected");
            } else {
                heading = (w.link == OCTANS_CONN_DONGLE_24G || w.link == OCTANS_CONN_NEARLINK)
                    ? L10n(L"拔下无线接收器，再插回", L"Unplug receiver, then replug")
                    : w.link == OCTANS_CONN_WIRED
                        ? L10n(L"拔下连接线，再插回", L"Unplug cable, then replug")
                        : w.link == OCTANS_CONN_BLUETOOTH
                            ? L10n(L"断开蓝牙，再重新连接", L"Disconnect, then reconnect")
                            : L10n(L"断开设备，再重新连接", L"Disconnect, then reconnect");
                sub1 = L10n(L"检测到重新连接后自动继续", L"Continues when reconnection is detected");
            }
            if (!busy) {
                if (!w.link && !w.removed)
                    sub1 = L10n(L"仅拔插目标设备的接收器、连接线或重连蓝牙", L"Replug its receiver or cable, or reconnect Bluetooth");
                sub2 = L10n(L"正在记录。若未自动继续，可跳过此步", L"If it doesn’t continue, skip to a full scan");
            }
            main = L10n(L"跳过并全面诊断", L"Skip to full scan");
            if (w.matched_once) other = L10n(L"返回", L"Back");
            break;
        case Normal:
            if (w.pending == CAP_BEGIN) {
                heading = j->broad ? L10n(L"正在全面诊断", L"Running full scan")
                                   : L10n(L"正在记录当前状态", L"Recording current state");
            } else {
                heading = L10n(L"已记录当前状态", L"Initial state recorded");
                sub1 = w.marked ? L10n(L"电量已保存，点击「下一步」继续", L"Reading saved. Click Next to continue")
                                : L10n(L"可对照官方驱动填写电量，点「记录」保存", L"Optional: enter the vendor app reading and save");
            }
            main = L10n(L"下一步", L"Next");
            break;
        case Off:
            heading = busy ? L10n(L"正在记录…", L"Recording…") : L10n(L"关闭设备电源", L"Turn off the device");
            if (!busy) sub1 = L10n(L"完成后点击「已关闭」", L"Click “Turned off” when done");
            main = L10n(L"已关闭", L"Turned off");
            other = L10n(L"跳过", L"Skip");
            break;
        case On:
            heading = busy ? L10n(L"正在记录…", L"Recording…") : L10n(L"重新打开并连接设备", L"Turn on and reconnect");
            if (!busy) sub1 = L10n(L"完成后点击「已连接」", L"Click “Reconnected” when done");
            main = L10n(L"已连接", L"Reconnected");
            other = L10n(L"跳过", L"Skip");
            break;
        case Plug:
            heading = busy ? L10n(L"正在记录…", L"Recording…")
                : !w.link ? L10n(L"插上或拔下连接线", L"Plug or unplug the cable")
                : Wired() ? L10n(L"插回连接线", L"Plug the cable back in")
                          : L10n(L"插入充电线", L"Plug in charging cable");
            main = !w.link ? L10n(L"已切换", L"Changed") : L10n(L"已插入", L"Plugged in");
            if (!busy) sub1 = !w.link ? L10n(L"完成后点击「已切换」", L"Click “Changed” when done")
                                      : L10n(L"完成后点击「已插入」", L"Click “Plugged in” when done");
            other = L10n(L"跳过", L"Skip");
            break;
        case Unplug:
            heading = busy ? L10n(L"正在记录…", L"Recording…")
                : !w.link ? L10n(L"恢复原来的连接", L"Restore the connection")
                : Wired() ? L10n(L"拔下连接线", L"Unplug the cable")
                          : L10n(L"拔掉充电线", L"Unplug charging cable");
            main = !w.link ? L10n(L"已恢复", L"Restored") : L10n(L"已拔掉", L"Unplugged");
            if (!busy) sub1 = !w.link ? L10n(L"完成后点击「已恢复」", L"Click “Restored” when done")
                                      : L10n(L"完成后点击「已拔掉」", L"Click “Unplugged” when done");
            other = L10n(L"跳过", L"Skip");
            break;
        case Extend:
            heading = w.pending == CAP_FINISH ? L10n(L"正在生成报告", L"Creating report")
                                              : L10n(L"可以生成报告了", L"Ready to create report");
            if (w.pending != CAP_FINISH) sub1 = L10n(L"点击「生成诊断报告」完成", L"Click “Create report” to finish");
            main = L10n(L"生成诊断报告", L"Create report");
            break;
        case Complete:
            heading = !good ? L10n(L"诊断报告已生成（部分）", L"Partial report ready")
                : j->broad ? L10n(L"全面诊断报告已生成", L"Full scan report ready")
                           : L10n(L"诊断报告已生成", L"Report ready");
            swprintf(detail, ARRAYSIZE(detail),
                     L10n(L"时长 %d:%02d  ·  %.1f KB", L"%d:%02d  ·  %.1f KB"),
                     w.seconds / 60, w.seconds % 60, j->length / 1024.0);
            sub1 = detail;
            if (*w.message) sub2 = w.message;
            else sub2 = L10n(L"可能包含其他外设信息，分享前请核对", L"Check for other devices before sharing");
            main = w.handler ? L10n(L"使用这份报告", L"Use report") : L10n(L"复制完整报告", L"Copy report");
            other = L10n(L"存到桌面", L"Save to desktop");
            break;
        default:
            heading = L10n(L"诊断失败", L"Diagnostics failed");
            sub1 = L10n(L"请检查连接后重试", L"Check connection and try again");
            main = L10n(L"关闭", L"Close");
            break;
        }

        // Vertically centered card body with smooth stage transition
        float bodyBottom = showReading ? 272.f : cardBottom;
        float radius = showReading ? 23.f : 30.f;
        float gap = showReading ? 12.f : 16.f;
        float subGap = showReading ? 24.f : 28.f;
        float blockH = radius * 2.f + gap + 26.f + (sub1 ? subGap : 0.f) + (sub2 ? 22.f : 0.f);
        float blockTop = cardTop + (bodyBottom - cardTop - blockH) * 0.5f + stage_y;
        float iconY = blockTop + radius;
        float headTop = blockTop + radius * 2.f + gap;
        float iconScale = LerpF(0.86f, 1.f, stage_e);

        auto iconColor = done && !good ? warn : green;
        float rScaled = radius * iconScale;
        box(MakeRect(cardMid - rScaled, iconY - rScaled, cardMid + rScaled, iconY + rScaled),
            WithAlpha(done && !good ? MakeColor(1, 0.6f, 0.1f, 0.13f) : tint, stage_e), rScaled);
        if (busy) {
            w.spinner = {Px(int(cardMid)-39), Px(int(iconY)-39), Px(int(cardMid)+40), Px(int(iconY)+40)};
            draw_spinner(cardMid, iconY, rScaled + 4.f, accent);
        }
        b->SetColor(WithAlpha(iconColor, stage_e));
        if (good) {
            check_progress(cardMid, iconY, 2.5f * iconScale, WithAlpha(iconColor, stage_e), w.check_t);
        } else if (done) {
            line(cardMid, iconY - 10, cardMid, iconY + 2, WithAlpha(iconColor, stage_e), 3.f);
            line(cardMid, iconY + 9, cardMid, iconY + 9.2f, WithAlpha(iconColor, stage_e), 3.f);
        } else {
            DrawDeviceGlyph(w.factory.Get(), rt, b, kinds[w.kind], cardMid, iconY,
                            (showReading ? 15.f : 20.f) * iconScale);
            if (!busy && w.step >= Off && w.step <= Unplug) {
                float bx = cardMid + 22.f * iconScale, by = iconY + 20.f * iconScale;
                box(MakeRect(bx - 12, by - 12, bx + 12, by + 12), WithAlpha(surface, stage_e), 12.f);
                box(MakeRect(bx - 10, by - 10, bx + 10, by + 10),
                    WithAlpha((w.step == Off || w.step == Unplug) ? badge_muted : accent, stage_e), 10.f);
                b->SetColor(WithAlpha(white, stage_e));
                if (w.step == Plug) DrawLightningBolt(w.factory.Get(), rt, b, bx, by, 6.f);
                else if (w.step == On) check_progress(bx, by, 1.f, WithAlpha(white, stage_e), 1.f);
                else line(bx - 4, by, bx + 4, by, WithAlpha(white, stage_e), 1.8f);
            }
        }

        text(heading, MakeRect(cardLeft + 12, headTop, Right - 12, headTop + 26.f),
             WithAlpha(ink, stage_e), w.heading.Get());
        if (sub1) {
            float subTop = headTop + (showReading ? 30.f : 34.f);
            text(sub1, MakeRect(cardLeft + 12, subTop, Right - 12, subTop + 20.f),
                 WithAlpha(sub, stage_e), w.center.Get());
        }
        if (sub2) {
            bool notice = !*w.message;
            float ma = notice ? stage_e : EaseOutCubic(w.mark_t) * stage_e;
            text(sub2, MakeRect(cardLeft + 12, headTop + 56.f, Right - 12, headTop + 76.f),
                 WithAlpha(notice ? sub : green, ma), w.segment.Get());
        }

        if (showReading) {
            bool bad = w.editing && _wtoi(w.digits) > 100;
            auto error = HexColor(dark ? 0xff8580 : 0xc3362b);
            auto field = w.rect[Reference];
            auto button = w.rect[Record];
            float ee = EaseOutCubic(w.edit_t);
            float re = EaseOutCubic(w.record_t);
            float me = EaseOutCubic(w.mark_t);
            float fh = EaseOutCubic(w.hover_t[Reference]);
            float rh = EaseOutCubic(w.hover_t[Record]);
            float rp = EaseOutCubic(w.press_t[Record]);

            line(Left + 16, 272.f, Right - 16, 272.f, WithAlpha(edge, stage_e), 1.f);
            if (bad || w.marked) {
                text(L10n(L"官方驱动电量", L"Official battery"),
                     MakeRect(Left + 16, 280, 214, 302), WithAlpha(ink, stage_e), w.label.Get());
                if (bad) {
                    text(L10n(L"请输入 0–100", L"Enter 0–100"),
                         MakeRect(Left + 16, 302, 214, 324), WithAlpha(error, me * stage_e), w.small.Get());
                } else {
                    swprintf(detail, ARRAYSIZE(detail), L10n(L"已记录 %d%%", L"Saved %d%%"), j->reference);
                    text(detail, MakeRect(Left + 16, 302, 214, 324),
                         WithAlpha(green, me * stage_e), w.small.Get());
                }
            } else {
                text(L10n(L"官方驱动电量", L"Official battery"),
                     MakeRect(Left + 16, 287, 214, 319), WithAlpha(ink, stage_e), w.label.Get());
            }

            auto fbg = MixColor(MixColor(bg, surface_hov, fh), surface, ee);
            auto fbrd = bad ? error : MixColor(MixColor(edge, edge_soft, fh), accent, ee);
            box(field, WithAlpha(fbg, stage_e), 8.f);
            box(field, WithAlpha(fbrd, stage_e), 8.f, true, LerpF(1.f, 1.4f, ee));
            focus_ring(Reference, 8.f);

            auto numRect = MakeRect(field.left + 4.f, field.top, field.right - 22.f, field.bottom);
            if (w.editing) {
                float tw = 0.f;
                text(w.digits, numRect, WithAlpha(ink, stage_e), w.action.Get(), &tw);
                float caret = (numRect.left + numRect.right + tw) * 0.5f + 2.f;
                if (caret > numRect.right - 2.f) caret = numRect.right - 2.f;
                line(caret, field.top + 9.f, caret, field.bottom - 9.f, bad ? error : green, 1.2f);
            } else {
                text(L10n(L"选填", L"Optional"), numRect, WithAlpha(sub, stage_e), w.segment.Get());
            }
            text(L"%", MakeRect(field.right - 22.f, field.top, field.right - 4.f, field.bottom),
                 WithAlpha(sub, stage_e), w.center.Get());

            auto rbtn = inset_rect(button, rp * 0.9f);
            auto rbg = MixColor(bg, MixColor(tint, primary_bg, rh * 0.16f + rp * 0.12f), re);
            auto rtx = MixColor(sub, green, re);
            box(rbtn, WithAlpha(rbg, stage_e), 8.f);
            if (re > 0.05f) box(rbtn, WithAlpha(accent, re * 0.45f * stage_e), 8.f, true);
            text(L10n(L"记录", L"Record"), rbtn, WithAlpha(rtx, stage_e), w.segment.Get());
        }

        if (!matching && !done) {
            swprintf(detail, ARRAYSIZE(detail), L10n(L"记录中  %02d:%02d", L"Recording  %02d:%02d"),
                     w.seconds / 60, w.seconds % 60);
            text(detail, MakeRect(246, w.cy_cur[1] - 13, Right, w.cy_cur[1] + 13), green, w.trailing.Get());
            if (*w.target) text(w.target, MakeRect(188, w.cy_cur[0] - 13, Right, w.cy_cur[0] + 13), sub, w.trailing.Get());
        }
    }

    if (busy) {
        main = w.pending == CAP_FINISH ? L10n(L"正在生成报告…", L"Creating report…")
             : w.pending == CAP_RESET  ? L10n(L"正在返回…", L"Going back…")
                                       : L10n(L"正在记录…", L"Recording…");
    }
    if (other && w.rect[Secondary].right) {
        float sh = EaseOutCubic(w.hover_t[Secondary]);
        float sp = EaseOutCubic(w.press_t[Secondary]);
        auto sr = inset_rect(w.rect[Secondary], sp * 1.1f);
        auto sbg = MixColor(surface, tint, sh * 0.7f + sp * 0.3f);
        auto sbrd = MixColor(edge_soft, accent, sh * 0.65f + sp * 0.35f);
        box(sr, sbg, 10.f);
        box(sr, sbrd, 10.f, true);
        if (!busy) focus_ring(Secondary, 10.f);
        text(other, sr, busy ? sub : green, w.center.Get());
    }
    {
        float ph = EaseOutCubic(w.hover_t[Primary]);
        float pp = EaseOutCubic(w.press_t[Primary]);
        auto pr = inset_rect(w.rect[Primary], busy ? 0.f : pp * 1.1f);
        auto pbg = busy ? primary_dis
                        : MixColor(MixColor(primary_bg, primary_hov, ph), primary_prs, pp);
        box(pr, pbg, 10.f);
        if (!busy) focus_ring(Primary, 10.f);

        bool enter_ready = !busy && w.step != Match && (w.focus == None || w.focus == Primary);
        float cap_a = enter_ready ? (1.f - EaseOutCubic(w.edit_t)) : 0.f;
        if (cap_a > 0.02f) {
            ComPtr<IDWriteTextLayout> mlay;
            float lw = 0.f;
            if (SUCCEEDED(w.write->CreateTextLayout(main, UINT32(wcslen(main)), w.action.Get(),
                    pr.right - pr.left, pr.bottom - pr.top, mlay.Put()))) {
                DWRITE_TEXT_METRICS tm{};
                if (SUCCEEDED(mlay->GetMetrics(&tm))) lw = tm.width;
            }
            const float capW = 50.f, capH = 20.f, gap = 8.f;
            float extra = (gap + capW) * cap_a;
            float gx = (pr.left + pr.right - (lw + extra)) * 0.5f;
            text(main, MakeRect(gx - 2.f, pr.top, gx + lw + 2.f, pr.bottom), white, w.action.Get());

            float capL = gx + lw + gap;
            float capT = (pr.top + pr.bottom - capH) * 0.5f - 0.5f;
            auto capBase = MakeRect(capL, capT + 1.8f, capL + capW, capT + capH + 1.8f);
            auto capTop  = MakeRect(capL, capT, capL + capW, capT + capH);
            box(capBase, MakeColor(0.f, 0.22f, 0.08f, 0.32f * cap_a), 5.f);
            box(capTop, MakeColor(1.f, 1.f, 1.f, 0.20f * cap_a), 5.f);
            box(capTop, MakeColor(1.f, 1.f, 1.f, 0.55f * cap_a), 5.f, true, 1.f);
            auto kc = MakeColor(1.f, 1.f, 1.f, 0.95f * cap_a);
            text(L"Enter", MakeRect(capL + 4.f, capT, capL + 35.f, capT + capH), kc, w.keycap.Get());
            float cx = capL + 41.f, cy = capT + capH * 0.5f;
            line(cx + 3.2f, cy - 2.8f, cx + 3.2f, cy + 1.3f, kc, 1.25f);
            line(cx + 3.2f, cy + 1.3f, cx - 3.2f, cy + 1.3f, kc, 1.25f);
            line(cx - 3.2f, cy + 1.3f, cx - 1.0f, cy - 0.9f, kc, 1.25f);
            line(cx - 3.2f, cy + 1.3f, cx - 1.0f, cy + 3.5f, kc, 1.25f);
        } else {
            text(main, pr, busy ? primary_dt : white, w.action.Get());
        }
    }

    if (rt->EndDraw() == D2DERR_RECREATE_TARGET) { w.rt.Reset(); Repaint(); }
}

void Views() {
    auto &state = GetState();
    auto j = w.job;
    AcquireSRWLockExclusive(&j->view_lock);
    j->view_count = state.device_count < ARRAYSIZE(j->views) ? state.device_count : ARRAYSIZE(j->views);
    memcpy(j->views, state.devices, j->view_count * sizeof(*state.devices));
    ReleaseSRWLockExclusive(&j->view_lock);
}

void Request(int cmd, bool skip = false) {
    auto j = w.job;
    w.pending = cmd;
    j->skipped = skip;
    Views();
    InterlockedExchange(&j->command, cmd);
    SetEvent(j->wake);
    if (!SilentHotplug()) {
        if (cmd != CAP_MARK) BeginStage(1.f);
        Layout();
    }
}

void Save() {
    // The shell save dialog keeps Explorer extensions resident in the tray process.
    wchar_t desktop[MAX_PATH], path[MAX_PATH + 64];
    wcscpy_s(w.message, L10n(L"桌面保存失败，请复制报告", L"Couldn’t save. Copy instead."));
    w.mark_t = 0.f;
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_DESKTOPDIRECTORY, nullptr, SHGFP_TYPE_CURRENT, desktop))) {
        KickAnim();
        return;
    }
    SYSTEMTIME t;
    GetLocalTime(&t);
    swprintf(path, ARRAYSIZE(path), L"%ls\\Octans-Diagnostics-%04u%02u%02u-%02u%02u%02u-%03u.txt",
             desktop, t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
    HANDLE file = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) { KickAnim(); return; }
    DWORD n = 0;
    bool ok = WriteFile(file, w.job->report, DWORD(w.job->length), &n, nullptr) && n == w.job->length;
    CloseHandle(file);
    if (ok) wcscpy_s(w.message, L10n(L"已保存到桌面", L"Saved to desktop"));
    else DeleteFileW(path);
    KickAnim();
}

void StartCapture(int mode) {
    auto j = w.job;
    KillTimer(w.hwnd, TimerHotplug);
    w.rescan = false;
    w.removed = false;
    w.matched_once = false;
    j->broad = mode;
    if (mode) {
        wcscpy_s(w.target, L10n(L"全面诊断", L"Full scan"));
    } else {
        const auto &target = j->choices[j->selected];
        wcscpy_s(w.target, target.name);
        if (!w.link) {
            for (int i = 1; i <= OCTANS_CONN_NEARLINK; ++i)
                if (target.conns == (1u << i)) w.link = i;
            j->req.conn_hint = uint8_t(w.link);
        }
    }
    w.step = Normal;
    Request(CAP_BEGIN);
}

void BackToPick() {
    KillTimer(w.hwnd, TimerHotplug);
    w.rescan = false;
    w.matched_once = false;
    w.removed = false;
    Request(CAP_RESET);
}

void Tick() {
    auto j = w.job;
    Views();
    LONG64 io = InterlockedCompareExchange64(&j->io_start, 0, 0);
    if (io && GetTickCount64() >= ULONGLONG(io) + 5000) CancelSynchronousIo(j->thread);
    int seconds = j->started ? int((GetTickCount64() - j->started) / 1000) : 0;
    if (seconds != w.seconds) { w.seconds = seconds; if (w.step != Match) Repaint(); }
    if (WaitForSingleObject(j->thread, 0) == WAIT_OBJECT_0) {
        w.editing = false;
        w.step = j->length ? Complete : Failed;
        w.pending = 0;
        KillTimer(w.hwnd, TimerPoll);
        KillTimer(w.hwnd, TimerHotplug);
        BeginStage(1.f);
        Layout();
        return;
    }
    if (!w.pending || Read(j->command)) return;
    int cmd = w.pending;
    bool was_silent = SilentHotplug();
    w.pending = 0;
    if (cmd == CAP_RESET) {
        w.rescan = false;
        w.step = Pick;
        w.seconds = 0;
        j->started = 0;
        w.target[0] = 0;
        BeginStage(-1.f);
    } else if (cmd == CAP_LIST) {
        int queued = w.queued;
        w.queued = 0;
        if (queued == Secondary) { BackToPick(); return; }
        if (queued == Primary) { StartCapture(DIAG_BROAD_MANUAL); return; }
        bool changed = w.removed != !!j->removed;
        w.removed = !!j->removed;
        bool initial = !w.matched_once;
        w.matched_once = true;
        if (w.rescan) {
            w.rescan = false;
            if (initial) Layout();
            Request(CAP_LIST);
            return;
        }
        if (!initial && j->arrived) {
            StartCapture(j->selected >= 0 && j->selected < j->count ? DIAG_TARGETED : DIAG_BROAD_RECONNECT);
            return;
        }
        if (was_silent) {
            if (changed) BeginStage(1.f);
            return;
        }
        BeginStage(1.f);
    } else if (cmd == CAP_MARK) {
        w.marked = true;
        w.mark_t = 0.f;
        KickAnim();
        return;
    } else if (cmd == CAP_BEGIN) {
        BeginStage(1.f);
    } else if (cmd == CAP_OFF && !j->skipped) {
        w.step = On;
        BeginStage(1.f);
    } else if (cmd == CAP_OFF || cmd == CAP_ON) {
        w.step = Wired() ? Unplug : Plug;
        BeginStage(1.f);
    } else if (cmd == CAP_CABLE || cmd == CAP_UNPLUG) {
        if (j->skipped || (cmd == CAP_CABLE) == Wired()) w.step = Extend;
        else w.step = Wired() ? Plug : Unplug;
        BeginStage(1.f);
    }
    Layout();
}

void Action(int id) {
    if (id == Close) { DestroyWindow(w.hwnd); return; }
    if (!id || !w.rect[id].right) return;
    if (SilentHotplug() && (id == Primary || id == Secondary)) {
        w.queued = id;
        KickAnim();
        return;
    }
    if (w.pending) return;
    auto j = w.job;
    if (id == Reference) {
        w.editing = true;
        w.focus = Reference;
        KickAnim();
        return;
    }
    if (id == Record) {
        if (!CanRecord()) return;
        j->reference = _wtoi(w.digits);
        CancelReading();
        Request(CAP_MARK);
        return;
    }
    CancelReading();
    bool skip = id == Secondary;
    if (w.step == Pick && id < FirstLink) {
        w.kind = id - FirstKind;
        KickAnim();
    } else if (w.step == Pick && id < Reference) {
        w.link = id - FirstLink;
        KickAnim();
    } else if (w.step == Match && skip) {
        BackToPick();
    } else if (w.step == Match) {
        StartCapture(DIAG_BROAD_MANUAL);
    } else if (w.step == Pick) {
        j->selected = -2;
        j->removed = j->arrived = 0;
        j->event_head = j->event_count = j->event_lost = 0;
        j->started = GetTickCount64();
        j->broad = DIAG_BROAD_MANUAL;
        j->category = kinds[w.kind];
        j->req.conn_hint = uint8_t(w.link);
        w.removed = false;
        w.matched_once = false;
        w.step = Match;
        Request(CAP_LIST);
    } else if (w.step == Normal) {
        w.step = Off;
        w.marked = false;
        BeginStage(1.f);
        Layout();
    } else if (w.step == Extend) {
        Request(CAP_FINISH);
    } else if (w.step < Extend) {
        Request(w.step - Off + CAP_OFF, skip);
    } else if (w.step == Complete && skip) {
        Save();
    } else if (w.step == Complete && !w.handler) {
        bool copied = FeedbackCopyUtf8(w.hwnd, j->report);
        wcscpy_s(w.message, copied ? L10n(L"完整报告已复制", L"Full report copied")
                                   : L10n(L"剪贴板正忙，请重试", L"Clipboard busy. Try again."));
        w.mark_t = 0.f;
        KickAnim();
    } else {
        w.result = w.step == Complete ? 0 : -1;
        DestroyWindow(w.hwnd);
        return;
    }
}

int HitTest(LPARAM lp) {
    float x = GET_X_LPARAM(lp) * 96.f / w.dpi, y = GET_Y_LPARAM(lp) * 96.f / w.dpi;
    for (int id = Close; id > 0; --id) {
        if (id == Record && !CanRecord()) continue;
        auto r = w.rect[id];
        if (x >= r.left && x < r.right && y >= r.top && y < r.bottom &&
            (!w.pending || SilentHotplug() || id == Close)) return id;
    }
    return None;
}

void Key(WPARAM key) {
    if (key == VK_ESCAPE) {
        if (w.editing) CancelReading();
        else Action(Close);
        return;
    }
    if (w.pending && !SilentHotplug()) return;
    if (w.editing) {
        size_t n = wcslen(w.digits);
        if (key == VK_RETURN) { Action(Record); return; }
        if (key == VK_BACK && n) w.digits[n - 1] = 0;
        if (key >= VK_NUMPAD0 && key <= VK_NUMPAD9) key += '0' - VK_NUMPAD0;
        if (key >= '0' && key <= '9' && n < 3) {
            w.digits[n] = wchar_t(key);
            w.digits[n + 1] = 0;
        }
        if (key != VK_TAB) { KickAnim(); return; }
        CancelReading();
        w.focus = Reference;
    }
    if (key == VK_TAB || key == VK_RIGHT || key == VK_DOWN || key == VK_LEFT || key == VK_UP) {
        int d = key == VK_LEFT || key == VK_UP || (key == VK_TAB && GetKeyState(VK_SHIFT) < 0) ? -1 : 1;
        do w.focus = (w.focus + d + End) % End; while (!w.rect[w.focus].right || w.focus == Record);
        Repaint();
    } else if (key == VK_RETURN || key == VK_SPACE) {
        Action(w.focus ? w.focus : Primary);
    }
}

LRESULT CALLBACK Proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE: {
        w.hwnd = hwnd;
        w.job->notify = hwnd;
        DEV_BROADCAST_DEVICEINTERFACE_W filter{};
        filter.dbcc_size = sizeof(filter);
        filter.dbcc_devicetype = DBT_DEVTYP_DEVICEINTERFACE;
        HidD_GetHidGuid(&filter.dbcc_classguid);
        w.notify = RegisterDeviceNotificationW(hwnd, &filter, DEVICE_NOTIFY_WINDOW_HANDLE);
        DisableWindowIme(hwnd);
        SnapAnim();
        Layout();
        if (!Resources() || !SetTimer(hwnd, TimerPoll, 200, nullptr)) return -1;
        return 0;
    }
    case WM_DPICHANGED: {
        auto r = reinterpret_cast<RECT *>(lp);
        w.dpi = HIWORD(wp);
        w.rt.Reset();
        SetWindowPos(hwnd, nullptr, r->left, r->top, Px(Width), Px(Height), SWP_NOZORDER);
        SetPopupCorners(hwnd, Px(Width), Px(Height), w.dpi, false);
        Repaint();
        return 0;
    }
    case WM_ERASEBKGND: return 1;
    case WM_PRINTCLIENT: Paint(reinterpret_cast<HDC>(wp)); return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hwnd, &ps);
        Paint(dc, &ps.rcPaint);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_MOUSEMOVE: {
        int id = HitTest(lp);
        if (id != w.hover) {
            w.hover = id;
            TRACKMOUSEEVENT t{sizeof(t), TME_LEAVE, hwnd, 0};
            TrackMouseEvent(&t);
            KickAnim();
        }
        SetCursor(LoadCursorW(nullptr, id == Reference ? IDC_IBEAM : id ? IDC_HAND : IDC_ARROW));
        return 0;
    }
    case WM_MOUSELEAVE:
        if (w.hover != None) { w.hover = None; KickAnim(); }
        return 0;
    case WM_ACTIVATE:
        if (LOWORD(wp) == WA_INACTIVE) CancelReading();
        break;
    case WM_KILLFOCUS:
    case WM_CANCELMODE:
        CancelReading();
        break;
    case WM_LBUTTONDOWN:
        w.focus = None;
        w.pressed = HitTest(lp);
        if (w.pressed != Reference && w.pressed != Record) CancelReading();
        if (w.pressed) { SetCapture(hwnd); KickAnim(); }
        else if (GET_Y_LPARAM(lp) < Px(45)) SendMessageW(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
        return 0;
    case WM_CAPTURECHANGED:
        if (w.pressed != None) { w.pressed = None; KickAnim(); }
        return 0;
    case WM_LBUTTONUP: {
        int id = w.pressed;
        w.pressed = None;
        if (GetCapture() == hwnd) ReleaseCapture();
        if (id) KickAnim();
        if (id && id == HitTest(lp)) Action(id);
        return 0;
    }
    case WM_KEYDOWN:
        if (!(lp & (1L << 30)) || wp == VK_BACK || wp == VK_TAB) Key(wp);
        return 0;
    case WM_OCTANS_CAPTURE_READY:
        if (w.pending && w.step > Pick && w.step < Complete) Tick();
        return 0;
    case WM_DEVICECHANGE: {
        if (w.step <= Pick || w.step >= Complete || w.pending == CAP_RESET) return TRUE;
        auto j = w.job;
        if ((wp == DBT_DEVICEARRIVAL || wp == DBT_DEVICEREMOVECOMPLETE) && lp) {
            auto dev = reinterpret_cast<const DEV_BROADCAST_DEVICEINTERFACE_W *>(lp);
            if (dev->dbcc_devicetype != DBT_DEVTYP_DEVICEINTERFACE || dev->dbcc_size < sizeof(*dev))
                return TRUE;
            size_t cap = (dev->dbcc_size - offsetof(DEV_BROADCAST_DEVICEINTERFACE_W, dbcc_name)) / sizeof(wchar_t);
            size_t len = wcsnlen(dev->dbcc_name, cap);
            AcquireSRWLockExclusive(&j->event_lock);
            if (j->event_count < ARRAYSIZE(j->events) && len < cap && len < ARRAYSIZE(j->events[0].path)) {
                auto &ev = j->events[(j->event_head + j->event_count++) % ARRAYSIZE(j->events)];
                ev.tick = GetTickCount64();
                ev.arrival = wp == DBT_DEVICEARRIVAL;
                memcpy(ev.path, dev->dbcc_name, (len+1)*sizeof(wchar_t));
            } else ++j->event_lost;
            ReleaseSRWLockExclusive(&j->event_lock);
            if (w.step == Match) {
                if (w.pending) w.rescan = true;
                else Request(CAP_LIST);
            } else {
                InterlockedExchange(&j->rescan, 1);
                SetEvent(j->wake);
            }
        } else if (wp == DBT_DEVNODES_CHANGED) {
            SetTimer(hwnd, TimerHotplug, w.step == Match ? 250 : 400, nullptr);
        }
        return TRUE;
    }
    case WM_TIMER:
        if (wp == TimerAnim) {
            StepAnim();
        } else if (wp == TimerHotplug) {
            KillTimer(hwnd, TimerHotplug);
            if (w.step == Match) {
                if (w.pending == CAP_RESET) return 0;
                if (w.pending) w.rescan = true;
                else Request(CAP_LIST);
            } else if (w.step > Match && w.step < Complete) {
                InterlockedExchange(&w.job->rescan, 1);
                SetEvent(w.job->wake);
            }
        } else if (wp == TimerPoll && w.step > Pick && w.step < Complete) {
            Tick();
        }
        return 0;
    case WM_CLOSE: DestroyWindow(hwnd); return 0;
    case WM_DESTROY:
        if (w.notify) UnregisterDeviceNotification(w.notify);
        StopAnim();
        KillTimer(hwnd, TimerPoll);
        KillTimer(hwnd, TimerHotplug);
        if (w.job && w.job->thread && WaitForSingleObject(w.job->thread, 0) != WAIT_OBJECT_0) {
            InterlockedExchange(&w.job->cancel, 1);
            SetEvent(w.job->wake);
            CancelSynchronousIo(w.job->thread);
        }
        if (w.parent && IsWindow(w.parent)) EnableWindow(w.parent, TRUE);
        return 0;
    case WM_NCDESTROY: {
        StopAnim();
        Wizard old = static_cast<Wizard &&>(w);
        w = {};
        auto job = old.job;
        if (job->thread) CloseHandle(job->thread);
        if (old.handler && IsWindow(old.parent))
            old.handler(old.result, old.result ? nullptr : job->report, old.result ? 0 : job->length);
        octans_capture_release(job);
        if (old.standalone) GetState().ops.request_quit(GetState().backend_ctx);
        else if (GetState().initialized) {
            if (old.step == Pick) ScheduleIdleCleanup(400);
            else ScheduleDiagnosticCleanup();
        }
        break;
    }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}
}

bool OpenDiagnostics(HWND parent, const octans_diag_request_t &req, DiagnosticHandler ready, HMONITOR monitor) {
    if (w.hwnd) { ShowWindow(w.hwnd, SW_RESTORE); SetForegroundWindow(w.hwnd); return !ready; }
    auto &st = GetState();
    if (!st.ops.request_diagnostics) return false;
    if (st.demo_hooks.on_action && ready) return RequestDiagnostic(req, ready);
    auto j = static_cast<octans_capture_t *>(HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(octans_capture_t)));
    if (!j) return false;
    j->req = req;
    j->req.struct_size = sizeof(*j);
    j->req.kind = OCTANS_DIAG_CAPTURE;
    j->monitor = st.host_hwnd != nullptr;
    j->refs = 1;
    j->wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!j->wake || st.ops.request_diagnostics(st.backend_ctx, &j->req) != 0 || !j->thread) {
        octans_capture_release(j);
        return false;
    }
    w.job = j;
    w.parent = parent;
    w.result = -2;
    w.link = req.conn_hint <= OCTANS_CONN_NEARLINK ? req.conn_hint : 0;
    w.fixed_link = parent && w.link;
    POINT pt{};
    GetCursorPos(&pt);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (!monitor || !GetMonitorInfoW(monitor, &mi)) {
        monitor = parent ? MonitorFromWindow(parent, MONITOR_DEFAULTTONEAREST) : MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
        GetMonitorInfoW(monitor, &mi);
    }
    auto area = mi.rcWork;
    w.dpi = GetMonitorDpiSafe(monitor, parent);
    while ((Px(Height) > area.bottom - area.top || Px(Width) > area.right - area.left) && w.dpi > 80) w.dpi -= 4;
    WNDCLASSW cls{};
    cls.hInstance = GetModuleHandleW(nullptr);
    cls.lpszClassName = L"OctansDiagnosticsWnd";
    cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    cls.hIcon = LoadIconW(cls.hInstance, MAKEINTRESOURCEW(101));
    cls.lpfnWndProc = Proc;
    RegisterClassW(&cls);
    DWORD style = WS_POPUP;
    int width = Px(Width), height = Px(Height);
    auto win = CreateWindowExW(parent ? 0 : WS_EX_APPWINDOW, cls.lpszClassName,
        L10n(L"Octans 设备诊断", L"Octans Diagnostics"), style,
        (area.left + area.right - width) / 2, (area.top + area.bottom - height) / 2,
        width, height, parent, nullptr, cls.hInstance, nullptr);
    if (!win) {
        if (w.job) {
            InterlockedExchange(&j->cancel, 1);
            SetEvent(j->wake);
            CloseHandle(j->thread);
            octans_capture_release(j);
            w = {};
        }
        return false;
    }
    w.handler = ready;
    w.standalone = !st.host_hwnd;
    if (parent) EnableWindow(parent, FALSE);
    SetPopupCorners(win, width, height, w.dpi, false);
    FadePopup(win, true);
    SetForegroundWindow(win);
    SetFocus(win);
    return true;
}

void CancelDiagnostics(DiagnosticHandler ready) {
    if (ready) DiscardDiagnostic(ready);
    if (w.hwnd && (!ready || ready == w.handler)) {
        w.handler = nullptr;
        DestroyWindow(w.hwnd);
    }
}
} // namespace octans_ui
