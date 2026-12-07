#include "ui_theme.h"

namespace octans_ui {

bool DetectSystemDarkMode() {
    DWORD value = 1;
    DWORD size = sizeof(value);
    LONG rc = RegGetValueW(
        HKEY_CURRENT_USER,
        L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
        L"AppsUseLightTheme",
        RRF_RT_REG_DWORD,
        nullptr,
        &value,
        &size
    );
    if (rc == ERROR_SUCCESS) {
        return value == 0;
    }
    return true;
}

ThemePalette GetThemePalette(bool is_dark) {
    ThemePalette p = {};
    p.is_dark = is_dark;

    if (is_dark) {
        p.panel_tint           = HexColor(0x1C1C20, 0.68f);
        p.panel_fallback_bg    = HexColor(0x1C1C20, 0.96f);
        p.panel_outer_border   = MakeColor(1.0f, 1.0f, 1.0f, 0.14f);
        p.panel_inner_specular = MakeColor(1.0f, 1.0f, 1.0f, 0.10f);

        p.card_bg              = MakeColor(1.0f, 1.0f, 1.0f, 0.075f);
        p.card_bg_hover        = MakeColor(1.0f, 1.0f, 1.0f, 0.130f);
        p.card_border          = MakeColor(1.0f, 1.0f, 1.0f, 0.090f);
        p.card_border_pinned   = HexColor(0x34DE89, 0.56f);

        p.btn_hover_bg         = MakeColor(1.0f, 1.0f, 1.0f, 0.12f);
        p.btn_icon             = HexColor(0xEBEBF5, 0.74f);
        p.btn_icon_hover       = HexColor(0xFFFFFF, 0.98f);

        p.text_primary         = HexColor(0xF5F5F7, 0.98f);
        p.text_secondary       = HexColor(0xEBEBF5, 0.66f);
        p.text_muted           = HexColor(0xEBEBF5, 0.44f);

        p.ring_track           = MakeColor(1.0f, 1.0f, 1.0f, 0.14f);
        p.ring_normal          = HexColor(0x34DE89, 1.0f);
        p.ring_mid             = HexColor(0xFFB02E, 1.0f);
        p.ring_low             = HexColor(0xFF5C6C, 1.0f);
        p.ring_charging        = HexColor(0x38BDF8, 1.0f);
        p.ring_muted           = HexColor(0x8E8E93, 0.48f);
        p.kit_track            = MakeColor(1.0f, 1.0f, 1.0f, 0.15f);
        p.kit_detail_ink       = HexColor(0x1C1C20, 0.96f);
        p.glyph_active         = HexColor(0xF5F5F7, 0.94f);
        p.glyph_muted          = HexColor(0xAEAEB2, 0.52f);
        p.bolt_badge_bg        = HexColor(0x1C1C20, 0.94f);
        p.bolt_color           = HexColor(0x38BDF8, 1.0f);

        p.tooltip_bg           = MakeColor(1.0f, 1.0f, 1.0f, 0.06f);
        p.tooltip_border       = MakeColor(1.0f, 1.0f, 1.0f, 0.09f);
        p.scroll_thumb         = MakeColor(1.0f, 1.0f, 1.0f, 0.30f);
    } else {
        /* Crisp bright Apple frosted milk-white (eliminates muddy grey cast over Win11 Acrylic) */
        p.panel_tint           = HexColor(0xFFFFFF, 0.74f);
        p.panel_fallback_bg    = HexColor(0xFAFAFC, 0.97f);
        p.panel_outer_border   = MakeColor(0.0f, 0.0f, 0.0f, 0.08f);
        p.panel_inner_specular = MakeColor(1.0f, 1.0f, 1.0f, 0.88f);

        p.card_bg              = MakeColor(1.0f, 1.0f, 1.0f, 0.86f);
        p.card_bg_hover        = MakeColor(1.0f, 1.0f, 1.0f, 0.98f);
        p.card_border          = MakeColor(0.0f, 0.0f, 0.0f, 0.055f);
        p.card_border_pinned   = HexColor(0x34DE89, 0.58f);

        p.btn_hover_bg         = MakeColor(0.0f, 0.0f, 0.0f, 0.06f);
        p.btn_icon             = HexColor(0x3C3C43, 0.72f);
        p.btn_icon_hover       = HexColor(0x1C1C1E, 0.96f);

        p.text_primary         = HexColor(0x1C1C1E, 0.98f);
        p.text_secondary       = HexColor(0x3C3C43, 0.68f);
        p.text_muted           = HexColor(0x3C3C43, 0.45f);

        p.ring_track           = HexColor(0x787880, 0.16f);
        p.ring_normal          = HexColor(0x34DE89, 1.0f);
        p.ring_mid             = HexColor(0xFFB02E, 1.0f);
        p.ring_low             = HexColor(0xFF5C6C, 1.0f);
        p.ring_charging        = HexColor(0x38BDF8, 1.0f);
        p.ring_muted           = HexColor(0x8E8E93, 0.42f);
        p.kit_track            = HexColor(0x94A3B8, 0.24f);
        p.kit_detail_ink       = HexColor(0xFFFFFF, 0.96f);
        p.glyph_active         = HexColor(0x1C1C1E, 0.88f);
        p.glyph_muted          = HexColor(0x8E8E93, 0.65f);
        p.bolt_badge_bg        = HexColor(0xFFFFFF, 0.98f);
        p.bolt_color           = HexColor(0x38BDF8, 1.0f);

        p.tooltip_bg           = MakeColor(1.0f, 1.0f, 1.0f, 0.66f);
        p.tooltip_border       = MakeColor(0.0f, 0.0f, 0.0f, 0.055f);
        p.scroll_thumb         = MakeColor(0.0f, 0.0f, 0.0f, 0.24f);
    }

    return p;
}

bool IsDeviceMuted(const octans_device_view_t &dev) {
    return dev.power_state == OCTANS_PWR_SLEEPING ||
           dev.power_state == OCTANS_PWR_OFFLINE;
}

D2D1_COLOR_F GetDeviceAccentColor(const octans_device_view_t &dev, const ThemePalette &pal, TrayStyle style) {
    (void)style;
    /* Unified Octans semantic colors shared identically across Octans / Nebula / Pulsar:
     *   <= 10%     : Coral Red   (#FF5C6C)
     *   11% .. 40% : Warm Amber  (#FFB02E)
     *   > 40%      : Emerald     (#34DE89)
     *   Charging   : Sky Blue    (#38BDF8)
     *   Full       : Emerald     (#34DE89) */
    if (IsDeviceMuted(dev) || dev.battery_percent < 0) {
        return pal.ring_muted;
    }
    if (dev.power_state == OCTANS_PWR_CHARGING) {
        return HexColor(0x38BDF8, 1.0f);
    }
    if (dev.power_state == OCTANS_PWR_FULL) {
        return HexColor(0x34DE89, 1.0f);
    }
    if (dev.is_low_battery || dev.battery_percent <= 10) {
        return HexColor(0xFF5C6C, 1.0f);
    }
    if (dev.battery_percent <= 40) {
        return HexColor(0xFFB02E, 1.0f);
    }
    return HexColor(0x34DE89, 1.0f);
}

LiquidGradientColors GetDeviceLiquidColors(const octans_device_view_t &dev, const ThemePalette &pal) {
    (void)pal;
    LiquidGradientColors c = {};
    if (IsDeviceMuted(dev) || dev.battery_percent < 0) {
        c.top       = HexColor(0xB4B4BC, 0.72f);
        c.mid       = HexColor(0x8E8E93, 0.72f);
        c.bot       = HexColor(0x6E6E73, 0.72f);
        c.wave_back = HexColor(0xD4D4D8, 0.50f);
        return c;
    }
    if (dev.power_state == OCTANS_PWR_CHARGING) {
        /* Kit charging palette: #9BE7FF -> #38BDF8 -> #0EA5E9 (back #CBEFFF) */
        c.top       = HexColor(0x9BE7FF, 1.0f);
        c.mid       = HexColor(0x38BDF8, 1.0f);
        c.bot       = HexColor(0x0EA5E9, 1.0f);
        c.wave_back = HexColor(0xCBEFFF, 1.0f);
        return c;
    }
    if (dev.power_state == OCTANS_PWR_FULL) {
        c.top       = HexColor(0x82F7C6, 1.0f);
        c.mid       = HexColor(0x34DE89, 1.0f);
        c.bot       = HexColor(0x1EC673, 1.0f);
        c.wave_back = HexColor(0xB8FBE0, 1.0f);
        return c;
    }
    if (dev.is_low_battery || dev.battery_percent <= 10) {
        /* Kit low palette (<=10%): #FFA3B0 -> #FF5C6C -> #F03E4D (back #FFD0D7) */
        c.top       = HexColor(0xFFA3B0, 1.0f);
        c.mid       = HexColor(0xFF5C6C, 1.0f);
        c.bot       = HexColor(0xF03E4D, 1.0f);
        c.wave_back = HexColor(0xFFD0D7, 1.0f);
        return c;
    }
    if (dev.battery_percent <= 40) {
        /* Kit mid palette (11%-40%, unified threshold): #FFE875 -> #FFC233 -> #FF9824 (back #FFF3B0) */
        c.top       = HexColor(0xFFE875, 1.0f);
        c.mid       = HexColor(0xFFC233, 1.0f);
        c.bot       = HexColor(0xFF9824, 1.0f);
        c.wave_back = HexColor(0xFFF3B0, 1.0f);
        return c;
    }
    /* Kit high palette (>40%): #82F7C6 -> #34DE89 -> #1EC673 (back #B8FBE0) */
    c.top       = HexColor(0x82F7C6, 1.0f);
    c.mid       = HexColor(0x34DE89, 1.0f);
    c.bot       = HexColor(0x1EC673, 1.0f);
    c.wave_back = HexColor(0xB8FBE0, 1.0f);
    return c;
}

bool ApplyWin11Backdrop(HWND hwnd, bool is_dark) {
    if (!hwnd) return false;

    /* Extend glass across full client area so DWM Acrylic shows beneath DirectComposition. */
    MARGINS margins = { -1, -1, -1, -1 };
    DwmExtendFrameIntoClientArea(hwnd, &margins);

    /* DWMWA_USE_IMMERSIVE_DARK_MODE = 20 */
    BOOL dark_val = is_dark ? TRUE : FALSE;
    DwmSetWindowAttribute(hwnd, 20, &dark_val, sizeof(dark_val));

    /* DWMWA_WINDOW_CORNER_PREFERENCE = 33, DWMWCP_ROUND = 2 */
    DWORD corner_pref = 2;
    DwmSetWindowAttribute(hwnd, 33, &corner_pref, sizeof(corner_pref));

    /* DWMWA_SYSTEMBACKDROP_TYPE = 38:
     * 3 = DWMSBT_TRANSIENTWINDOW (Acrylic - closest to iOS frosted glass)
     * 4 = DWMSBT_TABBEDWINDOW (Mica Alt fallback) */
    DWORD backdrop = 3;
    HRESULT hr = DwmSetWindowAttribute(hwnd, 38, &backdrop, sizeof(backdrop));
    if (FAILED(hr)) {
        backdrop = 4;
        hr = DwmSetWindowAttribute(hwnd, 38, &backdrop, sizeof(backdrop));
    }
    return SUCCEEDED(hr);
}

void ClearWin11BackdropForExit(HWND hwnd) {
    if (!hwnd) return;
    /* DWMSBT_NONE = 1, DWMWCP_DONOTROUND = 1 -> pure transparent DirectComposition surface */
    DWORD none = 1;
    DwmSetWindowAttribute(hwnd, 38, &none, sizeof(none));
    DwmSetWindowAttribute(hwnd, 33, &none, sizeof(none));
}

} /* namespace octans_ui */
