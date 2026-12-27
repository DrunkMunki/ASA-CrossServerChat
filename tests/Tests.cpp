#include "Chat.h"
#include "Database.h"
#include "Relay.h"
#include <json.hpp>
#include <atomic>
#include <chrono>
#include <fstream>
#include <future>
#include <iostream>
#include <set>

using namespace chat;
using namespace std::chrono_literals;
using Json = nlohmann::json;

#define CHECK(condition) do { if (!(condition)) throw std::runtime_error(#condition); } while (0)

Settings testConfig(const char* example) {
    std::ifstream input(example);
    auto config = Json::parse(input);
    config["MySQL"] = {{"HostAddress", "127.0.0.1"}, {"Port", 3306}, {"DataBaseName", "chat_test"},
                       {"Username", "root"}, {"Password", ""}, {"RequireTLS", false}};
    auto& url = config["WebHooks"]["Chat_Webhook"]["Webhook"];
    url = "https://discord.com.example.org/api/webhooks/123/fake";
    const auto path = std::filesystem::path("test-config.json");
    std::ofstream(path) << config;
    bool rejected = false;
    try { loadSettings(path); } catch (const std::exception&) { rejected = true; }
    CHECK(rejected);
    url = "https://discord.com/api/webhooks/123/example-token";
    std::ofstream(path) << config;
    auto settings = loadSettings(path);
    std::filesystem::remove(path);
    CHECK(settings.webhookPath == "/api/webhooks/123/example-token");
    return settings;
}

void formats(const Settings& s) {
    CHECK(!isPublicText("/", false, false));
    CHECK(!isPublicText("/loc", false, false));
    CHECK(!isPublicText("  /tp player", false, false));
    CHECK(isPublicText("//", false, false));
    CHECK(isPublicText(" \t//here", false, false));
    CHECK(!isPublicText("//here", true, false));
    CHECK(!isPublicText("//here", false, true));
    Message slashes{"SE", "Player", "", "//here #there !everywhere"};
    CHECK(normalize(slashes));
    CHECK(gameText(s, slashes).find("//here #there !everywhere") != std::string::npos);
    CHECK(Json::parse(discordPayload(s, slashes))["content"] == "```md\n[Player]:  //here #there !everywhere\n```\n");
    CHECK(!isPublicText("test", true, false));
    CHECK(!isPublicText("test", false, true));
    CHECK(!isPublicText("   ", false, false));
    Message m{"Island", "♥ Player ♥", "Tribe", "hello everyone"};
    CHECK(normalize(m));
    CHECK(gameSender(s, m) == "[Island]");
    auto payload = Json::parse(discordPayload(s, m));
    CHECK(payload.at("username") == "Island");
    CHECK(payload.at("content") == "```md\n[♥ Player ♥][Tribe]:  hello everyone\n```\n");
    CHECK(payload["allowed_mentions"]["parse"].is_array() && payload["allowed_mentions"]["parse"].empty());
    m.tribe.clear();
    CHECK(Json::parse(discordPayload(s, m))["content"] == "```md\n[♥ Player ♥]:  hello everyone\n```\n");
    CHECK(gameText(s, m).find("[]") == std::string::npos);
    m.player = "{message}";
    m.text = "``` @everyone <RichColor> {0} \n ♥";
    m.admin = true;
    CHECK(normalize(m));
    auto game = gameText(s, m);
    CHECK(game.starts_with("[Admin] ") && game.find("{message}") != std::string::npos);
    CHECK(game.find("[RichColor]") != std::string::npos);
    auto discord = Json::parse(discordPayload(s, m))["content"].get<std::string>();
    CHECK(discord.find("''' @everyone") != std::string::npos);
    CHECK(discord.find("{0}") != std::string::npos);
    m.text = std::string(1023, 'a') + "🦖";
    CHECK(normalize(m) && m.text.size() == 1023);
}

