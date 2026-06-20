#include "config.hpp"

#include <cstdlib>
#include <limits>
#include <stdexcept>
#include <string_view>

namespace support_bot {
namespace {

[[nodiscard]] std::string required_env(const char* name) {
    const char* value = std::getenv(name);
    if (value == nullptr || std::string_view{value}.empty()) {
        throw std::runtime_error(std::string{"Environment variable is required: "} + name);
    }
    return value;
}

[[nodiscard]] std::string optional_env(const char* name, std::string fallback) {
    const char* value = std::getenv(name);
    return value == nullptr || std::string_view{value}.empty() ? std::move(fallback) : value;
}

[[nodiscard]] std::string telegram_proxy_from_environment() {
    const std::string proxy = optional_env("TELEGRAM_PROXY", "");
    return proxy.empty() ? optional_env("TG_PROXY", "") : proxy;
}

void validate_proxy_url(const std::string& proxy) {
    if (proxy.empty()) {
        return;
    }

    constexpr std::string_view supported_schemes[]{
        "http://", "https://", "socks4://",
        "socks4a://", "socks5://", "socks5h://",
    };
    for (const auto scheme : supported_schemes) {
        if (proxy.starts_with(scheme)) {
            return;
        }
    }
    throw std::runtime_error(
        "TELEGRAM_PROXY must use http, https, socks4, socks4a, socks5 "
        "or socks5h scheme");
}

[[nodiscard]] std::int64_t parse_int64(const std::string& value, const char* name) {
    std::size_t parsed = 0;
    const auto result = std::stoll(value, &parsed);
    if (parsed != value.size()) {
        throw std::runtime_error(std::string{"Invalid integer in "} + name);
    }
    return result;
}

[[nodiscard]] int parse_timeout(const std::string& value) {
    const auto parsed = parse_int64(value, "POLL_TIMEOUT_SECONDS");
    if (parsed < 1 || parsed > 50) {
        throw std::runtime_error("POLL_TIMEOUT_SECONDS must be between 1 and 50");
    }
    return static_cast<int>(parsed);
}

}  // namespace

Config Config::from_environment() {
    Config config;
    config.bot_token = required_env("BOT_TOKEN");
    config.support_chat_id = parse_int64(required_env("SUPPORT_CHAT_ID"), "SUPPORT_CHAT_ID");
    config.support_topic_id =
        parse_int64(optional_env("SUPPORT_TOPIC_ID", "0"), "SUPPORT_TOPIC_ID");
    if (config.support_topic_id < 0) {
        throw std::runtime_error("SUPPORT_TOPIC_ID cannot be negative");
    }
    config.telegram_proxy = telegram_proxy_from_environment();
    validate_proxy_url(config.telegram_proxy);
    config.database_path = optional_env("DATABASE_PATH", config.database_path);
    config.poll_timeout_seconds =
        parse_timeout(optional_env("POLL_TIMEOUT_SECONDS", "25"));
    return config;
}

}  // namespace support_bot
