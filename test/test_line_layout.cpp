// Unit tests for LineLayout (word wrap cache)
// Tests word wrap, row boundaries, movement by rows, and the incremental update

#include <unity.h>
#include "line_layout.h"
#include <algorithm>
#include <string>
#include <vector>

// Unity test fixtures
void setUp(void) {}
void tearDown(void) {}

namespace {

// Test font: an ASCII character is 10 px, 'W' is 20 px, a tab is 40 px, and a character that
// is not ASCII is 10 px. A UTF-8 continuation byte has width 0.
int32_t testMeasure(const char* text, size_t length) {
    int32_t width = 0;
    for (size_t i = 0; i < length; i++) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        if (c == '\t') {
            width += 40;
        } else if (c == 'W') {
            width += 20;
        } else if (c < 0x80 || c >= 0xC0) {
            width += 10;
        }
    }
    return width;
}

const int32_t kWrapWidth = 100;  // 10 characters

LineLayout makeLayout(int32_t wrap_width = kWrapWidth) {
    LineLayout layout;
    layout.configure(wrap_width, testMeasure);
    return layout;
}

std::string rowText(const std::string& text, const VisualRow& row) {
    return text.substr(row.start, row.length);
}

std::vector<std::string> rowTexts(const std::string& text, const LineLayout& layout) {
    std::vector<std::string> result;
    for (const VisualRow& row : layout.rows()) {
        result.push_back(rowText(text, row));
    }
    return result;
}

bool sameRows(const LineLayout& a, const LineLayout& b) {
    if (a.rowCount() != b.rowCount()) return false;
    for (size_t i = 0; i < a.rowCount(); i++) {
        if (a.rows()[i].start != b.rows()[i].start) return false;
        if (a.rows()[i].length != b.rows()[i].length) return false;
        if (a.rows()[i].next != b.rows()[i].next) return false;
    }
    return true;
}

}  // namespace

// ============================================================================
// Word wrap
// ============================================================================

void test_wrap_breaks_at_word_boundaries(void) {
    LineLayout layout = makeLayout();
    layout.rebuild("hello world again");

    // Each row shows complete words. The row does not show the space of the wrap.
    std::vector<std::string> rows = rowTexts("hello world again", layout);
    TEST_ASSERT_EQUAL(3, rows.size());
    TEST_ASSERT_EQUAL_STRING("hello", rows[0].c_str());
    TEST_ASSERT_EQUAL_STRING("world", rows[1].c_str());
    TEST_ASSERT_EQUAL_STRING("again", rows[2].c_str());

    // The next row starts after the wrap space.
    TEST_ASSERT_EQUAL(6, layout.rows()[1].start);
    TEST_ASSERT_EQUAL(12, layout.rows()[2].start);
    TEST_ASSERT_EQUAL(17, layout.rows()[2].next);
}

void test_wrap_breaks_inside_a_long_word(void) {
    LineLayout layout = makeLayout();
    layout.rebuild("abcdefghijklmnop");

    std::vector<std::string> rows = rowTexts("abcdefghijklmnop", layout);
    TEST_ASSERT_EQUAL(2, rows.size());
    TEST_ASSERT_EQUAL_STRING("abcdefghij", rows[0].c_str());
    TEST_ASSERT_EQUAL_STRING("klmnop", rows[1].c_str());
}

void test_wrap_moves_a_word_that_does_not_fit_to_the_next_row(void) {
    LineLayout layout = makeLayout();
    layout.rebuild("one two three");

    // "one two th" does not fit on the first row, and the row does not break inside "three".
    std::vector<std::string> rows = rowTexts("one two three", layout);
    TEST_ASSERT_EQUAL(2, rows.size());
    TEST_ASSERT_EQUAL_STRING("one two", rows[0].c_str());
    TEST_ASSERT_EQUAL_STRING("three", rows[1].c_str());
}

void test_wrap_holds_at_least_one_character(void) {
    // A character is 10 px. The width of 15 px holds one character on each row.
    LineLayout layout = makeLayout(15);
    layout.rebuild("abc");

    std::vector<std::string> rows = rowTexts("abc", layout);
    TEST_ASSERT_EQUAL(3, rows.size());
    TEST_ASSERT_EQUAL_STRING("a", rows[0].c_str());
    TEST_ASSERT_EQUAL_STRING("b", rows[1].c_str());
    TEST_ASSERT_EQUAL_STRING("c", rows[2].c_str());
}

