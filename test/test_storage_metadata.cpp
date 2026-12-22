// ABOUTME: Host tests for settings.json, the session state files and library.json on a card under /tmp.
// ABOUTME: Each test makes one file function fail and checks the bytes, the next load and the error.

#include <unity.h>
#include "esp_log.h"
#include "fat_card.h"
#include "esp_random.h"
#include "file_utils.h"
#include "project_library.h"
#include "session_state.h"
#include "settings_store.h"

#include <cerrno>
#include <string>
#include <vector>

using namespace scribe_test;

static const std::string kSettings = "settings.json";
static const std::string kLibrary = "library.json";
static const std::string kProject = "p_test";
static const std::string kStateFile = "Logs/state_" + kProject + ".json";

void setUp() {
    openCard();
    ProjectLibrary::getInstance().reset();
}

void tearDown() {
    closeCard();
}

// The number of calls of one operation since the last `clearCalls()`
static int countOp(Op op) {
    int count = 0;
    for (const Call& call : calls()) {
        if (call.op == op) {
            count++;
        }
    }
    return count;
}

// The files in the root of the card, without the four Scribe folders
static std::vector<std::string> rootFiles() {
    std::vector<std::string> files;
    for (const std::string& name : listDir(".")) {
        if (name != "Projects" && name != "Archive" && name != "Logs" && name != "Exports") {
            files.push_back(name);
        }
    }
    return files;
}

static std::vector<std::string> projectIds() {
    std::vector<std::string> ids;
    for (const ProjectInfo& project : ProjectLibrary::getInstance().getProjects()) {
        ids.push_back(project.id);
    }
    return ids;
}

// The text of a file without spaces, tabs and line breaks. cJSON prints a tab between a key
// and its value; the tests compare JSON in this form.
static std::string squeezed(const std::string& relative) {
    std::string out;
    for (const char c : readFile(relative)) {
        if (c != ' ' && c != '\t' && c != '\n' && c != '\r') {
            out += c;
        }
    }
    return out;
}

// ============================================================================
// settings.json
// ============================================================================

static AppSettings customSettings() {
    AppSettings settings;
    settings.theme_id = "paper";
    settings.font_size = 32;
    settings.editor_margin = 2;
    settings.typewriter_mode = false;
    settings.brightness = 80;
    settings.backup_enabled = true;
    settings.backup_repo_owner = "nibzard";
    settings.autosave_interval = 5;
    settings.keyboard_layout = 4;  // Croatian
    return settings;
}

static bool operator==(const AppSettings& a, const AppSettings& b) {
    return a.theme_id == b.theme_id && a.editor_font_id == b.editor_font_id &&
           a.font_size == b.font_size && a.editor_margin == b.editor_margin &&
           a.typewriter_mode == b.typewriter_mode && a.brightness == b.brightness &&
           a.backup_enabled == b.backup_enabled && a.backup_repo_owner == b.backup_repo_owner &&
           a.autosave_interval == b.autosave_interval &&
           a.keyboard_layout == b.keyboard_layout;
}

void test_settings_save_and_load() {
    SettingsStore& store = SettingsStore::getInstance();
    TEST_ASSERT_EQUAL(ESP_OK, store.save(customSettings()));
    TEST_ASSERT_TRUE(fileExists(kSettings));
    TEST_ASSERT_EQUAL(1, rootFiles().size());

    AppSettings loaded;
    TEST_ASSERT_EQUAL(ESP_OK, store.load(loaded));
    TEST_ASSERT_TRUE(loaded == customSettings());
    // The file has the version of today
    TEST_ASSERT_TRUE(squeezed(kSettings).find("\"version\":9") != std::string::npos);
    TEST_ASSERT_EQUAL(0, countLogs('E'));
}

void test_settings_load_of_a_missing_file_makes_defaults_and_a_file() {
    SettingsStore& store = SettingsStore::getInstance();
    AppSettings settings = customSettings();
    TEST_ASSERT_EQUAL(ESP_ERR_NOT_FOUND, store.load(settings));
    TEST_ASSERT_TRUE(settings == AppSettings());
    // The function writes the defaults, thus the card has a file after the first start
    TEST_ASSERT_TRUE(fileExists(kSettings));
}

// The card cannot open the file. That is not a missing file: the function reports ESP_FAIL
// and writes nothing. The file on the card does not change.
void test_settings_load_reports_an_error_when_the_open_fails() {
    SettingsStore& store = SettingsStore::getInstance();
    TEST_ASSERT_EQUAL(ESP_OK, store.save(customSettings()));
    const std::string before = readFile(kSettings);
    failCall(Op::Open, kSettings, 1, EIO);
    AppSettings settings;
    TEST_ASSERT_EQUAL(ESP_FAIL, store.load(settings));
    TEST_ASSERT_TRUE(settings == AppSettings());
    TEST_ASSERT_EQUAL_STRING(before.c_str(), readFile(kSettings).c_str());
    TEST_ASSERT_FALSE(fileExists(kSettings + ".tmp"));
    TEST_ASSERT_TRUE(logged('E', "Cannot read settings.json"));
}

void test_settings_load_clamps_the_values() {
    writeFile(kSettings,
              "{\"version\": 9, \"theme_id\": \"\", \"font_size\": 999, \"ui_scale\": 1,"
              " \"brightness\": -5, \"autosave_interval\": 7, \"backup_provider\": 9,"
              " \"keyboard_layout\": 12}");
    AppSettings settings;
    TEST_ASSERT_EQUAL(ESP_OK, SettingsStore::getInstance().load(settings));
    TEST_ASSERT_EQUAL_STRING("dracula", settings.theme_id.c_str());
    TEST_ASSERT_EQUAL(240, settings.font_size);
    TEST_ASSERT_EQUAL(50, settings.ui_scale);
    TEST_ASSERT_EQUAL(0, settings.brightness);
    TEST_ASSERT_EQUAL(SettingsDefaults::kAutosaveIntervalDefault, settings.autosave_interval);
    TEST_ASSERT_EQUAL(0, settings.backup_provider);
    // A number without a layout gives the default layout: US
    TEST_ASSERT_EQUAL(SettingsDefaults::kKeyboardLayoutDefault, settings.keyboard_layout);
}

// A number without a layout (a file of a newer firmware, or a damaged file) gives the default
// layout. Each layout that the firmware has keeps its number.
void test_settings_load_keeps_each_keyboard_layout_and_rejects_the_others() {
    SettingsStore& store = SettingsStore::getInstance();
    for (int layout = 0; layout < SettingsDefaults::kKeyboardLayoutCount; ++layout) {
        writeFile(kSettings, "{\"version\": 9, \"keyboard_layout\": " + std::to_string(layout) + "}");
        AppSettings settings;
        TEST_ASSERT_EQUAL(ESP_OK, store.load(settings));
        TEST_ASSERT_EQUAL(layout, settings.keyboard_layout);
    }
    for (const char* value : {"-1", "5", "99"}) {
        writeFile(kSettings, std::string("{\"version\": 9, \"keyboard_layout\": ") + value + "}");
        AppSettings settings;
        TEST_ASSERT_EQUAL(ESP_OK, store.load(settings));
        TEST_ASSERT_EQUAL(SettingsDefaults::kKeyboardLayoutDefault, settings.keyboard_layout);
    }
}