void emoticons(Settings s) {
    Message m{"Gen1", "Player", "", "locations on Gen1 :(", true};
    CHECK(normalize(m));
    const auto& admin = s.admin.message;
    CHECK(gameText(s, m).ends_with(admin + "locations on Gen1</> :("));
    CHECK(Json::parse(discordPayload(s, m))["content"] == "```md\n[Player]:  locations on Gen1 :(\n```\n");
    CHECK(m.text == "locations on Gen1 :(");

    // Isolate the body so we can check every opening and closing tag.
    s.chatFormat = "{message}";
    m.admin = false;
    const auto& color = s.normal.message;
    for (auto faces : {":(", ":)", ":D", ";)", ":(:)", ":)  :( ;)", ":-("}) {
        m.text = faces;
        CHECK(gameText(s, m) == faces);
    }
    m.text = "hello :)  world :D bye";
    CHECK(gameText(s, m) == color + "hello</> :)  " + color + "world</> :D " + color + "bye</>");
    m.text = "🦖:(oops";
    CHECK(gameText(s, m) == color + "🦖</>:(" + color + "oops</>");
    m.text = ":) <img src=\"Chat.Image\"/> :(";
    CHECK(gameText(s, m) == ":) " + color + "[img src=\"Chat.Image\"/]</> :(");
    m.text = "https://example.org at 12:34";
    CHECK(gameText(s, m) == color + m.text + "</>");
}

void spectatorChat(const Settings& s) {
    Message named{"Gen1", "  Observer  ", "", "test", true};
    CHECK(normalize(named, true));
    CHECK(named.player == "Observer" && named.tribe.empty());
    CHECK(gameText(s, named).starts_with("[Admin] " + s.admin.player + "Observer</>"));
    CHECK(Json::parse(discordPayload(s, named))["content"] == "```md\n[Observer]:  test\n```\n");

    Message unnamed{"Gen1", "   ", "", "hello", false};
    CHECK(!normalize(unnamed)); // A missing survivor name alone does not imply spectator mode.
    CHECK(normalize(unnamed, true));
    CHECK(unnamed.player == "Spectator" && !unnamed.admin);
    CHECK(gameText(s, unnamed).starts_with(s.normal.player + "Spectator</>"));
    CHECK(Json::parse(discordPayload(s, unnamed))["content"] == "```md\n[Spectator]:  hello\n```\n");
    unnamed.text = " /tp";
    CHECK(!normalize(unnamed, true));
    unnamed.text = "//hello";
    CHECK(normalize(unnamed, true));
    unnamed.text = " ";
    CHECK(!normalize(unnamed, true));
}

void webhook(Settings s) {
    s.crossChat = false;
    std::promise<HttpCallback> calls[4];
    std::vector<std::string> warnings, contents;
    const auto url = "https://discord.com" + s.webhookPath + "?wait=true";
    Post fake = [&](const auto& target, const auto& payload, const HttpCallback& callback) {
        CHECK(target == url);
        auto body = Json::parse(payload);
        CHECK(body.at("username") == "Island");
        CHECK(contents.size() < 4);
        contents.push_back(body.at("content").get<std::string>());
        calls[contents.size() - 1].set_value(callback);
        return true;
    };
    auto next = [&](int i) {
        auto pending = calls[i].get_future();
        CHECK(pending.wait_for(4s) == std::future_status::ready);
        return pending.get();
    };
    HttpCallback late;
    {
        Relay relay(s, [&](const auto& msg) { warnings.push_back(msg); }, fake);
        for (auto text : {"one", "two", "three"}) relay.submit({"Island", "Player", "", text});
        next(0)(false, "429 Too Many Requests", {{"retry-after", "0.25"}});
        next(1)(true, R"({"id":"123","content":"private"})", {});
        next(2)(false, "404 Not Found", {});
        late = next(3);
        CHECK(relay.receive().empty());
    }
    // Unloading must not block waiting for the game thread or leave a dangling reference.
    late(true, "204 No Content", {});
    CHECK(contents.size() == 4 && contents[0] == contents[1]);
    CHECK(contents[2].find("two") != std::string::npos && contents[3].find("three") != std::string::npos);
    CHECK(warnings.size() == 2 && warnings[0].find("429; retrying in 1s") != std::string::npos);
    CHECK(warnings[1].find("404") != std::string::npos);

    for (bool dispatch : {false, true}) {
        Post failed = [dispatch](const auto&, const auto&, const HttpCallback& cb) {
            if (dispatch) cb(false, "", {});
            return dispatch;
        };
        bool handled = false;
        try { postDiscord(failed, s.webhookPath, "{}", {}); }
        catch (const std::runtime_error& ex) {
            std::string message = ex.what();
            CHECK(message.find("example-token") == std::string::npos);
            handled = message.find(dispatch ? "no HTTP status" : "could not dispatch") != std::string::npos;
        }
        CHECK(handled);
    }
}

