#include "key_input.h"

#include "theme/theme.h"

#include <new>

namespace KeyInput {

namespace {

// The form and the handler of one object of a form. The object owns the data.
struct FocusBinding {
    void* form = nullptr;
    FocusHandler handler = nullptr;
};

bool isTextarea(lv_obj_t* obj) {
    return lv_obj_check_type(obj, &lv_textarea_class) != false;
}

bool hasFocus(lv_obj_t* obj) {
    return lv_obj_has_state(obj, LV_STATE_FOCUSED) != false;
}

// True while `setFormFocus` changes the focus. The form moves the focus then: its handler must
// not run again.
bool inFocusChange = false;

}  // namespace

void makeFocusable(lv_obj_t* obj) {
    if (!obj) {
        return;
    }
    // A local style for the state of the focus has priority over the styles of the theme.
    lv_obj_set_style_border_color(obj, Theme::getColors().accent, LV_STATE_FOCUSED);
    lv_obj_set_style_border_opa(obj, LV_OPA_COVER, LV_STATE_FOCUSED);
    lv_obj_set_style_border_width(obj, 3, LV_STATE_FOCUSED);
}

void addFocusHandler(lv_obj_t* obj, void* form, FocusHandler handler) {
    if (!obj || !handler) {
        return;
    }
    auto* binding = new (std::nothrow) FocusBinding{form, handler};
    if (!binding) {
        return;
    }
    lv_obj_add_event_cb(
        obj,
        [](lv_event_t* e) {
            auto* current = static_cast<FocusBinding*>(lv_event_get_user_data(e));
            if (!current) {
                return;
            }
            if (lv_event_get_code(e) == LV_EVENT_DELETE) {
                delete current;
                return;
            }
            if (inFocusChange) {
                return;
            }
            current->handler(current->form, lv_event_get_target_obj(e));
        },
        static_cast<lv_event_code_t>(LV_EVENT_FOCUSED | LV_EVENT_DELETE), binding);
}

void setFormFocus(lv_obj_t* const* objects, size_t count, int focus) {
    inFocusChange = true;
    for (size_t i = 0; i < count; ++i) {
        lv_obj_t* obj = objects[i];
        if (!obj) {
            continue;
        }
        const bool focused = (static_cast<int>(i) == focus);
        if (focused && !hasFocus(obj)) {
            lv_obj_send_event(obj, LV_EVENT_FOCUSED, nullptr);
        } else if (!focused && hasFocus(obj)) {
            lv_obj_send_event(obj, LV_EVENT_DEFOCUSED, nullptr);
        }
    }
    inFocusChange = false;
}

bool typesText(const KeyEvent& event) {
    // The text of the event is empty when Ctrl, Meta, or Alt is held.
    return event.isPrintable();
}

bool editField(lv_obj_t* field, const KeyEvent& event) {
    if (!field) {
        return false;
    }
    switch (event.key) {
        case KeyEvent::Key::BACKSPACE:
            lv_textarea_delete_char(field);
            return true;
        case KeyEvent::Key::DELETE:
            lv_textarea_delete_char_forward(field);
            return true;
        case KeyEvent::Key::LEFT:
            lv_textarea_cursor_left(field);
            return true;
        case KeyEvent::Key::RIGHT:
            lv_textarea_cursor_right(field);
            return true;
        case KeyEvent::Key::HOME:
            lv_textarea_set_cursor_pos(field, 0);
            return true;
        case KeyEvent::Key::END:
            lv_textarea_set_cursor_pos(field, LV_TEXTAREA_CURSOR_LAST);
            return true;
        default:
            break;
    }
    if (typesText(event)) {
        lv_textarea_add_text(field, event.text);
        return true;
    }
    return false;
}

FormResult handleFormKey(const KeyEvent& event, lv_obj_t* const* objects, size_t count,
                         int& focus) {
    if (!objects || count == 0) {
        return FormResult::Ignored;
    }
    if (focus < 0 || static_cast<size_t>(focus) >= count || !objects[focus]) {
        focus = 0;
    }

    if (event.key == KeyEvent::Key::ESC) {
        return FormResult::Cancel;
    }

    // A touch on another object can remove the mark. Put it back on the object of the form.
    if (!hasFocus(objects[focus])) {
        setFormFocus(objects, count, focus);
    }

    // The number of steps for the focus. A negative number goes to the previous object.
    int step = 0;
    if (event.key == KeyEvent::Key::TAB) {
        step = event.shift ? -1 : 1;
    } else if (event.key == KeyEvent::Key::UP) {
        step = -1;
    } else if (event.key == KeyEvent::Key::DOWN) {
        step = 1;
    } else if (!isTextarea(objects[focus])) {
        // A button: the arrow keys and Tab select the next or the previous object.
        if (event.key == KeyEvent::Key::LEFT) {
            step = -1;
        } else if (event.key == KeyEvent::Key::RIGHT) {
            step = 1;
        }
    }
    if (step != 0) {
        focus = (focus + step + static_cast<int>(count)) % static_cast<int>(count);
        setFormFocus(objects, count, focus);
        return FormResult::Moved;
    }

    if (event.key == KeyEvent::Key::ENTER) {
        return FormResult::Activate;
    }

    if (isTextarea(objects[focus]) && editField(objects[focus], event)) {
        return FormResult::Edited;
    }
    return FormResult::Ignored;
}

}  // namespace KeyInput
