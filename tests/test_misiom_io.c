#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <windows.h>
#include <cfgmgr32.h>

#include "../engine/misiom.h"
#include "../core/hid_dev.h"
#include "../core/hid_parse.h"

/* #237. No device I/O. Two identical receivers with independent reports. */
static int checks, paused, opens, closes, features, queries, reverse, offline, single, hid_only, writes, reads, echo;
#define CHECK(v) do { ++checks; assert(v); } while (0)
static int mock_usb_group(const wchar_t *path, char out[64]) {
    if (wcsstr(path, L"aaaa")) strcpy(out, "aries@11111111");
    else if (wcsstr(path, L"bbbb")) strcpy(out, "aries@22222222");
    else strcpy(out, "alpha@33333333");
    return 1;
}

static int mock_paused(void) { return paused; }

static int mock_open(const wchar_t *path, int write, int read, octans_hid_dev_t *dev) {
    ++opens;
    if (write || read) {
        CHECK(write && read && !wcscmp(path, L"aries"));
        *dev = (octans_hid_dev_t){.can_read=1, .can_write=1, .input_len=64, .output_len=64};
    } else {
        CHECK(!wcscmp(path, L"bbbb-hid"));
        *dev = (octans_hid_dev_t){0};
    }
    return 0;
}
static void mock_close(octans_hid_dev_t *dev) { (void)dev; ++closes; }
static int mock_standard(octans_hid_dev_t *dev, int *percent, int *signal, uint16_t *up, uint16_t *u) {
    (void)up; (void)u;
    CHECK(!dev->can_write);
    ++features;
    *percent = 52; *signal = -1;
    return 0;
}

static int mock_list_size(unsigned long *count, LPGUID guid, DEVINSTID_W id, unsigned long flags) {
    (void)id;
    (void)flags;
    *count = !hid_only && guid && guid->Data1 == 0x6994AD04u ? 2048u : 1u;
    return 0;
}

static int mock_list(LPGUID guid, DEVINSTID_W id, wchar_t *buf, unsigned long length,
                     unsigned long flags) {
    (void)id;
    (void)flags;
    if (!guid || guid->Data1 != 0x6994AD04u) {
        assert(length >= 1u);
        buf[0] = L'\0';
        return 0;
    }
    static const wchar_t *const paths[2] = {
        L"\\\\?\\usb#vid_39a5&pid_3d21&mi_01#7&aaaa#{6994ad04-93ef-11d0-a3cc-00a0c9223196}\\xmosctl",
        L"\\\\?\\usb#vid_39a5&pid_3d21&mi_01#7&bbbb#{6994ad04-93ef-11d0-a3cc-00a0c9223196}\\xmosctl"
    };
    size_t needed = 0;
    for (size_t i = 0; i < 2; ++i) needed += wcslen(paths[i]) + 1u;
    assert(length >= needed + 1u);
    size_t pos = 0;
    for (size_t j = 0; j < (single ? 1u : 2u); ++j) {
        size_t i = reverse ? 1 - j : j;
        size_t len = wcslen(paths[i]);
        memcpy(buf + pos, paths[i], (len + 1u) * sizeof(wchar_t));
        pos += len + 1u;
    }
    buf[pos] = L'\0';
    return 0;
}

static HANDLE mock_create(const wchar_t *path, unsigned long access, unsigned long share,
                          void *security, unsigned long disposition, unsigned long flags,
                          void *template) {
    (void)access;
    (void)share;
    (void)security;
    (void)disposition;
    (void)flags;
    (void)template;
    assert(path && wcsstr(path, L"xmosctl"));
    return (HANDLE)(uintptr_t)(wcsstr(path, L"aaaa") ? 1u : 2u);
}

static int mock_ioctl(HANDLE h, DWORD code, void *in, DWORD n, void *out, DWORD cap,
                      DWORD *returned, void *ov) {
    (void)ov;
    uint8_t expected[128];
    octans_misiom_build_request(0x87, 1, expected);
    CHECK(code == 0x002214D3 && n == 128 && cap == 128 && !memcmp(expected, in, n));
    ++queries;
    if ((uintptr_t)h == 2 && !offline) {
        SetLastError(ERROR_INVALID_FUNCTION);
        return 0;
    }
    *returned = 2;
    if ((uintptr_t)h == 1) {
        uint8_t *p = out;
        p[0] = 0x87; p[1] = 83;
    }
    return 1;
}
static int mock_close_handle(HANDLE h) { (void)h; return 1; }

static int mock_write(octans_hid_dev_t *dev, const uint8_t *b, size_t n, uint32_t timeout) {
    const uint8_t expected[64] = {0x55,0x70};
    CHECK(dev->can_write && n == 64 && !memcmp(b, expected, 64) && timeout == 100);
    ++writes;
    reads = 0;
    return 0;
}
static int mock_input(octans_hid_dev_t *dev, uint8_t *b, size_t n, uint32_t timeout) {
    CHECK(dev->can_read && n == 64 && timeout && timeout <= 250);
    memset(b, 0, 64);
    b[0] = 0x55;
    b[1] = 0x70;
    ++reads;
    if (reads == 1 || echo) return 64;
    if (reads == 2) b[1] = 0x65;
    b[2] = reads == 3 ? 101 : 67;
    return 64;
}
#define octans_hid_write_output_intr_timed mock_write
#define octans_hid_read_input mock_input
#define octans_usb_interface_group mock_usb_group
#define octans_hid_paused mock_paused
#define octans_hid_open mock_open
#define octans_hid_close mock_close
#define octans_hid_read_std_battery mock_standard
#define CM_Get_Device_Interface_List_SizeW mock_list_size
#define CM_Get_Device_Interface_ListW mock_list
#define CreateFileW mock_create
#define DeviceIoControl mock_ioctl
#define CloseHandle mock_close_handle
#include "../engine/misiom.c"

