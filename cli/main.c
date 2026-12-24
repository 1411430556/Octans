#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "octans_core.h"
#include "octans_version.h"
#include "../core/hid_enum.h"
#include "../core/hid_dev.h"
#include "../core/ble_adverts.h"
#include "../engine/airpods.h"
#include "../engine/broad_scan.h"
#include "../engine/family_request.h"
#include "../engine/hidpp.h"
#include "../engine/prototable.h"
#include "../engine/user_rules.h"
#include "../engine/diag.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static volatile LONG g_stop_watch = 0;

static BOOL WINAPI console_ctrl_handler(DWORD ctrl_type) {
    if (ctrl_type == CTRL_C_EVENT || ctrl_type == CTRL_BREAK_EVENT || ctrl_type == CTRL_CLOSE_EVENT) {
        InterlockedExchange(&g_stop_watch, 1);
        return TRUE;
    }
    return FALSE;
}

static const char *kind_label(octans_device_kind_t k) {
    switch (k) {
    case OCTANS_DEV_MOUSE: return "Mouse";
    case OCTANS_DEV_KEYBOARD: return "Keyboard";
    case OCTANS_DEV_HEADSET: return "Headset";
    case OCTANS_DEV_EARBUDS: return "Earbuds";
    case OCTANS_DEV_GAMEPAD: return "Gamepad";
    case OCTANS_DEV_STYLUS: return "Stylus";
    case OCTANS_DEV_SPEAKER: return "Speaker";
    case OCTANS_DEV_OTHER: return "Other";
    default: return "Unknown";
    }
}

static const char *conn_label(octans_conn_kind_t c) {
    switch (c) {
    case OCTANS_CONN_DONGLE_24G: return "2.4G";
    case OCTANS_CONN_BLUETOOTH: return "BT";
    case OCTANS_CONN_WIRED: return "Wired";
    case OCTANS_CONN_NEARLINK: return "NearLink";
    default: return "-";
    }
}

static const char *power_label(octans_power_state_t p) {
    switch (p) {
    case OCTANS_PWR_DISCHARGING: return "Discharging";
    case OCTANS_PWR_CHARGING: return "Charging";
    case OCTANS_PWR_FULL: return "Full";
    case OCTANS_PWR_SLEEPING: return "Sleeping";
    case OCTANS_PWR_OFFLINE: return "Offline";
    default: return "Unknown";
    }
}

static void print_usage(void) {
    printf(
        "Octans Backend CLI v%s (UI ABI v%d)\n"
        "Usage:\n"
        "  octans-cli.exe probe [--dump] [--raw] [--redact]\n"
        "  octans-cli.exe probe --listen 75v3|shine       Read vendor reports for 15s\n"
        "                                  Enumerate HID/BT interfaces (--redact omits Bluetooth IDs)\n"
        "  octans-cli.exe diag [--brand X] [--model X] [--conn 24g|bt|wired]\n"
        "                                  Generate a privacy-safe read-only diagnostic report\n"
        "  octans-cli.exe list [--json] [--debug]         Query all peripherals once\n"
        "  octans-cli.exe watch [--interval MS] [--json]  Poll continuously on hotplug/timer\n"
        "  octans-cli.exe discover                        Broad-scan unknown vendor HIDs\n"
        "  octans-cli.exe ble-scan [seconds]              Read Apple AirPods / Beats BLE levels\n"
        "  octans-cli.exe list --wait <seconds>           Wait for the first battery level\n"
        "  octans-cli.exe test-rule <ini_path>            Test external devices.ini rule file\n"
        "  octans-cli.exe --once [--json] [--debug]       Alias for `list`\n"
        "  octans-cli.exe --version                       Print version\n",
        OCTANS_VERSION_STR,
        OCTANS_UI_API_VERSION);
}

