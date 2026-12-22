#include "line_layout.h"
#include "utf8.h"

#ifdef ESP_PLATFORM
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#endif
#include <algorithm>
#include <cstring>

namespace {

// Only a space or a tab ends a row. A no-break space (U+00A0) is part of the word.
bool isBreakSpace(uint32_t cp) {
    return cp == ' ' || cp == '\t';
}

// Compares blocks of bytes first. The byte loop runs only in the block that holds the difference.
size_t commonPrefixLength(const std::string& a, const std::string& b, size_t limit) {
    size_t i = 0;
    while (i < limit) {
        const size_t chunk = std::min<size_t>(256, limit - i);
        if (std::memcmp(a.data() + i, b.data() + i, chunk) != 0) {
            while (i < limit && a[i] == b[i]) i++;
            break;
        }
        i += chunk;
    }
    return i;
}

size_t commonSuffixLength(const std::string& a, const std::string& b, size_t limit) {
    size_t i = 0;
    while (i < limit) {
        const size_t chunk = std::min<size_t>(256, limit - i);
        if (std::memcmp(a.data() + a.size() - i - chunk, b.data() + b.size() - i - chunk, chunk) != 0) {
            while (i < limit && a[a.size() - 1 - i] == b[b.size() - 1 - i]) i++;
            break;
        }
        i += chunk;
    }
    return i;
}

}  // namespace

void LineLayout::configure(int32_t wrap_width, MeasureFn measure) {
    wrap_width_ = wrap_width > 0 ? wrap_width : (1 << 30);
    measure_ = std::move(measure);
    dirty_ = true;
}

int32_t LineLayout::charWidth(const char* text, size_t pos, size_t length) const {
    if (!measure_) return static_cast<int32_t>(length) * 8;
    return measure_(text + pos, length);
}

void LineLayout::wrapRange(const std::string& text, size_t start, size_t end,
                           std::vector<VisualRow>& out) const {
    const char* data = text.data();
#ifdef ESP_PLATFORM
    size_t next_pause = start + 65536;
#endif
    size_t para = start;
    bool more = true;
    while (more) {
        // A paragraph ends with a newline or with the end of the range.
        const size_t nl = text.find('\n', para);
        const bool has_newline = nl != utf8::npos && nl < end;
        const size_t para_end = has_newline ? nl + 1 : end;
        size_t content_end = has_newline ? nl : end;
        // A '\r' before the newline is part of the line break.
        if (content_end > para && text[content_end - 1] == '\r') content_end--;

        size_t pos = para;
        do {
#ifdef ESP_PLATFORM
            if (pos >= next_pause) {
                vTaskDelay(1);
                next_pause = pos + 65536;
            }
#endif
            // Wrap the row that starts at `pos`.
            size_t shown_end = content_end;
            size_t next_start = para_end;
            size_t i = pos;
            int32_t x = 0;
            bool prev_space = false;      // The character before `i` is a space or a tab
            size_t run_start = 0;         // Start of the whitespace run before `i`
            size_t word_start = pos;      // Start of the word that holds `i`
            size_t row_break = utf8::npos;  // Start of the first whitespace after a word on this row
            bool overflow = false;
            while (i < content_end) {
                const auto first = static_cast<unsigned char>(data[i]);
                const size_t len = first < 128 ? 1 : utf8::charLengthAt(text, i);
                const uint32_t cp = first < 128 ? first : utf8::decodeAt(text, i);
                const int32_t w = charWidth(data, i, len);
                if (i > pos && x + w > wrap_width_) {
                    // The character does not fit on this row.
                    overflow = true;
                    break;
                }
                const bool space = isBreakSpace(cp);
                if (space) {
                    if (!prev_space) run_start = i;
                } else {
                    if (prev_space && run_start > pos) row_break = run_start;
                    if (prev_space) word_start = i;
                }
                prev_space = space;
                x += w;
                i += len;
            }

            if (overflow) {
                if (isBreakSpace(utf8::decodeAt(text, i))) {
                    // A space does not fit. The row ends before the whitespace, and the whitespace
                    // is not shown.
                    shown_end = (prev_space && run_start > pos) ? run_start : i;
                    next_start = i;
                    while (next_start < content_end &&
                           isBreakSpace(utf8::decodeAt(text, next_start))) {
                        next_start = utf8::nextCharStart(text, next_start);
                    }
                    // Spaces at the end of the paragraph: this is the last row of the paragraph,
                    // and `next` has the line break.
                    if (next_start >= content_end) next_start = para_end;
                } else {
                    // A word does not fit. The row ends before the word when an earlier word is
                    // on the row. Else the row ends inside the word.
                    const bool can_break = prev_space ? run_start > pos : row_break != utf8::npos;
                    if (can_break) {
                        shown_end = prev_space ? run_start : row_break;
                        next_start = prev_space ? i : word_start;
                    } else {
                        shown_end = i;
                        next_start = i;
                    }
                }
            }
            out.push_back(VisualRow{pos, shown_end - pos, next_start});
            pos = next_start;
        } while (pos < content_end);

        para = para_end;
        // A newline starts a new paragraph, also an empty one at the end of the text. The cursor
        // can move to that paragraph. A range that ends inside the text stops at its end, because
        // the end is the start of a paragraph that does not change.
        more = para < end || (has_newline && para == end && end == text.size());
    }
}

