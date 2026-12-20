#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// Command types for undo/redo
enum class CommandType : uint8_t {
    INSERT,
    DELETE,
    REPLACE  // Text is removed and other text is inserted at the same position
};

// Edit command for undo/redo
struct Command {
    CommandType type;
    size_t position;             // Where the edit started
    std::string text;            // INSERT: the inserted text. DELETE: the deleted text.
                                 // REPLACE: the new text.
    size_t length;               // INSERT: the length of `text`. DELETE: the length of the deleted
                                 // text. REPLACE: the length of the text that was replaced.
    std::string replaced_text;   // REPLACE only: the text that was replaced
};

// Undo/redo stack with limits. When the oldest commands go past a limit, the stack discards
// the oldest half. The limits stop a long session from using all the memory.
class UndoStack {
public:
    static constexpr size_t kDefaultMaxCommands = 5000;
    static constexpr size_t kDefaultMaxTextBytes = 512 * 1024;
    // An edit with more text than this is not recorded. The edits before it cannot be undone
    // safely either: their positions are not valid after the edit. The stack is empty after
    // such an edit.
    static constexpr size_t kMaxUndoableEditBytes = 1024 * 1024;

    UndoStack() = default;

    // Changes the limits. The change applies to the commands that are pushed later.
    void setLimits(size_t max_commands, size_t max_text_bytes);

    // Record a command for undo. Commands that can be redone are discarded. The function
    // returns false when the command has more text than `kMaxUndoableEditBytes`: then the
    // command is not recorded and the stack is empty.
    bool push(const Command& cmd);

    // Perform undo
    Command undo();

    // Perform redo
    Command redo();

    // Check if undo/redo available
    bool canUndo() const { return undo_index_ > 0; }
    bool canRedo() const { return undo_index_ < stack_.size(); }

    // Clear stack (e.g., on document load)
    void clear();

    size_t size() const { return stack_.size(); }
    size_t maxCommands() const { return max_commands_; }
    size_t maxTextBytes() const { return max_text_bytes_; }
    size_t textBytes() const { return text_bytes_; }

private:
    std::vector<Command> stack_;
    size_t undo_index_ = 0;
    size_t max_commands_ = kDefaultMaxCommands;
    size_t max_text_bytes_ = kDefaultMaxTextBytes;
    size_t text_bytes_ = 0;

    static size_t commandBytes(const Command& cmd) {
        return cmd.text.size() + cmd.replaced_text.size();
    }
    void discardRedo();
    void trim();
};
