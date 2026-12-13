#include "ui_agent_dlg.h"
#include "ui_diagnostics.h"
#include "ui_feedback_send.h"
#include "ui_fonts.h"
#include "ui_i18n.h"
#include "ui_menu.h"
#include "ui_theme.h"
#include "octans_agent_prompt.h"
#include "octans_fb_fmt.h"
#include <windowsx.h>
#include <mmsystem.h>

namespace octans_ui {

void DrawAgentGlyph(ID2D1RenderTarget *rt, ID2D1SolidColorBrush *brush, ID2D1StrokeStyle *stroke, float x, float y) {
    for (int sign = -1; sign <= 1; sign += 2) {
        auto tip = MakePt(x + sign * 7, y);
        for (int dy = -4; dy <= 4; dy += 8)
            rt->DrawLine(tip, MakePt(x + sign * 3, y + dy), brush, 1.4f, stroke);
    }
    rt->DrawLine(MakePt(x - 1.4f, y + 6), MakePt(x + 1.4f, y - 6), brush, 1.3f, stroke);
}

namespace {

constexpr int Width = 350, SummaryHeight = 410;
constexpr int PreviewChunk = 24 * 1024;
constexpr int CardHeight = 208, FoldedStride = 50;
constexpr int FormHeight = 116 + CardHeight + 112;
constexpr int MaxHeight = FormHeight + FoldedStride * 2;
enum Step { Devices, Scanning, Preview };
enum Hit { None, Brand, Model, Radio, Bluetooth, Wired, NearLink, Add, Prev, Next, Remove,
           Card0, Card1, Card2, Scan, Review, Back, Again, Copy, Close, End };

struct AgentPage {
    HWND hwnd = {}, edits[3] = {};
    WNDPROC edit_proc = {};
    HFONT font = {};
    UINT dpi = 96;
    Step step = Devices;
    int index = 0, first = 0, count = 1;
    int height = FormHeight, height_from = FormHeight;
    float offset = 0, offset_from = 0;
    ULONGLONG resize_start = 0;
    D2D1_RECT_F cards[3] = {};
    D2D1_RECT_F track = {};
    bool loading = false;
    wchar_t *prompt = nullptr;
    int chars = 0, part = 0;
    int Parts() const { return (chars + PreviewChunk - 1) / PreviewChunk; }
    octans_agent_device_t devices[OCTANS_AGENT_MAX] = {};
    D2D1_RECT_F rect[End] = {};
    int hover = None, pressed = None, focus = None;
    StrId message = STR_COUNT;
    ULONGLONG start = 0;
    int scanned = 0;
    bool limited = false;
    bool animate = false, timer_period = false;
    unsigned hid = 0, bt = 0, pads = 0;
    float progress = 1, previous = 1;
    float from = 0, selected = 0;
    ComPtr<ID2D1Factory> factory;
    ComPtr<ID2D1DCRenderTarget> rt;
    ComPtr<IDWriteFactory> write;
    ComPtr<IDWriteTextFormat> title, label, center, small, segment;
    ComPtr<ID2D1StrokeStyle> stroke;
};

AgentPage page;

int Px(int dip) { return MulDiv(dip, page.dpi, 96); }
void Repaint() { InvalidateRect(page.hwnd, nullptr, FALSE); }

bool Resources() {
    auto &s = page;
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
        auto format = [&](ComPtr<IDWriteTextFormat> &f, float size, bool center) {
            return CreateOctansTextFormat(s.write.Get(), size > 14 ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_REGULAR,
                size, center ? DWRITE_TEXT_ALIGNMENT_CENTER : DWRITE_TEXT_ALIGNMENT_LEADING,
                DWRITE_FONT_STRETCH_NORMAL, true, f);
        };
        if (!format(s.title, 14.5f, false) || !format(s.label, 12.5f, false) || !format(s.center, 12.f, true) ||
            !format(s.small, 11.f, false) || !format(s.segment, 11.2f, true)) return false;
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

ULONGLONG AnimationMs() {
    LARGE_INTEGER now, freq;
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&freq);
    return static_cast<ULONGLONG>(1000.0 * now.QuadPart / freq.QuadPart);
}

void StopAnimation() {
    if (page.animate) KillTimer(page.hwnd, 1);
    if (page.timer_period) timeEndPeriod(1);
    page.animate = page.timer_period = false;
}

void Animate() {
    auto &s = page;
    s.start = AnimationMs();
    if (!ClientAnimationsEnabled()) StopAnimation();
    else if (!s.animate && SetTimer(s.hwnd, 1, 10, nullptr)) {
        s.timer_period = timeBeginPeriod(1) == TIMERR_NOERROR;
        s.animate = true;
    }
    s.previous = s.progress;
    s.from = s.selected;
    Repaint();
}

int VisibleCards() { return page.count < 3 ? page.count : 3; }
int TargetHeight() {
    if (page.step != Devices) return SummaryHeight;
    return FormHeight + (VisibleCards()-1)*FoldedStride - (page.count == OCTANS_AGENT_MAX ? 46 : 0);
}
bool Pending() { return page.step == Scanning && page.message == STR_AGENT_WAIT; }

bool Enabled(int id) {
    return page.rect[id].right && !(Pending() && (id == Scan || id == Again));
}

int MissingField(const octans_agent_device_t &d) {
    if (!octans_agent_field(nullptr, d.brand)) return Brand;
    return octans_agent_field(nullptr, d.model) ? None : Model;
}

void Paint(HDC dc) {
    auto &s = page;
    RECT rc;
    GetClientRect(s.hwnd, &rc);
    if (!Resources() || FAILED(s.rt->BindDC(dc, &rc))) return;
    auto rt = s.rt.Get();
    ComPtr<ID2D1SolidColorBrush> brush;
    if (FAILED(rt->CreateSolidColorBrush(HexColor(0), brush.Put()))) return;
    auto b = brush.Get();
    auto pal = GetThemePalette(GetState().is_dark);
    const bool dark = pal.is_dark;
    auto bg = HexColor(dark ? 0x1c1c20 : 0xf3f4f7);
    auto surface = HexColor(dark ? 0x29292c : 0xffffff);
    auto edge = HexColor(dark ? 0x404045 : 0xe5e5e8);
    auto accent = HexColor(dark ? 0x30d158 : 0x34c759);
    auto ink = pal.text_primary, sub = pal.text_secondary;
    auto box = [&](D2D1_RECT_F r, D2D1_COLOR_F c, float radius, bool line = false) {
        b->SetColor(c);
        auto rr = MakeRoundedRect(r, radius, radius);
        if (line) rt->DrawRoundedRectangle(rr, b, 1);
        else rt->FillRoundedRectangle(rr, b);
    };
    auto text = [&](const wchar_t *str, D2D1_RECT_F r, D2D1_COLOR_F c, IDWriteTextFormat *fmt = nullptr) {
        b->SetColor(c);
        rt->DrawText(str, static_cast<UINT32>(wcslen(str)), fmt ? fmt : s.center.Get(), r, b, D2D1_DRAW_TEXT_OPTIONS_CLIP);
    };
    auto line = [&](float x, float y, float x2, float y2, D2D1_COLOR_F c, float w = 1) {
        b->SetColor(c);
        rt->DrawLine(MakePt(x,y), MakePt(x2,y2), b, w);
    };
    auto card = [&](D2D1_RECT_F r) {
        if (!dark) box(MakeRect(r.left,r.top+2,r.right,r.bottom+2), MakeColor(0,0,0,.035f), 10);
        box(r, surface, 10);
        box(r, edge, 10, true);
    };
    auto hover = [&](int id, float radius) {
        if (s.hover != id && s.pressed != id) return;
        const float alpha = s.pressed == id ? .14f : dark ? .09f : .055f;
        box(s.rect[id], dark ? MakeColor(1,1,1,alpha) : MakeColor(0,0,0,alpha), radius);
    };
    auto button = [&](int id, StrId str, bool primary = false) {
        auto r = s.rect[id];
        if (!r.right) return;
        if (Pending() && id != Back) {
            box(r, primary ? HexColor(dark ? 0x244d33 : 0xd6efdf) : surface, 9);
            text(Tr(str), r, sub);
            return;
        }
        if (primary) {
            box(r, accent, 9);
            if (s.hover == id || s.pressed == id)
                box(r, MakeColor(0,0,0,s.pressed == id ? .16f : .065f), 9);
        } else {
            if (id == Add) card(r);
            else box(r, surface, 9);
            hover(id, 9);
        }
        text(Tr(str), r, primary ? HexColor(0x092d12) : ink);
    };
    auto linkName = [](unsigned link) {
        return Tr(link == 3 ? STR_CONN_NEARLINK : StrId(STR_FB_CONN_24G+link));
    };
    const auto elapsed = AnimationMs() - s.start;
    const float u = s.animate ? ClampF(elapsed / 155.f, 0, 1) : 1;
    const float t = 1 - (1-u)*(1-u)*(1-u);
    rt->BeginDraw();
    rt->Clear(bg);
    box(MakeRect(.5f,.5f,Width-.5f,s.height-.5f), edge, 8, true);
    b->SetColor(accent);
    DrawAgentGlyph(rt, b, s.stroke.Get(), 23, 24);
    text(Tr(STR_AGENT_TITLE), MakeRect(37,6,304,42), ink, s.title.Get());
    hover(Close, 13);
    line(319,20,327,28,sub,1.4f);
    line(319,28,327,20,sub,1.4f);
    s.progress = LerpF(s.previous, s.step+1.f, t);
    for (int i = 0; i < 3; ++i) {
        float x = 16 + 108.f*i;
        box(MakeRect(x,47,x+102,50), edge, 1.5f);
        float fill = ClampF(s.progress-i, 0, 1);
        if (fill > 0) box(MakeRect(x,47,x+102*fill,50), accent, 1.5f);
    }
    const StrId headings[] = {STR_AGENT_FIRST, STR_AGENT_SCAN, STR_AGENT_PROMPT};
    text(Tr(headings[s.step]), MakeRect(17,60,268,86), ink, s.title.Get());
    StrId hint = s.step == Devices ? STR_AGENT_HINT : s.step == Scanning ? STR_AGENT_LOCAL : STR_AGENT_READY;
    if (s.message == STR_AGENT_EMPTY || s.message == STR_AGENT_DONE || s.message == STR_AGENT_BUSY) hint = s.message;
    text(Tr(hint), MakeRect(17,84,336,107), hint == STR_AGENT_EMPTY || hint == STR_AGENT_BUSY ? pal.ring_low : sub, s.label.Get());

    wchar_t name[144];
    if (s.rect[Prev].right || s.rect[Next].right) {
        bool preview = s.step == Preview;
        swprintf(name, ARRAYSIZE(name), L"%d / %d", (preview ? s.part : s.index)+1, preview ? s.Parts() : s.count);
        text(name, MakeRect(247,59,307,87), sub, s.segment.Get());
        for (int id = Prev; id <= Next; ++id) if (s.rect[id].right) {
            hover(id, 7);
            float x = id == Prev ? 234 : 320, dx = id == Prev ? -2.f : 2.f;
            line(x-dx,69,x+dx,73,sub,1.4f);
            line(x+dx,73,x-dx,77,sub,1.4f);
        }
    }
    if (s.step == Devices) {
        for (int i = 0; i < VisibleCards(); ++i) {
            const int idx = s.first+i;
            auto &d = s.devices[idx];
            bool active = idx == s.index;
            auto r = s.cards[i];
            float y = r.top;
            card(r);
            if (!active) hover(Card0+i, 10);
            if (d.brand[0] || d.model[0])
                swprintf(name, ARRAYSIZE(name), L"%ls%ls%ls", d.brand, d.brand[0] && d.model[0] ? L" " : L"", d.model);
            else swprintf(name, ARRAYSIZE(name), L"%ls", Tr(STR_AGENT_NEW));
            text(name, MakeRect(25,y,232,y+38), ink, s.label.Get());
            if (!active) {
                text(linkName(d.connection), MakeRect(235,y,309,r.bottom), sub, s.segment.Get());
                line(313,y+18,317,y+22,sub,1.2f);
                line(317,y+22,321,y+18,sub,1.2f);
                continue;
            }
            if (MissingField(d) == None) {
                const float x = GetState().language == UI_LANG_RU ? 244.f : 260.f;
                line(x,y+19,x+3,y+22,accent,1.7f);
                line(x+3,y+22,x+9,y+15,accent,1.7f);
                text(Tr(STR_AGENT_INCLUDED), MakeRect(x+14,y,331,y+38),
                     dark ? accent : HexColor(0x16813a), s.small.Get());
            }
            line(25,y+38,325,y+38,edge);
            text(Tr(STR_FB_LBL_BRAND), MakeRect(25,y+42,133,y+63), sub, s.small.Get());
            text(Tr(STR_FB_PH_MODEL), MakeRect(144,y+42,325,y+63), sub, s.small.Get());
            for (int id = Brand; id <= Model; ++id)
                box(s.rect[id], GetFocus() == s.edits[id-Brand] ? pal.text_muted : edge, 7, true);
            line(25,y+104,325,y+104,edge);
            text(Tr(STR_FB_LBL_CONN), MakeRect(25,y+106,325,y+127), sub, s.small.Get());
            const wchar_t *names[] = {linkName(0),linkName(1),linkName(2),linkName(3)};
            float slide = s.animate ? 1.f-expf(-.022f*float(elapsed)) : 1.f;
            s.selected = LerpF(s.from, float(d.connection), slide);
            DrawFourSegments(rt, b, s.segment.Get(), pal, dark, dark ? 1.f : 0.f,
                             s.selected, s.track, s.rect+Radio, names);
            line(25,y+165,325,y+165,edge);
            DrawDeleteRow(rt, b, s.stroke.Get(), s.label.Get(), s.rect[Remove], dark,
                          s.hover == Remove || s.pressed == Remove);
        }
        button(Add, STR_AGENT_ADD);
        text(Tr(STR_AGENT_LOCAL), MakeRect(17,s.rect[Scan].top,202,s.rect[Scan].bottom), sub, s.label.Get());
    } else if (s.step == Scanning) {
        card(MakeRect(14,116,336,290));
        if (s.message == STR_AGENT_FAIL) {
            text(Tr(s.message), MakeRect(22,178,328,228), pal.ring_low);
        } else {
            unsigned values[] = {unsigned(s.count), s.hid, s.bt, s.pads};
            StrId labels[] = {STR_AGENT_ADDED, STR_AGENT_HID, STR_AGENT_BT, STR_AGENT_PADS};
            for (int i = 0; i < 4; ++i) {
                float y = 119 + i*42.f;
                wchar_t n[16];
                if (Pending() && i) wcscpy(n, L"—");
                else swprintf(n, ARRAYSIZE(n), L"%u", values[i]);
                if (i) line(28,y,322,y,edge);
                text(Tr(labels[i]), MakeRect(29,y,280,y+42), ink, s.label.Get());
                text(n, MakeRect(281,y,329,y+42), sub);
            }
            text(Tr(s.limited ? STR_FB_DIAG_LIMIT :
                    Pending() || s.scanned || s.hid || s.bt || s.pads ? STR_AGENT_RESULTS : STR_AGENT_MISSING),
                 MakeRect(16,298,334,330), s.limited ? pal.ring_low : sub, s.label.Get());
        }
        button(Again, STR_AGENT_RESCAN);
    } else {
        card(MakeRect(14,116,336,s.height-74.f));
        button(Copy, s.message == STR_AGENT_DONE ? STR_FB_COPY_AGAIN : STR_AGENT_COPY, true);
    }
    button(Scan, STR_AGENT_START, true);
    button(Back, STR_AGENT_BACK);
    if (s.focus && s.rect[s.focus].right && GetFocus() == s.hwnd) box(s.rect[s.focus], pal.text_muted, 8, true);
    if (rt->EndDraw() == D2DERR_RECREATE_TARGET) { s.rt.Reset(); Repaint(); }
}

void Focus(int id) {
    auto &s = page;
    s.focus = id;
    HWND target = id == Brand || id == Model ? s.edits[id-Brand] : id == Review ? s.edits[2] : s.hwnd;
    SetFocus(target);
    Repaint();
}

void Layout() {
    auto &s = page;
    auto r = s.rect;
    memset(r, 0, sizeof(s.rect));
    r[Close] = MakeRect(310,11,336,37);
    const float bottom = (s.step == Devices && TargetHeight() > s.height ? TargetHeight() : s.height)-16.f;
    auto primary = MakeRect(212,bottom-38,336,bottom);
    auto pager = [&](int index, int count) {
        if (index) r[Prev] = MakeRect(221,60,247,86);
        if (index+1 < count) r[Next] = MakeRect(307,60,333,86);
    };
    if (s.step == Devices) {
        if (s.index < s.first) s.first = s.index;
        if (s.index > s.first+2) s.first = s.index-2;
        if (s.first+3 > s.count) s.first = s.count-VisibleCards();
        if (s.count > 3) pager(s.index, s.count);
        float top = 116 + s.offset;
        for (int i = 0; i < VisibleCards(); ++i) {
            bool active = s.index == s.first+i;
            s.cards[i] = MakeRect(14,top,336,top+(active ? CardHeight : FoldedStride-10));
            if (!active) r[Card0+i] = s.cards[i];
            top = s.cards[i].bottom+10;
        }
        float y = s.cards[s.index-s.first].top;
        r[Remove] = MakeRect(18,y+170,332,y+202);
        if (s.count < OCTANS_AGENT_MAX) r[Add] = MakeRect(14,top,336,top+36);
        r[Brand] = MakeRect(24,y+63,134,y+95);
        r[Model] = MakeRect(143,y+63,326,y+95);
        s.track = MakeRect(23,y+127,327,y+157);
        LayoutFourSegments(s.track, r+Radio);
        r[Scan] = primary;
    } else {
        r[Back] = MakeRect(14,bottom-38,102,bottom);
        if (s.step == Preview) {
            pager(s.part, s.Parts());
            r[Review] = MakeRect(19,123,331,s.height-80.f);
            r[Copy] = primary;
        } else {
            if (s.message != STR_AGENT_FAIL) r[Scan] = primary;
            r[Again] = s.message == STR_AGENT_FAIL ? primary : MakeRect(108,bottom-38,206,bottom);
        }
    }
    for (int i = 0; i < 3; ++i) {
        auto a = r[i == 2 ? Review : Brand+i];
        if (a.right) MoveWindow(s.edits[i], Px(int(a.left)+8), Px(int(a.top)+6),
                               Px(int(a.right-a.left)-16), Px(int(a.bottom-a.top)-12), TRUE);
        if (bool(a.right) != bool(GetWindowLongW(s.edits[i], GWL_STYLE) & WS_VISIBLE))
            ShowWindow(s.edits[i], a.right ? SW_SHOWNOACTIVATE : SW_HIDE);
    }
}

void FitHeight(int height) {
    auto &s = page;
    if (height == s.height) return;
    RECT wr;
    GetWindowRect(s.hwnd, &wr);
    MONITORINFO mi = {};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(MonitorFromWindow(s.hwnd, MONITOR_DEFAULTTONEAREST), &mi);
    s.height = height;
    int top = wr.top;
    if (top+Px(height) > mi.rcWork.bottom) top = mi.rcWork.bottom-Px(height);
    SetWindowPos(s.hwnd,nullptr,wr.left,top,Px(Width),Px(height),SWP_NOACTIVATE|SWP_NOZORDER|SWP_NOCOPYBITS);
    SetPopupCorners(s.hwnd,Px(Width),Px(height),s.dpi,false);
}

void ClearPrompt() {
    if (page.prompt) HeapFree(GetProcessHeap(), 0, page.prompt);
    page.prompt = nullptr;
    page.chars = page.part = 0;
}

// Large multiline EDITs spend seconds wrapping offscreen lines. Bound the
// visible text while keeping one complete UTF-16 buffer for the copy button.
bool ShowPart(int part) {
    auto &s = page;
    if (part < 0 || part >= s.Parts()) return false;
    auto boundary = [&](int i) {
        int at = i * PreviewChunk;
        if (!i) return 0;
        if (at >= s.chars) return s.chars;
        int p = at;
        while (p > at-512 && s.prompt[p-1] != '\n') --p;
        if (p > at-512) return p;
        return at - (s.prompt[at-1] == '\r' || IS_HIGH_SURROGATE(s.prompt[at-1]));
    };
    int first = boundary(part), end = boundary(part+1);
    // The hidden control initially has zero width, which forces character-by-character wrapping.
    if (!part && s.step == Scanning)
        MoveWindow(s.edits[2], Px(27), Px(129), Px(296), Px(SummaryHeight-215), FALSE);
    wchar_t saved = s.prompt[end];
    s.prompt[end] = 0;
    bool ok = SetWindowTextW(s.edits[2], s.prompt+first) &&
              GetWindowTextLengthW(s.edits[2]) == end-first;
    s.prompt[end] = saved;
    if (ok) s.part = part;
    return ok;
}

void ShowStep(Step step, StrId msg = STR_COUNT) {
    auto &s = page;
    s.offset_from = 0;
    if (s.step == Devices && step == Devices && msg != STR_AGENT_EMPTY) {
        // Let the new stack settle into place, independently of the transport thumb.
        s.offset_from = TargetHeight() < s.height ? -6.f : 6.f;
    }
    if (s.prompt && (step == Devices || msg != STR_COUNT)) {
        ClearPrompt();
        SetWindowTextW(s.edits[2], L"");
    }
    s.step = step;
    s.hover = s.pressed = s.focus = None;
    if (step == Devices) {
        auto &d = s.devices[s.index];
        s.loading = true;
        SetWindowTextW(s.edits[0], d.brand);
        SetWindowTextW(s.edits[1], d.model);
        s.loading = false;
        s.selected = float(d.connection);
    }
    s.message = msg;
    s.height_from = s.height;
    s.resize_start = AnimationMs();
    Animate();
    s.offset = s.animate ? s.offset_from : 0;
    if (!s.animate) FitHeight(TargetHeight());
    Layout();
    if (GetActiveWindow() == s.hwnd)
        Focus(step == Devices ? MissingField(s.devices[s.index]) : None);
}

bool AppendDiagnostic(const char *report, size_t len) {
    auto &s = page;
    if (!report || !len || len >= OCTANS_AGENT_REPORT_CAP || strlen(report) != len) return false;
    auto counts = strstr(report, "\r\nHID=");
    unsigned hid, bt, pads;
    if (!counts || sscanf(counts, " HID=%u BT=%u XInput=%u", &hid, &bt, &pads) != 3) return false;
    fb_diag_summary_t summary = {};
    if (fb_parse_diag_summary(report, &summary) == 0 && summary.truncated) s.limited = true;
    size_t cap = len + 16384;
    for (size_t i = 0; i < len; ++i)
        if (report[i] == '\n' && (!i || report[i-1] != '\r')) ++cap;
    char *out = static_cast<char *>(HeapAlloc(GetProcessHeap(), 0, cap));
    if (!out) return false;
    octans_textbuf_t tb;
    octans_tb_init(&tb, out, cap, nullptr);
    auto lang = GetState().language;
    char code[48] = {};
    WideCharToMultiByte(CP_UTF8, 0, GetLanguageNativeName(lang), -1, code, sizeof(code), nullptr, nullptr);
    bool ok = s.scanned ? octans_agent_append_report(&tb, report, s.scanned + 1)
                        : octans_agent_prompt(&tb, s.devices, s.count, report, lang <= UI_LANG_ZH_TW, code);
    if (ok) {
        // Grow only while the user scans, keeping each previous device's entire report.
        size_t bytes = (s.chars + tb.len + 1) * sizeof(wchar_t);
        void *next = s.prompt ? HeapReAlloc(GetProcessHeap(), 0, s.prompt, bytes)
                              : HeapAlloc(GetProcessHeap(), 0, bytes);
        if (next) s.prompt = static_cast<wchar_t *>(next);
        int n = next ? MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, out, -1,
                                           s.prompt + s.chars, int(tb.len+1)) : 0;
        ok = n > 1;
        if (ok) {
            s.chars += n-1;
            s.hid += hid;
            s.bt += bt;
            s.pads += pads;
            ++s.scanned;
        }
    }
    HeapFree(GetProcessHeap(), 0, out);
    return ok;
}

void Ready(int status, const char *report, size_t len);

void ScanNextDevice() {
    auto &s = page;
    const auto &device = s.devices[s.scanned];
    octans_diag_request_t req = {};
    req.struct_size = sizeof(req);
    req.kind = OCTANS_DIAG_AGENT_PROBE;
    wcscpy_s(req.brand_hint, device.brand);
    wcscpy_s(req.model_hint, device.model);
    req.conn_hint = static_cast<uint8_t>(device.connection + 1);
    if (!OpenDiagnostics(s.hwnd, req, Ready)) Ready(-1, nullptr, 0);
}

void Ready(int status, const char *report, size_t len) {
    if (!page.hwnd || !Pending()) return;
    if (status == -2) {
        ShowStep(Devices);
    } else if (status || !AppendDiagnostic(report, len)) {
        ShowStep(Scanning, STR_AGENT_FAIL);
    } else if (page.scanned < page.count) {
        ScanNextDevice();
    } else if (ShowPart(0)) {
        page.message = STR_COUNT;
        Repaint();
    } else ShowStep(Scanning, STR_AGENT_FAIL);
}

void Action(int id) {
    auto &s = page;
    if (!Enabled(id)) return;
    if (id == Close) { SendMessageW(s.hwnd, WM_CLOSE, 0, 0); return; }
    if (id == Brand || id == Model || id == Review) { Focus(id); return; }
    if (id >= Radio && id <= NearLink) {
        s.devices[s.index].connection = id-Radio;
        Animate();
        return;
    }
    if (s.step == Devices) {
        if (id == Add || id == Scan) {
            for (int i = 0; i < s.count; ++i) {
                int missing = MissingField(s.devices[i]);
                if (missing) {
                    s.index = i;
                    ShowStep(Devices, STR_AGENT_EMPTY);
                    return;
                }
            }
        }
        if (id == Add) {
            s.index = s.count++;
            s.devices[s.index] = {};
        } else if (id == Remove) {
            if (s.count == 1) s.devices[0] = {};
            else {
                --s.count;
                for (int i = s.index; i < s.count; ++i) s.devices[i] = s.devices[i+1];
                if (s.index == s.count) --s.index;
            }
        } else if (id >= Card0 && id <= Card2) s.index = s.first + id-Card0;
        else if (id == Prev) --s.index;
        else if (id == Next) ++s.index;
    }
    if (s.step == Preview && (id == Prev || id == Next)) {
        if (!ShowPart(s.part + (id == Next ? 1 : -1))) {
            ShowStep(Scanning, STR_AGENT_FAIL);
            return;
        }
        Layout();
        Animate();
        return;
    }
    if (id == Scan && s.step == Scanning) {
        SendMessageW(s.edits[2], EM_SETSEL, 0, 0);
        SendMessageW(s.edits[2], WM_VSCROLL, SB_TOP, 0);
        ShowStep(Preview);
    } else if (id == Scan || id == Again) {
        ShowStep(Scanning, STR_AGENT_WAIT);
        s.scanned = 0;
        s.limited = false;
        s.hid = s.bt = s.pads = 0;
        ScanNextDevice();
    } else if (id == Copy) {
        bool ok = s.prompt && FeedbackCopyText(s.hwnd, s.prompt);
        s.message = ok ? STR_AGENT_DONE : STR_AGENT_BUSY;
        Animate();
    } else {
        if (id == Back && s.step == Preview) { ShowStep(Scanning); return; }
        if (id == Back) CancelDiagnostics(Ready);
        ShowStep(Devices);
    }
}

int HitTest(LPARAM pos) {
    float x = GET_X_LPARAM(pos)*96.f/page.dpi, y = GET_Y_LPARAM(pos)*96.f/page.dpi;
    for (int i = 1; i < End; ++i) {
        auto r = page.rect[i];
        if (x >= r.left && x < r.right && y >= r.top && y < r.bottom)
            return Enabled(i) ? i : None;
    }
    return None;
}

bool Key(WPARAM key) {
    auto &s = page;
    if (key == VK_TAB) {
        int id = s.focus;
        do { id = (id + ((GetKeyState(VK_SHIFT) < 0) ? End-1 : 1)) % End; }
        while (!Enabled(id));
        Focus(id);
    } else if (key == VK_ESCAPE) Action(s.step == Devices ? Close : Back);
    else if (key == VK_RETURN || (key == VK_SPACE && GetFocus() == s.hwnd)) {
        if (GetFocus() == s.edits[0]) Focus(Model);
        else if (GetFocus() == s.hwnd && s.focus) Action(s.focus);
        else Action(s.step == Preview ? Copy : s.message == STR_AGENT_FAIL ? Again : Scan);
    } else return false;
    return true;
}

LRESULT CALLBACK EditProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_SETFOCUS) {
        page.focus = hwnd == page.edits[0] ? Brand : hwnd == page.edits[1] ? Model : Review;
        Repaint();
    }
    if (msg == WM_KILLFOCUS) Repaint();
    if (msg == WM_KEYDOWN && Key(wp)) return 0;
    if (msg == WM_CHAR) {
        if (wp == 1) { SendMessageW(hwnd, EM_SETSEL, 0, -1); return 0; }
        if (wp == VK_TAB || wp == VK_RETURN || wp == VK_ESCAPE) return 0;
    }
    return CallWindowProcW(page.edit_proc, hwnd, msg, wp, lp);
}

