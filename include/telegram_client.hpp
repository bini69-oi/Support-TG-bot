#pragma once

#include <cstdint>
#include <string>

#include <nlohmann/json.hpp>

namespace support_bot {

class TelegramClient {
public:
    explicit TelegramClient(std::string bot_token, std::string proxy_url = {});

    [[nodiscard]] nlohmann::json get_updates(
        std::int64_t offset,
        int timeout_seconds) const;

    [[nodiscard]] nlohmann::json send_message(
        std::int64_t chat_id,
        const std::string& text,
        const nlohmann::json& reply_markup = nullptr,
        std::int64_t reply_to_message_id = 0,
        std::int64_t message_thread_id = 0) const;

    [[nodiscard]] nlohmann::json copy_message(
        std::int64_t target_chat_id,
        std::int64_t source_chat_id,
        std::int64_t message_id,
        std::int64_t reply_to_message_id = 0,
        std::int64_t message_thread_id = 0) const;

    void answer_callback_query(
        const std::string& callback_query_id,
        const std::string& text = {}) const;

private:
    std::string api_url_;
    std::string proxy_url_;

    [[nodiscard]] nlohmann::json call(
        const std::string& method,
        const nlohmann::json& payload) const;
};

}  // namespace support_bot
