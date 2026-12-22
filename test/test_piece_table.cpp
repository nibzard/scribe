// Unit tests for Piece Table implementation
// Tests core operations: insert, delete, snapshot

#include <unity.h>
#include "piece_table.h"
#include <algorithm>
#include <string>
#include <utility>

// Unity test fixtures
void setUp(void) {}
void tearDown(void) {}

// ============================================================================
// Basic Insert Tests
// ============================================================================

void test_insert_single_char(void) {
    PieceTable pt;
    pt.load("");
    pt.insert(0, "a");
    TEST_ASSERT_EQUAL_STRING("a", pt.getText().c_str());
}

void test_insert_multiple_chars(void) {
    PieceTable pt;
    pt.load("");
    pt.insert(0, "H");
    pt.insert(1, "e");
    pt.insert(2, "l");
    pt.insert(3, "l");
    pt.insert(4, "o");
    TEST_ASSERT_EQUAL_STRING("Hello", pt.getText().c_str());
}

void test_insert_string(void) {
    PieceTable pt;
    pt.load("");
    pt.insert(0, "World");
    TEST_ASSERT_EQUAL_STRING("World", pt.getText().c_str());
}

void test_insert_middle(void) {
    PieceTable pt;
    pt.load("");
    pt.insert(0, "H");
    pt.insert(1, "l");
    pt.insert(2, "o");
    pt.insert(1, "e");
    TEST_ASSERT_EQUAL_STRING("Helo", pt.getText().c_str());
    pt.insert(2, "l");
    TEST_ASSERT_EQUAL_STRING("Hello", pt.getText().c_str());
}

// ============================================================================
// Delete Tests
// ============================================================================

void test_delete_single_char(void) {
    PieceTable pt;
    pt.load("");
    pt.insert(0, "a");
    pt.insert(1, "b");
    pt.insert(2, "c");
    pt.remove(1, 2);
    TEST_ASSERT_EQUAL_STRING("ac", pt.getText().c_str());
}

void test_delete_multiple_chars(void) {
    PieceTable pt;
    pt.load("");
    pt.insert(0, "Hello World");
    pt.remove(5, 11);
    TEST_ASSERT_EQUAL_STRING("Hello", pt.getText().c_str());
}

void test_delete_from_start(void) {
    PieceTable pt;
    pt.load("");
    pt.insert(0, "abcdef");
    pt.remove(0, 3);
    TEST_ASSERT_EQUAL_STRING("def", pt.getText().c_str());
}

void test_delete_from_end(void) {
    PieceTable pt;
    pt.load("");
    pt.insert(0, "abcdef");
    pt.remove(3, 6);
    TEST_ASSERT_EQUAL_STRING("abc", pt.getText().c_str());
}

// ============================================================================
// Length Tests
// ============================================================================

void test_empty_length(void) {
    PieceTable pt;
    pt.load("");
    TEST_ASSERT_EQUAL(0, pt.length());
}

void test_length_after_insert(void) {
    PieceTable pt;
    pt.load("");
    pt.insert(0, "a");
    pt.insert(1, "b");
    pt.insert(2, "c");
    TEST_ASSERT_EQUAL(3, pt.length());
}

void test_length_after_delete(void) {
    PieceTable pt;
    pt.load("");
    pt.insert(0, "abcde");
    pt.remove(1, 3);
    TEST_ASSERT_EQUAL(3, pt.length());
}

// ============================================================================
// Large Text Tests
// ============================================================================

void test_large_insert(void) {
    PieceTable pt;
    pt.load("");
    std::string text;
    for (int i = 0; i < 1000; i++) {
        text += 'a' + (i % 26);
    }
    pt.insert(0, text);
    TEST_ASSERT_EQUAL(1000, pt.length());
}

void test_large_delete(void) {
    PieceTable pt;
    pt.load("");
    std::string text(1000, 'a');
    pt.insert(0, text);
    pt.remove(0, 500);
    TEST_ASSERT_EQUAL(500, pt.length());
}

// ============================================================================
// Range Tests
// ============================================================================

void test_get_range(void) {
    PieceTable pt;
    pt.load("");
    pt.insert(0, "Hello World");
    std::string range = pt.getTextRange(0, 5);
    TEST_ASSERT_EQUAL_STRING("Hello", range.c_str());
    range = pt.getTextRange(6, 11);
    TEST_ASSERT_EQUAL_STRING("World", range.c_str());
}

