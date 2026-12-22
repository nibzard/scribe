// The support of the tests of the screens on the host.
//
// The screens of the firmware run on the LVGL of the device build, without a display. LVGL
// draws in the memory, and the test reads the image. A pointer stands in for the touch screen.
// The configuration of LVGL is in lv_conf.h: the widgets, the fonts and the memory limit (128
// KiB for the objects) are those of the device.
#pragma once

#include <lvgl.h>
#include <cstddef>
#include <vector>

#include "diagnostics_facts.h"

// The reader of the facts of the device (components/scribe_services/diagnostics_facts.h). The
// tests of the screens stand in for it: a screen shows what the reader gives.
DeviceFacts readDeviceFacts();

namespace ui_test {

// The size of the display of the device in landscape, and the size of the simulator.
constexpr int kDeviceWidth = 1280;
constexpr int kDeviceHeight = 720;
constexpr int kSimulatorWidth = 320;
constexpr int kSimulatorHeight = 240;

// LVGL, the strings, the theme and one display of the given size. A call removes the display
// and the objects of the call before. Call it in setUp().
void begin(int width = kDeviceWidth, int height = kDeviceHeight, const char* theme_id = "dracula");

// Removes the display and each object on it. Call it in tearDown().
void end();

// Runs the timers of LVGL for the time: the pointer, the animations and the drawing.
void runFor(int ms);

// The pointer that stands in for the touch screen. A test adds an event callback to it, as the
// app does for a long press.
lv_indev_t* touchPointer();

// The pointer goes down at the point. It stays down until `pointerUp`.
void pointerDown(int x, int y);
// The pointer goes to the point. A pointer that is down drags.
void pointerMove(int x, int y);
// The pointer goes up. A tap sends the click here.
void pointerUp();
// A tap at the point.
void tap(int x, int y);
// The pointer stays down for the time at the point, then goes up.
void hold(int x, int y, int ms);

// The center of an object, in the coordinates of the screen.
void center(lv_obj_t* obj, int& x, int& y);

// The state of the pool of LVGL. The objects of every screen come from this pool. When it is
// full, the device stops in an assert.
struct Pool {
    // The size that the configuration gives (LV_MEM_SIZE). `total` is a little smaller: LVGL
    // does not count the last block and the headers.
    size_t capacity = 0;
    size_t total = 0;
    size_t free = 0;
    size_t largest_free = 0;
    size_t used = 0;
    size_t max_used = 0;
};
Pool pool();

// The temporary buffers that the draws since the last `end()` asked from LVGL. No screen of Scribe
// needs one. A screen that asks makes a temporary layer: a list that clips its children at rounded
// corners, or an object with a transform, a blend mode, a layer opacity or a bitmap mask. The layer
// takes a block of the pool at each redraw, and LVGL stops in an endless loop when the pool has no
// block that is large enough. `end()` puts the numbers back to zero.
struct TemporaryBuffers {
    size_t count = 0;
    size_t largest = 0;
};
TemporaryBuffers temporaryBuffers();

// The text of a label.
const char* text(lv_obj_t* label);

// The facts that `readDeviceFacts()` gives. Change them before a screen reads them. `begin()`
// gives the facts of a device where everything is on.
DeviceFacts& deviceFacts();

// A value of the configuration of LVGL: `name` is the macro of lv_conf.h without "LV_"
// (for example "MEM_SIZE_KILOBYTES"). The function returns false when the name is not in its
// table (see ui_test_support.cpp).
bool configValue(const char* name, long& value);

// Prints the objects of the tree with their coordinates, for a test that needs them.
void printTree(lv_obj_t* root);

// The colors of the pixels of the area, row by row, in the coordinates of the screen. The function
// draws the screen first. A pixel outside the screen is black.
std::vector<lv_color_t> pixels(const lv_area_t& area);

// The color of a pixel of the screen, in the coordinates of the screen. The function draws the
// screen first.
lv_color_t pixel(int x, int y);

// Writes the image of the screen to `<SCRIBE_UI_SHOTS>/<name>.ppm` when the variable
// SCRIBE_UI_SHOTS has the path of a folder. The file is a PPM image. Convert it to see it:
// `magick name.ppm name.png`. Without the variable, the function draws and does nothing else.
void shot(const char* name);

}  // namespace ui_test
