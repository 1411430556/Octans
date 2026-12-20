#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif

#include <windows.h>
#include <dbt.h>
#include <hidsdi.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "octans_core.h"
#include "octans_ui_api.h"
#include "capture.h"
#include "../engine/diag.h"
#include "../engine/keyboard_activity.h"
#include "../core/hid_dev.h"
#include "../engine/poll_schedule.h"

#define TIMER_HOTPLUG_DEBOUNCE 1
#define TIMER_RESUME_DEBOUNCE  2
#define TIMER_SMOKE_EXIT       3

enum { RESCAN_BACKGROUND = 1, RESCAN_MANUAL = 2, RESCAN_UI = 4, RESCAN_HOTPLUG = 8 };

typedef struct pending_alias_cmd {
    char id[64];
    wchar_t alias[64];
} pending_alias_cmd_t;

typedef struct octans_app {
    octans_engine_t *eng;
    octans_backend_ops_t backend_ops;

    HWND ctrl_hwnd;
    HDEVNOTIFY dev_notify;
    UINT msg_show_panel;
    UINT msg_diagnostics;
    HANDLE capture;
    UINT msg_reload_rules;

    HANDLE wake_event;
    HANDLE worker_thread;
    HANDLE suspend_event;
    SRWLOCK power_lock;
    int resume_ready;
    ULONGLONG resume_due; /* control window only */
    octans_poll_schedule_t poll_sched;
    volatile LONG quit_flag;
    volatile LONG rescan_requests;
    volatile LONG want_reload_rules;

    SRWLOCK cmd_lock;
    int has_pending_pin;
    char pending_pin[64];
    pending_alias_cmd_t pending_aliases[4];
    size_t pending_alias_count;

    int has_pending_diag;
    octans_diag_request_t pending_diag;
    volatile LONG diag_running;

    int silent_mode;
    int smoke_ms;
} octans_app_t;

static octans_app_t g_app;

static void enable_per_monitor_dpi_v2(void) {
    typedef BOOL(WINAPI *set_dpi_ctx_fn)(HANDLE);
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (user32) {
        set_dpi_ctx_fn fn = (set_dpi_ctx_fn)GetProcAddress(user32, "SetProcessDpiAwarenessContext");
        if (fn) {
            fn((HANDLE)(intptr_t)-4);
        }
    }
}

static void disable_window_ime_c(HWND hwnd) {
    if (!hwnd) return;
    typedef HANDLE(WINAPI *imm_assoc_fn)(HWND, HANDLE);
    HMODULE imm32 = GetModuleHandleW(L"imm32.dll");
    if (!imm32) imm32 = LoadLibraryW(L"imm32.dll");
    if (imm32) {
        imm_assoc_fn fn = (imm_assoc_fn)GetProcAddress(imm32, "ImmAssociateContext");
        if (fn) fn(hwnd, NULL);
    }
}

static int has_arg_flag(const wchar_t *cmdline, const wchar_t *flag) {
    if (!cmdline || !flag) return 0;
    const wchar_t *p = wcsstr(cmdline, flag);
    if (!p) return 0;
    size_t flen = wcslen(flag);
    wchar_t before = (p == cmdline) ? L' ' : p[-1];
    wchar_t after = p[flen];
    return ((before == L' ' || before == L'\t' || before == L'"') &&
            (after == L'\0' || after == L' ' || after == L'\t'));
}

static int parse_smoke_ms(const wchar_t *cmdline) {
    if (!cmdline) return 0;
    const wchar_t *p = wcsstr(cmdline, L"--smoke");
    if (!p) return 0;
    p += 7;
    while (*p == L' ' || *p == L'\t') ++p;
    int ms = _wtoi(p);
    return (ms > 0) ? ms : 1500;
}

static void get_config_ini_path(wchar_t dir_out[MAX_PATH], wchar_t ini_out[MAX_PATH]) {
    wchar_t appdata[MAX_PATH];
    DWORD n = GetEnvironmentVariableW(L"APPDATA", appdata, MAX_PATH);
    if (n > 0 && n < MAX_PATH - 32) {
        _snwprintf(dir_out, MAX_PATH - 1, L"%ls\\Octans", appdata);
        dir_out[MAX_PATH - 1] = L'\0';
        _snwprintf(ini_out, MAX_PATH - 1, L"%ls\\Octans\\config.ini", appdata);
        ini_out[MAX_PATH - 1] = L'\0';
    } else {
        dir_out[0] = L'\0';
        wcscpy(ini_out, L"octans.ini");
    }
}

