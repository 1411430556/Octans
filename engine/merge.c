#include "merge.h"
#include "prototable.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

void octans_merge_init(octans_merge_state_t *m) {
    if (!m) return;
    memset(m, 0, sizeof(*m));
}

void octans_merge_set_pin(octans_merge_state_t *m, const char *device_id) {
    if (!m) return;
    if (!device_id || !device_id[0]) {
        m->pinned_id[0] = '\0';
        return;
    }
    strncpy(m->pinned_id, device_id, sizeof(m->pinned_id) - 1);
    m->pinned_id[sizeof(m->pinned_id) - 1] = '\0';
}

static const wchar_t *find_saved_alias(const octans_merge_state_t *m, const char *device_id) {
    if (!m || !device_id || !device_id[0]) return NULL;
    for (size_t i = 0; i < m->saved_alias_count && i < OCTANS_MAX_DEVICES; ++i) {
        if (strcmp(m->saved_aliases[i].id, device_id) == 0 && m->saved_aliases[i].alias[0]) {
            return m->saved_aliases[i].alias;
        }
    }
    return NULL;
}

static void store_saved_alias(octans_merge_state_t *m, const char *device_id, const wchar_t *alias) {
    if (!m || !device_id || !device_id[0]) return;
    size_t found = m->saved_alias_count;
    for (size_t i = 0; i < m->saved_alias_count && i < OCTANS_MAX_DEVICES; ++i) {
        if (strcmp(m->saved_aliases[i].id, device_id) == 0) {
            found = i;
            break;
        }
    }

    if (!alias || !alias[0]) {
        if (found < m->saved_alias_count) {
            for (size_t i = found; i + 1 < m->saved_alias_count; ++i) {
                m->saved_aliases[i] = m->saved_aliases[i + 1];
            }
            m->saved_alias_count--;
            memset(&m->saved_aliases[m->saved_alias_count], 0, sizeof(m->saved_aliases[0]));
        }
        return;
    }

    if (found == m->saved_alias_count) {
        if (m->saved_alias_count < OCTANS_MAX_DEVICES) {
            found = m->saved_alias_count++;
        } else {
            found = 0;
        }
        strncpy(m->saved_aliases[found].id, device_id, sizeof(m->saved_aliases[found].id) - 1);
        m->saved_aliases[found].id[sizeof(m->saved_aliases[found].id) - 1] = '\0';
    }
    wcsncpy(m->saved_aliases[found].alias, alias, 63);
    m->saved_aliases[found].alias[63] = L'\0';
}

int octans_merge_set_alias(octans_merge_state_t *m, const char *device_id, const wchar_t *alias) {
    if (!m || !device_id || !device_id[0]) return -1;
    store_saved_alias(m, device_id, alias);
    for (size_t i = 0; i < OCTANS_MAX_DEVICES; ++i) {
        if (!m->slots[i].in_use) continue;
        if (strcmp(m->slots[i].view.id, device_id) == 0) {
            if (alias && alias[0]) {
                wcsncpy(m->slots[i].alias, alias, 63);
                m->slots[i].alias[63] = L'\0';
                wcsncpy(m->slots[i].view.name, m->slots[i].alias, 63);
                m->slots[i].view.name[63] = L'\0';
            } else {
                m->slots[i].alias[0] = L'\0';
                if (m->slots[i].raw_name[0]) {
                    wcsncpy(m->slots[i].view.name, m->slots[i].raw_name, 63);
                    m->slots[i].view.name[63] = L'\0';
                }
            }
            break;
        }
    }
    return 0;
}

static int is_exact_hidpp_unit_id(const char *id) {
    return id && strncmp(id, "hidpp:", 6) == 0 && strlen(id) == 14;
}

static int is_bt_id(const char *id) {
    return id && strncmp(id, "bt:", 3) == 0;
}

/* Extract normalized alphanumeric tokens, stripping leading brand names and
 * trailing generic transport/category words so HID++ & Windows BT / wired paths
 * of the same physical peripheral unify cleanly without colliding distinct models. */
static size_t extract_core_model_tokens(const wchar_t *name,
                                        char tokens[12][24],
                                        char *joined,
                                        size_t joined_cap) {
    if (joined && joined_cap > 0) joined[0] = '\0';
    if (!name || !name[0]) return 0;

    char raw[12][24];
    size_t tok_n = 0;
    size_t i = 0;
    while (name[i] && tok_n < 12) {
        while (name[i] && !((name[i] >= L'a' && name[i] <= L'z') ||
                            (name[i] >= L'A' && name[i] <= L'Z') ||
                            (name[i] >= L'0' && name[i] <= L'9') ||
                            name[i] == L'+')) {
            ++i;
        }
        if (!name[i]) break;
        size_t len = 0;
        /* Keep "2.4G" / "2.4g" together as a single "24g" noise token instead of splitting on '.'. */
        if (name[i] == L'2' && name[i + 1] == L'.' && name[i + 2] == L'4' &&
            (name[i + 3] == L'g' || name[i + 3] == L'G')) {
            strcpy(raw[tok_n], "24g");
            ++tok_n;
            i += 4;
            continue;
        }
        while (name[i] && ((name[i] >= L'a' && name[i] <= L'z') ||
                           (name[i] >= L'A' && name[i] <= L'Z') ||
                           (name[i] >= L'0' && name[i] <= L'9') ||
                           name[i] == L'+')) {
            wchar_t c = name[i++];
            if (c >= L'A' && c <= L'Z') c = (wchar_t)(c - L'A' + L'a');
            if (len + 1 < sizeof(raw[0])) {
                raw[tok_n][len++] = (char)c;
            }
        }
        raw[tok_n][len] = '\0';
        if (len > 0) ++tok_n;
    }

    size_t start = 0;
    size_t end = tok_n;
    static const char *const kLeadBrands[] = {
        "logitech", "logi", "razer", "corsair", "steelseries", "hyperx",
        "asus", "rog", "rapoo", "keychron", "mchose", "atk", "aula",
        "ajazz", "dareu", "iqunix", "durgod", "edifier", "hecate", "huazai",
        "crociris", "incott", "thunderobot", "machenike", "vgn", "vxe", "fl", "flesports"
    };
    while (start < end) {
        int matched = 0;
        for (size_t b = 0; b < sizeof(kLeadBrands) / sizeof(kLeadBrands[0]); ++b) {
            if (strcmp(raw[start], kLeadBrands[b]) == 0) {
                matched = 1;
                break;
            }
        }
        if (!matched) break;
        ++start;
    }

    static const char *const kTrailNoise[] = {
        "mouse", "keyboard", "headset", "wireless", "wired", "gaming", "lightspeed",
        "receiver", "dongle", "bluetooth", "ble", "bt", "le", "24g", "usb", "device",
        "multi", "ergonomic", "optical", "illuminated", "rechargeable", "8k", "4k", "2k", "1k"
    };
    while (end > start) {
        int matched = 0;
        for (size_t t = 0; t < sizeof(kTrailNoise) / sizeof(kTrailNoise[0]); ++t) {
            if (strcmp(raw[end - 1], kTrailNoise[t]) == 0) {
                matched = 1;
                break;
            }
        }
        if (!matched) break;
        --end;
    }

    size_t out_n = 0;
    size_t pos = 0;
    for (size_t k = start; k < end; ++k) {
        if (tokens) {
            memcpy(tokens[out_n], raw[k], sizeof(tokens[0]));
        }
        ++out_n;
        if (joined && joined_cap > 0) {
            size_t tlen = strlen(raw[k]);
            if (pos + tlen >= joined_cap) tlen = (joined_cap > pos + 1) ? (joined_cap - 1 - pos) : 0;
            if (tlen > 0) {
                memcpy(joined + pos, raw[k], tlen);
                pos += tlen;
            }
        }
    }
    if (joined && joined_cap > 0) {
        joined[pos] = '\0';
        int short_model_code = (pos == 2 &&
                                ((joined[0] >= 'a' && joined[0] <= 'z' && joined[1] >= '0' && joined[1] <= '9') ||
                                 (joined[0] >= '0' && joined[0] <= '9' && joined[1] >= 'a' && joined[1] <= 'z')));
        /* Reject generic placeholder names that must never cross-merge unrelated devices. */
        if ((pos < 3 && !short_model_code) ||
            strcmp(joined, "hid") == 0 ||
            strcmp(joined, "usbreceiver") == 0 ||
            strcmp(joined, "logitechdevice") == 0 ||
            strcmp(joined, "bluetoothdevice") == 0 ||
            strcmp(joined, "wirelessmouse") == 0) {
            joined[0] = '\0';
            return 0;
        }
    }
    return out_n;
}

