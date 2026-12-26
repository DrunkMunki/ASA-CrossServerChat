#pragma once

#include "Chat.h"
#include <array>
#include <cstdint>
#include <memory>
#include <vector>

namespace chat {
struct Event {
    Message message;
    std::array<unsigned char, 16> id{};
    explicit Event(Message);
};

// One connection, owned and used only by the MariaDB worker.
class Database {
public:
    explicit Database(const Settings&);
    ~Database();
    uint64_t latest();
    void publish(const Event&);
    std::vector<Message> poll(uint64_t& cursor);
private:
    struct Connection;
    std::unique_ptr<Connection> conn;
    std::string cluster, server;
};
}
