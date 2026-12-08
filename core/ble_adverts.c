#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "ble_adverts.h"

#include <string.h>

/* ============================================================================
 * Minimal C form of the WinRT advertisement interfaces.
 * Resolved through combase.dll at runtime: no static WinRT import is added.
 * Vtable order mirrors windows.devices.bluetooth.advertisement.h.
 * ============================================================================ */

#define OCTANS_COM3 \
    HRESULT (WINAPI *QueryInterface)(void *, const GUID *, void **); \
    ULONG (WINAPI *AddRef)(void *); \
    ULONG (WINAPI *Release)(void *)
#define OCTANS_INSPECTABLE3 \
    HRESULT (WINAPI *GetIids)(void *, ULONG *, GUID **); \
    HRESULT (WINAPI *GetRuntimeClassName)(void *, void **); \
    HRESULT (WINAPI *GetTrustLevel)(void *, int *)

typedef struct { OCTANS_COM3; } octans_unknown_vtbl_t;

typedef struct {
    OCTANS_COM3; OCTANS_INSPECTABLE3;
    HRESULT (WINAPI *get_Capacity)(void *, UINT32 *);
    HRESULT (WINAPI *get_Length)(void *, UINT32 *);
    HRESULT (WINAPI *put_Length)(void *, UINT32);
} octans_ibuffer_vtbl_t;

typedef struct {
    OCTANS_COM3;
    HRESULT (WINAPI *Buffer)(void *, BYTE **);
} octans_buffer_access_vtbl_t;

typedef struct {
    OCTANS_COM3; OCTANS_INSPECTABLE3;
    HRESULT (WINAPI *get_CompanyId)(void *, UINT16 *);
    HRESULT (WINAPI *put_CompanyId)(void *, UINT16);
    HRESULT (WINAPI *get_Data)(void *, void **);
    HRESULT (WINAPI *put_Data)(void *, void *);
} octans_mfg_data_vtbl_t;

typedef struct {
    OCTANS_COM3; OCTANS_INSPECTABLE3;
    HRESULT (WINAPI *GetAt)(void *, UINT32, void **);
    HRESULT (WINAPI *get_Size)(void *, UINT32 *);
} octans_mfg_view_vtbl_t;

typedef struct {
    OCTANS_COM3; OCTANS_INSPECTABLE3;
    HRESULT (WINAPI *get_Flags)(void *, void **);
    HRESULT (WINAPI *put_Flags)(void *, void *);
    HRESULT (WINAPI *get_LocalName)(void *, void **);
    HRESULT (WINAPI *put_LocalName)(void *, void *);
    HRESULT (WINAPI *get_ServiceUuids)(void *, void **);
    HRESULT (WINAPI *get_ManufacturerData)(void *, void **);
    HRESULT (WINAPI *get_DataSections)(void *, void **);
    HRESULT (WINAPI *GetManufacturerDataByCompanyId)(void *, UINT16, void **);
    HRESULT (WINAPI *GetSectionsByType)(void *, BYTE, void **);
} octans_adv_vtbl_t;

typedef struct {
    OCTANS_COM3; OCTANS_INSPECTABLE3;
    HRESULT (WINAPI *get_RawSignalStrengthInDBm)(void *, INT16 *);
    HRESULT (WINAPI *get_BluetoothAddress)(void *, UINT64 *);
    HRESULT (WINAPI *get_AdvertisementType)(void *, INT32 *);
    HRESULT (WINAPI *get_Timestamp)(void *, INT64 *);
    HRESULT (WINAPI *get_Advertisement)(void *, void **);
} octans_args_vtbl_t;

