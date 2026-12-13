#include "ui_internal.h"
#include "ui_tray.h"
#include "ui_theme.h"
#include "ui_feedback_dlg.h"
#include "ui_settings_dlg.h"
#include <stdio.h>
#include <stdlib.h>

using namespace octans_ui;

static constexpr size_t kMockPoolSize = 7;

struct MockBackend {
    octans_device_view_t pool[kMockPoolSize] = {};
    size_t active_count = 1; /* Opens on 1-device 1:1 panel; cycles 1 -> 2 -> 3 -> 4 -> 7 -> 0 (+ / - step) */
    int autostart = 1;
    bool is_dark = true;
    bool sim_phase = false;
    char pinned_id[64] = {};
};

static MockBackend g_mock;

/* Realistic wireless desk setup covering ALL 7 battery/power states across all device kinds:
 *   1. Mouse    : Logitech GPW4 鹰眼 (2.4G, 78%, normal green)
 *   2. Keyboard : Keychron Q1 Pro    (2.4G, 92%, charging sky-blue + lightning)
 *   3. Headset  : HyperX Cloud III S (2.4G, 8%, low battery coral-red <=10%)
 *   4. Gamepad  : Xbox Elite 2 手柄   (BT, ~28%, medium warm-amber 11%-40% estimated)
 *   5. Earbuds  : AirPods Pro 2      (BT, 100%, full emerald-green)
 *   6. Stylus   : Surface Slim Pen 2 (HID, 46%, sleeping muted gray)
 *   7. Speaker  : JBL Flip 6 音箱     (BT, --, offline muted gray) */
