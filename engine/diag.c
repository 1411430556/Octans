#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "diag.h"
#include "../core/ble_adverts.h"
#include "../core/bluetooth.h"
#include "../core/hid_dev.h"
#include "../core/hid_enum.h"
#include "../core/hid_parse.h"
#include "../core/xinput.h"
#include "../engine/user_rules.h"
#include "../include/octans_textbuf.h"
#include "../include/octans_version.h"

#include <stdio.h>
#include <string.h>
#include <wchar.h>

#define DIAG_TOTAL_BUDGET_MS 6000u
#define DIAG_MAX_GROUPS 64
#define DIAG_SCRATCH_BYTES 32768u

typedef struct diag_group {
    uint32_t hash;
    uint16_t vid;
    uint16_t pid;
    char label[8];
    int first_iface;
    int marked;
    char mfr[128];
    char prod[128];
} diag_group_t;

static int contains_ci(const wchar_t *s, const wchar_t *needle) {
    if (!s || !needle || !needle[0]) return 0;
    size_t n = wcslen(needle);
    for (const wchar_t *p = s; *p; ++p) if (_wcsnicmp(p, needle, n) == 0) return 1;
    return 0;
}

static int is_word_sep(wchar_t c) {
    return c == L' ' || c == L'\t' || c == L'/' || c == L'-' || c == L'_' ||
           c == L',' || c == L'.' || c == L'(' || c == L')' || c == L'+';
}

/* Model hint words shorter than 3 characters (e.g. "G") are too generic to match. */
static int model_words_match(const wchar_t *text, const wchar_t *model) {
    if (!text || !model) return 0;
    const wchar_t *p = model;
    while (*p) {
        while (*p && is_word_sep(*p)) ++p;
        const wchar_t *start = p;
        while (*p && !is_word_sep(*p)) ++p;
        size_t len = (size_t)(p - start);
        if (len >= 3) {
            wchar_t word[64];
            if (len >= 64) len = 63;
            wmemcpy(word, start, len);
            word[len] = L'\0';
            if (contains_ci(text, word)) return 1;
        }
    }
    return 0;
}

static const char *conn_name(int c) {
    if (c == 1) return "2.4G";
    if (c == 2) return "Bluetooth";
    if (c == 3) return "Wired";
    return "unknown";
}

static const char *view_conn_name(octans_conn_kind_t c) {
    switch (c) {
        case OCTANS_CONN_DONGLE_24G: return "2.4G";
        case OCTANS_CONN_BLUETOOTH:  return "Bluetooth";
        case OCTANS_CONN_WIRED:      return "Wired";
        case OCTANS_CONN_NEARLINK:   return "NearLink";
        default:                     return "unknown";
    }
}

const char *octans_diag_power_name(octans_power_state_t state) {
    switch (state) {
        case OCTANS_PWR_DISCHARGING: return "discharging";
        case OCTANS_PWR_CHARGING: return "charging";
        case OCTANS_PWR_FULL: return "full";
        case OCTANS_PWR_SLEEPING: return "sleeping";
        case OCTANS_PWR_OFFLINE: return "offline";
        default: return "unknown";
    }
}

static const char *device_kind_name(octans_device_kind_t kind) {
    static const char *const kinds[] = {
        "unknown", "mouse", "keyboard", "headset", "earbuds", "gamepad", "stylus", "speaker", "other"
    };
    return (unsigned)kind < sizeof(kinds) / sizeof(kinds[0]) ? kinds[kind] : "unknown";
}

static void safe_name(const wchar_t *in, char *out, size_t cap) {
    if (!out || cap == 0) return;
    octans_wide_to_utf8(in, out, cap);
    for (size_t i = 0; out[i]; ++i) {
        unsigned char c = (unsigned char)out[i];
        if (c < 0x20u) out[i] = ' ';
        else if (out[i] == '"') out[i] = '\'';
    }
}

static void query_os_version(unsigned long *major, unsigned long *minor, unsigned long *build) {
    *major = 0; *minor = 0; *build = 0;
    HMODULE mod = LoadLibraryW(L"ntdll.dll");
    if (mod) {
        typedef LONG (WINAPI *rtl_get_version_fn)(void *);
        rtl_get_version_fn fn = (rtl_get_version_fn)GetProcAddress(mod, "RtlGetVersion");
        struct { ULONG size; ULONG major; ULONG minor; ULONG build; ULONG platform; wchar_t csd[128]; } info;
        memset(&info, 0, sizeof(info)); info.size = sizeof(info);
        if (fn && fn(&info) == 0) { *major = info.major; *minor = info.minor; *build = info.build; }
        FreeLibrary(mod);
    }
}

