#include "config.hpp"
#include "log.hpp"
#include "support_bot.hpp"

#include <atomic>
#include <csignal>
#include <exception>

#include <curl/curl.h>

namespace {

std::atomic_bool stop_requested{false};

extern "C" void handle_signal(int) {
    stop_requested.store(true);
}

class CurlGlobal {
public:
    CurlGlobal() {
        if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK) {
            throw std::runtime_error("Cannot initialize libcurl");
        }
    }

    ~CurlGlobal() {
        curl_global_cleanup();
    }

    CurlGlobal(const CurlGlobal&) = delete;
    CurlGlobal& operator=(const CurlGlobal&) = delete;
};

}  // namespace

int main() {
    try {
        std::signal(SIGINT, handle_signal);
        std::signal(SIGTERM, handle_signal);

        const CurlGlobal curl;
        support_bot::SupportBot bot{support_bot::Config::from_environment()};
        bot.run(stop_requested);
        return 0;
    } catch (const std::exception& error) {
        support_bot::log_error(std::string{"Fatal error: "} + error.what());
        return 1;
    }
}