static void FillMockDevices(MockBackend &m) {
    uint64_t now = GetTickCount64();

    /* 1. 无线鼠标: Logitech GPW4 鹰眼 (后端实机已测通 HID++ 2.0) */
    {
        octans_device_view_t &d = m.pool[0];
        d = {};
        strncpy(d.id, "logi-gpw4-046d-c54d", sizeof(d.id) - 1);
        wcsncpy(d.name, L"Logitech GPW4 \u9e70\u773c", 63);
        wcsncpy(d.brand, L"Logitech", 31);
        d.vid = 0x046D;
        d.pid = 0xC54D;
        d.kind = OCTANS_DEV_MOUSE;
        d.conn = OCTANS_CONN_DONGLE_24G;
        d.power_state = OCTANS_PWR_DISCHARGING;
        d.battery_percent = 78;
        d.voltage_mv = 4050;
        d.signal_percent = 98;
        d.is_low_battery = 0;
        d.is_estimated = 0;
        d.updated_ms = now;
    }

    /* 2. 无线键盘: Keychron Q1 Pro (后端内置 Keychron 2.4G, 充电中) */
    {
        octans_device_view_t &d = m.pool[1];
        d = {};
        strncpy(d.id, "keychron-q1pro-3434-d028", sizeof(d.id) - 1);
        wcsncpy(d.name, L"Keychron Q1 Pro", 63);
        wcsncpy(d.brand, L"Keychron", 31);
        d.vid = 0x3434;
        d.pid = 0xD028;
        d.kind = OCTANS_DEV_KEYBOARD;
        d.conn = OCTANS_CONN_DONGLE_24G;
        d.power_state = OCTANS_PWR_CHARGING;
        d.battery_percent = 92;
        d.voltage_mv = 4180;
        d.signal_percent = 95;
        d.is_low_battery = 0;
        d.is_estimated = 0;
        d.updated_ms = now;
    }

    /* 3. 无线耳机: HyperX Cloud III S (后端内置 HyperX 2.4G, 低电量告警 <=10%) */
    {
        octans_device_view_t &d = m.pool[2];
        d = {};
        strncpy(d.id, "hyperx-cloud3s-03f0-098d", sizeof(d.id) - 1);
        wcsncpy(d.name, L"HyperX Cloud III S", 63);
        wcsncpy(d.brand, L"HyperX", 31);
        d.vid = 0x03F0;
        d.pid = 0x098D;
        d.kind = OCTANS_DEV_HEADSET;
        d.conn = OCTANS_CONN_DONGLE_24G;
        d.power_state = OCTANS_PWR_DISCHARGING;
        d.battery_percent = 8;
        d.voltage_mv = 3450;
        d.signal_percent = 91;
        d.is_low_battery = 1;
        d.is_estimated = 0;
        d.updated_ms = now;
    }

    /* 4. 无线手柄: Xbox Elite 2 (后端内置 XInput/蓝牙, 中等电量 + 估算标识) */
    {
        octans_device_view_t &d = m.pool[3];
        d = {};
        strncpy(d.id, "xbox-elite2-045e-0b05", sizeof(d.id) - 1);
        wcsncpy(d.name, L"Xbox Elite 2 \u624b\u67c4", 63);
        wcsncpy(d.brand, L"Microsoft", 31);
        d.vid = 0x045E;
        d.pid = 0x0B05;
        d.kind = OCTANS_DEV_GAMEPAD;
        d.conn = OCTANS_CONN_BLUETOOTH;
        d.power_state = OCTANS_PWR_DISCHARGING;
        d.battery_percent = 28;
        d.voltage_mv = 3680;
        d.signal_percent = -1;
        d.is_low_battery = 0;
        d.is_estimated = 1;
        d.updated_ms = now;
    }

    /* 5. 真无线耳机: AirPods Pro 2 (Windows 系统蓝牙 DEVPKEY 通道, 已充满) */
    {
        octans_device_view_t &d = m.pool[4];
        d = {};
        strncpy(d.id, "bt-airpods-pro2", sizeof(d.id) - 1);
        wcsncpy(d.name, L"AirPods Pro 2", 63);
        wcsncpy(d.brand, L"Apple", 31);
        d.kind = OCTANS_DEV_EARBUDS;
        d.conn = OCTANS_CONN_BLUETOOTH;
        d.power_state = OCTANS_PWR_FULL;
        d.battery_percent = 100;
        d.voltage_mv = 0;
        d.signal_percent = -1;
        d.is_low_battery = 0;
        d.is_estimated = 0;
        d.battery_left = 90;
        d.battery_right = 85;
        d.battery_case = 70;
        d.battery_parts = 1;
        d.updated_ms = now - 15000ULL;
    }

    /* 6. 无线触控笔: Surface Slim Pen 2 (标准 HID 0x0D 通道, 休眠态) */
    {
        octans_device_view_t &d = m.pool[5];
        d = {};
        strncpy(d.id, "hid-surface-pen2", sizeof(d.id) - 1);
        wcsncpy(d.name, L"Surface Slim Pen 2", 63);
        wcsncpy(d.brand, L"Microsoft", 31);
        d.kind = OCTANS_DEV_STYLUS;
        d.conn = OCTANS_CONN_BLUETOOTH;
        d.power_state = OCTANS_PWR_SLEEPING;
        d.battery_percent = 46;
        d.voltage_mv = 0;
        d.signal_percent = -1;
        d.is_low_battery = 0;
        d.is_estimated = 0;
        d.updated_ms = now - 120000ULL;
    }

    /* 7. 蓝牙音箱: JBL Flip 6 (系统蓝牙通道, 离线态) */
    {
        octans_device_view_t &d = m.pool[6];
        d = {};
        strncpy(d.id, "bt-jbl-flip6", sizeof(d.id) - 1);
        wcsncpy(d.name, L"JBL Flip 6 \u97f3\u7bb1", 63);
        wcsncpy(d.brand, L"JBL", 31);
        d.kind = OCTANS_DEV_SPEAKER;
        d.conn = OCTANS_CONN_BLUETOOTH;
        d.power_state = OCTANS_PWR_OFFLINE;
        d.battery_percent = -1;
        d.voltage_mv = 0;
        d.signal_percent = -1;
        d.is_low_battery = 0;
        d.is_estimated = 0;
        d.updated_ms = now - 360000ULL;
    }
}

static void PushMockSnapshot() {
    octans_ui_on_devices_changed(g_mock.pool, g_mock.active_count);
}

static void MockRequestRefresh(void *ctx) {
    auto *m = static_cast<MockBackend *>(ctx);
    uint64_t now = GetTickCount64();
    for (size_t i = 0; i < 4; ++i) {
        m->pool[i].updated_ms = now;
    }
    PushMockSnapshot();
}

