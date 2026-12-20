// The editor, its snapshots, its undo history and the rows of the view agree with a reference
// after random edits. Step 8 of docs/plans/remediation.md.
//
// The reference is a plain string with functions that count bytes and characters. They do not
// call the code of the editor. After each operation, the test compares the text, the counts,
// the cursor, the selection, the undo history and the snapshots with the reference. After each
// edit that the view gets, it compares the rows of the view with a new wrap of the text. A move
// by rows puts the cursor of the reference on the row at the same width.
//
// The seeds are fixed. The message of a failure has the seed and the step. Set
// SCRIBE_AGREEMENT_SEED to the number of a seed to run that seed only.

#include <unity.h>

#include "editor_core.h"
#include "line_layout.h"
#include "utf8.h"

#include <algorithm>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

void setUp(void) {}
void tearDown(void) {}

namespace {

// ============================================================================
// The reference: functions on a plain string
// ============================================================================

bool isContinuation(char c) { return (static_cast<unsigned char>(c) & 0xC0) == 0x80; }

// The start of the character that holds byte `pos`. The end of the text at the end.
size_t charStart(const std::string& text, size_t pos) {
    if (pos >= text.size()) return text.size();
    while (pos > 0 && isContinuation(text[pos])) --pos;
    return pos;
}

size_t nextCharStart(const std::string& text, size_t pos) {
    size_t p = pos < text.size() ? pos + 1 : pos;
    while (p < text.size() && isContinuation(text[p])) ++p;
    return p;
}

// `delta` characters from `pos`. A negative value goes left. The ends of the text stop the move.
size_t step(const std::string& text, size_t pos, int delta) {
    if (delta < 0) {
        for (int i = 0; i < -delta && pos > 0; ++i) pos = charStart(text, pos - 1);
    } else {
        for (int i = 0; i < delta && pos < text.size(); ++i) pos = nextCharStart(text, pos);
    }
    return pos;
}

// The character at `pos`, and its length in bytes. The text is valid UTF-8 here.
uint32_t decode(const std::string& text, size_t pos, size_t* length) {
    const auto lead = static_cast<unsigned char>(text[pos]);
    size_t len = lead < 0x80 ? 1 : lead < 0xE0 ? 2 : lead < 0xF0 ? 3 : 4;
    if (pos + len > text.size()) len = 1;
    uint32_t cp = lead < 0x80 ? lead : lead & (0x7F >> len);
    for (size_t i = 1; i < len; ++i) cp = (cp << 6) | (static_cast<unsigned char>(text[pos + i]) & 0x3F);
    *length = len;
    return cp;
}

// The spaces of the word count. The set is the set of utf8::isSpace.
bool isSpace(uint32_t cp) {
    if (cp < 0x80) return cp == ' ' || (cp >= '\t' && cp <= '\r');
    if (cp == 0x85 || cp == 0x1680 || cp == 0x2028 || cp == 0x2029 || cp == 0x205F ||
        cp == 0x3000 || cp == 0xFEFF) {
        return true;
    }
    if (cp == 0x2007 || cp == 0x202F) return false;
    return cp >= 0x2000 && cp <= 0x200A;
}

// A word starts where a character that is not a space comes after a space.
size_t wordCount(const std::string& text) {
    size_t count = 0;
    bool in_word = false;
    for (size_t i = 0; i < text.size();) {
        size_t len = 0;
        const uint32_t cp = decode(text, i, &len);
        if (isSpace(cp)) {
            in_word = false;
        } else if (!in_word) {
            in_word = true;
            ++count;
        }
        i += len;
    }
    return count;
}

size_t lineOf(const std::string& text, size_t pos) {
    size_t lines = 0;
    for (size_t i = 0; i < pos && i < text.size(); ++i) lines += text[i] == '\n';
    return lines;
}

size_t lineStart(const std::string& text, size_t pos) {
    const size_t nl = pos > 0 ? text.rfind('\n', pos - 1) : std::string::npos;
    return nl == std::string::npos ? 0 : nl + 1;
}

// Characters from the start of the paragraph to `pos`.
size_t columnOf(const std::string& text, size_t pos) {
    size_t chars = 0;
    for (size_t i = lineStart(text, pos); i < pos; ++i) chars += !isContinuation(text[i]);
    return chars;
}

// 0 = a space, 1 = a word character, 2 = the rest (punctuation, symbols, emoji). A word
// character is utf8::isWordChar: that rule is a rule of the product, not code of the editor.
int charClass(const std::string& text, size_t pos, size_t* length = nullptr) {
    size_t len = 0;
    const uint32_t cp = decode(text, pos, &len);
    if (length) *length = len;
    return isSpace(cp) ? 0 : utf8::isWordChar(cp) ? 1 : 2;
}

// Characters of one class that are side by side.
struct Run {
    int cls;
    size_t start;
    size_t end;
};

std::vector<Run> classRuns(const std::string& text) {
    std::vector<Run> runs;
    size_t pos = 0;
    while (pos < text.size()) {
        size_t len = 0;
        const int cls = charClass(text, pos, &len);
        if (!runs.empty() && runs.back().cls == cls) {
            runs.back().end = pos + len;
        } else {
            runs.push_back(Run{cls, pos, pos + len});
        }
        pos += len;
    }
    return runs;
}

// The run that holds byte `pos`. `pos` is below the length of the text.
size_t runAt(const std::vector<Run>& runs, size_t pos) {
    for (size_t i = 0; i < runs.size(); ++i) {
        if (pos < runs[i].end) return i;
    }
    return runs.size() - 1;
}

// The boundary of the word to the right of `pos`. The cursor skips the word, then the
// punctuation, then the spaces.
size_t nextWord(const std::string& text, size_t pos) {
    if (pos >= text.size()) return text.size();
    const std::vector<Run> runs = classRuns(text);
    size_t i = runAt(runs, pos);
    if (runs[i].cls == 1) ++i;
    if (i < runs.size() && runs[i].cls == 2) ++i;
    while (i < runs.size() && runs[i].cls == 0) ++i;
    return i < runs.size() ? runs[i].start : text.size();
}

// The boundary of the word to the left of `pos`. The cursor goes back over the spaces, then
// over the punctuation, then to the start of the word. Each step comes only when that group
// is at the cursor at that moment. A step stops at the start of the text.
size_t previousWord(const std::string& text, size_t pos) {
    if (pos == 0) return 0;
    const std::vector<Run> runs = classRuns(text);
    // The run of the character before the cursor, and that character.
    size_t i = runAt(runs, charStart(text, pos - 1));
    size_t at = charStart(text, pos - 1);
    for (int cls : {0, 2}) {
        if (runs[i].cls != cls) continue;
        if (runs[i].start == 0) return 0;
        // The step goes on to the last character of the run before.
        --i;
        at = charStart(text, runs[i].end - 1);
    }
    if (runs[i].cls == 1) return runs[i].start;
    // No step goes on. The cursor is on the last character of a run of spaces or of
    // punctuation. It is at the start of the word before when the run has one character and
    // that word is there.
    if (at == runs[i].start && i > 0 && runs[i - 1].cls == 1) return runs[i - 1].start;
    return at;
}

// The word that `selectWord` selects: from the start to the end of the word at the cursor. The
// cursor at the start of another group selects the word before that group.
void wordSpan(const std::string& text, size_t pos, size_t* start, size_t* end) {
    *start = pos;
    *end = pos;
    const std::vector<Run> runs = classRuns(text);
    if (pos > 0 && runs[runAt(runs, pos - 1)].cls == 1) *start = runs[runAt(runs, pos - 1)].start;
    if (pos < text.size() && runs[runAt(runs, pos)].cls == 1) *end = runs[runAt(runs, pos)].end;
}

// Without screen rows, a move by lines goes to the paragraph that is `rows` paragraphs away.
// The cursor is at its column there, or at the end of a short paragraph.
size_t paragraphTarget(const std::string& text, size_t pos, int rows) {
    if (rows == 0) return pos;
    size_t start = lineStart(text, pos);
    if (rows > 0) {
        for (int i = 0; i < rows; ++i) {
            const size_t nl = text.find('\n', start);
            if (nl == std::string::npos) break;  // The cursor is on the last paragraph
            start = nl + 1;
        }
    } else {
        for (int i = 0; i < -rows && start > 0; ++i) start = lineStart(text, start - 1);
    }
    size_t end = text.find('\n', start);
    if (end == std::string::npos) end = text.size();
    size_t target = start;
    for (size_t col = 0; col < columnOf(text, pos) && target < end; ++col) {
        target = nextCharStart(text, target);
    }
    return target;
}

// The text of a snapshot through its pieces. It is the text that the storage task writes
// (scribe::snapshotText).
std::string snapshotText(const PieceTableSnapshot& table) {
    std::string text;
    text.reserve(table.total_length);
    for (const Piece& piece : table.pieces) {
        const std::string& buffer =
            (piece.type == Piece::Type::ORIGINAL) ? *table.original_buffer : *table.add_buffer;
        text.append(buffer.data() + piece.start, piece.length);
    }
    return text;
}

// ============================================================================
// The view
// ============================================================================

// A font of different widths: a tab is 40 px, 'W' is 20 px, an ASCII character is 10 px, and
// a character of 2, 3 or 4 bytes is 15, 20 or 30 px.
int32_t measure(const char* text, size_t length) {
    int32_t width = 0;
    for (size_t i = 0; i < length; ++i) {
        const auto c = static_cast<unsigned char>(text[i]);
        if (c == '\t') {
            width += 40;
        } else if (c == 'W') {
            width += 20;
        } else if (c < 0x80) {
            width += 10;
        } else if (c >= 0xC0) {
            width += c < 0xE0 ? 15 : c < 0xF0 ? 20 : 30;
        }
    }
    return width;
}

// Each wrap width has its rows: 100 px holds 10 ASCII characters, 230 px holds an odd number.
const int32_t kWrapWidths[] = {100, 230, 400, 733};

// What the editor screen does after an edit (ScreenEditor::update and TextView::setText).
class View {
public:
    explicit View(int32_t wrap_width) { layout_.configure(wrap_width, measure); }
    View(const View&) = delete;
    View& operator=(const View&) = delete;

