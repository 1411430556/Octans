/* Hardware-free replay of the production scan loop. Each restart creates
 * a new engine; only the test profile survives between launches. */
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

#include "octans_core.h"
#include "../engine/device_history.h"
#include "../engine/family_request.h"
#include "../engine/broad_scan.h"
#include "../engine/user_rules.h"
#include "../engine/merge.h"
#include "../engine/keyboard_activity.h"
#include "../core/bluetooth.h"
#include "../core/xinput.h"
#include "../core/hotplug.h"

static int checks, failures;
#define CHECK(expr) do { ++checks; if (!(expr)) { \
    fprintf(stderr, "FAIL scan:%d %s\n", __LINE__, #expr); ++failures; } } while (0)

/* Two candidate collections of one FA09 and an unrelated wired X23. */
static octans_hid_info_t devices[] = {
    {.vid=0x04F3, .pid=0x026E, .usage_page=10, .input_len=32, .interface_num=1,
     .path=L"mouse", .group_key="mouse", .product=L"EWEADN X23 Pro"},
    {.vid=0x3554, .pid=0xFA09, .usage_page=0xFF02, .usage=2, .interface_num=1,
     .input_len=20, .output_len=20, .path=L"first", .group_key="keyboard"},
    {.vid=0x3554, .pid=0xFA09, .usage_page=0xFF04, .interface_num=1,
     .input_len=20, .output_len=20, .path=L"second", .group_key="keyboard"}
};
static int mouse, first, second, cached, paused, partial, topology_changed, enumerations;
static size_t present = ARRAYSIZE(devices);
static int g435_level;
static octans_engine_t *invalidate;
static char keyboard_id[64];
static char events[64];
static size_t used, final_count, preview_count;
static HANDLE stop;

/* Only the scan-test binary wraps merge time. Exercise precise debounce
 * and retention boundaries without delaying or changing the worker clock. */
static uint64_t merge_time;
void __real_octans_merge_apply(octans_merge_state_t *, const octans_proto_reading_t *, size_t, uint64_t);
void __wrap_octans_merge_apply(octans_merge_state_t *m, const octans_proto_reading_t *r,
                               size_t count, uint64_t now) {
    __real_octans_merge_apply(m, r, count, merge_time ? merge_time : now);
}

static void record(char event) {
    if (used + 1 < sizeof(events)) events[used++] = event;
    events[used] = 0;
}

int __wrap_octans_hotplug_changed(octans_hotplug_snapshot_t *prev) {
    int changed = topology_changed || !prev->initialized;
    prev->initialized = 1;
    topology_changed = 0;
    return changed;
}

size_t __wrap_octans_hid_enumerate_checked(octans_hid_info_t *out, size_t cap, int *complete) {
    ++enumerations;
    *complete = !partial;
    if (cap < ARRAYSIZE(devices)) return 0;
    memcpy(out, devices, sizeof(devices));
    return present;
}

/* Exercise the actual request loops for #208 and #180. Only their
 * transports are mocked. A scan must not touch the host's real HID bus. */
static int qy_level, qy_queries;
static int replay, opens, closes, identities, heartbeats, queues, packets, command;
enum { K98_PRO, OTHER_MODEL, BAD_SUM, BAD_LENGTH, NO_REPLY };
static int scenario;
enum { ROSE_INTR_OK, ROSE_CONTROL_OK, ROSE_BOTH_FAIL, ROSE_SILENT, ROSE_PUSH };
/* #245: real Puck MI02 frames. Only 43 reports contain the percentage. */
static const uint8_t puck_data[][54] = {
    {0x42,0x4C,0x00,0x00,0x00,0x01,0x00,0x00,0x00,0x00,0x02,0x01,
        0xD4,0x00,0x44,0x00,0x8B,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
        0x00,0x00,0x00,0x00,0x00,0x00,0xD5,0x94,0xDD,0x7C,0xBF,0xF3,
        0xF8,0x06,0x1A,0x3E,0x02,0x00,0x15,0x00,0x14,0x00,0x87,0x60,
        0x33,0xFD,0x21,0x0E,0xCF,0x52},
    {0x7B,0xF7,0x01,0x83,0x00,0x00,0x00,0x05,0x00,0xDA,0x00,0x06,
        0x02,0x00,0xB6,0x00,0x2E,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
        0x00,0x00,0x00,0x00,0x00,0x00,0xD5,0x94,0xDD,0x7C,0xBF,0xF3,
        0xF8,0x06,0x1A,0x3E,0x02,0x00,0x15,0x00,0x14,0x00,0x87,0x60,
        0x33,0xFD,0x21,0x0E,0xCF,0x52},
    {0x43,0x01,0x5F,0x12,0x10,0x64,0x0F,0x00,0x00,0x00,0x00,0x00,
        0x00,0x9F,0x7E,0x00,0x5D,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
        0x00,0x00,0x00,0x00,0x00,0x00,0xD5,0x94,0xDD,0x7C,0xBF,0xF3,
        0xF8,0x06,0x1A,0x3E,0x02,0x00,0x15,0x00,0x14,0x00,0x87,0x60,
        0x33,0xFD,0x21,0x0E,0xCF,0x52}
};
static int puck_packet, puck_index;

enum { ML7_LATE, ML7_EARLY, ML7_SILENT, ML7_UNPLUG, MIXED_LATE, MIXED_SILENT, MIXED_KB, FIXED_F1 };
static int shared_case, shared_writes, shared_wait;
static int rose_writes, rose_controls, rose_reads;
static uint8_t rose_query[64];
static int cetra_mask, model_reads;
static int identity_result, identity_reads, identity_k1;
static int bykc_reads, bykc_drop, vendor_writes, vendor_silent;
static int sim25_mode, sim25_writes, sim25_wait, sim25_reply_pct, sim25_reply_wired;
static uint8_t sim25_last_wr[8][8];
static size_t sim25_last_len[8];
static int sim25_pulse[2];
static uint8_t sim25_pulse_raw[2];

int __wrap_octans_hid_get_feature(octans_hid_dev_t *dev, uint8_t id, uint8_t *b, size_t n) {
    if (!identity_result) return -1;
    CHECK(!dev->can_write && id == 6 && n == 8);
    ++identity_reads;
    memset(b, 0, n);
    b[0] = 6;
    b[2] = 2;
    if (identity_k1) {
        memcpy(b,(uint8_t[]){6,0,2,0,0xE2,0,0x91,0x4F},8);
        return 8;
    }
    return identity_result;
}

int __wrap_octans_hid_write_output(octans_hid_dev_t *dev, const uint8_t *b, size_t n) {
    if (sim25_mode) {
        if (sim25_writes < 8) {
            size_t cp = n < 8 ? n : 8;
            memset(sim25_last_wr[sim25_writes], 0, 8);
            memcpy(sim25_last_wr[sim25_writes], b, cp);
            sim25_last_len[sim25_writes] = n;
        }
        ++sim25_writes;
        return 0;
    }
    if (devices[0].pid==0xD019) {
        CHECK(dev->can_write && n==17 && b[0]==8 && b[1]==4);
        command=b[1];
        return 0;
    }
    CHECK(dev->can_write && devices[0].vid == 0x32C2 && n == 16 && b[0] == 14);
    command = b[1];
    CHECK(command == 0x20 || command == 0x61);
    if (command == 0x61) ++bykc_reads;
    return 0;
}

int __wrap_octans_hid_open(const wchar_t *path, int wr, int rd, octans_hid_dev_t *dev) {
    memset(dev, 0, sizeof(*dev));
    if (identity_result && !wcscmp(path,L"hid#dev#one&0002#x")) {
        CHECK(!wr && !rd);
        return 0;
    }
    if (!replay || (!wr && !rd)) return -1; /* No standard battery feature in this fixture. */
    size_t i = 0;
    while (i < present && wcscmp(path, devices[i].path)) ++i;
    if (i == present) { CHECK(0); return -1; }
    if (sim25_mode) {
        if (sim25_mode == 1) CHECK(!wr && rd); /* Lingbao: strictly read-only passive open */
        int slot_idx = (!wcscmp(path, L"lb_usb") || !wcscmp(path, L"lt_usb")) ? 1 : 0;
        *dev = (octans_hid_dev_t){.can_read=rd, .can_write=wr, .input_len=devices[i].input_len,
                                  .output_len=devices[i].output_len, .feature_len=devices[i].feature_len,
                                  .last_error=slot_idx};
        ++opens;
        return 0;
    }
    if (!wcscmp(path, L"vt7s") || !wcscmp(path, L"puck") || !wcscmp(path, L"hid#dev#one&0001#x")) {
        CHECK(!wr && rd);
        dev->can_read = 1;
        dev->input_len = devices[i].input_len;
        dev->output_len = devices[i].output_len;
        ++opens;
        return 0;
    }
    CHECK(wr && rd && (!wcscmp(path, L"vendor") || !wcscmp(path, L"k98") || !wcscmp(path, L"dw3") || !wcscmp(path, L"rose") ||
          !wcscmp(path,L"hid#dev&mi_01&col01#x") || !wcscmp(path, L"shared")));
    *dev = (octans_hid_dev_t){.can_read=1, .can_write=1, .input_len=devices[i].input_len,
                              .output_len=devices[i].output_len};
    ++opens;
    return 0;
}
void __wrap_octans_hid_set_input_buffers(octans_hid_dev_t *dev, unsigned count) {
    CHECK(dev->can_read && dev->input_len == 32 && count == 64);
    ++queues;
}
void __wrap_octans_hid_close(octans_hid_dev_t *dev) {
    if (dev->can_read) ++closes;
    memset(dev, 0, sizeof(*dev));
}
void __wrap_octans_hid_drain(octans_hid_dev_t *dev, int count) { (void)dev; (void)count; }

int __wrap_octans_hid_write_output_intr(octans_hid_dev_t *dev, const uint8_t *b, size_t len) {
    if (sim25_mode) {
        if (sim25_writes < 8) {
            size_t cp = len < 8 ? len : 8;
            memset(sim25_last_wr[sim25_writes], 0, 8);
            memcpy(sim25_last_wr[sim25_writes], b, cp);
            sim25_last_len[sim25_writes] = len;
        }
        ++sim25_writes;
        return 0;
    }
    if (devices[0].vid==0x391D || devices[0].vid==0x369B) {
        CHECK(len==64 && b[0]==0xA0);
        if (devices[0].vid==0x391D) {
            CHECK(b[1]==2 && (b[2]==0x25 || b[2]==0xB4));
            command=b[2];
        } else {
            CHECK(b[1]==0x50);
            command=b[1];
        }
        ++vendor_writes;
        return 0;
    }
    if (devices[0].pid == 0x1CAC) {
        CHECK(len==64 && b[0]==0xCC && b[1]==0x12 && (b[2]==0x12 || b[2]==0x11));
        command=b[2];
        return 0;
    }
    if (devices[0].pid == 0x11D9) {
        CHECK(len==17 && b[0]==8 && b[1]==4);
        command=b[1];
        return 0;
    }
    if (dev->output_len == 65 || dev->output_len == 8) {
        command = len == 65 ? b[5] : b[1];
        CHECK(command == 0x0E || command == 5);
        ++shared_writes;
        return 0;
    }
    CHECK(dev->output_len == 20 && len == 20 && b[0] == 0x13 && b[1] == 0x4A);
    command = b[1];
    return 0;
}
int __wrap_octans_hid_write_output_intr_timed(octans_hid_dev_t *dev, const uint8_t *b, size_t len, uint32_t ms) {
    if (dev->output_len == 64) {
        CHECK(len == 64 && ms == 100 && b[0] == 0xFF && b[2] == 2 && b[3] == 0xFA && b[4] == 12);
        memcpy(rose_query, b, 64);
        ++rose_writes;
        return scenario == ROSE_CONTROL_OK || scenario == ROSE_BOTH_FAIL ? -1 : 0;
    }
    const uint8_t expected[20] = {0x13, 5, 1, 0, 6, [19]=0x1F};
    CHECK(dev->output_len == 20 && len == 20 && !memcmp(expected, b, len) && ms && ms <= 100);
    ++identities;
    packets = 0;
    command = b[1];
    return 0;
}
int __wrap_octans_hid_set_output_timed(octans_hid_dev_t *dev, const uint8_t *b, size_t len, uint32_t ms) {
    CHECK(dev->output_len == 64 && len == 64 && ms == 150 && !memcmp(b, rose_query, 64));
    ++rose_controls;
    return scenario == ROSE_CONTROL_OK ? 0 : -1;
}
int __wrap_octans_hid_write_output_intr_only(octans_hid_dev_t *dev, const uint8_t *b, size_t len) {
    if (devices[0].pid == 0x11D9) {
        CHECK(len==17 && b[0]==8 && b[1]==0x10);
        command=b[1];
        ++model_reads;
        return 0;
    }
    if (dev->output_len == 65 || dev->output_len == 8) {
        command = len == 65 ? b[7] : b[1];
        ++shared_writes;
        packets = 0;
        if (len == 65) {
            CHECK(b[1] == 0x2B && b[6] == 3);
            int initial = shared_case == MIXED_LATE || shared_case == MIXED_SILENT ? 2 : 1;
            CHECK(command == (shared_writes == initial ? 0xBC : 4));
        } else CHECK(command == 1 || command == 0x20);
        return 0;
    }
    const uint8_t expected[32] = {5, 0xEC};
    CHECK(dev->output_len == 32 && len == 32 && !memcmp(expected, b, len));
    CHECK(queues == heartbeats + 1);
    ++heartbeats;
    packets = 0;
    command = b[1];
    return 0;
}

int __wrap_octans_hid_read_input(octans_hid_dev_t *dev, uint8_t *b, size_t cap, uint32_t ms) {
    if (sim25_mode) {
        int slot = dev->last_error;
        sim25_wait += (int)ms;
        if (sim25_mode == 1) {
            if (slot >= 0 && slot < 2 && sim25_pulse[slot]) {
                sim25_pulse[slot] = 0;
                CHECK(cap >= 33u);
                memset(b, 0, 33u);
                b[0] = 0x09u;
                b[1] = sim25_pulse_raw[slot];
                b[2] = 0x23u;
                return 33;
            }
            return 0;
        }
        if (sim25_mode == 2 && sim25_reply_pct > 0 && sim25_writes > 0) {
            const uint8_t *wr = sim25_last_wr[sim25_writes - 1];
            size_t olen = sim25_last_len[sim25_writes - 1];
            size_t off = (olen == 33u || olen == 65u) ? 1u : 0u;
            if (wr[off] == 0xAAu && wr[off + 1u] == 0x10u) {
                CHECK(cap >= olen);
                memset(b, 0, olen);
                b[off] = 0x55u;
                b[off + 1u] = 0x10u;
                b[off + 2u] = wr[off + 2u];
                b[off + 3u] = wr[off + 3u];
                b[off + 6u] = wr[off + 6u];
                if (wr[off + 3u] == 0u) {
                    int pct = (slot == 1 && sim25_reply_wired > 0) ? sim25_reply_wired : sim25_reply_pct;
                    b[off + 8u + 17u] = (uint8_t)pct;
                    b[off + 8u + 18u] = 1u; /* Must NOT be decoded as charging for Langtu T87 */
                }
                return (int)olen;
            }
        }
        if (sim25_mode == 3 && sim25_reply_pct > 0 && sim25_writes > 0) {
            const uint8_t *wr = sim25_last_wr[sim25_writes - 1];
            size_t olen = sim25_last_len[sim25_writes - 1];
            size_t off = (olen == 65u && wr[0] == 0x00u) ? 1u : 0u;
            if (wr[off] == 0x55u && wr[off + 1u] == 0x65u && wr[off + 2u] == 0x01u) {
                if (olen == 65u && off == 0u) return 0; /* Only answer leading-00 65B format */
                CHECK(cap >= olen);
                memset(b, 0, olen);
                b[off] = 0x55u;
                b[off + 1u] = 0x65u;
                b[off + 2u] = (uint8_t)sim25_reply_pct;
                b[off + 3u] = 0x02u;
                return (int)olen;
            }
        }
        return 0;
    }
    if (devices[0].vid==0x391D || devices[0].vid==0x369B) {
        CHECK(cap>=64);
        if (vendor_silent) return 0;
        const uint8_t cable[64]={0xA1,0x50,2,3,13,2,4,0x25,0xBC,0x44,3,3,2,6,4,1,0,0x37};
        const uint8_t falcon[64]={0xA1,2,command,command==0x25 ? 95 : 1};
        memcpy(b,devices[0].vid==0x369B ? cable : falcon,64);
        return 64;
    }
    if (devices[0].vid == 0x32C2) {
        CHECK(cap >= 32);
        if (command == 0x61 && bykc_drop) return 0;
        const uint8_t power[32] = {14,32,0,19,0,7,26,0,50,138};
        const uint8_t model[32] = {14,97,[15]=0x71,3,0x72};
        memcpy(b, command == 0x61 ? model : power, 32);
        return 32;
    }
    if (devices[0].pid == 0x1CAC) {
        CHECK(cap>=64);
        if (command==0x11 && cetra_mask<0) return 0;
        memset(b,0,64);
        b[0]=0xCC; b[1]=0x12; b[2]=command;
        b[5]=command==0x12 ? 75 : (uint8_t)cetra_mask;
        b[6]=command==0x12 ? 75 : 1; /* case alone must not light the icon */
        b[7]=99;
        return 64;
    }
    if (devices[0].pid == 0x11D9 || devices[0].pid == 0xD019) {
        CHECK(cap>=17 && (command==4 || (command==0x10 && ms==45)));
        memset(b,0,17);
        b[0]=8; b[1]=command;
        b[6]=command==4 ? 68 : 1;
        b[7]=command==4 ? 0 : 8;
        b[16]=octans_crc_compx(b);
        return 17;
    }
    if (dev->input_len == 20 && !dev->can_write) {
        CHECK(cap >= 20 && ms == 5);
        if (devices[0].version == 0x3001) {
            static const uint8_t events[][20] = {
                {19,10,1,0,4,5,97,16,[19]=0x98}, {19,10,1,0,4,5,50,16,[19]=0x69},
                {19,10,1,0,4,2,0,[19]=36}, {19,10,1,0,4,2,1,[19]=37}
            };
            if (packets >= 8 || packets++ % 2) return 0;
            memcpy(b, events[packets/2],20);
            return 20;
        }
        if (++packets != 2) return 0;
        const uint8_t event[20] = {0x13,0x0A,1,0,4,5,99,1,[19]=0x8B};
        memcpy(b,event,20);
        return 20;
    }
    if (dev->input_len == 65) {
        ++packets;
        shared_wait += ms;
        if (shared_case == ML7_UNPLUG) return -1;
        if (shared_case == ML7_SILENT || shared_case == MIXED_SILENT) return 0;
        if ((shared_case == ML7_LATE || shared_case == MIXED_LATE) &&
            (command != 4 || packets < 3)) return 0;
        CHECK(cap >= 65);
        uint8_t reply[65] = {0,0xAA,0x55,0xCC,0x33,0xFD,81,1};
        if (shared_case == MIXED_KB) reply[5] = 0x0E;
        memcpy(b,reply,65);
        return 65;
    }
    if (dev->input_len == 8 && shared_case == FIXED_F1) {
        if (command == 1) return 0;
        memcpy(b, command == 5 ? (uint8_t[]){0xB5,5,0x94,4,1,4,17,15} :
                                 (uint8_t[]){0xB5,0x20,4,67,67,7,0,0x68}, 8);
        return 8;
    }
    if (dev->input_len == 54) {
        if (cap < 54 || !ms) return -1;
        if (puck_packet < 0 || puck_index > (puck_packet == 3 ? 2 : 0)) return -1;
        int frame = puck_packet == 3 ? puck_index : puck_packet;
        ++puck_index;
        memcpy(b, puck_data[frame == 4 ? 2 : frame], 54);
        if (frame == 4) { b[1] = 2; b[2] = 72; }
        return 54;
    }
    if (dev->input_len == 19) {
        CHECK(cap >= 19 && ms == (packets ? 2u : 800u));
        /* The first scan was silent. A status event arrived between polls. */
        if (++packets != 2) return 0;
        const uint8_t frame[19] = {7,0,0,0x20,3,0x20,3,1,80,[13]=0x59,0x46};
        memcpy(b, frame, sizeof(frame));
        if (devices[0].pid != 0x1459) {
            b[13] = (uint8_t)devices[0].pid;
            b[14] = devices[0].pid == 0x1B06 ? 0x4B : 0x46;
        }
        return 19;
    }
    if (cap < dev->input_len || !ms || ms > 500) return -1;
    if (dev->input_len == 64) {
        if (!rose_writes) return 0;
        ++rose_reads;
        if (scenario == ROSE_SILENT) return 0;
        if (scenario == ROSE_PUSH) {
            /* #273: the original scan ended before this 80% status. */
            CHECK(ms == (rose_writes == 1 ? 200u : 60u));
            if (rose_reads != 5) return 0;
            const uint8_t delayed[64] = {
                0xDD,0x00,0x04,0x0D,0x05,0x01,0x02,0x04,0x0C,0x00,0x00,0x50,0x02,0x2A,0x04,0x02,
                0x0E,0x00,0x02,0x32,0x00,0x15,0x01,0x01,0x03,0x02,0x00,0x03,0x00,0x04,0x00,0x05,
                0x00,0x11,0x02,0x12,0x00,0x13,0x00,0x14,0x00,0x15,0x00,0x02,0x07,0x00,0x02,0x2F,
                0x00,0x04,0x3F,0x03,0x00,0x05,0x02,0x2E,0x03,0x2E,0xAA,0x00,0x00,0x00,0x00,0x00,
            };
            memcpy(b, delayed, sizeof(delayed));
            return 64;
        }
        /* Reject a stale sequence before the synthetic matching battery reply. */
        const uint8_t frame[64] = {0xDD, (uint8_t)(rose_query[1] + (rose_reads == 1)),
                                   4, 0x0C, 80, 75, 90, 0, 0xAA};
        memcpy(b, frame, 64);
        b[7] = octans_crc_sum_range(b, 0, 6);
        return 64;
    }
    if (command == 0x4A) {
        const uint8_t power[20] = {0x13,0x4A,1,0,2,98,[19]=0xC2}; /* #208 capture */
        memcpy(b, power, sizeof(power));
        return 20;
    }
    if (command == 5) {
        if (scenario == NO_REPLY || ++packets > 2) return 0;
        uint8_t model[20] = {0x13,0x85,1,0,6,0x0A,[10]=2,[19]=0xAB};
        if (packets == 1) model[1] = 0x0A; /* unrelated event */
        if (scenario == OTHER_MODEL) { model[10] = 0x2D; model[19] += 0x2B; }
        if (scenario == BAD_SUM) model[19]++;
        if (scenario == BAD_LENGTH) { model[4]--; model[19]--; }
        memcpy(b, model, sizeof(model));
        return 20;
    }
    if (command != 0xEC) return -1;
    if (++packets <= 240) {
        const uint8_t stream[32] = {4,0xFE,0x66,[13]=1,[16]=1,127,0,127,0,127,127,[29]=2};
        memcpy(b, stream, sizeof(stream));
        return 32;
    }
    if (scenario == NO_REPLY) return 0;
    /* Synthetic heartbeat after more than three old 64-packet windows. */
    const uint8_t ack[32] = {4,0xFF,0xF0,0x5F,[11]=4,2,0,0,0xEC};
    memcpy(b, ack, sizeof(ack));
    return 32;
}

int __real_octans_proto_query_iface_ex(const proto_entry_t *, const octans_hid_info_t *,
                                      const octans_hid_info_t *, size_t, uint32_t, int, octans_proto_reading_t *);
int __wrap_octans_proto_query_iface_ex(const proto_entry_t *p, const octans_hid_info_t *h,
                                       const octans_hid_info_t *all, size_t n,
                                       uint32_t timeout, int debug, octans_proto_reading_t *out) {
    if (replay) return __real_octans_proto_query_iface_ex(p, h, all, n, timeout, debug, out);
    (void)n; (void)timeout; (void)debug;
    size_t i = (size_t)(h - all);
    record("MAB"[i]);
    int percent = i == 0 ? mouse : i == 1 ? first : second;
    if (percent == -1) return 0;
    octans_proto_init_reading_from_entry(p, h, out);
    if (percent == -2) {
        out->offline = 1;
        return 1;
    }
    out->valid = 1;
    out->battery_percent = (int8_t)percent;
    out->power_state = OCTANS_PWR_DISCHARGING;
    out->cached_reading = cached;
    return 1;
}

size_t __wrap_octans_misiom_poll_all(const octans_merge_state_t *s, const octans_hid_info_t *h,
                                     size_t count, int *hit, octans_proto_reading_t *r, size_t n) {
    (void)s; (void)h; (void)count; (void)hit; (void)r; (void)n; return 0;
}
size_t __wrap_octans_airpods_poll(octans_proto_reading_t *r, size_t n, uint64_t now) {
    (void)r; (void)n; (void)now; return 0;
}
size_t __wrap_octans_xinput_enumerate_except(octans_xinput_battery_t *r, size_t n, unsigned skip) {
    (void)r; (void)n; (void)skip; return 0;
}
size_t __wrap_octans_bt_enumerate(octans_bt_battery_t *out, size_t n) {
    if (g435_level && n) {
        out[0] = (octans_bt_battery_t){.name=L"G435 Bluetooth Gaming Headset",
            .mac="001122334455", .battery_percent=(int8_t)g435_level, .has_audio_service=1,
            .is_connected=1, .has_property=1, .is_handsfree=1, .class_of_device=0x240404};
        return 1;
    }
    record('T');
    if (paused) SetEvent(stop);
    if (invalidate) octans_engine_invalidate_scan(invalidate);
    return 0;
}
size_t __wrap_octans_broad_scan_unknowns(const octans_hid_info_t *h, size_t n, int *hit,
                                        octans_broad_cache_t *cache, octans_broad_pending_t *path, int debug,
                                        octans_proto_reading_t *out, size_t cap) {
    (void)h; (void)n; (void)hit; (void)cache; (void)path; (void)debug; (void)out; (void)cap;
    if (qy_level && n == 3 && !hit[0] && cap) {
        ++qy_queries;
        if (qy_level < 0) return 0;
        octans_reading_init(out);
        out->valid = 1;
        out->vid = h[0].vid;
        out->pid = h[0].pid;
        out->kind = OCTANS_DEV_KEYBOARD;
        out->conn = OCTANS_CONN_DONGLE_24G;
        out->battery_percent = (int8_t)qy_level;
        out->power_state = OCTANS_PWR_DISCHARGING;
        strcpy(out->poll_group, h[0].group_key);
        wcscpy(out->name, h[0].product);
        return 1;
    }
    record('D');
    return 0;
}

static void receive(const octans_device_view_t *views, size_t count) {
    if (count && (views[0].startup_preview == OCTANS_PREVIEW_CLEAR_STARTUP ||
                  views[0].startup_preview == OCTANS_PREVIEW_CLEAR_ARRIVAL)) {
        record('R');
    } else if (count && views[0].startup_preview) {
        record('P');
        if (!preview_count) preview_count = count;
        for (size_t i = 0; i < count; ++i)
            CHECK(views[i].startup_preview && views[i].battery_percent >= 0);
    } else {
        record('F');
        final_count = count;
        for (size_t i = 0; i < count; ++i)
            if (views[i].vid == 0x3554) strcpy(keyboard_id, views[i].id);
    }
}

static void scan(int manual, const char *expected, size_t total) {
    octans_config_t cfg = {.ui_notify=receive};
    octans_engine_t *eng = octans_engine_create(&cfg);
    used = preview_count = final_count = 0;
    events[0] = 0;
    int rc = manual ? octans_engine_poll(eng, 1) : octans_engine_poll_background(eng, 1);
    CHECK(rc == (paused ? OCTANS_ERR_IO : OCTANS_OK));
    if (strcmp(events, expected)) fprintf(stderr, "expected %s, got %s\n", expected, events);
    CHECK(!strcmp(events, expected));
    CHECK(final_count == total && octans_engine_get_devices(eng, NULL, 0) == total);
    octans_engine_destroy(eng);
    ResetEvent(stop);
}

static void test_dispatch(const wchar_t *ini) {
    mouse = first = -1;
    second = 71;
    scan(0, "MABPTDF", 1); /* Only B replied. */
    octans_device_history_t history;
    octans_history_load(&history, ini);
    /* Pin the RoutesV1 format independently of subsequent table insertions. */
    CHECK(history.entries[0].device == 0x623b83201766ef78ULL);
    CHECK(history.entries[0].route == 0xb0381fb521549d7aULL);
    CHECK(!history.entries[1].device);
    first = 15;
    mouse = 48;
    scan(0, "BPMPTDF", 2); /* Even if A now answers, B wins before mouse and BT. */
    CHECK(preview_count == 1);
    second = -1;
    scan(0, "MPBAPTDF", 2); /* Preview M before slow B. B fails once, A still gets its turn. */
    second = 56;
    scan(0, "MPBPTDF", 2); /* One timeout never replaces B. */
    CHECK(keyboard_id[0]);
    wchar_t key[64];
    MultiByteToWideChar(CP_UTF8, 0, keyboard_id, -1, key, 64);
    CHECK(WritePrivateProfileStringW(L"UI", L"PinnedIds", key, ini));
    scan(0, "BPMPTDF", 2);
    CHECK(WritePrivateProfileStringW(L"UI", L"PinnedIds", NULL, ini));
    first = -1;
    scan(1, "MABTDF", 2); /* Manual rediscovery bypasses preferences. */
    first = 37;
    mouse = second = -1;
    paused = 1;
    scan(0, "MBAPTR", 0); /* Suspend after preview must not commit A. */
    paused = 0;
    cached = 1;
    scan(0, "MBATDF", 1); /* No preview or learning from replayed data. */
    cached = 0;
    second = -2;
    scan(0, "MBTDF", 0); /* Explicit offline is authoritative, no A fallback. */
    second = 53;
    scan(0, "MBPTDF", 1);
    devices[1].version++;
    scan(0, "MAPTDF", 1); /* Changed sibling invalidates the group. */
    devices[1].version--;
    first = second = -1;
    scan(0, "MBATDF", 0); /* No ghost when the receiver is silent. */
    CHECK(WritePrivateProfileStringW(L"DeviceProtection", L"RoutesV2", L"broken", ini));
    second = 51;
    scan(0, "MABPTDF", 1);

    /* Only the first scan publishes progress, even on a forced hotplug rescan. */
    octans_config_t cfg = {.ui_notify=receive};
    octans_engine_t *eng = octans_engine_create(&cfg);
    used = 0;
    CHECK(octans_engine_poll_background(eng, 1) == OCTANS_OK);
    CHECK(octans_engine_poll_background(eng, 1) == OCTANS_OK);
    CHECK(!strcmp(events, "BPMTDFBMTDF"));
    octans_engine_destroy(eng);
}

static void test_discovery(const wchar_t *ini) {
    octans_config_t cfg = {.ui_notify=receive};
    mouse = 65;
    first = -1;
    second = 52;
    present = 1;
    CHECK(WritePrivateProfileStringW(L"DevicePoll", L"dev:04f3:eweadnx23pro", L"300", ini));
    octans_engine_t *eng = octans_engine_create(&cfg);
    CHECK(octans_engine_reload_intervals(eng, GetTickCount64()));
    CHECK(!octans_engine_poll_background(eng, 1));
    uint64_t due = octans_engine_next_poll(eng, GetTickCount64()+300000);
    CHECK(due <= GetTickCount64()+15000);
    int old = enumerations;
    used = 0;
    CHECK(!octans_engine_discover(eng, 1));
    CHECK(!used && old == enumerations);
    present = 3;
    topology_changed = 1;
    CHECK(!octans_engine_discover(eng, 1));
    CHECK(!strcmp(events, "BTDF"));
    CHECK(final_count == 2 && octans_engine_next_poll(eng, 0) == due);
    used = 0;
    CHECK(!octans_engine_discover(eng, 0));
    CHECK(!strcmp(events, "TDF"));
    partial = 1;
    present = 1;
    CHECK(!octans_engine_discover(eng, 0));
    octans_device_view_t v[2];
    CHECK(octans_engine_get_devices(eng, v, 2) == 2);
    CHECK(v[0].power_state != OCTANS_PWR_SLEEPING && v[1].power_state != OCTANS_PWR_SLEEPING);
    partial = 0;
    present = 3;
    CHECK(!octans_engine_discover(eng, 1));
    octans_engine_destroy(eng);
    CHECK(WritePrivateProfileStringW(L"DevicePoll", NULL, NULL, ini));

    eng = octans_engine_create(&cfg);
    invalidate = eng;
    used = 0;
    CHECK(octans_engine_poll_background(eng, 1) == OCTANS_ERR_IO);
    CHECK(events[used-1] == 'R' && !octans_engine_get_devices(eng, NULL, 0));
    invalidate = NULL;
    CHECK(!octans_engine_poll_background(eng, 1));
    CHECK(final_count == 2);
    first = 46;
    second = -1;
    CHECK(!octans_engine_poll_background(eng, 1));
    used = 0;
    CHECK(!octans_engine_poll_background(eng, 1));
    CHECK(!strcmp(events, "MBATDF"));
    used = 0;
    CHECK(!octans_engine_poll_background(eng, 1));
    CHECK(!strcmp(events, "MATDF"));
    octans_engine_destroy(eng);
}

static void test_routes(void) {
    octans_device_history_t history = {0};
    const octans_hid_info_t *h = devices+2;
    proto_entry_t table[] = {
        OCTANS_PROTO("New", "New", 0x3554, 0xFA09, 0xFF04, 0, -1, OCTANS_DEV_KEYBOARD,
                     OCTANS_CONN_DONGLE_24G, FAM_KEYBOARD, VAR_KB_MCHOSE_BY, TX_OUTPUT_INTR,
                     0x13, 20, 0x4A, CURVE_NONE, 0),
        OCTANS_PROTO("Old", "Old", 0x3554, 0xFA09, 0xFF04, 0, -1, OCTANS_DEV_KEYBOARD,
                     OCTANS_CONN_DONGLE_24G, FAM_KEYBOARD, VAR_KB_MCHOSE_BY, TX_OUTPUT_INTR,
                     0x13, 20, 0x4A, CURVE_NONE, PROTO_F_DRAIN_FIRST)
    };
    CHECK(octans_history_learn(&history, h, 1, 0, table+1, 0));
    CHECK(!octans_history_learn(&history, h, 1, 0, table+1, 0));
    CHECK(octans_history_preferred(&history, h, 1, 0, table+1, 1) == 1);
    CHECK(octans_history_preferred(&history, h, 1, 0, table, 2) == 2);
    CHECK(!octans_history_preferred(&history, h, 1, 0, table, 1));
    /* A listener or stop-on-timeout implementation promoted above an
     * ordinary candidate could suppress it entirely on silence. */
    proto_entry_t terminal = table[1];
    terminal.tx = TX_LISTEN;
    octans_device_history_t passive = {0};
    CHECK(octans_history_learn(&passive, h, 1, 0, &terminal, 0));
    proto_entry_t overlapping[] = {table[0], terminal};
    CHECK(!octans_history_preferred(&passive, h, 1, 0, overlapping, 2));
    table[0].tx = TX_LISTEN;
    CHECK(!octans_history_preferred(&history, h, 1, 0, table, 2));
    table[0].tx = TX_FEATURE;
    CHECK(!octans_history_preferred(&history, h, 1, 0, table, 2));
    octans_hid_info_t other = *h;
    wcscpy(other.path, L"second-unit");
    CHECK(!octans_history_preferred(&history, &other, 1, 0, table+1, 1));
    other = *h;
    other.open_error = 5;
    CHECK(!octans_history_learn(&history, &other, 1, 0, table, 0));
    other = *h;
    other.input_len++;
    CHECK(!octans_history_preferred(&history, &other, 1, 0, table+1, 1));
    octans_hid_info_t reversed[] = {devices[2], devices[1]};
    CHECK(octans_history_learn(&history, devices, 3, 2, table+1, 0));
    CHECK(octans_history_preferred(&history, reversed, 2, 0, table+1, 1) == 1);
    other = *h;
    wcscpy(other.serial, L"ZAPJ9238T");
    other.unique_usb_id = 1;
    CHECK(octans_history_learn(&history, &other, 1, 0, table+1, 123));
    wcscpy(other.path, L"moved");
    strcpy(other.group_key, "another-port");
    CHECK(octans_history_preferred(&history, &other, 1, 0, table+1, 1) == 1);
    CHECK(octans_history_lookup(&history, &other, 1, 0) == 123);
    octans_hid_info_t duplicate[2] = {other, other};
    strcpy(duplicate[1].group_key, "second-device");
    CHECK(!octans_history_preferred(&history, duplicate, 2, 0, table+1, 1));
    other.version++;
    CHECK(!octans_history_preferred(&history, &other, 1, 0, table+1, 1));
    other.version--;
    other.unique_usb_id = 0;
    CHECK(!octans_history_preferred(&history, &other, 1, 0, table+1, 1));

    /* A failed or cached round breaks the substitution streak. */
    CHECK(!octans_history_learn(&history, h, 1, 0, table, 0));
    CHECK(!octans_history_learn(&history, h, 1, 0, NULL, 0));
    CHECK(!octans_history_learn(&history, h, 1, 0, table, 0));
    CHECK(octans_history_learn(&history, h, 1, 0, table, 0));
    CHECK(octans_history_preferred(&history, h, 1, 0, table, 2) == 1);

    /* Fill all slots. Retain the oldest if still attached, evict an absent one. */
    memset(&history, 0, sizeof(history));
    other = *h;
    for (int i = 0; i < 64; ++i) {
        other.version = (uint16_t)i;
        CHECK(octans_history_learn(&history, &other, 1, 0, table+1, 10+i));
    }
    CHECK(!octans_history_learn(&history, devices, 3, 0, table, 0));
    octans_history_begin(&history, h, 1);
    CHECK(octans_history_learn(&history, devices, 3, 0, table, 0));
    CHECK(octans_history_lookup(&history, h, 1, 0) == 10);
    other.version = 1;
    CHECK(!octans_history_lookup(&history, &other, 1, 0));
    octans_proto_reading_t r = {.valid=1, .battery_percent=0};
    CHECK(octans_reading_is_live(&r));
    r.offline = 1;
    CHECK(!octans_reading_is_live(&r));
    r.offline = 0;
    r.asleep = 1;
    CHECK(!octans_reading_is_live(&r));
    r.asleep = 0;
    r.battery_percent = -1;
    CHECK(!octans_reading_is_live(&r));
}

static void test_late_device(void) {
    octans_config_t cfg = {.ui_notify=receive};
    octans_engine_t *eng = octans_engine_create(&cfg);
    mouse = -1;
    first = 45;
    second = 70;
    CHECK(!octans_engine_poll_background(eng, 1));
    CHECK(final_count == 1);
    used = 0;
    mouse = 64;
    CHECK(!octans_engine_discover(eng, 1));
    CHECK(!strcmp(events, "MTDF") && final_count == 2);
    used = 0;
    CHECK(!octans_engine_discover(eng, 1));
    CHECK(!used);
    octans_engine_destroy(eng);

    /* A second identical mouse plugged in mid-interval must not be
     * discarded as a duplicate of the sleeping/deferred first slot. */
    octans_hid_info_t saved = devices[1];
    present = 1;
    eng = octans_engine_create(&cfg);
    CHECK(!octans_engine_poll_background(eng, 1));
    devices[1] = devices[0];
    strcpy(devices[1].group_key, "second-mouse");
    wcscpy(devices[1].path, L"another-mouse");
    present = 2;
    used = 0;
    CHECK(!octans_engine_discover(eng, 0));
    CHECK(!strcmp(events, "ATDF"));
    octans_device_view_t v[2];
    CHECK(octans_engine_get_devices(eng, v, 2) == 2);
    CHECK(strcmp(v[0].id, v[1].id) && v[0].battery_percent + v[1].battery_percent == 109);
    CHECK(!octans_engine_poll(eng, 1) && final_count == 2);
    octans_engine_destroy(eng);
    /* A partial snapshot must not associate the second unit with the
     * first one's alias or pinned ID while the other reading is pending. */
    octans_engine_t *both = octans_engine_create(&cfg);
    used = preview_count = 0;
    CHECK(!octans_engine_poll_background(both, 1));
    CHECK(final_count == 2 && preview_count != 1);
    octans_engine_destroy(both);
    devices[1] = saved;
    present = 3;
}

static void test_reconnect(const wchar_t *ini) {
    octans_config_t cfg = {.ui_notify=receive};
    const wchar_t *id = L"dev:04f3:eweadnx23pro";
    CHECK(WritePrivateProfileStringW(L"DevicePoll", id, L"300", ini));
    present = 1;
    mouse = 61;
    octans_engine_t *eng = octans_engine_create(&cfg);
    CHECK(octans_engine_reload_intervals(eng, GetTickCount64()));
    CHECK(!octans_engine_poll_background(eng, 1));
    present = 0;
    CHECK(!octans_engine_discover(eng, 0));
    present = 1;
    mouse = 83;
    used = 0;
    CHECK(!octans_engine_discover(eng, 0));
    CHECK(!strcmp(events, "MTDF"));
    octans_device_view_t v[2];
    CHECK(octans_engine_get_devices(eng, v, 2) == 1 && v[0].battery_percent == 83 &&
          v[0].power_state == OCTANS_PWR_DISCHARGING);

    /* Remove + reinsert within the debounce window, no net path change. */
    mouse = 84;
    used = 0;
    octans_engine_note_arrival(eng, L"MOUSE");
    octans_engine_note_arrival(eng, L"mouse");
    CHECK(!octans_engine_discover(eng, 0));
    CHECK(!strcmp(events, "MTDF"));
    CHECK(octans_engine_get_devices(eng, v, 2) == 1 && v[0].battery_percent == 84);
    used = 0;
    CHECK(!octans_engine_discover(eng, 0) && !strcmp(events, "TDF"));

    /* A newly attached interface may be listed before Windows permits
     * querying its capabilities. Its path need not change when it is ready. */
    present = 3;
    first = second = -1;
    devices[1].open_error = ERROR_ACCESS_DENIED;
    devices[1].usage_page = 0;
    CHECK(!octans_engine_discover(eng, 0));
    devices[1].open_error = 0;
    devices[1].usage_page = 0xFF02;
    first = 77;
    used = 0;
    CHECK(!octans_engine_poll_background(eng, 0));
    CHECK(strchr(events, 'A') && !strchr(events, 'M') && final_count == 2);
    octans_engine_destroy(eng);
    CHECK(WritePrivateProfileStringW(L"DevicePoll", id, NULL, ini));

    /* An unrelated device change during startup must not cancel the one
     * pending recheck for a remembered, temporarily silent receiver. */
    eng = octans_engine_create(&cfg);
    mouse = -1;
    CHECK(!octans_engine_poll_background(eng, 1));
    CHECK(final_count == 1);
    mouse = 49;
    used = 0;
    CHECK(!octans_engine_discover(eng, 0));
    CHECK(!octans_engine_discover(eng, 1));
    CHECK(strchr(events, 'M') && final_count == 2);
    octans_engine_destroy(eng);
}

static void test_auto(const wchar_t *dir) {
    octans_hid_info_t h[2] = {
        {.vid=0x7777, .pid=0x1111, .usage_page=0xff02, .usage=2, .input_len=17, .output_len=17,
         .path=L"port1", .group_key="group1", .interface_num=2, .product=L"Test Mouse"}
    };
    h[1] = h[0];
    wcscpy(h[1].path, L"port2");
    strcpy(h[1].group_key, "group2");
    wchar_t path[MAX_PATH];
    swprintf(path, MAX_PATH, L"%ls\\devices.ini", dir);
    octans_user_rule_t rules[4];
    octans_broad_pending_t pending = {.count=2, .hits={
        {0, OCTANS_DEV_MOUSE, VAR_COMPX_A_OUTPUT}, {1, OCTANS_DEV_MOUSE, VAR_COMPX_A_OUTPUT}}};
    CHECK(octans_broad_save(path, h, &pending, 2));
    CHECK(octans_user_rules_load_file(path, rules, 4) == 2);
    CHECK(strcmp(rules[0].section, rules[1].section));
    CHECK(octans_broad_rule_allowed(rules, h, 2, 0));
    CHECK(!octans_broad_rule_allowed(rules, h, 2, 1));
    h[0].input_len++;
    CHECK(!octans_broad_rule_allowed(rules, h, 2, 0));
    h[0].input_len--;
    wchar_t section[64];
    MultiByteToWideChar(CP_UTF8, 0, rules[0].section, -1, section, 64);
    CHECK(WritePrivateProfileStringW(section, L"auto", L"0", path));
    CHECK(!octans_broad_save(path, h, &pending, 2));
    CHECK(!GetPrivateProfileIntW(section, L"auto", 1, path));
    strcpy(rules[0].section, "Auto_7777_1111");
    CHECK(!octans_broad_rule_allowed(rules, h, 2, 0));
    CHECK(octans_broad_rule_allowed(rules, h, 1, 0));
    h[0].is_system_exclusive = 1;
    CHECK(!octans_broad_rule_allowed(rules, h, 1, 0));
    CHECK(octans_user_rules_parse_text(L"[auto]\nvid=7777\nproto=compx_a\nauto=1\n"
                                       L"[user]\nvid=7777\nproto=compx_b\n", rules, 1) == 1);
    CHECK(!strcmp(rules[0].section, "user"));
    DeleteFileW(path);
}

static void test_a7_dock(void) {
    /* Reproduce the ordering in the 3837:1018 capture: the dock enumerates
     * first, then a non-battery collection, then the actual receiver. */
    devices[0] = (octans_hid_info_t){.vid=0x3837, .pid=0x1012, .usage_page=0xFF00, .usage=1,
        .input_len=65, .output_len=65, .interface_num=-1, .product=L"MCHOSE MagDock",
        .path=L"dock", .group_key="dock"};
    devices[1] = (octans_hid_info_t){.vid=0x3837, .pid=0x1018, .version=6,
        .usage_page=0xFF0B, .usage=0xC4, .input_len=61, .output_len=61, .feature_len=61,
        .interface_num=2, .product=L"MCHOSE A7 V3 Ultra+", .path=L"aux", .group_key="a7"};
    devices[2] = devices[1];
    devices[2].usage_page = 0xFF01;
    devices[2].usage = 1;
    devices[2].input_len = devices[2].output_len = devices[2].feature_len = 64;
    wcscpy(devices[2].path, L"battery");
    present = 3;
    mouse = first = -1;
    second = 39;
    scan(0, "BPTDF", 1);
    octans_config_t cfg = {.ui_notify=receive};
    octans_engine_t *eng = octans_engine_create(&cfg);
    present = 0;
    CHECK(!octans_engine_poll_background(eng, 1));
    present = 3;
    used = preview_count = 0;
    invalidate = eng;
    CHECK(octans_engine_discover(eng, 0) == OCTANS_ERR_IO);
    invalidate = NULL;
    CHECK(!strcmp(events, "BPTR") && !octans_engine_get_devices(eng, NULL, 0));
    used = preview_count = 0;
    CHECK(!octans_engine_discover(eng, 0));
    CHECK(!strcmp(events, "BPTDF") && preview_count == 1);
    octans_device_view_t v[2];
    CHECK(octans_engine_get_devices(eng, v, 2) == 1 && v[0].battery_percent == 39);
    used = 0;
    second = 42;
    invalidate = eng;
    octans_engine_note_arrival(eng, L"battery");
    CHECK(octans_engine_discover(eng, 0) == OCTANS_ERR_IO);
    invalidate = NULL;
    CHECK(!strcmp(events, "BPTP"));
    CHECK(octans_engine_get_devices(eng, v, 2) == 1 && v[0].battery_percent == 39);
    octans_engine_destroy(eng);
}

static void test_g435(void) {
    CHECK(octans_proto_skip_generic(0x046D, 0x0ACB));
    CHECK(!octans_proto_skip_generic(0x046D, 0x0ADF));
    octans_config_t cfg = {.ui_notify=receive};
    octans_engine_t *eng = octans_engine_create(&cfg);
    present = 0;
    const int levels[] = {60, 60, 80, 80};
    for (size_t i = 0; i < ARRAYSIZE(levels); ++i) {
        g435_level = levels[i];
        CHECK(octans_engine_poll(eng, 1) == OCTANS_OK);
        octans_device_view_t v[2] = {0};
        CHECK(octans_engine_get_devices(eng, v, 2) == 1);
        CHECK(v[0].conn == OCTANS_CONN_BLUETOOTH && v[0].kind == OCTANS_DEV_HEADSET);
        CHECK(v[0].battery_percent == g435_level && v[0].power_state != OCTANS_PWR_CHARGING);
    }
    g435_level = 0;
    octans_engine_destroy(eng);
}

static void test_receiver_io(void) {
    octans_config_t cfg = {0};
    octans_device_view_t v[2] = {0};
    replay = 1;
    present = 1;
    devices[0] = (octans_hid_info_t){.vid=0x258A, .pid=0x01BB, .version=0x0112,
        .usage_page=0xFF02, .usage=2, .interface_num=1, .input_len=20, .output_len=20,
        .path=L"k98", .group_key="k98", .manufacturer=L"SINOWEALTH", .product=L"2.4G Wireless Receiver"};
    for (scenario = K98_PRO; scenario <= NO_REPLY; ++scenario) {
        octans_engine_t *eng = octans_engine_create(&cfg);
        identities = 0;
        for (int poll = 0; poll < 2; ++poll) {
            CHECK(!octans_engine_poll(eng, !poll));
            CHECK(octans_engine_get_devices(eng, v, 2) == 1);
            CHECK(v[0].battery_percent == 98 && !strcmp(v[0].id, "dev:258a:24gwirelessreceiver"));
            CHECK(!wcscmp(v[0].name, scenario == K98_PRO ? L"KZZI K98 Pro" : devices[0].product));
            CHECK(identities == 1);
        }
        if (scenario == K98_PRO) {
            scenario = OTHER_MODEL;
            CHECK(!octans_engine_poll(eng, 1));
            CHECK(octans_engine_get_devices(eng, v, 2) == 1 && identities == 2);
            CHECK(!wcscmp(v[0].name, devices[0].product));
            scenario = K98_PRO;
        }
        octans_engine_destroy(eng);
    }
    devices[0].version++;
    CHECK(!octans_proto_is_k98_pro(&devices[0]));
    devices[0].version--;
    devices[0].is_system_exclusive = 1;
    CHECK(!octans_proto_is_k98_pro(&devices[0]) && identities == 1);

    devices[0] = (octans_hid_info_t){.vid=0x04B4, .pid=0x2412, .version=0x0100,
        .usage_page=0xFFA0, .usage=1, .interface_num=2, .input_len=32, .output_len=32,
        .path=L"dw3", .group_key="dw3", .manufacturer=L"Flydigi", .product=L"Flydigi Direwolf 3"};
    CHECK(!queues);
    const octans_hid_info_t ctl = devices[0];
    octans_hid_info_t vendor = ctl;
    vendor.usage_page = 0xFFEE;
    vendor.interface_num = 3;
    vendor.usage = 0;
    vendor.input_len = vendor.output_len = vendor.feature_len = 64;
    wcscpy(vendor.path, L"vendor");
    devices[1] = ctl;
    devices[1].interface_num = 0;
    devices[1].usage_page = 1;
    devices[1].usage = 5;
    devices[1].input_len = 10;
    devices[1].output_len = 0;
    wcscpy(devices[1].path, L"gamepad");
    present = 3;
    for (int order = 0; order < 2; ++order)
    for (int silent = 0; silent <= 1; ++silent) {
        devices[order * 2] = ctl;
        devices[2 - order * 2] = vendor;
        octans_engine_t *eng = octans_engine_create(&cfg);
        scenario = silent ? NO_REPLY : 0;
        queues = heartbeats = 0;
        CHECK(!octans_engine_poll(eng, 1));
        CHECK(queues == 1 && heartbeats == 1 && packets == 241);
        CHECK(octans_engine_get_devices(eng, v, 2) == (size_t)!silent);
        if (!silent) CHECK(v[0].battery_percent == 80 && v[0].conn == OCTANS_CONN_DONGLE_24G);
        octans_engine_destroy(eng);
    }
    present = 1;
    devices[0] = vendor;
    octans_engine_t *eng = octans_engine_create(&cfg);
    queues = heartbeats = 0;
    CHECK(!octans_engine_poll(eng, 1) && !heartbeats && !queues);
    CHECK(opens == closes);
    octans_engine_destroy(eng);
    replay = 0;
}

static void check_delayed_status(uint16_t pid, const wchar_t *ini) {
    const octans_hid_info_t original = devices[0];
    present = replay = 1;
    devices[0] = (octans_hid_info_t){.vid=0x24AE,.pid=pid,.usage_page=0xFF00,.usage=2,
        .input_len=19,.output_len=19,.path=L"vt7s",.group_key="vt7s",.product=L"Vt7s V2"};
    opens = closes = packets = 0;
    octans_engine_t *eng = octans_engine_create(NULL);
    octans_device_view_t v;
    CHECK(!octans_engine_poll(eng, 1));
    CHECK(octans_engine_get_devices(eng, &v, 1) == 0 && opens == 1 && !closes);
    CHECK(!octans_engine_poll_background(eng, 0) && packets == 1 && !closes);
    CHECK(!octans_engine_poll_background(eng, 1));
    CHECK(octans_engine_get_devices(eng, &v, 1) == 1 && v.battery_percent == 80);
    CHECK(!octans_engine_poll_background(eng, 1));
    CHECK(octans_engine_get_devices(eng, &v, 1) == 1 && v.power_state == OCTANS_PWR_DISCHARGING);
    CHECK(opens == 1 && !closes && packets == 4);
    wchar_t key[64];
    CHECK(v.query_selectable && MultiByteToWideChar(CP_UTF8,0,v.id,-1,key,64));
    CHECK(WritePrivateProfileStringW(L"DeviceQuery",key,L"1",ini));
    octans_engine_reload_intervals(eng,GetTickCount64());
    uint64_t sample = v.updated_ms;
    merge_time = sample + 119999;
    CHECK(!octans_engine_poll_background(eng,1) && packets==5);
    CHECK(octans_engine_get_devices(eng,&v,1)==1 && v.power_state==OCTANS_PWR_DISCHARGING);
    merge_time = sample + 120000;
    CHECK(!octans_engine_poll_background(eng,1) && packets==6);
    CHECK(octans_engine_get_devices(eng,&v,1)==1 && v.power_state==OCTANS_PWR_SLEEPING &&
          v.updated_ms==sample);
    CHECK(WritePrivateProfileStringW(L"DeviceQuery",key,L"2",ini));
    octans_engine_reload_intervals(eng,GetTickCount64());
    merge_time = sample + OCTANS_ASLEEP_KEEP_MS;
    CHECK(!octans_engine_poll_background(eng,1) && packets==6);
    CHECK(octans_engine_get_devices(eng,&v,1)==1 && v.cached_reading && v.battery_percent==80);
    ++merge_time;
    CHECK(!octans_engine_poll_background(eng,1) && packets==6);
    CHECK(octans_engine_get_devices(eng,&v,1)==1 && v.power_state==OCTANS_PWR_UNKNOWN &&
          v.battery_percent==-1 && v.updated_ms==sample && v.query_selectable);
    present=0;
    CHECK(!octans_engine_poll(eng,1) && !octans_engine_get_devices(eng,&v,1));
    present=1;
    merge_time=0;
    CHECK(WritePrivateProfileStringW(L"DeviceQuery",NULL,NULL,ini));
    octans_engine_destroy(eng);
    CHECK(closes == 1);
    replay = 0;
    devices[0] = original;
}

/* Age the sample instead of waiting five minutes. These paths use the
 * same real 42/43 frames and HID mocks as the full engine replay below. */
static void test_puck_expiry(const octans_hid_info_t *info) {
    const proto_entry_t *entry = NULL;
    for (size_t i=0; i<g_protocols_count; ++i)
        if (g_protocols[i].variant == VAR_INDEP_STEAM_2025 &&
            octans_proto_matches_iface(&g_protocols[i],info)) entry = &g_protocols[i];
    CHECK(entry != NULL);
    if (!entry) return;
    octans_proto_reading_t cache = {0}, out;
    uint64_t stamp = 0;
    puck_packet=2; puck_index=0;
    CHECK(octans_proto_poll_puck(entry,info,250,&cache,&stamp,&out));
    CHECK(cache.valid && out.battery_percent==95 && !out.cached_reading);
    stamp -= 30000;
    uint64_t sample = stamp;
    puck_packet=puck_index=0;
    CHECK(octans_proto_poll_puck(entry,info,250,&cache,&stamp,&out));
    CHECK(out.cached_reading && stamp==sample && out.battery_percent==95);
    stamp = GetTickCount64() - OCTANS_ASLEEP_KEEP_MS - 1;
    puck_index=0;
    CHECK(!octans_proto_poll_puck(entry,info,250,&cache,&stamp,&out));
    CHECK(!cache.valid && !out.valid && out.battery_percent < 0);
    /* A charging report before power-off must not leak into the next wake. */
    puck_packet=4; puck_index=0;
    CHECK(octans_proto_poll_puck(entry,info,250,&cache,&stamp,&out));
    CHECK(out.power_state == OCTANS_PWR_CHARGING && out.battery_percent == 72);
    stamp = GetTickCount64() - 7200000ULL;
    puck_packet=1; puck_index=0;
    CHECK(!octans_proto_poll_puck(entry,info,250,&cache,&stamp,&out));
    puck_packet=puck_index=0;
    CHECK(!octans_proto_poll_puck(entry,info,250,&cache,&stamp,&out));
    CHECK(!cache.valid && !out.valid && out.battery_percent < 0 &&
          out.power_state != OCTANS_PWR_CHARGING);
    puck_packet=2; puck_index=0;
    CHECK(octans_proto_poll_puck(entry,info,250,&cache,&stamp,&out));
    CHECK(!out.cached_reading && out.battery_percent==95 && out.power_state==OCTANS_PWR_DISCHARGING);
}

static void test_puck_activity(void) {
    octans_hid_info_t old = devices[0];
    present = replay = 1;
    devices[0] = (octans_hid_info_t){.vid=0x28DE,.pid=0x1304,.interface_num=2,
        .usage_page=0xFF00,.usage=1,.input_len=54,.output_len=64,.feature_len=64,
        .group_key="puck",.path=L"puck",.product=L"Steam Controller Puck"};
    octans_engine_t *eng = octans_engine_create(NULL);
    octans_device_view_t v;
    test_puck_expiry(&devices[0]);
    opens = closes = puck_index = puck_packet = 0;
    CHECK(!octans_engine_poll(eng,1) && !octans_engine_get_devices(eng,&v,1));
    puck_packet=3; puck_index=0;
    CHECK(!octans_engine_poll(eng,1) && puck_index==3);
    CHECK(octans_engine_get_devices(eng,&v,1)==1 && v.battery_percent==95 && !v.cached_reading);
    CHECK(!v.query_selectable); /* Puck MI2..5 share a single receiver and channel. */
    uint64_t stamp=v.updated_ms;
    puck_packet=0; puck_index=0;
    CHECK(!octans_engine_poll_background(eng,1));
    CHECK(octans_engine_get_devices(eng,&v,1)==1 && v.battery_percent==95 &&
          v.power_state==OCTANS_PWR_DISCHARGING && v.cached_reading && v.updated_ms==stamp);
    puck_packet=1; puck_index=0;
    CHECK(!octans_engine_poll_background(eng,1));
    CHECK(octans_engine_get_devices(eng,&v,1)==1 && v.power_state==OCTANS_PWR_SLEEPING);
    puck_packet=0; puck_index=0;
    CHECK(!octans_engine_poll_background(eng,1));
    CHECK(octans_engine_get_devices(eng,&v,1)==1 && v.cached_reading &&
          v.power_state==OCTANS_PWR_DISCHARGING && v.updated_ms==stamp);
    puck_packet=2; puck_index=0;
    CHECK(!octans_engine_poll_background(eng,1));
    CHECK(octans_engine_get_devices(eng,&v,1)==1 && !v.cached_reading && v.battery_percent==95);
    CHECK(!v.query_selectable);
    present=0;
    CHECK(!octans_engine_poll_background(eng,1));
    present=1; puck_packet=puck_index=0;
    CHECK(!octans_engine_poll_background(eng,1));
    CHECK(!octans_engine_get_devices(eng,&v,1) || v.power_state==OCTANS_PWR_SLEEPING);
    octans_engine_destroy(eng);
    CHECK(opens==closes);
    devices[0]=old; replay=0;
}

static int property_reads, property_pct;
int __wrap_octans_usb_battery(const octans_hid_info_t *info) {
    CHECK(info->vid == 0x1EA7 || info->vid == 0x0D8C || octans_ths319pro(info));
    ++property_reads;
    return property_pct;
}

static void test_windows_battery(void) {
    octans_hid_info_t original = devices[0];
    int old_mouse = mouse;
    mouse = -1;
    present = 1;
    for (int headset=0; headset<3; ++headset) {
        devices[0] = headset==2 ? (octans_hid_info_t){.vid=0x4C4A,.pid=0x4455,.version=0x0100,
            .interface_num=3,.usage_page=0xFF02,.usage=2,.input_len=65,.output_len=65,
            .group_key="ths",.path=L"headset",.manufacturer=L"THI Headphone",.product=L"THS-319PRO"} :
            headset ? (octans_hid_info_t){.vid=0x0D8C,.pid=0x0334,.version=0x0100,
            .interface_num=3,.usage_page=0xFF02,.usage=2,.input_len=64,.output_len=64,
            .group_key="v11",.path=L"headset",.product=L"iKF-V11 Max"} :
            (octans_hid_info_t){.vid=0x1EA7,.pid=0x0907,.version=0x0300,.interface_num=1,
            .usage_page=0xFF00,.usage=0x50,.input_len=65,.output_len=65,.group_key="gk",
            .path=L"keyboard",.manufacturer=L"SEMITE",.product=L"USB-HID Gaming Keyboar"};
        octans_engine_t *eng=octans_engine_create(NULL);
        octans_device_view_t v;
        property_reads=0;
        property_pct=-1;
        CHECK(!octans_engine_poll(eng,1) && !octans_engine_get_devices(eng,&v,1));
        property_pct=255;
        CHECK(!octans_engine_poll(eng,1) && !octans_engine_get_devices(eng,&v,1));
        property_pct=62;
        CHECK(!octans_engine_poll(eng,1) && octans_engine_get_devices(eng,&v,1)==1);
        CHECK(v.battery_percent==62 && v.kind==(headset ? OCTANS_DEV_HEADSET : OCTANS_DEV_KEYBOARD));
        if (headset==2) {
            CHECK(!wcscmp(v.name,L"THS-319PRO") && v.power_state==OCTANS_PWR_UNKNOWN);
            CHECK(octans_proto_skip_generic_iface(devices));
            octans_hid_info_t other = devices[0];
            wcscpy(other.product,L"THS-319MAX");
            CHECK(!octans_ths319pro(&other));
            other = devices[0];
            other.is_bluetooth=1;
            CHECK(!octans_ths319pro(&other));
            other = devices[0];
            other.is_system_exclusive=1;
            CHECK(!octans_ths319pro(&other));
        }
        devices[0].interface_num++;
        CHECK(!octans_engine_poll(eng,1) && !octans_engine_get_devices(eng,&v,1));
        CHECK(property_reads==3);
        octans_engine_destroy(eng);
    }
    devices[0]=original;
    mouse=old_mouse;
}

static void test_vendor_identity(void) {
    octans_hid_info_t old=devices[0];
    size_t saved=present;
    replay=present=1;
    opens=closes=0;
    for (int atk=0;atk<2;++atk) {
        devices[0]=(octans_hid_info_t){.vid=atk?0x373B:0x0B05,.pid=atk?0x11D9:0x1CAC,
            .interface_num=atk?1:3,.usage_page=atk?0xFF04:0xFF00,.usage=atk?2:1,
            .input_len=atk?17:64,.output_len=atk?17:64,.group_key="vendor",.path=L"vendor"};
        const proto_entry_t *e=NULL;
        for (size_t j=0;j<g_protocols_count;++j)
            if (octans_proto_matches_iface(&g_protocols[j],devices)) { e=&g_protocols[j]; break; }
        CHECK(e!=NULL);
        int16_t cache=0;
        for (cetra_mask=-1;e && cetra_mask<=3;++cetra_mask) {
            octans_proto_reading_t r;
            CHECK(octans_proto_query_iface_cached(e,devices,devices,1,0,0,&cache,&r));
            if (atk) {
                CHECK(model_reads==1 && r.merge_by_stable_id && r.battery_percent==68);
                CHECK(!wcscmp(r.name,L"ATK F1 Ultimate 2.0"));
            } else {
                CHECK(r.battery_percent==75 && r.battery_case==99);
                CHECK(r.power_state==(cetra_mask<0 ? OCTANS_PWR_UNKNOWN :
                      cetra_mask==3 ? OCTANS_PWR_CHARGING : OCTANS_PWR_DISCHARGING));
            }
        }
    }
    CHECK(opens==10 && opens==closes);
    devices[0]=old;
    present=saved;
    replay=0;
}

static void test_cx_missing_identity(void) {
    octans_hid_info_t h[3] = {
        {.vid=0x3554,.pid=0xFA09,.interface_num=1,.usage_page=0xFF02,.usage=2,
         .input_len=20,.output_len=20,.group_key="same",.path=L"hid#dev#one&0001#x",
         .manufacturer=L"CX",.product=L"2.4G Wireless Receiver"},
        {.vid=0x3554,.pid=0xFA09,.interface_num=1,.usage_page=0xFF04,.usage=2,
         .feature_len=8,.group_key="same",.path=L"hid#dev#one&0002#x"}
    };
    h[2]=h[0];
    wcscpy(h[2].path,L"hid#dev#two&0001#x");
    wcscpy(h[2].manufacturer,L"Compx");
    uint8_t policy[3];
    octans_proto_classify_fa09(h,1,policy);
    CHECK(policy[0] == FA09_K98);
    const int replies[] = {-1, 7, 8};
    for (int i=0; i<3; ++i) {
        identity_result = replies[i];
        octans_proto_classify_fa09(h,3,policy);
        CHECK(policy[0] == FA09_K98 && policy[1] == FA09_SKIP && policy[2] == FA09_DEFAULT);
    }
    CHECK(identity_reads == 3);
    h[0].version = 0x0102;
    identity_result = 8;
    identity_k1 = 1;
    octans_proto_classify_fa09(h,3,policy);
    CHECK(policy[0] == FA09_DEFAULT && policy[2] == FA09_DEFAULT);
    h[0].version = 0;
    octans_proto_classify_fa09(h,3,policy);
    CHECK(policy[0] == FA09_K98 && policy[2] == FA09_DEFAULT);
    identity_result = identity_k1 = 0;
    devices[0]=h[0];
    wcscpy(h[0].path,L"bad");
    octans_proto_classify_fa09(h,3,policy);
    CHECK(policy[0] == FA09_K98 && policy[1] == FA09_SKIP && policy[2] == FA09_DEFAULT);
    present=replay=1;
    packets=opens=closes=0;
    octans_engine_t *eng=octans_engine_create(NULL);
    CHECK(!octans_engine_poll(eng,1));
    CHECK(!octans_engine_poll_background(eng,1));
    CHECK(!octans_engine_poll(eng,1));
    octans_engine_destroy(eng);
    CHECK(opens && opens==closes);
    replay=0;
}

static void test_gt98(void) {
    octans_hid_info_t h[3] = {
        {.vid=0x3554,.pid=0xFA09,.interface_num=1,.usage_page=0xFF02,.usage=2,
         .input_len=20,.output_len=20,.group_key="same",.path=L"hid#dev#one&0001#x"},
        {.vid=0x3554,.pid=0xFA09,.interface_num=1,.usage_page=0xFF04,.usage=2,
         .feature_len=8,.group_key="same",.path=L"hid#dev#one&0002#x",.product=L"GT98 Keyboard"}
    };
    h[2]=h[0];
    wcscpy(h[2].path,L"hid#dev#two&0001#x");
    uint8_t policy[3];
    octans_proto_classify_fa09(h,3,policy);
    CHECK(policy[0]==FA09_GT98 && policy[1]==FA09_SKIP && policy[2]==FA09_DEFAULT);
    for (size_t i=0; i<3; ++i) {
        const wchar_t *other[] = {L"GT87 Keyboard", L"A98 Keyboard", L"GT98 Pro"};
        wcscpy(h[1].product,other[i]);
        octans_proto_classify_fa09(h,3,policy);
        CHECK(policy[0]==FA09_DEFAULT && policy[1]==FA09_DEFAULT);
    }
    /* Only the sibling has a name. Opening the anonymous control for
     * writing would fail the transport assertion above. */
    wcscpy(h[1].product,L"GT98 Keyboard");
    devices[0]=h[0];
    devices[1]=h[1];
    present=2;
    replay=1;
    packets=opens=closes=0;
    octans_engine_t *eng=octans_engine_create(NULL);
    octans_device_view_t v;
    CHECK(!octans_engine_poll(eng,1) && !octans_engine_get_devices(eng,&v,1));
    CHECK(!octans_engine_poll_background(eng,0) && packets==1);
    CHECK(!octans_engine_poll_background(eng,1) && packets==3);
    CHECK(octans_engine_get_devices(eng,&v,1)==1 && v.kind==OCTANS_DEV_KEYBOARD && v.battery_percent==99);
    CHECK(!wcscmp(v.name,L"HP GT98") && !wcscmp(v.brand,L"HP"));
    CHECK(!octans_engine_poll(eng,1) && opens>0);
    octans_engine_destroy(eng);
    CHECK(opens==closes);
    devices[0]=h[0];
    wcscpy(devices[0].manufacturer,L"SIN");
    wcscpy(devices[0].product,L"2.4");
    devices[0].version=0x3001;
    present=1;
    packets=opens=closes=0;
    eng=octans_engine_create(NULL);
    CHECK(!octans_engine_poll(eng,1));
    for (int k=0;k<4;++k) {
        CHECK(!octans_engine_poll_background(eng,k!=0));
        CHECK(octans_engine_get_devices(eng,&v,1)==1 && v.battery_percent==97);
        CHECK(!wcscmp(v.name,L"iLovbee B98"));
        CHECK(v.power_state==(k<2 ? OCTANS_PWR_CHARGING :
                            k==2 ? OCTANS_PWR_SLEEPING : OCTANS_PWR_DISCHARGING));
        if (k==1) CHECK(v.cached_reading);
    }
    octans_engine_destroy(eng);
    CHECK(opens && opens==closes);
    h[0].vid=0x258A;
    h[0].pid=0x010C;
    wcscpy(h[0].product,L"A98 Keyboard");
    CHECK(!octans_proto_no_power_group(h,h,1));
    wcscpy(h[0].product,L"HP GT98");
    CHECK(octans_proto_no_power_group(h,h,1));
    h[0].is_bluetooth=1;
    CHECK(!octans_proto_no_power_group(h,h,1));
    replay=0;
}

/* Make just this slot due. A forced scan would discard the enumeration cache. */
static void poll_due(octans_engine_t *eng, const wchar_t *ini, const char *id) {
    wchar_t key[128];
    CHECK(MultiByteToWideChar(CP_UTF8,0,id,-1,key,128));
    CHECK(WritePrivateProfileStringW(L"DevicePoll",key,L"30",ini));
    octans_engine_reload_intervals(eng,1);
    CHECK(!octans_engine_poll_background(eng,0));
    CHECK(WritePrivateProfileStringW(L"DevicePoll",key,NULL,ini));
    octans_engine_reload_intervals(eng,1);
}

static void test_rule_template(void) {
    devices[0]=(octans_hid_info_t){.vid=0x35BB,.pid=0xD019,.interface_num=1,
        .usage_page=0xFF02,.usage=2,.input_len=17,.output_len=17,.path=L"vendor",.group_key="template"};
    present=replay=1;
    opens=closes=0;
    octans_user_rule_t rule={.template_variant=VAR_COMPX_A_OUTPUT,.kind=OCTANS_DEV_MOUSE,
        .conn=OCTANS_CONN_DONGLE_24G};
    octans_proto_reading_t reading;
    CHECK(octans_user_rule_query_iface(&rule,devices,10,&reading,NULL,0,NULL)==1);
    CHECK(reading.valid && reading.battery_percent==68 && opens==1 && closes==1);
    devices[0].is_system_exclusive=1;
    CHECK(!octans_user_rule_query_iface(&rule,devices,10,&reading,NULL,0,NULL) && opens==1);
    devices[0]=(octans_hid_info_t){.vid=0x24AE,.pid=0x14A9,.usage_page=0xFF00,.usage=14,
        .input_len=33,.output_len=33,.path=L"vendor"};
    rule=(octans_user_rule_t){.vid=0x24AE,.pid=0x14A9,.interface_num=-1,.tx=TX_OUTPUT_INTR};
    CHECK(!octans_user_rule_matches_iface(&rule,devices));
    CHECK(!octans_user_rule_query_iface(&rule,devices,10,&reading,NULL,0,NULL) && opens==1);
    rule.tx=TX_LISTEN;
    CHECK(!octans_user_rule_matches_iface(&rule,devices));
    devices[0].usage=2;
    devices[0].input_len=devices[0].output_len=19;
    CHECK(octans_user_rule_matches_iface(&rule,devices));
    rule.tx=TX_OUTPUT_INTR;
    CHECK(!octans_user_rule_query_iface(&rule,devices,10,&reading,NULL,0,NULL) && opens==1);
    replay=0;
}

static void test_vendor_routes(void) {
    devices[0]=(octans_hid_info_t){.vid=0x391D,.pid=0x1A2A,.interface_num=1,
        .usage_page=0xFFA0,.usage=2,.input_len=64,.output_len=64,
        .path=L"hid#dev&mi_01&col01#x",.group_key="falcon"};
    present=replay=vendor_silent=1;
    opens=closes=vendor_writes=0;
    octans_engine_t *eng=octans_engine_create(NULL);
    octans_device_view_t v;
    CHECK(!octans_engine_poll(eng,1) && vendor_writes==1);
    CHECK(!octans_engine_get_devices(eng,&v,1));
    vendor_silent=0;
    CHECK(!octans_engine_poll(eng,1) && vendor_writes==3);
    CHECK(octans_engine_get_devices(eng,&v,1)==1 && v.battery_percent==95 &&
          v.power_state==OCTANS_PWR_CHARGING);
    devices[0].interface_num=4;
    CHECK(!octans_engine_poll(eng,1) && vendor_writes==3);
    octans_engine_destroy(eng);

    devices[0]=(octans_hid_info_t){.vid=0x369B,.pid=0x0043,.interface_num=-1,
        .usage_page=0xFFA0,.usage=2,.input_len=64,.output_len=64,.path=L"vendor",.group_key="wire"};
    eng=octans_engine_create(NULL);
    CHECK(!octans_engine_poll(eng,1) && vendor_writes==4);
    CHECK(octans_engine_get_devices(eng,&v,1)==1 && v.conn==OCTANS_CONN_WIRED &&
          v.power_state==OCTANS_PWR_CHARGING);
    present=0;
    CHECK(!octans_engine_poll(eng,1) && vendor_writes==4);
    CHECK(!octans_engine_get_devices(eng,&v,1));
    octans_engine_destroy(eng);
    CHECK(opens==closes);
    replay=0;
}

static void test_bykc_cache(const wchar_t *ini) {
    devices[0]=(octans_hid_info_t){.vid=0x32C2,.pid=0x27,.interface_num=2,
        .usage_page=0xFF0F,.usage=1,.input_len=32,.output_len=16,.path=L"vendor",
        .manufacturer=L"HS6219",.product=L"2.4G Wireless Receiver",.group_key="bykc"};
    present=replay=bykc_drop=1;
    opens=closes=bykc_reads=0;
    octans_engine_t *eng=octans_engine_create(NULL);
    octans_device_view_t v;
    CHECK(!octans_engine_poll(eng,1) && bykc_reads==1);
    CHECK(octans_engine_get_devices(eng,&v,1)==1 && v.battery_percent==50 &&
          !wcscmp(v.name,L"BYKC Wireless Receiver"));
    octans_device_view_t first=v;
    bykc_drop=0;
    poll_due(eng,ini,v.id);
    CHECK(bykc_reads==2);
    CHECK(octans_engine_get_devices(eng,&v,1)==1 && !wcscmp(v.name,L"Inphic IN7 Pro") &&
          !strcmp(first.id,v.id));
    bykc_drop=1;
    poll_due(eng,ini,v.id);
    CHECK(bykc_reads==2);
    CHECK(octans_engine_get_devices(eng,&v,1)==1 && !wcscmp(v.name,L"Inphic IN7 Pro") &&
          !wcscmp(v.brand,L"Inphic"));
    CHECK(!octans_engine_poll(eng,1) && bykc_reads==3);
    CHECK(octans_engine_get_devices(eng,&v,1)==1 && !wcscmp(v.name,L"Inphic IN7 Pro") &&
          !wcscmp(v.brand,L"Inphic"));
    octans_engine_destroy(eng);
    wcscpy(devices[0].manufacturer,L"OM6239");
    eng=octans_engine_create(NULL);
    CHECK(!octans_engine_poll(eng,1) && bykc_reads==3);
    CHECK(octans_engine_get_devices(eng,&v,1)==1 && !wcscmp(v.name,L"Fenglingdu A7S (2.4G)"));
    octans_engine_destroy(eng);
    CHECK(opens==closes);
    replay=bykc_drop=0;
}

static void test_rose_output(const wchar_t *ini) {
    /* #120, 38FF:0001. Same descriptor as the user's 68 s capture. */
    present = 1;
    replay = 1;
    devices[0] = (octans_hid_info_t){.vid=0x38FF,.pid=1,.interface_num=3,
        .usage_page=0xFF66,.usage=1,.input_len=64,.output_len=64,.path=L"rose",
        .group_key="rose",.product=L"ROSE FIRST ANGEL"};
    for (scenario = ROSE_INTR_OK; scenario <= ROSE_PUSH; ++scenario) {
        rose_writes = rose_controls = rose_reads = opens = closes = 0;
        octans_engine_t *eng = octans_engine_create(NULL);
        CHECK(!octans_engine_poll(eng, 1));
        CHECK(opens == 1 && closes == 1 && rose_writes == 1);
        CHECK(rose_controls == (scenario == ROSE_CONTROL_OK || scenario == ROSE_BOTH_FAIL));
        octans_device_view_t v = {0};
        if (scenario <= ROSE_CONTROL_OK) {
            CHECK(rose_reads == 2 && octans_engine_get_devices(eng, &v, 1) == 1);
            CHECK(v.battery_percent == 75 && v.battery_left == 80 && v.battery_case == 90);
            CHECK(v.query_selectable);
            wchar_t key[64];
            CHECK(MultiByteToWideChar(CP_UTF8,0,v.id,-1,key,64));
            CHECK(WritePrivateProfileStringW(L"DeviceQuery",L"other-device",L"1",ini));
            octans_engine_reload_intervals(eng,GetTickCount64());
            CHECK(!octans_engine_poll_background(eng,1) && rose_writes==2);
            CHECK(octans_engine_get_devices(eng,&v,1)==1);
            uint64_t sample = v.updated_ms;
            CHECK(WritePrivateProfileStringW(L"DeviceQuery",key,L"1",ini));
            octans_engine_reload_intervals(eng,GetTickCount64());
            CHECK(!octans_engine_poll_background(eng,1) && rose_writes==2);
            CHECK(!octans_engine_poll(eng,1) && rose_writes==2);
            CHECK(octans_engine_get_devices(eng,&v,1)==1 && v.cached_reading &&
                  v.updated_ms==sample && v.battery_percent==75);
            CHECK(WritePrivateProfileStringW(L"DeviceQuery",key,L"2",ini));
            octans_engine_reload_intervals(eng,GetTickCount64());
            CHECK(!octans_engine_poll(eng,1) && rose_writes==3);
            CHECK(octans_engine_get_devices(eng,&v,1)==1 && !v.cached_reading);
            /* An allowed, silent route must keep its normal sleep/removal policy. */
            int saved_scenario = scenario;
            scenario = ROSE_SILENT;
            CHECK(!octans_engine_poll_background(eng,1) && rose_writes==4);
            CHECK(octans_engine_get_devices(eng,&v,1)==1 && v.power_state==OCTANS_PWR_SLEEPING);
            present=0;
            CHECK(!octans_engine_poll(eng,1) && octans_engine_get_devices(eng,&v,1)==1 &&
                  v.power_state==OCTANS_PWR_SLEEPING);
            present=1;
            scenario=saved_scenario;
            CHECK(WritePrivateProfileStringW(L"DeviceQuery",key,L"1bad",ini));
            octans_engine_reload_intervals(eng,GetTickCount64());
            CHECK(!octans_engine_poll(eng,1) && rose_writes==5);
            CHECK(octans_engine_get_devices(eng,&v,1)==1 && v.battery_percent==75);
            sample = v.updated_ms;
            CHECK(WritePrivateProfileStringW(L"DeviceQuery",key,L"1",ini));
            octans_engine_reload_intervals(eng,GetTickCount64());
            merge_time = sample + OCTANS_ASLEEP_KEEP_MS + 1;
            CHECK(!octans_engine_poll_background(eng,1) && rose_writes==5);
            CHECK(octans_engine_get_devices(eng,&v,1)==1 && v.cached_reading &&
                  v.battery_percent==-1 && !v.battery_parts && v.updated_ms==sample);
            present=0;
            partial=1;
            CHECK(octans_engine_poll(eng,1)==OCTANS_ERR_IO && octans_engine_get_devices(eng,&v,1)==1);
            partial=0;
            CHECK(!octans_engine_poll(eng,1) && !octans_engine_get_devices(eng,&v,1));
            merge_time=0;
            present=1;
            CHECK(WritePrivateProfileStringW(L"DeviceQuery",NULL,NULL,ini));
        } else if (scenario == ROSE_PUSH) {
            CHECK(rose_reads == 5 && octans_engine_get_devices(eng,&v,1) == 1);
            CHECK(v.kind == OCTANS_DEV_HEADSET && v.battery_percent == 80 && !v.battery_parts);
            poll_due(eng,ini,v.id);
            CHECK(rose_writes == 2 && rose_reads == 11);
        } else {
            CHECK(!octans_engine_get_devices(eng, &v, 1));
            CHECK(rose_reads == (scenario == ROSE_SILENT ? 6 : 0));
        }
        octans_engine_destroy(eng);
    }
    replay = 0;
}

static void test_qingyu_idle(void) {
    octans_hid_info_t original[3];
    memcpy(original, devices, sizeof(devices));
    devices[0] = (octans_hid_info_t){.vid=0x05AC,.pid=0x024F,.interface_num=3,
        .usage_page=0xFF60,.usage=0x61,.input_len=33,.output_len=33,.path=L"qy",
        .group_key="qingyu",.product=L"2.4G Wireless Receiver"};
    devices[1] = (octans_hid_info_t){.vid=0x05AC,.pid=0x024F,.usage_page=1,.usage=6,
        .path=L"keys",.group_key="qingyu",.is_system_exclusive=1};
    devices[2] = (octans_hid_info_t){.vid=0x05AC,.pid=0x024F,.usage_page=0xFF59,.usage=0x61,
        .interface_num=4,.input_len=65,.output_len=65,.path=L"aux",.group_key="qingyu"};
    present = 3;
    replay = 0;
    mouse = first = second = -1;
    octans_engine_t *eng = octans_engine_create(NULL);
    octans_device_view_t v;
    qy_level = -1;
    CHECK(!octans_engine_poll_background(eng, 1) && qy_queries == 1);
    qy_level = 51;
    CHECK(!octans_engine_poll_background(eng, 1) && qy_queries == 1);
    CHECK(!octans_engine_poll(eng, 1) && qy_queries == 2);
    CHECK(octans_engine_get_devices(eng, &v, 1) == 1 && v.battery_percent == 51);
    uint64_t stamp = v.updated_ms;
    qy_level = 42;
    CHECK(!octans_engine_poll_background(eng, 1) && qy_queries == 2);
    CHECK(octans_engine_get_devices(eng, &v, 1) == 1 && v.cached_reading &&
          v.updated_ms == stamp && v.battery_percent == 51);
    octans_kbd_activity_note(octans_hotplug_path_key(L"keys"), GetTickCount64());
    CHECK(!octans_engine_poll_background(eng, 1) && qy_queries == 3);
    CHECK(octans_engine_get_devices(eng, &v, 1) == 1 && !v.cached_reading && v.battery_percent == 42);
    present = 0;
    CHECK(!octans_engine_poll_background(eng, 1));
    present = 3;
    CHECK(!octans_engine_poll_background(eng, 1) && qy_queries == 4);
    CHECK(!octans_engine_poll_background(eng, 1) && qy_queries == 4);
    octans_engine_destroy(eng);
    octans_kbd_activity_sync(NULL, 0, NULL);
    qy_level = 0;
    memcpy(devices, original, sizeof(devices));
}

static void test_shared_receivers(void) {
    replay = 1;
    for (shared_case = ML7_LATE; shared_case <= FIXED_F1; ++shared_case) {
        shared_writes = shared_wait = packets = opens = closes = 0;
        devices[0] = (octans_hid_info_t){.vid=0x1A2C,.pid=0x8FFF,.interface_num=0,
            .usage_page=0xFF02,.usage=2,.input_len=65,.output_len=65,.path=L"shared",
            .group_key="shared",.product=L"USB Composite Device"};
        devices[1] = devices[2] = devices[0];
        devices[1].usage_page = devices[2].usage_page = 1;
        devices[1].is_system_exclusive = devices[2].is_system_exclusive = 1;
        devices[2].usage = 6;
        devices[2].interface_num = 1;
        present = shared_case == ML7_EARLY || shared_case == MIXED_KB ||
                  shared_case == MIXED_LATE || shared_case == MIXED_SILENT ? 3 : 2;
        if (shared_case == FIXED_F1) {
            present = 1;
            devices[0] = (octans_hid_info_t){.vid=0x1EA7,.pid=0x0064,.version=0x0200,.interface_num=-1,
                .usage_page=0xFFB5,.usage=1,.input_len=8,.output_len=8,.path=L"shared",
                .group_key="shared",.product=L"2.4G Mouse"};
        }
        octans_engine_t *eng = octans_engine_create(NULL);
        CHECK(!octans_engine_poll(eng,1));
        octans_device_view_t v = {0};
        size_t count = octans_engine_get_devices(eng,&v,1);
        if (shared_case == ML7_LATE || shared_case == ML7_EARLY ||
            shared_case == MIXED_LATE || shared_case == MIXED_KB) {
            CHECK(count == 1 && v.battery_percent == 81);
            CHECK(v.kind == (shared_case == MIXED_KB ? OCTANS_DEV_KEYBOARD : OCTANS_DEV_MOUSE));
            if (shared_case != MIXED_KB) CHECK(!wcscmp(v.name,L"ThundeRobot ML7"));
        } else CHECK(!count);
        if (shared_case == MIXED_LATE) CHECK(shared_writes == 3 && packets == 3 && shared_wait == 4800);
        if (shared_case == MIXED_SILENT) CHECK(shared_writes == 3 && shared_wait == 5700);
        if (shared_case == ML7_LATE) CHECK(shared_writes == 2 && packets == 3 && shared_wait == 1200);
        if (shared_case == ML7_SILENT) CHECK(shared_writes == 2 && shared_wait == 2100);
        if (shared_case == ML7_EARLY || shared_case == MIXED_KB || shared_case == ML7_UNPLUG)
            CHECK(shared_writes == 1);
        if (shared_case == FIXED_F1) CHECK(shared_writes == 3);
        CHECK(opens == closes);
        octans_engine_destroy(eng);
    }
    replay = 0;
}

static void test_round_20261225_scan(const wchar_t *ini) {
    octans_hid_info_t saved[ARRAYSIZE(devices)];
    memcpy(saved, devices, sizeof(devices));
    replay = 1;

    /* 1. Lingbao M9 / M9 Pro: all 6 PIDs run in live persistent passive scan, zero writes,
     *    brand="Lingbao", bounded <=150ms first-open wait, cached aging & 600s expiry. */
    sim25_mode = 1;
    const struct { uint16_t vid, pid, usage; int wired; const wchar_t *prod; } lb[] = {
        {0x379Au, 0x0CF0u, 1u, 0, L"Lingbao M9"},
        {0x379Au, 0x0CEFu, 1u, 1, L"Lingbao M9"},
        {0x248Au, 0x5B4Au, 1u, 0, L"Lingbao M9"},
        {0x248Au, 0x5B49u, 4u, 1, L"Lingbao M9"},
        {0x093Au, 0x522Cu, 1u, 0, L"LINGBAO M9"},
        {0x093Au, 0x522Cu, 4u, 0, L"LINGBAO M9"},
        {0x093Au, 0x622Cu, 1u, 1, L"LINGBAO M9"},
        {0x093Au, 0x622Cu, 4u, 1, L"LINGBAO M9"}
    };
    for (size_t k = 0; k < ARRAYSIZE(lb); ++k) {
        devices[0] = (octans_hid_info_t){
            .vid = lb[k].vid, .pid = lb[k].pid, .interface_num = 2,
            .usage_page = 0xFF05u, .usage = lb[k].usage,
            .input_len = 33u, .output_len = 33u, .feature_len = 9u,
            .path = L"lb0", .group_key = "lb0"
        };
        wcscpy(devices[0].product, lb[k].prod);
        present = 1;
        opens = closes = sim25_writes = sim25_wait = 0;
        sim25_pulse[0] = 1; sim25_pulse_raw[0] = 75u;
        octans_engine_t *eng = octans_engine_create(NULL);
        octans_device_view_t v = {0};
        CHECK(!octans_engine_poll(eng, 1));
        CHECK(opens == 1 && sim25_writes == 0 && sim25_wait <= 151);
        CHECK(octans_engine_get_devices(eng, &v, 1) == 1);
        CHECK(wcscmp(v.brand, L"Lingbao") == 0 && v.battery_percent == 75 && !v.cached_reading);
        CHECK(v.conn == (lb[k].wired ? OCTANS_CONN_WIRED : OCTANS_CONN_DONGLE_24G));
        /* Silence at +60s: cached_reading=1, updated_ms stays frozen. */
        uint64_t sample = v.updated_ms;
        merge_time = sample + 60000ULL;
        poll_due(eng, ini, v.id);
        CHECK(octans_engine_get_devices(eng, &v, 1) == 1 && v.cached_reading &&
              v.battery_percent == 75 && v.updated_ms == sample);
        /* Silence at +600s: expired and removed; stays removed on next silent poll. */
        merge_time = sample + 600000ULL;
        poll_due(eng, ini, v.id);
        CHECK(octans_engine_get_devices(eng, &v, 1) == 0);
        merge_time = sample + 615000ULL;
        CHECK(!octans_engine_poll(eng, 1));
        CHECK(octans_engine_get_devices(eng, &v, 1) == 0);
        /* Wake up with a fresh push: persistent handle still open (no reopen), updates immediately. */
        sim25_pulse[0] = 1; sim25_pulse_raw[0] = (uint8_t)(0x80u | 68u);
        merge_time = sample + 630000ULL;
        CHECK(!octans_engine_poll(eng, 1));
        CHECK(opens == 1 && sim25_writes == 0);
        CHECK(octans_engine_get_devices(eng, &v, 1) == 1 && !v.cached_reading &&
              v.battery_percent == 68 && v.power_state == OCTANS_PWR_CHARGING);
        merge_time = 0;
        octans_engine_destroy(eng);
        CHECK(opens == closes);
    }

    /* Lingbao no-initial-packet startup + late push + dual-mode wireless/wired merge & unplug. */
    {
        devices[0] = (octans_hid_info_t){
            .vid = 0x379Au, .pid = 0x0CF0u, .interface_num = 2,
            .usage_page = 0xFF05u, .usage = 1u, .input_len = 33u, .output_len = 33u, .feature_len = 9u,
            .path = L"lb_rx", .group_key = "lb_rx", .product = L"Lingbao M9"
        };
        devices[1] = (octans_hid_info_t){
            .vid = 0x379Au, .pid = 0x0CEFu, .interface_num = 2,
            .usage_page = 0xFF05u, .usage = 1u, .input_len = 33u, .output_len = 33u, .feature_len = 9u,
            .path = L"lb_usb", .group_key = "lb_usb", .product = L"Lingbao M9"
        };
        present = 1;
        opens = closes = sim25_writes = sim25_wait = 0;
        sim25_pulse[0] = sim25_pulse[1] = 0;
        octans_engine_t *eng = octans_engine_create(NULL);
        octans_device_view_t v[2];
        CHECK(!octans_engine_poll(eng, 1));
        CHECK(opens == 1 && sim25_writes == 0 && sim25_wait == 150);
        CHECK(octans_engine_get_devices(eng, v, 2) == 0);
        /* Mouse wakes on next poll -> 1 ms read on open handle. */
        sim25_wait = 0; sim25_pulse[0] = 1; sim25_pulse_raw[0] = 74u;
        CHECK(!octans_engine_poll(eng, 1));
        CHECK(opens == 1 && sim25_writes == 0 && sim25_wait <= 2);
        CHECK(octans_engine_get_devices(eng, v, 2) == 1 && v[0].battery_percent == 74 &&
              v[0].conn == OCTANS_CONN_DONGLE_24G);
        /* Plug USB cable while 2.4G stays connected -> merged into 1 card preferring 2.4G + CHARGING. */
        present = 2;
        sim25_pulse[0] = 1; sim25_pulse_raw[0] = 74u;
        sim25_pulse[1] = 1; sim25_pulse_raw[1] = (uint8_t)(0x80u | 76u);
        CHECK(!octans_engine_poll(eng, 1));
        CHECK(sim25_writes == 0 && octans_engine_get_devices(eng, v, 2) == 1);
        CHECK(v[0].conn == OCTANS_CONN_DONGLE_24G && v[0].power_state == OCTANS_PWR_CHARGING);
        /* Unplug 2.4G receiver -> switches to WIRED (usb handle stays open); unplug cable -> drops. */
        devices[0] = devices[1]; present = 1;
        sim25_pulse[1] = 1; sim25_pulse_raw[1] = (uint8_t)(0x80u | 78u);
        CHECK(!octans_engine_poll(eng, 1));
        CHECK(opens == 2 && closes == 1);
        CHECK(octans_engine_get_devices(eng, v, 2) == 1 && v[0].conn == OCTANS_CONN_WIRED &&
              v[0].battery_percent == 78);
        present = 0;
        CHECK(!octans_engine_poll(eng, 1));
        CHECK(octans_engine_get_devices(eng, v, 2) == 0);
        octans_engine_destroy(eng);
        CHECK(opens == closes);
    }

    /* 2. Langtu T87 / T87 Ultra: exact sendReportSuper(16) chunking (24+8 / 56), strictly 1 write
     *    on silence, zero cross-protocol/BT/513B writes, charging unverified (OCTANS_PWR_UNKNOWN). */
    sim25_mode = 2;
    const struct {
        uint16_t pid, up, u; uint16_t len; int bt; const wchar_t *prod;
        int silent_wr; uint8_t exp_len_byte, exp_last;
        int live_wr; int expect_card; const wchar_t *expect_name;
    } lt[] = {
        {0xFEFCu, 0xFF80u, 0x0001u, 33u, 0, L"T87Ultra-2.4G",   1, 0x18u, 0u, 2, 1, L"LANGTU T87 Ultra"},
        {0xFEFCu, 0xFF80u, 0x0001u, 65u, 0, L"T87Ultra-2.4G",   1, 0x38u, 1u, 1, 1, L"LANGTU T87 Ultra"},
        {0xFEFCu, 0xFF80u, 0x0001u, 33u, 1, L"T87Ultra-2.4G",   0, 0x00u, 0u, 0, 0, L""},
        {0xFEFEu, 0xFF60u, 0x0061u, 33u, 0, L"Langtu T87-2.4G", 1, 0x18u, 0u, 2, 1, L"LANGTU T87"},
        {0x8006u, 0xFF68u, 0x0061u, 65u, 0, L"Langtu T87-USB",  1, 0x38u, 1u, 1, 1, L"LANGTU T87 (Wired)"},
        {0x8006u, 0xFF68u, 0x0061u, 65u, 1, L"Langtu T87-USB",  0, 0x00u, 0u, 0, 0, L""},
        {0x8006u, 0xFF80u, 0x0009u, 513u,0, L"Langtu T87-USB",  0, 0x00u, 0u, 0, 0, L""},
        {0x80A1u, 0xFF68u, 0x0061u, 65u, 0, L"T87Ultra-USB",    1, 0x38u, 1u, 1, 1, L"LANGTU T87 Ultra (Wired)"}
    };
    for (size_t k = 0; k < ARRAYSIZE(lt); ++k) {
        devices[0] = (octans_hid_info_t){
            .vid = 0x0C45u, .pid = lt[k].pid, .interface_num = 2,
            .usage_page = lt[k].up, .usage = lt[k].u,
            .input_len = lt[k].len, .output_len = lt[k].len, .is_bluetooth = lt[k].bt,
            .path = L"lt0", .group_key = "lt0"
        };
        wcscpy(devices[0].product, lt[k].prod);
        present = 1;
        /* Timeout case: strictly silent_wr writes and zero fallthrough. */
        opens = closes = sim25_writes = sim25_wait = sim25_reply_pct = sim25_reply_wired = 0;
        octans_engine_t *eng = octans_engine_create(NULL);
        octans_device_view_t v = {0};
        CHECK(!octans_engine_poll(eng, 1));
        CHECK(sim25_writes == lt[k].silent_wr);
        if (lt[k].silent_wr) {
            CHECK(opens == 1 && sim25_wait <= 350);
            CHECK(sim25_last_wr[0][1] == 0xAAu && sim25_last_wr[0][2] == 0x10u &&
                  sim25_last_wr[0][3] == lt[k].exp_len_byte && sim25_last_wr[0][7] == lt[k].exp_last);
        } else {
            CHECK(opens == 0);
        }
        CHECK(octans_engine_get_devices(eng, &v, 1) == 0);
        octans_engine_destroy(eng);
        CHECK(opens == closes);

        if (!lt[k].expect_card) continue;
        /* Live reply case: verifies 24+8 chunk completion (33B) or single 56B (65B) & OCTANS_PWR_UNKNOWN. */
        opens = closes = sim25_writes = sim25_wait = 0;
        sim25_reply_pct = 82;
        eng = octans_engine_create(NULL);
        CHECK(!octans_engine_poll(eng, 1));
        CHECK(opens == 1 && sim25_writes == lt[k].live_wr);
        if (lt[k].live_wr == 2) {
            CHECK(sim25_last_wr[1][1] == 0xAAu && sim25_last_wr[1][2] == 0x10u &&
                  sim25_last_wr[1][3] == 0x08u && sim25_last_wr[1][4] == 0x18u && sim25_last_wr[1][7] == 1u);
        }
        CHECK(octans_engine_get_devices(eng, &v, 1) == 1 && v.battery_percent == 82 &&
              v.power_state == OCTANS_PWR_UNKNOWN && wcscmp(v.name, lt[k].expect_name) == 0);
        octans_engine_destroy(eng);
        CHECK(opens == closes);
    }
    /* Dual-mode T87 Ultra 2.4G + USB merges into 1 card preferring 2.4G. */
    {
        devices[0] = (octans_hid_info_t){
            .vid = 0x0C45u, .pid = 0xFEFCu, .interface_num = 2,
            .usage_page = 0xFF80u, .usage = 1u, .input_len = 33u, .output_len = 33u,
            .path = L"lt_rx", .group_key = "lt_rx", .product = L"T87Ultra-2.4G"
        };
        devices[1] = (octans_hid_info_t){
            .vid = 0x0C45u, .pid = 0x80A1u, .interface_num = 2,
            .usage_page = 0xFF68u, .usage = 0x0061u, .input_len = 65u, .output_len = 65u,
            .path = L"lt_usb", .group_key = "lt_usb", .product = L"T87Ultra-USB"
        };
        present = 2;
        opens = closes = sim25_writes = 0;
        sim25_reply_pct = 80; sim25_reply_wired = 84;
        octans_engine_t *eng = octans_engine_create(NULL);
        octans_device_view_t v[2];
        CHECK(!octans_engine_poll(eng, 1));
        CHECK(octans_engine_get_devices(eng, v, 2) == 1 && v[0].conn == OCTANS_CONN_DONGLE_24G);
        devices[0] = devices[1]; present = 1;
        CHECK(!octans_engine_poll(eng, 1));
        CHECK(octans_engine_get_devices(eng, v, 2) == 1 && v[0].conn == OCTANS_CONN_WIRED);
        octans_engine_destroy(eng);
        CHECK(opens == closes);
    }

    /* 3. MCHOSE 41E4: no XearONE 55 65 00 init, 65B still works, Bluetooth blocked with 0 writes. */
    sim25_mode = 3;
    {
        devices[0] = (octans_hid_info_t){
            .vid = 0x41E4u, .pid = 0x3402u, .interface_num = 2,
            .usage_page = 0xFF90u, .usage = 1u, .input_len = 64u, .output_len = 64u,
            .path = L"mc0", .group_key = "mc0", .product = L"MCHOSE S9 PRO"
        };
        present = 1;
        /* 64B silent: only 1 write [55 65 01], never [55 65 00]. */
        opens = closes = sim25_writes = sim25_reply_pct = 0;
        octans_engine_t *eng = octans_engine_create(NULL);
        CHECK(!octans_engine_poll(eng, 1));
        CHECK(opens == 1 && sim25_writes == 1 &&
              sim25_last_wr[0][0] == 0x55u && sim25_last_wr[0][1] == 0x65u && sim25_last_wr[0][2] == 0x01u);
        octans_engine_destroy(eng);
        CHECK(opens == closes);

        /* Bluetooth FF90:0001: 0 opens, 0 writes. */
        devices[0].is_bluetooth = 1;
        opens = closes = sim25_writes = 0;
        eng = octans_engine_create(NULL);
        CHECK(!octans_engine_poll(eng, 1));
        CHECK(opens == 0 && sim25_writes == 0);
        octans_engine_destroy(eng);

        /* 65B non-BT: retries leading-00 [00 55 65 01] (never 55 65 00) and parses reply. */
        devices[0].is_bluetooth = 0;
        devices[0].input_len = devices[0].output_len = 65u;
        opens = closes = sim25_writes = 0;
        sim25_reply_pct = 79;
        eng = octans_engine_create(NULL);
        octans_device_view_t v = {0};
        CHECK(!octans_engine_poll(eng, 1));
        CHECK(opens == 1 && sim25_writes == 2 &&
              sim25_last_wr[0][2] == 0x01u && sim25_last_wr[1][0] == 0x00u && sim25_last_wr[1][3] == 0x01u);
        CHECK(octans_engine_get_devices(eng, &v, 1) == 1 && v.battery_percent == 79);
        octans_engine_destroy(eng);
        CHECK(opens == closes);
    }

    sim25_mode = 0;
    replay = 0;
    memcpy(devices, saved, sizeof(devices));
    present = ARRAYSIZE(devices);
}

int main(void) {
    wchar_t tmp[MAX_PATH], root[MAX_PATH], dir[MAX_PATH], ini[MAX_PATH];
    DWORD len = GetTempPathW(MAX_PATH, tmp);
    if (!len || len > MAX_PATH-64 || !GetTempFileNameW(tmp, L"oct", 0, root) ||
        !DeleteFileW(root) || !CreateDirectoryW(root, NULL) ||
        !SetEnvironmentVariableW(L"APPDATA", root)) return 2;
    swprintf(dir, MAX_PATH, L"%ls\\Octans", root);
    swprintf(ini, MAX_PATH, L"%ls\\config.ini", dir);
    stop = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!stop) return 2;
    octans_hid_set_stop_event(stop);
    test_routes();
    test_dispatch(ini);
    test_discovery(ini);
    test_late_device();
    test_reconnect(ini);
    test_auto(dir);
    test_g435();
    test_a7_dock();
    test_receiver_io();
    test_qingyu_idle();
    test_puck_activity();
    test_windows_battery();
    test_rule_template();
    test_vendor_routes();
    test_bykc_cache(ini);
    test_rose_output(ini);
    check_delayed_status(0x1411,ini);
    check_delayed_status(0x14A9,ini);
    check_delayed_status(0x1421,ini);
    check_delayed_status(0x1412,ini);
    check_delayed_status(0x146D,ini);
    check_delayed_status(0x14A5,ini);
    check_delayed_status(0x1460,ini);
    check_delayed_status(0x1459,ini);
    check_delayed_status(0x1462,ini);
    check_delayed_status(0x1417,ini);
    check_delayed_status(0x1B06,ini);
    test_shared_receivers();
    test_vendor_identity();
    test_cx_missing_identity();
    test_gt98();
    test_round_20261225_scan(ini);
    octans_hid_set_stop_event(NULL);
    CloseHandle(stop);
    DeleteFileW(ini);
    RemoveDirectoryW(dir);
    RemoveDirectoryW(root);
    printf("test_device_scan: %d/%d assertions passed\n", checks-failures, checks);
    return failures != 0;
}
