#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef COBJMACROS
#define COBJMACROS
#endif
#include <windows.h>
#include <taskschd.h>

#include "octans_core.h"
#include "diag.h"
#include "../core/bluetooth.h"
#include "../core/hid_dev.h"
#include "../core/hid_enum.h"
#include "../core/hid_parse.h"
#include "../core/hotplug.h"
#include "../core/xinput.h"
#include "family_request.h"
#include "hidpp.h"
#include "sony_h9.h"
#include "misiom.h"
#include "airpods.h"
#include "../core/ble_adverts.h"
#include "merge.h"
#include "keyboard_activity.h"
#include "prototable.h"
#include "user_rules.h"
#include "broad_scan.h"
#include "device_history.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#ifdef OCTANS_DIAG_OBSERVER
#include <stdatomic.h>
#include "diag_observer.h"
#endif

typedef struct {
    wchar_t path[512];
    octans_hid_dev_t dev;
    octans_proto_reading_t latest;
    uint64_t next_feature_ms;
    uint64_t sample_ms;
    int seen;
} octans_sc900_session_t;

typedef struct {
    wchar_t path[512];
    octans_hid_dev_t dev;
    octans_proto_reading_t latest;
    uint64_t puck_sample_ms;
    int initialized;
    int seen;
} octans_input_session_t;

typedef struct octans_barracuda_receiver {
    const octans_hid_info_t *iface;
    octans_proto_reading_t reading;
    uint64_t next_scan_ms;
    uint64_t last_read_ms;
    int baseline;
    int charging;
    int weak_seen;
} octans_barracuda_receiver_t;

typedef struct {
    char id[64];
    uint32_t interval_ms;
} device_interval_t;

struct octans_engine {
    device_interval_t intervals[OCTANS_MAX_DEVICES];
    size_t interval_count;
    uint64_t query_ids[OCTANS_MAX_DEVICES];
    uint8_t query_modes[OCTANS_MAX_DEVICES];
    size_t query_count;
    uint64_t discovery_due_ms;
    volatile LONG generation;
    LONG scanning_generation;
    int incomplete;
    int metadata_pending;
    uint64_t metadata_retry_ms;
    uint64_t startup_miss[OCTANS_MAX_DEVICES];
    size_t startup_miss_count;
    SRWLOCK arrival_lock;
    uint64_t arrivals[OCTANS_MAX_HID_IFACES];
    size_t arrival_count;
    struct {
        uint64_t group, signature;
    } topology[OCTANS_MAX_HID_IFACES];
    size_t topology_count;
    octans_config_t cfg;
    octans_hotplug_snapshot_t hotplug;
    octans_hid_info_t ifaces[OCTANS_MAX_HID_IFACES];
    int16_t iface_cache[OCTANS_MAX_HID_IFACES]; /* Per enumeration: ATK/BYKC model or Rose first query. */
    int8_t k98_pro[OCTANS_MAX_HID_IFACES]; /* 0 unknown, 1 confirmed, -1 no match */
    uint8_t keyboard_policy[OCTANS_MAX_HID_IFACES];
    char dead_fa09_groups[OCTANS_MAX_DEVICES][64];
    uint64_t dead_fa09_next_ms[OCTANS_MAX_DEVICES];
    uint8_t dead_fa09_fails[OCTANS_MAX_DEVICES];
    char dead_wired_258a_groups[OCTANS_MAX_DEVICES][64];
    uint64_t dead_wired_next_ms[OCTANS_MAX_DEVICES];
    uint8_t dead_wired_fails[OCTANS_MAX_DEVICES];
    size_t iface_count;
    octans_merge_state_t merge;
    int quit_requested;
    wchar_t ini_path[MAX_PATH];
    wchar_t devices_ini_path[MAX_PATH];
    octans_user_rule_t user_rules[OCTANS_MAX_USER_RULES];
    size_t user_rule_count;
    octans_broad_cache_t broad_cache;
    octans_device_history_t history;
    uint16_t preferred[OCTANS_MAX_HID_IFACES];
    uint8_t pinned[OCTANS_MAX_HID_IFACES];
    octans_sc900_session_t sc900_sessions[OCTANS_MAX_DEVICES];
    octans_input_session_t input_sessions[OCTANS_MAX_DEVICES];
    HANDLE poll_mutex;
    int initial_poll_done;
    HANDLE barracuda_mutex;
    octans_barracuda_receiver_t *barracuda_receivers;
    octans_barracuda_receiver_t *barracuda_active;
    octans_razer_race_capture_t barracuda_capture;
    uint64_t barracuda_step_ms;
    uint64_t barracuda_retry_ms;
    uint64_t barracuda_deadline_ms;
};

static const char *kind_to_str(octans_device_kind_t k) {
    switch (k) {
    case OCTANS_DEV_MOUSE: return "mouse";
    case OCTANS_DEV_KEYBOARD: return "keyboard";
    case OCTANS_DEV_HEADSET: return "headset";
    case OCTANS_DEV_EARBUDS: return "earbuds";
    case OCTANS_DEV_GAMEPAD: return "gamepad";
    case OCTANS_DEV_STYLUS: return "stylus";
    case OCTANS_DEV_SPEAKER: return "speaker";
    case OCTANS_DEV_OTHER: return "other";
    default: return "unknown";
    }
}

static const char *conn_to_str(octans_conn_kind_t c) {
    switch (c) {
    case OCTANS_CONN_DONGLE_24G: return "2.4g";
    case OCTANS_CONN_BLUETOOTH: return "bluetooth";
    case OCTANS_CONN_WIRED: return "wired";
    case OCTANS_CONN_NEARLINK: return "nearlink";
    default: return "unknown";
    }
}

static const char *power_to_str(octans_power_state_t p) {
    switch (p) {
    case OCTANS_PWR_DISCHARGING: return "discharging";
    case OCTANS_PWR_CHARGING: return "charging";
    case OCTANS_PWR_FULL: return "full";
    case OCTANS_PWR_SLEEPING: return "sleeping";
    case OCTANS_PWR_OFFLINE: return "offline";
    default: return "unknown";
    }
}

#ifdef OCTANS_DIAG_OBSERVER
static SRWLOCK observer_lock = SRWLOCK_INIT;
static octans_observer_fn observer;
static void *observer_ctx;
static uint64_t session_number;
static _Atomic uint64_t active_session;
static _Thread_local uint64_t poll_session;

void octans_observe(octans_observer_fn emit, void *ctx) {
    AcquireSRWLockExclusive(&observer_lock);
    observer = emit;
    observer_ctx = ctx;
    atomic_store(&active_session, emit ? ++session_number : 0);
    ReleaseSRWLockExclusive(&observer_lock);
}

static void observe_line(const char *group, const char *line) {
    if (!group[0]) return;
    AcquireSRWLockShared(&observer_lock);
    /* A new wizard must not receive late results from an earlier session. */
    if (observer && poll_session == session_number) observer(observer_ctx, group, line);
    ReleaseSRWLockShared(&observer_lock);
}