static const char *arch_name(void) {
#if defined(_M_ARM64) || defined(__aarch64__)
    return "arm64";
#elif defined(_M_X64) || defined(__x86_64__)
    return "x64";
#elif defined(_M_IX86) || defined(__i386__)
    return "x86";
#else
    return "unknown";
#endif
}

static void query_locale(wchar_t *out, size_t cap) {
    if (!out || cap == 0) return;
    out[0] = L'\0';
    typedef int (WINAPI *get_locale_fn)(wchar_t *, int);
    HMODULE k32 = GetModuleHandleW(L"kernel32.dll");
    if (k32) {
        get_locale_fn fn = (get_locale_fn)GetProcAddress(k32, "GetUserDefaultLocaleName");
        if (fn) fn(out, (int)cap);
    }
    if (!out[0]) wcscpy(out, L"unknown");
}

static void get_devices_ini_path(wchar_t *out, size_t cap) {
    out[0] = L'\0';
    wchar_t appdata[MAX_PATH] = {};
    DWORD n = GetEnvironmentVariableW(L"APPDATA", appdata, MAX_PATH);
    if (n > 0 && n < MAX_PATH - 32) {
        _snwprintf(out, cap - 1, L"%ls\\Octans\\devices.ini", appdata);
        out[cap - 1] = L'\0';
    } else {
        wcsncpy(out, L"devices.ini", cap - 1);
        out[cap - 1] = L'\0';
    }
}

static size_t count_user_rules(int *portable_found) {
    wchar_t path[MAX_PATH] = {};
    octans_user_rule_t rules[OCTANS_MAX_USER_RULES];
    get_devices_ini_path(path, MAX_PATH);
    size_t count = octans_user_rules_load_file(path, rules, OCTANS_MAX_USER_RULES);
    if (portable_found) *portable_found = 0;

    wchar_t exe[MAX_PATH] = {};
    DWORD n = GetModuleFileNameW(NULL, exe, MAX_PATH);
    if (n > 0 && n < MAX_PATH) {
        wchar_t *slash = wcsrchr(exe, L'\\');
        if (slash) {
            *slash = L'\0';
            wchar_t local[MAX_PATH] = {};
            _snwprintf(local, MAX_PATH - 1, L"%ls\\devices.ini", exe);
            local[MAX_PATH - 1] = L'\0';
            if (local[0] && _wcsicmp(local, path) != 0) {
                size_t extra = octans_user_rules_load_file(
                    local, rules + count, OCTANS_MAX_USER_RULES - count);
                if (extra > 0) {
                    if (portable_found) *portable_found = 1;
                    count += extra;
                }
            }
        }
    }
    return count;
}

int octans_diag_hint_matches(const wchar_t *manufacturer, const wchar_t *product,
                             const wchar_t *brand_hint, const wchar_t *model_hint) {
    if (brand_hint && brand_hint[0] &&
        (contains_ci(manufacturer, brand_hint) || contains_ci(product, brand_hint))) {
        return 1;
    }
    if (model_hint && model_hint[0] &&
        (model_words_match(manufacturer, model_hint) ||
         model_words_match(product, model_hint))) {
        return 1;
    }
    return 0;
}

static int is_direct_marked(const octans_hid_info_t *it, const octans_diag_opts_t *o) {
    if (!o || !it) return 0;
    return octans_diag_hint_matches(it->manufacturer, it->product,
                                    o->brand_hint, o->model_hint);
}

static void make_group_label(int index, char out[8]) {
    /* A..Z, AA..AZ, BA.. */
    char tmp[8] = {};
    int n = 0;
    int v = index;
    do {
        tmp[n++] = (char)('A' + (v % 26));
        v = v / 26 - 1;
    } while (v >= 0 && n < 7);
    for (int i = 0; i < n; ++i) out[i] = tmp[n - 1 - i];
    out[n] = '\0';
}

static void append_hex_line(octans_textbuf_t *tb, const uint8_t *data, size_t len) {
    size_t limit = len > 48 ? 48 : len;
    for (size_t i = 0; i < limit; ++i) octans_tb_printf(tb, "%02X ", data[i]);
    if (len > limit) octans_tb_printf(tb, "... omitted=%zuB", len - limit);
}