static uint32_t get_configured_poll_interval_ms(void) {
    wchar_t dir[MAX_PATH] = {};
    wchar_t ini[MAX_PATH] = {};
    get_config_ini_path(dir, ini);
    int seconds = (int)GetPrivateProfileIntW(L"General", L"PollIntervalSeconds", 15, ini);
    if (seconds < 15) seconds = 15;
    if (seconds > 300) seconds = 300;
    return octans_normalize_poll_interval_ms((uint32_t)seconds * 1000u);
}

/* Installer entry points share the same per-user task and Run fallback. */
extern int octans_refresh_autostart(int first);
extern int octans_autostart_status(void);

static void init_default_autostart(octans_app_t *app) {
    if (!app || app->smoke_ms > 0) return;

    wchar_t dir[MAX_PATH];
    wchar_t ini[MAX_PATH];
    get_config_ini_path(dir, ini);

    UINT inited = GetPrivateProfileIntW(L"General", L"AutostartInitialized", 0, ini);
    if (octans_refresh_autostart(!inited) == 0 && !inited) {
        if (dir[0]) CreateDirectoryW(dir, NULL);
        WritePrivateProfileStringW(L"General", L"AutostartInitialized", L"1", ini);
    }
}

/* Non-blocking UI -> Backend callbacks (safe on Win32 UI thread). */
static void request_rescan(octans_app_t *app, LONG reason) {
    if (!app) return;
    if (reason == RESCAN_MANUAL) octans_engine_invalidate_scan(app->eng);
    InterlockedOr(&app->rescan_requests, reason);
    if (app->wake_event) SetEvent(app->wake_event);
}

static void ui_op_request_refresh(void *ctx) {
    request_rescan((octans_app_t *)ctx, RESCAN_MANUAL);
}

static void ui_op_request_background_refresh(void *ctx) {
    request_rescan((octans_app_t *)ctx, RESCAN_UI);
}

static int ui_op_set_pinned_device(void *ctx, const char *device_id) {
    octans_app_t *app = (octans_app_t *)ctx;
    if (!app) return -1;
    AcquireSRWLockExclusive(&app->cmd_lock);
    if (device_id && device_id[0]) {
        strncpy(app->pending_pin, device_id, sizeof(app->pending_pin) - 1);
        app->pending_pin[sizeof(app->pending_pin) - 1] = '\0';
    } else {
        app->pending_pin[0] = '\0';
    }
    app->has_pending_pin = 1;
    ReleaseSRWLockExclusive(&app->cmd_lock);
    if (app->wake_event) SetEvent(app->wake_event);
    return 0;
}

static int ui_op_set_device_alias(void *ctx, const char *device_id, const wchar_t *alias) {
    octans_app_t *app = (octans_app_t *)ctx;
    if (!app || !device_id || !device_id[0]) return -1;

    AcquireSRWLockExclusive(&app->cmd_lock);
    size_t idx = app->pending_alias_count;
    for (size_t i = 0; i < app->pending_alias_count && i < 4; ++i) {
        if (strcmp(app->pending_aliases[i].id, device_id) == 0) {
            idx = i;
            break;
        }
    }
    if (idx == app->pending_alias_count) {
        if (app->pending_alias_count < 4) {
            idx = app->pending_alias_count++;
        } else {
            idx = 0;
        }
        strncpy(app->pending_aliases[idx].id, device_id, sizeof(app->pending_aliases[idx].id) - 1);
        app->pending_aliases[idx].id[sizeof(app->pending_aliases[idx].id) - 1] = '\0';
    }
    if (alias) {
        wcsncpy(app->pending_aliases[idx].alias, alias, 63);
        app->pending_aliases[idx].alias[63] = L'\0';
    } else {
        app->pending_aliases[idx].alias[0] = L'\0';
    }
    ReleaseSRWLockExclusive(&app->cmd_lock);

    if (app->wake_event) SetEvent(app->wake_event);
    return 0;
}

