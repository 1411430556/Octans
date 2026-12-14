#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <hidsdi.h>
#include <hidpi.h>
#include <stdio.h>
#include <string.h>
#include "capture.h"
#include "../core/hid_parse.h"
#include "../core/bluetooth.h"
#include "../core/xinput.h"
#include "../engine/diag.h"
#include "../engine/diag_observer.h"
#include "../engine/family_request.h"
#include "octans_version.h"

typedef struct capture capture_t;
typedef struct channel {
    capture_t *owner;
    octans_hid_info_t info;
    octans_hid_dev_t dev;
    HANDLE reader;
    volatile LONG ended;
    unsigned index, seen, open, input_count;
    unsigned char safe_input[256];
    int stalled;
    octans_packet_t *packets;
} channel_t;

struct capture {
    octans_capture_t *job;
    SRWLOCK lock;
    octans_textbuf_t text;
    HANDLE mutex, stop;
    octans_target_t targets[2];
    octans_target_t other[OCTANS_CHOICES];
    int linking;
    int ambiguous[2];
    int targets_n, pads, pad_count, bt_count;
    octans_textbuf_t attempts;
    ULONGLONG first_scan;
    unsigned scans;
    unsigned channels_n, samples, polls, generation, next_control, next_peer;
    ULONGLONG controls_until;
    octans_hid_info_t hid[OCTANS_MAX_HID_IFACES];
    octans_hid_topology_t topo[OCTANS_MAX_HID_IFACES];
    octans_bt_battery_t bt[OCTANS_MAX_BT_DEVICES];
    octans_bt_evidence_t evidence[OCTANS_MAX_BT_DEVICES];
    channel_t channels[OCTANS_MAX_HID_IFACES];
    char last_view[2048];
    char pad_text[65536];
    char *hex;
};

static LONG read_flag(volatile LONG *value) { return InterlockedCompareExchange(value, 0, 0); }
static ULONGLONG elapsed(capture_t *c) { return GetTickCount64() - c->job->started; }
static int stopping(capture_t *c) {
    return read_flag(&c->job->cancel) || read_flag(&c->job->limited) || octans_hid_paused();
}

/* Always reserve space for a complete maximum-length HID report plus footer.
 * A full segment stops recording visibly instead of cutting a packet in half. */
#define LINE_ROOM (65536u * 8u + 512u)
#define HEAD_ROOM 256u
static void write_line(capture_t *c, const char *fmt, ...) {
    octans_textbuf_t *t = &c->text;
    if (read_flag(&c->job->limited)) return;
    octans_tb_printf(t, "+%llums ", elapsed(c));
    va_list args;
    va_start(args, fmt);
    octans_tb_vprintf(t, fmt, args);
    va_end(args);
    octans_tb_printf(t, "\r\n");
    if (t->truncated || t->cap - t->len < LINE_ROOM + 1024u) {
        InterlockedExchange(&c->job->limited, 1);
        SetEvent(c->job->wake);
    }
}

static void observe(void *ctx, const char *group, const char *line) {
    capture_t *c = ctx;
    AcquireSRWLockExclusive(&c->lock);
    if (c->job->broad) {
        /* Raw input is collected through the descriptor-checked channels below. */
        if (strncmp(line,"HID-READ ",9) || !strstr(line," data=")) {
            int id = -1;
            for (int i=0; i<c->job->count; ++i) {
                const octans_target_t *t = c->job->choices+i;
                if (strcmp(group,t->group) && (!*t->bt_group || strcmp(group,t->bt_group))) continue;
                if (id>=0) { id=-2; break; }
                id=i;
            }
            write_line(c,"[monitor] match_candidate=%d %s",id,line);
            ++c->polls;
        }
    }
    for (int i = 0; i < c->targets_n; ++i) {
        if ((!c->ambiguous[i] && !strcmp(group, c->targets[i].group)) ||
            (c->targets[i].bt_group[0] && !strcmp(group, c->targets[i].bt_group)) ||
            (c->pads && !strcmp(group, "xinput"))) {
            write_line(c, "[monitor] target=%d %s", i, line);
            ++c->polls;
            break;
        }
    }
    ReleaseSRWLockExclusive(&c->lock);
}

void octans_capture_free_packets(octans_packet_t **head) {
    while (*head) {
        octans_packet_t *p = *head;
        *head = p->next;
        HeapFree(GetProcessHeap(), 0, p);
    }
}

int octans_capture_packet(octans_packet_t **list, int source, const unsigned char *data,
                          size_t size, ULONGLONG ms, char *line, size_t cap) {
    if (!list || !size || size > 65535u || !data || !line || cap < size * 8 + 512) return -1;
    while (*list && ((*list)->rid != data[0] || (*list)->source != source)) list = &(*list)->next;
    octans_packet_t *old = *list;
    if (old && old->size == size && !memcmp(old->bytes, data, size)) {
        ++old->count;
        old->last = ms;
        *line = 0;
        return 0;
    }
    octans_textbuf_t tb;
    octans_tb_init(&tb, line, cap, NULL);
    if (old && old->count)
        octans_tb_printf(&tb, "prev_repeat=%u first=%llums last=%llums ", old->count, old->first, old->last);
    octans_tb_printf(&tb, "rid=%02X len=%zu data=", data[0], size);
    static const char digits[] = "0123456789ABCDEF";
    for (size_t i = 0; i < size; ++i) {
        line[tb.len++] = digits[data[i] >> 4];
        line[tb.len++] = digits[data[i] & 15];
    }
    line[tb.len] = 0;
    if (old) {
        octans_tb_printf(&tb, " prev_len=%zu delta_0based=", old->size);
        for (size_t i = 0; i < size; ++i)
            if (i >= old->size || data[i] != old->bytes[i]) octans_tb_printf(&tb, "%zX,", i);
    }
    int change = old != NULL;
    if (!old || old->size != size) {
        octans_packet_t *p = HeapAlloc(GetProcessHeap(), 0, sizeof(*p) + size);
        if (!p) return -1;
        p->next = old ? old->next : NULL;
        if (old) HeapFree(GetProcessHeap(), 0, old);
        *list = p;
        old = p;
    }
    old->rid = data[0];
    old->source = (unsigned char)source;
    old->first = old->last = ms;
    old->count = 0;
    old->size = size;
    memcpy(old->bytes, data, size);
    return change ? 2 : 1;
}

