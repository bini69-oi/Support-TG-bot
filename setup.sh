#!/usr/bin/env bash

set -u

ROOT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
ENV_FILE="$ROOT_DIR/.env"

BOT_TOKEN=""
SUPPORT_CHAT_ID=""
SUPPORT_TOPIC_ID="0"
TELEGRAM_PROXY=""
DATABASE_PATH="/app/data/support_bot.sqlite3"
POLL_TIMEOUT_SECONDS="25"
OPERATOR_IDS=""
USER_MIN_INTERVAL_SECONDS="0"

RED=$'\033[0;31m'
GREEN=$'\033[0;32m'
YELLOW=$'\033[0;33m'
CYAN=$'\033[0;36m'
BOLD=$'\033[1m'
RESET=$'\033[0m'

pause() {
    printf '\nНажмите Enter, чтобы продолжить...'
    read -r _
}

info() {
    printf '%s[•]%s %s\n' "$CYAN" "$RESET" "$1"
}

success() {
    printf '%s[✓]%s %s\n' "$GREEN" "$RESET" "$1"
}

error() {
    printf '%s[✗]%s %s\n' "$RED" "$RESET" "$1" >&2
}

mask_secret() {
    local value="$1"
    if [[ -z "$value" ]]; then
        printf 'не задан'
    elif (( ${#value} <= 10 )); then
        printf '********'
    else
        printf '%s...%s' "${value:0:6}" "${value: -4}"
    fi
}

load_config() {
    [[ -f "$ENV_FILE" ]] || return 0

    while IFS='=' read -r key value; do
        [[ -z "$key" || "$key" == \#* ]] && continue
        case "$key" in
            BOT_TOKEN) BOT_TOKEN="$value" ;;
            SUPPORT_CHAT_ID) SUPPORT_CHAT_ID="$value" ;;
            SUPPORT_TOPIC_ID) SUPPORT_TOPIC_ID="$value" ;;
            TELEGRAM_PROXY) TELEGRAM_PROXY="$value" ;;
            TG_PROXY)
                [[ -z "$TELEGRAM_PROXY" ]] && TELEGRAM_PROXY="$value"
                ;;
            DATABASE_PATH) DATABASE_PATH="$value" ;;
            POLL_TIMEOUT_SECONDS) POLL_TIMEOUT_SECONDS="$value" ;;
            OPERATOR_IDS) OPERATOR_IDS="$value" ;;
            USER_MIN_INTERVAL_SECONDS) USER_MIN_INTERVAL_SECONDS="$value" ;;
        esac
    done < "$ENV_FILE"
}

validate_single_line() {
    local value="$1"
    [[ "$value" != *$'\n'* && "$value" != *$'\r'* && "$value" != *' '* ]]
}

save_config() {
    if ! validate_single_line "$BOT_TOKEN" ||
       ! validate_single_line "$SUPPORT_CHAT_ID" ||
       ! validate_single_line "$SUPPORT_TOPIC_ID" ||
       ! validate_single_line "$TELEGRAM_PROXY" ||
       ! validate_single_line "$OPERATOR_IDS" ||
       ! validate_single_line "$DATABASE_PATH"; then
        error "Значения не должны содержать пробелы или переносы строк."
        return 1
    fi

    local temporary_file
    temporary_file="$(mktemp "$ROOT_DIR/.env.tmp.XXXXXX")" || return 1
    chmod 600 "$temporary_file"

    {
        printf 'BOT_TOKEN=%s\n' "$BOT_TOKEN"
        printf 'SUPPORT_CHAT_ID=%s\n' "$SUPPORT_CHAT_ID"
        printf 'SUPPORT_TOPIC_ID=%s\n' "$SUPPORT_TOPIC_ID"
        printf 'TELEGRAM_PROXY=%s\n' "$TELEGRAM_PROXY"
        printf 'DATABASE_PATH=%s\n' "$DATABASE_PATH"
        printf 'POLL_TIMEOUT_SECONDS=%s\n' "$POLL_TIMEOUT_SECONDS"
        printf 'OPERATOR_IDS=%s\n' "$OPERATOR_IDS"
        printf 'USER_MIN_INTERVAL_SECONDS=%s\n' "$USER_MIN_INTERVAL_SECONDS"
    } > "$temporary_file"

    mv "$temporary_file" "$ENV_FILE"
    chmod 600 "$ENV_FILE"
    success "Настройки сохранены в $ENV_FILE"
}

