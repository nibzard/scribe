# Makefile for host-based unit tests
# Compiles Scribe component tests as standalone Linux binaries.
# ESP-IDF supplies the Unity test framework and the cJSON parser.
#
#   make            Build the test programs
#   make run        Build and run all the tests
#   make clean      Remove the test programs

IDF_PATH ?= $(HOME)/esp/esp-idf
COMPONENTS = ../components
EDITOR_DIR = $(COMPONENTS)/scribe_editor
INPUT_DIR = $(COMPONENTS)/scribe_input
UTILS_DIR = $(COMPONENTS)/scribe_utils
SERVICES_DIR = $(COMPONENTS)/scribe_services
STORAGE_DIR = $(COMPONENTS)/scribe_storage
EXPORT_DIR = $(COMPONENTS)/scribe_export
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
        test_keymap test_key_report_tracker test_ble_hid test_key_pipeline test_keybinding \
        test_send_text test_fonts test_wifi_policy test_backup_queue test_ai_context \
        test_save_coordinator \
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

test_keymap: test_keymap.cpp $(INPUT_SRCS)
	$(CXX) $(CXXFLAGS) -o $@ $^ $(UNITY_OBJ)

test_key_report_tracker: test_key_report_tracker.cpp $(INPUT_DIR)/key_report_tracker.cpp \
                          $(INPUT_DIR)/key_repeater.cpp
	$(CXX) $(CXXFLAGS) -o $@ $^ $(UNITY_OBJ)

test_ble_hid: test_ble_hid.cpp $(INPUT_SRCS)
	$(CXX) $(CXXFLAGS) -o $@ $^ $(UNITY_OBJ)

test_key_pipeline: test_key_pipeline.cpp $(INPUT_SRCS)
	$(CXX) $(CXXFLAGS) -o $@ $^ $(UNITY_OBJ)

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

# test_backup_queue builds the queue of the cloud backup, which has no I/O. The tests play the
# task of the backup and GitHub: they give the time and the result of each upload.
test_backup_queue: test_backup_queue.cpp $(SERVICES_DIR)/backup_queue.cpp
	$(CXX) $(CXXFLAGS) -o $@ $^ $(UNITY_OBJ)

# test_save_coordinator builds the decisions of the save logic of the app, which has no I/O.
test_save_coordinator: test_save_coordinator.cpp $(MAIN_DIR)/save_coordinator.cpp
	$(CXX) $(CXXFLAGS) -I$(MAIN_DIR) -o $@ $^ $(UNITY_OBJ)

$(UNITY_OBJ): $(UNITY_SRC)
	$(CC) -std=c11 -O1 -c -o $@ $<

$(CJSON_OBJ): $(CJSON_SRC)
	$(CC) -std=c11 -O1 -c -o $@ $<

test_ai_context: test_ai_context.cpp
	$(CXX) $(CXXFLAGS) -o $@ $^ $(UNITY_OBJ)

test_file_utils: test_file_utils.cpp ../components/scribe_export/export_sd.cpp $(HOST_STORAGE_SRCS)
	$(CXX) $(CXXFLAGS) $(STORAGE_FLAGS) -o $@ $^ $(UNITY_OBJ)

test_storage_recovery: test_storage_recovery.cpp $(HOST_STORAGE_SRCS)
	$(CXX) $(CXXFLAGS) $(STORAGE_FLAGS) -o $@ $^ $(UNITY_OBJ)

test_storage_metadata: test_storage_metadata.cpp $(HOST_STORAGE_SRCS)
	$(CXX) $(CXXFLAGS) $(STORAGE_FLAGS) -o $@ $^ $(UNITY_OBJ)

run: all
	@status=0; for test in $(TESTS); do echo "== $$test"; ./$$test || status=1; done; exit $$status

benchmark: bench_editor.cpp $(EDITOR_CORE_SRCS)
	$(CXX) $(CXXFLAGS) -O2 -o test_bench_editor $^
	./test_bench_editor

clean:
	rm -f test_bench_editor $(TESTS) $(UNITY_OBJ) $(CJSON_OBJ)
