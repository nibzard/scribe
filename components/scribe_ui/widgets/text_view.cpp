#include "text_view.h"
#include "../theme/theme.h"
#include "misc/lv_text_private.h"
#include <esp_log.h>
#include <algorithm>
#include <cstring>

static const char* TAG = "SCRIBE_TEXT_VIEW";

// Draw callback for LVGL
void text_view_draw_cb(lv_event_t* e) {
    lv_obj_t* obj = lv_event_get_target_obj(e);
    lv_layer_t* layer = lv_event_get_layer(e);
    if (!layer) {
        return;
    }

    // Get user data pointer to TextView instance
    TextView* tv = static_cast<TextView*>(lv_obj_get_user_data(obj));
    if (!tv) {
        return;
    }

    // Get object dimensions
    lv_area_t obj_coords;
    lv_obj_get_coords(obj, &obj_coords);

    int x = obj_coords.x1 + tv->inset_left_;
    int y = obj_coords.y1 + tv->inset_top_ - tv->scroll_y_;
    int width = lv_area_get_width(&obj_coords) - tv->inset_left_ - tv->inset_right_;
    if (width < 1) {
        width = 1;
    }

    // Visible region
    lv_area_t clip_area;
    lv_area_copy(&clip_area, &obj_coords);
    clip_area.x1 += tv->inset_left_;
    clip_area.y1 += tv->inset_top_;
    clip_area.x2 -= tv->inset_right_;
    clip_area.y2 -= tv->inset_bottom_;
    if (clip_area.x2 < clip_area.x1) {
        clip_area.x2 = clip_area.x1;
    }
    if (clip_area.y2 < clip_area.y1) {
        clip_area.y2 = clip_area.y1;
    }

    const Theme::Colors& colors = Theme::getColors();

    // Draw background
    lv_draw_rect_dsc_t rect_dsc;
    lv_draw_rect_dsc_init(&rect_dsc);
    rect_dsc.base.layer = layer;
    rect_dsc.bg_color = colors.bg;
    rect_dsc.border_width = 0;
    lv_draw_rect(layer, &rect_dsc, &obj_coords);

    const std::string& text = tv->text_;
    const std::vector<VisualRow>& rows = tv->layout_.rows();
    const int line_height = std::max(1, tv->line_height_);
    if (rows.empty()) {
        return;
    }

    // The rows that can be in the visible region. Row `i` is at y + i * line_height.
    const int64_t row_count = static_cast<int64_t>(rows.size());
    int64_t first = static_cast<int64_t>((clip_area.y1 - y) / line_height);
    int64_t last = static_cast<int64_t>((clip_area.y2 - y) / line_height);
    if (first < 0) {
        first = 0;
    }
    if (last > row_count - 1) {
        last = row_count - 1;
    }

    lv_draw_label_dsc_t label_dsc;
    lv_draw_label_dsc_init(&label_dsc);
    label_dsc.base.layer = layer;
    // EXPAND measures a NUL-terminated string before using text_length.
    // Ask LVGL to own exactly this segment, never the rest of the draft.
    label_dsc.text_local = 1;
    label_dsc.font = tv->font_;
    label_dsc.color = colors.text;
    label_dsc.flag = LV_TEXT_FLAG_EXPAND;  // The rows are complete. LVGL does not wrap them again.

    // Selection range
    size_t sel_start = tv->selection_start_;
    size_t sel_end = tv->selection_end_;
    if (sel_start > sel_end) {
        std::swap(sel_start, sel_end);
    }
    const size_t text_length = text.size();
    if (sel_start > text_length) sel_start = text_length;
    if (sel_end > text_length) sel_end = text_length;

    for (int64_t i = first; i <= last; i++) {
        const VisualRow& row = rows[static_cast<size_t>(i)];
        const int line_y = y + static_cast<int>(i) * line_height;
        const size_t row_end = row.start + row.length;

        // Draw the selection background when the selection overlaps the row
        if (sel_start < sel_end && sel_start < row_end && sel_end > row.start) {
            const size_t sel_row_start = std::max(sel_start, row.start);
            const size_t sel_row_end = std::min(sel_end, row_end);

            lv_area_t sel_area;
            sel_area.x1 = x + tv->rowTextX(text, row, sel_row_start);
            sel_area.y1 = line_y;
            sel_area.x2 = x + tv->rowTextX(text, row, sel_row_end) - 1;
            sel_area.y2 = line_y + line_height - 1;

            lv_draw_rect_dsc_t sel_dsc;
            lv_draw_rect_dsc_init(&sel_dsc);
            sel_dsc.base.layer = layer;
            sel_dsc.bg_color = colors.selection;
            sel_dsc.bg_opa = LV_OPA_50;
            sel_dsc.border_width = 0;
            lv_draw_rect(layer, &sel_dsc, &sel_area);
        }

        // Draw the text of the row
        if (row.length > 0) {
            tv->drawRowText(layer, &label_dsc, row, x, line_y, width);
        }
    }

    // Draw cursor
    const size_t cursor_row = tv->layout_.posToRow(tv->cursor_pos_);
    if (cursor_row < rows.size()) {
        const int cursor_y = y + static_cast<int>(cursor_row) * line_height;
        const int cursor_x = x + tv->layout_.posToX(text, tv->cursor_pos_);

        lv_area_t cursor_area;
        cursor_area.x1 = cursor_x;
        cursor_area.y1 = cursor_y;
        cursor_area.x2 = cursor_x + 2;
        cursor_area.y2 = cursor_y + line_height - 1;

        lv_draw_rect_dsc_t cursor_dsc;
        lv_draw_rect_dsc_init(&cursor_dsc);
        cursor_dsc.base.layer = layer;
        cursor_dsc.bg_color = colors.text;
        cursor_dsc.bg_opa = LV_OPA_COVER;
        cursor_dsc.border_width = 0;
        lv_draw_rect(layer, &cursor_dsc, &cursor_area);
    }
}

