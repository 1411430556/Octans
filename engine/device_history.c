#include "device_history.h"
#include "family_request.h"

#include <windows.h>
#include <string.h>
#include <wchar.h>

void octans_history_load(octans_device_history_t *history, const wchar_t *ini) {
    memset(history, 0, sizeof(*history));
    if (GetPrivateProfileStructW(L"DeviceProtection", L"RoutesV2", history->entries,
                                 sizeof(history->entries), ini)) return;
    memset(history->entries, 0, sizeof(history->entries));
    wchar_t exists[2];
    if (GetPrivateProfileStringW(L"DeviceProtection", L"RoutesV2", L"", exists, 2, ini)) return;
    uint64_t old[64][2];
    if (GetPrivateProfileStructW(L"DeviceProtection", L"RoutesV1", old, sizeof(old), ini)) {
        for (size_t i = 0; i < ARRAYSIZE(old); ++i)
            history->entries[i] = (octans_route_t){old[i][0], old[i][1], 0};
    }
}

int octans_history_save(const octans_device_history_t *history, const wchar_t *ini) {
    return WritePrivateProfileStructW(L"DeviceProtection", L"RoutesV2", (void *)history->entries,
                                      sizeof(history->entries), ini) != 0;
}

int octans_reading_is_live(const octans_proto_reading_t *r) {
    return r->valid && !r->cached_reading && !r->offline && !r->asleep &&
           r->power_state != OCTANS_PWR_OFFLINE && r->power_state != OCTANS_PWR_SLEEPING &&
           r->battery_percent >= 0 && r->battery_percent <= 100;
}

static uint64_t hash_bytes(uint64_t h, const void *data, size_t n) {
    const unsigned char *bytes = data;
    for (size_t i = 0; i < n; ++i) h = (h ^ bytes[i]) * 1099511628211ULL;
    return h;
}

static uint64_t hash_string(uint64_t h, const wchar_t *s) {
    return hash_bytes(h, s, (wcslen(s) + 1) * sizeof(*s));
}

uint64_t octans_history_view(const char *id) {
    return id && *id ? hash_bytes(14695981039346656037ULL, id, strlen(id)) : 0;
}

static uint64_t interface_key(const octans_hid_info_t *h, int portable) {
    const uint16_t caps[] = {h->vid, h->pid, h->version, (uint16_t)h->interface_num,
                             h->usage_page, h->usage, h->input_len, h->output_len, h->feature_len,
                             (uint16_t)h->is_bluetooth, (uint16_t)h->is_system_exclusive};
    uint64_t key = hash_bytes(14695981039346656037ULL, caps, sizeof(caps));
    if (!portable) key = hash_string(key, h->path);
    key = hash_string(key, h->product);
    key = hash_string(key, h->manufacturer);
    return hash_string(key, h->serial);
}

/* The topology signature is always port-specific, even for serial devices. */
uint64_t octans_group_signature(const octans_hid_info_t *all, size_t count, size_t i) {
    uint64_t key = octans_history_view(all[i].group_key);
    for (size_t k = 0; k < count; ++k)
        if (!strcmp(all[k].group_key, all[i].group_key)) key += interface_key(all+k, 0);
    return key;
}

/* Only reuse across ports with a nontrivial, unambiguous serial. A duplicate
 * serial, ambiguous collection or incomplete sibling falls back to local matching. */
static uint64_t device_key(const octans_hid_info_t *all, size_t count, size_t i, int *portable) {
    const octans_hid_info_t *h = all+i;
    if (!h->group_key[0] || !h->vid || !h->pid) return 0;
    size_t len = wcslen(h->serial);
    int strong = h->unique_usb_id && len >= 8 && len < 63 && wcscmp(h->serial, h->product) &&
                 wcscmp(h->serial, L"12345678") && wcscmp(h->serial, L"0123456789");
    unsigned changes = 0;
    for (size_t k = 1; k < len; ++k) changes += h->serial[k] != h->serial[k-1];
    strong &= changes >= 4;
    uint64_t caps = 0;
    for (size_t k = 0; k < count; ++k) {
        if (strcmp(all[k].group_key, h->group_key)) {
            if (strong && all[k].vid == h->vid && all[k].pid == h->pid &&
                !_wcsicmp(h->serial, all[k].serial)) strong = 0;
            continue;
        }
        if (!all[k].path[0] || all[k].open_error || !all[k].usage_page) return 0;
        if (!all[k].unique_usb_id || wcscmp(h->serial, all[k].serial)) strong = 0;
        uint64_t part = interface_key(all+k, 1);
        if (k != i && part == interface_key(h, 1)) strong = 0;
        caps += part;
    }
    *portable = strong;
    uint64_t key = strong ? hash_string(caps, h->serial) : octans_group_signature(all, count, i);
    if (h->vid == 0x0B05 && h->pid == 0x1ACE) key ^= h->usage_page;
    return key;
}

static uint64_t route_key(const octans_hid_info_t *h, const proto_entry_t *p, int portable) {
    /* Variant IDs are append-only. Decode table constants, omit pointers and padding. */
    const uint16_t fields[] = {
        octans_dec16(p->vid, 1), octans_dec16(p->pid, 2),
        octans_dec16(p->usage_page, 3), octans_dec16(p->usage, 4),
        (uint16_t)p->interface_num, p->kind, p->conn, p->family, p->variant,
        p->tx, octans_dec8(p->report_id, 5), p->flags
    };
    uint64_t key = hash_bytes(interface_key(h, portable), fields, sizeof(fields));
    key = hash_bytes(key, p->brand, strlen(p->brand)+1);
    return hash_bytes(key, p->name, strlen(p->name)+1);
}