// A damaged file stays on the card as "settings.json.bak". The user gets the defaults.
void test_settings_load_of_a_damaged_file_keeps_a_copy() {
    writeFile(kSettings, "{ not json");
    AppSettings settings;
    TEST_ASSERT_EQUAL(ESP_FAIL, SettingsStore::getInstance().load(settings));
    TEST_ASSERT_TRUE(settings == AppSettings());
    TEST_ASSERT_FALSE(fileExists(kSettings));
    TEST_ASSERT_EQUAL_STRING("{ not json", readFile(kSettings + ".bak").c_str());
    TEST_ASSERT_TRUE(logged('E', "Failed to parse settings.json"));
}

void test_settings_save_keeps_the_file_when_the_write_fails() {
    SettingsStore& store = SettingsStore::getInstance();
    TEST_ASSERT_EQUAL(ESP_OK, store.save(customSettings()));
    const std::string before = readFile(kSettings);
    failCall(Op::Open, kSettings + ".tmp", 1, EIO);
    AppSettings other;
    other.theme_id = "ink";
    TEST_ASSERT_EQUAL(ESP_FAIL, store.save(other));
    TEST_ASSERT_EQUAL_STRING(before.c_str(), readFile(kSettings).c_str());
    TEST_ASSERT_FALSE(fileExists(kSettings + ".tmp"));
    TEST_ASSERT_TRUE(logged('E', "Cannot write settings.json"));
}

void test_settings_save_fails_on_a_card_in_usb_drive_mode() {
    unmountCard();
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_STATE, SettingsStore::getInstance().save(AppSettings()));
    TEST_ASSERT_FALSE(fileExists(kSettings));
}

void test_settings_save_keeps_the_file_when_the_old_file_cannot_move() {
    SettingsStore& store = SettingsStore::getInstance();
    TEST_ASSERT_EQUAL(ESP_OK, store.save(customSettings()));
    const std::string before = readFile(kSettings);
    failCall(Op::Rename, kSettings, 1, EIO);
    AppSettings other;
    other.theme_id = "ink";
    TEST_ASSERT_EQUAL(ESP_FAIL, store.save(other));
    TEST_ASSERT_EQUAL_STRING(before.c_str(), readFile(kSettings).c_str());
    TEST_ASSERT_EQUAL(1, rootFiles().size());
}

// The old file moved out of the way and cannot come back. The save reports
// ESP_ERR_INVALID_STATE and the file with the name is gone. At the next start, the load
// brings the old file back before it looks at the defaults: the user's settings stay.
void test_a_lost_settings_file_comes_back_at_the_next_start() {
    SettingsStore& store = SettingsStore::getInstance();
    TEST_ASSERT_EQUAL(ESP_OK, store.save(customSettings()));
    failCall(Op::Rename, kSettings, 2, EIO);          // the new file cannot move in
    failCall(Op::Rename, kSettings + ".old", 2, EIO);  // the old file cannot come back
    AppSettings other;
    other.theme_id = "ink";
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_STATE, store.save(other));
    TEST_ASSERT_FALSE(fileExists(kSettings));
    TEST_ASSERT_TRUE(fileExists(kSettings + ".old"));

    // The next start
    AppSettings loaded;
    TEST_ASSERT_EQUAL(ESP_OK, store.load(loaded));
    TEST_ASSERT_TRUE(loaded == customSettings());
    TEST_ASSERT_TRUE(fileExists(kSettings));
    TEST_ASSERT_FALSE(fileExists(kSettings + ".old"));
    TEST_ASSERT_TRUE(logged('W', "previous file came back"));
}

// The write stopped before the new file was in place. The temporary file is complete: it is
// the text that the user wanted. The load uses it.
void test_settings_load_takes_the_complete_temporary_file_of_a_stopped_write() {
    SettingsStore& store = SettingsStore::getInstance();
    AppSettings other;
    other.theme_id = "ink";
    other.font_size = 40;
    TEST_ASSERT_EQUAL(ESP_OK, store.save(other));
    const std::string newer = readFile(kSettings);  // the text of the newer settings
    TEST_ASSERT_EQUAL(ESP_OK, store.save(customSettings()));
    const std::string older = readFile(kSettings);  // the text of the previous settings

    // The state after the newer save stopped: the old file moved away, the new file is
    // complete under its temporary name.
    removeFile(kSettings);
    writeFile(kSettings + ".old", older);
    writeFile(kSettings + ".tmp", newer);

    AppSettings loaded;
    TEST_ASSERT_EQUAL(ESP_OK, store.load(loaded));
    TEST_ASSERT_EQUAL_STRING("ink", loaded.theme_id.c_str());
    TEST_ASSERT_EQUAL(40, loaded.font_size);
    TEST_ASSERT_FALSE(fileExists(kSettings + ".old"));
    TEST_ASSERT_FALSE(fileExists(kSettings + ".tmp"));
}

// A damaged settings.json stays on the card as ".bak". The previous file of a stopped write
// is there: the device uses it, not the defaults.
void test_settings_load_of_a_damaged_file_uses_the_previous_file() {
    SettingsStore& store = SettingsStore::getInstance();
    TEST_ASSERT_EQUAL(ESP_OK, store.save(customSettings()));
    const std::string previous = readFile(kSettings);
    writeFile(kSettings + ".old", previous);
    writeFile(kSettings, "{ not json");

    AppSettings loaded;
    TEST_ASSERT_EQUAL(ESP_OK, store.load(loaded));
    TEST_ASSERT_TRUE(loaded == customSettings());
    TEST_ASSERT_EQUAL_STRING("{ not json", readFile(kSettings + ".bak").c_str());
    TEST_ASSERT_FALSE(fileExists(kSettings + ".old"));
}

// A temporary file of a crash stays next to the file. The load reads the file, and the next
// save writes over the temporary file.
void test_settings_ignores_a_temporary_file_of_a_crash() {
    SettingsStore& store = SettingsStore::getInstance();
    TEST_ASSERT_EQUAL(ESP_OK, store.save(customSettings()));
    writeFile(kSettings + ".tmp", "a part of a write");
    AppSettings loaded;
    TEST_ASSERT_EQUAL(ESP_OK, store.load(loaded));
    TEST_ASSERT_TRUE(loaded == customSettings());
    AppSettings other;
    other.theme_id = "ink";
    TEST_ASSERT_EQUAL(ESP_OK, store.save(other));
    TEST_ASSERT_FALSE(fileExists(kSettings + ".tmp"));
    AppSettings loaded_again;
    TEST_ASSERT_EQUAL(ESP_OK, store.load(loaded_again));
    TEST_ASSERT_EQUAL_STRING("ink", loaded_again.theme_id.c_str());
}

// The power fails at each step of a write of settings.json. After the restart, the load
// gives the previous settings or the newer ones, and never the defaults while a file of the
// user is on the card.
static esp_err_t saveWithCut(SettingsStore& store, const AppSettings& settings) {
    try {
        return store.save(settings);
    } catch (const PowerCut&) {
        return 0x7EEE;
    }
}

