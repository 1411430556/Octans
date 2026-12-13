#include "ui_diagnostics.h"
#include "ui_feedback_send.h"
#include "ui_theme.h"
#include "octans_capture.h"
#include <shlobj.h>
#include <dbt.h>
#include <stdio.h>

#include "ui_fonts.h"
#include "ui_glyphs.h"
#include <windowsx.h>

namespace octans_ui {
namespace {
constexpr int Width = 408, Height = 466;
constexpr float Left = 48, Right = Width-16, Mid = (Left+Right)/2, Rail = 26;
enum Step { Pick, Match, Normal, Off, On, Plug, Unplug, Extend, Complete, Failed };
enum Hit { None, FirstKind, FirstLink = FirstKind+8, Reference = FirstLink+5, Record, Secondary, Retry, Primary, Close, End };
constexpr octans_device_kind_t kinds[] = {OCTANS_DEV_MOUSE, OCTANS_DEV_KEYBOARD, OCTANS_DEV_HEADSET, OCTANS_DEV_GAMEPAD,
                                         OCTANS_DEV_EARBUDS, OCTANS_DEV_SPEAKER, OCTANS_DEV_STYLUS, OCTANS_DEV_OTHER};
struct Wizard {
    HWND hwnd, parent;
    DiagnosticHandler handler;
    octans_capture_t *job;
    UINT dpi;
    int step, pending, result, kind, link, hover, pressed, focus, seconds;
    bool standalone, rescan, editing, marked, fixed_link;
    int fallback, remaining;
    ULONGLONG deadline;
    wchar_t target[128], message[128], digits[4];
    D2D1_RECT_F rect[End];
    ComPtr<ID2D1Factory> factory;
    ComPtr<ID2D1DCRenderTarget> rt;
    ComPtr<IDWriteFactory> write;
    ComPtr<IDWriteTextFormat> title, label, center, small, segment, heading, action, trailing;
    ComPtr<ID2D1StrokeStyle> stroke;
};
Wizard w;
const wchar_t *L10n(const wchar_t *zh, const wchar_t *en) {
    return GetState().language <= UI_LANG_ZH_TW ? zh : en;
}
int Px(int value) { return MulDiv(value, w.dpi, 96); }

LONG Read(volatile LONG &x) { return InterlockedCompareExchange(&x, 0, 0); }
void Repaint() { InvalidateRect(w.hwnd, nullptr, FALSE); }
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
        auto format = [&](ComPtr<IDWriteTextFormat> &f, float size, bool center) {
            return CreateOctansTextFormat(s.write.Get(), size >= 12.6f ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_REGULAR,
                size, center ? DWRITE_TEXT_ALIGNMENT_CENTER : DWRITE_TEXT_ALIGNMENT_LEADING,
                DWRITE_FONT_STRETCH_NORMAL, true, f);
        };
        if (!format(s.title, 14.5f, false) || !format(s.label, 12.6f, false) || !format(s.center, 12.f, true) ||
            !format(s.small, 11.f, false) || !format(s.segment, 11.6f, true) ||
            !format(s.heading, 16.f, true) || !format(s.action, 13.f, true) ||
            !format(s.trailing, 11.6f, false)) return false;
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
    const wchar_t *names[] = {L10n(L"鼠标", L"Mouse"), L10n(L"键盘", L"Keyboard"), L10n(L"头戴耳机", L"Headset"),
        L10n(L"手柄", L"Gamepad"), L10n(L"耳塞", L"Earbuds"), L10n(L"音箱", L"Speaker"),
        L10n(L"手写笔", L"Stylus"), L10n(L"其他", L"Other")};
    return names[i];
}
const wchar_t *Link(int i) {
    const wchar_t *names[] = {L10n(L"自动", L"Auto"), L"2.4G", L10n(L"蓝牙", L"Bluetooth"),
                              L10n(L"有线", L"Wired"), L10n(L"星闪", L"NearLink")};
    return names[i];
}

void Layout() {
    ZeroMemory(w.rect, sizeof(w.rect));
    w.rect[Close] = MakeRect(370,11,396,37);
    if (w.step == Pick) {
        for (int i=0; i<8; ++i) {
            float x = Left+88.f*(i%4), y = 86+69.f*(i/4);
            w.rect[FirstKind+i] = MakeRect(x, y, x+80, y+61);
        }
        const float widths[] = {54,54,76,59,69};
        float x = Left;
        for (int i=0; !w.fixed_link && i<5; ++i) {
            float width = GetState().language <= UI_LANG_ZH_TW ? 62.4f : widths[i];
            w.rect[FirstLink+i] = MakeRect(x,257,x+width,287);
            x += width+8;
        }
    }
    if (w.step == Normal || w.step == Extend) {
        w.rect[Reference] = MakeRect(231,287,303,319);
        w.rect[Record] = MakeRect(311,287,375,319);
    }
    bool second = w.step != Pick && w.step != Extend && w.step != Failed;
    if (second) w.rect[Secondary] = MakeRect(Left,406,Mid-4,446);
    w.rect[Primary] = MakeRect(second ? Mid+4 : Left,406,Right,446);
    if (w.step==Match && w.deadline && !w.pending) {
        w.rect[Secondary] = MakeRect(Left,406,128,446);
        w.rect[Retry] = MakeRect(136,406,254,446);
        w.rect[Primary] = MakeRect(262,406,Right,446);
    }
    w.focus = w.hover = w.pressed = None;
    Repaint();
}

bool Wired() { return w.link == OCTANS_CONN_WIRED; }
bool CanRecord() { return w.editing && *w.digits && _wtoi(w.digits)<=100; }
void CancelReading() {
    if (!w.editing) return;
    w.editing = false;
    w.digits[0] = 0;
    if (w.focus==Reference) w.focus = None;
    Repaint();
}
void Paint(HDC dc) {
    RECT rc;
    GetClientRect(w.hwnd, &rc);
    if (!Resources() || FAILED(w.rt->BindDC(dc, &rc))) return;
    auto rt = w.rt.Get();
    ComPtr<ID2D1SolidColorBrush> brush;
    if (FAILED(rt->CreateSolidColorBrush(HexColor(0), brush.Put()))) return;
    auto b = brush.Get();
    bool dark = GetState().is_dark;
    auto bg = HexColor(dark ? 0x1c1c20 : 0xf3f4f7);
    auto surface = HexColor(dark ? 0x29292c : 0xffffff);
    auto edge = HexColor(dark ? 0x414146 : 0xe0e1e4);
    auto accent = HexColor(dark ? 0x30d158 : 0x28b857);
    auto green = HexColor(dark ? 0x48dd75 : 0x16853a);
    auto tint = HexColor(dark ? 0x20392b : 0xe1f4e7);
    auto ink = HexColor(dark ? 0xf5f5f7 : 0x1d1d1f);
    auto sub = HexColor(dark ? 0xb1b1b6 : 0x67686e);
    auto strong = HexColor(dark ? 0xf0f3f6 : 0x1f2328);
    auto inverse = HexColor(dark ? 0x1f2328 : 0xffffff);
    auto white = HexColor(0xffffff);
    auto box = [&](D2D1_RECT_F r, D2D1_COLOR_F c, float radius, bool outline=false) {
        b->SetColor(c);
        auto rr = MakeRoundedRect(r, radius, radius);
        if (outline) rt->DrawRoundedRectangle(rr, b, 1);
        else rt->FillRoundedRectangle(rr, b);
    };
    auto text = [&](const wchar_t *str, D2D1_RECT_F r, D2D1_COLOR_F c, IDWriteTextFormat *font) {
        b->SetColor(c);
        // Align the visible glyphs, including mixed Latin and CJK font fallbacks.
        ComPtr<IDWriteTextLayout> layout;
        if (FAILED(w.write->CreateTextLayout(str,UINT32(wcslen(str)),font,r.right-r.left,r.bottom-r.top,layout.Put()))) return;
        DWRITE_OVERHANG_METRICS m{};
        layout->GetOverhangMetrics(&m);
        float dx = font->GetTextAlignment()==DWRITE_TEXT_ALIGNMENT_CENTER ? (m.left-m.right)*.5f : 0;
        rt->DrawTextLayout(MakePt(r.left+dx,r.top+(m.top-m.bottom)*.5f),layout.Get(),b,D2D1_DRAW_TEXT_OPTIONS_CLIP);
    };
    auto line = [&](float x, float y, float x2, float y2, D2D1_COLOR_F c, float weight=1.4f) {
        b->SetColor(c);
        rt->DrawLine(MakePt(x,y), MakePt(x2,y2), b, weight, w.stroke.Get());
    };
    auto check = [&](float x, float y, float k, D2D1_COLOR_F c) {
        line(x-4*k,y,x-k,y+3*k,c,1.7f*k);
        line(x-k,y+3*k,x+4*k,y-3*k,c,1.7f*k);
    };
    auto hover = [&](int id, float radius) {
        auto r = w.rect[id];
        if (w.hover == id || w.pressed == id) {
            float a = w.pressed == id ? .12f : .055f;
            box(r, dark ? MakeColor(1,1,1,a) : MakeColor(0,0,0,a), radius);
        }
        if (w.focus == id) box(MakeRect(r.left-2,r.top-2,r.right+2,r.bottom+2),green,radius+2,true);
    };
    rt->BeginDraw();
    rt->Clear(bg);
    box(MakeRect(.5f,.5f,Width-.5f,Height-.5f),edge,8,true);
    line(17,24,21,24,accent);
    line(21,24,24,18,accent);
    line(24,18,28,30,accent);
    line(28,30,31,24,accent);
    line(31,24,35,24,accent);
    text(L10n(L"设备诊断",L"Device diagnostics"),MakeRect(Left,5,360,43),ink,w.title.Get());
    hover(Close,13);
    line(379,20,387,28,sub);
    line(379,28,387,20,sub);

    auto j = w.job;
    bool pick = w.step == Pick, done = w.step >= Complete;
    int current = pick || w.step == Match ? 0 : done ? 2 : 1;
    float cy[] = {65, current==0 ? 320.f : 109.f, done ? 153.f : 370.f};
    wchar_t summary[192];
    swprintf(summary,ARRAYSIZE(summary),L"%ls  ·  %ls",Kind(w.kind),
        w.link ? Link(w.link) : L10n(L"自动识别", L"Automatic"));
    const wchar_t *titles[] = {pick ? L10n(L"设备类型",L"Device type") : summary,
        L10n(L"记录状态变化",L"Record changes"), L10n(L"诊断报告",L"Diagnostic report")};
    line(Rail,38,Rail,445,edge,2);
    line(Rail,38,Rail,w.step==Complete ? 445.f : cy[current],accent,2);
    for (int i=0; i<3; ++i) {
        float y = cy[i];
        bool active = i == current;
        if (active) box(MakeRect(11,y-15,41,y+15),MakeColor(.16f,.75f,.34f,.15f),15);
        auto badge = MakeRect(16,y-10,36,y+10);
        box(badge, i<=current ? accent : edge,10);
        if (i<current || w.step==Complete) check(Rail,y,1,white);
        else text(i==0 ? L"1" : i==1 ? L"2" : L"3",badge,active ? white : sub,w.center.Get());
        float end = i==0 ? (pick ? 146.f : 180.f) : 378.f;
        text(titles[i],MakeRect(Left,y-14,end,y+14),i>current ? sub : ink,w.label.Get());
    }
    auto choice = [&](int id, const wchar_t *name, bool selected, int kind=-1) {
        auto r = w.rect[id];
        float radius = kind<0 ? 15.f : 10.f;
        box(r,selected ? tint : surface,radius);
        box(r,selected ? accent : edge,radius,true);
        hover(id,radius);
        if (kind>=0) {
            b->SetColor(selected ? green : ink);
            DrawDeviceGlyph(w.factory.Get(),rt,b,kinds[kind],(r.left+r.right)/2,r.top+21,13);
            r.top += 32;
        }
        text(name,r,selected ? green : ink,w.segment.Get());
    };
    const wchar_t *main = L10n(L"开始诊断",L"Start diagnostics");
    const wchar_t *other = nullptr;
    if (pick) {
        if (*j->req.model_hint || *j->req.brand_hint) {
            swprintf(summary,ARRAYSIZE(summary),L"%ls %ls",j->req.brand_hint,j->req.model_hint);
            text(summary,MakeRect(150,51,Right,79),sub,w.trailing.Get());
        }
        for (int i=0; i<8; ++i) choice(FirstKind+i,Kind(i),w.kind==i,i);
        text(L10n(L"连接方式",L"Connection"),MakeRect(48,224,300,250),ink,w.label.Get());
        if (w.fixed_link) {
            box(MakeRect(48,257,142,287),tint,15);
            text(Link(w.link),MakeRect(48,257,142,287),green,w.segment.Get());
            text(L10n(L"已沿用上一步的选择",L"From the previous step"),MakeRect(153,257,392,287),sub,w.small.Get());
        } else for (int i=0; i<5; ++i) choice(FirstLink+i,Link(i),w.link==i);
        text(L10n(L"请先连好设备，再按提示操作。",L"Connect the device and follow the prompts."),
             MakeRect(48,332,392,356),sub,w.small.Get());
    } else {
        bool matching = w.step == Match;
        float y = matching ? 88.f : done ? 180.f : 135.f;
        float bottom = matching ? 285.f : done ? 383.f : 343.f;
        auto panel = MakeRect(Left,y,Right,bottom);
        box(panel,surface,12);
        box(panel,edge,12,true);
        bool showReading = w.rect[Reference].right != 0;
        bool good = w.step == Complete && !Read(j->limited);
        const wchar_t *heading = nullptr, *hint = nullptr, *note = nullptr;
        wchar_t detail[160];
        other = L10n(L"跳过",L"Skip");
        switch (w.step) {
        case Match:
            heading = w.pending ? L10n(L"正在识别设备",L"Finding your device") :
                j->selected == -2 ? L10n(L"还没找到设备",L"Device not found") :
                                    L10n(L"需要确认是哪一台",L"Identify your device");
            hint = w.pending ? L10n(L"请保持连接。",L"Keep the device connected.") :
                w.link == OCTANS_CONN_BLUETOOTH ? L10n(L"断开这台设备的蓝牙，稍等片刻再连接。",L"Disconnect Bluetooth briefly, then reconnect.") :
                w.link == OCTANS_CONN_WIRED ? L10n(L"拔下这台设备的连接线，稍等片刻再插回。",L"Unplug its cable briefly, then reconnect.") :
                L10n(L"请只断开这台设备，等两秒再连接。",L"Disconnect only this device for two seconds.");
            if (!w.pending) {
                if (w.link == OCTANS_CONN_DONGLE_24G || w.link == OCTANS_CONN_NEARLINK)
                    hint = L10n(L"拔下电脑上的无线 USB 插头，等两秒再插回。",L"Unplug the USB adapter for two seconds, then reconnect.");
                swprintf(detail,ARRAYSIZE(detail),L10n(L"%d 秒后重试，仍未找到将自动全面诊断。",L"Retry in %d s, then full scan if still unmatched."),w.remaining);
                note = detail;
            }
            main = L10n(L"全面诊断",L"Full scan");
            other = L10n(L"返回",L"Back");
            break;
        case Normal:
            heading = w.pending == CAP_BEGIN ? L10n(L"正在记录当前状态",L"Recording current state") :
                                               L10n(L"已记录当前状态",L"Initial state recorded");
            hint = Wired() ? L10n(L"接下来按提示开关设备、插拔连接线。",L"Next, we’ll check power and connection changes.") :
                             L10n(L"接下来按提示开关设备、插拔充电线。",L"Next, we’ll check power and charging changes.");
            main = L10n(L"继续诊断",L"Continue");
            other = L10n(L"快速结束",L"Finish now");
            if (j->broad) {
                heading = w.pending==CAP_BEGIN ? L10n(L"正在全面诊断",L"Running full scan") :
                                                L10n(L"已记录系统可见的设备信息",L"Device inventory recorded");
                hint = L10n(L"暂时分不清是哪台设备，可继续记录变化。",L"Device not isolated. Continue to compare changes.");
            }
            break;
        case Off:
            heading = L10n(L"关闭设备电源",L"Turn off your device");
            main = L10n(L"已关闭",L"Turned off");
            hint = L10n(L"关掉设备上的电源开关，再点击「已关闭」。",L"Switch off the device, then click “Turned off”.");
            note = L10n(L"没有电源开关时，点击「跳过」。",L"If there’s no power switch, click “Skip”.");
            break;
        case On:
            heading = L10n(L"重新打开设备",L"Turn it back on");
            hint = L10n(L"等设备恢复连接后，点击「已重新连接」。",L"Once connected, click “Reconnected”.");
            main = L10n(L"已重新连接",L"Reconnected");
            break;
        case Plug:
            heading = Wired() ? L10n(L"重新插入连接线",L"Reconnect the cable") : L10n(L"插入充电线",L"Connect the charging cable");
            hint = Wired() ? L10n(L"等设备恢复连接后，点击「已插入」。",L"Once reconnected, click “Connected”.") :
                L10n(L"将设备接到电脑，开始充电后点击「已插入」。",L"Once charging starts, click “Connected”.");
            if (!Wired()) note = L10n(L"设备不支持充电时，点击「跳过」。",L"If the device can’t charge, click “Skip”.");
            main = L10n(L"已插入",L"Connected");
            break;
        case Unplug:
            heading = Wired() ? L10n(L"拔下连接线",L"Unplug the cable") : L10n(L"拔掉充电线",L"Unplug the charging cable");
            hint = Wired() ? L10n(L"拔下连接线后，点击「已拔掉」。",L"Unplug the cable, then click “Unplugged”.") :
                L10n(L"等设备恢复无线连接后，点击「已拔掉」。",L"Once wireless is back, click “Unplugged”.");
            main = L10n(L"已拔掉",L"Unplugged");
            break;
        case Extend:
            heading = L10n(L"可以生成报告了",L"Ready to finish");
            hint = L10n(L"需要观察更久，可以保持窗口打开。",L"Leave this window open to keep recording.");
            main = L10n(L"生成诊断报告",L"Create report");
            other = nullptr;
            break;
        case Complete:
            heading = good ? L10n(L"诊断报告已生成",L"Report ready") : L10n(L"记录已提前停止",L"Recording stopped early");
            if (good && j->broad) heading = L10n(L"全面诊断报告已生成",L"Full scan report ready");
            swprintf(detail,ARRAYSIZE(detail),L10n(L"记录时长 %d:%02d    ·    文件大小 %.1f KB",L"Duration %d:%02d    ·    %.1f KB"),
                     w.seconds/60,w.seconds%60,j->length/1024.);
            hint = detail;
            note = *w.message ? w.message : !good ? L10n(L"报告仅包含停止前记录的内容。",L"The report contains a partial recording.") :
                j->broad ? L10n(L"报告可能包含其他外设的信息，分享前请核对。",L"May include other peripherals. Review before sharing.") :
                w.handler ? L10n(L"确认后将带回本次诊断内容。",L"Use this report to continue.") :
                            L10n(L"可以复制报告，也可以保存为文本文件。",L"Copy the report or save it as a text file.");
            main = w.handler ? L10n(L"使用这份报告",L"Use report") : L10n(L"复制完整报告",L"Copy full report");
            other = L10n(L"存到桌面",L"Save to desktop");
            break;
        default:
            heading = L10n(L"未能完成诊断",L"Couldn’t finish");
            hint = L10n(L"请检查设备连接，稍后重新诊断。",L"Check the connection and try again.");
            main = L10n(L"关闭",L"Close");
            other = nullptr;
        }
        if (w.step>=Off && w.step<=Unplug) {
            bool unknownLink = !w.link && (w.step==Plug || w.step==Unplug);
            if (unknownLink) {
                heading = w.step==Plug ? L10n(L"改变连接状态",L"Change the connection") :
                                         L10n(L"恢复原来的连接",L"Restore the connection");
                hint = w.step==Plug ? L10n(L"接上或拔下连接线，然后点击「已切换」。",L"Plug or unplug the cable and click “Changed”.") :
                                      L10n(L"将连接线恢复原状，然后点击「已恢复」。",L"Restore the cable and click “Restored”.");
                main = w.step==Plug ? L10n(L"已切换",L"Changed") : L10n(L"已恢复",L"Restored");
                note = L10n(L"没有连接线时，点击「跳过」。",L"If you have no cable, click “Skip”.");
            }
            if (w.pending) {
                hint = L10n(L"正在记录，请稍候。",L"Recording, please wait.");
                note = nullptr;
            } else if (kinds[w.kind]==OCTANS_DEV_MOUSE && (w.step==Off || (w.step==Unplug && Wired()) || unknownLink)) {
                const bool enter = w.focus==None || w.focus==Primary;
                swprintf(detail,ARRAYSIZE(detail),enter ?
                    L10n(L"点击「%ls」或按回车键，任选一种即可。",L"Click “%ls” or press Enter.") :
                    L10n(L"点击「%ls」即可继续。",L"Click “%ls” to continue."),main);
                if (unknownLink) hint = w.step==Plug ? L10n(L"接上或拔下鼠标连接线。",L"Plug or unplug the mouse cable.") :
                                                       L10n(L"将鼠标连接线恢复原状。",L"Restore the mouse cable.");
                else hint = w.step==Off ? L10n(L"关掉鼠标电源，其他连接保持不变。",L"Turn off the mouse. Leave cables in place.") :
                                          L10n(L"拔下鼠标连接线，先不要插回。",L"Unplug your mouse and leave it unplugged.");
                note = detail;
            }
        }
        float radius = showReading ? 23.f : 30.f;
        float titleOffset = showReading ? 44.f : 53.f;
        float lastLine = titleOffset+(note ? 51.f : 24.f);
        float bodyBottom = showReading ? 264.f : bottom;
        float mid = Mid, center = (y+bodyBottom+radius-lastLine-6.f)*.5f;
        auto icon = done && !good ? HexColor(0xf29927) : green;
        box(MakeRect(mid-radius,center-radius,mid+radius,center+radius),
            done && !good ? MakeColor(1,.6f,.1f,.12f) : tint,radius);
        b->SetColor(icon);
        if (good) check(mid,center,2.5f,icon);
        else if (done) {
            line(mid,center-10,mid,center+2,icon,3);
            line(mid,center+9,mid,center+9.2f,icon,3);
        } else {
            DrawDeviceGlyph(w.factory.Get(),rt,b,kinds[w.kind],mid,center,showReading ? 15 : 20);
            if (w.step >= Off && w.step <= Unplug) {
                float x = mid+22, cy2 = center+20;
                box(MakeRect(x-12,cy2-12,x+12,cy2+12),surface,12);
                box(MakeRect(x-10,cy2-10,x+10,cy2+10),w.step==Off || w.step==Unplug ? sub : accent,10);
                b->SetColor(white);
                if (w.step == Plug) DrawLightningBolt(w.factory.Get(),rt,b,x,cy2,6);
                else if (w.step == On) check(x,cy2,1,white);
                else line(x-4,cy2,x+4,cy2,white,1.8f);
            }
        }
        float titleY = center+titleOffset;
        auto row = [&](float cy) { return MakeRect(Left+6,cy-12,Right-6,cy+12); };
        text(heading,row(titleY),ink,w.heading.Get());
        text(hint,row(titleY+24),sub,w.center.Get());
        if (note) text(note,row(titleY+51),*w.message ? green : sub,w.segment.Get());
        if (showReading) {
            bool bad = w.editing && _wtoi(w.digits)>100;
            auto error = HexColor(dark ? 0xff8580 : 0xc3362b);
            auto field = w.rect[Reference];
            auto button = w.rect[Record];
            line(Left+17,264,Right-17,264,edge,1);
            text(L10n(L"官方驱动显示的电量",L"Battery in the official app"),MakeRect(65,278,227,302),ink,w.label.Get());
            const wchar_t *help = L10n(L"选填，用来和 Octans 对比",L"Optional, for comparison");
            if (bad) help = L10n(L"请输入 0 到 100 的整数",L"Enter 0 to 100");
            else if (w.marked) {
                swprintf(detail,ARRAYSIZE(detail),L10n(L"已记录 %d%%，可再次填写",L"Saved %d%%. Add another."),j->reference);
                help = detail;
            }
            text(help,MakeRect(65,302,227,326),bad ? error : w.marked ? green : sub,w.small.Get());
            box(field,w.editing ? surface : bg,8);
            box(field,bad ? error : w.editing ? accent : edge,8,true);
            if (!w.pending && !w.editing) hover(Reference,8);
            if (w.editing) {
                text(w.digits,MakeRect(235,287,279,319),ink,w.action.Get());
                float caret = 258.f+4.f*float(wcslen(w.digits));
                line(caret,296,caret,310,bad ? error : green,1);
            } else text(w.pending ? L10n(L"稍候",L"Wait") : L10n(L"填写",L"Enter"),MakeRect(235,287,279,319),sub,w.segment.Get());
            text(L"%",MakeRect(276,287,300,319),sub,w.center.Get());
            box(button,CanRecord() ? tint : bg,8);
            if (CanRecord()) hover(Record,8);
            text(L10n(L"记录",L"Record"),button,CanRecord() ? green : sub,w.segment.Get());
        }
        if (!matching && !done) {
            swprintf(detail,ARRAYSIZE(detail),L10n(L"记录中  %02d:%02d",L"Recording  %02d:%02d"),w.seconds/60,w.seconds%60);
            text(detail,MakeRect(246,cy[1]-14,Right,cy[1]+14),green,w.trailing.Get());
            if (*w.target) text(w.target,MakeRect(185,cy[0]-14,Right,cy[0]+14),sub,w.trailing.Get());
        }
    }
    if (w.pending) main = w.pending == CAP_FINISH ? L10n(L"正在生成报告…",L"Creating report…") :
        w.pending == CAP_LIST ? L10n(L"正在识别…",L"Searching…") : L10n(L"正在记录…",L"Recording…");
    if (other) {
        box(w.rect[Secondary],surface,10);
        box(w.rect[Secondary],edge,10,true);
        if (!w.pending) hover(Secondary,10);
        text(other,w.rect[Secondary],w.pending ? sub : ink,w.center.Get());
    }
    if (w.rect[Retry].right) {
        box(w.rect[Retry],surface,10);
        box(w.rect[Retry],edge,10,true);
        hover(Retry,10);
        text(L10n(L"重新识别",L"Try again"),w.rect[Retry],ink,w.center.Get());
    }
    box(w.rect[Primary],w.pending ? edge : strong,10);
    if (!w.pending) hover(Primary,10);
    text(main,w.rect[Primary],w.pending ? sub : inverse,w.action.Get());
    if (rt->EndDraw()==D2DERR_RECREATE_TARGET) { w.rt.Reset(); Repaint(); }
}

void Views() {
    auto &state = GetState();
    auto j = w.job;
    AcquireSRWLockExclusive(&j->view_lock);
    j->view_count = state.device_count;
    memcpy(j->views, state.devices, state.device_count * sizeof(*state.devices));
    ReleaseSRWLockExclusive(&j->view_lock);
}
void Request(int cmd, bool skip=false) {
    auto j = w.job;
    w.pending = cmd;
    j->skipped = skip;
    Views();
    InterlockedExchange(&j->command, cmd);
    SetEvent(j->wake);
    Layout();
}
void Save() {
    // The shell save dialog keeps Explorer extensions resident in the tray process.
    wchar_t desktop[MAX_PATH], path[MAX_PATH+64];
    wcscpy_s(w.message,L10n(L"桌面保存失败，请复制报告。",L"Couldn’t save. Copy the report instead."));
    if (FAILED(SHGetFolderPathW(nullptr,CSIDL_DESKTOPDIRECTORY,nullptr,SHGFP_TYPE_CURRENT,desktop))) return;
    SYSTEMTIME t;
    GetLocalTime(&t);
    swprintf(path,ARRAYSIZE(path),L"%ls\\Octans-Diagnostics-%04u%02u%02u-%02u%02u%02u-%03u.txt",
             desktop,t.wYear,t.wMonth,t.wDay,t.wHour,t.wMinute,t.wSecond,t.wMilliseconds);
    HANDLE file = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;
    DWORD n = 0;
    bool ok = WriteFile(file,w.job->report,DWORD(w.job->length),&n,nullptr) && n == w.job->length;
    CloseHandle(file);
    if (ok) wcscpy_s(w.message,L10n(L"已将诊断报告保存到桌面。",L"Saved to your desktop."));
    else DeleteFileW(path);
}

void StartCapture(int mode) {
    auto j = w.job;
    KillTimer(w.hwnd,2);
    w.deadline = 0;
    w.rescan = false;
    j->broad = mode;
    if (mode) wcscpy_s(w.target,L10n(L"全面诊断",L"Full scan"));
    else {
        const auto &target = j->choices[j->selected];
        wcscpy_s(w.target,target.name);
        if (!w.link) {
            for (int i=1; i<=OCTANS_CONN_NEARLINK; ++i)
                if (target.conns == (1u<<i)) w.link = i;
            j->req.conn_hint = uint8_t(w.link);
        }
    }
    w.step = Normal;
    j->started = GetTickCount64();
    Request(CAP_BEGIN);
}

void Identify(int fallback, bool eventOnly=false) {
    w.fallback = fallback;
    w.job->event_only = eventOnly;
    w.rescan = false;
    Request(CAP_LIST);
}

void Tick() {
    auto j = w.job;
    Views();
    LONG64 io = InterlockedCompareExchange64(&j->io_start, 0, 0);
    if (io && GetTickCount64() >= ULONGLONG(io)+5000) CancelSynchronousIo(j->thread);
    int seconds = j->started ? int((GetTickCount64()-j->started)/1000) : 0;
    if (seconds != w.seconds) { w.seconds = seconds; Repaint(); }
    if (WaitForSingleObject(j->thread, 0) == WAIT_OBJECT_0) {
        w.editing = false;
        w.step = j->length ? Complete : Failed;
        w.pending = 0;
        KillTimer(w.hwnd,1);
        KillTimer(w.hwnd,2);
        Layout();
        return;
    }
    if (!w.pending && w.step==Match && w.deadline) {
        auto now = GetTickCount64();
        if (now>=w.deadline) { Identify(DIAG_BROAD_TIMER); return; }
        int left = int((w.deadline-now+999)/1000);
        if (w.remaining!=left) { w.remaining = left; Repaint(); }
    }
    if (!w.pending || Read(j->command)) return;
    int cmd = w.pending;
    if (cmd == CAP_BEGIN && seconds < 4) return;
    w.pending = 0;
    if (cmd == CAP_LIST) {
        if (j->selected >= 0 && j->selected < j->count) {
            StartCapture(DIAG_TARGETED);
            return;
        }
        if (w.fallback) { StartCapture(w.fallback); return; }
        if (j->arrived) { StartCapture(DIAG_BROAD_RECONNECT); return; }
        if (!w.deadline) {
            w.remaining = 12;
            w.deadline = GetTickCount64()+1000*w.remaining;
        }
        // Removal and arrival are separate notifications. Neither extends the retry deadline.
        if (GetTickCount64()>=w.deadline) { Identify(DIAG_BROAD_TIMER); return; }
        if (w.rescan) { Identify(0,true); return; }
    } else if (cmd == CAP_MARK) w.marked = true;
    else if (cmd == CAP_OFF && !j->skipped) w.step = On;
    else if (cmd == CAP_OFF || cmd == CAP_ON) w.step = Wired() ? Unplug : Plug;
    else if (cmd == CAP_CABLE || cmd == CAP_UNPLUG) {
        if (j->skipped || (cmd == CAP_CABLE) == Wired()) w.step = Extend;
        else w.step = Wired() ? Plug : Unplug;
    }
    Layout();
}

void Action(int id) {
    if (id == Close) { DestroyWindow(w.hwnd); return; }
    if (w.pending || !id || !w.rect[id].right) return;
    auto j = w.job;
    if (id == Reference) {
        w.editing = true;
        w.focus = Reference;
        Repaint();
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
    if (w.step == Pick && id < FirstLink) w.kind = id-FirstKind;
    else if (w.step == Pick && id < Reference) w.link = id-FirstLink;
    else if (w.step == Match && skip) {
        KillTimer(w.hwnd,2);
        w.step = Pick;
        w.deadline = 0;
        w.rescan = false;
        Layout();
    } else if (w.step == Match && id==Retry) Identify(DIAG_BROAD_RETRY);
    else if (w.step == Match) StartCapture(DIAG_BROAD_MANUAL);
    else if (w.step == Pick) {
        j->selected = -3;
        j->category = kinds[w.kind];
        j->req.conn_hint = uint8_t(w.link);
        w.step = Match;
        Identify(0);
    } else if (w.step == Normal && !skip) {
        w.step = Off;
        w.marked = false;
        Layout();
    } else if (w.step == Normal || w.step == Extend) Request(CAP_FINISH);
    else if (w.step < Extend) Request(w.step-Off+CAP_OFF,skip);
    else if (w.step == Complete && skip) Save();
    else if (w.step == Complete && !w.handler) {
        bool copied = FeedbackCopyUtf8(w.hwnd,j->report);
        wcscpy_s(w.message,copied ? L10n(L"完整报告已复制。",L"Full report copied.") :
                                   L10n(L"剪贴板正忙，请重试。",L"Clipboard busy. Try again."));
    } else {
        w.result = w.step == Complete ? 0 : -1;
        DestroyWindow(w.hwnd);
        return;
    }
    if (w.hwnd) Repaint();
}

int HitTest(LPARAM lp) {
    float x = GET_X_LPARAM(lp)*96.f/w.dpi, y = GET_Y_LPARAM(lp)*96.f/w.dpi;
    for (int id=Close; id>0; --id) {
        if (id==Record && !CanRecord()) continue;
        auto r = w.rect[id];
        if (x>=r.left && x<r.right && y>=r.top && y<r.bottom && (!w.pending || id==Close)) return id;
    }
    return None;
}

void Key(WPARAM key) {
    if (key==VK_ESCAPE) {
        if (w.editing) CancelReading();
        else Action(Close);
        return;
    }
    if (w.pending) return;
    if (w.editing) {
        size_t n = wcslen(w.digits);
        if (key==VK_RETURN) { Action(Record); return; }
        if (key==VK_BACK && n) w.digits[n-1]=0;
        if (key>=VK_NUMPAD0 && key<=VK_NUMPAD9) key += '0'-VK_NUMPAD0;
        if (key>='0' && key<='9' && n<3) {
            w.digits[n] = wchar_t(key);
            w.digits[n+1] = 0;
        }
        if (key!=VK_TAB) { Repaint(); return; }
        CancelReading();
        w.focus = Reference;
    }
    if (key==VK_TAB || key==VK_RIGHT || key==VK_DOWN || key==VK_LEFT || key==VK_UP) {
        int d = key==VK_LEFT || key==VK_UP || (key==VK_TAB && GetKeyState(VK_SHIFT)<0) ? -1 : 1;
        do w.focus = (w.focus+d+End)%End; while (!w.rect[w.focus].right || w.focus==Record);
        Repaint();
    } else if (key==VK_RETURN || key==VK_SPACE) Action(w.focus ? w.focus : Primary);
}

LRESULT CALLBACK Proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE:
        w.hwnd = hwnd;
        DisableWindowIme(hwnd);
        Layout();
        if (!Resources() || !SetTimer(hwnd,1,200,nullptr)) return -1;
        return 0;
    case WM_DPICHANGED: {
        auto r = reinterpret_cast<RECT *>(lp);
        w.dpi = HIWORD(wp);
        w.rt.Reset();
        SetWindowPos(hwnd,nullptr,r->left,r->top,Px(Width),Px(Height),SWP_NOZORDER);
        SetPopupCorners(hwnd,Px(Width),Px(Height),w.dpi,false);
        Repaint();
        return 0;
    }
    case WM_ERASEBKGND: return 1;
    case WM_PRINTCLIENT: Paint(reinterpret_cast<HDC>(wp)); return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        Paint(BeginPaint(hwnd,&ps));
        EndPaint(hwnd,&ps);
        return 0;
    }
    case WM_MOUSEMOVE: {
        int id = HitTest(lp);
        if (id!=w.hover) {
            w.hover = id;
            TRACKMOUSEEVENT t{sizeof(t), TME_LEAVE, hwnd, 0};
            TrackMouseEvent(&t);
            Repaint();
        }
        SetCursor(LoadCursorW(nullptr,id==Reference ? IDC_IBEAM : id ? IDC_HAND : IDC_ARROW));
        return 0;
    }
    case WM_MOUSELEAVE: w.hover = None; Repaint(); return 0;
    case WM_ACTIVATE:
        if (LOWORD(wp)==WA_INACTIVE) CancelReading();
        break;
    case WM_KILLFOCUS:
    case WM_CANCELMODE:
        CancelReading();
        break;
    case WM_LBUTTONDOWN:
        w.focus = None;
        w.pressed = HitTest(lp);
        if (w.pressed!=Reference && w.pressed!=Record) CancelReading();
        if (w.pressed) { SetCapture(hwnd); Repaint(); }
        else if (GET_Y_LPARAM(lp)<Px(45)) SendMessageW(hwnd,WM_NCLBUTTONDOWN,HTCAPTION,0);
        return 0;
    case WM_CAPTURECHANGED: w.pressed = None; Repaint(); return 0;
    case WM_LBUTTONUP: {
        int id = w.pressed;
        if (GetCapture()==hwnd) ReleaseCapture();
        if (id && id==HitTest(lp)) Action(id);
        return 0;
    }
    case WM_KEYDOWN:
        if (!(lp & (1L<<30)) || wp==VK_BACK || wp==VK_TAB) Key(wp);
        return 0;
    case WM_DEVICECHANGE:
        if (wp==DBT_DEVNODES_CHANGED && w.step>Pick && w.step<Complete) SetTimer(hwnd,2,400,nullptr);
        return TRUE;
    case WM_TIMER:
        if (wp==2) {
            KillTimer(hwnd,2);
            if (w.step==Match) {
                if (w.pending) w.rescan = true;
                else Identify(0,true);
            } else if (w.step>Match && w.step<Complete) {
                InterlockedExchange(&w.job->rescan,1);
                SetEvent(w.job->wake);
            }
        } else if (w.step<Complete) Tick();
        return 0;
    case WM_CLOSE: DestroyWindow(hwnd); return 0;
    case WM_DESTROY:
        KillTimer(hwnd, 1);
        if (w.job && w.job->thread && WaitForSingleObject(w.job->thread, 0) != WAIT_OBJECT_0) {
            InterlockedExchange(&w.job->cancel, 1);
            SetEvent(w.job->wake);
            CancelSynchronousIo(w.job->thread);
        }
        if (w.parent && IsWindow(w.parent)) EnableWindow(w.parent, TRUE);
        return 0;
    case WM_NCDESTROY: {
        Wizard old = static_cast<Wizard &&>(w);
        w = {};
        auto job = old.job;
        if (job->thread) CloseHandle(job->thread);
        if (old.handler && IsWindow(old.parent))
            old.handler(old.result, old.result ? nullptr : job->report, old.result ? 0 : job->length);
        octans_capture_release(job);
        if (old.standalone) GetState().ops.request_quit(GetState().backend_ctx);
        else if (GetState().initialized) ScheduleIdleCleanup(400);
        break;
    }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}
}