static void observe_format(const char *group, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void observe_format(const char *group, const char *fmt, ...) {
    char line[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    observe_line(group, line);
}

#define POLL_TRACE(...) do { if (poll_session) observe_format(__VA_ARGS__); } while (0)

static void observe_hid_read(const octans_hid_info_t *info, const char *method, int rid,
                              const uint8_t *data, int n, int error) {
    if (n <= 0) {
        observe_format(info->group_key, "HID-READ method=%s MI=%d UP=%04X:%04X request_id=%d result=%s error=%d",
                       method, info->interface_num, info->usage_page, info->usage, rid,
                       n ? "failed" : "timeout", error);
        return;
    }
    /* Feature replies are control data. For input streams exclude ordinary
     * controls, including gamepad buttons on the Direwolf status interface. */
    const unsigned up = info->usage_page;
    const int direwolf = info->vid == 0x04b5 && info->pid == 0x2413 &&
                         up == 1 && info->usage == 5 && data[0] == 4;
    const int telemetry = up >= 0xff00 || up == 0xa0ff || up == 6 || up == 10 ||
                          up == 0x84 || up == 0x85 || direwolf;
    if (strcmp(method, "GetFeature") && (info->is_system_exclusive || !telemetry)) return;
    static const char hex[] = "0123456789ABCDEF";
    char buf[1024];
    size_t bytes = (size_t)n * 2u + 160u;
    char *line = bytes <= sizeof(buf) ? buf : HeapAlloc(GetProcessHeap(), 0, bytes);
    if (!line) {
        observe_format(info->group_key, "HID-READ method=%s len=%d data=allocation_failed", method, n);
        return;
    }
    char *p = line + snprintf(line, bytes, "HID-READ method=%s MI=%d UP=%04X:%04X request_id=%d len=%d data=",
                              method, info->interface_num, info->usage_page, info->usage, rid, n);
    for (int i = 0; i < n; ++i) {
        *p++ = hex[data[i] >> 4];
        *p++ = hex[data[i] & 15];
    }
    *p = '\0';
    observe_line(info->group_key, line);
    if (line != buf) HeapFree(GetProcessHeap(), 0, line);
}

static void observe_cache(const octans_device_slot_t *slot, const char *phase, uint64_t now) {
    const octans_device_view_t *v = &slot->view;
    for (unsigned bus = 0; bus < 2; ++bus) {
        const char *group = slot->poll_group[bus];
        if (!group[0] && !bus && !strncmp(slot->last_stable_id, "bt:", 3)) group = slot->last_stable_id;
        if (!group[0]) continue;
        observe_format(group, "CACHE phase=%s channel=%u bus=%s kind=%s source_link=%s percent=%d power=%s "
                       "estimated=%u age_ms=%lld deferred=%d", phase, slot->poll_channel[bus],
                       bus ? "wired" : "wireless", kind_to_str(v->kind), conn_to_str(v->conn),
                       v->battery_percent, power_to_str(v->power_state), v->is_estimated,
                       v->updated_ms ? (long long)(now - v->updated_ms) : -1LL, slot->poll_deferred);
    }
}

static void observe_readings(const octans_proto_reading_t *readings, size_t count) {
    for (size_t i = 0; i < count; ++i) {
        const octans_proto_reading_t *r = &readings[i];
        const char *group = r->poll_group;
        if (!group[0] && !strncmp(r->stable_id, "bt:", 3)) group = r->stable_id;
        if (!group[0]) continue;
        const char *tag = !strncmp(r->source_tag, "rule:", 5) ? "user-rule" : r->source_tag;
        observe_format(group, "READING before_merge source=%s channel=%u kind=%s link=%s valid=%d percent=%d "
                       "power=%s cached=%u estimated=%u mV=%u signal=%d asleep=%d offline=%d online=%u "
                       "left=%d right=%d case=%d", tag, r->poll_channel, kind_to_str(r->kind), conn_to_str(r->conn),
                       r->valid, r->battery_percent, power_to_str(r->power_state), r->cached_reading, r->is_estimated,
                       r->voltage_mv, r->signal_percent, r->asleep, r->offline, r->link_online,
                       r->battery_left, r->battery_right, r->battery_case);
    }
}

static void observe_poll_begin(octans_engine_t *eng) {
    poll_session = atomic_load(&active_session);
    if (!poll_session) return;
    octans_hid_observe_reads(eng->ifaces, eng->iface_count, observe_hid_read);
    /* An enumeration may reorder collections while long-lived handles stay open. */
    for (size_t i = 0; i < OCTANS_MAX_DEVICES; ++i) {
        octans_sc900_session_t *sc = &eng->sc900_sessions[i];
        octans_input_session_t *in = &eng->input_sessions[i];
        if (sc->path[0]) octans_hid_observe_bind(&sc->dev, sc->path);
        if (in->path[0]) octans_hid_observe_bind(&in->dev, in->path);
    }
}

static void observe_poll_coverage(const octans_engine_t *eng, const octans_proto_reading_t *readings,
                                  size_t count, int manual, int rescanned) {
    for (size_t i = 0; i < eng->iface_count; ++i) {
        const char *group = eng->ifaces[i].group_key;
        size_t k = 0;
        while (k < i && strcmp(group, eng->ifaces[k].group_key)) ++k;
        if (k < i) continue;
        unsigned hits = 0;
        for (k = 0; k < count; ++k) hits += !strcmp(readings[k].poll_group, group);
        observe_format(group, "POLL completed manual=%d rescan=%d group_readings=%u", manual, rescanned, hits);
    }
}

static void observe_poll_end(void) {
    if (!poll_session) return;
    octans_hid_observe_reads(NULL, 0, NULL);
    poll_session = 0;
}
#else
#define POLL_TRACE(...) ((void)0)
#endif

static void init_ini_path(wchar_t out_path[MAX_PATH], wchar_t out_devices_path[MAX_PATH]) {
    wchar_t appdata[MAX_PATH];
    DWORD n = GetEnvironmentVariableW(L"APPDATA", appdata, MAX_PATH);
    if (n > 0 && n < MAX_PATH - 32) {
        _snwprintf(out_path, MAX_PATH, L"%ls\\Octans", appdata);
        CreateDirectoryW(out_path, NULL);
        _snwprintf(out_path, MAX_PATH, L"%ls\\Octans\\config.ini", appdata);
        _snwprintf(out_devices_path, MAX_PATH, L"%ls\\Octans\\devices.ini", appdata);
    } else {
        wcscpy(out_path, L"octans.ini");
        wcscpy(out_devices_path, L"devices.ini");
    }
}

int octans_diag_cache_ready(const octans_engine_t *eng, size_t *loaded_rules) {
    if (loaded_rules) *loaded_rules = eng ? eng->user_rule_count : 0;
    return eng && eng->initial_poll_done;
}

static void load_user_rules(octans_engine_t *eng) {
    if (!eng) return;
    eng->user_rule_count = octans_user_rules_load_file(
        eng->devices_ini_path, eng->user_rules, OCTANS_MAX_USER_RULES);

    /* Also load optional portable devices.ini next to executable */
    {
        wchar_t exe_dir[MAX_PATH];
        DWORD len = GetModuleFileNameW(NULL, exe_dir, MAX_PATH);
        if (len > 0 && len < MAX_PATH) {
            wchar_t *sl = wcsrchr(exe_dir, L'\\');
            if (sl) {
                *sl = L'\0';
                wchar_t local_ini[MAX_PATH];
                _snwprintf(local_ini, MAX_PATH - 1, L"%ls\\devices.ini", exe_dir);
                local_ini[MAX_PATH - 1] = L'\0';
                if (_wcsicmp(local_ini, eng->devices_ini_path) != 0) {
                    octans_user_rule_t portable[OCTANS_MAX_USER_RULES];
                    size_t n = octans_user_rules_load_file(local_ini, portable, ARRAYSIZE(portable));
                    for (size_t i = 0; i < n; ++i)
                        octans_user_rules_append(eng->user_rules, &eng->user_rule_count,
                                                  OCTANS_MAX_USER_RULES, portable+i);
                }
            }
        }
    }
}

static void load_persisted_pin(octans_engine_t *eng) {
    wchar_t wpin[64];
    wpin[0] = L'\0';
    GetPrivateProfileStringW(L"General", L"PinnedDevice", L"", wpin, 64, eng->ini_path);
    if (wpin[0]) {
        char utf8[64];
        octans_wide_to_utf8(wpin, utf8, sizeof(utf8));
        octans_merge_set_pin(&eng->merge, utf8);
    }
}

static void load_persisted_aliases(octans_engine_t *eng) {
    wchar_t sec[4096];
    DWORD n = GetPrivateProfileSectionW(L"Aliases", sec, 4096, eng->ini_path);
    if (n == 0) return;

    const wchar_t *p = sec;
    while (*p != L'\0') {
        const wchar_t *eq = wcschr(p, L'=');
        if (eq && eq > p && eq[1] != L'\0') {
            wchar_t w_id[64];
            size_t id_len = (size_t)(eq - p);
            if (id_len >= 64) id_len = 63;
            wmemcpy(w_id, p, id_len);
            w_id[id_len] = L'\0';

            char id_u8[64];
            octans_wide_to_utf8(w_id, id_u8, sizeof(id_u8));
            octans_merge_set_alias(&eng->merge, id_u8, eq + 1);
        }
        p += wcslen(p) + 1;
    }
}

static octans_device_kind_t guess_kind_from_iface(const octans_hid_info_t *info,
                                                  const octans_hid_info_t *all,
                                                  size_t count) {
    return octans_infer_kind_from_group(info, all, count);
}

uint32_t octans_normalize_poll_interval_ms(uint32_t poll_interval_ms) {
    if (poll_interval_ms < OCTANS_MIN_POLL_INTERVAL_MS) {
        return OCTANS_MIN_POLL_INTERVAL_MS;
    }
    if (poll_interval_ms > OCTANS_MAX_POLL_INTERVAL_MS) {
        return OCTANS_MAX_POLL_INTERVAL_MS;
    }
    return poll_interval_ms;
}

static uint32_t interval_for(const octans_engine_t *eng, const char *id);

int octans_engine_set_poll_interval_ms(octans_engine_t *eng, uint32_t poll_interval_ms) {
    if (!eng) return OCTANS_ERR_INVALID_ARG;
    eng->cfg.poll_interval_ms = octans_normalize_poll_interval_ms(poll_interval_ms);
    uint64_t now = GetTickCount64();
    eng->discovery_due_ms = now + eng->cfg.poll_interval_ms;
    for (size_t i = 0; i < OCTANS_MAX_DEVICES; ++i) {
        octans_device_slot_t *s = &eng->merge.slots[i];
        if (s->in_use) s->poll_due_ms = now + interval_for(eng, s->view.id);
    }
    return OCTANS_OK;
}

octans_engine_t *octans_engine_create(const octans_config_t *cfg) {
    octans_engine_t *eng = (octans_engine_t *)calloc(1, sizeof(octans_engine_t));
    if (!eng) return NULL;
    if (cfg) {
        eng->cfg = *cfg;
    }
    eng->cfg.poll_interval_ms = octans_normalize_poll_interval_ms(eng->cfg.poll_interval_ms);
    if (eng->cfg.passive_listen_ms == 0) eng->cfg.passive_listen_ms = 250u;
    octans_merge_init(&eng->merge);
    init_ini_path(eng->ini_path, eng->devices_ini_path);
    load_persisted_pin(eng);
    load_persisted_aliases(eng);
    load_user_rules(eng);
    if (eng->cfg.ui_notify) octans_history_load(&eng->history, eng->ini_path);
    eng->poll_mutex = CreateMutexW(NULL, FALSE, L"Local\\OctansHidPollMutex");
    return eng;
}

static uint32_t interval_for(const octans_engine_t *eng, const char *id) {
    for (size_t i = 0; i < eng->interval_count; ++i)
        if (!strcmp(eng->intervals[i].id, id)) return eng->intervals[i].interval_ms;
    return eng->cfg.poll_interval_ms;
}

/* #252. Identity comes from a successful normal discovery, never VID/PID alone.
 * A non-default mode may narrow a proven route, never unlock extra probes. */
enum { QUERY_AUTO, QUERY_PASSIVE, QUERY_ACTIVE };

static int query_mode_for(const octans_engine_t *eng, const octans_device_slot_t *s) {
    if (!eng->query_count || !s->view.query_selectable) return QUERY_AUTO;
    uint64_t id = octans_history_view(s->view.id);
    for (size_t k = 0; k < eng->query_count; ++k)
        if (eng->query_ids[k] == id) return eng->query_modes[k];
    return QUERY_AUTO;
}

static int query_allowed(int mode, const proto_entry_t *entry) {
    if (mode == QUERY_PASSIVE) return octans_proto_entry_is_read_only(entry);
    return mode != QUERY_ACTIVE || !octans_proto_entry_is_passive(entry);
}

int octans_engine_reload_intervals(octans_engine_t *eng, uint64_t now_ms) {
    if (!eng) return 0;
    wchar_t rows[4096] = {0};
    device_interval_t entries[OCTANS_MAX_DEVICES] = {0};
    size_t count = 0;
    /* Separate section: changing the global interval must not reset per-device modes. */
    uint8_t previous_mode[OCTANS_MAX_DEVICES];
    for (size_t i = 0; i < OCTANS_MAX_DEVICES; ++i)
        previous_mode[i] = (uint8_t)query_mode_for(eng, &eng->merge.slots[i]);
    eng->query_count = 0;
    GetPrivateProfileSectionW(L"DeviceQuery", rows, ARRAYSIZE(rows), eng->ini_path);
    for (wchar_t *row = rows, *next; *row && eng->query_count < OCTANS_MAX_DEVICES; row = next) {
        next = row + wcslen(row) + 1;
        wchar_t *value = wcschr(row, L'=');
        if (!value || (value[1] != L'1' && value[1] != L'2') || value[2]) continue;
        *value++ = 0;
        char id[64];
        if (!*row || !WideCharToMultiByte(CP_UTF8, 0, row, -1, id, sizeof(id), NULL, NULL)) continue;
        eng->query_ids[eng->query_count] = octans_history_view(id);
        eng->query_modes[eng->query_count++] = (uint8_t)(*value - L'0');
    }
    int mode_changed = 0;
    for (size_t i = 0; i < OCTANS_MAX_DEVICES; ++i) {
        octans_device_slot_t *slot = &eng->merge.slots[i];
        if (slot->in_use && previous_mode[i] != query_mode_for(eng,slot)) {
            /* Consume the UI refresh without forcing a full scan of unrelated devices. */
            mode_changed = 1;
            slot->poll_due_ms = now_ms;
        }
    }
    rows[0] = 0;
    GetPrivateProfileSectionW(L"DevicePoll", rows, ARRAYSIZE(rows), eng->ini_path);
    for (wchar_t *row = rows, *next; *row && count < OCTANS_MAX_DEVICES; row = next) {
        next = row + wcslen(row) + 1;
        wchar_t *value = wcschr(row, L'=');
        if (!value) continue;
        *value++ = 0;
        int seconds = _wtoi(value);
        if (seconds < 15 || seconds > 300 || !*row ||
            !WideCharToMultiByte(CP_UTF8, 0, row, -1, entries[count].id, 64, NULL, NULL)) continue;
        entries[count++].interval_ms = (uint32_t)seconds * 1000u;
    }
    if (count == eng->interval_count && !memcmp(entries, eng->intervals, count * sizeof(*entries))) return mode_changed;
    uint32_t previous[OCTANS_MAX_DEVICES];
    for (size_t i = 0; i < OCTANS_MAX_DEVICES; ++i)
        previous[i] = interval_for(eng, eng->merge.slots[i].view.id);
    memcpy(eng->intervals, entries, count * sizeof(*entries));
    eng->interval_count = count;
    for (size_t i = 0; i < OCTANS_MAX_DEVICES; ++i) {
        octans_device_slot_t *s = &eng->merge.slots[i];
        if (!s->in_use) continue;
        uint32_t ms = interval_for(eng, s->view.id);
        if (!s->poll_due_ms || ms != previous[i]) s->poll_due_ms = now_ms + ms;
    }
    if (eng->barracuda_receivers) {
        for (size_t i = 0; i < OCTANS_MAX_DEVICES; ++i) {
            octans_barracuda_receiver_t *rx = &eng->barracuda_receivers[i];
            if (rx->iface) rx->next_scan_ms = now_ms + interval_for(eng, rx->reading.stable_id);
        }
    }
    return 1;
}

uint64_t octans_engine_next_poll(const octans_engine_t *eng, uint64_t fallback_ms) {
    if (!eng) return fallback_ms;
    uint64_t next = eng->discovery_due_ms ? eng->discovery_due_ms : fallback_ms;
    for (size_t i = 0; i < OCTANS_MAX_DEVICES; ++i) {
        const octans_device_slot_t *s = &eng->merge.slots[i];
        if (s->in_use && s->poll_due_ms && s->poll_due_ms < next) next = s->poll_due_ms;
    }
    return next;
}

void octans_engine_reload_rules(octans_engine_t *eng) {
    if (!eng) return;
    load_user_rules(eng);
    octans_broad_cache_clear(&eng->broad_cache);
}

void octans_engine_drop_listeners(octans_engine_t *eng) {
    if (!eng) return;
    for (size_t i = 0; i < OCTANS_MAX_DEVICES; ++i) {
        octans_hid_close(&eng->sc900_sessions[i].dev);
        octans_hid_close(&eng->input_sessions[i].dev);
    }
    octans_ble_stop();
    memset(eng->sc900_sessions, 0, sizeof(eng->sc900_sessions));
    memset(eng->input_sessions, 0, sizeof(eng->input_sessions));
}

void octans_engine_destroy(octans_engine_t *eng) {
    if (!eng) return;
    octans_engine_drop_listeners(eng);
    octans_engine_stop_barracuda(eng);
    if (eng->barracuda_mutex) CloseHandle(eng->barracuda_mutex);
    free(eng->barracuda_receivers);
    if (eng->poll_mutex) {
        CloseHandle(eng->poll_mutex);
        eng->poll_mutex = NULL;
    }
    free(eng);
}

static int poll_sc900(octans_engine_t *eng, const proto_entry_t *entry,
                      const octans_hid_info_t *info, uint64_t poll_now_ms,
                      octans_proto_reading_t *out) {
    octans_sc900_session_t *session = NULL;
    const int feature = entry->variant == VAR_INDEP_INCOTT_09;
    for (size_t i = 0; i < OCTANS_MAX_DEVICES; ++i) {
        octans_sc900_session_t *slot = &eng->sc900_sessions[i];
        /* A single path can support both transports. Never mistake a cached
         * Feature reply for a live push and bypass the next scheduled read. */
        if ((slot->next_feature_ms != 0) == feature && wcscmp(slot->path, info->path) == 0) {
            session = slot;
            break;
        }
        if (!slot->path[0] && !session) session = slot;
    }
    if (!session) return 0;
    if (!session->path[0]) {
        wcsncpy(session->path, info->path, 511);
        session->path[511] = L'\0';
    }
    session->seen = 1;
    int cached = 0;
    if (feature) {
        uint64_t now = GetTickCount64();
        if (now >= session->next_feature_ms) {
            session->next_feature_ms = now + 60000u;
            /* Clear stale data on a real timeout, but keep it between active queries. */
            session->latest.valid = octans_proto_query_iface_ex(entry, info,
                eng->ifaces, eng->iface_count, eng->cfg.passive_listen_ms,
                eng->cfg.debug_log, &session->latest);
            session->latest.drop_when_missing = 1;
        } else cached = 1;
        if (!session->latest.valid) return 0;
    } else {
        if (!octans_proto_poll_aula_sc900(entry, info, &session->dev, &session->latest))
            return 0;
        if (!session->latest.cached_reading) {
            session->sample_ms = poll_now_ms;
        } else {
            int alive = 0;
            if (session->sample_ms &&
                (poll_now_ms <= session->sample_ms ||
                 poll_now_ms - session->sample_ms <= OCTANS_ASLEEP_KEEP_MS)) {
                for (size_t k = 0; k < OCTANS_MAX_DEVICES; ++k) {
                    const octans_device_slot_t *s = &eng->merge.slots[k];
                    if (s->in_use && (strcmp(s->poll_group[0], info->group_key) == 0 ||
                                      strcmp(s->poll_group[1], info->group_key) == 0)) {
                        alive = 1;
                        break;
                    }
                }
            }
            if (!alive) {
                session->latest.valid = 0;
                session->sample_ms = 0;
                return 0;
            }
        }
    }
    *out = session->latest;
    if (cached) out->cached_reading = 1;
    return 1;
}

static octans_input_session_t *find_persistent_session(octans_engine_t *eng,
                                                   const wchar_t *path) {
    octans_input_session_t *session = NULL;
    for (size_t i = 0; i < OCTANS_MAX_DEVICES; ++i) {
        octans_input_session_t *slot = &eng->input_sessions[i];
        if (wcscmp(slot->path, path) == 0) {
            session = slot;
            break;
        }
        if (!slot->path[0] && !session) session = slot;
    }
    if (!session) return NULL;
    if (!session->path[0]) {
        wcsncpy(session->path, path, 511);
        session->path[511] = L'\0';
    }
    session->seen = 1;
    return session;
}

/* Keep a read-only handle so infrequent A83 Air / VT7 V2 events survive the gap
 * between polls. No background thread, writes or shorter poll interval. */
static int poll_rapoo_events(octans_engine_t *eng, const proto_entry_t *entry,
                      const octans_hid_info_t *info, octans_proto_reading_t *out) {
    octans_input_session_t *slot = find_persistent_session(eng, info->path);
    if (!slot) return 0;
    octans_hid_dev_t *dev = &slot->dev;
    if (!dev->can_read) {
        if (octans_hid_open(info->path, 0, 1, dev) < 0) return 0;
        if (!dev->can_read || dev->input_len != info->input_len) {
            octans_hid_close(dev);
            return 0;
        }
    }
    octans_proto_init_reading_from_entry(entry, info, out);
    uint8_t buf[64];
    if (dev->input_len > sizeof(buf)) { octans_hid_close(dev); return 0; }
    const int mouse = entry->variant == VAR_RAPOO_MOUSE_R7;
    const int push_only = octans_rapoo_v2_push(info->vid, info->pid);
    if (mouse && !push_only && octans_hid_get_input_report(dev, 7, buf, dev->input_len) > 0 &&
        octans_proto_parse_rapoo(buf, dev->input_len, entry->variant, out)) {
        if (octans_rapoo_vt3(info->pid)) out->conn = entry->conn;
        /* InputReport is the current snapshot. Discard buffered older events. */
        if (slot->initialized) octans_hid_drain(dev, 32);
        slot->initialized = 1;
        return 1;
    }
    for (int i = 0; i < 32; ++i) {
        uint32_t wait = i || slot->initialized ? 2u : (mouse ? 800u : 120u);
        int n = octans_hid_read_input(dev, buf, sizeof(buf), wait);
        slot->initialized = 1;
        if (n < 0) { octans_hid_close(dev); slot->initialized = 0; break; }
        if (!n) break;
        if (push_only) octans_parse_rapoo_v2_push(buf, (size_t)n, out);
        else if (!mouse || buf[0] == 7) octans_proto_parse_rapoo(buf, (size_t)n, entry->variant, out);
    }
    if (out->valid && mouse && octans_rapoo_vt3(info->pid)) out->conn = entry->conn;
    return out->valid;
}

static int try_poll_lock(HANDLE mutex, DWORD timeout_ms) {
    if (!mutex) return 0;
    const DWORD result = WaitForSingleObject(mutex, timeout_ms);
    return result == WAIT_OBJECT_0 || result == WAIT_ABANDONED;
}

static void notify_devices(octans_engine_t *eng) {
    if (!eng->cfg.ui_notify) return;
    octans_device_view_t views[OCTANS_MAX_DEVICES];
    size_t count = octans_merge_export(&eng->merge, views, OCTANS_MAX_DEVICES);
    eng->cfg.ui_notify(views, count);
}

static int scan_invalid(octans_engine_t *eng) {
    return octans_hid_paused() ||
           eng->scanning_generation != InterlockedCompareExchange(&eng->generation, 0, 0);
}

/* Preview only live samples on a disposable copy. The worker still owns one
 * complete merge, one set of deadlines and one final notification per poll. */
static void preview_live(octans_engine_t *eng, const octans_proto_reading_t *readings,
                            size_t count, size_t *shown) {
    if (count <= *shown || scan_invalid(eng)) return;
    octans_proto_reading_t live[64];
    size_t n = 0;
    for (size_t i = 0; i < count; ++i) {
        const octans_proto_reading_t *r = readings+i;
        if (!octans_reading_is_live(r)) continue;
        /* Same-model IDs are assigned in the original merge order. Do not
         * expose another unit's alias, hidden state or pin in priority order. */
        int ambiguous = 0;
        for (size_t k = 0; r->vid && r->poll_group[0] && k < eng->iface_count; ++k) {
            const octans_hid_info_t *h = eng->ifaces+k;
            if (h->vid == r->vid && h->pid == r->pid && strcmp(h->group_key, r->poll_group)) {
                ambiguous = 1;
                break;
            }
        }
        if (!ambiguous) live[n++] = *r;
    }
    if (n <= *shown) return;
    octans_merge_state_t preview = eng->merge;
    octans_merge_apply_preview(&preview, live, n, GetTickCount64());
    octans_device_view_t views[OCTANS_MAX_DEVICES];
    size_t total = octans_merge_export(&preview, views, ARRAYSIZE(views));
    const uint8_t kind = eng->initial_poll_done ? OCTANS_PREVIEW_ARRIVAL : OCTANS_PREVIEW_STARTUP;
    for (size_t i = 0; i < total; ++i) views[i].startup_preview = kind;
    if (total && !scan_invalid(eng)) eng->cfg.ui_notify(views, total);
    *shown = n;
}

static void create_barracuda_mutex(octans_engine_t *eng) {
    if (!eng->barracuda_mutex) {
        eng->barracuda_mutex = CreateMutexW(NULL, FALSE, L"Local\\OctansBarracudaHidMutex");
    }
}

static void register_barracuda(octans_engine_t *eng, const proto_entry_t *entry,
                               const octans_hid_info_t *info) {
    create_barracuda_mutex(eng);
    if (!eng->barracuda_mutex) return;
    if (!eng->barracuda_receivers) {
        eng->barracuda_receivers = calloc(OCTANS_MAX_DEVICES, sizeof(*eng->barracuda_receivers));
        if (!eng->barracuda_receivers) return;
    }

    octans_proto_reading_t reading;
    octans_proto_razer_race_reading(entry, info, &reading);
    octans_barracuda_receiver_t *free_receiver = NULL;
    for (size_t i = 0; i < OCTANS_MAX_DEVICES; ++i) {
        octans_barracuda_receiver_t *receiver = &eng->barracuda_receivers[i];
        if (strcmp(receiver->reading.stable_id, reading.stable_id) == 0) {
            receiver->iface = info;
            return;
        }
        if (!receiver->reading.stable_id[0] && !free_receiver) free_receiver = receiver;
    }
    if (free_receiver) {
        free_receiver->reading = reading;
        free_receiver->iface = info;
        free_receiver->baseline = -1;
    }
}

/* The Barracuda mutex also excludes custom rules for this receiver while restoring mode. */
static void close_barracuda_capture(octans_engine_t *eng) {
    octans_proto_razer_race_close(&eng->barracuda_capture);
    eng->barracuda_active = NULL;
    ReleaseMutex(eng->barracuda_mutex);
}

void octans_engine_stop_barracuda(octans_engine_t *eng) {
    if (eng->barracuda_active) close_barracuda_capture(eng);
}

static octans_barracuda_receiver_t *next_barracuda(const octans_engine_t *eng) {
    octans_barracuda_receiver_t *next = NULL;
    if (!eng->barracuda_receivers) return NULL;
    for (size_t i = 0; i < OCTANS_MAX_DEVICES; ++i) {
        octans_barracuda_receiver_t *receiver = &eng->barracuda_receivers[i];
        if (receiver->iface && (!next || receiver->next_scan_ms < next->next_scan_ms))
            next = receiver;
    }
    return next;
}

uint32_t octans_engine_barracuda_wait(const octans_engine_t *eng, uint32_t normal_wait_ms) {
    const octans_barracuda_receiver_t *receiver = eng->barracuda_active;
    if (!receiver) receiver = next_barracuda(eng);
    if (!receiver) return normal_wait_ms;
    uint64_t due_ms = eng->barracuda_active ? eng->barracuda_step_ms : receiver->next_scan_ms;
    if (eng->barracuda_retry_ms > due_ms) due_ms = eng->barracuda_retry_ms;
    const uint64_t now_ms = GetTickCount64();
    if (due_ms <= now_ms) return 0u;
    const uint64_t wait_ms = due_ms - now_ms;
    return wait_ms < normal_wait_ms ? (uint32_t)wait_ms : normal_wait_ms;
}

static void service_barracuda(octans_engine_t *eng, unsigned sample_limit) {
    const uint64_t now_ms = GetTickCount64();
    if (octans_hid_paused() || octans_engine_barracuda_wait(eng, UINT32_MAX) != 0u) return;
    octans_barracuda_receiver_t *receiver = eng->barracuda_active;
    if (!receiver) receiver = next_barracuda(eng);
    if (!try_poll_lock(eng->poll_mutex, 0u)) {
        eng->barracuda_retry_ms = now_ms + 100u;
        return;
    }
    if (!eng->barracuda_active) {
        if (!try_poll_lock(eng->barracuda_mutex, 0u)) {
            eng->barracuda_retry_ms = now_ms + 100u;
            ReleaseMutex(eng->poll_mutex);
            return;
        }
        receiver->next_scan_ms = now_ms + interval_for(eng, receiver->reading.stable_id);
        eng->barracuda_deadline_ms = now_ms + 7000u;
        eng->barracuda_active = receiver;
    }

    const int ready = eng->barracuda_capture.dev.can_read ||
                      (receiver->iface && octans_proto_razer_race_open(&eng->barracuda_capture, receiver->iface));
    const uint32_t delay = ready && now_ms < eng->barracuda_deadline_ms
        ? octans_proto_razer_race_step(&eng->barracuda_capture, sample_limit) : UINT32_MAX;
    const uint64_t finished_ms = GetTickCount64();
    if (octans_hid_paused()) {
        /* Keep the receiver reserved until the worker can restore it on resume. */
        ReleaseMutex(eng->poll_mutex);
        return;
    }
    if (delay == UINT32_MAX) {
        const int valid = octans_proto_razer_race_finish(&eng->barracuda_capture, &receiver->baseline,
                                                        &receiver->charging, &receiver->weak_seen,
                                                        &receiver->reading);
        receiver->last_read_ms = valid ? finished_ms : 0;
        close_barracuda_capture(eng);
        ReleaseMutex(eng->poll_mutex);
        octans_merge_apply_barracuda(&eng->merge, &receiver->reading, finished_ms);
        notify_devices(eng);
    } else {
        eng->barracuda_step_ms = finished_ms + delay;
        ReleaseMutex(eng->poll_mutex);
    }
}

void octans_engine_service_barracuda(octans_engine_t *eng) {
    service_barracuda(eng, 7u);
}

/* A headless scan uses one settling sample, without a multi-sample charging estimate. */
static void read_barracuda_headless(octans_engine_t *eng) {
    unsigned remaining = OCTANS_MAX_DEVICES;
    const uint64_t deadline = GetTickCount64() + 1500u;
    while (remaining-- && octans_engine_barracuda_wait(eng, UINT32_MAX) == 0u &&
           GetTickCount64() < deadline) {
        service_barracuda(eng, 1u);
        while (eng->barracuda_active) {
            if (octans_hid_paused()) return;
            uint32_t delay = octans_engine_barracuda_wait(eng, UINT32_MAX);
            if (GetTickCount64() + delay >= deadline) {
                octans_engine_stop_barracuda(eng);
                return;
            }
            if (delay) Sleep(delay);
            service_barracuda(eng, 1u);
        }
    }
}

static void poll_user_rules_pass(octans_engine_t *eng,
                                 const uint8_t *modes, int want_auto,
                                 int is_initial_poll,
                                 int *group_hit,
                                 octans_proto_reading_t *readings,
                                 size_t *rcount) {
    for (size_t i = 0; i < eng->iface_count && *rcount < 64; ++i) {
        const octans_hid_info_t *info = &eng->ifaces[i];
        if (info->vid == 0u || group_hit[i] || modes[i] || octans_fa09_passive(eng->keyboard_policy[i])) continue;
        for (size_t u = 0; u < eng->user_rule_count && *rcount < 64; ++u) {
            if ((eng->user_rules[u].is_auto ? 1 : 0) != want_auto) continue;
            if (!octans_user_rule_matches_iface(&eng->user_rules[u], info)) continue;
            if (want_auto && !octans_broad_rule_allowed(&eng->user_rules[u], eng->ifaces,
                                                         eng->iface_count, i)) continue;
            const int is_barracuda = octans_proto_is_barracuda_dongle(info);
            if (is_barracuda) {
                if (eng->barracuda_active) break;
                create_barracuda_mutex(eng);
                if (!try_poll_lock(eng->barracuda_mutex, 0u)) break;
            }
            octans_proto_reading_t r;
            int ok = octans_user_rule_query_iface(&eng->user_rules[u], info,
                                                  eng->cfg.passive_listen_ms, &r, NULL, 0, NULL);
            if (!ok && is_initial_poll) {
                Sleep(120);
                ok = octans_user_rule_query_iface(&eng->user_rules[u], info,
                                                  eng->cfg.passive_listen_ms, &r, NULL, 0, NULL);
            }
            if (is_barracuda) ReleaseMutex(eng->barracuda_mutex);
            POLL_TRACE(info->group_key, "RULE kind=%s MI=%d UP=%04X:%04X result=%s",
                       want_auto ? "auto" : "user", info->interface_num, info->usage_page, info->usage,
                       ok ? "matched" : "no_valid_reading");
            if (ok) {
                strcpy(r.poll_group, info->group_key);
                readings[(*rcount)++] = r;
                for (size_t k = 0; k < eng->iface_count; ++k) {
                    if (strcmp(eng->ifaces[k].group_key, info->group_key) == 0) {
                        group_hit[k] = 1;
                    }
                }
                if (eng->cfg.debug_log) {
                    fprintf(stderr, "[octans] rule hit %04X:%04X tag=%s batt=%d%%\n",
                            info->vid, info->pid, r.source_tag, (int)r.battery_percent);
                }
                break;
            }
        }
    }
}

static int dead_group_index(char groups[OCTANS_MAX_DEVICES][64], const char *group_key) {
    if (!groups || !group_key || !group_key[0]) return -1;
    for (size_t i = 0; i < OCTANS_MAX_DEVICES; ++i) {
        if (groups[i][0] && strcmp(groups[i], group_key) == 0) {
            return (int)i;
        }
    }
    return -1;
}

/* Exponential backoff for failed probes: 30s, 60s, 120s, 240s, then capped at 5 minutes.
 * Manual refresh always bypasses (checked by callers), so a user action retries immediately
 * while background polls can never recreate the #138 LED-flicker write storm. */
static uint64_t dead_group_backoff_ms(uint8_t fails) {
    uint32_t step = (fails >= 5u) ? 300000u : (30000u << fails);
    if (step > 300000u) step = 300000u;
    return (uint64_t)step;
}

static void dead_group_add(char groups[OCTANS_MAX_DEVICES][64], uint64_t next_ms[OCTANS_MAX_DEVICES],
                           uint8_t fails[OCTANS_MAX_DEVICES], const char *group_key, uint64_t now_ms) {
    if (!groups || !group_key || !group_key[0]) return;
    int idx = dead_group_index(groups, group_key);
    if (idx >= 0) {
        uint8_t f = fails ? fails[idx] : 0u;
        if (f < 250u) ++f;
        if (fails) fails[idx] = f;
        if (next_ms) next_ms[idx] = now_ms + dead_group_backoff_ms(f);
        return;
    }
    for (size_t i = 0; i < OCTANS_MAX_DEVICES; ++i) {
        if (!groups[i][0]) {
            strncpy(groups[i], group_key, 63);
            groups[i][63] = '\0';
            if (fails) fails[i] = 0u;
            if (next_ms) next_ms[i] = now_ms + dead_group_backoff_ms(0u);
            return;
        }
    }
}

static int dead_group_muted(char groups[OCTANS_MAX_DEVICES][64], uint64_t next_ms[OCTANS_MAX_DEVICES],
                            const char *group_key, uint64_t now_ms) {
    int idx = dead_group_index(groups, group_key);
    if (idx < 0) return 0;
    if (!next_ms) return 1;
    return now_ms < next_ms[idx];
}

static void dead_group_clear_slot(char groups[OCTANS_MAX_DEVICES][64], uint64_t next_ms[OCTANS_MAX_DEVICES],
                                  uint8_t fails[OCTANS_MAX_DEVICES], size_t i) {
    groups[i][0] = '\0';
    if (next_ms) next_ms[i] = 0;
    if (fails) fails[i] = 0;
}

static void dead_group_remove(char groups[OCTANS_MAX_DEVICES][64], uint64_t next_ms[OCTANS_MAX_DEVICES],
                              uint8_t fails[OCTANS_MAX_DEVICES], const char *group_key) {
    if (!groups || !group_key || !group_key[0]) return;
    for (size_t i = 0; i < OCTANS_MAX_DEVICES; ++i) {
        if (groups[i][0] && strcmp(groups[i], group_key) == 0) {
            dead_group_clear_slot(groups, next_ms, fails, i);
        }
    }
}

static void dead_group_prune_absent(const octans_engine_t *eng, char groups[OCTANS_MAX_DEVICES][64],
                                    uint64_t next_ms[OCTANS_MAX_DEVICES], uint8_t fails[OCTANS_MAX_DEVICES]) {
    if (!eng || !groups) return;
    for (size_t i = 0; i < OCTANS_MAX_DEVICES; ++i) {
        if (!groups[i][0]) continue;
        int present = 0;
        for (size_t k = 0; k < eng->iface_count; ++k) {
            if (strcmp(eng->ifaces[k].group_key, groups[i]) == 0) {
                present = 1;
                break;
            }
        }
        if (!present) dead_group_clear_slot(groups, next_ms, fails, i);
    }
}

/* #157 retains the HID identity and connection. #180/#186 share a generic Xbox PID. */
static void poll_gamepad_fallback(const octans_engine_t *eng, const int *claimed,
                                  octans_proto_reading_t *readings, size_t *count) {
    const octans_hid_info_t *pad = NULL;
    for (size_t i = 0; i < eng->iface_count; ++i) {
        const octans_hid_info_t *h = &eng->ifaces[i];
        if (h->usage_page != 1 || h->usage != 5) continue;
        if (pad || h->is_bluetooth) return;
        if (h->vid == 0x045E && h->pid == 0x028E && !claimed[i] &&
            h->input_len == 15 && !h->output_len && !h->feature_len &&
            (!_wcsicmp(h->product, L"Controller (Flydigi Direwolf 3)") ||
             !_wcsicmp(h->product, L"Controller (Flydigi Direwolf)") ||
             !_wcsicmp(h->product, L"Controller (XBOX 360 For Windows Controller)"))) pad = h;
        else if (h->vid == 0x04B5 && h->pid == 0x2413 && h->interface_num == 0) pad = h;
        else return;
    }
    if (!pad) return;
    octans_proto_reading_t *r = NULL;
    for (size_t i = 0; i < *count; ++i) {
        octans_proto_reading_t *item = &readings[i];
        if (item->kind != OCTANS_DEV_GAMEPAD) continue;
        if (r || item->vid != 0x04B5 || item->pid != 0x2413 || item->battery_percent >= 0 ||
            !item->valid || item->asleep || item->offline ||
            _wcsicmp(item->name, L"Flydigi Direwolf")) return;
        r = item;
    }
    if ((pad->vid == 0x04B5) != (r != NULL)) return;
    octans_pad_report_t report;
    int found = octans_pad_report(pad->vid, pad->pid, &report);
    POLL_TRACE(pad->group_key, "WGI fallback found=%d percent=%d status=%d accepted=%d",
               found, found ? report.percent : -1, found ? report.status : -1,
               found && (!r || report.percent));
    if (eng->cfg.debug_log)
        fprintf(stderr, "[octans] Windows.Gaming.Input %04X:%04X batt=%d%% status=%d\n",
                pad->vid, pad->pid, found ? report.percent : -1, found ? report.status : 0);
    if (!found || (r && !report.percent)) return;
    if (!r) {
        r = &readings[(*count)++];
        octans_reading_init(r);
        r->vid = pad->vid;
        r->pid = pad->pid;
        r->kind = OCTANS_DEV_GAMEPAD;
        r->valid = r->drop_when_missing = 1;
        r->conn = report.wireless ? OCTANS_CONN_DONGLE_24G : OCTANS_CONN_UNKNOWN;
        wcscpy(r->name, pad->product);
        wcscpy(r->brand, wcsstr(pad->product, L"Flydigi") ? L"Flydigi" : L"Xbox / XInput");
        strcpy(r->poll_group, pad->group_key);
        snprintf(r->stable_id, sizeof(r->stable_id), "wgi:%.59s", pad->group_key);
        strcpy(r->source_tag, "wgi");
    }
    r->battery_percent = (int8_t)report.percent;
    r->power_state = report.status == 1 ? OCTANS_PWR_DISCHARGING :
                     report.percent == 100 ? OCTANS_PWR_FULL :
                     report.status == 3 ? OCTANS_PWR_CHARGING : OCTANS_PWR_UNKNOWN;
}

static void resolve_preferences(octans_engine_t *eng) {
    /* Pinning affects latency only. Never synthesize pins from recognition. */
    uint64_t pins[16];
    size_t n = 0;
    wchar_t list[1024];
    GetPrivateProfileStringW(L"UI", L"PinnedIds", L"", list, ARRAYSIZE(list), eng->ini_path);
    for (wchar_t *id = list, *next; id && *id && n < ARRAYSIZE(pins); id = next) {
        next = wcschr(id, L',');
        if (next) *next++ = 0;
        char utf8[64];
        if (WideCharToMultiByte(CP_UTF8, 0, id, -1, utf8, 64, NULL, NULL))
            pins[n++] = octans_history_view(utf8);
    }
    for (size_t i = 0; i < eng->iface_count; ++i) {
        eng->preferred[i] = eng->keyboard_policy[i] == FA09_DEFAULT
            ? octans_history_preferred(&eng->history, eng->ifaces, eng->iface_count, i,
                                       g_protocols, g_protocols_count) : 0;
        eng->pinned[i] = 0;
        if (!eng->preferred[i] || !n) continue;
        uint64_t view = octans_history_lookup(&eng->history, eng->ifaces, eng->iface_count, i);
        for (size_t k = 0; k < n; ++k)
            if (view && pins[k] == view) eng->pinned[i] = 1;
    }
}

/* Preserve the original merge order (including two receivers of the same
 * model) even when the successful queries ran in a different order. */
static void restore_reading_order(octans_proto_reading_t *readings, uint8_t *order,
                                  size_t start, size_t end) {
    for (size_t i = start + 1; i < end; ++i) {
        if (order[i-1] <= order[i]) continue;
        octans_proto_reading_t r = readings[i];
        uint8_t idx = order[i];
        size_t j = i;
        while (j > start && order[j-1] > idx) {
            order[j] = order[j-1];
            readings[j] = readings[j-1];
            --j;
        }
        order[j] = idx;
        readings[j] = r;
    }
}

void octans_engine_invalidate_scan(octans_engine_t *eng) {
    if (eng) InterlockedIncrement(&eng->generation);
}

void octans_engine_note_arrival(octans_engine_t *eng, const wchar_t *path) {
    if (!eng || !path || !*path) return;
    uint64_t key = octans_hotplug_path_key(path);
    AcquireSRWLockExclusive(&eng->arrival_lock);
    size_t i = 0;
    while (i < eng->arrival_count && eng->arrivals[i] != key) ++i;
    if (i == eng->arrival_count && i < ARRAYSIZE(eng->arrivals))
        eng->arrivals[eng->arrival_count++] = key;
    ReleaseSRWLockExclusive(&eng->arrival_lock);
}

/* Windows can reuse the same paths on rapid reconnection. Invalidate
 * only the group which actually arrived, including its sibling collections.
 * Keep the hints through aborted enumeration, up to a committed snapshot. */
static void mark_arrivals(octans_engine_t *eng, uint8_t *added) {
    AcquireSRWLockShared(&eng->arrival_lock);
    for (size_t i = 0; eng->arrival_count && i < eng->iface_count; ++i) {
        if (added[i]) continue;
        uint64_t key = octans_hotplug_path_key(eng->ifaces[i].path);
        for (size_t j = 0; j < eng->arrival_count; ++j) {
            if (eng->arrivals[j] != key) continue;
            for (size_t k = 0; k < eng->iface_count; ++k)
                if (!strcmp(eng->ifaces[i].group_key, eng->ifaces[k].group_key)) added[k] = 1;
            break;
        }
    }
    ReleaseSRWLockShared(&eng->arrival_lock);
}

static int topology_contains(const octans_engine_t *eng, uint64_t group, uint64_t signature) {
    for (size_t j = 0; j < eng->topology_count; ++j)
        if (eng->topology[j].group == group && (!signature || eng->topology[j].signature == signature))
            return 1;
    return 0;
}

/* Check both buses. A newly attached charging cable can change a receiver
 * card even if that receiver's own path hasn't changed. */
static int affected_slot(const octans_engine_t *eng, const octans_device_slot_t *s,
                         const uint8_t *added) {
    if (s->view.conn == OCTANS_CONN_BLUETOOTH || !strcmp(s->poll_group[0], "xinput")) return 1;
    for (unsigned bus = 0; bus < 2; ++bus) {
        const char *group = s->poll_group[bus];
        if (!*group) continue;
        size_t k = 0;
        while (k < eng->iface_count && strcmp(group, eng->ifaces[k].group_key)) ++k;
        if (k < eng->iface_count) {
            /* The previous inventory may be empty after unplug. The sleeping
             * card still remembers its old group and must not defer a return. */
            if (added[k]) return 1;
        } else if (topology_contains(eng, octans_history_view(group), 0)) return 1;
    }
    for (size_t k = 0; k < eng->iface_count; ++k) {
        const octans_hid_info_t *h = &eng->ifaces[k];
        if (!added[k]) continue;
        if (s->view.vid == h->vid && s->view.pid != h->pid) return 1;
        int role = octans_vxe_compx_role(s->view.vid, s->view.pid);
        if (role && role == -octans_vxe_compx_role(h->vid, h->pid)) return 1;
    }
    return 0;
}

static uint64_t matched_view(const octans_engine_t *eng, size_t index) {
    const octans_hid_info_t *h = eng->ifaces+index;
    unsigned channel = h->vid == 0x0B05u && h->pid == 0x1ACEu ? h->usage_page : 0;
    for (size_t j = 0; j < OCTANS_MAX_DEVICES; ++j) {
        const octans_device_slot_t *s = &eng->merge.slots[j];
        if (!s->in_use || s->poll_deferred) continue;
        for (unsigned bus = 0; bus < 2; ++bus)
            if (s->poll_channel[bus] == channel && !strcmp(h->group_key, s->poll_group[bus]))
                return octans_history_view(s->view.id);
    }
    return 0;
}

enum { POLL_NORMAL, POLL_HOTPLUG, POLL_RECHECK };

static int poll_devices(octans_engine_t *eng, int force_rescan, int manual, int reason) {
    if (!eng) return OCTANS_ERR_INVALID_ARG;

    if (octans_hid_paused()) return OCTANS_ERR_IO;
    size_t shown = 0;
    eng->scanning_generation = InterlockedCompareExchange(&eng->generation, 0, 0);
    /* Serialize HID/BT hardware polling across Octans.exe and octans-cli.exe to prevent report contention. */
    if (eng->poll_mutex) {
        DWORD wr = octans_hid_wait(eng->poll_mutex, 5000u);
        if (wr != WAIT_OBJECT_0 && wr != WAIT_ABANDONED) {
            if (eng->cfg.debug_log) fprintf(stderr, "[octans] could not acquire HID poll mutex\n");
            return (wr == WAIT_TIMEOUT) ? OCTANS_ERR_TIMEOUT : OCTANS_ERR_IO;
        }
    }

    if (scan_invalid(eng)) goto interrupted;
    /* The first poll after logon can race receiver wake-up: the interface is
     * present, but the first vendor query times out. Retry known auto-rule
     * devices once before concluding they are absent. */
    int is_initial_poll = !eng->initial_poll_done;

    int hp_changed = octans_hotplug_changed(&eng->hotplug);
    const int full = force_rescan || is_initial_poll;
    const int enumerate = full || hp_changed || eng->incomplete || reason == POLL_HOTPLUG ||
                          (eng->metadata_pending && (reason == POLL_RECHECK ||
                                                     GetTickCount64() >= eng->metadata_retry_ms));
    const int retry_missing = reason == POLL_RECHECK && eng->startup_miss_count;
    if (!enumerate && reason == POLL_RECHECK && !retry_missing) {
        if (eng->poll_mutex) ReleaseMutex(eng->poll_mutex);
        return OCTANS_OK;
    }
    uint8_t added[OCTANS_MAX_HID_IFACES] = {0};
    uint64_t signatures[OCTANS_MAX_HID_IFACES];
    if (enumerate) {
        /* Receiver pointers refer into the inventory about to be overwritten.
         * No background transaction may open a replacement interface if the
         * enumeration is interrupted before the registration pass. */
        if (eng->barracuda_receivers)
            for (size_t i = 0; i < OCTANS_MAX_DEVICES; ++i) eng->barracuda_receivers[i].iface = NULL;
        int complete;
        memset(eng->iface_cache, 0, sizeof(eng->iface_cache));
        memset(eng->k98_pro, 0, sizeof(eng->k98_pro));
        eng->iface_count = octans_hid_enumerate_checked(eng->ifaces, OCTANS_MAX_HID_IFACES, &complete);
        eng->incomplete = !complete;
        if (scan_invalid(eng) || (!complete && !eng->iface_count)) goto interrupted;
        if (full) octans_broad_cache_clear(&eng->broad_cache);
        /* Retry transient metadata errors on the next scheduled poll. A
         * permanently inaccessible collection must not reopen all HID devices
         * every 15 seconds. A new arrival always gets a fresh chance. */
        eng->metadata_retry_ms = eng->metadata_pending && !hp_changed && reason != POLL_HOTPLUG
                               ? GetTickCount64() + OCTANS_MAX_POLL_INTERVAL_MS : 0;
        eng->metadata_pending = 0;
        for (size_t i = 0; i < eng->iface_count; ++i) {
            const char *group = eng->ifaces[i].group_key;
            if (eng->ifaces[i].open_error || !eng->ifaces[i].usage_page) eng->metadata_pending = 1;
            signatures[i] = octans_group_signature(eng->ifaces, eng->iface_count, i);
            added[i] = !topology_contains(eng, octans_history_view(group), signatures[i]);
        }
        mark_arrivals(eng, added);
        octans_kbd_activity_sync(eng->ifaces, eng->iface_count, added);
        for (size_t i = 0; i < eng->iface_count; ++i) {
            if (!added[i]) continue;
            const octans_hid_info_t *h = eng->ifaces+i;
            octans_broad_cache_forget(&eng->broad_cache, h->group_key);
            /* Fast unplug/replug can reuse the exact path with a dead handle. */
            for (size_t j = 0; j < OCTANS_MAX_DEVICES; ++j) {
                octans_sc900_session_t *sc = eng->sc900_sessions+j;
                octans_input_session_t *input = eng->input_sessions+j;
                if (sc->path[0] && !wcscmp(sc->path, h->path)) {
                    octans_hid_close(&sc->dev);
                    memset(sc, 0, sizeof(*sc));
                }
                if (input->path[0] && !wcscmp(input->path, h->path)) {
                    octans_hid_close(&input->dev);
                    memset(input, 0, sizeof(*input));
                }
            }
        }
        dead_group_prune_absent(eng, eng->dead_fa09_groups, eng->dead_fa09_next_ms, eng->dead_fa09_fails);
        dead_group_prune_absent(eng, eng->dead_wired_258a_groups, eng->dead_wired_next_ms, eng->dead_wired_fails);
        octans_proto_classify_fa09(eng->ifaces, eng->iface_count, eng->keyboard_policy);
        for (size_t i = 0; i < eng->iface_count; ++i) {
            const octans_hid_info_t *info = eng->ifaces+i;
            if (!octans_proto_hi75_guard(info, eng->ifaces, eng->iface_count)) continue;
            for (size_t k = 0; k < eng->iface_count; ++k)
                if (!strcmp(info->group_key, eng->ifaces[k].group_key))
                    eng->keyboard_policy[k] = FA09_SKIP;
        }
        octans_proto_hecate_g5_max_wake_sync(eng->ifaces, eng->iface_count);
        resolve_preferences(eng);
        if (eng->cfg.debug_log) {
            fprintf(stderr, "[octans] enumerated %zu HID interface(s)\n", eng->iface_count);
        }
    }

    octans_proto_reading_t readings[64];
    size_t rcount = 0;

    uint8_t quiet[OCTANS_MAX_HID_IFACES] = {0};
    int group_hit[OCTANS_MAX_HID_IFACES];
    memset(group_hit, 0, sizeof(group_hit));
    const uint64_t poll_now_ms = GetTickCount64();
#ifdef OCTANS_DIAG_OBSERVER
    observe_poll_begin(eng);
    uint32_t previous_slots = 0;
#endif
    const int discovery_due = full || poll_now_ms >= eng->discovery_due_ms;
    uint16_t routes[OCTANS_MAX_HID_IFACES] = {0};
    uint8_t modes[OCTANS_MAX_HID_IFACES] = {0};
    const int previewing = is_initial_poll && !manual && eng->cfg.ui_notify;
    const octans_merge_state_t *schedule = !full || eng->incomplete ? &eng->merge : NULL;
    for (size_t i = 0; i < OCTANS_MAX_DEVICES; ++i) {
        octans_device_slot_t *s = &eng->merge.slots[i];
        int mode = s->in_use ? query_mode_for(eng, s) : QUERY_AUTO;
        if (mode) {
            int allowed = 0, blocked = 0, known_allowed = 0, known_blocked = 0;
            for (unsigned bus = 0; bus < 2; ++bus) {
                if (!s->poll_protocol[bus] || !s->poll_group[bus][0]) continue;
                int permit = query_allowed(mode, &g_protocols[s->poll_protocol[bus] - 1]);
                known_allowed |= permit;
                known_blocked |= !permit;
                for (size_t j = 0; j < eng->iface_count; ++j) {
                    const octans_hid_info_t *h = eng->ifaces + j;
                    unsigned channel = h->vid == 0x0B05u && h->pid == 0x1ACEu ? h->usage_page : 0;
                    if (channel != s->poll_channel[bus] || strcmp(h->group_key, s->poll_group[bus])) continue;
                    modes[j] = (uint8_t)mode;
                    routes[j] = s->poll_protocol[bus];
                    allowed |= permit;
                    blocked |= !permit;
                }
            }
            /* A silent allowed route still ages normally. A held card must
             * disappear when its last receiver is confirmed unplugged. */
            int present = allowed || blocked;
            if (!present && enumerate && !eng->incomplete && known_blocked &&
                (!known_allowed || s->hold_query)) s->drop_when_missing = 1;
            s->hold_query = blocked && !allowed;
        } else {
            s->hold_query = 0;
        }
        s->poll_deferred = schedule && s->in_use && poll_now_ms < s->poll_due_ms &&
                           !(enumerate && affected_slot(eng, s, added));
        if (s->in_use && eng->incomplete) {
            for (unsigned bus = 0; bus < 2; ++bus) {
                const char *group = s->poll_group[bus];
                if (!*group || !topology_contains(eng, octans_history_view(group), 0)) continue;
                size_t k = 0;
                while (k < eng->iface_count && strcmp(group, eng->ifaces[k].group_key)) ++k;
                if (k == eng->iface_count) s->poll_deferred = 1;
            }
        }
#ifdef OCTANS_DIAG_OBSERVER
        if (poll_session && s->in_use) {
            previous_slots |= 1u << i;
            observe_cache(s, "before", poll_now_ms);
        }
#endif
    }
    /* An unrelated hotplug must not re-query sleeping or unknown HID groups.
     * Keep checking independent receiver channels at the discovery deadline. */
    uint8_t query[OCTANS_MAX_HID_IFACES] = {0};
    for (size_t i = 0; i < eng->iface_count; ++i) {
        const octans_hid_info_t *info = &eng->ifaces[i];
        query[i] = discovery_due || added[i] || octans_proto_is_barracuda_dongle(info);
        if (retry_missing && !query[i]) {
            uint64_t group = octans_history_view(info->group_key);
            for (size_t k = 0; k < eng->startup_miss_count; ++k)
                if (eng->startup_miss[k] == group) query[i] = 1;
        }
        for (size_t k = 0; !query[i] && k < OCTANS_MAX_DEVICES; ++k) {
            const octans_device_slot_t *s = eng->merge.slots+k;
            if (!s->in_use || s->poll_deferred) continue;
            if (!strcmp(s->poll_group[0], info->group_key) ||
                !strcmp(s->poll_group[1], info->group_key)) query[i] = 1;
        }
        unsigned channel = info->vid == 0x0B05u && info->pid == 0x1ACEu ? info->usage_page : 0;
        if (!query[i] || octans_merge_deferred(schedule, info->group_key, channel)) {
            POLL_TRACE(info->group_key, "POLL MI=%d UP=%04X:%04X skipped=interval",
                       info->interface_num, info->usage_page, info->usage);
            group_hit[i] = 1;
            /* A paired keyboard and mouse can have different polling intervals. */
            if (query[i] && rcount < 64 && octans_razer_dual_receiver(info) &&
                !octans_merge_deferred(schedule, info->group_key, 1) &&
                octans_razer_query_peer(info, &readings[rcount])) ++rcount;
            /* Keep passive input readers alive without issuing a request. */
            for (size_t k = 0; k < OCTANS_MAX_DEVICES; ++k) {
                if (!wcscmp(eng->sc900_sessions[k].path, info->path)) eng->sc900_sessions[k].seen = 1;
                if (!wcscmp(eng->input_sessions[k].path, info->path)) eng->input_sessions[k].seen = 1;
            }
            continue;
        }
        if (modes[i] && !query_allowed(modes[i], &g_protocols[routes[i]-1])) {
            query[i] = 0;
            group_hit[i] = 1;
            continue;
        }
        /* #239: skip the whole physical receiver before any saved rule,
         * built-in or broad scan. Startup, actual insertion and manual
         * refresh still get a live query, even after a missed first read. */
        if (!manual && !is_initial_poll && !added[i] &&
            octans_proto_is_write_wake_receiver(info) &&
            octans_kbd_activity_quiet(info->group_key, poll_now_ms)) {
            for (size_t k = 0; k < eng->iface_count; ++k)
                if (!strcmp(info->group_key, eng->ifaces[k].group_key)) group_hit[k] = 1;
            quiet[i] = 1;
            POLL_TRACE(info->group_key, "POLL MI=%d skipped=wake_quiet_idle", info->interface_num);
            continue;
        }
        int rainy = octans_proto_rainy75_guard(info, eng->ifaces, eng->iface_count);
        if (rainy) {
            group_hit[i] = 1;
            POLL_TRACE(info->group_key, "POLL MI=%d UP=%04X:%04X rainy75=%s", info->interface_num,
                       info->usage_page, info->usage, rainy == RAINY_QUERY ? "query" : "guard");
            if (rainy == RAINY_QUERY && rcount < 64 &&
                octans_proto_query_rainy75(info, &readings[rcount])) {
                strcpy(readings[rcount++].poll_group, info->group_key);
            }
            continue;
        }
        /* #39: every Output write on this receiver can turn the keyboard lights on.
         * #132/#138: failed 3554:FA09 / wired 258A probes back off exponentially
         * (30s..5min) instead of staying muted forever; manual refresh always retries now. */
        if (eng->keyboard_policy[i] == FA09_SKIP ||
            octans_proto_no_power_group(info, eng->ifaces, eng->iface_count) ||
            (!manual && dead_group_muted(eng->dead_fa09_groups, eng->dead_fa09_next_ms,
                                          eng->ifaces[i].group_key, poll_now_ms)) ||
            (!manual && dead_group_muted(eng->dead_wired_258a_groups, eng->dead_wired_next_ms,
                                          eng->ifaces[i].group_key, poll_now_ms)) ||
            (!manual && octans_proto_is_aula_f87v2d_dongle(&eng->ifaces[i]))) {
            group_hit[i] = 1;
            POLL_TRACE(info->group_key, "POLL MI=%d UP=%04X:%04X skipped=%s", info->interface_num,
                       info->usage_page, info->usage,
                       eng->keyboard_policy[i] == FA09_SKIP ? "keyboard_guard" : "policy_or_backoff");
        }
    }

    if (scan_invalid(eng)) goto interrupted;
    /* Priority 0: Manual user rules from devices.ini (auto rules run after built-in tables) */
    poll_user_rules_pass(eng, modes, 0, is_initial_poll, group_hit, readings, &rcount);

    /* First-generation INZONE receivers expose multiple HID collections and
       one serial battery interface. Query once, unless a user rule matched. */
    const char *h9_group = NULL;
    int h9_claimed = 0;
    for (size_t i = 0; i < eng->iface_count; ++i) {
        const octans_hid_info_t *info = &eng->ifaces[i];
        if (info->is_bluetooth || info->vid != 0x054cu || info->pid != 0x0e53u) continue;
        h9_group = info->group_key;
        h9_claimed |= group_hit[i];
        group_hit[i] = 1;
    }
    if (h9_group && !h9_claimed && rcount < 64 && octans_h9_poll(&readings[rcount]))
        strcpy(readings[rcount++].poll_group, h9_group);

    if (scan_invalid(eng)) goto interrupted;
    if (previewing) preview_live(eng, readings, rcount, &shown);
    /* Misiom owns only the HID siblings of the same USB control device. */
    if (rcount < 64)
        rcount += octans_misiom_poll_all(schedule, eng->ifaces, eng->iface_count, group_hit,
                                         readings + rcount, 64u - rcount);

    if (previewing) preview_live(eng, readings, rcount, &shown);
    /* Family 2: Logitech HID++ */
    rcount += octans_hidpp_poll_all(schedule, query, eng->ifaces, eng->iface_count, readings + rcount, 64u - rcount);

    if (previewing) preview_live(eng, readings, rcount, &shown);
    /* Families 3..15: Data-driven protocol table */
    for (size_t i = 0; i < eng->iface_count; ++i) {
        if (eng->ifaces[i].vid == OCTANS_LOGITECH_VID &&
            eng->ifaces[i].pid != 0x0B1Cu &&
            eng->ifaces[i].pid != 0x0AF7u) {
            group_hit[i] = 1;
        }
    }

    uint8_t fa09_failed[OCTANS_MAX_HID_IFACES] = {0};
    uint8_t incott_pending[OCTANS_MAX_HID_IFACES] = {0};
    uint16_t learned[OCTANS_MAX_HID_IFACES] = {0};
    uint8_t attempted[OCTANS_MAX_HID_IFACES] = {0};
    uint8_t order[64];
    size_t pass_start = rcount;
    /* Persistent input, then exact and wildcard passes. Each pass runs
     * pinned, remembered and ordinary groups, in that order. Manual
     * rediscovery deliberately uses the unmodified table. */
    for (int stage = -1; stage < 6 && rcount < 64; ++stage) {
      int pass = stage < 0 ? -1 : stage / 3;
      int priority = stage >= 0 && stage % 3 != 2;
      if (priority && stage % 3 == 0) pass_start = rcount;
      if (scan_invalid(eng)) goto interrupted;
      for (size_t i = 0; i < eng->iface_count && rcount < 64; ++i) {
        const octans_hid_info_t *info = &eng->ifaces[i];
        if (info->vid == 0u || group_hit[i]) continue;
        uint16_t preferred = manual ? 0 : eng->preferred[i];
        if (priority && (!preferred || eng->pinned[i] != (stage % 3 == 0))) continue;
        /* Claim persistent INCOTT/AULA/Lingbao status before any sibling Feature fallback. */
        if (pass < 0 && !octans_proto_is_sc900_passive_iface(info)) {
            continue;
        }
        size_t end = priority ? preferred : g_protocols_count;
        for (size_t p = priority ? preferred - 1u : 0; p < end && rcount < 64; ++p) {
            if (!priority && preferred == p + 1) continue; /* already attempted, even on timeout */
            int is_sc900 = (g_protocols[p].variant == VAR_INDEP_AULA_SC900);
            int is_wild = (octans_dec16(g_protocols[p].pid, 2u) == 0xFFFFu);
            if (pass < 0 ? !is_sc900 : (is_sc900 || is_wild != pass)) continue;
            if (routes[i] && p+1 != routes[i]) continue;
            if (!octans_proto_matches_iface(&g_protocols[p], info)) continue;
            octans_proto_reading_t r;
            attempted[i] = 1;
            int is_incott_wireless_feature = g_protocols[p].variant == VAR_INDEP_INCOTT_09 &&
                                            !(g_protocols[p].flags & PROTO_F_WIRED) &&
                                            octans_proto_is_incott_mouse(info);
            int is_w8k = (g_protocols[p].variant == VAR_KB_BYTECH_W8K && !(g_protocols[p].flags & PROTO_F_WIRED));
            int is_rapoo_events = g_protocols[p].variant == VAR_RAPOO_AESCO_BA ||
                (g_protocols[p].variant == VAR_RAPOO_MOUSE_R7 &&
                 (info->pid == 0x1460 || octans_rapoo_vt3(info->pid) || octans_rapoo_v2_push(info->vid, info->pid)) &&
                 (info->input_len == 19 || (octans_rapoo_vt3(info->pid) && info->input_len == 64)) &&
                 info->usage == 2 && !info->is_system_exclusive);
            int is_wob = g_protocols[p].variant == VAR_KB_WOB_RAINY75V2 &&
                         info->pid == 0x3071u && info->interface_num == 2 &&
                         info->input_len == 257u && info->output_len == 257u;
            int listen_only = octans_fa09_passive(eng->keyboard_policy[i]);
            int is_by_fa09 = (eng->keyboard_policy[i] == FA09_MONKA || listen_only) &&
                             g_protocols[p].variant == VAR_KB_MCHOSE_BY;
            if (listen_only && !is_by_fa09) continue;
            int is_barracuda = (g_protocols[p].variant == VAR_RAZER_BARRACUDA_X_RACE);
            int ok = 0;
            POLL_TRACE(info->group_key, "MATCH MI=%d UP=%04X:%04X table=%zu %s match=%s family=%u "
                       "variant=%u tx=%u report=%02X manual=%d passive_fa09=%d", info->interface_num,
                       info->usage_page, info->usage, p, g_protocols[p].name,
                       is_wild ? "wildcard" : "pid", g_protocols[p].family, g_protocols[p].variant,
                       g_protocols[p].tx, octans_dec8(g_protocols[p].report_id, 5u), manual,
                       listen_only);
            if (is_barracuda) {
                register_barracuda(eng, &g_protocols[p], info);
            } else if (is_sc900 || is_incott_wireless_feature) {
                ok = poll_sc900(eng, &g_protocols[p], info, poll_now_ms, &r);
                if (!ok && is_sc900 && g_protocols[p].interface_num != 3 &&
                    (octans_proto_is_lingbao_m9(info) ||
                     (!(g_protocols[p].flags & PROTO_F_WIRED) && !octans_proto_incott_listen_only(info)))) {
                    /* Keep the reader open. Let all siblings listen before
                     * attempting the existing Feature path, including on this HID. */
                    incott_pending[i] = 1;
                    POLL_TRACE(info->group_key, "RESULT table=%zu pending=passive_input", p);
                    break;
                }
            } else if (is_w8k || is_by_fa09) {
                octans_input_session_t *slot = find_persistent_session(eng, info->path);
                if (slot) {
                    if (is_w8k)
                        ok = octans_proto_poll_bytech_w8k(&g_protocols[p], info, &slot->dev,
                            &slot->latest, &slot->initialized, manual);
                    else
                        ok = octans_proto_poll_by_fa09(&g_protocols[p], info, &slot->dev,
                            &slot->latest, &slot->initialized, manual, listen_only);
                    /* A silent keyboard must not keep an old charging indication indefinitely. */
                    if (ok && listen_only && slot->latest.cached_reading) {
                        ok = 0;
                        for (size_t k = 0; k < OCTANS_MAX_DEVICES; ++k) {
                            const octans_device_slot_t *s = &eng->merge.slots[k];
                            if (s->in_use && !strcmp(s->poll_group[0], info->group_key) &&
                                poll_now_ms - s->view.updated_ms <= OCTANS_ASLEEP_KEEP_MS) {
                                ok = 1;
                                break;
                            }
                        }
                        /* B98 wakes with just an online event. Keep the sleeping
                         * sample private to this handle, never export stale polls. */
                        if (!ok && !(slot->latest.power_state == OCTANS_PWR_SLEEPING &&
                                     octans_proto_is_ilovbee_b98_receiver(info)))
                            slot->latest.valid = 0;
                    }
                    if (ok) r = slot->latest;
                }
            } else if (g_protocols[p].variant == VAR_INDEP_STEAM_2025 && info->pid == 0x1304 &&
                       info->input_len == 54 && info->interface_num >= 2 && info->interface_num <= 5) {
                /* Never retain the HID handle or queue high-rate stick events. */
                octans_input_session_t *slot = find_persistent_session(eng, info->path);
                if (slot) ok = octans_proto_poll_puck(&g_protocols[p], info, eng->cfg.passive_listen_ms,
                                                      &slot->latest, &slot->puck_sample_ms, &r);
                else ok = octans_proto_query_iface_ex(&g_protocols[p], info, eng->ifaces, eng->iface_count,
                                                       eng->cfg.passive_listen_ms, eng->cfg.debug_log, &r);
            } else if (g_protocols[p].variant == VAR_INDEP_ROSE_FIRST_ANGEL ||
                       g_protocols[p].variant == VAR_INDEP_INPHIC_BYKC ||
                       ((g_protocols[p].variant == VAR_ATK_PHANTOM_8K ||
                        g_protocols[p].variant == VAR_ATK_COMPX_8K ||
                        octans_atk_shared_receiver(info, &g_protocols[p])) &&
                       !(g_protocols[p].flags & PROTO_F_WIRED) && info->pid != 0x1155)) {
                ok = octans_proto_query_iface_cached(&g_protocols[p], info, eng->ifaces, eng->iface_count,
                        eng->cfg.passive_listen_ms, eng->cfg.debug_log, &eng->iface_cache[i], &r);
            } else if (is_rapoo_events) {
                ok = poll_rapoo_events(eng, &g_protocols[p], info, &r);
            } else if (is_wob) {
                octans_input_session_t *slot = find_persistent_session(eng, info->path);
                if (slot) ok = octans_proto_poll_wob(&g_protocols[p], info, &slot->dev, &r);
                else ok = octans_proto_query_iface_ex(&g_protocols[p], info, eng->ifaces, eng->iface_count,
                                                       eng->cfg.passive_listen_ms, eng->cfg.debug_log, &r);
            } else {
                ok = octans_proto_query_iface_ex(&g_protocols[p], info, eng->ifaces, eng->iface_count,
                                                 eng->cfg.passive_listen_ms, eng->cfg.debug_log, &r);
                if (pass == 0 && octans_proto_is_cx_fa09_receiver(info) &&
                    g_protocols[p].variant == VAR_KB_MCHOSE_BY) {
                    if (ok) {
                        dead_group_remove(eng->dead_fa09_groups, eng->dead_fa09_next_ms,
                                          eng->dead_fa09_fails, info->group_key);
                    } else {
                        fa09_failed[i] = 1;
                    }
                } else if (ok && info->vid == 0x258A && info->pid == 0x010C) {
                    dead_group_remove(eng->dead_wired_258a_groups, eng->dead_wired_next_ms,
                                      eng->dead_wired_fails, info->group_key);
                } else if (!ok && (g_protocols[p].flags & PROTO_F_WIRED) &&
                           g_protocols[p].variant == VAR_KB_MCHOSE_BY &&
                           octans_proto_should_mute_failed_wired_258a(info, eng->ifaces, eng->iface_count)) {
                    /* A previously working anonymous 010C may just be busy.
                     * Suppress the duplicate this pass, not its next poll. */
                    int known = 0;
                    if (info->pid == 0x010C) {
                        for (size_t k = 0; k < OCTANS_MAX_DEVICES; ++k) {
                            const octans_device_slot_t *slot = eng->merge.slots+k;
                            if (slot->in_use && !strcmp(slot->poll_group[1], info->group_key)) {
                                known = 1;
                                break;
                            }
                        }
                    }
                    if (!known)
                        dead_group_add(eng->dead_wired_258a_groups, eng->dead_wired_next_ms,
                                       eng->dead_wired_fails, info->group_key, GetTickCount64());
                    POLL_TRACE(info->group_key, "RESULT table=%zu no_valid_reading backoff=%d", p, !known);
                    for (size_t k = 0; k < eng->iface_count; ++k) {
                        if (strcmp(eng->ifaces[k].group_key, info->group_key) == 0) {
                            group_hit[k] = 1;
                        }
                    }
                    break;
                }
            }
            /* V HUB uses the unwrapped request for all V4 editions. Do not repeat
             * that command via the wildcard or fall through to VIA on a timeout. */
            POLL_TRACE(info->group_key, "RESULT table=%zu result=%s percent=%d power=%s", p,
                       ok ? "matched" : is_barracuda ? "async" : "no_valid_reading",
                       ok ? r.battery_percent : -1, ok ? power_to_str(r.power_state) : "unknown");
            int is_v4 = info->vid == 0x391Du && g_protocols[p].variant == VAR_KB_LEOBOG_BYTECH &&
                        !is_wild && info->output_len == 64u;
            if (!ok && !is_rapoo_events && !is_wob && !is_v4 && !is_sc900 && !is_w8k && !is_by_fa09 && !is_barracuda && !is_incott_wireless_feature) continue;
            if (ok) {
                /* Refine mouse/keyboard kind on generic wildcard rows using sibling HID collections & product string */
                int dual_razer = g_protocols[p].variant == VAR_RAZER90_MOUSE && octans_razer_dual_receiver(info);
                if (is_wild && !dual_razer &&
                    (r.kind == OCTANS_DEV_MOUSE || r.kind == OCTANS_DEV_KEYBOARD ||
                     r.kind == OCTANS_DEV_UNKNOWN || r.kind == OCTANS_DEV_OTHER)) {
                    octans_device_kind_t inferred = octans_infer_kind_from_group(info, eng->ifaces, eng->iface_count);
                    if (inferred != OCTANS_DEV_UNKNOWN) {
                        r.kind = inferred;
                    }
                }
                if (info->vid == 0x0B05u && info->pid == 0x1ACEu) {
                    wchar_t omni_name[64];
                    if (octans_rog_omni_resolve_name(info, eng->ifaces, eng->iface_count, r.kind, omni_name)) {
                        wcsncpy(r.name, omni_name, 63);
                        r.name[63] = L'\0';
                    }
                }
                if (eng->keyboard_policy[i] == FA09_GT98) {
                    wcscpy(r.brand, L"HP");
                    wcscpy(r.name, L"HP GT98");
                }
                /* Read the model once per enumeration, never on a sleeping keyboard. */
                if (info->vid == 0x258Au && info->pid == 0x01BBu &&
                    g_protocols[p].variant == VAR_KB_MCHOSE_BY && r.kind == OCTANS_DEV_KEYBOARD &&
                    r.conn == OCTANS_CONN_DONGLE_24G && octans_reading_is_live(&r)) {
                    if (!eng->k98_pro[i]) eng->k98_pro[i] = octans_proto_is_k98_pro(info) ? 1 : -1;
                    if (eng->k98_pro[i] > 0) {
                        wcscpy(r.brand, L"KZZI");
                        wcscpy(r.name, L"KZZI K98 Pro");
                    }
                }
                /* A mixed Semico collection can return an ML7 status instead. */
                uint16_t matched = (uint16_t)(p+1);
                if (g_protocols[p].variant == VAR_KB_SEMICO_AA55 && r.poll_protocol)
                    matched = r.poll_protocol;
                strcpy(r.poll_group, info->group_key);
                if (info->vid == 0x0B05u && info->pid == 0x1ACEu) r.poll_channel = info->usage_page;
                /* Separate workers, shared transports and mixed wake/listen sessions
                 * need their own controls. Do not offer an ineffective or unsafe toggle. */
                if (!dual_razer && !is_sc900 && !is_incott_wireless_feature && !is_by_fa09 &&
                    !is_w8k && !is_barracuda && !info->is_bluetooth && info->group_key[0] &&
                    info->vid != OCTANS_LOGITECH_VID && g_protocols[p].variant != VAR_INDEP_INCOTT_09 &&
                    g_protocols[p].variant != VAR_INDEP_STEAM_2025)
                    r.poll_protocol = matched;
                if (eng->cfg.ui_notify && pass >= 0 && eng->keyboard_policy[i] == FA09_DEFAULT &&
                    octans_reading_is_live(&r))
                    learned[i] = matched;
                order[rcount] = (uint8_t)i;
                readings[rcount++] = r;
                if (dual_razer && rcount < 64 && !octans_merge_deferred(schedule, info->group_key, 1) &&
                    octans_razer_query_peer(info, &readings[rcount]))
                    order[rcount++] = (uint8_t)i;
                /* A second remembered receiver can itself be slow or asleep. */
                if (eng->cfg.ui_notify && added[i] && info->vid == 0x3837u && info->pid == 0x1018u &&
                    g_protocols[p].variant == VAR_INDEP_MCHOSE_HID4D && octans_reading_is_live(&r)) {
                    /* The A7 can answer seconds before other USB devices finish probing.
                     * On reconnect preview only this reading, preserving the committed list. */
                    if (!is_initial_poll) preview_live(eng, &r, 1, &shown);
                    else if (previewing) preview_live(eng, readings, rcount, &shown);
                } else if (previewing && priority && (!shown || eng->pinned[i]))
                    preview_live(eng, readings, rcount, &shown);
            }
            /* The SC900's siblings should skip discovery probes even while its first report is pending. */
            if (info->vid == 0x0B05u && info->pid == 0x1ACEu) {
                /* OMNI receiver hosts mouse (0xFF01) & keyboard (0xFF00) on separate collections */
                group_hit[i] = 1;
            } else {
                for (size_t k = 0; k < eng->iface_count; ++k) {
                    if (strcmp(eng->ifaces[k].group_key, info->group_key) == 0) {
                        group_hit[k] = 1;
                    }
                }
            }
            if (ok && eng->cfg.debug_log) {
                fprintf(stderr, "[octans] hit %04X:%04X tag=%s batt=%d%%\n",
                        info->vid, info->pid, r.source_tag, (int)r.battery_percent);
            }
            break;
        }
      }
      if (priority) {
          if (previewing) preview_live(eng, readings, rcount, &shown);
          continue;
      }
      if (pass >= 0) restore_reading_order(readings, order, pass_start, rcount);
      if (pass < 0) {
          /* #10 exposes FF00:1 Feature 64 as well as FF05:1 Feature 9.
           * Prefer the actual battery collection regardless of enumeration order. */
          for (size_t i = 0; i < eng->iface_count; ++i) {
              if (!incott_pending[i] || eng->ifaces[i].feature_len != 9u) continue;
              for (size_t k = 0; k < eng->iface_count; ++k) {
                  if (eng->ifaces[k].feature_len > 9u &&
                      strcmp(eng->ifaces[i].group_key, eng->ifaces[k].group_key) == 0)
                      group_hit[k] = 1;
              }
          }
      } else if (pass == 0) {
          /* A silent known input must not trigger unrelated discovery writes.
           * Back off each failed FA09 receiver once, after all its siblings. */
          for (size_t i = 0; i < eng->iface_count; ++i) {
              if (group_hit[i] || (!incott_pending[i] && !fa09_failed[i])) continue;
              const char *group = eng->ifaces[i].group_key;
              if (fa09_failed[i])
                  dead_group_add(eng->dead_fa09_groups, eng->dead_fa09_next_ms,
                                 eng->dead_fa09_fails, group, GetTickCount64());
              for (size_t k = 0; k < eng->iface_count; ++k) {
                  if (strcmp(group, eng->ifaces[k].group_key) == 0) group_hit[k] = 1;
              }
          }
      }
    }

    for (size_t i = 0; i < OCTANS_MAX_DEVICES; ++i) {
        octans_sc900_session_t *session = &eng->sc900_sessions[i];
        if (session->path[0] && !session->seen) {
            octans_hid_close(&session->dev);
            memset(session, 0, sizeof(*session));
        }
        session->seen = 0;
    }
    for (size_t i = 0; i < OCTANS_MAX_DEVICES; ++i) {
        octans_input_session_t *session = &eng->input_sessions[i];
        if (session->path[0] && !session->seen) {
            octans_hid_close(&session->dev);
            memset(session, 0, sizeof(*session));
        }
        session->seen = 0;
    }

    /* Mark all collections of any hit ROG OMNI receiver so broad_scan skips its pair-list col */
    for (size_t i = 0; i < eng->iface_count; ++i) {
        if (group_hit[i] && eng->ifaces[i].vid == 0x0B05u && eng->ifaces[i].pid == 0x1ACEu) {
            for (size_t k = 0; k < eng->iface_count; ++k) {
                if (strcmp(eng->ifaces[k].group_key, eng->ifaces[i].group_key) == 0) {
                    group_hit[k] = 1;
                }
            }
        }
    }

    /* Auto-cached vendor rules run after built-in tables and before percentage-only std HID battery */
    /* Never let a timeout in a restricted mode fall through to an unknown-device probe. */
    if (eng->query_count)
        for (size_t i = 0; i < eng->iface_count; ++i)
            if (modes[i]) group_hit[i] = 1;
    poll_user_rules_pass(eng, modes, 1, is_initial_poll, group_hit, readings, &rcount);

    /* Family 1: Standard HID Battery Usage fallback for groups without vendor hit */
    for (size_t i = 0; i < eng->iface_count && rcount < 64; ++i) {
        const octans_hid_info_t *info = &eng->ifaces[i];
        if (group_hit[i] || info->vid == 0u) continue;
        /* #242, #253 and #257. These exact receivers have no battery Feature on
         * the vendor collection. Only accept a Windows-reported percentage. */
        int system_pct = !info->feature_len && !info->is_bluetooth && !info->is_system_exclusive &&
            !info->open_error && (octans_ths319pro(info) ||
            (info->vid == 0x1EA7 && info->pid == 0x0907 && info->version == 0x0300 &&
             info->interface_num == 1 && info->usage_page == 0xFF00 && info->usage == 0x50 &&
             info->input_len == 65 && info->output_len == 65 && !_wcsicmp(info->manufacturer,L"SEMITE")) ||
            (info->vid == 0x0D8C && info->pid == 0x0334 && info->version == 0x0100 &&
             info->interface_num == 3 && info->usage_page == 0xFF02 && info->usage == 2 &&
             info->input_len == 64 && info->output_len == 64 && !_wcsicmp(info->product,L"iKF-V11 Max")));
        if (!info->feature_len && !system_pct) continue;
        int pct = -1;
        int sig = -1;
        uint16_t up = 0, u = 0;
        int std_rc;
        if (system_pct) {
            pct = octans_usb_battery(info);
            std_rc = pct > 0 && pct <= 100 ? 0 : -1;
        } else {
            octans_hid_dev_t dev;
            if (octans_hid_open(info->path, 0, 0, &dev) < 0) continue;
            std_rc = octans_hid_read_std_battery(&dev, &pct, &sig, &up, &u);
            octans_hid_close(&dev);
        }
        POLL_TRACE(info->group_key, "STD MI=%d UP=%04X:%04X rc=%d battery_usage=%04X:%04X percent=%d signal=%d",
                   info->interface_num, info->usage_page, info->usage, std_rc, up, u, pct, sig);
        if (std_rc == 0 && pct >= 0) {
            octans_proto_reading_t r;
            octans_reading_init(&r);
            r.valid = 1;
            r.vid = info->vid;
            r.pid = info->pid;
            r.kind = guess_kind_from_iface(info, eng->ifaces, eng->iface_count);
            r.conn = info->is_bluetooth ? OCTANS_CONN_BLUETOOTH : OCTANS_CONN_DONGLE_24G;
            r.power_state = OCTANS_PWR_DISCHARGING;
            r.battery_percent = (int8_t)pct;
            r.signal_percent = (int8_t)sig;
            if (info->manufacturer[0]) {
                wcsncpy(r.brand, info->manufacturer, 31);
                r.brand[31] = L'\0';
            }
            if (info->product[0]) {
                wcsncpy(r.name, info->product, 63);
                r.name[63] = L'\0';
            } else {
                _snwprintf(r.name, 64, L"HID %04X:%04X", info->vid, info->pid);
            }
            snprintf(r.stable_id, sizeof(r.stable_id), "std:%04x:%s", info->vid, info->group_key);
            if (system_pct) {
                r.kind = info->vid == 0x1EA7 ? OCTANS_DEV_KEYBOARD : OCTANS_DEV_HEADSET;
                if (info->vid == 0x4C4A) wcscpy(r.brand, L"TAIDU");
                r.drop_when_missing = 1;
                r.power_state = OCTANS_PWR_UNKNOWN;
                strcpy(r.source_tag, "windows_battery");
            } else snprintf(r.source_tag, sizeof(r.source_tag), "std_%04x_%04x", up, u);
            strcpy(r.poll_group, info->group_key);
            readings[rcount++] = r;
            for (size_t k = 0; k < eng->iface_count; ++k) {
                if (strcmp(eng->ifaces[k].group_key, info->group_key) == 0) group_hit[k] = 1;
            }
        }
    }

    if (scan_invalid(eng)) goto interrupted;
    if (previewing) preview_live(eng, readings, rcount, &shown);
    /* Family 15.5: Apple AirPods / Beats through BLE proximity advertisements.
     * Shares the "bt:<mac>" identity with the Windows Bluetooth path below, so one card wins
     * on priority instead of showing the coarse system value twice. */
    if (rcount < 64) {
        rcount += octans_airpods_poll(readings + rcount, 64u - rcount, GetTickCount64());
    }

    if (scan_invalid(eng)) goto interrupted;
    /* Family 16: Windows Bluetooth DEVPKEY_Bluetooth_Battery */
    octans_bt_battery_t bts[OCTANS_MAX_BT_DEVICES];
    size_t bt_count = octans_bt_enumerate(bts, OCTANS_MAX_BT_DEVICES);
    for (size_t i = 0; i < bt_count && rcount < 64; ++i) {
        octans_proto_reading_t r;
        octans_reading_init(&r);
        r.valid = 1;
        r.kind = octans_bt_infer_kind(bts[i].name,
                                      bts[i].class_of_device,
                                      bts[i].is_handsfree,
                                      bts[i].has_audio_service);
        r.conn = OCTANS_CONN_BLUETOOTH;
        r.power_state = OCTANS_PWR_DISCHARGING;
        r.battery_percent = bts[i].battery_percent;
        wcsncpy(r.brand, L"Bluetooth", 31);
        wcsncpy(r.name, bts[i].name, 63);
        r.name[63] = L'\0';

        if (bts[i].mac[0]) {
            snprintf(r.stable_id, sizeof(r.stable_id), "bt:%s", bts[i].mac);
            if (_wcsicmp(bts[i].name, L"Akko BT5.1") == 0) {
                for (size_t h = 0; h < eng->iface_count; ++h) {
                    const octans_hid_info_t *hi = &eng->ifaces[h];
                    char hid_mac[16];
                    if (!hi->is_bluetooth || hi->vid != 0x320Fu || hi->pid != 0x6523u ||
                        hi->usage_page != 0x0001u || hi->usage != 0x0002u ||
                        !octans_bt_extract_mac(hi->path, hid_mac) ||
                        strcmp(hid_mac, bts[i].mac) != 0) continue;
                    r.vid = hi->vid;
                    r.pid = hi->pid;
                    r.kind = OCTANS_DEV_MOUSE;
                    break;
                }
            }
        } else {
            char inst_utf8[256];
            octans_wide_to_utf8(bts[i].instance_id, inst_utf8, sizeof(inst_utf8));
            snprintf(r.stable_id, sizeof(r.stable_id), "bt:%.*s", 58, inst_utf8);
        }
        snprintf(r.source_tag, sizeof(r.source_tag), "bt_devpkey");
        readings[rcount++] = r;
    }

    if (scan_invalid(eng)) goto interrupted;
    /* XInput Gamepads (Xbox / GameSir / FlyDigi / Beitong / 8BitDo XInput) */
    octans_xinput_battery_t xdevs[OCTANS_MAX_XINPUT_SLOTS];
    unsigned skip_slots = 0;
    for (unsigned slot = 0; slot < OCTANS_MAX_XINPUT_SLOTS; ++slot)
        if (octans_merge_deferred(schedule, "xinput", slot)) skip_slots |= 1u << slot;
    size_t x_count = octans_xinput_enumerate_except(xdevs, OCTANS_MAX_XINPUT_SLOTS, skip_slots);
    for (size_t i = 0; i < x_count && rcount < 64; ++i) {
        octans_proto_reading_t r;
        octans_reading_init(&r);
        r.valid = 1;
        r.kind = OCTANS_DEV_GAMEPAD;
        r.conn = xdevs[i].is_wired ? OCTANS_CONN_WIRED : OCTANS_CONN_DONGLE_24G;
        r.power_state = OCTANS_PWR_DISCHARGING;
        r.battery_percent = xdevs[i].battery_percent;
        r.is_estimated = 1;
        wcsncpy(r.brand, L"Xbox / XInput", 31);
        _snwprintf(r.name, 64, L"XInput Controller #%u", (unsigned)(xdevs[i].slot + 1u));
        snprintf(r.stable_id, sizeof(r.stable_id), "xinput:slot%u", (unsigned)xdevs[i].slot);
        strcpy(r.poll_group, "xinput");
        r.poll_channel = xdevs[i].slot;
        snprintf(r.source_tag, sizeof(r.source_tag), "xinput");
        readings[rcount++] = r;
    }

    if (scan_invalid(eng)) goto interrupted;
    if (!x_count && !skip_slots && rcount < 64)
        poll_gamepad_fallback(eng, group_hit, readings, &rcount);
    if (previewing) preview_live(eng, readings, rcount, &shown);
    octans_broad_pending_t pending = {0};
    /* Broad Discovery: probe unhit vendor-HID groups once and cache hits to devices.ini */
    if (rcount < 64 && !eng->incomplete) {
        size_t broad_n = octans_broad_scan_unknowns(
            eng->ifaces, eng->iface_count, group_hit, &eng->broad_cache,
            &pending, eng->cfg.debug_log,
            readings + rcount, 64u - rcount);
        rcount += broad_n;
    }

    if (scan_invalid(eng)) goto interrupted;
    const uint64_t now_ms = GetTickCount64();
    if (eng->barracuda_receivers) {
        for (size_t i = 0; i < OCTANS_MAX_DEVICES; ++i) {
            octans_barracuda_receiver_t *receiver = &eng->barracuda_receivers[i];
            if (!receiver->iface) {
                if (eng->barracuda_active == receiver) close_barracuda_capture(eng);
                memset(receiver, 0, sizeof(*receiver));
            } else if (receiver->reading.valid && rcount < 64 &&
                       now_ms - receiver->last_read_ms <= (uint64_t)interval_for(eng, receiver->reading.stable_id) + 7000u) {
                readings[rcount++] = receiver->reading;
            }
        }
    }
    if (scan_invalid(eng)) goto interrupted;
#ifdef OCTANS_DIAG_OBSERVER
    if (poll_session) observe_readings(readings, rcount);
#endif
    /* #188: only debounce a silent FF30 while its receiver is still present.
     * A complete rescan can distinguish unplugging from a missed Feature read. */
    if (enumerate && !eng->incomplete) {
        for (size_t i = 0; i < OCTANS_MAX_DEVICES; ++i) {
            octans_device_slot_t *s = &eng->merge.slots[i];
            if (!s->in_use) continue;
            /* #276: a removed USB cable cannot be a sleeping wired mouse.
             * Only retire a missing path after a complete enumeration. */
            int cable = s->view.vid == 0x369B && s->view.pid == 0x0043 &&
                        s->view.conn == OCTANS_CONN_WIRED;
            if (!cable && (s->view.vid != 0x248Au || s->view.pid != 0xFF30u ||
                           s->view.conn != OCTANS_CONN_DONGLE_24G)) continue;
            if (!s->poll_group[cable][0]) continue;
            size_t k = 0;
            for (; k < eng->iface_count; ++k) {
                const octans_hid_info_t *h = &eng->ifaces[k];
                if (h->vid == s->view.vid && h->pid == s->view.pid &&
                    !strcmp(h->group_key, s->poll_group[cable])) break;
            }
            if (k == eng->iface_count) s->drop_when_missing = 1;
        }
    }
    for (size_t i = 0; i < eng->iface_count; ++i)
        if (quiet[i]) octans_merge_hold_keyboard(&eng->merge, eng->ifaces[i].group_key);
    octans_merge_apply(&eng->merge, readings, rcount, now_ms);
    for (size_t i = 0; i < OCTANS_MAX_DEVICES; ++i) {
        octans_device_slot_t *s = &eng->merge.slots[i];
#ifdef OCTANS_DIAG_OBSERVER
        if (poll_session && (s->in_use || (previous_slots & (1u << i))))
            observe_cache(s, s->in_use ? "after" : "removed", now_ms);
#endif
        if (s->in_use && (!s->poll_deferred || s->poll_deferred == OCTANS_DEFER_QUIET))
            s->poll_due_ms = now_ms + interval_for(eng, s->view.id);
        if (s->in_use && s->poll_deferred && s->poll_due_ms <= now_ms && eng->incomplete)
            s->poll_due_ms = now_ms + OCTANS_MIN_POLL_INTERVAL_MS;
        s->poll_deferred = 0;
    }

#ifdef OCTANS_DIAG_OBSERVER
    if (poll_session) observe_poll_coverage(eng, readings, rcount, manual, force_rescan || hp_changed);
    observe_poll_end();
#endif
    if (discovery_due) eng->discovery_due_ms = now_ms + eng->cfg.poll_interval_ms;
    if (retry_missing || full || discovery_due) eng->startup_miss_count = 0;
    if (enumerate && !eng->incomplete) {
        AcquireSRWLockExclusive(&eng->arrival_lock);
        if (!scan_invalid(eng)) eng->arrival_count = 0;
        ReleaseSRWLockExclusive(&eng->arrival_lock);
        eng->topology_count = eng->iface_count;
        for (size_t i = 0; i < eng->iface_count; ++i) {
            eng->topology[i].group = octans_history_view(eng->ifaces[i].group_key);
            eng->topology[i].signature = signatures[i];
        }
        octans_history_begin(&eng->history, eng->ifaces, eng->iface_count);
    }
    eng->initial_poll_done = 1;
    if (!eng->incomplete && pending.count && !scan_invalid(eng) &&
        octans_broad_save(eng->devices_ini_path, eng->ifaces, &pending,
                          OCTANS_MAX_USER_RULES - eng->user_rule_count))
        load_user_rules(eng);
    if (eng->poll_mutex) ReleaseMutex(eng->poll_mutex);
    notify_devices(eng);
    if (eng->incomplete || rcount == ARRAYSIZE(readings))
        memset(eng->history.pending, 0, sizeof(eng->history.pending));
    if (eng->cfg.ui_notify && !eng->incomplete && !scan_invalid(eng) && rcount < ARRAYSIZE(readings)) {
        int changed = 0;
        for (size_t i = 0; i < eng->iface_count; ++i) {
            if (!learned[i]) {
                if (!attempted[i]) continue;
                /* Reset a pending replacement on a real miss, never when a
                 * sibling succeeded or this group wasn't scheduled. */
                size_t k = 0;
                const octans_hid_info_t *h = eng->ifaces+i;
                for (; k < eng->iface_count; ++k) {
                    if (!learned[k] || strcmp(h->group_key, eng->ifaces[k].group_key)) continue;
                    if (h->vid == 0x0B05 && h->pid == 0x1ACE &&
                        h->usage_page != eng->ifaces[k].usage_page) continue;
                    break;
                }
                if (k == eng->iface_count) {
                    octans_history_learn(&eng->history, eng->ifaces, eng->iface_count, i, NULL, 0);
                    /* One bounded startup retry for a known silent group. Never
                     * bypass safety backoff or retry explicit sleep/offline. */
                    if (previewing && eng->preferred[i]) {
                        size_t r = 0;
                        while (r < rcount && strcmp(readings[r].poll_group, h->group_key)) ++r;
                        if (r == rcount && eng->startup_miss_count < ARRAYSIZE(eng->startup_miss))
                            eng->startup_miss[eng->startup_miss_count++] = octans_history_view(h->group_key);
                    }
                }
                continue;
            }
            uint64_t view = matched_view(eng, i);
            if (view)
                changed |= octans_history_learn(&eng->history, eng->ifaces, eng->iface_count,
                                                 i, &g_protocols[learned[i]-1], view);
        }
        if (changed) resolve_preferences(eng);
        if (eng->history.dirty && (changed || enumerate) &&
            octans_history_save(&eng->history, eng->ini_path)) eng->history.dirty = 0;
    }
    if (!eng->cfg.ui_notify && eng->barracuda_receivers) read_barracuda_headless(eng);
    return OCTANS_OK;

interrupted:
    eng->hotplug.initialized = 0;
    memset(eng->history.pending, 0, sizeof(eng->history.pending));
    if (shown && eng->cfg.ui_notify) {
        octans_device_view_t rollback[OCTANS_MAX_DEVICES];
        size_t n = octans_merge_export(&eng->merge, rollback, ARRAYSIZE(rollback));
        for (size_t i = 0; i < n; ++i) rollback[i].startup_preview = OCTANS_PREVIEW_ARRIVAL;
        if (!n) rollback[0] = (octans_device_view_t){
            .startup_preview = eng->initial_poll_done ? OCTANS_PREVIEW_CLEAR_ARRIVAL : OCTANS_PREVIEW_CLEAR_STARTUP
        };
        eng->cfg.ui_notify(rollback, n ? n : 1);
    }
#ifdef OCTANS_DIAG_OBSERVER
    observe_poll_end();
#endif
    for (size_t i = 0; i < OCTANS_MAX_DEVICES; ++i) eng->merge.slots[i].poll_deferred = 0;
    /* Keep the last complete snapshot. Partial scans must not age devices. */
    if (eng->poll_mutex) ReleaseMutex(eng->poll_mutex);
    return OCTANS_ERR_IO;
}

int octans_engine_poll(octans_engine_t *eng, int force_rescan) {
    return poll_devices(eng, force_rescan, force_rescan != 0, POLL_NORMAL);
}

int octans_engine_poll_background(octans_engine_t *eng, int force_rescan) {
    return poll_devices(eng, force_rescan, 0, POLL_NORMAL);
}

int octans_engine_discover(octans_engine_t *eng, int startup_recheck) {
    return poll_devices(eng, 0, 0, startup_recheck ? POLL_RECHECK : POLL_HOTPLUG);
}

size_t octans_engine_get_devices(const octans_engine_t *eng,
                                 octans_device_view_t *out,
                                 size_t max_count) {
    if (!eng) return 0;
    return octans_merge_export(&eng->merge, out, max_count);
}

static int json_append(char *buf, size_t cap, size_t *pos, const char *fmt, ...) {
    if (*pos >= cap) return -1;
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(buf + *pos, cap - *pos, fmt, ap);
    va_end(ap);
    if (n < 0 || (size_t)n >= cap - *pos) return -1;
    *pos += (size_t)n;
    return 0;
}

static int json_append_escaped(char *buf, size_t cap, size_t *pos, const char *s) {
    if (json_append(buf, cap, pos, "\"") < 0) return -1;
    for (const unsigned char *p = (const unsigned char *)s; *p; ++p) {
        unsigned char c = *p;
        if (c == '\"' || c == '\\') {
            if (json_append(buf, cap, pos, "\\%c", (int)c) < 0) return -1;
        } else if (c == '\b') {
            if (json_append(buf, cap, pos, "\\b") < 0) return -1;
        } else if (c == '\f') {
            if (json_append(buf, cap, pos, "\\f") < 0) return -1;
        } else if (c == '\n') {
            if (json_append(buf, cap, pos, "\\n") < 0) return -1;
        } else if (c == '\r') {
            if (json_append(buf, cap, pos, "\\r") < 0) return -1;
        } else if (c == '\t') {
            if (json_append(buf, cap, pos, "\\t") < 0) return -1;
        } else if (c < 0x20u) {
            if (json_append(buf, cap, pos, "\\u%04x", (unsigned)c) < 0) return -1;
        } else {
            if (*pos + 1 >= cap) return -1;
            buf[(*pos)++] = (char)c;
        }
    }
    return json_append(buf, cap, pos, "\"");
}

int octans_engine_format_json(const octans_engine_t *eng, char *buf, size_t buf_cap) {
    if (!eng || !buf || buf_cap < 4) return OCTANS_ERR_INVALID_ARG;

    octans_device_view_t views[OCTANS_MAX_DEVICES];
    size_t count = octans_merge_export(&eng->merge, views, OCTANS_MAX_DEVICES);
    size_t pos = 0;

    if (json_append(buf, buf_cap, &pos, "{\"api_version\":%d,\"count\":%zu,\"devices\":[",
                    OCTANS_UI_API_VERSION, count) < 0) {
        return OCTANS_ERR_BUFFER_TOO_SMALL;
    }

    for (size_t i = 0; i < count; ++i) {
        const octans_device_view_t *v = &views[i];
        char name_utf8[192];
        char brand_utf8[96];
        octans_wide_to_utf8(v->name, name_utf8, sizeof(name_utf8));
        octans_wide_to_utf8(v->brand, brand_utf8, sizeof(brand_utf8));

        if (i > 0 && json_append(buf, buf_cap, &pos, ",") < 0) return OCTANS_ERR_BUFFER_TOO_SMALL;
        if (json_append(buf, buf_cap, &pos, "{\"id\":") < 0) return OCTANS_ERR_BUFFER_TOO_SMALL;
        if (json_append_escaped(buf, buf_cap, &pos, v->id) < 0) return OCTANS_ERR_BUFFER_TOO_SMALL;
        if (json_append(buf, buf_cap, &pos, ",\"name\":") < 0) return OCTANS_ERR_BUFFER_TOO_SMALL;
        if (json_append_escaped(buf, buf_cap, &pos, name_utf8) < 0) return OCTANS_ERR_BUFFER_TOO_SMALL;
        if (json_append(buf, buf_cap, &pos, ",\"brand\":") < 0) return OCTANS_ERR_BUFFER_TOO_SMALL;
        if (json_append_escaped(buf, buf_cap, &pos, brand_utf8) < 0) return OCTANS_ERR_BUFFER_TOO_SMALL;
        if (json_append(buf,
                        buf_cap,
                        &pos,
                        ",\"vid\":\"0x%04X\",\"pid\":\"0x%04X\",\"kind\":\"%s\",\"conn\":\"%s\","
                        "\"power_state\":\"%s\",\"battery_percent\":%d,\"voltage_mv\":%u,"
                        "\"signal_percent\":%d,\"is_low_battery\":%s,\"is_estimated\":%s,"
                        "\"battery_left\":%d,\"battery_right\":%d,\"battery_case\":%d,"
                        "\"battery_parts\":%s,\"updated_ms\":%llu}",
                        (unsigned)v->vid,
                        (unsigned)v->pid,
                        kind_to_str(v->kind),
                        conn_to_str(v->conn),
                        power_to_str(v->power_state),
                        (int)v->battery_percent,
                        (unsigned)v->voltage_mv,
                        (int)v->signal_percent,
                        v->is_low_battery ? "true" : "false",
                        v->is_estimated ? "true" : "false",
                        (int)v->battery_left,
                        (int)v->battery_right,
                        (int)v->battery_case,
                        v->battery_parts ? "true" : "false",
                        (unsigned long long)v->updated_ms) < 0) {
            return OCTANS_ERR_BUFFER_TOO_SMALL;
        }
    }

    if (json_append(buf, buf_cap, &pos, "]}") < 0) return OCTANS_ERR_BUFFER_TOO_SMALL;
    buf[pos] = '\0';
    return (int)pos;
}

static void ops_request_refresh(void *ctx) {
    octans_engine_t *eng = (octans_engine_t *)ctx;
    if (eng) octans_engine_poll(eng, 1);
}

static int ops_set_pinned_device(void *ctx, const char *device_id) {
    octans_engine_t *eng = (octans_engine_t *)ctx;
    if (!eng) return -1;
    octans_merge_set_pin(&eng->merge, device_id);
    wchar_t wpin[64];
    wpin[0] = L'\0';
    if (device_id && device_id[0]) {
        MultiByteToWideChar(CP_UTF8, 0, device_id, -1, wpin, 64);
        wpin[63] = L'\0';
    }
    WritePrivateProfileStringW(L"General", L"PinnedDevice", wpin, eng->ini_path);
    return 0;
}

/* Ensure config.ini uses UTF-16LE BOM so WritePrivateProfileStringW preserves Chinese aliases. */
static void ensure_ini_utf16le(const wchar_t *path) {
    if (!path || !path[0]) return;
    HANDLE h = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, NULL,
                           OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return;
    DWORD sz = GetFileSize(h, NULL);
    if (sz == INVALID_FILE_SIZE) {
        CloseHandle(h);
        return;
    }
    if (sz == 0) {
        const uint8_t bom[2] = {0xFFu, 0xFEu};
        DWORD wr = 0;
        WriteFile(h, bom, 2, &wr, NULL);
        CloseHandle(h);
        return;
    }
    uint8_t head[2] = {0, 0};
    DWORD rd = 0;
    if (ReadFile(h, head, 2, &rd, NULL) && rd == 2 && head[0] == 0xFFu && head[1] == 0xFEu) {
        CloseHandle(h);
        return; /* Already UTF-16LE */
    }
    if (sz > 65536u) {
        CloseHandle(h);
        return;
    }
    SetFilePointer(h, 0, NULL, FILE_BEGIN);
    char *ansi = (char *)malloc((size_t)sz + 1u);
    if (ansi) {
        if (ReadFile(h, ansi, sz, &rd, NULL) && rd == sz) {
            ansi[sz] = '\0';
            int wlen = MultiByteToWideChar(CP_ACP, 0, ansi, (int)sz, NULL, 0);
            if (wlen > 0) {
                wchar_t *wbuf = (wchar_t *)malloc((size_t)wlen * sizeof(wchar_t));
                if (wbuf) {
                    MultiByteToWideChar(CP_ACP, 0, ansi, (int)sz, wbuf, wlen);
                    SetFilePointer(h, 0, NULL, FILE_BEGIN);
                    SetEndOfFile(h);
                    const uint8_t bom[2] = {0xFFu, 0xFEu};
                    DWORD wr = 0;
                    WriteFile(h, bom, 2, &wr, NULL);
                    WriteFile(h, wbuf, (DWORD)((size_t)wlen * sizeof(wchar_t)), &wr, NULL);
                    free(wbuf);
                }
            }
        }
        free(ansi);
    }
    CloseHandle(h);
}

static int ops_set_device_alias(void *ctx, const char *device_id, const wchar_t *alias) {
    octans_engine_t *eng = (octans_engine_t *)ctx;
    if (!eng || !device_id || !device_id[0]) return -1;
    int rc = octans_merge_set_alias(&eng->merge, device_id, alias);
    if (rc == 0) {
        ensure_ini_utf16le(eng->ini_path);
        wchar_t w_id[64];
        w_id[0] = L'\0';
        MultiByteToWideChar(CP_UTF8, 0, device_id, -1, w_id, 64);
        w_id[63] = L'\0';
        if (w_id[0]) {
            WritePrivateProfileStringW(L"Aliases", w_id, (alias && alias[0]) ? alias : NULL, eng->ini_path);
        }
    }
    return rc;
}

static const GUID OCTANS_CLSID_TaskScheduler = {
    0x0f87369fu, 0xa4e5u, 0x4cfcu, {0xbdu, 0x3eu, 0x73u, 0xe6u, 0x15u, 0x45u, 0x72u, 0xddu}
};
static const GUID OCTANS_IID_ITaskService = {
    0x2faba4c7u, 0x4da9u, 0x4013u, {0x96u, 0x97u, 0x20u, 0xccu, 0x3fu, 0xd4u, 0x0fu, 0x85u}
};

typedef HRESULT (WINAPI *octans_co_init_ex_fn)(LPVOID, DWORD);
typedef void (WINAPI *octans_co_uninit_fn)(void);
typedef HRESULT (WINAPI *octans_co_create_fn)(REFCLSID, LPUNKNOWN, DWORD, REFIID, LPVOID *);
typedef BSTR (WINAPI *octans_sys_alloc_fn)(const OLECHAR *);
typedef void (WINAPI *octans_sys_free_fn)(BSTR);
typedef BOOL (WINAPI *octans_convert_sid_fn)(PSID, LPWSTR *);

typedef struct {
    HMODULE ole32;
    HMODULE oleaut32;
    octans_co_uninit_fn co_uninit;
    octans_sys_alloc_fn sys_alloc;
    octans_sys_free_fn sys_free;
    int need_co_uninit;
    ITaskService *svc;
    ITaskFolder *root;
} octans_task_session_t;

int octans_autostart_xml_escape(const wchar_t *src, wchar_t *dst, size_t cap) {
    if (!src || !dst || cap == 0) return 0;
    size_t pos = 0;
    for (size_t i = 0; src[i]; ++i) {
        const wchar_t *rep = NULL;
        switch (src[i]) {
            case L'&': rep = L"&amp;"; break;
            case L'<': rep = L"&lt;"; break;
            case L'>': rep = L"&gt;"; break;
            /* Element text, not attributes. Scheduler emits literal apostrophes. */
            default: break;
        }
        if (rep) {
            size_t rlen = wcslen(rep);
            if (pos + rlen >= cap) return 0;
            memcpy(dst + pos, rep, rlen * sizeof(wchar_t));
            pos += rlen;
        } else {
            if (pos + 1u >= cap) return 0;
            dst[pos++] = src[i];
        }
    }
    dst[pos] = L'\0';
    return 1;
}

static int autostart_current_user_sid(wchar_t *out, size_t cap) {
    if (!out || cap < 16u) return 0;
    out[0] = L'\0';
    HMODULE adv = GetModuleHandleW(L"advapi32.dll");
    octans_convert_sid_fn pConvert = adv ? (octans_convert_sid_fn)(void *)GetProcAddress(adv, "ConvertSidToStringSidW") : NULL;
    if (!pConvert) return 0;

    HANDLE tok = NULL;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok)) return 0;
    BYTE buf[256];
    DWORD needed = 0;
    int ok = 0;
    if (GetTokenInformation(tok, TokenUser, buf, sizeof(buf), &needed)) {
        TOKEN_USER *tu = (TOKEN_USER *)(void *)buf;
        LPWSTR sid_str = NULL;
        if (tu->User.Sid && pConvert(tu->User.Sid, &sid_str) && sid_str) {
            size_t len = wcslen(sid_str);
            if (len > 0 && len < cap) {
                memcpy(out, sid_str, (len + 1u) * sizeof(wchar_t));
                ok = 1;
            }
            LocalFree(sid_str);
        }
    }
    CloseHandle(tok);
    return ok;
}

