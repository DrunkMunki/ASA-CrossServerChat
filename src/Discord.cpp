#include "Discord.h"
#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>

namespace chat {
namespace {
struct Completion {
    std::mutex mutex;
    std::condition_variable_any ready;
    std::optional<Response> response;
};

unsigned retryDelay(const HttpHeaders& headers) {
    for (const auto& [name, value] : headers) {
        if (_stricmp(name.c_str(), "Retry-After") != 0) continue;
        double delay = 0;
        const auto end = value.data() + value.size();
        auto parsed = std::from_chars(value.data(), end, delay);
        if (parsed.ec == std::errc{} && parsed.ptr == end && std::isfinite(delay) && delay >= 0)
            return static_cast<unsigned>(std::clamp(std::ceil(delay), 1.0, 3600.0));
    }
    return 5;
}

Response decode(bool success, const std::string& result, const HttpHeaders& headers) {
    // AsaApi returns the body for HTTP 200 and "status reason" for other responses.
    // Never log the raw result: a successful Discord response contains player chat.
    if (success) return {200};
    unsigned code = 0;
    if (result.size() < 3 || (result.size() > 3 && result[3] != ' ')) return {0};
    const auto end = result.data() + 3;
    auto parsed = std::from_chars(result.data(), end, code);
    if (parsed.ec != std::errc{} || parsed.ptr != end || code < 300 || code > 599) return {0};
    return {code, code == 429 ? retryDelay(headers) : 0};
}
}

Response postDiscord(const Post& send, const std::string& path, const std::string& payload,
                     std::stop_token stop) {
    auto pending = std::make_shared<Completion>();
    // The API invokes this on a later game tick, possibly after the worker timed out.
    // Capture only the completion, never a Relay or a reference to the worker stack.
    auto callback = [pending](bool ok, std::string result, HttpHeaders headers) {
        {
            std::lock_guard lock(pending->mutex);
            pending->response = decode(ok, result, headers);
        }
        pending->ready.notify_one();
    };
    bool dispatched;
    try {
        dispatched = send("https://discord.com" + path + "?wait=true", payload, callback);
    } catch (...) {
        throw std::runtime_error("AsaApi threw while dispatching Discord POST");
    }
    if (!dispatched) throw std::runtime_error("AsaApi could not dispatch Discord POST");

    // Only the Discord worker waits. Plugin_Unload runs on the game thread and
    // must be able to stop the worker without another tick ever arriving.
    std::unique_lock lock(pending->mutex);
    if (!pending->ready.wait_for(lock, stop, std::chrono::seconds(30),
                                 [&] { return pending->response.has_value(); })) {
        if (stop.stop_requested()) return {0};
        throw std::runtime_error("Discord POST timed out waiting for AsaApi; delivery unknown");
    }
    if (!pending->response->status)
        throw std::runtime_error("AsaApi returned no HTTP status for Discord; check the API HTTP error log");
    return *pending->response;
}
}
