#include "editor_core.h"
#include "utf8.h"

#include <algorithm>

namespace {

size_t countNewlines(const std::string& text, size_t start, size_t end) {
    size_t count = 0;
    for (size_t i = start; i < end; i++) {
        if (text[i] == '\n') count++;
    }
    return count;
}

// 0 = space, 1 = word character, 2 = punctuation
int charClass(const std::string& text, size_t pos) {
    const uint32_t cp = utf8::decodeAt(text, pos);
    if (utf8::isSpace(cp)) return 0;
    return utf8::isWordChar(cp) ? 1 : 2;
}

size_t countWords(const std::string& text, size_t start, size_t end) {
    size_t count = 0;
    bool in_word = false;
    for (size_t i = start; i < end;) {
        const auto first = static_cast<unsigned char>(text[i]);
        const size_t len = first < 128 ? 1 : utf8::charLengthAt(text, i);
        if (utf8::isSpace(first < 128 ? first : utf8::decodeAt(text, i))) {
            in_word = false;
        } else if (!in_word) {
            in_word = true;
            count++;
        }
        i += len;
    }
    return count;
}

}  // namespace

EditorCore::EditorCore() : mode_(EditorMode::DRAFT) {
    cursor_ = Cursor{0, 0, 0};
}

void EditorCore::load(const std::string& text) {
    has_change_ = false;
    piece_table_.load(text);
    text_cache_ = text;
    cursor_ = Cursor{0, 0, 0};
    selection_ = Selection{0, 0};
    undo_stack_.clear();
    undo_history_lost_ = false;
    edit_refused_ = false;
    line_count_ = 1 + countNewlines(text, 0, text.size());
    updateWordCount();
    anchor_valid_ = false;
    goal_x_ = -1;
    updateCursorLineCol();
    revision_++;
}

std::string EditorCore::getSelectedText() const {
    if (!hasSelection()) {
        return "";
    }
    return text_cache_.substr(selection_.min(), selection_.length());
}

EditorSnapshot EditorCore::createSnapshot(const std::string& project_id) const {
    return EditorSnapshot{
        .project_id = project_id,
        .table = piece_table_.createSnapshot(),
        .word_count = word_count_,
        .cursor_pos = cursor_.pos,
        .revision = revision_
    };
}

// ============================================================================
// Cursor movement
// ============================================================================

void EditorCore::moveCursor(size_t pos) {
    if (pos > text_cache_.length()) pos = text_cache_.length();
    // A position that a caller reads from storage can be inside a UTF-8 character.
    cursor_.pos = utf8::charStart(text_cache_, pos);
    clearSelection();
    goal_x_ = -1;
    updateCursorLineCol();
}

void EditorCore::moveCursorRelative(int delta) {
    const std::string& text = text_cache_;
    size_t pos = cursor_.pos;
    if (delta < 0) {
        for (int i = 0; i < -delta && pos > 0; i++) {
            pos = utf8::prevCharStart(text, pos);
        }
    } else {
        for (int i = 0; i < delta && pos < text.length(); i++) {
            pos = utf8::nextCharStart(text, pos);
        }
    }
    moveCursor(pos);
}

void EditorCore::moveCursorLine(int delta) {
    moveCursorVertical(delta, false);
}

void EditorCore::moveCursorPage(int direction) {
    int rows = kFallbackPageRows;
    if (row_navigator_) {
        rows = row_navigator_->visibleRows() - 1;  // One row stays visible, for orientation
        if (rows < 1) rows = 1;
    }
    moveCursorVertical(direction < 0 ? -rows : rows, false);
}

void EditorCore::moveCursorRelativeSelect(int delta) {
    const std::string& text = text_cache_;
    size_t pos = cursor_.pos;
    if (delta < 0) {
        for (int i = 0; i < -delta && pos > 0; i++) {
            pos = utf8::prevCharStart(text, pos);
        }
    } else {
        for (int i = 0; i < delta && pos < text.length(); i++) {
            pos = utf8::nextCharStart(text, pos);
        }
    }

    if (!hasSelection()) {
        selection_.start = cursor_.pos;
    }
    selection_.end = pos;
    cursor_.pos = pos;
    goal_x_ = -1;
    updateCursorLineCol();
}

void EditorCore::moveCursorLineSelect(int delta) {
    moveCursorVertical(delta, true);
}

void EditorCore::moveCursorPageSelect(int direction) {
    int rows = kFallbackPageRows;
    if (row_navigator_) {
        rows = row_navigator_->visibleRows() - 1;
        if (rows < 1) rows = 1;
    }
    moveCursorVertical(direction < 0 ? -rows : rows, true);
}

