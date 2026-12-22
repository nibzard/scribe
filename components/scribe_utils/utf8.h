#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

// UTF-8 helpers for text that is indexed by byte offset.
// A position is "aligned" when it is the first byte of a UTF-8 sequence.
// A broken sequence is handled one byte at a time, so that a position never leaves the text.
namespace utf8 {

constexpr size_t npos = static_cast<size_t>(-1);

inline bool isContinuation(unsigned char c) {
    return (c & 0xC0) == 0x80;
}

// Byte length of the sequence that starts with `lead`. An invalid lead byte gives 1.
inline size_t sequenceLength(unsigned char lead) {
    if (lead < 0x80) return 1;
    if (lead >= 0xC2 && lead <= 0xDF) return 2;
    if (lead >= 0xE0 && lead <= 0xEF) return 3;
    if (lead >= 0xF0 && lead <= 0xF4) return 4;
    return 1;
}

// Byte length of the character at `pos`. The result is 1 when the sequence at `pos` is broken.
inline size_t charLengthAt(const std::string& text, size_t pos) {
    if (pos >= text.size()) return 0;
    const unsigned char c0 = static_cast<unsigned char>(text[pos]);
    size_t len = sequenceLength(c0);
    if (len == 1) return 1;
    if (pos + len > text.size()) return 1;
    for (size_t i = 1; i < len; i++) {
        if (!isContinuation(static_cast<unsigned char>(text[pos + i]))) return 1;
    }
    const unsigned char c1 = static_cast<unsigned char>(text[pos + 1]);
    // Reject overlong encodings, UTF-16 surrogates (U+D800..U+DFFF), and code points > U+10FFFF.
    if (len == 3) {
        if (c0 == 0xE0 && c1 < 0xA0) return 1;
        if (c0 == 0xED && c1 >= 0xA0) return 1;
    } else if (len == 4) {
        if (c0 == 0xF0 && c1 < 0x90) return 1;
        if (c0 == 0xF4 && c1 >= 0x90) return 1;
    }
    return len;
}

// First byte of the character that holds byte `pos`.
inline size_t charStart(const std::string& text, size_t pos) {
    if (pos >= text.size()) return text.size();
    while (pos > 0 && isContinuation(static_cast<unsigned char>(text[pos]))) pos--;
    return pos;
}

// Start of the character before `pos`. Gives 0 at the start of the text.
inline size_t prevCharStart(const std::string& text, size_t pos) {
    if (pos == 0 || text.empty()) return 0;
    size_t p = pos - 1;
    if (p >= text.size()) p = text.size() - 1;
    while (p > 0 && isContinuation(static_cast<unsigned char>(text[p]))) p--;
    return p;
}

// Position after the character at `pos`.
inline size_t nextCharStart(const std::string& text, size_t pos) {
    if (pos >= text.size()) return text.size();
    return pos + charLengthAt(text, pos);
}

// Code point at `pos`. A broken sequence gives the byte value. `length` gets the byte length.
inline uint32_t decodeAt(const std::string& text, size_t pos, size_t* length = nullptr) {
    size_t len = charLengthAt(text, pos);
    if (len == 0) {
        if (length) *length = 0;
        return 0;
    }
    const unsigned char c0 = static_cast<unsigned char>(text[pos]);
    uint32_t cp = c0;
    switch (len) {
        case 2:
            cp = ((c0 & 0x1Fu) << 6) | (static_cast<unsigned char>(text[pos + 1]) & 0x3Fu);
            break;
        case 3:
            cp = ((c0 & 0x0Fu) << 12) |
                 ((static_cast<unsigned char>(text[pos + 1]) & 0x3Fu) << 6) |
                 (static_cast<unsigned char>(text[pos + 2]) & 0x3Fu);
            break;
        case 4:
            cp = ((c0 & 0x07u) << 18) |
                 ((static_cast<unsigned char>(text[pos + 1]) & 0x3Fu) << 12) |
                 ((static_cast<unsigned char>(text[pos + 2]) & 0x3Fu) << 6) |
                 (static_cast<unsigned char>(text[pos + 3]) & 0x3Fu);
            break;
        default:
            break;
    }
    if (length) *length = len;
    return cp;
}

// Appends `cp` to `out` as UTF-8. An invalid code point gives U+FFFD.
inline void append(std::string& out, uint32_t cp) {
    if (cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) cp = 0xFFFD;
    if (cp < 0x80) {
        out.push_back(static_cast<char>(cp));
    } else if (cp < 0x800) {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp < 0x10000) {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

// Appends the character at `pos` of `text` to `out`.
inline void appendChar(std::string& out, const std::string& text, size_t pos) {
    size_t len = charLengthAt(text, pos);
    if (len > 0) out.append(text, pos, len);
}

// True for spaces, tabs, newlines, and the Unicode spaces that occur in text. A no-break space
// (U+00A0, U+2007, U+202F) gives false, because it is part of a word.
inline bool isSpace(uint32_t cp) {
    if (cp < 0x80) return cp == ' ' || (cp >= '\t' && cp <= '\r');
    if (cp == 0x85 || cp == 0x1680 || cp == 0x2028 || cp == 0x2029 || cp == 0x205F || cp == 0x3000 ||
        cp == 0xFEFF) {
        return true;
    }
    if (cp == 0x2007 || cp == 0x202F) return false;
    return cp >= 0x2000 && cp <= 0x200A;
}

// True for letters, digits, underscore, and non-ASCII letters. Punctuation and spaces give false.
inline bool isWordChar(uint32_t cp) {
    if (cp < 0x80) {
        return (cp >= '0' && cp <= '9') || (cp >= 'a' && cp <= 'z') || (cp >= 'A' && cp <= 'Z') ||
               cp == '_';
    }
    if (isSpace(cp)) return false;
    if (cp >= 0xC0 && cp <= 0xFF) return true;  // Latin-1 letters
    if (cp == 0xAA || cp == 0xB5 || cp == 0xBA) return true;
    if (cp >= 0x80 && cp <= 0xBF) return false;  // Latin-1 symbols
    // General punctuation: only the right single quote is part of a word ("don’t").
    if (cp >= 0x2000 && cp <= 0x206F) return cp == 0x2019;
    if (cp >= 0x2190 && cp <= 0x2BFF) return false;  // arrows, math, symbols
    if (cp >= 0x3000 && cp <= 0x303F) return false;  // CJK punctuation
    if (cp >= 0xFF01 && cp <= 0xFF20) return false;  // full-width punctuation
    return true;
}

// Number of code points in the byte range [start, end).
inline size_t countChars(const std::string& text, size_t start, size_t end) {
    if (end > text.size()) end = text.size();
    size_t count = 0;
    for (size_t i = start; i < end;) {
        size_t len = charLengthAt(text, i);
        if (len == 0) break;
        i += len;
        count++;
    }
    return count;
}

// UTF-8 encoding of one code point. An invalid code point gives U+FFFD.
inline std::string encode(uint32_t cp) {
    std::string out;
    append(out, cp);
    return out;
}

}  // namespace utf8
