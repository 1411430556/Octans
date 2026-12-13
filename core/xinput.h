#ifndef OCTANS_XINPUT_H
#define OCTANS_XINPUT_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define OCTANS_MAX_XINPUT_SLOTS 4

typedef struct octans_pad_report {
    int percent, status, wireless;
} octans_pad_report_t;

int octans_pad_level(int status, int full, int remaining, int has_rate);
int octans_pad_report(uint16_t vid, uint16_t pid, octans_pad_report_t *out);

typedef struct octans_xinput_battery {
    uint8_t slot;
    uint8_t battery_type;
    int8_t battery_percent; /**< 0..100, or -1 if unsupported/disconnected */
    int is_wired;
} octans_xinput_battery_t;

/** Pure battery type/level mapper (unit-testable without hardware). */
int octans_xinput_map_battery(uint8_t type, uint8_t level, int *out_pct, int *out_wired);

/**
 * Dynamically load xinput1_4.dll / xinput9_1_0.dll and query slots 0..3.
 * Returns count of active wireless/wired controllers with battery info.
 */
size_t octans_xinput_enumerate(octans_xinput_battery_t *out, size_t max_count);
size_t octans_xinput_enumerate_except(octans_xinput_battery_t *out, size_t max_count, unsigned skip_slots);

#ifdef __cplusplus
}
#endif

#endif /* OCTANS_XINPUT_H */
