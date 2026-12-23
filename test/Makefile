# Makefile for host-based unit tests
# Compiles Scribe component tests as standalone Linux binaries.
# ESP-IDF supplies the Unity test framework and the cJSON parser.
#
#   make            Build the test programs
#   make run        Build and run all the tests
#   make ui         Build and run the tests of the screens (they need the LVGL of the build)
#   make clean      Remove the test programs

IDF_PATH ?= $(HOME)/esp/esp-idf
COMPONENTS = ../components
EDITOR_DIR = $(COMPONENTS)/scribe_editor
INPUT_DIR = $(COMPONENTS)/scribe_input
UTILS_DIR = $(COMPONENTS)/scribe_utils
SERVICES_DIR = $(COMPONENTS)/scribe_services
STORAGE_DIR = $(COMPONENTS)/scribe_storage
EXPORT_DIR = $(COMPONENTS)/scribe_export
HW_DIR = $(COMPONENTS)/scribe_hw
MAIN_DIR = ../main
UNITY_DIR = $(IDF_PATH)/components/unity/unity/src
UNITY_SRC = $(UNITY_DIR)/unity.c
UNITY_OBJ = unity.o
CJSON_SRC = $(IDF_PATH)/components/json/cJSON/cJSON.c
CJSON_OBJ = cJSON.o

CXX = g++
CXXFLAGS = -std=c++17 -g -O1 -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers \
                      -I$(EDITOR_DIR) -I$(INPUT_DIR) -I$(UTILS_DIR) -I$(SERVICES_DIR) -I$(UNITY_DIR) -I.

EDITOR_SRCS = $(EDITOR_DIR)/piece_table.cpp $(EDITOR_DIR)/undo_stack.cpp
EDITOR_CORE_SRCS = $(EDITOR_SRCS) $(EDITOR_DIR)/editor_core.cpp $(EDITOR_DIR)/selection.cpp \
                   $(EDITOR_DIR)/line_layout.cpp

INPUT_SRCS = $(INPUT_DIR)/key_event.cpp $(INPUT_DIR)/keymap.cpp \
              $(INPUT_DIR)/key_report_tracker.cpp $(INPUT_DIR)/key_repeater.cpp \
              $(INPUT_DIR)/key_pipeline.cpp $(INPUT_DIR)/keybinding.cpp

# The storage tests run the storage code of the device on a card that is a folder under /tmp
# (SCRIBE_BASE_PATH). The headers in host/ stand in for the ESP-IDF headers, and fat_card.cpp
# puts hooks in the file table for the faults of a card.
HOST_DIR = host
HOST_STORAGE_SRCS = $(STORAGE_DIR)/file_utils.cpp $(STORAGE_DIR)/autosave.cpp \
                    $(STORAGE_DIR)/recovery.cpp $(STORAGE_DIR)/session_state.cpp \
                    $(STORAGE_DIR)/settings_store.cpp $(STORAGE_DIR)/project_library.cpp \
                    $(EDITOR_DIR)/piece_table.cpp $(HOST_DIR)/host_stubs.cpp \
                    $(HOST_DIR)/storage_manager_stub.cpp $(HOST_DIR)/fat_card.cpp \
                    $(CJSON_OBJ)
STORAGE_FLAGS = -I$(STORAGE_DIR) -I$(HOST_DIR) -I$(IDF_PATH)/components/json/cJSON \
                -DSCRIBE_BASE_PATH='"/tmp/scribe-host-test/Scribe"'

TESTS = test_piece_table test_undo_stack test_editor_core test_line_layout test_editor_agreement \
        test_keymap test_key_report_tracker test_ble_hid test_key_pipeline test_keyboard_host \
        test_keybinding \
        test_send_text test_fonts test_wifi_policy test_backlight_policy test_backup_queue \
        test_ai_context \
        test_ai_request test_save_coordinator test_diagnostics_report \
        test_storage_request test_ina226 \
        test_file_utils test_storage_recovery test_storage_metadata

.PHONY: all run clean benchmark $(TESTS)

all: $(TESTS)

# The object files that the link lines name. They are not in the prerequisites of a rule,
# thus they are not in `$^`.
$(TESTS): | $(UNITY_OBJ)