typedef struct {
    OCTANS_COM3; OCTANS_INSPECTABLE3;
    HRESULT (WINAPI *get_MinSamplingInterval)(void *, INT64 *);
    HRESULT (WINAPI *get_MaxSamplingInterval)(void *, INT64 *);
    HRESULT (WINAPI *get_MinOutOfRangeTimeout)(void *, INT64 *);
    HRESULT (WINAPI *get_MaxOutOfRangeTimeout)(void *, INT64 *);
    HRESULT (WINAPI *get_Status)(void *, INT32 *);
    HRESULT (WINAPI *get_ScanningMode)(void *, INT32 *);
    HRESULT (WINAPI *put_ScanningMode)(void *, INT32);
    HRESULT (WINAPI *get_SignalStrengthFilter)(void *, void **);
    HRESULT (WINAPI *put_SignalStrengthFilter)(void *, void *);
    HRESULT (WINAPI *get_AdvertisementFilter)(void *, void **);
    HRESULT (WINAPI *put_AdvertisementFilter)(void *, void *);
    HRESULT (WINAPI *Start)(void *);
    HRESULT (WINAPI *Stop)(void *);
    HRESULT (WINAPI *add_Received)(void *, void *, int64_t *);
    HRESULT (WINAPI *remove_Received)(void *, int64_t);
} octans_watcher_vtbl_t;

typedef struct { octans_unknown_vtbl_t *v; } octans_com_obj_t;
typedef struct { octans_ibuffer_vtbl_t *v; } octans_buffer_obj_t;
typedef struct { octans_mfg_data_vtbl_t *v; } octans_mfg_obj_t;
typedef struct { octans_mfg_view_vtbl_t *v; } octans_mfg_view_obj_t;
typedef struct { octans_adv_vtbl_t *v; } octans_adv_obj_t;
typedef struct { octans_args_vtbl_t *v; } octans_args_obj_t;
typedef struct { octans_watcher_vtbl_t *v; } octans_watcher_obj_t;

static const GUID OCTANS_IID_UNKNOWN = {
    0x00000000u, 0x0000u, 0x0000u, {0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46}
};
static const GUID OCTANS_IID_ARGS = {
    0x27987DDFu, 0xE596u, 0x41BEu, {0x8D, 0x43, 0x9E, 0x67, 0x31, 0xD4, 0xA9, 0x13}
};
static const GUID OCTANS_IID_WATCHER = {
    0xA6AC336Fu, 0xF3D3u, 0x4297u, {0x8D, 0x6C, 0xC8, 0x1E, 0xA6, 0x62, 0x3F, 0x40}
};
static const GUID OCTANS_IID_HANDLER = {
    0x90EB4ECAu, 0xD465u, 0x5EA0u, {0xA6, 0x1C, 0x03, 0x3C, 0x8C, 0x5E, 0xCE, 0xF2}
};
static const GUID OCTANS_IID_AGILE = {
    0x94EA2B94u, 0xE9CCu, 0x49E0u, {0xC0, 0xFF, 0xEE, 0x64, 0xCA, 0x8F, 0x5B, 0x90}
};
static const GUID OCTANS_IID_BUFFER_ACCESS = {
    0x905A0FEFu, 0xBC53u, 0x11DFu, {0x8C, 0x49, 0x00, 0x1E, 0x4F, 0xC6, 0x86, 0xDA}
};

typedef HRESULT (WINAPI *pfn_RoInitialize)(int);
typedef HRESULT (WINAPI *pfn_RoActivateInstance)(void *, void **);
typedef HRESULT (WINAPI *pfn_WindowsCreateString)(const wchar_t *, UINT32, void **);
typedef HRESULT (WINAPI *pfn_WindowsDeleteString)(void *);

typedef struct octans_ble_apis {
    pfn_RoInitialize ro_init;
    pfn_RoActivateInstance ro_activate;
    pfn_WindowsCreateString create_string;
    pfn_WindowsDeleteString delete_string;
    int resolved;
} octans_ble_apis_t;

static octans_ble_apis_t g_apis;

/* ============================================================================
 * Decoder (pure, unit-tested)
 * ============================================================================ */

static int apple_level(unsigned nibble) {
    return nibble <= 10u ? (int)nibble * 10 : -1;
}

