#pragma once

#include <esp_err.h>
#include <mutex>
#include <string>
#include <vector>

// Project metadata. `path` is the path that older versions of the firmware wrote. The
// device does not use it for I/O: the folder of a project is `getProjectDir(info.id)`.
struct ProjectInfo {
    std::string id;
    std::string name;
    std::string path;
    std::string last_opened_utc;
    size_t total_words = 0;
    // True when `path` is not the folder of `id` after the load made one form of it. A file
    // that a computer or an older firmware changed can have such an entry. The entry stays in
    // the library file, but no function of this class reads or writes for the project until
    // the entry says the folder of its id. See `hasUsableFolder`.
    bool path_conflict = false;
    bool duplicate_id = false;  // Includes case aliases on FAT.
};

// True when the text can be the id of a project: one to 64 letters, digits, '_' or '-'.
// The id is a part of a path, thus no other character is acceptable.
bool isValidProjectId(const std::string& id);

// True when the entry names one folder without doubt: the id is valid, and `path` is the
// folder of the id (or empty). Every read and write of a project goes through this check.
bool hasUsableFolder(const ProjectInfo& project);

// Library JSON structure
struct Library {
    int version = 1;
    std::string last_open_project_id;
    std::vector<ProjectInfo> projects;
};

// Manages library.json and the project list.
//
// The UI task and the storage task call this class. Each public function locks the library,
// thus the callers need no lock. The functions that write to the card do their I/O inside
// the lock. Call them from the storage task when the document is open. The exceptions are
// `createProject` and `archiveProject`: they run once for each new or archived project.
class ProjectLibrary {
public:
    static ProjectLibrary& getInstance();

    // Read library.json from the card. When the file is missing or damaged, the function
    // makes the project list from the project folders on the card and writes a new file.
    esp_err_t load();

    // Forget all projects in memory. Call the function after a format of the card.
    void reset();

    // Write library.json to the card now
    esp_err_t save();

    // Write library.json when a change is not on the card yet. Call the function from the
    // storage task.
    esp_err_t flush();

    // All projects, the most recent first. The function returns a copy.
    std::vector<ProjectInfo> getProjects() const;

    // The project that was open last
    std::string getLastOpenedProjectId() const;

    // Get the data of one project. The function returns false when the project is unknown.
    bool getProjectById(const std::string& id, ProjectInfo& out) const;

    // True when the folder of the project is on the card. The folder is the folder of the
    // id of the project, whatever `path` says. False when the id is not valid.
    bool projectFolderExists(const ProjectInfo& project) const;
    // Recheck the current library and card when dispatching queued I/O.
    bool canAccessProject(const std::string& id) const;

    // Add or update a project in the library. The function writes the library file.
    esp_err_t updateProject(const ProjectInfo& project);

    // Set the project that was open last. The function does not write to the card.
    void setLastOpenedProject(const std::string& id);

    // Set the open time of a project. The project is then the first in the list. The function
    // does not write to the card.
    esp_err_t touchProjectOpened(const std::string& id, const std::string& opened_utc);

    // Set the word count of a project. The function does not write to the card.
    esp_err_t updateProjectWordCount(const std::string& id, size_t total_words);

    // Set the word count and the time of the last save. The function writes project.json in
    // the folder of the id, and the library file. An id that is not valid writes nothing.
    esp_err_t updateProjectSavedState(const std::string& id, size_t total_words,
                                      const std::string& last_saved_utc);

    // Create a new project folder with an empty manuscript, and add the project to the
    // library. The function writes to the card.
    esp_err_t createProject(const std::string& name, std::string& out_id);

    // Move the project folder to the Archive folder and remove the project from the library.
    // The folder is the folder of the id, whatever `path` says. The function returns
    // ESP_ERR_INVALID_ARG for an id that is not valid, and writes nothing then.
    esp_err_t archiveProject(const std::string& id);

private:
    ProjectLibrary() = default;
    ~ProjectLibrary() = default;

    mutable std::recursive_mutex mutex_;
    Library library_;
    std::string filepath_;
    bool dirty_ = false;

    ProjectInfo* findFolderOwner(const std::string& id);
    void sortProjects();
    ProjectInfo* findProject(const std::string& id);
    void addProjectsFromCard();
};

// The path of a project folder on the card: "/sdcard/Scribe/Projects/<id>"
std::string getProjectDir(const std::string& project_id);