void test_power_cut_inside_a_settings_write() {
    SettingsStore& store = SettingsStore::getInstance();
    AppSettings other;
    other.theme_id = "ink";

    // Before the old file moves away: the old file is the file, the complete temporary
    // file of the newer write is not committed.
    TEST_ASSERT_EQUAL(ESP_OK, store.save(customSettings()));
    powerCut(Op::Rename, kSettings, 1);
    TEST_ASSERT_EQUAL(0x7EEE, saveWithCut(store, other));
    AppSettings loaded;
    TEST_ASSERT_EQUAL(ESP_OK, store.load(loaded));
    TEST_ASSERT_TRUE(loaded == customSettings());
    // The complete temporary file of the newer write stays next to the file: the device
    // does not delete a text that it did not commit. The next write overwrites it.
    TEST_ASSERT_TRUE(fileExists(kSettings + ".tmp"));
    TEST_ASSERT_EQUAL(ESP_OK, store.save(customSettings()));
    TEST_ASSERT_FALSE(fileExists(kSettings + ".tmp"));

    // After the old file moved away, before the new file moves in: the complete temporary
    // file is the newest text.
    removeFile(kSettings);
    TEST_ASSERT_EQUAL(ESP_OK, store.save(customSettings()));
    powerCut(Op::Rename, kSettings, 2);
    TEST_ASSERT_EQUAL(0x7EEE, saveWithCut(store, other));
    TEST_ASSERT_FALSE(fileExists(kSettings));
    TEST_ASSERT_TRUE(fileExists(kSettings + ".old"));
    TEST_ASSERT_EQUAL(ESP_OK, store.load(loaded));
    TEST_ASSERT_EQUAL_STRING("ink", loaded.theme_id.c_str());
    TEST_ASSERT_FALSE(fileExists(kSettings + ".old"));

    // After the new file is in place, before the old file goes away: the new file is the
    // file. The old file stays until the next write: a read deletes no text.
    TEST_ASSERT_EQUAL(ESP_OK, store.save(customSettings()));
    powerCut(Op::Unlink, kSettings + ".old", 2);
    TEST_ASSERT_EQUAL(0x7EEE, saveWithCut(store, other));
    TEST_ASSERT_TRUE(fileExists(kSettings + ".old"));
    TEST_ASSERT_EQUAL(ESP_OK, store.load(loaded));
    TEST_ASSERT_EQUAL_STRING("ink", loaded.theme_id.c_str());
    TEST_ASSERT_TRUE(fileExists(kSettings + ".old"));
    TEST_ASSERT_EQUAL(ESP_OK, store.save(other));
    TEST_ASSERT_EQUAL(1, rootFiles().size());
}

// The same steps for library.json: after the restart, the list is the list of a file that
// the device wrote completely.
void test_power_cut_inside_a_library_write() {
    ProjectLibrary& library = ProjectLibrary::getInstance();
    TEST_ASSERT_EQUAL(ESP_OK, library.load());
    std::string id;
    TEST_ASSERT_EQUAL(ESP_OK, library.createProject("Notes", id));

    // After the old file moved away, before the new file moves in
    powerCut(Op::Rename, kLibrary, 2);
    bool cut = false;
    try {
        library.updateProjectWordCount(id, 9);
        library.flush();
    } catch (const PowerCut&) {
        cut = true;
    }
    TEST_ASSERT_TRUE(cut);
    TEST_ASSERT_FALSE(fileExists(kLibrary));
    library.reset();
    TEST_ASSERT_EQUAL(ESP_OK, library.load());
    TEST_ASSERT_EQUAL(1, projectIds().size());
    ProjectInfo info;
    TEST_ASSERT_TRUE(library.getProjectById(id, info));
    // The complete temporary file of the stopped write became the file: it has the new count
    TEST_ASSERT_EQUAL(9, info.total_words);
    TEST_ASSERT_FALSE(fileExists(kLibrary + ".old"));
    TEST_ASSERT_FALSE(fileExists(kLibrary + ".tmp"));
}

// A file over the limit of its reader stays on the card. The reader reports
// ESP_ERR_INVALID_SIZE, uses the defaults, and writes nothing.
void test_a_file_over_the_limit_stays_on_the_card() {
    SettingsStore& store = SettingsStore::getInstance();
    const std::string big(scribe::kMaxSettingsBytes + 1, 'x');
    writeFile(kSettings, big);
    AppSettings settings = customSettings();
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_SIZE, store.load(settings));
    TEST_ASSERT_TRUE(settings == AppSettings());
    TEST_ASSERT_EQUAL_STRING(big.c_str(), readFile(kSettings).c_str());

    const std::string big_library(scribe::kMaxLibraryBytes + 1, 'y');
    writeFile(kLibrary, big_library);
    ProjectLibrary& library = ProjectLibrary::getInstance();
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_SIZE, library.load());
    TEST_ASSERT_EQUAL(0, projectIds().size());
    TEST_ASSERT_EQUAL_STRING(big_library.c_str(), readFile(kLibrary).c_str());

    writeFile(kStateFile, std::string(scribe::kMaxSessionStateBytes + 1, 'z'));
    EditorState state;
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_SIZE, SessionState::getInstance().loadEditorState(kProject, state));
    TEST_ASSERT_TRUE(logged('E', "The reader takes"));
}

// ============================================================================
// The session state
// ============================================================================

void test_session_state_save_and_load() {
    SessionState& session = SessionState::getInstance();
    EditorState state;
    state.cursor_pos = 42;
    state.scroll_offset = 300;
    state.last_edit_time = 1700000000ULL;
    TEST_ASSERT_EQUAL(ESP_OK, session.saveEditorState(kProject, state));
    TEST_ASSERT_TRUE(fileExists(kStateFile));

    EditorState loaded;
    TEST_ASSERT_EQUAL(ESP_OK, session.loadEditorState(kProject, loaded));
    TEST_ASSERT_EQUAL(state.cursor_pos, loaded.cursor_pos);
    TEST_ASSERT_EQUAL(state.scroll_offset, loaded.scroll_offset);
    TEST_ASSERT_EQUAL(state.last_edit_time, loaded.last_edit_time);
}

void test_session_state_load_of_a_missing_file_leaves_the_state() {
    EditorState state;
    state.cursor_pos = 7;
    TEST_ASSERT_EQUAL(ESP_ERR_NOT_FOUND, SessionState::getInstance().loadEditorState(kProject, state));
    TEST_ASSERT_EQUAL(7, state.cursor_pos);
    // No error log: a project without a state file is the normal case
    TEST_ASSERT_EQUAL(0, countLogs('E'));
}

void test_session_state_save_keeps_the_file_when_the_write_fails() {
    SessionState& session = SessionState::getInstance();
    EditorState state;
    state.cursor_pos = 1;
    TEST_ASSERT_EQUAL(ESP_OK, session.saveEditorState(kProject, state));
    const std::string before = readFile(kStateFile);
    state.cursor_pos = 2;
    failCall(Op::Open, kStateFile + ".tmp", 1, EIO);
    TEST_ASSERT_EQUAL(ESP_FAIL, session.saveEditorState(kProject, state));
    TEST_ASSERT_EQUAL_STRING(before.c_str(), readFile(kStateFile).c_str());
}

