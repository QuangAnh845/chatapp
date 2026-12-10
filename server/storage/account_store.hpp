#pragma once

#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

struct sqlite3;

namespace chat::storage {

struct Account {
    std::string id;
    std::string username;
    std::string password_hash;
};

inline constexpr std::array<std::string_view, 10> kDemoUsernames = {
    "alice", "bob", "charlie", "david", "eve", "frank", "grace", "heidi", "ivan", "judy"};
// Public demo credentials, used only by the explicit seed_users tool.
inline constexpr std::string_view kDemoPassword = "Chatapp123!";

bool valid_username(std::string_view username) noexcept;

// Own this connection on one thread (the future authentication worker).
// Parent directories must already exist. Constructor opens/creates the database
// and creates the users table if absent. No demo accounts are added implicitly.
class AccountStore {
public:
    explicit AccountStore(const std::string& path);
    ~AccountStore();
    AccountStore(const AccountStore&) = delete;
    AccountStore& operator=(const AccountStore&) = delete;
    AccountStore(AccountStore&&) = delete;
    AccountStore& operator=(AccountStore&&) = delete;

    std::optional<Account> find_by_username(std::string_view username) const;

    // False means username already exists; it never updates the existing row.
    bool create_user(std::string_view username, std::string_view password);

    // Adds only missing demo users in one transaction, rolling back on error.
    std::size_t seed_demo_users();

private:
    sqlite3* db_ = nullptr;
};

}  // namespace chat::storage
