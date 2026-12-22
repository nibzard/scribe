#pragma once

#include <cstdint>
#include <string>

// Normalized key event (independent of physical keyboard layout)
// The struct is plain data, because it is copied through a FreeRTOS queue by value.
struct KeyEvent {
    enum class Key : uint16_t {
        UNKNOWN = 0,

        // Letters
        A, B, C, D, E, F, G, H, I, J, K, L, M,
        N, O, P, Q, R, S, T, U, V, W, X, Y, Z,

        // Numbers
        _0, _1, _2, _3, _4, _5, _6, _7, _8, _9,

        // Symbols
        SPACE, ENTER, TAB, BACKSPACE, DELETE,
        MINUS, EQUAL, LBRACKET, RBRACKET, BACKSLASH,
        SEMICOLON, QUOTE, COMMA, PERIOD, SLASH,
        GRAVE,

        // Navigation
        UP, DOWN, LEFT, RIGHT,
        HOME, END, PAGE_UP, PAGE_DOWN,

        // Modifiers
        LSHIFT, RSHIFT, LCTRL, RCTRL, LALT, RALT,

        // Special
        ESC, F1, F2, F3, F4, F5, F6, F7, F8, F9, F10, F11, F12,
        INSERT,
        ISO_KEY,  // The key to the left of the left Shift key on ISO keyboards (usage 0x64)
    };

    Key key = Key::UNKNOWN;
    bool pressed = false;     // true for key down, false for key up
    // True when the keyboard host made this press because the user holds the key. The key
    // was not pressed again.
    bool repeat = false;
    bool shift = false;
    bool ctrl = false;
    bool alt = false;
    bool meta = false;

    // The typed character when it is ASCII. The value is 0 for all other keys.
    char char_code = 0;

    // The typed text in UTF-8. It is empty when the key types no character, also when
    // Ctrl, Meta, or Alt (without a layout character for AltGr) is held.
    char text[5] = {};

    // Check if this key types a character
    bool isPrintable() const {
        return text[0] != 0;
    }

    // The typed text. The string is empty when the key types no character.
    std::string textString() const { return std::string(text); }

    // True when it makes sense that the held key repeats: text input, cursor movement,
    // and the deletion of characters. Enter and Tab do not repeat. A held Enter must not
    // confirm a dialog again, and it must not put many line breaks in the document.
    // The keys in the list repeat also with Ctrl or Shift: a held Ctrl+Left jumps from word
    // to word, and a held Shift+Right extends the selection. Each other key with Ctrl or
    // Meta is a shortcut. A shortcut runs one time for each press.
    bool canRepeat() const {
        switch (key) {
            case Key::LEFT:
            case Key::RIGHT:
            case Key::UP:
            case Key::DOWN:
            case Key::HOME:
            case Key::END:
            case Key::PAGE_UP:
            case Key::PAGE_DOWN:
            case Key::BACKSPACE:
            case Key::DELETE:
                return true;
            default:
                break;
        }
        return isPrintable() && !ctrl && !meta;
    }

    // A press event that types one ASCII character
    static KeyEvent character(char c);

    // Get display string for this key
    std::string toString() const;
};

// Map USB HID Usage ID to KeyEvent::Key
KeyEvent::Key mapHIDUsageToKey(uint8_t usage);