static size_t find_entry(const octans_device_history_t *history, uint64_t key) {
    size_t i = 0;
    while (i < ARRAYSIZE(history->entries) && history->entries[i].device &&
           history->entries[i].device != key) ++i;
    return i;
}

uint64_t octans_history_lookup(const octans_device_history_t *history,
                               const octans_hid_info_t *all, size_t count, size_t i) {
    int portable;
    uint64_t key = device_key(all, count, i, &portable);
    size_t slot = find_entry(history, key);
    return key && slot < ARRAYSIZE(history->entries) ? history->entries[slot].view : 0;
}

void octans_history_begin(octans_device_history_t *history,
                          const octans_hid_info_t *all, size_t count) {
    history->active = 0;
    for (size_t i = 0; i < count && history->entries[0].device; ++i) {
        int portable;
        uint64_t key = device_key(all, count, i, &portable);
        size_t slot = find_entry(history, key);
        if (key && slot < 64 && history->entries[slot].device)
            history->active |= 1ULL << slot;
    }
    for (size_t j = 0; j < 64; ++j)
        if (!(history->active & (1ULL << j))) history->pending[j] = 0;
}

int octans_history_learn(octans_device_history_t *history,
                         const octans_hid_info_t *all, size_t count, size_t i,
                         const proto_entry_t *entry, uint64_t view) {
    int portable;
    uint64_t device = device_key(all, count, i, &portable);
    if (!device) return 0;
    size_t slot = find_entry(history, device);
    if (!entry) {
        if (slot < 64) history->pending[slot] = 0;
        return 0;
    }
    octans_route_t route = {device, route_key(all+i, entry, portable), view};
    int changed = 1;
    if (slot == 64) {
        while (slot && (history->active & (1ULL << (slot-1)))) --slot;
        if (!slot) return 0;
        --slot;
    } else if (history->entries[slot].device) {
        const octans_route_t *prev = history->entries+slot;
        if (prev->route != route.route && history->pending[slot] != route.route) {
            history->pending[slot] = route.route;
            return 0;
        }
        if (!view) route.view = prev->view;
        changed = prev->route != route.route || prev->view != route.view;
    }
    /* Touch in memory. Persist the recent order only on a material change. */
    memmove(history->entries+1, history->entries, slot * sizeof(route));
    memmove(history->pending+1, history->pending, slot * sizeof(uint64_t));
    uint64_t below = (1ULL << slot) - 1;
    history->active = (history->active & ~(below | (1ULL << slot))) |
                      ((history->active & below) << 1) | 1;
    history->entries[0] = route;
    history->pending[0] = 0;
    history->dirty |= changed;
    return changed;
}

/* Only ordinary Output probes can yield priority. Feature may be read-only.
 * A listener, a dedicated session or a stop-on-timeout rule must keep its turn. */
static int can_yield(const proto_entry_t *p) {
    return (p->tx == TX_OUTPUT_REPORT || p->tx == TX_OUTPUT_INTR) &&
           !(p->flags & PROTO_F_PASSIVE_ONLY) && p->variant != VAR_RAZER_BARRACUDA_X_RACE &&
           p->variant != VAR_KB_WOB_RAINY75V2 && p->variant != VAR_KB_BYTECH_W8K &&
           p->variant != VAR_RAPOO_MOUSE_R7 && p->variant != VAR_INDEP_INCOTT_09 &&
           !(p->variant == VAR_KB_MCHOSE_BY && (p->flags & PROTO_F_WIRED) &&
             octans_dec16(p->vid, 1) == 0x258A) &&
           p->variant != VAR_KB_LEOBOG_BYTECH && p->variant != VAR_RAPOO_AESCO_BA;
}

uint16_t octans_history_preferred(const octans_device_history_t *history,
                                  const octans_hid_info_t *all, size_t count, size_t i,
                                  const proto_entry_t *table, size_t rows) {
    if (!history->entries[0].device || rows > UINT16_MAX) return 0;
    int portable;
    uint64_t device = device_key(all, count, i, &portable);
    if (!device) return 0;
    uint64_t route = 0;
    for (size_t j = 0; j < ARRAYSIZE(history->entries); ++j) {
        if (history->entries[j].device == device) {
            route = history->entries[j].route;
            break;
        }
    }
    if (!route) return 0;
    for (size_t p = 0; p < rows; ++p) {
        const proto_entry_t *entry = table+p;
        if (entry->variant == VAR_INDEP_AULA_SC900 || !octans_proto_matches_iface(entry, all+i) ||
            route_key(all+i, entry, portable) != route) continue;
        /* Never bypass an earlier safety-sensitive candidate on a sibling.
         * Exact and wildcard phases are independently ordered by the caller. */
        int wild = octans_dec16(entry->pid, 2) == 0xFFFF;
        for (size_t k = 0; k <= i; ++k) {
            if (strcmp(all[k].group_key, all[i].group_key)) continue;
            for (size_t j = 0; j < (k == i ? p : rows); ++j) {
                const proto_entry_t *before = table+j;
                if ((octans_dec16(before->pid, 2) == 0xFFFF) != wild ||
                    !octans_proto_matches_iface(before, all+k)) continue;
                /* Never move a terminal probe above another matching route.
                 * Silence on a terminal probe claims all its siblings. */
                if (can_yield(before) && can_yield(entry)) continue;
                /* The YDX runner rejects mouse/keyboard collections before opening them. */
                if (before->variant == VAR_INDEP_EWEADN_YDX && all[k].is_system_exclusive) continue;
                return 0;
            }
        }
        return (uint16_t)(p+1);
    }
    return 0;
}
