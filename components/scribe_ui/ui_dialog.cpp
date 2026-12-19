#include "ui_dialog.h"

#include "theme/theme.h"

#include <initializer_list>

namespace UiDialog {

namespace {

// Base sizes. The scale of the user interface changes them.
constexpr int kPanelBaseWidthMargin = 40;
constexpr int kPanelBasePadding = 20;
constexpr int kPanelBaseRowGap = 10;
constexpr int kPanelBaseHeightMargin = 60;
constexpr int kFieldBaseHeight = 44;
constexpr int kFieldBaseGap = 10;
constexpr int kCaptionBaseWidth = 110;
constexpr int kButtonBaseHeight = 44;
constexpr int kScrollbarBaseWidth = 6;

// The most height of the panel: the display keeps a margin around the panel
int maxPanelHeight() {
    const int height = LV_VER_RES - Theme::scalePx(kPanelBaseHeightMargin);
    return height > 0 ? height : 1;
}

// Two or more flags make an `int` in C++. The functions of LVGL need the type of one flag.
lv_obj_flag_t flags(std::initializer_list<lv_obj_flag_t> list) {
    int value = 0;
    for (lv_obj_flag_t flag : list) {
        value |= static_cast<int>(flag);
    }
    return static_cast<lv_obj_flag_t>(value);
}

// A line of the panel. Its parts are one beside the other. The line is as wide as the panel.
// The line has no style of the theme.
lv_obj_t* createLine(lv_obj_t* panel) {
    lv_obj_t* line = lv_obj_create(panel);
    lv_obj_remove_style_all(line);
    lv_obj_set_size(line, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_remove_flag(line, flags({LV_OBJ_FLAG_CLICKABLE, LV_OBJ_FLAG_CLICK_FOCUSABLE,
                                    LV_OBJ_FLAG_SCROLLABLE, LV_OBJ_FLAG_SNAPPABLE}));
    lv_obj_set_layout(line, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(line, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(line, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(line, Theme::scalePx(kFieldBaseGap), 0);
    return line;
}

// The text of a label of the panel: the width of the panel, and the font of the body
void setPanelLabel(lv_obj_t* label, const char* text, lv_label_long_mode_t long_mode) {
    lv_label_set_text(label, text ? text : "");
    lv_label_set_long_mode(label, long_mode);
    lv_obj_set_width(label, lv_pct(100));
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(label, Theme::getColors().text, 0);
    lv_obj_set_style_text_font(label, Theme::getUIFont(Theme::UiFontRole::Body), 0);
}

}  // namespace

lv_obj_t* createOverlay() {
    lv_obj_t* overlay = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(overlay);
    lv_obj_set_pos(overlay, 0, 0);
    // The size follows the display, also after a change of the orientation.
    lv_obj_set_size(overlay, lv_pct(100), lv_pct(100));
    lv_obj_set_style_bg_color(overlay, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(overlay, LV_OPA_50, 0);

    // The layer takes each click. A click must not give the focus to the layer.
    lv_obj_add_flag(overlay, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(overlay, flags({LV_OBJ_FLAG_CLICK_FOCUSABLE, LV_OBJ_FLAG_SCROLLABLE,
                                       LV_OBJ_FLAG_SNAPPABLE}));

    // The panel is in the center of the display.
    lv_obj_set_layout(overlay, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(overlay, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(overlay, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);

    lv_obj_add_flag(overlay, LV_OBJ_FLAG_HIDDEN);
    return overlay;
}

lv_obj_t* createPanel(lv_obj_t* overlay, int base_width) {
    const Theme::Colors& colors = Theme::getColors();
    lv_obj_t* panel = lv_obj_create(overlay);
    lv_obj_remove_style_all(panel);
    lv_obj_set_width(panel, Theme::fitWidth(base_width, kPanelBaseWidthMargin));
    lv_obj_set_height(panel, LV_SIZE_CONTENT);
    lv_obj_set_style_max_height(panel, maxPanelHeight(), 0);

    // A click on the panel must not take the focus from the object of the form that has it.
    lv_obj_remove_flag(panel, flags({LV_OBJ_FLAG_CLICK_FOCUSABLE, LV_OBJ_FLAG_SNAPPABLE}));
    lv_obj_set_scrollbar_mode(panel, LV_SCROLLBAR_MODE_AUTO);

    lv_obj_set_style_bg_color(panel, colors.fg, 0);
    lv_obj_set_style_bg_opa(panel, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(panel, colors.border, 0);
    lv_obj_set_style_border_opa(panel, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(panel, 1, 0);
    lv_obj_set_style_radius(panel, Theme::scalePx(8), 0);
    lv_obj_set_style_pad_all(panel, Theme::scalePx(kPanelBasePadding), 0);
    lv_obj_set_style_pad_row(panel, Theme::scalePx(kPanelBaseRowGap), 0);
    lv_obj_set_style_text_color(panel, colors.text, 0);
    lv_obj_set_style_text_font(panel, Theme::getUIFont(Theme::UiFontRole::Body), 0);

    const int scrollbar_width = Theme::scalePx(kScrollbarBaseWidth);
    lv_obj_set_style_width(panel, scrollbar_width, LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_color(panel, colors.border, LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_opa(panel, LV_OPA_COVER, LV_PART_SCROLLBAR);
    lv_obj_set_style_radius(panel, LV_RADIUS_CIRCLE, LV_PART_SCROLLBAR);
    lv_obj_set_style_pad_right(panel, Theme::scalePx(4), LV_PART_SCROLLBAR);

    // The parts start at the top of the panel. Then each part is reachable when the panel
    // scrolls.
    lv_obj_set_layout(panel, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(panel, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(panel, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    return panel;
}

lv_obj_t* addTitle(lv_obj_t* panel, const char* text) {
    lv_obj_t* label = lv_label_create(panel);
    setPanelLabel(label, text, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_style_text_font(label, Theme::getUIFont(Theme::UiFontRole::Title), 0);
    return label;
}

lv_obj_t* addText(lv_obj_t* panel, const char* text) {
    lv_obj_t* label = lv_label_create(panel);
    setPanelLabel(label, text, LV_LABEL_LONG_MODE_WRAP);
    return label;
}

lv_obj_t* addField(lv_obj_t* panel, const char* caption, const char* placeholder) {
    lv_obj_t* line = createLine(panel);
    if (caption && caption[0]) {
        lv_obj_t* label = lv_label_create(line);
        lv_label_set_text(label, caption);
        lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_width(label, Theme::scalePx(kCaptionBaseWidth));
        lv_obj_set_style_text_color(label, Theme::getColors().text, 0);
        lv_obj_set_style_text_font(label, Theme::getUIFont(Theme::UiFontRole::Body), 0);
    }

    // The field has the rest of the width of the line.
    const Theme::Colors& colors = Theme::getColors();
    lv_obj_t* field = lv_textarea_create(line);
    lv_obj_set_flex_grow(field, 1);
    lv_obj_set_height(field, Theme::scalePx(kFieldBaseHeight));
    lv_textarea_set_one_line(field, true);
    lv_textarea_set_placeholder_text(field, placeholder ? placeholder : "");

    // A touch gives the focus to the field. The panel scrolls to the field that gets the focus.
    lv_obj_add_flag(field, flags({LV_OBJ_FLAG_CLICK_FOCUSABLE, LV_OBJ_FLAG_SCROLL_ON_FOCUS}));

    // The field is darker than the panel, so that the user sees where the text goes.
    lv_obj_set_style_bg_color(field, colors.bg, 0);
    lv_obj_set_style_bg_opa(field, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(field, colors.border, 0);
    lv_obj_set_style_border_width(field, 1, 0);
    lv_obj_set_style_text_color(field, colors.text, 0);
    lv_obj_set_style_text_color(field, colors.text_secondary, LV_PART_TEXTAREA_PLACEHOLDER);
    lv_obj_set_style_text_font(field, Theme::getUIFont(Theme::UiFontRole::Body), 0);
    return field;
}

lv_obj_t* addErrorText(lv_obj_t* panel) {
    lv_obj_t* label = addText(panel, "");
    lv_obj_set_style_text_color(label, Theme::getColors().error, 0);
    lv_obj_add_flag(label, LV_OBJ_FLAG_HIDDEN);
    return label;
}

void setErrorText(lv_obj_t* error_label, const char* text) {
    if (!error_label) {
        return;
    }
    if (!text || !text[0]) {
        lv_obj_add_flag(error_label, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    lv_label_set_text(error_label, text);
    lv_obj_remove_flag(error_label, LV_OBJ_FLAG_HIDDEN);
}

lv_obj_t* addButtonRow(lv_obj_t* panel) {
    return createLine(panel);
}

lv_obj_t* addButton(lv_obj_t* row, const char* text, lv_event_cb_t on_clicked, void* user_data) {
    lv_obj_t* button = lv_button_create(row);
    // The buttons of a line share the width of the line.
    lv_obj_set_flex_grow(button, 1);
    lv_obj_set_height(button, Theme::scalePx(kButtonBaseHeight));
    lv_obj_set_style_text_font(button, Theme::getUIFont(Theme::UiFontRole::Body), 0);
    if (on_clicked) {
        lv_obj_add_event_cb(button, on_clicked, LV_EVENT_CLICKED, user_data);
    }

    lv_obj_t* label = lv_label_create(button);
    lv_label_set_text(label, text ? text : "");
    lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_width(label, lv_pct(100));
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(label, Theme::getUIFont(Theme::UiFontRole::Body), 0);
    lv_obj_center(label);
    return button;
}

void show(lv_obj_t* overlay) {
    if (!overlay) {
        return;
    }
    // The layer is above the other layers, for example the layer of a message.
    lv_obj_move_foreground(overlay);
    lv_obj_remove_flag(overlay, LV_OBJ_FLAG_HIDDEN);
}

void hide(lv_obj_t* overlay) {
    if (!overlay) {
        return;
    }
    lv_obj_add_flag(overlay, LV_OBJ_FLAG_HIDDEN);
}

}  // namespace UiDialog
