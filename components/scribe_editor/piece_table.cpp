#include "piece_table.h"

#include <algorithm>
#include <atomic>
#include <utility>

PieceTable::PieceTable() : total_length_(0) {
    original_buffer_ = std::make_shared<std::string>();
    add_buffer_ = std::make_shared<std::string>();
    add_shares_ = std::make_shared<std::atomic<int>>(0);
    // Initial state: empty document with single empty piece
    pieces_.push_back(Piece(Piece::Type::ORIGINAL, 0, 0, 0));
}

void PieceTable::load(const std::string& content) {
    original_buffer_ = std::make_shared<std::string>(content);
    // A new buffer has no snapshot. A snapshot of the old buffer keeps the old buffer and the
    // old count of its shares.
    add_buffer_ = std::make_shared<std::string>();
    add_shares_ = std::make_shared<std::atomic<int>>(0);
    pieces_.clear();
    if (content.empty()) {
        pieces_.push_back(Piece(Piece::Type::ORIGINAL, 0, 0, 0));
    } else {
        pieces_.push_back(Piece(Piece::Type::ORIGINAL, 0, 0, content.length()));
    }
    total_length_ = content.length();
}

void PieceTable::insert(size_t pos, const std::string& text) {
    if (text.empty()) return;
    if (pos > total_length_) pos = total_length_;

    ensureUniqueAddBuffer();

    // Text that is added at the end of the document extends the last piece.
    // A snapshot can share the old add buffer, thus the buffer is private from here on.
    if (pos == total_length_ && !pieces_.empty()) {
        Piece& last = pieces_.back();
        const size_t add_start = add_buffer_->length();
        if (last.type == Piece::Type::ADD && last.start + last.length == add_start) {
            add_buffer_->append(text);
            last.length += text.length();
            total_length_ += text.length();
            return;
        }
        if (last.length == 0) {
            // The empty piece of an empty document becomes the new piece.
            add_buffer_->append(text);
            last = Piece(Piece::Type::ADD, 0, add_start, text.length());
            total_length_ += text.length();
            return;
        }
    }

    // Find and split piece at insertion point
    PiecePos ppos = findPiece(pos);
    splitPiece(ppos.piece_index, ppos.offset_in_piece);

    // Add text to add buffer
    size_t add_start = add_buffer_->length();
    add_buffer_->append(text);

    // Insert new piece (before when inserting at piece start)
    Piece new_piece(Piece::Type::ADD, 0, add_start, text.length());
    size_t insert_index = ppos.piece_index + (ppos.offset_in_piece > 0 ? 1 : 0);
    pieces_.insert(pieces_.begin() + static_cast<ptrdiff_t>(insert_index), new_piece);

    total_length_ += text.length();
}

void PieceTable::remove(size_t start, size_t end) {
    if (start >= end) return;
    if (end > total_length_) end = total_length_;
    if (start >= total_length_) return;

    // Find and split at both boundaries
    PiecePos start_pos = findPiece(start);
    splitPiece(start_pos.piece_index, start_pos.offset_in_piece);

    PiecePos end_pos = findPiece(end);
    splitPiece(end_pos.piece_index, end_pos.offset_in_piece);

    // Remove pieces between start and end
    size_t remove_start = start_pos.piece_index + (start_pos.offset_in_piece > 0 ? 1 : 0);
    size_t remove_end = end_pos.piece_index + (end_pos.offset_in_piece > 0 ? 1 : 0);
    if (remove_start < remove_end) {
        pieces_.erase(pieces_.begin() + static_cast<ptrdiff_t>(remove_start),
                      pieces_.begin() + static_cast<ptrdiff_t>(remove_end));
    }

    // Recalculate length
    total_length_ = 0;
    for (const auto& p : pieces_) {
        total_length_ += p.length;
    }
    if (pieces_.empty()) {
        pieces_.push_back(Piece(Piece::Type::ORIGINAL, 0, 0, 0));
    }
}

std::string PieceTable::getText() const {
    return getTextRange(0, total_length_);
}

std::string PieceTable::getTextRange(size_t start, size_t end) const {
    if (end > total_length_) end = total_length_;
    if (start >= end) return "";

    std::string result;
    result.reserve(end - start);

    PiecePos start_pos = findPiece(start);
    PiecePos end_pos = findPiece(end);

    for (size_t i = start_pos.piece_index; i <= end_pos.piece_index; ++i) {
        const Piece& p = pieces_[i];
        const std::string& buffer = (p.type == Piece::Type::ORIGINAL) ? *original_buffer_ : *add_buffer_;

        size_t piece_start = (i == start_pos.piece_index) ? p.start + start_pos.offset_in_piece : p.start;
        size_t piece_end = (i == end_pos.piece_index) ? p.start + end_pos.offset_in_piece : p.start + p.length;

        if (piece_start < piece_end) {
            result.append(buffer, piece_start, piece_end - piece_start);
        }
    }

    return result;
}