/* HID strings are supplied by firmware. Keep normal model names, but drop
   free-form Bluetooth aliases and fields containing identifiers or paths. */
static int private_label(const wchar_t *s, const wchar_t *serial) {
    if (contains_ci(s, serial) || wcspbrk(s, L"@\\/\"#:{}") ||
        contains_ci(s, L"serial") || contains_ci(s, L"序列号") || contains_ci(s, L"序號") ||
        contains_ci(s, L"BTHENUM") || contains_ci(s, L"BTHLE")) return 1;
    unsigned hex = 0;
    const wchar_t *start = s;
    for (; *s; ++s) {
        if ((s == start || wcschr(L" _-([", s[-1])) && !_wcsnicmp(s, L"SN", 2) &&
            s[2] && wcschr(L" =_-.0123456789", s[2])) return 1;
        if (*s < 32 || (*s >= 127 && *s <= 160) || (*s >= 0x200b && *s <= 0x202f) ||
            (*s >= 0x2060 && *s <= 0x206f) || *s == 0xfeff) return 1;
        if (wcschr(L"0123456789abcdefABCDEF", *s)) {
            if (++hex >= 12) return 1;
        } else if (*s != '-' && *s != '.' && *s != ' ' && *s != '_') hex = 0;
    }
    return 0;
}

void octans_agent_redact_names(octans_hid_info_t *it) {
    if (private_label(it->manufacturer, it->serial)) wcscpy(it->manufacturer, L"[redacted]");
    if (it->is_bluetooth || private_label(it->product, it->serial)) wcscpy(it->product, L"[redacted]");
}