int octans_ble_apple_is_single(uint16_t model) {
    switch (model) {
    case 0x2003u: /* Powerbeats 3 */
    case 0x2005u: /* BeatsX */
    case 0x2006u: /* Beats Solo 3 */
    case 0x2009u: /* Beats Studio 3 */
    case 0x200Au: /* AirPods Max (Lightning) */
    case 0x200Cu: /* Beats Solo Pro */
    case 0x200Du: /* Powerbeats 4 */
    case 0x2010u: /* Beats Flex */
    case 0x2017u: /* Beats Studio Pro */
    case 0x201Au: /* Beats Pill 3 */
    case 0x201Fu: /* AirPods Max (USB-C) */
    case 0x2025u: /* Beats Solo 4 */
    case 0x202Du: /* AirPods Max 2 */
    case 0x2600u: /* Beats Pill+ */
        return 1;
    default:
        return 0;
    }
}

static int parse_proximity(const uint8_t *d, size_t len, octans_ble_apple_adv_t *out) {
    /* 07 | 19 | 01 | model_lo model_hi | status | bud levels | case+flags | ... */
    if (len < 27u || d[0] != 0x07u || d[1] != 0x19u || d[2] != 0x01u) return 0;

    uint16_t model = (uint16_t)((uint16_t)d[3] | ((uint16_t)d[4] << 8));
    if ((model & 0xFF00u) != 0x2000u) return 0;

    memset(out, 0, sizeof(*out));
    out->model = model;
    out->single = (uint8_t)(octans_ble_apple_is_single(model) ? 1 : 0);
    out->left_broadcasts = (uint8_t)((d[5] & 0x20u) ? 1 : 0);
    out->left = -1;
    out->right = -1;
    out->box = -1;

    const unsigned cur = (unsigned)(d[6] & 0x0Fu);
    const unsigned other = (unsigned)(d[6] >> 4);
    /* Byte 7: high nibble = charging flags (bit 0 / bit 1 buds, bit 2 case), low nibble = case
     * level. Captured pairs report 0xF there when the case is not answering and 0 while the buds
     * charge outside it, so neither value is a real percentage. */
    const unsigned chg = (unsigned)(d[7] >> 4);
    const unsigned case_nib = (unsigned)(d[7] & 0x0Fu);

    if (out->single) {
        /* Only one battery: the live nibble moves between low and high byte positions. */
        int pct = apple_level(cur);
        unsigned chg_bit = 0x01u;
        if (cur == 0u && other >= 1u && other <= 10u) {
            pct = apple_level(other);
            chg_bit = 0x02u;
        }
        if (pct < 0) return 0;
        out->left = (int8_t)pct;
        out->left_charging = (uint8_t)((chg & chg_bit) ? 1 : 0);
        return 1;
    }

    const unsigned left_nib = out->left_broadcasts ? cur : other;
    const unsigned right_nib = out->left_broadcasts ? other : cur;
    out->left = (int8_t)apple_level(left_nib);
    out->right = (int8_t)apple_level(right_nib);
    if (out->left >= 0) {
        out->left_charging = (uint8_t)((chg & (out->left_broadcasts ? 0x01u : 0x02u)) ? 1 : 0);
    }
    if (out->right >= 0) {
        out->right_charging = (uint8_t)((chg & (out->left_broadcasts ? 0x02u : 0x01u)) ? 1 : 0);
    }
    /* 0 is not a usable case reading on the pairs seen so far: the byte sits at 0 while the buds
     * are out of the case, so showing "case 0 %" would be a false alarm. */
    out->box = (case_nib == 0u) ? (int8_t)-1 : (int8_t)apple_level(case_nib);
    if (out->box >= 0) out->box_charging = (uint8_t)((chg & 0x04u) ? 1 : 0);
    return (out->left >= 0 || out->right >= 0 || out->box >= 0) ? 1 : 0;
}

