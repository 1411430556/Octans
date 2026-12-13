#pragma once
#include "../include/octans_capture.h"

DWORD WINAPI octans_capture_run(void *arg);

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