static int ui_op_set_autostart(void *ctx, int enabled) {
    octans_app_t *app = (octans_app_t *)ctx;
    if (!app || !app->backend_ops.set_autostart) return -1;
    return app->backend_ops.set_autostart(app->eng, enabled);
}

static int ui_op_get_autostart(void *ctx) {
    octans_app_t *app = (octans_app_t *)ctx;
    if (!app || !app->backend_ops.get_autostart) return 0;
    return app->backend_ops.get_autostart(app->eng);
}

static int ui_op_request_diagnostics(void *ctx, const octans_diag_request_t *req) {
    octans_app_t *app = (octans_app_t *)ctx;
    if (!app || !req) return -1;
    if (req->kind == OCTANS_DIAG_CAPTURE) {
        if (req->struct_size != sizeof(octans_capture_t)) return -1;
        if (app->capture) {
            if (WaitForSingleObject(app->capture, 0) != WAIT_OBJECT_0) return -1;
            CloseHandle(app->capture);
            app->capture = NULL;
        }
        octans_capture_t *job = (octans_capture_t *)req;
        InterlockedIncrement(&job->refs);
        job->thread = CreateThread(NULL, 0, octans_capture_run, job, 0, NULL);
        if (!job->thread) { octans_capture_release(job); return -1; }
        DuplicateHandle(GetCurrentProcess(), job->thread, GetCurrentProcess(), &app->capture,
                        SYNCHRONIZE, FALSE, 0);
        return 0;
    }
    AcquireSRWLockExclusive(&app->cmd_lock);
    if (app->has_pending_diag || InterlockedCompareExchange(&app->diag_running, 0, 0) != 0) {
        ReleaseSRWLockExclusive(&app->cmd_lock);
        return -1;
    }
    size_t copy = req->struct_size ? req->struct_size : sizeof(*req);
    if (copy > sizeof(app->pending_diag)) copy = sizeof(app->pending_diag);
    memset(&app->pending_diag, 0, sizeof(app->pending_diag));
    memcpy(&app->pending_diag, req, copy);
    app->pending_diag.brand_hint[ARRAYSIZE(app->pending_diag.brand_hint) - 1] = L'\0';
    app->pending_diag.model_hint[ARRAYSIZE(app->pending_diag.model_hint) - 1] = L'\0';
    app->has_pending_diag = 1;
    ReleaseSRWLockExclusive(&app->cmd_lock);
    if (app->wake_event) SetEvent(app->wake_event);
    return 0;
}

static void ui_op_request_quit(void *ctx) {
    octans_app_t *app = (octans_app_t *)ctx;
    if (app) {
        InterlockedExchange(&app->quit_flag, 1);
        if (app->wake_event) SetEvent(app->wake_event);
    }
    PostQuitMessage(0);
}

static void flush_pending_commands_on_worker(octans_app_t *app) {
    int do_pin = 0;
    char pin_id[64] = {0};
    pending_alias_cmd_t aliases[4];
    size_t alias_n = 0;

    AcquireSRWLockExclusive(&app->cmd_lock);
    if (app->has_pending_pin) {
        do_pin = 1;
        strncpy(pin_id, app->pending_pin, sizeof(pin_id) - 1);
        app->has_pending_pin = 0;
    }
    if (app->pending_alias_count > 0) {
        alias_n = app->pending_alias_count;
        memcpy(aliases, app->pending_aliases, alias_n * sizeof(pending_alias_cmd_t));
        app->pending_alias_count = 0;
    }
    ReleaseSRWLockExclusive(&app->cmd_lock);

    if (do_pin && app->backend_ops.set_pinned_device) {
        app->backend_ops.set_pinned_device(app->eng, pin_id);
    }
    for (size_t i = 0; i < alias_n; ++i) {
        if (app->backend_ops.set_device_alias) {
            app->backend_ops.set_device_alias(app->eng, aliases[i].id, aliases[i].alias);
        }
    }
    if (alias_n > 0) {
        octans_device_view_t views[OCTANS_MAX_DEVICES];
        size_t vn = octans_engine_get_devices(app->eng, views, OCTANS_MAX_DEVICES);
        octans_ui_on_devices_changed(views, vn);
    }
}

