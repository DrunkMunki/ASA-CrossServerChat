#include "Relay.h"
#include "Database.h"
#include <algorithm>
#include <optional>

namespace chat {
using namespace std::chrono_literals;

Relay::Relay(Settings config, LogError logger, Post sender)
    : settings(std::move(config)), log(std::move(logger)), post(std::move(sender)) {
    if (settings.crossChat)
        databaseWorker = std::jthread([this](std::stop_token stop) { runDatabase(stop); });
    if (!settings.webhookPath.empty())
        discordWorker = std::jthread([this](std::stop_token stop) { runDiscord(stop); });
}

Relay::~Relay() {
    // jthread joins before the queues and settings are destroyed.
    databaseWorker.request_stop();
    discordWorker.request_stop();
}

void Relay::submit(const Message& message) {
    bool dropped = false;
    {
        std::lock_guard guard(mutex);
        auto queue = [&](auto& out) {
            if (out.size() < capacity) out.push_back(message);
            else dropped = true;
        };
        if (settings.crossChat) queue(toDatabase);
        if (!settings.webhookPath.empty()) queue(toDiscord);
    }
    wake.notify_all();
    if (dropped) log("Outbound chat queue full; dropped a delivery");
}

std::deque<Message> Relay::receive() {
    std::deque<Message> batch;
    std::lock_guard guard(mutex);
    // Each broadcast loops over every connected player. Bound the work per game timer.
    while (!fromDatabase.empty() && batch.size() < 24) {
        batch.push_back(std::move(fromDatabase.front()));
        fromDatabase.pop_front();
    }
    return batch;
}

void Relay::pause(std::stop_token stop, unsigned seconds) {
    std::unique_lock lock(mutex);
    wake.wait_for(lock, stop, std::chrono::seconds(seconds), [] { return false; });
}

void Relay::runDatabase(std::stop_token stop) {
    std::optional<uint64_t> cursor;
    std::optional<Event> pending;
    unsigned delay = 1;
    while (!stop.stop_requested()) {
        try {
            Database db(settings);
            // Start live on initial connection, but retain our cursor across reconnects.
            if (!cursor) cursor = db.latest();
            while (!stop.stop_requested()) {
                for (int i = 0; i < 16 && !stop.stop_requested(); ++i) {
                    if (!pending) {
                        std::lock_guard guard(mutex);
                        if (toDatabase.empty()) break;
                        pending.emplace(toDatabase.front());
                        toDatabase.pop_front();
                    }
                    db.publish(*pending);
                    pending.reset();
                }
                std::unique_lock lock(mutex);
                if (fromDatabase.size() <= capacity - 64 && !stop.stop_requested()) {
                    lock.unlock();
                    auto incoming = db.poll(*cursor);
                    lock.lock();
                    for (auto& m : incoming) fromDatabase.push_back(std::move(m));
                }
                delay = 1;
                wake.wait_for(lock, stop, 500ms, [&] { return !toDatabase.empty(); });
            }
        } catch (const std::exception& ex) {
            log(std::string(ex.what()) + "; reconnecting");
            pause(stop, delay);
            delay = std::min(30u, delay * 2);
        }
    }
}

void Relay::runDiscord(std::stop_token stop) {
    while (!stop.stop_requested()) {
        std::unique_lock lock(mutex);
        if (!wake.wait(lock, stop, [&] { return !toDiscord.empty(); })) break;
        auto message = std::move(toDiscord.front());
        toDiscord.pop_front();
        lock.unlock();
        for (unsigned attempt = 0; attempt < 4 && !stop.stop_requested(); ++attempt) {
            try {
                auto response = postDiscord(post, settings.webhookPath, discordPayload(settings, message), stop);
                if (stop.stop_requested()) break;
                if (response.status >= 200 && response.status < 300) break;
                if (attempt == 3 || (response.status != 429 && response.status < 500)) {
                    log("Discord rejected chat (HTTP " + std::to_string(response.status) + ")");
                    break;
                }
                const unsigned delay = response.retrySeconds ? response.retrySeconds : 1u << attempt;
                log("Discord HTTP " + std::to_string(response.status) + "; retrying in " +
                    std::to_string(delay) + "s");
                pause(stop, delay);
            } catch (const std::exception& ex) {
                // A transport failure after POST can mean the message already arrived.
                log(ex.what());
                break;
            }
        }
    }
}
}