void LineLayout::rebuild(const std::string& text) {
    rows_.clear();
    wrapRange(text, 0, text.size(), rows_);
    dirty_ = false;
    rows_text_length_ = text.size();
}

void LineLayout::update(const std::string& old_text, const std::string& new_text) {
    if (dirty_ || old_text.empty() || new_text.empty() || old_text.size() != rows_text_length_) {
        rebuild(new_text);
        return;
    }

    const size_t old_len = old_text.size();
    const size_t new_len = new_text.size();
    const size_t min_len = std::min(old_len, new_len);
    const size_t prefix = commonPrefixLength(old_text, new_text, min_len);
    const size_t suffix = commonSuffixLength(old_text, new_text, min_len - prefix);
    if (prefix == min_len && old_len == new_len) {
        // The text did not change.
        rows_text_length_ = new_len;
        return;
    }
    updateRange(old_text, new_text, prefix, suffix);
}

void LineLayout::applyEdit(std::string& mirror, const std::string& text, const TextChange& edit) {
    if (edit.position > mirror.size() || edit.removed > mirror.size() - edit.position ||
        edit.position > text.size() || edit.inserted > text.size() - edit.position ||
        mirror.size() - edit.removed != text.size() - edit.inserted ||
        dirty_ || rows_text_length_ != mirror.size() || mirror.empty() || text.empty()) {
        rebuild(text);
        mirror = text;
        return;
    }
    const size_t suffix = text.size() - edit.position - edit.inserted;
    updateRange(mirror, text, edit.position, suffix);
    mirror.replace(edit.position, edit.removed, text, edit.position, edit.inserted);
}

