#include "ui_tray.h"
#include "ui_taskbar.h"
#include "ui_i18n.h"
#include "ui_theme.h"
#include "ui_glyphs.h"
#include "ui_brand.h"
#include "ui_fonts.h"
#include <stdio.h>

namespace octans_ui {

static constexpr UINT kSlotUidBase = 10;

/* Stable per-slot GUIDs so Windows 11 permanently remembers taskbar promotion once dragged out of '^' */
static GUID MakeSlotGuid(uint8_t slot_index) {
    GUID g = {
        0x7A4C9E10u,
        0x3B2Fu,
        0x4E81u,
        { 0x9Du, 0x20u, 0x4Fu, 0x61u, 0x8Cu, 0x10u, 0x01u, slot_index }
    };
    return g;
}

struct TraySlot {
    bool active = false;
    bool use_guid = false;
    UINT uid = 0;
    GUID guid = {};
    char device_id[64] = {};
    HICON hicon = nullptr;
    /* Render signature to avoid redundant GDI/D2D redraws and taskbar flicker */
    int sig_kind = -1;
    int sig_pct = -99;
    int sig_pwr = -1;
    int sig_low = -1;
    int sig_style = -1;
    int sig_size = -1;
    int sig_dark = -1;
    int sig_px = 0;
    wchar_t last_tip[128] = {};
};

struct TrayContext {
    HWND host_hwnd = nullptr;
    /* Slot 0 is the primary/first pinned device (and fallback when 0 devices exist).
     * Slots 1..MAX_DEVICES-1 hold additional simultaneously pinned devices. */
    TraySlot slots[MAX_DEVICES];
    ComPtr<ID2D1Factory> d2d_factory;
    ComPtr<IDWriteFactory> dwrite_factory;
    ComPtr<ID2D1StrokeStyle> round_stroke;
};

static TrayContext g_tray;

static bool DetectTaskbarDarkMode() {
    /* Manual Light/Dark in Settings must drive tray icons and the taskbar capsule too;
     * only System mode follows the OS taskbar theme. */
    const UiState &st = GetState();
    if (st.theme_mode == THEME_MODE_DARK) return true;
    if (st.theme_mode == THEME_MODE_LIGHT) return false;
    return SystemTaskbarDarkMode();
}

bool SystemTaskbarDarkMode() {
    DWORD value = 0;
    DWORD size = sizeof(value);
    LONG rc = RegGetValueW(
        HKEY_CURRENT_USER,
        L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
        L"SystemUsesLightTheme",
        RRF_RT_REG_DWORD,
        nullptr,
        &value,
        &size
    );
    if (rc == ERROR_SUCCESS) {
        return value == 0;
    }
    return DetectSystemDarkMode();
}

static UINT GetTaskbarDpi() {
    HWND taskbar = FindWindowW(L"Shell_TrayWnd", nullptr);
    if (taskbar) {
        return GetWindowDpiSafe(taskbar);
    }
    return GetWindowDpiSafe(g_tray.host_hwnd);
}

/* Render at high-res 32/40/48px edge-to-edge so Windows 11 notification area scales
 * crisply to fill the maximum tray icon footprint without dead outer margins. */
static int GetTrayIconPx(UINT dpi) {
    if (dpi >= 168) return 48;
    if (dpi >= 132) return 40;
    return 32;
}

static bool EnsureTrayFactories(bool needs_digits) {
    if (!g_tray.d2d_factory) {
        D2D1_FACTORY_OPTIONS opts = {};
        if (FAILED(D2D1CreateFactory(
                D2D1_FACTORY_TYPE_SINGLE_THREADED,
                __uuidof(ID2D1Factory),
                &opts,
                g_tray.d2d_factory.PutVoid()))) {
            return false;
        }
    }
    if (!g_tray.round_stroke) {
        D2D1_STROKE_STYLE_PROPERTIES props = {};
        props.startCap = D2D1_CAP_STYLE_ROUND;
        props.endCap = D2D1_CAP_STYLE_ROUND;
        props.dashCap = D2D1_CAP_STYLE_ROUND;
        props.lineJoin = D2D1_LINE_JOIN_ROUND;
        props.miterLimit = 10.0f;
        props.dashStyle = D2D1_DASH_STYLE_SOLID;
        g_tray.d2d_factory->CreateStrokeStyle(props, nullptr, 0, g_tray.round_stroke.Put());
    }
    if (needs_digits && !g_tray.dwrite_factory) {
        DWriteCreateFactory(
            DWRITE_FACTORY_TYPE_SHARED,
            __uuidof(IDWriteFactory),
            reinterpret_cast<IUnknown **>(g_tray.dwrite_factory.Put())
        );
    }
    return true;
}

HRESULT CreateTrayRenderTarget(const D2D1_RENDER_TARGET_PROPERTIES &props, ID2D1DCRenderTarget **out) {
    if (!g_tray.d2d_factory && !EnsureTrayFactories(false)) return E_FAIL;
    return g_tray.d2d_factory->CreateDCRenderTarget(&props, out);
}

/* Convert Direct2D premultiplied BGRA pixels -> Win32 HICON straight (un-premultiplied) BGRA.
 * Prevents Explorer's Shell_NotifyIconW from turning semi-transparent light colors into dark grey! */
static void UnpremultiplyBgra(void *bits, int w, int h) {
    auto *px = static_cast<uint8_t *>(bits);
    size_t count = static_cast<size_t>(w) * static_cast<size_t>(h);
    for (size_t i = 0; i < count; ++i) {
        uint8_t a = px[3];
        if (a > 0 && a < 255) {
            uint32_t b = (static_cast<uint32_t>(px[0]) * 255u + (a / 2u)) / a;
            uint32_t g = (static_cast<uint32_t>(px[1]) * 255u + (a / 2u)) / a;
            uint32_t r = (static_cast<uint32_t>(px[2]) * 255u + (a / 2u)) / a;
            px[0] = static_cast<uint8_t>(b > 255u ? 255u : b);
            px[1] = static_cast<uint8_t>(g > 255u ? 255u : g);
            px[2] = static_cast<uint8_t>(r > 255u ? 255u : r);
        }
        px += 4;
    }
}

/* Render maximum-radius transparent-interior crisp anti-aliased D2D tray icon -> HICON.
 * Supports:
 *   - TRAY_STYLE_RING_GLYPH  : Full-bleed circular battery ring + centered panel-style white device icon
 *   - TRAY_STYLE_ICON_NUMBER : Split-stack top device icon (+ charging bolt) + bottom bold colored battery number */
static HICON RenderTrayIcon(
    const octans_device_view_t *dev,
    TrayStyle style,
    float tray_scale,
    int icon_px,
    bool tb_dark,
    int samples = 1,
    CapsuleInk *ink = nullptr
) {
    const bool needs_digits = dev && (style == TRAY_STYLE_PULSAR || style == TRAY_STYLE_QUASAR);
    if (!EnsureTrayFactories(needs_digits)) return nullptr;
    if (icon_px < 16) icon_px = 16;
    constexpr int max_px = 128;
    if (icon_px > max_px) icon_px = max_px;
    float s = ClampF(tray_scale, 0.0f, kMaxTrayScale);
    float s01 = ClampF(s, 0.0f, 1.0f);
    float s_extra = ClampF((s - 1.0f) / (kMaxTrayScale - 1.0f), 0.0f, 1.0f);

    ThemePalette pal = GetThemePalette(tb_dark);

    BITMAPINFO bmi = {};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = icon_px;
    bmi.bmiHeader.biHeight = -icon_px; /* top-down DIB */
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void *bits = nullptr;
    HDC screen_dc = GetDC(nullptr);
    HDC mem_dc = CreateCompatibleDC(screen_dc);
    HBITMAP color_bmp = CreateDIBSection(mem_dc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (screen_dc) ReleaseDC(nullptr, screen_dc);

    if (!mem_dc || !color_bmp || !bits) {
        if (color_bmp) DeleteObject(color_bmp);
        if (mem_dc) DeleteDC(mem_dc);
        return nullptr;
    }

    memset(bits, 0, static_cast<size_t>(icon_px) * static_cast<size_t>(icon_px) * 4u);
    HGDIOBJ old_bmp = SelectObject(mem_dc, color_bmp);

    D2D1_RENDER_TARGET_PROPERTIES rt_props = {};
    rt_props.type = D2D1_RENDER_TARGET_TYPE_SOFTWARE;
    rt_props.pixelFormat.format = DXGI_FORMAT_B8G8R8A8_UNORM;
    rt_props.pixelFormat.alphaMode = D2D1_ALPHA_MODE_PREMULTIPLIED;
    rt_props.dpiX = 96.0f;
    rt_props.dpiY = 96.0f;
    rt_props.usage = D2D1_RENDER_TARGET_USAGE_NONE;
    rt_props.minLevel = D2D1_FEATURE_LEVEL_DEFAULT;

    ComPtr<ID2D1DCRenderTarget> rt;
    HRESULT hr = CreateTrayRenderTarget(rt_props, rt.Put());
    if (SUCCEEDED(hr)) {
        RECT rc = { 0, 0, icon_px, icon_px };
        hr = rt->BindDC(mem_dc, &rc);
        if (SUCCEEDED(hr)) {
            rt->BeginDraw();
            rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
            /* Pure 100% transparent background — ZERO grey circle! */
            rt->Clear(MakeColor(0.0f, 0.0f, 0.0f, 0.0f));

            float sz = static_cast<float>(icon_px);
            float cx = sz * 0.5f;
            float cy = sz * 0.5f;
            bool ended_draw = false;

            if (!dev) {
                /* 0 pinned devices or no device detected: standalone transparent Octans Logo. */
                float logo_r = (s <= 1.0f)
                    ? (sz * LerpF(0.38f, 0.48f, s01))
                    : (sz * LerpF(0.48f, 0.50f, s_extra));
                DrawOctansLogo(
                    g_tray.d2d_factory.Get(),
                    rt.Get(),
                    cx, cy,
                    logo_r,
                    tb_dark,
                    true,
                    1.0f,
                    1.0f
                );
            } else if (style == TRAY_STYLE_OCTANS) {
                /* =====================================================================
                 * SCHEME 1 (Octans, Default): Full-bleed Liquid Silhouette Fill
                 * Static smooth 3-stop translucent gradient matching octans_liquid_battery_kit.
                 * ===================================================================== */
                float pct = (dev->battery_percent >= 0)
                    ? ClampF(static_cast<float>(dev->battery_percent) / 100.0f, 0.0f, 1.0f)
                    : 0.0f;
                LiquidGradientColors lc = GetDeviceLiquidColors(*dev, pal);
                D2D1_COLOR_F trk_col  = tb_dark
                    ? MakeColor(1.0f, 1.0f, 1.0f, 0.28f)
                    : MakeColor(0.08f, 0.12f, 0.18f, 0.24f);
                D2D1_COLOR_F det_col  = tb_dark
                    ? HexColor(0x18181A, 0.96f)
                    : HexColor(0xFFFFFF, 0.96f);

                /* 48x48 viewBox has ~5px..12px inner padding depending on peripheral kind;
                 * boost sil_sz cleanly so at s=0.50 the actual device silhouette spans ~90% of sz! */
                bool is_wide_sil = (dev->kind == OCTANS_DEV_KEYBOARD || dev->kind == OCTANS_DEV_GAMEPAD);
                float base_50 = is_wide_sil ? 1.12f : 1.22f;
                float sil_ratio = (s01 <= 0.50f)
                    ? LerpF(base_50 * 0.78f, base_50, s01 * 2.0f)
                    : LerpF(base_50, base_50 * 1.08f, (s01 - 0.50f) * 2.0f);
                if (s_extra > 0.0f) {
                    float sil_max = is_wide_sil ? 1.28f : 1.36f;
                    sil_ratio = LerpF(base_50 * 1.08f, sil_max, s_extra);
                }
                float sil_sz = sz * sil_ratio;
                DrawLiquidSilhouetteGlyph(
                    g_tray.d2d_factory.Get(),
                    rt.Get(),
                    g_tray.round_stroke.Get(),
                    dev->kind,
                    cx, cy,
                    sil_sz,
                    pct,
                    lc.top, lc.mid, lc.bot, lc.wave_back,
                    trk_col,
                    det_col,
                    -1.0f,
                    1.0f
                );

                if (dev->power_state == OCTANS_PWR_CHARGING) {
                    float br = sz * 0.20f;
                    float bx = sz - br - 0.5f;
                    float by = sz - br - 0.5f;
                    ComPtr<ID2D1SolidColorBrush> bg_b, bolt_b;
                    rt->CreateSolidColorBrush(
                        tb_dark ? HexColor(0x18181A, 0.98f) : HexColor(0xFFFFFF, 0.98f),
                        bg_b.Put()
                    );
                    rt->CreateSolidColorBrush(lc.mid, bolt_b.Put());
                    if (bg_b) rt->FillEllipse(MakeEllipse(bx, by, br, br), bg_b.Get());
                    if (bolt_b) DrawLightningBolt(g_tray.d2d_factory.Get(), rt.Get(), bolt_b.Get(), bx, by, br * 0.88f);
                }
            } else if (style == TRAY_STYLE_QUASAR && g_tray.dwrite_factory) {
                /* =====================================================================
                 * SCHEME 4 (Quasar): Refined hollow device outline + hero 1:1
                 * Anthropic Serif digits breaking cleanly with transparent knockout.
                 * ===================================================================== */
                bool muted_dev = IsDeviceMuted(*dev);
                D2D1_COLOR_F line_col = tb_dark
                    ? HexColor(0xF1F5F9, muted_dev ? 0.36f : 0.76f)
                    : HexColor(0x1E2430, muted_dev ? 0.42f : 0.82f);

                D2D1_COLOR_F num_col = GetDeviceAccentColor(*dev, pal, TRAY_STYLE_QUASAR);
                if (!muted_dev && dev->battery_percent >= 0) {
                    if (!tb_dark) {
                        if (dev->power_state == OCTANS_PWR_CHARGING) {
                            num_col = HexColor(0x14B4FF, 1.0f);
                        } else if (dev->power_state == OCTANS_PWR_FULL || dev->battery_percent > 40) {
                            num_col = HexColor(0x0EA85C, 1.0f);
                        } else if (dev->is_low_battery || dev->battery_percent <= 10) {
                            num_col = HexColor(0xFF4258, 1.0f);
                        } else {
                            num_col = HexColor(0xFF9814, 1.0f);
                        }
                    } else {
                        if (dev->power_state == OCTANS_PWR_CHARGING) {
                            num_col = HexColor(0x46C8FF, 1.0f);
                        } else if (dev->power_state == OCTANS_PWR_FULL || dev->battery_percent > 40) {
                            num_col = HexColor(0x24CC7A, 1.0f);
                        } else if (dev->is_low_battery || dev->battery_percent <= 10) {
                            num_col = HexColor(0xFF6475, 1.0f);
                        } else {
                            num_col = HexColor(0xFFB838, 1.0f);
                        }
                    }
                }

                /* Pass 1: Render dedicated refined hollow device frame filling the legal 16x16 DIP footprint */
                float box_scale = (s_extra > 0.0f)
                    ? 1.00f
                    : ((s01 <= 0.50f) ? LerpF(0.88f, 0.98f, s01 * 2.0f) : LerpF(0.98f, 1.00f, (s01 - 0.50f) * 2.0f));
                ComPtr<ID2D1SolidColorBrush> line_brush;
                rt->CreateSolidColorBrush(line_col, line_brush.Put());
                if (line_brush) {
                    DrawPulsarDeviceFrame(
                        g_tray.d2d_factory.Get(),
                        rt.Get(),
                        line_brush.Get(),
                        g_tray.round_stroke.Get(),
                        dev->kind,
                        cx, cy,
                        sz * box_scale
                    );
                }
                rt->EndDraw();

                uint8_t bg_buf[max_px * max_px * 4];
                size_t px_count = static_cast<size_t>(icon_px) * static_cast<size_t>(icon_px);
                size_t byte_len = px_count * 4u;
                memcpy(bg_buf, bits, byte_len);

                /* Prepare HUGE 1:1 geometric sans-serif hero digits */
                wchar_t num_buf[8] = {};
                if (dev->power_state == OCTANS_PWR_OFFLINE || dev->battery_percent < 0) {
                    wcscpy(num_buf, L"--");
                } else {
                    _snwprintf(num_buf, 7, L"%d", static_cast<int>(dev->battery_percent));
                }
                UINT32 nlen = static_cast<UINT32>(wcslen(num_buf));

                /* Compute a uniform 3-digit baseline font size so 1-, 2-, and 3-digit
                 * numbers share identical height rather than inflating shorter strings. */
                float cap_frac = (s_extra > 0.0f)
                    ? LerpF(0.58f, 0.63f, s_extra)
                    : LerpF(0.50f, 0.58f, s01);
                float font_sz = (sz * cap_frac) / 0.690f;
                float max_w = sz * 0.99f;

                {
                    ComPtr<IDWriteTextFormat> ref_fmt;
                    ComPtr<IDWriteTextLayout> ref_layout;
                    if (CreatePulsarDigitFormat(g_tray.dwrite_factory.Get(), DWRITE_FONT_WEIGHT_BOLD, font_sz, ref_fmt) &&
                        SUCCEEDED(g_tray.dwrite_factory->CreateTextLayout(L"100", 3, ref_fmt.Get(), sz * 2.5f, sz * 2.0f, ref_layout.Put()))) {
                        DWRITE_TEXT_METRICS rtm = {};
                        if (SUCCEEDED(ref_layout->GetMetrics(&rtm)) && rtm.width > max_w && rtm.width > 0.1f) {
                            font_sz *= (max_w / rtm.width);
                        }
                    }
                }
                if (nlen == 1) {
                    font_sz *= 1.08f;
                }

                ComPtr<IDWriteTypography> typo;
                if (nlen < 3 && SUCCEEDED(g_tray.dwrite_factory->CreateTypography(typo.Put()))) {
                    DWRITE_FONT_FEATURE feat = {};
                    feat.nameTag = DWRITE_FONT_FEATURE_TAG_TABULAR_FIGURES;
                    feat.parameter = 1;
                    typo->AddFontFeature(feat);
                }

                ComPtr<IDWriteTextFormat> fmt;
                ComPtr<IDWriteTextLayout> layout;
                DWRITE_TEXT_METRICS tm = {};
                DWRITE_LINE_METRICS lm = {};
                UINT32 lc = 0;
                bool has_layout = false;

                if (CreatePulsarDigitFormat(g_tray.dwrite_factory.Get(), DWRITE_FONT_WEIGHT_BOLD, font_sz, fmt) &&
                    SUCCEEDED(g_tray.dwrite_factory->CreateTextLayout(num_buf, nlen, fmt.Get(), sz * 2.5f, sz * 2.0f, layout.Put()))) {
                    if (typo) {
                        DWRITE_TEXT_RANGE rng = { 0, nlen };
                        layout->SetTypography(typo.Get(), rng);
                    }
                    layout->GetMetrics(&tm);
                    layout->GetLineMetrics(&lm, 1, &lc);

                    if (tm.width > max_w && tm.width > 0.1f) {
                        font_sz *= (max_w / tm.width);
                        ComPtr<IDWriteTextFormat> fit_fmt;
                        ComPtr<IDWriteTextLayout> fit_layout;
                        if (CreatePulsarDigitFormat(g_tray.dwrite_factory.Get(), DWRITE_FONT_WEIGHT_BOLD, font_sz, fit_fmt) &&
                            SUCCEEDED(g_tray.dwrite_factory->CreateTextLayout(num_buf, nlen, fit_fmt.Get(), sz * 2.5f, sz * 2.0f, fit_layout.Put()))) {
                            if (typo) {
                                DWRITE_TEXT_RANGE rng = { 0, nlen };
                                fit_layout->SetTypography(typo.Get(), rng);
                            }
                            layout.Reset(fit_layout.Get());
                            layout->AddRef();
                            layout->GetMetrics(&tm);
                            layout->GetLineMetrics(&lm, 1, &lc);
                        }
                    }
                    has_layout = true;
                }

                float baseline = (lc > 0 && lm.baseline > 1.0f) ? lm.baseline : (font_sz * 0.85f);
                float draw_x = cx - tm.width * 0.5f - tm.left;
                float bot_pad = sz * ((s_extra > 0.0f)
                    ? LerpF(0.06f, 0.05f, s_extra)
                    : LerpF(0.09f, 0.06f, s01));
                if (dev->kind == OCTANS_DEV_SPEAKER) {
                    bot_pad = sz * ((s_extra > 0.0f)
                        ? LerpF(0.008f, 0.005f, s_extra)
                        : LerpF(0.018f, 0.008f, s01));
                }
                float draw_y = (sz - bot_pad) - baseline;

                bool show_bolt = (dev->power_state == OCTANS_PWR_CHARGING);
                float bolt_x = sz - sz * 0.16f;
                float bolt_y = sz * 0.17f;
                float bolt_r = sz * 0.155f;

                /* Pass 2: Crisp knockout cushion breaking overlapped lines cleanly */
                rt->BeginDraw();
                rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
                rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
                rt->Clear(MakeColor(0.0f, 0.0f, 0.0f, 0.0f));
                ComPtr<ID2D1SolidColorBrush> mask_brush;
                rt->CreateSolidColorBrush(HexColor(0xFFFFFF, 1.0f), mask_brush.Put());
                if (mask_brush) {
                    float halo_r = sz * 0.045f;
                    static const float kOffX[8] = { 1.0f, 0.7071f, 0.0f, -0.7071f, -1.0f, -0.7071f, 0.0f, 0.7071f };
                    static const float kOffY[8] = { 0.0f, 0.7071f, 1.0f,  0.7071f,  0.0f, -0.7071f, -1.0f, -0.7071f };
                    if (has_layout) {
                        rt->DrawTextLayout(MakePt(draw_x, draw_y), layout.Get(), mask_brush.Get(), D2D1_DRAW_TEXT_OPTIONS_NONE);
                        for (int k = 0; k < 8; ++k) {
                            rt->DrawTextLayout(
                                MakePt(draw_x + kOffX[k] * halo_r, draw_y + kOffY[k] * halo_r),
                                layout.Get(), mask_brush.Get(), D2D1_DRAW_TEXT_OPTIONS_NONE
                            );
                        }
                    }
                    if (show_bolt) {
                        rt->FillEllipse(MakeEllipse(bolt_x, bolt_y, bolt_r + halo_r * 0.75f, bolt_r + halo_r * 0.75f), mask_brush.Get());
                    }
                }
                rt->EndDraw();

                auto *raw_bits = static_cast<uint8_t *>(bits);
                for (size_t i = 0; i < px_count; ++i) {
                    uint8_t ma = raw_bits[i * 4u + 3u];
                    if (ma > 0) {
                        float keep = 1.0f - (static_cast<float>(ma) / 255.0f);
                        uint8_t *bg = bg_buf + i * 4u;
                        for (int c = 0; c < 4; ++c) {
                            bg[c] = static_cast<uint8_t>(roundf(static_cast<float>(bg[c]) * keep));
                        }
                    }
                }

                /* Pass 3: Render crisp foreground digits (+ bolt) and SrcOver composite over hollow outline */
                rt->BeginDraw();
                rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
                rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
                rt->Clear(MakeColor(0.0f, 0.0f, 0.0f, 0.0f));
                ComPtr<ID2D1SolidColorBrush> num_brush;
                rt->CreateSolidColorBrush(num_col, num_brush.Put());
                if (num_brush) {
                    if (has_layout) {
                        float emb = sz * 0.011f;
                        rt->DrawTextLayout(MakePt(draw_x - emb, draw_y), layout.Get(), num_brush.Get(), D2D1_DRAW_TEXT_OPTIONS_NONE);
                        rt->DrawTextLayout(MakePt(draw_x + emb, draw_y), layout.Get(), num_brush.Get(), D2D1_DRAW_TEXT_OPTIONS_NONE);
                        rt->DrawTextLayout(MakePt(draw_x, draw_y + emb * 0.40f), layout.Get(), num_brush.Get(), D2D1_DRAW_TEXT_OPTIONS_NONE);
                        rt->DrawTextLayout(MakePt(draw_x, draw_y), layout.Get(), num_brush.Get(), D2D1_DRAW_TEXT_OPTIONS_NONE);
                    }
                    if (show_bolt) {
                        DrawLightningBolt(g_tray.d2d_factory.Get(), rt.Get(), num_brush.Get(), bolt_x, bolt_y, bolt_r);
                    }
                }
                rt->EndDraw();
                ended_draw = true;

                for (size_t i = 0; i < px_count; ++i) {
                    uint8_t *fg = raw_bits + i * 4u;
                    const uint8_t *bg = bg_buf + i * 4u;
                    uint32_t inv_a = 255u - static_cast<uint32_t>(fg[3]);
                    for (int c = 0; c < 4; ++c) {
                        uint32_t v = static_cast<uint32_t>(fg[c]) + ((static_cast<uint32_t>(bg[c]) * inv_a + 127u) / 255u);
                        fg[c] = static_cast<uint8_t>(v > 255u ? 255u : v);
                    }
                }
            } else if (style == TRAY_STYLE_PULSAR && g_tray.dwrite_factory) {
                /* =====================================================================
                 * SCHEME 3 (Pulsar): Clean stacked 1:1 top device icon + 1:1 bottom
                 * Anthropic Serif battery percentage (no horizontal stretching, generous
                 * bottom clearance so curved digit bottoms never clip on taskbar).
                 * ===================================================================== */
                bool muted_dev = IsDeviceMuted(*dev);
                D2D1_COLOR_F glyph_ink = muted_dev
                    ? (tb_dark ? HexColor(0xAEAEB2, 0.72f) : HexColor(0x636366, 0.78f))
                    : (tb_dark ? HexColor(0xF2F4F8, 0.98f) : HexColor(0x2F3746, 0.96f));

                D2D1_COLOR_F num_col = GetDeviceAccentColor(*dev, pal, TRAY_STYLE_PULSAR);
                if (!muted_dev && dev->battery_percent >= 0) {
                    if (!tb_dark) {
                        if (dev->power_state == OCTANS_PWR_CHARGING) {
                            num_col = HexColor(0x14B4FF, 1.0f);
                        } else if (dev->power_state == OCTANS_PWR_FULL || dev->battery_percent > 40) {
                            num_col = HexColor(0x0EA85C, 1.0f);
                        } else if (dev->is_low_battery || dev->battery_percent <= 10) {
                            num_col = HexColor(0xFF4258, 1.0f);
                        } else {
                            num_col = HexColor(0xFF9814, 1.0f);
                        }
                    } else {
                        if (dev->power_state == OCTANS_PWR_CHARGING) {
                            num_col = HexColor(0x46C8FF, 1.0f);
                        } else if (dev->power_state == OCTANS_PWR_FULL || dev->battery_percent > 40) {
                            num_col = HexColor(0x24CC7A, 1.0f);
                        } else if (dev->is_low_battery || dev->battery_percent <= 10) {
                            num_col = HexColor(0xFF6475, 1.0f);
                        } else {
                            num_col = HexColor(0xFFB838, 1.0f);
                        }
                    }
                }

                ComPtr<ID2D1SolidColorBrush> ink_brush, num_brush;
                rt->CreateSolidColorBrush(glyph_ink, ink_brush.Put());
                rt->CreateSolidColorBrush(num_col, num_brush.Put());

                float top_pad = (s01 <= 0.50f)
                    ? LerpF(sz * 0.065f, sz * 0.015f, s01 * 2.0f)
                    : LerpF(sz * 0.015f, sz * 0.005f, (s01 - 0.50f) * 2.0f);
                float bot_pad = (s01 <= 0.50f)
                    ? LerpF(sz * 0.080f, sz * 0.052f, s01 * 2.0f)
                    : LerpF(sz * 0.052f, sz * 0.048f, (s01 - 0.50f) * 2.0f);
                if (s_extra > 0.0f) {
                    top_pad = LerpF(sz * 0.005f, sz * 0.002f, s_extra);
                    bot_pad = LerpF(sz * 0.048f, sz * 0.045f, s_extra);
                }
                float gap_px = (s_extra > 0.0f)
                    ? LerpF(sz * 0.036f, sz * 0.030f, s_extra)
                    : LerpF(sz * 0.050f, sz * 0.036f, s01);
                if (gap_px < 1.25f) gap_px = 1.25f;
                float unit_h = sz - top_pad - bot_pad;
                float target_icon_h = (unit_h - gap_px) * 0.57f;

                float h_fac = 1.16f, w_fac = 0.88f;
                switch (dev->kind) {
                    case OCTANS_DEV_MOUSE:    h_fac = 2.10f; w_fac = 0.72f; break;
                    case OCTANS_DEV_KEYBOARD: h_fac = 1.38f; w_fac = 1.06f; break;
                    case OCTANS_DEV_HEADSET:  h_fac = 1.78f; w_fac = 0.99f; break;
                    case OCTANS_DEV_GAMEPAD:  h_fac = 1.52f; w_fac = 1.11f; break;
                    case OCTANS_DEV_EARBUDS:  h_fac = 1.92f; w_fac = 1.02f; break;
                    case OCTANS_DEV_SPEAKER:  h_fac = 1.785f; w_fac = 0.745f; break;
                    case OCTANS_DEV_STYLUS:   h_fac = 1.52f; w_fac = 0.65f; break;
                    default:                  h_fac = 1.16f; w_fac = 0.88f; break;
                }
                float g_half = target_icon_h / h_fac;
                float max_w_half = sz * 0.485f;
                if (g_half * w_fac > max_w_half) g_half = max_w_half / w_fac;
                float visual_half_h = (g_half * h_fac) * 0.5f;
                float g_cy = top_pad + visual_half_h;
                float icon_bottom = g_cy + visual_half_h;

                if (ink_brush) {
                    DrawDeviceGlyph(g_tray.d2d_factory.Get(), rt.Get(), ink_brush.Get(), dev->kind, cx, g_cy, g_half, true);
                }

                if (dev->power_state == OCTANS_PWR_CHARGING && num_brush) {
                    float br = sz * ((s_extra > 0.0f) ? LerpF(0.150f, 0.162f, s_extra) : LerpF(0.128f, 0.150f, s01));
                    float bx = sz - br - 0.5f;
                    float by = g_cy;
                    if (by + br > icon_bottom) by = icon_bottom - br;
                    if (by - br < 0.5f) by = br + 0.5f;
                    ComPtr<ID2D1SolidColorBrush> bg_b;
                    rt->CreateSolidColorBrush(
                        tb_dark ? HexColor(0x18181A, 0.96f) : HexColor(0xFFFFFF, 0.96f),
                        bg_b.Put()
                    );
                    if (bg_b) rt->FillEllipse(MakeEllipse(bx, by, br, br), bg_b.Get());
                    DrawLightningBolt(g_tray.d2d_factory.Get(), rt.Get(), num_brush.Get(), bx, by, br * 0.86f);
                }

                wchar_t num_buf[8] = {};
                if (dev->power_state == OCTANS_PWR_OFFLINE || dev->battery_percent < 0) {
                    wcscpy(num_buf, L"--");
                } else {
                    _snwprintf(num_buf, 7, L"%d", static_cast<int>(dev->battery_percent));
                }
                UINT32 nlen = static_cast<UINT32>(wcslen(num_buf));

                float want_top = icon_bottom + gap_px;
                float want_bot = sz - bot_pad;
                float band_h = want_bot - want_top;
                float want_h = (band_h > sz * 0.43f) ? (sz * 0.43f) : band_h;
                if (want_h < 6.0f) want_h = 6.0f;
                float font_sz = want_h / 0.690f;
                float max_w = sz * 0.96f;

                {
                    ComPtr<IDWriteTextFormat> ref_fmt;
                    ComPtr<IDWriteTextLayout> ref_layout;
                    if (CreatePulsarDigitFormat(g_tray.dwrite_factory.Get(), DWRITE_FONT_WEIGHT_BOLD, font_sz, ref_fmt) &&
                        SUCCEEDED(g_tray.dwrite_factory->CreateTextLayout(L"100", 3, ref_fmt.Get(), sz * 2.5f, sz * 2.0f, ref_layout.Put()))) {
                        DWRITE_TEXT_METRICS rtm = {};
                        if (SUCCEEDED(ref_layout->GetMetrics(&rtm)) && rtm.width > max_w && rtm.width > 0.1f) {
                            font_sz *= (max_w / rtm.width);
                        }
                    }
                }
                if (nlen == 1) {
                    font_sz *= 1.06f;
                    if (font_sz * 0.690f > band_h) {
                        font_sz = band_h / 0.690f;
                    }
                }

                ComPtr<IDWriteTypography> typo;
                if (nlen < 3 && SUCCEEDED(g_tray.dwrite_factory->CreateTypography(typo.Put()))) {
                    DWRITE_FONT_FEATURE feat = {};
                    feat.nameTag = DWRITE_FONT_FEATURE_TAG_TABULAR_FIGURES;
                    feat.parameter = 1;
                    typo->AddFontFeature(feat);
                }

                ComPtr<IDWriteTextFormat> fmt;
                ComPtr<IDWriteTextLayout> layout;
                DWRITE_TEXT_METRICS tm = {};
                DWRITE_LINE_METRICS lm = {};
                UINT32 lc = 0;

                if (num_brush &&
                    CreatePulsarDigitFormat(g_tray.dwrite_factory.Get(), DWRITE_FONT_WEIGHT_BOLD, font_sz, fmt) &&
                    SUCCEEDED(g_tray.dwrite_factory->CreateTextLayout(num_buf, nlen, fmt.Get(), sz * 2.5f, sz * 2.0f, layout.Put()))) {
                    if (typo) {
                        DWRITE_TEXT_RANGE rng = { 0, nlen };
                        layout->SetTypography(typo.Get(), rng);
                    }
                    layout->GetMetrics(&tm);
                    layout->GetLineMetrics(&lm, 1, &lc);

                    if (tm.width > max_w && tm.width > 0.1f) {
                        font_sz *= (max_w / tm.width);
                        ComPtr<IDWriteTextFormat> fit_fmt;
                        ComPtr<IDWriteTextLayout> fit_layout;
                        if (CreatePulsarDigitFormat(g_tray.dwrite_factory.Get(), DWRITE_FONT_WEIGHT_BOLD, font_sz, fit_fmt) &&
                            SUCCEEDED(g_tray.dwrite_factory->CreateTextLayout(num_buf, nlen, fit_fmt.Get(), sz * 2.5f, sz * 2.0f, fit_layout.Put()))) {
                            if (typo) {
                                DWRITE_TEXT_RANGE rng = { 0, nlen };
                                fit_layout->SetTypography(typo.Get(), rng);
                            }
                            layout.Reset(fit_layout.Get());
                            layout->AddRef();
                            layout->GetMetrics(&tm);
                            layout->GetLineMetrics(&lm, 1, &lc);
                        }
                    }

                    float baseline = (lc > 0 && lm.baseline > 1.0f) ? lm.baseline : (font_sz * 0.85f);
                    float cap_h_actual = font_sz * 0.690f;
                    float digit_cy = (want_top + want_bot) * 0.5f;
                    float draw_x = cx - tm.width * 0.5f - tm.left;
                    float draw_y = digit_cy + cap_h_actual * 0.5f - baseline;
                    if (draw_y + baseline > want_bot) {
                        draw_y = want_bot - baseline;
                    }

                    float emb = sz * 0.008f;
                    rt->DrawTextLayout(MakePt(draw_x - emb, draw_y), layout.Get(), num_brush.Get(), D2D1_DRAW_TEXT_OPTIONS_NONE);
                    rt->DrawTextLayout(MakePt(draw_x + emb, draw_y), layout.Get(), num_brush.Get(), D2D1_DRAW_TEXT_OPTIONS_NONE);
                    rt->DrawTextLayout(MakePt(draw_x, draw_y + emb * 0.35f), layout.Get(), num_brush.Get(), D2D1_DRAW_TEXT_OPTIONS_NONE);
                    rt->DrawTextLayout(MakePt(draw_x, draw_y), layout.Get(), num_brush.Get(), D2D1_DRAW_TEXT_OPTIONS_NONE);
                }
            } else {
                /* =====================================================================
                 * SCHEME 2 (Nebula): Truly proportional Circular Battery Ring + Inner Glyph
                 * Slider genuinely scales overall radius + inner glyph together while keeping
                 * constant proportional stroke ratio and zero flat-edge clipping.
                 * ===================================================================== */
                float max_outer_r = sz * 0.5f;
                float outer_r = (s01 <= 0.50f)
                    ? LerpF(sz * 0.360f, sz * 0.495f, s01 * 2.0f)
                    : LerpF(sz * 0.495f, max_outer_r, (s01 - 0.50f) * 2.0f);
                if (s_extra > 0.0f) {
                    outer_r = max_outer_r;
                }
                if (outer_r > max_outer_r) outer_r = max_outer_r;

                /* Slightly sleeker proportional ring at higher scales so inner glyph opens up larger with generous clearance */
                float stroke_mul = (s01 <= 0.50f)
                    ? 0.185f
                    : LerpF(0.185f, 0.175f, (s01 - 0.50f) * 2.0f);
                if (s_extra > 0.0f) {
                    stroke_mul = LerpF(0.175f, 0.168f, s_extra);
                }
                float stroke = outer_r * stroke_mul;
                if (stroke < 2.0f) stroke = 2.0f;

                float radius = outer_r - (stroke * 0.5f);
                float inner_r = radius - (stroke * 0.5f);

                D2D1_COLOR_F track_col = tb_dark
                    ? MakeColor(1.0f, 1.0f, 1.0f, 0.24f)
                    : MakeColor(0.0f, 0.0f, 0.0f, 0.16f);
                ComPtr<ID2D1SolidColorBrush> track_brush;
                rt->CreateSolidColorBrush(track_col, track_brush.Put());
                if (track_brush) {
                    rt->DrawEllipse(MakeEllipse(cx, cy, radius, radius), track_brush.Get(), stroke);
                }

                float pct = (dev->battery_percent >= 0)
                    ? ClampF(static_cast<float>(dev->battery_percent) / 100.0f, 0.0f, 1.0f)
                    : 0.0f;
                D2D1_COLOR_F ring_col = GetDeviceAccentColor(*dev, pal, TRAY_STYLE_NEBULA);
                ComPtr<ID2D1SolidColorBrush> ring_brush;
                rt->CreateSolidColorBrush(ring_col, ring_brush.Put());
                if (ring_brush && pct > 0.0f) {
                    DrawBatteryRingArc(
                        g_tray.d2d_factory.Get(),
                        rt.Get(),
                        ring_brush.Get(),
                        g_tray.round_stroke.Get(),
                        cx, cy,
                        radius,
                        stroke,
                        pct,
                        false
                    );
                }

                /* Sleek hollow vector outline (refined cool slate on light, soft white on dark; NO white fill!) */
                D2D1_COLOR_F glyph_ink = IsDeviceMuted(*dev)
                    ? (tb_dark ? HexColor(0xAEAEB2, 0.68f) : HexColor(0x78808D, 0.72f))
                    : (tb_dark ? HexColor(0xF2F4F8, 0.94f) : HexColor(0x464E5C, 0.90f));
                const float white = 0.25f * NebulaInkStep(dev->id);
                glyph_ink.r = LerpF(glyph_ink.r, 1.f, white);
                glyph_ink.g = LerpF(glyph_ink.g, 1.f, white);
                glyph_ink.b = LerpF(glyph_ink.b, 1.f, white);
                glyph_ink.a = LerpF(glyph_ink.a, IsDeviceMuted(*dev) ? 0.55f : 1.f, white);
                ComPtr<ID2D1SolidColorBrush> ink_brush;
                rt->CreateSolidColorBrush(glyph_ink, ink_brush.Put());

                if (ink_brush) {
                    float diag_factor = 0.95f;
                    switch (dev->kind) {
                        case OCTANS_DEV_MOUSE:    diag_factor = 0.97f; break;
                        case OCTANS_DEV_KEYBOARD: diag_factor = 1.06f; break;
                        case OCTANS_DEV_HEADSET:  diag_factor = 1.13f; break;
                        case OCTANS_DEV_GAMEPAD:  diag_factor = 1.18f; break;
                        case OCTANS_DEV_EARBUDS:  diag_factor = 1.24f; break;
                        case OCTANS_DEV_SPEAKER:  diag_factor = 1.02f; break;
                        case OCTANS_DEV_STYLUS:   diag_factor = 0.85f; break;
                        default:                  diag_factor = 0.95f; break;
                    }
                    float min_gap = outer_r * 0.115f;
                    if (min_gap < 1.85f) min_gap = 1.85f;
                    float avail_r = inner_r - min_gap;
                    if (avail_r < 3.0f) avail_r = 3.0f;
                    float glyph_fill = 0.98f;
                    float glyph_half = (avail_r / diag_factor) * glyph_fill;
                    DrawDeviceGlyph(
                        g_tray.d2d_factory.Get(),
                        rt.Get(),
                        ink_brush.Get(),
                        dev->kind,
                        cx, cy,
                        glyph_half,
                        false
                    );
                }

                if (dev->power_state == OCTANS_PWR_CHARGING) {
                    float bx = sz - sz * 0.19f;
                    float by = sz - sz * 0.19f;
                    float br = sz * 0.21f;
                    ComPtr<ID2D1SolidColorBrush> bg_b;
                    rt->CreateSolidColorBrush(
                        tb_dark ? HexColor(0x18181A, 0.98f) : HexColor(0xFFFFFF, 0.98f),
                        bg_b.Put()
                    );
                    if (bg_b) {
                        rt->FillEllipse(MakeEllipse(bx, by, br, br), bg_b.Get());
                    }
                    if (ring_brush) {
                        DrawLightningBolt(g_tray.d2d_factory.Get(), rt.Get(), ring_brush.Get(), bx, by, br * 0.88f);
                    }
                }
            }

            if (!ended_draw) {
                rt->EndDraw();
            }
        }
    }

    SelectObject(mem_dc, old_bmp);
    DeleteDC(mem_dc);

    if (samples > 1) {
        // Average premultiplied samples before compositing with DrawIconEx.
        const int out = icon_px / samples;
        bmi.bmiHeader.biWidth = out;
        bmi.bmiHeader.biHeight = -out;
        void *small = nullptr;
        HBITMAP reduced = CreateDIBSection(nullptr, &bmi, DIB_RGB_COLORS, &small, nullptr, 0);
        if (!reduced) { DeleteObject(color_bmp); return nullptr; }
        const auto *src = static_cast<const uint8_t *>(bits);
        auto *dst = static_cast<uint8_t *>(small);
        for (int y = 0; y < out; ++y) {
            for (int x = 0; x < out; ++x) {
                for (int c = 0; c < 4; ++c) {
                    int sum = 0;
                    for (int j = 0; j < samples; ++j)
                        for (int i = 0; i < samples; ++i)
                            sum += src[((y * samples + j) * icon_px + x * samples + i) * 4 + c];
                    *dst++ = static_cast<uint8_t>((sum + samples * samples / 2) / (samples * samples));
                }
            }
        }
        DeleteObject(color_bmp);
        color_bmp = reduced;
        bits = small;
        icon_px = out;
    } else {
        UnpremultiplyBgra(bits, icon_px, icon_px);
    }

    HBITMAP mask_bmp = CreateBitmap(icon_px, icon_px, 1, 1, nullptr);
    ICONINFO ii = {};
    ii.fIcon = TRUE;
    ii.hbmMask = mask_bmp;
    ii.hbmColor = color_bmp;
    HICON icon = CreateIconIndirect(&ii);
    if (icon && ink) {
        // Measure once while the final DIB is available. Ignore faint antialiasing.
        int left = icon_px, right = 0;
        const auto *alpha = static_cast<const BYTE *>(bits) + 3;
        for (int y = 0; y < icon_px; ++y) {
            for (int x = 0; x < icon_px; ++x) {
                if (alpha[4 * (y * icon_px + x)] < 16) continue;
                if (x < left) left = x;
                if (x >= right) right = x + 1;
            }
        }
        *ink = left < right ? CapsuleInk{left, right} : CapsuleInk{0, icon_px};
    }

    if (mask_bmp) DeleteObject(mask_bmp);
    DeleteObject(color_bmp);
    return icon;
}

HICON RenderCapsuleIcon(const char *id, int px, bool dark, CapsuleInk &ink) {
    const auto &st = GetState();
    const octans_device_view_t *dev = nullptr;
    for (size_t i = 0; i < st.device_count; ++i) {
        if (id[0] && strcmp(st.devices[i].id, id) == 0) { dev = &st.devices[i]; break; }
    }
    if (id[0] && !dev) return nullptr;
    const int samples = px <= 42 ? 3 : px <= 64 ? 2 : 1;
    return RenderTrayIcon(dev, dev ? GetEffectiveDeviceStyle(st, id) : st.tray_style,
                          dev ? GetEffectiveDeviceScale(st, id) : st.tray_scale, px * samples, dark, samples, &ink);
}

static void FormatSingleDeviceLine(const octans_device_view_t &d, wchar_t *line, size_t cap, bool prefix_newline) {
    const wchar_t *nl = prefix_newline ? L"\n" : L"";
    const wchar_t *nm = d.name[0] ? d.name : L"Device";
    if (d.power_state == OCTANS_PWR_OFFLINE) {
        _snwprintf(line, cap - 1, L"%ls%ls: %ls", nl, nm, Tr(STR_PWR_OFFLINE));
    } else if (d.power_state == OCTANS_PWR_SLEEPING || d.power_state == OCTANS_PWR_CHARGING) {
        // #224: a controller may report charging without a numeric reading.
        const wchar_t *status = Tr(d.power_state == OCTANS_PWR_CHARGING ? STR_PWR_CHARGING : STR_PWR_SLEEPING);
        if (d.battery_percent >= 0) {
            _snwprintf(line, cap - 1, L"%ls%ls: %d%% (%ls)", nl, nm, static_cast<int>(d.battery_percent), status);
        } else {
            _snwprintf(line, cap - 1, L"%ls%ls: %ls", nl, nm, status);
        }
    } else if (d.battery_percent >= 0) {
        _snwprintf(line, cap - 1, L"%ls%ls: %d%%", nl, nm, static_cast<int>(d.battery_percent));
    } else {
        _snwprintf(line, cap - 1, L"%ls%ls: --", nl, nm);
    }
    line[cap - 1] = L'\0';
}

static void BuildPinnedDeviceTooltip(wchar_t *out, size_t out_cap, const octans_device_view_t &d) {
    FormatSingleDeviceLine(d, out, out_cap, false);
    if (d.voltage_mv > 0) {
        wchar_t extra[32] = {};
        _snwprintf(extra, 31, L"\n%.2fV", static_cast<double>(d.voltage_mv) / 1000.0);
        size_t pos = wcslen(out);
        size_t elen = wcslen(extra);
        if (pos + elen < out_cap) {
            wmemcpy(out + pos, extra, elen);
            out[pos + elen] = L'\0';
        }
    }
}

static void DeleteTraySlotIdentities(HWND host_hwnd, size_t slot_index) {
    if (!host_hwnd || slot_index >= MAX_DEVICES) return;
    const UINT uid = kSlotUidBase + static_cast<UINT>(slot_index);
    const GUID guid = MakeSlotGuid(static_cast<uint8_t>(slot_index));

    NOTIFYICONDATAW nid_guid = {};
    nid_guid.cbSize = sizeof(nid_guid);
    nid_guid.hWnd = host_hwnd;
    nid_guid.uID = uid;
    nid_guid.uFlags = NIF_GUID;
    nid_guid.guidItem = guid;
    Shell_NotifyIconW(NIM_DELETE, &nid_guid);

    NOTIFYICONDATAW nid_uid = {};
    nid_uid.cbSize = sizeof(nid_uid);
    nid_uid.hWnd = host_hwnd;
    nid_uid.uID = uid;
    Shell_NotifyIconW(NIM_DELETE, &nid_uid);
}

static void RemoveTraySlot(TraySlot &slot) {
    if (g_tray.host_hwnd && &slot >= g_tray.slots && &slot < (g_tray.slots + MAX_DEVICES)) {
        size_t slot_index = static_cast<size_t>(&slot - g_tray.slots);
        DeleteTraySlotIdentities(g_tray.host_hwnd, slot_index);
    }
    if (slot.hicon) {
        DestroyIcon(slot.hicon);
        slot.hicon = nullptr;
    }
    slot.active = false;
    slot.use_guid = false;
    slot.device_id[0] = '\0';
    slot.sig_px = 0;
    slot.last_tip[0] = L'\0';
}

static void DetachTraySlotFromShell(size_t slot_index) {
    if (!g_tray.host_hwnd || slot_index >= MAX_DEVICES) return;
    TraySlot &slot = g_tray.slots[slot_index];
    if (slot.active) {
        DeleteTraySlotIdentities(g_tray.host_hwnd, slot_index);
        slot.active = false;
        slot.use_guid = false;
        slot.last_tip[0] = L'\0';
    }
}

static constexpr bool TrayBackground(bool device, bool themed, bool shell) {
    return device ? themed : shell;
}
static_assert(TrayBackground(false, false, true));
static_assert(!TrayBackground(false, true, false));
static_assert(!TrayBackground(true, false, true));
static_assert(TrayBackground(true, true, false));

static bool EnsureTraySlotIcon(
    size_t slot_index,
    const char *device_id,
    const octans_device_view_t *dev,
    TrayStyle style,
    float tray_scale,
    int icon_px,
    bool tb_dark
) {
    if (slot_index >= MAX_DEVICES) return false;
    TraySlot &slot = g_tray.slots[slot_index];

    // The standalone O-mark sits directly on the shell, even with a
    // manually themed panel. Cache the actual background used to render it.
    tb_dark = TrayBackground(dev != nullptr, tb_dark,
        !dev && GetState().theme_mode != THEME_MODE_SYSTEM ? SystemTaskbarDarkMode() : tb_dark);
    int k_kind  = dev ? static_cast<int>(dev->kind) : -1;
    int k_pct   = dev ? static_cast<int>(dev->battery_percent) : -99;
    int k_pwr   = dev ? static_cast<int>(dev->power_state) : -1;
    int k_low   = dev ? static_cast<int>(dev->is_low_battery) : -1;
    int k_style = static_cast<int>(style);
    int k_size  = static_cast<int>(roundf(ClampF(tray_scale, 0.0f, kMaxTrayScale) * 100.0f));
    int k_dark  = tb_dark ? 1 : 0;
    if (style == TRAY_STYLE_NEBULA && dev) k_dark += 2 * NebulaInkStep(dev->id);

    bool icon_dirty = (!slot.hicon ||
                       slot.sig_kind != k_kind || slot.sig_pct != k_pct ||
                       slot.sig_pwr != k_pwr || slot.sig_low != k_low ||
                       slot.sig_style != k_style || slot.sig_size != k_size ||
                       slot.sig_dark != k_dark || slot.sig_px != icon_px);

    if (device_id) {
        strncpy(slot.device_id, device_id, sizeof(slot.device_id) - 1);
        slot.device_id[sizeof(slot.device_id) - 1] = '\0';
    } else {
        slot.device_id[0] = '\0';
    }

    if (icon_dirty) {
        HICON new_icon = RenderTrayIcon(dev, style, tray_scale, icon_px, tb_dark);
        // Tray-only mode has no capsule idle timer. Coalesce actual icon changes,
        // never unchanged background polls. The host checks for visible dialogs.
        if (!IsTaskbarBatteryActive() && !GetState().modal_open) ScheduleIdleCleanup();
        if (new_icon) {
            if (slot.hicon) DestroyIcon(slot.hicon);
            slot.hicon = new_icon;
            slot.sig_kind = k_kind;
            slot.sig_pct = k_pct;
            slot.sig_pwr = k_pwr;
            slot.sig_low = k_low;
            slot.sig_style = k_style;
            slot.sig_size = k_size;
            slot.sig_dark = k_dark;
            slot.sig_px = icon_px;
        }
    }
    return icon_dirty;
}

static void UpsertTraySlot(
    size_t slot_index,
    const char *device_id,
    const octans_device_view_t *dev,
    const wchar_t *tooltip,
    TrayStyle style,
    float tray_scale,
    int icon_px,
    bool tb_dark,
    bool force_icon_push = false
) {
    if (!g_tray.host_hwnd || slot_index >= MAX_DEVICES) return;
    TraySlot &slot = g_tray.slots[slot_index];
    UINT uid = kSlotUidBase + static_cast<UINT>(slot_index);
    GUID guid = MakeSlotGuid(static_cast<uint8_t>(slot_index));

    bool icon_dirty = EnsureTraySlotIcon(slot_index, device_id, dev, style, tray_scale, icon_px, tb_dark) || force_icon_push;
    const wchar_t *safe_tip = tooltip ? tooltip : L"Octans";
    bool tip_dirty = (!slot.active || wcscmp(slot.last_tip, safe_tip) != 0);

    if (!icon_dirty && !tip_dirty) {
        return;
    }

    NOTIFYICONDATAW nid = {};
    nid.cbSize = sizeof(nid);
    nid.hWnd = g_tray.host_hwnd;
    nid.uID = uid;
    nid.uFlags = NIF_TIP | NIF_SHOWTIP;
    if (icon_dirty || !slot.active) {
        nid.uFlags |= NIF_ICON;
        nid.hIcon = slot.hicon ? slot.hicon : LoadIconW(nullptr, IDI_APPLICATION);
    }
    wcsncpy(nid.szTip, safe_tip, 127);
    nid.szTip[127] = L'\0';

    bool need_add = !slot.active;
    if (!need_add) {
        if (slot.use_guid) {
            nid.uFlags |= NIF_GUID;
            nid.guidItem = slot.guid;
        }
        if (!Shell_NotifyIconW(NIM_MODIFY, &nid)) {
            need_add = true;
            slot.active = false;
            if (!(nid.uFlags & NIF_ICON)) {
                nid.uFlags |= NIF_ICON;
                nid.hIcon = slot.hicon ? slot.hicon : LoadIconW(nullptr, IDI_APPLICATION);
            }
        }
    }
    if (need_add) {
        nid.uFlags |= NIF_MESSAGE | NIF_GUID;
        nid.uCallbackMessage = WM_APP_TRAY_CALLBACK;
        nid.guidItem = guid;
        BOOL ok = Shell_NotifyIconW(NIM_ADD, &nid);
        bool used_guid = true;
        if (!ok) {
            /* Evict any orphaned GUID icon left by a force-killed predecessor on the same exe path,
             * then retry NIF_GUID so a live fallback uID icon never sits beside a frozen ghost. */
            NOTIFYICONDATAW del_guid = {};
            del_guid.cbSize = sizeof(del_guid);
            del_guid.hWnd = g_tray.host_hwnd;
            del_guid.uID = uid;
            del_guid.uFlags = NIF_GUID;
            del_guid.guidItem = guid;
            Shell_NotifyIconW(NIM_DELETE, &del_guid);
            ok = Shell_NotifyIconW(NIM_ADD, &nid);
        }
        if (!ok) {
            /* Fallback without NIF_GUID if GUID was previously bound to another exe path;
             * purge any stale plain-uID icon first. */
            NOTIFYICONDATAW del_uid = {};
            del_uid.cbSize = sizeof(del_uid);
            del_uid.hWnd = g_tray.host_hwnd;
            del_uid.uID = uid;
            Shell_NotifyIconW(NIM_DELETE, &del_uid);
            nid.uFlags &= ~static_cast<UINT>(NIF_GUID);
            ok = Shell_NotifyIconW(NIM_ADD, &nid);
            used_guid = false;
        }
        if (ok) {
            NOTIFYICONDATAW vn = {};
            vn.cbSize = sizeof(vn);
            vn.hWnd = g_tray.host_hwnd;
            vn.uID = uid;
            vn.uVersion = NOTIFYICON_VERSION_4;
            if (used_guid) {
                vn.uFlags = NIF_GUID;
                vn.guidItem = guid;
            }
            Shell_NotifyIconW(NIM_SETVERSION, &vn);
            slot.active = true;
            slot.use_guid = used_guid;
            slot.uid = uid;
            slot.guid = guid;
        }
    }

    wcsncpy(slot.last_tip, nid.szTip, 127);
    slot.last_tip[127] = L'\0';
}

static constexpr UINT_PTR kTrayInitRetryTimer = 11;
static unsigned retry_left;
static bool retry_armed;

static void StopTrayInitRetry() {
    if (retry_armed && g_tray.host_hwnd) KillTimer(g_tray.host_hwnd, kTrayInitRetryTimer);
    retry_armed = false;
    retry_left = 0;
}

static void CALLBACK TrayInitRetryProc(HWND host, UINT, UINT_PTR id, DWORD) {
    if (!retry_armed || host != g_tray.host_hwnd || id != kTrayInitRetryTimer) return;
    // Disarm before calling shell APIs, which may pump messages.
    KillTimer(host, id);
    retry_armed = false;
    --retry_left;
    const UiState &st = GetState();
    TraySyncAll(st.devices, st.device_count, st.pinned_ids, st.pinned_count, st.tray_style, st.tray_scale);
}

static void UpdateTrayInitRetry(bool failed) {
    if (!failed || !retry_left || !g_tray.host_hwnd) {
        StopTrayInitRetry();
    } else if (!retry_armed) {
        retry_armed = SetTimer(g_tray.host_hwnd, kTrayInitRetryTimer, 1000u, TrayInitRetryProc) != 0;
        if (!retry_armed) retry_left = 0;
    }
}

bool TrayInit(HWND host_hwnd) {
    StopTrayInitRetry();
    g_tray.host_hwnd = host_hwnd;
    retry_left = 15;
    for (size_t i = 0; i < MAX_DEVICES; ++i) {
        g_tray.slots[i] = {};
        DeleteTraySlotIdentities(host_hwnd, i);
    }

    const UiState &st = GetState();
    if (st.display_mode == DISPLAY_MODE_TASKBAR_ONLY && st.taskbar_display[0]) {
        TraySyncAll(nullptr, 0, nullptr, 0, st.tray_style, st.tray_scale);
        return true;
    }

    UINT dpi = GetTaskbarDpi();
    int icon_px = GetTrayIconPx(dpi);
    bool tb_dark = DetectTaskbarDarkMode();
    /* Initialize Slot 0 immediately so our primary taskbar slot stays stable from launch! */
    UpsertTraySlot(0, nullptr, nullptr, L"Octans", st.tray_style, st.tray_scale, icon_px, tb_dark);
    UpdateTrayInitRetry(!g_tray.slots[0].active);
    return g_tray.slots[0].active;
}

void TrayShutdown() {
    StopTrayInitRetry();
    ShutdownTaskbarBattery();
    for (size_t i = 0; i < MAX_DEVICES; ++i) {
        RemoveTraySlot(g_tray.slots[i]);
    }
    g_tray.round_stroke.Reset();
    g_tray.dwrite_factory.Reset();
    g_tray.d2d_factory.Reset();
    g_tray.host_hwnd = nullptr;
}

// Never remove a pin or panel card. A taskbar-only device falls back to its
// tray slot while asleep, just as when a monitor becomes unavailable.
static constexpr bool WantsCapsule(BatteryDisplayMode mode, bool hide, int power) {
    return mode != DISPLAY_MODE_TRAY_ONLY && !(hide && power == OCTANS_PWR_SLEEPING);
}

static_assert(!WantsCapsule(DISPLAY_MODE_BOTH, true, OCTANS_PWR_SLEEPING));
static_assert(WantsCapsule(DISPLAY_MODE_BOTH, true, OCTANS_PWR_FULL));
static_assert(WantsCapsule(DISPLAY_MODE_TASKBAR_ONLY, false, OCTANS_PWR_SLEEPING));
static_assert(!WantsCapsule(DISPLAY_MODE_TASKBAR_ONLY, true, OCTANS_PWR_SLEEPING));
static_assert(WantsCapsule(DISPLAY_MODE_TASKBAR_ONLY, true, OCTANS_PWR_DISCHARGING));
static_assert(WantsCapsule(DISPLAY_MODE_TASKBAR_ONLY, true, OCTANS_PWR_UNKNOWN));
static_assert(!WantsCapsule(DISPLAY_MODE_TRAY_ONLY, true, OCTANS_PWR_CHARGING));

void TraySyncAll(
    const octans_device_view_t *devices,
    size_t count,
    const char (*pinned_ids)[64],
    size_t pinned_count,
    TrayStyle style,
    float tray_scale
) {
    if (!g_tray.host_hwnd) return;
    if (count > MAX_DEVICES) count = MAX_DEVICES;
    if (pinned_count > MAX_DEVICES) pinned_count = MAX_DEVICES;

    UINT dpi = GetTaskbarDpi();
    int icon_px = GetTrayIconPx(dpi);
    bool tb_dark = DetectTaskbarDarkMode();

    /* Resolve active pinned devices in user-pinned order */
    int matched[MAX_DEVICES];
    size_t matched_count = 0;
    for (size_t p = 0; p < pinned_count; ++p) {
        if (!pinned_ids[p][0]) continue;
        for (size_t i = 0; i < count; ++i) {
            if (strcmp(devices[i].id, pinned_ids[p]) == 0) {
                matched[matched_count++] = static_cast<int>(i);
                break;
            }
        }
    }

    const UiState &st = GetState();
    const bool want_taskbar = (st.display_mode != DISPLAY_MODE_TRAY_ONLY && st.taskbar_display[0] != L'\0');

    if (matched_count == 0) {
        /* Zero pinned devices -> build summary hover tooltip listing detected devices. */
        wchar_t tip[128] = {};
        if (count > 0) {
            size_t pos = 0;
            size_t shown = 0;
            for (size_t i = 0; i < count; ++i) {
                wchar_t line[96] = {};
                FormatSingleDeviceLine(devices[i], line, 96, shown > 0);
                size_t llen = wcslen(line);
                size_t reserve = (i + 1 < count) ? 16u : 0u;
                if (pos + llen + reserve >= 127u) {
                    if (shown == 0) {
                        size_t take = (127u > pos + reserve) ? (127u - pos - reserve) : 0u;
                        if (take > llen) take = llen;
                        if (take > 0) {
                            wmemcpy(tip + pos, line, take);
                            pos += take;
                            tip[pos] = L'\0';
                            shown++;
                        }
                    }
                    break;
                }
                wmemcpy(tip + pos, line, llen);
                pos += llen;
                tip[pos] = L'\0';
                shown++;
            }
            if (shown < count && pos + 18u < 127u) {
                _snwprintf(tip + pos, 127u - pos, Tr(STR_TRAY_MORE_FMT), static_cast<unsigned>(count));
                tip[127] = L'\0';
            }
        } else {
            wcsncpy(tip, Tr(STR_TRAY_NO_DEV_TIP), 127);
            tip[127] = L'\0';
        }
        for (size_t s = 1; s < MAX_DEVICES; ++s) {
            if (g_tray.slots[s].active || g_tray.slots[s].hicon) RemoveTraySlot(g_tray.slots[s]);
        }
        if (st.display_mode == DISPLAY_MODE_TASKBAR_ONLY && want_taskbar) {
            /* Taskbar-only with 0 pinned devices: show standalone Octans Logo capsule on taskbar
             * and remove system tray icons (falling back to Tray Slot 0 if taskbar is unavailable). */
            bool logo_dirty = EnsureTraySlotIcon(0, nullptr, nullptr, style, tray_scale, icon_px, tb_dark);
            TaskbarBatteryView logo_item = { g_tray.slots[0].hicon, nullptr, tip };
            if (SyncTaskbarBattery(&logo_item, 1, tb_dark)) {
                DetachTraySlotFromShell(0);
                StopTrayInitRetry();
            } else {
                UpsertTraySlot(0, nullptr, nullptr, tip, style, tray_scale, icon_px, tb_dark, logo_dirty);
                UpdateTrayInitRetry(!g_tray.slots[0].active);
            }
            return;
        }
        UpsertTraySlot(0, nullptr, nullptr, tip, style, tray_scale, icon_px, tb_dark);
        UpdateTrayInitRetry(!g_tray.slots[0].active);
        if (IsTaskbarBatteryActive()) {
            SyncTaskbarBattery(nullptr, 0, tb_dark);
        }
        return;
    }

    wchar_t tips[MAX_DEVICES][128] = {};
    TaskbarBatteryView taskbar_items[MAX_DEVICES] = {};
    BatteryDisplayMode modes[MAX_DEVICES] = {};
    bool dirty[MAX_DEVICES] = {};
    bool device_dark[MAX_DEVICES] = {};
    const bool system_dark = st.theme_mode == THEME_MODE_SYSTEM ? tb_dark : SystemTaskbarDarkMode();
    size_t on_bar = 0;
    for (size_t s = 0; s < matched_count; ++s) {
        const auto &dev = devices[matched[s]];
        BuildPinnedDeviceTooltip(tips[s], 128, dev);
        const auto prefs = DisplayFor(dev.id);
        modes[s] = prefs.display_mode;
        device_dark[s] = prefs.theme_mode == THEME_MODE_SYSTEM ? system_dark : prefs.theme_mode == THEME_MODE_DARK;
        dirty[s] = EnsureTraySlotIcon(s, dev.id, &dev, GetEffectiveDeviceStyle(st, dev.id),
                                      GetEffectiveDeviceScale(st, dev.id), icon_px, device_dark[s]);
        if (WantsCapsule(modes[s], st.hide_sleeping_capsules, dev.power_state))
            taskbar_items[on_bar++] = {g_tray.slots[s].hicon, &dev, tips[s]};
    }
    for (size_t s = matched_count; s < MAX_DEVICES; ++s) {
        if (g_tray.slots[s].active || g_tray.slots[s].hicon) RemoveTraySlot(g_tray.slots[s]);
    }
    SyncTaskbarBattery(taskbar_items, on_bar, tb_dark);
    bool failed = false;
    // Keep each device reachable while its screen is disconnected or its gap is too small.
    for (size_t s = 0; s < matched_count; ++s) {
        const auto &dev = devices[matched[s]];
        if (modes[s] == DISPLAY_MODE_TASKBAR_ONLY && TaskbarShowsDevice(dev.id)) {
            DetachTraySlotFromShell(s);
        } else {
            UpsertTraySlot(s, dev.id, &dev, tips[s], GetEffectiveDeviceStyle(st, dev.id),
                           GetEffectiveDeviceScale(st, dev.id), icon_px, device_dark[s], dirty[s]);
            failed |= !g_tray.slots[s].active;
        }
    }
    UpdateTrayInitRetry(failed);
}

void TrayHandleTaskbarCreated() {
    StopTrayInitRetry();
    retry_left = 15;
    ShutdownTaskbarBattery();
    for (size_t i = 0; i < MAX_DEVICES; ++i) {
        DeleteTraySlotIdentities(g_tray.host_hwnd, i);
        g_tray.slots[i].active = false;
        g_tray.slots[i].use_guid = false;
        g_tray.slots[i].sig_px = 0;
    }
    UiState &st = GetState();
    TraySyncAll(st.devices, st.device_count, st.pinned_ids, st.pinned_count, st.tray_style, st.tray_scale);
}

static int FindSlotAtCursor() {
    POINT cur = {};
    if (!GetCursorPos(&cur) || !g_tray.host_hwnd) return -1;
    int best = -1;
    long best_dist = 0x7FFFFFFF;
    for (size_t i = 0; i < MAX_DEVICES; ++i) {
        const TraySlot &slot = g_tray.slots[i];
        if (!slot.active) continue;
        NOTIFYICONIDENTIFIER nii = {};
        nii.cbSize = sizeof(nii);
        nii.hWnd = g_tray.host_hwnd;
        if (slot.use_guid) nii.guidItem = slot.guid;
        else nii.uID = slot.uid;
        RECT rc = {};
        if (SUCCEEDED(Shell_NotifyIconGetRect(&nii, &rc))) {
            if (PtInRect(&rc, cur)) return static_cast<int>(i);
            long cx = (rc.left + rc.right) / 2;
            long cy = (rc.top + rc.bottom) / 2;
            long d = abs(cur.x - cx) + abs(cur.y - cy);
            if (d < best_dist && d < 64) {
                best_dist = d;
                best = static_cast<int>(i);
            }
        }
    }
    return best;
}

bool TrayGetIconRectForUid(UINT tray_uid, RECT *out_rc) {
    if (!out_rc) return false;
    *out_rc = {};

    int slot_idx = -1;
    if (tray_uid >= kSlotUidBase && (tray_uid - kSlotUidBase) < MAX_DEVICES) {
        size_t idx = static_cast<size_t>(tray_uid - kSlotUidBase);
        if (g_tray.slots[idx].active) slot_idx = static_cast<int>(idx);
    }
    if (slot_idx < 0) {
        slot_idx = FindSlotAtCursor();
    }
    if (slot_idx < 0) {
        for (size_t i = 0; i < MAX_DEVICES; ++i) {
            if (g_tray.slots[i].active) {
                slot_idx = static_cast<int>(i);
                break;
            }
        }
    }

    if (slot_idx >= 0 && g_tray.host_hwnd) {
        const TraySlot &slot = g_tray.slots[slot_idx];
        NOTIFYICONIDENTIFIER nii = {};
        nii.cbSize = sizeof(nii);
        nii.hWnd = g_tray.host_hwnd;
        if (slot.use_guid) {
            nii.guidItem = slot.guid;
        } else {
            nii.uID = slot.uid;
        }
        RECT rc = {};
        if (SUCCEEDED(Shell_NotifyIconGetRect(&nii, &rc)) &&
            rc.right > rc.left && rc.bottom > rc.top) {
            *out_rc = rc;
            return true;
        }
    }
    return false;
}

POINT TrayGetAnchorPoint(UINT tray_uid) {
    RECT rc = {};
    if (TrayGetIconRectForUid(tray_uid, &rc)) {
        POINT pt = { (rc.left + rc.right) / 2, rc.top };
        return pt;
    }
    POINT cur = {};
    GetCursorPos(&cur);
    return cur;
}

bool TrayGetTaskbarAnchorPoint(POINT *out_pt) {
    if (!out_pt) return false;

    HWND taskbar = FindWindowW(L"Shell_TrayWnd", nullptr);
    RECT tb_rc = {};
    MONITORINFO mi = {};
    mi.cbSize = sizeof(mi);

    if (!taskbar || !GetWindowRect(taskbar, &tb_rc)) {
        HMONITOR mon = MonitorFromPoint(POINT{ 0, 0 }, MONITOR_DEFAULTTOPRIMARY);
        GetMonitorInfoW(mon, &mi);
        out_pt->x = mi.rcWork.right - 140;
        out_pt->y = mi.rcWork.bottom;
        return false;
    }

    HMONITOR mon = MonitorFromWindow(taskbar, MONITOR_DEFAULTTOPRIMARY);
    GetMonitorInfoW(mon, &mi);
    bool is_top_tb = (tb_rc.top < (mi.rcMonitor.top + mi.rcMonitor.bottom) / 2);

    auto is_rect_on_taskbar = [&](const RECT &rc) -> bool {
        if (rc.right <= rc.left || rc.bottom <= rc.top) return false;
        LONG cx = (rc.left + rc.right) / 2;
        LONG cy = (rc.top + rc.bottom) / 2;
        return (cx >= tb_rc.left && cx <= tb_rc.right &&
                cy >= tb_rc.top - 4 && cy <= tb_rc.bottom + 4);
    };

    if (g_tray.host_hwnd) {
        bool has_pinned = false;
        RECT pinned_rc = {};
        for (size_t i = 0; i < MAX_DEVICES; ++i) {
            const TraySlot &slot = g_tray.slots[i];
            if (!slot.active) continue;
            NOTIFYICONIDENTIFIER nii = {};
            nii.cbSize = sizeof(nii);
            nii.hWnd = g_tray.host_hwnd;
            if (slot.use_guid) {
                nii.guidItem = slot.guid;
            } else {
                nii.uID = slot.uid;
            }
            RECT rc = {};
            if (SUCCEEDED(Shell_NotifyIconGetRect(&nii, &rc)) && is_rect_on_taskbar(rc)) {
                if (slot.device_id[0] == '\0') {
                    out_pt->x = (rc.left + rc.right) / 2;
                    out_pt->y = is_top_tb ? rc.bottom : rc.top;
                    return true;
                }
                if (!has_pinned) {
                    pinned_rc = rc;
                    has_pinned = true;
                }
            }
        }
        if (has_pinned) {
            out_pt->x = (pinned_rc.left + pinned_rc.right) / 2;
            out_pt->y = is_top_tb ? pinned_rc.bottom : pinned_rc.top;
            return true;
        }
    }

    HWND tray_notify = FindWindowExW(taskbar, nullptr, L"TrayNotifyWnd", nullptr);
    if (tray_notify) {
        HWND chevron = FindWindowExW(tray_notify, nullptr, L"Button", nullptr);
        RECT brc = {};
        if (chevron && IsWindowVisible(chevron) && GetWindowRect(chevron, &brc) && is_rect_on_taskbar(brc)) {
            out_pt->x = (brc.left + brc.right) / 2;
            out_pt->y = is_top_tb ? tb_rc.bottom : tb_rc.top;
            return true;
        }
        RECT tn_rc = {};
        if (GetWindowRect(tray_notify, &tn_rc) && is_rect_on_taskbar(tn_rc)) {
            LONG tn_w = tn_rc.right - tn_rc.left;
            out_pt->x = tn_rc.left + ((tn_w >= 96) ? 48 : (tn_w / 2));
            out_pt->y = is_top_tb ? tb_rc.bottom : tb_rc.top;
            return true;
        }
    }

    out_pt->x = mi.rcWork.right - 140;
    out_pt->y = is_top_tb ? tb_rc.bottom : tb_rc.top;
    return true;
}

UINT TrayUidForDevice(const char *device_id) {
    if (!device_id || !*device_id) return 0;
    for (size_t i = 0; i < MAX_DEVICES; ++i) {
        const TraySlot &slot = g_tray.slots[i];
        if (slot.active && !strcmp(slot.device_id, device_id))
            return kSlotUidBase + static_cast<UINT>(i);
    }
    return 0;
}

int TrayFindDeviceIndexForUid(UINT tray_uid) {
    int slot_idx = -1;
    if (tray_uid >= kSlotUidBase && (tray_uid - kSlotUidBase) < MAX_DEVICES) {
        slot_idx = static_cast<int>(tray_uid - kSlotUidBase);
    } else {
        slot_idx = FindSlotAtCursor();
    }
    if (slot_idx < 0 || static_cast<size_t>(slot_idx) >= MAX_DEVICES) return -1;
    const TraySlot &slot = g_tray.slots[slot_idx];
    if (!slot.active || !slot.device_id[0]) return -1;
    const UiState &st = GetState();
    for (size_t i = 0; i < st.device_count; ++i) {
        if (strcmp(st.devices[i].id, slot.device_id) == 0) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

void TrayReleaseRenderCache() {
    g_tray.round_stroke.Reset();
    g_tray.dwrite_factory.Reset();
    g_tray.d2d_factory.Reset();
}

void TrayRemoveWarningBalloon(UINT uid) {
    if (!uid || !g_tray.host_hwnd) return;
    NOTIFYICONDATAW nid = {};
    nid.cbSize = sizeof(nid);
    nid.hWnd = g_tray.host_hwnd;
    nid.uID = uid;
    Shell_NotifyIconW(NIM_DELETE, &nid);
}

bool TrayShowWarningBalloon(UINT uid, const wchar_t *title, const wchar_t *body) {
    if (!g_tray.host_hwnd || !title || !body || !body[0]) return false;

    /* The legacy callback carries the full request UID in wParam. Never
     * reuse a pinned slot that can be reassigned while a balloon is queued. */
    NOTIFYICONDATAW nid = {};
    nid.cbSize = sizeof(nid);
    nid.hWnd = g_tray.host_hwnd;
    nid.uID = uid;
    nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_STATE;
    nid.uCallbackMessage = WM_APP_ALERT_CALLBACK;
    nid.dwStateMask = nid.dwState = NIS_HIDDEN;
    nid.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    if (!Shell_NotifyIconW(NIM_ADD, &nid)) return false;
    nid.uFlags = NIF_INFO;
    nid.dwInfoFlags = NIIF_WARNING | NIIF_RESPECT_QUIET_TIME;
    wcsncpy(nid.szInfoTitle, title, 63);
    nid.szInfoTitle[63] = L'\0';
    wcsncpy(nid.szInfo, body, 255);
    nid.szInfo[255] = L'\0';
    return Shell_NotifyIconW(NIM_MODIFY, &nid) != FALSE;
}

} /* namespace octans_ui */
