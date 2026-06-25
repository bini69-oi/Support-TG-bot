#include "text_utils.hpp"

namespace support_bot {

std::string html_escape(const std::string& value) {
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

std::string command_from(const nlohmann::json& message) {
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

std::string display_name(const nlohmann::json& user) {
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

std::string truncate(const std::string& value, std::size_t max_length) {
    if (value.size() <= max_length) {
        return value;
    }
    std::size_t cut = max_length;
    // Step back off any UTF-8 continuation bytes so we never split a codepoint.
    while (cut > 0 && (static_cast<unsigned char>(value[cut]) & 0xC0) == 0x80) {
        --cut;
    }
    return value.substr(0, cut) + "…";
}

bool message_matches_route(
    const nlohmann::json& message,
    std::int64_t support_chat_id,
    std::int64_t support_topic_id) {
    if (!message.contains("chat") || !message.at("chat").is_object()) {
        return false;
    }
    if (message.at("chat").value("id", std::int64_t{0}) != support_chat_id) {
        return false;
    }
    if (support_topic_id == 0) {
        return true;
    }
    return message.value("message_thread_id", std::int64_t{0}) == support_topic_id;
}

}  // namespace support_bot
