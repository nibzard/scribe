#include "screen_backup.h"

#include "../../scribe_utils/localization.h"
#include "../key_input.h"
#include "../theme/theme.h"
#include "wifi_manager.h"
#include <esp_log.h>
#include <ctime>

static const char* TAG = "SCRIBE_SCREEN_BACKUP";

namespace {

// The position and the size of the parts of the screen, in base pixels
struct Layout {
    int title_y;
    int status_y;
    // The text of the state has two lines. The height is fixed: the rows do not move when
    // the text changes.
    int status_height;
    int target_y;
    int synced_y;
    int rows_y;
    int row_height;
    int row_gap;
    int button_height;
    // The distance between the buttons and the bottom of the display
    int button_bottom;
};

// The height of the display that the normal layout needs, in base pixels
constexpr int kNormalLayoutHeight = 720;
constexpr Layout kNormalLayout = {30, 70, 56, 130, 152, 184, 40, 8, 50, 20};
// The layout for a display with a small height, for example the Wokwi simulator with
// 320 x 240 pixels.
constexpr Layout kCompactLayout = {12, 34, 38, 74, 92, 110, 27, 3, 30, 6};

// The base width of the text and of the rows, and the margin on each side
constexpr int kContentBaseWidth = 360;
constexpr int kContentWidthMargin = 40;
// The distance between a text and the side of a row
constexpr int kRowTextInset = 14;
constexpr int kRowBaseRadius = 6;

const Layout& layoutForDisplay() {
    if (LV_VER_RES < Theme::scalePx(kNormalLayoutHeight)) {
        return kCompactLayout;
    }
    return kNormalLayout;
}

// Show an object, or hide it
void setShown(lv_obj_t* obj, bool shown) {
    if (!obj) {
        return;
    }
    if (shown) {
        lv_obj_remove_flag(obj, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
    }
}

// The text for the state of the backup. The text tells the user what the device does, or
// what the user can do next.
const char* stateText(const GitHubBackup& backup, bool online) {
    Strings& strings = Strings::getInstance();
    if (!backup.isConfigured()) {
        return strings.get(backup.hasToken() ? "backup.state_no_target" : "backup.state_no_token");
    }
    if (!backup.isEnabled()) {
        return strings.get("backup.state_off");
    }
    switch (backup.getStatus()) {
        case BackupStatus::QUEUED:
            // The device waits for a network before it starts an upload.
            return strings.get(online ? "backup.state_queued" : "backup.state_queued_offline");
        case BackupStatus::SYNCING:
            return strings.get("backup.state_syncing");
        case BackupStatus::SUCCESS:
            return strings.get("backup.sync_success");
        case BackupStatus::CONFLICT:
            return strings.get("backup.state_conflict");
        case BackupStatus::FAILED:
            break;
        case BackupStatus::IDLE:
        default:
            return strings.get("backup.state_ready");
    }

    const char* key = "backup.state_failed_other";
    switch (backup.getLastError()) {
        case BackupError::AUTH:
            key = "backup.state_failed_auth";
            break;
        case BackupError::NOT_FOUND:
            key = "backup.state_failed_not_found";
            break;
        case BackupError::TOO_LARGE:
            key = "backup.state_failed_large";
            break;
        case BackupError::RATE_LIMITED:
            key = "backup.state_failed_limited";
            break;
        default:
            // No network, an error on the server, or another refusal. The device tries
            // again by itself.
            break;
    }
    return strings.get(key);
}

// The text of the time of the last sync. The result is empty when there was no sync.
std::string lastSyncText(time_t last_sync) {
    if (last_sync <= 0) {
        return std::string();
    }
    struct tm parts = {};
    if (!localtime_r(&last_sync, &parts)) {
        return std::string();
    }
    char text[32] = {};
    strftime(text, sizeof(text), "%d %b %Y %H:%M", &parts);
    return Strings::getInstance().format("backup.last_synced", {{"time", std::string(text)}});
}

}  // namespace

ScreenBackup::ScreenBackup() = default;

ScreenBackup::~ScreenBackup() {
    // The screen deletes its children.
    if (screen_) {
        lv_obj_delete(screen_);
    }
}

void ScreenBackup::init() {
    ESP_LOGI(TAG, "Initializing cloud backup screen");
    screen_ = lv_obj_create(nullptr);
    lv_obj_set_size(screen_, LV_HOR_RES, LV_VER_RES);
    Theme::applyScreenStyle(screen_);
    createWidgets();
}

void ScreenBackup::createWidgets() {
    Strings& strings = Strings::getInstance();

    title_label_ = lv_label_create(screen_);
    lv_label_set_text(title_label_, strings.get("backup.title"));
    lv_label_set_long_mode(title_label_, LV_LABEL_LONG_MODE_DOTS);

    status_label_ = lv_label_create(screen_);
    lv_label_set_long_mode(status_label_, LV_LABEL_LONG_MODE_WRAP);

    target_label_ = lv_label_create(screen_);
    lv_label_set_long_mode(target_label_, LV_LABEL_LONG_MODE_DOTS);

    synced_label_ = lv_label_create(screen_);
    lv_label_set_long_mode(synced_label_, LV_LABEL_LONG_MODE_DOTS);

    // The row of the token comes first: the backup needs the token before the target.
    token_btn_ = createRow();
    token_label_ = addRowLabel(token_btn_, strings.get("backup.token"), false);
    token_state_label_ = addRowLabel(token_btn_, "", true);

    static const char* const kProviderTextKeys[kProviderCount] = {"backup.github", "backup.gist"};
    for (int i = 0; i < kProviderCount; ++i) {
        provider_btns_[i] = createRow();
        provider_labels_[i] = addRowLabel(provider_btns_[i], strings.get(kProviderTextKeys[i]), false);
        provider_marks_[i] = addRowLabel(provider_btns_[i], kCheckMarkSymbol, true);
    }

    sync_btn_ = createButton(strings.get("backup.sync_now"));
    toggle_btn_ = createButton(strings.get("backup.enable"));
    toggle_label_ = lv_obj_get_child(toggle_btn_, 0);
    back_btn_ = createButton(strings.get("common.back"));

    // A touch on an object of the form moves the mark of the focus to that object. The
    // objects are permanent: the function must run one time for each object.
    lv_obj_t* form[kMaxFormObjects] = {token_btn_,  provider_btns_[0], provider_btns_[1],
                                       sync_btn_,   toggle_btn_,        back_btn_};
    for (lv_obj_t* obj : form) {
        KeyInput::addFocusHandler(obj, this, &ScreenBackup::onFocusStatic);
    }
}

lv_obj_t* ScreenBackup::createRow() {
    const Theme::Colors& colors = Theme::getColors();
    // A button gets the events of a click. The row has the look of a card, not the look of a
    // button of an action.
    lv_obj_t* row = lv_button_create(screen_);
    lv_obj_set_style_bg_color(row, colors.fg, 0);
    lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(row, colors.border, 0);
    lv_obj_set_style_border_width(row, 1, 0);
    lv_obj_set_style_radius(row, Theme::scalePx(kRowBaseRadius), 0);
    lv_obj_set_style_text_color(row, colors.text, 0);
    lv_obj_add_event_cb(row, &ScreenBackup::onClickedStatic, LV_EVENT_CLICKED, this);
    return row;
}

lv_obj_t* ScreenBackup::addRowLabel(lv_obj_t* row, const char* text, bool right) {
    lv_obj_t* label = lv_label_create(row);
    lv_label_set_text(label, text);
    lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_DOTS);
    if (right) {
        lv_obj_align(label, LV_ALIGN_RIGHT_MID, -Theme::scalePx(kRowTextInset), 0);
    } else {
        lv_obj_align(label, LV_ALIGN_LEFT_MID, Theme::scalePx(kRowTextInset), 0);
    }
    return label;
}