void test_wrap_uses_the_character_width(void) {
    // 'W' is 20 px. "aWW" is 50 px and fits. "b" does not fit.
    LineLayout layout = makeLayout(50);
    layout.rebuild("aWWbcd");

    std::vector<std::string> rows = rowTexts("aWWbcd", layout);
    TEST_ASSERT_EQUAL(2, rows.size());
    TEST_ASSERT_EQUAL_STRING("aWW", rows[0].c_str());
    TEST_ASSERT_EQUAL_STRING("bcd", rows[1].c_str());
}

void test_wrap_does_not_split_a_utf8_character(void) {
    LineLayout layout = makeLayout(50);
    // 11 two-byte characters (110 px). The row holds 5 characters (10 bytes).
    const std::string text = "\xC3\xA0\xC3\xA0\xC3\xA0\xC3\xA0\xC3\xA0\xC3\xA0\xC3\xA0"
                             "\xC3\xA0\xC3\xA0\xC3\xA0\xC3\xA0";
    layout.rebuild(text);

    TEST_ASSERT_EQUAL(3, layout.rowCount());
    TEST_ASSERT_EQUAL(10, layout.rows()[0].length);
    TEST_ASSERT_EQUAL(10, layout.rows()[1].start);
    TEST_ASSERT_EQUAL(10, layout.rows()[1].length);
    TEST_ASSERT_EQUAL(2, layout.rows()[2].length);
}

void test_nbsp_does_not_break_a_row(void) {
    LineLayout layout = makeLayout(60);
    // "aaaa<NBSP>bbb" is one word: a no-break space is not a position for a row break.
    // The word is 70 px. The row ends inside the word.
    const std::string text = "aaaa\xC2\xA0"
                             "bbb";
    layout.rebuild(text);

    std::vector<std::string> rows = rowTexts(text, layout);
    TEST_ASSERT_EQUAL(2, rows.size());
    TEST_ASSERT_EQUAL(7, layout.rows()[0].length);  // 5 ASCII bytes and the 2-byte NBSP
    TEST_ASSERT_EQUAL_STRING("bb", rows[1].c_str());
}

void test_tab_has_the_width_of_four_spaces(void) {
    LineLayout layout = makeLayout();
    // A tab is 40 px. "ab", a tab, and "cde" are 100 px. "cdefg" does not fit after the tab,
    // thus the row ends after "ab" and the word starts the next row.
    layout.rebuild("\tab cdefg hi");

    std::vector<std::string> rows = rowTexts("\tab cdefg hi", layout);
    TEST_ASSERT_EQUAL(2, rows.size());
    TEST_ASSERT_EQUAL_STRING("\tab", rows[0].c_str());
    TEST_ASSERT_EQUAL_STRING("cdefg hi", rows[1].c_str());
}

// ============================================================================
// Paragraph rows
// ============================================================================

void test_empty_text_has_one_row(void) {
    LineLayout layout = makeLayout();
    layout.rebuild("");

    TEST_ASSERT_EQUAL(1, layout.rowCount());
    TEST_ASSERT_EQUAL(0, layout.rows()[0].start);
    TEST_ASSERT_EQUAL(0, layout.rows()[0].length);
    TEST_ASSERT_EQUAL(0, layout.posToRow(0));
}

void test_trailing_newline_has_an_empty_row(void) {
    LineLayout layout = makeLayout();
    layout.rebuild("one\ntwo\n");

    // The cursor can move to the empty row after the last newline.
    TEST_ASSERT_EQUAL(3, layout.rowCount());
    TEST_ASSERT_EQUAL(8, layout.rows()[2].start);
    TEST_ASSERT_EQUAL(0, layout.rows()[2].length);
    TEST_ASSERT_EQUAL(2, layout.posToRow(8));
}

void test_consecutive_newlines_make_empty_rows(void) {
    LineLayout layout = makeLayout();
    layout.rebuild("a\n\n\nb");

    std::vector<std::string> rows = rowTexts("a\n\n\nb", layout);
    TEST_ASSERT_EQUAL(4, rows.size());
    TEST_ASSERT_EQUAL_STRING("a", rows[0].c_str());
    TEST_ASSERT_EQUAL_STRING("", rows[1].c_str());
    TEST_ASSERT_EQUAL_STRING("", rows[2].c_str());
    TEST_ASSERT_EQUAL_STRING("b", rows[3].c_str());
}

