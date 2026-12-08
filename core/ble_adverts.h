#ifndef OCTANS_BLE_ADVERTS_H
#define OCTANS_BLE_ADVERTS_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file ble_adverts.h
 * @brief Read-only BLE advertisement listener for Apple Continuity proximity messages.
 *
 * The listener starts a Windows.Devices.Bluetooth.Advertisement.BluetoothLEAdvertisementWatcher
 * through the dynamically resolved WinRT activation APIs in combase.dll, so the build keeps zero
 * static WinRT imports. It never connects, pairs, writes, or issues GATT requests: only passive
 * scan reports are decoded. Callers keep the device awake policy: the watcher is started only
 * while an Apple audio device is present, and stopped again as soon as none is.
 */

#define OCTANS_BLE_MAX_ADVERTS 64

/** One decoded Apple proximity-pairing advertisement (company id 0x004C, message type 0x07). */
typedef struct octans_ble_apple_adv {
    uint64_t addr;       /**< Rotating BLE address of this advertisement (not a stable identity). */
    uint64_t tick_ms;    /**< GetTickCount64() when it was received. */
    int16_t rssi;        /**< RawSignalStrengthInDBm. */
    uint16_t model;      /**< Apple audio product id, 0x20xx. */
    uint8_t single;      /**< 1 = single-battery model (AirPods Max / Beats over-ear). */
    uint8_t left_broadcasts; /**< 1 = the low nibble of byte 6 belongs to the left bud. */
    int8_t left;         /**< 0/10/.../100, or -1 when unknown/not broadcast. */
    int8_t right;        /**< 0/10/.../100, or -1 when unknown/not broadcast. */
    int8_t box;          /**< Charging case percent, or -1 when unknown. */
    uint8_t left_charging;
    uint8_t right_charging;
    uint8_t box_charging;
    uint8_t pad;
    uint8_t raw[27];       /**< The proximity TLV as received, for diagnostics. */
    uint8_t raw_len;       /**< Bytes stored in @ref raw. */
    uint8_t raw_pad[6];
} octans_ble_apple_adv_t;

/**
 * Decode one manufacturer-specific data block (company id already stripped).
 * Returns 1 on a valid proximity message carrying at least one battery level.
 * Pure function: no WinRT, safe for unit tests.
 */
int octans_ble_parse_apple(const uint8_t *data, size_t len, octans_ble_apple_adv_t *out);

/**
 * 1 when the Apple product id is a single-battery model (over-ear / neckband), which must not be
 * decoded as dual-bud or the unused side would always report 0%.
 */
int octans_ble_apple_is_single(uint16_t model);

/**
 * Start the passive watcher (idempotent). Returns 0 on success, negative when the WinRT
 * activation or radio is unavailable. Repeated calls retry a previously failed start.
 */
int octans_ble_start(void);

/** 1 while the watcher is actively Started (status == 1). */
int octans_ble_active(void);

/** Pure helper: 1 only when WinRT BluetoothLEAdvertisementWatcherStatus == Started (1). */
int octans_ble_watcher_status_is_running(int status);

/** Stop and release the watcher; safe to call when never started. */
void octans_ble_stop(void);

/** Copy the current advertisement cache, newest entries first. Returns the copied count. */
size_t octans_ble_snapshot(octans_ble_apple_adv_t *out, size_t max_count);

/** Diagnostic counters: total BLE reports seen / Apple reports decoded. */
uint32_t octans_ble_total_reports(void);
uint32_t octans_ble_apple_reports(void);

/** Last watcher start HRESULT, for CLI diagnostics (0 when it never failed). */
long octans_ble_last_error(void);

#ifdef __cplusplus
}
#endif

#endif /* OCTANS_BLE_ADVERTS_H */
