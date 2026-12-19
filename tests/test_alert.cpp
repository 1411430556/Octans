#include "ui_alert.h"
#include <stdio.h>

using octans_ui::AlertDelivery;

static int checks;
#define CHECK(x) do { ++checks; if (!(x)) { fprintf(stderr, "alert: %s\n", #x); return 1; } } while (0)

int main() {
    AlertDelivery batch[3] = {};
    for (auto &device : batch) CHECK(device.Ready(0));
    // Only two names fit. Shell accepting a request is not proof of display.
    for (int i = 0; i < 2; ++i) batch[i].Submit(51, 10);
    CHECK(!batch[0].alerted);
    CHECK(!batch[0].Ready(60009));
    CHECK(batch[2].Ready(11));
    for (auto &device : batch) device.Displayed(51);
    CHECK(batch[0].alerted && batch[1].alerted);
    CHECK(!batch[2].alerted);
    CHECK(!batch[0].Ready(999999));
    // Recovery while pending cancels the old request, even if the slot is reused.
    batch[1] = {};
    batch[1].Displayed(51);
    CHECK(batch[1].Ready(100));
    batch[1].Submit(52, 100);
    batch[1].Displayed(51);
    CHECK(!batch[1].alerted);
    batch[1].Displayed(52);
    CHECK(batch[1].alerted);
    // Silent rejection, timeout or quiet hours: two retries, then wait for reset.
    batch[2].Submit(53, 0);
    CHECK(batch[2].Ready(60000));
    batch[2].Submit(54, 60000);
    CHECK(batch[2].Ready(120000));
    batch[2].Submit(55, 120000);
    CHECK(!batch[2].Ready(999999));
    batch[2] = {};
    CHECK(batch[2].Ready(0));
    // A delayed Shell callback inside the recovery band belongs to this cycle.
    AlertDelivery cycle = {};
    cycle.Submit(71, 100);
    CHECK(cycle.Active(true, false, true, false, 12, 15));
    cycle.Displayed(71);
    CHECK(!cycle.Ready(61000));
    CHECK(!cycle.Active(true, false, true, false, 15, 15));
    CHECK(cycle.Ready(61000));
    cycle.Submit(72, 62000);
    CHECK(!cycle.Active(true, false, true, true, 4, 15));
    CHECK(!cycle.Active(true, false, false, false, -1, 15));
    CHECK(!cycle.Active(true, true, false, true, 100, 15));
    CHECK(cycle.attempts == 1 && cycle.request == 72);
    CHECK(!cycle.Active(true, true, false, false, 7, 15));
    cycle.Displayed(72);
    CHECK(cycle.Ready(63000));
    cycle.Submit(73, 64000);
    CHECK(!cycle.Active(false, false, true, false, 7, 15));
    CHECK(cycle.Ready(64001));
    printf("Low battery: %d checks passed\n", checks);
    return 0;
}