test_piece_table: test_piece_table.cpp $(EDITOR_SRCS)
	$(CXX) $(CXXFLAGS) -DTEST_PIECE_TABLE -o $@ $^ $(UNITY_OBJ)

test_undo_stack: test_undo_stack.cpp $(EDITOR_SRCS)
	$(CXX) $(CXXFLAGS) -DTEST_UNDO_STACK -o $@ $^ $(UNITY_OBJ)

test_editor_core: test_editor_core.cpp $(EDITOR_CORE_SRCS)
	$(CXX) $(CXXFLAGS) -DTEST_EDITOR_CORE -o $@ $^ $(UNITY_OBJ)

test_line_layout: test_line_layout.cpp $(EDITOR_DIR)/line_layout.cpp
	$(CXX) $(CXXFLAGS) -DTEST_LINE_LAYOUT -o $@ $^ $(UNITY_OBJ)

# test_editor_agreement makes random edits. A thread of the test makes the text of snapshots,
# thus the program needs the thread library of the host. Set SCRIBE_AGREEMENT_SEED to the
# number of a seed to run that seed only.
test_editor_agreement: test_editor_agreement.cpp $(EDITOR_CORE_SRCS)
	$(CXX) $(CXXFLAGS) -pthread -o $@ $^ $(UNITY_OBJ)

# test_keymap reads the defaults of the settings file: the default layout and the number of the
# layouts are the same in the key map and in the settings.
test_keymap: test_keymap.cpp $(INPUT_SRCS)
	$(CXX) $(CXXFLAGS) -I$(STORAGE_DIR) -I$(HOST_DIR) -o $@ $^ $(UNITY_OBJ)

test_key_report_tracker: test_key_report_tracker.cpp $(INPUT_DIR)/key_report_tracker.cpp \
                          $(INPUT_DIR)/key_repeater.cpp
	$(CXX) $(CXXFLAGS) -o $@ $^ $(UNITY_OBJ)

test_ble_hid: test_ble_hid.cpp $(INPUT_SRCS)
	$(CXX) $(CXXFLAGS) -o $@ $^ $(UNITY_OBJ)

test_key_pipeline: test_key_pipeline.cpp $(INPUT_SRCS)
	$(CXX) $(CXXFLAGS) -o $@ $^ $(UNITY_OBJ)

# test_keyboard_host runs the two tasks of the USB keyboard host step by step on a fake USB
# host library and a fake clock. The headers in host/ stand in for the FreeRTOS, timer, and
# USB headers of ESP-IDF.
test_keyboard_host: test_keyboard_host.cpp $(INPUT_DIR)/keyboard_host.cpp $(INPUT_SRCS) \
                     $(HOST_DIR)/host_stubs.cpp
	$(CXX) $(CXXFLAGS) -I$(HOST_DIR) -pthread -o $@ $^ $(UNITY_OBJ)

test_keybinding: test_keybinding.cpp $(INPUT_DIR)/keybinding.cpp $(INPUT_DIR)/key_event.cpp
	$(CXX) $(CXXFLAGS) -o $@ $^ $(UNITY_OBJ)

# test_send_text runs the loop of "Send to Computer" on a fake of the device that types. The
# loop has no I/O: `SendToComputer` gives it the keys through USB.
test_send_text: test_send_text.cpp $(EXPORT_DIR)/send_text.cpp $(INPUT_DIR)/keymap.cpp \
                $(INPUT_DIR)/key_event.cpp
	$(CXX) $(CXXFLAGS) -I$(EXPORT_DIR) -o $@ $^ $(UNITY_OBJ)

# test_fonts reads files of the repository when it runs: the sources of the keyboard layouts and
# the generated fonts. SCRIBE_ROOT is the root of the repository.
test_fonts: test_fonts.cpp
	$(CXX) $(CXXFLAGS) -DSCRIBE_ROOT='"$(abspath ..)"' -o $@ $< $(UNITY_OBJ)

# test_wifi_policy builds the policy of the WiFi connection, which has no I/O.
test_wifi_policy: test_wifi_policy.cpp $(SERVICES_DIR)/wifi_policy.cpp
	$(CXX) $(CXXFLAGS) -o $@ $^ $(UNITY_OBJ)

