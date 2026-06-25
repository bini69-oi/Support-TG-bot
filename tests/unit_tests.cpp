// Dependency-free unit tests for the bot's pure logic. No test framework is
// pulled in — a tiny CHECK macro and a failure counter are enough, and the
// runner exits non-zero on the first failing expectation so CTest reports it.

#include "config.hpp"
#include "text_utils.hpp"

#include <exception>
#include <iostream>
#include <string>

#include <nlohmann/json.hpp>

namespace {

int g_failures = 0;

void report(bool ok, const char* expression, const char* file, int line) {
    if (!ok) {
        ++g_failures;
        std::cerr << "FAIL " << file << ':' << line << "  " << expression << '\n';
    }
}

#define CHECK(cond) report((cond), #cond, __FILE__, __LINE__)

template <typename Fn>
bool throws(Fn&& fn) {
    try {
        fn();
        return false;
    } catch (const std::exception&) {
        return true;
    }
}

void test_html_escape() {
    using support_bot::html_escape;
    CHECK(html_escape("<a>&\"") == "&lt;a&gt;&amp;&quot;");
    CHECK(html_escape("plain") == "plain");
    CHECK(html_escape("") == "");
}

void test_command_from() {
    using support_bot::command_from;
    CHECK(command_from({{"text", "/close"}}) == "/close");
    CHECK(command_from({{"text", "/close@my_bot extra args"}}) == "/close");
    CHECK(command_from({{"text", "/start  "}}) == "/start");
    CHECK(command_from({{"text", "hello"}}).empty());
    CHECK(command_from({{"text", ""}}).empty());
    CHECK(command_from(nlohmann::json::object()).empty());
}

void test_display_name() {
    using support_bot::display_name;
    CHECK(display_name({{"first_name", "Ada"}, {"last_name", "Lovelace"}}) == "Ada Lovelace");
    CHECK(display_name({{"first_name", "Ada"}}) == "Ada");
    CHECK(display_name({{"last_name", "Lovelace"}}) == "Lovelace");
    CHECK(display_name(nlohmann::json::object()) == "Без имени");
}

void test_truncate() {
    using support_bot::truncate;
    CHECK(truncate("short", 10) == "short");
    CHECK(truncate("abcdef", 3) == "abc…");
    // A multibyte codepoint must never be split: "é" is two bytes.
    const std::string accented = "aééé";  // 1 + 2 + 2 + 2 bytes
    CHECK(truncate(accented, 2) == "a…");
}

void test_route_matching() {
    using support_bot::message_matches_route;
    const nlohmann::json in_chat{{"chat", {{"id", -100}}}};
    const nlohmann::json other_chat{{"chat", {{"id", 999}}}};
    const nlohmann::json in_topic{{"chat", {{"id", -100}}}, {"message_thread_id", 42}};
    const nlohmann::json wrong_topic{{"chat", {{"id", -100}}}, {"message_thread_id", 7}};

    CHECK(message_matches_route(in_chat, -100, 0));
    CHECK(!message_matches_route(other_chat, -100, 0));
    CHECK(message_matches_route(in_topic, -100, 42));
    CHECK(!message_matches_route(wrong_topic, -100, 42));
    CHECK(!message_matches_route(in_chat, -100, 42));  // topic required, none present
    CHECK(!message_matches_route(nlohmann::json::object(), -100, 0));  // no chat
}

void test_config_validators() {
    using support_bot::parse_int64;
    using support_bot::parse_timeout;
    using support_bot::validate_proxy_url;

    CHECK(parse_int64("25", "x") == 25);
    CHECK(parse_int64("-100123", "x") == -100123);
    CHECK(throws([] { static_cast<void>(parse_int64("25x", "x")); }));
    CHECK(throws([] { static_cast<void>(parse_int64("", "x")); }));

    CHECK(parse_timeout("25") == 25);
    CHECK(parse_timeout("1") == 1);
    CHECK(parse_timeout("50") == 50);
    CHECK(throws([] { static_cast<void>(parse_timeout("0")); }));
    CHECK(throws([] { static_cast<void>(parse_timeout("51")); }));

    validate_proxy_url("");  // empty is allowed, must not throw
    validate_proxy_url("socks5h://127.0.0.1:1080");
    validate_proxy_url("http://user:pass@host:8080");
    CHECK(throws([] { validate_proxy_url("ftp://host"); }));
    CHECK(throws([] { validate_proxy_url("127.0.0.1:1080"); }));
}

}  // namespace

int main() {
    test_html_escape();
    test_command_from();
    test_display_name();
    test_truncate();
    test_route_matching();
    test_config_validators();

    if (g_failures == 0) {
        std::cout << "All unit tests passed\n";
        return 0;
    }
    std::cerr << g_failures << " check(s) failed\n";
    return 1;
}