static void autostart_task_session_close(octans_task_session_t *s) {
    if (!s) return;
    if (s->root) {
        ITaskFolder_Release(s->root);
        s->root = NULL;
    }
    if (s->svc) {
        ITaskService_Release(s->svc);
        s->svc = NULL;
    }
    if (s->need_co_uninit && s->co_uninit) {
        s->co_uninit();
        s->need_co_uninit = 0;
    }
    if (s->oleaut32) {
        FreeLibrary(s->oleaut32);
        s->oleaut32 = NULL;
    }
    if (s->ole32) {
        FreeLibrary(s->ole32);
        s->ole32 = NULL;
    }
}

static int autostart_task_session_open(octans_task_session_t *s) {
    memset(s, 0, sizeof(*s));
    s->ole32 = LoadLibraryW(L"ole32.dll");
    s->oleaut32 = LoadLibraryW(L"oleaut32.dll");
    if (!s->ole32 || !s->oleaut32) {
        autostart_task_session_close(s);
        return 0;
    }
    octans_co_init_ex_fn pCoInit = (octans_co_init_ex_fn)(void *)GetProcAddress(s->ole32, "CoInitializeEx");
    s->co_uninit = (octans_co_uninit_fn)(void *)GetProcAddress(s->ole32, "CoUninitialize");
    octans_co_create_fn pCoCreate = (octans_co_create_fn)(void *)GetProcAddress(s->ole32, "CoCreateInstance");
    s->sys_alloc = (octans_sys_alloc_fn)(void *)GetProcAddress(s->oleaut32, "SysAllocString");
    s->sys_free = (octans_sys_free_fn)(void *)GetProcAddress(s->oleaut32, "SysFreeString");
    if (!pCoInit || !s->co_uninit || !pCoCreate || !s->sys_alloc || !s->sys_free) {
        autostart_task_session_close(s);
        return 0;
    }

    HRESULT co_hr = pCoInit(NULL, COINIT_APARTMENTTHREADED);
    if (co_hr == S_OK || co_hr == S_FALSE) {
        s->need_co_uninit = 1;
    } else if (co_hr != RPC_E_CHANGED_MODE) {
        autostart_task_session_close(s);
        return 0;
    }

    HRESULT hr = pCoCreate(&OCTANS_CLSID_TaskScheduler, NULL, CLSCTX_INPROC_SERVER,
                           &OCTANS_IID_ITaskService, (void **)&s->svc);
    if (FAILED(hr) || !s->svc) {
        autostart_task_session_close(s);
        return 0;
    }

    VARIANT empty;
    memset(&empty, 0, sizeof(empty));
    empty.vt = VT_EMPTY;
    hr = ITaskService_Connect(s->svc, empty, empty, empty, empty);
    if (FAILED(hr)) {
        autostart_task_session_close(s);
        return 0;
    }

    BSTR bstr_root = s->sys_alloc(L"\\");
    if (!bstr_root) {
        autostart_task_session_close(s);
        return 0;
    }
    hr = ITaskService_GetFolder(s->svc, bstr_root, &s->root);
    s->sys_free(bstr_root);
    if (FAILED(hr) || !s->root) {
        autostart_task_session_close(s);
        return 0;
    }
    return 1;
}