route_description() {
    if [[ -z "$SUPPORT_CHAT_ID" ]]; then
        printf 'не настроен'
    elif [[ "$SUPPORT_TOPIC_ID" != "0" ]]; then
        printf 'топик %s в группе %s' "$SUPPORT_TOPIC_ID" "$SUPPORT_CHAT_ID"
    elif [[ "$SUPPORT_CHAT_ID" == -* ]]; then
        printf 'группа %s (без топика)' "$SUPPORT_CHAT_ID"
    else
        printf 'личные сообщения оператора %s' "$SUPPORT_CHAT_ID"
    fi
}

show_header() {
    clear
    printf '%s%s╔══════════════════════════════════════════════╗%s\n' "$CYAN" "$BOLD" "$RESET"
    printf '%s%s║        SUPPORT BOT — НАСТРОЙКА               ║%s\n' "$CYAN" "$BOLD" "$RESET"
    printf '%s%s╚══════════════════════════════════════════════╝%s\n\n' "$CYAN" "$BOLD" "$RESET"

    printf '  Токен:       %s\n' "$(mask_secret "$BOT_TOKEN")"
    printf '  Поддержка:   %s\n' "$(route_description)"
    printf '  Прокси:      %s\n' "${TELEGRAM_PROXY:-не используется}"
    printf '  Операторы:   %s\n' "${OPERATOR_IDS:-любой участник чата}"
    printf '  Антифлуд:    %s\n' "$(antiflood_description)"
    printf '  Poll timeout: %s секунд\n\n' "$POLL_TIMEOUT_SECONDS"
}

antiflood_description() {
    if [[ "$USER_MIN_INTERVAL_SECONDS" == "0" || -z "$USER_MIN_INTERVAL_SECONDS" ]]; then
        printf 'выключен'
    else
        printf 'мин. интервал %s сек' "$USER_MIN_INTERVAL_SECONDS"
    fi
}

configure_token() {
    show_header
    info "Получите токен у @BotFather."
    printf 'Введите BOT_TOKEN (ввод скрыт): '
    read -rs token
    printf '\n'

    if [[ ! "$token" =~ ^[0-9]+:[A-Za-z0-9_-]+$ ]]; then
        error "Токен выглядит некорректно."
        pause
        return
    fi
    BOT_TOKEN="$token"
    save_config
    pause
}

configure_route() {
    show_header
    printf '%sКуда отправлять сообщения пользователей?%s\n\n' "$BOLD" "$RESET"
    printf '  1. В личные сообщения оператора\n'
    printf '  2. В обычную группу\n'
    printf '  3. В конкретный топик группы\n'
    printf '  0. Назад\n\n'
    printf 'Выберите вариант: '
    read -r choice

    case "$choice" in
        1)
            info "Оператор должен сначала нажать /start у бота."
            printf 'Введите Telegram ID оператора: '
            read -r chat_id
            if [[ ! "$chat_id" =~ ^[1-9][0-9]*$ ]]; then
                error "ID оператора должен быть положительным числом."
                pause
                return
            fi
            SUPPORT_CHAT_ID="$chat_id"
            SUPPORT_TOPIC_ID="0"
            ;;
        2)
            printf 'Введите ID группы (обычно начинается с -100): '
            read -r chat_id
            if [[ ! "$chat_id" =~ ^-[0-9]+$ ]]; then
                error "ID группы должен быть отрицательным числом."
                pause
                return
            fi
            SUPPORT_CHAT_ID="$chat_id"
            SUPPORT_TOPIC_ID="0"
            ;;
        3)
            printf 'Введите ID группы (обычно начинается с -100): '
            read -r chat_id
            printf 'Введите Message Thread ID топика: '
            read -r topic_id
            if [[ ! "$chat_id" =~ ^-[0-9]+$ ]] ||
               [[ ! "$topic_id" =~ ^[1-9][0-9]*$ ]]; then
                error "Проверьте ID группы и топика."
                pause
                return
            fi
            SUPPORT_CHAT_ID="$chat_id"
            SUPPORT_TOPIC_ID="$topic_id"
            ;;
        0) return ;;
        *)
            error "Неизвестный пункт."
            pause
            return
            ;;
    esac

    save_config
    pause
}