void test_crlf_is_not_shown(void) {
    LineLayout layout = makeLayout();
    layout.rebuild("a\r\nb");

    std::vector<std::string> rows = rowTexts("a\r\nb", layout);
    TEST_ASSERT_EQUAL(2, rows.size());
    TEST_ASSERT_EQUAL_STRING("a", rows[0].c_str());
    TEST_ASSERT_EQUAL_STRING("b", rows[1].c_str());
    TEST_ASSERT_EQUAL(3, layout.rows()[1].start);
}

void test_rows_are_contiguous(void) {
    LineLayout layout = makeLayout();
    const std::string text = "First paragraph with a word wrap here.\n\nShort.\nLast line";
    layout.rebuild(text);

    size_t expected_start = 0;
    for (size_t i = 0; i < layout.rowCount(); i++) {
        const VisualRow& row = layout.rows()[i];
        TEST_ASSERT_EQUAL(expected_start, row.start);
        TEST_ASSERT_TRUE(row.next > row.start);
        expected_start = row.next;
    }
    TEST_ASSERT_EQUAL(text.size(), expected_start);
}

void test_trailing_spaces_stay_in_the_row_with_the_line_break(void) {
    // "abc" fills a row of 30 px. The spaces after "abc" do not fit. The row does not show
    // them. `next` has them and the line break: the cursor after the spaces is at the end of
    // the row, and the rows stay contiguous.
    const char* const texts[] = {"abc \ndef", "abc  \ndef", "abc\t\ndef", "abc \r\ndef"};
    const size_t next_row_at[] = {5, 6, 5, 6};
    for (size_t v = 0; v < 4; v++) {
        const std::string text = texts[v];
        LineLayout layout = makeLayout(30);
        layout.rebuild(text);

        TEST_ASSERT_EQUAL(2, layout.rowCount());
        TEST_ASSERT_EQUAL(3, layout.rows()[0].length);
        TEST_ASSERT_EQUAL(next_row_at[v], layout.rows()[0].next);
        TEST_ASSERT_EQUAL(next_row_at[v], layout.rows()[1].start);
        TEST_ASSERT_EQUAL(0, layout.posToRow(next_row_at[v] - 1));
        TEST_ASSERT_EQUAL(1, layout.posToRow(next_row_at[v]));
        TEST_ASSERT_EQUAL(text.size(), layout.rows()[1].next);
    }

    // An edit that adds the space gives the same rows as a full wrap.
    LineLayout fast = makeLayout(30);
    fast.rebuild("abcdef\n");
    fast.update("abcdef\n", "abc \ndef\n");
    LineLayout full = makeLayout(30);
    full.rebuild("abc \ndef\n");
    TEST_ASSERT_TRUE(sameRows(fast, full));
    TEST_ASSERT_EQUAL(5, full.rows()[0].next);
}

// ============================================================================
// Positions and rows
// ============================================================================

void test_pos_to_row(void) {
    LineLayout layout = makeLayout();
    // Rows: "hello " (0..6), "world " (6..12), "again" (12..17)
    layout.rebuild("hello world again");

    TEST_ASSERT_EQUAL(0, layout.posToRow(0));
    TEST_ASSERT_EQUAL(0, layout.posToRow(5));
    TEST_ASSERT_EQUAL(1, layout.posToRow(6));
    TEST_ASSERT_EQUAL(1, layout.posToRow(11));
    TEST_ASSERT_EQUAL(2, layout.posToRow(12));
    TEST_ASSERT_EQUAL(2, layout.posToRow(17));  // The end of the text is on the last row
    TEST_ASSERT_EQUAL(2, layout.posToRow(999));
}

void test_x_to_pos(void) {
    LineLayout layout = makeLayout();
    layout.rebuild("hello world again");

    TEST_ASSERT_EQUAL(0, layout.xToPos("hello world again", 0, 0));
    TEST_ASSERT_EQUAL(0, layout.xToPos("hello world again", 0, 4));
    TEST_ASSERT_EQUAL(1, layout.xToPos("hello world again", 0, 5));  // The nearer half
    TEST_ASSERT_EQUAL(3, layout.xToPos("hello world again", 0, 30));
    TEST_ASSERT_EQUAL(5, layout.xToPos("hello world again", 0, 50));
    TEST_ASSERT_EQUAL(5, layout.xToPos("hello world again", 0, 4000));  // The row end
    TEST_ASSERT_EQUAL(11, layout.xToPos("hello world again", 1, 50));
}