static int name_is_receiver_label(const wchar_t *name) {
    if (!name || !name[0]) return 0;
    for (size_t i = 0; name[i]; ++i) {
        static const char *const kKw[2] = { "receiver", "dongle" };
        for (size_t k = 0; k < 2; ++k) {
            const char *kw = kKw[k];
            size_t j = 0;
            while (kw[j] && name[i + j]) {
                wchar_t c = name[i + j];
                if (c >= L'A' && c <= L'Z') c = (wchar_t)(c - L'A' + L'a');
                if (c != (wchar_t)kw[j]) break;
                ++j;
            }
            if (!kw[j]) return 1;
        }
    }
    return 0;
}

static int tokens_lead_prefix_match(const char a_tok[12][24], size_t a_n,
                                    const char b_tok[12][24], size_t b_n) {
    if (a_n == 0 || b_n == 0) return 0;
    size_t n = (a_n < b_n) ? a_n : b_n;
    for (size_t k = 0; k < n; ++k) {
        if (strcmp(a_tok[k], b_tok[k]) != 0) return 0;
    }
    return 1;
}

static int is_bt_descriptive_suffix_token(const char *tok) {
    if (!tok) return 0;
    size_t len = strlen(tok);
    if (len < 4u) return 0;
    for (size_t i = 0; i < len; ++i) {
        if (tok[i] < 'a' || tok[i] > 'z') return 0;
    }
    /* Block tokens that distinguish separate hardware variants / SKUs. */
    static const char *const kVariantWords[] = {
        "pro", "max", "ultra", "mini", "lite", "plus", "air", "nano",
        "superlight", "hero", "dex", "master", "anywhere", "keys",
        "pebble", "signature", "edition", "creator", "se", "esports"
    };
    for (size_t i = 0; i < sizeof(kVariantWords) / sizeof(kVariantWords[0]); ++i) {
        if (strcmp(tok, kVariantWords[i]) == 0) return 0;
    }
    return 1;
}

/* Cross-protocol BT dedup helper: handles short Windows BT friendly names (e.g. "LIFT",
 * "M720") paired with verbose HID++ 2.0 full names (e.g. "LIFT VERTICAL ERGONOMIC MOUSE",
 * "M720 Triathlon Multi-Device Mouse") while never merging distinct SKUs ("G502" vs "G502 X",
 * "MX Master 3" vs "MX Master 3S", "Viper V3" vs "Viper V3 Pro"). */
static int bt_cross_tokens_match(const char a_tok[12][24], size_t a_n, const char *a_core,
                                 const char b_tok[12][24], size_t b_n, const char *b_core) {
    if (!a_core[0] || !b_core[0]) return 0;
    if (strcmp(a_core, b_core) == 0) return 1;
    if (a_n == 0 || b_n == 0 || a_n == b_n) return 0;

    const char (*short_t)[24] = (a_n < b_n) ? a_tok : b_tok;
    size_t short_n = (a_n < b_n) ? a_n : b_n;
    const char *short_core = (a_n < b_n) ? a_core : b_core;
    const char (*long_t)[24] = (a_n < b_n) ? b_tok : a_tok;
    size_t long_n = (a_n < b_n) ? b_n : a_n;

    if (strlen(short_core) < 4u) return 0;
    for (size_t k = 0; k < short_n; ++k) {
        if (strcmp(short_t[k], long_t[k]) != 0) return 0;
    }
    for (size_t k = short_n; k < long_n; ++k) {
        if (!is_bt_descriptive_suffix_token(long_t[k])) return 0;
    }
    return 1;
}

static int kinds_compatible(octans_device_kind_t a, octans_device_kind_t b) {
    if (a == OCTANS_DEV_UNKNOWN || a == OCTANS_DEV_OTHER) return 1;
    if (b == OCTANS_DEV_UNKNOWN || b == OCTANS_DEV_OTHER) return 1;
    return a == b;
}

static void compute_merge_key(const octans_proto_reading_t *r, char *out, size_t cap) {
    if (is_exact_hidpp_unit_id(r->stable_id)) {
        /* Exact Logitech unitid (hidpp:xxxxxxxx) merges across dongle & wired cable. */
        strncpy(out, r->stable_id, cap - 1);
        out[cap - 1] = '\0';
        return;
    }
    if (is_bt_id(r->stable_id) || (r->merge_by_stable_id && r->stable_id[0])) {
        strncpy(out, r->stable_id, cap - 1);
        out[cap - 1] = '\0';
        return;
    }
    /* Same VID + normalized product name merges wired & 2.4G dongle PIDs when same model. */
    if (r->vid != 0 && r->name[0]) {
        char nbuf[48];
        size_t pos = 0;
        for (size_t i = 0; r->name[i] && pos + 1 < sizeof(nbuf); ++i) {
            wchar_t c = r->name[i];
            if (c >= L'A' && c <= L'Z') c = (wchar_t)(c - L'A' + L'a');
            if ((c >= L'a' && c <= L'z') || (c >= L'0' && c <= L'9') || c == L'+') {
                nbuf[pos++] = (char)c;
            }
        }
        nbuf[pos] = '\0';
        if (pos >= 3) {
            snprintf(out, cap, "dev:%04x:%s", r->vid, nbuf);
            return;
        }
    }
    strncpy(out, r->stable_id, cap - 1);
    out[cap - 1] = '\0';
}