static int MockSetPinnedDevice(void *ctx, const char *device_id) {
    auto *m = static_cast<MockBackend *>(ctx);
    if (device_id) {
        strncpy(m->pinned_id, device_id, sizeof(m->pinned_id) - 1);
        m->pinned_id[sizeof(m->pinned_id) - 1] = '\0';
    } else {
        m->pinned_id[0] = '\0';
    }
    return 0;
}

static int MockSetDeviceAlias(void *ctx, const char *device_id, const wchar_t *alias) {
    auto *m = static_cast<MockBackend *>(ctx);
    if (!device_id || !alias) return -1;
    for (size_t i = 0; i < kMockPoolSize; ++i) {
        if (strcmp(m->pool[i].id, device_id) == 0) {
            wcsncpy(m->pool[i].name, alias, 63);
            m->pool[i].name[63] = L'\0';
            PushMockSnapshot();
            return 0;
        }
    }
    return -1;
}

static int MockSetAutostart(void *ctx, int enabled) {
    auto *m = static_cast<MockBackend *>(ctx);
    m->autostart = enabled ? 1 : 0;
    return 0;
}

static int MockGetAutostart(void *ctx) {
    auto *m = static_cast<MockBackend *>(ctx);
    return m->autostart;
}

static void MockRequestQuit(void *ctx) {
    (void)ctx;
    PostQuitMessage(0);
}

