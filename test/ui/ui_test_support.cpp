#include "ui_test_support.h"
// The values of the configuration of LVGL after lv_conf.h and the defaults of LVGL: each source
// of LVGL sees these macros.
#include "src/lv_conf_internal.h"
// The table of the functions that give the memory of a draw buffer. LVGL 9.4 has no other way to
// see when a temporary buffer does not fit in the pool.
#include "src/draw/lv_draw_buf_private.h"
#include "theme.h"
#include "localization.h"

#include <algorithm>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

// The reader of the device gives the facts of the test (ui_test::deviceFacts()).
DeviceFacts readDeviceFacts() {
    return ui_test::deviceFacts();
}

namespace ui_test {
namespace {

// LVGL draws the screen here: 2 bytes for each pixel (RGB565), as on the device.
std::vector<uint8_t> frame;
// The bytes from the start of a row to the start of the next row in the buffer of LVGL
uint32_t frame_stride = 0;
lv_display_t* display = nullptr;
lv_indev_t* pointer = nullptr;
int pointer_x = 0;
int pointer_y = 0;
bool pointer_down = false;
std::string shots_folder;
DeviceFacts device_facts;

// The facts of a device where everything is on and measured.
DeviceFacts defaultDeviceFacts() {
    DeviceFacts d;
    d.chip_name = "ESP32-P4";
    d.cores = 2;
    d.cpu_mhz = 360;
    d.flash_mb = 16;
    d.internal_free_kb = 300;
    d.internal_total_kb = 768;
    d.internal_largest_kb = 100;
    d.dma_free_kb = 180;
    d.dma_largest_kb = 64;
    d.has_psram = true;
    d.psram_free_kb = 30720;
    d.psram_total_kb = 32768;
    d.psram_largest_kb = 1024;
    d.ui_free_kb = 114;
    d.ui_total_kb = 128;
    d.ui_largest_kb = 6;
    d.uptime_s = 123;
    d.idf_version = "v5.5.2";
    d.soc_available = true;
    d.soc_celsius = 42.5f;
    d.time_iso = "2026-12-22T09:00:00Z";
    d.clock_synced = true;
    d.card_mounted = true;
    d.card_free_mb = 1177;
    d.battery_percent = 77;
    d.battery_charging = true;
    d.battery_measured = true;
    d.battery_cell_voltage = 3.85f;
    d.battery_power_measured = true;
    d.battery_current_ma = -123.0f;
    d.battery_power_mw = -947.1f;
    d.wifi_enabled = true;
    d.wifi_connected = true;
    d.ssid = "net";
    d.ip = "192.168.1.5";
    d.mac = "24:6F:28:AA:BB:CC";
    d.audio_open = true;
    d.imu_ready = true;
    return d;
}

// LVGL calls the function with each area that it drew.
void flush(lv_display_t* disp, const lv_area_t* area, uint8_t* pixels) {
    const int32_t width = lv_display_get_horizontal_resolution(disp);
    const int32_t height = lv_display_get_vertical_resolution(disp);
    const int32_t w = area->x2 - area->x1 + 1;
    for (int32_t row = 0; row < area->y2 - area->y1 + 1; ++row) {
        const int32_t y = area->y1 + row;
        if (y < 0 || y >= height) {
            continue;
        }
        int32_t x = area->x1;
        int32_t count = w;
        if (x < 0) {
            count += x;
            x = 0;
        }
        if (x + count > width) {
            count = width - x;
        }
        if (count <= 0) {
            continue;
        }
        std::memcpy(&frame[(static_cast<size_t>(y) * width + x) * 2],
                    pixels + static_cast<size_t>(row) * frame_stride +
                        static_cast<size_t>(x - area->x1) * 2,
                    static_cast<size_t>(count) * 2);
    }
    lv_display_flush_ready(disp);
}

void readPointer(lv_indev_t* indev, lv_indev_data_t* data) {
    data->point.x = pointer_x;
    data->point.y = pointer_y;
    data->state = pointer_down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

void removeDisplay() {
    if (pointer) {
        lv_indev_delete(pointer);
        pointer = nullptr;
    }
    if (display) {
        lv_display_delete(display);
        display = nullptr;
    }
}

// The function of LVGL that allocates the memory of a draw buffer.
lv_draw_buf_malloc_cb_t lvglDrawBufMalloc = nullptr;
size_t temporary_buffers = 0;
size_t largest_temporary_buffer = 0;

// LVGL asks here for the memory of a temporary layer. No screen of Scribe needs one: LVGL makes
// a temporary layer for an object with a transform, a blend mode, a layer opacity, a bitmap mask,
// or a clip at rounded corners. The layer takes a block of the pool at each redraw of the object,
// and LVGL gives no error and stops in an endless loop when the largest free block is smaller.
// The test remembers each request for `tearDown` of the test. When the pool has no block, the
// test stops here, with the size of the buffer and the state of the pool.
void* checkedDrawBufMalloc(size_t size, lv_color_format_t color_format) {
    ++temporary_buffers;
    largest_temporary_buffer = std::max(largest_temporary_buffer, size);
    void* block = lvglDrawBufMalloc(size, color_format);
    if (block == nullptr) {
        lv_mem_monitor_t monitor;
        lv_mem_monitor(&monitor);
        std::fprintf(stderr,
                     "\nLVGL asked for a temporary buffer of %zu bytes for a draw. The pool of LVGL has"
                     " %u bytes free, and the largest free block is %u bytes. A screen needs less memory,"
                     " The draws of the screens of Scribe need no temporary layer. A list of the"
                     " interface comes from Theme::createList(), and no object has a transform, a"
                     " blend mode, a layer opacity, a bitmap mask, or a clip at rounded corners."
                     " See DOCS.MD section 3.11.\n",
                     size, static_cast<unsigned>(monitor.free_size),
                     static_cast<unsigned>(monitor.free_biggest_size));
        std::fflush(stdout);
        std::fflush(stderr);
        std::abort();
    }
    return block;
}

// A pixel of the frame (RGB565, 2 bytes) as a color with 8 bits for each component. The PPM file
// of `shot()` has the same numbers.
lv_color_t frameColor(int32_t x, int32_t y, int32_t width) {
    const uint16_t pixel_value = static_cast<uint16_t>(
        frame[(static_cast<size_t>(y) * width + x) * 2] |
        (frame[(static_cast<size_t>(y) * width + x) * 2 + 1] << 8));
    lv_color_t color;
    color.red = static_cast<uint8_t>(((pixel_value >> 11) & 31) * 255 / 31);
    color.green = static_cast<uint8_t>(((pixel_value >> 5) & 63) * 255 / 63);
    color.blue = static_cast<uint8_t>((pixel_value & 31) * 255 / 31);
    return color;
}

}  // namespace

void begin(int width, int height, const char* theme_id) {
    removeDisplay();

    if (!lv_is_initialized()) {
        lv_init();
        lv_draw_buf_handlers_t* handlers = lv_draw_buf_get_handlers();
        lvglDrawBufMalloc = handlers->buf_malloc_cb;
        handlers->buf_malloc_cb = checkedDrawBufMalloc;
    }
    Strings::getInstance().init(nullptr, nullptr);

    display = lv_display_create(width, height);
    // The buffer is the complete image: the test reads it after each change.
    frame.resize(static_cast<size_t>(width) * height * 2, 0);
    const size_t bytes = frame.size();
    void* buffer = std::aligned_alloc(64, ((bytes + 63) / 64) * 64);
    lv_display_set_buffers(display, buffer, nullptr, bytes, LV_DISPLAY_RENDER_MODE_DIRECT);
    lv_display_set_flush_cb(display, flush);
    frame_stride = lv_draw_buf_width_to_stride(width, LV_COLOR_FORMAT_RGB565);

    pointer = lv_indev_create();
    lv_indev_set_type(pointer, LV_INDEV_TYPE_POINTER);
    lv_indev_set_display(pointer, display);
    lv_indev_set_read_cb(pointer, readPointer);
    pointer_down = false;

    if (const char* folder = std::getenv("SCRIBE_UI_SHOTS")) {
        shots_folder = folder;
    }

    // A test can change the facts of the device: the next test starts with the default facts.
    device_facts = defaultDeviceFacts();
    // A test can change the scale of the interface: the next test starts at the default.
    Theme::setUiScalePercent(Theme::UI_SCALE_DEFAULT);
    Theme::applyTheme(theme_id);
    runFor(1);
}

void end() {
    removeDisplay();
    temporary_buffers = 0;
    largest_temporary_buffer = 0;
}

TemporaryBuffers temporaryBuffers() {
    TemporaryBuffers result;
    result.count = temporary_buffers;
    result.largest = largest_temporary_buffer;
    return result;
}

void runFor(int ms) {
    // The timers of LVGL read the clock of LVGL. The test gives the time.
    for (int t = 0; t < ms; t += 5) {
        lv_tick_inc(5);
        lv_timer_handler();
    }
}

lv_indev_t* touchPointer() {
    return pointer;
}

void pointerDown(int x, int y) {
    pointer_x = x;
    pointer_y = y;
    pointer_down = true;
}

void pointerMove(int x, int y) {
    pointer_x = x;
    pointer_y = y;
}

void pointerUp() {
    pointer_down = false;
}

void tap(int x, int y) {
    pointerDown(x, y);
    // The timer of the pointer reads it after LV_DEF_REFR_PERIOD, then it sends the events
    runFor(100);
    pointerUp();
    runFor(100);
}

void hold(int x, int y, int ms) {
    pointerDown(x, y);
    runFor(ms);
    pointerUp();
    runFor(100);
}

void center(lv_obj_t* obj, int& x, int& y) {
    lv_area_t area;
    lv_obj_get_coords(obj, &area);
    x = (area.x1 + area.x2) / 2;
    y = (area.y1 + area.y2) / 2;
}

Pool pool() {
    lv_mem_monitor_t monitor;
    lv_mem_monitor(&monitor);
    Pool result;
    result.capacity = LV_MEM_SIZE;
    result.total = monitor.total_size;
    result.free = monitor.free_size;
    result.largest_free = monitor.free_biggest_size;
    result.used = monitor.total_size - monitor.free_size;
    result.max_used = monitor.max_used;
    return result;
}

const char* text(lv_obj_t* label) {
    return lv_label_get_text(label);
}

DeviceFacts& deviceFacts() {
    return device_facts;
}

bool configValue(const char* name, long& value) {
    // The macros of lv_conf.h, and the values that LVGL gives them. A value of sdkconfig.defaults
    // (CONFIG_LV_...) that is not here makes a test fail: add it here and to lv_conf.h.
    struct Entry {
        const char* name;
        long value;
    };
    static const Entry entries[] = {
        {"COLOR_DEPTH", LV_COLOR_DEPTH},
        {"USE_STDLIB_MALLOC", LV_USE_STDLIB_MALLOC},
        {"USE_STDLIB_STRING", LV_USE_STDLIB_STRING},
        {"USE_STDLIB_SPRINTF", LV_USE_STDLIB_SPRINTF},
        {"MEM_SIZE_KILOBYTES", LV_MEM_SIZE / 1024},
        {"DEF_REFR_PERIOD", LV_DEF_REFR_PERIOD},
        {"DPI_DEF", LV_DPI_DEF},
        {"USE_OS", LV_USE_OS},
        {"USE_DRAW_SW", LV_USE_DRAW_SW},
        {"DRAW_SW_COMPLEX", LV_DRAW_SW_COMPLEX},
        {"DRAW_SW_DRAW_UNIT_CNT", LV_DRAW_SW_DRAW_UNIT_CNT},
        {"USE_FONT_COMPRESSED", LV_USE_FONT_COMPRESSED},
        {"FONT_MONTSERRAT_12", LV_FONT_MONTSERRAT_12},
        {"FONT_MONTSERRAT_14", LV_FONT_MONTSERRAT_14},
        {"FONT_MONTSERRAT_16", LV_FONT_MONTSERRAT_16},
        {"FONT_MONTSERRAT_18", LV_FONT_MONTSERRAT_18},
        {"FONT_MONTSERRAT_20", LV_FONT_MONTSERRAT_20},
        {"FONT_MONTSERRAT_22", LV_FONT_MONTSERRAT_22},
        {"FONT_MONTSERRAT_24", LV_FONT_MONTSERRAT_24},
        {"FONT_MONTSERRAT_26", LV_FONT_MONTSERRAT_26},
        {"FONT_MONTSERRAT_28", LV_FONT_MONTSERRAT_28},
        {"CACHE_DEF_SIZE", LV_CACHE_DEF_SIZE},
        {"TXT_ENC", LV_TXT_ENC},
        {"USE_THEME_DEFAULT", LV_USE_THEME_DEFAULT},
        {"USE_THEME_SIMPLE", LV_USE_THEME_SIMPLE},
        {"USE_MATRIX", LV_USE_MATRIX},
        {"USE_FLOAT", LV_USE_FLOAT},
        {"USE_LOG", LV_USE_LOG},
        {"USE_ASSERT_NULL", LV_USE_ASSERT_NULL},
        {"USE_ASSERT_MALLOC", LV_USE_ASSERT_MALLOC},
        {"DRAW_BUF_STRIDE_ALIGN", LV_DRAW_BUF_STRIDE_ALIGN},
        {"DRAW_BUF_ALIGN", LV_DRAW_BUF_ALIGN},
        {"DRAW_LAYER_SIMPLE_BUF_SIZE", LV_DRAW_LAYER_SIMPLE_BUF_SIZE},
        {"DRAW_LAYER_MAX_MEMORY", LV_DRAW_LAYER_MAX_MEMORY},
        {"DRAW_SW_I1_LUM_THRESHOLD", LV_DRAW_SW_I1_LUM_THRESHOLD},
        {"DRAW_SW_SHADOW_CACHE_SIZE", LV_DRAW_SW_SHADOW_CACHE_SIZE},
        {"DRAW_SW_CIRCLE_CACHE_SIZE", LV_DRAW_SW_CIRCLE_CACHE_SIZE},
        {"USE_DRAW_SW_ASM", LV_USE_DRAW_SW_ASM},
        {"IMAGE_HEADER_CACHE_DEF_CNT", LV_IMAGE_HEADER_CACHE_DEF_CNT},
        {"GRADIENT_MAX_STOPS", LV_GRADIENT_MAX_STOPS},
        {"COLOR_MIX_ROUND_OFS", LV_COLOR_MIX_ROUND_OFS},
        {"ATTRIBUTE_MEM_ALIGN_SIZE", LV_ATTRIBUTE_MEM_ALIGN_SIZE},
        {"TXT_LINE_BREAK_LONG_LEN", LV_TXT_LINE_BREAK_LONG_LEN},
        {"LABEL_WAIT_CHAR_COUNT", LV_LABEL_WAIT_CHAR_COUNT},
        {"SPAN_SNIPPET_STACK_SIZE", LV_SPAN_SNIPPET_STACK_SIZE},
        {"TEXTAREA_DEF_PWD_SHOW_TIME", LV_TEXTAREA_DEF_PWD_SHOW_TIME},
        {"THEME_DEFAULT_TRANSITION_TIME", LV_THEME_DEFAULT_TRANSITION_TIME},
        {"FS_DEFAULT_DRIVER_LETTER", LV_FS_DEFAULT_DRIVER_LETTER},
        // The pool of the device does not grow. On the host, the pool of LVGL never grows.
        {"MEM_POOL_EXPAND_SIZE_KILOBYTES", 0},
    };
    for (const Entry& entry : entries) {
        if (std::strcmp(entry.name, name) == 0) {
            value = entry.value;
            return true;
        }
    }
    return false;
}

namespace {

void printObject(lv_obj_t* obj, int depth) {
    lv_area_t area;
    lv_obj_get_coords(obj, &area);
    std::printf("%*sobj %d,%d..%d,%d (%dx%d) scroll %d,%d%s%s\n", depth * 2, "", area.x1, area.y1,
                area.x2, area.y2,
                static_cast<int>(area.x2 - area.x1 + 1), static_cast<int>(area.y2 - area.y1 + 1),
                static_cast<int>(lv_obj_get_scroll_x(obj)), static_cast<int>(lv_obj_get_scroll_y(obj)),
                lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN) ? " hidden" : "",
                lv_obj_has_flag(obj, LV_OBJ_FLAG_SCROLLABLE) ? " scrollable" : "");
    const uint32_t count = lv_obj_get_child_count(obj);
    for (uint32_t i = 0; i < count; ++i) {
        printObject(lv_obj_get_child(obj, i), depth + 1);
    }
}

}  // namespace

void printTree(lv_obj_t* root) {
    lv_obj_update_layout(root);
    printObject(root, 0);
}

std::vector<lv_color_t> pixels(const lv_area_t& area) {
    lv_obj_invalidate(lv_screen_active());
    lv_refr_now(nullptr);
    const int32_t width = lv_display_get_horizontal_resolution(display);
    const int32_t height = lv_display_get_vertical_resolution(display);
    const int32_t columns = area.x2 - area.x1 + 1;
    const int32_t lines = area.y2 - area.y1 + 1;
    std::vector<lv_color_t> colors(static_cast<size_t>(columns) * static_cast<size_t>(lines));
    for (int32_t line = 0; line < lines; ++line) {
        const int32_t y = area.y1 + line;
        for (int32_t column = 0; column < columns; ++column) {
            const int32_t x = area.x1 + column;
            if (x < 0 || y < 0 || x >= width || y >= height) {
                continue;
            }
            colors[static_cast<size_t>(line) * columns + column] = frameColor(x, y, width);
        }
    }
    return colors;
}

lv_color_t pixel(int x, int y) {
    return pixels(lv_area_t{x, y, x, y})[0];
}

void shot(const char* name) {
    lv_obj_invalidate(lv_screen_active());
    lv_refr_now(nullptr);
    // SCRIBE_UI_TREE=1 prints the objects of the screen and of the top layer with their
    // coordinates.
    if (std::getenv("SCRIBE_UI_TREE")) {
        std::printf("--- %s\n", name);
        printTree(lv_screen_active());
        if (lv_obj_get_child_count(lv_layer_top()) > 0) {
            printTree(lv_layer_top());
        }
    }
    if (shots_folder.empty()) {
        return;
    }
    const int32_t width = lv_display_get_horizontal_resolution(display);
    const int32_t height = lv_display_get_vertical_resolution(display);
    const std::string path = shots_folder + "/" + name + ".ppm";
    FILE* file = std::fopen(path.c_str(), "wb");
    if (!file) {
        std::fprintf(stderr, "ui_test: cannot write %s\n", path.c_str());
        return;
    }
    std::fprintf(file, "P6\n%d %d\n255\n", width, height);
    std::vector<uint8_t> row(static_cast<size_t>(width) * 3);
    for (int32_t y = 0; y < height; ++y) {
        for (int32_t x = 0; x < width; ++x) {
            const uint16_t pixel = static_cast<uint16_t>(
                frame[(static_cast<size_t>(y) * width + x) * 2] |
                (frame[(static_cast<size_t>(y) * width + x) * 2 + 1] << 8));
            row[x * 3] = static_cast<uint8_t>(((pixel >> 11) & 31) * 255 / 31);
            row[x * 3 + 1] = static_cast<uint8_t>(((pixel >> 5) & 63) * 255 / 63);
            row[x * 3 + 2] = static_cast<uint8_t>((pixel & 31) * 255 / 31);
        }
        std::fwrite(row.data(), 1, row.size(), file);
    }
    std::fclose(file);
}

}  // namespace ui_test