int octans_ble_parse_apple(const uint8_t *data, size_t len, octans_ble_apple_adv_t *out) {
    if (!data || !out || len < 2u) return 0;
    /* The manufacturer payload may hold several Apple continuity TLVs; walk them. */
    for (size_t i = 0; i + 1u < len;) {
        unsigned type = data[i];
        unsigned body = data[i + 1u];
        if (i + 2u + body > len) break;
        if (type == 0x07u && body >= 25u && parse_proximity(data + i, 2u + body, out)) {
            /* Keep the received TLV so field diagnostics can show exactly what the buds sent. */
            size_t n = 2u + body;
            if (n > sizeof(out->raw)) n = sizeof(out->raw);
            memcpy(out->raw, data + i, n);
            out->raw_len = (uint8_t)n;
            return 1;
        }
        i += 2u + body;
    }
    return 0;
}

/* ============================================================================
 * Cache
 * ============================================================================ */

static SRWLOCK g_lock = SRWLOCK_INIT;
static octans_ble_apple_adv_t g_cache[OCTANS_BLE_MAX_ADVERTS];
static volatile LONG g_total_reports;
static volatile LONG g_apple_reports;

static void store_adv(const octans_ble_apple_adv_t *adv) {
    AcquireSRWLockExclusive(&g_lock);
    int slot = -1;
    int oldest = 0;
    for (int i = 0; i < OCTANS_BLE_MAX_ADVERTS; ++i) {
        if (g_cache[i].addr != 0u && g_cache[i].addr == adv->addr) {
            slot = i;
            break;
        }
        if (g_cache[i].tick_ms < g_cache[oldest].tick_ms) oldest = i;
    }
    if (slot < 0) {
        for (int i = 0; i < OCTANS_BLE_MAX_ADVERTS; ++i) {
            if (g_cache[i].addr == 0u) {
                slot = i;
                break;
            }
        }
    }
    if (slot < 0) slot = oldest;
    g_cache[slot] = *adv;

    /* Addresses rotate every couple of seconds; keep the window short. */
    for (int i = 0; i < OCTANS_BLE_MAX_ADVERTS; ++i) {
        if (g_cache[i].addr == 0u) continue;
        if (adv->tick_ms > g_cache[i].tick_ms &&
            adv->tick_ms - g_cache[i].tick_ms > 600000ULL) {
            memset(&g_cache[i], 0, sizeof(g_cache[i]));
        }
    }
    ReleaseSRWLockExclusive(&g_lock);
}

size_t octans_ble_snapshot(octans_ble_apple_adv_t *out, size_t max_count) {
    if (!out || max_count == 0u) return 0;
    AcquireSRWLockShared(&g_lock);
    size_t n = 0;
    for (int i = 0; i < OCTANS_BLE_MAX_ADVERTS && n < max_count; ++i) {
        if (g_cache[i].addr != 0u) out[n++] = g_cache[i];
    }
    ReleaseSRWLockShared(&g_lock);
    return n;
}

uint32_t octans_ble_total_reports(void) {
    return (uint32_t)InterlockedCompareExchange(&g_total_reports, 0, 0);
}

uint32_t octans_ble_apple_reports(void) {
    return (uint32_t)InterlockedCompareExchange(&g_apple_reports, 0, 0);
}

/* ============================================================================
 * Watcher plumbing
 * ============================================================================ */

static void ble_load_apis(void) {
    if (g_apis.resolved) return;
    g_apis.resolved = 1;
    HMODULE hcom = LoadLibraryW(L"combase.dll");
    if (!hcom) return;
    g_apis.ro_init = (pfn_RoInitialize)(void *)GetProcAddress(hcom, "RoInitialize");
    g_apis.ro_activate = (pfn_RoActivateInstance)(void *)GetProcAddress(hcom, "RoActivateInstance");
    g_apis.create_string = (pfn_WindowsCreateString)(void *)GetProcAddress(hcom, "WindowsCreateString");
    g_apis.delete_string = (pfn_WindowsDeleteString)(void *)GetProcAddress(hcom, "WindowsDeleteString");
}

static int guid_eq(const GUID *a, const GUID *b) {
    return memcmp(a, b, sizeof(GUID)) == 0;
}

