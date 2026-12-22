#include "project_library.h"
#include "storage_manager.h"
#include "file_utils.h"
#include "file_io.h"
#include "../scribe_utils/string_utils.h"
#include <esp_log.h>
#include <cJSON.h>
#include <sys/stat.h>
#include <dirent.h>
#include <errno.h>
#include <ctime>
#include <algorithm>
#include <cstring>
#include <strings.h>
#include <esp_random.h>
#include <inttypes.h>

static const char* TAG = "SCRIBE_LIBRARY";

namespace {

std::string isoTime(time_t t) {
    struct tm tm_info;
    gmtime_r(&t, &tm_info);
    char buf[32];
    strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", &tm_info);
    return std::string(buf);
}

// Seconds since 1970-01-01T00:00:00Z of a time in UTC. `month` is 1 to 12.
time_t utcTimestamp(int year, int month, int day, int hour, int minute, int second) {
    // The number of days since 1970-01-01 (the algorithm of Howard Hinnant)
    year -= month <= 2;
    const int era = (year >= 0 ? year : year - 399) / 400;
    const unsigned year_of_era = static_cast<unsigned>(year - era * 400);
    const unsigned day_of_year =
        (153 * static_cast<unsigned>(month + (month > 2 ? -3 : 9)) + 2) / 5 +
        static_cast<unsigned>(day) - 1;
    const unsigned day_of_era = year_of_era * 365 + year_of_era / 4 - year_of_era / 100 + day_of_year;
    const long long days = static_cast<long long>(era) * 146097 + day_of_era - 719468;
    return static_cast<time_t>(days * 86400 + hour * 3600 + minute * 60 + second);
}

// The list shows the project that opened last as the first project. The clock can be wrong
// (earlier than an open time on record). Then the function gives the project a time that is
// one second after the newest time on record.
std::string timeAfterNewest(const std::string& opened_utc, const std::string& newest_utc) {
    if (newest_utc.empty() || opened_utc > newest_utc) {
        return opened_utc;
    }

    int year = 0;
    int month = 0;
    int day = 0;
    int hour = 0;
    int minute = 0;
    int second = 0;
    const int fields = sscanf(newest_utc.c_str(), "%d-%d-%dT%d:%d:%dZ", &year, &month, &day,
                              &hour, &minute, &second);
    if (fields != 6) {
        return opened_utc;
    }
    return isoTime(utcTimestamp(year, month, day, hour, minute, second) + 1);
}

}  // namespace

std::string getProjectDir(const std::string& project_id) {
    return std::string(SCRIBE_PROJECTS_DIR) + "/" + project_id;
}

bool isValidProjectId(const std::string& id) {
    if (id.empty() || id.size() > 64) {
        return false;
    }
    for (const char c : id) {
        const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                        c == '_' || c == '-';
        if (!ok) {
            return false;
        }
    }
    return true;
}

bool hasUsableFolder(const ProjectInfo& project) {
    return isValidProjectId(project.id) && !project.path_conflict && !project.duplicate_id;
}

namespace {

// True when `path` is there and is not the folder of the id
bool pathConflicts(const ProjectInfo& project) {
    return !project.path.empty() && project.path != std::string("Projects/") + project.id + "/";
}

// Read project.json. When a write of the file stopped before the new file was in place, the
// complete temporary file, or the previous file, comes back first.
esp_err_t readProjectJson(const std::string& path, std::string& content) {
    esp_err_t ret = scribe::readWholeFile(path, content, scribe::kMaxProjectJsonBytes);
    if (ret == ESP_ERR_NOT_FOUND &&
        scribe::recoverAtomicWrite(path, scribe::isCompleteJson, scribe::kMaxProjectJsonBytes) !=
            scribe::FileRecovery::None) {
        ret = scribe::readWholeFile(path, content, scribe::kMaxProjectJsonBytes);
    }
    return ret;
}

// Remove what `createProject` made of a project that it could not complete. The id was new,
// thus nothing else refers to the folder. A file that does not go away stays: a scan of the
// card lists it with the name of the folder, as before.
void removeIncompleteProject(const std::string& path) {
    const char* files[] = {"project.json",      "project.json.tmp", "project.json.old",
                           "manuscript.md",     "manuscript.md.tmp", "manuscript.md.old",
                           nullptr};
    for (int i = 0; files[i] != nullptr; i++) {
        scribe::ioUnlink((path + "/" + files[i]).c_str());
    }
    scribe::ioRmdir((path + "/snapshots").c_str());
    if (scribe::ioRmdir(path.c_str()) != 0) {
        ESP_LOGW(TAG, "The folder %s stays on the card: errno %d", path.c_str(), errno);
    }
}

}  // namespace

