#include "ui_settings_dlg.h"
#include "ui_i18n.h"
#include "ui_theme.h"
#include "ui_fonts.h"
#include <stdio.h>

namespace octans_ui {

static constexpr UINT_PTR TIMER_SETTINGS_ANIM = 1;

enum SettingsHit : int {
    SET_HIT_NONE = 0,
    SET_HIT_CLOSE,
    SET_HIT_AUTOSTART,
    SET_HIT_AUTO_UPDATE,
    SET_HIT_LANG_0,
    SET_HIT_LANG_1,
    SET_HIT_LANG_2,
    SET_HIT_LANG_3,
    SET_HIT_LANG_4,
    SET_HIT_LANG_5
};

struct SettingsState {
    HWND hwnd = nullptr;
    HWND owner = nullptr;
    UINT dpi = 96;
    float logical_w = 280.0f;
    float logical_h = 334.0f;

    bool ready_for_dismiss = false;
    bool done = false;
    bool mouse_tracked = false;
    int hover_zone = SET_HIT_NONE;

    bool anim_active = false;
    LARGE_INTEGER qpc_freq = {};
    LARGE_INTEGER qpc_last = {};
    float auto_pos = 0.0f;
    float auto_target = 0.0f;
    float upd_pos = 0.0f;
    float upd_target = 0.0f;
    float close_ht = 0.0f;