    void update(const EditorCore& editor) {
        const uint64_t revision = editor.getRevision();
        if (valid_ && revision == revision_) return;
        const TextChange* change = valid_ ? editor.changeSince(revision_) : nullptr;
        if (change) {
            layout_.applyEdit(text_, editor.textRef(), *change);
        } else {
            // The view missed a revision, or another document came in the editor. It compares
            // the texts.
            layout_.update(text_, editor.textRef());
            text_ = editor.textRef();
        }
        revision_ = revision;
        valid_ = true;
    }

    // The view has no valid revision now, as after the load of another document.
    void forget() { valid_ = false; }

    RowNavigator* navigator() { return &navigator_; }
    const LineLayout& layout() const { return layout_; }
    const std::string& text() const { return text_; }

private:
    // The rows of the layout are the rows of the screen. The editor moves the cursor by them.
    class Navigator final : public RowNavigator {
    public:
        explicit Navigator(const LineLayout& layout) : layout_(layout) {}
        size_t moveByRows(const std::string& text, size_t pos, int rows, int32_t* goal_x) override {
            return layout_.moveByRows(text, pos, rows, goal_x);
        }
        int visibleRows() const override { return 8; }

    private:
        const LineLayout& layout_;
    };

    LineLayout layout_;
    Navigator navigator_{layout_};
    std::string text_;
    uint64_t revision_ = 0;
    bool valid_ = false;
};

// The rows on a screen of eight rows. A page moves seven rows: one row stays for orientation.
constexpr int kVisibleRows = 8;
// Without screen rows, a page is 20 paragraphs (EditorCore::kFallbackPageRows).
constexpr int kParagraphPageRows = 20;

// The view has the text of the editor. Its rows are the rows of a new wrap of that text. The
// rows cover the text from the start to the end without a gap, and each row starts at a
// character.
void checkRows(const View& view, const std::string& editor_text, const char* context) {
    TEST_ASSERT_TRUE_MESSAGE(view.text() == editor_text, context);
    const std::string& text = view.text();
    const LineLayout& layout = view.layout();
    LineLayout fresh;
    fresh.configure(layout.wrapWidth(), measure);
    fresh.rebuild(text);

    TEST_ASSERT_EQUAL_MESSAGE(text.size(), layout.textLength(), context);
    TEST_ASSERT_EQUAL_MESSAGE(fresh.rowCount(), layout.rowCount(), context);
    size_t start = 0;
    for (size_t i = 0; i < fresh.rowCount() && i < layout.rowCount(); ++i) {
        const VisualRow& wanted = fresh.rows()[i];
        const VisualRow& got = layout.rows()[i];
        TEST_ASSERT_EQUAL_MESSAGE(wanted.start, got.start, context);
        TEST_ASSERT_EQUAL_MESSAGE(wanted.length, got.length, context);
        TEST_ASSERT_EQUAL_MESSAGE(wanted.next, got.next, context);
        // Each row starts where the row before ends.
        TEST_ASSERT_EQUAL_MESSAGE(start, got.start, context);
        TEST_ASSERT_TRUE_MESSAGE(got.start + got.length <= got.next, context);
        TEST_ASSERT_TRUE_MESSAGE(got.next <= text.size(), context);
        TEST_ASSERT_TRUE_MESSAGE(charStart(text, got.start) == got.start, context);
        start = got.next;
    }
    TEST_ASSERT_EQUAL_MESSAGE(text.size(), start, context);
}

// ============================================================================
// A move by rows: the position of the cursor on another row
// ============================================================================

// The row that has `pos`. A position at the end of a row is on the next row, except at the end
// of the text.
size_t rowOf(const LineLayout& layout, size_t pos) {
    for (size_t i = 0; i < layout.rowCount(); ++i) {
        if (layout.rows()[i].next > pos) return i;
    }
    return layout.rowCount() - 1;
}

// The width of the row from its start to `pos`.
int32_t widthTo(const std::string& text, const VisualRow& row, size_t pos) {
    int32_t x = 0;
    for (size_t p = row.start; p < pos; p = nextCharStart(text, p)) {
        x += measure(text.data() + p, nextCharStart(text, p) - p);
    }
    return x;
}

// The position at width `x` on `row`. The nearer half of a character selects its side.
size_t posAtWidth(const std::string& text, const VisualRow& row, int32_t x) {
    if (x <= 0) return row.start;
    const size_t end = std::min(row.start + row.length, text.size());
    size_t pos = row.start;
    int32_t acc = 0;
    while (pos < end) {
        const size_t len = nextCharStart(text, pos) - pos;
        const int32_t w = measure(text.data() + pos, len);
        if (acc + w > x) {
            if (w > 0 && (x - acc) * 2 >= w) pos += len;
            break;
        }
        acc += w;
        pos += len;
    }
    return pos;
}

// ============================================================================
// Random operations
// ============================================================================

struct Rng {
    uint32_t state;
    uint32_t next() {
        state = state * 1103515245u + 12345u;
        return (state >> 8) & 0xFFFFFF;
    }
    size_t below(size_t n) { return n ? next() % n : 0; }
};

// Text that the user types. It has ASCII, accented letters, CJK, emoji, a combining mark,
// a no-break space, an ideographic space, tabs and newlines.
const char* const kPieces[] = {
    "x", "a", "Z", " ", "  ", "   ", "\t", "\n", "\n\n", "\n ", " \n", " \t ",
    "word ", "Hello, world! ", "It is a test, and it has punctuation. ",
    "caf\xC3\xA9 ", "\xC4\x8D" "e\xC5\xA1" "tina ",
    "\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E ", "\xF0\x9F\x99\x82", "\xF0\x9F\x87\xAF\xF0\x9F\x87\xB5 ",
    "e\xCC\x81", "a\xC2\xA0" "b", "x\xE3\x80\x80" "y", "x\xE2\x80\xA6" "y", "W\xE2\x80\x94" "W",
    "\xC3\xA9\n\xE4\xB8\xAD", "end", ".", "!", ",", " don't ", "\xE2\x80\x99",
    "A line of text that is longer than one row of the view, with words and more words. ",
};

std::string paragraphs(size_t count) {
    std::string text;
    for (size_t i = 0; i < count; ++i) {
        text += "Paragraph " + std::to_string(i) + " has punctuation, and it has other scripts: ";
        text += "\xC4\x8D" "aj, \xE4\xB8\x96\xE7\x95\x8C, \xF0\x9F\x99\x82.\n";
    }
    return text;
}

// A snapshot that a save holds, with what it held at the start.
struct Held {
    EditorSnapshot snapshot;
    std::string text;
    size_t word_count = 0;
    size_t cursor_pos = 0;
    uint64_t revision = 0;
};

// One edit of the history of the reference. The undo puts `removed` back. The redo puts
// `inserted` back.
struct Change {
    size_t position = 0;
    std::string removed;
    std::string inserted;
};

// One document with random operations on it.
class Session {
public:
    Session(uint32_t seed, int32_t wrap_width, bool by_rows)
        : rng_{seed}, seed_(seed), by_rows_(by_rows), view_(wrap_width) {
        // The device moves the cursor by the rows of the view. Without a navigator, the editor
        // moves by paragraphs.
        if (by_rows_) editor_.setRowNavigator(view_.navigator());
        // No history limit here: the reference has the complete history.
        editor_.setUndoLimits(1000000, 1u << 30);
    }

