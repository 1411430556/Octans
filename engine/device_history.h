#ifndef OCTANS_DEVICE_HISTORY_H
#define OCTANS_DEVICE_HISTORY_H

#include "../core/hid_enum.h"
#include "prototable.h"

/* Local hints, never commands, battery levels or indices into an older build. */
typedef struct {
    uint64_t device;
    uint64_t route;
    uint64_t view;
} octans_route_t;

typedef struct {
    octans_route_t entries[64];
    uint64_t pending[64]; /* Not persisted. A replacement needs two clean rounds. */
    uint64_t active;
    int dirty;
} octans_device_history_t;

void octans_history_load(octans_device_history_t *history, const wchar_t *ini);
int octans_history_save(const octans_device_history_t *history, const wchar_t *ini);
int octans_reading_is_live(const octans_proto_reading_t *r);

/* A nonzero result is a one-based index into the CURRENT table, valid only
 * for this enumeration. It can change ordering within a pass, never eligibility. */
uint16_t octans_history_preferred(const octans_device_history_t *history,
                                  const octans_hid_info_t *all, size_t count, size_t i,
                                  const proto_entry_t *table, size_t rows);
uint64_t octans_history_view(const char *id);
uint64_t octans_group_signature(const octans_hid_info_t *all, size_t count, size_t i);
void octans_history_begin(octans_device_history_t *history,
                          const octans_hid_info_t *all, size_t count);
uint64_t octans_history_lookup(const octans_device_history_t *history,
                               const octans_hid_info_t *all, size_t count, size_t i);
int octans_history_learn(octans_device_history_t *history,
                         const octans_hid_info_t *all, size_t count, size_t i,
                         const proto_entry_t *entry, uint64_t view);

#endif
