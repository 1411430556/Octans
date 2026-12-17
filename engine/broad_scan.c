#include "broad_scan.h"
#include "family_request.h"
#include "hidpp.h"
#include "device_history.h"
#include <windows.h>

#include <stdio.h>
#include <string.h>
#include <wchar.h>

static uint64_t hash_group_key(const char *s) {
    uint64_t h = 14695981039346656037ULL;
    if (!s) return h;
    for (; *s; ++s) {
        h ^= (uint8_t)(*s);
        h *= 1099511628211ULL;
    }
    return h;
}

static int cache_contains(const octans_broad_cache_t *c, uint64_t h) {
    if (!c) return 0;
    for (size_t i = 0; i < c->count && i < OCTANS_BROAD_CACHE_CAP; ++i) {
        if (c->group_hashes[i] == h) return 1;
    }
    return 0;
}

static void cache_insert(octans_broad_cache_t *c, uint64_t h) {
    if (!c || cache_contains(c, h)) return;
    if (c->count < OCTANS_BROAD_CACHE_CAP) {
        c->group_hashes[c->count++] = h;
    } else {
        memmove(&c->group_hashes[0], &c->group_hashes[1],
                (OCTANS_BROAD_CACHE_CAP - 1u) * sizeof(uint64_t));
        c->group_hashes[OCTANS_BROAD_CACHE_CAP - 1u] = h;
    }
}

void octans_broad_cache_forget(octans_broad_cache_t *c, const char *group) {
    uint64_t key = hash_group_key(group);
    for (size_t i = 0; i < c->count; ++i) {
        if (c->group_hashes[i] != key) continue;
        c->group_hashes[i] = c->group_hashes[--c->count];
        break;
    }
}

void octans_broad_cache_clear(octans_broad_cache_t *c) {
    if (c) memset(c, 0, sizeof(*c));
}

const char *octans_kind_to_ini_str(octans_device_kind_t k) {
    switch (k) {
    case OCTANS_DEV_MOUSE:    return "mouse";
    case OCTANS_DEV_KEYBOARD: return "keyboard";
    case OCTANS_DEV_HEADSET:  return "headset";
    case OCTANS_DEV_EARBUDS:  return "earbuds";
    case OCTANS_DEV_GAMEPAD:  return "gamepad";
    case OCTANS_DEV_STYLUS:   return "stylus";
    case OCTANS_DEV_SPEAKER:  return "speaker";
    default:                  return "other";
    }
}

static octans_device_kind_t infer_kind(const octans_hid_info_t *info,
                                       const octans_hid_info_t *all,
                                       size_t count,
                                       octans_proto_variant_t var) {
    if (var == VAR_JIELI_TLV || var == VAR_INDEP_MCHOSE_V9 ||
        var == VAR_INDEP_MCHOSE_AUDIO_MC ||
        var == VAR_INDEP_HECATE_HEADSET || var == VAR_INDEP_EDIFIER_EC ||
        var == VAR_RAZER_PA_HEADSET || var == VAR_HX_GEN2 || var == VAR_HX_CLOUD3S) {
        return OCTANS_DEV_HEADSET;
    }
    if (var == VAR_INDEP_HECATE_TWS) {
        return OCTANS_DEV_EARBUDS;
    }
    if (var == VAR_INDEP_FLYDIGI_V2) {
        return OCTANS_DEV_GAMEPAD;
    }
    if (var == VAR_KB_ATK_EVISION || var == VAR_KB_VIA_RAW ||
        var == VAR_KB_KEYCHRON || var == VAR_KB_SEMICO_AA55 ||
        var == VAR_KB_LOFREE_HYZEN || var == VAR_KB_MCHOSE_BY ||
        var == VAR_KB_MCHOSE_QHW || var == VAR_KB_MCHOSE_GLW ||
        var == VAR_KB_LEOBOG_20B || var == VAR_KB_LEOBOG_BYTECH ||
        var == VAR_INDEP_AULA_KBD_AA || var == VAR_INDEP_1STPLAYER_NEO108 ||
        var == VAR_ROG_KB_1201) {
        return OCTANS_DEV_KEYBOARD;
    }
    octans_device_kind_t guessed = octans_infer_kind_from_group(info, all, count);
    return (guessed != OCTANS_DEV_UNKNOWN) ? guessed : OCTANS_DEV_MOUSE;
}