static int find_slot_by_id(const octans_merge_state_t *m, const char *id) {
    for (size_t i = 0; i < OCTANS_MAX_DEVICES; ++i) {
        if (m->slots[i].in_use && strcmp(m->slots[i].view.id, id) == 0) {
            return (int)i;
        }
    }
    return -1;
}

static int is_barracuda_race(const char *id) {
    return strncmp(id, "razer:0552:", sizeof("razer:0552:") - 1u) == 0;
}

static int has_same_bus_sibling_in_batch(const octans_proto_reading_t *readings,
                                         size_t count,
                                         const char *stable_id,
                                         uint16_t vid,
                                         octans_conn_kind_t conn) {
    if (!readings || !stable_id || !stable_id[0] || vid == 0 || conn == OCTANS_CONN_UNKNOWN) return 0;
    int target_bt = is_bt_id(stable_id);
    for (size_t i = 0; i < count; ++i) {
        const octans_proto_reading_t *cand = &readings[i];
        if (!cand->valid && !cand->asleep && !cand->offline && !cand->link_online) continue;
        if (cand->vid == vid && cand->conn == conn &&
            is_bt_id(cand->stable_id) == target_bt &&
            strcmp(cand->stable_id, stable_id) == 0) {
            return 1;
        }
    }
    return 0;
}

static int slot_blocked_by_sibling(const octans_device_slot_t *s,
                                   const octans_proto_reading_t *r,
                                   int updated_this_tick_i,
                                   const octans_proto_reading_t *readings,
                                   size_t count) {
    if (!s || !r || !r->stable_id[0] || !s->last_stable_id[0]) return 0;
    if (is_bt_id(r->stable_id) != is_bt_id(s->last_stable_id)) return 0;
    if (r->vid == 0 || s->view.vid != r->vid) return 0;
    if (strcmp(r->stable_id, s->last_stable_id) == 0) return 0;
    if (r->conn == OCTANS_CONN_UNKNOWN || s->view.conn != r->conn) return 0;
    return s->poll_deferred || updated_this_tick_i ||
           has_same_bus_sibling_in_batch(readings, count, s->last_stable_id, r->vid, r->conn);
}

/* Do not infer a pairing from enumeration order when two mice or two
 * receivers could own the same reading. Keep explicit SKU suffixes even
 * on names ending in "Receiver" or "Dongle". */
static int vxe_unique_pair(int role, const octans_proto_reading_t *readings, size_t count) {
    int same = 0, other = 0;
    for (size_t i = 0; i < count; ++i) {
        if (!readings[i].valid) continue;
        int candidate = octans_vxe_compx_role(readings[i].vid, readings[i].pid);
        if (candidate == role && ++same > 1) return 0;
        if (candidate == -role && ++other > 1) return 0;
    }
    return 1;
}

/* #244 and Neos75. Keep independent radio samples if a cable cannot
 * be associated with one of two live devices of the same model. */
static int ambiguous_cable(const octans_proto_reading_t *usb,
                           const octans_proto_reading_t *batch, size_t count) {
    if (count < 3 || usb->conn != OCTANS_CONN_WIRED) return 0;
    int neos = usb->vid == 0x1EA7 && usb->pid == 0x4884 && !wcscmp(usb->name,L"AULA Neos75");
    if (!neos && (usb->vid != 0x373Bu || usb->kind != OCTANS_DEV_MOUSE ||
                  wcsncmp(usb->name, L"ATK ", 4))) return 0;
    const char *first = NULL;
    for (size_t i = 0; i < count; ++i) {
        const octans_proto_reading_t *r = &batch[i];
        if (neos ? (r->vid != 0x6D66 || r->pid != 0x8572)
                 : (r->vid != usb->vid || !r->merge_by_stable_id)) continue;
        if (!r->valid || r->cached_reading ||
            r->conn != OCTANS_CONN_DONGLE_24G || !r->stable_id[0] ||
            _wcsicmp(r->name, usb->name)) continue;
        if (first && strcmp(first, r->stable_id)) return 1;
        first = r->stable_id;
    }
    return 0;
}

static int vxe_generic_receiver(int role, const char *core) {
    return role > 0 && (!*core || !strcmp(core, role == 1 ? "r1" : "dragonflyf1"));
}

