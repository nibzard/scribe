#pragma once

#include <esp_err.h>
#include <string>

// Copy the document to a new file in the export folder on the SD card. The file name has
// the project name, the date, and the time. `extension` starts with a dot, for example
// ".md". The function returns an error when it cannot write the file.
esp_err_t exportToSD(const std::string& project_path, const std::string& content,
                     const std::string& extension);
