#pragma once

#include <lvgl.h>

#include <cstddef>
#include <functional>
#include <string>

#include "key_event.h"

// A dialog with fields, a text for errors, and the buttons Cancel and Save. The dialog covers
// the screen. The keys of the keyboard move the focus from field to field. Enter saves, and
// Esc cancels.
//
// A dialog builds its parts each time that it opens:
// 1. Call `beginForm`.
// 2. Add a title, a text, and fields. Call `addFormField` for each field.
// 3. Call `endForm`.
class FormDialog {
public:
    using CancelCallback = std::function<void()>;

    virtual ~FormDialog();

    void hide();
    bool isVisible() const;

    // Show a text in the color of an error. An empty text removes the error.
    void showError(const char* text);

    // A key of the keyboard. The function returns true when the dialog used the key.
    bool handleKeyEvent(const KeyEvent& event);

protected:
    static constexpr size_t kMaxFormObjects = 5;

    lv_obj_t* panel_ = nullptr;

    // A dialog sets the callback before the first field. The dialog calls the callback after
    // it hides itself.
    CancelCallback on_cancel_;

    FormDialog() = default;

    // Remove the panel of the last time, and make a new panel. `base_width` is the base width
    // of the panel. `panel_` is null when the device has no memory for the layer.
    void beginForm(int base_width);
    // Add an object at the end of the list of the objects that the user selects with Tab.
    void addFormField(lv_obj_t* obj);
    // Add the text for errors and the buttons. Show the dialog, and give the focus to the
    // first field.
    void endForm();

    // The user pressed Save, or Enter on a field
    virtual void onSave() = 0;
    // The user pressed Cancel, or Esc. The base class hides the dialog and calls the callback
    // of the cancel.
    virtual void onCancel();

    // The text of a field of one line
    static std::string fieldText(lv_obj_t* field);

private:
    lv_obj_t* overlay_ = nullptr;
    lv_obj_t* error_label_ = nullptr;
    lv_obj_t* cancel_btn_ = nullptr;
    lv_obj_t* save_btn_ = nullptr;

    lv_obj_t* form_objects_[kMaxFormObjects] = {};
    size_t form_count_ = 0;
    int focus_ = 0;

    // Remove the mark of the focus from the objects of the form
    void releaseFocus();
    // Give the focus to the object at position `index` of the form
    void setFocus(int index);
    int indexOf(lv_obj_t* obj) const;
    // An object of the form got the focus, also by a touch
    void onFocus(lv_obj_t* obj);
    static void onFocusStatic(void* form, lv_obj_t* obj);
    static void onClickedStatic(lv_event_t* e);
};

// The dialog for the GitHub token. The field hides the token.
class TokenInputDialog : public FormDialog {
public:
    using SaveCallback = std::function<void(const std::string& token)>;

    // Show an empty field. The dialog calls `on_save` with a token of the correct format. The
    // owner of the dialog stores the token and hides the dialog. When the owner cannot store
    // the token, the owner calls `showError`, and the dialog stays open.
    void show(SaveCallback on_save, CancelCallback on_cancel = nullptr);

protected:
    void onSave() override;

private:
    static constexpr int kPanelBaseWidth = 440;

    lv_obj_t* field_ = nullptr;
    SaveCallback on_save_;
};

// The dialog for the owner, the name, and the branch of the repository of the backup.
class RepoConfigDialog : public FormDialog {
public:
    using SaveCallback =
        std::function<void(const std::string& owner, const std::string& repo,
                           const std::string& branch)>;

    // Show the fields with the values that the device has. A new owner can leave the fields
    // empty. The dialog calls `on_save` with values of the correct format. The branch is
    // "main" when the field is empty. The owner of the dialog stores the values and hides the
    // dialog.
    void show(const std::string& owner, const std::string& repo, const std::string& branch,
              SaveCallback on_save, CancelCallback on_cancel = nullptr);

protected:
    void onSave() override;

private:
    static constexpr int kPanelBaseWidth = 460;

    lv_obj_t* owner_field_ = nullptr;
    lv_obj_t* repo_field_ = nullptr;
    lv_obj_t* branch_field_ = nullptr;
    SaveCallback on_save_;
};
