// ABOUTME: Decides the level of the backlight from the time without input: Dim, then Doze.
// ABOUTME: Pure logic with no I/O. The power manager asks it on the UI task.
#pragma once

#include <cstdint>

// Dim and Doze (issue #38). The device stays awake: a key or a touch gives the level of the
// user back at once. The automatic sleep comes after its own time.
//
// - Less than 1 minute without input: the level of the user.
// - From 1 minute: Dim, 30 percent of the level of the user and 5 percent at the least.
// - From 3 minutes: Doze, the backlight is off.
// - During a send, an export, or a format of the card: the level of the user, because the
//   screen shows the progress.
//
// Dim is never above the level of the user: a level of 3 stays 3, and a level of 0 stays 0.
class BacklightPolicy {
public:
    // Dim starts after this time without input
    static constexpr int64_t kDimAfterMs = 60 * 1000;
    // Doze starts after this time without input
    static constexpr int64_t kDozeAfterMs = 3 * 60 * 1000;
    static constexpr int kDimPercent = 30;
    static constexpr int kDimFloorPercent = 5;

    // The level of the backlight after `idle_ms` without input, from the level of the user
    // (`user_percent`, 0 to 100). With `enabled` false, the result is the level of the user.
    // `work_on_screen` is true while work shows its progress on the screen (a send, an export,
    // or a format of the card): the result is the level of the user then.
    static int targetPercent(int user_percent, int64_t idle_ms, bool enabled,
                             bool work_on_screen);
};