static const char *const sources[] = {"stream", "feature", "input"};
static void record(channel_t *ch, int src, const unsigned char *data, size_t n) {
    capture_t *c = ch->owner;
    AcquireSRWLockExclusive(&c->lock);
    int rc = octans_capture_packet(&ch->packets, src, data, n, elapsed(c), c->hex, LINE_ROOM);
    if (!src) ++ch->input_count;
    InterlockedIncrement(&c->job->frames);
    if (rc == 2) InterlockedIncrement(&c->job->changes);
    if (rc < 0) {
        InterlockedIncrement(&c->job->errors);
        write_line(c, "hid=%u packet_history_failed", ch->index);
    }
    if (rc || src) write_line(c, "hid=%u %s %s", ch->index, sources[src], rc ? c->hex : "same");
    ReleaseSRWLockExclusive(&c->lock);
}

/* An independent overlapped read remains pending during control requests, user
 * actions and re-enumeration. Never leave an OVERLAPPED on a departing stack. */
static DWORD WINAPI listen_proc(void *arg) {
    channel_t *ch = arg;
    capture_t *c = ch->owner;
    octans_hid_dev_t *d = &ch->dev;
    BYTE *buf = HeapAlloc(GetProcessHeap(), 0, d->input_len);
    DWORD error = buf ? 0 : ERROR_OUTOFMEMORY;
    HANDLE waits[] = {c->stop, d->h_event};
    while (buf && !stopping(c) && WaitForSingleObject(c->stop, 0) != WAIT_OBJECT_0) {
        OVERLAPPED io = {0};
        io.hEvent = d->h_event;
        ResetEvent(io.hEvent);
        DWORD n = 0;
        if (!ReadFile(d->h_read, buf, d->input_len, &n, &io)) {
            error = GetLastError();
            if (error != ERROR_IO_PENDING) break;
            error = 0;
            DWORD wr = WaitForMultipleObjects(2, waits, FALSE, INFINITE);
            if (wr != WAIT_OBJECT_0 + 1) CancelIoEx(d->h_read, &io);
            if (!GetOverlappedResult(d->h_read, &io, &n, TRUE)) {
                if (wr != WAIT_OBJECT_0) error = GetLastError();
                break;
            }
        }
        if (!n) { error = ERROR_NO_DATA; break; }
        if (!c->job->broad || ch->safe_input[buf[0]]) record(ch, 0, buf, n);
    }
    if (buf) HeapFree(GetProcessHeap(), 0, buf);
    if (error) {
        AcquireSRWLockExclusive(&c->lock);
        write_line(c, "hid=%u stream_stopped win32=%lu", ch->index, error);
        InterlockedIncrement(&c->job->errors);
        ReleaseSRWLockExclusive(&c->lock);
    }
    InterlockedExchange(&ch->ended, 1);
    return 0;
}

static int telemetry_input(const octans_hid_info_t *i) {
    return !i->is_system_exclusive && (i->usage_page >= 0xff00 || i->usage_page == 10 ||
           i->usage_page == 6 || i->usage_page == 0xa0ff || i->usage_page == 0x84 ||
           i->usage_page == 0x85 || (i->usage_page == 1 && (i->usage == 4 || i->usage == 5)));
}

/* Broad capture has no confirmed owner. A vendor collection may also declare
 * keyboard, pointer or media controls. Exclude the entire mixed report ID. */
int octans_capture_data_page(unsigned page) {
    return page>=0xff00 || page==0xa0ff || page==10 || page==6 || page==0x84 || page==0x85;
}

static int allowed_ids(BYTE ids[256], const HIDP_VALUE_CAPS *vc, unsigned nv,
                       const HIDP_BUTTON_CAPS *bc, unsigned nb) {
    BYTE blocked[256] = {0};
    for (unsigned i=0; i<nv; ++i) {
        ids[vc[i].ReportID] = 1;
        blocked[vc[i].ReportID] |= !octans_capture_data_page(vc[i].UsagePage);
    }
    for (unsigned i=0; i<nb; ++i) {
        ids[bc[i].ReportID] = 1;
        blocked[bc[i].ReportID] |= !octans_capture_data_page(bc[i].UsagePage);
    }
    int any = 0;
    for (unsigned i=0; i<256; ++i) {
        if (blocked[i]) ids[i]=0;
        any |= ids[i];
    }
    return any;
}

static int input_filter(channel_t *ch) {
    PHIDP_PREPARSED_DATA pp = ch->dev.preparsed;
    HIDP_CAPS caps;
    memset(ch->safe_input,0,sizeof(ch->safe_input));
    if (!pp || HidP_GetCaps(pp,&caps)!=HIDP_STATUS_SUCCESS) return 0;
    USHORT nv = caps.NumberInputValueCaps, nb = caps.NumberInputButtonCaps;
    HIDP_VALUE_CAPS *vc = nv ? HeapAlloc(GetProcessHeap(),0,nv*sizeof(*vc)) : NULL;
    HIDP_BUTTON_CAPS *bc = nb ? HeapAlloc(GetProcessHeap(),0,nb*sizeof(*bc)) : NULL;
    int ok = (!nv || (vc && HidP_GetValueCaps(HidP_Input,vc,&nv,pp)==HIDP_STATUS_SUCCESS)) &&
             (!nb || (bc && HidP_GetButtonCaps(HidP_Input,bc,&nb,pp)==HIDP_STATUS_SUCCESS));
    int watch = ok && allowed_ids(ch->safe_input,vc,nv,bc,nb);
    if (vc) HeapFree(GetProcessHeap(),0,vc);
    if (bc) HeapFree(GetProcessHeap(),0,bc);
    return watch;
}
static void close_channel(channel_t *ch) {
    if (ch->reader) {
        WaitForSingleObject(ch->reader, INFINITE);
        CloseHandle(ch->reader);
        ch->reader = NULL;
    }
    if (ch->open) octans_hid_close(&ch->dev);
    ch->open = 0;
}