static void run_pending_diagnostics(octans_app_t *app) {
    if (!app || !app->eng) return;
    octans_diag_request_t req;
    int has = 0;

    AcquireSRWLockExclusive(&app->cmd_lock);
    if (app->has_pending_diag) {
        req = app->pending_diag;
        app->has_pending_diag = 0;
        has = 1;
        InterlockedExchange(&app->diag_running, 1);
    }
    ReleaseSRWLockExclusive(&app->cmd_lock);
    if (!has) return;

    size_t cap = OCTANS_AGENT_REPORT_CAP;
    char *buf = (char *)HeapAlloc(GetProcessHeap(), 0, cap);
    int rc = -1;
    if (buf) {
        octans_diag_opts_t opts;
        memset(&opts, 0, sizeof(opts));
        opts.brand_hint = req.brand_hint;
        opts.model_hint = req.model_hint;
        opts.conn_hint = req.conn_hint;
        opts.kind = req.kind;
        opts.ble_listen_ms = (req.conn_hint == 2) ? 3000 : 0;
        rc = octans_engine_collect_diagnostics(app->eng, &opts, buf, cap);
    }

    /* The UI can submit a deferred retry as soon as this result arrives. */
    InterlockedExchange(&app->diag_running, 0);
    octans_ui_on_diagnostics_ready(rc >= 0 ? 0 : -1, rc >= 0 ? buf : "", rc >= 0 ? (size_t)rc : 0);
    if (buf) HeapFree(GetProcessHeap(), 0, buf);
}

/* The control window signals only. The worker owns persistent handles and
 * drains cancelled OVERLAPPED operations before it releases them. */
static int wait_for_resume(octans_app_t *app) {
    octans_engine_drop_listeners(app->eng);
    for (;;) {
        if (InterlockedCompareExchange(&app->quit_flag, 0, 0)) return 0;
        AcquireSRWLockExclusive(&app->power_lock);
        int ready = app->resume_ready;
        if (ready) {
            app->resume_ready = 0;
            ResetEvent(app->suspend_event);
        }
        ReleaseSRWLockExclusive(&app->power_lock);
        if (ready) {
            /* A RACE capture can require a final restore command. Only do
             * that after resume, before re-enumerating its receiver. */
            octans_engine_stop_barracuda(app->eng);
            InterlockedOr(&app->rescan_requests, RESCAN_BACKGROUND);
            return 1;
        }
        WaitForSingleObject(app->wake_event, INFINITE);
    }
}

