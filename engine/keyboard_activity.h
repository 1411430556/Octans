#ifndef OCTANS_KEYBOARD_ACTIVITY_H
#define OCTANS_KEYBOARD_ACTIVITY_H

#include <windows.h>
#include "../core/hid_enum.h"

/* The app owns the message window. Only the enumeration worker changes the
 * watch list. Paths identify physical keyboards sharing a receiver VID/PID. */
void octans_kbd_activity_attach(HWND window);
void octans_kbd_activity_sync(const octans_hid_info_t *all, size_t count, const uint8_t *added);
void octans_kbd_activity_input(HRAWINPUT input);
void octans_kbd_activity_forget_handle(void);
void octans_kbd_activity_note(uint64_t path_key, uint64_t now_ms);
int octans_kbd_activity_quiet(const char *group, uint64_t now_ms);

#endif