void Resize(HMONITOR mon, UINT dpi, const RECT *suggested) {
    auto &s = page;
    MONITORINFO mi = {};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(mon, &mi);
    auto area = mi.rcWork;
    int w = area.right-area.left, h = area.bottom-area.top;
    s.dpi = dpi;
    if (w > 0 && Px(Width) > w) s.dpi = w*96/Width;
    if (h > 0 && Px(MaxHeight) > h) s.dpi = h*96/MaxHeight;
    int x = suggested ? suggested->left : area.left+(w-Px(Width))/2;
    int y = suggested ? suggested->top : area.top+(h-Px(s.height))/2;
    SetWindowPos(s.hwnd, nullptr, x, y, Px(Width), Px(s.height), SWP_NOACTIVATE|SWP_NOZORDER);
    SetPopupCorners(s.hwnd, Px(Width), Px(s.height), s.dpi, false);
    s.rt.Reset();
    HFONT old = s.font;
    s.font = CreateFontW(-Px(13),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,
                         CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,GetEditControlFontFamilyForText(L"中"));
    for (HWND edit : s.edits) SendMessageW(edit, WM_SETFONT, reinterpret_cast<WPARAM>(s.font), TRUE);
    if (old) DeleteObject(old);
    Layout();
}

LRESULT CALLBACK WindowProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto &s = page;
    switch (msg) {
    case WM_ERASEBKGND: return 1;
    case WM_PRINTCLIENT: Paint(reinterpret_cast<HDC>(wp)); return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        Paint(BeginPaint(hwnd, &ps));
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORSTATIC: {
        auto dc = reinterpret_cast<HDC>(wp);
        bool dark = GetState().is_dark;
        SetTextColor(dc, dark ? RGB(240,242,246) : RGB(26,32,44));
        auto color = dark ? RGB(41,41,44) : RGB(255,255,255);
        SetBkColor(dc, color);
        SetDCBrushColor(dc, color);
        return reinterpret_cast<LRESULT>(GetStockObject(DC_BRUSH));
    }
    case WM_DPICHANGED: {
        auto rc = reinterpret_cast<RECT *>(lp);
        if (s.hwnd) Resize(MonitorFromRect(rc, MONITOR_DEFAULTTONEAREST), LOWORD(wp), rc);
        return 0;
    }
    case WM_TIMER:
        if (wp == 1) {
            auto now = AnimationMs();
            if (s.height != TargetHeight() || s.offset) {
                float t = ClampF((now-s.resize_start)/160.f, 0.f, 1.f);
                float smooth = t*t*(3-2*t);
                s.offset = roundf(s.offset_from*(1-smooth));
                FitHeight(int(roundf(LerpF(float(s.height_from),float(TargetHeight()),smooth))));
                Layout();
            }
            bool sliding = s.step == Devices && fabsf(s.selected-s.devices[s.index].connection) > .003f;
            if (now-s.start >= 160 && (!sliding || now-s.start >= 320) && s.height == TargetHeight()) {
                StopAnimation();
            }
            Repaint();
        }
        return 0;
    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT && reinterpret_cast<HWND>(wp) == hwnd) {
            POINT pt;
            if (GetCursorPos(&pt) && ScreenToClient(hwnd, &pt)) {
                int hit = HitTest(MAKELPARAM(pt.x, pt.y));
                SetCursor(LoadCursorW(nullptr, !hit ? IDC_ARROW :
                    hit == Brand || hit == Model || hit == Review ? IDC_IBEAM : IDC_HAND));
                return TRUE;
            }
        }
        break;
    case WM_MOUSEMOVE: {
        int hit = HitTest(lp);
        if (hit != s.hover) {
            s.hover = hit;
            TRACKMOUSEEVENT track = {sizeof(track), TME_LEAVE, hwnd, 0};
            TrackMouseEvent(&track);
            Repaint();
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        if (s.hover != None) { s.hover = None; Repaint(); }
        return 0;
    case WM_MOUSEWHEEL:
        if (s.step == Devices && s.count > 1) {
            int next = s.index + (GET_WHEEL_DELTA_WPARAM(wp) > 0 ? -1 : 1);
            if (next >= s.first && next < s.first+VisibleCards()) Action(Card0+next-s.first);
            else Action(next < s.index ? Prev : Next);
        } else if (s.step == Preview) {
            SendMessageW(s.edits[2], WM_VSCROLL, GET_WHEEL_DELTA_WPARAM(wp) > 0 ? SB_LINEUP : SB_LINEDOWN, 0);
        }
        return 0;
    case WM_LBUTTONDOWN:
        s.pressed = HitTest(lp);
        if (s.pressed != Brand && s.pressed != Model && s.pressed != Review) Focus(None);
        if (s.pressed) { SetCapture(hwnd); Repaint(); }
        else if (GET_Y_LPARAM(lp) < Px(50)) SendMessageW(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
        return 0;
    case WM_CAPTURECHANGED: s.pressed = None; Repaint(); return 0;
    case WM_LBUTTONUP: {
        int id = s.pressed;
        if (GetCapture() == hwnd) ReleaseCapture();
        if (id && id == HitTest(lp)) {
            if (GetFocus() == hwnd) s.focus = None;
            Action(id);
        }
        return 0;
    }
    case WM_KEYDOWN: if (Key(wp)) return 0; break;
    case WM_COMMAND:
        if (HIWORD(wp) == EN_CHANGE && !s.loading && s.step == Devices) {
            auto &d = s.devices[s.index];
            HWND edit = reinterpret_cast<HWND>(lp);
            if (edit == s.edits[0]) GetWindowTextW(edit, d.brand, ARRAYSIZE(d.brand));
            else if (edit == s.edits[1]) GetWindowTextW(edit, d.model, ARRAYSIZE(d.model));
            else break;
            if (s.message == STR_AGENT_EMPTY && !MissingField(d)) s.message = STR_COUNT;
            Repaint();
        }
        break;
    case WM_CLOSE:
        FadePopup(hwnd, false);
        DestroyWindow(hwnd);
        return 0;
    case WM_NCDESTROY:
        StopAnimation();
        ClearPrompt();
        CancelDiagnostics(Ready);
        if (s.font) DeleteObject(s.font);
        s = AgentPage{};
        ScheduleIdleCleanup();
        break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}
} // namespace

void ShowAgentWindow(HMONITOR monitor) {
    auto &s = page;
    if (s.hwnd) {
        if (IsIconic(s.hwnd)) ShowWindow(s.hwnd, SW_RESTORE);
        SetForegroundWindow(s.hwnd);
        return;
    }
    WNDCLASSW wc = {};
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpfnWndProc = WindowProc;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = L"OctansAgent";
    RegisterClassW(&wc);
    if (!monitor) monitor = MonitorFromPoint(POINT{}, MONITOR_DEFAULTTOPRIMARY);
    s.hwnd = CreateWindowExW(WS_EX_APPWINDOW, wc.lpszClassName, Tr(STR_AGENT_TITLE),
                             WS_POPUP|WS_CLIPCHILDREN,0,0,0,0,nullptr,nullptr,wc.hInstance,nullptr);
    if (!s.hwnd) return;
    for (int i = 0; i < 3; ++i) {
        DWORD style = i == 2 ? ES_MULTILINE|ES_READONLY|ES_AUTOVSCROLL|WS_VSCROLL : ES_AUTOHSCROLL;
        HWND edit = CreateWindowExW(0,L"EDIT",L"",WS_CHILD|style,0,0,0,0,s.hwnd,nullptr,wc.hInstance,nullptr);
        if (!edit) { AgentShutdown(); return; }
        s.edits[i] = edit;
        SendMessageW(edit, EM_SETLIMITTEXT, i == 2 ? PreviewChunk + 512 : i == 1 ? 63 : 47, 0);
        s.edit_proc = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(edit, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(EditProc)));
    }
    Resize(monitor, GetMonitorDpiSafe(monitor,nullptr), nullptr);
    if (!Resources()) { AgentShutdown(); return; }
    FadePopup(s.hwnd, true);
    SetForegroundWindow(s.hwnd);
    Focus(Brand);
}

void AgentOnThemeChanged() {
    if (page.hwnd) {
        SetWindowTextW(page.hwnd, Tr(STR_AGENT_TITLE));
        RedrawWindow(page.hwnd, nullptr, nullptr, RDW_INVALIDATE|RDW_ALLCHILDREN);
    }
}

void AgentShutdown() {
    if (page.hwnd) DestroyWindow(page.hwnd);
}
} // namespace octans_ui