int octans_engine_collect_diagnostics(octans_engine_t *eng,
                                      const octans_diag_opts_t *opts,
                                      char *buf,
                                      size_t cap) {
    if (!buf || cap < 512u) return OCTANS_ERR_INVALID_ARG;
    buf[0] = '\0';

    octans_diag_opts_t empty;
    memset(&empty, 0, sizeof(empty));
    const octans_diag_opts_t *o = opts ? opts : &empty;
    const uint64_t report_start = GetTickCount64();

    const size_t summary_reserve = 320u;
    const size_t body_cap = cap - summary_reserve;
    octans_textbuf_t tb;

    HANDLE mutex = CreateMutexW(NULL, FALSE, L"Local\\OctansHidPollMutex");
    DWORD lock = mutex ? octans_hid_wait(mutex, 5000u) : WAIT_FAILED;
    int lock_ok = lock == WAIT_OBJECT_0 || lock == WAIT_ABANDONED;

    if (o->kind == OCTANS_DIAG_AGENT_PROBE && (!lock_ok || octans_hid_paused())) {
        if (lock_ok) ReleaseMutex(mutex);
        if (mutex) CloseHandle(mutex);
        return OCTANS_ERR_TIMEOUT;
    }

    octans_hid_info_t ifaces[OCTANS_MAX_HID_IFACES];
    size_t n = octans_hid_enumerate(ifaces, OCTANS_MAX_HID_IFACES);
    octans_bt_battery_t bts[OCTANS_MAX_BT_DEVICES];
    size_t bt_n = octans_hid_paused() ? 0 : octans_bt_enumerate(bts, OCTANS_MAX_BT_DEVICES);
    octans_xinput_battery_t xdev[OCTANS_MAX_XINPUT_SLOTS];
    size_t x_n = octans_hid_paused() ? 0 : octans_xinput_enumerate(xdev, OCTANS_MAX_XINPUT_SLOTS);
    octans_device_view_t views[OCTANS_MAX_DEVICES];
    size_t loaded_rules = 0;
    int cache_ready = octans_diag_cache_ready(eng, &loaded_rules);
    size_t recognized = eng ? octans_engine_get_devices(eng, views, OCTANS_MAX_DEVICES) : 0;

    /* Two-pass matching: direct brand/model hits, then every interface sharing that VID. */
    int direct_marks[OCTANS_MAX_HID_IFACES];
    int marks[OCTANS_MAX_HID_IFACES];
    memset(direct_marks, 0, sizeof(direct_marks));
    memset(marks, 0, sizeof(marks));
    for (size_t i = 0; i < n; ++i) direct_marks[i] = is_direct_marked(&ifaces[i], o);
    for (size_t i = 0; i < n; ++i) {
        if (direct_marks[i]) marks[i] = 1;
    }
    for (size_t i = 0; i < n; ++i) {
        if (!direct_marks[i] || ifaces[i].vid == 0) continue;
        for (size_t j = 0; j < n; ++j) {
            if (ifaces[j].vid == ifaces[i].vid) marks[j] = 1;
        }
    }
    size_t marked = 0;
    size_t vendor = 0;
    int has_bt_hid = 0;
    for (size_t i = 0; i < n; ++i) {
        if (marks[i]) ++marked;
        if (ifaces[i].is_bluetooth) has_bt_hid = 1;
        if (ifaces[i].usage_page >= 0xFF00u) ++vendor;
    }

    /* Group interfaces by physical container (hashed) for the [devices] section. */
    octans_hid_topology_t topos[OCTANS_MAX_HID_IFACES];
    int iface_group[OCTANS_MAX_HID_IFACES];
    diag_group_t groups[DIAG_MAX_GROUPS];
    size_t group_n = 0;
    memset(groups, 0, sizeof(groups));
    for (size_t i = 0; i < n; ++i) {
        octans_hid_query_topology(ifaces[i].path, &topos[i]);
        uint32_t h = topos[i].container_hash;
        if (!h) h = ((uint32_t)ifaces[i].vid << 16) | ifaces[i].pid;
        int gi = -1;
        for (size_t g = 0; g < group_n; ++g) {
            if (groups[g].hash == h) { gi = (int)g; break; }
        }
        if (gi < 0 && group_n < DIAG_MAX_GROUPS) {
            gi = (int)group_n++;
            groups[gi].hash = h;
            groups[gi].vid = topos[i].parent_vid ? topos[i].parent_vid : ifaces[i].vid;
            groups[gi].pid = topos[i].parent_pid ? topos[i].parent_pid : ifaces[i].pid;
            groups[gi].first_iface = (int)i;
            make_group_label(gi, groups[gi].label);
            safe_name(ifaces[i].manufacturer, groups[gi].mfr, sizeof(groups[gi].mfr));
            safe_name(ifaces[i].product, groups[gi].prod, sizeof(groups[gi].prod));
        }
        iface_group[i] = gi;
        if (gi >= 0 && marks[i]) groups[gi].marked = 1;
    }

    unsigned long os_major = 0, os_minor = 0, os_build = 0;
    query_os_version(&os_major, &os_minor, &os_build);
    if (o->kind == OCTANS_DIAG_AGENT_PROBE) {
        octans_tb_init(&tb, buf, cap, NULL);
        octans_tb_printf(&tb, OCTANS_AGENT_PROBE_HEADER " | %s / Windows %lu.%lu.%lu\r\n"
                         "HID=%zu BT=%zu XInput=%zu cached=%zu rules=%zu%s%s\r\n",
                         arch_name(), os_major, os_minor, os_build,
                         n, bt_n, x_n, recognized, loaded_rules,
                         n == OCTANS_MAX_HID_IFACES ? " HID_limit" : "",
                         bt_n == OCTANS_MAX_BT_DEVICES ? " BT_limit" : "");
        /* Same options as the installed diagnostic shortcut: probe --redact.
           Mask names before formatting. Never request raw input or features. */
        for (size_t i = 0; i < n; ++i) octans_agent_redact_names(&ifaces[i]);
        for (size_t i = 0; i < bt_n; ++i) wcscpy(bts[i].name, L"[redacted]");
        const octans_probe_opts_t probe = {1, 0, 1, 1};
        octans_tb_printf(&tb, "Octans v%s\n", OCTANS_VERSION_STR);
        int rc = octans_probe_write_tb(&probe, &tb, ifaces, n, bts, bt_n);
        ReleaseMutex(mutex);
        CloseHandle(mutex);
        if (rc != OCTANS_OK) return rc;
        if (octans_hid_paused()) return OCTANS_ERR_TIMEOUT;

        octans_tb_printf(&tb, "\n[interface groups]\n");
        for (size_t i = 0; i < n; ++i) {
            const octans_hid_info_t *it = &ifaces[i];
            octans_tb_printf(&tb, "[%02zu] group=%s rev=%04X open_error=%d\n", i,
                             iface_group[i] < 0 ? "?" : groups[iface_group[i]].label,
                             it->version, it->open_error);
        }
        octans_tb_printf(&tb, "[local state]\n");
        for (size_t i = 0; i < recognized; ++i)
            octans_tb_printf(&tb, "cached %04X:%04X %s %s %d %s%s\r\n", views[i].vid, views[i].pid,
                             view_conn_name(views[i].conn), device_kind_name(views[i].kind),
                             (int)views[i].battery_percent, octans_diag_power_name(views[i].power_state),
                             views[i].is_estimated ? " estimated" : "");
        for (size_t i = 0; i < bt_n; ++i)
            octans_tb_printf(&tb, "[BT %zu] live=%d\n", i, bts[i].is_connected);
        for (size_t i = 0; i < x_n; ++i)
            octans_tb_printf(&tb, "XInput slot=%u wired=%d batt=%d\r\n",
                             xdev[i].slot, xdev[i].is_wired, (int)xdev[i].battery_percent);
        return tb.truncated ? OCTANS_ERR_BUFFER_TOO_SMALL : (int)tb.len;
    }

    char *body = (char *)HeapAlloc(GetProcessHeap(), 0, body_cap);
    if (!body) {
        if (lock_ok) ReleaseMutex(mutex);
        if (mutex) CloseHandle(mutex);
        return OCTANS_ERR_NOMEM;
    }
    octans_tb_init(&tb, body, body_cap, NULL);
    wchar_t locale_w[64] = {};
    query_locale(locale_w, 64);
    char locale[80];
    safe_name(locale_w, locale, sizeof(locale));

    char brand[192], model[192];
    safe_name(o->brand_hint, brand, sizeof(brand));
    safe_name(o->model_hint, model, sizeof(model));

    octans_tb_printf(&tb, "[meta]\napp=%s arch=%s os=%lu.%lu.%lu (%s) locale=%s mutex=%s\n",
                     OCTANS_VERSION_STR, arch_name(), os_major, os_minor, os_build,
                     os_build >= 22000ul ? "Windows 11" : "Windows 10",
                     locale, lock_ok ? "ok" : "timeout");
    octans_tb_printf(&tb, "hint kind=%s brand=\"%s\" model=\"%s\" conn=%s\n",
                     o->kind ? "bug" : "adapt", brand, model, conn_name(o->conn_hint));

    octans_tb_printf(&tb, "recognition=%s poll_requested=0 budget_ms=%u hid_limit_hit=%d bt_limit_hit=%d\n",
                     cache_ready ? "cached" : eng ? "not_polled" : "no_engine",
                     DIAG_TOTAL_BUDGET_MS, n == OCTANS_MAX_HID_IFACES, bt_n == OCTANS_MAX_BT_DEVICES);
    octans_tb_printf(&tb, "[recognized]\n");
    for (size_t i = 0; i < recognized; ++i) {
        char name[192], bname[128];
        safe_name(views[i].name, name, sizeof(name));
        safe_name(views[i].brand, bname, sizeof(bname));
        char age[32] = "unknown";
        if (views[i].updated_ms > 0) {
            uint64_t now = GetTickCount64();
            uint64_t age_s = (now > views[i].updated_ms) ? (now - views[i].updated_ms) / 1000ull : 0ull;
            snprintf(age, sizeof(age), "%llu", (unsigned long long)age_s);
        }
        octans_tb_printf(&tb,
                         "#%zu brand=\"%s\" name=\"%s\" vid=%04X pid=%04X conn=%s batt=%d power=%s "
                         "kind=%s low=%u est=%u mv=%u signal_pct=%d age_s=%s parts=%u",
                         i + 1u, bname, name, views[i].vid, views[i].pid,
                         view_conn_name(views[i].conn), (int)views[i].battery_percent,
                         octans_diag_power_name(views[i].power_state), device_kind_name(views[i].kind),
                         (unsigned)views[i].is_low_battery, (unsigned)views[i].is_estimated,
                         (unsigned)views[i].voltage_mv, (int)views[i].signal_percent, age,
                         (unsigned)views[i].battery_parts);
        if (views[i].battery_parts) {
            octans_tb_printf(&tb, " left=%d right=%d case=%d", (int)views[i].battery_left,
                             (int)views[i].battery_right, (int)views[i].battery_case);
        }
        octans_tb_printf(&tb, "\n");
    }

    octans_tb_printf(&tb, "[devices]\n");
    for (size_t g = 0; g < group_n; ++g) {
        octans_tb_printf(&tb, "%s%s usb=%04X:%04X rev=%04X bus=%s ifaces=",
                         groups[g].label, groups[g].marked ? "*" : "",
                         groups[g].vid, groups[g].pid,
                         topos[groups[g].first_iface].parent_rev ?
                             topos[groups[g].first_iface].parent_rev : ifaces[groups[g].first_iface].version,
                         topos[groups[g].first_iface].bus[0] ? topos[groups[g].first_iface].bus : "unknown");
        int mls[OCTANS_MAX_HID_IFACES];
        size_t mi_n = 0;
        for (size_t i = 0; i < n; ++i) {
            if (iface_group[i] != (int)g) continue;
            int mi = ifaces[i].interface_num;
            if (mi < 0) continue; /* An enumeration index is not a USB interface number. */
            int dup = 0;
            for (size_t k = 0; k < mi_n; ++k) {
                if (mls[k] == mi) { dup = 1; break; }
            }
            if (!dup) mls[mi_n++] = mi;
        }
        for (size_t a = 0; a < mi_n; ++a) {
            for (size_t b = a + 1; b < mi_n; ++b) {
                if (mls[b] < mls[a]) {
                    int t = mls[a]; mls[a] = mls[b]; mls[b] = t;
                }
            }
        }
        if (!mi_n) octans_tb_printf(&tb, "unknown");
        for (size_t k = 0; k < mi_n; ++k) {
            if (mls[k] >= 0) octans_tb_printf(&tb, "%s%02d", k ? "," : "", mls[k]);
        }
        octans_tb_printf(&tb, " mfr=\"%s\" prod=\"%s\"\n", groups[g].mfr, groups[g].prod);
    }

    /* Keep compact summaries ahead of verbose descriptor dumps. */
    octans_tb_printf(&tb, "[bluetooth]\n");
    for (size_t i = 0; i < bt_n; ++i) {
        char name[192];
        safe_name(bts[i].name, name, sizeof(name));
        octans_tb_printf(&tb, "name=\"%s\" batt=%d ble=%d connected=%d property=%d audio=%d handsfree=%d class=%06X\n",
                         name, (int)bts[i].battery_percent, bts[i].is_ble, bts[i].is_connected,
                         bts[i].has_property, bts[i].has_audio_service, bts[i].is_handsfree,
                         (unsigned)bts[i].class_of_device);
    }

    octans_tb_printf(&tb, "[xinput]\n");
    for (size_t i = 0; i < x_n; ++i) {
        octans_tb_printf(&tb, "slot%u connected=1 batt=%d wired=%d\n",
                         xdev[i].slot, (int)xdev[i].battery_percent, xdev[i].is_wired);
    }

    int portable = 0;
    size_t rules = count_user_rules(&portable);
    octans_tb_printf(&tb, "[rules]\nuser_rules=%zu loaded=%zu portable=%d\n", rules, loaded_rules, portable);

    /* Prioritize direct matches, related VID collections, then other interfaces.
     * Preserve the original enumeration indexes in the output. */
    size_t order[OCTANS_MAX_HID_IFACES], ordered = 0;
    for (int rank = 2; rank >= 0; --rank) {
        for (size_t i = 0; i < n; ++i) {
            if ((direct_marks[i] ? 2 : marks[i] ? 1 : 0) == rank) order[ordered++] = i;
        }
    }
    octans_tb_printf(&tb, "[hid]\n");
    unsigned timeout_skipped = 0, open_failed = 0, feature_ok = 0, feature_failed = 0;
    unsigned feature_skipped = 0, passive_ok = 0, passive_timeout = 0, passive_failed = 0;
    char *scratch = (char *)HeapAlloc(GetProcessHeap(), 0, DIAG_SCRATCH_BYTES);
    if (!scratch) tb.truncated = 1;
    for (size_t idx = 0; idx < ordered; ++idx) {
        size_t i = order[idx];
        const octans_hid_info_t *it = &ifaces[i];
        char mfr[128], prod[128];
        safe_name(it->manufacturer, mfr, sizeof(mfr));
        safe_name(it->product, prod, sizeof(prod));
        const char *dev_label = (iface_group[i] >= 0) ? groups[iface_group[i]].label : "?";

        octans_textbuf_t stb;
        octans_tb_init(&stb, scratch, scratch ? DIAG_SCRATCH_BYTES : 0, NULL);
        uint64_t start = GetTickCount64();

        if (!scratch) {
            octans_tb_printf(&tb, "    SKIP no_scratch\n");
        } else if (start - report_start >= DIAG_TOTAL_BUDGET_MS) {
            ++timeout_skipped;
            octans_tb_printf(&stb, "    SKIP time_budget\n");
        } else if (lock_ok) {
            octans_hid_dev_t dev;
            int want_read = (!it->is_system_exclusive &&
                             (it->usage_page >= 0xFF00u || it->usage_page == 0x000Au) &&
                             it->input_len > 0) ? 1 : 0;
            if (octans_hid_open(it->path, 0, want_read, &dev) == 0) {
                if (!dev.preparsed) octans_tb_printf(&stb, "    CAPS unavailable\n");
                else octans_hid_dump_caps_tb(&dev, &stb);
                if (!it->is_system_exclusive && dev.feature_len > 0) {
                    uint8_t feat_buf[256];
                    size_t flen = dev.feature_len > sizeof(feat_buf) ? sizeof(feat_buf) : dev.feature_len;
                    uint8_t rids[64];
                    size_t rcount = octans_hid_collect_feature_rids(&dev, rids, 64u);
                    size_t k = 0;
                    for (; k < rcount && k < 8u; ++k) {
                        if (GetTickCount64() - report_start >= DIAG_TOTAL_BUDGET_MS) break;
                        if (octans_hid_get_feature(&dev, rids[k], feat_buf, flen) >= 0) {
                            ++feature_ok;
                            octans_tb_printf(&stb, "    FEAT[0x%02X] (%zuB): ", (unsigned)rids[k], flen);
                            append_hex_line(&stb, feat_buf, flen);
                            octans_tb_printf(&stb, "\n");
                        } else {
                            ++feature_failed;
                            octans_tb_printf(&stb, "    FEAT_ERR[0x%02X] err=%d\n",
                                             (unsigned)rids[k], dev.last_error);
                        }
                    }
                    if (k < rcount) {
                        feature_skipped += (unsigned)(rcount - k);
                        octans_tb_printf(&stb, "    FEAT_SKIP count=%zu reason=%s\n",
                                         rcount - k, k == 8u ? "rid_limit" : "time_budget");
                    }
                }
                if (want_read) {
                    uint64_t used = GetTickCount64() - report_start;
                    if (!dev.can_read) {
                        ++passive_failed;
                        octans_tb_printf(&stb, "    PASSIVE_IN unavailable\n");
                    } else if (used >= DIAG_TOTAL_BUDGET_MS) {
                        ++timeout_skipped;
                        octans_tb_printf(&stb, "    PASSIVE_IN skipped=time_budget\n");
                    } else {
                        uint8_t in_buf[128];
                        uint32_t wait = DIAG_TOTAL_BUDGET_MS - (uint32_t)used;
                        if (wait > 60u) wait = 60u;
                        int rn = octans_hid_read_input(&dev, in_buf, sizeof(in_buf), wait);
                        if (rn > 0) {
                            ++passive_ok;
                            octans_tb_printf(&stb, "    PASSIVE_IN (%dB): ", rn);
                            append_hex_line(&stb, in_buf, (size_t)rn);
                            octans_tb_printf(&stb, "\n");
                        } else if (!rn) {
                            ++passive_timeout;
                            octans_tb_printf(&stb, "    PASSIVE_IN timeout_ms=%u\n", wait);
                        } else {
                            ++passive_failed;
                            octans_tb_printf(&stb, "    PASSIVE_IN err=%d\n", dev.last_error);
                        }
                    }
                }
                octans_hid_close(&dev);
            } else {
                ++open_failed;
                octans_tb_printf(&stb, "    OPEN_ERR err=%d\n", dev.last_error);
            }
        } else {
            octans_tb_printf(&stb, "    SKIP mutex_timeout\n");
        }
        uint64_t elapsed = GetTickCount64() - start;

        octans_tb_printf(&tb,
                         "[%02zu]%s VID=%04X PID=%04X MI=%02d UP=%04X:%04X IN=%u OUT=%u FEAT=%u MFR=\"%s\" PROD=\"%s\" dev=%s t=%llums\n",
                         i, marks[i] ? "*" : "", it->vid, it->pid, it->interface_num,
                         it->usage_page, it->usage, it->input_len, it->output_len, it->feature_len,
                         mfr, prod, dev_label, (unsigned long long)elapsed);
        octans_tb_printf(&tb, "    rev=%04X bt=%d exclusive=%d enum_err=%d match=%s caps_in_out_feat=%u/%u/%u\n",
                         it->version, it->is_bluetooth, it->is_system_exclusive, it->open_error,
                         direct_marks[i] ? "direct" : marks[i] ? "same_vid" : "none",
                         it->num_input_value_caps, it->num_output_value_caps, it->num_feature_value_caps);
        if (scratch && stb.len > 0) octans_tb_printf(&tb, "%s", scratch);
        if (stb.truncated) tb.truncated = 1;
        octans_tb_printf(&tb, "\n");
    }

    if (scratch) HeapFree(GetProcessHeap(), 0, scratch);
    if (lock_ok && mutex) ReleaseMutex(mutex);
    if (mutex) CloseHandle(mutex);

    int watcher_active = octans_ble_active();
    if (o->conn_hint == 2 || (!o->conn_hint && (watcher_active || bt_n || has_bt_hid))) {
        int listen_ms = o->ble_listen_ms > 0 ? o->ble_listen_ms : 3000;
        uint64_t remain = 0;
        uint64_t used = GetTickCount64() - report_start;
        if (used < DIAG_TOTAL_BUDGET_MS) remain = DIAG_TOTAL_BUDGET_MS - used;
        if ((uint64_t)listen_ms > remain) listen_ms = (int)remain;
        octans_tb_printf(&tb, "[ble]\nlisten_ms=%d passive=1", listen_ms);
        if (!listen_ms && !watcher_active) {
            octans_tb_printf(&tb, " skipped=time_budget\n");
        } else if (!octans_hid_paused() && (watcher_active || octans_ble_start() == 0)) {
            if (listen_ms > 0) octans_hid_wait(NULL, (DWORD)listen_ms);
            octans_ble_apple_adv_t adv[16];
            size_t an = octans_ble_snapshot(adv, 16);
            octans_tb_printf(&tb, " total=%u apple=%u count=%zu\n",
                             octans_ble_total_reports(), octans_ble_apple_reports(), an);
            for (size_t i = 0; i < an; ++i) {
                octans_tb_printf(&tb,
                                 "model=0x%04X rssi=%d single=%d left=%d right=%d case=%d charging=%u/%u/%u\n",
                                 (unsigned)adv[i].model, (int)adv[i].rssi, (int)adv[i].single,
                                 (int)adv[i].left, (int)adv[i].right, (int)adv[i].box,
                                 adv[i].left_charging, adv[i].right_charging, adv[i].box_charging);
            }
            if (!watcher_active) octans_ble_stop();
        } else {
            octans_tb_printf(&tb, " start_failed=0x%08lX\n", (unsigned long)octans_ble_last_error());
        }
    } else {
        octans_tb_printf(&tb, "[ble]\nskipped=%s\n", o->conn_hint ? "non_bt_hint" : "no_bt_evidence");
    }
    octans_tb_printf(&tb, "[coverage]\nopen_failed=%u feature_ok=%u feature_failed=%u feature_skipped=%u "
                     "passive_ok=%u passive_timeout=%u passive_failed=%u timeout_skipped=%u\n[end]\n",
                     open_failed, feature_ok, feature_failed, feature_skipped, passive_ok,
                     passive_timeout, passive_failed, timeout_skipped);

    int truncated = tb.truncated;
    unsigned long long elapsed = (unsigned long long)(GetTickCount64() - report_start);

    /* Summary first: the UI parses this line for the interface count and size. */
    int slen = snprintf(buf, cap,
                        "#OCTANS-DIAG v1 ifaces=%zu vendor=%zu bt=%zu xinput=%zu recognized=%zu marked=%zu ms=%llu trunc=%d\n",
                        n, vendor, bt_n, x_n, recognized, marked, elapsed, truncated ? 1 : 0);
    if (slen < 0) slen = 0;
    size_t pos = (size_t)slen < cap ? (size_t)slen : cap - 1u;
    size_t body_len = tb.len;
    size_t room = cap - 1u - pos;
    if (body_len > room) {
        body_len = room;
        truncated = 1;
    }
    if (body_len > 0 && body) {
        memcpy(buf + pos, body, body_len);
        pos += body_len;
    }
    buf[pos] = '\0';

    /* If the summary itself claimed no truncation but the body was clipped, patch it. */
    if (truncated) {
        char *mark = strstr(buf, " trunc=0\n");
        if (mark && (size_t)(mark - buf) < 220u) mark[7] = '1';
        static const char kTail[] = "[truncated]\n";
        size_t tail_len = sizeof(kTail) - 1u;
        if (pos + tail_len < cap - 1u) {
            memcpy(buf + pos, kTail, tail_len);
            pos += tail_len;
            buf[pos] = '\0';
        }
    }

    HeapFree(GetProcessHeap(), 0, body);
    return (int)strlen(buf);
}
