#include "Relay.h"
#include <API/ARK/Ark.h>
#include <Requests.h>

namespace {
constexpr auto name = "CrossServerChat";
// Only start/join threads during the API lifecycle, never under the DLL loader lock.
chat::Relay* relay = nullptr;

void warn(const std::string& message) {
    Log::GetLog()->warn("{}", message);
}

chat::Post nativeDiscordPost() {
    // Get() installs AsaApi's tick handler, so initialize it on the game thread.
    auto& requests = API::Requests::Get();
    return [&requests](const std::string& url, const std::string& payload, const chat::HttpCallback& done) {
        // AsaApi tracks the calling DLL and unregisters its callbacks before FreeLibrary.
        return requests.CreatePostRequest(url,
            [done](bool ok, std::string result, chat::HttpHeaders headers) {
                static bool confirmed = false;
                if (ok && !confirmed) {
                    confirmed = true;
                    Log::GetLog()->info("Discord confirmed first chat delivery via AsaApi HTTP");
                }
                done(ok, std::move(result), std::move(headers));
            },
            payload, "application/json; charset=utf-8", {"User-Agent:ASA-CrossServerChat/1.4"},
            5L, 10L, 5L);
    };
}

std::string utf8(const FString& s) {
    return s.IsEmpty() ? std::string{} : AsaApi::Tools::Utf8Encode(*s);
}

void display(const chat::Message& message) {
    auto sender = AsaApi::Tools::Utf8Decode(chat::gameSender(relay->settings, message));
    auto body = AsaApi::Tools::Utf8Decode(chat::gameText(relay->settings, message));
    AsaApi::GetApiUtils().SendChatMessageToAll(FString(sender.c_str()), L"{}", body);
}

bool onChat(AShooterPlayerController* player, FString* text, int mode, int, bool spam, bool command) {
    if (!relay || !player || !text || mode != EChatSendMode::GlobalChat ||
        AsaApi::GetApiUtils().GetStatus() != AsaApi::ServerStatus::Ready)
        return false;
    try {
        auto body = utf8(*text);
        if (!chat::isPublicText(body, spam, command)) return false;

        const bool spectator = player->IsSpectator(false);
        chat::Message message{relay->settings.server, {}, {}, std::move(body), player->bIsAdmin()()};
        if (spectator) {
            // Spectators may have no survivor. The SDK display-name helper also
            // handles a missing player state without dereferencing it.
            message.player = utf8(AsaApi::IApiUtils::GetSteamName(player));
        } else {
            if (!player->PlayerStateField().Get()) return false;
            message.player = utf8(player->GetCharacterName());
            message.tribe = utf8(player->GetTribeName());
        }
        if (!chat::normalize(message, spectator)) return false;
        relay->submit(message);
        if (relay->settings.formatLocal) {
            display(message);
            return true; // Suppress the stock local copy only after successful display.
        }
    } catch (const std::exception&) {
        warn("Unable to process global chat; leaving the original message to ASA");
    }
    return false;
}

void onTimer() {
    if (!relay || AsaApi::GetApiUtils().GetStatus() != AsaApi::ServerStatus::Ready ||
        !AsaApi::GetApiUtils().GetWorld()) return;
    for (const auto& message : relay->receive()) {
        try {
            display(message); // No re-publish or webhook for remote messages.
        } catch (const std::exception&) {
            warn("Unable to display incoming chat");
        }
    }
}
}

extern "C" __declspec(dllexport) void Plugin_Init() {
    Log::Get().Init(name);
    auto config = chat::loadSettings(AsaApi::Tools::GetCurrentDir() + "/ArkApi/Plugins/CrossServerChat/config.json");
    auto post = config.webhookPath.empty() ? chat::Post{} : nativeDiscordPost();
    auto instance = std::make_unique<chat::Relay>(std::move(config), warn, std::move(post));
    auto& commands = AsaApi::GetCommands();
    commands.AddOnChatMessageCallback(name, onChat);
    try {
        commands.AddOnTimerCallback(name, onTimer);
    } catch (...) {
        commands.RemoveOnChatMessageCallback(name);
        throw;
    }
    relay = instance.release();
    Log::GetLog()->info("Global chat on {}: cross-chat {}, Discord {}", relay->settings.server,
                        relay->settings.crossChat, relay->settings.webhookPath.empty() ? "off" : "via AsaApi HTTP");
}

extern "C" __declspec(dllexport) void Plugin_Unload() {
    AsaApi::GetCommands().RemoveOnChatMessageCallback(name);
    AsaApi::GetCommands().RemoveOnTimerCallback(name);
    delete relay;
    relay = nullptr;
}
