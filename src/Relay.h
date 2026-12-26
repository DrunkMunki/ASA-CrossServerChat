#pragma once

#include "Chat.h"
#include "Discord.h"
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>

namespace chat {
class Relay {
public:
    using LogError = std::function<void(const std::string&)>;
    explicit Relay(Settings, LogError, Post);
    ~Relay();
    const Settings settings;
    void submit(const Message&);
    std::deque<Message> receive();

private:
    static constexpr size_t capacity = 512;
    LogError log;
    Post post;
    std::mutex mutex;
    std::condition_variable_any wake;
    std::deque<Message> toDatabase, toDiscord, fromDatabase;
    std::jthread databaseWorker, discordWorker;

    void runDatabase(std::stop_token);
    void runDiscord(std::stop_token);
    void pause(std::stop_token, unsigned seconds);
};
}
