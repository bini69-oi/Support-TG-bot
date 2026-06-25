#include "telegram_client.hpp"

#include <algorithm>
#include <chrono>
#include <memory>
#include <stdexcept>
#include <thread>
#include <utility>

#include <curl/curl.h>

namespace support_bot {
namespace {

// Bounded in-call retry for transient Telegram failures (429/5xx/network).
constexpr int kMaxAttempts = 4;
constexpr int kMaxBackoffSeconds = 30;

struct CurlDeleter {
    void operator()(CURL* curl) const {
        curl_easy_cleanup(curl);
    }
};

std::size_t write_response(
    char* data,
    std::size_t size,
    std::size_t count,
    void* destination) {
    const auto bytes = size * count;
    static_cast<std::string*>(destination)->append(data, bytes);
    return bytes;
}

[[nodiscard]] bool is_retryable_status(long status) {
    return status == 429 || status >= 500;
}

[[nodiscard]] int backoff_seconds(int attempt) {
    const int seconds = 1 << (attempt - 1);
    return std::min(seconds, kMaxBackoffSeconds);
}

void sleep_seconds(int seconds) {
    if (seconds > 0) {
        std::this_thread::sleep_for(std::chrono::seconds{seconds});
    }
}

}  // namespace

TelegramClient::TelegramClient(std::string bot_token, std::string proxy_url)
    : api_url_{"https://api.telegram.org/bot" + std::move(bot_token) + "/"},
      proxy_url_{std::move(proxy_url)} {}

nlohmann::json TelegramClient::call(
    const std::string& method,
    const nlohmann::json& payload) const {
    const std::string body = payload.dump();
    const std::string url = api_url_ + method;

    for (int attempt = 1;; ++attempt) {
        std::unique_ptr<CURL, CurlDeleter> curl{curl_easy_init()};
        if (!curl) {
            throw std::runtime_error("Cannot initialize libcurl");
        }

        std::string response;
        curl_slist* raw_headers = nullptr;
        raw_headers = curl_slist_append(raw_headers, "Content-Type: application/json");
        std::unique_ptr<curl_slist, decltype(&curl_slist_free_all)> headers{
            raw_headers, &curl_slist_free_all};

        curl_easy_setopt(curl.get(), CURLOPT_URL, url.c_str());
        curl_easy_setopt(curl.get(), CURLOPT_HTTPHEADER, headers.get());
        curl_easy_setopt(curl.get(), CURLOPT_POSTFIELDS, body.c_str());
        curl_easy_setopt(curl.get(), CURLOPT_POSTFIELDSIZE, static_cast<long>(body.size()));
        curl_easy_setopt(curl.get(), CURLOPT_WRITEFUNCTION, write_response);
        curl_easy_setopt(curl.get(), CURLOPT_WRITEDATA, &response);
        curl_easy_setopt(curl.get(), CURLOPT_USERAGENT, "support-bot/1.2");
        curl_easy_setopt(curl.get(), CURLOPT_CONNECTTIMEOUT, 10L);
        curl_easy_setopt(curl.get(), CURLOPT_TIMEOUT, 65L);
        curl_easy_setopt(curl.get(), CURLOPT_NOSIGNAL, 1L);
        if (!proxy_url_.empty()) {
            curl_easy_setopt(curl.get(), CURLOPT_PROXY, proxy_url_.c_str());
        }

        const auto result = curl_easy_perform(curl.get());
        if (result != CURLE_OK) {
            if (attempt < kMaxAttempts) {
                sleep_seconds(backoff_seconds(attempt));
                continue;
            }
            throw TelegramApiError(
                std::string{"Telegram request failed: "} + curl_easy_strerror(result),
                0,
                0,
                true);
        }

        long status_code = 0;
        curl_easy_getinfo(curl.get(), CURLINFO_RESPONSE_CODE, &status_code);

        nlohmann::json parsed;
        bool parse_ok = true;
        try {
            parsed = nlohmann::json::parse(response);
        } catch (const nlohmann::json::exception&) {
            parse_ok = false;
        }

        if (!parse_ok) {
            const bool retryable = is_retryable_status(status_code) || status_code == 0;
            if (retryable && attempt < kMaxAttempts) {
                sleep_seconds(backoff_seconds(attempt));
                continue;
            }
            throw TelegramApiError(
                "Telegram returned invalid JSON (HTTP " + std::to_string(status_code) + ")",
                status_code,
                0,
                retryable);
        }

        if (status_code >= 200 && status_code < 300 && parsed.value("ok", false)) {
            if (!parsed.contains("result")) {
                return nlohmann::json::object();
            }
            return parsed.at("result");
        }

        int retry_after = 0;
        if (parsed.contains("parameters") && parsed.at("parameters").is_object()) {
            retry_after = parsed.at("parameters").value("retry_after", 0);
        }
        const std::string description = parsed.value("description", "unknown error");
        const bool retryable = is_retryable_status(status_code);

        if (retryable && attempt < kMaxAttempts) {
            const int wait = retry_after > 0
                                 ? std::min(retry_after, kMaxBackoffSeconds)
                                 : backoff_seconds(attempt);
            sleep_seconds(wait);
            continue;
        }

        throw TelegramApiError(
            "Telegram API error (HTTP " + std::to_string(status_code) + "): " + description,
            status_code,
            retry_after,
            retryable);
    }
}

nlohmann::json TelegramClient::get_updates(
    std::int64_t offset,
    int timeout_seconds) const {
    return call("getUpdates",
                {
                    {"offset", offset},
                    {"timeout", timeout_seconds},
                    {"allowed_updates", {"message", "callback_query"}},
                });
}

nlohmann::json TelegramClient::send_message(
    std::int64_t chat_id,
    const std::string& text,
    const nlohmann::json& reply_markup,
    std::int64_t reply_to_message_id,
    std::int64_t message_thread_id) const {
    nlohmann::json payload{
        {"chat_id", chat_id},
        {"text", text},
        {"parse_mode", "HTML"},
        {"disable_web_page_preview", true},
    };
    if (!reply_markup.is_null()) {
        payload["reply_markup"] = reply_markup;
    }
    if (reply_to_message_id != 0) {
        payload["reply_parameters"] = {{"message_id", reply_to_message_id},
                                       {"allow_sending_without_reply", true}};
    }
    if (message_thread_id != 0) {
        payload["message_thread_id"] = message_thread_id;
    }
    return call("sendMessage", payload);
}

nlohmann::json TelegramClient::copy_message(
    std::int64_t target_chat_id,
    std::int64_t source_chat_id,
    std::int64_t message_id,
    std::int64_t reply_to_message_id,
    std::int64_t message_thread_id) const {
    nlohmann::json payload{
        {"chat_id", target_chat_id},
        {"from_chat_id", source_chat_id},
        {"message_id", message_id},
    };
    if (reply_to_message_id != 0) {
        payload["reply_parameters"] = {{"message_id", reply_to_message_id},
                                       {"allow_sending_without_reply", true}};
    }
    if (message_thread_id != 0) {
        payload["message_thread_id"] = message_thread_id;
    }
    return call("copyMessage", payload);
}

void TelegramClient::answer_callback_query(
    const std::string& callback_query_id,
    const std::string& text) const {
    nlohmann::json payload{{"callback_query_id", callback_query_id}};
    if (!text.empty()) {
        payload["text"] = text;
    }
    static_cast<void>(call("answerCallbackQuery", payload));
}

void TelegramClient::set_my_commands(
    const nlohmann::json& commands,
    const nlohmann::json& scope) const {
    nlohmann::json payload{{"commands", commands}};
    if (!scope.is_null()) {
        payload["scope"] = scope;
    }
    static_cast<void>(call("setMyCommands", payload));
}

}  // namespace support_bot
