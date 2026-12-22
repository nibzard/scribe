// Unit tests for EditorCore implementation
// Tests cursor movement, selection, editing, undo/redo, and search helpers

#include <unity.h>
#include "editor_core.h"
#include <string>

// Unity test fixtures
void setUp(void) {}
void tearDown(void) {}

// ============================================================================
// Load and State Tests
// ============================================================================

void test_load_sets_counts_and_cursor(void) {
    EditorCore editor;
    editor.load("one two\nthree");

    TEST_ASSERT_EQUAL_STRING("one two\nthree", editor.getText().c_str());

    const Cursor& cursor = editor.getCursor();
    TEST_ASSERT_EQUAL(0, cursor.pos);
    TEST_ASSERT_EQUAL(0, cursor.line);
    TEST_ASSERT_EQUAL(0, cursor.col);

    TEST_ASSERT_EQUAL(2, editor.getLineCount());
    TEST_ASSERT_EQUAL(3, editor.getWordCount());
}

// ============================================================================
// Cursor Movement Tests
// ============================================================================

void test_move_cursor_relative_bounds(void) {
    EditorCore editor;
    editor.load("abc");

    editor.moveCursorRelative(-1);
    TEST_ASSERT_EQUAL(0, editor.getCursor().pos);

    editor.moveCursorRelative(5);
    TEST_ASSERT_EQUAL(3, editor.getCursor().pos);

    editor.moveCursorRelative(-2);
    TEST_ASSERT_EQUAL(1, editor.getCursor().pos);
}

void test_move_cursor_word(void) {
    EditorCore editor;
    editor.load("hello world");

    editor.moveCursor(0);
    editor.moveCursorWord(1);
    TEST_ASSERT_EQUAL(6, editor.getCursor().pos);

    editor.moveCursorWord(-1);
    TEST_ASSERT_EQUAL(0, editor.getCursor().pos);
}

// Ctrl+Shift+Left and Ctrl+Shift+Right select the text word by word (issue #29). The
// boundary is the boundary of `moveCursorWord`: the spaces after a word are a part of it.
void test_move_cursor_word_select(void) {
    EditorCore editor;
    editor.load("hello world, again");

    editor.moveCursor(0);
    editor.moveCursorWordSelect(1);
    TEST_ASSERT_EQUAL_STRING("hello ", editor.getSelectedText().c_str());
    TEST_ASSERT_EQUAL(6, editor.getCursor().pos);

    // The punctuation and the spaces after the word are in the selection.
    editor.moveCursorWordSelect(1);
    TEST_ASSERT_EQUAL_STRING("hello world, ", editor.getSelectedText().c_str());
    TEST_ASSERT_EQUAL(13, editor.getCursor().pos);

    // The start of the selection stays when the user goes back.
    editor.moveCursorWordSelect(-1);
    TEST_ASSERT_EQUAL_STRING("hello ", editor.getSelectedText().c_str());
    TEST_ASSERT_EQUAL(6, editor.getCursor().pos);

    // At the start of the selection, the selection ends. The ends of the document stop it.
    editor.moveCursorWordSelect(-1);
    TEST_ASSERT_FALSE(editor.hasSelection());
    editor.moveCursorWordSelect(-1);
    TEST_ASSERT_FALSE(editor.hasSelection());
    TEST_ASSERT_EQUAL(0, editor.getCursor().pos);

    editor.moveCursorDocumentEnd();
    editor.moveCursorWordSelect(1);
    TEST_ASSERT_FALSE(editor.hasSelection());
    TEST_ASSERT_EQUAL(18, editor.getCursor().pos);
}

void test_move_cursor_word_select_from_the_middle_of_a_word(void) {
    EditorCore editor;
    editor.load("hello world");

    // To the right: the rest of the word and the spaces.
    editor.moveCursor(3);
    editor.moveCursorWordSelect(1);
    TEST_ASSERT_EQUAL_STRING("lo ", editor.getSelectedText().c_str());

    // To the left: from the start of the word to the cursor.
    editor.clearSelection();
    editor.moveCursor(9);  // "hello wor|ld"
    editor.moveCursorWordSelect(-1);
    TEST_ASSERT_EQUAL_STRING("wor", editor.getSelectedText().c_str());
    TEST_ASSERT_EQUAL(6, editor.getCursor().pos);

    // An edit replaces the selection.
    editor.insert("X");
    TEST_ASSERT_EQUAL_STRING("hello Xld", editor.getText().c_str());
}

void test_utf8_word_select(void) {
    EditorCore editor;
    // "Župa voda": Ž is 2 bytes. Ž=0..1 u=2 p=3 a=4 ' '=5 v=6
    editor.load("\xC5\xBD"
                "upa voda");

    editor.moveCursor(0);
    editor.moveCursorWordSelect(1);
    TEST_ASSERT_EQUAL_STRING("\xC5\xBD"
                             "upa ",
                             editor.getSelectedText().c_str());
    TEST_ASSERT_EQUAL(6, editor.getCursor().pos);

    // Past the start of the selection, the selection grows to the other side: only Ž.
    editor.moveCursor(2);
    editor.moveCursorWordSelect(1);
    TEST_ASSERT_EQUAL_STRING("upa ", editor.getSelectedText().c_str());
    editor.moveCursorWordSelect(-1);
    TEST_ASSERT_EQUAL_STRING("\xC5\xBD", editor.getSelectedText().c_str());
    TEST_ASSERT_EQUAL(0, editor.getCursor().pos);
}

