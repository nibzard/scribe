# Makefile for host-based unit tests
# Compiles Scribe component tests as standalone Linux binaries.
# ESP-IDF supplies the Unity test framework.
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
UNITY_DIR = $(IDF_PATH)/components/unity/unity/src
UNITY_SRC = $(UNITY_DIR)/unity.c

CXX = g++
CXXFLAGS = -std=c++17 -g -O1 -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers \
                      -I$(EDITOR_DIR) -I$(INPUT_DIR) -I$(UTILS_DIR) -I$(SERVICES_DIR) -I$(UNITY_DIR) -I.

EDITOR_SRCS = $(EDITOR_DIR)/piece_table.cpp $(EDITOR_DIR)/undo_stack.cpp
EDITOR_CORE_SRCS = $(EDITOR_SRCS) $(EDITOR_DIR)/editor_core.cpp $(EDITOR_DIR)/selection.cpp \
                   $(EDITOR_DIR)/line_layout.cpp

INPUT_SRCS = $(INPUT_DIR)/key_event.cpp $(INPUT_DIR)/keymap.cpp \
              $(INPUT_DIR)/key_report_tracker.cpp $(INPUT_DIR)/key_repeater.cpp \
              $(INPUT_DIR)/key_pipeline.cpp $(INPUT_DIR)/keybinding.cpp

TESTS = test_piece_table test_undo_stack test_editor_core test_line_layout \
        test_keymap test_key_report_tracker test_ble_hid test_key_pipeline test_keybinding \
        test_fonts test_wifi_policy

.PHONY: all run clean $(TESTS)

all: $(TESTS)

# test_wifi_policy builds the policy of the WiFi connection, which has no I/O.
test_wifi_policy: test_wifi_policy.cpp $(SERVICES_DIR)/wifi_policy.cpp
	$(CXX) $(CXXFLAGS) -o $@ $^ $(UNITY_SRC)

test_piece_table: test_piece_table.cpp $(EDITOR_SRCS)
	$(CXX) $(CXXFLAGS) -DTEST_PIECE_TABLE -o $@ $^ $(UNITY_SRC)

test_undo_stack: test_undo_stack.cpp $(EDITOR_SRCS)
	$(CXX) $(CXXFLAGS) -DTEST_UNDO_STACK -o $@ $^ $(UNITY_SRC)

test_editor_core: test_editor_core.cpp $(EDITOR_CORE_SRCS)
	$(CXX) $(CXXFLAGS) -DTEST_EDITOR_CORE -o $@ $^ $(UNITY_SRC)

test_line_layout: test_line_layout.cpp $(EDITOR_DIR)/line_layout.cpp
	$(CXX) $(CXXFLAGS) -DTEST_LINE_LAYOUT -o $@ $^ $(UNITY_SRC)

test_keymap: test_keymap.cpp $(INPUT_SRCS)
	$(CXX) $(CXXFLAGS) -o $@ $^ $(UNITY_SRC)

test_key_report_tracker: test_key_report_tracker.cpp $(INPUT_DIR)/key_report_tracker.cpp \
                          $(INPUT_DIR)/key_repeater.cpp
	$(CXX) $(CXXFLAGS) -o $@ $^ $(UNITY_SRC)

test_ble_hid: test_ble_hid.cpp $(INPUT_SRCS)
	$(CXX) $(CXXFLAGS) -o $@ $^ $(UNITY_SRC)

test_key_pipeline: test_key_pipeline.cpp $(INPUT_SRCS)
	$(CXX) $(CXXFLAGS) -o $@ $^ $(UNITY_SRC)

test_keybinding: test_keybinding.cpp $(INPUT_DIR)/keybinding.cpp $(INPUT_DIR)/key_event.cpp
	$(CXX) $(CXXFLAGS) -o $@ $^ $(UNITY_SRC)

# test_fonts reads files of the repository when it runs: the sources of the keyboard layouts and
# the generated fonts. SCRIBE_ROOT is the root of the repository.
test_fonts: test_fonts.cpp
	$(CXX) $(CXXFLAGS) -DSCRIBE_ROOT='"$(abspath ..)"' -o $@ $< $(UNITY_SRC)

run: all
	@status=0; for test in $(TESTS); do echo "== $$test"; ./$$test || status=1; done; exit $$status

clean:
	rm -f $(TESTS)
