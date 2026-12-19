/* #61: is this keyboard being typed on right now?
 *
 * The 05AC:024F receivers have no event channel for their battery level: the level only
 * comes back from an Output write, and every such write wakes the keyboard MCU and
 * restarts its hardware auto-sleep timer. Polling them while the desk is idle therefore
 * keeps the keyboard awake for as long as the app runs.
 *
 * This module answers the one question the poll loop needs: "did this receiver send a key
 * recently?". It subscribes to raw keyboard input with RIDEV_INPUTSINK, resolves the source
 * device path to vid:pid, and remembers only the last moment per receiver. It never reads
 * the report body, never stores key codes, and does not suppress legacy input
 * (RIDEV_NOLEGACY is intentionally not set), so typing behaves exactly as before.
 */
#include "keyboard_activity.h"

#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define KBD_ACTIVITY_MAX 16u
#define KBD_ACTIVITY_WINDOW_MS 30000u

typedef struct {
    uint32_t vid;
    uint32_t pid;
    uint64_t last_ms;
} kbd_activity_entry_t;

typedef struct {
    HANDLE device;
    uint32_t vid;
    uint32_t pid;
} kbd_activity_device_t;

static INIT_ONCE s_lock_once = INIT_ONCE_STATIC_INIT;
static CRITICAL_SECTION s_lock;
static kbd_activity_entry_t s_entries[KBD_ACTIVITY_MAX];
static kbd_activity_device_t s_devices[KBD_ACTIVITY_MAX];
static volatile LONG s_state; /* 0 = not started, 1 = unavailable, 2 = listening */
static int s_trace_count;

/* OCTANS_KBD_TRACE=1 prints which receivers send keys; handy for bug reports. */
static int trace_on(void) {
    static int on = -1;
    if (on < 0) {
        const char *v = getenv("OCTANS_KBD_TRACE");
        on = (v && *v && strcmp(v, "0") != 0) ? 1 : 0;
    }
    return on;
}

static BOOL CALLBACK lock_init_cb(PINIT_ONCE once, PVOID param, PVOID *ctx) {
    (void)once;
    (void)param;
    (void)ctx;
    InitializeCriticalSection(&s_lock);
    return TRUE;
}

static void ensure_lock(void) { InitOnceExecuteOnce(&s_lock_once, lock_init_cb, NULL, NULL); }

static int parse_hex4(const wchar_t *s, uint32_t *out) {
    uint32_t value = 0;
    for (int i = 0; i < 4; ++i) {
        wchar_t c = s[i];
        if (c >= L'0' && c <= L'9') value = (value << 4) | (uint32_t)(c - L'0');
        else if (c >= L'a' && c <= L'f') value = (value << 4) | (uint32_t)(c - L'a' + 10u);
        else if (c >= L'A' && c <= L'F') value = (value << 4) | (uint32_t)(c - L'A' + 10u);
        else return 0;
    }
    *out = value;
    return 1;
}

/* \\?\HID#VID_05AC&PID_024F&MI_00#... -> 0x05AC / 0x024F */
static int path_ids(const wchar_t *path, uint32_t *vid, uint32_t *pid) {
    int have_vid = 0;
    int have_pid = 0;
    for (const wchar_t *p = path; *p; ++p) {
        if (!have_vid && _wcsnicmp(p, L"vid_", 4) == 0) {
            have_vid = parse_hex4(p + 4, vid);
            continue;
        }
        if (!have_pid && _wcsnicmp(p, L"pid_", 4) == 0) {
            have_pid = parse_hex4(p + 4, pid);
            continue;
        }
        if (have_vid && have_pid) return 1;
    }
    return have_vid && have_pid;
}

void octans_kbd_activity_note(uint32_t vid, uint32_t pid, uint64_t now_ms) {
    if (!vid && !pid) return;
    ensure_lock();
    EnterCriticalSection(&s_lock);
    uint32_t slot = KBD_ACTIVITY_MAX;
    uint32_t oldest = 0;
    uint64_t oldest_ms = UINT64_MAX;
    for (uint32_t i = 0; i < KBD_ACTIVITY_MAX; ++i) {
        if (s_entries[i].vid == vid && s_entries[i].pid == pid) {
            slot = i;
            break;
        }
        if (s_entries[i].last_ms < oldest_ms) {
            oldest_ms = s_entries[i].last_ms;
            oldest = i;
        }
    }
    if (slot == KBD_ACTIVITY_MAX) slot = oldest;
    s_entries[slot].vid = vid;
    s_entries[slot].pid = pid;
    s_entries[slot].last_ms = now_ms;
    LeaveCriticalSection(&s_lock);
}

int octans_kbd_activity_recent(uint32_t vid, uint32_t pid, uint64_t now_ms, uint32_t window_ms) {
    int hit = 0;
    ensure_lock();
    EnterCriticalSection(&s_lock);
    for (uint32_t i = 0; i < KBD_ACTIVITY_MAX; ++i) {
        if (s_entries[i].vid != vid || s_entries[i].pid != pid) continue;
        if (s_entries[i].last_ms != 0u && now_ms >= s_entries[i].last_ms &&
            now_ms - s_entries[i].last_ms < (uint64_t)window_ms) {
            hit = 1;
        }
        break;
    }
    LeaveCriticalSection(&s_lock);
    return hit;
}

