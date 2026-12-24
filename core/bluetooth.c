#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <devpropdef.h>
#include <objbase.h>
#include <bluetoothapis.h>
#include <windows.devices.bluetooth.h>

#include "bluetooth.h"
#include "hid_enum.h"

#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <wctype.h>

/* {104EA319-6EE2-4701-BD47-8DDBF425BBE5}, pid = 2 (DEVPKEY_Bluetooth_Battery) */
static const DEVPROPKEY OCTANS_DEVPKEY_BT_BATTERY = {
    {0x104EA319u, 0x6EE2u, 0x4701u, {0xBD, 0x47, 0x8D, 0xDB, 0xF4, 0x25, 0xBB, 0xE5}},
    2
};

/* {83DA6326-97A6-4088-9453-A1923F573B29}, pid = 15 (DEVPKEY_Aep_IsConnected) */
static const DEVPROPKEY OCTANS_DEVPKEY_AEP_IS_CONNECTED = {
    {0x83DA6326u, 0x97A6u, 0x4088u, {0x94, 0x53, 0xA1, 0x92, 0x3F, 0x57, 0x3B, 0x29}},
    15
};

/* {2BD67D8B-8BEB-48D5-87E0-6CDA3428040A}, pid = 10 (DEVPKEY_Bluetooth_ClassOfDevice) */
static const DEVPROPKEY OCTANS_DEVPKEY_BT_COD = {
    {0x2BD67D8Bu, 0x8BEBu, 0x48D5u, {0x87, 0xE0, 0x6C, 0xDA, 0x34, 0x28, 0x04, 0x0A}},
    10
};

/* {e0cbf06c-cd8b-4647-bb8a-263b43f0f974} */
static const GUID OCTANS_GUID_DEVCLASS_BLUETOOTH = {
    0xE0CBF06Cu, 0xCD8Bu, 0x4647u, {0xBB, 0x8A, 0x26, 0x3B, 0x43, 0xF0, 0xF9, 0x74}
};

/* {4d36e97d-e325-11ce-bfc1-08002be10318} */
static const GUID OCTANS_GUID_DEVCLASS_SYSTEM = {
    0x4D36E97Du, 0xE325u, 0x11CEu, {0xBF, 0xC1, 0x08, 0x00, 0x2B, 0xE1, 0x03, 0x18}
};

/* ============================================================================
 * Minimal C11 WinRT COM definitions (verified against Windows SDK headers)
 * Dynamically resolved from combase.dll so zero static WinRT imports are added.
 * ============================================================================ */

typedef void *octans_hstring_t;
typedef struct octans_hstring_header {
    union {
        void *reserved1;
        char reserved2[24];
    } reserved;
} octans_hstring_header_t;

typedef HRESULT (WINAPI *pfn_RoInitialize)(int initType);
typedef void    (WINAPI *pfn_RoUninitialize)(void);
typedef HRESULT (WINAPI *pfn_RoGetActivationFactory)(octans_hstring_t cls, REFIID iid, void **factory);
typedef HRESULT (WINAPI *pfn_WindowsCreateStringReference)(LPCWSTR src, UINT32 len, octans_hstring_header_t *hdr, octans_hstring_t *hstr);
typedef DWORD   (WINAPI *pfn_BluetoothGetDeviceInfo)(HANDLE hRadio, BLUETOOTH_DEVICE_INFO *pbtdi);

static const IID OCTANS_IID_IAsyncInfo = {
    0x00000036u, 0x0000u, 0x0000u, {0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46}
};
static const IID OCTANS_IID_IBtDevStatics = {
    0x0991DF51u, 0x57DBu, 0x4725u, {0xBB, 0xD7, 0x84, 0xF6, 0x43, 0x27, 0xEC, 0x2C}
};
static const IID OCTANS_IID_IBtLEDevStatics = {
    0xC8CF1A19u, 0xF0B6u, 0x4BF0u, {0x86, 0x89, 0x41, 0x30, 0x3D, 0xE2, 0xD9, 0xF4}
};

typedef struct octans_com_async_info octans_com_async_info_t;
typedef struct octans_com_async_info_vtbl {
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(octans_com_async_info_t *, REFIID, void **);
    ULONG   (STDMETHODCALLTYPE *AddRef)(octans_com_async_info_t *);
    ULONG   (STDMETHODCALLTYPE *Release)(octans_com_async_info_t *);
    HRESULT (STDMETHODCALLTYPE *GetIids)(octans_com_async_info_t *, ULONG *, IID **);
    HRESULT (STDMETHODCALLTYPE *GetRuntimeClassName)(octans_com_async_info_t *, octans_hstring_t *);
    HRESULT (STDMETHODCALLTYPE *GetTrustLevel)(octans_com_async_info_t *, int *);
    HRESULT (STDMETHODCALLTYPE *get_Id)(octans_com_async_info_t *, UINT32 *);
    HRESULT (STDMETHODCALLTYPE *get_Status)(octans_com_async_info_t *, int *);
    HRESULT (STDMETHODCALLTYPE *get_ErrorCode)(octans_com_async_info_t *, HRESULT *);
    HRESULT (STDMETHODCALLTYPE *Cancel)(octans_com_async_info_t *);
    HRESULT (STDMETHODCALLTYPE *Close)(octans_com_async_info_t *);
} octans_com_async_info_vtbl_t;
struct octans_com_async_info { const octans_com_async_info_vtbl_t *v; };