static int find_matching_slot(const octans_merge_state_t *m,
                              const octans_proto_reading_t *r,
                              const char *key,
                              const octans_proto_reading_t *readings,
                              size_t count,
                              const int *updated_this_tick) {
    if (r->stable_id[0] && !is_barracuda_race(key)) {
        for (size_t i = 0; i < OCTANS_MAX_DEVICES; ++i) {
            if (!m->slots[i].in_use) continue;
            const octans_device_slot_t *s = &m->slots[i];
            if (!kinds_compatible(r->kind, s->view.kind) || is_barracuda_race(s->view.id)) continue;
            if (s->last_stable_id[0] && strcmp(s->last_stable_id, r->stable_id) == 0) {
                return (int)i;
            }
        }
    }

    int role = octans_vxe_compx_role(r->vid, r->pid);
    int exact = find_slot_by_id(m, key);
    if (exact >= 0 && !role &&
        !octans_vxe_compx_role(m->slots[exact].view.vid, m->slots[exact].view.pid) &&
        !slot_blocked_by_sibling(&m->slots[exact], r,
                                 updated_this_tick ? updated_this_tick[exact] : 0,
                                 readings, count)) {
        return exact;
    }
    if (!r->valid || !r->name[0] || is_barracuda_race(key)) return -1;

    char r_tok[12][24];
    char r_core[48];
    size_t r_tn = extract_core_model_tokens(r->name, r_tok, r_core, sizeof(r_core));
    if (!r_core[0] && !role) return -1;
    int pair = -1, ambiguous = 0;

    int r_bt = is_bt_id(key);
    int r_exact_hidpp = is_exact_hidpp_unit_id(key);

    for (size_t i = 0; i < OCTANS_MAX_DEVICES; ++i) {
        if (!m->slots[i].in_use) continue;
        const octans_device_slot_t *s = &m->slots[i];
        if (!kinds_compatible(r->kind, s->view.kind) || is_barracuda_race(s->view.id)) continue;
        if (slot_blocked_by_sibling(s, r,
                                    updated_this_tick ? updated_this_tick[i] : 0,
                                    readings, count)) {
            continue;
        }

        const wchar_t *sname = s->raw_name[0] ? s->raw_name : s->view.name;
        char s_tok[12][24];
        char s_core[48];
        size_t s_tn = extract_core_model_tokens(sname, s_tok, s_core, sizeof(s_core));
        int slot_role = octans_vxe_compx_role(s->view.vid, s->view.pid);
        if (role && slot_role) {
            if (slot_role == role && (int)i == exact && r->pid == s->view.pid) return exact;
            if (slot_role != -role ||
                r->conn != (role > 0 ? OCTANS_CONN_DONGLE_24G : OCTANS_CONN_WIRED) ||
                s->view.conn != (role < 0 ? OCTANS_CONN_DONGLE_24G : OCTANS_CONN_WIRED)) continue;
            /* Do not infer a new 1085 <-> 127x pairing from two generic labels. */
            int infer = r->vid == 0x3554u || s->view.vid == 0x3554u;
            if ((r_core[0] && !strcmp(r_core, s_core)) ||
                (infer && (vxe_generic_receiver(role, r_core) || vxe_generic_receiver(slot_role, s_core)))) {
                if (pair >= 0) ambiguous = 1;
                pair = (int)i;
            }
            continue;
        }
        if ((role || slot_role) && !r_bt && !is_bt_id(s->view.id)) continue;
        if (!r_core[0] || !s_core[0]) continue;

        int s_bt = is_bt_id(s->view.id);
        int s_has_vendor = (s->has_vendor_identity || (s->view.vid != 0 && !is_bt_id(s->last_stable_id)));
        int r_is_vendor = (r->vid != 0 && !r_bt);
        int s_exact_hidpp = is_exact_hidpp_unit_id(s->view.id);

        /* Rule 1: Cross-protocol dedup between Windows BT (bt:...) and vendor HID (e.g. Logitech HID++),
         * including slots initially created from bt:... and upgraded in-place by vendor HID. */
        if ((r_bt != s_bt) || (r_bt && s_has_vendor) || (r_is_vendor && s_bt)) {
            if (bt_cross_tokens_match(r_tok, r_tn, r_core, s_tok, s_tn, s_core)) {
                return (int)i;
            }
            if (r_bt != s_bt) continue;
        }

        /* Rule 2: Same vendor + same model across different buses (2.4G vs BT vs Wired vs NearLink),
         * or shared family receiver label (e.g. "X7 Receiver 8K" <-> "X7 Pro Max Gaming Mouse") on
         * the same VID across different buses. */
        if (r->vid != 0 && s->view.vid == r->vid) {
            int diff_bus = (r->conn != OCTANS_CONN_UNKNOWN &&
                            s->view.conn != OCTANS_CONN_UNKNOWN &&
                            r->conn != s->view.conn);
            if (r->merge_by_stable_id && !diff_bus) continue;
            if (strcmp(r_core, s_core) == 0) {
                if (diff_bus || !r_exact_hidpp || !s_exact_hidpp) {
                    return (int)i;
                }
            } else if (diff_bus &&
                       ((name_is_receiver_label(r->name) && r_tn < s_tn) ||
                        (name_is_receiver_label(sname) && s_tn < r_tn)) &&
                       tokens_lead_prefix_match(r_tok, r_tn, s_tok, s_tn)) {
                return (int)i;
            }
        }
    }
    return pair >= 0 && !ambiguous && vxe_unique_pair(role, readings, count) ? pair : -1;
}

static int alloc_slot(octans_merge_state_t *m, int is_background_reading) {
    int background_slot = -1;
    for (size_t i = 0; i < OCTANS_MAX_DEVICES; ++i) {
        if (!m->slots[i].in_use) return (int)i;
        if (background_slot < 0 && is_barracuda_race(m->slots[i].view.id))
            background_slot = (int)i;
    }
    if (is_background_reading) return -1;
    if (background_slot >= 0) return background_slot;
    /* Evict oldest unseen slot if full. */
    size_t oldest = 0;
    for (size_t i = 1; i < OCTANS_MAX_DEVICES; ++i) {
        if (m->slots[i].last_seen_ms < m->slots[oldest].last_seen_ms) {
            oldest = i;
        }
    }
    return (int)oldest;
}

static int reading_priority(const octans_proto_reading_t *r) {
    int p = 0;
    /* Fresh mouse data beats a cached charging sample from the other bus. */
    if (r->kind == OCTANS_DEV_MOUSE && r->cached_reading) p -= 90;
    if (r->valid) p += 100;
    if (r->vid != 0) p += 30; /* Vendor HID protocol beats generic bt_devpkey */
    if (is_exact_hidpp_unit_id(r->stable_id)) p += 10;
    if (r->power_state == OCTANS_PWR_CHARGING || r->power_state == OCTANS_PWR_FULL) p += 40;
    if (r->conn == OCTANS_CONN_WIRED) p += 20;
    if (!r->is_estimated) p += 5;
    return p;
}

static octans_conn_kind_t vgn_f1_v2_se_conn(const octans_proto_reading_t *r) {
    if (r->vid != 0x391Du || r->conn == OCTANS_CONN_BLUETOOTH) return OCTANS_CONN_UNKNOWN;
    if (r->pid == 0x1A16u) return OCTANS_CONN_DONGLE_24G;
    if (r->pid == 0x1019u) return OCTANS_CONN_WIRED;
    return OCTANS_CONN_UNKNOWN;
}

/* #107: at 30s the second missed poll already exceeds the usual 45s.
 * Bound the extra grace by both misses and elapsed time. No extra HID I/O. */
static int debounce_razer(octans_device_slot_t *s, uint64_t now) {
    if (s->view.vid != 0x1532u || !s->last_valid_ms ||
        s->view.power_state == OCTANS_PWR_SLEEPING || s->view.power_state == OCTANS_PWR_OFFLINE)
        return 0;
    uint64_t age = now - s->last_valid_ms;
    if (s->view.pid == 0x00D7u && s->view.conn == OCTANS_CONN_DONGLE_24G) {
        if (s->missed_basilisk < 3) ++s->missed_basilisk;
        if (s->missed_basilisk == 1 && age < OCTANS_ASLEEP_KEEP_MS) return 1;
        if (s->missed_basilisk == 2 && age < 90000ULL) return 1;
    }
    return age < 45000ULL;
}

/* Tolerate one silent 15s or 30s poll, including scheduling jitter.
 * A second miss at 15s must still take effect within the same time window. */
