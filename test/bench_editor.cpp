// Standalone matched editor workload: `make -C test benchmark`.
//
// Each line is the median of 7 runs. One run does 500 operations. The time is for the 500
// operations of one run, with the minimum and the maximum of the 7 runs. The work before
// the operations (the load, the moves of the cursor, the first wrap) is not in the time.
// The text cache of the editor has no room after a load: the first edit makes it grow, and
// that edit copies the text. The setup makes that edit and undoes it. The section "First
// append" measures that first edit.
//
// The build is `g++ -O2` on the host. The numbers show which work grows with the document.
// They are not targets for the device: measure the device separately, and compare the runs
// of one machine only.
#include "editor_core.h"
#include "line_layout.h"
#include "utf8.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace {

constexpr int kRuns = 7;
constexpr int kEdits = 500;

// The view wraps at this width with the font below: 40 ASCII characters on a row.
constexpr int32_t kWrapWidth = 400;
constexpr int32_t kAsciiWidth = 10;
constexpr int32_t kOtherWidth = 20;

struct Samples {
    long long median = 0;
    long long minimum = 0;
    long long maximum = 0;
};

// `setup` makes the state of one run. The time covers `run` only.
template <typename Setup, typename Run>
Samples measure(Setup&& setup, Run&& run) {
    std::vector<long long> samples;
    for (int i = 0; i < kRuns; ++i) {
        setup();
        const auto start = std::chrono::steady_clock::now();
        run();
        samples.push_back(
            std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - start)
                .count());
    }
    std::sort(samples.begin(), samples.end());
    return Samples{samples[kRuns / 2], samples.front(), samples.back()};
}

void print(const char* label, const Samples& samples) {
    printf("%-52s %9lld us  (min %9lld, max %9lld)\n", label, samples.median, samples.minimum,
           samples.maximum);
}

// A document of `lines` equal paragraphs. Each paragraph has a newline.
std::string document(int lines) {
    std::string text;
    for (int i = 0; i < lines; ++i) text += "A paragraph with punctuation and multilingual text.\n";
    return text;
}

// A font of one width: 10 pixels for an ASCII character, 20 pixels for each other character.
int32_t measureFont(const char* text, size_t length) {
    int32_t width = 0;
    size_t pos = 0;
    while (pos < length) {
        size_t len = utf8::sequenceLength(static_cast<unsigned char>(text[pos]));
        if (pos + len > length) len = 1;
        width += len == 1 ? kAsciiWidth : kOtherWidth;
        pos += len;
    }
    return width;
}

// What the editor screen does after an edit (ScreenEditor::update and TextView::setText).
// The view keeps a copy of the text, and it wraps only the paragraphs that changed.
class View {
public:
    View() { layout_.configure(kWrapWidth, measureFont); }
    void update(const EditorCore& editor) {
        const uint64_t revision = editor.getRevision();
        if (valid_ && revision == revision_) return;
        const std::string& text = editor.textRef();
        const TextChange* change = valid_ ? editor.changeSince(revision_) : nullptr;
        if (change) {
            layout_.applyEdit(mirror_, text, *change);
        } else {
            layout_.update(mirror_, text);
            mirror_ = text;
        }
        revision_ = revision;
        valid_ = true;
    }

private:
    LineLayout layout_;
    std::string mirror_;
    uint64_t revision_ = 0;
    bool valid_ = false;
};

// A copy of scribe::snapshotText (components/scribe_storage/file_utils.cpp): the text that
// the storage task makes from a snapshot for the file of a save.
std::string snapshotText(const PieceTableSnapshot& table) {
    std::string text;
    text.reserve(table.total_length);
    const std::string& original = *table.original_buffer;
    const std::string& add = *table.add_buffer;
    for (const Piece& piece : table.pieces) {
        const std::string& buffer = (piece.type == Piece::Type::ORIGINAL) ? original : add;
        text.append(buffer.data() + piece.start, piece.length);
    }
    return text;
}

// The storage task makes the text of a save on the other core while the UI task types. A
// thread does that work here. A snapshot that waits is lost when a newer one comes, as when
// the queue of the storage task is full.
class SaveWorker {
public:
    // The thread starts in the body of the constructor: every member is complete then.
    SaveWorker() { thread_ = std::thread([this] { loop(); }); }
    ~SaveWorker() {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            done_ = true;
        }
        changed_.notify_all();
        thread_.join();
    }
    // The UI task puts a save in the queue of the storage task.
    void queue(EditorSnapshot snapshot) {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            pending_ = std::make_shared<EditorSnapshot>(std::move(snapshot));
        }
        changed_.notify_all();
    }
    // It returns when the last save ended, with the number of the bytes that the saves made
    // and the number of the saves.
    std::pair<size_t, int> finish() {
        std::unique_lock<std::mutex> lock(mutex_);
        idle_.wait(lock, [this] { return pending_ == nullptr && !busy_; });
        return {bytes_made_, saves_};
    }

