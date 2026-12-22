#pragma once

#include "storage_request.h"

#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

// The queue and the task for each operation on the SD card: save, export, the diagnostics
// report, mount, format, USB drive mode, the ".env" file, the two decisions about a recovered
// text, and the files before the power off. The UI task is the only writer of the queue, and
// the storage task is the only reader. The task sends the result of a request to the UI task as
// an event (`app_event.h`).

// Make the queue of the storage task. The function returns false when the device has no memory
// for the queue.
bool initStorageQueue();

// The function returns false and deletes the request when the queue is full.
bool queueStorageRequest(StorageRequest* req);

// Queue a request that has no data. The function returns false when the request cannot start.
bool queueSimpleRequest(StorageRequestType type);

// The task of the queue. `app_main` makes the queue, then starts the task.
void storage_task(void* arg);