ProjectLibrary& ProjectLibrary::getInstance() {
    static ProjectLibrary instance;
    return instance;
}

esp_err_t ProjectLibrary::load() {
    std::lock_guard<std::recursive_mutex> lock(mutex_);

    filepath_ = SCRIBE_LIBRARY_JSON;
    library_ = Library{};
    dirty_ = false;

    std::string content;
    esp_err_t ret = scribe::readWholeFile(filepath_, content, scribe::kMaxLibraryBytes);
    if (ret == ESP_ERR_NOT_FOUND) {
        // A write of the library stopped before the new file was in place. The complete text
        // of that write, or the previous file, comes back before the list comes from the card.
        if (scribe::recoverAtomicWrite(filepath_, scribe::isCompleteJson, scribe::kMaxLibraryBytes) !=
            scribe::FileRecovery::None) {
            ret = scribe::readWholeFile(filepath_, content, scribe::kMaxLibraryBytes);
        }
    }
    if (ret == ESP_ERR_NOT_FOUND) {
        if (scribe::pathExists(filepath_ + ".old") || scribe::pathExists(filepath_ + ".tmp")) {
            ESP_LOGE(TAG, "library.json is missing and its recovery copy could not be restored");
            return ESP_FAIL;
        }
        ESP_LOGW(TAG, "library.json not found, creating new");
        addProjectsFromCard();
        return save();
    }
    if (ret != ESP_OK) {
        return ret;
    }

    cJSON* root = cJSON_Parse(content.c_str());
    if (!root) {
        // Keep the damaged file. The user can repair it on a computer.
        ESP_LOGE(TAG, "Failed to parse library.json");
        std::string backup = filepath_ + ".bak";
        scribe::ioUnlink(backup.c_str());
        bool moved = scribe::ioRename(filepath_.c_str(), backup.c_str()) == 0;
        if (!moved && scribe::findNewFilePath(filepath_ + ".bak", "", backup)) {
            moved = scribe::ioRename(filepath_.c_str(), backup.c_str()) == 0;
        }
        if (!moved) {
            ESP_LOGE(TAG, "Cannot move damaged library.json aside; keeping recovery files intact");
            return ESP_FAIL;
        }

        // The file of a stopped write can be there: the complete temporary file, or the
        // previous file. The device uses that file before it makes the list from the card.
        content.clear();
        if (scribe::recoverAtomicWrite(filepath_, scribe::isCompleteJson, scribe::kMaxLibraryBytes) !=
                scribe::FileRecovery::None &&
            scribe::readWholeFile(filepath_, content, scribe::kMaxLibraryBytes) == ESP_OK) {
            root = cJSON_Parse(content.c_str());
        }
        if (!root) {
            addProjectsFromCard();
            return save();
        }
    }

    cJSON* ver = cJSON_GetObjectItem(root, "version");
    library_.version = cJSON_IsNumber(ver) ? ver->valueint : 1;

    cJSON* last_id = cJSON_GetObjectItem(root, "last_open_project_id");
    library_.last_open_project_id = cJSON_IsString(last_id) ? last_id->valuestring : "";

    cJSON* projects = cJSON_GetObjectItem(root, "projects");
    if (cJSON_IsArray(projects)) {
        cJSON* proj = nullptr;
        cJSON_ArrayForEach(proj, projects) {
            cJSON* id = cJSON_GetObjectItem(proj, "id");
            cJSON* name = cJSON_GetObjectItem(proj, "name");
            if (!cJSON_IsString(id) || !id->valuestring || !cJSON_IsString(name) ||
                !name->valuestring) {
                continue;
            }

            ProjectInfo info;
            info.id = id->valuestring;
            info.name = name->valuestring;

            if (!isValidProjectId(info.id)) {
                // The id is a part of a path. A file that a computer changed can have any text
                // here. The entry stays in the file, but no function of this class opens a
                // folder for it.
                ESP_LOGW(TAG, "The project \"%s\" has an id that is not valid: no folder is used",
                         info.id.c_str());
            } else if (auto* previous = findFolderOwner(info.id)) {
                // Preserve both records through unrelated library writes. FAT aliases
                // differently cased IDs, and neither record is authoritative.
                previous->duplicate_id = true;
                info.duplicate_id = true;
                ESP_LOGW(TAG, "Ambiguous project id %s. Folder access blocked.", info.id.c_str());
            }

            cJSON* path = cJSON_GetObjectItem(proj, "path");
            if (cJSON_IsString(path) && path->valuestring) {
                info.path = path->valuestring;
            } else {
                info.path = std::string("Projects/") + info.id + "/";
            }
            const bool had_nonempty_path = !info.path.empty();
            {
                const std::string base = std::string(SCRIBE_BASE_PATH) + "/";
                if (info.path.rfind(base, 0) == 0) {
                    info.path = info.path.substr(base.size());
                } else if (info.path.rfind("/sdcard/", 0) == 0) {
                    size_t idx = info.path.find("Scribe/");
                    if (idx != std::string::npos) {
                        info.path = info.path.substr(idx + strlen("Scribe/"));
                    }
                }
                if (!info.path.empty() && info.path[0] == '/') {
                    info.path.erase(0, 1);
                }
                if (!info.path.empty() && info.path.back() != '/') {
                    info.path.push_back('/');
                }
            }
            // The entry must name the folder of its id. An entry that names another folder
            // is a conflict: it stays in the file, and nothing reads or writes for it.
            info.path_conflict = (had_nonempty_path && info.path.empty()) || pathConflicts(info);
            if (info.path_conflict) {
                ESP_LOGW(TAG, "The project %s says that its folder is %s. The device uses no folder for it until the entry says the folder of its id.",
                         info.id.c_str(), info.path.c_str());
            }

            cJSON* last_opened = cJSON_GetObjectItem(proj, "last_opened_utc");
            info.last_opened_utc = (cJSON_IsString(last_opened) && last_opened->valuestring)
                                       ? last_opened->valuestring
                                       : "";

            cJSON* total_words = cJSON_GetObjectItem(proj, "total_words");
            info.total_words = (cJSON_IsNumber(total_words) && total_words->valuedouble > 0)
                                   ? static_cast<size_t>(total_words->valuedouble)
                                   : 0;

            library_.projects.push_back(info);
        }
    }

    cJSON_Delete(root);
    sortProjects();
    ESP_LOGI(TAG, "Loaded library with %zu projects", library_.projects.size());
    return ESP_OK;
}

