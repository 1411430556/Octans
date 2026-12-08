#ifndef OCTANS_AIRPODS_H
#define OCTANS_AIRPODS_H

#include <stddef.h>
#include <stdint.h>

#include "../core/ble_adverts.h"
#include "frame.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file airpods.h
 * @brief Apple AirPods / Beats battery path.
 *
 * Windows exposes at most one coarse DEVPKEY_Bluetooth_Battery value for Apple audio devices, and
 * usually none at all, so the real levels are read from the cleartext Apple Continuity proximity
 * advertisement the earbuds broadcast themselves. One merged card is produced per paired unit:
 *
 *   main level  = lower of the two discharging buds (Apple's own convention), else the charging
 *                 bud or the case when both buds sit in the case
 *   name        = the Windows pairing name (e.g. "AirPods 4")
 *   detail      = left / right / case levels for the card sub-label
 *
 * The card reuses the same "bt:<mac>" identity as the Windows Bluetooth path, so an Apple device
 * never appears twice and the advertisement-based reading wins on priority.
 */

/** One paired Apple audio unit discovered through PnP. */
typedef struct octans_apple_unit {
    uint16_t pid;          /**< Apple audio product id (0x20xx), 0 when unknown. */
    uint64_t addr;         /**< Classic Bluetooth address, 0 when unknown. */
    wchar_t name[64];      /**< Friendly name from the pairing record. */
    int connected;         /**< 1 when a radio/profile node reports connected. */
    int present;           /**< 1 when the unit still has PnP nodes. */
} octans_apple_unit_t;

/**
 * Pick the best advertisement for one paired unit.
 * AirPods rotate their BLE address every couple of seconds and neighbours may broadcast the same
 * model, so a fresh 10 s RSSI competition window arbitrates, and each missing bud/case field is
 * filled from a close-in-time, close-in-RSSI sibling report.
 * Returns 1 when a usable advertisement was found.
 */
int octans_apple_pick_best(const octans_ble_apple_adv_t *adverts,
                           size_t count,
                           uint16_t pid,
                           int connected,
                           uint64_t now_ms,
                           octans_ble_apple_adv_t *best);

/** Display name for an Apple audio product id, or NULL when unknown. */
const wchar_t *octans_apple_model_name(uint16_t pid);

/**
 * Enumerate paired Apple audio units (AirPods / Beats) through SetupDi.
 * Returns the number written; entries are ordered connected-first.
 */
size_t octans_apple_enumerate_units(octans_apple_unit_t *out, size_t max_count);

/** 1 when 2+ live-connected paired units share the same non-zero Apple product id. */
int octans_apple_unit_pid_is_ambiguous(const octans_apple_unit_t *units,
                                       size_t count,
                                       uint16_t pid);

/**
 * Produce merged readings for all Apple audio units that currently broadcast.
 * Starts the passive watcher on first use and stops it again when no unit is present, so no
 * background scanning happens on machines without an Apple audio device.
 */
size_t octans_airpods_poll(octans_proto_reading_t *out, size_t max_count, uint64_t now_ms);

#ifdef __cplusplus
}
#endif

#endif /* OCTANS_AIRPODS_H */