static void print_devices_table(const octans_device_view_t *views, size_t count) {
    if (count == 0) {
        printf("No supported wireless peripheral battery readings found.\n");
        return;
    }
    printf("Found %zu peripheral(s):\n", count);
    for (size_t i = 0; i < count; ++i) {
        const octans_device_view_t *v = &views[i];
        char name_u8[192], brand_u8[96];
        octans_wide_to_utf8(v->name, name_u8, sizeof(name_u8));
        octans_wide_to_utf8(v->brand, brand_u8, sizeof(brand_u8));

        char batt_str[16];
        if (v->battery_percent >= 0) {
            snprintf(batt_str, sizeof(batt_str), "%d%%", (int)v->battery_percent);
        } else {
            snprintf(batt_str, sizeof(batt_str), "--");
        }

        printf("  %-24s [%s | %s] %5s  %-11s  VID:PID=%04X:%04X",
               name_u8,
               kind_label(v->kind),
               conn_label(v->conn),
               batt_str,
               power_label(v->power_state),
               (unsigned)v->vid,
               (unsigned)v->pid);
        if (v->voltage_mv > 0) {
            printf("  %umV", (unsigned)v->voltage_mv);
        }
        if (v->is_low_battery) {
            printf("  [LOW]");
        }
        if (brand_u8[0]) {
            printf("  (%s)", brand_u8);
        }
        printf("\n");
    }
}

static int run_list(octans_engine_t *eng, int json_mode, int wait_ms) {
    octans_device_view_t views[OCTANS_MAX_DEVICES];
    size_t n = 0;
    const uint64_t deadline = GetTickCount64() + (uint64_t)(wait_ms > 0 ? wait_ms : 0);

    for (;;) {
        int rc = octans_engine_poll(eng, 1);
        if (rc != OCTANS_OK) {
            if (GetTickCount64() >= deadline) {
                /* The tray app holds the cross-process poll mutex while it works; a short retry
                 * keeps a concurrent poll from turning into an empty report. */
                fprintf(stderr, "engine poll failed (%d); close the tray app and retry\n", rc);
                return 1;
            }
            Sleep(1000);
            continue;
        }
        break;
    }

    n = octans_engine_get_devices(eng, views, OCTANS_MAX_DEVICES);
    int ready = 0;
    for (size_t i = 0; i < n; ++i) {
        if (views[i].battery_percent >= 0 || views[i].battery_parts) {
            ready = 1;
            break;
        }
    }
    /* Wait passively for BLE advertisements without repeating full HID scans. */
    if (!ready && wait_ms > 0 && GetTickCount64() < deadline && octans_ble_active()) {
        const uint32_t prev_apple = octans_ble_apple_reports();
        while (GetTickCount64() < deadline) {
            if (octans_ble_apple_reports() != prev_apple) break;
            Sleep(250);
        }
        if (octans_ble_apple_reports() != prev_apple && octans_engine_poll(eng, 0) == OCTANS_OK) {
            n = octans_engine_get_devices(eng, views, OCTANS_MAX_DEVICES);
        }
    }

    if (json_mode) {
        char json_buf[16384];
        int jn = octans_engine_format_json(eng, json_buf, sizeof(json_buf));
        if (jn < 0) {
            fprintf(stderr, "JSON formatting failed (%d)\n", jn);
            return 1;
        }
        printf("%s\n", json_buf);
    } else {
        print_devices_table(views, n);
    }
    return 0;
}