static void attach(capture_t *c, const octans_hid_info_t *i, octans_hid_topology_t *topo, int candidate) {
    unsigned j = 0;
    while (j < c->channels_n && _wcsicmp(i->path, c->channels[j].info.path)) ++j;
    if (j >= OCTANS_MAX_HID_IFACES) {
        InterlockedExchange(&c->job->limited,1);
        return;
    }
    channel_t *ch = &c->channels[j];
    if (candidate>=0) {
        AcquireSRWLockExclusive(&c->lock);
        write_line(c,"[group] generation=%u candidate=%d hid=%u",c->generation,candidate,j);
        ReleaseSRWLockExclusive(&c->lock);
    }
    int returning = ch->seen && ch->seen+1!=c->generation;
    ch->seen = c->generation;
    if (returning) {
        ch->stalled = 0;
        AcquireSRWLockExclusive(&c->lock);
        write_line(c,"[arrival] hid=%u generation=%u",j,c->generation);
        ReleaseSRWLockExclusive(&c->lock);
    }
    if (ch->open && ch->reader && !read_flag(&ch->ended)) return;
    int reopen = ch->open && !ch->reader && !returning;
    close_channel(ch);
    ch->owner = c;
    ch->index = j;
    ch->info = *i;
    ch->ended = 0;
    int watch = telemetry_input(i) && i->input_len;
    ch->open = !octans_hid_open(i->path, 0, watch, &ch->dev);
    if (watch && c->job->broad && !input_filter(ch)) watch = 0;
    if (reopen && ch->open && !watch) return;
    char product[256], manufacturer[256];
    octans_wide_to_utf8(i->product, product, sizeof(product));
    octans_wide_to_utf8(i->manufacturer, manufacturer, sizeof(manufacturer));
    AcquireSRWLockExclusive(&c->lock);
    if (j == c->channels_n) ++c->channels_n;
    write_line(c, "[hid=%u] VID=%04X PID=%04X rev=%04X MI=%d UP=%04X:%04X IN=%u OUT=%u FEAT=%u "
               "bus=%s parent=%04X:%04X rev=%04X bt=%d exclusive=%d enum_err=%d mfr=\"%s\" product=\"%s\"",
               j, i->vid, i->pid, i->version, i->interface_num, i->usage_page, i->usage, i->input_len,
               i->output_len, i->feature_len, topo->bus, topo->parent_vid, topo->parent_pid, topo->parent_rev,
               i->is_bluetooth, i->is_system_exclusive, i->open_error, manufacturer, product);
    unsigned matches = 0;
    for (size_t k = 0; k < g_protocols_count; ++k) {
        const proto_entry_t *p = g_protocols + k;
        if (!octans_proto_matches_iface(p, i)) continue;
        ++matches;
        write_line(c, "candidate=%s family=%u variant=%u transport=%u", p->name, p->family, p->variant, p->conn);
    }
    write_line(c, "candidates=%u metadata_open=%u err=%d stream=%s", matches, ch->open, ch->dev.last_error,
               watch ? (ch->dev.can_read ? "available" : "denied") : "not_telemetry");
    if (!ch->open || (watch && !ch->dev.can_read)) InterlockedIncrement(&c->job->errors);
    if (ch->open && !ch->dev.preparsed) {
        write_line(c, "hid=%u descriptor_unavailable", j);
        InterlockedIncrement(&c->job->errors);
    } else if (ch->open && !read_flag(&c->job->limited)) {
        /* Descriptor size is driver-dependent. Keep the coverage footer intact. */
        c->text.cap -= 1024;
        octans_hid_dump_caps_tb(&ch->dev, &c->text);
        c->text.cap += 1024;
        if (c->text.truncated) {
            while (c->text.len && c->text.buf[c->text.len-1]!='\n') --c->text.len;
            c->text.buf[c->text.len]=0;
            InterlockedExchange(&c->job->limited, 1);
        }
        if (c->text.cap - c->text.len < LINE_ROOM + 1024u) InterlockedExchange(&c->job->limited, 1);
    }
    if (watch && ch->dev.can_read) {
        ch->reader = CreateThread(NULL, 0, listen_proc, ch, 0, NULL);
        if (!ch->reader) {
            write_line(c, "hid=%u stream_create_failed=%lu", j, GetLastError());
            InterlockedIncrement(&c->job->errors);
        }
    }
    ReleaseSRWLockExclusive(&c->lock);
}

static size_t inventory(capture_t *c) {
    size_t n = octans_hid_enumerate(c->hid, OCTANS_MAX_HID_IFACES);
    for (size_t j = 0; j < n; ++j) {
        memset(&c->topo[j], 0, sizeof(c->topo[j]));
        octans_hid_query_topology(c->hid[j].path, &c->topo[j]);
    }
    return n;
}

static int same(const octans_target_t *t, const octans_hid_info_t *i, unsigned container) {
    return t->type == TARGET_HID && t->container == container && t->vid == i->vid &&
           t->pid == i->pid && !strcmp(t->group, i->group_key);
}

#define BIT(k) (1u << (k))
enum { BRAND_HINT = 1, MODEL_HINT = 2, MODEL_REQUIRED = 4 };
_Static_assert(OCTANS_CHOICES >= OCTANS_MAX_HID_IFACES + OCTANS_MAX_BT_DEVICES + 1, "capture inventory capacity");

static void hints(octans_target_t *t, const octans_diag_request_t *req, const wchar_t *mfr, const wchar_t *name) {
    if (octans_diag_hint_matches(mfr, name, req->brand_hint, NULL)) t->hints |= BRAND_HINT;
    /* The broad report highlighter also matches individual words like "Pro". */
    if (*req->model_hint) {
        t->hints |= MODEL_REQUIRED;
        if (octans_diag_hint_matches(L"", name, req->model_hint, NULL)) t->hints |= MODEL_HINT;
    }
}

int octans_capture_groups(octans_target_t *out, const octans_hid_info_t *hid,
                          const octans_hid_topology_t *topo, size_t n, const octans_diag_request_t *req) {
    int count = 0;
    for (size_t j = 0; j < n; ++j) {
        const octans_hid_info_t *i = hid + j;
        unsigned id = topo[j].container_hash;
        int k = 0;
        while (k < count && !same(&out[k], i, id)) ++k;
        octans_target_t *t = &out[k];
        if (k == count) {
            ++count;
            memset(t, 0, sizeof(*t));
            t->container = id;
            t->vid = i->vid;
            t->pid = i->pid;
            strcpy(t->group, i->group_key);
            t->live = 1;
        }
        ++t->count;
        if (!t->name[0]) wcscpy(t->name, i->product);
        hints(t, req, i->manufacturer, i->product);
        if (i->is_bluetooth) t->conns |= BIT(OCTANS_CONN_BLUETOOTH);
        if (i->usage_page == 1 && i->usage == 2) t->alternate |= BIT(OCTANS_DEV_MOUSE);
        if (i->usage_page == 1 && i->usage == 6) t->alternate |= BIT(OCTANS_DEV_KEYBOARD);
        if ((i->usage_page == 1 && (i->usage == 4 || i->usage == 5)) || wcsstr(i->path, L"ig_"))
            t->kinds |= BIT(OCTANS_DEV_GAMEPAD);
        /* Wildcards are probe candidates, never proof of a specific model or connection. */
        for (size_t p = 0; p < g_protocols_count; ++p) {
            const proto_entry_t *e = g_protocols + p;
            if (octans_dec16(e->pid, 2u) == 0xffff || !octans_proto_matches_iface(e, i)) continue;
            if (e->kind) t->kinds |= BIT(e->kind);
            if (e->conn && !i->is_bluetooth) t->conns |= BIT(e->conn);
        }
    }
    for (int k = 0; k < count; ++k) {
        octans_target_t *t = out+k;
        if (!t->kinds) {
            size_t j = 0;
            while (j < n && !same(t, hid+j, topo[j].container_hash)) ++j;
            int kind = octans_infer_kind_from_group(hid+j, hid, n);
            if (!kind) kind = octans_bt_infer_kind(t->name, 0, 0, 0);
            t->kinds = BIT(kind);
        } else t->alternate = 0;
        if (!t->conns) {
            if (wcsstr(t->name, L"2.4")) t->conns = BIT(OCTANS_CONN_DONGLE_24G);
            else if (octans_diag_hint_matches(L"", t->name, L"wired", NULL)) t->conns = BIT(OCTANS_CONN_WIRED);
        }
    }
    return count;
}