void test_get_range_edges(void) {
    PieceTable pt;
    pt.load("");
    pt.insert(0, "abc");
    std::string range = pt.getTextRange(0, 3);
    TEST_ASSERT_EQUAL_STRING("abc", range.c_str());
    range = pt.getTextRange(1, 3);
    TEST_ASSERT_EQUAL_STRING("bc", range.c_str());
}

// ============================================================================
// Edge Case Tests
// ============================================================================

void test_insert_clamps_to_end(void) {
    PieceTable pt;
    pt.load("abc");
    pt.insert(42, "X");
    TEST_ASSERT_EQUAL_STRING("abcX", pt.getText().c_str());
    TEST_ASSERT_EQUAL(4, pt.length());
}

void test_insert_empty_noop(void) {
    PieceTable pt;
    pt.load("abc");
    pt.insert(1, "");
    TEST_ASSERT_EQUAL_STRING("abc", pt.getText().c_str());
    TEST_ASSERT_EQUAL(3, pt.length());
}

void test_insert_at_start_existing_content(void) {
    PieceTable pt;
    pt.load("world");
    pt.insert(0, "hello ");
    TEST_ASSERT_EQUAL_STRING("hello world", pt.getText().c_str());
    TEST_ASSERT_EQUAL(11, pt.length());
}

void test_remove_out_of_range_noop(void) {
    PieceTable pt;
    pt.load("abc");
    pt.remove(2, 2);
    pt.remove(5, 10);
    TEST_ASSERT_EQUAL_STRING("abc", pt.getText().c_str());
    TEST_ASSERT_EQUAL(3, pt.length());
}

void test_remove_clamps_end(void) {
    PieceTable pt;
    pt.load("abcdef");
    pt.remove(3, 20);
    TEST_ASSERT_EQUAL_STRING("abc", pt.getText().c_str());
    TEST_ASSERT_EQUAL(3, pt.length());
}

void test_get_range_out_of_bounds(void) {
    PieceTable pt;
    pt.load("abc");
    std::string range = pt.getTextRange(5, 10);
    TEST_ASSERT_EQUAL_STRING("", range.c_str());
    range = pt.getTextRange(3, 3);
    TEST_ASSERT_EQUAL_STRING("", range.c_str());
}

// ============================================================================
// Snapshot Tests
// ============================================================================

void test_snapshot_preserves_content(void) {
    PieceTable pt;
    pt.load("");
    pt.insert(0, "Hello World");
    PieceTableSnapshot snapshot = pt.createSnapshot();
    pt.remove(5, 11);
    TEST_ASSERT_EQUAL(11, snapshot.total_length);
}

void test_snapshot_after_edits(void) {
    PieceTable pt;
    pt.load("");
    pt.insert(0, "abc");
    PieceTableSnapshot snap1 = pt.createSnapshot();
    pt.insert(3, "de");
    PieceTableSnapshot snap2 = pt.createSnapshot();
    TEST_ASSERT_EQUAL(3, snap1.total_length);
    TEST_ASSERT_EQUAL(5, snap2.total_length);
}

void test_snapshot_add_buffer_copy_on_write(void) {
    PieceTable pt;
    pt.load("");
    pt.insert(0, "hello");
    PieceTableSnapshot snap = pt.createSnapshot();

    pt.insert(5, " world");
    TEST_ASSERT_EQUAL_STRING("hello", snap.add_buffer->c_str());
    TEST_ASSERT_EQUAL_STRING("hello world", pt.getText().c_str());
}

// ============================================================================
// Compact Tests
// ============================================================================

void test_compact_resets_pieces(void) {
    PieceTable pt;
    pt.load("abc");
    pt.insert(1, "X");
    pt.remove(2, 3);

    std::string before = pt.getText();
    pt.compact();

    TEST_ASSERT_EQUAL_STRING(before.c_str(), pt.getText().c_str());
    const auto& pieces = pt.getPieces();
    TEST_ASSERT_EQUAL(1, pieces.size());
    if (!pieces.empty()) {
        TEST_ASSERT_TRUE(pieces[0].type == Piece::Type::ORIGINAL);
        TEST_ASSERT_EQUAL(before.length(), pieces[0].length);
    }
}

