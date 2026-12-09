#include "Downloads.h"

#include <atomic>

namespace Downloads {
namespace {
std::atomic<Queue*> g_app{nullptr};
}
Queue* App() { return g_app.load(); }
void SetApp(Queue* queue) { g_app.store(queue); }
}  // namespace Downloads
