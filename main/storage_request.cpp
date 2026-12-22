#include "storage_request.h"

#include <new>

bool makeRequest(StorageRequestType type, StorageRequest*& out) {
    out = new (std::nothrow) StorageRequest{};
    if (!out) {
        return false;
    }
    out->type = type;
    return true;
}
