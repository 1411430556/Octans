#pragma once
#include "ui_internal.h"

namespace octans_ui {
void DrawAgentGlyph(ID2D1RenderTarget *rt, ID2D1SolidColorBrush *brush, ID2D1StrokeStyle *stroke, float x, float y);
void ShowAgentWindow(HMONITOR monitor);
void AgentOnThemeChanged();
void AgentShutdown();
}