void EditorCore::moveCursorVertical(int rows, bool extend_selection) {
    size_t target;
    if (row_navigator_) {
        target = row_navigator_->moveByRows(text_cache_, cursor_.pos, rows, &goal_x_);
    } else {
        goal_x_ = -1;
        target = calculateLineMoveTarget(rows);
    }

    const size_t origin = cursor_.pos;
    cursor_.pos = std::min(target, text_cache_.length());
    if (extend_selection) {
        if (!hasSelection()) {
            selection_.start = origin;
        }
        selection_.end = cursor_.pos;
    } else {
        selection_.start = selection_.end = cursor_.pos;
    }
    updateCursorLineCol();
}

size_t EditorCore::wordBoundary(size_t pos, int direction) const {
    const std::string& text = text_cache_;
    const size_t length = text.length();
    if (direction > 0) {
        // Skip the word, then the punctuation, then the spaces.
        while (pos < length && charClass(text, pos) == 1) pos = utf8::nextCharStart(text, pos);
        while (pos < length && charClass(text, pos) == 2) pos = utf8::nextCharStart(text, pos);
        while (pos < length && charClass(text, pos) == 0) pos = utf8::nextCharStart(text, pos);
    } else {
        if (pos == 0) return 0;
        pos = utf8::prevCharStart(text, pos);
        while (pos > 0 && charClass(text, pos) == 0) pos = utf8::prevCharStart(text, pos);
        while (pos > 0 && charClass(text, pos) == 2) pos = utf8::prevCharStart(text, pos);
        while (pos > 0 && charClass(text, utf8::prevCharStart(text, pos)) == 1) {
            pos = utf8::prevCharStart(text, pos);
        }
    }
    return pos;
}

void EditorCore::moveCursorWord(int direction) {
    moveCursor(wordBoundary(cursor_.pos, direction));
}

void EditorCore::moveCursorLineEnd() {
    const size_t pos = text_cache_.find('\n', cursor_.pos);
    moveCursor(pos == std::string::npos ? text_cache_.length() : pos);
}

void EditorCore::moveCursorLineStart() {
    size_t pos = cursor_.pos;
    while (pos > 0 && text_cache_[pos - 1] != '\n') pos--;
    moveCursor(pos);
}

void EditorCore::moveCursorDocumentStart() {
    moveCursor(0);
}

void EditorCore::moveCursorDocumentEnd() {
    moveCursor(text_cache_.length());
}

// ============================================================================
// Selection
// ============================================================================

void EditorCore::selectRange(size_t start, size_t end) {
    const size_t length = text_cache_.length();
    if (start > length) start = length;
    if (end > length) end = length;
    // Both ends must be at the start of a character, else an edit splits a character.
    start = utf8::charStart(text_cache_, start);
    end = utf8::charStart(text_cache_, end);
    selection_.start = start;
    selection_.end = end;
    cursor_.pos = end;
    goal_x_ = -1;
    updateCursorLineCol();
}

void EditorCore::selectWord() {
    const std::string& text = text_cache_;
    size_t start = utf8::charStart(text, cursor_.pos);
    size_t end = start;
    while (start > 0 && utf8::isWordChar(utf8::decodeAt(text, utf8::prevCharStart(text, start)))) {
        start = utf8::prevCharStart(text, start);
    }
    while (end < text.length() && utf8::isWordChar(utf8::decodeAt(text, end))) {
        end = utf8::nextCharStart(text, end);
    }
    selectRange(start, end);
}

void EditorCore::selectAll() {
    selectRange(0, text_cache_.length());
}

void EditorCore::clearSelection() {
    selection_.start = selection_.end = cursor_.pos;
}

// ============================================================================
// Edits
// ============================================================================

void EditorCore::editText(size_t pos, size_t removed_len, const std::string& inserted) {
    if (removed_len == 0 && inserted.empty()) return;

    // The word count changes only in the words that touch the edit.
    const size_t old_words = windowWordCount(pos, removed_len);
    const size_t removed_newlines = countNewlines(text_cache_, pos, pos + removed_len);

    if (removed_len > 0) {
        piece_table_.remove(pos, pos + removed_len);
    }
    if (!inserted.empty()) {
        piece_table_.insert(pos, inserted);
    }
    piece_table_.maybeCompact();

    text_cache_.replace(pos, removed_len, inserted);
    change_ = {pos, removed_len, inserted.size()};
    has_change_ = true;

    const size_t new_words = windowWordCount(pos, inserted.length());
    word_count_ = (word_count_ + new_words) - old_words;
    const size_t inserted_newlines = countNewlines(inserted, 0, inserted.length());
    line_count_ = (line_count_ + inserted_newlines) - removed_newlines;

    // The line anchor moves with the text after the edit.
    if (anchor_valid_) {
        if (anchor_pos_ >= pos + removed_len) {
            anchor_pos_ = (anchor_pos_ - removed_len) + inserted.length();
            anchor_line_ = (anchor_line_ + inserted_newlines) - removed_newlines;
        } else if (anchor_pos_ > pos) {
            anchor_valid_ = false;
        }
    }
    goal_x_ = -1;
    revision_++;
}