static DWORD WINAPI MockDiagnosticProc(LPVOID) {
    Sleep(1200);
    char *report = static_cast<char *>(malloc(24000));
    if (!report) return 0;
    int n = 0;
    n += snprintf(report + n, 24000 - n,
        "#OCTANS-DIAG v1 ifaces=18 vendor=6 bt=2 xinput=0 recognized=2 marked=3 ms=1180 trunc=0\n"
        "[meta]\napp=2.1.7 arch=x64 os=10.0.22631.4602 (Windows 11) locale=zh-CN mutex=ok\n"
        "hint kind=adapt brand=\"Logitech\" model=\"G Pro X\" conn=2.4G\n"
        "[recognized]\n"
        "#1 brand=\"Logitech\" name=\"G PRO X SUPERLIGHT 2\" vid=046D pid=C547 conn=2.4G batt=78 charging=0 est=0 age_s=12 family=unknown\n"
        "#2 brand=\"Keychron\" name=\"Q1 Pro\" vid=3434 pid=D028 conn=2.4G batt=92 charging=1 est=0 age_s=9 family=unknown\n"
        "[devices]\n"
        "A* usb=046D:C547 rev=0105 bus=USB ifaces=00,01,02,03 mfr=\"Logitech\" prod=\"USB Receiver\"\n"
        "B  usb=258A:0049 rev=0100 bus=USB ifaces=04,05 mfr=\"SINO WEALTH\" prod=\"USB Composite Device\"\n"
        "[hid]\n"
        "[00]* VID=04F3 PID=026E MI=01 UP=000A:0000 IN=0 OUT=0 FEAT=136 MFR=\"\" PROD=\"EWEADN X23 Pro\" dev=A t=0ms\n"
        "    FEAT cap: rid=0x05 up=0x000A u=0x0001..0x0001 bits=8 cnt=31 lmin=0 lmax=255\n"
        "    FEAT cap: rid=0x06 up=0x000A u=0x0001..0x0001 bits=8 cnt=31 lmin=0 lmax=255\n"
        "    FEAT cap: rid=0xBC up=0x000A u=0x0001..0x0001 bits=8 cnt=7 lmin=0 lmax=255\n"
        "    FEAT_ERR[0xBE] err=31\n"
        "[01]* VID=046D PID=C547 MI=02 UP=FF00:0001 IN=20 OUT=20 FEAT=0 MFR=\"Logitech\" PROD=\"USB Receiver\" dev=A t=11ms\n"
        "    FEAT_ERR[0x10] err=31\n"
        "    PASSIVE_IN (20B): 11 FF 00 00 4E 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00\n"
        "[02] VID=062A PID=38CF MI=01 UP=0001:0002 IN=7 OUT=0 FEAT=0 EXCL MFR=\"MosArt\" PROD=\"USB 2.4G Keyboard Mouse\" dev=B t=3ms\n"
        "    IN cap: rid=0x03 up=0x0001 u=0x0031..0x0031 bits=16 cnt=1 lmin=-32767 lmax=32767\n"
        "    IN cap: rid=0x03 up=0x0001 u=0x0030..0x0030 bits=16 cnt=1 lmin=-32767 lmax=32767\n"
        "    IN btn: rid=0x03 up=0x0009 u=0x0001..0x0005\n"
        "[03] VID=04F3 PID=026E MI=00 UP=0001:0002 IN=8 OUT=0 FEAT=0 EXCL MFR=\"\" PROD=\"EWEADN X23 Pro\" dev=A t=1ms\n"
        "    IN cap: rid=0x00 up=0x0001 u=0x0031..0x0031 bits=16 cnt=1 lmin=-32767 lmax=32767\n"
        "    IN btn: rid=0x00 up=0x0009 u=0x0001..0x0005\n"
        "[04] VID=062A PID=38CF MI=01 UP=000C:0001 IN=5 OUT=0 FEAT=0 MFR=\"MosArt\" PROD=\"USB 2.4G Keyboard Mouse\" dev=B t=2ms\n"
        "    IN btn: rid=0x01 up=0x000C u=0x0000..0x0380\n"
        "[05] VID=062A PID=38CF MI=01 UP=FF41:FF41 IN=29 OUT=4 FEAT=0 MFR=\"MosArt\" PROD=\"USB 2.4G Keyboard Mouse\" dev=B t=4ms\n"
        "    IN cap: rid=0x05 up=0xFF41 u=0x0000..0x0000 bits=8 cnt=28 lmin=0 lmax=255\n"
        "    OUT cap: rid=0x05 up=0xFF41 u=0x0000..0x0000 bits=8 cnt=3 lmin=0 lmax=255\n");
    for (int i = 6; i < 18; ++i) {
        n += snprintf(report + n, 24000 - n,
            "[%02d] VID=5E2A PID=71B4 MI=-1 UP=0001:0006 IN=9 OUT=0 FEAT=0 EXCL MFR=\"Microsoft\" PROD=\"HID VHF Driver\" dev=%c t=%dms\n"
            "    IN btn: rid=0x01 up=0x0007 u=0x00E0..0x00E7\n"
            "    IN btn: rid=0x01 up=0x0007 u=0x0000..0x00DD\n",
            i, (i % 2) ? 'B' : 'A', 2 + i);
        if (n > 22000) break;
    }
    n += snprintf(report + n, 24000 - n,
        "[bluetooth]\nname=\"Xbox Wireless Controller\" batt=28 ble=1 connected=1\n"
        "[xinput]\nslot0 connected=1 batt=28 wired=0\n"
        "[rules]\nuser_rules=0 loaded=0 portable=0\n[end]\n");
    if (n > 23999) n = 23999;
    report[n] = '\0';
    octans_ui_on_diagnostics_ready(0, report, static_cast<size_t>(n));
    free(report);
    return 0;
}

static int MockRequestDiagnostics(void *ctx, const octans_diag_request_t *req) {
    (void)ctx;
    if (req->kind == OCTANS_DIAG_AGENT_PROBE) {
        const char sample[] = OCTANS_AGENT_PROBE_HEADER " | Demo\r\nHID=1 BT=0 XInput=0\r\nOctans HID Probe: 1 interface(s) enumerated\n[00] VID=062A PID=38CF MI=01 UP=FF41:FF41 IN=29 OUT=4 FEAT=0\n\nOctans Bluetooth Probe: 0 device(s) with DEVPKEY_Bluetooth_Battery\n";
        octans_ui_on_diagnostics_ready(0, sample, sizeof(sample) - 1);
        return 0;
    }
    HANDLE h = CreateThread(nullptr, 0, MockDiagnosticProc, nullptr, 0, nullptr);
    if (h) CloseHandle(h);
    return h ? 0 : -1;
}