    void run(int steps) {
        open(initialDocument());
        for (step_ = 0; step_ < steps; ++step_) {
            // No step starts with a view that does not have the current text: the editor moves
            // the cursor by the rows of the view.
            showMissed();
            const int op = static_cast<int>(rng_.below(100));
            // One edit in ten does not reach the view at once. Before the next step, the view
            // gets it. It missed a revision, thus it compares the texts.
            skip_view_ = rng_.below(10) == 0;
            if (op < 10) {
                move();
            } else if (op < 20) {
                select();
            } else if (op < 62) {
                insertPiece();
            } else if (op < 72) {
                deleteChar(rng_.below(2) ? 1 : -1);
            } else if (op < 77) {
                deleteWord(rng_.below(2) ? 1 : -1);
            } else if (op < 88) {
                undo();
            } else if (op < 94) {
                redo();
            } else if (op < 96) {
                holdSnapshot();
            } else if (op < 97) {
                releaseSnapshot();
            } else if (op < 98) {
                // The user changes the project.
                open(initialDocument());
            }
        }
        showMissed();
        skip_view_ = false;

        // Each edit goes away from the last one to the first one. Each command comes back
        // again, with the commands that the user undid before the loop.
        // The commands that wait for a redo come back after the others, thus the text at the end
        // has each of them.
        std::string last = model_;
        size_t last_pos = pos_;
        for (size_t i = redo_.size(); i > 0; --i) {
            const Change& change = redo_[i - 1];
            last.erase(change.position, change.removed.size());
            last.insert(change.position, change.inserted);
            last_pos = change.position + change.inserted.size();
        }
        if (redo_.empty() && !undo_.empty()) {
            const Change& newest = undo_.back();
            last_pos = newest.position + newest.inserted.size();
        }
        snprintf(context_, sizeof(context_), "seed %u after the steps", seed_);
        while (editor_.canUndo()) undo();
        snprintf(context_, sizeof(context_), "seed %u: all is undone", seed_);
        TEST_ASSERT_TRUE_MESSAGE(first_text_ == editor_.textRef(), context_);
        checkAll();
        while (editor_.canRedo()) redo();
        snprintf(context_, sizeof(context_), "seed %u: all is back", seed_);
        TEST_ASSERT_TRUE_MESSAGE(last == editor_.textRef(), context_);
        checkAll();
        // The cursor is after the bytes of the last command of the history.
        TEST_ASSERT_EQUAL_MESSAGE(last_pos, editor_.getCursor().pos, context_);
    }

private:
    std::string initialDocument() {
        switch (rng_.below(4)) {
            case 0: return "";
            case 1: return "Hello";
            case 2: return paragraphs(rng_.below(40));
            default: return paragraphs(200 + rng_.below(400));
        }
    }

