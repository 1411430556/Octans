#ifndef OCTANS_BLUETOOTH_H
#define OCTANS_BLUETOOTH_H

#include <stddef.h>
#include <stdint.h>

#include "octans_core.h"

#ifdef __cplusplus
extern "C" {
#endif

#define OCTANS_MAX_BT_DEVICES 32

typedef struct octans_bt_battery {
    wchar_t name[64];
    wchar_t instance_id[256]; /**< Full PnP instance id; BTHENUM service nodes exceed 128 chars. */
    char mac[16];             /**< Normalized 12-hex lowercase BT/BLE address if parsed */
    int8_t battery_percent;   /**< 0..100, or -1 if absent/zero */
    int has_property;
    int is_handsfree;
    int is_connected;         /**< 1=connected, 0=disconnected, -1=unknown */
    int is_ble;               /**< 1 if BTHLE/BTHLEDEVICE node */
    int has_audio_service;    /**< 1 if A2DP/HFP/HSP audio profile UUID seen */
    uint32_t class_of_device; /**< Classic BT 24-bit Class of Device if known */
} octans_bt_battery_t;

/** Extract normalized 12-hex Bluetooth MAC address from a Windows PnP instance ID. */
int octans_bt_extract_mac(const wchar_t *inst_id, char out_mac[16]);

int octans_bt_mouse_property(const wchar_t *instance, const char *mac, int pct);

/**
 * Pure decision helper: whether a Bluetooth battery reading belongs to a live
 * connected device (filters stale Windows-cached battery on disconnected BLE/BT devices).
 * winrt_conn / classic_conn / pnp_conn: 1=connected, 0=disconnected, -1=unknown.
 */
int octans_bt_is_live_connected(int winrt_conn,
                                int classic_conn,
                                int pnp_conn,
                                int battery_val);

/**
 * Three-source live connection check (WinRT + Classic bthprops + PnP) for a known
 * 48-bit Bluetooth address. Conservative: returns 0 when all three sources are unknown.
 */
int octans_bt_query_addr_connected(uint64_t addr, int pnp_conn);

/**
 * Infer peripheral category (gamepad / mouse / keyboard / earbuds / headset / speaker / stylus)
 * from Bluetooth Class of Device, audio profile flags, and device name.
 */
octans_device_kind_t octans_bt_infer_kind(const wchar_t *name,
                                          uint32_t class_of_device,
                                          int is_handsfree,
                                          int has_audio_service);

/**
 * Enumerate currently connected Windows Bluetooth devices with DEVPKEY_Bluetooth_Battery
 * ({104EA319-6EE2-4701-BD47-8DDBF425BBE5}, pid=2). Zero-write read-only.
 */
size_t octans_bt_enumerate(octans_bt_battery_t *out, size_t max_count);

typedef struct octans_bt_evidence {
    int winrt, classic, pnp, raw;
    uint32_t container;
    int ble_root, classic_root;
    int system_fallback;
} octans_bt_evidence_t;
int octans_bt_evidence_live(const octans_bt_evidence_t *evidence);
/* Verify one diagnostic candidate without repeating the system-wide PnP passes. */
void octans_bt_verify_candidate(octans_bt_battery_t *item, octans_bt_evidence_t *evidence);
/* With evidence, NULL target lists metadata only. Never start a lookup for unrelated peers. */
size_t octans_bt_diagnose(octans_bt_battery_t *out, size_t max_count, octans_bt_evidence_t *evidence,
                          const char *target);

#ifdef __cplusplus
}
#endif

#endif /* OCTANS_BLUETOOTH_H */
