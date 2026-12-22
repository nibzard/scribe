#include "send_text.h"
#include "../scribe_utils/utf8.h"

namespace {

constexpr uint8_t kLeftShift = 0x02;

}  // namespace

HidKey asciiToHid(unsigned char c) {
    HidKey key;
    if (c >= 'a' && c <= 'z') {
        key.keycode = static_cast<uint8_t>(0x04 + (c - 'a'));
        return key;
    }
    if (c >= 'A' && c <= 'Z') {
        key.keycode = static_cast<uint8_t>(0x04 + (c - 'A'));
        key.modifiers = kLeftShift;
        return key;
    }
    if (c >= '1' && c <= '9') {
        key.keycode = static_cast<uint8_t>(0x1E + (c - '1'));
        return key;
    }

    struct Pair {
        char ch;
        uint8_t keycode;
        bool shift;
    };
    static const Pair kPairs[] = {
        {'0', 0x27, false}, {'\n', 0x28, false}, {'\t', 0x2B, false}, {' ', 0x2C, false},
        {'-', 0x2D, false}, {'_', 0x2D, true},   {'=', 0x2E, false}, {'+', 0x2E, true},
        {'[', 0x2F, false}, {'{', 0x2F, true},   {']', 0x30, false}, {'}', 0x30, true},
        {'\\', 0x31, false}, {'|', 0x31, true},  {';', 0x33, false}, {':', 0x33, true},
        {'\'', 0x34, false}, {'"', 0x34, true},  {'`', 0x35, false}, {'~', 0x35, true},
        {',', 0x36, false}, {'<', 0x36, true},   {'.', 0x37, false}, {'>', 0x37, true},
        {'/', 0x38, false}, {'?', 0x38, true},   {'!', 0x1E, true},  {'@', 0x1F, true},
        {'#', 0x20, true},  {'$', 0x21, true},   {'%', 0x22, true},  {'^', 0x23, true},
        {'&', 0x24, true},  {'*', 0x25, true},   {'(', 0x26, true},  {')', 0x27, true},
    };
    for (const Pair& pair : kPairs) {
        if (pair.ch == c) {
            key.keycode = pair.keycode;
            key.modifiers = pair.shift ? kLeftShift : 0;
            return key;
        }
    }
    return key;
}

size_t asciiForCodePoint(uint32_t cp, char out[4]) {
    switch (cp) {
        // Spaces that look like a normal space
        case 0x00A0:  // No-break space
        case 0x2007:  // Figure space
        case 0x202F:  // Narrow no-break space
            out[0] = ' ';
            return 1;
        // Quotation marks
        case 0x2018:
        case 0x2019:
        case 0x201B:
        case 0x2032:
            out[0] = '\'';
            return 1;
        case 0x201C:
        case 0x201D:
        case 0x201F:
        case 0x2033:
        case 0x00AB:  // Left-pointing double angle quotation mark
        case 0x00BB:  // Right-pointing double angle quotation mark
            out[0] = '"';
            return 1;
        // Dashes
        case 0x2010:
        case 0x2011:
        case 0x2012:
        case 0x2013:
        case 0x2014:
        case 0x2015:
        case 0x2212:  // Minus sign
            out[0] = '-';
            return 1;
        case 0x2026:  // Ellipsis
            out[0] = '.';
            out[1] = '.';
            out[2] = '.';
            return 3;
        case 0x2022:  // Bullet
            out[0] = '*';
            return 1;
        case 0x2039:  // Single left angle quotation mark
            out[0] = '<';
            return 1;
        case 0x203A:  // Single right angle quotation mark
            out[0] = '>';
            return 1;
        // Ligatures
        case 0x00C6:
            out[0] = 'A';
            out[1] = 'E';
            return 2;
        case 0x00E6:
            out[0] = 'a';
            out[1] = 'e';
            return 2;
        case 0x0152:
            out[0] = 'O';
            out[1] = 'E';
            return 2;
        case 0x0153:
            out[0] = 'o';
            out[1] = 'e';
            return 2;
        default:
            break;
    }
    return 0;
}

HidKey codePointToHid(uint32_t cp, KeyboardLayout layout) {
    if (layout == KeyboardLayout::US && cp < 0x80) {
        return asciiToHid(static_cast<unsigned char>(cp));
    }
    std::string encoded;
    utf8::append(encoded, cp);
    HidKey key;
    if (!findHidKeyForText(layout, encoded.c_str(), key.keycode, key.modifiers)) {
        key.keycode = 0;
        key.modifiers = 0;
    }
    return key;
}

size_t countSendCharacters(const std::string& text) {
    return utf8::countChars(text, 0, text.size());
}

SendError sendText(const std::string& text, SendResult& result, SendSink& sink,
                   KeyboardLayout layout) {
    result = SendResult{};
    result.total = countSendCharacters(text);

    SendError step = SendError::None;
    size_t pos = 0;
    while (step == SendError::None && pos < text.size()) {
        if (sink.stopped()) {
            step = SendError::Stopped;
            break;
        }

        size_t length = 1;
        uint32_t cp = utf8::decodeAt(text, pos, &length);
        pos += length;

        // A Windows line break is one Enter. A line break alone is also one Enter.
        if (cp == '\r') {
            if (pos < text.size() && text[pos] == '\n') {
                ++result.sent;
                continue;  // The line feed types the Enter
            }
            cp = '\n';
        }

        // First try a direct key on `layout` (for valid ASCII or a complete multi-byte UTF-8
        // sequence). If none exists for a multi-byte character, fall back to its ASCII
        // replacement typed through `layout`. A byte of a broken UTF-8 sequence gets nothing.
        HidKey keys[4];
        size_t key_count = 0;
        bool has_keys = false;
        const bool valid_char = (cp < 0x80 && length == 1) || (length > 1);
        if (valid_char) {
            const HidKey direct = codePointToHid(cp, layout);
            if (direct.keycode != 0) {
                keys[0] = direct;
                key_count = 1;
                has_keys = true;
            } else if (length > 1) {
                char ascii[4] = {};
                const size_t count = asciiForCodePoint(cp, ascii);
                has_keys = (count > 0);
                for (size_t i = 0; i < count; ++i) {
                    keys[key_count] = codePointToHid(static_cast<unsigned char>(ascii[i]), layout);
                    if (keys[key_count].keycode == 0) {
                        has_keys = false;
                        break;
                    }
                    ++key_count;
                }
            }
        }

        if (has_keys) {
            for (size_t i = 0; i < key_count && step == SendError::None; ++i) {
                step = sink.typeKey(keys[i].keycode, keys[i].modifiers);
            }
        } else {
            // A control character, or a character of a language that the device cannot type
            ++result.unsupported;
        }
        ++result.sent;

        sink.progress(result.sent, result.total);
    }

    result.complete = (step == SendError::None);
    result.error = step;
    return step;
}
