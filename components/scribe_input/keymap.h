#pragma once

#include "key_event.h"
#include <cstddef>
#include <cstdint>

// Keyboard layout enumeration
enum class KeyboardLayout : int {
    US = 0,
    UK = 1,
    DE = 2,  // German
    FR = 3,  // French AZERTY
    HR = 4,  // Croatian
};

constexpr int kKeyboardLayoutCount = 5;

// Get layout name for display
const char* getLayoutName(KeyboardLayout layout);

// Get layout enum from integer. A value out of range gives US.
KeyboardLayout intToLayout(int value);

// Set current keyboard layout
void setKeyboardLayout(KeyboardLayout layout);

// Get current keyboard layout
KeyboardLayout getKeyboardLayout();

// Modifier bits of byte 0 of a USB HID boot protocol keyboard report
namespace HidModifier {
constexpr uint8_t kLeftCtrl = 0x01;
constexpr uint8_t kLeftShift = 0x02;
constexpr uint8_t kLeftAlt = 0x04;
constexpr uint8_t kLeftGui = 0x08;
constexpr uint8_t kRightCtrl = 0x10;
constexpr uint8_t kRightShift = 0x20;
constexpr uint8_t kRightAlt = 0x40;
constexpr uint8_t kRightGui = 0x80;
}  // namespace HidModifier

// USB HID Usage ID to KeyEvent::Key mapping
KeyEvent::Key mapHIDUsageToKey(uint8_t usage);

// True for the keys that repeat when the user holds them
bool keyAutoRepeats(KeyEvent::Key key);

// Reverse lookup: find the USB HID usage ID and modifier byte that types `utf8_char` (a single
// NUL-terminated UTF-8 character, or "\n"/"\t"/" ") on `layout`. Returns true when the layout
// has a direct key (normal, Shift, or AltGr); returns false for dead keys or unmapped characters.
bool findHidKeyForText(KeyboardLayout layout, const char* utf8_char,
                       uint8_t& out_usage, uint8_t& out_modifiers);

// The text of the keys for the current layout. The object holds the Caps Lock state and
// the dead key state of one keyboard. It has logic only; it does no I/O.
// The tables follow the layouts of the X Keyboard Extension (xkeyboard-config).
class KeyTextMapper {
public:
    // Caps Lock off, and no dead key
    void reset();

    // A key press. Only Caps Lock changes the state.
    void onKeyPress(uint8_t usage);

    bool capsLock() const { return caps_lock_; }

    // The event for a key press or release. On a press, the event gets the text of the key
    // in the current layout. A dead key stores its state; the next key composes with it.
    KeyEvent makeEvent(uint8_t usage, bool pressed, uint8_t modifiers);

    // The event of an auto-repeat of a held key. The function does not change the dead key
    // state, and it does not compose with a dead key.
    KeyEvent makeRepeatEvent(uint8_t usage, uint8_t modifiers);

    // The text of a key press. The function returns false when the key types no character.
    // `altgr` selects the third level of a key (AltGr).
    // The event for one key. `repeat` is true for an auto-repeat.
    KeyEvent buildEvent(uint8_t usage, bool pressed, uint8_t modifiers, bool repeat);

    bool keyText(uint8_t usage, bool shift, bool altgr, bool compose, char out[5]);

private:
    bool caps_lock_ = false;
    int dead_key_ = -1;  // Index of the dead key that waits for the next key, or -1
};
