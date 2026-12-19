#pragma once

#include <cstdint>

// Auto-repeat of a held key. The user holds a key: after a delay, the key repeats at a
// fixed period until the user releases it.
// The class has logic only; it does no I/O and it starts no timer. Call `poll()` from the
// task that also sends the key events. Thus all callbacks come from one task.
class KeyRepeater {
public:
    static constexpr int64_t kDelayUs = 500 * 1000;   // The repeat starts 0.5 s after the press
    static constexpr int64_t kPeriodUs = 35 * 1000;   // Then one repeat every 35 ms

    // Forgets the key. The class sends no more repeats.
    void reset();

    // Call the function for each key press and release, in order. `repeats` is false for a
    // key that does not repeat (Space, Esc, function keys). Only a key that repeats while
    // it is held becomes the active key. `now_us` is the time of the event.
    void onKey(bool pressed, uint8_t usage, bool repeats, int64_t now_us);

    // The key that repeats when the user holds it, or 0
    uint8_t activeUsage() const { return usage_; }

    // Returns true when a repeat is due. Call the function often. `now_us` is a monotonic
    // time, for example the result of `esp_timer_get_time()`.
    bool poll(int64_t now_us);

private:
    uint8_t usage_ = 0;
    int64_t press_time_us_ = 0;
    int64_t last_repeat_us_ = 0;
};