static void on_received(octans_args_obj_t *args) {
    InterlockedIncrement(&g_total_reports);
    octans_adv_obj_t *adv = NULL;
    UINT64 addr = 0;
    INT16 rssi = -127;
    if (FAILED(args->v->get_BluetoothAddress(args, &addr))) return;
    if (addr == 0u) return;
    if (FAILED(args->v->get_RawSignalStrengthInDBm(args, &rssi))) rssi = -127;
    if (FAILED(args->v->get_Advertisement(args, (void **)&adv)) || !adv) return;

    octans_mfg_view_obj_t *view = NULL;
    if (SUCCEEDED(adv->v->GetManufacturerDataByCompanyId(adv, 0x004Cu, (void **)&view)) && view) {
        UINT32 count = 0;
        if (SUCCEEDED(view->v->get_Size(view, &count))) {
            for (UINT32 i = 0; i < count && i < 8u; ++i) {
                octans_mfg_obj_t *md = NULL;
                octans_buffer_obj_t *buf = NULL;
                if (FAILED(view->v->GetAt(view, i, (void **)&md)) || !md) continue;
                if (SUCCEEDED(md->v->get_Data(md, (void **)&buf)) && buf) {
                    UINT32 len = 0;
                    BYTE *raw = NULL;
                    octans_com_obj_t *access = NULL;
                    if (SUCCEEDED(buf->v->get_Length(buf, &len)) && len > 0u &&
                        SUCCEEDED(buf->v->QueryInterface(buf, &OCTANS_IID_BUFFER_ACCESS,
                                                         (void **)&access)) && access) {
                        octans_buffer_access_vtbl_t *vt =
                            (octans_buffer_access_vtbl_t *)(void *)access->v;
                        if (vt && vt->Buffer && SUCCEEDED(vt->Buffer(access, &raw)) && raw) {
                            octans_ble_apple_adv_t decoded;
                            if (octans_ble_parse_apple(raw, (size_t)len, &decoded)) {
                                decoded.addr = addr;
                                decoded.rssi = rssi;
                                decoded.tick_ms = GetTickCount64();
                                store_adv(&decoded);
                                InterlockedIncrement(&g_apple_reports);
                            }
                        }
                        access->v->Release(access);
                    }
                    buf->v->Release(buf);
                }
                md->v->Release(md);
            }
        }
        view->v->Release(view);
    }
    adv->v->Release(adv);
}

typedef struct { OCTANS_COM3; } octans_handler_vtbl_t;
typedef struct {
    OCTANS_COM3;
    HRESULT (WINAPI *Invoke)(void *, void *, void *);
} octans_typed_handler_vtbl_t;

typedef struct { octans_unknown_vtbl_t *v; } octans_handler_obj_t;

