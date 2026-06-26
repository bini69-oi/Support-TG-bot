<div align="center">

<img src="docs/banner.png" alt="bini69-oi — Support Telegram Bot" width="820">

# 🛟 Support Telegram Bot

**A lightweight Telegram support desk with direct communication between users and operators.**

[![Release](https://img.shields.io/github/v/release/bini69-oi/Support-Telegram-Bot)](https://github.com/bini69-oi/Support-Telegram-Bot/releases)
[![CI](https://github.com/bini69-oi/Support-Telegram-Bot/actions/workflows/ci.yml/badge.svg)](https://github.com/bini69-oi/Support-Telegram-Bot/actions/workflows/ci.yml)
[![C++20](https://img.shields.io/badge/C%2B%2B-20-blue.svg)](https://isocpp.org/)
[![Docker](https://img.shields.io/badge/Docker-ready-2496ED.svg)](https://www.docker.com/)

**🇬🇧 English** | [🇷🇺 Русский](README-RU.md)

<img src="docs/architecture.svg" alt="Support Telegram Bot architecture" width="820">

</div>

> [!CAUTION]
> The bot token, proxy credentials, and `.env` contents are secrets. Never
> publish them in Issues, logs, screenshots, or commits. If a token is leaked,
> revoke it immediately through `@BotFather`.

Support Telegram Bot forwards user messages to an operator's private chat,
group, or forum topic. The operator replies through the bot, while tickets and
reply state are stored in SQLite.

<details>
<summary>💬 How the conversation works</summary>

```text
User                            Support Bot                     Operator
 │                                  │                              │
 ├── Text / photo / document ──────►├── Ticket + message ─────────►│
 │                                  │                              │
 │                                  │◄── Reply + message ──────────┤
 │◄── Operator response ────────────┤                              │
```

The first user message creates a ticket automatically. Further messages are
added to the same ticket until the user or operator closes it.

</details>

## Features

- direct user-to-operator conversation without questionnaires;
- inline topic/category picker that tags every new ticket;
- text, photos, videos, documents, voice messages, and other Telegram content;
- delivery to an operator's private chat, group, or specific forum topic;
- user card with name, username, Telegram ID, language, and profile link;
- **Reply** and **Close** buttons for operators, plus `/tickets`, `/stats`, and `/cancel`;
- optional operator allow-list and per-user flood protection;
- resilient Telegram client with automatic retry/backoff that honors `retry_after`;
- at-least-once delivery: updates are only acknowledged after they are handled;
- persistent ticket and reply state in SQLite;
- HTTP(S), SOCKS4, and SOCKS5 proxy support;
- interactive configuration menu;
- container healthcheck and structured, timestamped logs;
- Docker Compose and native C++20 builds;
- unit tests (CTest), automated CI checks, and GitHub Releases.

## Installation

### Requirements

- Linux server;
- Docker and Docker Compose;
- a Telegram bot created through [@BotFather](https://t.me/BotFather);
- the Telegram ID of an operator, group, or forum topic.

Clone the repository:

```bash
git clone https://github.com/bini69-oi/Support-Telegram-Bot.git
cd Support-Telegram-Bot
```

Run the interactive setup:

```bash
./setup.sh
```

The menu lets you configure the bot token, support destination, Telegram
proxy, polling timeout, connection test, startup, logs, and shutdown.

## Support destination

<details>
<summary>👤 Operator private chat</summary>

```dotenv
SUPPORT_CHAT_ID=123456789
SUPPORT_TOPIC_ID=0
```

The operator must open the bot and press `/start` first. Telegram does not
allow bots to initiate private conversations.

</details>

<details>
<summary>👥 Telegram group</summary>

```dotenv
SUPPORT_CHAT_ID=-1001234567890
SUPPORT_TOPIC_ID=0
```

Add the bot to the group and grant permission to read and send messages.

</details>

<details>
<summary>🧵 Forum topic</summary>

```dotenv
SUPPORT_CHAT_ID=-1001234567890
SUPPORT_TOPIC_ID=42
```

Use the group ID as `SUPPORT_CHAT_ID` and the topic's Message Thread ID as
`SUPPORT_TOPIC_ID`.

</details>

## Configuration

The setup menu stores configuration in `.env` with `600` permissions.

```dotenv
BOT_TOKEN=123456789:replace_with_botfather_token
SUPPORT_CHAT_ID=-1001234567890
SUPPORT_TOPIC_ID=0
TELEGRAM_PROXY=
DATABASE_PATH=/app/data/support_bot.sqlite3
POLL_TIMEOUT_SECONDS=25
```

| Variable | Required | Description |
|---|---:|---|
| `BOT_TOKEN` | Yes | Token issued by `@BotFather` |
| `SUPPORT_CHAT_ID` | Yes | Operator or group Telegram ID |
| `SUPPORT_TOPIC_ID` | No | Forum topic ID; `0` disables topic routing |
| `TELEGRAM_PROXY` | No | Proxy used for all Telegram API requests |
| `DATABASE_PATH` | No | SQLite database path |
| `POLL_TIMEOUT_SECONDS` | No | Long polling timeout from `1` to `50` |
| `OPERATOR_IDS` | No | Comma-separated operator IDs; empty trusts any chat member |
| `USER_MIN_INTERVAL_SECONDS` | No | Anti-flood interval `0`–`60`; `0` disables it |

## Proxy

```dotenv
TELEGRAM_PROXY=http://host:port
TELEGRAM_PROXY=http://user:password@host:port
TELEGRAM_PROXY=socks5://host:port
TELEGRAM_PROXY=socks5h://user:password@host:port
```

`socks5h://` is recommended for SOCKS5 because DNS resolution is performed
through the proxy. The legacy `TG_PROXY` variable is also supported.

## Commands

### User

- `/start`, `/help`, or `/new` — show the welcome message and topic picker;
- pick a topic button, then describe the issue (or just send a message);
- `/close` — close the current ticket.

### Operator

- `/start` or `/help` — show operator instructions;
- `/tickets` — list up to 20 open tickets;
- `/stats` — open, closed, and today's ticket counts;
- `/cancel` — drop a pending **Reply** that was started by mistake;
- **Reply** — select a ticket for the next message (or just reply to its card);
- **Close** — close a ticket;
- `/close` as a reply — alternative way to close a ticket.

An explicit reply to a ticket card always takes priority over a pending
**Reply**, so answers never land on the wrong ticket. When `OPERATOR_IDS` is set,
only those accounts may reply or close.

## Docker management

```bash
# Build and start
docker compose up -d --build

# Follow logs
docker compose logs -f --tail=100 support-bot

# Restart
docker compose restart support-bot

# Stop
docker compose down
```

SQLite data lives in the `support_bot_data` Docker volume and survives container
rebuilds. The container runs as a non-root user, so the named volume avoids any
host-side permission setup. To keep the database in a local `./data` folder
instead, switch the volume in `docker-compose.yml` to `- ./data:/app/data` and
run `chown -R 10001:10001 data` first.

## Native build

Required packages: CMake 3.20+, a C++20 compiler, libcurl, SQLite3, and
nlohmann-json.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

Pass `-DSUPPORT_BOT_WERROR=ON` to treat warnings as errors (used in CI).

<details>
<summary>🛠 Troubleshooting</summary>

### The bot does not respond

- validate the token through option 5 in `setup.sh`;
- check that the container is running;
- inspect `docker compose logs -f support-bot`;
- configure `TELEGRAM_PROXY` if Telegram is unavailable directly.

### Messages do not reach the group or topic

- verify `SUPPORT_CHAT_ID` and `SUPPORT_TOPIC_ID`;
- ensure the bot is a member of the group;
- grant the bot permission to send messages;
- ensure that the selected topic is open.

### The bot cannot contact the operator privately

The operator must open the bot and press `/start` at least once.

### The bot crashes with `unable to open database file`

The non-root container cannot write the database directory. Use the default
named volume (`docker compose up -d` as shipped), or, if you bind-mount
`./data`, run `chown -R 10001:10001 data` so user `10001` (the container's `bot`
user) can create the file.

</details>

## Project files

```text
Support-Telegram-Bot/
├── .github/             CI, releases, and Issue templates
├── include/             C++ headers
├── src/                 C++ sources
├── tests/               CTest unit tests
├── docs/                diagrams and assets
├── Dockerfile
├── docker-compose.yml
├── setup.sh             interactive setup
├── README.md            English documentation
└── README-RU.md         Russian documentation
```

## Development

- [Changelog](CHANGELOG.md)
- [Contributing guide](CONTRIBUTING.md)
- [Security policy](SECURITY.md)
- [Releases](https://github.com/bini69-oi/Support-Telegram-Bot/releases)

<div align="center">

Built with **C++20**, **libcurl**, **SQLite3**, and **nlohmann/json**.

</div>
