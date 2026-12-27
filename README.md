# ASA CrossServerChat

Share global chat across **ARK: Survival Ascended** maps and optionally post it to a Discord channel. The plugin runs on the dedicated server. Players use the normal Global chat tab and don't need a client mod.

For example, when Rowan from the Raptors tribe types `Anyone on Valguero?` on Island, players on the other maps see:

```text
[Island]: [Raptors] Rowan: Anyone on Valguero?
```

Discord shows `Island` as the sender and `[Rowan][Raptors]:  Anyone on Valguero?` as the message. Only the originating map posts to Discord.

## Choose your setup

- **Cross-server chat:** Connect each map to the same MariaDB database and set `Enable_Cross_Chat` to `true`. Leave the Discord webhook empty.
- **Discord only:** Set `Enable_Cross_Chat` to `false` and configure a webhook. You can skip the MariaDB setup.
- **Both:** Enable cross-server chat and configure the same Discord webhook on every map.

Discord delivery is one-way, from ARK to Discord. No Discord bot is required.

## Installation

### 1. Install the plugin on each server

You'll need a Windows x64 dedicated server with [AsaApi 2.11](https://github.com/ArkServerApi/AsaApi/releases/tag/2.11) and the [Microsoft Visual C++ x64 Redistributable](https://aka.ms/vs/17/release/vc_redist.x64.exe).

