# ASA CrossServerChat 1.2

Windows x64 server plugin for [AsaApi 2.11](https://github.com/ArkServerApi/AsaApi/releases/tag/2.11). No client mod or Discord bot is required. Global player messages go to other maps via MariaDB and to Discord via an incoming webhook. Only the originating server posts to Discord. Tribe, alliance, local/proximity, slash commands and commands handled by AsaApi are excluded. There is no Discord-to-game path, account linking, mute list or word filter.

Global chat starting with `//` is relayed with both slashes intact, e.g. `//here #there !everywhere`. A single leading `/` is reserved for commands such as `/tp` and `/loc`. Leading whitespace is ignored for this check. Messages already handled as commands by AsaApi are never relayed.

## Updating from 1.0 or 1.1

Stop one map first. Replace **only** `CrossServerChat.dll` and `PluginInfo.json` in `ArkApi\Plugins\CrossServerChat`. Keep your existing `config.json` and `libmariadb.dll`. No SQL changes are needed. Restart and check for `Discord via AsaApi HTTP`. Send `//here #there !everywhere` in global chat and check Discord. Update every map: older versions also filter `//` when reading incoming messages from MariaDB.

**TLS limitation:** [AsaApi 2.11's native POST implementation](https://github.com/ArkServerApi/AsaApi/blob/2.11/AsaApi/Core/Private/Tools/Requests.cpp#L329-L336) uses `VERIFY_NONE` for the default HTTPS client. Traffic is encrypted, but the server certificate is not verified. An intermediary could intercept the webhook token and chat. If you require verified HTTPS, leave `WebHooks.Chat_Webhook.Webhook` empty on this build. MariaDB TLS is separate and unchanged.

## Stage on two maps first

1. Install AsaApi 2.11 and the current x64 Microsoft Visual C++ Redistributable on both servers. Stop the servers. Back up and move DiscordIntegrator **outside** the `ArkApi/Plugins` directory. Two active relays can produce duplicate messages.
2. In HeidiSQL select the shared MariaDB database, open `schema.sql` and run it **once** as a schema owner. It adds `asa_global_chat` and `asa_chat_sequence` without touching old tables. Do **not** import `discordchat.sql`. Use a dedicated runtime account with `SELECT`, `INSERT`, `UPDATE` on just the two new tables. Restrict database access to the game servers.
3. Copy the entire `CrossServerChat` folder from the ZIP into `ShooterGame\Binaries\Win64\ArkApi\Plugins\` on each server. Keep `libmariadb.dll` beside `CrossServerChat.dll`. Do not copy the ZIP root as the plugin directory.
4. Edit **each** `CrossServerChat\config.json`. The release contains no credentials. Restart after edits.
   - `ServerName`: unique display name per server, e.g. `Island` and `Valguero`. This identifies the source in ASA and serves as the Discord webhook username. Duplicate names suppress one another's messages.
   - `Cluster`: same value for all maps that should communicate. Use 1–48 ASCII letters, digits, hyphens or underscores. Different clusters should also use separate Discord channels if isolation is required.
   - `MySQL`: copy `HostAddress`, `Port` (number), `Username`, `Password`, `DataBaseName` from your installation or use the new account. `RequireTLS` defaults to `true`. Use the hostname on the MariaDB certificate and set `CAFile` to an absolute PEM path for a private CA if needed. Only use `false` on a trusted private network or inside a secure tunnel. Avoid sending credentials over the public Internet in plaintext.
   - `WebHooks.Chat_Webhook.Webhook`: paste the same Discord channel webhook URL on every map. Use `https://discord.com/api/webhooks/<id>/<token>` without extra parameters. Leave empty to disable Discord. `Enable_Cross_Chat: false` disables MariaDB independently.
5. Start both servers and inspect `ShooterGame\Binaries\Win64\logs\ArkApi.log`. The startup message reports enabled features; network errors are logged separately. Check that global chat appears once on each server and once in Discord, with the originating map as author. Test in both directions with and without a tribe, a Unicode name, an apostrophe and `@everyone` (no ping). Confirm that `/tp`, tribe, local and alliance messages stay private. Restart one server: old messages should not replay.

Rollback: stop the servers, remove `CrossServerChat` from `Plugins`, restore the old plugin and restart. No database rollback is necessary. Keep the old config, exports and webhook URL private.

## Formatting and compatibility

The example uses the supplied `In_Game_Chat_Format`, `Colors.Default_Colors` and Discord markdown formats. `ServerName_Format` is the ASA chat sender; the body defaults to `[Tribe] Player: message`. With no tribe the brackets are omitted. Game templates use `{servername}`, `{tribename}`, `{playername}` and `{message}`. RGB values range from 0 to 255. `Colors.Admin_Colors` uses ASA's native admin flag. There is no dependency on Permissions and no VIP/group tag lookup.

`Format_Local_Global: true` replaces the normal local global-chat broadcast with formatted server chat. Set it to `false` for stock local display; remote messages remain formatted. AsaApi invokes callbacks before the original game handler. Do not rely on later game or third-party moderation to suppress already-relayed messages.

`Format_In_Tribe` uses `{0}` player, `{1}` tribe, `{2}` text. `Format_No_Tribe` uses `{0}` player, `{1}` text. Defaults produce a fenced `md` block as in the screenshot. Player-provided backticks cannot terminate the block; Discord mention parsing is disabled. Names are limited to 128 UTF-8 bytes and messages to 1,024 bytes. The rendered Discord content must fit 2,000 bytes.

## Delivery and retention

AsaApi callbacks capture plain strings and display incoming chat on the game thread. The Discord worker dispatches one asynchronous JSON POST at a time via `API::Requests::CreatePostRequest` with `wait=true`. The worker waits up to 30 seconds for an AsaApi tick callback without blocking the game. A missing HTTP status indicates a transport failure; check nearby `[API]` log lines for details. HTTP 404 generally means the webhook was deleted or its URL is incorrect. Do not share the URL in logs.

The independent MariaDB worker polls every 500 ms with display on the next one-second API timer. Each cluster has a transactionally ordered cursor. The initial connection skips history; reconnection resumes the in-memory cursor. Duplicate database retries reuse an event ID. No Steam IDs, EOS IDs, IP addresses or Discord accounts are stored by this plugin.

This is live chat, not a durable queue. Each outbound queue holds 512 messages; a full queue drops new deliveries. Shutdown discards pending messages. Discord retries HTTP 429 and server errors up to three times; it does not retry ambiguous transport errors. Discord cannot guarantee exactly-once delivery. Incoming display is limited to 24 messages per timer. Network timeouts may delay plugin unload.

Chat history stays in `asa_global_chat` until an operator purges it. If needed, schedule `DELETE FROM asa_global_chat WHERE created_at < NOW() - INTERVAL 7 DAY LIMIT 5000;` using a maintenance account. Do not reset `asa_chat_sequence` while the relay is in use.

## Build and test from source

Use PowerShell 7, Git, GitHub CLI and Visual Studio 2022 Build Tools with MSVC x64 and the Windows SDK.

```powershell
.\setup.ps1 -WithTestServer
.\build.cmd
.\tests\integration.ps1
.\package.ps1
```

Setup downloads pinned AsaApi 2.11 headers/import library and MariaDB Connector/C 3.4.9 into `.deps`. Omit `-WithTestServer` and the integration step if a local database test is not required. Build runs offline formatting and mock webhook tests. Integration uses a disposable loopback-only MariaDB 10.6.20 instance and synthetic messages. `.\build\Tests.exe --check-config <path>` validates JSON without contacting either service. Packaging uses the blank example even if `dist\CrossServerChat\config.json` has been edited.

## Reference limits

REA 7.2.0 with Ghidra 12.2 did not recover the chat handler at the supplied PDB's address `0x180019620` in the Themida-protected DLL. The `.dll` and `.dll.arkapi` copies matched. PDB symbols identified the chat hook, color config and webhook queue, not their implementations. This is independent code based on the public API, configuration, screenshot and exported column names. The supplied SQL is a data dump with legacy Steam IDs, not schema DDL or a compatible live transport. Do not mix old and new relays in the same cluster during rollout.