static int debounce_legion_feature(octans_device_slot_t *s, uint64_t now) {
    if (s->view.vid != 0x17EFu || (s->view.pid != 0x61B7u && s->view.pid != 0x61B8u) ||
        s->view.conn != OCTANS_CONN_DONGLE_24G || !s->last_valid_ms) return 0;
    if (s->view.power_state == OCTANS_PWR_OFFLINE) return 1;
    if (s->missed_legion || now - s->last_valid_ms >= 45000ULL) return 0;
    s->missed_legion = 1;
    return 1;
}

static int debounce_darmoshark_telink(const octans_device_slot_t *s, uint64_t now) {
    /* #188: the shared FF30 receiver can miss Feature 0x51 while active;
     * debounce single missed 15s polls without masking explicit connect==0 sleep. */
    if (s->view.vid != 0x248Au || s->view.pid != 0xFF30u ||
        s->view.conn != OCTANS_CONN_DONGLE_24G || !s->last_valid_ms) return 0;
    /* Never turn explicit offline into sleeping on the next silent tick. */
    return s->view.power_state == OCTANS_PWR_OFFLINE || now - s->last_valid_ms < 45000ULL;
}

static void apply_readings(octans_merge_state_t *m,
                           const octans_proto_reading_t *readings,
                           size_t count,
                           uint64_t now_ms,
                           int complete_scan) {
    if (!m) return;

    int updated_this_tick[OCTANS_MAX_DEVICES];
    int best_prio_this_tick[OCTANS_MAX_DEVICES];
    octans_conn_kind_t live_wireless_conn[OCTANS_MAX_DEVICES];
    const octans_proto_reading_t *paired_radio[OCTANS_MAX_DEVICES] = {0};
    memset(updated_this_tick, 0, sizeof(updated_this_tick));
    memset(best_prio_this_tick, 0, sizeof(best_prio_this_tick));
    for (size_t i = 0; i < OCTANS_MAX_DEVICES; ++i) live_wireless_conn[i] = OCTANS_CONN_UNKNOWN;

    const octans_proto_reading_t *vgn_battery = NULL;
    int vgn_radio_online = 0;
    unsigned vxe_radios = 0, vxe_wired = 0;
    for (size_t i = 0; i < count; ++i) {
        const octans_proto_reading_t *r = &readings[i];
        if (r->valid && !r->asleep && !r->offline) {
            int role = octans_vxe_compx_role(r->vid, r->pid);
            if (role > 0) vxe_radios |= 1u << role;
            if (role < 0) vxe_wired |= 1u << -role;
        }
        octans_conn_kind_t conn = vgn_f1_v2_se_conn(r);
        if (conn == OCTANS_CONN_UNKNOWN || r->asleep || r->offline || (!r->valid && !r->link_online)) continue;
        if (conn == OCTANS_CONN_DONGLE_24G) vgn_radio_online = 1;
        if (r->battery_percent >= 0 && (!vgn_battery || reading_priority(r) > reading_priority(vgn_battery))) {
            vgn_battery = r;
        }
    }

    /* Establish the VXE receiver's existing pin/alias key before a simultaneous
     * USB reading supplies the battery, regardless of HID enumeration order. */
    unsigned paired = vxe_radios & vxe_wired;
    for (int pass = 0; pass <= (paired != 0); ++pass)
    for (size_t i = 0; i < count; ++i) {
        const octans_proto_reading_t *r = &readings[i];
        if (paired) {
            int role = octans_vxe_compx_role(r->vid, r->pid);
            if ((role < 0 && (paired & (1u << -role))) != pass) continue;
        }
        if (!r->valid && !r->asleep && !r->offline && !r->link_online) continue;

        if (ambiguous_cable(r, readings, count)) continue;

        char key[64];
        octans_proto_reading_t canonical;
        octans_conn_kind_t vgn_conn = vgn_f1_v2_se_conn(r);
        /* #173: ATK HUB 3.2.36 lists these two CompX devices separately.
         * The mouse's wired MI_00 is a keyboard, and the receiver doesn't
         * include the model in its name. Keep the receiver's old pin key. */
        if (r->vid == 0x373Bu &&
            ((r->pid == 0x10C7u && r->conn == OCTANS_CONN_WIRED &&
              !_wcsicmp(r->name, L"VXE R1 NK")) ||
             (r->pid == 0x10C9u && r->conn == OCTANS_CONN_DONGLE_24G &&
              !_wcsicmp(r->name, L"NK mouse NANO dongle")))) {
            canonical = *r;
            canonical.kind = OCTANS_DEV_MOUSE;
            r = &canonical;
            strcpy(key, "dev:373b:nkmousenanodongle");
        } else if (r->vid == 0x1EA7 && r->pid == 0x4884 && r->conn == OCTANS_CONN_WIRED &&
                   r->kind == OCTANS_DEV_KEYBOARD && !wcscmp(r->name,L"AULA Neos75")) {
            /* The YB receiver has a different VID. Share its display key,
             * but preserve each physical instance's original stable_id. */
            strcpy(key, "dev:6d66:aulaneos75");
        } else if (r->vid == 0x258Au && r->pid == 0x01BBu && r->kind == OCTANS_DEV_KEYBOARD &&
                   r->conn == OCTANS_CONN_DONGLE_24G && !wcscmp(r->name, L"KZZI K98 Pro")) {
            /* #208. Keep the old receiver key for aliases and tray pins. */
            strcpy(key, "dev:258a:24gwirelessreceiver");
        } else if (r->vid == 0x046Du && r->pid == 0xB015u && r->conn == OCTANS_CONN_BLUETOOTH &&
                   !strncmp(r->stable_id, "hidpp:", 6)) {
            /* #202: Options+ model 6b015. A timeout during the three HID++
             * name fragments can leave only "Logitech Device". Preserve the
             * unit ID so two mice with the same model can still coexist. */
            canonical = *r;
            canonical.kind = OCTANS_DEV_MOUSE;
            wcscpy(canonical.name, L"M720 Triathlon Multi-Device Mouse");
            r = &canonical;
            compute_merge_key(r, key, sizeof(key));
        } else if (r->vid == 0x320Fu && r->pid == 0x5055u && r->kind == OCTANS_DEV_KEYBOARD &&
                   r->conn == OCTANS_CONN_WIRED &&
                   (!_wcsicmp(r->name, L"Rainy 75") || !_wcsicmp(r->name, L"Rainy75"))) {
            /* #189: use the 5088 receiver's existing pin key even if USB arrives
             * first. Do not strip WOB from other models or Bluetooth aliases. */
            canonical = *r;
            wcscpy(canonical.name, L"WOB Rainy75");
            wcscpy(canonical.brand, L"WOB");
            r = &canonical;
            compute_merge_key(r, key, sizeof(key));
        } else if (vgn_conn != OCTANS_CONN_UNKNOWN) {
            canonical = *r;
            canonical.conn = vgn_conn;
            canonical.kind = OCTANS_DEV_MOUSE;
            wcscpy(canonical.brand, L"VGN");
            wcscpy(canonical.name, L"VGN \u873B\u8713 F1 V2 SE");
            r = &canonical;
            /* Keep the key used by existing aliases and tray pins. */
            strcpy(key, "dev:391d:vgndragonflyf1v2se");
        } else {
            compute_merge_key(r, key, sizeof(key));
        }

        int idx = find_matching_slot(m, r, key, readings, count, updated_this_tick);
        /* A second idle receiver must not put a live mouse or a wired
         * charging card to sleep, including on a partial refresh. */
        if (idx >= 0 && r->asleep && octans_scyrox_mouse_pid(r->vid, r->pid) &&
            (m->slots[idx].view.conn == OCTANS_CONN_WIRED ||
             strcmp(r->stable_id, m->slots[idx].last_stable_id))) continue;
        if (idx < 0) {
            if (!r->valid) {
                /* Never conjure a brand-new ghost card from an unseen offline/asleep reading. */
                continue;
            }
            idx = alloc_slot(m, is_barracuda_race(key));
            if (idx < 0) continue;
            const char *slot_id = key;
            if (find_slot_by_id(m, key) >= 0 && r->stable_id[0] &&
                find_slot_by_id(m, r->stable_id) < 0) {
                slot_id = r->stable_id;
            }
            memset(&m->slots[idx], 0, sizeof(m->slots[idx]));
            m->slots[idx].in_use = 1;
            m->slots[idx].view.battery_percent = -1;
            m->slots[idx].view.signal_percent = -1;
            m->slots[idx].view.battery_left = -1;
            m->slots[idx].view.battery_right = -1;
            m->slots[idx].view.battery_case = -1;
            strncpy(m->slots[idx].view.id, slot_id, sizeof(m->slots[idx].view.id) - 1);
            const wchar_t *saved = find_saved_alias(m, slot_id);
            if (saved) {
                wcsncpy(m->slots[idx].alias, saved, 63);
                m->slots[idx].alias[63] = L'\0';
                wcsncpy(m->slots[idx].view.name, saved, 63);
                m->slots[idx].view.name[63] = L'\0';
            }
        }

        octans_device_slot_t *s = &m->slots[idx];
        if (complete_scan && s->poll_deferred) continue;
        if (r->valid && r->cached_reading && r->kind == OCTANS_DEV_MOUSE &&
            r->drop_when_missing && !s->hold_query && s->last_valid_ms > 0 &&
            now_ms > s->last_valid_ms && (now_ms - s->last_valid_ms) > OCTANS_ASLEEP_KEEP_MS) {
            continue;
        }
        if (r->poll_group[0]) {
            const unsigned bus = r->conn == OCTANS_CONN_WIRED;
            memcpy(s->poll_group[bus], r->poll_group, sizeof(s->poll_group[bus]));
            s->poll_channel[bus] = r->poll_channel;
            s->poll_protocol[bus] = r->poll_protocol;
            /* One setting controls the whole card, including the other bus
             * when it didn't report during this poll. */
            s->view.query_selectable = (!s->poll_group[0][0] || s->poll_protocol[0]) &&
                                       (!s->poll_group[1][0] || s->poll_protocol[1]);
        }
        s->last_seen_ms = now_ms;

        if (vgn_conn != OCTANS_CONN_UNKNOWN && vgn_radio_online) {
            live_wireless_conn[idx] = OCTANS_CONN_DONGLE_24G;
        } else if (r->valid && (r->conn == OCTANS_CONN_DONGLE_24G || r->conn == OCTANS_CONN_NEARLINK)) {
            if (r->kind != OCTANS_DEV_MOUSE || !r->cached_reading)
                live_wireless_conn[idx] = r->conn;
            int m600_radio = r->vid == 0x17EF && (r->pid == 0x60E6 || r->pid == 0x6135 ||
                r->pid == 0x6140 || r->pid == 0x6138 || r->pid == 0x6141);
            if ((!r->cached_reading && (m600_radio || (r->vid == 0x369B && r->pid == 0x0044))) ||
                octans_vxe_compx_role(r->vid, r->pid) > 0 ||
                (!r->cached_reading && octans_scyrox_mouse_pid(r->vid, r->pid)) ||
                (r->vid == 0x373Bu && !r->cached_reading &&
                 (r->merge_by_stable_id || r->pid == 0x1155u || r->pid == 0x1303u)) ||
                (r->vid == 0x1D57u && r->pid == 0xFA60u && !wcscmp(r->name, L"Attack Shark G3 Pro")))
                /* Never retain the loop-local normalized reading. */
                paired_radio[idx] = &readings[i];
        }

        int prio = reading_priority(r);
        if (updated_this_tick[idx] && prio < best_prio_this_tick[idx]) {
            continue;
        }

        if (r->valid) {
            updated_this_tick[idx] = 1;
            best_prio_this_tick[idx] = prio;
            /* Cached activity can keep a card visible but cannot renew its sample. */
            if (!r->cached_reading && (r->kind != OCTANS_DEV_MOUSE || r->battery_percent >= 0))
                s->last_valid_ms = now_ms;
            s->missed_basilisk = 0;
            if (!r->cached_reading) s->missed_legion = 0;
            s->drop_when_missing = r->drop_when_missing;
            if (r->stable_id[0]) {
                strncpy(s->last_stable_id, r->stable_id, sizeof(s->last_stable_id) - 1);
                s->last_stable_id[sizeof(s->last_stable_id) - 1] = '\0';
            }
            if (r->vid != 0 && !is_bt_id(r->stable_id)) {
                s->has_vendor_identity = 1;
            }

            if (r->vid != 0) {
                s->view.vid = r->vid;
                s->view.pid = r->pid;
            }
            if (r->kind != OCTANS_DEV_UNKNOWN &&
                !(r->kind == OCTANS_DEV_OTHER && s->view.kind != OCTANS_DEV_UNKNOWN && s->view.kind != OCTANS_DEV_OTHER)) {
                s->view.kind = r->kind;
            }
            if (r->conn != OCTANS_CONN_UNKNOWN) s->view.conn = r->conn;
            s->view.power_state = r->power_state;
            const octans_proto_reading_t *battery = r;
            if (vgn_conn != OCTANS_CONN_UNKNOWN && r->power_state == OCTANS_PWR_CHARGING &&
                r->battery_percent < 0) {
                battery = vgn_battery;
            }
            if (battery) {
                s->view.battery_percent = battery->battery_percent;
                s->view.voltage_mv = battery->voltage_mv;
                s->view.signal_percent = battery->signal_percent;
                s->view.is_estimated = battery->is_estimated;
                s->view.is_low_battery = (battery->battery_percent >= 0 && battery->battery_percent <= 10) ? 1u : 0u;
                s->view.battery_left = battery->battery_left;
                s->view.battery_right = battery->battery_right;
                s->view.battery_case = battery->battery_case;
                s->view.battery_parts = battery->battery_parts;
            }
            s->view.cached_reading = battery ? battery->cached_reading : r->cached_reading;
            if (r->kind == OCTANS_DEV_MOUSE
                    ? (battery && !battery->cached_reading && battery->battery_percent >= 0)
                    : (!r->cached_reading || !s->view.updated_ms))
                s->view.updated_ms = now_ms;

            /* A different 01BB can replace a K98 Pro on the same USB port. */
            int replaced_k98 = r->vid == 0x258Au && r->pid == 0x01BBu &&
                               !wcscmp(s->raw_name, L"KZZI K98 Pro");
            if (r->name[0] && (replaced_k98 ||
                !(s->raw_name[0] && !name_is_receiver_label(s->raw_name) && name_is_receiver_label(r->name)))) {
                wcsncpy(s->raw_name, r->name, 63);
                s->raw_name[63] = L'\0';
            }
            if (s->alias[0]) {
                wcsncpy(s->view.name, s->alias, 63);
            } else if (s->raw_name[0]) {
                wcsncpy(s->view.name, s->raw_name, 63);
            } else if (r->name[0]) {
                wcsncpy(s->view.name, r->name, 63);
            }
            s->view.name[63] = L'\0';
            /* A timed-out BYKC identity refresh must keep the confirmed brand
             * with the model retained above, on this same receiver only. */
            int bykc_fallback = r->vid == 0x32C2 && r->pid == 0x0027 &&
                name_is_receiver_label(r->name) && !name_is_receiver_label(s->raw_name);
            if (r->brand[0] && !bykc_fallback) {
                wcsncpy(s->view.brand, r->brand, 31);
                s->view.brand[31] = L'\0';
            }
        } else if (r->link_online && vgn_conn == OCTANS_CONN_DONGLE_24G &&
                   !updated_this_tick[idx]) {
            updated_this_tick[idx] = 1;
            best_prio_this_tick[idx] = prio;
            s->view.conn = OCTANS_CONN_DONGLE_24G;
            s->view.pid = r->pid;
            s->view.power_state = OCTANS_PWR_UNKNOWN;
            if (r->battery_percent >= 0) {
                s->view.battery_percent = r->battery_percent;
                s->view.is_low_battery = r->battery_percent <= 10;
                s->view.is_estimated = 0;
                s->view.voltage_mv = 0;
                s->view.cached_reading = r->cached_reading;
                if (!r->cached_reading) s->last_valid_ms = s->view.updated_ms = now_ms;
            } else if ((now_ms - s->last_valid_ms) > OCTANS_ASLEEP_KEEP_MS) {
                s->view.battery_percent = -1;
                s->view.is_low_battery = 0;
                s->view.is_estimated = 0;
                s->view.voltage_mv = 0;
                s->view.battery_left = -1;
                s->view.battery_right = -1;
                s->view.battery_case = -1;
                s->view.battery_parts = 0;
            }
        } else if (r->asleep || r->offline) {
            if (!updated_this_tick[idx]) {
                updated_this_tick[idx] = 1;
                best_prio_this_tick[idx] = prio;
                if (!r->offline && r->asleep && debounce_razer(s, now_ms)) {
                    /* Debounce transient Razer 0x04 RF no-response ticks during active 2.4G use. */
                    continue;
                }
                s->view.vid = r->vid;
                s->view.pid = r->pid;
                if (r->kind != OCTANS_DEV_UNKNOWN) s->view.kind = r->kind;
                if (r->conn != OCTANS_CONN_UNKNOWN) s->view.conn = r->conn;
                if (!s->alias[0] && r->name[0] && !s->view.name[0]) {
                    wcsncpy(s->view.name, r->name, 63);
                    s->view.name[63] = L'\0';
                }
                if (r->brand[0] && !s->view.brand[0]) {
                    wcsncpy(s->view.brand, r->brand, 31);
                    s->view.brand[31] = L'\0';
                }
                s->view.power_state = r->offline ? OCTANS_PWR_OFFLINE : OCTANS_PWR_SLEEPING;
                if (s->last_valid_ms == 0 || (now_ms - s->last_valid_ms) > OCTANS_ASLEEP_KEEP_MS) {
                    s->view.battery_percent = -1;
                    s->view.voltage_mv = 0;
                    s->view.is_low_battery = 0;
                    s->view.battery_left = -1;
                    s->view.battery_right = -1;
                    s->view.battery_case = -1;
                    s->view.battery_parts = 0;
                }
            }
        }
    }

    /* When a peripheral keeps its 2.4G/NearLink receiver connected while plugged into PC USB
     * for charging, keep one unified card showing 2.4G/NearLink (preserving charging state). */
    for (size_t i = 0; i < OCTANS_MAX_DEVICES; ++i) {
        if (m->slots[i].in_use && updated_this_tick[i] &&
            m->slots[i].view.conn == OCTANS_CONN_WIRED &&
            (live_wireless_conn[i] != OCTANS_CONN_UNKNOWN || paired_radio[i])) {
            octans_device_slot_t *s = &m->slots[i];
            s->view.conn = live_wireless_conn[i] != OCTANS_CONN_UNKNOWN
                         ? live_wireless_conn[i] : paired_radio[i]->conn;
            /* The USB battery wins, but the next scan must recognize the
             * receiver even if the cable was enumerated first and removed. */
            if (paired_radio[i]) {
                const octans_proto_reading_t *radio = paired_radio[i];
                /* Prefer a measured level over L8 USB BC or an M600 voltage bucket. */
                int estimated_usb = s->view.is_estimated && !radio->is_estimated &&
                    ((s->view.vid == 0x369B && s->view.pid == 0x0043 && radio->pid == 0x0044) ||
                     (s->view.vid == 0x17EF && radio->vid == 0x17EF &&
                      (s->view.pid == 0x60E5 || s->view.pid == 0x6133 || s->view.pid == 0x6136)));
                if ((estimated_usb || (s->view.vid == 0x1D57u && s->view.pid == 0x212Cu &&
                    s->view.battery_percent < 0)) && !radio->cached_reading && radio->battery_percent >= 0) {
                    if (estimated_usb && s->view.power_state == OCTANS_PWR_FULL && radio->battery_percent < 100)
                        s->view.power_state = OCTANS_PWR_CHARGING;
                    if (estimated_usb) s->view.voltage_mv = radio->voltage_mv;
                    s->view.is_estimated = radio->is_estimated;
                    s->view.battery_percent = radio->battery_percent;
                    s->view.updated_ms = now_ms;
                    s->view.cached_reading = 0;
                    s->view.is_low_battery = radio->battery_percent <= 10;
                }
                s->view.vid = paired_radio[i]->vid;
                s->view.pid = paired_radio[i]->pid;
                memcpy(s->last_stable_id, paired_radio[i]->stable_id, sizeof(s->last_stable_id));
            }
        }
    }

    if (!complete_scan) return;

    /* Prune slots that disappeared from all buses and exceeded retention window. */
    for (size_t i = 0; i < OCTANS_MAX_DEVICES; ++i) {
        if (!m->slots[i].in_use) continue;
        if (m->slots[i].poll_deferred) continue;
        if (!updated_this_tick[i]) {
            octans_device_slot_t *s = &m->slots[i];
            if (s->hold_query) {
                /* Keep the settings reachable, but never refresh a stale sample or alarm. */
                s->view.cached_reading = 1;
                if (now_ms - s->last_valid_ms > OCTANS_ASLEEP_KEEP_MS) {
                    s->view.battery_percent = -1;
                    s->view.battery_left = s->view.battery_right = s->view.battery_case = -1;
                    s->view.battery_parts = s->view.is_low_battery = s->view.is_estimated = 0;
                    s->view.voltage_mv = 0;
                    s->view.signal_percent = -1;
                    if (s->view.power_state != OCTANS_PWR_OFFLINE) s->view.power_state = OCTANS_PWR_UNKNOWN;
                }
                continue;
            }
            /* Pure Windows Bluetooth slots (bt:*) and drop_when_missing slots are gated by live
             * connection state; drop them promptly on disconnect rather than lingering 5 min. */
            if (!m->slots[i].drop_when_missing && !is_bt_id(m->slots[i].view.id) &&
                m->slots[i].last_valid_ms > 0 &&
                (now_ms - m->slots[i].last_valid_ms) <= OCTANS_ASLEEP_KEEP_MS) {
                /* Rapoo 2.4G mice (passive Report 0x07 push & Gen-1 0xBA), Razer 2.4G devices,
                 * and Darmoshark FF30 can miss single 15s poll windows while actively
                 * moving; debounce before SLEEPING. */
                if (!(m->slots[i].view.vid == 0x24AEu &&
                      (now_ms - m->slots[i].last_valid_ms) < 120000ULL) &&
                    !debounce_razer(&m->slots[i], now_ms) &&
                    !debounce_legion_feature(&m->slots[i], now_ms) &&
                    !debounce_darmoshark_telink(&m->slots[i], now_ms)) {
                    if (m->slots[i].view.power_state != OCTANS_PWR_OFFLINE) {
                        m->slots[i].view.power_state = OCTANS_PWR_SLEEPING;
                    }
                }
            } else {
                m->slots[i].in_use = 0;
            }
        }
    }
}

