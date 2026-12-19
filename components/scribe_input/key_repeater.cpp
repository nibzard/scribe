#include "key_repeater.h"

void KeyRepeater::reset() {
    usage_ = 0;
}

void KeyRepeater::onKey(bool pressed, uint8_t usage, bool repeats, int64_t now_us) {
    if (usage == 0) {
        return;
    }
    if (pressed) {
        if (repeats) {
            // The last key that the user pressed repeats.
            usage_ = usage;
            press_time_us_ = now_us;
            last_repeat_us_ = now_us;
        }
        return;
    }
    if (usage_ == usage) {
        usage_ = 0;
    }
}

bool KeyRepeater::poll(int64_t now_us) {
    if (usage_ == 0) {
        return false;
    }
    const int64_t since_press = now_us - press_time_us_;
    const int64_t since_repeat = now_us - last_repeat_us_;
    if (since_press < kDelayUs || since_repeat < kPeriodUs) {
        return false;
    }
    last_repeat_us_ = now_us;
    return true;
}
