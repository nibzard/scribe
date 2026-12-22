#include "screen_menu.h"
#include "../../scribe_utils/localization.h"
#include "../theme/theme.h"
#include <esp_log.h>

static const char* TAG = "SCRIBE_SCREEN_MENU";

ScreenMenu::ScreenMenu() : screen_(nullptr), list_(nullptr), selected_index_(0) {
}

ScreenMenu::~ScreenMenu() {
    if (screen_) {
        lv_obj_delete(screen_);
    }
}

void ScreenMenu::init() {
    ESP_LOGI(TAG, "Initializing menu screen");

    screen_ = lv_obj_create(nullptr);
    lv_obj_set_size(screen_, LV_HOR_RES, LV_VER_RES);
    Theme::applyScreenStyle(screen_);

    createWidgets();
}

void ScreenMenu::createWidgets() {
    // Title
    title_ = lv_label_create(screen_);
    lv_label_set_text(title_, Strings::getInstance().get("menu.title"));
    lv_obj_align(title_, LV_ALIGN_TOP_MID, 0, Theme::scalePx(40));
    lv_obj_set_style_text_font(title_, Theme::getUIFont(Theme::UiFontRole::Title), 0);

    // Menu list
    list_ = lv_list_create(screen_);
    lv_obj_set_size(list_, Theme::fitWidth(300, 40), Theme::fitHeight(400, 160));
    lv_obj_center(list_);
    const Theme::Colors& colors = Theme::getColors();
    lv_obj_set_style_bg_color(list_, colors.fg, 0);
    lv_obj_set_style_bg_opa(list_, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(list_, colors.border, 0);
    lv_obj_set_style_border_width(list_, 1, 0);
}

void ScreenMenu::setItems(const MenuItem* items, size_t count) {
    if (!list_) return;

    lv_obj_clean(list_);
    buttons_.clear();
    items_.clear();
    button_data_.clear();
    items_.reserve(count);
    buttons_.reserve(count);
    button_data_.reserve(count);
    const Theme::Colors& colors = Theme::getColors();

    for (size_t i = 0; i < count; i++) {
        items_.push_back(items[i]);
        lv_obj_t* btn = lv_list_add_button(list_, LV_SYMBOL_LIST, items[i].label);
        lv_obj_set_style_bg_color(btn, colors.selection, LV_PART_MAIN | LV_STATE_CHECKED);
        lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, LV_PART_MAIN | LV_STATE_CHECKED);
        lv_obj_set_style_text_color(btn, colors.text, LV_PART_MAIN | LV_STATE_CHECKED);
        lv_obj_set_style_text_color(btn, colors.text, LV_PART_MAIN);
        buttons_.push_back(btn);

        button_data_.push_back({this, static_cast<int>(i)});
        lv_obj_add_event_cb(btn, [](lv_event_t* e) {
            lv_obj_t* target = lv_event_get_target_obj(e);
            ButtonData* data = static_cast<ButtonData*>(lv_obj_get_user_data(target));
            if (!data || !data->screen) {
                return;
            }
            data->screen->selected_index_ = data->index;
            data->screen->updateSelection();
            data->screen->selectCurrent();
        }, LV_EVENT_CLICKED, nullptr);
        lv_obj_set_user_data(btn, &button_data_.back());
    }

    selected_index_ = 0;
    updateSelection();
    sizeListToContent();
}

