#include "database.hpp"

#include <filesystem>
#include <stdexcept>

#include <sqlite3.h>

namespace support_bot {
namespace {

// Pending operator replies are forgotten after this long so a never-sent reply
// cannot silently hijack an unrelated message much later.
constexpr const char* kPendingReplyTtl = "datetime('now', '-30 minutes')";

class Statement {
public:
    Statement(sqlite3* db, const char* sql) {
        if (sqlite3_prepare_v2(db, sql, -1, &statement_, nullptr) != SQLITE_OK) {
            throw std::runtime_error(sqlite3_errmsg(db));
        }
    }

    ~Statement() {
        sqlite3_finalize(statement_);
    }

    Statement(const Statement&) = delete;
    Statement& operator=(const Statement&) = delete;

    [[nodiscard]] sqlite3_stmt* get() const {
        return statement_;
    }

private:
    sqlite3_stmt* statement_{nullptr};
};

void check_result(sqlite3* db, int result) {
    if (result != SQLITE_DONE && result != SQLITE_ROW) {
        throw std::runtime_error(sqlite3_errmsg(db));
    }
}

void bind_int64(sqlite3* db, sqlite3_stmt* statement, int index, std::int64_t value) {
    if (sqlite3_bind_int64(statement, index, value) != SQLITE_OK) {
        throw std::runtime_error(sqlite3_errmsg(db));
    }
}

void bind_text(sqlite3* db, sqlite3_stmt* statement, int index, const std::string& value) {
    if (sqlite3_bind_text(
            statement, index, value.c_str(), static_cast<int>(value.size()), SQLITE_TRANSIENT) !=
        SQLITE_OK) {
        throw std::runtime_error(sqlite3_errmsg(db));
    }
}

[[nodiscard]] std::string column_text(sqlite3_stmt* statement, int column) {
    const auto* value = sqlite3_column_text(statement, column);
    return value == nullptr ? std::string{} :
                              reinterpret_cast<const char*>(value);
}

[[nodiscard]] int count_query(sqlite3* db, const char* sql) {
    Statement statement{db, sql};
    return sqlite3_step(statement.get()) == SQLITE_ROW
               ? sqlite3_column_int(statement.get(), 0)
               : 0;
}

[[nodiscard]] Ticket read_ticket(sqlite3_stmt* statement) {
    return Ticket{
        .id = sqlite3_column_int64(statement, 0),
        .user_chat_id = sqlite3_column_int64(statement, 1),
        .user_id = sqlite3_column_int64(statement, 2),
        .username = column_text(statement, 3),
        .full_name = column_text(statement, 4),
        .category = column_text(statement, 5),
        .status = column_text(statement, 6),
        .created_at = column_text(statement, 7),
    };
}

constexpr const char* kTicketColumns =
    "id, user_chat_id, user_id, username, full_name, category, status, created_at";

}  // namespace

Database::Database(const std::string& path) {
    const std::filesystem::path database_path{path};
    if (database_path.has_parent_path()) {
        std::filesystem::create_directories(database_path.parent_path());
    }

    if (sqlite3_open(path.c_str(), &db_) != SQLITE_OK) {
        const std::string error = db_ == nullptr ? "Cannot open SQLite database" :
                                                   sqlite3_errmsg(db_);
        if (db_ != nullptr) {
            sqlite3_close(db_);
            db_ = nullptr;
        }
        throw std::runtime_error(error);
    }

    sqlite3_busy_timeout(db_, 5'000);
}

Database::~Database() {
    if (db_ != nullptr) {
        // Fold the WAL back into the main file so the sidecar files do not grow
        // without bound across restarts of a long-running single-connection bot.
        sqlite3_exec(db_, "PRAGMA wal_checkpoint(TRUNCATE);", nullptr, nullptr, nullptr);
        sqlite3_close(db_);
    }
}

void Database::execute(const std::string& sql) {
    char* error = nullptr;
    if (sqlite3_exec(db_, sql.c_str(), nullptr, nullptr, &error) != SQLITE_OK) {
        const std::string message = error == nullptr ? sqlite3_errmsg(db_) : error;
        sqlite3_free(error);
        throw std::runtime_error(message);
    }
}

void Database::initialize() {
    execute("PRAGMA foreign_keys = ON;");
    execute("PRAGMA journal_mode = WAL;");
    execute(R"sql(
        CREATE TABLE IF NOT EXISTS tickets (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            user_chat_id INTEGER NOT NULL,
            user_id INTEGER NOT NULL,
            username TEXT NOT NULL DEFAULT '',
            full_name TEXT NOT NULL,
            category TEXT NOT NULL,
            status TEXT NOT NULL DEFAULT 'open' CHECK(status IN ('open', 'closed')),
            created_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP
        );

        CREATE INDEX IF NOT EXISTS idx_tickets_user_status
            ON tickets(user_id, status);

        CREATE TABLE IF NOT EXISTS support_message_links (
            support_message_id INTEGER PRIMARY KEY,
            ticket_id INTEGER NOT NULL REFERENCES tickets(id) ON DELETE CASCADE
        );

        CREATE TABLE IF NOT EXISTS pending_categories (
            user_id INTEGER PRIMARY KEY,
            category TEXT NOT NULL,
            created_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP
        );

        CREATE TABLE IF NOT EXISTS pending_operator_replies (
            operator_user_id INTEGER PRIMARY KEY,
            ticket_id INTEGER NOT NULL REFERENCES tickets(id) ON DELETE CASCADE,
            created_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP
        );
    )sql");
}

void Database::save_pending_category(std::int64_t user_id, const std::string& category) {
    Statement statement{db_, R"sql(
        INSERT INTO pending_categories(user_id, category)
        VALUES (?, ?)
        ON CONFLICT(user_id) DO UPDATE SET
            category = excluded.category,
            created_at = CURRENT_TIMESTAMP
    )sql"};
    bind_int64(db_, statement.get(), 1, user_id);
    bind_text(db_, statement.get(), 2, category);
    check_result(db_, sqlite3_step(statement.get()));
}

std::optional<std::string> Database::take_pending_category(std::int64_t user_id) {
    execute("BEGIN IMMEDIATE;");
    try {
        Statement select{db_,
                         "SELECT category FROM pending_categories WHERE user_id = ?"};
        bind_int64(db_, select.get(), 1, user_id);

        std::optional<std::string> category;
        if (sqlite3_step(select.get()) == SQLITE_ROW) {
            category = column_text(select.get(), 0);
        }

        if (category.has_value()) {
            Statement remove{db_, "DELETE FROM pending_categories WHERE user_id = ?"};
            bind_int64(db_, remove.get(), 1, user_id);
            check_result(db_, sqlite3_step(remove.get()));
        }
        execute("COMMIT;");
        return category;
    } catch (...) {
        execute("ROLLBACK;");
        throw;
    }
}

void Database::save_pending_operator_reply(
    std::int64_t operator_user_id,
    std::int64_t ticket_id) {
    Statement statement{db_, R"sql(
        INSERT INTO pending_operator_replies(operator_user_id, ticket_id)
        VALUES (?, ?)
        ON CONFLICT(operator_user_id) DO UPDATE SET
            ticket_id = excluded.ticket_id,
            created_at = CURRENT_TIMESTAMP
    )sql"};
    bind_int64(db_, statement.get(), 1, operator_user_id);
    bind_int64(db_, statement.get(), 2, ticket_id);
    check_result(db_, sqlite3_step(statement.get()));
}

std::optional<std::int64_t> Database::take_pending_operator_reply(
    std::int64_t operator_user_id) {
    execute("BEGIN IMMEDIATE;");
    try {
        const std::string select_sql =
            std::string{"SELECT ticket_id, (created_at > "} + kPendingReplyTtl +
            ") FROM pending_operator_replies WHERE operator_user_id = ?";
        Statement select{db_, select_sql.c_str()};
        bind_int64(db_, select.get(), 1, operator_user_id);

        std::optional<std::int64_t> ticket_id;
        bool had_row = false;
        if (sqlite3_step(select.get()) == SQLITE_ROW) {
            had_row = true;
            const bool fresh = sqlite3_column_int(select.get(), 1) != 0;
            if (fresh) {
                ticket_id = sqlite3_column_int64(select.get(), 0);
            }
        }

        if (had_row) {
            // Consume the row regardless of freshness so stale state is purged.
            Statement remove{
                db_,
                "DELETE FROM pending_operator_replies WHERE operator_user_id = ?"};
            bind_int64(db_, remove.get(), 1, operator_user_id);
            check_result(db_, sqlite3_step(remove.get()));
        }
        execute("COMMIT;");
        return ticket_id;
    } catch (...) {
        execute("ROLLBACK;");
        throw;
    }
}

bool Database::clear_pending_operator_reply(std::int64_t operator_user_id) {
    Statement statement{
        db_, "DELETE FROM pending_operator_replies WHERE operator_user_id = ?"};
    bind_int64(db_, statement.get(), 1, operator_user_id);
    check_result(db_, sqlite3_step(statement.get()));
    return sqlite3_changes(db_) > 0;
}

std::int64_t Database::create_ticket(
    std::int64_t user_chat_id,
    std::int64_t user_id,
    const std::string& username,
    const std::string& full_name,
    const std::string& category) {
    Statement statement{db_, R"sql(
        INSERT INTO tickets(user_chat_id, user_id, username, full_name, category)
        VALUES (?, ?, ?, ?, ?)
    )sql"};
    bind_int64(db_, statement.get(), 1, user_chat_id);
    bind_int64(db_, statement.get(), 2, user_id);
    bind_text(db_, statement.get(), 3, username);
    bind_text(db_, statement.get(), 4, full_name);
    bind_text(db_, statement.get(), 5, category);
    check_result(db_, sqlite3_step(statement.get()));
    return sqlite3_last_insert_rowid(db_);
}

void Database::delete_ticket(std::int64_t ticket_id) {
    Statement statement{db_, "DELETE FROM tickets WHERE id = ?"};
    bind_int64(db_, statement.get(), 1, ticket_id);
    check_result(db_, sqlite3_step(statement.get()));
}

std::optional<Ticket> Database::find_open_ticket_by_user(std::int64_t user_id) {
    const std::string sql = std::string{"SELECT "} + kTicketColumns +
                            " FROM tickets WHERE user_id = ? AND status = 'open'"
                            " ORDER BY id DESC LIMIT 1";
    Statement statement{db_, sql.c_str()};
    bind_int64(db_, statement.get(), 1, user_id);
    return sqlite3_step(statement.get()) == SQLITE_ROW ?
               std::optional<Ticket>{read_ticket(statement.get())} :
               std::nullopt;
}

std::optional<Ticket> Database::find_ticket(std::int64_t ticket_id) {
    const std::string sql =
        std::string{"SELECT "} + kTicketColumns + " FROM tickets WHERE id = ?";
    Statement statement{db_, sql.c_str()};
    bind_int64(db_, statement.get(), 1, ticket_id);
    return sqlite3_step(statement.get()) == SQLITE_ROW ?
               std::optional<Ticket>{read_ticket(statement.get())} :
               std::nullopt;
}

std::optional<Ticket> Database::find_ticket_by_support_message(
    std::int64_t support_message_id) const {
    const std::string sql =
        std::string{"SELECT t."} +
        "id, t.user_chat_id, t.user_id, t.username, t.full_name, "
        "t.category, t.status, t.created_at "
        "FROM tickets t "
        "JOIN support_message_links l ON l.ticket_id = t.id "
        "WHERE l.support_message_id = ?";
    Statement statement{db_, sql.c_str()};
    bind_int64(db_, statement.get(), 1, support_message_id);
    return sqlite3_step(statement.get()) == SQLITE_ROW ?
               std::optional<Ticket>{read_ticket(statement.get())} :
               std::nullopt;
}

std::vector<Ticket> Database::list_open_tickets(std::size_t limit) {
    const std::string sql = std::string{"SELECT "} + kTicketColumns +
                            " FROM tickets WHERE status = 'open'"
                            " ORDER BY id DESC LIMIT ?";
    Statement statement{db_, sql.c_str()};
    bind_int64(db_, statement.get(), 1, static_cast<std::int64_t>(limit));

    std::vector<Ticket> tickets;
    while (sqlite3_step(statement.get()) == SQLITE_ROW) {
        tickets.push_back(read_ticket(statement.get()));
    }
    return tickets;
}

TicketCounts Database::ticket_counts() {
    return TicketCounts{
        .open = count_query(db_, "SELECT COUNT(*) FROM tickets WHERE status = 'open'"),
        .closed = count_query(db_, "SELECT COUNT(*) FROM tickets WHERE status = 'closed'"),
        .today = count_query(
            db_, "SELECT COUNT(*) FROM tickets WHERE date(created_at) = date('now')"),
    };
}

void Database::link_support_message(
    std::int64_t support_message_id,
    std::int64_t ticket_id) {
    Statement statement{db_, R"sql(
        INSERT OR REPLACE INTO support_message_links(support_message_id, ticket_id)
        VALUES (?, ?)
    )sql"};
    bind_int64(db_, statement.get(), 1, support_message_id);
    bind_int64(db_, statement.get(), 2, ticket_id);
    check_result(db_, sqlite3_step(statement.get()));
}

bool Database::close_ticket(std::int64_t ticket_id) {
    Statement statement{db_, R"sql(
        UPDATE tickets
        SET status = 'closed'
        WHERE id = ? AND status = 'open'
    )sql"};
    bind_int64(db_, statement.get(), 1, ticket_id);
    check_result(db_, sqlite3_step(statement.get()));
    return sqlite3_changes(db_) > 0;
}

}  // namespace support_bot
