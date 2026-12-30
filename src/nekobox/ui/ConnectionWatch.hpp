#pragma once
#include <cstdint>
#include <optional>

namespace Fluxy {
// Call under the same lock as the running profile. Reconnecting to the
// same profile still starts a new session.
class ConnectionWatch {
    std::uint64_t session = 0;
    bool pending = false;
    bool failed = false;
public:
    enum class Notice { None, Lost, Restored };
    void reset() {
        ++session;
        pending = failed = false;
    }
    std::optional<std::uint64_t> begin() {
        if (pending) return {};
        pending = true;
        return session;
    }
    std::optional<Notice> finish(std::uint64_t token, bool success) {
        if (!pending || token != session) return {};
        pending = false;
        if (failed == !success) return Notice::None;
        failed = !success;
        return failed ? Notice::Lost : Notice::Restored;
    }
};
}