static int run_discover(int debug_mode) {
    octans_hid_info_t ifaces[OCTANS_MAX_HID_IFACES];
    size_t n = octans_hid_enumerate(ifaces, OCTANS_MAX_HID_IFACES);
    uint8_t excluded[OCTANS_MAX_HID_IFACES];
    octans_proto_classify_fa09(ifaces, n, excluded);
    int group_hit[OCTANS_MAX_HID_IFACES];
    memset(group_hit, 0, sizeof(group_hit));

    for (size_t i = 0; i < n; ++i) {
        if (excluded[i] || ifaces[i].vid == OCTANS_LOGITECH_VID) {
            group_hit[i] = 1;
            continue;
        }
        for (size_t p = 0; p < g_protocols_count; ++p) {
            if (octans_proto_matches_iface(&g_protocols[p], &ifaces[i])) {
                group_hit[i] = 1;
                break;
            }
        }
    }

    octans_broad_cache_t cache;
    octans_broad_cache_clear(&cache);
    octans_proto_reading_t hits[16];
    size_t hit_n = octans_broad_scan_unknowns(ifaces, n, group_hit, &cache, NULL, debug_mode, hits, 16);

    if (hit_n > 0) {
        printf("Broad scan matched %zu unknown device(s):\n", hit_n);
        for (size_t i = 0; i < hit_n; ++i) {
            char nu8[192];
            octans_wide_to_utf8(hits[i].name, nu8, sizeof(nu8));
            printf("  %s  VID:PID=%04X:%04X  %d%%  [%s]\n",
                   nu8, (unsigned)hits[i].vid, (unsigned)hits[i].pid,
                   (int)hits[i].battery_percent, hits[i].source_tag);
        }
    } else {
        printf("Broad scan found 0 new matches.\n");
    }

    printf("\nRemaining unrecognized vendor HID interfaces (UP >= 0xFF00):\n");
    size_t rem = 0;
    for (size_t i = 0; i < n; ++i) {
        const octans_hid_info_t *it = &ifaces[i];
        if (group_hit[i] || it->vid == 0u || it->usage_page < 0xFF00u) continue;
        char pu8[192];
        octans_wide_to_utf8(it->product, pu8, sizeof(pu8));
        printf("  [%zu] VID=%04X PID=%04X MI=%02d UP=%04X:%04X IN=%u OUT=%u FEAT=%u PROD=\"%s\"\n",
               i, (unsigned)it->vid, (unsigned)it->pid, it->interface_num,
               (unsigned)it->usage_page, (unsigned)it->usage,
               (unsigned)it->input_len, (unsigned)it->output_len, (unsigned)it->feature_len, pu8);
        ++rem;
    }
    if (rem == 0) printf("  (none)\n");
    return 0;
}

static int run_test_rule(const char *path_u8) {
    wchar_t wpath[MAX_PATH];
    MultiByteToWideChar(CP_UTF8, 0, path_u8, -1, wpath, MAX_PATH);
    wpath[MAX_PATH - 1] = L'\0';

    octans_user_rule_t rules[OCTANS_MAX_USER_RULES];
    size_t rcount = octans_user_rules_load_file(wpath, rules, OCTANS_MAX_USER_RULES);
    if (rcount == 0) {
        fprintf(stderr, "No valid rules loaded from %s\n", path_u8);
        return 1;
    }

    octans_hid_info_t ifaces[OCTANS_MAX_HID_IFACES];
    size_t n = octans_hid_enumerate(ifaces, OCTANS_MAX_HID_IFACES);
    uint8_t policy[OCTANS_MAX_HID_IFACES];
    octans_proto_classify_fa09(ifaces, n, policy);
    int any_ok = 0;

    for (size_t u = 0; u < rcount; ++u) {
        int matched = 0;
        int ok_this = 0;
        int saw_raw = 0;
        for (size_t i = 0; i < n; ++i) {
            if (policy[i] == FA09_SKIP || octans_fa09_passive(policy[i]) ||
                octans_proto_no_power_group(&ifaces[i], ifaces, n) ||
                octans_proto_rainy75_guard(&ifaces[i], ifaces, n) ||
                !octans_user_rule_matches_iface(&rules[u], &ifaces[i])) continue;
            matched = 1;
            octans_proto_reading_t r;
            uint8_t raw[128];
            size_t raw_len = 0;
            if (octans_user_rule_query_iface(&rules[u], &ifaces[i], 300u, &r, raw, sizeof(raw), &raw_len) && r.valid) {
                char nu8[192];
                octans_wide_to_utf8(r.name, nu8, sizeof(nu8));
                printf("[OK] %s -> %s (%04X:%04X): %d%% (%s)\n",
                       rules[u].section, nu8, (unsigned)r.vid, (unsigned)r.pid,
                       (int)r.battery_percent, power_label(r.power_state));
                ok_this = 1;
                any_ok = 1;
                break;
            } else if (raw_len > 0) {
                saw_raw = 1;
                printf("[RAW] %s (%04X:%04X) got %zuB:",
                       rules[u].section, (unsigned)ifaces[i].vid, (unsigned)ifaces[i].pid, raw_len);
                for (size_t b = 0; b < raw_len && b < 24; ++b) printf(" %02X", raw[b]);
                printf("\n");
            }
        }
        if (!matched) {
            printf("[NO_IFACE] %s matched 0 connected interfaces\n", rules[u].section);
        } else if (!ok_this && !saw_raw) {
            printf("[NO_REPLY] %s matched interface(s) but got no reply\n", rules[u].section);
        }
    }
    return any_ok ? 0 : 1;
}