static int appeared(const octans_target_t *t, const octans_target_t *previous, int n) {
    for (int j = 0; j < n; ++j) {
        const octans_target_t *p = previous+j;
        if (t->type == p->type && t->container == p->container && t->vid == p->vid &&
            t->pid == p->pid && !strcmp(t->group, p->group)) return t->live > p->live;
    }
    return 1;
}

/* A disappearing target must not silently switch the selection to the remaining mouse.
 * On retry, require a new group or a Bluetooth reconnection. */
int octans_capture_match(const octans_target_t *choices, int n, int category, int conn,
                         const octans_target_t *previous, int previous_n, const octans_target_t *wireless) {
    unsigned kinds = BIT(category);
    if (category == OCTANS_DEV_HEADSET || category == OCTANS_DEV_EARBUDS)
        kinds = BIT(OCTANS_DEV_HEADSET) | BIT(OCTANS_DEV_EARBUDS);
    int winner = -2, uncertain = 0;
    unsigned best = 0;
    for (int i = 0; i < n; ++i) {
        const octans_target_t *t = choices+i;
        int bt = !!(t->conns & BIT(OCTANS_CONN_BLUETOOTH));
        if (t->type == TARGET_HID && !bt && ((!t->vid && !t->pid) || !_wcsicmp(t->name, L"HID VHF Driver"))) continue;
        if (conn && (bt != (conn == OCTANS_CONN_BLUETOOTH) || (t->conns && !(t->conns & BIT(conn))))) continue;
        if (previous && !appeared(t, previous, previous_n)) continue;
        if (t->type == TARGET_BT && !t->live) continue;
        if (wireless) {
            if (!(t->kinds & kinds) || t->type != TARGET_HID || !t->vid) continue;
            if ((wireless->vid != t->vid || !t->conns) && !(t->hints & MODEL_HINT) &&
                (!t->name[0] || _wcsicmp(t->name, wireless->name))) continue;
        }
        if (!(t->kinds & kinds) && category != OCTANS_DEV_OTHER) {
            if (t->kinds != BIT(OCTANS_DEV_OTHER) && !(t->alternate & kinds)) continue;
            if (!previous && !(t->hints & MODEL_HINT)) {
                uncertain = 1;
                continue;
            }
        }
        if (!previous && ((t->hints & MODEL_REQUIRED) || t->live < 0) && !(t->hints & MODEL_HINT)) {
            uncertain = 1;
            continue;
        }
        if (!previous && category == OCTANS_DEV_OTHER && !(t->kinds & kinds) && !(t->hints & MODEL_HINT)) continue;
        unsigned rank = previous ? 1 : 1 + t->hints;
        if (rank > best) { winner = i; best = rank; }
        else if (rank == best) winner = -1;
    }
    if (winner != -2) return winner;
    return uncertain ? -1 : -2;
}

static void trace_match(capture_t *c, int retry, int old_count, size_t hid, size_t bt) {
    octans_capture_t *job = c->job;
    /* The controller scratch buffer is unused until the recording begins. */
    octans_textbuf_t *log = &c->attempts;
    if (!retry) {
        octans_tb_init(log,c->pad_text,sizeof(c->pad_text),NULL);
        c->scans = 0;
    }
    if (log->truncated) return;
    octans_tb_printf(log,"[match] scan=%u elapsed=%llums cause=%s HID=%zu BT=%zu result=%s\r\n",
        ++c->scans,GetTickCount64()-c->first_scan,!retry ? "initial" : job->event_only ? "hotplug" : "retry",
        hid,bt,job->selected>=0 ? "unique" : job->selected==-1 ? "ambiguous_or_unverified" : "no_compatible_device");
    for (int pass=0; pass<=(retry ? 1 : 0); ++pass) {
        for (int i=0; i<(pass ? old_count : job->count); ++i) {
            const octans_target_t *t = pass ? c->other+i : job->choices+i;
            if (retry && !appeared(t,pass ? job->choices : c->other,pass ? job->count : old_count)) continue;
            if (log->cap-log->len<1024) { log->truncated=1; return; }
            char name[512];
            octans_wide_to_utf8(t->name,name,sizeof(name));
            octans_tb_printf(log,"  %s[%d] %04X:%04X name=\"%s\" interfaces=%d kinds=%X alternate=%X "
                "links=%X brand_hit=%d model_hit=%d live=%d\r\n",
                !retry ? "initial" : pass ? "removed_or_offline" : "arrived_or_online",i,t->vid,t->pid,
                name,t->count,t->kinds,t->alternate,t->conns,!!(t->hints&BRAND_HINT),!!(t->hints&MODEL_HINT),t->live);
            if (pass || t->type!=TARGET_HID) continue;
            for (size_t k=0; k<hid; ++k) {
                const octans_hid_info_t *h=c->hid+k;
                if (!same(t,h,c->topo[k].container_hash)) continue;
                octans_tb_printf(log,"    MI=%d UP=%04X:%04X IN=%u OUT=%u FEAT=%u enum_err=%d\r\n",
                    h->interface_num,h->usage_page,h->usage,h->input_len,h->output_len,h->feature_len,h->open_error);
            }
        }
    }
}