// Make the project list from the project folders on the card. The function adds the
// projects that the library does not know.
void ProjectLibrary::addProjectsFromCard() {
    DIR* dir = scribe::ioOpenDir(SCRIBE_PROJECTS_DIR);
    if (!dir) {
        return;
    }

    struct dirent* entry;
    while ((entry = scribe::ioReadDir(dir)) != nullptr) {
        const std::string folder_name = entry->d_name;
        if (folder_name.empty() || folder_name == "." || folder_name == "..") {
            continue;
        }
        if (!isValidProjectId(folder_name)) {
            // A folder that the firmware did not make. It stays on the card for the user.
            ESP_LOGW(TAG, "The folder %s in Projects is not a project of the device", folder_name.c_str());
            continue;
        }
        const std::string folder = std::string(SCRIBE_PROJECTS_DIR) + "/" + folder_name;
        struct stat st;
        if (scribe::ioStat(folder.c_str(), &st) != 0 || !S_ISDIR(st.st_mode) || findFolderOwner(folder_name)) {
            continue;
        }

        ProjectInfo info;
        info.id = folder_name;
        info.name = folder_name;
        info.path = std::string("Projects/") + folder_name + "/";

        std::string content;
        if (readProjectJson(folder + "/project.json", content) == ESP_OK) {
            cJSON* root = cJSON_Parse(content.c_str());
            if (root) {
                cJSON* name = cJSON_GetObjectItem(root, "name");
                if (cJSON_IsString(name) && name->valuestring && name->valuestring[0]) {
                    info.name = name->valuestring;
                }
                cJSON* last_saved = cJSON_GetObjectItem(root, "last_saved_utc");
                if (cJSON_IsString(last_saved) && last_saved->valuestring) {
                    info.last_opened_utc = last_saved->valuestring;
                }
                cJSON* created = cJSON_GetObjectItem(root, "created_utc");
                if (info.last_opened_utc.empty() && cJSON_IsString(created) &&
                    created->valuestring) {
                    info.last_opened_utc = created->valuestring;
                }
                cJSON_Delete(root);
            }
        }

        ESP_LOGI(TAG, "Added project %s from the card", info.id.c_str());
        library_.projects.push_back(info);
    }
    scribe::ioCloseDir(dir);
}

