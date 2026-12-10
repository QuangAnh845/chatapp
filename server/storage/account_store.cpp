#include "server/storage/account_store.hpp"

#include "server/auth/password.hpp"

#include <array>
#include <memory>
#include <sodium.h>
#include <sqlite3.h>
#include <stdexcept>

namespace chat::storage {
namespace {

using Statement = std::unique_ptr<sqlite3_stmt, decltype(&::sqlite3_finalize)>;

std::runtime_error database_error(sqlite3* db, const char* operation) {
    return std::runtime_error(std::string(operation) + ": " + ::sqlite3_errmsg(db));
}

void execute(sqlite3* db, const char* sql) {
    if (::sqlite3_exec(db, sql, nullptr, nullptr, nullptr) != SQLITE_OK) {
        throw database_error(db, "database statement failed");
    }
}

Statement prepare(sqlite3* db, const char* sql) {
    sqlite3_stmt* raw = nullptr;
    const int result = ::sqlite3_prepare_v2(db, sql, -1, &raw, nullptr);
    Statement statement(raw, ::sqlite3_finalize);
    if (result != SQLITE_OK) {
        throw database_error(db, "prepare failed");
    }
    return statement;
}

void bind_text(sqlite3* db, sqlite3_stmt* statement, int index, std::string_view text) {
    if (::sqlite3_bind_text(statement, index, text.data(), static_cast<int>(text.size()),
                            SQLITE_TRANSIENT) != SQLITE_OK) {
        throw database_error(db, "bind failed");
    }
}

std::string column_text(sqlite3_stmt* statement, int index) {
    const auto* value = ::sqlite3_column_text(statement, index);
    if (value == nullptr) {
        throw std::runtime_error("account column must not be NULL");
    }
    return std::string(reinterpret_cast<const char*>(value), ::sqlite3_column_bytes(statement, index));
}

std::string make_user_id() {
    auth::initialize_sodium();
    std::array<unsigned char, 16> bytes{};
    std::array<char, 33> hex{};
    ::randombytes_buf(bytes.data(), bytes.size());
    ::sodium_bin2hex(hex.data(), hex.size(), bytes.data(), bytes.size());
    return "u_" + std::string(hex.data());
}

}  // namespace

bool valid_username(std::string_view username) noexcept {
    if (username.size() < 3 || username.size() > 32) {
        return false;
    }
    for (const char character : username) {
        if (!((character >= 'a' && character <= 'z') ||
              (character >= 'A' && character <= 'Z') ||
              (character >= '0' && character <= '9') || character == '_')) {
            return false;
        }
    }
    return true;
}

AccountStore::AccountStore(const std::string& path) {
    if (path.empty() || path.find('\0') != std::string::npos) {
        throw std::invalid_argument("database path must not be empty or contain NUL");
    }
    const int opened = ::sqlite3_open_v2(path.c_str(), &db_, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE,
                                        nullptr);
    if (opened != SQLITE_OK) {
        const std::string reason = db_ ? ::sqlite3_errmsg(db_) : "allocation failed";
        ::sqlite3_close(db_);
        db_ = nullptr;
        throw std::runtime_error("cannot open account database: " + reason);
    }
    try {
        if (::sqlite3_busy_timeout(db_, 5000) != SQLITE_OK) {
            throw database_error(db_, "busy timeout failed");
        }
        execute(db_, R"sql(
            CREATE TABLE IF NOT EXISTS users (
                id TEXT PRIMARY KEY NOT NULL CHECK (length(id) > 0),
                username TEXT NOT NULL UNIQUE COLLATE BINARY
                    CHECK (length(username) BETWEEN 3 AND 32
                           AND username NOT GLOB '*[^A-Za-z0-9_]*'),
                password_hash TEXT NOT NULL CHECK (length(password_hash) > 0)
            )
        )sql");
    } catch (...) {
        ::sqlite3_close(db_);
        db_ = nullptr;
        throw;
    }
}

AccountStore::~AccountStore() { ::sqlite3_close(db_); }

std::optional<Account> AccountStore::find_by_username(std::string_view username) const {
    if (!valid_username(username)) {
        return std::nullopt;
    }
    auto statement = prepare(db_, "SELECT id, username, password_hash FROM users WHERE username = ?1");
    bind_text(db_, statement.get(), 1, username);
    const int result = ::sqlite3_step(statement.get());
    if (result == SQLITE_DONE) {
        return std::nullopt;
    }
    if (result != SQLITE_ROW) {
        throw database_error(db_, "account lookup failed");
    }
    return Account{column_text(statement.get(), 0), column_text(statement.get(), 1),
                   column_text(statement.get(), 2)};
}

bool AccountStore::create_user(std::string_view username, std::string_view password) {
    if (!valid_username(username)) {
        throw std::invalid_argument("username must be 3..32 ASCII letters, digits or underscores");
    }
    if (!auth::valid_password_length(password)) {
        throw std::invalid_argument("password must contain 8..128 bytes");
    }
    if (find_by_username(username)) {
        return false;
    }
    const auto hash = auth::hash_password(password);
    const auto id = make_user_id();
    auto statement = prepare(db_,
        "INSERT INTO users (id, username, password_hash) VALUES (?1, ?2, ?3) "
        "ON CONFLICT(username) DO NOTHING");
    bind_text(db_, statement.get(), 1, id);
    bind_text(db_, statement.get(), 2, username);
    bind_text(db_, statement.get(), 3, hash);
    if (::sqlite3_step(statement.get()) != SQLITE_DONE) {
        throw database_error(db_, "account insert failed");
    }
    return ::sqlite3_changes(db_) == 1;
}

std::size_t AccountStore::seed_demo_users() {
    execute(db_, "BEGIN IMMEDIATE");
    try {
        std::size_t inserted = 0;
        for (const auto username : kDemoUsernames) {
            if (create_user(username, kDemoPassword)) {
                ++inserted;
            }
        }
        execute(db_, "COMMIT");
        return inserted;
    } catch (...) {
        // Keep the original failure if rollback also fails.
        ::sqlite3_exec(db_, "ROLLBACK", nullptr, nullptr, nullptr);
        throw;
    }
}

}  // namespace chat::storage