    std::string piece() {
        if (rng_.below(12) == 0) return paragraphs(1 + rng_.below(3));
        const size_t n = sizeof(kPieces) / sizeof(kPieces[0]);
        return kPieces[rng_.below(n)];
    }

    // The context of a failure: the seed, the step and the operation.
    void begin(const char* operation) {
        snprintf(context_, sizeof(context_), "seed %u step %d: %s", seed_, step_, operation);
    }

    void open(const std::string& text) {
        begin("load");
        editor_.load(text);
        view_.forget();
        model_ = text;
        first_text_ = text;
        pos_ = sel_start_ = sel_end_ = 0;
        goal_ = -1;
        undo_.clear();
        redo_.clear();
        view_.update(editor_);
        checkAll();
        checkRows(view_, editor_.textRef(), context_);
    }

    // The selection starts at `start` and ends at the cursor.
    void selected(size_t start, size_t end) {
        sel_start_ = start;
        sel_end_ = end;
        pos_ = end;
        goal_ = -1;
    }

    // The cursor goes to `pos`. There is no selection.
    void moved(size_t pos) { selected(pos, pos); }

    bool hasSelection() const { return sel_start_ != sel_end_; }

    size_t selectionStart() const { return std::min(sel_start_, sel_end_); }

    size_t selectionLength() const { return std::max(sel_start_, sel_end_) - selectionStart(); }