lv_obj_t* ScreenBackup::createButton(const char* text) {
    lv_obj_t* button = lv_button_create(screen_);
    lv_obj_t* label = lv_label_create(button);
    lv_label_set_text(label, text);
    lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_width(label, lv_pct(100));
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(label);
    lv_obj_add_event_cb(button, &ScreenBackup::onClickedStatic, LV_EVENT_CLICKED, this);
    return button;
}

void ScreenBackup::show() {
    if (!screen_) {
        return;
    }
    Theme::applyScreenStyle(screen_);
    lv_obj_set_style_text_font(screen_, Theme::getUIFont(Theme::UiFontRole::Body), 0);

    // `updateStatus` decides which buttons are visible. `layoutWidgets` uses that.
    updateStatus();
    layoutWidgets();

    // The color of the focus is the accent color of the current theme.
    for (size_t i = 0; i < form_count_; ++i) {
        KeyInput::makeFocusable(form_objects_[i]);
    }

    lv_screen_load(screen_);
    focus_ = 0;
    KeyInput::setFormFocus(form_objects_, form_count_, focus_);
}

void ScreenBackup::hide() {
    // Remove the mark of the focus.
    KeyInput::setFormFocus(form_objects_, form_count_, -1);
}

void ScreenBackup::layoutWidgets() {
    if (!screen_) {
        return;
    }
    const Layout& layout = layoutForDisplay();
    const Theme::Colors& colors = Theme::getColors();
    const int width = Theme::fitWidth(kContentBaseWidth, kContentWidthMargin);
    const lv_font_t* body = Theme::getUIFont(Theme::UiFontRole::Body);

    lv_obj_set_width(title_label_, width);
    lv_obj_align(title_label_, LV_ALIGN_TOP_MID, 0, Theme::scalePx(layout.title_y));
    lv_obj_set_style_text_align(title_label_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(title_label_, Theme::getUIFont(Theme::UiFontRole::Title), 0);
    lv_obj_set_style_text_color(title_label_, colors.text, 0);

    lv_obj_set_size(status_label_, width, Theme::scalePx(layout.status_height));
    lv_obj_align(status_label_, LV_ALIGN_TOP_MID, 0, Theme::scalePx(layout.status_y));
    lv_obj_set_style_text_align(status_label_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(status_label_, body, 0);

    // The target and the time of the last sync
    lv_obj_t* lines[2] = {target_label_, synced_label_};
    const int line_y[2] = {layout.target_y, layout.synced_y};
    for (int i = 0; i < 2; ++i) {
        lv_obj_set_width(lines[i], width);
        lv_obj_align(lines[i], LV_ALIGN_TOP_MID, 0, Theme::scalePx(line_y[i]));
        lv_obj_set_style_text_align(lines[i], LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_font(lines[i], Theme::getUIFont(Theme::UiFontRole::Small), 0);
        lv_obj_set_style_text_color(lines[i], colors.text_secondary, 0);
    }

    lv_obj_t* rows[kRowCount] = {token_btn_, provider_btns_[0], provider_btns_[1]};
    for (int i = 0; i < kRowCount; ++i) {
        lv_obj_t* row = rows[i];
        lv_obj_set_size(row, width, Theme::scalePx(layout.row_height));
        const int y = layout.rows_y + i * (layout.row_height + layout.row_gap);
        lv_obj_align(row, LV_ALIGN_TOP_MID, 0, Theme::scalePx(y));
        lv_obj_set_style_bg_color(row, colors.fg, 0);
        lv_obj_set_style_border_color(row, colors.border, 0);
        lv_obj_set_style_text_color(row, colors.text, 0);
        lv_obj_set_style_text_font(row, body, 0);
    }

    lv_obj_set_style_text_color(token_state_label_, colors.text_secondary, 0);
    lv_obj_set_style_text_font(token_state_label_, Theme::getUIFont(Theme::UiFontRole::Small), 0);
    for (int i = 0; i < kProviderCount; ++i) {
        lv_obj_set_style_text_color(provider_marks_[i], colors.accent, 0);
    }

    layoutRowButtons();
}

void ScreenBackup::layoutRowButtons() {
    const Layout& layout = layoutForDisplay();
    lv_obj_t* buttons[kRowButtons] = {sync_btn_, toggle_btn_, back_btn_};
    // The position of each button in the row of the buttons that are visible
    int position[kRowButtons] = {};
    int count = 0;
    for (int i = 0; i < kRowButtons; ++i) {
        if (!lv_obj_has_flag(buttons[i], LV_OBJ_FLAG_HIDDEN)) {
            position[i] = count++;
        }
    }
    for (int i = 0; i < kRowButtons; ++i) {
        if (lv_obj_has_flag(buttons[i], LV_OBJ_FLAG_HIDDEN)) {
            continue;
        }
        lv_obj_t* button = buttons[i];
        lv_obj_set_size(button, Theme::rowButtonWidth(count),
                        Theme::scalePx(layout.button_height));
        lv_obj_align(button, LV_ALIGN_BOTTOM_MID,
                     Theme::rowButtonOffset(position[i], count),
                     -Theme::scalePx(layout.button_bottom));
    }
}

void ScreenBackup::rebuildForm() {
    form_count_ = 0;
    lv_obj_t* candidates[kMaxFormObjects] = {token_btn_, provider_btns_[0], provider_btns_[1],
                                            sync_btn_,   toggle_btn_,          back_btn_};
    for (lv_obj_t* obj : candidates) {
        if (obj && !lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN)) {
            form_objects_[form_count_++] = obj;
        }
    }
    if (form_count_ == 0) {
        focus_ = -1;
    } else if (focus_ < 0 || static_cast<size_t>(focus_) >= form_count_) {
        focus_ = static_cast<int>(form_count_) - 1;
    }
}

void ScreenBackup::updateTarget() {
    Strings& strings = Strings::getInstance();
    GitHubBackup& backup = GitHubBackup::getInstance();

    std::string target;
    if (backup.getProvider() == BackupProvider::GITHUB_GIST) {
        target = strings.get("backup.target_gist");
    } else if (backup.getRepoOwner().empty() || backup.getRepoName().empty()) {
        target = strings.get("backup.target_missing");
    } else {
        const std::string info =
            backup.getRepoOwner() + "/" + backup.getRepoName() + " (" + backup.getBranch() + ")";
        target = strings.format("backup.target", {{"info", info}});
    }
    lv_label_set_text(target_label_, target.c_str());
    lv_label_set_text(synced_label_, lastSyncText(backup.getLastSyncTime()).c_str());
}

void ScreenBackup::updateStatus() {
    if (!screen_) {
        return;
    }
    GitHubBackup& backup = GitHubBackup::getInstance();
    Strings& strings = Strings::getInstance();
    const Theme::Colors& colors = Theme::getColors();
    const bool online = WiFiManager::getInstance().isConnected();
    const bool configured = backup.isConfigured();
    const bool on = backup.isEnabled();
    const BackupStatus status = backup.getStatus();

    lv_label_set_text(status_label_, stateText(backup, online));
    // The color of the text shows a problem.
    lv_color_t status_color = colors.text;
    if (configured && on) {
        if (status == BackupStatus::FAILED) {
            status_color = colors.error;
        } else if (status == BackupStatus::CONFLICT) {
            status_color = colors.warning;
        }
    }
    lv_obj_set_style_text_color(status_label_, status_color, 0);

    updateTarget();

    lv_label_set_text(token_state_label_,
                      strings.get(backup.hasToken() ? "backup.token_set" : "backup.token_not_set"));

    // The check mark shows the target that the device uses now.
    const int current = backup.getProvider() == BackupProvider::GITHUB_GIST ? 1 : 0;
    for (int i = 0; i < kProviderCount; ++i) {
        setShown(provider_marks_[i], i == current);
    }

    // "Sync now" has a use only when the backup is on. The switch has a use only when the
    // device has a token and a target.
    setShown(sync_btn_, configured && on);
    setShown(toggle_btn_, configured);
    lv_label_set_text(toggle_label_, strings.get(on ? "backup.disable" : "backup.enable"));

    rebuildForm();
    layoutRowButtons();
    // A screen that is not open has no object with the focus.
    KeyInput::setFormFocus(form_objects_, form_count_, lv_screen_active() == screen_ ? focus_ : -1);
}

bool ScreenBackup::handleKeyEvent(const KeyEvent& event) {
    if (!event.pressed) {
        return false;
    }
    switch (KeyInput::handleFormKey(event, form_objects_, form_count_, focus_)) {
        case KeyInput::FormResult::Cancel:
            goBack();
            return true;
        case KeyInput::FormResult::Activate: {
            lv_obj_t* current = form_objects_[focus_];
            if (current == token_btn_) {
                editToken();
            } else if (current == provider_btns_[0]) {
                configure(0);
            } else if (current == provider_btns_[1]) {
                configure(1);
            } else if (current == sync_btn_) {
                syncNow();
            } else if (current == toggle_btn_) {
                toggle();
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

void ScreenBackup::editToken() {
    if (token_cb_) {
        token_cb_();
    }
}

void ScreenBackup::configure(int provider_index) {
    // The position of the row is the value of the provider: the repository, then the Gist.
    if (configure_cb_ && (provider_index == 0 || provider_index == 1)) {
        configure_cb_(static_cast<BackupProvider>(provider_index));
    }
}

void ScreenBackup::syncNow() {
    if (sync_now_cb_) {
        sync_now_cb_();
    }
}

void ScreenBackup::toggle() {
    if (toggle_cb_) {
        toggle_cb_();
    }
}

void ScreenBackup::goBack() {
    if (back_cb_) {
        back_cb_();
    }
}

void ScreenBackup::setFocus(int index) {
    if (index < 0 || static_cast<size_t>(index) >= form_count_) {
        return;
    }
    focus_ = index;
    KeyInput::setFormFocus(form_objects_, form_count_, focus_);
}

int ScreenBackup::indexOf(lv_obj_t* obj) const {
    for (size_t i = 0; i < form_count_; ++i) {
        if (form_objects_[i] == obj) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

void ScreenBackup::onFocus(lv_obj_t* obj) {
    const int index = indexOf(obj);
    if (index >= 0) {
        setFocus(index);
    }
}

void ScreenBackup::onFocusStatic(void* form, lv_obj_t* obj) {
    static_cast<ScreenBackup*>(form)->onFocus(obj);
}

void ScreenBackup::onClickedStatic(lv_event_t* e) {
    auto* self = static_cast<ScreenBackup*>(lv_event_get_user_data(e));
    if (!self) {
        return;
    }
    const lv_obj_t* target = lv_event_get_target_obj(e);
    if (target == self->token_btn_) {
        self->editToken();
    } else if (target == self->provider_btns_[0]) {
        self->configure(0);
    } else if (target == self->provider_btns_[1]) {
        self->configure(1);
    } else if (target == self->sync_btn_) {
        self->syncNow();
    } else if (target == self->toggle_btn_) {
        self->toggle();
    } else if (target == self->back_btn_) {
        self->goBack();
    }
}