/* Read-only Apple advertisement probe: press nothing, pair nothing, just listen.
 * Useful to confirm AirPods / Beats levels on a machine before/after a regression report. */
static int run_ble_scan(int seconds) {
    printf("Octans Apple BLE probe: listening %d s (passive scan, no connection, no writes)\n\n",
           seconds);

    octans_apple_unit_t units[16];
    size_t unit_count = octans_apple_enumerate_units(units, 16);
    printf("Paired Apple audio units: %zu\n", unit_count);
    for (size_t i = 0; i < unit_count; ++i) {
        char name_u8[192];
        octans_wide_to_utf8(units[i].name, name_u8, sizeof(name_u8));
        printf("  [%zu] pid=0x%04X connected=%d name=\"%s\"\n",
               i, (unsigned)units[i].pid, units[i].connected, name_u8);
    }

    /* Turning the radio on and opening the case can take a moment before the LE stack accepts a
     * watcher, so retry briefly instead of failing on the first refusal. */
    int start_rc = -1;
    for (int attempt = 0; attempt < 12; ++attempt) {
        start_rc = octans_ble_start();
        if (start_rc == 0) break;
        Sleep(250);
    }
    if (start_rc != 0) {
        long hr = octans_ble_last_error();
        printf("\nBLE watcher unavailable (hr=0x%08lX).\n", (unsigned long)hr);
        if (hr == (long)0x800710DFL) {
            printf("  Windows reports the Bluetooth LE stack as \"device not ready\".\n"
                   "  This happens when the Bluetooth radio is switched off (or its LE enumerator\n"
                   "  is not running). Switch Bluetooth on in Settings > Bluetooth & devices,\n"
                   "  wait a few seconds, and run this probe again.\n"
                   "  The probe only listens to broadcast packets; nothing is written to any device.\n");
        } else if (unit_count == 0) {
            printf("  No paired Apple audio device was found either, so pair the AirPods first.\n");
        }
        return 1;
    }

    for (int i = 0; i < seconds * 4; ++i) Sleep(250);

    octans_ble_apple_adv_t adverts[OCTANS_BLE_MAX_ADVERTS];
    size_t adv_count = octans_ble_snapshot(adverts, OCTANS_BLE_MAX_ADVERTS);
    printf("\nReports seen: %u (Apple proximity messages: %u)\n",
           (unsigned)octans_ble_total_reports(), (unsigned)octans_ble_apple_reports());
    printf("Cached Apple advertisements: %zu\n", adv_count);
    for (size_t i = 0; i < adv_count; ++i) {
        const octans_ble_apple_adv_t *a = &adverts[i];
        const wchar_t *model_name = octans_apple_model_name(a->model);
        char model_u8[96];
        octans_wide_to_utf8(model_name ? model_name : L"Unknown", model_u8, sizeof(model_u8));
        printf("  %012llX rssi=%3d model=0x%04X %-22s L=%3d%s R=%3d%s case=%3d%s%s\n",
               (unsigned long long)(a->addr & 0xFFFFFFFFFFFFULL),
               (int)a->rssi,
               (unsigned)a->model,
               model_u8,
               (int)a->left, a->left_charging ? "+" : "",
               (int)a->right, a->right_charging ? "+" : "",
               (int)a->box, a->box_charging ? "+" : "",
               a->single ? "  (single battery)" : "");
        if (a->raw_len > 0u) {
            printf("      raw:");
            for (unsigned k = 0; k < (unsigned)a->raw_len; ++k) {
                printf(" %02X", (unsigned)a->raw[k]);
            }
            printf("\n");
        }
    }

    printf("\nDecoded cards:\n");
    octans_proto_reading_t readings[8];
    size_t n = octans_airpods_poll(readings, 8, GetTickCount64());
    if (n == 0) {
        printf("  (none) - open the case or wear the buds so they broadcast, then retry\n");
    }
    for (size_t i = 0; i < n; ++i) {
        const octans_proto_reading_t *r = &readings[i];
        char name_u8[192];
        octans_wide_to_utf8(r->name, name_u8, sizeof(name_u8));
        printf("  \"%s\" pid=0x%04X %d%% %s L=%d R=%d case=%d id=%s\n",
               name_u8, (unsigned)r->pid, (int)r->battery_percent,
               power_label(r->power_state),
               (int)r->battery_left, (int)r->battery_right, (int)r->battery_case,
               r->stable_id);
    }

    octans_ble_stop();
    return (adv_count > 0) ? 0 : 1;
}