void test_move_cursor_line_clamps_column(void) {
    EditorCore editor;
    editor.load("abcd\nxy\n12345");

    editor.moveCursor(12);  // line 2, col 4
    const Cursor& start = editor.getCursor();
    TEST_ASSERT_EQUAL(2, start.line);
    TEST_ASSERT_EQUAL(4, start.col);

    editor.moveCursorLine(-1);
    const Cursor& after = editor.getCursor();
    TEST_ASSERT_EQUAL(1, after.line);
    TEST_ASSERT_EQUAL(2, after.col);
    TEST_ASSERT_EQUAL(7, after.pos);  // end of "xy"
}

void test_move_cursor_line_start_end(void) {
    EditorCore editor;
    editor.load("abc\ndef");

    editor.moveCursor(2);
    editor.moveCursorLineStart();
    TEST_ASSERT_EQUAL(0, editor.getCursor().pos);

    editor.moveCursor(1);
    editor.moveCursorLineEnd();
    TEST_ASSERT_EQUAL(3, editor.getCursor().pos);

    editor.moveCursor(5);
    editor.moveCursorLineStart();
    TEST_ASSERT_EQUAL(4, editor.getCursor().pos);
    editor.moveCursorLineEnd();
    TEST_ASSERT_EQUAL(7, editor.getCursor().pos);
}

// ============================================================================
// Selection Tests
// ============================================================================

void test_select_range_and_text(void) {
    EditorCore editor;
    editor.load("hello world");

    editor.selectRange(6, 11);
    TEST_ASSERT_TRUE(editor.hasSelection());
    TEST_ASSERT_EQUAL_STRING("world", editor.getSelectedText().c_str());

    editor.selectRange(11, 6);
    TEST_ASSERT_EQUAL_STRING("world", editor.getSelectedText().c_str());
}

void test_select_word_and_all(void) {
    EditorCore editor;
    editor.load("hello, world");

    editor.moveCursor(1);
    editor.selectWord();
    TEST_ASSERT_EQUAL_STRING("hello", editor.getSelectedText().c_str());

    editor.selectAll();
    TEST_ASSERT_EQUAL_STRING("hello, world", editor.getSelectedText().c_str());
}

void test_move_cursor_relative_select(void) {
    EditorCore editor;
    editor.load("abcd");

    editor.moveCursor(1);
    editor.moveCursorRelativeSelect(2);
    TEST_ASSERT_TRUE(editor.hasSelection());
    TEST_ASSERT_EQUAL_STRING("bc", editor.getSelectedText().c_str());
    TEST_ASSERT_EQUAL(3, editor.getCursor().pos);

    editor.moveCursorRelativeSelect(-2);
    TEST_ASSERT_FALSE(editor.hasSelection());
    TEST_ASSERT_EQUAL(1, editor.getCursor().pos);
}

void test_move_cursor_line_select(void) {
    EditorCore editor;
    editor.load("abcd\nxy\n12345");

    editor.moveCursor(2);
    editor.moveCursorLineSelect(1);
    TEST_ASSERT_TRUE(editor.hasSelection());
    TEST_ASSERT_EQUAL_STRING("cd\nxy", editor.getSelectedText().c_str());
    TEST_ASSERT_EQUAL(7, editor.getCursor().pos);
}

// ============================================================================
// Edit Tests
// ============================================================================

void test_insert_replaces_selection(void) {
    EditorCore editor;
    editor.load("hello world");

    editor.selectRange(0, 5);
    editor.insert("hi");

    TEST_ASSERT_EQUAL_STRING("hi world", editor.getText().c_str());
    TEST_ASSERT_FALSE(editor.hasSelection());
    TEST_ASSERT_EQUAL(2, editor.getCursor().pos);
}

void test_delete_selection(void) {
    EditorCore editor;
    editor.load("hello world");

    editor.selectRange(5, 11);
    editor.deleteSelection();

    TEST_ASSERT_EQUAL_STRING("hello", editor.getText().c_str());
    TEST_ASSERT_FALSE(editor.hasSelection());
    TEST_ASSERT_EQUAL(5, editor.getCursor().pos);
}

void test_delete_char_backspace(void) {
    EditorCore editor;
    editor.load("abc");

    editor.moveCursor(2);
    editor.deleteChar(-1);

    TEST_ASSERT_EQUAL_STRING("ac", editor.getText().c_str());
    TEST_ASSERT_EQUAL(1, editor.getCursor().pos);
}

void test_delete_char_forward(void) {
    EditorCore editor;
    editor.load("abc");

    editor.moveCursor(1);
    editor.deleteChar(1);

    TEST_ASSERT_EQUAL_STRING("ac", editor.getText().c_str());
    TEST_ASSERT_EQUAL(1, editor.getCursor().pos);
}

void test_delete_word_forward(void) {
    EditorCore editor;
    editor.load("hello, world");

    editor.moveCursor(0);
    editor.deleteWord(1);

    TEST_ASSERT_EQUAL_STRING("world", editor.getText().c_str());
    TEST_ASSERT_EQUAL(0, editor.getCursor().pos);
}

void test_delete_word_backward(void) {
    EditorCore editor;
    editor.load("hello world");

    editor.moveCursor(editor.getLength());
    editor.deleteWord(-1);

    TEST_ASSERT_EQUAL_STRING("hello ", editor.getText().c_str());
    TEST_ASSERT_EQUAL(6, editor.getCursor().pos);
}

// ============================================================================
// Undo/Redo Tests
// ============================================================================