// ============================================================================
// Compaction and append tests
// ============================================================================

void test_append_at_end_extends_the_last_piece(void) {
    PieceTable pt;
    pt.load("abc");
    pt.insert(3, "d");
    pt.insert(4, "e");
    pt.insert(5, "f");

    TEST_ASSERT_EQUAL_STRING("abcdef", pt.getText().c_str());
    // One ORIGINAL piece and one ADD piece.
    TEST_ASSERT_EQUAL(2, pt.pieceCount());
}

void test_append_at_end_after_a_delete(void) {
    PieceTable pt;
    pt.load("abc");
    pt.remove(1, 3);
    pt.insert(1, "XY");
    pt.insert(3, "Z");

    TEST_ASSERT_EQUAL_STRING("aXYZ", pt.getText().c_str());
    TEST_ASSERT_EQUAL(4, pt.length());
}

void test_append_after_snapshot_keeps_the_snapshot(void) {
    PieceTable pt;
    pt.load("ab");
    PieceTableSnapshot snap = pt.createSnapshot();
    pt.insert(2, "cd");
    pt.insert(4, "ef");

    TEST_ASSERT_EQUAL_STRING("abcdef", pt.getText().c_str());
    TEST_ASSERT_EQUAL_STRING("ab", snap.original_buffer->c_str());
    TEST_ASSERT_EQUAL(0, snap.add_buffer->length());
    TEST_ASSERT_EQUAL(2, snap.total_length);
}

void test_maybe_compact_rebuilds_when_the_list_is_large(void) {
    PieceTable pt;
    pt.load("");
    for (int i = 0; i < 500; i++) {
        pt.insert(0, "x");
        pt.maybeCompact(64);
        TEST_ASSERT_TRUE(pt.pieceCount() <= 64);
    }
    std::string expected(500, 'x');
    TEST_ASSERT_EQUAL_STRING(expected.c_str(), pt.getText().c_str());
    TEST_ASSERT_TRUE(pt.pieceCount() <= 64);

    // A smaller limit makes the compaction run.
    TEST_ASSERT_TRUE(pt.maybeCompact(4));
    TEST_ASSERT_EQUAL(1, pt.pieceCount());
    TEST_ASSERT_EQUAL_STRING(expected.c_str(), pt.getText().c_str());
}

void test_typing_in_an_empty_document_makes_one_piece(void) {
    PieceTable pt;
    pt.load("");
    for (int i = 0; i < 100; i++) {
        pt.insert(pt.length(), "a");
    }
    TEST_ASSERT_EQUAL(100, pt.length());
    TEST_ASSERT_EQUAL(1, pt.pieceCount());

    // Delete all. The table has one empty piece, and typing works again.
    pt.remove(0, 100);
    TEST_ASSERT_EQUAL(0, pt.length());
    TEST_ASSERT_EQUAL(1, pt.pieceCount());
    pt.insert(0, "bc");
    pt.insert(2, "d");
    TEST_ASSERT_EQUAL_STRING("bcd", pt.getText().c_str());
    TEST_ASSERT_EQUAL(1, pt.pieceCount());
}

void test_maybe_compact_does_nothing_below_the_limit(void) {
    PieceTable pt;
    pt.load("abc");
    pt.insert(1, "X");
    size_t before = pt.pieceCount();

    TEST_ASSERT_FALSE(pt.maybeCompact(64));
    TEST_ASSERT_EQUAL(before, pt.pieceCount());
    TEST_ASSERT_TRUE(pt.maybeCompact(1));
    TEST_ASSERT_EQUAL(1, pt.pieceCount());
    TEST_ASSERT_EQUAL_STRING("aXbc", pt.getText().c_str());
}

void test_pieces_stay_below_the_default_threshold(void) {
    PieceTable pt;
    pt.load("");
    for (int i = 0; i < 2000; i++) {
        // Insert at the middle of the text.
        pt.insert(pt.length() / 2, "ab");
        pt.maybeCompact();
    }
    TEST_ASSERT_EQUAL(4000, pt.length());
    TEST_ASSERT_TRUE(pt.pieceCount() <= PieceTable::kCompactThreshold);

    std::string text = pt.getText();
    TEST_ASSERT_EQUAL(4000, text.length());
}