// A read that is not complete is not a missing file. The function reports ESP_FAIL, thus
// the caller can tell a card that fails from a project without a state file.
void test_session_state_reports_a_broken_read_as_an_error() {
    SessionState& session = SessionState::getInstance();
    EditorState state;
    state.cursor_pos = 1;
    TEST_ASSERT_EQUAL(ESP_OK, session.saveEditorState(kProject, state));
    shortRead(kStateFile, 3);
    EditorState loaded;
    TEST_ASSERT_EQUAL(ESP_FAIL, session.loadEditorState(kProject, loaded));
    TEST_ASSERT_TRUE(fileExists(kStateFile));
    TEST_ASSERT_TRUE(logged('W', "Cannot read the state file"));
}

// A write of the state stopped after the old file moved away. The previous file comes back,
// thus the position of the last session is not lost.
void test_session_state_comes_back_from_the_old_file() {
    SessionState& session = SessionState::getInstance();
    EditorState state;
    state.cursor_pos = 99;
    state.scroll_offset = 12;
    TEST_ASSERT_EQUAL(ESP_OK, session.saveEditorState(kProject, state));
    writeFile(kStateFile + ".old", readFile(kStateFile));
    removeFile(kStateFile);
    writeFile(kStateFile + ".tmp", "{ \"cursor_pos\": 1, \"sc");

    EditorState loaded;
    TEST_ASSERT_EQUAL(ESP_OK, session.loadEditorState(kProject, loaded));
    TEST_ASSERT_EQUAL(99, loaded.cursor_pos);
    TEST_ASSERT_EQUAL(12, loaded.scroll_offset);
    TEST_ASSERT_FALSE(fileExists(kStateFile + ".tmp"));
}

// ============================================================================
// library.json and the projects
// ============================================================================

void test_library_load_on_an_empty_card() {
    TEST_ASSERT_EQUAL(ESP_OK, ProjectLibrary::getInstance().load());
    TEST_ASSERT_EQUAL(0, projectIds().size());
    TEST_ASSERT_TRUE(fileExists(kLibrary));
    TEST_ASSERT_EQUAL(0, listDir("Projects").size());
}

void test_create_project_and_load_after_a_restart() {
    ProjectLibrary& library = ProjectLibrary::getInstance();
    TEST_ASSERT_EQUAL(ESP_OK, library.load());
    std::string id;
    TEST_ASSERT_EQUAL(ESP_OK, library.createProject("Notes", id));
    TEST_ASSERT_TRUE(!id.empty());

    // The folder on the card
    const std::string folder = "Projects/" + id;
    TEST_ASSERT_TRUE(fileExists(folder + "/project.json"));
    TEST_ASSERT_TRUE(fileExists(folder + "/manuscript.md"));
    TEST_ASSERT_EQUAL_STRING("", readFile(folder + "/manuscript.md").c_str());
    TEST_ASSERT_TRUE(fileExists(folder + "/snapshots"));
    TEST_ASSERT_TRUE(squeezed(folder + "/project.json").find("\"name\":\"Notes\"") != std::string::npos);

    // The library in memory and on the card
    ProjectInfo info;
    TEST_ASSERT_TRUE(library.getProjectById(id, info));
    TEST_ASSERT_EQUAL_STRING("Notes", info.name.c_str());
    TEST_ASSERT_EQUAL_STRING(("Projects/" + id + "/").c_str(), info.path.c_str());
    TEST_ASSERT_EQUAL_STRING(id.c_str(), library.getLastOpenedProjectId().c_str());

    // The restart
    library.reset();
    TEST_ASSERT_EQUAL(ESP_OK, library.load());
    TEST_ASSERT_TRUE(library.getProjectById(id, info));
    TEST_ASSERT_EQUAL_STRING("Notes", info.name.c_str());
    TEST_ASSERT_EQUAL_STRING(id.c_str(), library.getLastOpenedProjectId().c_str());
    TEST_ASSERT_TRUE(library.projectFolderExists(info));
}

void test_create_project_refuses_an_empty_and_a_duplicate_name() {
    ProjectLibrary& library = ProjectLibrary::getInstance();
    TEST_ASSERT_EQUAL(ESP_OK, library.load());
    std::string id;
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, library.createProject("   ", id));
    TEST_ASSERT_EQUAL(ESP_OK, library.createProject("Notes", id));
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, library.createProject("Notes", id));
    TEST_ASSERT_EQUAL(1, projectIds().size());
    TEST_ASSERT_EQUAL(1, listDir("Projects").size());
}

void test_create_project_fails_when_the_card_refuses_the_folder() {
    ProjectLibrary& library = ProjectLibrary::getInstance();
    TEST_ASSERT_EQUAL(ESP_OK, library.load());
    failCall(Op::Mkdir, "Projects/", 1, EIO);
    std::string id;
    TEST_ASSERT_EQUAL(ESP_FAIL, library.createProject("Notes", id));
    TEST_ASSERT_EQUAL(0, projectIds().size());
    TEST_ASSERT_EQUAL(0, listDir("Projects").size());
    TEST_ASSERT_TRUE(logged('E', "Failed to create directory"));
}

// A project that the device could not complete leaves no folder: project.json cannot be
// written, or the manuscript cannot. The card is as it was, and a scan of the card does not
// list a folder with no name.
void test_a_failed_create_leaves_no_folder() {
    ProjectLibrary& library = ProjectLibrary::getInstance();
    TEST_ASSERT_EQUAL(ESP_OK, library.load());
    failCall(Op::Open, "project.json.tmp", 1, EIO);
    std::string id;
    TEST_ASSERT_EQUAL(ESP_FAIL, library.createProject("Notes", id));
    TEST_ASSERT_EQUAL(0, projectIds().size());
    TEST_ASSERT_EQUAL(0, listDir("Projects").size());
    TEST_ASSERT_TRUE(called(Op::Rmdir, "snapshots"));

    // The manuscript cannot be written: project.json is there, and it goes too
    failCall(Op::Open, "manuscript.md.tmp", 1, EIO);
    TEST_ASSERT_EQUAL(ESP_FAIL, library.createProject("Notes", id));
    TEST_ASSERT_EQUAL(0, listDir("Projects").size());

    library.reset();
    TEST_ASSERT_EQUAL(ESP_OK, library.load());
    TEST_ASSERT_EQUAL(0, projectIds().size());
}

// The folder cannot go away (a card that refuses the removal). It stays, and a scan of the
// card after the loss of the library file lists it with the name of its folder, as before.
void test_a_failed_create_whose_folder_stays_is_listed_by_a_scan() {
    ProjectLibrary& library = ProjectLibrary::getInstance();
    TEST_ASSERT_EQUAL(ESP_OK, library.load());
    failCall(Op::Open, "project.json.tmp", 1, EIO);
    failCall(Op::Rmdir, "Projects/", 1, EPERM);
    std::string id;
    TEST_ASSERT_EQUAL(ESP_FAIL, library.createProject("Notes", id));
    TEST_ASSERT_EQUAL(1, listDir("Projects").size());
    TEST_ASSERT_TRUE(logged('W', "stays on the card"));
    removeFile(kLibrary);
    library.reset();
    TEST_ASSERT_EQUAL(ESP_OK, library.load());
    TEST_ASSERT_EQUAL(1, projectIds().size());
}

