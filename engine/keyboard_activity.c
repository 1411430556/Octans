/* #239. Only watch while the #61 receiver is present. The app's control
 * window gets keyboard headers, never mouse events or keyboard payloads. */
#include "keyboard_activity.h"
#include "family_request.h"
#include "../core/hotplug.h"
#include <string.h>

typedef struct {
    uint64_t path, last_ms;
    char group[64];
} keyboard_source_t;

static HWND host;
static SRWLOCK lock = SRWLOCK_INIT;
static keyboard_source_t sources[16];
static size_t used;
static int registered;

void octans_kbd_activity_attach(HWND window) { host = window; }

void octans_kbd_activity_sync(const octans_hid_info_t *all, size_t count, const uint8_t *added) {
    keyboard_source_t next[ARRAYSIZE(sources)];
    size_t n = 0;
    for (size_t i = 0; i < count; ++i) {
        const octans_hid_info_t *rx = &all[i];
        if (!octans_proto_is_write_wake_receiver(rx) || !*rx->group_key) continue;
        /* #61 also has MI_04 FF59:0061. A generic name alone is ambiguous. */
        size_t j = 0;
        for (; j < count; ++j) {
            const octans_hid_info_t *aux = all + j;
            if (aux->interface_num == 4 && aux->usage_page == 0xFF59 && aux->usage == 0x61 &&
                aux->input_len == 65 && aux->output_len == 65 &&
                !strcmp(rx->group_key, aux->group_key)) break;
        }
        if (j == count) continue;
        for (size_t k = 0; k < count && n < ARRAYSIZE(next); ++k) {
            const octans_hid_info_t *kb = &all[k];
            if (kb->usage_page != 1 || kb->usage != 6 || !kb->path[0] ||
                kb->vid != rx->vid || kb->pid != rx->pid ||
                strcmp(rx->group_key, kb->group_key)) continue;
            next[n].path = octans_hotplug_path_key(kb->path);
            next[n].last_ms = added && added[i] ? UINT64_MAX : 0;
            strcpy(next[n++].group, rx->group_key);
        }
    }
    if (!n && !used && !registered) return;
    AcquireSRWLockExclusive(&lock);
    for (size_t i = 0; i < n; ++i) {
        if (next[i].last_ms) {
            next[i].last_ms = 0;
            continue;
        }
        for (size_t k = 0; k < used; ++k)
            if (sources[k].path == next[i].path && !strcmp(sources[k].group, next[i].group))
                next[i].last_ms = sources[k].last_ms;
    }
    used = n;
    memcpy(sources, next, n * sizeof(*next));
    ReleaseSRWLockExclusive(&lock);
    if (host && registered != (n != 0)) {
        RAWINPUTDEVICE rid = {1, 6, n ? RIDEV_INPUTSINK | RIDEV_DEVNOTIFY : RIDEV_REMOVE,
                              n ? host : NULL};
        if (RegisterRawInputDevices(&rid, 1, sizeof(rid))) registered = n != 0;
    }
}

void octans_kbd_activity_note(uint64_t path_key, uint64_t now_ms) {
    AcquireSRWLockExclusive(&lock);
    for (size_t i = 0; i < used; ++i)
        if (sources[i].path == path_key) sources[i].last_ms = now_ms;
    ReleaseSRWLockExclusive(&lock);
}

int octans_kbd_activity_quiet(const char *group, uint64_t now_ms) {
    int quiet = 0;
    AcquireSRWLockShared(&lock);
    for (size_t i = 0; i < used; ++i) {
        uint64_t last = sources[i].last_ms;
        if (strcmp(group, sources[i].group)) continue;
        quiet = !last || (now_ms >= last && now_ms - last >= 30000u);
        if (!quiet) break;
    }
    ReleaseSRWLockShared(&lock);
    return quiet;
}

/* These two values belong exclusively to the window thread. */
static HANDLE last_device;
static uint64_t last_key;

void octans_kbd_activity_forget_handle(void) { last_device = NULL; }

void octans_kbd_activity_input(HRAWINPUT input) {
    RAWINPUTHEADER header;
    UINT size = sizeof(header);
    if (GetRawInputData(input, RID_HEADER, &header, &size, sizeof(header)) != sizeof(header) ||
        header.dwType != RIM_TYPEKEYBOARD || !header.hDevice) return;
    if (header.hDevice != last_device) {
        wchar_t name[512];
        UINT chars = ARRAYSIZE(name);
        UINT n = GetRawInputDeviceInfoW(header.hDevice, RIDI_DEVICENAME, name, &chars);
        if (!n || n >= ARRAYSIZE(name)) return;
        name[n] = 0;
        last_key = octans_hotplug_path_key(name);
        last_device = header.hDevice;
    }
    octans_kbd_activity_note(last_key, GetTickCount64());
}