static void print_sample(const uint8_t *buf, int n) {
    for (int i = 0; i < n; ++i) printf(" %02X", buf[i]);
    putchar('\n');
}

/* #181/#185: limit raw capture to the reported vendor collections, never standard input. */
static int listen_receiver(int shine) {
    octans_hid_info_t h[OCTANS_MAX_HID_IFACES];
    octans_hid_dev_t dev[3] = {0};
    uint8_t rid[3] = {0};
    size_t count = octans_hid_enumerate(h, OCTANS_MAX_HID_IFACES), opened = 0;
    for (size_t i = 0; i < count && opened < 3; ++i) {
        const octans_hid_info_t *a = h + i;
        if (a->is_system_exclusive || a->is_bluetooth) continue;
        if (shine) {
            if (a->vid != 0xBE57 || a->pid != 0x1213 || a->interface_num != 3 ||
                _wcsicmp(a->product, L"Feaulle SHINE")) continue;
            if (a->usage_page == 0xFF0B && a->usage == 0x104 && a->feature_len == 62) rid[opened] = 0x2A;
            else if (a->usage_page == 0xFF07 && a->usage == 0x222 && a->feature_len == 61) rid[opened] = 0x24;
            else if (a->usage_page == 0xFF99 && a->usage == 1 && a->feature_len == 64) rid[opened] = 0x9A;
            else continue;
        } else if (a->vid != 0x25A7 || a->pid != 0xFA17 || a->interface_num != 1 ||
                   a->usage_page != 0xFF00 || a->usage != 14 || a->input_len != 32 ||
                   a->output_len != 32 || a->feature_len || _wcsicmp(a->manufacturer, L"RONGYUAN")) continue;
        octans_hid_dev_t *d = dev + opened;
        if (octans_hid_open(a->path, 0, 1, d) < 0) continue;
        if (!d->can_read || d->input_len != a->input_len || d->input_len > 64 ||
            d->feature_len != a->feature_len) { octans_hid_close(d); continue; }
        printf("%04X:%04X UP=%04X\n", a->vid, a->pid, a->usage_page);
        ++opened;
    }
    if (!opened) { puts("No matching receiver."); return 1; }
    puts("Listening 15s. Keep the receiver connected. Toggle device power, then connect the charging cable.");
    fflush(stdout);
    uint8_t buf[64];
    unsigned packets = 0;
    ULONGLONG end = GetTickCount64() + 15000;
    for (int phase = 0; phase < 2; ++phase) {
        for (size_t i = 0; i < opened; ++i) {
            if (rid[i] && octans_hid_get_feature(&dev[i], rid[i], buf, dev[i].feature_len) > 0) {
                printf("FEAT%d", phase);
                print_sample(buf, dev[i].feature_len);
            }
        }
        if (phase) break;
        while (packets < 32 && GetTickCount64() < end) {
            for (size_t i = 0; i < opened && packets < 32; ++i) {
                int n = octans_hid_read_input(&dev[i], buf, sizeof(buf), 60);
                if (n < 0) goto done;
                if (!n || (shine ? (buf[0] != 0x2C && buf[0] != 0x2D && buf[0] != 0x27 &&
                                    buf[0] != 0x9B) : buf[0] != 0xBA)) continue;
                printf("IN");
                print_sample(buf, n);
                ++packets;
            }
        }
    }
done:
    for (size_t i = 0; i < opened; ++i) octans_hid_close(dev + i);
    printf("reports=%u\n", packets);
    return 0;
}