int octans_merge_deferred(const octans_merge_state_t *m, const char *group, unsigned channel) {
    if (!m || !group || !*group) return 0;
    for (size_t i = 0; i < OCTANS_MAX_DEVICES; ++i) {
        const octans_device_slot_t *s = &m->slots[i];
        if (!s->in_use || !s->poll_deferred) continue;
        for (unsigned bus = 0; bus < 2; ++bus)
            if (s->poll_channel[bus] == channel && !strcmp(s->poll_group[bus], group)) return 1;
    }
    return 0;
}

/* #239. Preserve the original slot, timestamp and alias. A cached value
 * must never refresh last_valid_ms or be promoted to a new sample. */
int octans_merge_hold_keyboard(octans_merge_state_t *m, const char *group) {
    if (!m || !group || !*group) return 0;
    for (size_t i = 0; i < OCTANS_MAX_DEVICES; ++i) {
        octans_device_slot_t *s = &m->slots[i];
        if (s->in_use && s->last_valid_ms && s->view.vid == 0x05AC && s->view.pid == 0x024F &&
            s->view.conn == OCTANS_CONN_DONGLE_24G && s->view.battery_percent >= 0 &&
            !strcmp(s->poll_group[0], group) && !s->poll_group[1][0]) {
            s->view.cached_reading = 1;
            s->poll_deferred = OCTANS_DEFER_QUIET;
            return 1;
        }
    }
    return 0;
}

