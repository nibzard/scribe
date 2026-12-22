#include "screen_editor.h"
#include "../../scribe_utils/localization.h"
#include "../theme/theme.h"
#include <esp_log.h>

static const char* TAG = "SCRIBE_SCREEN_EDITOR";

namespace {
void getDisplaySize(int& width, int& height) {
#if LVGL_VERSION_MAJOR >= 9
    lv_display_t* display = lv_display_get_default();
    if (display) {
        width = lv_display_get_horizontal_resolution(display);
        height = lv_display_get_vertical_resolution(display);
        return;
    }
#else
    lv_disp_t* display = lv_disp_get_default();
    if (display) {
        width = lv_disp_get_hor_res(display);
        height = lv_disp_get_ver_res(display);
        return;
    }
#endif
    width = LV_HOR_RES;
    height = LV_VER_RES;
}
}  // namespace

ScreenEditor::ScreenEditor() : screen_(nullptr), text_view_(nullptr), hud_panel_(nullptr) {
    text_margin_px_ = Theme::scalePx(20);
}

ScreenEditor::~ScreenEditor() {
    if (editor_) {
        editor_->setRowNavigator(nullptr);
    }
    if (text_view_) {
        delete text_view_;
        text_view_ = nullptr;
    }
    if (screen_) {
        lv_obj_delete(screen_);
    }
}

void ScreenEditor::init() {
    ESP_LOGI(TAG, "Initializing editor screen");

    // Create new screen
    screen_ = lv_obj_create(nullptr);
    int width = LV_HOR_RES;
    int height = LV_VER_RES;
    getDisplaySize(width, height);
    lv_obj_set_size(screen_, width, height);
    Theme::applyScreenStyle(screen_);

    createWidgets();
}