static void auto_section(const octans_hid_info_t *info, wchar_t out[64]) {
    swprintf(out, 64, L"Auto2_%04X_%04X_%016llX", info->vid, info->pid,
             (unsigned long long)octans_group_signature(info, 1, 0));
}

void octans_broad_format_rule_ini(const octans_hid_info_t *info,
                                  octans_device_kind_t kind,
                                  const char *proto_name,
                                  int is_auto,
                                  wchar_t *out,
                                  size_t out_cap) {
    if (!info || !out || out_cap == 0) return;

    wchar_t disp[64];
    if (info->product[0]) {
        wcsncpy(disp, info->product, 63);
        disp[63] = L'\0';
    } else {
        _snwprintf(disp, 63, L"Device %04X:%04X", (unsigned)info->vid, (unsigned)info->pid);
        disp[63] = L'\0';
    }

    for (wchar_t *p = disp; *p; ++p)
        if (*p == L'\r' || *p == L'\n') *p = L' ';
    wchar_t section[64];
    auto_section(info, section);
    const char *kind_s = octans_kind_to_ini_str(kind);
    const char *pname = proto_name ? proto_name : "compx_a";

    _snwprintf(
        out, out_cap - 1,
        L"[%ls]\r\n"
        L"name = %ls\r\n"
        L"kind = %hs\r\n"
        L"vid = %04X\r\n"
        L"pid = %04X\r\n"
        L"usage_page = %04X\r\n"
        L"usage = %04X\r\n"
        L"interface = %d\r\n"
        L"proto = %hs\r\n"
        L"auto = %d\r\n",
        section,
        disp,
        kind_s,
        (unsigned)info->vid,
        (unsigned)info->pid,
        (unsigned)info->usage_page,
        (unsigned)info->usage,
        info->interface_num,
        pname,
        is_auto ? 1 : 0
    );
    out[out_cap - 1] = L'\0';
}

static int broad_wstr_has_ci(const wchar_t *hay, const char *needle) {
    if (!hay || !needle || !needle[0]) return 0;
    size_t nlen = strlen(needle);
    for (size_t i = 0; hay[i]; ++i) {
        size_t j = 0;
        for (; j < nlen && hay[i + j]; ++j) {
            wchar_t a = hay[i + j];
            if (a >= L'A' && a <= L'Z') a = (wchar_t)(a - L'A' + L'a');
            char b = needle[j];
            if (b >= 'A' && b <= 'Z') b = (char)(b - 'A' + 'a');
            if (a != (wchar_t)(unsigned char)b) break;
        }
        if (j == nlen) return 1;
    }
    return 0;
}

/* Skip system/motherboard lighting controllers during broad unknown-HID probing:
 * 1) Any physical device group exposing HID LampArray (Usage Page 0x0059).
 * 2) Known motherboard/system RGB LED controllers (e.g. Colorful MBoard 2F4C:xxxx,
 *    ASUS AURA LED, MSI Mystic Light, generic RGB/LED controllers) that may not expose 0x0059.
 * This only excludes unknown broad-scan probing; known protocol-table devices, user rules,
 * and standard HID Battery reads are unaffected. */
