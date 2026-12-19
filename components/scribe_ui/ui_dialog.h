#pragma once

#include <lvgl.h>

// Builders for the parts of a dialog. A dialog has a layer that covers the screen, and a panel
// on the layer. The layer takes each click: the user cannot change the screen behind the dialog.
//
// The size arguments are base pixels. The builders scale them with the scale of the user
// interface. A dialog builds its parts again each time that it opens: the parts then have the
// colors of the current theme.
namespace UiDialog {

// The layer of the dialog, on the top layer of the display. It is dark and it is hidden.
// `show` makes it visible.
lv_obj_t* createOverlay();

// The panel of the dialog, in the center of the layer. The width is `base_width`, or less when
// the display is narrow. The height is the height of the parts. The parts are one below the
// other. The panel scrolls when its parts need more height than the display has.
lv_obj_t* createPanel(lv_obj_t* overlay, int base_width);

// A line of text in the font of titles. The label shows dots at the end when the text is long.
lv_obj_t* addTitle(lv_obj_t* panel, const char* text);

// Lines of text in the middle. The text breaks at the width of the panel.
lv_obj_t* addText(lv_obj_t* panel, const char* text);

// A line with a caption and a field of one line. The caption is not there when `caption` is
// empty or null. The function returns the field.
lv_obj_t* addField(lv_obj_t* panel, const char* caption, const char* placeholder);

// A text for an error, in the color of an error. The text is hidden. `setErrorText` shows it.
lv_obj_t* addErrorText(lv_obj_t* panel);
// An empty text or a null pointer hides the label.
void setErrorText(lv_obj_t* error_label, const char* text);

// A line for buttons
lv_obj_t* addButtonRow(lv_obj_t* panel);

// A button in a line of buttons. The buttons of a line have the same width. The label of the
// button shows dots at the end when the text is long.
lv_obj_t* addButton(lv_obj_t* row, const char* text, lv_event_cb_t on_clicked, void* user_data);

void show(lv_obj_t* overlay);
void hide(lv_obj_t* overlay);

}  // namespace UiDialog