# test_backlight_policy builds the levels of Dim and Doze: the backlight after a time without
# input. The policy has no I/O.
test_backlight_policy: test_backlight_policy.cpp $(SERVICES_DIR)/backlight_policy.cpp
	$(CXX) $(CXXFLAGS) -o $@ $^ $(UNITY_OBJ)

# test_backup_queue builds the queue of the cloud backup, which has no I/O. The tests play the
# task of the backup and GitHub: they give the time and the result of each upload.
test_backup_queue: test_backup_queue.cpp $(SERVICES_DIR)/backup_queue.cpp
	$(CXX) $(CXXFLAGS) -o $@ $^ $(UNITY_OBJ)

# test_save_coordinator builds the decisions of the save logic of the app, which has no I/O.
test_save_coordinator: test_save_coordinator.cpp $(MAIN_DIR)/save_coordinator.cpp
	$(CXX) $(CXXFLAGS) -I$(MAIN_DIR) -o $@ $^ $(UNITY_OBJ)

# test_diagnostics_report builds the text of the diagnostics report, which has no I/O.
test_diagnostics_report: test_diagnostics_report.cpp $(MAIN_DIR)/diagnostics_text.cpp
	$(CXX) $(CXXFLAGS) -I$(MAIN_DIR) -o $@ $^ $(UNITY_OBJ)

# test_storage_request builds the types of the requests of the storage task and the numbers in
# the results, which have no I/O. The UI task and the storage task agree on them.
test_storage_request: test_storage_request.cpp $(MAIN_DIR)/storage_request.cpp \
                       $(EDITOR_DIR)/piece_table.cpp
	$(CXX) $(CXXFLAGS) -I$(MAIN_DIR) -o $@ $^ $(UNITY_OBJ)

# test_ina226 runs the driver of the battery monitor on a fake I2C bus. The headers in host/ stand
# in for the I2C and GPIO headers of ESP-IDF.
test_ina226: test_ina226.cpp $(HW_DIR)/tab5_i2c.cpp $(HW_DIR)/tab5_ina226.cpp
	$(CXX) $(CXXFLAGS) -I$(HW_DIR) -I$(HOST_DIR) -o $@ $^ $(UNITY_OBJ)

$(UNITY_OBJ): $(UNITY_SRC)
	$(CC) -std=c11 -O1 -c -o $@ $<

$(CJSON_OBJ): $(CJSON_SRC)
	$(CC) -std=c11 -O1 -c -o $@ $<

test_ai_context: test_ai_context.cpp
	$(CXX) $(CXXFLAGS) -o $@ $^ $(UNITY_OBJ)

# test_ai_request reads the number of the AI request from a thread, as the task of the request
# does on the device.
test_ai_request: test_ai_request.cpp
	$(CXX) $(CXXFLAGS) -pthread -o $@ $^ $(UNITY_OBJ)

test_file_utils: test_file_utils.cpp ../components/scribe_export/export_sd.cpp $(HOST_STORAGE_SRCS)
	$(CXX) $(CXXFLAGS) $(STORAGE_FLAGS) -o $@ $^ $(UNITY_OBJ)

test_storage_recovery: test_storage_recovery.cpp $(HOST_STORAGE_SRCS)
	$(CXX) $(CXXFLAGS) $(STORAGE_FLAGS) -o $@ $^ $(UNITY_OBJ)

test_storage_metadata: test_storage_metadata.cpp $(HOST_STORAGE_SRCS)
	$(CXX) $(CXXFLAGS) $(STORAGE_FLAGS) -o $@ $^ $(UNITY_OBJ)

run: all
	@status=0; for test in $(TESTS); do echo "== $$test"; ./$$test || status=1; done; exit $$status