/* Only inspect Scheduler's serialized XML. A disabled trigger is a user
 * preference. A missing trigger on an enabled task needs repair. */
static int autostart_trigger_disabled(const wchar_t *xml) {
    const wchar_t *trigger = wcsstr(xml, L"<LogonTrigger");
    const wchar_t *end = trigger ? wcsstr(trigger, L"</LogonTrigger>") : NULL;
    const wchar_t *off = end ? wcsstr(trigger, L"<Enabled>false</Enabled>") : NULL;
    return off && off < end;
}

static int autostart_element(const wchar_t *xml, const wchar_t *tag, const wchar_t *value) {
    const wchar_t *start = wcsstr(xml, tag);
    if (!start) return 0;
    start += wcslen(tag);
    size_t n = wcslen(value);
    return !_wcsnicmp(start, value, n) && start[n] == L'<' && !wcsstr(start, tag);
}

int octans_autostart_task_matches(const wchar_t *xml, const wchar_t *sid,
                                  const wchar_t *exe, const wchar_t *dir) {
    const wchar_t *trigger = wcsstr(xml, L"<LogonTrigger>");
    const wchar_t *principal = wcsstr(xml, L"<Principal ");
    const wchar_t *end = trigger ? wcsstr(trigger, L"</LogonTrigger>") : NULL;
    wchar_t expected[208];
    if (wcslen(sid) >= 184) return 0;
    _snwprintf(expected, ARRAYSIZE(expected), L"<UserId>%ls</UserId>", sid);
    const wchar_t *user = trigger ? wcsstr(trigger, expected) : NULL;
    const wchar_t *owner = principal ? wcsstr(principal, expected) : NULL;
    const wchar_t *close = principal ? wcsstr(principal, L"</Principal>") : NULL;
    return end && user && user < end && close && owner && owner < close &&
           !wcsstr(end, L"<LogonTrigger") && !autostart_trigger_disabled(xml) &&
           autostart_element(xml, L"<Command>", exe) &&
           autostart_element(xml, L"<Arguments>", L"--silent") &&
           autostart_element(xml, L"<WorkingDirectory>", dir) &&
           autostart_element(xml, L"<LogonType>", L"InteractiveToken") &&
           !wcsstr(xml, L"<RunLevel>HighestAvailable") &&
           !wcsstr(xml, L"<RunOnlyIfIdle>true") && !wcsstr(xml, L"<RunOnlyIfNetworkAvailable>true") &&
           !wcsstr(xml, L"<Delay>") && !wcsstr(xml, L"<Repetition>") &&
           autostart_element(xml, L"<DisallowStartIfOnBatteries>", L"false") &&
           autostart_element(xml, L"<StopIfGoingOnBatteries>", L"false") &&
           autostart_element(xml, L"<ExecutionTimeLimit>", L"PT0S") &&
           autostart_element(xml, L"<Priority>", L"5");
}