typedef struct octans_com_async_op octans_com_async_op_t;
typedef struct octans_com_async_op_vtbl {
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(octans_com_async_op_t *, REFIID, void **);
    ULONG   (STDMETHODCALLTYPE *AddRef)(octans_com_async_op_t *);
    ULONG   (STDMETHODCALLTYPE *Release)(octans_com_async_op_t *);
    HRESULT (STDMETHODCALLTYPE *GetIids)(octans_com_async_op_t *, ULONG *, IID **);
    HRESULT (STDMETHODCALLTYPE *GetRuntimeClassName)(octans_com_async_op_t *, octans_hstring_t *);
    HRESULT (STDMETHODCALLTYPE *GetTrustLevel)(octans_com_async_op_t *, int *);
    HRESULT (STDMETHODCALLTYPE *put_Completed)(octans_com_async_op_t *, void *);
    HRESULT (STDMETHODCALLTYPE *get_Completed)(octans_com_async_op_t *, void **);
    HRESULT (STDMETHODCALLTYPE *GetResults)(octans_com_async_op_t *, void **);
} octans_com_async_op_vtbl_t;
struct octans_com_async_op { const octans_com_async_op_vtbl_t *v; };

typedef struct octans_com_bt_cod octans_com_bt_cod_t;
typedef struct octans_com_bt_cod_vtbl {
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(octans_com_bt_cod_t *, REFIID, void **);
    ULONG   (STDMETHODCALLTYPE *AddRef)(octans_com_bt_cod_t *);
    ULONG   (STDMETHODCALLTYPE *Release)(octans_com_bt_cod_t *);
    HRESULT (STDMETHODCALLTYPE *GetIids)(octans_com_bt_cod_t *, ULONG *, IID **);
    HRESULT (STDMETHODCALLTYPE *GetRuntimeClassName)(octans_com_bt_cod_t *, octans_hstring_t *);
    HRESULT (STDMETHODCALLTYPE *GetTrustLevel)(octans_com_bt_cod_t *, int *);
    HRESULT (STDMETHODCALLTYPE *get_RawValue)(octans_com_bt_cod_t *, UINT32 *);
} octans_com_bt_cod_vtbl_t;
struct octans_com_bt_cod { const octans_com_bt_cod_vtbl_t *v; };

typedef struct octans_com_bt_dev octans_com_bt_dev_t;
typedef struct octans_com_bt_dev_vtbl {
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(octans_com_bt_dev_t *, REFIID, void **);
    ULONG   (STDMETHODCALLTYPE *AddRef)(octans_com_bt_dev_t *);
    ULONG   (STDMETHODCALLTYPE *Release)(octans_com_bt_dev_t *);
    HRESULT (STDMETHODCALLTYPE *GetIids)(octans_com_bt_dev_t *, ULONG *, IID **);
    HRESULT (STDMETHODCALLTYPE *GetRuntimeClassName)(octans_com_bt_dev_t *, octans_hstring_t *);
    HRESULT (STDMETHODCALLTYPE *GetTrustLevel)(octans_com_bt_dev_t *, int *);
    HRESULT (STDMETHODCALLTYPE *get_DeviceId)(octans_com_bt_dev_t *, octans_hstring_t *);
    HRESULT (STDMETHODCALLTYPE *get_HostName)(octans_com_bt_dev_t *, void **);
    HRESULT (STDMETHODCALLTYPE *get_Name)(octans_com_bt_dev_t *, octans_hstring_t *);
    HRESULT (STDMETHODCALLTYPE *get_ClassOfDevice)(octans_com_bt_dev_t *, octans_com_bt_cod_t **);
    HRESULT (STDMETHODCALLTYPE *get_SdpRecords)(octans_com_bt_dev_t *, void **);
    HRESULT (STDMETHODCALLTYPE *get_RfcommServices)(octans_com_bt_dev_t *, void **);
    HRESULT (STDMETHODCALLTYPE *get_ConnectionStatus)(octans_com_bt_dev_t *, int *);
} octans_com_bt_dev_vtbl_t;
struct octans_com_bt_dev { const octans_com_bt_dev_vtbl_t *v; };

typedef struct octans_com_bt_statics octans_com_bt_statics_t;
typedef struct octans_com_bt_statics_vtbl {
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(octans_com_bt_statics_t *, REFIID, void **);
    ULONG   (STDMETHODCALLTYPE *AddRef)(octans_com_bt_statics_t *);
    ULONG   (STDMETHODCALLTYPE *Release)(octans_com_bt_statics_t *);
    HRESULT (STDMETHODCALLTYPE *GetIids)(octans_com_bt_statics_t *, ULONG *, IID **);
    HRESULT (STDMETHODCALLTYPE *GetRuntimeClassName)(octans_com_bt_statics_t *, octans_hstring_t *);
    HRESULT (STDMETHODCALLTYPE *GetTrustLevel)(octans_com_bt_statics_t *, int *);
    HRESULT (STDMETHODCALLTYPE *FromIdAsync)(octans_com_bt_statics_t *, octans_hstring_t, octans_com_async_op_t **);
    HRESULT (STDMETHODCALLTYPE *FromHostNameAsync)(octans_com_bt_statics_t *, void *, octans_com_async_op_t **);
    HRESULT (STDMETHODCALLTYPE *FromBluetoothAddressAsync)(octans_com_bt_statics_t *, UINT64, octans_com_async_op_t **);
} octans_com_bt_statics_vtbl_t;
struct octans_com_bt_statics { const octans_com_bt_statics_vtbl_t *v; };

typedef struct octans_com_btle_dev octans_com_btle_dev_t;
typedef struct octans_com_btle_dev_vtbl {
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(octans_com_btle_dev_t *, REFIID, void **);
    ULONG   (STDMETHODCALLTYPE *AddRef)(octans_com_btle_dev_t *);
    ULONG   (STDMETHODCALLTYPE *Release)(octans_com_btle_dev_t *);
    HRESULT (STDMETHODCALLTYPE *GetIids)(octans_com_btle_dev_t *, ULONG *, IID **);
    HRESULT (STDMETHODCALLTYPE *GetRuntimeClassName)(octans_com_btle_dev_t *, octans_hstring_t *);
    HRESULT (STDMETHODCALLTYPE *GetTrustLevel)(octans_com_btle_dev_t *, int *);
    HRESULT (STDMETHODCALLTYPE *get_DeviceId)(octans_com_btle_dev_t *, octans_hstring_t *);
    HRESULT (STDMETHODCALLTYPE *get_Name)(octans_com_btle_dev_t *, octans_hstring_t *);
    HRESULT (STDMETHODCALLTYPE *get_GattServices)(octans_com_btle_dev_t *, void **);
    HRESULT (STDMETHODCALLTYPE *get_ConnectionStatus)(octans_com_btle_dev_t *, int *);
} octans_com_btle_dev_vtbl_t;
struct octans_com_btle_dev { const octans_com_btle_dev_vtbl_t *v; };