void ProjectLibrary::reset() {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    library_ = Library{};
    dirty_ = false;
}

esp_err_t ProjectLibrary::save() {
    std::lock_guard<std::recursive_mutex> lock(mutex_);

    if (filepath_.empty()) {
        return ESP_ERR_INVALID_STATE;
    }
    StorageManager& storage = StorageManager::getInstance();
    if (!storage.isMounted() || storage.isSuspended()) {
        return ESP_ERR_INVALID_STATE;
    }
    esp_err_t dir_ret = storage.ensureDirectories();
    if (dir_ret != ESP_OK) {
        ESP_LOGE(TAG, "Storage dirs unavailable: %s", esp_err_to_name(dir_ret));
        return dir_ret;
    }

    sortProjects();
    cJSON* root = cJSON_CreateObject();
    cJSON_AddNumberToObject(root, "version", library_.version);
    cJSON_AddStringToObject(root, "last_open_project_id", library_.last_open_project_id.c_str());

    cJSON* projects = cJSON_CreateArray();
    for (const auto& proj : library_.projects) {
        cJSON* p = cJSON_CreateObject();
        cJSON_AddStringToObject(p, "id", proj.id.c_str());
        cJSON_AddStringToObject(p, "name", proj.name.c_str());
        cJSON_AddStringToObject(p, "path", proj.path.c_str());
        cJSON_AddStringToObject(p, "last_opened_utc", proj.last_opened_utc.c_str());
        cJSON_AddNumberToObject(p, "total_words", static_cast<double>(proj.total_words));
        cJSON_AddItemToArray(projects, p);
    }
    cJSON_AddItemToObject(root, "projects", projects);

    char* json_str = cJSON_Print(root);
    cJSON_Delete(root);
    if (!json_str) {
        return ESP_ERR_NO_MEM;
    }

    esp_err_t ret = scribe::writeFileAtomically(filepath_, json_str, strlen(json_str));
    free(json_str);
    if (ret == ESP_OK) {
        dirty_ = false;
    } else {
        ESP_LOGE(TAG, "Cannot write library.json: %s", esp_err_to_name(ret));
    }
    return ret;
}

esp_err_t ProjectLibrary::flush() {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (!dirty_) {
        return ESP_OK;
    }
    return save();
}

std::vector<ProjectInfo> ProjectLibrary::getProjects() const {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    // The function returns a copy. Put the project that opened last at the first position.
    std::vector<ProjectInfo> projects = library_.projects;
    std::stable_sort(projects.begin(), projects.end(),
                     [](const ProjectInfo& a, const ProjectInfo& b) {
                         return a.last_opened_utc > b.last_opened_utc;
                     });
    return projects;
}

std::string ProjectLibrary::getLastOpenedProjectId() const {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    return library_.last_open_project_id;
}

