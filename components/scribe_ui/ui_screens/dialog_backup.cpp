#include "dialog_backup.h"

#include "../../scribe_services/github_backup.h"
#include "../../scribe_utils/localization.h"
#include "../key_input.h"
#include "../ui_dialog.h"

FormDialog::~FormDialog() {
    // The panel is a child of the layer: the layer deletes it.
    if (overlay_) {
        lv_obj_delete(overlay_);
    }
}

void FormDialog::hide() {
    releaseFocus();
    UiDialog::hide(overlay_);
}

bool FormDialog::isVisible() const {
    return overlay_ && !lv_obj_has_flag(overlay_, LV_OBJ_FLAG_HIDDEN);
}

void FormDialog::showError(const char* text) {
    UiDialog::setErrorText(error_label_, text);
}

void FormDialog::beginForm(int base_width) {
    if (!overlay_) {
        overlay_ = UiDialog::createOverlay();
    }
    // The parts have the colors of the current theme.
    if (panel_) {
        lv_obj_delete(panel_);
    }
    panel_ = nullptr;
    error_label_ = nullptr;
    cancel_btn_ = nullptr;
    save_btn_ = nullptr;
    form_count_ = 0;
    focus_ = 0;
    if (!overlay_) {
        return;
    }
    panel_ = UiDialog::createPanel(overlay_, base_width);
}

void FormDialog::addFormField(lv_obj_t* obj) {
    if (!obj || form_count_ >= kMaxFormObjects) {
        return;
    }
    form_objects_[form_count_++] = obj;
    KeyInput::makeFocusable(obj);
    KeyInput::addFocusHandler(obj, this, &FormDialog::onFocusStatic);
}

void FormDialog::endForm() {
    if (!panel_) {
        return;
    }
    Strings& strings = Strings::getInstance();
    error_label_ = UiDialog::addErrorText(panel_);
    lv_obj_t* row = UiDialog::addButtonRow(panel_);
    cancel_btn_ = UiDialog::addButton(row, strings.get("common.cancel"), &FormDialog::onClickedStatic,
                                      this);
    save_btn_ =
        UiDialog::addButton(row, strings.get("common.save"), &FormDialog::onClickedStatic, this);
    addFormField(cancel_btn_);
    addFormField(save_btn_);

    UiDialog::show(overlay_);
    // The panel must know the position of the fields before the first field gets the focus:
    // the panel scrolls to the field that gets the focus.
    lv_obj_update_layout(panel_);
    setFocus(0);
}

bool FormDialog::handleKeyEvent(const KeyEvent& event) {
    if (!event.pressed || !isVisible()) {
        return false;
    }
    switch (KeyInput::handleFormKey(event, form_objects_, form_count_, focus_)) {
        case KeyInput::FormResult::Cancel:
            onCancel();
            return true;
        case KeyInput::FormResult::Activate:
            if (form_objects_[focus_] == cancel_btn_) {
                onCancel();
            } else {
                onSave();
            }
            return true;
        case KeyInput::FormResult::Edited:
        case KeyInput::FormResult::Moved:
        case KeyInput::FormResult::Ignored:
            break;
    }
    // The dialog covers the screen: no other object gets the key.
    return true;
}

void FormDialog::onCancel() {
    const CancelCallback callback = on_cancel_;
    on_cancel_ = nullptr;
    hide();
    if (callback) {
        callback();
    }
}

std::string FormDialog::fieldText(lv_obj_t* field) {
    if (!field) {
        return std::string();
    }
    const char* text = lv_textarea_get_text(field);
    return text ? std::string(text) : std::string();
}

void FormDialog::releaseFocus() {
    KeyInput::setFormFocus(form_objects_, form_count_, -1);
}

void FormDialog::setFocus(int index) {
    if (index < 0 || static_cast<size_t>(index) >= form_count_) {
        return;
    }
    focus_ = index;
    KeyInput::setFormFocus(form_objects_, form_count_, focus_);
}