typedef struct bt_dyn_apis {
    pfn_RoInitialize ro_init;
    pfn_RoUninitialize ro_uninit;
    pfn_RoGetActivationFactory ro_factory;
    pfn_WindowsCreateStringReference win_str_ref;
    pfn_BluetoothGetDeviceInfo bt_get_info;
} bt_dyn_apis_t;

static bt_dyn_apis_t g_bt_apis = {0};

static BOOL CALLBACK bt_init_dyn_apis(PINIT_ONCE once, PVOID param, PVOID *result) {
    (void)once;
    (void)param;
    (void)result;

    HMODULE hcom = LoadLibraryW(L"combase.dll");
    if (hcom) {
        g_bt_apis.ro_init = (pfn_RoInitialize)(void *)GetProcAddress(hcom, "RoInitialize");
        g_bt_apis.ro_uninit = (pfn_RoUninitialize)(void *)GetProcAddress(hcom, "RoUninitialize");
        g_bt_apis.ro_factory = (pfn_RoGetActivationFactory)(void *)GetProcAddress(hcom, "RoGetActivationFactory");
        g_bt_apis.win_str_ref = (pfn_WindowsCreateStringReference)(void *)GetProcAddress(hcom, "WindowsCreateStringReference");
    }

    HMODULE hbth = LoadLibraryW(L"bthprops.cpl");
    if (hbth) {
        g_bt_apis.bt_get_info = (pfn_BluetoothGetDeviceInfo)(void *)GetProcAddress(hbth, "BluetoothGetDeviceInfo");
    }
    return TRUE;
}

static void bt_load_dyn_apis(void) {
    static INIT_ONCE once = INIT_ONCE_STATIC_INIT;
    InitOnceExecuteOnce(&once, bt_init_dyn_apis, NULL, NULL);
}

static uint64_t parse_mac_u64(const char *mac) {
    uint64_t v = 0;
    if (!mac || strlen(mac) != 12u) return 0;
    for (int i = 0; i < 12; ++i) {
        char c = mac[i];
        uint64_t d = 0;
        if (c >= '0' && c <= '9') d = (uint64_t)(c - '0');
        else if (c >= 'a' && c <= 'f') d = (uint64_t)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') d = (uint64_t)(c - 'A' + 10);
        else return 0;
        v = (v << 4) | d;
    }
    return v;
}

/* Query WinRT BluetoothLEDevice or BluetoothDevice ConnectionStatus by 48-bit MAC.
 * Direct MAC lookup (no air scan). Returns: 1=connected, 0=disconnected, -1=unknown. */
static int bt_winrt_query_conn(uint64_t addr, int is_ble, uint32_t *out_cod) {
    bt_load_dyn_apis();
    if (!g_bt_apis.ro_init || !g_bt_apis.ro_uninit ||
        !g_bt_apis.ro_factory || !g_bt_apis.win_str_ref || addr == 0) {
        return -1;
    }

    HRESULT hr_ro = g_bt_apis.ro_init(1 /* RO_INIT_MULTITHREADED */);
    int need_uninit = (hr_ro == S_OK || hr_ro == S_FALSE) ? 1 : 0;
    if (FAILED(hr_ro) && hr_ro != RPC_E_CHANGED_MODE) {
        return -1;
    }

    int conn = -1;
    const wchar_t *cls_name = is_ble
        ? L"Windows.Devices.Bluetooth.BluetoothLEDevice"
        : L"Windows.Devices.Bluetooth.BluetoothDevice";
    octans_hstring_header_t hdr;
    octans_hstring_t hstr = NULL;
    if (SUCCEEDED(g_bt_apis.win_str_ref(cls_name, (UINT32)wcslen(cls_name), &hdr, &hstr))) {
        octans_com_async_op_t *op = NULL;
        if (is_ble) {
            __x_ABI_CWindows_CDevices_CBluetooth_CIBluetoothLEDeviceStatics *st = NULL;
            if (SUCCEEDED(g_bt_apis.ro_factory(hstr, &OCTANS_IID_IBtLEDevStatics, (void **)&st)) && st) {
                __FIAsyncOperation_1_Windows__CDevices__CBluetooth__CBluetoothLEDevice *le_op = NULL;
                if (SUCCEEDED(st->lpVtbl->FromBluetoothAddressAsync(st, addr, &le_op))) {
                    op = (octans_com_async_op_t *)(void *)le_op;
                }
                st->lpVtbl->Release(st);
            }
        } else {
            octans_com_bt_statics_t *st = NULL;
            if (SUCCEEDED(g_bt_apis.ro_factory(hstr, &OCTANS_IID_IBtDevStatics, (void **)&st)) && st) {
                st->v->FromBluetoothAddressAsync(st, addr, &op);
                st->v->Release(st);
            }
        }

        if (op) {
            octans_com_async_info_t *ai = NULL;
            if (SUCCEEDED(op->v->QueryInterface(op, &OCTANS_IID_IAsyncInfo, (void **)&ai)) && ai) {
                int status = 0; /* 0=Started, 1=Completed, 2=Canceled, 3=Error */
                for (int tries = 0; tries < 100; ++tries) {
                    if (FAILED(ai->v->get_Status(ai, &status)) || status != 0) break;
                    Sleep(5);
                }
                if (status == 1) {
                    void *raw_dev = NULL;
                    if (SUCCEEDED(op->v->GetResults(op, &raw_dev)) && raw_dev) {
                        int cstatus = -1;
                        if (is_ble) {
                            octans_com_btle_dev_t *le = (octans_com_btle_dev_t *)raw_dev;
                            if (SUCCEEDED(le->v->get_ConnectionStatus(le, &cstatus))) {
                                conn = (cstatus == 1) ? 1 : 0;
                            }
                        } else {
                            octans_com_bt_dev_t *cl = (octans_com_bt_dev_t *)raw_dev;
                            if (SUCCEEDED(cl->v->get_ConnectionStatus(cl, &cstatus))) {
                                conn = (cstatus == 1) ? 1 : 0;
                            }
                            if (out_cod && *out_cod == 0u) {
                                octans_com_bt_cod_t *cod_obj = NULL;
                                if (SUCCEEDED(cl->v->get_ClassOfDevice(cl, &cod_obj)) && cod_obj) {
                                    UINT32 raw_cod = 0;
                                    if (SUCCEEDED(cod_obj->v->get_RawValue(cod_obj, &raw_cod))) {
                                        *out_cod = (uint32_t)raw_cod;
                                    }
                                    cod_obj->v->Release(cod_obj);
                                }
                            }
                        }
                        /* This is a status lookup. WinRT Close can close a Bluetooth link. */
                        IUnknown *device = (IUnknown *)raw_dev;
                        device->lpVtbl->Release(device);
                    }
                }
                if (status == 0) ai->v->Cancel(ai);
                else ai->v->Close(ai);
                ai->v->Release(ai);
            }
            op->v->Release(op);
        }
    }

    if (need_uninit) {
        g_bt_apis.ro_uninit();
    }
    return conn;
}