void test_undo_redo_insert_sequence(void) {
    EditorCore editor;
    editor.load("");

    editor.insert("abc");
    editor.insert("def");
    TEST_ASSERT_EQUAL_STRING("abcdef", editor.getText().c_str());

    editor.undo();
    TEST_ASSERT_EQUAL_STRING("abc", editor.getText().c_str());

    editor.undo();
    TEST_ASSERT_EQUAL_STRING("", editor.getText().c_str());

    editor.redo();
    TEST_ASSERT_EQUAL_STRING("abc", editor.getText().c_str());

    editor.redo();
    TEST_ASSERT_EQUAL_STRING("abcdef", editor.getText().c_str());
}

void test_undo_redo_delete_char(void) {
    EditorCore editor;
    editor.load("abc");

    editor.moveCursor(3);
    editor.deleteChar(-1);
    TEST_ASSERT_EQUAL_STRING("ab", editor.getText().c_str());

    editor.undo();
    TEST_ASSERT_EQUAL_STRING("abc", editor.getText().c_str());

    editor.redo();
    TEST_ASSERT_EQUAL_STRING("ab", editor.getText().c_str());
}

// ============================================================================
// Find and Utility Tests
// ============================================================================

void test_find_gives_each_match_without_overlap(void) {
    EditorCore editor;
    editor.load("aba aba");

    auto matches = editor.find("aba");
    TEST_ASSERT_EQUAL(2, matches.size());
    TEST_ASSERT_EQUAL(0, matches[0].start);
    TEST_ASSERT_EQUAL(3, matches[0].end);
    TEST_ASSERT_EQUAL(4, matches[1].start);
    TEST_ASSERT_EQUAL(7, matches[1].end);

    // An empty text and a missing text give no match. Matches do not overlap.
    TEST_ASSERT_EQUAL(0, editor.find("").size());
    TEST_ASSERT_EQUAL(0, editor.find("none").size());
    editor.load("aaaa");
    TEST_ASSERT_EQUAL(2, editor.find("aa").size());
}

// ============================================================================
// UTF-8 tests
// ============================================================================

void test_utf8_backspace_removes_one_character(void) {
    EditorCore editor;
    editor.load("caf\xC3\xA9");  // "café": é is 2 bytes

    TEST_ASSERT_EQUAL(5, editor.getLength());
    editor.moveCursor(editor.getLength());
    editor.deleteChar(-1);

    TEST_ASSERT_EQUAL_STRING("caf", editor.getText().c_str());
    TEST_ASSERT_EQUAL(3, editor.getCursor().pos);

    // Undo brings the complete character back.
    editor.undo();
    TEST_ASSERT_EQUAL_STRING("caf\xC3\xA9", editor.getText().c_str());
    TEST_ASSERT_EQUAL(5, editor.getCursor().pos);
}

void test_utf8_forward_delete_removes_one_character(void) {
    EditorCore editor;
    editor.load("\xC5\xBD"
                "upa");  // "Župa": Ž is 2 bytes
    editor.moveCursor(0);

    editor.deleteChar(1);
    TEST_ASSERT_EQUAL_STRING("upa", editor.getText().c_str());
    TEST_ASSERT_EQUAL(0, editor.getCursor().pos);
    TEST_ASSERT_EQUAL(3, editor.getWordCount() == 1 ? editor.getLength() : 0);
}

void test_utf8_cursor_moves_by_character(void) {
    EditorCore editor;
    editor.load("a\xE2\x82\xAC"
                "b");  // "a€b": € is 3 bytes. The length is 5 bytes.
    TEST_ASSERT_EQUAL(5, editor.getLength());

    editor.moveCursor(0);
    editor.moveCursorRelative(1);
    TEST_ASSERT_EQUAL(1, editor.getCursor().pos);
    editor.moveCursorRelative(1);
    TEST_ASSERT_EQUAL(4, editor.getCursor().pos);
    editor.moveCursorRelative(1);
    TEST_ASSERT_EQUAL(5, editor.getCursor().pos);
    TEST_ASSERT_EQUAL(3, editor.getCursor().col);  // The column counts characters

    editor.moveCursorRelative(-1);
    TEST_ASSERT_EQUAL(4, editor.getCursor().pos);

    // Shift+Left selects the complete character.
    editor.moveCursorRelativeSelect(-1);
    TEST_ASSERT_EQUAL_STRING("\xE2\x82\xAC", editor.getSelectedText().c_str());
    TEST_ASSERT_EQUAL(1, editor.getCursor().pos);

    // Backspace removes the selection, and only the selection.
    editor.deleteChar(-1);
    TEST_ASSERT_EQUAL_STRING("ab", editor.getText().c_str());
}

void test_utf8_select_word(void) {
    EditorCore editor;
    // "naïve plan": ï is 2 bytes. n=0 a=1 ï=2..3 v=4 e=5
    editor.load("na\xC3\xAF"
                "ve plan");
    editor.moveCursor(4);
    editor.selectWord();

    TEST_ASSERT_EQUAL_STRING("na\xC3\xAF"
                             "ve", editor.getSelectedText().c_str());
    TEST_ASSERT_EQUAL(6, editor.getCursor().pos);
}

