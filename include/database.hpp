#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

struct sqlite3;

namespace support_bot {

struct Ticket {
    std::int64_t id{};
    std::int64_t user_chat_id{};
    std::int64_t user_id{};
    std::string username;
    std::string full_name;
    std::string category;
    std::string status;
    std::string created_at;
};

struct TicketCounts {
    int open{};
    int closed{};
    int today{};
};

class Database {
public:
    explicit Database(const std::string& path);
    ~Database();

    Database(const Database&) = delete;
    Database& operator=(const Database&) = delete;
    Database(Database&&) = delete;
    Database& operator=(Database&&) = delete;

    void initialize();

    void save_pending_category(std::int64_t user_id, const std::string& category);
    [[nodiscard]] std::optional<std::string> take_pending_category(std::int64_t user_id);
    void save_pending_operator_reply(
        std::int64_t operator_user_id,
        std::int64_t ticket_id);
    [[nodiscard]] std::optional<std::int64_t> take_pending_operator_reply(
        std::int64_t operator_user_id);
    bool clear_pending_operator_reply(std::int64_t operator_user_id);

    [[nodiscard]] std::int64_t create_ticket(
        std::int64_t user_chat_id,
        std::int64_t user_id,
        const std::string& username,
        const std::string& full_name,
        const std::string& category);
    void delete_ticket(std::int64_t ticket_id);

    [[nodiscard]] std::optional<Ticket> find_open_ticket_by_user(std::int64_t user_id);
    [[nodiscard]] std::optional<Ticket> find_ticket(std::int64_t ticket_id);
    [[nodiscard]] std::optional<Ticket> find_ticket_by_support_message(
        std::int64_t support_message_id) const;
    [[nodiscard]] std::vector<Ticket> list_open_tickets(std::size_t limit);
    [[nodiscard]] TicketCounts ticket_counts();

    void link_support_message(std::int64_t support_message_id, std::int64_t ticket_id);
    bool close_ticket(std::int64_t ticket_id);

private:
    sqlite3* db_{nullptr};

    void execute(const std::string& sql);
};

}  // namespace support_bot
