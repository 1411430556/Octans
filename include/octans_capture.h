#ifndef OCTANS_CAPTURE_H
#define OCTANS_CAPTURE_H
#include <windows.h>
#include "octans_ui_api.h"

/* Private extension of the v3 request, never passed to the legacy queue. */
#define OCTANS_DIAG_CAPTURE 3
#define OCTANS_DIAG_SHOW 100
#define OCTANS_CHOICES 161
#define WM_OCTANS_CAPTURE_READY (WM_APP + 109)
enum { CAP_LIST = 1, CAP_BEGIN, CAP_OFF, CAP_ON, CAP_CABLE, CAP_UNPLUG, CAP_FINISH, CAP_LINK, CAP_MARK, CAP_RESET };
enum { TARGET_HID, TARGET_BT };
enum { DIAG_TARGETED, DIAG_BROAD_MANUAL, DIAG_BROAD_RECONNECT };
typedef struct octans_target {
    wchar_t name[128];
    char group[64], bt_group[20];
    unsigned container;
    unsigned short vid, pid;
    int type, count, live;
    unsigned kinds, conns, hints, alternate;
} octans_target_t;

/* UI submits one command at a time. The worker publishes results by clearing
 * command. The report is immutable once the thread has exited. */
typedef struct octans_interface_event {
    ULONGLONG tick;
    int arrival;
    wchar_t path[512];
} octans_interface_event_t;

typedef struct octans_capture {
    octans_diag_request_t req;
    HANDLE thread, wake;
    HWND notify;
    volatile LONG command, cancel, refs, frames, changes, errors, limited;
    /* CAP_LIST publishes a confirmed index only after an observed reconnect. */
    int category, selected, skipped, count, reference, monitor;
    int broad, arrived, removed;
    SRWLOCK event_lock;
    unsigned event_head, event_count, event_lost;
    octans_interface_event_t events[256];
    volatile LONG rescan;
    volatile LONG64 io_start;
    octans_target_t choices[OCTANS_CHOICES];
    SRWLOCK view_lock;
    octans_device_view_t views[16];
    size_t view_count;
    ULONGLONG started;
    char *report;
    size_t length;
} octans_capture_t;

static inline void octans_capture_release(octans_capture_t *job) {
    if (InterlockedDecrement(&job->refs)) return;
    if (job->wake) CloseHandle(job->wake);
    if (job->report) HeapFree(GetProcessHeap(), 0, job->report);
    HeapFree(GetProcessHeap(), 0, job);
}
#endif