/* Query Classic BT fConnected + CoD via bthprops.cpl. Returns 1/0, or -1 if unavailable. */
static int bt_classic_query_conn(uint64_t addr, uint32_t *out_cod) {
    bt_load_dyn_apis();
    if (!g_bt_apis.bt_get_info || addr == 0) return -1;

    BLUETOOTH_DEVICE_INFO btdi;
    memset(&btdi, 0, sizeof(btdi));
    btdi.dwSize = sizeof(btdi);
    btdi.Address.ullLong = addr;
    if (g_bt_apis.bt_get_info(NULL, &btdi) != ERROR_SUCCESS) {
        return -1;
    }
    if (out_cod && *out_cod == 0u && btdi.ulClassofDevice != 0u) {
        *out_cod = (uint32_t)btdi.ulClassofDevice;
    }
    return btdi.fConnected ? 1 : 0;
}

/* ============================================================================
 * String & MAC helpers
 * ============================================================================ */

static int contains_nocase(const wchar_t *haystack, const wchar_t *needle) {
    if (!haystack || !needle) return 0;
    size_t nlen = wcslen(needle);
    if (nlen == 0) return 1;
    for (const wchar_t *p = haystack; *p; ++p) {
        if (_wcsnicmp(p, needle, nlen) == 0) return 1;
    }
    return 0;
}

static void strip_suffix_nocase(wchar_t *s, const wchar_t *suffix) {
    size_t slen = wcslen(s);
    size_t suflen = wcslen(suffix);
    if (slen >= suflen && _wcsicmp(s + slen - suflen, suffix) == 0) {
        s[slen - suflen] = L'\0';
    }
}

static void clean_bt_name(wchar_t *name) {
    strip_suffix_nocase(name, L" Hands-Free AG Audio");
    strip_suffix_nocase(name, L" Hands-Free");
    strip_suffix_nocase(name, L" 免提音频");
    strip_suffix_nocase(name, L" 免提");
    size_t len = wcslen(name);
    while (len > 0 && iswspace((wint_t)name[len - 1])) {
        name[--len] = L'\0';
    }
}

static int is_hex_wch(wchar_t c) {
    return (c >= L'0' && c <= L'9') ||
           (c >= L'a' && c <= L'f') ||
           (c >= L'A' && c <= L'F');
}

static int copy_hex12(const wchar_t *p, char out_mac[16]) {
    int non_zero = 0;
    for (int i = 0; i < 12; ++i) {
        if (!is_hex_wch(p[i])) return 0;
        wchar_t c = p[i];
        if (c >= L'A' && c <= L'F') c = (wchar_t)(c - L'A' + L'a');
        if (c != L'0') non_zero = 1;
        out_mac[i] = (char)c;
    }
    if (!non_zero) return 0;
    /* Ensure token boundary after 12 hex digits */
    wchar_t next = p[12];
    if (is_hex_wch(next)) return 0;
    out_mac[12] = '\0';
    return 1;
}

int octans_bt_extract_mac(const wchar_t *inst_id, char out_mac[16]) {
    if (!out_mac) return 0;
    out_mac[0] = '\0';
    if (!inst_id || !inst_id[0]) return 0;

    /* 1. Direct DEV_<12hex> pattern (BTHLE\DEV_A1B2C3D4E5F6\... or BTHENUM\DEV_...) */
    for (const wchar_t *p = inst_id; *p; ++p) {
        if (_wcsnicmp(p, L"DEV_", 4) == 0 && copy_hex12(p + 4, out_mac)) {
            if (strcmp(out_mac, "00805f9b34fb") != 0) return 1;
            out_mac[0] = '\0';
        }
    }

    /* 2. Any delimiter-bounded 12-hex token preceded by '_' or '&' and followed by
     *    '_', '&', '\', or NUL — covers BOTH BTHLEDEVICE\..._<MAC>\... AND classic BT
     *    HFP service nodes like BTHENUM\{0000111E-...}\7&...&<MAC>_C00000000.
     *    Rejects Bluetooth SIG Base UUID suffix 00805f9b34fb (and '-' never matches). */
    char best[16];
    best[0] = '\0';
    for (const wchar_t *p = inst_id; *p; ++p) {
        if ((*p == L'_' || *p == L'&') && copy_hex12(p + 1, out_mac)) {
            wchar_t after = p[13];
            if ((after == L'\0' || after == L'\\' || after == L'&' || after == L'_') &&
                strcmp(out_mac, "00805f9b34fb") != 0) {
                memcpy(best, out_mac, 13);
            }
        }
    }
    if (best[0]) {
        memcpy(out_mac, best, 13);
        return 1;
    }

    out_mac[0] = '\0';
    return 0;
}