bool EditorCore::insert(const std::string& text) {
    if (text.empty()) {
        if (hasSelection()) {
            deleteSelection();
        }
        return true;
    }

    const bool replaces = hasSelection();
    const size_t pos = replaces ? selection_.min() : cursor_.pos;
    const size_t removed_len = replaces ? selection_.length() : 0;
    const size_t remaining = getLength() - removed_len;
    const size_t added_lines = countNewlines(text, 0, text.size());
    if (remaining > kMaxDocumentBytes || text.size() > kMaxDocumentBytes - remaining ||
        (line_count_ + added_lines > kMaxDocumentLines &&
         line_count_ + added_lines - countNewlines(text_cache_, pos, pos + removed_len) > kMaxDocumentLines)) {
        // The document is at the size limit of the device. The edit does not go in: a larger
        // document could not be read back from the card.
        edit_refused_ = true;
        return false;
    }
    const bool undoable =
        (replaces ? (removed_len <= UndoStack::kMaxUndoableEditBytes &&
                     text.size() <= UndoStack::kMaxUndoableEditBytes - removed_len)
                  : (text.size() <= UndoStack::kMaxUndoableEditBytes));
    std::string replaced = (replaces && undoable) ? text_cache_.substr(pos, removed_len) : std::string();

    const bool extend_line = !replaces && !added_lines;
    editText(pos, removed_len, text);

    // The replacement of the selection is one undo step. A user sees "type over a word" as one
    // action, thus one undo brings the word back.
    if (!undoable) {
        undo_stack_.clear();
        undo_history_lost_ = true;
    } else if (replaces) {
        undo_history_lost_ |= !undo_stack_.push(
            Command{CommandType::REPLACE, pos, text, removed_len, std::move(replaced)});
    } else {
        undo_history_lost_ |= !undo_stack_.push(
            Command{CommandType::INSERT, pos, text, text.length(), std::string()});
    }

    cursor_.pos = pos + text.length();
    selection_.start = selection_.end = cursor_.pos;
    if (extend_line) {
        // editText already advanced the line anchor with the insertion.
        cursor_.col += utf8::countChars(text, 0, text.size());
    } else {
        updateCursorLineCol();
    }
    return true;
}

void EditorCore::deleteSelection() {
    if (!hasSelection()) return;
    removeRange(selection_.min(), selection_.max());
}

void EditorCore::removeRange(size_t start, size_t end) {
    if (end > text_cache_.length()) end = text_cache_.length();
    if (start >= end) return;

    const size_t length = end - start;
    const bool undoable = length <= UndoStack::kMaxUndoableEditBytes;
    std::string deleted = undoable ? text_cache_.substr(start, length) : std::string();
    editText(start, length, "");
    if (!undoable) {
        undo_stack_.clear();
        undo_history_lost_ = true;
    } else {
        undo_history_lost_ |= !undo_stack_.push(
            Command{CommandType::DELETE, start, std::move(deleted), length, std::string()});
    }

    cursor_.pos = start;
    clearSelection();
    updateCursorLineCol();
}

void EditorCore::deleteChar(int direction) {
    if (hasSelection()) {
        deleteSelection();
        return;
    }

    const std::string& text = text_cache_;
    if (direction < 0) {  // Backspace: remove the character before the cursor
        if (cursor_.pos == 0) return;
        const size_t start = utf8::prevCharStart(text, cursor_.pos);
        removeRange(start, cursor_.pos);
    } else {  // Delete: remove the character at the cursor
        if (cursor_.pos >= text.length()) return;
        removeRange(cursor_.pos, utf8::nextCharStart(text, cursor_.pos));
    }
}

void EditorCore::deleteWord(int direction) {
    if (hasSelection()) {
        deleteSelection();
        return;
    }
    const size_t boundary = wordBoundary(cursor_.pos, direction);
    if (boundary == cursor_.pos) return;
    removeRange(std::min(boundary, cursor_.pos), std::max(boundary, cursor_.pos));
}

// ============================================================================
// Undo and redo
// ============================================================================

