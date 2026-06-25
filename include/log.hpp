#pragma once

#include <chrono>
#include <ctime>
#include <iostream>
#include <string>

namespace support_bot {

// Minimal, dependency-free structured logging: ISO-8601 UTC timestamp + level.
// Everything goes to stderr with an explicit flush so container log drivers do
// not hide messages behind stdout buffering.
namespace detail {

[[nodiscard]] inline std::string utc_timestamp() {
    const auto now = std::chrono::system_clock::now();
    const std::time_t seconds = std::chrono::system_clock::to_time_t(now);
    std::tm tm{};
#if defined(_WIN32)
    gmtime_s(&tm, &seconds);
#else
    gmtime_r(&seconds, &tm);
#endif
    char buffer[32];
    std::strftime(buffer, sizeof(buffer), "%Y-%m-%dT%H:%M:%SZ", &tm);
    return buffer;
}

inline void log_line(const char* level, const std::string& message) {
    std::cerr << utc_timestamp() << ' ' << level << ' ' << message << '\n' << std::flush;
}

}  // namespace detail

inline void log_info(const std::string& message) {
    detail::log_line("INFO ", message);
}

inline void log_warn(const std::string& message) {
    detail::log_line("WARN ", message);
}

inline void log_error(const std::string& message) {
    detail::log_line("ERROR", message);
}

}  // namespace support_bot