static int classic_hid_service(const wchar_t *instance) {
    static const wchar_t service[] = L"BTHENUM\\{00001124-0000-1000-8000-00805F9B34FB}";
    const size_t n = ARRAYSIZE(service) - 1;
    return !_wcsnicmp(instance, service, n) &&
           (instance[n] == L'\\' || !_wcsnicmp(instance+n, L"_VID&", 5));
}

/* Reject removed/reused nodes, even if a different device has the same friendly name. */
int octans_bt_mouse_property(const wchar_t *instance, const char *mac, int pct) {
    char found[16];
    return instance && mac && pct > 0 && pct <= 100 &&
           (!_wcsnicmp(instance,L"BTHENUM\\DEV_",12) ||
            classic_hid_service(instance)) &&
           octans_bt_extract_mac(instance,found) && !strcmp(found,mac);
}

int octans_bt_is_live_connected(int winrt_conn,
                                int classic_conn,
                                int pnp_conn,
                                int battery_val) {
    if (battery_val <= 0 || battery_val > 100) return 0;

    /* Primary: WinRT BluetoothLEDevice / BluetoothDevice ConnectionStatus
     * (same source as Windows Settings > Bluetooth & devices). */
    if (winrt_conn >= 0) {
        if (winrt_conn == 1) return 1;
        if (classic_conn == 1) return 1;
        return 0;
    }

    /* Secondary: Classic BT radio query (bthprops.cpl). */
    if (classic_conn >= 0) {
        if (classic_conn == 1) return 1;
        if (pnp_conn == 1) return 1;
        return 0;
    }

    /* Tertiary: PnP DEVPKEY_Aep_IsConnected aggregated across device MAC nodes. */
    if (pnp_conn >= 0) {
        return pnp_conn ? 1 : 0;
    }

    /* Fallback when OS provides no connection indicator at all. */
    return 1;
}

int octans_bt_query_addr_connected(uint64_t addr, int pnp_conn) {
    if (addr == 0u) return (pnp_conn == 1) ? 1 : 0;
    int winrt_conn = bt_winrt_query_conn(addr, 0, NULL);
    int classic_conn = bt_classic_query_conn(addr, NULL);
    if (winrt_conn < 0) winrt_conn = bt_winrt_query_conn(addr, 1, NULL);
    if (winrt_conn < 0 && classic_conn < 0 && pnp_conn < 0) return 0;
    return octans_bt_is_live_connected(winrt_conn, classic_conn, pnp_conn, 100);
}

static int name_is_earbuds(const wchar_t *name) {
    static const wchar_t *const kBuds[] = {
        L"airpods", L"earbud", L"buds", L"tws", L"freebuds", L"enco", L"wf-1000", L"pods"
    };
    for (size_t i = 0; i < sizeof(kBuds) / sizeof(kBuds[0]); ++i) {
        if (contains_nocase(name, kBuds[i])) return 1;
    }
    return 0;
}

octans_device_kind_t octans_bt_infer_kind(const wchar_t *name,
                                          uint32_t class_of_device,
                                          int is_handsfree,
                                          int has_audio_service) {
    /* 1. Classic Bluetooth Class of Device (24-bit Bluetooth SIG spec) */
    if (class_of_device != 0u) {
        uint32_t major = (class_of_device >> 8) & 0x1Fu;
        uint32_t minor = (class_of_device >> 2) & 0x3Fu;
        if (major == 5u) { /* Peripheral */
            uint32_t low = minor & 0x0Fu;
            uint32_t hi = minor >> 4;
            if (low == 1u || low == 2u) return OCTANS_DEV_GAMEPAD;
            if (hi == 2u) return OCTANS_DEV_MOUSE;
            if (hi == 1u || hi == 3u) return OCTANS_DEV_KEYBOARD;
        } else if (major == 4u) { /* Audio/Video */
            if (minor == 5u) return OCTANS_DEV_SPEAKER;
            if (minor == 1u || minor == 2u || minor == 6u) {
                if (name && name_is_earbuds(name)) return OCTANS_DEV_EARBUDS;
                return OCTANS_DEV_HEADSET;
            }
        }
    }

    /* 2. Device name heuristics (table-driven for compact code size) */
    if (name && name[0]) {
        if (name_is_earbuds(name)) return OCTANS_DEV_EARBUDS;
        static const struct { const wchar_t *kw; uint8_t kind; } kKw[] = {
            {L"xbox", OCTANS_DEV_GAMEPAD}, {L"controller", OCTANS_DEV_GAMEPAD},
            {L"gamepad", OCTANS_DEV_GAMEPAD}, {L"dualsense", OCTANS_DEV_GAMEPAD},
            {L"dualshock", OCTANS_DEV_GAMEPAD}, {L"joy-con", OCTANS_DEV_GAMEPAD},
            {L"joycon", OCTANS_DEV_GAMEPAD}, {L"joystick", OCTANS_DEV_GAMEPAD},
            {L"8bitdo", OCTANS_DEV_GAMEPAD}, {L"gamesir", OCTANS_DEV_GAMEPAD},
            {L"flydigi", OCTANS_DEV_GAMEPAD}, {L"beitong", OCTANS_DEV_GAMEPAD},
            {L"手柄", OCTANS_DEV_GAMEPAD},
            {L"mouse", OCTANS_DEV_MOUSE}, {L"mice", OCTANS_DEV_MOUSE},
            {L"mx master", OCTANS_DEV_MOUSE}, {L"mx anywhere", OCTANS_DEV_MOUSE},
            {L"mx vertical", OCTANS_DEV_MOUSE}, {L"deathadder", OCTANS_DEV_MOUSE},
            {L"viper", OCTANS_DEV_MOUSE}, {L"basilisk", OCTANS_DEV_MOUSE},
            {L"orochi", OCTANS_DEV_MOUSE}, {L"superlight", OCTANS_DEV_MOUSE},
            {L"l8 max", OCTANS_DEV_MOUSE}, {L"m720", OCTANS_DEV_MOUSE},
            {L"triathlon", OCTANS_DEV_MOUSE},
            {L"鼠标", OCTANS_DEV_MOUSE},
            {L"keyboard", OCTANS_DEV_KEYBOARD}, {L"keychron", OCTANS_DEV_KEYBOARD},
            {L"mx keys", OCTANS_DEV_KEYBOARD}, {L"k380", OCTANS_DEV_KEYBOARD},
            {L"k780", OCTANS_DEV_KEYBOARD}, {L"nuphy", OCTANS_DEV_KEYBOARD},
            {L"kzzi", OCTANS_DEV_KEYBOARD}, {L"jamesdonkey", OCTANS_DEV_KEYBOARD},
            {L"hhkb", OCTANS_DEV_KEYBOARD}, {L"键盘", OCTANS_DEV_KEYBOARD},
            {L"speaker", OCTANS_DEV_SPEAKER}, {L"soundlink", OCTANS_DEV_SPEAKER},
            {L"soundbar", OCTANS_DEV_SPEAKER}, {L"音箱", OCTANS_DEV_SPEAKER},
            {L"音响", OCTANS_DEV_SPEAKER},
            {L"stylus", OCTANS_DEV_STYLUS}, {L"pencil", OCTANS_DEV_STYLUS},
            {L"surface pen", OCTANS_DEV_STYLUS}, {L"s pen", OCTANS_DEV_STYLUS},
            {L"触控笔", OCTANS_DEV_STYLUS},
            {L"headset", OCTANS_DEV_HEADSET}, {L"headphone", OCTANS_DEV_HEADSET},
            {L"ikf", OCTANS_DEV_HEADSET}, {L"wh-1000", OCTANS_DEV_HEADSET},
            {L"qc35", OCTANS_DEV_HEADSET}, {L"qc45", OCTANS_DEV_HEADSET},
            {L"arctis", OCTANS_DEV_HEADSET}, {L"barracuda", OCTANS_DEV_HEADSET},
            {L"virtuoso", OCTANS_DEV_HEADSET}, {L"hs80", OCTANS_DEV_HEADSET},
            {L"耳机", OCTANS_DEV_HEADSET},
        };
        for (size_t i = 0; i < sizeof(kKw) / sizeof(kKw[0]); ++i) {
            if (contains_nocase(name, kKw[i].kw)) return (octans_device_kind_t)kKw[i].kind;
        }
    }

    /* 3. Audio profile fallback */
    if (is_handsfree || has_audio_service) {
        return OCTANS_DEV_HEADSET;
    }
    return OCTANS_DEV_OTHER;
}

