// Standalone layout check linked against the built UI archive. No windows or config writes.
#include "../ui/ui_settings_dlg.cpp"
#include <cstdio>

int main() {
    using namespace octans_ui;
    int checked = 0;
    for (int device = 0; device < 2; ++device) {
        for (int mode = 0; mode <= 2; ++mode) {
            for (int flags = 0; flags < 32; ++flags) {
                SettingsState s{};
                if (device) s.id[0] = 'a';
                s.width_scale = 1.f;
                s.prefs.display_mode = static_cast<BatteryDisplayMode>(mode);
                s.expanded = mode ? 1.f : 0.f;
                s.nebula_pos = (flags & 2) != 0;
                s.numbers_pos = (flags & 4) != 0;
                s.background_pos = (flags & 8) != 0;
                s.fixed_pos = (flags & 16) != 0;
                LayoutSettings(s, flags & 1 ? 600.f : 1080.f);
                const auto &r = s.rc_sleep;
                int hit = HitTestSettings(s, (r.left + r.right) / 2, (r.top + r.bottom) / 2);
                if (device ? hit == SET_HIT_HIDE_SLEEPING :
                    (hit != SET_HIT_HIDE_SLEEPING || r.bottom - r.top < 28 ||
                     r.top < s.rc_display_mode.bottom || r.bottom > s.rc_details.top)) return 1;
                if (s.rc_details.bottom > s.rc_poll_interval.top ||
                    s.rc_poll_interval.bottom >= s.logical_h) return 2;
                ++checked;
            }
        }
    }
    printf("Settings layout: %d checks passed\n", checked);
}
