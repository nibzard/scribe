#pragma once
#include <cstddef>
#include <cstdint>

namespace BleHid {
// Some keyboards only identify the HID service in the first advertisement.
// Exclude peripherals which explicitly identify as a mouse or other non-keyboard.
constexpr bool candidate(uint16_t appearance, bool hid) {
    return appearance == 961 || (hid && (appearance == 0 || appearance == 960));
}
constexpr bool acceptReport(bool ready, uint16_t link, uint16_t input, uint16_t sender,
                            uint16_t attribute, size_t length) {
    return ready && input && link == sender && input == attribute && length == 8;
}
constexpr unsigned retrySeconds(unsigned failures) {
    return 1u << (failures < 4 ? failures : 4);
}
// An input descriptor belongs to the range before the next characteristic declaration.
struct Handles {
    uint16_t first = 0, last = 0, input = 0, inputEnd = 0, mode = 0, control = 0, cccd = 0;
    uint8_t modeProps = 0;
    void add(uint16_t uuid, uint16_t declaration, uint16_t value, uint8_t props) {
        if (input && !inputEnd) inputEnd = declaration - 1;
        switch (uuid) {
        case 0x2a22:
            if (!input && (props & 0x10)) input = value;
            break;
        case 0x2a4e:
            if (props & 0x0c) {
                mode = value;
                modeProps = props;
            }
            break;
        case 0x2a4c:
            if (props & 0x04) control = value;
            break;
        }
    }
    uint16_t descriptorEnd() const { return inputEnd ? inputEnd : last; }
    bool usable() const { return input && mode && descriptorEnd() > input; }
};
}