void test_archive_project_moves_the_folder_and_updates_the_library() {
    ProjectLibrary& library = ProjectLibrary::getInstance();
    TEST_ASSERT_EQUAL(ESP_OK, library.load());
    std::string id;
    TEST_ASSERT_EQUAL(ESP_OK, library.createProject("Notes", id));
    TEST_ASSERT_EQUAL(ESP_OK, library.archiveProject(id));
    TEST_ASSERT_EQUAL(0, listDir("Projects").size());
    TEST_ASSERT_TRUE(fileExists("Archive/" + id + "/project.json"));
    TEST_ASSERT_EQUAL(0, projectIds().size());
    TEST_ASSERT_EQUAL_STRING("", library.getLastOpenedProjectId().c_str());
    TEST_ASSERT_EQUAL(ESP_ERR_NOT_FOUND, library.archiveProject(id));
}

void test_archive_project_fails_when_the_folder_cannot_move() {
    ProjectLibrary& library = ProjectLibrary::getInstance();
    TEST_ASSERT_EQUAL(ESP_OK, library.load());
    std::string id;
    TEST_ASSERT_EQUAL(ESP_OK, library.createProject("Notes", id));
    // A project with this id is in the archive: FAT refuses the rename
    writeFile("Archive/" + id + "/project.json", "{}");
    TEST_ASSERT_EQUAL(ESP_FAIL, library.archiveProject(id));
    TEST_ASSERT_TRUE(fileExists("Projects/" + id + "/project.json"));
    TEST_ASSERT_EQUAL(1, projectIds().size());
    TEST_ASSERT_EQUAL_STRING(id.c_str(), library.getLastOpenedProjectId().c_str());
    TEST_ASSERT_TRUE(logged('E', "Failed to archive project"));
}

// A damaged library.json stays on the card as "library.json.bak". The function makes the
// list from the project folders.
void test_library_load_of_a_damaged_file_lists_the_projects_on_the_card() {
    writeFile(kLibrary, "{ not json");
    writeFile("Projects/p_a/project.json", "{\"id\": \"p_a\", \"name\": \"Alpha\"}");
    ProjectLibrary& library = ProjectLibrary::getInstance();
    TEST_ASSERT_EQUAL(ESP_OK, library.load());
    TEST_ASSERT_EQUAL(1, projectIds().size());
    ProjectInfo info;
    TEST_ASSERT_TRUE(library.getProjectById("p_a", info));
    TEST_ASSERT_EQUAL_STRING("Alpha", info.name.c_str());
    TEST_ASSERT_EQUAL_STRING("{ not json", readFile(kLibrary + ".bak").c_str());
    TEST_ASSERT_TRUE(fileExists(kLibrary));
}

// A write of library.json stopped after the old file moved away. The previous file comes
// back: the list is the list of the library, not the list that a scan of the card makes.
void test_library_comes_back_from_the_old_file() {
    ProjectLibrary& library = ProjectLibrary::getInstance();
    TEST_ASSERT_EQUAL(ESP_OK, library.load());
    std::string id;
    TEST_ASSERT_EQUAL(ESP_OK, library.createProject("Notes", id));
    const std::string previous = readFile(kLibrary);
    // The user removed the folder on a computer before the stopped write; a scan would
    // not list the project anymore.
    removeFile(kLibrary);
    writeFile(kLibrary + ".old", previous);
    writeFile(kLibrary + ".tmp", "{\"version\": 1, \"projects\": [");

    library.reset();
    TEST_ASSERT_EQUAL(ESP_OK, library.load());
    TEST_ASSERT_EQUAL(1, projectIds().size());
    ProjectInfo info;
    TEST_ASSERT_TRUE(library.getProjectById(id, info));
    TEST_ASSERT_EQUAL_STRING("Notes", info.name.c_str());
    TEST_ASSERT_FALSE(fileExists(kLibrary + ".old"));
    TEST_ASSERT_FALSE(fileExists(kLibrary + ".tmp"));
}

// A write of project.json stopped after the old file moved away. The next write of the save
// state brings the previous file back first, then writes the time into it.
void test_project_json_comes_back_from_the_old_file() {
    ProjectLibrary& library = ProjectLibrary::getInstance();
    TEST_ASSERT_EQUAL(ESP_OK, library.load());
    std::string id;
    TEST_ASSERT_EQUAL(ESP_OK, library.createProject("Notes", id));
    const std::string project_json = "Projects/" + id + "/project.json";
    const std::string previous = readFile(project_json);
    removeFile(project_json);
    writeFile(project_json + ".old", previous);
    writeFile(project_json + ".tmp", "{\"version\": 1, \"name\": \"Not");

    TEST_ASSERT_EQUAL(ESP_OK, library.updateProjectSavedState(id, 7, "2026-12-20T12:00:00Z"));
    TEST_ASSERT_TRUE(squeezed(project_json).find("\"last_saved_utc\":\"2026-12-20T12:00:00Z\"") != std::string::npos);
    TEST_ASSERT_TRUE(squeezed(project_json).find("\"name\":\"Notes\"") != std::string::npos);
    TEST_ASSERT_FALSE(fileExists(project_json + ".old"));
    TEST_ASSERT_FALSE(fileExists(project_json + ".tmp"));
}

// The complete temporary file of a stopped write of project.json is the newest file: a scan
// of the card reads the name from it.
void test_a_scan_reads_project_json_from_the_complete_temporary_file() {
    writeFile("Projects/p_a/project.json.old", "{\"version\": 1, \"id\": \"p_a\", \"name\": \"Old name\"}");
    writeFile("Projects/p_a/project.json.tmp", "{\"version\": 1, \"id\": \"p_a\", \"name\": \"New name\"}");
    ProjectLibrary& library = ProjectLibrary::getInstance();
    TEST_ASSERT_EQUAL(ESP_OK, library.load());  // no library.json: the list comes from the card
    ProjectInfo info;
    TEST_ASSERT_TRUE(library.getProjectById("p_a", info));
    TEST_ASSERT_EQUAL_STRING("New name", info.name.c_str());
    // The temporary file became the file, and the old file went away
    TEST_ASSERT_TRUE(readFile("Projects/p_a/project.json").find("New name") != std::string::npos);
    TEST_ASSERT_FALSE(fileExists("Projects/p_a/project.json.old"));
}