bool ProjectLibrary::getProjectById(const std::string& id, ProjectInfo& out) const {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    for (const ProjectInfo& project : library_.projects) {
        if (project.id == id) {
            out = project;
            return true;
        }
    }
    return false;
}

bool ProjectLibrary::projectFolderExists(const ProjectInfo& project) const {
    // The folder comes from the id, and the entry must name that folder. An entry that points
    // at another folder, or that has an id that is not valid, opens no folder.
    if (!hasUsableFolder(project)) {
        return false;
    }
    const std::string folder = getProjectDir(project.id);
    struct stat st;
    return scribe::ioStat(folder.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

bool ProjectLibrary::canAccessProject(const std::string& id) const {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    for (const auto& entry : library_.projects) {
        if (entry.id == id) return projectFolderExists(entry);
    }
    return false;
}

esp_err_t ProjectLibrary::updateProject(const ProjectInfo& project) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    // The entry says whether its path is the folder of its id.
    auto* owner = findFolderOwner(project.id);
    if (owner && (owner->duplicate_id || owner->id != project.id)) return ESP_ERR_INVALID_STATE;
    ProjectInfo entry = project;
    entry.duplicate_id = false;
    entry.path_conflict = pathConflicts(entry);
    ProjectInfo* info = findProject(project.id);
    if (info) {
        *info = entry;
    } else {
        library_.projects.push_back(entry);
    }
    dirty_ = true;
    return save();
}

void ProjectLibrary::setLastOpenedProject(const std::string& id) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    library_.last_open_project_id = id;
    dirty_ = true;
}

esp_err_t ProjectLibrary::touchProjectOpened(const std::string& id, const std::string& opened_utc) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    ProjectInfo* info = findProject(id);
    if (!info) {
        return ESP_ERR_NOT_FOUND;
    }
    if (!hasUsableFolder(*info)) return ESP_ERR_INVALID_STATE;

    std::string newest;
    for (const ProjectInfo& project : library_.projects) {
        if (project.id != id && project.last_opened_utc > newest) {
            newest = project.last_opened_utc;
        }
    }

    info->last_opened_utc = timeAfterNewest(opened_utc, newest);
    library_.last_open_project_id = id;
    dirty_ = true;
    sortProjects();
    return ESP_OK;
}

esp_err_t ProjectLibrary::updateProjectWordCount(const std::string& id, size_t total_words) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    ProjectInfo* info = findProject(id);
    if (!info) {
        return ESP_ERR_NOT_FOUND;
    }
    if (!hasUsableFolder(*info)) return ESP_ERR_INVALID_STATE;
    info->total_words = total_words;
    dirty_ = true;
    return ESP_OK;
}

esp_err_t ProjectLibrary::updateProjectSavedState(const std::string& id, size_t total_words,
                                                  const std::string& last_saved_utc) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (!isValidProjectId(id)) {
        // Nothing is written for an id that is not valid.
        return ESP_ERR_INVALID_ARG;
    }
    ProjectInfo* info = findProject(id);
    if (!info) {
        return ESP_ERR_NOT_FOUND;
    }
    if (!hasUsableFolder(*info)) {
        // The entry names another folder. Nothing is written until the entry is repaired.
        ESP_LOGW(TAG, "The save state of %s is not written: its folder mapping is ambiguous",
                 id.c_str());
        return ESP_ERR_INVALID_STATE;
    }
    info->total_words = total_words;
    dirty_ = true;

    // Set the time of the last save in project.json
    const std::string project_json_path = getProjectDir(id) + "/project.json";
    std::string content;
    if (readProjectJson(project_json_path, content) != ESP_OK) {
        ESP_LOGW(TAG, "project.json not found for %s", id.c_str());
        return save();
    }

    cJSON* root = cJSON_Parse(content.c_str());
    if (!root) {
        ESP_LOGW(TAG, "Cannot read project.json of %s", id.c_str());
        return save();
    }

    cJSON* last_saved = cJSON_GetObjectItem(root, "last_saved_utc");
    if (cJSON_IsString(last_saved)) {
        cJSON_SetValuestring(last_saved, last_saved_utc.c_str());
    } else {
        cJSON_AddStringToObject(root, "last_saved_utc", last_saved_utc.c_str());
    }

    char* json_str = cJSON_Print(root);
    cJSON_Delete(root);
    if (json_str) {
        esp_err_t ret = scribe::writeFileAtomically(project_json_path, json_str, strlen(json_str));
        free(json_str);
        if (ret != ESP_OK) {
            ESP_LOGW(TAG, "Cannot write project.json of %s", id.c_str());
        }
    }

    return save();
}