void test_utf8_word_motion(void) {
    EditorCore editor;
    // "Župa voda": Ž is 2 bytes. Ž=0..1 u=2 p=3 a=4 ' '=5 v=6 o=7 d=8 a=9
    const std::string text = "\xC5\xBD"
                             "upa voda";
    editor.load(text);

    editor.moveCursor(0);
    editor.moveCursorWord(1);
    TEST_ASSERT_EQUAL(6, editor.getCursor().pos);

    editor.moveCursorWord(-1);
    TEST_ASSERT_EQUAL(0, editor.getCursor().pos);

    // Ctrl+Backspace removes "Župa " and stops at a character boundary.
    editor.moveCursor(6);
    editor.deleteWord(-1);
    TEST_ASSERT_EQUAL_STRING("voda", editor.getText().c_str());
    TEST_ASSERT_EQUAL(0, editor.getCursor().pos);

    editor.undo();
    TEST_ASSERT_EQUAL_STRING(text.c_str(), editor.getText().c_str());
}

void test_word_motion_with_typographic_punctuation(void) {
    EditorCore editor;
    // "don’t stop" has a right single quote (3 bytes) that is part of the word.
    editor.load("don\xE2\x80\x99"
                "t stop");
    editor.moveCursor(2);
    editor.selectWord();
    TEST_ASSERT_EQUAL_STRING("don\xE2\x80\x99"
                             "t", editor.getSelectedText().c_str());
    TEST_ASSERT_EQUAL(2, editor.getWordCount());

    editor.moveCursor(editor.getLength());
    editor.deleteWord(-1);
    TEST_ASSERT_EQUAL_STRING("don\xE2\x80\x99"
                             "t ", editor.getText().c_str());
}

void test_word_count_changes_with_the_edit(void) {
    EditorCore editor;
    editor.load("one two");
    TEST_ASSERT_EQUAL(2, editor.getWordCount());

    // A character inside a word does not change the count.
    editor.moveCursor(1);
    editor.insert("X");
    TEST_ASSERT_EQUAL(2, editor.getWordCount());

    // A new word after a space adds one.
    editor.moveCursor(editor.getLength());
    editor.insert(" three");
    TEST_ASSERT_EQUAL(3, editor.getWordCount());

    // The removal of the space joins two words.
    editor.moveCursor(5);
    editor.deleteChar(-1);
    TEST_ASSERT_EQUAL_STRING("oXnetwo three", editor.getText().c_str());
    TEST_ASSERT_EQUAL(2, editor.getWordCount());

    editor.undo();
    TEST_ASSERT_EQUAL(3, editor.getWordCount());
}

// ============================================================================
// Undo tests
// ============================================================================

void test_undo_replace_selection_is_one_step(void) {
    EditorCore editor;
    editor.load("hello world");
    editor.selectRange(0, 5);
    editor.insert("goodbye");

    TEST_ASSERT_EQUAL_STRING("goodbye world", editor.getText().c_str());
    TEST_ASSERT_EQUAL(7, editor.getCursor().pos);

    // One undo brings the replaced text back.
    editor.undo();
    TEST_ASSERT_EQUAL_STRING("hello world", editor.getText().c_str());
    TEST_ASSERT_FALSE(editor.canUndo());
    TEST_ASSERT_EQUAL(5, editor.getCursor().pos);

    editor.redo();
    TEST_ASSERT_EQUAL_STRING("goodbye world", editor.getText().c_str());
    TEST_ASSERT_FALSE(editor.canRedo());
    TEST_ASSERT_EQUAL(7, editor.getCursor().pos);
}

void test_undo_history_has_a_command_limit(void) {
    EditorCore editor;
    editor.setUndoLimits(100, 1024 * 1024);
    editor.load("");

    for (int i = 0; i < 1000; i++) {
        editor.insert("x");
    }
    TEST_ASSERT_EQUAL(1000, editor.getLength());

    int undo_count = 0;
    while (editor.canUndo()) {
        editor.undo();
        undo_count++;
    }

    // The stack discards the oldest half when it goes past the limit.
    TEST_ASSERT_TRUE(undo_count >= 50);
    TEST_ASSERT_TRUE(undo_count <= 100);
    TEST_ASSERT_EQUAL(1000 - undo_count, editor.getLength());
}

void test_undo_history_has_a_text_limit(void) {
    EditorCore editor;
    editor.setUndoLimits(100000, 4096);
    editor.load("");
    const std::string chunk(100, 'a');

    for (int i = 0; i < 200; i++) {
        editor.insert(chunk);
    }

    int undo_count = 0;
    while (editor.canUndo()) {
        editor.undo();
        undo_count++;
    }

    // The undo steps hold 4096 bytes or less, with a margin of one half of the limit.
    TEST_ASSERT_TRUE(undo_count * 100 <= 4096 + 2048);
    TEST_ASSERT_TRUE(undo_count > 0);
    TEST_ASSERT_EQUAL(20000 - undo_count * 100, editor.getLength());
}

// ============================================================================
// Row navigation tests
// ============================================================================

// Test navigator: each row holds exactly 10 bytes.
class FakeRows : public RowNavigator {
public:
    int visible = 30;
    int calls = 0;

    size_t moveByRows(const std::string& text, size_t pos, int rows, int32_t* goal_x) override {
        calls++;
        const int64_t length = static_cast<int64_t>(text.size());
        int64_t col = pos % 10;
        if (*goal_x >= 0) {
            col = *goal_x / 10;
        }
        int64_t row = static_cast<int64_t>(pos / 10) + rows;
        if (row < 0) row = 0;
        if (row * 10 > length) row = length / 10;
        int64_t target = row * 10 + col;
        if (target > length) target = length;
        *goal_x = static_cast<int32_t>(col * 10);
        return static_cast<size_t>(target);
    }