int octans_broad_group_has_lighting(const octans_hid_info_t *ifaces,
                                    size_t iface_count,
                                    const char *group_key) {
    if (!ifaces || iface_count == 0u || !group_key || !group_key[0]) return 0;
    for (size_t k = 0; k < iface_count; ++k) {
        if (strcmp(ifaces[k].group_key, group_key) != 0) continue;
        if (ifaces[k].usage_page == 0x0059u) return 1;
        if (ifaces[k].vid == 0x2F4Cu) return 1; /* Colorful motherboard RGB controller */
        if (broad_wstr_has_ci(ifaces[k].product, "mboard") ||
            broad_wstr_has_ci(ifaces[k].product, "aura led") ||
            broad_wstr_has_ci(ifaces[k].product, "rgb controller") ||
            broad_wstr_has_ci(ifaces[k].product, "led controller") ||
            broad_wstr_has_ci(ifaces[k].product, "mystic light") ||
            broad_wstr_has_ci(ifaces[k].product, "motherboard")) {
            return 1;
        }
    }
    return 0;
}

static size_t select_candidates(const octans_hid_info_t *info,
                                octans_proto_variant_t out[6]) {
    size_t n = 0;
    uint16_t up = info->usage_page;
    uint16_t u  = info->usage;
    uint16_t in_l = info->input_len;
    uint16_t out_l = info->output_len;
    uint16_t feat_l = info->feature_len;

    if (up == 0xFF02u && out_l == 17u && in_l == 17u) {
        out[n++] = VAR_COMPX_A_OUTPUT;
        out[n++] = VAR_COMPX_B_FEATURE;
    } else if (up == 0xFF02u && out_l == 20u && in_l == 20u) {
        /* 3554:FA09 is already handled by exact Pass 0 entries; never double-probe unresponsive receivers. */
        if (!(info->vid == 0x3554u && info->pid == 0xFA09u)) {
            out[n++] = VAR_KB_MCHOSE_BY;
        }
    } else if (up == 0xFF02u && out_l >= 64u && in_l >= 64u) {
        out[n++] = VAR_JIELI_TLV;
        out[n++] = VAR_KB_SEMICO_AA55;
    } else if (up == 0xFF0Au && u == 0x0001u && out_l >= 64u && in_l >= 64u && info->vid != 0x36F9u) {
        out[n++] = VAR_INDEP_DARMOSHARK_NORDIC;
    } else if ((up == 0xFFFFu || up == 0xFFA0u) && feat_l >= 65u) {
        out[n++] = VAR_SINO_65B;
        out[n++] = VAR_SINO_MCHOSE_A5;
    } else if (up == 0xFF05u && out_l >= 64u && in_l >= 64u) {
        out[n++] = VAR_ATK_54L15_64B;
    } else if (up == 0xFF05u && feat_l >= 64u) {
        out[n++] = VAR_INDEP_VAXEE;
    } else if ((up == 0xFF01u || up == 0xFF0Bu) && out_l >= 61u && in_l >= 61u) {
        out[n++] = VAR_INDEP_MCHOSE_HID4D;
        if (feat_l >= 20u) out[n++] = VAR_INDEP_MCHOSE_M7;
        if (out_l >= 65u) out[n++] = VAR_INDEP_MCHOSE_G7;
        out[n++] = VAR_KB_SEMICO_AA55;
    } else if (up == 0xFF01u && feat_l >= 20u) {
        out[n++] = VAR_INDEP_MCHOSE_M7;
    } else if ((up == 0xFF00u || up == 0xFF90u) && out_l >= 64u && in_l >= 64u) {
        out[n++] = VAR_INDEP_MCHOSE_V9;
        out[n++] = VAR_INDEP_MCHOSE_AUDIO_MC;
        out[n++] = VAR_RAZER_PA_HEADSET;
    } else if (up == 0xFF60u && u == 0x0061u && out_l >= 32u && in_l >= 32u) {
        if (out_l >= 63u) out[n++] = VAR_KB_LEOBOG_BYTECH;
        out[n++] = VAR_KB_VIA_RAW;
        /* Some generic 2.4G keyboards (e.g. Colorful Qingyu 98 Pro, 05AC:024F)
           expose a 33-byte 0xFF60 interface that speaks the 0xAA block-read
           protocol instead of VIA. */
        if (in_l == 33u && out_l == 33u) out[n++] = VAR_INDEP_AULA_KBD_AA;
    } else if (up == 0xFF80u && out_l >= 32u && in_l >= 32u) {
        out[n++] = VAR_KB_MCHOSE_QHW;
        out[n++] = VAR_INDEP_AULA_KBD_AA;
    } else if (up == 0xFFA0u && u == 0x0001u && out_l >= 32u && out_l <= 65u && in_l >= 32u) {
        out[n++] = VAR_INDEP_FLYDIGI_V2;
    } else if (up == 0xFFA0u && feat_l >= 32u && feat_l < 65u) {
        out[n++] = VAR_INDEP_NORDIC_GEN;
    } else if (up == 0xFF42u && out_l >= 64u && in_l >= 64u) {
        out[n++] = VAR_CORSAIR_BRAGI;
    } else if (up == 0xFF14u && u == 0x0001u && out_l >= 64u && in_l >= 64u) {
        out[n++] = VAR_INDEP_EDIFIER_EC;
    }

    return n;
}

