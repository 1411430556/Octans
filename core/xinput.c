#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "xinput.h"

#include <string.h>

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

static int pad_report(IRawGameController *g, octans_pad_report_t *out) {
    static const IID bid = {0xdcecc681,0x3963,0x4da6,{0x95,0x5d,0x55,0x3f,0x3b,0x6f,0x61,0x61}};
    static const IID gid = {0x1baf6522,0x5f64,0x42c5,{0x82,0x67,0xb9,0xfe,0x22,0x15,0xbf,0xbd}};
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
    static const IID iid = {0xeb8d0792,0xe95a,0x4b19,{0xaf,0xc7,0x0a,0x59,0xf8,0xbf,0x75,0x9e}};
    static const wchar_t klass[] = L"Windows.Gaming.Input.RawGameController";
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