void LineLayout::updateRange(const std::string& old_text, const std::string& new_text,
                             size_t prefix, size_t suffix) {
    const size_t old_len = old_text.size();
    const size_t new_len = new_text.size();
    const size_t t_old = old_len - suffix;  // First byte of the unchanged end, in the old text
    const size_t t_new = new_len - suffix;

    // Start of the paragraph that holds the first difference.
    const size_t a_pos = prefix > 0 ? old_text.rfind('\n', prefix - 1) + 1 : 0;

    // End of the changed paragraphs. The end is a paragraph start in the unchanged end of both
    // texts, or the end of the text. `p_old` and `p_new` are offsets in the unchanged end.
    size_t p_old = suffix;
    size_t p_new = suffix;
    if (suffix > 0) {
        const size_t nl_old = old_text.find('\n', t_old > prefix ? t_old - 1 : prefix);
        const size_t nl_new = new_text.find('\n', t_new > prefix ? t_new - 1 : prefix);
        if (nl_old != utf8::npos) p_old = nl_old + 1 - t_old;
        if (nl_new != utf8::npos) p_new = nl_new + 1 - t_new;
    }
    const size_t p = std::max(p_old, p_new);
    const size_t b_old = t_old + p;
    const size_t b_new = t_new + p;

    // The rows of the old paragraphs are [first, last).
    const size_t first = posToRow(a_pos);
    const size_t last = b_old < old_len ? posToRow(b_old) : rows_.size();

    // A damaged cache gives a full wrap. This must not occur when the caller passes the correct
    // old text. The check prevents a damaged display after a program error.
    if (first >= rows_.size() || rows_[first].start != a_pos ||
        (last < rows_.size() && rows_[last].start != b_old)) {
        rebuild(new_text);
        return;
    }

    std::vector<VisualRow> changed;
    wrapRange(new_text, a_pos, b_new, changed);

    const ptrdiff_t delta = static_cast<ptrdiff_t>(new_len) - static_cast<ptrdiff_t>(old_len);
    if (delta == 0 && last - first == changed.size()) {
        std::copy(changed.begin(), changed.end(), rows_.begin() + first);
        return;
    }
    if (first != last) {
        rows_.erase(rows_.begin() + static_cast<ptrdiff_t>(first),
                    rows_.begin() + static_cast<ptrdiff_t>(last));
    }
    rows_.insert(rows_.begin() + static_cast<ptrdiff_t>(first), changed.begin(), changed.end());

    // The rows after the change show the same text at a new offset.
    for (size_t i = first + changed.size(); delta != 0 && i < rows_.size(); i++) {
        rows_[i].start = static_cast<size_t>(static_cast<ptrdiff_t>(rows_[i].start) + delta);
        rows_[i].next = static_cast<size_t>(static_cast<ptrdiff_t>(rows_[i].next) + delta);
    }
    rows_text_length_ = new_len;
}

size_t LineLayout::posToRow(size_t pos) const {
    if (rows_.empty()) return 0;
    // Binary search for the first row with `next > pos`.
    size_t lo = 0;
    size_t hi = rows_.size();
    while (lo < hi) {
        const size_t mid = lo + (hi - lo) / 2;
        if (rows_[mid].next > pos) {
            hi = mid;
        } else {
            lo = mid + 1;
        }
    }
    return lo < rows_.size() ? lo : rows_.size() - 1;
}

int32_t LineLayout::posToX(const std::string& text, size_t pos) const {
    if (rows_.empty() || rows_text_length_ != text.size()) return 0;
    if (pos > text.size()) pos = text.size();
    const VisualRow& row = rows_[posToRow(pos)];
    if (pos <= row.start) return 0;
    size_t end = pos;
    if (end > row.start + row.length && text[end - 1] == '\r') {
        --end;
    }
    return charWidth(text.data(), row.start, end - row.start);
}

size_t LineLayout::xToPos(const std::string& text, size_t row, int32_t x) const {
    if (row >= rows_.size()) return text.size();
    const VisualRow& r = rows_[row];
    if (r.start > text.size()) return text.size();
    const size_t end = std::min(r.start + r.length, text.size());
    if (x <= 0) return r.start;
    size_t pos = r.start;
    int32_t acc = 0;
    while (pos < end) {
        const size_t len = utf8::charLengthAt(text, pos);
        const int32_t w = charWidth(text.data(), pos, len);
        if (acc + w > x) {
            // `x` is in this character. The nearer half selects the side.
            if (w > 0 && (x - acc) * 2 >= w) pos += len;
            break;
        }
        acc += w;
        pos += len;
    }
    return pos;
}

size_t LineLayout::moveByRows(const std::string& text, size_t pos, int rows, int32_t* goal_x) const {
    if (rows_.empty() || rows == 0) return pos;
    if (pos > text.size()) pos = text.size();
    const size_t row = posToRow(pos);
    int32_t x = (goal_x && *goal_x >= 0) ? *goal_x : posToX(text, pos);
    int64_t target = static_cast<int64_t>(row) + rows;
    if (target < 0) target = 0;
    if (target >= static_cast<int64_t>(rows_.size())) target = static_cast<int64_t>(rows_.size()) - 1;
    if (target == static_cast<int64_t>(row)) {
        // The cursor stays on this row. The caller keeps its goal for the next move.
        if (goal_x) *goal_x = x;
        return pos;
    }
    if (goal_x) *goal_x = x;
    return xToPos(text, static_cast<size_t>(target), x);
}