int FormDialog::indexOf(lv_obj_t* obj) const {
    for (size_t i = 0; i < form_count_; ++i) {
        if (form_objects_[i] == obj) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

void FormDialog::onFocus(lv_obj_t* obj) {
    const int index = indexOf(obj);
    if (index >= 0) {
        setFocus(index);
    }
}

void FormDialog::onFocusStatic(void* form, lv_obj_t* obj) {
    static_cast<FormDialog*>(form)->onFocus(obj);
}

void FormDialog::onClickedStatic(lv_event_t* e) {
    auto* self = static_cast<FormDialog*>(lv_event_get_user_data(e));
    if (!self || !self->isVisible()) {
        return;
    }
    const lv_obj_t* target = lv_event_get_target_obj(e);
    if (target == self->save_btn_) {
        self->onSave();
    } else if (target == self->cancel_btn_) {
        self->onCancel();
    }
}

void TokenInputDialog::show(SaveCallback on_save, CancelCallback on_cancel) {
    on_save_ = std::move(on_save);
    on_cancel_ = std::move(on_cancel);
    field_ = nullptr;

    beginForm(kPanelBaseWidth);
    if (!panel_) {
        return;
    }
    Strings& strings = Strings::getInstance();
    UiDialog::addTitle(panel_, strings.get("backup.token"));
    UiDialog::addText(panel_, strings.get("backup.token_scopes"));
    field_ = UiDialog::addField(panel_, "", strings.get("backup.token_placeholder"));
    // The field hides the token: the screen of the device is easy to see from a distance.
    lv_textarea_set_password_mode(field_, true);
    lv_textarea_set_max_length(field_, GitHubBackup::kMaxTokenLength);
    addFormField(field_);
    endForm();
}

void TokenInputDialog::onSave() {
    // The dialog calls the owner only with a token of the correct format.
    const std::string token = fieldText(field_);
    if (!GitHubBackup::isValidToken(token)) {
        showError(Strings::getInstance().get("backup.token_invalid"));
        return;
    }
    if (on_save_) {
        on_save_(token);
    }
}

void RepoConfigDialog::show(const std::string& owner, const std::string& repo,
                            const std::string& branch, SaveCallback on_save,
                            CancelCallback on_cancel) {
    on_save_ = std::move(on_save);
    on_cancel_ = std::move(on_cancel);
    owner_field_ = nullptr;
    repo_field_ = nullptr;
    branch_field_ = nullptr;

    beginForm(kPanelBaseWidth);
    if (!panel_) {
        return;
    }
    Strings& strings = Strings::getInstance();
    UiDialog::addTitle(panel_, strings.get("backup.repo_title"));
    owner_field_ =
        UiDialog::addField(panel_, strings.get("backup.repo_owner"),
                           strings.get("backup.repo_owner_placeholder"));
    repo_field_ = UiDialog::addField(panel_, strings.get("backup.repo_name"),
                                     strings.get("backup.repo_name_placeholder"));
    branch_field_ = UiDialog::addField(panel_, strings.get("backup.repo_branch"),
                                       strings.get("backup.repo_branch_placeholder"));
    lv_textarea_set_max_length(owner_field_, GitHubBackup::kMaxOwnerLength);
    lv_textarea_set_max_length(repo_field_, GitHubBackup::kMaxRepoLength);
    lv_textarea_set_max_length(branch_field_, GitHubBackup::kMaxBranchLength);
    lv_textarea_set_text(owner_field_, owner.c_str());
    lv_textarea_set_text(repo_field_, repo.c_str());
    lv_textarea_set_text(branch_field_, branch.c_str());
    addFormField(owner_field_);
    addFormField(repo_field_);
    addFormField(branch_field_);
    endForm();
}

void RepoConfigDialog::onSave() {
    const std::string owner = fieldText(owner_field_);
    const std::string repo = fieldText(repo_field_);
    std::string branch = fieldText(branch_field_);
    // "main" is the name of the branch of most new repositories.
    if (branch.empty()) {
        branch = "main";
    }

    const char* error_key = nullptr;
    if (!GitHubBackup::isValidOwner(owner)) {
        error_key = "backup.repo_error_owner";
    } else if (!GitHubBackup::isValidRepoName(repo)) {
        error_key = "backup.repo_error_name";
    } else if (!GitHubBackup::isValidBranch(branch)) {
        error_key = "backup.repo_error_branch";
    }
    if (error_key) {
        showError(Strings::getInstance().get(error_key));
        return;
    }
    if (on_save_) {
        on_save_(owner, repo, branch);
    }
}