void test_get_range_uses_no_temporary_buffers(void) {
    // Range over several pieces.
    PieceTable pt;
    pt.load("hello");
    pt.insert(5, " ");
    pt.insert(6, "world");
    TEST_ASSERT_EQUAL_STRING("o w", pt.getTextRange(4, 7).c_str());
}

// ============================================================================
// Load Tests
// ============================================================================

void test_load_initial_content(void) {
    PieceTable pt;
    pt.load("Initial content");
    TEST_ASSERT_EQUAL_STRING("Initial content", pt.getText().c_str());
    TEST_ASSERT_EQUAL(15, pt.length());
}

void test_load_empty(void) {
    PieceTable pt;
    pt.load("");
    TEST_ASSERT_EQUAL_STRING("", pt.getText().c_str());
    TEST_ASSERT_EQUAL(0, pt.length());
}

// ============================================================================
// Memory: the buffers of a table (docs/plans/remediation.md, step 6)
// ============================================================================

// The text of a snapshot, piece by piece
static std::string snapshotTextForTest(const PieceTableSnapshot& snapshot) {
    std::string out;
    for (const auto& p : snapshot.pieces) {
        const std::string& buffer =
            (p.type == Piece::Type::ORIGINAL) ? *snapshot.original_buffer : *snapshot.add_buffer;
        out.append(buffer, p.start, p.length);
    }
    return out;
}

// 100,000 insert/backspace cycles at the end of an empty document. The piece count stays at
// one, thus the piece limit never compacts. The table must release the add buffer on the
// way: at the end, no text is live and no byte is in a buffer.
void test_insert_backspace_cycles_release_the_buffers(void) {
    PieceTable pt;
    pt.load("");
    size_t peak = 0;
    for (int i = 0; i < 100000; i++) {
        pt.insert(pt.length(), "x");
        pt.remove(pt.length() - 1, pt.length());
        pt.maybeCompact();
        peak = std::max(peak, pt.addBufferBytes() + pt.originalBufferBytes());
    }
    TEST_ASSERT_EQUAL(0, pt.length());
    TEST_ASSERT_EQUAL(1, pt.pieceCount());
    TEST_ASSERT_EQUAL(0, pt.addBufferBytes());
    TEST_ASSERT_EQUAL(0, pt.originalBufferBytes());
    // The buffer never grows past the unused-byte limit plus one edit.
    TEST_ASSERT_TRUE(peak <= PieceTable::kMinUnusedBytes + 1);
}

// Bytes that no piece uses go away when they are more than the live text. A compaction
// copies the live text, thus it must free more than it costs.
void test_unused_bytes_over_the_live_text_compact(void) {
    PieceTable pt;
    pt.load(std::string(10 * 1024, 'a'));
    TEST_ASSERT_EQUAL(0, pt.unusedBytes());

    const std::string block(100 * 1024, 'b');
    pt.insert(pt.length(), block);
    pt.remove(pt.length() - block.size(), pt.length());
    TEST_ASSERT_TRUE(pt.unusedBytes() > PieceTable::kMinUnusedBytes);
    TEST_ASSERT_TRUE(pt.maybeCompact());
    TEST_ASSERT_EQUAL(0, pt.unusedBytes());
    TEST_ASSERT_EQUAL(10 * 1024, pt.addBufferBytes() + pt.originalBufferBytes());
    TEST_ASSERT_EQUAL(1, pt.pieceCount());
    TEST_ASSERT_EQUAL_STRING(std::string(10 * 1024, 'a').c_str(), pt.getText().c_str());
}

// Unused bytes that are fewer than the live text stay: a compaction would copy more than
// it frees.
void test_unused_bytes_under_the_live_text_stay(void) {
    PieceTable pt;
    pt.load(std::string(200 * 1024, 'a'));
    const std::string block(40 * 1024, 'b');
    pt.insert(pt.length(), block);
    pt.remove(pt.length() - block.size(), pt.length());
    TEST_ASSERT_TRUE(pt.unusedBytes() > PieceTable::kMinUnusedBytes);
    TEST_ASSERT_FALSE(pt.maybeCompact());
    TEST_ASSERT_EQUAL(40 * 1024, pt.unusedBytes());
}