    int visibleRows() const override { return visible; }
};

void test_line_move_without_navigator_moves_by_paragraph(void) {
    EditorCore editor;
    editor.load("paragraph one line\nparagraph two line\nparagraph three line\n");

    editor.moveCursor(5);
    editor.moveCursorLine(1);
    TEST_ASSERT_EQUAL(1, editor.getCursor().line);
    TEST_ASSERT_EQUAL(24, editor.getCursor().pos);

    editor.moveCursorLine(1);
    TEST_ASSERT_EQUAL(2, editor.getCursor().line);
    TEST_ASSERT_EQUAL(43, editor.getCursor().pos);

    editor.moveCursorLine(-2);
    TEST_ASSERT_EQUAL(0, editor.getCursor().line);
    TEST_ASSERT_EQUAL(5, editor.getCursor().pos);

    // The move stops at the first and the last paragraph.
    editor.moveCursorLine(-1);
    TEST_ASSERT_EQUAL(0, editor.getCursor().line);
    // The text ends with a newline, thus the document end is an empty fourth paragraph.
    editor.moveCursorDocumentEnd();
    TEST_ASSERT_EQUAL(3, editor.getCursor().line);
    editor.moveCursorLine(1);
    TEST_ASSERT_EQUAL(3, editor.getCursor().line);
    editor.moveCursorLine(-1);
    TEST_ASSERT_EQUAL(2, editor.getCursor().line);
}

void test_line_move_with_navigator_moves_by_rows(void) {
    EditorCore editor;
    const std::string text = "paragraph one line\nparagraph two line\nparagraph three line\n";
    editor.load(text);
    FakeRows rows;
    editor.setRowNavigator(&rows);

    editor.moveCursor(3);
    editor.moveCursorLine(1);
    TEST_ASSERT_EQUAL(13, editor.getCursor().pos);  // Row 1, column 3
    editor.moveCursorLine(1);
    TEST_ASSERT_EQUAL(23, editor.getCursor().pos);
    TEST_ASSERT_FALSE(editor.hasSelection());

    // Shift+Down extends the selection from the cursor position.
    editor.moveCursorLineSelect(1);
    TEST_ASSERT_EQUAL_STRING(text.substr(23, 10).c_str(), editor.getSelectedText().c_str());
    TEST_ASSERT_EQUAL(33, editor.getCursor().pos);

    editor.moveCursorLine(-3);
    TEST_ASSERT_EQUAL(3, editor.getCursor().pos);
    TEST_ASSERT_TRUE(rows.calls == 4);

    // A page moves one screen: 30 visible rows, thus 29 rows of 10 bytes.
    editor.moveCursor(0);
    editor.moveCursorPage(1);
    // The text is shorter than a page. The cursor goes to the start of the last row.
    TEST_ASSERT_EQUAL(50, editor.getCursor().pos);

    rows.visible = 3;
    editor.moveCursor(0);
    editor.moveCursorPage(1);
    TEST_ASSERT_EQUAL(20, editor.getCursor().pos);
    editor.moveCursorPageSelect(-1);
    TEST_ASSERT_EQUAL(0, editor.getCursor().pos);
    TEST_ASSERT_EQUAL_STRING(text.substr(0, 20).c_str(), editor.getSelectedText().c_str());
}

// ============================================================================
// Consistency tests
// ============================================================================

// Makes the text from a piece table snapshot, as the autosave does.
std::string snapshotText(const EditorSnapshot& snapshot) {
    const PieceTableSnapshot& table = snapshot.table;
    std::string text;
    for (const Piece& piece : table.pieces) {
        const std::string& buffer =
            (piece.type == Piece::Type::ORIGINAL) ? *table.original_buffer : *table.add_buffer;
        text.append(buffer, piece.start, piece.length);
    }
    return text;
}

void test_text_matches_piece_table_after_random_edits(void) {
    EditorCore editor;
    editor.load("The quick brown fox\njumps over\nthe lazy dog\n");

    uint32_t seed = 12345;
    auto next = [&seed]() {
        seed = seed * 1103515245u + 12345u;
        return (seed >> 8) & 0xFFFFFF;
    };
    const char* pieces[] = {
        "x", " ", "\n", "word ", "\xC3\xA9", "\xE4\xB8\xAD\xE6\x96\x87", "\t", "a\n\nb", "one two three "
    };

    for (int i = 0; i < 4000; i++) {
        const uint32_t op = next() % 10;
        const size_t length = editor.getLength();
        switch (op) {
            case 0:
            case 1:
                editor.moveCursor(next() % (length + 1));
                break;
            case 2:
                editor.selectRange(next() % (length + 1), next() % (length + 1));
                break;
            case 3:
            case 4:
                editor.insert(pieces[next() % 9]);
                break;
            case 5:
                editor.deleteChar((next() & 1) ? 1 : -1);
                break;
            case 6:
                editor.deleteWord((next() & 1) ? 1 : -1);
                break;
            case 7:
                editor.undo();
                break;
            case 8:
                editor.redo();
                break;
            default:
                editor.moveCursorRelative(static_cast<int>(next() % 7) - 3);
                break;
        }

        if (i % 40 == 0) {
            const std::string text = editor.getText();

            // The text cache agrees with the piece table.
            TEST_ASSERT_EQUAL_STRING(text.c_str(), snapshotText(editor.createSnapshot("test")).c_str());

            // A snapshot stays unchanged after later edits.
            const EditorSnapshot snapshot = editor.createSnapshot("test");
            const std::string before = snapshotText(snapshot);
            editor.insert("change");
            TEST_ASSERT_EQUAL_STRING(before.c_str(), snapshotText(snapshot).c_str());
            editor.undo();
            TEST_ASSERT_EQUAL_STRING(text.c_str(), editor.getText().c_str());

            // The counts agree with a new count of the text.
            size_t words = 0;
            size_t newlines = 0;
            bool in_word = false;
            for (char c : text) {
                if (c == '\n') newlines++;
                if (c == ' ' || c == '\n' || c == '\t') {
                    in_word = false;
                } else if (!in_word) {
                    in_word = true;
                    words++;
                }
            }
            TEST_ASSERT_EQUAL(words, editor.getWordCount());
            TEST_ASSERT_EQUAL(newlines + 1, editor.getLineCount());

            // The cursor line and column agree with the text.
            const Cursor& cursor = editor.getCursor();
            size_t line = 0;
            for (size_t p = 0; p < cursor.pos; p++) {
                if (text[p] == '\n') line++;
            }
            TEST_ASSERT_EQUAL(line, cursor.line);
        }
    }
}