void ScreenEditor::createWidgets() {
    // Main text view
    text_view_ = new TextView(screen_);
    if (text_view_) {
        int width = LV_HOR_RES;
        int height = LV_VER_RES;
        getDisplaySize(width, height);
        lv_obj_set_size(text_view_->obj(), width, height);
        lv_obj_align(text_view_->obj(), LV_ALIGN_TOP_LEFT, 0, 0);
        updateTextViewLayout();
        // The editor can be set before init() or after it.
        if (editor_) {
            editor_->setRowNavigator(text_view_);
        }
    }

    // The warning belongs to the editor, independent of the optional HUD.
    warning_ = lv_obj_create(screen_);
    lv_obj_set_size(warning_, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    const int32_t max_warning_w = lv_display_get_horizontal_resolution(nullptr) - Theme::scalePx(16);
    if (max_warning_w > 0) {
        lv_obj_set_style_max_width(warning_, max_warning_w, 0);
    }
    lv_obj_set_flex_flow(warning_, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_flex_align(warning_, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_all(warning_, Theme::scalePx(6), 0);
    lv_obj_add_flag(warning_, LV_OBJ_FLAG_HIDDEN);
    warning_text_ = lv_label_create(warning_);
    for (const char* key : {"hud.retry", "hud.details"}) {
        auto* button = lv_button_create(warning_);
        lv_obj_set_style_pad_all(button, Theme::scalePx(10), 0);
        auto* label = lv_label_create(button);
        lv_label_set_text(label, Strings::getInstance().get(key));
        lv_obj_add_event_cb(button, [](lv_event_t* e) {
            auto* self = static_cast<ScreenEditor*>(lv_event_get_user_data(e));
            const bool retry = lv_event_get_target_obj(e) == lv_obj_get_child(self->warning_, 1);
            if (self->warning_action) self->warning_action(retry);
        }, LV_EVENT_CLICKED, this);
    }

    // HUD panel (hidden by default)
    hud_panel_ = lv_obj_create(screen_);
    lv_obj_set_size(hud_panel_, Theme::scalePx(240), Theme::scalePx(180));
    lv_obj_align(hud_panel_, LV_ALIGN_TOP_RIGHT, -Theme::scalePx(10), Theme::scalePx(10));
    lv_obj_add_flag(hud_panel_, LV_OBJ_FLAG_HIDDEN);
    applyTheme();

    // HUD labels (left) and values (right)
    int y = Theme::scalePx(10);
    int line_gap = Theme::scalePx(20);
    int section_gap = Theme::scalePx(22);
    hud_project_label_ = lv_label_create(hud_panel_);
    lv_label_set_text(hud_project_label_, Strings::getInstance().get("hud.project"));
    lv_obj_align(hud_project_label_, LV_ALIGN_TOP_LEFT, Theme::scalePx(10), y);

    hud_project_value_ = lv_label_create(hud_panel_);
    lv_label_set_text(hud_project_value_, "");
    lv_obj_align(hud_project_value_, LV_ALIGN_TOP_RIGHT, -Theme::scalePx(10), y);

    y += line_gap;
    hud_today_label_ = lv_label_create(hud_panel_);
    lv_label_set_text(hud_today_label_, Strings::getInstance().get("hud.words_today"));
    lv_obj_align(hud_today_label_, LV_ALIGN_TOP_LEFT, Theme::scalePx(10), y);

    hud_today_value_ = lv_label_create(hud_panel_);
    lv_label_set_text(hud_today_value_, "0");
    lv_obj_align(hud_today_value_, LV_ALIGN_TOP_RIGHT, -Theme::scalePx(10), y);

    y += line_gap;
    hud_total_label_ = lv_label_create(hud_panel_);
    lv_label_set_text(hud_total_label_, Strings::getInstance().get("hud.words_total"));
    lv_obj_align(hud_total_label_, LV_ALIGN_TOP_LEFT, Theme::scalePx(10), y);

    hud_total_value_ = lv_label_create(hud_panel_);
    lv_label_set_text(hud_total_value_, "0");
    lv_obj_align(hud_total_value_, LV_ALIGN_TOP_RIGHT, -Theme::scalePx(10), y);

    y += line_gap;
    hud_battery_label_ = lv_label_create(hud_panel_);
    lv_label_set_text(hud_battery_label_, Strings::getInstance().get("hud.battery"));
    lv_obj_align(hud_battery_label_, LV_ALIGN_TOP_LEFT, Theme::scalePx(10), y);

    hud_battery_value_ = lv_label_create(hud_panel_);
    lv_label_set_text(hud_battery_value_, "0%");
    lv_obj_align(hud_battery_value_, LV_ALIGN_TOP_RIGHT, -Theme::scalePx(10), y);

    y += section_gap;
    hud_save_label_ = lv_label_create(hud_panel_);
    lv_label_set_text(hud_save_label_, Strings::getInstance().get("hud.saved"));
    lv_obj_align(hud_save_label_, LV_ALIGN_TOP_LEFT, Theme::scalePx(10), y);

    y += line_gap;
    hud_backup_label_ = lv_label_create(hud_panel_);
    lv_label_set_text(hud_backup_label_, Strings::getInstance().get("hud.backup_off"));
    lv_obj_align(hud_backup_label_, LV_ALIGN_TOP_LEFT, Theme::scalePx(10), y);

    y += line_gap;
    hud_ai_label_ = lv_label_create(hud_panel_);
    lv_label_set_text(hud_ai_label_, Strings::getInstance().get("hud.ai_off"));
    lv_obj_align(hud_ai_label_, LV_ALIGN_TOP_LEFT, Theme::scalePx(10), y);
}

void ScreenEditor::show() {
    if (screen_) {
        applyTheme();
        lv_screen_load(screen_);
    }
}

void ScreenEditor::hide() {
    // Screen is hidden when another screen is loaded
}

void ScreenEditor::loadContent(const std::string& content) {
    if (text_view_) {
        text_view_->setText(content);
    }
}

std::string ScreenEditor::getContent() const {
    if (text_view_) {
        return text_view_->getText();
    }
    return "";
}

void ScreenEditor::setEditorCore(EditorCore* editor) {
    if (editor_ == editor) {
        return;
    }
    if (editor_) {
        editor_->setRowNavigator(nullptr);
    }
    editor_ = editor;
    if (editor_ && text_view_) {
        // Up, Down, PageUp, and PageDown move by the rows of the view.
        editor_->setRowNavigator(text_view_);
    }
    revision_valid_ = false;
}

void ScreenEditor::update() {
    if (!editor_ || !text_view_) {
        return;
    }

    // The text changes only with a new revision. The view gets the new text without a copy of
    // the piece list, and it wraps only the paragraphs that changed.
    const uint64_t revision = editor_->getRevision();
    if (!revision_valid_ || revision != last_revision_) {
        text_view_->setText(editor_->textRef(),
                            revision_valid_ ? editor_->changeSince(last_revision_) : nullptr);
        last_revision_ = revision;
        revision_valid_ = true;
    }

    text_view_->setCursor(editor_->getCursor().pos);
    if (editor_->hasSelection()) {
        const Selection& sel = editor_->getSelection();
        text_view_->setSelection(sel.min(), sel.max());
    } else {
        text_view_->clearSelection();
    }
    if (hud_visible_) {
        updateHUD();
    }
}

void ScreenEditor::showHUD(bool show) {
    if (hud_panel_) {
        if (show) {
            lv_obj_clear_flag(hud_panel_, LV_OBJ_FLAG_HIDDEN);
            updateHUD();
        } else {
            lv_obj_add_flag(hud_panel_, LV_OBJ_FLAG_HIDDEN);
        }
        hud_visible_ = show;
    }
}

void ScreenEditor::setHUDProjectName(const std::string& name) {
    if (hud_project_value_) {
        lv_label_set_text(hud_project_value_, name.c_str());
    }
}

void ScreenEditor::setHUDWordCounts(size_t today, size_t total) {
    if (hud_today_value_) {
        lv_label_set_text_fmt(hud_today_value_, "%zu", today);
    }
    if (hud_total_value_) {
        lv_label_set_text_fmt(hud_total_value_, "%zu", total);
    }
}

void ScreenEditor::setHUDBattery(int percentage, bool charging) {
    if (hud_battery_value_) {
        lv_label_set_text_fmt(hud_battery_value_, "%d%%%s", percentage, charging ? "+" : "");
    }
}

void ScreenEditor::setSaveWarning(const char* message) {
    if (!message) {
        if (!warning_message_.empty()) {
            lv_obj_add_flag(warning_, LV_OBJ_FLAG_HIDDEN);
            warning_message_.clear();
        }
        return;
    }
    const bool top = text_view_ && text_view_->cursorInLowerHalf();
    if (warning_message_ == message && warning_top_ == top) return;
    warning_message_ = message;
    warning_top_ = top;
    lv_label_set_text(warning_text_, message);
    lv_obj_align(warning_, top ? LV_ALIGN_TOP_LEFT : LV_ALIGN_BOTTOM_LEFT,
                 Theme::scalePx(8), top ? Theme::scalePx(8) : -Theme::scalePx(8));
    lv_obj_move_foreground(warning_);
    lv_obj_clear_flag(warning_, LV_OBJ_FLAG_HIDDEN);
}

void ScreenEditor::setHUDSaveState(const std::string& status, bool warning) {
    hud_save_warning_ = warning;
    if (hud_save_label_) {
        lv_label_set_text(hud_save_label_, status.c_str());
        if (warning) {
            lv_obj_set_style_text_color(hud_save_label_, Theme::getColors().warning, 0);
        } else {
            // The color of the theme of the screen, also after a change of the theme
            lv_obj_remove_local_style_prop(hud_save_label_, LV_STYLE_TEXT_COLOR, 0);
        }
    }
}

void ScreenEditor::setHUDBackupState(const std::string& status) {
    if (hud_backup_label_) {
        lv_label_set_text(hud_backup_label_, status.c_str());
    }
}

void ScreenEditor::setHUDAIState(const std::string& status) {
    if (hud_ai_label_) {
        lv_label_set_text(hud_ai_label_, status.c_str());
    }
}

void ScreenEditor::updateHUD() {
    const Theme::Colors& colors = Theme::getColors();
    if (hud_panel_) {
        lv_obj_set_style_bg_color(hud_panel_, colors.fg, 0);
        lv_obj_set_style_bg_opa(hud_panel_, LV_OPA_COVER, 0);
        lv_obj_set_style_border_color(hud_panel_, colors.border, 0);
        lv_obj_set_style_border_width(hud_panel_, 1, 0);
    }
    if (hud_project_label_) lv_obj_set_style_text_color(hud_project_label_, colors.text_secondary, 0);
    if (hud_project_value_) lv_obj_set_style_text_color(hud_project_value_, colors.text, 0);
    if (hud_today_label_) lv_obj_set_style_text_color(hud_today_label_, colors.text_secondary, 0);
    if (hud_today_value_) lv_obj_set_style_text_color(hud_today_value_, colors.text, 0);
    if (hud_total_label_) lv_obj_set_style_text_color(hud_total_label_, colors.text_secondary, 0);
    if (hud_total_value_) lv_obj_set_style_text_color(hud_total_value_, colors.text, 0);
    if (hud_battery_label_) lv_obj_set_style_text_color(hud_battery_label_, colors.text_secondary, 0);
    if (hud_battery_value_) lv_obj_set_style_text_color(hud_battery_value_, colors.text, 0);
    if (hud_save_label_) {
        lv_obj_set_style_text_color(hud_save_label_,
                                    hud_save_warning_ ? colors.warning : colors.text, 0);
    }
    if (hud_backup_label_) lv_obj_set_style_text_color(hud_backup_label_, colors.text, 0);
    if (hud_ai_label_) lv_obj_set_style_text_color(hud_ai_label_, colors.text, 0);
}

void ScreenEditor::setEditorFont(const lv_font_t* font) {
    if (text_view_ && font) {
        text_view_->setFont(font);
    }
}

void ScreenEditor::setEditorMargin(int margin_px) {
    if (margin_px < 0) {
        margin_px = 0;
    }
    text_margin_px_ = margin_px;
    updateTextViewLayout();
}

void ScreenEditor::setTypewriterMode(bool enabled) {
    if (text_view_) {
        text_view_->setTypewriterMode(enabled);
    }
}

void ScreenEditor::handleDisplayResize() {
    if (!screen_) {
        return;
    }
    applyTheme();
}

void ScreenEditor::applyTheme() {
    int width = LV_HOR_RES;
    int height = LV_VER_RES;
    getDisplaySize(width, height);
    if (screen_) {
        lv_obj_set_size(screen_, width, height);
    }
    if (text_view_) {
        lv_obj_set_size(text_view_->obj(), width, height);
        lv_obj_align(text_view_->obj(), LV_ALIGN_TOP_LEFT, 0, 0);
    }
    Theme::applyScreenStyle(screen_);
    if (text_view_) {
        text_view_->applyTheme();
        updateTextViewLayout();
    }
    if (warning_) {
        lv_obj_set_style_bg_color(warning_, Theme::getColors().fg, 0);
        lv_obj_set_style_border_color(warning_, Theme::getColors().warning, 0);
        lv_obj_set_style_text_color(warning_text_, Theme::getColors().text, 0);
        lv_obj_set_style_text_font(warning_, Theme::getUIFont(Theme::UiFontRole::Small), 0);
    }
    if (hud_panel_) {
        const Theme::Colors& colors = Theme::getColors();
        lv_obj_set_size(hud_panel_, Theme::scalePx(240), Theme::scalePx(180));
        lv_obj_align(hud_panel_, LV_ALIGN_TOP_RIGHT, -Theme::scalePx(10), Theme::scalePx(10));
        lv_obj_set_style_bg_color(hud_panel_, colors.fg, 0);
        lv_obj_set_style_bg_opa(hud_panel_, LV_OPA_COVER, 0);
        lv_obj_set_style_border_color(hud_panel_, colors.border, 0);
        lv_obj_set_style_border_width(hud_panel_, 1, 0);
        lv_obj_set_style_text_font(hud_panel_, Theme::getUIFont(Theme::UiFontRole::Body), 0);

        int y = Theme::scalePx(10);
        int line_gap = Theme::scalePx(20);
        int section_gap = Theme::scalePx(22);
        int x_left = Theme::scalePx(10);
        int x_right = -Theme::scalePx(10);
        if (hud_project_label_) lv_obj_align(hud_project_label_, LV_ALIGN_TOP_LEFT, x_left, y);
        if (hud_project_value_) lv_obj_align(hud_project_value_, LV_ALIGN_TOP_RIGHT, x_right, y);
        y += line_gap;
        if (hud_today_label_) lv_obj_align(hud_today_label_, LV_ALIGN_TOP_LEFT, x_left, y);
        if (hud_today_value_) lv_obj_align(hud_today_value_, LV_ALIGN_TOP_RIGHT, x_right, y);
        y += line_gap;
        if (hud_total_label_) lv_obj_align(hud_total_label_, LV_ALIGN_TOP_LEFT, x_left, y);
        if (hud_total_value_) lv_obj_align(hud_total_value_, LV_ALIGN_TOP_RIGHT, x_right, y);
        y += line_gap;
        if (hud_battery_label_) lv_obj_align(hud_battery_label_, LV_ALIGN_TOP_LEFT, x_left, y);
        if (hud_battery_value_) lv_obj_align(hud_battery_value_, LV_ALIGN_TOP_RIGHT, x_right, y);
        y += section_gap;
        if (hud_save_label_) lv_obj_align(hud_save_label_, LV_ALIGN_TOP_LEFT, x_left, y);
        y += line_gap;
        if (hud_backup_label_) lv_obj_align(hud_backup_label_, LV_ALIGN_TOP_LEFT, x_left, y);
        y += line_gap;
        if (hud_ai_label_) lv_obj_align(hud_ai_label_, LV_ALIGN_TOP_LEFT, x_left, y);
    }
}

void ScreenEditor::updateTextViewLayout() {
    if (!text_view_) {
        return;
    }
    lv_obj_update_layout(text_view_->obj());
    lv_area_t coords;
    lv_obj_get_coords(text_view_->obj(), &coords);
    int width = lv_area_get_width(&coords);
    int height = lv_area_get_height(&coords);
    int margin = text_margin_px_;
    if (margin < 0) {
        margin = 0;
    }
    int inner_width = width - (margin * 2);
    int inner_height = height - (margin * 2);
    if (inner_width < 1) inner_width = 1;
    if (inner_height < 1) inner_height = 1;
    text_view_->setContentInsets(margin, margin, margin, margin);
    text_view_->setViewportSize(inner_width, inner_height);
}
