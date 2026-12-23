// ABOUTME: Decides the level of the backlight from the time without input: Dim, then Doze.
// ABOUTME: Pure logic with no I/O. The power manager asks it on the UI task.
#include "backlight_policy.h"

int BacklightPolicy::targetPercent(int user_percent, int64_t idle_ms, bool enabled) {
    if (!enabled || idle_ms < kDimAfterMs) {
        return user_percent;
    }
    if (idle_ms >= kDozeAfterMs) {
        return 0;
    }
    int dim = user_percent * kDimPercent / 100;
    if (dim < kDimFloorPercent) {
        dim = kDimFloorPercent;
    }
    // A level of the user below 5 stays at that level.
    return dim > user_percent ? user_percent : dim;
}