static void DemoSimulateDrainCharge() {
    g_mock.sim_phase = !g_mock.sim_phase;
    uint64_t now = GetTickCount64();
    if (g_mock.sim_phase) {
        g_mock.pool[0].battery_percent = 41;
        g_mock.pool[0].voltage_mv = 3780;
        g_mock.pool[0].is_low_battery = 0;

        g_mock.pool[1].battery_percent = 100;
        g_mock.pool[1].power_state = OCTANS_PWR_FULL;
        g_mock.pool[1].voltage_mv = 4200;

        g_mock.pool[2].battery_percent = 9;
        g_mock.pool[2].voltage_mv = 3460;
        g_mock.pool[2].is_low_battery = 1;

        g_mock.pool[3].battery_percent = 18;
        g_mock.pool[3].voltage_mv = 3600;
        g_mock.pool[3].is_low_battery = 0;
    } else {
        g_mock.pool[0].battery_percent = 78;
        g_mock.pool[0].voltage_mv = 4050;
        g_mock.pool[0].is_low_battery = 0;

        g_mock.pool[1].battery_percent = 92;
        g_mock.pool[1].power_state = OCTANS_PWR_CHARGING;
        g_mock.pool[1].voltage_mv = 4180;

        g_mock.pool[2].battery_percent = 8;
        g_mock.pool[2].voltage_mv = 3450;
        g_mock.pool[2].is_low_battery = 1;

        g_mock.pool[3].battery_percent = 28;
        g_mock.pool[3].voltage_mv = 3680;
        g_mock.pool[3].is_low_battery = 0;
    }
    for (size_t i = 0; i < 4; ++i) g_mock.pool[i].updated_ms = now;
    PushMockSnapshot();
}

static void DemoToggleCharging() {
    auto &kb = g_mock.pool[1];
    if (kb.power_state == OCTANS_PWR_CHARGING) {
        kb.power_state = OCTANS_PWR_DISCHARGING;
    } else {
        kb.power_state = OCTANS_PWR_CHARGING;
    }
    kb.updated_ms = GetTickCount64();
    PushMockSnapshot();
}

static void DemoToggleTheme() {
    g_mock.is_dark = !g_mock.is_dark;
    octans_ui_on_theme_changed(g_mock.is_dark ? 1 : 0);
}

static void DemoCycleCount() {
    if (g_mock.active_count == 1) g_mock.active_count = 2;
    else if (g_mock.active_count == 2) g_mock.active_count = 3;
    else if (g_mock.active_count == 3) g_mock.active_count = 4;
    else if (g_mock.active_count == 4) g_mock.active_count = 7;
    else if (g_mock.active_count == 7) g_mock.active_count = 0;
    else g_mock.active_count = 1;
    PushMockSnapshot();
}

static void DemoStepCount(int delta) {
    if (delta > 0 && g_mock.active_count < kMockPoolSize) {
        ++g_mock.active_count;
        PushMockSnapshot();
    } else if (delta < 0 && g_mock.active_count > 0) {
        --g_mock.active_count;
        PushMockSnapshot();
    }
}

static void DemoOnAction(int action_id, void *ctx) {
    (void)ctx;
    switch (action_id) {
        case 1: DemoSimulateDrainCharge(); break;
        case 2: DemoToggleCharging();      break;
        case 3: DemoToggleTheme();         break;
        case 4: DemoCycleCount();          break;
        default: break;
    }
}

static bool DemoHandleKey(WPARAM vk, void *ctx) {
    (void)ctx;
    if (vk == 'D') { DemoSimulateDrainCharge(); return true; }
    if (vk == 'T') { DemoToggleTheme();         return true; }
    if (vk == 'C') { DemoCycleCount();          return true; }
    if (vk == VK_OEM_PLUS || vk == VK_ADD)      { DemoStepCount(+1); return true; }
    if (vk == VK_OEM_MINUS || vk == VK_SUBTRACT){ DemoStepCount(-1); return true; }
    if (vk == 'R') { ActionTriggerRefresh();    return true; }
    if (vk == 'S') {
        int next_i = (static_cast<int>(GetState().tray_style) + 1) % 4;
        ActionToggleTrayStyle(static_cast<TrayStyle>(next_i));
        return true;
    }
    return false;
}