    void move() {
        const int op = static_cast<int>(rng_.below(10));
        begin("move");
        switch (op) {
            case 0: {
                const size_t pos = rng_.below(model_.size() + 1);
                editor_.moveCursor(pos);
                moved(charStart(model_, pos));
                break;
            }
            case 1: {
                const int delta = static_cast<int>(rng_.below(7)) - 3;
                editor_.moveCursorRelative(delta);
                moved(step(model_, pos_, delta));
                break;
            }
            case 2:
                editor_.moveCursorWord(1);
                moved(nextWord(model_, pos_));
                break;
            case 3:
                editor_.moveCursorWord(-1);
                moved(previousWord(model_, pos_));
                break;
            case 4: byLines(static_cast<int>(rng_.below(7)) - 3, false, false); break;
            case 5: byLines(1, false, true); break;
            case 6: byLines(-1, false, true); break;
            case 7:
                editor_.moveCursorLineStart();
                moved(lineStart(model_, pos_));
                break;
            case 8: {
                editor_.moveCursorLineEnd();
                const size_t nl = model_.find('\n', pos_);
                moved(nl == std::string::npos ? model_.size() : nl);
                break;
            }
            default:
                editor_.moveCursorDocumentEnd();
                moved(model_.size());
                break;
        }
        checkAll();
    }

    void select() {
        const int op = static_cast<int>(rng_.below(7));
        begin("select");
        switch (op) {
            case 0: {
                const size_t a = rng_.below(model_.size() + 1);
                const size_t b = rng_.below(model_.size() + 1);
                editor_.selectRange(a, b);
                // Each end of the selection goes to the start of its character.
                selected(charStart(model_, a), charStart(model_, b));
                break;
            }
            case 1: {
                editor_.selectWord();
                size_t start = 0;
                size_t end = 0;
                wordSpan(model_, pos_, &start, &end);
                selected(start, end);
                break;
            }
            case 2:
                editor_.selectAll();
                selected(0, model_.size());
                break;
            case 3: {
                // The cursor does not move: the width of the cursor stays for the moves by rows.
                const int32_t goal = goal_;
                editor_.clearSelection();
                moved(pos_);
                goal_ = goal;
                break;
            }
            case 4: {
                const int delta = static_cast<int>(rng_.below(7)) - 3;
                editor_.moveCursorRelativeSelect(delta);
                const size_t target = step(model_, pos_, delta);
                // The selection starts at the cursor when there is no selection.
                const size_t start = hasSelection() ? sel_start_ : pos_;
                selected(start, target);
                break;
            }
            case 5: byLines(static_cast<int>(rng_.below(5)) - 2, true, false); break;
            default: byLines(rng_.below(2) ? 1 : -1, true, true); break;
        }
        checkAll();
    }

