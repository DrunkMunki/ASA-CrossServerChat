#pragma once

#include <functional>
#include <stop_token>
#include <string>
#include <unordered_map>

namespace chat {
using HttpHeaders = std::unordered_map<std::string, std::string>;
using HttpCallback = std::function<void(bool, std::string, HttpHeaders)>;
using Post = std::function<bool(const std::string&, const std::string&, const HttpCallback&)>;

struct Response {
    unsigned status;
    unsigned retrySeconds = 0;
};

Response postDiscord(const Post&, const std::string& path, const std::string& payload, std::stop_token);
}