// The paths in library.json of older versions: absolute, relative, with and without the
// trailing slash. The load makes one form of them.
void test_library_load_normalizes_the_paths() {
    writeFile(kLibrary,
              "{\"version\": 1, \"last_open_project_id\": \"p_c\", \"projects\": ["
              "{\"id\": \"p_a\", \"name\": \"A\", \"path\": \"/sdcard/Scribe/Projects/p_a/\"},"
              "{\"id\": \"p_b\", \"name\": \"B\", \"path\": \"Projects/p_b\"},"
              "{\"id\": \"p_c\", \"name\": \"C\"},"
              "{\"id\": \"p_d\", \"name\": \"D\", \"path\": \"/sdcard/Other/Scribe/Projects/p_d/\"}]}");
    ProjectLibrary& library = ProjectLibrary::getInstance();
    TEST_ASSERT_EQUAL(ESP_OK, library.load());
    ProjectInfo info;
    TEST_ASSERT_TRUE(library.getProjectById("p_a", info));
    TEST_ASSERT_EQUAL_STRING("Projects/p_a/", info.path.c_str());
    TEST_ASSERT_TRUE(library.getProjectById("p_b", info));
    TEST_ASSERT_EQUAL_STRING("Projects/p_b/", info.path.c_str());
    TEST_ASSERT_TRUE(library.getProjectById("p_c", info));
    TEST_ASSERT_EQUAL_STRING("Projects/p_c/", info.path.c_str());
    TEST_ASSERT_TRUE(library.getProjectById("p_d", info));
    TEST_ASSERT_EQUAL_STRING("Projects/p_d/", info.path.c_str());
    // The legacy forms name the folder of their id: no conflict
    TEST_ASSERT_FALSE(info.path_conflict);
    TEST_ASSERT_TRUE(library.getProjectById("p_a", info) && !info.path_conflict);
    TEST_ASSERT_TRUE(library.getProjectById("p_b", info) && !info.path_conflict);
    TEST_ASSERT_TRUE(library.getProjectById("p_c", info) && !info.path_conflict);
    TEST_ASSERT_EQUAL_STRING("p_c", library.getLastOpenedProjectId().c_str());
}

// ============================================================================
// Project identity (docs/plans/remediation.md, step 2)
// ============================================================================

// A library entry points project A at the folder of project B (a file that a computer or an
// older firmware changed). The entry is a conflict: the device reads and writes nothing for
// A, even when the folder of A is on the card. B does not change. The entry stays in the
// library file for a repair on a computer.
void test_a_conflicting_path_is_rejected_before_writes() {
    writeFile(kLibrary,
              "{\"version\": 1, \"projects\": ["
              "{\"id\": \"p_a\", \"name\": \"A\", \"path\": \"Projects/p_b/\"},"
              "{\"id\": \"p_b\", \"name\": \"B\", \"path\": \"Projects/p_b/\"}]}");
    writeFile("Projects/p_a/project.json", "{\"name\": \"A\"}");
    writeFile("Projects/p_a/manuscript.md", "text of A\n");
    writeFile("Projects/p_b/project.json", "{\"name\": \"B\"}");
    writeFile("Projects/p_b/manuscript.md", "text of B\n");

    ProjectLibrary& library = ProjectLibrary::getInstance();
    TEST_ASSERT_EQUAL(ESP_OK, library.load());
    TEST_ASSERT_TRUE(logged('W', "its folder is Projects/p_b/"));

    // A is in the list (the UI can show it), but it has no usable folder
    ProjectInfo info_a;
    TEST_ASSERT_TRUE(library.getProjectById("p_a", info_a));
    TEST_ASSERT_TRUE(info_a.path_conflict);
    TEST_ASSERT_FALSE(hasUsableFolder(info_a));
    TEST_ASSERT_FALSE(library.projectFolderExists(info_a));

    // Nothing is written for A: not the save state, not the archive
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_STATE, library.updateProjectSavedState("p_a", 3, "2026-12-20T10:00:00Z"));
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_STATE, library.archiveProject("p_a"));
    TEST_ASSERT_FALSE(squeezed("Projects/p_a/project.json").find("last_saved_utc") != std::string::npos);
    TEST_ASSERT_TRUE(fileExists("Projects/p_a/project.json"));
    TEST_ASSERT_FALSE(fileExists("Archive/p_a/project.json"));

    // B is fine, and B does not change
    ProjectInfo info_b;
    TEST_ASSERT_TRUE(library.getProjectById("p_b", info_b));
    TEST_ASSERT_FALSE(info_b.path_conflict);
    TEST_ASSERT_TRUE(library.projectFolderExists(info_b));
    TEST_ASSERT_EQUAL_STRING("text of B\n", readFile("Projects/p_b/manuscript.md").c_str());

    // The entry of A stays in the file with its path
    TEST_ASSERT_EQUAL(ESP_OK, library.flush());
    TEST_ASSERT_TRUE(squeezed(kLibrary).find("\"id\":\"p_a\",\"name\":\"A\",\"path\":\"Projects/p_b/\"") != std::string::npos);
    // A scan of the card (after the loss of the file) lists A again with the folder of its id
    removeFile(kLibrary);
    library.reset();
    TEST_ASSERT_EQUAL(ESP_OK, library.load());
    TEST_ASSERT_TRUE(library.getProjectById("p_a", info_a));
    TEST_ASSERT_FALSE(info_a.path_conflict);
}

// A wrong path that an update brings goes through the same check.
void test_an_update_with_a_conflicting_path_is_marked() {
    ProjectLibrary& library = ProjectLibrary::getInstance();
    TEST_ASSERT_EQUAL(ESP_OK, library.load());
    std::string id;
    TEST_ASSERT_EQUAL(ESP_OK, library.createProject("Notes", id));
    ProjectInfo info;
    TEST_ASSERT_TRUE(library.getProjectById(id, info));
    info.path = "Projects/somewhere_else/";
    TEST_ASSERT_EQUAL(ESP_OK, library.updateProject(info));
    TEST_ASSERT_TRUE(library.getProjectById(id, info));
    TEST_ASSERT_TRUE(info.path_conflict);
    TEST_ASSERT_FALSE(library.projectFolderExists(info));
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_STATE, library.archiveProject(id));
}

// An id is a part of a path. An id with other characters opens no folder, whatever the
// entry says, and the device writes nothing outside the Projects folder.
void test_an_id_with_other_characters_opens_no_folder() {
    writeFile(kLibrary,
              "{\"version\": 1, \"projects\": ["
              "{\"id\": \"../escape\", \"name\": \"E\", \"path\": \"Projects/escape/\"},"
              "{\"id\": \"p b\", \"name\": \"S\", \"path\": \"Projects/p_b/\"}]}");
    writeFile("Projects/escape/project.json", "{\"name\": \"E\"}");
    writeFile("Projects/escape/manuscript.md", "text of E\n");

    ProjectLibrary& library = ProjectLibrary::getInstance();
    TEST_ASSERT_EQUAL(ESP_OK, library.load());
    TEST_ASSERT_TRUE(logged('W', "id that is not valid"));

    ProjectInfo info;
    TEST_ASSERT_TRUE(library.getProjectById("../escape", info));
    TEST_ASSERT_FALSE(library.projectFolderExists(info));
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, library.archiveProject("../escape"));
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, library.updateProjectSavedState("../escape", 1, "x"));
    // The entry is still in the file: the user can look at it on a computer
    TEST_ASSERT_EQUAL(ESP_OK, library.flush());
    TEST_ASSERT_TRUE(squeezed(kLibrary).find("\"id\":\"../escape\"") != std::string::npos);
    TEST_ASSERT_TRUE(fileExists("Projects/escape/manuscript.md"));
    TEST_ASSERT_EQUAL(0, rootFiles().size() - 1);  // only library.json in the root
    TEST_ASSERT_TRUE(isValidProjectId("p_1a2B3c4D-xy_z"));
    TEST_ASSERT_FALSE(isValidProjectId(""));
    TEST_ASSERT_FALSE(isValidProjectId("a/b"));
    TEST_ASSERT_FALSE(isValidProjectId("a.b"));
    TEST_ASSERT_FALSE(isValidProjectId(std::string(65, 'a')));
}