static void list(capture_t *c) {
    octans_capture_t *job = c->job;
    int retry = job->selected == -1 || job->selected == -2;
    int old_count = job->count;
    if (retry) memcpy(c->other, job->choices, old_count * sizeof(*c->other));
    else c->first_scan=GetTickCount64();
    size_t n = inventory(c);
    job->count = octans_capture_groups(job->choices, c->hid, c->topo, n, &job->req);
    size_t m = octans_bt_diagnose(c->bt, OCTANS_MAX_BT_DEVICES, c->evidence, NULL);
    for (size_t j = 0; j < m; ++j) {
        octans_bt_battery_t *b = c->bt + j;
        if (!b->mac[0]) continue;
        unsigned container = c->evidence[j].container;
        int match = -1, hits = 0;
        if (container) {
            for (size_t a = 0; a < m; ++a) if (container == c->evidence[a].container) ++hits;
            for (int a = 0; a < job->count; ++a) {
                if (job->choices[a].container == container && job->choices[a].type == TARGET_HID) {
                    match = a;
                    ++hits;
                }
            }
        }
        octans_target_t *t;
        if (hits == 2 && match >= 0) {
            t = job->choices+match;
            snprintf(t->bt_group, sizeof(t->bt_group), "bt:%s", b->mac);
        } else {
            t = &job->choices[job->count++];
            memset(t, 0, sizeof(*t));
            t->type = TARGET_BT;
            snprintf(t->group, sizeof(t->group), "bt:%s", b->mac);
            strcpy(t->bt_group, t->group);
            t->live = c->evidence[j].pnp;
        }
        t->conns = BIT(OCTANS_CONN_BLUETOOTH);
        if (!t->kinds || t->kinds == BIT(OCTANS_DEV_OTHER))
            t->kinds = BIT(octans_bt_infer_kind(b->name, b->class_of_device, b->is_handsfree, b->has_audio_service));
        if (*b->name) wcscpy(t->name, b->name);
        hints(t, &job->req, L"", b->name);
    }
    job->selected = octans_capture_match(job->choices, job->count, job->category, job->req.conn_hint,
                                         retry ? c->other : NULL, old_count, NULL);
    job->arrived=0;
    job->removed=0;
    if (retry && job->event_only && job->selected<0) {
        for (int i=0; i<job->count; ++i) {
            const octans_target_t *t=job->choices+i;
            if (t->live<=0 || (t->type==TARGET_HID && !t->vid && !t->pid)) continue;
            if (job->req.conn_hint && (job->req.conn_hint==OCTANS_CONN_BLUETOOTH) !=
                    !!(t->conns & BIT(OCTANS_CONN_BLUETOOTH))) continue;
            if (appeared(t,c->other,old_count)) { job->arrived=1; break; }
        }
        if (!job->arrived) {
            for (int i=0; i<old_count; ++i) {
                const octans_target_t *t=c->other+i;
                if (t->live<=0 || (t->type==TARGET_HID && !t->vid && !t->pid)) continue;
                if (job->req.conn_hint && (job->req.conn_hint==OCTANS_CONN_BLUETOOTH) !=
                        !!(t->conns & BIT(OCTANS_CONN_BLUETOOTH))) continue;
                if (appeared(t,job->choices,job->count)) { job->removed=1; break; }
            }
        }
    }
    trace_match(c,retry,old_count,n,m);
}

static void select_target(capture_t *c, const octans_target_t *t);

static void scan(capture_t *c) {
    octans_capture_t *job = c->job;
    if (c->targets_n == 1 && c->targets->type != TARGET_HID && !c->linking) return;
    size_t n = inventory(c);
    int count = 0;
    if (job->broad) {
        count = octans_capture_groups(c->other,c->hid,c->topo,n,&job->req);
        AcquireSRWLockExclusive(&c->lock);
        write_line(c,"[inventory] generation=%u interfaces=%zu groups=%d",c->generation+1,n,count);
        for (int i=0; i<count; ++i) {
            const octans_target_t *t = c->other+i;
            write_line(c,"[candidate %d] id=%04X:%04X interfaces=%d kinds=%X alternate=%X links=%X hints=%X "
                       "new_since_match=%d",i,t->vid,t->pid,t->count,t->kinds,t->alternate,t->conns,t->hints,
                       appeared(t,job->choices,job->count));
        }
        ReleaseSRWLockExclusive(&c->lock);
    } else if (c->linking && c->targets_n == 1) {
        count = octans_capture_groups(c->other, c->hid, c->topo, n, &job->req);
        int index = octans_capture_match(c->other, count, job->category, OCTANS_CONN_WIRED,
                                         job->choices, job->count, c->targets);
        if (index >= 0) select_target(c, c->other+index);
        else if (index == -1) c->linking = 0;
    }
    if (c->targets_n == 1 && c->targets->type != TARGET_HID) return;
    unsigned found = 0;
    ++c->generation;
    AcquireSRWLockExclusive(&c->lock);
    for (int k = 0; k < c->targets_n; ++k) {
        octans_target_t *t = &c->targets[k];
        c->ambiguous[k] = 0;
        for (size_t j = 0; j < n; ++j) {
            if (t->type == TARGET_HID && !strcmp(t->group, c->hid[j].group_key) &&
                !same(t, c->hid+j, c->topo[j].container_hash)) {
                c->ambiguous[k] = 1;
                write_line(c, "[monitor] target=%d ambiguous_group=1 observation_disabled", k);
                break;
            }
        }
    }
    ReleaseSRWLockExclusive(&c->lock);
    for (size_t j = 0; j < n && !stopping(c); ++j) {
        if (job->broad) {
            int k=0;
            while (k<count && !same(c->other+k,c->hid+j,c->topo[j].container_hash)) ++k;
            attach(c,c->hid+j,c->topo+j,k);
            ++found;
            continue;
        }
        for (int k = 0; k < c->targets_n; ++k) {
            if (!same(c->targets+k, c->hid+j, c->topo[j].container_hash)) continue;
            attach(c, c->hid+j, c->topo+j,-1);
            ++found;
            break;
        }
    }
    AcquireSRWLockExclusive(&c->lock);
    for (unsigned j=0; j<c->channels_n; ++j)
        if (c->channels[j].seen+1==c->generation) write_line(c,"[removal] hid=%u generation=%u",j,c->generation);
    write_line(c, "[presence] %s=%u inventory_at_limit=%d",job->broad ? "system_interfaces" : "target_interfaces",
               found, n == OCTANS_MAX_HID_IFACES);
    ReleaseSRWLockExclusive(&c->lock);
}

