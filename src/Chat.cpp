#include "Chat.h"
#include <json.hpp>
#include <algorithm>
#include <fstream>
#include <regex>
#include <stdexcept>
#include <string_view>

namespace chat {
using Json = nlohmann::json;
using namespace std::string_literals;

namespace {
void require(bool ok, const char* error) {
    if (!ok) throw std::runtime_error(error);
}

// Restrict untrusted fields, not the operator's markup. Keep whole UTF-8 characters.
std::string clean(std::string s, size_t bytes) {
    if (s.size() > bytes) {
        while (bytes && (s[bytes] & 0xc0) == 0x80) --bytes;
        s.resize(bytes);
    }
    for (char& ch : s)
        if (static_cast<unsigned char>(ch) < 32) ch = ' ';
    const auto start = s.find_first_not_of(' ');
    if (start == std::string::npos) return {};
    return s.substr(start, s.find_last_not_of(' ') - start + 1);
}

std::string gameSafe(std::string text) {
    std::replace(text.begin(), text.end(), '<', '[');
    std::replace(text.begin(), text.end(), '>', ']');
    return text;
}

std::string gameMessage(std::string_view text, const std::string& color) {
    // ARK expands faces into Chat.Image tags, which cannot nest inside RichColor.
    // Leave the face and its surrounding spaces intact for the client to parse.
    static constexpr std::string_view faces[] = {
        ":(", ":)", ";)", ":D", ":P", ":p", ";P", ";p", ":O", ":o", ":'(",
        ":-(", ":-)", ";-)", ":-D", ":-P", ":-p"
    };
    std::string out;
    size_t start = 0;
    for (size_t i = text.find_first_of(":;"); i != text.npos; i = text.find_first_of(":;", i + 1)) {
        for (auto face : faces) {
            if (!text.substr(i).starts_with(face)) continue;
            size_t end = i;
            while (end > start && text[end - 1] == ' ') --end;
            if (end > start) out.append(color).append(text.substr(start, end - start)).append("</>");
            start = i + face.size();
            while (start < text.size() && text[start] == ' ') ++start;
            out.append(text.substr(end, start - end));
            break;
        }
    }
    if (start < text.size()) out.append(color).append(text.substr(start)).append("</>");
    return out;
}

std::string discordSafe(std::string text) {
    std::replace(text.begin(), text.end(), '`', '\'');
    return text;
}

// Only expand the template once: a name or message can itself contain "{message}".
std::string render(std::string_view format,
                   std::initializer_list<std::pair<std::string_view, std::string_view>> fields) {
    std::string out;
    while (!format.empty()) {
        bool replaced = false;
        if (format.front() == '{') {
            for (auto [token, value] : fields) {
                if (format.starts_with(token)) {
                    out += value;
                    format.remove_prefix(token.size());
                    replaced = true;
                    break;
                }
            }
        }
        if (!replaced) {
            out += format.front();
            format.remove_prefix(1);
        }
    }
    return out;
}

std::string rgb(const Json& color) {
    auto channel = [&](const char* name) {
        int n = color.at(name).get<int>();
        require(n >= 0 && n <= 255, "RGB channels must be 0..255");
        return std::to_string(n / 255.0);
    };
    return "<RichColor Color=\"" + channel("Red") + "," + channel("Green") + "," +
           channel("Blue") + ",1\">";
}

Palette palette(const Json& j) {
    return {j.value("Tag", ""s), rgb(j.at("Message_Color")), rgb(j.at("Name_Color")),
            rgb(j.at("TribeName_Color"))};
}
}

Settings loadSettings(const std::filesystem::path& file) {
    std::ifstream stream(file);
    require(stream.good(), "Cannot open CrossServerChat/config.json");
    try {
        const auto j = Json::parse(stream);
        Settings s;
        s.server = j.at("ServerName").get<std::string>();
        require(!s.server.empty() && s.server == clean(s.server, 80), "Invalid ServerName");
        s.cluster = j.value("Cluster", "main"s);
        require(std::regex_match(s.cluster, std::regex("[A-Za-z0-9_-]{1,48}")), "Invalid Cluster");
        s.crossChat = j.at("Enable_Cross_Chat");
        if (s.crossChat) {
            auto& db = j.at("MySQL");
            s.db.host = db.at("HostAddress").get<std::string>();
            s.db.user = db.at("Username").get<std::string>();
            s.db.password = db.at("Password").get<std::string>();
            s.db.name = db.at("DataBaseName").get<std::string>();
            s.db.port = db.at("Port").get<unsigned>();
            s.db.tls = db.value("RequireTLS", true);
            s.db.caFile = db.value("CAFile", ""s);
            require(!s.db.host.empty() && !s.db.user.empty() && !s.db.name.empty() &&
                    s.db.port > 0 && s.db.port <= 65535, "Configure MySQL host, username, database and port");
        }
        auto& game = j.at("In_Game_Chat_Format");
        s.formatLocal = game.value("Format_Local_Global", true);
        s.senderFormat = game.value("ServerName_Format", "[{servername}]"s);
        s.chatFormat = game.at("Chat_Format").get<std::string>();
        s.tribeFormat = game.at("TribeName_Format").get<std::string>();
        s.playerFormat = game.at("PlayerName_Format").get<std::string>();
        require(s.chatFormat.find("{message}") != std::string::npos, "Chat_Format needs {message}");
        auto& colors = j.at("Colors");
        s.normal = palette(colors.at("Default_Colors"));
        s.admin = colors.contains("Admin_Colors") ? palette(colors.at("Admin_Colors")) : s.normal;

        auto& hook = j.at("WebHooks").at("Chat_Webhook");
        auto url = hook.at("Webhook").get<std::string>();
        if (!url.empty()) {
            std::smatch match;
            require(std::regex_match(url, match, std::regex(
                R"(^https://(?:discord|discordapp)\.com(/api(?:/v[0-9]+)?/webhooks/[0-9]+/[A-Za-z0-9._-]+)$)")),
                "Expected a Discord HTTPS webhook URL without query parameters");
            s.webhookPath = match[1];
            s.withTribe = hook.at("Format_In_Tribe").get<std::string>();
            s.withoutTribe = hook.at("Format_No_Tribe").get<std::string>();
            require(s.withTribe.find("{2}") != std::string::npos &&
                    s.withoutTribe.find("{1}") != std::string::npos, "Missing Discord message placeholder");
        }
        return s;
    } catch (const Json::exception&) {
        // Parse errors can contain parts of the password or webhook URL.
        throw std::runtime_error("Invalid config.json: compare keys and types with config.example.json");
    }
}

bool isPublicText(const std::string& text, bool spam, bool command) {
    const auto first = text.find_first_not_of(" \t\r\n\v\f");
    if (spam || command || first == std::string::npos) return false;
    return text[first] != '/' || text.compare(first, 2, "//") == 0;
}

bool normalize(Message& m, bool spectator) {
    m.server = clean(m.server, 80);
    m.player = clean(m.player, 128);
    if (spectator && m.player.empty()) m.player = "Spectator";
    m.tribe = clean(m.tribe, 128);
    m.text = clean(m.text, 1024);
    return !m.server.empty() && !m.player.empty() && isPublicText(m.text, false, false);
}

std::string gameSender(const Settings& s, const Message& m) {
    return render(s.senderFormat, {{"{servername}", gameSafe(m.server)}});
}

std::string gameText(const Settings& s, const Message& m) {
    auto& c = m.admin ? s.admin : s.normal;
    const auto player = c.player + render(s.playerFormat, {{"{playername}", gameSafe(m.player)}}) + "</>";
    const auto tribe = m.tribe.empty() ? "" :
        c.tribe + render(s.tribeFormat, {{"{tribename}", gameSafe(m.tribe)}}) + "</>";
    auto text = render(s.chatFormat, {{"{tribename}", tribe}, {"{playername}", player},
        {"{message}", gameMessage(gameSafe(m.text), c.message)}, {"{servername}", gameSafe(m.server)}});
    text.erase(0, text.find_first_not_of(' '));
    return c.tag + text;
}

std::string discordPayload(const Settings& s, const Message& m) {
    auto name = discordSafe(m.player), tribe = discordSafe(m.tribe), text = discordSafe(m.text);
    auto content = tribe.empty()
        ? render(s.withoutTribe, {{"{0}", name}, {"{1}", text}})
        : render(s.withTribe, {{"{0}", name}, {"{1}", tribe}, {"{2}", text}});
    require(content.size() <= 2000, "Discord format too long");
    return Json{{"username", m.server}, {"content", content},
                {"allowed_mentions", {{"parse", Json::array()}}}}.dump();
}
}