/* An auto rule may only select a template we would still try today. */
int octans_broad_rule_allowed(const octans_user_rule_t *rule,
                              const octans_hid_info_t *all, size_t count, size_t i) {
    const octans_hid_info_t *h = all+i;
    if (h->is_bluetooth || h->is_system_exclusive || h->open_error || h->usage_page < 0xFF00 ||
        h->vid == OCTANS_LOGITECH_VID || h->vid != rule->vid || h->pid != rule->pid ||
        h->usage_page != rule->usage_page || h->usage != rule->usage ||
        octans_proto_skip_generic_iface(h) || octans_broad_group_has_lighting(all, count, h->group_key) ||
        octans_proto_no_power_group(h, all, count) || octans_proto_rainy75_guard(h, all, count)) return 0;
    if (!_strnicmp(rule->section, "Auto2_", 6)) {
        wchar_t section[64];
        char key[64];
        auto_section(h, section);
        octans_wide_to_utf8(section, key, sizeof(key));
        if (_stricmp(rule->section, key) || rule->interface_num != h->interface_num) return 0;
    } else {
        if (rule->name[0] && h->product[0] && _wcsicmp(rule->name, h->product)) return 0;
        for (size_t j = 0; j < count; ++j)
            if (j != i && octans_user_rule_matches_iface(rule, all+j)) return 0;
    }
    octans_proto_variant_t cands[6];
    size_t n = select_candidates(h, cands);
    for (size_t k = 0; k < n; ++k)
        if (cands[k] == rule->template_variant) return 1;
    return 0;
}

int octans_broad_save(const wchar_t *path, const octans_hid_info_t *ifaces,
                      const octans_broad_pending_t *pending, size_t available) {
    size_t saved = 0;
    for (size_t j = 0; j < pending->count && saved < available; ++j) {
        const octans_hid_info_t *h = ifaces + pending->hits[j].iface;
        const char *tpl = octans_variant_to_template_name(pending->hits[j].variant);
        wchar_t ini[512], section[64], existing[8];
        auto_section(h, section);
        /* Never overwrite a manual edit, including a converted auto rule. */
        if (GetPrivateProfileSectionW(section, existing, ARRAYSIZE(existing), path)) continue;
        octans_broad_format_rule_ini(h, pending->hits[j].kind, tpl, 1, ini, ARRAYSIZE(ini));
        if (!octans_user_rules_save_section(path, ini)) ++saved;
    }
    return saved != 0;
}

