#include "screen_ai.h"
#include "../key_input.h"
#include "../../scribe_utils/localization.h"
#include "../scribe_services/ai_assist.h"
#include "../theme/theme.h"
#include <esp_log.h>
#include <cstring>

static const char* TAG = "SCRIBE_SCREEN_AI";

namespace {

// Base size of the buttons of the bottom row
constexpr int kButtonBaseHeight = 50;
// Number of the buttons of the bottom row: Save, the switch, Back
constexpr int kRowButtons = 3;

}  // namespace

ScreenAI::ScreenAI() : screen_(nullptr) {
}

ScreenAI::~ScreenAI() {
    if (screen_) {
        lv_obj_delete(screen_);
    }
}

void ScreenAI::init() {
    ESP_LOGI(TAG, "Initializing AI settings screen");

    screen_ = lv_obj_create(nullptr);
    lv_obj_set_size(screen_, LV_HOR_RES, LV_VER_RES);
    Theme::applyScreenStyle(screen_);

    createWidgets();
}

void ScreenAI::createWidgets() {
    const Theme::Colors& colors = Theme::getColors();
    Strings& strings = Strings::getInstance();

    // Title
    title_label_ = lv_label_create(screen_);
    lv_label_set_text(title_label_, strings.get("ai.title"));
    lv_obj_align(title_label_, LV_ALIGN_TOP_MID, 0, Theme::scalePx(30));
    lv_obj_set_style_text_font(title_label_, Theme::getUIFont(Theme::UiFontRole::Title), 0);
    lv_obj_set_style_text_color(title_label_, colors.text, 0);

    // Description
    description_label_ = lv_label_create(screen_);
    lv_label_set_long_mode(description_label_, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_width(description_label_, Theme::fitWidth(350, 40));
    lv_label_set_text(description_label_, strings.get("ai.off_desc"));
    lv_obj_align(description_label_, LV_ALIGN_TOP_MID, 0, Theme::scalePx(70));
    lv_obj_set_style_text_align(description_label_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(description_label_, colors.text, 0);
    lv_obj_set_style_text_font(description_label_, Theme::getUIFont(Theme::UiFontRole::Body), 0);

    // API key label
    key_prompt_label_ = lv_label_create(screen_);
    lv_label_set_text(key_prompt_label_, strings.get("ai.key_prompt"));
    lv_obj_align(key_prompt_label_, LV_ALIGN_TOP_MID, 0, Theme::scalePx(160));
    lv_obj_set_style_text_font(key_prompt_label_, Theme::getUIFont(Theme::UiFontRole::Body), 0);

    // API key input
    api_key_input_ = lv_textarea_create(screen_);
    lv_obj_set_size(api_key_input_, Theme::fitWidth(350, 40), Theme::scalePx(50));
    lv_obj_align(api_key_input_, LV_ALIGN_TOP_MID, 0, Theme::scalePx(190));
    lv_textarea_set_placeholder_text(api_key_input_, strings.get("ai.key_placeholder"));
    lv_textarea_set_password_mode(api_key_input_, true);
    lv_textarea_set_one_line(api_key_input_, true);
    lv_textarea_set_max_length(api_key_input_, AIAssist::kMaxKeyLength);
    lv_obj_add_flag(api_key_input_, LV_OBJ_FLAG_CLICK_FOCUSABLE);
    lv_obj_set_style_bg_color(api_key_input_, colors.fg, 0);
    lv_obj_set_style_bg_opa(api_key_input_, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(api_key_input_, colors.border, 0);
    lv_obj_set_style_border_width(api_key_input_, 1, 0);
    lv_obj_set_style_text_color(api_key_input_, colors.text, 0);
    lv_obj_set_style_text_color(api_key_input_, colors.text_secondary, LV_PART_TEXTAREA_PLACEHOLDER);
    lv_obj_set_style_text_font(api_key_input_, Theme::getUIFont(Theme::UiFontRole::Body), 0);

    // Key hint
    hint_label_ = lv_label_create(screen_);
    lv_label_set_text(hint_label_, strings.get("ai.key_hint"));
    lv_obj_align(hint_label_, LV_ALIGN_TOP_MID, 0, Theme::scalePx(250));
    lv_obj_set_style_text_align(hint_label_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(hint_label_, colors.text_secondary, 0);
    lv_obj_set_style_text_font(hint_label_, Theme::getUIFont(Theme::UiFontRole::Small), 0);

    // Status label
    status_label_ = lv_label_create(screen_);
    lv_obj_set_width(status_label_, Theme::fitWidth(350, 40));
    lv_obj_align(status_label_, LV_ALIGN_TOP_MID, 0, Theme::scalePx(275));
    lv_obj_set_style_text_align(status_label_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(status_label_, colors.text, 0);
    lv_obj_set_style_text_font(status_label_, Theme::getUIFont(Theme::UiFontRole::Body), 0);

    // The buttons of the bottom row. The callback gets this screen in its user data.
    auto on_clicked = [](lv_event_t* e) {
        auto* self = static_cast<ScreenAI*>(lv_event_get_user_data(e));
        if (!self) {
            return;
        }
        const lv_obj_t* target = lv_event_get_target_obj(e);
        if (target == self->save_btn_) {
            self->saveAPIKey();
        } else if (target == self->toggle_btn_) {
            self->toggleEnabled();
        } else if (target == self->back_btn_) {
            self->goBack();
        }
    };
    auto make_button = [&](lv_obj_t*& button, int index, const char* text) {
        button = lv_button_create(screen_);
        lv_obj_set_size(button, Theme::rowButtonWidth(kRowButtons), Theme::scalePx(kButtonBaseHeight));
        lv_obj_align(button, LV_ALIGN_BOTTOM_MID, Theme::rowButtonOffset(index, kRowButtons), -Theme::scalePx(20));
        lv_obj_set_style_text_font(button, Theme::getUIFont(Theme::UiFontRole::Body), 0);
        lv_obj_add_event_cb(button, on_clicked, LV_EVENT_CLICKED, this);
        lv_obj_t* label = lv_label_create(button);
        lv_label_set_text(label, text);
        lv_obj_set_style_text_font(label, Theme::getUIFont(Theme::UiFontRole::Body), 0);
        lv_obj_center(label);
        return label;
    };

    // Save, the switch, Back. The switch is hidden while the device has no key.
    make_button(save_btn_, 0, strings.get("common.save"));
    toggle_label_ = make_button(toggle_btn_, 1, strings.get("ai.disable"));
    make_button(back_btn_, 2, strings.get("common.back"));
    lv_obj_add_flag(toggle_btn_, LV_OBJ_FLAG_HIDDEN);

    // The keys of the keyboard select the objects of the form. A touch can do that also.
    KeyInput::addFocusHandler(api_key_input_, this, &ScreenAI::onFocusStatic);
    KeyInput::addFocusHandler(toggle_btn_, this, &ScreenAI::onFocusStatic);
    KeyInput::addFocusHandler(save_btn_, this, &ScreenAI::onFocusStatic);
    KeyInput::addFocusHandler(back_btn_, this, &ScreenAI::onFocusStatic);
}

void ScreenAI::show() {
    if (!screen_) {
        return;
    }
    Theme::applyScreenStyle(screen_);
    const Theme::Colors& colors = Theme::getColors();
    const lv_font_t* body_font = Theme::getUIFont(Theme::UiFontRole::Body);
    lv_obj_set_style_text_font(screen_, body_font, 0);

    // The sizes follow the scale of the user interface.
    if (title_label_) {
        lv_obj_set_style_text_color(title_label_, colors.text, 0);
        lv_obj_set_style_text_font(title_label_, Theme::getUIFont(Theme::UiFontRole::Title), 0);
        lv_obj_align(title_label_, LV_ALIGN_TOP_MID, 0, Theme::scalePx(30));
    }
    if (description_label_) {
        lv_obj_set_style_text_color(description_label_, colors.text, 0);
        lv_obj_set_style_text_font(description_label_, body_font, 0);
        lv_obj_set_width(description_label_, Theme::fitWidth(350, 40));
        lv_obj_align(description_label_, LV_ALIGN_TOP_MID, 0, Theme::scalePx(70));
    }
    if (key_prompt_label_) {
        lv_obj_set_style_text_color(key_prompt_label_, colors.text, 0);
        lv_obj_set_style_text_font(key_prompt_label_, body_font, 0);
        lv_obj_align(key_prompt_label_, LV_ALIGN_TOP_MID, 0, Theme::scalePx(160));
    }
    if (hint_label_) {
        lv_obj_set_style_text_color(hint_label_, colors.text_secondary, 0);
        lv_obj_set_style_text_font(hint_label_, Theme::getUIFont(Theme::UiFontRole::Small), 0);
        lv_obj_align(hint_label_, LV_ALIGN_TOP_MID, 0, Theme::scalePx(250));
    }
    if (status_label_) {
        lv_obj_set_style_text_color(status_label_, colors.text, 0);
        lv_obj_set_style_text_font(status_label_, body_font, 0);
        lv_obj_set_width(status_label_, Theme::fitWidth(350, 40));
        lv_obj_align(status_label_, LV_ALIGN_TOP_MID, 0, Theme::scalePx(275));
    }
    if (api_key_input_) {
        lv_obj_set_size(api_key_input_, Theme::fitWidth(350, 40), Theme::scalePx(50));
        lv_obj_align(api_key_input_, LV_ALIGN_TOP_MID, 0, Theme::scalePx(190));
        lv_obj_set_style_bg_color(api_key_input_, colors.fg, 0);
        lv_obj_set_style_border_color(api_key_input_, colors.border, 0);
        lv_obj_set_style_text_color(api_key_input_, colors.text, 0);
        lv_obj_set_style_text_color(api_key_input_, colors.text_secondary, LV_PART_TEXTAREA_PLACEHOLDER);
        lv_obj_set_style_text_font(api_key_input_, body_font, 0);
    }
    lv_obj_t* row[kRowButtons] = {save_btn_, toggle_btn_, back_btn_};
    for (int i = 0; i < kRowButtons; ++i) {
        lv_obj_t* button = row[i];
        if (!button) {
            continue;
        }
        lv_obj_set_size(button, Theme::rowButtonWidth(kRowButtons), Theme::scalePx(kButtonBaseHeight));
        lv_obj_align(button, LV_ALIGN_BOTTOM_MID, Theme::rowButtonOffset(i, kRowButtons), -Theme::scalePx(20));
        lv_obj_set_style_text_font(button, body_font, 0);
    }

    // The mark of the focus has the accent color of the theme.
    KeyInput::makeFocusable(api_key_input_);
    KeyInput::makeFocusable(toggle_btn_);
    KeyInput::makeFocusable(save_btn_);
    KeyInput::makeFocusable(back_btn_);

    // The field shows the key that the device has. The switch is there only with a key: the
    // AI needs a key.
    AIAssist& ai = AIAssist::getInstance();
    const std::string key = ai.getAPIKey();
    lv_textarea_set_text(api_key_input_, key.c_str());
    lv_textarea_set_cursor_pos(api_key_input_, LV_TEXTAREA_CURSOR_LAST);
    if (key.empty()) {
        lv_obj_add_flag(toggle_btn_, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_clear_flag(toggle_btn_, LV_OBJ_FLAG_HIDDEN);
    }
    rebuildForm();
    updateToggle();
    updateStatus();

    lv_screen_load(screen_);

    // The key field has the focus: the user can type at once.
    focus_ = 0;
    KeyInput::setFormFocus(form_objects_, form_count_, focus_);
}

void ScreenAI::hide() {
    // Remove the mark of the focus, so that the cursor of the field stops to blink.
    KeyInput::setFormFocus(form_objects_, form_count_, -1);
    if (back_cb_) {
        back_cb_();
    }
}

void ScreenAI::rebuildForm() {
    form_count_ = 0;
    form_objects_[form_count_++] = api_key_input_;
    if (toggle_btn_ && !lv_obj_has_flag(toggle_btn_, LV_OBJ_FLAG_HIDDEN)) {
        form_objects_[form_count_++] = toggle_btn_;
    }
    form_objects_[form_count_++] = save_btn_;
    form_objects_[form_count_++] = back_btn_;
}

void ScreenAI::updateStatus() {
    if (!status_label_) {
        return;
    }
    // The AI is on only when the device has a key and the user did not turn it off.
    AIAssist& ai = AIAssist::getInstance();
    const bool on = ai.isEnabled() && !ai.getAPIKey().empty();
    lv_label_set_text(status_label_, Strings::getInstance().get(on ? "ai.status_enabled"
                                                                   : "ai.status_disabled"));
}

void ScreenAI::updateToggle() {
    if (toggle_label_) {
        const bool on = AIAssist::getInstance().isEnabled();
        lv_label_set_text(toggle_label_, Strings::getInstance().get(on ? "ai.disable" : "ai.enable"));
    }
}

void ScreenAI::saveAPIKey() {
    if (!api_key_input_) {
        return;
    }
    const char* key = lv_textarea_get_text(api_key_input_);
    if (!key) {
        return;
    }

    // A key of 20 to 1000 characters is accepted. Project keys are longer than 100
    // characters, thus the limit must not be small.
    const size_t len = strlen(key);
    if (len < AIAssist::kMinKeyLength || len > AIAssist::kMaxKeyLength) {
        lv_label_set_text(status_label_, Strings::getInstance().get("ai.key_invalid"));
        return;
    }

    // The function stores the key and turns the AI on.
    const esp_err_t ret = AIAssist::getInstance().setAPIKey(std::string(key));
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "The device cannot store the API key: %s", esp_err_to_name(ret));
        lv_label_set_text(status_label_, Strings::getInstance().get("ai.error_storage"));
        return;
    }

    // The switch is on the screen now.
    lv_obj_clear_flag(toggle_btn_, LV_OBJ_FLAG_HIDDEN);
    rebuildForm();
    updateToggle();
    updateStatus();
    lv_label_set_text(status_label_, Strings::getInstance().get("ai.key_saved"));
    if (state_cb_) {
        state_cb_();
    }
}

void ScreenAI::toggleEnabled() {
    AIAssist& ai = AIAssist::getInstance();
    const esp_err_t ret = ai.setEnabled(!ai.isEnabled());
    updateToggle();
    updateStatus();
    if (ret != ESP_OK) {
        // The state changes now, but the device cannot store it.
        lv_label_set_text(status_label_, Strings::getInstance().get("ai.state_not_stored"));
    }
    if (state_cb_) {
        state_cb_();
    }
}

void ScreenAI::goBack() {
    if (back_cb_) {
        back_cb_();
    }
}

bool ScreenAI::handleKeyEvent(const KeyEvent& event) {
    if (!event.pressed) {
        return false;
    }
    switch (KeyInput::handleFormKey(event, form_objects_, form_count_, focus_)) {
        case KeyInput::FormResult::Cancel:
            goBack();
            return true;
        case KeyInput::FormResult::Activate: {
            lv_obj_t* current = form_objects_[focus_];
            if (current == save_btn_) {
                saveAPIKey();
            } else if (current == toggle_btn_) {
                toggleEnabled();
            } else if (current == back_btn_) {
                goBack();
            }
            return true;
        }
        case KeyInput::FormResult::Edited:
        case KeyInput::FormResult::Moved:
        case KeyInput::FormResult::Ignored:
            break;
    }
    return true;
}

void ScreenAI::setFocus(int index) {
    if (index < 0 || static_cast<size_t>(index) >= form_count_) {
        return;
    }
    focus_ = index;
    KeyInput::setFormFocus(form_objects_, form_count_, focus_);
}

int ScreenAI::indexOf(lv_obj_t* obj) const {
    for (size_t i = 0; i < form_count_; ++i) {
        if (form_objects_[i] == obj) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

void ScreenAI::onFocus(lv_obj_t* obj) {
    const int index = indexOf(obj);
    if (index >= 0) {
        setFocus(index);
    }
}

void ScreenAI::onFocusStatic(void* form, lv_obj_t* obj) {
    static_cast<ScreenAI*>(form)->onFocus(obj);
}
