#pragma once

#include <lvgl.h>

#include <cstddef>

#include "key_event.h"

// Keyboard input for the forms of the device. The device has no LVGL keypad device: the UI
// task gives each key event to the screen that is open. A form is a list of textareas and
// buttons. One object of the form has the focus. The keys that type text go to that object,
// and Enter activates it. A border in the accent color marks the object that has the focus.
namespace KeyInput {

// What a key did in a form
enum class FormResult {
    Ignored,   // The key changes nothing in the form
    Edited,    // The key changed the text or the cursor of the field that has the focus
    Moved,     // The focus moved to another object of the form
    Activate,  // Enter, on the object that has the focus
    Cancel,    // Esc
};

// The function of a form for a change of the focus. `obj` is the object of the form that got
// the focus.
using FocusHandler = void (*)(void* form, lv_obj_t* obj);

// Give the object the mark of the focus: a border in the accent color while the object has the
// focus. Call the function again when the theme changes.
void makeFocusable(lv_obj_t* obj);

// Tell the form when the object gets the focus. A touch gives the focus to the object that the
// user taps. The form then moves the mark of the focus from the other objects.
void addFocusHandler(lv_obj_t* obj, void* form, FocusHandler handler);

// Give the focus to the object at position `focus`, and remove it from the other objects.
void setFormFocus(lv_obj_t* const* objects, size_t count, int focus);

// True when the event types text into a field
bool typesText(const KeyEvent& event);

// Apply the keys that edit a one-line textarea: text, Backspace, Delete, Left, Right, Home,
// and End. The function returns true when it applied the key.
bool editField(lv_obj_t* field, const KeyEvent& event);

// Handle a press of a key for a form. `objects` are the textareas and buttons of the form.
// `focus` is the position of the object that has the focus. The function changes `focus` and
// the marks of the focus.
//  - Tab, Shift+Tab, Up, and Down move the focus to the next or the previous object.
//  - Left and Right move the cursor in a textarea, and the focus on a button.
//  - Enter returns Activate. The form then acts on the object that has the focus.
//  - Esc returns Cancel.
// Call the function for a press of a key only.
FormResult handleFormKey(const KeyEvent& event, lv_obj_t* const* objects, size_t count,
                         int& focus);

}  // namespace KeyInput