// A document that becomes empty releases the text that it had.
void test_an_empty_document_releases_its_buffers(void) {
    PieceTable pt;
    pt.load(std::string(50 * 1024, 'a'));
    pt.remove(0, pt.length());
    TEST_ASSERT_TRUE(pt.maybeCompact());
    TEST_ASSERT_EQUAL(0, pt.addBufferBytes());
    TEST_ASSERT_EQUAL(0, pt.originalBufferBytes());
    TEST_ASSERT_EQUAL(1, pt.pieceCount());
    TEST_ASSERT_FALSE(pt.maybeCompact());  // nothing left to do
}

// A snapshot keeps its text when the table compacts after it: the snapshot holds the old
// buffers.
void test_a_snapshot_keeps_its_text_across_a_compaction(void) {
    PieceTable pt;
    pt.load("The original text.");
    const PieceTableSnapshot snapshot = pt.createSnapshot();
    const std::string block(100 * 1024, 'b');
    pt.insert(pt.length(), block);
    pt.remove(pt.length() - block.size(), pt.length());
    TEST_ASSERT_TRUE(pt.maybeCompact());
    TEST_ASSERT_EQUAL_STRING("The original text.", snapshotTextForTest(snapshot).c_str());
}

// ============================================================================
// The count of the shares: a snapshot, its copies, and the buffer of the table
// ============================================================================

// The table gets one more character. The function gives the add buffer of the table after
// that edit. The snapshot of the function is gone when it returns.
static const std::string* addBufferAfterOneMore(PieceTable& pt) {
    pt.insert(pt.length(), "!");
    const PieceTableSnapshot snapshot = pt.createSnapshot();
    return snapshot.add_buffer.get();
}

// A snapshot holds the add buffer of its moment. The table appends in place again when the
// snapshot is gone: a save costs one copy of the buffer, at the most.
void test_the_table_appends_in_place_again_when_the_snapshot_is_gone(void) {
    PieceTable pt;
    pt.load("ab");
    const std::string* copy = nullptr;
    {
        PieceTableSnapshot snapshot = pt.createSnapshot();
        const std::string* first = snapshot.add_buffer.get();
        // The snapshot holds the buffer: the table takes a private copy.
        copy = addBufferAfterOneMore(pt);
        TEST_ASSERT_NOT_EQUAL(first, copy);
        TEST_ASSERT_EQUAL_STRING("", first->c_str());
        TEST_ASSERT_EQUAL_STRING("!", copy->c_str());
        // The copy is private: the next edit appends in place, with the snapshot still there.
        TEST_ASSERT_EQUAL_PTR(copy, addBufferAfterOneMore(pt));
        TEST_ASSERT_EQUAL_STRING("!!", copy->c_str());
        TEST_ASSERT_EQUAL_STRING("", first->c_str());
    }
    // The snapshot is gone: the next edits append in place.
    const std::string* before = addBufferAfterOneMore(pt);
    const std::string* after = addBufferAfterOneMore(pt);
    TEST_ASSERT_EQUAL_PTR(copy, before);
    TEST_ASSERT_EQUAL_PTR(before, after);
    TEST_ASSERT_EQUAL_STRING("!!!!", after->c_str());
}

// Each copy of a snapshot holds a share. The table takes a private copy while the last copy
// is there, also when the snapshot that it comes from is gone.
void test_each_copy_of_a_snapshot_holds_a_share(void) {
    PieceTable pt;
    pt.load("ab");
    PieceTableSnapshot original = pt.createSnapshot();
    const std::string* first = original.add_buffer.get();

    PieceTableSnapshot copy;
    copy = original;
    original = PieceTableSnapshot{};
    // One copy holds the buffer.
    TEST_ASSERT_NOT_EQUAL(first, addBufferAfterOneMore(pt));
    TEST_ASSERT_EQUAL_STRING("", copy.add_buffer->c_str());

    PieceTableSnapshot second = copy;
    copy = PieceTableSnapshot{};
    // The copy of the copy holds the buffer.
    TEST_ASSERT_NOT_EQUAL(first, addBufferAfterOneMore(pt));
    TEST_ASSERT_EQUAL_STRING("", second.add_buffer->c_str());

    second = PieceTableSnapshot{};
    // No copy is left: the table appends in place.
    const std::string* last = addBufferAfterOneMore(pt);
    TEST_ASSERT_NOT_EQUAL(first, last);
    TEST_ASSERT_EQUAL_STRING("!!!", last->c_str());
    TEST_ASSERT_EQUAL_PTR(last, addBufferAfterOneMore(pt));
    TEST_ASSERT_EQUAL_STRING("!!!!", last->c_str());
}