# The tests of the screens (test_ui_screens) run the screens of the firmware on the LVGL of the
# device build, without a display: LVGL draws in the memory, and a pointer stands in for the
# touch screen (ui/ui_test_support.h). The configuration of LVGL is in ui/lv_conf.h.
#
# The target needs the LVGL of the component manager (managed_components/lvgl__lvgl), which is
# in the tree after `idf.py reconfigure`. `all` and `run` do not build these tests: they need
# that directory, and the tests of the CI have only the sources of the repository. Give another
# directory with LVGL_DIR.
#
#   make -C test ui              Build and run the tests of the screens
#   SCRIBE_UI_SHOTS=/tmp/shots make -C test ui     Also write an image of some screens
#   make -C test ui LVGL_DIR=<path to a checkout of LVGL v9.4.0>
ROOT_DIR := $(abspath ..)
LVGL_DIR ?= $(ROOT_DIR)/managed_components/lvgl__lvgl
UI_DIR = ui
UI_BUILD = build-ui
UI_PROGRAM = test_ui_screens
# The sources of a checkout of LVGL have no lv_version.h. The build of the firmware makes it
# from lv_version.h.in. The target makes it in the build directory of the tests then.
UI_VERSION_DIR = $(UI_BUILD)/lvgl-version
UI_CFLAGS = -std=gnu11 -O1 -w -DLV_CONF_INCLUDE_SIMPLE -I$(UI_DIR) -I$(UI_VERSION_DIR) \
            -I$(LVGL_DIR) -I$(LVGL_DIR)/src
UI_CXXFLAGS = $(CXXFLAGS) -I$(UI_DIR) -I$(UI_VERSION_DIR) -I$(LVGL_DIR) -I$(LVGL_DIR)/src \
              -I$(STORAGE_DIR) -I$(HOST_DIR) \
              -I$(IDF_PATH)/components/json/cJSON -I$(COMPONENTS)/scribe_ui \
              -I$(COMPONENTS)/scribe_ui/theme -I$(COMPONENTS)/scribe_ui/ui_screens \
              -DSCRIBE_ROOT='"$(ROOT_DIR)"'

# The screens that need no device service. The Diagnostics screen reads the facts of the device
# through `readDeviceFacts()`: ui_test_support gives its own facts. The other screens (Wi-Fi,
# backup, and so on) include the headers of the services.
UI_SCREEN_NAMES = confirm_dialog dialog_power_off screen_advanced screen_ai_prompt screen_diagnostics \
                  screen_editor screen_export screen_find screen_first_run screen_help screen_menu \
                  screen_new_project screen_projects screen_recovery screen_settings \
                  screen_usb_storage
UI_SCREENS = $(addsuffix .cpp,$(addprefix $(COMPONENTS)/scribe_ui/ui_screens/,$(UI_SCREEN_NAMES)))
UI_DIR_SOURCES = $(COMPONENTS)/scribe_ui/key_input.cpp $(COMPONENTS)/scribe_ui/ui_dialog.cpp \
                 $(COMPONENTS)/scribe_ui/theme/theme.cpp $(COMPONENTS)/scribe_ui/theme/fonts.cpp \
                 $(COMPONENTS)/scribe_ui/widgets/toast.cpp \
                 $(COMPONENTS)/scribe_ui/widgets/text_view.cpp
UI_SRCS = $(UI_SCREENS) $(UI_DIR_SOURCES) $(UTILS_DIR)/strings.cpp $(INPUT_DIR)/key_event.cpp \
          $(INPUT_DIR)/keymap.cpp $(EDITOR_CORE_SRCS) $(HOST_DIR)/host_stubs.cpp
# The path of each object keeps the directory of its source: two sources with one name do
# not write to one file.
UI_OWN_OBJS = $(patsubst ../%.cpp,$(UI_BUILD)/own/%.o,$(UI_SRCS)) $(UI_BUILD)/own/embedded.o