/* ============================================================================
 * MAC-aggregated PnP enumeration + live connection filtering
 * ============================================================================ */

#define OCTANS_BT_MAX_GROUPS 64

typedef struct bt_pnp_group {
    char mac[16];
    wchar_t root_name[64];
    wchar_t batt_name[64];
    wchar_t batt_inst_id[256];
    int has_battery;
    int battery_val;
    DEVINST classic_mouse_node;
    DEVINST classic_hid_node;
    int has_pnp_conn;
    int pnp_connected;
    int is_ble;
    int is_classic_root;
    int is_ble_root;
    int is_handsfree;
    int has_audio_service;
    uint32_t class_of_device;
    uint32_t container;
} bt_pnp_group_t;

static bt_pnp_group_t *find_or_add_group(bt_pnp_group_t *groups,
                                         size_t *gcount,
                                         const char *mac,
                                         const wchar_t *inst_id) {
    if (mac && mac[0]) {
        for (size_t i = 0; i < *gcount; ++i) {
            if (groups[i].mac[0] && strcmp(groups[i].mac, mac) == 0) {
                return &groups[i];
            }
        }
    } else if (inst_id && inst_id[0]) {
        for (size_t i = 0; i < *gcount; ++i) {
            if (!groups[i].mac[0] && _wcsicmp(groups[i].batt_inst_id, inst_id) == 0) {
                return &groups[i];
            }
        }
    }
    if (*gcount >= OCTANS_BT_MAX_GROUPS) return NULL;
    bt_pnp_group_t *g = &groups[(*gcount)++];
    memset(g, 0, sizeof(*g));
    if (mac && mac[0]) {
        strncpy(g->mac, mac, sizeof(g->mac) - 1);
        g->mac[sizeof(g->mac) - 1] = '\0';
    }
    return g;
}

static void read_devnode_name(HDEVINFO hdev, SP_DEVINFO_DATA *info, wchar_t out[64]) {
    out[0] = L'\0';
    if (!SetupDiGetDeviceRegistryPropertyW(
            hdev, info, SPDRP_FRIENDLYNAME, NULL, (PBYTE)out, 64 * sizeof(wchar_t), NULL) ||
        out[0] == L'\0') {
        SetupDiGetDeviceRegistryPropertyW(
            hdev, info, SPDRP_DEVICEDESC, NULL, (PBYTE)out, 64 * sizeof(wchar_t), NULL);
    }
    out[63] = L'\0';
}

static int find_out_dup(const octans_bt_battery_t *arr,
                        size_t count,
                        const char *mac,
                        const wchar_t *clean_name) {
    for (size_t i = 0; i < count; ++i) {
        if (mac && mac[0] && arr[i].mac[0] && strcmp(arr[i].mac, mac) == 0) return (int)i;
        if (clean_name && clean_name[0] && arr[i].name[0] &&
            _wcsicmp(arr[i].name, clean_name) == 0) {
            return (int)i;
        }
    }
    return -1;
}