static int autostart_register(octans_task_session_t *s, BSTR name, const wchar_t *sid,
                              const wchar_t *exe_path, const wchar_t *current) {
    wchar_t esc_exe[MAX_PATH * 6], esc_dir[MAX_PATH * 6], dir[MAX_PATH];
    const wchar_t *slash = wcsrchr(exe_path, L'\\');
    if (!slash || slash - exe_path >= MAX_PATH) return -1;
    size_t len = (size_t)(slash - exe_path);
    if (len == 2 && exe_path[1] == L':') ++len;
    memcpy(dir, exe_path, len * sizeof(wchar_t));
    dir[len] = L'\0';
    if (!octans_autostart_xml_escape(exe_path, esc_exe, ARRAYSIZE(esc_exe)) ||
        !octans_autostart_xml_escape(dir, esc_dir, ARRAYSIZE(esc_dir))) return -1;
    if (current && octans_autostart_task_matches(current, sid, esc_exe, esc_dir)) return 0;

    wchar_t xml[MAX_PATH * 12 + 2048];
    int n = _snwprintf(
        xml, sizeof(xml) / sizeof(xml[0]),
        L"<?xml version=\"1.0\" encoding=\"UTF-16\"?>"
        L"<Task version=\"1.2\" xmlns=\"http://schemas.microsoft.com/windows/2004/02/mit/task\">"
        L"<RegistrationInfo><Description>Octans Wireless Peripheral Battery Monitor</Description></RegistrationInfo>"
        L"<Triggers><LogonTrigger><Enabled>true</Enabled><UserId>%ls</UserId></LogonTrigger></Triggers>"
        L"<Principals><Principal id=\"Author\"><UserId>%ls</UserId><LogonType>InteractiveToken</LogonType><RunLevel>LeastPrivilege</RunLevel></Principal></Principals>"
        L"<Settings>"
        L"<MultipleInstancesPolicy>IgnoreNew</MultipleInstancesPolicy>"
        L"<DisallowStartIfOnBatteries>false</DisallowStartIfOnBatteries>"
        L"<StopIfGoingOnBatteries>false</StopIfGoingOnBatteries>"
        L"<AllowHardTerminate>false</AllowHardTerminate>"
        L"<StartWhenAvailable>false</StartWhenAvailable>"
        L"<RunOnlyIfNetworkAvailable>false</RunOnlyIfNetworkAvailable>"
        L"<IdleSettings><StopOnIdleEnd>false</StopOnIdleEnd><RestartOnIdle>false</RestartOnIdle></IdleSettings>"
        L"<AllowStartOnDemand>true</AllowStartOnDemand>"
        L"<Enabled>true</Enabled>"
        L"<Hidden>false</Hidden>"
        L"<RunOnlyIfIdle>false</RunOnlyIfIdle>"
        L"<WakeToRun>false</WakeToRun>"
        L"<ExecutionTimeLimit>PT0S</ExecutionTimeLimit>"
        L"<Priority>5</Priority>"
        L"</Settings>"
        L"<Actions Context=\"Author\"><Exec><Command>%ls</Command><Arguments>--silent</Arguments>"
        L"<WorkingDirectory>%ls</WorkingDirectory></Exec></Actions></Task>",
        sid, sid, esc_exe, esc_dir);
    if (n <= 0 || (size_t)n >= ARRAYSIZE(xml)) return -1;
    BSTR bstr_xml = s->sys_alloc(xml);
    if (!bstr_xml) return -1;
    VARIANT empty = {0};
    IRegisteredTask *reg = NULL;
    HRESULT hr = ITaskFolder_RegisterTask(s->root, name, bstr_xml, TASK_CREATE_OR_UPDATE,
        empty, empty, TASK_LOGON_INTERACTIVE_TOKEN, empty, &reg);
    if (reg) IRegisteredTask_Release(reg);
    s->sys_free(bstr_xml);
    /* Success with a warning may still create a task. Never add Run beside it. */
    return hr == S_OK ? 0 : (SUCCEEDED(hr) ? 1 : -1);
}

