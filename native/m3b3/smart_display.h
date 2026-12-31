#pragma once
#include <stdint.h>

#define SMART_REMOTE_PULSE "/data/viceFx/ps5-framegen-logs/remote-active.txt"

#ifdef __cplusplus
enum SmartDisplay { SMART_AUTO, SMART_LOCAL, SMART_REMOTE, SMART_MANUAL };

static inline SmartDisplay smart_choice(bool manual, bool local, bool remote)
{
    return manual ? SMART_MANUAL : local ? SMART_LOCAL : remote ? SMART_REMOTE : SMART_AUTO;
}

// Only a changing signal counts. A leftover marker from another launch cannot
// select Remote Play. Four missed polls let a stopped launcher fall back to HDMI.
struct SmartPulse
{
    uint64_t version = 0, last_ms = 0;
    bool active = false;

    bool update(uint64_t current, uint64_t now_ms)
    {
        if (!current)
            active = false;
        else if (version && current != version)
            active = true, last_ms = now_ms;
        else if (active && now_ms - last_ms >= 8000)
            active = false;
        version = current;
        return active;
    }
};

static inline bool smart_high_refresh(SmartDisplay choice, bool remote, bool measured, double hz)
{
    // An HDMI capability report alone cannot tell us whether the mode switch succeeded.
    return (choice == SMART_LOCAL || (choice == SMART_AUTO && !remote)) &&
           measured && hz > 115.0 && hz < 125.0;
}
#endif