esp_err_t ProjectLibrary::createProject(const std::string& name, std::string& out_id) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);

    std::string trimmed = trim(name);
    if (trimmed.empty()) {
        return ESP_ERR_INVALID_ARG;
    }

    // Check for duplicate names
    for (const auto& p : library_.projects) {
        if (p.name == trimmed) {
            ESP_LOGW(TAG, "Project with name '%s' already exists", name.c_str());
            return ESP_ERR_INVALID_ARG;
        }
    }

    StorageManager& storage = StorageManager::getInstance();
    if (!storage.isMounted() || storage.isSuspended()) {
        return ESP_ERR_INVALID_STATE;
    }

    // Only a successful mkdir grants ownership. An unlisted folder may
    // contain a manuscript from another card or an interrupted library write.
    std::string id;
    std::string path;
    for (int attempt = 0; attempt < 8; ++attempt) {
        char buf[32];
        snprintf(buf, sizeof(buf), "p_%08" PRIx32, esp_random());
        if (findFolderOwner(buf)) continue;
        path = getProjectDir(buf);
        if (scribe::ioMkdir(path.c_str(), 0755) == 0) {
            id = buf;
            break;
        }
        if (errno == EEXIST) continue;
        ESP_LOGE(TAG, "Failed to create directory %s: %s", path.c_str(), strerror(errno));
        return ESP_FAIL;
    }
    if (id.empty()) return ESP_ERR_INVALID_STATE;
    if (scribe::ioMkdir((path + "/snapshots").c_str(), 0755) != 0) {
        // No files of ours exist yet. Only remove the empty parent we made.
        scribe::ioRmdir(path.c_str());
        return ESP_FAIL;
    }
    const std::string time_text = isoTime(time(nullptr));

    // Create project.json
    cJSON* proj_json = cJSON_CreateObject();
    cJSON_AddNumberToObject(proj_json, "version", 1);
    cJSON_AddStringToObject(proj_json, "id", id.c_str());
    cJSON_AddStringToObject(proj_json, "name", trimmed.c_str());
    cJSON_AddStringToObject(proj_json, "created_utc", time_text.c_str());
    cJSON_AddStringToObject(proj_json, "last_saved_utc", time_text.c_str());
    cJSON_AddNullToObject(proj_json, "last_synced_utc");

    cJSON* backup = cJSON_CreateObject();
    cJSON_AddBoolToObject(backup, "enabled", false);
    cJSON_AddNullToObject(backup, "provider");
    cJSON_AddNullToObject(backup, "repo");
    cJSON_AddNullToObject(backup, "path");
    cJSON_AddNullToObject(backup, "sha");
    cJSON_AddNumberToObject(backup, "conflict_counter", 0);
    cJSON_AddItemToObject(proj_json, "backup", backup);

    char* json_str = cJSON_Print(proj_json);
    cJSON_Delete(proj_json);
    esp_err_t ret = ESP_ERR_NO_MEM;
    if (json_str) {
        ret = scribe::writeFileAtomically(path + "/project.json", json_str, strlen(json_str));
        free(json_str);
    }
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Cannot write project.json of %s", id.c_str());
        removeIncompleteProject(path);
        return ret;
    }

    // Create an empty manuscript
    ret = scribe::writeFileAtomically(path + "/manuscript.md", "", 0);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Cannot write the manuscript of %s", id.c_str());
        removeIncompleteProject(path);
        return ret;
    }

    // Add the project to the library. The project that opened last is the first in the list.
    ProjectInfo info;
    info.id = id;
    info.name = trimmed;
    info.path = std::string("Projects/") + id + "/";
    std::string newest;
    for (const ProjectInfo& project : library_.projects) {
        if (project.last_opened_utc > newest) {
            newest = project.last_opened_utc;
        }
    }
    info.last_opened_utc = timeAfterNewest(time_text, newest);
    info.total_words = 0;

    const auto previous_id = library_.last_open_project_id;
    const bool was_dirty = dirty_;
    library_.projects.push_back(info);
    library_.last_open_project_id = id;
    dirty_ = true;
    ret = save();
    if (ret != ESP_OK) {
        // save() sorts the vector before writing, so the new entry can be anywhere.
        auto& projects = library_.projects;
        projects.erase(std::remove_if(projects.begin(), projects.end(),
                                      [&id](const ProjectInfo& p) { return p.id == id; }),
                       projects.end());
        library_.last_open_project_id = previous_id;
        dirty_ = was_dirty;
        removeIncompleteProject(path);
        return ret;
    }

    out_id = id;
    ESP_LOGI(TAG, "Created project '%s' with ID %s", name.c_str(), id.c_str());
    return ESP_OK;
}