int main(void) {
    octans_hid_info_t h[3] = {
        {.vid=0x39A5, .pid=0x3D21, .group_key="aries@11111111", .path=L"aaaa-hid", .feature_len=32},
        {.vid=0x39A5, .pid=0x3D21, .group_key="aries@22222222", .path=L"bbbb-hid", .feature_len=32},
        {.vid=0x39A5, .pid=0x3D21, .group_key="aries@99999999", .path=L"other", .feature_len=32}
    };
    octans_merge_state_t state = {0};
    octans_proto_reading_t r[3];
    octans_device_view_t v[3];
    char first[64];
    for (reverse = 0; reverse <= 1; ++reverse) {
        int hit[3] = {0};
        CHECK(octans_misiom_poll_all(NULL, h, 3, hit, r, 3) == 2);
        CHECK(hit[0] && hit[1] && !hit[2]);
        CHECK(r[reverse].battery_percent == 83 && r[!reverse].battery_percent == 52);
        CHECK(strcmp(r[0].stable_id, r[1].stable_id));
        if (!reverse) strcpy(first, r[0].stable_id);
        CHECK(!strcmp(first, r[reverse].stable_id));
        octans_merge_apply(&state, r, 2, 1000 + reverse);
        CHECK(octans_merge_export(&state, v, 3) == 2);
        CHECK(strcmp(v[0].id, v[1].id) && v[0].battery_percent + v[1].battery_percent == 135);
    }
    CHECK(queries == 4 && opens == 2 && features == 2 && closes == opens);
    int hit[3] = {0};
    paused = 1;
    CHECK(!octans_misiom_poll_all(NULL, h, 3, hit, r, 3) && queries == 4);
    paused = 0; reverse = 0; offline = 1;
    CHECK(octans_misiom_poll_all(NULL, h, 3, hit, r, 3) == 2 && r[1].offline && features == 2);
    state.slots[0].poll_deferred = 1;
    memset(hit, 0, sizeof(hit));
    CHECK(octans_misiom_poll_all(&state, h, 3, hit, r, 3) == 1);
    CHECK(queries == 7 && hit[0] && hit[1] && !hit[2]);
    single = 1;
    memset(&state, 0, sizeof(state));
    memset(hit, 0, sizeof(hit));
    CHECK(octans_misiom_poll_all(NULL, h, 3, hit, r, 3) == 1 && hit[0] && !hit[1] && !hit[2]);
    octans_merge_apply(&state, r, 1, 2000);
    CHECK(octans_merge_export(&state, v, 3) == 1 && !strcmp(v[0].id, "dev:39a5:misiomariespro"));
    single = 0;
    reverse = 1;
    offline = 0;
    memset(hit, 0, sizeof(hit));
    CHECK(octans_misiom_poll_all(NULL, h, 3, hit, r, 3) == 2);
    octans_merge_apply(&state, r, 2, 3000);
    CHECK(octans_merge_export(&state, v, 3) == 2);
    int old = !strcmp(v[0].id, "dev:39a5:misiomariespro") ? 0 : 1;
    CHECK(!strcmp(v[old].id, "dev:39a5:misiomariespro") && v[old].battery_percent == 83);
    CHECK(v[!old].battery_percent == 52);
    hid_only = 1;
    h[0] = (octans_hid_info_t){.vid=0x39A5,.pid=0x3D21,.usage_page=0xFF90,.usage=1,
        .input_len=64,.output_len=64,.path=L"aries",.group_key="aries@11111111"};
    CHECK(!octans_misiom_poll_all(NULL,h,1,NULL,r,3));
    CHECK(!octans_misiom_poll_all(NULL,h,OCTANS_MAX_HID_IFACES+1,hit,r,3));
    CHECK(aries_control(h));
    h[0].pid++;
    CHECK(!aries_control(h));
    h[0].pid--;
    h[0].is_bluetooth=1;
    CHECK(!aries_control(h));
    h[0].is_bluetooth=0;
    h[0].is_system_exclusive=1;
    CHECK(!aries_control(h));
    h[0].is_system_exclusive=0;
    h[0].usage_page=0xFF02;
    memset(hit,0,sizeof(hit));
    CHECK(!octans_misiom_poll_all(NULL,h,1,hit,r,3) && !writes && !hit[0]);
    h[0].usage_page=0xFF90;
    CHECK(octans_misiom_poll_all(NULL,h,1,hit,r,3)==1 && hit[0]);
    CHECK(writes==1 && reads==4 && r[0].battery_percent==67 && !strcmp(first,r[0].stable_id));
    echo=1;
    memset(hit,0,sizeof(hit));
    CHECK(!octans_misiom_poll_all(NULL,h,1,hit,r,3) && writes==2 && reads==8);
    hid_only=0;single=1;reverse=0;
    memset(hit,0,sizeof(hit));
    CHECK(octans_misiom_poll_all(NULL,h,1,hit,r,3)==1 && writes==2 && r[0].battery_percent==83);
    CHECK(!strcmp(first,r[0].stable_id));
    hid_only=1;
    h[0].vid=0x3A95;h[0].pid=0x3EE3;
    h[0].feature_len=64;h[0].num_feature_value_caps=1;
    wcscpy(h[0].path,L"bbbb-hid");
    memset(hit,0,sizeof(hit));
    CHECK(octans_misiom_poll_all(NULL,h,1,hit,r,3)==1 && writes==2 && r[0].battery_percent==52);
    CHECK(!wcscmp(r[0].name,L"Misiom Scorpio Base") && hit[0]);
    CHECK(opens==closes);
    printf("Misiom I/O: %d checks passed\n", checks);
    return 0;
}
