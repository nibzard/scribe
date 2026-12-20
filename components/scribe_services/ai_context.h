#pragma once

#include "../scribe_utils/utf8.h"
#include <string>

namespace ai_context {

// Reject over-budget requests before copying any part of the draft.
constexpr size_t kMaxContext = 16 * 1024;
constexpr size_t kMaxPrompt = 2048;
enum class Scope { Prompt, Selection, Paragraph, Manuscript };

struct Range {
    size_t start;
    size_t length;
    bool fits() const { return length <= kMaxContext; }
};

inline Range range(const std::string& text, Scope scope, size_t cursor, size_t start, size_t end) {
    switch (scope) {
        case Scope::Selection: return {start, end - start};
        case Scope::Manuscript: return {0, text.size()};
        case Scope::Paragraph: {
            const size_t first = cursor ? text.rfind('\n', cursor - 1) + 1 : 0;
            const size_t last = text.find('\n', cursor);
            return {first, (last == std::string::npos ? text.size() : last) - first};
        }
        default: return {0, 0};
    }
}

inline size_t words(const std::string& text, Range r) {
    size_t count = 0;
    bool previous = false;
    for (size_t i = r.start; i < r.start + r.length; i += utf8::charLengthAt(text, i)) {
        const bool current = !utf8::isSpace(utf8::decodeAt(text, i));
        if (current && !previous) ++count;
        previous = current;
    }
    return count;
}

inline bool build(const std::string& prompt, const std::string& text, Range r, std::string& out) {
    out.clear();
    if (prompt.empty() || prompt.size() > kMaxPrompt || !r.fits() ||
        r.start > text.size() || r.length > text.size() - r.start ||
        prompt.find('\0') != std::string::npos) return false;
    if (r.length && text.find('\0', r.start) < r.start + r.length) return false;
    out = prompt;
    if (r.length) out.append("\n# TEXT\n").append(text, r.start, r.length);
    return true;
}

}  // namespace ai_context
