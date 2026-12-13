#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "xinput.h"
#include "octans_textbuf.h"

#include <string.h>
#include <xinput.h>

#define COBJMACROS
#define WIDL_using_Windows_Gaming_Input
#define WIDL_using_Windows_Foundation_Collections
#define WIDL_using_Windows_Devices_Power
#define WIDL_using_Windows_System_Power

#include <roapi.h>
#include <winstring.h>
#include <windows.gaming.input.h>
#include <windows.devices.power.h>

#include "hid_dev.h"

int octans_pad_level(int status, int full, int remaining, int has_rate) {
    if (status < 1 || status > 3 || full <= 0 || remaining < 0 || remaining > full) return -1;
    /* Some Xbox-compatible dongles return 1000/1000 even with an empty battery. */
    if (remaining == 1000 && full == 1000 && !has_rate) return -1;
    return (int)(((int64_t)remaining * 100 + full / 2) / full);
}

static const IID bid = {0xdcecc681,0x3963,0x4da6,{0x95,0x5d,0x55,0x3f,0x3b,0x6f,0x61,0x61}};
static const IID gid = {0x1baf6522,0x5f64,0x42c5,{0x82,0x67,0xb9,0xfe,0x22,0x15,0xbf,0xbd}};
static const IID iid = {0xeb8d0792,0xe95a,0x4b19,{0xaf,0xc7,0x0a,0x59,0xf8,0xbf,0x75,0x9e}};
static const wchar_t klass[] = L"Windows.Gaming.Input.RawGameController";

static int pad_report(IRawGameController *g, octans_pad_report_t *out) {
    IGameControllerBatteryInfo *b = NULL;
    IBatteryReport *r = NULL;
    if (FAILED(g->lpVtbl->QueryInterface(g, &bid, (void **)&b)) || !b) return 0;
    HRESULT hr = b->lpVtbl->TryGetBatteryReport(b, &r);
    b->lpVtbl->Release(b);
    if (FAILED(hr) || !r) return 0;

    __FIReference_1_INT32 *f = NULL, *m = NULL, *rate = NULL;
    BatteryStatus status = 0;
    INT32 full = 0, remaining = -1, value = 0;
    int pct = -1;
    if (SUCCEEDED(r->lpVtbl->get_Status(r, &status)) &&
        SUCCEEDED(r->lpVtbl->get_FullChargeCapacityInMilliwattHours(r, &f)) && f &&
        SUCCEEDED(r->lpVtbl->get_RemainingCapacityInMilliwattHours(r, &m)) && m &&
        SUCCEEDED(f->lpVtbl->get_Value(f, &full)) && SUCCEEDED(m->lpVtbl->get_Value(m, &remaining))) {
        int measured = SUCCEEDED(r->lpVtbl->get_ChargeRateInMilliwatts(r, &rate)) && rate &&
                       SUCCEEDED(rate->lpVtbl->get_Value(rate, &value)) && value != 0;
        pct = octans_pad_level(status, full, remaining, measured);
    }
    if (rate) rate->lpVtbl->Release(rate);
    if (m) m->lpVtbl->Release(m);
    if (f) f->lpVtbl->Release(f);
    r->lpVtbl->Release(r);
    if (pct < 0) return 0;
    IGameController *controller = NULL;
    boolean wireless = 0;
    if (SUCCEEDED(g->lpVtbl->QueryInterface(g, &gid, (void **)&controller)) && controller) {
        controller->lpVtbl->get_IsWireless(controller, &wireless);
        controller->lpVtbl->Release(controller);
    }
    out->percent = pct;
    out->status = status;
    out->wireless = wireless;
    return 1;
}

