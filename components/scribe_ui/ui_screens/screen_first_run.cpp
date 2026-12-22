#include "screen_first_run.h"
#include "../../scribe_input/keymap.h"
#include "../../scribe_utils/localization.h"
#include "../theme/theme.h"
#include <esp_log.h>

static const char* TAG = "SCRIBE_SCREEN_FIRST_RUN";

// The row of the keyboard layout, before the scale. The arrows and the line of the layout start
// at `kRowTop`. The full row has the hint below them; the row without the hint is for a box
// that is too low for the full row.
constexpr int kRowHeight = 116;
constexpr int kRowHeightCompact = 88;
constexpr int kRowTop = 20;
constexpr int kArrowSize = 56;
constexpr int kRowHintTop = 84;
// The gap between the tip and the row, and the space above the tip when the box scrolls.
constexpr int kTipGap = 24;
constexpr int kTipMargin = 16;
constexpr int kBoxPad = 4;
// The fonts of the interface stop at a scale of 100 percent: LVGL builds its largest font in at
// 28 pixels. The tip, the row, and the box scale with the fonts, thus they stop there too. Above
// it, the texts are large and the box is low.
constexpr int kRowScaleMaxPercent = 100;

// Like Theme::scalePx(), with the scale of the tip, the row, and the box.
int rowPx(int base_px) {
    int percent = Theme::getUiScalePercent();
    if (percent > kRowScaleMaxPercent) {
        percent = kRowScaleMaxPercent;
    }
    return (base_px * percent + (Theme::UI_SCALE_BASE / 2)) / Theme::UI_SCALE_BASE;
}

ScreenFirstRun::ScreenFirstRun() : screen_(nullptr), keyboard_layout_(static_cast<int>(KeyboardLayout::US)) {
}

ScreenFirstRun::~ScreenFirstRun() {
    if (screen_) {
        lv_obj_delete(screen_);
    }
}

void ScreenFirstRun::init() {
    ESP_LOGI(TAG, "Initializing first run screen");

    screen_ = lv_obj_create(nullptr);
    lv_obj_set_size(screen_, LV_HOR_RES, LV_VER_RES);
    Theme::applyScreenStyle(screen_);

    createWidgets();
}

