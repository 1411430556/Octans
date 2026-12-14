#pragma once
#include "ui_internal.h"

namespace octans_ui {
// Keep long packet lines scrollable. Soft wrapping a large report blocks the UI.
constexpr DWORD DiagnosticTextStyle = ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | ES_AUTOHSCROLL |
                                      WS_VSCROLL | WS_HSCROLL;

inline bool ShowDiagnosticText(HWND edit, const wchar_t *text, int length) {
    SendMessageW(edit, EM_SETLIMITTEXT, length, 0);
    return SetWindowTextW(edit, text) && GetWindowTextLengthW(edit) == length;
}

bool OpenDiagnostics(HWND parent, const octans_diag_request_t &req, DiagnosticHandler ready,
                     HMONITOR monitor = nullptr);
void CancelDiagnostics(DiagnosticHandler ready);
}
