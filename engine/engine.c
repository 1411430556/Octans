#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "octans_core.h"
#include "../core/bluetooth.h"
#include "../core/hid_dev.h"
#include "../core/hid_enum.h"
#include "../core/hid_parse.h"
#include "../core/hotplug.h"
#include "../core/xinput.h"
#include "family_request.h"
#include "hidpp.h"
#include "sony_h9.h"
#include "airpods.h"
#include "merge.h"
#include "prototable.h"
#include "user_rules.h"
#include "broad_scan.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

typedef struct {
    wchar_t path[512];
    octans_hid_dev_t dev;
    octans_proto_reading_t latest;
    int seen;
} octans_sc900_session_t;

typedef struct octans_barracuda_receiver {
    const octans_hid_info_t *iface;
    octans_proto_reading_t reading;
    uint64_t next_scan_ms;
    uint64_t last_read_ms;
    int baseline;
    int charging;
    int weak_seen;
} octans_barracuda_receiver_t;

struct octans_engine {
    octans_config_t cfg;
    octans_hotplug_snapshot_t hotplug;
    octans_hid_info_t ifaces[OCTANS_MAX_HID_IFACES];
    uint8_t skip_b87_receiver_query[OCTANS_MAX_HID_IFACES];
    size_t iface_count;
    octans_merge_state_t merge;
    int quit_requested;
    wchar_t ini_path[MAX_PATH];
    wchar_t devices_ini_path[MAX_PATH];
    octans_user_rule_t user_rules[OCTANS_MAX_USER_RULES];
    size_t user_rule_count;
    octans_broad_cache_t broad_cache;
    octans_sc900_session_t sc900_sessions[OCTANS_MAX_DEVICES];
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

static void load_user_rules(octans_engine_t *eng) {
    if (!eng) return;
    eng->user_rule_count = octans_user_rules_load_file(
        eng->devices_ini_path, eng->user_rules, OCTANS_MAX_USER_RULES);

    /* Also load optional portable devices.ini next to executable */
    if (eng->user_rule_count < OCTANS_MAX_USER_RULES) {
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
                    eng->user_rule_count += octans_user_rules_load_file(
                        local_ini,
                        eng->user_rules + eng->user_rule_count,
                        OCTANS_MAX_USER_RULES - eng->user_rule_count);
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

octans_engine_t *octans_engine_create(const octans_config_t *cfg) {
    octans_engine_t *eng = (octans_engine_t *)calloc(1, sizeof(octans_engine_t));
    if (!eng) return NULL;
    if (cfg) {
        eng->cfg = *cfg;
    }
    if (eng->cfg.poll_interval_ms == 0) eng->cfg.poll_interval_ms = 15000u;
    if (eng->cfg.passive_listen_ms == 0) eng->cfg.passive_listen_ms = 250u;
    octans_merge_init(&eng->merge);
    init_ini_path(eng->ini_path, eng->devices_ini_path);
    load_persisted_pin(eng);
    load_persisted_aliases(eng);
    load_user_rules(eng);
    eng->poll_mutex = CreateMutexW(NULL, FALSE, L"Local\\OctansHidPollMutex");
    return eng;
}

void octans_engine_reload_rules(octans_engine_t *eng) {
    if (!eng) return;
    load_user_rules(eng);
    octans_broad_cache_clear(&eng->broad_cache);
}

void octans_engine_destroy(octans_engine_t *eng) {
    if (!eng) return;
    for (size_t i = 0; i < OCTANS_MAX_DEVICES; ++i) {
        octans_hid_close(&eng->sc900_sessions[i].dev);
    }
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
                      const octans_hid_info_t *info, octans_proto_reading_t *out) {
    octans_sc900_session_t *session = NULL;
    for (size_t i = 0; i < OCTANS_MAX_DEVICES; ++i) {
        octans_sc900_session_t *slot = &eng->sc900_sessions[i];
        if (wcscmp(slot->path, info->path) == 0) {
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
    if (!octans_proto_poll_aula_sc900(entry, info, &session->dev, &session->latest)) return 0;
    *out = session->latest;
    return 1;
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
    if (octans_engine_barracuda_wait(eng, UINT32_MAX) != 0u) return;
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
        receiver->next_scan_ms = now_ms + eng->cfg.poll_interval_ms;
        eng->barracuda_deadline_ms = now_ms + 7000u;
        eng->barracuda_active = receiver;
    }

    const int ready = eng->barracuda_capture.dev.can_read ||
                      octans_proto_razer_race_open(&eng->barracuda_capture, receiver->iface);
    const uint32_t delay = ready && now_ms < eng->barracuda_deadline_ms
        ? octans_proto_razer_race_step(&eng->barracuda_capture, sample_limit) : UINT32_MAX;
    const uint64_t finished_ms = GetTickCount64();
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
                                 int want_auto,
                                 int is_initial_poll,
                                 int *group_hit,
                                 octans_proto_reading_t *readings,
                                 size_t *rcount) {
    for (size_t i = 0; i < eng->iface_count && *rcount < 64; ++i) {
        const octans_hid_info_t *info = &eng->ifaces[i];
        if (info->vid == 0u || group_hit[i]) continue;
        for (size_t u = 0; u < eng->user_rule_count && *rcount < 64; ++u) {
            if ((eng->user_rules[u].is_auto ? 1 : 0) != want_auto) continue;
            if (eng->user_rules[u].is_auto && !info->is_bluetooth &&
                octans_proto_skip_generic_iface(info)) continue;
            if (!octans_user_rule_matches_iface(&eng->user_rules[u], info)) continue;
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
            if (ok) {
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

static int poll_devices(octans_engine_t *eng, int force_rescan, int manual) {
    if (!eng) return OCTANS_ERR_INVALID_ARG;

    /* Serialize HID/BT hardware polling across Octans.exe and octans-cli.exe to prevent report contention. */
    if (eng->poll_mutex) {
        DWORD wr = WaitForSingleObject(eng->poll_mutex, 5000u);
        if (wr != WAIT_OBJECT_0 && wr != WAIT_ABANDONED) {
            if (eng->cfg.debug_log) fprintf(stderr, "[octans] could not acquire HID poll mutex\n");
            return (wr == WAIT_TIMEOUT) ? OCTANS_ERR_TIMEOUT : OCTANS_ERR_IO;
        }
    }

    /* The first poll after logon can race receiver wake-up: the interface is
     * present, but the first vendor query times out. Retry known auto-rule
     * devices once before concluding they are absent. */
    int is_initial_poll = !eng->initial_poll_done;

    int hp_changed = octans_hotplug_changed(&eng->hotplug);
    if (force_rescan || hp_changed) {
        eng->iface_count = octans_hid_enumerate(eng->ifaces, OCTANS_MAX_HID_IFACES);
        octans_broad_cache_clear(&eng->broad_cache);
        octans_proto_exclude_b87_receivers(eng->ifaces, eng->iface_count, eng->skip_b87_receiver_query);
        octans_proto_hecate_g5_max_wake_sync(eng->ifaces, eng->iface_count);
        if (eng->cfg.debug_log) {
            fprintf(stderr, "[octans] enumerated %zu HID interface(s)\n", eng->iface_count);
        }
    }

    octans_proto_reading_t readings[64];
    size_t rcount = 0;

    int group_hit[OCTANS_MAX_HID_IFACES];
    memset(group_hit, 0, sizeof(group_hit));
    for (size_t i = 0; i < eng->iface_count; ++i) {
        /* #39: every Output write on this receiver can turn the keyboard lights on. */
        if (eng->skip_b87_receiver_query[i] ||
            (!manual && octans_proto_is_aula_f87v2d_dongle(&eng->ifaces[i]))) {
            group_hit[i] = 1;
        }
    }

    if (eng->barracuda_receivers) {
        for (size_t i = 0; i < OCTANS_MAX_DEVICES; ++i) eng->barracuda_receivers[i].iface = NULL;
    }

    /* Priority 0: Manual user rules from devices.ini (auto rules run after built-in tables) */
    poll_user_rules_pass(eng, 0, is_initial_poll, group_hit, readings, &rcount);

    /* First-generation INZONE receivers expose multiple HID collections and
       one serial battery interface. Query once, unless a user rule matched. */
    int h9_present = 0, h9_claimed = 0;
    for (size_t i = 0; i < eng->iface_count; ++i) {
        const octans_hid_info_t *info = &eng->ifaces[i];
        if (info->is_bluetooth || info->vid != 0x054cu || info->pid != 0x0e53u) continue;
        h9_present = 1;
        h9_claimed |= group_hit[i];
        group_hit[i] = 1;
    }
    if (h9_present && !h9_claimed && rcount < 64 && octans_h9_poll(&readings[rcount]))
        ++rcount;

    /* Family 2: Logitech HID++ */
    rcount += octans_hidpp_poll_all(eng->ifaces, eng->iface_count, readings + rcount, 64u - rcount);

    /* Families 3..15: Data-driven protocol table */
    for (size_t i = 0; i < eng->iface_count; ++i) {
        if (eng->ifaces[i].vid == OCTANS_LOGITECH_VID &&
            eng->ifaces[i].pid != 0x0B1Cu &&
            eng->ifaces[i].pid != 0x0AF7u) {
            group_hit[i] = 1;
        }
    }

    /* Two-pass scan: exact-PID entries first across all interfaces so a sibling collection
     * never receives an unrelated wildcard probe before the device's real interface matches. */
    for (int pass = 0; pass < 2 && rcount < 64; ++pass) {
      for (size_t i = 0; i < eng->iface_count && rcount < 64; ++i) {
        const octans_hid_info_t *info = &eng->ifaces[i];
        if (info->vid == 0u || group_hit[i]) continue;

        for (size_t p = 0; p < g_protocols_count && rcount < 64; ++p) {
            int is_wild = (octans_dec16(g_protocols[p].pid, 2u) == 0xFFFFu);
            if (is_wild != pass) continue;
            if (!octans_proto_matches_iface(&g_protocols[p], info)) continue;
            octans_proto_reading_t r;
            int is_sc900 = (g_protocols[p].variant == VAR_INDEP_AULA_SC900);
            int is_barracuda = (g_protocols[p].variant == VAR_RAZER_BARRACUDA_X_RACE);
            int ok = 0;
            if (is_barracuda) {
                register_barracuda(eng, &g_protocols[p], info);
            } else if (is_sc900) {
                ok = poll_sc900(eng, &g_protocols[p], info, &r);
            } else {
                ok = octans_proto_query_iface_ex(&g_protocols[p], info, eng->ifaces, eng->iface_count,
                                                 eng->cfg.passive_listen_ms, eng->cfg.debug_log, &r);
            }
            if (!ok && !is_sc900 && !is_barracuda) continue;
            if (ok) {
                /* Refine mouse/keyboard kind on generic wildcard rows using sibling HID collections & product string */
                if (is_wild &&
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
                readings[rcount++] = r;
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
    }

    for (size_t i = 0; i < OCTANS_MAX_DEVICES; ++i) {
        octans_sc900_session_t *session = &eng->sc900_sessions[i];
        if (session->path[0] && !session->seen) {
            octans_hid_close(&session->dev);
            session->path[0] = L'\0';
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
    poll_user_rules_pass(eng, 1, is_initial_poll, group_hit, readings, &rcount);

    /* Family 1: Standard HID Battery Usage fallback for groups without vendor hit */
    for (size_t i = 0; i < eng->iface_count && rcount < 64; ++i) {
        const octans_hid_info_t *info = &eng->ifaces[i];
        if (group_hit[i] || info->feature_len == 0 || info->vid == 0u) continue;

        octans_hid_dev_t dev;
        if (octans_hid_open(info->path, 0, 0, &dev) < 0) continue;
        int pct = -1;
        int sig = -1;
        uint16_t up = 0, u = 0;
        if (octans_hid_read_std_battery(&dev, &pct, &sig, &up, &u) == 0 && pct >= 0) {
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
            snprintf(r.source_tag, sizeof(r.source_tag), "std_%04x_%04x", up, u);
            readings[rcount++] = r;
            for (size_t k = 0; k < eng->iface_count; ++k) {
                if (strcmp(eng->ifaces[k].group_key, info->group_key) == 0) group_hit[k] = 1;
            }
        }
        octans_hid_close(&dev);
    }

    /* Family 15.5: Apple AirPods / Beats through BLE proximity advertisements.
     * Shares the "bt:<mac>" identity with the Windows Bluetooth path below, so one card wins
     * on priority instead of showing the coarse system value twice. */
    if (rcount < 64) {
        rcount += octans_airpods_poll(readings + rcount, 64u - rcount, GetTickCount64());
    }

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

    /* XInput Gamepads (Xbox / GameSir / FlyDigi / Beitong / 8BitDo XInput) */
    octans_xinput_battery_t xdevs[OCTANS_MAX_XINPUT_SLOTS];
    size_t x_count = octans_xinput_enumerate(xdevs, OCTANS_MAX_XINPUT_SLOTS);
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
        snprintf(r.source_tag, sizeof(r.source_tag), "xinput");
        readings[rcount++] = r;
    }

    /* Broad Discovery: probe unhit vendor-HID groups once and cache hits to devices.ini */
    if (rcount < 64) {
        size_t broad_n = octans_broad_scan_unknowns(
            eng->ifaces, eng->iface_count, group_hit, &eng->broad_cache,
            eng->devices_ini_path, eng->cfg.debug_log,
            readings + rcount, 64u - rcount);
        if (broad_n > 0) {
            rcount += broad_n;
            load_user_rules(eng);
        }
    }

    const uint64_t now_ms = GetTickCount64();
    if (eng->barracuda_receivers) {
        for (size_t i = 0; i < OCTANS_MAX_DEVICES; ++i) {
            octans_barracuda_receiver_t *receiver = &eng->barracuda_receivers[i];
            if (!receiver->iface) {
                if (eng->barracuda_active == receiver) close_barracuda_capture(eng);
                memset(receiver, 0, sizeof(*receiver));
            } else if (receiver->reading.valid && rcount < 64 &&
                       now_ms - receiver->last_read_ms <= (uint64_t)eng->cfg.poll_interval_ms + 7000u) {
                readings[rcount++] = receiver->reading;
            }
        }
    }
    octans_merge_apply(&eng->merge, readings, rcount, now_ms);

    eng->initial_poll_done = 1;
    if (eng->poll_mutex) ReleaseMutex(eng->poll_mutex);
    notify_devices(eng);
    if (!eng->cfg.ui_notify && eng->barracuda_receivers) read_barracuda_headless(eng);
    return OCTANS_OK;
}

int octans_engine_poll(octans_engine_t *eng, int force_rescan) {
    return poll_devices(eng, force_rescan, force_rescan != 0);
}

int octans_engine_poll_background(octans_engine_t *eng, int force_rescan) {
    return poll_devices(eng, force_rescan, 0);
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

static int ops_get_autostart(void *ctx) {
    (void)ctx;
    HKEY hkey = NULL;
    if (RegOpenKeyExW(HKEY_CURRENT_USER,
                      L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",
                      0,
                      KEY_READ,
                      &hkey) != ERROR_SUCCESS) {
        return 0;
    }
    DWORD type = 0;
    DWORD sz = 0;
    LONG rc = RegQueryValueExW(hkey, L"Octans", NULL, &type, NULL, &sz);
    RegCloseKey(hkey);
    return (rc == ERROR_SUCCESS && type == REG_SZ && sz > sizeof(wchar_t)) ? 1 : 0;
}

static int ops_set_autostart(void *ctx, int enabled) {
    (void)ctx;
    HKEY hkey = NULL;
    if (RegOpenKeyExW(HKEY_CURRENT_USER,
                      L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",
                      0,
                      KEY_QUERY_VALUE | KEY_SET_VALUE,
                      &hkey) != ERROR_SUCCESS) {
        return -1;
    }
    LONG rc;
    if (enabled) {
        wchar_t exe[MAX_PATH];
        DWORD len = GetModuleFileNameW(NULL, exe, MAX_PATH);
        if (len == 0 || len >= MAX_PATH) {
            RegCloseKey(hkey);
            return -1;
        }
        wchar_t cmd[MAX_PATH + 16];
        _snwprintf(cmd, MAX_PATH + 15, L"\"%ls\" --silent", exe);
        cmd[MAX_PATH + 15] = L'\0';

        /* app_main calls this on every start (including logon autostart) to
           keep the Run path in sync with a moved portable exe. Skip the write
           when the command is already identical: rewriting the same value
           every boot is needless registry churn and trips startup monitors. */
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

static void print_hex_line(FILE *out, const uint8_t *data, size_t len) {
    size_t limit = len > 48 ? 48 : len;
    for (size_t i = 0; i < limit; ++i) {
        fprintf(out, "%02X ", data[i]);
    }
    if (len > limit) fprintf(out, "...");
}

int octans_probe_run(const octans_probe_opts_t *opts, FILE *out) {
    if (!out) out = stdout;
    const octans_probe_opts_t def = {1, 0, 1, 0};
    const octans_probe_opts_t *o = opts ? opts : &def;

    octans_hid_info_t ifaces[OCTANS_MAX_HID_IFACES];
    size_t n = octans_hid_enumerate(ifaces, OCTANS_MAX_HID_IFACES);
    fprintf(out, "Octans HID Probe: %zu interface(s) enumerated\n", n);

    for (size_t i = 0; i < n; ++i) {
        const octans_hid_info_t *it = &ifaces[i];
        char prod[192], mfr[192];
        octans_wide_to_utf8(it->product, prod, sizeof(prod));
        octans_wide_to_utf8(it->manufacturer, mfr, sizeof(mfr));

        fprintf(out,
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
                    octans_hid_dump_caps(&dev, out);
                }
                if (o->raw_feature_dump && dev.feature_len > 0) {
                    uint8_t feat_buf[256];
                    size_t flen = dev.feature_len > sizeof(feat_buf) ? sizeof(feat_buf) : dev.feature_len;
                    /* Try report ID 0x00 and any Feature ValueCap report IDs safely. */
                    uint8_t seen_rids[64];
                    size_t rcount = octans_hid_collect_feature_rids(&dev, seen_rids, 64u);

                    for (size_t k = 0; k < rcount; ++k) {
                        if (octans_hid_get_feature(&dev, seen_rids[k], feat_buf, flen) >= 0) {
                            fprintf(out, "    FEAT[0x%02X] (%zuB): ", (unsigned)seen_rids[k], flen);
                            print_hex_line(out, feat_buf, flen);
                            fprintf(out, "\n");
                        }
                    }
                }
                if (want_read && dev.can_read) {
                    uint8_t in_buf[128];
                    int rn = octans_hid_read_input(&dev, in_buf, sizeof(in_buf), 120);
                    if (rn > 0) {
                        fprintf(out, "    PASSIVE_IN (%dB): ", rn);
                        print_hex_line(out, in_buf, (size_t)rn);
                        fprintf(out, "\n");
                    }
                }
                octans_hid_close(&dev);
            }
        }
    }

    if (o->include_bluetooth) {
        octans_bt_battery_t bts[OCTANS_MAX_BT_DEVICES];
        size_t bt_n = octans_bt_enumerate(bts, OCTANS_MAX_BT_DEVICES);
        fprintf(out, "\nOctans Bluetooth Probe: %zu device(s) with DEVPKEY_Bluetooth_Battery\n", bt_n);
        for (size_t i = 0; i < bt_n; ++i) {
            char name_u8[192];
            octans_wide_to_utf8(bts[i].name, name_u8, sizeof(name_u8));
            fprintf(out, "  [BT %zu] name=\"%s\" batt=%d%% ble=%d hf=%d cod=0x%06X",
                    i, name_u8, (int)bts[i].battery_percent, bts[i].is_ble,
                    bts[i].is_handsfree, (unsigned)bts[i].class_of_device);
            if (!o->redact_instance_ids) {
                char id_u8[256];
                octans_wide_to_utf8(bts[i].instance_id, id_u8, sizeof(id_u8));
                fprintf(out, " id=%s", id_u8);
            }
            fputc('\n', out);
        }
    }

    return OCTANS_OK;
}

int octans_probe_dump(int raw_feature_dump, FILE *out) {
    octans_probe_opts_t opts = {1, raw_feature_dump, 1, 0};
    return octans_probe_run(&opts, out);
}