void octans_merge_apply(octans_merge_state_t *m, const octans_proto_reading_t *readings,
                        size_t count, uint64_t now_ms) {
    apply_readings(m, readings, count, now_ms, 1);
}

void octans_merge_apply_preview(octans_merge_state_t *copy, const octans_proto_reading_t *live,
                                size_t count, uint64_t now_ms) {
    apply_readings(copy, live, count, now_ms, 0);
}

void octans_merge_apply_barracuda(octans_merge_state_t *m, const octans_proto_reading_t *reading,
                                  uint64_t now_ms) {
    if (reading->valid) {
        apply_readings(m, reading, 1u, now_ms, 0);
    } else {
        const int slot = find_slot_by_id(m, reading->stable_id);
        if (slot >= 0) m->slots[slot].in_use = 0;
    }
}

size_t octans_merge_export(const octans_merge_state_t *m,
                           octans_device_view_t *out,
                           size_t max_count) {
    if (!m) return 0;

    octans_device_view_t tmp[OCTANS_MAX_DEVICES];
    size_t n = 0;
    for (size_t i = 0; i < OCTANS_MAX_DEVICES; ++i) {
        if (m->slots[i].in_use) {
            tmp[n++] = m->slots[i].view;
        }
    }

    /* Simple insertion sort: pinned first, then name/id. */
    for (size_t i = 1; i < n; ++i) {
        octans_device_view_t cur = tmp[i];
        int cur_pin = (m->pinned_id[0] && strcmp(cur.id, m->pinned_id) == 0) ? 1 : 0;
        size_t j = i;
        while (j > 0) {
            int prev_pin = (m->pinned_id[0] && strcmp(tmp[j - 1].id, m->pinned_id) == 0) ? 1 : 0;
            if (prev_pin > cur_pin) break;
            if (prev_pin == cur_pin) {
                int cmp = _wcsicmp(tmp[j - 1].name, cur.name);
                if (cmp < 0 || (cmp == 0 && strcmp(tmp[j - 1].id, cur.id) <= 0)) break;
            }
            tmp[j] = tmp[j - 1];
            --j;
        }
        tmp[j] = cur;
    }

    if (out && max_count > 0) {
        size_t copy_n = n < max_count ? n : max_count;
        memcpy(out, tmp, copy_n * sizeof(octans_device_view_t));
    }
    return n;
}
