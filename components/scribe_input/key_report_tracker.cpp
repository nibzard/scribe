#include "key_report_tracker.h"

void KeyReportTracker::reset() {
    for (uint8_t& key : held_) {
        key = 0;
    }
    last_pressed_ = 0;
}

bool KeyReportTracker::process(const uint8_t* report, size_t len) {
    // Standard boot protocol keyboard report:
    // Byte 0: modifier bits (Ctrl, Shift, Alt, GUI)
    // Byte 1: reserved
    // Bytes 2-7: up to 6 simultaneous keycodes
    if (!report || len < 8) {
        return false;
    }
    const uint8_t modifiers = report[0];
    const uint8_t* keys = report + 2;

    for (int i = 0; i < 6; i++) {
        if (keys[i] >= HidUsage::kErrorRollOver && keys[i] <= 0x03) {
            // The report is not valid. The state of the keys does not change.
            return false;
        }
    }

    // Release events for the keys that are no longer in the report
    for (int i = 0; i < 6; i++) {
        const uint8_t usage = held_[i];
        if (usage == 0) {
            continue;
        }
        bool still_pressed = false;
        for (int j = 0; j < 6; j++) {
            if (keys[j] == usage) {
                still_pressed = true;
                break;
            }
        }
        if (!still_pressed) {
            held_[i] = 0;
            if (usage == last_pressed_) {
                last_pressed_ = 0;
            }
            emit(usage, false, modifiers);
        }
    }

    // Press events for the keys that are new in the report
    for (int i = 0; i < 6; i++) {
        const uint8_t usage = keys[i];
        if (usage == 0) {
            continue;
        }
        bool was_pressed = false;
        for (int j = 0; j < 6; j++) {
            if (held_[j] == usage) {
                was_pressed = true;
                break;
            }
        }
        if (!was_pressed) {
            for (int j = 0; j < 6; j++) {
                if (held_[j] == 0) {
                    held_[j] = usage;
                    break;
                }
            }
            last_pressed_ = usage;
            emit(usage, true, modifiers);
        }
    }

    return true;
}
