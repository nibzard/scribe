// ABOUTME: Key path of one keyboard without a transport: tracker, layout mapper, and repeat.
// ABOUTME: A boot protocol report goes in, KeyEvent values come out through the callback.
#pragma once

#include "key_event.h"
#include "key_report_tracker.h"
#include "key_repeater.h"
#include "keymap.h"
#include <cstddef>
#include <cstdint>
#include <functional>

// The callback of a key event. A transport calls it from its own task. The type is not
// `KeyReportTracker::KeyCallback`, which has the usage, the state, and the modifiers.
using KeyCallback = std::function<void(const KeyEvent&)>;

// The keys of one keyboard, from the report to the event. Each keyboard transport (USB,
// Bluetooth) owns one pipeline, thus each keyboard has its own Caps Lock and dead key state.
// A key that the user holds repeats (see KeyRepeater). The Space key does not repeat,
// because the user holds it to show the HUD.
// The class has logic only; it does no I/O and it starts no timer. The task of the
// transport calls `ingestReport` and `pollRepeat`, thus the callback comes from one task.
class KeyPipeline {
public:
    KeyPipeline();

    // Register the callback for the key events
    void setCallback(KeyCallback callback) { callback_ = std::move(callback); }

    // Gives one report of the boot protocol to the keys. The report has 8 bytes or more:
    // byte 0 has the modifiers, bytes 2 to 7 have the keys. `now_us` is the time of the
    // report. The function returns false when the report is too short, or when the keyboard
    // cannot report its keys (ErrorRollOver). The state does not change then.
    bool ingestReport(const uint8_t* report, size_t len, int64_t now_us);

    // Sends the next repeat event when the repeat time is over. Call the function every
    // 10 ms. `now_us` is a monotonic time, for example the result of `esp_timer_get_time()`.
    bool repeatActive() const { return repeater_.activeUsage() != 0; }
    void pollRepeat(int64_t now_us);

    // A new keyboard starts without held keys, without Caps Lock, and without a dead key.
    // The class sends no more events until the next report. Call the function when a
    // keyboard disconnects.
    void reset();

private:
    // Makes the event for a key and sends it to the callback.
    void handleKey(uint8_t usage, bool pressed, uint8_t modifiers);

    KeyCallback callback_;
    KeyReportTracker tracker_;
    KeyTextMapper mapper_;
    KeyRepeater repeater_;
    uint8_t repeat_usage_ = 0;            // The key that repeats, or 0
    uint8_t repeat_press_modifiers_ = 0;  // Modifiers at the press of that key
    uint8_t repeat_modifiers_ = 0;        // Modifiers now
    char repeat_text_[5] = {};            // Text of the press of that key
    int64_t now_us_ = 0;                  // The time of the report that runs
};