/* Windows.Gaming.Input is optional. Read only a unique physical match, never pair by slot order. */
int octans_pad_report(uint16_t vid, uint16_t pid, octans_pad_report_t *out) {
    HMODULE lib = LoadLibraryW(L"combase.dll");
    if (!lib) return 0;
    HRESULT (WINAPI *init)(RO_INIT_TYPE) = (void *)GetProcAddress(lib, "RoInitialize");
    void (WINAPI *uninit)(void) = (void *)GetProcAddress(lib, "RoUninitialize");
    HRESULT (WINAPI *factory)(HSTRING, REFIID, void **) = (void *)GetProcAddress(lib, "RoGetActivationFactory");
    HRESULT (WINAPI *ref)(PCWSTR, UINT32, HSTRING_HEADER *, HSTRING *) =
        (void *)GetProcAddress(lib, "WindowsCreateStringReference");
    IRawGameControllerStatics *s = NULL;
    IRawGameController *g = NULL;
    HSTRING_HEADER header;
    HSTRING key = NULL;
    int ok = 0;
    if (!init || !uninit || !factory || !ref) goto done;
    HRESULT hr = init(RO_INIT_MULTITHREADED);
    if (FAILED(hr) && hr != RPC_E_CHANGED_MODE) goto done;
    if (SUCCEEDED(ref(klass, ARRAYSIZE(klass)-1, &header, &key)) &&
        SUCCEEDED(factory(key, &iid, (void **)&s)) && s) {
        for (int attempt = 0; attempt < 2; ++attempt) {
            IVectorView_RawGameController *v = NULL;
            UINT32 count = 0;
            if (FAILED(s->lpVtbl->get_RawGameControllers(s, &v)) || !v) break;
            HRESULT result = v->lpVtbl->get_Size(v, &count);
            if (SUCCEEDED(result) && count == 1) v->lpVtbl->GetAt(v, 0, &g);
            v->lpVtbl->Release(v);
            if (FAILED(result) || count || attempt || octans_hid_wait(NULL, 100) != WAIT_TIMEOUT) break;
        }
        if (g) {
            UINT16 vendor = 0, product = 0;
            if (SUCCEEDED(g->lpVtbl->get_HardwareVendorId(g, &vendor)) && vendor == vid &&
                SUCCEEDED(g->lpVtbl->get_HardwareProductId(g, &product)) && product == pid)
                ok = pad_report(g, out);
            g->lpVtbl->Release(g);
        }
        s->lpVtbl->Release(s);
    }
    if (SUCCEEDED(hr)) uninit();
done:
    FreeLibrary(lib);
    return ok;
}

#define OCTANS_XINPUT_BATTERY_DEVTYPE_GAMEPAD 0x00u

#define OCTANS_BATTERY_TYPE_DISCONNECTED 0x00u
#define OCTANS_BATTERY_TYPE_WIRED        0x01u
#define OCTANS_BATTERY_TYPE_ALKALINE     0x02u
#define OCTANS_BATTERY_TYPE_NIMH         0x03u

#define OCTANS_BATTERY_LEVEL_EMPTY  0x00u
#define OCTANS_BATTERY_LEVEL_LOW    0x01u
#define OCTANS_BATTERY_LEVEL_MEDIUM 0x02u
#define OCTANS_BATTERY_LEVEL_FULL   0x03u

typedef struct octans_xinput_batt_info {
    BYTE BatteryType;
    BYTE BatteryLevel;
} octans_xinput_batt_info_t;

typedef DWORD (WINAPI *pfn_XInputGetBatteryInformation)(
    DWORD dwUserIndex, BYTE devType, octans_xinput_batt_info_t *pBatteryInformation);

