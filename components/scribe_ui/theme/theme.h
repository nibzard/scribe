#pragma once

#include <lvgl.h>
#include <cstddef>

// Theme definitions for Scribe
// Light and dark themes optimized for distraction-free writing

namespace Theme {

// Color palette
struct Colors {
    lv_color_t bg;
    lv_color_t fg;
    lv_color_t text;
    lv_color_t text_secondary;
    lv_color_t accent;
    lv_color_t selection;
    lv_color_t border;
    lv_color_t shadow;
    lv_color_t success;
    lv_color_t warning;
    lv_color_t error;
    lv_color_t info;
};

// Theme descriptor
struct ThemeDefinition {
    const char* id;
    const char* label_key;
    bool dark;
    Colors colors;
    lv_color_t primary;
    lv_color_t secondary;
};

// The size of the editor font, in pixels. A text shows in one of the sizes of the generated
// fonts, from `FONT_SIZE_MIN` up to the largest size of the fonts. `getEditorFontSizeCount()`
// and `getEditorFontSize()` give those sizes. A settings file of an older firmware can hold
// another size, up to `FONT_SIZE_MAX`: the text shows in the nearest size of the fonts then.
constexpr int FONT_SIZE_MIN = 14;
constexpr int FONT_SIZE_MAX = 240;
constexpr int FONT_SIZE_DEFAULT = 16;

// UI scale (percent). Current UI is calibrated at 50%.
constexpr int UI_SCALE_MIN = 50;
constexpr int UI_SCALE_MAX = 150;
constexpr int UI_SCALE_DEFAULT = 50;
constexpr int UI_SCALE_BASE = 50;

enum class UiFontRole {
    Small,
    Body,
    Title,
    Display
};

// Theme registry
size_t getThemeCount();
const ThemeDefinition& getThemeByIndex(size_t index);
const ThemeDefinition* findTheme(const char* id);
const char* getThemeLabelKey(const char* id);
const char* getThemeIdByIndex(size_t index);
int getThemeIndex(const char* id);
const char* getNextThemeId(const char* current_id, int delta);
const char* getDefaultThemeId();
const char* getCurrentThemeId();

// The key of the string with the name of a keyboard layout for the user. `layout` is a value
// of KeyboardLayout (scribe_input/keymap.h). A value out of range gives the key of US.
const char* getKeyboardLayoutLabelKey(int layout);

// Apply theme to display
void applyTheme(const char* theme_id = nullptr);

// Apply base screen style using current theme colors
void applyScreenStyle(lv_obj_t* screen);

// A list of the interface. Make each list with this function, not with `lv_list_create()`: the
// default theme of LVGL clips the children of a list at its rounded corners, and that clip needs a
// temporary buffer of `width * radius * 4` bytes from the pool at each redraw of the ends of the
// list. LVGL stops in an endless loop when the largest free block is smaller than that buffer.
// The rows of the lists of Scribe do not reach the corners, thus the list does not clip.
lv_obj_t* createList(lv_obj_t* parent);

// A row of a list that shows one text, with an icon of LVGL before the text. `icon` can be null.
// Use it for a list with many rows that stay in the memory, and for a row that has one text and
// one icon. The row is a label, and the icon is the first characters of its text. A row costs about
// 310 bytes of the pool on the host. A row from `lv_list_add_button()` is a button with an image
// and a label, and costs about 800 bytes. The size, the colors, the line under the row, and the
// darker colors under a finger (when the row grows to the sides of the list) are those of a row
// from `lv_list_add_button()`. The text after an icon is one pixel more to the right, and the
// distance grows with the font. The row takes the touch: it sends `LV_EVENT_CLICKED`. The state
// `LV_STATE_CHECKED` shows the color of a selection.
lv_obj_t* createTextRow(lv_obj_t* list, const char* icon, const char* text);

// Get current colors
const Colors& getColors();

// Check if dark theme is active
bool isDark();

// UI scale helpers
void setUiScalePercent(int percent);
int getUiScalePercent();
int scalePx(int base_px);
int fitWidth(int base_px, int margin_px);
int fitHeight(int base_px, int margin_px);

// The width of a button in a row of `count` buttons. The row fits on a narrow display also.
// The distance between two buttons is `rowButtonGap()`.
int rowButtonWidth(int count);
int rowButtonGap();
// The x offset from the center of the screen for the button at position `index` of the row.
// The row is symmetric around the center: the middle button, or the gap between two buttons.
int rowButtonOffset(int index, int count);

// Font helpers
const char* getEditorFontLabelKey(const char* id);
const char* getNextEditorFontId(const char* current_id, int delta);
size_t getEditorFontCount();
const char* getEditorFontIdByIndex(size_t index);
const lv_font_t* getEditorFont(const char* font_id, int size_px);
const lv_font_t* getUIFont(UiFontRole role);
int clampEditorFontSize(int size_px);

// The sizes of the editor fonts, from the smallest to the largest. Each family has each size.
// The list of the setting shows these sizes and no other. An index out of range gives the last
// size.
size_t getEditorFontSizeCount();
int getEditorFontSize(size_t index);

// The size of the fonts that shows a text of `size_px` pixels: the size itself, or the nearest
// size of the fonts.
int nearestEditorFontSize(int size_px);

// The size after one step of the list: the first size above `size_px` for a positive `direction`,
// the last size below it for a negative one. At an end of the list, the step gives that end.
int stepEditorFontSize(int size_px, int direction);

} // namespace Theme
