#pragma once

#include <cstdint>
#include <string>

namespace support_bot {

struct Config {
    std::string bot_token;
    std::int64_t support_chat_id{};
    std::int64_t support_topic_id{};
    std::string telegram_proxy;
    std::string database_path{"data/support_bot.sqlite3"};
    int poll_timeout_seconds{25};

    [[nodiscard]] static Config from_environment();
};

}  // namespace support_bot