    D2D1_RECT_F rc_header = {};
    D2D1_RECT_F rc_close = {};
    D2D1_RECT_F rc_gen_card = {};
    D2D1_RECT_F rc_autostart = {};
    D2D1_RECT_F rc_auto_update = {};
    D2D1_RECT_F rc_lang_card = {};
    D2D1_RECT_F rc_lang[UI_LANG_COUNT] = {};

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

static void LayoutSettings(SettingsState &s) {
    const float w = 280.0f;
    s.logical_w = w;

    s.rc_header   = MakeRect(0.0f, 0.0f, w, 46.0f);
    s.rc_close    = MakeRect(w - 38.0f, 10.0f, w - 10.0f, 38.0f);

    const float pad_x = 14.0f;
    const float card_l = pad_x;
    const float card_r = w - pad_x;

    float y = 66.0f;
    float row_h = 52.0f;
    s.rc_gen_card    = MakeRect(card_l, y, card_r, y + row_h * 2.0f);
    s.rc_autostart   = MakeRect(card_l + 4.0f, y + 4.0f, card_r - 4.0f, y + row_h - 2.0f);
    s.rc_auto_update = MakeRect(card_l + 4.0f, y + row_h + 2.0f, card_r - 4.0f, y + row_h * 2.0f - 4.0f);
    y += row_h * 2.0f + 32.0f;

    /* 3 rows x 2 columns language selector grid inside its own rounded card */
    float cell_pad = 7.0f;
    float col_gap = 6.0f;
    float row_gap = 6.0f;
    float cell_h = 30.0f;
    float inner_w = (card_r - card_l) - cell_pad * 2.0f;
    float cell_w = (inner_w - col_gap) / 2.0f;
    float card_h = cell_pad * 2.0f + cell_h * 3.0f + row_gap * 2.0f;
    s.rc_lang_card = MakeRect(card_l, y, card_r, y + card_h);

    for (int i = 0; i < UI_LANG_COUNT; ++i) {
        int row = i / 2;
        int col = i % 2;
        float x0 = card_l + cell_pad + static_cast<float>(col) * (cell_w + col_gap);
        float y0 = y + cell_pad + static_cast<float>(row) * (cell_h + row_gap);
        s.rc_lang[i] = MakeRect(x0, y0, x0 + cell_w, y0 + cell_h);
    }

    s.logical_h = y + card_h + 16.0f;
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

static void RepaintSettings(SettingsState &s) {
    if (s.hwnd) {
        InvalidateRect(s.hwnd, nullptr, FALSE);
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
    bool dk = st.is_dark;
    ThemePalette pal = GetThemePalette(dk);
    ID2D1DCRenderTarget *rt = s.rt.Get();

    if (SUCCEEDED(rt->BindDC(mem_dc, &crc))) {
        rt->BeginDraw();
        rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        ApplyCrispTextRenderingParams(s.dwrite.Get(), rt);

        D2D1_COLOR_F bg_col   = dk ? HexColor(0x1C1C20, 1.0f) : HexColor(0xF3F4F7, 1.0f);
        D2D1_COLOR_F card_col = dk ? MakeColor(1, 1, 1, 0.055f) : HexColor(0xFFFFFF, 1.0f);
        D2D1_COLOR_F card_bd  = dk ? MakeColor(1, 1, 1, 0.095f) : MakeColor(0, 0, 0, 0.068f);
        D2D1_COLOR_F row_hov  = dk ? MakeColor(1, 1, 1, 0.075f) : MakeColor(0, 0, 0, 0.045f);
        D2D1_COLOR_F div_col  = dk ? MakeColor(1, 1, 1, 0.085f) : MakeColor(0, 0, 0, 0.065f);
        D2D1_COLOR_F accent   = dk ? HexColor(0x30D158, 1.0f) : HexColor(0x28B857, 1.0f);

        rt->Clear(bg_col);

        ComPtr<ID2D1SolidColorBrush> b;
        rt->CreateSolidColorBrush(pal.text_primary, b.Put());
        if (b) {
            /* Outer window border & subtle top specular */
            b->SetColor(dk ? MakeColor(1, 1, 1, 0.11f) : MakeColor(0, 0, 0, 0.085f));
            rt->DrawRoundedRectangle(
                MakeRoundedRect(MakeRect(0.5f, 0.5f, s.logical_w - 0.5f, s.logical_h - 0.5f), 7.5f, 7.5f),
                b.Get(), 1.0f
            );
            b->SetColor(dk ? MakeColor(1, 1, 1, 0.055f) : MakeColor(1, 1, 1, 0.90f));
            rt->DrawLine(MakePt(10.0f, 1.5f), MakePt(s.logical_w - 10.0f, 1.5f), b.Get(), 1.0f);

            /* Header title + horizontal sliders icon */
            b->SetColor(accent);
            DrawSettingsSlidersGlyph(rt, b.Get(), s.round_stroke.Get(), 22.0f, 24.0f, 5.8f);
            b->SetColor(pal.text_primary);
            const wchar_t *hdr_txt = Tr(STR_SETTINGS);
            rt->DrawText(hdr_txt, static_cast<UINT32>(wcslen(hdr_txt)), s.fmt_title.Get(),
                         MakeRect(34.0f, 10.0f, s.rc_close.left - 8.0f, 38.0f), b.Get());

            /* Top-right close 'X' button */
            {
                float ccx = (s.rc_close.left + s.rc_close.right) * 0.5f;
                float ccy = (s.rc_close.top + s.rc_close.bottom) * 0.5f;
                if (s.close_ht > 0.004f) {
                    b->SetColor(dk ? MakeColor(1, 1, 1, 0.095f * s.close_ht) : MakeColor(0, 0, 0, 0.060f * s.close_ht));
                    rt->FillEllipse(MakeEllipse(ccx, ccy, 12.0f, 12.0f), b.Get());
                }
                D2D1_COLOR_F base_ink = dk ? HexColor(0x9898A2, 0.85f) : HexColor(0x6E6E78, 0.85f);
                D2D1_COLOR_F hov_ink  = dk ? HexColor(0xF5F5F7, 1.0f)  : HexColor(0x1C1C1E, 1.0f);
                b->SetColor(LerpColorS(base_ink, hov_ink, s.close_ht));
                float d = 4.1f;
                rt->DrawLine(MakePt(ccx - d, ccy - d), MakePt(ccx + d, ccy + d), b.Get(), 1.35f, s.round_stroke.Get());
                rt->DrawLine(MakePt(ccx + d, ccy - d), MakePt(ccx - d, ccy + d), b.Get(), 1.35f, s.round_stroke.Get());
            }

            /* Section 1: General Card */
            b->SetColor(pal.text_secondary);
            const wchar_t *sec1 = Tr(STR_SETTINGS_GENERAL);
            rt->DrawText(sec1, static_cast<UINT32>(wcslen(sec1)), s.fmt_sec.Get(),
                         MakeRect(18.0f, 46.0f, s.logical_w - 18.0f, 64.0f), b.Get());

            auto draw_card = [&](const D2D1_RECT_F &rc) {
                if (!dk) {
                    D2D1_RECT_F sh = MakeRect(rc.left, rc.top + 1.0f, rc.right, rc.bottom + 1.0f);
                    b->SetColor(MakeColor(0, 0, 0, 0.032f));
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

            auto draw_switch_row = [&](const D2D1_RECT_F &r, int hit, const wchar_t *title, const wchar_t *desc, float pos) {
                if (s.hover_zone == hit) {
                    b->SetColor(row_hov);
                    rt->FillRoundedRectangle(MakeRoundedRect(r, 7.5f, 7.5f), b.Get());
                }
                b->SetColor(pal.text_primary);
                rt->DrawText(title, static_cast<UINT32>(wcslen(title)), s.fmt_item.Get(),
                             MakeRect(r.left + 10.0f, r.top + 6.0f, r.right - 50.0f, r.top + 25.0f), b.Get());
                b->SetColor(pal.text_muted);
                rt->DrawText(desc, static_cast<UINT32>(wcslen(desc)), s.fmt_sub.Get(),
                             MakeRect(r.left + 10.0f, r.top + 24.0f, r.right - 50.0f, r.bottom - 5.0f), b.Get());

                float ap = ClampF(pos, 0.0f, 1.0f);
                float sw_w = 34.0f, sw_h = 19.0f;
                float sw_r = r.right - 10.0f;
                float sw_l = sw_r - sw_w;
                float sw_cy = (r.top + r.bottom) * 0.5f;
                D2D1_RECT_F sw_rc = MakeRect(sw_l, sw_cy - sw_h * 0.5f, sw_r, sw_cy + sw_h * 0.5f);
                D2D1_COLOR_F off_col = dk ? MakeColor(1, 1, 1, 0.18f) : MakeColor(0, 0, 0, 0.16f);
                b->SetColor(LerpColorS(off_col, accent, ap));
                rt->FillRoundedRectangle(MakeRoundedRect(sw_rc, sw_h * 0.5f, sw_h * 0.5f), b.Get());

                float knob_r = 7.2f;
                float knob_cx = LerpF(sw_l + knob_r + 2.3f, sw_r - knob_r - 2.3f, ap);
                b->SetColor(HexColor(0xFFFFFF, 0.99f));
                rt->FillEllipse(MakeEllipse(knob_cx, sw_cy, knob_r, knob_r), b.Get());
            };

            draw_switch_row(s.rc_autostart, SET_HIT_AUTOSTART, Tr(STR_AUTOSTART), Tr(STR_AUTOSTART_DESC), s.auto_pos);
            float mid_y = (s.rc_gen_card.top + s.rc_gen_card.bottom) * 0.5f;
            b->SetColor(div_col);
            rt->DrawLine(MakePt(s.rc_gen_card.left + 12.0f, mid_y), MakePt(s.rc_gen_card.right - 12.0f, mid_y), b.Get(), 1.0f);
            draw_switch_row(s.rc_auto_update, SET_HIT_AUTO_UPDATE, Tr(STR_AUTO_UPDATE), Tr(STR_AUTO_UPDATE_DESC), s.upd_pos);

            /* Section 2: Interface Language Card */
            b->SetColor(pal.text_secondary);
            const wchar_t *sec2 = Tr(STR_SETTINGS_LANGUAGE);
            float sec2_y = s.rc_gen_card.bottom + 12.0f;
            rt->DrawText(sec2, static_cast<UINT32>(wcslen(sec2)), s.fmt_sec.Get(),
                         MakeRect(18.0f, sec2_y, s.logical_w - 18.0f, sec2_y + 18.0f), b.Get());

            draw_card(s.rc_lang_card);

            for (int i = 0; i < UI_LANG_COUNT; ++i) {
                UiLanguage lang = static_cast<UiLanguage>(i);
                bool active = (st.language == lang);
                bool hov = (s.hover_zone == (SET_HIT_LANG_0 + i));
                const D2D1_RECT_F &lr = s.rc_lang[i];

                if (active) {
                    b->SetColor(MakeColor(accent.r, accent.g, accent.b, dk ? 0.22f : 0.14f));
                    rt->FillRoundedRectangle(MakeRoundedRect(lr, 7.5f, 7.5f), b.Get());
                    b->SetColor(MakeColor(accent.r, accent.g, accent.b, dk ? 0.70f : 0.62f));
                    rt->DrawRoundedRectangle(
                        MakeRoundedRect(MakeRect(lr.left + 0.5f, lr.top + 0.5f, lr.right - 0.5f, lr.bottom - 0.5f), 7.0f, 7.0f),
                        b.Get(), 1.0f
                    );
                } else if (hov) {
                    b->SetColor(row_hov);
                    rt->FillRoundedRectangle(MakeRoundedRect(lr, 7.5f, 7.5f), b.Get());
                } else {
                    b->SetColor(dk ? MakeColor(1, 1, 1, 0.045f) : MakeColor(0, 0, 0, 0.032f));
                    rt->FillRoundedRectangle(MakeRoundedRect(lr, 7.5f, 7.5f), b.Get());
                }

                const wchar_t *lname = GetLanguageNativeName(lang);
                b->SetColor(active ? accent : (hov ? pal.text_primary : pal.text_secondary));
                rt->DrawText(lname, static_cast<UINT32>(wcslen(lname)), s.fmt_pill.Get(), lr, b.Get());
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

static void StartSettingsAnim(SettingsState &s) {
    if (!s.hwnd || s.anim_active) return;
    QueryPerformanceCounter(&s.qpc_last);
    SetTimer(s.hwnd, TIMER_SETTINGS_ANIM, 14, nullptr);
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

    float k = 1.0f - expf(-dt * 20.0f);
    bool active = false;

    auto step_val = [&](float &pos, float target) {
        if (fabsf(pos - target) > 0.004f) {
            pos = LerpF(pos, target, k);
            active = true;
        } else {
            pos = target;
        }
    };
    step_val(s.auto_pos, s.auto_target);
    step_val(s.upd_pos, s.upd_target);
    step_val(s.close_ht, (s.hover_zone == SET_HIT_CLOSE) ? 1.0f : 0.0f);

    RepaintSettings(s);
    if (!active && s.anim_active && s.hwnd) {
        KillTimer(s.hwnd, TIMER_SETTINGS_ANIM);
        s.anim_active = false;
    }
}

static int HitTestSettings(const SettingsState &s, float dx, float dy) {
    if (PtInS(s.rc_close, dx, dy)) return SET_HIT_CLOSE;
    if (PtInS(s.rc_autostart, dx, dy)) return SET_HIT_AUTOSTART;
    if (PtInS(s.rc_auto_update, dx, dy)) return SET_HIT_AUTO_UPDATE;
    for (int i = 0; i < UI_LANG_COUNT; ++i) {
        if (PtInS(s.rc_lang[i], dx, dy)) return SET_HIT_LANG_0 + i;
    }
    return SET_HIT_NONE;
}

static void DismissSettings(SettingsState &s) {
    if (s.done) return;
    s.done = true;
    if (s.hwnd) {
        ShowWindow(s.hwnd, SW_HIDE);
        PostMessageW(s.hwnd, WM_NULL, 0, 0);
    }
}

static LRESULT CALLBACK SettingsWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto *s = reinterpret_cast<SettingsState *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));

    switch (msg) {
        case WM_NCCREATE: {
            auto *cs = reinterpret_cast<CREATESTRUCTW *>(lp);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
            return DefWindowProcW(hwnd, msg, wp, lp);
        }

        case WM_TIMER:
            if (s && wp == TIMER_SETTINGS_ANIM) {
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
                int hz = HitTestSettings(*s, dx, dy);
                if (hz != s->hover_zone) {
                    int prev = s->hover_zone;
                    s->hover_zone = hz;
                    SetCursor(LoadCursorW(nullptr, (hz != SET_HIT_NONE) ? IDC_HAND : IDC_ARROW));
                    if (prev == SET_HIT_CLOSE || hz == SET_HIT_CLOSE) {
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
                    if (prev == SET_HIT_CLOSE) StartSettingsAnim(*s);
                    RepaintSettings(*s);
                }
            }
            return 0;

        case WM_LBUTTONDOWN:
            if (s) {
                float scale = static_cast<float>(s->dpi) / 96.0f;
                float dx = static_cast<float>(static_cast<short>(LOWORD(lp))) / scale;
                float dy = static_cast<float>(static_cast<short>(HIWORD(lp))) / scale;
                int hz = HitTestSettings(*s, dx, dy);
                if (hz == SET_HIT_NONE && PtInS(s->rc_header, dx, dy)) {
                    SendMessageW(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
                }
            }
            return 0;

        case WM_LBUTTONUP:
            if (s) {
                float scale = static_cast<float>(s->dpi) / 96.0f;
                float dx = static_cast<float>(static_cast<short>(LOWORD(lp))) / scale;
                float dy = static_cast<float>(static_cast<short>(HIWORD(lp))) / scale;
                int hz = HitTestSettings(*s, dx, dy);
                if (hz == SET_HIT_CLOSE) {
                    DismissSettings(*s);
                } else if (hz == SET_HIT_AUTOSTART) {
                    ActionToggleAutostart();
                    const UiState &st = GetState();
                    bool on = (st.ops.get_autostart && st.ops.get_autostart(st.backend_ctx) != 0);
                    s->auto_target = on ? 1.0f : 0.0f;
                    StartSettingsAnim(*s);
                } else if (hz == SET_HIT_AUTO_UPDATE) {
                    ActionToggleAutoCheckUpdates();
                    s->upd_target = GetState().auto_check_updates ? 1.0f : 0.0f;
                    StartSettingsAnim(*s);
                } else if (hz >= SET_HIT_LANG_0 && hz < SET_HIT_LANG_0 + UI_LANG_COUNT) {
                    ActionSetLanguage(static_cast<UiLanguage>(hz - SET_HIT_LANG_0));
                    RepaintSettings(*s);
                }
            }
            return 0;

        case WM_KEYDOWN:
            if (s && wp == VK_ESCAPE) {
                DismissSettings(*s);
                return 0;
            }
            break;

        case WM_ACTIVATE:
            if (s && LOWORD(wp) == WA_INACTIVE && s->ready_for_dismiss) {
                DismissSettings(*s);
            }
            return 0;

        case WM_ACTIVATEAPP:
            if (s && wp == FALSE && s->ready_for_dismiss) {
                DismissSettings(*s);
            }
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

        case WM_CLOSE:
            if (s) DismissSettings(*s);
            return 0;

        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void ShowSettingsDialog(HWND owner) {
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
    s.owner = owner;
    s.dpi = GetWindowDpiSafe(owner);
    QueryPerformanceFrequency(&s.qpc_freq);
    QueryPerformanceCounter(&s.qpc_last);
    bool auto_on = (st.ops.get_autostart && st.ops.get_autostart(st.backend_ctx) != 0);
    s.auto_pos = s.auto_target = auto_on ? 1.0f : 0.0f;
    s.upd_pos = s.upd_target = st.auto_check_updates ? 1.0f : 0.0f;
    LayoutSettings(s);

    float scale = static_cast<float>(s.dpi) / 96.0f;
    int px_w = static_cast<int>(ceilf(s.logical_w * scale));
    int px_h = static_cast<int>(ceilf(s.logical_h * scale));
    int margin = static_cast<int>(ceilf(8.0f * scale));

    MONITORINFO mi = {};
    mi.cbSize = sizeof(mi);
    RECT anchor_rc = {};
    int x = 0, y = 0;

    if (owner && IsWindowVisible(owner) && GetWindowRect(owner, &anchor_rc)) {
        HMONITOR mon = MonitorFromWindow(owner, MONITOR_DEFAULTTONEAREST);
        GetMonitorInfoW(mon, &mi);
        /* Open beside the menu so language switches visibly update the menu/panel live. */
        if (anchor_rc.left - margin - px_w >= mi.rcWork.left + margin) {
            x = anchor_rc.left - margin - px_w;
        } else if (anchor_rc.right + margin + px_w <= mi.rcWork.right - margin) {
            x = anchor_rc.right + margin;
        } else {
            x = (anchor_rc.left + anchor_rc.right - px_w) / 2;
        }
        y = anchor_rc.bottom - px_h;
        if (y + px_h > mi.rcWork.bottom - margin) y = mi.rcWork.bottom - margin - px_h;
        if (y < mi.rcWork.top + margin) y = mi.rcWork.top + margin;
        if (x + px_w > mi.rcWork.right - margin) x = mi.rcWork.right - margin - px_w;
        if (x < mi.rcWork.left + margin) x = mi.rcWork.left + margin;
    } else {
        POINT cur = {};
        GetCursorPos(&cur);
        HMONITOR mon = MonitorFromPoint(cur, MONITOR_DEFAULTTONEAREST);
        GetMonitorInfoW(mon, &mi);
        x = (mi.rcWork.left + mi.rcWork.right - px_w) / 2;
        y = (mi.rcWork.top + mi.rcWork.bottom - px_h) / 2;
    }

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
    if (!hwnd) return;
    s.hwnd = hwnd;
    DisableWindowIme(hwnd);

    BOOL dark_val = st.is_dark ? TRUE : FALSE;
    DwmSetWindowAttribute(hwnd, 20, &dark_val, sizeof(dark_val));
    DWORD corner = 2; /* DWMWCP_ROUND */
    DwmSetWindowAttribute(hwnd, 33, &corner, sizeof(corner));

    s.ready_for_dismiss = false;
    ShowWindow(hwnd, SW_SHOW);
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

    if (s.anim_active) {
        KillTimer(hwnd, TIMER_SETTINGS_ANIM);
        s.anim_active = false;
    }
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
    } else if (owner && IsWindow(owner) && IsWindowVisible(owner)) {
        SetForegroundWindow(owner);
        SetActiveWindow(owner);
    }
}

} /* namespace octans_ui */