static void note_device(HANDLE device) {
    uint32_t vid = 0;
    uint32_t pid = 0;
    ensure_lock();
    EnterCriticalSection(&s_lock);
    for (uint32_t i = 0; i < KBD_ACTIVITY_MAX; ++i) {
        if (s_devices[i].device == device) {
            vid = s_devices[i].vid;
            pid = s_devices[i].pid;
            break;
        }
    }
    LeaveCriticalSection(&s_lock);
    if (vid || pid) {
        octans_kbd_activity_note(vid, pid, GetTickCount64());
        return;
    }

    wchar_t name[512];
    name[0] = L'\0';
    UINT size = (UINT)sizeof(name);
    if (GetRawInputDeviceInfoW(device, RIDI_DEVICENAME, name, &size) == (UINT)-1) return;
    name[511] = L'\0';
    if (!path_ids(name, &vid, &pid)) return;
    if (trace_on() && s_trace_count < 40) {
        ++s_trace_count;
        fprintf(stderr, "[octans] kbd activity %04X:%04X @%llu\n", vid, pid,
                (unsigned long long)GetTickCount64());
    }

    EnterCriticalSection(&s_lock);
    for (uint32_t i = 0; i < KBD_ACTIVITY_MAX; ++i) {
        if (s_devices[i].device) continue;
        s_devices[i].device = device;
        s_devices[i].vid = vid;
        s_devices[i].pid = pid;
        break;
    }
    LeaveCriticalSection(&s_lock);
    octans_kbd_activity_note(vid, pid, GetTickCount64());
}

/* Separate counters: mouse events are the plumbing self-test and must not eat the
 * keyboard trace budget. */
static volatile LONG s_mouse_trace;

static LRESULT CALLBACK kbd_wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_INPUT) {
        RAWINPUT raw;
        UINT size = (UINT)sizeof(raw);
        if (GetRawInputData((HRAWINPUT)lp, RID_INPUT, &raw, &size, (UINT)sizeof(RAWINPUTHEADER)) ==
            (UINT)-1) {
            if (trace_on() && InterlockedIncrement(&s_mouse_trace) <= 5) {
                fprintf(stderr, "[octans] WM_INPUT unreadable err=%lu\n",
                        (unsigned long)GetLastError());
            }
            return 0;
        }
        if (raw.header.dwType == RIM_TYPEKEYBOARD) {
            if (trace_on() && s_trace_count < 40) {
                ++s_trace_count;
                fprintf(stderr, "[octans] WM_INPUT keyboard hdev=%p\n",
                        (void *)raw.header.hDevice);
            }
            note_device(raw.header.hDevice);
        } else if (raw.header.dwType == RIM_TYPEMOUSE) {
            /* Plumbing self-test only: mouse movement proves the window actually
             * receives WM_INPUT; it is never treated as keyboard activity. */
            if (trace_on() && InterlockedIncrement(&s_mouse_trace) == 1) {
                fprintf(stderr, "[octans] WM_INPUT mouse (plumbing ok)\n");
            }
        }
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static DWORD WINAPI kbd_thread(LPVOID param) {
    (void)param;
    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = kbd_wndproc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = L"OctansKeyboardActivity";
    if (!RegisterClassExW(&wc)) return 0;

    /* A message-only window (HWND_MESSAGE) is not delivered WM_INPUT, so use a
     * hidden top-level popup that is never shown. */
    HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"OctansKeyboardActivity", WS_POPUP, 0, 0, 0,
                                0, NULL, NULL, wc.hInstance, NULL);
    if (!hwnd) {
        if (trace_on()) {
            fprintf(stderr, "[octans] kbd window failed err=%lu\n",
                    (unsigned long)GetLastError());
        }
        return 0;
    }

    RAWINPUTDEVICE rid[2];
    memset(rid, 0, sizeof(rid));
    rid[0].usUsagePage = 0x01u;
    rid[0].usUsage = 0x06u; /* keyboard */
    rid[0].dwFlags = RIDEV_INPUTSINK;
    rid[0].hwndTarget = hwnd;
    rid[1].usUsagePage = 0x01u;
    rid[1].usUsage = 0x02u; /* mouse: self-test for WM_INPUT delivery */
    rid[1].dwFlags = RIDEV_INPUTSINK;
    rid[1].hwndTarget = hwnd;
    if (!RegisterRawInputDevices(rid, 2, (UINT)sizeof(rid[0]))) {
        if (trace_on()) {
            fprintf(stderr, "[octans] kbd register failed err=%lu\n",
                    (unsigned long)GetLastError());
        }
        DestroyWindow(hwnd);
        return 0;
    }
    InterlockedExchange(&s_state, 2);
    if (trace_on()) fprintf(stderr, "[octans] kbd listener on\n");

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return 0;
}

int octans_kbd_activity_start(void) {
    LONG state = InterlockedCompareExchange(&s_state, 0, 0);
    if (state != 0) return state == 2;
    ensure_lock();
    HANDLE thread = CreateThread(NULL, 0, kbd_thread, NULL, 0, NULL);
    if (!thread) {
        InterlockedExchange(&s_state, 1);
        return 0;
    }
    CloseHandle(thread);
    for (int i = 0; i < 100; ++i) {
        state = InterlockedCompareExchange(&s_state, 0, 0);
        if (state == 2) return 1;
        Sleep(2);
    }
    InterlockedExchange(&s_state, 1);
    return 0;
}

int octans_kbd_activity_window_ms(void) { return (int)KBD_ACTIVITY_WINDOW_MS; }
