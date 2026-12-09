#pragma once
#include "DownloadQueue.h"

namespace Downloads {
// The app's queue (MenuApplication owns it); nullptr before it exists / after it's gone.
Queue* App();
void SetApp(Queue* queue);
}  // namespace Downloads