static DWORD WINAPI backend_worker_proc(LPVOID param) {
    octans_app_t *app = (octans_app_t *)param;
    if (!app || !app->eng) return 0;

    /* Start discovery immediately so ready devices appear without artificial boot lag.
     * If a cold logon scan comes up empty (USB HID/BT still enumerating), retry with
     * short interruptible backoffs instead of blocking the first scan or waiting for
     * a long configured PollIntervalSeconds. */
    if (InterlockedCompareExchange(&app->quit_flag, 0, 0)) return 0;

    octans_engine_reload_intervals(app->eng, GetTickCount64());
    if (!octans_hid_paused()) octans_engine_poll_background(app->eng, 1);

    /* Share the normal command loop: wake_event is auto-reset and must
     * never be consumed by a second waiter that only handles rescans. */
    static const DWORD delays[] = {1500u, 3500u, 6000u};
    size_t retry_index = 0;
    uint64_t retry_at = 0;
    if (!app->smoke_ms && !octans_hid_paused())
        retry_at = GetTickCount64() + (app->silent_mode ? delays[0] : 1200u);

    octans_poll_schedule_init(&app->poll_sched, GetTickCount64(), app->poll_sched.interval_ms);
    app->poll_sched.next_poll_ms = octans_engine_next_poll(app->eng, app->poll_sched.next_poll_ms);
    while (!InterlockedCompareExchange(&app->quit_flag, 0, 0)) {
        const uint64_t now_ms = GetTickCount64();
        DWORD normal_wait_ms = octans_poll_schedule_wait_ms(&app->poll_sched, now_ms);
        if (retry_at && retry_at < app->poll_sched.next_poll_ms)
            normal_wait_ms = retry_at <= now_ms ? 0 : (DWORD)(retry_at - now_ms);
        const DWORD wait_ms = octans_engine_barracuda_wait(app->eng, normal_wait_ms);
        const DWORD wait_rc = octans_hid_paused() ? WAIT_OBJECT_0 : WaitForSingleObject(app->wake_event, wait_ms);
        if (octans_hid_paused()) {
            retry_at = 0;
            if (!wait_for_resume(app)) break;
        }
        if (InterlockedCompareExchange(&app->quit_flag, 0, 0)) {
            break;
        }

        flush_pending_commands_on_worker(app);
        if (octans_hid_paused()) continue;
        run_pending_diagnostics(app);
        if (octans_hid_paused()) continue;
        int reload = (int)InterlockedExchange(&app->want_reload_rules, 0);
        if (reload) {
            octans_engine_reload_rules(app->eng);
        }
        LONG requests = InterlockedExchange(&app->rescan_requests, 0);
        if (requests || GetTickCount64() >= app->poll_sched.next_poll_ms) {
            uint32_t interval_ms = get_configured_poll_interval_ms();
            uint64_t changed_at = GetTickCount64();
            if ((requests || reload) && octans_engine_reload_intervals(app->eng, changed_at)) {
                app->poll_sched.next_poll_ms = octans_engine_next_poll(app->eng, changed_at + interval_ms);
                requests &= ~RESCAN_UI;
            }
            if (octans_poll_schedule_set_interval(&app->poll_sched, changed_at, interval_ms)) {
                octans_engine_set_poll_interval_ms(app->eng, interval_ms);
                app->poll_sched.next_poll_ms = octans_engine_next_poll(app->eng, changed_at + interval_ms);
                /* Saving the interval wakes this thread to reschedule only.
                 * Never consume a simultaneous hotplug or manual request. */
                requests &= ~RESCAN_UI;
            }
        }
        int recheck = retry_at && GetTickCount64() >= retry_at;
        int due = GetTickCount64() >= app->poll_sched.next_poll_ms;
        if (due || requests || reload || recheck) {
            int rc;
            if (requests & RESCAN_MANUAL) rc = octans_engine_poll(app->eng, 1);
            else if (reload || (requests & (RESCAN_UI | RESCAN_BACKGROUND)))
                rc = octans_engine_poll_background(app->eng, 1);
            else if (requests & RESCAN_HOTPLUG) rc = octans_engine_discover(app->eng, 0);
            else if (due) rc = octans_engine_poll_background(app->eng, 0);
            else if (octans_engine_get_devices(app->eng, NULL, 0))
                rc = octans_engine_discover(app->eng, 1);
            else rc = octans_engine_poll_background(app->eng, 1);

            if (recheck) {
                retry_at = 0;
                if (app->silent_mode && !octans_hid_paused() && ++retry_index < ARRAYSIZE(delays))
                    retry_at = GetTickCount64() + delays[retry_index];
            }
            octans_poll_schedule_mark_polled(&app->poll_sched, GetTickCount64());
            /* Never spin on an expired device deadline after a timeout or suspend. */
            if (rc == OCTANS_OK)
                app->poll_sched.next_poll_ms = octans_engine_next_poll(app->eng, app->poll_sched.next_poll_ms);
        } else if (wait_rc == WAIT_TIMEOUT) {
            octans_engine_service_barracuda(app->eng);
        }
    }
    octans_engine_drop_listeners(app->eng);
    octans_engine_stop_barracuda(app->eng);
    return 0;
}