static int ParseSmokeMs(const wchar_t *cmdline) {
    if (!cmdline) return 0;
    const wchar_t *p = wcsstr(cmdline, L"--smoke");
    if (!p) return 0;
    p += 7;
    while (*p == L' ') ++p;
    int ms = _wtoi(p);
    return (ms > 0) ? ms : 1200;
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR lpCmdLine, int) {
    EnablePerMonitorDpiV2();
    FillMockDevices(g_mock);
    g_mock.is_dark = DetectSystemDarkMode();

    octans_backend_ops_t ops = {};
    ops.request_refresh   = MockRequestRefresh;
    ops.set_pinned_device = MockSetPinnedDevice;
    ops.set_device_alias  = MockSetDeviceAlias;
    ops.set_autostart     = MockSetAutostart;
    ops.get_autostart     = MockGetAutostart;
    ops.request_quit      = MockRequestQuit;
    ops.request_diagnostics = MockRequestDiagnostics;

    bool open_feedback = wcsstr(lpCmdLine, L"--feedback") != nullptr;
    bool open_settings = wcsstr(lpCmdLine, L"--settings") != nullptr;
    bool dry_run = wcsstr(lpCmdLine, L"--fb-dry-run") != nullptr;
    FeedbackSetDryRun(dry_run);
    /* Visual-preview presets: --fb-state=0|1|2 (adapt/bug/idea) pre-fills the
     * draft so the window opens in that finished state; --fb-diag also marks
     * the diagnostic run as successful with a fake report. */
    int fb_state = -1;
    if (const wchar_t *p = wcsstr(lpCmdLine, L"--fb-state=")) {
        fb_state = _wtoi(p + 11);
        if (fb_state < 0 || fb_state > 2) fb_state = -1;
    }
    bool fb_diag = wcsstr(lpCmdLine, L"--fb-diag") != nullptr;
    bool fb_sheet = wcsstr(lpCmdLine, L"--fb-sheet") != nullptr;
    if (fb_state >= 0) {
        octans_ui::FeedbackSeedDraftForDemo(fb_state, 0, 0);
    }

    if (octans_ui_init(&ops, &g_mock) != 0) {
        return 1;
    }

    DemoMenuHooks hooks = {};
    hooks.on_action  = DemoOnAction;
    hooks.handle_key = DemoHandleKey;
    hooks.user_ctx   = &g_mock;
    ActionSetDemoHooks(&hooks);
    if (wcsstr(lpCmdLine, L"--dark")) {
        octans_ui_on_theme_changed(1);
    }

    PushMockSnapshot();

    /* Immediately display the floating panel near the tray icon for instant visual preview. */
    POINT anchor = TrayGetAnchorPoint();
    if (anchor.x == 0 && anchor.y == 0) {
        anchor.x = GetSystemMetrics(SM_CXSCREEN) - 120;
        anchor.y = GetSystemMetrics(SM_CYSCREEN) - 48;
    }
    if (open_settings) {
        ShowSettingsDialog(nullptr);
        ShowPendingSettingsPage();
    } else if (open_feedback || fb_state >= 0) {
        ShowFeedbackWindow(nullptr);
        if (fb_state >= 0 && fb_diag) {
            octans_ui::FeedbackSeedDraftForDemo(fb_state, 1, fb_sheet ? 1 : 0);
        }
    } else {
        octans_ui_show_panel(anchor.x, anchor.y);
    }

    int smoke_ms = ParseSmokeMs(lpCmdLine);
    UINT_PTR smoke_timer = 0;
    if (smoke_ms > 0) {
        smoke_timer = SetTimer(nullptr, 0, static_cast<UINT>(smoke_ms), nullptr);
    }

    MSG msg = {};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (smoke_timer != 0 && msg.message == WM_TIMER && msg.hwnd == nullptr && msg.wParam == smoke_timer) {
            KillTimer(nullptr, smoke_timer);
            octans_ui_hide_panel();
            PostQuitMessage(0);
            continue;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    octans_ui_shutdown();
    return 0;
}