int octans_xinput_map_battery(uint8_t type, uint8_t level, int *out_pct, int *out_wired) {
    if (out_pct) *out_pct = -1;
    if (out_wired) *out_wired = 0;

    if (type == OCTANS_BATTERY_TYPE_DISCONNECTED) {
        return 0;
    }
    if (type == OCTANS_BATTERY_TYPE_WIRED) {
        if (out_wired) *out_wired = 1;
        return 0;
    }
    if (type != OCTANS_BATTERY_TYPE_ALKALINE && type != OCTANS_BATTERY_TYPE_NIMH) {
        return 0;
    }

    int pct;
    switch (level) {
    case OCTANS_BATTERY_LEVEL_EMPTY:  pct = 5; break;
    case OCTANS_BATTERY_LEVEL_LOW:    pct = 25; break;
    case OCTANS_BATTERY_LEVEL_MEDIUM: pct = 60; break;
    case OCTANS_BATTERY_LEVEL_FULL:   pct = 100; break;
    default:                          return 0;
    }
    if (out_pct) *out_pct = pct;
    return 1;
}

size_t octans_xinput_enumerate(octans_xinput_battery_t *out, size_t max_count) {
    return octans_xinput_enumerate_except(out, max_count, 0);
}

size_t octans_xinput_enumerate_except(octans_xinput_battery_t *out, size_t max_count, unsigned skip_slots) {
    if (!out || max_count == 0) return 0;

    HMODULE mod = LoadLibraryW(L"xinput1_4.dll");
    if (!mod) mod = LoadLibraryW(L"xinput9_1_0.dll");
    if (!mod) return 0;

    /* Cast through void* to avoid -Wcast-function-type under -Werror. */
    union {
        FARPROC raw;
        pfn_XInputGetBatteryInformation fn;
    } u;
    u.raw = GetProcAddress(mod, "XInputGetBatteryInformation");
    if (!u.fn) {
        FreeLibrary(mod);
        return 0;
    }

    size_t count = 0;
    for (DWORD slot = 0; slot < OCTANS_MAX_XINPUT_SLOTS && count < max_count; ++slot) {
        if (skip_slots & (1u << slot)) continue;
        octans_xinput_batt_info_t bi;
        memset(&bi, 0, sizeof(bi));
        if (u.fn(slot, OCTANS_XINPUT_BATTERY_DEVTYPE_GAMEPAD, &bi) != ERROR_SUCCESS) {
            continue;
        }
        int pct = -1;
        int wired = 0;
        if (!octans_xinput_map_battery(bi.BatteryType, bi.BatteryLevel, &pct, &wired)) {
            continue;
        }
        octans_xinput_battery_t item;
        memset(&item, 0, sizeof(item));
        item.slot = (uint8_t)slot;
        item.battery_type = bi.BatteryType;
        item.battery_percent = (int8_t)pct;
        item.is_wired = wired;
        out[count++] = item;
    }

    FreeLibrary(mod);
    return count;
}