void test_pos_to_x(void) {
    LineLayout layout = makeLayout();
    layout.rebuild("hello world again");

    TEST_ASSERT_EQUAL(0, layout.posToX("hello world again", 0));
    TEST_ASSERT_EQUAL(30, layout.posToX("hello world again", 3));
    TEST_ASSERT_EQUAL(0, layout.posToX("hello world again", 6));  // Start of the second row

    // CRLF: pos at '\n' (after hidden '\r') must clamp to visible row length.
    const std::string crlf = "abc\r\ndef";
    layout.rebuild(crlf);
    TEST_ASSERT_EQUAL(30, layout.posToX(crlf, 3));
    TEST_ASSERT_EQUAL(30, layout.posToX(crlf, 4));
}

void test_move_by_rows_keeps_the_goal_column(void) {
    LineLayout layout = makeLayout();
    // Rows: "abcdefghij", "xy", "abcdefghijklm"
    const std::string text = "abcdefghij\nxy\nabcdefghijklm";
    layout.rebuild(text);

    int32_t goal = -1;
    TEST_ASSERT_EQUAL(3, layout.xToPos(text, 0, 30));

    // Row 0, column 3 -> row 1. The row has only 2 characters.
    size_t pos = layout.moveByRows(text, 3, 1, &goal);
    TEST_ASSERT_EQUAL(13, pos);  // After "xy"
    TEST_ASSERT_EQUAL(30, goal);  // The goal column does not change

    // Row 2 has enough characters. The cursor goes back to column 3.
    pos = layout.moveByRows(text, pos, 1, &goal);
    TEST_ASSERT_EQUAL(17, pos);

    pos = layout.moveByRows(text, pos, -1, &goal);
    TEST_ASSERT_EQUAL(13, pos);
    pos = layout.moveByRows(text, pos, -1, &goal);
    TEST_ASSERT_EQUAL(3, pos);
}

void test_move_by_rows_stops_at_the_first_and_last_row(void) {
    LineLayout layout = makeLayout();
    const std::string text = "abc\ndef\nghi";
    layout.rebuild(text);

    int32_t goal = -1;
    TEST_ASSERT_EQUAL(2, layout.moveByRows(text, 2, -1, &goal));
    TEST_ASSERT_EQUAL(2, layout.moveByRows(text, 2, -5, &goal));
    TEST_ASSERT_EQUAL(11, layout.moveByRows(text, 11, 1, &goal));
    TEST_ASSERT_EQUAL(9, layout.moveByRows(text, 9, 3, &goal));
}

// ============================================================================
// Incremental update
// ============================================================================

void test_update_adds_a_character(void) {
    LineLayout layout = makeLayout();
    const std::string text = "one two three\nfour five six\nseven eight";
    layout.rebuild(text);

    TEST_ASSERT_EQUAL(6, layout.rowCount());

    // Add "X" in the last paragraph. The first paragraphs keep their rows.
    std::string changed = text + "X";
    layout.update(text, changed);

    LineLayout full = makeLayout();
    full.rebuild(changed);
    TEST_ASSERT_TRUE(sameRows(layout, full));
    TEST_ASSERT_EQUAL(6, layout.rowCount());
    TEST_ASSERT_EQUAL_STRING("eightX", rowText(changed, layout.rows().back()).c_str());
    TEST_ASSERT_EQUAL_STRING("four five", rowText(changed, layout.rows()[2]).c_str());
}

void test_update_splits_a_paragraph(void) {
    LineLayout layout = makeLayout();
    const std::string text = "hello world";
    layout.rebuild(text);

    std::string changed = "hello\nworld";
    layout.update(text, changed);

    std::vector<std::string> rows = rowTexts(changed, layout);
    TEST_ASSERT_EQUAL(2, rows.size());
    TEST_ASSERT_EQUAL_STRING("hello", rows[0].c_str());
    TEST_ASSERT_EQUAL_STRING("world", rows[1].c_str());
}