static HRESULT WINAPI handler_qi(void *self, const GUID *iid, void **out) {
    if (!out) return E_POINTER;
    if (guid_eq(iid, &OCTANS_IID_UNKNOWN) || guid_eq(iid, &OCTANS_IID_HANDLER) ||
        guid_eq(iid, &OCTANS_IID_AGILE)) {
        *out = self;
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI handler_addref(void *self) {
    (void)self;
    return 2;
}

static ULONG WINAPI handler_release(void *self) {
    (void)self;
    return 1;
}

static HRESULT WINAPI handler_invoke(void *self, void *sender, void *args_obj) {
    (void)self;
    (void)sender;
    octans_args_obj_t *args = NULL;
    octans_com_obj_t *raw = (octans_com_obj_t *)args_obj;
    if (raw && raw->v &&
        SUCCEEDED(raw->v->QueryInterface(raw, &OCTANS_IID_ARGS, (void **)&args)) && args) {
        on_received(args);
        args->v->Release(args);
    }
    return S_OK;
}

static const octans_typed_handler_vtbl_t g_handler_vtbl = {
    handler_qi, handler_addref, handler_release, handler_invoke
};
static octans_handler_obj_t g_handler = {
    (octans_unknown_vtbl_t *)(void *)&g_handler_vtbl
};

static octans_watcher_obj_t *g_watcher;
static int64_t g_token;
static int g_ro_ready;
static long g_last_error;

enum {
    OCTANS_WATCHER_STARTED = 1,
    OCTANS_WATCHER_STOPPED = 3,
    OCTANS_WATCHER_ABORTED = 4
};

int octans_ble_watcher_status_is_running(int status) {
    return status == OCTANS_WATCHER_STARTED ? 1 : 0;
}

int octans_ble_start(void) {
    ble_load_apis();
    if (!g_apis.ro_init || !g_apis.ro_activate || !g_apis.create_string ||
        !g_apis.delete_string) {
        g_last_error = (long)0x80004005L;
        return -1;
    }

    if (!g_ro_ready) {
        HRESULT hr = g_apis.ro_init(1 /* RO_INIT_MULTITHREADED */);
        if (FAILED(hr) && hr != (HRESULT)0x80010106L /* RPC_E_CHANGED_MODE */) {
            g_last_error = (long)hr;
            return -1;
        }
        g_ro_ready = 1;
    }

    if (g_watcher) {
        INT32 status = -1;
        if (SUCCEEDED(g_watcher->v->get_Status(g_watcher, &status))) {
            if (octans_ble_watcher_status_is_running((int)status)) {
                g_last_error = 0;
                return 0;
            }
            if (status == OCTANS_WATCHER_STOPPED || status == OCTANS_WATCHER_ABORTED) {
                HRESULT hr = g_watcher->v->Start(g_watcher);
                g_last_error = (long)hr;
                if (SUCCEEDED(hr)) return 0;
            }
        }
        /* Release aborted/stale watcher so a fresh instance can be activated below. */
        octans_ble_stop();
    }

    static const wchar_t kClass[] =
        L"Windows.Devices.Bluetooth.Advertisement.BluetoothLEAdvertisementWatcher";
    void *class_name = NULL;
    if (FAILED(g_apis.create_string(kClass, (UINT32)(sizeof(kClass) / sizeof(kClass[0]) - 1u),
                                    &class_name))) {
        g_last_error = (long)0x80004005L;
        return -1;
    }
    void *instance = NULL;
    HRESULT hr = g_apis.ro_activate(class_name, &instance);
    g_apis.delete_string(class_name);
    if (FAILED(hr) || !instance) {
        g_last_error = (long)hr;
        return -1;
    }

    octans_watcher_obj_t *watcher = NULL;
    octans_com_obj_t *obj = (octans_com_obj_t *)instance;
    hr = obj->v->QueryInterface(obj, &OCTANS_IID_WATCHER, (void **)&watcher);
    obj->v->Release(instance);
    if (FAILED(hr) || !watcher) {
        g_last_error = (long)hr;
        return -1;
    }

    hr = watcher->v->add_Received(watcher, &g_handler, &g_token);
    if (FAILED(hr)) {
        watcher->v->Release(watcher);
        g_last_error = (long)hr;
        return -1;
    }
    hr = watcher->v->Start(watcher);
    if (FAILED(hr)) {
        watcher->v->remove_Received(watcher, g_token);
        watcher->v->Release(watcher);
        g_last_error = (long)hr;
        return -1;
    }
    g_watcher = watcher;
    g_last_error = 0;
    return 0;
}

int octans_ble_active(void) {
    if (!g_watcher) return 0;
    INT32 status = -1;
    if (FAILED(g_watcher->v->get_Status(g_watcher, &status))) return 0;
    return octans_ble_watcher_status_is_running((int)status);
}

void octans_ble_stop(void) {
    if (!g_watcher) return;
    g_watcher->v->Stop(g_watcher);
    g_watcher->v->remove_Received(g_watcher, g_token);
    g_watcher->v->Release(g_watcher);
    g_watcher = NULL;
    AcquireSRWLockExclusive(&g_lock);
    memset(g_cache, 0, sizeof(g_cache));
    ReleaseSRWLockExclusive(&g_lock);
}

long octans_ble_last_error(void) {
    return g_last_error;
}