static int autostart_reg_run_get(void) {
    HKEY hkey = NULL;
    LONG opened = RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",
                                0, KEY_QUERY_VALUE, &hkey);
    if (opened != ERROR_SUCCESS) return opened == ERROR_FILE_NOT_FOUND ? 0 : -1;
    DWORD type = 0;
    DWORD sz = 0;
    LONG rc = RegQueryValueExW(hkey, L"Octans", NULL, &type, NULL, &sz);
    RegCloseKey(hkey);
    if (rc != ERROR_SUCCESS) return rc == ERROR_FILE_NOT_FOUND ? 0 : -1;
    return type == REG_SZ && sz > sizeof(wchar_t);
}

static int autostart_reg_run_set(int enabled, const wchar_t *exe) {
    HKEY hkey = NULL;
    const wchar_t *key = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
    LONG opened = RegOpenKeyExW(HKEY_CURRENT_USER, key, 0, KEY_QUERY_VALUE | KEY_SET_VALUE, &hkey);
    if (opened == ERROR_FILE_NOT_FOUND) {
        if (!enabled) return 0;
        opened = RegCreateKeyExW(HKEY_CURRENT_USER, key, 0, NULL, 0,
                                 KEY_QUERY_VALUE | KEY_SET_VALUE, NULL, &hkey, NULL);
    }
    if (opened != ERROR_SUCCESS) return -1;
    LONG rc;
    if (enabled) {
        if (!exe || !exe[0]) {
            RegCloseKey(hkey);
            return -1;
        }
        wchar_t cmd[MAX_PATH + 16];
        _snwprintf(cmd, MAX_PATH + 15, L"\"%ls\" --silent", exe);
        cmd[MAX_PATH + 15] = L'\0';

        wchar_t existing[MAX_PATH + 16];
        DWORD type = 0;
        DWORD cb = sizeof(existing);
        LONG q = RegQueryValueExW(hkey, L"Octans", NULL, &type, (BYTE *)existing, &cb);
        if (q == ERROR_SUCCESS && type == REG_SZ && cb >= sizeof(wchar_t) &&
            cb <= sizeof(existing) && (cb % sizeof(wchar_t)) == 0u &&
            existing[(cb / sizeof(wchar_t)) - 1u] == L'\0' &&
            wcscmp(existing, cmd) == 0) {
            RegCloseKey(hkey);
            return 0;
        }

        rc = RegSetValueExW(hkey, L"Octans", 0, REG_SZ,
                            (const BYTE *)cmd, (DWORD)((wcslen(cmd) + 1u) * sizeof(wchar_t)));
    } else {
        rc = RegDeleteValueW(hkey, L"Octans");
        if (rc == ERROR_FILE_NOT_FOUND) rc = ERROR_SUCCESS;
    }
    RegCloseKey(hkey);
    return (rc == ERROR_SUCCESS) ? 0 : -1;
}

