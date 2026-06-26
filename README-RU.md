<div align="center">

<img src="docs/banner.png" alt="bini69-oi — Support Telegram Bot" width="820">

# 🛟 Support Telegram Bot

**Лёгкий Telegram-бот поддержки для прямого общения пользователей с операторами.**

[![Release](https://img.shields.io/github/v/release/bini69-oi/Support-Telegram-Bot)](https://github.com/bini69-oi/Support-Telegram-Bot/releases)
[![CI](https://github.com/bini69-oi/Support-Telegram-Bot/actions/workflows/ci.yml/badge.svg)](https://github.com/bini69-oi/Support-Telegram-Bot/actions/workflows/ci.yml)
[![C++20](https://img.shields.io/badge/C%2B%2B-20-blue.svg)](https://isocpp.org/)
[![Docker](https://img.shields.io/badge/Docker-ready-2496ED.svg)](https://www.docker.com/)

[🇬🇧 English](README.md) | **🇷🇺 Русский**

<img src="docs/architecture.svg" alt="Архитектура Support Telegram Bot" width="820">

</div>

> [!CAUTION]
> Токен бота, данные прокси и содержимое `.env` являются секретами. Никогда
> не публикуйте их в Issues, логах, скриншотах или коммитах. При утечке токена
> немедленно отзовите его через `@BotFather`.

Support Telegram Bot пересылает сообщения пользователей в личный чат
оператора, группу или отдельный топик. Оператор отвечает через бота, а
обращения и состояния ответов сохраняются в SQLite.

<details>
<summary>💬 Как устроен диалог</summary>

```text
Пользователь                     Support Bot                     Оператор
 │                                  │                               │
 ├── Текст / фото / документ ──────►├── Обращение + сообщение ─────►│
 │                                  │                               │
 │                                  │◄── Ответ + сообщение ─────────┤
 │◄── Ответ оператора ──────────────┤                               │
```

Первое сообщение пользователя автоматически создаёт обращение. Следующие
сообщения добавляются к нему, пока пользователь или оператор не закроет
диалог.

</details>

## Возможности

- прямой диалог пользователя с оператором без анкет;
- выбор темы обращения кнопками — категория попадает в карточку;
- текст, фото, видео, документы, голосовые и другие сообщения Telegram;
- отправка обращений в личку оператора, группу или конкретный топик;
- карточка пользователя с именем, username, Telegram ID, языком и профилем;
- кнопки **Ответить** и **Закрыть**, а также команды `/tickets`, `/stats`, `/cancel`;
- список операторов и защита от флуда (опционально);
- устойчивый клиент Telegram с автоповтором и учётом `retry_after`;
- доставка «не реже одного раза»: обновление подтверждается только после обработки;
- хранение обращений и состояний ответов в SQLite;
- поддержка HTTP(S), SOCKS4 и SOCKS5 прокси;
- интерактивное меню настройки;
- healthcheck контейнера и структурированные логи с метками времени;
- запуск через Docker Compose или нативную сборку C++20;
- модульные тесты (CTest), автоматические проверки и GitHub Releases.

## Установка

### Требования

- Linux-сервер;
- Docker и Docker Compose;
- Telegram-бот, созданный через [@BotFather](https://t.me/BotFather);
- Telegram ID оператора, группы или топика.

Склонируйте репозиторий:

```bash
git clone https://github.com/bini69-oi/Support-Telegram-Bot.git
cd Support-Telegram-Bot
```

Запустите интерактивную настройку:

```bash
./setup.sh
```

Через меню можно настроить токен, маршрут поддержки, прокси, polling timeout,
проверить подключение, запустить бота, посмотреть логи или остановить его.

## Маршрут поддержки

<details>
<summary>👤 Личные сообщения оператора</summary>

```dotenv
SUPPORT_CHAT_ID=123456789
SUPPORT_TOPIC_ID=0
```

Оператор должен сначала открыть бота и нажать `/start`. Telegram не позволяет
ботам начинать личный диалог самостоятельно.

</details>

<details>
<summary>👥 Telegram-группа</summary>

```dotenv
SUPPORT_CHAT_ID=-1001234567890
SUPPORT_TOPIC_ID=0
```

Добавьте бота в группу и разрешите ему читать и отправлять сообщения.

</details>

<details>
<summary>🧵 Топик форума</summary>

```dotenv
SUPPORT_CHAT_ID=-1001234567890
SUPPORT_TOPIC_ID=42
```

В `SUPPORT_CHAT_ID` указывается ID группы, в `SUPPORT_TOPIC_ID` — Message
Thread ID нужного топика.

</details>

## Конфигурация

Меню настройки сохраняет параметры в `.env` с правами доступа `600`.

```dotenv
BOT_TOKEN=123456789:replace_with_botfather_token
SUPPORT_CHAT_ID=-1001234567890
SUPPORT_TOPIC_ID=0
TELEGRAM_PROXY=
DATABASE_PATH=/app/data/support_bot.sqlite3
POLL_TIMEOUT_SECONDS=25
```

| Переменная | Обязательна | Описание |
|---|---:|---|
| `BOT_TOKEN` | Да | Токен, полученный у `@BotFather` |
| `SUPPORT_CHAT_ID` | Да | Telegram ID оператора или группы |
| `SUPPORT_TOPIC_ID` | Нет | ID топика; `0` отключает маршрутизацию в топик |
| `TELEGRAM_PROXY` | Нет | Прокси для всех запросов Telegram API |
| `DATABASE_PATH` | Нет | Путь к базе SQLite |
| `POLL_TIMEOUT_SECONDS` | Нет | Long polling timeout от `1` до `50` |
| `OPERATOR_IDS` | Нет | ID операторов через запятую; пусто — любой участник чата |
| `USER_MIN_INTERVAL_SECONDS` | Нет | Антифлуд-интервал `0`–`60`; `0` отключает |

## Прокси

```dotenv
TELEGRAM_PROXY=http://host:port
TELEGRAM_PROXY=http://user:password@host:port
TELEGRAM_PROXY=socks5://host:port
TELEGRAM_PROXY=socks5h://user:password@host:port
```

Для SOCKS5 рекомендуется `socks5h://`, чтобы DNS-запросы также выполнялись
через прокси. Для совместимости поддерживается переменная `TG_PROXY`.

## Команды

### Пользователь

- `/start`, `/help` или `/new` — показать приветствие и выбор темы;
- нажмите кнопку темы и опишите вопрос (или просто отправьте сообщение);
- `/close` — закрыть текущее обращение.

### Оператор

- `/start` или `/help` — показать инструкцию;
- `/tickets` — показать до 20 открытых обращений;
- `/stats` — счётчики открытых, закрытых и созданных сегодня обращений;
- `/cancel` — отменить случайно начатый ответ по кнопке **Ответить**;
- **Ответить** — выбрать обращение для следующего сообщения (или ответьте на карточку);
- **Закрыть** — закрыть обращение;
- `/close` ответом на сообщение — альтернативное закрытие.

Явный ответ (reply) на карточку обращения всегда важнее «отложенного» ответа по
кнопке, поэтому сообщения не попадают не в то обращение. Если задан
`OPERATOR_IDS`, отвечать и закрывать могут только указанные аккаунты.

## Управление через Docker

```bash
# Собрать и запустить
docker compose up -d --build

# Смотреть логи
docker compose logs -f --tail=100 support-bot

# Перезапустить
docker compose restart support-bot

# Остановить
docker compose down
```

База SQLite хранится в Docker-томе `support_bot_data` и не удаляется при
пересборке контейнера. Контейнер работает под непривилегированным пользователем,
поэтому именованный том избавляет от ручной настройки прав. Чтобы хранить базу в
локальной папке `./data`, замените том в `docker-compose.yml` на
`- ./data:/app/data` и заранее выполните `chown -R 10001:10001 data`.

## Локальная сборка

Нужны CMake 3.20+, компилятор C++20, libcurl, SQLite3 и nlohmann-json.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

Флаг `-DSUPPORT_BOT_WERROR=ON` превращает предупреждения в ошибки (как в CI).

<details>
<summary>🛠 Решение проблем</summary>

### Бот не отвечает

- проверьте токен через пункт 5 в `setup.sh`;
- убедитесь, что контейнер запущен;
- изучите `docker compose logs -f support-bot`;
- настройте `TELEGRAM_PROXY`, если Telegram недоступен напрямую.

### Сообщения не приходят в группу или топик

- проверьте `SUPPORT_CHAT_ID` и `SUPPORT_TOPIC_ID`;
- убедитесь, что бот добавлен в группу;
- разрешите боту отправлять сообщения;
- убедитесь, что выбранный топик не закрыт.

### Бот не может написать оператору в личку

Оператор должен открыть бота и хотя бы один раз нажать `/start`.

### Бот падает с ошибкой `unable to open database file`

Непривилегированный контейнер не может писать в каталог базы. Используйте том по
умолчанию (`docker compose up -d` как есть) или, если монтируете `./data`,
выполните `chown -R 10001:10001 data`, чтобы пользователь `10001` (пользователь
`bot` внутри контейнера) мог создать файл.

</details>

## Структура проекта

```text
Support-Telegram-Bot/
├── .github/             CI, релизы и шаблоны Issues
├── include/             заголовочные файлы C++
├── src/                 исходный код C++
├── tests/               модульные тесты CTest
├── docs/                диаграммы и ресурсы
├── Dockerfile
├── docker-compose.yml
├── setup.sh             интерактивная настройка
├── README.md            документация на английском
└── README-RU.md         документация на русском
```

## Разработка

- [История изменений](CHANGELOG.md)
- [Участие в разработке](CONTRIBUTING.md)
- [Политика безопасности](SECURITY.md)
- [Релизы](https://github.com/bini69-oi/Support-Telegram-Bot/releases)

<div align="center">

Проект использует **C++20**, **libcurl**, **SQLite3** и **nlohmann/json**.

</div>