// A folder in Projects that the firmware did not make is not a project. A scan of the card
// does not list it.
void test_a_scan_skips_folders_that_are_not_projects() {
    writeFile("Projects/my notes/project.json", "{\"name\": \"Notes\"}");
    writeFile("Projects/p_ok/project.json", "{\"name\": \"OK\"}");
    ProjectLibrary& library = ProjectLibrary::getInstance();
    TEST_ASSERT_EQUAL(ESP_OK, library.load());  // no library.json: the list comes from the card
    TEST_ASSERT_EQUAL(1, projectIds().size());
    TEST_ASSERT_EQUAL_STRING("p_ok", projectIds()[0].c_str());
    TEST_ASSERT_TRUE(logged('W', "not a project of the device"));
}

void test_duplicate_ids_stay_blocked_after_library_rewrite() {
    writeFile(kLibrary, R"({"projects":[{"id":"p_a","name":"First"},{"id":"p_a","name":"Second"}]})");
    writeFile("Projects/p_a/manuscript.md", "original");
    auto& library = ProjectLibrary::getInstance();
    for (int pass = 0; pass < 2; ++pass) {
        library.reset();
        TEST_ASSERT_EQUAL(ESP_OK, library.load());
        TEST_ASSERT_EQUAL(2, library.getProjects().size());
        TEST_ASSERT_FALSE(library.canAccessProject("p_a"));
        for (const auto& entry : library.getProjects()) {
            TEST_ASSERT_FALSE(library.projectFolderExists(entry));
            TEST_ASSERT_EQUAL(ESP_ERR_INVALID_STATE, library.updateProject(entry));
        }
        TEST_ASSERT_EQUAL(ESP_ERR_INVALID_STATE, library.archiveProject("p_a"));
        TEST_ASSERT_EQUAL(ESP_ERR_INVALID_STATE, library.updateProjectSavedState("p_a", 1, ""));
        TEST_ASSERT_EQUAL(ESP_ERR_INVALID_STATE, library.touchProjectOpened("p_a", ""));
        TEST_ASSERT_EQUAL(ESP_ERR_INVALID_STATE, library.updateProjectWordCount("p_a", 7));
        TEST_ASSERT_EQUAL(ESP_OK, library.save());
        TEST_ASSERT_EQUAL_STRING("original", readFile("Projects/p_a/manuscript.md").c_str());
    }
}

void test_case_aliases_are_ambiguous_on_fat() {
    writeFile(kLibrary, R"({"projects":[{"id":"p_a","name":"A"},{"id":"P_A","name":"B"}]})");
    auto& library = ProjectLibrary::getInstance();
    TEST_ASSERT_EQUAL(ESP_OK, library.load());
    for (const auto& entry : library.getProjects()) TEST_ASSERT_FALSE(hasUsableFolder(entry));
}

void test_create_never_claims_an_unlisted_folder() {
    auto& library = ProjectLibrary::getInstance();
    TEST_ASSERT_EQUAL(ESP_OK, library.load());
    resetRandom();
    char path[80];
    snprintf(path, sizeof(path), "Projects/p_%08x/", static_cast<unsigned>(esp_random()));
    const std::string folder(path);
    writeFile(folder + "manuscript.md", "original");
    writeFile(folder + "autosave.new", "recovered");
    resetRandom();
    failCall(Op::Open, "project.json.tmp", 1, EIO);
    std::string id;
    TEST_ASSERT_NOT_EQUAL(ESP_OK, library.createProject("New", id));
    TEST_ASSERT_TRUE(fileExists(folder + "manuscript.md"));
    TEST_ASSERT_EQUAL_STRING("original", readFile(folder + "manuscript.md").c_str());
    TEST_ASSERT_EQUAL_STRING("recovered", readFile(folder + "autosave.new").c_str());
    resetRandom();
    TEST_ASSERT_EQUAL(ESP_OK, library.createProject("Retry", id));
    TEST_ASSERT_EQUAL_STRING("original", readFile(folder + "manuscript.md").c_str());
}

void test_create_rolls_back_snapshot_directory_failure() {
    auto& library = ProjectLibrary::getInstance();
    TEST_ASSERT_EQUAL(ESP_OK, library.load());
    failCall(Op::Mkdir, "snapshots", 1, EIO);
    std::string id;
    TEST_ASSERT_EQUAL(ESP_FAIL, library.createProject("New", id));
    TEST_ASSERT_TRUE(listDir("Projects").empty());
}

void test_create_rolls_back_library_failure_without_losing_pending_edits() {
    auto& library = ProjectLibrary::getInstance();
    TEST_ASSERT_EQUAL(ESP_OK, library.load());
    std::string original, id;
    TEST_ASSERT_EQUAL(ESP_OK, library.createProject("First", original));
    TEST_ASSERT_EQUAL(ESP_OK, library.updateProjectWordCount(original, 42));
    failCall(Op::Open, "library.json.tmp", 1, EIO);
    TEST_ASSERT_EQUAL(ESP_FAIL, library.createProject("Second", id));
    TEST_ASSERT_EQUAL(1, listDir("Projects").size());
    TEST_ASSERT_EQUAL_STRING(original.c_str(), library.getLastOpenedProjectId().c_str());
    TEST_ASSERT_EQUAL(ESP_OK, library.flush());
    library.reset();
    TEST_ASSERT_EQUAL(ESP_OK, library.load());
    TEST_ASSERT_EQUAL(1, library.getProjects().size());
    TEST_ASSERT_EQUAL(42, library.getProjects().front().total_words);
}

void test_update_project_saved_state_writes_the_time_and_the_words() {
    ProjectLibrary& library = ProjectLibrary::getInstance();
    TEST_ASSERT_EQUAL(ESP_OK, library.load());
    std::string id;
    TEST_ASSERT_EQUAL(ESP_OK, library.createProject("Notes", id));
    TEST_ASSERT_EQUAL(ESP_OK, library.updateProjectSavedState(id, 321, "2026-12-20T10:00:00Z"));
    TEST_ASSERT_TRUE(squeezed("Projects/" + id + "/project.json").find("\"last_saved_utc\":\"2026-12-20T10:00:00Z\"") != std::string::npos);
    ProjectInfo info;
    TEST_ASSERT_TRUE(library.getProjectById(id, info));
    TEST_ASSERT_EQUAL(321, info.total_words);
    TEST_ASSERT_TRUE(squeezed(kLibrary).find("\"total_words\":321") != std::string::npos);
}