/* XInput has no public slot -> HID mapping. Never infer one from slot order. */
static void diag_xinput(octans_textbuf_t *tb) {
    const wchar_t *dll = L"xinput1_4.dll";
    HMODULE lib = LoadLibraryExW(dll, NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!lib) {
        octans_tb_printf(tb, "xinput dll=%ls error=%lu\n", dll, GetLastError());
        dll = L"xinput9_1_0.dll";
        lib = LoadLibraryExW(dll, NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    }
    if (!lib) {
        octans_tb_printf(tb, "xinput dll=%ls error=%lu\n", dll, GetLastError());
        return;
    }
    DWORD (WINAPI *caps)(DWORD, DWORD, XINPUT_CAPABILITIES *) =
        (void *)GetProcAddress(lib, "XInputGetCapabilities");
    DWORD (WINAPI *battery)(DWORD, BYTE, XINPUT_BATTERY_INFORMATION *) =
        (void *)GetProcAddress(lib, "XInputGetBatteryInformation");
    octans_tb_printf(tb, "xinput dll=%ls caps_api=%d battery_api=%d slot_to_hid=unknown\n",
                     dll, !!caps, !!battery);
    unsigned present = 0;
    for (DWORD i = 0; i < OCTANS_MAX_XINPUT_SLOTS && !octans_hid_paused(); ++i) {
        XINPUT_CAPABILITIES c = {0};
        XINPUT_BATTERY_INFORMATION b = {0};
        DWORD cr = caps ? caps(i, 0, &c) : ERROR_PROC_NOT_FOUND;
        DWORD br = battery ? battery(i, BATTERY_DEVTYPE_GAMEPAD, &b) : ERROR_PROC_NOT_FOUND;
        octans_tb_printf(tb, "xinput slot=%lu caps_rc=%lu", i, cr);
        if (cr == ERROR_SUCCESS)
            octans_tb_printf(tb, " type=%02X subtype=%02X flags=%04X wireless=%d",
                             c.Type, c.SubType, c.Flags, !!(c.Flags & XINPUT_CAPS_WIRELESS));
        if (cr == ERROR_SUCCESS || (br == ERROR_SUCCESS && b.BatteryType != BATTERY_TYPE_DISCONNECTED))
            ++present;
        octans_tb_printf(tb, " battery_rc=%lu", br);
        if (br != ERROR_SUCCESS) {
            octans_tb_printf(tb, " result=%s\n", br == ERROR_DEVICE_NOT_CONNECTED ? "disconnected" :
                             !battery ? "api_unavailable" : "query_failed");
            continue;
        }
        int pct = -1, wired = 0;
        int valid = octans_xinput_map_battery(b.BatteryType, b.BatteryLevel, &pct, &wired);
        const char *result = valid ? "mapped" : wired ? "wired" :
            b.BatteryType == BATTERY_TYPE_DISCONNECTED ? "disconnected" :
            (b.BatteryType == BATTERY_TYPE_ALKALINE || b.BatteryType == BATTERY_TYPE_NIMH) ?
            "unknown_level" : "unknown_type";
        octans_tb_printf(tb, " battery_type=%02X level=%02X result=%s mapped_pct=%d\n",
                         b.BatteryType, b.BatteryLevel, result, pct);
    }
    octans_tb_printf(tb, "xinput present=%u ambiguous=%d\n", present, present > 1);
    FreeLibrary(lib);
}

typedef HRESULT (STDMETHODCALLTYPE *pad_field_fn)(IBatteryReport *, __FIReference_1_INT32 **);

/* A missing capacity must not hide a valid charge rate or vice versa. */
static int diag_field(octans_textbuf_t *tb, const char *name, IBatteryReport *r,
                      pad_field_fn get, INT32 *value) {
    __FIReference_1_INT32 *ref = NULL;
    HRESULT hr = get(r, &ref);
    octans_tb_printf(tb, " %s_hr=%08lX", name, (unsigned long)hr);
    int ok = SUCCEEDED(hr) && ref;
    if (ok) {
        hr = ref->lpVtbl->get_Value(ref, value);
        ok = SUCCEEDED(hr);
        octans_tb_printf(tb, " %s_value_hr=%08lX", name, (unsigned long)hr);
    }
    if (ref) ref->lpVtbl->Release(ref);
    if (ok) octans_tb_printf(tb, " %s=%d", name, (int)*value);
    else octans_tb_printf(tb, " %s=unavailable", name);
    return ok;
}

static void diag_controller(octans_textbuf_t *tb, IRawGameController *g) {
    IGameController *c = NULL;
    IGameControllerBatteryInfo *b = NULL;
    IBatteryReport *r = NULL;
    HRESULT hr = g->lpVtbl->QueryInterface(g, &gid, (void **)&c);
    octans_tb_printf(tb, " controller_hr=%08lX", (unsigned long)hr);
    boolean wireless = 0;
    if (SUCCEEDED(hr) && c) {
        hr = c->lpVtbl->get_IsWireless(c, &wireless);
        octans_tb_printf(tb, " wireless_hr=%08lX wireless=%d", (unsigned long)hr,
                         SUCCEEDED(hr) ? (int)wireless : -1);
    }
    if (c) c->lpVtbl->Release(c);
    hr = g->lpVtbl->QueryInterface(g, &bid, (void **)&b);
    octans_tb_printf(tb, " battery_hr=%08lX", (unsigned long)hr);
    if (SUCCEEDED(hr) && b) {
        hr = b->lpVtbl->TryGetBatteryReport(b, &r);
        octans_tb_printf(tb, " report_hr=%08lX", (unsigned long)hr);
    }
    if (b) b->lpVtbl->Release(b);
    if (FAILED(hr) || !r) {
        octans_tb_printf(tb, " result=%s\n", FAILED(hr) ? "query_failed" : "no_report");
        if (r) r->lpVtbl->Release(r);
        return;
    }
    BatteryStatus status = 0;
    INT32 design = 0, full = 0, remaining = -1, rate = 0;
    hr = r->lpVtbl->get_Status(r, &status);
    octans_tb_printf(tb, " status_hr=%08lX status=%d", (unsigned long)hr,
                     SUCCEEDED(hr) ? (int)status : -1);
    diag_field(tb, "design_mWh", r, r->lpVtbl->get_DesignCapacityInMilliwattHours, &design);
    int f = diag_field(tb, "full_mWh", r, r->lpVtbl->get_FullChargeCapacityInMilliwattHours, &full);
    int m = diag_field(tb, "remaining_mWh", r, r->lpVtbl->get_RemainingCapacityInMilliwattHours, &remaining);
    int measured = diag_field(tb, "rate_mW", r, r->lpVtbl->get_ChargeRateInMilliwatts, &rate) && rate;
    int pct = SUCCEEDED(hr) && f && m ? octans_pad_level(status, full, remaining, measured) : -1;
    const char *result = pct >= 0 ? "mapped" : FAILED(hr) ? "status_error" :
        status == 0 ? "not_present" : !f || !m ? "missing_capacity" :
        full == 1000 && remaining == 1000 && !measured ? "suspected_placeholder" : "invalid";
    octans_tb_printf(tb, " result=%s mapped_pct=%d\n", result, pct);
    r->lpVtbl->Release(r);
}

static void diag_wgi(octans_textbuf_t *tb, uint16_t vid, uint16_t pid) {
    HMODULE lib = LoadLibraryExW(L"combase.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!lib) {
        octans_tb_printf(tb, "wgi combase_error=%lu\n", GetLastError());
        return;
    }
    HRESULT (WINAPI *init)(RO_INIT_TYPE) = (void *)GetProcAddress(lib, "RoInitialize");
    void (WINAPI *uninit)(void) = (void *)GetProcAddress(lib, "RoUninitialize");
    HRESULT (WINAPI *factory)(HSTRING, REFIID, void **) = (void *)GetProcAddress(lib, "RoGetActivationFactory");
    HRESULT (WINAPI *ref)(PCWSTR, UINT32, HSTRING_HEADER *, HSTRING *) =
        (void *)GetProcAddress(lib, "WindowsCreateStringReference");
    if (!init || !uninit || !factory || !ref) {
        octans_tb_printf(tb, "wgi api_unavailable init=%d uninit=%d factory=%d string=%d\n",
                         !!init, !!uninit, !!factory, !!ref);
        FreeLibrary(lib);
        return;
    }
    HSTRING_HEADER header;
    HSTRING key = NULL;
    IRawGameControllerStatics *s = NULL;
    HRESULT init_hr = init(RO_INIT_MULTITHREADED);
    octans_tb_printf(tb, "wgi init_hr=%08lX", (unsigned long)init_hr);
    if (SUCCEEDED(init_hr) || init_hr == RPC_E_CHANGED_MODE) {
        HRESULT hr = ref(klass, ARRAYSIZE(klass)-1, &header, &key);
        octans_tb_printf(tb, " string_hr=%08lX", (unsigned long)hr);
        if (SUCCEEDED(hr)) {
            hr = factory(key, &iid, (void **)&s);
            octans_tb_printf(tb, " factory_hr=%08lX", (unsigned long)hr);
        }
        if (FAILED(hr) && s) {
            s->lpVtbl->Release(s);
            s = NULL;
        }
    }
    octans_tb_printf(tb, " available=%d\n", !!s);
    for (unsigned attempt = 0; s && attempt < 2 && !octans_hid_paused(); ++attempt) {
        IVectorView_RawGameController *v = NULL;
        UINT32 count = 0;
        HRESULT hr = s->lpVtbl->get_RawGameControllers(s, &v);
        octans_tb_printf(tb, "wgi attempt=%u list_hr=%08lX", attempt+1, (unsigned long)hr);
        if (FAILED(hr) || !v) {
            octans_tb_printf(tb, " list=unavailable\n");
            if (v) v->lpVtbl->Release(v);
            break;
        }
        hr = v->lpVtbl->get_Size(v, &count);
        octans_tb_printf(tb, " size_hr=%08lX count=%ld\n", (unsigned long)hr,
                         SUCCEEDED(hr) ? (long)count : -1L);
        unsigned matches = 0, unknown = 0;
        for (UINT32 i = 0; SUCCEEDED(hr) && i < count && !octans_hid_paused() && !tb->truncated; ++i) {
            IRawGameController *g = NULL;
            HRESULT item = v->lpVtbl->GetAt(v, i, &g);
            octans_tb_printf(tb, "wgi index=%u item_hr=%08lX", (unsigned)i, (unsigned long)item);
            if (FAILED(item) || !g) {
                ++unknown;
                octans_tb_printf(tb, " item=unavailable\n");
            } else {
                UINT16 vendor = 0, product = 0;
                HRESULT vh = g->lpVtbl->get_HardwareVendorId(g, &vendor);
                HRESULT ph = g->lpVtbl->get_HardwareProductId(g, &product);
                int known = SUCCEEDED(vh) && SUCCEEDED(ph);
                int match = known && (vid || pid) && vendor == vid && product == pid;
                matches += match;
                unknown += !known;
                octans_tb_printf(tb, " vid_hr=%08lX pid_hr=%08lX id=%04X:%04X association=%s",
                                 (unsigned long)vh, (unsigned long)ph, vendor, product,
                                 !known ? "unknown" : !(vid || pid) ? "system" :
                                 match ? "id_candidate" : "different_id");
                diag_controller(tb, g);
            }
            if (g) g->lpVtbl->Release(g);
        }
        v->lpVtbl->Release(v);
        if (FAILED(hr)) break;
        octans_tb_printf(tb, "wgi target=%04X:%04X candidates=%u unknown=%u ambiguous=%d\n",
                         vid, pid, matches, unknown, count > 1 || unknown);
        if (count || attempt || tb->truncated || octans_hid_wait(NULL, 100) != WAIT_TIMEOUT) break;
    }
    if (s) s->lpVtbl->Release(s);
    if (SUCCEEDED(init_hr)) uninit();
    FreeLibrary(lib);
}

size_t octans_pad_diagnose(uint16_t vid, uint16_t pid, char *buf, size_t cap) {
    if (!buf || !cap) return 0;
    octans_textbuf_t tb;
    octans_tb_init(&tb, buf, cap, NULL);
    if (!octans_hid_paused()) diag_xinput(&tb);
    if (!octans_hid_paused() && !tb.truncated) diag_wgi(&tb, vid, pid);
    if (octans_hid_paused()) octans_tb_printf(&tb, "gamepad paused\n");
    if (tb.truncated) {
        static const char mark[] = "\n[gamepad truncated]\n";
        if (cap >= sizeof(mark)) memcpy(buf + cap - sizeof(mark), mark, sizeof(mark));
        else if (tb.len) buf[tb.len - 1] = '!';
    }
    return tb.len;
}