enum { STARTUP_QUERY, STARTUP_ENABLE, STARTUP_DISABLE, STARTUP_REFRESH, STARTUP_FIRST };

static int autostart_missing(HRESULT hr) {
    return hr == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND) ||
           hr == HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND);
}

/* One Scheduler connection per operation. Do not infer absence from a failed
 * read, or install a second launch path when updating a known task fails. */
static int autostart_apply(int mode) {
    wchar_t sid[184], key[200], exe[MAX_PATH];
    int run = autostart_reg_run_get();
    if (mode == STARTUP_QUERY && run > 0) return 1;
    if (mode != STARTUP_QUERY && mode != STARTUP_DISABLE) {
        DWORD len = GetModuleFileNameW(NULL, exe, ARRAYSIZE(exe));
        if (!len || len >= ARRAYSIZE(exe)) return -1;
    }
    octans_task_session_t s;
    if (!autostart_current_user_sid(sid, ARRAYSIZE(sid)) || !autostart_task_session_open(&s)) {
        if (mode == STARTUP_DISABLE) (void)autostart_reg_run_set(0, NULL);
        if (mode == STARTUP_ENABLE || mode == STARTUP_FIRST || (mode == STARTUP_REFRESH && run > 0))
            return autostart_reg_run_set(1, exe);
        return -1;
    }
    _snwprintf(key, ARRAYSIZE(key), L"Octans-%ls", sid);
    BSTR name = s.sys_alloc(key), xml = NULL;
    IRegisteredTask *task = NULL;
    int rc = -1;
    if (mode == STARTUP_DISABLE) {
        HRESULT hr = name ? ITaskFolder_DeleteTask(s.root, name, 0) : E_OUTOFMEMORY;
        int reg = run == 0 ? 0 : autostart_reg_run_set(0, NULL);
        if (reg == 0 && (SUCCEEDED(hr) || autostart_missing(hr))) rc = 0;
        goto done;
    }
    if (!name) goto done;
    HRESULT hr = ITaskFolder_GetTask(s.root, name, &task);
    int absent = autostart_missing(hr);
    int enabled = 0;
    if (!absent) {
        VARIANT_BOOL vb = VARIANT_FALSE;
        if (FAILED(hr) || !task || FAILED(IRegisteredTask_get_Enabled(task, &vb))) goto done;
        if (vb != VARIANT_FALSE) {
            if (FAILED(IRegisteredTask_get_Xml(task, &xml)) || !xml) goto done;
            enabled = !autostart_trigger_disabled(xml);
        }
    }
    if (mode == STARTUP_QUERY) {
        rc = enabled ? 1 : run;
    } else if (!enabled && run == 0 && (mode == STARTUP_REFRESH || (mode == STARTUP_FIRST && !absent))) {
        rc = 0;
    } else if (run >= 0) {
        rc = autostart_register(&s, name, sid, exe, enabled ? xml : NULL);
        if (rc > 0) {
            if (absent) (void)ITaskFolder_DeleteTask(s.root, name, 0);
            rc = -1;
        } else if (rc == 0 && run > 0) {
            rc = autostart_reg_run_set(0, NULL);
            if (rc != 0 && absent) (void)ITaskFolder_DeleteTask(s.root, name, 0);
        } else if (rc < 0 && absent) {
            rc = autostart_reg_run_set(1, exe);
        }
    }
done:
    if (xml) s.sys_free(xml);
    if (task) IRegisteredTask_Release(task);
    if (name) s.sys_free(name);
    autostart_task_session_close(&s);
    return rc;
}

