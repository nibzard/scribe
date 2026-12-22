#include "undo_stack.h"

void UndoStack::setLimits(size_t max_commands, size_t max_text_bytes) {
    max_commands_ = max_commands;
    max_text_bytes_ = max_text_bytes;
    trim();
}

bool UndoStack::push(Command cmd) {
    const size_t bytes = commandBytes(cmd);
    if (bytes > kMaxUndoableEditBytes) {
        // The edit is too large to hold for undo. The edits before it are not safe to undo
        // without it, thus the history starts again.
        clear();
        return false;
    }
    // Remove any redo history
    discardRedo();
    stack_.push_back(std::move(cmd));
    undo_index_ = stack_.size();
    text_bytes_ += bytes;
    trim();
    return true;
}

Command UndoStack::undo() {
    if (!canUndo()) return Command{CommandType::INSERT, 0, "", 0, ""};
    return stack_[--undo_index_];
}

Command UndoStack::redo() {
    if (!canRedo()) return Command{CommandType::INSERT, 0, "", 0, ""};
    return stack_[undo_index_++];
}

void UndoStack::clear() {
    stack_.clear();
    undo_index_ = 0;
    text_bytes_ = 0;
}

void UndoStack::discardRedo() {
    if (undo_index_ >= stack_.size()) return;
    for (size_t i = undo_index_; i < stack_.size(); i++) {
        text_bytes_ -= commandBytes(stack_[i]);
    }
    stack_.resize(undo_index_);
}

void UndoStack::trim() {
    // The newest command stays, also when it is larger than the text limit.
    while (stack_.size() > 1 &&
           (stack_.size() > max_commands_ || text_bytes_ > max_text_bytes_)) {
        const size_t drop = stack_.size() / 2;
        for (size_t i = 0; i < drop; i++) {
            text_bytes_ -= commandBytes(stack_[i]);
        }
        stack_.erase(stack_.begin(), stack_.begin() + static_cast<ptrdiff_t>(drop));
        undo_index_ = undo_index_ > drop ? undo_index_ - drop : 0;
    }
}
