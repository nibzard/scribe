#include "screen_find.h"
#include "../../scribe_utils/localization.h"
#include "../theme/theme.h"
#include <esp_log.h>

static const char* TAG = "SCRIBE_SCREEN_FIND";

ScreenFind::ScreenFind() : overlay_(nullptr) {
}

ScreenFind::~ScreenFind() {
    if (overlay_) {
        lv_obj_delete(overlay_);
    }
}

void ScreenFind::init() {
    ESP_LOGI(TAG, "Initializing find bar");
    createWidgets();
}

void ScreenFind::createWidgets() {
    // Create overlay that appears at bottom of screen
    overlay_ = lv_obj_create(lv_layer_top());
    lv_obj_set_size(overlay_, LV_HOR_RES, Theme::scalePx(80));
    lv_obj_align(overlay_, LV_ALIGN_BOTTOM_MID, 0, 0);
    const Theme::Colors& colors = Theme::getColors();
    lv_obj_set_style_bg_color(overlay_, colors.fg, 0);
    lv_obj_set_style_border_color(overlay_, colors.border, 0);
    lv_obj_set_style_border_width(overlay_, 1, 0);
    lv_obj_set_style_text_font(overlay_, Theme::getUIFont(Theme::UiFontRole::Body), 0);
    lv_obj_add_flag(overlay_, LV_OBJ_FLAG_HIDDEN);

    // Find label
    label_ = lv_label_create(overlay_);
    lv_label_set_text(label_, Strings::getInstance().get("find.label"));
    lv_obj_align(label_, LV_ALIGN_LEFT_MID, Theme::scalePx(20), 0);
    lv_obj_set_style_text_color(label_, colors.text, 0);
    lv_obj_set_style_text_font(label_, Theme::getUIFont(Theme::UiFontRole::Body), 0);

    // Search input
    search_input_ = lv_textarea_create(overlay_);
    lv_obj_set_size(search_input_, Theme::fitWidth(300, 120), Theme::scalePx(40));
    lv_obj_align(search_input_, LV_ALIGN_LEFT_MID, Theme::scalePx(70), 0);
    lv_textarea_set_placeholder_text(search_input_, Strings::getInstance().get("find.placeholder"));
    lv_textarea_set_one_line(search_input_, true);
    lv_obj_set_style_bg_color(search_input_, colors.fg, 0);
    lv_obj_set_style_bg_opa(search_input_, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(search_input_, colors.border, 0);
    lv_obj_set_style_border_width(search_input_, 1, 0);
    lv_obj_set_style_text_color(search_input_, colors.text, 0);
    lv_obj_set_style_text_color(search_input_, colors.text_secondary, LV_PART_TEXTAREA_PLACEHOLDER);
    lv_obj_set_style_text_font(search_input_, Theme::getUIFont(Theme::UiFontRole::Body), 0);

    // Match count label
    match_label_ = lv_label_create(overlay_);
    lv_label_set_text(match_label_, "");
    lv_obj_align(match_label_, LV_ALIGN_RIGHT_MID, -Theme::scalePx(100), 0);
    lv_obj_set_style_text_color(match_label_, colors.text, 0);
    lv_obj_set_style_text_font(match_label_, Theme::getUIFont(Theme::UiFontRole::Body), 0);

    // Hint label
    hint_label_ = lv_label_create(overlay_);
    Strings& strings = Strings::getInstance();
    std::string hint = std::string(strings.get("find.next")) + "  " +
                       strings.get("find.prev") + "  " +
                       strings.get("find.close");
    lv_label_set_text(hint_label_, hint.c_str());
    lv_obj_align(hint_label_, LV_ALIGN_RIGHT_MID, -Theme::scalePx(20), 0);
    lv_obj_set_style_text_font(hint_label_, Theme::getUIFont(Theme::UiFontRole::Small), 0);
    lv_obj_set_style_text_color(hint_label_, colors.text_secondary, 0);
}

void ScreenFind::show() {
    if (overlay_) {
        const Theme::Colors& colors = Theme::getColors();
        lv_obj_set_size(overlay_, LV_HOR_RES, Theme::scalePx(80));
        lv_obj_set_style_bg_color(overlay_, colors.fg, 0);
        lv_obj_set_style_border_color(overlay_, colors.border, 0);
        if (label_) {
            lv_obj_set_style_text_color(label_, colors.text, 0);
            lv_obj_set_style_text_font(label_, Theme::getUIFont(Theme::UiFontRole::Body), 0);
            lv_obj_align(label_, LV_ALIGN_LEFT_MID, Theme::scalePx(20), 0);
        }
        if (match_label_) {
            lv_obj_set_style_text_color(match_label_, colors.text, 0);
            lv_obj_set_style_text_font(match_label_, Theme::getUIFont(Theme::UiFontRole::Body), 0);
            lv_obj_align(match_label_, LV_ALIGN_RIGHT_MID, -Theme::scalePx(100), 0);
        }
        if (hint_label_) {
            lv_obj_set_style_text_color(hint_label_, colors.text_secondary, 0);
            lv_obj_set_style_text_font(hint_label_, Theme::getUIFont(Theme::UiFontRole::Small), 0);
            lv_obj_align(hint_label_, LV_ALIGN_RIGHT_MID, -Theme::scalePx(20), 0);
        }
        if (search_input_) {
            lv_obj_set_size(search_input_, Theme::fitWidth(300, 120), Theme::scalePx(40));
            lv_obj_align(search_input_, LV_ALIGN_LEFT_MID, Theme::scalePx(70), 0);
            lv_obj_set_style_text_color(search_input_, colors.text, 0);
            lv_obj_set_style_text_color(search_input_, colors.text_secondary, LV_PART_TEXTAREA_PLACEHOLDER);
            lv_obj_set_style_text_font(search_input_, Theme::getUIFont(Theme::UiFontRole::Body), 0);
        }
        lv_obj_clear_flag(overlay_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_state(search_input_, LV_STATE_FOCUSED);
    }
}

void ScreenFind::hide() {
    if (overlay_) {
        lv_obj_add_flag(overlay_, LV_OBJ_FLAG_HIDDEN);
    }
    if (close_cb_) {
        close_cb_();
    }
}

void ScreenFind::setQuery(const std::string& query) {
    if (search_input_) {
        lv_textarea_set_text(search_input_, query.c_str());
    }
}

std::string ScreenFind::getQuery() const {
    if (search_input_) {
        const char* text = lv_textarea_get_text(search_input_);
        return std::string(text ? text : "");
    }
    return "";
}

void ScreenFind::appendQueryText(const std::string& text) {
    if (!search_input_ || text.empty()) return;
    lv_textarea_add_text(search_input_, text.c_str());
}

void ScreenFind::backspaceQuery() {
    if (search_input_) {
        lv_textarea_delete_char(search_input_);
    }
}

void ScreenFind::showMatch(int current, int total) {
    if (match_label_) {
        Strings& strings = Strings::getInstance();
        std::string text = strings.format("find.match_count",
            {{"current", std::to_string(current)}, {"total", std::to_string(total)}});
        lv_label_set_text(match_label_, text.c_str());
    }
}

void ScreenFind::showNoResults() {
    if (match_label_) {
        lv_label_set_text(match_label_, Strings::getInstance().get("find.no_results"));
    }
}