TextView::TextView(lv_obj_t* parent) {
    obj_ = lv_obj_create(parent);
    if (!obj_) {
        ESP_LOGE(TAG, "Failed to create TextView object");
        return;
    }

    lv_obj_set_user_data(obj_, this);

    lv_obj_set_size(obj_, LV_PCT(100), LV_PCT(100));
    lv_obj_set_pos(obj_, 0, 0);
    lv_obj_set_scrollbar_mode(obj_, LV_SCROLLBAR_MODE_OFF);
    const Theme::Colors& colors = Theme::getColors();
    lv_obj_set_style_bg_color(obj_, colors.bg, 0);
    lv_obj_set_style_bg_opa(obj_, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(obj_, 0, 0);
    lv_obj_set_style_pad_all(obj_, 0, 0);

    lv_obj_add_event_cb(obj_, text_view_draw_cb, LV_EVENT_DRAW_MAIN, nullptr);

    // The width cache starts with "not computed".
    for (int32_t& w : ascii_width_) {
        w = -1;
    }

    // Get initial viewport size
    lv_obj_update_layout(obj_);
    lv_area_t coords;
    lv_obj_get_coords(obj_, &coords);
    viewport_width_ = std::max<int32_t>(1, lv_area_get_width(&coords));
    viewport_height_ = std::max<int32_t>(1, lv_area_get_height(&coords));
    configureLayout();
    updateLayout();

    ESP_LOGI(TAG, "TextView created: viewport %dx%d, %d lines",
             viewport_width_, viewport_height_, visible_lines_);
}

TextView::~TextView() {
    if (obj_) {
        lv_obj_delete(obj_);
        obj_ = nullptr;
    }
}

void TextView::setText(const std::string& text, const TextChange* change) {
    if (change) {
        layout_.applyEdit(text_, text, *change);
    } else {
        layout_.update(text_, text);
        text_ = text;
    }

    // The cursor and the selection cannot be past the end of the text.
    const size_t length = text_.size();
    if (cursor_pos_ > length) cursor_pos_ = length;
    if (selection_start_ > length) selection_start_ = length;
    if (selection_end_ > length) selection_end_ = length;

    invalidate();
}

void TextView::setCursor(size_t pos) {
    if (pos > text_.length()) {
        pos = text_.length();
    }
    cursor_pos_ = pos;
    scrollToCursor();
    invalidate();
}

void TextView::setSelection(size_t start, size_t end) {
    selection_start_ = start;
    selection_end_ = end;
    invalidate();
}

void TextView::clearSelection() {
    selection_start_ = selection_end_ = 0;
    invalidate();
}

int TextView::maxScroll() const {
    const int content_height = static_cast<int>(std::min<size_t>(layout_.rowCount(), 1000000)) *
                               std::max(1, line_height_);
    int max_scroll = content_height - viewport_height_;
    if (typewriter_mode_) {
        // The first row and the last row can be at the center of the view.
        max_scroll += std::max(0, (viewport_height_ - line_height_) / 2);
    }
    return std::max(0, max_scroll);
}

void TextView::scrollToCursor() {
    if (layout_.rowCount() == 0) {
        scroll_y_ = 0;
        return;
    }

    const int line_height = std::max(1, line_height_);
    const size_t line = std::min(layout_.posToRow(cursor_pos_), layout_.rowCount() - 1);
    const int cursor_y = static_cast<int>(line) * line_height;

    int min_scroll = 0;
    if (typewriter_mode_) {
        min_scroll = -std::max(0, (viewport_height_ - line_height) / 2);
    }
    int max_scroll = maxScroll();
    if (max_scroll < min_scroll) {
        max_scroll = min_scroll;
    }

    int target = scroll_y_;
    if (typewriter_mode_) {
        target = cursor_y + (line_height / 2) - (viewport_height_ / 2);
    } else {
        const int cursor_bottom = cursor_y + line_height;
        const int view_top = scroll_y_;
        const int view_bottom = scroll_y_ + viewport_height_;
        if (cursor_y < view_top) {
            target = cursor_y;
        } else if (cursor_bottom > view_bottom) {
            target = cursor_bottom - viewport_height_;
        }
    }

    if (target < min_scroll) {
        target = min_scroll;
    } else if (target > max_scroll) {
        target = max_scroll;
    }

    scroll_y_ = target;
}

void TextView::scrollToLine(size_t line) {
    if (line >= layout_.rowCount()) {
        line = layout_.rowCount() > 0 ? layout_.rowCount() - 1 : 0;
    }
    const int target = static_cast<int>(line) * std::max(1, line_height_);
    scroll_y_ = std::min(target, maxScroll());
    invalidate();
}

void TextView::setTypewriterMode(bool enabled) {
    if (typewriter_mode_ == enabled) {
        return;
    }
    typewriter_mode_ = enabled;
    scrollToCursor();
    invalidate();
}

void TextView::setFont(const lv_font_t* font) {
    if (!font) {
        return;
    }
    if (font == font_) {
        return;  // The same font has the same rows
    }
    font_ = font;
    line_height_ = font->line_height > 0 ? font->line_height : 1;

    // A tab has the width of four spaces.
    const int space_width = lv_font_get_glyph_width(font_, ' ', '\0');
    tab_width_ = std::max(1, space_width) * LineLayout::kTabSpaces;

    // The widths depend on the font.
    for (int32_t& w : ascii_width_) {
        w = -1;
    }

    configureLayout();
    updateLayout();
    invalidate();
}

void TextView::setLineHeight(int height) {
    line_height_ = height > 0 ? height : 1;
    updateLayout();
    invalidate();
}

void TextView::setViewportSize(int width, int height) {
    const int new_width = width > 0 ? width : 1;
    const int new_height = height > 0 ? height : 1;
    if (new_width != viewport_width_) {
        viewport_width_ = new_width;
        configureLayout();  // The word wrap depends on the width
    }
    viewport_height_ = new_height;
    updateLayout();
    invalidate();
}

void TextView::setContentInsets(int left, int top, int right, int bottom) {
    inset_left_ = left > 0 ? left : 0;
    inset_top_ = top > 0 ? top : 0;
    inset_right_ = right > 0 ? right : 0;
    inset_bottom_ = bottom > 0 ? bottom : 0;
    invalidate();
}

void TextView::applyTheme() {
    if (!obj_) {
        return;
    }
    const Theme::Colors& colors = Theme::getColors();
    lv_obj_set_style_bg_color(obj_, colors.bg, 0);
    lv_obj_set_style_bg_opa(obj_, LV_OPA_COVER, 0);
    invalidate();
}

size_t TextView::lineToPos(size_t line) const {
    if (line < layout_.rowCount()) {
        return layout_.rows()[line].start;
    }
    return text_.length();
}

size_t TextView::moveByRows(const std::string& text, size_t pos, int rows, int32_t* goal_x) {
    if (layout_.textLength() != text.size()) {
        // The text changed, and the screen did not get the change until now.
        setText(text);
    }
    return layout_.moveByRows(text, pos, rows, goal_x);
}

// ============================================================================
// Layout
// ============================================================================

void TextView::configureLayout() {
    layout_.configure(viewport_width_, [this](const char* text, size_t length) {
        return measureText(text, length);
    });
}

void TextView::updateLayout() {
    visible_lines_ = std::max(1, viewport_height_ / std::max(1, line_height_));
    layout_.update(text_, text_);
    scrollToCursor();
}

int TextView::measureText(const char* text, size_t length) {
    if (!text || length == 0 || !font_) {
        return 0;
    }

    lv_text_attributes_t attrs;
    lv_text_attributes_init(&attrs);
    attrs.letter_space = 0;
    attrs.line_space = 0;
    attrs.text_flags = LV_TEXT_FLAG_NONE;

    // Most characters are ASCII, and they occur many times. The cache stops the repeated
    // measurement of the same character during a full word wrap.
    if (length == 1) {
        const unsigned char c = static_cast<unsigned char>(text[0]);
        if (c == '\t') {
            return tab_width_;
        }
        if (c < 0x80) {
            if (ascii_width_[c] < 0) {
                ascii_width_[c] = lv_text_get_width(text, 1, font_, &attrs);
            }
            return ascii_width_[c];
        }
    }

    const char* tab = static_cast<const char*>(memchr(text, '\t', length));
    if (!tab) {
        return lv_text_get_width(text, static_cast<uint32_t>(length), font_, &attrs);
    }

    int width = 0;
    size_t offset = 0;
    while (offset < length) {
        const char* next_tab =
            static_cast<const char*>(memchr(text + offset, '\t', length - offset));
        const size_t chunk_len = next_tab ? static_cast<size_t>(next_tab - (text + offset))
                                          : (length - offset);
        if (chunk_len > 0) {
            width += lv_text_get_width(text + offset, static_cast<uint32_t>(chunk_len), font_,
                                       &attrs);
        }
        if (next_tab) {
            width += tab_width_;
            offset += chunk_len + 1;
        } else {
            break;
        }
    }

    return width;
}

int TextView::rowTextX(const std::string& text, const VisualRow& row, size_t pos) {
    if (pos <= row.start) {
        return 0;
    }
    pos = std::min(pos, row.start + row.length);
    return measureText(text.data() + row.start, pos - row.start);
}

void TextView::drawRowText(lv_layer_t* layer, lv_draw_label_dsc_t* dsc, const VisualRow& row, int x,
                           int y, int width) {
    const char* text = text_.data() + row.start;
    const size_t length = row.length;

    // LVGL has no glyph for a tab. The text is drawn in segments between the tabs, and each tab
    // moves the position by the width of four spaces.
    size_t start = 0;
    int offset = 0;
    while (start < length) {
        const char* tab = static_cast<const char*>(memchr(text + start, '\t', length - start));
        const size_t end = tab ? static_cast<size_t>(tab - text) : length;
        if (end > start) {
            lv_area_t text_area;
            text_area.x1 = x + offset;
            text_area.y1 = y;
            text_area.x2 = x + width - 1;
            text_area.y2 = y + std::max(1, line_height_) - 1;

            dsc->text = text + start;
            dsc->text_length = static_cast<uint32_t>(end - start);
            lv_draw_label(layer, dsc, &text_area);

            offset += measureText(text + start, end - start);
        }
        if (!tab) {
            break;
        }
        offset += tab_width_;
        start = end + 1;
    }
}

void TextView::invalidate() {
    if (obj_) {
        lv_obj_invalidate(obj_);
    }
}