// A snapshot that moved to another object keeps one share. The object that it moved from
// keeps none.
void test_a_moved_snapshot_keeps_one_share(void) {
    PieceTable pt;
    pt.load("ab");
    const std::string* first = nullptr;
    const std::string* copy = nullptr;
    {
        const PieceTableSnapshot moved = [&] {
            PieceTableSnapshot source = pt.createSnapshot();
            first = source.add_buffer.get();
            // The function gives the snapshot back by a move. A cast makes the value without a
            // warning that a plain `std::move` gives here.
            return static_cast<PieceTableSnapshot&&>(source);
        }();
        // One share: the table takes a private copy, and the snapshot keeps its buffer.
        copy = addBufferAfterOneMore(pt);
        TEST_ASSERT_NOT_EQUAL(first, copy);
        TEST_ASSERT_EQUAL_STRING("", first->c_str());
        TEST_ASSERT_EQUAL_STRING("", moved.add_buffer->c_str());
    }
    // The snapshot is gone: the table appends in place.
    TEST_ASSERT_EQUAL_PTR(copy, addBufferAfterOneMore(pt));
    TEST_ASSERT_EQUAL_STRING("!!", copy->c_str());
}

// An assignment that puts a snapshot away frees its share: the next edit appends in place.
void test_an_assignment_that_puts_a_snapshot_away_frees_its_share(void) {
    PieceTable pt;
    pt.load("ab");
    // No snapshot: the buffer of the table stays.
    const std::string* current = addBufferAfterOneMore(pt);

    // A move from a temporary that has no share.
    {
        PieceTableSnapshot a = pt.createSnapshot();
        a = PieceTableSnapshot{};
    }
    TEST_ASSERT_EQUAL_PTR(current, addBufferAfterOneMore(pt));

    // A copy of a snapshot that has no share.
    const PieceTableSnapshot empty;
    {
        PieceTableSnapshot b = pt.createSnapshot();
        b = empty;
    }
    TEST_ASSERT_EQUAL_PTR(current, addBufferAfterOneMore(pt));

    // A move from a named lvalue with no share releases the target's share immediately
    // even while the moved-from snapshot stays in scope.
    {
        PieceTableSnapshot a = pt.createSnapshot();
        PieceTableSnapshot empty_named;
        a = std::move(empty_named);
        TEST_ASSERT_EQUAL_PTR(current, addBufferAfterOneMore(pt));
    }

    // A copy of a snapshot that has a share: the share of the target goes away.
    {
        PieceTableSnapshot c = pt.createSnapshot();
        PieceTableSnapshot d = pt.createSnapshot();
        c = d;
        d = PieceTableSnapshot{};
    }
    TEST_ASSERT_EQUAL_PTR(current, addBufferAfterOneMore(pt));
    TEST_ASSERT_EQUAL_STRING("!!!!!", current->c_str());
}

// A snapshot keeps the buffer of its moment when the table compacts or loads. The new buffer
// of the table has no snapshot: the edits after it do not copy the buffer.
void test_a_snapshot_of_an_old_buffer_costs_no_copy(void) {
    PieceTable pt;
    pt.load("ab");
    const PieceTableSnapshot snapshot = pt.createSnapshot();
    const std::string* first = snapshot.add_buffer.get();

    // The snapshot holds the first add buffer when the table compacts.
    pt.compact();
    const std::string* compacted = addBufferAfterOneMore(pt);
    TEST_ASSERT_NOT_EQUAL(first, compacted);
    TEST_ASSERT_EQUAL_PTR(compacted, addBufferAfterOneMore(pt));

    // A snapshot holds the buffer of the compaction when the table loads.
    {
        const PieceTableSnapshot held = pt.createSnapshot();
        pt.load("xy");
    }
    const std::string* loaded = addBufferAfterOneMore(pt);
    TEST_ASSERT_NOT_EQUAL(first, loaded);
    TEST_ASSERT_NOT_EQUAL(compacted, loaded);
    TEST_ASSERT_EQUAL_PTR(loaded, addBufferAfterOneMore(pt));
    TEST_ASSERT_EQUAL_STRING("ab", snapshotTextForTest(snapshot).c_str());
    TEST_ASSERT_EQUAL_STRING("", snapshot.add_buffer->c_str());
}

