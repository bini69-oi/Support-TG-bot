#include "support_bot.hpp"

#include <chrono>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <unordered_map>

namespace support_bot {
namespace {

const std::unordered_map<std::string, std::string> kCategories{
    {"connection", "Проблема с подключением"},
    {"speed", "Низкая скорость"},
    {"payment", "Оплата и подписка"},
    {"setup", "Настройка устройства"},
    {"other", "Другой вопрос"},
};

[[nodiscard]] std::int64_t message_id_of(const nlohmann::json& message) {
    return message.at("message_id").get<std::int64_t>();
}

[[nodiscard]] std::int64_t chat_id_of(const nlohmann::json& message) {
    return message.at("chat").at("id").get<std::int64_t>();
}

}  // namespace

SupportBot::SupportBot(Config config)
    : config_{std::move(config)},
      database_{config_.database_path},
      telegram_{config_.bot_token, config_.telegram_proxy} {
    database_.initialize();
}

void SupportBot::run(const std::atomic_bool& stop_requested) {
    std::cout << "Support bot started" << std::endl;

    while (!stop_requested.load()) {
        try {
            const auto updates =
                telegram_.get_updates(update_offset_, config_.poll_timeout_seconds);
            for (const auto& update : updates) {
                update_offset_ = update.at("update_id").get<std::int64_t>() + 1;
                try {
                    handle_update(update);
                } catch (const std::exception& error) {
                    std::cerr << "Cannot process update: " << error.what() << '\n';
                }
            }
        } catch (const std::exception& error) {
            std::cerr << "Polling error: " << error.what() << '\n';
            if (!stop_requested.load()) {
                std::this_thread::sleep_for(std::chrono::seconds{3});
            }
        }
    }

    std::cout << "Support bot stopped" << std::endl;
}

void SupportBot::handle_update(const nlohmann::json& update) {
    if (update.contains("callback_query")) {
        handle_callback_query(update.at("callback_query"));
    } else if (update.contains("message")) {
        handle_message(update.at("message"));
    }
}

void SupportBot::handle_callback_query(const nlohmann::json& callback) {
    const std::string callback_id = callback.at("id").get<std::string>();
    if (!callback.contains("data") || !callback.contains("message")) {
        telegram_.answer_callback_query(callback_id);
        return;
    }

    const std::string data = callback.at("data").get<std::string>();
    constexpr std::string_view reply_prefix{"reply:"};
    constexpr std::string_view close_prefix{"close:"};
    if (data.starts_with(reply_prefix) || data.starts_with(close_prefix)) {
        const auto& callback_message = callback.at("message");
        if (!is_support_route(callback_message)) {
            telegram_.answer_callback_query(callback_id, "Эта кнопка недоступна здесь");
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

    constexpr std::string_view prefix{"category:"};
    if (!data.starts_with(prefix)) {
        telegram_.answer_callback_query(callback_id, "Неизвестное действие");
        return;
    }
    const std::string key = data.substr(prefix.size());
    const auto category = kCategories.find(key);
    if (category == kCategories.end()) {
        telegram_.answer_callback_query(callback_id, "Неизвестная категория");
        return;
    }

    const auto& user = callback.at("from");
    const auto user_id = user.at("id").get<std::int64_t>();
    if (database_.find_open_ticket_by_user(user_id).has_value()) {
        telegram_.answer_callback_query(callback_id, "У вас уже есть открытое обращение");
        return;
    }

    database_.save_pending_category(user_id, category->second);
    telegram_.answer_callback_query(callback_id);
    static_cast<void>(telegram_.send_message(
        callback.at("message").at("chat").at("id").get<std::int64_t>(),
        "Опишите проблему одним сообщением. Можно приложить фото, видео или документ."));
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
    const auto user_id = message.at("from").at("id").get<std::int64_t>();
    const std::string command = command_from(message);

    if (command == "/start" || command == "/help") {
        show_main_menu(chat_id);
        return;
    }
    if (command == "/new") {
        if (database_.find_open_ticket_by_user(user_id).has_value()) {
            static_cast<void>(telegram_.send_message(
                chat_id,
                "У вас уже есть открытое обращение. Отправьте сообщение — "
                "оно будет добавлено к нему."));
        } else {
            show_categories(chat_id);
        }
        return;
    }
    if (command == "/close") {
        const auto ticket = database_.find_open_ticket_by_user(user_id);
        if (!ticket.has_value()) {
            static_cast<void>(
                telegram_.send_message(chat_id, "У вас нет открытого обращения."));
            return;
        }
        database_.close_ticket(ticket->id);
        const auto notification = send_to_support(
            "✅ Пользователь закрыл обращение <b>#" +
                std::to_string(ticket->id) + "</b>.");
        database_.link_support_message(
            notification.at("message_id").get<std::int64_t>(), ticket->id);
        static_cast<void>(telegram_.send_message(
            chat_id, "Обращение закрыто. Если понадобится помощь — создайте новое."));
        return;
    }

    if (const auto ticket = database_.find_open_ticket_by_user(user_id);
        ticket.has_value()) {
        append_user_message(message, *ticket);
        return;
    }

    if (const auto category = database_.take_pending_category(user_id);
        category.has_value()) {
        start_ticket_from_message(message, *category);
        return;
    }

    show_main_menu(chat_id);
}

void SupportBot::handle_support_message(const nlohmann::json& message) {
    const std::string command = command_from(message);
    if (command == "/start" || command == "/help") {
        static_cast<void>(send_to_support(
            "👨‍💻 <b>Режим оператора активен.</b>\n"
            "Новые обращения будут появляться здесь. Для ответа нажмите "
            "кнопку «Ответить» под карточкой пользователя."));
        return;
    }
    if (command == "/tickets") {
        const auto tickets = database_.list_open_tickets(20);
        if (tickets.empty()) {
            static_cast<void>(send_to_support("Открытых обращений нет."));
            return;
        }

        std::ostringstream text;
        text << "<b>Открытые обращения</b>\n";
        for (const auto& ticket : tickets) {
            text << "\n#" << ticket.id << " · " << html_escape(ticket.category)
                 << "\n" << html_escape(ticket.full_name);
            if (!ticket.username.empty()) {
                text << " (@" << html_escape(ticket.username) << ')';
            }
        }
        static_cast<void>(send_to_support(text.str()));
        return;
    }

    const auto operator_user_id =
        message.at("from").at("id").get<std::int64_t>();
    if (command.empty()) {
        if (const auto pending_ticket_id =
                database_.take_pending_operator_reply(operator_user_id);
            pending_ticket_id.has_value()) {
            const auto ticket = database_.find_ticket(*pending_ticket_id);
            if (!ticket.has_value() || ticket->status != "open") {
                static_cast<void>(send_to_support(
                    "Обращение уже закрыто или удалено.",
                    nullptr,
                    message_id_of(message)));
                return;
            }
            relay_operator_message(message, *ticket);
            return;
        }
    }

    const auto ticket = ticket_from_operator_reply(message);
    if (!ticket.has_value()) {
        if (command == "/close") {
            static_cast<void>(send_to_support(
                "Команду /close нужно отправить ответом на сообщение обращения."));
        }
        return;
    }

    if (command == "/close") {
        close_ticket_for_operator(message, *ticket);
    } else if (command.empty()) {
        relay_operator_message(message, *ticket);
    }
}

void SupportBot::show_main_menu(std::int64_t chat_id) {
    const nlohmann::json keyboard{
        {"inline_keyboard",
         {{{{"text", "🆕 Создать обращение"}, {"callback_data", "category:other"}}},
          {{{"text", "🔌 Не подключается"}, {"callback_data", "category:connection"}},
           {{"text", "🐢 Низкая скорость"}, {"callback_data", "category:speed"}}},
          {{{"text", "💳 Оплата"}, {"callback_data", "category:payment"}},
           {{"text", "⚙️ Настройка"}, {"callback_data", "category:setup"}}}}},
    };
    static_cast<void>(telegram_.send_message(
        chat_id,
        "<b>Техническая поддержка</b>\n\n"
        "Выберите тему обращения. Оператор ответит прямо в этом чате.\n\n"
        "Команды:\n/new — новое обращение\n/close — закрыть обращение",
        keyboard));
}

void SupportBot::show_categories(std::int64_t chat_id) {
    const nlohmann::json keyboard{
        {"inline_keyboard",
         {{{{"text", "🔌 Подключение"}, {"callback_data", "category:connection"}}},
          {{{"text", "🐢 Скорость"}, {"callback_data", "category:speed"}}},
          {{{"text", "💳 Оплата"}, {"callback_data", "category:payment"}}},
          {{{"text", "⚙️ Настройка"}, {"callback_data", "category:setup"}}},
          {{{"text", "💬 Другое"}, {"callback_data", "category:other"}}}}},
    };
    static_cast<void>(telegram_.send_message(chat_id, "Выберите категорию:", keyboard));
}

void SupportBot::start_ticket_from_message(
    const nlohmann::json& message,
    const std::string& category) {
    const auto& user = message.at("from");
    const auto chat_id = chat_id_of(message);
    const std::string username = user.value("username", "");
    const std::string full_name = display_name(user);
    const auto ticket_id = database_.create_ticket(
        chat_id,
        user.at("id").get<std::int64_t>(),
        username,
        full_name,
        category);

    std::ostringstream header;
    header << "🆕 <b>Обращение #" << ticket_id << "</b>\n"
           << "<b>Категория:</b> " << html_escape(category) << "\n"
           << "<b>Пользователь:</b> " << html_escape(full_name);
    if (!username.empty()) {
        header << " (@" << html_escape(username) << ')';
    }
    header << "\n<b>User ID:</b> <code>"
           << user.at("id").get<std::int64_t>() << "</code>";
    if (user.contains("language_code")) {
        header << "\n<b>Язык Telegram:</b> "
               << html_escape(user.at("language_code").get<std::string>());
    }
    header << "\n<b>Профиль:</b> <a href=\"tg://user?id="
           << user.at("id").get<std::int64_t>() << "\">открыть пользователя</a>";

    const auto header_message =
        send_to_support(header.str(), ticket_keyboard(ticket_id));
    const auto header_id =
        header_message.at("message_id").get<std::int64_t>();
    database_.link_support_message(header_id, ticket_id);

    const auto copied = copy_to_support(chat_id, message_id_of(message), header_id);
    database_.link_support_message(
        copied.at("message_id").get<std::int64_t>(), ticket_id);

    static_cast<void>(telegram_.send_message(
        chat_id,
        "✅ Обращение <b>#" + std::to_string(ticket_id) +
            "</b> создано. Оператор ответит здесь."));
}

void SupportBot::append_user_message(
    const nlohmann::json& message,
    const Ticket& ticket) {
    std::ostringstream card;
    card << "💬 <b>Обращение #" << ticket.id << "</b>\n"
         << "<b>Пользователь:</b> " << html_escape(ticket.full_name);
    if (!ticket.username.empty()) {
        card << " (@" << html_escape(ticket.username) << ')';
    }
    card << "\n<b>User ID:</b> <code>" << ticket.user_id << "</code>";

    const auto marker = send_to_support(
        card.str(),
        ticket_keyboard(ticket.id));
    const auto marker_id = marker.at("message_id").get<std::int64_t>();
    database_.link_support_message(marker_id, ticket.id);

    const auto copied =
        copy_to_support(chat_id_of(message), message_id_of(message), marker_id);
    database_.link_support_message(
        copied.at("message_id").get<std::int64_t>(), ticket.id);
}

void SupportBot::relay_operator_message(
    const nlohmann::json& message,
    const Ticket& ticket) {
    if (ticket.status != "open") {
        static_cast<void>(send_to_support(
            "Обращение <b>#" + std::to_string(ticket.id) + "</b> уже закрыто."));
        return;
    }

    static_cast<void>(telegram_.send_message(
        ticket.user_chat_id,
        "👨‍💻 <b>Ответ поддержки по обращению #" +
            std::to_string(ticket.id) + "</b>"));
    static_cast<void>(telegram_.copy_message(
        ticket.user_chat_id,
        config_.support_chat_id,
        message_id_of(message)));
    static_cast<void>(send_to_support(
        "✅ Ответ отправлен пользователю по обращению <b>#" +
            std::to_string(ticket.id) + "</b>.",
        ticket_keyboard(ticket.id),
        message_id_of(message)));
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

    static_cast<void>(telegram_.send_message(
        ticket.user_chat_id,
        "✅ Поддержка закрыла обращение <b>#" + std::to_string(ticket.id) +
            "</b>.\nЕсли вопрос остался, создайте новое: /new"));
    static_cast<void>(send_to_support(
        "✅ Обращение <b>#" + std::to_string(ticket.id) + "</b> закрыто.",
        nullptr,
        message_id_of(message)));
}

void SupportBot::begin_button_reply(
    const nlohmann::json& callback,
    const Ticket& ticket) {
    const auto operator_user_id =
        callback.at("from").at("id").get<std::int64_t>();
    database_.save_pending_operator_reply(operator_user_id, ticket.id);

    const nlohmann::json force_reply{
        {"force_reply", true},
        {"selective", true},
        {"input_field_placeholder",
         "Ответ пользователю по обращению #" + std::to_string(ticket.id)},
    };
    static_cast<void>(send_to_support(
        "✍️ <a href=\"tg://user?id=" + std::to_string(operator_user_id) + "\">" +
            html_escape(display_name(callback.at("from"))) +
            "</a>, отправьте следующим сообщением ответ по обращению <b>#" +
            std::to_string(ticket.id) + "</b>.\n"
            "Можно отправить текст, фото, видео, голосовое или документ.",
        force_reply,
        callback.at("message").at("message_id").get<std::int64_t>()));
}

std::optional<Ticket> SupportBot::ticket_from_operator_reply(
    const nlohmann::json& message) const {
    if (!message.contains("reply_to_message")) {
        return std::nullopt;
    }
    const auto replied_id =
        message.at("reply_to_message").at("message_id").get<std::int64_t>();
    return database_.find_ticket_by_support_message(replied_id);
}

bool SupportBot::is_support_route(const nlohmann::json& message) const {
    if (chat_id_of(message) != config_.support_chat_id) {
        return false;
    }
    if (config_.support_topic_id == 0) {
        return true;
    }
    return message.value("message_thread_id", std::int64_t{0}) ==
           config_.support_topic_id;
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

std::string SupportBot::command_from(const nlohmann::json& message) {
    if (!message.contains("text")) {
        return {};
    }
    std::string text = message.at("text").get<std::string>();
    if (text.empty() || text.front() != '/') {
        return {};
    }

    const auto end = text.find_first_of(" \n\t");
    text.resize(end == std::string::npos ? text.size() : end);
    if (const auto mention = text.find('@'); mention != std::string::npos) {
        text.resize(mention);
    }
    return text;
}

std::string SupportBot::display_name(const nlohmann::json& user) {
    std::string name = user.value("first_name", "");
    const std::string last_name = user.value("last_name", "");
    if (!last_name.empty()) {
        if (!name.empty()) {
            name += ' ';
        }
        name += last_name;
    }
    return name.empty() ? "Без имени" : name;
}

std::string SupportBot::html_escape(const std::string& value) {
    std::string escaped;
    escaped.reserve(value.size());
    for (const char character : value) {
        switch (character) {
            case '&':
                escaped += "&amp;";
                break;
            case '<':
                escaped += "&lt;";
                break;
            case '>':
                escaped += "&gt;";
                break;
            case '"':
                escaped += "&quot;";
                break;
            default:
                escaped += character;
        }
    }
    return escaped;
}

}  // namespace support_bot