    // A move by rows (`direction` gives the number of rows, or one page). By rows, the cursor of
    // the reference goes to the width of the cursor on the other row. By paragraphs, it goes to
    // its column there.
    void byLines(int direction, bool extend, bool page) {
        const size_t origin = pos_;
        if (page) {
            if (extend) {
                editor_.moveCursorPageSelect(direction);
            } else {
                editor_.moveCursorPage(direction);
            }
        } else if (extend) {
            editor_.moveCursorLineSelect(direction);
        } else {
            editor_.moveCursorLine(direction);
        }
        const size_t target = editor_.getCursor().pos;

        // A move by rows keeps the width of the cursor for the moves by rows after it. A move by
        // no row changes nothing. Each other command puts that width away.
        int32_t goal = goal_;
        if (by_rows_) {
            const LineLayout& layout = view_.layout();
            const int rows = page ? direction * (kVisibleRows - 1) : direction;
            if (layout.rowCount() > 0 && rows != 0) {
                goal = goal_ >= 0 ? goal_ : widthTo(model_, layout.rows()[rowOf(layout, origin)], origin);
                // A row that does not exist keeps the cursor on the first row or on the last row.
                const int64_t to = std::max<int64_t>(
                    0, std::min<int64_t>(static_cast<int64_t>(rowOf(layout, origin)) + rows,
                                         static_cast<int64_t>(layout.rowCount()) - 1));
                if (to != static_cast<int64_t>(rowOf(layout, origin))) {
                    const size_t wanted = posAtWidth(model_, layout.rows()[static_cast<size_t>(to)], goal);
                    TEST_ASSERT_EQUAL_MESSAGE(wanted, target, context_);
                } else {
                    TEST_ASSERT_EQUAL_MESSAGE(origin, target, context_);
                }
            }
        } else {
            goal = -1;
            const int rows = page ? direction * kParagraphPageRows : direction;
            TEST_ASSERT_EQUAL_MESSAGE(paragraphTarget(model_, origin, rows), target, context_);
        }

        if (extend) {
            // The selection starts at the cursor when there is no selection.
            selected(hasSelection() ? sel_start_ : origin, target);
        } else {
            moved(target);
        }
        goal_ = goal;
    }

    // Runs an edit of the editor. The edit removes `removed` bytes at `position` and puts
    // `inserted` there. The cursor is after the new bytes, or at `position` after a removal.
    template <typename Operation>
    void edit(const char* name, size_t position, size_t removed, const std::string& inserted,
              Operation&& operation) {
        begin(name);
        const uint64_t revision = editor_.getRevision();
        operation();
        if (editor_.getRevision() == revision) {
            // The edit changed nothing: for example, Backspace at the start of the text.
            checkAll();
            return;
        }
        Change change;
        change.position = position;
        change.removed = model_.substr(position, removed);
        change.inserted = inserted;
        model_.erase(position, removed);
        model_.insert(position, inserted);
        // An edit has no selection after it.
        moved(position + inserted.size());
        undo_.push_back(std::move(change));
        redo_.clear();
        checkAll();
        show();
    }

    void show() {
        if (skip_view_) {
            skip_view_ = false;
            view_is_stale_ = true;
            return;
        }
        view_.update(editor_);
        checkRows(view_, editor_.textRef(), context_);
    }

    // The view gets the edits that it did not see.
    void showMissed() {
        if (!view_is_stale_) return;
        view_is_stale_ = false;
        view_.update(editor_);
        checkRows(view_, editor_.textRef(), context_);
    }

    void insertPiece() {
        const std::string text = piece();
        // The edit replaces the selection when there is one.
        const size_t position = hasSelection() ? selectionStart() : pos_;
        const size_t removed = hasSelection() ? selectionLength() : 0;
        edit("insert", position, removed, text, [&] { editor_.insert(text); });
    }

    void deleteChar(int direction) {
        size_t position = pos_;
        size_t removed = 0;
        if (hasSelection()) {
            position = selectionStart();
            removed = selectionLength();
        } else if (direction < 0 && pos_ > 0) {
            // Backspace removes the character before the cursor.
            position = charStart(model_, pos_ - 1);
            removed = pos_ - position;
        } else if (direction > 0 && pos_ < model_.size()) {
            removed = nextCharStart(model_, pos_) - pos_;
        }
        edit("deleteChar", position, removed, std::string(), [&] { editor_.deleteChar(direction); });
    }

    void deleteWord(int direction) {
        size_t position = pos_;
        size_t removed = 0;
        if (hasSelection()) {
            // The selection goes away, as with Delete.
            position = selectionStart();
            removed = selectionLength();
        } else {
            const size_t boundary =
                direction > 0 ? nextWord(model_, pos_) : previousWord(model_, pos_);
            position = std::min(boundary, pos_);
            removed = std::max(boundary, pos_) - position;
        }
        edit("deleteWord", position, removed, std::string(),
             [&] { editor_.deleteWord(direction); });
    }

    // The undo of an edit puts the removed bytes back. The cursor is after them.
    void undo() {
        begin("undo");
        if (undo_.empty()) {
            editor_.undo();
            checkAll();
            return;
        }
        editor_.undo();
        Change change = std::move(undo_.back());
        undo_.pop_back();
        model_.erase(change.position, change.inserted.size());
        model_.insert(change.position, change.removed);
        moved(change.position + change.removed.size());
        redo_.push_back(std::move(change));
        checkAll();
        show();
    }

