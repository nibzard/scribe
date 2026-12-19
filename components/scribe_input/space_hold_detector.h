#pragma once

#include "key_event.h"
#include <atomic>
#include <cstdint>
#include <functional>
#include <esp_timer.h>

// Space hold detector - detects when Space is held for 1 second to toggle HUD
// Based on SPECS.md: "Hold Space for 1 second (recommended)" to invoke HUD
//
// The UI task calls `processEvent`. The timer task runs the hold timer. One atomic state
// makes the decision between a tap and a hold: the first of the two tasks that changes the
// state decides. A release at the same moment as the end of the hold time gives one result,
// not two.

class SpaceHoldDetector {
public:
    using HUDCallback = std::function<void()>;
    using TapCallback = std::function<void()>;

    SpaceHoldDetector();
    ~SpaceHoldDetector();

    // Initialize detector
    void init();

    // Process a Space key event. The function returns true when the detector used the
    // event: a tap calls the tap callback at once, and a hold calls the HUD callback from
    // the timer task. Call the function on the UI task.
    bool processEvent(const KeyEvent& event);

    // True after a press of Space that the detector did not use for a result. The UI task
    // gives the release of that key to the detector, also when the editor is not active.
    bool waitingForRelease() const { return state_.load() != kIdle; }

    // The callback runs in the timer task when the user holds Space for the hold time. It
    // must not call LVGL: send an event to the UI task.
    void setHUDCallback(HUDCallback cb) { hud_cb_ = std::move(cb); }
    // The callback runs on the UI task when the user releases Space before the hold time
    void setTapCallback(TapCallback cb) { tap_cb_ = std::move(cb); }

private:
    static constexpr int64_t kHoldDurationUs = 1000 * 1000;  // 1 second hold

    // The state of the Space key
    enum State : uint8_t {
        kIdle = 0,         // Space is up
        kPressed = 1,      // Space is down, and the hold time did not end
        kHoldExpired = 2,  // Space is down, and the hold time ended: the HUD callback ran
    };

    HUDCallback hud_cb_;
    TapCallback tap_cb_;

    // The timer task and the UI task read and write these values.
    std::atomic<uint8_t> state_{kIdle};
    std::atomic<int64_t> hold_deadline_us_{0};
    esp_timer_handle_t hold_timer_ = nullptr;

    // Timer callback. It runs on the timer task.
    static void holdTimerCallback(void* arg);

    // Start hold timer
    void startHoldTimer();

    // Stop hold timer
    void stopHoldTimer();
};
