#include "support_bot.hpp"

#include "log.hpp"
#include "text_utils.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <exception>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string_view>
#include <thread>

namespace support_bot {
namespace {

constexpr std::array<std::string_view, 4> kCategories{
    "🛠 Технический вопрос",
    "💳 Оплата и подписка",
    "💡 Предложение",
    "💬 Другое",
};

constexpr std::size_t kMaxMessageChunk = 3500;
constexpr std::size_t kNameLimit = 128;
constexpr std::size_t kShortLimit = 64;
// How many times a single update may be redelivered before it is skipped, so a
// permanently-failing update cannot wedge the polling loop forever.
constexpr int kMaxUpdateRetries = 5;

[[nodiscard]] std::int64_t message_id_of(const nlohmann::json& message) {
    return message.value("message_id", std::int64_t{0});
}

[[nodiscard]] std::int64_t chat_id_of(const nlohmann::json& message) {
    if (!message.contains("chat") || !message.at("chat").is_object()) {
        return 0;
    }
    return message.at("chat").value("id", std::int64_t{0});
}

[[nodiscard]] std::int64_t user_id_of(const nlohmann::json& container) {
    if (!container.contains("from") || !container.at("from").is_object()) {
        return 0;
    }
    return container.at("from").value("id", std::int64_t{0});
}

}  // namespace

SupportBot::SupportBot(Config config)
    : config_{std::move(config)},
      database_{config_.database_path},
      telegram_{config_.bot_token, config_.telegram_proxy} {
    database_.initialize();

    const std::filesystem::path db_path{config_.database_path};
    const std::filesystem::path directory =
        db_path.has_parent_path() ? db_path.parent_path() : std::filesystem::path{"."};
    heartbeat_path_ = (directory / "heartbeat").string();
}

void SupportBot::run(const std::atomic_bool& stop_requested) {
    log_info("Support bot started");
    register_commands();

    int backoff_seconds = 1;
    while (!stop_requested.load()) {
        try {
            const auto updates =
                telegram_.get_updates(update_offset_, config_.poll_timeout_seconds);
            backoff_seconds = 1;  // a successful poll resets the backoff window
            write_heartbeat();

            bool repoll_same_offset = false;
            for (const auto& update : updates) {
                const auto update_id = update.value("update_id", std::int64_t{0});
                try {
                    handle_update(update);
                    update_offset_ = update_id + 1;
                    retry_update_id_ = 0;
                    retry_count_ = 0;
                } catch (const TelegramApiError& error) {
                    log_error("update " + std::to_string(update_id) + ": " + error.what());
                    if (error.retryable &&
                        !(update_id == retry_update_id_ &&
                          ++retry_count_ > kMaxUpdateRetries)) {
                        // Leave the offset where it is so Telegram redelivers,
                        // but only up to kMaxUpdateRetries times in a row.
                        retry_update_id_ = update_id;
                        repoll_same_offset = true;
                        break;
                    }
                    if (error.retryable) {
                        log_error("giving up on update " + std::to_string(update_id) +
                                  " after " + std::to_string(retry_count_) + " retries");
                    }
                    update_offset_ = update_id + 1;  // skip a stuck/permanent failure
                    retry_update_id_ = 0;
                    retry_count_ = 0;
                } catch (const std::exception& error) {
                    log_error("update " + std::to_string(update_id) + ": " + error.what());
                    update_offset_ = update_id + 1;
                    retry_update_id_ = 0;
                    retry_count_ = 0;
                }
            }

            if (repoll_same_offset && !stop_requested.load()) {
                std::this_thread::sleep_for(std::chrono::seconds{2});
            }
        } catch (const TelegramApiError& error) {
            if (error.status == 401 || error.status == 404) {
                log_error(std::string{"Fatal: bot token rejected by Telegram — "} +
                          error.what());
                return;
            }
            if (error.status == 409) {
                log_error("Conflict (409): another getUpdates consumer is running");
            } else {
                log_error(std::string{"Polling error: "} + error.what());
            }
            if (!stop_requested.load()) {
                std::this_thread::sleep_for(std::chrono::seconds{backoff_seconds});
                backoff_seconds = std::min(backoff_seconds * 2, 60);
            }
        } catch (const std::exception& error) {
            log_error(std::string{"Polling error: "} + error.what());
            if (!stop_requested.load()) {
                std::this_thread::sleep_for(std::chrono::seconds{backoff_seconds});
                backoff_seconds = std::min(backoff_seconds * 2, 60);
            }
        }
    }

    log_info("Support bot stopped");
}

void SupportBot::register_commands() {
    try {
        const nlohmann::json user_commands = nlohmann::json::array({
            {{"command", "start"}, {"description", "Начать диалог с поддержкой"}},
            {{"command", "new"}, {"description", "Новое обращение"}},
            {{"command", "close"}, {"description", "Закрыть текущее обращение"}},
            {{"command", "help"}, {"description", "Помощь"}},
        });
        telegram_.set_my_commands(user_commands,
                                  nlohmann::json{{"type", "all_private_chats"}});

        const nlohmann::json operator_commands = nlohmann::json::array({
            {{"command", "tickets"}, {"description", "Открытые обращения"}},
            {{"command", "stats"}, {"description", "Статистика обращений"}},
            {{"command", "cancel"}, {"description", "Отменить активный ответ"}},
            {{"command", "close"}, {"description", "Закрыть обращение (ответом на карточку)"}},
        });
        telegram_.set_my_commands(
            operator_commands,
            nlohmann::json{{"type", "chat"}, {"chat_id", config_.support_chat_id}});
    } catch (const std::exception& error) {
        log_warn(std::string{"setMyCommands failed (non-fatal): "} + error.what());
    }
}

void SupportBot::write_heartbeat() const {
    try {
        std::ofstream heartbeat{heartbeat_path_, std::ios::trunc};
        heartbeat << std::chrono::duration_cast<std::chrono::seconds>(
                         std::chrono::system_clock::now().time_since_epoch())
                         .count();
    } catch (const std::exception&) {
        // The heartbeat is best-effort liveness signalling; never fatal.
    }
}

void SupportBot::handle_update(const nlohmann::json& update) {
    if (update.contains("callback_query")) {
        handle_callback_query(update.at("callback_query"));
    } else if (update.contains("message")) {
        handle_message(update.at("message"));
    }
}

void SupportBot::handle_callback_query(const nlohmann::json& callback) {
    const std::string callback_id = callback.value("id", std::string{});
    if (callback_id.empty()) {
        return;
    }
    if (!callback.contains("data") || !callback.contains("message")) {
        telegram_.answer_callback_query(callback_id);
        return;
    }

    const std::string data = callback.at("data").get<std::string>();
    constexpr std::string_view cat_prefix{"cat:"};
    constexpr std::string_view reply_prefix{"reply:"};
    constexpr std::string_view close_prefix{"close:"};

    if (data.starts_with(cat_prefix)) {
        handle_category_choice(callback);
        return;
    }

    if (data.starts_with(reply_prefix) || data.starts_with(close_prefix)) {
        const auto& callback_message = callback.at("message");
        if (!is_support_route(callback_message)) {
            telegram_.answer_callback_query(callback_id, "Эта кнопка недоступна здесь");
            return;
        }
        if (!is_authorized_operator(user_id_of(callback))) {
            telegram_.answer_callback_query(callback_id, "Недостаточно прав");
            return;
        }

        const auto prefix_size =
            data.starts_with(reply_prefix) ? reply_prefix.size() : close_prefix.size();
        std::int64_t ticket_id = 0;
        try {
            std::size_t parsed = 0;
            ticket_id = std::stoll(data.substr(prefix_size), &parsed);
            if (parsed != data.size() - prefix_size) {
                throw std::invalid_argument{"trailing characters"};
            }
        } catch (const std::exception&) {
            telegram_.answer_callback_query(callback_id, "Некорректный номер обращения");
            return;
        }

        const auto ticket = database_.find_ticket(ticket_id);
        if (!ticket.has_value()) {
            telegram_.answer_callback_query(callback_id, "Обращение не найдено");
            return;
        }
        if (ticket->status != "open") {
            telegram_.answer_callback_query(callback_id, "Обращение уже закрыто");
            return;
        }

        if (data.starts_with(reply_prefix)) {
            telegram_.answer_callback_query(callback_id, "Напишите ответ");
            begin_button_reply(callback, *ticket);
        } else {
            telegram_.answer_callback_query(callback_id, "Обращение закрыто");
            close_ticket_for_operator(callback_message, *ticket);
        }
        return;
    }

    telegram_.answer_callback_query(callback_id, "Неизвестное действие");
}

void SupportBot::handle_category_choice(const nlohmann::json& callback) {
    const std::string callback_id = callback.value("id", std::string{});
    const auto& message = callback.at("message");
    if (!message.contains("chat") ||
        message.at("chat").value("type", "") != "private") {
        telegram_.answer_callback_query(callback_id);
        return;
    }

    const auto user_id = user_id_of(callback);
    const std::string data = callback.at("data").get<std::string>();
    std::size_t index = kCategories.size();
    try {
        std::size_t parsed = 0;
        const auto value = std::stoul(data.substr(4), &parsed);
        if (parsed == data.size() - 4) {
            index = static_cast<std::size_t>(value);
        }
    } catch (const std::exception&) {
        // fall through to the out-of-range guard below
    }
    if (index >= kCategories.size()) {
        telegram_.answer_callback_query(callback_id);
        return;
    }

    if (database_.find_open_ticket_by_user(user_id).has_value()) {
        telegram_.answer_callback_query(callback_id, "Диалог уже открыт");
        return;
    }

    const std::string category{kCategories[index]};
    database_.save_pending_category(user_id, category);
    telegram_.answer_callback_query(callback_id, "Категория выбрана");
    static_cast<void>(telegram_.send_message(
        chat_id_of(message),
        "📋 Тема: <b>" + html_escape(category) +
            "</b>\n\nТеперь опишите вопрос одним сообщением — текстом или вложением. "
            "Я сразу передам его оператору."));
}

void SupportBot::handle_message(const nlohmann::json& message) {
    if (!message.contains("chat") || !message.contains("from")) {
        return;
    }
    if (message.at("from").value("is_bot", false)) {
        return;
    }

    if (is_support_route(message)) {
        handle_support_message(message);
    } else if (message.at("chat").value("type", "") == "private") {
        handle_user_message(message);
    }
}

void SupportBot::handle_user_message(const nlohmann::json& message) {
    const auto chat_id = chat_id_of(message);
    const auto user_id = user_id_of(message);
    const std::string command = command_from(message);
    const auto open_ticket = database_.find_open_ticket_by_user(user_id);
    const auto open_ticket_id =
        open_ticket.has_value() ? std::optional<std::int64_t>{open_ticket->id} : std::nullopt;

    if (command == "/start" || command == "/help" || command == "/new") {
        show_welcome(chat_id, open_ticket_id);
        return;
    }
    if (command == "/close") {
        if (!open_ticket.has_value()) {
            static_cast<void>(
                telegram_.send_message(chat_id, "У вас нет открытого обращения."));
            return;
        }
        database_.close_ticket(open_ticket->id);
        static_cast<void>(telegram_.send_message(
            chat_id,
            "✅ Обращение <b>#" + std::to_string(open_ticket->id) +
                "</b> закрыто. Если понадобится помощь — отправьте /new."));
        try {
            const auto notification = send_to_support(
                "✅ Пользователь закрыл обращение <b>#" +
                std::to_string(open_ticket->id) + "</b>.");
            const auto notification_id = notification.value("message_id", std::int64_t{0});
            if (notification_id != 0) {
                database_.link_support_message(notification_id, open_ticket->id);
            }
        } catch (const std::exception& error) {
            log_warn(std::string{"could not notify support about user close: "} +
                     error.what());
        }
        return;
    }
    if (!command.empty()) {
        static_cast<void>(telegram_.send_message(
            chat_id,
            "Неизвестная команда. Доступно: /new, /close, /help."));
        return;
    }

    if (is_flooding(user_id)) {
        static_cast<void>(telegram_.send_message(
            chat_id, "⏳ Слишком часто. Подождите немного и отправьте сообщение снова."));
        return;
    }

    if (open_ticket.has_value()) {
        append_user_message(message, *open_ticket);
        return;
    }

    const auto category = database_.take_pending_category(user_id);
    start_ticket_from_message(message,
                              category.value_or(std::string{kCategories.back()}));
}

void SupportBot::handle_support_message(const nlohmann::json& message) {
    const std::string command = command_from(message);
    const auto operator_user_id = user_id_of(message);

    if (command == "/start" || command == "/help") {
        static_cast<void>(send_to_support(
            "👨‍💻 <b>Режим оператора активен.</b>\n"
            "Новые обращения появляются здесь. Чтобы ответить — нажмите «Ответить» под "
            "карточкой или ответьте (reply) на неё.\n\n"
            "Команды: /tickets — список, /stats — статистика, /cancel — отменить ответ."));
        return;
    }
    if (command == "/tickets") {
        if (!is_authorized_operator(operator_user_id)) {
            static_cast<void>(send_to_support("Недостаточно прав."));
            return;
        }
        const auto tickets = database_.list_open_tickets(20);
        if (tickets.empty()) {
            static_cast<void>(send_to_support("Открытых обращений нет."));
            return;
        }

        std::string buffer = "<b>Открытые обращения</b>";
        for (const auto& ticket : tickets) {
            std::ostringstream line;
            line << "\n\n#" << ticket.id << " · "
                 << html_escape(truncate(ticket.category, kShortLimit)) << "\n"
                 << html_escape(truncate(ticket.full_name, kNameLimit));
            if (!ticket.username.empty()) {
                line << " (@" << html_escape(truncate(ticket.username, kShortLimit)) << ')';
            }
            if (!ticket.created_at.empty()) {
                line << "\n<i>" << html_escape(ticket.created_at) << " UTC</i>";
            }
            if (buffer.size() + line.str().size() > kMaxMessageChunk) {
                static_cast<void>(send_to_support(buffer));
                buffer = "<b>Открытые обращения (продолжение)</b>";
            }
            buffer += line.str();
        }
        static_cast<void>(send_to_support(buffer));
        return;
    }
    if (command == "/stats") {
        if (!is_authorized_operator(operator_user_id)) {
            static_cast<void>(send_to_support("Недостаточно прав."));
            return;
        }
        const auto counts = database_.ticket_counts();
        std::ostringstream stats;
        stats << "📊 <b>Статистика обращений</b>\n\n"
              << "🟢 Открытых: <b>" << counts.open << "</b>\n"
              << "⚪️ Закрытых: <b>" << counts.closed << "</b>\n"
              << "🗓 Создано сегодня: <b>" << counts.today << "</b>";
        static_cast<void>(send_to_support(stats.str()));
        return;
    }
    if (command == "/cancel") {
        const bool cleared = database_.clear_pending_operator_reply(operator_user_id);
        static_cast<void>(send_to_support(
            cleared ? "Активный ответ отменён." : "Сейчас нет активного ответа."));
        return;
    }

    // An explicit reply to a ticket card always wins over a pending button-reply.
    const auto reply_ticket = ticket_from_operator_reply(message);

    if (command == "/close") {
        if (!reply_ticket.has_value()) {
            static_cast<void>(send_to_support(
                "Команду /close нужно отправить ответом (reply) на сообщение обращения."));
            return;
        }
        if (!is_authorized_operator(operator_user_id)) {
            static_cast<void>(send_to_support("Недостаточно прав."));
            return;
        }
        close_ticket_for_operator(message, *reply_ticket);
        return;
    }

    if (reply_ticket.has_value()) {
        database_.clear_pending_operator_reply(operator_user_id);
        if (!is_authorized_operator(operator_user_id)) {
            static_cast<void>(send_to_support("Недостаточно прав."));
            return;
        }
        relay_operator_message(message, *reply_ticket);
        return;
    }

    if (const auto pending = database_.take_pending_operator_reply(operator_user_id);
        pending.has_value()) {
        if (!is_authorized_operator(operator_user_id)) {
            static_cast<void>(send_to_support("Недостаточно прав."));
            return;
        }
        const auto ticket = database_.find_ticket(*pending);
        if (!ticket.has_value() || ticket->status != "open") {
            static_cast<void>(send_to_support(
                "Обращение уже закрыто или удалено.", nullptr, message_id_of(message)));
            return;
        }
        relay_operator_message(message, *ticket);
    }
}

void SupportBot::show_welcome(
    std::int64_t chat_id,
    std::optional<std::int64_t> open_ticket_id) {
    if (open_ticket_id.has_value()) {
        static_cast<void>(telegram_.send_message(
            chat_id,
            "👋 <b>Техническая поддержка</b>\n\n"
            "🟢 У вас уже открыт диалог <b>#" + std::to_string(*open_ticket_id) +
                "</b>. Просто напишите сообщение — оператор увидит его прямо здесь.\n\n"
                "Закрыть обращение: /close"));
        return;
    }

    static_cast<void>(telegram_.send_message(
        chat_id,
        "👋 <b>Добро пожаловать в техническую поддержку!</b>\n\n"
        "Выберите тему обращения кнопкой ниже — или сразу опишите вопрос сообщением. "
        "Можно прикреплять фото, видео, документы и голосовые.\n\n"
        "Оператор ответит вам прямо в этом чате.",
        category_keyboard()));
}

void SupportBot::start_ticket_from_message(
    const nlohmann::json& message,
    const std::string& category) {
    const auto& user = message.at("from");
    const auto chat_id = chat_id_of(message);
    const std::string username = user.value("username", "");
    const std::string full_name = display_name(user);
    const auto user_id = user.value("id", std::int64_t{0});
    const auto ticket_id =
        database_.create_ticket(chat_id, user_id, username, full_name, category);

    try {
        std::ostringstream header;
        header << "🆕 <b>Обращение #" << ticket_id << "</b>\n"
               << "<b>Категория:</b> " << html_escape(truncate(category, kNameLimit)) << "\n"
               << "<b>Пользователь:</b> " << html_escape(truncate(full_name, kNameLimit));
        if (!username.empty()) {
            header << " (@" << html_escape(truncate(username, kShortLimit)) << ')';
        }
        header << "\n<b>User ID:</b> <code>" << user_id << "</code>";
        if (user.contains("language_code")) {
            header << "\n<b>Язык Telegram:</b> "
                   << html_escape(truncate(user.value("language_code", ""), kShortLimit));
        }
        header << "\n<b>Профиль:</b> <a href=\"tg://user?id=" << user_id
               << "\">открыть пользователя</a>";

        const auto header_message = send_to_support(header.str(), ticket_keyboard(ticket_id));
        const auto header_id = header_message.value("message_id", std::int64_t{0});
        if (header_id != 0) {
            database_.link_support_message(header_id, ticket_id);
        }

        const auto copied = copy_to_support(chat_id, message_id_of(message), header_id);
        const auto copied_id = copied.value("message_id", std::int64_t{0});
        if (copied_id != 0) {
            database_.link_support_message(copied_id, ticket_id);
        }
    } catch (const std::exception& error) {
        // Roll back the orphan so a redelivery starts cleanly instead of finding
        // an "open" ticket whose first message never reached the operator.
        database_.delete_ticket(ticket_id);
        log_error("failed to deliver new ticket #" + std::to_string(ticket_id) + ": " +
                  error.what());
        static_cast<void>(telegram_.send_message(
            chat_id,
            "⚠️ Не удалось передать сообщение оператору. Попробуйте отправить ещё раз "
            "через минуту."));
        return;
    }

    static_cast<void>(telegram_.send_message(
        chat_id,
        "✅ Обращение <b>#" + std::to_string(ticket_id) +
            "</b> создано. Оператор ответит прямо в этом чате."));
}

void SupportBot::append_user_message(
    const nlohmann::json& message,
    const Ticket& ticket) {
    try {
        std::ostringstream card;
        card << "💬 <b>Обращение #" << ticket.id << "</b>\n"
             << "<b>Пользователь:</b> " << html_escape(truncate(ticket.full_name, kNameLimit));
        if (!ticket.username.empty()) {
            card << " (@" << html_escape(truncate(ticket.username, kShortLimit)) << ')';
        }
        card << "\n<b>User ID:</b> <code>" << ticket.user_id << "</code>";

        const auto marker = send_to_support(card.str(), ticket_keyboard(ticket.id));
        const auto marker_id = marker.value("message_id", std::int64_t{0});
        if (marker_id != 0) {
            database_.link_support_message(marker_id, ticket.id);
        }

        const auto copied =
            copy_to_support(chat_id_of(message), message_id_of(message), marker_id);
        const auto copied_id = copied.value("message_id", std::int64_t{0});
        if (copied_id != 0) {
            database_.link_support_message(copied_id, ticket.id);
        }
    } catch (const std::exception& error) {
        log_error("failed to relay message for ticket #" + std::to_string(ticket.id) +
                  ": " + error.what());
        static_cast<void>(telegram_.send_message(
            chat_id_of(message),
            "⚠️ Не удалось доставить сообщение оператору. Попробуйте ещё раз."));
    }
}

void SupportBot::relay_operator_message(
    const nlohmann::json& message,
    const Ticket& ticket) {
    // Re-check status against the database: another operator may have closed the
    // ticket between the card being shown and this reply being sent.
    const auto current = database_.find_ticket(ticket.id);
    if (!current.has_value() || current->status != "open") {
        static_cast<void>(send_to_support(
            "Обращение <b>#" + std::to_string(ticket.id) + "</b> уже закрыто.",
            nullptr,
            message_id_of(message)));
        return;
    }

    const auto operator_user_id = user_id_of(message);
    try {
        static_cast<void>(telegram_.send_message(
            current->user_chat_id,
            "👨‍💻 <b>Ответ поддержки по обращению #" + std::to_string(ticket.id) + "</b>"));
        static_cast<void>(telegram_.copy_message(
            current->user_chat_id, config_.support_chat_id, message_id_of(message)));
    } catch (const std::exception& error) {
        // Delivery to the user failed (blocked the bot, network blip). Re-arm the
        // pending reply so the operator can retry, and tell them what happened.
        // The notification itself must not propagate: it runs after a persistent
        // side effect (the re-arm), so a transient failure here must not cause the
        // whole update to be redelivered.
        database_.save_pending_operator_reply(operator_user_id, ticket.id);
        log_warn("failed to deliver operator reply for ticket #" +
                 std::to_string(ticket.id) + ": " + error.what());
        try {
            static_cast<void>(send_to_support(
                "⚠️ Не удалось доставить ответ пользователю по обращению <b>#" +
                    std::to_string(ticket.id) +
                    "</b> (возможно, он остановил бота). Ответ сохранён — попробуйте "
                    "отправить ещё раз.",
                nullptr,
                message_id_of(message)));
        } catch (const std::exception& notify_error) {
            log_warn(std::string{"could not notify operator about failed delivery: "} +
                     notify_error.what());
        }
        return;
    }

    // The reply already reached the user. A failed confirmation must never trigger
    // a redelivery of this update, which would double-send to the user.
    try {
        static_cast<void>(send_to_support(
            "✅ Ответ отправлен пользователю по обращению <b>#" + std::to_string(ticket.id) +
                "</b>.",
            ticket_keyboard(ticket.id),
            message_id_of(message)));
    } catch (const std::exception& error) {
        log_warn("could not confirm reply for ticket #" + std::to_string(ticket.id) +
                 ": " + error.what());
    }
}

void SupportBot::close_ticket_for_operator(
    const nlohmann::json& message,
    const Ticket& ticket) {
    if (!database_.close_ticket(ticket.id)) {
        static_cast<void>(send_to_support(
            "Обращение <b>#" + std::to_string(ticket.id) + "</b> уже закрыто.",
            nullptr,
            message_id_of(message)));
        return;
    }

    try {
        static_cast<void>(telegram_.send_message(
            ticket.user_chat_id,
            "✅ Поддержка закрыла обращение <b>#" + std::to_string(ticket.id) +
                "</b>.\nЕсли вопрос остался, создайте новое: /new"));
    } catch (const std::exception& error) {
        log_warn(std::string{"could not notify user about close: "} + error.what());
    }
    static_cast<void>(send_to_support(
        "✅ Обращение <b>#" + std::to_string(ticket.id) + "</b> закрыто.",
        nullptr,
        message_id_of(message)));
}

void SupportBot::begin_button_reply(
    const nlohmann::json& callback,
    const Ticket& ticket) {
    const auto operator_user_id = user_id_of(callback);
    database_.save_pending_operator_reply(operator_user_id, ticket.id);

    const nlohmann::json force_reply{
        {"force_reply", true},
        {"selective", true},
        {"input_field_placeholder",
         "Ответ по обращению #" + std::to_string(ticket.id)},
    };
    const auto prompt = send_to_support(
        "✍️ <a href=\"tg://user?id=" + std::to_string(operator_user_id) + "\">" +
            html_escape(display_name(callback.at("from"))) +
            "</a>, отправьте следующим сообщением ответ по обращению <b>#" +
            std::to_string(ticket.id) +
            "</b>.\nМожно отправить текст, фото, видео, голосовое или документ.",
        force_reply,
        callback.at("message").value("message_id", std::int64_t{0}));

    // Link the prompt too, so a swipe-reply to it also resolves to this ticket.
    const auto prompt_id = prompt.value("message_id", std::int64_t{0});
    if (prompt_id != 0) {
        database_.link_support_message(prompt_id, ticket.id);
    }
}

std::optional<Ticket> SupportBot::ticket_from_operator_reply(
    const nlohmann::json& message) const {
    if (!message.contains("reply_to_message")) {
        return std::nullopt;
    }
    const auto replied_id =
        message.at("reply_to_message").value("message_id", std::int64_t{0});
    if (replied_id == 0) {
        return std::nullopt;
    }
    return database_.find_ticket_by_support_message(replied_id);
}

bool SupportBot::is_support_route(const nlohmann::json& message) const {
    return message_matches_route(message, config_.support_chat_id, config_.support_topic_id);
}

bool SupportBot::is_authorized_operator(std::int64_t user_id) const {
    if (config_.operator_ids.empty()) {
        return true;  // no allow-list configured → trust the support chat membership
    }
    return std::find(config_.operator_ids.begin(), config_.operator_ids.end(), user_id) !=
           config_.operator_ids.end();
}

bool SupportBot::is_flooding(std::int64_t user_id) {
    if (config_.user_min_interval_seconds <= 0) {
        return false;
    }
    const auto now = std::chrono::steady_clock::now();
    if (const auto it = last_user_message_.find(user_id);
        it != last_user_message_.end()) {
        const auto elapsed =
            std::chrono::duration_cast<std::chrono::seconds>(now - it->second).count();
        if (elapsed < config_.user_min_interval_seconds) {
            return true;
        }
    }
    last_user_message_[user_id] = now;
    return false;
}

nlohmann::json SupportBot::send_to_support(
    const std::string& text,
    const nlohmann::json& reply_markup,
    std::int64_t reply_to_message_id) const {
    return telegram_.send_message(
        config_.support_chat_id,
        text,
        reply_markup,
        reply_to_message_id,
        config_.support_topic_id);
}

nlohmann::json SupportBot::copy_to_support(
    std::int64_t source_chat_id,
    std::int64_t message_id,
    std::int64_t reply_to_message_id) const {
    return telegram_.copy_message(
        config_.support_chat_id,
        source_chat_id,
        message_id,
        reply_to_message_id,
        config_.support_topic_id);
}

nlohmann::json SupportBot::ticket_keyboard(std::int64_t ticket_id) {
    return {
        {"inline_keyboard",
         {{{{"text", "✍️ Ответить"},
            {"callback_data", "reply:" + std::to_string(ticket_id)}},
           {{"text", "✅ Закрыть"},
            {"callback_data", "close:" + std::to_string(ticket_id)}}}}},
    };
}

nlohmann::json SupportBot::category_keyboard() {
    nlohmann::json rows = nlohmann::json::array();
    for (std::size_t i = 0; i < kCategories.size(); ++i) {
        rows.push_back(nlohmann::json::array({
            nlohmann::json{{"text", std::string{kCategories[i]}},
                           {"callback_data", "cat:" + std::to_string(i)}},
        }));
    }
    return {{"inline_keyboard", rows}};
}

}  // namespace support_bot