private:
    void loop() {
        std::unique_lock<std::mutex> lock(mutex_);
        for (;;) {
            changed_.wait(lock, [this] { return done_ || pending_ != nullptr; });
            if (done_) return;
            const std::shared_ptr<EditorSnapshot> snapshot = std::move(pending_);
            pending_.reset();
            busy_ = true;
            lock.unlock();
            // The save reads each piece of the snapshot while the other thread types.
            const std::string text = snapshotText(snapshot->table);
            lock.lock();
            bytes_made_ += text.size();
            ++saves_;
            busy_ = false;
            idle_.notify_all();
        }
    }

    std::mutex mutex_;
    std::condition_variable changed_;
    std::condition_variable idle_;
    std::shared_ptr<EditorSnapshot> pending_;
    size_t bytes_made_ = 0;
    int saves_ = 0;
    bool busy_ = false;
    bool done_ = false;
    std::thread thread_;
};

// What a save does after each 100 edits.
enum class Save { None, Hold, Concurrent };

// The editor of one run. `EditorCore` has no copy and no move, because its piece table counts
// the shares of its snapshots. Thus the setup makes the editor in place.
using Editor = std::optional<EditorCore>;

// One edit at the position of the run, and its undo. The document is the same after it.
void makeRoom(EditorCore& editor, size_t position) {
    editor.insert("x");
    editor.undo();
    editor.moveCursor(position);
}

// `kEdits` inserts of one character at `position`. With a save, the run takes a snapshot
// after each 100 edits. `Hold` keeps the snapshot until the next one, as the UI task does
// while the storage task is busy. `Concurrent` gives each snapshot to the save worker.
void appends(const char* label, const std::string& text, size_t position, Save save,
             SaveWorker* worker = nullptr) {
    Editor editor;
    EditorSnapshot held;
    print(label, measure(
        [&] {
            if (worker) {
                worker->finish();
            }
            editor.emplace();
            editor->load(text);
            editor->moveCursor(position);
            makeRoom(*editor, position);
            held = EditorSnapshot();
        },
        [&] {
            for (int i = 0; i < kEdits; ++i) {
                if (save != Save::None && i % 100 == 0) {
                    if (save == Save::Hold) {
                        held = editor->createSnapshot("bench");
                    } else {
                        worker->queue(editor->createSnapshot("bench"));
                    }
                }
                editor->insert("x");
            }
        }));
}

// `kEdits` calls of `operation`, with the cursor at `position`. `with_view` does the work
// of the screen after each call.
template <typename Operation>
void operations(const char* label, const std::string& text, size_t position, bool with_view,
                Operation&& operation) {
    Editor editor;
    View view;
    print(label, measure(
        [&] {
            editor.emplace();
            editor->load(text);
            editor->moveCursor(position);
            makeRoom(*editor, position);
            view = View();
            if (with_view) view.update(*editor);
        },
        [&] {
            for (int i = 0; i < kEdits; ++i) {
                operation(*editor);
                if (with_view) view.update(*editor);
            }
        }));
}

void appendsSection() {
    printf("\nAppends: 500 inserts of one character.\n");
    const std::string lines = document(2000);
    appends("append, 1,000-character word", std::string(1000, 'x'), 1000, Save::None);
    appends("append, 100,000-character word", std::string(100000, 'x'), 100000, Save::None);
    appends("append, end of the last paragraph (2,000 lines)", lines, lines.size() - 1,
            Save::None);
    appends("append near the start (2,000 lines)", lines, 1, Save::None);
}

void otherSection() {
    printf("\nOther edits and moves: 500 operations, without the view.\n");
    const std::string short_line(1000, 'x');
    const std::string long_line(100000, 'x');
    // A removal counts the characters from the start of the line: the column of the cursor.
    operations("backspace, 1,000-character line", short_line, short_line.size(), false,
               [](EditorCore& editor) { editor.deleteChar(-1); });
    operations("backspace, 100,000-character line", long_line, long_line.size(), false,
               [](EditorCore& editor) { editor.deleteChar(-1); });
    operations("Enter and Backspace, 100,000-character line", long_line, long_line.size(), false,
               [](EditorCore& editor) {
                   editor.insert("\n");
                   editor.deleteChar(-1);
               });
    // A jump to a word boundary scans the word.
    operations("word right, 100,000-character word", long_line, 0, false, [](EditorCore& editor) {
        editor.moveCursorWord(1);
        editor.moveCursorDocumentStart();
    });
    operations("word right, ordinary paragraph", "A paragraph with punctuation and multilingual text.\n",
               0, false, [](EditorCore& editor) {
                   editor.moveCursorWord(1);
                   editor.moveCursorDocumentStart();
               });
    operations("line down, 2,000 lines", document(2000), 0, false,
               [](EditorCore& editor) { editor.moveCursorLine(1); });
    operations("line down, 65,536 lines", document(65536), 0, false,
               [](EditorCore& editor) { editor.moveCursorLine(1); });
}

