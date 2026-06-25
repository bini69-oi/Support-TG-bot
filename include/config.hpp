#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace support_bot {

struct Config {
    std::string bot_token;
    std::int64_t support_chat_id{};
    std::int64_t support_topic_id{};
    std::string telegram_proxy;
    std::string database_path{"data/support_bot.sqlite3"};
    int poll_timeout_seconds{25};
    // Empty means any member of the support chat may act as an operator.
    std::vector<std::int64_t> operator_ids;
    // Minimum seconds between two user messages; 0 disables flood protection.
    int user_min_interval_seconds{0};

    [[nodiscard]] static Config from_environment();
};

// Parsing/validation helpers, exposed for unit testing.
[[nodiscard]] std::int64_t parse_int64(const std::string& value, const char* name);
[[nodiscard]] int parse_timeout(const std::string& value);
void validate_proxy_url(const std::string& proxy);

}  // namespace support_bot
