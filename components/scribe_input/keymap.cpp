#include "keymap.h"
#include "utf8.h"
#include <algorithm>
#include <atomic>
#include <cstring>

namespace {

constexpr uint8_t kCapsLockUsage = 0x39;
constexpr uint8_t kSpaceUsage = 0x2C;

std::atomic<KeyboardLayout> g_layout{KeyboardLayout::US};

const char* const kLayoutNames[kKeyboardLayoutCount] = {
    "US",
    "UK",
    "DE",
    "FR",
    "HR",
};

// USB HID Usage ID to KeyEvent::Key mapping
// Based on USB HID Usage Tables: Keyboard/Keypad Page (0x07)
const KeyEvent::Key kUsageToKey[] = {
    KeyEvent::Key::UNKNOWN,    // 0x00 - No event
    KeyEvent::Key::UNKNOWN,    // 0x01 - Keyboard ErrorRollOver
    KeyEvent::Key::UNKNOWN,    // 0x02 - Keyboard POSTFail
    KeyEvent::Key::UNKNOWN,    // 0x03 - Keyboard ErrorUndefined
    KeyEvent::Key::A,          // 0x04
    KeyEvent::Key::B,          // 0x05
    KeyEvent::Key::C,          // 0x06
    KeyEvent::Key::D,          // 0x07
    KeyEvent::Key::E,          // 0x08
    KeyEvent::Key::F,          // 0x09
    KeyEvent::Key::G,          // 0x0A
    KeyEvent::Key::H,          // 0x0B
    KeyEvent::Key::I,          // 0x0C
    KeyEvent::Key::J,          // 0x0D
    KeyEvent::Key::K,          // 0x0E
    KeyEvent::Key::L,          // 0x0F
    KeyEvent::Key::M,          // 0x10
    KeyEvent::Key::N,          // 0x11
    KeyEvent::Key::O,          // 0x12
    KeyEvent::Key::P,          // 0x13
    KeyEvent::Key::Q,          // 0x14
    KeyEvent::Key::R,          // 0x15
    KeyEvent::Key::S,          // 0x16
    KeyEvent::Key::T,          // 0x17
    KeyEvent::Key::U,          // 0x18
    KeyEvent::Key::V,          // 0x19
    KeyEvent::Key::W,          // 0x1A
    KeyEvent::Key::X,          // 0x1B
    KeyEvent::Key::Y,          // 0x1C
    KeyEvent::Key::Z,          // 0x1D
    KeyEvent::Key::_1,         // 0x1E
    KeyEvent::Key::_2,         // 0x1F
    KeyEvent::Key::_3,         // 0x20
    KeyEvent::Key::_4,         // 0x21
    KeyEvent::Key::_5,         // 0x22
    KeyEvent::Key::_6,         // 0x23
    KeyEvent::Key::_7,         // 0x24
    KeyEvent::Key::_8,         // 0x25
    KeyEvent::Key::_9,         // 0x26
    KeyEvent::Key::_0,         // 0x27
    KeyEvent::Key::ENTER,      // 0x28
    KeyEvent::Key::ESC,        // 0x29
    KeyEvent::Key::BACKSPACE,  // 0x2A
    KeyEvent::Key::TAB,        // 0x2B
    KeyEvent::Key::SPACE,      // 0x2C
    KeyEvent::Key::MINUS,      // 0x2D
    KeyEvent::Key::EQUAL,      // 0x2E
    KeyEvent::Key::LBRACKET,   // 0x2F
    KeyEvent::Key::RBRACKET,   // 0x30
    KeyEvent::Key::BACKSLASH,  // 0x31
    KeyEvent::Key::UNKNOWN,    // 0x32 - Keyboard Non-US \ and |
    KeyEvent::Key::SEMICOLON,  // 0x33
    KeyEvent::Key::QUOTE,      // 0x34
    KeyEvent::Key::GRAVE,      // 0x35
    KeyEvent::Key::COMMA,      // 0x36
    KeyEvent::Key::PERIOD,     // 0x37
    KeyEvent::Key::SLASH,      // 0x38
    KeyEvent::Key::UNKNOWN,    // 0x39 - Keyboard Caps Lock
    KeyEvent::Key::F1,         // 0x3A
    KeyEvent::Key::F2,         // 0x3B
    KeyEvent::Key::F3,         // 0x3C
    KeyEvent::Key::F4,         // 0x3D
    KeyEvent::Key::F5,         // 0x3E
    KeyEvent::Key::F6,         // 0x3F
    KeyEvent::Key::F7,         // 0x40
    KeyEvent::Key::F8,         // 0x41
    KeyEvent::Key::F9,         // 0x42
    KeyEvent::Key::F10,        // 0x43
    KeyEvent::Key::F11,        // 0x44
    KeyEvent::Key::F12,        // 0x45
    KeyEvent::Key::UNKNOWN,    // 0x46 - Keyboard Print Screen
    KeyEvent::Key::UNKNOWN,    // 0x47 - Keyboard Scroll Lock
    KeyEvent::Key::UNKNOWN,    // 0x48 - Keyboard Pause
    KeyEvent::Key::INSERT,     // 0x49
    KeyEvent::Key::HOME,       // 0x4A
    KeyEvent::Key::PAGE_UP,    // 0x4B
    KeyEvent::Key::DELETE,     // 0x4C - Delete Forward
    KeyEvent::Key::END,        // 0x4D
    KeyEvent::Key::PAGE_DOWN,  // 0x4E
    KeyEvent::Key::RIGHT,      // 0x4F
    KeyEvent::Key::LEFT,       // 0x50
    KeyEvent::Key::DOWN,       // 0x51
    KeyEvent::Key::UP,         // 0x52
    KeyEvent::Key::UNKNOWN,    // 0x53 - Keyboard Num Lock
    KeyEvent::Key::UNKNOWN,    // 0x54 - Keyboard Keypad /
    KeyEvent::Key::UNKNOWN,    // 0x55 - Keyboard Keypad *
    KeyEvent::Key::UNKNOWN,    // 0x56 - Keyboard Keypad -
    KeyEvent::Key::UNKNOWN,    // 0x57 - Keyboard Keypad +
    KeyEvent::Key::ENTER,      // 0x58 - Keyboard Keypad ENTER
    // 0x59 to 0x63: the key pad digits. Without the Num Lock state, the device cannot
    // know if a key pad key is a digit or a navigation key. The device ignores them.
    KeyEvent::Key::UNKNOWN,    // 0x59 - Keyboard Keypad 1 and End
    KeyEvent::Key::UNKNOWN,    // 0x5A - Keyboard Keypad 2 and Down Arrow
    KeyEvent::Key::UNKNOWN,    // 0x5B - Keyboard Keypad 3 and PageDn
    KeyEvent::Key::UNKNOWN,    // 0x5C - Keyboard Keypad 4 and Left Arrow
    KeyEvent::Key::UNKNOWN,    // 0x5D - Keyboard Keypad 5
    KeyEvent::Key::UNKNOWN,    // 0x5E - Keyboard Keypad 6 and Right Arrow
    KeyEvent::Key::UNKNOWN,    // 0x5F - Keyboard Keypad 7 and Home
    KeyEvent::Key::UNKNOWN,    // 0x60 - Keyboard Keypad 8 and Up Arrow
    KeyEvent::Key::UNKNOWN,    // 0x61 - Keyboard Keypad 9 and PageUp
    KeyEvent::Key::UNKNOWN,    // 0x62 - Keyboard Keypad 0 and Insert
    KeyEvent::Key::UNKNOWN,    // 0x63 - Keyboard Keypad . and Delete
    KeyEvent::Key::ISO_KEY,    // 0x64 - Keyboard Non-US # and ~
};

static_assert(sizeof(kUsageToKey) / sizeof(kUsageToKey[0]) == 0x65,
              "The usage table must end with the ISO key (usage 0x64)");

// A dead key types no character by itself. It composes with the next key.
// The first byte of the text in a layout table identifies the dead key.
const char* const kDeadAcute = "\x01";
const char* const kDeadGrave = "\x02";
const char* const kDeadCircumflex = "\x03";
const char* const kDeadDiaeresis = "\x04";

struct DeadKey {
    const char* marker;
    const char* spacing;  // The accent when it stands alone
};

const DeadKey kDeadKeys[] = {
    {kDeadAcute, "\xC2\xB4"},   // ´
    {kDeadGrave, "`"},
    {kDeadCircumflex, "^"},
    {kDeadDiaeresis, "\xC2\xA8"},  // ¨
};

// Characters that a dead key composes with
struct Composition {
    const char* dead;
    const char* base;
    const char* composed;
};

const Composition kCompositions[] = {
    // Acute
    {kDeadAcute, "a", "\xC3\xA1"},                 // á
    {kDeadAcute, "c", "\xC4\x87"},                 // ć
    {kDeadAcute, "e", "\xC3\xA9"},                 // é
    {kDeadAcute, "g", "\xC7\xB5"},                 // ǵ
    {kDeadAcute, "i", "\xC3\xAD"},                 // í
    {kDeadAcute, "k", "\xE1\xB8\xB1"},             // ḱ
    {kDeadAcute, "l", "\xC4\xBA"},                 // ĺ
    {kDeadAcute, "m", "\xE1\xB8\xBF"},             // ḿ
    {kDeadAcute, "n", "\xC5\x84"},                 // ń
    {kDeadAcute, "o", "\xC3\xB3"},                 // ó
    {kDeadAcute, "p", "\xE1\xB9\x95"},             // ṕ
    {kDeadAcute, "r", "\xC5\x95"},                 // ŕ
    {kDeadAcute, "s", "\xC5\x9B"},                 // ś
    {kDeadAcute, "u", "\xC3\xBA"},                 // ú
    {kDeadAcute, "w", "\xE1\xBA\x83"},             // ẃ
    {kDeadAcute, "y", "\xC3\xBD"},                 // ý
    {kDeadAcute, "z", "\xC5\xBA"},                 // ź
    {kDeadAcute, "A", "\xC3\x81"},                 // Á
    {kDeadAcute, "C", "\xC4\x86"},                 // Ć
    {kDeadAcute, "E", "\xC3\x89"},                 // É
    {kDeadAcute, "G", "\xC7\xB4"},                 // Ǵ
    {kDeadAcute, "I", "\xC3\x8D"},                 // Í
    {kDeadAcute, "K", "\xE1\xB8\xB0"},             // Ḱ
    {kDeadAcute, "L", "\xC4\xB9"},                 // Ĺ
    {kDeadAcute, "M", "\xE1\xB8\xBE"},             // Ḿ
    {kDeadAcute, "N", "\xC5\x83"},                 // Ń
    {kDeadAcute, "O", "\xC3\x93"},                 // Ó
    {kDeadAcute, "P", "\xE1\xB9\x94"},             // Ṕ
    {kDeadAcute, "R", "\xC5\x94"},                 // Ŕ
    {kDeadAcute, "S", "\xC5\x9A"},                 // Ś
    {kDeadAcute, "U", "\xC3\x9A"},                 // Ú
    {kDeadAcute, "W", "\xE1\xBA\x82"},             // Ẃ
    {kDeadAcute, "Y", "\xC3\x9D"},                 // Ý
    {kDeadAcute, "Z", "\xC5\xB9"},                 // Ź
    {kDeadAcute, "\xC3\xA6", "\xC7\xBD"},          // æ → ǽ
    {kDeadAcute, "\xC3\xB8", "\xC8\xBF"},          // ø → ǿ
    // Grave
    {kDeadGrave, "a", "\xC3\xA0"},                 // à
    {kDeadGrave, "e", "\xC3\xA8"},                 // è
    {kDeadGrave, "i", "\xC3\xAC"},                 // ì
    {kDeadGrave, "o", "\xC3\xB2"},                 // ò
    {kDeadGrave, "u", "\xC3\xB9"},                 // ù
    {kDeadGrave, "w", "\xE1\xBA\x81"},             // ẁ
    {kDeadGrave, "y", "\xE1\xBB\xB3"},             // ỳ
    {kDeadGrave, "A", "\xC3\x80"},                 // À
    {kDeadGrave, "E", "\xC3\x88"},                 // È
    {kDeadGrave, "I", "\xC3\x8C"},                 // Ì
    {kDeadGrave, "O", "\xC3\x92"},                 // Ò
    {kDeadGrave, "U", "\xC3\x99"},                 // Ù
    {kDeadGrave, "W", "\xE1\xBA\x80"},             // Ẁ
    {kDeadGrave, "Y", "\xE1\xBB\xB2"},             // Ỳ
    // Circumflex
    {kDeadCircumflex, "a", "\xC3\xA2"},            // â
    {kDeadCircumflex, "c", "\xC4\x89"},            // ĉ
    {kDeadCircumflex, "e", "\xC3\xAA"},            // ê
    {kDeadCircumflex, "g", "\xC4\x9D"},            // ĝ
    {kDeadCircumflex, "h", "\xC4\xA5"},            // ĥ
    {kDeadCircumflex, "i", "\xC3\xAE"},            // î
    {kDeadCircumflex, "j", "\xC4\xB5"},            // ĵ
    {kDeadCircumflex, "o", "\xC3\xB4"},            // ô
    {kDeadCircumflex, "s", "\xC5\x9D"},            // ŝ
    {kDeadCircumflex, "u", "\xC3\xBB"},            // û
    {kDeadCircumflex, "w", "\xC5\xB5"},            // ŵ
    {kDeadCircumflex, "y", "\xC5\xB7"},            // ŷ
    {kDeadCircumflex, "z", "\xE1\xBA\x91"},        // ẑ
    {kDeadCircumflex, "A", "\xC3\x82"},            // Â
    {kDeadCircumflex, "C", "\xC4\x88"},            // Ĉ
    {kDeadCircumflex, "E", "\xC3\x8A"},            // Ê
    {kDeadCircumflex, "G", "\xC4\x9C"},            // Ĝ
    {kDeadCircumflex, "H", "\xC4\xA4"},            // Ĥ
    {kDeadCircumflex, "I", "\xC3\x8E"},            // Î
    {kDeadCircumflex, "J", "\xC4\xB4"},            // Ĵ
    {kDeadCircumflex, "O", "\xC3\x94"},            // Ô
    {kDeadCircumflex, "S", "\xC5\x9C"},            // Ŝ
    {kDeadCircumflex, "U", "\xC3\x9B"},            // Û
    {kDeadCircumflex, "W", "\xC5\xB4"},            // Ŵ
    {kDeadCircumflex, "Y", "\xC5\xB6"},            // Ŷ
    {kDeadCircumflex, "Z", "\xE1\xBA\x90"},        // Ẑ
    // Diaeresis
    {kDeadDiaeresis, "a", "\xC3\xA4"},             // ä
    {kDeadDiaeresis, "e", "\xC3\xAB"},             // ë
    {kDeadDiaeresis, "h", "\xE1\xB8\xA7"},         // ḧ
    {kDeadDiaeresis, "i", "\xC3\xAF"},             // ï
    {kDeadDiaeresis, "o", "\xC3\xB6"},             // ö
    {kDeadDiaeresis, "u", "\xC3\xBC"},             // ü
    {kDeadDiaeresis, "w", "\xE1\xBA\x85"},         // ẅ
    {kDeadDiaeresis, "x", "\xE1\xBA\x8D"},         // ẍ
    {kDeadDiaeresis, "y", "\xC3\xBF"},             // ÿ
    {kDeadDiaeresis, "A", "\xC3\x84"},             // Ä
    {kDeadDiaeresis, "E", "\xC3\x8B"},             // Ë
    {kDeadDiaeresis, "H", "\xE1\xB8\xA6"},         // Ḧ
    {kDeadDiaeresis, "I", "\xC3\x8F"},             // Ï
    {kDeadDiaeresis, "O", "\xC3\x96"},             // Ö
    {kDeadDiaeresis, "U", "\xC3\x9C"},             // Ü
    {kDeadDiaeresis, "W", "\xE1\xBA\x84"},         // Ẅ
    {kDeadDiaeresis, "X", "\xE1\xBA\x8C"},         // Ẍ
    {kDeadDiaeresis, "Y", "\xC5\xB8"},             // Ÿ
};

// One key of a layout. `altgr` is the character of AltGr (level 3). It is null when the
// layout has no AltGr character for the key.
struct KeyMapping {
    KeyEvent::Key key;
    const char* normal;
    const char* shifted;
    const char* altgr;
};

using K = KeyEvent::Key;

constexpr KeyMapping key(KeyEvent::Key k, const char* normal, const char* shifted) {
    return {k, normal, shifted, nullptr};
}

constexpr KeyMapping keyAlt(KeyEvent::Key k, const char* normal, const char* shifted,
                            const char* altgr) {
    return {k, normal, shifted, altgr};
}

constexpr KeyMapping kTableEnd{K::UNKNOWN, nullptr, nullptr, nullptr};

// US layout (QWERTY). It is also the base of the other layouts.
const KeyMapping kUsLayout[] = {
    key(K::A, "a", "A"), key(K::B, "b", "B"), key(K::C, "c", "C"), key(K::D, "d", "D"),
    key(K::E, "e", "E"), key(K::F, "f", "F"), key(K::G, "g", "G"), key(K::H, "h", "H"),
    key(K::I, "i", "I"), key(K::J, "j", "J"), key(K::K, "k", "K"), key(K::L, "l", "L"),
    key(K::M, "m", "M"), key(K::N, "n", "N"), key(K::O, "o", "O"), key(K::P, "p", "P"),
    key(K::Q, "q", "Q"), key(K::R, "r", "R"), key(K::S, "s", "S"), key(K::T, "t", "T"),
    key(K::U, "u", "U"), key(K::V, "v", "V"), key(K::W, "w", "W"), key(K::X, "x", "X"),
    key(K::Y, "y", "Y"), key(K::Z, "z", "Z"),
    key(K::_0, "0", ")"), key(K::_1, "1", "!"), key(K::_2, "2", "@"), key(K::_3, "3", "#"),
    key(K::_4, "4", "$"), key(K::_5, "5", "%"), key(K::_6, "6", "^"), key(K::_7, "7", "&"),
    key(K::_8, "8", "*"), key(K::_9, "9", "("),
    key(K::SPACE, " ", " "),
    key(K::MINUS, "-", "_"), key(K::EQUAL, "=", "+"), key(K::LBRACKET, "[", "{"),
    key(K::RBRACKET, "]", "}"), key(K::BACKSLASH, "\\", "|"), key(K::SEMICOLON, ";", ":"),
    key(K::QUOTE, "'", "\""), key(K::COMMA, ",", "<"), key(K::PERIOD, ".", ">"),
    key(K::SLASH, "/", "?"), key(K::GRAVE, "`", "~"),
    // The key to the left of the left Shift key on ISO keyboards types a backslash
    key(K::ISO_KEY, "\\", "|"),
    kTableEnd,
};

// The other layouts list only the keys that differ from US.

// UK layout
const KeyMapping kUkLayout[] = {
    key(K::_2, "2", "\""),
    key(K::_3, "3", "£"),
    key(K::BACKSLASH, "#", "~"),
    key(K::QUOTE, "'", "@"),
    key(K::GRAVE, "¬", "|"),
    key(K::ISO_KEY, "\\", "|"),
    kTableEnd,
};

// German layout (QWERTZ)
const KeyMapping kDeLayout[] = {
    key(K::Y, "z", "Z"),
    key(K::Z, "y", "Y"),
    keyAlt(K::_2, "2", "\"", "²"),
    keyAlt(K::_3, "3", "§", "³"),
    keyAlt(K::_7, "7", "/", "{"),
    keyAlt(K::_8, "8", "(", "["),
    keyAlt(K::_9, "9", ")", "]"),
    keyAlt(K::_0, "0", "=", "}"),
    keyAlt(K::MINUS, "ß", "?", "\\"),
    keyAlt(K::EQUAL, kDeadAcute, kDeadGrave, "¬"),
    keyAlt(K::Q, "q", "Q", "@"),
    keyAlt(K::E, "e", "E", "€"),
    key(K::LBRACKET, "ü", "Ü"),
    key(K::RBRACKET, "+", "*"),
    key(K::BACKSLASH, "#", "'"),
    key(K::SEMICOLON, "ö", "Ö"),
    key(K::QUOTE, "ä", "Ä"),
    key(K::GRAVE, kDeadCircumflex, "°"),
    keyAlt(K::M, "m", "M", "µ"),
    key(K::COMMA, ",", ";"),
    key(K::PERIOD, ".", ":"),
    key(K::SLASH, "-", "_"),
    keyAlt(K::ISO_KEY, "<", ">", "|"),
    kTableEnd,
};

// French layout (AZERTY). A is on the Q key, Q is on the A key, Z is on the W key, and
// W is on the Z key.
const KeyMapping kFrLayout[] = {
    keyAlt(K::Q, "a", "A", "æ"),
    key(K::A, "q", "Q"),
    keyAlt(K::W, "z", "Z", "«"),
    key(K::Z, "w", "W"),
    keyAlt(K::_1, "&", "1", "|"),
    keyAlt(K::_2, "é", "2", "@"),
    keyAlt(K::_3, "\"", "3", "#"),
    keyAlt(K::_4, "'", "4", "{"),
    keyAlt(K::_5, "(", "5", "["),
    keyAlt(K::_6, "-", "6", "|"),
    keyAlt(K::_7, "è", "7", "`"),
    keyAlt(K::_8, "_", "8", "\\"),
    keyAlt(K::_9, "ç", "9", "^"),
    keyAlt(K::_0, "à", "0", "@"),
    keyAlt(K::MINUS, ")", "°", "]"),
    keyAlt(K::EQUAL, "=", "+", "}"),
    key(K::LBRACKET, kDeadCircumflex, kDeadDiaeresis),
    keyAlt(K::RBRACKET, "$", "£", "¤"),
    keyAlt(K::E, "e", "E", "€"),
    keyAlt(K::O, "o", "O", "œ"),
    key(K::SEMICOLON, "m", "M"),
    key(K::QUOTE, "ù", "%"),
    keyAlt(K::BACKSLASH, "*", "µ", "¦"),
    // The comma key is on the M key.
    key(K::M, ",", "?"),
    key(K::COMMA, ";", "."),
    key(K::PERIOD, ":", "/"),
    key(K::SLASH, "!", "§"),
    key(K::GRAVE, "²", "~"),
    kTableEnd,
};

// Croatian layout (QWERTZ)
const KeyMapping kHrLayout[] = {
    key(K::Y, "z", "Z"),
    key(K::Z, "y", "Y"),
    key(K::_7, "7", "/"),
    key(K::_8, "8", "("),
    key(K::_9, "9", ")"),
    key(K::_0, "0", "="),
    key(K::MINUS, "'", "?"),
    key(K::EQUAL, "+", "*"),
    key(K::LBRACKET, "š", "Š"),
    key(K::RBRACKET, "đ", "Đ"),
    key(K::BACKSLASH, "ž", "Ž"),
    key(K::SEMICOLON, "č", "Č"),
    key(K::QUOTE, "ć", "Ć"),
    key(K::COMMA, ",", ";"),
    key(K::PERIOD, ".", ":"),
    key(K::SLASH, "-", "_"),
    key(K::ISO_KEY, "<", ">"),
    kTableEnd,
};

const KeyMapping* layoutTable(KeyboardLayout layout) {
    switch (layout) {
        case KeyboardLayout::UK:
            return kUkLayout;
        case KeyboardLayout::DE:
            return kDeLayout;
        case KeyboardLayout::FR:
            return kFrLayout;
        case KeyboardLayout::HR:
            return kHrLayout;
        case KeyboardLayout::US:
            break;
    }
    return kUsLayout;
}

// The entry of a key in `target_layout`. The result is null when the layout has no
// character for the key.
const KeyMapping* findMappingForLayout(KeyboardLayout target_layout, KeyEvent::Key key) {
    const KeyMapping* layout = layoutTable(target_layout);
    for (const KeyMapping* m = layout; m->normal != nullptr; ++m) {
        if (m->key == key) {
            return m;
        }
    }
    if (layout == kUsLayout) {
        return nullptr;
    }
    for (const KeyMapping* m = kUsLayout; m->normal != nullptr; ++m) {
        if (m->key == key) {
            return m;
        }
    }
    return nullptr;
}

const KeyMapping* findMapping(KeyEvent::Key key) {
    return findMappingForLayout(g_layout.load(), key);
}

// The uppercase of a Latin letter, or the code point when it has no uppercase.
uint32_t latinUpper(uint32_t cp) {
    if (cp >= 'a' && cp <= 'z') {
        return cp - 0x20;
    }
    // Latin-1: à to ö, and ø to þ
    if ((cp >= 0xE0 && cp <= 0xF6) || (cp >= 0xF8 && cp <= 0xFE)) {
        return cp - 0x20;
    }
    // Latin Extended-A: an odd code point is the lowercase of the code point before it
    if (cp >= 0x101 && cp <= 0x17F && (cp & 1) != 0) {
        return cp - 1;
    }
    return cp;
}

// True when Shift and Caps Lock change the case of the key.
bool isCased(const KeyMapping& mapping) {
    size_t lower_len = 0;
    size_t upper_len = 0;
    const uint32_t lower = utf8::decodeAt(mapping.normal, 0, &lower_len);
    const uint32_t upper = utf8::decodeAt(mapping.shifted, 0, &upper_len);
    return lower_len == strlen(mapping.normal) && upper_len == strlen(mapping.shifted) &&
           latinUpper(lower) == upper;
}

// The index of the dead key, or -1 when the text is not a dead key.
int deadKeyIndex(const char* text) {
    if (!text || text[0] == '\0') {
        return -1;
    }
    for (size_t i = 0; i < sizeof(kDeadKeys) / sizeof(kDeadKeys[0]); ++i) {
        if (text[0] == kDeadKeys[i].marker[0]) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

// Copies `a` and then `b` to a buffer of 5 bytes. The function stops at 4 bytes.
void copyText(char out[5], const char* a, const char* b = nullptr) {
    size_t n = 0;
    for (; a && *a && n < 4; ++n) {
        out[n] = *a++;
    }
    for (; b && *b && n < 4; ++n) {
        out[n] = *b++;
    }
    out[n] = '\0';
}

}  // namespace

const char* getLayoutName(KeyboardLayout layout) {
    const int index = static_cast<int>(layout);
    if (index >= 0 && index < kKeyboardLayoutCount) {
        return kLayoutNames[index];
    }
    return kLayoutNames[0];
}

KeyboardLayout intToLayout(int value) {
    if (value >= 0 && value < kKeyboardLayoutCount) {
        return static_cast<KeyboardLayout>(value);
    }
    return KeyboardLayout::US;
}

void setKeyboardLayout(KeyboardLayout layout) {
    g_layout.store(intToLayout(static_cast<int>(layout)));
}

KeyboardLayout getKeyboardLayout() {
    return g_layout.load();
}

KeyEvent::Key mapHIDUsageToKey(uint8_t usage) {
    if (usage >= sizeof(kUsageToKey) / sizeof(kUsageToKey[0])) {
        return KeyEvent::Key::UNKNOWN;
    }
    return kUsageToKey[usage];
}

bool findHidKeyForText(KeyboardLayout layout, const char* utf8_char,
                       uint8_t& out_usage, uint8_t& out_modifiers) {
    if (!utf8_char || utf8_char[0] == '\0') {
        return false;
    }
    if (utf8_char[1] == '\0') {
        if (utf8_char[0] == '\n') {
            out_usage = 0x28;
            out_modifiers = 0;
            return true;
        }
        if (utf8_char[0] == '\t') {
            out_usage = 0x2B;
            out_modifiers = 0;
            return true;
        }
        if (utf8_char[0] == ' ') {
            out_usage = 0x2C;
            out_modifiers = 0;
            return true;
        }
    }

    // Prefer standard ANSI usages (0x04..0x38) before ISO_KEY (0x64), and prefer unshifted
    // over Shift over AltGr.
    static constexpr uint8_t kCandidateUsages[] = {
        0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F, 0x10,
        0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1A, 0x1B, 0x1C, 0x1D,
        0x1E, 0x1F, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27,
        0x2D, 0x2E, 0x2F, 0x30, 0x31, 0x33, 0x34, 0x35, 0x36, 0x37, 0x38,
        0x64,
    };

    const KeyboardLayout resolved = intToLayout(static_cast<int>(layout));
    for (int level = 0; level < 3; ++level) {
        for (uint8_t usage : kCandidateUsages) {
            const KeyMapping* mapping = findMappingForLayout(resolved, mapHIDUsageToKey(usage));
            if (!mapping) continue;
            const char* text = (level == 0) ? mapping->normal
                                            : (level == 1 ? mapping->shifted : mapping->altgr);
            if (!text || deadKeyIndex(text) >= 0) continue;
            if (strcmp(text, utf8_char) == 0) {
                out_usage = usage;
                out_modifiers = (level == 0) ? 0
                                             : (level == 1 ? HidModifier::kLeftShift
                                                           : HidModifier::kRightAlt);
                return true;
            }
        }
    }
    return false;
}

bool keyAutoRepeats(KeyEvent::Key key) {
    // Space does not repeat. A long press of Space is a command.
    // Function keys and Esc do not repeat, because each repeat starts a command again.
    switch (key) {
        case KeyEvent::Key::ENTER:
        case KeyEvent::Key::TAB:
        case KeyEvent::Key::BACKSPACE:
        case KeyEvent::Key::DELETE:
        case KeyEvent::Key::UP:
        case KeyEvent::Key::DOWN:
        case KeyEvent::Key::LEFT:
        case KeyEvent::Key::RIGHT:
        case KeyEvent::Key::HOME:
        case KeyEvent::Key::END:
        case KeyEvent::Key::PAGE_UP:
        case KeyEvent::Key::PAGE_DOWN:
            return true;
        case KeyEvent::Key::UNKNOWN:
        case KeyEvent::Key::SPACE:
        case KeyEvent::Key::ESC:
        case KeyEvent::Key::F1:
        case KeyEvent::Key::F2:
        case KeyEvent::Key::F3:
        case KeyEvent::Key::F4:
        case KeyEvent::Key::F5:
        case KeyEvent::Key::F6:
        case KeyEvent::Key::F7:
        case KeyEvent::Key::F8:
        case KeyEvent::Key::F9:
        case KeyEvent::Key::F10:
        case KeyEvent::Key::F11:
        case KeyEvent::Key::F12:
        case KeyEvent::Key::LSHIFT:
        case KeyEvent::Key::RSHIFT:
        case KeyEvent::Key::LCTRL:
        case KeyEvent::Key::RCTRL:
        case KeyEvent::Key::LALT:
        case KeyEvent::Key::RALT:
        case KeyEvent::Key::INSERT:
            return false;
        default:
            // Letters, numbers, and symbols
            return true;
    }
}

void KeyTextMapper::reset() {
    caps_lock_ = false;
    dead_key_ = -1;
}

void KeyTextMapper::onKeyPress(uint8_t usage) {
    if (usage == kCapsLockUsage) {
        caps_lock_ = !caps_lock_;
    }
}

bool KeyTextMapper::keyText(uint8_t usage, bool shift, bool altgr, bool compose, char out[5]) {
    out[0] = '\0';
    const KeyMapping* mapping = findMapping(mapHIDUsageToKey(usage));
    const char* level = nullptr;
    if (mapping) {
        if (altgr && mapping->altgr) {
            level = mapping->altgr;
        } else if (shift != (isCased(*mapping) && caps_lock_)) {
            level = mapping->shifted;
        } else {
            level = mapping->normal;
        }
    }

    const int dead = deadKeyIndex(level);
    if (dead >= 0) {
        if (!compose) {
            // An auto-repeat of a dead key types the accent.
            copyText(out, kDeadKeys[dead].spacing);
            return true;
        }
        // A dead key composes with the next key.
        if (dead_key_ < 0) {
            dead_key_ = dead;
            return false;
        }
        // The user typed a second dead key. The first one stands alone.
        copyText(out, kDeadKeys[dead_key_].spacing);
        dead_key_ = dead;
        return true;
    }

    if (dead_key_ < 0 || !compose) {
        if (!level) {
            return false;
        }
        copyText(out, level);
        return true;
    }

    // A dead key waits for this key.
    const DeadKey& pending = kDeadKeys[dead_key_];
    dead_key_ = -1;
    if (level) {
        for (const Composition& c : kCompositions) {
            if (c.dead[0] == pending.marker[0] && strcmp(c.base, level) == 0) {
                copyText(out, c.composed);
                return true;
            }
        }
    }
    if (usage == kSpaceUsage) {
        // A dead key and Space give the accent alone.
        copyText(out, pending.spacing);
        return true;
    }
    if (!level) {
        // The key types no character. It cancels the dead key.
        return false;
    }
    // The character does not compose with the accent. The accent stands alone.
    copyText(out, pending.spacing, level);
    return true;
}

KeyEvent KeyTextMapper::makeEvent(uint8_t usage, bool pressed, uint8_t modifiers) {
    return buildEvent(usage, pressed, modifiers, false);
}

KeyEvent KeyTextMapper::makeRepeatEvent(uint8_t usage, uint8_t modifiers) {
    return buildEvent(usage, true, modifiers, true);
}

KeyEvent KeyTextMapper::buildEvent(uint8_t usage, bool pressed, uint8_t modifiers, bool repeat) {
    KeyEvent event;
    event.key = mapHIDUsageToKey(usage);
    event.pressed = pressed;
    event.repeat = repeat;
    event.shift = (modifiers & (HidModifier::kLeftShift | HidModifier::kRightShift)) != 0;
    event.alt = (modifiers & (HidModifier::kLeftAlt | HidModifier::kRightAlt)) != 0;
    event.meta = (modifiers & (HidModifier::kLeftGui | HidModifier::kRightGui)) != 0;

    // AltGr is the right Alt key. Many keyboards also set Ctrl for AltGr, thus Ctrl is not
    // a shortcut while the right Alt key is held.
    const bool altgr = (modifiers & HidModifier::kRightAlt) != 0;
    const bool ctrl = (modifiers & (HidModifier::kLeftCtrl | HidModifier::kRightCtrl)) != 0;
    event.ctrl = ctrl && !altgr;

    if (!pressed || event.ctrl || event.meta || (event.alt && !altgr)) {
        // A key with Ctrl, Meta, or Alt is a shortcut. It types no character.
        return event;
    }

    char text[5];
    if (keyText(usage, event.shift, altgr, !repeat, text)) {
        copyText(event.text, text);
        if (static_cast<unsigned char>(event.text[0]) >= 0x20 &&
            static_cast<unsigned char>(event.text[0]) < 0x7F && event.text[1] == '\0') {
            event.char_code = event.text[0];
        }
    }
    return event;
}
