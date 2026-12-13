#include "ui_diagnostics.h"
#include "ui_feedback_send.h"
#include "ui_theme.h"
#include "octans_capture.h"
#include <commdlg.h>
#include <dbt.h>
#include <stdio.h>

namespace octans_ui {
bool SetDiagnosticPage(HWND edit, const char *report, size_t length, int page) {
    auto boundary = [&](int n) {
        size_t at = n * SheetPageBytes;
        if (at >= length) return length;
        if (!at) return at;
        for (size_t p = at; p > at - 512; --p) {
            if (report[p-1] == '\n') return p;
        }
        while (at && (static_cast<unsigned char>(report[at]) & 0xc0) == 0x80) --at;
        if (at && report[at-1] == '\r') --at;
        return at;
    };
    size_t start = boundary(page);
    const char *text = report + start;
    int bytes = static_cast<int>(boundary(page+1) - start);
    int chars = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, bytes, nullptr, 0);
    if (chars <= 0) return false;
    size_t line_breaks = 0;
    size_t char_count = static_cast<size_t>(chars);
    wchar_t *wide = (wchar_t *)HeapAlloc(GetProcessHeap(), 0,
                                         (char_count * 2u + 1u) * sizeof(wchar_t));
    if (!wide) return false;
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, bytes, wide, chars)) {
        HeapFree(GetProcessHeap(), 0, wide);
        return false;
    }
    for (int i = 0; i < chars; ++i) {
        if (wide[i] == L'\n' && (i == 0 || wide[i - 1] != L'\r')) ++line_breaks;
    }
    size_t output_len = char_count + line_breaks;
    size_t write = output_len;
    wide[output_len] = L'\0';
    for (int i = chars; i > 0; --i) {
        wchar_t ch = wide[i - 1];
        wide[--write] = ch;
        if (ch == L'\n' && (i <= 1 || wide[i - 2] != L'\r')) wide[--write] = L'\r';
    }
    /* No EM_SCROLLCARET: it yanked the caret into view and flashed the
     * text on every open. Fresh reports land at the top on their own. */
    bool success = false;
    if (SetWindowTextW(edit, wide) && GetWindowTextLengthW(edit) == int(output_len)) {
        success = true;
    }
    SendMessageW(edit, EM_SETSEL, 0, 0);
    SendMessageW(edit, WM_VSCROLL, SB_TOP, 0);
    InvalidateRect(edit, nullptr, FALSE);
    HeapFree(GetProcessHeap(), 0, wide);
    return success;
}

