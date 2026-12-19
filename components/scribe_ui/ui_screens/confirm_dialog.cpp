#include "confirm_dialog.h"

#include "../key_input.h"
#include "../ui_dialog.h"

ConfirmDialog::~ConfirmDialog() {
    // The panel is a child of the layer: the layer deletes it.
    if (overlay_) {
        lv_obj_delete(overlay_);
    }
}

void ConfirmDialog::show(const char* message, const char* cancel_text, const char* confirm_text,
                         Callback on_confirm, Callback on_cancel) {
    if (!overlay_) {
        overlay_ = UiDialog::createOverlay();
    }
    if (!overlay_) {
        return;
    }

    // The parts have the colors of the current theme.
    if (panel_) {
        lv_obj_delete(panel_);
    }
    on_confirm_ = std::move(on_confirm);
    on_cancel_ = std::move(on_cancel);

    panel_ = UiDialog::createPanel(overlay_, kPanelBaseWidth);
    message_label_ = UiDialog::addText(panel_, message);
    lv_obj_t* row = UiDialog::addButtonRow(panel_);
    cancel_btn_ = UiDialog::addButton(row, cancel_text, &ConfirmDialog::onClickedStatic, this);
    confirm_btn_ = UiDialog::addButton(row, confirm_text, &ConfirmDialog::onClickedStatic, this);

    form_objects_[0] = cancel_btn_;
    form_objects_[1] = confirm_btn_;
    form_count_ = kFormObjects;
    for (size_t i = 0; i < form_count_; ++i) {
        KeyInput::makeFocusable(form_objects_[i]);
        KeyInput::addFocusHandler(form_objects_[i], this, &ConfirmDialog::onFocusStatic);
    }

    UiDialog::show(overlay_);
    lv_obj_update_layout(panel_);
    // Cancel has the focus: Enter alone changes nothing.
    setFocus(0);
}

void ConfirmDialog::hide() {
    releaseFocus();
    UiDialog::hide(overlay_);
}

bool ConfirmDialog::isVisible() const {
    return overlay_ && !lv_obj_has_flag(overlay_, LV_OBJ_FLAG_HIDDEN);
}

void ConfirmDialog::confirm() {
    const Callback callback = on_confirm_;
    hide();
    if (callback) {
        callback();
    }
}

void ConfirmDialog::cancel() {
    const Callback callback = on_cancel_;
    hide();
    if (callback) {
        callback();
    }
}

void ConfirmDialog::releaseFocus() {
    KeyInput::setFormFocus(form_objects_, form_count_, -1);
}

bool ConfirmDialog::handleKeyEvent(const KeyEvent& event) {
    if (!event.pressed || !isVisible()) {
        return false;
    }
    switch (KeyInput::handleFormKey(event, form_objects_, form_count_, focus_)) {
        case KeyInput::FormResult::Cancel:
            cancel();
            return true;
        case KeyInput::FormResult::Activate:
            if (form_objects_[focus_] == confirm_btn_) {
                confirm();
            } else {
                cancel();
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

void ConfirmDialog::setFocus(int index) {
    if (index < 0 || static_cast<size_t>(index) >= form_count_) {
        return;
    }
    focus_ = index;
    KeyInput::setFormFocus(form_objects_, form_count_, focus_);
}

int ConfirmDialog::indexOf(lv_obj_t* obj) const {
    for (size_t i = 0; i < form_count_; ++i) {
        if (form_objects_[i] == obj) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

void ConfirmDialog::onFocus(lv_obj_t* obj) {
    const int index = indexOf(obj);
    if (index >= 0) {
        setFocus(index);
    }
}

void ConfirmDialog::onFocusStatic(void* form, lv_obj_t* obj) {
    static_cast<ConfirmDialog*>(form)->onFocus(obj);
}

void ConfirmDialog::onClickedStatic(lv_event_t* e) {
    auto* self = static_cast<ConfirmDialog*>(lv_event_get_user_data(e));
    if (!self || !self->isVisible()) {
        return;
    }
    const lv_obj_t* target = lv_event_get_target_obj(e);
    if (target == self->confirm_btn_) {
        self->confirm();
    } else if (target == self->cancel_btn_) {
        self->cancel();
    }
}
