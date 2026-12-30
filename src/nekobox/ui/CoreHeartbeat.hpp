#pragma once
#include <atomic>
namespace Fluxy {
// QueryStats consumes counters in the core. Observe the existing reader.
inline std::atomic<unsigned long long> statsReplies{0};
}
