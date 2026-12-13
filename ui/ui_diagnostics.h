#pragma once
#include "ui_internal.h"

namespace octans_ui {
constexpr size_t SheetPageBytes = 24u * 1024u;
bool SetDiagnosticPage(HWND edit, const char *report, size_t length, int page);
bool OpenDiagnostics(HWND parent, const octans_diag_request_t &req, DiagnosticHandler ready);
void CancelDiagnostics(DiagnosticHandler ready);
}