configure_proxy() {
    show_header
    info "Оставьте поле пустым, чтобы подключаться к Telegram напрямую."
    printf '%sПримеры:%s\n' "$BOLD" "$RESET"
    printf '  socks5h://127.0.0.1:1080\n'
    printf '  socks5h://user:password@host:port\n'
    printf '  http://user:password@host:port\n\n'
    printf 'Введите прокси: '
    read -r proxy

    if [[ -n "$proxy" ]] &&
       [[ ! "$proxy" =~ ^(https?|socks4|socks4a|socks5|socks5h)://[^[:space:]]+$ ]]; then
        error "Неподдерживаемый формат прокси."
        pause
        return
    fi
    TELEGRAM_PROXY="$proxy"
    save_config
    pause
}

configure_timeout() {
    show_header
    printf 'Введите timeout long polling от 1 до 50 секунд [%s]: ' \
        "$POLL_TIMEOUT_SECONDS"
    read -r timeout
    [[ -z "$timeout" ]] && timeout="$POLL_TIMEOUT_SECONDS"

    if [[ ! "$timeout" =~ ^[0-9]+$ ]] ||
       (( timeout < 1 || timeout > 50 )); then
        error "Допустимое значение: от 1 до 50."
        pause
        return
    fi
    POLL_TIMEOUT_SECONDS="$timeout"
    save_config
    pause
}

configure_operators() {
    show_header
    info "Список Telegram ID операторов через запятую (например 123,456)."
    info "Пусто — отвечать может любой участник чата поддержки."
    printf 'OPERATOR_IDS [%s]: ' "${OPERATOR_IDS:-пусто}"
    read -r operators

    if [[ -n "$operators" ]] &&
       [[ ! "$operators" =~ ^[0-9]+(,[0-9]+)*$ ]]; then
        error "Допустимы только числа, разделённые запятыми, без пробелов."
        pause
        return
    fi
    OPERATOR_IDS="$operators"

    printf 'Минимальный интервал между сообщениями пользователя, сек (0–60) [%s]: ' \
        "$USER_MIN_INTERVAL_SECONDS"
    read -r interval
    [[ -z "$interval" ]] && interval="$USER_MIN_INTERVAL_SECONDS"
    if [[ ! "$interval" =~ ^[0-9]+$ ]] || (( interval < 0 || interval > 60 )); then
        error "Допустимое значение: от 0 до 60."
        pause
        return
    fi
    USER_MIN_INTERVAL_SECONDS="$interval"

    save_config
    pause
}

curl_telegram() {
    local url="$1"
    shift
    local arguments=(-fsS --connect-timeout 10 --max-time 30)
    [[ -n "$TELEGRAM_PROXY" ]] && arguments+=(--proxy "$TELEGRAM_PROXY")
    curl "${arguments[@]}" "$url" "$@"
}

test_telegram() {
    show_header
    if [[ -z "$BOT_TOKEN" || -z "$SUPPORT_CHAT_ID" ]]; then
        error "Сначала настройте токен и получателя сообщений."
        pause
        return
    fi
    if ! command -v curl >/dev/null 2>&1; then
        error "Для проверки требуется curl."
        pause
        return
    fi

    info "Проверяю подключение к Telegram API..."
    local get_me_response
    if ! get_me_response="$(curl_telegram \
        "https://api.telegram.org/bot${BOT_TOKEN}/getMe")"; then
        error "Telegram API недоступен. Проверьте сеть и прокси."
        pause
        return
    fi
    if [[ "$get_me_response" != *'"ok":true'* ]]; then
        error "Telegram отклонил токен."
        pause
        return
    fi
    success "Токен и подключение работают."

    local parameters=(
        --data-urlencode "chat_id=$SUPPORT_CHAT_ID"
        --data-urlencode "text=✅ Проверка Support Bot: настройки Telegram работают."
    )
    if [[ "$SUPPORT_TOPIC_ID" != "0" ]]; then
        parameters+=(--data-urlencode "message_thread_id=$SUPPORT_TOPIC_ID")
    fi

    info "Отправляю тестовое сообщение оператору..."
    local send_response
    if ! send_response="$(curl_telegram \
        "https://api.telegram.org/bot${BOT_TOKEN}/sendMessage" \
        -X POST "${parameters[@]}")"; then
        error "Не удалось отправить сообщение."
        pause
        return
    fi
    if [[ "$send_response" == *'"ok":true'* ]]; then
        success "Тестовое сообщение отправлено."
    else
        error "Telegram не принял сообщение. Проверьте ID чата, топик и права бота."
    fi
    pause
}

docker_compose() {
    if docker compose version >/dev/null 2>&1; then
        docker compose "$@"
    elif command -v docker-compose >/dev/null 2>&1; then
        docker-compose "$@"
    else
        error "Docker Compose не найден."
        return 1
    fi
}

start_bot() {
    show_header
    if [[ -z "$BOT_TOKEN" || -z "$SUPPORT_CHAT_ID" ]]; then
        error "Сначала настройте токен и маршрут поддержки."
        pause
        return
    fi
    save_config || {
        pause
        return
    }
    info "Собираю и запускаю контейнер..."
    if (cd "$ROOT_DIR" && docker_compose up -d --build); then
        success "Бот запущен."
    else
        error "Не удалось запустить бота."
    fi
    pause
}

show_logs() {
    show_header
    info "Для выхода из логов нажмите Ctrl+C."
    (cd "$ROOT_DIR" && docker_compose logs -f --tail=100 support-bot)
    pause
}

stop_bot() {
    show_header
    if (cd "$ROOT_DIR" && docker_compose down); then
        success "Бот остановлен."
    else
        error "Не удалось остановить бота."
    fi
    pause
}

main_menu() {
    load_config
    while true; do
        show_header
        printf '  %s1.%s Изменить токен бота\n' "$GREEN" "$RESET"
        printf '  %s2.%s Настроить личку / группу / топик\n' "$GREEN" "$RESET"
        printf '  %s3.%s Настроить прокси Telegram\n' "$GREEN" "$RESET"
        printf '  %s4.%s Настроить polling timeout\n' "$GREEN" "$RESET"
        printf '  %s5.%s Операторы и антифлуд\n' "$GREEN" "$RESET"
        printf '  %s6.%s Проверить Telegram и отправить тест\n' "$YELLOW" "$RESET"
        printf '  %s7.%s Собрать и запустить бота\n' "$CYAN" "$RESET"
        printf '  %s8.%s Посмотреть логи\n' "$CYAN" "$RESET"
        printf '  %s9.%s Остановить бота\n' "$RED" "$RESET"
        printf '  %s0.%s Выход\n\n' "$RESET" "$RESET"
        printf 'Выберите действие: '
        read -r choice

        case "$choice" in
            1) configure_token ;;
            2) configure_route ;;
            3) configure_proxy ;;
            4) configure_timeout ;;
            5) configure_operators ;;
            6) test_telegram ;;
            7) start_bot ;;
            8) show_logs ;;
            9) stop_bot ;;
            0) exit 0 ;;
            *)
                error "Выберите пункт от 0 до 9."
                pause
                ;;
        esac
    done
}

main_menu
