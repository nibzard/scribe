// ABOUTME: The recovery screen: the manuscript on the card and the recovered text, side by side,
// ABOUTME: each with its word count, and the two decisions of the user.

#include "screen_recovery.h"
#include "../../scribe_utils/localization.h"
#include "../theme/theme.h"
#include <esp_log.h>
#include <algorithm>
#include <cstdio>
#include <cstring>

static const char* TAG = "SCRIBE_SCREEN_RECOVERY";

namespace {

// The words of a text: the runs of bytes that are not spaces
size_t countWords(const std::string& text) {
    size_t words = 0;
    bool in_word = false;
    for (const char c : text) {
        if (c == ' ' || c == '\n' || c == '\t' || c == '\r') {
            in_word = false;
        } else if (!in_word) {
            in_word = true;
            words++;
        }
    }
    return words;
}

// The first characters of a text, cut at the start of a character
std::string previewOf(const std::string& text, size_t chars) {
    if (text.size() <= chars) {
        return text;
    }
    size_t end = chars;
    while (end > 0 && (static_cast<unsigned char>(text[end]) & 0xC0) == 0x80) {
        end--;
    }
    return text.substr(0, end) + "\xE2\x80\xA6";  // ...
}

}  // namespace

ScreenRecovery::ScreenRecovery() : screen_(nullptr) {
}

ScreenRecovery::~ScreenRecovery() {
    if (screen_) {
        lv_obj_delete(screen_);
    }
}