static void connection_sources(uint64_t addr, int ble, int ble_root, int classic_root, uint32_t *cod,
                               int *winrt, int *classic) {
    int winrt_conn = -1, classic_conn = -1;
    if (addr != 0) {
        if (ble_root || (ble && !classic_root)) {
            winrt_conn = bt_winrt_query_conn(addr, 1, NULL);
            if (winrt_conn < 0 && classic_root) {
                winrt_conn = bt_winrt_query_conn(addr, 0, cod);
            }
            /* Dual-mode device with both BLE and Classic roots: connected on either counts */
            if (winrt_conn == 0 && classic_root) {
                int cl_w = bt_winrt_query_conn(addr, 0, cod);
                if (cl_w == 1) winrt_conn = 1;
            }
        } else {
            winrt_conn = bt_winrt_query_conn(addr, 0, cod);
            if (winrt_conn < 0 && ble) {
                winrt_conn = bt_winrt_query_conn(addr, 1, NULL);
            }
        }
        if (!ble || classic_root) {
            classic_conn = bt_classic_query_conn(addr, cod);
        }
    }
    *winrt = winrt_conn;
    *classic = classic_conn;
}

int octans_bt_evidence_live(const octans_bt_evidence_t *evidence) {
    if (!evidence) return 0;
    if (evidence->system_fallback && evidence->winrt != 1 && evidence->classic != 1) return 0;
    return octans_bt_is_live_connected(evidence->winrt,evidence->classic,evidence->pnp,evidence->raw);
}

void octans_bt_verify_candidate(octans_bt_battery_t *item, octans_bt_evidence_t *e) {
    connection_sources(parse_mac_u64(item->mac),item->is_ble,e->ble_root,e->classic_root,
                       &item->class_of_device,&e->winrt,&e->classic);
    item->is_connected = octans_bt_evidence_live(e);
    item->battery_percent = item->is_connected && e->raw>=0 && e->raw<=100 ? (int8_t)e->raw : -1;
}

