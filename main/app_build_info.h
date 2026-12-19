#pragma once

#include <esp_app_desc.h>

// The version of the firmware is PROJECT_VER in the CMakeLists.txt file of the project.
// The build puts the version in the app description of the binary.
inline const char* scribeVersion() {
    return esp_app_get_description()->version;
}