static void bluetooth(capture_t *c) {
    const char *key = c->job->broad ? NULL : c->targets->bt_group + 3;
    size_t n = octans_bt_diagnose(c->bt, OCTANS_MAX_BT_DEVICES, c->evidence, key);
    AcquireSRWLockExclusive(&c->lock);
    if (!key) write_line(c,"[bt inventory] devices=%zu at_limit=%d",n,n==OCTANS_MAX_BT_DEVICES);
    int hit = 0;
    ULONGLONG until = GetTickCount64()+5000;
    size_t first = c->next_peer;
    int deferred = 0;
    for (size_t pos=0; pos<n; ++pos) {
        size_t i = (first+pos)%n;
        octans_bt_battery_t *b = c->bt + i;
        if (key && strcmp(key, b->mac)) continue;
        octans_bt_evidence_t *e = c->evidence + i;
        if (!key) {
            char name[256];
            octans_wide_to_utf8(b->name,name,sizeof(name));
            int kind = octans_bt_infer_kind(b->name,b->class_of_device,b->is_handsfree,b->has_audio_service);
            write_line(c,"[bt candidate %zu] name=\"%s\" kind=%d",i,name,kind);
            int category = c->job->category;
            int headset = (kind==OCTANS_DEV_HEADSET || kind==OCTANS_DEV_EARBUDS) &&
                          (category==OCTANS_DEV_HEADSET || category==OCTANS_DEV_EARBUDS);
            if (e->pnp!=0 && !stopping(c) && (kind==category || headset || kind==OCTANS_DEV_OTHER ||
                category==OCTANS_DEV_OTHER || octans_diag_hint_matches(L"",b->name,
                    c->job->req.brand_hint,c->job->req.model_hint))) {
                if (GetTickCount64()<until) {
                    ReleaseSRWLockExclusive(&c->lock);
                    octans_bt_verify_candidate(b,e);
                    AcquireSRWLockExclusive(&c->lock);
                } else {
                    if (!deferred++) c->next_peer=(unsigned)i;
                    write_line(c,"[bt candidate %zu] verification_deferred=1",i);
                }
            } else write_line(c,"[bt candidate %zu] verification=pnp_only",i);
        }
        write_line(c, "[bt] property=%d raw=%d winrt=%d classic=%d pnp=%d accepted=%d ble=%d "
                      "handsfree=%d audio=%d class=%06X", b->has_property, e->raw, e->winrt, e->classic,
                      e->pnp, b->is_connected, b->is_ble, b->is_handsfree, b->has_audio_service, b->class_of_device);
        ++hit;
    }
    if (!hit && key) write_line(c, "[bt] target_missing");
    if (hit>c->bt_count) c->bt_count = hit;
    ReleaseSRWLockExclusive(&c->lock);
}

/* Do not invent IDs or send a vendor command. Include button-only reports and
 * preserve zero, unknown and out-of-range readings alongside the raw bytes. */
static void read_reports(channel_t *ch, HIDP_REPORT_TYPE type, unsigned length) {
    capture_t *c = ch->owner;
    octans_hid_dev_t *d = &ch->dev;
    if (!length || !d->preparsed) return;
    int feature = type == HidP_Feature;
    const char *name = feature ? "feature" : "input";
    if (!feature && !telemetry_input(&ch->info)) return;
    HIDP_CAPS desc;
    if (HidP_GetCaps(d->preparsed, &desc) != HIDP_STATUS_SUCCESS) return;
    USHORT nv = feature ? desc.NumberFeatureValueCaps : desc.NumberInputValueCaps;
    USHORT nb = feature ? desc.NumberFeatureButtonCaps : desc.NumberInputButtonCaps;
    HIDP_VALUE_CAPS *vc = HeapAlloc(GetProcessHeap(), 0, nv * sizeof(*vc));
    HIDP_BUTTON_CAPS *bc = HeapAlloc(GetProcessHeap(), 0, nb * sizeof(*bc));
    BYTE *buf = HeapAlloc(GetProcessHeap(), 0, length);
    BYTE ids[256] = {0};
    int fail = !buf;
    if (nv && (!vc || HidP_GetValueCaps(type, vc, &nv, d->preparsed) != HIDP_STATUS_SUCCESS)) {
        fail = 1;
        nv = 0;
    }
    if (nb && (!bc || HidP_GetButtonCaps(type, bc, &nb, d->preparsed) != HIDP_STATUS_SUCCESS)) {
        fail = 1;
        nb = 0;
    }
    int broad = c->job->broad;
    if (broad) {
        if (!fail) allowed_ids(ids,vc,nv,bc,nb);
        if (c->samples==1 || ch->seen==1) {
            AcquireSRWLockExclusive(&c->lock);
            BYTE seen[256] = {0};
            for (unsigned k=0; k<nv+nb; ++k) {
                unsigned id = k<nv ? vc[k].ReportID : bc[k-nv].ReportID;
                if (!ids[id] && !seen[id]++)
                    write_line(c,"hid=%u %s rid=%02X excluded=control_or_mixed",ch->index,name,id);
            }
            ReleaseSRWLockExclusive(&c->lock);
        }
    } else {
        for (unsigned i=0; i<nv; ++i) ids[vc[i].ReportID]=1;
        for (unsigned i=0; i<nb; ++i) ids[bc[i].ReportID]=1;
        if (!nv && !nb && !fail) ids[0]=1;
    }
    if (fail) {
        AcquireSRWLockExclusive(&c->lock);
        write_line(c, "hid=%u %s descriptor_or_memory_failed", ch->index, name);
        InterlockedIncrement(&c->job->errors);
        ReleaseSRWLockExclusive(&c->lock);
    }
    for (unsigned id = 0; buf && id < 256 && !stopping(c); ++id) {
        if (!ids[id]) continue;
        ULONGLONG start = GetTickCount64();
        if (broad && start>=c->controls_until) break;
        InterlockedExchange64(&c->job->io_start, (LONG64)(broad ? c->controls_until-5000 : start));
        int rc = feature ? octans_hid_get_feature(d, (BYTE)id, buf, length)
                         : octans_hid_get_input_report(d, (BYTE)id, buf, length);
        InterlockedExchange64(&c->job->io_start, 0);
        if (rc > 0 && (!broad || ids[buf[0]])) record(ch, feature ? 1 : 2, buf, (size_t)rc);
        AcquireSRWLockExclusive(&c->lock);
        if (rc <= 0) {
            write_line(c, "hid=%u %s rid=%02X len=%u win32=%d", ch->index, name, id, length, d->last_error);
            InterlockedIncrement(&c->job->errors);
        } else if (broad && !ids[buf[0]]) {
            write_line(c,"hid=%u %s unexpected_id=%02X excluded=1",ch->index,name,buf[0]);
        } else {
            write_line(c, "hid=%u %s requested=%02X returned=%02X buffer=%u", ch->index, name, id, buf[0], length);
            for (unsigned k = 0; k < nv; ++k) {
                const HIDP_VALUE_CAPS *v = vc+k;
                if (v->ReportID != id) continue;
                unsigned lo = v->IsRange ? v->Range.UsageMin : v->NotRange.Usage;
                unsigned hi = v->IsRange ? v->Range.UsageMax : v->NotRange.Usage;
                if (v->UsagePage != 6 && v->UsagePage != 13 && v->UsagePage != 0x84 && v->UsagePage != 0x85) continue;
                for (unsigned u = lo; u <= hi && u <= 255 && !stopping(c); ++u) {
                    ULONG value = 0;
                    NTSTATUS st = HidP_GetUsageValue(type, v->UsagePage, v->LinkCollection, (USHORT)u,
                                                     &value, d->preparsed, (PCHAR)buf, length);
                    write_line(c, "usage=%04X:%04X status=%08lX raw=%lu logical=%ld..%ld",
                               v->UsagePage, u, (ULONG)st, value, v->LogicalMin, v->LogicalMax);
                }
            }
        }
        if (rc<=0 && GetTickCount64()-start>=5000) {
            ch->stalled=1;
            write_line(c,"hid=%u controls_paused_after_timeout=1",ch->index);
        }
        ReleaseSRWLockExclusive(&c->lock);
        if (ch->stalled) break;
    }
    if (vc) HeapFree(GetProcessHeap(), 0, vc);
    if (bc) HeapFree(GetProcessHeap(), 0, bc);
    if (buf) HeapFree(GetProcessHeap(), 0, buf);
}

