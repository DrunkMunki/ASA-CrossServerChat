#pragma once

#include <filesystem>
#include <string>

namespace chat {
struct Message {
    std::string server, player, tribe, text;
    bool admin = false;
};

struct Palette {
    std::string tag, message, player, tribe;
};

struct Settings {
    std::string server, cluster;
    bool crossChat = true, formatLocal = true;
    struct Database {
        std::string host, user, password, name, caFile;
        unsigned port = 3306;
        bool tls = true;
    } db;
    std::string webhookPath, withTribe, withoutTribe;
    std::string senderFormat, chatFormat, tribeFormat, playerFormat;
    Palette normal, admin;
};

Settings loadSettings(const std::filesystem::path& file);
bool isPublicText(const std::string& text, bool spam, bool command);
bool normalize(Message& message, bool spectator = false);
std::string gameSender(const Settings&, const Message&);
std::string gameText(const Settings&, const Message&);
std::string discordPayload(const Settings&, const Message&);
}
