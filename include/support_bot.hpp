#pragma once

#include "config.hpp"
#include "database.hpp"
#include "telegram_client.hpp"

#include <atomic>
#include <cstdint>
#include <optional>
#include <string>

#include <nlohmann/json.hpp>

namespace support_bot {

class SupportBot {
public:
    explicit SupportBot(Config config);

    void run(const std::atomic_bool& stop_requested);

private:
    Config config_;
    Database database_;
    TelegramClient telegram_;
    std::int64_t update_offset_{0};

    void handle_update(const nlohmann::json& update);
    void handle_callback_query(const nlohmann::json& callback);
    void handle_message(const nlohmann::json& message);
    void handle_user_message(const nlohmann::json& message);
    void handle_support_message(const nlohmann::json& message);

    void show_main_menu(std::int64_t chat_id);
    void show_categories(std::int64_t chat_id);
    void start_ticket_from_message(
        const nlohmann::json& message,
        const std::string& category);
    void append_user_message(const nlohmann::json& message, const Ticket& ticket);
    void relay_operator_message(const nlohmann::json& message, const Ticket& ticket);
    void close_ticket_for_operator(const nlohmann::json& message, const Ticket& ticket);
    void begin_button_reply(const nlohmann::json& callback, const Ticket& ticket);

    [[nodiscard]] std::optional<Ticket> ticket_from_operator_reply(
        const nlohmann::json& message) const;
    [[nodiscard]] bool is_support_route(const nlohmann::json& message) const;
    [[nodiscard]] nlohmann::json send_to_support(
        const std::string& text,
        const nlohmann::json& reply_markup = nullptr,
        std::int64_t reply_to_message_id = 0) const;
    [[nodiscard]] nlohmann::json copy_to_support(
        std::int64_t source_chat_id,
        std::int64_t message_id,
        std::int64_t reply_to_message_id = 0) const;
    [[nodiscard]] static nlohmann::json ticket_keyboard(std::int64_t ticket_id);

    [[nodiscard]] static std::string command_from(const nlohmann::json& message);
    [[nodiscard]] static std::string display_name(const nlohmann::json& user);
    [[nodiscard]] static std::string html_escape(const std::string& value);
};

}  // namespace support_bot