UI_LVGL_SRCS = $(shell find $(LVGL_DIR)/src -name '*.c' 2>/dev/null)
UI_FONT_SRCS = $(wildcard $(COMPONENTS)/scribe_ui/theme/generated/*.c)
UI_LVGL_OBJS = $(patsubst $(LVGL_DIR)/src/%.c,$(UI_BUILD)/lvgl/%.o,$(UI_LVGL_SRCS))
UI_FONT_OBJS = $(patsubst $(COMPONENTS)/scribe_ui/theme/generated/%.c,$(UI_BUILD)/fonts/%.o,$(UI_FONT_SRCS))

.PHONY: ui check-lvgl

ui: check-lvgl $(UI_PROGRAM)
	./$(UI_PROGRAM)

check-lvgl:
	@test -f "$(LVGL_DIR)/lvgl.h" || { \
	    echo "LVGL is not in $(LVGL_DIR)."; \
	    echo "Run 'idf.py reconfigure' in the root of the repository, or give the directory: make ui LVGL_DIR=<path>"; \
	    exit 1; }
	@test -f "$(LVGL_DIR)/lv_version.h" || test -f "$(LVGL_DIR)/lv_version.h.in" || { \
	    echo "$(LVGL_DIR) has no lv_version.h and no lv_version.h.in: it is not LVGL."; \
	    exit 1; }

# Each source reads lvgl.h, and lvgl.h reads lv_version.h. The build of the firmware makes that
# header from lv_version.h.in; the component manager puts it in the tree. A checkout of the
# sources has the template only (on a branch): the target makes the header before the first
# object.
ifneq ($(wildcard $(LVGL_DIR)/lv_version.h),)
UI_LVGL_EXTRA_PREREQ :=
else
UI_LVGL_EXTRA_PREREQ := $(UI_VERSION_DIR)/lv_version.h
endif
$(UI_LVGL_OBJS) $(UI_FONT_OBJS) $(UI_OWN_OBJS) $(UI_BUILD)/own/test_ui_screens.o \
$(UI_BUILD)/own/ui_test_support.o: $(UI_LVGL_EXTRA_PREREQ)

# The version of LVGL v9.4.0, the version of dependencies.lock, for a checkout of the sources.
$(UI_VERSION_DIR)/lv_version.h: $(LVGL_DIR)/lv_version.h.in
	@mkdir -p $(@D)
	sed -e 's/@LVGL_VERSION_MAJOR@/9/' -e 's/@LVGL_VERSION_MINOR@/4/' \
	    -e 's/@LVGL_VERSION_PATCH@/0/' -e 's/@LVGL_VERSION_INFO@//' $< > $@

$(UI_PROGRAM): $(UI_BUILD)/own/test_ui_screens.o $(UI_BUILD)/own/ui_test_support.o $(UI_OWN_OBJS) \
                $(UI_FONT_OBJS) $(UI_LVGL_OBJS) $(UNITY_OBJ) $(CJSON_OBJ)
	$(CXX) $(UI_CXXFLAGS) -o $@ $^ -lm

# LVGL and the generated fonts are not sources of the repository: the build shows no warning
# of them. A change of ui/lv_conf.h builds LVGL and the screens again.
$(UI_BUILD)/lvgl/%.o: $(LVGL_DIR)/src/%.c $(UI_DIR)/lv_conf.h
	@mkdir -p $(@D)
	$(CC) $(UI_CFLAGS) -c -o $@ $<

$(UI_BUILD)/fonts/%.o: $(COMPONENTS)/scribe_ui/theme/generated/%.c $(UI_DIR)/lv_conf.h
	@mkdir -p $(@D)
	$(CC) $(UI_CFLAGS) -c -o $@ $<

$(UI_BUILD)/own/%.o: ../%.cpp $(UI_DIR)/lv_conf.h
	@mkdir -p $(@D)
	$(CXX) $(UI_CXXFLAGS) -c -o $@ $<

# The test and its support are in this directory, the sources of the firmware are in the root.
$(UI_BUILD)/own/test_ui_screens.o: test_ui_screens.cpp $(UI_DIR)/lv_conf.h
	@mkdir -p $(@D)
	$(CXX) $(UI_CXXFLAGS) -c -o $@ $<

$(UI_BUILD)/own/ui_test_support.o: $(UI_DIR)/ui_test_support.cpp $(UI_DIR)/lv_conf.h
	@mkdir -p $(@D)
	$(CXX) $(UI_CXXFLAGS) -c -o $@ $<

# The strings of the user interface, with the names of the build of the firmware.
$(UI_BUILD)/own/embedded.o: $(UI_DIR)/embedded.S $(ROOT_DIR)/assets/strings/en.json
	@mkdir -p $(@D)
	$(CC) -c -o $@ $< -I$(ROOT_DIR)/assets/strings

benchmark: bench_editor.cpp $(EDITOR_CORE_SRCS)
	$(CXX) $(CXXFLAGS) -O2 -o test_bench_editor $^
	./test_bench_editor

clean:
	rm -f test_bench_editor $(TESTS) $(UNITY_OBJ) $(CJSON_OBJ)
	rm -rf $(UI_BUILD) $(UI_PROGRAM)