void test_piece_list_stays_small(void) {
    EditorCore editor;
    editor.load("");
    for (int i = 0; i < 2000; i++) {
        editor.moveCursor(i / 2);  // Type in the middle of the text
        editor.insert("ab");
    }
    TEST_ASSERT_EQUAL(4000, editor.getLength());
    TEST_ASSERT_EQUAL_STRING(snapshotText(editor.createSnapshot("t")).c_str(), editor.getText().c_str());

    size_t pieces = editor.createSnapshot("t").table.pieces.size();
    TEST_ASSERT_TRUE(pieces <= PieceTable::kCompactThreshold + 4);
}

void test_typing_at_the_end_does_not_add_pieces(void) {
    EditorCore editor;
    editor.load("Start");
    editor.moveCursorDocumentEnd();
    for (int i = 0; i < 500; i++) {
        editor.insert("x");
    }
    TEST_ASSERT_EQUAL(505, editor.getLength());
    TEST_ASSERT_EQUAL(2, editor.createSnapshot("t").table.pieces.size());
    TEST_ASSERT_EQUAL_STRING("Start", editor.getText().substr(0, 5).c_str());

    // The text is correct after a snapshot shared the add buffer.
    const EditorSnapshot snapshot = editor.createSnapshot("t");
    editor.insert("y");
    TEST_ASSERT_EQUAL(506, editor.getLength());
    TEST_ASSERT_EQUAL(505, snapshot.table.total_length);
    TEST_ASSERT_EQUAL_STRING("Start", snapshotText(snapshot).substr(0, 5).c_str());
}

void test_line_and_column_follow_the_cursor(void) {
    EditorCore editor;
    // "abc\nxé\nz": é is 2 bytes. a=0 b=1 c=2 \n=3 x=4 é=5..6 \n=7 z=8
    const std::string text = "abc\nx\xC3\xA9\nz";
    editor.load(text);

    editor.moveCursor(7);
    TEST_ASSERT_EQUAL(1, editor.getCursor().line);
    TEST_ASSERT_EQUAL(2, editor.getCursor().col);

    // The paragraph move keeps the column, in characters.
    editor.moveCursorLine(-1);
    TEST_ASSERT_EQUAL(2, editor.getCursor().pos);
    editor.moveCursorLine(1);
    TEST_ASSERT_EQUAL(7, editor.getCursor().pos);

    // A new line before the cursor changes the line number of the cursor.
    editor.moveCursor(0);
    editor.insert("new\n");
    TEST_ASSERT_EQUAL(1, editor.getCursor().line);
    TEST_ASSERT_EQUAL(0, editor.getCursor().col);
    TEST_ASSERT_EQUAL(4, editor.getLineCount());

    editor.moveCursorLineEnd();
    TEST_ASSERT_EQUAL(7, editor.getCursor().pos);
    editor.moveCursorLineStart();
    TEST_ASSERT_EQUAL(4, editor.getCursor().pos);

    // The cursor is after the new line that it types.
    editor.moveCursor(12);
    editor.insert("\nlast");
    TEST_ASSERT_EQUAL(4, editor.getCursor().line);
    TEST_ASSERT_EQUAL(4, editor.getCursor().col);  // "lastz": the cursor is after "last"
    editor.undo();
    TEST_ASSERT_EQUAL(3, editor.getCursor().line);
    editor.redo();
    TEST_ASSERT_EQUAL(4, editor.getCursor().line);
    editor.moveCursorDocumentStart();
    TEST_ASSERT_EQUAL(0, editor.getCursor().line);
}