int octans_refresh_autostart(int first) {
    return autostart_apply(first ? STARTUP_FIRST : STARTUP_REFRESH);
}

int octans_autostart_status(void) {
    return autostart_apply(STARTUP_QUERY);
}

static int ops_get_autostart(void *ctx) {
    (void)ctx;
    return octans_autostart_status() > 0;
}

static int ops_set_autostart(void *ctx, int enabled) {
    (void)ctx;
    return autostart_apply(enabled ? STARTUP_ENABLE : STARTUP_DISABLE);
}

static void ops_request_quit(void *ctx) {
    octans_engine_t *eng = (octans_engine_t *)ctx;
    if (eng) eng->quit_requested = 1;
}

void octans_engine_bind_ui(octans_engine_t *eng, octans_backend_ops_t *out_ops) {
    (void)eng;
    if (!out_ops) return;
    out_ops->request_refresh = ops_request_refresh;
    out_ops->set_pinned_device = ops_set_pinned_device;
    out_ops->set_device_alias = ops_set_device_alias;
    out_ops->set_autostart = ops_set_autostart;
    out_ops->get_autostart = ops_get_autostart;
    out_ops->request_quit = ops_request_quit;
}

int octans_engine_quit_requested(const octans_engine_t *eng) {
    return eng ? eng->quit_requested : 0;
}

static void print_hex_line_tb(octans_textbuf_t *tb, const uint8_t *data, size_t len) {
    size_t limit = len > 48 ? 48 : len;
    for (size_t i = 0; i < limit; ++i) {
        octans_tb_printf(tb, "%02X ", data[i]);
    }
    if (len > limit) octans_tb_printf(tb, "...");
}

int octans_probe_run_tb(const octans_probe_opts_t *opts, octans_textbuf_t *tb) {
    if (!tb) return OCTANS_ERR_INVALID_ARG;
    const octans_probe_opts_t def = {1, 0, 1, 0};
    const octans_probe_opts_t *o = opts ? opts : &def;

    octans_hid_info_t ifaces[OCTANS_MAX_HID_IFACES];
    size_t n = octans_hid_enumerate(ifaces, OCTANS_MAX_HID_IFACES);
    octans_bt_battery_t bts[OCTANS_MAX_BT_DEVICES];
    size_t bt_n = o->include_bluetooth ? octans_bt_enumerate(bts, OCTANS_MAX_BT_DEVICES) : 0;
    return octans_probe_write_tb(o, tb, ifaces, n, bts, bt_n);
}

int octans_probe_write_tb(const octans_probe_opts_t *o, octans_textbuf_t *tb,
                          const octans_hid_info_t *ifaces, size_t n,
                          const octans_bt_battery_t *bts, size_t bt_n) {
    octans_tb_printf(tb, "Octans HID Probe: %zu interface(s) enumerated\n", n);

    for (size_t i = 0; i < n; ++i) {
        if (octans_hid_paused()) return OCTANS_ERR_TIMEOUT;
        if (tb->truncated) return OCTANS_ERR_BUFFER_TOO_SMALL;
        const octans_hid_info_t *it = &ifaces[i];
        char prod[192], mfr[192];
        octans_wide_to_utf8(it->product, prod, sizeof(prod));
        octans_wide_to_utf8(it->manufacturer, mfr, sizeof(mfr));

        octans_tb_printf(tb,
                "[%02zu] VID=%04X PID=%04X MI=%02d UP=%04X:%04X IN=%u OUT=%u FEAT=%u %s%s MFR=\"%s\" PROD=\"%s\"\n",
                i,
                (unsigned)it->vid,
                (unsigned)it->pid,
                it->interface_num,
                (unsigned)it->usage_page,
                (unsigned)it->usage,
                (unsigned)it->input_len,
                (unsigned)it->output_len,
                (unsigned)it->feature_len,
                it->is_system_exclusive ? "EXCL " : "",
                it->is_bluetooth ? "BT " : "",
                mfr,
                prod);

        if (o->dump_caps || o->raw_feature_dump) {
            octans_hid_dev_t dev;
            /* Strict read-only probe: never send writes on probe! */
            int want_read = (o->raw_feature_dump && !it->is_system_exclusive &&
                             (it->usage_page >= 0xFF00u || it->usage_page == 0x000Au) &&
                             it->input_len > 0) ? 1 : 0;
            if (octans_hid_open(it->path, 0, want_read, &dev) == 0) {
                if (o->dump_caps) {
                    octans_hid_dump_caps_tb(&dev, tb);
                }
                if (o->raw_feature_dump && dev.feature_len > 0) {
                    uint8_t feat_buf[256];
                    size_t flen = dev.feature_len > sizeof(feat_buf) ? sizeof(feat_buf) : dev.feature_len;
                    /* Try report ID 0x00 and any Feature ValueCap report IDs safely. */
                    uint8_t seen_rids[64];
                    size_t rcount = octans_hid_collect_feature_rids(&dev, seen_rids, 64u);

                    for (size_t k = 0; k < rcount; ++k) {
                        if (octans_hid_get_feature(&dev, seen_rids[k], feat_buf, flen) >= 0) {
                            octans_tb_printf(tb, "    FEAT[0x%02X] (%zuB): ", (unsigned)seen_rids[k], flen);
                            print_hex_line_tb(tb, feat_buf, flen);
                            octans_tb_printf(tb, "\n");
                        }
                    }
                }
                if (want_read && dev.can_read) {
                    uint8_t in_buf[128];
                    int rn = octans_hid_read_input(&dev, in_buf, sizeof(in_buf), 120);
                    if (rn > 0) {
                        octans_tb_printf(tb, "    PASSIVE_IN (%dB): ", rn);
                        print_hex_line_tb(tb, in_buf, (size_t)rn);
                        octans_tb_printf(tb, "\n");
                    }
                }
                octans_hid_close(&dev);
            }
        }
    }

    if (o->include_bluetooth) {
        octans_tb_printf(tb, "\nOctans Bluetooth Probe: %zu device(s) with DEVPKEY_Bluetooth_Battery\n", bt_n);
        for (size_t i = 0; i < bt_n; ++i) {
            char name_u8[192];
            octans_wide_to_utf8(bts[i].name, name_u8, sizeof(name_u8));
            octans_tb_printf(tb, "  [BT %zu] name=\"%s\" batt=%d%% ble=%d hf=%d cod=0x%06X",
                    i, name_u8, (int)bts[i].battery_percent, bts[i].is_ble,
                    bts[i].is_handsfree, (unsigned)bts[i].class_of_device);
            if (!o->redact_instance_ids) {
                char id_u8[256];
                octans_wide_to_utf8(bts[i].instance_id, id_u8, sizeof(id_u8));
                octans_tb_printf(tb, " id=%s", id_u8);
            }
            octans_tb_printf(tb, "\n");
        }
    }

    return tb->truncated ? OCTANS_ERR_BUFFER_TOO_SMALL : OCTANS_OK;
}

int octans_probe_run(const octans_probe_opts_t *opts, FILE *out) {
    if (!out) out = stdout;
    octans_textbuf_t tb;
    octans_tb_init(&tb, NULL, 0, out);
    return octans_probe_run_tb(opts, &tb);
}

int octans_probe_dump(int raw_feature_dump, FILE *out) {
    octans_probe_opts_t opts = {1, raw_feature_dump, 1, 0};
    return octans_probe_run(&opts, out);
}