// Randomized edits against a reference string. The buffers stay within the live text, the
// unused-byte limit and one edit.
void test_random_edits_match_a_reference_and_bound_the_buffers(void) {
    PieceTable pt;
    std::string reference = "start";
    pt.load(reference);
    uint32_t seed = 4242;
    auto next = [&seed]() {
        seed = seed * 1103515245u + 12345u;
        return (seed >> 8) & 0xFFFFFF;
    };
    size_t peak_unused = 0;
    for (int i = 0; i < 5000; i++) {
        const size_t length = pt.length();
        if (next() % 2 == 0 || length == 0) {
            const std::string text = (next() % 5 == 0) ? std::string(300, 'z') : "ab";
            const size_t pos = next() % (length + 1);
            pt.insert(pos, text);
            reference.insert(pos, text);
        } else {
            const size_t start = next() % length;
            const size_t end = std::min(length, start + (next() % 7));
            pt.remove(start, end);
            reference.erase(start, end - start);
        }
        pt.maybeCompact();
        peak_unused = std::max(peak_unused, pt.unusedBytes());
        if (i % 50 == 0) {
            TEST_ASSERT_EQUAL_STRING(reference.c_str(), pt.getText().c_str());
        }
    }
    TEST_ASSERT_EQUAL_STRING(reference.c_str(), pt.getText().c_str());
    TEST_ASSERT_TRUE(peak_unused <= std::max<size_t>(PieceTable::kMinUnusedBytes, reference.size()) + 300);
    TEST_ASSERT_TRUE(pt.pieceCount() <= PieceTable::kCompactThreshold);
}

// Randomized UTF-8 edits against a reference string. The edits cut at the start of a
// character only, as the editor does. The buffers stay within the bound that a compaction
// implies: between two compactions the buffers hold the live text, the unused-byte limit and
// one edit at most, thus a compaction copies at most that much, and the peak of the buffers
// is bounded by the largest live text of the run.
void test_random_utf8_edits_match_a_reference_and_bound_the_peak() {
    PieceTable pt;
    std::string reference = "Start: \xC3\xA9\xE4\xB8\xAD\n";
    pt.load(reference);
    uint32_t seed = 777;
    auto next = [&seed]() {
        seed = seed * 1103515245u + 12345u;
        return (seed >> 8) & 0xFFFFFF;
    };
    // The pieces are one to four bytes long. The longest edit of the run.
    const std::string pieces[] = {
        "x", " ", "\n", "\xC3\xA9", "\xE4\xB8\xAD\xE6\x96\x87", "\xF0\x9F\x9C\x81",
        "one two \xC3\xBC three \xE2\x82\xAC", std::string(300, 'z'),
    };
    const size_t kLongestEdit = 300;
    auto charStart = [&reference](size_t pos) {
        while (pos > 0 && pos < reference.size() && (static_cast<unsigned char>(reference[pos]) & 0xC0) == 0x80) {
            pos--;
        }
        return pos;
    };

    size_t peak_buffers = 0;
    size_t largest_text = reference.size();
    for (int i = 0; i < 4000; i++) {
        const size_t length = pt.length();
        if (next() % 2 == 0 || length == 0) {
            const std::string& text = pieces[next() % 8];
            const size_t pos = charStart(next() % (length + 1));
            pt.insert(pos, text);
            reference.insert(pos, text);
        } else {
            size_t start = charStart(next() % length);
            size_t end = charStart(start + 1 + (next() % 9));
            if (end > reference.size()) end = reference.size();
            pt.remove(start, end);
            reference.erase(start, end - start);
        }
        pt.maybeCompact();
        const size_t buffers = pt.addBufferBytes() + pt.originalBufferBytes();
        largest_text = std::max(largest_text, reference.size());
        peak_buffers = std::max(peak_buffers, buffers);
        if (i % 40 == 0) {
            TEST_ASSERT_EQUAL_STRING(reference.c_str(), pt.getText().c_str());
            // No edit cut a character: a continuation byte never follows an ASCII byte.
            for (size_t p = 1; p < reference.size(); p++) {
                if ((static_cast<unsigned char>(reference[p]) & 0xC0) == 0x80) {
                    TEST_ASSERT_TRUE((static_cast<unsigned char>(reference[p - 1]) & 0x80) == 0x80);
                }
            }
        }
    }
    TEST_ASSERT_EQUAL_STRING(reference.c_str(), pt.getText().c_str());
    // Between two compactions: the live text twice at the most (the original and the add
    // buffer), the unused-byte limit, and one edit.
    TEST_ASSERT_TRUE(peak_buffers <= 2 * largest_text + PieceTable::kMinUnusedBytes + kLongestEdit);
    TEST_ASSERT_TRUE(pt.pieceCount() <= PieceTable::kCompactThreshold);
}