// The library cannot be written. The change stays in memory as a change that is not on the
// card; `flush` writes it when the card takes the write.
void test_library_keeps_the_dirty_state_when_the_write_fails() {
    ProjectLibrary& library = ProjectLibrary::getInstance();
    TEST_ASSERT_EQUAL(ESP_OK, library.load());
    std::string id;
    TEST_ASSERT_EQUAL(ESP_OK, library.createProject("Notes", id));
    const std::string before = readFile(kLibrary);

    failCall(Op::Open, kLibrary + ".tmp", 1, EIO);
    TEST_ASSERT_EQUAL(ESP_OK, library.updateProjectWordCount(id, 55));
    TEST_ASSERT_EQUAL(ESP_FAIL, library.flush());
    TEST_ASSERT_EQUAL_STRING(before.c_str(), readFile(kLibrary).c_str());
    TEST_ASSERT_TRUE(logged('E', "Cannot write library.json"));

    // The change is still in memory and goes to the card with the next flush
    ProjectInfo info;
    TEST_ASSERT_TRUE(library.getProjectById(id, info));
    TEST_ASSERT_EQUAL(55, info.total_words);
    TEST_ASSERT_EQUAL(ESP_OK, library.flush());
    TEST_ASSERT_TRUE(squeezed(kLibrary).find("\"total_words\":55") != std::string::npos);

    // Nothing is dirty now: the next flush does not open the file
    clearCalls();
    TEST_ASSERT_EQUAL(ESP_OK, library.flush());
    TEST_ASSERT_EQUAL(0, countOp(Op::Open));
}

void test_damaged_settings_keeps_recovery_files_when_backup_rename_fails(void) {
    writeFile("settings.json", "{broken");
    writeFile("settings.json.old", "{\"version\":1,\"theme_id\":\"dracula\"}");

    failCall(Op::Rename, "settings.json", 1, EIO);
    failCall(Op::Rename, "settings.json", 2, EIO);
    AppSettings s;
    TEST_ASSERT_EQUAL(ESP_FAIL, SettingsStore::getInstance().load(s));

    // The valid .old file must still exist and recover on the next load.
    TEST_ASSERT_TRUE(fileExists("settings.json.old"));
    TEST_ASSERT_EQUAL(ESP_OK, SettingsStore::getInstance().load(s));
    TEST_ASSERT_EQUAL_STRING("dracula", s.theme_id.c_str());
}

void test_unrelated_sdcard_and_root_paths_are_conflicts(void) {
    writeFile("library.json",
              "{\"version\":1,\"projects\":["
              "{\"id\":\"p_1\",\"name\":\"One\",\"path\":\"/sdcard/Scribe/\"},"
              "{\"id\":\"p_2\",\"name\":\"Two\",\"path\":\"/\"}"
              "]}");
    ProjectLibrary& lib = ProjectLibrary::getInstance();
    TEST_ASSERT_EQUAL(ESP_OK, lib.load());
    TEST_ASSERT_FALSE(lib.canAccessProject("p_1"));
    TEST_ASSERT_FALSE(lib.canAccessProject("p_2"));
}

void test_archive_project_rolls_back_when_library_save_fails(void) {
    ProjectLibrary& lib = ProjectLibrary::getInstance();
    TEST_ASSERT_EQUAL(ESP_OK, lib.load());
    std::string id;
    TEST_ASSERT_EQUAL(ESP_OK, lib.createProject("Keep Me", id));
    const std::string orig_ms = "Projects/" + id + "/manuscript.md";
    TEST_ASSERT_TRUE(fileExists(orig_ms));

    // Fail opening library.json.tmp during save() after the folder moved.
    failCall(Op::Open, ".tmp", 1, EIO);
    TEST_ASSERT_NOT_EQUAL(ESP_OK, lib.archiveProject(id));

    // Folder and library entry must both be rolled back.
    TEST_ASSERT_TRUE(fileExists(orig_ms));
    ProjectInfo info;
    TEST_ASSERT_TRUE(lib.getProjectById(id, info));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_settings_save_and_load);
    RUN_TEST(test_settings_load_of_a_missing_file_makes_defaults_and_a_file);
    RUN_TEST(test_settings_load_reports_an_error_when_the_open_fails);
    RUN_TEST(test_settings_load_clamps_the_values);
    RUN_TEST(test_settings_load_keeps_each_keyboard_layout_and_rejects_the_others);
    RUN_TEST(test_settings_load_of_a_damaged_file_keeps_a_copy);
    RUN_TEST(test_settings_save_keeps_the_file_when_the_write_fails);
    RUN_TEST(test_settings_save_fails_on_a_card_in_usb_drive_mode);
    RUN_TEST(test_settings_save_keeps_the_file_when_the_old_file_cannot_move);
    RUN_TEST(test_a_lost_settings_file_comes_back_at_the_next_start);
    RUN_TEST(test_settings_load_takes_the_complete_temporary_file_of_a_stopped_write);
    RUN_TEST(test_settings_load_of_a_damaged_file_uses_the_previous_file);
    RUN_TEST(test_settings_ignores_a_temporary_file_of_a_crash);
    RUN_TEST(test_a_file_over_the_limit_stays_on_the_card);
    RUN_TEST(test_power_cut_inside_a_settings_write);
    RUN_TEST(test_power_cut_inside_a_library_write);
    RUN_TEST(test_session_state_save_and_load);
    RUN_TEST(test_session_state_load_of_a_missing_file_leaves_the_state);
    RUN_TEST(test_session_state_save_keeps_the_file_when_the_write_fails);
    RUN_TEST(test_session_state_reports_a_broken_read_as_an_error);
    RUN_TEST(test_session_state_comes_back_from_the_old_file);
    RUN_TEST(test_library_load_on_an_empty_card);
    RUN_TEST(test_create_project_and_load_after_a_restart);
    RUN_TEST(test_create_project_refuses_an_empty_and_a_duplicate_name);
    RUN_TEST(test_create_project_fails_when_the_card_refuses_the_folder);
    RUN_TEST(test_a_failed_create_leaves_no_folder);
    RUN_TEST(test_a_failed_create_whose_folder_stays_is_listed_by_a_scan);
    RUN_TEST(test_archive_project_moves_the_folder_and_updates_the_library);
    RUN_TEST(test_archive_project_fails_when_the_folder_cannot_move);
    RUN_TEST(test_library_load_of_a_damaged_file_lists_the_projects_on_the_card);
    RUN_TEST(test_library_comes_back_from_the_old_file);
    RUN_TEST(test_project_json_comes_back_from_the_old_file);
    RUN_TEST(test_a_scan_reads_project_json_from_the_complete_temporary_file);
    RUN_TEST(test_library_load_normalizes_the_paths);
    RUN_TEST(test_a_conflicting_path_is_rejected_before_writes);
    RUN_TEST(test_an_update_with_a_conflicting_path_is_marked);
    RUN_TEST(test_an_id_with_other_characters_opens_no_folder);
    RUN_TEST(test_a_scan_skips_folders_that_are_not_projects);
    RUN_TEST(test_duplicate_ids_stay_blocked_after_library_rewrite);
    RUN_TEST(test_case_aliases_are_ambiguous_on_fat);
    RUN_TEST(test_create_never_claims_an_unlisted_folder);
    RUN_TEST(test_create_rolls_back_snapshot_directory_failure);
    RUN_TEST(test_create_rolls_back_library_failure_without_losing_pending_edits);
    RUN_TEST(test_update_project_saved_state_writes_the_time_and_the_words);
    RUN_TEST(test_library_keeps_the_dirty_state_when_the_write_fails);
    RUN_TEST(test_damaged_settings_keeps_recovery_files_when_backup_rename_fails);
    RUN_TEST(test_unrelated_sdcard_and_root_paths_are_conflicts);
    RUN_TEST(test_archive_project_rolls_back_when_library_save_fails);
    return UNITY_END();
}