void test_update_inserts_newlines(void) {
    LineLayout layout = makeLayout();
    const std::string text = "abc";
    layout.rebuild(text);

    layout.update(text, "a\n\nbc");

    LineLayout full = makeLayout();
    full.rebuild("a\n\nbc");
    TEST_ASSERT_TRUE(sameRows(layout, full));
    TEST_ASSERT_EQUAL(3, layout.rowCount());
}

void test_update_of_an_empty_text(void) {
    LineLayout layout = makeLayout();
    layout.rebuild("");

    layout.update("", "First row\nSecond row");
    TEST_ASSERT_EQUAL(2, layout.rowCount());

    layout.update("First row\nSecond row", "");
    TEST_ASSERT_EQUAL(1, layout.rowCount());
    TEST_ASSERT_EQUAL(0, layout.rows()[0].length);
}

void test_update_keeps_the_empty_row_after_the_last_newline(void) {
    LineLayout layout = makeLayout();
    // The text ends with a newline. The cursor is on the empty row after the newline.
    layout.rebuild("one\ntwo\n");
    TEST_ASSERT_EQUAL(3, layout.rowCount());

    // The user types on the empty row.
    std::string changed = "one\ntwo\nthree seven";
    layout.update("one\ntwo\n", changed);
    LineLayout full = makeLayout();
    full.rebuild(changed);
    TEST_ASSERT_TRUE(sameRows(layout, full));
    TEST_ASSERT_EQUAL(4, layout.rowCount());

    // The user removes the last word. The text ends with a space, thus the row is "three ".
    layout.update(changed, "one\ntwo\nthree ");
    full.rebuild("one\ntwo\nthree ");
    TEST_ASSERT_TRUE(sameRows(layout, full));

    // The user removes the paragraph. The empty row is back.
    layout.update("one\ntwo\nthree ", "one\ntwo\n");
    full.rebuild("one\ntwo\n");
    TEST_ASSERT_TRUE(sameRows(layout, full));
    TEST_ASSERT_EQUAL(3, layout.rowCount());
}

void test_update_of_a_repeated_text(void) {
    LineLayout layout = makeLayout();
    // The new text starts and ends with the old text. Only the length shows the change.
    layout.rebuild("abcdefghij");
    layout.update("abcdefghij", "abcdefghijabcdefghij");
    LineLayout full = makeLayout();
    full.rebuild("abcdefghijabcdefghij");
    TEST_ASSERT_TRUE(sameRows(layout, full));
    TEST_ASSERT_EQUAL(2, layout.rowCount());

    layout.update("abcdefghijabcdefghij", "abcdefghij");
    full.rebuild("abcdefghij");
    TEST_ASSERT_TRUE(sameRows(layout, full));
    TEST_ASSERT_EQUAL(1, layout.rowCount());

    // The same text: the rows do not change.
    std::vector<VisualRow> before = layout.rows();
    layout.update("abcdefghij", "abcdefghij");
    TEST_ASSERT_TRUE(sameRows(layout, full));
    TEST_ASSERT_TRUE(before.size() == layout.rows().size());
}

void test_update_with_a_newline_at_the_end_of_the_change(void) {
    LineLayout layout = makeLayout();
    // The change ends with a newline. The paragraph after the newline does not change.
    layout.rebuild("ab\ncd");
    layout.update("ab\ncd", "abx\n\ncd");
    LineLayout full = makeLayout();
    full.rebuild("abx\n\ncd");
    TEST_ASSERT_TRUE(sameRows(layout, full));
    TEST_ASSERT_EQUAL(3, layout.rowCount());

    layout.update("abx\n\ncd", "ab\ncd");
    full.rebuild("ab\ncd");
    TEST_ASSERT_TRUE(sameRows(layout, full));
    TEST_ASSERT_EQUAL(2, layout.rowCount());
}

void test_update_with_a_wrong_old_text_rebuilds(void) {
    LineLayout layout = makeLayout();
    layout.rebuild("abc");

    // The old text does not agree with the rows. The layout wraps the full new text.
    layout.update("12345", "xy");
    LineLayout full = makeLayout();
    full.rebuild("xy");
    TEST_ASSERT_TRUE(sameRows(layout, full));
}

void test_configure_rebuilds_on_the_next_update(void) {
    LineLayout layout = makeLayout();
    const std::string text = "one two three";
    layout.rebuild(text);
    TEST_ASSERT_EQUAL(2, layout.rowCount());

    layout.configure(500, testMeasure);
    TEST_ASSERT_TRUE(layout.needsRebuild());
    layout.update(text, text);
    TEST_ASSERT_FALSE(layout.needsRebuild());
    TEST_ASSERT_EQUAL(1, layout.rowCount());
}