void database(Settings s) {
    s.webhookPath.clear();
    Database island(s);
    auto other = s;
    other.server = "Valguero";
    Database valguero(other);
    Event old({"Island", "Old", "", "history"});
    island.publish(old);
    auto cursor = valguero.latest();
    CHECK(cursor > 0 && valguero.poll(cursor).empty());
    auto localCursor = cursor;
    Event message({"Island", "♥ Test", "Bob's tribe", "//here #there !everywhere a'\\b; hello 🦖 :(", true});
    island.publish(message);
    island.publish(message); // retry after an ambiguous commit
    auto incoming = valguero.poll(cursor);
    CHECK(incoming.size() == 1 && incoming.front().text == message.message.text);
    CHECK(gameText(other, incoming.front()).ends_with("🦖</> :("));
    CHECK(incoming.front().player == message.message.player && incoming.front().admin);
    CHECK(incoming.front().tribe == message.message.tribe && valguero.poll(cursor).empty());
    CHECK(island.poll(localCursor).empty());
    Message spectator{"Island", "", "", "spectator global", true};
    CHECK(normalize(spectator, true));
    island.publish(Event(spectator));
    auto remote = valguero.poll(cursor);
    CHECK(remote.size() == 1 && remote.front().player == "Spectator");
    CHECK(remote.front().admin && remote.front().tribe.empty() && remote.front().text == spectator.text);
    CHECK(gameText(other, remote.front()) == gameText(s, spectator));
    CHECK(island.poll(localCursor).empty());
    other.cluster = "separate";
    CHECK(Database(other).latest() == 0);
    other.cluster = s.cluster;

    auto send = [&](std::string prefix) {
        Database writer(s);
        for (int i = 0; i < 40; ++i)
            writer.publish(Event({"Island", "Test", "", prefix + std::to_string(i)}));
    };
    auto a = std::async(std::launch::async, send, "a");
    auto b = std::async(std::launch::async, send, "b");
    std::set<std::string> received;
    auto collect = [&] {
        for (auto& m : valguero.poll(cursor)) CHECK(received.insert(m.text).second);
    };
    while (a.wait_for(1ms) != std::future_status::ready || b.wait_for(1ms) != std::future_status::ready) collect();
    a.get();
    b.get();
    collect();
    collect();
    CHECK(received.size() == 80);

    std::atomic_int errors = 0;
    {
        Relay receiver(other, [&](const auto& err) { std::cerr << err << '\n'; ++errors; }, {});
        // The first outbound message establishes that the live cursor has been initialized.
        receiver.submit({"Valguero", "Test", "", "ready"});
        auto before = cursor;
        for (int i = 0; i < 80 && island.latest() == before; ++i) std::this_thread::sleep_for(50ms);
        CHECK(island.latest() > before);
        island.publish(Event({"Island", "Test", "", "from Island"}));
        std::deque<Message> batch;
        for (int i = 0; i < 80 && batch.empty(); ++i) {
            std::this_thread::sleep_for(50ms);
            batch = receiver.receive();
        }
        CHECK(batch.size() == 1 && batch[0].text == "from Island");
    }
    CHECK(!errors);
}

int main(int argc, char** argv) try {
    CHECK(argc >= 2);
    if (argc == 3 && std::string_view(argv[1]) == "--check-config") {
        loadSettings(argv[2]);
        std::cout << "Configuration parsed. No network connections made.\n";
        return 0;
    }
    auto s = testConfig(argv[1]);
    formats(s);
    emoticons(s);
    spectatorChat(s);
    webhook(s);
    std::cout << "Formatting, emoticons, spectator chat, filtering, config validation and mock Discord worker passed.\n";
    if (argc == 3) {
        s.db.port = std::stoul(argv[2]);
        char* password = nullptr;
        size_t length = 0;
        _dupenv_s(&password, &length, "CHAT_TEST_PASSWORD");
        CHECK(password);
        s.db.password = password;
        free(password);
        database(s);
        std::cout << "MariaDB delivery, history, isolation, idempotency and concurrency passed.\n";
    }
} catch (const std::exception& e) {
    std::cerr << "FAILED: " << e.what() << '\n';
    return 1;
}
