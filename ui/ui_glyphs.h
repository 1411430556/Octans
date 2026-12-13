#ifndef OCTANS_UI_GLYPHS_H
#define OCTANS_UI_GLYPHS_H

#include "ui_internal.h"

namespace octans_ui {

/* Draw a smooth circular progress arc centered at (cx, cy), starting at 12 o'clock (-90 deg).
 * Handles 0%, 100%, and optional bottom-notch gap cleanly without SVG/D2D 360-deg degeneracy. */
void DrawBatteryRingArc(
    ID2D1Factory *factory,
    ID2D1RenderTarget *rt,
    ID2D1Brush *brush,
    ID2D1StrokeStyle *round_cap_style,
    float cx, float cy,
    float radius,
    float stroke_width,
    float fraction,
    bool leave_bottom_notch = false
);

/* Draw bespoke vector peripheral glyph centered at (cx, cy) within radius `size` (half-extent).
 * Scales cleanly from 6px (tray icon) up to 24dp (panel card). */
void DrawDeviceGlyph(
    ID2D1Factory *factory,
    ID2D1RenderTarget *rt,
    ID2D1Brush *brush,
    octans_device_kind_t kind,
    float cx, float cy,
    float half_size,
    bool compact_tray = false
);

/* Draw full-canvas hollow device outline framed specifically for Pulsar's
 * center-embedded battery digits (clean outer silhouette + top cues, zero center clutter). */
void DrawPulsarDeviceFrame(
    ID2D1Factory *factory,
    ID2D1RenderTarget *rt,
    ID2D1Brush *brush,
    ID2D1StrokeStyle *round_cap_style,
    octans_device_kind_t kind,
    float cx, float cy,
    float box_size
);

/* Draw crisp Apple-style charging lightning bolt centered at (cx, cy). */
void DrawLightningBolt(
    ID2D1Factory *factory,
    ID2D1RenderTarget *rt,
    ID2D1Brush *brush,
    float cx, float cy,
    float half_height
);

/* Draw minimalist thumbtack/pin indicator for pinned tray device. */
void DrawPinIcon(
    ID2D1Factory *factory,
    ID2D1RenderTarget *rt,
    ID2D1Brush *brush,
    float cx, float cy,
    float half_size,
    bool filled
);

/* Draw minimalist circular refresh arrow (rotatable via rotation_deg). */
void DrawRefreshIcon(
    ID2D1Factory *factory,
    ID2D1RenderTarget *rt,
    ID2D1Brush *brush,
    ID2D1StrokeStyle *round_cap_style,
    float cx, float cy,
    float radius,
    float rotation_deg
);

/* Draw 12-segment precision radial dial (Scheme 3: Pulsar, -215 deg to +35 deg). */
void DrawPrecisionDialArc(
    ID2D1RenderTarget *rt,
    ID2D1Brush *active_brush,
    ID2D1Brush *track_brush,
    ID2D1StrokeStyle *round_cap_style,
    float cx, float cy,
    float inner_r,
    float outer_r,
    float stroke_width,
    float fraction
);

/* Draw Scheme 4 (Quasar) panel centerpiece: clean symmetrical left & right orbital wings
 * rising evenly from bottom to top (open polar axes, zero gimmicks). */
void DrawQuasarDualArcs(
    ID2D1Factory *factory,
    ID2D1RenderTarget *rt,
    ID2D1Brush *active_brush,
    ID2D1Brush *track_brush,
    ID2D1StrokeStyle *round_cap_style,
    float cx, float cy,
    float radius,
    float stroke_width,
    float fraction
);

/* Draw Scheme 1 (Octans, Default) translucent 3-stop gradient liquid-filled device silhouette
 * (48x48 viewBox scaled to `size`). When wave_time_sec >= 0, renders gentle dual-layer flowing waves
 * (panel mode); when wave_time_sec < 0, renders a clean static vertical gradient (tray mode). */
void DrawLiquidSilhouetteGlyph(
    ID2D1Factory *factory,
    ID2D1RenderTarget *rt,
    ID2D1StrokeStyle *round_cap_style,
    octans_device_kind_t kind,
    float cx, float cy,
    float size,
    float fraction,
    const D2D1_COLOR_F &liq_top,
    const D2D1_COLOR_F &liq_mid,
    const D2D1_COLOR_F &liq_bot,
    const D2D1_COLOR_F &wave_back,
    const D2D1_COLOR_F &track_col,
    const D2D1_COLOR_F &detail_col,
    float wave_time_sec = -1.0f,
    float alpha = 1.0f
);

/* Draw minimalist radar/signal scan icon (used for "扫描设备"). */
void DrawScanRadarIcon(
    ID2D1Factory *factory,
    ID2D1RenderTarget *rt,
    ID2D1Brush *brush,
    ID2D1StrokeStyle *round_cap_style,
    float cx, float cy,
    float radius
);

/* Draw the scan field behind the panel logo (variant 0 = polar radar, 1 = constellation lock-on). */
void DrawScanField(
    ID2D1Factory *factory,
    ID2D1RenderTarget *rt,
    ID2D1StrokeStyle *round_cap_style,
    float cx, float cy,
    float base_radius,
    bool is_dark,
    float elapsed_sec,
    float alpha,
    int variant = 0
);

/* Draw animated scan-complete emerald checkmark bloom (progress in [0..1]). */
void DrawScanCompleteAnim(
    ID2D1Factory *factory,
    ID2D1RenderTarget *rt,
    ID2D1StrokeStyle *round_cap_style,
    float cx, float cy,
    float radius,
    bool is_dark,
    float progress,
    float alpha
);

/* Draw minimalist trash/delete icon for context menu. */
void DrawTrashIcon(
    ID2D1RenderTarget *rt,
    ID2D1Brush *brush,
    ID2D1StrokeStyle *round_cap_style,
    float cx, float cy,
    float half_size
);

/* Draw three horizontal ellipsis dots ("..."). */
void DrawMoreIcon(
    ID2D1RenderTarget *rt,
    ID2D1Brush *brush,
    float cx, float cy,
    float radius
);

/* Speech-bubble feedback glyph used by the Settings row. */
void DrawFeedbackGlyph(
    ID2D1RenderTarget *rt,
    ID2D1Brush *brush,
    ID2D1StrokeStyle *round_cap_style,
    float cx, float cy,
    float half_size
);

/* Shared orbital spinner (formerly private to the About sheet). */
void DrawOrbitalSpinner(
    ID2D1Factory *factory,
    ID2D1RenderTarget *rt,
    float cx, float cy,
    float radius,
    float angle_deg,
    const D2D1_COLOR_F &track_col,
    const D2D1_COLOR_F &arc_col,
    float stroke_w,
    ID2D1SolidColorBrush *brush,
    ID2D1StrokeStyle *stroke_style
);

} /* namespace octans_ui */

#endif /* OCTANS_UI_GLYPHS_H */