int main(int argc, char **argv) {    SetConsoleOutputCP(CP_UTF8);
    if (argc == 4 && !strcmp(argv[1], "probe") && !strcmp(argv[2], "--listen")) {
        if (!_stricmp(argv[3], "shine")) return listen_receiver(1);
        if (!_stricmp(argv[3], "75v3")) return listen_receiver(0);
        return 2;
    }

    const char *cmd = NULL;
    const char *rule_arg = NULL;
    int dump_caps = 0;
    int raw_dump = 0;
    int redact_ids = 0;
    int json_mode = 0;
    const char *diag_brand = NULL;
    const char *diag_model = NULL;
    int diag_conn = 0;
    int debug_mode = 0;
    int ble_seconds = 8;
    int ble_seconds_set = 0;
    int list_wait_ms = 0;
    uint32_t interval_ms = 15000u;

    for (int i = 1; i < argc; ++i) {
        const char *arg = argv[i];
        if (strcmp(arg, "-h") == 0 || strcmp(arg, "--help") == 0) {
            print_usage();
            return 0;
        } else if (strcmp(arg, "-v") == 0 || strcmp(arg, "--version") == 0) {
            printf("Octans v%s\n", OCTANS_VERSION_STR);
            return 0;
        } else if (strcmp(arg, "--once") == 0) {
            cmd = "list";
        } else if (strcmp(arg, "--dump") == 0) {
            dump_caps = 1;
        } else if (strcmp(arg, "--raw") == 0) {
            raw_dump = 1;
        } else if (strcmp(arg, "--redact") == 0) {
            redact_ids = 1;
        } else if (strcmp(arg, "--json") == 0) {
            json_mode = 1;
        } else if (strcmp(arg, "--debug") == 0) {
            debug_mode = 1;
        } else if (strcmp(arg, "--brand") == 0 && i + 1 < argc) {
            diag_brand = argv[++i];
        } else if (strcmp(arg, "--model") == 0 && i + 1 < argc) {
            diag_model = argv[++i];
        } else if (strcmp(arg, "--conn") == 0 && i + 1 < argc) {
            const char *c = argv[++i];
            if (_stricmp(c, "24g") == 0 || _stricmp(c, "2.4g") == 0) diag_conn = 1;
            else if (_stricmp(c, "bt") == 0 || _stricmp(c, "bluetooth") == 0) diag_conn = 2;
            else if (_stricmp(c, "wired") == 0) diag_conn = 3;
            else { fprintf(stderr, "Unknown connection: %s\n", c); return 2; }
        } else if (strcmp(arg, "--interval") == 0 && i + 1 < argc) {
            interval_ms = (uint32_t)strtoul(argv[++i], NULL, 10);
            if (interval_ms < 1000u) interval_ms = 1000u;
        } else if (strcmp(arg, "--wait") == 0 && i + 1 < argc) {
            int secs = atoi(argv[++i]);
            if (secs < 1) secs = 1;
            if (secs > 120) secs = 120;
            list_wait_ms = secs * 1000;
        } else if (arg[0] != '-' && cmd == NULL) {
            cmd = arg;
        } else if (arg[0] != '-' && cmd != NULL && strcmp(cmd, "test-rule") == 0 && rule_arg == NULL) {
            rule_arg = arg;
        } else if (arg[0] != '-' && cmd != NULL && strcmp(cmd, "ble-scan") == 0 && !ble_seconds_set) {
            ble_seconds = atoi(arg);
            ble_seconds_set = 1;
            if (ble_seconds < 2) ble_seconds = 2;
            if (ble_seconds > 120) ble_seconds = 120;
        } else {
            fprintf(stderr, "Unknown argument: %s\n", arg);
            print_usage();
            return 2;
        }
    }

    if (!cmd) cmd = "list";

    if (strcmp(cmd, "probe") == 0) {
        octans_probe_opts_t opts = {dump_caps || !raw_dump, raw_dump, 1, redact_ids};
        return (octans_probe_run(&opts, stdout) == OCTANS_OK) ? 0 : 1;
    }
    if (strcmp(cmd, "discover") == 0) {
        return run_discover(debug_mode);
    }
    if (strcmp(cmd, "ble-scan") == 0) {
        return run_ble_scan(ble_seconds);
    }
    if (strcmp(cmd, "test-rule") == 0) {
        if (!rule_arg) {
            fprintf(stderr, "Usage: octans-cli.exe test-rule <ini_path>\n");
            return 2;
        }
        return run_test_rule(rule_arg);
    }

    octans_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.poll_interval_ms = interval_ms;
    cfg.passive_listen_ms = 250u;
    cfg.debug_log = debug_mode;

    octans_engine_t *eng = octans_engine_create(&cfg);
    if (!eng) {
        fprintf(stderr, "Failed to initialize Octans engine\n");
        return 1;
    }

    if (strcmp(cmd, "diag") == 0) {
        wchar_t wbrand[96] = {0}, wmodel[128] = {0};
        if (diag_brand) MultiByteToWideChar(CP_UTF8, 0, diag_brand, -1, wbrand, 96);
        if (diag_model) MultiByteToWideChar(CP_UTF8, 0, diag_model, -1, wmodel, 128);
        octans_diag_opts_t opts;
        memset(&opts, 0, sizeof(opts));
        opts.brand_hint = wbrand;
        opts.model_hint = wmodel;
        opts.conn_hint = diag_conn;
        opts.ble_listen_ms = diag_conn == 2 ? 3000 : 0;
        char *report = malloc(OCTANS_AGENT_REPORT_CAP);
        int rc = report ? octans_engine_collect_diagnostics(eng, &opts, report, OCTANS_AGENT_REPORT_CAP) : -1;
        if (rc >= 0) fputs(report, stdout);
        free(report);
        octans_engine_destroy(eng);
        return rc >= 0 ? 0 : 1;
    }

    int exit_code = 0;
    if (strcmp(cmd, "list") == 0) {
        exit_code = run_list(eng, json_mode, list_wait_ms);
    } else if (strcmp(cmd, "watch") == 0) {
        SetConsoleCtrlHandler(console_ctrl_handler, TRUE);
        char prev_json[16384] = {0};
        while (!InterlockedCompareExchange(&g_stop_watch, 0, 0) &&
               !octans_engine_quit_requested(eng)) {
            octans_engine_poll(eng, 0);
            char cur_json[16384];
            if (octans_engine_format_json(eng, cur_json, sizeof(cur_json)) >= 0) {
                if (strcmp(cur_json, prev_json) != 0) {
                    if (json_mode) {
                        printf("%s\n", cur_json);
                    } else {
                        octans_device_view_t views[OCTANS_MAX_DEVICES];
                        size_t n = octans_engine_get_devices(eng, views, OCTANS_MAX_DEVICES);
                        print_devices_table(views, n);
                    }
                    fflush(stdout);
                    strncpy(prev_json, cur_json, sizeof(prev_json) - 1);
                }
            }
            for (uint32_t elapsed = 0;
                 elapsed < interval_ms && !InterlockedCompareExchange(&g_stop_watch, 0, 0);
                 elapsed += 200u) {
                Sleep(200u);
            }
        }
    } else {
        fprintf(stderr, "Unknown command: %s\n", cmd);
        print_usage();
        exit_code = 2;
    }

    octans_engine_destroy(eng);
    return exit_code;
}