static LRESULT CALLBACK app_ctrl_wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (g_app.msg_diagnostics && msg == g_app.msg_diagnostics) {
        octans_ui_on_diagnostics_ready(OCTANS_DIAG_SHOW, "", 0);
        return 1;
    }
    if (g_app.msg_show_panel != 0 && msg == g_app.msg_show_panel) {
        octans_ui_show_panel(-1, -1);
        return 0;
    }
    if (g_app.msg_reload_rules != 0 && msg == g_app.msg_reload_rules) {
        InterlockedExchange(&g_app.want_reload_rules, 1);
        request_rescan(&g_app, RESCAN_BACKGROUND);
        return 0;
    }

    switch (msg) {
        case WM_INPUT:
            octans_kbd_activity_input((HRAWINPUT)lp);
            break; /* DefWindowProc handles foreground raw-input cleanup. */
        case WM_INPUT_DEVICE_CHANGE:
            octans_kbd_activity_forget_handle();
            return 0;
        case WM_DEVICECHANGE:
            octans_kbd_activity_forget_handle();
            if (octans_hid_paused()) return TRUE;
            if (wp == DBT_DEVICEARRIVAL ||
                wp == DBT_DEVICEREMOVECOMPLETE ||
                wp == DBT_DEVNODES_CHANGED) {
                if (wp != DBT_DEVNODES_CHANGED) octans_engine_invalidate_scan(g_app.eng);
                if (wp == DBT_DEVICEARRIVAL && lp) {
                    const DEV_BROADCAST_DEVICEINTERFACE_W *db = (const DEV_BROADCAST_DEVICEINTERFACE_W *)lp;
                    size_t offset = offsetof(DEV_BROADCAST_DEVICEINTERFACE_W, dbcc_name);
                    if (db->dbcc_devicetype == DBT_DEVTYP_DEVICEINTERFACE && db->dbcc_size > offset &&
                        wmemchr(db->dbcc_name, 0, (db->dbcc_size - offset) / sizeof(wchar_t)))
                        octans_engine_note_arrival(g_app.eng, db->dbcc_name);
                }
                if (!SetTimer(hwnd, TIMER_HOTPLUG_DEBOUNCE, 600u, NULL))
                    request_rescan(&g_app, RESCAN_HOTPLUG);
            }
            return TRUE;

        case WM_POWERBROADCAST:
            if (wp == PBT_APMSUSPEND && g_app.suspend_event) {
                KillTimer(hwnd, TIMER_HOTPLUG_DEBOUNCE);
                KillTimer(hwnd, TIMER_RESUME_DEBOUNCE);
                g_app.resume_due = 0;
                AcquireSRWLockExclusive(&g_app.power_lock);
                g_app.resume_ready = 0;
                SetEvent(g_app.suspend_event);
                ReleaseSRWLockExclusive(&g_app.power_lock);
                SetEvent(g_app.wake_event);
            } else if (wp == PBT_APMRESUMEAUTOMATIC || wp == PBT_APMRESUMESUSPEND) {
                if (g_app.resume_due || (g_app.suspend_event && !octans_hid_paused())) return TRUE;
                KillTimer(hwnd, TIMER_HOTPLUG_DEBOUNCE);
                g_app.resume_due = GetTickCount64() + 1500u;
                if (!SetTimer(hwnd, TIMER_RESUME_DEBOUNCE, 1500u, NULL)) {
                    g_app.resume_due = 1;
                    SendMessageW(hwnd, WM_TIMER, TIMER_RESUME_DEBOUNCE, 0);
                }
            }
            return TRUE;

        case WM_TIMER:
            if (wp == TIMER_RESUME_DEBOUNCE) {
                if (!g_app.resume_due || GetTickCount64() < g_app.resume_due) return 0;
                KillTimer(hwnd, wp);
                g_app.resume_due = 0;
                AcquireSRWLockExclusive(&g_app.power_lock);
                int paused = octans_hid_paused();
                if (paused) g_app.resume_ready = 1;
                ReleaseSRWLockExclusive(&g_app.power_lock);
                /* The worker schedules the scan when it resets the stop event. */
                if (paused) SetEvent(g_app.wake_event);
                else request_rescan(&g_app, RESCAN_BACKGROUND);
                return 0;
            }
            if (wp == TIMER_HOTPLUG_DEBOUNCE) {
                KillTimer(hwnd, wp);
                if (!octans_hid_paused() && !g_app.resume_due)
                    request_rescan(&g_app, RESCAN_HOTPLUG);
                return 0;
            }
            if (wp == TIMER_SMOKE_EXIT) {
                KillTimer(hwnd, TIMER_SMOKE_EXIT);
                octans_ui_hide_panel();
                ui_op_request_quit(&g_app);
                return 0;
            }
            break;

        case WM_CLOSE:
            ui_op_request_quit(&g_app);
            return 0;

        case WM_QUERYENDSESSION:
            return TRUE;

        case WM_ENDSESSION:
            if (wp != 0) {
                ui_op_request_quit(&g_app);
            }
            return 0;

        default:
            break;
    }

    return DefWindowProcW(hwnd, msg, wp, lp);
}