namespace {
enum { Type=101, Target, Model, Link, Refresh, Primary, Secondary, Extra, Preview, Previous, Next, Reference, Mark };
enum { Pick, Normal, Off, On, Plug, Unplug, Extend, Complete, Failed };
struct Wizard {
    HWND hwnd, parent;
    DiagnosticHandler handler;
    octans_capture_t *job;
    UINT dpi;
    int step, pending, result, page;
    bool linked, adding, dark, standalone;
    HFONT normal, bold, title;
    HBRUSH field;
    wchar_t target[176], message[160];
};
Wizard w;
const wchar_t *L10n(const wchar_t *zh, const wchar_t *en) {
    return GetState().language <= UI_LANG_ZH_TW ? zh : en;
}
int Px(int value) { return MulDiv(value, w.dpi, 96); }
HWND Item(int id) { return GetDlgItem(w.hwnd, id); }
LONG Read(volatile LONG &x) { return InterlockedCompareExchange(&x, 0, 0); }
COLORREF Surface() { return w.dark ? RGB(43,44,48) : RGB(255,255,255); }
COLORREF Ink() { return w.dark ? RGB(247,248,250) : RGB(29,31,36); }
COLORREF Muted() { return w.dark ? RGB(184,189,202) : RGB(90,99,115); }
COLORREF Accent() { return w.dark ? RGB(98,173,255) : RGB(0,102,210); }
void Round(HDC dc, RECT r, COLORREF fill, COLORREF border, int radius=12) {
    auto brush = CreateSolidBrush(fill);
    auto pen = CreatePen(PS_SOLID, 1, border);
    auto ob = SelectObject(dc, brush);
    auto op = SelectObject(dc, pen);
    RoundRect(dc, r.left, r.top, r.right, r.bottom, Px(radius), Px(radius));
    SelectObject(dc, op); SelectObject(dc, ob);
    DeleteObject(pen); DeleteObject(brush);
}
void Label(HDC dc, HFONT font, COLORREF fg, const wchar_t *value, int x, int y, int width, int height,
           UINT flags = DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS) {
    RECT r{Px(x), Px(y), Px(x+width), Px(y+height)};
    auto old = SelectObject(dc, font);
    SetTextColor(dc, fg);
    DrawTextW(dc, value, -1, &r, DT_NOPREFIX | flags);
    SelectObject(dc, old);
}
const wchar_t *Title() {
    switch (w.step) {
    case Pick: return L10n(L"选择要诊断的设备", L"Choose a device");
    case Normal: return L10n(L"保持正常连接", L"Keep the device connected");
    case Off: return L10n(L"关闭设备电源", L"Switch the device off");
    case On: return L10n(L"重新打开设备", L"Switch the device on");
    case Plug: return L10n(L"插入充电线", L"Connect the charging cable");
    case Unplug: return L10n(L"拔掉充电线", L"Disconnect the cable");
    case Extend: return L10n(L"需要记录更久吗？", L"Keep recording?");
    case Complete: return Read(w.job->limited) ? L10n(L"采集提前停止，仅保留部分记录", L"Recording stopped early. Partial report.")
                                             : L10n(L"诊断报告已生成", L"Your report is ready");
    default: return L10n(L"诊断中断", L"Recording interrupted");
    }
}
const wchar_t *Hint() {
    switch (w.step) {
    case Pick: return L10n(L"保持问题出现时的连接方式。找不到型号时，拔插接收器并刷新列表，对比新增的设备。",
        L"Use the connection that showed the issue. Reconnect the receiver and refresh to identify it.");
    case Normal: return w.standalone
        ? L10n(L"保持当前连接。主程序未运行，本次没有缓存和界面对照。要对比读数，请先启动 Octans。",
            L"Stay connected. Start Octans before diagnostics to compare the cache and displayed battery.")
        : L10n(L"先别插拔设备。可以记下官方驱动显示的电量，方便与 Octans 的读数对照。",
            L"Stay connected. You can record the vendor app's battery reading to compare it with Octans.");
    case Off: return L10n(L"保留接收器，只关设备。等指示灯熄灭后点击下方按钮。没有开关可以跳过。",
        L"Leave the receiver plugged in. Confirm once the light goes out. Skip if there is no switch.");
    case On: return L10n(L"等设备恢复连接后确认。如果仍然离线，稍等几秒后也可以继续。",
        L"Confirm after reconnecting. If it stays offline, wait a few seconds and continue.");
    case Plug: return L10n(L"等充电指示灯亮起。若接到电脑后出现新的有线设备，可点“关联有线设备”选择它。",
        L"Wait for charging. If a new USB device appears, use Link USB to include it in this report.");
    case Unplug: return L10n(L"等无线连接恢复后确认。需要长时间记录充电变化时，可以保持插线，跳过这步。",
        L"Confirm when wireless returns. To record a longer charge, leave it connected and skip this step.");
    case Extend: return L10n(L"保持此页打开即可持续记录，每 15 秒补采一次。电量变化时可再记一次，复现问题后再结束。",
        L"Leave this page open for continuous recording and 15 s snapshots. Finish when the problem occurs.");
    case Complete: return w.job->length > 60000
        ? L10n(L"报告较大，请保存为 .txt 附件。提交前请检查原始数据。", L"Save the large report as a .txt attachment. Review before sharing.")
        : L10n(L"请检查原始数据。复制或保存后，你可以自行提交给开发者。", L"Review the raw report before copying, saving or sharing it.");
    default: return L10n(L"请确认设备仍在线，再关闭窗口重新诊断。", L"Check the connection and reopen diagnostics.");
    }
}
void Paint(HDC dc) {
    RECT r;
    GetClientRect(w.hwnd, &r);
    auto bg = CreateSolidBrush(w.dark ? RGB(27,28,32) : RGB(244,246,250));
    FillRect(dc, &r, bg);
    DeleteObject(bg);
    SetBkMode(dc, TRANSPARENT);
    auto j = w.job;
    const int active = w.step == Pick ? 0 : w.step <= On ? 1 : w.step <= Extend ? 2 : 3;
    const wchar_t *labels[] = {L10n(L"选择设备", L"Device"), L10n(L"连接状态", L"Connection"),
                               L10n(L"充电变化", L"Charging"), L10n(L"诊断报告", L"Report")};
    COLORREF line = w.dark ? RGB(64,67,73) : RGB(222,226,234);
    for (int i = 0; i < 4; ++i) {
        int x = 26 + 145*i;
        COLORREF color = i <= active ? Accent() : line;
        Round(dc, {Px(x),Px(20),Px(x+133),Px(24)}, color, color, 4);
        Label(dc, i == active ? w.bold : w.normal, i == active ? Accent() : Muted(), labels[i], x, 29, 135, 24);
    }
    Round(dc, {Px(24),Px(66),Px(596),Px(387)}, Surface(), line, 24);
    Label(dc, w.title, Ink(), Title(), 46, 83, 528, 35);
    Label(dc, w.normal, Muted(), Hint(), 46, 122, 528, 50, DT_WORDBREAK);
    if (w.step == Pick) {
        Label(dc, w.bold, Ink(), L10n(L"设备类型", L"Device type"), 46, 174, 208, 24);
        Label(dc, w.bold, Ink(), L10n(L"连接方式", L"Connection"), 304, 174, 262, 24);
        Label(dc, w.bold, Ink(), L10n(L"设备或接收器", L"Device or receiver"), 46, 237, 520, 24);
        Label(dc, w.bold, Ink(), *j->req.brand_hint ? j->req.brand_hint :
              L10n(L"品牌和型号（选填）", L"Brand and model (optional)"), 46, 302, 515, 24);
    } else if (w.step != Failed) {
        if (w.step != Complete) {
            Label(dc, w.bold, Ink(), w.target, 46, 187, 528, 26);
            if (w.adding) {
                Label(dc, w.normal, Muted(), L10n(L"只选择刚插线的设备",L"Select only the device just connected"), 46, 220, 520, 25);
            } else {
                const wchar_t *info = w.step == Extend
                    ? L10n(L"正在延长记录，达到容量上限后自动停止。", L"Extended recording stops at the size limit.")
                    : L10n(L"持续监听中，完成操作后再确认。", L"Listening continuously. Confirm after each action.");
                Label(dc, w.normal, Accent(), w.pending ? L10n(L"正在读取设备信息，请稍候…", L"Reading device data…") : info, 46, 232, 526, 35);
                Label(dc, w.normal, Ink(), L10n(L"官方显示的电量（选填）", L"Vendor battery % (optional)"), 46, 283, 267, 32);
                Label(dc, w.normal, Muted(), L"%", 406, 283, 36, 32);
            }
        }
        wchar_t stats[180];
        ULONGLONG sec = (GetTickCount64()-j->started)/1000;
        if (w.step == Complete)
            swprintf(stats, 180, L10n(L"%.1f KB     报文 %ld     变化 %ld     读取失败 %ld", L"%.1f KB     Frames %ld     Changes %ld     Read errors %ld"),
                     j->length/1024., Read(j->frames), Read(j->changes), Read(j->errors));
        else swprintf(stats, 180, L10n(L"%02llu:%02llu      报文 %ld      变化 %ld      读取失败 %ld", L"%02llu:%02llu     Frames %ld     Changes %ld     Read errors %ld"),
                      sec/60, sec%60, Read(j->frames), Read(j->changes), Read(j->errors));
        Label(dc, w.bold, Ink(), stats, 46, 337, 530, 32);
    }
    wchar_t page[48] = {};
    if (w.step == Complete && j->length > SheetPageBytes)
        swprintf(page, 48, L"   %d / %zu", w.page+1, (j->length+SheetPageBytes-1)/SheetPageBytes);
    auto note = w.message[0] ? w.message : w.step == Pick
        ? L10n(L"只读采集原始报文，报告保存在本机，不会自动上传。", L"Read-only. Raw reports stay local unless you share them.")
        : w.step == Complete && Read(j->limited)
        ? L10n(L"达到容量上限或系统休眠，请分段重测。", L"Size limit or system sleep. Repeat in shorter sessions.")
        : w.step == Complete ? L10n(L"只在本机生成，未上传。",L"Local only. Nothing uploaded.")
        : L10n(L"不支持的步骤可跳过。关闭窗口会取消本次诊断。", L"Skip unsupported steps. Closing cancels this session.");
    Label(dc, w.normal, w.message[0] ? Accent() : Muted(), note, 27, 391, 566, 28);
    if (*page) Label(dc, w.normal, Ink(), page, 165, 429, 135, 38, DT_SINGLELINE|DT_CENTER|DT_VCENTER);
}

void DropFonts() {
    if (w.normal) DeleteObject(w.normal);
    if (w.bold) DeleteObject(w.bold);
    if (w.title) DeleteObject(w.title);
}
HFONT Font(int height, int weight) {
    return CreateFontW(-Px(height), 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                       CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei UI");
}
void Move(int id, int x, int y, int width, int height) {
    SendMessageW(Item(id), WM_SETFONT, (WPARAM)w.normal, FALSE);
    MoveWindow(Item(id), Px(x), Px(y), Px(width), Px(height), TRUE);
}
void Layout() {
    DropFonts();
    w.normal = Font(15, FW_NORMAL);
    w.bold = Font(15, FW_SEMIBOLD);
    w.title = Font(23, FW_SEMIBOLD);
    Move(Type,46,202,235,244);
    Move(Link,304,202,268,204);
    Move(Target,46,263,526,256);
    Move(Model,46,329,526,30);
    Move(Refresh,25,429,116,38);
    Move(Extra,149,429,156,38);
    Move(Secondary,314,429,122,38);
    Move(Primary,446,429,150,38);
    Move(Preview,46,171,528,156);
    Move(Previous,150,429,36,38);
    Move(Next,269,429,36,38);
    Move(Reference,321,283,77,32);
    Move(Mark,444,280,128,38);
}
void Button(int id, const wchar_t *text, bool enabled=true) {
    auto ctrl = Item(id);
    if (text) SetWindowTextW(ctrl, text);
    EnableWindow(ctrl, enabled);
    ShowWindow(ctrl, text ? SW_SHOW : SW_HIDE);
}
void Update() {
    const bool busy = w.pending != 0;
    const bool pick = w.step == Pick;
    const bool done = w.step == Complete;
    const bool select = pick || w.adding;
    const bool chosen = SendMessageW(Item(Target), CB_GETCURSEL, 0, 0) != CB_ERR;
    const bool category = SendMessageW(Item(Type), CB_GETCURSEL, 0, 0) != CB_ERR;
    for (int id = Type; id <= Link; ++id) {
        ShowWindow(Item(id), (id == Target ? select : pick) ? SW_SHOW : SW_HIDE);
        EnableWindow(Item(id), !busy && (id != Target || !pick || category) &&
            !(w.parent && ((id == Model && *w.job->req.model_hint) || (id == Link && w.job->req.conn_hint))));
    }
    ShowWindow(Item(Preview), done ? SW_SHOW : SW_HIDE);
    auto cancel = L10n(L"取消",L"Cancel");
    const wchar_t *next[] = {L10n(L"开始诊断",L"Start"), L10n(L"下一步",L"Continue"),
        L10n(L"已关机",L"Powered off"), L10n(L"已开机",L"Powered on"), L10n(L"已插线",L"Connected"),
        L10n(L"已拔线",L"Unplugged"), L10n(L"结束并生成报告",L"Finish"), w.handler ? L10n(L"使用这份报告",L"Use report") : L10n(L"完成",L"Done"),
        L10n(L"关闭",L"Close")};
    Button(Primary, w.adding ? L10n(L"确认关联",L"Link") : next[w.step],
           !busy && (!select || (chosen && category)));
    Button(Secondary, pick || w.adding ? cancel : done ? L10n(L"复制全文",L"Copy all") :
           w.step == Extend || w.step == Failed ? nullptr : w.step == Normal
           ? L10n(L"直接结束",L"Finish now") : L10n(L"跳过",L"Skip"), !busy || pick);
    Button(Refresh, select ? L10n(L"刷新列表",L"Refresh") : done ? L10n(L"另存为",L"Save as") : nullptr, !busy);
    Button(Extra, w.step == Plug && !w.linked && !w.adding ? L10n(L"关联有线设备",L"Link USB") : nullptr, !busy);
    bool multi = done && w.job->length > SheetPageBytes;
    Button(Previous, multi ? L"‹" : nullptr, w.page > 0);
    Button(Next, multi ? L"›" : nullptr, done && (w.page+1)*SheetPageBytes < w.job->length);
    bool marking = !select && w.step > Pick && w.step < Complete;
    ShowWindow(Item(Reference), marking ? SW_SHOW : SW_HIDE);
    EnableWindow(Item(Reference), marking && !busy);
    Button(Mark, marking ? L10n(L"记录电量",L"Mark level") : nullptr, !busy);
    InvalidateRect(w.hwnd, nullptr, FALSE);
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
    Update();
}
void FillChoices() {
    HWND box = Item(Target);
    auto j = w.job;
    SendMessageW(box, CB_RESETCONTENT, 0, 0);
    int suggested = -1, hits = 0;
    for (int i = 0; i < j->count; ++i) {
        if (j->choices[i].type == TARGET_WINDOWS && SendMessageW(Item(Type), CB_GETCURSEL, 0, 0) != 3) continue;
        SendMessageW(box, CB_ADDSTRING, 0, (LPARAM)j->choices[i].label);
        if (j->choices[i].suggested) { suggested = i; ++hits; }
    }
    if (hits == 1 && !w.adding) SendMessageW(box, CB_SETCURSEL, suggested, 0);
    if (!j->count) wcscpy_s(w.message, L10n(L"未发现其他设备，插线后可刷新。",L"No other device found. Connect and refresh."));
}

void Save() {
    wchar_t path[MAX_PATH] = L"Octans-Diagnostics.txt";
    OPENFILENAMEW of{};
    of.lStructSize = sizeof(of);
    of.hwndOwner = w.hwnd;
    of.lpstrFilter = L"Text (*.txt)\0*.txt\0\0";
    of.lpstrFile = path;
    of.nMaxFile = MAX_PATH;
    of.lpstrDefExt = L"txt";
    of.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    auto lib = LoadLibraryExW(L"comdlg32.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    auto dialog = lib ? reinterpret_cast<decltype(&GetSaveFileNameW)>(GetProcAddress(lib, "GetSaveFileNameW")) : nullptr;
    BOOL chosen = dialog && dialog(&of);
    if (lib) FreeLibrary(lib);
    if (!dialog) wcscpy_s(w.message, L10n(L"无法打开保存对话框。",L"Save dialog unavailable."));
    if (!chosen || !w.hwnd) return;
    HANDLE file = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    DWORD n = 0;
    bool ok = file != INVALID_HANDLE_VALUE && WriteFile(file, w.job->report, DWORD(w.job->length), &n, nullptr)
              && n == w.job->length;
    if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
    wcscpy_s(w.message, ok ? L10n(L"诊断报告已保存。",L"Report saved.") : L10n(L"保存失败，请重试。",L"Could not save the file."));
}
void ShowPage(int page) {
    if (SetDiagnosticPage(Item(Preview), w.job->report, w.job->length, page)) w.page = page;
    else wcscpy_s(w.message, L10n(L"预览失败，请另存为文件。", L"Preview unavailable. Save the report to view it."));
}
void Tick() {
    auto j = w.job;
    if (w.step >= Complete) return;
    Views();
    LONG64 io = InterlockedCompareExchange64(&j->io_start, 0, 0);
    if (io && GetTickCount64() >= ULONGLONG(io) + 5000) CancelSynchronousIo(j->thread);
    if (WaitForSingleObject(j->thread, 0) == WAIT_OBJECT_0) {
        w.step = j->length ? Complete : Failed;
        w.adding = false;
        w.pending = 0;
        KillTimer(w.hwnd, 1);
        if (j->length) {
            ShowPage(0);
        }
        Update();
        return;
    }
    if (w.pending && !Read(j->command)) {
        int cmd = w.pending;
        if (cmd == CAP_BEGIN && GetTickCount64() - j->started < 4000) return;
        w.pending = 0;
        if (cmd == CAP_LIST) FillChoices();
        else if (cmd == CAP_MARK) {
            swprintf(w.message, ARRAYSIZE(w.message), L10n(L"已记录官方读数 %d%%。", L"Recorded vendor reading %d%%."), j->reference);
            SetWindowTextW(Item(Reference), L"");
        }
        else if (cmd == CAP_LINK) {
            w.adding = false;
            w.linked = true;
            wcscpy_s(w.message, L10n(L"有线设备已加入本次记录。",L"USB device included."));
        } else if (cmd >= CAP_OFF && cmd <= CAP_UNPLUG) ++w.step;
        Update();
    } else if (w.step > Pick) {
        RECT r{Px(44),Px(337),Px(576),Px(371)};
        InvalidateRect(w.hwnd, &r, FALSE);
    }
}
void Action(int id) {
    auto j = w.job;
    w.message[0] = 0;
    if (id == Type || id == Target) {
        if (id == Type && !w.pending && w.step == Pick) FillChoices();
        Update();
        return;
    }
    if (w.pending && !(id == Secondary && w.step == Pick)) return;
    if (id == Mark) {
        BOOL valid = FALSE;
        UINT pct = GetDlgItemInt(w.hwnd, Reference, &valid, FALSE);
        if (valid && pct <= 100) {
            j->reference = int(pct);
            Request(CAP_MARK);
            return;
        }
        wcscpy_s(w.message, L10n(L"请填写 0 到 100 之间的整数。", L"Enter a whole number from 0 to 100."));
    } else if (w.step == Complete && (id == Previous || id == Next)) ShowPage(w.page + (id == Next ? 1 : -1));
    else if (w.step == Complete && id == Refresh) Save();
    else if (w.step == Complete && id == Secondary) {
        bool ok = FeedbackCopyUtf8(w.hwnd, j->report);
        wcscpy_s(w.message, ok ? L10n(L"已复制全部诊断内容。",L"Report copied.") :
                                 L10n(L"剪贴板被占用，请重试。",L"Clipboard busy. Try again."));
    } else if (id == Refresh || id == Extra) {
        if (id == Extra) w.adding = true;
        Request(CAP_LIST);
        return;
    } else if (w.adding) {
        if (id == Primary) {
            j->selected = int(SendMessageW(Item(Target), CB_GETCURSEL, 0, 0));
            if (j->selected >= 0) Request(CAP_LINK);
            return;
        }
        w.adding = false;
    } else if (w.step >= Complete || (w.step == Pick && id == Secondary)) {
        w.result = w.step == Complete ? 0 : w.step == Failed ? -1 : -2;
        DestroyWindow(w.hwnd);
        return;
    } else if (w.step == Pick) {
        int idx = int(SendMessageW(Item(Type), CB_GETCURSEL, 0, 0));
        static const int kinds[] = {OCTANS_DEV_MOUSE,OCTANS_DEV_KEYBOARD,OCTANS_DEV_HEADSET,OCTANS_DEV_GAMEPAD,
                                    OCTANS_DEV_EARBUDS,OCTANS_DEV_SPEAKER,OCTANS_DEV_STYLUS,OCTANS_DEV_OTHER};
        j->selected = int(SendMessageW(Item(Target), CB_GETCURSEL, 0, 0));
        if (idx < 0 || idx >= int(ARRAYSIZE(kinds)) || j->selected < 0 || j->selected >= j->count) return;
        j->category = kinds[idx];
        j->req.conn_hint = uint8_t(SendMessageW(Item(Link), CB_GETCURSEL, 0, 0));
        GetWindowTextW(Item(Model), j->req.model_hint, ARRAYSIZE(j->req.model_hint));
        wcscpy_s(w.target, j->choices[j->selected].label);
        j->started = GetTickCount64();
        w.step = Normal;
        Request(CAP_BEGIN);
        return;
    } else if (w.step == Normal && id == Primary) {
        w.step = Off;
    } else if (w.step == Normal || w.step == Extend) {
        Request(CAP_FINISH);
        return;
    } else {
        Request(w.step - Off + CAP_OFF, id == Secondary);
        return;
    }
    if (w.hwnd) Update();
}

LRESULT CALLBACK Proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE: {
        w.hwnd = hwnd;
        DisableWindowIme(hwnd);
        w.field = CreateSolidBrush(Surface());
        BOOL dark = w.dark;
        DwmSetWindowAttribute(hwnd, 20, &dark, sizeof(dark));
        for (int id = Type; id <= Mark; ++id) {
            bool edit = id == Model || id == Preview || id == Reference;
            bool combo = id <= Link && !edit;
            DWORD style = WS_CHILD | WS_TABSTOP;
            if (edit) style |= id == Preview ? ES_READONLY | ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL : ES_AUTOHSCROLL;
            else style |= combo ? CBS_DROPDOWNLIST | CBS_HASSTRINGS | WS_VSCROLL : BS_OWNERDRAW;
            if (id == Reference) style |= ES_NUMBER | ES_CENTER;
            HWND ctrl = CreateWindowExW(edit ? WS_EX_CLIENTEDGE : 0, edit ? L"EDIT" : combo ? L"COMBOBOX" : L"BUTTON",
                         L"", style, 0, 0, 0, 0, hwnd, (HMENU)(INT_PTR)id, GetModuleHandleW(nullptr), nullptr);
            if (!ctrl) return -1;
            if (id != Model) DisableWindowIme(ctrl);
            if (edit) SendMessageW(ctrl, EM_SETLIMITTEXT, id == Preview ? 2*(SheetPageBytes+512) : id == Reference ? 3 : 63, 0);
        }
        Layout();
        const wchar_t *types[] = {L10n(L"鼠标",L"Mouse"), L10n(L"键盘",L"Keyboard"), L10n(L"耳机",L"Headset"),
            L10n(L"手柄",L"Controller"), L10n(L"真无线耳机",L"Earbuds"), L10n(L"音箱",L"Speaker"),
            L10n(L"手写笔",L"Stylus"), L10n(L"其他设备",L"Other")};
        for (auto str : types) SendMessageW(Item(Type), CB_ADDSTRING, 0, (LPARAM)str);
        const wchar_t *links[] = {L10n(L"不确定",L"Unknown"), L10n(L"2.4G 接收器",L"2.4G receiver"),
                                 L10n(L"蓝牙",L"Bluetooth"), L10n(L"USB 有线",L"USB cable"), L10n(L"星闪",L"NearLink")};
        for (auto str : links) SendMessageW(Item(Link), CB_ADDSTRING, 0, (LPARAM)str);
        SendMessageW(Item(Link), CB_SETCURSEL, w.job->req.conn_hint, 0);
        SetWindowTextW(Item(Model), w.job->req.model_hint);
        Request(CAP_LIST);
        if (!SetTimer(hwnd, 1, 200, nullptr)) return -1;
        return 0;
    }
    case WM_DPICHANGED: {
        auto r = reinterpret_cast<RECT *>(lp);
        w.dpi = HIWORD(wp);
        SetWindowPos(hwnd, nullptr, r->left, r->top, r->right-r->left, r->bottom-r->top, SWP_NOZORDER);
        Layout();
        return 0;
    }
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hwnd, &ps);
        HDC mem = CreateCompatibleDC(dc);
        RECT r;
        GetClientRect(hwnd, &r);
        auto bmp = CreateCompatibleBitmap(dc, r.right, r.bottom);
        auto old = SelectObject(mem, bmp);
        Paint(mem);
        BitBlt(dc, 0, 0, r.right, r.bottom, mem, 0, 0, SRCCOPY);
        SelectObject(mem, old); DeleteObject(bmp); DeleteDC(mem);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_DRAWITEM: {
        auto p = reinterpret_cast<DRAWITEMSTRUCT *>(lp);
        if (p->CtlType != ODT_BUTTON) break;
        bool disabled = p->itemState & ODS_DISABLED, primary = p->CtlID == Primary && !disabled;
        auto bg = primary ? Accent() : Surface();
        auto fg = primary ? w.dark ? RGB(10,24,44) : RGB(255,255,255) : disabled ? Muted() : Ink();
        auto dc = p->hDC;
        RECT r = p->rcItem;
        auto base = CreateSolidBrush(p->CtlID == Mark ? Surface() : w.dark ? RGB(27,28,32) : RGB(244,246,250));
        FillRect(dc, &r, base);
        DeleteObject(base);
        auto edge = p->CtlID == Mark ? Accent() : bg;
        if (p->CtlID == Mark && !disabled) fg = Accent();
        Round(dc, r, bg, p->itemState & (ODS_FOCUS | ODS_SELECTED) ? Ink() : edge, 16);
        wchar_t caption[96];
        GetWindowTextW(p->hwndItem, caption, 96);
        SetTextColor(dc, fg); SetBkMode(dc, TRANSPARENT);
        auto old = SelectObject(dc, w.bold);
        DrawTextW(dc, caption, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        SelectObject(dc, old);
        return TRUE;
    }
    case WM_CTLCOLOREDIT: case WM_CTLCOLORLISTBOX: case WM_CTLCOLORSTATIC:
        SetBkColor((HDC)wp, Surface());
        SetTextColor((HDC)wp, Ink());
        return (LRESULT)w.field;
    case WM_DEVICECHANGE:
        if (wp == DBT_DEVNODES_CHANGED && w.step > Pick && w.step < Complete) SetTimer(hwnd, 2, 600, nullptr);
        return TRUE;
    case WM_TIMER:
        if (wp == 2) {
            KillTimer(hwnd, 2);
            InterlockedExchange(&w.job->rescan, 1);
            SetEvent(w.job->wake);
        } else Tick();
        return 0;
    case WM_COMMAND:
        if (LOWORD(wp) == IDCANCEL) SendMessageW(hwnd, WM_CLOSE, 0, 0);
        else if ((HIWORD(wp) == BN_CLICKED && LOWORD(wp) >= Refresh && LOWORD(wp) <= Mark &&
                 LOWORD(wp) != Preview && LOWORD(wp) != Reference &&
                 IsWindowVisible(Item(LOWORD(wp))) && IsWindowEnabled(Item(LOWORD(wp)))) ||
                 (HIWORD(wp) == CBN_SELCHANGE && (LOWORD(wp) == Type || LOWORD(wp) == Target)))
            Action(LOWORD(wp));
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
        Wizard old = w;
        DropFonts();
        DeleteObject(w.field);
        w = {};
        auto job = old.job;
        if (job->thread) CloseHandle(job->thread);
        if (old.handler && IsWindow(old.parent))
            old.handler(old.result, old.result ? nullptr : job->report, old.result ? 0 : job->length);
        octans_capture_release(job);
        if (old.standalone) GetState().ops.request_quit(GetState().backend_ctx);
        else if (GetState().initialized) ScheduleIdleCleanup();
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
    w.dark = st.is_dark;
    POINT pt{};
    GetCursorPos(&pt);
    HMONITOR monitor = parent ? MonitorFromWindow(parent, MONITOR_DEFAULTTONEAREST) : MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(monitor, &mi);
    auto area = mi.rcWork;
    w.dpi = GetMonitorDpiSafe(monitor, parent);
    while (Px(540) > area.bottom-area.top && w.dpi > 80) w.dpi -= 4;
    WNDCLASSW cls{};
    cls.hInstance = GetModuleHandleW(nullptr);
    cls.lpszClassName = L"OctansDiagnosticsWnd";
    cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    cls.hIcon = LoadIconW(cls.hInstance, MAKEINTRESOURCEW(101));
    cls.lpfnWndProc = Proc;
    RegisterClassW(&cls);
    DWORD style = WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN;
    RECT r{0,0,Px(620),Px(490)};
    AdjustWindowRectExForDpi(&r, style, FALSE, 0, GetMonitorDpiSafe(monitor, parent));
    int width = r.right-r.left, height = r.bottom-r.top;
    auto win = CreateWindowExW(0, cls.lpszClassName, L10n(L"Octans 设备诊断",L"Octans Diagnostics"), style,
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
    ShowWindow(win, SW_SHOW);
    SetForegroundWindow(win);
    SetFocus(Item(Type));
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
