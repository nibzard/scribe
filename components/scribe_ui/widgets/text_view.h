#pragma once

#include <lvgl.h>
#include <string>
#include <utility>
#include "line_layout.h"

// Custom TextView widget for text rendering.
// Shows the visible rows of the text, with cursor and selection.
// LineLayout holds the word wrap. The view is also the row navigator of the editor, thus Up, Down,
// PageUp, and PageDown move by the rows that the user sees.
class TextView : public RowNavigator {
public:
    TextView(lv_obj_t* parent);
    ~TextView() override;

    // LVGL object access
    lv_obj_t* obj() const { return obj_; }

    // Set text content. Only the paragraphs that changed get a new word wrap.
    void setText(const std::string& text, const TextChange* change = nullptr);

    // Text content
    std::string getText() const { return text_; }

    // Cursor position (byte offset)
    void setCursor(size_t pos);
    bool cursorInLowerHalf() const {
        return static_cast<int>(layout_.posToRow(cursor_pos_)) * line_height_ - scroll_y_ >
               viewport_height_ / 2;
    }
    size_t getCursor() const { return cursor_pos_; }

    // Selection (byte offsets)
    void setSelection(size_t start, size_t end);
    void clearSelection();
    std::pair<size_t, size_t> getSelection() const {
        return {selection_start_, selection_end_};
    }

    // Viewport management
    void scrollToCursor();
    void scrollToLine(size_t line);

    // Configuration
    void setTypewriterMode(bool enabled);
    bool isTypewriterMode() const { return typewriter_mode_; }
    void setFont(const lv_font_t* font);
    void setLineHeight(int height);
    void setViewportSize(int width, int height);
    void setContentInsets(int left, int top, int right, int bottom);
    void applyTheme();

    // Rows
    size_t getLineCount() const { return layout_.rowCount(); }
    size_t posToLine(size_t pos) const { return layout_.posToRow(pos); }
    size_t lineToPos(size_t line) const;

    // RowNavigator. The methods run on the LVGL task.
    size_t moveByRows(const std::string& text, size_t pos, int rows, int32_t* goal_x) override;
    int visibleRows() const override { return visible_lines_; }

protected:
    lv_obj_t* obj_ = nullptr;
    std::string text_;
    LineLayout layout_;
    size_t cursor_pos_ = 0;
    size_t selection_start_ = 0;
    size_t selection_end_ = 0;

    // Rendering configuration
    const lv_font_t* font_ = LV_FONT_DEFAULT;
    int line_height_ = 20;
    int viewport_width_ = 0;   // Width for the text, without the insets
    int viewport_height_ = 0;  // Height for the text, without the insets
    int tab_width_ = 40;       // A tab has the width of four spaces
    int inset_left_ = 0;
    int inset_top_ = 0;
    int inset_right_ = 0;
    int inset_bottom_ = 0;

    // Viewport state
    int scroll_y_ = 0;
    int visible_lines_ = 20;
    bool typewriter_mode_ = true;

    // Width of the ASCII characters in the current font. A negative value is not computed.
    int32_t ascii_width_[128] = {};

    void configureLayout();
    void updateLayout();
    int measureText(const char* text, size_t length);
    int rowTextX(const std::string& text, const VisualRow& row, size_t pos);
    void drawRowText(lv_layer_t* layer, lv_draw_label_dsc_t* dsc, const VisualRow& row, int x, int y,
                     int width);
    int maxScroll() const;
    void invalidate();

    // Allow LVGL draw callback to access internals for rendering
    friend void text_view_draw_cb(lv_event_t* e);
};