void ScreenMenu::show() {
    if (screen_) {
        Theme::applyScreenStyle(screen_);
        const Theme::Colors& colors = Theme::getColors();
        if (title_) {
            lv_obj_set_style_text_color(title_, colors.text, 0);
            lv_obj_set_style_text_font(title_, Theme::getUIFont(Theme::UiFontRole::Title), 0);
            lv_obj_align(title_, LV_ALIGN_TOP_MID, 0, Theme::scalePx(40));
        }
        if (list_) {
            lv_obj_set_size(list_, Theme::fitWidth(300, 40), Theme::fitHeight(400, 160));
            lv_obj_center(list_);
            lv_obj_set_style_bg_color(list_, colors.fg, 0);
            lv_obj_set_style_bg_opa(list_, LV_OPA_COVER, 0);
            lv_obj_set_style_border_color(list_, colors.border, 0);
            lv_obj_set_style_border_width(list_, 1, 0);
            lv_obj_set_style_text_font(list_, Theme::getUIFont(Theme::UiFontRole::Body), 0);
            sizeListToContent();
        }
        for (auto* btn : buttons_) {
            if (!btn) continue;
            lv_obj_set_style_bg_color(btn, colors.selection, LV_PART_MAIN | LV_STATE_CHECKED);
            lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, LV_PART_MAIN | LV_STATE_CHECKED);
            lv_obj_set_style_text_color(btn, colors.text, LV_PART_MAIN | LV_STATE_CHECKED);
            lv_obj_set_style_text_color(btn, colors.text, LV_PART_MAIN);
        }
        lv_screen_load(screen_);
        selected_index_ = 0;
        updateSelection();
    }
}

void ScreenMenu::hide() {
    if (close_callback_) {
        close_callback_();
    }
}

void ScreenMenu::moveSelection(int delta) {
    int count = lv_obj_get_child_cnt(list_);
    selected_index_ += delta;

    if (selected_index_ < 0) selected_index_ = count - 1;
    if (selected_index_ >= count) selected_index_ = 0;

    updateSelection();
}

void ScreenMenu::selectCurrent() {
    if (selected_index_ < 0 || selected_index_ >= static_cast<int>(items_.size())) {
        return;
    }
    MenuItem& item = items_[selected_index_];
    if (item.action) {
        item.action();
    }
}

const char* ScreenMenu::itemLabel(size_t index) const {
    if (index >= items_.size() || !items_[index].label) {
        return nullptr;
    }
    return items_[index].label;
}

lv_obj_t* ScreenMenu::itemButton(size_t index) const {
    if (index >= buttons_.size()) {
        return nullptr;
    }
    return buttons_[index];
}

void ScreenMenu::updateSelection() {
    for (size_t i = 0; i < buttons_.size(); ++i) {
        if (static_cast<int>(i) == selected_index_) {
            lv_obj_add_state(buttons_[i], LV_STATE_CHECKED);
        } else {
            lv_obj_clear_state(buttons_[i], LV_STATE_CHECKED);
        }
    }
    // The list scrolls when it has more rows than its height.
    if (selected_index_ >= 0 && selected_index_ < static_cast<int>(buttons_.size()) && buttons_[selected_index_]) {
        lv_obj_update_layout(list_);
        lv_obj_scroll_to_view_recursive(buttons_[selected_index_], LV_ANIM_OFF);
    }
    lv_obj_invalidate(list_);
}

void ScreenMenu::sizeListToContent() {
    if (!list_) {
        return;
    }
    lv_obj_update_layout(list_);
    int count = static_cast<int>(buttons_.size());
    if (count <= 0) {
        return;
    }

    int pad_top = lv_obj_get_style_pad_top(list_, LV_PART_MAIN);
    int pad_bottom = lv_obj_get_style_pad_bottom(list_, LV_PART_MAIN);
    int row_pad = lv_obj_get_style_pad_row(list_, LV_PART_MAIN);
    int total_height = pad_top + pad_bottom;

    for (int i = 0; i < count; ++i) {
        if (!buttons_[i]) continue;
        total_height += lv_obj_get_height(buttons_[i]);
        if (i + 1 < count) {
            total_height += row_pad;
        }
    }

    int max_height = Theme::fitHeight(400, 160);
    if (total_height > max_height) {
        total_height = max_height;
    }
    if (total_height < Theme::scalePx(120)) {
        total_height = Theme::scalePx(120);
    }

    lv_obj_set_height(list_, total_height);
    lv_obj_center(list_);
}
