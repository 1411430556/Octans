#pragma once
#include "../include/octans_capture.h"
#include "../core/hid_enum.h"

DWORD WINAPI octans_capture_run(void *arg);
int octans_capture_data_page(unsigned page);

int octans_capture_groups(octans_target_t *out, const octans_hid_info_t *hid,
                          const octans_hid_topology_t *topo, size_t n, const octans_diag_request_t *req);
int octans_capture_match(const octans_target_t *choices, int n, int category, int conn,
                         const octans_target_t *previous, int previous_n, const octans_target_t *wireless);

int octans_capture_reconnect(const octans_target_t *baseline, int n, const octans_target_t *now, int count,
                             int category, int conn, unsigned char *absent, int *removed, int *arrived);

/* Packet history and replay use the same lossless formatter. */
typedef struct octans_packet {
    struct octans_packet *next;
    size_t size;
    unsigned count;
    ULONGLONG first, last;
    unsigned char rid, source;
    unsigned char bytes[];
} octans_packet_t;
int octans_capture_packet(octans_packet_t **list, int source, const unsigned char *data,
                          size_t size, ULONGLONG ms, char *line, size_t cap);
void octans_capture_free_packets(octans_packet_t **list);