size_t octans_broad_scan_unknowns(const octans_hid_info_t *ifaces,
                                  size_t iface_count,
                                  int *group_hit,
                                  octans_broad_cache_t *cache,
                                  octans_broad_pending_t *pending,
                                  int debug_log,
                                  octans_proto_reading_t *out_readings,
                                  size_t max_readings) {
    if (!ifaces || iface_count == 0 || !group_hit || !out_readings || max_readings == 0) return 0;

    size_t produced = 0;

    for (size_t i = 0; i < iface_count && produced < max_readings; ++i) {
        const octans_hid_info_t *info = &ifaces[i];
        if (group_hit[i] || info->vid == 0u || info->is_system_exclusive || info->is_bluetooth) continue;
        if (info->vid == OCTANS_LOGITECH_VID) continue;
        if (info->usage_page < 0xFF00u) continue;
        if (octans_proto_skip_generic_iface(info) ||
            octans_proto_no_power_group(info, ifaces, iface_count) ||
            octans_proto_rainy75_guard(info, ifaces, iface_count)) continue;
        if (octans_broad_group_has_lighting(ifaces, iface_count, info->group_key)) continue;

        uint64_t gh = hash_group_key(info->group_key);
        if (cache_contains(cache, gh)) continue;

        octans_proto_variant_t cands[6];
        size_t cand_n = select_candidates(info, cands);
        if (cand_n == 0) continue;

        int hit_this_iface = 0;
        for (size_t c = 0; c < cand_n; ++c) {
            octans_user_rule_t probe_rule;
            memset(&probe_rule, 0, sizeof(probe_rule));
            snprintf(probe_rule.section, sizeof(probe_rule.section), "broad_%04x", (unsigned)info->vid);
            probe_rule.vid = info->vid;
            probe_rule.pid = info->pid;
            probe_rule.usage_page = info->usage_page;
            probe_rule.usage = info->usage;
            probe_rule.interface_num = (int16_t)info->interface_num;
            probe_rule.kind = infer_kind(info, ifaces, iface_count, cands[c]);
            probe_rule.conn = info->is_bluetooth ? OCTANS_CONN_BLUETOOTH : OCTANS_CONN_DONGLE_24G;
            probe_rule.template_variant = cands[c];
            probe_rule.is_auto = 1;

            octans_proto_reading_t r;
            if (octans_user_rule_query_iface(&probe_rule, info, 150u, &r, NULL, 0, NULL) &&
                r.valid && r.battery_percent >= 1 && r.battery_percent <= 100) {
                const char *tpl_name = octans_variant_to_template_name(cands[c]);
                snprintf(r.source_tag, sizeof(r.source_tag), "broad:%s", tpl_name ? tpl_name : "tpl");
                strcpy(r.poll_group, info->group_key);
                out_readings[produced++] = r;
                hit_this_iface = 1;

                for (size_t k = 0; k < iface_count; ++k) {
                    if (strcmp(ifaces[k].group_key, info->group_key) == 0) {
                        group_hit[k] = 1;
                    }
                }

                if (pending && tpl_name && octans_reading_is_live(&r) &&
                    pending->count < ARRAYSIZE(pending->hits)) {
                    size_t j = pending->count++;
                    pending->hits[j].iface = (uint8_t)i;
                    pending->hits[j].kind = probe_rule.kind;
                    pending->hits[j].variant = cands[c];
                }

                if (debug_log) {
                    fprintf(stderr, "[octans] broad_scan matched %04X:%04X via %s -> %d%%\n",
                            info->vid, info->pid, tpl_name ? tpl_name : "?", (int)r.battery_percent);
                }
                break;
            }
        }

        if (!hit_this_iface) {
            /* If no more matching unhit vendor interfaces remain in this group, negative-cache it. */
            int has_more_in_group = 0;
            for (size_t k = i + 1; k < iface_count; ++k) {
                if (strcmp(ifaces[k].group_key, info->group_key) == 0 &&
                    ifaces[k].usage_page >= 0xFF00u &&
                    !ifaces[k].is_system_exclusive) {
                    octans_proto_variant_t tmp[6];
                    if (select_candidates(&ifaces[k], tmp) > 0) {
                        has_more_in_group = 1;
                        break;
                    }
                }
            }
            if (!has_more_in_group) {
                cache_insert(cache, gh);
            }
        }
    }

    return produced;
}
