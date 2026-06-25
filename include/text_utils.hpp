#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include <nlohmann/json.hpp>

namespace support_bot {

// Escapes &, <, >, and " for Telegram's HTML parse mode.
[[nodiscard]] std::string html_escape(const std::string& value);

// Extracts a normalized bot command (e.g. "/close") from a message, stripping
// arguments and an optional @bot_username mention. Returns "" when the message
// has no text or does not start with a command.
[[nodiscard]] std::string command_from(const nlohmann::json& message);

// Builds a human-readable name from a Telegram user object, falling back to a
// placeholder when no name is present.
[[nodiscard]] std::string display_name(const nlohmann::json& user);

// Truncates to at most `max_length` bytes on a UTF-8 codepoint boundary,
// appending an ellipsis when content was dropped.
[[nodiscard]] std::string truncate(const std::string& value, std::size_t max_length);

// True when a message belongs to the configured support route. A topic id of 0
// matches the whole chat; a non-zero topic id matches only that forum thread.
[[nodiscard]] bool message_matches_route(
    const nlohmann::json& message,
    std::int64_t support_chat_id,
    std::int64_t support_topic_id);

}  // namespace support_bot
