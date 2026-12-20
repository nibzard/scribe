// ABOUTME: The recovery screen: the manuscript on the card and the recovered text, side by side,
// ABOUTME: each with its word count, and the two decisions of the user.

#include "screen_recovery.h"
#include "../../scribe_utils/localization.h"
#include "../theme/theme.h"
#include <esp_log.h>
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
    lv_obj_set_size(screen_, LV_HOR_RES, LV_VER_RES);
    Theme::applyScreenStyle(screen_);

    createWidgets();
}

void ScreenRecovery::createWidgets() {
    // Warning icon
    icon_label_ = lv_label_create(screen_);
    lv_label_set_text(icon_label_, LV_SYMBOL_WARNING);
    lv_obj_align(icon_label_, LV_ALIGN_TOP_MID, 0, Theme::scalePx(20));
    lv_obj_set_style_text_font(icon_label_, Theme::getUIFont(Theme::UiFontRole::Display), 0);
    lv_obj_set_style_text_color(icon_label_, Theme::getColors().warning, 0);

    // Title
    title_label_ = lv_label_create(screen_);
    lv_label_set_text(title_label_, Strings::getInstance().get("storage.recovery_title"));
    lv_obj_align(title_label_, LV_ALIGN_TOP_MID, 0, Theme::scalePx(60));
    lv_obj_set_style_text_font(title_label_, Theme::getUIFont(Theme::UiFontRole::Title), 0);

    // Message
    message_label_ = lv_label_create(screen_);
    lv_label_set_long_mode(message_label_, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_width(message_label_, Theme::scalePx(320));
    lv_label_set_text(message_label_, Strings::getInstance().get("storage.recovery_body"));
    lv_obj_align(message_label_, LV_ALIGN_TOP_MID, 0, Theme::scalePx(90));
    lv_obj_set_style_text_align(message_label_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(message_label_, Theme::getUIFont(Theme::UiFontRole::Body), 0);

    // The two versions, one under the other. Each one has a title with the word count and
    // a preview of the first characters.
    const Theme::Colors& colors = Theme::getColors();
    saved_title_label_ = lv_label_create(screen_);
    lv_obj_set_width(saved_title_label_, Theme::scalePx(300));
    lv_label_set_long_mode(saved_title_label_, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_align(saved_title_label_, LV_ALIGN_TOP_MID, 0, Theme::scalePx(135));
    lv_obj_set_style_text_font(saved_title_label_, Theme::getUIFont(Theme::UiFontRole::Body), 0);
    lv_obj_set_style_text_color(saved_title_label_, colors.text, 0);

    saved_preview_label_ = lv_label_create(screen_);
    lv_label_set_long_mode(saved_preview_label_, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_size(saved_preview_label_, Theme::scalePx(300), Theme::scalePx(42));
    lv_obj_align(saved_preview_label_, LV_ALIGN_TOP_MID, 0, Theme::scalePx(155));
    lv_obj_set_style_text_font(saved_preview_label_, Theme::getUIFont(Theme::UiFontRole::Body), 0);
    lv_obj_set_style_text_color(saved_preview_label_, colors.text_secondary, 0);

    recovered_title_label_ = lv_label_create(screen_);
    lv_obj_set_width(recovered_title_label_, Theme::scalePx(300));
    lv_label_set_long_mode(recovered_title_label_, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_align(recovered_title_label_, LV_ALIGN_TOP_MID, 0, Theme::scalePx(205));
    lv_obj_set_style_text_font(recovered_title_label_, Theme::getUIFont(Theme::UiFontRole::Body), 0);
    lv_obj_set_style_text_color(recovered_title_label_, colors.text, 0);

    recovered_preview_label_ = lv_label_create(screen_);
    lv_label_set_long_mode(recovered_preview_label_, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_size(recovered_preview_label_, Theme::scalePx(300), Theme::scalePx(42));
    lv_obj_align(recovered_preview_label_, LV_ALIGN_TOP_MID, 0, Theme::scalePx(225));
    lv_obj_set_style_text_font(recovered_preview_label_, Theme::getUIFont(Theme::UiFontRole::Body), 0);
    lv_obj_set_style_text_color(recovered_preview_label_, colors.text_secondary, 0);

    // Buttons
    restore_btn_ = lv_button_create(screen_);
    lv_obj_set_size(restore_btn_, Theme::scalePx(140), Theme::scalePx(50));
    lv_obj_align(restore_btn_, LV_ALIGN_BOTTOM_MID, -Theme::scalePx(75), -Theme::scalePx(12));
    lv_obj_set_style_bg_color(restore_btn_, colors.selection, LV_PART_MAIN | LV_STATE_CHECKED);
    lv_obj_set_style_bg_opa(restore_btn_, LV_OPA_COVER, LV_PART_MAIN | LV_STATE_CHECKED);
    lv_obj_set_style_text_color(restore_btn_, colors.text, LV_PART_MAIN | LV_STATE_CHECKED);
    lv_obj_set_style_text_color(restore_btn_, colors.text, LV_PART_MAIN);
    lv_obj_set_style_text_font(restore_btn_, Theme::getUIFont(Theme::UiFontRole::Body), 0);

    lv_obj_t* label = lv_label_create(restore_btn_);
    lv_label_set_text(label, Strings::getInstance().get("storage.recovery_restore"));
    lv_obj_center(label);
    lv_obj_set_user_data(restore_btn_, this);
    lv_obj_add_event_cb(restore_btn_, [](lv_event_t* e) {
        lv_obj_t* target = lv_event_get_target_obj(e);
        ScreenRecovery* screen = static_cast<ScreenRecovery*>(lv_obj_get_user_data(target));
        if (!screen) {
            return;
        }
        screen->setSelectedRestore(true);
        if (screen->recovery_cb_) {
            screen->recovery_cb_(true);
        }
    }, LV_EVENT_CLICKED, nullptr);

    keep_btn_ = lv_button_create(screen_);
    lv_obj_set_size(keep_btn_, Theme::scalePx(140), Theme::scalePx(50));
    lv_obj_align(keep_btn_, LV_ALIGN_BOTTOM_MID, Theme::scalePx(75), -Theme::scalePx(12));
    lv_obj_set_style_bg_color(keep_btn_, colors.selection, LV_PART_MAIN | LV_STATE_CHECKED);
    lv_obj_set_style_bg_opa(keep_btn_, LV_OPA_COVER, LV_PART_MAIN | LV_STATE_CHECKED);
    lv_obj_set_style_text_color(keep_btn_, colors.text, LV_PART_MAIN | LV_STATE_CHECKED);
    lv_obj_set_style_text_color(keep_btn_, colors.text, LV_PART_MAIN);
    lv_obj_set_style_text_font(keep_btn_, Theme::getUIFont(Theme::UiFontRole::Body), 0);

    label = lv_label_create(keep_btn_);
    lv_label_set_text(label, Strings::getInstance().get("storage.recovery_keep"));
    lv_obj_center(label);
    lv_obj_set_user_data(keep_btn_, this);
    lv_obj_add_event_cb(keep_btn_, [](lv_event_t* e) {
        lv_obj_t* target = lv_event_get_target_obj(e);
        ScreenRecovery* screen = static_cast<ScreenRecovery*>(lv_obj_get_user_data(target));
        if (!screen) {
            return;
        }
        screen->setSelectedRestore(false);
        if (screen->recovery_cb_) {
            screen->recovery_cb_(false);
        }
    }, LV_EVENT_CLICKED, nullptr);
}

void ScreenRecovery::show(const std::string& project, const std::string& saved_text,
                          const std::string* recovered_text, bool can_restore) {
    if (screen_) {
        Theme::applyScreenStyle(screen_);
        const Theme::Colors& colors = Theme::getColors();
        lv_obj_set_style_text_font(screen_, Theme::getUIFont(Theme::UiFontRole::Body), 0);
        lv_obj_set_style_text_color(icon_label_, colors.warning, 0);
        lv_obj_set_style_text_font(icon_label_, Theme::getUIFont(Theme::UiFontRole::Display), 0);
        lv_obj_set_style_text_color(title_label_, colors.text, 0);
        lv_obj_set_style_text_font(title_label_, Theme::getUIFont(Theme::UiFontRole::Title), 0);
        lv_obj_set_style_text_color(message_label_, colors.text, 0);
        lv_obj_set_style_text_font(message_label_, Theme::getUIFont(Theme::UiFontRole::Body), 0);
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