void ScreenFirstRun::createWidgets() {
    const Theme::Colors& colors = Theme::getColors();
    Strings& strings = Strings::getInstance();
    // Welcome title
    title_label_ = lv_label_create(screen_);
    lv_label_set_text(title_label_, strings.get("app.name"));
    lv_obj_align(title_label_, LV_ALIGN_TOP_MID, 0, Theme::scalePx(40));
    lv_obj_set_style_text_font(title_label_, Theme::getUIFont(Theme::UiFontRole::Display), 0);

    // Tagline
    tagline_label_ = lv_label_create(screen_);
    lv_label_set_text(tagline_label_, strings.get("boot.tagline"));
    lv_obj_align(tagline_label_, LV_ALIGN_TOP_MID, 0, Theme::scalePx(80));
    lv_obj_set_style_text_font(tagline_label_, Theme::getUIFont(Theme::UiFontRole::Small), 0);

    // The tip and, below it, the row of the keyboard layout, in a box that scrolls when the
    // display is small. show() sets the size and the position of the box.
    content_ = lv_obj_create(screen_);
    lv_obj_set_style_bg_color(content_, colors.fg, 0);
    lv_obj_set_style_bg_opa(content_, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(content_, colors.border, 0);
    lv_obj_set_style_border_width(content_, 1, 0);
    // A small padding: on a low display, each pixel of the box shows the tip or the row.
    lv_obj_set_style_pad_all(content_, rowPx(kBoxPad), 0);
    lv_obj_set_style_text_font(content_, Theme::getUIFont(Theme::UiFontRole::Body), 0);

    tip_label_ = lv_label_create(content_);
    lv_label_set_long_mode(tip_label_, LV_LABEL_LONG_MODE_WRAP);
    lv_label_set_text(tip_label_, strings.get("first_run.tip"));
    lv_obj_set_style_text_align(tip_label_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(tip_label_, LV_ALIGN_TOP_MID, 0, rowPx(kTipMargin));

    // The row has the name of the setting, an arrow on each side of the layout, and a hint. An
    // arrow gives the touch screen a target for each direction. setRowHeight() places them.
    layout_row_ = lv_obj_create(content_);
    lv_obj_clear_flag(layout_row_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(layout_row_, LV_OBJ_FLAG_SCROLL_CHAIN);
    lv_obj_set_style_pad_all(layout_row_, 0, 0);
    lv_obj_set_style_border_width(layout_row_, 0, 0);
    lv_obj_set_style_bg_opa(layout_row_, LV_OPA_TRANSP, 0);

    layout_label_ = lv_label_create(layout_row_);
    lv_label_set_text(layout_label_, strings.get("settings.keyboard_layout"));
    lv_obj_align(layout_label_, LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_set_style_text_font(layout_label_, Theme::getUIFont(Theme::UiFontRole::Small), 0);
    lv_obj_set_style_text_color(layout_label_, colors.text_secondary, 0);

    layout_prev_ = lv_button_create(layout_row_);
    lv_obj_set_size(layout_prev_, rowPx(kArrowSize), rowPx(kArrowSize));
    lv_obj_align(layout_prev_, LV_ALIGN_TOP_LEFT, 0, rowPx(kRowTop));
    lv_obj_add_event_cb(layout_prev_, &ScreenFirstRun::arrowClicked, LV_EVENT_CLICKED, this);
    lv_obj_t* prev_symbol = lv_label_create(layout_prev_);
    lv_label_set_text(prev_symbol, LV_SYMBOL_LEFT);
    lv_obj_center(prev_symbol);

    layout_next_ = lv_button_create(layout_row_);
    lv_obj_set_size(layout_next_, rowPx(kArrowSize), rowPx(kArrowSize));
    lv_obj_align(layout_next_, LV_ALIGN_TOP_RIGHT, 0, rowPx(kRowTop));
    lv_obj_add_event_cb(layout_next_, &ScreenFirstRun::arrowClicked, LV_EVENT_CLICKED, this);
    lv_obj_t* next_symbol = lv_label_create(layout_next_);
    lv_label_set_text(next_symbol, LV_SYMBOL_RIGHT);
    lv_obj_center(next_symbol);

    // The name of the layout has the center of the arrows.
    layout_value_ = lv_label_create(layout_row_);
    updateLayoutLabel();

    // The hint is below the arrows. It wraps on a narrow display.
    layout_hint_ = lv_label_create(layout_row_);
    lv_label_set_long_mode(layout_hint_, LV_LABEL_LONG_MODE_WRAP);
    lv_label_set_text(layout_hint_, strings.get("first_run.layout_hint"));
    lv_obj_set_style_text_align(layout_hint_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(layout_hint_, LV_ALIGN_TOP_MID, 0, rowPx(kRowHintTop));
    lv_obj_set_style_text_font(layout_hint_, Theme::getUIFont(Theme::UiFontRole::Small), 0);
    lv_obj_set_style_text_color(layout_hint_, colors.text_secondary, 0);

    setRowHeight(kRowHeight);

    // Dismiss instruction
    dismiss_label_ = lv_label_create(screen_);
    lv_label_set_text(dismiss_label_, strings.get("first_run.dismiss"));
    lv_obj_align(dismiss_label_, LV_ALIGN_BOTTOM_MID, 0, -Theme::scalePx(30));
    lv_obj_set_style_text_font(dismiss_label_, Theme::getUIFont(Theme::UiFontRole::Small), 0);
}

void ScreenFirstRun::setRowHeight(int base_px) {
    if (!layout_row_) {
        return;
    }
    const int width = Theme::fitWidth(460, 100);
    const int height = rowPx(base_px);
    lv_obj_set_size(layout_row_, width, height);
    // The row clips each child at its border: the hint has the width of the row. The hint is in
    // view in the full row only.
    if (layout_hint_) {
        lv_obj_set_width(layout_hint_, width);
        if (base_px >= kRowHeight) {
            lv_obj_remove_flag(layout_hint_, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(layout_hint_, LV_OBJ_FLAG_HIDDEN);
        }
    }
    if (layout_value_) {
        // The line of the layout has the center of the arrows.
        const int line = rowPx(2 * kRowTop + kArrowSize);
        lv_obj_align(layout_value_, LV_ALIGN_CENTER, 0, (line - height) / 2);
    }
}

// The row is below the tip: the tip has one line on the device, and more on a small display.
void ScreenFirstRun::placeLayoutRow() {
    if (!tip_label_ || !layout_row_) {
        return;
    }
    lv_obj_update_layout(tip_label_);
    lv_obj_align_to(layout_row_, tip_label_, LV_ALIGN_OUT_BOTTOM_MID, 0, rowPx(kTipGap));
}

bool ScreenFirstRun::isArrow(lv_obj_t* obj) const {
    // The object under the finger is the arrow or its symbol.
    for (lv_obj_t* it = obj; it != nullptr && it != layout_row_; it = lv_obj_get_parent(it)) {
        if (it == layout_prev_ || it == layout_next_) {
            return true;
        }
    }
    return false;
}

void ScreenFirstRun::arrowClicked(lv_event_t* event) {
    auto* screen = static_cast<ScreenFirstRun*>(lv_event_get_user_data(event));
    const int delta = lv_event_get_target_obj(event) == screen->layout_prev_ ? -1 : 1;
    screen->adjustLayout(delta);
}

void ScreenFirstRun::updateLayoutLabel() {
    if (!layout_value_) {
        return;
    }
    lv_label_set_text(layout_value_,
                      Strings::getInstance().get(Theme::getKeyboardLayoutLabelKey(keyboard_layout_)));
}

void ScreenFirstRun::setKeyboardLayout(int layout) {
    keyboard_layout_ = static_cast<int>(intToLayout(layout));
    updateLayoutLabel();
}

void ScreenFirstRun::adjustLayout(int delta) {
    const int next =
        (keyboard_layout_ + delta + kKeyboardLayoutCount) % kKeyboardLayoutCount;
    if (layout_change_cb_) {
        layout_change_cb_(next);
    } else {
        setKeyboardLayout(next);
    }
}

void ScreenFirstRun::show() {
    if (!screen_) {
        return;
    }
    Theme::applyScreenStyle(screen_);
    const Theme::Colors& colors = Theme::getColors();
    if (title_label_) {
        lv_obj_set_style_text_color(title_label_, colors.text, 0);
        lv_obj_set_style_text_font(title_label_, Theme::getUIFont(Theme::UiFontRole::Display), 0);
        lv_obj_align(title_label_, LV_ALIGN_TOP_MID, 0, Theme::scalePx(40));
    }
    if (tagline_label_) {
        lv_obj_set_style_text_color(tagline_label_, colors.text_secondary, 0);
        lv_obj_set_style_text_font(tagline_label_, Theme::getUIFont(Theme::UiFontRole::Small), 0);
        lv_obj_align(tagline_label_, LV_ALIGN_TOP_MID, 0, Theme::scalePx(80));
    }
    if (dismiss_label_) {
        lv_obj_set_style_text_color(dismiss_label_, colors.text_secondary, 0);
        lv_obj_set_style_text_font(dismiss_label_, Theme::getUIFont(Theme::UiFontRole::Small), 0);
        lv_obj_align(dismiss_label_, LV_ALIGN_BOTTOM_MID, 0, -Theme::scalePx(30));
    }
    if (tip_label_) {
        lv_obj_set_style_text_color(tip_label_, colors.text, 0);
        lv_obj_set_style_text_font(tip_label_, Theme::getUIFont(Theme::UiFontRole::Body), 0);
        lv_obj_set_width(tip_label_, Theme::fitWidth(LV_HOR_RES - Theme::scalePx(100), 100));
    }
    if (layout_label_) {
        lv_obj_set_style_text_color(layout_label_, colors.text_secondary, 0);
        lv_obj_set_style_text_font(layout_label_, Theme::getUIFont(Theme::UiFontRole::Small), 0);
    }
    if (layout_value_) {
        lv_obj_set_style_text_color(layout_value_, colors.text, 0);
        lv_obj_set_style_text_font(layout_value_, Theme::getUIFont(Theme::UiFontRole::Body), 0);
        updateLayoutLabel();
    }
    if (layout_hint_) {
        lv_obj_set_style_text_color(layout_hint_, colors.text_secondary, 0);
        lv_obj_set_style_text_font(layout_hint_, Theme::getUIFont(Theme::UiFontRole::Small), 0);
    }

    // The box of the tip and of the row has the space between the tagline and the line at the
    // bottom. On the device, that is more than the box needs: it has a fixed height then. On a
    // lower display (the simulator), the box has all that space, and it scrolls.
    // The position of the texts needs a current layout.
    lv_obj_update_layout(screen_);
    if (content_) {
        int top = Theme::scalePx(120);
        int bottom = LV_VER_RES - Theme::scalePx(70);
        const int box_height = rowPx(250);
        lv_area_t tagline;
        lv_area_t dismiss;
        lv_obj_get_coords(tagline_label_, &tagline);
        lv_obj_get_coords(dismiss_label_, &dismiss);
        // The space between the texts, with a gap on each side of the box. When the space is
        // too small for the box with its gaps, the gaps are smaller.
        int gap = Theme::scalePx(24);
        if (dismiss.y1 - tagline.y2 - 1 < box_height + 2 * gap) {
            gap = Theme::scalePx(8);
        }
        top = tagline.y2 + 1 + gap;
        bottom = dismiss.y1 - gap;
        int height = bottom - top + 1;
        if (height > box_height) {
            height = box_height;
        }
        if (height < 1) {
            height = 1;
        }
        lv_obj_set_size(content_, LV_HOR_RES - Theme::scalePx(60), height);
        lv_obj_align(content_, LV_ALIGN_TOP_MID, 0, top);
        lv_obj_set_style_bg_color(content_, colors.fg, 0);
        lv_obj_set_style_border_color(content_, colors.border, 0);
        lv_obj_set_style_text_font(content_, Theme::getUIFont(Theme::UiFontRole::Body), 0);

        // The tip, a gap, and the row are a group in the middle of the height of the box. When
        // the box is too low for the row with its hint, the hint goes away. When the box is too
        // low for that row too, the group starts at the top and the box scrolls.
        if (tip_label_ && layout_row_) {
            lv_obj_update_layout(tip_label_);
            // The height inside the border and the padding of the box.
            const int frame = 2 * (lv_obj_get_style_pad_top(content_, LV_PART_MAIN) +
                                   lv_obj_get_style_border_width(content_, LV_PART_MAIN));
            const int tip_height = lv_obj_get_height(tip_label_);
            const int before = frame + tip_height + rowPx(kTipGap);
            const bool full_fits = before + rowPx(kRowHeight) <= height;
            const bool compact_fits = before + rowPx(kRowHeightCompact) <= height;
            const int row = full_fits || !compact_fits ? kRowHeight : kRowHeightCompact;
            setRowHeight(row);

            const int free = height - before - rowPx(row);
            int top = free / 2;
            if (top < 0) {
                top = rowPx(kTipMargin);
            }
            lv_obj_align(tip_label_, LV_ALIGN_TOP_MID, 0, top);
        }
    }
    placeLayoutRow();
    lv_screen_load(screen_);
}

void ScreenFirstRun::hide() {
    if (dismiss_cb_) {
        dismiss_cb_();
    }
}
