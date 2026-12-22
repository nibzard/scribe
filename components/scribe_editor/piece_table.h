#pragma once

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

// The largest document that the editor holds and that the storage code reads. A document
// that would grow past it does not take the edit, and a file that is larger stays on the
// card. The same number is in both places: the device never makes a file that it cannot
// open again.
//
// The budget behind the number, for the 32 MB of PSRAM of the Tab5: the editor holds the
// text twice (the original buffer and the text cache) and the add buffer holds at most one
// more text; the undo history holds at most 512 KB of text and one edit of at most 1 MB; a
// read of a file takes the text once more; and a switch of the project holds the old
// document and the new one for a moment. That is six times the text and 1.5 MB at the most:
// 25.5 MB for a document at the limit. The rest is for LVGL, the Wi-Fi and the tasks. The
// device measurements must also account for the wrapped rows of the display.
constexpr size_t kMaxDocumentBytes = 4 * 1024 * 1024;
// A 4 MiB file of newlines alone would require more than 48 MiB for
// VisualRow records on the Tab5. Limit hard lines before wrapping.
constexpr size_t kMaxDocumentLines = 128 * 1024;
inline bool fitsDocument(const std::string& text) {
    return text.size() <= kMaxDocumentBytes &&
           static_cast<size_t>(std::count(text.begin(), text.end(), '\n')) < kMaxDocumentLines;
}

// Piece table editor for efficient edits and snapshots
// Based on the piece table data structure used in VS Code, AbiWord, etc.

struct Piece {
    enum class Type { ORIGINAL, ADD };

    Type type;
    size_t buffer_index;  // Index into original or add buffer
    size_t start;         // Start offset in buffer
    size_t length;        // Length of this piece

    Piece(Type t, size_t buf_idx, size_t s, size_t l)
        : type(t), buffer_index(buf_idx), start(s), length(l) {}
};

// A snapshot holds one `SnapshotShare` in each of its copies. The table counts the shares to
// know whether a snapshot holds its add buffer. See the threading model of PieceTable.
class SnapshotShare {
public:
    SnapshotShare() = default;
    SnapshotShare(const SnapshotShare& other);
    SnapshotShare& operator=(const SnapshotShare& other);
    SnapshotShare(SnapshotShare&& other) noexcept;
    SnapshotShare& operator=(SnapshotShare&& other) noexcept;
    ~SnapshotShare();

private:
    friend class PieceTable;
    explicit SnapshotShare(std::shared_ptr<std::atomic<int>> count);

    // The count of the table. A snapshot that does not come from a table has no share.
    std::shared_ptr<std::atomic<int>> count_;
};

struct PieceTableSnapshot {
    // Keep the share with the buffers. The table appends to the add buffer in place only when
    // no snapshot holds a share. Do not keep a copy of a buffer after the snapshot is gone.
    SnapshotShare share;
    std::shared_ptr<const std::string> original_buffer;
    std::shared_ptr<const std::string> add_buffer;
    std::vector<Piece> pieces;
    size_t total_length = 0;
};

// The piece table of a document.
//
// Threading model: all calls of a PieceTable run on the UI task, also `createSnapshot`. A
// snapshot shares the buffers of the table through `shared_ptr`. The buffers of a snapshot
// never change: before the table appends to the add buffer, it makes a private copy when a
// snapshot holds that buffer. The original buffer is never changed, only replaced. The
// storage task reads only the buffers of a snapshot that the UI task gave it.
//
// The storage task also puts the snapshot away. The table sees that in the count of the
// shares, and not in `use_count()`: that read gives no order, and without an order the
// append can come before the reads of the storage task, and it can free the block that the
// task reads. The destructor of a share decrements the count with release, and the table
// reads the count with acquire before an append.
class PieceTable {
public:
    // The piece list is rebuilt when it grows past this count. See maybeCompact().
    static constexpr size_t kCompactThreshold = 256;
    // The table also compacts when the buffers hold more unused bytes than this and more
    // than the live text. A compaction copies the live text, thus it must free more than
    // it costs.
    static constexpr size_t kMinUnusedBytes = 32 * 1024;
    // Upper bound on unused bytes even on large documents, so add_buffer_ waste and CoW cost
    // stay bounded near kMaxDocumentBytes.
    static constexpr size_t kMaxUnusedBytes = 1024 * 1024;

    PieceTable();
    ~PieceTable() = default;
    // One task owns the table. A copy would share the count of the shares with the original.
    PieceTable(const PieceTable&) = delete;
    PieceTable& operator=(const PieceTable&) = delete;

    // Load initial document (sets original buffer)
    void load(const std::string& content);

    // Insert text at position. Text that is added at the end of the document extends the last
    // piece, so that typing does not add pieces.
    void insert(size_t pos, const std::string& text);

    // Delete range [start, end)
    void remove(size_t start, size_t end);

    // Get full document text
    std::string getText() const;

    // Get text range
    std::string getTextRange(size_t start, size_t end) const;

    // Get document length
    size_t length() const { return total_length_; }

    // Number of pieces
    size_t pieceCount() const { return pieces_.size(); }

    // Get piece list (for snapshots)
    const std::vector<Piece>& getPieces() const { return pieces_; }

    // Snapshot for background serialization
    PieceTableSnapshot createSnapshot() const;

    // Rebuild from the current text. The result is one piece, and the buffers hold the text
    // of the document only.
    void compact();

    // Compacts when the piece list has more than `max_pieces` pieces, or when the buffers
    // hold more unused bytes than `kMinUnusedBytes` and more than the live text. An empty
    // document releases its buffers. Returns true when it compacted. Without the piece
    // limit, each edit adds a piece. Without the byte limit, the add buffer grows with
    // every deletion and never shrinks while the user types at the end of the document.
    bool maybeCompact(size_t max_pieces = kCompactThreshold);

    // The bytes of the buffers
    size_t originalBufferBytes() const { return original_buffer_->size(); }
    size_t addBufferBytes() const { return add_buffer_->size(); }
    // The bytes of the buffers that no piece uses
    size_t unusedBytes() const;

private:
    // Original document buffer (immutable)
    std::shared_ptr<std::string> original_buffer_;

    // Add buffer for all insertions (append-only)
    std::shared_ptr<std::string> add_buffer_;

    // The number of the shares that the snapshots of `add_buffer_` hold. The count changes
    // with the buffer.
    std::shared_ptr<std::atomic<int>> add_shares_;

    // Piece list describing document structure
    std::vector<Piece> pieces_;

    // Cached total length
    size_t total_length_;

    // Find piece containing position
    struct PiecePos {
        size_t piece_index;
        size_t offset_in_piece;
    };
    PiecePos findPiece(size_t pos) const;

    // Split piece at position
    void splitPiece(size_t piece_index, size_t offset);

    // Ensure add buffer is not shared before mutation
    void ensureUniqueAddBuffer();
};