1. Stop the ARK server.
2. Download `CrossServerChat-<version>-win64.zip` from the [latest release](https://github.com/DrunkMunki/ASA-CrossServerChat/releases/latest) and extract it to a temporary folder. The **Source code** archives do not contain the compiled plugin. You can also [build the package from source](#build-and-test-from-source).
3. Copy the `CrossServerChat` folder into `ShooterGame\Binaries\Win64\ArkApi\Plugins\`.
4. Check that `CrossServerChat.dll`, `libmariadb.dll`, `PluginInfo.json` and `config.json` are together in `Plugins\CrossServerChat\`. Keep both DLLs even for Discord-only setups.

### 2. Set up MariaDB for cross-server chat

Run this step **once per shared database**, not once per map. Use a MariaDB client such as HeidiSQL and an account that can create databases and tables.

```sql
CREATE DATABASE IF NOT EXISTS asa_chat CHARACTER SET utf8mb4 COLLATE utf8mb4_bin;
USE asa_chat;
```

With `asa_chat` selected, open and execute `schema.sql` from the full package. Run `SHOW TABLES;` to confirm that `asa_global_chat` and `asa_chat_sequence` exist.

Create a dedicated database user for the plugin. Grant it `SELECT`, `INSERT` and `UPDATE` on those two tables only. Restrict database access to the game servers.

### 3. Configure each map

Edit `Plugins\CrossServerChat\config.json` on **each server**. Keep the full file and change the settings below. The example uses two maps:

- **First server:** `ServerName` = `Island`, `Cluster` = `pve`
- **Second server:** `ServerName` = `Valguero`, `Cluster` = `pve`

`ServerName` must be unique within the cluster. Maps with the same name ignore each other's messages. `Cluster` must match exactly on maps that share chat. Use 1–48 letters (`A–Z`, `a–z`), digits, hyphens or underscores. Use different cluster names and Discord channels to keep separate communities apart.

If `Enable_Cross_Chat` is `true`, fill in the `MySQL` section. For example:

```json
{
  "HostAddress": "db.example.com",
  "Port": 3306,
  "Username": "asa_chat_user",
  "Password": "replace-with-your-database-password",
  "DataBaseName": "asa_chat",
  "RequireTLS": true,
  "CAFile": ""
}
```

Replace the example values with your MariaDB connection details. Use `127.0.0.1` only if MariaDB runs on the same machine as that map. For a remote database, use the hostname on its TLS certificate. If you use a private certificate authority, set `CAFile` to the absolute path of its PEM file, for example `C:/certs/mariadb-ca.pem`. Keep `RequireTLS` enabled unless the connection is local or protected by a secure tunnel.

### 4. Configure Discord (optional)

> **TLS limitation:** [AsaApi 2.11's HTTP client](https://github.com/ArkServerApi/AsaApi/blob/2.11/AsaApi/Core/Private/Tools/Requests.cpp#L329-L336) encrypts webhook traffic but does not verify the server certificate. An intermediary could intercept the webhook token and chat. If you require verified HTTPS, leave the webhook empty. This does not affect MariaDB TLS.

1. In Discord, open the destination channel's **Edit Channel → Integrations → Webhooks** settings. You need the **Manage Webhooks** permission.
2. Create a webhook, save it and select **Copy Webhook URL**.
3. Paste the URL into `WebHooks.Chat_Webhook.Webhook` on every map that should post to this channel. Use the URL as copied, without extra query parameters.

Keep `config.json` private. Anyone with the webhook URL can post to the channel.

### 5. Start the servers and test

Start each map and check `ShooterGame\Binaries\Win64\logs\ArkApi.log` for `[CrossServerChat]`. The startup line shows which features are enabled. Restart the server after changing its configuration.

1. Send `Hello from Island` in **Global** chat. Confirm it appears once on Valguero, then reply from Valguero.
2. If Discord is enabled, check the destination channel. The first successful delivery after startup logs `Discord confirmed first chat delivery via AsaApi HTTP`.
3. Send a tribe message and confirm it stays in tribe chat.

## Using chat

Players don't need a special command. Type in **Global** to send a message to the cluster. Tribe, alliance and local/proximity chat stay in their own channels.

- Spectators can use Global chat without a survivor. Their platform display name (or `Spectator` if unavailable) appears in-game, in the shared chat history and on Discord when enabled. Spectators have no tribe label. Admin styling still follows ARK's admin flag.
- `/tp` and other messages starting with a single `/` are reserved for commands and aren't forwarded.
- `//hello` is public chat. Both slashes appear in-game and on Discord.
- Common emoticons such as `:(`, `:)`, `:D` and `;)` stay outside the in-game colour tags so ARK can render them. Discord receives the original text.
- Discord mentions such as `@everyone` display as text without sending notifications.

AsaApi commands are excluded even if they use a different prefix. The plugin receives chat before ARK's default handler, so moderation that runs later may not prevent a message from being relayed.

## Customising the display

In `In_Game_Chat_Format`, set `ServerName_Format` to control the sender label and `Chat_Format` to control the message body. The default body is `{tribename} {playername}: {message}`. `TribeName_Format` and `PlayerName_Format` style the names separately. Players without a tribe have no tribe label.

- Set `Format_Local_Global` to `false` to keep ARK's standard appearance on the sending map. Messages from other maps still use the plugin's formatting.
- Set RGB values from 0 to 255 in `Colors.Default_Colors` and `Colors.Admin_Colors`. Admin styling uses ARK's native admin flag.
- Under `WebHooks.Chat_Webhook`, `Format_In_Tribe` uses `{0}` for player, `{1}` for tribe and `{2}` for text. `Format_No_Tribe` uses `{0}` for player and `{1}` for text.

Player and tribe names are limited to 128 UTF-8 bytes each, message text to 1,024 bytes and formatted Discord content to 2,000 bytes.

## Troubleshooting

- **MariaDB error 1146:** A required table is missing. Check `DataBaseName` and run `schema.sql` in that database.
- **Chat works on one map only:** Check that both maps use the same database and `Cluster`, different `ServerName` values and `Enable_Cross_Chat: true`.
- **Discord HTTP 404:** Check that the webhook still exists and copy its URL again. If there's no HTTP status, check the surrounding `[API]` log entries for connection errors.
- **Discord HTTP 429:** Discord is rate-limiting requests. The plugin waits before retrying. It retries rate limits and server errors up to three times.

## Maintenance

**Updates:** Every build contains a full installation. Stop each server and back up `config.json`. Extract the ZIP to a temporary folder and copy the contents of `CrossServerChat` into `Plugins\CrossServerChat\` **except `config.json`**. The packaged config has blank credentials. Restart each map after updating.

**Delivery:** The plugin skips earlier chat on startup and resumes from its last position after a temporary database disconnect. Each outbound queue holds 512 messages. New deliveries are dropped when a queue fills, and pending messages are lost on shutdown.

**Retention:** MariaDB keeps player names, tribe names and messages in `asa_global_chat` until you delete them. To retain seven days of chat, schedule the following query with a maintenance account. It removes up to 5,000 expired rows per run. Do not reset `asa_chat_sequence` while the plugin is running.

```sql
DELETE FROM asa_global_chat WHERE created_at < NOW() - INTERVAL 7 DAY LIMIT 5000;
```

## Build and test from source

Developers need PowerShell 7, Git, GitHub CLI and Visual Studio 2022 Build Tools with MSVC x64 and the Windows SDK. From the project root, run:

```powershell
.\setup.ps1 -WithTestServer
.\build.cmd
.\tests\integration.ps1
.\package.ps1
```

Setup downloads AsaApi 2.11 and MariaDB Connector/C 3.4.9 into `.deps`. The build runs offline formatting and mock webhook tests. The integration test uses a temporary local MariaDB 10.6.20 instance. To skip it, omit `-WithTestServer` and `.\tests\integration.ps1`.

Packaging writes `dist\CrossServerChat-<version>-win64.zip` using the version from `PluginInfo.json` and a blank configuration from `config.example.json`. To validate a configuration without contacting MariaDB or Discord, run `.\build\Tests.exe --check-config <path>`.

GitHub Actions runs the same build and tests on pushes and pull requests to `main`. Each successful run provides one full deployment ZIP for 30 days. Use **Run workflow** to start a build manually.

## Publishing a release

After the version change is on `main`, create an annotated tag matching `Version` in `PluginInfo.json` (for example, `v1.3` for `1.3`). The tag message becomes the public release notes.

```powershell
git tag -a v1.3 -m "Describe the changes in this release"
git push origin v1.3
```

Only a version tag push publishes a release. CI checks the tag against the plugin version, runs the Windows build and tests, verifies the ZIP's SHA-256 digest and attaches that full ZIP to the release.
