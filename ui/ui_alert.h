#ifndef OCTANS_UI_ALERT_H
#define OCTANS_UI_ALERT_H

#include <stdint.h>

namespace octans_ui {

/* Evaluated on existing snapshots only. Quiet time, Shell rejection and
 * missing callbacks share the same budget within a low battery cycle. */
struct AlertDelivery {
    uint64_t retry_after;
    uint32_t request;
    uint8_t attempts;
    bool alerted;

    bool Ready(uint64_t now) const {
        return !alerted && attempts < 3 && now >= retry_after;
    }
    void Submit(uint32_t uid, uint64_t now) {
        request = uid;
        ++attempts;
        retry_after = now + 60000u;
    }
    void Displayed(uint32_t uid) {
        if (uid && uid == request) alerted = true;
    }
};

} /* namespace octans_ui */
#endif