PieceTable::PiecePos PieceTable::findPiece(size_t pos) const {
    if (pieces_.empty()) {
        return {0, 0};
    }
    size_t accumulated = 0;
    for (size_t i = 0; i < pieces_.size(); ++i) {
        if (accumulated + pieces_[i].length >= pos) {
            return {i, pos - accumulated};
        }
        accumulated += pieces_[i].length;
    }
    return {pieces_.size() - 1, pieces_.back().length};
}

void PieceTable::splitPiece(size_t piece_index, size_t offset) {
    if (offset == 0 || offset >= pieces_[piece_index].length) return;

    Piece& p = pieces_[piece_index];
    Piece right(p.type, p.buffer_index, p.start + offset, p.length - offset);
    p.length = offset;

    pieces_.insert(pieces_.begin() + static_cast<ptrdiff_t>(piece_index) + 1, right);
}

void PieceTable::compact() {
    // Serialize current state to new original buffer
    std::string full_text = getText();

    original_buffer_ = std::make_shared<std::string>(std::move(full_text));
    add_buffer_ = std::make_shared<std::string>();
    add_shares_ = std::make_shared<std::atomic<int>>(0);
    pieces_.clear();
    pieces_.push_back(Piece(Piece::Type::ORIGINAL, 0, 0, original_buffer_->length()));
}

size_t PieceTable::unusedBytes() const {
    size_t used_original = 0;
    size_t used_add = 0;
    for (const auto& p : pieces_) {
        if (p.type == Piece::Type::ORIGINAL) {
            used_original += p.length;
        } else {
            used_add += p.length;
        }
    }
    const size_t unused_original = original_buffer_->size() > used_original
                                       ? original_buffer_->size() - used_original
                                       : 0;
    const size_t unused_add =
        add_buffer_->size() > used_add ? add_buffer_->size() - used_add : 0;
    return unused_original + unused_add;
}

bool PieceTable::maybeCompact(size_t max_pieces) {
    if (pieces_.size() > max_pieces) {
        compact();
        return true;
    }
    // An empty document has no text to keep. The buffers of the text that the user deleted
    // go away.
    if (total_length_ == 0) {
        if (original_buffer_->empty() && add_buffer_->empty() && pieces_.size() == 1) {
            return false;
        }
        compact();
        return true;
    }
    const size_t unused = unusedBytes();
    if ((unused > kMinUnusedBytes && unused > total_length_) || unused > kMaxUnusedBytes) {
        compact();
        return true;
    }
    return false;
}

PieceTableSnapshot PieceTable::createSnapshot() const {
    PieceTableSnapshot snapshot;
    snapshot.share = SnapshotShare(add_shares_);
    snapshot.original_buffer = original_buffer_;
    snapshot.add_buffer = add_buffer_;
    snapshot.pieces = pieces_;
    snapshot.total_length = total_length_;
    return snapshot;
}

void PieceTable::ensureUniqueAddBuffer() {
    // A snapshot holds the add buffer (see the threading model in the header). The buffer of
    // the snapshot must not change, thus the table takes a private copy before it appends.
    //
    // The read is an acquire: the reads of the task that put the last snapshot away come
    // before the append, thus the append cannot free a block that the task reads. The new
    // buffer has no snapshot.
    if (add_shares_->load(std::memory_order_acquire) != 0) {
        add_buffer_ = std::make_shared<std::string>(*add_buffer_);
        add_shares_ = std::make_shared<std::atomic<int>>(0);
    }
}

SnapshotShare::SnapshotShare(std::shared_ptr<std::atomic<int>> count) : count_(std::move(count)) {
    // The table makes the share on its task, and it reads the count on that task. The
    // increment needs no order.
    count_->fetch_add(1, std::memory_order_relaxed);
}

SnapshotShare::SnapshotShare(const SnapshotShare& other) : count_(other.count_) {
    // A copy can come on the task of a snapshot. The count holds the share that the copy comes
    // from until after this line, thus the count does not come to zero between the two, and
    // the increment needs no order.
    if (count_) count_->fetch_add(1, std::memory_order_relaxed);
}

SnapshotShare& SnapshotShare::operator=(const SnapshotShare& other) {
    // The share of this object goes away with `copy` at the end of the function.
    SnapshotShare copy(other);
    count_.swap(copy.count_);
    return *this;
}

SnapshotShare::SnapshotShare(SnapshotShare&& other) noexcept : count_(std::move(other.count_)) {}

SnapshotShare& SnapshotShare::operator=(SnapshotShare&& other) noexcept {
    if (this != &other) {
        // Release this object's share immediately so the moved-from snapshot does not hold
        // a stale share count alive while its buffer pointer is null.
        if (count_) count_->fetch_sub(1, std::memory_order_release);
        count_ = std::move(other.count_);
    }
    return *this;
}

SnapshotShare::~SnapshotShare() {
    // The reads of the holder of the snapshot come before this line. The release brings them
    // before the append of the table, which reads the count with acquire.
    if (count_) count_->fetch_sub(1, std::memory_order_release);
}
