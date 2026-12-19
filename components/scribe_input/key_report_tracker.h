#pragma once

#include <cstdint>
#include <functional>
#include <utility>

// USB HID usage IDs that the keyboard logic needs
namespace HidUsage {
constexpr uint8_t kErrorRollOver = 0x01;  // 0x01 to 0x03: the keyboard cannot report its keys
constexpr uint8_t kSpace = 0x2C;
constexpr uint8_t kCapsLock = 0x39;
constexpr uint8_t kFirstModifier = 0xE0;
constexpr uint8_t kNumLock = 0x53;
}  // namespace HidUsage

// The keys of one USB HID boot protocol keyboard. The class compares each report with the
// report before it. It reports each key press and each key release one time.
// The class has logic only; it does no I/O.
class KeyReportTracker {
public:
    // `usage` is the HID usage ID of the key. `modifiers` is byte 0 of the report.
    using KeyCallback = std::function<void(uint8_t usage, bool pressed, uint8_t modifiers)>;

    explicit KeyReportTracker(KeyCallback callback = nullptr) : callback_(std::move(callback)) {}

    void setCallback(KeyCallback callback) { callback_ = std::move(callback); }

    // Forgets the held keys. The class sends no events. Call the function when the
    // keyboard disconnects.
    void reset();

    // Processes one report of 8 bytes or more. The function returns false when the report
    // is too short, or when the keyboard cannot report its keys (ErrorRollOver).
    bool process(const uint8_t* report, size_t len);

    // The usage of the last key that is pressed and still held, or 0.
    uint8_t lastPressed() const { return last_pressed_; }

private:
    void emit(uint8_t usage, bool pressed, uint8_t modifiers) {
        if (callback_) {
            callback_(usage, pressed, modifiers);
        }
    }

    KeyCallback callback_;
    uint8_t held_[6] = {};
    uint8_t last_pressed_ = 0;
};