void test_update_equals_full_wrap_after_random_edits(void) {
    LineLayout layout = makeLayout(130);
    std::string text = "The first paragraph has some words in it.\n"
                       "The second paragraph is a little longer and wraps.\n"
                       "\n"
                       "Last";
    layout.rebuild(text);
    LineLayout fast = makeLayout(130);
    std::string mirror = text;
    fast.rebuild(mirror);

    uint32_t seed = 20261219;
    auto next = [&seed]() {
        seed = seed * 1664525u + 1013904223u;
        return seed >> 8;
    };
    const char* pieces[] = {
        "x", " ", "\n", "word ", "\xC3\xA9", "\t", "a\n\nb", "longwordwithoutspaces ",
        "\n\n", "Z"
    };

    for (int i = 0; i < 3000; i++) {
        TextChange change{};
        const std::string old = text;
        const uint32_t op = next() % 10;
        if (op < 7 || text.empty()) {
            const size_t pos = next() % (text.size() + 1);
            change.position = pos;
            text.insert(pos, pieces[next() % 10]);
        } else if (op < 9) {
            const size_t pos = next() % text.size();
            const size_t len = std::min<size_t>(1 + next() % 12, text.size() - pos);
            change = {pos, len, 0};
            text.erase(pos, len);
        } else {
            const size_t pos = next() % (text.size() + 1);
            const size_t len = std::min<size_t>(next() % 30, text.size() - pos);
            change = {pos, len, 0};
            text.replace(pos, len, pieces[next() % 10]);
        }
        change.inserted = text.size() - (old.size() - change.removed);
        fast.applyEdit(mirror, text, change);
        TEST_ASSERT_TRUE(mirror == text);
        layout.update(old, text);

        if (i % 25 == 0) {
            LineLayout full = makeLayout(130);
            full.rebuild(text);
            TEST_ASSERT_TRUE(sameRows(layout, full));
            TEST_ASSERT_TRUE(sameRows(fast, full));
            TEST_ASSERT_EQUAL(text.size(), layout.rows().back().next);
        }
    }
}

// Main test runner
int main(void) {
    UNITY_BEGIN();

    RUN_TEST(test_wrap_breaks_at_word_boundaries);
    RUN_TEST(test_wrap_breaks_inside_a_long_word);
    RUN_TEST(test_wrap_moves_a_word_that_does_not_fit_to_the_next_row);
    RUN_TEST(test_wrap_holds_at_least_one_character);
    RUN_TEST(test_wrap_uses_the_character_width);
    RUN_TEST(test_wrap_does_not_split_a_utf8_character);
    RUN_TEST(test_nbsp_does_not_break_a_row);
    RUN_TEST(test_tab_has_the_width_of_four_spaces);
    RUN_TEST(test_empty_text_has_one_row);
    RUN_TEST(test_trailing_newline_has_an_empty_row);
    RUN_TEST(test_consecutive_newlines_make_empty_rows);
    RUN_TEST(test_crlf_is_not_shown);
    RUN_TEST(test_rows_are_contiguous);
    RUN_TEST(test_trailing_spaces_stay_in_the_row_with_the_line_break);
    RUN_TEST(test_pos_to_row);
    RUN_TEST(test_x_to_pos);
    RUN_TEST(test_pos_to_x);
    RUN_TEST(test_move_by_rows_keeps_the_goal_column);
    RUN_TEST(test_move_by_rows_stops_at_the_first_and_last_row);
    RUN_TEST(test_update_adds_a_character);
    RUN_TEST(test_update_splits_a_paragraph);
    RUN_TEST(test_update_inserts_newlines);
    RUN_TEST(test_update_of_an_empty_text);
    RUN_TEST(test_update_keeps_the_empty_row_after_the_last_newline);
    RUN_TEST(test_update_of_a_repeated_text);
    RUN_TEST(test_update_with_a_newline_at_the_end_of_the_change);
    RUN_TEST(test_update_with_a_wrong_old_text_rebuilds);
    RUN_TEST(test_configure_rebuilds_on_the_next_update);
    RUN_TEST(test_update_equals_full_wrap_after_random_edits);

    return UNITY_END();
}