int WINAPI wWinMain(HINSTANCE hinst, HINSTANCE prev, PWSTR cmdline, int show) {
    (void)prev;
    (void)show;

    /* Run before single-instance handling, with no UI, config writes or HID scan. */
    if (cmdline && !wcscmp(cmdline, L"--startup-state")) {
        int state = octans_autostart_status();
        return state < 0 ? 12 : 10 + state;
    }
    if (cmdline && (!wcscmp(cmdline, L"--startup-enable") || !wcscmp(cmdline, L"--startup-disable"))) {
        octans_backend_ops_t ops = {0};
        octans_engine_bind_ui(NULL, &ops);
        return ops.set_autostart(NULL, !wcscmp(cmdline, L"--startup-enable")) == 0 ? 0 : 1;
    }

    enable_per_monitor_dpi_v2();

    memset(&g_app, 0, sizeof(g_app));
    InitializeSRWLock(&g_app.cmd_lock);
    g_app.silent_mode = has_arg_flag(cmdline, L"--silent") ||
                        has_arg_flag(cmdline, L"--autostart");
    g_app.smoke_ms = parse_smoke_ms(cmdline);
    g_app.msg_show_panel = RegisterWindowMessageW(L"OctansShowPanelMsg");
    g_app.msg_diagnostics = RegisterWindowMessageW(L"OctansDiagnosticsV2");
    g_app.msg_reload_rules = RegisterWindowMessageW(L"OctansReloadRulesMsg");

    if (has_arg_flag(cmdline, L"--diagnostics")) {
        HWND existing = FindWindowW(L"OctansAppCtrlWnd", NULL);
        DWORD_PTR shown = 0;
        if (existing && g_app.msg_diagnostics) {
            DWORD pid = 0;
            GetWindowThreadProcessId(existing, &pid);
            AllowSetForegroundWindow(pid);
            if (SendMessageTimeoutW(existing, g_app.msg_diagnostics, 0, 0, SMTO_ABORTIFHUNG,
                                    2000, &shown) && shown) return 0;
        }
        /* No running monitor. Do not start polling, autostart, tray or updates. */
        octans_backend_ops_t ops = {0};
        ops.request_diagnostics = ui_op_request_diagnostics;
        ops.request_quit = ui_op_request_quit;
        if (octans_ui_init(&ops, &g_app)) return 2;
        MSG msg;
        while (GetMessageW(&msg, NULL, 0, 0) > 0) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (g_app.capture) CloseHandle(g_app.capture);
        octans_ui_shutdown();
        return 0;
    }

    /* Single-instance check (skip in automated --smoke runs if desired, or keep strict) */
    HANDLE mutex = CreateMutexW(NULL, TRUE, L"Local\\OctansBatteryTraySingleInstance");
    if (mutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        if (!g_app.silent_mode && g_app.smoke_ms == 0) {
            HWND existing = FindWindowW(L"OctansAppCtrlWnd", NULL);
            if (existing && g_app.msg_show_panel != 0) {
                PostMessageW(existing, g_app.msg_show_panel, 0, 0);
            }
        }
        CloseHandle(mutex);
        return 0;
    }

    octans_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.poll_interval_ms = get_configured_poll_interval_ms();
    octans_poll_schedule_init(&g_app.poll_sched, GetTickCount64(), cfg.poll_interval_ms);
    cfg.passive_listen_ms = 250u;
    cfg.debug_log = 0;
    cfg.ui_notify = octans_ui_on_devices_changed;

    g_app.eng = octans_engine_create(&cfg);
    if (!g_app.eng) {
        if (mutex) CloseHandle(mutex);
        return 1;
    }
    octans_engine_bind_ui(g_app.eng, &g_app.backend_ops);

    /* Initialize once, then synchronize only enabled startup paths. */
    init_default_autostart(&g_app);

    octans_backend_ops_t ui_ops;
    memset(&ui_ops, 0, sizeof(ui_ops));
    ui_ops.request_refresh = ui_op_request_refresh;
    ui_ops.set_pinned_device = ui_op_set_pinned_device;
    ui_ops.set_device_alias = ui_op_set_device_alias;
    ui_ops.set_autostart = ui_op_set_autostart;
    ui_ops.get_autostart = ui_op_get_autostart;
    ui_ops.request_quit = ui_op_request_quit;
    ui_ops.request_diagnostics = ui_op_request_diagnostics;

    if (octans_ui_init_with_background_refresh(&ui_ops, &g_app, ui_op_request_background_refresh) != 0) {
        octans_engine_destroy(g_app.eng);
        if (mutex) CloseHandle(mutex);
        return 2;
    }

    static const wchar_t *kCtrlClass = L"OctansAppCtrlWnd";
    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = app_ctrl_wndproc;
    wc.hInstance = hinst;
    wc.lpszClassName = kCtrlClass;
    RegisterClassExW(&wc);

    g_app.ctrl_hwnd = CreateWindowExW(
        0,
        kCtrlClass,
        L"OctansCtrl",
        WS_OVERLAPPED,
        0, 0, 0, 0,
        NULL, NULL, hinst, NULL
    );

    if (g_app.ctrl_hwnd) {
        disable_window_ime_c(g_app.ctrl_hwnd);
        octans_kbd_activity_attach(g_app.ctrl_hwnd);
        GUID hid_guid;
        HidD_GetHidGuid(&hid_guid);
        DEV_BROADCAST_DEVICEINTERFACE_W dbi;
        memset(&dbi, 0, sizeof(dbi));
        dbi.dbcc_size = sizeof(dbi);
        dbi.dbcc_devicetype = DBT_DEVTYP_DEVICEINTERFACE;
        dbi.dbcc_classguid = hid_guid;
        g_app.dev_notify = RegisterDeviceNotificationW(
            g_app.ctrl_hwnd, &dbi, DEVICE_NOTIFY_WINDOW_HANDLE);

        if (g_app.smoke_ms > 0) {
            SetTimer(g_app.ctrl_hwnd, TIMER_SMOKE_EXIT, (UINT)g_app.smoke_ms, NULL);
        }
    }

    g_app.wake_event = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (g_app.wake_event) {
        g_app.suspend_event = CreateEventW(NULL, TRUE, FALSE, NULL);
        octans_hid_set_stop_event(g_app.suspend_event);
        g_app.worker_thread = CreateThread(
            NULL, 0, backend_worker_proc, &g_app, 0, NULL);
    }

    /* Manual launch opens the flyout panel (triggers Wordmark entrance animation);
     * --silent (autostart) starts quietly in the system tray. */
    if (!g_app.silent_mode) {
        octans_ui_show_panel(-1, -1);
    }

    MSG msg;
    while (!InterlockedCompareExchange(&g_app.quit_flag, 0, 0) &&
           GetMessageW(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    /* Clean shutdown: wake worker, wait briefly for poll cycle exit, free engine & UI. */
    InterlockedExchange(&g_app.quit_flag, 1);
    if (g_app.wake_event) SetEvent(g_app.wake_event);
    int worker_joined = 1;
    if (g_app.worker_thread) {
        worker_joined = (WaitForSingleObject(g_app.worker_thread, 300u) == WAIT_OBJECT_0);
        CloseHandle(g_app.worker_thread);
        g_app.worker_thread = NULL;
    }

    if (g_app.dev_notify) {
        UnregisterDeviceNotification(g_app.dev_notify);
        g_app.dev_notify = NULL;
    }
    if (g_app.ctrl_hwnd) {
        if (worker_joined) octans_kbd_activity_sync(NULL, 0, NULL);
        DestroyWindow(g_app.ctrl_hwnd);
        g_app.ctrl_hwnd = NULL;
    }
    if (g_app.wake_event) {
        CloseHandle(g_app.wake_event);
        g_app.wake_event = NULL;
    }

    octans_ui_shutdown();
    if (g_app.capture) {
        if (WaitForSingleObject(g_app.capture, 500) != WAIT_OBJECT_0) ExitProcess(0);
        CloseHandle(g_app.capture);
    }
    if (worker_joined) {
        octans_hid_set_stop_event(NULL);
        if (g_app.suspend_event) CloseHandle(g_app.suspend_event);
        octans_engine_destroy(g_app.eng);
    }
    g_app.eng = NULL;

    if (mutex) CloseHandle(mutex);
    if (!worker_joined) {
        ExitProcess(0);
    }
    return 0;
}