    // The redo of an edit puts the inserted bytes back. The cursor is after them.
    void redo() {
        begin("redo");
        if (redo_.empty()) {
            editor_.redo();
            checkAll();
            return;
        }
        editor_.redo();
        Change change = std::move(redo_.back());
        redo_.pop_back();
        model_.erase(change.position, change.removed.size());
        model_.insert(change.position, change.inserted);
        moved(change.position + change.inserted.size());
        undo_.push_back(std::move(change));
        checkAll();
        show();
    }

    // A save holds a snapshot until a later step releases it.
    void holdSnapshot() {
        begin("snapshot");
        Held held;
        held.snapshot = editor_.createSnapshot("project");
        held.text = editor_.textRef();
        held.word_count = editor_.getWordCount();
        held.cursor_pos = editor_.getCursor().pos;
        held.revision = editor_.getRevision();
        held_.push_back(std::move(held));
        checkAll();
    }

    void releaseSnapshot() {
        begin("release");
        if (!held_.empty()) held_.erase(held_.begin() + static_cast<long>(rng_.below(held_.size())));
        checkAll();
    }

    // Everything that must hold after each operation.
    void checkAll() const {
        const std::string& text = editor_.textRef();

        // The text of the cache, the text of the pieces and the text of the reference agree.
        TEST_ASSERT_TRUE_MESSAGE(model_ == text, context_);
        {
            // The snapshot is a user of the buffers of the table: it is gone before the count
            // of the users below.
            const EditorSnapshot now = editor_.createSnapshot("check");
            TEST_ASSERT_TRUE_MESSAGE(snapshotText(now.table) == text, context_);
            TEST_ASSERT_EQUAL_MESSAGE(text.size(), now.table.total_length, context_);
            TEST_ASSERT_EQUAL_MESSAGE(text.size(), editor_.getLength(), context_);
            TEST_ASSERT_EQUAL_MESSAGE(now.revision, editor_.getRevision(), context_);
            TEST_ASSERT_EQUAL_MESSAGE(wordCount(text), now.word_count, context_);
            TEST_ASSERT_EQUAL_MESSAGE(pos_, now.cursor_pos, context_);
        }

        // The counts are the counts of the text.
        TEST_ASSERT_EQUAL_MESSAGE(wordCount(text), editor_.getWordCount(), context_);
        TEST_ASSERT_EQUAL_MESSAGE(1 + lineOf(text, text.size()), editor_.getLineCount(), context_);

        // The cursor is at the position of the reference. Its line is the number of the
        // newlines before it. Its column is the number of the characters from the start of the
        // paragraph.
        const Cursor cursor = editor_.getCursor();
        TEST_ASSERT_EQUAL_MESSAGE(pos_, cursor.pos, context_);
        TEST_ASSERT_TRUE_MESSAGE(charStart(text, cursor.pos) == cursor.pos, context_);
        TEST_ASSERT_EQUAL_MESSAGE(lineOf(text, cursor.pos), cursor.line, context_);
        TEST_ASSERT_EQUAL_MESSAGE(columnOf(text, cursor.pos), cursor.col, context_);

        // The selection is the selection of the reference.
        const Selection selection = editor_.getSelection();
        TEST_ASSERT_EQUAL_MESSAGE(sel_start_, selection.start, context_);
        TEST_ASSERT_EQUAL_MESSAGE(sel_end_, selection.end, context_);
        TEST_ASSERT_EQUAL_MESSAGE(hasSelection(), selection.isActive(), context_);
        const std::string selected_text =
            hasSelection() ? text.substr(selectionStart(), selectionLength()) : std::string();
        TEST_ASSERT_TRUE_MESSAGE(editor_.getSelectedText() == selected_text, context_);

        // The undo history of the editor is the undo history of the reference.
        TEST_ASSERT_EQUAL_MESSAGE(!undo_.empty(), editor_.canUndo(), context_);
        TEST_ASSERT_EQUAL_MESSAGE(!redo_.empty(), editor_.canRedo(), context_);

        checkHeld();
    }

    // A snapshot keeps the text of its moment while the user goes on. The number of the
    // users of each of its buffers is the number of the holders: the snapshot, the other
    // snapshots with the same buffer, and the table when it still has that buffer.
    void checkHeld() const {
        const void* table_add = nullptr;
        const void* table_original = nullptr;
        {
            const EditorSnapshot probe = editor_.createSnapshot("probe");
            table_add = probe.table.add_buffer.get();
            table_original = probe.table.original_buffer.get();
        }
        for (const Held& held : held_) {
            TEST_ASSERT_TRUE_MESSAGE(snapshotText(held.snapshot.table) == held.text, context_);
            TEST_ASSERT_EQUAL_MESSAGE(held.text.size(), held.snapshot.table.total_length, context_);
            TEST_ASSERT_EQUAL_MESSAGE(held.word_count, held.snapshot.word_count, context_);
            TEST_ASSERT_EQUAL_MESSAGE(held.cursor_pos, held.snapshot.cursor_pos, context_);
            TEST_ASSERT_EQUAL_MESSAGE(held.revision, held.snapshot.revision, context_);

            const void* add = held.snapshot.table.add_buffer.get();
            const void* original = held.snapshot.table.original_buffer.get();
            size_t add_users = 1 + (add == table_add);
            size_t original_users = 1 + (original == table_original);
            for (const Held& other : held_) {
                if (&other == &held) continue;
                add_users += other.snapshot.table.add_buffer.get() == add;
                original_users += other.snapshot.table.original_buffer.get() == original;
            }
            TEST_ASSERT_EQUAL_MESSAGE(add_users, held.snapshot.table.add_buffer.use_count(), context_);
            TEST_ASSERT_EQUAL_MESSAGE(original_users,
                                      held.snapshot.table.original_buffer.use_count(), context_);
        }
    }