static void snapshot(capture_t *c) {
    ++c->samples;
    if (c->job->broad || c->targets->bt_group[0]) bluetooth(c);
    if (c->pads && !stopping(c)) {
        size_t len = octans_pad_diagnose(c->targets->vid, c->targets->pid, c->pad_text, sizeof(c->pad_text));
        int n = 0;
        const char *s = strstr(c->pad_text, "xinput present=");
        if (s && sscanf(s, "xinput present=%d", &n) == 1 && n > c->pad_count) c->pad_count = n;
        AcquireSRWLockExclusive(&c->lock);
        write_line(c, "[controllers] len=%zu\r\n%s", len, c->pad_text);
        if (strstr(c->pad_text, "[gamepad truncated]")) InterlockedExchange(&c->job->limited, 1);
        ReleaseSRWLockExclusive(&c->lock);
    }
    /* One shared control deadline, not a five-second wait for every interface. */
    c->controls_until = GetTickCount64()+5000;
    unsigned first = c->next_control;
    for (unsigned pos=0; pos<c->channels_n && !stopping(c); ++pos) {
        unsigned k=(first+pos)%c->channels_n;
        channel_t *ch = c->channels+k;
        if (!ch->open || ch->stalled || ch->seen != c->generation ||
            (!ch->dev.feature_len && !(telemetry_input(&ch->info) && ch->dev.input_len))) continue;
        ULONGLONG now = GetTickCount64();
        DWORD budget = !c->job->broad ? 5000 : now<c->controls_until ? (DWORD)(c->controls_until-now) : 0;
        DWORD wr = !budget ? WAIT_TIMEOUT : c->mutex ? octans_hid_wait(c->mutex, budget) : WAIT_FAILED;
        if (wr == WAIT_OBJECT_0 || wr == WAIT_ABANDONED) {
            read_reports(ch, HidP_Feature, ch->dev.feature_len);
            if (!ch->stalled) read_reports(ch, HidP_Input, ch->dev.input_len);
            ReleaseMutex(c->mutex);
            if (c->job->broad && GetTickCount64()>=c->controls_until) {
                c->next_control=k+1;
                AcquireSRWLockExclusive(&c->lock);
                write_line(c,"hid=%u control_deadline=1 deferred=1",k);
                ReleaseSRWLockExclusive(&c->lock);
                break;
            }
        } else {
            AcquireSRWLockExclusive(&c->lock);
            write_line(c, "hid=%u mutex_unavailable=%lu deferred=%d", k, wr,!!c->job->broad);
            InterlockedIncrement(&c->job->errors);
            ReleaseSRWLockExclusive(&c->lock);
            if (c->job->broad) { c->next_control=k; break; }
        }
    }
}

static void display(capture_t *c, int force) {
    octans_capture_t *job = c->job;
    char current[2048] = {0};
    octans_textbuf_t tb;
    octans_tb_init(&tb, current, sizeof(current), NULL);
    AcquireSRWLockShared(&job->view_lock);
    for (size_t i = 0; i < job->view_count; ++i) {
        const octans_device_view_t *v = &job->views[i];
        int match = job->broad || (c->pads && v->kind == OCTANS_DEV_GAMEPAD);
        for (int j = 0; j < c->targets_n; ++j) {
            octans_target_t *t = c->targets+j;
            if (t->type == TARGET_HID && v->vid == t->vid && v->pid == t->pid) match = 1;
            if (t->bt_group[0] && !strcmp(t->bt_group, v->id)) match = 1;
        }
        if (match) octans_tb_printf(&tb, " [%04X:%04X conn=%d pct=%d %s mv=%u estimate=%u updated=%llu]",
              v->vid, v->pid, v->conn, v->battery_percent, octans_diag_power_name(v->power_state),
              v->voltage_mv, v->is_estimated, (unsigned long long)v->updated_ms);
    }
    ReleaseSRWLockShared(&job->view_lock);
    if (!force && !strcmp(current, c->last_view)) return;
    strcpy(c->last_view, current);
    AcquireSRWLockExclusive(&c->lock);
    write_line(c, "[ui] displayed_candidates=%s", job->monitor ? (current[0] ? current : "none") : "monitor_not_running");
    ReleaseSRWLockExclusive(&c->lock);
}

static void finish(capture_t *c) {
    octans_capture_t *job = c->job;
    octans_observe(NULL, NULL);
    SetEvent(c->stop);
    for (unsigned i = 0; i < c->channels_n; ++i) close_channel(c->channels+i);
    for (unsigned i = 0; i < c->channels_n; ++i) {
        channel_t *ch = c->channels+i;
        write_line(c, "hid=%u stream_frames=%u", i, ch->input_count);
        for (octans_packet_t *p = ch->packets; p; p = p->next) {
            if (p->count) write_line(c, "hid=%u %s rid=%02X repeat=%u first=%llums last=%llums",
                                     i, sources[p->source], p->rid, p->count, p->first, p->last);
        }
        octans_capture_free_packets(&ch->packets);
    }
    if (octans_hid_paused() || c->text.truncated) InterlockedExchange(&job->limited, 1);
    octans_tb_printf(&c->text, "[coverage] snapshots=%u frames=%ld changed=%ld errors=%ld monitor_lines=%u "
                     "limit=%ld suspended=%d\r\n[end]\r\n", c->samples, job->frames, job->changes,
                     job->errors, c->polls, job->limited, octans_hid_paused());
    char header[HEAD_ROOM];
    int n = snprintf(header, sizeof(header),
        "#OCTANS-DIAG v2 ifaces=%u marked=%u ms=%llu trunc=%d%s\r\nHID=%u BT=%d XInput=%d\r\n",
        c->channels_n, job->broad ? 0u : c->channels_n, elapsed(c), !!(job->limited || c->text.truncated),
        job->broad ? " broad=1" : "",
        c->channels_n, c->bt_count, c->pad_count);
    memcpy(job->report, header, n);
    memmove(job->report+n, c->text.buf, c->text.len+1);
    job->length = n + c->text.len;
}