size_t octans_bt_diagnose(octans_bt_battery_t *out, size_t max_count, octans_bt_evidence_t *evidence,
                          const char *target) {
    if (!out || max_count == 0) return 0;

    bt_pnp_group_t *groups = (bt_pnp_group_t *)calloc(OCTANS_BT_MAX_GROUPS, sizeof(*groups));
    if (!groups) return 0;
    size_t gcount = 0;

    struct {
        const GUID *guid;
        const wchar_t *enumerator;
        DWORD flags;
    } passes[4] = {
        {NULL, NULL, DIGCF_ALLCLASSES | DIGCF_PRESENT},
        {NULL, L"BTHENUM", DIGCF_PRESENT},
        {&OCTANS_GUID_DEVCLASS_SYSTEM, NULL, DIGCF_PRESENT},
        {&OCTANS_GUID_DEVCLASS_BLUETOOTH, NULL, DIGCF_PRESENT},
    };

    for (int p = 0; p < 4; ++p) {
        HDEVINFO hdev = SetupDiGetClassDevsW(
            passes[p].guid, passes[p].enumerator, NULL, passes[p].flags);
        if (hdev == INVALID_HANDLE_VALUE) continue;

        SP_DEVINFO_DATA info;
        DWORD idx = 0;
        for (;;) {
            memset(&info, 0, sizeof(info));
            info.cbSize = sizeof(info);
            if (!SetupDiEnumDeviceInfo(hdev, idx, &info)) break;
            ++idx;

            wchar_t inst_id[256];
            inst_id[0] = L'\0';
            if (!SetupDiGetDeviceInstanceIdW(hdev, &info, inst_id, 256, NULL)) continue;
            if (!contains_nocase(inst_id, L"BTH")) continue;

            char mac[16];
            octans_bt_extract_mac(inst_id, mac);

            DEVPROPTYPE ptype = 0;
            uint8_t bat_val = 0;
            DWORD need = 0;
            BOOL has_bat = SetupDiGetDevicePropertyW(
                hdev, &info, &OCTANS_DEVPKEY_BT_BATTERY, &ptype, &bat_val, 1, &need, 0);
            int got_bat = (has_bat && ptype == DEVPROP_TYPE_BYTE) ? 1 : 0;

            /* Skip non-MAC nodes unless they directly carry DEVPKEY_Bluetooth_Battery */
            if (!mac[0] && !got_bat) continue;

            bt_pnp_group_t *g = find_or_add_group(groups, &gcount, mac, inst_id);
            if (!g) continue;
            if (evidence && !g->container) {
                static const DEVPROPKEY key = {
                    {0x8C7ED206,0x3F8A,0x4827,{0xB3,0xAB,0xAE,0x9E,0x1F,0xAE,0xFC,0x6C}},2
                };
                GUID guid = {0};
                DEVPROPTYPE type;
                if (SetupDiGetDevicePropertyW(hdev,&info,&key,&type,(PBYTE)&guid,sizeof(guid),NULL,0) &&
                    type == DEVPROP_TYPE_GUID && guid.Data1) {
                    uint32_t hash = 2166136261u;
                    for (size_t k = 0; k < sizeof(guid); ++k) hash = (hash ^ ((BYTE *)&guid)[k]) * 16777619u;
                    g->container = hash;
                }
            }

            int is_ble_root = (_wcsnicmp(inst_id, L"BTHLE\\DEV_", 10) == 0);
            int is_classic_root = (_wcsnicmp(inst_id, L"BTHENUM\\DEV_", 12) == 0);
            if (_wcsnicmp(inst_id, L"BTHLE", 5) == 0) g->is_ble = 1;
            if (is_ble_root) g->is_ble_root = 1;
            if (is_classic_root) g->is_classic_root = 1;

            if (contains_nocase(inst_id, L"0000110b-") ||
                contains_nocase(inst_id, L"0000111e-") ||
                contains_nocase(inst_id, L"00001108-") ||
                contains_nocase(inst_id, L"00001131-")) {
                g->has_audio_service = 1;
            }

            /* Query DEVPKEY_Aep_IsConnected (DEVPROP_TYPE_BOOLEAN: 0=false, non-zero=true) */
            DEVPROPTYPE ctype = 0;
            uint8_t cval = 0;
            DWORD cneed = 0;
            if (SetupDiGetDevicePropertyW(
                    hdev, &info, &OCTANS_DEVPKEY_AEP_IS_CONNECTED, &ctype, &cval, 1, &cneed, 0) &&
                ctype == DEVPROP_TYPE_BOOLEAN) {
                g->has_pnp_conn = 1;
                if (cval != 0) g->pnp_connected = 1;
            }

            /* Query DEVPKEY_Bluetooth_ClassOfDevice if present */
            if (g->class_of_device == 0u) {
                DEVPROPTYPE cod_type = 0;
                uint32_t cod_val = 0;
                DWORD cod_need = 0;
                if (SetupDiGetDevicePropertyW(
                        hdev, &info, &OCTANS_DEVPKEY_BT_COD, &cod_type,
                        (PBYTE)&cod_val, sizeof(cod_val), &cod_need, 0) &&
                    cod_type == DEVPROP_TYPE_UINT32 && cod_val != 0u) {
                    g->class_of_device = cod_val;
                }
            }

            if ((is_ble_root || is_classic_root) && !g->root_name[0]) {
                wchar_t rname[64];
                read_devnode_name(hdev, &info, rname);
                clean_bt_name(rname);
                if (rname[0]) {
                    wcsncpy(g->root_name, rname, 63);
                    g->root_name[63] = L'\0';
                }
            }

            if (is_classic_root && g->mac[0] && !_wcsicmp(g->root_name,L"BT3.0 Mouse"))
                g->classic_mouse_node = info.DevInst;
            if (classic_hid_service(inst_id) && octans_bt_mouse_property(inst_id, g->mac, 1))
                g->classic_hid_node = info.DevInst;
            if (got_bat) {
                wchar_t bname[64];
                read_devnode_name(hdev, &info, bname);
                if (contains_nocase(bname, L"hands-free") ||
                    contains_nocase(bname, L"handsfree") ||
                    contains_nocase(bname, L"免提")) {
                    g->is_handsfree = 1;
                }
                if (!g->has_battery || (bat_val > 0 && g->battery_val <= 0)) {
                    g->has_battery = 1;
                    g->battery_val = (int)bat_val;
                    wcsncpy(g->batt_inst_id, inst_id, 255);
                    g->batt_inst_id[255] = L'\0';
                    clean_bt_name(bname);
                    if (bname[0]) {
                        wcsncpy(g->batt_name, bname, 63);
                        g->batt_name[63] = L'\0';
                    }
                }
            }
        }
        SetupDiDestroyDeviceInfoList(hdev);
    }

    size_t count = 0;
    for (size_t i = 0; i < gcount && count < max_count; ++i) {
        bt_pnp_group_t *g = &groups[i];
        if (target && strcmp(target, g->mac)) continue;
        /* #251. 主属性缺失或无效时，依次尝试同一 MAC 的经典蓝牙根节点
         * 与 HID 服务节点；回退读数必须由系统确认设备仍在线。 */
        int system_fallback = 0;
        if ((!g->has_battery || g->battery_val <= 0 || g->battery_val > 100) &&
            g->classic_mouse_node) {
            DEVINST nodes[] = {g->classic_mouse_node, g->classic_hid_node};
            for (size_t index = 0; index < ARRAYSIZE(nodes); ++index) {
                if (!nodes[index]) continue;
                int pct = octans_node_battery(nodes[index]);
                wchar_t instance[256];
                if (pct <= 0 || CM_Get_Device_IDW(nodes[index], instance, 256, 0) != CR_SUCCESS ||
                    !octans_bt_mouse_property(instance, g->mac, pct)) continue;
                wcscpy(g->batt_inst_id, instance);
                g->has_battery = 1;
                g->battery_val = pct;
                system_fallback = 1;
                break;
            }
        }
        if (!evidence && (!g->has_battery || g->battery_val <= 0)) continue;

        int pnp_conn = g->has_pnp_conn ? (g->pnp_connected ? 1 : 0) : -1;
        int winrt_conn = -1;
        int classic_conn = -1;

        uint64_t addr = evidence && !target ? 0 : parse_mac_u64(g->mac);
        connection_sources(addr,g->is_ble,g->is_ble_root,g->is_classic_root,&g->class_of_device,
                           &winrt_conn,&classic_conn);
        octans_bt_evidence_t status = {winrt_conn, classic_conn, pnp_conn,
            g->has_battery ? g->battery_val : -1, g->container,
            g->is_ble_root, g->is_classic_root, system_fallback};
        int live = octans_bt_evidence_live(&status);
        if (!live && !evidence) continue;

        const wchar_t *display_name = g->root_name[0]
            ? g->root_name
            : (g->batt_name[0] ? g->batt_name : L"Bluetooth Device");

        if (!evidence && find_out_dup(out, count, g->mac, display_name) >= 0) continue;

        octans_bt_battery_t item;
        memset(&item, 0, sizeof(item));
        wcsncpy(item.instance_id, g->batt_inst_id, 255);
        item.instance_id[255] = L'\0';
        strncpy(item.mac, g->mac, sizeof(item.mac) - 1);
        item.mac[sizeof(item.mac) - 1] = '\0';
        wcsncpy(item.name, display_name, 63);
        item.name[63] = L'\0';
        item.has_property = g->has_battery;
        item.is_handsfree = g->is_handsfree;
        item.is_connected = live;
        item.is_ble = g->is_ble;
        item.has_audio_service = g->has_audio_service;
        item.class_of_device = g->class_of_device;
        item.battery_percent = (int8_t)(g->battery_val <= 100 ? g->battery_val : 100);

        if (evidence) {
            evidence[count] = status;
            if (!live) item.battery_percent = -1;
        }
        out[count++] = item;
    }

    free(groups);
    return count;
}

size_t octans_bt_enumerate(octans_bt_battery_t *out, size_t max_count) {
    return octans_bt_diagnose(out, max_count, NULL, NULL);
}
