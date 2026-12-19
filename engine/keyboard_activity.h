#ifndef OCTANS_KEYBOARD_ACTIVITY_H
#define OCTANS_KEYBOARD_ACTIVITY_H

#include <stdint.h>

/**
 * Listen for raw keyboard input (usage page 0x01, usage 0x06) once per process.
 *
 * Only the source receiver's vid:pid and the moment of the last key are kept: the report
 * body is never inspected or stored, and RIDEV_NOLEGACY is deliberately not set so system
 * input is untouched. Returns 1 when the listener is live, 0 when it is unavailable.
 */
int octans_kbd_activity_start(void);

/** Record that vid:pid sent a key at now_ms (same clock as decide calls; used by tests). */
void octans_kbd_activity_note(uint32_t vid, uint32_t pid, uint64_t now_ms);

/** 1 when vid:pid sent a key within window_ms before now_ms. */
int octans_kbd_activity_recent(uint32_t vid, uint32_t pid, uint64_t now_ms, uint32_t window_ms);

#endif