bool OpenDiagnostics(HWND parent, const octans_diag_request_t &req, DiagnosticHandler ready) {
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
    HMONITOR monitor = parent ? MonitorFromWindow(parent, MONITOR_DEFAULTTONEAREST) : MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(monitor, &mi);
    auto area = mi.rcWork;
    w.dpi = GetMonitorDpiSafe(monitor, parent);
    while ((Px(Height) > area.bottom-area.top || Px(Width) > area.right-area.left) && w.dpi > 80) w.dpi -= 4;
    WNDCLASSW cls{};
    cls.hInstance = GetModuleHandleW(nullptr);
    cls.lpszClassName = L"OctansDiagnosticsWnd";
    cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    cls.hIcon = LoadIconW(cls.hInstance, MAKEINTRESOURCEW(101));
    cls.lpfnWndProc = Proc;
    RegisterClassW(&cls);
    DWORD style = WS_POPUP;
    int width = Px(Width), height = Px(Height);
    auto win = CreateWindowExW(parent ? 0 : WS_EX_APPWINDOW, cls.lpszClassName, L10n(L"Octans 设备诊断",L"Octans Diagnostics"), style,
        (area.left+area.right-width)/2,(area.top+area.bottom-height)/2,width,height,parent,nullptr,cls.hInstance,nullptr);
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
    SetPopupCorners(win,width,height,w.dpi,false);
    FadePopup(win,true);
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