ProjectInfo* ProjectLibrary::findFolderOwner(const std::string& id) {
    for (auto& project : library_.projects) {
        if (strcasecmp(project.id.c_str(), id.c_str()) == 0) return &project;
    }
    return nullptr;
}

esp_err_t ProjectLibrary::archiveProject(const std::string& id) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (!isValidProjectId(id)) {
        // The id is a part of a path. No folder moves for an id that is not valid.
        return ESP_ERR_INVALID_ARG;
    }
    StorageManager& storage = StorageManager::getInstance();
    if (!storage.isMounted() || storage.isSuspended()) {
        return ESP_ERR_INVALID_STATE;
    }
    ProjectInfo* info = findProject(id);
    if (!info) {
        return ESP_ERR_NOT_FOUND;
    }
    if (!hasUsableFolder(*info)) {
        // The entry names another folder. No folder moves until the entry is repaired.
        ESP_LOGW(TAG, "The project %s is not archived: its folder mapping is ambiguous", id.c_str());
        return ESP_ERR_INVALID_STATE;
    }

    // Move the project folder to the Archive folder. The folder is the folder of the id,
    // whatever `path` says.
    const std::string old_path = getProjectDir(id);
    const std::string new_path = std::string(SCRIBE_ARCHIVE_DIR) + "/" + id;
    scribe::ioMkdir(SCRIBE_ARCHIVE_DIR, 0755);
    if (scribe::ioRename(old_path.c_str(), new_path.c_str()) != 0) {
        ESP_LOGE(TAG, "Failed to archive project %s: errno %d", id.c_str(), errno);
        return ESP_FAIL;
    }

    const ProjectInfo saved_info = *info;
    const std::string previous_last_open = library_.last_open_project_id;
    const bool was_dirty = dirty_;
    library_.projects.erase(std::remove_if(library_.projects.begin(), library_.projects.end(),
                                           [&id](const ProjectInfo& p) { return p.id == id; }),
                            library_.projects.end());
    if (library_.last_open_project_id == id) {
        library_.last_open_project_id.clear();
    }
    dirty_ = true;
    esp_err_t ret = save();
    if (ret != ESP_OK) {
        if (scribe::ioRename(new_path.c_str(), old_path.c_str()) == 0) {
            library_.projects.push_back(saved_info);
            sortProjects();
            library_.last_open_project_id = previous_last_open;
            dirty_ = was_dirty;
        }
    }
    return ret;
}

void ProjectLibrary::sortProjects() {
    // The order of projects with the same open time does not change.
    std::stable_sort(library_.projects.begin(), library_.projects.end(),
                     [](const ProjectInfo& a, const ProjectInfo& b) {
                         return a.last_opened_utc > b.last_opened_utc;
                     });
}

ProjectInfo* ProjectLibrary::findProject(const std::string& id) {
    auto it = std::find_if(library_.projects.begin(), library_.projects.end(),
                           [&id](const ProjectInfo& p) { return p.id == id; });
    return it != library_.projects.end() ? &(*it) : nullptr;
}
