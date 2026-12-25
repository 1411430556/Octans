#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "octans_core.h"
#include "octans_ui_api.h"
#include "../core/bluetooth.h"
#include "../core/ble_adverts.h"
#include "../core/xinput.h"
#include "../engine/family_request.h"
#include "../engine/frame.h"
#include "../engine/sony_h9.h"
#include "../engine/misiom.h"
#include "../engine/hidpp.h"
#include "../engine/airpods.h"
#include "../engine/merge.h"
#include "../engine/keyboard_activity.h"
#include "../core/hotplug.h"
#include "../engine/user_rules.h"
#include "../engine/broad_scan.h"
#include "../engine/diag.h"
#include "../engine/poll_schedule.h"
#include "../include/octans_textbuf.h"
#include "../include/octans_fb_fmt.h"
#include "../include/octans_agent_prompt.h"
#include "../include/octans_fb_hmac_win.h"
#include "../app/capture.h"

static int g_tests_run = 0;
static int g_tests_failed = 0;

#define ASSERT_TRUE(expr) do { \
    ++g_tests_run; \
    if (!(expr)) { \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr); \
        ++g_tests_failed; \
    } \
} while (0)

static void test_capture_targets(void) {
    octans_hid_info_t h[] = {
        {.vid=0x04f3, .pid=0x026e, .group_key="usb1", .product=L"EWEADN X23 Pro",
         .usage_page=1, .usage=2, .input_len=8, .interface_num=0},
        {.vid=0x04f3, .pid=0x026e, .group_key="usb1", .product=L"EWEADN X23 Pro",
         .usage_page=1, .usage=6, .interface_num=1},
        {.vid=0x062a, .pid=0x38cf, .group_key="usb2", .product=L"USB 2.4G Keyboard Mouse",
         .usage_page=1, .usage=6, .interface_num=0},
        {.vid=0x062a, .pid=0x38cf, .group_key="usb2", .product=L"USB 2.4G Keyboard Mouse",
         .usage_page=1, .usage=2, .interface_num=1},
        {.vid=0x5e2a, .pid=0x71b4, .group_key="vhf", .product=L"HID VHF Driver", .usage_page=1, .usage=2},
        {.group_key="system", .usage_page=1, .usage=2},
        {.vid=0xffff, .pid=0xabab, .group_key="bt", .usage_page=1, .usage=2, .is_bluetooth=1},
        {.vid=0x04f3, .pid=0x026e, .group_key="usb1", .product=L"EWEADN X23 Pro",
         .usage_page=1, .usage=2, .input_len=8, .interface_num=0},
    };
    octans_hid_topology_t topo[] = {{.container_hash=1}, {.container_hash=1}, {.container_hash=2},
        {.container_hash=2}, {.container_hash=3}, {.container_hash=4}, {.container_hash=5}, {.container_hash=6}};
    octans_diag_request_t req = {0};
    octans_target_t g[ARRAYSIZE(h)];
    int n = octans_capture_groups(g, h, topo, ARRAYSIZE(h), &req);
    int mouse = OCTANS_DEV_MOUSE, wire = OCTANS_CONN_WIRED, rf = OCTANS_CONN_DONGLE_24G;
    ASSERT_TRUE(n == 6 && g[0].count == 2 && g[1].count == 2);
    ASSERT_TRUE(octans_capture_match(g, n-1, mouse, wire, NULL, 0, NULL) == 0);
    ASSERT_TRUE(octans_capture_match(g, n, OCTANS_DEV_KEYBOARD, rf, NULL, 0, NULL) == 1);
    ASSERT_TRUE(octans_capture_match(g, n, mouse, OCTANS_CONN_BLUETOOTH, NULL, 0, NULL) == 4);
    ASSERT_TRUE(octans_capture_match(g, n, mouse, wire, NULL, 0, NULL) == -1);
    /* Unplugging one mouse must not start diagnosing the other mouse. */
    ASSERT_TRUE(octans_capture_match(g, n-1, mouse, wire, g, n, NULL) < 0);
    ASSERT_TRUE(octans_capture_match(g, n, mouse, wire, g, n-1, NULL) == 5);
    ASSERT_TRUE(octans_capture_match(g, n, mouse, wire, g, 0, NULL) == -1);
    ASSERT_TRUE(octans_capture_match(g, n, mouse, wire, g, n-1, g+1) < 0);
    ASSERT_TRUE(octans_capture_match(g, n, mouse, wire, g, n-1, g) == 5);
    ASSERT_TRUE(octans_capture_match(g, n, mouse, rf, NULL, 0, NULL) == -1);
    ASSERT_TRUE(octans_capture_match(g, n, mouse, rf, g, 1, NULL) == 1);
    ASSERT_TRUE(octans_capture_match(g, n, OCTANS_DEV_OTHER, wire, g, n-1, NULL) == 5);
    ASSERT_TRUE(octans_capture_match(g, n, OCTANS_DEV_KEYBOARD, wire, g, n-1, NULL) < 0);
    wcscpy(req.model_hint, L"X23 Pro");
    wcscpy(h[7].product, L"Other Mouse Pro");
    n = octans_capture_groups(g, h, topo, ARRAYSIZE(h), &req);
    ASSERT_TRUE(octans_capture_match(g, n, mouse, wire, NULL, 0, NULL) == 0);
    ASSERT_TRUE(octans_capture_match(g+5, 1, mouse, wire, NULL, 0, NULL) == -1);
    ASSERT_TRUE(octans_capture_match(g+5, 1, mouse, wire, g, n-1, NULL) == 0);
    ASSERT_TRUE(octans_capture_match(g, n, OCTANS_DEV_GAMEPAD, rf, NULL, 0, NULL) == -2);
    ASSERT_TRUE(octans_capture_match(NULL, 0, OCTANS_DEV_GAMEPAD, rf, NULL, 0, NULL) == -2);
    ASSERT_TRUE(octans_capture_match(g, n, OCTANS_DEV_SPEAKER, rf, NULL, 0, NULL) == -2);
    octans_target_t bt = {.type=TARGET_BT, .live=-1, .kinds=1u<<OCTANS_DEV_SPEAKER, .conns=1u<<OCTANS_CONN_BLUETOOTH};
    ASSERT_TRUE(octans_capture_match(&bt, 1, OCTANS_DEV_SPEAKER, OCTANS_CONN_BLUETOOTH, NULL, 0, NULL) == -1);
    octans_target_t old = bt;
    bt.live = 1;
    ASSERT_TRUE(octans_capture_match(&bt, 1, OCTANS_DEV_SPEAKER, OCTANS_CONN_BLUETOOTH, &old, 1, NULL) == 0);
}

static void test_reconnect(void) {
    int mouse=OCTANS_DEV_MOUSE, removed=0, arrived=0;
    unsigned char absent[4]={0};
    octans_target_t base[]={
        {.vid=1,.pid=1,.container=1,.live=1,.kinds=1u<<OCTANS_DEV_MOUSE},
        {.vid=1,.pid=1,.container=2,.live=1,.kinds=1u<<OCTANS_DEV_OTHER},
        {.vid=3,.pid=4,.container=3,.live=1,.kinds=1u<<OCTANS_DEV_KEYBOARD},
        {.vid=4,.pid=5,.container=4,.live=1,.kinds=1u<<OCTANS_DEV_MOUSE}
    };
    // An initial guess, a new mouse or an unrelated keyboard cannot advance the wizard.
    ASSERT_TRUE(octans_capture_reconnect(base,1,base,1,mouse,0,absent,&removed,&arrived)<0 && !arrived);
    ASSERT_TRUE(octans_capture_reconnect(base,3,base,4,mouse,0,absent,&removed,&arrived)<0 && !arrived);
    ASSERT_TRUE(octans_capture_reconnect(base,3,base,2,mouse,0,absent,&removed,&arrived)<0 && !removed);
    ASSERT_TRUE(octans_capture_reconnect(base,3,base,3,mouse,0,absent,&removed,&arrived)<0 && !arrived);
    ASSERT_TRUE(octans_capture_reconnect(base,3,base,1,mouse,0,absent,&removed,&arrived)<0 && removed);
    ASSERT_TRUE(octans_capture_reconnect(base,3,base,3,mouse,0,absent,&removed,&arrived)==1 && arrived==1);
    absent[0]=1;
    ASSERT_TRUE(octans_capture_reconnect(base,3,base,3,mouse,0,absent,&removed,&arrived)==-1 && arrived==2);
    memset(absent,0,sizeof(absent));
    base[0].conns=1u<<OCTANS_CONN_WIRED;
    ASSERT_TRUE(octans_capture_reconnect(base,1,NULL,0,mouse,OCTANS_CONN_DONGLE_24G,absent,&removed,&arrived)<0 && !removed);
    octans_target_t bt={.type=TARGET_BT,.live=1,.kinds=1u<<OCTANS_DEV_MOUSE,.conns=1u<<OCTANS_CONN_BLUETOOTH};
    octans_target_t offline=bt;
    offline.live=0;
    absent[0]=0;
    ASSERT_TRUE(octans_capture_reconnect(&bt,1,&offline,1,mouse,0,absent,&removed,&arrived)<0 && removed);
    ASSERT_TRUE(octans_capture_reconnect(&bt,1,&bt,1,mouse,0,absent,&removed,&arrived)==0 && arrived==1);
    fb_diag_summary_t summary={0};
    ASSERT_TRUE(!fb_parse_diag_summary("#OCTANS-DIAG v2 ifaces=7 marked=2 ms=10 trunc=0 broad=1 focused=1\\r\\n",&summary)
                && summary.broad && summary.focused && summary.marked==2);
}

static void test_capture_replay(void) {
    ASSERT_TRUE(octans_capture_data_page(0xff01) && octans_capture_data_page(0x85));
    ASSERT_TRUE(!octans_capture_data_page(1) && !octans_capture_data_page(7));
    ASSERT_TRUE(!octans_capture_data_page(9) && !octans_capture_data_page(12));
    octans_packet_t *packets = NULL;
    char line[2048];
    unsigned char data[136] = {0x2a};
    data[61] = 0xa9;
    ASSERT_TRUE(octans_capture_packet(&packets, 1, data, 62, 0, line, sizeof(line)) == 1);
    ASSERT_TRUE(strstr(line, "len=62") && strlen(strstr(line, "data=")+5) == 124);
    ASSERT_TRUE(!strcmp(line+strlen(line)-2, "A9"));
    ASSERT_TRUE(octans_capture_packet(&packets, 1, data, 62, 15001, line, sizeof(line)) == 0);
    ASSERT_TRUE(octans_capture_packet(&packets, 0, data, 62, 15002, line, sizeof(line)) == 1);
    data[61]++;
    ASSERT_TRUE(octans_capture_packet(&packets, 1, data, 62, 20100, line, sizeof(line)) == 2);
    ASSERT_TRUE(strstr(line, "prev_repeat=1") && strstr(line, "last=15001ms") &&
                strstr(line, "AA prev_len=62 delta_0based=3D,"));
    data[0] = 0x24;
    ASSERT_TRUE(octans_capture_packet(&packets, 1, data, 61, 21000, line, sizeof(line)) == 1);
    data[0] = 0x9a;
    ASSERT_TRUE(octans_capture_packet(&packets, 1, data, 64, 22000, line, sizeof(line)) == 1);
    ASSERT_TRUE(octans_capture_packet(&packets, 1, data, sizeof(data), 23000, line, sizeof(line)) == 2);
    ASSERT_TRUE(strstr(line, "prev_len=64") && strstr(line, "87,"));
    ASSERT_TRUE(octans_capture_packet(&packets, 0, data, 64, 24000, line, 4) < 0);
    octans_capture_free_packets(&packets);
    ASSERT_TRUE(packets == NULL);
}

static void test_agent_prompt(void) {
    octans_agent_device_t dev[] = {{L" WOB ", L"Rainy75\r\n秘银", 0}, {L"A", L"B\"C", 3}};
    octans_textbuf_t tb;
    char out[8192];
    octans_tb_init(&tb, out, sizeof(out), NULL);
    ASSERT_TRUE(octans_agent_prompt(&tb, dev, 2, OCTANS_AGENT_PROBE_HEADER, 1, "zh-CN"));
    ASSERT_TRUE(strstr(out, "brand=\"WOB\" model=\"Rainy75 秘银\" link=2.4G") != NULL);
    ASSERT_TRUE(strstr(out, "model=\"B\\\"C\" link=NearLink") != NULL);
    ASSERT_TRUE(strstr(out, "CancelIoEx") && strstr(out, "build.ps1"));
    ASSERT_TRUE(strstr(out, "【角色与目标】") == out && strstr(out, "【验收与交付】"));
    ASSERT_TRUE(strstr(out, "Rainy75") && strstr(out, "K98") && strstr(out, "GetFeature"));
    ASSERT_TRUE(!octans_agent_prompt(&tb, dev, 2, "#OCTANS-DIAG v1", 1, "zh-CN"));
    const char v2[] = "#OCTANS-DIAG v2 ifaces=3 marked=3 ms=30899 trunc=1\r\nHID=3 BT=0 XInput=0\r\n[end]";
    fb_diag_summary_t sum;
    ASSERT_TRUE(!fb_parse_diag_summary(v2, &sum) && sum.ifaces == 3 && sum.truncated && sum.ms == 30899 && !sum.broad);
    const char empty[] = "#OCTANS-DIAG v2 ifaces=0 marked=0 ms=4025 trunc=0 broad=1\r\nHID=0 BT=0 XInput=0\r\n[end]";
    ASSERT_TRUE(!fb_parse_diag_summary(empty,&sum) && sum.broad && !sum.ifaces && !sum.marked && !sum.truncated);
    octans_tb_init(&tb,out,sizeof(out),NULL);
    ASSERT_TRUE(octans_agent_prompt(&tb,dev,2,empty,1,"zh-CN") && strstr(out,empty));
    ASSERT_TRUE(octans_agent_append_report(&tb,v2,2) && strstr(out,empty) && strstr(out,v2));
    octans_tb_init(&tb, out, sizeof(out), NULL);
    ASSERT_TRUE(octans_agent_prompt(&tb, dev, 2, v2, 1, "zh-CN") && strstr(out, v2));
    ASSERT_TRUE(octans_agent_append_report(&tb, v2, 2) && strstr(out, "[device 2]"));
    ASSERT_TRUE(!octans_agent_field(NULL, L" \t　"));
    octans_tb_init(&tb, out, 100, NULL);
    ASSERT_TRUE(!octans_agent_prompt(&tb, dev, 2, OCTANS_AGENT_PROBE_HEADER, 0, "en"));
    octans_tb_init(&tb, out, sizeof(out), NULL);
    dev[0].connection = 1;
    dev[1].connection = 2;
    ASSERT_TRUE(octans_agent_prompt(&tb, dev, 2, OCTANS_AGENT_PROBE_HEADER, 0, "en"));
    ASSERT_TRUE(strstr(out, "link=Bluetooth") && strstr(out, "link=USB"));
    octans_agent_device_t full[OCTANS_AGENT_MAX] = {0};
    for (int i = 0; i < OCTANS_AGENT_MAX; ++i) {
        wmemset(full[i].brand, L'厂', 47);
        wmemset(full[i].model, L'型', 63);
        full[i].connection = (unsigned)i % 4;
    }
    char padded[16384 + sizeof(OCTANS_AGENT_PROBE_HEADER)];
    octans_tb_init(&tb, padded, sizeof(padded), NULL);
    ASSERT_TRUE(octans_agent_prompt(&tb, full, OCTANS_AGENT_MAX, OCTANS_AGENT_PROBE_HEADER, 1, "简体中文"));
    ASSERT_TRUE(strstr(padded, "16. brand=") && strstr(padded, OCTANS_AGENT_PROBE_HEADER));
    ASSERT_TRUE(!octans_agent_prompt(&tb, full, OCTANS_AGENT_MAX+1, OCTANS_AGENT_PROBE_HEADER, 1, "简体中文"));
    size_t size = 300000;
    char *report = malloc(size + 64), *prompt = malloc(size + 16384);
    ASSERT_TRUE(report && prompt);
    if (report && prompt) {
        memset(report, 'x', size);
        memcpy(report, OCTANS_AGENT_PROBE_HEADER, sizeof(OCTANS_AGENT_PROBE_HEADER)-1);
        strcpy(report + size, "\n    FEAT cap: rid=0x15\r\n[local state]\n");
        octans_tb_init(&tb, prompt, size + 16384, NULL);
        ASSERT_TRUE(octans_agent_prompt(&tb, dev, 2, report, 1, "zh-CN"));
        ASSERT_TRUE(strstr(prompt, "\r\n    FEAT cap: rid=0x15\r\n[local state]\r\n") && !strstr(prompt, "\r\r\n"));
    }
    free(report);
    free(prompt);
}

static void test_feedback_diagnostics_primitives(void) {
    char small[8];
    octans_textbuf_t tb;
    octans_tb_init(&tb, small, sizeof(small), NULL);
    octans_tb_printf(&tb, "0123456789");
    ASSERT_TRUE(tb.truncated);
    ASSERT_TRUE(small[sizeof(small) - 1u] == '\0');

    wchar_t brand[32] = L"Logitech";
    wchar_t model[32] = L"G Pro X";
    octans_diag_opts_t opts;
    memset(&opts, 0, sizeof(opts));
    opts.brand_hint = brand;
    opts.model_hint = model;
    opts.conn_hint = 1;
    char report[65536];
    ASSERT_TRUE(octans_engine_collect_diagnostics(NULL, &opts, report, sizeof(report)) > 0);
    ASSERT_TRUE(strstr(report, "#OCTANS-DIAG v1") != NULL);
    ASSERT_TRUE(strstr(report, "recognition=no_engine poll_requested=0") != NULL);
    ASSERT_TRUE(strstr(report, "[bluetooth]\n") != NULL);
    ASSERT_TRUE(strstr(report, "[ble]\nskipped=non_bt_hint") != NULL || strstr(report, " trunc=1\n") != NULL);
    ASSERT_TRUE(strstr(report, "[xinput]\n") != NULL);
    ASSERT_TRUE(strstr(report, "[rules]\n") != NULL);
    ASSERT_TRUE(strstr(report, "[coverage]\n") != NULL || strstr(report, " trunc=1\n") != NULL);
    ASSERT_TRUE(strcmp(octans_diag_power_name(OCTANS_PWR_FULL), "full") == 0);
    ASSERT_TRUE(strcmp(octans_diag_power_name(OCTANS_PWR_CHARGING), "charging") == 0);
    ASSERT_TRUE(strcmp(octans_diag_power_name(OCTANS_PWR_DISCHARGING), "discharging") == 0);
    ASSERT_TRUE(strcmp(octans_diag_power_name(OCTANS_PWR_SLEEPING), "sleeping") == 0);
    ASSERT_TRUE(strcmp(octans_diag_power_name(OCTANS_PWR_OFFLINE), "offline") == 0);
    ASSERT_TRUE(strcmp(octans_diag_power_name(OCTANS_PWR_UNKNOWN), "unknown") == 0);
    ASSERT_TRUE(strstr(report, "[hid]") != NULL);
    ASSERT_TRUE(strstr(report, "\\\\?\\\\") == NULL);
    ASSERT_TRUE(strstr(report, "HID#") == NULL);
    ASSERT_TRUE(strstr(report, "BTHENUM") == NULL);
    ASSERT_TRUE(strstr(report, "BTHLE") == NULL);
    ASSERT_TRUE(strstr(report, "USB\\VID_") == NULL);
    ASSERT_TRUE(strstr(report, "\\Device\\") == NULL);
    opts.kind = OCTANS_DIAG_AGENT_PROBE;
    char *probe = malloc(OCTANS_AGENT_REPORT_CAP);
    ASSERT_TRUE(probe != NULL);
    if (!probe) return;
    int bytes = octans_engine_collect_diagnostics(NULL, &opts, probe, OCTANS_AGENT_REPORT_CAP);
    ASSERT_TRUE(bytes > 0 && (size_t)bytes == strlen(probe));
    ASSERT_TRUE(strstr(probe, OCTANS_AGENT_PROBE_HEADER) == probe);
    ASSERT_TRUE(strstr(probe, "Octans v") && strstr(probe, "Octans HID Probe:"));
    ASSERT_TRUE(strstr(probe, "Octans Bluetooth Probe:") && strstr(probe, "[local state]"));
    ASSERT_TRUE(!strstr(probe, " id=") && !strstr(probe, "PASSIVE_IN") && !strstr(probe, "FEAT["));
    ASSERT_TRUE(!strstr(probe, "\\\\?\\") && !strstr(probe, "[ble]"));
    free(probe);

    octans_hid_info_t hid = {.vid = 0xabcd, .pid = 0x0123, .product = L"Rainy75 秘银",
                             .manufacturer = L"WOB", .serial = L"SNsecret", .path = L"hidden"};
    octans_bt_battery_t bt = {.instance_id = L"private", .name = L"[redacted]", .battery_percent = 75};
    octans_agent_redact_names(&hid);
    const octans_probe_opts_t safe = {1, 0, 1, 1};
    octans_tb_init(&tb, report, sizeof(report), NULL);
    ASSERT_TRUE(octans_probe_write_tb(&safe, &tb, &hid, 1, &bt, 1) == OCTANS_OK);
    ASSERT_TRUE(strstr(report, "VID=ABCD PID=0123") && strstr(report, "MFR=\"WOB\" PROD=\"Rainy75 秘银\""));
    ASSERT_TRUE(strstr(report, "batt=75%") && !strstr(report, "hidden") && !strstr(report, "private"));
    const wchar_t *labels[] = {L"Mouse snSECRET", L"01:AB:23:CD:45:EF", L"01-AB-23-CD-45-EF",
        L"ABCD01234567", L"Test\nforged", L"user@example.org", L"C:\\Users\\private", L"Mouse SN=1234",
        L"Mouse sn_AB12XY34", L"SN123XYZ", L"Mouse 序列号 XY1234", L"01_AB_23_CD_45_EF"};
    for (size_t i = 0; i < sizeof(labels)/sizeof(*labels); ++i) {
        wcscpy(hid.manufacturer, labels[i]);
        wcscpy(hid.product, labels[i]);
        octans_agent_redact_names(&hid);
        ASSERT_TRUE(!wcscmp(hid.manufacturer, L"[redacted]") && !wcscmp(hid.product, L"[redacted]"));
    }
    hid.is_bluetooth = 1;
    wcscpy(hid.product, L"Personal headphones");
    octans_agent_redact_names(&hid);
    ASSERT_TRUE(!wcscmp(hid.product, L"[redacted]"));
    octans_tb_init(&tb, small, sizeof(small), NULL);
    ASSERT_TRUE(octans_probe_write_tb(&safe, &tb, &hid, 1, &bt, 1) == OCTANS_ERR_BUFFER_TOO_SMALL);
}

static void bytes_to_hex(const unsigned char *in, size_t len, char *out) {
    static const char kHex[] = "0123456789abcdef";
    for (size_t i = 0; i < len; ++i) {
        out[i * 2] = kHex[in[i] >> 4];
        out[i * 2 + 1] = kHex[in[i] & 15];
    }
    out[len * 2] = '\0';
}

static int query_hex_digit(char digit) {
    if (digit >= '0' && digit <= '9') return digit - '0';
    if (digit >= 'A' && digit <= 'F') return digit - 'A' + 10;
    if (digit >= 'a' && digit <= 'f') return digit - 'a' + 10;
    return -1;
}

static int decode_query_value(const char *url, const char *key, char *out, size_t cap) {
    const char *param = strchr(url, '?');
    if (!param || !cap) return -1;
    size_t key_len = strlen(key);
    out[0] = '\0';
    do {
        ++param;
        const char *end = param + strcspn(param, "&");
        if ((size_t)(end - param) > key_len && param[key_len] == '=' &&
            strncmp(param, key, key_len) == 0) {
            size_t pos = 0;
            for (const char *p = param + key_len + 1u; p < end; ++p) {
                if (pos >= cap - 1u) return -1;
                if (*p == '%') {
                    if (end - p < 3) return -1;
                    int hi = query_hex_digit(p[1]), lo = query_hex_digit(p[2]);
                    if (hi < 0 || lo < 0) return -1;
                    out[pos++] = (char)((hi << 4) | lo);
                    p += 2;
                } else {
                    out[pos++] = *p;
                }
            }
            out[pos] = '\0';
            return 0;
        }
        param = end;
    } while (*param == '&');
    return -1;
}

static void test_feedback_fmt_and_send(void) {
    /* textbuf: FILE mode and buffer mode must produce identical bytes. */
    {
        char buf_a[128];
        char buf_b[128];
        FILE *fp = tmpfile();
        ASSERT_TRUE(fp != NULL);
        octans_textbuf_t t1, t2;
        octans_tb_init(&t1, buf_a, sizeof(buf_a), NULL);
        octans_tb_init(&t2, NULL, 0, fp);
        const char *fmt = "value=%d text=%s\n";
        octans_tb_printf(&t1, fmt, 42, "octans");
        octans_tb_printf(&t2, fmt, 42, "octans");
        fflush(fp);
        rewind(fp);
        size_t rd = fread(buf_b, 1, sizeof(buf_b) - 1, fp);
        buf_b[rd] = '\0';
        fclose(fp);
        ASSERT_TRUE(strcmp(buf_a, buf_b) == 0);
    }

    /* JSON escaping: quotes, backslashes, controls, CJK and 4-byte emoji. */
    {
        const char input[] = "a\"b\\c\nd\x01" "\xE4\xB8\xAD" "\xF0\x9F\x98\x80";
        char out[128];
        size_t n = fb_json_escape(input, sizeof(input) - 1, out, sizeof(out));
        ASSERT_TRUE(n > 0);
        ASSERT_TRUE(strstr(out, "\\\"") != NULL);
        ASSERT_TRUE(strstr(out, "\\\\") != NULL);
        ASSERT_TRUE(strstr(out, "\\n") != NULL);
        ASSERT_TRUE(strstr(out, "\\u0001") != NULL);
        ASSERT_TRUE(strstr(out, "\xE4\xB8\xAD") != NULL);
        ASSERT_TRUE(strstr(out, "\xF0\x9F\x98\x80") != NULL);
    }

    /* URL encoding. */
    {
        char out[128];
        const char *src = "a b/\xE4\xB8\xAD";
        fb_url_encode(src, strlen(src), out, sizeof(out));
        ASSERT_TRUE(strcmp(out, "a%20b%2F%E4%B8%AD") == 0);
    }

    /* Base64 RFC 4648 vectors. */
    {
        static const struct { const char *in; const char *out; } vec[] = {
            { "", "" }, { "f", "Zg==" }, { "fo", "Zm8=" }, { "foo", "Zm9v" },
            { "foob", "Zm9vYg==" }, { "fooba", "Zm9vYmE=" }, { "foobar", "Zm9vYmFy" }
        };
        char out[64];
        uint8_t dec[64];
        for (size_t i = 0; i < sizeof(vec) / sizeof(vec[0]); ++i) {
            fb_base64_encode((const uint8_t *)vec[i].in, strlen(vec[i].in), out, sizeof(out));
            ASSERT_TRUE(strcmp(out, vec[i].out) == 0);
            int n = fb_base64_decode(vec[i].out, strlen(vec[i].out), dec, sizeof(dec));
            ASSERT_TRUE(n == (int)strlen(vec[i].in));
            ASSERT_TRUE(n <= 0 || memcmp(dec, vec[i].in, (size_t)n) == 0);
        }
    }

    /* HMAC-SHA256 RFC 4231 case 2. */
    {
        unsigned char mac[32];
        char hex[65];
        ASSERT_TRUE(octans_hmac_sha256("Jefe", 4,
                                       (const unsigned char *)"what do ya want for nothing?", 28,
                                       mac));
        bytes_to_hex(mac, 32, hex);
        ASSERT_TRUE(strcmp(hex, "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843") == 0);
    }

    /* Feishu signature: Base64(HMAC-SHA256(ts + "\n" + secret, "")). */
    {
        char key[64];
        snprintf(key, sizeof(key), "%s\n%s", "1700000000", "my-test-secret");
        unsigned char mac[32];
        char b64[64];
        ASSERT_TRUE(octans_hmac_sha256(key, strlen(key), (const unsigned char *)"", 0, mac));
        fb_base64_encode(mac, 32, b64, sizeof(b64));
        ASSERT_TRUE(strcmp(b64, "u3xUUxYnAwA1Whh18YRCpw3Bpqv4pw6hHw+TvxoyVn0=") == 0);
    }

    /* Ticket format. */
    {
        uint8_t rnd[4] = { 0, 0, 0, 0x1F };
        char ticket[16];
        size_t n = fb_ticket_format(2026, 12, 11, rnd, ticket);
        ASSERT_TRUE(n == 13);
        ASSERT_TRUE(strcmp(ticket, "OC261211-000Z") == 0);
        for (size_t i = 0; i < n; ++i) {
            char c = ticket[i];
            int ok = (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || c == '-';
            ASSERT_TRUE(ok);
        }
    }

    /* Diagnostic summary line. */
    {
        const char *report = "#OCTANS-DIAG v1 ifaces=18 vendor=6 bt=2 xinput=0 recognized=2 marked=3 ms=1830 trunc=1\n[meta]\n";
        fb_diag_summary_t sum;
        ASSERT_TRUE(fb_parse_diag_summary(report, &sum) == 0);
        ASSERT_TRUE(sum.ifaces == 18);
        ASSERT_TRUE(sum.marked == 3);
        ASSERT_TRUE(sum.ms == 1830);
        ASSERT_TRUE(sum.truncated == 1);
    }

    /* Hint matching: brand is case-insensitive; model words shorter than 3 are ignored. */
    {
        ASSERT_TRUE(octans_diag_hint_matches(L"Logitech", L"USB Receiver", L"logitech", NULL));
        ASSERT_TRUE(octans_diag_hint_matches(L"Logitech", L"G PRO X SUPERLIGHT", NULL, L"G Pro X"));
        ASSERT_TRUE(!octans_diag_hint_matches(L"Logitech", L"USB Receiver", NULL, L"G Pro X"));
        ASSERT_TRUE(!octans_diag_hint_matches(L"Acme", L"Mouse", NULL, L"G X"));
    }

    /* Feishu splitting: line-aligned, <= budget, at most four chunks. */
    {
        const size_t total = 50000;
        char *text = (char *)malloc(total + 1);
        ASSERT_TRUE(text != NULL);
        size_t pos = 0;
        int line = 0;
        while (pos + 48 < total) {
            int n = snprintf(text + pos, total - pos,
                             "line %04d 0123456789 abcdefghijklmnopqrstuvwxyz\n", line++);
            if (n <= 0) break;
            pos += (size_t)n;
        }
        text[pos] = '\0';
        char *parts = (char *)malloc(4 * 20000);
        size_t lens[4] = {};
        int trunc = 0;
        size_t chunks = fb_split_lines(text, pos, 19000, parts, 20000, 4, lens, &trunc);
        ASSERT_TRUE(chunks >= 1 && chunks <= 4);
        ASSERT_TRUE(trunc == 0);
        for (size_t i = 0; i < chunks; ++i) {
            ASSERT_TRUE(lens[i] <= 20000);
            ASSERT_TRUE(fb_json_escaped_len(parts + i * 20000, lens[i]) <= 19000);
        }
        ASSERT_TRUE(text[pos - 1] == '\n');

        char *big = (char *)malloc(200001);
        ASSERT_TRUE(big != NULL);
        memset(big, 'x', 200000);
        big[200000] = '\0';
        size_t big_lens[4] = {};
        trunc = 0;
        size_t big_chunks = fb_split_lines(big, 200000, 19000, parts, 20000, 4, big_lens, &trunc);
        ASSERT_TRUE(big_chunks == 4);
        ASSERT_TRUE(trunc == 1);

        free(big);
        free(parts);
        free(text);
    }

    /* Rate limiting. */
    {
        uint64_t now = 1700000000ull;
        ASSERT_TRUE(fb_rate_limited(now - 30ull, 1, 20261211u, 20261211u, now) == 1);
        ASSERT_TRUE(fb_rate_limited(now - 100ull, 1, 20261211u, 20261211u, now) == 0);
        ASSERT_TRUE(fb_rate_limited(now - 100ull, 8, 20261211u, 20261211u, now) == 1);
        ASSERT_TRUE(fb_rate_limited(now - 100ull, 8, 20261210u, 20261211u, now) == 0);
    }

    /* Device requests use separate Issue Form fields. Bugs and ideas use title/body. */
    {
        const char prefix[] = "https://github.com/s0ng1v/Octans/issues/new?title=";
        const char *brand = "罗技 & Co.";
        const char *model = "G PRO + #1";
        const char *env = "Octans v2.1.7 / Windows 11 22631";
        const char *desc = "电量不显示 50% 🙂\r\nA&B = what? #details";
        const char *connections[] = { "2.4G 接收器", "蓝牙", "有线" };
        const char *old_keys[] = { "template", "brand", "model", "connection", "official_driver",
                                  "notes", "idea", "diagnostics", "env", "description" };
        char url[FB_GITHUB_URL_CAP], title[512], body[FB_GITHUB_URL_MAX + 1u];
        ASSERT_TRUE(strcmp(fb_github_connection_label(0), "") == 0);
        for (int conn = 1; conn <= 3; ++conn) {
            ASSERT_TRUE(strcmp(fb_github_connection_label(conn), connections[conn - 1]) == 0);
            for (int kind = 0; kind <= 1; ++kind) {
                int shown = conn != 3;
                ASSERT_TRUE(fb_build_github_url(kind, brand, model, fb_github_connection_label(conn),
                                                shown, NULL, desc, env, url, sizeof(url)) == 0);
                ASSERT_TRUE(decode_query_value(url, "title", title, sizeof(title)) == 0);
                char expected_title[512];
                snprintf(expected_title, sizeof(expected_title), "%s %s %s",
                         kind == 0 ? "[Device]" : "[Bug]", brand, model);
                ASSERT_TRUE(strcmp(title, expected_title) == 0);
                if (kind == 0) {
                    const char form[] = "https://github.com/s0ng1v/Octans/issues/new?template=device_request.yml&title=";
                    ASSERT_TRUE(strncmp(url, form, sizeof(form) - 1u) == 0);
                    ASSERT_TRUE(decode_query_value(url, "brand", body, sizeof(body)) == 0 && strcmp(body, brand) == 0);
                    ASSERT_TRUE(decode_query_value(url, "model", body, sizeof(body)) == 0 && strcmp(body, model) == 0);
                    ASSERT_TRUE(decode_query_value(url, "connection", body, sizeof(body)) == -1);
                    ASSERT_TRUE(decode_query_value(url, "notes", body, sizeof(body)) == -1);
                    ASSERT_TRUE(decode_query_value(url, "official_driver", body, sizeof(body)) == -1);
                    ASSERT_TRUE(decode_query_value(url, "battery_confirmation", body, sizeof(body)) == -1);
                    ASSERT_TRUE(decode_query_value(url, "device_type", body, sizeof(body)) == -1);
                    ASSERT_TRUE(decode_query_value(url, "body", body, sizeof(body)) == -1);
                    ASSERT_TRUE(decode_query_value(url, "diagnostics", body, sizeof(body)) == -1);
                    ASSERT_TRUE(decode_query_value(url, "probe_output", body, sizeof(body)) == -1);
                    continue;
                }
                ASSERT_TRUE(strncmp(url, prefix, sizeof(prefix) - 1u) == 0);
                const char *body_param = strchr(url, '&');
                ASSERT_TRUE(body_param && strncmp(body_param, "&body=", 6) == 0);
                ASSERT_TRUE(body_param && strchr(body_param + 1, '&') == NULL);
                ASSERT_TRUE(decode_query_value(url, "body", body, sizeof(body)) == 0);
                ASSERT_TRUE(strstr(body, "**类型 / Type**: 问题反馈 / Bug report") != NULL);
                ASSERT_TRUE(strstr(body, "**品牌 / Brand**: 罗技 & Co.") != NULL);
                ASSERT_TRUE(strstr(body, "**型号 / Model**: G PRO + #1") != NULL);
                char expected_conn[80];
                snprintf(expected_conn, sizeof(expected_conn), "**连接方式 / Connection**: %s\n",
                         connections[conn - 1]);
                ASSERT_TRUE(strstr(body, expected_conn) != NULL);
                ASSERT_TRUE(strstr(body, shown ? "Windows Bluetooth**: 是 / Yes"
                                               : "Windows Bluetooth**: 未确认 / Not confirmed") != NULL);
                ASSERT_TRUE(strstr(body, "**App 版本与系统 / Version & OS**: Octans v2.1.7 / Windows 11 22631") != NULL);
                const char *description = strstr(body, desc);
                ASSERT_TRUE(description != NULL);
                ASSERT_TRUE(description && strcmp(description + strlen(desc),
                            "\n\n## 设备诊断 / Device Diagnostics\n\n"
                            "请在下方粘贴设备诊断（Ctrl+V），长报告请附 .txt 文件。 / Paste the device diagnostics below (Ctrl+V) or attach a large report as a .txt file.\n\n") == 0);
                for (size_t i = 0; i < sizeof(old_keys) / sizeof(old_keys[0]); ++i) {
                    ASSERT_TRUE(decode_query_value(url, old_keys[i], title, sizeof(title)) == -1);
                }
            }
        }

        /* Short and long diagnostic reports vary independently of the issue URL. */
        char diagnostics[9001] = "DIAGNOSTIC-SHORT-MARKER";
        char after[FB_GITHUB_URL_CAP];
        ASSERT_TRUE(fb_build_github_url(1, brand, model, connections[1], 1, NULL, desc, env,
                                       url, sizeof(url)) == 0);
        ASSERT_TRUE(strstr(url, diagnostics) == NULL);
        memset(diagnostics, 'X', sizeof(diagnostics) - 1u);
        memcpy(diagnostics, "DIAGNOSTIC-LONG-MARKER", sizeof("DIAGNOSTIC-LONG-MARKER") - 1u);
        diagnostics[sizeof(diagnostics) - 1u] = '\0';
        ASSERT_TRUE(fb_build_github_url(1, brand, model, connections[1], 1, NULL, desc, env,
                                       after, sizeof(after)) == 0);
        ASSERT_TRUE(memcmp(url, after, strlen(url) + 1u) == 0);
        ASSERT_TRUE(decode_query_value(after, "body", body, sizeof(body)) == 0);
        ASSERT_TRUE(strstr(body, "DIAGNOSTIC-LONG-MARKER") == NULL);

        /* An idea's title is independent of its body, including non-ASCII text. */
        const char *idea_title = "增加 & 优化 50% 🙂 #1";
        ASSERT_TRUE(fb_build_github_url(2, brand, model, connections[0], 1, idea_title, desc,
                                       env, url, sizeof(url)) == 0);
        ASSERT_TRUE(decode_query_value(url, "title", title, sizeof(title)) == 0);
        ASSERT_TRUE(strcmp(title, "[Idea] 增加 & 优化 50% 🙂 #1") == 0);
        ASSERT_TRUE(decode_query_value(url, "body", body, sizeof(body)) == 0);
        ASSERT_TRUE(strcmp(body, desc) == 0);
        ASSERT_TRUE(fb_build_github_url(2, NULL, NULL, NULL, 0, NULL, desc, NULL, url, sizeof(url)) == -1);
        ASSERT_TRUE(url[0] == '\0');
        ASSERT_TRUE(fb_build_github_url(2, NULL, NULL, NULL, 0, "  \t", desc, NULL, url, sizeof(url)) == -1);
        ASSERT_TRUE(fb_build_github_url(2, NULL, NULL, NULL, 0, "a\nb", desc, NULL, url, sizeof(url)) == -1);
        ASSERT_TRUE(fb_build_github_url(2, NULL, NULL, NULL, 0, idea_title, "", NULL, url, sizeof(url)) == 0);
        char long_note[FB_GITHUB_URL_MAX + 2u];
        size_t idea_len = FB_GITHUB_URL_MAX - strlen(url);
        memset(long_note, 'a', sizeof(long_note));
        long_note[idea_len] = '\0';
        ASSERT_TRUE(fb_build_github_url(2, NULL, NULL, NULL, 0, idea_title, long_note, NULL, url, sizeof(url)) == 0);
        ASSERT_TRUE(strlen(url) == FB_GITHUB_URL_MAX);
        ASSERT_TRUE(fb_build_github_url(2, NULL, NULL, NULL, 0, idea_title, long_note, NULL, url, FB_GITHUB_URL_MAX) == -1);
        ASSERT_TRUE(url[0] == '\0');
        long_note[idea_len] = 'a';
        long_note[idea_len + 1u] = '\0';
        ASSERT_TRUE(fb_build_github_url(2, NULL, NULL, NULL, 0, idea_title, long_note, NULL, url, sizeof(url)) == -2);
        ASSERT_TRUE(url[0] == '\0');

        for (size_t i = 0; i < 1000; ++i) memcpy(long_note + i * 3u, "中", 3u);
        long_note[3000] = '\0';
        /* A previous Bug draft must not leak its connection or description into a device request. */
        ASSERT_TRUE(fb_build_github_url(0, brand, model, connections[0], 1, NULL, long_note, env,
                                       url, sizeof(url)) == 0);
        ASSERT_TRUE(fb_build_github_url(0, brand, model, NULL, 1, NULL, "", env, after, sizeof(after)) == 0);
        ASSERT_TRUE(strcmp(url, after) == 0);
        size_t device_len = strlen(url);
        ASSERT_TRUE(fb_build_github_url(0, brand, model, NULL, 1, NULL, "", env, url, device_len) == -1);
        ASSERT_TRUE(url[0] == '\0');
        ASSERT_TRUE(fb_build_github_url(1, brand, model, connections[0], 1, NULL, long_note, env,
                                       url, sizeof(url)) == -2);
        ASSERT_TRUE(url[0] == '\0');
        url[0] = 'x';
        ASSERT_TRUE(fb_build_github_url(1, brand, model, connections[0], 1, NULL, desc, env, url, 1) == -1);
        ASSERT_TRUE(url[0] == '\0');
    }

    /* A capacity failure leaves both the cursor and every buffer byte untouched. */
    {
        char out[16] = "pre";
        char before[sizeof(out)];
        memcpy(before, out, sizeof(out));
        size_t pos = 3;
        ASSERT_TRUE(fb_url_append_encoded(out, 7, &pos, "a&", 2) == -1);
        ASSERT_TRUE(pos == 3 && memcmp(out, before, sizeof(out)) == 0);
        ASSERT_TRUE(fb_url_append_encoded(out, 8, &pos, "a&", 2) == 0);
        ASSERT_TRUE(pos == 7 && strcmp(out, "prea%26") == 0);
    }
}

#define ASSERT_EQ_INT(expected, actual) do { \
    ++g_tests_run; \
    long long _e = (long long)(expected); \
    long long _a = (long long)(actual); \
    if (_e != _a) { \
        fprintf(stderr, "FAIL %s:%d: %s expected %lld got %lld\n", \
                __FILE__, __LINE__, #actual, _e, _a); \
        ++g_tests_failed; \
    } \
} while (0)

static void test_checksums_and_curves(void) {
    /* 1. Razer90 XOR bytes[2..87] */
    uint8_t razer[91];
    octans_proto_build_razer90(0x1Fu, 0x80u, razer);
    ASSERT_EQ_INT(0x85, razer[89]); /* frame[88] after 1B report id */
    octans_proto_build_razer90(0x1Fu, 0x84u, razer);
    ASSERT_EQ_INT(0x81, razer[89]);

    /* 2. Compx checksum: sum(0..15) + csum == 0x55 mod 256 */
    uint8_t compx[17];
    octans_proto_build_compx(0x04u, compx);
    ASSERT_EQ_INT(0x49, compx[16]); /* 0x55 - (0x08 + 0x04) = 0x49 */

    /* 3. EWEADN sum[5..31] */
    uint8_t eweadn[33];
    octans_proto_build_eweadn(0x30u, eweadn);
    ASSERT_EQ_INT(0x00, eweadn[0]);
    ASSERT_EQ_INT(0x30, eweadn[1]);
    ASSERT_EQ_INT(0x00, eweadn[32]);

    /* 4. CRC16-CCITT-FALSE ("123456789" -> 0x29B1) */
    const uint8_t vec[9] = {'1','2','3','4','5','6','7','8','9'};
    ASSERT_EQ_INT(0x29B1, octans_crc16_ccitt_false(vec, 9));

    /* 5. Voltage curves */
    ASSERT_EQ_INT(100, octans_mv_to_percent(4200, CURVE_SOLAAR_13PT));
    ASSERT_EQ_INT(100, octans_mv_to_percent(4186, CURVE_SOLAAR_13PT));
    ASSERT_EQ_INT(50, octans_mv_to_percent(3811, CURVE_SOLAAR_13PT));
    ASSERT_EQ_INT(0, octans_mv_to_percent(3400, CURVE_SOLAAR_13PT));
    ASSERT_EQ_INT(35, octans_mv_to_percent(3765, CURVE_SOLAAR_13PT)); /* midpoint between 3751(30) and 3778(40) */
    ASSERT_EQ_INT(45, octans_mv_to_percent(3795, CURVE_SOLAAR_13PT)); /* midpoint between 3778(40) and 3811(50) */
    ASSERT_EQ_INT(50, octans_mv_to_percent(3817, CURVE_LOGI_G535));
    ASSERT_EQ_INT(28, octans_mv_to_percent(3780, CURVE_AIROHA_BARRACUDA));
    ASSERT_EQ_INT(73, octans_mv_to_percent(3975, CURVE_AIROHA_BARRACUDA)); /* Razer app read 70 % here; 3960 mV knot = 70 */
}

static void test_hidpp_c54f(void) {
    octans_hid_info_t h = {.vid=0x046D,.pid=0xC54F,.usage_page=0xFF43,.usage=0x0301,
                            .input_len=7,.output_len=7};
    ASSERT_EQ_INT(7, octans_hidpp_c54f_report_size(&h));
    h.usage = 0x0302;
    ASSERT_EQ_INT(0, octans_hidpp_c54f_report_size(&h));
    h.input_len = h.output_len = 20;
    ASSERT_EQ_INT(20, octans_hidpp_c54f_report_size(&h));
    h.is_system_exclusive = 1;
    ASSERT_EQ_INT(0, octans_hidpp_c54f_report_size(&h));
    h.is_system_exclusive = 0; h.is_bluetooth = 1;
    ASSERT_EQ_INT(0, octans_hidpp_c54f_report_size(&h));
    h.is_bluetooth = 0; h.pid = 0xC54E;
    ASSERT_EQ_INT(0, octans_hidpp_c54f_report_size(&h));
    h.pid = 0xC54F; h.input_len = 19;
    ASSERT_EQ_INT(0, octans_hidpp_c54f_report_size(&h));
    octans_proto_reading_t a = {.stable_id="hidpp:046d:c54f:slot1",.name=L"Other mouse"}, b = a;
    octans_hidpp_c54f_identity("receiver A", 1, &a);
    octans_hidpp_c54f_identity("receiver B", 1, &b);
    ASSERT_TRUE(a.merge_by_stable_id && strcmp(a.stable_id,b.stable_id));
    ASSERT_TRUE(!wcscmp(a.name, L"Other mouse"));
    strcpy(b.stable_id, "hidpp:1234abcd");
    octans_hidpp_c54f_identity("receiver B", 1, &b);
    ASSERT_TRUE(!strcmp(b.stable_id, "hidpp:1234abcd"));
}

static void test_hidpp(void) {
    uint8_t req20[20];
    octans_hidpp_build_long(0x01u, 0x05u, 0x01u, 0x0Au, NULL, 0, req20);
    ASSERT_EQ_INT(0x11, req20[0]);
    ASSERT_EQ_INT(0x01, req20[1]);
    ASSERT_EQ_INT(0x05, req20[2]);
    ASSERT_EQ_INT(0x1A, req20[3]);

    uint8_t err_frame[20] = {0x11, 0x01, 0xFF, 0x00, 0x1A, 0x09};
    uint8_t err_code = 0;
    ASSERT_EQ_INT(1, octans_hidpp_parse_error(err_frame, 20, &err_code));
    ASSERT_EQ_INT(0x09, err_code);

    uint8_t err10[7] = {0x10, 0x02, 0x8F, 0x00, 0x1A, 0x01};
    ASSERT_EQ_INT(1, octans_hidpp_parse_error(err10, 7, &err_code));
    ASSERT_EQ_INT(0x01, err_code);

    octans_proto_reading_t r;
    octans_reading_init(&r);
    const uint8_t p1004[4] = {78, 0x04, 0x00, 0x00};
    ASSERT_EQ_INT(1, octans_hidpp_parse_unified_battery(p1004, 4, &r));
    ASSERT_EQ_INT(78, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    ASSERT_EQ_INT(0, r.is_estimated);

    /* Approx flag when pct == 0 or soc_supported == 0 (level 4->60%, 8->100%) */
    octans_reading_init(&r);
    const uint8_t p1004_approx[4] = {0, 0x02, 0x01, 0x00};
    ASSERT_EQ_INT(1, octans_hidpp_parse_unified_battery(p1004_approx, 4, &r));
    ASSERT_EQ_INT(20, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    ASSERT_EQ_INT(1, r.is_estimated);

    octans_reading_init(&r);
    const uint8_t p1004_nosoc[4] = {42, 0x04, 0x00, 0x00}; /* soc_supported=0 -> must ignore byte0 and use level 4=60% */
    ASSERT_EQ_INT(1, octans_hidpp_parse_unified_battery_ex(p1004_nosoc, 4, 0, &r));
    ASSERT_EQ_INT(60, r.battery_percent);
    ASSERT_EQ_INT(1, r.is_estimated);

    /* 0x1000: normal + charging-0 rejected + full-0 -> 100% */
    octans_reading_init(&r);
    const uint8_t p1000[4] = {64, 50, 0x03, 0x00};
    ASSERT_EQ_INT(1, octans_hidpp_parse_battery_status(p1000, 4, &r));
    ASSERT_EQ_INT(64, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);

    octans_reading_init(&r);
    const uint8_t p1000_chg0[4] = {0, 0, 0x01, 0x00};
    ASSERT_EQ_INT(0, octans_hidpp_parse_battery_status(p1000_chg0, 4, &r));

    octans_reading_init(&r);
    const uint8_t p1000_full0[4] = {0, 0, 0x03, 0x00};
    ASSERT_EQ_INT(1, octans_hidpp_parse_battery_status(p1000_full0, 4, &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);

    /* 0x1001 voltage (3989 mV = 80%, full 0x81, charging 0x80, undefined 0x83 guard) */
    octans_reading_init(&r);
    const uint8_t p1001[4] = {0x0F, 0x95, 0x81, 0x00};
    ASSERT_EQ_INT(1, octans_hidpp_parse_battery_voltage(p1001, 4, &r));
    ASSERT_EQ_INT(3989, r.voltage_mv);
    ASSERT_EQ_INT(80, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);

    octans_reading_init(&r);
    const uint8_t p1001_chg[4] = {0x0F, 0x95, 0x80, 0x00};
    ASSERT_EQ_INT(1, octans_hidpp_parse_battery_voltage(p1001_chg, 4, &r));
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    octans_reading_init(&r);
    const uint8_t p1001_83[4] = {0x0F, 0x95, 0x83, 0x00}; /* bit0..2=3 undefined -> NOT full/charging */
    ASSERT_EQ_INT(1, octans_hidpp_parse_battery_voltage(p1001_83, 4, &r));
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);

    /* 0x1F20 ADC: connected+charging (0x03), full (0x05), unlinked (0x00) */
    octans_reading_init(&r);
    const uint8_t p1f20[4] = {0x0E, 0xE3, 0x03, 0x00}; /* 3811 mV = 50%, connected+charging */
    ASSERT_EQ_INT(1, octans_hidpp_parse_adc_battery(p1f20, 4, &r));
    ASSERT_EQ_INT(50, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    octans_reading_init(&r);
    const uint8_t p1f20_full[4] = {0x10, 0x5E, 0x05, 0x00}; /* 4190 mV = 100%, connected+full */
    ASSERT_EQ_INT(1, octans_hidpp_parse_adc_battery(p1f20_full, 4, &r));
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);

    octans_reading_init(&r);
    const uint8_t p1f20_off[4] = {0x0E, 0xE3, 0x00, 0x00};
    ASSERT_EQ_INT(0, octans_hidpp_parse_adc_battery(p1f20_off, 4, &r));

    /* 0x0104 CentPP Audio SoC */
    octans_reading_init(&r);
    const uint8_t p0104[4] = {74, 0x80, 0x00, 0x00};
    ASSERT_EQ_INT(1, octans_hidpp_parse_centpp_soc(p0104, 4, &r));
    ASSERT_EQ_INT(74, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    /* modelId prefix classification */
    octans_device_kind_t mk = OCTANS_DEV_UNKNOWN;
    ASSERT_EQ_INT(1, octans_hidpp_classify_model_id("MOUSE.g502_hero", &mk));
    ASSERT_EQ_INT(OCTANS_DEV_MOUSE, mk);
    ASSERT_EQ_INT(1, octans_hidpp_classify_model_id("HEADSET.g733", &mk));
    ASSERT_EQ_INT(OCTANS_DEV_HEADSET, mk);
    ASSERT_EQ_INT(-1, octans_hidpp_classify_model_id("WHEEL.g923", &mk));
    ASSERT_EQ_INT(-1, octans_hidpp_classify_model_id("GAMEPAD.f710", &mk));

    /* HID++ 1.0 reg 0x0D, 0x07 (4-level & direct pct), and 0x0F (voltage) */
    octans_reading_init(&r);
    const uint8_t reg0d[3] = {55, 0x00, 0x50};
    ASSERT_EQ_INT(1, octans_hidpp_parse_v10_reg0d(reg0d, 3, &r));
    ASSERT_EQ_INT(55, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    octans_reading_init(&r);
    const uint8_t reg07[2] = {5, 0x22};
    ASSERT_EQ_INT(1, octans_hidpp_parse_v10_reg07(reg07, 2, &r));
    ASSERT_EQ_INT(50, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);

    octans_reading_init(&r);
    const uint8_t reg07_pct[4] = {68, 0x00, 0x00, 0x01};
    ASSERT_EQ_INT(1, octans_hidpp_parse_v10_reg07(reg07_pct, 4, &r));
    ASSERT_EQ_INT(68, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    octans_reading_init(&r);
    const uint8_t reg0f[2] = {0x0E, 0xE3}; /* 3811 mV = 50% */
    ASSERT_EQ_INT(1, octans_hidpp_parse_v10_reg0f(reg0f, 2, &r));
    ASSERT_EQ_INT(50, r.battery_percent);
}

static void test_razer_and_sinowealth(void) {
    /* DeathAdder V4 Pro example from docs/02: 02 1f 00 00 00 02 07 80 00 ab */
    uint8_t rz_resp[90] = {0x02, 0x1F, 0x00, 0x00, 0x00, 0x02, 0x07, 0x80, 0x00, 0xAB};
    uint8_t st = 0, val = 0;
    ASSERT_EQ_INT(1, octans_proto_parse_razer90(rz_resp, 90, 0x80u, &st, &val));
    ASSERT_EQ_INT(0x02, st);
    ASSERT_EQ_INT(67, octans_round_div((uint32_t)val * 100u, 255u));

    /* With leading Report ID 0x00 (91B) */
    uint8_t rz91[91] = {0x00, 0x04, 0x1F, 0x00, 0x00, 0x00, 0x02, 0x07, 0x80, 0x00, 0x00};
    ASSERT_EQ_INT(1, octans_proto_parse_razer90(rz91, 91, 0x80u, &st, &val));
    ASSERT_EQ_INT(0x04, st); /* idle/sleep */

    /* Synapse crosstalk mismatch (wrong cmd_id) */
    rz_resp[7] = 0x84u;
    ASSERT_EQ_INT(0, octans_proto_parse_razer90(rz_resp, 90, 0x80u, &st, &val));

    /* Sinowealth sliding match: a1 00 02 02 00 83 01 4b */
    octans_proto_reading_t r;
    octans_reading_init(&r);
    const uint8_t sino[12] = {0x00, 0xA1, 0x00, 0x02, 0x02, 0x00, 0x83, 0x01, 0x4B, 0x00};
    ASSERT_EQ_INT(1, octans_proto_parse_sinowealth(sino, sizeof(sino), &r));
    ASSERT_EQ_INT(75, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    /* Sinowealth heartbeat */
    octans_reading_init(&r);
    const uint8_t hb[4] = {0x03, 0x00, 80, 0x00};
    ASSERT_EQ_INT(1, octans_proto_parse_sinowealth(hb, 4, &r));
    ASSERT_EQ_INT(80, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
}

static void test_razer_barracuda_x_race(void) {
    /* Frames captured on real hardware: Barracuda X 2.4G dongle 1532:0552 (Macronix), Report ID 0x01. */
    const uint8_t f_remote[64] = {0x01,0x80,0x0D,0x50,0x49,0x01,0xC0,0xD9,0x65,0x91,0x00,0x03,0x00,
                                  0x0E,0x81,0x00};
    const uint8_t f_batt2[64] = {0x01,0x80,0x11,0x50,0x49,0x01,0xDB,0x7C,0x03,0x02,0x00,0x07,0x00,
                                 0x06,0x82,0x00,0x7D,0x10,0x00,0x00}; /* 0x107D = 4221 mV */
    const uint8_t f_batt3[64] = {0x01,0x80,0x11,0x50,0x49,0x01,0xDB,0xBD,0x06,0x02,0x00,0x07,0x00,
                                 0x06,0x83,0x00,0x32,0x10,0x00,0x00}; /* 4146 mV */
    const uint8_t f_event[64] = {0x01,0x80,0x0E,0x50,0x49,0x08,0xDC,0xAF,0x06,0x02,0x00,0x04,0x00,
                                 0x21,0x02,0x01,0x61}; /* unsolicited push, not an answer */
    uint8_t req[64], st = 0xAB;
    uint16_t mv = 0xFFFF;

    /* 1. Builder equals the captured request frames */
    octans_proto_build_razer_race(0x0Eu, 0x01u, (const uint8_t[]){0x02u, 0xE1u, 0x01u}, req);
    const uint8_t want_remote[10] = {0x01,0x80,0x07,0x50,0x41,0x0E,0x01,0x02,0xE1,0x01};
    ASSERT_TRUE(memcmp(req, want_remote, sizeof(want_remote)) == 0);
    octans_proto_build_razer_race(0x06u, 0x02u, (const uint8_t[]){0x01u, 0x00u, 0x31u}, req);
    const uint8_t want_batt[10] = {0x01,0x80,0x07,0x50,0x41,0x06,0x02,0x01,0x00,0x31};
    ASSERT_TRUE(memcmp(req, want_batt, sizeof(want_batt)) == 0);
    int zero_tail = 1;
    for (int i = 10; i < 64; ++i) if (req[i] != 0) zero_tail = 0;
    ASSERT_TRUE(zero_tail);

    /* 2. Parser: remote-mode ack, battery answer, sequence echo */
    ASSERT_EQ_INT(1, octans_proto_parse_razer_race(f_remote, 64, 0x0Eu, 0x01u, &st, &mv));
    ASSERT_EQ_INT(0x00, st);
    ASSERT_EQ_INT(1, octans_proto_parse_razer_race(f_batt2, 64, 0x06u, 0x02u, &st, &mv));
    ASSERT_EQ_INT(0x00, st);
    ASSERT_EQ_INT(4221, mv);
    /* sequence 7-bit wrap echo is exact: wrong seq / wrong group / stale event are rejected */
    ASSERT_EQ_INT(0, octans_proto_parse_razer_race(f_batt2, 64, 0x06u, 0x03u, &st, &mv));
    ASSERT_EQ_INT(0, octans_proto_parse_razer_race(f_batt2, 64, 0x0Eu, 0x02u, &st, &mv));
    ASSERT_EQ_INT(0, octans_proto_parse_razer_race(f_event, 64, 0x06u, 0x02u, &st, &mv));
    ASSERT_EQ_INT(0, octans_proto_parse_razer_race(f_remote, 12, 0x0Eu, 0x01u, &st, &mv));

    /* 3. Powered off (real capture): the dongle still answers every request, but with a
     * meaningless ~250 mV. Without the plausibility floor that would read as "0 %, charging". */
    const uint8_t f_off[64] = {0x01,0x80,0x11,0x50,0x49,0x01,0xC0,0x65,0xB2,0xA0,0x00,0x07,0x00,
                               0x06,0x82,0x00,0xF6,0x00,0x00,0x00};
    ASSERT_EQ_INT(1, octans_proto_parse_razer_race(f_off, 64, 0x06u, 0x02u, &st, &mv));
    ASSERT_EQ_INT(0x00, st);
    ASSERT_EQ_INT(246, mv);
    ASSERT_EQ_INT(0, octans_proto_razer_race_mv_ok(mv));
    ASSERT_EQ_INT(0, octans_proto_razer_race_mv_ok(261));
    ASSERT_EQ_INT(0, octans_proto_razer_race_mv_ok(2499));
    ASSERT_EQ_INT(0, octans_proto_razer_race_mv_ok(4501));
    ASSERT_EQ_INT(1, octans_proto_razer_race_mv_ok(2500));
    ASSERT_EQ_INT(1, octans_proto_razer_race_mv_ok(4131));

    /* 4. Busy / error status is reported as such so the runner drops that sample (the remaining
     * samples retry) and never displays it as 0% */
    uint8_t busy[64];
    memcpy(busy, f_batt2, sizeof(busy));
    busy[15] = 0x01; /* payload status */
    ASSERT_EQ_INT(1, octans_proto_parse_razer_race(busy, 64, 0x06u, 0x02u, &st, &mv));
    ASSERT_EQ_INT(0x01, st);

    /* 5. Several RACE frames in one Input report: skip the event, find the answer */
    uint8_t multi[34] = {0x01,0x80,0x12};
    memcpy(multi + 3, f_event + 3, 14);
    memcpy(multi + 17, f_batt3 + 3, 17);
    ASSERT_EQ_INT(1, octans_proto_parse_razer_race(multi, sizeof(multi), 0x06u, 0x03u, &st, &mv));
    ASSERT_EQ_INT(0x00, st);
    ASSERT_EQ_INT(4146, mv);

    /* 6. Transport that delivers the report without its Report ID */
    ASSERT_EQ_INT(1, octans_proto_parse_razer_race(f_batt2 + 1, 63, 0x06u, 0x02u, &st, &mv));
    ASSERT_EQ_INT(4221, mv);
    /* Garbage / short frame */
    const uint8_t junk[64] = {0x01,0x80,0x02};
    ASSERT_EQ_INT(0, octans_proto_parse_razer_race(junk, 64, 0x06u, 0x02u, &st, &mv));

    /* 7. Charging inference (real discharging capture: 4131..4134 mV, 3 mV spread) */
    const uint16_t dis[7] = {4131, 4131, 4134, 4134, 4131, 4131, 4131};
    const uint16_t chg[7] = {4002, 4031, 4045, 4018, 4059, 4022, 4040}; /* 41 mV while charging */
    const uint16_t top[7] = {4224, 4224, 4224, 4221, 4221, 4224, 4224}; /* real charging capture */
    const uint16_t wake[7] = {4119, 4131, 4128, 4131, 4131, 4131, 4131}; /* 1st poll after reconnect */
    ASSERT_EQ_INT(0, octans_proto_razer_race_charge_evidence(dis, 7));
    ASSERT_EQ_INT(1, octans_proto_razer_race_charge_evidence(chg, 7));
    ASSERT_EQ_INT(1, octans_proto_razer_race_charge_evidence(wake, 7));
    ASSERT_EQ_INT(2, octans_proto_razer_race_charge_evidence(top, 7));
    ASSERT_EQ_INT(2, octans_proto_razer_race_charge_evidence((const uint16_t[]){4185, 4186}, 2));
    ASSERT_EQ_INT(0, octans_proto_razer_race_charge_evidence(NULL, 0));

    /* 7b. Hysteresis: the wake-up spread needs two consecutive polls, top-of-charge is immediate */
    int ch = 0, ws = 0;
    ch = octans_proto_razer_race_charge_next(ch, &ws, 1);
    ASSERT_EQ_INT(0, ch); ASSERT_EQ_INT(1, ws);
    ch = octans_proto_razer_race_charge_next(ch, &ws, 0); /* single transient: forgotten */
    ASSERT_EQ_INT(0, ch); ASSERT_EQ_INT(0, ws);
    ch = octans_proto_razer_race_charge_next(ch, &ws, 1);
    ASSERT_EQ_INT(0, ch); ASSERT_EQ_INT(1, ws);
    ch = octans_proto_razer_race_charge_next(ch, &ws, 1);
    ASSERT_EQ_INT(1, ch); ASSERT_EQ_INT(0, ws);
    ch = octans_proto_razer_race_charge_next(ch, &ws, 1); /* while charging, weak does not flap out */
    ASSERT_EQ_INT(1, ch); ASSERT_EQ_INT(0, ws);
    ch = octans_proto_razer_race_charge_next(ch, &ws, 2);
    ASSERT_EQ_INT(1, ch); ASSERT_EQ_INT(0, ws);
    ch = octans_proto_razer_race_charge_next(ch, &ws, 0);
    ASSERT_EQ_INT(0, ch); ASSERT_EQ_INT(0, ws);
    ch = octans_proto_razer_race_charge_next(0, &ws, 2); /* unplugged-full battery straight to charge */
    ASSERT_EQ_INT(1, ch); ASSERT_EQ_INT(0, ws);

    /* 8. Discharging baseline wins over the charge lift; only a true 100 % reads as full
     * (measured: 4143 mV right after plugging a 97 % headset in must not say "Full") */
    ASSERT_EQ_INT(34, octans_proto_razer_race_baseline(34, 77, 1));
    ASSERT_EQ_INT(34, octans_proto_razer_race_baseline(34, 99, 1));
    ASSERT_EQ_INT(100, octans_proto_razer_race_baseline(34, 100, 1));
    ASSERT_EQ_INT(77, octans_proto_razer_race_baseline(-1, 77, 1));
    ASSERT_EQ_INT(99, octans_proto_razer_race_baseline(-1, 99, 1));
    ASSERT_EQ_INT(30, octans_proto_razer_race_baseline(34, 30, 0));
    ASSERT_EQ_INT(20, octans_proto_razer_race_baseline(34, 20, 1));

    /* 9. mV -> % (real capture 4128 mV) */
    ASSERT_EQ_INT(97, octans_mv_to_percent(4128, CURVE_AIROHA_BARRACUDA));
    ASSERT_EQ_INT(100, octans_mv_to_percent(4221, CURVE_AIROHA_BARRACUDA));
    ASSERT_EQ_INT(0, octans_mv_to_percent(3300, CURVE_AIROHA_BARRACUDA));

    /* 10. Interface matching: only the 64B vendor collection of 1532:0552 */
    octans_hid_info_t info;
    memset(&info, 0, sizeof(info));
    info.vid = 0x1532u; info.pid = 0x0552u; info.usage_page = 0xFF00u; info.interface_num = 3;
    info.input_len = 64u; info.output_len = 64u;
    wcscpy(info.product, L"Razer Barracuda X 2.4");
    int first = -1, hits = 0;
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (octans_proto_matches_iface(&g_protocols[i], &info)) {
            if (first < 0) first = (int)g_protocols[i].variant;
            ++hits;
        }
    }
    ASSERT_EQ_INT((int)VAR_RAZER_BARRACUDA_X_RACE, first);
    ASSERT_EQ_INT(1, hits);
    info.usage_page = 0x000Cu; /* consumer-control sibling on the same interface */
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (g_protocols[i].variant == VAR_RAZER_BARRACUDA_X_RACE) {
            ASSERT_EQ_INT(0, octans_proto_matches_iface(&g_protocols[i], &info));
        }
    }
    info.usage_page = 0xFF00u; info.is_system_exclusive = 1;
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (g_protocols[i].variant == VAR_RAZER_BARRACUDA_X_RACE) {
            ASSERT_EQ_INT(0, octans_proto_matches_iface(&g_protocols[i], &info));
        }
    }
    info.is_system_exclusive = 0; info.output_len = 32u; info.is_bluetooth = 1;
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (g_protocols[i].variant == VAR_RAZER_BARRACUDA_X_RACE) {
            ASSERT_EQ_INT(0, octans_proto_matches_iface(&g_protocols[i], &info));
        }
    }
    /* Other Razer headset PIDs keep their "PA" rows */
    info.is_bluetooth = 0; info.output_len = 64u; info.pid = 0x0536u;
    first = -1;
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (octans_proto_matches_iface(&g_protocols[i], &info)) { first = (int)g_protocols[i].variant; break; }
    }
    ASSERT_EQ_INT((int)VAR_RAZER_PA_HEADSET, first);
}

static void test_razer_barracuda_background_readings(void) {
    octans_hid_info_t info = {
        .vid = 0x1532u, .pid = 0x0552u, .usage_page = 0xFF00u, .interface_num = 3,
        .input_len = 64u, .output_len = 64u
    };
    const proto_entry_t *entry = NULL;
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (g_protocols[i].variant == VAR_RAZER_BARRACUDA_X_RACE) entry = &g_protocols[i];
    }
    ASSERT_TRUE(entry != NULL);
    if (!entry) return;
    wcscpy(info.product, L"Other Receiver");
    ASSERT_EQ_INT(0, octans_proto_matches_iface(entry, &info));
    ASSERT_EQ_INT(0, octans_proto_skip_generic_iface(&info));
    wcscpy(info.product, L"Razer Barracuda X 2.4");
    ASSERT_EQ_INT(1, octans_proto_matches_iface(entry, &info));
    info.usage = 1u;
    ASSERT_EQ_INT(0, octans_proto_matches_iface(entry, &info));
    info.usage = 0u;
    info.feature_len = 1u;
    ASSERT_EQ_INT(0, octans_proto_matches_iface(entry, &info));
    info.feature_len = 0u;
    info.pid = 0x0550u;
    ASSERT_EQ_INT(0, octans_proto_matches_iface(entry, &info));
    info.pid = 0x0552u;

    octans_proto_reading_t first, second;
    wcscpy(info.path, L"receiver-one");
    octans_proto_razer_race_reading(entry, &info, &first);
    wcscpy(info.path, L"receiver-two");
    octans_proto_razer_race_reading(entry, &info, &second);
    ASSERT_TRUE(strcmp(first.stable_id, second.stable_id) != 0);
    ASSERT_EQ_INT(0, octans_proto_query_iface(entry, &info, 0u, 0, &second));

    octans_razer_race_capture_t capture = {.samples = {4128}, .count = 1, .restored = 1};
    int first_base = -1, first_charge = 0, first_weak = 0;
    int second_base = -1, second_charge = 0, second_weak = 0;
    ASSERT_TRUE(octans_proto_razer_race_finish(&capture, &first_base, &first_charge, &first_weak, &first));
    ASSERT_EQ_INT(97, first.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_UNKNOWN, first.power_state);
    capture.samples[0] = 4221u;
    capture.samples[1] = 4224u;
    capture.count = 2u;
    ASSERT_TRUE(octans_proto_razer_race_finish(&capture, &second_base, &second_charge, &second_weak, &second));
    ASSERT_EQ_INT(OCTANS_PWR_FULL, second.power_state);
    ASSERT_EQ_INT(OCTANS_PWR_UNKNOWN, first.power_state);

    octans_proto_reading_t mouse;
    octans_reading_init(&mouse);
    mouse.valid = 1;
    mouse.kind = OCTANS_DEV_MOUSE;
    mouse.conn = OCTANS_CONN_DONGLE_24G;
    mouse.power_state = OCTANS_PWR_DISCHARGING;
    mouse.battery_percent = 54;
    mouse.vid = 0x046Du;
    wcscpy(mouse.name, L"Other Mouse");

    octans_merge_state_t merge;
    octans_merge_init(&merge);
    octans_merge_apply(&merge, &mouse, 1, 1000);
    octans_merge_apply_barracuda(&merge, &first, 2000);
    octans_merge_apply_barracuda(&merge, &second, 3000);
    octans_device_view_t views[3];
    ASSERT_EQ_INT(3, (int)octans_merge_export(&merge, views, 3));
    ASSERT_EQ_INT(54, views[0].battery_percent);
    ASSERT_EQ_INT(1000, (int)views[0].updated_ms);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, views[0].power_state);
    ASSERT_TRUE(views[1].battery_percent != views[2].battery_percent);

    capture.restored = 0;
    ASSERT_EQ_INT(0, octans_proto_razer_race_finish(&capture, &second_base, &second_charge, &second_weak, &second));
    octans_merge_apply_barracuda(&merge, &second, 4000);
    ASSERT_EQ_INT(2, (int)octans_merge_export(&merge, views, 3));
    ASSERT_EQ_INT(54, views[0].battery_percent);
    ASSERT_EQ_INT(97, views[1].battery_percent);

    octans_proto_reading_t full[OCTANS_MAX_DEVICES];
    for (size_t i = 0; i < OCTANS_MAX_DEVICES; ++i) {
        full[i] = mouse;
        full[i].vid = (uint16_t)(0x4000u + i);
    }
    octans_merge_init(&merge);
    octans_merge_apply(&merge, full, OCTANS_MAX_DEVICES, 1000);
    octans_merge_apply_barracuda(&merge, &first, 2000);
    ASSERT_EQ_INT(OCTANS_MAX_DEVICES, (int)octans_merge_export(&merge, NULL, 0));
    for (size_t i = 0; i < OCTANS_MAX_DEVICES; ++i) {
        ASSERT_EQ_INT(i + 0x4000u, merge.slots[i].view.vid);
    }
}

static void test_compx_and_atk(void) {
    /* Compx 17B battery reply */
    uint8_t cx[17] = {0x08, 0x04, 0,0,0,0, 88, 0x01, 0x0F, 0xD2, 0,0,0,0,0,0, 0};
    cx[16] = octans_crc_compx(cx);
    octans_proto_reading_t r;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_compx(cx, 17, &r));
    ASSERT_EQ_INT(88, r.battery_percent);
    ASSERT_EQ_INT(4050, r.voltage_mv);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    /* Corrupt checksum rejected */
    cx[16] ^= 0x01u;
    ASSERT_EQ_INT(0, octans_proto_parse_compx(cx, 17, &r));

    /* Compx link check */
    uint8_t link[17] = {0x08, 0x03, 0x00, 0,0,0, 0x01, 0};
    link[16] = octans_crc_compx(link);
    int online = 0;
    ASSERT_EQ_INT(1, octans_proto_parse_compx_link(link, 17, &online));
    ASSERT_EQ_INT(1, online);

    /* ATK Nordic 54L15 64B & nRF52840 17B */
    uint8_t atk64[64] = {0x08, 0x72, 0x02, 0x00, 0x01, 0x07, 0x01, 91};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_atk_54l15(atk64, 64, &r));
    ASSERT_EQ_INT(91, r.battery_percent);

    uint8_t atk17[17] = {0x08, 0x04, 0,0,0,0, 62, 1};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_atk_52840(atk17, 17, &r));
    ASSERT_EQ_INT(62, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
}

static void test_rog_corsair_steelseries_hyperx(void) {
    octans_proto_reading_t r;

    /* ROG Harpe II Ace 03 12 07 ... byte5=53 (0x35), byte8..9=0x0E 0xFD (3837), byte10=0 */
    uint8_t rog[16] = {0x03, 0x12, 0x07, 0, 0, 53, 0, 0, 0x0E, 0xFD, 0x00};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_rog(rog, 16, VAR_ROG_HARPE2, &r));
    ASSERT_EQ_INT(53, r.battery_percent);
    ASSERT_EQ_INT(3837, r.voltage_mv);

    /* ROG OMNI keyboard 02 12 01 ... byte6=85, byte9=1 */
    uint8_t rog_kb[16] = {0x02, 0x12, 0x01, 0, 0, 0, 85, 0, 0, 1};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_rog(rog_kb, 16, VAR_ROG_OMNI_RX, &r));
    ASSERT_EQ_INT(85, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    /* Corsair bragi: 01 01 02 00 e8 03 -> 1000 (100.0%) */
    const uint8_t bragi_ok[8] = {0x01, 0x01, 0x02, 0x00, 0xE8, 0x03};
    uint16_t raw = 0;
    ASSERT_EQ_INT(1, octans_proto_parse_corsair_bragi(bragi_ok, 8, &raw));
    ASSERT_EQ_INT(100, octans_round_div(raw, 10u));

    const uint8_t bragi_err[8] = {0x01, 0x01, 0x02, 0x05, 0x00, 0x00};
    ASSERT_EQ_INT(0, octans_proto_parse_corsair_bragi(bragi_err, 8, &raw));

    /* SteelSeries Rival 3 & Aerox */
    const uint8_t rival[4] = {0xAA, 72, 0x00, 0x01};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_steelseries(rival, 4, VAR_SS_RIVAL3, &r));
    ASSERT_EQ_INT(72, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    const uint8_t aerox[4] = {0xD2, (uint8_t)(0x80u | 15u), 0, 0}; /* charging + (15-1)*5 = 70% */
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_steelseries(aerox, 4, VAR_SS_AEROX, &r));
    ASSERT_EQ_INT(70, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    /* HyperX Gen1, Gen2, Gen3 Haste 2, Cloud III S, Alpha 2 */
    const uint8_t hx1[8] = {0x06, 0xFF, 0xBB, 0x02, 0x00, 0x00, 0x0F, 65};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_hyperx(hx1, 8, VAR_HX_GEN1, &r));
    ASSERT_EQ_INT(65, r.battery_percent);

    const uint8_t hx2[5] = {0x66, 0x89, 0x0E, 0xD7, 0x30};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_hyperx(hx2, 5, VAR_HX_GEN2, &r));
    ASSERT_EQ_INT(0x30, r.battery_percent);

    const uint8_t hx3[8] = {0x51, 0x02, 82, 0x01, 0, 0, 0x58, 0x0F};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_hyperx(hx3, 8, VAR_HX_GEN3_HASTE2, &r));
    ASSERT_EQ_INT(82, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    const uint8_t hx_c3s[7] = {0x0C, 0, 0, 0, 0, 0x06, 77};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_hyperx(hx_c3s, 7, VAR_HX_CLOUD3S, &r));
    ASSERT_EQ_INT(77, r.battery_percent);

    const uint8_t hx_a2[7] = {0x51, 0x02, 44, 0, 0, 0, 0x80};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_hyperx(hx_a2, 7, VAR_HX_ALPHA2, &r));
    ASSERT_EQ_INT(44, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
}

static void test_rapoo_ajazz_eweadn_jieli(void) {
    octans_proto_reading_t r;

    /* Rapoo report 7 & V700DIY 0xBD */
    const uint8_t rp7[8] = {0x00, 0, 0, 0, 0, 0, 1, 86};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_rapoo(rp7, 8, VAR_RAPOO_MOUSE_R7, &r));
    ASSERT_EQ_INT(86, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);

    const uint8_t rpbd[9] = {0xBD, 0x01, 0x00, 0x07, 0x00, 0x46, 0x00, 0x02, 0x54};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_rapoo(rpbd, 9, VAR_RAPOO_KB_BD, &r));
    ASSERT_EQ_INT(0x54, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    /* AJAZZ 0x10 with valid checksum[4..30] */
    uint8_t aj[32] = {0x10, 0x00, 0x01, 0x0B};
    aj[13] = 0x4B; /* 75% */
    aj[14] = 0x00; /* charging */
    aj[31] = octans_crc_sum_range(aj, 4u, 30u);
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_ajazz_0x10(aj, 32, &r));
    ASSERT_EQ_INT(75, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    /* EWEADN 0x30 ("M156", 0x46 = 70%) and sleeping (30 02) */
    const uint8_t ew_ok[15] = {0x30, 0x00, 0x01, 0x0B, 'M','1','5','6', 0,0,0,0, 0x00, 0x46, 0x01};
    char dev_id[8] = {0};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_eweadn(ew_ok, 15, &r, dev_id));
    ASSERT_EQ_INT(70, r.battery_percent);
    ASSERT_EQ_INT(0, strcmp(dev_id, "M156"));

    const uint8_t ew_sleep[4] = {0x30, 0x02, 0x00, 0x00};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_eweadn(ew_sleep, 4, &r, NULL));
    ASSERT_EQ_INT(1, r.asleep);

    /* Jieli JL_RCSP TLV 0x01 with valid CRC16-CCITT-FALSE */
    uint8_t jl[16] = {0x00, 0xFE, 0x07, 0x11, 0x00, 0x03, 0x00, 0x00, 0x03, 0x00, 0x01, 0x01, 83};
    uint16_t jcrc = octans_crc16_ccitt_false(jl + 1, 12u);
    jl[13] = (uint8_t)(jcrc >> 8);
    jl[14] = (uint8_t)(jcrc & 0xFFu);
    uint8_t jpct = 0;
    ASSERT_EQ_INT(1, octans_proto_parse_jieli_tlv(jl, 15, 0x07u, &jpct));
    ASSERT_EQ_INT(83, jpct);
    ASSERT_EQ_INT(0, octans_proto_parse_jieli_tlv(jl, 15, 0x08u, &jpct));
}

static void test_keyboards_and_independent(void) {
    octans_proto_reading_t r;

    /* ATK / VGN EVision 0x1A (wire format: [04][seqLE16][1A][00][00][00][00][bat][state]) */
    uint8_t atk_ev[64] = {0x04, 0x01, 0x00, 0x1A, 0x00, 0x00, 0x00, 0x00, 69, 0x01};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_keyboard(atk_ev, 64, VAR_KB_ATK_EVISION, 0x0001u, &r));
    ASSERT_EQ_INT(69, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    /* Keychron B4 06 */
    uint8_t kc[24] = {0xB4, 0x06};
    kc[20] = 94;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_keyboard(kc, 24, VAR_KB_KEYCHRON, 0u, &r));
    ASSERT_EQ_INT(94, r.battery_percent);

    /* VIA raw HID: 08 00 07 4C -> 76% */
    const uint8_t via[32] = {0x08, 0x00, 0x07, 0x4C};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_keyboard(via, 32, VAR_KB_VIA_RAW, 0u, &r));
    ASSERT_EQ_INT(76, r.battery_percent);

    /* VAXEE byte5 * 5 */
    const uint8_t vaxee[8] = {0x0E, 0xA5, 0x0B, 0x01, 0x01, 15};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_indep(vaxee, 8, VAR_INDEP_VAXEE, &r));
    ASSERT_EQ_INT(75, r.battery_percent);

    /* NZXT Lift Elite */
    uint8_t nzxt[24] = {0x4E, 0x02, 0x97};
    nzxt[8] = 0x14; nzxt[9] = 0x0F; /* 3860 mV */
    nzxt[17] = 61; nzxt[18] = 0;
    nzxt[22] = 0x01;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_indep(nzxt, 24, VAR_INDEP_NZXT, &r));
    ASSERT_EQ_INT(61, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    /* Alienware Pro */
    const uint8_t aw[4] = {0x0E, 0xA1, 48, 0x04};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_indep(aw, 4, VAR_INDEP_ALIENWARE, &r));
    ASSERT_EQ_INT(48, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    /* MCHOSE M7 Ultra inverted payload: 53 52 31 00 02 05 07 00 09 64 00 64 */
    const uint8_t m7_plain[12] = {0x53, 0x52, 0x31, 0x00, 0x02, 0x05, 0x07, 0x00, 0x09, 0x64, 0x00, 0x64};
    uint8_t m7_wire[20];
    m7_wire[0] = 0x11u;
    m7_wire[1] = (uint8_t)(0x06u ^ 0xFFu);
    for (int i = 0; i < 12; ++i) m7_wire[2 + i] = (uint8_t)(m7_plain[i] ^ 0xFFu);
    for (int i = 14; i < 20; ++i) m7_wire[i] = 0xFFu;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_mchose_m7(m7_wire, 20, 0x06u, &r));
    ASSERT_EQ_INT(100, r.battery_percent);

    /* MCHOSE G7: AA 30 a5 0b 0a 01 01 01 2e 00 */
    const uint8_t g7[12] = {0xAA, 0x30, 0xA5, 0x0B, 0x0A, 0x01, 0x01, 0x01, 0x2E, 0x00};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_indep(g7, 12, VAR_INDEP_MCHOSE_G7, &r));
    ASSERT_EQ_INT(46, r.battery_percent);

    /* 8BitDo & Steam Controller 2025 */
    uint8_t bitdo[16] = {0x01};
    bitdo[14] = (uint8_t)(0x80u | 55u);
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_indep(bitdo, 16, VAR_INDEP_8BITDO, &r));
    ASSERT_EQ_INT(55, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    const uint8_t steam[4] = {0x43, 0x02, 79, 0};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_indep(steam, 4, VAR_INDEP_STEAM_2025, &r));
    ASSERT_EQ_INT(79, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    /* Semico AA55 (1A2C:7FFF / 8FFF) */
    uint8_t sem_req[65];
    octans_proto_build_semico_aa55(0x0Eu, 1, sem_req, sizeof(sem_req));
    ASSERT_EQ_INT(0x00, sem_req[0]);
    ASSERT_EQ_INT(0xAA, sem_req[1]);
    ASSERT_EQ_INT(0x55, sem_req[2]);
    ASSERT_EQ_INT(0xCC, sem_req[3]);
    ASSERT_EQ_INT(0x33, sem_req[4]);
    ASSERT_EQ_INT(0x0E, sem_req[5]);

    const uint8_t sem_chg[8] = {0xAA, 0x55, 0xCC, 0x33, 0x0E, 0x61, 0x01, 0x01}; /* 97% charging */
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_semico_aa55(sem_chg, 8, &r));
    ASSERT_EQ_INT(0x61, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    const uint8_t sem_bad_pct[8] = {0xAA, 0x55, 0xCC, 0x33, 0x0E, 101u, 0x01, 0x00};
    ASSERT_EQ_INT(0, octans_proto_parse_semico_aa55(sem_bad_pct, 8, &r));

    const uint8_t sem_dis[9] = {0x00, 0xAA, 0x55, 0xCC, 0x33, 0x0E, 0x50, 0x02, 0x00}; /* 80% discharging w/ rid */
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_semico_aa55(sem_dis, 9, &r));
    ASSERT_EQ_INT(0x50, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);

    const uint8_t sem_full[8] = {0xAA, 0x55, 0xCC, 0x33, 0x0E, 0x64, 0x03, 0x00}; /* 100% full */
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_semico_aa55(sem_full, 8, &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);

    const uint8_t sem_off[8] = {0xAA, 0x55, 0xCC, 0x33, 0x0E, 0x00, 0x00, 0x00}; /* offline */
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_semico_aa55(sem_off, 8, &r));
    ASSERT_EQ_INT(1, r.offline);

    /* ThundeRobot ML7 (Shinetek AA55CC33 mouse, 1A2C:8FFF dongle) */
    uint8_t ml7_req[65];
    octans_proto_build_shinetek_ml7(0xBCu, ml7_req);
    ASSERT_EQ_INT(0x00, ml7_req[0]);
    ASSERT_EQ_INT(0x2B, ml7_req[1]);
    ASSERT_EQ_INT(0xAA, ml7_req[2]);
    ASSERT_EQ_INT(0x55, ml7_req[3]);
    ASSERT_EQ_INT(0xCC, ml7_req[4]);
    ASSERT_EQ_INT(0x33, ml7_req[5]);
    ASSERT_EQ_INT(0x03, ml7_req[6]);
    ASSERT_EQ_INT(0xBC, ml7_req[7]);

    octans_proto_build_shinetek_ml7(0x04, ml7_req);
    ASSERT_EQ_INT(4,ml7_req[7]);
    const uint8_t ml7_retry[65] = {0,0xAA,0x55,0xCC,0x33,0xFD,81,1};
    ASSERT_EQ_INT(0,octans_proto_parse_semico_aa55(ml7_retry,65,&r));
    ASSERT_EQ_INT(1,octans_proto_parse_shinetek_ml7(ml7_retry,65,&r));
    ASSERT_EQ_INT(81,r.battery_percent);
    const uint8_t ml7_dis[8] = {0x00, 0xAA, 0x55, 0xCC, 0x33, 0xFD, 0x22, 0x01}; /* 34% discharging */
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_shinetek_ml7(ml7_dis, sizeof(ml7_dis), &r));
    ASSERT_EQ_INT(34, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);

    const uint8_t ml7_chg[8] = {0x00, 0xAA, 0x55, 0xCC, 0x33, 0xFD, 0x2B, 0x01}; /* 43%, byte7 still 0x01 */
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_shinetek_ml7(ml7_chg, sizeof(ml7_chg), &r));
    ASSERT_EQ_INT(43, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);

    const uint8_t ml7_kbd[8] = {0x00, 0xAA, 0x55, 0xCC, 0x33, 0x0E, 0x50, 0x01}; /* keyboard 0x0E must NOT match */
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_shinetek_ml7(ml7_kbd, sizeof(ml7_kbd), &r));

    const uint8_t ml7_bad[8] = {0x00, 0xAA, 0x55, 0xCC, 0x33, 0xFD, 101u, 0x01}; /* pct > 100 */
    ASSERT_EQ_INT(0, octans_proto_parse_shinetek_ml7(ml7_bad, sizeof(ml7_bad), &r));

    /* Razer PA Headset (BlackShark V2 Pro 2023 / Barracuda Pro) & BSV2 2020 */
    uint8_t rz_pa_req[64];
    octans_proto_build_razer_pa(0x21u, 0x03u, rz_pa_req);
    ASSERT_EQ_INT('P', rz_pa_req[5]);
    ASSERT_EQ_INT('A', rz_pa_req[6]);
    uint8_t rz_pa_resp[20] = {0x02};
    rz_pa_resp[12] = 0x21u; rz_pa_resp[13] = 0x01u; rz_pa_resp[14] = 0x01u; rz_pa_resp[15] = 84u;
    uint8_t pa_val = 0;
    ASSERT_EQ_INT(1, octans_proto_parse_razer_pa(rz_pa_resp, 20, 0x21u, &pa_val));
    ASSERT_EQ_INT(84, pa_val);

    uint8_t bsv2[64] = {0xFF, 0x0F, 0x05, 0xFE, 0x12, 0x04, 0x1F, 0x08, 0x05, 0, 0, 0x09, 0x10, 0x80, 0x50};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_razer_bsv2_2020(bsv2, 64, &r));
    ASSERT_EQ_INT(80, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    /* HyperX Cloud Alpha Wireless */
    const uint8_t hxw_lvl[4] = {0x21, 0xBB, 0x0B, 82};
    const uint8_t hxw_chg[4] = {0x21, 0xBB, 0x0C, 1};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_hyperx(hxw_lvl, 4, VAR_HX_ALPHA_WIRELESS, &r));
    ASSERT_EQ_INT(82, r.battery_percent);
    ASSERT_EQ_INT(1, octans_proto_parse_hyperx(hxw_chg, 4, VAR_HX_ALPHA_WIRELESS, &r));
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    /* Astro A50 Gen5 & MCHOSE V9 Pro */
    const uint8_t astro[9] = {0x02, 0x0C, 0x06, 0x00, 0x06, 0x00, 73, 73, 1};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_indep(astro, 9, VAR_INDEP_LOGI_ASTRO, &r));
    ASSERT_EQ_INT(73, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    const uint8_t mv9[4] = {0x55, 0x65, 60, 0x03};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_indep(mv9, 4, VAR_INDEP_MCHOSE_V9, &r));
    ASSERT_EQ_INT(60, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    /* XInput level mapping */
    int xpct = -1, xwired = 0;
    ASSERT_EQ_INT(0, octans_xinput_map_battery(0x00, 0x03, &xpct, &xwired));
    ASSERT_EQ_INT(1, octans_xinput_map_battery(0x03, 0x02, &xpct, &xwired));
    ASSERT_EQ_INT(60, xpct);
    ASSERT_EQ_INT(1, octans_xinput_map_battery(0x02, 0x01, &xpct, &xwired));
    ASSERT_EQ_INT(25, xpct);
    ASSERT_EQ_INT(75, octans_pad_level(1, 800, 600, 0));
    ASSERT_EQ_INT(67, octans_pad_level(3, 3, 2, 1));
    ASSERT_EQ_INT(-1, octans_pad_level(0, 800, 500, 1));
    ASSERT_EQ_INT(-1, octans_pad_level(1, 1000, 1000, 0));
    ASSERT_EQ_INT(-1, octans_pad_level(1, 0, 0, 0));
    ASSERT_EQ_INT(-1, octans_pad_level(3, 20, 21, 0));
    ASSERT_EQ_INT(-1, octans_pad_level(1, 200, -1, 1));
    ASSERT_EQ_INT(100, octans_pad_level(2, 2000000000, 2000000000, 0));
}

static void test_merge_json_and_abi(void) {
    octans_merge_state_t m;
    octans_merge_init(&m);

    /* Wired + 2.4G same unitid should merge with wired/charging taking precedence */
    octans_proto_reading_t batch[2];
    octans_reading_init(&batch[0]);
    batch[0].valid = 1;
    strcpy(batch[0].stable_id, "hidpp:11223344");
    wcscpy(batch[0].brand, L"Logitech");
    wcscpy(batch[0].name, L"GPW4");
    batch[0].vid = 0x046D;
    batch[0].pid = 0xC54D;
    batch[0].kind = OCTANS_DEV_MOUSE;
    batch[0].conn = OCTANS_CONN_DONGLE_24G;
    batch[0].power_state = OCTANS_PWR_DISCHARGING;
    batch[0].battery_percent = 18;

    octans_reading_init(&batch[1]);
    batch[1].valid = 1;
    strcpy(batch[1].stable_id, "hidpp:11223344");
    wcscpy(batch[1].brand, L"Logitech");
    wcscpy(batch[1].name, L"GPW4");
    batch[1].vid = 0x046D;
    batch[1].pid = 0x4099;
    batch[1].kind = OCTANS_DEV_MOUSE;
    batch[1].conn = OCTANS_CONN_WIRED;
    batch[1].power_state = OCTANS_PWR_CHARGING;
    batch[1].battery_percent = 19;

    octans_merge_apply(&m, batch, 2, 1000ULL);
    octans_device_view_t views[4];
    size_t n = octans_merge_export(&m, views, 4);
    ASSERT_EQ_INT(1, n);
    ASSERT_EQ_INT(19, views[0].battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, views[0].power_state);
    ASSERT_EQ_INT(0, views[0].is_low_battery);

    /* Low-battery red threshold is <= 10% (11% = normal/mid, 10% = low) */
    batch[1].battery_percent = 11;
    octans_merge_apply(&m, &batch[1], 1, 1500ULL);
    n = octans_merge_export(&m, views, 4);
    ASSERT_EQ_INT(0, views[0].is_low_battery);
    batch[1].battery_percent = 10;
    octans_merge_apply(&m, &batch[1], 1, 2000ULL);
    n = octans_merge_export(&m, views, 4);
    ASSERT_EQ_INT(1, views[0].is_low_battery);
    batch[1].battery_percent = 19;
    octans_merge_apply(&m, &batch[1], 1, 2500ULL);
    n = octans_merge_export(&m, views, 4);
    ASSERT_EQ_INT(0, views[0].is_low_battery);

    /* Sleep retention preserves last battery % within 300s */
    octans_proto_reading_t sleep_r;
    octans_reading_init(&sleep_r);
    sleep_r.asleep = 1;
    strcpy(sleep_r.stable_id, "hidpp:11223344");
    sleep_r.vid = 0x046D;
    sleep_r.pid = 0xC54D;
    octans_merge_apply(&m, &sleep_r, 1, 60000ULL);
    n = octans_merge_export(&m, views, 4);
    ASSERT_EQ_INT(1, n);
    ASSERT_EQ_INT(OCTANS_PWR_SLEEPING, views[0].power_state);
    ASSERT_EQ_INT(19, views[0].battery_percent);

    /* Pre-registered / persisted alias applies automatically when slot appears */
    octans_merge_state_t m_alias;
    octans_merge_init(&m_alias);
    ASSERT_EQ_INT(0, octans_merge_set_alias(&m_alias, "hidpp:aabbccdd", L"My GPW4"));
    octans_proto_reading_t r_al;
    octans_reading_init(&r_al);
    r_al.valid = 1;
    strcpy(r_al.stable_id, "hidpp:aabbccdd");
    wcscpy(r_al.name, L"PRO X 2 DEX");
    r_al.kind = OCTANS_DEV_MOUSE;
    r_al.conn = OCTANS_CONN_DONGLE_24G;
    r_al.power_state = OCTANS_PWR_DISCHARGING;
    r_al.battery_percent = 77;
    octans_merge_apply(&m_alias, &r_al, 1, 2000ULL);
    n = octans_merge_export(&m_alias, views, 4);
    ASSERT_EQ_INT(1, n);
    ASSERT_EQ_INT(0, wcscmp(views[0].name, L"My GPW4"));

    /* JSON formatting & ABI sanity */
    octans_engine_t *eng = octans_engine_create(NULL);
    ASSERT_TRUE(eng != NULL);
    char jbuf[1024];
    int jlen = octans_engine_format_json(eng, jbuf, sizeof(jbuf));
    ASSERT_TRUE(jlen > 0);
    ASSERT_TRUE(strstr(jbuf, "\"api_version\":3") != NULL);
    octans_backend_ops_t ops;
    memset(&ops, 0, sizeof(ops));
    octans_engine_bind_ui(eng, &ops);
    ASSERT_TRUE(ops.request_refresh != NULL);
    ASSERT_TRUE(ops.request_quit != NULL);
    octans_engine_destroy(eng);

    ASSERT_EQ_INT(3, OCTANS_UI_API_VERSION);
    ASSERT_TRUE(sizeof(octans_device_view_t) > 100);
}

static void test_independent_polling(void) {
    octans_merge_state_t m;
    octans_merge_init(&m);
    octans_proto_reading_t a[2];
    for (int i = 0; i < 2; ++i) {
        octans_reading_init(&a[i]);
        a[i].valid = 1;
        a[i].vid = 0x046D;
        a[i].pid = 0xC548;
        a[i].kind = i ? OCTANS_DEV_KEYBOARD : OCTANS_DEV_MOUSE;
        a[i].conn = OCTANS_CONN_DONGLE_24G;
        a[i].power_state = OCTANS_PWR_DISCHARGING;
        a[i].battery_percent = 70;
        a[i].drop_when_missing = 1;
        a[i].poll_channel = (uint16_t)(1 + i);
        strcpy(a[i].poll_group, "shared");
        strcpy(a[i].stable_id, i ? "hidpp:87654321" : "hidpp:12345678");
        wcscpy(a[i].name, i ? L"keyboard" : L"mouse");
    }
    octans_merge_apply(&m, a, 2, 1000);
    ASSERT_TRUE(m.slots[1].in_use);
    m.slots[0].poll_deferred = 1;
    ASSERT_TRUE(octans_merge_deferred(&m, "shared", 1));
    ASSERT_TRUE(!octans_merge_deferred(&m, "shared", 2));
    ASSERT_TRUE(!octans_merge_deferred(&m, "other", 1));
    a[1].battery_percent = 60;
    octans_merge_apply(&m, a + 1, 1, 16000);
    ASSERT_TRUE(m.slots[0].in_use);
    ASSERT_EQ_INT(1000, (int)m.slots[0].last_seen_ms);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, m.slots[0].view.power_state);
    ASSERT_EQ_INT(60, m.slots[1].view.battery_percent);
    a[0].battery_percent = 55;
    octans_merge_apply(&m, a, 2, 31000);
    ASSERT_EQ_INT(70, m.slots[0].view.battery_percent);
    m.slots[0].poll_deferred = 0;
    octans_merge_apply(&m, a, 2, 61000);
    ASSERT_EQ_INT(55, m.slots[0].view.battery_percent);
    ASSERT_EQ_INT(61000, (int)m.slots[0].last_seen_ms);
    octans_merge_apply(&m, a + 1, 1, 121000);
    ASSERT_TRUE(!m.slots[0].in_use);
}

/* #61: the 05AC:024F 33-byte 0xFF60:0x0061 receiver answers only an Output write, and each
 * write wakes the keyboard MCU, so a background tick must re-emit the cached sample. */
static void test_write_wake_receiver_quiet(void) {
    octans_hid_info_t info;
    memset(&info, 0, sizeof(info));
    info.vid = 0x05ACu;
    info.pid = 0x024Fu;
    info.usage_page = 0xFF60u;
    info.usage = 0x0061u;
    info.interface_num = 3;
    info.input_len = 33u;
    info.output_len = 33u;
    wcsncpy(info.product, L"2.4G Wireless Receiver", 63);
    ASSERT_EQ_INT(1, octans_proto_is_write_wake_receiver(&info));
    info.interface_num = 2;
    ASSERT_TRUE(!octans_proto_is_write_wake_receiver(&info));
    info.interface_num = 3;
    info.manufacturer[0] = L'X';
    ASSERT_TRUE(!octans_proto_is_write_wake_receiver(&info));
    info.manufacturer[0] = 0;
    info.is_system_exclusive = 1;
    ASSERT_TRUE(!octans_proto_is_write_wake_receiver(&info));
    info.is_system_exclusive = 0;
    /* A real 65-byte VIA/QMK collection, a Feature channel or another usage is not it. */
    info.output_len = 65u;
    info.input_len = 65u;
    ASSERT_EQ_INT(0, octans_proto_is_write_wake_receiver(&info));
    info.output_len = 33u;
    info.input_len = 33u;
    info.feature_len = 32u;
    ASSERT_EQ_INT(0, octans_proto_is_write_wake_receiver(&info));
    info.feature_len = 0u;
    info.usage = 0x0062u;
    ASSERT_EQ_INT(0, octans_proto_is_write_wake_receiver(&info));
    info.usage = 0x0061u;
    info.pid = 0x024Eu;
    ASSERT_EQ_INT(0, octans_proto_is_write_wake_receiver(&info));
    info.pid = 0x024Fu;
    info.is_bluetooth = 1;
    ASSERT_EQ_INT(0, octans_proto_is_write_wake_receiver(&info));
    info.is_bluetooth = 0;
    ASSERT_EQ_INT(0, octans_proto_is_write_wake_receiver(NULL));

    octans_merge_state_t m;
    octans_merge_init(&m);
    octans_proto_reading_t live;
    octans_reading_init(&live);
    live.valid = 1;
    live.vid = 0x05ACu;
    live.pid = 0x024Fu;
    live.kind = OCTANS_DEV_KEYBOARD;
    live.conn = OCTANS_CONN_DONGLE_24G;
    live.power_state = OCTANS_PWR_DISCHARGING;
    live.battery_percent = 87;
    strcpy(live.poll_group, "dev:05ac:wireless");
    wcscpy(live.name, L"2.4G Wireless Receiver");
    wcscpy(live.brand, L"COLORFUL");
    octans_merge_apply(&m, &live, 1, 1000ULL);

    ASSERT_TRUE(octans_merge_hold_keyboard(&m, "dev:05ac:wireless"));
    octans_merge_apply(&m, NULL, 0, 900000ULL);
    ASSERT_TRUE(m.slots[0].view.cached_reading);
    ASSERT_TRUE(m.slots[0].in_use);
    ASSERT_TRUE(!m.slots[1].in_use);
    ASSERT_EQ_INT(87, (int)m.slots[0].view.battery_percent);
    ASSERT_EQ_INT(1000, (int)m.slots[0].view.updated_ms);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, m.slots[0].view.power_state);

    ASSERT_EQ_INT(1000, (int)m.slots[0].last_valid_ms);
    /* Unknown groups stay pollable so the first reading is still a real query. */
    ASSERT_EQ_INT(0, octans_merge_hold_keyboard(&m, "dev:05ac:other"));
}

/* #239: a second receiver must not inherit activity or stale handle state. */
static void test_keyboard_activity_window(void) {
    octans_hid_info_t h[] = {
        {.vid=0x05AC,.pid=0x024F,.usage_page=0xFF60,.usage=0x61,.input_len=33,.output_len=33,
         .interface_num=3,.product=L"2.4G Wireless Receiver",.group_key="rx"},
        {.vid=0x05AC,.pid=0x024F,.usage_page=1,.usage=6,.path=L"keyboard",.group_key="rx"},
        {.vid=0x05AC,.pid=0x024F,.usage_page=0xFF59,.usage=0x61,.input_len=65,.output_len=65,
         .interface_num=4,.group_key="rx"}
    };
    octans_kbd_activity_sync(h, 2, NULL);
    ASSERT_TRUE(!octans_kbd_activity_quiet("rx", 5000));
    octans_kbd_activity_sync(h, 3, NULL);
    ASSERT_TRUE(octans_kbd_activity_quiet("rx", 5000));
    octans_kbd_activity_note(octans_hotplug_path_key(L"another"), 5000);
    ASSERT_TRUE(octans_kbd_activity_quiet("rx", 5000));
    octans_kbd_activity_note(octans_hotplug_path_key(L"KEYBOARD"), 5000);
    octans_kbd_activity_sync(h, 3, NULL);
    ASSERT_TRUE(!octans_kbd_activity_quiet("rx", 34999));
    ASSERT_TRUE(octans_kbd_activity_quiet("rx", 35000));
    uint8_t added[3] = {1};
    octans_kbd_activity_sync(h, 3, added);
    ASSERT_TRUE(octans_kbd_activity_quiet("rx", 5100));
    octans_kbd_activity_sync(NULL, 0, NULL);
    ASSERT_TRUE(!octans_kbd_activity_quiet("rx", 6000));
}

static void test_poll_interval_config(void) {
    ASSERT_EQ_INT((int)OCTANS_MIN_POLL_INTERVAL_MS, (int)octans_normalize_poll_interval_ms(0u));
    ASSERT_EQ_INT((int)OCTANS_MIN_POLL_INTERVAL_MS, (int)octans_normalize_poll_interval_ms(1000u));
    ASSERT_EQ_INT(30000, (int)octans_normalize_poll_interval_ms(30000u));
    ASSERT_EQ_INT((int)OCTANS_MAX_POLL_INTERVAL_MS,
                  (int)octans_normalize_poll_interval_ms(OCTANS_MAX_POLL_INTERVAL_MS + 1u));
    ASSERT_EQ_INT(OCTANS_ERR_INVALID_ARG, octans_engine_set_poll_interval_ms(NULL, 30000u));

    octans_engine_t *eng = octans_engine_create(NULL);
    ASSERT_TRUE(eng != NULL);
    ASSERT_EQ_INT(OCTANS_OK, octans_engine_set_poll_interval_ms(eng, 60000u));
    octans_engine_destroy(eng);

    octans_poll_schedule_t sched;
    octans_poll_schedule_init(&sched, 1000u, 15000u);
    ASSERT_EQ_INT(16000, (int)sched.next_poll_ms);
    ASSERT_EQ_INT(15000, (int)sched.interval_ms);
    ASSERT_EQ_INT(5000, (int)octans_poll_schedule_wait_ms(&sched, 11000u));
    ASSERT_EQ_INT(0, octans_poll_schedule_set_interval(&sched, 12000u, 15000u));
    ASSERT_EQ_INT(16000, (int)sched.next_poll_ms);
    ASSERT_EQ_INT(1, octans_poll_schedule_set_interval(&sched, 12000u, 30000u));
    ASSERT_EQ_INT(42000, (int)sched.next_poll_ms);
    ASSERT_EQ_INT(30000, (int)octans_poll_schedule_wait_ms(&sched, 12000u));
    ASSERT_EQ_INT(1, octans_poll_schedule_set_interval(&sched, 12000u, 1000u));
    ASSERT_EQ_INT(OCTANS_MIN_POLL_INTERVAL_MS, (int)sched.interval_ms);
    ASSERT_EQ_INT(12000 + OCTANS_MIN_POLL_INTERVAL_MS, (int)sched.next_poll_ms);
    octans_poll_schedule_mark_polled(&sched, 45000u);
    ASSERT_EQ_INT(45000 + OCTANS_MIN_POLL_INTERVAL_MS, (int)sched.next_poll_ms);
    ASSERT_EQ_INT(0, (int)octans_poll_schedule_wait_ms(&sched, 60000u));
}

static void test_user_rules_and_broad(void) {
    const wchar_t *ini =
        L"; Sample rules\r\n"
        L"[MCHOSE_Custom]\r\n"
        L"name = My MCHOSE Headset\r\n"
        L"kind = headset\r\n"
        L"vid = 291D\r\n"
        L"pid = *\r\n"
        L"usage_page = FF00\r\n"
        L"proto = mchose_v9\r\n\r\n"
        L"[TataCifang_KB]\r\n"
        L"name = Tata KB\r\n"
        L"kind = keyboard\r\n"
        L"vid = 1234\r\n"
        L"pid = 5678\r\n"
        L"usage_page = FF01\r\n"
        L"usage = 0002\r\n"
        L"tx = output\r\n"
        L"req_hex = 08 04\r\n"
        L"req_len = 17\r\n"
        L"checksum = compx_55\r\n"
        L"resp_head = 08 04\r\n"
        L"batt_offset = 6\r\n"
        L"batt_mode = percent\r\n"
        L"chg_offset = 7\r\n"
        L"chg_mask = 01\r\n\r\n"
        L"[MvStepRule]\r\n"
        L"vid = ABCD\r\n"
        L"pid = 0001\r\n"
        L"tx = feature\r\n"
        L"req_hex = AA 55\r\n"
        L"req_len = 8\r\n"
        L"checksum = xor_all\r\n"
        L"batt_offset = 2\r\n"
        L"batt_mode = mv_be\r\n"
        L"chg_offset = 4\r\n"
        L"chg_eq = 02\r\n";

    octans_user_rule_t rules[8];
    size_t rc = octans_user_rules_parse_text(ini, rules, 8);
    ASSERT_EQ_INT(3, rc);

    /* Template rule + wildcard PID match */
    ASSERT_EQ_INT(VAR_INDEP_MCHOSE_V9, rules[0].template_variant);
    ASSERT_EQ_INT(0x291D, rules[0].vid);
    ASSERT_EQ_INT(0xFFFF, rules[0].pid);
    octans_hid_info_t hinf;
    memset(&hinf, 0, sizeof(hinf));
    hinf.vid = 0x291Du;
    hinf.pid = 0x9999u;
    hinf.usage_page = 0xFF00u;
    ASSERT_EQ_INT(1, octans_user_rule_matches_iface(&rules[0], &hinf));

    /* Custom byte rule + compx_55 checksum builder + reply parser */
    uint8_t req[32];
    size_t rlen = 0;
    ASSERT_EQ_INT(1, octans_user_rule_build_req(&rules[1], 17u, req, sizeof(req), &rlen));
    ASSERT_EQ_INT(17, rlen);
    ASSERT_EQ_INT(0x08, req[0]);
    ASSERT_EQ_INT(0x04, req[1]);
    ASSERT_EQ_INT(0x49, req[16]);

    uint8_t rep1[17] = {0x08, 0x04, 0, 0, 0, 0, 82, 0x01};
    octans_proto_reading_t out;
    octans_reading_init(&out);
    ASSERT_EQ_INT(1, octans_user_rule_parse_reply(&rules[1], rep1, sizeof(rep1), &out));
    ASSERT_EQ_INT(82, out.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, out.power_state);

    /* Wrong resp_head rejected */
    uint8_t bad_rep[17] = {0x09, 0x04, 0, 0, 0, 0, 82, 0x01};
    octans_reading_init(&out);
    ASSERT_EQ_INT(0, octans_user_rule_parse_reply(&rules[1], bad_rep, sizeof(bad_rep), &out));

    /* xor_all checksum + mv_be + chg_eq */
    ASSERT_EQ_INT(1, octans_user_rule_build_req(&rules[2], 8u, req, sizeof(req), &rlen));
    ASSERT_EQ_INT(8, rlen);
    ASSERT_EQ_INT(0xAA ^ 0x55, req[7]);

    uint8_t mv_rep[8] = {0x00, 0x00, 0x0E, 0xE3, 0x02}; /* 3811 mV = 50%, chg_eq=2 */
    octans_reading_init(&out);
    ASSERT_EQ_INT(1, octans_user_rule_parse_reply(&rules[2], mv_rep, sizeof(mv_rep), &out));
    ASSERT_EQ_INT(50, out.battery_percent);
    ASSERT_EQ_INT(3811, out.voltage_mv);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, out.power_state);
    ASSERT_EQ_INT(1, out.is_estimated);

    /* step10 & step5 checks */
    const wchar_t *ini2 =
        L"[S10]\r\nvid=1111\r\npid=2222\r\nbatt_offset=1\r\nbatt_mode=step10\r\n"
        L"[S5]\r\nvid=1111\r\npid=3333\r\nbatt_offset=1\r\nbatt_mode=step5\r\n";
    octans_user_rule_t r2[2];
    ASSERT_EQ_INT(2, octans_user_rules_parse_text(ini2, r2, 2));
    uint8_t sr[4] = {0x01, 7, 0, 0};
    octans_reading_init(&out);
    ASSERT_EQ_INT(1, octans_user_rule_parse_reply(&r2[0], sr, 4, &out));
    ASSERT_EQ_INT(70, out.battery_percent);
    octans_reading_init(&out);
    ASSERT_EQ_INT(1, octans_user_rule_parse_reply(&r2[1], sr, 4, &out));
    ASSERT_EQ_INT(35, out.battery_percent);
}

static void test_mchose_v2_suite(void) {
    octans_proto_reading_t r;

    /* F1 / F4 HID4D: build 0x0900 (XOR=0x08) & 0x0904 (XOR=0x0C) */
    uint8_t h4d[64];
    octans_proto_build_mchose_hid4d(0x4Du, 0x0900u, h4d, sizeof(h4d));
    ASSERT_EQ_INT(0x4D, h4d[0]);
    ASSERT_EQ_INT(0x01, h4d[1]);
    ASSERT_EQ_INT(0x01, h4d[2]);
    ASSERT_EQ_INT(0x00, h4d[4]);
    ASSERT_EQ_INT(0x09, h4d[5]);
    ASSERT_EQ_INT(0x08, h4d[8]);

    octans_proto_build_mchose_hid4d(0x4Du, 0x0904u, h4d, sizeof(h4d));
    ASSERT_EQ_INT(0x04, h4d[4]);
    ASSERT_EQ_INT(0x0C, h4d[8]);

    /* F1 0x0900 response auto-aligned by VID LE (0x37 0x38) with RID 0x4D prefix */
    uint8_t f1_rep[64] = {0};
    f1_rep[0] = 0x4Du; f1_rep[1] = 0x01u; f1_rep[4] = 0x00u; f1_rep[5] = 0x09u;
    f1_rep[8] = 0x37u; f1_rep[9] = 0x38u; /* VID 0x3837 LE at p=8 */
    f1_rep[8 + 11] = 1u;  /* chargeStatus = charging */
    f1_rep[8 + 12] = 88u; /* batteryLevel = 88% */
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_mchose_hid4d(f1_rep, sizeof(f1_rep), 0x3837u, &r));
    ASSERT_EQ_INT(88, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    /* F4 0x0904 response (CZ keyboard dedicated battery cmd) */
    uint8_t f4_rep[64] = {0};
    f4_rep[0] = 0x4Du; f4_rep[4] = 0x04u; f4_rep[5] = 0x09u;
    f4_rep[8] = 2u;  /* full */
    f4_rep[9] = 100u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_mchose_hid4d_batt(f4_rep, sizeof(f4_rep), &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);

    /* F2 MC Feature (0x11 inverted): both with & without RID 0x11 */
    uint8_t f2_rep[21];
    memset(f2_rep, 0xFF, sizeof(f2_rep));
    f2_rep[0] = 0x11u;
    f2_rep[1] = (uint8_t)(0x06u ^ 0xFFu);
    f2_rep[2 + 9] = (uint8_t)(76u ^ 0xFFu);
    f2_rep[2 + 10] = (uint8_t)(0u ^ 0xFFu);
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_mchose_m7(f2_rep, sizeof(f2_rep), 0x06u, &r));
    ASSERT_EQ_INT(76, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);

    /* F3 BY Keyboard: wireless request CRC + real wired & wireless M HUB layout + table matching */
    uint8_t by_req[20];
    octans_proto_build_mchose_by_wireless(by_req);
    ASSERT_EQ_INT(0x13, by_req[0]);
    ASSERT_EQ_INT(0x4A, by_req[1]);
    ASSERT_EQ_INT(0x01, by_req[2]);
    ASSERT_EQ_INT(0x5E, by_req[19]);

    uint8_t by_w[12] = {0x09, 0x87, 0, 0, 0, 0, 0, 0, 84, 0x01}; /* 84%, chg=1 */
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_mchose_by(by_w, sizeof(by_w), 1, &r));
    ASSERT_EQ_INT(84, r.battery_percent);
    ASSERT_EQ_INT(0, r.is_estimated);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    uint8_t by_wl[20] = {0x13, 0x4A, 0x01, 0x00, 0x02, 76, 0x00}; /* 76%, discharging */
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_mchose_by(by_wl, sizeof(by_wl), 0, &r));
    ASSERT_EQ_INT(76, r.battery_percent);
    ASSERT_EQ_INT(0, r.is_estimated);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);

    octans_hid_info_t g87_info;
    memset(&g87_info, 0, sizeof(g87_info));
    g87_info.vid = 0x3837u; g87_info.pid = 0x201Bu; g87_info.usage_page = 0xFF02u; g87_info.interface_num = -1;
    int var_by = -1;
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (octans_proto_matches_iface(&g_protocols[i], &g87_info)) { var_by = (int)g_protocols[i].variant; break; }
    }
    ASSERT_EQ_INT((int)VAR_KB_MCHOSE_BY, var_by);

    g87_info.pid = 0x2022u; g87_info.usage_page = 0xFF00u;
    int var_cz = -1;
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (octans_proto_matches_iface(&g_protocols[i], &g87_info)) { var_cz = (int)g_protocols[i].variant; break; }
    }
    ASSERT_EQ_INT((int)VAR_INDEP_MCHOSE_HID4D, var_cz);

    /* F5 G-Series: with leading 0x00 Windows Report ID */
    uint8_t g5[16] = {0x00, 0xAA, 0x30, 0, 0, 0, 0, 0, 0, 64, 1};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_indep(g5, sizeof(g5), VAR_INDEP_MCHOSE_G7, &r));
    ASSERT_EQ_INT(64, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    /* F6 G7 MAX: build CRC + parse */
    uint8_t g7m_req[64];
    octans_proto_build_mchose_g7max(0x03u, g7m_req);
    ASSERT_EQ_INT(0x03, g7m_req[0]);
    ASSERT_EQ_INT((0x50 + 0x00 + 0x02 + 0x4F + 0x81) & 0xFF, g7m_req[1]);
    uint8_t g7m_rep[16] = {0x03, 0, 0, 0, 0, 0, 0, (uint8_t)(0x80u | 55u)};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_mchose_g7max(g7m_rep, sizeof(g7m_rep), &r));
    ASSERT_EQ_INT(55, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    /* F7 / F9 Audio BLK & V9 TURBO: discharge(2), charging(3), full(4), sleep(26) */
    uint8_t v9_chg[8] = {0x55, 0x65, 81, 3};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_indep(v9_chg, sizeof(v9_chg), VAR_INDEP_MCHOSE_V9, &r));
    ASSERT_EQ_INT(81, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    uint8_t v9_dis[8] = {0x55, 0x65, 42, 2};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_indep(v9_dis, sizeof(v9_dis), VAR_INDEP_MCHOSE_V9, &r));
    ASSERT_EQ_INT(42, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);

    uint8_t v9_full[8] = {0x55, 0x65, 100, 4};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_indep(v9_full, sizeof(v9_full), VAR_INDEP_MCHOSE_V9, &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);

    uint8_t v9_slp[8] = {0x55, 0x65, 0, 26};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_indep(v9_slp, sizeof(v9_slp), VAR_INDEP_MCHOSE_V9, &r));
    ASSERT_EQ_INT(1, r.asleep);
    ASSERT_EQ_INT(OCTANS_PWR_SLEEPING, r.power_state);

    /* The V9 Turbo+ dock speaks Report 0 / 0xAA frames; it must not be parsed as a headset. */
    uint8_t v9_dock[8] = {0xAA, 0x65, 0x01, 50, 0, 0, 0, 0};
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_indep(v9_dock, sizeof(v9_dock), VAR_INDEP_MCHOSE_V9, &r));

    /* F7/F9 V9 Turbo+ (3837:600A, FF90:0001) resolves to the V9 headset protocol. */
    octans_hid_info_t v9_turbo_info;
    memset(&v9_turbo_info, 0, sizeof(v9_turbo_info));
    v9_turbo_info.vid = 0x3837u;
    v9_turbo_info.pid = 0x600Au;
    v9_turbo_info.usage_page = 0xFF90u;
    v9_turbo_info.usage = 0x0001u;
    v9_turbo_info.input_len = 64u;
    v9_turbo_info.output_len = 64u;
    int v9_turbo_var = -1;
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (octans_proto_matches_iface(&g_protocols[i], &v9_turbo_info)) {
            v9_turbo_var = (int)g_protocols[i].variant;
            break;
        }
    }
    ASSERT_EQ_INT((int)VAR_INDEP_MCHOSE_V9, v9_turbo_var);
    ASSERT_EQ_INT(0, octans_proto_skip_generic(0x3837u, 0x600Au));

    /* The V9 Turbo+ charging dock (3837:6008, FF00:0001) shares the VID but not the protocol. */
    octans_hid_info_t v9_dock_info;
    memset(&v9_dock_info, 0, sizeof(v9_dock_info));
    v9_dock_info.vid = 0x3837u;
    v9_dock_info.pid = 0x6008u;
    v9_dock_info.usage_page = 0xFF00u;
    v9_dock_info.usage = 0x0001u;
    v9_dock_info.input_len = 64u;
    v9_dock_info.output_len = 64u;
    int v9_dock_matches = 0;
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (octans_proto_matches_iface(&g_protocols[i], &v9_dock_info)) {
            v9_dock_matches = 1;
            break;
        }
    }
    ASSERT_EQ_INT(0, v9_dock_matches);
    ASSERT_EQ_INT(1, octans_proto_skip_generic(0x3837u, 0x6008u));

    octans_hid_info_t dock = {.vid=0x3837, .pid=0x1012, .usage_page=0xFF00, .usage=1,
        .input_len=65, .output_len=65, .product=L"MCHOSE MagDock"};
    ASSERT_TRUE(octans_proto_skip_generic_iface(&dock));
    int dock_hits = 0;
    for (size_t i = 0; i < g_protocols_count; ++i)
        dock_hits += octans_proto_matches_iface(&g_protocols[i], &dock);
    ASSERT_EQ_INT(0, dock_hits);
    dock.product[0] = 0;
    ASSERT_TRUE(!octans_proto_skip_generic_iface(&dock));
    octans_hid_info_t a7 = {.vid=0x3837, .pid=0x1018, .version=6, .interface_num=2,
        .usage_page=0xFF0B, .usage=0xC4, .input_len=61, .output_len=61,
        .feature_len=61, .product=L"MCHOSE A7 V3 Ultra+"};
    ASSERT_TRUE(octans_proto_skip_generic_iface(&a7));
    a7.output_len = 64;
    ASSERT_TRUE(!octans_proto_skip_generic_iface(&a7));
    a7.usage_page = 0xFF01;
    a7.usage = 1;
    a7.input_len = a7.feature_len = 64;
    ASSERT_TRUE(!octans_proto_skip_generic_iface(&a7));
    /* FF01 at 8421 ms, before the MagDock timeouts. */
    const uint8_t a7_reply[64] = {
        0x4D,0x01,0x01,0x10,0x00,0x09,0x00,0x00,0x37,0x38,0x26,0x40,0x04,
        0x00,0x00,0x00,0x00,0x10,0x02,0x00,0x27,0x00,0x08,0xE4,0xAC
    };
    octans_reading_init(&r);
    ASSERT_TRUE(octans_proto_parse_mchose_hid4d(a7_reply, 64, 0x3837, &r));
    ASSERT_EQ_INT(39, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);

    /* F8 Audio MC (V9 PRO 2 / R9 / K20 GT): active + asleep */
    uint8_t mc_ok[16] = {0x55, 0xAA, 0x01, 0x00, 0x03, 0x00, 0x01, 0x0B, 0x01, (uint8_t)(0x80u | 67u)};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_mchose_audio_mc(mc_ok, sizeof(mc_ok), &r));
    ASSERT_EQ_INT(67, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    uint8_t mc_slp[16] = {0x55, 0xAA, 0x01, 0x00, 0x03, 0x00, 0x01, 0x22, 0x00, 0x00};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_mchose_audio_mc(mc_slp, sizeof(mc_slp), &r));
    ASSERT_EQ_INT(1, r.asleep);
    ASSERT_EQ_INT(OCTANS_PWR_SLEEPING, r.power_state);
}

static void test_proto_obf_and_table_match(void) {
    /* Round-trip 16-bit, 8-bit, and byte-array compile-time obfuscation */
    ASSERT_EQ_INT(0x1532, octans_dec16(OCTANS_ENC16(0x1532u, 1u), 1u));
    ASSERT_EQ_INT(0xFFFF, octans_dec16(OCTANS_ENC16(0xFFFFu, 2u), 2u));
    ASSERT_EQ_INT(0x0000, octans_dec16(OCTANS_ENC16(0x0000u, 3u), 3u));
    ASSERT_EQ_INT(0x4D, octans_dec8(OCTANS_ENC8(0x4Du, 5u), 5u));

    static const uint8_t enc_seq[5] = {
        OCTANS_ENC8(0x55, 60), OCTANS_ENC8(0xAA, 61), OCTANS_ENC8(0x01, 62),
        OCTANS_ENC8(0x00, 63), OCTANS_ENC8(0x0B, 64)
    };
    uint8_t dec_seq[5] = {0};
    octans_dec_bytes(dec_seq, enc_seq, sizeof(dec_seq), 60u);
    ASSERT_EQ_INT(0x55, dec_seq[0]);
    ASSERT_EQ_INT(0xAA, dec_seq[1]);
    ASSERT_EQ_INT(0x01, dec_seq[2]);
    ASSERT_EQ_INT(0x00, dec_seq[3]);
    ASSERT_EQ_INT(0x0B, dec_seq[4]);

    /* Verify obfuscated g_protocols[] still matches real HID interfaces accurately */
    octans_hid_info_t info;
    memset(&info, 0, sizeof(info));
    info.vid = 0x3837u;
    info.pid = 0x1234u;
    info.usage_page = 0xFF01u;
    info.usage = 0x0000u;
    info.interface_num = 1;
    int matched_mchose = 0;
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (octans_proto_matches_iface(&g_protocols[i], &info) &&
            g_protocols[i].variant == VAR_INDEP_MCHOSE_HID4D) {
            matched_mchose = 1;
            break;
        }
    }
    ASSERT_EQ_INT(1, matched_mchose);

    memset(&info, 0, sizeof(info));
    info.vid = 0x3554u;
    info.pid = 0xF5D5u;
    info.usage_page = 0xFF02u;
    info.usage = 0x0002u;
    info.interface_num = 2;
    int matched_compx = 0;
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (octans_proto_matches_iface(&g_protocols[i], &info) &&
            g_protocols[i].family == FAM_COMPX) {
            matched_compx = 1;
            break;
        }
    }
    ASSERT_EQ_INT(1, matched_compx);

    /* Ensure non-matching VID is rejected */
    info.vid = 0x1234u;
    int matched_bogus = 0;
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (octans_proto_matches_iface(&g_protocols[i], &info)) {
            matched_bogus = 1;
            break;
        }
    }
    ASSERT_EQ_INT(0, matched_bogus);
}

static void test_protocol_all_v1_suite(void) {
    octans_proto_reading_t r;

    /* 1. AJAZZ ajazz.mkbms (55 AA 80, charging + full + normal) */
    uint8_t mk_chg[48] = {0};
    mk_chg[0] = 0x55; mk_chg[1] = 0x00; mk_chg[2] = 0x80; mk_chg[3] = 0x20;
    mk_chg[4] = 0x80; /* plugged, charging */
    mk_chg[5] = 63;   /* 63% */
    mk_chg[6] = 2;    /* 2.4G */
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_ajazz_mkbms(mk_chg, sizeof(mk_chg), &r));
    ASSERT_EQ_INT(63, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    uint8_t mk_full[48] = {0};
    mk_full[0] = 0x55; mk_full[2] = 0x80; mk_full[3] = 0x20;
    mk_full[4] = 0xC0; /* plugged + full -> force 100% */
    mk_full[5] = 95;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_ajazz_mkbms(mk_full, sizeof(mk_full), &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);

    /* 2. ATK MouseInfo + HFD Keyboard */
    uint8_t mi[24] = {0};
    mi[0] = 0x0B; mi[1] = 0x13; mi[3] = 0x00; mi[17] = 1; mi[18] = 84; mi[19] = 0;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_atk_mouseinfo(mi, sizeof(mi), &r));
    ASSERT_EQ_INT(84, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    uint8_t hfd[8] = {0x00, 0x02, 0x96, 0x24, 72, 0};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_keyboard(hfd, sizeof(hfd), VAR_KB_ATK_HFD, 0u, &r));
    ASSERT_EQ_INT(72, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);

    /* 3. AULA: GEN-64, KBD-AA, 24G-RX */
    uint8_t ag[8] = {0x0D, 0x01, 0x02, 0x01, 58};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_indep(ag, sizeof(ag), VAR_INDEP_AULA_GEN64, &r));
    ASSERT_EQ_INT(58, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    uint8_t aa[32] = {0};
    aa[0] = 0x55; aa[1] = 0x10; aa[8 + 17] = 91; aa[8 + 18] = 0;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_indep(aa, sizeof(aa), VAR_INDEP_AULA_KBD_AA, &r));
    ASSERT_EQ_INT(91, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);

    uint8_t a24[24] = {0};
    a24[0] = 0x81; a24[3 + 13] = 1; a24[3 + 14] = 44;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_indep(a24, sizeof(a24), VAR_INDEP_AULA_24G_RX, &r));
    ASSERT_EQ_INT(44, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    /* 4. Corsair Legacy NXP (9-level enum) */
    uint8_t nxp[12] = {0x0E, 0x50, 0, 0, 0, 4, 2}; /* status=4(Medium->60%), charge=2(charging) */
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_corsair_legacy_nxp(nxp, sizeof(nxp), &r));
    ASSERT_EQ_INT(60, r.battery_percent);
    ASSERT_EQ_INT(1, r.is_estimated);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    /* 5. DAREU TG Feature Report */
    uint8_t dtg[65] = {0};
    dtg[0] = 0x00; dtg[1] = 0x02; dtg[1 + 7] = 77;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_dareu_tg(dtg, sizeof(dtg), &r));
    ASSERT_EQ_INT(77, r.battery_percent);

    /* 6. DURGOD FEA-3123 */
    uint8_t dur[8] = {0x82, 85, 1, 0};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_keyboard(dur, sizeof(dur), VAR_KB_DURGOD_3123, 0u, &r));
    ASSERT_EQ_INT(85, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    /* 7. HyperX Airoha (Mouse + TWS Headset) */
    uint8_t hx_m[12] = {0x05, 0x5B, 0x04, 0x00, 0xCF, 0x30, 0x00, 0x01, 66};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_hyperx(hx_m, sizeof(hx_m), VAR_HX_AIROHA, &r));
    ASSERT_EQ_INT(66, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    uint8_t hx_t[12] = {0x05, 0x5D, 0x04, 0x00, 0xD6, 0x0C, 0x00, 0x00, 88};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_hyperx(hx_t, sizeof(hx_t), VAR_HX_AIROHA, &r));
    ASSERT_EQ_INT(88, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);

    /* 8. IQUNIX texthex */
    const char *iq_chg = "55 65 4B 03 00"; /* 0x4B = 75%, 03 = charging */
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_iqunix_texthex((const uint8_t *)iq_chg, strlen(iq_chg), &r));
    ASSERT_EQ_INT(75, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    const char *iq_off = "65 FE 00";
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_iqunix_texthex((const uint8_t *)iq_off, strlen(iq_off), &r));
    ASSERT_EQ_INT(1, r.offline);

    /* 9. RAPOO Vision AP (checksum build + parse) & CH315 */
    uint8_t rv_req[64];
    octans_proto_build_rapoo_vision(rv_req);
    ASSERT_EQ_INT(0x04, rv_req[0]);
    ASSERT_EQ_INT(0xB3, rv_req[1]);
    ASSERT_EQ_INT(0x00, rv_req[2]);
    ASSERT_EQ_INT(0xAD, rv_req[3]);

    uint8_t rv_rep[16] = {0x04, 0, 0, 0xAD, 0x06, 0, 0, 0x00, 82, 1};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_rapoo(rv_rep, sizeof(rv_rep), VAR_RAPOO_VISION_AP, &r));
    ASSERT_EQ_INT(82, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    uint8_t rch[8] = {0x00, 0xAA, 0x01, 0x01, 69};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_rapoo(rch, sizeof(rch), VAR_RAPOO_CH315, &r));
    ASSERT_EQ_INT(69, r.battery_percent);
}

static void test_dedup_logitech_and_bt(void) {
    /* 1. BT/BLE MAC extraction across Windows PnP formats */
    char mac[16];
    ASSERT_EQ_INT(1, octans_bt_extract_mac(L"BTHLE\\DEV_A4C138112233\\7&1234&0&A4C138112233", mac));
    ASSERT_EQ_INT(0, strcmp(mac, "a4c138112233"));
    ASSERT_EQ_INT(1, octans_bt_extract_mac(
        L"BTHLEDEVICE\\{0000180F-0000-1000-8000-00805F9B34FB}_DEV_VID&02046D_PID&B034_REV&0012_A4C138112233\\9&1234", mac));
    ASSERT_EQ_INT(0, strcmp(mac, "a4c138112233"));
    ASSERT_EQ_INT(0, octans_bt_extract_mac(L"BTHLE\\DEV_000000000000\\7&1", mac));

    /* 2. Single Logitech mouse reported by BOTH HID++ and Windows BT DEVPKEY merges to 1 */
    octans_merge_state_t m;
    octans_merge_init(&m);
    octans_proto_reading_t batch[2];
    octans_reading_init(&batch[0]);
    batch[0].valid = 1;
    batch[0].vid = 0x046D;
    batch[0].pid = 0xB034;
    batch[0].kind = OCTANS_DEV_MOUSE;
    batch[0].conn = OCTANS_CONN_BLUETOOTH;
    batch[0].power_state = OCTANS_PWR_DISCHARGING;
    batch[0].battery_percent = 85;
    wcscpy(batch[0].brand, L"Logitech");
    wcscpy(batch[0].name, L"MX Master 3S");
    strcpy(batch[0].stable_id, "hidpp:12345678");

    octans_reading_init(&batch[1]);
    batch[1].valid = 1;
    batch[1].vid = 0;
    batch[1].kind = OCTANS_DEV_OTHER;
    batch[1].conn = OCTANS_CONN_BLUETOOTH;
    batch[1].power_state = OCTANS_PWR_DISCHARGING;
    batch[1].battery_percent = 85;
    wcscpy(batch[1].brand, L"Bluetooth");
    wcscpy(batch[1].name, L"Logi MX Master 3S Mouse");
    strcpy(batch[1].stable_id, "bt:a4c138112233");

    octans_merge_apply(&m, batch, 2, 1000ULL);
    octans_device_view_t views[8];
    size_t n = octans_merge_export(&m, views, 8);
    ASSERT_EQ_INT(1, n);
    ASSERT_EQ_INT(OCTANS_DEV_MOUSE, views[0].kind);
    ASSERT_EQ_INT(0, strcmp(views[0].id, "hidpp:12345678"));
    ASSERT_EQ_INT(0, wcscmp(views[0].brand, L"Logitech"));

    /* 3. Even after user renames MX Master 3S, subsequent BT reading still merges (via raw_name) */
    ASSERT_EQ_INT(0, octans_merge_set_alias(&m, "hidpp:12345678", L"Office Mouse"));
    octans_merge_apply(&m, batch, 2, 2000ULL);
    n = octans_merge_export(&m, views, 8);
    ASSERT_EQ_INT(1, n);
    ASSERT_EQ_INT(0, wcscmp(views[0].name, L"Office Mouse"));

    /* 4. Phantom offline receiver slot NEVER conjures a duplicate "USB Receiver" card */
    octans_proto_reading_t ghost;
    octans_reading_init(&ghost);
    ghost.offline = 1;
    ghost.vid = 0x046D;
    ghost.pid = 0xC547;
    ghost.conn = OCTANS_CONN_DONGLE_24G;
    ghost.power_state = OCTANS_PWR_OFFLINE;
    wcscpy(ghost.brand, L"Logitech");
    wcscpy(ghost.name, L"USB Receiver");
    strcpy(ghost.stable_id, "hidpp:046d:c547:slot2");
    octans_merge_apply(&m, &ghost, 1, 5000ULL);
    n = octans_merge_export(&m, views, 8);
    ASSERT_EQ_INT(1, n);
    ASSERT_EQ_INT(OCTANS_PWR_SLEEPING, views[0].power_state);
    ASSERT_EQ_INT(85, views[0].battery_percent);

    /* 5. Dual-mode Logitech mouse (2.4G + BT) with differing unitIds still merges cleanly */
    octans_merge_state_t m2;
    octans_merge_init(&m2);
    octans_proto_reading_t dual[2];
    octans_reading_init(&dual[0]);
    dual[0].valid = 1;
    dual[0].vid = 0x046D; dual[0].pid = 0xC54D;
    dual[0].kind = OCTANS_DEV_MOUSE; dual[0].conn = OCTANS_CONN_DONGLE_24G;
    dual[0].power_state = OCTANS_PWR_DISCHARGING; dual[0].battery_percent = 72;
    wcscpy(dual[0].brand, L"Logitech"); wcscpy(dual[0].name, L"Logitech G309 LIGHTSPEED");
    strcpy(dual[0].stable_id, "hidpp:aaaabbbb");

    octans_reading_init(&dual[1]);
    dual[1].valid = 1;
    dual[1].vid = 0x046D; dual[1].pid = 0xB03C;
    dual[1].kind = OCTANS_DEV_MOUSE; dual[1].conn = OCTANS_CONN_BLUETOOTH;
    dual[1].power_state = OCTANS_PWR_DISCHARGING; dual[1].battery_percent = 72;
    wcscpy(dual[1].brand, L"Logitech"); wcscpy(dual[1].name, L"G309");
    strcpy(dual[1].stable_id, "hidpp:ccccdddd");

    octans_merge_apply(&m2, dual, 2, 1000ULL);
    n = octans_merge_export(&m2, views, 8);
    ASSERT_EQ_INT(1, n);

    /* 6. Two genuinely distinct same-model mice BOTH on 2.4G with distinct unitIds stay 2! */
    octans_merge_state_t m3;
    octans_merge_init(&m3);
    octans_proto_reading_t pair[2];
    octans_reading_init(&pair[0]);
    pair[0].valid = 1; pair[0].vid = 0x046D; pair[0].pid = 0xC54D;
    pair[0].kind = OCTANS_DEV_MOUSE; pair[0].conn = OCTANS_CONN_DONGLE_24G;
    pair[0].power_state = OCTANS_PWR_DISCHARGING; pair[0].battery_percent = 90;
    wcscpy(pair[0].brand, L"Logitech"); wcscpy(pair[0].name, L"PRO X SUPERLIGHT 2");
    strcpy(pair[0].stable_id, "hidpp:11111111");

    octans_reading_init(&pair[1]);
    pair[1].valid = 1; pair[1].vid = 0x046D; pair[1].pid = 0xC54D;
    pair[1].kind = OCTANS_DEV_MOUSE; pair[1].conn = OCTANS_CONN_DONGLE_24G;
    pair[1].power_state = OCTANS_PWR_DISCHARGING; pair[1].battery_percent = 45;
    wcscpy(pair[1].brand, L"Logitech"); wcscpy(pair[1].name, L"PRO X SUPERLIGHT 2");
    strcpy(pair[1].stable_id, "hidpp:22222222");

    octans_merge_apply(&m3, pair, 2, 1000ULL);
    n = octans_merge_export(&m3, views, 8);
    ASSERT_EQ_INT(2, n);

    /* 7. Two different Logitech models (MX Master 3S + MX Anywhere 3S) stay 2! */
    octans_merge_state_t m4;
    octans_merge_init(&m4);
    octans_proto_reading_t diff[2] = { batch[0], batch[0] };
    wcscpy(diff[1].name, L"MX Anywhere 3S");
    strcpy(diff[1].stable_id, "bt:112233445566");
    diff[1].vid = 0;
    octans_merge_apply(&m4, diff, 2, 1000ULL);
    n = octans_merge_export(&m4, views, 8);
    ASSERT_EQ_INT(2, n);
}

static void test_new_vendor_protocols(void) {
    octans_proto_reading_t r;
    octans_hid_info_t info;

    /* 1. WOB Rainy75 V2: 6B / prefixed 6B / 10B / 14B + table priority over VIA */
    const uint8_t r75_6[6] = {0xBE, 0xBB, 6, 88, 2, 0xED};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_wob_rainy75v2(r75_6, sizeof(r75_6), &r));
    ASSERT_EQ_INT(88, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    const uint8_t r75_full[6] = {0xBE, 0xBB, 0, 100, 1, 0xED};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_wob_rainy75v2(r75_full, sizeof(r75_full), &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);

    const uint8_t r75_pre[8] = {0x00, 0xBE, 0xBB, 6, 66, 0, 0xED, 0x00};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_wob_rainy75v2(r75_pre, sizeof(r75_pre), &r));
    ASSERT_EQ_INT(66, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);

    const uint8_t r75_14[14] = {0xBE, 0xBB, 14, 73, 0, 0,0,0,0,0,0,0,0, 0xED};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_keyboard(r75_14, sizeof(r75_14), VAR_KB_WOB_RAINY75V2, 0u, &r));
    ASSERT_EQ_INT(73, r.battery_percent);

    const uint8_t r75_bad[6] = {0xBE, 0xBB, 6, 50, 0, 0x00};
    ASSERT_EQ_INT(0, octans_proto_parse_wob_rainy75v2(r75_bad, sizeof(r75_bad), &r));

    memset(&info, 0, sizeof(info));
    info.vid = 0x36B0u; info.pid = 0x3071u; info.usage_page = 0xFF60u; info.usage = 0x0061u; info.interface_num = 1;
    int first_r75_var = -1;
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (octans_proto_matches_iface(&g_protocols[i], &info)) {
            first_r75_var = (int)g_protocols[i].variant;
            break;
        }
    }
    ASSERT_EQ_INT((int)VAR_KB_WOB_RAINY75V2, first_r75_var);

    /* 2. WOB Zen65 RGB */
    const uint8_t z65_ok[12] = {0x00, 0xAA, 0x30, 0x00, 0x00, 0x18, 0, 0, 0x55, 75, 1, 0};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_wob_zen65(z65_ok, sizeof(z65_ok), &r));
    ASSERT_EQ_INT(75, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    const uint8_t z65_fail[12] = {0x00, 0xAA, 0x30, 0x00, 0x00, 0x18, 0, 0, 0x0F, 75, 0, 0};
    ASSERT_EQ_INT(0, octans_proto_parse_wob_zen65(z65_fail, sizeof(z65_fail), &r));

    /* 3. Akko / MonsGeek / WOB Rainy S1 RongYuan 0xF7 */
    uint8_t ry65[65] = {0};
    ry65[0] = 0x00; ry65[1] = 0x01; ry65[2] = 82; ry65[4] = 1; ry65[5] = 0x01; ry65[7] = 0x01;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_rongyuan_f7(ry65, sizeof(ry65), &r));
    ASSERT_EQ_INT(82, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    uint8_t ry64[64] = {0};
    ry64[0] = 0x01; ry64[1] = 59; ry64[3] = 0; ry64[4] = 0x01; ry64[6] = 0x01;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_keyboard(ry64, sizeof(ry64), VAR_KB_RONGYUAN_F7, 0u, &r));
    ASSERT_EQ_INT(59, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);

    uint8_t ry_uninit[64] = {0};
    ry_uninit[4] = 0x01; ry_uninit[6] = 0x01;
    ASSERT_EQ_INT(0, octans_proto_parse_rongyuan_f7(ry_uninit, sizeof(ry_uninit), &r));

    /* 4. Machenike / ThundeRobot Direct Iton & Sinowealth split */
    const uint8_t mch_dis[4] = {0xA1, 0x02, 0x25, 78};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_machenike_iton(mch_dis, sizeof(mch_dis), &r));
    ASSERT_EQ_INT(78, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);

    const uint8_t mch_chg[4] = {0xA1, 0x02, 0x25, 0xBC};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_machenike_iton(mch_chg, sizeof(mch_chg), &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    const uint8_t mch_bad[4] = {0xA1, 0x02, 0x26, 50};
    ASSERT_EQ_INT(0, octans_proto_parse_machenike_iton(mch_bad, sizeof(mch_bad), &r));

    memset(&info, 0, sizeof(info));
    info.vid = 0x3973u; info.pid = 0x0210u; info.usage_page = 0xFFA0u; info.usage = 0x0002u; info.interface_num = 1;
    int var_x7s_pro = -1, var_x7s_max = -1;
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (octans_proto_matches_iface(&g_protocols[i], &info)) { var_x7s_pro = (int)g_protocols[i].variant; break; }
    }
    info.pid = 0x0212u;
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (octans_proto_matches_iface(&g_protocols[i], &info)) { var_x7s_max = (int)g_protocols[i].variant; break; }
    }
    ASSERT_EQ_INT((int)VAR_SINO_65B, var_x7s_pro);
    ASSERT_EQ_INT((int)VAR_INDEP_MACHENIKE_ITON, var_x7s_max);

    /* 5. INCOTT 0x09 */
    const uint8_t inc_dis[9] = {0x09, 75, 0x10};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_incott(inc_dis, sizeof(inc_dis), &r));
    ASSERT_EQ_INT(75, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);

    const uint8_t inc_chg[9] = {0x09, (uint8_t)(128u + 72u), 0x10};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_incott(inc_chg, sizeof(inc_chg), &r));
    ASSERT_EQ_INT(72, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    const uint8_t inc_echo[9] = {0x09, 0x89, 0x00, 0x00};
    ASSERT_EQ_INT(0, octans_proto_parse_incott(inc_echo, sizeof(inc_echo), &r));

    /* 6. Attack Shark Beken push (X11 direct % & X6 step-10 & model refinement) */
    const uint8_t as_x11[8] = {0x03, 0x55, 0x40, 0x01, 80, 0, 0, 0};
    octans_reading_init(&r);
    wcscpy(r.name, L"Attack Shark Wireless Mouse");
    ASSERT_EQ_INT(1, octans_proto_parse_indep(as_x11, sizeof(as_x11), VAR_INDEP_BEKEN_PUSH, &r));
    ASSERT_EQ_INT(80, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    ASSERT_EQ_INT(0, wcscmp(r.name, L"Attack Shark X11"));

    const uint8_t as_x6[8] = {0x03, 0x85, 0x40, 0x03, 7, 0, 0, 0};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_beken_push(as_x6, sizeof(as_x6), &r));
    ASSERT_EQ_INT(70, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    /* GM3324D Pro (dev_id 0x01) uses 10% steps, unlike Inphic's direct percent. */
    const uint8_t gm3324d_80[5] = {0x03, 0x01, 0x40, 0x01, 0x08};
    octans_reading_init(&r);
    r.vid = 0x1D57u; r.pid = 0xFA60u; r.conn = OCTANS_CONN_DONGLE_24G;
    wcscpy(r.name, L"GM3324D Pro");
    ASSERT_EQ_INT(1, octans_proto_parse_beken_push(gm3324d_80, sizeof(gm3324d_80), &r));
    ASSERT_EQ_INT(80, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    ASSERT_EQ_INT(1, r.is_estimated);
    ASSERT_EQ_INT(0, wcscmp(r.name, L"GM3324D Pro"));

    const uint8_t gm3324d_90[5] = {0x03, 0x01, 0x40, 0x01, 0x09};
    octans_reading_init(&r);
    r.vid = 0x1D57u; r.pid = 0xFA60u; r.conn = OCTANS_CONN_DONGLE_24G;
    wcscpy(r.name, L"GM3324D Pro");
    ASSERT_EQ_INT(1, octans_proto_parse_beken_push(gm3324d_90, sizeof(gm3324d_90), &r));
    ASSERT_EQ_INT(90, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    ASSERT_EQ_INT(1, r.is_estimated);

    const uint8_t gm3324d_100[5] = {0x03, 0x01, 0x40, 0x01, 0x0A};
    octans_reading_init(&r);
    r.vid = 0x1D57u; r.pid = 0xFA60u; r.conn = OCTANS_CONN_DONGLE_24G;
    wcscpy(r.name, L"GM3324D Pro");
    ASSERT_EQ_INT(1, octans_proto_parse_beken_push(gm3324d_100, sizeof(gm3324d_100), &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(1, r.is_estimated);

    const uint8_t gm3324d_full[5] = {0x03, 0x01, 0x40, 0x02, 0x00};
    octans_reading_init(&r);
    r.vid = 0x1D57u; r.pid = 0xFA60u; r.conn = OCTANS_CONN_DONGLE_24G;
    wcscpy(r.name, L"GM3324D Pro");
    ASSERT_EQ_INT(1, octans_proto_parse_beken_push(gm3324d_full, sizeof(gm3324d_full), &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);
    ASSERT_EQ_INT(0, r.is_estimated);

    /* #236 / #226 both captured 03 00 40 01 0A at 100%. */
    static const struct {
        const wchar_t *product;
        uint8_t model, header, value, expected;
    } gm_cases[] = {
        { L"GM3323D",     0, 0x40, 10, 100 },
        { L"GM3324D Pro", 0, 0x40, 10, 100 },
        { L"GM3323D",     0, 0x40,  1,  10 },
        { L"GM3324D Pro", 0, 0x40,  9,  90 },
        { L"GM3323D",     1, 0x40,  9,   9 },
        { L"GM3323D",     0, 0x41,  9,   9 },
        { L"GM3323D",     0, 0x40, 11,  11 },
        { L"GM3323D Pro", 0, 0x40,  9,   9 },
        { L"2.4G Wireless Device", 0, 0x40, 9, 9 },
    };
    for (size_t i = 0; i < sizeof(gm_cases) / sizeof(gm_cases[0]); ++i) {
        const uint8_t frame[] = { 3, gm_cases[i].model, gm_cases[i].header, 1, gm_cases[i].value };
        octans_reading_init(&r);
        r.vid = 0x1D57u; r.pid = 0xFA60u; r.conn = OCTANS_CONN_DONGLE_24G;
        wcscpy(r.name, gm_cases[i].product);
        ASSERT_TRUE(octans_proto_parse_beken_push(frame, sizeof(frame), &r));
        ASSERT_EQ_INT(gm_cases[i].expected, r.battery_percent);
        ASSERT_EQ_INT(gm_cases[i].expected != gm_cases[i].value, r.is_estimated);
        ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    }

    /* Keep direct-percent decoding for other unknown Beken model IDs. */
    const uint8_t other_9[5] = {0x03, 0x77, 0x40, 0x01, 0x09};
    octans_reading_init(&r);
    r.vid = 0x1D57u; r.pid = 0xFA60u; r.conn = OCTANS_CONN_DONGLE_24G;
    wcscpy(r.name, L"GM3324D Pro");
    ASSERT_EQ_INT(1, octans_proto_parse_beken_push(other_9, sizeof(other_9), &r));
    ASSERT_EQ_INT(9, r.battery_percent);
    ASSERT_EQ_INT(0, r.is_estimated);

    /* A real 9% on a shared receiver, another PID, or a wired mouse stays 9%. */
    for (int i = 0; i < 5; ++i) {
        octans_reading_init(&r);
        r.vid = i == 4 ? 0x1234u : 0x1D57u;
        r.pid = i == 1 ? 0xFA65u : 0xFA60u;
        r.conn = i == 2 ? OCTANS_CONN_WIRED : OCTANS_CONN_DONGLE_24G;
        if (i != 3) wcscpy(r.name, i == 0 ? L"Attack Shark Wireless Mouse" : L"GM3324D Pro");
        ASSERT_TRUE(octans_proto_parse_beken_push(gm3324d_90, 5, &r));
        ASSERT_EQ_INT(9, r.battery_percent);
        ASSERT_EQ_INT(0, r.is_estimated);
    }

    /* 7. Bloody 8K */
    const uint8_t bld_dis[8] = {0x06, 0x56, 85, 0};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_bloody_8k(bld_dis, sizeof(bld_dis), &r));
    ASSERT_EQ_INT(85, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);

    const uint8_t bld_off[8] = {0x06, 0x56, 0xFF, 0};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_bloody_8k(bld_off, sizeof(bld_off), &r));
    ASSERT_EQ_INT(1, r.offline);

    /* 8. Ninjutso Sora V2 (VAR_INDEP_NORDIC_GEN upgrade) */
    uint8_t sora[32] = {0};
    sora[9] = 64; sora[10] = 1; sora[11] = 0; sora[12] = 1;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_indep(sora, sizeof(sora), VAR_INDEP_NORDIC_GEN, &r));
    ASSERT_EQ_INT(64, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    sora[9] = 100; sora[10] = 1; sora[11] = 1; sora[12] = 1;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_indep(sora, sizeof(sora), VAR_INDEP_NORDIC_GEN, &r));
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);

    sora[12] = 0;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_indep(sora, sizeof(sora), VAR_INDEP_NORDIC_GEN, &r));
    ASSERT_EQ_INT(1, r.asleep);

    /* 9. Lenovo Wireless VoIP Headset */
    uint8_t lnv[61] = {0};
    lnv[0] = 0x27; lnv[1] = 0x01; lnv[2] = 0x00; lnv[7] = 65;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_lenovo_voip(lnv, sizeof(lnv), &r));
    ASSERT_EQ_INT(65, r.battery_percent);
    lnv[2] = 0x01;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_lenovo_voip(lnv, sizeof(lnv), &r));
    ASSERT_EQ_INT(1, r.offline);

    /* 10. Sony INZONE Buds & PULSE 3D */
    uint8_t buds[64] = {0};
    buds[0] = 0x02; buds[1] = 0x12; buds[2] = 0x04;
    buds[14] = 80; buds[16] = 65; buds[19] = (uint8_t)(80u + 65u + 117u);
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_sony_inzone_buds(buds, sizeof(buds), &r));
    ASSERT_EQ_INT(65, r.battery_percent);
    buds[19] ^= 1u;
    ASSERT_EQ_INT(0, octans_proto_parse_sony_inzone_buds(buds, sizeof(buds), &r));

    const uint8_t p3d[8] = {0xB0, 0, 0, 70, 0x08};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_sony_pulse3d(p3d, sizeof(p3d), &r));
    ASSERT_EQ_INT(70, r.battery_percent);
    const uint8_t p3d_chg[8] = {0xB0, 0, 0, 0x80, 0x08};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_sony_pulse3d(p3d_chg, sizeof(p3d_chg), &r));
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    /* 11. SteelSeries Arctis 1 & GameBuds (priority before Nova 7 wildcard) */
    const uint8_t a1[8] = {0x06, 0x12, 0x00, 74};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_steelseries(a1, sizeof(a1), VAR_SS_ARCTIS1, &r));
    ASSERT_EQ_INT(74, r.battery_percent);

    const uint8_t gb[8] = {0xB0, 0, 0, 0x03, 0x03, 85, 62};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_steelseries(gb, sizeof(gb), VAR_SS_GAMEBUDS, &r));
    ASSERT_EQ_INT(62, r.battery_percent);

    memset(&info, 0, sizeof(info));
    info.vid = 0x1038u; info.pid = 0x230Au; info.usage_page = 0xFFC0u; info.usage = 0x0001u; info.interface_num = 3;
    int var_gb = -1;
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (octans_proto_matches_iface(&g_protocols[i], &info)) { var_gb = (int)g_protocols[i].variant; break; }
    }
    ASSERT_EQ_INT((int)VAR_SS_GAMEBUDS, var_gb);

    /* 12. HyperX Cloud Flight */
    uint8_t hxf[20] = {0x21, 0xFF, 0x05, 0x0E, 0xD8}; /* 3800 mV -> firmware step 55% */
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_hyperx(hxf, sizeof(hxf), VAR_HX_FLIGHT, &r));
    ASSERT_EQ_INT(55, r.battery_percent);
    ASSERT_EQ_INT(3800, r.voltage_mv);

    /* 13. EPOS H3PRO Hybrid */
    uint8_t epos_req[107];
    octans_proto_build_epos_h3pro(0, epos_req);
    ASSERT_EQ_INT(0x01, epos_req[0]);
    ASSERT_EQ_INT(0xEB, epos_req[1]);
    ASSERT_EQ_INT(0xFE, epos_req[2]);
    ASSERT_EQ_INT(0x05, epos_req[7]);

    uint8_t epos_rep[32] = {0x01, 0xEB, 0xFE, 0x01, 0x00, 0x04, 0x00, 0x04, 0x00, 0x06, 0x00, 0, 0,
                            0x12, 0x00, 0x03, 0x00, 80, 0};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_epos_h3pro(epos_rep, sizeof(epos_rep), 0, &r));
    ASSERT_EQ_INT(80, r.battery_percent);

    epos_rep[7] = 0x01; /* headset off */
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_epos_h3pro(epos_rep, sizeof(epos_rep), 0, &r));
    ASSERT_EQ_INT(1, r.offline);

    epos_rep[7] = 0x00; epos_rep[17] = 60; /* wired reply */
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_epos_h3pro(epos_rep, sizeof(epos_rep), 1, &r));
    ASSERT_EQ_INT(60, r.battery_percent);
}

static int first_matching_variant_info(const octans_hid_info_t *info);

static int first_matching_variant(uint16_t vid, uint16_t pid, uint16_t up, uint16_t u, int16_t mi) {
    octans_hid_info_t info;
    memset(&info, 0, sizeof(info));
    info.vid = vid;
    info.pid = pid;
    info.usage_page = up;
    info.usage = u;
    info.interface_num = mi;
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (octans_proto_matches_iface(&g_protocols[i], &info)) {
            return (int)g_protocols[i].variant;
        }
    }
    return -1;
}

static void test_v110_leobog_darmoshark_and_audit(void) {
    octans_proto_reading_t r;

    /* 1. LEOBOG 20B 2.4G Keyboard (Hi75C Pro / Hi98 Pro / 3554:FA09) */
    uint8_t lb20_req[20];
    octans_proto_build_leobog_20b(lb20_req);
    ASSERT_EQ_INT(0x13, lb20_req[0]);
    ASSERT_EQ_INT(0xCA, lb20_req[1]);
    ASSERT_EQ_INT(0xDD, lb20_req[19]);

    uint8_t lb20_rep[20] = {0x13, 0x4A, 0x01, 0x00, 0x02, 76, 0x01, 0};
    uint32_t lb_sum = 0;
    for (size_t i = 0; i < 19; ++i) lb_sum += lb20_rep[i];
    lb20_rep[19] = (uint8_t)(lb_sum & 0xFFu);
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_leobog_20b(lb20_rep, sizeof(lb20_rep), &r));
    ASSERT_EQ_INT(76, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);

    lb20_rep[5] = 88; lb20_rep[6] = 0x10; /* charging */
    lb_sum = 0;
    for (size_t i = 0; i < 19; ++i) lb_sum += lb20_rep[i];
    lb20_rep[19] = (uint8_t)(lb_sum & 0xFFu);
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_leobog_20b(lb20_rep, sizeof(lb20_rep), &r));
    ASSERT_EQ_INT(88, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    lb20_rep[19] ^= 0x01u; /* bad checksum */
    ASSERT_EQ_INT(0, octans_proto_parse_leobog_20b(lb20_rep, sizeof(lb20_rep), &r));

    ASSERT_EQ_INT((int)VAR_KB_MCHOSE_BY, first_matching_variant(0x3554u, 0xFA09u, 0xFF02u, 0x0002u, 1));

    /* 2. LEOBOG Bytech (Hi87 Pro — 258A:02D7 / 38A6:2336 / 372E:xxxx on 0xFF60:0x0061) */
    uint8_t lbb_req[64];
    octans_proto_build_leobog_bytech(0x04u, lbb_req);
    ASSERT_EQ_INT(0x04, lbb_req[0]);
    ASSERT_EQ_INT(0x87, lbb_req[1]);
    ASSERT_EQ_INT(0x01, lbb_req[4]);
    ASSERT_EQ_INT((int)(255u - ((0x04u + 0x87u + 0x01u) & 0xFFu)), lbb_req[63]);

    uint8_t lbb_rep[64] = {0x04, 0x87, 0x00, 0x00, 0x01, 0x00, 0x02, 82, 0x10};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_leobog_bytech(lbb_rep, sizeof(lbb_rep), &r));
    ASSERT_EQ_INT(82, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    lbb_rep[7] = 100; lbb_rep[8] = 0x01; /* full */
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_leobog_bytech(lbb_rep, sizeof(lbb_rep), &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);

    ASSERT_EQ_INT((int)VAR_KB_LEOBOG_BYTECH, first_matching_variant(0x258Au, 0x02D7u, 0xFF60u, 0x0061u, 1));
    ASSERT_EQ_INT((int)VAR_KB_LEOBOG_BYTECH, first_matching_variant(0x38A6u, 0x2336u, 0xFF60u, 0x0061u, 1));

    /* 3. LEOBOG GM2 / GM2 Pro / GM2 Max (0x10 command + 0xC1 push + table match) */
    uint8_t gm2_rep[33] = {0};
    gm2_rep[0] = 0x00; gm2_rep[1] = 0x10; gm2_rep[2] = 0x00;
    gm2_rep[13] = 1; gm2_rep[14] = 91; gm2_rep[15] = 1;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_eweadn(gm2_rep, sizeof(gm2_rep), &r, NULL));
    ASSERT_EQ_INT(91, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    ASSERT_EQ_INT((int)VAR_EWEADN_0X30, first_matching_variant(0x249Au, 0x5C2Fu, 0xFF01u, 0x0010u, 2));

    /* #208: both captures have valid checksums. Preserve the values the
     * shared 01BB receiver actually reports, including the plug-in jump. */
    uint8_t k98pro[20] = {0x13,0x4A,1,0,2,0x62,[19]=0xC2};
    ASSERT_TRUE(octans_proto_parse_leobog_20b(k98pro, sizeof(k98pro), &r));
    ASSERT_EQ_INT(98, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    k98pro[5]=0x32; k98pro[6]=0x10; k98pro[19]=0xA2;
    ASSERT_TRUE(octans_proto_parse_leobog_20b(k98pro, sizeof(k98pro), &r));
    ASSERT_EQ_INT(50, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    /* 4. Darmoshark Nordic / Realtek / Motospeed (0xFF0A:0x0001) */
    uint8_t ds_w[64], ds_u[64];
    octans_proto_build_darmoshark_nordic(1, ds_w);
    octans_proto_build_darmoshark_nordic(0, ds_u);
    ASSERT_EQ_INT(0x41, ds_w[0]);
    ASSERT_EQ_INT(0x81, ds_w[2]);
    ASSERT_EQ_INT(0x01, ds_w[3]);
    ASSERT_EQ_INT(0xDE, ds_w[63]);
    ASSERT_EQ_INT(0x01, ds_u[0]);
    ASSERT_EQ_INT(0x1E, ds_u[63]);

    /* dms_v2 with leading 0x00 Windows Report ID + charging */
    uint8_t ds_rep[65] = {0};
    ds_rep[0] = 0x00; ds_rep[1] = 0x41; ds_rep[4] = 0x01;
    ds_rep[7] = 0x15; ds_rep[8] = 0x19; /* VID 0x1915 LE */
    ds_rep[11] = 1; /* charging */
    ds_rep[12] = 67;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_darmoshark_nordic(ds_rep, sizeof(ds_rep), &r));
    ASSERT_EQ_INT(67, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    /* dms_v2 full (state == 2) */
    ds_rep[11] = 2; ds_rep[12] = 100;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_darmoshark_nordic(ds_rep, sizeof(ds_rep), &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);

    /* dms_v1 legacy (pct at resp[6]) */
    uint8_t ds_v1[64] = {0};
    ds_v1[0] = 0x41; ds_v1[3] = 0x01; ds_v1[6] = 54;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_darmoshark_nordic(ds_v1, sizeof(ds_v1), &r));
    ASSERT_EQ_INT(54, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);

    ASSERT_EQ_INT((int)VAR_INDEP_DARMOSHARK_NORDIC, first_matching_variant(0x1915u, 0x0723u, 0xFF0Au, 0x0001u, 1));
    ASSERT_EQ_INT((int)VAR_INDEP_DARMOSHARK_NORDIC, first_matching_variant(0x362Du, 0x1001u, 0xFF0Au, 0x0001u, 1));

    /* 5. Darmoshark Telink (M3 / M3S / N3 — 248A on 0x008C:0x0001, Feature 0x51) */
    uint8_t dst_req[21];
    octans_proto_build_darmoshark_telink(0x06u, dst_req);
    ASSERT_EQ_INT(0x51, dst_req[0]);
    ASSERT_EQ_INT(0x06, dst_req[1]);

    uint8_t dst_rep[21] = {0x51, 0x06, 0x01, 0, 0x8A, 0x24, 0x30, 0xFF, 0, 0, 0, 84};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_darmoshark_telink(dst_rep, sizeof(dst_rep), &r));
    ASSERT_EQ_INT(84, r.battery_percent);
    ASSERT_EQ_INT((int)VAR_INDEP_DARMOSHARK_TELINK, first_matching_variant(0x248Au, 0xFF30u, 0x008Cu, 0x0001u, 2));

    /* 5b. Darmoshark M3 V2 8K dongle (0BDA:FFE0, MI=4 UP=FFC1, rid 0xB5 -> 0xB6).
     * Live-verified frames: op=5 reply has battery at byte 20, bit7=charging.
     * Real frame captured 2026-12-04: 97% discharging. */
    uint8_t v2_req[64];
    octans_proto_build_darmoshark_v2(0x05u, v2_req);
    ASSERT_EQ_INT(0xB5, v2_req[0]);
    ASSERT_EQ_INT(0x05, v2_req[1]);
    ASSERT_EQ_INT(0, v2_req[2]);

    /* Real reply frame from hardware (Win32 64B buffer): 97% discharging */
    const uint8_t v2_rep[64] = {
        0xB6, 0x05, 0x00, 0x43, 0x43, 0x03, 0x90, 0x01, 0x20, 0x03, 0x40, 0x06,
        0x80, 0x0C, 0xC0, 0x12, 0x95, 0x05, 0x04, 0x0A, 0x61, 0, 0, 0
    };
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_darmoshark_v2(v2_rep, sizeof(v2_rep), &r));
    ASSERT_EQ_INT(97, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    ASSERT_EQ_INT(1, r.valid);

    /* Charging variant: byte20 bit7 set (e.g. 0x80|75 = charging at 75%) */
    uint8_t v2_chg[64];
    memcpy(v2_chg, v2_rep, sizeof(v2_chg));
    v2_chg[20] = 0x80u | 75u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_darmoshark_v2(v2_chg, sizeof(v2_chg), &r));
    ASSERT_EQ_INT(75, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    /* 100% charging still valid */
    v2_chg[20] = 0x80u | 100u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_darmoshark_v2(v2_chg, sizeof(v2_chg), &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    /* Reject: wrong reply rid (0xB5 echo request, not a reply) */
    uint8_t v2_bad[64];
    memcpy(v2_bad, v2_rep, sizeof(v2_bad));
    v2_bad[0] = 0xB5;
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_darmoshark_v2(v2_bad, sizeof(v2_bad), &r));
    ASSERT_EQ_INT(0, r.valid);

    /* Reject: wrong opcode echo (op=2 protocol reply is not mouse_info) */
    memcpy(v2_bad, v2_rep, sizeof(v2_bad));
    v2_bad[1] = 0x02;
    ASSERT_EQ_INT(0, octans_proto_parse_darmoshark_v2(v2_bad, sizeof(v2_bad), &r));

    /* Reject: percent > 100 */
    memcpy(v2_bad, v2_rep, sizeof(v2_bad));
    v2_bad[20] = 101;
    ASSERT_EQ_INT(0, octans_proto_parse_darmoshark_v2(v2_bad, sizeof(v2_bad), &r));

    /* Reject: too short (need at least 22 bytes) */
    ASSERT_EQ_INT(0, octans_proto_parse_darmoshark_v2(v2_rep, 21, &r));

    /* Variant routing: exact receiver collection and report lengths. */
    octans_hid_info_t v2_info = {0};
    v2_info.vid = 0x0BDAu; v2_info.pid = 0xFFE0u;
    v2_info.usage_page = 0xFFC1u; v2_info.usage = 0x0001u;
    v2_info.interface_num = 4;
    v2_info.input_len = v2_info.output_len = 64u;
    ASSERT_EQ_INT(VAR_INDEP_DARMOSHARK_V2, first_matching_variant_info(&v2_info));
    v2_info.interface_num = 3;
    ASSERT_EQ_INT(-1, first_matching_variant_info(&v2_info));
    v2_info.interface_num = 4; v2_info.output_len = 33u;
    ASSERT_EQ_INT(-1, first_matching_variant_info(&v2_info));

    /* 6. Full-vendor audit regressions: leading 0x00 RID stripping + new UsagePage table routes */
    const uint8_t bragi_win[8] = {0x00, 0x01, 0x09, 0x02, 0x00, 0x52, 0x03, 0x00}; /* 850 -> 85% */
    uint16_t bragi_raw = 0;
    ASSERT_EQ_INT(1, octans_proto_parse_corsair_bragi(bragi_win, sizeof(bragi_win), &bragi_raw));
    ASSERT_EQ_INT(850, (int)bragi_raw);

    const uint8_t void_win[6] = {0x00, 0x64, 0x00, 77, 0xB1, 0x04};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_corsair_void_elite(void_win, sizeof(void_win), &r));
    ASSERT_EQ_INT(77, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    const uint8_t aerox_win[4] = {0x00, 0xD2, (uint8_t)(0x80u | 63u), 0};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_steelseries(aerox_win, sizeof(aerox_win), VAR_SS_AEROX, &r));
    ASSERT_EQ_INT(63, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    const uint8_t atk54_win[9] = {0x00, 0x08, 0x72, 0, 0, 0, 0x07, 0, 92};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_atk_54l15(atk54_win, sizeof(atk54_win), &r));
    ASSERT_EQ_INT(92, r.battery_percent);

    octans_hid_info_t f1 = {0};
    f1.vid = 0x3554u; f1.pid = 0xF502u; f1.interface_num = 1;
    f1.usage_page = 0xFF04u; f1.usage = 2u;
    f1.input_len = f1.output_len = 17u;
    ASSERT_EQ_INT((int)VAR_COMPX_A_OUTPUT, first_matching_variant_info(&f1));
    ASSERT_EQ_INT((int)VAR_ATK_MOUSEINFO, first_matching_variant(0x373Bu, 0x1020u, 0xFFA0u, 0x0002u, 1));
    ASSERT_EQ_INT((int)VAR_ATK_MOUSEINFO, first_matching_variant(0x373Bu, 0x1041u, 0xFF88u, 0x0088u, 1));
    ASSERT_EQ_INT((int)VAR_KB_ATK_EVISION, first_matching_variant(0x373Bu, 0x10B6u, 0xFFB2u, 0x0001u, 1));
    ASSERT_EQ_INT((int)VAR_KB_ATK_HFD, first_matching_variant(0x373Bu, 0x2050u, 0xFF60u, 0x0061u, 1));
    ASSERT_EQ_INT((int)VAR_KB_ATK_EVISION, first_matching_variant(0x373Bu, 0x1013u, 0xFF1Cu, 0x0092u, 1));
    ASSERT_EQ_INT((int)VAR_INDEP_AULA_KBD_AA, first_matching_variant(0x0C45u, 0xFEFCu, 0xFF80u, 0x0001u, 1));
    ASSERT_EQ_INT((int)VAR_KB_DURGOD_3123, first_matching_variant(0x3151u, 0x4013u, 0xFF55u, 0x0001u, 1));
    ASSERT_EQ_INT((int)VAR_RAPOO_VISION_AP, first_matching_variant(0x2E3Cu, 0x1234u, 0xFF00u, 0x0001u, 1));

    /* 7. Rapoo VT0 / VT_nrf54L Gen-2 Report ID 0x07 (Windows 19B prefixed, charging/full, cybercafe, routing) */
    const uint8_t vt0_win[19] = {
        0x07, 0x00, 0x02, 0x40, 0x06, 0x40, 0x06, /* RID=0x07, 2.4G, 1600 DPI */
        0x01, 85,                                  /* batStatus=1 (discharging), batPercent=85 */
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0xC0
    };
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_rapoo(vt0_win, sizeof(vt0_win), VAR_RAPOO_MOUSE_R7, &r));
    ASSERT_EQ_INT(85, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    ASSERT_EQ_INT(OCTANS_CONN_DONGLE_24G, r.conn);

    uint8_t vt0_chg[19];
    memcpy(vt0_chg, vt0_win, sizeof(vt0_chg));
    vt0_chg[1] = 0x02; /* wired */
    vt0_chg[7] = 0x02; /* charging */
    vt0_chg[8] = 64;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_rapoo(vt0_chg, sizeof(vt0_chg), VAR_RAPOO_MOUSE_R7, &r));
    ASSERT_EQ_INT(64, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    ASSERT_EQ_INT(OCTANS_CONN_WIRED, r.conn);

    vt0_chg[7] = 0x03; /* full */
    vt0_chg[8] = 100;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_rapoo(vt0_chg, sizeof(vt0_chg), VAR_RAPOO_MOUSE_R7, &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);

    vt0_chg[7] = 0x00; /* batStatus=0 unready frame must be rejected */
    ASSERT_EQ_INT(0, octans_proto_parse_rapoo(vt0_chg, sizeof(vt0_chg), VAR_RAPOO_MOUSE_R7, &r));

    const uint8_t vt0_cyber[12] = {0x07, 0xB0, 0x00, 0x01, 0x20, 0x03, 0x20, 0x03, 0x01, 71, 0, 0};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_rapoo(vt0_cyber, sizeof(vt0_cyber), VAR_RAPOO_MOUSE_R7, &r));
    ASSERT_EQ_INT(71, r.battery_percent);

    ASSERT_EQ_INT((int)VAR_RAPOO_MOUSE_R7, first_matching_variant(0x24AEu, 0x1410u, 0xFF00u, 0x0002u, 1));
    ASSERT_EQ_INT((int)VAR_RAPOO_MOUSE_R7, first_matching_variant(0x24AEu, 0x4610u, 0xFF00u, 0x0002u, 1));
    ASSERT_EQ_INT((int)VAR_RAPOO_MOUSE_R7, first_matching_variant(0x24AEu, 0x1420u, 0xFF00u, 0x0002u, 1));
    ASSERT_EQ_INT((int)VAR_RAPOO_MOUSE_R7, first_matching_variant(0x24AEu, 0x14A1u, 0xFF00u, 0x0002u, 1));
    ASSERT_EQ_INT((int)VAR_RAPOO_MOUSE_R7, first_matching_variant(0x24AEu, 0x144Au, 0xFF00u, 0x0002u, 1));
}

static void test_v120_edifier_hecate(void) {
    octans_proto_reading_t r;

    /* 1. HECATE Standard Headsets (0x35BB, 0xD0 wireless / 0xE0 wired) */
    uint8_t h_req[64];
    octans_proto_build_hecate_headset(0xD0u, 0x00u, h_req);
    ASSERT_EQ_INT(0xD0, h_req[0]);
    ASSERT_EQ_INT(0x35, h_req[1]);
    ASSERT_EQ_INT(0xBB, h_req[2]);
    ASSERT_EQ_INT(0x01, h_req[3]);
    ASSERT_EQ_INT(0x00, h_req[4]);

    /* Real hardware capture: G5 MAX online 100% discharging */
    const uint8_t h_on[16] = {0xD0, 0x35, 0xBB, 0x04, 0x00, 0x01, 0x64, 0x00};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_hecate_headset(h_on, sizeof(h_on), 0xD0u, &r));
    ASSERT_EQ_INT(1, r.valid);
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);

    /* Real hardware capture: G5 MAX docked/off (buf[5]=0 must report offline, never stale 100%) */
    const uint8_t h_off[16] = {0xD0, 0x35, 0xBB, 0x04, 0x00, 0x00, 0x64, 0x01};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_hecate_headset(h_off, sizeof(h_off), 0xD0u, &r));
    ASSERT_EQ_INT(0, r.valid);
    ASSERT_EQ_INT(1, r.offline);
    ASSERT_EQ_INT(OCTANS_PWR_OFFLINE, r.power_state);

    /* Charging (1) & Full (2) + Wired 0xE0 + cmd 0x01 */
    const uint8_t h_wired_chg[16] = {0xE0, 0x35, 0xBB, 0x04, 0x00, 0x01, 78, 0x01};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_hecate_headset(h_wired_chg, sizeof(h_wired_chg), 0xE0u, &r));
    ASSERT_EQ_INT(78, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    ASSERT_EQ_INT(OCTANS_CONN_WIRED, r.conn);

    const uint8_t h_full[16] = {0xD0, 0x35, 0xBB, 0x04, 0x00, 0x01, 100, 0x02};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_hecate_headset(h_full, sizeof(h_full), 0xD0u, &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);

    const uint8_t h_cmd1[16] = {0xD0, 0x35, 0xBB, 0x03, 0x01, 65, 0x00};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_hecate_headset(h_cmd1, sizeof(h_cmd1), 0xD0u, &r));
    ASSERT_EQ_INT(65, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);

    /* Reject LED RID 0xED and out-of-range battery */
    const uint8_t h_led[16] = {0xED, 0x35, 0xBB, 0x04, 0x00, 0x01, 80, 0x00};
    ASSERT_EQ_INT(0, octans_proto_parse_hecate_headset(h_led, sizeof(h_led), 0u, &r));
    const uint8_t h_badpct[16] = {0xD0, 0x35, 0xBB, 0x04, 0x00, 0x01, 105, 0x00};
    ASSERT_EQ_INT(0, octans_proto_parse_hecate_headset(h_badpct, sizeof(h_badpct), 0xD0u, &r));

    /* #62 G5 MAX wireless: connection mask and packed battery/charging from the native client. */
    uint8_t g5_max[64] = {0xD0u, 0x35u, 0xBBu, 8u, 0u, 5u, 0x80u | 73u};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_hecate_g5_max(g5_max, sizeof(g5_max), &r));
    ASSERT_EQ_INT(73, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    ASSERT_EQ_INT(0, r.offline);
    g5_max[5] = 2u;
    g5_max[7] = 45u;
    ASSERT_EQ_INT(0, octans_proto_parse_hecate_g5_max(g5_max, 7u, &r));
    ASSERT_EQ_INT(1, octans_proto_parse_hecate_g5_max(g5_max, sizeof(g5_max), &r));
    ASSERT_EQ_INT(45, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    g5_max[7] = 0xFFu;
    ASSERT_EQ_INT(0, octans_proto_parse_hecate_g5_max(g5_max, sizeof(g5_max), &r));
    octans_reading_init(&r);
    g5_max[5] = 4u;
    ASSERT_EQ_INT(1, octans_proto_parse_hecate_g5_max(g5_max, sizeof(g5_max), &r));
    ASSERT_TRUE(r.offline);
    ASSERT_EQ_INT(0, r.valid);
    g5_max[0] = 0x02u;
    ASSERT_EQ_INT(0, octans_proto_parse_hecate_g5_max(g5_max, sizeof(g5_max), &r));

    /* 2. HECATE TWS Earbuds (GX03 ULTRA 35BB:A217 & GX05 Master 35BB:A221) */
    const uint8_t tws_both[16] = {0xD0, 0x35, 0xBB, 0x08, 0x00, 0x03, 80, 65, 90};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_hecate_tws(tws_both, sizeof(tws_both), &r));
    ASSERT_EQ_INT(65, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);

    const uint8_t tws_chg[16] = {0xD0, 0x35, 0xBB, 0x08, 0x01, 0x03, (uint8_t)(0x80u | 90u), 70, 50};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_hecate_tws(tws_chg, sizeof(tws_chg), &r));
    ASSERT_EQ_INT(70, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    const uint8_t tws_single[16] = {0xD0, 0x35, 0xBB, 0x08, 0x00, 0x01, 55, 0xFF, 80};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_hecate_tws(tws_single, sizeof(tws_single), &r));
    ASSERT_EQ_INT(55, r.battery_percent);

    const uint8_t tws_off[16] = {0xD0, 0x35, 0xBB, 0x08, 0x00, 0x00, 0xFF, 0xFF, 80};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_hecate_tws(tws_off, sizeof(tws_off), &r));
    ASSERT_EQ_INT(0, r.valid);
    ASSERT_EQ_INT(1, r.offline);

    /* 3. HECATE G5M Pro (35BB:D00B Report 0x04) */
    uint8_t m04_req[64];
    octans_proto_build_hecate_mouse04(m04_req);
    ASSERT_EQ_INT(0x04, m04_req[0]);
    ASSERT_EQ_INT(0x1A, m04_req[3]);

    const uint8_t m04_dis[16] = {0x04, 0x00, 0x00, 0x1A, 0, 0, 0, 0, 82, 0x00};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_hecate_mouse04(m04_dis, sizeof(m04_dis), &r));
    ASSERT_EQ_INT(82, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);

    const uint8_t m04_chg[16] = {0x04, 0x00, 0x00, 0x1A, 0, 0, 0, 0, 44, 0x01};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_hecate_mouse04(m04_chg, sizeof(m04_chg), &r));
    ASSERT_EQ_INT(44, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    const uint8_t m04_full[16] = {0x04, 0x00, 0x00, 0x1A, 0, 0, 0, 0, 100, 0x02};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_hecate_mouse04(m04_full, sizeof(m04_full), &r));
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);

    const uint8_t m04_hb[16] = {0x04, 0xAA, 0x00, 0xAA, 0, 0, 0, 0, 50, 0x00};
    ASSERT_EQ_INT(0, octans_proto_parse_hecate_mouse04(m04_hb, sizeof(m04_hb), &r));
    const uint8_t m04_zero[16] = {0x04, 0x00, 0x00, 0x1A, 0, 0, 0, 0, 0, 0x00};
    ASSERT_EQ_INT(0, octans_proto_parse_hecate_mouse04(m04_zero, sizeof(m04_zero), &r));

    /* 4. EDIFIER / Huazai EC-Protocol (VID 0x2D99, 0xFF14:0x0001) */
    uint8_t ec_req[64];
    octans_proto_build_edifier_ec(0x65u, ec_req);
    ASSERT_EQ_INT(0x2E, ec_req[0]);
    ASSERT_EQ_INT(0xAA, ec_req[1]);
    ASSERT_EQ_INT(0xEC, ec_req[2]);
    ASSERT_EQ_INT(0x65, ec_req[3]);
    ASSERT_EQ_INT(0xFB, ec_req[6]);

    octans_proto_build_edifier_ec(0xD0u, ec_req);
    ASSERT_EQ_INT(0x66, ec_req[6]);
    octans_proto_build_edifier_ec(0xF2u, ec_req);
    ASSERT_EQ_INT(0x88, ec_req[6]);

    /* CM_65 encryption discovery */
    uint8_t ec_65[16] = {0x2F, 0xBB, 0xEC, 0x65, 0x00, 0x04, 0x01, 0x10, 0x00, 0x40, 0x00};
    uint32_t s65 = 0;
    for (size_t i = 1; i < 10; ++i) s65 += ec_65[i];
    ec_65[10] = (uint8_t)(s65 & 0xFFu);
    uint8_t enc_mode = 0;
    ASSERT_EQ_INT(1, octans_proto_parse_edifier_ec_enc(ec_65, sizeof(ec_65), &enc_mode));
    ASSERT_EQ_INT(0x10, enc_mode);

    /* Real hardware capture: Halo Space 2F BB EC D0 00 01 86 FE (+ stale tail bytes) -> 35% */
    const uint8_t halo_d0[16] = {0x2F, 0xBB, 0xEC, 0xD0, 0x00, 0x01, 0x86, 0xFE, 0xDE, 0xAD};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_edifier_ec(halo_d0, sizeof(halo_d0), 0x10u, &r));
    ASSERT_EQ_INT(35, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);

    /* Bad CRC rejected */
    uint8_t halo_bad[16];
    memcpy(halo_bad, halo_d0, sizeof(halo_bad));
    halo_bad[7] ^= 0x01u;
    ASSERT_EQ_INT(0, octans_proto_parse_edifier_ec(halo_bad, sizeof(halo_bad), 0x10u, &r));

    /* Plaintext (0x00) & Bitwise-NOT (0x30) + CM_F2 charging state */
    uint8_t ec_not[16] = {0x2F, 0xBB, 0xEC, 0xD0, 0x00, 0x01, (uint8_t)(~72u), 0x00};
    uint32_t sn = 0;
    for (size_t i = 1; i < 7; ++i) sn += ec_not[i];
    ec_not[7] = (uint8_t)(sn & 0xFFu);
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_edifier_ec(ec_not, sizeof(ec_not), 0x30u, &r));
    ASSERT_EQ_INT(72, r.battery_percent);

    uint8_t ec_f2[16] = {0x2F, 0xBB, 0xEC, 0xF2, 0x00, 0x06,
                         0x00 ^ 0xA5, 0xFF ^ 0xA5, 0xFF ^ 0xA5, 74 ^ 0xA5, 1 ^ 0xA5, 0x00 ^ 0xA5, 0x00};
    uint32_t sf2 = 0;
    for (size_t i = 1; i < 12; ++i) sf2 += ec_f2[i];
    ec_f2[12] = (uint8_t)(sf2 & 0xFFu);
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_edifier_ec(ec_f2, sizeof(ec_f2), 0x10u, &r));
    ASSERT_EQ_INT(74, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    /* 5. EDIFIER TempoHub KBM (VID 0x0E8D, 0xFF14:0x0001, CM_06) */
    uint8_t kbm_req[64];
    octans_proto_build_edifier_kbm(kbm_req);
    ASSERT_EQ_INT(0x2E, kbm_req[0]);
    ASSERT_EQ_INT(0xAA, kbm_req[1]);
    ASSERT_EQ_INT(0x01, kbm_req[2]);
    ASSERT_EQ_INT(0x06, kbm_req[3]);
    ASSERT_EQ_INT(0xB1, kbm_req[6]);

    uint8_t kbm_rep[16] = {0x2F, 0xBB, 0x01, 0x06, 0x00, 0x02, 0x01, 88, 0x00};
    uint32_t sk = 0;
    for (size_t i = 1; i < 8; ++i) sk += kbm_rep[i];
    kbm_rep[8] = (uint8_t)(sk & 0xFFu);
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_edifier_kbm(kbm_rep, sizeof(kbm_rep), &r));
    ASSERT_EQ_INT(88, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    kbm_rep[8] ^= 0xFFu;
    ASSERT_EQ_INT(0, octans_proto_parse_edifier_kbm(kbm_rep, sizeof(kbm_rep), &r));

    /* 6. Protocol Table Routing (No Collisions between CompX Mice, TWS & Headsets on 0x35BB) */
    ASSERT_EQ_INT((int)VAR_COMPX_A_OUTPUT, first_matching_variant(0x35BBu, 0xD3FBu, 0xFF02u, 0x0002u, 1));
    ASSERT_EQ_INT((int)VAR_COMPX_A_OUTPUT, first_matching_variant(0x35BBu, 0xD013u, 0xFF02u, 0x0002u, 1));
    ASSERT_EQ_INT((int)VAR_COMPX_A_OUTPUT, first_matching_variant(0x35BBu, 0xD017u, 0xFF02u, 0x0002u, 1));
    ASSERT_EQ_INT((int)VAR_COMPX_A_OUTPUT, first_matching_variant(0x35BBu, 0xD011u, 0xFF02u, 0x0002u, 1));
    ASSERT_EQ_INT((int)VAR_INDEP_HECATE_MOUSE_04, first_matching_variant(0x35BBu, 0xD00Bu, 0xFF1Cu, 0x0092u, 1));
    ASSERT_EQ_INT((int)VAR_INDEP_HECATE_HEADSET, first_matching_variant(0x35BBu, 0xA00Bu, 0xFF02u, 0x0002u, 3));
    ASSERT_EQ_INT((int)VAR_INDEP_HECATE_HEADSET, first_matching_variant(0x35BBu, 0xA228u, 0xFF02u, 0x0002u, 4));
    ASSERT_EQ_INT((int)VAR_INDEP_HECATE_HEADSET, first_matching_variant(0x35BBu, 0xA23Fu, 0xFF02u, 0x0002u, 4));
    ASSERT_EQ_INT((int)VAR_INDEP_HECATE_HEADSET, first_matching_variant(0x35BBu, 0xA239u, 0xFF02u, 0x0002u, 3));
    ASSERT_EQ_INT((int)VAR_INDEP_HECATE_HEADSET, first_matching_variant(0x35BBu, 0xA233u, 0xFF02u, 0x0002u, 4));
    ASSERT_EQ_INT((int)VAR_INDEP_HECATE_HEADSET, first_matching_variant(0x35BBu, 0xA235u, 0xFF02u, 0x0002u, 3));
    ASSERT_EQ_INT((int)VAR_INDEP_HECATE_TWS, first_matching_variant(0x35BBu, 0xA217u, 0xFF02u, 0x0002u, 4));
    ASSERT_EQ_INT((int)VAR_INDEP_HECATE_TWS, first_matching_variant(0x35BBu, 0xA221u, 0xFF02u, 0x0002u, 4));
    ASSERT_EQ_INT((int)VAR_INDEP_EDIFIER_EC, first_matching_variant(0x2D99u, 0xE049u, 0xFF14u, 0x0001u, 3));
    ASSERT_EQ_INT((int)VAR_INDEP_EDIFIER_EC, first_matching_variant(0x2D99u, 0xE057u, 0xFF14u, 0x0001u, 3));
    ASSERT_EQ_INT((int)VAR_INDEP_EDIFIER_KBM, first_matching_variant(0x0E8Du, 0x0001u, 0xFF14u, 0x0001u, 1));

    /* 7. Bytech 916 & 8815 (258A:0150/0233 2.4G 20B + VGN/RK wired 520B) */
    const uint8_t s98_wl_chg[20] = {0x13, 0x4A, 0x01, 0x00, 0x02, 72, 0x10};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_mchose_by(s98_wl_chg, sizeof(s98_wl_chg), 0, &r));
    ASSERT_EQ_INT(72, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    /* Reject request echo (byte 4 == 0x00) */
    const uint8_t s98_echo[20] = {0x13, 0x4A, 0x01, 0x00, 0x00, 72, 0x10};
    ASSERT_EQ_INT(0, octans_proto_parse_mchose_by(s98_echo, sizeof(s98_echo), 0, &r));

    /* Real hardware capture: VGN V98Pro V3 / Bytech916 wired 09 87 00 00 01 00 02 00 64 11 -> 100% FULL */
    const uint8_t by916_full[12] = {0x09, 0x87, 0x00, 0x00, 0x01, 0x00, 0x02, 0x00, 0x64, 0x11};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_mchose_by(by916_full, sizeof(by916_full), 1, &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);

    ASSERT_EQ_INT((int)VAR_KB_MCHOSE_BY, first_matching_variant(0x258Au, 0x0150u, 0xFF02u, 0x0002u, 1));
    ASSERT_EQ_INT((int)VAR_KB_MCHOSE_BY, first_matching_variant(0x258Au, 0x0233u, 0xFF02u, 0x0002u, 1));
    ASSERT_EQ_INT((int)VAR_KB_MCHOSE_BY, first_matching_variant(0x379Au, 0xA002u, 0xFF02u, 0x0002u, 1));
    ASSERT_EQ_INT((int)VAR_KB_MCHOSE_BY, first_matching_variant(0x258Au, 0x024Eu, 0xFF02u, 0x0001u, 1));
}

static void test_v123_mchose_qhw_glw_and_flydigi(void) {
    octans_proto_reading_t r;

    /* 1. MCHOSE QHW V3 Keyboards (G87 V3 / K87 V3 / G98 V3: UP=0xFF80:0x0001, Report 0x4D, flags=0x03) */
    uint8_t qhw_req32[32];
    octans_proto_build_mchose_qhw(0x0904u, 0x01u, qhw_req32, sizeof(qhw_req32));
    ASSERT_EQ_INT(0x4D, qhw_req32[0]);
    ASSERT_EQ_INT(0x01, qhw_req32[1]);
    ASSERT_EQ_INT(0x03, qhw_req32[2]);
    ASSERT_EQ_INT(0x00, qhw_req32[3]);
    ASSERT_EQ_INT(0x04, qhw_req32[4]);
    ASSERT_EQ_INT(0x09, qhw_req32[5]);
    ASSERT_EQ_INT(0x00, qhw_req32[6]);
    ASSERT_EQ_INT(0x01, qhw_req32[7]);
    ASSERT_EQ_INT(0x0F, qhw_req32[8]); /* 03 ^ 00 ^ 04 ^ 09 ^ 00 ^ 01 */

    uint8_t qhw_req64[64];
    octans_proto_build_mchose_qhw(0x0900u, 0x05u, qhw_req64, sizeof(qhw_req64));
    ASSERT_EQ_INT(0x4D, qhw_req64[0]);
    ASSERT_EQ_INT(0x03, qhw_req64[2]);
    ASSERT_EQ_INT(0x00, qhw_req64[4]);
    ASSERT_EQ_INT(0x09, qhw_req64[5]);
    ASSERT_EQ_INT(0x0F, qhw_req64[8]); /* 03 ^ 00 ^ 00 ^ 09 ^ 00 ^ 05 */

    /* QHW 0x0904 reply: discharging 85%, charging 62%, full 100% */
    uint8_t qhw_rep[32];
    memset(qhw_rep, 0, sizeof(qhw_rep));
    qhw_rep[0] = 0x4Du; qhw_rep[1] = 0x01u; qhw_rep[2] = 0x03u; qhw_rep[3] = 0x02u;
    qhw_rep[4] = 0x04u; qhw_rep[5] = 0x09u; qhw_rep[6] = 0x00u; qhw_rep[7] = 0x01u;
    qhw_rep[8] = 0x00u; qhw_rep[9] = 85u;
    qhw_rep[10] = octans_crc_xor(qhw_rep, 2u, 9u);
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_mchose_qhw(qhw_rep, sizeof(qhw_rep), 0x0904u, 0x01u, &r));
    ASSERT_EQ_INT(85, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);

    /* Unprefixed (no leading 0x4D) reply works too */
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_mchose_qhw(qhw_rep + 1, sizeof(qhw_rep) - 1u, 0x0904u, 0x01u, &r));
    ASSERT_EQ_INT(85, r.battery_percent);

    /* Charging & full */
    qhw_rep[8] = 0x01u; qhw_rep[9] = 62u;
    qhw_rep[10] = octans_crc_xor(qhw_rep, 2u, 9u);
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_mchose_qhw(qhw_rep, sizeof(qhw_rep), 0x0904u, 0x01u, &r));
    ASSERT_EQ_INT(62, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    qhw_rep[8] = 0x02u; qhw_rep[9] = 100u;
    qhw_rep[10] = octans_crc_xor(qhw_rep, 2u, 9u);
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_mchose_qhw(qhw_rep, sizeof(qhw_rep), 0x0904u, 0x01u, &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);

    /* Reject seq mismatch, bad XOR, and level=0 */
    ASSERT_EQ_INT(0, octans_proto_parse_mchose_qhw(qhw_rep, sizeof(qhw_rep), 0x0904u, 0x02u, &r));
    qhw_rep[10] ^= 0xFFu;
    ASSERT_EQ_INT(0, octans_proto_parse_mchose_qhw(qhw_rep, sizeof(qhw_rep), 0x0904u, 0x01u, &r));
    qhw_rep[9] = 0u;
    qhw_rep[10] = octans_crc_xor(qhw_rep, 2u, 9u);
    ASSERT_EQ_INT(0, octans_proto_parse_mchose_qhw(qhw_rep, sizeof(qhw_rep), 0x0904u, 0x01u, &r));

    /* QHW 0x0900 deviceInfo reply: wireless, wired, offline/asleep */
    uint8_t qhw_info[32];
    memset(qhw_info, 0, sizeof(qhw_info));
    qhw_info[0] = 0x4Du; qhw_info[1] = 0x01u; qhw_info[2] = 0x03u; qhw_info[3] = 13u;
    qhw_info[4] = 0x00u; qhw_info[5] = 0x09u; qhw_info[6] = 0x00u; qhw_info[7] = 0x02u;
    qhw_info[8] = 0x37u; qhw_info[9] = 0x38u; qhw_info[10] = 0x15u; qhw_info[11] = 0x10u;
    qhw_info[18] = 0x02u; /* wireless */
    qhw_info[19] = 0x00u; /* discharging */
    qhw_info[20] = 76u;
    qhw_info[21] = octans_crc_xor(qhw_info, 2u, 20u);
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_mchose_qhw(qhw_info, sizeof(qhw_info), 0x0900u, 0x02u, &r));
    ASSERT_EQ_INT(76, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_CONN_DONGLE_24G, r.conn);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);

    qhw_info[18] = 0x01u; qhw_info[19] = 0x01u; qhw_info[20] = 90u;
    qhw_info[21] = octans_crc_xor(qhw_info, 2u, 20u);
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_mchose_qhw(qhw_info, sizeof(qhw_info), 0x0900u, 0x02u, &r));
    ASSERT_EQ_INT(90, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_CONN_WIRED, r.conn);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    qhw_info[18] = 0x00u; /* offline/asleep */
    qhw_info[21] = octans_crc_xor(qhw_info, 2u, 20u);
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_mchose_qhw(qhw_info, sizeof(qhw_info), 0x0900u, 0x02u, &r));
    ASSERT_EQ_INT(1, r.asleep);
    ASSERT_EQ_INT(OCTANS_PWR_SLEEPING, r.power_state);

    /* QHW Protocol Table Routing */
    ASSERT_EQ_INT((int)VAR_KB_MCHOSE_QHW, first_matching_variant(0x3837u, 0x1015u, 0xFF80u, 0x0001u, 1));
    ASSERT_EQ_INT((int)VAR_KB_MCHOSE_QHW, first_matching_variant(0x3837u, 0x2029u, 0xFF80u, 0x0001u, 1));
    ASSERT_EQ_INT((int)VAR_KB_MCHOSE_QHW, first_matching_variant(0x3837u, 0x2023u, 0xFF80u, 0x0001u, 1));
    ASSERT_EQ_INT((int)VAR_KB_MCHOSE_QHW, first_matching_variant(0x3837u, 0x2025u, 0xFF80u, 0x0001u, 1));
    ASSERT_EQ_INT((int)VAR_KB_MCHOSE_QHW, first_matching_variant(0x3837u, 0x1017u, 0xFF80u, 0x0001u, 1));

    /* 2. MCHOSE GLW Keyboards (K99 V3 / G87 V2 8K / G75 V2 8K / K87S) */
    uint8_t glw_req65[65];
    octans_proto_build_mchose_glw(0x04u, 0u, 56u, 1, glw_req65, sizeof(glw_req65));
    ASSERT_EQ_INT(0x00, glw_req65[0]);
    ASSERT_EQ_INT(0x55, glw_req65[1]);
    ASSERT_EQ_INT(0x04, glw_req65[2]);
    ASSERT_EQ_INT(0x38, glw_req65[4]);
    ASSERT_EQ_INT(0x38, glw_req65[5]);

    uint8_t glw_req64[64];
    octans_proto_build_mchose_glw(0x05u, 64u, 56u, 0, glw_req64, sizeof(glw_req64));
    ASSERT_EQ_INT(0x55, glw_req64[0]);
    ASSERT_EQ_INT(0x05, glw_req64[1]);
    ASSERT_EQ_INT(0x78, glw_req64[3]); /* (56 + 64) & 0xFF */
    ASSERT_EQ_INT(0x38, glw_req64[4]);
    ASSERT_EQ_INT(0x40, glw_req64[5]);

    /* GLW active slot parser (permutation & direct) */
    uint8_t glw_slot_rep[64];
    memset(glw_slot_rep, 0, sizeof(glw_slot_rep));
    glw_slot_rep[0] = 0xAAu; glw_slot_rep[1] = 0x04u; glw_slot_rep[4] = 56u;
    glw_slot_rep[8] = 1u; /* active index 1 */
    glw_slot_rep[9] = 4u;
    glw_slot_rep[10] = 2u; glw_slot_rep[11] = 3u; glw_slot_rep[12] = 0u; glw_slot_rep[13] = 1u;
    glw_slot_rep[3] = octans_crc_sum_range(glw_slot_rep, 4u, 63u);
    uint8_t slot = 0xFFu;
    ASSERT_EQ_INT(1, octans_proto_parse_mchose_glw_slot(glw_slot_rep, sizeof(glw_slot_rep), &slot));
    ASSERT_EQ_INT(3, slot);

    glw_slot_rep[3] ^= 0x01u;
    ASSERT_EQ_INT(0, octans_proto_parse_mchose_glw_slot(glw_slot_rep, sizeof(glw_slot_rep), &slot));

    /* GLW battery block parser (discharging, charging, full, passive K87S) */
    uint8_t glw_bat[65];
    memset(glw_bat, 0, sizeof(glw_bat));
    glw_bat[0] = 0x00u; /* leading rid 0 */
    glw_bat[1] = 0xAAu; glw_bat[2] = 0x05u; glw_bat[5] = 56u; glw_bat[6] = 64u; /* offset 64 */
    glw_bat[9 + 32] = 83u; /* discharging 83% */
    glw_bat[4] = octans_crc_sum_range(glw_bat + 1, 4u, 63u);
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_mchose_glw(glw_bat, sizeof(glw_bat), 64u, &r));
    ASSERT_EQ_INT(83, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);

    /* Reject offset mismatch & bad checksum */
    ASSERT_EQ_INT(0, octans_proto_parse_mchose_glw(glw_bat, sizeof(glw_bat), 0u, &r));
    glw_bat[9 + 32] = 0x80u | 55u; /* charging 55% */
    glw_bat[4] = octans_crc_sum_range(glw_bat + 1, 4u, 63u);
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_mchose_glw(glw_bat, sizeof(glw_bat), 64u, &r));
    ASSERT_EQ_INT(55, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    glw_bat[9 + 32] = 0x80u | 100u; /* full 100% */
    glw_bat[4] = octans_crc_sum_range(glw_bat + 1, 4u, 63u);
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_mchose_glw(glw_bat, sizeof(glw_bat), 64u, &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);

    const uint8_t glw_k87s_push[8] = {0x00, 0xFA, 0xFB, 0x07, 76, 0x00, 0x00, 0x00};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_mchose_glw(glw_k87s_push, sizeof(glw_k87s_push), 0u, &r));
    ASSERT_EQ_INT(76, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);

    /* GLW Protocol Table Routing */
    ASSERT_EQ_INT((int)VAR_KB_MCHOSE_GLW, first_matching_variant(0x3837u, 0x3033u, 0x0001u, 0x0000u, 1));
    ASSERT_EQ_INT((int)VAR_KB_MCHOSE_GLW, first_matching_variant(0x3837u, 0x3033u, 0xFF31u, 0x0074u, 1));
    ASSERT_EQ_INT((int)VAR_KB_MCHOSE_GLW, first_matching_variant(0x3837u, 0x2020u, 0x0001u, 0x0000u, 1));
    ASSERT_EQ_INT((int)VAR_KB_MCHOSE_GLW, first_matching_variant(0x3837u, 0x2021u, 0x0001u, 0x0000u, 1));

    /* 3. Flydigi V2 Controllers (Apex 5 / Vader 5 Pro / Apex 6 on VID 0x37D7 UP=0xFFA0:0x0001) */
    uint8_t fd_req32[32];
    octans_proto_build_flydigi_v2(0x03u, 0x01u, 0x02u, fd_req32, sizeof(fd_req32));
    ASSERT_EQ_INT(0x03, fd_req32[0]);
    ASSERT_EQ_INT(0x5A, fd_req32[1]);
    ASSERT_EQ_INT(0xA5, fd_req32[2]);
    ASSERT_EQ_INT(0x01, fd_req32[3]);
    ASSERT_EQ_INT(0x02, fd_req32[4]);
    ASSERT_EQ_INT(0x00, fd_req32[5]);

    uint8_t fd_req33[33];
    octans_proto_build_flydigi_v2(0x00u, 0x01u, 0x02u, fd_req33, sizeof(fd_req33));
    ASSERT_EQ_INT(0x00, fd_req33[0]);
    ASSERT_EQ_INT(0x5A, fd_req33[1]);
    ASSERT_EQ_INT(0xA5, fd_req33[2]);

    /* Apex 5 numbered Input Report 0x04: dev_id=128, new_arch wireless (conn=1), 4/5 = 80% */
    uint8_t apex5_rep[32];
    memset(apex5_rep, 0, sizeof(apex5_rep));
    apex5_rep[0] = 0x04u;
    apex5_rep[1] = 0x5Au; apex5_rep[2] = 0xA5u; apex5_rep[3] = 0x01u;
    apex5_rep[6] = 128u;  /* p[5] = deviceID (Apex 5) */
    apex5_rep[7] = 1u;    /* p[6] = wireless under new_arch */
    apex5_rep[12] = 0x04u; /* p[11] = state 0 (discharging), step 4 (80%) */
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_flydigi_v2(apex5_rep, sizeof(apex5_rep), 0x2501u, 1, &r));
    ASSERT_EQ_INT(80, r.battery_percent);
    ASSERT_EQ_INT(1, r.is_estimated);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    ASSERT_EQ_INT(OCTANS_CONN_DONGLE_24G, r.conn);
    ASSERT_TRUE(wcscmp(r.name, L"Flydigi Apex 5") == 0);

    /* Apex 5 charging 60% & wired under new_arch (conn=0) */
    apex5_rep[7] = 0u;
    apex5_rep[12] = 0x13u; /* state 1 (charging), step 3 (60%) */
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_flydigi_v2(apex5_rep, sizeof(apex5_rep), 0x2501u, 1, &r));
    ASSERT_EQ_INT(60, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    ASSERT_EQ_INT(OCTANS_CONN_WIRED, r.conn);

    /* Apex 5 full (state=2 -> 100%) */
    apex5_rep[12] = 0x24u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_flydigi_v2(apex5_rep, sizeof(apex5_rep), 0x2501u, 0, &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);

    /* Vader 5 Pro unnumbered frame (starts directly with 5A A5 01): dev_id=130, old_arch wireless (conn=2) */
    uint8_t vader5_rep[32];
    memset(vader5_rep, 0, sizeof(vader5_rep));
    vader5_rep[0] = 0x5Au; vader5_rep[1] = 0xA5u; vader5_rep[2] = 0x01u;
    vader5_rep[5] = 130u;  /* Vader 5 Pro */
    vader5_rep[6] = 2u;    /* wireless under old_arch */
    vader5_rep[11] = 0x05u; /* 100% discharging */
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_flydigi_v2(vader5_rep, sizeof(vader5_rep), 0x2401u, 0, &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_CONN_DONGLE_24G, r.conn);
    ASSERT_TRUE(wcscmp(r.name, L"Flydigi Vader 5 Pro") == 0);

    /* Apex 6 (dev_id=149, x10 scaling: step=7 -> 70%) */
    uint8_t apex6_rep[32];
    memset(apex6_rep, 0, sizeof(apex6_rep));
    apex6_rep[0] = 0x5Au; apex6_rep[1] = 0xA5u; apex6_rep[2] = 0x01u;
    apex6_rep[5] = 149u;
    apex6_rep[11] = 0x07u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_flydigi_v2(apex6_rep, sizeof(apex6_rep), 0x2502u, 1, &r));
    ASSERT_EQ_INT(70, r.battery_percent);
    ASSERT_TRUE(wcscmp(r.name, L"Flydigi Apex 6") == 0);

    /* Reject echo (dev_id=0), out-of-range step (>5 on Apex 5), invalid state, 0xEF input stream */
    apex5_rep[6] = 0u;
    ASSERT_EQ_INT(0, octans_proto_parse_flydigi_v2(apex5_rep, sizeof(apex5_rep), 0x2501u, 1, &r));
    apex5_rep[6] = 128u;
    apex5_rep[12] = 0x06u; /* step 6 invalid on Apex 5 */
    ASSERT_EQ_INT(0, octans_proto_parse_flydigi_v2(apex5_rep, sizeof(apex5_rep), 0x2501u, 1, &r));
    apex5_rep[12] = 0x35u; /* state 3 invalid */
    ASSERT_EQ_INT(0, octans_proto_parse_flydigi_v2(apex5_rep, sizeof(apex5_rep), 0x2501u, 1, &r));
    apex5_rep[3] = 0xEFu; /* normal joystick stream */
    apex5_rep[12] = 0x04u;
    ASSERT_EQ_INT(0, octans_proto_parse_flydigi_v2(apex5_rep, sizeof(apex5_rep), 0x2501u, 1, &r));

    /* Flydigi V2 Protocol Table Routing (0xFFA0 and byte-swapped 0xA0FF) */
    ASSERT_EQ_INT((int)VAR_INDEP_FLYDIGI_V2, first_matching_variant(0x37D7u, 0x2501u, 0xFFA0u, 0x0001u, 2));
    ASSERT_EQ_INT((int)VAR_INDEP_FLYDIGI_V2, first_matching_variant(0x37D7u, 0x2401u, 0xFFA0u, 0x0001u, 1));
    ASSERT_EQ_INT((int)VAR_INDEP_FLYDIGI_V2, first_matching_variant(0x37D7u, 0x2502u, 0xFFA0u, 0x0001u, 1));
    ASSERT_EQ_INT((int)VAR_INDEP_FLYDIGI_V2, first_matching_variant(0x37D7u, 0x2599u, 0xA0FFu, 0x0001u, 1));
}

static void test_v124_rog_kb_and_kind_infer(void) {
    octans_proto_reading_t r;

    /* 1. ASUS ROG Standalone Wireless Keyboards (Scope RX TKL 1A07, Claymore II, Azoth, Falchion, Scope II 96) */
    uint8_t rog_req[65];
    octans_proto_build_rog_kb(0x00u, rog_req, sizeof(rog_req));
    ASSERT_EQ_INT(0x00, rog_req[0]);
    ASSERT_EQ_INT(0x12, rog_req[1]);
    ASSERT_EQ_INT(0x01, rog_req[2]);
    ASSERT_EQ_INT(0x00, rog_req[3]);

    /* Strix Scope RX TKL (0B05:1A07): 65B prefixed response [1]=12 [2]=01 [6]=78% [9]=0 discharging */
    uint8_t rog_rep[65];
    memset(rog_rep, 0, sizeof(rog_rep));
    rog_rep[0] = 0x00u; rog_rep[1] = 0x12u; rog_rep[2] = 0x01u;
    rog_rep[6] = 78u; rog_rep[9] = 0u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_rog_kb(rog_rep, sizeof(rog_rep), 0x1A07u, &r));
    ASSERT_EQ_INT(OCTANS_DEV_KEYBOARD, r.kind);
    ASSERT_EQ_INT(78, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);

    /* Unprefixed 64B response (hidapi style): [0]=12 [1]=01 [5]=54% [8]=1 charging */
    rog_rep[6] = 54u; rog_rep[9] = 1u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_rog_kb(rog_rep + 1, sizeof(rog_rep) - 1u, 0x1A07u, &r));
    ASSERT_EQ_INT(54, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    /* Full battery */
    rog_rep[6] = 100u; rog_rep[9] = 1u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_rog_kb(rog_rep, sizeof(rog_rep), 0x1A07u, &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);

    /* Reject FF AA error/asleep & standby 0% discharging */
    uint8_t rog_err[65];
    memset(rog_err, 0, sizeof(rog_err));
    rog_err[0] = 0x00u; rog_err[1] = 0xFFu; rog_err[2] = 0xAAu;
    ASSERT_EQ_INT(0, octans_proto_parse_rog_kb(rog_err, sizeof(rog_err), 0x1A07u, &r));
    rog_rep[6] = 0u; rog_rep[9] = 0u;
    ASSERT_EQ_INT(0, octans_proto_parse_rog_kb(rog_rep, sizeof(rog_rep), 0x1A07u, &r));

    /* Falchion family (193E): [6]=7 (0..10 gauge), [11]=73 actual percentage */
    uint8_t fal_rep[65];
    memset(fal_rep, 0, sizeof(fal_rep));
    fal_rep[0] = 0x00u; fal_rep[1] = 0x12u; fal_rep[2] = 0x01u;
    fal_rep[6] = 7u; fal_rep[9] = 0u; fal_rep[11] = 73u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_rog_kb(fal_rep, sizeof(fal_rep), 0x193Eu, &r));
    ASSERT_EQ_INT(73, r.battery_percent);

    /* Falchion RX LP paired over OMNI (0B05:1ACE, reportId 0x02) */
    fal_rep[0] = 0x02u; fal_rep[6] = 8u; fal_rep[11] = 84u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_rog(fal_rep, 64u, VAR_ROG_OMNI_KB, &r));
    ASSERT_EQ_INT(84, r.battery_percent);

    /* Protocol Table Routing for ROG RX TKL + siblings (no collision with OMNI or Mouse) */
    ASSERT_EQ_INT((int)VAR_ROG_KB_1201, first_matching_variant(0x0B05u, 0x1A07u, 0xFF00u, 0x0001u, 1));
    ASSERT_EQ_INT((int)VAR_ROG_KB_1201, first_matching_variant(0x0B05u, 0x1A07u, 0xFF00u, 0x0001u, 0));
    ASSERT_EQ_INT((int)VAR_ROG_KB_1201, first_matching_variant(0x0B05u, 0x1A07u, 0xFF01u, 0x0001u, 2));
    ASSERT_EQ_INT((int)VAR_ROG_KB_1201, first_matching_variant(0x0B05u, 0x196Bu, 0xFF00u, 0x0001u, 1));
    ASSERT_EQ_INT((int)VAR_ROG_KB_1201, first_matching_variant(0x0B05u, 0x1AAEu, 0xFF00u, 0x0001u, 1));
    ASSERT_EQ_INT((int)VAR_ROG_KB_1201, first_matching_variant(0x0B05u, 0x1B78u, 0xFF00u, 0x0001u, 1));
    ASSERT_EQ_INT((int)VAR_ROG_KB_1201, first_matching_variant(0x0B05u, 0x1A85u, 0xFF00u, 0x0001u, 1));
    ASSERT_EQ_INT((int)VAR_ROG_KB_1201, first_matching_variant(0x0B05u, 0x1B3Fu, 0xFF00u, 0x0001u, 1));
    ASSERT_EQ_INT((int)VAR_ROG_KB_1201, first_matching_variant(0x0B05u, 0x193Eu, 0xFF00u, 0x0001u, 1));
    ASSERT_EQ_INT((int)VAR_ROG_KB_1201, first_matching_variant(0x0B05u, 0x1B04u, 0xFF00u, 0x0001u, 1));
    ASSERT_EQ_INT((int)VAR_ROG_OMNI_KB, first_matching_variant(0x0B05u, 0x1ACEu, 0xFF00u, 0x0002u, 2));
    ASSERT_EQ_INT((int)VAR_ROG_OMNI_RX, first_matching_variant(0x0B05u, 0x1ACEu, 0xFF01u, 0x0003u, 2));
    ASSERT_EQ_INT((int)VAR_ROG_DIRECT_1207, first_matching_variant(0x0B05u, 0x1999u, 0xFF00u, 0x0001u, 0));
    ASSERT_EQ_INT((int)VAR_ROG_KB_1201, first_matching_variant(0x0B05u, 0x1999u, 0xFF00u, 0x0001u, 1));

    /* 2. Smart Mouse-vs-Keyboard Kind Inference (fixes ODM mice like MONKA misclassified as keyboard) */
    octans_hid_info_t mouse_ifaces[3];
    memset(mouse_ifaces, 0, sizeof(mouse_ifaces));
    strcpy(mouse_ifaces[0].group_key, "vid_3151&pid_5010&abc");
    mouse_ifaces[0].usage_page = 0x0001u; mouse_ifaces[0].usage = 0x0006u; mouse_ifaces[0].interface_num = 1; /* macro KB first! */
    strcpy(mouse_ifaces[1].group_key, "vid_3151&pid_5010&abc");
    mouse_ifaces[1].usage_page = 0xFF00u; mouse_ifaces[1].usage = 0x0001u; mouse_ifaces[1].interface_num = 2; /* vendor ctrl */
    strcpy(mouse_ifaces[2].group_key, "vid_3151&pid_5010&abc");
    mouse_ifaces[2].usage_page = 0x0001u; mouse_ifaces[2].usage = 0x0002u; mouse_ifaces[2].interface_num = 0; /* primary mouse on MI_00 */
    ASSERT_EQ_INT((int)OCTANS_DEV_MOUSE, (int)octans_infer_kind_from_group(&mouse_ifaces[1], mouse_ifaces, 3));

    /* Explicit product name "MONKA M1 Wireless Mouse" overrides ambiguous HID collections */
    octans_hid_info_t monka_named[2];
    memset(monka_named, 0, sizeof(monka_named));
    strcpy(monka_named[0].group_key, "vid_320f&pid_1234&xyz");
    wcscpy(monka_named[0].product, L"MONKA M1 Wireless Mouse");
    monka_named[0].usage_page = 0x0001u; monka_named[0].usage = 0x0006u; monka_named[0].interface_num = 0;
    strcpy(monka_named[1].group_key, "vid_320f&pid_1234&xyz");
    monka_named[1].usage_page = 0xFFE7u; monka_named[1].usage = 0x0001u; monka_named[1].interface_num = 1;
    ASSERT_EQ_INT((int)OCTANS_DEV_MOUSE, (int)octans_infer_kind_from_group(&monka_named[1], monka_named, 2));

    /* Gaming keyboard with MI_00 KB + MI_01 mouse macro collection still infers KEYBOARD */
    octans_hid_info_t kb_ifaces[3];
    memset(kb_ifaces, 0, sizeof(kb_ifaces));
    strcpy(kb_ifaces[0].group_key, "vid_258a&pid_0150&kb1");
    kb_ifaces[0].usage_page = 0x0001u; kb_ifaces[0].usage = 0x0002u; kb_ifaces[0].interface_num = 1; /* mouse macro first */
    strcpy(kb_ifaces[1].group_key, "vid_258a&pid_0150&kb1");
    kb_ifaces[1].usage_page = 0x0001u; kb_ifaces[1].usage = 0x0006u; kb_ifaces[1].interface_num = 0; /* primary KB on MI_00 */
    strcpy(kb_ifaces[2].group_key, "vid_258a&pid_0150&kb1");
    kb_ifaces[2].usage_page = 0xFF02u; kb_ifaces[2].usage = 0x0002u; kb_ifaces[2].interface_num = 1;
    ASSERT_EQ_INT((int)OCTANS_DEV_KEYBOARD, (int)octans_infer_kind_from_group(&kb_ifaces[2], kb_ifaces, 3));
}

static void test_rog_pelta_status(void) {
    uint8_t reply[64] = {0xCCu, 0x12u, 0x07u, 0, 0, 5, 52u};
    octans_proto_reading_t reading;
    octans_reading_init(&reading);
    ASSERT_EQ_INT(1, octans_proto_parse_rog_pelta(reply, sizeof(reply), 0x07u, &reading));
    ASSERT_EQ_INT(1, reading.valid);
    ASSERT_EQ_INT(52, reading.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_UNKNOWN, reading.power_state);
    ASSERT_EQ_INT(0, octans_proto_parse_rog_pelta(reply, sizeof(reply), 0x08u, &reading));

    reply[2] = 0x08u;
    reply[5] = 1u;
    ASSERT_EQ_INT(1, octans_proto_parse_rog_pelta(reply, sizeof(reply), 0x08u, &reading));
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, reading.power_state);
    reading.battery_percent = 100;
    ASSERT_EQ_INT(1, octans_proto_parse_rog_pelta(reply, sizeof(reply), 0x08u, &reading));
    ASSERT_EQ_INT(OCTANS_PWR_FULL, reading.power_state);
    reply[5] = 0u;
    ASSERT_EQ_INT(1, octans_proto_parse_rog_pelta(reply, sizeof(reply), 0x08u, &reading));
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, reading.power_state);
    reply[5] = 2u;
    ASSERT_EQ_INT(0, octans_proto_parse_rog_pelta(reply, sizeof(reply), 0x08u, &reading));
    ASSERT_EQ_INT(0, octans_proto_parse_rog_pelta(reply, sizeof(reply) - 1u, 0x08u, &reading));

    octans_reading_init(&reading);
    reply[2] = 0x07u;
    reply[5] = 5u;
    reply[6] = 0xFEu;
    ASSERT_EQ_INT(1, octans_proto_parse_rog_pelta(reply, sizeof(reply), 0x07u, &reading));
    ASSERT_EQ_INT(-1, reading.battery_percent);
    reply[6] = 101u;
    ASSERT_EQ_INT(0, octans_proto_parse_rog_pelta(reply, sizeof(reply), 0x07u, &reading));
    reply[4] = 1u;
    reply[6] = 52u;
    ASSERT_EQ_INT(0, octans_proto_parse_rog_pelta(reply, sizeof(reply), 0x07u, &reading));
    reply[4] = 0u;

    octans_reading_init(&reading);
    reply[5] = 0xFFu;
    reply[6] = 0xAAu;
    ASSERT_EQ_INT(1, octans_proto_parse_rog_pelta(reply, sizeof(reply), 0x07u, &reading));
    ASSERT_EQ_INT(1, reading.asleep);
    ASSERT_EQ_INT(0, reading.valid);
    octans_reading_init(&reading);
    reply[1] = 0xFFu;
    reply[2] = 0xAAu;
    ASSERT_EQ_INT(1, octans_proto_parse_rog_pelta(reply, sizeof(reply), 0x07u, &reading));
    ASSERT_EQ_INT(OCTANS_PWR_SLEEPING, reading.power_state);

    octans_hid_info_t info = {
        .vid = 0x0B05u, .pid = 0x1B84u, .usage_page = 0xFF00u, .usage = 1u,
        .interface_num = 3, .input_len = 64u, .output_len = 64u
    };
    ASSERT_EQ_INT(VAR_INDEP_ROG_PELTA, first_matching_variant_info(&info));
    ASSERT_EQ_INT(1, octans_proto_skip_generic_iface(&info));
    info.interface_num = 2;
    ASSERT_TRUE(first_matching_variant_info(&info) != VAR_INDEP_ROG_PELTA);
    info.interface_num = 3;
    info.output_len = 65u;
    ASSERT_TRUE(first_matching_variant_info(&info) != VAR_INDEP_ROG_PELTA);
    info.output_len = 64u;
    info.pid = 0x1B82u;
    ASSERT_TRUE(first_matching_variant_info(&info) != VAR_INDEP_ROG_PELTA);
    info.pid = 0x18D6u;
    ASSERT_EQ_INT(VAR_ROG_AVNERA_HS, first_matching_variant_info(&info));
}

/* ROG Cetra Open Wireless (0B05:1CAC) on the SpeedNova 2.4G USB-C dongle.
 * Protocol from the official Gear Link device bundle (pid 7340, v1.00.46):
 * FF00:0001, Report ID 0xCC, get 0x12, battery key 0x12 (L/R/case), charging key 0x11. */
static void test_rog_cetra_open_wireless_status(void) {
    octans_proto_reading_t r;
    uint8_t frame[64];

    octans_hid_info_t info = {
        .vid = 0x0B05u, .pid = 0x1CACu, .usage_page = 0xFF00u, .usage = 1u,
        .interface_num = 3, .input_len = 64u, .output_len = 64u
    };
    ASSERT_EQ_INT(VAR_INDEP_ROG_CETRA_OW, first_matching_variant_info(&info));
    info.usage_page = 0xFF13u;
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));
    info.usage_page = 0xFF00u;
    info.input_len = 62u; info.output_len = 62u;
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));

    info.input_len = info.output_len = 64;
    info.interface_num = 2;
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));
    info.interface_num = 3;
    info.feature_len = 64;
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));
    ASSERT_TRUE(octans_proto_skip_generic_iface(&info));

    /* Builder: Report ID 0xCC, command.get 0x12, key in [2], rest zero. */
    octans_proto_build_rog_cetra(0x12u, frame);
    ASSERT_EQ_INT(0xCC, frame[0]);
    ASSERT_EQ_INT(0x12, frame[1]);
    ASSERT_EQ_INT(0x12, frame[2]);
    ASSERT_EQ_INT(0, frame[63]);
    octans_proto_build_rog_cetra(0x11u, frame);
    ASSERT_EQ_INT(0x11, frame[2]);

    /* Live hardware reply 2026-12-22: left 0x4C=76, right 0x4B=75, case 0x63=99 -> min 75. */
    const uint8_t live[10] = {0xCC, 0x12, 0x12, 0x00, 0x00, 0x4C, 0x4B, 0x63, 0x00, 0x00};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_rog_cetra(live, sizeof(live), &r));
    ASSERT_EQ_INT(75, r.battery_percent);
    ASSERT_EQ_INT(76, r.battery_left);
    ASSERT_EQ_INT(75, r.battery_right);
    ASSERT_EQ_INT(99, r.battery_case);
    ASSERT_EQ_INT(1, r.battery_parts);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    ASSERT_EQ_INT(OCTANS_DEV_EARBUDS, r.kind);
    ASSERT_EQ_INT(1, r.valid);

    /* Notify push CC 22 12 uses the same offsets (live CC 22 12 00 00 4C 4A 63 -> min 74). */
    const uint8_t note[8] = {0xCC, 0x22, 0x12, 0x00, 0x00, 0x4C, 0x4A, 0x63};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_rog_cetra(note, sizeof(note), &r));
    ASSERT_EQ_INT(74, r.battery_percent);

    /* Single earbud alive: 0 / >100 is "not reported" for that side. */
    const uint8_t left_only[8] = {0xCC, 0x12, 0x12, 0x00, 0x00, 0x50, 0x00, 0x63};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_rog_cetra(left_only, sizeof(left_only), &r));
    ASSERT_EQ_INT(80, r.battery_percent);
    ASSERT_EQ_INT(80, r.battery_left);
    ASSERT_EQ_INT(-1, r.battery_right);
    ASSERT_EQ_INT(99, r.battery_case);
    const uint8_t right_only[8] = {0xCC, 0x12, 0x12, 0x00, 0x00, 0xFF, 0x30, 0x00};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_rog_cetra(right_only, sizeof(right_only), &r));
    ASSERT_EQ_INT(48, r.battery_percent);
    ASSERT_EQ_INT(-1, r.battery_left);
    ASSERT_EQ_INT(48, r.battery_right);
    ASSERT_EQ_INT(-1, r.battery_case);

    /* Error replies must not mark a live device asleep. */
    const uint8_t asleep_hdr[8] = {0xCC, 0xFF, 0xAA, 0x12, 0x12, 0x00, 0x00, 0x00};
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_rog_cetra(asleep_hdr, sizeof(asleep_hdr), &r));
    ASSERT_EQ_INT(0, r.asleep);
    const uint8_t asleep_mid[8] = {0xCC, 0x12, 0x12, 0x00, 0x00, 0xFF, 0xAA, 0x00};
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_rog_cetra(asleep_mid, sizeof(asleep_mid), &r));
    const uint8_t none_reported[8] = {0xCC, 0x12, 0x12, 0x00, 0x00, 0x00, 0x00, 0x63};
    octans_reading_init(&r);
    ASSERT_EQ_INT(2, octans_proto_parse_rog_cetra(none_reported, sizeof(none_reported), &r));
    ASSERT_EQ_INT(1, r.asleep);

    /* Unrelated frames are rejected (12 01 connection, wrong Report ID). */
    const uint8_t conn[8] = {0xCC, 0x12, 0x01, 0x00, 0x00, 0x03, 0x00, 0x00};
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_rog_cetra(conn, sizeof(conn), &r));
    const uint8_t wrong_rid[8] = {0x12, 0x12, 0x12, 0x00, 0x00, 0x4C, 0x4B, 0x63};
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_rog_cetra(wrong_rid, sizeof(wrong_rid), &r));

    /* Charging status: mask bit0 left, bit1 right; case charging only when [6] == 1. */
    uint8_t mask = 0xFF, cbox = 0xFF;
    const uint8_t chg_idle[8] = {0xCC, 0x12, 0x11, 0x00, 0x00, 0x00, 0xFF, 0x00};
    ASSERT_EQ_INT(1, octans_proto_parse_rog_cetra_charge(chg_idle, sizeof(chg_idle), &mask, &cbox));
    ASSERT_EQ_INT(0, mask);
    ASSERT_EQ_INT(0, cbox);
    const uint8_t chg_both[8] = {0xCC, 0x12, 0x11, 0x00, 0x00, 0x03, 0x01, 0x00};
    ASSERT_EQ_INT(1, octans_proto_parse_rog_cetra_charge(chg_both, sizeof(chg_both), &mask, &cbox));
    ASSERT_EQ_INT(3, mask);
    ASSERT_EQ_INT(1, cbox);
    const uint8_t chg_note[8] = {0xCC, 0x22, 0x11, 0x00, 0x00, 0x02, 0x00, 0x00};
    ASSERT_EQ_INT(1, octans_proto_parse_rog_cetra_charge(chg_note, sizeof(chg_note), &mask, &cbox));
    ASSERT_EQ_INT(2, mask);
    ASSERT_EQ_INT(0, cbox);
    const uint8_t chg_bad[8] = {0xCC, 0x12, 0x11, 0x00, 0x00, 0xFF, 0x00, 0x00};
    ASSERT_EQ_INT(0, octans_proto_parse_rog_cetra_charge(chg_bad, sizeof(chg_bad), &mask, &cbox));
    const uint8_t chg_wrongkey[8] = {0xCC, 0x12, 0x12, 0x00, 0x00, 0x01, 0x00, 0x00};
    ASSERT_EQ_INT(0, octans_proto_parse_rog_cetra_charge(chg_wrongkey, sizeof(chg_wrongkey), &mask, &cbox));
}

static void test_v128_legion_m6x_and_vxe75v2(void) {
    octans_proto_reading_t r;

    /* 1. VGN VXE75 V2 / EVision 0x04 0x1A parser & table matching */
    ASSERT_EQ_INT((int)VAR_KB_ATK_EVISION, first_matching_variant(0x320Fu, 0x5088u, 0xFF1Cu, 0x0092u, 1));
    ASSERT_EQ_INT((int)VAR_KB_ATK_EVISION, first_matching_variant(0x320Fu, 0x5055u, 0xFF1Cu, 0x0092u, 1));

    uint8_t vxe_rep[64] = {0x04, 0x01, 0x00, 0x1A, 0x00, 0x00, 0x00, 0x00, 82, 0x00};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_keyboard(vxe_rep, 64, VAR_KB_ATK_EVISION, 0x0001u, &r));
    ASSERT_EQ_INT(82, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);

    /* Wrong sequence ID rejected */
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_keyboard(vxe_rep, 64, VAR_KB_ATK_EVISION, 0x0002u, &r));

    /* All-zero uninitialized battery+state rejected */
    uint8_t vxe_zero[64] = {0x04, 0x01, 0x00, 0x1A, 0x00, 0x00, 0x00, 0x00, 0, 0x00};
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_keyboard(vxe_zero, 64, VAR_KB_ATK_EVISION, 0x0001u, &r));

    /* Real 320F:5088 capture: 04 01 7b 1a 00 00 00 00 3c 01 -> 60% charging; 3e 00 -> 62% discharging */
    uint8_t vxe_real_chg[64] = {0x04, 0x01, 0x7B, 0x1A, 0x00, 0x00, 0x00, 0x00, 0x3C, 0x01};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_keyboard(vxe_real_chg, 64, VAR_KB_ATK_EVISION, 0x7B01u, &r));
    ASSERT_EQ_INT(60, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    uint8_t vxe_real_dis[64] = {0x04, 0x01, 0x7C, 0x1A, 0x00, 0x00, 0x00, 0x00, 0x3E, 0x00};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_keyboard(vxe_real_dis, 64, VAR_KB_ATK_EVISION, 0x7C01u, &r));
    ASSERT_EQ_INT(62, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);

    /* EVision fallback variants: cmd=0x00 echo, zeroed req id, full state=3, and 0xFF error rejected */
    uint8_t vxe_cmd0[64] = {0x04, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 95, 0x03};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_keyboard(vxe_cmd0, 64, VAR_KB_ATK_EVISION, 0x0001u, &r));
    ASSERT_EQ_INT(95, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);

    uint8_t vxe_err[64] = {0x04, 0x01, 0x00, 0xFF, 0x00, 0x00, 0x00, 0x00, 50, 0x00};
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_keyboard(vxe_err, 64, VAR_KB_ATK_EVISION, 0x0001u, &r));

    /* Lofree Hyzen: both cmd 0x1A and cmd 0x00 replies */
    uint8_t lf_rep[32] = {0x04, 0x00, 0x00, 0x1A, 0x00, 0x00, 0x00, 0x00, 74, 0x00};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_keyboard(lf_rep, 32, VAR_KB_LOFREE_HYZEN, 0u, &r));
    ASSERT_EQ_INT(74, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);

    lf_rep[3] = 0x00u; lf_rep[8] = 91u; lf_rep[9] = 0x01u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_keyboard(lf_rep, 32, VAR_KB_LOFREE_HYZEN, 0u, &r));
    ASSERT_EQ_INT(91, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    /* 2. Lenovo Legion M6X Series (0x17EF:0x61DA/DB/DD/DE/62DD/62DE) */
    const uint16_t m6x_pids[6] = {0x61DAu, 0x61DBu, 0x61DDu, 0x61DEu, 0x62DDu, 0x62DEu};
    for (size_t i = 0; i < 6; ++i) {
        ASSERT_EQ_INT((int)VAR_INDEP_LENOVO_M6X, first_matching_variant(0x17EFu, m6x_pids[i], 0x0001u, 0x0000u, 2));
        /* Must NEVER hijack system-exclusive mouse (0001:0002) or keyboard (0001:0006) */
        ASSERT_EQ_INT(-1, first_matching_variant(0x17EFu, m6x_pids[i], 0x0001u, 0x0002u, 0));
        ASSERT_EQ_INT(-1, first_matching_variant(0x17EFu, m6x_pids[i], 0x0001u, 0x0006u, 1));
    }
    /* VoIP Headset 17EF:A07D still routes to VAR_INDEP_LENOVO_VOIP */
    ASSERT_EQ_INT((int)VAR_INDEP_LENOVO_VOIP, first_matching_variant(0x17EFu, 0xA07Du, 0xFF00u, 0x0001u, 0));

    /* 33-byte Windows-buffered 0x10 GET_INFO reply: charging 87% online */
    uint8_t m6x_win[33] = {0};
    m6x_win[0] = 0x00u; m6x_win[1] = 0x10u; m6x_win[2] = 0x00u;
    m6x_win[13] = 0x01u; /* charge */
    m6x_win[14] = 87u;   /* battery */
    m6x_win[15] = 0x01u; /* connect */
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_lenovo_m6x(m6x_win, sizeof(m6x_win), &r));
    ASSERT_EQ_INT(1, r.valid);
    ASSERT_EQ_INT(87, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    /* 32-byte raw 0x10 GET_INFO reply: discharging 64% online */
    uint8_t m6x_raw[32] = {0};
    m6x_raw[0] = 0x10u; m6x_raw[1] = 0x00u;
    m6x_raw[12] = 0x00u; m6x_raw[13] = 64u; m6x_raw[14] = 0x01u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_lenovo_m6x(m6x_raw, sizeof(m6x_raw), &r));
    ASSERT_EQ_INT(1, r.valid);
    ASSERT_EQ_INT(64, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);

    /* 33-byte 0x10 offline/asleep (connect=0) */
    m6x_win[15] = 0x00u; m6x_win[14] = 0u; m6x_win[13] = 0u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_lenovo_m6x(m6x_win, sizeof(m6x_win), &r));
    ASSERT_EQ_INT(0, r.valid);
    ASSERT_EQ_INT(1, r.asleep);
    ASSERT_EQ_INT(OCTANS_PWR_SLEEPING, r.power_state);

    /* 33-byte 0xC0 passive notification: full 73% */
    uint8_t m6x_c0[33] = {0};
    m6x_c0[0] = 0x00u; m6x_c0[1] = 0xC0u; m6x_c0[2] = 0x01u; m6x_c0[3] = 73u; m6x_c0[4] = 0x02u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_lenovo_m6x(m6x_c0, sizeof(m6x_c0), &r));
    ASSERT_EQ_INT(1, r.valid);
    ASSERT_EQ_INT(73, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);

    /* 33-byte 0xC2 DPI notification must be ignored */
    uint8_t m6x_c2[33] = {0};
    m6x_c2[0] = 0x00u; m6x_c2[1] = 0xC2u; m6x_c2[2] = 0x26u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_lenovo_m6x(m6x_c2, sizeof(m6x_c2), &r));

    /* Real Legion M6X S 2.4G capture from m6x-toolkit (33B Windows buffer): 75% discharging */
    uint8_t m6x_real[33] = {
        0x00u,
        0x10u, 0x00u, 0x01u, 0x0Bu, 0x4Du, 0x36u, 0x30u, 0x33u,
        0x14u, 0x03u, 0x11u, 0x01u, 0x00u, 0x4Bu, 0x01u
    };
    m6x_real[32] = 0x5Bu;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_lenovo_m6x(m6x_real, sizeof(m6x_real), &r));
    ASSERT_EQ_INT(1, r.valid);
    ASSERT_EQ_INT(75, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
}

static void test_tier1_verified_brands(void) {
    octans_proto_reading_t r;

    /* 1. Inphic In9 Pro (1D57:FA65) & Attack Shark R1 (0x10) / X3 Max (0x4E) Beken fixes */
    ASSERT_EQ_INT((int)VAR_INDEP_BEKEN_PUSH, first_matching_variant(0x1D57u, 0xFA65u, 0x000Au, 0x0000u, 2));
    const uint8_t inphic_75[8] = {0x03, 0x95, 0x40, 0x01, 0x4B, 0, 0, 0}; /* INPHIC HUB #160: 75% */
    octans_reading_init(&r);
    wcscpy(r.name, L"Inphic Wireless Mouse");
    ASSERT_EQ_INT(1, octans_proto_parse_beken_push(inphic_75, sizeof(inphic_75), &r));
    ASSERT_EQ_INT(75, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    ASSERT_EQ_INT(0, wcscmp(r.name, L"Inphic In9 Pro"));

    const uint8_t inphic_full[8] = {0x03, 0x95, 0x40, 0x02, 0x00, 0, 0, 0}; /* full = 100% */
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_beken_push(inphic_full, sizeof(inphic_full), &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);

    const uint8_t as_r1[8] = {0x03, 0x10, 0x40, 0x01, 0x09, 0, 0, 0}; /* #69: R1 90% */
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_beken_push(as_r1, sizeof(as_r1), &r));
    ASSERT_EQ_INT(90, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);

    const uint8_t as_x3m[8] = {0x03, 0x4E, 0x40, 0x01, 0x1E, 0, 0, 0}; /* #228: X3 Max 30% */
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_beken_push(as_x3m, sizeof(as_x3m), &r));
    ASSERT_EQ_INT(30, r.battery_percent);
    ASSERT_EQ_INT(0, wcscmp(r.name, L"Attack Shark X3 Max"));

    /* 2. Beitong KP40D 2.4G (20BC:515C) real USBPcap frames */
    ASSERT_EQ_INT((int)VAR_INDEP_BEITONG_KP40, first_matching_variant(0x20BCu, 0x515Cu, 0x00FFu, 0x0003u, 1));
    uint8_t bt_dis[64] = {0x02, 0x15, 68, 0x00, 0x50};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_beitong_kp40(bt_dis, sizeof(bt_dis), &r));
    ASSERT_EQ_INT(68, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    uint8_t bt_chg[64] = {0x02, 0x15, 82, 0x00, 0x51};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_beitong_kp40(bt_chg, sizeof(bt_chg), &r));
    ASSERT_EQ_INT(82, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    uint8_t bt_bad[64] = {0x02, 0x15, 82, 0x00, 0x00};
    ASSERT_EQ_INT(0, octans_proto_parse_beitong_kp40(bt_bad, sizeof(bt_bad), &r));

    /* 3. Finalmouse UltralightX (361D:0100) XPanel protocol */
    ASSERT_EQ_INT((int)VAR_INDEP_FINALMOUSE_ULX, first_matching_variant(0x361Du, 0x0100u, 0xFF00u, 0x0001u, 1));
    uint8_t fm_req[64];
    octans_proto_build_finalmouse(38u, fm_req, sizeof(fm_req));
    ASSERT_EQ_INT(0x04, fm_req[0]);
    ASSERT_EQ_INT(0x02, fm_req[1]);
    ASSERT_EQ_INT(0xA6, fm_req[2]); /* 0x80 | 38 */
    const uint8_t fm_soc[8] = {0x05, 0x05, 38, 3, 76, 0x34, 0x0F, 0}; /* 76%, 3892 mV */
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_finalmouse(fm_soc, sizeof(fm_soc), 38u, &r));
    ASSERT_EQ_INT(76, r.battery_percent);
    ASSERT_EQ_INT(3892, (int)r.voltage_mv);
    const uint8_t fm_vbat[8] = {0x05, 0x04, 5, 2, 0x28, 0x0F, 0, 0}; /* 3880 mV -> 50% */
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_finalmouse(fm_vbat, sizeof(fm_vbat), 5u, &r));
    ASSERT_EQ_INT(50, r.battery_percent);
    const uint8_t fm_chg[6] = {0x05, 0x03, 37, 1, 1, 0};
    ASSERT_EQ_INT(1, octans_proto_parse_finalmouse(fm_chg, sizeof(fm_chg), 37u, &r));
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    const uint8_t fm_off[6] = {0x05, 0x03, 36, 1, 0, 0};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_finalmouse(fm_off, sizeof(fm_off), 36u, &r));
    ASSERT_EQ_INT(1, r.asleep);

    /* 4. Jabra Link 380/390 (0B0E) GNP protocol (real Link 380 + Evolve2 65 capture) */
    ASSERT_EQ_INT((int)VAR_INDEP_JABRA_GNP, first_matching_variant(0x0B0Eu, 0x24C7u, 0xFF00u, 0x0001u, 3));
    ASSERT_EQ_INT((int)VAR_INDEP_JABRA_GNP, first_matching_variant(0x0B0Eu, 0x2E57u, 0xFF00u, 0x0001u, 3));
    uint8_t jb_req[64];
    octans_proto_build_jabra(0x21u, 0x12u, 0x02u, jb_req);
    ASSERT_EQ_INT(0x05, jb_req[0]);
    ASSERT_EQ_INT(0x04, jb_req[1]);
    ASSERT_EQ_INT(0x46, jb_req[4]);
    const uint8_t jb_batt[10] = {0x05, 0x00, 0x04, 0x21, 0xC8, 0x12, 0x02, 0x04, 0x15, 0x00}; /* 21% */
    int nak = 0;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_jabra(jb_batt, sizeof(jb_batt), 0x21u, 0x12u, 0x02u, &r, &nak));
    ASSERT_EQ_INT(21, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    const uint8_t jb_name[24] = {0x05, 0x00, 0x04, 0x22, 0xD7, 0x02, 0x00, 16,
                                 'J','a','b','r','a',' ','E','v','o','l','v','e','2',' ','6','5'};
    ASSERT_EQ_INT(1, octans_proto_parse_jabra(jb_name, sizeof(jb_name), 0x22u, 0x02u, 0x00u, &r, &nak));
    ASSERT_EQ_INT(0, wcscmp(r.name, L"Jabra Evolve2 65"));
    const uint8_t jb_nak[8] = {0x05, 0x00, 0x04, 0x23, 0xC6, 0xFE, 0x00, 0x00};
    ASSERT_EQ_INT(0, octans_proto_parse_jabra(jb_nak, sizeof(jb_nak), 0x23u, 0x12u, 0x02u, &r, &nak));
    ASSERT_EQ_INT(1, nak);

    /* 5. Skullcandy PLYR / Crusher PLYR 720 (34F0) Airoha RACE (real #104 ack + ind in same report) */
    ASSERT_EQ_INT((int)VAR_INDEP_SKULLCANDY_RACE, first_matching_variant(0x34F0u, 0x3210u, 0xFF13u, 0x0001u, 3));
    const uint8_t sc_rep[20] = {
        0x07, 0x10, 0x80,
        0x05, 0x5B, 0x03, 0x00, 0xD6, 0x0C, 0x00,             /* 0x5B ACK */
        0x05, 0x5D, 0x05, 0x00, 0xD6, 0x0C, 0x00, 0x00, 0x46, /* 0x5D IND: 70% */
        0x00
    };
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_skullcandy(sc_rep, sizeof(sc_rep), &r));
    ASSERT_EQ_INT(70, r.battery_percent);

    /* 6. Turtle Beach Stealth Pro II / Stealth 700 Gen 3 / Atlas Air (10F5) */
    ASSERT_EQ_INT((int)VAR_INDEP_TURTLEBEACH_GSI, first_matching_variant(0x10F5u, 0x229Bu, 0xFF13u, 0x0001u, 3));
    ASSERT_EQ_INT((int)VAR_INDEP_TURTLEBEACH_GSI, first_matching_variant(0x10F5u, 0x2250u, 0xFF13u, 0x0001u, 3));
    ASSERT_EQ_INT((int)VAR_INDEP_TURTLEBEACH_GSI, first_matching_variant(0x10F5u, 0x225Eu, 0xFF13u, 0x0001u, 3));
    const char *tb_json = "\x05\x5B{\"OR\":\"GSI\",\"KVP\":{\"220\":\"My Headset\",\"240\":\"86\",\"250\":\"1\"}}";
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_turtlebeach_stream((const uint8_t *)tb_json, strlen(tb_json), 1, &r));
    ASSERT_EQ_INT(86, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    /* On Stealth 700 Gen 3 (allow_charging=0), key 250 must not mark charging */
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_turtlebeach_stream((const uint8_t *)tb_json, strlen(tb_json), 0, &r));
    ASSERT_EQ_INT(86, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);

    /* 7. Poly / Plantronics BT600 (047F:02EE/02F7) */
    ASSERT_EQ_INT((int)VAR_INDEP_POLY_BT600, first_matching_variant(0x047Fu, 0x02EEu, 0xFFA2u, 0x0003u, 3));
    uint8_t poly_req[64];
    octans_proto_build_poly_bt600(0x02u, 0x0Au, 0x1Au, 0x20u, poly_req);
    ASSERT_EQ_INT(0x07, poly_req[0]);
    ASSERT_EQ_INT(0x06, poly_req[4]);
    ASSERT_EQ_INT(0x20, poly_req[5]);
    const uint8_t poly_rep[16] = {0x07, 0x01, 0x01, 0x10, 0x0B, 0x02, 0x00, 0x00, 0x03, 0x0A, 0x1A, 0x08, 0x0B, 0x01, 0, 0};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_poly_bt600(poly_rep, sizeof(poly_rep), &r));
    ASSERT_EQ_INT(80, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    /* 8. NVIDIA SHIELD Controller (0955:7214) Linux hid-nvidia-shield */
    ASSERT_EQ_INT((int)VAR_INDEP_NVIDIA_SHIELD, first_matching_variant(0x0955u, 0x7214u, 0x0001u, 0x0005u, 0));
    uint8_t sh_batt[33] = {0x03, 0x07, 0x00};
    sh_batt[14] = 64u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_nvidia_shield(sh_batt, sizeof(sh_batt), 0x07u, &r));
    ASSERT_EQ_INT(64, r.battery_percent);
    uint8_t sh_chg[33] = {0x03, 0x3A, 0x00, 0x01, 0x01, 0x02};
    ASSERT_EQ_INT(1, octans_proto_parse_nvidia_shield(sh_chg, sizeof(sh_chg), 0x3Au, &r));
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    /* 9. Corsair Dark Core / K65 PLUS 5-byte Bragi + Void v2/Virtuoso/HS80 routing + Void Elite offline */
    ASSERT_EQ_INT((int)VAR_CORSAIR_BRAGI, first_matching_variant(0x1B1Cu, 0x2B07u, 0xFF42u, 0x0001u, 1));
    ASSERT_EQ_INT((int)VAR_CORSAIR_HEADSET_V2, first_matching_variant(0x1B1Cu, 0x2A08u, 0xFF42u, 0x0001u, 4));
    ASSERT_EQ_INT((int)VAR_CORSAIR_HEADSET_V2, first_matching_variant(0x1B1Cu, 0x0A40u, 0xFF42u, 0x0001u, 3));
    const uint8_t dc_bragi[8] = {0x01, 0x02, 0x00, 0x26, 0x02, 0, 0, 0}; /* #56 Dark Core: 550 -> 55% */
    uint16_t braw = 0;
    ASSERT_EQ_INT(1, octans_proto_parse_corsair_bragi(dc_bragi, sizeof(dc_bragi), &braw));
    ASSERT_EQ_INT(550, (int)braw);
    const uint8_t void_off[5] = {0x64, 0x00, 0x00, 0xB1, 0x00};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_corsair_void_elite(void_off, sizeof(void_off), &r));
    ASSERT_EQ_INT(1, r.offline);

    /* 10. HyperX Cloud II Kingston (0951:1718) FF13 62B protocol */
    ASSERT_EQ_INT((int)VAR_HX_KINGSTON, first_matching_variant(0x0951u, 0x1718u, 0xFF13u, 0x0001u, 3));
    const uint8_t hx_k_lvl[8] = {0x0B, 0x00, 0xBB, 0x02, 0x00, 0x00, 0x00, 88};
    const uint8_t hx_k_chg[8] = {0x0B, 0x00, 0xBB, 0x03, 0x01, 0x00, 0x00, 0x00};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_hyperx(hx_k_lvl, sizeof(hx_k_lvl), VAR_HX_KINGSTON, &r));
    ASSERT_EQ_INT(88, r.battery_percent);
    ASSERT_EQ_INT(1, octans_proto_parse_hyperx(hx_k_chg, sizeof(hx_k_chg), VAR_HX_KINGSTON, &r));
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    /* 11. SteelSeries Nova 7 link check + Nova 5 + Arctis 7+ / 7 / 9 / Pro Wireless / GameBuds X */
    ASSERT_EQ_INT((int)VAR_SS_GAMEBUDS, first_matching_variant(0x1038u, 0x2317u, 0xFFC0u, 0x0001u, 3));
    ASSERT_EQ_INT((int)VAR_SS_NOVA5, first_matching_variant(0x1038u, 0x2232u, 0xFFC0u, 0x0001u, 3));
    ASSERT_EQ_INT((int)VAR_SS_ARCTIS7_PLUS, first_matching_variant(0x1038u, 0x220Eu, 0xFFC0u, 0x0001u, 3));
    ASSERT_EQ_INT((int)VAR_SS_ARCTIS7, first_matching_variant(0x1038u, 0x12ADu, 0xFF43u, 0x0202u, 5));
    ASSERT_EQ_INT(-1, first_matching_variant(0x1038u, 0x12ADu, 0x000Cu, 0x0001u, 5)); /* non-vendor ignored */
    const uint8_t n7_stale[4] = {0xB0, 0x02, 85, 0x03}; /* link=02 -> off/stale, must reject */
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_steelseries(n7_stale, sizeof(n7_stale), VAR_SS_NOVA7, &r));
    const uint8_t n5_ok[5] = {0xB0, 0x03, 0x00, 72, 0x01};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_steelseries(n5_ok, sizeof(n5_ok), VAR_SS_NOVA5, &r));
    ASSERT_EQ_INT(72, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    const uint8_t a7p_ok[4] = {0xB0, 0x03, 3, 0x00}; /* 75% */
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_steelseries(a7p_ok, sizeof(a7p_ok), VAR_SS_ARCTIS7_PLUS, &r));
    ASSERT_EQ_INT(75, r.battery_percent);
    const uint8_t a9_ok[5] = {0xAA, 0x01, 0x00, 0x7F, 0x01}; /* 50% charging */
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_steelseries(a9_ok, sizeof(a9_ok), VAR_SS_ARCTIS9, &r));
    ASSERT_EQ_INT(50, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
}

static void test_tier2_70plus_brands(void) {
    octans_proto_reading_t r;

    /* 1. MOONDROP GM01 Pro (35D8:0133) HeadsetControl protocol */
    ASSERT_EQ_INT((int)VAR_INDEP_MOONDROP_GM01, first_matching_variant(0x35D8u, 0x0133u, 0x000Cu, 0x0001u, 3));
    uint8_t md_link[16] = {0x4B, 0x80, 0x31, 0x01, 0x01};
    octans_reading_init(&r);
    ASSERT_EQ_INT(2, octans_proto_parse_moondrop_gm01(md_link, sizeof(md_link), 0x31u, &r));
    uint8_t md_off[16] = {0x4B, 0x80, 0x31, 0x01, 0x00};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_moondrop_gm01(md_off, sizeof(md_off), 0x31u, &r));
    ASSERT_EQ_INT(1, r.offline);
    uint8_t md_batt[16] = {0x4B, 0x80, 0x27, 0x06, 0, 0, 0, 0, 0, 83};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_moondrop_gm01(md_batt, sizeof(md_batt), 0x27u, &r));
    ASSERT_EQ_INT(83, r.battery_percent);

    /* 2. GameSir Cyclone 2 (0xFFF0) & Nova 2 Lite (0xFF7A) */
    ASSERT_EQ_INT((int)VAR_INDEP_GAMESIR_C2, first_matching_variant(0x3537u, 0x100Bu, 0xFFF0u, 0x0001u, 1));
    ASSERT_EQ_INT((int)VAR_INDEP_GAMESIR_N2L, first_matching_variant(0x3537u, 0x1098u, 0xFF7Au, 0x0001u, 2));
    uint8_t gs_c2[64] = {0};
    gs_c2[0] = 0x12u; gs_c2[1] = 0x80u; gs_c2[35] = 1u; gs_c2[36] = 64u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_gamesir_c2(gs_c2, sizeof(gs_c2), &r));
    ASSERT_EQ_INT(64, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    uint8_t gs_idle[64] = {0x12}; /* all-zero sticks = idle dongle, must reject */
    ASSERT_EQ_INT(0, octans_proto_parse_gamesir_c2(gs_idle, sizeof(gs_idle), &r));
    octans_hid_info_t g7 = {
        .vid = 0x3537u, .pid = 0x10C8u, .interface_num = 1,
        .usage_page = 0xFFF0u, .usage = 0x0040u, .input_len = 64u, .output_len = 64u
    };
    ASSERT_EQ_INT(VAR_INDEP_GAMESIR_C2, first_matching_variant_info(&g7));
    g7.interface_num = 0;
    ASSERT_TRUE(first_matching_variant_info(&g7) != VAR_INDEP_GAMESIR_C2);
    g7.interface_num = 1;
    g7.pid = 0x10C7u;
    ASSERT_TRUE(first_matching_variant_info(&g7) != VAR_INDEP_GAMESIR_C2);
    g7.pid = 0x10C8u;
    g7.output_len = 65u;
    ASSERT_TRUE(first_matching_variant_info(&g7) != VAR_INDEP_GAMESIR_C2);
    g7.output_len = 64u;
    g7.feature_len = 64u;
    ASSERT_TRUE(first_matching_variant_info(&g7) != VAR_INDEP_GAMESIR_C2);
    octans_reading_init(&r);
    r.vid = g7.vid; r.pid = g7.pid;
    ASSERT_EQ_INT(1, octans_proto_parse_gamesir_c2(gs_c2, sizeof(gs_c2), &r));
    ASSERT_EQ_INT(64, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    gs_c2[35] = 2u;
    ASSERT_EQ_INT(1, octans_proto_parse_gamesir_c2(gs_c2, sizeof(gs_c2), &r));
    ASSERT_EQ_INT(OCTANS_PWR_UNKNOWN, r.power_state);
    r.pid = 0x100Bu;
    ASSERT_EQ_INT(1, octans_proto_parse_gamesir_c2(gs_c2, sizeof(gs_c2), &r));
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);
    r.pid = g7.pid;
    gs_c2[36] = 0xFFu;
    ASSERT_EQ_INT(0, octans_proto_parse_gamesir_c2(gs_c2, sizeof(gs_c2), &r));
    ASSERT_EQ_INT(0, octans_proto_parse_gamesir_c2(gs_idle, sizeof(gs_idle), &r));
    uint8_t gs_n2l[65] = {0};
    gs_n2l[1] = 0x01u; gs_n2l[19] = 78u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_gamesir_n2l(gs_n2l, sizeof(gs_n2l), &r));
    ASSERT_EQ_INT(78, r.battery_percent);
    gs_n2l[19] = 0xFFu;
    ASSERT_EQ_INT(2, octans_proto_parse_gamesir_n2l(gs_n2l, sizeof(gs_n2l), &r));
    ASSERT_TRUE(r.valid && !r.asleep && r.battery_percent == -1);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    /* #224: a charge-only reply must also survive a real merge and export,
     * including recovery from a missed poll with a cached percentage. */
    octans_merge_state_t nova = {0};
    octans_device_view_t pad[2];
    r.vid = 0x3537; r.pid = 0x1098; r.kind = OCTANS_DEV_GAMEPAD;
    r.conn = OCTANS_CONN_DONGLE_24G;
    wcscpy(r.name, L"GameSir Nova 2 Lite");
    strcpy(r.stable_id, "gamesir:1098");
    octans_proto_reading_t prior = r;
    prior.battery_percent = 73;
    prior.power_state = OCTANS_PWR_UNKNOWN;
    octans_merge_apply(&nova, &prior, 1, 1000);
    octans_merge_apply(&nova, NULL, 0, 16000);
    ASSERT_EQ_INT(1, (int)octans_merge_export(&nova, pad, 2));
    ASSERT_EQ_INT(OCTANS_PWR_SLEEPING, pad[0].power_state);
    octans_merge_apply(&nova, &r, 1, 31000);
    ASSERT_EQ_INT(1, (int)octans_merge_export(&nova, pad, 2));
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, pad[0].power_state);
    ASSERT_EQ_INT(-1, pad[0].battery_percent);
    gs_n2l[19] = 75;
    ASSERT_EQ_INT(1, octans_proto_parse_gamesir_n2l(gs_n2l, sizeof(gs_n2l), &r));
    ASSERT_EQ_INT(75, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    octans_reading_init(&r);
    gs_n2l[19] = 73; /* #224 baseline, independent poll. */
    ASSERT_EQ_INT(1, octans_proto_parse_gamesir_n2l(gs_n2l, sizeof(gs_n2l), &r));
    ASSERT_TRUE(r.valid && r.battery_percent == 73 && r.power_state != OCTANS_PWR_CHARGING);
    /* #224 follow-up: three independent charger-only samples, then unplugged.
     * No stale charge flag or spurious sleep between polls. */
    const uint8_t cycle[] = {58, 255, 255, 255, 63};
    for (size_t i = 0; i < sizeof(cycle); ++i) {
        octans_proto_reading_t sample = prior;
        sample.valid = 0;
        sample.battery_percent = -1;
        gs_n2l[19] = cycle[i];
        int charging = cycle[i] == 255;
        ASSERT_EQ_INT(charging ? 2 : 1, octans_proto_parse_gamesir_n2l(gs_n2l, 65, &sample));
        octans_merge_apply(&nova, &sample, 1, 46000ULL + i * 15000ULL);
        ASSERT_EQ_INT(1, octans_merge_export(&nova, pad, 2));
        ASSERT_EQ_INT(charging ? OCTANS_PWR_CHARGING : OCTANS_PWR_UNKNOWN, pad[0].power_state);
        ASSERT_EQ_INT(charging ? -1 : cycle[i], pad[0].battery_percent);
    }
    octans_reading_init(&r);
    gs_n2l[19] = 101;
    ASSERT_TRUE(!octans_proto_parse_gamesir_n2l(gs_n2l, 65, &r));
    gs_n2l[19] = 255;
    ASSERT_TRUE(!octans_proto_parse_gamesir_n2l(gs_n2l, 19, &r));
    gs_n2l[1] = 0xF4;
    ASSERT_TRUE(!octans_proto_parse_gamesir_n2l(gs_n2l, 65, &r));
    ASSERT_TRUE(!r.valid && r.power_state != OCTANS_PWR_CHARGING);

    /* 3. MSI VERSA 300 Elite (0DB0:9E22) & VERSA PRO (0DB0:1FC6) */
    ASSERT_EQ_INT((int)VAR_INDEP_MSI_VERSA, first_matching_variant(0x0DB0u, 0x9E22u, 0xFF0Du, 0x00B0u, 1));
    ASSERT_EQ_INT((int)VAR_INDEP_MSI_VERSA, first_matching_variant(0x0DB0u, 0x1FC6u, 0x00FFu, 0x0001u, 1));
    uint8_t msi_300[16] = {0x0F, 0x20}; msi_300[14] = (uint8_t)(0x80u | 62u);
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_msi_versa(msi_300, sizeof(msi_300), 0x9E22u, &r));
    ASSERT_EQ_INT(62, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    uint8_t msi_pro[12] = {0, 0, 0, 0, 0, 0, 0x05, 0, 91, 0x01};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_msi_versa(msi_pro, sizeof(msi_pro), 0x1FC6u, &r));
    ASSERT_EQ_INT(91, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    /* 4. Cooler Master MM712/MM731 (2516) */
    ASSERT_EQ_INT((int)VAR_INDEP_CM_MM712, first_matching_variant(0x2516u, 0x01B7u, 0xFF0Au, 0x0001u, 3));
    uint8_t cm_rep[16] = {0x47, 0x81, 0x01}; cm_rep[10] = 55u; cm_rep[11] = 1u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_cm_mm712(cm_rep, sizeof(cm_rep), &r));
    ASSERT_EQ_INT(55, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    /* 5. Cherry MX 3.0S Wireless (046A:00EA) */
    ASSERT_EQ_INT((int)VAR_KB_CHERRY_EVISION, first_matching_variant(0x046Au, 0x00EAu, 0xFF1Cu, 0x0092u, 1));
    const uint8_t ch_rep[10] = {0x04, 0x72, 0x00, 0x1A, 0x03, 0x00, 0x00, 0x00, 84, 0x01};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_keyboard(ch_rep, sizeof(ch_rep), VAR_KB_CHERRY_EVISION, 0u, &r));
    ASSERT_EQ_INT(84, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    /* 6. Delux M800 Pro (248A:5B2F) */
    ASSERT_EQ_INT((int)VAR_INDEP_DELUX_M800, first_matching_variant(0x248Au, 0x5B2Fu, 0xFF00u, 0x0001u, 1));
    uint8_t dlx[24] = {0x0C, 0x01, 0x20}; dlx[18] = 100u; dlx[19] = 2u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_delux_m800(dlx, sizeof(dlx), &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);

    /* 7. Waizowl OGM 8K (1915:0728) reuses Nordic 0xFF0A */
    ASSERT_EQ_INT((int)VAR_INDEP_DARMOSHARK_NORDIC, first_matching_variant(0x1915u, 0x0728u, 0xFF0Au, 0x0001u, 2));

    /* 8. GANSS GS3075T (0C45:FEFE) & Red Square Alumix TKL (342D:E411) product-guarded before VIA */
    octans_hid_info_t g_info;
    memset(&g_info, 0, sizeof(g_info));
    g_info.vid = 0x0C45u; g_info.pid = 0xFEFEu; g_info.usage_page = 0xFF60u; g_info.usage = 0x0061u;
    wcscpy(g_info.product, L"GANSS GS3075T Wireless");
    int g_var = -1;
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (octans_proto_matches_iface(&g_protocols[i], &g_info)) { g_var = (int)g_protocols[i].variant; break; }
    }
    ASSERT_EQ_INT((int)VAR_KB_GANSS_GS3075T, g_var);
    uint8_t gs_rep[33] = {0x00, 0x55, 0x10, 0x18}; gs_rep[26] = 66u; gs_rep[27] = 2u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_ganss_gs3075t(gs_rep, sizeof(gs_rep), &r));
    ASSERT_EQ_INT(66, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    octans_hid_info_t rs_info;
    memset(&rs_info, 0, sizeof(rs_info));
    rs_info.vid = 0x342Du; rs_info.pid = 0xE411u; rs_info.usage_page = 0xFF60u; rs_info.usage = 0x0061u;
    wcscpy(rs_info.product, L"RSQ_20055 Alumix TKL");
    int rs_var = -1;
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (octans_proto_matches_iface(&g_protocols[i], &rs_info)) { rs_var = (int)g_protocols[i].variant; break; }
    }
    ASSERT_EQ_INT((int)VAR_KB_REDSQUARE, rs_var);
    const uint8_t rs_rep[12] = {0x07, 0x05, 0xA1, 0x01, 0x0A, 0x07, 0x8B, 0x03, 0x05, 73};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_redsquare(rs_rep, sizeof(rs_rep), &r));
    ASSERT_EQ_INT(73, r.battery_percent);

    /* 9. ELECOM (056E:00E5), Zebronics (3554:FC0A before Compx), Amazon Luna (0171:0419), SInput (2E8A:10C6) */
    ASSERT_EQ_INT((int)VAR_INDEP_ELECOM_R3, first_matching_variant(0x056Eu, 0x00E5u, 0x000Cu, 0x0001u, 0));
    ASSERT_EQ_INT((int)VAR_INDEP_ZEBRONICS_F6, first_matching_variant(0x3554u, 0xFC0Au, 0xFF02u, 0x0002u, 1));
    ASSERT_EQ_INT((int)VAR_INDEP_LUNA, first_matching_variant(0x0171u, 0x0419u, 0x0001u, 0x0005u, 0));
    ASSERT_EQ_INT((int)VAR_INDEP_SINPUT, first_matching_variant(0x2E8Au, 0x10C6u, 0x0001u, 0x0005u, 0));
    const uint8_t luna_rep[4] = {0x04, 128, 0, 0}; /* 50% */
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_indep(luna_rep, sizeof(luna_rep), VAR_INDEP_LUNA, &r));
    ASSERT_EQ_INT(50, r.battery_percent);
    const uint8_t sinput_rep[4] = {0x01, 2, 42, 0}; /* 42% charging */
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_indep(sinput_rep, sizeof(sinput_rep), VAR_INDEP_SINPUT, &r));
    ASSERT_EQ_INT(42, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    const uint8_t sinput_full[4] = {0x01, 3, 98, 0}; /* charged = 100% */
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_indep(sinput_full, sizeof(sinput_full), VAR_INDEP_SINPUT, &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);

    /* 10. CROCIRIS X7 (36F9:AA20) & DARKRIM SHADOW (3654:6901 before Jieli) */
    ASSERT_EQ_INT((int)VAR_INDEP_CROCIRIS_X7, first_matching_variant(0x36F9u, 0xAA20u, 0xFF0Au, 0x0001u, 2));
    ASSERT_EQ_INT((int)VAR_INDEP_DARKRIM_SHADOW, first_matching_variant(0x3654u, 0x6901u, 0xFF02u, 0x0002u, 3));
    const uint8_t cro_ok[9] = {0x55, 0x12, 0x05, 0x00, 0x00, 97, 0x00, 0x01, 0x01};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_crociris_x7(cro_ok, sizeof(cro_ok), &r));
    ASSERT_EQ_INT(97, r.battery_percent);
    const uint8_t cro_off[9] = {0x55, 0x12, 0x05, 0x00, 0x00, 97, 0x00, 0x01, 0x00};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_crociris_x7(cro_off, sizeof(cro_off), &r));
    ASSERT_EQ_INT(1, r.offline);
    uint8_t dr_ok[16] = {0xFE, 0x03, 0x10, 0x00, 0x02}; dr_ok[11] = (uint8_t)(0x80u | 58u);
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_darkrim_shadow(dr_ok, sizeof(dr_ok), &r));
    ASSERT_EQ_INT(58, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    /* 11. Major upgrades: ASUS ROG Strix Go / TUF H3, SteelSeries Apex Pro, Ninjutso V3, Redragon M690, JBL Feature */
    ASSERT_EQ_INT((int)VAR_ROG_AVNERA_HS, first_matching_variant(0x0B05u, 0x18D6u, 0xFF00u, 0x0001u, 3));
    ASSERT_EQ_INT((int)VAR_ROG_AVNERA_HS, first_matching_variant(0x0B05u, 0x1963u, 0xFF00u, 0x0001u, 3));
    uint8_t tuf_h3[16] = {0xFF, 0x12, 0x05, 0xFE, 0, 0, 0, 0, 0, 0x03, 0, 0x40, 0x0F}; /* 3904 mV -> 75% */
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_rog_avnera(tuf_h3, sizeof(tuf_h3), 0x1963u, &r));
    ASSERT_EQ_INT(75, r.battery_percent);
    uint8_t strix_go[16] = {0xFF, 0x1B, 0, 0, 0, 0, 0, 0, 0, 0x0A, 0, 0x90, 0x10}; /* 4240-160=4080 mV -> 75% chg */
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_rog_avnera(strix_go, sizeof(strix_go), 0x18D6u, &r));
    ASSERT_EQ_INT(75, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    ASSERT_EQ_INT((int)VAR_SS_APEX_PRO, first_matching_variant(0x1038u, 0x1644u, 0xFFC0u, 0x0001u, 3));
    ASSERT_EQ_INT((int)VAR_INDEP_NINJUTSO_V3, first_matching_variant(0x093Au, 0xEB02u, 0xFF01u, 0x0001u, 1));
    ASSERT_EQ_INT((int)VAR_INDEP_REDRAGON_M690, first_matching_variant(0x258Au, 0x002Fu, 0xFF00u, 0x0001u, 1));
    ASSERT_EQ_INT((int)VAR_INDEP_JBL_FEATURE, first_matching_variant(0x0ECBu, 0x2069u, 0xFF13u, 0x0001u, 3));
}

static void test_v1210_bt_live_and_kind(void) {
    const wchar_t *classic_mouse = L"BTHENUM\\DEV_112233AABBCC\\7&2&0";
    ASSERT_TRUE(octans_bt_mouse_property(classic_mouse,"112233aabbcc",72));
    const wchar_t *hid_service = L"BTHENUM\\{00001124-0000-1000-8000-00805F9B34FB}\\7&2&112233AABBCC_C00000000";
    ASSERT_TRUE(octans_bt_mouse_property(hid_service, "112233aabbcc", 72));
    ASSERT_TRUE(octans_bt_mouse_property(
        L"BTHENUM\\{00001124-0000-1000-8000-00805F9B34FB}_VID&00010001_PID&0002\\7&2&112233AABBCC_C00000000",
        "112233aabbcc", 72));
    ASSERT_TRUE(!octans_bt_mouse_property(
        L"BTHENUM\\{00001124-0000-1000-8000-00805F9B34FB}OTHER\\7&2&112233AABBCC_C00000000",
        "112233aabbcc", 72));
    ASSERT_TRUE(!octans_bt_mouse_property(hid_service, "112233aabbcd", 72));
    ASSERT_TRUE(!octans_bt_mouse_property(L"BTHENUM\\{0000111E-0000-1000-8000-00805F9B34FB}\\7&2&112233AABBCC_C00000000", "112233aabbcc", 72));
    octans_bt_evidence_t status = {.winrt=-1, .classic=-1, .pnp=1, .raw=72, .system_fallback=1};
    ASSERT_TRUE(!octans_bt_evidence_live(&status));
    status.classic = 1;
    ASSERT_TRUE(octans_bt_evidence_live(&status));
    status.raw = 255;
    ASSERT_TRUE(!octans_bt_evidence_live(&status));
    ASSERT_TRUE(!octans_bt_mouse_property(classic_mouse,"112233aabbcd",72));
    ASSERT_TRUE(!octans_bt_mouse_property(classic_mouse,"112233aabbcc",0));
    ASSERT_TRUE(!octans_bt_mouse_property(classic_mouse,"112233aabbcc",255));
    ASSERT_TRUE(!octans_bt_mouse_property(L"BTHLE\\DEV_112233AABBCC","112233aabbcc",72));

    /* 1. Disconnected BLE Xbox controller with stale Windows-cached 100% must be hidden */
    ASSERT_EQ_INT(0, octans_bt_is_live_connected(0, -1, 0, 100));
    ASSERT_EQ_INT(0, octans_bt_is_live_connected(-1, -1, 0, 100));
    ASSERT_EQ_INT(0, octans_bt_is_live_connected(0, -1, 1, 100)); /* WinRT authoritative Disconnected */

    /* 2. Live connected BLE Xbox controller is shown */
    ASSERT_EQ_INT(1, octans_bt_is_live_connected(1, -1, 1, 75));
    ASSERT_EQ_INT(1, octans_bt_is_live_connected(-1, -1, 1, 75));

    /* 3. Connected classic BT headset with flickering PnP flag stays shown */
    ASSERT_EQ_INT(1, octans_bt_is_live_connected(1, 1, 0, 80));
    ASSERT_EQ_INT(1, octans_bt_is_live_connected(-1, 1, 0, 80));
    ASSERT_EQ_INT(1, octans_bt_is_live_connected(0, 1, 0, 80)); /* Dual-mode connected on classic */

    /* 4. Disconnected classic BT headset & invalid battery values are hidden */
    ASSERT_EQ_INT(0, octans_bt_is_live_connected(0, 0, 0, 90));
    ASSERT_EQ_INT(0, octans_bt_is_live_connected(-1, 0, 0, 90));
    ASSERT_EQ_INT(0, octans_bt_is_live_connected(1, 1, 1, 0));
    ASSERT_EQ_INT(0, octans_bt_is_live_connected(1, 1, 1, 101));

    /* 5. Fallback when OS exposes no connection flags */
    ASSERT_EQ_INT(1, octans_bt_is_live_connected(-1, -1, -1, 60));

    /* 6. Bluetooth device kind inference (Xbox gamepad, earbuds, headset, mouse, kb, CoD) */
    ASSERT_EQ_INT(OCTANS_DEV_GAMEPAD, octans_bt_infer_kind(L"Xbox Wireless Controller", 0u, 0, 0));
    ASSERT_EQ_INT(OCTANS_DEV_GAMEPAD, octans_bt_infer_kind(L"DualSense Wireless Controller", 0u, 0, 0));
    ASSERT_EQ_INT(OCTANS_DEV_EARBUDS, octans_bt_infer_kind(L"AirPods Pro", 0x240404u, 1, 1));
    ASSERT_EQ_INT(OCTANS_DEV_HEADSET, octans_bt_infer_kind(L"WH-1000XM5", 0x240404u, 1, 1));
    ASSERT_EQ_INT(OCTANS_DEV_MOUSE,   octans_bt_infer_kind(L"MX Master 3S", 0u, 0, 0));
    ASSERT_EQ_INT(OCTANS_DEV_KEYBOARD, octans_bt_infer_kind(L"Keychron K3 Pro", 0u, 0, 0));
    ASSERT_EQ_INT(OCTANS_DEV_SPEAKER, octans_bt_infer_kind(L"SoundLink Mini", 0u, 0, 1));
    ASSERT_EQ_INT(OCTANS_DEV_STYLUS,  octans_bt_infer_kind(L"Surface Pen", 0u, 0, 0));
    ASSERT_EQ_INT(OCTANS_DEV_GAMEPAD, octans_bt_infer_kind(L"Generic Device", 0x002508u, 0, 0));
    ASSERT_EQ_INT(OCTANS_DEV_MOUSE,   octans_bt_infer_kind(L"Generic Device", 0x002580u, 0, 0));
    ASSERT_EQ_INT(OCTANS_DEV_KEYBOARD, octans_bt_infer_kind(L"Generic Device", 0x002540u, 0, 0));
    ASSERT_EQ_INT(OCTANS_DEV_SPEAKER, octans_bt_infer_kind(L"Generic Audio", 0x240414u, 0, 1));
    ASSERT_EQ_INT(OCTANS_DEV_HEADSET, octans_bt_infer_kind(L"Generic Audio", 0u, 0, 1));
    ASSERT_EQ_INT(OCTANS_DEV_OTHER,   octans_bt_infer_kind(L"Unknown BLE Sensor", 0u, 0, 0));

    /* 7. Pure bt:* slot is pruned promptly on disconnect while 2.4G slot keeps sleeping retention */
    octans_merge_state_t m;
    octans_merge_init(&m);
    octans_proto_reading_t batch[2];
    octans_reading_init(&batch[0]);
    batch[0].valid = 1;
    batch[0].kind = OCTANS_DEV_GAMEPAD;
    batch[0].conn = OCTANS_CONN_BLUETOOTH;
    batch[0].power_state = OCTANS_PWR_DISCHARGING;
    batch[0].battery_percent = 70;
    wcscpy(batch[0].brand, L"Bluetooth");
    wcscpy(batch[0].name, L"Xbox Wireless Controller");
    strcpy(batch[0].stable_id, "bt:aabbccddeeff");

    octans_reading_init(&batch[1]);
    batch[1].valid = 1;
    batch[1].vid = 0x3554;
    batch[1].pid = 0xF5D5;
    batch[1].kind = OCTANS_DEV_MOUSE;
    batch[1].conn = OCTANS_CONN_DONGLE_24G;
    batch[1].power_state = OCTANS_PWR_DISCHARGING;
    batch[1].battery_percent = 65;
    wcscpy(batch[1].brand, L"VXE");
    wcscpy(batch[1].name, L"VXE R1 NearLink");
    strcpy(batch[1].stable_id, "compx:3554:f5d5");

    octans_merge_apply(&m, batch, 2, 1000ULL);
    octans_device_view_t views[8];
    ASSERT_EQ_INT(2, octans_merge_export(&m, views, 8));

    /* Disconnect both: BT Xbox disappears immediately, 2.4G VXE stays sleeping */
    octans_merge_apply(&m, NULL, 0, 16000ULL);
    size_t n = octans_merge_export(&m, views, 8);
    ASSERT_EQ_INT(1, n);
    ASSERT_EQ_INT(OCTANS_DEV_MOUSE, views[0].kind);
    ASSERT_EQ_INT(OCTANS_PWR_SLEEPING, views[0].power_state);
}

static void test_v1211_rog_omni_and_harpe_ace_mini(void) {
    /* 1. Real ROG OMNI receiver HID descriptors: mi_02&col03 (0xFF01:0x0001) & mi_02&col02 (0xFF00:0x0001) */
    ASSERT_EQ_INT((int)VAR_ROG_OMNI_RX, first_matching_variant(0x0B05u, 0x1ACEu, 0xFF01u, 0x0001u, 2));
    ASSERT_EQ_INT((int)VAR_ROG_OMNI_KB, first_matching_variant(0x0B05u, 0x1ACEu, 0xFF00u, 0x0001u, 2));
    /* ROG Harpe Ace Mini wired (0B05:1B63 mi_00) */
    ASSERT_EQ_INT((int)VAR_ROG_DIRECT_1207, first_matching_variant(0x0B05u, 0x1B63u, 0xFF00u, 0x0001u, 0));

    /* 2. Real Harpe Ace Mini OMNI reply (55%, not charging, LE voltage 0x0EED = 3821 mV) */
    uint8_t mini_rep[64] = {0x03, 0x12, 0x07, 0x00, 0x00, 0x37, 0x02, 0x0A, 0xED, 0x0E, 0x00, 0x00, 0x01};
    octans_proto_reading_t r;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_rog(mini_rep, sizeof(mini_rep), VAR_ROG_OMNI_RX, &r));
    ASSERT_EQ_INT(55, r.battery_percent);
    ASSERT_EQ_INT(3821, r.voltage_mv);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);

    /* Charging state */
    mini_rep[5] = 20u;
    mini_rep[10] = 1u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_rog(mini_rep, sizeof(mini_rep), VAR_ROG_OMNI_RX, &r));
    ASSERT_EQ_INT(20, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    /* 3. OMNI pair-list parser: Falchion RX (0x1B06) + Harpe Ace Mini (0x1B65) */
    const uint8_t pairs_rep[16] = {0x01, 0xA0, 0x00, 0x02, 0x00, 0x06, 0x1B, 0x02, 0x04, 0x65, 0x1B, 0x03, 0x05, 0, 0, 0};
    uint16_t pids[4] = {0};
    ASSERT_EQ_INT(2, octans_proto_parse_rog_omni_pairs(pairs_rep, sizeof(pairs_rep), pids, 4));
    ASSERT_EQ_INT(0x1B06, pids[0]);
    ASSERT_EQ_INT(0x1B65, pids[1]);
    const wchar_t *mname = octans_rog_omni_device_name(0x1B65u, OCTANS_DEV_MOUSE);
    const wchar_t *kname = octans_rog_omni_device_name(0x1B06u, OCTANS_DEV_KEYBOARD);
    ASSERT_TRUE(mname != NULL && wcscmp(mname, L"ROG Harpe Ace Mini") == 0);
    ASSERT_TRUE(kname != NULL && wcscmp(kname, L"ROG Falchion RX") == 0);
    ASSERT_TRUE(octans_rog_omni_device_name(0x1B65u, OCTANS_DEV_KEYBOARD) == NULL);

    /* 4. OMNI mouse + keyboard on the SAME receiver merge as 2 distinct devices */
    octans_merge_state_t om;
    octans_merge_init(&om);
    octans_proto_reading_t obatch[2];
    octans_reading_init(&obatch[0]);
    obatch[0].valid = 1; obatch[0].vid = 0x0B05; obatch[0].pid = 0x1ACE;
    obatch[0].kind = OCTANS_DEV_MOUSE; obatch[0].conn = OCTANS_CONN_DONGLE_24G;
    obatch[0].power_state = OCTANS_PWR_DISCHARGING; obatch[0].battery_percent = 55;
    wcscpy(obatch[0].brand, L"ASUS ROG"); wcscpy(obatch[0].name, L"ROG Harpe Ace Mini");
    strcpy(obatch[0].stable_id, "0b05:grp1:ms");

    octans_reading_init(&obatch[1]);
    obatch[1].valid = 1; obatch[1].vid = 0x0B05; obatch[1].pid = 0x1ACE;
    obatch[1].kind = OCTANS_DEV_KEYBOARD; obatch[1].conn = OCTANS_CONN_DONGLE_24G;
    obatch[1].power_state = OCTANS_PWR_DISCHARGING; obatch[1].battery_percent = 66;
    wcscpy(obatch[1].brand, L"ASUS ROG"); wcscpy(obatch[1].name, L"ROG Falchion RX");
    strcpy(obatch[1].stable_id, "0b05:grp1:kb");

    octans_merge_apply(&om, obatch, 2, 1000ULL);
    octans_device_view_t oviews[4];
    ASSERT_EQ_INT(2, octans_merge_export(&om, oviews, 4));
}

static void test_v1212_bt_hfp_ikf_kzzi_jd(void) {
    /* 1. Classic BT HFP service node MAC extraction (&<MAC>_C00000000, skipping Base UUID 00805F9B34FB) */
    char mac[16];
    ASSERT_EQ_INT(1, octans_bt_extract_mac(
        L"BTHENUM\\{0000111E-0000-1000-8000-00805F9B34FB}_LOCALMFG&0002\\8&1234567&0&407219CD9C16_C00000000", mac));
    ASSERT_EQ_INT(0, strcmp(mac, "407219cd9c16"));
    /* Node with only the BT Base UUID and no device MAC must NOT return 00805f9b34fb */
    ASSERT_EQ_INT(0, octans_bt_extract_mac(
        L"BTHENUM\\{0000111E-0000-1000-8000-00805F9B34FB}\\7&1234", mac));

    /* 2. iKF HUB LinkCodec 2.4G headset (0x38B1) & V11 Pro 2.0 XearONE (0x38B1:0x3412) */
    ASSERT_EQ_INT((int)VAR_INDEP_IKF_LINKCODEC, first_matching_variant(0x38B1u, 0x3415u, 0xFF00u, 0x0001u, 3));
    uint8_t ikf_req[64];
    octans_proto_build_ikf_battery(ikf_req);
    ASSERT_EQ_INT(0x02, ikf_req[0]);
    ASSERT_EQ_INT(0x55, ikf_req[1]);
    ASSERT_EQ_INT(0x80, ikf_req[2]);
    ASSERT_EQ_INT(0x06, ikf_req[4]);
    ASSERT_EQ_INT(0xFF, ikf_req[6]);
    ASSERT_EQ_INT(0xFA, ikf_req[9]);
    ASSERT_EQ_INT(0x0C, ikf_req[10]);
    ASSERT_EQ_INT(0xAA, ikf_req[11]);

    /* Over-ear headset reply (Report ID 0x03 + 0x55 + hdr + [FF, 00, 05, 0C, left=82, right=0, case=0, chg=1, AA]) */
    uint8_t ikf_rep[64] = {0x03, 0x55, 0x80, 0x00, 0x09, 0x00, 0xFF, 0x00, 0x05, 0x0C, 82, 0, 0, 1, 0xAA};
    octans_proto_reading_t r;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_ikf_linkcodec(ikf_rep, sizeof(ikf_rep), &r));
    ASSERT_EQ_INT(82, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    /* Dual-earbuds reply (picks lower of left=90, right=75, discharging) */
    uint8_t ikf_tws[64] = {0x03, 0x55, 0x80, 0x00, 0x09, 0x00, 0xFF, 0x01, 0x05, 0x0C, 90, 75, 100, 0, 0xAA};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_ikf_linkcodec(ikf_tws, sizeof(ikf_tws), &r));
    ASSERT_EQ_INT(75, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);

    /* Offline 0/0 reply rejected */
    ikf_tws[10] = 0; ikf_tws[11] = 0;
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_ikf_linkcodec(ikf_tws, sizeof(ikf_tws), &r));

    /* 3. KZZI (320F:22FB..22FE Evision + 3554:FA09 20B) & JamesDonkey (34B7 / 362D / 3434:D031) */
    ASSERT_EQ_INT((int)VAR_KB_ATK_EVISION, first_matching_variant(0x320Fu, 0x22FDu, 0xFF1Cu, 0x0092u, 1));
    ASSERT_EQ_INT((int)VAR_KB_ATK_EVISION, first_matching_variant(0x320Fu, 0x22FEu, 0xFF1Cu, 0x0092u, 1));
    ASSERT_EQ_INT((int)VAR_KB_KEYCHRON, first_matching_variant(0x3434u, 0xD031u, 0xFF00u, 0x0001u, 4));
    ASSERT_EQ_INT((int)VAR_KB_KEYCHRON, first_matching_variant(0x34B7u, 0x0001u, 0xFF00u, 0x0001u, 4));
    ASSERT_EQ_INT((int)VAR_KB_KEYCHRON, first_matching_variant(0x362Du, 0x1509u, 0xFF00u, 0x0001u, 4));
    ASSERT_EQ_INT(OCTANS_DEV_KEYBOARD, octans_bt_infer_kind(L"KZZI K75 V2", 0u, 0, 0));
    ASSERT_EQ_INT(OCTANS_DEV_KEYBOARD, octans_bt_infer_kind(L"JamesDonkey RS2", 0u, 0, 0));
    ASSERT_EQ_INT(OCTANS_DEV_HEADSET,  octans_bt_infer_kind(L"iKF-King Pro", 0u, 0, 0));
}

static int first_matching_variant_info(const octans_hid_info_t *info) {
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (octans_proto_matches_iface(&g_protocols[i], info)) {
            return (int)g_protocols[i].variant;
        }
    }
    return -1;
}

static void test_v1213_valkyrie_eweadn_rapoo(void) {
    octans_proto_reading_t r;

    /* A HUB reserves 000E for firmware on VT9 Pro V2. Older unrelated models retain fallback. */
    ASSERT_EQ_INT(-1, first_matching_variant(0x24AEu, 0x14A9u, 0xFF00u, 0x000Eu, 2));
    ASSERT_EQ_INT((int)VAR_RAPOO_MOUSE_R7, first_matching_variant(0x24AEu, 0x1211u, 0xFF00u, 0x000Eu, 2));

    /* 2. Valkyrie PAR2862 (VK M3 Pro / M3 / M1 Pro / M2 / M2 Pro / M5 Pro on 374A 0xFF00:0x0001) */
    ASSERT_EQ_INT((int)VAR_INDEP_VALKYRIE_PAR, first_matching_variant(0x374Au, 0xA316u, 0xFF00u, 0x0001u, 1));
    ASSERT_EQ_INT((int)VAR_INDEP_VALKYRIE_PAR, first_matching_variant(0x374Au, 0xA315u, 0xFF00u, 0x0001u, 1));
    ASSERT_EQ_INT((int)VAR_INDEP_VALKYRIE_PAR, first_matching_variant(0x374Au, 0xA308u, 0xFF00u, 0x0001u, 1));
    uint8_t par_rep[65] = {0x03, 0x00, 0x00, 0x00, 0x02, 0x4F, (uint8_t)(0x80u | 85u)};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_valkyrie_par(par_rep, sizeof(par_rep), &r));
    ASSERT_EQ_INT(85, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    par_rep[6] = 64u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_indep(par_rep, sizeof(par_rep), VAR_INDEP_VALKYRIE_PAR, &r));
    ASSERT_EQ_INT(64, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    par_rep[2] = 0x01u; /* non-zero status -> reject */
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_valkyrie_par(par_rep, sizeof(par_rep), &r));

    /* 3. Valkyrie VK M3 Lite / M3 single-color (248A:5C2F/5C2E/5E2E, 0x10 + 0xC0 notify) */
    ASSERT_EQ_INT((int)VAR_EWEADN_0X30, first_matching_variant(0x248Au, 0x5C2Fu, 0xFF01u, 0x0010u, 2));
    ASSERT_EQ_INT((int)VAR_EWEADN_0X30, first_matching_variant(0x248Au, 0x5C2Fu, 0x0001u, 0x0000u, 2));
    ASSERT_EQ_INT((int)VAR_EWEADN_0X30, first_matching_variant(0x248Au, 0x5C2Eu, 0xFF01u, 0x0010u, 2));
    uint8_t m3l_c0[33] = {0x00, 0xC0, 0x01, 77u, 0x01};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_eweadn(m3l_c0, sizeof(m3l_c0), &r, NULL));
    ASSERT_EQ_INT(77, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    uint8_t m3l_off[33] = {0x00, 0x10, 0x00, 0,0,0,0,0,0,0,0,0,0, 0, 50, 0}; /* d[14]=0 offline */
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_eweadn(m3l_off, sizeof(m3l_off), &r, NULL));
    ASSERT_EQ_INT(1, r.asleep);

    /* 4. Valkyrie RongYuan 0xF7 (VK M3 Basic 374A:0331, M5/M7 Pro 374A:A328, M1 3151:4026) */
    ASSERT_EQ_INT((int)VAR_KB_RONGYUAN_F7, first_matching_variant(0x374Au, 0x0331u, 0xFFFFu, 0x0002u, 2));
    ASSERT_EQ_INT((int)VAR_KB_RONGYUAN_F7, first_matching_variant(0x374Au, 0xA328u, 0xFFFFu, 0x0002u, 2));
    ASSERT_EQ_INT((int)VAR_KB_RONGYUAN_F7, first_matching_variant(0x3151u, 0x4026u, 0xFFFFu, 0x0002u, 2));
    uint8_t ry_ms[65] = {0x00, 0x01, 0, 73u, 1, 0, 0x01, 0x02}; /* mouse online d[4]=0, bat d[2]=73 */
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_rongyuan_f7(ry_ms, sizeof(ry_ms), &r));
    ASSERT_EQ_INT(73, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_DEV_MOUSE, r.kind);
    ry_ms[5] = 1; /* d[4]=1 -> mouse sleeping */
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_rongyuan_f7(ry_ms, sizeof(ry_ms), &r));
    ASSERT_EQ_INT(1, r.asleep);

    /* 5. EWEADN X23 Pro freq (A8A5/A8A4:2255) Scheme A & Scheme C */
    ASSERT_EQ_INT((int)VAR_INDEP_EWEADN_FREQ, first_matching_variant(0xA8A5u, 0x2255u, 0xFF01u, 0x0010u, 2));
    ASSERT_EQ_INT((int)VAR_INDEP_EWEADN_FREQ, first_matching_variant(0xA8A4u, 0x2255u, 0xFF01u, 0x0010u, 2));
    uint8_t fq_req[65];
    octans_proto_build_eweadn_freq(0, fq_req);
    ASSERT_EQ_INT(0x55, fq_req[1]);
    ASSERT_EQ_INT(0x30, fq_req[2]);
    ASSERT_EQ_INT(0x01, fq_req[3]);
    octans_proto_build_eweadn_freq(1, fq_req);
    ASSERT_EQ_INT(0xF0, fq_req[1]);
    ASSERT_EQ_INT(0xA5, fq_req[3]);
    octans_proto_build_eweadn_freq(2, fq_req);
    ASSERT_EQ_INT(0x55, fq_req[1]);
    ASSERT_EQ_INT(0x30, fq_req[2]);
    ASSERT_EQ_INT(0xA5, fq_req[3]);
    ASSERT_EQ_INT(0x2E, fq_req[4]);
    ASSERT_EQ_INT(0x2E, fq_req[5]);
    uint8_t fq_a[65] = {0x00, 0xAA, 0x30, 0x01, 0x0B, 0x2E, 0x01, 0x01, 0x01, 88u, 1u};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_eweadn_freq(fq_a, sizeof(fq_a), &r));
    ASSERT_EQ_INT(88, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    uint8_t fq_c[65] = {0x00, 0x30, 0xA5, 0x0B, 0x2E, 0x01, 0x01, 0x01, 72u, 0u};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_eweadn_freq(fq_c, sizeof(fq_c), &r));
    ASSERT_EQ_INT(72, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    uint8_t fq_c_rid[64] = {0xF0, 0x30, 0xA5, 0x0B, 0x2E, 0x01, 0x01, 0x01, 64u, 1u};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_eweadn_freq(fq_c_rid, sizeof(fq_c_rid), &r));
    ASSERT_EQ_INT(64, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    uint8_t fq_c_any[64] = {0x05, 0x30, 0xA5, 0x0B, 0x2E, 0x01, 0x01, 0x01, 53u, 0u};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_eweadn_freq(fq_c_any, sizeof(fq_c_any), &r));
    ASSERT_EQ_INT(53, r.battery_percent);

    /* #91 X23 SE has two 64-byte F0 revisions. Their battery replies have different offsets. */
    uint8_t se_a[64] = {0xF0, 0xAA, 0x30, 0x01, 0x0B, 0x2E, 0x01, 0x01, 0x01, 82u, 0u};
    ASSERT_EQ_INT(1, octans_proto_parse_eweadn_x23se(se_a, sizeof(se_a), 0, &r));
    ASSERT_EQ_INT(82, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    ASSERT_EQ_INT(0, octans_proto_parse_eweadn_x23se(se_a, sizeof(se_a), 1, &r));
    uint8_t se_padded[64] = {0xF0, 0, 0xAA, 0x30, 1, 11, 46, 1, 1, 1, 47, 1};
    ASSERT_TRUE(octans_proto_parse_eweadn_x23se(se_padded, sizeof(se_padded), 0, &r));
    ASSERT_EQ_INT(47, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    se_padded[3] = 0xEDu;
    ASSERT_EQ_INT(0, octans_proto_parse_eweadn_x23se(se_padded, sizeof(se_padded), 0, &r));
    ASSERT_EQ_INT(1, octans_proto_parse_eweadn_x23se(fq_c_rid, sizeof(fq_c_rid), 1, &r));
    ASSERT_EQ_INT(64, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    ASSERT_EQ_INT(0, octans_proto_parse_eweadn_x23se(fq_c_rid, sizeof(fq_c_rid), 0, &r));
    ASSERT_EQ_INT(0, octans_proto_parse_eweadn_x23se(fq_c_any, sizeof(fq_c_any), 1, &r));
    ASSERT_EQ_INT(0, octans_proto_parse_eweadn_x23se(fq_c_rid, sizeof(fq_c_rid) - 1, 1, &r));
    fq_c_rid[1] = 0xEDu; /* Mouse status notification, not a battery sample. */
    ASSERT_EQ_INT(0, octans_proto_parse_eweadn_x23se(fq_c_rid, sizeof(fq_c_rid), 1, &r));
    se_a[9] = 0xFFu;
    ASSERT_EQ_INT(0, octans_proto_parse_eweadn_x23se(se_a, sizeof(se_a), 0, &r));

    /* #147: DeviceDriver.exe -> YJXUI SetBatteryInfo(level, charge), optional RID 0x00. */
    uint8_t se2_a[64] = {0xAAu, 0x30u, 0x01u, 0x0Bu, 0x2Eu, 0x2Eu, 0x00u, 0x00u, 73u, 0u, 0u};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_eweadn_x23se(se2_a, sizeof(se2_a), 2, &r));
    ASSERT_EQ_INT(73, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    uint8_t se2_b[65] = {0x00u, 0xAAu, 0x30u, 0x01u, 0x0Bu, 0x2Eu, 0x2Eu, 0x00u, 0x00u, 55u, 1u, 0u};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_eweadn_x23se(se2_b, sizeof(se2_b), 2, &r));
    ASSERT_EQ_INT(55, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    uint8_t se2_bad_lvl[64];
    memcpy(se2_bad_lvl, se2_a, sizeof(se2_bad_lvl));
    se2_bad_lvl[8] = 101u;
    ASSERT_EQ_INT(0, octans_proto_parse_eweadn_x23se(se2_bad_lvl, sizeof(se2_bad_lvl), 2, &r));
    uint8_t se2_bad_chg[64];
    memcpy(se2_bad_chg, se2_a, sizeof(se2_bad_chg));
    se2_bad_chg[9] = 3u;
    ASSERT_EQ_INT(0, octans_proto_parse_eweadn_x23se(se2_bad_chg, sizeof(se2_bad_chg), 2, &r));
    uint8_t se2_bad_cmd[64];
    memcpy(se2_bad_cmd, se2_a, sizeof(se2_bad_cmd));
    se2_bad_cmd[1] = 0x31u;
    ASSERT_EQ_INT(0, octans_proto_parse_eweadn_x23se(se2_bad_cmd, sizeof(se2_bad_cmd), 2, &r));
    octans_hid_info_t se = {.vid = 0xA8A5u, .pid = 0x2255u, .usage_page = 0xFF01u, .usage = 0x0010u};
    wcscpy(se.product, L"EWEADN X23SE");
    ASSERT_EQ_INT(1, octans_proto_skip_generic_iface(&se));
    /* #147: 关机后仍逐字节重复的固定帧不是可信电量，必须显示未知并保留旧采样时间。 */
    uint8_t se_live[64] = {0xF0,0x30,0xA5,0x95,0x2E,1,1,1,100,0};
    const uint8_t se_off[64] = {0xF0,0xED,0,5,3,0,0,0,1,1};
    octans_reading_init(&r);
    ASSERT_TRUE(octans_proto_parse_eweadn_x23se(se_live, sizeof(se_live), 1, &r));
    ASSERT_EQ_INT(-1, r.battery_percent);
    ASSERT_EQ_INT(1, r.cached_reading);
    ASSERT_EQ_INT(OCTANS_PWR_UNKNOWN, r.power_state);
    strcpy(r.stable_id, "x23se-test");
    r.kind = OCTANS_DEV_MOUSE;
    octans_merge_state_t se_merge;
    octans_merge_init(&se_merge);
    /* 只有尾字节不同的真实满电仍可显示，并建立有效采样时间。 */
    se_live[63] = 1;
    octans_reading_init(&r);
    ASSERT_TRUE(octans_proto_parse_eweadn_x23se(se_live, sizeof(se_live), 1, &r));
    strcpy(r.stable_id, "x23se-test");
    r.kind = OCTANS_DEV_MOUSE;
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(0, r.cached_reading);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    octans_merge_apply(&se_merge, &r, 1, 1000ULL);
    octans_device_view_t se_view;
    ASSERT_EQ_INT(1, (int)octans_merge_export(&se_merge, &se_view, 1));
    ASSERT_EQ_INT(1000, (int)se_view.updated_ms);
    /* 固定假满电只能显示未知，不能刷新真实采样时间或触发低电量。 */
    se_live[63] = 0;
    octans_reading_init(&r);
    ASSERT_TRUE(octans_proto_parse_eweadn_x23se(se_live, sizeof(se_live), 1, &r));
    strcpy(r.stable_id, "x23se-test");
    r.kind = OCTANS_DEV_MOUSE;
    octans_merge_apply(&se_merge, &r, 1, 2000ULL);
    ASSERT_EQ_INT(1, (int)octans_merge_export(&se_merge, &se_view, 1));
    ASSERT_EQ_INT(1000, (int)se_view.updated_ms);
    ASSERT_EQ_INT(-1, se_view.battery_percent);
    ASSERT_TRUE(se_view.cached_reading);
    ASSERT_TRUE(!se_view.is_low_battery);
    /* 恢复正常报文后重新显示电量并刷新采样时间。 */
    se_live[63] = 1;
    octans_reading_init(&r);
    ASSERT_TRUE(octans_proto_parse_eweadn_x23se(se_live, sizeof(se_live), 1, &r));
    strcpy(r.stable_id, "x23se-test");
    r.kind = OCTANS_DEV_MOUSE;
    octans_merge_apply(&se_merge, &r, 1, 3000ULL);
    ASSERT_EQ_INT(1, (int)octans_merge_export(&se_merge, &se_view, 1));
    ASSERT_EQ_INT(100, se_view.battery_percent);
    ASSERT_EQ_INT(3000, (int)se_view.updated_ms);
    ASSERT_TRUE(!se_view.cached_reading);
    ASSERT_TRUE(!octans_proto_parse_eweadn_x23se(se_off, sizeof(se_off), 1, &r));
    wcscpy(se.product, L"EWEADN X23 Pro");
    ASSERT_EQ_INT(0, octans_proto_skip_generic_iface(&se));

    /* 6. EWEADN X23 Pro yuandaxin (04F3:026F / 026E) Input Report 0x04 */
    /* Real receiver descriptor: the 0x04 push lives on the 0x000A input collection (IN=32, MI=01);
     * the Feature-only trigger sibling (IN=0, FEAT=136) and the system mouse/keyboard collections
     * with IN<6 must not match. Wired 026E keeps matching on any input-capable vendor collection. */
    octans_hid_info_t yinfo;
    memset(&yinfo, 0, sizeof(yinfo));
    yinfo.vid = 0x04F3u; yinfo.pid = 0x026Fu; yinfo.usage_page = 0x000Au; yinfo.interface_num = 1;
    strcpy(yinfo.group_key, "vid_04f3&pid_026f");
    yinfo.input_len = 32u;
    ASSERT_EQ_INT((int)VAR_INDEP_EWEADN_YDX, first_matching_variant_info(&yinfo));
    yinfo.input_len = 0u; yinfo.feature_len = 136u;
    ASSERT_EQ_INT(-1, first_matching_variant_info(&yinfo));
    yinfo.feature_len = 0u; yinfo.input_len = 3u;   /* consumer-control collection */
    ASSERT_EQ_INT(-1, first_matching_variant_info(&yinfo));
    yinfo.pid = 0x026Eu; yinfo.input_len = 8u;
    ASSERT_EQ_INT((int)VAR_INDEP_EWEADN_YDX, first_matching_variant_info(&yinfo));
    uint8_t ydx_ok[16] = {0x04, 1u, 2u, 4u, 91u, 1u};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_eweadn_ydx(ydx_ok, sizeof(ydx_ok), &r));
    ASSERT_EQ_INT(91, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    uint8_t ydx_off[16] = {0x04, 0u, 2u, 4u, 91u, 0u};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_eweadn_ydx(ydx_off, sizeof(ydx_off), &r));
    ASSERT_EQ_INT(1, r.asleep);

    /* 7. Real 04F3:026F frames: discharging 80% / charging 90% / charge complete 100% (flag stays 01) */
    const uint8_t ydx_dis[32] = {0x04, 0x01, 0x01, 0x02, 0x50, 0x00, 0x02, 0x00, 0x01, 0x11};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_eweadn_ydx(ydx_dis, sizeof(ydx_dis), &r));
    ASSERT_EQ_INT(80, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    const uint8_t ydx_chg[32] = {0x04, 0x01, 0x01, 0x02, 0x5A, 0x01, 0x02, 0x00, 0x01, 0x11};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_indep(ydx_chg, sizeof(ydx_chg), VAR_INDEP_EWEADN_YDX, &r));
    ASSERT_EQ_INT(90, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    const uint8_t ydx_full[32] = {0x04, 0x01, 0x01, 0x02, 0x64, 0x01, 0x02, 0x00, 0x01, 0x11};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_eweadn_ydx(ydx_full, sizeof(ydx_full), &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);
    uint8_t ydx_bad[32];
    memcpy(ydx_bad, ydx_dis, sizeof(ydx_bad));
    ydx_bad[4] = 0x65u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_eweadn_ydx(ydx_bad, sizeof(ydx_bad), &r));
    ASSERT_EQ_INT(0, octans_proto_parse_eweadn_ydx(ydx_dis, 4u, &r));
}

static void test_v1214_rapoo_gen1_ba_and_vgn_n75(void) {
    octans_proto_reading_t r;

    /* 1. Rapoo Gen-1 VT9 Air (0x1200 / 0x4400) exact match & wildcard fallback */
    ASSERT_EQ_INT((int)VAR_RAPOO_GEN1_BA, first_matching_variant(0x24AEu, 0x1200u, 0xFF00u, 0x0002u, 1));
    /* Wired 0x4400: verified on hardware that Report 0xBA lives on the 0x000E collection
     * (IN=OUT=32), while its 0x0002 sibling only carries 7B/10B 0xBB/0xBC reports. */
    ASSERT_EQ_INT((int)VAR_RAPOO_GEN1_BA, first_matching_variant(0x24AEu, 0x4400u, 0xFF00u, 0x000Eu, 1));
    /* Gen-2 mice still hit zero-write VAR_RAPOO_MOUSE_R7 first */
    ASSERT_EQ_INT((int)VAR_RAPOO_MOUSE_R7, first_matching_variant(0x24AEu, 0x1410u, 0xFF00u, 0x0002u, 1));
    /* Wildcard Gen-1 (e.g. VT9 Pro 0x1205/0x4405) falls through R7 to VAR_RAPOO_GEN1_BA */
    int found_gen1_fallback = 0;
    octans_hid_info_t info;
    memset(&info, 0, sizeof(info));
    info.vid = 0x24AEu; info.pid = 0x4405u; info.usage_page = 0xFF00u; info.usage = 0x0002u; info.interface_num = 1;
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (octans_proto_matches_iface(&g_protocols[i], &info) &&
            g_protocols[i].variant == VAR_RAPOO_GEN1_BA) {
            found_gen1_fallback = 1;
            break;
        }
    }
    ASSERT_EQ_INT(1, found_gen1_fallback);

    /* Rapoo Gen-1 0xBA packet builder & parser */
    uint8_t ba_req[33];
    octans_proto_build_rapoo_gen1_ba(ba_req);
    ASSERT_EQ_INT(0xBA, ba_req[0]);
    ASSERT_EQ_INT(0xFF, ba_req[1]);
    ASSERT_EQ_INT(0xAA, ba_req[2]);
    ASSERT_EQ_INT(0x00, ba_req[3]);

    uint8_t ba_raw_dis[32] = {0x01, 0x01, 78u};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_rapoo(ba_raw_dis, sizeof(ba_raw_dis), VAR_RAPOO_GEN1_BA, &r));
    ASSERT_EQ_INT(78, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);

    uint8_t ba_raw_chg[32] = {0x01, 0x02, 100u};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_rapoo(ba_raw_chg, sizeof(ba_raw_chg), VAR_RAPOO_GEN1_BA, &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    uint8_t ba_rid_chg[33] = {0xBA, 0x01, 0x02, 85u};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_rapoo(ba_rid_chg, sizeof(ba_rid_chg), VAR_RAPOO_GEN1_BA, &r));
    ASSERT_EQ_INT(85, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    /* Real wired 24AE:4400 reply (GetInputReport 0xBA, no report-id prefix): charging, pct=0x7F -> clamped to 100 */
    uint8_t ba_real[32] = {0x01, 0x02, 0x7F};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_rapoo(ba_real, sizeof(ba_real), VAR_RAPOO_GEN1_BA, &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    uint8_t ba_busy[33] = {0xBA, 0x00, 0x01, 50u};
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_rapoo(ba_busy, sizeof(ba_busy), VAR_RAPOO_GEN1_BA, &r));

    uint8_t ba_err[33] = {0xBA, 0x02, 0x01, 50u};
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_rapoo(ba_err, sizeof(ba_err), VAR_RAPOO_GEN1_BA, &r));

    uint8_t ba_bad_st[33] = {0xBA, 0x01, 0x00, 50u};
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_rapoo(ba_bad_st, sizeof(ba_bad_st), VAR_RAPOO_GEN1_BA, &r));

    /* 2. VGN N75 Pro 2.4G (320F:5088 weisheng) reply parsing with req_id=0 and len=6 */
    uint8_t vgn_n75_rep[33] = {0x04, 0x00, 0x00, 0x1A, 0x06, 0x00, 0x00, 0x00, 82u, 0x00};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_keyboard(vgn_n75_rep, sizeof(vgn_n75_rep), VAR_KB_ATK_EVISION, 0u, &r));
    ASSERT_EQ_INT(82, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);

    /* 3. VGN N75 V2 / V108 2.4G (391D:2A01/2A02 on FF02:0002) & Wired (391D:FFFF on FF02:0000) */
    ASSERT_EQ_INT((int)VAR_KB_MCHOSE_BY, first_matching_variant(0x391Du, 0x2A01u, 0xFF02u, 0x0002u, 1));
    ASSERT_EQ_INT((int)VAR_KB_MCHOSE_BY, first_matching_variant(0x391Du, 0x2A02u, 0xFF02u, 0x0002u, 1));
    ASSERT_EQ_INT((int)VAR_KB_MCHOSE_BY, first_matching_variant(0x391Du, 0x2003u, 0xFF02u, 0x0001u, 1));
    /* Ensure 2.4G dongle selects TX_OUTPUT_INTR 20B (not wired TX_FEATURE 520B) */
    memset(&info, 0, sizeof(info));
    info.vid = 0x391Du; info.pid = 0x2A01u; info.usage_page = 0xFF02u; info.usage = 0x0002u; info.interface_num = 1;
    int first_tx = -1;
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (octans_proto_matches_iface(&g_protocols[i], &info)) {
            first_tx = (int)g_protocols[i].tx;
            break;
        }
    }
    ASSERT_EQ_INT((int)TX_OUTPUT_INTR, first_tx);

    /* 4. Bluetooth HFP service node with long >128-char instance ID */
    char mac[16];
    ASSERT_EQ_INT(1, octans_bt_extract_mac(
        L"BTHENUM\\{0000111E-0000-1000-8000-00805F9B34FB}_VID&00010094_PID&0004_REV&0001_EXTRA\\7&12345678&0&407218CD9C16_C00000000",
        mac));
    ASSERT_EQ_INT(0, strcmp("407218cd9c16", mac));
}

static void test_v1215_rapoo_nl_scyrox_flydigi_v1_aula_w8k(void) {
    octans_proto_reading_t r;

    /* 1. Scyrox (3554:F5F4/F5F7/F517 wireless & F5F6/F515 wired before 3554:FFFF) */
    ASSERT_EQ_INT((int)VAR_COMPX_A_OUTPUT, first_matching_variant(0x3554u, 0xF5F4u, 0xFF02u, 0x0002u, 1));
    ASSERT_EQ_INT((int)VAR_COMPX_A_OUTPUT, first_matching_variant(0x3554u, 0xF5F7u, 0xFF02u, 0x0002u, 1));
    ASSERT_EQ_INT((int)VAR_COMPX_A_OUTPUT, first_matching_variant(0x3554u, 0xF517u, 0xFF02u, 0x0002u, 1));
    ASSERT_EQ_INT((int)VAR_COMPX_A_OUTPUT, first_matching_variant(0x3554u, 0xF5F6u, 0xFF02u, 0x0002u, 1));
    ASSERT_EQ_INT((int)VAR_COMPX_A_OUTPUT, first_matching_variant(0x3554u, 0xF515u, 0xFF02u, 0x0002u, 1));
    octans_hid_info_t info;
    memset(&info, 0, sizeof(info));
    info.vid = 0x3554u; info.pid = 0xF5F6u; info.usage_page = 0xFF02u; info.usage = 0x0002u; info.interface_num = 1;
    int scyrox_wired_ok = 0;
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (octans_proto_matches_iface(&g_protocols[i], &info)) {
            scyrox_wired_ok = (strcmp(g_protocols[i].brand, "Scyrox") == 0 &&
                               g_protocols[i].conn == OCTANS_CONN_WIRED);
            break;
        }
    }
    ASSERT_EQ_INT(1, scyrox_wired_ok);

    /* 2. Rapoo MT760 NL (24AE:186A/4510), VT7ULTRA NL (186B/4517), MT760/MT560/MT750 */
    ASSERT_EQ_INT((int)VAR_RAPOO_GEN1_BA, first_matching_variant(0x24AEu, 0x186Au, 0xFF00u, 0x000Eu, 2));
    ASSERT_EQ_INT((int)VAR_RAPOO_GEN1_BA, first_matching_variant(0x24AEu, 0x4510u, 0xFF00u, 0x000Eu, 2));
    ASSERT_EQ_INT((int)VAR_RAPOO_GEN1_BA, first_matching_variant(0x24AEu, 0x186Bu, 0xFF00u, 0x000Eu, 2));
    ASSERT_EQ_INT((int)VAR_RAPOO_GEN1_BA, first_matching_variant(0x24AEu, 0x1870u, 0xFF00u, 0x000Eu, 2));
    /* Passive 0xBB push from MouseForNearLink21E::RecvSlot (buf[5]=state, buf[6]=pct) */
    uint8_t nl_push[16] = {0xBB, 0, 0, 0, 0, 1u, 83u};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_rapoo(nl_push, sizeof(nl_push), VAR_RAPOO_GEN1_BA, &r));
    ASSERT_EQ_INT(83, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    nl_push[5] = 2u; nl_push[6] = 67u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_rapoo(nl_push, sizeof(nl_push), VAR_RAPOO_GEN1_BA, &r));
    ASSERT_EQ_INT(67, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    nl_push[5] = 0u; /* offline rejected */
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_rapoo(nl_push, sizeof(nl_push), VAR_RAPOO_GEN1_BA, &r));

    /* 3. AULA HERO68 MINI Air / HERO Air 8K Dongle (372E:106C -> VAR_KB_BYTECH_W8K, 103E -> wired) */
    ASSERT_EQ_INT((int)VAR_KB_BYTECH_W8K, first_matching_variant(0x372Eu, 0x106Cu, 0xFF60u, 0x0061u, 1));
    ASSERT_EQ_INT((int)VAR_KB_LEOBOG_BYTECH, first_matching_variant(0x372Eu, 0x103Eu, 0xFF60u, 0x0061u, 1));
    uint8_t inner[64], f20[20], ack20[20];
    octans_proto_build_leobog_bytech(0x06u, inner);
    octans_proto_build_bytech_w8k_frame(0x06u, 5u, 1u, 3u, inner, 14u, f20);
    ASSERT_EQ_INT(0x06, f20[0]);
    ASSERT_EQ_INT(0x66, f20[1]);
    uint8_t pt = 0, pc = 0, ps = 0;
    const uint8_t *hdr4 = NULL, *dp = NULL;
    size_t dl = 0;
    ASSERT_EQ_INT(1, octans_proto_parse_bytech_w8k_frame(f20, sizeof(f20), &pt, &pc, &ps, &hdr4, &dp, &dl));
    ASSERT_EQ_INT(5, pt);
    ASSERT_EQ_INT(1, pc);
    ASSERT_EQ_INT(3, ps);
    ASSERT_EQ_INT(14, (int)dl);
    ASSERT_EQ_INT(0, memcmp(dp, inner, 14u));
    /* Build & verify ACK frame (dlen == 0, same total/current/sync) */
    octans_proto_build_bytech_w8k_ack(0x06u, hdr4, ack20);
    ASSERT_EQ_INT(1, octans_proto_parse_bytech_w8k_frame(ack20, sizeof(ack20), &pt, &pc, &ps, NULL, NULL, &dl));
    ASSERT_EQ_INT(0, (int)dl);
    ASSERT_EQ_INT(5, pt);
    ASSERT_EQ_INT(1, pc);
    ASSERT_EQ_INT(3, ps);
    /* Bad checksum rejected */
    f20[19] ^= 0xFFu;
    ASSERT_EQ_INT(0, octans_proto_parse_bytech_w8k_frame(f20, sizeof(f20), &pt, &pc, &ps, NULL, NULL, &dl));

    /* 4. Flydigi V1 (Vader 3/4 Pro, Apex 3/4, Direwolf 2 — 04B4:2412 DInput HID) */
    ASSERT_EQ_INT((int)VAR_INDEP_FLYDIGI_V1, first_matching_variant(0x04B4u, 0x2412u, 0xFFA0u, 0x0001u, 2));
    ASSERT_EQ_INT((int)VAR_INDEP_FLYDIGI_V1, first_matching_variant(0x04B4u, 0x2410u, 0xFF00u, 0x0001u, 2));
    ASSERT_EQ_INT((int)VAR_INDEP_FLYDIGI_V1, first_matching_variant(0x04B5u, 0x2413u, 0xFFA0u, 0x0001u, 2));
    /* Standard gamepad collection (UP=0x0001) must NOT match VAR_INDEP_FLYDIGI_V1 */
    ASSERT_EQ_INT(-1, first_matching_variant(0x04B4u, 0x2412u, 0x0001u, 0x0005u, 0));
    octans_hid_info_t wolf = {.vid=0x04B4, .pid=0x2412, .product=L"Flydigi Direwolf 3",
        .interface_num=2, .usage_page=0xFFA0, .usage=1, .input_len=32, .output_len=32};
    ASSERT_EQ_INT(VAR_INDEP_FLYDIGI_V1, first_matching_variant_info(&wolf));
    wcscpy(wolf.manufacturer, L"Microsoft");
    ASSERT_EQ_INT(-1, first_matching_variant_info(&wolf));
    wolf.manufacturer[0]=0; wolf.interface_num=1;
    ASSERT_EQ_INT(VAR_INDEP_FLYDIGI_V1, first_matching_variant_info(&wolf));
    wolf.usage_page=1; wolf.usage=2; wolf.is_system_exclusive=1;
    ASSERT_EQ_INT(-1, first_matching_variant_info(&wolf));
    wolf.is_system_exclusive=0;
    wolf.interface_num=3; wolf.usage_page=0xFFEF; wolf.usage=0;
    wolf.input_len=wolf.output_len=wolf.feature_len=64;
    ASSERT_EQ_INT(-1, first_matching_variant_info(&wolf));
    octans_reading_init(&r);
    r.vid=wolf.vid; r.pid=wolf.pid; wcscpy(r.name, wolf.product);
    uint8_t beat[32] = {4,0xFE,0x66};
    ASSERT_TRUE(!octans_proto_parse_flydigi_v1(beat, sizeof(beat), &r));
    /* Synthetic DInput heartbeat, chip type must not override the link byte. */
    beat[1]=0xFF; beat[2]=0xF0; beat[3]=0x16; beat[11]=3; beat[12]=2; beat[13]=1; beat[15]=0xEC;
    ASSERT_TRUE(octans_proto_parse_flydigi_v1(beat, sizeof(beat), &r));
    ASSERT_EQ_INT(OCTANS_CONN_WIRED, r.conn);
    ASSERT_EQ_INT(60, r.battery_percent);
    beat[13]=0;
    ASSERT_TRUE(octans_proto_parse_flydigi_v1(beat, sizeof(beat), &r));
    ASSERT_EQ_INT(OCTANS_CONN_DONGLE_24G, r.conn);
    beat[1]=0xFE; beat[2]=0x77; /* operator packet with accidental EC */
    ASSERT_TRUE(!octans_proto_parse_flydigi_v1(beat, sizeof(beat), &r));
    beat[1]=0xFF; beat[2]=0xF0; beat[11]=0x1F;
    ASSERT_TRUE(octans_proto_parse_flydigi_v1(beat, sizeof(beat), &r));
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    ASSERT_EQ_INT(-1, r.battery_percent);
    beat[0]=5;
    ASSERT_TRUE(!octans_proto_parse_flydigi_v1(beat, sizeof(beat), &r));
    uint8_t fd1_req[12];
    octans_proto_build_flydigi_v1(fd1_req, sizeof(fd1_req));
    ASSERT_EQ_INT(0x05, fd1_req[0]);
    ASSERT_EQ_INT(0xEC, fd1_req[1]);
    /* Parse Vader 3 Pro DInput reply: buf[3]=dev_id(0x16), buf[11]=106 (50%), buf[12]=0(vendor), buf[13]=0(dongle), buf[15]=0xEC */
    uint8_t fd1_rep[32] = {0x04, 0, 0, 0x16, 0, 1, 2, 3, 4, 0x12, 0x34, 106u, 0u, 0u, 1u, 0xECu};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_flydigi_v1(fd1_rep, sizeof(fd1_rep), &r));
    ASSERT_EQ_INT(50, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_CONN_DONGLE_24G, r.conn);
    /* Wired (buf[13]=1) + full (buf[11]=114 -> 100%) */
    fd1_rep[11] = 114u; fd1_rep[13] = 1u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_flydigi_v1(fd1_rep, sizeof(fd1_rep), &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_CONN_WIRED, r.conn);
    /* Preserve an actual empty reading on other V1 controllers. */
    fd1_rep[11] = 0;
    octans_reading_init(&r);
    ASSERT_TRUE(octans_proto_parse_flydigi_v1(fd1_rep, sizeof(fd1_rep), &r));
    ASSERT_EQ_INT(0, r.battery_percent);
    fd1_rep[11] = 114;
    /* #157 Direwolf Gen1: buf[12] is 0x02, buf[13] alone distinguishes wired/2.4G. */
    uint8_t dw_event[32] = {4, 0xFE, 0x66, 1, 3, 0x3A, 1, 0x7E, 0, 0x7C, 0, 0x80, 0x8A};
    dw_event[11] = 2;
    dw_event[15] = 0xEC;
    ASSERT_TRUE(!octans_proto_parse_flydigi_v1(dw_event, sizeof(dw_event), &r));
    uint8_t dw1_raw[32] = {0x04, 0xFF, 0xF0, 0x19, 0x00, 0x1D, 0x21, 0x41,
                           0x5D, 0x27, 0x65, 0x00, 0x02, 0x01, 0x02, 0xEC};
    for (int wired = 0; wired <= 1; ++wired) {
        octans_reading_init(&r);
        dw1_raw[13] = (uint8_t)wired;
        ASSERT_TRUE(octans_proto_parse_flydigi_v1(dw1_raw, sizeof(dw1_raw), &r));
        ASSERT_TRUE(r.valid && !r.is_estimated);
        ASSERT_EQ_INT(-1, r.battery_percent);
        ASSERT_EQ_INT(OCTANS_PWR_UNKNOWN, r.power_state);
        ASSERT_EQ_INT(wired ? OCTANS_CONN_WIRED : OCTANS_CONN_DONGLE_24G, r.conn);
        octans_merge_state_t m;
        octans_merge_init(&m);
        r.kind = OCTANS_DEV_GAMEPAD;
        wcscpy(r.name, L"Flydigi Direwolf");
        strcpy(r.stable_id, "direwolf-test");
        octans_merge_apply(&m, &r, 1, 1000);
        octans_device_view_t v;
        ASSERT_EQ_INT(1, octans_merge_export(&m, &v, 1));
        ASSERT_TRUE(v.battery_percent == -1 && !v.is_low_battery && v.conn == r.conn);
    }
    dw1_raw[13] = 2;
    ASSERT_TRUE(!octans_proto_parse_flydigi_v1(dw1_raw, sizeof(dw1_raw), &r));
    dw1_raw[13] = 0;
    dw1_raw[1] = 0xFE;
    ASSERT_TRUE(!octans_proto_parse_flydigi_v1(dw1_raw, sizeof(dw1_raw), &r));
    dw1_raw[1] = 0xFF;
    /* A real battery nibble on the same frame keeps working and follows [13]. */
    dw1_raw[11] = 0x04u;
    dw1_raw[13] = 0u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_flydigi_v1(dw1_raw, sizeof(dw1_raw), &r));
    ASSERT_EQ_INT(80, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_CONN_DONGLE_24G, r.conn);
    dw1_raw[13] = 1u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_flydigi_v1(dw1_raw, sizeof(dw1_raw), &r));
    ASSERT_EQ_INT(80, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_CONN_WIRED, r.conn);
    /* Offline (dev_id == 0) rejected */
    fd1_rep[3] = 0u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_flydigi_v1(fd1_rep, sizeof(fd1_rep), &r));
}

static void test_v1216_ps4_ps5_and_eweadn_x23(void) {
    octans_proto_reading_t r;

    /* 1. EWEADN X23 Pro 04F3:026D match & st==2 full override */
    octans_hid_info_t yinfo;
    memset(&yinfo, 0, sizeof(yinfo));
    yinfo.vid = 0x04F3u; yinfo.pid = 0x026Du; yinfo.usage_page = 0x000Au; yinfo.input_len = 32u;
    ASSERT_EQ_INT((int)VAR_INDEP_EWEADN_YDX, first_matching_variant_info(&yinfo));
    uint8_t ydx_st2[16] = {0x04, 1u, 1u, 2u, 0u, 2u};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_eweadn_ydx(ydx_st2, sizeof(ydx_st2), &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);

    /* 2. PS5 DualSense (054C:0CE6) & DualSense Edge (054C:0DF2): USB 0x01 + BT 0x31 */
    ASSERT_EQ_INT((int)VAR_INDEP_DUALSENSE, first_matching_variant(0x054Cu, 0x0CE6u, 0x0001u, 0x0005u, 0));
    ASSERT_EQ_INT((int)VAR_INDEP_DUALSENSE, first_matching_variant(0x054Cu, 0x0DF2u, 0x0001u, 0x0005u, 0));
    uint8_t ps5_usb[64];
    memset(ps5_usb, 0, sizeof(ps5_usb));
    ps5_usb[0] = 0x01u;
    ps5_usb[53] = 0x17u; /* st=1 (charging), lvl=7 -> 75% */
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_indep(ps5_usb, sizeof(ps5_usb), VAR_INDEP_DUALSENSE, &r));
    ASSERT_EQ_INT(75, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    /* PS5 USB minimal 10B BT default report must be rejected */
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_indep(ps5_usb, 10u, VAR_INDEP_DUALSENSE, &r));
    /* PS5 Bluetooth Report 0x31 (78B): status[0] at buf[54] */
    uint8_t ps5_bt[78];
    memset(ps5_bt, 0, sizeof(ps5_bt));
    ps5_bt[0] = 0x31u;
    ps5_bt[54] = 0x06u; /* st=0 (discharging), lvl=6 -> 65% */
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_indep(ps5_bt, sizeof(ps5_bt), VAR_INDEP_DUALSENSE, &r));
    ASSERT_EQ_INT(65, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    ASSERT_EQ_INT(OCTANS_CONN_BLUETOOTH, r.conn);
    /* PS5 full (st=2) and error (st=0xF) */
    ps5_bt[54] = 0x20u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_indep(ps5_bt, sizeof(ps5_bt), VAR_INDEP_DUALSENSE, &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);
    ps5_bt[54] = 0xF0u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_indep(ps5_bt, sizeof(ps5_bt), VAR_INDEP_DUALSENSE, &r));

    /* 3. PS4 DualShock 4 (054C:05C4 / 09CC / 0BA0): USB 0x01 + BT 0x11 + Dongle 0BA0 */
    ASSERT_EQ_INT((int)VAR_INDEP_DUALSHOCK4, first_matching_variant(0x054Cu, 0x05C4u, 0x0001u, 0x0005u, 0));
    ASSERT_EQ_INT((int)VAR_INDEP_DUALSHOCK4, first_matching_variant(0x054Cu, 0x09CCu, 0x0001u, 0x0005u, 0));
    ASSERT_EQ_INT((int)VAR_INDEP_DUALSHOCK4, first_matching_variant(0x054Cu, 0x0BA0u, 0x0001u, 0x0005u, 0));
    /* DS4 USB Report 0x01 (64B): status[0] at buf[30], cable=1 (0x10), lvl=8 -> 85% charging */
    uint8_t ds4_usb[64];
    memset(ds4_usb, 0, sizeof(ds4_usb));
    ds4_usb[0] = 0x01u;
    ds4_usb[30] = 0x18u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_indep(ds4_usb, sizeof(ds4_usb), VAR_INDEP_DUALSHOCK4, &r));
    ASSERT_EQ_INT(85, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    /* DS4 USB Full: cable=1 + lvl=11 (0x1B) -> 100% FULL */
    ds4_usb[30] = 0x1Bu;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_indep(ds4_usb, sizeof(ds4_usb), VAR_INDEP_DUALSHOCK4, &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);
    /* DS4 USB charge error (0x1F) rejected */
    ds4_usb[30] = 0x1Fu;
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_indep(ds4_usb, sizeof(ds4_usb), VAR_INDEP_DUALSHOCK4, &r));
    /* DS4 Official Wireless Adapter (054C:0BA0): buf[31] bit2 == 1 -> asleep/disconnected */
    ds4_usb[30] = 0x05u;
    ds4_usb[31] = 0x04u;
    octans_reading_init(&r);
    r.conn = OCTANS_CONN_DONGLE_24G;
    ASSERT_EQ_INT(1, octans_proto_parse_indep(ds4_usb, sizeof(ds4_usb), VAR_INDEP_DUALSHOCK4, &r));
    ASSERT_EQ_INT(1, r.asleep);
    /* DS4 0BA0 connected (buf[31] bit2 == 0): lvl=5 -> 55% discharging */
    ds4_usb[31] = 0x00u;
    octans_reading_init(&r);
    r.conn = OCTANS_CONN_DONGLE_24G;
    ASSERT_EQ_INT(1, octans_proto_parse_indep(ds4_usb, sizeof(ds4_usb), VAR_INDEP_DUALSHOCK4, &r));
    ASSERT_EQ_INT(55, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    /* DS4 Bluetooth Report 0x11 (78B): status[0] at buf[32], lvl=10 (0x0A) -> 100% discharging */
    uint8_t ds4_bt[78];
    memset(ds4_bt, 0, sizeof(ds4_bt));
    ds4_bt[0] = 0x11u;
    ds4_bt[32] = 0x0Au;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_indep(ds4_bt, sizeof(ds4_bt), VAR_INDEP_DUALSHOCK4, &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    ASSERT_EQ_INT(OCTANS_CONN_BLUETOOTH, r.conn);
}

static void test_v1218_rapoo_v2m_4k(void) {
    /* RapooGameDev.exe verified: V2M 4K (0x16xx) & 1K wireless (0x12xx/0x18xx) use byte1=0xA5,
     * MT760 NL (0x186A) uses 0xF7, wired mice (0x40xx/0x41xx/0x44xx/0x45xx) use 0xFF. */
    ASSERT_EQ_INT(0xA5, octans_proto_rapoo_gen1_target(0x1601u)); /* VT9 Pro 4K (V2M) */
    ASSERT_EQ_INT(0xA5, octans_proto_rapoo_gen1_target(0x1610u)); /* VT9 4K (V2M) */
    ASSERT_EQ_INT(0xA5, octans_proto_rapoo_gen1_target(0x1616u)); /* VT9 Pro Mini 4K */
    ASSERT_EQ_INT(0xA5, octans_proto_rapoo_gen1_target(0x185Au)); /* VT9 Pro 1K */
    ASSERT_EQ_INT(0xA5, octans_proto_rapoo_gen1_target(0x1200u)); /* VT9 Air */
    ASSERT_EQ_INT(0xF7, octans_proto_rapoo_gen1_target(0x186Au)); /* MT760 NL */
    ASSERT_EQ_INT(0xFF, octans_proto_rapoo_gen1_target(0x418Au)); /* VT9 Pro Wired */
    ASSERT_EQ_INT(0xFF, octans_proto_rapoo_gen1_target(0x4400u)); /* VT9 Air Wired */
    ASSERT_EQ_INT(0xFF, octans_proto_rapoo_gen1_target(0x4510u)); /* MT760 NL Wired */

    /* Exact protocol table match for VT9 Pro 4K (24AE:1601) & 1K (24AE:185A) on UP=0xFF00:0x000E */
    ASSERT_EQ_INT((int)VAR_RAPOO_GEN1_BA, first_matching_variant(0x24AEu, 0x1601u, 0xFF00u, 0x000Eu, 1));
    ASSERT_EQ_INT((int)VAR_RAPOO_GEN1_BA, first_matching_variant(0x24AEu, 0x185Au, 0xFF00u, 0x000Eu, 1));
    /* Other V2M 4K PIDs (e.g. 0x1610 VT9 4K) match the 0xFFFF Gen-1 0x000E fallback */
    int found_4k_fallback = 0;
    octans_hid_info_t info;
    memset(&info, 0, sizeof(info));
    info.vid = 0x24AEu; info.pid = 0x1610u; info.usage_page = 0xFF00u; info.usage = 0x000Eu; info.interface_num = 1;
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (octans_proto_matches_iface(&g_protocols[i], &info) &&
            g_protocols[i].variant == VAR_RAPOO_GEN1_BA) {
            found_4k_fallback = 1;
            break;
        }
    }
    ASSERT_EQ_INT(1, found_4k_fallback);
}

static void test_v1219_vgn_vhub_suite(void) {
    octans_proto_reading_t r;

    /* 1. VGN ZHOU (周听 / 周听 Pro / Pro Max, 372E:10BB, HdServe: 0x55 0x65 0x01) */
    octans_hid_info_t zhou = {.vid=0x372E, .pid=0x10BB, .interface_num=3,
        .usage_page=0x000C, .usage=1, .input_len=3, .version=0x0100};
    ASSERT_TRUE(octans_proto_skip_generic_iface(&zhou));
    ASSERT_EQ_INT(-1, first_matching_variant_info(&zhou));
    zhou.input_len=zhou.output_len=32; zhou.feature_len=16;
    ASSERT_EQ_INT(-1, first_matching_variant_info(&zhou));
    zhou.input_len=zhou.output_len=64; zhou.usage_page=0xFF00;
    ASSERT_EQ_INT(VAR_INDEP_VGN_ZHOU, first_matching_variant_info(&zhou));
    zhou.is_system_exclusive=1;
    ASSERT_EQ_INT(-1, first_matching_variant_info(&zhou));
    uint8_t zhou_rid[64] = {0x55u, 0x65u, 87u};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_vgn_zhou(zhou_rid, sizeof(zhou_rid), &r));
    ASSERT_EQ_INT(87, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    uint8_t zhou_raw[63] = {0x65u, 42u};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_vgn_zhou(zhou_raw, sizeof(zhou_raw), &r));
    ASSERT_EQ_INT(42, r.battery_percent);
    uint8_t zhou_bad[4] = {0x55u, 0x65u, 0u};
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_vgn_zhou(zhou_bad, sizeof(zhou_bad), &r));

    /* 2. VGN Siren V2 (海妖 V2, 391D:0003/0005/0006/0010 & 040B:F779, LxServe: 0x02 0x0B 0x01) */
    ASSERT_EQ_INT((int)VAR_INDEP_VGN_SIREN_V2, first_matching_variant(0x391Du, 0x0003u, 0xFF00u, 0x0001u, 3));
    ASSERT_EQ_INT((int)VAR_INDEP_VGN_SIREN_V2, first_matching_variant(0x040Bu, 0xF779u, 0xFF00u, 0x0001u, 3));
    uint8_t siren_dis[64] = {0x02u, 0x0Bu, 0x01u, 0x00u, 7u}; /* (7+1)*10 = 80% */
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_vgn_siren_v2(siren_dis, sizeof(siren_dis), 0, &r));
    ASSERT_EQ_INT(80, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    uint8_t siren_low[64] = {0x02u, 0x0Bu, 0x01u, 0x00u, 0xFFu}; /* 0xFF -> 10% */
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_vgn_siren_v2(siren_low, sizeof(siren_low), 1, &r));
    ASSERT_EQ_INT(10, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    uint8_t siren_full[64] = {0x02u, 0x0Bu, 0x01u, 0x00u, 9u}; /* wired & 9 -> 100% full */
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_vgn_siren_v2(siren_full, sizeof(siren_full), 1, &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);

    /* 3. VGN Dragonfly King (蜻蜓王, 372E:10AC/10AD & 9981:6002/7002, FgServe) */
    ASSERT_EQ_INT((int)VAR_INDEP_VGN_KING, first_matching_variant(0x372Eu, 0x10ACu, 0xFF00u, 0x0001u, 2));
    ASSERT_EQ_INT((int)VAR_INDEP_VGN_KING, first_matching_variant(0x9981u, 0x6002u, 0xFF00u, 0x0001u, 2));
    uint8_t king_dis[64] = {0};
    king_dis[0] = 0x20u; king_dis[8] = 0x08u; king_dis[16] = 0x02u; king_dis[17] = 73u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_vgn_king(king_dis, sizeof(king_dis), &r));
    ASSERT_EQ_INT(73, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    king_dis[16] = 0x00u; king_dis[17] = 95u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_vgn_king(king_dis, sizeof(king_dis), &r));
    ASSERT_EQ_INT(95, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    /* 4. VGN LDMS (洛达 Falcon 3 Extreme / F1 V2 Extreme, 391D:102E/1A2A, 0xFFA0:0x0002) */
    ASSERT_EQ_INT(-1, first_matching_variant(0x391Du, 0x1A2Au, 0xFFA0u, 0x0002u, 1));
    uint8_t ldms_rep[33] = {0xA0u, 0x02u, 0x25u, 64u};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_vgn_ldms(ldms_rep, sizeof(ldms_rep), &r));
    ASSERT_EQ_INT(64, r.battery_percent);

    /* 5. VGN YJX mice (391D:1A03 / 3837:4042), Compx 391D mice (391D:1A05), Bytech 391D KB (391D:2A03) */
    ASSERT_EQ_INT((int)VAR_INDEP_EWEADN_FREQ, first_matching_variant(0x391Du, 0x1A03u, 0xFF01u, 0x0010u, 2));
    ASSERT_EQ_INT((int)VAR_INDEP_EWEADN_FREQ, first_matching_variant(0x3837u, 0x4042u, 0xFF01u, 0x0010u, 2));
    ASSERT_EQ_INT((int)VAR_INDEP_EWEADN_FREQ, first_matching_variant(0xA8A4u, 0x2355u, 0xFF01u, 0x0010u, 2));
    ASSERT_EQ_INT((int)VAR_COMPX_A_OUTPUT, first_matching_variant(0x391Du, 0x1A05u, 0xFF02u, 0x0002u, 1));
    ASSERT_EQ_INT((int)VAR_KB_MCHOSE_BY, first_matching_variant(0x391Du, 0x2A01u, 0xFF02u, 0x0002u, 1));
    ASSERT_EQ_INT((int)VAR_KB_MCHOSE_BY, first_matching_variant(0x258Au, 0x024Fu, 0xFF02u, 0x0002u, 1));
    ASSERT_EQ_INT((int)VAR_KB_LEOBOG_BYTECH, first_matching_variant(0x391Du, 0x2A03u, 0xFF60u, 0x0061u, 3));
}

/* LEOBOG LB-M1Pro (LX TECH 088D:052F dongle / 052E wired): CBMouse 0x0F Feature 33B. */
static void test_leobog_lbm1pro(void) {
    octans_proto_reading_t r;
    octans_hid_info_t info;

    /* Same VID on 062E must stay with the AULA SC580 variant. */
    ASSERT_EQ_INT((int)VAR_INDEP_AULA_SC580, first_matching_variant(0x088Du, 0x062Eu, 0xFF00u, 0x0001u, 1));

    memset(&info, 0, sizeof(info));
    info.vid = 0x088Du; info.pid = 0x052Fu; info.usage_page = 0xFF00u; info.usage = 0x0001u;
    info.interface_num = 1; info.feature_len = 33u;
    ASSERT_EQ_INT(VAR_INDEP_LBM1PRO, first_matching_variant_info(&info));
    info.pid = 0x052Eu;
    ASSERT_EQ_INT(VAR_INDEP_LBM1PRO, first_matching_variant_info(&info));
    info.feature_len = 65u;
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));
    info.feature_len = 33u;
    info.is_bluetooth = 1;
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));

    /* Real hardware frame: 87% discharging. */
    const uint8_t lb[33] = {0x0F, 0x00, 0x30, 0x00, 0x10, 0x01, 0x10, 0x4D, 0x35, 0x33, 0x36,
                            0x01, 0x06, 0x4C, 0x58, 0x11, 0x25, 0x02, 0x57, 0x00, 0xFF, 0x01,
                            0xFF, 0xD0, 0x00, 0x0C, 0x31, 0x7B, 0x00, 0x5B, 0x81, 0x2C, 0xC8};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_lbm1pro(lb, sizeof(lb), &r));
    ASSERT_EQ_INT(87, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);

    uint8_t m[33];
    memcpy(m, lb, sizeof(m));
    m[19] = 0x01u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_lbm1pro(m, sizeof(m), &r));
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    m[3] = 0x02u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_lbm1pro(m, sizeof(m), &r));
    ASSERT_EQ_INT(1, r.offline);

    m[3] = 0x01u; /* busy must not publish */
    ASSERT_EQ_INT(0, octans_proto_parse_lbm1pro(m, sizeof(m), &r));

    m[3] = 0x00u; m[18] = 0x00u;
    ASSERT_EQ_INT(0, octans_proto_parse_lbm1pro(m, sizeof(m), &r));
    m[18] = 0x65u; /* 101 out of range */
    ASSERT_EQ_INT(0, octans_proto_parse_lbm1pro(m, sizeof(m), &r));

    m[18] = 0x57u; m[2] = 0x31u; /* wrong command echo */
    ASSERT_EQ_INT(0, octans_proto_parse_lbm1pro(m, sizeof(m), &r));

    memcpy(m, lb, sizeof(m));
    ASSERT_TRUE(!octans_proto_parse_lbm1pro(m, 32, &r));
    m[7] ^= 1;
    ASSERT_TRUE(!octans_proto_parse_lbm1pro(m, 33, &r));
    m[7] ^= 1;
    m[19] = 2;
    ASSERT_TRUE(!octans_proto_parse_lbm1pro(m, 33, &r));
    m[19] = 1;
    m[18] = 100;
    octans_reading_init(&r);
    ASSERT_TRUE(octans_proto_parse_lbm1pro(m, 33, &r));
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);
    octans_reading_init(&r);
    ASSERT_TRUE(octans_proto_parse_lbm1pro(lb, 33, &r));
    /* #196: an event-only receiver can keep replying unchanged for 5 min. */
    for (uint64_t t = 1000; t <= 301000; t += 15000) {
        octans_lbm1pro_track(2, lb, t, &r);
        ASSERT_TRUE(!r.asleep && !r.cached_reading && r.power_state == OCTANS_PWR_DISCHARGING);
    }
    /* #187: a confirmed live toggle stops when this receiver sleeps. */
    memcpy(m, lb, sizeof(m));
    m[21] ^= 1;
    octans_lbm1pro_track(1, lb, 1000, &r);
    octans_lbm1pro_track(1, m, 16000, &r);
    octans_lbm1pro_track(1, lb, 31000, &r);
    octans_lbm1pro_track(1, lb, 120999, &r);
    ASSERT_TRUE(!r.asleep);
    octans_lbm1pro_track(1, lb, 121000, &r);
    ASSERT_TRUE(r.asleep && r.cached_reading && !r.offline);
    ASSERT_EQ_INT(OCTANS_PWR_SLEEPING, r.power_state);
    ASSERT_EQ_INT(87, r.battery_percent);
    octans_reading_init(&r);
    ASSERT_TRUE(octans_proto_parse_lbm1pro(lb, 33, &r));
    octans_lbm1pro_track(2, lb, 316000, &r);
    ASSERT_TRUE(!r.asleep);
    octans_lbm1pro_track(1, m, 136000, &r);
    ASSERT_TRUE(!r.asleep);
    r.offline = 1;
    octans_lbm1pro_track(1, m, 137000, &r);
    r.offline = 0;
    octans_lbm1pro_track(1, m, 150000, &r);
    octans_lbm1pro_track(1, m, 245000, &r);
    ASSERT_TRUE(!r.asleep);
    m[18]--;
    m[21] ^= 1;
    octans_lbm1pro_track(1, m, 260000, &r);
    m[21] ^= 1;
    octans_lbm1pro_track(1, m, 275000, &r);
    octans_lbm1pro_track(1, m, 365000, &r);
    ASSERT_TRUE(!r.asleep);
    for (unsigned i = 3; i < 12; ++i) octans_lbm1pro_track(i, m, 200000+i, &r);
    octans_lbm1pro_track(1, m, 300000, &r);
    ASSERT_TRUE(!r.asleep);
}

static void test_v1219_bugs_keychron_sc580_rk_atk(void) {
    octans_proto_reading_t r;
    octans_hid_info_t info;

    /* 1. AULA F99 2.4G charging-state & checksum fix (3554:FA09 FF02:0002 -> VAR_KB_MCHOSE_BY) */
    ASSERT_EQ_INT((int)VAR_KB_MCHOSE_BY, first_matching_variant(0x3554u, 0xFA09u, 0xFF02u, 0x0002u, 1));
    uint8_t f99_dis[20] = {0x13, 0x4A, 0x01, 0x00, 0x02, 74u, 0x02u}; /* low nibble=2 must NOT falsely show charging */
    f99_dis[19] = octans_crc_sum_range(f99_dis, 0u, 18u);
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_mchose_by(f99_dis, sizeof(f99_dis), 0, &r));
    ASSERT_EQ_INT(74, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    f99_dis[6] = 0x10u; f99_dis[19] = octans_crc_sum_range(f99_dis, 0u, 18u);
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_mchose_by(f99_dis, sizeof(f99_dis), 0, &r));
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    f99_dis[5] = 100u; f99_dis[6] = 0x11u; f99_dis[19] = octans_crc_sum_range(f99_dis, 0u, 18u);
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_mchose_by(f99_dis, sizeof(f99_dis), 0, &r));
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);
    /* #27 LEOBOG A75: unplugged at 100% (flags=0x01, chg=0) must NOT falsely show FULL/charging */
    f99_dis[5] = 100u; f99_dis[6] = 0x01u; f99_dis[19] = octans_crc_sum_range(f99_dis, 0u, 18u);
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_mchose_by(f99_dis, sizeof(f99_dis), 0, &r));
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    f99_dis[19] ^= 0xFFu; /* corrupted checksum rejected */
    ASSERT_EQ_INT(0, octans_proto_parse_mchose_by(f99_dis, sizeof(f99_dis), 0, &r));

    /* 2. KZZI periodic reconnect fix: AULA_GEN64 (0x0D reset_device) must NOT match non-AULA 0xFF00 */
    memset(&info, 0, sizeof(info));
    info.vid = 0x320Fu; info.pid = 0x22FBu; info.usage_page = 0xFF00u; info.usage = 0x0001u;
    wcsncpy(info.product, L"KZZI K75", 63);
    int kzzi_hit_aula_gen64 = 0;
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (g_protocols[i].variant == VAR_INDEP_AULA_GEN64 && octans_proto_matches_iface(&g_protocols[i], &info)) {
            kzzi_hit_aula_gen64 = 1;
        }
    }
    ASSERT_EQ_INT(0, kzzi_hit_aula_gen64);
    wcsncpy(info.product, L"AULA F87 Pro", 63);
    int aula_hit_gen64 = 0;
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (g_protocols[i].variant == VAR_INDEP_AULA_GEN64 && octans_proto_matches_iface(&g_protocols[i], &info)) {
            aula_hit_gen64 = 1;
        }
    }
    ASSERT_EQ_INT(1, aula_hit_gen64);

    /* 3. Keychron M3 1K (008C) / 4K (FF0A) / 8K (FFC1) while preserving Nape Pro (D026) */
    ASSERT_EQ_INT((int)VAR_INDEP_DARMOSHARK_TELINK, first_matching_variant(0x3434u, 0xD020u, 0x008Cu, 0x0001u, 1));
    ASSERT_EQ_INT((int)VAR_INDEP_DARMOSHARK_NORDIC, first_matching_variant(0x3434u, 0xD03Cu, 0xFF0Au, 0x0001u, 1));
    ASSERT_EQ_INT((int)VAR_INDEP_DARMOSHARK_NORDIC, first_matching_variant(0x3434u, 0xD049u, 0xFFC1u, 0x0001u, 1));
    ASSERT_EQ_INT((int)VAR_KB_KEYCHRON, first_matching_variant(0x3434u, 0xD026u, 0xFFC1u, 0x0001u, 1));
    const uint8_t kc_1k[21] = {0x51, 0x06, 0x05, 0x00, 0x34, 0x34, 0x20, 0xD0, 0x10, 0x01, 0x01, 88u, 0x01};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_darmoshark_telink(kc_1k, sizeof(kc_1k), &r));
    ASSERT_EQ_INT(88, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    uint8_t kc_4k[64] = {0};
    kc_4k[0] = 0x41u; kc_4k[3] = 0x01u; kc_4k[5] = 0x01u; kc_4k[6] = 77u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_darmoshark_nordic(kc_4k, sizeof(kc_4k), &r));
    ASSERT_EQ_INT(77, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    uint8_t kc_8k[64] = {0};
    kc_8k[0] = 0x41u; kc_8k[3] = 0x01u; kc_8k[10] = 0x03u; kc_8k[11] = 63u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_darmoshark_nordic(kc_8k, sizeof(kc_8k), &r));
    ASSERT_EQ_INT(63, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);

    /* 4. AULA SC580 (089D:062F / 088D:062E on FF00:0001, CDevSprime 0x0F Feature 33B) */
    ASSERT_EQ_INT((int)VAR_INDEP_AULA_SC580, first_matching_variant(0x089Du, 0x062Fu, 0xFF00u, 0x0001u, 1));
    ASSERT_EQ_INT((int)VAR_INDEP_AULA_SC580, first_matching_variant(0x088Du, 0x062Eu, 0xFF00u, 0x0001u, 1));
    ASSERT_EQ_INT((int)VAR_EWEADN_0X30, first_matching_variant(0x089Du, 0x062Fu, 0xFF01u, 0x0010u, 1));
    uint8_t sc_rep[33] = {0};
    sc_rep[0] = 0x0Fu; sc_rep[1] = 0x01u; sc_rep[2] = 0x30u; sc_rep[3] = 0x00u; sc_rep[14] = 78u; sc_rep[15] = 0x00u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_aula_sc580(sc_rep, sizeof(sc_rep), &r));
    ASSERT_EQ_INT(78, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    sc_rep[15] = 0x01u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_aula_sc580(sc_rep, sizeof(sc_rep), &r));
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    sc_rep[3] = 0x02u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_aula_sc580(sc_rep, sizeof(sc_rep), &r));
    ASSERT_EQ_INT(1, r.offline);
    sc_rep[3] = 0x01u; /* busy rejected */
    ASSERT_EQ_INT(0, octans_proto_parse_aula_sc580(sc_rep, sizeof(sc_rep), &r));

    /* 5. RK R65 (258A:014A) & RK987 (258A:005B) + 258A:01BB 2.4G; preserve Redragon M690 (258A:002F) */
    ASSERT_EQ_INT((int)VAR_KB_MCHOSE_BY, first_matching_variant(0x258Au, 0x014Au, 0xFF00u, 0x0001u, 1));
    ASSERT_EQ_INT((int)VAR_KB_MCHOSE_BY, first_matching_variant(0x258Au, 0x005Bu, 0xFF00u, 0x0001u, 1));
    ASSERT_EQ_INT((int)VAR_KB_MCHOSE_BY, first_matching_variant(0x258Au, 0x01BBu, 0xFF02u, 0x0002u, 1));
    ASSERT_EQ_INT((int)VAR_INDEP_REDRAGON_M690, first_matching_variant(0x258Au, 0x002Fu, 0xFF00u, 0x0001u, 1));

    /* 6. ATK HUB HOLTEK (373B:FFFF FF10:0001) & EVISION Nearlink (373B:FFFF FFB2:0001 RID 0x05) */
    ASSERT_EQ_INT((int)VAR_ATK_HOLTEK, first_matching_variant(0x373Bu, 0x10D8u, 0xFF10u, 0x0001u, 1));
    ASSERT_EQ_INT((int)VAR_KB_ATK_EVISION, first_matching_variant(0x373Bu, 0x108Cu, 0xFFB2u, 0x0001u, 1));
    uint8_t ht_rep[16] = {0x00u, 0x82u, 0, 0, 0, 0, 0, 0, 0, 85u, 1u};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_atk_holtek(ht_rep, sizeof(ht_rep), &r));
    ASSERT_EQ_INT(85, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    ht_rep[9] = (uint8_t)(0x80u | 62u);
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_atk_holtek(ht_rep, sizeof(ht_rep), &r));
    ASSERT_EQ_INT(62, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    ht_rep[10] = 0u; /* unlinked -> sleeping */
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_atk_holtek(ht_rep, sizeof(ht_rep), &r));
    ASSERT_EQ_INT(1, r.asleep);
    uint8_t nl_rep[64] = {0x05u, 0x00u, 0x00u, 0x1Au, 0x06u, 0x00u, 0x00u, 0x00u, 91u, 0x01u};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_keyboard(nl_rep, sizeof(nl_rep), VAR_KB_ATK_EVISION, 0u, &r));
    ASSERT_EQ_INT(91, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    /* 7. Flydigi V1 skips col02 per GameController.ServiceHandler.dll */
    memset(&info, 0, sizeof(info));
    info.vid = 0x04B4u; info.pid = 0x2412u; info.usage_page = 0xFFA0u; info.usage = 0x0001u; info.interface_num = 2;
    wcsncpy(info.path, L"\\\\?\\hid#vid_04b4&pid_2412&mi_02&col02#test", 511);
    int fd_col02 = 0;
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (g_protocols[i].variant == VAR_INDEP_FLYDIGI_V1 && octans_proto_matches_iface(&g_protocols[i], &info)) {
            fd_col02 = 1;
        }
    }
    ASSERT_EQ_INT(0, fd_col02);
}

static void test_v1220_mchose_gamesir_weikav(void) {
    octans_proto_reading_t r;
    octans_hid_info_t info;

    /* 1. MCHOSE 291D/41E4 Headset UP=0xFF90 (G9 Pro / V9 Pro receiver 291D:385D) */
    ASSERT_EQ_INT((int)VAR_INDEP_MCHOSE_V9, first_matching_variant(0x291Du, 0x385Du, 0xFF90u, 0x0001u, 3));
    ASSERT_EQ_INT((int)VAR_INDEP_MCHOSE_V9, first_matching_variant(0x41E4u, 0x385Du, 0xFF90u, 0x0001u, 3));
    const uint8_t mc_dis[64] = {0x55, 0x65, 90, 0x01};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_indep(mc_dis, sizeof(mc_dis), VAR_INDEP_MCHOSE_V9, &r));
    ASSERT_EQ_INT(90, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    const uint8_t mc_chg[64] = {0x55, 0x65, 50, 0x03};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_indep(mc_chg, sizeof(mc_chg), VAR_INDEP_MCHOSE_V9, &r));
    ASSERT_EQ_INT(50, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    /* 2. GameSir Super Nova (T4 Nova Pro) & Tarantula Pro (T3 Pro): 3537:103E/100E/1050 */
    memset(&info, 0, sizeof(info));
    info.vid = 0x3537u; info.pid = 0x103Eu; info.usage_page = 0xFF00u; info.usage = 0x0001u;
    info.output_len = 32u; info.input_len = 32u;
    int gs_hit = 0;
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (g_protocols[i].variant == VAR_INDEP_GAMESIR_SN && octans_proto_matches_iface(&g_protocols[i], &info)) {
            gs_hit = 1;
        }
    }
    ASSERT_EQ_INT(1, gs_hit);
    info.pid = 0x100Eu;
    gs_hit = 0;
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (g_protocols[i].variant == VAR_INDEP_GAMESIR_SN && octans_proto_matches_iface(&g_protocols[i], &info)) {
            gs_hit = 1;
        }
    }
    ASSERT_EQ_INT(1, gs_hit);
    info.pid = 0x1050u;
    gs_hit = 0;
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (g_protocols[i].variant == VAR_INDEP_GAMESIR_SN && octans_proto_matches_iface(&g_protocols[i], &info)) {
            gs_hit = 1;
        }
    }
    ASSERT_EQ_INT(1, gs_hit);
    /* Non-vendor gamepad collection (0x0001) or short len must NOT match */
    info.pid = 0x103Eu; info.usage_page = 0x0001u;
    gs_hit = 0;
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (g_protocols[i].variant == VAR_INDEP_GAMESIR_SN && octans_proto_matches_iface(&g_protocols[i], &info)) {
            gs_hit = 1;
        }
    }
    ASSERT_EQ_INT(0, gs_hit);
    uint8_t sn_rep[32] = {0x06, 0x0B, 0x0A, 0x01, 0x03, 0x01, 0x06, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 78};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_gamesir_sn(sn_rep, sizeof(sn_rep), &r));
    ASSERT_EQ_INT(78, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    sn_rep[13] = 0xFFu;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_gamesir_sn(sn_rep, sizeof(sn_rep), &r));
    ASSERT_EQ_INT(-1, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    ASSERT_EQ_INT(1, r.valid);
    uint8_t sn_unsol[32] = {0x06, 0x1A, 0x0A, 0x03, 0x03, 0, 0, 0, 0, 0, 0, 0, 0, 50};
    ASSERT_EQ_INT(0, octans_proto_parse_gamesir_sn(sn_unsol, sizeof(sn_unsol), &r));
    uint8_t sn_zero[32] = {0x06, 0x0B, 0x0A, 0x01, 0x00};
    ASSERT_EQ_INT(0, octans_proto_parse_gamesir_sn(sn_zero, sizeof(sn_zero), &r));

    /* 3. WEIKAV NUT75 (0C45:FEF9 UP=0xFF60:0x0061, guarded by NUT75 product name) */
    memset(&info, 0, sizeof(info));
    info.vid = 0x0C45u; info.pid = 0xFEF9u; info.usage_page = 0xFF60u; info.usage = 0x0061u;
    wcsncpy(info.product, L"NUT75 2.4G", 63);
    int nut_hit = -1;
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (octans_proto_matches_iface(&g_protocols[i], &info)) {
            nut_hit = (int)g_protocols[i].variant;
            break;
        }
    }
    ASSERT_EQ_INT((int)VAR_INDEP_AULA_KBD_AA, nut_hit);
    wcsncpy(info.product, L"Other Keyboard", 63);
    nut_hit = -1;
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (octans_proto_matches_iface(&g_protocols[i], &info)) {
            nut_hit = (int)g_protocols[i].variant;
            break;
        }
    }
    ASSERT_EQ_INT((int)VAR_KB_VIA_RAW, nut_hit);
    uint8_t nut_rep[65] = {0};
    nut_rep[0] = 0x00u; nut_rep[1] = 0x55u; nut_rep[2] = 0x10u; nut_rep[26] = 84u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_indep(nut_rep, sizeof(nut_rep), VAR_INDEP_AULA_KBD_AA, &r));
    ASSERT_EQ_INT(84, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
}

static void test_v1221_issues_batch(void) {
    octans_proto_reading_t r;
    octans_hid_info_t info;

    /* 1. #19 SONiX wired keyboard 320F:505E must NOT match any prototable row */
    ASSERT_EQ_INT(-1, first_matching_variant(0x320Fu, 0x505Eu, 0xFF1Cu, 0x0092u, 1));
    ASSERT_EQ_INT(-1, first_matching_variant(0x0C45u, 0x7903u, 0xFF1Cu, 0x0092u, 1));

    /* 2. #10 INCOTT G24 & #23 AULA SC900 Pro (PixArt 093A:522C/622C 0x09/0x89) */
    const uint8_t inc89_g24[9] = {0x09, 0x89, 69, 0x01, 0x03, 0x02, 0x00, 0x00, 0x5A};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_incott(inc89_g24, sizeof(inc89_g24), &r));
    ASSERT_EQ_INT(69, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    const uint8_t inc89_wired[9] = {0x09, 0x89, 88, 0x02, 0x03, 0x01, 0x00, 0x00, 0x5A};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_incott(inc89_wired, sizeof(inc89_wired), &r));
    ASSERT_EQ_INT(88, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_CONN_WIRED, r.conn);
    /* Missing 0x5A marker must reject 0x89 echo (never decode 0x89 as 9% charging!) */
    const uint8_t inc89_bad[9] = {0x09, 0x89, 69, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00};
    ASSERT_EQ_INT(0, octans_proto_parse_incott(inc89_bad, sizeof(inc89_bad), &r));
    /* Old firmware Input Report 0x09 layout [09, chg=1, batt=74, dpi=2, rate=3, 0, 0, 0] */
    const uint8_t inc_old_in[9] = {0x09, 0x01, 74, 0x02, 0x03, 0x00, 0x00, 0x00, 0x00};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_incott(inc_old_in, sizeof(inc_old_in), &r));
    ASSERT_EQ_INT(74, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    /* AULA SC900PRO product string on 093A:522C FF05:0001 MI=03 (33B) matches VAR_INDEP_AULA_SC900 */
    memset(&info, 0, sizeof(info));
    info.vid = 0x093Au; info.pid = 0x522Cu; info.usage_page = 0xFF05u; info.usage = 0x0001u;
    info.interface_num = 3; info.input_len = 33u;
    wcsncpy(info.product, L"SC900PRO", 63);
    ASSERT_EQ_INT((int)VAR_INDEP_AULA_SC900, first_matching_variant_info(&info));

    /* 3. #16 VALKYRIE VK M5 (374A:A322 RongYuan 0xF7 Report ID 0x03, canRead=0) */
    ASSERT_EQ_INT((int)VAR_KB_RONGYUAN_F7, first_matching_variant(0x374Au, 0xA322u, 0xFFFFu, 0x0002u, 2));
    uint8_t vkm5_awake[65] = {0x03, 0x00, 0x00, 0x62, 0x01, 0x00, 0x01, 0x02, 0x00, 0x00, 0x01};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_rongyuan_f7(vkm5_awake, sizeof(vkm5_awake), &r));
    ASSERT_EQ_INT(98, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_DEV_MOUSE, r.kind);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    uint8_t vkm5_sleep[65] = {0x03};
    ASSERT_EQ_INT(0, octans_proto_parse_rongyuan_f7(vkm5_sleep, sizeof(vkm5_sleep), &r));
    uint8_t vkm5_asleep[65] = {0x03, 0x00, 0x00, 0x00, 0x01, 0x01, 0x01, 0x02};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_rongyuan_f7(vkm5_asleep, sizeof(vkm5_asleep), &r));
    ASSERT_EQ_INT(1, r.asleep);

    /* 4. #20/#12/#17 Flydigi V1 nibble battery & V2 Direwolf 4 (FP4) */
    uint8_t fd1_v4p[32] = {0x04, 0, 0, 85u, 0, 1, 2, 3, 4, 0x12, 0x34, 0x04u, 0u, 0u, 1u, 0xECu};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_flydigi_v1(fd1_v4p, sizeof(fd1_v4p), &r));
    ASSERT_EQ_INT(80, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    fd1_v4p[11] = 0x13u; /* charging 60% */
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_flydigi_v1(fd1_v4p, sizeof(fd1_v4p), &r));
    ASSERT_EQ_INT(60, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    fd1_v4p[11] = 0x25u; /* full 100% */
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_flydigi_v1(fd1_v4p, sizeof(fd1_v4p), &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);
    fd1_v4p[11] = 0x30u; /* invalid status nibble */
    ASSERT_EQ_INT(0, octans_proto_parse_flydigi_v1(fd1_v4p, sizeof(fd1_v4p), &r));
    /* Direwolf 4 (FP4, dev_id=132) on 0x37D7 UP=0xFFA0:0x0000 */
    ASSERT_EQ_INT((int)VAR_INDEP_FLYDIGI_V2, first_matching_variant(0x37D7u, 0x2601u, 0xFFA0u, 0x0000u, 1));
    uint8_t dw4_rep[32] = {0x5A, 0xA5, 0x01, 0x00, 0x00, 132u, 0x01, 0, 0, 0, 0, 0x04};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_flydigi_v2(dw4_rep, sizeof(dw4_rep), 0x2601u, 1, &r));
    ASSERT_EQ_INT(80, r.battery_percent);
    ASSERT_TRUE(wcscmp(r.name, L"Flydigi Direwolf 4") == 0);

    /* 5. #8 GANSS GS3104T PRO (05AC:024F: MI=04 DSMW AA / MI=03 old desktop 20 01) & #15 LANGTU LT95 V2 */
    memset(&info, 0, sizeof(info));
    info.vid = 0x05ACu; info.pid = 0x024Fu; info.usage_page = 0xFF59u; info.usage = 0x0061u; info.interface_num = 4;
    wcsncpy(info.product, L"GS3104T-PRO 2.4G", 63);
    ASSERT_EQ_INT((int)VAR_INDEP_AULA_KBD_AA, first_matching_variant_info(&info));
    wcsncpy(info.product, L"Apple Magic Keyboard", 63);
    ASSERT_TRUE(first_matching_variant_info(&info) != (int)VAR_INDEP_AULA_KBD_AA);
    ASSERT_EQ_INT((int)VAR_INDEP_AULA_KBD_AA, first_matching_variant(0x0C45u, 0xFEFCu, 0xFF60u, 0x0061u, 1));
    memset(&info, 0, sizeof(info));
    info.vid = 0x0C45u; info.pid = 0x8006u; info.usage_page = 0xFF60u; info.usage = 0x0061u;
    wcsncpy(info.product, L"LT95V2-USB", 63);
    ASSERT_EQ_INT((int)VAR_INDEP_AULA_KBD_AA, first_matching_variant_info(&info));
    wcsncpy(info.product, L"Generic Keyboard", 63);
    ASSERT_TRUE(first_matching_variant_info(&info) != (int)VAR_INDEP_AULA_KBD_AA);

    /* 6. #6/#18 Rapoo VT3S MAX / VT7 MAX V2 / VT9 MAX V2 & #9 Beitong wildcard */
    ASSERT_EQ_INT(-1, first_matching_variant(0x24AEu, 0x1421u, 0xFF00u, 0x0002u, 1)); /* no input */
    ASSERT_EQ_INT((int)VAR_RAPOO_MOUSE_R7, first_matching_variant(0x24AEu, 0x1B07u, 0xFF00u, 0x0002u, 1));
    ASSERT_EQ_INT((int)VAR_RAPOO_MOUSE_R7, first_matching_variant(0x24AEu, 0x1B05u, 0xFF00u, 0x0002u, 1));
    ASSERT_EQ_INT((int)VAR_RAPOO_MOUSE_R7, first_matching_variant(0x24AEu, 0x1B08u, 0xFF00u, 0x0002u, 1));
    ASSERT_EQ_INT((int)VAR_INDEP_BEITONG_KP40, first_matching_variant(0x20BCu, 0x5128u, 0x00FFu, 0x0003u, 1));
}

static void test_v1222_issues_batch(void) {
    octans_proto_reading_t r;
    octans_hid_info_t info;

    /* 1. #24 CHAOS M1/M1 PRO/M2 PRO/M3 PRO (before 1915:FFFF Darmoshark wildcard) */
    ASSERT_EQ_INT((int)VAR_INDEP_CHAOS_M2, first_matching_variant(0x1915u, 0x540Cu, 0xFF0Au, 0x0001u, 1));
    ASSERT_EQ_INT((int)VAR_INDEP_CHAOS_M2, first_matching_variant(0x1915u, 0x540Bu, 0xFF00u, 0x0001u, 1));
    ASSERT_EQ_INT((int)VAR_INDEP_CHAOS_M2, first_matching_variant(0x1915u, 0x541Cu, 0xFF0Au, 0x0001u, 1));
    ASSERT_EQ_INT((int)VAR_INDEP_CHAOS_M2, first_matching_variant(0x1915u, 0x520Cu, 0xFF0Au, 0x0001u, 1));
    ASSERT_EQ_INT((int)VAR_INDEP_CHAOS_M2, first_matching_variant(0x1915u, 0x530Bu, 0xFF00u, 0x0001u, 1));
    ASSERT_EQ_INT((int)VAR_INDEP_CHAOS_M2, first_matching_variant(0x1915u, 0x550Cu, 0xFF0Au, 0x0001u, 1));
    /* Non-CHAOS 0x1915 still matches Darmoshark wildcard */
    ASSERT_EQ_INT((int)VAR_INDEP_DARMOSHARK_NORDIC, first_matching_variant(0x1915u, 0x1234u, 0xFF0Au, 0x0001u, 1));

    uint8_t ch_24g[65] = {0x02, 0x03, 75u, 0xAA, 0xBB}; /* stale residue at [3..4] ignored */
    octans_reading_init(&r);
    r.conn = OCTANS_CONN_DONGLE_24G;
    ASSERT_EQ_INT(1, octans_proto_parse_indep(ch_24g, sizeof(ch_24g), VAR_INDEP_CHAOS_M2, &r));
    ASSERT_EQ_INT(75, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    uint8_t ch_dpi[65] = {0x02, 0x02, 0x20, 0x03}; /* DPI1=800 */
    octans_reading_init(&r);
    r.conn = OCTANS_CONN_DONGLE_24G;
    ASSERT_EQ_INT(0, octans_proto_parse_indep(ch_dpi, sizeof(ch_dpi), VAR_INDEP_CHAOS_M2, &r));
    r.conn = OCTANS_CONN_WIRED;
    ASSERT_EQ_INT(1, octans_proto_parse_indep(ch_dpi, sizeof(ch_dpi), VAR_INDEP_CHAOS_M2, &r));
    ASSERT_EQ_INT(-1, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    /* 2. #26 iKF V11 Pro 7.1 (XearONE.exe CM002X1.Inf -> VAR_INDEP_MCHOSE_V9 55 65) */
    memset(&info, 0, sizeof(info));
    info.vid = 0x0D8Cu; info.pid = 0x0334u; info.usage_page = 0xFF00u;
    info.output_len = 64u; info.input_len = 64u;
    ASSERT_EQ_INT((int)VAR_INDEP_MCHOSE_V9, first_matching_variant_info(&info));
    info.vid = 0x20F8u; info.pid = 0xA962u;
    ASSERT_EQ_INT((int)VAR_INDEP_MCHOSE_V9, first_matching_variant_info(&info));
    info.vid = 0x0E6Au; info.pid = 0x0110u;
    /* #26 real hardware probe proved 0E6A:0110 exposes 32B 000C:0001 audio only (no 55 65 battery channel) */
    ASSERT_TRUE(first_matching_variant_info(&info) != (int)VAR_INDEP_MCHOSE_V9);
    /* Consumer control (output_len < 64) rejected */
    info.vid = 0x20F8u; info.pid = 0xA962u;
    info.output_len = 4u;
    ASSERT_TRUE(first_matching_variant_info(&info) != (int)VAR_INDEP_MCHOSE_V9);

    /* 3. #15 LANGTU LT95 / LT75 / LT75 Pro / F88 desktop driver (00 20 01 ... 21 -> 20 01 00 <pct>) */
    memset(&info, 0, sizeof(info));
    info.vid = 0x05ACu; info.pid = 0x024Fu; info.usage_page = 0xFF00u; info.interface_num = 3;
    wcsncpy(info.product, L"LT95PRO-2.4G", 63);
    ASSERT_EQ_INT((int)VAR_INDEP_LANGTU_20, first_matching_variant_info(&info));
    info.vid = 0x0C45u; info.pid = 0x8009u; info.interface_num = 2;
    wcsncpy(info.product, L"LT95PRO-USB", 63);
    ASSERT_EQ_INT((int)VAR_INDEP_LANGTU_20, first_matching_variant_info(&info));
    /* GANSS GS3104T PRO old batch (05AC:024F MI=03) uses VAR_INDEP_LANGTU_20; generic 05AC:024F does NOT */
    info.vid = 0x05ACu; info.pid = 0x024Fu; info.interface_num = 3;
    wcsncpy(info.product, L"GS3104T-PRO 2.4G", 63);
    ASSERT_EQ_INT((int)VAR_INDEP_LANGTU_20, first_matching_variant_info(&info));
    wcsncpy(info.product, L"Generic Keyboard", 63);
    ASSERT_TRUE(first_matching_variant_info(&info) != (int)VAR_INDEP_LANGTU_20);

    uint8_t lt_rep[33] = {0x00, 0x20, 0x01, 0x00, 88u};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_indep(lt_rep, sizeof(lt_rep), VAR_INDEP_LANGTU_20, &r));
    ASSERT_EQ_INT(88, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    uint8_t lt_rep_no0[32] = {0x20, 0x01, 0x00, 64u};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_indep(lt_rep_no0, sizeof(lt_rep_no0), VAR_INDEP_LANGTU_20, &r));
    ASSERT_EQ_INT(64, r.battery_percent);
    lt_rep[4] = 0u;
    ASSERT_EQ_INT(0, octans_proto_parse_indep(lt_rep, sizeof(lt_rep), VAR_INDEP_LANGTU_20, &r));

    /* 4. #28 Rapoo VT9 / Rapoo Gaming Device: transient missed poll (<120s) must NOT falsely show SLEEPING */
    octans_merge_state_t mr;
    octans_merge_init(&mr);
    octans_proto_reading_t rp;
    octans_reading_init(&rp);
    rp.valid = 1;
    rp.vid = 0x24AEu; rp.pid = 0x185Au;
    rp.kind = OCTANS_DEV_MOUSE; rp.conn = OCTANS_CONN_DONGLE_24G;
    rp.power_state = OCTANS_PWR_DISCHARGING; rp.battery_percent = 93;
    wcscpy(rp.brand, L"Rapoo"); wcscpy(rp.name, L"Rapoo Gaming Device");
    strcpy(rp.stable_id, "24ae:rapoo_vt9");
    octans_merge_apply(&mr, &rp, 1, 1000ULL);
    octans_device_view_t views[4];
    /* 15s later: missed passive window -> stays DISCHARGING */
    octans_merge_apply(&mr, NULL, 0, 16000ULL);
    ASSERT_EQ_INT(1, octans_merge_export(&mr, views, 4));
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, views[0].power_state);
    ASSERT_EQ_INT(93, views[0].battery_percent);
    /* 130s later: genuinely asleep -> transitions to SLEEPING */
    octans_merge_apply(&mr, NULL, 0, 131000ULL);
    ASSERT_EQ_INT(1, octans_merge_export(&mr, views, 4));
    ASSERT_EQ_INT(OCTANS_PWR_SLEEPING, views[0].power_state);
    ASSERT_EQ_INT(93, views[0].battery_percent);
}

static void test_v1223_dareu_a955(void) {
    octans_proto_reading_t r;
    octans_hid_info_t info;

    /* 1. Dareu A955 / A950 (OemDrv.exe: 260D:1074 2.4G, 1097 A955 USB, 1084 A950 USB, FEAT=17 any vendor UP) */
    memset(&info, 0, sizeof(info));
    info.vid = 0x260Du; info.pid = 0x1074u; info.usage_page = 0xFF00u; info.usage = 0x0001u;
    info.feature_len = 17u;
    ASSERT_EQ_INT((int)VAR_COMPX_B_FEATURE, first_matching_variant_info(&info));
    info.usage_page = 0xFF02u; info.usage = 0x0002u;
    ASSERT_EQ_INT((int)VAR_COMPX_B_FEATURE, first_matching_variant_info(&info));
    info.pid = 0x1097u;
    ASSERT_EQ_INT((int)VAR_COMPX_B_FEATURE, first_matching_variant_info(&info));
    info.pid = 0x1084u;
    ASSERT_EQ_INT((int)VAR_COMPX_B_FEATURE, first_matching_variant_info(&info));
    /* Non-17B Dareu 65B Feature on 0xFF00 must still fall through to VAR_INDEP_DAREU_TG */
    info.pid = 0x1234u; info.usage_page = 0xFF00u; info.usage = 0x0001u; info.feature_len = 65u;
    ASSERT_EQ_INT((int)VAR_INDEP_DAREU_TG, first_matching_variant_info(&info));
    /* System-exclusive collection rejected */
    info.pid = 0x1074u; info.feature_len = 17u; info.is_system_exclusive = 1;
    ASSERT_TRUE(first_matching_variant_info(&info) != (int)VAR_COMPX_B_FEATURE);

    /* 2. CompX Variant B Report 0x09 reply with all 3 checksum conventions (incl. no-RID sum) */
    uint8_t cx9[17] = {0x09, 0x04, 0x00, 0, 0, 0, 82u, 1u, 0x0F, 0xA0, 0, 0, 0, 0, 0, 0, 0};
    cx9[16] = octans_crc_compx(cx9);
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_compx(cx9, sizeof(cx9), &r));
    ASSERT_EQ_INT(82, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    cx9[16] = (uint8_t)((octans_crc_compx(cx9) + cx9[0]) & 0xFFu); /* 0x55 - sum(buf[1..15]) */
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_compx(cx9, sizeof(cx9), &r));
    ASSERT_EQ_INT(82, r.battery_percent);
}

/* #163: decode the unmodified report before applying a model-specific estimate. */
static void test_incott_reported_levels(void) {
    const uint8_t levels[] = {94, 57, 56, 46, 45};
    for (size_t i = 0; i < sizeof(levels); ++i) {
        for (int charging = 0; charging <= 1; ++charging) {
            const uint8_t raw = (uint8_t)(levels[i] | (charging ? 0x80u : 0u));
            const uint8_t push[33] = {0x09, raw, 0x24};
            const uint8_t feature[9] = {0x09, 0x89, raw, 0x01, 0x03, 0x02, 0, 0, 0x5A};
            octans_proto_reading_t r;
            octans_reading_init(&r);
            ASSERT_TRUE(octans_proto_parse_incott_push(push, sizeof(push), &r));
            ASSERT_EQ_INT(levels[i], r.battery_percent);
            ASSERT_EQ_INT(charging ? OCTANS_PWR_CHARGING : OCTANS_PWR_DISCHARGING, r.power_state);
            octans_reading_init(&r);
            ASSERT_TRUE(octans_proto_parse_incott(feature, sizeof(feature), &r));
            ASSERT_EQ_INT(levels[i], r.battery_percent);
            ASSERT_EQ_INT(charging ? OCTANS_PWR_CHARGING : OCTANS_PWR_DISCHARGING, r.power_state);
        }
    }
    octans_hid_info_t h = {0};
    h.vid = 0x093A;
    h.pid = 0x522C;
    wcscpy(h.product, L"INCOTT G24");
    int previous = 0;
    for (int pct = 1; pct <= 100; ++pct) {
        octans_proto_reading_t r;
        octans_reading_init(&r);
        uint8_t push[33] = {9, (uint8_t)pct, 0x24};
        ASSERT_TRUE(octans_proto_parse_incott_push(push, sizeof(push), &r));
        octans_incott_g24_estimate(&h, &r);
        ASSERT_TRUE(r.is_estimated && r.battery_percent >= previous && r.battery_percent <= 100);
        previous = r.battery_percent;
        if (pct == 45) ASSERT_EQ_INT(40, previous);
        if (pct == 57) ASSERT_EQ_INT(43, previous);
        if (pct >= 85 && pct <= 87) ASSERT_EQ_INT(pct + 5, previous);
        if (pct >= 94) ASSERT_EQ_INT(100, previous);
    }
    h.pid = 0x622C;
    uint8_t feature[9] = {9, 0x89, 94 | 0x80, 2, 3, 2, 0, 0, 0x5A};
    octans_proto_reading_t r;
    octans_reading_init(&r);
    ASSERT_TRUE(octans_proto_parse_incott(feature, sizeof(feature), &r));
    octans_incott_g24_estimate(&h, &r);
    ASSERT_EQ_INT(99, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    const wchar_t *others[] = {L"INCOTT G23 Pro", L"Wireless Gaming Mouse", L"INCOTT G240", L"AULA SC900"};
    for (size_t i = 0; i < sizeof(others)/sizeof(others[0]); ++i) {
        wcscpy(h.product, others[i]);
        octans_reading_init(&r);
        ASSERT_TRUE(octans_proto_parse_incott(feature, sizeof(feature), &r));
        octans_incott_g24_estimate(&h, &r);
        ASSERT_TRUE(!r.is_estimated && r.battery_percent == 94);
    }
}

static void test_incott_low_power_collections(void) {
    octans_hid_info_t info = {0};
    info.vid = 0x093Au;
    info.input_len = 33u;
    info.feature_len = 9u;
    wcscpy(info.product, L"INCOTT G24");
    const uint16_t products[] = {0x522Cu, 0x622Cu};
    const uint16_t pages[] = {0xFF05u, 0xFF00u};

    for (size_t i = 0; i < sizeof(products) / sizeof(products[0]); ++i) {
        info.pid = products[i];
        ASSERT_TRUE(octans_proto_is_incott_mouse(&info));
        for (size_t j = 0; j < sizeof(pages) / sizeof(pages[0]); ++j) {
            info.usage_page = pages[j];
            int listeners = 0, features = 0;
            for (size_t p = 0; p < g_protocols_count; ++p) {
                const proto_entry_t *e = &g_protocols[p];
                if (!octans_proto_matches_iface(e, &info)) continue;
                if (e->variant == VAR_INDEP_INCOTT_09) {
                    ++features;
                    ASSERT_EQ_INT(TX_FEATURE, e->tx);
                    ASSERT_EQ_INT(i ? OCTANS_CONN_WIRED : OCTANS_CONN_DONGLE_24G, e->conn);
                    continue;
                }
                ++listeners;
                ASSERT_EQ_INT(VAR_INDEP_AULA_SC900, e->variant);
                ASSERT_EQ_INT(TX_LISTEN, e->tx);
                ASSERT_TRUE(e->flags & PROTO_F_PASSIVE_ONLY);
                ASSERT_EQ_INT(i ? OCTANS_CONN_WIRED : OCTANS_CONN_DONGLE_24G, e->conn);
            }
            ASSERT_EQ_INT(i ? 0 : 1, listeners);
            ASSERT_EQ_INT(1, features);
            info.input_len = 0;
            ASSERT_EQ_INT(VAR_INDEP_INCOTT_09, first_matching_variant_info(&info));
            info.input_len = 33;
            info.is_bluetooth = 1;
            ASSERT_EQ_INT(-1, first_matching_variant_info(&info));
            info.is_bluetooth = 0;
        }
    }

    /* #10: G24 standard edition advertises no brand/model string. */
    info.pid = 0x522Cu;
    info.interface_num = 2;
    info.usage_page = 0xFF05u;
    info.usage = 1;
    info.output_len = 33;
    wcscpy(info.manufacturer, L"PIXART");
    wcscpy(info.product, L"Wireless Gaming Mouse");
    ASSERT_TRUE(octans_proto_is_incott_mouse(&info));
    ASSERT_TRUE(!octans_proto_incott_listen_only(&info));
    ASSERT_EQ_INT(VAR_INDEP_AULA_SC900, first_matching_variant_info(&info));
    int fallback_count = 0;
    for (size_t p = 0; p < g_protocols_count; ++p) {
        if (g_protocols[p].variant == VAR_INDEP_INCOTT_09 &&
            octans_proto_matches_iface(&g_protocols[p], &info)) ++fallback_count;
    }
    ASSERT_EQ_INT(1, fallback_count);
    octans_hid_info_t sibling = info;
    sibling.usage_page = 0xFF00u;
    sibling.interface_num = 1;
    sibling.input_len = sibling.output_len = 0;
    sibling.feature_len = 64;
    ASSERT_TRUE(octans_proto_is_incott_mouse(&sibling));
    ASSERT_EQ_INT(VAR_INDEP_INCOTT_09, first_matching_variant_info(&sibling));
    sibling.pid = 0x622Cu;
    ASSERT_TRUE(!octans_proto_is_incott_mouse(&sibling));
    info.feature_len = 0;
    ASSERT_EQ_INT(VAR_INDEP_AULA_SC900, first_matching_variant_info(&info));
    info.is_system_exclusive = 1;
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));
    info.is_system_exclusive = 0;
    info.interface_num = 3;
    ASSERT_TRUE(!octans_proto_is_incott_mouse(&info));
    info.interface_num = 2;
    wcscpy(info.manufacturer, L"Other");
    ASSERT_TRUE(!octans_proto_is_incott_mouse(&info));
    wcscpy(info.product, L"INCOTT G23 Pro");
    info.feature_len = 9;
    ASSERT_TRUE(octans_proto_incott_listen_only(&info));
    for (size_t p = 0; p < g_protocols_count; ++p) {
        if (g_protocols[p].variant == VAR_INDEP_INCOTT_09)
            ASSERT_TRUE(!octans_proto_matches_iface(&g_protocols[p], &info));
    }
    octans_proto_reading_t r;
    octans_reading_init(&r);
    uint8_t push[33] = {0x09, 0x89, 0x24};
    ASSERT_EQ_INT(1, octans_proto_parse_incott_push(push, sizeof(push), &r));
    ASSERT_EQ_INT(9, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    push[1] = 0;
    push[2] = 0;
    ASSERT_EQ_INT(0, octans_proto_parse_incott_push(push, sizeof(push), &r));
    ASSERT_EQ_INT(9, r.battery_percent);
    push[1] = 69;
    push[2] = 0xFF;
    ASSERT_EQ_INT(0, octans_proto_parse_incott_push(push, sizeof(push), &r));
    push[1] = 1;
    push[2] = 0x24;
    ASSERT_TRUE(octans_proto_parse_incott_push(push, sizeof(push), &r));
    ASSERT_EQ_INT(1, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    push[1] = 0;
    ASSERT_TRUE(!octans_proto_parse_incott_push(push, sizeof(push), &r));
    ASSERT_EQ_INT(1, r.battery_percent);
    push[1] = 0x81;
    ASSERT_TRUE(octans_proto_parse_incott_push(push, sizeof(push), &r));
    ASSERT_EQ_INT(1, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    ASSERT_TRUE(!octans_proto_parse_incott_push(push, 2, &r));
    push[1] = 0xE4;
    ASSERT_TRUE(octans_proto_parse_incott_push(push, sizeof(push), &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    push[1] = 0xE5;
    ASSERT_TRUE(!octans_proto_parse_incott_push(push, sizeof(push), &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    const uint8_t feature[9] = {0x09, 0x89, 0xC5, 0x02, 0, 0, 0, 0, 0x5A};
    ASSERT_EQ_INT(1, octans_proto_parse_incott(feature, sizeof(feature), &r));
    ASSERT_EQ_INT(69, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_CONN_WIRED, r.conn);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
}

static void test_aula_sc900_pro_8k(void) {
    octans_hid_info_t info;
    memset(&info, 0, sizeof(info));
    info.vid = 0x093Au; info.pid = 0x522Cu; info.usage_page = 0xFF05u; info.usage = 1u;
    info.input_len = 33u; info.output_len = 33u; info.feature_len = 9u; info.interface_num = 3;
    wcscpy(info.product, L"SC900PRO");
    ASSERT_EQ_INT(VAR_INDEP_AULA_SC900, first_matching_variant_info(&info));
    info.interface_num = 2;
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));
    info.interface_num = 3;
    wcscpy(info.product, L"INCOTT G23");
    ASSERT_EQ_INT(VAR_INDEP_AULA_SC900, first_matching_variant_info(&info));
    wcscpy(info.product, L"Wraith W1");
    ASSERT_TRUE(!octans_proto_is_incott_mouse(&info));
    ASSERT_EQ_INT(VAR_INDEP_INCOTT_09, first_matching_variant_info(&info));

    uint8_t report[33] = {0x09u, 0x5Fu, 0x10u};
    octans_proto_reading_t r;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_indep(report, sizeof(report), VAR_INDEP_AULA_SC900, &r));
    ASSERT_EQ_INT(95, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    report[1] = 0xE1u;
    ASSERT_EQ_INT(1, octans_proto_parse_aula_sc900(report, sizeof(report), &r));
    ASSERT_EQ_INT(97, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    report[1] = 0x7Fu;
    ASSERT_EQ_INT(0, octans_proto_parse_aula_sc900(report, sizeof(report), &r));
    report[1] = 0x50u; report[2] = 0x57u;
    ASSERT_EQ_INT(0, octans_proto_parse_aula_sc900(report, sizeof(report), &r));
    report[2] = 0x64u;
    ASSERT_EQ_INT(0, octans_proto_parse_aula_sc900(report, sizeof(report), &r));
}

static void test_aula_sc900_removal(void) {
    octans_merge_state_t merge;
    octans_merge_init(&merge);
    octans_proto_reading_t devices[2];
    octans_reading_init(&devices[0]);
    octans_reading_init(&devices[1]);
    devices[0].valid = 1;
    devices[0].drop_when_missing = 1;
    devices[0].vid = 0x093Au; devices[0].pid = 0x522Cu;
    devices[0].conn = OCTANS_CONN_DONGLE_24G; devices[0].kind = OCTANS_DEV_MOUSE;
    devices[0].battery_percent = 81;
    wcscpy(devices[0].name, L"SC900 Pro");
    devices[1].valid = 1;
    devices[1].vid = 0x093Au; devices[1].pid = 0x522Cu;
    devices[1].conn = OCTANS_CONN_DONGLE_24G; devices[1].kind = OCTANS_DEV_MOUSE;
    devices[1].battery_percent = 70;
    wcscpy(devices[1].name, L"INCOTT G23");

    octans_device_view_t views[2];
    octans_merge_apply(&merge, devices, 2, 1000);
    ASSERT_EQ_INT(2, (int)octans_merge_export(&merge, views, 2));
    octans_merge_apply(&merge, NULL, 0, 2000);
    ASSERT_EQ_INT(1, (int)octans_merge_export(&merge, views, 2));
    ASSERT_EQ_INT(0, wcscmp(L"INCOTT G23", views[0].name));
    ASSERT_EQ_INT(OCTANS_PWR_SLEEPING, views[0].power_state);
}

static void test_v1224_issues_batch(void) {
    octans_proto_reading_t r;
    octans_hid_info_t info;

    /* 1. #8 GANSS GS3104T PRO old batch (DeviceDriver.exe 1.0.0.3: MI_03 33B -> VAR_INDEP_LANGTU_20) */
    memset(&info, 0, sizeof(info));
    info.vid = 0x05ACu; info.pid = 0x024Fu; info.usage_page = 0xFF60u; info.usage = 0x0061u;
    info.interface_num = 3; info.input_len = 33u; info.output_len = 33u;
    wcscpy(info.product, L"GS3104T-PRO 2.4G");
    ASSERT_EQ_INT((int)VAR_INDEP_LANGTU_20, first_matching_variant_info(&info));

    /* #81 GS3108T-PRO old receiver shares the ID with the USB keyboard and other models. */
    octans_hid_info_t gs3108 = {
        .vid = 0x05ACu, .pid = 0x024Fu, .usage_page = 0xFF60u, .usage = 0x0061u,
        .input_len = 33u, .output_len = 33u, .interface_num = 3
    };
    wcscpy(gs3108.product, L"GS3108T-PRO 2.4G");
    ASSERT_EQ_INT(VAR_INDEP_LANGTU_20, first_matching_variant_info(&gs3108));
    wcscpy(gs3108.product, L"GS3108T-PRO");
    ASSERT_TRUE(first_matching_variant_info(&gs3108) != VAR_INDEP_LANGTU_20);
    wcscpy(gs3108.product, L"USB Keyboard");
    ASSERT_TRUE(first_matching_variant_info(&gs3108) != VAR_INDEP_LANGTU_20);
    wcscpy(gs3108.product, L"2.4G Dongle");
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (octans_proto_matches_iface(&g_protocols[i], &gs3108)) {
            ASSERT_TRUE(strcmp(g_protocols[i].brand, "GANSS") != 0);
            if (octans_dec16(g_protocols[i].pid, 2u) != 0xFFFFu) {
                ASSERT_EQ_INT(0, strcmp(g_protocols[i].brand, "XINMENG"));
            }
        }
    }
    wcscpy(gs3108.product, L"GS3108T-PRO 2.4G");
    gs3108.interface_num = 4;
    ASSERT_TRUE(first_matching_variant_info(&gs3108) != VAR_INDEP_LANGTU_20);
    gs3108.interface_num = 3;
    gs3108.output_len = 65u;
    ASSERT_TRUE(first_matching_variant_info(&gs3108) != VAR_INDEP_LANGTU_20);
    info.interface_num = 4; info.usage_page = 0xFF59u; info.input_len = 65u; info.output_len = 65u;
    ASSERT_EQ_INT((int)VAR_INDEP_AULA_KBD_AA, first_matching_variant_info(&info));
    const uint8_t ganss_reply[33] = {0x00u, 0x20u, 0x01u, 0x00u, 75u};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_indep(ganss_reply, sizeof(ganss_reply), VAR_INDEP_LANGTU_20, &r));
    ASSERT_EQ_INT(75, r.battery_percent);

    /* 2. #30 RAWM SA-MH01 (1915:232A 2.4G / 1915:232C Wired, 65B chunked JSON) */
    memset(&info, 0, sizeof(info));
    info.vid = 0x1915u; info.pid = 0x232Au; info.usage_page = 0xFF00u; info.usage = 0x0001u;
    info.interface_num = 2; info.input_len = 65u; info.output_len = 65u;
    wcscpy(info.product, L"RAWM Receiver");
    ASSERT_EQ_INT((int)VAR_INDEP_RAWM_JSON, first_matching_variant_info(&info));
    info.pid = 0x232Cu;
    ASSERT_EQ_INT((int)VAR_INDEP_RAWM_JSON, first_matching_variant_info(&info));

    /* Replay real SA-MH01 wireless 0xC0 chunked stream with duplicate tail bytes & idle 0x52 frame */
    const char *rawm_payload = "\xFF\xFF\xFF\xFF\x22\x06{\"r\":\"1.10.0\",\"rc\":24,\"dn\":\"SA-MH01\",\"pi\":9004,\"vi\":6421,\"battery\":85,\"chr\":0}";
    size_t rawm_plen = strlen(rawm_payload);
    uint8_t accum[256];
    size_t alen = 0;
    /* Idle ACK frame must be ignored */
    uint8_t idle_f[65] = {0x00u, 0xC0u, 0x52u, 0x00u, 0x0Cu};
    alen = octans_proto_rawm_append_chunk(idle_f, sizeof(idle_f), 1, accum, alen, sizeof(accum));
    ASSERT_EQ_INT(0, (int)alen);
    for (size_t off = 0; off < rawm_plen; off += 30u) {
        uint8_t f[65];
        memset(f, 0xAA, sizeof(f)); /* garbage tail simulates duplicate USB echo */
        size_t chunk = (rawm_plen - off > 30u) ? 30u : (rawm_plen - off);
        f[0] = 0x00u; f[1] = 0xC0u; f[2] = (uint8_t)(0x80u | chunk);
        memcpy(f + 3, rawm_payload + off, chunk);
        alen = octans_proto_rawm_append_chunk(f, sizeof(f), 1, accum, alen, sizeof(accum));
        if (off + chunk < rawm_plen) {
            /* Truncated JSON before closing '}' must be rejected */
            octans_reading_init(&r);
            ASSERT_EQ_INT(0, octans_proto_parse_rawm_json(accum, alen, &r));
        }
    }
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_rawm_json(accum, alen, &r));
    ASSERT_EQ_INT(85, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    ASSERT_EQ_INT(0, wcscmp(L"SA-MH01", r.name));
    /* Receiver-only JSON without battery must return 0 */
    const uint8_t rx_only[] = "\xFF\xFF\xFF\xFF\x10\x00{\"r\":\"1.0\",\"dn\":\"RAWM Receiver\"}";
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_rawm_json(rx_only, sizeof(rx_only) - 1u, &r));
    /* Charging JSON */
    const uint8_t rawm_chg[] = "{\"dn\":\"SA-MH01Pro\",\"battery\":62,\"chr\":1}";
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_rawm_json(rawm_chg, sizeof(rawm_chg) - 1u, &r));
    ASSERT_EQ_INT(62, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    ASSERT_EQ_INT(0, wcscmp(L"SA-MH01Pro", r.name));

    /* 3. #34 Edifier HECATE G3M Pro / G4M Pro (HECATE Connect 320F:7062..706F, checksum 0x0020) */
    memset(&info, 0, sizeof(info));
    info.vid = 0x320Fu; info.pid = 0x7064u; info.usage_page = 0xFF00u; info.usage = 0x0001u;
    info.input_len = 64u; info.output_len = 64u;
    ASSERT_EQ_INT((int)VAR_INDEP_HECATE_MOUSE_04, first_matching_variant_info(&info));
    info.pid = 0x7062u;
    ASSERT_EQ_INT((int)VAR_INDEP_HECATE_MOUSE_04, first_matching_variant_info(&info));
    info.usage_page = 0x0001u; info.usage = 0x0002u;
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));
    uint8_t hreq[64];
    octans_proto_build_hecate_mouse04(hreq);
    ASSERT_EQ_INT(0x04, hreq[0]);
    ASSERT_EQ_INT(0x20, hreq[1]);
    ASSERT_EQ_INT(0x1A, hreq[3]);
    ASSERT_EQ_INT(0x06, hreq[4]);
    const uint8_t hoff[16] = {0x04, 0x00, 0x00, 0x1A, 0, 0, 0, 0xFF, 80, 0x00};
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_hecate_mouse04(hoff, sizeof(hoff), &r));

    /* 4. #17 Flydigi Direwolf 4 XInput spoofed VID=0x045E UP=0xFFA0 + idx=4/idx=5 ack */
    memset(&info, 0, sizeof(info));
    info.vid = 0x045Eu; info.pid = 0x028Eu; info.usage_page = 0xFFA0u; info.usage = 0x0001u;
    info.interface_num = 1; info.input_len = 64u; info.output_len = 64u;
    ASSERT_EQ_INT((int)VAR_INDEP_FLYDIGI_V2, first_matching_variant_info(&info));
    info.usage_page = 0x0001u; info.usage = 0x0005u;
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));
    /* HeartBeatControllerCommandNewXInput idx=4 format (p[5]==0 && p[4]!=0) */
    const uint8_t fd_dw4[20] = {0x5A, 0xA5, 0x01, 0x10, 146u, 0x00, 0x11, 0x22, 0x33, 0x44, 0x04, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_flydigi_v2(fd_dw4, sizeof(fd_dw4), 0x028Eu, 1, &r));
    ASSERT_EQ_INT(80, r.battery_percent);
    ASSERT_EQ_INT(0, wcscmp(L"Flydigi Direwolf 4", r.name));

    /* 5. #18 Rapoo VT7 MAX V2 / VT9 MAX V2 / VT3S MAX V2 explicit PIDs */
    ASSERT_EQ_INT((int)VAR_RAPOO_MOUSE_R7, first_matching_variant(0x24AEu, 0x1B05u, 0xFF00u, 0x0002u, 2));
    ASSERT_EQ_INT((int)VAR_RAPOO_MOUSE_R7, first_matching_variant(0x24AEu, 0x4B05u, 0xFF00u, 0x0002u, 2));
    ASSERT_EQ_INT((int)VAR_RAPOO_MOUSE_R7, first_matching_variant(0x24AEu, 0x1B08u, 0xFF00u, 0x0002u, 2));
    ASSERT_EQ_INT((int)VAR_RAPOO_MOUSE_R7, first_matching_variant(0x24AEu, 0x4B08u, 0xFF00u, 0x0002u, 2));
    ASSERT_EQ_INT((int)VAR_RAPOO_MOUSE_R7, first_matching_variant(0x24AEu, 0x1B07u, 0xFF00u, 0x0002u, 2));
}

static void test_v1219_inphic_in10_and_beken(void) {
    octans_proto_reading_t r;

    /* 1. Live-captured 5-byte Inphic IN10 frame (03 93 40 01 51 -> 81%, discharging) */
    const uint8_t in10_live[5] = {0x03, 0x93, 0x40, 0x01, 0x51};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_beken_push(in10_live, sizeof(in10_live), &r));
    ASSERT_EQ_INT(81, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    ASSERT_EQ_INT(0, wcscmp(r.name, L"Inphic IN10"));

    octans_reading_init(&r);
    wcscpy(r.name, L"Inphic Wireless Mouse");
    ASSERT_EQ_INT(1, octans_proto_parse_beken_push(in10_live, sizeof(in10_live), &r));
    ASSERT_EQ_INT(81, r.battery_percent);
    ASSERT_EQ_INT(0, wcscmp(r.name, L"Inphic IN10"));

    /* Preserve explicit USB product string when already set */
    octans_reading_init(&r);
    wcscpy(r.name, L"Inphic IN10");
    ASSERT_EQ_INT(1, octans_proto_parse_beken_push(in10_live, sizeof(in10_live), &r));
    ASSERT_EQ_INT(0, wcscmp(r.name, L"Inphic IN10"));

    /* Charging & full frames for IN10 */
    const uint8_t in10_chg[5] = {0x03, 0x93, 0x40, 0x03, 0x3C};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_beken_push(in10_chg, sizeof(in10_chg), &r));
    ASSERT_EQ_INT(60, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    const uint8_t in10_full[5] = {0x03, 0x93, 0x40, 0x02, 0x00};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_beken_push(in10_full, sizeof(in10_full), &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);

    /* 2. Inphic HUB model ID table (hub.inphic.cn mouseNum) */
    static const struct {
        uint8_t id;
        const wchar_t *name;
    } k_cases[] = {
        {0x90u, L"Inphic IN9 Ultra"},
        {0x99u, L"Inphic INX"},
        {0x71u, L"Inphic IN10 Pro"},
        {0x74u, L"Inphic IN10 Max"},
        {0x41u, L"Inphic IN6"},
        {0x42u, L"Inphic IN9"},
        {0x95u, L"Inphic In9 Pro"},
    };
    for (size_t i = 0; i < sizeof(k_cases) / sizeof(k_cases[0]); ++i) {
        const uint8_t frm[5] = {0x03, k_cases[i].id, 0x40, 0x01, 70};
        octans_reading_init(&r);
        ASSERT_EQ_INT(1, octans_proto_parse_beken_push(frm, sizeof(frm), &r));
        ASSERT_EQ_INT(70, r.battery_percent);
        ASSERT_EQ_INT(0, wcscmp(r.name, k_cases[i].name));
    }

    /* 3. Interface matching guards for 1D57:FA65 rev 0x16 vs 0x18 & 0x1D57 wired fallback */
    octans_hid_info_t info;
    memset(&info, 0, sizeof(info));
    info.vid = 0x1D57u; info.pid = 0xFA65u; info.version = 0x0016u;
    info.usage_page = 0xFF00u; info.usage = 0x0001u; info.interface_num = 2;
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));

    info.usage_page = 0x000Au; info.usage = 0x0000u;
    int fa65_matches = 0;
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (octans_proto_matches_iface(&g_protocols[i], &info)) {
            ASSERT_EQ_INT((int)VAR_INDEP_BEKEN_PUSH, (int)g_protocols[i].variant);
            ASSERT_EQ_INT(0, (int)(g_protocols[i].flags & PROTO_F_WIRED));
            fa65_matches++;
        }
    }
    ASSERT_EQ_INT(1, fa65_matches);

    info.version = 0x0018u; info.usage_page = 0xFF00u; info.usage = 0x0001u;
    ASSERT_EQ_INT((int)VAR_INDEP_BEKEN_PUSH, first_matching_variant_info(&info));

    memset(&info, 0, sizeof(info));
    info.vid = 0x1D57u; info.pid = 0xFA70u; info.usage_page = 0x000Au; info.usage = 0x0000u; info.interface_num = 2;
    int wired_hit = 0;
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (octans_proto_matches_iface(&g_protocols[i], &info)) {
            ASSERT_EQ_INT((int)VAR_INDEP_BEKEN_PUSH, (int)g_protocols[i].variant);
            ASSERT_TRUE((g_protocols[i].flags & PROTO_F_WIRED) != 0);
            wired_hit++;
        }
    }
    ASSERT_EQ_INT(1, wired_hit);
}

static void test_delux_m618xsd(void) {
    octans_hid_info_t info;
    memset(&info, 0, sizeof(info));
    info.vid = 0x320Fu;
    info.pid = 0x221Du;
    info.usage_page = 0xFF1Cu;
    info.usage = 0x0092u;
    info.input_len = 64u;
    info.output_len = 64u;
    ASSERT_EQ_INT((int)VAR_INDEP_DELUX_M618, first_matching_variant_info(&info));

    info.vid = 0x248Au; info.pid = 0x5B50u; info.usage_page = 0xFF00u; info.usage = 0x0001u;
    ASSERT_EQ_INT((int)VAR_INDEP_DELUX_M618, first_matching_variant_info(&info));

    info.vid = 0x0C45u; info.pid = 0x1007u;
    ASSERT_EQ_INT((int)VAR_INDEP_DELUX_M618, first_matching_variant_info(&info));

    /* Negative: short output_len or system-exclusive must not match */
    info.vid = 0x320Fu; info.pid = 0x221Du; info.usage_page = 0xFF1Cu; info.usage = 0x0092u;
    info.output_len = 32u;
    ASSERT_TRUE(first_matching_variant_info(&info) != (int)VAR_INDEP_DELUX_M618);
    info.output_len = 64u;
    info.is_system_exclusive = 1;
    ASSERT_TRUE(first_matching_variant_info(&info) != (int)VAR_INDEP_DELUX_M618);

    /* Negative: ATK/VGN 320F:5088 must remain VAR_KB_ATK_EVISION */
    info.is_system_exclusive = 0;
    info.pid = 0x5088u;
    ASSERT_EQ_INT((int)VAR_KB_ATK_EVISION, first_matching_variant_info(&info));

    /* Packet builder */
    uint8_t req[64];
    octans_proto_build_delux_m618(req);
    ASSERT_EQ_INT(0x04, req[0]);
    ASSERT_EQ_INT(0x20, req[1]);
    ASSERT_EQ_INT(0x00, req[2]);
    ASSERT_EQ_INT(0x1A, req[3]);
    ASSERT_EQ_INT(0x06, req[4]);

    /* Parser: discharging, charging, full/clamped, offline, invalid */
    uint8_t rep[64];
    memset(rep, 0, sizeof(rep));
    rep[0] = 0x04u; rep[3] = 0x1Au; rep[8] = 87u; rep[9] = 0x00u;
    octans_proto_reading_t r;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_delux_m618(rep, sizeof(rep), &r));
    ASSERT_EQ_INT(1, r.valid);
    ASSERT_EQ_INT(87, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);

    rep[8] = 65u; rep[9] = 0x02u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_delux_m618(rep, sizeof(rep), &r));
    ASSERT_EQ_INT(65, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    rep[8] = 255u; rep[9] = 0x01u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_delux_m618(rep, sizeof(rep), &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);

    rep[8] = 0u; rep[9] = 0x00u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_delux_m618(rep, sizeof(rep), &r));
    ASSERT_EQ_INT(1, r.offline);
    ASSERT_EQ_INT(OCTANS_PWR_OFFLINE, r.power_state);

    rep[3] = 0x00u;
    ASSERT_EQ_INT(0, octans_proto_parse_delux_m618(rep, sizeof(rep), &r));
    ASSERT_EQ_INT(0, octans_proto_parse_delux_m618(rep, 9u, &r));
}

static void test_v1225_issues_batch(void) {
    octans_hid_info_t info;
    octans_proto_reading_t r;

    /* 1. #30 RAWM SA-MH01 full >512B (521B closing brace) JSON stream */
    const char *long_json =
        "{\"r\":\"1.10.0\",\"rc\":24,\"dn\":\"SA-MH01\",\"pi\":9004,\"vi\":6421,\"battery\":85,\"chr\":0,"
        "\"cpi\":800,\"polling\":1000,\"light\":48,\"cpi_l\":[400,800,1600,3200,0,0,0,0],"
        "\"cpi_l_c\":[1,2,6,4,0,0,0,0],\"ob\":0,\"addr\":\"00:00:00:00:00:00\","
        "\"esb_addr\":\"edfe06d17353c4dffafbfcfdfeff0001\",\"msg\":\"\",\"cn\":7,\"pm\":2,\"esb_ch\":0,"
        "\"lod\":2,\"lod_c\":0,\"kd\":[8,8,8,8,8,8,8],\"ms\":0,\"at\":0,\"as\":0,\"rctrl\":0,\"top\":0,"
        "\"atp\":1,\"co\":\"white\",\"lz\":1,\"st\":60,\"rf_ch\":40,\"crc\":1,\"lua\":0,\"noack\":0,"
        "\"ocn\":4,\"oci\":0,\"ocs\":[129,130,134,132],\"ec\":1,\"dgom\":1,\"sst\":\"PAW3395\"}";
    size_t jlen = strlen(long_json);
    ASSERT_TRUE(jlen > 500u);
    uint8_t rawm_acc[2048];
    size_t rawm_len = 0;
    size_t pos = 0;
    /* Prepend 7-byte header matching real SA-MH01 trace (closing brace at byte 521) */
    uint8_t pre_chunk[65];
    memset(pre_chunk, 0, sizeof(pre_chunk));
    pre_chunk[0] = 0x00u; pre_chunk[1] = 0xC0u; pre_chunk[2] = (uint8_t)(0x80u | 62u);
    pre_chunk[3] = 0xFFu; pre_chunk[4] = 0xFFu; pre_chunk[5] = 0xFFu; pre_chunk[6] = 0xFFu;
    pre_chunk[7] = 0x22u; pre_chunk[8] = 0x02u; pre_chunk[9] = 0x8Cu;
    memcpy(pre_chunk + 10, long_json, 55u);
    rawm_len = octans_proto_rawm_append_chunk(pre_chunk, sizeof(pre_chunk), 1, rawm_acc, rawm_len, sizeof(rawm_acc));
    pos = 55u;
    while (pos < jlen) {
        size_t take = (jlen - pos > 62u) ? 62u : (jlen - pos);
        uint8_t fr[65];
        memset(fr, 0, sizeof(fr));
        fr[0] = 0x00u; fr[1] = 0xC0u; fr[2] = (uint8_t)(0x80u | take);
        memcpy(fr + 3, long_json + pos, take);
        rawm_len = octans_proto_rawm_append_chunk(fr, sizeof(fr), 1, rawm_acc, rawm_len, sizeof(rawm_acc));
        pos += take;
    }
    ASSERT_TRUE(rawm_len >= 520u);
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_rawm_json(rawm_acc, rawm_len, &r));
    ASSERT_EQ_INT(85, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    ASSERT_EQ_INT(0, wcscmp(L"SA-MH01", r.name));

    /* 2. #35 AJAZZ AJ199 (25A7:FA7C/FA7B, UP=FF02:0002 OUT=0 FEAT=17 -> VAR_COMPX_B_FEATURE) + Wired/2.4G merge */
    memset(&info, 0, sizeof(info));
    info.vid = 0x25A7u; info.pid = 0xFA7Cu; info.usage_page = 0xFF02u; info.usage = 0x0002u;
    info.output_len = 0u; info.feature_len = 17u;
    ASSERT_EQ_INT((int)VAR_COMPX_B_FEATURE, first_matching_variant_info(&info));
    info.pid = 0xFA7Bu;
    ASSERT_EQ_INT((int)VAR_COMPX_B_FEATURE, first_matching_variant_info(&info));
    /* Pulsar X2 (OUT=17 FEAT=0) stays VAR_COMPX_A_OUTPUT */
    info.pid = 0xFA7Cu; info.output_len = 17u; info.feature_len = 0u;
    ASSERT_EQ_INT((int)VAR_COMPX_A_OUTPUT, first_matching_variant_info(&info));

    /* Wired + 2.4G unification into 1 single panel */
    octans_merge_state_t ms;
    octans_merge_init(&ms);
    octans_proto_reading_t pair[2];
    octans_reading_init(&pair[0]);
    octans_reading_init(&pair[1]);
    pair[0].valid = 1; pair[0].vid = 0x25A7u; pair[0].pid = 0xFA7Cu;
    pair[0].kind = OCTANS_DEV_MOUSE; pair[0].conn = OCTANS_CONN_DONGLE_24G;
    pair[0].battery_percent = 78; pair[0].power_state = OCTANS_PWR_DISCHARGING;
    wcscpy(pair[0].name, L"AJAZZ AJ199");
    strcpy(pair[0].stable_id, "hid:25a7:fa7c");
    pair[1].valid = 1; pair[1].vid = 0x25A7u; pair[1].pid = 0xFA7Bu;
    pair[1].kind = OCTANS_DEV_MOUSE; pair[1].conn = OCTANS_CONN_WIRED;
    pair[1].battery_percent = 79; pair[1].power_state = OCTANS_PWR_CHARGING;
    wcscpy(pair[1].name, L"AJAZZ AJ199 (Wired)");
    strcpy(pair[1].stable_id, "hid:25a7:fa7b");
    octans_merge_apply(&ms, pair, 2u, 1000u);
    octans_device_view_t views[4];
    ASSERT_EQ_INT(1, (int)octans_merge_export(&ms, views, 4u));
    ASSERT_EQ_INT(79, views[0].battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, views[0].power_state);

    /* 3. #36 AULA F98Pro V3 & Valkyrie VK75 / VK99 (DeviceDriver.exe 00 20 01 ... 21 -> VAR_INDEP_LANGTU_20) */
    memset(&info, 0, sizeof(info));
    info.vid = 0x05ACu; info.pid = 0x024Fu; info.interface_num = 3; info.usage_page = 0xFF00u; info.output_len = 33u;
    wcscpy(info.product, L"F98Pro V3 Dongle");
    ASSERT_EQ_INT((int)VAR_INDEP_LANGTU_20, first_matching_variant_info(&info));
    info.vid = 0x0C45u; info.pid = 0x800Au; info.interface_num = 0; wcscpy(info.product, L"AULA-F98Pro V3");
    ASSERT_EQ_INT((int)VAR_INDEP_LANGTU_20, first_matching_variant_info(&info));

    info.vid = 0x05ACu; info.pid = 0x024Fu; info.interface_num = 3; wcscpy(info.product, L"VK 75 Wireless Receiver");
    ASSERT_EQ_INT((int)VAR_INDEP_LANGTU_20, first_matching_variant_info(&info));
    wcscpy(info.product, L"2.4G Wireless Receiver");
    ASSERT_EQ_INT((int)VAR_INDEP_LANGTU_20, first_matching_variant_info(&info));
    info.interface_num = 2; wcscpy(info.product, L"Valkyrie 75");
    ASSERT_EQ_INT((int)VAR_INDEP_LANGTU_20, first_matching_variant_info(&info));
    info.vid = 0x0C45u; info.pid = 0xFEFEu; info.interface_num = 3; wcscpy(info.product, L"2.4G Dongle");
    ASSERT_EQ_INT((int)VAR_INDEP_LANGTU_20, first_matching_variant_info(&info));

    /* 4. MCHOSE R9 (3837:6013) & V9 Pro 2 (3837:6011) exact PIDs on any vendor UP + MC NOTIFY (0x04/0x22) */
    memset(&info, 0, sizeof(info));
    info.vid = 0x3837u; info.pid = 0x6013u; info.usage_page = 0xFF0Bu; info.usage = 0x0001u;
    info.output_len = 64u; info.input_len = 64u;
    ASSERT_EQ_INT((int)VAR_INDEP_MCHOSE_AUDIO_MC, first_matching_variant_info(&info));
    info.pid = 0x6011u; info.usage_page = 0xFFA0u;
    ASSERT_EQ_INT((int)VAR_INDEP_MCHOSE_AUDIO_MC, first_matching_variant_info(&info));
    info.pid = 0x6045u;
    ASSERT_EQ_INT((int)VAR_INDEP_MCHOSE_V9, first_matching_variant_info(&info));

    const uint8_t mc_notify[12] = {0x55, 0xAA, 0x01, 0x00, 0x03, 0x00, 0x04, 0x22, 0x01, 0xC8, 0x00, 0x00};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_mchose_audio_mc(mc_notify, sizeof(mc_notify), &r));
    ASSERT_EQ_INT(72, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    /* 5. #32 Dareu A98 (260D:0037 UP=000C:0001 FEAT=65 -> VAR_INDEP_DAREU_TG) + status/max_lvl parsing */
    memset(&info, 0, sizeof(info));
    info.vid = 0x260Du; info.pid = 0x0037u; info.interface_num = 3;
    info.usage_page = 0x000Cu; info.usage = 0x0001u; info.feature_len = 65u;
    ASSERT_EQ_INT((int)VAR_INDEP_DAREU_TG, first_matching_variant_info(&info));
    /* Negative: Consumer Control media keys (FEAT=0) must NOT match */
    info.feature_len = 0u;
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));

    uint8_t tg_rep[65];
    memset(tg_rep, 0, sizeof(tg_rep));
    tg_rep[0] = 0x00u; tg_rep[1] = 0x12u; /* target 1 | CMD_S_READY (2) */
    tg_rep[7] = 0x01u; /* charging */
    tg_rep[8] = 85u;   /* curr_lvl */
    tg_rep[9] = 100u;  /* max_lvl */
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_dareu_tg(tg_rep, sizeof(tg_rep), &r));
    ASSERT_EQ_INT(85, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    /* Step-scale max_lvl (3/4 -> 75%, discharging) */
    tg_rep[7] = 0x00u; tg_rep[8] = 3u; tg_rep[9] = 4u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_dareu_tg(tg_rep, sizeof(tg_rep), &r));
    ASSERT_EQ_INT(75, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
}

static void test_v1226_aj199_eweadn_a5_and_audit(void) {
    octans_hid_info_t info;
    octans_proto_reading_t r;

    /* 1. #35 AJAZZ AJ199: 25A7:FA7C (2.4G) & 25A7:FA7B (Wired) unified name -> single card merge */
    const proto_entry_t *e_wl = NULL, *e_wd = NULL;
    for (size_t i = 0; i < g_protocols_count; ++i) {
        uint16_t vid = octans_dec16(g_protocols[i].vid, 1u);
        uint16_t pid = octans_dec16(g_protocols[i].pid, 2u);
        if (vid == 0x25A7u && g_protocols[i].variant == VAR_COMPX_B_FEATURE) {
            if (pid == 0xFA7Cu) e_wl = &g_protocols[i];
            if (pid == 0xFA7Bu) e_wd = &g_protocols[i];
        }
    }
    ASSERT_TRUE(e_wl != NULL && e_wd != NULL);
    ASSERT_TRUE(strcmp(e_wl->name, "AJAZZ AJ199") == 0);
    ASSERT_TRUE(strcmp(e_wd->name, "AJAZZ AJ199") == 0);

    octans_merge_state_t ms;
    octans_merge_init(&ms);
    octans_proto_reading_t aj_rs[2];
    octans_reading_init(&aj_rs[0]);
    aj_rs[0].vid = 0x25A7u; aj_rs[0].pid = 0xFA7Cu;
    aj_rs[0].kind = OCTANS_DEV_MOUSE; aj_rs[0].conn = OCTANS_CONN_DONGLE_24G;
    wcscpy(aj_rs[0].brand, L"AJAZZ"); wcscpy(aj_rs[0].name, L"AJAZZ AJ199");
    strcpy(aj_rs[0].stable_id, "25a7:vid_25a7&pid_fa7c");
    aj_rs[0].battery_percent = 82; aj_rs[0].power_state = OCTANS_PWR_DISCHARGING; aj_rs[0].valid = 1;

    octans_reading_init(&aj_rs[1]);
    aj_rs[1].vid = 0x25A7u; aj_rs[1].pid = 0xFA7Bu;
    aj_rs[1].kind = OCTANS_DEV_MOUSE; aj_rs[1].conn = OCTANS_CONN_WIRED;
    wcscpy(aj_rs[1].brand, L"AJAZZ"); wcscpy(aj_rs[1].name, L"AJAZZ AJ199");
    strcpy(aj_rs[1].stable_id, "25a7:vid_25a7&pid_fa7b");
    aj_rs[1].battery_percent = 85; aj_rs[1].power_state = OCTANS_PWR_CHARGING; aj_rs[1].valid = 1;

    octans_merge_apply(&ms, aj_rs, 2, 1000);
    octans_device_view_t aj_views[4];
    size_t aj_cnt = octans_merge_export(&ms, aj_views, 4);
    ASSERT_EQ_INT(1, (int)aj_cnt);
    /* Both 2.4G and wired active in the same tick: keep 1 card showing 2.4G with CHARGING state. */
    ASSERT_EQ_INT(OCTANS_CONN_DONGLE_24G, aj_views[0].conn);
    ASSERT_EQ_INT(85, aj_views[0].battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, aj_views[0].power_state);

    /* 2. EWEADN A5 / A5 Pro / A5 Ultra (BYCOMBO4 CDevG5MS: 258A:0138 2.4G / 0136 Wired, 520B Feature 0x09) */
    memset(&info, 0, sizeof(info));
    info.vid = 0x258Au; info.pid = 0x0138u; info.usage_page = 0xFF02u; info.usage = 0x0002u;
    info.feature_len = 520u; info.input_len = 8u;
    ASSERT_EQ_INT((int)VAR_INDEP_BYCOMBO_G5MS, first_matching_variant_info(&info));
    info.pid = 0x0136u;
    ASSERT_EQ_INT((int)VAR_INDEP_BYCOMBO_G5MS, first_matching_variant_info(&info));
    /* Non-520B feature must NOT match VAR_INDEP_BYCOMBO_G5MS */
    info.feature_len = 20u;
    ASSERT_TRUE(first_matching_variant_info(&info) != (int)VAR_INDEP_BYCOMBO_G5MS);

    uint8_t g5_req[520];
    octans_proto_build_bycombo_g5ms(0x07u, 0x00u, g5_req, sizeof(g5_req));
    ASSERT_EQ_INT(0x09, g5_req[0]);
    ASSERT_EQ_INT(0x09, g5_req[1]); /* 0x07 + 0x00 + 0x01 + 0x01 */
    ASSERT_EQ_INT(0x07, g5_req[2]);
    octans_proto_build_bycombo_g5ms(0x09u, 0x01u, g5_req, sizeof(g5_req));
    ASSERT_EQ_INT(0x09, g5_req[0]);
    ASSERT_EQ_INT(0x0C, g5_req[1]); /* 0x09 + 0x01 + 0x01 + 0x01 */
    ASSERT_EQ_INT(0x09, g5_req[2]);

    uint8_t g5_resp[16];
    memset(g5_resp, 0, sizeof(g5_resp));
    g5_resp[0] = 0x09u; g5_resp[2] = 0x09u; g5_resp[8] = 74u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_bycombo_g5ms(g5_resp, sizeof(g5_resp), 0, &r));
    ASSERT_EQ_INT(74, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);

    octans_reading_init(&r);
    r.conn = OCTANS_CONN_WIRED;
    ASSERT_EQ_INT(1, octans_proto_parse_indep(g5_resp, sizeof(g5_resp), VAR_INDEP_BYCOMBO_G5MS, &r));
    ASSERT_EQ_INT(74, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    g5_resp[8] = 100u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_bycombo_g5ms(g5_resp, sizeof(g5_resp), 1, &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);

    g5_resp[8] = 0u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_bycombo_g5ms(g5_resp, sizeof(g5_resp), 0, &r));

    /* 3. Valkyrie 249A:5C2E / 249A:5E2E wired audit fix */
    ASSERT_EQ_INT((int)VAR_EWEADN_0X30, first_matching_variant(0x249Au, 0x5C2Eu, 0xFF01u, 0x0010u, -1));
    ASSERT_EQ_INT((int)VAR_EWEADN_0X30, first_matching_variant(0x249Au, 0x5E2Eu, 0xFF01u, 0x0010u, -1));
}

/* Logitech G PRO X SUPERLIGHT on 046D:C547 (LIGHTSPEED receiver, slot 1).
 * Frames below are captured from real hardware with `octans-cli probe`/HID++ walker. */
static void test_logitech_pro_x_superlight(void) {
    /* 1. DeviceInformation 0x0003 getDeviceInfo reply payload (unitId 3C1784E6):
     *    04 3C 17 84 E6 00 0C 40 93 C0 94 00 00 02 01 00
     *    pid 0x4093 + ext/wired pid 0xC094 both come from G HUB's devices_0001.json
     *    entry modelId "pro_x_wireless_mouse" (displayName "PRO X SUPERLIGHT"). */
    const uint8_t devinfo[16] = {0x04, 0x3C, 0x17, 0x84, 0xE6, 0x00,
                                 0x0C, 0x40, 0x93, 0xC0, 0x94, 0x00, 0x00, 0x02, 0x01, 0x00};
    octans_hidpp_ident_t ident;
    ASSERT_EQ_INT(1, octans_hidpp_parse_device_info(devinfo, sizeof(devinfo), &ident));
    ASSERT_EQ_INT(0x4093, ident.model_pid);
    ASSERT_EQ_INT(0xC094, ident.ext_model_pid);
    ASSERT_EQ_INT(1, ident.valid);

    const wchar_t *nm = octans_hidpp_model_name(ident.model_pid, ident.ext_model_pid);
    ASSERT_TRUE(nm != NULL);
    ASSERT_TRUE(nm && wcscmp(nm, L"PRO X SUPERLIGHT") == 0);

    /* Wired mode (046D:C094) reports the same ext pid but no packed wireless id. */
    ASSERT_TRUE(octans_hidpp_model_name(0x0000, 0xC094) != NULL);
    /* Unknown/zero ids must never be relabelled (no false positives for other mice). */
    ASSERT_TRUE(octans_hidpp_model_name(0x0000, 0x0000) == NULL);
    ASSERT_TRUE(octans_hidpp_model_name(0x4078, 0x0000) == NULL); /* GPW 2.4G must stay untouched */

    /* Truncated payload is rejected instead of reading past the buffer. */
    octans_hidpp_ident_t bad;
    ASSERT_EQ_INT(0, octans_hidpp_parse_device_info(devinfo, 8, &bad));

    /* 2. Receiver pid matrix: C547 is a Lightspeed receiver, the wired C094 is NOT,
     *    so the wired mouse keeps going through the single-device 0xFF path. */
    ASSERT_EQ_INT(1, octans_hidpp_is_receiver_pid(0xC547u, L"USB Receiver"));
    ASSERT_EQ_INT(0, octans_hidpp_is_receiver_pid(0xC094u, L"PRO X SUPERLIGHT"));
    ASSERT_EQ_INT(1, octans_hidpp_is_receiver_pid(0xC52Bu, NULL));

    /* 3. Unified battery 0x1004: caps "0F 07 01" (SoC supported) and fn1 "26 04 00 00"
     *    -> 38 %, discharging (captured on 046D:C547 slot 1). */
    const uint8_t caps[16] = {0x0F, 0x07, 0x01, 0x00};
    ASSERT_EQ_INT(1, (caps[1] & 0x02u) ? 1 : 0);
    const uint8_t status_discharging[16] = {0x26, 0x04, 0x00, 0x00};
    octans_proto_reading_t r;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_hidpp_parse_unified_battery_ex(status_discharging, 16, 1, &r));
    ASSERT_EQ_INT(38, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    ASSERT_EQ_INT(0, r.is_estimated);
    ASSERT_EQ_INT(1, r.valid);

    /* 4. Same mouse plugged in over USB (046D:C094, slot 0xFF) answered "26 04 01 01"
     *    -> 38 %, recharging (status 1). The percentage stays authoritative while charging. */
    const uint8_t status_charging[16] = {0x26, 0x04, 0x01, 0x01};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_hidpp_parse_unified_battery_ex(status_charging, 16, 1, &r));
    ASSERT_EQ_INT(38, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    /* status 2 (almost full) / 3 (full) follow the HID++ 0x1004 spec; the 100 % case is
     * additionally guarded by the 0x1000 "pct==0 while full" quirk below. */
    const uint8_t status_almost[16] = {0x63, 0x06, 0x02, 0x01};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_hidpp_parse_unified_battery_ex(status_almost, 16, 1, &r));
    ASSERT_EQ_INT(99, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    const uint8_t status_full[16] = {0x64, 0x08, 0x03, 0x01};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_hidpp_parse_unified_battery_ex(status_full, 16, 1, &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);

    /* 5. A receiver slot that answers ping but no battery feature must not fabricate 0 %:
     *    zeroed params are rejected by every battery parser. */
    const uint8_t zeros[16] = {0};
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_hidpp_parse_unified_battery_ex(zeros, 16, 1, &r));
    ASSERT_EQ_INT(0, octans_hidpp_parse_battery_status(zeros, 16, &r));
    ASSERT_EQ_INT(0, octans_hidpp_parse_battery_voltage(zeros, 16, &r));
}

static void test_v1228_issues_batch(void) {
    /* 1. #38 Logitech MX Lift Vertical BT dedup ("LIFT" vs "LIFT VERTICAL ERGONOMIC MOUSE") */
    octans_merge_state_t m;
    octans_merge_init(&m);

    octans_proto_reading_t lift[2];
    octans_reading_init(&lift[0]);
    lift[0].valid = 1;
    strcpy(lift[0].stable_id, "bt:BTHLE\\DEV_DBFBD2D48F4A");
    wcscpy(lift[0].brand, L"Bluetooth");
    wcscpy(lift[0].name, L"LIFT");
    lift[0].kind = OCTANS_DEV_OTHER;
    lift[0].conn = OCTANS_CONN_BLUETOOTH;
    lift[0].battery_percent = 100;
    lift[0].power_state = OCTANS_PWR_DISCHARGING;

    octans_reading_init(&lift[1]);
    lift[1].valid = 1;
    strcpy(lift[1].stable_id, "hidpp:046d:b031");
    wcscpy(lift[1].brand, L"Logitech");
    wcscpy(lift[1].name, L"LIFT VERTICAL ERGONOMIC MOUSE");
    lift[1].vid = 0x046Du;
    lift[1].pid = 0xB031u;
    lift[1].kind = OCTANS_DEV_MOUSE;
    lift[1].conn = OCTANS_CONN_BLUETOOTH;
    lift[1].battery_percent = 100;
    lift[1].power_state = OCTANS_PWR_DISCHARGING;

    octans_merge_apply(&m, lift, 2, 1000);
    octans_device_view_t views[8];
    size_t n = octans_merge_export(&m, views, 8);
    ASSERT_EQ_INT(1, (int)n);
    ASSERT_EQ_INT(OCTANS_DEV_MOUSE, views[0].kind);
    ASSERT_EQ_INT(0x046D, views[0].vid);

    /* Reverse order (HID++ first, Windows BT second) must also merge into 1 card */
    octans_merge_init(&m);
    octans_proto_reading_t lift_rev[2] = { lift[1], lift[0] };
    octans_merge_apply(&m, lift_rev, 2, 2000);
    n = octans_merge_export(&m, views, 8);
    ASSERT_EQ_INT(1, (int)n);

    /* Negative non-merge checks: distinct SKUs must NEVER cross-merge */
    octans_merge_init(&m);
    octans_proto_reading_t diff[2];
    octans_reading_init(&diff[0]);
    diff[0].valid = 1; strcpy(diff[0].stable_id, "bt:BTHLE\\DEV_111111111111");
    wcscpy(diff[0].name, L"G502"); diff[0].kind = OCTANS_DEV_MOUSE; diff[0].conn = OCTANS_CONN_BLUETOOTH; diff[0].battery_percent = 80;
    octans_reading_init(&diff[1]);
    diff[1].valid = 1; strcpy(diff[1].stable_id, "hidpp:046d:c547");
    wcscpy(diff[1].name, L"G502 X"); diff[1].vid = 0x046Du; diff[1].kind = OCTANS_DEV_MOUSE; diff[1].conn = OCTANS_CONN_BLUETOOTH; diff[1].battery_percent = 70;
    octans_merge_apply(&m, diff, 2, 3000);
    ASSERT_EQ_INT(2, (int)octans_merge_export(&m, views, 8));

    octans_merge_init(&m);
    wcscpy(diff[0].name, L"Viper V3");
    wcscpy(diff[1].name, L"Viper V3 Pro");
    octans_merge_apply(&m, diff, 2, 4000);
    ASSERT_EQ_INT(2, (int)octans_merge_export(&m, views, 8));

    /* 2. #39 AULA F87 Pro V2 (Aula Hub 2.9.3: 0C45:FEFE UP=FF60 33B + 38A6 wired UP=FF68 65B) */
    octans_hid_info_t info;
    memset(&info, 0, sizeof(info));
    info.vid = 0x0C45u; info.pid = 0xFEFEu;
    info.interface_num = 3; info.usage_page = 0xFF60u; info.usage = 0x0061u;
    info.input_len = 33u; info.output_len = 33u;
    wcscpy(info.product, L"AULA F87ProV2D Dongle");
    ASSERT_EQ_INT((int)VAR_INDEP_AULA_KBD_AA, first_matching_variant_info(&info));
    ASSERT_TRUE(octans_proto_is_aula_f87v2d_dongle(&info));
    ASSERT_EQ_INT(1, octans_proto_skip_generic_iface(&info));

    /* The auxiliary collection must also skip generic probes after a timeout. */
    info.interface_num = 4; info.usage_page = 0xFF59u; info.input_len = 65u; info.output_len = 65u;
    ASSERT_TRUE(first_matching_variant_info(&info) != (int)VAR_INDEP_AULA_KBD_AA);
    ASSERT_EQ_INT(1, octans_proto_skip_generic_iface(&info));
    wcscpy(info.product, L"AULA F87ProV2D  Dongle");
    ASSERT_TRUE(octans_proto_is_aula_f87v2d_dongle(&info));
    wcscpy(info.product, L"AULA F87ProV2Z Dongle");
    ASSERT_TRUE(!octans_proto_is_aula_f87v2d_dongle(&info));
    wcscpy(info.product, L"2.4G Dongle");
    ASSERT_EQ_INT(0, octans_proto_skip_generic_iface(&info));

    /* Wired F87ProV2D (38A6:2711 UP=FF68:0061 65B) matches VAR_INDEP_AULA_KBD_AA */
    memset(&info, 0, sizeof(info));
    info.vid = 0x38A6u; info.pid = 0x2711u;
    info.usage_page = 0xFF68u; info.usage = 0x0061u;
    info.input_len = 65u; info.output_len = 65u;
    wcscpy(info.product, L"AULA F87ProV2D");
    ASSERT_EQ_INT((int)VAR_INDEP_AULA_KBD_AA, first_matching_variant_info(&info));
    ASSERT_TRUE(!octans_proto_is_aula_f87v2d_dongle(&info));

    static const uint8_t f87_blocks[3][33] = {
        {0x00u, 0xAAu, 0x10u, 24u,  0u, 0u, 0u, 0u},
        {0x00u, 0xAAu, 0x10u, 24u, 24u, 0u, 0u, 0u},
        {0x00u, 0xAAu, 0x10u,  8u, 48u, 0u, 0u, 1u},
    };
    for (unsigned block = 0; block < 3u; ++block) {
        uint8_t req[33];
        octans_proto_build_aula_f87v2d_info(block, req);
        ASSERT_EQ_INT(0, memcmp(f87_blocks[block], req, sizeof(req)));
    }

    uint8_t f87_rep[33] = {0x00u, 0x55u, 0x10u, 0x18u};
    f87_rep[26] = 88u; f87_rep[27] = 2u; /* p[17]=88%, p[18]=2 charging */
    octans_proto_reading_t r;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_indep(f87_rep, sizeof(f87_rep), VAR_INDEP_AULA_KBD_AA, &r));
    ASSERT_EQ_INT(88, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    /* #74 Standard K03S: query only the status collection on the reported receiver. */
    memset(&info, 0, sizeof(info));
    info.vid = 0x10D6u; info.pid = 0x4801u; info.interface_num = 0;
    info.usage_page = 0xFF90u; info.usage = 0x0001u;
    info.input_len = 64u; info.output_len = 64u;
    wcscpy(info.product, L"XIBERIA K03S");
    ASSERT_EQ_INT((int)VAR_INDEP_XIBERIA_K03S, first_matching_variant_info(&info));
    info.usage_page = 0xFF82u;
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));
    info.usage_page = 0xFF90u;
    info.pid = 0x4800u;
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));
    info.pid = 0x4801u;
    wcscpy(info.product, L"XIBERIA K03S V2 PRO");
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));

    uint8_t k03s_status[64] = {0x55u, 0x10u, 0x01u, 0u, 1u, 0u, 0u, 0x80u | 78u};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_indep(k03s_status, sizeof(k03s_status), VAR_INDEP_XIBERIA_K03S, &r));
    ASSERT_EQ_INT(78, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_UNKNOWN, r.power_state);
    k03s_status[7] = 0xFFu;
    ASSERT_EQ_INT(0, octans_proto_parse_indep(k03s_status, sizeof(k03s_status), VAR_INDEP_XIBERIA_K03S, &r));
    k03s_status[7] = 0u;
    k03s_status[4] = 0u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_indep(k03s_status, sizeof(k03s_status), VAR_INDEP_XIBERIA_K03S, &r));
    ASSERT_TRUE(r.offline);
    ASSERT_EQ_INT(0, r.valid);
    k03s_status[0] = 0x41u;
    ASSERT_EQ_INT(0, octans_proto_parse_indep(k03s_status, sizeof(k03s_status), VAR_INDEP_XIBERIA_K03S, &r));

    /* 3. iKF V11 Pro 2.0 original XearONE dongle and earlier LinkCodec frame. */
    memset(&info, 0, sizeof(info));
    info.vid = 0x38B1u; info.pid = 0x3412u;
    info.usage_page = 0xFF00u; info.usage = 0x0001u;
    info.input_len = 64u; info.output_len = 64u;
    ASSERT_EQ_INT((int)VAR_INDEP_MCHOSE_V9, first_matching_variant_info(&info));

    uint8_t ikf_fa[64] = {0x03u, 0x55u, 0x80u, 0x00u, 0x0Au, 0x00u, 0xFFu, 0x00u, 0x06u, 0xFAu, 0x0Cu, 76u, 0u, 0u, 1u, 0xAAu};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_ikf_linkcodec(ikf_fa, sizeof(ikf_fa), &r));
    ASSERT_EQ_INT(76, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    /* 4. #52 CROCIRIS X7: d[4]==1 charging only, d[6]==1 full, d[7]==0 wired, d[8]==0 offline + dedup */
    const uint8_t x7_24g_false_chg[10] = {0x00, 0x55, 0x12, 0x05, 0x00, 0x02, 85, 0x00, 0x01, 0x01};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_crociris_x7(x7_24g_false_chg, sizeof(x7_24g_false_chg), &r));
    ASSERT_EQ_INT(85, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);

    const uint8_t x7_usb_full[10] = {0x00, 0x55, 0x12, 0x05, 0x00, 0x01, 100, 0x01, 0x00, 0x00};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_crociris_x7(x7_usb_full, sizeof(x7_usb_full), &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);
    ASSERT_EQ_INT(OCTANS_CONN_WIRED, r.conn);
    ASSERT_EQ_INT((int)VAR_INDEP_CROCIRIS_X7, first_matching_variant(0x36F9u, 0xAA23u, 0xFF0Au, 0x0001u, 2));

    octans_merge_init(&m);
    octans_proto_reading_t x7_pair[2];
    octans_reading_init(&x7_pair[0]);
    x7_pair[0].valid = 1; x7_pair[0].vid = 0x36F9u; x7_pair[0].pid = 0xAA20u;
    strcpy(x7_pair[0].stable_id, "36f9:aa20"); wcscpy(x7_pair[0].name, L"X7 Receiver 8K");
    x7_pair[0].kind = OCTANS_DEV_MOUSE; x7_pair[0].conn = OCTANS_CONN_DONGLE_24G;
    x7_pair[0].battery_percent = 80; x7_pair[0].power_state = OCTANS_PWR_DISCHARGING;
    octans_merge_apply(&m, &x7_pair[0], 1, 1000);
    /* Plugging USB cable brings X7 Pro Max Gaming Mouse (wired) while receiver reports offline */
    x7_pair[0].valid = 0; x7_pair[0].offline = 1; x7_pair[0].power_state = OCTANS_PWR_OFFLINE;
    octans_reading_init(&x7_pair[1]);
    x7_pair[1].valid = 1; x7_pair[1].vid = 0x36F9u; x7_pair[1].pid = 0xAA23u;
    strcpy(x7_pair[1].stable_id, "36f9:aa23"); wcscpy(x7_pair[1].name, L"X7 Pro Max Gaming Mouse");
    x7_pair[1].kind = OCTANS_DEV_MOUSE; x7_pair[1].conn = OCTANS_CONN_WIRED;
    x7_pair[1].battery_percent = 85; x7_pair[1].power_state = OCTANS_PWR_CHARGING;
    octans_merge_apply(&m, x7_pair, 2, 2000);
    ASSERT_EQ_INT(1, (int)octans_merge_export(&m, views, 8));
    ASSERT_EQ_INT(OCTANS_CONN_WIRED, views[0].conn);
    ASSERT_EQ_INT(85, views[0].battery_percent);
    ASSERT_TRUE(wcscmp(views[0].name, L"X7 Pro Max Gaming Mouse") == 0);

    /* 5. #51 PMO Aurora80 (36B0:3002/3004) + #45 VIA/ATK_HFD reject bogus 0% */
    ASSERT_EQ_INT((int)VAR_KB_WOB_ZEN65, first_matching_variant(0x36B0u, 0x3002u, 0xFF60u, 0x0061u, 1));
    ASSERT_EQ_INT((int)VAR_KB_WOB_ZEN65, first_matching_variant(0x36B0u, 0x3004u, 0xFF60u, 0x0061u, 1));
    const uint8_t via_zero[33] = {0x00, 0x08, 0x00, 0x07, 0x00};
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_keyboard(via_zero, sizeof(via_zero), VAR_KB_VIA_RAW, 0u, &r));
    const uint8_t hfd_zero[33] = {0x00, 0x02, 0x00, 0x00, 0x00, 0x00};
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_keyboard(hfd_zero, sizeof(hfd_zero), VAR_KB_ATK_HFD, 0u, &r));
    const uint8_t pmo_zero[12] = {0x00, 0xAA, 0x30, 0x00, 0x00, 0x18, 0, 0, 0x55, 0, 0, 0};
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_wob_zen65(pmo_zero, sizeof(pmo_zero), &r));
    /* #194 cold-start NAK followed by the actual Aurora80 session. */
    octans_hid_info_t aurora = {.vid=0x36B0u, .pid=0x3002u, .interface_num=1,
        .usage_page=0xFF60u, .usage=0x0061u, .input_len=33u, .output_len=33u};
    wcscpy(aurora.product, L"Aurora80 RGB");
    ASSERT_EQ_INT(VAR_KB_WOB_ZEN65, first_matching_variant_info(&aurora));
    ASSERT_TRUE(octans_proto_skip_generic_iface(&aurora));
    aurora.pid = 0x3004u;
    ASSERT_EQ_INT(0, octans_proto_skip_generic_iface(&aurora));
    uint8_t session[33] = {0,0xAA,0x30,0,0,0x18,0,0,0x0F};
    ASSERT_EQ_INT(0, octans_proto_parse_wob_zen65(session, sizeof(session), &r));
    session[2] = 0x10; session[8] = 0x55; session[10] = 0xB0;
    ASSERT_EQ_INT(0, octans_proto_parse_wob_zen65(session, sizeof(session), &r));
    session[2] = 0x30; session[9] = 0x4D; session[10] = 0;
    ASSERT_TRUE(octans_proto_parse_wob_zen65(session, sizeof(session), &r));
    ASSERT_EQ_INT(77, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    session[2] = 0x11; session[9] = 0;
    ASSERT_EQ_INT(0, octans_proto_parse_wob_zen65(session, sizeof(session), &r));

    /* 6. #47 Incott G23 Pro (093A:522C / 622C persistent 0x09 push) */
    memset(&info, 0, sizeof(info));
    info.vid = 0x093Au; info.pid = 0x522Cu; info.interface_num = 3;
    info.usage_page = 0xFF05u; info.usage = 0x0001u; info.input_len = 33u; info.output_len = 33u;
    wcscpy(info.product, L"incott 8K wireless mouse");
    ASSERT_EQ_INT((int)VAR_INDEP_AULA_SC900, first_matching_variant_info(&info));
    info.pid = 0x622Cu;
    ASSERT_EQ_INT((int)VAR_INDEP_AULA_SC900, first_matching_variant_info(&info));
    const uint8_t inc_wl[33] = {0x09, 0x45, 0x24, 0x08, 0x00, 0x3F, 0x3F, 0x01};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_aula_sc900(inc_wl, sizeof(inc_wl), &r));
    ASSERT_EQ_INT(69, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    const uint8_t inc_wired[33] = {0x09, 0xE1, 0x20, 0x08, 0x00, 0x3F, 0x3F, 0x01};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_aula_sc900(inc_wired, sizeof(inc_wired), &r));
    ASSERT_EQ_INT(97, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    /* 7. #44 ThundeRobot ML903 NearLink (369B:0024 / 0023 A0 50 + passive A1 02 + OCTANS_CONN_NEARLINK) */
    ASSERT_EQ_INT((int)VAR_INDEP_MACHENIKE_ITON, first_matching_variant(0x369Bu, 0x0024u, 0xFFA0u, 0x0002u, -1));
    ASSERT_EQ_INT((int)VAR_INDEP_MACHENIKE_ITON, first_matching_variant(0x369Bu, 0x0023u, 0xFFA0u, 0x0002u, -1));
    const uint8_t ml903_nl[16] = {0xA1, 0x50, 0x01, 0x03, 0x0D, 0x02, 0x04, 0x25, 0x5E, 0x44, 0x03};
    octans_reading_init(&r);
    r.conn = OCTANS_CONN_NEARLINK;
    ASSERT_EQ_INT(1, octans_proto_parse_machenike_iton(ml903_nl, sizeof(ml903_nl), &r));
    ASSERT_EQ_INT(94, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    ASSERT_EQ_INT(OCTANS_CONN_NEARLINK, r.conn);
    const uint8_t ml903_chg[16] = {0xA1, 0x50, 0x02, 0x03, 0x0D, 0x02, 0x04, 0x25, 0xBC, 0x44, 0x03};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_machenike_iton(ml903_chg, sizeof(ml903_chg), &r));
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    ASSERT_EQ_INT(OCTANS_CONN_WIRED, r.conn);
    const uint8_t ml903_off[16] = {0xA1, 0x50, 0x00, 0x03, 0x00};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_machenike_iton(ml903_off, sizeof(ml903_off), &r));
    ASSERT_EQ_INT(1, r.offline);
    const uint8_t ml903_push[24] = {
        0xA1, 0x02, 0x04, 0x01, 0x02, 0x03, 0x02, 0x11, 0x9B, 0x36, 0x24, 0x00,
        0x02, 0x25, 0x5D, 0x02, 0x26, 0x01
    };
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_machenike_iton(ml903_push, sizeof(ml903_push), &r));
    ASSERT_EQ_INT(93, r.battery_percent);
    /* Merge 369B:0024 (NearLink) + 369B:0023 (Wired) into single card */
    octans_merge_init(&m);
    octans_proto_reading_t ml_pair[2];
    octans_reading_init(&ml_pair[0]);
    ml_pair[0].valid = 1; ml_pair[0].vid = 0x369Bu; ml_pair[0].pid = 0x0024u;
    strcpy(ml_pair[0].stable_id, "369b:0024"); wcscpy(ml_pair[0].name, L"ML903 NearLink");
    ml_pair[0].kind = OCTANS_DEV_MOUSE; ml_pair[0].conn = OCTANS_CONN_NEARLINK; ml_pair[0].battery_percent = 94;
    octans_reading_init(&ml_pair[1]);
    ml_pair[1].valid = 1; ml_pair[1].vid = 0x369Bu; ml_pair[1].pid = 0x0023u;
    strcpy(ml_pair[1].stable_id, "369b:0023"); wcscpy(ml_pair[1].name, L"ML903 NearLink");
    ml_pair[1].kind = OCTANS_DEV_MOUSE; ml_pair[1].conn = OCTANS_CONN_WIRED;
    ml_pair[1].battery_percent = 100; ml_pair[1].power_state = OCTANS_PWR_CHARGING;
    octans_merge_apply(&m, ml_pair, 2, 5000);
    ASSERT_EQ_INT(1, (int)octans_merge_export(&m, views, 8));
    ASSERT_EQ_INT(OCTANS_CONN_NEARLINK, views[0].conn);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, views[0].power_state);
}

static void test_v1231_issues_batch(void) {
    octans_proto_reading_t r;
    octans_hid_info_t info;

    /* 1. #58 ilovebee B87: never match Bluetooth 3554:FA07 or 20B keyboards with Compx 17B mouse rules */
    memset(&info, 0, sizeof(info));
    info.vid = 0x3554u; info.pid = 0xFA07u; info.usage_page = 0xFF02u; info.usage = 0x0002u;
    info.input_len = 20u; info.output_len = 20u; info.is_bluetooth = 1;
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));

    memset(&info, 0, sizeof(info));
    info.vid = 0x3554u; info.pid = 0xFA09u; info.usage_page = 0xFF02u; info.usage = 0x0002u;
    info.input_len = 20u; info.output_len = 20u;
    ASSERT_EQ_INT((int)VAR_KB_MCHOSE_BY, first_matching_variant_info(&info));
    /* Ensure 3554:FA09 (20B) never falls through to 17B Compx mouse wildcard */
    int hits_compx = 0;
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (g_protocols[i].variant == VAR_COMPX_A_OUTPUT && octans_proto_matches_iface(&g_protocols[i], &info)) {
            hits_compx = 1;
        }
    }
    ASSERT_EQ_INT(0, hits_compx);

    uint8_t b87_feature[8] = {0x06, 0x00, 0x02, 0x00, 0xF0, 0x00, 0x7C, 0xEB};
    ASSERT_TRUE(octans_proto_is_b87_feature(b87_feature, sizeof(b87_feature)));
    ASSERT_TRUE(!octans_proto_is_b87_feature(b87_feature, sizeof(b87_feature) - 1));
    b87_feature[1] = 0x4A;
    ASSERT_TRUE(octans_proto_is_b87_feature(b87_feature, sizeof(b87_feature)));
    b87_feature[1] = 0u;
    for (unsigned status = 0; status <= UINT8_MAX; ++status) {
        b87_feature[4] = (uint8_t)status;
        ASSERT_TRUE(octans_proto_is_b87_feature(b87_feature, sizeof(b87_feature)));
    }
    b87_feature[6] = 0x78;
    ASSERT_TRUE(!octans_proto_is_b87_feature(b87_feature, sizeof(b87_feature)));

    info.vid = 0x258Au; info.pid = 0x0199u;
    info.usage_page = 0xFF00u; info.usage = 1;
    info.input_len = 0; info.output_len = 0; info.feature_len = 520;
    ASSERT_EQ_INT(1, octans_proto_skip_generic(info.vid, info.pid));
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));
    info.pid = 0x01CEu;
    ASSERT_EQ_INT(1, octans_proto_skip_generic(info.vid, info.pid));
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));
    info.pid = 0x0143u;
    ASSERT_EQ_INT(VAR_KB_MCHOSE_BY, first_matching_variant_info(&info));

    /* 2. #52 CROCIRIS X7: reject non-zero status (0xFF fail) and short/malformed payload lengths */
    const uint8_t x7_err[10] = {0x00, 0x55, 0x12, 0x05, 0xFF, 0x01, 48, 0x00, 0x01, 0x01};
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_crociris_x7(x7_err, sizeof(x7_err), &r));
    const uint8_t x7_short[10] = {0x00, 0x55, 0x12, 0x00, 0x00, 0x01, 48, 0x00, 0x01, 0x01};
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_crociris_x7(x7_short, sizeof(x7_short), &r));
    const uint8_t x7_ok[10] = {0x00, 0x55, 0x12, 0x05, 0x00, 0x00, 98, 0x00, 0x01, 0x01};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_crociris_x7(x7_ok, sizeof(x7_ok), &r));
    ASSERT_EQ_INT(98, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);

    /* 3. #45 ATK A87 Ultra (373B:1242 Wireless8K 20B) & A98 Ultra / V75X Ultra */
    memset(&info, 0, sizeof(info));
    info.vid = 0x373Bu; info.pid = 0x1242u; info.usage_page = 0xFF60u; info.usage = 0x0061u;
    info.input_len = 20u; info.output_len = 20u;
    ASSERT_EQ_INT((int)VAR_KB_BYTECH_W8K, first_matching_variant_info(&info));
    /* Ensure 373B:1242 FF02 17B collection is not hijacked by ATK nRF52840 mouse rule */
    memset(&info, 0, sizeof(info));
    info.vid = 0x373Bu; info.pid = 0x1242u; info.usage_page = 0xFF02u; info.usage = 0x0002u;
    info.input_len = 17u; info.output_len = 17u;
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));

    /* 4. #41 CHERRY MX 8.3 TKL Wireless (046A:01DA / 01DB) & Evision wildcard */
    ASSERT_EQ_INT((int)VAR_KB_CHERRY_EVISION, first_matching_variant(0x046Au, 0x01DAu, 0xFF1Cu, 0x0092u, 1));
    ASSERT_EQ_INT((int)VAR_KB_CHERRY_EVISION, first_matching_variant(0x046Au, 0x01DBu, 0xFF1Cu, 0x0092u, 1));
    ASSERT_EQ_INT((int)VAR_KB_CHERRY_EVISION, first_matching_variant(0x046Au, 0x01F1u, 0xFF1Cu, 0x0092u, 1));

    /* 5. #59 Rapoo VT7 Pro V2 (24AE:14A7 / 46A7) & VT7 V2 series */
    ASSERT_EQ_INT((int)VAR_RAPOO_MOUSE_R7, first_matching_variant(0x24AEu, 0x14A7u, 0xFF00u, 0x0002u, 1));
    ASSERT_EQ_INT((int)VAR_RAPOO_MOUSE_R7, first_matching_variant(0x24AEu, 0x14A7u, 0xFF00u, 0x000Eu, 1));
    ASSERT_EQ_INT((int)VAR_RAPOO_MOUSE_R7, first_matching_variant(0x24AEu, 0x46A7u, 0xFF00u, 0x000Eu, 1));
    ASSERT_EQ_INT((int)VAR_RAPOO_MOUSE_R7, first_matching_variant(0x24AEu, 0x1B0Eu, 0xFF00u, 0x0002u, 1));
    ASSERT_EQ_INT(1, octans_proto_skip_generic(0x24AEu, 0x14A7u));
    ASSERT_EQ_INT(1, octans_proto_skip_generic(0x24AEu, 0x46A7u));
    ASSERT_EQ_INT(0, octans_proto_skip_generic(0x24AEu, 0x1205u));
    ASSERT_EQ_INT(-1, first_matching_variant(0x24AEu, 0x14A7u, 0xFF01u, 0x0002u, 1));

    /* 6. #66 Sony INZONE Buds (054C:0EC2) & #67 Sony INZONE H9 II (054C:0FA8) */
    ASSERT_EQ_INT((int)VAR_INDEP_SONY_INZONE_BUDS, first_matching_variant(0x054Cu, 0x0EC2u, 0xFF04u, 0x0001u, 5));
    info.vid = 0x054Cu; info.pid = 0x0FA8u; info.usage_page = 0xFF04u; info.usage = 0x0001u;
    const proto_entry_t *h9_ii = NULL;
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (octans_proto_matches_iface(&g_protocols[i], &info)) {
            h9_ii = &g_protocols[i];
            break;
        }
    }
    ASSERT_TRUE(h9_ii != NULL);
    if (h9_ii) {
        ASSERT_EQ_INT(0x0FA8u, octans_dec16(h9_ii->pid, 2u));
        ASSERT_EQ_INT(OCTANS_DEV_HEADSET, h9_ii->kind);
    }
    ASSERT_EQ_INT((int)VAR_INDEP_SONY_INZONE_BUDS, first_matching_variant(0x054Cu, 0x0F00u, 0xFF04u, 0x0001u, 5));
    uint8_t inz_req[64];
    octans_proto_build_sony_inzone(1u, inz_req);
    ASSERT_EQ_INT(0x02, inz_req[0]);
    ASSERT_EQ_INT(0x0C, inz_req[1]);
    ASSERT_EQ_INT(0xFC, inz_req[4]);
    ASSERT_EQ_INT(0x96, inz_req[6]);
    ASSERT_EQ_INT(0xC3, inz_req[7]);
    ASSERT_EQ_INT(0x41, inz_req[8]);
    ASSERT_EQ_INT(0x04, inz_req[9]);
    ASSERT_EQ_INT(0xA0, inz_req[13]);

    /* INZONE Buds 6-byte param: left=76, right=0xFF (docked), case=34 -> 76% */
    uint8_t inz_buds[24] = {
        0x02, 0x12, 0x04, 0xFF, 0x0F, 0x00, 0x96, 0xC3,
        0x14, 0x04, 0x10, 0x01, 0x00, 0x00, 76, 0x00, 0xFF, 0xFF, 34, 0x00
    };
    uint8_t chk = 0;
    for (size_t i = 5; i < 19; ++i) chk = (uint8_t)(chk + inz_buds[i]);
    inz_buds[19] = chk;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_sony_inzone_buds(inz_buds, sizeof(inz_buds), &r));
    ASSERT_EQ_INT(76, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);

    /* INZONE H9 II / H5 2-byte headset param: status=0x00, pct=85 -> 85% */
    uint8_t inz_h9ii[20] = {
        0x02, 0x0E, 0x04, 0xFF, 0x0B, 0x00, 0x96, 0xC3,
        0x14, 0x04, 0x10, 0x02, 0x00, 0x00, 85, 0x00
    };
    chk = 0;
    for (size_t i = 5; i < 15; ++i) chk = (uint8_t)(chk + inz_h9ii[i]);
    inz_h9ii[15] = chk;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_sony_inzone_buds(inz_h9ii, sizeof(inz_h9ii), &r));
    ASSERT_EQ_INT(85, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);

    /* Bad checksum rejected */
    inz_h9ii[15] ^= 1u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_sony_inzone_buds(inz_h9ii, sizeof(inz_h9ii), &r));

    /* 7. #26 iKF 0E6A:0110 (32B consumer audio) must no longer match MCHOSE V9 64B */
    memset(&info, 0, sizeof(info));
    info.vid = 0x0E6Au; info.pid = 0x0110u; info.usage_page = 0x000Cu; info.usage = 0x0001u;
    info.input_len = 32u; info.output_len = 32u;
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));
}

/* PR #68: broad scan must never probe system/motherboard lighting hardware
 * (HID LampArray Usage Page 0x0059 or known motherboard RGB controllers). */
static void test_broad_group_lighting(void) {
    octans_hid_info_t same[2];
    octans_hid_info_t diff[2];
    octans_hid_info_t mb[2];
    memset(same, 0, sizeof(same));
    memset(diff, 0, sizeof(diff));
    memset(mb, 0, sizeof(mb));

    /* Case 1: same group_key, one interface exposes 0x0059 -> whole group excluded. */
    strcpy(same[0].group_key, "vid_2f4c&pid_1020&abc");
    same[0].usage_page = 0x0059u;
    same[0].usage = 0x0001u;
    strcpy(same[1].group_key, "vid_2f4c&pid_1020&abc");
    same[1].usage_page = 0xFF01u;
    same[1].usage = 0x0001u;
    ASSERT_EQ_INT(1, octans_broad_group_has_lighting(same, 2, same[1].group_key));

    /* Case 2: 0x0059 lives in another group_key -> other peripheral group is NOT excluded. */
    strcpy(diff[0].group_key, "vid_2f4c&pid_1020&abc");
    diff[0].usage_page = 0x0059u;
    strcpy(diff[1].group_key, "vid_1234&pid_5678&xyz");
    diff[1].usage_page = 0xFF01u;
    ASSERT_EQ_INT(0, octans_broad_group_has_lighting(diff, 2, diff[1].group_key));
    ASSERT_EQ_INT(1, octans_broad_group_has_lighting(diff, 2, diff[0].group_key));

    /* Case 3: group without any LampArray or lighting controller -> not excluded. */
    ASSERT_EQ_INT(0, octans_broad_group_has_lighting(same, 1, "vid_1234&pid_5678&xyz"));

    /* Case 4: Colorful MBoard (2F4C:1020) and AURA LED excluded even without 0x0059. */
    strcpy(mb[0].group_key, "vid_2f4c&pid_1020&nolamp");
    mb[0].vid = 0x2F4Cu; mb[0].pid = 0x1020u; mb[0].usage_page = 0xFF01u;
    wcscpy(mb[0].product, L"MBoard");
    ASSERT_EQ_INT(1, octans_broad_group_has_lighting(mb, 1, mb[0].group_key));

    strcpy(mb[1].group_key, "vid_0b05&pid_19af&aura");
    mb[1].vid = 0x0B05u; mb[1].pid = 0x19AFu; mb[1].usage_page = 0xFF72u;
    wcscpy(mb[1].product, L"AURA LED Controller");
    ASSERT_EQ_INT(1, octans_broad_group_has_lighting(mb, 2, mb[1].group_key));

    /* Case 5 (boundary): empty / NULL / zero count -> no exclusion. */
    ASSERT_EQ_INT(0, octans_broad_group_has_lighting(diff, 2, ""));
    ASSERT_EQ_INT(0, octans_broad_group_has_lighting(diff, 2, NULL));
    ASSERT_EQ_INT(0, octans_broad_group_has_lighting(NULL, 0, "vid_2f4c&pid_1020&abc"));
    ASSERT_EQ_INT(0, octans_broad_group_has_lighting(same, 0, same[1].group_key));
}

/* PR #69: devices without a battery channel must never be claimed by neighbouring wildcards,
 * plus live LEOBOG Hi8 SE 2.4G capture and Xiaomi Wireless Mouse 4 Pro (2717:5110/5111). */
static void test_v1230_no_channel_and_leobog_live(void) {
    octans_proto_reading_t r;

    ASSERT_EQ_INT(-1, first_matching_variant(0x2B89u, 0x0043u, 0xFFB5u, 0x0001u, 1));
    ASSERT_EQ_INT(-1, first_matching_variant(0x2B89u, 0x0043u, 0x0001u, 0x0006u, 0));
    ASSERT_EQ_INT(-1, first_matching_variant(0x045Eu, 0x028Eu, 0x0001u, 0x0005u, -1));

    ASSERT_EQ_INT((int)VAR_KB_MCHOSE_BY, first_matching_variant(0x258Au, 0x010Cu, 0xFF00u, 0x0001u, 1));
    ASSERT_EQ_INT((int)VAR_KB_MCHOSE_BY, first_matching_variant(0x3554u, 0xFA09u, 0xFF02u, 0x0002u, 1));

    uint8_t live[20] = {0x13, 0x4A, 0x01, 0x00, 0x02, 0x64, 0x11,
                        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xD5};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_mchose_by(live, sizeof(live), 0, &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);

    live[6] = 0x01u;
    live[19] = 0xD5u - 0x10u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_mchose_by(live, sizeof(live), 0, &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
}

static int match_with_feature_len(uint16_t vid, uint16_t pid, uint16_t up, uint16_t u, uint16_t feat) {
    octans_hid_info_t info;
    memset(&info, 0, sizeof(info));
    info.vid = vid;
    info.pid = pid;
    info.usage_page = up;
    info.usage = u;
    info.feature_len = feat;
    info.interface_num = -1;
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (octans_proto_matches_iface(&g_protocols[i], &info)) return (int)g_protocols[i].variant;
    }
    return -1;
}

static void test_v1230_xiaomi_m002(void) {
    octans_proto_reading_t r;
    uint8_t frame[64];

    ASSERT_EQ_INT((int)VAR_INDEP_XIAOMI_M002, match_with_feature_len(0x2717u, 0x5110u, 0xFFEFu, 0x0000u, 64u));
    ASSERT_EQ_INT((int)VAR_INDEP_XIAOMI_M002, match_with_feature_len(0x2717u, 0x5111u, 0xFFEFu, 0x0000u, 63u));
    ASSERT_EQ_INT(-1, match_with_feature_len(0x2717u, 0x5110u, 0xFFEFu, 0x0000u, 0u));
    ASSERT_EQ_INT(-1, match_with_feature_len(0x2717u, 0x5110u, 0x0001u, 0x0002u, 64u));

    octans_proto_build_xiaomi(0u, frame);
    ASSERT_EQ_INT(0x05, frame[0]);
    ASSERT_EQ_INT(0x00, frame[1]);
    ASSERT_EQ_INT(0x16, frame[2]);
    ASSERT_EQ_INT(0, frame[63]);
    octans_proto_build_xiaomi(1u, frame);
    ASSERT_EQ_INT(0x01, frame[1]);

    const uint8_t charging[8] = {0x00, 0x00, 0x16, 0x00, 0x01, 0x57, 0x00, 0x00};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_xiaomi(charging, sizeof(charging), &r));
    ASSERT_EQ_INT(87, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    const uint8_t with_rid[8] = {0x05, 0x00, 0x00, 0x16, 0x00, 0x00, 0x57, 0x00};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_xiaomi(with_rid, sizeof(with_rid), &r));
    ASSERT_EQ_INT(87, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);

    const uint8_t full[8] = {0x00, 0x00, 0x16, 0x00, 0x01, 0x64, 0x00, 0x00};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_xiaomi(full, sizeof(full), &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);

    const uint8_t bad[8] = {0x00, 0x00, 0x16, 0x00, 0x01, 0x65, 0x00, 0x00};
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_xiaomi(bad, sizeof(bad), &r));
    const uint8_t nomark[8] = {0x00, 0x00, 0x00, 0x00, 0x01, 0x57, 0x00, 0x00};
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_xiaomi(nomark, sizeof(nomark), &r));
}

static void test_akko_v9_ultra(void) {
    octans_hid_info_t info = {
        .vid = 0x38EEu, .pid = 0x000Fu, .usage_page = 0xFF1Cu, .usage = 0x0092u,
        .input_len = 64u, .output_len = 64u, .interface_num = 1
    };
    wcscpy(info.product, L"Akko 8K Receiver");
    ASSERT_EQ_INT(VAR_INDEP_HECATE_MOUSE_04, first_matching_variant_info(&info));
    wcscpy(info.product, L"Other 8K Receiver");
    ASSERT_TRUE(first_matching_variant_info(&info) != VAR_INDEP_HECATE_MOUSE_04);
    wcscpy(info.product, L"Akko 8K Receiver");
    info.interface_num = 2;
    ASSERT_TRUE(first_matching_variant_info(&info) != VAR_INDEP_HECATE_MOUSE_04);
    info.interface_num = 1;
    info.output_len = 65u;
    ASSERT_TRUE(first_matching_variant_info(&info) != VAR_INDEP_HECATE_MOUSE_04);
    ASSERT_EQ_INT(VAR_KB_RONGYUAN_F7, first_matching_variant(0x38EEu, 0x0010u, 0xFFFFu, 0x0002u, 2));

    /* #118 Akko unverified FF1C:0092 PIDs must not match blindly; exact 000C / 000F stay supported */
    memset(&info, 0, sizeof(info));
    info.vid = 0x38EEu;
    info.pid = 0x000Cu;
    info.usage_page = 0xFF1Cu;
    info.usage = 0x0092u;
    info.input_len = 64u;
    info.output_len = 64u;
    info.interface_num = 1;
    wcscpy(info.product, L"Akko V9 Dash Pro");
    ASSERT_EQ_INT((int)VAR_INDEP_HECATE_MOUSE_04, first_matching_variant_info(&info));
    info.is_bluetooth = 1;
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));
    info.is_bluetooth = 0;
    info.is_system_exclusive = 1;
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));
    info.is_system_exclusive = 0;
    info.input_len = 32u;
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));
    info.input_len = 64u;
    info.output_len = 65u;
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));
    info.output_len = 64u;
    info.interface_num = 2;
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));
    info.interface_num = 1;
    info.pid = 0x0010u;
    wcscpy(info.product, L"Dash V9 Pro");
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));
    info.pid = 0x9999u;
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));

    octans_proto_reading_t r;
    octans_reading_init(&r);
    uint8_t response[64] = {0x04, 0x20, 0x00, 0x1A, 0x06, 0, 0, 0x00, 72, 0x01};
    ASSERT_EQ_INT(1, octans_proto_parse_hecate_mouse04(response, sizeof(response), &r));
    ASSERT_EQ_INT(72, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    response[7] = 0xFE;
    ASSERT_EQ_INT(0, octans_proto_parse_hecate_mouse04(response, sizeof(response), &r));
    response[7] = 0xFF;
    ASSERT_EQ_INT(0, octans_proto_parse_hecate_mouse04(response, sizeof(response), &r));
}

static void test_v1232_fixes_and_adaptations(void) {
    octans_proto_reading_t r;

    /* 1. Other VGN Dragonfly F1 V2 family pairs. */
    ASSERT_EQ_INT((int)VAR_INDEP_EWEADN_FREQ, first_matching_variant(0x391Du, 0x1A14u, 0xFF01u, 0x0010u, -1));
    ASSERT_EQ_INT((int)VAR_INDEP_EWEADN_FREQ, first_matching_variant(0x391Du, 0x1017u, 0xFF01u, 0x0010u, -1));
    ASSERT_EQ_INT((int)VAR_COMPX_A_OUTPUT, first_matching_variant(0x391Du, 0x1A32u, 0xFF02u, 0x0002u, -1));
    ASSERT_EQ_INT((int)VAR_COMPX_A_OUTPUT, first_matching_variant(0x391Du, 0x1038u, 0xFF02u, 0x0002u, -1));
    ASSERT_EQ_INT((int)VAR_INDEP_VGN_LDMS, first_matching_variant(0x391Du, 0x1A18u, 0xFFA0u, 0x0002u, -1));
    ASSERT_EQ_INT((int)VAR_INDEP_VGN_LDMS, first_matching_variant(0x391Du, 0x101Bu, 0xFFA0u, 0x0002u, -1));

    /* Simultaneous 2.4G + USB charging merges into 1 card showing 2.4G + CHARGING */
    octans_merge_state_t m;
    octans_merge_init(&m);
    octans_proto_reading_t vgn_pair[2];
    octans_reading_init(&vgn_pair[0]);
    vgn_pair[0].valid = 1; vgn_pair[0].vid = 0x391Du; vgn_pair[0].pid = 0x1A16u;
    vgn_pair[0].kind = OCTANS_DEV_MOUSE; vgn_pair[0].conn = OCTANS_CONN_DONGLE_24G;
    wcscpy(vgn_pair[0].brand, L"VGN"); wcscpy(vgn_pair[0].name, L"VGN Dragonfly F1 V2 SE");
    strcpy(vgn_pair[0].stable_id, "391d:vid_391d&pid_1a16");
    vgn_pair[0].battery_percent = 65; vgn_pair[0].power_state = OCTANS_PWR_DISCHARGING;

    octans_reading_init(&vgn_pair[1]);
    vgn_pair[1].valid = 1; vgn_pair[1].vid = 0x391Du; vgn_pair[1].pid = 0x1019u;
    vgn_pair[1].kind = OCTANS_DEV_MOUSE; vgn_pair[1].conn = OCTANS_CONN_WIRED;
    wcscpy(vgn_pair[1].brand, L"VGN"); wcscpy(vgn_pair[1].name, L"VGN Dragonfly F1 V2 SE");
    strcpy(vgn_pair[1].stable_id, "391d:vid_391d&pid_1019");
    vgn_pair[1].battery_percent = 68; vgn_pair[1].power_state = OCTANS_PWR_CHARGING;

    octans_merge_apply(&m, vgn_pair, 2, 1000ULL);
    octans_device_view_t views[4];
    ASSERT_EQ_INT(1, (int)octans_merge_export(&m, views, 4));
    ASSERT_EQ_INT(OCTANS_CONN_DONGLE_24G, views[0].conn);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, views[0].power_state);
    ASSERT_EQ_INT(68, views[0].battery_percent);

    /* When 2.4G dongle is absent and only USB cable is connected, conn switches to WIRED */
    octans_merge_apply(&m, &vgn_pair[1], 1, 2000ULL);
    ASSERT_EQ_INT(1, (int)octans_merge_export(&m, views, 4));
    ASSERT_EQ_INT(OCTANS_CONN_WIRED, views[0].conn);

    /* 2. RK R98 Wired (0x87 header & flags validation; wired-only 258A:015D excluded) */
    const uint8_t rk_bad_hdr[12] = {0x09, 0x87, 0x05, 0x01, 0x01, 0x00, 0x02, 0x00, 84, 0x00};
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_mchose_by(rk_bad_hdr, sizeof(rk_bad_hdr), 1, &r));
    const uint8_t rk_bad_flg[12] = {0x09, 0x87, 0x00, 0x00, 0x01, 0x00, 0x02, 0x00, 84, 0x54};
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_mchose_by(rk_bad_flg, sizeof(rk_bad_flg), 1, &r));
    const uint8_t rk_ok[12] = {0x09, 0x87, 0x00, 0x00, 0x01, 0x00, 0x02, 0x00, 73, 0x01};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_mchose_by(rk_ok, sizeof(rk_ok), 1, &r));
    ASSERT_EQ_INT(73, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    /* Wired-only RK R98 Single Color (258A:015D, no battery) must not match VAR_KB_MCHOSE_BY */
    ASSERT_EQ_INT(-1, first_matching_variant(0x258Au, 0x015Du, 0xFF00u, 0x0001u, 1));
}

static void test_rongyuan_legacy_receiver(void) {
    /* F. L Driver 2.1.101: FL980 V2 Pro uses the 65-byte Feature on the keyboard collection. */
    octans_hid_info_t info = {0};
    info.vid = 0x05ACu; info.pid = 0x024Fu;
    info.usage_page = 0x0001u; info.usage = 0x0006u;
    info.interface_num = 0; info.feature_len = 65u;
    info.is_system_exclusive = octans_hid_is_exclusive_usage(info.usage_page, info.usage);
    ASSERT_EQ_INT(1, info.is_system_exclusive);
    ASSERT_EQ_INT(VAR_KB_RONGYUAN_FB, first_matching_variant_info(&info));
    info.feature_len = 0u;
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));
    info.feature_len = 64u;
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));
    info.feature_len = 65u; info.interface_num = 1;
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));
    info.interface_num = 0; info.is_bluetooth = 1;
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));

    octans_proto_reading_t r;
    uint8_t status[65] = {0u, 0u, 73u, 0u, 1u};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_keyboard(status, sizeof(status), VAR_KB_RONGYUAN_FB, 0u, &r));
    ASSERT_EQ_INT(1, r.valid);
    ASSERT_EQ_INT(73, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_UNKNOWN, r.power_state);

    status[3] = 1u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_rongyuan_fb(status, sizeof(status), &r));
    ASSERT_EQ_INT(OCTANS_PWR_SLEEPING, r.power_state);
    ASSERT_EQ_INT(0, r.valid);
    ASSERT_EQ_INT(-1, r.battery_percent);

    status[2] = 101u; status[3] = 0u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_rongyuan_fb(status, sizeof(status), &r));
    status[2] = 0u;
    ASSERT_EQ_INT(0, octans_proto_parse_rongyuan_fb(status, 4u, &r));
    ASSERT_EQ_INT(1, octans_proto_parse_rongyuan_fb(status, sizeof(status), &r));
    ASSERT_EQ_INT(0, r.battery_percent);
    status[4] = 0u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_rongyuan_fb(status, sizeof(status), &r));
    status[1] = 0xAAu; status[2] = 0x55u;
    ASSERT_EQ_INT(0, octans_proto_parse_rongyuan_fb(status, sizeof(status), &r));
}

static void test_dk67_receiver(void) {
    /* #204: the three 65-byte zero replies are from the capture. The
     * post-handshake status examples below are synthetic driver vectors. */
    octans_hid_info_t h = {.vid=0x25A7, .pid=0x2420, .version=0x2000, .interface_num=0,
        .usage_page=1, .usage=6, .input_len=9, .output_len=2, .feature_len=65, .is_system_exclusive=1};
    wcscpy(h.product, L"2.4G Wireless Device");
    ASSERT_EQ_INT(VAR_KB_ROYUAN_FB, first_matching_variant_info(&h));
    ASSERT_TRUE(octans_proto_dk67_fallback(&h, 3));
    ASSERT_TRUE(!octans_proto_dk67_fallback(&h, 2));
    ASSERT_TRUE(!octans_proto_dk67_fallback(&h, 0));
    h.is_bluetooth = 1;
    ASSERT_TRUE(!octans_proto_dk67_fallback(&h, 3));
    h.is_bluetooth = 0;
    h.interface_num = 1;
    ASSERT_TRUE(!octans_proto_dk67_fallback(&h, 3));
    h.interface_num = 0;
    h.pid = 0x2422;
    ASSERT_TRUE(!octans_proto_dk67_fallback(&h, 3));
    h.pid = 0x2420;
    h.version = 0x1000;
    ASSERT_TRUE(!octans_proto_dk67_fallback(&h, 3));
    h.version = 0x2000;
    h.feature_len = 64;
    ASSERT_TRUE(!octans_proto_dk67_fallback(&h, 3));
    h.feature_len = 65;
    wcscpy(h.product, L"Other keyboard");
    ASSERT_TRUE(!octans_proto_dk67_fallback(&h, 3));

    octans_proto_reading_t r;
    octans_reading_init(&r);
    uint8_t b[65] = {0};
    ASSERT_TRUE(!octans_proto_parse_royuan_fb(b, sizeof(b), &r));
    ASSERT_TRUE(!octans_proto_parse_rongyuan_fb(b, sizeof(b), &r));
    b[1] = 0xAA; b[2] = 0x55;
    ASSERT_TRUE(!octans_proto_parse_rongyuan_fb(b, sizeof(b), &r));
    b[1] = 0; b[2] = 61; b[4] = 1;
    ASSERT_TRUE(octans_proto_parse_rongyuan_fb(b, sizeof(b), &r));
    ASSERT_EQ_INT(61, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_UNKNOWN, r.power_state);
    octans_reading_init(&r);
    b[3] = 1;
    ASSERT_TRUE(octans_proto_parse_rongyuan_fb(b, sizeof(b), &r));
    ASSERT_TRUE(r.asleep && !r.valid);
}

/* Issue #142: ROYALAXE R87 (yc300) dongle 25A7:2420, single-shot 0x83 BIT7-checked query
 * on the system-exclusive keyboard Feature collection; distinct from FL-ESPORTS F8. */
static void test_royalaxe_r87(void) {
    octans_hid_info_t info;
    memset(&info, 0, sizeof(info));
    info.vid = 0x25A7u; info.pid = 0x2420u;
    info.usage_page = 0x0001u; info.usage = 0x0006u;
    info.interface_num = 0; info.feature_len = 65u;
    info.is_system_exclusive = octans_hid_is_exclusive_usage(info.usage_page, info.usage);
    ASSERT_EQ_INT(1, info.is_system_exclusive);
    wcscpy(info.product, L"2.4G Wireless Device");
    ASSERT_EQ_INT((int)VAR_KB_ROYUAN_FB, first_matching_variant_info(&info));

    /* Size / radio guards: wrong feature size or Bluetooth must not match. */
    info.feature_len = 64u;
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));
    info.feature_len = 65u; info.is_bluetooth = 1;
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));
    info.is_bluetooth = 0;

    /* FL-ESPORTS sibling still owns its own variant (05AC:024F). */
    octans_hid_info_t fl;
    memset(&fl, 0, sizeof(fl));
    fl.vid = 0x05ACu; fl.pid = 0x024Fu;
    fl.usage_page = 0x0001u; fl.usage = 0x0006u;
    fl.interface_num = 0; fl.feature_len = 65u;
    fl.is_system_exclusive = octans_hid_is_exclusive_usage(fl.usage_page, fl.usage);
    ASSERT_EQ_INT((int)VAR_KB_RONGYUAN_FB, first_matching_variant_info(&fl));

    /* TX frame: [00, 0x83, 0...] with BIT7 tail ~(sum of payload[0..6]) at payload[7]. */
    uint8_t req65[65];
    const uint8_t want65[65] = {0x00, 0x83, 0, 0, 0, 0, 0, 0, 0x7Cu};
    octans_proto_build_royalaxe_r87(req65);
    ASSERT_EQ_INT(0, memcmp(req65, want65, sizeof(req65)));

    /* Parser: 65B frames carry a report-ID byte; usable payload is d=buf+1. */
    octans_proto_reading_t r;
    uint8_t on[65] = {0x00, 0x01, 0x5Au, 0x00, 0x01, 0x00, 0x01};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_royuan_fb(on, sizeof(on), &r));
    ASSERT_EQ_INT(90, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    ASSERT_TRUE(r.valid);

    uint8_t chg[65] = {0x00, 0x01, 0x5Fu, 0x01, 0x01, 0x00, 0x01};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_royuan_fb(chg, sizeof(chg), &r));
    ASSERT_EQ_INT(95, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    uint8_t full[65] = {0x00, 0x01, 0x64, 0x01, 0x01, 0x00, 0x01};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_royuan_fb(full, sizeof(full), &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);

    /* Asleep / link-lost frame keeps the cached percent. */
    uint8_t slp[65] = {0x00, 0x00, 0x55, 0x00, 0x00, 0x00, 0x00};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_royuan_fb(slp, sizeof(slp), &r));
    ASSERT_EQ_INT(85, r.battery_percent);
    ASSERT_EQ_INT(1, r.asleep);
    ASSERT_EQ_INT(OCTANS_PWR_SLEEPING, r.power_state);

    /* Via keyboard dispatcher. */
    uint8_t via[65] = {0x00, 0x01, 0x4B, 0x00, 0x01, 0x00, 0x01};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_keyboard(via, sizeof(via), VAR_KB_ROYUAN_FB, 0u, &r));
    ASSERT_EQ_INT(75, r.battery_percent);

    /* Rejections: all-zero, pct out of range, broken anchors. */
    uint8_t zero[65] = {0};
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_royuan_fb(zero, sizeof(zero), &r));
    uint8_t bad[65] = {0x00, 0x01, 0x65, 0x00, 0x01, 0x00, 0x01};
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_royuan_fb(bad, sizeof(bad), &r));
    bad[2] = 50u; bad[3] = 0x00u; bad[6] = 0x00u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_royuan_fb(bad, sizeof(bad), &r));
}

static void test_r1_nk_merge(void) {
    octans_proto_reading_t rx, usb;
    octans_reading_init(&rx);
    rx.vid = 0x373B;
    rx.pid = 0x10C9;
    rx.kind = OCTANS_DEV_MOUSE;
    rx.conn = OCTANS_CONN_DONGLE_24G;
    rx.power_state = OCTANS_PWR_DISCHARGING;
    rx.valid = 1;
    rx.battery_percent = 60;
    wcscpy(rx.name, L"NK mouse NANO dongle");
    strcpy(rx.stable_id, "373b:radio");
    usb = rx;
    usb.pid = 0x10C7;
    usb.kind = OCTANS_DEV_KEYBOARD;
    usb.conn = OCTANS_CONN_WIRED;
    usb.power_state = OCTANS_PWR_CHARGING;
    usb.battery_percent = 80;
    wcscpy(usb.name, L"VXE R1 NK");
    strcpy(usb.stable_id, "373b:cable");
    octans_merge_state_t m;
    octans_device_view_t views[3];
    for (int reverse = 0; reverse < 2; ++reverse) {
        octans_merge_init(&m);
        octans_proto_reading_t pair[] = {reverse ? usb : rx, reverse ? rx : usb};
        octans_merge_apply(&m, pair, 2, 1000);
        ASSERT_EQ_INT(1, octans_merge_export(&m, views, 3));
        ASSERT_EQ_INT(OCTANS_DEV_MOUSE, views[0].kind);
        ASSERT_EQ_INT(OCTANS_CONN_DONGLE_24G, views[0].conn);
        ASSERT_EQ_INT(OCTANS_PWR_CHARGING, views[0].power_state);
        ASSERT_EQ_INT(80, views[0].battery_percent);
        ASSERT_TRUE(!wcscmp(views[0].name, L"VXE R1 NK"));
        ASSERT_EQ_INT(0, octans_merge_set_alias(&m, views[0].id, L"My R1"));
        octans_merge_apply(&m, &usb, 1, 16000);
        ASSERT_EQ_INT(1, octans_merge_export(&m, views, 3));
        ASSERT_EQ_INT(OCTANS_CONN_WIRED, views[0].conn);
        ASSERT_EQ_INT(OCTANS_DEV_MOUSE, views[0].kind);
        octans_merge_apply(&m, &rx, 1, 31000);
        ASSERT_EQ_INT(1, octans_merge_export(&m, views, 3));
        ASSERT_TRUE(!wcscmp(views[0].name, L"My R1"));
        ASSERT_EQ_INT(60, views[0].battery_percent);
        pair[reverse].valid = 0;
        pair[reverse].asleep = 1;
        octans_merge_apply(&m, pair, 2, 46000);
        ASSERT_EQ_INT(1, octans_merge_export(&m, views, 3));
        ASSERT_EQ_INT(OCTANS_CONN_WIRED, views[0].conn);
        ASSERT_EQ_INT(80, views[0].battery_percent);
    }
    octans_merge_init(&m);
    octans_proto_reading_t other[] = {rx, usb};
    other[1].pid = 0x1012;
    wcscpy(other[1].name, L"ATK Z87 Dongle");
    octans_merge_apply(&m, other, 2, 1000);
    ASSERT_EQ_INT(2, octans_merge_export(&m, views, 3));
}

static void test_vgn_f1_v2_se_poll_and_merge(void) {
    octans_hid_info_t info = {0};
    info.vid = 0x391Du;
    info.pid = 0x1A16u;
    info.interface_num = 2;
    info.usage_page = 0xFF01u;
    info.usage = 0x0010u;
    info.input_len = info.output_len = 65u;
    ASSERT_EQ_INT(VAR_INDEP_VGN_YJX, first_matching_variant_info(&info));
    info.pid = 0x1019u;
    ASSERT_EQ_INT(VAR_INDEP_VGN_YJX, first_matching_variant_info(&info));
    info.interface_num = 1;
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));
    info.interface_num = 2;
    info.output_len = 33u;
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));

    uint8_t req[65];
    const uint8_t online_req[65] = {0x00, 0x55, 0xED};
    const uint8_t battery_req[65] = {0x00, 0x55, 0x30};
    octans_proto_build_vgn_yjx(0xEDu, req);
    ASSERT_EQ_INT(0, memcmp(req, online_req, sizeof(req)));
    octans_proto_build_vgn_yjx(0x30u, req);
    ASSERT_EQ_INT(0, memcmp(req, battery_req, sizeof(req)));

    octans_proto_reading_t pair[2];
    octans_reading_init(&pair[0]);
    octans_reading_init(&pair[1]);
    pair[0].vid = pair[1].vid = 0x391Du;
    pair[0].pid = 0x1A16u;
    pair[0].conn = OCTANS_CONN_DONGLE_24G;
    pair[1].pid = 0x1019u;
    pair[1].conn = OCTANS_CONN_WIRED;
    wcscpy(pair[0].name, L"2.4G Wireless Mouse");
    wcscpy(pair[1].name, L"VGNDragonfly");

    /* The renderer checks command and field offsets. These frames use that layout. */
    uint8_t radio[65] = {0x00, 0x00, 0xED, [9] = 2};
    uint8_t battery[65] = {0x00, 0x00, 0x30, [9] = 68, [10] = 1};
    ASSERT_TRUE(octans_proto_parse_vgn_yjx(radio, sizeof(radio), &pair[0]));
    ASSERT_TRUE(pair[0].link_online && !pair[0].valid);
    ASSERT_TRUE(octans_proto_parse_vgn_yjx(battery, sizeof(battery), &pair[1]));
    ASSERT_EQ_INT(-1, pair[1].battery_percent); /* Charging reply is not a measurement. */
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, pair[1].power_state);
    battery[10] = 0;
    ASSERT_TRUE(octans_proto_parse_vgn_yjx(battery, sizeof(battery), &pair[0]));
    ASSERT_EQ_INT(68, pair[0].battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, pair[0].power_state);

    octans_merge_state_t m;
    octans_device_view_t view[2];
    octans_merge_init(&m);
    octans_merge_apply(&m, pair, 2, 1000u);
    ASSERT_EQ_INT(1, octans_merge_export(&m, view, 2));
    ASSERT_TRUE(wcscmp(L"VGN \u873B\u8713 F1 V2 SE", view[0].name) == 0);
    ASSERT_TRUE(strcmp("dev:391d:vgndragonflyf1v2se", view[0].id) == 0);
    ASSERT_EQ_INT(OCTANS_CONN_DONGLE_24G, view[0].conn);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, view[0].power_state);
    ASSERT_EQ_INT(68, view[0].battery_percent);

    ASSERT_EQ_INT(0, octans_merge_set_alias(&m, view[0].id, L"My F1 V2 SE"));
    /* Reverse the enumeration order, first with a battery and then with only the link reply. */
    octans_proto_reading_t reverse[2] = {pair[1], pair[0]};
    octans_merge_apply(&m, reverse, 2, 16000u);
    ASSERT_EQ_INT(1, octans_merge_export(&m, view, 2));
    ASSERT_EQ_INT(68, view[0].battery_percent);
    ASSERT_TRUE(wcscmp(L"My F1 V2 SE", view[0].name) == 0);
    reverse[1].valid = 0;
    reverse[1].battery_percent = -1;
    octans_merge_apply(&m, reverse, 2, 31000u);
    ASSERT_EQ_INT(1, octans_merge_export(&m, view, 2));
    ASSERT_EQ_INT(OCTANS_CONN_DONGLE_24G, view[0].conn);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, view[0].power_state);
    ASSERT_EQ_INT(68, view[0].battery_percent);
    octans_merge_apply(&m, &reverse[1], 1, 46000u);
    ASSERT_EQ_INT(1, octans_merge_export(&m, view, 2));
    ASSERT_EQ_INT(OCTANS_CONN_DONGLE_24G, view[0].conn);
    ASSERT_EQ_INT(OCTANS_PWR_UNKNOWN, view[0].power_state);

    radio[9] = 1;
    ASSERT_TRUE(octans_proto_parse_vgn_yjx(radio, sizeof(radio), &reverse[1]));
    ASSERT_TRUE(reverse[1].asleep && !reverse[1].link_online);
    octans_merge_apply(&m, reverse, 2, 61000u);
    ASSERT_EQ_INT(1, octans_merge_export(&m, view, 2));
    ASSERT_EQ_INT(OCTANS_CONN_WIRED, view[0].conn);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, view[0].power_state);

    const uint8_t push[11] = {0x00, 0x00, 0xFA, [9] = 0xD0, [10] = 75};
    ASSERT_TRUE(octans_proto_parse_vgn_yjx(push, sizeof(push), &reverse[0]));
    ASSERT_EQ_INT(75, reverse[0].battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, reverse[0].power_state);
    ASSERT_EQ_INT(0, octans_proto_parse_vgn_yjx(push, 10, &reverse[0]));
    battery[0] = 1;
    ASSERT_EQ_INT(0, octans_proto_parse_vgn_yjx(battery, sizeof(battery), &reverse[0]));
}

static void test_vgn_f1_v2_se_duplicate_display_labels(void) {
    /* Match the first reported display: both readings have the same name and say 2.4G.
     * Their legacy source IDs differ, and only one PID actually belongs to the dongle. */
    octans_proto_reading_t readings[2];
    octans_reading_init(&readings[0]);
    octans_reading_init(&readings[1]);
    for (size_t i = 0; i < 2; ++i) {
        readings[i].valid = 1;
        readings[i].vid = 0x391Du;
        readings[i].conn = OCTANS_CONN_DONGLE_24G;
        readings[i].kind = OCTANS_DEV_MOUSE;
        wcscpy(readings[i].name, L"VGN \u873B\u8713 F1 V2 SE");
    }
    readings[0].pid = 0x1019u;
    strcpy(readings[0].stable_id, "rule:391d:1019");
    readings[0].power_state = OCTANS_PWR_CHARGING;
    readings[0].battery_percent = 100;
    readings[1].pid = 0x1A16u;
    strcpy(readings[1].stable_id, "std:391d:1a16");
    readings[1].power_state = OCTANS_PWR_DISCHARGING;
    readings[1].battery_percent = 80;

    octans_merge_state_t m;
    octans_device_view_t view[2];
    octans_merge_init(&m);
    octans_merge_apply(&m, &readings[1], 1, 1000u);
    ASSERT_EQ_INT(1, octans_merge_export(&m, view, 2));
    ASSERT_EQ_INT(80, view[0].battery_percent);
    char previous_id[64];
    strcpy(previous_id, view[0].id);

    octans_merge_apply(&m, readings, 2, 16000u);
    ASSERT_EQ_INT(1, octans_merge_export(&m, view, 2));
    ASSERT_TRUE(strcmp(previous_id, view[0].id) == 0);
    ASSERT_EQ_INT(OCTANS_CONN_DONGLE_24G, view[0].conn);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, view[0].power_state);
    ASSERT_EQ_INT(100, view[0].battery_percent);

    octans_merge_apply(&m, &readings[0], 1, 31000u);
    ASSERT_EQ_INT(1, octans_merge_export(&m, view, 2));
    ASSERT_TRUE(strcmp(previous_id, view[0].id) == 0);
    ASSERT_EQ_INT(OCTANS_CONN_WIRED, view[0].conn);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, view[0].power_state);
}

static void test_r98_generic_protocol_exclusion(void) {
    octans_hid_info_t info = {0};
    info.vid = 0x258Au;
    info.usage_page = 0xFF00u;
    info.usage = 1;
    info.feature_len = 520;
    const uint16_t legacy[] = {0x0070u, 0x00B3u, 0x00C1u, 0x00D8u, 0x015Du, 0x0167u, 0x0173u};
    for (size_t i = 0; i < sizeof(legacy) / sizeof(legacy[0]); ++i) {
        info.pid = legacy[i];
        ASSERT_EQ_INT(-1, first_matching_variant_info(&info));
    }
    info.pid = 0x0143u; /* Distinct CDevG5KB revision. */
    ASSERT_EQ_INT(VAR_KB_MCHOSE_BY, first_matching_variant_info(&info));
    info.vid = 0x25A7u;
    info.pid = 0xFA70u;
    info.usage_page = 0xFF02u;
    info.usage = 2;
    info.feature_len = 8;
    ASSERT_EQ_INT(1, octans_proto_skip_generic(info.vid, info.pid));
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));
    ASSERT_EQ_INT(0, octans_proto_skip_generic(0x2516u, 0x0167u));
}

static void test_cached_sample_age(void) {
    octans_merge_state_t m;
    octans_merge_init(&m);
    octans_proto_reading_t r = {.kind=OCTANS_DEV_GAMEPAD, .conn=OCTANS_CONN_DONGLE_24G,
        .vid=0x28DE, .pid=0x1304, .valid=1, .battery_percent=73,
        .power_state=OCTANS_PWR_CHARGING, .stable_id="puck"};
    octans_merge_apply(&m,&r,1,1000);
    r.cached_reading = 1;
    octans_merge_apply(&m,&r,1,31000);
    octans_merge_apply(&m,&r,1,1000+OCTANS_ASLEEP_KEEP_MS);
    ASSERT_TRUE(m.slots[0].in_use && m.slots[0].view.cached_reading);
    ASSERT_TRUE(m.slots[0].last_valid_ms == 1000 && m.slots[0].view.updated_ms == 1000);
    octans_merge_apply(&m,NULL,0,1001+OCTANS_ASLEEP_KEEP_MS);
    ASSERT_TRUE(!m.slots[0].in_use);
}

static void test_legion_m6x_pro_misses(void) {
    const uint16_t ids[] = {0x61B7, 0x61B8, 0x61E0, 0x61DE};
    for (size_t i = 0; i < sizeof(ids)/sizeof(ids[0]); ++i) {
        octans_merge_state_t ms;
        octans_merge_init(&ms);
        octans_proto_reading_t r;
        octans_reading_init(&r);
        r.vid = 0x17EF; r.pid = ids[i];
        r.conn = OCTANS_CONN_DONGLE_24G; r.kind = OCTANS_DEV_MOUSE;
        strcpy(r.stable_id, "legion");
        r.valid = 1; r.battery_percent = 88; r.power_state = OCTANS_PWR_DISCHARGING;
        octans_device_view_t v;
        octans_merge_apply(&ms, &r, 1, 1000);
        octans_merge_apply(&ms, NULL, 0, 16000);
        ASSERT_EQ_INT(1, octans_merge_export(&ms, &v, 1));
        ASSERT_EQ_INT(i < 2 ? OCTANS_PWR_DISCHARGING : OCTANS_PWR_SLEEPING, v.power_state);
        ASSERT_TRUE(v.updated_ms == 1000 && v.battery_percent == 88);
        octans_merge_apply(&ms, NULL, 0, 31000);
        ASSERT_EQ_INT(1, octans_merge_export(&ms, &v, 1));
        ASSERT_EQ_INT(OCTANS_PWR_SLEEPING, v.power_state);
        r.battery_percent = 89; r.power_state = OCTANS_PWR_CHARGING;
        octans_merge_apply(&ms, &r, 1, 46000);
        ASSERT_EQ_INT(1, octans_merge_export(&ms, &v, 1));
        ASSERT_TRUE(v.battery_percent == 89 && v.power_state == OCTANS_PWR_CHARGING);
        r.valid = 0; r.asleep = 1;
        octans_merge_apply(&ms, &r, 1, 61000);
        ASSERT_EQ_INT(1, octans_merge_export(&ms, &v, 1));
        ASSERT_EQ_INT(OCTANS_PWR_SLEEPING, v.power_state);
        r.offline = 1; r.asleep = 0;
        octans_merge_apply(&ms, &r, 1, 62000);
        ASSERT_EQ_INT(1, octans_merge_export(&ms, &v, 1));
        ASSERT_EQ_INT(OCTANS_PWR_OFFLINE, v.power_state);
        if (i >= 2) continue;
        octans_merge_apply(&ms, NULL, 0, 92100);
        ASSERT_EQ_INT(1, octans_merge_export(&ms, &v, 1));
        ASSERT_EQ_INT(OCTANS_PWR_OFFLINE, v.power_state);
        r.valid = 1; r.offline = 0;
        octans_merge_apply(&ms, &r, 1, 100000);
        octans_merge_apply(&ms, NULL, 0, 130100);
        ASSERT_EQ_INT(1, octans_merge_export(&ms, &v, 1));
        ASSERT_TRUE(v.power_state == OCTANS_PWR_CHARGING && v.updated_ms == 100000);
        octans_merge_apply(&ms, NULL, 0, 160200);
        ASSERT_EQ_INT(1, octans_merge_export(&ms, &v, 1));
        ASSERT_EQ_INT(OCTANS_PWR_SLEEPING, v.power_state);
        /* A fresh reading rearms one miss. An explicit disconnect wins immediately. */
        octans_merge_apply(&ms, &r, 1, 190000);
        octans_merge_apply(&ms, NULL, 0, 220100);
        ASSERT_EQ_INT(1, octans_merge_export(&ms, &v, 1));
        ASSERT_EQ_INT(OCTANS_PWR_CHARGING, v.power_state);
        r.valid = 0; r.offline = 1;
        octans_merge_apply(&ms, &r, 1, 221000);
        octans_merge_apply(&ms, NULL, 0, 251100);
        ASSERT_EQ_INT(1, octans_merge_export(&ms, &v, 1));
        ASSERT_EQ_INT(OCTANS_PWR_OFFLINE, v.power_state);
        octans_merge_apply(&ms, NULL, 0, 190001 + OCTANS_ASLEEP_KEEP_MS);
        ASSERT_EQ_INT(0, octans_merge_export(&ms, &v, 1));
    }
}

static void test_lenovo_m6x_pro_receivers(void) {
    octans_hid_info_t info = {0};
    info.vid = 0x17EFu;
    info.pid = 0x61B8u;
    info.usage_page = 0xFF00u;
    info.usage = 1;
    info.feature_len = 33;
    ASSERT_EQ_INT(VAR_INDEP_LENOVO_M6X_PRO, first_matching_variant_info(&info));
    info.feature_len = 32;
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));
    info.feature_len = 33;
    info.usage_page = 1;
    info.usage = 0;
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));

    info.pid = 0x61B7u;
    info.interface_num = 1;
    info.usage_page = 0xFF00u;
    info.usage = 1;
    wcscpy(info.product, L"Legion M6X Pro 2.4G");
    ASSERT_EQ_INT(VAR_INDEP_LENOVO_M6X_PRO, first_matching_variant_info(&info));
    wcscpy(info.product, L"Other Device");
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));
    wcscpy(info.product, L"Legion M6X Pro 2.4G");
    info.interface_num = 2;
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));
    info.interface_num = 1;
    info.output_len = 33;
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));
    info.usage_page = 0xFFEFu;
    info.usage = 0;
    info.interface_num = 2;
    info.feature_len = info.input_len = info.output_len = 64;
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));

    uint8_t req[33];
    const uint8_t expected[33] = {0x0C, 0x01, 0x20};
    octans_proto_build_lenovo_m6x_pro(req);
    ASSERT_EQ_INT(0, memcmp(req, expected, sizeof(req)));
    uint8_t rep[33] = {0x0C, 0x01, 0x20, [18] = 42, [19] = 1, [21] = 1};
    octans_proto_reading_t r;
    octans_reading_init(&r);
    ASSERT_TRUE(octans_proto_parse_indep(rep, sizeof(rep), VAR_INDEP_LENOVO_M6X_PRO, &r));
    ASSERT_EQ_INT(42, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    /* Legion Edge draws the full icon separately from the reported number. */
    rep[18] = 88; rep[19] = 2;
    ASSERT_TRUE(octans_proto_parse_indep(rep, sizeof(rep), VAR_INDEP_LENOVO_M6X_PRO, &r));
    ASSERT_EQ_INT(88, r.battery_percent);
    rep[18] = 100;
    ASSERT_TRUE(octans_proto_parse_indep(rep, sizeof(rep), VAR_INDEP_LENOVO_M6X_PRO, &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);
    octans_reading_init(&r);
    rep[21] = 0;
    ASSERT_TRUE(octans_proto_parse_indep(rep, sizeof(rep), VAR_INDEP_LENOVO_M6X_PRO, &r));
    ASSERT_TRUE(r.asleep && !r.valid);
    ASSERT_EQ_INT(-1, r.battery_percent);
    ASSERT_EQ_INT(0, octans_proto_parse_indep(rep, 21, VAR_INDEP_LENOVO_M6X_PRO, &r));
    rep[0] = 0x0D;
    ASSERT_EQ_INT(0, octans_proto_parse_indep(rep, sizeof(rep), VAR_INDEP_LENOVO_M6X_PRO, &r));

    info.pid = 0x61E0u;
    info.usage_page = 0xFF1Cu;
    info.usage = 0x92u;
    info.input_len = info.output_len = 64;
    ASSERT_EQ_INT(VAR_INDEP_LENOVO_M6X_PRO_8K, first_matching_variant_info(&info));
    info.usage_page = 0x000Cu;
    info.usage = 1;
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));
    uint8_t rep_8k[64] = {0x04, 0x20, 0x00, 0x1A, [8] = 85};
    octans_reading_init(&r);
    ASSERT_TRUE(octans_proto_parse_indep(rep_8k, sizeof(rep_8k), VAR_INDEP_LENOVO_M6X_PRO_8K, &r));
    ASSERT_EQ_INT(85, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    rep_8k[9] = 2;
    ASSERT_TRUE(octans_proto_parse_indep(rep_8k, sizeof(rep_8k), VAR_INDEP_LENOVO_M6X_PRO_8K, &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);
    rep_8k[7] = 0xFE;
    ASSERT_EQ_INT(0, octans_proto_parse_indep(rep_8k, sizeof(rep_8k), VAR_INDEP_LENOVO_M6X_PRO_8K, &r));
    rep_8k[7] = 0xFF;
    ASSERT_EQ_INT(0, octans_proto_parse_indep(rep_8k, sizeof(rep_8k), VAR_INDEP_LENOVO_M6X_PRO_8K, &r));
    rep_8k[7] = 0;
    rep_8k[8] = 101;
    ASSERT_EQ_INT(0, octans_proto_parse_indep(rep_8k, sizeof(rep_8k), VAR_INDEP_LENOVO_M6X_PRO_8K, &r));
    rep_8k[8] = rep_8k[9] = 0;
    ASSERT_EQ_INT(0, octans_proto_parse_indep(rep_8k, sizeof(rep_8k), VAR_INDEP_LENOVO_M6X_PRO_8K, &r));
}

static void test_ikf_v11_pro_2_feature_battery(void) {
    octans_hid_info_t info = {0};
    info.vid = 0x38B1u;
    info.pid = 0x3419u;
    info.usage_page = 0xFF00u;
    info.usage = 1;
    info.output_len = 64;
    info.feature_len = 64;
    ASSERT_EQ_INT(VAR_INDEP_IKF_V11_PRO_2, first_matching_variant_info(&info));
    info.feature_len = 0;
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));
    info.pid = 0x3412u;
    info.input_len = 64;
    ASSERT_EQ_INT(VAR_INDEP_MCHOSE_V9, first_matching_variant_info(&info));

    uint8_t short_reply[64] = {0x03, 0x55, 0x80, 0, 6, 0, 0xFF, 7, 2, 0x0C, 83, 0xAA};
    uint8_t wrapped_reply[64] = {0x03, 0x55, 0x80, 0, 9, 0, 0xFF, 7, 5, 0xFA, 0x0C, 85, 5, 1, 0xAA};
    octans_proto_reading_t r;
    octans_reading_init(&r);
    ASSERT_TRUE(octans_proto_parse_indep(short_reply, sizeof(short_reply), VAR_INDEP_IKF_V11_PRO_2, &r));
    ASSERT_EQ_INT(83, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_UNKNOWN, r.power_state);
    ASSERT_TRUE(octans_proto_parse_indep(wrapped_reply, sizeof(wrapped_reply), VAR_INDEP_IKF_V11_PRO_2, &r));
    ASSERT_EQ_INT(85, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_UNKNOWN, r.power_state);
    ASSERT_EQ_INT(0, octans_proto_parse_indep(wrapped_reply, 14, VAR_INDEP_IKF_V11_PRO_2, &r));
    short_reply[10] = 101;
    ASSERT_EQ_INT(0, octans_proto_parse_indep(short_reply, sizeof(short_reply), VAR_INDEP_IKF_V11_PRO_2, &r));
    short_reply[10] = 83;
    short_reply[8] = 3;
    ASSERT_EQ_INT(0, octans_proto_parse_indep(short_reply, sizeof(short_reply), VAR_INDEP_IKF_V11_PRO_2, &r));
}

static void test_sony_h9(void) {
    ASSERT_EQ_INT(1, octans_h9_matches_port(L"usb\\vid_054c&pid_0e53&mi_06\\sample"));
    ASSERT_EQ_INT(1, octans_h9_matches_port(L"USB\\VID_054C&PID_0E53&MI_05\\sample"));
    ASSERT_EQ_INT(1, octans_h9_matches_port(L"USB\\VID_054C&PID_0E53\\sample"));
    ASSERT_EQ_INT(0, octans_h9_matches_port(L"USB\\VID_054C&PID_0E530&MI_06\\sample"));
    ASSERT_EQ_INT(0, octans_h9_matches_port(L"USB\\VID_054C&PID_FFFF&MI_06\\sample"));
    ASSERT_EQ_INT(0, octans_h9_matches_port(L"USB\\VID_054C&PID_0E53&MI_060\\sample"));
    ASSERT_EQ_INT(0, octans_h9_matches_port(L"USB\\VID_054C&PID_0E53&MI_06\\"));

    uint8_t link[] = {4, 255, 10, 0, 0x96, 0xc3, 0x12, 1, 0x10, 1, 0, 0, 0x7d};
    ASSERT_EQ_INT(0, octans_h9_connected(link, sizeof(link)));
    link[11] = 1;
    ASSERT_EQ_INT(-1, octans_h9_connected(link, sizeof(link)));
    link[12] = 0x7e;
    ASSERT_EQ_INT(1, octans_h9_connected(link, sizeof(link)));
    ASSERT_EQ_INT(-1, octans_h9_connected(link, sizeof(link) - 1));
    /* Captured on the 054C:0E53 receiver, with two unrelated leading bytes. */
    uint8_t b[] = {9, 8, 4, 255, 11, 0, 0x96, 0xc3, 0x14, 4, 0x10, 1, 0, 0, 0x32, 0xb4};
    octans_proto_reading_t r;
    ASSERT_EQ_INT(1, octans_h9_parse(b, sizeof(b), &r));
    ASSERT_EQ_INT(50, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    ASSERT_EQ_INT(OCTANS_DEV_HEADSET, r.kind);
    ASSERT_EQ_INT(1, r.is_estimated);
    for (size_t n = 0; n < sizeof(b); ++n) ASSERT_EQ_INT(0, octans_h9_parse(b, n, &r));
    b[13] = 1;
    ASSERT_EQ_INT(0, octans_h9_parse(b, sizeof(b), &r));
    b[15]++;
    ASSERT_EQ_INT(1, octans_h9_parse(b, sizeof(b), &r));
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    octans_merge_state_t m;
    octans_device_view_t view;
    octans_merge_init(&m);
    octans_merge_apply(&m, &r, 1, 1000);
    ASSERT_EQ_INT(1, octans_merge_export(&m, &view, 1));
    octans_merge_apply(&m, NULL, 0, 16000);
    ASSERT_EQ_INT(0, octans_merge_export(&m, &view, 1));
    octans_merge_apply(&m, &r, 1, 31000);
    ASSERT_EQ_INT(1, octans_merge_export(&m, &view, 1));
    b[14] = 255;
    b[15] = octans_crc_sum_range(b, 6, 14);
    ASSERT_EQ_INT(0, octans_h9_parse(b, sizeof(b), &r));
    /* A malformed event must not hide the next complete reply. */
    uint8_t stream[32];
    memcpy(stream, b, sizeof(b));
    b[13] = 0;
    b[14] = 100;
    b[15] = octans_crc_sum_range(b, 6, 14);
    memcpy(stream + sizeof(b), b, sizeof(b));
    ASSERT_EQ_INT(1, octans_h9_parse(stream, sizeof(stream), &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    b[13] = 2;
    b[15] = octans_crc_sum_range(b, 6, 14);
    ASSERT_EQ_INT(0, octans_h9_parse(b, sizeof(b), &r));

    /* INZONE Hub retries each GET with the next transaction number. */
    b[13] = 0;
    b[11] = 2;
    b[15] = octans_crc_sum_range(b, 6, 14);
    ASSERT_EQ_INT(1, octans_h9_parse(b, sizeof(b), &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    b[11] = 3;
    b[15] = octans_crc_sum_range(b, 6, 14);
    ASSERT_EQ_INT(0, octans_h9_parse(b, sizeof(b), &r));
    b[10] = 0xa0; /* NTFY_ACTIVE for BATTERY_INFO */
    b[13] = 1;
    b[14] = 75;
    b[15] = octans_crc_sum_range(b, 6, 14);
    ASSERT_EQ_INT(1, octans_h9_parse(b, sizeof(b), &r));
    ASSERT_EQ_INT(75, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    b[15]++;
    ASSERT_EQ_INT(0, octans_h9_parse(b, sizeof(b), &r));
    b[10] = 0x20;
    b[15] = octans_crc_sum_range(b, 6, 14);
    ASSERT_EQ_INT(0, octans_h9_parse(b, sizeof(b), &r));
    link[9] = 2;
    link[12] = octans_crc_sum_range(link, 4, 11);
    ASSERT_EQ_INT(-1, octans_h9_connected(link, sizeof(link)));
}

static void check_mouse_pair(octans_proto_reading_t radio, octans_proto_reading_t wired, int level) {
    strcpy(radio.stable_id, "radio");
    strcpy(wired.stable_id, "cable");
    for (int reverse = 0; reverse < 2; ++reverse) {
        octans_merge_state_t state;
        octans_merge_init(&state);
        octans_proto_reading_t pair[2] = {reverse ? wired : radio, reverse ? radio : wired};
        octans_device_view_t views[2];
        octans_merge_apply(&state, pair, 2, 1000);
        ASSERT_EQ_INT(1, octans_merge_export(&state, views, 2));
        ASSERT_EQ_INT(OCTANS_CONN_DONGLE_24G, views[0].conn);
        ASSERT_EQ_INT(radio.pid, views[0].pid);
        ASSERT_EQ_INT(OCTANS_PWR_CHARGING, views[0].power_state);
        ASSERT_EQ_INT(level, views[0].battery_percent);
        octans_merge_apply(&state, &wired, 1, 2000);
        ASSERT_EQ_INT(1, octans_merge_export(&state, views, 2));
        ASSERT_EQ_INT(OCTANS_CONN_WIRED, views[0].conn);
        ASSERT_EQ_INT(wired.battery_percent, views[0].battery_percent);
    }
}

static const proto_entry_t *unique_protocol_entry(const octans_hid_info_t *info) {
    const proto_entry_t *found = NULL;
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (!octans_proto_matches_iface(&g_protocols[i], info)) continue;
        ASSERT_TRUE(!found);
        found = &g_protocols[i];
    }
    return found;
}

static void test_g3_pro(void) {
    octans_hid_info_t info = {0};
    info.vid = 0x1D57; info.pid = 0xFA60; info.usage_page = 10; info.interface_num = 2;
    info.input_len = 5;
    wcscpy(info.product, L"2.4G Wireless Device");
    octans_proto_reading_t radio, cable;
    const proto_entry_t *entry = unique_protocol_entry(&info);
    ASSERT_TRUE(entry != NULL);
    if (!entry) return;
    octans_proto_init_reading_from_entry(entry, &info, &radio);
    uint8_t frame[] = {3, 14, 64, 1, 9};
    ASSERT_TRUE(octans_proto_parse_beken_push(frame, 5, &radio));
    ASSERT_EQ_INT(9, radio.battery_percent);
    ASSERT_EQ_INT(0, wcscmp(radio.name, L"Attack Shark G3 Pro"));
    info.pid = 0x212C;
    wcscpy(info.product, L"G3PRO Mouse");
    entry = unique_protocol_entry(&info);
    ASSERT_TRUE(entry != NULL);
    if (!entry) return;
    octans_proto_init_reading_from_entry(entry, &info, &cable);
    frame[3] = 3; frame[4] = 77;
    ASSERT_TRUE(octans_proto_parse_beken_push(frame, 5, &cable));
    ASSERT_EQ_INT(-1, cable.battery_percent);
    check_mouse_pair(radio, cable, 9);
    radio.cached_reading = 1;
    check_mouse_pair(radio, cable, -1);
    frame[3] = 2;
    ASSERT_TRUE(octans_proto_parse_beken_push(frame, 5, &cable));
    ASSERT_EQ_INT(OCTANS_PWR_FULL, cable.power_state);
    ASSERT_EQ_INT(100, cable.battery_percent);
    frame[1] = 0x55;
    ASSERT_TRUE(!octans_proto_parse_beken_push(frame, 5, &cable));
    info.is_bluetooth = 1;
    ASSERT_TRUE(!unique_protocol_entry(&info));
    info.is_bluetooth = 0; info.input_len = 8;
    ASSERT_TRUE(!unique_protocol_entry(&info));
}

/* #237: run both bus orders and force a fresh receiver after unplug. */
static void check_pr237_pair(octans_proto_reading_t radio, octans_proto_reading_t usb) {
    for (int order = 0; order < 2; ++order) {
        octans_merge_state_t s = {0};
        octans_device_view_t v[2];
        octans_proto_reading_t pair[2];
        pair[order] = radio;
        pair[1 - order] = usb;
        octans_merge_apply(&s, pair, 2, 1000);
        ASSERT_EQ_INT(1, octans_merge_export(&s, v, 2));
        ASSERT_EQ_INT(OCTANS_CONN_DONGLE_24G, v[0].conn);
        ASSERT_EQ_INT(90, v[0].battery_percent);
        ASSERT_EQ_INT(OCTANS_PWR_CHARGING, v[0].power_state);
        octans_merge_apply(&s, &radio, 1, 2000);
        ASSERT_EQ_INT(1, octans_merge_export(&s, v, 2));
        ASSERT_EQ_INT(58, v[0].battery_percent);
        ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, v[0].power_state);
        octans_merge_apply(&s, &usb, 1, 3000);
        ASSERT_EQ_INT(1, octans_merge_export(&s, v, 2));
        ASSERT_EQ_INT(OCTANS_CONN_WIRED, v[0].conn);
    }
}

static void test_pr237_extra_mice(void) {
    octans_hid_info_t aries = {.vid=0x39A5,.pid=0x3D21,.usage_page=0xFF90,.usage=1};
    ASSERT_TRUE(octans_proto_skip_generic_iface(&aries));
    static const uint16_t scyrox[][2] = {{4,3},{6,5},{8,7},{10,9},{12,11},{14,13},{16,15},{18,17}};
    octans_hid_info_t h = {.vid=0x395A, .usage_page=0xFF00, .usage=2, .interface_num=2,
        .input_len=64, .output_len=64};
    octans_proto_reading_t both[2];
    for (size_t i = 0; i < sizeof(scyrox)/sizeof(scyrox[0]); ++i) {
        for (int wire = 0; wire < 2; ++wire) {
            h.pid = scyrox[i][wire];
            strcpy(h.group_key, wire ? "usb" : "rx");
            const proto_entry_t *p = unique_protocol_entry(&h);
            ASSERT_TRUE(p && p->variant == VAR_SCYROX_CARD && octans_proto_skip_generic_iface(&h));
            if (!p) return;
            h.interface_num = 1;
            ASSERT_TRUE(!unique_protocol_entry(&h));
            h.interface_num = 2;
            h.output_len = 63;
            ASSERT_TRUE(!unique_protocol_entry(&h));
            h.output_len = 64;
            h.is_system_exclusive = 1;
            ASSERT_TRUE(!unique_protocol_entry(&h));
            h.is_system_exclusive = 0;
            octans_proto_reading_t *r = both + wire;
            octans_proto_init_reading_from_entry(p, &h, r);
            uint8_t data[64] = {8,0x2E,[4]=wire ? 90 : 58,wire,!wire,[12]=0x5A,0x39};
            data[14] = (uint8_t)scyrox[i][1];
            if (h.pid != 4 && h.pid != 10 && h.pid != 14) {
                data[14]++;
                data[63] = octans_crc_sum_range(data,0,62);
                ASSERT_TRUE(!octans_proto_parse_scyrox_card(data,64,r));
                data[14]--;
                ASSERT_TRUE(!octans_proto_parse_scyrox_card(data,64,r));
            } else if (h.pid == 10) data[14] = 7; /* existing V12M Ultra */
            data[63] = octans_crc_sum_range(data,0,62);
            ASSERT_TRUE(octans_proto_parse_scyrox_card(data,64,r) && r->valid && !r->asleep);
        }
        check_pr237_pair(both[0],both[1]);
        octans_merge_state_t s = {0};
        octans_device_view_t v[2];
        octans_merge_apply(&s,both,1,1000);
        octans_proto_reading_t sleep = both[0];
        sleep.asleep = 1; sleep.valid = sleep.link_online = 0;
        strcpy(sleep.stable_id,"second");
        octans_merge_apply_preview(&s,&sleep,1,1500);
        ASSERT_TRUE(octans_merge_export(&s,v,2)==1 && v[0].power_state==OCTANS_PWR_DISCHARGING);
        strcpy(sleep.stable_id,both[0].stable_id);
        octans_merge_apply_preview(&s,&sleep,1,1600);
        ASSERT_TRUE(octans_merge_export(&s,v,2)==1 && v[0].power_state==OCTANS_PWR_SLEEPING);
        octans_merge_apply(&s,both+1,1,2000);
        octans_merge_apply_preview(&s,&sleep,1,2500);
        ASSERT_TRUE(octans_merge_export(&s,v,2)==1 && v[0].power_state==OCTANS_PWR_CHARGING);
    }
    h.pid = 19;
    ASSERT_TRUE(!unique_protocol_entry(&h));
    h = (octans_hid_info_t){.vid=0x373E, .usage_page=0xFFFF, .interface_num=2, .feature_len=65};
    const uint16_t luna[][2] = {{0x84,0x54},{0x33,0x32}};
    for (int i = 0; i < 2; ++i) {
        for (int wire = 0; wire < 2; ++wire) {
            h.pid = luna[i][wire];
            strcpy(h.group_key,wire ? "usb" : "rx");
            const proto_entry_t *p = unique_protocol_entry(&h);
            ASSERT_TRUE(p && p->variant==VAR_SINO_LUNAFURY && octans_proto_skip_generic_iface(&h));
            if (!p) return;
            octans_proto_init_reading_from_entry(p,&h,&both[wire]);
            ASSERT_TRUE(!wcscmp(both[wire].name, i ? L"LUNA33" : L"LUNA33 EVO"));
            uint8_t packet[65] = {0,0xA1,0,wire ? 2 : 0,2,0,0x83,wire,wire ? 90 : 58};
            ASSERT_TRUE(!octans_proto_parse_oyrein(packet,65,&both[wire]));
            packet[3] ^= 2;
            ASSERT_TRUE(octans_proto_parse_oyrein(packet,65,&both[wire]));
            h.usage = 1;
            ASSERT_TRUE(!unique_protocol_entry(&h));
            h.usage = 0;
            h.feature_len = 64;
            ASSERT_TRUE(!unique_protocol_entry(&h));
            h.feature_len = 65;
        }
        check_pr237_pair(both[0],both[1]);
    }
    h = (octans_hid_info_t){.vid=0x373B,.pid=0x132A,.usage_page=0xFF02,.usage=2,.interface_num=1,
        .input_len=17,.output_len=17,.group_key="usb",.product=L"ATK F1 V3 PIKACHU Edition"};
    const proto_entry_t *p = unique_protocol_entry(&h);
    ASSERT_TRUE(p && p->variant==VAR_ATK_COMPX_8K && (p->flags & PROTO_F_WIRED));
    ASSERT_TRUE(octans_proto_skip_generic_iface(&h));
    h.usage_page=0xFF04;
    ASSERT_TRUE(!unique_protocol_entry(&h));
    h.usage_page=0xFF02;
    h.input_len=64;
    ASSERT_TRUE(!unique_protocol_entry(&h));
    h.input_len=17;
    wcscpy(h.product,L"Wireless mouse 8k dongle-M");
    ASSERT_TRUE(!unique_protocol_entry(&h));
}

static void test_pr237_receivers(void) {
    /* A HUB 2.0.0 model catalog: receiver, USB PID. The older 1B11
     * remains allowed to omit the embedded model field. */
    static const uint16_t ids[][2] = {
        {0x1459,0x4659}, {0x1464,0x4664}, {0x1452,0x4652}, {0x1B12,0x4B12},
        {0x1B0C,0x4B0C}, {0x1B0D,0x4B0D}, {0x1B14,0x4B14},
        {0x1B15,0x4B15}, {0x1B10,0x4B10}, {0x1B11,0x4B11}
    };
    for (size_t i = 0; i < sizeof(ids)/sizeof(ids[0]); ++i) {
        octans_proto_reading_t pair[2];
        for (int wired = 0; wired < 2; ++wired) {
            octans_hid_info_t h = {.vid=0x24AE, .pid=ids[i][wired], .usage_page=0xFF00,
                .usage=2, .input_len=19, .output_len=19, .interface_num=1};
            const proto_entry_t *entry = unique_protocol_entry(&h);
            ASSERT_TRUE(entry && entry->tx == TX_LISTEN && (entry->flags & PROTO_F_PASSIVE_ONLY));
            if (!entry) return;
            octans_proto_init_reading_from_entry(entry, &h, &pair[wired]);
            uint8_t p[19] = {7,0,0,0x20,3,0x20,3,1,43};
            p[7] = wired ? 2 : 1;
            p[8] = wired ? 86 : 43;
            p[13] = (uint8_t)ids[i][1];
            p[14] = (uint8_t)(ids[i][1] >> 8);
            octans_proto_reading_t *r = pair + wired;
            if (h.pid != 0x1B11u) {
                ASSERT_TRUE(!octans_parse_rapoo_v2_push(p, 18, r));
                p[13] ^= 1;
                ASSERT_TRUE(!octans_parse_rapoo_v2_push(p, 19, r));
                p[13] ^= 1;
                p[1] = 0xB0;
                ASSERT_TRUE(!octans_parse_rapoo_v2_push(p, 19, r));
                p[1] = 0;
                h.output_len = 0;
                ASSERT_TRUE(!unique_protocol_entry(&h));
                h.output_len = 19;
            }
            ASSERT_TRUE(octans_parse_rapoo_v2_push(p, 19, r));
            ASSERT_EQ_INT(wired ? OCTANS_CONN_WIRED : OCTANS_CONN_DONGLE_24G, r->conn);
            ASSERT_EQ_INT(p[8], r->battery_percent);
            h.usage = 14;
            ASSERT_TRUE(!unique_protocol_entry(&h));
            h.usage = 2; h.is_system_exclusive = 1;
            ASSERT_TRUE(!unique_protocol_entry(&h));
        }
        strcpy(pair[0].stable_id, "radio");
        strcpy(pair[1].stable_id, "cable");
        for (int reverse = 0; reverse < 2; ++reverse) {
            octans_merge_state_t state = {0};
            octans_device_view_t v[2];
            octans_proto_reading_t both[] = {pair[reverse], pair[!reverse]};
            octans_merge_apply(&state, both, 2, 1000);
            ASSERT_EQ_INT(1, octans_merge_export(&state, v, 2));
            ASSERT_EQ_INT(OCTANS_CONN_DONGLE_24G, v[0].conn);
            ASSERT_EQ_INT(OCTANS_PWR_CHARGING, v[0].power_state);
            ASSERT_EQ_INT(86, v[0].battery_percent);
            both[reverse].cached_reading = 1;
            octans_merge_apply(&state, both, 2, 2000);
            ASSERT_EQ_INT(1, octans_merge_export(&state, v, 2));
            ASSERT_EQ_INT(OCTANS_CONN_WIRED, v[0].conn);
            both[reverse].cached_reading = 0;
            both[!reverse].cached_reading = 1;
            octans_merge_apply(&state, both, 2, 3000);
            ASSERT_EQ_INT(1, octans_merge_export(&state, v, 2));
            ASSERT_EQ_INT(43, v[0].battery_percent);
            ASSERT_TRUE(!v[0].cached_reading && v[0].updated_ms == 3000);
        }
    }
    octans_hid_info_t h = {.vid=0x373E, .pid=0x0084, .usage_page=0xFFFF, .interface_num=2,
        .feature_len=65, .manufacturer=L"Luna33", .product=L"TYPE33ES"};
    const proto_entry_t *entry = unique_protocol_entry(&h);
    ASSERT_TRUE(entry && entry->variant == VAR_SINO_LUNAFURY);
    if (!entry) return;
    octans_proto_reading_t r;
    octans_proto_init_reading_from_entry(entry, &h, &r);
    ASSERT_TRUE(!wcscmp(r.name, L"LUNA33 EVO"));
    uint8_t reply[65] = {0,0xA1,0,2,2,0,0x83,0,100};
    ASSERT_TRUE(octans_proto_parse_oyrein(reply, sizeof(reply), &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    reply[3] = 0;
    ASSERT_TRUE(!octans_proto_parse_oyrein(reply, sizeof(reply), &r));
    h.feature_len = 64;
    ASSERT_TRUE(!unique_protocol_entry(&h));
    h.feature_len = 65; h.interface_num = 1;
    ASSERT_TRUE(!unique_protocol_entry(&h));
    h.interface_num = 2; h.is_bluetooth = 1;
    ASSERT_TRUE(!unique_protocol_entry(&h));
    h.is_bluetooth = 0; h.pid = 0x0086;
    ASSERT_EQ_INT(VAR_SINO_OYREIN_PONG_ZERO, first_matching_variant_info(&h));
}

static void test_zg4_and_barracuda(void) {
    octans_hid_info_t info = {0};
    info.vid = 0x3654; info.pid = 0x5055; info.usage_page = 0xFF05; info.usage = 1;
    info.interface_num = 4; info.input_len = info.output_len = 64;
    wcscpy(info.product, L"ZhuAudio ZG4");
    ASSERT_EQ_INT(VAR_INDEP_ZG4, first_matching_variant_info(&info));
    info.usage_page = 0xFF02; info.usage = 2;
    ASSERT_TRUE(!unique_protocol_entry(&info));
    info.interface_num = 3;
    ASSERT_TRUE(!unique_protocol_entry(&info));
    uint8_t req[64];
    octans_proto_build_zg4(8, req);
    const uint8_t get7[64] = {0xCD,0xEE,128,0,6,0,255,8,2,254,7,170};
    ASSERT_TRUE(!memcmp(req, get7, 64));
    octans_proto_reading_t r = {0};
    uint8_t zg[64] = {0xCE,0xEA,128,0,8,0,255,8,4,7,100,0,0,170};
    ASSERT_TRUE(octans_proto_parse_zg4(zg, 64, 8, &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    zg[10] = 0x80 | 73;
    ASSERT_TRUE(octans_proto_parse_zg4(zg, 64, 8, &r));
    ASSERT_EQ_INT(73, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    ASSERT_TRUE(!octans_proto_parse_zg4(zg, 64, 9, &r));
    ASSERT_TRUE(!octans_proto_parse_zg4(zg, 13, 8, &r));
    zg[10] = 0xFF;
    ASSERT_TRUE(!octans_proto_parse_zg4(zg, 64, 8, &r));
    zg[10] = 50; zg[9] = 0xFC;
    ASSERT_TRUE(!octans_proto_parse_zg4(zg, 64, 8, &r));
    zg[9] = 7; zg[13] = 0;
    ASSERT_TRUE(!octans_proto_parse_zg4(zg, 64, 8, &r));

    info.vid = 0x1532; info.pid = 0x053C; info.usage_page = 0xFF00; info.usage = 0;
    wcscpy(info.product, L"Razer Barracuda 2.4");
    ASSERT_EQ_INT(VAR_RAZER_MABEL, first_matching_variant_info(&info));
    info.is_system_exclusive = 1;
    ASSERT_TRUE(!unique_protocol_entry(&info));
    info.is_system_exclusive = 0; info.usage = 1;
    ASSERT_TRUE(!unique_protocol_entry(&info));
    octans_proto_build_mabel(33, req);
    const uint8_t battery[64] = {1,128,8,'P','A',8,8,3,33};
    ASSERT_TRUE(!memcmp(req, battery, 64));
    /* #231: final polling sequence at 141000..141063 ms, including the
     * interleaved remote-select ACK. Earlier polls reported 97%. */
    uint8_t link[64] = {1,128,14,'P','I',8,0xD3,0x20,0x85,0,0,4,0,32,1,1,1};
    uint8_t charge[64] = {1,128,14,'P','I',8,0xD4,0x3C,0x85,0,0,4,0,42,1,1,0};
    uint8_t pi[64] = {1,128,14,'P','I',8,0xD5,0x58,0x85,0,0,4,0,33,1,1,98};
    const uint8_t ack[64] = {1,128,13,'P','I',1,192,0xB1,0x74,1,0,3,0,14,136,0};
    octans_reading_init(&r);
    ASSERT_TRUE(octans_proto_parse_mabel(link, 64, 32, &r));
    ASSERT_TRUE(r.link_online && !r.offline && !r.valid);
    ASSERT_TRUE(!octans_proto_parse_mabel(ack, 64, 42, &r));
    ASSERT_TRUE(octans_proto_parse_mabel(charge, 64, 42, &r));
    ASSERT_TRUE(!r.valid);
    ASSERT_TRUE(octans_proto_parse_mabel(pi, 64, 33, &r));
    ASSERT_EQ_INT(98, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    charge[14] = 2; charge[16] = 1;
    ASSERT_TRUE(!octans_proto_parse_mabel(charge, 64, 42, &r));
    charge[14] = 1;
    ASSERT_TRUE(octans_proto_parse_mabel(charge, 64, 42, &r));
    pi[16] = 97;
    ASSERT_TRUE(octans_proto_parse_mabel(pi, 64, 33, &r));
    ASSERT_EQ_INT(97, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    ASSERT_TRUE(!octans_proto_parse_mabel(pi, 64, 42, &r));
    ASSERT_TRUE(!octans_proto_parse_mabel(pi, 16, 33, &r));
    pi[16] = 101;
    ASSERT_TRUE(!octans_proto_parse_mabel(pi, 64, 33, &r));
    pi[16] = 97; pi[11] = 3;
    ASSERT_TRUE(!octans_proto_parse_mabel(pi, 64, 33, &r));
    pi[11] = 4; pi[0] = 2;
    ASSERT_TRUE(!octans_proto_parse_mabel(pi, 64, 33, &r));
    link[16] = 0;
    ASSERT_TRUE(octans_proto_parse_mabel(link, 64, 32, &r));
    ASSERT_TRUE(r.offline && !r.valid && !r.link_online);
    ASSERT_EQ_INT(OCTANS_PWR_OFFLINE, r.power_state);
    pi[0] = 1;
    ASSERT_TRUE(!octans_proto_parse_mabel(pi, 64, 33, &r));
}

static void test_zero(void) {
    octans_hid_info_t info = {0};
    info.vid = 0x373B; info.pid = 0x1155; info.usage_page = 0xFF05; info.usage = 1;
    info.interface_num = 3; info.input_len = info.output_len = 64;
    const proto_entry_t *entry = unique_protocol_entry(&info);
    ASSERT_TRUE(entry != NULL);
    if (!entry) return;
    octans_proto_reading_t radio, wired;
    octans_proto_init_reading_from_entry(entry, &info, &radio);
    uint8_t req[64];
    octans_proto_build_zero(0x4A, 0, req);
    const uint8_t identify[64] = {8,0xCB,0x72,8,0,1,0x4A,6};
    ASSERT_TRUE(!memcmp(req, identify, 64));
    uint8_t model[64] = {8,0x72,0,8,0,0x4A,6,0,1,1};
    ASSERT_TRUE(!wcscmp(radio.name, L"ATK 8K L1"));
    int zero = 0;
    model[9] = 8;
    ASSERT_TRUE(octans_proto_parse_atk_l1_model(model, 64, &zero));
    ASSERT_TRUE(!zero);
    model[9] = 1; model[2] = 2;
    ASSERT_TRUE(!octans_proto_parse_atk_l1_model(model, 64, &zero));
    ASSERT_TRUE(!zero);
    model[2] = 0;
    ASSERT_TRUE(octans_proto_parse_atk_l1_model(model, 64, &zero));
    ASSERT_TRUE(zero);
    wcscpy(radio.name, L"ATK ZERO");
    uint8_t batt[64] = {8,0x72,0,3,0,7,1,0};
    ASSERT_TRUE(!octans_proto_parse_atk_phantom_battery(batt, 64, &radio));
    batt[7] = 87;
    ASSERT_TRUE(octans_proto_parse_atk_phantom_battery(batt, 64, &radio));
    ASSERT_EQ_INT(87, radio.battery_percent);
    info.pid = 0x1154;
    entry = unique_protocol_entry(&info);
    ASSERT_TRUE(entry != NULL);
    if (!entry) return;
    octans_proto_init_reading_from_entry(entry, &info, &wired);
    octans_proto_build_zero(7, 1, req);
    ASSERT_EQ_INT(0, req[5]);
    ASSERT_EQ_INT(0x7C, req[1]);
    batt[3] = 0x3A; batt[7] = 100;
    ASSERT_TRUE(octans_proto_parse_atk_phantom_battery(batt, 64, &wired));
    batt[5] = 15; batt[7] = 1;
    ASSERT_TRUE(octans_proto_parse_atk_phantom_charging(batt, 64, &wired));
    check_mouse_pair(radio, wired, 100);
    info.interface_num = 2;
    ASSERT_TRUE(!unique_protocol_entry(&info));
    info.interface_num = 3; info.is_bluetooth = 1;
    ASSERT_TRUE(!unique_protocol_entry(&info));
}

static void test_atk_phantom_8k(void) {
    octans_hid_info_t info = {0};
    info.vid = 0x373Bu;
    info.pid = 0x12F5u;
    info.usage_page = 0xFF05u;
    info.usage = 0x0001u;
    info.interface_num = 3;
    info.input_len = 64u;
    info.output_len = 64u;
    ASSERT_EQ_INT(VAR_ATK_PHANTOM_8K, first_matching_variant_info(&info));
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (g_protocols[i].variant == VAR_ATK_54L15_64B) {
            ASSERT_EQ_INT(0, octans_proto_matches_iface(&g_protocols[i], &info));
        }
    }
    info.interface_num = 2;
    ASSERT_EQ_INT(VAR_ATK_54L15_64B, first_matching_variant_info(&info));
    info.interface_num = 3;
    info.input_len = 20u;
    ASSERT_EQ_INT(VAR_ATK_54L15_64B, first_matching_variant_info(&info));
    info.input_len = 64u;
    info.pid = 0x1299u;
    ASSERT_EQ_INT(VAR_ATK_54L15_64B, first_matching_variant_info(&info));

    const uint8_t battery_request[64] = {0x08, 0x7D, 0x72, 0x02, 0, 1, 0x07, 1};
    const uint8_t charging_request[64] = {0x08, 0x85, 0x72, 0x02, 0, 1, 0x0F, 1};
    uint8_t req[64];
    octans_proto_build_atk_phantom(0x07u, req);
    ASSERT_TRUE(memcmp(req, battery_request, sizeof(req)) == 0);
    octans_proto_build_atk_phantom(0x0Fu, req);
    ASSERT_TRUE(memcmp(req, charging_request, sizeof(req)) == 0);

    octans_proto_reading_t r;
    octans_reading_init(&r);
    uint8_t battery[] = {0x08, 0x72, 0, 0x3A, 0, 0x07, 1, 99};
    const uint8_t ack[] = {0x08, 0x72, 2, 0, 1, 0x07, 1, 0};
    ASSERT_EQ_INT(0, octans_proto_parse_atk_phantom_battery(ack, sizeof(ack), &r));
    ASSERT_EQ_INT(1, octans_proto_parse_atk_54l15(ack, sizeof(ack), &r));
    ASSERT_EQ_INT(1, octans_proto_parse_atk_phantom_battery(battery, sizeof(battery), &r));
    ASSERT_EQ_INT(99, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    battery[7] = 101;
    ASSERT_EQ_INT(0, octans_proto_parse_atk_phantom_battery(battery, sizeof(battery), &r));
    battery[7] = 56;
    battery[6] = 2;
    ASSERT_EQ_INT(0, octans_proto_parse_atk_phantom_battery(battery, sizeof(battery), &r));
    battery[6] = 0;
    ASSERT_EQ_INT(0, octans_proto_parse_atk_phantom_battery(battery, sizeof(battery), &r));

    uint8_t charging[] = {0x00, 0x08, 0x72, 0, 0x3A, 0, 0x0F, 1, 1};
    ASSERT_EQ_INT(0, octans_proto_parse_atk_phantom_charging(ack, sizeof(ack), &r));
    ASSERT_EQ_INT(1, octans_proto_parse_atk_phantom_charging(charging, sizeof(charging), &r));
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    ASSERT_EQ_INT(99, r.battery_percent);
    charging[8] = 0;
    ASSERT_EQ_INT(1, octans_proto_parse_atk_phantom_charging(charging, sizeof(charging), &r));
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
}

static void test_aula_kunlun_x5_ultra(void) {
    octans_hid_info_t info = {0};
    info.vid = 0x38A6u; info.pid = 0x28F9u;
    info.usage_page = 0xFFA8u; info.usage = 2u; info.interface_num = 2;
    info.input_len = 64u; info.output_len = 64u;
    wcscpy(info.product, L"AULA Receiver");
    ASSERT_EQ_INT(VAR_INDEP_AULA_X5_ULTRA, first_matching_variant_info(&info));
    info.usage_page = 0xFF80u; info.usage = 1u;
    ASSERT_TRUE(first_matching_variant_info(&info) != VAR_INDEP_AULA_X5_ULTRA);
    info.usage_page = 0xFF02u; info.feature_len = 64u;
    ASSERT_TRUE(first_matching_variant_info(&info) != VAR_INDEP_AULA_X5_ULTRA);
    info.usage_page = 0xFFA8u; info.usage = 2u; info.feature_len = 0u;
    info.pid = 0x28FDu;
    ASSERT_TRUE(first_matching_variant_info(&info) != VAR_INDEP_AULA_X5_ULTRA);

    octans_proto_reading_t r;
    octans_reading_init(&r);
    uint8_t online[64] = {0x0A, 0xD0, 1, 0, 1};
    ASSERT_TRUE(octans_proto_parse_aula_x5_ultra(online, sizeof(online), 0xD0u, &r));
    online[4] = 0;
    ASSERT_TRUE(!octans_proto_parse_aula_x5_ultra(online, sizeof(online), 0xD0u, &r));
    uint8_t identity[64] = {0x0A, 0xA0, 18, 0, 0xA6, 0x38, 0x08, 0x2F};
    ASSERT_TRUE(octans_proto_parse_aula_x5_ultra(identity, sizeof(identity), 0xA0u, &r));
    identity[6] = 0xF7; identity[7] = 0x28; /* L9 on the same receiver. */
    ASSERT_TRUE(!octans_proto_parse_aula_x5_ultra(identity, sizeof(identity), 0xA0u, &r));

    uint8_t battery[64] = {0x0A, 0x81, 18, 0, [18] = 72};
    ASSERT_TRUE(octans_proto_parse_aula_x5_ultra(battery, sizeof(battery), 0x81u, &r));
    ASSERT_EQ_INT(72, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    battery[17] = 1;
    ASSERT_TRUE(octans_proto_parse_aula_x5_ultra(battery, sizeof(battery), 0x81u, &r));
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    battery[18] = 100; battery[19] = 1;
    ASSERT_TRUE(octans_proto_parse_aula_x5_ultra(battery, sizeof(battery), 0x81u, &r));
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);
    ASSERT_TRUE(!octans_proto_parse_aula_x5_ultra(battery, 19u, 0x81u, &r));
    battery[18] = 101;
    ASSERT_TRUE(!octans_proto_parse_aula_x5_ultra(battery, sizeof(battery), 0x81u, &r));
    battery[18] = 72; battery[3] = 1;
    ASSERT_TRUE(!octans_proto_parse_aula_x5_ultra(battery, sizeof(battery), 0x81u, &r));
}

static void test_hp_e1lv_24g(void) {
    octans_hid_info_t info = {
        .vid = 0x276Du, .pid = 0x3507u, .usage_page = 0xFFB5u, .usage = 0x0001u,
        .input_len = 8u, .output_len = 8u, .interface_num = -1
    };
    wcscpy(info.product, L"HP Engineer 1 Mouse");
    ASSERT_EQ_INT(VAR_INDEP_HP_E1LV, first_matching_variant_info(&info));
    info.output_len = 64u;
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));
    info.output_len = 8u;
    info.is_bluetooth = 1;
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));
    info.is_bluetooth = 0;
    info.usage = 0x0002u;
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));
    info.usage = 0x0001u;
    wcscpy(info.product, L"Other Mouse");
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));

    /* Contributor's captured discharging frame, with charge and link variants below. */
    uint8_t power[8] = {0xB5, 0x05, 0x20, 0x04, 0x28, 0x18, 0x00, 0x00};
    octans_proto_reading_t r;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_hp_e1lv(power, sizeof(power), 0, &r));
    ASSERT_EQ_INT(40, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    ASSERT_EQ_INT(1, r.link_online);

    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_hp_e1lv(power, sizeof(power), 1, &r));
    ASSERT_EQ_INT(OCTANS_PWR_SLEEPING, r.power_state);
    ASSERT_EQ_INT(0, r.link_online);

    power[6] = 1u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_hp_e1lv(power, sizeof(power), 0, &r));
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    power[4] = 100u;
    ASSERT_EQ_INT(1, octans_proto_parse_hp_e1lv(power, sizeof(power), 0, &r));
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);
    ASSERT_EQ_INT(0, octans_proto_parse_hp_e1lv(power, sizeof(power) - 1u, 0, &r));
    power[4] = 101u;
    ASSERT_EQ_INT(0, octans_proto_parse_hp_e1lv(power, sizeof(power), 0, &r));
    power[4] = 40u;
    power[2] = 0x24u;
    ASSERT_EQ_INT(0, octans_proto_parse_hp_e1lv(power, sizeof(power), 0, &r));
}

static void test_delux_m900_and_cmk75(void) {
    octans_hid_info_t info = {
        .vid = 0x320Fu, .usage_page = 0xFF1Cu, .usage = 0x0092u,
        .input_len = 64u, .output_len = 64u, .interface_num = 1
    };
    const uint16_t delux_pids[] = {0x2260u, 0x226Du, 0x225Bu, 0x225Au, 0x2271u, 0x2289u};
    for (size_t i = 0; i < sizeof(delux_pids) / sizeof(delux_pids[0]); ++i) {
        info.pid = delux_pids[i];
        ASSERT_EQ_INT(VAR_INDEP_DELUX_M618, first_matching_variant_info(&info));
        info.input_len = 33u;
        ASSERT_TRUE(first_matching_variant_info(&info) != VAR_INDEP_DELUX_M618);
        info.input_len = 64u;
        info.is_bluetooth = 1;
        ASSERT_TRUE(first_matching_variant_info(&info) != VAR_INDEP_DELUX_M618);
        info.is_bluetooth = 0;
    }
    info.pid = 0x5088u; /* Existing ATK keyboard on a shared vendor ID. */
    ASSERT_TRUE(first_matching_variant_info(&info) != VAR_INDEP_DELUX_M618);
    info.pid = 0x221Du;
    info.input_len = 33u;
    ASSERT_EQ_INT(VAR_INDEP_DELUX_M618, first_matching_variant_info(&info));

    octans_proto_reading_t r;
    octans_reading_init(&r);
    r.vid = 0x320Fu;
    r.pid = 0x2260u;
    const uint8_t mouse_awake[64] = {0x04, 0xD4, 0x6E, 0x1A, 0x06, 0, 0, 0, 0x33};
    const uint8_t mouse_sleep[64] = {0x04, 0, 0, 0x50, 0x06, 0, 0, 0, 0x31};
    ASSERT_EQ_INT(1, octans_proto_parse_delux_m618(mouse_awake, sizeof(mouse_awake), &r));
    ASSERT_EQ_INT(51, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    octans_reading_init(&r);
    r.vid = 0x320Fu;
    r.pid = 0x2260u;
    ASSERT_EQ_INT(1, octans_proto_parse_delux_m618(mouse_sleep, sizeof(mouse_sleep), &r));
    ASSERT_EQ_INT(OCTANS_PWR_SLEEPING, r.power_state);
    ASSERT_EQ_INT(-1, r.battery_percent);
    r.pid = 0x221Du;
    ASSERT_EQ_INT(0, octans_proto_parse_delux_m618(mouse_sleep, sizeof(mouse_sleep), &r));

    uint8_t keyboard[65] = {0x00, 0x00, 0x4E, 0x00, 0x01, 0x01, 0x01, 0x01};
    octans_reading_init(&r);
    r.vid = 0x3151u;
    r.pid = 0x4011u;
    ASSERT_EQ_INT(1, octans_proto_parse_rongyuan_f7(keyboard, sizeof(keyboard), &r));
    ASSERT_EQ_INT(1, r.asleep);
    ASSERT_EQ_INT(0, r.valid);
    ASSERT_EQ_INT(OCTANS_PWR_SLEEPING, r.power_state);
    octans_reading_init(&r);
    r.vid = 0x3151u;
    r.pid = 0x4012u;
    ASSERT_EQ_INT(1, octans_proto_parse_rongyuan_f7(keyboard, sizeof(keyboard), &r));
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    keyboard[4] = 0u;
    octans_reading_init(&r);
    r.vid = 0x3151u;
    r.pid = 0x4011u;
    ASSERT_EQ_INT(1, octans_proto_parse_rongyuan_f7(keyboard, sizeof(keyboard), &r));
    ASSERT_EQ_INT(78, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
}

static void test_issue126_rapoo_vt3_v2(void) {
    octans_proto_reading_t r;
    const proto_entry_t *hit = NULL;

    ASSERT_EQ_INT((int)VAR_RAPOO_MOUSE_R7,
                  first_matching_variant(0x24AEu, 0x1462u, 0xFF00u, 0x0002u, 2));
    ASSERT_EQ_INT((int)VAR_RAPOO_MOUSE_R7,
                  first_matching_variant(0x24AEu, 0x4662u, 0xFF00u, 0x0002u, 2));
    for (size_t i = 0; i < g_protocols_count; ++i) {
        octans_hid_info_t info;
        memset(&info, 0, sizeof(info));
        info.vid = 0x24AEu;
        info.pid = 0x1462u;
        info.usage_page = 0xFF00u;
        info.usage = 0x0002u;
        info.interface_num = 2;
        if (octans_proto_matches_iface(&g_protocols[i], &info)) {
            hit = &g_protocols[i];
            break;
        }
    }
    ASSERT_TRUE(hit != NULL);
    ASSERT_EQ_INT(0x1462, (int)octans_dec16(hit->pid, 2u));
    ASSERT_EQ_INT((int)TX_LISTEN, (int)hit->tx);
    ASSERT_TRUE((hit->flags & PROTO_F_PASSIVE_ONLY) != 0);
    ASSERT_TRUE(strstr(hit->name, "VT3 V2") != NULL);

    /* A HUB 2.0.0: WebHID payload[6]/[7] become Win32 buffer[7]/[8]. */
    uint8_t f[64];
    memset(f, 0, sizeof(f));
    f[0] = 0x07u;
    f[7] = 1u;
    f[8] = 77u;
    ASSERT_TRUE(octans_proto_parse_rapoo(f, sizeof(f), VAR_RAPOO_MOUSE_R7, &r));
    ASSERT_EQ_INT(77, r.battery_percent);
    ASSERT_EQ_INT((int)OCTANS_PWR_DISCHARGING, (int)r.power_state);
    f[7] = 2u;
    ASSERT_TRUE(octans_proto_parse_rapoo(f, sizeof(f), VAR_RAPOO_MOUSE_R7, &r));
    ASSERT_EQ_INT((int)OCTANS_PWR_CHARGING, (int)r.power_state);
    f[7] = 3u;
    f[8] = 100u;
    ASSERT_TRUE(octans_proto_parse_rapoo(f, sizeof(f), VAR_RAPOO_MOUSE_R7, &r));
    ASSERT_EQ_INT((int)OCTANS_PWR_FULL, (int)r.power_state);
    f[7] = 0u;
    f[8] = 0u;
    ASSERT_EQ_INT(0, octans_proto_parse_rapoo(f, sizeof(f), VAR_RAPOO_MOUSE_R7, &r));
    f[7] = 4u;
    ASSERT_EQ_INT(0, octans_proto_parse_rapoo(f, sizeof(f), VAR_RAPOO_MOUSE_R7, &r));
    f[7] = 1u;
    f[8] = 101u;
    ASSERT_EQ_INT(0, octans_proto_parse_rapoo(f, sizeof(f), VAR_RAPOO_MOUSE_R7, &r));
    ASSERT_EQ_INT(0, octans_proto_parse_rapoo(f, 18u, VAR_RAPOO_MOUSE_R7, &r));
    f[0] = 0x08u;
    ASSERT_EQ_INT(0, octans_proto_parse_rapoo(f, sizeof(f), VAR_RAPOO_MOUSE_R7, &r));

    /* Cybercafe firmware may wrap the same payload after Report ID 0xB0. */
    memset(f, 0, sizeof(f));
    f[0] = 0x07u;
    f[1] = 0xB0u;
    f[8] = 2u;
    f[9] = 63u;
    ASSERT_TRUE(octans_proto_parse_rapoo(f, sizeof(f), VAR_RAPOO_MOUSE_R7, &r));
    ASSERT_EQ_INT(63, r.battery_percent);
    ASSERT_EQ_INT((int)OCTANS_PWR_CHARGING, (int)r.power_state);

    /* Update-only collections and other Rapoo families must not select 0x07. */
    ASSERT_EQ_INT(-1, first_matching_variant(0x24AEu, 0x1462u, 0xFF00u, 0x000Eu, 2));
    ASSERT_EQ_INT(-1, first_matching_variant(0x24AEu, 0x1462u, 0xFF00u, 0x0001u, 2));
    ASSERT_EQ_INT(-1, first_matching_variant(0x24AEu, 0x1462u, 0xFF00u, 0x0000u, 2));
    ASSERT_EQ_INT(-1, first_matching_variant(0x24AEu, 0x4662u, 0xFF00u, 0x000Eu, 2));
    ASSERT_EQ_INT((int)VAR_RAPOO_MOUSE_R7,
                  first_matching_variant(0x24AEu, 0x1B07u, 0xFF00u, 0x0002u, 2));
    ASSERT_EQ_INT((int)VAR_RAPOO_GEN1_BA,
                  first_matching_variant(0x24AEu, 0x1200u, 0xFF00u, 0x0002u, 2));
    ASSERT_EQ_INT(1, octans_proto_skip_generic(0x24AEu, 0x1462u));
    ASSERT_EQ_INT(1, octans_proto_skip_generic(0x24AEu, 0x4662u));
    for (int p_idx = 0; p_idx < 2; ++p_idx) {
        octans_hid_info_t winfo;
        memset(&winfo, 0, sizeof(winfo));
        winfo.vid = 0x24AEu;
        winfo.pid = (p_idx == 0) ? 0x1462u : 0x4662u;
        winfo.usage_page = 0xFF00u;
        winfo.usage = 0x0002u;
        winfo.interface_num = 2;
        for (size_t i = 0; i < g_protocols_count; ++i) {
            if (octans_dec16(g_protocols[i].pid, 2u) != 0xFFFFu) continue;
            ASSERT_EQ_INT(0, octans_proto_matches_iface(&g_protocols[i], &winfo));
        }
    }
}

static void test_togar_t9_wired(void) {
    octans_hid_info_t info = {.vid = 0x258Au, .usage_page = 0xFF00u, .usage = 1u, .feature_len = 520u};
    const uint16_t pids[] = {0x00FDu, 0x013Du, 0x018Fu, 0x01A1u};
    for (size_t i = 0; i < sizeof(pids) / sizeof(pids[0]); ++i) {
        info.pid = pids[i];
        ASSERT_EQ_INT(VAR_KB_TOGAR_T9, first_matching_variant_info(&info));
        info.usage_page = 0xFF02u;
        ASSERT_EQ_INT(VAR_KB_TOGAR_T9, first_matching_variant_info(&info));
        info.usage = 2u;
        ASSERT_EQ_INT(VAR_KB_TOGAR_T9, first_matching_variant_info(&info));
        info.feature_len = 0u;
        info.input_len = info.output_len = 20u;
        ASSERT_EQ_INT(VAR_KB_MCHOSE_BY, first_matching_variant_info(&info));
        info.input_len = info.output_len = 0u;
        info.feature_len = 520u;
        info.usage_page = 0xFF00u;
        info.usage = 1u;
    }
    info.is_system_exclusive = 1;
    ASSERT_TRUE(first_matching_variant_info(&info) != VAR_KB_TOGAR_T9);
    info.is_system_exclusive = 0;
    info.is_bluetooth = 1;
    ASSERT_TRUE(first_matching_variant_info(&info) != VAR_KB_TOGAR_T9);
    info.is_bluetooth = 0;
    info.usage = 3u;
    ASSERT_TRUE(first_matching_variant_info(&info) != VAR_KB_TOGAR_T9);
    info.usage = 1u;
    info.pid = 0x014Au;
    ASSERT_EQ_INT(VAR_KB_MCHOSE_BY, first_matching_variant_info(&info));
    info.vid = 0x25A7u;
    info.pid = 0xFA70u;
    ASSERT_TRUE(first_matching_variant_info(&info) != VAR_KB_TOGAR_T9);
}

static void test_eweadn_s9(void) {
    /* DeviceDriver.exe queries link state and two information pages in order. */
    static const uint8_t expected[][64] = {
        {0x03u, 0x98u, 0x50u, 0x00u, 0x01u, 0x47u},
        {0x03u, 0x21u, 0x50u, 0x00u, 0x02u, 0x4Fu, 0x80u},
        {0x03u, 0x22u, 0x50u, 0x00u, 0x02u, 0x4Fu, 0x81u}
    };
    static const uint8_t pages[] = {0u, 0x80u, 0x81u};
    uint8_t req[64];
    for (size_t i = 0; i < sizeof(pages); ++i) {
        octans_proto_build_eweadn_s9(pages[i], req);
        ASSERT_EQ_INT(0, memcmp(expected[i], req, sizeof(req)));
    }

    octans_proto_reading_t r;
    octans_reading_init(&r);
    /* Preserve the reported 98/97/95 values on both S9 receiver paths. */
    const uint8_t levels[] = {98, 97, 95};
    for (size_t i = 0; i < sizeof(levels); ++i) {
        ASSERT_TRUE(octans_proto_decode_eweadn_s9_power(levels[i], &r));
        ASSERT_EQ_INT(levels[i], r.battery_percent);
        uint8_t status[32] = {0x30, [13]=levels[i]};
        octans_reading_init(&r);
        ASSERT_TRUE(octans_proto_parse_eweadn(status, sizeof(status), &r, NULL));
        ASSERT_EQ_INT(levels[i], r.battery_percent);
    }
    ASSERT_EQ_INT(1, octans_proto_decode_eweadn_s9_power(64u, &r));
    ASSERT_EQ_INT(64, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    ASSERT_EQ_INT(1, octans_proto_decode_eweadn_s9_power(0x80u | 73u, &r));
    ASSERT_EQ_INT(73, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    ASSERT_EQ_INT(1, octans_proto_decode_eweadn_s9_power(0x80u | 100u, &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(0, octans_proto_decode_eweadn_s9_power(0xFFu, &r));

    /* An offline reply has only the receiver's name. It must update the same card. */
    r.vid = 0x372Eu;
    r.pid = 0x1026u;
    r.kind = OCTANS_DEV_MOUSE;
    r.conn = OCTANS_CONN_DONGLE_24G;
    r.merge_by_stable_id = 1;
    strcpy(r.stable_id, "372e:s9-receiver");
    wcscpy(r.name, L"EWEADN S9 Pro");
    octans_merge_state_t merge;
    octans_device_view_t views[2];
    octans_merge_init(&merge);
    octans_merge_apply(&merge, &r, 1u, 1000u);
    ASSERT_EQ_INT(1, (int)octans_merge_export(&merge, views, 2u));
    ASSERT_EQ_INT(0, wcscmp(views[0].name, L"EWEADN S9 Pro"));
    r.valid = 0;
    r.offline = 1;
    r.link_online = 0;
    wcscpy(r.name, L"EWEADN S9");
    octans_merge_apply(&merge, &r, 1u, 2000u);
    ASSERT_EQ_INT(1, (int)octans_merge_export(&merge, views, 2u));
    ASSERT_EQ_INT(OCTANS_PWR_OFFLINE, views[0].power_state);
    ASSERT_EQ_INT(0, wcscmp(views[0].name, L"EWEADN S9 Pro"));

    octans_hid_info_t info = {
        .vid = 0x372Eu, .pid = 0x1026u, .interface_num = 2,
        .usage_page = 0xFF00u, .usage = 1u, .feature_len = 64u
    };
    wcscpy(info.product, L"EWEADN S9");
    ASSERT_EQ_INT(VAR_INDEP_EWEADN_S9, first_matching_variant_info(&info));
    info.is_bluetooth = 1;
    ASSERT_TRUE(first_matching_variant_info(&info) != VAR_INDEP_EWEADN_S9);
    info.is_bluetooth = 0;
    info.feature_len = 63;
    ASSERT_TRUE(first_matching_variant_info(&info) != VAR_INDEP_EWEADN_S9);
    info.feature_len = 64;
    info.pid = 0x1029;
    ASSERT_EQ_INT(VAR_INDEP_EWEADN_S9, first_matching_variant_info(&info));
    info.pid = 0x1099;
    ASSERT_TRUE(first_matching_variant_info(&info) != VAR_INDEP_EWEADN_S9);
    info.pid = 0x1026;
    ASSERT_EQ_INT(1, octans_proto_skip_generic_iface(&info));

    /* #102 Wired EWEADN S9 series PIDs match with their model names and merge with 2.4G */
    info.pid = 0x1029u;
    wcscpy(info.product, L"EWEADN S9 Pro");
    ASSERT_EQ_INT((int)VAR_INDEP_EWEADN_S9, first_matching_variant_info(&info));
    info.pid = 0x1027u;
    wcscpy(info.product, L"EWEADN S9 Ultra");
    ASSERT_EQ_INT((int)VAR_INDEP_EWEADN_S9, first_matching_variant_info(&info));
    info.pid = 0x105Eu;
    wcscpy(info.product, L"EWEADN S9 Max");
    ASSERT_EQ_INT((int)VAR_INDEP_EWEADN_S9, first_matching_variant_info(&info));
    info.pid = 0x108Du;
    wcscpy(info.product, L"EWEADN S9 Ultra+");
    ASSERT_EQ_INT((int)VAR_INDEP_EWEADN_S9, first_matching_variant_info(&info));

    octans_proto_reading_t s9_pair[2];
    octans_reading_init(&s9_pair[0]);
    octans_reading_init(&s9_pair[1]);
    s9_pair[0].vid = 0x372Eu; s9_pair[0].pid = 0x103Du;
    s9_pair[0].kind = OCTANS_DEV_MOUSE; s9_pair[0].conn = OCTANS_CONN_DONGLE_24G;
    s9_pair[0].offline = 1; s9_pair[0].power_state = OCTANS_PWR_OFFLINE;
    s9_pair[0].merge_by_stable_id = 1;
    wcscpy(s9_pair[0].brand, L"EWEADN");
    wcscpy(s9_pair[0].name, L"EWEADN S9");
    strcpy(s9_pair[0].stable_id, "372e:vid_372e&pid_103d@0001");

    s9_pair[1].vid = 0x372Eu; s9_pair[1].pid = 0x1029u;
    s9_pair[1].kind = OCTANS_DEV_MOUSE; s9_pair[1].conn = OCTANS_CONN_WIRED;
    s9_pair[1].valid = 1; s9_pair[1].battery_percent = 88;
    s9_pair[1].power_state = OCTANS_PWR_CHARGING;
    s9_pair[1].merge_by_stable_id = 1;
    wcscpy(s9_pair[1].brand, L"EWEADN");
    wcscpy(s9_pair[1].name, L"EWEADN S9 Pro");
    strcpy(s9_pair[1].stable_id, "372e:vid_372e&pid_1029@0002");

    octans_merge_state_t s9_m;
    octans_device_view_t s9_v[2];
    octans_merge_init(&s9_m);
    octans_merge_apply(&s9_m, s9_pair, 2u, 1000ULL);
    ASSERT_EQ_INT(1, (int)octans_merge_export(&s9_m, s9_v, 2u));
    ASSERT_EQ_INT(OCTANS_CONN_WIRED, s9_v[0].conn);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, s9_v[0].power_state);
    ASSERT_EQ_INT(88, s9_v[0].battery_percent);
    ASSERT_EQ_INT(0, wcscmp(s9_v[0].name, L"EWEADN S9 Pro"));

    s9_pair[0].offline = 0; s9_pair[0].valid = 1; s9_pair[0].battery_percent = 87;
    s9_pair[0].power_state = OCTANS_PWR_DISCHARGING;
    wcscpy(s9_pair[0].name, L"EWEADN S9 Pro");
    octans_merge_apply(&s9_m, s9_pair, 2u, 16000ULL);
    ASSERT_EQ_INT(1, (int)octans_merge_export(&s9_m, s9_v, 2u));
    ASSERT_EQ_INT(OCTANS_CONN_DONGLE_24G, s9_v[0].conn);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, s9_v[0].power_state);
    ASSERT_EQ_INT(88, s9_v[0].battery_percent);

    /* Wired 0x80 model-page failure / NULL reply.name must preserve original name without crashing */
    octans_proto_reading_t s9_null_res;
    octans_reading_init(&s9_null_res);
    wcscpy(s9_null_res.name, L"EWEADN S9 Ultra+");
    ASSERT_EQ_INT(1, octans_proto_apply_eweadn_s9_result(NULL, (uint8_t)(0x80u | 68u), 1, &s9_null_res));
    ASSERT_EQ_INT(1, s9_null_res.valid);
    ASSERT_EQ_INT(68, s9_null_res.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, s9_null_res.power_state);
    ASSERT_EQ_INT(OCTANS_CONN_WIRED, s9_null_res.conn);
    ASSERT_EQ_INT(0, wcscmp(s9_null_res.name, L"EWEADN S9 Ultra+"));
    ASSERT_EQ_INT(1, octans_proto_apply_eweadn_s9_result("EWEADN S9 Max", 55u, 0, &s9_null_res));
    ASSERT_EQ_INT(55, s9_null_res.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, s9_null_res.power_state);
    ASSERT_EQ_INT(0, wcscmp(s9_null_res.name, L"EWEADN S9 Max"));

    /* S9 Ultra vs S9 Ultra+ must NOT collapse across buses; same model merges in either order */
    octans_proto_reading_t s9_u[2];
    octans_reading_init(&s9_u[0]);
    octans_reading_init(&s9_u[1]);
    s9_u[0].vid = 0x372Eu; s9_u[0].pid = 0x1026u; s9_u[0].kind = OCTANS_DEV_MOUSE;
    s9_u[0].conn = OCTANS_CONN_DONGLE_24G; s9_u[0].valid = 1; s9_u[0].battery_percent = 70;
    s9_u[0].power_state = OCTANS_PWR_DISCHARGING; s9_u[0].merge_by_stable_id = 1;
    wcscpy(s9_u[0].brand, L"EWEADN"); wcscpy(s9_u[0].name, L"EWEADN S9 Ultra");
    strcpy(s9_u[0].stable_id, "372e:s9_24g_a");

    s9_u[1] = s9_u[0];
    s9_u[1].pid = 0x108Du; s9_u[1].conn = OCTANS_CONN_WIRED;
    s9_u[1].battery_percent = 75; s9_u[1].power_state = OCTANS_PWR_CHARGING;
    wcscpy(s9_u[1].name, L"EWEADN S9 Ultra+");
    strcpy(s9_u[1].stable_id, "372e:s9_wired_b");

    octans_merge_state_t s9_split;
    octans_device_view_t s9_sv[4];
    octans_merge_init(&s9_split);
    octans_merge_apply(&s9_split, s9_u, 2u, 1000ULL);
    ASSERT_EQ_INT(2, (int)octans_merge_export(&s9_split, s9_sv, 4u));

    /* Same model Ultra+ in both enumeration orders merges cleanly + falls back to wired when 2.4G goes offline */
    wcscpy(s9_u[0].name, L"EWEADN S9 Ultra+");
    octans_proto_reading_t s9_rev[2] = { s9_u[1], s9_u[0] };
    for (int order = 0; order < 2; ++order) {
        octans_merge_state_t m_ord;
        octans_device_view_t v_ord[4];
        octans_merge_init(&m_ord);
        octans_merge_apply(&m_ord, order == 0 ? s9_u : s9_rev, 2u, 1000ULL);
        ASSERT_EQ_INT(1, (int)octans_merge_export(&m_ord, v_ord, 4u));
        ASSERT_EQ_INT(OCTANS_CONN_DONGLE_24G, v_ord[0].conn);
        ASSERT_EQ_INT(OCTANS_PWR_CHARGING, v_ord[0].power_state);
        ASSERT_EQ_INT(75, v_ord[0].battery_percent);
        ASSERT_EQ_INT(0, wcscmp(v_ord[0].name, L"EWEADN S9 Ultra+"));
    }
    octans_merge_state_t m_fb;
    octans_device_view_t v_fb[4];
    octans_merge_init(&m_fb);
    octans_merge_apply(&m_fb, s9_u, 2u, 1000ULL);
    s9_u[0].valid = 0; s9_u[0].offline = 1; s9_u[0].power_state = OCTANS_PWR_OFFLINE;
    wcscpy(s9_u[0].name, L"EWEADN S9");
    octans_merge_apply(&m_fb, s9_u, 2u, 16000ULL);
    ASSERT_EQ_INT(1, (int)octans_merge_export(&m_fb, v_fb, 4u));
    ASSERT_EQ_INT(OCTANS_CONN_WIRED, v_fb[0].conn);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, v_fb[0].power_state);
    ASSERT_EQ_INT(75, v_fb[0].battery_percent);
    info.pid = 0x1026u;
    wcscpy(info.product, L"EWEADN S7Max");
    ASSERT_TRUE(first_matching_variant_info(&info) != VAR_INDEP_EWEADN_S9);
    ASSERT_EQ_INT(0, octans_proto_skip_generic_iface(&info));
    wcscpy(info.product, L"EWEADN S9");
    info.usage_page = 0xFF06;
    info.feature_len = 0;
    info.input_len = 32;
    info.output_len = 64;
    ASSERT_TRUE(first_matching_variant_info(&info) != VAR_INDEP_EWEADN_S9);
    info.pid = 0x103D;
    wcscpy(info.manufacturer, L"PIXART");
    wcscpy(info.product, L"Gaming 2.4G");
    ASSERT_TRUE(first_matching_variant_info(&info) != VAR_INDEP_EWEADN_S9);
    info.usage_page = 0xFF00;
    info.feature_len = 64;
    info.input_len = info.output_len = 0;
    ASSERT_EQ_INT(VAR_INDEP_EWEADN_S9, first_matching_variant_info(&info));
    ASSERT_EQ_INT(1, octans_proto_skip_generic_iface(&info));
    info.interface_num = 1;
    ASSERT_TRUE(first_matching_variant_info(&info) != VAR_INDEP_EWEADN_S9);
    info.interface_num = 2;
    wcscpy(info.manufacturer, L"Other vendor");
    ASSERT_TRUE(first_matching_variant_info(&info) != VAR_INDEP_EWEADN_S9);
    ASSERT_EQ_INT(0, octans_proto_skip_generic_iface(&info));
    wcscpy(info.manufacturer, L"PIXART");
    wcscpy(info.product, L"Other mouse");
    ASSERT_TRUE(first_matching_variant_info(&info) != VAR_INDEP_EWEADN_S9);
    info.vid = 0x089D;
    info.pid = 0x062F;
    info.usage_page = 0xFF01;
    info.usage = 0x0010;
    info.input_len = 33;
    info.output_len = 33;
    ASSERT_EQ_INT(VAR_EWEADN_0X30, first_matching_variant_info(&info));
}

static void test_razer_kitty_v3(void) {
    uint8_t req[64];
    const uint8_t wireless_request[64] = {
        0x02u, 0u, 0x60u, 0u, 0u, 0u, 0x04u, 0u, 0u, 0x80u, 0x21u, [62] = 0xC7u
    };
    const uint8_t wired_request[64] = {
        0x02u, 0u, 0x60u, 0u, 0u, 0u, 0x04u, 0u, 0u, 0u, 0x2Au, [62] = 0x4Cu
    };
    octans_proto_build_razer_kitty_v3(0x21u, 1, 0x60u, req);
    ASSERT_EQ_INT(0, memcmp(wireless_request, req, sizeof(req)));
    octans_proto_build_razer_kitty_v3(0x2Au, 0, 0x60u, req);
    ASSERT_EQ_INT(0, memcmp(wired_request, req, sizeof(req)));

    uint8_t response[64] = {
        0x02u, 0x02u, 0x60u, 0u, 0u, 0u, 0x04u, 0u, 0u, 0x80u, 0x21u, 0x01u, 0x01u, 65u
    };
    uint8_t value = 0u;
    ASSERT_EQ_INT(1, octans_proto_parse_razer_kitty_v3(response, sizeof(response), 0x21u, 0x60u, &value));
    ASSERT_EQ_INT(65, value);
    ASSERT_EQ_INT(0, octans_proto_parse_razer_kitty_v3(response, sizeof(response), 0x2Au, 0x60u, &value));
    response[13] = 0xFFu;
    ASSERT_EQ_INT(0, octans_proto_parse_razer_kitty_v3(response, sizeof(response), 0x21u, 0x60u, &value));
    response[10] = 0x2Au;
    response[13] = 1u;
    ASSERT_EQ_INT(1, octans_proto_parse_razer_kitty_v3(response, sizeof(response), 0x2Au, 0x60u, &value));
    ASSERT_EQ_INT(1, value);
    response[13] = 0u;
    ASSERT_EQ_INT(1, octans_proto_parse_razer_kitty_v3(response, sizeof(response), 0x2Au, 0x60u, &value));
    ASSERT_EQ_INT(0, value);
    response[11] = 0x02u;
    ASSERT_EQ_INT(0, octans_proto_parse_razer_kitty_v3(response, sizeof(response), 0x2Au, 0x60u, &value));
    response[11] = 0x01u;
    response[2] = 0xF0u;
    ASSERT_EQ_INT(0, octans_proto_parse_razer_kitty_v3(response, sizeof(response), 0x2Au, 0x60u, &value));
    response[2] = 0x60u;
    response[1] = 0x05u;
    ASSERT_EQ_INT(0, octans_proto_parse_razer_kitty_v3(response, sizeof(response), 0x2Au, 0x60u, &value));

    octans_hid_info_t info = {
        .vid = 0x1532u, .pid = 0x0588u, .interface_num = 5, .usage_page = 0xFF14u, .usage = 1u,
        .input_len = 64u, .output_len = 64u, .feature_len = 9u
    };
    ASSERT_EQ_INT(VAR_RAZER_KITTY_V3, first_matching_variant_info(&info));
    info.pid = 0x0587u;
    ASSERT_EQ_INT(VAR_RAZER_KITTY_V3, first_matching_variant_info(&info));
    info.interface_num = 4;
    ASSERT_TRUE(first_matching_variant_info(&info) != VAR_RAZER_KITTY_V3);
    info.interface_num = 5;
    info.usage_page = 0xFF13u;
    ASSERT_TRUE(first_matching_variant_info(&info) != VAR_RAZER_KITTY_V3);
    info.usage_page = 0xFF14u;
    info.output_len = 62u;
    ASSERT_TRUE(first_matching_variant_info(&info) != VAR_RAZER_KITTY_V3);
    info.pid = 0x057Au;
    info.usage = 0u;
    ASSERT_EQ_INT(VAR_RAZER_PA_HEADSET, first_matching_variant_info(&info));
}

static void test_cherry_mw5500(void) {
    octans_hid_info_t info = {
        .vid = 0x046Au, .pid = 0x0133u, .interface_num = 2,
        .usage_page = 0xFF10u, .usage = 1u, .input_len = 65u, .output_len = 65u, .feature_len = 9u
    };
    wcscpy(info.manufacturer, L"CHERRY");
    wcscpy(info.product, L"MW5500 Dongle");
    ASSERT_EQ_INT(VAR_INDEP_CHERRY_MW5500, first_matching_variant_info(&info));
    ASSERT_EQ_INT(1, octans_proto_skip_generic_iface(&info));
    info.feature_len = 64u;
    ASSERT_TRUE(first_matching_variant_info(&info) != VAR_INDEP_CHERRY_MW5500);
    info.feature_len = 9u;
    info.usage_page = 0xFF11u;
    ASSERT_TRUE(first_matching_variant_info(&info) != VAR_INDEP_CHERRY_MW5500);
    info.usage_page = 0xFF10u;
    wcscpy(info.product, L"Other Cherry Dongle");
    ASSERT_TRUE(first_matching_variant_info(&info) != VAR_INDEP_CHERRY_MW5500);
    ASSERT_EQ_INT(0, octans_proto_skip_generic_iface(&info));

    octans_proto_reading_t reading = {0};
    uint8_t reply[65] = {[9] = 0xC9u, [10] = 1u};
    ASSERT_TRUE(octans_proto_parse_cherry_mw5500(reply, sizeof(reply), &reading));
    ASSERT_EQ_INT(73, reading.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_UNKNOWN, reading.power_state);
    ASSERT_EQ_INT(1, reading.link_online);
    ASSERT_EQ_INT(0, octans_proto_parse_cherry_mw5500(reply, sizeof(reply) - 1u, &reading));
    reply[0] = 0x05u;
    ASSERT_EQ_INT(0, octans_proto_parse_cherry_mw5500(reply, sizeof(reply), &reading));
    reply[0] = 0u;
    reply[10] = 0u;
    ASSERT_EQ_INT(0, octans_proto_parse_cherry_mw5500(reply, sizeof(reply), &reading));
    reply[10] = 1u;
    reply[9] = 101u;
    ASSERT_EQ_INT(0, octans_proto_parse_cherry_mw5500(reply, sizeof(reply), &reading));
    reply[9] = 0u;
    ASSERT_TRUE(octans_proto_parse_cherry_mw5500(reply, sizeof(reply), &reading));
    ASSERT_EQ_INT(0, reading.battery_percent);
}

static void test_inphic_m9_24g(void) {
    octans_hid_info_t info = {
        .vid = 0x1EA7u, .pid = 0x0064u, .usage_page = 0xFFB5u, .usage = 0x0001u,
        .input_len = 8u, .output_len = 8u, .interface_num = -1
    };
    wcscpy(info.product, L"2.4G Mouse");
    ASSERT_EQ_INT(VAR_INDEP_INPHIC_M9, first_matching_variant_info(&info));
    info.output_len = 64u;
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));
    info.output_len = 8u;
    info.feature_len = 8u;
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));
    info.feature_len = 0u;
    info.is_bluetooth = 1;
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));
    info.is_bluetooth = 0;
    info.usage = 0x0002u;
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));

    /* Captured live 0x20 status reply from the 2.4G dongle. */
    uint8_t status[8] = {0xB5, 0x20, 0x04, 0x43, 0x00, 0x00, 0x0F, 0x00};
    octans_proto_reading_t r;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_inphic_m9(status, sizeof(status), 0, &r));
    ASSERT_EQ_INT(67, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    ASSERT_EQ_INT(1, r.link_online);

    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_inphic_m9(status, sizeof(status), 1, &r));
    ASSERT_EQ_INT(OCTANS_PWR_SLEEPING, r.power_state);
    ASSERT_EQ_INT(0, r.link_online);

    status[3] = 0u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_inphic_m9(status, sizeof(status), 1, &r));
    ASSERT_EQ_INT(-1, r.battery_percent);
    status[3] = 100u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_inphic_m9(status, sizeof(status), 0, &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    status[3] = 101u;
    ASSERT_EQ_INT(0, octans_proto_parse_inphic_m9(status, sizeof(status), 0, &r));
    status[3] = 67u;
    ASSERT_EQ_INT(0, octans_proto_parse_inphic_m9(status, sizeof(status) - 1u, 0, &r));
    status[1] = 0x05u;
    ASSERT_EQ_INT(0, octans_proto_parse_inphic_m9(status, sizeof(status), 0, &r));

    /* Charge flag: address 0x58, read through register 0x58 so it lands in buf[4].
     * Captured live across a cable pull: 0x0F charging, 0xF0 on battery. */
    uint8_t charging[8] = {0xB5, 0x05, 0x58, 0x04, 0x0F, 0x00, 0x00, 0x00};
    uint8_t on_battery[8] = {0xB5, 0x05, 0x58, 0x04, 0xF0, 0x00, 0xFE, 0xF0};
    int chg = -1;
    ASSERT_EQ_INT(1, octans_proto_parse_inphic_m9_charge(charging, sizeof(charging), &chg));
    ASSERT_EQ_INT(1, chg);
    ASSERT_EQ_INT(1, octans_proto_parse_inphic_m9_charge(on_battery, sizeof(on_battery), &chg));
    ASSERT_EQ_INT(0, chg);
    ASSERT_EQ_INT(0, octans_proto_parse_inphic_m9_charge(charging, sizeof(charging) - 1u, &chg));
    charging[2] = 0x51u;
    ASSERT_EQ_INT(0, octans_proto_parse_inphic_m9_charge(charging, sizeof(charging), &chg));
    charging[2] = 0x58u;
    charging[3] = 8u;
    ASSERT_EQ_INT(0, octans_proto_parse_inphic_m9_charge(charging, sizeof(charging), &chg));
    /* Undecodable value stays undecided instead of guessing a charge state. */
    charging[3] = 4u;
    charging[4] = 0x70u;
    ASSERT_EQ_INT(0, octans_proto_parse_inphic_m9_charge(charging, sizeof(charging), &chg));
    ASSERT_EQ_INT(0, octans_proto_parse_inphic_m9_charge(NULL, 8u, &chg));
}

static void test_inphic_bykc_24g(void) {
    octans_hid_info_t info;
    memset(&info, 0, sizeof(info));
    info.vid = 0x32C2u;
    info.pid = 0x0027u;
    info.usage_page = 0xFF0Fu;
    info.usage = 0x0001u;
    info.interface_num = 2;
    info.input_len = 32u;
    info.output_len = 16u;
    info.feature_len = 0u;
    wcscpy(info.manufacturer, L"OM6239");
    wcscpy(info.product, L"2.4G Wireless Receiver");
    ASSERT_EQ_INT((int)VAR_INDEP_INPHIC_BYKC, first_matching_variant_info(&info));

    /* Sibling collections of the same dongle must never claim this row. */
    info.usage_page = 0x0001u;
    info.usage = 0x0006u;
    info.input_len = 9u;
    info.output_len = 2u;
    ASSERT_TRUE(first_matching_variant_info(&info) != (int)VAR_INDEP_INPHIC_BYKC);
    info.usage_page = 0xFF0Fu;
    info.usage = 0x0001u;
    info.input_len = 32u;
    info.output_len = 16u;
    info.feature_len = 8u;
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));
    info.feature_len = 0u;
    info.is_bluetooth = 1;
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));
    info.is_bluetooth = 0;
    info.input_len = 16u;
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));
    info.input_len = 32u;

    /* Builder: rid 0x0E + cmd 0x20, zero padding, no checksum. */
    uint8_t req[16];
    memset(req, 0xFFu, sizeof(req));
    octans_proto_build_inphic_bykc_status(req);
    ASSERT_EQ_INT(0x0E, req[0]);
    ASSERT_EQ_INT(0x20, req[1]);
    for (int i = 2; i < 16; ++i) ASSERT_EQ_INT(0, req[i]);

    /* Verified frames: buf[8]&0x7F battery, bit7 charging; buf[9] bit7 online. */
    uint8_t dis[32];
    memset(dis, 0, sizeof(dis));
    dis[0] = 0x0E; dis[1] = 0x20; dis[8] = 80; dis[9] = 0x80;
    octans_proto_reading_t r;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_inphic_bykc(dis, sizeof(dis), &r));
    ASSERT_EQ_INT(80, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    ASSERT_EQ_INT(1, r.link_online);
    ASSERT_EQ_INT(0, r.asleep);

    memset(dis, 0, sizeof(dis));
    dis[0] = 0x0E; dis[1] = 0x20; dis[8] = (uint8_t)(0x80u | 95u); dis[9] = 0x80;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_inphic_bykc(dis, sizeof(dis), &r));
    ASSERT_EQ_INT(95, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    dis[8] = (uint8_t)(0x80u | 100u);
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_inphic_bykc(dis, sizeof(dis), &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);

    /* Offline reply keeps the cached percent as sleeping, never a live charge state. */
    memset(dis, 0, sizeof(dis));
    dis[0] = 0x0E; dis[1] = 0x20; dis[8] = 100; dis[9] = 0x0C;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_inphic_bykc(dis, sizeof(dis), &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_SLEEPING, r.power_state);
    ASSERT_EQ_INT(0, r.link_online);
    ASSERT_EQ_INT(1, r.asleep);

    /* Rejections: bad percent, short frame, wrong header/cmd, null args. */
    dis[8] = 101;
    ASSERT_EQ_INT(0, octans_proto_parse_inphic_bykc(dis, sizeof(dis), &r));
    dis[8] = 80; dis[9] = 0x80;
    ASSERT_EQ_INT(0, octans_proto_parse_inphic_bykc(dis, 9u, &r));
    dis[0] = 0x0D;
    ASSERT_EQ_INT(0, octans_proto_parse_inphic_bykc(dis, sizeof(dis), &r));
    dis[0] = 0x0E; dis[1] = 0x21;
    ASSERT_EQ_INT(0, octans_proto_parse_inphic_bykc(dis, sizeof(dis), &r));
    ASSERT_EQ_INT(0, octans_proto_parse_inphic_bykc(NULL, 32u, &r));
    ASSERT_EQ_INT(0, octans_proto_parse_inphic_bykc(dis, sizeof(dis), NULL));
}

static void test_firstplayer_neo108(void) {
    octans_hid_info_t info;
    octans_proto_reading_t r;

    /* 1STPLAYER NEO108 V2 2.4G receiver: 0C45:FEF9 with the generic receiver product
       string, guarded so the shared Sonix dongle does not steal other keyboards. */
    memset(&info, 0, sizeof(info));
    info.vid = 0x0C45u;
    info.pid = 0xFEF9u;
    info.usage_page = 0xFF60u;
    info.usage = 0x0061u;
    info.interface_num = 3;
    info.input_len = 65u;
    info.output_len = 65u;
    wcscpy(info.product, L"2.4G Wireless Receiver");
    ASSERT_EQ_INT((int)VAR_INDEP_1STPLAYER_NEO108, first_matching_variant_info(&info));

    /* The same dongle may host a WEIKAV NUT75 or another 0xFF60 keyboard. */
    wcscpy(info.product, L"NUT75 2.4G");
    ASSERT_EQ_INT((int)VAR_INDEP_AULA_KBD_AA, first_matching_variant_info(&info));
    wcscpy(info.product, L"Other Keyboard");
    ASSERT_EQ_INT((int)VAR_KB_VIA_RAW, first_matching_variant_info(&info));

    /* Auxiliary 0xFF70:0x0071 collection of the same receiver must not claim NEO108. */
    wcscpy(info.product, L"2.4G Wireless Receiver");
    info.usage_page = 0xFF70u;
    info.usage = 0x0071u;
    ASSERT_TRUE(first_matching_variant_info(&info) != (int)VAR_INDEP_1STPLAYER_NEO108);
    info.usage_page = 0xFF60u;
    info.usage = 0x0061u;

    /* Real GET_DEVICE_INFO capture: payload starts at buf[9]; battery at p[17]=buf[26],
       charge status at p[18]=buf[27]. */
    uint8_t rep[65] = {0};
    rep[0] = 0x00u;
    rep[1] = 0x55u;
    rep[2] = 0x10u;
    rep[3] = 0x30u;
    rep[13] = 0x45u;
    rep[14] = 0x0Cu; /* payload vid 0x0C45 */
    rep[15] = 0xC2u;
    rep[16] = 0x80u; /* payload pid 0x80C2 (NEO108 V2) */
    rep[26] = 44u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_indep(rep, sizeof(rep), VAR_INDEP_1STPLAYER_NEO108, &r));
    ASSERT_EQ_INT(44, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);

    rep[27] = 1u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_indep(rep, sizeof(rep), VAR_INDEP_1STPLAYER_NEO108, &r));
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    rep[26] = 101u;
    ASSERT_EQ_INT(0, octans_proto_parse_indep(rep, sizeof(rep), VAR_INDEP_1STPLAYER_NEO108, &r));
    rep[26] = 44u;
    rep[2] = 0x11u;
    ASSERT_EQ_INT(0, octans_proto_parse_indep(rep, sizeof(rep), VAR_INDEP_1STPLAYER_NEO108, &r));

    /* A 0x38 request is answered with command 0x3B (lighting data), never device info. */
    rep[2] = 0x3Bu;
    rep[3] = 0x38u;
    ASSERT_EQ_INT(0, octans_proto_parse_indep(rep, sizeof(rep), VAR_INDEP_1STPLAYER_NEO108, &r));

    /* Sleep/disconnect notifications (0xFC:0x06 / 0xFC:0x04) and truncated frames are not readings. */
    rep[2] = 0xFCu;
    rep[3] = 0x06u;
    ASSERT_EQ_INT(0, octans_proto_parse_indep(rep, sizeof(rep), VAR_INDEP_1STPLAYER_NEO108, &r));
    rep[3] = 0x04u;
    ASSERT_EQ_INT(0, octans_proto_parse_indep(rep, sizeof(rep), VAR_INDEP_1STPLAYER_NEO108, &r));
    rep[2] = 0x10u;
    rep[3] = 0x30u;
    ASSERT_EQ_INT(0, octans_proto_parse_indep(rep, 20u, VAR_INDEP_1STPLAYER_NEO108, &r));

    /* chargeStatus is a boolean in the official driver (0 discharging / 1 charging);
       there is no distinct full state, so battery level alone represents full. */
}

static void test_rk_r87_pro_v2_glw(void) {
    octans_hid_info_t info;
    memset(&info, 0, sizeof(info));
    info.vid = 0x19F5u;
    info.pid = 0x8F0Bu;
    info.interface_num = 1;
    info.usage_page = 0x0001u;
    info.usage = 0x0000u;
    info.input_len = 65u;
    info.output_len = 65u;
    wcscpy(info.product, L"RK R87ProV2 2.4G");
    ASSERT_EQ_INT((int)VAR_KB_MCHOSE_GLW, first_matching_variant_info(&info));

    info.interface_num = 2;
    info.usage_page = 0xFF31u;
    info.usage = 0x0074u;
    ASSERT_EQ_INT((int)VAR_KB_MCHOSE_GLW, first_matching_variant_info(&info));

    /* Auxiliary 0xFF70:0x0071 collection must not match RK R87 Pro V2. */
    info.interface_num = 3;
    info.usage_page = 0xFF70u;
    info.usage = 0x0071u;
    ASSERT_TRUE(first_matching_variant_info(&info) != (int)VAR_KB_MCHOSE_GLW);

    ASSERT_EQ_INT(0u, octans_glw_block_offset(0u));
    ASSERT_EQ_INT(64u, octans_glw_block_offset(1u));
    ASSERT_EQ_INT(192u, octans_glw_block_offset(3u));
    ASSERT_EQ_INT(0u, octans_glw_block_offset(4u));
    ASSERT_EQ_INT(0u, octans_glw_block_offset(255u));

    uint8_t rep[65] = {0};
    rep[0] = 0x00u;
    rep[1] = 0xAAu;
    rep[2] = 0x05u;
    rep[5] = 56u;
    rep[41] = 0x80u | 68u;
    rep[4] = octans_crc_sum_range(rep + 1, 4u, 7u + 56u);
    octans_proto_reading_t r;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_mchose_glw(rep, sizeof(rep), 0u, &r));
    ASSERT_EQ_INT(68, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    ASSERT_EQ_INT(0, octans_proto_parse_mchose_glw(rep, sizeof(rep), 64u, &r));
}

static void test_razer_dual_link(void) {
    octans_hid_info_t h = {0};
    h.vid = 0x1532; h.pid = 0x00D7; h.usage_page = 1; h.usage = 2;
    h.feature_len = 91; h.is_system_exclusive = 1;
    ASSERT_TRUE(octans_razer_dual_receiver(&h));
    ASSERT_EQ_INT(VAR_RAZER90_MOUSE, first_matching_variant_info(&h));
    h.pid = 0x00B7;
    ASSERT_TRUE(!octans_razer_dual_receiver(&h));
    h.pid = 0x00AB;
    ASSERT_TRUE(octans_razer_dual_receiver(&h));
    h.interface_num = 1;
    ASSERT_TRUE(!octans_razer_dual_receiver(&h));
    h.interface_num = 2; h.pid = 0x0290;
    ASSERT_TRUE(octans_razer_dual_receiver(&h));
    h.feature_len = 0;
    ASSERT_TRUE(!octans_razer_dual_receiver(&h));
    h.feature_len = 91; h.is_bluetooth = 1;
    ASSERT_TRUE(!octans_razer_dual_receiver(&h));

    uint8_t rep[91] = {0, 2, 7, 0, 0, 0, 80, 0, 0xBF, 2, 1, 0, 0xAB, 1, 2, 0x90};
    ASSERT_EQ_INT(0x0290, octans_razer_peer_pid(0x00AB, rep, 91, 7));
    ASSERT_EQ_INT(0, octans_razer_peer_pid(0x00AB, rep, 91, 8));
    ASSERT_EQ_INT(0, octans_razer_peer_pid(0x00AB, rep, 14, 7));
    ASSERT_EQ_INT(0, octans_razer_peer_pid(0x00D7, rep, 91, 7));
    rep[2] = 0x87;
    ASSERT_EQ_INT(0x00AB, octans_razer_peer_pid(0x0290, rep, 91, 0x87));
    rep[2] = 7; rep[15] = 0x96;
    ASSERT_EQ_INT(0x0296, octans_razer_peer_pid(0x00AB, rep, 91, 7));
    rep[13] = 0;
    ASSERT_EQ_INT(0, octans_razer_peer_pid(0x00AB, rep, 91, 7));
    rep[13] = 1; rep[9] = 1;
    ASSERT_EQ_INT(0, octans_razer_peer_pid(0x00AB, rep, 91, 7));
    rep[9] = 2; rep[1] = 1;
    ASSERT_EQ_INT(0, octans_razer_peer_pid(0x00AB, rep, 91, 7));
    rep[1] = 2; rep[15] = 0x99;
    ASSERT_EQ_INT(0, octans_razer_peer_pid(0x00AB, rep, 91, 7));
}

static void test_razer_sleep_debounce(void) {
    octans_merge_state_t m;
    octans_merge_init(&m);
    octans_device_view_t views[OCTANS_MAX_DEVICES];

    octans_proto_reading_t active;
    octans_reading_init(&active);
    active.valid = 1;
    active.vid = 0x1532u;
    active.pid = 0x00D7u;
    active.kind = OCTANS_DEV_MOUSE;
    active.conn = OCTANS_CONN_DONGLE_24G;
    active.power_state = OCTANS_PWR_DISCHARGING;
    active.battery_percent = 74;
    wcscpy(active.brand, L"Razer");
    wcscpy(active.name, L"Razer Basilisk V3 Pro 35K");
    strcpy(active.stable_id, "1532:vid_1532&pid_00d7@0001");

    octans_merge_apply(&m, &active, 1u, 100000ULL);
    ASSERT_EQ_INT(1, (int)octans_merge_export(&m, views, OCTANS_MAX_DEVICES));
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, views[0].power_state);
    ASSERT_EQ_INT(74, views[0].battery_percent);

    /* Single transient 0x04 asleep tick at +15s must keep active discharging state. */
    octans_proto_reading_t asleep = active;
    asleep.valid = 0;
    asleep.asleep = 1;
    asleep.battery_percent = -1;
    asleep.power_state = OCTANS_PWR_SLEEPING;
    octans_merge_apply(&m, &asleep, 1u, 115000ULL);
    ASSERT_EQ_INT(1, (int)octans_merge_export(&m, views, OCTANS_MAX_DEVICES));
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, views[0].power_state);
    ASSERT_EQ_INT(74, views[0].battery_percent);

    /* Single missed poll at +30s also stays active within the 45s Razer grace window. */
    octans_merge_apply(&m, NULL, 0u, 130000ULL);
    ASSERT_EQ_INT(1, (int)octans_merge_export(&m, views, OCTANS_MAX_DEVICES));
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, views[0].power_state);

    /* Sustained asleep / missing past 45s transitions cleanly to SLEEPING. */
    octans_merge_apply(&m, &asleep, 1u, 146000ULL);
    ASSERT_EQ_INT(1, (int)octans_merge_export(&m, views, OCTANS_MAX_DEVICES));
    ASSERT_EQ_INT(OCTANS_PWR_SLEEPING, views[0].power_state);

    /* #107: long polling must not treat one timeout as a confirmed sleep. */
    octans_merge_apply(&m, &active, 1u, 150000ULL);
    octans_merge_apply(&m, NULL, 0u, 210000ULL);
    ASSERT_EQ_INT(1, octans_merge_export(&m, views, OCTANS_MAX_DEVICES));
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, views[0].power_state);
    octans_merge_apply(&m, &asleep, 1u, 270000ULL);
    ASSERT_EQ_INT(1, octans_merge_export(&m, views, OCTANS_MAX_DEVICES));
    ASSERT_EQ_INT(OCTANS_PWR_SLEEPING, views[0].power_state);

    /* Explicit offline transitions immediately even within 45s. */
    octans_merge_apply(&m, &active, 1u, 160000ULL);
    octans_proto_reading_t offline = active;
    offline.valid = 0;
    offline.offline = 1;
    offline.battery_percent = -1;
    offline.power_state = OCTANS_PWR_OFFLINE;
    octans_merge_apply(&m, &offline, 1u, 175000ULL);
    ASSERT_EQ_INT(1, (int)octans_merge_export(&m, views, OCTANS_MAX_DEVICES));
    ASSERT_EQ_INT(OCTANS_PWR_OFFLINE, views[0].power_state);

    /* #107: two inconclusive polls at 30s, then a fresh reading or a third miss.
     * Never advance the timestamp on a miss or hide an explicit disconnect. */
    active.battery_percent = 48;
    octans_merge_apply(&m, &active, 1u, 300000ULL);
    octans_merge_apply(&m, &asleep, 1u, 330000ULL);
    octans_merge_apply(&m, NULL, 0u, 361000ULL);
    ASSERT_EQ_INT(1, octans_merge_export(&m, views, OCTANS_MAX_DEVICES));
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, views[0].power_state);
    ASSERT_EQ_INT(48, views[0].battery_percent);
    ASSERT_TRUE(views[0].updated_ms == 300000ULL);
    active.battery_percent = 47;
    octans_merge_apply(&m, &active, 1u, 390000ULL);
    octans_merge_apply(&m, NULL, 0u, 420000ULL);
    octans_merge_apply(&m, &asleep, 1u, 450000ULL);
    ASSERT_EQ_INT(1, octans_merge_export(&m, views, OCTANS_MAX_DEVICES));
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, views[0].power_state);
    ASSERT_EQ_INT(47, views[0].battery_percent);
    octans_merge_apply(&m, NULL, 0u, 480000ULL);
    ASSERT_EQ_INT(1, octans_merge_export(&m, views, OCTANS_MAX_DEVICES));
    ASSERT_EQ_INT(OCTANS_PWR_SLEEPING, views[0].power_state);
    octans_merge_apply(&m, &active, 1u, 510000ULL);
    octans_merge_apply(&m, &asleep, 1u, 540000ULL);
    octans_merge_apply(&m, &offline, 1u, 570000ULL);
    ASSERT_EQ_INT(1, octans_merge_export(&m, views, OCTANS_MAX_DEVICES));
    ASSERT_EQ_INT(OCTANS_PWR_OFFLINE, views[0].power_state);

    /* Other receivers retain the existing 45s limit. */
    octans_merge_init(&m);
    active.pid = 0x00ABu;
    octans_merge_apply(&m, &active, 1u, 600000ULL);
    octans_merge_apply(&m, NULL, 0u, 630000ULL);
    octans_merge_apply(&m, NULL, 0u, 660000ULL);
    ASSERT_EQ_INT(1, octans_merge_export(&m, views, OCTANS_MAX_DEVICES));
    ASSERT_EQ_INT(OCTANS_PWR_SLEEPING, views[0].power_state);
}

static void test_duplicate_same_model_dongles_merge(void) {
    octans_merge_state_t m;
    octans_merge_init(&m);
    octans_device_view_t views[OCTANS_MAX_DEVICES];

    octans_proto_reading_t pads[2];
    octans_reading_init(&pads[0]);
    pads[0].valid = 1;
    pads[0].vid = 0x20BCu;
    pads[0].pid = 0x515Cu;
    pads[0].kind = OCTANS_DEV_GAMEPAD;
    pads[0].conn = OCTANS_CONN_DONGLE_24G;
    pads[0].power_state = OCTANS_PWR_DISCHARGING;
    pads[0].battery_percent = 80;
    wcscpy(pads[0].brand, L"Beitong");
    wcscpy(pads[0].name, L"Beitong KP40D");
    strcpy(pads[0].stable_id, "20bc:vid_20bc&pid_515c@11111111");

    pads[1] = pads[0];
    pads[1].battery_percent = 45;
    strcpy(pads[1].stable_id, "20bc:vid_20bc&pid_515c@22222222");

    octans_merge_apply(&m, pads, 2u, 1000ULL);
    ASSERT_EQ_INT(2, (int)octans_merge_export(&m, views, OCTANS_MAX_DEVICES));
    ASSERT_TRUE(strcmp(views[0].id, views[1].id) != 0);

    /* Assign independent aliases and reverse enumeration order on the next tick. */
    ASSERT_EQ_INT(0, octans_merge_set_alias(&m, "dev:20bc:beitongkp40d", L"Gamepad P1"));
    ASSERT_EQ_INT(0, octans_merge_set_alias(&m, "20bc:vid_20bc&pid_515c@22222222", L"Gamepad P2"));

    octans_proto_reading_t rev[2] = { pads[1], pads[0] };
    rev[0].battery_percent = 40;
    rev[1].battery_percent = 78;
    octans_merge_apply(&m, rev, 2u, 16000ULL);
    ASSERT_EQ_INT(2, (int)octans_merge_export(&m, views, OCTANS_MAX_DEVICES));
    int saw_p1 = 0, saw_p2 = 0;
    for (int i = 0; i < 2; ++i) {
        if (wcscmp(views[i].name, L"Gamepad P1") == 0) {
            ASSERT_EQ_INT(78, views[i].battery_percent);
            saw_p1 = 1;
        } else if (wcscmp(views[i].name, L"Gamepad P2") == 0) {
            ASSERT_EQ_INT(40, views[i].battery_percent);
            saw_p2 = 1;
        }
    }
    ASSERT_EQ_INT(1, saw_p1);
    ASSERT_EQ_INT(1, saw_p2);

    /* Single device with 2.4G + Wired (different bus) must still merge into 1 card preferring 2.4G. */
    octans_merge_state_t dm;
    octans_merge_init(&dm);
    octans_proto_reading_t dual[2];
    octans_reading_init(&dual[0]);
    dual[0].valid = 1;
    dual[0].vid = 0x3837u;
    dual[0].pid = 0x1018u;
    dual[0].kind = OCTANS_DEV_MOUSE;
    dual[0].conn = OCTANS_CONN_DONGLE_24G;
    dual[0].power_state = OCTANS_PWR_DISCHARGING;
    dual[0].battery_percent = 65;
    wcscpy(dual[0].brand, L"MCHOSE");
    wcscpy(dual[0].name, L"MCHOSE A7");
    strcpy(dual[0].stable_id, "3837:vid_3837&pid_1018@aaaa1111");

    dual[1] = dual[0];
    dual[1].pid = 0x2018u;
    dual[1].conn = OCTANS_CONN_WIRED;
    dual[1].power_state = OCTANS_PWR_CHARGING;
    strcpy(dual[1].stable_id, "3837:vid_3837&pid_2018@bbbb2222");

    octans_merge_apply(&dm, dual, 2u, 2000ULL);
    ASSERT_EQ_INT(1, (int)octans_merge_export(&dm, views, OCTANS_MAX_DEVICES));
    ASSERT_EQ_INT(OCTANS_CONN_DONGLE_24G, views[0].conn);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, views[0].power_state);
    ASSERT_EQ_INT(65, views[0].battery_percent);
}

/* AULA G9 2.4G headset (C-Media receiver 38A6:0030), Xuanpai/Mpanda M6 (5253:1140),
 * GameSir Tarantula Pro (3537:103E, CN name 九尾狐) and the AULA HERO 68 XS receiver. */
static void test_aula_g9_metapanda_m6_tarantula(void) {
    octans_proto_reading_t r;

    /* 1. AULA G9: only the MI_03 FFAB:0000 vendor collection pushes the 1 Hz status frame. */
    octans_hid_info_t g9_info = {
        .vid = 0x38A6u, .pid = 0x0030u, .usage_page = 0xFFABu, .usage = 0x0000u,
        .input_len = 64u, .output_len = 64u, .feature_len = 0u, .interface_num = 3
    };
    wcscpy(g9_info.product, L"AULA G9");
    ASSERT_EQ_INT((int)VAR_INDEP_AULA_G9, first_matching_variant_info(&g9_info));
    /* The 32B FF02:0010 sibling collection (Report ID 0xFD) carries no status push. */
    g9_info.usage_page = 0xFF02u;
    ASSERT_EQ_INT(-1, first_matching_variant_info(&g9_info));
    g9_info.usage_page = 0xFFABu;
    g9_info.interface_num = 2;
    ASSERT_EQ_INT(-1, first_matching_variant_info(&g9_info));
    g9_info.interface_num = 3;
    g9_info.pid = 0x0021u; /* wired mode: not verified yet, must stay unmatched */
    ASSERT_EQ_INT(-1, first_matching_variant_info(&g9_info));
    g9_info.pid = 0x0030u;

    /* Captured live push while AULA Hub reported level 40 / discharging. */
    uint8_t g9[64] = {0xAB, 0x47, 0x4D, 0x86, 0x04, 0x01, 0x28, 0x01, 0x02};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_aula_g9(g9, sizeof(g9), &r));
    ASSERT_EQ_INT(40, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    ASSERT_EQ_INT(1, r.valid);

    g9[8] = 0x01u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_aula_g9(g9, 9u, &r));
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    g9[8] = 0x03u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_aula_g9(g9, 9u, &r));
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);
    g9[8] = 0x02u;

    /* Report ID stripped by the read path (0x00 prefix kept by some descriptors). */
    uint8_t g9_zero[10] = {0x00, 0xAB, 0x47, 0x4D, 0x86, 0x04, 0x01, 0x28, 0x01, 0x02};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_aula_g9(g9_zero, sizeof(g9_zero), &r));
    ASSERT_EQ_INT(40, r.battery_percent);

    /* Rejections: wrong "GM" signature, invalid status byte, out-of-range level, short frame, non-FFAB usage/length. */
    g9[2] = 0x41u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_aula_g9(g9, 9u, &r));
    g9[2] = 0x4Du;
    static const uint8_t bad_g9_st[] = {0x00u, 0x04u, 0xFFu};
    for (size_t i = 0; i < sizeof(bad_g9_st); ++i) {
        g9[8] = bad_g9_st[i];
        octans_reading_init(&r);
        ASSERT_EQ_INT(0, octans_proto_parse_aula_g9(g9, 9u, &r));
    }
    g9[8] = 0x02u;
    g9[6] = 101u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_aula_g9(g9, 9u, &r));
    g9[6] = 0x28u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_aula_g9(g9, 8u, &r));
    g9_info.usage = 0x0001u;
    ASSERT_EQ_INT(-1, first_matching_variant_info(&g9_info));
    g9_info.usage = 0x0000u;
    g9_info.input_len = 32u;
    ASSERT_EQ_INT(-1, first_matching_variant_info(&g9_info));

    /* 2. Xuanpai/Mpanda M6 8K on the Realtek receiver: exact row matches, wildcard fallback blocked,
     * and the first VAR_INDEP_MCHOSE_M7 row in g_protocols keeps brand "MCHOSE" for auto rules. */
    octans_hid_info_t m6 = {
        .vid = 0x5253u, .pid = 0x1140u, .usage_page = 0xFF01u, .usage = 0x0001u,
        .input_len = 65u, .output_len = 65u, .feature_len = 65u, .interface_num = 2
    };
    wcscpy(m6.product, L"MpandaMouse M6 8K");
    const proto_entry_t *m6_hit = NULL;
    for (int pass = 0; pass < 2 && !m6_hit; ++pass) {
        for (size_t k = 0; k < g_protocols_count; ++k) {
            int is_wild = (octans_dec16(g_protocols[k].pid, 2u) == 0xFFFFu);
            if (is_wild != pass) continue;
            if (octans_proto_matches_iface(&g_protocols[k], &m6)) {
                m6_hit = &g_protocols[k];
                break;
            }
        }
    }
    ASSERT_TRUE(m6_hit != NULL);
    ASSERT_EQ_INT(0x1140u, (int)octans_dec16(m6_hit->pid, 2u));
    ASSERT_EQ_INT((int)VAR_INDEP_MCHOSE_M7, (int)m6_hit->variant);
    ASSERT_EQ_INT(1, octans_proto_skip_generic(0x5253u, 0x1140u));
    ASSERT_EQ_INT(1, octans_proto_skip_generic_iface(&m6));
    const proto_entry_t *m7_first = NULL;
    for (size_t k = 0; k < g_protocols_count; ++k) {
        if (g_protocols[k].variant == VAR_INDEP_MCHOSE_M7) {
            m7_first = &g_protocols[k];
            break;
        }
    }
    ASSERT_TRUE(m7_first != NULL);
    ASSERT_EQ_INT(0, strcmp(m7_first->brand, "MCHOSE"));

    /* 3. GameSir Tarantula Pro / Super Nova keeps the SN 32B exchange + table fallback for dongle label. */
    octans_hid_info_t gs = {
        .vid = 0x3537u, .pid = 0x103Eu, .usage_page = 0xFFA0u, .usage = 0x0001u,
        .input_len = 64u, .output_len = 32u, .feature_len = 0u, .interface_num = 1
    };
    wcscpy(gs.product, L"GameSir-Dongle");
    const proto_entry_t *gs_row = NULL;
    for (size_t k = 0; k < g_protocols_count; ++k) {
        if (octans_dec16(g_protocols[k].vid, 1u) == 0x3537u &&
            octans_dec16(g_protocols[k].pid, 2u) == 0x103Eu &&
            octans_proto_matches_iface(&g_protocols[k], &gs)) {
            gs_row = &g_protocols[k];
            break;
        }
    }
    ASSERT_TRUE(gs_row != NULL);
    ASSERT_EQ_INT((int)VAR_INDEP_GAMESIR_SN, (int)gs_row->variant);
    octans_proto_init_reading_from_entry(gs_row, &gs, &r);
    ASSERT_EQ_INT(0, wcscmp(r.name, L"GameSir Tarantula Pro / Super Nova"));
    wcscpy(gs.product, L"Super Nova");
    octans_proto_init_reading_from_entry(gs_row, &gs, &r);
    ASSERT_EQ_INT(0, wcscmp(r.name, L"Super Nova"));

    /* 4. AULA HERO 68 XS / Air 8K keeps 20B Wireless8K on 372E:106C + table fallback for dongle label. */
    octans_hid_info_t kb = {
        .vid = 0x372Eu, .pid = 0x106Cu, .usage_page = 0xFF60u, .usage = 0x0061u,
        .input_len = 20u, .output_len = 20u, .feature_len = 0u, .interface_num = 2
    };
    wcscpy(kb.product, L"8K Wireless Receiver");
    const proto_entry_t *kb_row = NULL;
    for (size_t k = 0; k < g_protocols_count; ++k) {
        if (octans_dec16(g_protocols[k].vid, 1u) == 0x372Eu &&
            octans_dec16(g_protocols[k].pid, 2u) == 0x106Cu &&
            octans_proto_matches_iface(&g_protocols[k], &kb)) {
            kb_row = &g_protocols[k];
            break;
        }
    }
    ASSERT_TRUE(kb_row != NULL);
    ASSERT_EQ_INT((int)VAR_KB_BYTECH_W8K, (int)kb_row->variant);
    octans_proto_init_reading_from_entry(kb_row, &kb, &r);
    ASSERT_EQ_INT(0, wcscmp(r.name, L"AULA HERO 68 XS / Air 8K"));
    wcscpy(kb.product, L"HERO 68 XS");
    octans_proto_init_reading_from_entry(kb_row, &kb, &r);
    ASSERT_EQ_INT(0, wcscmp(r.name, L"HERO 68 XS"));
    octans_proto_init_reading_from_entry(m6_hit, &m6, &r);
    ASSERT_EQ_INT(0, wcscmp(r.name, L"Metapanda M6 8K"));

    /* Verify combined shared rows and forced names on dedicated adapted rows. */
    struct {
        const char *brand;
        const char *name;
        uint16_t vid;
        uint16_t pid;
        int expect_force_name;
    } expect_rows[] = {
        {"AULA", "AULA HERO 68 XS / Air 8K", 0x372Eu, 0x106Cu, 0},
        {"Metapanda", "Metapanda M6 8K", 0x5253u, 0x1140u, 1},
        {"GameSir", "GameSir Tarantula Pro / Super Nova", 0x3537u, 0x103Eu, 0},
        {"AULA", "AULA G9 Wireless Headset", 0x38A6u, 0x0030u, 1},
    };
    for (size_t i = 0; i < sizeof(expect_rows) / sizeof(expect_rows[0]); ++i) {
        int seen = 0;
        for (size_t k = 0; k < g_protocols_count; ++k) {
            const proto_entry_t *e = &g_protocols[k];
            if (octans_dec16(e->vid, 1u) != expect_rows[i].vid ||
                octans_dec16(e->pid, 2u) != expect_rows[i].pid) continue;
            if (strcmp(e->name, expect_rows[i].name) != 0) continue;
            seen = 1;
            ASSERT_TRUE(strcmp(e->brand, expect_rows[i].brand) == 0);
            if (expect_rows[i].expect_force_name) {
                ASSERT_TRUE((e->flags & PROTO_F_FORCE_NAME) != 0u);
            }
            break;
        }
        ASSERT_EQ_INT(1, seen);
    }
}

static void test_v200_issues_batch(void) {
    /* #52 Crociris X7 (36F9:AA20): table match, Sample 1 transient Link=0 & Sample 2 online frames, auto rule parse */
    octans_hid_info_t x7 = {0};
    x7.vid = 0x36F9u;
    x7.pid = 0xAA20u;
    x7.usage_page = 0xFF0Au;
    x7.usage = 0x0001u;
    x7.interface_num = 2;
    x7.input_len = 64u;
    x7.output_len = 64u;
    ASSERT_EQ_INT((int)VAR_INDEP_CROCIRIS_X7, first_matching_variant_info(&x7));

    octans_proto_reading_t r;
    const uint8_t x7_s1[9] = {0x55u, 0x12u, 0x05u, 0x00u, 0x00u, 0u, 0x00u, 0x01u, 0x00u};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_crociris_x7(x7_s1, sizeof(x7_s1), &r));
    ASSERT_EQ_INT(1, r.offline);
    ASSERT_EQ_INT(0, r.valid);
    ASSERT_EQ_INT(OCTANS_PWR_OFFLINE, r.power_state);

    const uint8_t x7_s2[13] = {0x55u, 0x12u, 0x05u, 0x00u, 0x00u, 95u, 0x00u, 0x01u, 0x01u, 0x00u, 0x00u, 0x00u, 0x30u};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_crociris_x7(x7_s2, sizeof(x7_s2), &r));
    ASSERT_EQ_INT(1, r.valid);
    ASSERT_EQ_INT(0, r.offline);
    ASSERT_EQ_INT(95, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);

    octans_user_rule_t x7_rule[2];
    const wchar_t *x7_ini =
        L"[Auto_36F9_AA20]\r\n"
        L"auto=1\r\n"
        L"vid=36F9\r\n"
        L"pid=AA20\r\n"
        L"proto=darmoshark_nordic\r\n";
    ASSERT_EQ_INT(1, (int)octans_user_rules_parse_text(x7_ini, x7_rule, 2u));
    ASSERT_EQ_INT(1, x7_rule[0].is_auto);
    ASSERT_EQ_INT((int)VAR_INDEP_DARMOSHARK_NORDIC, (int)x7_rule[0].template_variant);
    proto_entry_t darmo_rule_entry = {0};
    darmo_rule_entry.vid = OCTANS_ENC16(0x36F9u, 1u);
    darmo_rule_entry.pid = OCTANS_ENC16(0xAA20u, 2u);
    darmo_rule_entry.usage_page = OCTANS_ENC16(0xFF0Au, 3u);
    darmo_rule_entry.usage = OCTANS_ENC16(0x0001u, 4u);
    darmo_rule_entry.family = FAM_INDEP;
    darmo_rule_entry.variant = VAR_INDEP_DARMOSHARK_NORDIC;
    darmo_rule_entry.tx = TX_OUTPUT_INTR;
    ASSERT_EQ_INT(0, octans_proto_query_iface(&darmo_rule_entry, &x7, 0u, 0, &r));

    /* #106 HECATE G5 Max (35BB:A00B): ED 01 LED init wake builder, collection filter, cold-start one-shot, D0 reply */
    uint8_t led_req[64];
    memset(led_req, 0xAA, sizeof(led_req));
    octans_proto_build_hecate_led_init(led_req);
    ASSERT_EQ_INT(0xED, led_req[0]);
    ASSERT_EQ_INT(0x01, led_req[1]);
    for (size_t i = 2u; i < sizeof(led_req); ++i) {
        ASSERT_EQ_INT(0, led_req[i]);
    }

    const uint8_t g5_dis[7] = {0xD0u, 0x35u, 0xBBu, 0x02u, 0x00u, 0x01u, 93u};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_hecate_g5_max(g5_dis, sizeof(g5_dis), &r));
    ASSERT_EQ_INT(93, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);

    const uint8_t g5_chg[7] = {0xD0u, 0x35u, 0xBBu, 0x02u, 0x00u, 0x01u, (uint8_t)(0x80u | 93u)};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_hecate_g5_max(g5_chg, sizeof(g5_chg), &r));
    ASSERT_EQ_INT(93, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    const uint8_t g5_off[7] = {0xD0u, 0x35u, 0xBBu, 0x02u, 0x00u, 0x00u, 0u};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_hecate_g5_max(g5_off, sizeof(g5_off), &r));
    ASSERT_EQ_INT(1, r.offline);

    /* G5 Max LED collection filtering & cold-start one-shot wake state machine */
    octans_proto_hecate_g5_max_wake_reset();
    octans_hid_info_t g5_status = {
        .vid = 0x35BBu, .pid = 0xA00Bu, .usage_page = 0xFF02u, .usage = 0x0002u,
        .interface_num = 3, .input_len = 64u, .output_len = 64u
    };
    strcpy(g5_status.group_key, "grp_g5");
    wcscpy(g5_status.path, L"\\\\?\\hid#vid_35bb&pid_a00b&mi_03&col03#8&11112222&0&0002#{4d1e55b2-f16f-11cf-88cb-001111000030}");

    octans_hid_info_t g5_led = g5_status;
    wcscpy(g5_led.path, L"\\\\?\\hid#vid_35bb&pid_a00b&mi_03&col04#8&11112222&0&0003#{4d1e55b2-f16f-11cf-88cb-001111000030}");
    ASSERT_EQ_INT(1, octans_proto_hecate_g5_max_is_led_iface(&g5_status, &g5_led));

    octans_hid_info_t g5_bad = g5_led;
    wcscpy(g5_bad.path, L"\\\\?\\hid#vid_35bb&pid_a00b&mi_03&col02#8&11112222&0&0001#{4d1e55b2-f16f-11cf-88cb-001111000030}");
    ASSERT_EQ_INT(0, octans_proto_hecate_g5_max_is_led_iface(&g5_status, &g5_bad));
    g5_bad = g5_led; g5_bad.output_len = 129u;
    ASSERT_EQ_INT(0, octans_proto_hecate_g5_max_is_led_iface(&g5_status, &g5_bad));
    g5_bad = g5_led; g5_bad.is_system_exclusive = 1;
    ASSERT_EQ_INT(0, octans_proto_hecate_g5_max_is_led_iface(&g5_status, &g5_bad));

    octans_hid_info_t g5_other = g5_led;
    wcscpy(g5_other.path, L"\\\\?\\hid#vid_35bb&pid_a00b&mi_03&col04#8&33334444&0&0003#{4d1e55b2-f16f-11cf-88cb-001111000030}");
    ASSERT_EQ_INT(0, octans_proto_hecate_g5_max_is_led_iface(&g5_status, &g5_other));

    octans_hid_info_t g5_snap_1[2] = { g5_status, g5_led };
    octans_hid_info_t g5_snap_2[3] = { g5_status, g5_led, g5_other };
    octans_hid_info_t g5_snap_other_only[1] = { g5_other };
    ASSERT_EQ_INT(1, octans_proto_hecate_g5_max_wake_should_send(&g5_status, g5_snap_1, 2u));
    octans_proto_hecate_g5_max_wake_mark_sent(&g5_status);
    ASSERT_EQ_INT(0, octans_proto_hecate_g5_max_wake_should_send(&g5_status, g5_snap_1, 2u));
    ASSERT_EQ_INT(1, octans_proto_hecate_g5_max_wake_should_send(&g5_other, g5_snap_2, 3u));
    octans_proto_hecate_g5_max_wake_mark_sent(&g5_other);
    octans_proto_hecate_g5_max_wake_sync(g5_snap_other_only, 1u);
    ASSERT_EQ_INT(0, octans_proto_hecate_g5_max_wake_should_send(&g5_other, g5_snap_2, 3u));
    ASSERT_EQ_INT(1, octans_proto_hecate_g5_max_wake_should_send(&g5_status, g5_snap_2, 3u));
    octans_proto_hecate_g5_max_wake_reset();
}

/* Mirror the engine's two-pass scan: exact-PID rows are always tried before wildcards. */
static const proto_entry_t *first_matching_entry_two_pass(const octans_hid_info_t *info) {
    for (int pass = 0; pass < 2; ++pass) {
        for (size_t i = 0; i < g_protocols_count; ++i) {
            int is_wild = (octans_dec16(g_protocols[i].pid, 2u) == 0xFFFFu);
            if (is_wild != pass) continue;
            if (octans_proto_matches_iface(&g_protocols[i], info)) return &g_protocols[i];
        }
    }
    return NULL;
}

static int first_matching_variant_two_pass(const octans_hid_info_t *info) {
    const proto_entry_t *entry = first_matching_entry_two_pass(info);
    return entry ? (int)entry->variant : -1;
}

static void test_ilovbee_b75pro(void) {
    octans_hid_info_t info = {.vid=0x3151u, .pid=0x504Eu, .interface_num=2,
        .usage_page=0xFFFFu, .usage=2u, .feature_len=65u};
    wcscpy(info.product, L"2.4G Wireless Keyboard");
    const proto_entry_t *entry = first_matching_entry_two_pass(&info);
    ASSERT_TRUE(entry != NULL);
    if (!entry) return;
    ASSERT_EQ_INT(VAR_KB_RONGYUAN_F7, entry->variant);
    ASSERT_EQ_INT(0x504E, octans_dec16(entry->pid, 2u));
    ASSERT_TRUE(octans_proto_skip_generic_iface(&info));
    octans_proto_reading_t r;
    octans_proto_init_reading_from_entry(entry, &info, &r);
    ASSERT_TRUE(wcsstr(r.name, L"B75pro") != NULL);
    ASSERT_EQ_INT(OCTANS_DEV_KEYBOARD, r.kind);
    ASSERT_EQ_INT(OCTANS_CONN_DONGLE_24G, r.conn);
    /* #199: the newer capture reports 85/86 while awake and retains
     * 85/87 when asleep. A cached increase is not a charging flag. */
    for (int i = 0; i < 4; ++i) {
        uint8_t captured[65] = {0,0,85,0,0,1,1,1,0,0,1};
        captured[2] = (uint8_t)(i < 2 ? 85 : i + 84);
        captured[4] = (uint8_t)(i & 1);
        octans_proto_init_reading_from_entry(entry, &info, &r);
        ASSERT_TRUE(octans_proto_parse_rongyuan_f7(captured, sizeof(captured), &r));
        ASSERT_EQ_INT((i & 1) ? OCTANS_PWR_SLEEPING : OCTANS_PWR_DISCHARGING, r.power_state);
        ASSERT_EQ_INT((i & 1) ? -1 : captured[2], r.battery_percent);
    }
    /* #199: power_off at 22328 ms changes only byte 4. */
    uint8_t status[65] = {0,0,100,0,0,1,1,1,0,0,1};
    ASSERT_TRUE(octans_proto_parse_rongyuan_f7(status, sizeof(status), &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    octans_proto_init_reading_from_entry(entry, &info, &r);
    status[4] = 1;
    ASSERT_TRUE(octans_proto_parse_rongyuan_f7(status, sizeof(status), &r));
    ASSERT_EQ_INT(OCTANS_PWR_SLEEPING, r.power_state);
    ASSERT_TRUE(r.asleep && !r.valid);
    octans_proto_init_reading_from_entry(entry, &info, &r);
    status[4] = 0;
    status[2] = 101;
    ASSERT_EQ_INT(0, octans_proto_parse_rongyuan_f7(status, sizeof(status), &r));
    status[2] = 67;
    ASSERT_EQ_INT(0, octans_proto_parse_rongyuan_f7(status, 64, &r));
    status[10] = 0;
    ASSERT_EQ_INT(0, octans_proto_parse_rongyuan_f7(status, sizeof(status), &r));
    memset(status, 0, sizeof(status));
    ASSERT_EQ_INT(0, octans_proto_parse_rongyuan_f7(status, sizeof(status), &r));
    info.is_bluetooth = 1;
    ASSERT_EQ_INT(-1, first_matching_variant_two_pass(&info));
    info.is_bluetooth = 0;
    info.feature_len = 64;
    ASSERT_EQ_INT(-1, first_matching_variant_two_pass(&info));
    info.interface_num = 1; info.usage = 1; info.input_len = 32; info.feature_len = 0;
    ASSERT_EQ_INT(0, octans_proto_query_iface_ex(entry, &info, NULL, 0u, 0u, 0, &r));
    ASSERT_EQ_INT(-1, first_matching_variant_two_pass(&info));
}

static void test_rose_first_angel(void) {
    octans_hid_info_t info = {0};
    info.vid = 0x38FFu; info.pid = 1;
    info.usage_page = 0xFF66u; info.usage = 1;
    info.interface_num = 3; info.input_len = info.output_len = 64;
    wcscpy(info.product, L"ROSE FIRST ANGEL");
    ASSERT_EQ_INT(VAR_INDEP_ROSE_FIRST_ANGEL, first_matching_variant_two_pass(&info));
    info.usage_page = 0xFFABu; info.usage = 0;
    ASSERT_EQ_INT(-1, first_matching_variant_two_pass(&info));
    ASSERT_EQ_INT(1, octans_proto_skip_generic_iface(&info));
    info.usage_page = 0xFF66u; info.usage = 1;
    info.interface_num = 2;
    ASSERT_EQ_INT(-1, first_matching_variant_two_pass(&info));
    info.interface_num = 3; info.input_len = 65;
    ASSERT_EQ_INT(-1, first_matching_variant_two_pass(&info));
    info.input_len = 64; info.is_system_exclusive = 1;
    ASSERT_EQ_INT(-1, first_matching_variant_two_pass(&info));
    info.is_system_exclusive = 0; info.product[0] = 0;
    ASSERT_TRUE(first_matching_variant_two_pass(&info) != VAR_INDEP_ROSE_FIRST_ANGEL);

    octans_proto_reading_t r;
    octans_reading_init(&r);
    uint8_t req[64], expect[64] = {0xFF, 0, 2, 0xFA, 0x0C, 7, 0xAA};
    octans_proto_build_rose_angel(0, req);
    ASSERT_EQ_INT(0, memcmp(req, expect, 64));
    /* RoseLink batch reply sample 0C = 646464, with seq 0. */
    uint8_t rep[64] = {0xDD, 0, 4, 0x0C, 100, 100, 100, 0x19, 0xAA};
    ASSERT_EQ_INT(1, octans_proto_parse_rose_angel(rep, 64, 0, &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    ASSERT_EQ_INT(0, octans_proto_parse_rose_angel(rep, 64, 1, &r));
    ASSERT_EQ_INT(0, octans_proto_parse_rose_angel(rep, 8, 0, &r));
    ASSERT_EQ_INT(0, octans_proto_parse_rose_angel(req, 64, 0, &r));
    rep[5] = 0x80 | 45; rep[6] = 1;
    ASSERT_EQ_INT(0, octans_proto_parse_rose_angel(rep, 64, 0, &r));
    rep[7] = octans_crc_sum_range(rep, 0, 6);
    ASSERT_EQ_INT(1, octans_proto_parse_rose_angel(rep, 64, 0, &r));
    ASSERT_EQ_INT(45, r.battery_percent);
    ASSERT_TRUE(r.battery_parts);
    ASSERT_EQ_INT(100, r.battery_left);
    ASSERT_EQ_INT(45, r.battery_right);
    ASSERT_EQ_INT(1, r.battery_case);
    ASSERT_EQ_INT(OCTANS_PWR_UNKNOWN, r.power_state);
    rep[4] = 0xE4; rep[5] = 0xFF;
    rep[7] = octans_crc_sum_range(rep, 0, 6);
    ASSERT_EQ_INT(1, octans_proto_parse_rose_angel(rep, 64, 0, &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(-1, r.battery_right);
    ASSERT_EQ_INT(OCTANS_PWR_UNKNOWN, r.power_state);
    rep[4] = 0; rep[5] = 67; rep[6] = 0xFF;
    rep[7] = octans_crc_sum_range(rep, 0, 6);
    ASSERT_EQ_INT(1, octans_proto_parse_rose_angel(rep, 64, 0, &r));
    ASSERT_EQ_INT(67, r.battery_percent);
    ASSERT_EQ_INT(-1, r.battery_left);
    ASSERT_EQ_INT(-1, r.battery_case);
    rep[5] = 0xFF;
    rep[4] = 0;
    rep[7] = octans_crc_sum_range(rep, 0, 6);
    ASSERT_EQ_INT(0, octans_proto_parse_rose_angel(rep, 64, 0, &r));
    rep[4] = 50; rep[3] = 0x0D;
    rep[7] = octans_crc_sum_range(rep, 0, 6);
    ASSERT_EQ_INT(0, octans_proto_parse_rose_angel(rep, 64, 0, &r));
}

static void test_beitong_kp40a(void) {
    octans_hid_info_t info = {0};
    info.vid = 0x20BCu; info.pid = 0x5127u;
    info.usage_page = 0x00FFu; info.usage = 3u;
    info.interface_num = 1; info.input_len = info.output_len = 64u;
    wcscpy(info.product, L"BTP-KP40A XINPUT");
    ASSERT_EQ_INT(VAR_INDEP_BEITONG_KP40A, first_matching_variant_two_pass(&info));
    ASSERT_EQ_INT(1, octans_proto_skip_generic_iface(&info));
    info.output_len = 63u;
    ASSERT_EQ_INT(-1, first_matching_variant_two_pass(&info));
    info.output_len = 64u; info.is_bluetooth = 1;
    ASSERT_TRUE(first_matching_variant_two_pass(&info) != VAR_INDEP_BEITONG_KP40A);
    info.is_bluetooth = 0; info.is_system_exclusive = 1;
    ASSERT_EQ_INT(-1, first_matching_variant_two_pass(&info));
    info.is_system_exclusive = 0; info.interface_num = -1;
    ASSERT_EQ_INT(-1, first_matching_variant_two_pass(&info));
    info.interface_num = 1;
    wcscpy(info.product, L"BTP-KP30 XINPUT");
    ASSERT_EQ_INT(VAR_INDEP_BEITONG_KP40, first_matching_variant_two_pass(&info));
    info.vid = 0x20DDu; info.interface_num = -1;
    wcscpy(info.product, L"KP40 DONGLE");
    ASSERT_EQ_INT(-1, first_matching_variant_two_pass(&info));

    /* Driver-derived vectors, not a hardware capture. */
    uint8_t buf[64];
    octans_proto_reading_t r;
    octans_reading_init(&r);
    octans_proto_build_beitong_kp40a(buf);
    ASSERT_EQ_INT(2, buf[0]);
    ASSERT_EQ_INT(0xAD, buf[1]);
    for (size_t i = 2; i < sizeof(buf); ++i) ASSERT_EQ_INT(8, buf[i]);
    ASSERT_EQ_INT(0, octans_proto_parse_indep(buf, 64, VAR_INDEP_BEITONG_KP40A, &r));
    static const uint8_t base[] = {0x08, 0xA8, 0x68, 0xF8, 0x18, 0xC8, 0x28};
    for (int pct = 1; pct <= 101; ++pct) {
        buf[2] = (uint8_t)(base[pct >> 4] ^ (pct & 15));
        if (pct == 101) {
            ASSERT_EQ_INT(0, octans_proto_parse_indep(buf, 64, VAR_INDEP_BEITONG_KP40A, &r));
            break;
        }
        buf[4] = 0x08;
        ASSERT_EQ_INT(1, octans_proto_parse_indep(buf, 64, VAR_INDEP_BEITONG_KP40A, &r));
        ASSERT_EQ_INT(pct, r.battery_percent);
        ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
        buf[4] = 0x09;
        ASSERT_EQ_INT(1, octans_proto_parse_indep(buf, 64, VAR_INDEP_BEITONG_KP40A, &r));
        ASSERT_EQ_INT(pct == 100 ? OCTANS_PWR_FULL : OCTANS_PWR_CHARGING, r.power_state);
    }
    buf[2] = 0x2C; buf[4] = 0x51;
    ASSERT_EQ_INT(0, octans_proto_parse_indep(buf, 64, VAR_INDEP_BEITONG_KP40A, &r));
    buf[4] = 0x09;
    ASSERT_EQ_INT(0, octans_proto_parse_indep(buf, 63, VAR_INDEP_BEITONG_KP40A, &r));
    ASSERT_EQ_INT(0, octans_proto_parse_beitong_kp40(buf, 64, &r));
    buf[1] = 0x15;
    ASSERT_EQ_INT(0, octans_proto_parse_indep(buf, 64, VAR_INDEP_BEITONG_KP40A, &r));
}

static void test_exact_receiver_status_readers(void) {
    octans_proto_reading_t r;
    octans_hid_info_t info;
    uint8_t req[128], rep[128];

    /* ---- 1. Exact rows win over the wildcard on the same VID; strict collection guards ---- */
    memset(&info, 0, sizeof(info));
    info.vid = 0x373Eu; info.pid = 0x0067u; info.usage_page = 0xFFFFu; info.usage = 0u;
    info.interface_num = 2; info.feature_len = 65u;
    ASSERT_EQ_INT((int)VAR_INDEP_ARBITER_AKITSU, first_matching_variant_two_pass(&info));
    info.feature_len = 64u;
    ASSERT_TRUE(first_matching_variant_two_pass(&info) != (int)VAR_INDEP_ARBITER_AKITSU);

    memset(&info, 0, sizeof(info));
    info.vid = 0x19F5u; info.pid = 0xA011u; info.usage_page = 0x0001u; info.usage = 0u;
    info.interface_num = 1; info.input_len = 65u; info.output_len = 65u;
    ASSERT_EQ_INT((int)VAR_INDEP_NUPHY_WH80, first_matching_variant_info(&info));
    info.interface_num = 0;
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));

    memset(&info, 0, sizeof(info));
    info.vid = 0x36F9u; info.pid = 0xC001u; info.usage_page = 0xFF90u; info.usage = 1u;
    info.interface_num = 0; info.input_len = 64u; info.output_len = 64u;
    wcscpy(info.product, L"XIBERIA K03S Wireless 7.1");
    ASSERT_EQ_INT((int)VAR_INDEP_XIBERIA_K03S_BLK, first_matching_variant_info(&info));
    wcscpy(info.product, L"XIBERIA S21 Wireless 7.1");
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));

    memset(&info, 0, sizeof(info));
    info.vid = 0x0ECBu; info.pid = 0x20D9u; info.usage_page = 0xFF13u; info.usage = 1u;
    info.interface_num = 3; info.input_len = 62u; info.output_len = 62u;
    ASSERT_EQ_INT((int)VAR_INDEP_AKG_N9, first_matching_variant_info(&info));
    info.interface_num = 2;
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));

    /* ---- 2. USB-cable GET_FUNC reply: 64B, sum(bytes 4..63), bit 7 charging ---- */
    octans_proto_build_nuphy_wh80(req);
    ASSERT_EQ_INT(0x00, req[0]);
    ASSERT_EQ_INT(0x55, req[1]);
    ASSERT_EQ_INT(0x05, req[2]);
    ASSERT_EQ_INT(0x21, req[4]);
    ASSERT_EQ_INT(0x01, req[5]);
    ASSERT_EQ_INT(0x20, req[6]);
    ASSERT_EQ_INT(0x00, req[64]);
    const int nuphy_levels[] = { 0, 10, 50, 100, 0xE4 };
    for (size_t k = 0; k < sizeof(nuphy_levels) / sizeof(nuphy_levels[0]); ++k) {
        memset(rep, 0, sizeof(rep));
        rep[0] = 0xAAu; rep[1] = 0x05u; rep[4] = 0x01u; rep[5] = 0x20u;
        rep[8] = (uint8_t)nuphy_levels[k];
        rep[3] = (uint8_t)(1u + 0x20u + (unsigned)rep[8]);
        octans_reading_init(&r);
        ASSERT_EQ_INT(1, octans_proto_parse_nuphy_wh80(rep, 64, &r));
        ASSERT_EQ_INT(nuphy_levels[k] & 0x7F, r.battery_percent);
        ASSERT_EQ_INT((nuphy_levels[k] & 0x80) ? OCTANS_PWR_CHARGING : OCTANS_PWR_DISCHARGING, r.power_state);
        /* 65B form with the report ID kept by the Win32 HID stack */
        uint8_t rep65[65];
        memcpy(rep65 + 1, rep, 64);
        rep65[0] = 0x00u;
        octans_reading_init(&r);
        ASSERT_EQ_INT(1, octans_proto_parse_nuphy_wh80(rep65, sizeof(rep65), &r));
        ASSERT_EQ_INT(nuphy_levels[k] & 0x7F, r.battery_percent);
    }
    memset(rep, 0, sizeof(rep));
    rep[0] = 0xAAu; rep[1] = 0x05u; rep[4] = 0x01u; rep[5] = 0x20u;
    rep[8] = 50u; rep[3] = (uint8_t)(1u + 0x20u + 50u);
    for (int idx = 0; idx < 8; ++idx) {
        uint8_t bad[64];
        memcpy(bad, rep, sizeof(bad));
        bad[idx] ^= 1u;
        octans_reading_init(&r);
        ASSERT_EQ_INT(0, octans_proto_parse_nuphy_wh80(bad, sizeof(bad), &r));
    }
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_nuphy_wh80(rep, 8, &r)); /* short */
    rep[8] = 101u; rep[3] = (uint8_t)(1u + 0x20u + 101u);
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_nuphy_wh80(rep, 64, &r)); /* out of range */

    /* ---- 3. 2.4G status reply: voltage curve, on-dock flag, foreign event rejection ---- */
    octans_proto_build_roccat_syn(req);
    ASSERT_EQ_INT(0x00, req[0]);
    ASSERT_EQ_INT(0x8A, req[1]);
    ASSERT_EQ_INT(0x07, req[2]);
    ASSERT_EQ_INT(0x06, req[3]);
    ASSERT_EQ_INT(0x01, req[4]);
    ASSERT_EQ_INT(100, octans_roccat_syn_mv_to_percent(4200u));
    ASSERT_EQ_INT(100, octans_roccat_syn_mv_to_percent(4080u));
    ASSERT_EQ_INT(78, octans_roccat_syn_mv_to_percent(3920u));
    ASSERT_EQ_INT(34, octans_roccat_syn_mv_to_percent(3740u));
    ASSERT_EQ_INT(11, octans_roccat_syn_mv_to_percent(3660u));
    ASSERT_EQ_INT(0, octans_roccat_syn_mv_to_percent(3400u));
    ASSERT_TRUE(octans_roccat_syn_mv_to_percent(3910u) > octans_roccat_syn_mv_to_percent(3890u));
    const uint8_t on_battery[64] = { 0x8A, 0x83, 0x06, 0x02, 0x05, 0x00, 0x50, 0x0F,
                                     0x50, 0x0F, 0x00 };
    const uint8_t on_dock[64] = { 0x8A, 0x83, 0x06, 0x02, 0x05, 0x00, 0x64, 0x0F,
                                  0x64, 0x0F, 0x01 };
    const uint8_t mic_event[64] = { 0xE0, 0x06, 0x03, 0x00, 0x01, 0x72, 0x02, 0x9D, 0xE0, 0x2E };
    const uint8_t wheel_event[64] = { 0xE2, 0x06, 0x03, 0x00, 0x01, 0x00, 0x81, 0xBF, 0x20, 0x3C };
    const uint8_t foreign[64] = { 0xA1, 0x84, 0x06, 0x02 };
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_roccat_syn(on_battery, sizeof(on_battery), &r));
    ASSERT_EQ_INT(78, r.battery_percent);
    ASSERT_EQ_INT(3920, r.voltage_mv);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_roccat_syn(on_dock, sizeof(on_dock), &r));
    ASSERT_EQ_INT(0, r.valid);
    ASSERT_EQ_INT(-1, r.battery_percent); /* charging must not publish a lifted voltage level */
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_roccat_syn(mic_event, sizeof(mic_event), &r));
    ASSERT_EQ_INT(0, octans_proto_parse_roccat_syn(wheel_event, sizeof(wheel_event), &r));
    ASSERT_EQ_INT(0, octans_proto_parse_roccat_syn(foreign, sizeof(foreign), &r));
    uint8_t roc65[65];
    roc65[0] = 0x00u;
    memcpy(roc65 + 1, on_battery, 64);
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_roccat_syn(roc65, sizeof(roc65), &r));
    ASSERT_EQ_INT(78, r.battery_percent);

    /* ---- 4. NearLink status ping and AJAZZ 06 FA status push ---- */
    octans_proto_build_icarus_v2(req);
    ASSERT_EQ_INT(0x06, req[0]);
    ASSERT_EQ_INT(0x05, req[1]);
    ASSERT_EQ_INT(0x00, req[63]);
    memset(rep, 0, sizeof(rep));
    rep[0] = 0x06u; rep[1] = 0x05u; rep[2] = 0x26u; rep[13] = 90u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_icarus_v2(rep, 64, &r));
    ASSERT_EQ_INT(90, r.battery_percent);
    rep[13] = 101u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_icarus_v2(rep, 64, &r));
    rep[13] = 90u; rep[2] = 0x25u;
    ASSERT_EQ_INT(0, octans_proto_parse_icarus_v2(rep, 64, &r));
    rep[2] = 0x26u;
    ASSERT_EQ_INT(0, octans_proto_parse_icarus_v2(rep, 13, &r));
    uint8_t ajazz[64] = { 0x06, 0xFA, 0x03, 0x00, 0x00, 0x03, 75, 0 };
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_ajazz_nearlink(ajazz, sizeof(ajazz), &r));
    ASSERT_EQ_INT(75, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    ajazz[7] = 1u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_ajazz_nearlink(ajazz, sizeof(ajazz), &r));
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    for (int fault = 0; fault < 4; ++fault) {
        uint8_t bad[64];
        memcpy(bad, ajazz, sizeof(bad));
        if (fault == 0) bad[2] ^= 1u;
        if (fault == 1) bad[5] ^= 1u;
        if (fault == 2) bad[6] = 101u;
        if (fault == 3) bad[7] = 2u;
        octans_reading_init(&r);
        ASSERT_EQ_INT(0, octans_proto_parse_ajazz_nearlink(bad, sizeof(bad), &r));
    }

    /* ---- 5. Airoha RACE battery attribute, length-bounded valid window ---- */
    octans_proto_build_akg_n9(req);
    const uint8_t race_head[10] = { 0x06, 0x07, 0x80, 0x05, 0x5A, 0x03, 0x00, 0xD6, 0x0C, 0x00 };
    for (int i = 0; i < 10; ++i) ASSERT_EQ_INT(race_head[i], req[i]);
    ASSERT_EQ_INT(0x00, req[61]);
    memset(rep, 0, sizeof(rep));
    rep[0] = 0x07u; rep[1] = 0x09u; rep[2] = 0x80u;
    const uint8_t result[9] = { 0x05, 0x5D, 0x05, 0x00, 0xD6, 0x0C, 0x00, 0x00, 0x32 };
    memcpy(rep + 3, result, sizeof(result));
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_akg_n9(rep, 62, &r));
    ASSERT_EQ_INT(50, r.battery_percent);
    /* ACK + answer inside the valid window */
    memset(rep, 0, sizeof(rep));
    const uint8_t full_race[19] = { 0x07, 0x10, 0x80, 0x05, 0x5B, 0x03, 0x00, 0xD6, 0x0C, 0x00,
                                    0x05, 0x5D, 0x05, 0x00, 0xD6, 0x0C, 0x00, 0x00, 0x45 };
    memcpy(rep, full_race, sizeof(full_race));
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_akg_n9(rep, 62, &r));
    ASSERT_EQ_INT(69, r.battery_percent);
    /* Same buffer with a short valid length: the old answer in the tail is stale, not fresh. */
    rep[1] = 0x07u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_akg_n9(rep, 62, &r));
    rep[1] = 0x10u; rep[10 + 8] = 101u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_akg_n9(rep, 62, &r));

    /* ---- 6. 65B feature status on the shared 373E VID ---- */
    octans_proto_build_arbiter_akitsu(req);
    ASSERT_EQ_INT(0x00, req[0]);
    ASSERT_EQ_INT(0x02, req[3]);
    ASSERT_EQ_INT(0x02, req[4]);
    ASSERT_EQ_INT(0x83, req[6]);
    ASSERT_EQ_INT(0x00, req[64]);
    memset(rep, 0, sizeof(rep));
    const uint8_t arb_head[9] = { 0x00, 0xA1, 0x00, 0x02, 0x02, 0x00, 0x83, 0x00, 0x54 };
    memcpy(rep, arb_head, sizeof(arb_head));
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_arbiter_akitsu(rep, 65, &r));
    ASSERT_EQ_INT(84, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    rep[7] = 0x01u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_arbiter_akitsu(rep, 65, &r));
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    rep[7] = 0u; rep[1] = 0xA2u;
    ASSERT_EQ_INT(1, octans_proto_parse_arbiter_akitsu(rep, 65, &r));
    rep[1] = 0xA0u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_arbiter_akitsu(rep, 65, &r));
    ASSERT_EQ_INT(1, r.asleep);
    ASSERT_EQ_INT(OCTANS_PWR_SLEEPING, r.power_state);
    ASSERT_EQ_INT(0, r.valid);
    rep[1] = 0xA3u;
    ASSERT_EQ_INT(0, octans_proto_parse_arbiter_akitsu(rep, 65, &r));
    rep[1] = 0xA1u; rep[8] = 101u;
    ASSERT_EQ_INT(0, octans_proto_parse_arbiter_akitsu(rep, 65, &r));
    /* Headerless form (report ID stripped) */
    memset(rep, 0, sizeof(rep));
    const uint8_t arb_plain[8] = { 0xA1, 0x00, 0x02, 0x02, 0x00, 0x83, 0x00, 0x54 };
    memcpy(rep, arb_plain, sizeof(arb_plain));
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_arbiter_akitsu(rep, 65, &r));
    ASSERT_EQ_INT(84, r.battery_percent);

    /* ---- 7. 64B BLK status frame: strict states, no fresh level while on power ---- */
    octans_proto_build_xiberia_blk(req);
    ASSERT_EQ_INT(0x55, req[0]);
    ASSERT_EQ_INT(0x65, req[1]);
    ASSERT_EQ_INT(0x01, req[2]);
    ASSERT_EQ_INT(0x00, req[63]);
    memset(rep, 0, sizeof(rep));
    rep[0] = 0x55u; rep[1] = 0x65u;
    rep[2] = 45u; rep[3] = 0x02u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_xiberia_blk(rep, 64, &r));
    ASSERT_EQ_INT(45, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    rep[2] = 52u; rep[3] = 0x00u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_xiberia_blk(rep, 64, &r));
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    ASSERT_EQ_INT(0, r.valid);
    ASSERT_EQ_INT(-1, r.battery_percent);
    const uint8_t bad_states[] = { 0x03u, 0x04u, 0x1Au, 0x09u };
    for (size_t k = 0; k < sizeof(bad_states); ++k) {
        rep[2] = 45u; rep[3] = bad_states[k];
        octans_reading_init(&r);
        ASSERT_EQ_INT(0, octans_proto_parse_xiberia_blk(rep, 64, &r));
    }
    rep[3] = 0x02u; rep[2] = 101u;
    ASSERT_EQ_INT(0, octans_proto_parse_xiberia_blk(rep, 64, &r));
    rep[2] = 45u;
    ASSERT_EQ_INT(0, octans_proto_parse_xiberia_blk(rep, 4, &r)); /* short */
    rep[2] = 0u; rep[3] = 0u;
    ASSERT_EQ_INT(0, octans_proto_parse_xiberia_blk(rep, 64, &r)); /* T7 echo */
    rep[2] = 1u; rep[3] = 0u;
    ASSERT_EQ_INT(0, octans_proto_parse_xiberia_blk(rep, 64, &r)); /* own query echo */
    rep[3] = 0x02u; rep[2] = 0u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_xiberia_blk(rep, 64, &r));
    ASSERT_EQ_INT(0, r.battery_percent);
    rep[2] = 100u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_xiberia_blk(rep, 64, &r));
    ASSERT_EQ_INT(100, r.battery_percent);

    /* ---- 8. parse_indep dispatch for the new variants ---- */
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_indep(on_battery, sizeof(on_battery), VAR_INDEP_ROCCAT_SYN, &r));
    memset(rep, 0, sizeof(rep));
    rep[0] = 0x55u; rep[1] = 0x65u; rep[2] = 45u; rep[3] = 0x02u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_indep(rep, 64, VAR_INDEP_XIBERIA_K03S_BLK, &r));
    ASSERT_EQ_INT(45, r.battery_percent);

    /* ---- 9. CompX rising charging readings propagate faithfully without being latched ---- */
    static const uint8_t chg_levels[] = { 36u, 60u, 85u, 99u, 100u };
    for (size_t k = 0; k < sizeof(chg_levels); ++k) {
        uint8_t cx[17] = {0x08, 0x04, 0, 0, 0, 0, chg_levels[k], 0x01, 0x0F, 0xD2, 0, 0, 0, 0, 0, 0, 0};
        cx[16] = octans_crc_compx(cx);
        octans_reading_init(&r);
        ASSERT_EQ_INT(1, octans_proto_parse_compx(cx, sizeof(cx), &r));
        ASSERT_EQ_INT((int)chg_levels[k], r.battery_percent);
        ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    }

    /* ---- 10. Razer reply status: only OK carries a fresh level ---- */
    ASSERT_EQ_INT(1, octans_proto_razer_status_is_level(0x02u));
    const uint8_t busy_status[] = { 0x01u, 0x03u, 0x04u, 0x05u, 0x00u, 0xFFu };
    for (size_t k = 0; k < sizeof(busy_status); ++k) {
        ASSERT_EQ_INT(0, octans_proto_razer_status_is_level(busy_status[k]));
    }
    uint8_t rz_busy[90] = { 0x01, 0x1F, 0x00, 0x00, 0x00, 0x02, 0x07, 0x80, 0x00, 0xC8 };
    uint8_t st = 0, val = 0;
    ASSERT_EQ_INT(1, octans_proto_parse_razer90(rz_busy, sizeof(rz_busy), 0x80u, &st, &val));
    ASSERT_EQ_INT(0x01, st);
    ASSERT_EQ_INT(0, octans_proto_razer_status_is_level(st)); /* never a fake awake reading */
}

static void test_exact_receiver_status_readers_batch2(void) {
    octans_proto_reading_t r;
    octans_hid_info_t info;
    uint8_t req[128], rep[128];

    /* ---- 1. Exact rows win over same-VID wildcards; strict collection guards ---- */
    memset(&info, 0, sizeof(info));
    info.vid = 0x03F0u; info.pid = 0x028Eu; info.usage_page = 0xFF00u; info.usage = 1u;
    info.interface_num = 2; info.input_len = 65u; info.output_len = 65u;
    ASSERT_EQ_INT((int)VAR_INDEP_HYPERX_HASTE_OG, first_matching_variant_two_pass(&info));
    info.interface_num = 1;
    ASSERT_TRUE(first_matching_variant_two_pass(&info) != (int)VAR_INDEP_HYPERX_HASTE_OG);

    memset(&info, 0, sizeof(info));
    info.vid = 0x248Au; info.pid = 0xFF4Cu; info.usage_page = 0x008Cu; info.usage = 1u;
    info.interface_num = 1; info.input_len = 33u; info.output_len = 33u; info.feature_len = 1001u;
    wcscpy(info.product, L"L7 Mix");
    ASSERT_EQ_INT((int)VAR_INDEP_MACHENIKE_L7, first_matching_variant_two_pass(&info));
    wcscpy(info.product, L"L7 Arctic");
    ASSERT_TRUE(first_matching_variant_two_pass(&info) != (int)VAR_INDEP_MACHENIKE_L7);

    memset(&info, 0, sizeof(info));
    info.vid = 0x2DC8u; info.pid = 0x202Eu; info.usage_page = 0xFFA0u; info.usage = 1u;
    info.input_len = 64u; info.output_len = 64u;
    wcscpy(info.product, L"8BitDo Retro 87 Adapter X");
    ASSERT_EQ_INT((int)VAR_INDEP_8BITDO_RETRO87, first_matching_variant_two_pass(&info));
    wcscpy(info.product, L"8BitDo Retro 18 Numpad");
    ASSERT_TRUE(first_matching_variant_two_pass(&info) != (int)VAR_INDEP_8BITDO_RETRO87);

    /* Retro 108 receiver enumerates as JPUSB PID 5201 but carries the 008C seed channel. */
    memset(&info, 0, sizeof(info));
    info.vid = 0x2DC8u; info.pid = 0x5201u; info.usage_page = 0x008Cu; info.usage = 1u;
    info.interface_num = 1; info.input_len = 33u; info.output_len = 33u;
    wcscpy(info.product, L"8BitDo Retro Keyboard Receiver");
    ASSERT_EQ_INT((int)VAR_INDEP_8BITDO_RETRO108, first_matching_variant_two_pass(&info));
    info.interface_num = 2;
    ASSERT_TRUE(first_matching_variant_two_pass(&info) != (int)VAR_INDEP_8BITDO_RETRO108);
    info.interface_num = 1; info.pid = 0x5209u;
    ASSERT_EQ_INT((int)VAR_INDEP_8BITDO_RETRO108, first_matching_variant_two_pass(&info));
    info.pid = 0x520Au;
    ASSERT_EQ_INT((int)VAR_INDEP_8BITDO_RETRO108, first_matching_variant_two_pass(&info));
    info.pid = 0x5201u; info.input_len = 64u;
    ASSERT_TRUE(first_matching_variant_two_pass(&info) != (int)VAR_INDEP_8BITDO_RETRO108);

    /* MS4000 nano receiver: only MI_02 with 32B input/feature may ever query. */
    memset(&info, 0, sizeof(info));
    info.vid = 0x045Eu; info.pid = 0x07B2u; info.usage_page = 0x000Cu; info.usage = 1u;
    info.interface_num = 2; info.input_len = 32u; info.feature_len = 32u;
    ASSERT_EQ_INT((int)VAR_INDEP_MS4000, first_matching_variant_two_pass(&info));
    info.interface_num = 1;
    ASSERT_TRUE(first_matching_variant_two_pass(&info) != (int)VAR_INDEP_MS4000);
    info.interface_num = 2; info.input_len = 8u;
    ASSERT_TRUE(first_matching_variant_two_pass(&info) != (int)VAR_INDEP_MS4000);
    info.input_len = 32u; info.feature_len = 2u;
    ASSERT_TRUE(first_matching_variant_two_pass(&info) != (int)VAR_INDEP_MS4000);

    memset(&info, 0, sizeof(info));
    info.vid = 0x413Cu; info.pid = 0xA515u; info.usage_page = 0xFF13u; info.usage = 1u;
    info.interface_num = 5; info.input_len = 62u; info.output_len = 62u;
    ASSERT_EQ_INT((int)VAR_INDEP_ALIENWARE_AW920H, first_matching_variant_two_pass(&info));
    info.interface_num = 3;
    ASSERT_TRUE(first_matching_variant_two_pass(&info) != (int)VAR_INDEP_ALIENWARE_AW920H);

    memset(&info, 0, sizeof(info));
    info.vid = 0x1915u; info.pid = 0xAC1Cu; info.usage_page = 0xFFA0u; info.usage = 1u;
    info.feature_len = 32u;
    ASSERT_EQ_INT((int)VAR_INDEP_SPRIME_PM1, first_matching_variant_two_pass(&info));
    info.feature_len = 16u;
    ASSERT_TRUE(first_matching_variant_two_pass(&info) != (int)VAR_INDEP_SPRIME_PM1);

    memset(&info, 0, sizeof(info));
    info.vid = 0x9886u; info.pid = 0x002Cu; info.usage_page = 0xFF32u; info.usage = 0x0074u;
    info.input_len = 64u; info.output_len = 64u;
    ASSERT_EQ_INT((int)VAR_INDEP_ASTRO_LEGACY, first_matching_variant_two_pass(&info));
    info.usage_page = 0xFF33u;
    ASSERT_TRUE(first_matching_variant_two_pass(&info) != (int)VAR_INDEP_ASTRO_LEGACY);

    memset(&info, 0, sizeof(info));
    info.vid = 0x046Au; info.pid = 0x0330u; info.usage_page = 0xFF02u; info.usage = 2u;
    ASSERT_EQ_INT((int)VAR_COMPX_B_FEATURE, first_matching_variant_two_pass(&info));
    memset(&info, 0, sizeof(info));
    info.vid = 0x046Du; info.pid = 0x0B0Bu; info.usage_page = 0xFF32u; info.usage = 0x0074u;
    ASSERT_EQ_INT((int)VAR_INDEP_LOGI_ASTRO, first_matching_variant_two_pass(&info));

    /* ---- 2. NGENUITY2 getter 0x51: 64B unnumbered frames ---- */
    octans_proto_build_hyperx_haste_og(req);
    ASSERT_EQ_INT(0x00, req[0]);
    ASSERT_EQ_INT(0x51, req[1]);
    ASSERT_EQ_INT(0x00, req[64]);
    memset(rep, 0, sizeof(rep));
    rep[0] = 0x51u; rep[4] = 73u; rep[5] = 0u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_hyperx_haste_og(rep, 64, &r));
    ASSERT_EQ_INT(73, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    rep[4] = 64u; rep[5] = 1u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_hyperx_haste_og(rep, 64, &r));
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    rep[4] = 100u; rep[5] = 2u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_hyperx_haste_og(rep, 64, &r));
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);
    uint8_t hx65[65];
    hx65[0] = 0x00u;
    memcpy(hx65 + 1, rep, 64);
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_hyperx_haste_og(hx65, sizeof(hx65), &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    const uint8_t hx_bad_levels[] = { 0u, 0xFFu, 101u, 200u };
    for (size_t k = 0; k < sizeof(hx_bad_levels) / sizeof(hx_bad_levels[0]); ++k) {
        hx65[5] = hx_bad_levels[k];
        octans_reading_init(&r);
        ASSERT_EQ_INT(0, octans_proto_parse_hyperx_haste_og(hx65, sizeof(hx65), &r));
    }
    hx65[5] = 73u; hx65[6] = 3u; /* charge state 3 is unknown */
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_hyperx_haste_og(hx65, sizeof(hx65), &r));
    hx65[6] = 0u; hx65[1] = 0x53u; /* unrelated volume event */
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_hyperx_haste_og(hx65, sizeof(hx65), &r));
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_hyperx_haste_og(rep, 10, &r));

    /* ---- 3. 21B feature status with a four-byte device signature ---- */
    octans_proto_build_machenike_l7(req);
    ASSERT_EQ_INT(0x51, req[0]);
    ASSERT_EQ_INT(0x06, req[1]);
    ASSERT_EQ_INT(0x00, req[20]);
    const uint8_t l7_rx[21] = { 0x51, 0x06, 0x01, 0x00, 0x8A, 0x24, 0x4E, 0xFF,
                                0x05, 0x01, 0x09, 0x40, 0x00, 0, 0, 0, 0, 0, 0, 0, 0 };
    const uint8_t l7_cable[21] = { 0x51, 0x06, 0x01, 0x00, 0x8A, 0x24, 0x4E, 0xFF,
                                   0x05, 0x01, 0x00, 0x4A, 0x01, 0, 0, 0, 0, 0, 0, 0, 0 };
    const uint8_t l7_cached[21] = { 0x51, 0x06, 0x01, 0x00, 0x8A, 0x24, 0x4E, 0xFF,
                                    0x05, 0x01, 0x01, 0x40, 0x01, 0, 0, 0, 0, 0, 0, 0, 0 };
    octans_reading_init(&r);
    r.conn = OCTANS_CONN_DONGLE_24G;
    ASSERT_EQ_INT(1, octans_proto_parse_machenike_l7(l7_rx, sizeof(l7_rx), &r));
    ASSERT_EQ_INT(64, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    octans_reading_init(&r);
    r.conn = OCTANS_CONN_WIRED;
    ASSERT_EQ_INT(1, octans_proto_parse_machenike_l7(l7_cable, sizeof(l7_cable), &r));
    ASSERT_EQ_INT(74, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    octans_reading_init(&r);
    r.conn = OCTANS_CONN_DONGLE_24G;
    ASSERT_EQ_INT(1, octans_proto_parse_machenike_l7(l7_cached, sizeof(l7_cached), &r));
    ASSERT_EQ_INT(1, r.asleep);
    ASSERT_EQ_INT(-1, r.battery_percent);
    uint8_t l7_bad[21];
    const uint8_t l7_checked[] = { 0u, 1u, 4u, 5u, 6u, 7u, 10u };
    for (size_t k = 0; k < sizeof(l7_checked) / sizeof(l7_checked[0]); ++k) {
        memcpy(l7_bad, l7_rx, sizeof(l7_bad));
        l7_bad[l7_checked[k]] ^= 1u;
        octans_reading_init(&r);
        r.conn = OCTANS_CONN_DONGLE_24G;
        ASSERT_EQ_INT(0, octans_proto_parse_machenike_l7(l7_bad, sizeof(l7_bad), &r));
    }
    memcpy(l7_bad, l7_rx, sizeof(l7_bad));
    l7_bad[11] = 101u;
    octans_reading_init(&r);
    r.conn = OCTANS_CONN_DONGLE_24G;
    ASSERT_EQ_INT(0, octans_proto_parse_machenike_l7(l7_bad, sizeof(l7_bad), &r));
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_machenike_l7(l7_rx, 20, &r));

    /* ---- 4. Keyboard status and link query: 02 04 C0 means unavailable ---- */
    octans_proto_build_8bitdo_retro87(0x0Au, req);
    ASSERT_EQ_INT(0x81, req[0]);
    ASSERT_EQ_INT(0x04, req[1]);
    ASSERT_EQ_INT(0x0A, req[2]);
    ASSERT_EQ_INT(0x00, req[63]);
    octans_proto_build_8bitdo_retro87(0x0Bu, req);
    ASSERT_EQ_INT(0x0B, req[2]);
    memset(rep, 0, sizeof(rep));
    rep[0] = 0x02u; rep[1] = 0x04u; rep[2] = 0x03u; rep[3] = 0x0Au;
    rep[4] = 0x06u; rep[10] = 96u; rep[11] = 0x6Bu; rep[15] = 0x02u;
    octans_reading_init(&r);
    r.conn = OCTANS_CONN_DONGLE_24G;
    ASSERT_EQ_INT(1, octans_proto_parse_8bitdo_retro87(rep, 16, &r));
    ASSERT_EQ_INT(96, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    octans_reading_init(&r);
    r.conn = OCTANS_CONN_WIRED;
    rep[10] = 100u;
    ASSERT_EQ_INT(1, octans_proto_parse_8bitdo_retro87(rep, 16, &r));
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);
    rep[10] = 50u;
    octans_reading_init(&r);
    r.conn = OCTANS_CONN_WIRED;
    ASSERT_EQ_INT(1, octans_proto_parse_8bitdo_retro87(rep, 16, &r));
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    rep[2] = 0xC0u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_8bitdo_retro87(rep, 16, &r));
    ASSERT_EQ_INT(1, r.asleep);
    rep[2] = 0x03u; rep[10] = 101u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_8bitdo_retro87(rep, 16, &r));
    rep[10] = 96u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_8bitdo_retro87(rep, 10, &r));
    rep[3] = 0x09u; /* pushed state report, not a battery answer */
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_8bitdo_retro87(rep, 16, &r));
    int linked = -1;
    uint8_t link[16] = { 0x02u, 0x04u, 0x03u, 0x0Bu, 0x01u, 0, 0, 0, 0, 0, 0x01u };
    ASSERT_EQ_INT(1, octans_proto_parse_8bitdo_link(link, sizeof(link), &linked));
    ASSERT_EQ_INT(1, linked);
    link[10] = 0u;
    ASSERT_EQ_INT(1, octans_proto_parse_8bitdo_link(link, sizeof(link), &linked));
    ASSERT_EQ_INT(0, linked);
    link[2] = 0xC0u;
    ASSERT_EQ_INT(1, octans_proto_parse_8bitdo_link(link, sizeof(link), &linked));
    ASSERT_EQ_INT(0, linked);
    link[2] = 0x03u; link[3] = 0x09u;
    ASSERT_EQ_INT(0, octans_proto_parse_8bitdo_link(link, sizeof(link), &linked));

    /* ---- 4b. Retro 108 JP status: 52/06 asks, B1/06 answers, byte 11 (buf[11]) percent ---- */
    octans_proto_build_8bitdo_retro108(req);
    ASSERT_EQ_INT(0x52, req[0]);
    ASSERT_EQ_INT(0x06, req[1]);
    ASSERT_EQ_INT(0x00, req[2]);
    ASSERT_EQ_INT(0x00, req[32]);
    memset(rep, 0, sizeof(rep));
    rep[0] = 0xB1u; rep[1] = 0x06u; rep[11] = 64u;
    octans_reading_init(&r);
    r.conn = OCTANS_CONN_DONGLE_24G;
    ASSERT_EQ_INT(1, octans_proto_parse_8bitdo_retro108(rep, 33, &r));
    ASSERT_EQ_INT(64, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    ASSERT_EQ_INT(1, r.link_online);
    ASSERT_EQ_INT(1, r.valid);
    rep[11] = 100u;
    octans_reading_init(&r);
    r.conn = OCTANS_CONN_WIRED;
    ASSERT_EQ_INT(1, octans_proto_parse_8bitdo_retro108(rep, 33, &r));
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);
    rep[11] = 30u;
    octans_reading_init(&r);
    r.conn = OCTANS_CONN_WIRED;
    ASSERT_EQ_INT(1, octans_proto_parse_8bitdo_retro108(rep, 33, &r));
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    rep[11] = 101u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_8bitdo_retro108(rep, 33, &r));
    rep[11] = 64u; rep[1] = 0x05u; /* wrong command echo */
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_8bitdo_retro108(rep, 33, &r));
    rep[1] = 0x06u; rep[0] = 0xB2u; /* output report id, not an answer */
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_8bitdo_retro108(rep, 33, &r));
    rep[0] = 0xB1u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_8bitdo_retro108(rep, 11, &r));

    /* ---- 4c. MS4000: feature 26 06 asks, input 21 flags bat answers ---- */
    octans_proto_build_ms4000(req);
    ASSERT_EQ_INT(0x26, req[0]);
    ASSERT_EQ_INT(0x06, req[1]);
    ASSERT_EQ_INT(0x00, req[2]);
    ASSERT_EQ_INT(0x00, req[31]);
    memset(rep, 0, sizeof(rep));
    rep[0] = 0x21u; rep[1] = 0x04u; rep[2] = 42u; rep[3] = 0xFFu; rep[5] = 0x26u; rep[6] = 0x06u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_ms4000(rep, 32, &r));
    ASSERT_EQ_INT(42, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    ASSERT_EQ_INT(1, r.link_online);
    ASSERT_EQ_INT(1, r.valid);
    rep[1] = 0x00u; /* asleep/limited state still carries the echo */
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_ms4000(rep, 32, &r));
    ASSERT_EQ_INT(1, r.asleep);
    ASSERT_EQ_INT(OCTANS_PWR_SLEEPING, r.power_state);
    rep[1] = 0x04u; rep[0] = 0x27u; /* ACK rid, not a battery answer */
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_ms4000(rep, 32, &r));
    rep[0] = 0x21u; rep[6] = 0x07u; /* wrong command echo */
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_ms4000(rep, 32, &r));
    rep[6] = 0x06u; rep[2] = 101u; /* out of range percent */
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_ms4000(rep, 32, &r));
    rep[2] = 42u; rep[1] = 0x01u; /* unknown flags */
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_ms4000(rep, 32, &r));
    rep[1] = 0x04u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_ms4000(rep, 16, &r));

    /* ---- 5. AW920H: XOR of bytes 3..12, critical-level override ---- */
    octans_proto_build_alienware_aw920h(req);
    ASSERT_EQ_INT(0x06, req[0]);
    ASSERT_EQ_INT(0xC0, req[1]);
    ASSERT_EQ_INT(0x0A, req[2]);
    ASSERT_EQ_INT(0x00, req[61]);
    const uint8_t aw[14] = { 0x07, 0xC0, 0x0A, 0x09, 0x00, 0x01, 0x5F,
                             0x00, 0x00, 0x1C, 0x10, 0x5F, 0x02, 0x06 };
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_alienware_aw920h(aw, sizeof(aw), &r));
    ASSERT_EQ_INT(95, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    uint8_t aw2[14];
    memcpy(aw2, aw, sizeof(aw2));
    aw2[7] = 0x01u; aw2[13] ^= 0x01u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_alienware_aw920h(aw2, sizeof(aw2), &r));
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    memcpy(aw2, aw, sizeof(aw2));
    aw2[8] = 0x01u; aw2[13] ^= 0x01u; aw2[11] = 0x08u;
    for (int i = 3; i <= 12; ++i) aw2[13] ^= aw2[i]; /* recompute via XOR reset below */
    aw2[13] = 0u;
    for (int i = 3; i <= 12; ++i) aw2[13] ^= aw2[i];
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_alienware_aw920h(aw2, sizeof(aw2), &r));
    ASSERT_EQ_INT(8, r.battery_percent);
    memcpy(aw2, aw, sizeof(aw2));
    aw2[13] ^= 0x10u; /* wrong checksum */
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_alienware_aw920h(aw2, sizeof(aw2), &r));
    memcpy(aw2, aw, sizeof(aw2));
    aw2[6] = 0u; /* "no answer yet" */
    aw2[13] = 0u;
    for (int i = 3; i <= 12; ++i) aw2[13] ^= aw2[i];
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_alienware_aw920h(aw2, sizeof(aw2), &r));
    memcpy(aw2, aw, sizeof(aw2));
    aw2[0] = 0x00u; aw2[1] = 0x80u; /* idle dongle answer */
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_alienware_aw920h(aw2, sizeof(aw2), &r));
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_alienware_aw920h(aw, 13, &r));

    /* ---- 6. Feature 05 15 status: link, charging, full, asleep ---- */
    octans_proto_build_sprime_pm1(req);
    ASSERT_EQ_INT(0x05, req[0]);
    ASSERT_EQ_INT(0x15, req[1]);
    ASSERT_EQ_INT(0x01, req[4]);
    ASSERT_EQ_INT(0x00, req[31]);
    memset(rep, 0, sizeof(rep));
    rep[0] = 0x05u; rep[1] = 0x15u; rep[9] = 76u; rep[10] = 1u; rep[12] = 0u;
    octans_reading_init(&r);
    r.conn = OCTANS_CONN_WIRED;
    ASSERT_EQ_INT(1, octans_proto_parse_sprime_pm1(rep, 32, &r));
    ASSERT_EQ_INT(76, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    octans_reading_init(&r);
    r.conn = OCTANS_CONN_DONGLE_24G;
    ASSERT_EQ_INT(1, octans_proto_parse_sprime_pm1(rep, 32, &r));
    ASSERT_EQ_INT(1, r.asleep);
    rep[12] = 1u; rep[10] = 0u; rep[9] = 40u;
    octans_reading_init(&r);
    r.conn = OCTANS_CONN_DONGLE_24G;
    ASSERT_EQ_INT(1, octans_proto_parse_sprime_pm1(rep, 32, &r));
    ASSERT_EQ_INT(40, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    rep[11] = 1u;
    octans_reading_init(&r);
    r.conn = OCTANS_CONN_DONGLE_24G;
    ASSERT_EQ_INT(1, octans_proto_parse_sprime_pm1(rep, 32, &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);
    rep[9] = 101u; rep[11] = 0u;
    octans_reading_init(&r);
    r.conn = OCTANS_CONN_DONGLE_24G;
    ASSERT_EQ_INT(0, octans_proto_parse_sprime_pm1(rep, 32, &r));
    rep[9] = 40u; rep[1] = 0x14u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_sprime_pm1(rep, 32, &r));
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_sprime_pm1(rep, 12, &r));

    /* ---- 7. Base-station frames: status, battery, refused command, UI fallback ---- */
    octans_proto_build_astro_legacy(0x7Cu, NULL, 0u, 0, req);
    ASSERT_EQ_INT(0x02, req[0]);
    ASSERT_EQ_INT(0x7C, req[1]);
    static const uint8_t astro_arg[1] = { 0x01u };
    octans_proto_build_astro_legacy(0x72u, astro_arg, 1u, 1, req);
    ASSERT_EQ_INT(0x00, req[0]);
    ASSERT_EQ_INT(0x02, req[1]);
    ASSERT_EQ_INT(0x72, req[2]);
    ASSERT_EQ_INT(0x01, req[3]);
    ASSERT_EQ_INT(0x01, req[4]);
    int docked = -1, astro_linked = -1;
    const uint8_t astro_status[4] = { 0x02u, 0x02u, 0x01u, 0x03u };
    ASSERT_EQ_INT(1, octans_proto_parse_astro_legacy_status(astro_status, sizeof(astro_status),
                                                            &docked, &astro_linked));
    ASSERT_EQ_INT(1, docked);
    ASSERT_EQ_INT(1, astro_linked);
    const uint8_t astro_refused[4] = { 0x02u, 0x01u, 0x01u, 0x00u };
    ASSERT_EQ_INT(0, octans_proto_parse_astro_legacy_status(astro_refused, sizeof(astro_refused),
                                                            &docked, &astro_linked));
    const uint8_t astro_bat[4] = { 0x02u, 0x02u, 0x01u, 0x5Fu };
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_astro_legacy_battery(astro_bat, sizeof(astro_bat), 0, &r));
    ASSERT_EQ_INT(95, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_astro_legacy_battery(astro_bat, sizeof(astro_bat), 1, &r));
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    const uint8_t astro_chg[4] = { 0x02u, 0x02u, 0x01u, 0xDFu };
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_astro_legacy_battery(astro_chg, sizeof(astro_chg), 0, &r));
    ASSERT_EQ_INT(95, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    memset(rep, 0, sizeof(rep));
    rep[0] = 0x02u; rep[1] = 0x02u; rep[2] = 0x10u;
    rep[15] = 0x02u; rep[16] = 0x04u; rep[17] = 0x34u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_astro_legacy_ui(rep, 19, &r));
    ASSERT_EQ_INT(52, r.battery_percent);
    rep[15] = 0x03u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_astro_legacy_ui(rep, 19, &r));
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_astro_legacy_battery(astro_refused, sizeof(astro_refused), 0, &r));

    /* ---- 8. parse_indep dispatch and reused-family frames ---- */
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_indep(hx65, sizeof(hx65), VAR_INDEP_HYPERX_HASTE_OG, &r));
    hx65[1] = 0x51u; hx65[5] = 73u; hx65[6] = 0u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_indep(hx65, sizeof(hx65), VAR_INDEP_HYPERX_HASTE_OG, &r));
    ASSERT_EQ_INT(73, r.battery_percent);
    octans_reading_init(&r);
    r.conn = OCTANS_CONN_DONGLE_24G;
    ASSERT_EQ_INT(1, octans_proto_parse_indep(l7_rx, sizeof(l7_rx), VAR_INDEP_MACHENIKE_L7, &r));
    ASSERT_EQ_INT(64, r.battery_percent);
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_indep(aw, sizeof(aw), VAR_INDEP_ALIENWARE_AW920H, &r));
    ASSERT_EQ_INT(95, r.battery_percent);
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_indep(astro_bat, sizeof(astro_bat), VAR_INDEP_ASTRO_LEGACY, &r));
    ASSERT_EQ_INT(95, r.battery_percent);
    /* CompX 17B GetPower reply on the exact XTRFY receiver. */
    uint8_t compx[17] = { 0x08u, 0x04u, 0, 0, 0, 0x02u, 80u, 0u };
    compx[16] = octans_crc_compx(compx);
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_compx(compx, sizeof(compx), &r));
    ASSERT_EQ_INT(80, r.battery_percent);
}

static void test_exact_receiver_status_readers_batch3(void) {
    octans_proto_reading_t r;
    octans_hid_info_t info;
    uint8_t b8[8], b33[33], b64[64], frame[64];

    /* ---- 1. Exact collections and strict guards ---- */
    memset(&info, 0, sizeof(info));
    info.vid = 0x0DB0u; info.pid = 0x0D4Cu; info.usage_page = 0xFF10u; info.usage = 0x0006u;
    info.interface_num = 1; info.input_len = 7u; info.output_len = 0u;
    ASSERT_EQ_INT((int)VAR_INDEP_MSI_GM41, first_matching_variant_two_pass(&info));
    info.output_len = 7u;
    ASSERT_TRUE(first_matching_variant_two_pass(&info) != (int)VAR_INDEP_MSI_GM41);

    memset(&info, 0, sizeof(info));
    info.vid = 0x291Du; info.pid = 0x385Du; info.usage_page = 0xFF90u; info.usage = 1u;
    info.input_len = 64u; info.output_len = 64u;
    ASSERT_EQ_INT((int)VAR_INDEP_MCHOSE_BLK, first_matching_variant_two_pass(&info));
    info.output_len = 32u;
    ASSERT_TRUE(first_matching_variant_two_pass(&info) != (int)VAR_INDEP_MCHOSE_BLK);

    memset(&info, 0, sizeof(info));
    info.vid = 0x38A6u; info.pid = 0x0001u; info.usage_page = 0xFF90u; info.usage = 1u;
    info.interface_num = 0; info.input_len = 64u; info.output_len = 64u;
    wcscpy(info.product, L"AULA-A7Pro");
    ASSERT_EQ_INT((int)VAR_INDEP_AULA_A7PRO, first_matching_variant_two_pass(&info));
    wcscpy(info.product, L"AULA F87");
    ASSERT_TRUE(first_matching_variant_two_pass(&info) != (int)VAR_INDEP_AULA_A7PRO);

    memset(&info, 0, sizeof(info));
    info.vid = 0x248Au; info.pid = 0xFA02u; info.usage_page = 0x0001u; info.usage = 0u;
    info.interface_num = 0; info.input_len = 33u; info.output_len = 33u;
    ASSERT_EQ_INT((int)VAR_INDEP_NICEBOY_MW400, first_matching_variant_two_pass(&info));
    info.interface_num = 2;
    ASSERT_TRUE(first_matching_variant_two_pass(&info) != (int)VAR_INDEP_NICEBOY_MW400);

    memset(&info, 0, sizeof(info));
    info.vid = 0x1EA7u; info.pid = 0x0066u; info.usage_page = 0xFFB5u; info.usage = 1u;
    info.input_len = 8u; info.output_len = 8u;
    ASSERT_EQ_INT((int)VAR_INDEP_FANTECH_RAIGOR, first_matching_variant_two_pass(&info));
    info.input_len = 64u;
    ASSERT_TRUE(first_matching_variant_two_pass(&info) != (int)VAR_INDEP_FANTECH_RAIGOR);

    memset(&info, 0, sizeof(info));
    info.vid = 0x2DC8u; info.pid = 0x310Bu; info.usage_page = 0xFF7Au; info.usage = 1u;
    info.input_len = 64u; info.output_len = 64u;
    ASSERT_EQ_INT((int)VAR_INDEP_8BITDO_ULT2, first_matching_variant_two_pass(&info));
    info.is_bluetooth = 1;
    ASSERT_TRUE(first_matching_variant_two_pass(&info) != (int)VAR_INDEP_8BITDO_ULT2);

    /* Reused read-only decoders keep their exact-PID rows ahead of wildcards. */
    memset(&info, 0, sizeof(info));
    info.vid = 0x372Eu; info.pid = 0x1033u; info.usage_page = 0xFF00u; info.usage = 1u;
    info.interface_num = 2; info.feature_len = 64u;
    ASSERT_EQ_INT((int)VAR_INDEP_EWEADN_S9, first_matching_variant_two_pass(&info));
    info.pid = 0x1029u;
    ASSERT_EQ_INT((int)VAR_INDEP_EWEADN_S9, first_matching_variant_two_pass(&info));
    info.feature_len = 32u;
    ASSERT_TRUE(first_matching_variant_two_pass(&info) != (int)VAR_INDEP_EWEADN_S9);

    memset(&info, 0, sizeof(info));
    info.vid = 0x3554u; info.pid = 0xF512u; info.usage_page = 0xFF02u; info.usage = 2u;
    info.output_len = 17u; info.input_len = 17u;
    ASSERT_EQ_INT((int)VAR_COMPX_A_OUTPUT, first_matching_variant_two_pass(&info));
    info.pid = 0xF58Au;
    ASSERT_EQ_INT((int)VAR_COMPX_A_OUTPUT, first_matching_variant_two_pass(&info));

    memset(&info, 0, sizeof(info));
    info.vid = 0x320Fu; info.pid = 0x226Fu; info.usage_page = 0xFF1Cu; info.usage = 0x0092u;
    info.input_len = 64u; info.output_len = 64u;
    ASSERT_EQ_INT((int)VAR_INDEP_DELUX_M618, first_matching_variant_two_pass(&info));

    /* ---- 2. Builders ---- */
    octans_proto_build_niceboy_mw400(b33);
    ASSERT_EQ_INT(0x05, b33[0]);
    ASSERT_EQ_INT(0x24, b33[1]);
    ASSERT_EQ_INT(0xFA, b33[2]);
    ASSERT_EQ_INT(0x48, b33[3]);
    for (size_t i = 4; i < sizeof(b33); ++i) ASSERT_EQ_INT(0, b33[i]);

    octans_proto_build_fantech_raigor(b8);
    ASSERT_EQ_INT(0xB5, b8[0]);
    ASSERT_EQ_INT(0x05, b8[1]);
    for (size_t i = 2; i < sizeof(b8); ++i) ASSERT_EQ_INT(0, b8[i]);

    octans_proto_build_8bitdo_ult2(b64);
    ASSERT_EQ_INT(0x81, b64[0]);
    ASSERT_EQ_INT(0x04, b64[1]);
    ASSERT_EQ_INT(0x21, b64[2]);
    ASSERT_EQ_INT(0x01, b64[3]);
    ASSERT_EQ_INT(0x00, b64[4]);
    ASSERT_EQ_INT(0x00, b64[5]);
    ASSERT_EQ_INT(0x06, b64[6]);
    for (size_t i = 7; i < sizeof(b64); ++i) ASSERT_EQ_INT(0, b64[i]);

    /* ---- 3. GM41 passive telemetry ---- */
    uint8_t gm41[7] = { 0xA0u, 100u, 0x07u, 0x00u, 0x94u, 0x00u, 0x94u };
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_msi_gm41(gm41, sizeof(gm41), &r));
    ASSERT_EQ_INT(69, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    ASSERT_EQ_INT(1, r.is_estimated);
    gm41[1] = 200u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_msi_gm41(gm41, sizeof(gm41), &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    gm41[1] = 0u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_msi_gm41(gm41, sizeof(gm41), &r));
    ASSERT_EQ_INT(18, r.battery_percent);
    uint8_t gm41_bad[7];
    static const size_t gm41_guard_idx[2] = { 0u, 2u };
    for (size_t i = 0; i < 2; ++i) {
        memcpy(gm41_bad, gm41, sizeof(gm41_bad));
        gm41_bad[gm41_guard_idx[i]] ^= 1u;
        octans_reading_init(&r);
        ASSERT_EQ_INT(0, octans_proto_parse_msi_gm41(gm41_bad, sizeof(gm41_bad), &r));
    }
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_msi_gm41(gm41, 6u, &r));

    /* ---- 4. BLK headset 55 65 <level> <state> ---- */
    uint8_t blk[64] = { 0x55u, 0x65u, 45u, 0x02u };
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_mchose_blk(blk, sizeof(blk), &r));
    ASSERT_EQ_INT(45, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    blk[3] = 0x03u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_mchose_blk(blk, sizeof(blk), &r));
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    blk[3] = 0x04u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_mchose_blk(blk, sizeof(blk), &r));
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);
    blk[3] = 0x1Au;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_mchose_blk(blk, sizeof(blk), &r));
    ASSERT_EQ_INT(1, r.asleep);
    ASSERT_EQ_INT(OCTANS_PWR_SLEEPING, r.power_state);
    blk[3] = 0x02u; blk[2] = 101u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_mchose_blk(blk, sizeof(blk), &r));
    blk[2] = 45u; blk[3] = 0x07u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_mchose_blk(blk, sizeof(blk), &r));
    blk[3] = 0x02u; blk[0] = 0x54u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_mchose_blk(blk, sizeof(blk), &r));
    blk[0] = 0x55u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_mchose_blk(blk, 63u, &r));

    /* ---- 5. A7Pro 55 65 <level> <power> ---- */
    uint8_t a7[64] = { 0x55u, 0x65u, 70u, 0x02u };
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_aula_a7pro(a7, sizeof(a7), &r));
    ASSERT_EQ_INT(70, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    a7[3] = 0x00u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_aula_a7pro(a7, sizeof(a7), &r));
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    a7[2] = 100u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_aula_a7pro(a7, sizeof(a7), &r));
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);
    a7[2] = 101u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_aula_a7pro(a7, sizeof(a7), &r));
    a7[2] = 70u; a7[3] = 0x01u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_aula_a7pro(a7, sizeof(a7), &r));
    a7[3] = 0x00u; a7[1] = 0x64u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_aula_a7pro(a7, sizeof(a7), &r));
    a7[1] = 0x65u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_aula_a7pro(a7, 63u, &r));

    /* ---- 6. Niceboy 05 xx FA 48 <lo> <hi> <charging> ---- */
    uint8_t nb[33] = { 0x05u, 0x24u, 0xFAu, 0x48u, 0xCAu, 0x03u, 0x00u };
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_niceboy_mw400(nb, sizeof(nb), &r));
    ASSERT_EQ_INT(80, r.battery_percent);
    ASSERT_EQ_INT(4001, r.voltage_mv);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    ASSERT_EQ_INT(1, r.is_estimated);
    nb[6] = 1u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_niceboy_mw400(nb, sizeof(nb), &r));
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    nb[6] = 0u; nb[4] = 0u; nb[5] = 0u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_niceboy_mw400(nb, sizeof(nb), &r));
    ASSERT_EQ_INT(1, r.asleep);
    ASSERT_EQ_INT(OCTANS_PWR_SLEEPING, r.power_state);
    nb[4] = 0xFFu; nb[5] = 0x03u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_niceboy_mw400(nb, sizeof(nb), &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    nb[4] = 0x10u; nb[5] = 0x00u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_niceboy_mw400(nb, sizeof(nb), &r));
    ASSERT_EQ_INT(10, r.battery_percent);
    nb[4] = 0xCAu; nb[5] = 0x03u; nb[3] = 0x47u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_niceboy_mw400(nb, sizeof(nb), &r));
    nb[3] = 0x48u; nb[2] = 0xFBu;
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_niceboy_mw400(nb, sizeof(nb), &r));
    nb[2] = 0xFAu; nb[0] = 0x04u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_niceboy_mw400(nb, sizeof(nb), &r));
    nb[0] = 0x05u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_niceboy_mw400(nb, 6u, &r));

    /* ---- 7. Fantech B5 status page ---- */
    uint8_t fr[8] = { 0xB5u, 0x05u, 0x94u, 0x04u, 0x00u, 0x00u, 63u, 0x00u };
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_fantech_raigor(fr, sizeof(fr), &r));
    ASSERT_EQ_INT(63, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    uint8_t fr_hb[8] = { 0xB5u, 0x67u, 0, 0, 0, 0, 0, 22u };
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_fantech_raigor(fr_hb, sizeof(fr_hb), &r));
    ASSERT_EQ_INT(22, r.battery_percent);
    fr[6] = 101u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_fantech_raigor(fr, sizeof(fr), &r));
    fr[6] = 63u; fr[3] = 0x03u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_fantech_raigor(fr, sizeof(fr), &r));
    fr[3] = 0x04u; fr[0] = 0xB4u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_fantech_raigor(fr, sizeof(fr), &r));
    fr[0] = 0xB5u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_fantech_raigor(fr, 7u, &r));

    /* ---- 8. 8BitDo Ultimate 2 ---- */
    uint8_t u2[64] = { 0x02u, 0x04u, 0x04u, 0x00u, 0x21u, 0x01u, 0x06u };
    u2[18] = 77u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_8bitdo_ult2(u2, sizeof(u2), &r));
    ASSERT_EQ_INT(77, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    ASSERT_EQ_INT(1, r.link_online);
    u2[18] = (uint8_t)(0x80u | 50u);
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_8bitdo_ult2(u2, sizeof(u2), &r));
    ASSERT_EQ_INT(50, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    u2[18] = (uint8_t)(0x80u | 100u);
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_8bitdo_ult2(u2, sizeof(u2), &r));
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    u2[2] = 0xC0u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_8bitdo_ult2(u2, sizeof(u2), &r));
    ASSERT_EQ_INT(1, r.asleep);
    ASSERT_EQ_INT(OCTANS_PWR_SLEEPING, r.power_state);
    u2[2] = 0x04u; u2[18] = 0u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_8bitdo_ult2(u2, sizeof(u2), &r));
    u2[18] = 101u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_8bitdo_ult2(u2, sizeof(u2), &r));
    u2[18] = 77u; u2[4] = 0x20u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_8bitdo_ult2(u2, sizeof(u2), &r));
    u2[4] = 0x21u; u2[1] = 0x05u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_8bitdo_ult2(u2, sizeof(u2), &r));
    u2[1] = 0x04u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_8bitdo_ult2(u2, 18u, &r));

    /* ---- 9. Dispatch through the production parser ---- */
    memset(frame, 0, sizeof(frame));
    frame[0] = 0xA0u; frame[1] = 100u; frame[2] = 0x07u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_indep(frame, sizeof(frame), VAR_INDEP_MSI_GM41, &r));
    ASSERT_EQ_INT(69, r.battery_percent);
    memset(frame, 0, sizeof(frame));
    frame[0] = 0x55u; frame[1] = 0x65u; frame[2] = 55u; frame[3] = 0x03u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_indep(frame, sizeof(frame), VAR_INDEP_MCHOSE_BLK, &r));
    ASSERT_EQ_INT(55, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    octans_reading_init(&r);
    /* state 03 is invalid on the A7Pro decoder */
    ASSERT_EQ_INT(0, octans_proto_parse_indep(frame, sizeof(frame), VAR_INDEP_AULA_A7PRO, &r));
    frame[3] = 0x00u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_indep(frame, sizeof(frame), VAR_INDEP_AULA_A7PRO, &r));
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    memset(frame, 0, sizeof(frame));
    frame[0] = 0x05u; frame[2] = 0xFAu; frame[3] = 0x48u;
    frame[4] = 0xCAu; frame[5] = 0x03u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_indep(frame, sizeof(frame), VAR_INDEP_NICEBOY_MW400, &r));
    ASSERT_EQ_INT(80, r.battery_percent);
    memset(frame, 0, sizeof(frame));
    frame[0] = 0xB5u; frame[1] = 0x05u; frame[2] = 0x94u; frame[3] = 0x04u; frame[6] = 88u;
    octans_reading_init(&r);
    /* 64B input is not the 8B status page */
    ASSERT_EQ_INT(0, octans_proto_parse_indep(frame, sizeof(frame), VAR_INDEP_FANTECH_RAIGOR, &r));
    uint8_t fr2[8];
    memcpy(fr2, frame, sizeof(fr2));
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_indep(fr2, sizeof(fr2), VAR_INDEP_FANTECH_RAIGOR, &r));
    ASSERT_EQ_INT(88, r.battery_percent);
    memset(frame, 0, sizeof(frame));
    frame[0] = 0x02u; frame[1] = 0x04u; frame[4] = 0x21u; frame[5] = 0x01u; frame[18] = 91u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_indep(frame, sizeof(frame), VAR_INDEP_8BITDO_ULT2, &r));
    ASSERT_EQ_INT(91, r.battery_percent);

    /* ---- 10. Two units of the same model must not collapse into one card ---- */
    octans_merge_state_t m;
    octans_device_view_t views[4];
    octans_proto_reading_t pair[2];
    octans_merge_init(&m);
    octans_reading_init(&pair[0]);
    pair[0].valid = 1;
    strcpy(pair[0].stable_id, "std:372e:receiver-a");
    wcscpy(pair[0].brand, L"EWEADN");
    wcscpy(pair[0].name, L"EWEADN S9 Pro");
    pair[0].vid = 0x372Eu; pair[0].pid = 0x1026u;
    pair[0].kind = OCTANS_DEV_MOUSE; pair[0].conn = OCTANS_CONN_DONGLE_24G;
    pair[0].power_state = OCTANS_PWR_DISCHARGING; pair[0].battery_percent = 41;
    octans_reading_init(&pair[1]);
    pair[1] = pair[0];
    strcpy(pair[1].stable_id, "std:372e:receiver-b");
    pair[1].battery_percent = 77;
    octans_merge_apply(&m, pair, 2, 1000ULL);
    size_t nv = octans_merge_export(&m, views, 4);
    ASSERT_EQ_INT(2, (int)nv);
    ASSERT_EQ_INT(41, views[0].battery_percent);
    ASSERT_EQ_INT(77, views[1].battery_percent);

    /* Dual-mode on a single unit still merges into one card and prefers 2.4G. */
    octans_merge_state_t m2;
    octans_merge_init(&m2);
    pair[1].conn = OCTANS_CONN_WIRED;
    pair[1].power_state = OCTANS_PWR_CHARGING;
    pair[1].battery_percent = 42;
    octans_merge_apply(&m2, pair, 2, 1000ULL);
    nv = octans_merge_export(&m2, views, 4);
    ASSERT_EQ_INT(1, (int)nv);
    ASSERT_EQ_INT(OCTANS_CONN_DONGLE_24G, views[0].conn);
}

/* ---------------------------------------------------------------------------
 * Apple AirPods / Beats: BLE proximity advertisement decoding and card merge
 * ------------------------------------------------------------------------- */

static void test_apple_ble_proximity_decode(void) {
    /* AirPods 4 (0x2019): left bud broadcasts, left 100%, right 80%, case 50%, nothing charging. */
    static const uint8_t dual[27] = {
        0x07, 0x19, 0x01, 0x19, 0x20, 0x20, 0x8A, 0x05,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0
    };
    octans_ble_apple_adv_t adv;
    memset(&adv, 0, sizeof(adv));
    ASSERT_EQ_INT(1, octans_ble_parse_apple(dual, sizeof(dual), &adv));
    ASSERT_EQ_INT(0x2019, adv.model);
    ASSERT_EQ_INT(0, adv.single);
    ASSERT_EQ_INT(1, adv.left_broadcasts);
    ASSERT_EQ_INT(100, adv.left);
    ASSERT_EQ_INT(80, adv.right);
    ASSERT_EQ_INT(50, adv.box);
    ASSERT_EQ_INT(0, adv.left_charging);
    ASSERT_EQ_INT(0, adv.right_charging);
    ASSERT_EQ_INT(0, adv.box_charging);

    /* Same nibbles, but the right bud is the one broadcasting: the two sides swap. */
    static const uint8_t mirrored[27] = {
        0x07, 0x19, 0x01, 0x19, 0x20, 0x00, 0x8A, 0x05,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0
    };
    memset(&adv, 0, sizeof(adv));
    ASSERT_EQ_INT(1, octans_ble_parse_apple(mirrored, sizeof(mirrored), &adv));
    ASSERT_EQ_INT(0, adv.left_broadcasts);
    ASSERT_EQ_INT(80, adv.left);
    ASSERT_EQ_INT(100, adv.right);

    /* Charging bits: the broadcasting bud charges, the case reports 50%. */
    static const uint8_t charging[27] = {
        0x07, 0x19, 0x01, 0x19, 0x20, 0x20, 0x8A, 0x15,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0
    };
    memset(&adv, 0, sizeof(adv));
    ASSERT_EQ_INT(1, octans_ble_parse_apple(charging, sizeof(charging), &adv));
    ASSERT_EQ_INT(100, adv.left);
    ASSERT_EQ_INT(1, adv.left_charging);
    ASSERT_EQ_INT(0, adv.right_charging);
    ASSERT_EQ_INT(50, adv.box);
    ASSERT_EQ_INT(0, adv.box_charging);

    /* Byte 7 layout guard: high nibble holds the charging flags, low nibble the case level.
     * 0x03 = case 30 %, nothing charging, the shape a real pair reports while idling. */
    static const uint8_t case_low[27] = {
        0x07, 0x19, 0x01, 0x19, 0x20, 0x20, 0x23, 0x03,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0
    };
    memset(&adv, 0, sizeof(adv));
    ASSERT_EQ_INT(1, octans_ble_parse_apple(case_low, sizeof(case_low), &adv));
    ASSERT_EQ_INT(30, adv.left);
    ASSERT_EQ_INT(20, adv.right);
    ASSERT_EQ_INT(30, adv.box);
    ASSERT_EQ_INT(0, adv.left_charging);
    ASSERT_EQ_INT(0, adv.box_charging);

    /* 0x70 = both buds and the case charging, case nibble 0: the pair is charging outside the
     * case and is not answering for the case, so the level stays unknown instead of a false "0 %". */
    static const uint8_t case_silent[27] = {
        0x07, 0x19, 0x01, 0x19, 0x20, 0x20, 0x8A, 0x70,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0
    };
    memset(&adv, 0, sizeof(adv));
    ASSERT_EQ_INT(1, octans_ble_parse_apple(case_silent, sizeof(case_silent), &adv));
    ASSERT_EQ_INT(-1, adv.box);
    ASSERT_EQ_INT(1, adv.left_charging);
    ASSERT_EQ_INT(1, adv.right_charging);

    /* Case charging flag is bit 2 of the flags nibble; 0x43 = case 30 %, case charging. */
    static const uint8_t case_charge[27] = {
        0x07, 0x19, 0x01, 0x19, 0x20, 0x20, 0x8A, 0x43,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0
    };
    memset(&adv, 0, sizeof(adv));
    ASSERT_EQ_INT(1, octans_ble_parse_apple(case_charge, sizeof(case_charge), &adv));
    ASSERT_EQ_INT(30, adv.box);
    ASSERT_EQ_INT(1, adv.box_charging);
    ASSERT_EQ_INT(0, adv.left_charging);

    /* AirPods Max (0x200A) is single-battery: one level, no phantom 0% second bud. */
    static const uint8_t headband[27] = {
        0x07, 0x19, 0x01, 0x0A, 0x20, 0x00, 0x06, 0x18,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0
    };
    memset(&adv, 0, sizeof(adv));
    ASSERT_EQ_INT(1, octans_ble_parse_apple(headband, sizeof(headband), &adv));
    ASSERT_EQ_INT(0x200A, adv.model);
    ASSERT_EQ_INT(1, adv.single);
    ASSERT_EQ_INT(60, adv.left);
    ASSERT_EQ_INT(-1, adv.right);
    ASSERT_EQ_INT(-1, adv.box);
    ASSERT_EQ_INT(1, adv.left_charging);

    /* All-nibble 0xF means unknown: nothing usable, so the report is rejected. */
    static const uint8_t unknown[27] = {
        0x07, 0x19, 0x01, 0x19, 0x20, 0x20, 0xFF, 0x0F,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0
    };
    memset(&adv, 0, sizeof(adv));
    ASSERT_EQ_INT(0, octans_ble_parse_apple(unknown, sizeof(unknown), &adv));

    /* Non-audio Apple product id and truncated payloads must be rejected. */
    static const uint8_t wrong_model[27] = {
        0x07, 0x19, 0x01, 0x34, 0x12, 0x20, 0x8A, 0x05,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0
    };
    ASSERT_EQ_INT(0, octans_ble_parse_apple(wrong_model, sizeof(wrong_model), &adv));
    ASSERT_EQ_INT(0, octans_ble_parse_apple(dual, 26, &adv));
    ASSERT_EQ_INT(0, octans_ble_parse_apple(NULL, 0, &adv));

    /* A preceding continuity TLV must be skipped, not abort the walk. */
    static const uint8_t prefixed[32] = {
        0x0A, 0x03, 0xAA, 0xBB, 0xCC,
        0x07, 0x19, 0x01, 0x19, 0x20, 0x20, 0x8A, 0x05,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0
    };
    memset(&adv, 0, sizeof(adv));
    ASSERT_EQ_INT(1, octans_ble_parse_apple(prefixed, sizeof(prefixed), &adv));
    ASSERT_EQ_INT(0x2019, adv.model);
    ASSERT_EQ_INT(100, adv.left);
}

static void test_apple_model_flags_and_names(void) {
    ASSERT_EQ_INT(1, octans_ble_apple_is_single(0x200A)); /* AirPods Max (Lightning) */
    ASSERT_EQ_INT(1, octans_ble_apple_is_single(0x201F)); /* AirPods Max (USB-C) */
    ASSERT_EQ_INT(1, octans_ble_apple_is_single(0x2017)); /* Beats Studio Pro */
    ASSERT_EQ_INT(1, octans_ble_apple_is_single(0x2006)); /* Beats Solo 3 */
    ASSERT_EQ_INT(0, octans_ble_apple_is_single(0x2019)); /* AirPods 4 */
    ASSERT_EQ_INT(0, octans_ble_apple_is_single(0x201B)); /* AirPods 4 (ANC) */
    ASSERT_EQ_INT(0, octans_ble_apple_is_single(0x2014)); /* AirPods Pro 2 */
    ASSERT_EQ_INT(0, octans_ble_apple_is_single(0x200B)); /* Powerbeats Pro */

    ASSERT_TRUE(wcscmp(octans_apple_model_name(0x2019), L"AirPods 4") == 0);
    ASSERT_TRUE(wcscmp(octans_apple_model_name(0x201B), L"AirPods 4 (ANC)") == 0);
    ASSERT_TRUE(wcscmp(octans_apple_model_name(0x2027), L"AirPods Pro 3") == 0);
    ASSERT_TRUE(octans_apple_model_name(0x1234) == NULL);
}

static void test_apple_adv_selection(void) {
    octans_ble_apple_adv_t list[3];
    memset(list, 0, sizeof(list));
    list[0].addr = 1;
    list[0].rssi = -70;
    list[0].tick_ms = 1000;
    list[0].model = 0x2019;
    list[0].left = 90;
    list[0].right = 80;
    list[0].box = 50;

    list[1].addr = 2;
    list[1].rssi = -55;
    list[1].tick_ms = 2000;
    list[1].model = 0x2019;
    list[1].left = 40;
    list[1].right = -1;
    list[1].box = -1;

    /* Strong winner (15 dB closer) wins, but refuses to splice buds from a conflicting pair. */
    octans_ble_apple_adv_t best;
    memset(&best, 0, sizeof(best));
    ASSERT_EQ_INT(1, octans_apple_pick_best(list, 2, 0x2019, 1, 3000, &best));
    ASSERT_EQ_INT(2, (int)best.addr);
    ASSERT_EQ_INT(40, best.left);
    ASSERT_EQ_INT(-1, best.right);
    ASSERT_EQ_INT(-1, best.box);

    /* Same physical pair rotating its random address (consistent left level) still splices missing parts. */
    octans_ble_apple_adv_t rpa[2];
    memset(rpa, 0, sizeof(rpa));
    rpa[0].addr = 1; rpa[0].rssi = -60; rpa[0].tick_ms = 2000; rpa[0].model = 0x2019;
    rpa[0].left = 80; rpa[0].right = 70; rpa[0].box = 50;
    rpa[1].addr = 2; rpa[1].rssi = -56; rpa[1].tick_ms = 3000; rpa[1].model = 0x2019;
    rpa[1].left = 80; rpa[1].right = -1; rpa[1].box = -1;
    memset(&best, 0, sizeof(best));
    ASSERT_EQ_INT(1, octans_apple_pick_best(rpa, 2, 0x2019, 1, 3500, &best));
    ASSERT_EQ_INT(2, (int)best.addr);
    ASSERT_EQ_INT(80, best.left);
    ASSERT_EQ_INT(70, best.right);
    ASSERT_EQ_INT(50, best.box);

    /* Disjoint partial reports from distinct addresses (zero shared components) must NOT splice. */
    octans_ble_apple_adv_t disjoint[2];
    memset(disjoint, 0, sizeof(disjoint));
    disjoint[0].addr = 20; disjoint[0].rssi = -56; disjoint[0].tick_ms = 3000; disjoint[0].model = 0x2019;
    disjoint[0].left = 20; disjoint[0].right = -1; disjoint[0].box = -1;
    disjoint[1].addr = 21; disjoint[1].rssi = -58; disjoint[1].tick_ms = 2800; disjoint[1].model = 0x2019;
    disjoint[1].left = -1; disjoint[1].right = 80; disjoint[1].box = 70;
    memset(&best, 0, sizeof(best));
    ASSERT_EQ_INT(1, octans_apple_pick_best(disjoint, 2, 0x2019, 1, 3500, &best));
    ASSERT_EQ_INT(20, (int)best.addr);
    ASSERT_EQ_INT(20, best.left);
    ASSERT_EQ_INT(-1, best.right);
    ASSERT_EQ_INT(-1, best.box);

    /* Stale (>60 s old) sibling report must NOT be spliced even if dt <= 10 s against winner. */
    octans_ble_apple_adv_t stale[2];
    memset(stale, 0, sizeof(stale));
    stale[0].addr = 30; stale[0].rssi = -56; stale[0].tick_ms = 9000; stale[0].model = 0x2019;
    stale[0].left = 60; stale[0].right = -1; stale[0].box = -1;
    stale[1].addr = 30; stale[1].rssi = -56; stale[1].tick_ms = 1000; stale[1].model = 0x2019;
    stale[1].left = 60; stale[1].right = 55; stale[1].box = 75;
    memset(&best, 0, sizeof(best));
    ASSERT_EQ_INT(1, octans_apple_pick_best(stale, 2, 0x2019, 1, 65000, &best));
    ASSERT_EQ_INT(60, best.left);
    ASSERT_EQ_INT(-1, best.right);
    ASSERT_EQ_INT(-1, best.box);

    /* Close competing conflicting pairs (RSSI margin < 12 dB) must refuse both instead of misattributing. */
    octans_ble_apple_adv_t comp[2];
    memset(comp, 0, sizeof(comp));
    comp[0].addr = 10; comp[0].rssi = -58; comp[0].tick_ms = 3000; comp[0].model = 0x2019;
    comp[0].left = 90; comp[0].right = 90; comp[0].box = 80;
    comp[1].addr = 11; comp[1].rssi = -60; comp[1].tick_ms = 3100; comp[1].model = 0x2019;
    comp[1].left = 40; comp[1].right = 50; comp[1].box = 20;
    memset(&best, 0, sizeof(best));
    ASSERT_EQ_INT(0, octans_apple_pick_best(comp, 2, 0x2019, 1, 4000, &best));

    /* 60 s connected retention window: 55 s passes, 65 s is discarded. */
    memset(&best, 0, sizeof(best));
    ASSERT_EQ_INT(1, octans_apple_pick_best(&list[0], 1, 0x2019, 1, 56000, &best));
    memset(&best, 0, sizeof(best));
    ASSERT_EQ_INT(0, octans_apple_pick_best(&list[0], 1, 0x2019, 1, 66000, &best));

    /* Another model id must never be paired with this unit. */
    memset(&best, 0, sizeof(best));
    ASSERT_EQ_INT(0, octans_apple_pick_best(list, 2, 0x2014, 1, 3000, &best));

    /* Disconnected unit never accepts advertisements regardless of signal strength. */
    octans_ble_apple_adv_t strong;
    memset(&strong, 0, sizeof(strong));
    strong.addr = 3;
    strong.rssi = -45;
    strong.tick_ms = 2000;
    strong.model = 0x2019;
    strong.left = 50;
    memset(&best, 0, sizeof(best));
    ASSERT_EQ_INT(0, octans_apple_pick_best(&strong, 1, 0x2019, 0, 3000, &best));
    strong.rssi = -85;
    ASSERT_EQ_INT(1, octans_apple_pick_best(&strong, 1, 0x2019, 1, 3000, &best));
    ASSERT_EQ_INT(50, best.left);

    /* Watcher status running helper: only Started (1) counts as running. */
    ASSERT_EQ_INT(0, octans_ble_watcher_status_is_running(0));
    ASSERT_EQ_INT(1, octans_ble_watcher_status_is_running(1));
    ASSERT_EQ_INT(0, octans_ble_watcher_status_is_running(2));
    ASSERT_EQ_INT(0, octans_ble_watcher_status_is_running(3));
    ASSERT_EQ_INT(0, octans_ble_watcher_status_is_running(4));

    /* Ambiguous same-model live-connected units helper. */
    octans_apple_unit_t u2[2];
    memset(u2, 0, sizeof(u2));
    u2[0].pid = 0x2019u; u2[0].connected = 1;
    u2[1].pid = 0x2019u; u2[1].connected = 1;
    ASSERT_EQ_INT(1, octans_apple_unit_pid_is_ambiguous(u2, 2u, 0x2019u));
    u2[1].connected = 0;
    ASSERT_EQ_INT(0, octans_apple_unit_pid_is_ambiguous(u2, 2u, 0x2019u));
    u2[1].connected = 1; u2[1].pid = 0x2014u;
    ASSERT_EQ_INT(0, octans_apple_unit_pid_is_ambiguous(u2, 2u, 0x2019u));
}

static void test_apple_reading_merge(void) {
    octans_proto_reading_t apple;
    octans_reading_init(&apple);
    apple.valid = 1;
    apple.vid = 0x004C;
    apple.pid = 0x2019;
    apple.kind = OCTANS_DEV_EARBUDS;
    apple.conn = OCTANS_CONN_BLUETOOTH;
    apple.power_state = OCTANS_PWR_DISCHARGING;
    apple.battery_percent = 80;
    apple.battery_left = 100;
    apple.battery_right = 80;
    apple.battery_case = 50;
    apple.battery_parts = 1;
    wcscpy(apple.name, L"AirPods 4");
    wcscpy(apple.brand, L"Apple");
    strcpy(apple.stable_id, "bt:001122334455");
    strcpy(apple.source_tag, "apple_ble");

    /* The coarse Windows value shares the same MAC identity; the advertisement must win. */
    octans_proto_reading_t coarse;
    octans_reading_init(&coarse);
    coarse.valid = 1;
    coarse.kind = OCTANS_DEV_EARBUDS;
    coarse.conn = OCTANS_CONN_BLUETOOTH;
    coarse.power_state = OCTANS_PWR_DISCHARGING;
    coarse.battery_percent = 43;
    wcscpy(coarse.name, L"AirPods 4");
    strcpy(coarse.stable_id, "bt:001122334455");
    strcpy(coarse.source_tag, "bt_devpkey");

    octans_proto_reading_t both[2] = {coarse, apple};
    octans_merge_state_t m;
    octans_merge_init(&m);
    octans_merge_apply(&m, both, 2, 1000);

    octans_device_view_t views[4];
    size_t n = octans_merge_export(&m, views, 4);
    ASSERT_EQ_INT(1, (int)n);
    ASSERT_EQ_INT(80, (int)views[0].battery_percent);
    ASSERT_EQ_INT(1, (int)views[0].battery_parts);
    ASSERT_EQ_INT(100, (int)views[0].battery_left);
    ASSERT_EQ_INT(80, (int)views[0].battery_right);
    ASSERT_EQ_INT(50, (int)views[0].battery_case);
    ASSERT_EQ_INT((int)OCTANS_DEV_EARBUDS, (int)views[0].kind);
    ASSERT_EQ_INT((int)OCTANS_CONN_BLUETOOTH, (int)views[0].conn);
    ASSERT_TRUE(wcscmp(views[0].name, L"AirPods 4") == 0);
    ASSERT_TRUE(wcscmp(views[0].brand, L"Apple") == 0);

    /* Reversed arrival order in the same batch must not change the outcome. */
    octans_merge_state_t m2;
    octans_merge_init(&m2);
    octans_proto_reading_t reversed[2] = {apple, coarse};
    octans_merge_apply(&m2, reversed, 2, 1000);
    n = octans_merge_export(&m2, views, 4);
    ASSERT_EQ_INT(1, (int)n);
    ASSERT_EQ_INT(80, (int)views[0].battery_percent);
    ASSERT_EQ_INT(1, (int)views[0].battery_parts);

    /* A single-battery headset keeps the card free of component levels. */
    octans_proto_reading_t max;
    octans_reading_init(&max);
    max.valid = 1;
    max.vid = 0x004C;
    max.pid = 0x200A;
    max.kind = OCTANS_DEV_HEADSET;
    max.conn = OCTANS_CONN_BLUETOOTH;
    max.power_state = OCTANS_PWR_CHARGING;
    max.battery_percent = 60;
    max.battery_parts = 0;
    wcscpy(max.name, L"AirPods Max");
    wcscpy(max.brand, L"Apple");
    strcpy(max.stable_id, "bt:009988776655");
    octans_merge_state_t m3;
    octans_merge_init(&m3);
    octans_merge_apply(&m3, &max, 1, 1000);
    n = octans_merge_export(&m3, views, 4);
    ASSERT_EQ_INT(1, (int)n);
    ASSERT_EQ_INT(60, (int)views[0].battery_percent);
    ASSERT_EQ_INT(0, (int)views[0].battery_parts);
    ASSERT_EQ_INT(-1, (int)views[0].battery_left);
    ASSERT_EQ_INT((int)OCTANS_PWR_CHARGING, (int)views[0].power_state);
}



static void test_merge_pack_coexistence_guards(void) {
    /* 1. 1EA7:0064 keeps priority on VAR_INDEP_INPHIC_M9, while 1EA7:0066 hits Fantech Raigor III. */
    octans_hid_info_t info = {0};
    info.vid = 0x1EA7u;
    info.pid = 0x0064u;
    info.usage_page = 0xFFB5u;
    info.usage = 0x0001u;
    info.input_len = 8u;
    info.output_len = 8u;
    ASSERT_EQ_INT((int)VAR_INDEP_INPHIC_M9, first_matching_variant_two_pass(&info));
    info.pid = 0x0066u;
    ASSERT_EQ_INT((int)VAR_INDEP_FANTECH_RAIGOR, first_matching_variant_two_pass(&info));

    /* 2. 38EE:000C (V9 Dash Pro) & 38EE:000F (8K Receiver) keep exact match; unverified PIDs rejected. */
    memset(&info, 0, sizeof(info));
    info.vid = 0x38EEu;
    info.pid = 0x000Cu;
    info.usage_page = 0xFF1Cu;
    info.usage = 0x0092u;
    info.input_len = 64u;
    info.output_len = 64u;
    info.interface_num = 1;
    uint16_t matched_pid = 0u;
    for (int pass = 0; pass < 2 && matched_pid == 0u; ++pass) {
        for (size_t i = 0; i < g_protocols_count; ++i) {
            int is_wild = (octans_dec16(g_protocols[i].pid, 2u) == 0xFFFFu);
            if (is_wild != pass) continue;
            if (octans_proto_matches_iface(&g_protocols[i], &info)) {
                matched_pid = octans_dec16(g_protocols[i].pid, 2u);
                ASSERT_EQ_INT((int)VAR_INDEP_HECATE_MOUSE_04, (int)g_protocols[i].variant);
                break;
            }
        }
    }
    ASSERT_EQ_INT(0x000Cu, matched_pid);
    info.pid = 0x000Fu;
    wcscpy(info.product, L"Akko 8K Receiver");
    ASSERT_EQ_INT((int)VAR_INDEP_HECATE_MOUSE_04, first_matching_variant_two_pass(&info));
    info.pid = 0x0010u;
    wcscpy(info.product, L"Dash V9 Pro");
    ASSERT_EQ_INT(-1, first_matching_variant_two_pass(&info));
    info.pid = 0x9999u;
    ASSERT_EQ_INT(-1, first_matching_variant_two_pass(&info));

    /* 3. 38A6:0030 (AULA G9) and 38A6:0001 (AULA A7Pro) stay strictly isolated. */
    memset(&info, 0, sizeof(info));
    info.vid = 0x38A6u;
    info.pid = 0x0030u;
    info.usage_page = 0xFFABu;
    info.usage = 0x0000u;
    info.interface_num = 3;
    info.input_len = 64u;
    ASSERT_EQ_INT((int)VAR_INDEP_AULA_G9, first_matching_variant_two_pass(&info));
    memset(&info, 0, sizeof(info));
    info.vid = 0x38A6u;
    info.pid = 0x0001u;
    info.usage_page = 0xFF90u;
    info.usage = 0x0001u;
    info.interface_num = 0;
    info.input_len = 64u;
    info.output_len = 64u;
    wcscpy(info.product, L"AULA-A7Pro");
    ASSERT_EQ_INT((int)VAR_INDEP_AULA_A7PRO, first_matching_variant_two_pass(&info));

    /* 4. 36F9:AA20 (Crociris X7) and 36F9:C001 (XIBERIA K03S Wireless 7.1) do not collide. */
    memset(&info, 0, sizeof(info));
    info.vid = 0x36F9u;
    info.pid = 0xAA20u;
    info.usage_page = 0xFF0Au;
    info.usage = 0x0001u;
    info.interface_num = 2;
    info.input_len = 64u;
    info.output_len = 64u;
    ASSERT_EQ_INT((int)VAR_INDEP_CROCIRIS_X7, first_matching_variant_two_pass(&info));
    memset(&info, 0, sizeof(info));
    info.vid = 0x36F9u;
    info.pid = 0xC001u;
    info.usage_page = 0xFF90u;
    info.usage = 0x0001u;
    info.interface_num = 0;
    info.input_len = 64u;
    info.output_len = 64u;
    wcscpy(info.product, L"XIBERIA K03S Wireless 7.1");
    ASSERT_EQ_INT((int)VAR_INDEP_XIBERIA_K03S_BLK, first_matching_variant_two_pass(&info));
}

static void test_keychron_k3pro_beacon(void) {
    /* Keychron K Pro / Q Pro BT battery beacon (VAR_KB_KEYCHRON_BEACON).
     * Wire protocol from github.com/bkovacev/keychron-macos firmware/src/battery_report.{c,h}
     * (GPL-2.0): unassigned Consumer-page usages 0x0300+pct (discharging) / 0x0380+pct
     * (charging), beacon on the BT consumer collection (Report ID 0x0A), release 0x0000.
     * Frame shapes verified on the live K3 Pro: BT consumer rid 0x0A, 7B input reports. */
    octans_proto_reading_t r;

    /* 1. Discharging beacon 45% (rid-prefixed 7B frame as Windows ReadFile returns) */
    const uint8_t frame_disch45[7] = {0x0Au, 0x2Du, 0x03u, 0x00u, 0x00u, 0x00u, 0x00u};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_keychron_beacon(frame_disch45, sizeof(frame_disch45),
                                                        VAR_KB_KEYCHRON_BEACON, &r));
    ASSERT_EQ_INT(45, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    ASSERT_EQ_INT(1, r.valid);

    /* 2. Charging beacon 63% (0x0380 + 63 = 0x03BF) */
    const uint8_t frame_chg63[7] = {0x0Au, 0xBFu, 0x03u, 0x00u, 0x00u, 0x00u, 0x00u};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_keychron_beacon(frame_chg63, sizeof(frame_chg63),
                                                        VAR_KB_KEYCHRON_BEACON, &r));
    ASSERT_EQ_INT(63, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    /* 3. Charging full 100% (0x0380 + 100 = 0x03E4) */
    const uint8_t frame_full[7] = {0x0Au, 0xE4u, 0x03u, 0x00u, 0x00u, 0x00u, 0x00u};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_keychron_beacon(frame_full, sizeof(frame_full),
                                                        VAR_KB_KEYCHRON_BEACON, &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);

    /* 4. Beacon in a later slot (first slot zero, second carries the level) */
    const uint8_t frame_slot1[7] = {0x0Au, 0x00u, 0x00u, 0x64u, 0x03u, 0x00u, 0x00u};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_keychron_beacon(frame_slot1, sizeof(frame_slot1),
                                                        VAR_KB_KEYCHRON_BEACON, &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);

    /* 5. Payload-only form (report id stripped by the HID stack) */
    const uint8_t frame_norid[4] = {0x2Du, 0x03u, 0x00u, 0x00u};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_keychron_beacon(frame_norid, sizeof(frame_norid),
                                                        VAR_KB_KEYCHRON_BEACON, &r));
    ASSERT_EQ_INT(45, r.battery_percent);

    /* 6. Doubly-prefixed form (leading 0x00 + 0x0A, seen on some stacks) */
    const uint8_t frame_dblr[5] = {0x00u, 0x0Au, 0x2Du, 0x03u, 0x00u};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_keychron_beacon(frame_dblr, sizeof(frame_dblr),
                                                        VAR_KB_KEYCHRON_BEACON, &r));
    ASSERT_EQ_INT(45, r.battery_percent);

    /* 7. Release frame (all-zero slots ~20 ms after each beacon): never a reading */
    const uint8_t frame_release[7] = {0x0Au, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u};
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_keychron_beacon(frame_release, sizeof(frame_release),
                                                        VAR_KB_KEYCHRON_BEACON, &r));
    ASSERT_EQ_INT(0, r.valid);

    /* 8. Real media keys (Play/Pause 0xCD, AC Search 0x021F) must never parse as battery */
    const uint8_t frame_media[7] = {0x0Au, 0xCDu, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u};
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_keychron_beacon(frame_media, sizeof(frame_media),
                                                        VAR_KB_KEYCHRON_BEACON, &r));
    const uint8_t frame_media2[7] = {0x0Au, 0x1Fu, 0x02u, 0x00u, 0x00u, 0x00u, 0x00u};
    ASSERT_EQ_INT(0, octans_proto_parse_keychron_beacon(frame_media2, sizeof(frame_media2),
                                                        VAR_KB_KEYCHRON_BEACON, &r));

    /* 9. Range edges: pct 0 (0x0300/0x0380) rejected (never show a fake 0%),
     *    pct 101 out of range (0x0365/0x03E5) rejected, unassigned 0x03FF rejected. */
    const uint8_t frame_zero_d[7] = {0x0Au, 0x00u, 0x03u, 0x00u, 0x00u, 0x00u, 0x00u};
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_keychron_beacon(frame_zero_d, sizeof(frame_zero_d),
                                                        VAR_KB_KEYCHRON_BEACON, &r));
    const uint8_t frame_zero_c[7] = {0x0Au, 0x80u, 0x03u, 0x00u, 0x00u, 0x00u, 0x00u};
    ASSERT_EQ_INT(0, octans_proto_parse_keychron_beacon(frame_zero_c, sizeof(frame_zero_c),
                                                        VAR_KB_KEYCHRON_BEACON, &r));
    const uint8_t frame_over_d[7] = {0x0Au, 0x65u, 0x03u, 0x00u, 0x00u, 0x00u, 0x00u};
    ASSERT_EQ_INT(0, octans_proto_parse_keychron_beacon(frame_over_d, sizeof(frame_over_d),
                                                        VAR_KB_KEYCHRON_BEACON, &r));
    const uint8_t frame_over_c[7] = {0x0Au, 0xE5u, 0x03u, 0x00u, 0x00u, 0x00u, 0x00u};
    ASSERT_EQ_INT(0, octans_proto_parse_keychron_beacon(frame_over_c, sizeof(frame_over_c),
                                                        VAR_KB_KEYCHRON_BEACON, &r));
    const uint8_t frame_max[7] = {0x0Au, 0xFFu, 0x03u, 0x00u, 0x00u, 0x00u, 0x00u};
    ASSERT_EQ_INT(0, octans_proto_parse_keychron_beacon(frame_max, sizeof(frame_max),
                                                        VAR_KB_KEYCHRON_BEACON, &r));

    /* 10. Malformed frames */
    const uint8_t frame_short[2] = {0x0Au, 0x2Du};
    ASSERT_EQ_INT(0, octans_proto_parse_keychron_beacon(frame_short, sizeof(frame_short),
                                                        VAR_KB_KEYCHRON_BEACON, &r));
    ASSERT_EQ_INT(0, octans_proto_parse_keychron_beacon(NULL, 0u, VAR_KB_KEYCHRON_BEACON, &r));
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_keychron_beacon(frame_disch45, sizeof(frame_disch45),
                                                        VAR_KB_VIA_RAW, &r));
    ASSERT_EQ_INT(0, r.valid);

    /* 11. Interface matching on the real K3 Pro topology (3434:0233 BT consumer collection,
     *     UP 000C:0001, rid 0x0A, 7B, not system-exclusive). Both the exact and the wildcard
     *     Keychron beacon rows match, and NOTHING else does. */
    octans_hid_info_t info;
    memset(&info, 0, sizeof(info));
    info.vid = 0x3434u; info.pid = 0x0233u;
    info.usage_page = 0x000Cu; info.usage = 0x0001u;
    info.input_len = 7u; info.is_bluetooth = 1;
    wcscpy(info.product, L"Keyboard");
    int first = -1, hits = 0, non_beacon = 0;
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (octans_proto_matches_iface(&g_protocols[i], &info)) {
            if (first < 0) first = (int)g_protocols[i].variant;
            ++hits;
            if (g_protocols[i].variant != VAR_KB_KEYCHRON_BEACON) ++non_beacon;
        }
    }
    ASSERT_EQ_INT((int)VAR_KB_KEYCHRON_BEACON, first);
    ASSERT_EQ_INT(0, non_beacon);
    ASSERT_TRUE(hits >= 2); /* exact K3 Pro row + K Pro series wildcard */

    /* 12. Negative: the wired consumer sibling (same VID:PID/usage, rid 0x04, usage cap
     *     0x02A0 on the USB interface) must never match - Bluetooth only. */
    info.is_bluetooth = 0;
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (g_protocols[i].variant == VAR_KB_KEYCHRON_BEACON) {
            ASSERT_EQ_INT(0, octans_proto_matches_iface(&g_protocols[i], &info));
        }
    }

    /* 13. Negative: system-exclusive BT consumer collection is unusable for passive reads. */
    info.is_bluetooth = 1; info.is_system_exclusive = 1;
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (g_protocols[i].variant == VAR_KB_KEYCHRON_BEACON) {
            ASSERT_EQ_INT(0, octans_proto_matches_iface(&g_protocols[i], &info));
        }
    }
    info.is_system_exclusive = 0;

    /* 14. Negative: too-short input collection (n < 3 payload bytes). */
    info.input_len = 2u;
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (g_protocols[i].variant == VAR_KB_KEYCHRON_BEACON) {
            ASSERT_EQ_INT(0, octans_proto_matches_iface(&g_protocols[i], &info));
        }
    }
    info.input_len = 7u;

    /* 15. Zero collision: legacy VAR_KB_KEYCHRON feature rows (MI=4, 2.4G/wired PIDs) must
     *     not fire on the BT consumer collection, and the wildcard VIA battery row
     *     (FF60:0061) must not match either. */
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (g_protocols[i].variant == VAR_KB_KEYCHRON ||
            g_protocols[i].variant == VAR_KB_VIA_RAW) {
            ASSERT_EQ_INT(0, octans_proto_matches_iface(&g_protocols[i], &info));
        }
    }

    /* 16. Other VIDs sharing the consumer collection stay untouched (Dareu 260D wildcard). */
    info.vid = 0x260Du;
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (g_protocols[i].variant == VAR_KB_KEYCHRON_BEACON) {
            ASSERT_EQ_INT(0, octans_proto_matches_iface(&g_protocols[i], &info));
        }
    }
    info.vid = 0x3434u;
}

static void test_v212_issues_batch(void) {
    octans_proto_reading_t r;
    octans_hid_info_t info;
    const proto_entry_t *matched = NULL;

    /* 1. #134 Razer Nari Ultimate (1532:051A held until verified 051A capture) + BSV2_2020 64B Feature & offline guard */
    memset(&info, 0, sizeof(info));
    info.vid = 0x1532u; info.pid = 0x051Au; info.interface_num = 5;
    info.usage_page = 0xFF00u; info.usage = 0x0001u;
    info.input_len = 64u; info.output_len = 64u; info.feature_len = 64u;
    ASSERT_TRUE(first_matching_variant_info(&info) != (int)VAR_RAZER_BSV2_2020);
    ASSERT_EQ_INT(0, octans_proto_skip_generic(0x1532u, 0x051Au));

    memset(&info, 0, sizeof(info));
    info.vid = 0x1532u; info.pid = 0x0528u; info.interface_num = 5;
    info.usage_page = 0xFF00u; info.usage = 0x0001u;
    info.input_len = 64u; info.output_len = 64u; info.feature_len = 0u;
    ASSERT_TRUE(first_matching_variant_info(&info) != (int)VAR_RAZER_BSV2_2020);
    info.feature_len = 32u;
    ASSERT_TRUE(first_matching_variant_info(&info) != (int)VAR_RAZER_BSV2_2020);
    info.feature_len = 64u;
    matched = NULL;
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (octans_proto_matches_iface(&g_protocols[i], &info)) {
            matched = &g_protocols[i];
            break;
        }
    }
    ASSERT_TRUE(matched != NULL);
    ASSERT_EQ_INT((int)VAR_RAZER_BSV2_2020, (int)matched->variant);

    uint8_t nari_resp[64] = {
        0xFF, 0x0F, 0x05, 0xFE, 0x12, 0x04, 0x1F, 0x08,
        0x05, 0x03, 0x05, 0x02, 0x0D, 0xE0, 0x1E
    };
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_razer_bsv2_2020(nari_resp, sizeof(nari_resp), &r));
    ASSERT_EQ_INT(30, r.battery_percent);
    ASSERT_EQ_INT(3552, (int)r.voltage_mv);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);

    uint8_t nari_off[64] = {0xFF, 0x0F, 0x05, 0xFE, 0x12, 0x04, 0x1F, 0x08, 0x05, 0x03, 0x05, 0x00, 0x00, 0x00, 0x00};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_razer_bsv2_2020(nari_off, sizeof(nari_off), &r));
    ASSERT_EQ_INT(1, r.offline);
    ASSERT_EQ_INT(-1, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_OFFLINE, r.power_state);

    /* 2. #129 GameSir G7 Pro (3537:6701 MI=01 FFF0:0040 -> VAR_INDEP_GAMESIR_C2) */
    memset(&info, 0, sizeof(info));
    info.vid = 0x3537u; info.pid = 0x6701u; info.interface_num = 1;
    info.usage_page = 0xFFF0u; info.usage = 0x0040u;
    info.input_len = 64u; info.output_len = 64u; info.feature_len = 0u;
    matched = NULL;
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (octans_proto_matches_iface(&g_protocols[i], &info)) {
            matched = &g_protocols[i];
            break;
        }
    }
    ASSERT_TRUE(matched != NULL);
    ASSERT_EQ_INT((int)VAR_INDEP_GAMESIR_C2, (int)matched->variant);
    ASSERT_EQ_INT(0, strcmp(matched->name, "GameSir G7 Pro"));
    info.feature_len = 64u;
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));
    info.feature_len = 0u; info.input_len = 32u;
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));

    uint8_t g7p[64] = {0};
    g7p[0] = 0x12u; g7p[1] = 0x01u; g7p[35] = 1u; g7p[36] = 74u;
    octans_reading_init(&r);
    r.vid = 0x3537u; r.pid = 0x6701u;
    ASSERT_EQ_INT(1, octans_proto_parse_gamesir_c2(g7p, sizeof(g7p), &r));
    ASSERT_EQ_INT(74, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    g7p[35] = 0u; g7p[36] = 85u;
    octans_reading_init(&r);
    r.vid = 0x3537u; r.pid = 0x6701u;
    ASSERT_EQ_INT(1, octans_proto_parse_gamesir_c2(g7p, sizeof(g7p), &r));
    ASSERT_EQ_INT(85, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    g7p[36] = 101u;
    ASSERT_EQ_INT(0, octans_proto_parse_gamesir_c2(g7p, sizeof(g7p), &r));
    g7p[36] = 85u;
    ASSERT_EQ_INT(0, octans_proto_parse_gamesir_c2(g7p, 63u, &r));

    /* 3. #132 KZZI K98 (258A wired PIDs skipped + CX 3554:FA09 helper) */
    ASSERT_EQ_INT(1, octans_proto_skip_generic(0x258Au, 0x0195u));
    ASSERT_EQ_INT(1, octans_proto_skip_generic(0x258Au, 0x01C8u));
    ASSERT_EQ_INT(1, octans_proto_skip_generic(0x258Au, 0x027Du));
    memset(&info, 0, sizeof(info));
    info.vid = 0x3554u; info.pid = 0xFA09u;
    wcscpy(info.manufacturer, L"CX");
    wcscpy(info.product, L"2.4G Wireless Receiver");
    ASSERT_EQ_INT(1, octans_proto_is_cx_fa09_receiver(&info));
    info.interface_num = 1;
    info.input_len = 20u; info.output_len = 20u;
    info.usage_page = 0xFF02u; info.usage = 2u;
    ASSERT_TRUE(octans_proto_cx_fa09_uses_interrupt_write(&info));
    uint8_t k98_query[20];
    const uint8_t k98_expected[20] = {0x13, 0x4A, 0x01, [19] = 0x5E};
    octans_proto_build_mchose_by_wireless(k98_query);
    ASSERT_EQ_INT(0, memcmp(k98_query, k98_expected, sizeof(k98_query)));
    info.interface_num = 0;
    ASSERT_TRUE(!octans_proto_cx_fa09_uses_interrupt_write(&info));
    info.interface_num = 1;
    info.is_bluetooth = 1;
    ASSERT_TRUE(!octans_proto_cx_fa09_uses_interrupt_write(&info));
    info.is_bluetooth = 0;
    info.is_system_exclusive = 1;
    ASSERT_TRUE(!octans_proto_cx_fa09_uses_interrupt_write(&info));
    info.is_system_exclusive = 0;
    info.usage_page = 0xFF04u;
    ASSERT_TRUE(!octans_proto_cx_fa09_uses_interrupt_write(&info));
    info.usage_page = 0xFF02u;
    info.feature_len = 8u;
    ASSERT_TRUE(!octans_proto_cx_fa09_uses_interrupt_write(&info));
    info.feature_len = 0u;
    wcscpy(info.product, L"Other Dongle");
    ASSERT_EQ_INT(0, octans_proto_is_cx_fa09_receiver(&info));
    wcscpy(info.product, L"2.4G Wireless Receiver");
    info.vid = 0x3555u;
    ASSERT_EQ_INT(0, octans_proto_is_cx_fa09_receiver(&info));

    /* 4. #131 ATK A87 ULTRA / Bytech W8K passive bubble & dongle connect parsers */
    const uint8_t bubble_disch[4] = {0xFEu, 0x05u, 0x48u, 0x00u};
    const uint8_t bubble_chg[5] = {0x09u, 0xFEu, 0x05u, 0x55u, 0x10u};
    const uint8_t bubble_full[4] = {0xFEu, 0x05u, 0x64u, 0x01u};
    const uint8_t bubble_bad_lvl[4] = {0xFEu, 0x05u, 101u, 0x00u};
    const uint8_t bubble_bad_cmd[4] = {0xFDu, 0x05u, 0x48u, 0x00u};
    const uint8_t bubble_bad_param[4] = {0xFEu, 0x07u, 0x48u, 0x00u};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_bytech_w8k_bubble(bubble_disch, sizeof(bubble_disch), &r));
    ASSERT_EQ_INT(72, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_bytech_w8k_bubble(bubble_chg, sizeof(bubble_chg), &r));
    ASSERT_EQ_INT(85, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_bytech_w8k_bubble(bubble_full, sizeof(bubble_full), &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);
    ASSERT_EQ_INT(0, octans_proto_parse_bytech_w8k_bubble(bubble_bad_lvl, sizeof(bubble_bad_lvl), &r));
    ASSERT_EQ_INT(0, octans_proto_parse_bytech_w8k_bubble(bubble_bad_cmd, sizeof(bubble_bad_cmd), &r));
    ASSERT_EQ_INT(0, octans_proto_parse_bytech_w8k_bubble(bubble_bad_param, sizeof(bubble_bad_param), &r));

    const uint8_t evt_disc[19] = {0x0Au, 0x00u, 0x00u, 0x00u, 0x02u, 0x00u};
    const uint8_t evt_conn_rid[20] = {0x09u, 0x0Au, 0x00u, 0x00u, 0x00u, 0x02u, 0x01u};
    const uint8_t evt_bad_cmd[19] = {0x0Bu, 0x00u, 0x00u, 0x00u, 0x02u, 0x01u};
    const uint8_t evt_bad_sub[19] = {0x0Au, 0x00u, 0x00u, 0x00u, 0x01u, 0x01u};
    int conn = -1;
    ASSERT_EQ_INT(1, octans_proto_parse_bytech_w8k_dongle_event(evt_disc, sizeof(evt_disc), &conn));
    ASSERT_EQ_INT(0, conn);
    conn = -1;
    ASSERT_EQ_INT(1, octans_proto_parse_bytech_w8k_dongle_event(evt_conn_rid, sizeof(evt_conn_rid), &conn));
    ASSERT_EQ_INT(1, conn);
    ASSERT_EQ_INT(0, octans_proto_parse_bytech_w8k_dongle_event(evt_bad_cmd, sizeof(evt_bad_cmd), &conn));
    ASSERT_EQ_INT(0, octans_proto_parse_bytech_w8k_dongle_event(evt_bad_sub, sizeof(evt_bad_sub), &conn));
    {
        octans_merge_state_t w8k_m;
        octans_proto_reading_t w8k_r;
        octans_device_view_t w8k_views[4];
        size_t w8k_n;
        octans_merge_init(&w8k_m);
        octans_reading_init(&w8k_r);
        w8k_r.valid = 1;
        strcpy(w8k_r.stable_id, "w8k:test");
        wcscpy(w8k_r.brand, L"ATK");
        wcscpy(w8k_r.name, L"ATK A87 Ultra");
        w8k_r.vid = 0x373Bu;
        w8k_r.pid = 0x1242u;
        w8k_r.kind = OCTANS_DEV_KEYBOARD;
        w8k_r.conn = OCTANS_CONN_DONGLE_24G;
        w8k_r.power_state = OCTANS_PWR_DISCHARGING;
        w8k_r.battery_percent = 18;
        w8k_r.cached_reading = 0u;
        octans_merge_apply(&w8k_m, &w8k_r, 1u, 1000ULL);
        w8k_n = octans_merge_export(&w8k_m, w8k_views, 4u);
        ASSERT_EQ_INT(1, (int)w8k_n);
        ASSERT_EQ_INT(18, w8k_views[0].battery_percent);
        ASSERT_TRUE(w8k_views[0].updated_ms == 1000ULL);

        w8k_r.cached_reading = 1u;
        octans_merge_apply(&w8k_m, &w8k_r, 1u, 310000ULL);
        w8k_n = octans_merge_export(&w8k_m, w8k_views, 4u);
        ASSERT_EQ_INT(1, (int)w8k_n);
        ASSERT_EQ_INT(18, w8k_views[0].battery_percent);
        ASSERT_TRUE(w8k_views[0].updated_ms == 1000ULL);

        ASSERT_TRUE(w8k_views[0].cached_reading);
        w8k_r.cached_reading = 0u;
        w8k_r.battery_percent = 17;
        octans_merge_apply(&w8k_m, &w8k_r, 1u, 325000ULL);
        w8k_n = octans_merge_export(&w8k_m, w8k_views, 4u);
        ASSERT_EQ_INT(1, (int)w8k_n);
        ASSERT_EQ_INT(17, w8k_views[0].battery_percent);
        ASSERT_TRUE(w8k_views[0].updated_ms == 325000ULL);
    }

    /* 5. #64 Valkyrie VK75 (05AC:024F MI=03 FF60:0061 -> VAR_INDEP_LANGTU_20) & clamp >100 */
    memset(&info, 0, sizeof(info));
    info.vid = 0x05ACu; info.pid = 0x024Fu; info.interface_num = 3;
    info.usage_page = 0xFF60u; info.usage = 0x0061u;
    info.input_len = 33u; info.output_len = 33u; info.feature_len = 0u;
    wcscpy(info.product, L"VK 75 Wireless Receiver");
    ASSERT_EQ_INT((int)VAR_INDEP_LANGTU_20, first_matching_variant_info(&info));

    uint8_t vk_rep[33] = {0x00u, 0x20u, 0x01u, 0x00u, 100u};
    octans_reading_init(&r);
    wcscpy(r.brand, L"Valkyrie");
    ASSERT_EQ_INT(1, octans_proto_parse_indep(vk_rep, sizeof(vk_rep), VAR_INDEP_LANGTU_20, &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    vk_rep[4] = 105u;
    octans_reading_init(&r);
    wcscpy(r.brand, L"Valkyrie");
    ASSERT_EQ_INT(1, octans_proto_parse_indep(vk_rep, sizeof(vk_rep), VAR_INDEP_LANGTU_20, &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_indep(vk_rep, sizeof(vk_rep), VAR_INDEP_LANGTU_20, &r));

    /* 6. #57 XINMENG M87 Pro V2 (2.4G only: 05AC:024F MI=03 "2.4G Dongle"; driver polls mode==2 only) */
    memset(&info, 0, sizeof(info));
    info.vid = 0x05ACu; info.pid = 0x024Fu; info.interface_num = 3;
    info.usage_page = 0xFF60u; info.usage = 0x0061u;
    info.input_len = 33u; info.output_len = 33u; info.feature_len = 0u;
    wcscpy(info.product, L"2.4G Dongle");
    matched = NULL;
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (octans_proto_matches_iface(&g_protocols[i], &info)) {
            matched = &g_protocols[i];
            break;
        }
    }
    ASSERT_TRUE(matched != NULL);
    ASSERT_EQ_INT((int)VAR_INDEP_LANGTU_20, (int)matched->variant);
    ASSERT_EQ_INT(0, strcmp(matched->brand, "XINMENG"));
    ASSERT_EQ_INT(0, strcmp(matched->name, "XINMENG M87 Pro V2"));
    ASSERT_TRUE((matched->flags & PROTO_F_FORCE_NAME) != 0u);
    /* Negative: MI_04 65B sibling collection (issue_57.txt [10]) must not match */
    info.interface_num = 4; info.input_len = 65u; info.output_len = 65u;
    ASSERT_TRUE(first_matching_variant_info(&info) != VAR_INDEP_LANGTU_20);

    /* Negative: wired 0C45:8006 must never match XINMENG (official driver checks mode == 2 only) */
    memset(&info, 0, sizeof(info));
    info.vid = 0x0C45u; info.pid = 0x8006u; info.interface_num = 0;
    info.usage_page = 0xFF60u; info.usage = 0x0061u;
    info.input_len = 33u; info.output_len = 33u; info.feature_len = 0u;
    const wchar_t *wired_xm_prods[3] = {L"M87 keyboard", L"YZ87", L"LT95PRO-USB"};
    for (size_t k = 0; k < 3u; ++k) {
        wcscpy(info.product, wired_xm_prods[k]);
        for (size_t i = 0; i < g_protocols_count; ++i) {
            if (octans_proto_matches_iface(&g_protocols[i], &info)) {
                ASSERT_TRUE(strcmp(g_protocols[i].brand, "XINMENG") != 0);
            }
        }
    }

    uint8_t xm_rep[33] = {0x00u, 0x20u, 0x01u, 0x00u, 80u};
    octans_reading_init(&r);
    wcscpy(r.brand, L"XINMENG");
    ASSERT_EQ_INT(1, octans_proto_parse_indep(xm_rep, sizeof(xm_rep), VAR_INDEP_LANGTU_20, &r));
    ASSERT_EQ_INT(80, r.battery_percent);
    xm_rep[4] = 105u;
    octans_reading_init(&r);
    wcscpy(r.brand, L"XINMENG");
    ASSERT_EQ_INT(1, octans_proto_parse_indep(xm_rep, sizeof(xm_rep), VAR_INDEP_LANGTU_20, &r));
    ASSERT_EQ_INT(100, r.battery_percent);
}

static void test_hi75_wired_no_flicker_and_k98_nibble(void) {
    octans_hid_info_t info;
    octans_proto_reading_t r;

    /* 1. #138 LEOBOG HI75 / AULA F99 wired 258A:010C (ShowPower=0) must never receive SetFeature(0x87) */
    const wchar_t *no_power_prods[3] = {L"LEOBOG Hi75", L"Hi75 Keyboard", L"AULA F99"};
    for (size_t k = 0; k < 3u; ++k) {
        memset(&info, 0, sizeof(info));
        info.vid = 0x258Au; info.pid = 0x010Cu;
        info.usage_page = 0xFF00u; info.usage = 0x0001u;
        info.feature_len = 520u;
        wcscpy(info.product, no_power_prods[k]);
        ASSERT_EQ_INT(1, octans_proto_skip_generic_iface(&info));
        ASSERT_EQ_INT(-1, first_matching_variant_info(&info));
    }

    memset(&info, 0, sizeof(info));
    info.vid = 0x258Au; info.pid = 0x010Cu;
    info.usage_page = 0xFF00u; info.usage = 0x0001u;
    info.feature_len = 520u;
    wcscpy(info.manufacturer, L"LEOBOG");
    wcscpy(info.product, L"Gaming Keyboard");
    ASSERT_EQ_INT(1, octans_proto_skip_generic_iface(&info));
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));

    /* Preserve real MCHOSE BY wired keyboards (exact & blank-descriptor 0x010C) and RK M87 */
    memset(&info, 0, sizeof(info));
    info.vid = 0x258Au; info.pid = 0x010Cu;
    info.usage_page = 0xFF00u; info.usage = 0x0001u;
    info.feature_len = 520u;
    wcscpy(info.product, L"MCHOSE G75");
    ASSERT_EQ_INT(0, octans_proto_skip_generic_iface(&info));
    ASSERT_EQ_INT((int)VAR_KB_MCHOSE_BY, first_matching_variant_info(&info));

    info.product[0] = L'\0';
    ASSERT_EQ_INT(0, octans_proto_skip_generic_iface(&info));
    ASSERT_EQ_INT((int)VAR_KB_MCHOSE_BY, first_matching_variant_info(&info));

    info.pid = 0x01B9u;
    wcscpy(info.manufacturer, L"AULA");
    wcscpy(info.product, L"MCHOSE Keyboard");
    ASSERT_EQ_INT(0, octans_proto_skip_generic_iface(&info));
    ASSERT_EQ_INT((int)VAR_KB_MCHOSE_BY, first_matching_variant_info(&info));

    info.pid = 0x01A2u; info.usage_page = 0xFF02u;
    wcscpy(info.manufacturer, L"Royal Kludge");
    wcscpy(info.product, L"RK M87");
    ASSERT_EQ_INT(0, octans_proto_skip_generic_iface(&info));
    ASSERT_EQ_INT((int)VAR_KB_MCHOSE_BY, first_matching_variant_info(&info));

    /* Exact wired 258A keyboards must never enter dead_wired_258a_groups even if wildcard pass 1 runs.
     * 258A:010C shares its PID with ShowPower=0 boards, but those are rejected in
     * octans_proto_matches_iface(); a blank/exact 010C unit keeps backoff instead of forever-mute. */
    memset(&info, 0, sizeof(info));
    info.vid = 0x258Au; info.usage_page = 0xFF00u; info.usage = 0x0001u; info.feature_len = 520u;
    info.pid = 0x010Cu;
    ASSERT_EQ_INT((int)VAR_KB_MCHOSE_BY, first_matching_variant_info(&info));
    ASSERT_EQ_INT(0, octans_proto_should_mute_failed_wired_258a(&info, NULL, 0u));
    wcscpy(info.product, L"AULA F99");
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));
    ASSERT_EQ_INT(1, octans_proto_should_mute_failed_wired_258a(&info, NULL, 0u));
    info.product[0] = L'\0';
    info.pid = 0x9999u;
    ASSERT_EQ_INT(1, octans_proto_should_mute_failed_wired_258a(&info, NULL, 0u));
    info.pid = 0x01B9u;
    ASSERT_EQ_INT(0, octans_proto_should_mute_failed_wired_258a(&info, NULL, 0u));
    info.pid = 0x01BBu;
    ASSERT_EQ_INT(0, octans_proto_should_mute_failed_wired_258a(&info, NULL, 0u));
    info.usage_page = 0xFF02u; info.usage = 0x0000u;
    info.pid = 0x01A2u;
    ASSERT_EQ_INT(0, octans_proto_should_mute_failed_wired_258a(&info, NULL, 0u));
    info.pid = 0x024Eu;
    ASSERT_EQ_INT(0, octans_proto_should_mute_failed_wired_258a(&info, NULL, 0u));

    /* Two-collection sibling test: failing wildcard pass 1 on sibling FF02 must not mute 01B9 group */
    octans_hid_info_t grp[2];
    memset(grp, 0, sizeof(grp));
    grp[0].vid = 0x258Au; grp[0].pid = 0x01B9u;
    grp[0].usage_page = 0xFF00u; grp[0].usage = 0x0001u; grp[0].feature_len = 520u;
    strcpy(grp[0].group_key, "258a:01b9@port1");
    grp[1] = grp[0];
    grp[1].usage_page = 0xFF02u; grp[1].usage = 0x0000u;
    ASSERT_EQ_INT(0, octans_proto_should_mute_failed_wired_258a(&grp[1], grp, 2u));

    grp[0].pid = 0x010Cu; grp[1].pid = 0x010Cu;
    strcpy(grp[0].group_key, "258a:010c@port1");
    strcpy(grp[1].group_key, "258a:010c@port1");
    ASSERT_EQ_INT(0, octans_proto_should_mute_failed_wired_258a(&grp[1], grp, 2u));
    wcscpy(grp[1].product, L"AULA F99 Pro");
    ASSERT_EQ_INT(1, octans_proto_should_mute_failed_wired_258a(&grp[1], grp, 2u));
    grp[1].product[0] = L'\0';

    grp[0].pid = 0x9999u; grp[1].pid = 0x9999u;
    strcpy(grp[0].group_key, "258a:9999@port1");
    strcpy(grp[1].group_key, "258a:9999@port1");
    ASSERT_EQ_INT(1, octans_proto_should_mute_failed_wired_258a(&grp[1], grp, 2u));

    /* #138: after an anonymous 010C failure avoid a second identical command.
     * A named sibling or another viable endpoint must retain its own chance. */
    grp[0].pid = grp[1].pid = 0x010C;
    strcpy(grp[0].group_key, "010c@a");
    strcpy(grp[1].group_key, "010c@a");
    grp[1].feature_len = 6;
    ASSERT_TRUE(octans_proto_should_mute_failed_wired_258a(grp, grp, 2));
    wcscpy(grp[0].manufacturer, L"BY Tech");
    wcscpy(grp[0].product, L"Gaming Keyboard");
    ASSERT_TRUE(octans_proto_should_mute_failed_wired_258a(grp, grp, 2));
    ASSERT_EQ_INT(VAR_KB_MCHOSE_BY, first_matching_variant_info(grp));
    wcscpy(grp[1].product, L"MCHOSE G75");
    ASSERT_TRUE(!octans_proto_should_mute_failed_wired_258a(grp, grp, 2));
    strcpy(grp[1].group_key, "010c@b");
    ASSERT_TRUE(octans_proto_should_mute_failed_wired_258a(grp, grp, 2));
    strcpy(grp[1].group_key, "010c@a");
    grp[1].product[0] = 0;
    grp[1].feature_len = 520;
    ASSERT_TRUE(!octans_proto_should_mute_failed_wired_258a(grp, grp, 2));
    uint8_t psd[520] = {6,0x82,1,0,1,0,6,0,3,0,0,0,0,0xA2};
    ASSERT_TRUE(octans_proto_hi75_psd(psd, sizeof(psd)));
    ASSERT_TRUE(!octans_proto_hi75_psd(psd, sizeof(psd)-1));
    psd[13] = 0xA3;
    ASSERT_TRUE(octans_proto_hi75_psd(psd, sizeof(psd)));
    psd[13] = 0x9B;
    ASSERT_TRUE(octans_proto_hi75_psd(psd, sizeof(psd)));
    for (size_t b = 0; b < 14; ++b) {
        psd[b] ^= 1;
        ASSERT_TRUE(!octans_proto_hi75_psd(psd, sizeof(psd)));
        psd[b] ^= 1;
    }

    /* 2. #132 KZZI V2.6 low-nibble length mask in octans_proto_parse_mchose_by */
    uint8_t passive[20] = {0x13,0x4A,1,0,2,0x4B};
    passive[19] = 0xAB;
    octans_reading_init(&r);
    ASSERT_TRUE(octans_proto_k98_report(passive, sizeof(passive), &r));
    ASSERT_EQ_INT(75, r.battery_percent);
    ASSERT_TRUE(!octans_proto_k98_report(passive, 19, &r));
    passive[19] = 0;
    ASSERT_TRUE(!octans_proto_k98_report(passive, 20, &r));
    passive[5] = 0;
    passive[19] = 0x60;
    ASSERT_TRUE(!octans_proto_k98_report(passive, 20, &r));
    uint8_t k98_ok[20] = {0x13u, 0x4Au, 0x01u, 0x00u, 0x12u, 0x58u, 0x00u,
                          0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xC8u};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_mchose_by(k98_ok, sizeof(k98_ok), 0, &r));
    ASSERT_EQ_INT(88, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);

    uint8_t k98_short[20] = {0x13u, 0x4Au, 0x01u, 0x00u, 0x11u, 0x58u, 0x00u,
                             0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xC7u};
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_mchose_by(k98_short, sizeof(k98_short), 0, &r));

    uint8_t k98_long[20] = {0x13u, 0x4Au, 0x01u, 0x00u, 0x1Fu, 0x58u, 0x00u,
                            0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xD5u};
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_mchose_by(k98_long, sizeof(k98_long), 0, &r));

    /* 3. Regression goldens (v2.1.5 breakage): F99 Pro 2.4G + G75 paths stay matched.
     * BY rows must survive the probe order ahead of 0xFFFF wildcards. */
    ASSERT_EQ_INT((int)VAR_KB_MCHOSE_BY, first_matching_variant(0x3554u, 0xFA09u, 0xFF02u, 0x0002u, 1));
    ASSERT_EQ_INT((int)VAR_KB_MCHOSE_BY, first_matching_variant(0x3554u, 0xFA09u, 0xFF04u, 0x0000u, 1));
    ASSERT_EQ_INT((int)VAR_KB_MCHOSE_GLW, first_matching_variant(0x3837u, 0x2021u, 0x0001u, 0x0000u, 1));
    ASSERT_EQ_INT((int)VAR_KB_MCHOSE_GLW, first_matching_variant(0x3837u, 0x3033u, 0xFF31u, 0x0074u, 1));
    ASSERT_EQ_INT((int)VAR_KB_MCHOSE_GLW, first_matching_variant(0x3837u, 0x2020u, 0x0001u, 0x0000u, 1));
    ASSERT_EQ_INT((int)VAR_KB_MCHOSE_GLW, first_matching_variant(0x3837u, 0x200Eu, 0x0001u, 0x0000u, 1));
    /* Blank-descriptor wired 258A:010C (G75-class) keeps the BY exact row; F99-signature wired stays rejected. */
    memset(&info, 0, sizeof(info));
    info.vid = 0x258Au; info.pid = 0x010Cu;
    info.usage_page = 0xFF00u; info.usage = 0x0001u; info.feature_len = 520u;
    ASSERT_EQ_INT((int)VAR_KB_MCHOSE_BY, first_matching_variant_info(&info));
    wcscpy(info.product, L"AULA F99");
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));
}

/* ---- PR #137: Razer DeathAdder V3 Pro / LANGTU L99 / HyperX Cloud Flight ---- */
static void test_dav3_langtu_and_cloud_flight(void) {
    octans_proto_reading_t r;
    octans_hid_info_t info;
    uint8_t st = 0, val = 0;

    /* 1. Razer 90-byte reply must echo the transaction id we sent. */
    uint8_t rz91[91];
    memset(rz91, 0, sizeof(rz91));
    rz91[0] = 0x00u; rz91[1] = 0x02u; rz91[2] = 0x1Fu;   /* report id, status OK, tx */
    rz91[6] = 0x02u; rz91[7] = 0x07u; rz91[8] = 0x80u;   /* data size, class, cmd */
    rz91[10] = 0xABu;                                     /* raw level 171 -> 67% */
    ASSERT_EQ_INT(1, octans_proto_parse_razer90_tx(rz91, sizeof(rz91), 0x80u, 0x1Fu, &st, &val));
    ASSERT_EQ_INT(0x02, st);
    ASSERT_EQ_INT(0xAB, val);

    uint8_t rz_push[91];
    memcpy(rz_push, rz91, sizeof(rz_push));
    rz_push[2] = 0x1Cu; /* unsolicited receiver push */
    ASSERT_EQ_INT(0, octans_proto_parse_razer90_tx(rz_push, sizeof(rz_push), 0x80u, 0x1Fu, &st, &val));
    ASSERT_EQ_INT(0, octans_proto_parse_razer90_tx(rz_push, sizeof(rz_push), 0x80u, 0xFFu, &st, &val));
    ASSERT_EQ_INT(1, octans_proto_parse_razer90(rz_push, sizeof(rz_push), 0x80u, &st, &val));

    uint8_t rz_ff[91];
    memcpy(rz_ff, rz91, sizeof(rz_ff));
    rz_ff[2] = 0xFFu;
    ASSERT_EQ_INT(1, octans_proto_parse_razer90_tx(rz_ff, sizeof(rz_ff), 0x80u, 0xFFu, &st, &val));

    /* 2. Exact Razer rows: 00B6 cabled, 00B7 receiver. */
    memset(&info, 0, sizeof(info));
    info.vid = 0x1532u; info.pid = 0x00B7u; info.usage_page = 0x0001u; info.usage = 0x0002u;
    info.input_len = 9u; info.feature_len = 91u; info.is_system_exclusive = 1;
    int var_rz = -1, conn_rz = -1;
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (octans_proto_matches_iface(&g_protocols[i], &info)) {
            var_rz = (int)g_protocols[i].variant;
            conn_rz = (int)g_protocols[i].conn;
            break;
        }
    }
    ASSERT_EQ_INT((int)VAR_RAZER90_MOUSE, var_rz);
    ASSERT_EQ_INT((int)OCTANS_CONN_DONGLE_24G, conn_rz);

    info.pid = 0x00B6u;
    conn_rz = -1;
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (octans_proto_matches_iface(&g_protocols[i], &info)) {
            conn_rz = (int)g_protocols[i].conn;
            break;
        }
    }
    ASSERT_EQ_INT((int)OCTANS_CONN_WIRED, conn_rz);

    /* 3. Semico AA55: p[4] must echo 0x0E, p[6] is the link, p[7] the charge flag. */
    const uint8_t sem_real[15] = {0x00, 0xAA, 0x55, 0xCC, 0x33, 0x0E, 0x00, 0x00, 0x00,
                                  0x1A, 0x2C, 0xB0, 0x02, 0x00, 0x08}; /* captured: keyboard off */
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_semico_aa55(sem_real, sizeof(sem_real), &r));
    ASSERT_EQ_INT(1, r.offline);
    ASSERT_EQ_INT(-1, r.battery_percent);
    /* The echoed VID:PID 1A2C:B002 names ASCII LANGTU L99 behind the shared dongle. */
    ASSERT_EQ_INT(0, wcscmp(r.name, L"LANGTU L99"));
    ASSERT_EQ_INT(0, wcscmp(r.brand, L"LANGTU"));

    const uint8_t sem_24g_chg[9] = {0xAA, 0x55, 0xCC, 0x33, 0x0E, 0x61, 0x01, 0x01, 0x00};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_semico_aa55(sem_24g_chg, sizeof(sem_24g_chg), &r));
    ASSERT_EQ_INT(97, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    const uint8_t sem_24g_dis[9] = {0xAA, 0x55, 0xCC, 0x33, 0x0E, 0x50, 0x01, 0x00, 0x00};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_semico_aa55(sem_24g_dis, sizeof(sem_24g_dis), &r));
    ASSERT_EQ_INT(80, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);

    const uint8_t sem_usb[9] = {0xAA, 0x55, 0xCC, 0x33, 0x0E, 0x64, 0x03, 0x00, 0x00};
    octans_reading_init(&r);
    r.conn = OCTANS_CONN_DONGLE_24G;
    ASSERT_EQ_INT(1, octans_proto_parse_semico_aa55(sem_usb, sizeof(sem_usb), &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);
    ASSERT_EQ_INT((int)OCTANS_CONN_DONGLE_24G, (int)r.conn);

    /* Concurrent 2.4G receiver (8FFF reporting link=3) + direct USB wired (B002) must merge
     * into a single 2.4G charging card rather than splitting into two wired cards. */
    octans_merge_state_t ms;
    octans_merge_init(&ms);
    const uint8_t sem_l99_usb_chg[15] = {0x00, 0xAA, 0x55, 0xCC, 0x33, 0x0E, 0x50, 0x03, 0x00,
                                         0x1A, 0x2C, 0xB0, 0x02, 0x00, 0x08};
    octans_proto_reading_t batch[2];
    octans_reading_init(&batch[0]);
    batch[0].vid = 0x1A2Cu; batch[0].pid = 0x8FFFu;
    batch[0].kind = OCTANS_DEV_KEYBOARD; batch[0].conn = OCTANS_CONN_DONGLE_24G;
    wcscpy(batch[0].brand, L"AJAZZ"); wcscpy(batch[0].name, L"AJAZZ AK820 Max/Plus");
    strcpy(batch[0].stable_id, "1a2c:8fff@port1");
    ASSERT_EQ_INT(1, octans_proto_parse_semico_aa55(sem_l99_usb_chg, sizeof(sem_l99_usb_chg), &batch[0]));

    octans_reading_init(&batch[1]);
    batch[1].vid = 0x1A2Cu; batch[1].pid = 0xB002u;
    batch[1].kind = OCTANS_DEV_KEYBOARD; batch[1].conn = OCTANS_CONN_WIRED;
    wcscpy(batch[1].brand, L"LANGTU"); wcscpy(batch[1].name, L"LANGTU L99 (Wired)");
    strcpy(batch[1].stable_id, "1a2c:b002@port2");
    ASSERT_EQ_INT(1, octans_proto_parse_semico_aa55(sem_l99_usb_chg, sizeof(sem_l99_usb_chg), &batch[1]));

    octans_merge_apply(&ms, batch, 2u, 1000ULL);
    octans_device_view_t views[4];
    size_t vc = octans_merge_export(&ms, views, 4u);
    ASSERT_EQ_INT(1, (int)vc);
    ASSERT_EQ_INT((int)OCTANS_CONN_DONGLE_24G, (int)views[0].conn);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, views[0].power_state);
    ASSERT_EQ_INT(80, views[0].battery_percent);
    ASSERT_EQ_INT(0, wcscmp(views[0].name, L"LANGTU L99"));

    const uint8_t sem_other_cmd[9] = {0xAA, 0x55, 0xCC, 0x33, 0x07, 0x50, 0x01, 0x00, 0x00};
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_semico_aa55(sem_other_cmd, sizeof(sem_other_cmd), &r));

    /* Shared 1A2C:8FFF safety: non-L99 frames (other PID, wrong VID, or short frame) must keep
     * original device brand/name untouched so AJAZZ AK820 Max/Plus is never overwritten. */
    const uint8_t sem_ajazz[14] = {0xAA, 0x55, 0xCC, 0x33, 0x0E, 0x50, 0x01, 0x00,
                                   0x1A, 0x2C, 0x12, 0x34, 0x00, 0x08};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_semico_aa55(sem_ajazz, sizeof(sem_ajazz), &r));
    ASSERT_EQ_INT(0, r.name[0]);
    ASSERT_EQ_INT(0, r.brand[0]);

    const uint8_t sem_wrong_vid[14] = {0xAA, 0x55, 0xCC, 0x33, 0x0E, 0x50, 0x01, 0x00,
                                       0x12, 0x34, 0xB0, 0x02, 0x00, 0x08};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_semico_aa55(sem_wrong_vid, sizeof(sem_wrong_vid), &r));
    ASSERT_EQ_INT(0, r.name[0]);
    ASSERT_EQ_INT(0, r.brand[0]);

    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_semico_aa55(sem_24g_dis, sizeof(sem_24g_dis), &r));
    ASSERT_EQ_INT(0, r.name[0]);
    ASSERT_EQ_INT(0, r.brand[0]);

    /* 4. Semico guard: only the 64/65-byte vendor collection is ever probed. */
    memset(&info, 0, sizeof(info));
    info.vid = 0x1A2Cu; info.pid = 0x8FFFu; info.usage_page = 0xFF02u; info.usage = 0x0002u;
    info.interface_num = 0; info.input_len = 65u; info.output_len = 65u;
    int var_lt = -1;
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (octans_proto_matches_iface(&g_protocols[i], &info)) { var_lt = (int)g_protocols[i].variant; break; }
    }
    ASSERT_EQ_INT((int)VAR_KB_SEMICO_AA55, var_lt);

    info.input_len = 8u; info.output_len = 0u; /* sibling keyboard collection */
    int semico_hit = 0;
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (octans_proto_matches_iface(&g_protocols[i], &info) &&
            g_protocols[i].variant == VAR_KB_SEMICO_AA55) { semico_hit = 1; break; }
    }
    ASSERT_EQ_INT(0, semico_hit);

    const proto_entry_t *e_sem = NULL;
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (octans_dec16(g_protocols[i].vid, 1u) == 0x1A2Cu &&
            octans_dec16(g_protocols[i].pid, 2u) == 0x8FFFu) { e_sem = &g_protocols[i]; break; }
    }
    ASSERT_TRUE(e_sem != NULL);
    info.input_len = 66u; info.output_len = 66u; info.feature_len = 0u;
    ASSERT_EQ_INT(0, octans_proto_matches_iface(e_sem, &info));
    ASSERT_EQ_INT(0, octans_proto_query_iface_ex(e_sem, &info, NULL, 0u, 0u, 0, &r));
    info.input_len = 65u; info.output_len = 65u; info.feature_len = 1u;
    ASSERT_EQ_INT(0, octans_proto_matches_iface(e_sem, &info));
    ASSERT_EQ_INT(0, octans_proto_query_iface_ex(e_sem, &info, NULL, 0u, 0u, 0, &r));

    memset(&info, 0, sizeof(info));
    info.vid = 0x1A2Cu; info.pid = 0xB002u; info.usage_page = 0xFF02u; info.usage = 0x0002u;
    info.input_len = 65u; info.output_len = 65u;
    int conn_lt = -1;
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (octans_proto_matches_iface(&g_protocols[i], &info)) { conn_lt = (int)g_protocols[i].conn; break; }
    }
    ASSERT_EQ_INT((int)OCTANS_CONN_WIRED, conn_lt);

    info.pid = 0xB807u;
    conn_lt = -1;
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (octans_proto_matches_iface(&g_protocols[i], &info)) { conn_lt = (int)g_protocols[i].conn; break; }
    }
    ASSERT_EQ_INT((int)OCTANS_CONN_WIRED, conn_lt);

    /* 5. HyperX Cloud Flight: report id 0x21 required, 15/20-byte answers. */
    uint8_t hxf15[15] = {0x21, 0xFF, 0x05, 0x0E, 0xD8};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_hyperx(hxf15, sizeof(hxf15), VAR_HX_FLIGHT, &r));
    ASSERT_EQ_INT(55, r.battery_percent);

    /* Captured from the real 0951:1723 dongle: 3880 mV, NGENUITY renders 75%. */
    uint8_t hxf_live[20] = {0x21, 0xFF, 0x05, 0x0F, 0x28};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_hyperx(hxf_live, sizeof(hxf_live), VAR_HX_FLIGHT, &r));
    ASSERT_EQ_INT(75, r.battery_percent);
    ASSERT_EQ_INT(3880, r.voltage_mv);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);

    uint8_t hxf_bad_rid[20] = {0x22, 0xFF, 0x05, 0x0E, 0xD8};
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_hyperx(hxf_bad_rid, sizeof(hxf_bad_rid), VAR_HX_FLIGHT, &r));

    uint8_t hxf_chg[20] = {0x21, 0xFF, 0x05, 0x10, 0xC8}; /* 4296 mV */
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_hyperx(hxf_chg, sizeof(hxf_chg), VAR_HX_FLIGHT, &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    uint8_t hxf_full[20] = {0x21, 0xFF, 0x05, 0x10, 0x0B}; /* 4107 mV: topped off */
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_hyperx(hxf_full, sizeof(hxf_full), VAR_HX_FLIGHT, &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);

    uint8_t hxf_zero[20] = {0x21, 0xFF, 0x05, 0x00, 0x00};
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_hyperx(hxf_zero, sizeof(hxf_zero), VAR_HX_FLIGHT, &r));

    /* 6. Cloud Flight collection guard: only Usage 0x0303 with 20/20 claims the row. */
    memset(&info, 0, sizeof(info));
    info.vid = 0x0951u; info.pid = 0x1723u; info.interface_num = 3;
    info.usage_page = 0xFF90u; info.usage = 0x0303u; info.input_len = 20u; info.output_len = 20u;
    int var_hx = -1;
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (octans_proto_matches_iface(&g_protocols[i], &info)) { var_hx = (int)g_protocols[i].variant; break; }
    }
    ASSERT_EQ_INT((int)VAR_HX_FLIGHT, var_hx);

    const uint16_t bad_up[3] = { 0xFF00u, 0xFFC0u, 0x000Cu };
    const uint16_t bad_u[3]  = { 0x0001u, 0x0001u, 0x0001u };
    const uint16_t bad_in[3] = { 64u, 2u, 5u };
    const uint16_t bad_out[3] = { 64u, 0u, 0u };
    for (int k = 0; k < 3; ++k) {
        memset(&info, 0, sizeof(info));
        info.vid = 0x0951u; info.pid = 0x1723u; info.interface_num = 3;
        info.usage_page = bad_up[k]; info.usage = bad_u[k];
        info.input_len = bad_in[k]; info.output_len = bad_out[k];
        int hit = 0;
        for (size_t i = 0; i < g_protocols_count; ++i) {
            if (octans_proto_matches_iface(&g_protocols[i], &info) &&
                g_protocols[i].variant == VAR_HX_FLIGHT) { hit = 1; break; }
        }
        ASSERT_EQ_INT(0, hit);
    }
}

static void test_misiom_m720_and_atk_a9pro(void) {
    octans_proto_reading_t r;

    /* 1. Misiom O HUB xmosctl protocol (Aries Pro / Alpha Pro / Scorpio) */
    uint8_t req[128];
    octans_misiom_build_request(0x87u, 1, req);
    ASSERT_EQ_INT(23, req[0]);
    ASSERT_EQ_INT(67, req[4]);
    ASSERT_EQ_INT(23, req[8]);
    ASSERT_EQ_INT(0x87, req[12]);
    ASSERT_EQ_INT(1, req[24]);

    const uint8_t misiom_ok[2] = {0x87u, 85u};
    uint8_t control[128] = {0};
    octans_reading_init(&r);
    ASSERT_TRUE(!octans_misiom_parse_battery(control, octans_misiom_reply_size(control, 0), &r));
    ASSERT_EQ_INT(0, r.offline);
    memcpy(control, misiom_ok, sizeof(misiom_ok));
    ASSERT_TRUE(!octans_misiom_parse_battery(control, octans_misiom_reply_size(control, 1), &r));
    ASSERT_TRUE(!octans_misiom_parse_battery(control, octans_misiom_reply_size(control, 129), &r));
    ASSERT_TRUE(octans_misiom_parse_battery(control, octans_misiom_reply_size(control, 0), &r));
    ASSERT_EQ_INT(85, r.battery_percent);
    control[0] = 0x88;
    ASSERT_EQ_INT(0, (int)octans_misiom_reply_size(control, 0));
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_misiom_parse_battery(misiom_ok, sizeof(misiom_ok), &r));
    ASSERT_EQ_INT(85, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);

    const uint8_t misiom_off[2] = {0x00u, 0x00u};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_misiom_parse_battery(misiom_off, sizeof(misiom_off), &r));
    ASSERT_EQ_INT(1, r.offline);
    ASSERT_EQ_INT(OCTANS_PWR_OFFLINE, r.power_state);

    const uint8_t misiom_wait[2] = {0x87u, 0x00u};
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_misiom_parse_battery(misiom_wait, sizeof(misiom_wait), &r));

    const uint8_t misiom_over[2] = {0x87u, 101u};
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_misiom_parse_battery(misiom_over, sizeof(misiom_over), &r));

    int mi = -1;
    const octans_misiom_device_t *md = octans_misiom_match_device_path(
        L"\\\\?\\usb#vid_39a5&pid_3d21&mi_01#7&1234#{6994ad04-93ef-11d0-a3cc-00a0c9223196}\\xmosctl",
        1, &mi);
    ASSERT_TRUE(md != NULL);
    ASSERT_EQ_INT(1, mi);
    ASSERT_EQ_INT(0, strcmp(md->name, "Misiom Aries Pro"));

    md = octans_misiom_match_device_path(
        L"\\\\?\\usb#vid_39a5&pid_3ff1&mi_00#7&1234#{6994ad04-93ef-11d0-a3cc-00a0c9223196}\\xmosctl",
        1, &mi);
    ASSERT_TRUE(md != NULL);
    ASSERT_EQ_INT(0, mi);
    ASSERT_EQ_INT(0, strcmp(md->name, "Misiom Alpha Pro"));

    md = octans_misiom_match_device_path(
        L"\\\\?\\usb#vid_3a95&pid_3ee3&mi_00#7&1234#{50894fa4-9206-4a91-8728-cf6f268f271d}\\Control",
        0, &mi);
    ASSERT_TRUE(md != NULL);
    ASSERT_EQ_INT(0, strcmp(md->name, "Misiom Scorpio Base"));

    md = octans_misiom_match_device_path(
        L"\\\\?\\usb#vid_3206&pid_7015&mi_00#7&abcd#{50894fa4-9206-4a91-8728-cf6f268f271d}\\Control",
        0, &mi);
    ASSERT_TRUE(md != NULL && !strcmp(md->name, "Misiom Scorpio"));
    ASSERT_EQ_INT(0, mi);
    ASSERT_TRUE(!octans_misiom_match_device_path(
        L"\\\\?\\usb#vid_3206&pid_70150&mi_00#7&abcd#{50894fa4-9206-4a91-8728-cf6f268f271d}\\Control",
        0, &mi));
    ASSERT_TRUE(!octans_misiom_match_device_path(
        L"\\\\?\\usb#vid_3206&pid_7015&mi_000#7&abcd#{50894fa4-9206-4a91-8728-cf6f268f271d}\\Control",
        0, &mi));

    /* Wired Aries Pro (39A5:3D23) has no battery and must not match */
    ASSERT_TRUE(octans_misiom_match_device_path(
        L"\\\\?\\usb#vid_39a5&pid_3d23&mi_00#7&1234#{6994ad04-93ef-11d0-a3cc-00a0c9223196}\\xmosctl",
        1, &mi) == NULL);
    /* Missing \xmosctl suffix rejected on AUDIO_INTERFACE pass */
    ASSERT_TRUE(octans_misiom_match_device_path(
        L"\\\\?\\usb#vid_39a5&pid_3d21&mi_01#7&1234#{6994ad04-93ef-11d0-a3cc-00a0c9223196}\\wave",
        1, &mi) == NULL);

    /* 2. Logitech M720 Triathlon duplicate BT fix across rotated bt: IDs & kind inference */
    ASSERT_EQ_INT((int)OCTANS_DEV_MOUSE, (int)octans_bt_infer_kind(L"M720 Triathlon", 0u, 0, 0));

    octans_proto_reading_t m720_bt1;
    octans_reading_init(&m720_bt1);
    m720_bt1.valid = 1;
    m720_bt1.kind = OCTANS_DEV_MOUSE;
    m720_bt1.conn = OCTANS_CONN_BLUETOOTH;
    m720_bt1.power_state = OCTANS_PWR_DISCHARGING;
    m720_bt1.battery_percent = 100;
    wcscpy(m720_bt1.brand, L"Bluetooth");
    wcscpy(m720_bt1.name, L"M720 Triathlon");
    strcpy(m720_bt1.stable_id, "bt:112233445566");

    octans_proto_reading_t m720_hidpp;
    octans_reading_init(&m720_hidpp);
    m720_hidpp.valid = 1;
    m720_hidpp.vid = 0x046Du;
    m720_hidpp.pid = 0xB015u;
    m720_hidpp.kind = OCTANS_DEV_MOUSE;
    m720_hidpp.conn = OCTANS_CONN_BLUETOOTH;
    m720_hidpp.power_state = OCTANS_PWR_DISCHARGING;
    m720_hidpp.battery_percent = 50;
    wcscpy(m720_hidpp.brand, L"Logitech");
    wcscpy(m720_hidpp.name, L"M720 Triathlon Multi-Device Mouse");
    strcpy(m720_hidpp.stable_id, "hidpp:deadbeef");

    octans_merge_state_t ms;
    octans_device_view_t views[8];
    octans_merge_init(&ms);
    /* Tick 1: Windows BT arrives alone -> slot keeps view.id = bt:112233445566 */
    octans_merge_apply(&ms, &m720_bt1, 1, 1000ULL);
    ASSERT_EQ_INT(1, (int)octans_merge_export(&ms, views, 8));
    /* Tick 2: HID++ arrives -> upgrades slot in-place (view.vid=046D, view.id stays bt:112233445566) */
    octans_merge_apply(&ms, &m720_hidpp, 1, 2000ULL);
    ASSERT_EQ_INT(1, (int)octans_merge_export(&ms, views, 8));
    /* Tick 3: HID++ missed for one tick (BT-only poll overwrites last_stable_id) -> vendor identity persists */
    octans_merge_apply(&ms, &m720_bt1, 1, 2500ULL);
    ASSERT_EQ_INT(1, (int)octans_merge_export(&ms, views, 8));
    /* Tick 4: Rotated/alternate Windows BT ID (bt:aabbccddeeff) + HID++ -> STILL 1 card */
    octans_proto_reading_t m720_bt2 = m720_bt1;
    strcpy(m720_bt2.stable_id, "bt:aabbccddeeff");
    octans_proto_reading_t tick3[2] = { m720_hidpp, m720_bt2 };
    octans_merge_apply(&ms, tick3, 2, 3000ULL);
    ASSERT_EQ_INT(1, (int)octans_merge_export(&ms, views, 8));
    /* Tick 5: BT-only rotated poll (bt:111122223333) without HID++ -> STILL 1 card */
    octans_proto_reading_t m720_bt3 = m720_bt1;
    strcpy(m720_bt3.stable_id, "bt:111122223333");
    octans_merge_apply(&ms, &m720_bt3, 1, 3500ULL);
    ASSERT_EQ_INT(1, (int)octans_merge_export(&ms, views, 8));
    ASSERT_EQ_INT(OCTANS_DEV_MOUSE, (int)views[0].kind);
    ASSERT_EQ_INT(0x046Du, (int)views[0].vid);

    /* Reverse arrival order also merges to 1 */
    octans_merge_init(&ms);
    octans_proto_reading_t rev[2] = { m720_bt2, m720_hidpp };
    octans_merge_apply(&ms, rev, 2, 4000ULL);
    ASSERT_EQ_INT(1, (int)octans_merge_export(&ms, views, 8));

    /* #202: B015 reports a 33-byte name in three HID++ fragments. Windows
     * can own the original card before the unit ID or full name is known. */
    octans_merge_init(&ms);
    octans_merge_apply(&ms, &m720_bt1, 1, 1000ULL);
    octans_merge_apply(&ms, &m720_hidpp, 1, 2000ULL);
    octans_proto_reading_t m720_pair[2] = {m720_hidpp, m720_bt1};
    wcscpy(m720_pair[0].name, L"M720 Triathlon M");
    octans_merge_apply(&ms, m720_pair, 2, 3000ULL);
    ASSERT_EQ_INT(1, (int)octans_merge_export(&ms, views, 8));
    ASSERT_EQ_INT(50, views[0].battery_percent);
    ASSERT_TRUE(!strcmp(views[0].id, m720_bt1.stable_id));
    m720_pair[0] = m720_bt1;
    m720_pair[1] = m720_hidpp;
    wcscpy(m720_pair[1].name, L"Logitech Device");
    m720_pair[1].kind = OCTANS_DEV_UNKNOWN;
    strcpy(m720_pair[1].stable_id, "hidpp:046d:b015:slot0");
    octans_merge_apply(&ms, m720_pair, 2, 4000ULL);
    ASSERT_EQ_INT(1, (int)octans_merge_export(&ms, views, 8));
    ASSERT_EQ_INT(50, views[0].battery_percent);
    octans_merge_apply(&ms, &m720_hidpp, 1, 5000ULL);
    ASSERT_EQ_INT(1, (int)octans_merge_export(&ms, views, 8));
    m720_pair[0] = m720_pair[1] = m720_hidpp;
    strcpy(m720_pair[1].stable_id, "hidpp:abba1234");
    octans_merge_apply(&ms, m720_pair, 2, 6000ULL);
    ASSERT_EQ_INT(2, (int)octans_merge_export(&ms, views, 8));

    /* The capture also has an unclassified HID++ reading at reconnect.
     * Exercise a cold start, both ordering choices and a saved Windows alias. */
    octans_proto_reading_t unnamed = m720_hidpp;
    unnamed.kind = OCTANS_DEV_UNKNOWN;
    wcscpy(unnamed.name, L"Logitech Device");
    strcpy(unnamed.stable_id, "hidpp:046d:b015:slot0");
    for (int i = 0; i < 2; ++i) {
        octans_merge_init(&ms);
        octans_merge_set_alias(&ms, m720_bt1.stable_id, L"My M720");
        m720_pair[i] = unnamed;
        m720_pair[1-i] = m720_bt1;
        octans_merge_apply(&ms, m720_pair, 2, 1000ULL);
        ASSERT_EQ_INT(1, (int)octans_merge_export(&ms, views, 8));
        ASSERT_EQ_INT(OCTANS_DEV_MOUSE, views[0].kind);
        ASSERT_EQ_INT(50, views[0].battery_percent);
        if (i == 1) ASSERT_TRUE(!wcscmp(views[0].name, L"My M720"));
        octans_merge_apply(&ms, &m720_hidpp, 1, 2000ULL);
        ASSERT_EQ_INT(1, (int)octans_merge_export(&ms, views, 8));
        if (i == 1) ASSERT_TRUE(!wcscmp(views[0].name, L"My M720"));
    }

    /* Misiom instance-aware stable_id: same physical device (\xmosctl vs fallback GUID) matches; different ports differ */
    char sid1[64], sid2[64], sid3[64];
    octans_misiom_format_stable_id(0x39A5u, 0x3D21u,
        L"\\\\?\\usb#vid_39a5&pid_3d21&mi_01#7&1234&#{6994ad04-93ef-11d0-a3cc-00a0c9223196}\\xmosctl",
        sid1, sizeof(sid1));
    octans_misiom_format_stable_id(0x39A5u, 0x3D21u,
        L"\\\\?\\usb#vid_39a5&pid_3d21&mi_00#7&1234&#{50894fa4-9206-4a91-8728-cf6f268f271d}\\Control",
        sid2, sizeof(sid2));
    octans_misiom_format_stable_id(0x39A5u, 0x3D21u,
        L"\\\\?\\usb#vid_39a5&pid_3d21&mi_01#7&5678&#{6994ad04-93ef-11d0-a3cc-00a0c9223196}\\xmosctl",
        sid3, sizeof(sid3));
    ASSERT_EQ_INT(0, strcmp(sid1, sid2));
    ASSERT_TRUE(strcmp(sid1, sid3) != 0);

    /* 3. ATK A9 Pro / A9 Pro Max wired table entries & parser fixes */
    octans_hid_info_t info;
    memset(&info, 0, sizeof(info));
    info.vid = 0x373Bu; info.pid = 0x112Du; info.usage_page = 0xFF10u; info.usage = 0x0001u;
    const proto_entry_t *matched = NULL;
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (octans_proto_matches_iface(&g_protocols[i], &info)) { matched = &g_protocols[i]; break; }
    }
    ASSERT_TRUE(matched != NULL);
    ASSERT_EQ_INT((int)VAR_ATK_HOLTEK, (int)matched->variant);
    ASSERT_EQ_INT((int)OCTANS_CONN_WIRED, (int)matched->conn);
    ASSERT_EQ_INT(0, strcmp(matched->name, "ATK A9 Pro (Wired)"));

    info.pid = 0x1147u; info.usage_page = 0xFFA0u; info.usage = 0x0002u;
    matched = NULL;
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (octans_proto_matches_iface(&g_protocols[i], &info)) { matched = &g_protocols[i]; break; }
    }
    ASSERT_TRUE(matched != NULL);
    ASSERT_EQ_INT((int)VAR_ATK_MOUSEINFO, (int)matched->variant);
    ASSERT_EQ_INT((int)OCTANS_CONN_WIRED, (int)matched->conn);
    ASSERT_EQ_INT(0, strcmp(matched->name, "ATK A9 Pro Max (Wired)"));

    /* 0x2151 is A9 Pro DFU bootloader PID in ATK HUB, must NOT be forced as wired A9 Pro Max */
    info.pid = 0x2151u;
    matched = NULL;
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (octans_proto_matches_iface(&g_protocols[i], &info)) { matched = &g_protocols[i]; break; }
    }
    ASSERT_TRUE(matched == NULL || strcmp(matched->name, "ATK A9 Pro Max (Wired)") != 0);

    /* Wired HOLTEK linkStatus (d[9] == 0) must still parse battery instead of sleeping */
    uint8_t ht_wired[16] = {0x00u, 0x82u, 0, 0, 0, 0, 0, 0, 0, (uint8_t)(0x80u | 74u), 0u};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_atk_holtek_ex(ht_wired, sizeof(ht_wired), 1, &r));
    ASSERT_EQ_INT(74, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    ASSERT_EQ_INT(0, r.asleep);

    /* Wireless HOLTEK linkStatus (d[9] == 0) remains sleeping */
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_atk_holtek_ex(ht_wired, sizeof(ht_wired), 0, &r));
    ASSERT_EQ_INT(1, r.asleep);

    /* HECHI MouseInfo sleeping (r[17]==0 && r[19]==0) marks asleep wirelessly, not when wired */
    uint8_t hechi_sleep[24] = {0};
    hechi_sleep[0] = 0x0Bu; hechi_sleep[1] = 0x13u; hechi_sleep[3] = 0x00u; hechi_sleep[17] = 0x01u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_atk_mouseinfo_ex(hechi_sleep, sizeof(hechi_sleep), 0, &r));
    ASSERT_EQ_INT(1, r.asleep);
    ASSERT_EQ_INT(OCTANS_PWR_SLEEPING, r.power_state);
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_atk_mouseinfo_ex(hechi_sleep, sizeof(hechi_sleep), 1, &r));
    ASSERT_EQ_INT(0, r.asleep);
    ASSERT_EQ_INT(1, r.valid);
    ASSERT_EQ_INT(0, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    /* 4. Hello Ganss XS75T / XS98T (helloganss Driver-1.0.0.2: 05AC:024F MI_03 33B -> VAR_INDEP_LANGTU_20) */
    octans_hid_info_t xs;
    memset(&xs, 0, sizeof(xs));
    xs.vid = 0x05ACu; xs.pid = 0x024Fu;
    xs.usage_page = 0xFF60u; xs.usage = 0x0061u;
    xs.interface_num = 3; xs.input_len = 33u; xs.output_len = 33u; xs.feature_len = 0u;
    wcscpy(xs.product, L"XS98T");
    matched = NULL;
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (octans_proto_matches_iface(&g_protocols[i], &xs)) { matched = &g_protocols[i]; break; }
    }
    ASSERT_TRUE(matched != NULL);
    ASSERT_EQ_INT((int)VAR_INDEP_LANGTU_20, (int)matched->variant);
    ASSERT_EQ_INT((int)OCTANS_CONN_DONGLE_24G, (int)matched->conn);
    ASSERT_EQ_INT(0, strcmp(matched->name, "GANSS XS75T / XS98T"));

    wcscpy(xs.product, L"XS75T");
    matched = NULL;
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (octans_proto_matches_iface(&g_protocols[i], &xs)) { matched = &g_protocols[i]; break; }
    }
    ASSERT_TRUE(matched != NULL);
    ASSERT_EQ_INT((int)VAR_INDEP_LANGTU_20, (int)matched->variant);
    ASSERT_EQ_INT(0, strcmp(matched->name, "GANSS XS75T / XS98T"));

    xs.interface_num = 0; xs.feature_len = 65u; xs.input_len = 65u; xs.output_len = 65u;
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (octans_proto_matches_iface(&g_protocols[i], &xs)) {
            ASSERT_TRUE(g_protocols[i].variant != VAR_INDEP_LANGTU_20);
        }
    }

    uint8_t xs_rep[33] = {0x00u, 0x20u, 0x01u, 0x00u, 78u};
    octans_reading_init(&r);
    wcscpy(r.brand, L"GANSS");
    wcscpy(r.name, L"GANSS XS75T / XS98T");
    ASSERT_EQ_INT(1, octans_proto_parse_indep(xs_rep, sizeof(xs_rep), VAR_INDEP_LANGTU_20, &r));
    ASSERT_EQ_INT(78, r.battery_percent);
    xs_rep[4] = 105u;
    octans_reading_init(&r);
    wcscpy(r.brand, L"GANSS");
    wcscpy(r.name, L"xs98t");
    ASSERT_EQ_INT(1, octans_proto_parse_indep(xs_rep, sizeof(xs_rep), VAR_INDEP_LANGTU_20, &r));
    ASSERT_EQ_INT(100, r.battery_percent);
}

static void test_monka_mk6075pro_24g(void) {
    octans_hid_info_t info;
    memset(&info, 0, sizeof(info));
    info.vid = 0x3554u;
    info.pid = 0xFA09u;
    info.usage_page = 0xFF02u;
    info.usage = 0x0002u;
    info.interface_num = 1;
    info.input_len = 20u;
    info.output_len = 20u;
    info.feature_len = 0u;
    wcsncpy(info.manufacturer, L"Compx", 63);
    wcsncpy(info.product, L"2.4G Wireless Receiver", 63);

    ASSERT_EQ_INT((int)VAR_KB_MCHOSE_BY, first_matching_variant_info(&info));

    /* #164 X98PRO has the very same Compx descriptor. This proves only
     * routing, never the model or battery support. Do not use the CX quirk
     * or actively query the sibling FF04 Feature collection as a keyboard. */
    ASSERT_TRUE(!octans_proto_is_cx_fa09_receiver(&info));
    ASSERT_TRUE(!octans_proto_cx_fa09_uses_interrupt_write(&info));
    octans_hid_info_t sibling = info;
    sibling.usage_page = 0xFF04u;
    sibling.input_len = sibling.output_len = 0u;
    sibling.feature_len = 8u;
    ASSERT_TRUE(first_matching_variant_info(&sibling) != VAR_KB_MCHOSE_BY);

    /* Ensure 20B 3554:FA09 keyboard never matches 17B Compx mouse wildcard */
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (g_protocols[i].variant == VAR_COMPX_A_OUTPUT) {
            ASSERT_EQ_INT(0, octans_proto_matches_iface(&g_protocols[i], &info));
        }
    }

    /* Negative B87 exclusion check: MK6075PRO FF04:0002 Feature 0x06 must NOT be excluded as B87 */
    uint8_t mk_feat[8] = {0x06, 0x00, 0x02, 0x64, 0x64, 0x64, 0xB5, 0x96};
    ASSERT_EQ_INT(0, octans_proto_is_b87_feature(mk_feat, sizeof(mk_feat)));

    /* Wired PID (258A:010C from KB.ini) matches VAR_KB_MCHOSE_BY */
    ASSERT_EQ_INT((int)VAR_KB_MCHOSE_BY, first_matching_variant(0x258Au, 0x010Cu, 0xFF00u, 0x0001u, 1));

    /* Builder frame & checksum verification */
    uint8_t req[20];
    octans_proto_build_mchose_by_wireless(req);
    ASSERT_EQ_INT(0x13u, req[0]);
    ASSERT_EQ_INT(0x4Au, req[1]);
    ASSERT_EQ_INT(0x01u, req[2]);
    ASSERT_EQ_INT(0x5Eu, req[19]);

    /* Live captured MK6075PRO frames: discharging (100% & 99%), charging, full, offline/unrelated rejection */
    octans_proto_reading_t r;
    uint8_t dis[20] = {0x13, 0x4A, 0x01, 0x00, 0x02, 0x64, 0x01,
                       0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xC5};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_mchose_by(dis, sizeof(dis), 0, &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);

    uint8_t dis99[20] = {0x13, 0x4A, 0x01, 0x00, 0x02, 0x63, 0x01,
                         0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xC4};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_mchose_by(dis99, sizeof(dis99), 0, &r));
    ASSERT_EQ_INT(99, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);

    uint8_t chg[20] = {0x13, 0x4A, 0x01, 0x00, 0x02, 0x64, 0x10,
                       0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xD4};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_mchose_by(chg, sizeof(chg), 0, &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    uint8_t full[20] = {0x13, 0x4A, 0x01, 0x00, 0x02, 0x64, 0x11,
                        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xD5};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_mchose_by(full, sizeof(full), 0, &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);

    uint8_t offline_07[20] = {0x13, 0x07, 0x01, 0x00, 0x01, 0x00, 0x00,
                              0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x1C};
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_mchose_by(offline_07, sizeof(offline_07), 0, &r));

    uint8_t evt_0a[20] = {0x13, 0x0A, 0x01, 0x00, 0x04, 0x05, 0x64, 0x10,
                          0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x9B};
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_mchose_by(evt_0a, sizeof(evt_0a), 0, &r));

    dis[19] ^= 0xFFu;
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_mchose_by(dis, sizeof(dis), 0, &r));

    /* Passive 13 0A battery event frames (OemDrv.exe ServiceThread_3632 / live MK6075PRO) */
    uint8_t ev_dis100[20] = {0x13, 0x0A, 0x01, 0x00, 0x04, 0x05, 0x64, 0x01,
                             0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x8C};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_mchose_by_event(ev_dis100, sizeof(ev_dis100), &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);

    uint8_t ev_dis99[20] = {0x13, 0x0A, 0x01, 0x00, 0x04, 0x05, 0x63, 0x01,
                            0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x8B};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_mchose_by_event(ev_dis99, sizeof(ev_dis99), &r));
    ASSERT_EQ_INT(99, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);

    uint8_t ev_chg[20] = {0x13, 0x0A, 0x01, 0x00, 0x04, 0x05, 0x64, 0x10,
                          0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x9B};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_mchose_by_event(ev_chg, sizeof(ev_chg), &r));
    ASSERT_TRUE(octans_proto_k98_report(ev_chg, sizeof(ev_chg), &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    uint8_t ev_full[20] = {0x13, 0x0A, 0x01, 0x00, 0x04, 0x05, 0x64, 0x11,
                           0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x9C};
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_mchose_by_event(ev_full, sizeof(ev_full), &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);

    /* Negative 13 0A battery event checks: bad checksum, invalid battery, wrong subtype/cmd */
    ev_dis99[19] ^= 0xFFu;
    ASSERT_EQ_INT(0, octans_proto_parse_mchose_by_event(ev_dis99, sizeof(ev_dis99), &r));
    ev_dis100[6] = 0u;
    ev_dis100[19] = octans_crc_sum_range(ev_dis100, 0u, 18u);
    ASSERT_EQ_INT(0, octans_proto_parse_mchose_by_event(ev_dis100, sizeof(ev_dis100), &r));
    ev_dis100[6] = 101u;
    ev_dis100[19] = octans_crc_sum_range(ev_dis100, 0u, 18u);
    ASSERT_EQ_INT(0, octans_proto_parse_mchose_by_event(ev_dis100, sizeof(ev_dis100), &r));
    ev_dis100[6] = 99u; ev_dis100[5] = 0x02u;
    ev_dis100[19] = octans_crc_sum_range(ev_dis100, 0u, 18u);
    ASSERT_EQ_INT(0, octans_proto_parse_mchose_by_event(ev_dis100, sizeof(ev_dis100), &r));
    ASSERT_EQ_INT(0, octans_proto_parse_mchose_by_event(chg, sizeof(chg), &r));

    /* Passive 13 0A online/sleep event frames (subtype 0x02) */
    int connected = -1;
    uint8_t ev_sleep[20] = {0x13, 0x0A, 0x01, 0x00, 0x02, 0x02, 0x00,
                            0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x22};
    ASSERT_EQ_INT(1, octans_proto_parse_mchose_by_online_event(ev_sleep, sizeof(ev_sleep), &connected));
    ASSERT_EQ_INT(0, connected);

    uint8_t ev_wake[20] = {0x13, 0x0A, 0x01, 0x00, 0x02, 0x02, 0x01,
                           0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x23};
    ASSERT_EQ_INT(1, octans_proto_parse_mchose_by_online_event(ev_wake, sizeof(ev_wake), &connected));
    ASSERT_EQ_INT(1, connected);

    /* Negative 13 0A online event checks */
    ev_wake[6] = 2u; ev_wake[19] = 0x24u;
    ASSERT_EQ_INT(0, octans_proto_parse_mchose_by_online_event(ev_wake, sizeof(ev_wake), &connected));
    ev_sleep[19] ^= 0xFFu;
    ASSERT_EQ_INT(0, octans_proto_parse_mchose_by_online_event(ev_sleep, sizeof(ev_sleep), &connected));
    ASSERT_EQ_INT(0, octans_proto_parse_mchose_by_online_event(ev_chg, sizeof(ev_chg), &connected));
    ASSERT_EQ_INT(0, octans_proto_parse_mchose_by_online_event(chg, sizeof(chg), &connected));
}

/* iLovbee B98 2.4G dongle (3554:FA09, manufacturer "SIN", product "2.4",
 * version 0x3001, MI_01 FF02:0002 20B). All frames below are real zero-write
 * passive captures from the B98 receiver on 2026-12-22:
 *  - USB attach: 97% charging, then 2.1s later a fixed 13 0A ... 05 32 10
 *    (50% charging) frame while FN+Enter shows 9-10 keys (~90-100%).
 *    Vendor confirmed battery readings while plugged in are inaccurate, so
 *    the fixed 50% charging frame is ignored.
 *  - USB detach: 100% flags 0x01 x2, then 99% flags 0x00.
 *  - power switch off/on: 13 0A 01 00 04 02 00 / 01 online events.
 * Active 13 4A/13 CA probes get no reply, so the row is TX_LISTEN + PASSIVE_ONLY. */
static void test_ilovbee_b98_24g(void) {
    octans_hid_info_t info;
    memset(&info, 0, sizeof(info));
    info.vid = 0x3554u;
    info.pid = 0xFA09u;
    info.version = 0x3001u;
    info.interface_num = 1;
    info.usage_page = 0xFF02u;
    info.usage = 0x0002u;
    info.input_len = 20u;
    info.output_len = 20u;
    wcsncpy(info.manufacturer, L"SIN", 63);
    wcsncpy(info.product, L"2.4", 63);

    ASSERT_TRUE(octans_proto_is_ilovbee_b98_receiver(&info));
    ASSERT_TRUE(!octans_proto_is_cx_fa09_receiver(&info));

    const proto_entry_t *b98 = NULL, *generic = NULL;
    for (size_t i = 0; i < g_protocols_count; ++i) {
        const proto_entry_t *e = &g_protocols[i];
        if (e->variant != VAR_KB_MCHOSE_BY || octans_dec16(e->vid, 1u) != 0x3554u ||
            octans_dec16(e->pid, 2u) != 0xFA09u) continue;
        if (e->tx == TX_LISTEN && (e->flags & PROTO_F_PASSIVE_ONLY)) b98 = e;
        else if (!generic && octans_dec16(e->usage, 4u) == 0x0002u) generic = e;
    }
    ASSERT_TRUE(b98 != NULL);
    ASSERT_TRUE(generic != NULL);
    ASSERT_EQ_INT(0, strcmp(b98->name, "iLovbee B98"));
    ASSERT_EQ_INT((int)OCTANS_DEV_KEYBOARD, (int)b98->kind);
    ASSERT_EQ_INT((int)OCTANS_CONN_DONGLE_24G, (int)b98->conn);
    ASSERT_EQ_INT((int)VAR_KB_MCHOSE_BY, (int)b98->variant);
    ASSERT_TRUE(octans_proto_entry_is_passive(b98));
    ASSERT_TRUE((b98->flags & PROTO_F_FORCE_NAME) != 0);
    ASSERT_TRUE(!octans_proto_entry_is_passive(generic));
    ASSERT_TRUE(octans_proto_matches_iface(b98, &info));
    ASSERT_TRUE(!octans_proto_matches_iface(generic, &info));
    ASSERT_EQ_INT((int)VAR_KB_MCHOSE_BY, first_matching_variant_info(&info));

    /* Shared-PID guard: the B98 row must not claim other FA09 receivers or
     * B98 sibling collections, and the AULA row must not claim the B98. */
    octans_hid_info_t other = info;
    wcsncpy(other.manufacturer, L"CX", 63);
    wcsncpy(other.product, L"2.4G Wireless Receiver", 63);
    ASSERT_TRUE(!octans_proto_is_ilovbee_b98_receiver(&other));
    ASSERT_TRUE(!octans_proto_matches_iface(b98, &other));
    ASSERT_TRUE(octans_proto_matches_iface(generic, &other));

    other = info;
    other.version = 0x3000u;
    ASSERT_TRUE(!octans_proto_is_ilovbee_b98_receiver(&other));
    ASSERT_TRUE(!octans_proto_matches_iface(b98, &other));

    octans_hid_info_t sib = info;
    sib.usage_page = 0xFF04u;
    sib.input_len = sib.output_len = 0u;
    sib.feature_len = 8u;
    ASSERT_TRUE(!octans_proto_matches_iface(b98, &sib));
    octans_hid_info_t kbd = info;
    kbd.interface_num = 0;
    kbd.usage_page = 0x0001u;
    kbd.usage = 0x0006u;
    kbd.input_len = 9u;
    kbd.output_len = 2u;
    ASSERT_TRUE(!octans_proto_matches_iface(b98, &kbd));

    octans_proto_reading_t r, cur;
    uint8_t ev_chg97[20] = {0x13, 0x0A, 0x01, 0x00, 0x04, 0x05, 0x61, 0x10,
                            0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x98};
    uint8_t ev_chg50[20] = {0x13, 0x0A, 0x01, 0x00, 0x04, 0x05, 0x32, 0x10,
                            0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x69};
    uint8_t ev_full100[20] = {0x13, 0x0A, 0x01, 0x00, 0x04, 0x05, 0x64, 0x01,
                              0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x8C};
    uint8_t ev_dis99[20] = {0x13, 0x0A, 0x01, 0x00, 0x04, 0x05, 0x63, 0x00,
                            0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x8A};
    uint8_t ev_dis98[20] = {0x13, 0x0A, 0x01, 0x00, 0x04, 0x05, 0x62, 0x00,
                            0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x89};

    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_ilovbee_b98_event(ev_chg97, sizeof(ev_chg97), NULL, &r));
    ASSERT_EQ_INT(97, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    cur = r;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_ilovbee_b98_event(ev_chg50, sizeof(ev_chg50), &cur, &r));
    ASSERT_EQ_INT(97, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_ilovbee_b98_event(ev_chg50, sizeof(ev_chg50), NULL, &r));
    ASSERT_EQ_INT(50, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    /* Bogus 50% also arrives with non-charging flags right after plug/unplug
     * (watch showed "50% Discharging" before jumping to 100%). Any sudden 50%
     * jump away from the last known level is ignored. */
    uint8_t ev_dis50[20] = {0x13, 0x0A, 0x01, 0x00, 0x04, 0x05, 0x32, 0x00,
                            0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x59};
    cur = r;
    cur.battery_percent = 100;
    cur.power_state = OCTANS_PWR_DISCHARGING;
    cur.valid = 1;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_ilovbee_b98_event(ev_dis50, sizeof(ev_dis50), &cur, &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    cur.battery_percent = 51;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_ilovbee_b98_event(ev_dis50, sizeof(ev_dis50), &cur, &r));
    ASSERT_EQ_INT(50, r.battery_percent);

    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_ilovbee_b98_event(ev_full100, sizeof(ev_full100), NULL, &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);
    ev_full100[7] = 0x11;
    ev_full100[19] += 0x10;
    ASSERT_TRUE(octans_proto_parse_ilovbee_b98_event(ev_full100, 20, NULL, &r));
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);

    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_ilovbee_b98_event(ev_dis99, sizeof(ev_dis99), NULL, &r));
    ASSERT_EQ_INT(99, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);

    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_ilovbee_b98_event(ev_dis98, sizeof(ev_dis98), NULL, &r));
    ASSERT_EQ_INT(98, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);

    uint8_t bad[20];
    memcpy(bad, ev_dis99, sizeof(bad));
    bad[19] ^= 0xFFu;
    ASSERT_EQ_INT(0, octans_proto_parse_ilovbee_b98_event(bad, sizeof(bad), NULL, &r));
    ASSERT_EQ_INT(0, octans_proto_parse_ilovbee_b98_event(ev_dis99, 19u, NULL, &r));
    uint8_t query_reply[20] = {0x13, 0x4A, 0x01, 0x00, 0x02, 0x61, 0x10,
                               0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x00};
    query_reply[19] = octans_crc_sum_range(query_reply, 0u, 18u);
    ASSERT_EQ_INT(0, octans_proto_parse_ilovbee_b98_event(query_reply, sizeof(query_reply), NULL, &r));

    int connected = -1;
    uint8_t ev_sleep[20] = {0x13, 0x0A, 0x01, 0x00, 0x04, 0x02, 0x00,
                            0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x24};
    uint8_t ev_wake[20] = {0x13, 0x0A, 0x01, 0x00, 0x04, 0x02, 0x01,
                           0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x25};
    ASSERT_EQ_INT(1, octans_proto_parse_mchose_by_online_event(ev_sleep, sizeof(ev_sleep), &connected));
    ASSERT_EQ_INT(0, connected);
    ASSERT_EQ_INT(1, octans_proto_parse_mchose_by_online_event(ev_wake, sizeof(ev_wake), &connected));
    ASSERT_EQ_INT(1, connected);

    /* Power off/on only pushes online 0/1, no fresh percentage: keep the last
     * known level, mark Sleeping while off, restore it on reconnect. */
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_ilovbee_b98_event(ev_dis98, sizeof(ev_dis98), NULL, &r));
    ASSERT_EQ_INT(1, octans_proto_apply_ilovbee_b98_online(&r, 0));
    ASSERT_EQ_INT(98, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_SLEEPING, r.power_state);
    ASSERT_EQ_INT(0, octans_proto_apply_ilovbee_b98_online(&r, 0));
    ASSERT_EQ_INT(1, octans_proto_apply_ilovbee_b98_online(&r, 1));
    ASSERT_EQ_INT(98, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    ASSERT_EQ_INT(0, octans_proto_apply_ilovbee_b98_online(&r, 1));
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_apply_ilovbee_b98_online(&r, 0));
    ASSERT_EQ_INT(0, octans_proto_apply_ilovbee_b98_online(NULL, 0));
}

/* Issue #143: EWEADN Smart875 shares 0C45:FEFE (2.4G) / 0C45:8006 (wired) with GANSS/AULA/LANGTU/
 * Valkyrie. Product-guarded variant: AA 10 18 query, 55 10 18 reply, body[17]=pct, body[18]=charging. */
/* ---- Leadjoy (动感指尖) 天剑Pro / Xeno Pro, 2.4G (4131:830A MI_03) ----
 * ALL byte arrays below are REAL frames from the official device_manager_lib.dll,
 * captured with a native hid_write / hid_read_timeout hook, by zero-write
 * passive Win32 ReadFile listens, and by a plain Win32 active 0x0E poll
 * (%TEMP%\octans-re\active_probe.py, active_probe_out.txt). Sources (all in build/):
 *   hid_frames.log, hid_states.log, hid_charging.log, hid_reconnect.log,
 *   hid_charging_errors.log, hid_full.log, hid_full_transition.log;
 *   plus %TEMP%\octans-re\passive_830a.txt.
 * Frames are stored with the Win32 Report ID 0x00 prefix; a test pads them to
 * the 65-byte length that octans_hid_read_input() actually returns.
 * The active poll proved an idle pad pushes nothing (15 s passive listen = 0
 * reports) but answers a 65B 0x0E Output report in ~10 ms, so the row uses
 * TX_OUTPUT_INTR (Beitong KP40-style) instead of TX_LISTEN. */

/* Nine real cmd=0x0E telemetry frames (78/80/82/84/85/87/88/90/92 %).
 * No real 100 % frame exists: at full charge the controller is on the wired /
 * charging link (4131:8008), 4131:830A MI_03 disappears and cmd=0x0E times out,
 * so the receiver emits no battery telemetry at all (see hid_full_transition.log). */
static const uint8_t lj_xeno_bat78[] = {
    0x00u, 0xA5u, 0x1Au, 0xCCu, 0x83u, 0xA1u, 0x63u, 0x0Eu, 0xA1u, 0x65u, 0x00u, 0xA1u, 0x72u,
    0x83u, 0xA2u, 0x6Du, 0x62u, 0x4Eu, 0xA2u, 0x73u, 0x62u, 0x00u, 0xA2u, 0x63u, 0x73u, 0x00u, 0x6Au };
static const uint8_t lj_xeno_bat80[] = {
    0x00u, 0xA5u, 0x1Au, 0xCCu, 0x83u, 0xA1u, 0x63u, 0x0Eu, 0xA1u, 0x65u, 0x00u, 0xA1u, 0x72u,
    0x83u, 0xA2u, 0x6Du, 0x62u, 0x50u, 0xA2u, 0x73u, 0x62u, 0x00u, 0xA2u, 0x63u, 0x73u, 0x00u, 0x6Cu };
static const uint8_t lj_xeno_bat82[] = {
    0x00u, 0xA5u, 0x1Au, 0xCCu, 0x83u, 0xA1u, 0x63u, 0x0Eu, 0xA1u, 0x65u, 0x00u, 0xA1u, 0x72u,
    0x83u, 0xA2u, 0x6Du, 0x62u, 0x52u, 0xA2u, 0x73u, 0x62u, 0x00u, 0xA2u, 0x63u, 0x73u, 0x00u, 0x6Eu };
static const uint8_t lj_xeno_bat84[] = {
    0x00u, 0xA5u, 0x1Au, 0xCCu, 0x83u, 0xA1u, 0x63u, 0x0Eu, 0xA1u, 0x65u, 0x00u, 0xA1u, 0x72u,
    0x83u, 0xA2u, 0x6Du, 0x62u, 0x54u, 0xA2u, 0x73u, 0x62u, 0x00u, 0xA2u, 0x63u, 0x73u, 0x00u, 0x70u };
static const uint8_t lj_xeno_bat85[] = {
    0x00u, 0xA5u, 0x1Au, 0xCCu, 0x83u, 0xA1u, 0x63u, 0x0Eu, 0xA1u, 0x65u, 0x00u, 0xA1u, 0x72u,
    0x83u, 0xA2u, 0x6Du, 0x62u, 0x55u, 0xA2u, 0x73u, 0x62u, 0x00u, 0xA2u, 0x63u, 0x73u, 0x00u, 0x71u };
static const uint8_t lj_xeno_bat87[] = {
    0x00u, 0xA5u, 0x1Au, 0xCCu, 0x83u, 0xA1u, 0x63u, 0x0Eu, 0xA1u, 0x65u, 0x00u, 0xA1u, 0x72u,
    0x83u, 0xA2u, 0x6Du, 0x62u, 0x57u, 0xA2u, 0x73u, 0x62u, 0x00u, 0xA2u, 0x63u, 0x73u, 0x00u, 0x73u };
static const uint8_t lj_xeno_bat88[] = {
    0x00u, 0xA5u, 0x1Au, 0xCCu, 0x83u, 0xA1u, 0x63u, 0x0Eu, 0xA1u, 0x65u, 0x00u, 0xA1u, 0x72u,
    0x83u, 0xA2u, 0x6Du, 0x62u, 0x58u, 0xA2u, 0x73u, 0x62u, 0x00u, 0xA2u, 0x63u, 0x73u, 0x00u, 0x74u };
static const uint8_t lj_xeno_bat90[] = {
    0x00u, 0xA5u, 0x1Au, 0xCCu, 0x83u, 0xA1u, 0x63u, 0x0Eu, 0xA1u, 0x65u, 0x00u, 0xA1u, 0x72u,
    0x83u, 0xA2u, 0x6Du, 0x62u, 0x5Au, 0xA2u, 0x73u, 0x62u, 0x00u, 0xA2u, 0x63u, 0x73u, 0x00u, 0x76u };
/* Captured 2026-12-11 22:34:06 in build/hid_full.log, official DLL 8x reported
 * percentage=92, master_battery=92, slave_battery=0, is_charging=false. */
static const uint8_t lj_xeno_bat92[] = {
    0x00u, 0xA5u, 0x1Au, 0xCCu, 0x83u, 0xA1u, 0x63u, 0x0Eu, 0xA1u, 0x65u, 0x00u, 0xA1u, 0x72u,
    0x83u, 0xA2u, 0x6Du, 0x62u, 0x5Cu, 0xA2u, 0x73u, 0x62u, 0x00u, 0xA2u, 0x63u, 0x73u, 0x00u, 0x78u };

/* Real GetBatteryLevel request (also observed as a request echo during charging timeout). */
static const uint8_t lj_xeno_req[] = {
    0x00u, 0xA5u, 0x08u, 0xCCu, 0x81u, 0xA1u, 0x63u, 0x0Eu, 0x0Cu };

/* Real non-battery pushes: identity (0x0D/0x11/0x0C) and controller mode (0x2A).
 * These are what the 4131:8008 receiver keeps emitting while the controller is
 * charging / offline, and they MUST NOT be mistaken for a battery reply. */
static const uint8_t lj_xeno_push_0d_rx[] = {
    0x00u, 0xA5u, 0x1Eu, 0xCCu, 0x83u, 0xA1u, 0x63u, 0x0Du, 0xA1u, 0x65u, 0x00u, 0xA1u, 0x72u, 0xB0u,
    0x34u, 0x31u, 0x34u, 0x30u, 0x42u, 0x31u, 0x39u, 0x42u, 0x34u, 0x31u, 0x34u, 0x30u, 0x34u, 0x36u, 0x38u, 0x46u, 0x54u };
static const uint8_t lj_xeno_push_11_rx[] = {
    0x00u, 0xA5u, 0x16u, 0xCCu, 0x83u, 0xA1u, 0x63u, 0x11u, 0xA1u, 0x65u, 0x00u, 0xA1u, 0x72u, 0xA8u,
    0x58u, 0x65u, 0x6Eu, 0x61u, 0x5Fu, 0x52u, 0x32u, 0x30u, 0x7Fu };
static const uint8_t lj_xeno_push_0c_rx[] = {
    0x00u, 0xA5u, 0x13u, 0xCCu, 0x83u, 0xA1u, 0x63u, 0x0Cu, 0xA1u, 0x65u, 0x00u, 0xA1u, 0x72u, 0xA5u,
    0x32u, 0x37u, 0x2Eu, 0x30u, 0x38u, 0xD4u };
static const uint8_t lj_xeno_push_0d_ctrl[] = {
    0x00u, 0xA5u, 0x1Eu, 0xCCu, 0x83u, 0xA1u, 0x63u, 0x0Du, 0xA1u, 0x65u, 0x00u, 0xA1u, 0x72u, 0xB0u,
    0x37u, 0x39u, 0x36u, 0x31u, 0x41u, 0x34u, 0x39u, 0x38u, 0x46u, 0x31u, 0x45u, 0x38u, 0x44u, 0x33u, 0x34u, 0x42u, 0x8Au };
static const uint8_t lj_xeno_push_2a[] = {
    0x00u, 0xA5u, 0x14u, 0xCCu, 0x83u, 0xA1u, 0x63u, 0x2Au, 0xA1u, 0x65u, 0x00u, 0xA1u, 0x72u, 0x82u,
    0xA1u, 0x6Cu, 0x02u, 0xA1u, 0x6Du, 0x00u, 0xEEu };
static const uint8_t lj_xeno_push_11_pro[] = {
    0x00u, 0xA5u, 0x1Cu, 0xCCu, 0x83u, 0xA1u, 0x63u, 0x11u, 0xA1u, 0x65u, 0x00u, 0xA1u, 0x72u, 0x82u,
    0xA1u, 0x6Du, 0xA8u, 0x58u, 0x65u, 0x6Eu, 0x6Fu, 0x5Fu, 0x50u, 0x72u, 0x6Fu, 0xA1u, 0x73u, 0x00u, 0xB4u };
static const uint8_t lj_xeno_push_0c_pro[] = {
    0x00u, 0xA5u, 0x16u, 0xCCu, 0x83u, 0xA1u, 0x63u, 0x0Cu, 0xA1u, 0x65u, 0x00u, 0xA1u, 0x72u, 0xA8u,
    0x37u, 0x31u, 0x2Eu, 0x31u, 0x36u, 0x2Eu, 0x31u, 0x37u, 0x6Eu };

/* Real checksum-INVALID "mixed" frames: the official DLL reused its hid_read_timeout
 * buffer while reassembling JSON, so an A5/1A header was spliced onto ASCII text.
 * These prove a parser must validate more than the frame header. */
static const uint8_t lj_xeno_mix_status[] = {
    0x00u, 0xA5u, 0x1Au, 0xCCu, 0x83u, 0x61u, 0x74u, 0x75u, 0x73u, 0x22u, 0x3Au, 0x22u, 0x4Fu, 0x6Bu,
    0x22u, 0x2Cu, 0x22u, 0x63u, 0x6Fu, 0x6Eu, 0x74u, 0x65u, 0x6Eu, 0x74u, 0x22u, 0x3Au, 0x7Bu };
static const uint8_t lj_xeno_mix_cmd[] = {
    0x00u, 0xA5u, 0x1Au, 0xCCu, 0x83u, 0xA1u, 0x63u, 0x0Eu, 0xA1u, 0x65u, 0x00u, 0xA1u, 0x72u, 0x6Bu,
    0x22u, 0x2Cu, 0x22u, 0x63u, 0x6Fu, 0x6Eu, 0x74u, 0x65u, 0x6Eu, 0x74u, 0x22u, 0x3Au, 0x7Bu };
static const uint8_t lj_xeno_mix_env[] = {
    0x00u, 0xA5u, 0x1Au, 0xCCu, 0x83u, 0xA1u, 0x63u, 0x0Eu, 0xA1u, 0x65u, 0x3Au, 0x22u, 0x4Fu, 0x6Bu,
    0x22u, 0x2Cu, 0x22u, 0x63u, 0x6Fu, 0x6Eu, 0x74u, 0x65u, 0x6Eu, 0x74u, 0x22u, 0x3Au, 0x7Bu };
static const uint8_t lj_xeno_mix_long[] = {
    0x00u, 0xA5u, 0x22u, 0x73u, 0x74u, 0x61u, 0x74u, 0x75u, 0x73u, 0x22u, 0x3Au, 0x22u, 0x4Fu, 0x6Bu,
    0x22u, 0x2Cu, 0x22u, 0x63u, 0x6Fu, 0x6Eu, 0x74u, 0x65u, 0x6Eu, 0x74u, 0x22u, 0x3Au, 0x7Bu, 0x22u,
    0x76u, 0x65u, 0x72u, 0x73u, 0x69u, 0x6Fu, 0x6Eu };

static void lj_xeno_pad(uint8_t dst[65], const uint8_t *real, size_t n) {
    memset(dst, 0, 65u);
    memcpy(dst, real, n <= 65u ? n : 65u);
}

static const proto_entry_t *lj_xeno_entry(void) {
    for (size_t i = 0; i < g_protocols_count; ++i) {
        if (g_protocols[i].variant == VAR_INDEP_LEADJOY_XENO) return &g_protocols[i];
    }
    return NULL;
}

static void lj_xeno_info(octans_hid_info_t *info) {
    memset(info, 0, sizeof(*info));
    info->vid = 0x4131u;
    info->pid = 0x830Au;
    info->usage_page = 0xFF80u;
    info->usage = 0x0001u;
    info->interface_num = 3;
    info->input_len = 65u;
    info->output_len = 65u;
    info->feature_len = 0u;
    wcscpy(info->product, L"Hid Gamepade");
    wcscpy(info->manufacturer, L"LiteEMF");
    strcpy(info->group_key, "vid_4131&pid_830a");
}

static void test_leadjoy_xeno_pro(void) {
    octans_hid_info_t info;
    octans_proto_reading_t r;
    uint8_t req[65], buf[65];
    const proto_entry_t *e = lj_xeno_entry();
    ASSERT_TRUE(e != NULL);
    if (!e) return;
    lj_xeno_info(&info);

    /* ---- 1. Positive + negative octans_proto_matches_iface(), zero collisions ---- */
    ASSERT_EQ_INT(1, octans_proto_matches_iface(e, &info));
    ASSERT_EQ_INT((int)VAR_INDEP_LEADJOY_XENO, first_matching_variant_info(&info));
    ASSERT_EQ_INT((int)VAR_INDEP_LEADJOY_XENO, first_matching_variant_two_pass(&info));
    /* A lookup without collection lengths must NOT match: the exact 65/65/0 caps are
     * part of the guard, so an under-specified interface is never claimed. */
    ASSERT_EQ_INT(-1, first_matching_variant(0x4131u, 0x830Au, 0xFF80u, 0x0001u, 3));
    ASSERT_EQ_INT((int)FAM_INDEP, (int)e->family);
    ASSERT_EQ_INT((int)TX_OUTPUT_INTR, (int)e->tx);
    /* octans_proto_query_iface_ex() routes TX_LISTEN / PASSIVE_ONLY to the passive
     * runner; this row must reach run_feature_or_output_live() on every scan. */
    ASSERT_EQ_INT(0, (int)(e->tx == TX_LISTEN || (e->flags & PROTO_F_PASSIVE_ONLY)));
    ASSERT_EQ_INT((int)OCTANS_DEV_GAMEPAD, (int)e->kind);
    ASSERT_EQ_INT((int)OCTANS_CONN_DONGLE_24G, (int)e->conn);
    ASSERT_EQ_INT(0x00, (int)octans_dec8(e->report_id, 5u));
    ASSERT_EQ_INT(0x4131u, (int)octans_dec16(e->vid, 1u));
    ASSERT_EQ_INT(0x830Au, (int)octans_dec16(e->pid, 2u));
    ASSERT_EQ_INT(0xFF80u, (int)octans_dec16(e->usage_page, 3u));
    ASSERT_EQ_INT(0x0001u, (int)octans_dec16(e->usage, 4u));
    ASSERT_EQ_INT(3, (int)e->interface_num);
    ASSERT_TRUE((e->flags & PROTO_F_PASSIVE_ONLY) == 0);
    ASSERT_TRUE((e->flags & PROTO_F_FORCE_NAME) != 0);
    ASSERT_TRUE((e->flags & PROTO_F_DRAIN_FIRST) != 0);

    {   /* Each field of the real collection is mandatory: no sibling or receiver collision. */
        octans_hid_info_t bad = info; bad.pid = 0x8008u;
        ASSERT_EQ_INT(0, octans_proto_matches_iface(e, &bad));
        bad = info; bad.interface_num = 1;
        ASSERT_EQ_INT(0, octans_proto_matches_iface(e, &bad));
        bad = info; bad.usage_page = 0xFF00u;
        ASSERT_EQ_INT(0, octans_proto_matches_iface(e, &bad));
        bad = info; bad.usage = 0x0002u;
        ASSERT_EQ_INT(0, octans_proto_matches_iface(e, &bad));
        bad = info; bad.input_len = 64u;
        ASSERT_EQ_INT(0, octans_proto_matches_iface(e, &bad));
        bad = info; bad.output_len = 64u;
        ASSERT_EQ_INT(0, octans_proto_matches_iface(e, &bad));
        bad = info; bad.feature_len = 9u;
        ASSERT_EQ_INT(0, octans_proto_matches_iface(e, &bad));
        bad = info; bad.is_bluetooth = 1;
        ASSERT_EQ_INT(0, octans_proto_matches_iface(e, &bad));
        bad = info; bad.is_system_exclusive = 1;
        ASSERT_EQ_INT(0, octans_proto_matches_iface(e, &bad));
        /* R20 receiver (identity-only collection) must not claim this row. */
        bad = info; bad.pid = 0x8008u; bad.interface_num = -1;
        ASSERT_EQ_INT(-1, first_matching_variant_info(&bad));
        ASSERT_EQ_INT(-1, first_matching_variant_two_pass(&bad));
        /* Same VID:PID with an OS-exclusive keyboard/mouse sibling. */
        bad = info; bad.interface_num = 1; bad.usage_page = 0x0001u; bad.usage = 0x0006u;
        bad.input_len = 18u; bad.output_len = 2u; bad.is_system_exclusive = 1;
        ASSERT_EQ_INT(-1, first_matching_variant_info(&bad));
        ASSERT_EQ_INT(-1, first_matching_variant_two_pass(&bad));
    }
    /* Exact-row guard prevents generic wildcard probes on both Leadjoy IDs. */
    ASSERT_EQ_INT(1, octans_proto_skip_generic(0x4131u, 0x830Au));
    ASSERT_EQ_INT(1, octans_proto_skip_generic(0x4131u, 0x8008u));
    ASSERT_EQ_INT(1, octans_proto_skip_generic_iface(&info));
    /* Unrelated existing brands keep their own variants. */
    ASSERT_TRUE(first_matching_variant(0x24AEu, 0x14A9u, 0xFF00u, 0x000Eu, 2) !=
                (int)VAR_INDEP_LEADJOY_XENO);
    ASSERT_TRUE(first_matching_variant(0x2DC8u, 0x310Bu, 0xFF7Au, 0x0001u, -1) !=
                (int)VAR_INDEP_LEADJOY_XENO);

    /* ---- 2. Builder frame & checksum (matches the official DLL's request exactly) ---- */
    octans_proto_build_leadjoy_xeno(req);
    ASSERT_EQ_INT(0, memcmp(req, lj_xeno_req, sizeof(lj_xeno_req)));
    ASSERT_EQ_INT(0x00, (int)req[0]);
    ASSERT_EQ_INT(0xA5, (int)req[1]);
    ASSERT_EQ_INT(0x08, (int)req[2]);
    ASSERT_EQ_INT(0xCC, (int)req[3]);
    ASSERT_EQ_INT(0x81, (int)req[4]);
    ASSERT_EQ_INT(0xA1, (int)req[5]);
    ASSERT_EQ_INT(0x63, (int)req[6]);
    ASSERT_EQ_INT(0x0E, (int)req[7]);
    ASSERT_EQ_INT(0x0C, (int)req[8]);
    ASSERT_EQ_INT((int)octans_crc_sum_range(req, 1u, 7u), (int)req[8]);
    { int zeros = 1;
      for (size_t i = 9; i < 65u; ++i) if (req[i] != 0u) zeros = 0;
      ASSERT_EQ_INT(1, zeros); }

    /* ---- 2b. Active-poll round trip (plain Win32, no vendor driver) ----
     * active_probe.py writes the builder's 65B frame to 4131:830A MI_03 and reads
     * back a 65B [RID 0][A5 1A ...] reply in ~10 ms. The 80 % reply below is the
     * exact captured frame, so the live runner's request/parse pair is covered. */
    {
        uint8_t out65[65];
        octans_proto_build_leadjoy_xeno(out65);
        ASSERT_EQ_INT(65, (int)sizeof(out65));
        ASSERT_EQ_INT(0, memcmp(out65, lj_xeno_req, sizeof(lj_xeno_req)));
        { int zeros = 1;
          for (size_t i = 9; i < 65u; ++i) if (out65[i] != 0u) zeros = 0;
          ASSERT_EQ_INT(1, zeros); }
        lj_xeno_pad(buf, lj_xeno_bat80, sizeof(lj_xeno_bat80));
        ASSERT_EQ_INT(0x6Cu, (int)buf[26]);            /* 80 + 0x1C, real sum8 */
        octans_reading_init(&r);
        ASSERT_EQ_INT(1, octans_proto_parse_leadjoy_xeno(buf, 65u, &r));
        ASSERT_EQ_INT(80, (int)r.battery_percent);
        ASSERT_EQ_INT((int)OCTANS_PWR_DISCHARGING, (int)r.power_state);
        ASSERT_EQ_INT(0, (int)r.offline);              /* active reply => online */
        octans_reading_init(&r);
        ASSERT_EQ_INT(1, octans_proto_parse_indep(buf, 65u, VAR_INDEP_LEADJOY_XENO, &r));
        ASSERT_EQ_INT(80, (int)r.battery_percent);
    }

    /* ---- 3. Parser on REAL hardware/driver frames: 9 battery levels ---- */
    {
        struct { const uint8_t *f; size_t n; int pct; } cases[] = {
            { lj_xeno_bat78, sizeof(lj_xeno_bat78), 78 },
            { lj_xeno_bat80, sizeof(lj_xeno_bat80), 80 },
            { lj_xeno_bat82, sizeof(lj_xeno_bat82), 82 },
            { lj_xeno_bat84, sizeof(lj_xeno_bat84), 84 },
            { lj_xeno_bat85, sizeof(lj_xeno_bat85), 85 },
            { lj_xeno_bat87, sizeof(lj_xeno_bat87), 87 },
            { lj_xeno_bat88, sizeof(lj_xeno_bat88), 88 },
            { lj_xeno_bat90, sizeof(lj_xeno_bat90), 90 },
            { lj_xeno_bat92, sizeof(lj_xeno_bat92), 92 }
        };
        for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
            lj_xeno_pad(buf, cases[i].f, cases[i].n);
            /* sum8 = pct + 0x1C, verified on all real frames (incl. the charge rebound). */
            ASSERT_EQ_INT((int)((cases[i].pct + 0x1C) & 0xFF), (int)buf[26]);
            octans_reading_init(&r);
            ASSERT_EQ_INT(1, octans_proto_parse_leadjoy_xeno(buf, 65u, &r));
            ASSERT_EQ_INT(cases[i].pct, (int)r.battery_percent);
            ASSERT_EQ_INT((int)OCTANS_PWR_DISCHARGING, (int)r.power_state);
            ASSERT_EQ_INT(1, (int)r.valid);
            ASSERT_EQ_INT(0, (int)r.offline);
            ASSERT_EQ_INT(0, (int)r.asleep);
            /* Same frame through the runner's real dispatch path. */
            octans_reading_init(&r);
            ASSERT_EQ_INT(1, octans_proto_parse_indep(buf, 65u, VAR_INDEP_LEADJOY_XENO, &r));
            ASSERT_EQ_INT(cases[i].pct, (int)r.battery_percent);
            /* hidapi-style buffer without the Report ID, and a buffer cut at sum8. */
            octans_reading_init(&r);
            ASSERT_EQ_INT(1, octans_proto_parse_leadjoy_xeno(buf + 1, 64u, &r));
            ASSERT_EQ_INT(cases[i].pct, (int)r.battery_percent);
            octans_reading_init(&r);
            ASSERT_EQ_INT(1, octans_proto_parse_leadjoy_xeno(buf, 27u, &r));
            ASSERT_EQ_INT(cases[i].pct, (int)r.battery_percent);
            /* Another variant must never parse this frame. */
            octans_reading_init(&r);
            ASSERT_EQ_INT(0, octans_proto_parse_indep(buf, 65u, VAR_INDEP_MSI_GM41, &r));
        }
    }

    /* ---- 4. Charging / offline: identity pushes and request echoes are rejected ---- */
    {
        struct { const uint8_t *f; size_t n; } rejects[] = {
            { lj_xeno_push_0d_rx,   sizeof(lj_xeno_push_0d_rx) },
            { lj_xeno_push_11_rx,   sizeof(lj_xeno_push_11_rx) },
            { lj_xeno_push_0c_rx,   sizeof(lj_xeno_push_0c_rx) },
            { lj_xeno_push_0d_ctrl, sizeof(lj_xeno_push_0d_ctrl) },
            { lj_xeno_push_2a,      sizeof(lj_xeno_push_2a) },
            { lj_xeno_push_11_pro,  sizeof(lj_xeno_push_11_pro) },
            { lj_xeno_push_0c_pro,  sizeof(lj_xeno_push_0c_pro) },
            { lj_xeno_req,          sizeof(lj_xeno_req) },
            { lj_xeno_mix_status,   sizeof(lj_xeno_mix_status) },
            { lj_xeno_mix_cmd,      sizeof(lj_xeno_mix_cmd) },
            { lj_xeno_mix_env,      sizeof(lj_xeno_mix_env) },
            { lj_xeno_mix_long,     sizeof(lj_xeno_mix_long) }
        };
        for (size_t i = 0; i < sizeof(rejects) / sizeof(rejects[0]); ++i) {
            lj_xeno_pad(buf, rejects[i].f, rejects[i].n);
            octans_reading_init(&r);
            ASSERT_EQ_INT(0, octans_proto_parse_leadjoy_xeno(buf, 65u, &r));
            ASSERT_EQ_INT(0, (int)r.valid);
            ASSERT_EQ_INT(-1, (int)r.battery_percent);
            octans_reading_init(&r);
            ASSERT_EQ_INT(0, octans_proto_parse_indep(buf, 65u, VAR_INDEP_LEADJOY_XENO, &r));
            ASSERT_EQ_INT(0, (int)r.valid);   /* never a fake 0% or a stale reading */
        }
    }

    /* ---- 5. Strict response validation: mutate one real frame at a time ---- */
    {
        lj_xeno_pad(buf, lj_xeno_bat82, sizeof(lj_xeno_bat82));
        uint8_t t[65];
        struct { size_t off; uint8_t val; } muts[] = {
            { 1u, 0xA6u },  /* A5 magic */      { 2u, 0x19u },  /* len */
            { 3u, 0xCDu },  /* CC */            { 4u, 0x81u },  /* 83 -> request magic */
            { 5u, 0xA2u },  { 6u, 0x64u },                      /* A1 63 */
            { 7u, 0x0Du },  /* cmd echo */       { 8u, 0xA2u },
            { 9u, 0x66u },  { 10u, 0x01u }, { 11u, 0xA2u }, { 12u, 0x73u },
            { 13u, 0x82u }, /* telemetry tag */ { 14u, 0xA3u }, { 15u, 0x6Eu }, { 16u, 0x63u },
            { 18u, 0xA3u }, { 19u, 0x74u }, { 20u, 0x63u },
            { 22u, 0xA3u }, { 23u, 0x64u }, { 24u, 0x74u },
            { 26u, 0x6Fu }  /* bad sum8 */
        };
        for (size_t i = 0; i < sizeof(muts) / sizeof(muts[0]); ++i) {
            memcpy(t, buf, sizeof(t));
            t[muts[i].off] = muts[i].val;
            octans_reading_init(&r);
            ASSERT_EQ_INT(0, octans_proto_parse_leadjoy_xeno(t, 65u, &r));
            ASSERT_EQ_INT(0, (int)r.valid);
        }
        /* >100 % with a CORRECT checksum: proves the range check is not just the checksum. */
        memcpy(t, buf, sizeof(t));
        t[17] = 0x65u;                        /* 101 % */
        t[26] = octans_crc_sum_range(t, 1u, 25u);
        octans_reading_init(&r);
        ASSERT_EQ_INT(0, octans_proto_parse_leadjoy_xeno(t, 65u, &r));
        ASSERT_EQ_INT(0, (int)r.valid);
        /* Short / null inputs. */
        octans_reading_init(&r);
        ASSERT_EQ_INT(0, octans_proto_parse_leadjoy_xeno(buf, 26u, &r));
        ASSERT_EQ_INT(0, octans_proto_parse_leadjoy_xeno(buf, 1u, &r));
        ASSERT_EQ_INT(0, octans_proto_parse_leadjoy_xeno(NULL, 65u, &r));
        ASSERT_EQ_INT(0, octans_proto_parse_leadjoy_xeno(buf, 65u, NULL));
        /* FULL-charge boundary: SYNTHETIC, not a captured frame. At 100 % the
         * controller sits on the charging/wired link and emits no 0x0E telemetry
         * (build/hid_full_transition.log), so a real 100 % frame is unobtainable.
         * The checksum is derived from the measured rule sum8 = pct + 0x1C
         * (verified on all 9 real levels incl. 92 % -> 0x78): 100 + 0x1C = 0x80. */
        memcpy(t, buf, sizeof(t));
        t[17] = 0x64u;
        t[26] = octans_crc_sum_range(t, 1u, 25u);
        ASSERT_EQ_INT((int)((100 + 0x1C) & 0xFF), (int)t[26]);   /* 0x80 */
        octans_reading_init(&r);
        ASSERT_EQ_INT(1, octans_proto_parse_leadjoy_xeno(t, 65u, &r));
        ASSERT_EQ_INT(100, (int)r.battery_percent);
        ASSERT_EQ_INT((int)OCTANS_PWR_FULL, (int)r.power_state);
        ASSERT_EQ_INT(0, (int)r.offline);
    }

    /* ---- 6. Reading initialization: forced name + receiver-online inference ---- */
    {
        octans_proto_init_reading_from_entry(e, &info, &r);
        ASSERT_EQ_INT(0, (int)r.valid);
        ASSERT_EQ_INT(-1, (int)r.battery_percent);
        ASSERT_EQ_INT(1, (int)r.drop_when_missing);   /* offline => card disappears, no stale % */
        ASSERT_EQ_INT((int)OCTANS_DEV_GAMEPAD, (int)r.kind);
        ASSERT_EQ_INT((int)OCTANS_CONN_DONGLE_24G, (int)r.conn);
        ASSERT_EQ_INT(0x4131u, (int)r.vid);
        ASSERT_EQ_INT(0x830Au, (int)r.pid);
        ASSERT_TRUE(wcscmp(r.name, L"Leadjoy Xeno Pro (TianJian Pro)") == 0);
        ASSERT_TRUE(wcscmp(r.brand, L"Leadjoy") == 0);
        ASSERT_TRUE(strncmp(r.source_tag, "fam_", 4) == 0);
    }
}

static void test_eweadn_smart875(void) {
    octans_hid_info_t info;
    memset(&info, 0, sizeof(info));
    info.vid = 0x0C45u; info.pid = 0xFEFEu; info.usage_page = 0xFF60u; info.usage = 0x0061u;
    info.interface_num = 3;
    info.input_len = 33u; info.output_len = 33u; info.feature_len = 0u;
    wcscpy(info.product, L"SMART875");
    ASSERT_EQ_INT((int)VAR_KB_EWEADN_S875, first_matching_variant_info(&info));

    /* Spaced spelling also matches (firmware variants). */
    wcscpy(info.product, L"Smart 875");
    ASSERT_EQ_INT((int)VAR_KB_EWEADN_S875, first_matching_variant_info(&info));

    /* Wired sibling: 0C45:8006 FF68:0061 65B. */
    info.pid = 0x8006u; info.usage_page = 0xFF68u;
    info.input_len = 65u; info.output_len = 65u;
    wcscpy(info.product, L"SMART875");
    ASSERT_EQ_INT((int)VAR_KB_EWEADN_S875, first_matching_variant_info(&info));

    /* Zero-collision: shared-VID:PID siblings keep their own variants. */
    info.pid = 0xFEFEu; info.usage_page = 0xFF60u;
    info.input_len = 33u; info.output_len = 33u;
    wcscpy(info.product, L"GANSS GS3075T Wireless");
    ASSERT_EQ_INT((int)VAR_KB_GANSS_GS3075T, first_matching_variant_info(&info));
    wcscpy(info.product, L"AULA F87 Pro V2");
    ASSERT_EQ_INT((int)VAR_INDEP_AULA_KBD_AA, first_matching_variant_info(&info));
    wcscpy(info.product, L"LANGTU F88");
    ASSERT_EQ_INT((int)VAR_INDEP_LANGTU_20, first_matching_variant_info(&info));
    wcscpy(info.product, L"Valkyrie VK75");
    ASSERT_EQ_INT((int)VAR_INDEP_LANGTU_20, first_matching_variant_info(&info));

    /* Parser: reply with report-ID prefix, discharging / charging / full.
       Layout: [rid] 55 10 18 00 00 00 isLast 00 <body>; body[16]=mode, body[17]=pct, body[18]=charging. */
    octans_proto_reading_t r;
    uint8_t rep[33] = {0x00, 0x55, 0x10, 0x18, 0, 0, 0, 0};
    rep[1 + 8 + 16] = 2u; rep[1 + 8 + 17] = 73u; rep[1 + 8 + 18] = 0u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_eweadn_s875(rep, sizeof(rep), &r));
    ASSERT_EQ_INT(73, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);

    uint8_t chg[33] = {0x00, 0x55, 0x10, 0x18, 0, 0, 0, 0};
    chg[1 + 8 + 16] = 0u; chg[1 + 8 + 17] = 41u; chg[1 + 8 + 18] = 1u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_eweadn_s875(chg, sizeof(chg), &r));
    ASSERT_EQ_INT(41, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    uint8_t full[33] = {0x00, 0x55, 0x10, 0x18, 0, 0, 0, 1};
    full[1 + 8 + 16] = 2u; full[1 + 8 + 17] = 100u; full[1 + 8 + 18] = 1u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_eweadn_s875(full, sizeof(full), &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);

    /* Via keyboard dispatcher (no report-ID prefix in buffer). */
    uint8_t via[33] = {0x55, 0x10, 0x18, 0, 0, 0, 1, 0};
    via[8 + 16] = 1u; via[8 + 17] = 88u; via[8 + 18] = 0u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_keyboard(via, sizeof(via), VAR_KB_EWEADN_S875, 0u, &r));
    ASSERT_EQ_INT(88, r.battery_percent);

    /* Rejections: pct>100, zero-level idle, nonzero d[3..5]/d[7], d[6]>1. */
    uint8_t bad[33] = {0x00, 0x55, 0x10, 0x18, 0, 0, 0, 0};
    bad[1 + 8 + 16] = 2u; bad[1 + 8 + 17] = 101u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_eweadn_s875(bad, sizeof(bad), &r));
    bad[1 + 8 + 17] = 0u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_eweadn_s875(bad, sizeof(bad), &r));
    bad[1 + 8 + 17] = 50u; bad[4] = 1u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_eweadn_s875(bad, sizeof(bad), &r));
    bad[4] = 0u; bad[8] = 1u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_eweadn_s875(bad, sizeof(bad), &r));
    bad[8] = 0u; bad[7] = 2u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_eweadn_s875(bad, sizeof(bad), &r));
}

static void test_power_pause_and_receiver_policy(void) {
    HANDLE stop = CreateEventW(NULL, TRUE, TRUE, NULL);
    ASSERT_TRUE(stop != NULL);
    octans_engine_t *eng = octans_engine_create(NULL);
    ASSERT_TRUE(eng != NULL);
    octans_hid_set_stop_event(stop);
    ASSERT_TRUE(octans_hid_paused());
    ASSERT_EQ_INT(WAIT_OBJECT_0, octans_hid_wait(NULL, 30u));
    ASSERT_EQ_INT(OCTANS_ERR_IO, octans_engine_poll_background(eng, 1));
    ASSERT_EQ_INT(OCTANS_ERR_IO, octans_engine_poll(eng, 0));
    octans_engine_drop_listeners(eng);
    ResetEvent(stop);
    ASSERT_TRUE(!octans_hid_paused());
    octans_hid_set_stop_event(NULL);
    CloseHandle(stop);
    octans_engine_destroy(eng);

    octans_hid_info_t a[3] = {0};
    octans_hid_info_t *h = &a[0];
    h->vid = 0x3554; h->pid = 0xFA09; h->usage_page = 0xFF02; h->usage = 2;
    h->interface_num = 1; h->input_len = h->output_len = 20;
    wcscpy(h->manufacturer, L"CX"); wcscpy(h->product, L"2.4G Wireless Receiver");
    uint8_t i75[] = {6,0,2,0,0xE2,0,0x6A,0x4D};
    ASSERT_EQ_INT(FA09_DEFAULT, octans_proto_fa09_policy(h,i75,8));
    h->version=0x0102;
    ASSERT_EQ_INT(FA09_K98, octans_proto_fa09_policy(h,i75,8));
    i75[1]=0x4A;
    ASSERT_EQ_INT(FA09_K98, octans_proto_fa09_policy(h,i75,8));
    ASSERT_EQ_INT(FA09_DEFAULT, octans_proto_fa09_policy(h,i75,7));
    i75[7]++;
    ASSERT_EQ_INT(FA09_DEFAULT, octans_proto_fa09_policy(h,i75,8));
    h->version=0;
    uint8_t kz[] = {6, 0, 2, 0, 0xE9, 0, 0xD6, 0x54};
    const uint8_t mk[] = {6, 0, 2, 100, 100, 100, 0xB5, 0x96};
    ASSERT_EQ_INT(FA09_K98, octans_proto_fa09_policy(h, kz, 8));
    kz[1] = 0x4A;
    ASSERT_EQ_INT(FA09_K98, octans_proto_fa09_policy(h, kz, 8));
    kz[7]++;
    ASSERT_EQ_INT(FA09_DEFAULT, octans_proto_fa09_policy(h, kz, 8));
    ASSERT_EQ_INT(FA09_DEFAULT, octans_proto_fa09_policy(h, mk, 8));
    wcscpy(h->manufacturer, L"Compx");
    ASSERT_EQ_INT(FA09_MONKA, octans_proto_fa09_policy(h, mk, 8));
    ASSERT_EQ_INT(FA09_DEFAULT, octans_proto_fa09_policy(h, mk, 7));
    h->interface_num = 2;
    ASSERT_EQ_INT(FA09_DEFAULT, octans_proto_fa09_policy(h, mk, 8));

    h->vid = 0x320F; h->pid = 0x5088; h->interface_num = 1;
    wcscpy(h->manufacturer, L"Telink"); wcscpy(h->product, L"Wireless Gaming Keyboard");
    strcpy(h->group_key, "rx-A");
    h->usage_page = 0xFF60; h->usage = 0x61; h->input_len = h->output_len = 33;
    a[1] = *h; a[1].interface_num = 2; a[1].input_len = a[1].output_len = 64;
    a[1].usage_page = 0xFF1C; a[1].usage = 0x92;
    a[2] = a[1]; a[2].usage_page = 0xFFEF; a[2].usage = 0;
    for (int i = 0; i < 3; ++i) ASSERT_TRUE(octans_proto_rainy75_guard(a+i, a, 3));
    uint8_t wire[64];
    const uint8_t expected[64] = {4, 0x20, 0, 0x1A, 6};
    octans_proto_build_rainy75(wire);
    ASSERT_TRUE(memcmp(wire, expected, sizeof(wire)) == 0);
    octans_proto_reading_t rainy;
    octans_reading_init(&rainy);
    ASSERT_TRUE(!octans_proto_query_rainy75(h, &rainy));
    ASSERT_TRUE(!octans_proto_query_rainy75(a+2, &rainy));
    ASSERT_TRUE(!octans_proto_parse_rainy75(wire, 64, &rainy));
    wire[8] = 75; wire[9] = 2;
    ASSERT_TRUE(octans_proto_parse_rainy75(wire, 64, &rainy));
    ASSERT_EQ_INT(75, rainy.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, rainy.power_state);
    wire[9] = 1;
    ASSERT_TRUE(octans_proto_parse_rainy75(wire, 64, &rainy));
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, rainy.power_state);
    wire[8] = 100; wire[9] = 0;
    ASSERT_TRUE(octans_proto_parse_rainy75(wire, 64, &rainy));
    ASSERT_EQ_INT(OCTANS_PWR_FULL, rainy.power_state);
    ASSERT_TRUE(!octans_proto_parse_rainy75(wire, 9, &rainy));
    wire[7] = 0xFE;
    ASSERT_TRUE(!octans_proto_parse_rainy75(wire, 64, &rainy));
    wire[7] = 0xFF;
    ASSERT_TRUE(!octans_proto_parse_rainy75(wire, 64, &rainy));
    wire[7] = 0; wire[3] = 0xAA;
    ASSERT_TRUE(!octans_proto_parse_rainy75(wire, 64, &rainy));
    a[1].interface_num = 1;
    ASSERT_TRUE(!octans_proto_rainy75_guard(h, a, 3));
    ASSERT_EQ_INT(VAR_KB_ATK_EVISION, first_matching_variant_info(a+1));
    a[1].interface_num = 2; strcpy(a[2].group_key, "rx-B");
    ASSERT_EQ_INT(RAINY_HOLD, octans_proto_rainy75_guard(h, a, 3));
    ASSERT_EQ_INT(RAINY_HOLD, octans_proto_rainy75_guard(a+1, a, 3));
    strcpy(a[2].group_key, "rx-A");
    /* Hotplug can expose any subset, or omit a sibling's strings. */
    for (unsigned subset = 1; subset < 8; ++subset) {
        octans_hid_info_t partial[4];
        size_t n = 0;
        for (int i = 0; i < 3; ++i) if (subset & (1u << i)) partial[n++] = a[i];
        for (size_t i = 0; i < n; ++i)
            ASSERT_EQ_INT(subset == 7 && i == 1 ? RAINY_QUERY : RAINY_HOLD,
                          octans_proto_rainy75_guard(partial+i, partial, n));
    }
    a[0].manufacturer[0] = 0;
    ASSERT_EQ_INT(RAINY_QUERY, octans_proto_rainy75_guard(a+1, a, 3));
    a[1].product[0] = 0;
    ASSERT_EQ_INT(RAINY_HOLD, octans_proto_rainy75_guard(a+1, a, 3));
    wcscpy(a[0].manufacturer, L"Telink");
    wcscpy(a[1].product, L"VGN VXE75 V2 2.4G Dongle");
    a[1].interface_num = 1;
    ASSERT_EQ_INT(RAINY_OTHER, octans_proto_rainy75_guard(a+1, a, 3));

    h->vid = 0x05AC; h->pid = 0x024F; h->interface_num = 3;
    wcscpy(h->product, L"T88-2.4G");
    ASSERT_EQ_INT(VAR_INDEP_LANGTU_20, first_matching_variant_info(h));
    h->input_len = 65;
    ASSERT_TRUE(first_matching_variant_info(h) != VAR_INDEP_LANGTU_20);
    h->input_len = 33; wcscpy(h->product, L"VK99Pro Wireless Receiver");
    ASSERT_EQ_INT(VAR_INDEP_LANGTU_20, first_matching_variant_info(h));
    h->vid = 0x36F9; h->pid = 0xF002; h->interface_num = 0;
    h->usage_page = 0xFF90; h->usage = 1; h->input_len = h->output_len = 64;
    wcscpy(h->product, L"XIBERIA K06S Wireless");
    ASSERT_TRUE(octans_proto_skip_generic_iface(h));
    h->is_bluetooth = 1;
    ASSERT_TRUE(!octans_proto_skip_generic_iface(h));
    h->is_bluetooth = 0; h->pid = 0xC001;
    ASSERT_TRUE(!octans_proto_skip_generic_iface(h));

    octans_proto_reading_t r;
    octans_reading_init(&r);
    uint8_t push[] = {0, 0xBE, 0xBB, 6, 82, 2, 0xED};
    uint8_t conn[] = {0, 0xBE, 0x65, 5, 0, 0xED};
    ASSERT_EQ_INT(1, octans_proto_wob_event(push, sizeof(push), &r));
    ASSERT_EQ_INT(82, r.battery_percent);
    ASSERT_EQ_INT(-1, octans_proto_wob_event(conn, sizeof(conn), &r));
    ASSERT_TRUE(!r.valid);
    conn[4] = 1;
    ASSERT_EQ_INT(2, octans_proto_wob_event(conn, sizeof(conn), &r));
    ASSERT_TRUE(!r.valid);
    ASSERT_EQ_INT(0, octans_proto_wob_event(push, sizeof(push)-1, &r));
    memset(h, 0, sizeof(*h));
    h->vid = 0x24AE; h->pid = 0x1914; h->interface_num = 2;
    h->usage_page = 0xFF00; h->usage = 14; h->input_len = h->output_len = 32;
    ASSERT_EQ_INT(VAR_RAPOO_AESCO_BA, first_matching_variant_info(h));
    h->usage = 2;
    ASSERT_TRUE(first_matching_variant_info(h) != VAR_RAPOO_GEN1_BA);
    ASSERT_TRUE(octans_proto_skip_generic_iface(h));
    uint8_t aesco[32] = {0xBA, 1, [9] = 83, [11] = 0x40};
    ASSERT_TRUE(octans_proto_parse_rapoo(aesco, 32, VAR_RAPOO_AESCO_BA, &r));
    ASSERT_EQ_INT(83, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    aesco[11] = 0x80;
    ASSERT_TRUE(octans_proto_parse_rapoo(aesco, 32, VAR_RAPOO_AESCO_BA, &r));
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    aesco[11] = 0;
    ASSERT_TRUE(!octans_proto_parse_rapoo(aesco, 32, VAR_RAPOO_AESCO_BA, &r));
    aesco[11] = 0xC0; aesco[9] = 101;
    ASSERT_TRUE(!octans_proto_parse_rapoo(aesco, 32, VAR_RAPOO_AESCO_BA, &r));
    aesco[9] = 100; aesco[1] = 2;
    ASSERT_TRUE(!octans_proto_parse_rapoo(aesco, 32, VAR_RAPOO_AESCO_BA, &r));
    h->pid = 0x1460; h->input_len = h->output_len = 19; h->interface_num = 1;
    ASSERT_EQ_INT(VAR_RAPOO_MOUSE_R7, first_matching_variant_info(h));
    h->usage = 14; h->input_len = h->output_len = 33;
    ASSERT_EQ_INT(-1, first_matching_variant_info(h));
    h->vid = 0x258A; h->pid = 0x010C;
    strcpy(h->group_key, "a"); a[1] = *h;
    wcscpy(a[1].product, L"Hi75 RGB Keyboard");
    ASSERT_TRUE(octans_proto_no_power_group(h, a, 2));
    strcpy(a[1].group_key, "b");
    ASSERT_TRUE(!octans_proto_no_power_group(h, a, 2));
    ASSERT_TRUE(octans_proto_no_power_group(a+1, a, 2));
    uint8_t retro[33] = {0x54, 6};
    retro[11] = 67;
    ASSERT_TRUE(octans_proto_parse_8bitdo_retro108(retro, sizeof(retro), &r));
    ASSERT_EQ_INT(67, r.battery_percent);
}

static void test_vgn_v4(void) {
    const uint16_t pids[] = {0x2A03,0x200B,0x2A04,0x200C,0x2A0A,0x201C};
    const int mi[] = {3,3,1,2,3,3};
    octans_proto_reading_t batch[2];
    for (int i=0; i<6; ++i) {
        octans_hid_info_t info = {0};
        info.vid = 0x391D; info.pid = pids[i]; info.interface_num = mi[i];
        info.usage_page = 0xFF60; info.usage = 0x61; info.input_len = info.output_len = 64;
        strcpy(info.group_key, (i&1) ? "usb" : "rx");
        const proto_entry_t *entry = NULL;
        for (size_t j=0; j<g_protocols_count; ++j)
            if (octans_proto_matches_iface(g_protocols+j, &info)) { entry=g_protocols+j; break; }
        ASSERT_TRUE(entry && strstr(entry->name, "V98 Pro V4"));
        if (!entry) return;
        octans_proto_reading_t *r = &batch[i&1];
        octans_proto_init_reading_from_entry(entry, &info, r);
        ASSERT_EQ_INT(i&1 ? OCTANS_CONN_WIRED : OCTANS_CONN_DONGLE_24G, r->conn);
        uint8_t reply[64] = {0, 0x87, 0, 0, 1, 0, 0, 71, 0};
        if (i&1) reply[8] = 0x10;
        ASSERT_TRUE(octans_proto_parse_leobog_bytech(reply, sizeof(reply), r));
        if (i&1) {
            octans_merge_state_t m;
            octans_device_view_t v[2];
            octans_merge_init(&m);
            octans_merge_apply(&m, batch, 2, 1000);
            ASSERT_EQ_INT(1, octans_merge_export(&m, v, 2));
            ASSERT_EQ_INT(OCTANS_CONN_DONGLE_24G, v[0].conn);
            ASSERT_EQ_INT(OCTANS_PWR_CHARGING, v[0].power_state);
        }
    }
}

static void test_aula_l5_receiver(void) {
    /* 1. #169 AULA Kunlun L5 Ultra (38A6:2F1A MI=2 UP=FFA8:0002) & 38A6:2915 Dock exclusion. */
    octans_hid_info_t info = {0};
    info.vid = 0x38A6u; info.pid = 0x2F1Au;
    info.usage_page = 0xFFA8u; info.usage = 2u; info.interface_num = 2;
    info.input_len = 64u; info.output_len = 64u;
    wcscpy(info.product, L"AULA Receiver");
    ASSERT_EQ_INT((int)VAR_INDEP_AULA_X5_ULTRA, first_matching_variant_info(&info));
    ASSERT_EQ_INT(VAR_INDEP_AULA_X5_ULTRA, first_matching_variant_two_pass(&info));
    const proto_entry_t *receiver = NULL;
    for (size_t i = 0; i < g_protocols_count; ++i)
        if (octans_proto_matches_iface(&g_protocols[i], &info)) { receiver = &g_protocols[i]; break; }
    ASSERT_TRUE(receiver && (receiver->flags & PROTO_F_FORCE_NAME));
    ASSERT_TRUE(!octans_proto_no_power_group(&info, &info, 1));
    octans_proto_reading_t r;
    octans_reading_init(&r);
    octans_proto_init_reading_from_entry(receiver, &info, &r);
    ASSERT_TRUE(wcscmp(r.name, L"AULA Kunlun L5 Ultra") == 0);
    info.interface_num = 1;
    ASSERT_EQ_INT(-1, first_matching_variant_two_pass(&info));
    info.interface_num = 2; info.pid = 0x2915u;
    ASSERT_EQ_INT(-1, first_matching_variant_two_pass(&info));
    /* RGB lighting dock (38A6:2915 FF02:0008) must never match. */
    info.pid = 0x2915u; info.usage_page = 0xFF02u; info.usage = 8u; info.interface_num = 0;
    ASSERT_EQ_INT(-1, first_matching_variant_two_pass(&info));
    ASSERT_TRUE(octans_proto_skip_generic_iface(&info));
    ASSERT_TRUE(octans_proto_no_power_group(&info, &info, 1));
    info.usage_page = 0xFF60u; info.usage = 0x61u;
    ASSERT_EQ_INT(-1, first_matching_variant_two_pass(&info));

    uint8_t l5_id[64] = {0x0A, 0xA0, 18, 0, 0xA6, 0x38, 0x0C, 0x2F};
    ASSERT_TRUE(!octans_proto_parse_aula_x5_ultra(l5_id, 7u, 0xA0u, &r));
    ASSERT_TRUE(octans_proto_parse_aula_x5_ultra(l5_id, sizeof(l5_id), 0xA0u, &r));
    ASSERT_TRUE(wcscmp(r.name, L"AULA Kunlun L5 Ultra") == 0);
    uint8_t x5_id[64] = {0x0A, 0xA0, 18, 0, 0xA6, 0x38, 0x08, 0x2F};
    ASSERT_TRUE(octans_proto_parse_aula_x5_ultra(x5_id, sizeof(x5_id), 0xA0u, &r));
    ASSERT_TRUE(wcscmp(r.name, L"AULA Kunlun X5 Ultra") == 0);
    uint8_t l5_batt[64] = {0x0A, 0x81, 18, 0, [17] = 1, [18] = 64, [19] = 0};
    ASSERT_TRUE(octans_proto_parse_aula_x5_ultra(l5_batt, sizeof(l5_batt), 0x81u, &r));
    ASSERT_EQ_INT(64, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    ASSERT_TRUE(!wcscmp(r.name, L"AULA Kunlun X5 Ultra"));
    ASSERT_TRUE(octans_proto_parse_aula_x5_ultra(l5_id, 8u, 0xA0u, &r));
    l5_batt[19] = 1;
    ASSERT_TRUE(octans_proto_parse_aula_x5_ultra(l5_batt, 20u, 0x81u, &r));
    ASSERT_TRUE(!wcscmp(r.name, L"AULA Kunlun L5 Ultra"));
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);
}

static void test_xiberia_f016(void) {
    octans_hid_info_t info;
    octans_proto_reading_t r;
    /* 2. #171 XIBERIA K03S 超竞版 (36F9:F016 MI=0 UP=FF90:0001) + battery09 frame. */
    memset(&info, 0, sizeof(info));
    info.vid = 0x36F9u; info.pid = 0xF016u; info.interface_num = 0;
    info.usage_page = 0xFF90u; info.usage = 0x0001u;
    info.input_len = 64u; info.output_len = 64u; info.feature_len = 0u;
    wcscpy(info.product, L"XIBERIA K03S");
    ASSERT_EQ_INT((int)VAR_INDEP_XIBERIA_K03S, first_matching_variant_info(&info));
    ASSERT_EQ_INT(VAR_INDEP_XIBERIA_K03S, first_matching_variant_two_pass(&info));
    ASSERT_TRUE(octans_proto_skip_generic_iface(&info));
    info.interface_num = 1;
    ASSERT_EQ_INT(-1, first_matching_variant_two_pass(&info));
    info.interface_num = 0; info.feature_len = 64u;
    ASSERT_EQ_INT(-1, first_matching_variant_two_pass(&info));
    info.feature_len = 0u; info.input_len = 63u;
    ASSERT_EQ_INT(-1, first_matching_variant_two_pass(&info));
    info.input_len = 64u; info.is_system_exclusive = 1;
    ASSERT_EQ_INT(-1, first_matching_variant_two_pass(&info));
    info.is_system_exclusive = 0;
    /* Sibling FF82 collection & K06S (F002) must never match. */
    info.usage_page = 0xFF82u;
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));
    info.usage_page = 0xFF90u; info.pid = 0xF002u; wcscpy(info.product, L"XIBERIA K06S Wireless");
    ASSERT_EQ_INT(-1, first_matching_variant_info(&info));

    info.pid = 0xC001u; wcscpy(info.product, L"XIBERIA K03S Wireless 7.1");
    ASSERT_EQ_INT(VAR_INDEP_XIBERIA_K03S_BLK, first_matching_variant_two_pass(&info));
    uint8_t k03s_batt09[64] = {0x55u, 0x10u, 0x09u, 0x01u, 0x80u | 85u};
    octans_reading_init(&r);
    r.vid = 0x10D6u; r.pid = 0x4801u;
    ASSERT_TRUE(!octans_proto_parse_indep(k03s_batt09, 5, VAR_INDEP_XIBERIA_K03S, &r));
    r.vid = 0x36F9u; r.pid = 0xF016u;
    ASSERT_TRUE(!octans_proto_parse_indep(k03s_batt09, 4, VAR_INDEP_XIBERIA_K03S, &r));
    ASSERT_TRUE(octans_proto_parse_indep(k03s_batt09, 5, VAR_INDEP_XIBERIA_K03S, &r));
    ASSERT_EQ_INT(85, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_UNKNOWN, r.power_state);
    k03s_batt09[4] = 101u;
    ASSERT_EQ_INT(0, octans_proto_parse_indep(k03s_batt09, sizeof(k03s_batt09), VAR_INDEP_XIBERIA_K03S, &r));

    uint8_t status[15] = {0x55, 0x10, 1};
    ASSERT_TRUE(!octans_proto_parse_indep(status, 14, VAR_INDEP_XIBERIA_K03S, &r));
    ASSERT_TRUE(octans_proto_parse_indep(status, 15, VAR_INDEP_XIBERIA_K03S, &r));
    ASSERT_TRUE(r.offline && !r.valid && r.battery_percent == -1);
    status[4] = 1; status[7] = 0x80u | 83u;
    ASSERT_TRUE(octans_proto_parse_indep(status, 15, VAR_INDEP_XIBERIA_K03S, &r));
    ASSERT_TRUE(r.valid && !r.offline && r.battery_percent == 83 && r.power_state == OCTANS_PWR_UNKNOWN);
    status[13] = 2;
    ASSERT_TRUE(!octans_proto_parse_indep(status, 15, VAR_INDEP_XIBERIA_K03S, &r));
    status[13] = 0; status[14] = 17;
    ASSERT_TRUE(!octans_proto_parse_indep(status, 15, VAR_INDEP_XIBERIA_K03S, &r));
}

static void test_receiver_interfaces_212_217_222_223(void) {
    octans_hid_info_t h = {
        .vid = 0x1532, .pid = 0x00E6, .interface_num = 3,
        .usage_page = 0x000C, .usage = 1, .feature_len = 91
    };
    ASSERT_EQ_INT(VAR_RAZER90_MOUSE, first_matching_variant_two_pass(&h));
    ASSERT_TRUE(!octans_razer_dual_receiver(&h));
    h.feature_len = 90;
    ASSERT_EQ_INT(-1, first_matching_variant_two_pass(&h));
    h.feature_len = 0; h.interface_num = 0; h.usage_page = 1; h.usage = 2;
    ASSERT_EQ_INT(-1, first_matching_variant_two_pass(&h));
    h.interface_num = 2; h.usage = 6;
    ASSERT_EQ_INT(-1, first_matching_variant_two_pass(&h));

    h = (octans_hid_info_t){.vid = 0x1532, .pid = 0x0565, .interface_num = 3,
        .usage_page = 0xFF14, .usage = 1, .feature_len = 9, .input_len = 64, .output_len = 64};
    ASSERT_EQ_INT(VAR_RAZER_KITTY_V3, first_matching_variant_two_pass(&h));
    h.usage_page = 0xFF13; h.input_len = h.output_len = 62; h.feature_len = 0;
    ASSERT_EQ_INT(-1, first_matching_variant_two_pass(&h));
    uint8_t audio[64], value = 0;
    octans_proto_build_razer_kitty_v3(0x21, 1, 0x61, audio);
    ASSERT_EQ_INT(0x61, audio[2]);
    ASSERT_EQ_INT(0xC6, audio[62]);
    audio[1] = 2; audio[11] = audio[12] = 1; audio[13] = 73;
    ASSERT_TRUE(!octans_proto_parse_razer_kitty_v3(audio, 64, 0x21, 0x62, &value));
    ASSERT_TRUE(octans_proto_parse_razer_kitty_v3(audio, 64, 0x21, 0x61, &value));
    ASSERT_EQ_INT(73, value);

    h.vid = 0x10F5; h.pid = 0x224C;
    ASSERT_EQ_INT(VAR_INDEP_TURTLEBEACH_GSI, first_matching_variant_two_pass(&h));
    h.pid = 0x224B;
    ASSERT_EQ_INT(-1, first_matching_variant_two_pass(&h));
    h.pid = 0x224C; h.interface_num = 2;
    ASSERT_EQ_INT(-1, first_matching_variant_two_pass(&h));
    const char json[] = "{\"OR\":\"GSI\",\"KVP\":{\"240\":\"255\",\"250\":\"1\"}}";
    octans_proto_reading_t r;
    octans_reading_init(&r);
    ASSERT_TRUE(!octans_proto_parse_turtlebeach_stream((const uint8_t *)json, sizeof(json), 1, &r));
    const uint8_t token[4] = {1, 2, 3, 4};
    uint8_t pkt[160] = {5, 0x5B, 0, 0, 2, 0x99, 0x64, 0x45, 0, 1, 1, 2, 3, 4, 0xFF};
    const char kv[] = "{\"KVP\":{\"240\":\"85\",\"250\":\"1\"}}";
    const size_t frame = 15 + sizeof(kv) - 1;
    pkt[2] = (uint8_t)(frame - 4);
    memcpy(pkt + 15, kv, sizeof(kv) - 1);
    ASSERT_TRUE(!octans_proto_parse_tb600(pkt, frame - 1, token, &r));
    pkt[7] = 0x84; /* CoAP error */
    ASSERT_TRUE(!octans_proto_parse_tb600(pkt, frame, token, &r));
    pkt[7] = 0x45;
    memcpy(pkt + frame, pkt, frame);
    pkt[10] = 9;
    ASSERT_TRUE(!octans_proto_parse_tb600(pkt, frame, token, &r));
    ASSERT_TRUE(octans_proto_parse_tb600(pkt, frame * 2, token, &r));
    /* A fresh reply split across the last two reports after 18 queued reports. */
    uint8_t queued[20 * 59] = {0};
    memcpy(queued + 19 * 59 - 12, pkt + frame, frame);
    ASSERT_TRUE(!octans_proto_parse_tb600(queued, 19 * 59, token, &r));
    ASSERT_TRUE(octans_proto_parse_tb600(queued, sizeof(queued), token, &r));
    ASSERT_TRUE(r.valid && r.battery_percent == 85 && r.power_state == OCTANS_PWR_CHARGING);
    pkt[10] = 1;
    pkt[2] = (uint8_t)(11 + sizeof(json) - 1);
    memcpy(pkt + 15, json, sizeof(json) - 1);
    ASSERT_TRUE(!octans_proto_parse_tb600(pkt, 15 + sizeof(json) - 1, token, &r));

    lj_xeno_info(&h);
    h.pid = 0x3519; h.interface_num = 4;
    wcscpy(h.manufacturer, L"LiteEMF");
    ASSERT_EQ_INT(VAR_INDEP_LEADJOY_XENO, first_matching_variant_two_pass(&h));
    /* #217: raw MI4 input at 58281 and 65641 ms. The 8008 interface was
     * present only while the controller was off. */
    const uint8_t plus[2][65] = {
        {0x00,0xA5,0x1A,0xCC,0x83,0xA1,0x63,0x0E,0xA1,0x65,0x00,0xA1,0x72,0x83,
         0xA2,0x6D,0x62,0x5D,0xA2,0x73,0x62,0x00,0xA2,0x63,0x73,0x01,0x7A},
        {0x00,0xA5,0x1A,0xCC,0x83,0xA1,0x63,0x0E,0xA1,0x65,0x00,0xA1,0x72,0x83,
         0xA2,0x6D,0x62,0x57,0xA2,0x73,0x62,0x00,0xA2,0x63,0x73,0x00,0x73}
    };
    for (size_t i = 0; i < 2; ++i) {
        octans_reading_init(&r);
        r.vid = h.vid;
        r.pid = h.pid;
        ASSERT_TRUE(octans_proto_parse_leadjoy_xeno(plus[i], 65, &r));
        ASSERT_EQ_INT(i ? 87 : 93, r.battery_percent);
        ASSERT_EQ_INT(i ? OCTANS_PWR_DISCHARGING : OCTANS_PWR_CHARGING, r.power_state);
    }
    h.interface_num = 3;
    ASSERT_EQ_INT(-1, first_matching_variant_two_pass(&h));
    h.interface_num = 4; h.input_len = 64;
    ASSERT_EQ_INT(-1, first_matching_variant_two_pass(&h));
    h.input_len = 65; h.manufacturer[0] = 0;
    ASSERT_EQ_INT(-1, first_matching_variant_two_pass(&h));
}

static void test_darmoshark_ff30(void) {
    octans_proto_reading_t r;
    octans_hid_info_t m3s = {.vid=0x248A, .pid=0xFF30, .version=0xD309, .manufacturer=L"Darmoshark",
        .interface_num=1, .usage_page=0x8C, .usage=1, .input_len=33, .output_len=33, .feature_len=1001};
    ASSERT_EQ_INT(VAR_INDEP_DARMOSHARK_TELINK, first_matching_variant_two_pass(&m3s));
    ASSERT_TRUE(octans_proto_darmoshark_retry_query(&m3s, 31));
    ASSERT_TRUE(!octans_proto_darmoshark_retry_query(&m3s, 1167));
    m3s.version--;
    ASSERT_TRUE(!octans_proto_darmoshark_retry_query(&m3s, 31));
    m3s.version++; m3s.usage_page=1;
    ASSERT_TRUE(!octans_proto_darmoshark_retry_query(&m3s, 31));
    /* 3. #188 Darmoshark M2 (248A:FF30): work_mode/connect decoding & transient miss debounce. */
    /* 2.4G-A (mode=3) connected (bit3=1 -> 0x0B): active 73% discharging */
    uint8_t dm2_ok[21] = {0x51, 0x06, 0x01, 0, 0x8A, 0x24, 0x30, 0xFF, 0, 0, 0x0B, 73, 0x00};
    octans_reading_init(&r);
    r.vid = 0x248Au; r.pid = 0xFF30u; r.conn = OCTANS_CONN_DONGLE_24G;
    ASSERT_EQ_INT(1, octans_proto_parse_darmoshark_telink(dm2_ok, sizeof(dm2_ok), &r));
    ASSERT_EQ_INT(73, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    ASSERT_EQ_INT(0, r.asleep);
    /* 2.4G-A (mode=3) disconnected (bit3=0 -> 0x03): explicit sleep even with pct=0 */
    uint8_t dm2_sleep[21] = {0x51, 0x06, 0x01, 0, 0x8A, 0x24, 0x30, 0xFF, 0, 0, 0x03, 0, 0x00};
    ASSERT_EQ_INT(1, octans_proto_parse_darmoshark_telink(dm2_sleep, sizeof(dm2_sleep), &r));
    ASSERT_TRUE(!r.valid && r.battery_percent == -1);
    ASSERT_EQ_INT(1, r.asleep);
    ASSERT_EQ_INT(OCTANS_PWR_SLEEPING, r.power_state);

    dm2_ok[12] = 1;
    ASSERT_TRUE(octans_proto_parse_darmoshark_telink(dm2_ok+1, 20, &r));
    ASSERT_TRUE(!r.asleep && r.valid && r.power_state == OCTANS_PWR_CHARGING);
    dm2_ok[11] = 100; dm2_ok[12] = 2;
    ASSERT_TRUE(octans_proto_parse_darmoshark_telink(dm2_ok, 21, &r));
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);
    dm2_ok[11] = 101;
    ASSERT_TRUE(!octans_proto_parse_darmoshark_telink(dm2_ok, 21, &r));
    dm2_ok[11] = 75; dm2_ok[2] = 0;
    ASSERT_TRUE(!octans_proto_parse_darmoshark_telink(dm2_ok, 21, &r));
    ASSERT_TRUE(!octans_proto_parse_darmoshark_telink(dm2_sleep, 11, &r));
    dm2_ok[2] = 1; dm2_ok[10] = 3; dm2_ok[12] = 0;
    r.pid = 0xFF31u;
    ASSERT_TRUE(octans_proto_parse_darmoshark_telink(dm2_ok, 21, &r) && r.valid && !r.asleep);
    r.pid = 0xFF12u; r.conn = OCTANS_CONN_WIRED;
    ASSERT_TRUE(octans_proto_parse_darmoshark_telink(dm2_ok, 21, &r) && r.valid && !r.asleep);
    r.vid = 0x3434u; r.conn = OCTANS_CONN_DONGLE_24G;
    dm2_ok[4] = dm2_ok[5] = 0x34u; dm2_ok[2] = 0;
    ASSERT_TRUE(octans_proto_parse_darmoshark_telink(dm2_ok, 21, &r) && r.valid && !r.asleep);

    /* Merge debounce: single missed 15s poll stays DISCHARGING; after 45s -> SLEEPING; explicit sleep is immediate. */
    octans_merge_state_t ms;
    octans_merge_init(&ms);
    octans_proto_reading_t dm2_r;
    octans_reading_init(&dm2_r);
    dm2_r.vid = 0x248Au; dm2_r.pid = 0xFF30u;
    strcpy(dm2_r.poll_group, "ff30-usb");
    dm2_r.kind = OCTANS_DEV_MOUSE; dm2_r.conn = OCTANS_CONN_DONGLE_24G;
    wcscpy(dm2_r.brand, L"Darmoshark"); wcscpy(dm2_r.name, L"Darmoshark M2");
    strcpy(dm2_r.stable_id, "248a:m2");
    dm2_r.battery_percent = 73; dm2_r.power_state = OCTANS_PWR_DISCHARGING; dm2_r.valid = 1;
    octans_merge_apply(&ms, &dm2_r, 1, 10000ULL);
    octans_device_view_t views[4];
    /* Missed poll at +15s & +30s: stays DISCHARGING */
    octans_merge_apply(&ms, NULL, 0, 25000ULL);
    ASSERT_EQ_INT(1, (int)octans_merge_export(&ms, views, 4));
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, views[0].power_state);
    octans_merge_apply(&ms, NULL, 0, 40000ULL);
    ASSERT_EQ_INT(1, (int)octans_merge_export(&ms, views, 4));
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, views[0].power_state);
    ASSERT_TRUE(views[0].updated_ms == 10000ULL);
    /* Missing exactly 45 seconds after the last good sample. */
    octans_merge_apply(&ms, NULL, 0, 55000ULL);
    ASSERT_EQ_INT(1, (int)octans_merge_export(&ms, views, 4));
    ASSERT_EQ_INT(OCTANS_PWR_SLEEPING, views[0].power_state);
    /* Recover at 70s, then explicit asleep reading at 85s flips to SLEEPING immediately */
    octans_merge_apply(&ms, &dm2_r, 1, 70000ULL);
    octans_proto_reading_t dm2_asleep = dm2_r;
    dm2_asleep.valid = 0; dm2_asleep.asleep = 1; dm2_asleep.power_state = OCTANS_PWR_SLEEPING;
    octans_merge_apply(&ms, &dm2_asleep, 1, 85000ULL);
    ASSERT_EQ_INT(1, (int)octans_merge_export(&ms, views, 4));
    ASSERT_EQ_INT(OCTANS_PWR_SLEEPING, views[0].power_state);

    octans_merge_apply(&ms, &dm2_r, 1, 90000ULL);
    dm2_asleep.asleep = 0; dm2_asleep.offline = 1;
    octans_merge_apply(&ms, &dm2_asleep, 1, 91000ULL);
    octans_merge_apply(&ms, NULL, 0, 92000ULL);
    ASSERT_EQ_INT(1, (int)octans_merge_export(&ms, views, 4));
    ASSERT_EQ_INT(OCTANS_PWR_OFFLINE, views[0].power_state);
    octans_merge_apply(&ms, &dm2_r, 1, 95000ULL);
    ms.slots[0].drop_when_missing = 1; /* receiver missing on rescan */
    octans_merge_apply(&ms, NULL, 0, 96000ULL);
    ASSERT_EQ_INT(0, (int)octans_merge_export(&ms, views, 4));
}

static void test_rainy75_bus_merge(void) {
    octans_merge_state_t ms;
    octans_device_view_t views[4];
    /* 4. #189 WOB Rainy75 V1 dual-mode merge: "WOB Rainy75" (2.4G) + "Rainy 75" (Wired) -> 1 card (2.4G). */
    octans_merge_init(&ms);
    octans_proto_reading_t r75[2];
    octans_reading_init(&r75[0]);
    r75[0].vid = 0x320Fu; r75[0].pid = 0x5088u;
    r75[0].kind = OCTANS_DEV_KEYBOARD; r75[0].conn = OCTANS_CONN_DONGLE_24G;
    wcscpy(r75[0].brand, L"WOB"); wcscpy(r75[0].name, L"WOB Rainy75");
    strcpy(r75[0].stable_id, "320f:5088");
    r75[0].battery_percent = 80; r75[0].power_state = OCTANS_PWR_DISCHARGING; r75[0].valid = 1;
    octans_hid_info_t usb = {.vid = 0x320Fu, .pid = 0x5055u, .usage_page = 0xFF1Cu,
        .usage = 0x92u, .input_len = 32u, .output_len = 32u, .group_key = "5055", .product = L"Rainy 75"};
    const proto_entry_t *wired = NULL;
    for (size_t i = 0; i < g_protocols_count; ++i)
        if (octans_proto_matches_iface(&g_protocols[i], &usb)) { wired = &g_protocols[i]; break; }
    ASSERT_TRUE(wired && wired->variant == VAR_KB_ATK_EVISION);
    octans_reading_init(&r75[1]);
    octans_proto_init_reading_from_entry(wired, &usb, &r75[1]);
    ASSERT_TRUE(!wcscmp(r75[1].name, L"Rainy 75") && r75[1].conn == OCTANS_CONN_WIRED);
    uint8_t charge[32] = {0x04, 0, 0, 0x1A, 6, 0, 0, 0, 82, 1};
    ASSERT_TRUE(octans_proto_parse_keyboard(charge, sizeof(charge), VAR_KB_ATK_EVISION, 0, &r75[1]));
    octans_merge_apply(&ms, r75, 2, 10000ULL);
    ASSERT_EQ_INT(1, (int)octans_merge_export(&ms, views, 4));
    ASSERT_EQ_INT(OCTANS_CONN_DONGLE_24G, views[0].conn);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, views[0].power_state);
    ASSERT_EQ_INT(82, views[0].battery_percent);
    char key[64];
    strcpy(key, views[0].id);
    octans_merge_apply(&ms, r75 + 1, 1, 25000ULL);
    ASSERT_EQ_INT(1, (int)octans_merge_export(&ms, views, 4));
    ASSERT_EQ_INT(OCTANS_CONN_WIRED, views[0].conn);
    octans_merge_init(&ms);
    octans_proto_reading_t reverse[] = {r75[1], r75[0]};
    octans_merge_apply(&ms, reverse, 2, 10000ULL);
    ASSERT_EQ_INT(1, (int)octans_merge_export(&ms, views, 4));
    ASSERT_TRUE(!strcmp(key, views[0].id));
    ASSERT_EQ_INT(OCTANS_CONN_DONGLE_24G, views[0].conn);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, views[0].power_state);
    wcscpy(usb.manufacturer, L"RDR");
    octans_proto_init_reading_from_entry(wired, &usb, &reverse[0]);
    ASSERT_TRUE(!wcscmp(reverse[0].name, L"WOB Rainy75"));
    const wchar_t *others[] = {L"Rainy75 V2", L"Rainy S1", L"Zen65 RGB"};
    for (size_t i = 0; i < 3; ++i) {
        octans_merge_init(&ms);
        wcscpy(r75[1].name, others[i]);
        octans_merge_apply(&ms, r75, 2, 10000ULL);
        ASSERT_EQ_INT(2, (int)octans_merge_export(&ms, views, 4));
    }
    octans_merge_init(&ms);
    wcscpy(r75[0].name, L"WOB Zen65 RGB");
    octans_merge_apply(&ms, r75, 2, 10000ULL);
    ASSERT_EQ_INT(2, (int)octans_merge_export(&ms, views, 4));
}

static void test_isolated_receivers(void) {
    octans_hid_info_t info = {0};
    info.vid = 0x373B;
    info.usage_page = 0xFF05;
    info.usage = 1;
    info.input_len = info.output_len = 64;
    const char *names[] = {"ATK PHANTOM", "ATK 8K M1", "ATK 8K L0"};
    for (int k = 0; k < 3; ++k) {
        info.pid = k == 2 ? 0x124F : 0x12F5;
        info.interface_num = k == 1 ? 1 : 3;
        info.feature_len = k == 1 ? 32 : 0;
        int matches = 0;
        for (size_t i = 0; i < g_protocols_count; ++i) {
            const proto_entry_t *e = &g_protocols[i];
            if (!octans_proto_matches_iface(e, &info)) continue;
            ASSERT_EQ_INT(VAR_ATK_PHANTOM_8K, e->variant);
            ASSERT_TRUE(strcmp(names[k], e->name) == 0);
            ++matches;
        }
        ASSERT_EQ_INT(1, matches);
        info.feature_len = 16;
        ASSERT_TRUE(first_matching_variant_two_pass(&info) != VAR_ATK_PHANTOM_8K);
    }
    info.feature_len = 0;
    info.vid = 0x24AE;
    info.usage_page = 0xFF00;
    info.input_len = 19;
    info.output_len = 0;
    octans_proto_reading_t vt[7] = {0};
    uint8_t report[19] = {7, 0x20, 0, 0x40, 6, 0x40, 6, 1, 100, 0, 3, 0x84};
    const uint16_t rapoo[] = {0x145B, 0x465B, 0x1B11, 0x1B0F, 0x4B0F, 0x1B13, 0x4B13};
    for (int k = 0; k < 7; ++k) {
        const int wired = k == 1 || k == 4 || k == 6;
        info.pid = rapoo[k];
        info.usage = 2;
        ASSERT_EQ_INT(VAR_RAPOO_MOUSE_R7, first_matching_variant_two_pass(&info));
        for (size_t i = 0; i < g_protocols_count; ++i) {
            const proto_entry_t *e = &g_protocols[i];
            if (!octans_proto_matches_iface(e, &info)) continue;
            ASSERT_TRUE(e->tx == TX_LISTEN && (e->flags & PROTO_F_PASSIVE_ONLY));
            snprintf(info.group_key, sizeof(info.group_key), "vt%d", k);
            octans_proto_init_reading_from_entry(e, &info, &vt[k]);
            report[0] = 8;
            ASSERT_TRUE(!octans_parse_rapoo_v2_push(report, 19, &vt[k]));
            report[0] = 7;
            report[7] = wired ? 2 : 1;
            ASSERT_TRUE(!octans_parse_rapoo_v2_push(report, 8, &vt[k]));
            if (k >= 3) ASSERT_TRUE(!octans_parse_rapoo_v2_push(report, 18, &vt[k]));
            ASSERT_TRUE(octans_parse_rapoo_v2_push(report, 19, &vt[k]));
            ASSERT_EQ_INT(100, vt[k].battery_percent);
            ASSERT_EQ_INT(wired ? OCTANS_CONN_WIRED : OCTANS_CONN_DONGLE_24G, vt[k].conn);
            ASSERT_EQ_INT(wired, !!(e->flags & PROTO_F_WIRED));
        }
        info.input_len = 8;
        ASSERT_EQ_INT(-1, first_matching_variant_two_pass(&info));
        info.input_len = 64;
        ASSERT_EQ_INT(k < 3 ? VAR_RAPOO_MOUSE_R7 : -1, first_matching_variant_two_pass(&info));
        info.input_len = 19;
        info.usage = 14;
        ASSERT_EQ_INT(-1, first_matching_variant_two_pass(&info));
        info.usage = 1;
        ASSERT_EQ_INT(-1, first_matching_variant_two_pass(&info));
    }
    octans_merge_state_t m = {0};
    octans_device_view_t views[3] = {0};
    octans_merge_apply(&m, vt + 3, 4, 1000);
    ASSERT_EQ_INT(2, octans_merge_export(&m, views, 3));
    for (int i = 0; i < 2; ++i) {
        ASSERT_EQ_INT(OCTANS_CONN_DONGLE_24G, views[i].conn);
        ASSERT_EQ_INT(OCTANS_PWR_CHARGING, views[i].power_state);
    }
    octans_merge_init(&m);
    octans_merge_apply(&m, vt, 2, 1000);
    ASSERT_EQ_INT(1, octans_merge_export(&m, views, 3));
    ASSERT_EQ_INT(OCTANS_CONN_DONGLE_24G, views[0].conn);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, views[0].power_state);
    octans_merge_apply(&m, vt, 3, 16000);
    ASSERT_EQ_INT(2, octans_merge_export(&m, views, 3));
    info.vid = 0x391D;
    info.usage_page = 0xFFC1;
    info.input_len = info.output_len = 64;
    for (int k = 0; k < 2; ++k) {
        info.pid = k ? 0x1A23 : 0x1A36;
        info.interface_num = 1;
        ASSERT_EQ_INT(VAR_INDEP_VGN_KC2, first_matching_variant_two_pass(&info));
        info.is_system_exclusive = 1;
        ASSERT_EQ_INT(-1, first_matching_variant_two_pass(&info));
        info.is_system_exclusive = 0;
        info.interface_num = 0;
        ASSERT_EQ_INT(-1, first_matching_variant_two_pass(&info));
    }
    octans_proto_reading_t reading;
    octans_reading_init(&reading);
    uint8_t link[64] = {0xB6, 3, 1, 0x1D};
    ASSERT_TRUE(octans_proto_parse_vgn_kc2_link(link, 64, &reading));
    ASSERT_TRUE(reading.asleep && !reading.valid && !reading.link_online);
    link[7] = 2;
    ASSERT_TRUE(!octans_proto_parse_vgn_kc2_link(link, 64, &reading));
    link[7] = 1;
    octans_reading_init(&reading);
    ASSERT_TRUE(octans_proto_parse_vgn_kc2_link(link, 64, &reading));
    ASSERT_TRUE(!reading.asleep && reading.link_online && !reading.valid);
    ASSERT_TRUE(!octans_proto_parse_vgn_kc2_battery(link, 64, &reading));
    uint8_t battery[64] = {0xB4, 6, 0, 0x32};
    battery[20] = 0x57;
    ASSERT_TRUE(!octans_proto_parse_vgn_kc2_link(battery, 64, &reading));
    ASSERT_TRUE(!octans_proto_parse_vgn_kc2_battery(battery, 63, &reading));
    ASSERT_TRUE(octans_proto_parse_vgn_kc2_battery(battery, 64, &reading));
    ASSERT_EQ_INT(87, reading.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, reading.power_state);
    battery[20] = 0xE4;
    ASSERT_TRUE(octans_proto_parse_vgn_kc2_battery(battery, 64, &reading));
    ASSERT_EQ_INT(100, reading.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, reading.power_state);
    battery[20] = 0xE5;
    ASSERT_TRUE(!octans_proto_parse_vgn_kc2_battery(battery, 64, &reading));

    /* JD Jingzao JZ M5 uses the same 362D:D107 / 0xFFC1 MI_01 wire format. */
    info.vid = 0x362Du;
    info.pid = 0xD107u;
    info.usage_page = 0xFFC1u;
    info.usage = 0x0001u;
    info.interface_num = 1;
    info.input_len = info.output_len = 64u;
    info.feature_len = 0u;
    info.is_bluetooth = 0;
    info.is_system_exclusive = 0;
    ASSERT_EQ_INT(VAR_INDEP_VGN_KC2, first_matching_variant_two_pass(&info));
    info.is_bluetooth = 1;
    ASSERT_EQ_INT(-1, first_matching_variant_two_pass(&info));
    info.is_bluetooth = 0; info.output_len = 63;
    ASSERT_EQ_INT(-1, first_matching_variant_two_pass(&info));
    info.output_len = 64; info.feature_len = 1;
    ASSERT_EQ_INT(-1, first_matching_variant_two_pass(&info));
    info.feature_len = 0;
    info.interface_num = 0;
    ASSERT_EQ_INT(-1, first_matching_variant_two_pass(&info));
}

static void test_oyrein_pong_zero(void) {
    octans_hid_info_t info = {0};
    info.vid = 0x373Eu;
    info.pid = 0x0086u;
    info.interface_num = 2;
    info.usage_page = 0xFFFFu;
    info.feature_len = 65;
    wcscpy(info.product, L"PONG ZERO 8K DONGLE");
    ASSERT_EQ_INT(VAR_SINO_OYREIN_PONG_ZERO, first_matching_variant_two_pass(&info));
    ASSERT_TRUE(octans_proto_skip_generic_iface(&info));
    info.usage = 1;
    ASSERT_EQ_INT(-1, first_matching_variant_two_pass(&info));
    info.usage = 0;
    info.feature_len = 64;
    ASSERT_EQ_INT(-1, first_matching_variant_two_pass(&info));
    info.feature_len = 65;
    info.interface_num = 1;
    ASSERT_EQ_INT(-1, first_matching_variant_two_pass(&info));
    info.interface_num = 2;
    info.is_bluetooth = 1;
    ASSERT_EQ_INT(-1, first_matching_variant_two_pass(&info));
    info.is_bluetooth = 0;
    info.pid = 0x001Cu;
    ASSERT_EQ_INT(VAR_SINO_65B, first_matching_variant_two_pass(&info));

    uint8_t request[65], expected[65] = {0, 0, 0, 2, 2, 0, 0x83};
    uint8_t reply[65] = {0, 0xA1, 0, 2, 2, 0, 0x83, 0, 0x62};
    octans_proto_reading_t pair[2];
    for (int wired = 0; wired <= 1; ++wired) {
        info.pid = wired ? 0x0085u : 0x0086u;
        strcpy(info.group_key, wired ? "cable" : "dongle");
        ASSERT_TRUE(octans_proto_skip_generic_iface(&info));
        const proto_entry_t *entry = NULL;
        for (size_t index = 0; index < g_protocols_count; ++index) {
            if (!octans_proto_matches_iface(&g_protocols[index], &info)) continue;
            ASSERT_TRUE(entry == NULL);
            entry = &g_protocols[index];
        }
        ASSERT_TRUE(entry != NULL);
        if (!entry) return;
        octans_proto_init_reading_from_entry(entry, &info, &pair[wired]);
        ASSERT_EQ_INT(wired ? OCTANS_CONN_WIRED : OCTANS_CONN_DONGLE_24G, pair[wired].conn);
        ASSERT_TRUE(!wcscmp(pair[wired].name, L"Oyrein PONG ZERO"));
        octans_proto_build_oyrein(wired, request);
        expected[3] = wired ? 0 : 2;
        ASSERT_TRUE(!memcmp(request, expected, sizeof(request)));
        reply[3] = wired ? 2 : 0;
        ASSERT_TRUE(!octans_proto_parse_oyrein(reply, sizeof(reply), &pair[wired]));
        reply[3] = expected[3];
        reply[7] = (uint8_t)wired;
        ASSERT_TRUE(octans_proto_parse_oyrein(reply + wired, sizeof(reply) - wired, &pair[wired]));
        ASSERT_EQ_INT(98, pair[wired].battery_percent);
        ASSERT_EQ_INT(wired ? OCTANS_PWR_CHARGING : OCTANS_PWR_DISCHARGING, pair[wired].power_state);
    }
    octans_merge_state_t merge;
    octans_merge_init(&merge);
    octans_merge_apply(&merge, pair, 2, 1000);
    octans_device_view_t views[2];
    ASSERT_EQ_INT(1, (int)octans_merge_export(&merge, views, 2));
    ASSERT_EQ_INT(OCTANS_CONN_DONGLE_24G, views[0].conn);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, views[0].power_state);
    octans_proto_reading_t reading;
    octans_reading_init(&reading);
    reply[8] = 100;
    ASSERT_TRUE(octans_proto_parse_oyrein(reply, 65, &reading));
    ASSERT_EQ_INT(99, reading.battery_percent);
    reply[7] = 0;
    ASSERT_TRUE(octans_proto_parse_oyrein(reply, 65, &reading));
    ASSERT_EQ_INT(100, reading.battery_percent);
    octans_reading_init(&reading);
    reply[8] = 101;
    ASSERT_TRUE(!octans_proto_parse_oyrein(reply, 65, &reading));
    reply[8] = 96;
    reply[1] = 0xA2;
    ASSERT_TRUE(!octans_proto_parse_oyrein(reply, 65, &reading));
    reply[1] = 0xA1;
    reply[6] = 0x84;
    ASSERT_TRUE(!octans_proto_parse_oyrein(reply, 65, &reading));
    reply[6] = 0x83;
    ASSERT_TRUE(!octans_proto_parse_oyrein(reply, 8, &reading));
    reply[8] = 0;
    reading.conn = OCTANS_CONN_WIRED;
    ASSERT_TRUE(!octans_proto_parse_oyrein(reply, 65, &reading));
    reading.conn = OCTANS_CONN_DONGLE_24G;
    ASSERT_TRUE(!octans_proto_parse_oyrein(reply, 65, &reading));
    reply[3] = 2;
    ASSERT_TRUE(octans_proto_parse_oyrein(reply, 65, &reading));
    ASSERT_TRUE(reading.offline && !reading.valid && reading.battery_percent < 0);
    uint8_t sleeping[65] = {0, 0xA4, 0, 2, 2, 0, 0x83, 0, 0};
    octans_reading_init(&reading);
    reading.conn = OCTANS_CONN_WIRED;
    ASSERT_TRUE(!octans_proto_parse_oyrein(sleeping, 65, &reading));
    reading.conn = OCTANS_CONN_DONGLE_24G;
    ASSERT_TRUE(octans_proto_parse_oyrein(sleeping, 65, &reading));
    ASSERT_TRUE(reading.asleep && !reading.valid && reading.battery_percent < 0);
    ASSERT_EQ_INT(OCTANS_PWR_SLEEPING, reading.power_state);
    sleeping[8] = 96;
    ASSERT_TRUE(!octans_proto_parse_oyrein(sleeping, 65, &reading));
}

static void test_dareu_a3(void) {
    octans_hid_info_t h = {.vid=0x260D,.pid=0x2038,.version=0x0100,.usage_page=0x008C,.usage=1,
        .interface_num=3,.input_len=64,.output_len=64,.product=L"DAREU-A3"};
    const proto_entry_t *p = unique_protocol_entry(&h);
    ASSERT_TRUE(p && p->variant == VAR_INDEP_DAREU_A3);
    if (!p) return;
    h.usage_page = 0xFFAB; h.usage = 0;
    ASSERT_TRUE(!octans_proto_matches_iface(p,&h));
    h.usage_page = 0x008C; h.usage = 1; h.is_bluetooth = 1;
    ASSERT_TRUE(!octans_proto_matches_iface(p,&h));
    h.is_bluetooth = 0; h.is_system_exclusive = 1;
    ASSERT_TRUE(!octans_proto_matches_iface(p,&h));
    h.is_system_exclusive = 0; h.pid = 0x2039;
    ASSERT_TRUE(!octans_proto_matches_iface(p,&h));
    h.pid = 0x2038; h.output_len = 65;
    ASSERT_TRUE(!octans_proto_matches_iface(p,&h));
    uint8_t req[64];
    octans_proto_build_dareu_a3(req);
    uint16_t crc = 0xFFFF;
    for (int i=0; i<62; ++i) {
        crc ^= req[i];
        for (int j=0; j<8; ++j) crc = (uint16_t)((crc>>1) ^ ((crc&1) ? 0x8005 : 0));
    }
    ASSERT_TRUE(req[0]==2 && req[1]==0x12 && req[2]==1 && crc==(req[62]<<8|req[63]));
    octans_proto_reading_t r = {0};
    ASSERT_TRUE(!octans_proto_parse_dareu_a3(req,64,&r));
    uint8_t b[64] = {2,0x12,1,0,75};
    ASSERT_TRUE(octans_proto_parse_dareu_a3(b,64,&r) && r.valid && r.battery_percent == 75);
    b[4] = 0xBC;
    ASSERT_TRUE(octans_proto_parse_dareu_a3(b,64,&r) && r.power_state == OCTANS_PWR_CHARGING &&
                r.battery_percent == -1);
    b[4] = 0xFF;
    ASSERT_TRUE(!octans_proto_parse_dareu_a3(b,64,&r));
    b[4] = 101;
    ASSERT_TRUE(!octans_proto_parse_dareu_a3(b,64,&r));
    b[4] = 1; b[3] = 2;
    ASSERT_TRUE(!octans_proto_parse_dareu_a3(b,64,&r));
    b[3] = 0;
    ASSERT_TRUE(!octans_proto_parse_dareu_a3(b,5,&r));
    uint8_t dfu[64] = {0xAB,0x47,0x4D,0x8A,0x11,3,2,0x21};
    ASSERT_TRUE(!octans_proto_parse_dareu_a3(dfu,64,&r));
}

static void test_aula_eweadn_feedback(void) {
    octans_hid_info_t h = {.vid=0x6D66,.pid=0x8572,.usage_page=0xFF60,.usage=0x61,
        .input_len=33,.output_len=33,.product=L"AULA-Neos75 dongle",.group_key="dongle"};
    octans_proto_reading_t pair[2];
    uint8_t reply[33]={0,0x51,0x16,[6]=2,[9]=72};
    for (int i=0; i<2; ++i) {
        if (i) {
            h.vid=0x1EA7; h.pid=0x4884;
            wcscpy(h.product,L"AULA-Neos75");
            strcpy(h.group_key,"wired");
            reply[10]=1;
        }
        const proto_entry_t *e=unique_protocol_entry(&h);
        ASSERT_TRUE(e && e->variant==VAR_INDEP_AULA_NEOS75);
        if (!e) return;
        ASSERT_TRUE(octans_proto_skip_generic_iface(&h));
        octans_proto_init_reading_from_entry(e,&h,&pair[i]);
        ASSERT_TRUE(octans_proto_parse_indep(reply,33,e->variant,&pair[i]));
        ASSERT_EQ_INT(i ? OCTANS_PWR_CHARGING : OCTANS_PWR_DISCHARGING,pair[i].power_state);
        h.is_system_exclusive=1;
        ASSERT_TRUE(!octans_proto_matches_iface(e,&h));
        h.is_system_exclusive=0;
        h.output_len=65;
        ASSERT_TRUE(!octans_proto_matches_iface(e,&h));
        h.output_len=33;
        wcscpy(h.product,L"Other");
        ASSERT_TRUE(!octans_proto_matches_iface(e,&h));
    }
    octans_merge_state_t merge;
    octans_merge_init(&merge);
    octans_merge_apply(&merge,pair,2,1000);
    octans_device_view_t v[2];
    ASSERT_EQ_INT(1,octans_merge_export(&merge,v,2));
    ASSERT_EQ_INT(OCTANS_CONN_DONGLE_24G,v[0].conn);
    ASSERT_EQ_INT(72,v[0].battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING,v[0].power_state);
    octans_proto_reading_t reverse[2]={pair[1],pair[0]};
    octans_merge_init(&merge);
    octans_merge_apply(&merge,reverse,2,1000);
    ASSERT_EQ_INT(1,octans_merge_export(&merge,v,2));
    ASSERT_EQ_INT(OCTANS_CONN_DONGLE_24G,v[0].conn);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING,v[0].power_state);
    octans_proto_reading_t trio[3]={pair[0],pair[0],pair[1]};
    strcpy(trio[1].stable_id,"6d66:other");
    trio[1].battery_percent=44;
    octans_merge_init(&merge);
    octans_merge_apply(&merge,trio,3,1000);
    ASSERT_EQ_INT(2,octans_merge_export(&merge,v,2));
    ASSERT_TRUE(strcmp(v[0].id,v[1].id));
    ASSERT_EQ_INT(116,v[0].battery_percent+v[1].battery_percent);
    ASSERT_TRUE(v[0].power_state==OCTANS_PWR_DISCHARGING && v[1].power_state==OCTANS_PWR_DISCHARGING);
    octans_proto_reading_t r;
    reply[9]=100; reply[10]=2;
    ASSERT_TRUE(octans_proto_parse_indep(reply,33,VAR_INDEP_AULA_NEOS75,&r));
    ASSERT_EQ_INT(OCTANS_PWR_FULL,r.power_state);
    ASSERT_TRUE(!octans_proto_parse_indep(reply,32,VAR_INDEP_AULA_NEOS75,&r));
    const uint8_t bad[][2]={{0,1},{1,0x52},{2,0x15},{3,1},{6,0},{6,25},{9,101},{10,3}};
    for (size_t i=0; i<sizeof(bad)/sizeof(*bad); ++i) {
        uint8_t copy[33];
        memcpy(copy,reply,33);
        copy[bad[i][0]]=bad[i][1];
        ASSERT_TRUE(!octans_proto_parse_indep(copy,33,VAR_INDEP_AULA_NEOS75,&r));
    }
    h.vid=0x0C45; h.pid=0xFEF9;
    wcscpy(h.product,L"F75 Master Dongle");
    const proto_entry_t *e=unique_protocol_entry(&h);
    ASSERT_TRUE(e && e->variant==VAR_INDEP_AULA_KBD_AA && !strcmp(e->brand,"AULA"));
    if (!e) return;
    h.usage_page=0xFF67; h.input_len=h.output_len=65;
    ASSERT_TRUE(octans_proto_matches_iface(e,&h));
    wcscpy(h.product,L"8K Wireless Receiver");
    ASSERT_TRUE(!octans_proto_matches_iface(e,&h));
    wcscpy(h.product,L"F75 Master Dongle");
    h.usage=0x62;
    ASSERT_TRUE(!octans_proto_matches_iface(e,&h));
    h.usage=0x61;
    wcscpy(h.product,L"NUT75 2.4G");
    ASSERT_TRUE(!octans_proto_matches_iface(e,&h));
    h.usage_page=0xFF60;
    ASSERT_EQ_INT(VAR_INDEP_AULA_KBD_AA,first_matching_variant_two_pass(&h));

    h = (octans_hid_info_t){.vid=0x3554,.pid=0xF517,.usage_page=0xFF02,.usage=2,
        .input_len=17,.output_len=17,.product=L"EWEADN 8K"};
    const int levels[][2]={{0,80},{2700,80},{3050,1},{3051,1},{3086,1},{3540,16},{3541,16},{3545,16},{3880,50},{4076,94},
        {4092,97},{4098,98},{4110,100},{4200,100},{65535,80}};
    for (size_t i=0; i<sizeof(levels)/sizeof(*levels); ++i) {
        octans_reading_init(&r);
        r.battery_percent=80;
        r.voltage_mv=(uint16_t)levels[i][0];
        r.power_state=OCTANS_PWR_CHARGING;
        octans_eweadn_compx_level(&h,&r);
        ASSERT_EQ_INT(levels[i][1],r.battery_percent);
        ASSERT_EQ_INT(levels[i][1]!=80,r.is_estimated);
        ASSERT_EQ_INT(OCTANS_PWR_CHARGING,r.power_state);
    }
    r.voltage_mv=4076;
    wcscpy(h.product,L"Scyrox Wireless Mouse");
    octans_eweadn_compx_level(&h,&r);
    ASSERT_EQ_INT(80,r.battery_percent);
    h.pid=0xF515;
    wcscpy(h.product,L"EWEADN S9Ultra V2");
    octans_eweadn_compx_level(&h,&r);
    ASSERT_EQ_INT(94,r.battery_percent);
}

static void test_receiver_guards_2125(void) {
    octans_hid_info_t f1 = {.vid=0x1EA7,.pid=0x0064,.version=0x0200,.product=L"2.4G Mouse"};
    const uint8_t fixed[][8] = {
        {0xB5,0x20,4,67,0,2,15,0}, {0xB5,0x20,4,67,67,7,0,0x68},
        {0xB5,0x20,4,67,67,7,0,0x28}, {0xB5,5,0x94,4,1,4,17,15},
        {0xB5,0x2D,4,0x99,0x33,1,4,17}, {0xB5,0x67,4,0x99,0x33,1,4,17}
    };
    for (size_t i=0; i<sizeof(fixed)/8; ++i) {
        ASSERT_TRUE(octans_inphic_fixed_reply(&f1,fixed[i],8));
        ASSERT_TRUE(!octans_inphic_fixed_reply(&f1,fixed[i],7));
    }
    const uint8_t m9[8] = {0xB5,0x20,4,67,0,0,15,0};
    ASSERT_TRUE(!octans_inphic_fixed_reply(&f1,m9,8));
    f1.version++;
    ASSERT_TRUE(!octans_inphic_fixed_reply(&f1,fixed[0],8));
    f1.version--; f1.pid=0x0066;
    ASSERT_TRUE(!octans_inphic_fixed_reply(&f1,fixed[3],8));
    f1.pid=0x0064; wcscpy(f1.manufacturer,L"Inphic");
    ASSERT_TRUE(!octans_inphic_fixed_reply(&f1,fixed[0],8));
    octans_hid_info_t h = {.vid=0x1A2C,.pid=0x8FFF,.usage_page=0xFF02,.usage=2,
        .input_len=65,.output_len=65,.interface_num=0,.product=L"USB Composite Device",.group_key="ml7"};
    const proto_entry_t *ml7 = NULL;
    for (size_t i=0; i<g_protocols_count; ++i)
        if (g_protocols[i].variant==VAR_INDEP_SHINETEK_AA55CC33) ml7=g_protocols+i;
    ASSERT_TRUE(ml7 && octans_proto_matches_iface(ml7,&h));
    if (!ml7) return;
    octans_proto_reading_t r;
    ASSERT_TRUE(!octans_proto_query_iface_ex(ml7,&h,&h,1,1,0,&r));
    octans_hid_info_t siblings[2] = {h,h};
    siblings[0].usage_page = siblings[1].usage_page = 1;
    siblings[0].usage = 2;
    siblings[1].usage = 6;
    ASSERT_EQ_INT(1,octans_ml7_route(&h,siblings,1));
    ASSERT_EQ_INT(2,octans_ml7_route(&h,siblings,2));
    ASSERT_EQ_INT(VAR_KB_SEMICO_AA55,first_matching_variant_two_pass(&h));
    uint8_t fd[65]={0,0xAA,0x55,0xCC,0x33,0xFD,81,1};
    ASSERT_TRUE(octans_ml7_mixed_reply(&h,siblings,2,fd,65,&r));
    ASSERT_EQ_INT(OCTANS_DEV_MOUSE,r.kind);
    ASSERT_EQ_INT(81,r.battery_percent);
    ASSERT_EQ_INT(ml7-g_protocols+1,r.poll_protocol);
    ASSERT_TRUE(!octans_ml7_mixed_reply(&h,siblings+1,1,fd,65,&r));
    fd[5]=0x0E;
    ASSERT_TRUE(!octans_ml7_mixed_reply(&h,siblings,2,fd,65,&r));
    siblings[1].interface_num=1;
    ASSERT_EQ_INT(2,octans_ml7_route(&h,siblings,2));
    siblings[1].interface_num=0;
    ASSERT_EQ_INT(0,octans_ml7_route(&h,siblings+1,1));
    siblings[0].interface_num = 1;
    ASSERT_EQ_INT(0,octans_ml7_route(&h,siblings,2));
    siblings[0].interface_num = 0;
    strcpy(siblings[0].group_key,"other");
    ASSERT_EQ_INT(0,octans_ml7_route(&h,siblings,2));
    h.interface_num=1;
    ASSERT_TRUE(!octans_proto_matches_iface(ml7,&h));
    h.interface_num=0; wcscpy(h.product,L"AJAZZ AK820");
    ASSERT_TRUE(!octans_proto_matches_iface(ml7,&h));
    ASSERT_EQ_INT(VAR_KB_SEMICO_AA55,first_matching_variant_two_pass(&h));
    const uint16_t vt3[] = {0x1417,0x1B06,0x1412,0x4612,0x146D,0x466D,0x14A5,0x46A5};
    for (size_t n=0; n<sizeof(vt3)/sizeof(*vt3); ++n) {
        octans_hid_info_t vt = {.vid=0x24AE,.pid=vt3[n],.usage_page=0xFF00,
            .usage=2,.input_len=19,.output_len=19};
        const proto_entry_t *entry=unique_protocol_entry(&vt);
        ASSERT_TRUE(entry && entry->tx==TX_LISTEN);
        ASSERT_TRUE(entry && entry->conn==(vt.pid>=0x4000 ? OCTANS_CONN_WIRED : OCTANS_CONN_DONGLE_24G));
        vt.usage=14;
        ASSERT_EQ_INT(-1,first_matching_variant_two_pass(&vt));
    }
}

static void test_query_selectable_dual_bus(void) {
    for (unsigned first = 0; first < 2; ++first) {
        octans_merge_state_t m;
        octans_merge_init(&m);
        octans_proto_reading_t pair[2];
        for (unsigned bus = 0; bus < 2; ++bus) {
            octans_proto_reading_t *r = &pair[bus];
            octans_reading_init(r);
            r->valid = 1;
            r->kind = OCTANS_DEV_MOUSE;
            r->conn = bus ? OCTANS_CONN_WIRED : OCTANS_CONN_DONGLE_24G;
            r->power_state = OCTANS_PWR_DISCHARGING;
            r->battery_percent = 70;
            r->vid = 0x2717;
            r->pid = (uint16_t)(0x50A5 + bus);
            wcscpy(r->name, L"Xiaomi Mouse X1");
            strcpy(r->poll_group, bus ? "cable" : "receiver");
            r->poll_protocol = bus ? 0 : 1;
        }
        octans_device_slot_t *slot = &m.slots[0];
        octans_merge_apply(&m, pair + first, 1, 1000);
        ASSERT_EQ_INT(!first, slot->view.query_selectable);
        octans_merge_apply(&m, pair + (first ^ 1), 1, 2000);
        ASSERT_TRUE(slot->in_use && !m.slots[1].in_use && !slot->view.query_selectable);
        octans_merge_apply(&m, pair, 1, 3000);
        ASSERT_TRUE(!slot->view.query_selectable && slot->poll_group[1][0]);
        pair[1].poll_protocol = 2;
        octans_merge_apply(&m, pair, 2, 4000);
        ASSERT_TRUE(slot->view.query_selectable);
        pair[0].poll_protocol = 0;
        octans_merge_apply(&m, pair, 2, 5000);
        ASSERT_TRUE(!slot->view.query_selectable && !m.slots[1].in_use);
    }
}

static void test_xiaomi_mouse_x1(void) {
    for (int cable_first = 0; cable_first < 2; ++cable_first) {
        octans_merge_state_t m = {0};
        octans_proto_reading_t pair[2];
        for (int wired = 0; wired < 2; ++wired) {
            octans_hid_info_t info = {.vid=0x2717,.pid=(uint16_t)(0x50A5+wired),
                .interface_num=2,.feature_len=65,.usage_page=0xffff,.usage=1};
            wcscpy(info.product, wired ? L"USB Mouse" : L"Wireless Receiver");
            const proto_entry_t *entry = NULL;
            for (size_t i=0; i<g_protocols_count; ++i)
                if (g_protocols[i].variant==VAR_INDEP_XIAOMI_X1 && octans_proto_matches_iface(g_protocols+i,&info))
                    entry = g_protocols+i;
            ASSERT_TRUE(entry != NULL);
            if (!entry) return;
            octans_proto_reading_t *r = &pair[wired ^ cable_first];
            octans_proto_init_reading_from_entry(entry,&info,r);
            r->valid=1; r->battery_percent=67; r->power_state=OCTANS_PWR_DISCHARGING;
        }
        octans_merge_apply(&m,pair,1,1000);
        octans_merge_apply(&m,pair,2,2000);
        ASSERT_TRUE(m.slots[0].in_use && !m.slots[1].in_use && m.slots[0].view.conn==OCTANS_CONN_DONGLE_24G);
        octans_merge_apply(&m,pair+cable_first,1,3000);
        ASSERT_TRUE(m.slots[0].in_use && !m.slots[1].in_use && m.slots[0].view.conn==OCTANS_CONN_DONGLE_24G);
    }
    octans_hid_info_t h = {
        .vid = 0x2717u, .pid = 0x50A5u, .usage_page = 0xFFFFu, .usage = 0x0001u,
        .interface_num = 2, .input_len = 0u, .output_len = 0u, .feature_len = 65u,
        .manufacturer = L"XiaoMi", .product = L"XiaoMi Mouse X1"
    };
    const proto_entry_t *p24 = unique_protocol_entry(&h);
    ASSERT_TRUE(p24 && p24->variant == VAR_INDEP_XIAOMI_X1 && p24->conn == OCTANS_CONN_DONGLE_24G);
    if (!p24) return;

    /* Wired 2717:50A6 matches wired row only */
    octans_hid_info_t hw = h;
    hw.pid = 0x50A6u;
    const proto_entry_t *pw = unique_protocol_entry(&hw);
    ASSERT_TRUE(pw && pw->variant == VAR_INDEP_XIAOMI_X1 && pw->conn == OCTANS_CONN_WIRED &&
                (pw->flags & PROTO_F_WIRED) != 0);
    if (!pw) return;

    /* Negative guards: MI_01 FEAT=64 sibling, wrong caps, BT, system-exclusive, M002 PID */
    octans_hid_info_t bad = h;
    bad.interface_num = 1; bad.feature_len = 64u;
    ASSERT_TRUE(!octans_proto_matches_iface(p24, &bad));
    bad = h; bad.feature_len = 64u;
    ASSERT_TRUE(!octans_proto_matches_iface(p24, &bad));
    bad = h; bad.input_len = 15u;
    ASSERT_TRUE(!octans_proto_matches_iface(p24, &bad));
    bad = h; bad.output_len = 65u;
    ASSERT_TRUE(!octans_proto_matches_iface(p24, &bad));
    bad = h; bad.is_bluetooth = 1;
    ASSERT_TRUE(!octans_proto_matches_iface(p24, &bad));
    bad = h; bad.is_system_exclusive = 1;
    ASSERT_TRUE(!octans_proto_matches_iface(p24, &bad));
    bad = h; bad.usage_page = 0xFFEFu; bad.usage = 0x0000u;
    ASSERT_TRUE(!octans_proto_matches_iface(p24, &bad));
    bad = h; bad.pid = 0x5110u;
    ASSERT_TRUE(!octans_proto_matches_iface(p24, &bad));
    ASSERT_TRUE(!octans_proto_matches_iface(pw, &h));

    /* Request builders (2.4G target=0x02 sum=0x008C; wired target=0x00 sum=0x008A) */
    uint8_t req24[65], reqw[65];
    octans_proto_build_xiaomi_x1(0, req24);
    ASSERT_EQ_INT(0x00, req24[0]);
    ASSERT_EQ_INT(0x00, req24[1]);
    ASSERT_EQ_INT(0x08, req24[2]);
    ASSERT_EQ_INT(0x81, req24[3]);
    ASSERT_EQ_INT(0x01, req24[4]);
    ASSERT_EQ_INT(0x02, req24[5]);
    ASSERT_EQ_INT(0x8C, req24[63]);
    ASSERT_EQ_INT(0x00, req24[64]);

    octans_proto_build_xiaomi_x1(1, reqw);
    ASSERT_EQ_INT(0x00, reqw[5]);
    ASSERT_EQ_INT(0x8A, reqw[63]);
    ASSERT_EQ_INT(0x00, reqw[64]);

    /* Live 2.4G discharging capture: 00 01 08 81 01 02 00 43 ... D0 00 -> 67% */
    octans_proto_reading_t r;
    uint8_t rsp[65];
    memset(rsp, 0, sizeof(rsp));
    rsp[1] = 0x01u; rsp[2] = 0x08u; rsp[3] = 0x81u; rsp[4] = 0x01u; rsp[5] = 0x02u; rsp[7] = 0x43u;
    rsp[63] = 0xD0u; rsp[64] = 0x00u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_xiaomi_x1(rsp, sizeof(rsp), 0, &r));
    ASSERT_EQ_INT(67, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
    ASSERT_EQ_INT(1, r.valid);

    /* Target mismatch rejected */
    octans_reading_init(&r);
    ASSERT_EQ_INT(0, octans_proto_parse_xiaomi_x1(rsp, sizeof(rsp), 1, &r));

    /* Wired charging (80%) and full (100%) */
    memset(rsp, 0, sizeof(rsp));
    rsp[1] = 0x01u; rsp[2] = 0x08u; rsp[3] = 0x81u; rsp[4] = 0x01u; rsp[5] = 0x00u; rsp[7] = 80u;
    rsp[63] = 0xDBu; rsp[64] = 0x00u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_xiaomi_x1(rsp, sizeof(rsp), 1, &r));
    ASSERT_EQ_INT(80, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);

    rsp[7] = 100u; rsp[63] = 0xEFu; rsp[64] = 0x00u;
    octans_reading_init(&r);
    ASSERT_EQ_INT(1, octans_proto_parse_xiaomi_x1(rsp, sizeof(rsp), 1, &r));
    ASSERT_EQ_INT(100, r.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_FULL, r.power_state);

    /* Reject busy (0x02), request echo (0x00), G-HUB heartbeat (01 87), bad CRC, 0%, 101%, short */
    uint8_t busy[65] = {0x00, 0x02, 0x08, 0x81, 0x01, 0x02, 0x00, 0x43};
    busy[63] = 0xD1u;
    ASSERT_EQ_INT(0, octans_proto_parse_xiaomi_x1(busy, sizeof(busy), 0, &r));
    ASSERT_EQ_INT(0, octans_proto_parse_xiaomi_x1(req24, sizeof(req24), 0, &r));

    uint8_t hb[65] = {0x00, 0x01, 0x01, 0x87, 0x04, 0x02, 0x00, 0x12, 0x10};
    hb[63] = 0xB1u;
    ASSERT_EQ_INT(0, octans_proto_parse_xiaomi_x1(hb, sizeof(hb), 0, &r));

    rsp[63] ^= 0x01u;
    ASSERT_EQ_INT(0, octans_proto_parse_xiaomi_x1(rsp, sizeof(rsp), 1, &r));

    memset(rsp, 0, sizeof(rsp));
    rsp[1] = 0x01u; rsp[2] = 0x08u; rsp[3] = 0x81u; rsp[4] = 0x01u; rsp[5] = 0x02u; rsp[7] = 0u;
    rsp[63] = 0x8Du;
    ASSERT_EQ_INT(0, octans_proto_parse_xiaomi_x1(rsp, sizeof(rsp), 0, &r));

    rsp[7] = 101u; rsp[63] = 0xF2u;
    ASSERT_EQ_INT(0, octans_proto_parse_xiaomi_x1(rsp, sizeof(rsp), 0, &r));

    rsp[7] = 67u; rsp[63] = 0xD0u;
    ASSERT_EQ_INT(0, octans_proto_parse_xiaomi_x1(rsp, 64u, 0, &r));
}

static void test_pro_x2(void) {
    octans_hid_info_t h = {.vid=0x046D,.pid=0x0AF7,.version=0x0100,.usage_page=0xFFA0,.usage=1,
        .interface_num=3,.input_len=64,.output_len=64,.product=L"PRO X 2 LIGHTSPEED"};
    const proto_entry_t *p = unique_protocol_entry(&h);
    ASSERT_TRUE(p && p->variant == VAR_INDEP_LOGI_PRO_X2);
    if (!p) return;
    h.usage_page = 0xFF13;
    ASSERT_TRUE(!octans_proto_matches_iface(p,&h));
    h.usage_page = 0xFFA0; h.is_system_exclusive = 1;
    ASSERT_TRUE(!octans_proto_matches_iface(p,&h));
    h.is_system_exclusive = 0; h.pid = 0x0ACB;
    ASSERT_TRUE(!octans_proto_matches_iface(p,&h));
    h.pid = 0x0AF7; h.version++;
    ASSERT_TRUE(!octans_proto_matches_iface(p,&h));
    uint8_t req[64], expected[64] = {0x51,8,0,3,0x11,0,3,0,4,1};
    octans_proto_build_pro_x2(req);
    ASSERT_TRUE(!memcmp(req,expected,64));
    octans_proto_reading_t r = {0};
    uint8_t b[64] = {0x51,11,0,3,0x10,0,6,0,4,11,91,91};
    ASSERT_TRUE(octans_proto_parse_pro_x2(b,64,&r) && r.battery_percent == 91 &&
                r.power_state == OCTANS_PWR_DISCHARGING);
    b[9] = 0; b[10] = b[11] = 92; b[12] = 2;
    ASSERT_TRUE(octans_proto_parse_pro_x2(b,64,&r) && r.battery_percent == 92 &&
                r.power_state == OCTANS_PWR_CHARGING);
    b[12] = 0;
    ASSERT_TRUE(octans_proto_parse_pro_x2(b,64,&r) && r.power_state == OCTANS_PWR_DISCHARGING);
    b[9] = 1;
    ASSERT_TRUE(octans_proto_parse_pro_x2(b,64,&r));
    ASSERT_TRUE(!octans_proto_parse_pro_x2(b,13,&r));
    ASSERT_TRUE(!octans_proto_parse_pro_x2(req,64,&r));
    b[10] = 255;
    ASSERT_TRUE(!octans_proto_parse_pro_x2(b,64,&r));
    b[10] = 92; b[8] = 5;
    ASSERT_TRUE(!octans_proto_parse_pro_x2(b,64,&r));
    b[8] = 4; b[12] = 4;
    ASSERT_TRUE(!octans_proto_parse_pro_x2(b,64,&r));
}

/* #244: the receiver and USB cable have distinct physical paths.
 * Check the transition as well as the first scan with both already present. */
static void test_atk_shared_receivers(void) {
    /* ATK HUB 3.2.37: one receiver label, four different pairings.
     * Replay both Compx collections and BitMouse, including missing identity. */
    static const struct { uint16_t rx, usb, page; uint8_t mid; } cases[] = {
        {0x11D9,0x11E4,0xFF04,8}, {0x11FE,0x120A,0xFF02,21},
        {0x1291,0x12EC,0xFF05,14}, {0x11FE,0x128D,0xFF04,51}
    };
    octans_proto_reading_t radios[4], raw[4], usb[4];
    octans_merge_state_t m;
    octans_device_view_t v[8] = {0};
    for (int i=0;i<4;++i) {
        const int nordic = cases[i].page == 0xFF05;
        octans_hid_info_t h = {.vid=0x373B, .pid=cases[i].rx, .usage_page=cases[i].page,
                               .usage=nordic ? 1 : 2, .interface_num=1};
        h.input_len=h.output_len=nordic ? 64 : 17;
        wcscpy(h.product,L"Wireless mouse 8k NANO dongle-L");
        snprintf(h.group_key,sizeof(h.group_key),"port%d",i);
        const proto_entry_t *e = NULL;
        for (size_t j=0;j<g_protocols_count;++j)
            if (octans_proto_matches_iface(&g_protocols[j],&h) &&
                octans_atk_shared_receiver(&h,&g_protocols[j])) { e=&g_protocols[j]; break; }
        ASSERT_TRUE(e != NULL);
        if (!e) return;
        octans_proto_init_reading_from_entry(e,&h,&raw[i]);
        ASSERT_TRUE(raw[i].merge_by_stable_id);
        raw[i].valid=1;
        raw[i].battery_percent=(int8_t)(60+i);
        raw[i].power_state=OCTANS_PWR_DISCHARGING;
        radios[i]=raw[i];
        uint8_t n[64]={8,0x72,0,8,0,0x4A,6,0,1,cases[i].mid};
        uint8_t c[17]={8,0x10,0,0,0,0,1,cases[i].mid};
        c[16]=octans_crc_compx(c);
        octans_atk_apply_model(nordic ? octans_atk_model_index(n,64,1) :
                               octans_atk_model_index(c,17,0), &radios[i]);
        h.pid=cases[i].usb;
        snprintf(h.group_key,sizeof(h.group_key),"usb%d",i);
        ASSERT_TRUE(!octans_atk_shared_receiver(&h,e) && octans_proto_matches_iface(e,&h));
        octans_proto_init_reading_from_entry(e,&h,&usb[i]);
        ASSERT_TRUE(usb[i].conn==OCTANS_CONN_WIRED && !wcscmp(usb[i].name,radios[i].name));
        usb[i].valid=1;
        usb[i].battery_percent=(int8_t)(80+i);
        usb[i].power_state=OCTANS_PWR_CHARGING;
        h.pid=0xFFFE;
        ASSERT_TRUE(!octans_atk_shared_receiver(&h,e));
    }
    octans_merge_init(&m);
    octans_merge_apply(&m,raw,4,1000);
    ASSERT_EQ_INT(4,(int)octans_merge_export(&m,v,8));
    octans_merge_apply(&m,radios,4,2000);
    ASSERT_EQ_INT(4,(int)octans_merge_export(&m,v,8));
    for (int order=0;order<2;++order) {
        octans_proto_reading_t all[8];
        for (int i=0;i<4;++i) {
            all[2*i+order]=radios[i];
            all[2*i+1-order]=usb[i];
        }
        octans_merge_init(&m);
        for (int tick=1;tick<=2;++tick) {
            octans_merge_apply(&m,all,8,tick*1000);
            ASSERT_EQ_INT(4,(int)octans_merge_export(&m,v,8));
            for (int i=0;i<4;++i) {
                int j=0;
                while (j<4 && wcscmp(v[j].name,radios[i].name)) ++j;
                ASSERT_TRUE(j<4 && v[j].pid==cases[i].rx && v[j].conn==OCTANS_CONN_DONGLE_24G &&
                            v[j].power_state==OCTANS_PWR_CHARGING && v[j].battery_percent==80+i);
            }
        }
    }
    octans_proto_reading_t same[]={radios[0],usb[0],radios[0]};
    strcpy(same[2].stable_id,"373b:second");
    same[2].battery_percent=37;
    octans_merge_init(&m);
    octans_merge_apply(&m,same,3,1000);
    ASSERT_EQ_INT(2,(int)octans_merge_export(&m,v,8));
    ASSERT_EQ_INT(97,v[0].battery_percent+v[1].battery_percent);
}

static void test_atk_dual_mode(void) {
    for (int zero = 0; zero <= 1; ++zero) {
        octans_hid_info_t h = {.vid=0x373B, .group_key="radio"};
        h.usage_page = zero ? 0xFF05 : 0xFF02;
        h.usage = zero ? 1 : 2;
        h.input_len = h.output_len = zero ? 64 : 17;
        h.interface_num = zero ? 3 : 1;
        h.pid = zero ? 0x1155 : 0x1303;
        const proto_entry_t *entry = unique_protocol_entry(&h);
        ASSERT_TRUE(entry != NULL);
        if (!entry) return;
        octans_proto_reading_t radio, cable;
        octans_proto_init_reading_from_entry(entry, &h, &radio);
        uint8_t nordic[64] = {8,0x72,0,8,0,0x4A,6,0,1,1};
        uint8_t compx[17] = {8,0x10,0,0,0,0,1,90};
        compx[16] = octans_crc_compx(compx);
        octans_atk_apply_model(zero ? octans_atk_model_index(nordic,64,1)
                                    : octans_atk_model_index(compx,17,0), &radio);
        h.pid = zero ? 0x1154 : 0x132A;
        strcpy(h.group_key, "cable");
        wcscpy(h.product, zero ? L"ATK ZERO" : L"ATK F1 V3 PIKACHU Edition");
        entry = unique_protocol_entry(&h);
        ASSERT_TRUE(entry != NULL);
        if (!entry) return;
        octans_proto_init_reading_from_entry(entry, &h, &cable);
        ASSERT_TRUE(!wcscmp(radio.name,h.product) && !wcscmp(cable.name,h.product));
        ASSERT_TRUE(radio.merge_by_stable_id && !cable.merge_by_stable_id &&
                    strcmp(radio.stable_id,cable.stable_id));
        radio.valid = cable.valid = 1;
        radio.battery_percent = 67; radio.power_state = OCTANS_PWR_DISCHARGING;
        cable.battery_percent = 72; cable.power_state = OCTANS_PWR_CHARGING;
        for (int wired_first = 0; wired_first <= 1; ++wired_first) {
            octans_proto_reading_t pair[2];
            pair[wired_first] = radio; pair[!wired_first] = cable;
            for (int staged = 0; staged <= 1; ++staged) {
                octans_merge_state_t m;
                octans_device_view_t views[3] = {0};
                octans_merge_init(&m);
                if (staged) octans_merge_apply(&m,pair,1,1000);
                octans_merge_apply(&m,pair,2,2000);
                ASSERT_EQ_INT(1,(int)octans_merge_export(&m,views,3));
                ASSERT_EQ_INT(OCTANS_CONN_DONGLE_24G,views[0].conn);
                ASSERT_EQ_INT(radio.pid,views[0].pid);
                ASSERT_EQ_INT(OCTANS_PWR_CHARGING,views[0].power_state);
                ASSERT_EQ_INT(72,views[0].battery_percent);
                char id[64];
                strcpy(id,views[0].id);
                octans_merge_apply(&m,pair,2,2500);
                ASSERT_EQ_INT(1,(int)octans_merge_export(&m,views,3));
                ASSERT_TRUE(!strcmp(views[0].id,id) && views[0].conn == OCTANS_CONN_DONGLE_24G &&
                            views[0].pid == radio.pid && views[0].power_state == OCTANS_PWR_CHARGING);
                octans_merge_apply(&m,&radio,1,3000);
                ASSERT_EQ_INT(1,(int)octans_merge_export(&m,views,3));
                ASSERT_TRUE(!strcmp(views[0].id,id) && views[0].conn == OCTANS_CONN_DONGLE_24G &&
                            views[0].pid == radio.pid && views[0].power_state == OCTANS_PWR_DISCHARGING &&
                            views[0].battery_percent == 67);
            }
        }
        /* Two identical mice and one cable. Neither receiver may consume
         * the other's reading, even with USB between them in the scan. */
        for (int usb = 0; usb < 3; ++usb) {
            octans_proto_reading_t batch[3] = {radio, radio, radio};
            batch[usb] = cable;
            octans_proto_reading_t *second = &batch[usb == 2 ? 1 : 2];
            strcpy(second->stable_id, "373b:other");
            second->battery_percent = 38;
            octans_merge_state_t m;
            octans_device_view_t views[3] = {0};
            octans_merge_init(&m);
            octans_merge_apply(&m,batch,3,1000);
            ASSERT_EQ_INT(2,(int)octans_merge_export(&m,views,3));
            octans_proto_reading_t reversed[] = {*second, cable, radio};
            octans_merge_apply(&m,reversed,3,2000);
            ASSERT_EQ_INT(2,(int)octans_merge_export(&m,views,3));
            for (int i=0; i<2; ++i) {
                ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING,views[i].power_state);
                ASSERT_TRUE(views[i].battery_percent == 67 || views[i].battery_percent == 38);
            }
            ASSERT_TRUE(strcmp(views[0].id,views[1].id));
            octans_proto_reading_t unplugged[] = {radio, *second};
            octans_merge_apply(&m,unplugged,2,3000);
            ASSERT_EQ_INT(2,(int)octans_merge_export(&m,views,3));
            for (int i=0; i<2; ++i) {
                ASSERT_EQ_INT(OCTANS_CONN_DONGLE_24G,views[i].conn);
                ASSERT_TRUE((!strcmp(views[i].id,radio.stable_id) && views[i].battery_percent == 67) ||
                            (!strcmp(views[i].id,second->stable_id) && views[i].battery_percent == 38));
            }
        }
        if (zero) {
            /* ZERO + uses 129E, not 1154. Keep the two models separate. */
            nordic[9] = 8;
            octans_atk_apply_model(octans_atk_model_index(nordic,64,1), &radio);
            ASSERT_TRUE(!wcscmp(radio.name,L"ATK ZERO +"));
            octans_merge_state_t m;
            octans_merge_init(&m);
            octans_proto_reading_t pair[] = {radio,cable};
            octans_device_view_t views[2];
            octans_merge_apply(&m,pair,2,1000);
            ASSERT_EQ_INT(2,(int)octans_merge_export(&m,views,2));
        }
    }
}

static void test_atk_model_identity(void) {
    uint8_t compx[17] = {8,0x10,0,0,0,0,1,21};
    compx[16] = octans_crc_compx(compx);
    uint8_t nordic[64] = {8,0x72,0,8,0,0x4A,6,0,1,21};
    octans_proto_reading_t r = {.battery_percent=72, .stable_id="original"};
    octans_atk_apply_model(octans_atk_model_index(compx,17,0), &r);
    ASSERT_TRUE(!wcscmp(r.name, L"ATK A9 Air"));
    compx[0] = 9;
    ASSERT_TRUE(octans_atk_model_index(compx,17,0) > 0);
    compx[16] ^= 0x40;
    ASSERT_TRUE(octans_atk_model_index(compx,17,0) < 0);
    ASSERT_TRUE(octans_atk_model_index(nordic,63,1) < 0);
    octans_atk_apply_model(octans_atk_model_index(nordic,64,1), &r);
    ASSERT_TRUE(!wcscmp(r.name, L"ATK PHANTOM ULTIMATE"));
    nordic[10] = 1;
    ASSERT_TRUE(octans_atk_model_index(nordic,64,1) < 0);
    nordic[10] = 0; nordic[9] = 11;
    ASSERT_TRUE(octans_atk_model_index(nordic,64,1) < 0);
    nordic[9] = 255;
    octans_atk_apply_model(octans_atk_model_index(nordic,64,1), &r);
    ASSERT_TRUE(!wcscmp(r.name,L"ATK PHANTOM ULTIMATE") && r.battery_percent == 72 &&
                !strcmp(r.stable_id,"original"));
    octans_hid_info_t h = {.vid=0x373B,.pid=0x1155,.usage_page=0xFF05,.usage=1,.interface_num=3,
                            .input_len=64,.output_len=64};
    const proto_entry_t *entry = unique_protocol_entry(&h);
    ASSERT_TRUE(entry != NULL);
    if (!entry) return;
    octans_proto_reading_t pair[2];
    memset(h.group_key,'x',62);
    for (int i=0; i<2; ++i) {
        h.group_key[61] = (char)('A'+i);
        octans_proto_init_reading_from_entry(entry,&h,&pair[i]);
        pair[i].valid = 1; pair[i].battery_percent = (int8_t)(70+i);
        pair[i].power_state = OCTANS_PWR_DISCHARGING;
    }
    ASSERT_TRUE(pair[0].merge_by_stable_id && strcmp(pair[0].stable_id,pair[1].stable_id));
    octans_merge_state_t m;
    octans_merge_init(&m);
    octans_merge_apply(&m,pair,2,1000);
    octans_device_view_t views[2];
    ASSERT_EQ_INT(2,(int)octans_merge_export(&m,views,2));
}

static void test_atk_scyrox_receivers(void) {
    octans_hid_info_t info = {.vid = 0x373B, .interface_num = 1};
    octans_proto_reading_t reading;
    info.pid = 0x1303;
    info.usage_page = 0xFF02;
    info.usage = 2;
    info.input_len = info.output_len = 17;
    info.feature_len = 0;
    ASSERT_EQ_INT(VAR_ATK_COMPX_8K, first_matching_variant_two_pass(&info));
    const uint8_t sleeping_atk[17] = {8, 3, 0, 0, 0, 1, 0, 0x35, 0x40, 0xCC, 0, 0, 0, 0, 0, 0, 8};
    int online = 1;
    octans_reading_init(&reading);
    ASSERT_TRUE(octans_proto_parse_compx_link(sleeping_atk, sizeof(sleeping_atk), &online));
    ASSERT_EQ_INT(0, online);
    ASSERT_TRUE(!octans_proto_parse_compx(sleeping_atk, sizeof(sleeping_atk), &reading));
    ASSERT_TRUE(!reading.valid && reading.battery_percent < 0);
    octans_merge_state_t merge;
    octans_merge_init(&merge);
    octans_proto_reading_t samples[2];
    const proto_entry_t *entry = first_matching_entry_two_pass(&info);
    if (!entry) return;
    uint8_t battery[17] = {8, 4, 0, 0, 0, 2, 100, 0, 0x11, 0x21};
    for (int receiver = 0; receiver < 2; ++receiver) {
        strcpy(info.group_key, receiver ? "receiver2" : "receiver1");
        octans_proto_init_reading_from_entry(entry, &info, &samples[receiver]);
        battery[6] = (uint8_t)(100 - receiver);
        battery[16] = octans_crc_compx(battery);
        ASSERT_TRUE(octans_proto_parse_atk_compx_battery(battery, 17, &samples[receiver]));
        ASSERT_EQ_INT(4385, samples[receiver].voltage_mv);
    }
    ASSERT_TRUE(!octans_proto_parse_atk_compx_battery(sleeping_atk, 17, &reading));
    battery[2] = 1;
    battery[16] = octans_crc_compx(battery);
    ASSERT_TRUE(!octans_proto_parse_atk_compx_battery(battery, 17, &reading));
    octans_merge_apply(&merge, samples, 2, 1000);
    octans_device_view_t views[2];
    ASSERT_EQ_INT(2, (int)octans_merge_export(&merge, views, 2));
    ASSERT_TRUE(strcmp(views[0].id, views[1].id) != 0);
    info.usage_page = 0xFF04;
    ASSERT_EQ_INT(-1, first_matching_variant_two_pass(&info));
    info.vid = 0x395A;
    info.usage_page = 0xFF00;
    info.interface_num = 2;
    info.input_len = info.output_len = 64;
    const uint16_t receivers[] = {4, 10, 14};
    for (size_t index = 0; index < 3; ++index) {
        info.pid = receivers[index];
        ASSERT_EQ_INT(VAR_SCYROX_CARD, first_matching_variant_two_pass(&info));
        ASSERT_TRUE(octans_proto_skip_generic_iface(&info));
    }
    info.input_len = 63;
    ASSERT_EQ_INT(-1, first_matching_variant_two_pass(&info));
    uint8_t card[64] = {8, 0x2E};
    card[63] = 0x36;
    octans_reading_init(&reading);
    ASSERT_TRUE(octans_proto_parse_scyrox_card(card, 64, &reading));
    ASSERT_TRUE(reading.asleep && !reading.valid && reading.battery_percent == -1);
    octans_reading_init(&reading);
    card[4] = 95;
    card[6] = 1;
    card[63] = octans_crc_sum_range(card, 0, 62);
    ASSERT_TRUE(octans_proto_parse_scyrox_card(card, 64, &reading));
    ASSERT_EQ_INT(95, reading.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, reading.power_state);
    card[4] = 77;
    card[5] = card[6] = 1;
    ASSERT_TRUE(!octans_proto_parse_scyrox_card(card, 64, &reading));
    card[63] = octans_crc_sum_range(card, 0, 62);
    ASSERT_TRUE(octans_proto_parse_scyrox_card(card, 64, &reading));
    ASSERT_EQ_INT(77, reading.battery_percent);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, reading.power_state);
    ASSERT_TRUE(!octans_proto_parse_scyrox_card(card, 63, &reading));
    card[4] = 101;
    card[63] = octans_crc_sum_range(card, 0, 62);
    ASSERT_TRUE(!octans_proto_parse_scyrox_card(card, 64, &reading));
}

static void test_falcon_3_receiver(void) {
    octans_hid_info_t info = {.vid = 0x391D, .pid = 0x1A29, .interface_num = 0,
        .usage_page = 0xFFA0, .usage = 2, .input_len = 64, .output_len = 64};
    ASSERT_EQ_INT(VAR_INDEP_VGN_LDMS, first_matching_variant_two_pass(&info));
    ASSERT_TRUE(octans_proto_skip_generic_iface(&info));
    info.feature_len = 65;
    ASSERT_EQ_INT(-1, first_matching_variant_two_pass(&info));
    info.feature_len = 0;
    info.input_len = 33;
    ASSERT_EQ_INT(-1, first_matching_variant_two_pass(&info));
    uint8_t frame[64] = {0xA1, 0x50};
    octans_proto_reading_t r;
    octans_reading_init(&r);
    ASSERT_TRUE(!octans_proto_parse_vgn_ldms(frame, 64, &r));
    frame[1] = 2;
    frame[2] = 0x25;
    frame[3] = 0x5F;
    ASSERT_TRUE(!octans_proto_parse_vgn_ldms(frame, 64, &r));
    r.vid = 0x391Du;
    r.pid = 0x1A29u;
    ASSERT_TRUE(!octans_proto_parse_vgn_ldms(frame, 63, &r));
    frame[0] = 0xA0;
    ASSERT_TRUE(!octans_proto_parse_vgn_ldms(frame, 64, &r));
    frame[0] = 0xA1;
    ASSERT_TRUE(!octans_proto_parse_vgn_ldms(frame, 3, &r));
    ASSERT_TRUE(octans_proto_parse_vgn_ldms(frame, 64, &r));
    ASSERT_EQ_INT(95, r.battery_percent);
    frame[3] = 0;
    ASSERT_TRUE(!octans_proto_parse_vgn_ldms(frame, 64, &r));
}

static void test_vxe_r1_wireless_wired_and_merge(void) {
    /* 1. Verify official ATK HUB (atk.asar) CompX 2.4G receiver vs wired USB classification.
     * Regression guard: 3554:F58A is the 2.4G 1K dongle (must NOT be WIRED), while 3554:F58C
     * is the wired VXE R1 Pro/Pro Max mouse (must be ATK/VXE WIRED, never Compx ODM 2.4G). */
    static const struct { uint16_t vid, pid; int wired; } cases[] = {
        {0x3554u, 0xF58Au, 0}, {0x3554u, 0xF58Du, 0}, {0x3554u, 0xF58Eu, 0}, {0x3554u, 0xFB12u, 0},
        {0x3554u, 0xF503u, 0}, {0x3554u, 0xF505u, 0}, {0x3554u, 0xF50Bu, 0}, {0x373Bu, 0x1085u, 0},
        {0x3554u, 0xF58Cu, 1}, {0x3554u, 0xF58Fu, 1}, {0x3554u, 0xF502u, 1}, {0x3554u, 0xF506u, 1},
        {0x3554u, 0xF50Au, 1}, {0x373Bu, 0x1271u, 1}, {0x373Bu, 0x1272u, 1}, {0x373Bu, 0x1273u, 1},
    };
    const uint16_t pages[2] = {0xFF02u, 0xFF04u};
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        for (int pi = 0; pi < 2; ++pi) {
            octans_hid_info_t info = {0};
            info.vid = cases[i].vid;
            info.pid = cases[i].pid;
            info.usage_page = pages[pi];
            info.usage = 0x0002u;
            info.input_len = 17u;
            info.output_len = 17u;
            const proto_entry_t *e = first_matching_entry_two_pass(&info);
            if (info.vid == 0x373Bu && info.usage_page == 0xFF02u) {
                ASSERT_TRUE(e == NULL);
                continue;
            }
            ASSERT_TRUE(e != NULL);
            if (!e) continue;
            ASSERT_TRUE(strcmp(e->brand, "ATK/VXE") == 0);
            ASSERT_EQ_INT(info.pid, octans_dec16(e->pid, 2u));
            ASSERT_EQ_INT(pi ? TX_OUTPUT_INTR : TX_OUTPUT_REPORT, e->tx);
            ASSERT_EQ_INT(0x08, octans_dec8(e->report_id, 5u));
            int hits = 0;
            for (size_t p = 0; p < g_protocols_count; ++p)
                hits += octans_proto_matches_iface(&g_protocols[p], &info);
            ASSERT_EQ_INT(1, hits);  /* no second query via a wireless wildcard */
            ASSERT_EQ_INT((int)VAR_COMPX_A_OUTPUT, (int)e->variant);
            ASSERT_EQ_INT(cases[i].wired ? OCTANS_CONN_WIRED : OCTANS_CONN_DONGLE_24G, (int)e->conn);
            ASSERT_EQ_INT(cases[i].wired, (e->flags & PROTO_F_WIRED) != 0);
            info.is_bluetooth = 1;
            ASSERT_TRUE(!first_matching_entry_two_pass(&info));
            info.is_bluetooth = 0;
            info.is_system_exclusive = 1;
            ASSERT_TRUE(!first_matching_entry_two_pass(&info));
            info.is_system_exclusive = 0;
            info.usage = 1;
            ASSERT_TRUE(!first_matching_entry_two_pass(&info));
            info.usage = 2;
            info.input_len = 0;
            ASSERT_TRUE(!first_matching_entry_two_pass(&info));
            info.input_len = info.output_len = 0;
            info.feature_len = 8;
            ASSERT_TRUE(!first_matching_entry_two_pass(&info));
            info.feature_len = 0;
            info.input_len = info.output_len = 20;
            ASSERT_TRUE(!first_matching_entry_two_pass(&info));
            info.input_len = info.output_len = 64;
            ASSERT_TRUE(!first_matching_entry_two_pass(&info));
        }
    }

    /* Shared ODM neighbours retain their original transports and identities. */
    static const struct { uint16_t vid, pid, page, size; const char *brand; } neighbours[] = {
        {0x3554, 0xF512, 0xFF02, 17, "Kysona"},
        {0x3554, 0xF5F6, 0xFF02, 17, "Scyrox"},
        {0x25A7, 0xFA7C, 0xFF02, 17, "Pulsar"},
        {0x373B, 0x1147, 0xFFA0, 64, "ATK"},
    };
    for (size_t i = 0; i < sizeof(neighbours) / sizeof(neighbours[0]); ++i) {
        octans_hid_info_t info = {0};
        info.vid = neighbours[i].vid; info.pid = neighbours[i].pid;
        info.usage_page = neighbours[i].page; info.usage = 2;
        info.input_len = info.output_len = neighbours[i].size;
        const proto_entry_t *e = first_matching_entry_two_pass(&info);
        ASSERT_TRUE(e && !strcmp(e->brand, neighbours[i].brand));
    }

    /* 2. Switch from 2.4G dongle (3554:F58A, generic receiver name) to wired USB (3554:F58C)
     * must stay ONE card, update to Wired + Charging, keep alias and upgrade name. */
    octans_merge_state_t m = {0};
    octans_device_view_t views[4] = {0};
    octans_proto_reading_t rx;
    octans_reading_init(&rx);
    rx.valid = 1; rx.vid = 0x3554u; rx.pid = 0xF58Au;
    rx.kind = OCTANS_DEV_MOUSE; rx.conn = OCTANS_CONN_DONGLE_24G;
    rx.battery_percent = 74; rx.power_state = OCTANS_PWR_DISCHARGING;
    wcscpy(rx.brand, L"ATK/VXE");
    wcscpy(rx.name, L"Mouse 1K Dongle");
    strcpy(rx.stable_id, "3554:rx_f58a");
    octans_merge_apply(&m, &rx, 1, 1000);
    ASSERT_EQ_INT(1, (int)octans_merge_export(&m, views, 4));
    ASSERT_EQ_INT(OCTANS_CONN_DONGLE_24G, (int)views[0].conn);
    ASSERT_EQ_INT(0, octans_merge_set_alias(&m, views[0].id, L"My R1 Pro"));

    octans_proto_reading_t usb;
    octans_reading_init(&usb);
    usb.valid = 1; usb.vid = 0x3554u; usb.pid = 0xF58Cu;
    usb.kind = OCTANS_DEV_MOUSE; usb.conn = OCTANS_CONN_WIRED;
    usb.battery_percent = 75; usb.power_state = OCTANS_PWR_CHARGING;
    wcscpy(usb.brand, L"ATK/VXE");
    wcscpy(usb.name, L"VXE R1 PRO");
    strcpy(usb.stable_id, "3554:usb_f58c");
    octans_merge_apply(&m, &usb, 1, 16000);
    ASSERT_EQ_INT(1, (int)octans_merge_export(&m, views, 4));
    ASSERT_EQ_INT(OCTANS_CONN_WIRED, (int)views[0].conn);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, (int)views[0].power_state);
    ASSERT_EQ_INT(75, views[0].battery_percent);
    ASSERT_TRUE(wcscmp(views[0].brand, L"ATK/VXE") == 0);
    ASSERT_TRUE(wcscmp(views[0].name, L"My R1 Pro") == 0);

    /* 3. Simultaneous 2.4G dongle + wired USB charging must merge into ONE card preferring 2.4G. */
    octans_proto_reading_t both[2] = {rx, usb};
    octans_merge_apply(&m, both, 2, 31000);
    ASSERT_EQ_INT(1, (int)octans_merge_export(&m, views, 4));
    ASSERT_EQ_INT(OCTANS_CONN_DONGLE_24G, (int)views[0].conn);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, (int)views[0].power_state);
    ASSERT_TRUE(wcscmp(views[0].name, L"My R1 Pro") == 0);

    /* 4. Cross-VID pair (373B:1085 2.4G + 3554:F58F Wired SE+) merges cleanly. */
    octans_merge_state_t m2 = {0};
    octans_proto_reading_t se_rx = rx, se_usb = usb;
    se_rx.vid = 0x373Bu; se_rx.pid = 0x1085u; wcscpy(se_rx.name, L"VXE R1 Wireless"); strcpy(se_rx.stable_id, "373b:rx_1085");
    se_usb.vid = 0x3554u; se_usb.pid = 0xF58Fu; wcscpy(se_usb.name, L"VXE R1 SE+"); strcpy(se_usb.stable_id, "3554:usb_f58f");
    octans_proto_reading_t se_both[2] = {se_rx, se_usb};
    octans_merge_apply(&m2, se_both, 2, 1000);
    ASSERT_EQ_INT(1, (int)octans_merge_export(&m2, views, 4));
    ASSERT_EQ_INT(OCTANS_CONN_DONGLE_24G, (int)views[0].conn);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, (int)views[0].power_state);
    ASSERT_TRUE(wcscmp(views[0].name, L"VXE R1 SE+") == 0);

    char receiver_id[64];
    strcpy(receiver_id, views[0].id);
    octans_merge_init(&m2);
    octans_proto_reading_t usb_first[] = {se_usb, se_rx};
    octans_merge_apply(&m2, usb_first, 2, 1000);
    ASSERT_EQ_INT(1, octans_merge_export(&m2, views, 4));
    ASSERT_TRUE(!strcmp(receiver_id, views[0].id));
    ASSERT_EQ_INT(se_rx.pid, views[0].pid);
    ASSERT_EQ_INT(se_usb.battery_percent, views[0].battery_percent);
    ASSERT_EQ_INT(OCTANS_CONN_DONGLE_24G, views[0].conn);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, views[0].power_state);

    /* 5. Two distinct named models (VXE R1 Pro 2.4G vs VXE R1 SE+ Wired) must NOT falsely merge. */
    octans_merge_state_t m3 = {0};
    octans_proto_reading_t pro_rx = rx, se_only = se_usb;
    wcscpy(pro_rx.name, L"VXE R1 PRO");
    octans_proto_reading_t distinct[2] = {pro_rx, se_only};
    octans_merge_apply(&m3, distinct, 2, 1000);
    ASSERT_EQ_INT(2, (int)octans_merge_export(&m3, views, 4));
    octans_merge_init(&m3);
    wcscpy(distinct[0].name, L"VXE R1 PRO Receiver");
    octans_merge_apply(&m3, distinct, 2, 1000);
    ASSERT_EQ_INT(2, (int)octans_merge_export(&m3, views, 4));

    /* Start on USB, alternate enumeration order, unplug and reconnect. */
    octans_merge_init(&m);
    octans_merge_apply(&m, &usb, 1, 1000);
    ASSERT_EQ_INT(1, (int)octans_merge_export(&m, views, 4));
    char original[64];
    strcpy(original, views[0].id);
    octans_merge_set_alias(&m, original, L"Desk");
    octans_proto_reading_t reversed[] = {usb, rx};
    reversed[0].power_state = OCTANS_PWR_FULL;
    reversed[0].battery_percent = 100;
    for (int i = 0; i < 6; ++i) {
        octans_merge_apply(&m, i % 2 ? both : reversed, 2, 2000 + i * 1000);
        ASSERT_EQ_INT(1, (int)octans_merge_export(&m, views, 4));
        ASSERT_EQ_INT(OCTANS_CONN_DONGLE_24G, views[0].conn);
        ASSERT_EQ_INT(rx.pid, views[0].pid);
        ASSERT_EQ_INT(i % 2 ? 75 : 100, views[0].battery_percent);
        ASSERT_EQ_INT(i % 2 ? OCTANS_PWR_CHARGING : OCTANS_PWR_FULL, views[0].power_state);
        ASSERT_TRUE(!strcmp(original, views[0].id) && !wcscmp(L"Desk", views[0].name));
    }
    octans_merge_apply(&m, &rx, 1, 9000);
    ASSERT_EQ_INT(1, (int)octans_merge_export(&m, views, 4));
    ASSERT_TRUE(!strcmp(original, views[0].id) && !wcscmp(L"Desk", views[0].name));
    ASSERT_EQ_INT(74, views[0].battery_percent);
    both[0].valid = 0;
    both[0].offline = 1;
    octans_merge_apply(&m, both, 2, 10000);
    ASSERT_EQ_INT(1, (int)octans_merge_export(&m, views, 4));
    ASSERT_EQ_INT(OCTANS_CONN_WIRED, views[0].conn);
    ASSERT_TRUE(!strcmp(original, views[0].id) && !wcscmp(L"Desk", views[0].name));

    /* Two identical receiver names, swapped order. A third ambiguous USB
     * reading must not replace either receiver's battery or alias. */
    octans_merge_init(&m);
    octans_proto_reading_t group[] = {rx, rx, usb};
    strcpy(group[1].stable_id, "3554:second");
    group[1].battery_percent = 17;
    octans_merge_apply(&m, group, 2, 1000);
    ASSERT_EQ_INT(2, (int)octans_merge_export(&m, views, 4));
    for (int i = 0; i < 2; ++i)
        octans_merge_set_alias(&m, views[i].id, views[i].battery_percent == 17 ? L"B" : L"A");
    group[0] = group[1];
    group[1] = rx;
    octans_merge_apply(&m, group, 3, 2000);
    ASSERT_EQ_INT(3, (int)octans_merge_export(&m, views, 4));
    int correct = 0;
    for (int i = 0; i < 3; ++i) {
        if (!wcscmp(views[i].name, L"A") && views[i].battery_percent == 74) correct |= 1;
        if (!wcscmp(views[i].name, L"B") && views[i].battery_percent == 17) correct |= 2;
        if (views[i].conn == OCTANS_CONN_WIRED && views[i].battery_percent == 75) correct |= 4;
    }
    ASSERT_EQ_INT(7, correct);

    /* A generic dongle label cannot bridge the R1 and Dragonfly F1 lines. */
    octans_merge_init(&m);
    group[0] = rx;
    group[1] = usb;
    group[1].pid = 0xF502;
    wcscpy(group[1].name, L"ATK Dragonfly F1 PRO");
    octans_merge_apply(&m, group, 2, 1000);
    ASSERT_EQ_INT(2, (int)octans_merge_export(&m, views, 4));
    octans_merge_init(&m);
    group[0].pid = 0xF505;
    wcscpy(group[0].name, L"Mouse 4K Dongle");
    octans_merge_apply(&m, group, 2, 1000);
    ASSERT_EQ_INT(1, (int)octans_merge_export(&m, views, 4));
    ASSERT_EQ_INT(OCTANS_CONN_DONGLE_24G, views[0].conn);
    ASSERT_EQ_INT(OCTANS_PWR_CHARGING, views[0].power_state);
}

extern int octans_autostart_xml_escape(const wchar_t *, wchar_t *, size_t);
extern int octans_autostart_task_matches(const wchar_t *, const wchar_t *, const wchar_t *, const wchar_t *);

static void test_autostart_xml(void) {
    wchar_t dir[64], exe[80];
    ASSERT_TRUE(!octans_autostart_xml_escape(L"&", dir, 5));
    ASSERT_TRUE(octans_autostart_xml_escape(L"C:\\中文 & A's", dir, 64));
    ASSERT_TRUE(!wcscmp(dir, L"C:\\中文 &amp; A's"));
    ASSERT_TRUE(octans_autostart_xml_escape(L"C:\\中文 & A's\\Octans.exe", exe, 80));
    wchar_t xml[] =
        L"<LogonTrigger><Enabled>true</Enabled><UserId>S-1-2</UserId></LogonTrigger>"
        L"<Principal id=\"Author\"><UserId>S-1-2</UserId><LogonType>InteractiveToken</LogonType></Principal>"
        L"<DisallowStartIfOnBatteries>false</DisallowStartIfOnBatteries>"
        L"<StopIfGoingOnBatteries>false</StopIfGoingOnBatteries>"
        L"<ExecutionTimeLimit>PT0S</ExecutionTimeLimit><Priority>5</Priority>"
        L"<Command>C:\\中文 &amp; A's\\Octans.exe</Command><Arguments>--silent</Arguments>"
        L"<WorkingDirectory>C:\\中文 &amp; A's</WorkingDirectory>";
    ASSERT_TRUE(octans_autostart_task_matches(xml, L"S-1-2", exe, dir));
    ASSERT_TRUE(!octans_autostart_task_matches(xml, L"S-1-2", L"D:\\Octans.exe", dir));
    ASSERT_TRUE(!octans_autostart_task_matches(xml, L"S-1-2", exe, L"C:\\"));
    ASSERT_TRUE(!octans_autostart_task_matches(xml, L"S-1-20", exe, dir));
    wchar_t *priority = wcsstr(xml, L"<Priority>5") + 10;
    *priority = L'7';
    ASSERT_TRUE(!octans_autostart_task_matches(xml, L"S-1-2", exe, dir));
    *priority = L'5';
    wchar_t *off = wcsstr(xml, L"true</Enabled>");
    /* Replace the enable flag in a separate buffer with room for the extra character. */
    wchar_t disabled[sizeof(xml) / sizeof(*xml) + 1];
    wmemcpy(disabled, xml, off - xml);
    wcscpy(disabled + (off - xml), L"false");
    wcscat(disabled, off + 4);
    ASSERT_TRUE(!octans_autostart_task_matches(disabled, L"S-1-2", exe, dir));
}

static void test_round_20261224_fixes_and_adaptations(void) {
    octans_proto_reading_t r;
    octans_hid_info_t info;

    /* 1. #120 / #273: ROSESELSA First Angel / Seraphim (38FF:0001) multi-LTV + over-ear headset */
    {
        /* #120 live single-LTV headset reply: 97% discharging (sum 0..6 = 0x4E) */
        uint8_t h_single[64] = {0xDD, 0x00, 0x04, 0x0C, 0x00, 0x00, 0x61, 0x4E, 0xAA};
        octans_reading_init(&r);
        ASSERT_EQ_INT(1, octans_proto_parse_rose_angel(h_single, 64u, 0x00u, &r));
        ASSERT_EQ_INT(97, (int)r.battery_percent);
        ASSERT_EQ_INT((int)OCTANS_DEV_HEADSET, (int)r.kind);
        ASSERT_EQ_INT(0, (int)r.battery_parts);
        ASSERT_EQ_INT((int)OCTANS_PWR_DISCHARGING, (int)r.power_state);
        /* Single-LTV still requires matching seq. */
        octans_reading_init(&r);
        ASSERT_EQ_INT(0, octans_proto_parse_rose_angel(h_single, 64u, 0x01u, &r));

        /* Over-ear charging bit 7 (85% charging, 100% full). */
        h_single[6] = 0x80u | 85u;
        h_single[7] = octans_crc_sum_range(h_single, 0u, 6u);
        octans_reading_init(&r);
        ASSERT_EQ_INT(1, octans_proto_parse_rose_angel(h_single, 64u, 0x00u, &r));
        ASSERT_EQ_INT(85, (int)r.battery_percent);
        ASSERT_EQ_INT((int)OCTANS_DEV_HEADSET, (int)r.kind);
        ASSERT_EQ_INT((int)OCTANS_PWR_CHARGING, (int)r.power_state);
        h_single[6] = 0x80u | 100u;
        h_single[7] = octans_crc_sum_range(h_single, 0u, 6u);
        octans_reading_init(&r);
        ASSERT_EQ_INT(1, octans_proto_parse_rose_angel(h_single, 64u, 0x00u, &r));
        ASSERT_EQ_INT(100, (int)r.battery_percent);
        ASSERT_EQ_INT((int)OCTANS_PWR_FULL, (int)r.power_state);

        /* #273 live multi-LTV push with sum(2..pos-1): 0D + 0C(00 00 50 = 80%) */
        uint8_t h_multi[64] = {
            0xDD, 0x00, 0x04, 0x0D, 0x05, 0x01, 0x02,
            0x04, 0x0C, 0x00, 0x00, 0x50, 0x00, 0xAA
        };
        h_multi[12] = octans_crc_sum_range(h_multi, 2u, 11u);
        octans_reading_init(&r);
        ASSERT_EQ_INT(1, octans_proto_parse_rose_angel(h_multi, 64u, 0x05u, &r));
        ASSERT_EQ_INT(80, (int)r.battery_percent);
        ASSERT_EQ_INT((int)OCTANS_DEV_HEADSET, (int)r.kind);
        ASSERT_EQ_INT(0, (int)r.battery_parts);
        ASSERT_EQ_INT((int)OCTANS_PWR_DISCHARGING, (int)r.power_state);

        /* Power-off event DD 01 02 44 00 46 AA must not parse as battery. */
        uint8_t h_off[64] = {0xDD, 0x01, 0x02, 0x44, 0x00, 0x46, 0xAA};
        octans_reading_init(&r);
        ASSERT_EQ_INT(0, octans_proto_parse_rose_angel(h_off, 64u, 0x01u, &r));
    }

    /* 2. #242: SteelSeries Nova 5 (1038:2232) must never fall through to 1038:FFFF mouse wildcard */
    {
        static const uint16_t ss_audio_pids[] = {0x2232u, 0x2253u, 0x2269u, 0x226Du, 0x220Eu, 0x230Au, 0x2317u};
        for (size_t k = 0; k < sizeof(ss_audio_pids) / sizeof(ss_audio_pids[0]); ++k) {
            memset(&info, 0, sizeof(info));
            info.vid = 0x1038u; info.pid = ss_audio_pids[k];
            info.usage_page = 0xFFC0u; info.usage = 0x0001u;
            info.interface_num = 3; info.input_len = 64u; info.output_len = 64u;
            int wild_hit = 0;
            for (size_t i = 0; i < g_protocols_count; ++i) {
                if (octans_dec16(g_protocols[i].pid, 2u) == 0xFFFFu &&
                    octans_proto_matches_iface(&g_protocols[i], &info)) {
                    wild_hit = 1;
                }
            }
            ASSERT_EQ_INT(0, wild_hit);
        }
        /* Non-audio SteelSeries mouse (e.g. Aerox 3 1038:1838 on MI_01) still matches VAR_SS_AEROX wildcard. */
        ASSERT_EQ_INT((int)VAR_SS_AEROX, first_matching_variant(0x1038u, 0x1838u, 0xFFC0u, 0x0001u, 1));
    }

    /* 3. #247 / #274: Rapoo VT3S (24AE:1411/4611), 513B OTA rejection, and A HUB 2.0 Nordic batch */
    {
        /* Exact live #274 frame on 24AE:1411 MI=1 UP=FF00:0002 IN=19: 96% discharging, usbPid=0x4611 */
        const uint8_t vt3s_live[19] = {
            0x07, 0x10, 0x01, 0xD0, 0x07, 0xD0, 0x07, 0x01, 0x60, 0x00,
            0x03, 0x01, 0x00, 0x11, 0x46, 0x11, 0x02, 0x02, 0xC3
        };
        octans_reading_init(&r);
        r.vid = 0x24AEu; r.pid = 0x1411u;
        ASSERT_EQ_INT(1, octans_parse_rapoo_v2_push(vt3s_live, sizeof(vt3s_live), &r));
        ASSERT_EQ_INT(96, (int)r.battery_percent);
        ASSERT_EQ_INT((int)OCTANS_PWR_DISCHARGING, (int)r.power_state);
        ASSERT_EQ_INT((int)OCTANS_CONN_DONGLE_24G, (int)r.conn);
        /* Wrong embedded model PID rejected. */
        octans_reading_init(&r);
        r.vid = 0x24AEu; r.pid = 0x1464u;
        ASSERT_EQ_INT(0, octans_parse_rapoo_v2_push(vt3s_live, sizeof(vt3s_live), &r));

        /* 513B OTA collection (hid=9 in #274) must match zero Rapoo rows. */
        memset(&info, 0, sizeof(info));
        info.vid = 0x24AEu; info.pid = 0x1411u;
        info.usage_page = 0xFF00u; info.usage = 0x0001u;
        info.interface_num = 2; info.input_len = 513u; info.output_len = 513u;
        ASSERT_EQ_INT(-1, first_matching_variant_info(&info));
        /* Also test unknown 24AE PID with 513B input_len never matches wildcard Rapoo. */
        info.pid = 0x1499u; info.usage = 0x0002u;
        ASSERT_EQ_INT(-1, first_matching_variant_info(&info));

        /* Valid 19B FF00:0002 VT3S & A HUB 2.0 Nordic models match VAR_RAPOO_MOUSE_R7. */
        static const uint16_t ahub_pids[] = {0x1411u, 0x4611u, 0x14A2u, 0x1415u, 0x1422u, 0x1B04u, 0x4B04u, 0x1451u, 0x1413u, 0x146Cu, 0x1414u, 0x1453u};
        for (size_t k = 0; k < sizeof(ahub_pids) / sizeof(ahub_pids[0]); ++k) {
            memset(&info, 0, sizeof(info));
            info.vid = 0x24AEu; info.pid = ahub_pids[k];
            info.usage_page = 0xFF00u; info.usage = 0x0002u;
            info.interface_num = 1; info.input_len = 19u; info.output_len = 19u;
            ASSERT_EQ_INT((int)VAR_RAPOO_MOUSE_R7, first_matching_variant_info(&info));
        }
    }

    /* 4. #276: Machenike L8 Max NearLink (369B:0044) & Wired (369B:0043) + merge + offline stability + BT kind */
    {
        memset(&info, 0, sizeof(info));
        info.vid = 0x369Bu; info.pid = 0x0044u;
        info.usage_page = 0xFFA0u; info.usage = 0x0002u;
        info.interface_num = 2; info.input_len = 64u; info.output_len = 64u;
        const proto_entry_t *nl = NULL, *wd = NULL;
        int wild_hit = 0;
        for (size_t i = 0; i < g_protocols_count; ++i) {
            if (octans_proto_matches_iface(&g_protocols[i], &info)) {
                if (octans_dec16(g_protocols[i].pid, 2u) == 0xFFFFu) wild_hit = 1;
                else if (!nl) nl = &g_protocols[i];
            }
        }
        ASSERT_TRUE(nl != NULL && nl->conn == OCTANS_CONN_NEARLINK && !wild_hit);
        info.pid = 0x0043u;
        for (size_t i = 0; i < g_protocols_count; ++i) {
            if (octans_proto_matches_iface(&g_protocols[i], &info)) {
                if (octans_dec16(g_protocols[i].pid, 2u) == 0xFFFFu) wild_hit = 1;
                else if (!wd) wd = &g_protocols[i];
            }
        }
        ASSERT_TRUE(wd != NULL && wd->conn == OCTANS_CONN_WIRED && (wd->flags & PROTO_F_WIRED) && !wild_hit);

        /* Replay exact #276 frames: online 95%, offline A1 50 00, wired 0xBC charging. */
        const uint8_t l8_nl[18] = {0xA1, 0x50, 0x01, 0x03, 0x0D, 0x02, 0x04, 0x25, 0x5F, 0x44, 0x03, 0x02, 0x02, 0x06, 0x04, 0x01, 0x00, 0x37};
        const uint8_t l8_off[18] = {0xA1, 0x50, 0x00, 0x00};
        const uint8_t l8_usb[18] = {0xA1, 0x50, 0x02, 0x03, 0x0D, 0x02, 0x04, 0x25, 0xBC, 0x44, 0x03, 0x03, 0x02, 0x06, 0x04, 0x01, 0x00, 0x37};
        octans_proto_reading_t batch[2];
        octans_reading_init(&batch[0]);
        batch[0].vid = 0x369Bu; batch[0].pid = 0x0044u; batch[0].kind = OCTANS_DEV_MOUSE;
        batch[0].conn = OCTANS_CONN_NEARLINK; wcscpy(batch[0].name, L"Machenike L8 Max");
        strcpy(batch[0].stable_id, "369b:0044:nl");
        ASSERT_EQ_INT(1, octans_proto_parse_machenike_iton(l8_nl, sizeof(l8_nl), &batch[0]));
        ASSERT_EQ_INT(95, (int)batch[0].battery_percent);
        ASSERT_EQ_INT((int)OCTANS_PWR_DISCHARGING, (int)batch[0].power_state);

        octans_reading_init(&batch[1]);
        batch[1].vid = 0x369Bu; batch[1].pid = 0x0043u; batch[1].kind = OCTANS_DEV_MOUSE;
        batch[1].conn = OCTANS_CONN_WIRED; wcscpy(batch[1].name, L"Machenike L8 Max");
        strcpy(batch[1].stable_id, "369b:0043:usb");
        ASSERT_EQ_INT(1, octans_proto_parse_machenike_iton(l8_usb, sizeof(l8_usb), &batch[1]));
        ASSERT_EQ_INT((int)OCTANS_PWR_CHARGING, (int)batch[1].power_state);

        /* Dual-mode merge: 0044 NearLink + 0043 Wired collapse to 1 card showing NearLink + charging. */
        octans_merge_state_t ms;
        octans_merge_init(&ms);
        octans_device_view_t views[4];
        octans_merge_apply(&ms, batch, 2u, 1000u);
        ASSERT_EQ_INT(1, (int)octans_merge_export(&ms, views, 4u));
        ASSERT_EQ_INT((int)OCTANS_CONN_NEARLINK, (int)views[0].conn);
        ASSERT_EQ_INT((int)OCTANS_PWR_CHARGING, (int)views[0].power_state);

        ASSERT_TRUE(views[0].battery_percent == 95 && !views[0].is_estimated && views[0].pid == 0x0044);
        octans_proto_reading_t reverse[] = {batch[1],batch[0]};
        octans_merge_init(&ms);
        octans_merge_apply(&ms,reverse,2,1000);
        ASSERT_EQ_INT(1,octans_merge_export(&ms,views,4));
        ASSERT_TRUE(views[0].battery_percent == 95 && views[0].conn == OCTANS_CONN_NEARLINK &&
                    views[0].power_state == OCTANS_PWR_CHARGING && !views[0].is_estimated);
        /* Offline stability: explicit OFFLINE must not flip to SLEEPING on a later silent tick. */
        octans_reading_init(&batch[0]);
        batch[0].vid = 0x369Bu; batch[0].pid = 0x0044u; batch[0].kind = OCTANS_DEV_MOUSE;
        batch[0].conn = OCTANS_CONN_NEARLINK; wcscpy(batch[0].name, L"Machenike L8 Max");
        strcpy(batch[0].stable_id, "369b:0044:nl");
        ASSERT_EQ_INT(1, octans_proto_parse_machenike_iton(l8_off, sizeof(l8_off), &batch[0]));
        ASSERT_EQ_INT(1, batch[0].offline);
        octans_merge_apply(&ms, &batch[0], 1u, 16000u);
        ASSERT_EQ_INT(1, (int)octans_merge_export(&ms, views, 4u));
        ASSERT_EQ_INT((int)OCTANS_PWR_OFFLINE, (int)views[0].power_state);
        octans_merge_apply(&ms, NULL, 0u, 31000u);
        ASSERT_EQ_INT(1, (int)octans_merge_export(&ms, views, 4u));
        ASSERT_EQ_INT((int)OCTANS_PWR_OFFLINE, (int)views[0].power_state);

        /* Bluetooth name inference for L8 Max. */
        ASSERT_EQ_INT((int)OCTANS_DEV_MOUSE, (int)octans_bt_infer_kind(L"L8 Max", 0u, 0, 0));
    }

    /* 5. #275: Lenovo Legion M600 / M600s / M600s Qi (17EF:60E6/60E5, 6135/6133/6140, 6138/6136/6141) */
    {
        uint8_t req[65];
        octans_proto_build_lenovo_m600(0x0Bu, req);
        ASSERT_EQ_INT(0x00, req[0]);
        ASSERT_EQ_INT(0x0B, req[1]);
        ASSERT_EQ_INT(0x00, req[2]);

        memset(&info, 0, sizeof(info));
        info.vid = 0x17EFu; info.pid = 0x60E6u;
        info.usage_page = 0x0001u; info.usage = 0x0000u;
        info.interface_num = 2; info.input_len = 65u; info.output_len = 65u;
        ASSERT_EQ_INT((int)VAR_INDEP_LENOVO_M600, first_matching_variant_info(&info));
        info.interface_num = 1;
        ASSERT_EQ_INT(-1, first_matching_variant_info(&info));
        info.interface_num = 2; info.pid = 0x60E5u;
        ASSERT_EQ_INT((int)VAR_INDEP_LENOVO_M600, first_matching_variant_info(&info));
        info.pid = 0x6135u;
        ASSERT_EQ_INT((int)VAR_INDEP_LENOVO_M600, first_matching_variant_info(&info));
        info.pid = 0x6136u;
        ASSERT_EQ_INT((int)VAR_INDEP_LENOVO_M600, first_matching_variant_info(&info));

        /* 65B with leading Report ID 0x00: wireless 78%, 3950 mV */
        uint8_t rep65[65] = {0x00, 0x0B, 0x00, 0x6E, 0x0F, 78u};
        octans_reading_init(&r);
        ASSERT_EQ_INT(1, octans_proto_parse_lenovo_m600(rep65, 65u, 0x60E6u, 0, &r));
        ASSERT_EQ_INT(78, (int)r.battery_percent);
        ASSERT_EQ_INT(3950, (int)r.voltage_mv);
        ASSERT_EQ_INT(0, (int)r.is_estimated);
        ASSERT_EQ_INT((int)OCTANS_PWR_DISCHARGING, (int)r.power_state);

        /* Wired M600 voltage bucketing (ldm_m600.dll: <=0xE92 20%, <=0xECD 40%, <=0xF29 60%, <=0x100D 80%, > 100%) */
        uint8_t wired64[64] = {0x0B, 0x00, 0x20, 0x0F, 55u}; /* 0x0F20 = 3872 mV -> 60% */
        octans_reading_init(&r);
        ASSERT_EQ_INT(1, octans_proto_parse_lenovo_m600(wired64, 64u, 0x60E5u, 1, &r));
        ASSERT_EQ_INT(60, (int)r.battery_percent);
        ASSERT_EQ_INT(1, (int)r.is_estimated);
        ASSERT_EQ_INT((int)OCTANS_PWR_CHARGING, (int)r.power_state);

        /* The measured radio level wins over the USB voltage bucket. */
        static const struct { uint16_t radio, cable; const wchar_t *name; } pairs[] = {
            {0x60E6,0x60E5,L"Legion M600"}, {0x6135,0x6133,L"Legion M600s"},
            {0x6140,0x6133,L"Legion M600s"}, {0x6138,0x6136,L"Legion M600s Qi"},
            {0x6141,0x6136,L"Legion M600s Qi"}
        };
        for (size_t k=0;k<ARRAYSIZE(pairs);++k) for (int order=0;order<2;++order) {
            octans_merge_state_t ms;
            octans_merge_init(&ms);
            octans_device_view_t views[2];
            octans_proto_reading_t batch[2];
            for (int usb=0;usb<2;++usb) {
                octans_proto_reading_t *m=&batch[usb^order];
                octans_reading_init(m);
                m->kind=OCTANS_DEV_MOUSE;
                m->vid=0x17EF;
                m->pid=usb ? pairs[k].cable : pairs[k].radio;
                m->conn=usb ? OCTANS_CONN_WIRED : OCTANS_CONN_DONGLE_24G;
                wcscpy(m->name,pairs[k].name);
                strcpy(m->stable_id,usb ? "17ef:cable" : "17ef:radio");
                ASSERT_TRUE(octans_proto_parse_lenovo_m600(usb ? wired64 : rep65,
                            usb ? 64 : 65,m->pid,usb,m));
            }
            octans_merge_apply(&ms,batch,2,1000);
            ASSERT_EQ_INT(1,octans_merge_export(&ms,views,2));
            ASSERT_EQ_INT(3950,views[0].voltage_mv);
            batch[order^1].power_state=OCTANS_PWR_FULL;
            batch[order^1].battery_percent=100;
            octans_merge_apply(&ms,batch,2,16000);
            ASSERT_EQ_INT(1,octans_merge_export(&ms,views,2));
            ASSERT_TRUE(views[0].conn==OCTANS_CONN_DONGLE_24G && views[0].pid==pairs[k].radio &&
                        views[0].battery_percent==78 && !views[0].is_estimated &&
                        views[0].power_state==OCTANS_PWR_CHARGING);
        }

        /* Wired M600s full (>= 0x1004 mV -> 100% FULL) */
        wired64[2] = 0x68u; wired64[3] = 0x10u; /* 4200 mV */
        octans_reading_init(&r);
        ASSERT_EQ_INT(1, octans_proto_parse_lenovo_m600(wired64, 64u, 0x6133u, 1, &r));
        ASSERT_EQ_INT(100, (int)r.battery_percent);
        ASSERT_EQ_INT((int)OCTANS_PWR_FULL, (int)r.power_state);

        /* Asleep / wireless link disconnected (0x0E p[2]=0 or 0x0B zeroed) */
        uint8_t disc[65] = {0x00, 0x0E, 0x00, 0x00};
        octans_reading_init(&r);
        ASSERT_EQ_INT(1, octans_proto_parse_lenovo_m600(disc, 65u, 0x60E6u, 0, &r));
        ASSERT_EQ_INT(1, r.asleep);
        ASSERT_EQ_INT((int)OCTANS_PWR_SLEEPING, (int)r.power_state);
    }

    /* 6. #270: Inphic BYKC (32C2:0027) CMD_GetMouseModelInfo 0E 61 exact model identification */
    {
        uint8_t mreq[16];
        octans_proto_build_inphic_bykc_model(mreq);
        ASSERT_EQ_INT(0x0E, mreq[0]);
        ASSERT_EQ_INT(0x61, mreq[1]);
        /* Exact live #270 L636 frame: 00 71 03 72 -> Inphic IN7 Pro */
        const uint8_t mrep[32] = {
            0x0E, 0x61, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x71,
            0x03, 0x72, 0xE6, 0x02, 0x00, 0x04, 'B', 'Y', 'K', 'C', '-', 'V', '1', '0', 0, 0
        };
        uint32_t mid = 0u;
        ASSERT_EQ_INT(1, octans_proto_parse_inphic_bykc_model(mrep, sizeof(mrep), &mid));
        ASSERT_EQ_INT(0x00710372, (int)mid);
        ASSERT_TRUE(strcmp(octans_proto_inphic_bykc_model_name(mid), "Inphic IN7 Pro") == 0);
        ASSERT_TRUE(strcmp(octans_proto_inphic_bykc_model_name(0x00710288u), "Inphic IN7") == 0);
        ASSERT_TRUE(strcmp(octans_proto_inphic_bykc_model_name(0x00719999u), "Inphic Wireless Mouse") == 0);
        ASSERT_TRUE(octans_proto_inphic_bykc_model_name(0x01660004u) == NULL);
    }

    /* 7. #267 safe user_rules fixes: explicit conn separates BT vs USB, open_error rejected */
    {
        octans_user_rule_t ur;
        ASSERT_EQ_INT(1, (int)octans_user_rules_parse_text(
            L"[BtCheck]\r\nvid=ABCD\r\npid=1234\r\nconn=2.4g\r\ntx=listen\r\nbatt_offset=2\r\n", &ur, 1u));
        ASSERT_EQ_INT(1, ur.has_conn);
        memset(&info, 0, sizeof(info));
        info.vid = 0xABCDu; info.pid = 0x1234u;
        info.is_bluetooth = 1;
        ASSERT_EQ_INT(0, octans_user_rule_matches_iface(&ur, &info));
        info.is_bluetooth = 0;
        ASSERT_EQ_INT(1, octans_user_rule_matches_iface(&ur, &info));
        info.open_error = 5;
        octans_reading_init(&r);
        ASSERT_EQ_INT(0, octans_user_rule_query_iface(&ur, &info, 10u, &r, NULL, 0u, NULL));
    }

    /* 8. Bilibili official desktop-driver batch: VGN Falcon 3 Extreme, Beitong KP40 series, HECATE 1.2.2 */
    {
        /* VGN Falcon 3 Extreme / Extreme+ (VHUB 4.0.10) */
        const uint16_t falcons[] = {0x1A2A,0x102E,0x1037};
        for (int k=0;k<3;k++) {
            octans_hid_info_t mouse = {.vid=0x391D,.pid=falcons[k],.usage_page=0xFFA0,.usage=2,
                .interface_num=1,.input_len=64,.output_len=64,.path=L"hid#pid&mi_01&col01#test"};
            int hits=0;
            for (size_t j=0;j<g_protocols_count;j++)
                if (octans_proto_matches_iface(g_protocols+j,&mouse)) {
                    ++hits;
                    ASSERT_EQ_INT(VAR_INDEP_VGN_LDMS,g_protocols[j].variant);
                    ASSERT_EQ_INT(k ? OCTANS_CONN_WIRED : OCTANS_CONN_DONGLE_24G,g_protocols[j].conn);
                }
            ASSERT_EQ_INT(1,hits);
            ASSERT_TRUE(octans_proto_skip_generic_iface(&mouse));
            mouse.is_bluetooth=1;
            ASSERT_EQ_INT(-1,first_matching_variant_info(&mouse));
            mouse.is_bluetooth=0; mouse.feature_len=65;
            ASSERT_EQ_INT(-1,first_matching_variant_info(&mouse));
            mouse.feature_len=0; mouse.interface_num=4;
            ASSERT_EQ_INT(-1,first_matching_variant_info(&mouse));
            mouse.interface_num=1; wcscpy(mouse.path,L"hid#pid&mi_01&col02#test");
            ASSERT_EQ_INT(-1,first_matching_variant_info(&mouse));
            octans_proto_reading_t v={.vid=0x391D,.pid=falcons[k]};
            uint8_t frame[64]={0xA1,2,0x25,95};
            ASSERT_TRUE(octans_proto_parse_vgn_ldms(frame,64,&v) && v.battery_percent==95);
            frame[0]=0xA0;
            ASSERT_TRUE(octans_proto_parse_vgn_ldms(frame,33,&v));
            frame[0]=0xA2;
            ASSERT_TRUE(!octans_proto_parse_vgn_ldms(frame,33,&v));
        }

        /* Beitong KP40 encrypted series (iControl kp40b/b1/b1w/b2) + plain KP40D series */
        static const uint16_t kp40_enc[] = {0x5146u, 0x5145u, 0x5155u, 0x5154u, 0x515Eu, 0x515Du, 0x516Au, 0x5169u};
        for (size_t k = 0; k < sizeof(kp40_enc) / sizeof(kp40_enc[0]); ++k) {
            memset(&info, 0, sizeof(info));
            info.vid = 0x20BCu; info.pid = kp40_enc[k];
            info.usage_page = 0x00FFu; info.usage = 0x0003u;
            info.interface_num = 1; info.input_len = 64u; info.output_len = 64u;
            wcscpy(info.product, L"BEITONG KP40");
            ASSERT_EQ_INT((int)VAR_INDEP_BEITONG_KP40A, first_matching_variant_info(&info));
            ASSERT_EQ_INT(1, octans_proto_skip_generic_iface(&info));
        }
        static const uint16_t kp40_plain[] = {0x515Bu, 0x5163u, 0x5164u, 0x5165u, 0x5166u};
        for (size_t k = 0; k < sizeof(kp40_plain) / sizeof(kp40_plain[0]); ++k) {
            ASSERT_EQ_INT((int)VAR_INDEP_BEITONG_KP40, first_matching_variant(0x20BCu, kp40_plain[k], 0x00FFu, 0x0003u, 1));
        }

        /* HECATE 1.2.2 verified additions */
        const uint16_t audio[] = {0xA213,0xA249,0xA24A,0xA22F};
        for (int k=0;k<4;k++) {
            octans_hid_info_t hs={.vid=0x35BB,.pid=audio[k],.usage_page=0xFF02,.usage=2,
                .interface_num=3,.input_len=64,.output_len=64};
            wcscpy(hs.path, k<2 ? L"hid#dev&mi_03&col03#x" : L"hid#dev&mi_03&col02#x");
            ASSERT_EQ_INT(k==3 ? VAR_INDEP_HECATE_TWS : VAR_INDEP_HECATE_HEADSET,
                          first_matching_variant_info(&hs));
            wcscpy(hs.path,L"hid#dev&mi_03&col04#x");
            ASSERT_EQ_INT(-1,first_matching_variant_info(&hs));
        }
        octans_hid_info_t mouse={.vid=0x35BB,.pid=0xD019,.usage_page=0xFF02,.usage=2,
            .interface_num=1,.input_len=17,.output_len=17};
        ASSERT_EQ_INT(VAR_COMPX_A_OUTPUT,first_matching_variant_info(&mouse));
        mouse.input_len=mouse.output_len=64;
        ASSERT_EQ_INT(-1,first_matching_variant_info(&mouse));
    }
}

static void test_rapoo_nordic_routes(void) {
    const uint16_t ids[] = {0x14A9,0x46A9,0x1421,0x4621,0x1411,0x4611};
    for (unsigned k=0;k<sizeof(ids)/sizeof(*ids);k++) {
        octans_hid_info_t h={.vid=0x24AE,.pid=ids[k],.usage_page=0xFF00,.usage=2,
            .input_len=19,.output_len=19,.interface_num=1};
        int hits=0;
        for (size_t j=0;j<g_protocols_count;j++) if (octans_proto_matches_iface(g_protocols+j,&h)) {
            ++hits;
            ASSERT_EQ_INT(TX_LISTEN,g_protocols[j].tx);
            ASSERT_TRUE(g_protocols[j].flags & PROTO_F_PASSIVE_ONLY);
        }
        ASSERT_EQ_INT(1,hits);
        uint8_t p[19]={7,16,1,208,7,208,7,1,96,[13]=(uint8_t)ids[k],0x46};
        octans_proto_reading_t v={.vid=h.vid,.pid=h.pid};
        ASSERT_TRUE(octans_parse_rapoo_v2_push(p,19,&v) && v.battery_percent==96);
        ASSERT_EQ_INT(k%2 ? OCTANS_CONN_WIRED : OCTANS_CONN_DONGLE_24G,v.conn);
        p[13]^=1;
        ASSERT_TRUE(!octans_parse_rapoo_v2_push(p,19,&v));
        h.usage=14; h.input_len=h.output_len=33;
        ASSERT_EQ_INT(-1,first_matching_variant_info(&h));
        h.usage=1; h.input_len=h.output_len=513;
        ASSERT_EQ_INT(-1,first_matching_variant_info(&h));
    }
    octans_hid_info_t unrelated={.vid=0x0B05,.usage_page=1,.usage=2,.product=L"ROG SpeedNova"};
    ASSERT_EQ_INT(OCTANS_DEV_MOUSE,octans_infer_kind_from_group(&unrelated,&unrelated,1));
}

static void test_round_20261225_driver_adaptations(void) {
    /* 1. Lingbao M9 / M9 Pro (LINGBAO.exe 1.0.1, GamingMouse-2862):
     *    379A:0CF0/0CEF, 248A:5B4A/5B49 and 093A:522C/622C (explicit LINGBAO product-guarded). */
    const struct { uint16_t vid, pid; int wired; } lb_ids[] = {
        {0x379Au, 0x0CF0u, 0}, {0x379Au, 0x0CEFu, 1},
        {0x248Au, 0x5B4Au, 0}, {0x248Au, 0x5B49u, 1}
    };
    for (size_t k = 0; k < sizeof(lb_ids) / sizeof(lb_ids[0]); ++k) {
        octans_hid_info_t h = {
            .vid = lb_ids[k].vid, .pid = lb_ids[k].pid,
            .usage_page = 0xFF05u, .usage = 1u, .interface_num = 2,
            .input_len = 33u, .output_len = 33u, .feature_len = 9u
        };
        int hits = 0;
        for (size_t j = 0; j < g_protocols_count; ++j) {
            if (!octans_proto_matches_iface(&g_protocols[j], &h)) continue;
            ++hits;
            ASSERT_EQ_INT(VAR_INDEP_AULA_SC900, g_protocols[j].variant);
            ASSERT_EQ_INT(TX_LISTEN, g_protocols[j].tx);
            ASSERT_TRUE((g_protocols[j].flags & PROTO_F_PASSIVE_ONLY) != 0);
            ASSERT_TRUE(strcmp(g_protocols[j].brand, "Lingbao") == 0);
            ASSERT_EQ_INT(lb_ids[k].wired ? OCTANS_CONN_WIRED : OCTANS_CONN_DONGLE_24G,
                          g_protocols[j].conn);
        }
        ASSERT_EQ_INT(1, hits);
        ASSERT_TRUE(octans_proto_is_sc900_passive_iface(&h));
        ASSERT_TRUE(octans_proto_skip_generic(h.vid, h.pid));
        ASSERT_TRUE(octans_proto_incott_listen_only(&h));

        /* Feature value cap usage=4 also matches; unrelated usages / lengths / BT rejected. */
        h.usage = 4u;
        ASSERT_TRUE(octans_proto_is_sc900_passive_iface(&h));
        ASSERT_EQ_INT(VAR_INDEP_AULA_SC900, first_matching_variant_info(&h));
        h.usage = 2u;
        ASSERT_TRUE(!octans_proto_is_sc900_passive_iface(&h));
        ASSERT_EQ_INT(-1, first_matching_variant_info(&h));
        h.usage = 1u; h.input_len = 64u;
        ASSERT_TRUE(!octans_proto_is_sc900_passive_iface(&h));
        ASSERT_EQ_INT(-1, first_matching_variant_info(&h));
        h.input_len = 33u; h.usage_page = 0xFF00u;
        ASSERT_TRUE(!octans_proto_is_sc900_passive_iface(&h));
        ASSERT_EQ_INT(-1, first_matching_variant_info(&h));
        h.usage_page = 0xFF05u; h.is_bluetooth = 1;
        ASSERT_EQ_INT(-1, first_matching_variant_info(&h));
        h.is_bluetooth = 0; h.open_error = 1;
        ASSERT_EQ_INT(-1, first_matching_variant_info(&h));
    }
    /* Shared PixArt 093A:522C / 622C: explicit LINGBAO matches dedicated Lingbao passive rows
     * on usage 1 and 4 with brand "Lingbao"; "OTHER M90" & generic names stay isolated on legacy path. */
    {
        const uint16_t shared_pids[] = {0x522Cu, 0x622Cu};
        const uint16_t usages[] = {1u, 4u};
        for (size_t pi = 0; pi < 2u; ++pi) {
            for (size_t ui = 0; ui < 2u; ++ui) {
                octans_hid_info_t h = {
                    .vid = 0x093Au, .pid = shared_pids[pi], .usage_page = 0xFF05u, .usage = usages[ui],
                    .interface_num = 2, .input_len = 33u, .output_len = 33u, .feature_len = 9u,
                    .product = L"LINGBAO M9 Pro"
                };
                int passive_hits = 0, active_hits = 0;
                for (size_t j = 0; j < g_protocols_count; ++j) {
                    if (!octans_proto_matches_iface(&g_protocols[j], &h)) continue;
                    if (g_protocols[j].variant == VAR_INDEP_AULA_SC900) {
                        ++passive_hits;
                        ASSERT_TRUE(strcmp(g_protocols[j].brand, "Lingbao") == 0);
                    }
                    if (g_protocols[j].variant == VAR_INDEP_INCOTT_09) ++active_hits;
                }
                ASSERT_EQ_INT(1, passive_hits);
                ASSERT_EQ_INT(0, active_hits);
                ASSERT_TRUE(octans_proto_is_sc900_passive_iface(&h));
                ASSERT_TRUE(octans_proto_incott_listen_only(&h));
            }
        }
        /* Non-Lingbao products ("OTHER M90", "Wireless Gaming Mouse") must NOT trigger Lingbao. */
        octans_hid_info_t other = {
            .vid = 0x093Au, .pid = 0x622Cu, .usage_page = 0xFF05u, .usage = 1u,
            .interface_num = 2, .input_len = 33u, .output_len = 33u, .feature_len = 9u,
            .product = L"OTHER M90"
        };
        ASSERT_TRUE(!octans_proto_is_lingbao_m9(&other));
        ASSERT_EQ_INT(VAR_INDEP_INCOTT_09, first_matching_variant_info(&other));
        wcscpy(other.product, L"Wireless Gaming Mouse");
        ASSERT_TRUE(!octans_proto_is_lingbao_m9(&other));
        ASSERT_EQ_INT(VAR_INDEP_INCOTT_09, first_matching_variant_info(&other));

        uint8_t frame[33] = {0x09u, 0x4Bu, 0x23u}; /* 75%, discharging, dpi=2 rate=3 */
        octans_proto_reading_t r = {0};
        ASSERT_TRUE(octans_proto_parse_incott_push(frame, sizeof(frame), &r));
        ASSERT_EQ_INT(75, r.battery_percent);
        ASSERT_EQ_INT(OCTANS_PWR_DISCHARGING, r.power_state);
        frame[1] = (uint8_t)(0x80u | 85u); /* bit7=1 -> charging (LINGBAO.exe 0x435e8a + 0x401524) */
        memset(&r, 0, sizeof(r));
        ASSERT_TRUE(octans_proto_parse_incott_push(frame, sizeof(frame), &r));
        ASSERT_EQ_INT(85, r.battery_percent);
        ASSERT_EQ_INT(OCTANS_PWR_CHARGING, r.power_state);
    }

    /* 2. LANGTU T87 / T87 Ultra (LANGTU_T87 Setup 1.0.1): exclusively routed, no cross-protocol
     *    fallthrough, no BT/513B match, charging unverified (OCTANS_PWR_UNKNOWN). */
    {
        octans_hid_info_t t87u_24g = {
            .vid = 0x0C45u, .pid = 0xFEFCu, .usage_page = 0xFF80u, .usage = 1u,
            .input_len = 33u, .output_len = 33u, .product = L"T87Ultra-2.4G"
        };
        int hits = 0;
        const proto_entry_t *matched = NULL;
        for (size_t j = 0; j < g_protocols_count; ++j) {
            if (octans_proto_matches_iface(&g_protocols[j], &t87u_24g)) {
                matched = &g_protocols[j];
                ++hits;
            }
        }
        ASSERT_EQ_INT(1, hits);
        ASSERT_TRUE(matched != NULL && strcmp(matched->name, "LANGTU T87 Ultra") == 0);
        t87u_24g.is_bluetooth = 1;
        ASSERT_EQ_INT(-1, first_matching_variant_info(&t87u_24g));
        t87u_24g.is_bluetooth = 0;
        wcscpy(t87u_24g.product, L"OTHER");
        matched = NULL;
        for (size_t j = 0; j < g_protocols_count; ++j) {
            if (octans_proto_matches_iface(&g_protocols[j], &t87u_24g)) { matched = &g_protocols[j]; break; }
        }
        ASSERT_TRUE(matched != NULL && strcmp(matched->name, "HFD 2.4G Keyboard") == 0);

        octans_hid_info_t t87u_usb = {
            .vid = 0x0C45u, .pid = 0x80A1u, .usage_page = 0xFF68u, .usage = 0x0061u,
            .input_len = 65u, .output_len = 65u, .product = L"T87Ultra-USB"
        };
        hits = 0;
        for (size_t j = 0; j < g_protocols_count; ++j)
            if (octans_proto_matches_iface(&g_protocols[j], &t87u_usb)) ++hits;
        ASSERT_EQ_INT(1, hits);
        wcscpy(t87u_usb.product, L"MINI60HE MAX");
        ASSERT_EQ_INT(-1, first_matching_variant_info(&t87u_usb));

        octans_hid_info_t t87_24g = {
            .vid = 0x0C45u, .pid = 0xFEFEu, .usage_page = 0xFF60u, .usage = 0x0061u,
            .input_len = 33u, .output_len = 33u, .product = L"Langtu T87-2.4G"
        };
        hits = 0;
        matched = NULL;
        for (size_t j = 0; j < g_protocols_count; ++j) {
            if (octans_proto_matches_iface(&g_protocols[j], &t87_24g)) {
                matched = &g_protocols[j];
                ++hits;
            }
        }
        /* Exclusively LANGTU T87 (must not match VIA/QMK or AULA). */
        ASSERT_EQ_INT(1, hits);
        ASSERT_TRUE(matched != NULL && strcmp(matched->name, "LANGTU T87") == 0);

        octans_hid_info_t t87_usb = {
            .vid = 0x0C45u, .pid = 0x8006u, .usage_page = 0xFF68u, .usage = 0x0061u,
            .interface_num = 2, .input_len = 65u, .output_len = 65u, .product = L"Langtu T87-USB"
        };
        hits = 0;
        for (size_t j = 0; j < g_protocols_count; ++j)
            if (octans_proto_matches_iface(&g_protocols[j], &t87_usb)) ++hits;
        /* Exclusively LANGTU T87 (Wired) (must not match LANGTU F88). */
        ASSERT_EQ_INT(1, hits);
        t87_usb.is_bluetooth = 1;
        ASSERT_EQ_INT(-1, first_matching_variant_info(&t87_usb));
        t87_usb.is_bluetooth = 0; t87_usb.usage_page = 0xFF80u; t87_usb.usage = 9u;
        t87_usb.input_len = t87_usb.output_len = 513u;
        ASSERT_EQ_INT(-1, first_matching_variant_info(&t87_usb));

        uint8_t rep[33] = {0x00u, 0x55u, 0x10u, 0x18u, 0, 0, 0, 0, 0};
        rep[1 + 8 + 17] = 82u;
        rep[1 + 8 + 18] = 1u; /* Unverified in desktop JS -> must remain OCTANS_PWR_UNKNOWN */
        octans_proto_reading_t r = {0};
        ASSERT_TRUE(octans_proto_parse_langtu_t87(rep, sizeof(rep), &r));
        ASSERT_EQ_INT(82, r.battery_percent);
        ASSERT_EQ_INT(OCTANS_PWR_UNKNOWN, r.power_state);
        uint8_t zero_rep[33] = {0x00u, 0x55u, 0x10u, 0x18u, 0, 0, 0, 0, 0};
        memset(&r, 0, sizeof(r));
        ASSERT_TRUE(!octans_proto_parse_langtu_t87(zero_rep, sizeof(zero_rep), &r));
    }

    /* 3. MCHOSE 41E4: no unverified BLK exact rows; Bluetooth blocked on VAR_INDEP_MCHOSE_V9. */
    {
        octans_hid_info_t h = {
            .vid = 0x41E4u, .pid = 0x3402u, .usage_page = 0xFF90u, .usage = 1u,
            .input_len = 64u, .output_len = 64u
        };
        ASSERT_EQ_INT(VAR_INDEP_MCHOSE_V9, first_matching_variant_info(&h));
        h.input_len = h.output_len = 65u;
        ASSERT_EQ_INT(VAR_INDEP_MCHOSE_V9, first_matching_variant_info(&h));
        h.is_bluetooth = 1;
        ASSERT_EQ_INT(-1, first_matching_variant_info(&h));
    }
}

int main(void) {
    test_rapoo_nordic_routes();
    test_autostart_xml();
    test_isolated_receivers();
    test_power_pause_and_receiver_policy();
    test_vgn_v4();
    test_capture_targets();
    test_reconnect();
    test_capture_replay();
    test_agent_prompt();
    test_feedback_diagnostics_primitives();
    test_feedback_fmt_and_send();
    test_dav3_langtu_and_cloud_flight();
    test_delux_m900_and_cmk75();
    test_togar_t9_wired();
    test_hp_e1lv_24g();
    test_sony_h9();
    test_g3_pro();
    test_pr237_extra_mice();
    test_pr237_receivers();
    test_zg4_and_barracuda();
    test_zero();
    test_atk_phantom_8k();
    test_aula_kunlun_x5_ultra();
    test_cherry_mw5500();
    test_checksums_and_curves();
    test_hidpp_c54f();
    test_hidpp();
    test_razer_and_sinowealth();
    test_razer_barracuda_x_race();
    test_razer_barracuda_background_readings();
    test_compx_and_atk();
    test_rog_corsair_steelseries_hyperx();
    test_rapoo_ajazz_eweadn_jieli();
    test_keyboards_and_independent();
    test_merge_json_and_abi();
    test_user_rules_and_broad();
    test_mchose_v2_suite();
    test_proto_obf_and_table_match();
    test_protocol_all_v1_suite();
    test_dedup_logitech_and_bt();
    test_new_vendor_protocols();
    test_v110_leobog_darmoshark_and_audit();
    test_v120_edifier_hecate();
    test_v123_mchose_qhw_glw_and_flydigi();
    test_v124_rog_kb_and_kind_infer();
    test_rog_pelta_status();
    test_rog_cetra_open_wireless_status();
    test_v128_legion_m6x_and_vxe75v2();
    test_tier1_verified_brands();
    test_beitong_kp40a();
    test_rose_first_angel();
    test_tier2_70plus_brands();
    test_v1210_bt_live_and_kind();
    test_v1211_rog_omni_and_harpe_ace_mini();
    test_v1212_bt_hfp_ikf_kzzi_jd();
    test_v1213_valkyrie_eweadn_rapoo();
    test_issue126_rapoo_vt3_v2();
    test_v1214_rapoo_gen1_ba_and_vgn_n75();
    test_v1215_rapoo_nl_scyrox_flydigi_v1_aula_w8k();
    test_v1216_ps4_ps5_and_eweadn_x23();
    test_v1218_rapoo_v2m_4k();
    test_v1219_vgn_vhub_suite();
    test_v1219_inphic_in10_and_beken();
    test_v1219_bugs_keychron_sc580_rk_atk();
    test_leobog_lbm1pro();
    test_v1220_mchose_gamesir_weikav();
    test_v1221_issues_batch();
    test_v1222_issues_batch();
    test_v1223_dareu_a955();
    test_aula_sc900_pro_8k();
    test_incott_low_power_collections();
    test_incott_reported_levels();
    test_aula_sc900_removal();
    test_v1224_issues_batch();
    test_delux_m618xsd();
    test_v1225_issues_batch();
    test_v1226_aj199_eweadn_a5_and_audit();
    test_logitech_pro_x_superlight();
    test_v1228_issues_batch();
    test_v1231_issues_batch();
    test_broad_group_lighting();
    test_v1230_no_channel_and_leobog_live();
    test_v1230_xiaomi_m002();
    test_v1232_fixes_and_adaptations();
    test_akko_v9_ultra();
    test_rongyuan_legacy_receiver();
    test_ilovbee_b75pro();
    test_dk67_receiver();
    test_royalaxe_r87();
    test_r1_nk_merge();
    test_vgn_f1_v2_se_poll_and_merge();
    test_vgn_f1_v2_se_duplicate_display_labels();
    test_r98_generic_protocol_exclusion();
    test_cached_sample_age();
    test_legion_m6x_pro_misses();
    test_lenovo_m6x_pro_receivers();
    test_ikf_v11_pro_2_feature_battery();
    test_eweadn_s9();
    test_razer_kitty_v3();
    test_firstplayer_neo108();
    test_inphic_m9_24g();
    test_inphic_bykc_24g();
    test_rk_r87_pro_v2_glw();
    test_razer_dual_link();
    test_razer_sleep_debounce();
    test_duplicate_same_model_dongles_merge();
    test_aula_g9_metapanda_m6_tarantula();
    test_v200_issues_batch();
    test_exact_receiver_status_readers();
    test_exact_receiver_status_readers_batch2();
    test_exact_receiver_status_readers_batch3();
    test_apple_ble_proximity_decode();
    test_apple_model_flags_and_names();
    test_apple_adv_selection();
    test_apple_reading_merge();
    test_merge_pack_coexistence_guards();
    test_keychron_k3pro_beacon();
    test_v212_issues_batch();
    test_hi75_wired_no_flicker_and_k98_nibble();
    test_misiom_m720_and_atk_a9pro();
    test_monka_mk6075pro_24g();
    test_ilovbee_b98_24g();
    test_eweadn_smart875();
    test_poll_interval_config();
    test_independent_polling();
    test_write_wake_receiver_quiet();
    test_keyboard_activity_window();
    test_leadjoy_xeno_pro();
    test_aula_l5_receiver();
    test_xiberia_f016();
    test_receiver_interfaces_212_217_222_223();
    test_darmoshark_ff30();
    test_rainy75_bus_merge();
    test_oyrein_pong_zero();
    test_dareu_a3();
    test_aula_eweadn_feedback();
    test_receiver_guards_2125();
    {
        octans_merge_state_t m = {0};
        octans_device_slot_t *s = &m.slots[0];
        s->hold_query = s->in_use = 1;
        s->last_valid_ms = s->view.updated_ms = 1;
        s->view.battery_percent = 7;
        s->view.is_low_battery = 1;
        s->view.power_state = OCTANS_PWR_CHARGING;
        octans_merge_apply(&m,NULL,0,OCTANS_ASLEEP_KEEP_MS+2);
        ASSERT_TRUE(s->in_use && s->view.cached_reading && s->view.battery_percent == -1);
        ASSERT_TRUE(!s->view.is_low_battery && s->view.power_state==OCTANS_PWR_UNKNOWN);
        ASSERT_TRUE(s->last_valid_ms==1 && s->view.updated_ms==1);
    }
    test_query_selectable_dual_bus();
    test_xiaomi_mouse_x1();
    test_pro_x2();
    test_atk_shared_receivers();
    test_atk_dual_mode();
    test_atk_model_identity();
    test_atk_scyrox_receivers();
    test_falcon_3_receiver();
    test_vxe_r1_wireless_wired_and_merge();
    test_round_20261224_fixes_and_adaptations();
    test_round_20261225_driver_adaptations();

    printf("test_engine: %d/%d assertions passed\n",
           g_tests_run - g_tests_failed, g_tests_run);
    return g_tests_failed == 0 ? 0 : 1;
}