void viewSection() {
    printf("\nWith the view: 500 edits, with the wrap of the screen after each edit.\n");
    const std::string lines = document(2000);
    const auto insert = [](EditorCore& editor) { editor.insert("x"); };
    operations("view, append, 1,000-character paragraph", std::string(1000, 'x'), 1000, true,
               insert);
    operations("view, append, 100,000-character paragraph", std::string(100000, 'x'), 100000, true,
               insert);
    operations("view, append, end of the last paragraph (2,000 lines)", lines, lines.size() - 1,
               true, insert);
    operations("view, append near the start (2,000 lines)", lines, 1, true, insert);
    operations("view, append near the start (65,536 lines)", document(65536), 1, true, insert);
    operations("view, backspace, 100,000-character paragraph", std::string(100000, 'x'), 100000,
               true, [](EditorCore& editor) { editor.deleteChar(-1); });
}

// The add buffer holds the bytes that the user typed after the load or the last compaction.
// The user typed `typed` bytes in edits of 1,000 bytes. Each save that holds a snapshot
// makes the next edit copy that buffer.
void copyOnWrite(const char* label, size_t typed) {
    const std::string text = document(2000);
    Editor editor;
    EditorSnapshot held;
    const auto setup = [&] {
        editor.emplace();
        editor->load(text);
        editor->moveCursor(text.size());
        for (size_t left = typed; left > 0;) {
            const size_t n = std::min(left, size_t(1000));
            editor->insert(std::string(n, 'y'));
            left -= n;
        }
        held = EditorSnapshot();
    };
    const auto type = [&] {
        for (int i = 0; i < kEdits; ++i) editor->insert("x");
    };
    const std::string without = std::string(label) + ", no save";
    print(without.c_str(), measure(setup, type));
    const std::string with = std::string(label) + ", a save holds a snapshot";
    print(with.c_str(), measure(setup, [&] {
        for (int i = 0; i < kEdits; ++i) {
            if (i % 100 == 0) held = editor->createSnapshot("bench");
            editor->insert("x");
        }
    }));
}

void copyOnWriteSection() {
    printf("\nCopy on write: 500 appends at the document end after the user typed a number of bytes.\n");
    copyOnWrite("add buffer of 64 KB", 64 * 1024);
    copyOnWrite("add buffer of 1 MB", 1024 * 1024);
    copyOnWrite("add buffer of 4,000,000 bytes", 4000000);
}

// The first append after a load, or after edits of `chunk` bytes that typed `typed` bytes in
// all. That append makes the text cache grow: it copies the text. One run is one append.
void firstAppend(const char* label, size_t typed, size_t chunk) {
    const std::string text = document(2000);
    Editor editor;
    print(label, measure(
        [&] {
            editor.emplace();
            editor->load(text);
            editor->moveCursor(text.size());
            for (size_t left = typed; left > 0;) {
                const size_t n = std::min(left, chunk);
                editor->insert(std::string(n, 'y'));
                left -= n;
            }
        },
        [&] { editor->insert("x"); }));
}

void firstAppendSection() {
    printf("\nFirst append: one insert of one character after a load or after large edits.\n");
    firstAppend("after the load of the 2,000-paragraph document", 0, 1000);
    firstAppend("after one edit of 64 KB", 64 * 1024, 64 * 1024);
    firstAppend("after one edit of 1 MB", 1024 * 1024, 1024 * 1024);
    firstAppend("after one edit of 4,000,000 bytes", 4000000, 4000000);
    // 3,900,000 bytes, and not 4,000,000: the measured append is then not the edit at which the
    // undo stack discards its oldest half (5,000 commands or 512 KB of text). That discard costs
    // about 40 µs, and it is not the cost of the append.
    firstAppend("after 3,900,000 bytes in edits of 100 bytes", 3900000, 100);
    firstAppend("after 3,900,000 bytes in edits of 1,000 bytes", 3900000, 1000);
}

void saveSection(SaveWorker& worker) {
    printf("\nSaves during typing: 500 appends at the document end. A save starts after each 100\n"
           "edits and makes the text of its snapshot on its own thread.\n");
    const std::string lines = document(2000);
    appends("append, no save", lines, lines.size(), Save::None);
    appends("append, a save holds a snapshot", lines, lines.size(), Save::Hold);
    appends("append during saves", lines, lines.size(), Save::Concurrent, &worker);
    const std::pair<size_t, int> made = worker.finish();
    printf("The saves made %zu bytes of text in %d saves on their thread.\n", made.first, made.second);
}

}  // namespace

int main() {
    printf("Editor benchmark of the host: g++ -O2. Median of %d runs of %d operations.\n", kRuns,
           kEdits);
    appendsSection();
    otherSection();
    viewSection();
    copyOnWriteSection();
    firstAppendSection();
    {
        SaveWorker worker;
        saveSection(worker);
    }
    return 0;
}