void test_word_count_with_punctuation_and_unicode_spaces(void) {
    EditorCore editor;
    // Punctuation is part of a word. A no-break space is part of a word.
    editor.load("a.!b one\xC2\xA0two");
    TEST_ASSERT_EQUAL(2, editor.getWordCount());

    editor.moveCursor(2);
    editor.deleteChar(1);
    TEST_ASSERT_EQUAL_STRING("a.b one\xC2\xA0two", editor.getText().c_str());
    TEST_ASSERT_EQUAL(2, editor.getWordCount());
    editor.undo();
    TEST_ASSERT_EQUAL(2, editor.getWordCount());

    editor.moveCursor(2);
    editor.insert(" ");
    TEST_ASSERT_EQUAL_STRING("a. !b one\xC2\xA0two", editor.getText().c_str());
    TEST_ASSERT_EQUAL(3, editor.getWordCount());
    editor.undo();
    TEST_ASSERT_EQUAL(2, editor.getWordCount());

    // An em space (U+2003) is a word separator. It replaces the no-break space.
    editor.moveCursor(8);
    editor.deleteChar(1);
    editor.insert("\xE2\x80\x83");
    TEST_ASSERT_EQUAL_STRING("a.!b one\xE2\x80\x83"
                             "two", editor.getText().c_str());
    TEST_ASSERT_EQUAL(3, editor.getWordCount());

    // A punctuation mark at the end of a word does not make a word.
    editor.moveCursor(editor.getLength());
    editor.insert("!");
    TEST_ASSERT_EQUAL(3, editor.getWordCount());
    editor.undo();
    TEST_ASSERT_EQUAL(3, editor.getWordCount());

    // The removal of the em space joins the words.
    editor.moveCursor(8);
    editor.deleteChar(1);
    TEST_ASSERT_EQUAL(2, editor.getWordCount());
}

void test_cursor_snaps_to_a_character_start(void) {
    EditorCore editor;
    editor.load("a\xE2\x82\xAC"
                "b");  // a, EUR sign (3 bytes), b
    editor.moveCursor(2);  // Inside the EUR sign
    TEST_ASSERT_EQUAL(1, editor.getCursor().pos);
    editor.moveCursor(3);  // Also inside the EUR sign
    TEST_ASSERT_EQUAL(1, editor.getCursor().pos);
    editor.moveCursor(4);
    TEST_ASSERT_EQUAL(4, editor.getCursor().pos);

    // A selection with an end inside a character does not split it.
    editor.selectRange(2, 3);
    TEST_ASSERT_FALSE(editor.hasSelection());
    editor.insert("x");
    TEST_ASSERT_EQUAL_STRING("ax\xE2\x82\xAC"
                             "b", editor.getText().c_str());
    editor.undo();
    TEST_ASSERT_EQUAL_STRING("a\xE2\x82\xAC"
                             "b", editor.getText().c_str());
}

// An edit with more text than the undo limit is in the document, but the user cannot undo
// it, and the edits before it are gone too. The editor tells the UI one time.
void test_an_edit_over_the_undo_limit_is_applied_and_the_history_is_lost(void) {
    EditorCore editor;
    editor.load("");
    editor.insert("first");
    TEST_ASSERT_TRUE(editor.canUndo());
    TEST_ASSERT_FALSE(editor.consumeUndoHistoryLost());

    const std::string big(UndoStack::kMaxUndoableEditBytes + 1, 'x');
    editor.insert(big);
    TEST_ASSERT_EQUAL(5 + big.size(), editor.getLength());
    TEST_ASSERT_FALSE(editor.canUndo());
    TEST_ASSERT_TRUE(editor.consumeUndoHistoryLost());
    TEST_ASSERT_FALSE(editor.consumeUndoHistoryLost());  // one time

    // The edits after it are undoable again
    editor.insert("last");
    TEST_ASSERT_TRUE(editor.canUndo());
    editor.undo();
    TEST_ASSERT_EQUAL(5 + big.size(), editor.getLength());

    // A deletion over the limit is the same
    editor.selectRange(0, editor.getLength());
    editor.deleteSelection();
    TEST_ASSERT_EQUAL(0, editor.getLength());
    TEST_ASSERT_FALSE(editor.canUndo());
    TEST_ASSERT_TRUE(editor.consumeUndoHistoryLost());
}

// The limits hold after undo and redo: a push after undos drops the redo commands first.
void test_undo_limits_hold_after_undo_and_redo(void) {
    EditorCore editor;
    editor.load("");
    for (int i = 0; i < 6000; i++) {
        editor.insert("ab");
    }
    TEST_ASSERT_EQUAL(12000, editor.getLength());
    TEST_ASSERT_TRUE(editor.canUndo());

    for (int i = 0; i < 50; i++) {
        editor.undo();
    }
    TEST_ASSERT_EQUAL(11900, editor.getLength());
    for (int i = 0; i < 50; i++) {
        editor.redo();
    }
    TEST_ASSERT_EQUAL(12000, editor.getLength());
    // One more edit: the stack has the command limit or less
    editor.insert("c");
    int undo_count = 0;
    while (editor.canUndo()) {
        editor.undo();
        undo_count++;
    }
    TEST_ASSERT_TRUE(undo_count <= 5000);
    // The undone commands are "ab" edits and the one "c" edit. The first edits are beyond
    // the command limit, thus they stay in the document.
    TEST_ASSERT_EQUAL(12001 - 1 - 2 * (undo_count - 1), editor.getLength());
}

// An edit that would make the document larger than the limit of the device does not go in.
// The device must not make a document that it cannot read back from the card. The user
// hears it one time. A deletion makes room, and the next edit goes in.
void test_an_edit_past_the_document_limit_is_refused(void) {
    EditorCore editor;
    const size_t three_mb = 3 * 1024 * 1024;
    editor.load(std::string(three_mb, 'a'));
    TEST_ASSERT_TRUE(editor.insert(std::string(kMaxDocumentBytes - three_mb, 'b')));
    TEST_ASSERT_EQUAL(kMaxDocumentBytes, editor.getLength());
    TEST_ASSERT_FALSE(editor.consumeEditRefused());

    TEST_ASSERT_FALSE(editor.insert("x"));
    TEST_ASSERT_EQUAL(kMaxDocumentBytes, editor.getLength());
    TEST_ASSERT_TRUE(editor.consumeEditRefused());
    TEST_ASSERT_FALSE(editor.consumeEditRefused());  // one time
    // The undo history is intact: the refused edit is not a command
    editor.undo();
    TEST_ASSERT_EQUAL(three_mb, editor.getLength());

    // A deletion makes room
    editor.moveCursorDocumentEnd();
    editor.deleteChar(-1);
    TEST_ASSERT_TRUE(editor.insert("x"));
    TEST_ASSERT_EQUAL(three_mb, editor.getLength());
    TEST_ASSERT_FALSE(editor.consumeEditRefused());
}

