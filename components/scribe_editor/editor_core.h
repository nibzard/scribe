#pragma once

#include "line_layout.h"
#include "piece_table.h"
#include "selection.h"
#include "undo_stack.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// Cursor position. Offsets are byte offsets in the text.
struct Cursor {
    size_t pos = 0;   // Byte offset in the text
    size_t line = 0;  // Paragraph index. The first paragraph is 0.
    size_t col = 0;   // Code points from the start of the paragraph
};

// Snapshot for background saves
struct EditorSnapshot {
    std::string project_id;
    PieceTableSnapshot table;
    size_t word_count;
    size_t cursor_pos;
    uint64_t revision;
};

// Editor mode
enum class EditorMode {
    DRAFT,      // Basic editing
    REVISE      // With replace, go to heading, etc.
};

// Main editor class. All positions are byte offsets in UTF-8 text.
// Cursor movement and deletion work on UTF-8 characters, thus they do not split a character.
class EditorCore {
public:
    EditorCore();

    // Document operations
    void load(const std::string& text);
    std::string getText() const { return text_cache_; }

    // The full text without a copy. The reference is valid until the next edit or load.
    const std::string& textRef() const { return text_cache_; }

    std::string getSelectedText() const;
    EditorSnapshot createSnapshot(const std::string& project_id) const;

    // Row navigation. The view sets a navigator. With a navigator, Up, Down, PageUp, and PageDown
    // move by screen rows. Without a navigator, they move by paragraphs.
    void setRowNavigator(RowNavigator* navigator) { row_navigator_ = navigator; }

    // Cursor operations
    void moveCursor(size_t pos);
    void moveCursorRelative(int delta);   // By `delta` characters. A negative value moves left.
    void moveCursorLine(int delta);       // By `delta` rows. A negative value moves up.
    void moveCursorPage(int direction);   // By one screen page. -1 up, 1 down.
    void moveCursorRelativeSelect(int delta);
    void moveCursorLineSelect(int delta);
    void moveCursorPageSelect(int direction);
    void moveCursorWord(int direction);  // -1 left, 1 right
    // Extends the selection by one word. The start of the selection stays. -1 left, 1 right
    void moveCursorWordSelect(int direction);
    void moveCursorLineEnd();
    void moveCursorLineStart();
    void moveCursorDocumentStart();
    void moveCursorDocumentEnd();

    // Selection operations
    void selectRange(size_t start, size_t end);
    void selectWord();
    void selectAll();
    void clearSelection();
    bool hasSelection() const { return selection_.isActive(); }

    // Edit operations. Each operation is one undo step.
    // Replaces the selection when there is one. The function returns false and changes
    // nothing when the document would grow past `kMaxDocumentBytes`: the device must not
    // make a document that it cannot open again. `consumeEditRefused` tells the UI.
    bool insert(const std::string& text);
    void deleteSelection();
    void deleteChar(int direction);   // -1 backspace, 1 delete. Removes one character.
    void deleteWord(int direction);   // -1 ctrl+backspace, 1 ctrl+delete

    // Undo/redo
    void undo();
    void redo();
    bool canUndo() const { return undo_stack_.canUndo(); }
    bool canRedo() const { return undo_stack_.canRedo(); }
    void setUndoLimits(size_t max_commands, size_t max_text_bytes) {
        undo_stack_.setLimits(max_commands, max_text_bytes);
    }
    // True one time after an edit with more text than the undo limit: the device applied
    // the edit, but the user cannot undo it, and the undo history before it is gone. The UI
    // tells the user. The function clears the flag.
    bool consumeUndoHistoryLost() {
        const bool lost = undo_history_lost_;
        undo_history_lost_ = false;
        return lost;
    }
    // True one time after an edit that the device refused because the document is at its
    // size limit. The function clears the flag.
    bool consumeEditRefused() {
        const bool refused = edit_refused_;
        edit_refused_ = false;
        return refused;
    }

    // The matches of a text in the document, in order and without overlap. A match can start
    // inside a multi-byte character: `moveCursor` then puts the caret at the start of that
    // character.
    struct Match {
        size_t start;
        size_t end;
    };
    std::vector<Match> find(const std::string& query) const;

    // State accessors
    const Cursor& getCursor() const { return cursor_; }
    const Selection& getSelection() const { return selection_; }
    size_t getLength() const { return text_cache_.length(); }
    size_t getLineCount() const { return line_count_; }
    size_t getWordCount() const { return word_count_; }
    EditorMode getMode() const { return mode_; }
    void setMode(EditorMode mode) { mode_ = mode; }

    // Revision counter (increments on text changes)
    const TextChange* changeSince(uint64_t revision) const {
        return has_change_ && revision + 1 == revision_ ? &change_ : nullptr;
    }
    uint64_t getRevision() const { return revision_; }

private:
    PieceTable piece_table_;
    UndoStack undo_stack_;
    // Set when `undo_stack_.push` refuses a command. See `consumeUndoHistoryLost`.
    bool undo_history_lost_ = false;
    // Set when `insert` refuses an edit. See `consumeEditRefused`.
    bool edit_refused_ = false;
    Cursor cursor_;
    Selection selection_;
    EditorMode mode_;

    // Copy of the full text. It changes with each edit, thus a read does not copy the text.
    std::string text_cache_;

    size_t line_count_ = 1;
    size_t word_count_ = 0;
    uint64_t revision_ = 0;
    TextChange change_{};
    bool has_change_ = false;

    // Row navigation
    RowNavigator* row_navigator_ = nullptr;
    int32_t goal_x_ = -1;  // Wanted x position for a move by rows. A negative value resets it.
    static constexpr int kFallbackPageRows = 20;

    // Last computed (position, line) pair. updateCursorLineCol() counts newlines from there.
    size_t anchor_pos_ = 0;
    size_t anchor_line_ = 0;
    bool anchor_valid_ = false;

    // Updates the text, the piece table, and the counts for one edit. The function does not
    // change the cursor, the selection, or the undo stack.
    void editText(size_t pos, size_t removed_len, const std::string& inserted);

    // Removes [start, end) and records one undo command.
    void removeRange(size_t start, size_t end);

    // Position for a word movement (see moveCursorWord and deleteWord).
    size_t wordBoundary(size_t pos, int direction) const;

    // Number of words that an edit at [pos, pos + removed_len) can change.
    size_t windowWordCount(size_t pos, size_t removed_len) const;
    void updateWordCount();
    void updateCursorLineCol();
    size_t calculateLineMoveTarget(int delta) const;
    void moveCursorVertical(int rows, bool extend_selection);
};