    Rng rng_;
    uint32_t seed_;
    int step_ = 0;
    bool by_rows_ = false;
    bool skip_view_ = false;      // The next edit does not reach the view at once
    bool view_is_stale_ = false;  // The view does not have the current text
    char context_[96] = "";
    EditorCore editor_;
    View view_;
    std::string model_;       // The text of the reference
    std::string first_text_;  // The text of the document at the load
    size_t pos_ = 0;        // The cursor of the reference
    size_t sel_start_ = 0;  // The selection of the reference starts here ...
    size_t sel_end_ = 0;    // ... and ends here, at the cursor
    int32_t goal_ = -1;     // The width of the cursor for the moves by rows after this one
    std::vector<Change> undo_;  // The edits to undo, the last one at the back
    std::vector<Change> redo_;  // The edits to do again, the next one at the back
    std::vector<Held> held_;
};

}  // namespace

// Random operations: the text, the counts, the cursor, the selection, the undo history, the
// snapshots and the rows of the view agree with the reference.
void test_state_agrees_with_the_reference_after_random_edits(void) {
    const uint32_t kSeeds = 16;
    const int kSteps = 5000;
    // The number of one seed, to look at a failure.
    const char* only = std::getenv("SCRIBE_AGREEMENT_SEED");
    const uint32_t first = only ? static_cast<uint32_t>(std::atoi(only)) : 1;
    const uint32_t last = only ? first : kSeeds;
    for (uint32_t seed = first; seed <= last; ++seed) {
        // Four seeds in a group. Each wrap width is in each group: 100 px holds 10 ASCII
        // characters, 230 px holds an odd number. A group moves by rows, the next group by
        // paragraphs.
        Session(seed, kWrapWidths[(seed - 1) % 4], ((seed - 1) / 4) % 2 == 0).run(kSteps);
    }
}

// The UI task types and takes a snapshot for each save. The storage task makes the text of
// the snapshot on its own thread. Each text is the text of the moment of its snapshot.
void test_snapshot_text_stays_while_another_thread_makes_it(void) {
    EditorCore editor;
    editor.load(paragraphs(300));

    struct Save {
        EditorSnapshot snapshot;
        std::string text;
    };
    std::mutex mutex;
    std::condition_variable changed;
    std::vector<Save> queue;
    bool done = false;
    // The save task counts; it does not assert: the thread of the test asserts after the join.
    size_t made = 0;
    size_t wrong = 0;

    std::thread saver([&] {
        std::unique_lock<std::mutex> lock(mutex);
        for (;;) {
            changed.wait(lock, [&] { return done || !queue.empty(); });
            while (!queue.empty()) {
                const Save save = std::move(queue.back());
                queue.pop_back();
                lock.unlock();
                // The text of the snapshot is complete while the other thread types.
                wrong += snapshotText(save.snapshot.table) != save.text;
                ++made;
                lock.lock();
            }
            if (done) return;
        }
    });

    Rng rng{7};
    for (int step = 0; step < 4000; ++step) {
        const int op = static_cast<int>(rng.below(10));
        if (op < 6) {
            editor.insert(kPieces[rng.below(sizeof(kPieces) / sizeof(kPieces[0]))]);
        } else if (op < 8) {
            editor.moveCursor(rng.below(editor.getLength() + 1));
        } else {
            editor.deleteChar(-1);
        }
        if (step % 5 == 0) {
            Save save;
            save.snapshot = editor.createSnapshot("project");
            save.text = editor.textRef();
            std::lock_guard<std::mutex> lock(mutex);
            queue.push_back(std::move(save));
            changed.notify_all();
        }
    }
    {
        std::lock_guard<std::mutex> lock(mutex);
        done = true;
    }
    changed.notify_all();
    saver.join();

    TEST_ASSERT_GREATER_THAN_MESSAGE(400, made, "The save task made the text of few snapshots");
    TEST_ASSERT_EQUAL_MESSAGE(0, wrong, "The text of a snapshot changed while a task made it");
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_state_agrees_with_the_reference_after_random_edits);
    RUN_TEST(test_snapshot_text_stays_while_another_thread_makes_it);
    return UNITY_END();
}