// Main test runner
void test_multilingual_context_and_local_word_counts() {
    EditorCore editor;
    editor.load("Ač世🙂 Z");
    // A selection starts and ends at the boundaries of a character: here after "A" and at the end.
    editor.selectRange(1, editor.getLength());
    TEST_ASSERT_EQUAL_STRING("č世🙂 Z", editor.getSelectedText().c_str());
    editor.selectRange(std::string("Ač").size(), std::string("Ač").size());
    editor.insert("　");
    TEST_ASSERT_EQUAL(3, editor.getWordCount());
    TEST_ASSERT_EQUAL(3, editor.getCursor().col);
    editor.undo();
    TEST_ASSERT_EQUAL(2, editor.getWordCount());
    editor.redo();
    TEST_ASSERT_EQUAL(3, editor.getWordCount());
    editor.insert("世\n🙂");
    TEST_ASSERT_EQUAL(1, editor.getCursor().line);
    TEST_ASSERT_EQUAL(1, editor.getCursor().col);
}

void test_line_limit_prevents_layout_exhaustion_and_allows_replacements() {
    EditorCore editor;
    const std::string lines(kMaxDocumentLines - 1, '\n');
    TEST_ASSERT_TRUE(fitsDocument(lines));
    TEST_ASSERT_FALSE(fitsDocument(lines + "\n"));
    editor.load(lines);
    const auto revision = editor.getRevision();
    TEST_ASSERT_FALSE(editor.insert("\n"));
    TEST_ASSERT_EQUAL(revision, editor.getRevision());
    editor.selectRange(0, 1);
    TEST_ASSERT_TRUE(editor.insert("x\n"));
    TEST_ASSERT_EQUAL(kMaxDocumentLines, editor.getLineCount());
    editor.undo();
    TEST_ASSERT_TRUE(editor.textRef() == lines);
}

int main(void) {
    UNITY_BEGIN();

    RUN_TEST(test_line_limit_prevents_layout_exhaustion_and_allows_replacements);
    RUN_TEST(test_multilingual_context_and_local_word_counts);
    RUN_TEST(test_load_sets_counts_and_cursor);
    RUN_TEST(test_move_cursor_relative_bounds);
    RUN_TEST(test_move_cursor_word);
    RUN_TEST(test_move_cursor_word_select);
    RUN_TEST(test_move_cursor_word_select_from_the_middle_of_a_word);
    RUN_TEST(test_utf8_word_select);
    RUN_TEST(test_move_cursor_line_clamps_column);
    RUN_TEST(test_move_cursor_line_start_end);
    RUN_TEST(test_select_range_and_text);
    RUN_TEST(test_select_word_and_all);
    RUN_TEST(test_move_cursor_relative_select);
    RUN_TEST(test_move_cursor_line_select);
    RUN_TEST(test_insert_replaces_selection);
    RUN_TEST(test_delete_selection);
    RUN_TEST(test_delete_char_backspace);
    RUN_TEST(test_delete_char_forward);
    RUN_TEST(test_delete_word_forward);
    RUN_TEST(test_delete_word_backward);
    RUN_TEST(test_undo_redo_insert_sequence);
    RUN_TEST(test_undo_redo_delete_char);
    RUN_TEST(test_find_gives_each_match_without_overlap);
    RUN_TEST(test_utf8_backspace_removes_one_character);
    RUN_TEST(test_utf8_forward_delete_removes_one_character);
    RUN_TEST(test_utf8_cursor_moves_by_character);
    RUN_TEST(test_utf8_select_word);
    RUN_TEST(test_utf8_word_motion);
    RUN_TEST(test_word_motion_with_typographic_punctuation);
    RUN_TEST(test_word_count_changes_with_the_edit);
    RUN_TEST(test_word_count_with_punctuation_and_unicode_spaces);
    RUN_TEST(test_cursor_snaps_to_a_character_start);
    RUN_TEST(test_undo_replace_selection_is_one_step);
    RUN_TEST(test_undo_history_has_a_command_limit);
    RUN_TEST(test_undo_history_has_a_text_limit);
    RUN_TEST(test_an_edit_over_the_undo_limit_is_applied_and_the_history_is_lost);
    RUN_TEST(test_undo_limits_hold_after_undo_and_redo);
    RUN_TEST(test_an_edit_past_the_document_limit_is_refused);
    RUN_TEST(test_line_move_without_navigator_moves_by_paragraph);
    RUN_TEST(test_line_move_with_navigator_moves_by_rows);
    RUN_TEST(test_text_matches_piece_table_after_random_edits);
    RUN_TEST(test_piece_list_stays_small);
    RUN_TEST(test_typing_at_the_end_does_not_add_pieces);
    RUN_TEST(test_line_and_column_follow_the_cursor);

    return UNITY_END();
}