void EditorCore::undo() {
    if (!canUndo()) return;
    const Command cmd = undo_stack_.undo();

    if (cmd.type == CommandType::INSERT) {
        editText(cmd.position, cmd.length, "");
        cursor_.pos = cmd.position;
    } else if (cmd.type == CommandType::DELETE) {
        editText(cmd.position, 0, cmd.text);
        cursor_.pos = cmd.position + cmd.length;
    } else if (cmd.type == CommandType::REPLACE) {
        editText(cmd.position, cmd.text.length(), cmd.replaced_text);
        cursor_.pos = cmd.position + cmd.replaced_text.length();
    }

    clearSelection();
    updateCursorLineCol();
}

void EditorCore::redo() {
    if (!canRedo()) return;
    const Command cmd = undo_stack_.redo();

    if (cmd.type == CommandType::INSERT) {
        editText(cmd.position, 0, cmd.text);
        cursor_.pos = cmd.position + cmd.length;
    } else if (cmd.type == CommandType::DELETE) {
        editText(cmd.position, cmd.length, "");
        cursor_.pos = cmd.position;
    } else if (cmd.type == CommandType::REPLACE) {
        editText(cmd.position, cmd.length, cmd.text);
        cursor_.pos = cmd.position + cmd.text.length();
    }

    clearSelection();
    updateCursorLineCol();
}

// ============================================================================
// Find
// ============================================================================

std::vector<EditorCore::Match> EditorCore::find(const std::string& query) const {
    std::vector<Match> matches;
    if (query.empty()) return matches;

    size_t pos = 0;
    while ((pos = text_cache_.find(query, pos)) != std::string::npos) {
        matches.push_back({pos, pos + query.length()});
        pos += query.length();
    }
    return matches;
}

size_t EditorCore::findNext(const std::string& query, size_t from) const {
    if (query.empty()) return from;
    const size_t pos = text_cache_.find(query, from);
    return (pos != std::string::npos) ? pos : from;
}

size_t EditorCore::findPrev(const std::string& query, size_t from) const {
    if (query.empty()) return from;
    const size_t pos = text_cache_.rfind(query, from);
    return (pos != std::string::npos) ? pos : from;
}

// ============================================================================
// Counts and cursor line
// ============================================================================

size_t EditorCore::windowWordCount(size_t pos, size_t removed_len) const {
    // A word starts at a transition from whitespace to non-whitespace.
    // Include one unchanged character on each side. The left edge contributes
    // the same count before and after the edit, even in a very long word.
    const std::string& text = text_cache_;
    const size_t start = pos ? utf8::prevCharStart(text, pos) : 0;
    size_t end = pos + removed_len;
    if (end < text.size()) end = utf8::nextCharStart(text, end);
    return countWords(text, start, end);
}

void EditorCore::updateWordCount() {
    word_count_ = countWords(text_cache_, 0, text_cache_.length());
}

void EditorCore::updateCursorLineCol() {
    const std::string& text = text_cache_;
    const size_t pos = std::min(cursor_.pos, text.length());
    cursor_.pos = pos;

    // Count the newlines from the last computed position, not from the start of the text.
    size_t line = 0;
    if (anchor_valid_ && pos >= anchor_pos_) {
        line = anchor_line_ + countNewlines(text, anchor_pos_, pos);
    } else if (anchor_valid_) {
        line = anchor_line_ - countNewlines(text, pos, anchor_pos_);
    } else {
        line = countNewlines(text, 0, pos);
    }

    const size_t line_start = pos > 0 ? text.rfind('\n', pos - 1) + 1 : 0;
    cursor_.line = line;
    cursor_.col = utf8::countChars(text, line_start, pos);
    anchor_pos_ = pos;
    anchor_line_ = line;
    anchor_valid_ = true;
}

size_t EditorCore::calculateLineMoveTarget(int delta) const {
    if (delta == 0) return cursor_.pos;

    const std::string& text = text_cache_;

    // Start of the paragraph that is `delta` paragraphs away.
    size_t line_start = cursor_.pos > 0 ? text.rfind('\n', cursor_.pos - 1) + 1 : 0;
    if (delta > 0) {
        for (int i = 0; i < delta; i++) {
            const size_t nl = text.find('\n', line_start);
            if (nl == std::string::npos) break;  // The cursor is on the last paragraph
            line_start = nl + 1;
        }
    } else {
        for (int i = 0; i < -delta && line_start > 0; i++) {
            // The byte before a paragraph start is a newline. Search before that newline.
            line_start = line_start >= 2 ? text.rfind('\n', line_start - 2) + 1 : 0;
        }
    }

    const size_t line_end = std::min(text.find('\n', line_start), text.length());
    const size_t target_col = std::min(cursor_.col, utf8::countChars(text, line_start, line_end));
    size_t offset = 0;
    for (size_t i = 0; i < target_col; i++) {
        offset += std::max<size_t>(1, utf8::charLengthAt(text, line_start + offset));
    }
    return line_start + offset;
}
