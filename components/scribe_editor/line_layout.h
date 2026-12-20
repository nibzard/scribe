#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

// Byte span of one revision. The view falls back to a comparison after
// loading a different document or missing one or more revisions.
struct TextChange {
    size_t position;
    size_t removed;
    size_t inserted;
};

// One row of text on the screen. The offsets are byte offsets into the document.
struct VisualRow {
    size_t start = 0;   // First byte of the row
    size_t length = 0;  // Bytes that the row shows
    size_t next = 0;    // First byte of the next row. It is the document length for the last row.
};

// The row does not show the newline, a '\r' before a newline, and the spaces of a word wrap.
// `length` stops before these bytes, and `next` includes them.

// Word wrap cache for the editor view.
// The class has no display code. The caller supplies the function that measures text width.
// After an edit, call update() with the old and the new text. update() wraps only the paragraphs
// that changed and keeps the other rows.
class LineLayout {
public:
    using MeasureFn = std::function<int32_t(const char* text, size_t length)>;

    // Sets the wrap width in pixels and the width function. The next update() wraps the full text.
    void configure(int32_t wrap_width, MeasureFn measure);

    // True when the font or the width changed and the rows are not valid.
    bool needsRebuild() const { return dirty_; }

    // Applies the text change from `old_text` to `new_text`.
    // `old_text` must be the text of the last update() or rebuild() call.
    void update(const std::string& old_text, const std::string& new_text);

    // Update a mirror whose previous revision matches the supplied change.
    void applyEdit(std::string& mirror, const std::string& text, const TextChange& edit);

    // Wraps the full text.
    void rebuild(const std::string& text);

    const std::vector<VisualRow>& rows() const { return rows_; }
    size_t rowCount() const { return rows_.size(); }
    int32_t wrapWidth() const { return wrap_width_; }

    // Length of the text for which the rows are valid.
    size_t textLength() const { return rows_text_length_; }

    // Row that shows byte `pos`. A position at the end of a row is on the next row,
    // except at the end of the text.
    size_t posToRow(size_t pos) const;

    // Pixel x of byte `pos` in its row.
    int32_t posToX(const std::string& text, size_t pos) const;

    // Byte position on `row` that is nearest to pixel `x`.
    size_t xToPos(const std::string& text, size_t row, int32_t x) const;

    // Byte position that is `rows` rows away from `pos`. A negative `rows` moves up.
    // `goal_x` holds the wanted x position between calls. Set it to a negative value
    // before the first move. When the row is shorter than `goal_x`, the result is the row end.
    size_t moveByRows(const std::string& text, size_t pos, int rows, int32_t* goal_x) const;

    // Width of one tab, in spaces.
    static constexpr int kTabSpaces = 4;

private:
    std::vector<VisualRow> rows_;
    MeasureFn measure_;
    int32_t wrap_width_ = 0;
    size_t rows_text_length_ = 0;  // Length of the text for which the rows are valid
    bool dirty_ = true;

    // Wraps the complete paragraphs in the byte range [start, end) of `text`.
    void wrapRange(const std::string& text, size_t start, size_t end, std::vector<VisualRow>& out) const;
    void updateRange(const std::string& old_text, const std::string& new_text,
                     size_t prefix, size_t suffix);
    int32_t charWidth(const char* text, size_t pos, size_t length) const;
};

// Row navigation for the editor core. The view sets it with EditorCore::setRowNavigator().
// When a navigator is set, Up, Down, PageUp, and PageDown move by screen rows.
class RowNavigator {
public:
    virtual ~RowNavigator() = default;

    // See LineLayout::moveByRows. `text` is the current document text.
    virtual size_t moveByRows(const std::string& text, size_t pos, int rows, int32_t* goal_x) = 0;

    // Number of rows that fit in the viewport. The result is 1 or more.
    virtual int visibleRows() const = 0;
};
