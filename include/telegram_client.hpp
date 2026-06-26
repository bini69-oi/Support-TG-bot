#pragma once

#include <cstdint>
#include <stdexcept>
#include <string>
#include <utility>

#include <nlohmann/json.hpp>

namespace support_bot {

// Raised when a Telegram Bot API call fails. `status` holds the HTTP status
// code (0 for transport-level failures). `retry_after` mirrors the value
// Telegram sends on HTTP 429. `retryable` marks transient failures (429, 5xx,
// or network errors) that the caller may safely retry without side effects.
class TelegramApiError : public std::runtime_error {
public:
    TelegramApiError(std::string message, long http_status, int retry_after_seconds,
                     bool is_retryable)
        : std::runtime_error{std::move(message)},
          status{http_status},
          retry_after{retry_after_seconds},
          retryable{is_retryable} {}

    long status;
    int retry_after;
    bool retryable;
};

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

    void set_my_commands(
        const nlohmann::json& commands,
        const nlohmann::json& scope = nullptr) const;

private:
    // Contains the bot token in the URL path — must never be logged or exposed.
    std::string api_url_;
    std::string proxy_url_;

    [[nodiscard]] nlohmann::json call(
        const std::string& method,
        const nlohmann::json& payload) const;
};

}  // namespace support_bot