void ScreenRecovery::init() {
    ESP_LOGI(TAG, "Initializing recovery screen");

    screen_ = lv_obj_create(nullptr);
    lv_obj_set_size(screen_, lv_display_get_horizontal_resolution(nullptr),
                    lv_display_get_vertical_resolution(nullptr));
    lv_obj_set_flex_flow(screen_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(screen_, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_clear_flag(screen_, LV_OBJ_FLAG_SCROLLABLE);
    Theme::applyScreenStyle(screen_);

    createWidgets();
    updateLayout();
}

void ScreenRecovery::createWidgets() {
    const Theme::Colors& colors = Theme::getColors();

    // Header row: warning icon + title side by side to preserve vertical room on small screens.
    header_row_ = lv_obj_create(screen_);
    lv_obj_remove_style_all(header_row_);
    lv_obj_set_size(header_row_, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(header_row_, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(header_row_, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_clear_flag(header_row_, LV_OBJ_FLAG_SCROLLABLE);

    icon_label_ = lv_label_create(header_row_);
    lv_label_set_text(icon_label_, LV_SYMBOL_WARNING);

    title_label_ = lv_label_create(header_row_);
    lv_label_set_text(title_label_, Strings::getInstance().get("storage.recovery_title"));
    lv_label_set_long_mode(title_label_, LV_LABEL_LONG_MODE_DOTS);

    // Explanatory message
    message_label_ = lv_label_create(screen_);
    lv_label_set_long_mode(message_label_, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_width(message_label_, LV_PCT(100));
    lv_label_set_text(message_label_, Strings::getInstance().get("storage.recovery_body"));
    lv_obj_set_style_text_align(message_label_, LV_TEXT_ALIGN_CENTER, 0);

    // Versions container: side-by-side in landscape, stacked in portrait or narrow viewports.
    versions_box_ = lv_obj_create(screen_);
    lv_obj_remove_style_all(versions_box_);
    lv_obj_set_width(versions_box_, LV_PCT(100));
    lv_obj_set_flex_grow(versions_box_, 1);
    lv_obj_set_style_min_height(versions_box_, 0, 0);
    lv_obj_clear_flag(versions_box_, LV_OBJ_FLAG_SCROLLABLE);

    auto makeVersionCard = [&](lv_obj_t*& card, lv_obj_t*& title, lv_obj_t*& preview) {
        card = lv_obj_create(versions_box_);
        lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(card, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
        lv_obj_set_flex_grow(card, 1);
        lv_obj_set_style_min_height(card, 0, 0);
        lv_obj_set_style_min_width(card, 0, 0);
        lv_obj_set_style_border_width(card, 1, 0);
        lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);

        title = lv_label_create(card);
        lv_obj_set_width(title, LV_PCT(100));
        lv_label_set_long_mode(title, LV_LABEL_LONG_MODE_DOTS);

        preview = lv_label_create(card);
        lv_obj_set_width(preview, LV_PCT(100));
        lv_obj_set_flex_grow(preview, 1);
        lv_obj_set_style_min_height(preview, 0, 0);
        lv_label_set_long_mode(preview, LV_LABEL_LONG_MODE_DOTS);
    };

    makeVersionCard(saved_box_, saved_title_label_, saved_preview_label_);
    makeVersionCard(recovered_box_, recovered_title_label_, recovered_preview_label_);

    // Action buttons row
    buttons_row_ = lv_obj_create(screen_);
    lv_obj_remove_style_all(buttons_row_);
    lv_obj_set_size(buttons_row_, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(buttons_row_, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(buttons_row_, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_clear_flag(buttons_row_, LV_OBJ_FLAG_SCROLLABLE);

    auto makeButton = [&](lv_obj_t*& btn, const char* key, bool restore) {
        btn = lv_button_create(buttons_row_);
        lv_obj_set_flex_grow(btn, 1);
        lv_obj_set_style_bg_color(btn, colors.selection, LV_PART_MAIN | LV_STATE_CHECKED);
        lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, LV_PART_MAIN | LV_STATE_CHECKED);
        lv_obj_set_style_text_color(btn, colors.text, LV_PART_MAIN | LV_STATE_CHECKED);
        lv_obj_set_style_text_color(btn, colors.text, LV_PART_MAIN);

        lv_obj_t* label = lv_label_create(btn);
        lv_label_set_text(label, Strings::getInstance().get(key));
        lv_obj_center(label);
        lv_obj_set_user_data(btn, this);
        lv_obj_add_event_cb(btn, restore ? [](lv_event_t* e) {
            auto* screen = static_cast<ScreenRecovery*>(lv_obj_get_user_data(lv_event_get_target_obj(e)));
            if (!screen) return;
            screen->setSelectedRestore(true);
            if (screen->recovery_cb_) screen->recovery_cb_(true);
        } : [](lv_event_t* e) {
            auto* screen = static_cast<ScreenRecovery*>(lv_obj_get_user_data(lv_event_get_target_obj(e)));
            if (!screen) return;
            screen->setSelectedRestore(false);
            if (screen->recovery_cb_) screen->recovery_cb_(false);
        }, LV_EVENT_CLICKED, nullptr);
    };

    makeButton(restore_btn_, "storage.recovery_restore", true);
    makeButton(keep_btn_, "storage.recovery_keep", false);
}

void ScreenRecovery::updateLayout() {
    if (!screen_) return;
    const int32_t w = lv_display_get_horizontal_resolution(nullptr);
    const int32_t h = lv_display_get_vertical_resolution(nullptr);
    const bool compact = (h <= 320 || w <= 400);
    const bool side_by_side = (w >= h && w >= 480);

    lv_obj_set_size(screen_, w, h);
    const int32_t pad = compact ? 6 : std::min<int32_t>(Theme::scalePx(16), w / 24);
    const int32_t gap = compact ? 4 : std::min<int32_t>(Theme::scalePx(10), h / 40);
    lv_obj_set_style_pad_all(screen_, pad, 0);
    lv_obj_set_style_pad_row(screen_, gap, 0);

    if (header_row_) {
        lv_obj_set_style_pad_column(header_row_, compact ? 6 : Theme::scalePx(8), 0);
    }

    if (versions_box_) {
        lv_obj_set_flex_flow(versions_box_, side_by_side ? LV_FLEX_FLOW_ROW : LV_FLEX_FLOW_COLUMN);
        lv_obj_set_style_pad_column(versions_box_, gap, 0);
        lv_obj_set_style_pad_row(versions_box_, gap, 0);
    }

    const int32_t card_pad = compact ? 4 : std::min<int32_t>(Theme::scalePx(10), h / 48);
    for (lv_obj_t* card : {saved_box_, recovered_box_}) {
        if (!card) continue;
        lv_obj_set_width(card, side_by_side ? LV_SIZE_CONTENT : LV_PCT(100));
        lv_obj_set_height(card, side_by_side ? LV_PCT(100) : LV_SIZE_CONTENT);
        lv_obj_set_style_pad_all(card, card_pad, 0);
        lv_obj_set_style_pad_row(card, compact ? 2 : Theme::scalePx(4), 0);
    }

    if (buttons_row_) {
        lv_obj_set_style_pad_column(buttons_row_, gap, 0);
    }
    const int32_t btn_h = std::max<int32_t>(compact ? 32 : 40,
                                            std::min<int32_t>(Theme::scalePx(48), h / 6));
    const int32_t btn_max_w = std::min<int32_t>(Theme::scalePx(220), (w - 2 * pad - gap) / 2);
    for (lv_obj_t* btn : {restore_btn_, keep_btn_}) {
        if (!btn) continue;
        lv_obj_set_height(btn, btn_h);
        lv_obj_set_style_max_width(btn, btn_max_w > 0 ? btn_max_w : LV_COORD_MAX, 0);
    }
}

void ScreenRecovery::show(const std::string& project, const std::string& saved_text,
                          const std::string* recovered_text, bool can_restore) {
    if (screen_) {
        updateLayout();
        Theme::applyScreenStyle(screen_);
        const Theme::Colors& colors = Theme::getColors();
        const int32_t h = lv_display_get_vertical_resolution(nullptr);
        const lv_font_t* icon_font = h <= 320 ? Theme::getUIFont(Theme::UiFontRole::Title)
                                              : Theme::getUIFont(Theme::UiFontRole::Display);
        lv_obj_set_style_text_font(screen_, Theme::getUIFont(Theme::UiFontRole::Body), 0);
        lv_obj_set_style_text_color(icon_label_, colors.warning, 0);
        lv_obj_set_style_text_font(icon_label_, icon_font, 0);
        lv_obj_set_style_text_color(title_label_, colors.text, 0);
        lv_obj_set_style_text_font(title_label_, Theme::getUIFont(Theme::UiFontRole::Title), 0);
        lv_obj_set_style_text_color(message_label_, colors.text, 0);
        lv_obj_set_style_text_font(message_label_, Theme::getUIFont(Theme::UiFontRole::Body), 0);
        for (lv_obj_t* card : {saved_box_, recovered_box_}) {
            if (!card) continue;
            lv_obj_set_style_bg_color(card, colors.fg, 0);
            lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
            lv_obj_set_style_border_color(card, colors.border, 0);
        }
        lv_obj_set_style_text_color(saved_title_label_, colors.text, 0);
        lv_obj_set_style_text_font(saved_title_label_, Theme::getUIFont(Theme::UiFontRole::Body), 0);
        lv_obj_set_style_text_color(saved_preview_label_, colors.text_secondary, 0);
        lv_obj_set_style_text_font(saved_preview_label_, Theme::getUIFont(Theme::UiFontRole::Body), 0);
        lv_obj_set_style_text_color(recovered_title_label_, colors.text, 0);
        lv_obj_set_style_text_font(recovered_title_label_, Theme::getUIFont(Theme::UiFontRole::Body), 0);
        lv_obj_set_style_text_color(recovered_preview_label_, colors.text_secondary, 0);
        lv_obj_set_style_text_font(recovered_preview_label_, Theme::getUIFont(Theme::UiFontRole::Body), 0);
        lv_obj_set_style_bg_color(restore_btn_, colors.selection, LV_PART_MAIN | LV_STATE_CHECKED);
        lv_obj_set_style_text_color(restore_btn_, colors.text, LV_PART_MAIN | LV_STATE_CHECKED);
        lv_obj_set_style_text_color(restore_btn_, colors.text, LV_PART_MAIN);
        lv_obj_set_style_text_font(restore_btn_, Theme::getUIFont(Theme::UiFontRole::Body), 0);
        lv_obj_set_style_bg_color(keep_btn_, colors.selection, LV_PART_MAIN | LV_STATE_CHECKED);
        lv_obj_set_style_text_color(keep_btn_, colors.text, LV_PART_MAIN | LV_STATE_CHECKED);
        lv_obj_set_style_text_color(keep_btn_, colors.text, LV_PART_MAIN);
        lv_obj_set_style_text_font(keep_btn_, Theme::getUIFont(Theme::UiFontRole::Body), 0);
        lv_screen_load(screen_);
    }

    const Strings& strings = Strings::getInstance();
    lv_label_set_text(title_label_, project.empty() ? strings.get("storage.recovery_title") : project.c_str());
    lv_label_set_text(message_label_, strings.get("storage.recovery_body"));
    if (recovered_text && can_restore) lv_obj_clear_state(restore_btn_, LV_STATE_DISABLED);
    else lv_obj_add_state(restore_btn_, LV_STATE_DISABLED);
    char title[96];
    snprintf(title, sizeof(title), strings.get("storage.recovery_saved_version"),
             static_cast<unsigned>(countWords(saved_text)));
    if (saved_title_label_) {
        lv_label_set_text(saved_title_label_, title);
    }
    if (saved_preview_label_) {
        lv_label_set_text(saved_preview_label_,
                          saved_text.empty() ? strings.get("storage.recovery_empty")
                                             : previewOf(saved_text, 160).c_str());
    }
    snprintf(title, sizeof(title), strings.get("storage.recovery_recovered_version"),
             static_cast<unsigned>(recovered_text ? countWords(*recovered_text) : 0));
    if (recovered_title_label_) {
        lv_label_set_text(recovered_title_label_, recovered_text ? title : strings.get("storage.read_error"));
    }
    if (recovered_preview_label_) {
        lv_label_set_text(recovered_preview_label_,
                          !recovered_text ? "" : recovered_text->empty() ? strings.get("storage.recovery_empty")
                                                 : previewOf(*recovered_text, 160).c_str());
    }

}

void ScreenRecovery::setSelectedRestore(bool restore) {
    if (restore_btn_) {
        if (restore) {
            lv_obj_add_state(restore_btn_, LV_STATE_CHECKED);
        } else {
            lv_obj_clear_state(restore_btn_, LV_STATE_CHECKED);
        }
    }
    if (keep_btn_) {
        if (!restore) {
            lv_obj_add_state(keep_btn_, LV_STATE_CHECKED);
        } else {
            lv_obj_clear_state(keep_btn_, LV_STATE_CHECKED);
        }
    }
}

void ScreenRecovery::hide() {
    // Screen will be hidden when another is loaded
}