static void select_target(capture_t *c, const octans_target_t *t) {
    octans_capture_t *job = c->job;
    char label[768];
    octans_wide_to_utf8(t->name, label, sizeof(label));
    AcquireSRWLockExclusive(&c->lock);
    c->ambiguous[c->targets_n] = 1;
    c->targets[c->targets_n++] = *t;
    c->pads |= job->category == OCTANS_DEV_GAMEPAD || (t->kinds & BIT(OCTANS_DEV_GAMEPAD));
    write_line(c, "[target %d] %s %04X:%04X interfaces=%d kinds=%u conns=%u hints=%u",
               c->targets_n - 1, label, t->vid, t->pid, t->count, t->kinds, t->conns, t->hints);
    ReleaseSRWLockExclusive(&c->lock);
}

static int begin(capture_t *c) {
    octans_capture_t *job = c->job;
    job->report = HeapAlloc(GetProcessHeap(), 0, OCTANS_AGENT_REPORT_CAP);
    c->hex = HeapAlloc(GetProcessHeap(), 0, LINE_ROOM);
    if (!job->report || !c->hex) return 0;
    octans_tb_init(&c->text, job->report + HEAD_ROOM, OCTANS_AGENT_REPORT_CAP - HEAD_ROOM, NULL);
    char brand[192], model[256];
    octans_wide_to_utf8(job->req.brand_hint, brand, sizeof(brand));
    octans_wide_to_utf8(job->req.model_hint, model, sizeof(model));
    unsigned long major, minor, build;
    octans_diag_os_version(&major, &minor, &build);
    SYSTEMTIME utc;
    GetSystemTime(&utc);
    write_line(c, "Octans " OCTANS_VERSION_STR " Windows %lu.%lu.%lu UTC=%04u-%02u-%02uT%02u:%02u:%02uZ "
               "tick=%llu category=%d conn=%u brand=\"%s\" model=\"%s\"", major, minor, build,
               utc.wYear, utc.wMonth, utc.wDay, utc.wHour, utc.wMinute, utc.wSecond, job->started,
               job->category, job->req.conn_hint, brand, model);
    write_line(c, "read_only=1 stream=ReadFile control=HidD_descriptor_buffer_lengths "
               "delta=hex_offsets monitor=%s UI=visible_model_candidates",
               job->monitor ? "normal_polls_only" : "not_running");
    if (job->broad) {
        c->pads=1;
        write_line(c,"[scope] broad=1 target=unresolved trigger=%s attempts_truncated=%d "
                     "kinds_and_links=bitmasks controls=descriptor_only ordinary_input=excluded",
                     job->broad==DIAG_BROAD_RECONNECT ? "reconnect" : job->broad==DIAG_BROAD_TIMER ? "timer" :
                     job->broad==DIAG_BROAD_RETRY ? "retry" : "manual",
                     c->attempts.truncated);
        if (c->attempts.len) write_line(c,"%s",c->attempts.buf);
    } else select_target(c, job->choices + job->selected);
    octans_observe(observe, c);
    return 1;
}

DWORD WINAPI octans_capture_run(void *arg) {
    octans_capture_t *job = arg;
    capture_t *c = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*c));
    if (!c) goto done;
    c->job = job;
    c->stop = CreateEventW(NULL, TRUE, FALSE, NULL);
    c->mutex = CreateMutexW(NULL, FALSE, L"Local\\OctansHidPollMutex");
    if (!c->stop) goto cleanup;
    ULONGLONG due = 0;
    static const char *const stages[] = {"", "refresh", "baseline", "power_off", "power_on",
                                         "plugged", "unplugged", "finish", "link"};
    while (!stopping(c)) {
        LONG cmd = read_flag(&job->command);
        if (cmd == CAP_LIST && !c->text.buf) {
            list(c);
        } else if (cmd == CAP_MARK && c->text.buf) {
            AcquireSRWLockExclusive(&c->lock);
            write_line(c, "[reference] user_reported_pct=%d", job->reference);
            ReleaseSRWLockExclusive(&c->lock);
            display(c, 1);
        } else if (cmd >= CAP_BEGIN && cmd <= CAP_FINISH) {
            if (cmd == CAP_BEGIN && (c->text.buf || (!job->broad && (job->selected < 0 || job->selected >= job->count)) ||
                                     !begin(c))) break;
            if (!c->text.buf) break;
            if (cmd == CAP_CABLE && !job->broad && !job->skipped && job->req.conn_hint != OCTANS_CONN_WIRED &&
                c->targets->conns != BIT(OCTANS_CONN_WIRED))
                c->linking = 1;
            if (cmd == CAP_UNPLUG || cmd == CAP_FINISH) c->linking = 0;
            AcquireSRWLockExclusive(&c->lock);
            const char *stage = stages[cmd];
            if (!job->req.conn_hint && (cmd==CAP_CABLE || cmd==CAP_UNPLUG))
                stage = cmd==CAP_CABLE ? "connection_changed" : "connection_restored";
            write_line(c, "[stage] %s skipped=%d", stage, job->skipped);
            ReleaseSRWLockExclusive(&c->lock);
            display(c, 1);
            if (!job->skipped) {
                scan(c);
                snapshot(c);
                due = GetTickCount64() + 15000;
            }
            if (cmd == CAP_FINISH) break;
        } else if (c->text.buf) {
            display(c, 0);
            if (InterlockedExchange(&job->rescan, 0)) scan(c);
            if (GetTickCount64() >= due) {
                scan(c);
                snapshot(c);
                due = GetTickCount64() + 15000;
            }
        }
        if (cmd) InterlockedExchange(&job->command, 0);
        WaitForSingleObject(job->wake, c->text.buf ? 300 : INFINITE);
    }
    if (c->text.buf) finish(c);
cleanup:
    if (c->hex) HeapFree(GetProcessHeap(), 0, c->hex);
    if (c->stop) CloseHandle(c->stop);
    if (c->mutex) CloseHandle(c->mutex);
    HeapFree(GetProcessHeap(), 0, c);
done:
    octans_capture_release(job);
    return 0;
}