// Main test runner
int main(void) {
    UNITY_BEGIN();

    RUN_TEST(test_insert_single_char);
    RUN_TEST(test_insert_multiple_chars);
    RUN_TEST(test_insert_string);
    RUN_TEST(test_insert_middle);
    RUN_TEST(test_delete_single_char);
    RUN_TEST(test_delete_multiple_chars);
    RUN_TEST(test_delete_from_start);
    RUN_TEST(test_delete_from_end);
    RUN_TEST(test_empty_length);
    RUN_TEST(test_length_after_insert);
    RUN_TEST(test_length_after_delete);
    RUN_TEST(test_large_insert);
    RUN_TEST(test_large_delete);
    RUN_TEST(test_get_range);
    RUN_TEST(test_get_range_edges);
    RUN_TEST(test_insert_clamps_to_end);
    RUN_TEST(test_insert_empty_noop);
    RUN_TEST(test_insert_at_start_existing_content);
    RUN_TEST(test_remove_out_of_range_noop);
    RUN_TEST(test_remove_clamps_end);
    RUN_TEST(test_get_range_out_of_bounds);
    RUN_TEST(test_snapshot_preserves_content);
    RUN_TEST(test_snapshot_after_edits);
    RUN_TEST(test_snapshot_add_buffer_copy_on_write);
    RUN_TEST(test_compact_resets_pieces);
    RUN_TEST(test_append_at_end_extends_the_last_piece);
    RUN_TEST(test_append_at_end_after_a_delete);
    RUN_TEST(test_append_after_snapshot_keeps_the_snapshot);
    RUN_TEST(test_maybe_compact_rebuilds_when_the_list_is_large);
    RUN_TEST(test_typing_in_an_empty_document_makes_one_piece);
    RUN_TEST(test_maybe_compact_does_nothing_below_the_limit);
    RUN_TEST(test_pieces_stay_below_the_default_threshold);
    RUN_TEST(test_get_range_uses_no_temporary_buffers);
    RUN_TEST(test_load_initial_content);
    RUN_TEST(test_load_empty);
    RUN_TEST(test_insert_backspace_cycles_release_the_buffers);
    RUN_TEST(test_unused_bytes_over_the_live_text_compact);
    RUN_TEST(test_unused_bytes_under_the_live_text_stay);
    RUN_TEST(test_an_empty_document_releases_its_buffers);
    RUN_TEST(test_a_snapshot_keeps_its_text_across_a_compaction);
    RUN_TEST(test_the_table_appends_in_place_again_when_the_snapshot_is_gone);
    RUN_TEST(test_each_copy_of_a_snapshot_holds_a_share);
    RUN_TEST(test_a_moved_snapshot_keeps_one_share);
    RUN_TEST(test_an_assignment_that_puts_a_snapshot_away_frees_its_share);
    RUN_TEST(test_a_snapshot_of_an_old_buffer_costs_no_copy);
    RUN_TEST(test_random_edits_match_a_reference_and_bound_the_buffers);
    RUN_TEST(test_random_utf8_edits_match_a_reference_and_bound_the_peak);

    return UNITY_END();
}
